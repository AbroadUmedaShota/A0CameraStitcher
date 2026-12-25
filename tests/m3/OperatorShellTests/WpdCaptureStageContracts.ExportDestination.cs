using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The folder of the output since #458: a folder that does not answer never holds the screen, a removable drive, a network share and a folder
// synced outside the PC are taken with a warning that never stops the output, and the first output into a removable drive or a network
// share after the start says so once. Every folder is a temporary one; a slow or a removable folder is played by the test's own check of
// the folder, so no drive and no network is needed. Nothing here presses a real camera.
internal static partial class WpdCaptureStageContracts
{
    // Far above the screen's own wait (250 ms) and far below the stall (30 s): a hold of the screen by a look is told apart from a slow machine.
    private static readonly TimeSpan NotHeld = TimeSpan.FromSeconds(2);
    private static readonly TimeSpan Stall = TimeSpan.FromSeconds(30);

    public static Task RunExportDestinationAsync() => ExportDestinationAllAsync();

    private static async Task ExportDestinationAllAsync()
    {
        ExportDestinationSentencesAreTheDraftOnes();
        await ExportDestinationANameLookThatDoesNotAnswerHoldsNothingAsync();
        await ExportDestinationAFolderThatDoesNotAnswerIsTakenWithAWarningAsync();
        await ExportDestinationWarningsDoNotStopTheOutputAsync();
        await ExportDestinationWarningRowInTheWindowAsync();
        ExportDestinationFullSentences();
        await ExportDestinationFullIsSaidOnBothPressesAsync();
        await ExportDestinationFullIsSaidForTheOriginalsAsync();
        SavedFileCountGoesOnPastTheRowsOfTheList();
    }

    // The sentences of #458, character for character, as they were put to the owner.
    private static void ExportDestinationSentencesAreTheDraftOnes()
    {
        Check.Equal("この形の保存先は使えません。ドライブ（C:\\ など）のフォルダか、ネットワークの共有（\\\\コンピューター名\\共有名）のフォルダを選んでください",
            WpdExportNamingViewModel.NotFixedLocalText);
        Check.Equal("このフォルダには出力できません。ほかの場所につないだフォルダ（リンクやジャンクション）は使えません。ほかのフォルダを選んでください",
            WpdExportNamingViewModel.ReparsePointText);
        Check.Equal("このフォルダには書き込めません。書き込みと削除の両方ができるフォルダを選んでください", WpdExportNamingViewModel.AccessDeniedText);
        Check.Equal("このフォルダには、書いた物を確かめる形で書き込めません。ほかのフォルダを選んでください", WpdExportNamingViewModel.UnsupportedText);
        Check.Equal("この PC 自身の共有を通したフォルダは使えません。ドライブ（C:\\ など）から同じフォルダを選んでください",
            WpdExportNamingViewModel.ThisComputerShareText);
        Check.Equal("書いたファイルを読み直したところ、中身が合いませんでした。その名前のファイルは作っていません。もう一度［出力する］を押してください",
            WpdExportNamingViewModel.NotVerifiedText);
        Check.Equal("時間内に書き終わりませんでした。その名前のファイルは作っていません。保存先を確かめて、もう一度［出力する］を押してください",
            WpdExportNamingViewModel.TimedOutText);
        Check.Equal("保存先は取り外せるドライブです。出力が終わるまで抜かないでください", WpdExportNamingViewModel.RemovableWarningText);
        Check.Equal("保存先はネットワークの先です。つながりが切れると出力できません", WpdExportNamingViewModel.NetworkWarningText);
        Check.Equal("保存先は PC の外へ同期されるフォルダです", WpdExportNamingViewModel.SyncedWarningText);
        Check.Equal("保存先を時間内に確かめられませんでした。［出力する］を押した時にもう一度確かめます", WpdExportNamingViewModel.LateWarningText);

        foreach (var (failure, text) in new (WpdExportFailure Failure, string Text)[]
                 {
                     (WpdExportFailure.AccessDenied, WpdExportNamingViewModel.AccessDeniedText),
                     (WpdExportFailure.Unsupported, WpdExportNamingViewModel.UnsupportedText),
                     (WpdExportFailure.NotVerified, WpdExportNamingViewModel.NotVerifiedText),
                     (WpdExportFailure.TimedOut, WpdExportNamingViewModel.TimedOutText),
                     (WpdExportFailure.ThisComputerShare, WpdExportNamingViewModel.ThisComputerShareText),
                 })
        {
            Check.Equal(text, WpdExportNamingViewModel.FailureText(failure));
        }
        Console.WriteLine("  wpd-export-destination the sentences are the drafts put to the owner");
    }

