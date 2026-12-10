using System.Windows.Input;
using A0CameraStitcher.M3.Foundation;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>
/// The naming rule card of the capture stage: the prefix, the core, the suffix, the digits and the next number of the file name that
/// the output button writes, and the folder it writes to. It only shows and forwards: the name, its checks and the folder's checks are
/// the Foundation's (<see cref="WpdExportNaming"/>, the review service's folder check), and the preview is made by the same function
/// that makes the name when the file is written.
/// </summary>
public sealed class WpdExportNamingViewModel : ObservableObject
{
    internal const string FolderNotChosenText = "保存先を選んでください";
    internal const string InvalidCharacterText = "名前に使えない文字があります（\\ / : * ? \" < > |）";
    internal const string ReservedNameText = "この名前は Windows では使えません";
    internal const string TooLongText = "名前が長すぎます";
    internal const string NameTakenText = "同じ名前のファイルがあります。名前か次番を変えて、もう一度［出力する］を押してください";
    internal const string FolderMissingText = "保存先のフォルダが見つかりません。［変更］で選び直してください";
    internal const string NotFixedLocalText = "この PC の内蔵ドライブのフォルダだけ選べます";

    internal const string SequenceLabel = "連番";
    internal const string DateLabel = "日付";
    internal const string DateTimeLabel = "日付+時間";

    private readonly WpdExportPreferencesStore _store;
    private readonly RelayCommand _digitsDown;
    private readonly RelayCommand _digitsUp;
    private readonly RelayCommand _numberDown;
    private readonly RelayCommand _numberUp;
    private readonly RelayCommand _changeFolder;
    private WpdExportNamingRule _rule;
    private string? _folder;
    private string _folderMessage = string.Empty;
    private string _preview = string.Empty;
    private bool _editable = true;
    private Func<DateTime> _clock;

    internal WpdExportNamingViewModel(WpdExportPreferencesStore store, Func<string, WpdExportFailure?> folderProblem,
        Func<DateTime>? clock = null)
    {
        _store = store ?? throw new ArgumentNullException(nameof(store));
        FolderProblem = folderProblem ?? throw new ArgumentNullException(nameof(folderProblem));
        _clock = clock ?? (() => DateTime.Now);

        var loaded = _store.Load();
        _rule = loaded.Rule.Normalized();
        _folder = string.IsNullOrWhiteSpace(loaded.Folder) ? null : loaded.Folder;
        _preview = MakePreview();
        _digitsDown = new RelayCommand(() => SetDigits(_rule.Digits - 1), () => _editable && _rule.Digits > WpdExportNamingRule.MinimumDigits);
        _digitsUp = new RelayCommand(() => SetDigits(_rule.Digits + 1), () => _editable && _rule.Digits < WpdExportNamingRule.MaximumDigits);
        _numberDown = new RelayCommand(() => SetNextNumber(_rule.NextNumber - 1), () => _editable && _rule.NextNumber > 1);
        _numberUp = new RelayCommand(() => SetNextNumber(_rule.NextNumber + 1),
            () => _editable && _rule.NextNumber < WpdExportNamingRule.MaximumNumber);
        _changeFolder = new RelayCommand(ChangeFolder, () => _editable && ChooseFolder is not null);
    }

    /// <summary>The window's folder picker: it takes the present folder (or null) and returns the chosen one, or null when it was cancelled.</summary>
    internal Func<string?, string?>? ChooseFolder { get; set; }

    /// <summary>The check of a chosen folder; null is no problem. The review service's own check unless a test replaces it.</summary>
    internal Func<string, WpdExportFailure?> FolderProblem { get; set; }

    /// <summary>The clock the name is made at, for the preview and for the press.</summary>
    internal Func<DateTime> Clock
    {
        get => _clock;
        set
        {
            _clock = value ?? throw new ArgumentNullException(nameof(value));
            Refresh();
        }
    }

    internal WpdExportNamingRule Rule => _rule;
    internal string? Folder => _folder;
    internal DateTime Now() => _clock();

    public IReadOnlyList<string> CoreOptions { get; } = [SequenceLabel, DateLabel, DateTimeLabel];

    public string SelectedCore
    {
        get => _rule.Core switch
        {
            WpdExportNameCore.Date => DateLabel,
            WpdExportNameCore.DateTime => DateTimeLabel,
            _ => SequenceLabel,
        };
        set
        {
            var core = value switch
            {
                DateLabel => WpdExportNameCore.Date,
                DateTimeLabel => WpdExportNameCore.DateTime,
                SequenceLabel => WpdExportNameCore.Sequence,
                _ => _rule.Core,
            };
            if (core == _rule.Core)
                return;
            Apply(_rule with { Core = core });
        }
    }

    public string Prefix
    {
        get => _rule.Prefix;
        set
        {
            value ??= string.Empty;
            if (value != _rule.Prefix)
                Apply(_rule with { Prefix = value });
        }
    }

    public string Suffix
    {
        get => _rule.Suffix;
        set
        {
            value ??= string.Empty;
            if (value != _rule.Suffix)
                Apply(_rule with { Suffix = value });
        }
    }

