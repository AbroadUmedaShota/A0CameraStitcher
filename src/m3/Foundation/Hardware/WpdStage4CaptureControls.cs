namespace A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// What the capture screen may ask of a stage 4 Agent: the same rules as stage 3 on the version four state. While the
/// calibration flow is open the Agent refuses the capture itself (<c>calibrating</c>), and that refusal is all this reads.
/// </summary>
internal static class WpdStage4CaptureControls
{
    public const string CameraInspectionRequired = "CameraInspectionRequired";

    // The current state is scoped to the Agent whose hello was accepted. The shell
    // supplies the placement of the actual displayed frame, not the requested one.
    public static bool CanCapture(int? agentStage, WpdV4StateResult? state, int? displayedPlacementSerial,
        bool screenAllowsCapture) =>
        agentStage == WpdCameraAgentProtocolV4.Stage && screenAllowsCapture && displayedPlacementSerial.HasValue &&
        state is { HoldsReadable: true, Holds.Count: 0, Capture.Allowed.Allowed: true } &&
        state.Placement.Serial == displayedPlacementSerial.Value;

    public static string? CaptureBlocker(WpdV4StateResult? state) =>
        state is { HoldsReadable: false } or { Holds.Count: > 0 } ? CameraInspectionRequired : null;
}
