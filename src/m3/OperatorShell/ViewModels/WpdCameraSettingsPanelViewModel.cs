using System.Windows.Input;
using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>
/// What the settings panel needs from the capture stage, which owns the one connection to the Agent. The panel never
/// talks to the Agent itself: a press goes through the stage's lock, and the stage reads the settings again afterwards.
/// </summary>
internal interface IWpdCameraSettingsPanelHost
{
    /// <summary>True when the stage could take a press now: a trusted Agent, a state read, the screen allowed, nothing else in flight.</summary>
    bool CanPress { get; }

    /// <summary>
    /// Sends the press that <paramref name="make"/> returns once the stage holds its Agent lock. A null result sends nothing,
    /// so a press made from a panel that has changed since the person looked is dropped instead of sent.
    /// </summary>
    Task PressAsync(Func<WpdV3CameraSettingsPress?> make);
}

/// <summary>
/// The camera settings panel of the setup screen (#416). It shows what the Agent's <c>cameraSettings</c> answer holds and
/// turns a person's press into a <see cref="WpdV3CameraSettingsPress"/>; it decides nothing. Every sentence and every
/// button name is the Agent's; whether a button or a drop-down is shown or enabled is the Agent's flag. The press names the
/// camera, the item, the place of the entry in the list the Agent sent and the serial that was on the screen, never a value.
/// </summary>
public sealed class WpdCameraSettingsPanelViewModel : ObservableObject
{
    private readonly IWpdCameraSettingsPanelHost _host;
    private readonly WpdCameraSettingsButtonViewModel[] _buttons;
    private readonly AsyncRelayCommand[] _commands;
    private WpdV3CameraSettings? _state;
    private bool? _supported;
    private bool _confirmationSeen;
    private IReadOnlyList<WpdCameraSettingsRowViewModel> _rows = [];

    internal WpdCameraSettingsPanelViewModel(IWpdCameraSettingsPanelHost host)
    {
        _host = host;
        var controls = Enum.GetValues<WpdV3CameraSettingsControl>();
        _commands = new AsyncRelayCommand[controls.Length];
        _buttons = new WpdCameraSettingsButtonViewModel[controls.Length];
        foreach (var control in controls)
        {
            var index = (int)control;
            _commands[index] = new AsyncRelayCommand(() => PressControlAsync(control), () => CanPressControl(control));
            _buttons[index] = new WpdCameraSettingsButtonViewModel(control, _commands[index]);
        }
    }

    /// <summary>False once the Agent said it has no settings screen. The panel and its buttons are then not shown.</summary>
    internal bool WantsRead => _supported != false;

    /// <summary>The Agent's last answer, or null before the first read and after a read that failed.</summary>
    internal WpdV3CameraSettings? State => _state;

    internal bool HostCanPress => _host.CanPress;

    /// <summary>The section is shown only for an Agent that has the settings screen and answered.</summary>
    public bool IsAvailable => _supported != false && _state is not null;

    public bool IsPanelOpen => _state?.Panel is not null;
    public bool Busy => _state?.Busy == true;
    public bool CaptureHeld => _state?.CaptureHeld == true;

    /// <summary>The line above the buttons.</summary>
    public string Offer => _state?.Offer ?? string.Empty;

    /// <summary>The line said after the last press or the last end of a read or a write.</summary>
    public string Notice => _state?.Notice ?? string.Empty;

    /// <summary>The stop sentence that follows the line said (the Agent's, as it is). Empty when there is none; then nothing is shown.</summary>
    public string StopNotice => _state?.StopNotice ?? string.Empty;

    public bool HasStopNotice => StopNotice.Length != 0;

    public string PanelTitle => _state?.Panel?.Title ?? string.Empty;
    public IReadOnlyList<string> Headers => _state?.Panel?.Headers ?? [];
    public IReadOnlyList<WpdCameraSettingsRowViewModel> Rows => _rows;

    /// <summary>The summary line of the picks.</summary>
    public string Summary => _state?.Panel?.Summary ?? string.Empty;

    public IReadOnlyList<WpdCameraSettingsButtonViewModel> Buttons => _buttons;

    public bool HasView => _state?.View is not null;
    public string ViewTitle => _state?.View?.Title ?? string.Empty;
    public IReadOnlyList<string> ViewLines => _state?.View?.Lines ?? [];

    /// <summary>The serial of the view on the screen; a new serial restarts the count of what has been seen of it.</summary>
    public int ViewSerial => _state?.View?.Serial ?? 0;