    // H4: a look at a name that does not answer holds neither a change of the card nor a read of the state, and the output is still offered
    // and still writes: the write looks again by itself.
    private static async Task ExportDestinationANameLookThatDoesNotAnswerHoldsNothingAsync()
    {
        using var rig = await OneStepRigAsync();
        var naming = rig.Naming;
        rig.ChooseFolder();
        await TestWaits.PollUntilAsync(() => naming.Folder == rig.Folder.FullName && !naming.HasFolderWarning, "the chosen folder");
        naming.SelectedCore = "日付";
        var now = OutputClock;
        naming.Clock = () => now;

        using var release = new ManualResetEventSlim(false);
        var looks = 0;
        naming.NameLook = _ =>
        {
            Interlocked.Increment(ref looks);
            release.Wait(Stall);
            return true;
        };
        try
        {
            // The next day makes another name: the read of the state (the same result again, as the poll reads it) starts a look and does
            // not wait for it.
            now = OutputClock.AddDays(1);
            var watch = Stopwatch.StartNew();
            await rig.Stage.ApplyStateAsync(rig.Ended);
            Check.True(watch.Elapsed < NotHeld, $"A read of the state is not held by a look that does not answer ({watch.ElapsedMilliseconds} ms).");
            await TestWaits.PollUntilAsync(() => Volatile.Read(ref looks) == 1, "the look started by the read of the state");
            Check.Equal("A0_20261211.jpg", naming.Preview);
            Check.False(naming.HasNameProblem, "A name whose look has not answered is not said to be taken.");

            // A change of the card while that look runs: it is not held either, and it does not start a second look.
            watch.Restart();
            naming.Prefix = "C_";
            Check.True(watch.Elapsed < NotHeld, $"A change of the card is not held by a look that does not answer ({watch.ElapsedMilliseconds} ms).");
            Check.Equal(1, Volatile.Read(ref looks));

            // The output is still offered and writes: the write does not wait for the look.
            Check.True(rig.Stage.OutputCommand.CanExecute(null), "The output is offered while the look has not answered.");
            await rig.PressOutputAsync();
            Check.Equal("出力しました: C_20261211.jpg", rig.Stage.Notice);
            Check.True(rig.WasWrittenFromTheComposite("C_20261211.jpg"), "The output wrote the composite.");
        }
        finally
        {
            release.Set();
        }

        // When the look comes back, the name that changed meanwhile is looked at once more.
        await TestWaits.PollUntilAsync(() => Volatile.Read(ref looks) >= 2, "the look of the name that changed while the first one ran");
        Console.WriteLine("  wpd-export-destination a look at a name that does not answer holds neither the card nor the read of the state");
    }

    // H4: a chosen folder that does not answer holds the window no longer than the screen's wait. Within the preview limit nothing changes
    // and the change button is off; after it the folder is taken with the warning that it could not be checked in time, and the output
    // still writes. When the answer comes, the warning goes.
    private static async Task ExportDestinationAFolderThatDoesNotAnswerIsTakenWithAWarningAsync()
    {
        using var rig = await OneStepRigAsync();
        var naming = rig.Naming;
        var check = naming.FolderCheck;
        using var release = new ManualResetEventSlim(false);
        naming.FolderCheck = folder =>
        {
            release.Wait(Stall);
            return check(folder);
        };
        try
        {
            var watch = Stopwatch.StartNew();
            rig.ChooseFolder();
            Check.True(watch.Elapsed < NotHeld, $"A choice of a folder that does not answer does not hold the window ({watch.ElapsedMilliseconds} ms).");
            Check.True(naming.Folder is null && !naming.ChangeFolderCommand.CanExecute(null),
                "Until the folder answers, the folder in use stays and the change button is off.");

            watch.Restart();
            await rig.Stage.ApplyStateAsync(rig.Ended);
            Check.True(watch.Elapsed < NotHeld, $"A read of the state is not held by the folder ({watch.ElapsedMilliseconds} ms).");

            await TestWaits.PollUntilAsync(() => naming.Folder == rig.Folder.FullName, "the folder taken after the preview limit");
            Check.True(naming.HasFolderWarning && naming.FolderWarning == WpdExportNamingViewModel.LateWarningText,
                "The folder that did not answer in time is taken with its warning.");
            Check.True(naming.ChangeFolderCommand.CanExecute(null), "The change button is back.");
            Check.False(naming.HasFolderMessage, "Nothing is refused.");

            Check.True(rig.Stage.OutputCommand.CanExecute(null), "The output is offered with the warning.");
            await rig.PressOutputAsync();
            Check.Equal("出力しました: A0_0001.jpg", rig.Stage.Notice);
            Check.True(rig.WasWrittenFromTheComposite("A0_0001.jpg"), "The output wrote the composite.");
        }
        finally
        {
            release.Set();
        }

        await TestWaits.PollUntilAsync(() => !naming.HasFolderWarning, "the warning that goes when the folder answers");
        Check.True(naming.Folder == rig.Folder.FullName && naming.FolderReachable, "The folder stays and is known to be there.");
        Console.WriteLine("  wpd-export-destination a folder that does not answer is taken with a warning and the output still writes");
    }

