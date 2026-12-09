namespace A0CameraStitcher.M3.Foundation.Hardware;

// The types of the capture of one camera of a0.camera-agent.wpd-dual.v3 (#351): what a view model holds of the buttons that shoot one
// camera. They carry what the Agent said, in the order and with the sentences of the Agent, and nothing else: no sentence of their own.
// Whether a button may be pressed now, and the sentence that says why not, is the Agent's answer too: it is made by the function that
// judges the press of CaptureOne, so a button that the answer shows as pressable is one the press would take. The checks that the answer
// decides alone are made by WpdCameraAgentProtocolV3Codec when the answer is read (the file WpdCameraAgentProtocolV3OneCamera.cs).
//
// The press itself has no type of its own: it is the camera and the serial of the picture that was on the screen, carried by
// WpdV3PressResult.CameraAlias and WpdV3PressResult.SeenSerial like the presses that have the same two fields.

/// <summary>
/// One button of the answer to <c>oneCameraCapture</c>: the camera it shoots, the sentence on the button, and whether the press would be
/// taken now.
/// </summary>
public sealed record WpdV3OneCameraButton
{
    public required string Alias { get; init; }

    /// <summary>The sentence of the button. Never empty. It names <see cref="Alias"/> and no other camera.</summary>
    public required string Button { get; init; }

    /// <summary>Whether a press of <c>CaptureOne</c> for this camera would be taken now, as the Agent judged it when it answered.</summary>
    public required bool CaptureAllowed { get; init; }

    /// <summary>
    /// The sentence that says why the press would not be taken: empty exactly when <see cref="CaptureAllowed"/>, otherwise a sentence of the
    /// display (it names no camera alias).
    /// </summary>
    public required string CaptureReason { get; init; }
}

/// <summary>
/// The answer to the operation <c>oneCameraCapture</c>: the cameras that a capture of one camera may be asked for, once each, in the
/// order of <c>hello</c> (a camera may be left out), and the button of each.
/// </summary>
public sealed record WpdV3OneCameraCapture
{
    /// <summary>At least one and at most the number of cameras of <c>hello</c>.</summary>
    public required IReadOnlyList<WpdV3OneCameraButton> Buttons { get; init; }
}