    /// <summary>
    /// True once the person has had every line of the confirmation in view. The view reports it; the confirm button stays off until
    /// then (the development preview's "drawn in full" rule).
    /// </summary>
    public bool ConfirmationSeen
    {
        get => _confirmationSeen;
        set
        {
            if (SetProperty(ref _confirmationSeen, value))
                _commands[(int)WpdV3CameraSettingsControl.ConfirmWrite].NotifyCanExecuteChanged();
        }
    }

    /// <summary>The screen cannot be left while the panel is open or the Agent reads or writes the cameras.</summary>
    internal bool HoldsScreen => _state is { } state && (state.Panel is not null || state.Busy || state.Step != WpdV3CameraSettingsStep.Idle);

    /// <summary>The Agent's own line above the buttons is the reason the screen is held. Empty when nothing holds it.</summary>
    internal string HoldReason => HoldsScreen ? _state!.Offer : string.Empty;

    /// <summary>Takes the answer of a read. An <c>UnsupportedOperation</c> refusal on the first read means this Agent has no settings screen.</summary>
    internal void ApplyRead(WpdV3Reply<WpdV3CameraSettings> reply)
    {
        ArgumentNullException.ThrowIfNull(reply);
        if (reply.Value is not { } state)
        {
            if (_supported != true && reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation)
                _supported = false;
            Reset();
            return;
        }

        _supported = true;
        var previousView = _state?.View;
        _state = state;
        if (previousView?.Serial != state.View?.Serial || previousView?.Confirmation != state.View?.Confirmation)
            _confirmationSeen = false;
        UpdateRows(state.Panel);
        for (var index = 0; index < _buttons.Length; index++)
            _buttons[index].Update(state.Controls.FirstOrDefault(button => button.Control == (WpdV3CameraSettingsControl)index));
        NotifyAll();
    }

    /// <summary>Forgets what was read (the Agent could not be read). Whether the Agent has the screen is kept.</summary>
    internal void Reset()
    {
        if (_state is null && _rows.Count == 0)
            return;
        _state = null;
        _confirmationSeen = false;
        _rows = [];
        foreach (var button in _buttons)
            button.Update(null);
        NotifyAll();
    }

    /// <summary>
    /// The Agent that was connected has ended and another one is connected: what was read is forgotten, and so is whether the Agent had the
    /// settings screen, which was a fact of the Agent that ended. The new Agent is asked once.
    /// </summary>
    internal void ForgetAgent()
    {
        Reset();
        _supported = null;
        NotifyAll();
    }

    /// <summary>The stage's gate changed (a press began or ended, consent changed): the commands and drop-downs are asked again.</summary>
    internal void NotifyHostChanged()
    {
        foreach (var command in _commands)
            command.NotifyCanExecuteChanged();
        foreach (var row in _rows)
            row.NotifyHostChanged();
    }

    internal AsyncRelayCommand CommandOf(WpdV3CameraSettingsControl control) => _commands[(int)control];

    private void NotifyAll()
    {
        OnPropertyChanged(string.Empty);
        NotifyHostChanged();
    }

    private void UpdateRows(WpdV3CameraSettingsPanel? panel)
    {
        if (panel is null)
        {
            _rows = [];
            return;
        }

        if (_rows.Count != panel.Rows.Count)
            _rows = panel.Rows.Select(row => new WpdCameraSettingsRowViewModel(this, row.Item)).ToArray();
        for (var index = 0; index < _rows.Count; index++)
            _rows[index].Update(panel.Rows[index]);
    }

    private bool Offered(WpdV3CameraSettingsControl control) =>
        _state?.Controls.FirstOrDefault(button => button.Control == control) is { State: { Shown: true, Enabled: true } };

    private bool CanPressControl(WpdV3CameraSettingsControl control) =>
        _host.CanPress && PressableNow(control);

    // The Agent's flags decide; the screen adds only what the Agent cannot see: that a serial to name exists, and that the whole
    // confirmation has been in view before the person can confirm it.
    private bool PressableNow(WpdV3CameraSettingsControl control) =>
        _state is { } state && Offered(control) && control switch
        {
            WpdV3CameraSettingsControl.CancelPicks or WpdV3CameraSettingsControl.PlanPicks => state.Panel is not null,
            WpdV3CameraSettingsControl.ConfirmWrite => state.View is { Confirmation: true } && _confirmationSeen,
            WpdV3CameraSettingsControl.DiscardPlan => state.View is not null,
            _ => true,
        };

    private Task PressControlAsync(WpdV3CameraSettingsControl control)
    {
        if (!CanPressControl(control) || _state is not { } shown)
            return Task.CompletedTask;
        // The press names the serial of what the person saw; it is dropped if the panel or the view moved on before it could be sent.
        var press = WpdCameraSettingsPresses.Of(control, shown);
        return _host.PressAsync(() => SameScreen(shown, control) && PressableNow(control) ? press : null);
    }