    /// <summary>The digits and the next number are the sequence's own: they are shown only while the core is the sequence.</summary>
    public bool IsSequence => _rule.Core == WpdExportNameCore.Sequence;

    public int Digits => _rule.Digits;
    public int NextNumber => _rule.NextNumber;

    public ICommand DigitsDownCommand => _digitsDown;
    public ICommand DigitsUpCommand => _digitsUp;
    public ICommand NextNumberDownCommand => _numberDown;
    public ICommand NextNumberUpCommand => _numberUp;
    public ICommand ChangeFolderCommand => _changeFolder;

    /// <summary>The name that is written if the output button is pressed now, made by the same function as the written name.</summary>
    public string Preview => _preview;

    /// <summary>The sentence under the preview when that name cannot be used; empty when it can.</summary>
    public string NameProblem => ProblemOf(WpdExportNaming.NameOf(_rule, _clock()), _folder) ?? string.Empty;

    public bool HasNameProblem => NameProblem.Length > 0;

    public string FolderText => _folder ?? FolderNotChosenText;

    public bool HasFolder => _folder is not null;

    /// <summary>The sentence under the folder row when the last folder that was chosen could not be taken; empty otherwise.</summary>
    public string FolderMessage => _folderMessage;

    public bool HasFolderMessage => _folderMessage.Length > 0;

    /// <summary>False while the stage is at work (a capture, a save): nothing of the card can be changed then.</summary>
    public bool IsEditable => _editable;

    internal void SetEditable(bool editable)
    {
        if (_editable == editable)
            return;
        _editable = editable;
        OnPropertyChanged(nameof(IsEditable));
        NotifyCommands();
    }

    /// <summary>Makes the preview again at the clock's time. A name with a time changes with it; the others stay as they were.</summary>
    internal void Refresh()
    {
        var preview = MakePreview();
        if (preview == _preview)
            return;
        _preview = preview;
        OnPropertyChanged(nameof(Preview));
        OnPropertyChanged(nameof(NameProblem));
        OnPropertyChanged(nameof(HasNameProblem));
    }

    /// <summary>The rule after a file was written: a sequence moves to its next number. It is kept at once.</summary>
    internal void AfterExport() => Apply(WpdExportNaming.AfterExport(_rule));

    /// <summary>The sentence for a problem of a name, or of the whole path with the folder; null when there is none.</summary>
    internal static string? ProblemText(WpdExportNameProblem problem) => problem switch
    {
        WpdExportNameProblem.InvalidCharacter => InvalidCharacterText,
        WpdExportNameProblem.ReservedName => ReservedNameText,
        WpdExportNameProblem.TooLong => TooLongText,
        _ => null,
    };

    internal static string FailureText(WpdExportFailure failure) => failure switch
    {
        WpdExportFailure.NameTaken => NameTakenText,
        WpdExportFailure.FolderMissing => FolderMissingText,
        WpdExportFailure.NotFixedLocal => NotFixedLocalText,
        _ => WpdCaptureStageViewModel.SaveUnavailable,
    };

    /// <summary>The problem of the name, then of its path under the folder when one is chosen; null when the name can be written.</summary>
    internal static string? ProblemOf(WpdExportName name, string? folder)
    {
        if (ProblemText(name.Problem) is { } text)
            return text;
        return folder is not null && WpdExportNaming.PathTooLong(folder, name.FileName) ? TooLongText : null;
    }

    private string MakePreview() => WpdExportNaming.NameOf(_rule, _clock()).FileName;

    private void SetDigits(int digits) => Apply(_rule with
    {
        Digits = Math.Clamp(digits, WpdExportNamingRule.MinimumDigits, WpdExportNamingRule.MaximumDigits),
    });

    private void SetNextNumber(int number) => Apply(_rule with { NextNumber = Math.Clamp(number, 1, WpdExportNamingRule.MaximumNumber) });

    private void Apply(WpdExportNamingRule rule)
    {
        _rule = rule;
        _preview = MakePreview();
        OnPropertyChanged(string.Empty);
        NotifyCommands();
        Save();
    }

    private void ChangeFolder()
    {
        if (!_editable || ChooseFolder is not { } choose || choose(_folder) is not { } chosen)
            return;
        if (FolderProblem(chosen) is { } problem)
        {
            // A folder that cannot be taken changes nothing: the one that was chosen before stays.
            _folderMessage = FailureText(problem);
            OnPropertyChanged(nameof(FolderMessage));
            OnPropertyChanged(nameof(HasFolderMessage));
            return;
        }

        _folder = chosen;
        _folderMessage = string.Empty;
        OnPropertyChanged(string.Empty);
        Save();
    }

    private void NotifyCommands()
    {
        _digitsDown.NotifyCanExecuteChanged();
        _digitsUp.NotifyCanExecuteChanged();
        _numberDown.NotifyCanExecuteChanged();
        _numberUp.NotifyCanExecuteChanged();
        _changeFolder.NotifyCanExecuteChanged();
    }

    // A save that fails is not shown: the rule in memory is still the one in use, and the next change saves again.
    private void Save() => _store.Save(new WpdExportPreferences(_folder, _rule));
}
