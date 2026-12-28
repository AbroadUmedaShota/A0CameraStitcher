using A0CameraStitcher.M3.Foundation;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>One camera's line in the level indicator placeholder.</summary>
public sealed record LevelIndicatorSlotRow(string Alias, string Mark, string Text);

/// <summary>One camera's line of the level indicator of the joined video: where the camera is (the camera program's words for it) and the sentence under it.</summary>
public sealed record JoinedLevelRow(string Alias, string Position, string Text);

/// <summary>
/// The places on the operator screen for the joined-video work: auto adjust, position steps,
/// the unverified band, the level indicator, the left/right setting difference and calibration.
/// Every control here follows one availability decision from <see cref="OperatorActionAvailability"/>
/// and, while that decision blocks it, shows the reason. This type takes no constructor argument,
/// owns no command and reaches nothing outside the screen: a press has nowhere to go.
/// </summary>
/// <remarks>
/// Once the joined video of the camera program is on the screen (<see cref="ApplyJoined"/>), the same places show what
/// it said: the band rows, the level lines, the words for the movable cameras and the step sizes, byte for byte, and the one
/// decision for the hand steps replaces the placeholder's. Until then, and after the joined video is dropped, they are the
/// placeholders. What is pressed, and where the press goes, is not in this type.
/// </remarks>
public sealed class LiveCompositeControlsViewModel : ObservableObject
{
    private OperatorActionDecision _autoAdjust = OperatorIntegrationSlots.AutoAdjust();
    private OperatorActionDecision _positionStep = OperatorIntegrationSlots.PositionStep();
    private OperatorActionDecision _recalibrate = OperatorIntegrationSlots.Recalibrate();
    private IReadOnlyList<LevelIndicatorSlotRow> _levelRows = [];
    private IReadOnlyList<string> _movableImageAliases = [];
    private LiveCompositeStatus? _joined;
    private LiveHandStepTable? _joinedTable;
    private bool _hasJoinedDecision;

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
        [OperatorIntegrationSlots.StepFineLabel, OperatorIntegrationSlots.StepCoarseLabel, OperatorIntegrationSlots.StepPixelLabel];

    /// <summary>One line per camera, built from the camera list (never a fixed pair of fields).</summary>
    public IReadOnlyList<LevelIndicatorSlotRow> LevelRows => _levelRows;

    /// <summary>The images that can be moved: every camera except the first, which is the reference.</summary>
    public IReadOnlyList<string> MovableImageAliases => _movableImageAliases;

    /// <summary>True while the joined video of the camera program is on the screen, and these places show what it said.</summary>
    public bool IsJoinedViewActive => _joined is not null;

    /// <summary>The rows of the band under the joined video, in the order they came. The first is always the "not verified" row.</summary>
    public IReadOnlyList<LiveCompositeRow> BandRows => _joined?.Rows ?? [];

    /// <summary>One line per camera of the joined video, with the camera program's words for where it is.</summary>
    public IReadOnlyList<JoinedLevelRow> JoinedLevelRows =>
        _joined?.Levels.Select(level => new JoinedLevelRow(level.Alias, level.Position, level.Text)).ToArray() ?? [];

    /// <summary>The images that can be moved, with the camera program's words for each.</summary>
    public IReadOnlyList<LiveHandStepCamera> JoinedMovableCameras => _joined?.MovableCameras ?? [];

    /// <summary>The step sizes, with the camera program's sentence for each amount.</summary>
    public IReadOnlyList<LiveHandStepOption> JoinedStepSizes => _joinedTable?.Sizes ?? [];

    /// <summary>
    /// Shows the joined video of the camera program: what its newest state said, the table of hand steps it offers, and the
    /// one decision for the hand steps (made where the press is made). A null status is a state that is not there yet, that
    /// could not be read, or that is not to be shown (the camera program is not trusted, contact was lost, an answer did not come): the
    /// band, the level lines, the words for the cameras and the step sizes are empty and the decision says why.
    /// </summary>
    public void ApplyJoined(LiveCompositeStatus? status, LiveHandStepTable? table, OperatorActionDecision positionStep)
    {
        ArgumentNullException.ThrowIfNull(positionStep);
        _joined = status;

        // The step sizes are the camera program's words too: with no status there is nothing of it to show.
        _joinedTable = status is null ? null : table;
        _positionStep = positionStep;
        _hasJoinedDecision = true;
        OnPropertyChanged(nameof(IsJoinedViewActive));
        OnPropertyChanged(nameof(BandRows));
        OnPropertyChanged(nameof(JoinedLevelRows));
        OnPropertyChanged(nameof(JoinedMovableCameras));
        OnPropertyChanged(nameof(JoinedStepSizes));
        OnPropertyChanged(nameof(CanStepPosition));
        OnPropertyChanged(nameof(PositionStepDisabledReason));
    }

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
        if (!_hasJoinedDecision)
        {
            // Once the joined video decides the hand steps, the placeholder's decision is not put back.
            _positionStep = availability.PositionStep;
        }

        _recalibrate = availability.Recalibrate;
        OnPropertyChanged(nameof(CanAutoAdjust));
        OnPropertyChanged(nameof(AutoAdjustDisabledReason));
        OnPropertyChanged(nameof(CanStepPosition));
        OnPropertyChanged(nameof(PositionStepDisabledReason));
        OnPropertyChanged(nameof(CanRecalibrate));
        OnPropertyChanged(nameof(RecalibrateDisabledReason));
    }
}
