using System.IO;
using System.Security.Cryptography;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// One press of the output button: the result is adopted and written into the folder of the naming rule card, under the name the card
// shows (#443). Every sentence below is the one the owner was shown. The tests keep to temporary folders: each stage is built on a
// synthetic LocalAppData folder, so its naming rule and its folder are kept there and never in the real settings folder.
internal static partial class WpdCaptureStageContracts
{
    private const string OutputNotWritten = "この合成画像を採用しましたが、書き出せませんでした。";
    private static readonly DateTime OutputClock = new(2026, 12, 10, 9, 8, 7);

    private static bool SameItems<T>(IEnumerable<T> actual, params T[] expected) => actual.SequenceEqual(expected);

    private sealed class OneStepRig : IDisposable
    {
        public required WpdCaptureStageViewModel Stage { get; init; }
        public required DirectoryInfo Root { get; init; }
        public required DirectoryInfo Folder { get; init; }
        public required WpdV3CaptureResult Result { get; init; }
        public WpdV3StateResult? Ended { get; init; }
        public List<string> Saved { get; } = [];
        public int WindowChoices { get; set; }
        public WpdExportNamingViewModel Naming => Stage.ExportNaming;
        public string CompositeSha => Result.Images.Single(image => image.Role == WpdV3ImageRole.Composite).Sha256;

        public List<string> FileNames() => Directory.GetFiles(Folder.FullName).Select(path => Path.GetFileName(path)!).Order().ToList();

