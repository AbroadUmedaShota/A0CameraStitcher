using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The words and buttons of the capture screen that were added or changed for the second part of the review fixes (#453): the button that
// checks a composite again, the reason under the output button once the result is output, the naming card's warning when its rule cannot be
// kept, the card's sentences about a name that is already in the folder (before a press and after it), and the sentence for a folder that
// cannot be used because a reparse point is on its way. Called from ReviewWindowAllAsync, so it runs with --wpd-capture-screen. Every window is
// off screen and runs on a fake Agent; every folder is a temporary one. Nothing here presses a real camera.
internal static partial class WpdCaptureStageContracts
{
    private const string NameTakenInFolderSequence = "保存先に同じ名前のファイルがあります。次番を変えてください";
    private const string NameTakenInFolderDate =
        "保存先に同じ名前のファイルがあります。本体が「日付」なので、同じ日の 2 枚目は同じ名前になります。本体を「日付+時間」にするか、接頭辞か接尾辞を変えてください";
    private const string NameTakenAfterPressByClock =
        "同じ名前のファイルがあります。上書きはしません。本体を「日付+時間」にするか、接頭辞か接尾辞を変えて、もう一度［出力する］を押してください";
    private const string NameTakenAfterPressByDateTime =
        "同じ名前のファイルがあります。上書きはしません。接頭辞か接尾辞を変えて、もう一度［出力する］を押してください";
    private const string NameTakenAfterPressSequence = "同じ名前のファイルがあります。名前か次番を変えて、もう一度［出力する］を押してください";
    // Since #458 a folder synced outside the PC is taken with a warning; only a folder that stands for another place is refused.
    private const string ReparsePointFolderSentence =
        "このフォルダには出力できません。ほかの場所につないだフォルダ（リンクやジャンクション）は使えません。ほかのフォルダを選んでください";
    private const string OwnFolderChosenSentence =
        "このフォルダには出力できません。アプリとカメラ用のプログラムが使う記録や設定のフォルダです。ほかのフォルダを選んでください";
    private const string OwnFolderWindowSentence =
        "このフォルダには書き出せません。アプリとカメラ用のプログラムが使う記録や設定のフォルダです。ほかのフォルダを選んでください";
    private const string NamingSaveProblemSentence =
        "名前の決まりを保存できませんでした。アプリを閉じるまでは今の決まりで出力します。開き直すと前の決まりに戻ります";

    private static async Task ReviewTextsAllAsync()
    {
        await ReviewTextsRecheckButtonAsync();
        await ReviewTextsOutputDoneReasonAsync();
        await ReviewTextsNamingSaveProblemAsync();
        await ReviewTextsNamingSaveProblemWindowAsync();
        await ReviewTextsNameTakenBeforeThePressAsync();
        await ReviewTextsNameTakenAfterThePressAsync();
        await ReviewTextsReparsePointFolderAsync();
        await ReviewTextsOwnFolderAsync();
        await ReviewTextsOutputWithoutAdoptionAsync();
    }

    // The button is there while a composite is unchecked and nowhere else. It reads the files again, sends nothing, and once the composite
    // is checked the button and the reason are gone and the output is offered.
    private static async Task ReviewTextsRecheckButtonAsync()
    {
        var client = new FakeClient();
        var (window, stage, _, root) = await FocusWindowAsync(client);
        FileStream? held = null;
        try
        {
            window.UpdateLayout();
            Check.False(VisualDescendants<Button>(window).Any(button => button.IsVisible &&
                    AutomationProperties.GetAutomationId(button) == "WpdRecheckReview"),
                "Without a result there is no button to check it again.");

            held = ResultVerifyHoldLock(root);
            await stage.ApplyStateAsync(EndedWithRun(root.FullName, "run-111-5", out _));
            window.UpdateLayout();
            var button = Named<Button>(window, "WpdCaptureStage_RecheckReview");
            Check.True(stage.IsResultPanelVisible && stage.ShowRecheckReview && !stage.OutputCommand.CanExecute(null),
                "A composite that could not be checked is on the screen and cannot be output.");
            Check.True(button.IsVisible && Equals(button.Content, "もう一度確かめる") &&
                    AutomationProperties.GetAutomationId(button) == "WpdRecheckReview" && ReferenceEquals(button.Command, stage.RecheckReviewCommand) &&
                    button.Command.CanExecute(null),
                "The button to check it again is shown and can be pressed.");
            Check.True(stage.Notice.Contains("［もう一度確かめる］", StringComparison.Ordinal),
                "The reason names the button that is shown.");
            var calls = client.Calls.Count;

            // Still locked: the check fails again, the button stays, and nothing is sent.
            await ((AsyncRelayCommand)stage.RecheckReviewCommand).ExecuteAsync(null);
            window.UpdateLayout();
            Check.True(button.IsVisible && stage.ShowRecheckReview && !stage.OutputCommand.CanExecute(null),
                "A check that fails again leaves the button and the reason.");

            held.Dispose();
            held = null;
            await ((AsyncRelayCommand)stage.RecheckReviewCommand).ExecuteAsync(null);
            window.UpdateLayout();
            Check.True(stage.OutputCommand.CanExecute(null) && !stage.ShowRecheckReview && !button.IsVisible,
                "Once the composite is checked the output is offered and the button is gone.");
            Check.Equal(string.Empty, stage.Notice);
            Check.Equal(calls, client.Calls.Count);
        }
        finally
        {
            held?.Dispose();
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine("  wpd-capture-screen the button that checks the composite again is shown only while it is unchecked and sends nothing");
    }

    // After a result is output, the reason that the output button does nothing now is under it, in the same panel. It is not there before.
    private static async Task ReviewTextsOutputDoneReasonAsync()
    {
        var client = new FakeClient();
        var (window, stage, _, root) = await FocusWindowAsync(client);
        var folder = Directory.CreateTempSubdirectory("a0-wpd-output-done-");
        try
        {
            var canvas = (Grid)window.FindName("RootCanvas");
            var reason = Named<TextBlock>(window, "WpdCaptureStage_OutputDoneReason");
            stage.ExportNaming.Clock = () => OutputClock;
            stage.ExportNaming.ChooseFolder = _ => folder.FullName;
            stage.ExportNaming.ChangeFolderCommand.Execute(null);
            await stage.ApplyStateAsync(EndedWithRun(root.FullName, "run-111-5", out _));
            window.UpdateLayout();
            Check.True(stage.IsResultPanelVisible && stage.OutputCommand.CanExecute(null), "A result is on the screen and can be output.");
            Check.True(!stage.HasOutputDoneReason && !reason.IsVisible && stage.OutputDoneReason.Length == 0, "Before the output there is no reason.");

            await ((AsyncRelayCommand)stage.OutputCommand).ExecuteAsync(null);
            window.UpdateLayout();
            Check.True(Directory.GetFiles(folder.FullName, "*.jpg").Length == 1, "The output wrote one file.");
            Check.True(stage.HasOutputDoneReason && stage.OutputDoneReason == WpdCaptureStageViewModel.OutputDoneText &&
                    stage.OutputDoneReason == "この結果は出力済みです。もう 1 枚残す時は［書き出す］を使ってください",
                "The reason is the sentence that was shown to the owner.");
            Check.True(reason.IsVisible && reason.Text == stage.OutputDoneReason, "The reason is shown.");

            var output = VisualDescendants<Button>(window).First(button =>
                button.IsVisible && ReferenceEquals(button.Command, stage.OutputCommand) && Equals(button.Content, "出力する"));
            var outputBox = output.TransformToAncestor(canvas).TransformBounds(new Rect(0, 0, output.ActualWidth, output.ActualHeight));
            var reasonBox = reason.TransformToAncestor(canvas).TransformBounds(new Rect(0, 0, reason.ActualWidth, reason.ActualHeight));
            Check.True(ReferenceEquals(AncestorOf<StackPanel>(output), AncestorOf<StackPanel>(reason)) && reasonBox.Top >= outputBox.Bottom - 0.5,
                $"The reason is in the panel of the output button and under it ({reasonBox} under {outputBox}).");
            Check.Equal(1, ReviewWindowVisibleCopies(window, stage.OutputDoneReason));
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
            folder.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-capture-screen the reason that the output button does nothing now is under it once the result is output");
    }

    // A file where the folder of the naming rule's own file should be: nothing can be saved until it is gone.
    private static void ReviewTextsBlockTheRulesFile(DirectoryInfo root)
    {
        var blocked = Path.Combine(root.FullName, "A0CameraStitcher", "operator-wpd-preferences");
        Directory.CreateDirectory(Path.GetDirectoryName(blocked)!);
        if (Directory.Exists(blocked))
            Directory.Delete(blocked, recursive: true);
        File.WriteAllBytes(blocked, [1]);
    }

    private static void ReviewTextsUnblockTheRulesFile(DirectoryInfo root) =>
        File.Delete(Path.Combine(root.FullName, "A0CameraStitcher", "operator-wpd-preferences"));

    // A rule that could not be kept says so under the card, still outputs with the rule in use, and the warning goes at the next save that
    // goes through. The card never reads the file again, so what it says is only about the saves of this run.
    private static async Task ReviewTextsNamingSaveProblemAsync()
    {
        using var rig = await OneStepRigAsync();
        var naming = rig.Naming;
        var raised = new List<string?>();
        naming.PropertyChanged += (_, args) => raised.Add(args.PropertyName);
        Check.True(!naming.HasSaveProblem && naming.SaveProblem.Length == 0, "Nothing has been saved yet, so nothing has failed.");

        ReviewTextsBlockTheRulesFile(rig.Root);
        naming.Prefix = "B_";
        Check.True(naming.HasSaveProblem && naming.SaveProblem == NamingSaveProblemSentence, "A save that fails says so under the card.");
        Check.True(raised.Contains(nameof(WpdExportNamingViewModel.SaveProblem)) && raised.Contains(nameof(WpdExportNamingViewModel.HasSaveProblem)),
            "The card is told that the warning came.");
        Check.True(naming.Prefix == "B_" && naming.Preview == "B_0001.jpg", "The rule in use is the one that was typed.");

        // The same warning again does not tell the card again.
        raised.Clear();
        naming.Suffix = "_s";
        Check.True(naming.HasSaveProblem && !raised.Contains(nameof(WpdExportNamingViewModel.SaveProblem)), "A second failed save raises nothing new.");

        // The output still goes on with the rule in use.
        rig.ChooseFolder();
        await rig.PressOutputAsync();
        Check.True(rig.WasWrittenFromTheComposite("B_0001_s.jpg"), "The output uses the rule that could not be kept.");
        Check.True(naming.HasSaveProblem, "The warning stays while the saves fail (the move to the next number could not be kept either).");

        // The next save that goes through takes the warning away.
        raised.Clear();
        ReviewTextsUnblockTheRulesFile(rig.Root);
        naming.Prefix = "C_";
        Check.False(naming.HasSaveProblem, "The next save that goes through takes the warning away.");
        Check.True(raised.Contains(nameof(WpdExportNamingViewModel.SaveProblem)) && raised.Contains(nameof(WpdExportNamingViewModel.HasSaveProblem)),
            "The card is told that the warning went.");
        Check.True(File.Exists(Path.Combine(rig.Root.FullName, "A0CameraStitcher", "operator-wpd-preferences", "export-preferences.json")),
            "The rule in use was written.");

        Console.WriteLine("  wpd-capture-screen the naming card says so when its rule could not be kept, and stops saying so after a save that goes through");
    }

    // In the window: the warning is under the card and goes with the next save.
    private static async Task ReviewTextsNamingSaveProblemWindowAsync()
    {
        var client = new FakeClient();
        var (window, stage, _, root) = await FocusWindowAsync(client);
        try
        {
            var line = Named<TextBlock>(window, "WpdCaptureStage_NamingSaveProblem");
            window.UpdateLayout();
            Check.True(!line.IsVisible, "A rule that was kept shows no warning.");
            ReviewTextsBlockTheRulesFile(root);
            stage.ExportNaming.Prefix = "Z_";
            window.UpdateLayout();
            Check.True(line.IsVisible && line.Text == NamingSaveProblemSentence, "The warning is shown under the card.");
            Check.Equal(1, ReviewWindowVisibleCopies(window, NamingSaveProblemSentence));
            ReviewTextsUnblockTheRulesFile(root);
            stage.ExportNaming.Prefix = "Y_";
            window.UpdateLayout();
            Check.False(line.IsVisible, "The warning is gone after a save that went through.");
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine("  wpd-capture-screen the warning of the naming card is shown under the card and goes with the next save");
    }

    // A name that is already in the folder is said under the preview before any press, with the sentence of the core. Since #458 the folder
    // is looked at when the name or the folder changes, never when the sentence is read and never again at a read of the state that finds the
    // same name: a look may go to a network. A file that comes or goes without a change of the card is found by the press. The core with the
    // time says nothing.
    private static async Task ReviewTextsNameTakenBeforeThePressAsync()
    {
        using var rig = await OneStepRigAsync();
        var naming = rig.Naming;
        rig.ChooseFolder();
        var folder = rig.Folder.FullName;
        var raised = new List<string?>();
        naming.PropertyChanged += (_, args) => raised.Add(args.PropertyName);
        Check.True(naming.Folder == folder && !naming.HasNameProblem, "A free name has no sentence.");

        // The sequence: the next number is what to change.
        File.WriteAllBytes(Path.Combine(folder, "A0_0001.jpg"), [1]);
        Check.False(naming.HasNameProblem, "The folder is not looked at when the sentence is read.");
        await rig.Stage.ApplyStateAsync(State("state-initial"));
        Check.False(naming.HasNameProblem, "A read of the state with the same name does not look at the folder again.");
        Check.False(raised.Contains(nameof(WpdExportNamingViewModel.NameProblem)),
            "A read of the state that finds the same name tells the card nothing about the sentence.");
        naming.NextNumberUpCommand.Execute(null);
        Check.False(naming.HasNameProblem, "The next number makes a free name.");
        raised.Clear();
        naming.NextNumberDownCommand.Execute(null);
        Check.True(naming.HasNameProblem && naming.NameProblem == NameTakenInFolderSequence, "A name that is taken is said before a press.");
        Check.True(raised.Contains(nameof(WpdExportNamingViewModel.NameProblem)) && raised.Contains(nameof(WpdExportNamingViewModel.HasNameProblem)),
            "The card is told about the sentence.");
        File.Delete(Path.Combine(folder, "A0_0001.jpg"));
        naming.NextNumberUpCommand.Execute(null);
        naming.NextNumberDownCommand.Execute(null);
        Check.False(naming.HasNameProblem, "The sentence goes when the file has gone and the name is looked at again.");

        // The date: two files of a day have one name.
        naming.SelectedCore = "日付";
        Check.True(naming.Preview == "A0_20261210.jpg" && !naming.HasNameProblem, "A date name that is free has no sentence.");
        File.WriteAllBytes(Path.Combine(folder, "A0_20261210.jpg"), [1]);
        naming.Prefix = "B_";
        Check.False(naming.HasNameProblem, "Another prefix makes a free name.");
        naming.Prefix = "A0_";
        Check.Equal(NameTakenInFolderDate, naming.NameProblem);

        // The core with the time: the name moves on with the clock, so nothing is said about it.
        naming.SelectedCore = "日付+時間";
        File.WriteAllBytes(Path.Combine(folder, "A0_20261210-090807.jpg"), [1]);
        await rig.Stage.ApplyStateAsync(State("state-initial"));
        Check.True(naming.Preview == "A0_20261210-090807.jpg" && !naming.HasNameProblem, "The core with the time says nothing about a taken name.");

        // A name that has a problem of its own says that problem, not that it is taken.
        naming.SelectedCore = "日付";
        Check.Equal(NameTakenInFolderDate, naming.NameProblem);
        naming.Prefix = "a:";
        Check.Equal(WpdExportNamingViewModel.InvalidCharacterText, naming.NameProblem);

        Console.WriteLine("  wpd-capture-screen the naming card says before any press that a name is already in the folder, one sentence for each core");
    }

    // After the press, a taken name says the same thing as before, in the words of the core. The sequence keeps the sentence it had.
    private static async Task ReviewTextsNameTakenAfterThePressAsync()
    {
        using var rig = await OneStepRigAsync();
        rig.ChooseFolder();
        var taken = Path.Combine(rig.Folder.FullName, "A0_20261210.jpg");
        rig.Naming.SelectedCore = "日付";
        byte[] other = [0xff, 0xd8, 9, 9, 9, 0xff, 0xd9];
        File.WriteAllBytes(taken, other);
        await rig.PressOutputAsync();
        Check.Equal(OutputNotWritten + NameTakenAfterPressByClock, rig.Stage.Notice);
        Check.True(File.ReadAllBytes(taken).SequenceEqual(other) && rig.Saved.Count == 0, "Nothing is replaced and nothing else is written.");
        Check.True(rig.Stage.HasAcceptedReview, "The adoption stays.");

        // A name with the time in it does not offer the time again (#456): the sentence is the one without that suggestion.
        rig.Naming.SelectedCore = "日付+時間";
        File.WriteAllBytes(Path.Combine(rig.Folder.FullName, "A0_20261210-090807.jpg"), other);
        await rig.PressOutputAsync();
        Check.Equal(WpdExportNamingViewModel.NameTakenByDateTimeText, NameTakenAfterPressByDateTime);
        Check.Equal(OutputNotWritten + NameTakenAfterPressByDateTime, rig.Stage.Notice);

        rig.Naming.SelectedCore = "連番";
        File.WriteAllBytes(Path.Combine(rig.Folder.FullName, "A0_0001.jpg"), other);
        await rig.PressOutputAsync();
        Check.Equal(OutputNotWritten + NameTakenAfterPressSequence, rig.Stage.Notice);

        Console.WriteLine("  wpd-capture-screen after a press a taken name is said in the words of the core, and the sequence keeps its sentence");
    }

    // A folder with a reparse point on its way is not taken, and the sentence under the folder row says which kind of folder cannot be used.
    // The rule that refuses it is the one that was there; only the sentence is new.
    private static async Task ReviewTextsReparsePointFolderAsync()
    {
        using var rig = await OneStepRigAsync();
        var target = Directory.CreateDirectory(Path.Combine(rig.Root.FullName, "reparse-target"));
        var link = Path.Combine(rig.Root.FullName, "reparse-link");
        Directory.CreateSymbolicLink(link, target.FullName);
        try
        {
            var naming = rig.Naming;
            rig.ChooseFolder(link);
            Check.True(naming.Folder is null && naming.HasFolderMessage && naming.FolderMessage == ReparsePointFolderSentence,
                "A folder behind a reparse point is not taken and the sentence says which kind of folder cannot be used.");

            rig.ChooseFolder();
            Check.True(naming.Folder == rig.Folder.FullName && !naming.HasFolderMessage, "A usable folder is taken and the sentence goes.");
            rig.ChooseFolder(link);
            Check.True(naming.Folder == rig.Folder.FullName && naming.FolderMessage == ReparsePointFolderSentence,
                "A refused folder after a good one keeps the good one and says why.");
        }
        finally
        {
            Directory.Delete(link);
        }

        Console.WriteLine("  wpd-capture-screen a folder behind a reparse point is refused with its own sentence");
    }

    // The app's own folders (the three that the export already refused) have their own sentence, in the folder row and in the notice of the
    // window route (#456). The folders are the same three as before: one that only starts with the same letters is still taken.
    private static async Task ReviewTextsOwnFolderAsync()
    {
        using var rig = await OneStepRigAsync();
        var naming = rig.Naming;
        var app = Path.Combine(rig.Root.FullName, "A0CameraStitcher");
        Check.Equal(OwnFolderChosenSentence, WpdExportNamingViewModel.OwnFolderText);
        Check.Equal(OwnFolderWindowSentence, WpdExportNamingViewModel.OwnFolderExportText);

        foreach (var name in new[] { "operator-wpd", "operator-wpd-review", "operator-wpd-preferences" })
        {
            var own = Directory.CreateDirectory(Path.Combine(app, name)).FullName;
            rig.ChooseFolder(own);
            Check.True(naming.Folder is null && naming.HasFolderMessage && naming.FolderMessage == OwnFolderChosenSentence,
                $"The folder {name} is not taken and the sentence says it is the app's own.");
            rig.ChooseFolder(Directory.CreateDirectory(Path.Combine(own, "below")).FullName);
            Check.True(naming.Folder is null && naming.FolderMessage == OwnFolderChosenSentence,
                $"A folder below {name} is refused with the same sentence.");
        }

        rig.ChooseFolder();
        Check.True(naming.Folder == rig.Folder.FullName && !naming.HasFolderMessage, "A usable folder is taken and the sentence goes.");
        rig.ChooseFolder(Path.Combine(app, "operator-wpd"));
        Check.True(naming.Folder == rig.Folder.FullName && naming.FolderMessage == OwnFolderChosenSentence,
            "A refused folder after a good one keeps the good one and says why.");

        // A folder beside them is still taken.
        var beside = Directory.CreateDirectory(Path.Combine(app, "operator-wpd-copy")).FullName;
        rig.ChooseFolder(beside);
        Check.True(naming.Folder == beside && !naming.HasFolderMessage, "A folder that only starts with the same letters is taken.");

        // The window route: a file chosen in one of them writes nothing and says the window's sentence.
        await rig.PressOutputAsync();
        Check.True(rig.Stage.ExportCommand.CanExecute(null), "After the adoption the window route is offered.");
        var refused = Path.Combine(app, "operator-wpd-review", "chosen.jpg");
        rig.Stage.ChooseExportFile = () => refused;
        await ((AsyncRelayCommand)rig.Stage.ExportCommand).ExecuteAsync(null);
        Check.Equal(OwnFolderWindowSentence, rig.Stage.Notice);
        Check.False(File.Exists(refused), "Nothing is written into the app's own folder.");

        Console.WriteLine("  wpd-capture-screen the app's own folders are refused with their own sentences, and the three folders are the same");
    }

    // A press of the output whose adoption fails says that nothing was adopted and nothing was output, and a second press can still do it.
    private static async Task ReviewTextsOutputWithoutAdoptionAsync()
    {
        using var rig = await OneStepRigAsync();
        rig.ChooseFolder();
        var held = ResultVerifyHoldLock(rig.Root);
        try
        {
            await rig.PressOutputAsync();
            Check.Equal(WpdCaptureStageViewModel.ReviewNotAdoptedText, rig.Stage.Notice);
            Check.True(rig.Saved.Count == 0 && rig.FileNames().Count == 0, "Nothing is written when the adoption fails.");
            Check.False(rig.Stage.HasAcceptedReview, "The composite is not adopted.");
        }
        finally
        {
            held.Dispose();
        }

        await rig.PressOutputAsync();
        Check.True(rig.Stage.HasAcceptedReview && rig.Saved.Count == 1, "The same press adopts and writes once the record can be written.");

        Console.WriteLine("  wpd-capture-screen an output that could not adopt the composite says so and can be pressed again");
    }
}
