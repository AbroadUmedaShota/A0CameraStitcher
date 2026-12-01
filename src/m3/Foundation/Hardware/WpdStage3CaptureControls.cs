namespace A0CameraStitcher.M3.Foundation.Hardware;

internal static class WpdStage3CaptureControls
{
    public const string CameraInspectionRequired = "CameraInspectionRequired";

    // The current state is scoped to the Agent whose hello was accepted. The shell
    // supplies the placement of the actual displayed frame, not the requested one.
    public static bool CanCapture(int? agentStage, WpdV3StateResult? state, int? displayedPlacementSerial,
        bool screenAllowsCapture) =>
        agentStage == WpdCameraAgentProtocolV3.Stage && screenAllowsCapture && displayedPlacementSerial.HasValue &&
        state is { HoldsReadable: true, Holds.Count: 0, Capture.Allowed.Allowed: true } &&
        state.Placement.Serial == displayedPlacementSerial.Value;

    public static string? CaptureBlocker(WpdV3StateResult? state) =>
        state is { HoldsReadable: false } or { Holds.Count: > 0 } ? CameraInspectionRequired : null;
}
