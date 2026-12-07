namespace A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// What a screen may ask of the one-button calibration. The Agent says which choices exist and which of them can be
/// pressed; this class adds the two things that only the app knows (the stage of the Agent whose hello was accepted, and
/// whether the screen allows an action now) and nothing more. It decides nothing about the calibration: it does not read
/// a verdict, a mark or a number, and it has no sentence.
/// </summary>
internal static class WpdCalibrationControls
{
    // The calibration is scoped to the Agent whose hello was accepted. A press of the calibration is possible only for an
    // Agent of stage 3, with the choice offered and enabled by the Agent, and with the screen allowing it.
    public static bool CanPress(
        int? agentStage,
        WpdV3Calibration? calibration,
        WpdV3RecalibrationAction action,
        bool screenAllowsAction) =>
        agentStage == WpdCameraAgentProtocolV3.Stage &&
        screenAllowsAction &&
        calibration is not null &&
        calibration.Choices.Any(choice => choice.Action == action && choice.Enabled);

    // The choice as the Agent offered it (its words, its reason, its safe mark), or null when the Agent offers none.
    public static WpdV3CalibrationChoice? ChoiceOf(WpdV3Calibration? calibration, WpdV3RecalibrationAction action) =>
        calibration?.Choices.FirstOrDefault(choice => choice.Action == action);

    // The mark for the title bar: the Agent's own words, shown when it gave some and never decided here.
    public static string? ChipText(WpdV3Calibration? calibration) =>
        calibration is { InForce.Chip.Length: > 0 } ? calibration.InForce.Chip : null;
}