    private bool SameScreen(WpdV3CameraSettings seen, WpdV3CameraSettingsControl control) => control switch
    {
        WpdV3CameraSettingsControl.CancelPicks or WpdV3CameraSettingsControl.PlanPicks =>
            _state?.Panel?.Serial == seen.Panel?.Serial,
        WpdV3CameraSettingsControl.ConfirmWrite or WpdV3CameraSettingsControl.DiscardPlan =>
            _state?.View?.Serial == seen.View?.Serial,
        _ => true,
    };

    internal Task PickAsync(WpdCameraSettingsCellViewModel cell, WpdV3CameraSettingsItem item, int entry)
    {
        if (_state?.Panel is not { } shown || !cell.PickOffered)
            return Task.CompletedTask;
        var serial = shown.Serial;
        var alias = cell.Alias;
        return _host.PressAsync(() =>
            _state?.Panel?.Serial == serial && cell.PickOffered && cell.IsPickableEntry(entry)
                ? WpdCameraSettingsPresses.Pick(alias, item, entry, serial)
                : null);
    }

    internal Task PickSameAsAAsync(WpdV3CameraSettingsItem item, WpdCameraSettingsRowViewModel row)
    {
        if (_state?.Panel is not { } shown || !_host.CanPress || !row.SameAsAOffered)
            return Task.CompletedTask;
        var serial = shown.Serial;
        return _host.PressAsync(() =>
            _state?.Panel?.Serial == serial && row.SameAsAOffered
                ? WpdCameraSettingsPresses.PickSameAsA(item, serial)
                : null);
    }

    internal static WpdV3CameraSettingsItem? PickableItem(WpdV3CameraSettingsRowItem row) => row switch
    {
        WpdV3CameraSettingsRowItem.Iso => WpdV3CameraSettingsItem.Iso,
        WpdV3CameraSettingsRowItem.ShutterSpeed => WpdV3CameraSettingsItem.ShutterSpeed,
        WpdV3CameraSettingsRowItem.Aperture => WpdV3CameraSettingsItem.Aperture,
        WpdV3CameraSettingsRowItem.WhiteBalance => WpdV3CameraSettingsItem.WhiteBalance,
        WpdV3CameraSettingsRowItem.Metering => WpdV3CameraSettingsItem.Metering,
        _ => null,
    };
}

/// <summary>One of the eight buttons. Its name is the Agent's; it is shown when the Agent says so, and pressable when the Agent also enables it.</summary>
public sealed class WpdCameraSettingsButtonViewModel : ObservableObject
{
    private WpdV3CameraSettingsButton? _button;

    internal WpdCameraSettingsButtonViewModel(WpdV3CameraSettingsControl control, ICommand command)
    {
        Control = control;
        Command = command;
    }

    public WpdV3CameraSettingsControl Control { get; }
    public ICommand Command { get; }

    /// <summary>An identifier for automation; it is not shown or read out.</summary>
    public string AutomationId => "WpdSettings" + Control;

    public string Label => _button?.Label ?? string.Empty;
    public bool IsShown => _button?.State.Shown == true;

    internal void Update(WpdV3CameraSettingsButton? button)
    {
        _button = button;
        OnPropertyChanged(string.Empty);
    }
}

/// <summary>A row of the panel: its label, the cell of each camera, the difference mark and the "same as A" button of a row that may be picked.</summary>
public sealed class WpdCameraSettingsRowViewModel : ObservableObject
{
    private readonly WpdCameraSettingsPanelViewModel _panel;
    private readonly AsyncRelayCommand _sameAsA;
    private WpdV3CameraSettingsRow? _row;
    private IReadOnlyList<WpdCameraSettingsCellViewModel> _cells = [];

    internal WpdCameraSettingsRowViewModel(WpdCameraSettingsPanelViewModel panel, WpdV3CameraSettingsRowItem item)
    {
        _panel = panel;
        Item = item;
        _sameAsA = new AsyncRelayCommand(
            () => WpdCameraSettingsPanelViewModel.PickableItem(Item) is { } pickable
                ? _panel.PickSameAsAAsync(pickable, this) : Task.CompletedTask,
            () => _panel.HostCanPress && SameAsAOffered);
    }

    public WpdV3CameraSettingsRowItem Item { get; }
    public string Label => _row?.Label ?? string.Empty;

    /// <summary>The Agent's mark of the difference column.</summary>
    public string Difference => _row?.Difference ?? string.Empty;

    public IReadOnlyList<WpdCameraSettingsCellViewModel> Cells => _cells;

