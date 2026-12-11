namespace A0CameraStitcher.M3.Foundation.Hardware;

// The types of the AF area move of a0.camera-agent.wpd-dual.v3 (#351, #426): what a view model holds of the camera-by-camera picture
// (the frame each click belongs to, whether a click may be sent and why not, the two sentences, the reported and the requested
// rectangle) and the press that moves the area. They carry what the Agent said, in the order and with the sentences of the Agent, and
// nothing else: no computation of a position, no conversion between the picture on the screen and the picture of the Agent, and no
// sentence of their own. The checks that the answer decides alone are made by WpdCameraAgentProtocolV3Codec when the answer is read
// (the file WpdCameraAgentProtocolV3AfArea.cs).

/// <summary>A rectangle in pixels of the JPEG of a frame: the left and top edge are inside the picture.</summary>
public sealed record WpdV3AfRect
{
    public required int X { get; init; }

    public required int Y { get; init; }

    /// <summary>At least 1, and the rectangle ends inside the picture.</summary>
    public required int Width { get; init; }

    /// <summary>At least 1, and the rectangle ends inside the picture.</summary>
    public required int Height { get; init; }
}

/// <summary>One camera of the answer to <c>afArea</c>.</summary>
public sealed record WpdV3AfAreaCamera
{
    public required string Alias { get; init; }

    /// <summary>The number of the frame the rectangles and a click belong to: 1 to 2,147,483,647, or 0 when the Agent has no frame of the camera yet.</summary>
    public required int FrameNumber { get; init; }

    /// <summary>The size of the JPEG of that frame (1 to 1024), or 0 without a frame.</summary>
    public required int FrameWidth { get; init; }

    /// <summary>The size of the JPEG of that frame (1 to 1024), or 0 without a frame.</summary>
    public required int FrameHeight { get; init; }

    /// <summary>Whether the screen may send a press for this camera. Never true without a frame.</summary>
    public required bool ClickAllowed { get; init; }

    /// <summary>Not empty exactly when <see cref="ClickAllowed"/> is false: the reason the screen shows.</summary>
    public required string ClickReason { get; init; }

    /// <summary>The sentence of the focus line while the area moves. May be empty.</summary>
    public required string Line { get; init; }

    /// <summary>The sentence of the state of the AF area. May be empty.</summary>
    public required string Status { get; init; }

    /// <summary>
    /// The frame the camera reported, inside the frame. Null when there is none. A screen draws it green, red or grey from the focus mark
    /// of the body's own report (<see cref="WpdV3AfAreaMarksCamera"/>), grey when there is no mark for this frame.
    /// </summary>
    public required WpdV3AfRect? Reported { get; init; }

    /// <summary>The place that was asked for, inside the frame. Null when there is none. A screen draws it as a white dotted frame.</summary>
    public required WpdV3AfRect? Requested { get; init; }
}

/// <summary>The answer to the operation <c>afArea</c>: one entry for each camera of <c>hello</c>, in its order.</summary>
public sealed record WpdV3AfArea
{
    /// <summary>The sentence the screen shows where the merged picture is and the area cannot be moved on it. Never empty.</summary>
    public required string MergedHint { get; init; }

    public required IReadOnlyList<WpdV3AfAreaCamera> Cameras { get; init; }
}

/// <summary>
/// A press that moves the AF area: the camera whose picture was clicked, the number and the size of the frame that was on the screen,
/// and the clicked pixel of that frame (0 to width - 1, 0 to height - 1). There is nothing else to write: the Agent computes the place
/// of the area from these. Made by <see cref="WpdAfAreaPresses"/>; the codec refuses one whose numbers are out of range.
/// </summary>
public sealed record WpdV3AfAreaPress
{
    public required string CameraAlias { get; init; }

    /// <summary>The <c>frameNumber</c> of the camera's entry of the answer that was on the screen.</summary>
    public required int SeenFrame { get; init; }

    public required int FrameWidth { get; init; }

    public required int FrameHeight { get; init; }

    public required int X { get; init; }

    public required int Y { get; init; }
}

/// <summary>The press that moves the AF area, made from the entry of the camera that was on the screen and the clicked pixel.</summary>
public static class WpdAfAreaPresses
{
    /// <summary>
    /// The press of a click at the pixel (<paramref name="x"/>, <paramref name="y"/>) of the frame of <paramref name="camera"/>. A
    /// camera whose click is not allowed has no press to make, and a pixel outside the frame is not a click on it.
    /// </summary>
    public static WpdV3AfAreaPress Click(WpdV3AfAreaCamera camera, int x, int y)
    {
        ArgumentNullException.ThrowIfNull(camera);
        return Click(camera, camera.FrameWidth, camera.FrameHeight, x, y);
    }

    /// <summary>
    /// The press of a click at the pixel (<paramref name="x"/>, <paramref name="y"/>) of a picture of <paramref name="frameWidth"/> by
    /// <paramref name="frameHeight"/> pixels, the size of the picture that was on the screen when the click was made. It carries the
    /// number of the frame of <paramref name="camera"/> and the size of that picture as they are; whether the picture is still the
    /// Agent's newest frame is the Agent's to judge, not the screen's.
    /// </summary>
    public static WpdV3AfAreaPress Click(WpdV3AfAreaCamera camera, int frameWidth, int frameHeight, int x, int y)
    {
        ArgumentNullException.ThrowIfNull(camera);
        if (!camera.ClickAllowed || camera.FrameNumber < 1)
        {
            throw new InvalidOperationException("The camera does not allow a click.");
        }

        if (x < 0 || y < 0 || x >= frameWidth || y >= frameHeight)
        {
            throw new ArgumentOutOfRangeException(nameof(x), "The pixel is outside the frame.");
        }

        return new WpdV3AfAreaPress
        {
            CameraAlias = camera.Alias,
            SeenFrame = camera.FrameNumber,
            FrameWidth = frameWidth,
            FrameHeight = frameHeight,
            X = x,
            Y = y,
        };
    }
}
