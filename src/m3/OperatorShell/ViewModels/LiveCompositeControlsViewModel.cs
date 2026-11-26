using A0CameraStitcher.M3.Foundation;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>One camera's line in the level indicator placeholder.</summary>
public sealed record LevelIndicatorSlotRow(string Alias, string Mark, string Text);

/// <summary>
/// The places on the operator screen for the joined-video work: auto adjust, position steps,
/// the unverified band, the level indicator, the left/right setting difference and calibration.
/// Every control here follows one availability decision from <see cref="OperatorActionAvailability"/>
/// and, while that decision blocks it, shows the reason. This type takes no constructor argument,
/// owns no command and reaches nothing outside the screen: a press has nowhere to go.
/// </summary>
public sealed class LiveCompositeControlsViewModel : ObservableObject
{
    private OperatorActionDecision _autoAdjust = OperatorIntegrationSlots.AutoAdjust();
    private OperatorActionDecision _positionStep = OperatorIntegrationSlots.PositionStep();
    private OperatorActionDecision _recalibrate = OperatorIntegrationSlots.Recalibrate();
    private IReadOnlyList<LevelIndicatorSlotRow> _levelRows = [];
    private IReadOnlyList<string> _movableImageAliases = [];

    public LiveCompositeControlsViewModel()
    {
    }

    public bool CanAutoAdjust => _autoAdjust.Allowed;

    public string AutoAdjustDisabledReason => _autoAdjust.Allowed ? string.Empty : _autoAdjust.DisabledReason;

    public bool CanStepPosition => _positionStep.Allowed;

    public string PositionStepDisabledReason => _positionStep.Allowed ? string.Empty : _positionStep.DisabledReason;

    public bool CanRecalibrate => _recalibrate.Allowed;

    public string RecalibrateDisabledReason => _recalibrate.Allowed ? string.Empty : _recalibrate.DisabledReason;

    public string UnverifiedBandLabel => OperatorIntegrationSlots.UnverifiedBandLabel;

    public string UnverifiedBandReason => OperatorIntegrationSlots.UnverifiedBandReason;

    public string LevelIndicatorReason => OperatorIntegrationSlots.LevelIndicatorReason;

    public string SettingsDifferenceText => OperatorIntegrationSlots.SettingsDifferenceReason;

    public string SeamLineDisabledReason => OperatorIntegrationSlots.SeamLineDisabledReason;

    public IReadOnlyList<string> StepOptions { get; } =
        [OperatorIntegrationSlots.StepFineLabel, OperatorIntegrationSlots.StepCoarseLabel];

    /// <summary>One line per camera, built from the camera list (never a fixed pair of fields).</summary>
    public IReadOnlyList<LevelIndicatorSlotRow> LevelRows => _levelRows;

    /// <summary>The images that can be moved: every camera except the first, which is the reference.</summary>
    public IReadOnlyList<string> MovableImageAliases => _movableImageAliases;

    public void SetCameraAliases(IReadOnlyList<string> aliases)
    {
        ArgumentNullException.ThrowIfNull(aliases);
        _levelRows = aliases
            .Select(alias => new LevelIndicatorSlotRow(alias, "－", OperatorIntegrationSlots.LevelRowPlaceholder))
            .ToArray();
        _movableImageAliases = aliases.Skip(1).ToArray();
        OnPropertyChanged(nameof(LevelRows));
        OnPropertyChanged(nameof(MovableImageAliases));
    }

    public void Apply(OperatorActionAvailability availability)
    {
        ArgumentNullException.ThrowIfNull(availability);
        _autoAdjust = availability.AutoAdjust;
        _positionStep = availability.PositionStep;
        _recalibrate = availability.Recalibrate;
        OnPropertyChanged(nameof(CanAutoAdjust));
        OnPropertyChanged(nameof(AutoAdjustDisabledReason));
        OnPropertyChanged(nameof(CanStepPosition));
        OnPropertyChanged(nameof(PositionStepDisabledReason));
        OnPropertyChanged(nameof(CanRecalibrate));
        OnPropertyChanged(nameof(RecalibrateDisabledReason));
    }
}