        public bool WasWrittenFromTheComposite(string name) =>
            string.Equals(Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(Path.Combine(Folder.FullName, name)))), CompositeSha,
                StringComparison.OrdinalIgnoreCase);

        public async Task PressOutputAsync() => await ((AsyncRelayCommand)Stage.OutputCommand).ExecuteAsync(null);

        public void ChooseFolder(string? path = null)
        {
            Naming.ChooseFolder = _ => path ?? Folder.FullName;
            Naming.ChangeFolderCommand.Execute(null);
        }

        public void Dispose()
        {
            Stage.Close();
            Root.Delete(recursive: true);
            if (Folder.Exists)
                Folder.Delete(recursive: true);
        }
    }

    // A stage on a synthetic root that shows a composite result with a warning and the output choice. The folder is not chosen yet.
    private static async Task<OneStepRig> OneStepRigAsync(string runId = "run-111-5")
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-one-step-output-");
        var folder = Directory.CreateTempSubdirectory("a0-wpd-one-step-folder-");
        var client = new FakeClient();
        client.AcceptHello();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        stage.SetScreenAllowsActions(true);
        stage.ExportNaming.Clock = () => OutputClock;
        var ended = EndedWithRun(root.FullName, runId, out var result);
        var rig = new OneStepRig { Stage = stage, Root = root, Folder = folder, Result = result, Ended = ended };
        stage.ChooseExportFile = () =>
        {
            rig.WindowChoices++;
            return null;
        };
        stage.FileSaved = rig.Saved.Add;
        await stage.ApplyStateAsync(ended);
        return rig;
    }

    private static async Task OneStepOutputAllAsync()
    {
        await OneStepOutputWritesTheFileAsync();
        await OneStepOutputStopsAndTheNextPressWritesAsync();
        await OneStepOutputNameProblemsAsync();
        await OneStepOutputKeepsTheWindowPathAndOneCameraAsync();
        await OneStepNamingCardAsync();
        await OneStepNamingCardKeepsItsRuleAsync();
        await OneStepNamingCardFolderChoiceAsync();
        Console.WriteLine("  wpd-one-step-output: written files, stops, names, the card and its folder");
        await NextNumberInputAllAsync();
    }

    private static async Task OneStepOutputWritesTheFileAsync()
    {
        using var rig = await OneStepRigAsync();
        var stage = rig.Stage;
        rig.ChooseFolder();
        Check.True(stage.ShowOutput && stage.OutputCommand.CanExecute(null), "A result with a warning is still offered for output.");
        Check.Equal(0, rig.FileNames().Count);
        Check.Equal("A0_0001.jpg", rig.Naming.Preview);

        await rig.PressOutputAsync();

        Check.Equal(0, rig.WindowChoices);
        Check.True(SameItems(rig.FileNames(), "A0_0001.jpg"), "One press writes the one file under the name the card showed.");
        Check.True(rig.WasWrittenFromTheComposite("A0_0001.jpg"), "The file is the verified composite: its SHA-256 is the record's.");
        Check.Equal("出力しました: A0_0001.jpg", stage.Notice);
        Check.True(stage.HasAcceptedReview, "The result was adopted by the same press.");
        Check.Equal(2, rig.Naming.NextNumber);
        Check.Equal("A0_0002.jpg", rig.Naming.Preview);
        Check.True(SameItems(rig.Saved, Path.Combine(rig.Folder.FullName, "A0_0001.jpg")), "The saved file is told to the shell's list.");
        Check.False(stage.OutputCommand.CanExecute(null), "A result that was written from this screen is not written again.");
        await rig.PressOutputAsync();
        Check.True(rig.FileNames().Count == 1 && rig.Saved.Count == 1 && rig.Naming.NextNumber == 2, "A second press changes nothing.");
        Check.True(stage.ExportCommand.CanExecute(null), "The window route stays for an adopted result.");

        // A new result is written again, and a date and time name does not move the number.
        var next = EndedWithRun(rig.Root.FullName, "run-111-6", out _);
        stage.RetakeCommand.Execute(null);
        await stage.ApplyStateAsync(next);
        Check.True(stage.OutputCommand.CanExecute(null), "A new result can be output again.");
        await rig.PressOutputAsync();
        Check.True(SameItems(rig.FileNames(), "A0_0001.jpg", "A0_0002.jpg"), "The next result is written under the next number.");
        Check.Equal(3, rig.Naming.NextNumber);

        // The press is not automatic and the card is still while it works.
        var next2 = EndedWithRun(rig.Root.FullName, "run-111-7", out _);
        stage.RetakeCommand.Execute(null);
        await stage.ApplyStateAsync(next2);
        rig.Naming.SelectedCore = "日付+時間";
        Check.Equal("A0_20261210-090807.jpg", rig.Naming.Preview);
        Check.Equal(2, rig.FileNames().Count);
        var editableDuringTheWrite = new List<bool>();
        stage.FileSaved = path =>
        {
            editableDuringTheWrite.Add(rig.Naming.IsEditable || rig.Naming.ChangeFolderCommand.CanExecute(null) ||
                                       rig.Naming.DigitsUpCommand.CanExecute(null) || rig.Naming.NextNumberUpCommand.CanExecute(null));
            rig.Saved.Add(path);
        };
        await rig.PressOutputAsync();
        Check.True(rig.FileNames().Contains("A0_20261210-090807.jpg"), "A name with the time is written with the time of the press.");
        Check.True(SameItems(editableDuringTheWrite, false), "Nothing of the card can be changed while the output works.");
        Check.True(rig.Naming.IsEditable && rig.Naming.ChangeFolderCommand.CanExecute(null), "The card is changed again afterwards.");
        Check.Equal(3, rig.Naming.NextNumber);
    }

    // Every stop keeps the adoption, says one sentence, leaves the number where it was, and the same button writes once it is fixed.
    private static async Task OneStepOutputStopsAndTheNextPressWritesAsync()
    {
        // The folder is not chosen.
        using (var rig = await OneStepRigAsync())
        {
            await rig.PressOutputAsync();
            Check.Equal(OutputNotWritten + "保存先を選んでください", rig.Stage.Notice);
            Check.True(rig.Stage.HasAcceptedReview && rig.Naming.NextNumber == 1 && rig.Saved.Count == 0 && rig.WindowChoices == 0,
                "The adoption stays, the number is not used and the save window is not opened.");
            Check.True(rig.Stage.OutputCommand.CanExecute(null), "The same button is offered again.");
            rig.ChooseFolder();
            await rig.PressOutputAsync();
            Check.Equal("出力しました: A0_0001.jpg", rig.Stage.Notice);
            Check.True(rig.WasWrittenFromTheComposite("A0_0001.jpg") && rig.Naming.NextNumber == 2, "Choosing the folder and pressing again writes.");
        }

        // A file of that name is there: it stops, nothing is replaced, and no name is made up.
        using (var rig = await OneStepRigAsync())
        {
            rig.ChooseFolder();
            byte[] other = [0xff, 0xd8, 9, 9, 9, 0xff, 0xd9];
            var taken = Path.Combine(rig.Folder.FullName, "A0_0001.jpg");
            File.WriteAllBytes(taken, other);
            await rig.PressOutputAsync();
            Check.Equal(OutputNotWritten + "同じ名前のファイルがあります。名前か次番を変えて、もう一度［出力する］を押してください", rig.Stage.Notice);
            Check.True(File.ReadAllBytes(taken).SequenceEqual(other), "The file that was there is not changed.");
            Check.True(SameItems(rig.FileNames(), "A0_0001.jpg") && rig.Saved.Count == 0, "No other file is written under another name.");
            Check.True(rig.Stage.HasAcceptedReview && rig.Naming.NextNumber == 1, "The adoption stays and the number does not move.");
            Check.True(rig.Stage.OutputCommand.CanExecute(null), "The same button is offered again.");
            rig.Naming.NextNumberUpCommand.Execute(null);
            await rig.PressOutputAsync();
            Check.Equal("出力しました: A0_0002.jpg", rig.Stage.Notice);
            Check.True(rig.WasWrittenFromTheComposite("A0_0002.jpg") && File.ReadAllBytes(taken).SequenceEqual(other),
                "Changing the number writes the result and still leaves the other file alone.");
            Check.Equal(3, rig.Naming.NextNumber);
        }

        // The folder is gone.
        using (var rig = await OneStepRigAsync())
        {
            rig.ChooseFolder();
            rig.Folder.Delete(recursive: true);
            await rig.PressOutputAsync();
            Check.Equal(OutputNotWritten + "保存先のフォルダが見つかりません。［変更］で選び直してください", rig.Stage.Notice);
            Check.True(rig.Stage.HasAcceptedReview && rig.Naming.NextNumber == 1 && rig.Saved.Count == 0, "The adoption stays and the number does not move.");
            Directory.CreateDirectory(rig.Folder.FullName);
            await rig.PressOutputAsync();
            Check.Equal("出力しました: A0_0001.jpg", rig.Stage.Notice);
            Check.True(rig.WasWrittenFromTheComposite("A0_0001.jpg"), "The folder is back and the next press writes.");
        }
    }

    private static async Task OneStepOutputNameProblemsAsync()
    {
        using var rig = await OneStepRigAsync();
        rig.ChooseFolder();
        var naming = rig.Naming;
        const string Invalid = "名前に使えない文字があります（\\ / : * ? \" < > |）";

        naming.Prefix = "a:";
        Check.Equal(Invalid, naming.NameProblem);
        Check.True(naming.HasNameProblem, "The card says so under the preview.");
        await rig.PressOutputAsync();
        Check.Equal(OutputNotWritten + Invalid, rig.Stage.Notice);
        Check.True(rig.FileNames().Count == 0 && rig.Stage.HasAcceptedReview && naming.NextNumber == 1, "Nothing is written; the adoption stays.");

        naming.Prefix = " ";
        Check.Equal("この名前は Windows では使えません", naming.NameProblem);
        await rig.PressOutputAsync();
        Check.Equal(OutputNotWritten + "この名前は Windows では使えません", rig.Stage.Notice);

        naming.Prefix = new string('a', 260);
        Check.Equal("名前が長すぎます", naming.NameProblem);
        await rig.PressOutputAsync();
        Check.Equal(OutputNotWritten + "名前が長すぎます", rig.Stage.Notice);

        // A name that is short enough alone, but not together with the folder, is the same sentence.
        naming.Prefix = new string('b', 240);
        Check.Equal("名前が長すぎます", naming.NameProblem);
        await rig.PressOutputAsync();
        Check.Equal(OutputNotWritten + "名前が長すぎます", rig.Stage.Notice);
        Check.True(rig.FileNames().Count == 0, "No name problem wrote a file.");

        naming.Prefix = "A0_";
        Check.False(naming.HasNameProblem, "A name without a problem has no sentence.");
        await rig.PressOutputAsync();
        Check.Equal("出力しました: A0_0001.jpg", rig.Stage.Notice);
        Check.True(rig.WasWrittenFromTheComposite("A0_0001.jpg"), "The same button writes once the name is fixed.");
    }

    // The window route and the one-camera result are as they were.
    private static async Task OneStepOutputKeepsTheWindowPathAndOneCameraAsync()
    {
        using (var rig = await OneStepRigAsync())
        {
            var stage = rig.Stage;
            Check.False(stage.ExportCommand.CanExecute(null), "Before the adoption there is no export.");
            await rig.PressOutputAsync();
            Check.True(stage.ExportCommand.CanExecute(null), "After the adoption the window route is offered.");
            var destination = Path.Combine(rig.Folder.FullName, "chosen-in-window.jpg");
            stage.ChooseExportFile = () => destination;
            await ((AsyncRelayCommand)stage.ExportCommand).ExecuteAsync(null);
            Check.Equal("書き出しました", stage.Notice);
            Check.True(File.ReadAllBytes(destination).Length > 0 && rig.WasWrittenFromTheComposite("chosen-in-window.jpg"),
                "The window route writes the verified composite where the window said.");
            Check.Equal(1, rig.Naming.NextNumber);
        }

        var (oneStage, oneRoot, ended) = OneResultStage("one-camera-state-saved");
        try
        {
            await oneStage.ApplyStateAsync(ended);
            Check.True(!oneStage.ShowOutput && !oneStage.OutputCommand.CanExecute(null), "A result of one camera has no output.");
        }
        finally
        {
            oneStage.Close();
            oneRoot.Delete(recursive: true);
        }
    }

    private static async Task OneStepNamingCardAsync()
    {
        using var rig = await OneStepRigAsync();
        var naming = rig.Naming;
        var raised = new List<string?>();
        naming.PropertyChanged += (_, args) => raised.Add(args.PropertyName);

        // The first values.
        Check.True(naming.Prefix == "A0_" && naming.Suffix.Length == 0 && naming.SelectedCore == "連番" && naming.Digits == 4 && naming.NextNumber == 1,
            "The first rule is A0_, no suffix, a sequence of four digits from 1.");
        Check.True(naming.IsSequence && SameItems(naming.CoreOptions, "連番", "日付", "日付+時間"), "The three kinds are offered.");
        Check.Equal("A0_0001.jpg", naming.Preview);
        Check.Equal("保存先を選んでください", naming.FolderText);

        naming.Suffix = "_x";
        Check.Equal("A0_0001_x.jpg", naming.Preview);
        Check.True(raised.Contains(nameof(WpdExportNamingViewModel.Preview)) || raised.Contains(string.Empty), "The preview is told to change.");

        // The kinds: the digits and the next number are the sequence's only.
        naming.SelectedCore = "日付";
        Check.True(!naming.IsSequence && naming.Preview == "A0_20261210_x.jpg", "A date name has no number.");
        naming.SelectedCore = "日付+時間";
        Check.True(!naming.IsSequence && naming.Preview == "A0_20261210-090807_x.jpg", "A date and time name has the time.");
        naming.SelectedCore = "連番";
        Check.True(naming.IsSequence && naming.Preview == "A0_0001_x.jpg", "Back to the sequence.");
        naming.SelectedCore = "ほか";
        Check.Equal("連番", naming.SelectedCore);

        // The ends of the digits (2 to 6) and of the next number (from 1).
        Check.False(naming.NextNumberDownCommand.CanExecute(null), "The next number does not go below 1.");
        for (var step = 0; step < 6; step++)
            naming.DigitsDownCommand.Execute(null);
        Check.True(naming.Digits == 2 && !naming.DigitsDownCommand.CanExecute(null) && naming.Preview == "A0_01_x.jpg", "The digits stop at 2.");
        for (var step = 0; step < 6; step++)
            naming.DigitsUpCommand.Execute(null);
        Check.True(naming.Digits == 6 && !naming.DigitsUpCommand.CanExecute(null) && naming.Preview == "A0_000001_x.jpg", "The digits stop at 6.");
        naming.NextNumberUpCommand.Execute(null);
        naming.NextNumberUpCommand.Execute(null);
        Check.True(naming.NextNumber == 3 && naming.NextNumberDownCommand.CanExecute(null) && naming.Preview == "A0_000003_x.jpg", "The next number moves by one.");
        naming.NextNumberDownCommand.Execute(null);
        Check.Equal(2, naming.NextNumber);

        // The preview follows the clock when the state is read.
        naming.SelectedCore = "日付+時間";
        // The clock moves on by itself: setting another clock would already make the preview again.
        var now = OutputClock;
        naming.Clock = () => now;
        raised.Clear();
        now = OutputClock.AddSeconds(5);
        await rig.Stage.ApplyStateAsync(State("state-initial"));
        Check.Equal("A0_20261210-090812_x.jpg", naming.Preview);
        Check.True(raised.Contains(nameof(WpdExportNamingViewModel.Preview)), "A read of the state renews the preview that has the time.");

        // Nothing can be pressed or typed while the card is held still.
        naming.ChooseFolder = _ => null;
        naming.SetEditable(false);
        Check.False(naming.IsEditable || naming.ChangeFolderCommand.CanExecute(null) || naming.DigitsUpCommand.CanExecute(null) ||
                    naming.DigitsDownCommand.CanExecute(null) || naming.NextNumberUpCommand.CanExecute(null) ||
                    naming.NextNumberDownCommand.CanExecute(null), "The buttons are off while the stage is at work.");
        naming.SetEditable(true);
        Check.True(naming.DigitsUpCommand.CanExecute(null) == (naming.Digits < 6), "They are back afterwards.");
    }

    // The rule and the folder are kept at every change and read again by the next stage on the same folder.
    private static async Task OneStepNamingCardKeepsItsRuleAsync()
    {
        using var rig = await OneStepRigAsync();
        var naming = rig.Naming;
        rig.ChooseFolder();
        naming.Prefix = "Plan-";
        naming.Suffix = "-v2";
        naming.DigitsUpCommand.Execute(null);
        naming.NextNumberUpCommand.Execute(null);
        naming.NextNumberUpCommand.Execute(null);
        naming.SelectedCore = "日付";
        naming.SelectedCore = "連番";

        var client = new FakeClient();
        var again = new WpdCaptureStageViewModel(client, rig.Root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        try
        {
            var read = again.ExportNaming;
            Check.True(read.Prefix == "Plan-" && read.Suffix == "-v2" && read.SelectedCore == "連番" && read.Digits == 5 && read.NextNumber == 3,
                "The rule is read back as it was left.");
            Check.Equal(rig.Folder.FullName, read.Folder ?? string.Empty);
            Check.Equal(rig.Folder.FullName, read.FolderText);
            Check.Equal("Plan-00003-v2.jpg", read.Preview);
        }
        finally
        {
            again.Close();
        }

        // The next number moved by a written file is kept too.
        await rig.PressOutputAsync();
        Check.Equal("出力しました: Plan-00003-v2.jpg", rig.Stage.Notice);
        var third = new WpdCaptureStageViewModel(new FakeClient(), rig.Root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        try
        {
            Check.Equal(4, third.ExportNaming.NextNumber);
        }
        finally
        {
            third.Close();
        }
    }

    private static async Task OneStepNamingCardFolderChoiceAsync()
    {
        using var rig = await OneStepRigAsync();
        var naming = rig.Naming;
        var asked = new List<string?>();
        string? answer = null;
        naming.ChooseFolder = present =>
        {
            asked.Add(present);
            return answer;
        };
        Check.True(naming.ChangeFolderCommand.CanExecute(null), "The change button is offered.");

        // Cancelled: nothing changes.
        naming.ChangeFolderCommand.Execute(null);
        Check.True(naming.Folder is null && !naming.HasFolderMessage && naming.FolderText == "保存先を選んでください", "A cancelled choice changes nothing.");

        // A folder of a form that is not taken (a device path; a share is taken since #458), and one that is not there: refused with a
        // sentence, and the folder stays.
        answer = @"\\?\" + rig.Folder.FullName;
        naming.ChangeFolderCommand.Execute(null);
        Check.True(naming.Folder is null && naming.FolderMessage ==
                "この形の保存先は使えません。ドライブ（C:\\ など）のフォルダか、ネットワークの共有（\\\\コンピューター名\\共有名）のフォルダを選んでください",
            "A folder of a form that is not taken is not taken.");
        answer = Path.Combine(rig.Folder.FullName, "not-there");
        naming.ChangeFolderCommand.Execute(null);
        Check.True(naming.Folder is null && naming.FolderMessage == "保存先のフォルダが見つかりません。［変更］で選び直してください",
            "A folder that is not there is not taken.");

        // A usable one is taken, the message goes, and the next choice starts from it.
        answer = rig.Folder.FullName;
        naming.ChangeFolderCommand.Execute(null);
        Check.True(naming.Folder == rig.Folder.FullName && !naming.HasFolderMessage && naming.HasFolder, "A usable folder is taken.");
        answer = @"\\?\" + rig.Folder.FullName;
        naming.ChangeFolderCommand.Execute(null);
        Check.Equal(rig.Folder.FullName, naming.Folder ?? string.Empty);
        Check.True(naming.HasFolderMessage, "A refused choice after a good one keeps the good one and says why.");
        Check.True(SameItems<string?>(asked, null, null, null, null, rig.Folder.FullName), "The picker is given the folder that is chosen now, or nothing.");

        naming.SetEditable(false);
        naming.ChangeFolderCommand.Execute(null);
        Check.Equal(5, asked.Count);
        naming.SetEditable(true);
        await Task.CompletedTask;
    }
}