    // A removable drive, a network share and a folder synced outside the PC are taken with their warnings under the folder row; the
    // output writes, and the first one into a removable drive or a network share says so once.
    private static async Task ExportDestinationWarningsDoNotStopTheOutputAsync()
    {
        foreach (var (warnings, expectedRow, expectedNotice) in new (WpdExportWarnings Warnings, string Row, string Notice)[]
                 {
                     (WpdExportWarnings.Removable | WpdExportWarnings.Synced,
                         WpdExportNamingViewModel.RemovableWarningText + "\n" + WpdExportNamingViewModel.SyncedWarningText,
                         "出力しました: A0_0001.jpg\n" + WpdExportNamingViewModel.RemovableWarningText),
                     (WpdExportWarnings.Network,
                         WpdExportNamingViewModel.NetworkWarningText,
                         "出力しました: A0_0001.jpg\n" + WpdExportNamingViewModel.NetworkWarningText),
                     (WpdExportWarnings.Synced,
                         WpdExportNamingViewModel.SyncedWarningText,
                         "出力しました: A0_0001.jpg"),
                 })
        {
            using var rig = await OneStepRigAsync();
            var naming = rig.Naming;
            naming.FolderCheck = _ => new WpdExportFolderCheck(null, warnings);
            rig.ChooseFolder();
            // A loaded machine may answer after the screen's wait; the row then says the answer when it comes.
            await TestWaits.PollUntilAsync(() => naming.FolderWarning == expectedRow, $"the row of the folder with {warnings}");
            Check.True(naming.Folder == rig.Folder.FullName && !naming.HasFolderMessage, $"The folder with {warnings} is taken.");
            Check.True(naming.HasFolderWarning, $"The row says {warnings}.");
            Check.True(rig.Stage.OutputCommand.CanExecute(null), "A warning never takes the output away.");

            await rig.PressOutputAsync();
            Check.Equal(expectedNotice, rig.Stage.Notice);
            Check.True(rig.WasWrittenFromTheComposite("A0_0001.jpg") && rig.Saved.Count == 1, "The output wrote the composite.");
            Check.Equal(string.Empty, naming.TakeFirstOutputWarning());
        }
        Console.WriteLine("  wpd-export-destination the folder's warnings are said and the output still writes");
    }

    // In the window: the warning row of the naming card is bound to the card's warning and goes with a folder that has no warning. The
    // card itself is shown with a result, so the row's own visibility is what is read here.
    private static async Task ExportDestinationWarningRowInTheWindowAsync()
    {
        var client = new FakeClient();
        var (window, stage, _, root) = await FocusWindowAsync(client);
        var folder = Directory.CreateTempSubdirectory("a0-wpd-export-destination-");
        try
        {
            var naming = stage.ExportNaming;
            var row = Named<TextBlock>(window, "WpdCaptureStage_FolderWarning");
            window.UpdateLayout();
            Check.True(row.Visibility != Visibility.Visible, "Without a warning the row is not shown.");

            naming.FolderCheck = _ => new WpdExportFolderCheck(null, WpdExportWarnings.Network);
            naming.ChooseFolder = _ => folder.FullName;
            naming.ChangeFolderCommand.Execute(null);
            await TestWaits.PollUntilAsync(() => naming.FolderWarning == WpdExportNamingViewModel.NetworkWarningText, "the warning of the folder");
            window.UpdateLayout();
            Check.True(row.Visibility == Visibility.Visible && row.Text == WpdExportNamingViewModel.NetworkWarningText,
                "The warning is shown under the folder row.");

            naming.FolderCheck = _ => new WpdExportFolderCheck(null);
            naming.ChangeFolderCommand.Execute(null);
            await TestWaits.PollUntilAsync(() => !naming.HasFolderWarning, "the folder without a warning");
            window.UpdateLayout();
            Check.True(row.Visibility != Visibility.Visible, "A folder without a warning takes the row away.");
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
            folder.Delete(recursive: true);
        }
        Console.WriteLine("  wpd-export-destination the warning row is under the folder row in the window");
    }

