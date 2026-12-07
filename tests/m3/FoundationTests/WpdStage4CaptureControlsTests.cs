using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The capture gate of the stage 4 screen is the stage 3 gate on the version four state. It is read on every state
/// sample, so a state added to the sample set is covered without a name here.
/// </summary>
static class WpdStage4CaptureControlsTests
{
    public static Task CaptureUsesOnlyTheCurrentStage4StateAsync()
    {
        var allowed = 0;
        var refused = 0;
        foreach (var (name, state) in WpdCameraAgentV4ReviewResultTests.AllStates())
        {
            var shown = state.Placement.Serial;
            var expected = state is { HoldsReadable: true, Holds.Count: 0, Capture.Allowed.Allowed: true };
            Check.Equal(expected, WpdStage4CaptureControls.CanCapture(4, state, shown, true));
            foreach (int? stage in new int?[] { null, 0, 1, 2, 3, 5 })
            {
                Check.False(WpdStage4CaptureControls.CanCapture(stage, state, shown, true), $"{name}: only an accepted stage 4 hello allows capture.");
            }

            Check.False(WpdStage4CaptureControls.CanCapture(4, state, shown, false), $"{name}: the screen that is not the capture screen cannot capture.");
            Check.False(WpdStage4CaptureControls.CanCapture(4, state, shown + 1, true), $"{name}: a different placement is not the position the operator saw.");
            Check.False(WpdStage4CaptureControls.CanCapture(4, state, null, true), $"{name}: no displayed placement is not permission.");
            Check.False(WpdStage4CaptureControls.CanCapture(4, null, shown, true), "No state means no permission.");

            var blocker = state is { HoldsReadable: false } or { Holds.Count: > 0 } ? WpdStage4CaptureControls.CameraInspectionRequired : null;
            Check.Equal(blocker ?? string.Empty, WpdStage4CaptureControls.CaptureBlocker(state) ?? string.Empty);

            // While the flow is open the Agent refuses the capture, so the gate is shut without the screen knowing the flow.
            if (state.Calibration.Phase != WpdV4CalibrationPhase.Idle)
            {
                Check.False(WpdStage4CaptureControls.CanCapture(4, state, shown, true), $"{name}: no capture while the calibration flow is open.");
            }

            if (expected)
            {
                allowed++;
            }
            else
            {
                refused++;
            }
        }

        Check.True(allowed >= 1 && refused >= 1, "The sample set has states that allow the capture and states that do not.");
        return Task.CompletedTask;
    }
}
