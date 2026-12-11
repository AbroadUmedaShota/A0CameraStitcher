namespace A0CameraStitcher.M3.Foundation.Hardware;

// The type of the put-away of the result screen of a0.camera-agent.wpd-dual.v3 (#449): the press that tells the Agent a person put the
// result away. It names the run of that result and nothing else. The codec checks it (the file WpdCameraAgentProtocolV3ResultDismiss.cs).

/// <summary>The DismissResult press: the run of the result that was on the screen.</summary>
public sealed record WpdV3DismissResultPress
{
    public required string RunId { get; init; }
}