    // The sentences of a full destination (#469), character for character: what happened and what the person does next, for each press.
    private static void ExportDestinationFullSentences()
    {
        Check.Equal("保存先の空きが足りません。その名前のファイルは作っていません。保存先の空きを増やすか、［変更］で別の保存先を選んでから、もう一度［出力する］を押してください",
            WpdExportNamingViewModel.DestinationFullText);
        Check.Equal("保存先の空きが足りないため、書き出せませんでした。その名前のファイルは作っていません。保存先の空きを増やすか、別の保存先を選んでから、もう一度［書き出す］を押してください",
            WpdExportNamingViewModel.DestinationFullSaveText);
        Check.Equal(WpdExportNamingViewModel.DestinationFullText, WpdExportNamingViewModel.FailureText(WpdExportFailure.DestinationFull));
        Console.WriteLine("  wpd-export-destination the sentences of a full destination");
    }

    // The screen has no test seam for its review service; the field is read so that the service's own write hook can be set.
    private static WpdPairReviewService ReviewsOf(WpdCaptureStageViewModel stage) =>
        (WpdPairReviewService)(typeof(WpdCaptureStageViewModel)
            .GetField("_reviews", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)
            ?? throw new InvalidOperationException("The field of the review service is not there.")).GetValue(stage)!;

    private static WpdExportException FullDestination() => new(WpdExportFailure.DestinationFull, "synthetic: no room");

    // The drive of the destination has no room left (#469). Both presses say so, write nothing and keep the number, and the same buttons
    // write once there is room. The failure is given by the write hook as the kind the write gives; how a write failure becomes that
    // kind is fixed by the Foundation tests of the export destination.
    private static async Task ExportDestinationFullIsSaidOnBothPressesAsync()
    {
        using var rig = await OneStepRigAsync();
        rig.ChooseFolder();
        var reviews = ReviewsOf(rig.Stage);
        reviews.StagingForTesting = _ => throw FullDestination();

        await rig.PressOutputAsync();
        Check.Equal(OutputNotWritten + WpdExportNamingViewModel.DestinationFullText, rig.Stage.Notice);
        Check.True(rig.FileNames().Count == 0 && rig.Saved.Count == 0, "Nothing is written and nothing is listed as saved.");
        Check.True(rig.Stage.HasAcceptedReview && rig.Naming.NextNumber == 1 && rig.Stage.OutputCommand.CanExecute(null),
            "The adoption stays, the number is not used and the same button is offered again.");

        var destination = Path.Combine(rig.Folder.FullName, "chosen-full.jpg");
        rig.Stage.ChooseExportFile = () => destination;
        Check.True(rig.Stage.ExportCommand.CanExecute(null), "The window route is offered for the adopted result.");
        await ((AsyncRelayCommand)rig.Stage.ExportCommand).ExecuteAsync(null);
        Check.Equal(WpdExportNamingViewModel.DestinationFullSaveText, rig.Stage.Notice);
        Check.True(rig.FileNames().Count == 0, "Neither the file nor a staging file is left.");
        Check.True(rig.Stage.ExportCommand.CanExecute(null), "The same button is offered again.");

        reviews.StagingForTesting = null;
        await rig.PressOutputAsync();
        Check.Equal("出力しました: A0_0001.jpg", rig.Stage.Notice);
        await ((AsyncRelayCommand)rig.Stage.ExportCommand).ExecuteAsync(null);
        Check.Equal("書き出しました", rig.Stage.Notice);
        Check.True(rig.WasWrittenFromTheComposite("A0_0001.jpg") && rig.WasWrittenFromTheComposite("chosen-full.jpg"),
            "With room again both presses write the composite.");
        Check.True(rig.Saved.Count == 2 && rig.Saved.Contains(destination),
            "Both files are told to the shell's list and count, the one of the window route as well.");
        Console.WriteLine("  wpd-export-destination a full destination is said on both presses and nothing is written");
    }

