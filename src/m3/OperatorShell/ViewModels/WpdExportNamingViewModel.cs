using System.Globalization;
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
    private string? _nextNumberDraft;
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

    /// <summary>
    /// The text of the next number box: what is being typed there, or the next number itself when nothing is. Typed text that is a whole
    /// number from 1 to the maximum becomes the next number at once and is kept, as every change of the card is. Any other text (empty, 0,
    /// past the maximum, anything that is not a digit) changes nothing: it stays in the box until <see cref="EndNextNumberEdit"/>, and it is
    /// never rounded to another number. Full-width digits are read as the same digits.
    /// </summary>
    public string NextNumberText
    {
        get => _nextNumberDraft ?? FormatNumber(_rule.NextNumber);
        set
        {
            if (!_editable)
            {
                // Nothing of the card can be changed while the stage is at work: the box shows the next number again.
                _nextNumberDraft = null;
                OnPropertyChanged(nameof(NextNumberText));
                return;
            }

            _nextNumberDraft = value ?? string.Empty;
            if (ParseNextNumber(_nextNumberDraft) is { } number && number != _rule.NextNumber)
                Apply(_rule with { NextNumber = number }, keepNextNumberDraft: true);
        }
    }

    /// <summary>The most characters the next number box takes: the digits of the maximum.</summary>
    public int NextNumberMaxLength => NextNumberLength;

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
        if (!editable && _nextNumberDraft is not null)
        {
            // What was being typed is dropped; the box shows the next number in use.
            _nextNumberDraft = null;
            OnPropertyChanged(nameof(NextNumberText));
        }

        NotifyCommands();
    }

    /// <summary>
    /// Ends the typing in the next number box (the box was left, or Enter was pressed): the box shows the next number in use again. A number
    /// that was typed correctly is already the next number; anything else is dropped.
    /// </summary>
    internal void EndNextNumberEdit()
    {
        if (_nextNumberDraft is null)
            return;
        _nextNumberDraft = null;
        OnPropertyChanged(nameof(NextNumberText));
    }

    /// <summary>
    /// The next number that a text of the box stands for, or null when it stands for none: only digits (half-width or full-width), with a
    /// value from 1 to the maximum. Signs, spaces, separators and other characters make it none.
    /// </summary>
    internal static int? ParseNextNumber(string? text)
    {
        if (string.IsNullOrEmpty(text))
            return null;
        long value = 0;
        foreach (var character in text)
        {
            int digit = character switch
            {
                >= '0' and <= '9' => character - '0',
                >= '０' and <= '９' => character - '０',
                _ => -1,
            };
            if (digit < 0)
                return null;
            value = value * 10 + digit;
            if (value > WpdExportNamingRule.MaximumNumber)
                return null;
        }

        return value >= 1 ? (int)value : null;
    }

    /// <summary>
    /// Whether a paste into the next number box fits in it whole. The box keeps the first line of a paste and would cut what is past its
    /// length, which would make another number than the one pasted; such a paste is refused instead.
    /// </summary>
    internal static bool PasteFitsNextNumberBox(string current, int selectionStart, int selectionLength, string pasted)
    {
        var lineEnd = pasted.IndexOfAny(['\r', '\n']);
        var firstLine = lineEnd >= 0 ? pasted[..lineEnd] : pasted;
        var start = Math.Clamp(selectionStart, 0, current.Length);
        var length = Math.Clamp(selectionLength, 0, current.Length - start);
        return current.Length - length + firstLine.Length <= NextNumberLength;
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

    private static readonly int NextNumberLength = FormatNumber(WpdExportNamingRule.MaximumNumber).Length;

    private static string FormatNumber(int number) => number.ToString(CultureInfo.InvariantCulture);

    // Every change of the rule drops what was being typed in the next number box (the buttons, the move after a written file), except the
    // change made by that typing itself, which keeps the text as it was typed.
    private void Apply(WpdExportNamingRule rule, bool keepNextNumberDraft = false)
    {
        if (!keepNextNumberDraft)
            _nextNumberDraft = null;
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
