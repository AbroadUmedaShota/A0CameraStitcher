using A0CameraStitcher.M3.Foundation;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>One colour that the lines of the live grid can have: the name (a <see cref="WpdGridLineColor"/> name) and its label.</summary>
public sealed record LiveGridColorOption(string Name, string Text);

/// <summary>
/// The grid drawn over the live pictures of the capture screen (#459), to see whether a drawing lies straight. It is a display aid only:
/// nothing here is sent to a camera, and no capture, output or judgement reads it. Its settings are read from the display preferences
/// file when the screen opens and written back after every change; a file that cannot be written never stops the screen.
/// </summary>
public sealed class LiveGridViewModel : ObservableObject
{
    private readonly WpdDisplayPreferencesStore _store;
    private bool _isShown;
    private int _horizontalLineCount;
    private int _verticalLineCount;
    private int _thickness;
    private bool _showDiagonals;
    private WpdGridLineColor _color;
    private bool _isSettingsOpen;
    private bool _batching;
    private bool _dirty;

    internal LiveGridViewModel(WpdDisplayPreferencesStore store)
    {
        _store = store ?? throw new ArgumentNullException(nameof(store));
        var loaded = LoadPreferences(store).Clamped();
        _isShown = loaded.GridShown;
        _horizontalLineCount = loaded.HorizontalLines;
        _verticalLineCount = loaded.VerticalLines;
        _thickness = loaded.Thickness;
        _showDiagonals = loaded.Diagonals;
        _color = loaded.Color;
        ResetCommand = new RelayCommand(ResetToDefaults);
        OpenSettingsCommand = new RelayCommand(() => IsSettingsOpen = true);
    }

    /// <summary>The labels of the colours, in the order the picker shows them.</summary>
    public IReadOnlyList<LiveGridColorOption> ColorOptions { get; } =
    [
        new(nameof(WpdGridLineColor.White), "白"),
        new(nameof(WpdGridLineColor.Black), "黒"),
        new(nameof(WpdGridLineColor.Red), "赤"),
        new(nameof(WpdGridLineColor.LightBlue), "水色"),
        new(nameof(WpdGridLineColor.YellowGreen), "黄緑"),
    ];

    public static int MinimumLines => WpdDisplayPreferences.MinimumLines;
    public static int MaximumLines => WpdDisplayPreferences.MaximumLines;
    public static int MinimumThickness => WpdDisplayPreferences.MinimumThickness;
    public static int MaximumThickness => WpdDisplayPreferences.MaximumThickness;

    /// <summary>Puts the numbers, the colour and the diagonals back to their first values. Whether the grid is shown is not changed.</summary>
    public System.Windows.Input.ICommand ResetCommand { get; }

    /// <summary>Opens the small settings window of the grid.</summary>
    public System.Windows.Input.ICommand OpenSettingsCommand { get; }

    /// <summary>Whether the grid is drawn over the live pictures.</summary>
    public bool IsShown
    {
        get => _isShown;
        set
        {
            if (SetProperty(ref _isShown, value))
            {
                Persist();
            }
        }
    }

    /// <summary>The number of horizontal lines (1 to 99); a value outside is brought into range.</summary>
    public int HorizontalLineCount
    {
        get => _horizontalLineCount;
        set => SetCount(ref _horizontalLineCount, value, nameof(HorizontalLineCount), nameof(RowDivisions));
    }

    /// <summary>The number of vertical lines (1 to 99); a value outside is brought into range.</summary>
    public int VerticalLineCount
    {
        get => _verticalLineCount;
        set => SetCount(ref _verticalLineCount, value, nameof(VerticalLineCount), nameof(ColumnDivisions));
    }

    /// <summary>The thickness of the lines in screen pixels (1 to 10); a value outside is brought into range.</summary>
    public int Thickness
    {
        get => _thickness;
        set
        {
            var clamped = Math.Clamp(value, WpdDisplayPreferences.MinimumThickness, WpdDisplayPreferences.MaximumThickness);
            if (SetProperty(ref _thickness, clamped))
            {
                Persist();
            }
            else if (clamped != value)
            {
                // The input box shows the number that was typed; tell it that the number it should show is the one that is kept.
                OnPropertyChanged();
            }
        }
    }

    /// <summary>Whether the two diagonals are drawn.</summary>
    public bool ShowDiagonals
    {
        get => _showDiagonals;
        set
        {
            if (SetProperty(ref _showDiagonals, value))
            {
                Persist();
            }
        }
    }

    /// <summary>The colour of the lines, as the name of a <see cref="WpdGridLineColor"/>; a name that is not a colour is ignored.</summary>
    public string ColorName
    {
        get => _color.ToString();
        set
        {
            // Only the names count: Enum.TryParse would also take a number ("3") as a colour.
            if (value is null || !Enum.GetNames<WpdGridLineColor>().Contains(value, StringComparer.Ordinal))
            {
                OnPropertyChanged();
                return;
            }

            if (SetProperty(ref _color, Enum.Parse<WpdGridLineColor>(value)))
            {
                Persist();
            }
        }
    }

    /// <summary>The number of parts the picture is cut into across (vertical lines + 1).</summary>
    public int ColumnDivisions => _verticalLineCount + 1;

    /// <summary>The number of parts the picture is cut into down (horizontal lines + 1).</summary>
    public int RowDivisions => _horizontalLineCount + 1;

    /// <summary>Whether the small settings window is open. It is not remembered.</summary>
    public bool IsSettingsOpen
    {
        get => _isSettingsOpen;
        set => SetProperty(ref _isSettingsOpen, value);
    }

    /// <summary>False when the last write of the settings did not succeed. The screen does not stop for it.</summary>
    internal bool LastSaveSucceeded { get; private set; } = true;

    /// <summary>The settings as they are written to the file.</summary>
    internal WpdDisplayPreferences Preferences =>
        new(_isShown, _horizontalLineCount, _verticalLineCount, _thickness, _showDiagonals, _color);

    private static WpdDisplayPreferences LoadPreferences(WpdDisplayPreferencesStore store)
    {
        try
        {
            return store.Load();
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            return WpdDisplayPreferences.Default;
        }
    }

    private void SetCount(ref int field, int value, string name, string derived)
    {
        var clamped = Math.Clamp(value, WpdDisplayPreferences.MinimumLines, WpdDisplayPreferences.MaximumLines);
        if (SetProperty(ref field, clamped, name))
        {
            OnPropertyChanged(derived);
            Persist();
        }
        else if (clamped != value)
        {
            // The input box shows the number that was typed; tell it that the number it should show is the one that is kept.
            OnPropertyChanged(name);
        }
    }

    private void ResetToDefaults()
    {
        var first = WpdDisplayPreferences.Default;
        _batching = true;
        try
        {
            HorizontalLineCount = first.HorizontalLines;
            VerticalLineCount = first.VerticalLines;
            Thickness = first.Thickness;
            ShowDiagonals = first.Diagonals;
            ColorName = first.Color.ToString();
        }
        finally
        {
            _batching = false;
        }

        if (_dirty)
        {
            Persist();
        }
    }

    private void Persist()
    {
        if (_batching)
        {
            _dirty = true;
            return;
        }

        _dirty = false;
        try
        {
            LastSaveSucceeded = _store.Save(Preferences);
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            LastSaveSucceeded = false;
        }
    }
}