    // The same for the saved originals of a result without a composite (#469): full at the first file, and full at the second one after
    // the first was written.
    private static async Task ExportDestinationFullIsSaidForTheOriginalsAsync()
    {
        using (var rig = await OriginalsRigAsync())
        {
            rig.ChooseFolder();
            var reviews = ReviewsOf(rig.Stage);
            reviews.StagingForTesting = _ => throw FullDestination();
            await rig.PressAsync();
            Check.Equal(WpdCaptureStageViewModel.OriginalsNotWrittenText + WpdExportNamingViewModel.DestinationFullText, rig.Stage.Notice);
            Check.True(rig.FileNames().Count == 0 && rig.Saved.Count == 0 && rig.Naming.NextNumber == 1, "Nothing is written.");
            Check.True(rig.Stage.ResultOriginalsCommand.CanExecute(null), "The same button is offered again.");

            reviews.StagingForTesting = null;
            await rig.PressAsync();
            Check.True(rig.FileNames().SequenceEqual(["A0_0001_A.jpg", "A0_0001_B.jpg"]), "With room again both originals are written.");
        }

        using (var rig = await OriginalsRigAsync())
        {
            rig.ChooseFolder();
            var writes = 0;
            ReviewsOf(rig.Stage).StagingForTesting = _ =>
            {
                if (Interlocked.Increment(ref writes) == 2)
                    throw FullDestination();
            };
            await rig.PressAsync();
            Check.True(rig.FileNames().SequenceEqual(["A0_0001_A.jpg"]), "The first original stays and the second leaves nothing.");
            Check.Equal(WpdCaptureStageViewModel.OutputDoneNotice("A0_0001_A.jpg") + "\n" +
                WpdCaptureStageViewModel.OriginalsNotWrittenText + WpdExportNamingViewModel.DestinationFullText, rig.Stage.Notice);
            Check.True(rig.Saved.Count == 1 && rig.Naming.NextNumber == 2, "The one file that was written is listed and uses the number.");
        }
        Console.WriteLine("  wpd-export-destination a full destination is said for the saved originals");
    }

    // The count of saved files (#469) is the number of files saved in the session, not the length of the short list.
    private static void SavedFileCountGoesOnPastTheRowsOfTheList()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-saved-count-");
        var client = new FakeClient();
        client.AcceptHello();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        try
        {
            var shell = new OperatorShellViewModel(new SimulationFoundationService(root.FullName), null, wpdCaptureStage: stage);
            var said = new List<string>();
            shell.PropertyChanged += (_, changed) =>
            {
                if (changed.PropertyName == nameof(OperatorShellViewModel.SavedFileCountText))
                    said.Add(shell.SavedFileCountText);
            };
            var saved = stage.FileSaved ?? throw new InvalidOperationException("The shell does not listen for saved files.");
            string PathOf(int number) => Path.Combine(root.FullName, $"A0_{number:0000}.jpg");

            foreach (var none in new[] { string.Empty, "  ", "未実行" })
                saved(none);
            Check.Equal("このセッション 0 件", shell.SavedFileCountText);
            Check.False(shell.HasSavedFiles, "Nothing is listed for a path that names no file.");

            for (var number = 1; number <= 7; number++)
            {
                saved(PathOf(number));
                Check.Equal($"このセッション {number} 件", shell.SavedFileCountText);
                Check.Equal(Math.Min(number, 6), shell.SavedFiles.Count);
            }
            Check.True(shell.SavedFiles.Select(file => file.Path).SequenceEqual(Enumerable.Range(2, 6).Reverse().Select(PathOf)),
                "The list keeps the latest six files, the newest first.");
            Check.True(said.SequenceEqual(Enumerable.Range(1, 7).Select(number => $"このセッション {number} 件")),
                "The screen is told of every new count.");

            // A path whose row is still in the list is not counted again, in any letter case.
            saved(PathOf(7));
            saved(PathOf(2).ToUpperInvariant());
            Check.Equal("このセッション 7 件", shell.SavedFileCountText);
            Check.Equal(6, shell.SavedFiles.Count);
            Check.Equal(7, said.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }
        Console.WriteLine("  wpd-export-destination the count of saved files goes on past the six rows of the list");
    }
}