    // The panel has one cell for each registered camera, in the order of hello; the table lays out the first two beside the difference column.
    public WpdCameraSettingsCellViewModel? LeftCell => _cells.Count > 0 ? _cells[0] : null;
    public WpdCameraSettingsCellViewModel? RightCell => _cells.Count > 1 ? _cells[1] : null;

    public bool HasSameAsA => _row?.SameAsA is { State.Shown: true };
    public string SameAsALabel => _row?.SameAsA?.Label ?? string.Empty;
    public string SameAsAAutomationName => SameAsALabel.Length == 0 ? string.Empty : Label + " " + SameAsALabel;
    public ICommand SameAsACommand => _sameAsA;

    internal bool SameAsAOffered => _row?.SameAsA is { State: { Shown: true, Enabled: true } };

    internal void Update(WpdV3CameraSettingsRow row)
    {
        _row = row;
        if (_cells.Count != row.Cameras.Count)
            _cells = row.Cameras.Select(_ => new WpdCameraSettingsCellViewModel(_panel, this)).ToArray();
        for (var index = 0; index < _cells.Count; index++)
            _cells[index].Update(row.Cameras[index]);
        OnPropertyChanged(string.Empty);
        _sameAsA.NotifyCanExecuteChanged();
    }

    internal void NotifyHostChanged() => _sameAsA.NotifyCanExecuteChanged();
}

/// <summary>
/// One camera's cell of a row: a value that is only read, or a drop-down of the entries the Agent sent. Choosing an entry
/// sends its place in that list; a choice the Agent does not take is undone by the next read, which brings back the Agent's number.
/// </summary>
public sealed class WpdCameraSettingsCellViewModel : ObservableObject
{
    private readonly WpdCameraSettingsPanelViewModel _panel;
    private readonly WpdCameraSettingsRowViewModel _row;
    private WpdV3CameraSettingsCell? _cell;
    private IReadOnlyList<WpdV3CameraSettingsEntry> _entries = [];
    private int _selectedIndex = -1;

    internal WpdCameraSettingsCellViewModel(WpdCameraSettingsPanelViewModel panel, WpdCameraSettingsRowViewModel row)
    {
        _panel = panel;
        _row = row;
    }

    /// <summary>The last choice made here, for a test to wait on. A choice made while another press is in flight is dropped.</summary>
    internal Task PendingPick { get; private set; } = Task.CompletedTask;

    public string Alias => _cell?.Alias ?? string.Empty;
    public string Value => _cell?.Value ?? string.Empty;
    public string Note => _cell?.Note ?? string.Empty;
    public bool HasNote => Note.Length > 0;

    /// <summary>A row that is only read shows its value; a row that may be picked shows the drop-down.</summary>
    public bool IsReadOnly => _cell is not null && _cell.Pick is null;

    public bool IsPickShown => _cell?.Pick is { Shown: true };
    public IReadOnlyList<WpdV3CameraSettingsEntry> Entries => _entries;

    /// <summary>The Agent's reading of the drop-down: the cell's own label of the row and the camera. Nothing is added to the words.</summary>
    public string AutomationName => _row.Label + " " + Alias;

    /// <summary>
    /// The drop-down is enabled when the Agent enables it. While another press is in flight a choice is dropped (the next read
    /// brings back the Agent's number), so the drop-down keeps its keyboard focus.
    /// </summary>
    public bool PickEnabled => PickOffered;

    internal bool PickOffered => _cell?.Pick is { Shown: true, Enabled: true };

    public int SelectedIndex
    {
        get => _selectedIndex;
        set
        {
            // The drop-down clears itself when its list is replaced; the Agent's own number comes with the next read.
            if (value < 0 || value == _selectedIndex)
                return;
            _selectedIndex = value;
            OnPropertyChanged();
            if (!IsPickableEntry(value) || WpdCameraSettingsPanelViewModel.PickableItem(_row.Item) is not { } item)
            {
                RestoreAgentsChoice();
                return;
            }

            PendingPick = _panel.PickAsync(this, item, value);
        }
    }

    internal bool IsPickableEntry(int entry) => entry >= 0 && entry < _entries.Count && _entries[entry].Pickable;

    internal void Update(WpdV3CameraSettingsCell cell)
    {
        _cell = cell;
        var replaced = !_entries.SequenceEqual(cell.Entries);
        if (replaced)
            _entries = cell.Entries;
        _selectedIndex = cell.Selected ?? -1;
        OnPropertyChanged(string.Empty);
        if (replaced)
            OnPropertyChanged(nameof(SelectedIndex));
    }

    private void RestoreAgentsChoice()
    {
        _selectedIndex = _cell?.Selected ?? -1;
        OnPropertyChanged(nameof(SelectedIndex));
    }
}
