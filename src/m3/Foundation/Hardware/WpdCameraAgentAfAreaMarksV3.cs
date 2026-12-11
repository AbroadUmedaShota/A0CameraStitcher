namespace A0CameraStitcher.M3.Foundation.Hardware;

// The types of the answer to the optional operation `afAreaMarks` of a0.camera-agent.wpd-dual.v3 (#442): the focus mark of the Live View
// header of each camera, for the colour of the AF frame on the picture of that camera. They carry what the Agent said and nothing else:
// no rectangle, no size, no raw header value and no sentence. The rectangle of the frame is the one of `afArea`; a screen colours it
// with the mark only when the frame numbers of the two answers are the same (see <see cref="WpdV3AfAreaMarksCamera.FrameNumber"/>).
// The checks that the answer decides alone are made by WpdCameraAgentProtocolV3Codec when the answer is read (the file
// WpdCameraAgentProtocolV3AfAreaMarks.cs).

/// <summary>One camera of the answer to <c>afAreaMarks</c>.</summary>
public sealed record WpdV3AfAreaMarksCamera
{
    public required string Alias { get; init; }

    /// <summary>
    /// The number of the Live View frame whose header gave <see cref="FocusMark"/> (1 to 2,147,483,647), or 0 when there is no usable
    /// header. A screen applies the mark to the frame of <c>afArea</c> only when this number is the <c>frameNumber</c> of that camera
    /// in the <c>afArea</c> answer: a mark of another frame is not the mark of the frame on the screen. 0 exactly when
    /// <see cref="FocusMark"/> is null.
    /// </summary>
    public required int FrameNumber { get; init; }

    /// <summary>
    /// The mark of the camera's own focus report (the focus mark of the Live View header, not a measure of optical focus): true when the
    /// frame is marked as in focus, false when it is not, null when the header cannot be used (not running, or too old).
    /// </summary>
    public required bool? FocusMark { get; init; }
}

/// <summary>The answer to the operation <c>afAreaMarks</c>: one entry for each camera of <c>hello</c>, in its order.</summary>
public sealed record WpdV3AfAreaMarks
{
    public required IReadOnlyList<WpdV3AfAreaMarksCamera> Cameras { get; init; }
}
