using System.Globalization;
using System.IO;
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
    // What the output press says when the name is taken: the sequence's own sentence, and the one for the cores that are made from the clock.
    internal const string NameTakenText = "同じ名前のファイルがあります。名前か次番を変えて、もう一度［出力する］を押してください";
    internal const string NameTakenByClockText = "同じ名前のファイルがあります。上書きはしません。本体を「日付+時間」にするか、接頭辞か接尾辞を変えて、もう一度［出力する］を押してください";
    // The same, when the core is already "日付+時間": that core is not offered as a way out, so only the prefix and the suffix are named.
    internal const string NameTakenByDateTimeText = "同じ名前のファイルがあります。上書きはしません。接頭辞か接尾辞を変えて、もう一度［出力する］を押してください";
    // What the card says under the preview before any press, when the name it shows is already in the folder.
    internal const string NameTakenInFolderSequenceText = "保存先に同じ名前のファイルがあります。次番を変えてください";
    internal const string NameTakenInFolderDateText = "保存先に同じ名前のファイルがあります。本体が「日付」なので、同じ日の 2 枚目は同じ名前になります。本体を「日付+時間」にするか、接頭辞か接尾辞を変えてください";
    // The folder is one of the app's own records or settings (#456): said at the folder field and at the output press, and, for a file chosen in
    // the window of the export button, with its own verb.
    internal const string OwnFolderText = "このフォルダには出力できません。アプリとカメラ用のプログラムが使う記録や設定のフォルダです。ほかのフォルダを選んでください";
    internal const string OwnFolderExportText = "このフォルダには書き出せません。アプリとカメラ用のプログラムが使う記録や設定のフォルダです。ほかのフォルダを選んでください";
    // A folder on the way stands for another place (a symbolic link, a junction, a mount point). A folder that a program keeps in step with a
    // place outside the PC (OneDrive and the like) is taken with a warning instead (#458).
    internal const string ReparsePointText = "このフォルダには出力できません。ほかの場所につないだフォルダ（リンクやジャンクション）は使えません。ほかのフォルダを選んでください";
    internal const string SaveProblemText = "名前の決まりを保存できませんでした。アプリを閉じるまでは今の決まりで出力します。開き直すと前の決まりに戻ります";
    internal const string FolderMissingText = "保存先のフォルダが見つかりません。［変更］で選び直してください";
    // A folder of a form that is not taken (#458): a drive letter path and a \\server\share path are; the rest are not.
    internal const string NotFixedLocalText = "この形の保存先は使えません。ドライブ（C:\\ など）のフォルダか、ネットワークの共有（\\\\コンピューター名\\共有名）のフォルダを選んでください";
    internal const string AccessDeniedText = "このフォルダには書き込めません。書き込みと削除の両方ができるフォルダを選んでください";
    internal const string UnsupportedText = "このフォルダには、書いた物を確かめる形で書き込めません。ほかのフォルダを選んでください";
    internal const string ThisComputerShareText = "この PC 自身の共有を通したフォルダは使えません。ドライブ（C:\\ など）から同じフォルダを選んでください";
    // What the output press says when the written file did not read back as the composite, or the write did not finish in time. The file
    // of the name is never made then.
    internal const string NotVerifiedText = "書いたファイルを読み直したところ、中身が合いませんでした。その名前のファイルは作っていません。もう一度［出力する］を押してください";
    internal const string TimedOutText = "時間内に書き終わりませんでした。その名前のファイルは作っていません。保存先を確かめて、もう一度［出力する］を押してください";
    // #469: the write stopped because the destination's drive has no room left. Nothing of that name was made. The sentence follows the
    // press's own "could not be written" sentence, so it does not say that again.
    internal const string DestinationFullText = "保存先の空きが足りません。その名前のファイルは作っていません。保存先の空きを増やすか、［変更］で別の保存先を選んでから、もう一度［出力する］を押してください";
    // The same for the ［書き出す］ press, whose file is chosen in a dialog.
    internal const string DestinationFullSaveText = "保存先の空きが足りないため、書き出せませんでした。その名前のファイルは作っていません。保存先の空きを増やすか、別の保存先を選んでから、もう一度［書き出す］を押してください";
    // The warnings under the folder row (#458). None of them stops the output.
    internal const string RemovableWarningText = "保存先は取り外せるドライブです。出力が終わるまで抜かないでください";
    internal const string NetworkWarningText = "保存先はネットワークの先です。つながりが切れると出力できません";
    internal const string SyncedWarningText = "保存先は PC の外へ同期されるフォルダです";
    internal const string LateWarningText = "保存先を時間内に確かめられませんでした。［出力する］を押した時にもう一度確かめます";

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
    private string _saveProblem = string.Empty;
    private bool _nameTaken;
    // The path of the name that was looked at last, or null when there was none to look at (no folder, a name with a problem, the core
    // with the time). One look runs at a time; a change made while it runs is looked at when it comes back.
    private string? _lookedPath;
    private bool _nameLookRunning;
    private bool _nameLookAgain;
    // What the last look at the folder found: whether it answered that the folder can be used, its warnings, and whether it did not
    // answer within the preview limit. The folder picker starts from the folder only when it was found.
    private bool _folderReachable;
    private WpdExportWarnings _folderWarnings;
    private bool _folderLate;
    private bool _choosing;
    private bool _firstOutputWarned;
    private string? _nextNumberDraft;
    private bool _editable = true;
    private Func<DateTime> _clock;

    internal WpdExportNamingViewModel(WpdExportPreferencesStore store, Func<string, WpdExportFailure?> folderProblem,
        Func<DateTime>? clock = null, Func<string, WpdExportFolderCheck>? folderCheck = null,
        Func<string, WpdExportFailure?>? formProblem = null)
    {
        _store = store ?? throw new ArgumentNullException(nameof(store));
        FolderProblem = folderProblem ?? throw new ArgumentNullException(nameof(folderProblem));
        FolderCheck = folderCheck ?? (folder => new WpdExportFolderCheck(FolderProblem(folder)));
        FormProblem = formProblem ?? (_ => null);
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
        _changeFolder = new RelayCommand(ChangeFolder, () => _editable && !_choosing && ChooseFolder is not null);
        LookAtSavedFolder();
        LookAtName(force: true);
    }

    /// <summary>The window's folder picker: it takes the present folder (or null) and returns the chosen one, or null when it was cancelled.</summary>
    internal Func<string?, string?>? ChooseFolder { get; set; }

    /// <summary>The check of a chosen folder; null is no problem. The review service's own check unless a test replaces it.</summary>
    internal Func<string, WpdExportFailure?> FolderProblem { get; set; }

    /// <summary>
    /// The full check of a folder with its warnings (the review service's <c>CheckFolder</c>). It touches the folder, so it is called on a
    /// thread of its own (<see cref="WpdExportLooks"/>); without one given, it is <see cref="FolderProblem"/> with no warnings.
    /// </summary>
    internal Func<string, WpdExportFolderCheck> FolderCheck { get; set; }

    /// <summary>The check of a folder's form and of the app's own folders by name; it touches nothing and is called on the window's thread.</summary>
    internal Func<string, WpdExportFailure?> FormProblem { get; set; }

    /// <summary>
    /// Whether a file or a folder is at a path. Called on a thread of its own when the name or the folder changes; a test gives one that
    /// does not answer, to see that the window is not held.
    /// </summary>
    internal Func<string, bool> NameLook { get; set; } = ExistsAt;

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

    /// <summary>
    /// The sentence under the preview when that name cannot be used; empty when it can. A name that is already in the folder is said here
    /// before any press, with the sentence of the core (the sequence: change the next number; the date: the second file of a day has the same
    /// name). The core with the time has no sentence: its name moves on with the clock. Whether the file is there is looked at when the card
    /// changes and when the clock's name is made again, never when this property is read.
    /// </summary>
    public string NameProblem => ProblemOf(WpdExportNaming.NameOf(_rule, _clock()), _folder) ?? TakenSentence();

    public bool HasNameProblem => NameProblem.Length > 0;

    public string FolderText => _folder ?? FolderNotChosenText;

    public bool HasFolder => _folder is not null;

    /// <summary>The sentence under the folder row when the last folder that was chosen could not be taken; empty otherwise.</summary>
    public string FolderMessage => _folderMessage;

    public bool HasFolderMessage => _folderMessage.Length > 0;

    /// <summary>
    /// The warnings of the folder in use, one to a line: a removable drive, a network share, a folder synced outside the PC, or a folder
    /// that did not answer in time. Empty when there are none. A warning never stops the output.
    /// </summary>
    public string FolderWarning => string.Join("\n", WarningSentences());

    public bool HasFolderWarning => FolderWarning.Length > 0;

    /// <summary>True when the last look at the folder in use answered that it can be used.</summary>
    internal bool FolderReachable => _folderReachable;

    /// <summary>The sentence under the card when the rule or the folder could not be saved; empty while the last save went through.</summary>
    public string SaveProblem => _saveProblem;

    public bool HasSaveProblem => _saveProblem.Length > 0;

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

    /// <summary>
    /// Makes the preview again at the clock's time. Whether a file of that name is in the folder is looked at again only when the name or
    /// the folder changed since the last look (#458): a look may go to a network, so it is not made at every read of the state.
    /// </summary>
    internal void Refresh()
    {
        var preview = MakePreview();
        if (preview != _preview)
        {
            _preview = preview;
            OnPropertyChanged(nameof(Preview));
            OnPropertyChanged(nameof(NameProblem));
            OnPropertyChanged(nameof(HasNameProblem));
        }
        // A read of the state never waits for the look: its answer is shown when it comes.
        LookAtName(force: false, TimeSpan.Zero);
    }

    /// <summary>
    /// The sentence said once after the first output into a removable drive or a network share after the app was started (#458); empty
    /// for any other folder and after it was said.
    /// </summary>
    internal string TakeFirstOutputWarning()
    {
        if (_firstOutputWarned)
            return string.Empty;
        var sentence = (_folderWarnings & WpdExportWarnings.Removable) != 0 ? RemovableWarningText
            : (_folderWarnings & WpdExportWarnings.Network) != 0 ? NetworkWarningText
            : null;
        if (sentence is null)
            return string.Empty;
        _firstOutputWarned = true;
        return sentence;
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

    /// <summary>
    /// The sentence for a failed write or a folder that cannot be taken. The core names which sentence a taken name gets: the date cores are
    /// told to change the core or the prefix and suffix, and the date and time core only the prefix and suffix; without a core (or with the sequence) it is the sequence's sentence.
    /// </summary>
    internal static string FailureText(WpdExportFailure failure, WpdExportNameCore? core = null) => failure switch
    {
        WpdExportFailure.NameTaken => core switch
        {
            WpdExportNameCore.Date => NameTakenByClockText,
            WpdExportNameCore.DateTime => NameTakenByDateTimeText,
            _ => NameTakenText,
        },
        WpdExportFailure.FolderMissing => FolderMissingText,
        WpdExportFailure.NotFixedLocal => NotFixedLocalText,
        WpdExportFailure.ReparsePoint => ReparsePointText,
        WpdExportFailure.OwnFolder => OwnFolderText,
        WpdExportFailure.AccessDenied => AccessDeniedText,
        WpdExportFailure.Unsupported => UnsupportedText,
        WpdExportFailure.NotVerified => NotVerifiedText,
        WpdExportFailure.TimedOut => TimedOutText,
        WpdExportFailure.ThisComputerShare => ThisComputerShareText,
        WpdExportFailure.DestinationFull => DestinationFullText,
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

    // The path of the name the card shows, when there is one to look at: a folder is chosen, the name has no problem, and the core is not
    // the one with the time (its name moves on with the clock, and it has no sentence for a taken name).
    private string? PathToLookAt()
    {
        if (_folder is null || _rule.Core == WpdExportNameCore.DateTime)
            return null;
        var name = WpdExportNaming.NameOf(_rule, _clock());
        if (ProblemOf(name, _folder) is not null)
            return null;
        try
        {
            return Path.Combine(_folder, name.FileName);
        }
        catch (ArgumentException)
        {
            return null;
        }
    }

    // Looks whether a file of the name the card shows is in the folder, when the name or the folder changed since the last look, or when
    // forced (a file was just written under a name that stays). The look runs on a thread of its own; its answer is shown at once when it
    // comes within the screen's wait, later when it comes within the preview limit, and a look that does not answer leaves the name as
    // not taken: the press looks again when it writes.
    private void LookAtName(bool force) => LookAtName(force, WpdExportTimeouts.ScreenWait);

    private void LookAtName(bool force, TimeSpan screenWait)
    {
        var path = PathToLookAt();
        if (path is null)
        {
            _lookedPath = null;
            SetNameTaken(false);
            return;
        }
        if (!force && path == _lookedPath)
            return;
        _lookedPath = path;
        SetNameTaken(false);
        if (_nameLookRunning)
        {
            _nameLookAgain = true;
            return;
        }

        _nameLookRunning = true;
        var look = NameLook;
        string looked = path;
        RunLook(() => SafeNameLook(look, looked), screenWait, taken => NameAnswered(looked, taken), () => { },
            taken => NameAnswered(looked, taken));
    }

    private void NameAnswered(string path, bool taken)
    {
        _nameLookRunning = false;
        if (path == _lookedPath)
            SetNameTaken(taken);
        if (_nameLookAgain)
        {
            _nameLookAgain = false;
            LookAtName(force: true, TimeSpan.Zero);
        }
    }

    private void SetNameTaken(bool taken)
    {
        if (taken == _nameTaken)
            return;
        _nameTaken = taken;
        OnPropertyChanged(nameof(NameProblem));
        OnPropertyChanged(nameof(HasNameProblem));
    }

    private static bool SafeNameLook(Func<string, bool> look, string path)
    {
        try
        {
            return look(path);
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            return false;
        }
    }

    // A file or a folder at the path. A path that cannot be looked into is not taken.
    private static bool ExistsAt(string path)
    {
        try
        {
            return File.Exists(path) || Directory.Exists(path);
        }
        catch (Exception exception) when (exception is ArgumentException or NotSupportedException or IOException or UnauthorizedAccessException)
        {
            return false;
        }
    }

    private static WpdExportFolderCheck SafeFolderCheck(Func<string, WpdExportFolderCheck> check, string folder)
    {
        try
        {
            return check(folder);
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            return new WpdExportFolderCheck(WpdExportFailure.Other);
        }
    }

    // Runs a look on a thread of its own. Its answer is given at once when it comes within screenWait; otherwise the window goes on, and
    // the answer is given on the window's thread when it comes within the preview limit. When it does not, late is called, and afterLate
    // is given the answer if it ever comes.
    private static void RunLook<T>(Func<T> look, TimeSpan screenWait, Action<T> answered, Action late, Action<T> afterLate)
    {
        var task = WpdExportLooks.Start(look);
        if (task.Wait(screenWait))
        {
            answered(task.Result);
            return;
        }
        _ = AnswerLaterAsync(task, screenWait, answered, late, afterLate);
    }

    private static async Task AnswerLaterAsync<T>(Task<T> task, TimeSpan waited, Action<T> answered, Action late, Action<T> afterLate)
    {
        var finished = await Task.WhenAny(task, Task.Delay(WpdExportTimeouts.Preview - waited)).ConfigureAwait(true);
        if (finished == task)
        {
            answered(await task.ConfigureAwait(true));
            return;
        }
        late();
        afterLate(await task.ConfigureAwait(true));
    }

    // The folder kept from the last time: its warnings are looked at once when the card is made. A folder that cannot be used is not said
    // here (the press says it, as before); a folder that does not answer in time is said to be not checked.
    private void LookAtSavedFolder()
    {
        if (_folder is not { } saved)
            return;
        var check = FolderCheck;
        RunLook(() => SafeFolderCheck(check, saved), WpdExportTimeouts.ScreenWait, answer => SavedFolderAnswered(saved, answer),
            () =>
            {
                if (_folder != saved || _folderReachable)
                    return;
                _folderLate = true;
                NotifyFolderWarning();
            },
            answer => SavedFolderAnswered(saved, answer));
    }

    private void SavedFolderAnswered(string saved, WpdExportFolderCheck answer)
    {
        if (_folder != saved)
            return;
        _folderLate = false;
        _folderReachable = answer.Failure is null;
        _folderWarnings = answer.Failure is null ? answer.Warnings : WpdExportWarnings.None;
        NotifyFolderWarning();
    }

    private IEnumerable<string> WarningSentences()
    {
        if (_folder is null)
            yield break;
        if (_folderLate)
            yield return LateWarningText;
        if ((_folderWarnings & WpdExportWarnings.Removable) != 0)
            yield return RemovableWarningText;
        if ((_folderWarnings & WpdExportWarnings.Network) != 0)
            yield return NetworkWarningText;
        if ((_folderWarnings & WpdExportWarnings.Synced) != 0)
            yield return SyncedWarningText;
    }

    private void NotifyFolderWarning()
    {
        OnPropertyChanged(nameof(FolderWarning));
        OnPropertyChanged(nameof(HasFolderWarning));
    }

    private string TakenSentence() => !_nameTaken ? string.Empty : _rule.Core switch
    {
        WpdExportNameCore.Sequence => NameTakenInFolderSequenceText,
        WpdExportNameCore.Date => NameTakenInFolderDateText,
        _ => string.Empty,
    };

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
        LookAtName(force: true);
        OnPropertyChanged(string.Empty);
        NotifyCommands();
        Save();
    }

    // The folder is checked on a thread of its own (#458): its form and the app's own folders by name first, here, then the whole check.
    // A folder that answers within the screen's wait is taken or refused at once; one that answers later is taken or refused then, with
    // the change button off meanwhile; one that does not answer within the preview limit is taken with a warning, and the write checks it
    // again. A refusal that comes after that puts back the folder that was in use.
    private void ChangeFolder()
    {
        if (!_editable || _choosing || ChooseFolder is not { } choose || choose(_folderReachable ? _folder : null) is not { } chosen)
            return;
        if (FormProblem(chosen) is { } formProblem)
        {
            SetFolderMessage(FailureText(formProblem));
            return;
        }

        var previous = (Folder: _folder, Reachable: _folderReachable, Warnings: _folderWarnings, Late: _folderLate);
        var check = FolderCheck;
        _choosing = true;
        RunLook(() => SafeFolderCheck(check, chosen), WpdExportTimeouts.ScreenWait,
            answer =>
            {
                _choosing = false;
                TakeChosenFolder(chosen, answer);
                NotifyCommands();
            },
            () =>
            {
                _choosing = false;
                SetFolder(chosen, reachable: false, WpdExportWarnings.None, late: true);
                NotifyCommands();
            },
            answer =>
            {
                if (_folder != chosen || !_folderLate)
                    return;
                if (answer.Failure is { } problem)
                {
                    SetFolder(previous.Folder, previous.Reachable, previous.Warnings, previous.Late);
                    SetFolderMessage(FailureText(problem));
                    return;
                }
                _folderLate = false;
                _folderReachable = true;
                _folderWarnings = answer.Warnings;
                NotifyFolderWarning();
            });
        if (_choosing)
            NotifyCommands();
    }

    private void TakeChosenFolder(string chosen, WpdExportFolderCheck answer)
    {
        if (answer.Failure is { } problem)
        {
            // A folder that cannot be taken changes nothing: the one that was chosen before stays.
            SetFolderMessage(FailureText(problem));
            return;
        }
        SetFolder(chosen, reachable: true, answer.Warnings, late: false);
    }

    private void SetFolder(string? folder, bool reachable, WpdExportWarnings warnings, bool late)
    {
        _folder = folder;
        _folderMessage = string.Empty;
        _folderReachable = reachable;
        _folderWarnings = warnings;
        _folderLate = late;
        LookAtName(force: true);
        OnPropertyChanged(string.Empty);
        Save();
    }

    private void SetFolderMessage(string message)
    {
        _folderMessage = message;
        OnPropertyChanged(nameof(FolderMessage));
        OnPropertyChanged(nameof(HasFolderMessage));
    }

    private void NotifyCommands()
    {
        _digitsDown.NotifyCanExecuteChanged();
        _digitsUp.NotifyCanExecuteChanged();
        _numberDown.NotifyCanExecuteChanged();
        _numberUp.NotifyCanExecuteChanged();
        _changeFolder.NotifyCanExecuteChanged();
    }

    // A save that fails does not change the rule in memory, which is still the one in use, and the next change saves again. The card says
    // so under itself until a save goes through.
    private void Save()
    {
        var problem = _store.Save(new WpdExportPreferences(_folder, _rule)) ? string.Empty : SaveProblemText;
        if (problem == _saveProblem)
            return;
        _saveProblem = problem;
        OnPropertyChanged(nameof(SaveProblem));
        OnPropertyChanged(nameof(HasSaveProblem));
    }
}
