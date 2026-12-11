using System.IO;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// Putting away a result that was not output (#451). The retake button and the close button of the window put the result on the screen away
// for good, so a person is asked once, and only for a result that the screen offers for output and that neither the output button nor the
// export button wrote. Going back changes nothing and sends nothing. The put-away that follows a yes is the one of #449: the screen is
// cleared first and the Agent is told once.
internal static partial class WpdCaptureStageContracts
{
    // The group alone (--wpd-result-put-away): it opens no window, so it can run while an operator app is open.
    public static Task RunResultPutAwayAsync() => ResultPutAwayAllAsync();

    // The whole group, called from RunWindowAsync with one line. No test of it opens a window.
    private static async Task ResultPutAwayAllAsync()
    {
        await ResultPutAwayRetakeAsksOnceThenPutsAwayAsync();
        await ResultPutAwayGoingBackChangesNothingAsync();
        await ResultPutAwayAfterTheOutputNothingIsAskedAsync();
        await ResultPutAwayAfterTheExportOnlyAWrittenFileCountsAsync();
        await ResultPutAwayAResultWithoutTheOutputChoiceIsNotAskedAsync();
        await ResultPutAwayAVersionThatChangedWhileAskingIsKeptAsync();
        await ResultPutAwayWithoutTheAskingScreenNothingIsPutAwayAsync();
        await ResultPutAwayCloseAsksOncePerVersionAsync();
        await ResultPutAwayOneAskingWindowAtATimeAsync();
    }

    private sealed class PutAwayRig : IDisposable
    {
        public required WpdCaptureStageViewModel Stage { get; init; }
        public required DirectoryInfo Root { get; init; }
        public required DirectoryInfo Folder { get; init; }
        public required DismissFake Client { get; init; }
        public required WpdV3StateResult Ended { get; init; }

        // What the screen asked, in order, and what a person answers.
        public List<WpdV3Confirm> Asked { get; } = [];
        public bool Answer { get; set; } = true;

        public async Task PressOutputAsync() => await ((AsyncRelayCommand)Stage.OutputCommand).ExecuteAsync(null);

        public void ChooseFolder()
        {
            Stage.ExportNaming.ChooseFolder = _ => Folder.FullName;
            Stage.ExportNaming.ChangeFolderCommand.Execute(null);
        }

        public void Dispose()
        {
            Stage.Close();
            Root.Delete(recursive: true);
            if (Folder.Exists)
                Folder.Delete(recursive: true);
        }
    }

    // A stage on a fake Agent that has the put-away, showing a result that was not output. `fixture` names the state that holds the result.
    private static async Task<PutAwayRig> PutAwayRigAsync(string runId = "run-111-5", string? fixture = null)
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-result-put-away-");
        var folder = Directory.CreateTempSubdirectory("a0-wpd-result-put-away-folder-");
        var client = new DismissFake();
        client.AcceptHello();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        stage.SetScreenAllowsActions(true);
        stage.ExportNaming.Clock = () => OutputClock;
        var ended = fixture is null
            ? EndedWithRun(root.FullName, runId, out _)
            : WriteEvidence(root.FullName, State(fixture), out _);
        var rig = new PutAwayRig { Stage = stage, Root = root, Folder = folder, Client = client, Ended = ended };
        stage.Confirm = confirm =>
        {
            rig.Asked.Add(confirm);
            return rig.Answer;
        };
        await stage.ApplyStateAsync(ended);
        return rig;
    }

    // The retake of a result that was not output asks once, with the sentence made for it. A yes puts the result away on the spot and the
    // Agent is told once, as in #449.
    private static async Task ResultPutAwayRetakeAsksOnceThenPutsAwayAsync()
    {
        using var rig = await PutAwayRigAsync();
        var stage = rig.Stage;
        Check.True(stage.IsResultPanelVisible && stage.ShowOutput && stage.HasUnoutputResult, "The result is on the screen, offered for output and not output.");
        Check.True(stage.RetakeCommand.CanExecute(null), "The retake is offered.");
        Check.Equal(0, rig.Asked.Count);

        stage.RetakeCommand.Execute(null);

        Check.Equal(1, rig.Asked.Count);
        Check.True(rig.Asked[0] == WpdCaptureStageViewModel.RetakeConfirmation, "The retake asks with its own sentence.");
        Check.False(stage.IsResultPanelVisible, "A yes puts the result away at once.");
        Check.True(stage.IsPreparationVisible, "The preparation screen is back.");
        await OneSettleAsync();
        Check.Equal(1, rig.Client.Dismiss.Presses.Count);
        Check.Equal(rig.Ended.Capture.Result!.RunId, rig.Client.Dismiss.Presses[0].RunId);
        Check.Equal(0, rig.Client.Calls.Count);
        Check.Equal(1, rig.Asked.Count);

        Console.WriteLine("  wpd-result-put-away the retake of a result that was not output asks once, then puts it away and tells the Agent once");
    }

    // Going back leaves the result, the choices and the Agent as they were. Each press asks again.
    private static async Task ResultPutAwayGoingBackChangesNothingAsync()
    {
        using var rig = await PutAwayRigAsync();
        var stage = rig.Stage;
        rig.Answer = false;
        var picture = stage.ResultImage;

        stage.RetakeCommand.Execute(null);
        await OneSettleAsync();

        Check.Equal(1, rig.Asked.Count);
        Check.True(stage.IsResultPanelVisible && stage.CanRetake && stage.RetakeCommand.CanExecute(null), "The result is on the screen and can still be put away.");
        Check.True(ReferenceEquals(picture, stage.ResultImage), "The picture is the same object.");
        Check.True(stage.OutputCommand.CanExecute(null), "The output is still offered.");
        Check.Equal(0, rig.Client.Dismiss.Presses.Count);
        Check.Equal(0, rig.Client.Calls.Count);
        Check.Equal(string.Empty, stage.Notice);

        stage.RetakeCommand.Execute(null);
        await OneSettleAsync();
        Check.Equal(2, rig.Asked.Count);
        Check.True(stage.IsResultPanelVisible && rig.Client.Dismiss.Presses.Count == 0, "Going back again changes nothing either.");

        rig.Answer = true;
        stage.RetakeCommand.Execute(null);
        await OneSettleAsync();
        Check.Equal(3, rig.Asked.Count);
        Check.False(stage.IsResultPanelVisible, "A later yes puts the result away.");
        Check.Equal(1, rig.Client.Dismiss.Presses.Count);

        Console.WriteLine("  wpd-result-put-away going back changes nothing and sends nothing");
    }

    // A result that the output button wrote is put away without a question.
    private static async Task ResultPutAwayAfterTheOutputNothingIsAskedAsync()
    {
        using var rig = await PutAwayRigAsync();
        var stage = rig.Stage;
        rig.ChooseFolder();
        await rig.PressOutputAsync();
        Check.True(rig.Folder.GetFiles().Length == 1 && !stage.HasUnoutputResult, "The output wrote the file, so the result is not an unoutput one any more.");

        stage.RetakeCommand.Execute(null);
        await OneSettleAsync();

        Check.Equal(0, rig.Asked.Count);
        Check.False(stage.IsResultPanelVisible, "The result is put away.");
        Check.Equal(1, rig.Client.Dismiss.Presses.Count);

        Console.WriteLine("  wpd-result-put-away a result that was output is put away without a question");
    }

    // The export button counts only when the file was written. A choice of file that fails leaves the result as one that was not output.
    private static async Task ResultPutAwayAfterTheExportOnlyAWrittenFileCountsAsync()
    {
        using (var rig = await PutAwayRigAsync("run-111-6"))
        {
            var stage = rig.Stage;
            var destination = Path.Combine(rig.Folder.FullName, "operator-copy.jpg");
            stage.ChooseExportFile = () => destination;
            await rig.PressOutputAsync();
            Check.True(stage.HasUnoutputResult, "Adopting the result without writing it does not count as output.");
            await ((AsyncRelayCommand)stage.ExportCommand).ExecuteAsync(null);
            Check.True(File.Exists(destination), "The export wrote the file.");
            Check.False(stage.HasUnoutputResult, "A written file counts.");

            stage.RetakeCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(0, rig.Asked.Count);
            Check.False(stage.IsResultPanelVisible, "The result is put away without a question.");
        }

        using (var rig = await PutAwayRigAsync("run-111-7"))
        {
            var stage = rig.Stage;
            rig.Answer = false;
            var destination = Path.Combine(rig.Folder.FullName, "not-a-jpeg.png");
            stage.ChooseExportFile = () => destination;
            await rig.PressOutputAsync();
            await ((AsyncRelayCommand)stage.ExportCommand).ExecuteAsync(null);
            Check.False(File.Exists(destination), "The export did not write a file.");
            Check.True(stage.HasUnoutputResult, "A write that failed does not count.");

            stage.RetakeCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(1, rig.Asked.Count);
            Check.True(stage.IsResultPanelVisible && rig.Client.Dismiss.Presses.Count == 0, "The result is asked about and, by going back, kept.");
        }

        Console.WriteLine("  wpd-result-put-away only a file that was written counts as output");
    }

    // A result that cannot be output (its choices do not offer it) has nothing to lose: no question.
    private static async Task ResultPutAwayAResultWithoutTheOutputChoiceIsNotAskedAsync()
    {
        using var rig = await PutAwayRigAsync(fixture: "state-capture-failed");
        var stage = rig.Stage;
        Check.True(stage.IsResultPanelVisible && stage.CanRetake && !stage.ShowOutput && !stage.HasUnoutputResult,
            "The result is on the screen and is not offered for output.");

        stage.RetakeCommand.Execute(null);
        await OneSettleAsync();

        Check.Equal(0, rig.Asked.Count);
        Check.False(stage.IsResultPanelVisible, "The result is put away.");
        Check.Equal(1, rig.Client.Dismiss.Presses.Count);

        Console.WriteLine("  wpd-result-put-away a result that is not offered for output is put away without a question");
    }

    // The screen is read while the question is open. When another version of the result has been taken by then, the answer was about the
    // other version: nothing is put away and nothing is sent. The sentence answers a question that is asked again.
    private static async Task ResultPutAwayAVersionThatChangedWhileAskingIsKeptAsync()
    {
        using var rig = await PutAwayRigAsync("run-111-8");
        var stage = rig.Stage;
        byte[] two = [0xff, 0xd8, 7, 0xff, 0xd9];
        var second = AdjustRemade(rig.Root.FullName, rig.Ended, 2, two);
        var picture = stage.ResultImage;

        // The state that names the other version arrives while the person is asked. The question is answered with a yes.
        Task? taking = null;
        stage.Confirm = confirm =>
        {
            rig.Asked.Add(confirm);
            taking = stage.ApplyStateAsync(second);
            return true;
        };
        stage.RetakeCommand.Execute(null);

        Check.Equal(1, rig.Asked.Count);
        Check.True(stage.IsResultPanelVisible, "A yes about another version puts nothing away.");
        await taking!;
        await OneSettleAsync();
        Check.True(stage.IsResultPanelVisible, "The result is still on the screen.");
        Check.False(ReferenceEquals(picture, stage.ResultImage), "The screen took the version that the Agent holds.");
        Check.Equal(0, rig.Client.Dismiss.Presses.Count);
        Check.Equal(0, rig.Client.Calls.Count);

        // The new version is asked about like any other.
        stage.Confirm = confirm =>
        {
            rig.Asked.Add(confirm);
            return true;
        };
        stage.RetakeCommand.Execute(null);
        await OneSettleAsync();
        Check.Equal(2, rig.Asked.Count);
        Check.False(stage.IsResultPanelVisible, "The version that was asked about is put away.");
        Check.Equal(1, rig.Client.Dismiss.Presses.Count);

        Console.WriteLine("  wpd-result-put-away a version that changed while asking is not put away and sends nothing");
    }

    // A screen that has no way to ask (no window) puts nothing away, for the retake and for the close alike.
    private static async Task ResultPutAwayWithoutTheAskingScreenNothingIsPutAwayAsync()
    {
        using var rig = await PutAwayRigAsync();
        var stage = rig.Stage;
        stage.Confirm = null;

        stage.RetakeCommand.Execute(null);
        await OneSettleAsync();
        Check.True(stage.IsResultPanelVisible && stage.CanRetake, "The result stays on the screen.");
        Check.Equal(0, rig.Client.Dismiss.Presses.Count);
        Check.Equal(0, rig.Client.Calls.Count);
        Check.False(stage.ConfirmCloseWithResult(), "A close that cannot ask does not close.");

        Console.WriteLine("  wpd-result-put-away without a screen that asks nothing is put away");
    }

    // The close of the window asks only for a result that was not output, once for a version, and again for another version.
    private static async Task ResultPutAwayCloseAsksOncePerVersionAsync()
    {
        using var rig = await PutAwayRigAsync("run-111-9");
        var stage = rig.Stage;

        // Nothing on the screen: nothing to ask.
        using (var empty = await PutAwayRigAsync(fixture: "state-capture-failed"))
        {
            Check.True(empty.Stage.ConfirmCloseWithResult() && empty.Asked.Count == 0, "A result that is not offered for output is closed over without a question.");
        }

        // Going back: the window does not close, and nothing of the result is touched.
        rig.Answer = false;
        Check.False(stage.ConfirmCloseWithResult(), "Going back keeps the window open.");
        Check.Equal(1, rig.Asked.Count);
        Check.True(rig.Asked[0] == WpdCaptureStageViewModel.CloseConfirmation, "The close asks with its own sentence.");
        Check.True(stage.IsResultPanelVisible && stage.CanRetake, "The result is on the screen as it was.");
        Check.Equal(0, rig.Client.Dismiss.Presses.Count);
        Check.Equal(0, rig.Client.Calls.Count);

        // A yes lets the window close, and the same version is not asked about again when the close is tried again.
        rig.Answer = true;
        Check.True(stage.ConfirmCloseWithResult(), "A yes lets the window go on closing.");
        Check.Equal(2, rig.Asked.Count);
        Check.True(stage.ConfirmCloseWithResult(), "The same version is not asked about twice.");
        Check.Equal(2, rig.Asked.Count);
        Check.True(stage.IsResultPanelVisible && rig.Client.Dismiss.Presses.Count == 0, "Closing is not a retake: the screen sends no put-away.");

        // Another version is another question.
        byte[] two = [0xff, 0xd8, 7, 0xff, 0xd9];
        await stage.ApplyStateAsync(AdjustRemade(rig.Root.FullName, rig.Ended, 2, two));
        await OneSettleAsync();
        Check.True(stage.ConfirmCloseWithResult(), "The other version is answered with a yes.");
        Check.Equal(3, rig.Asked.Count);

        // A result that was output is closed over without a question.
        rig.ChooseFolder();
        await rig.PressOutputAsync();
        Check.False(stage.HasUnoutputResult, "The version on the screen was written.");
        Check.True(stage.ConfirmCloseWithResult(), "A result that was output is closed over.");
        Check.Equal(3, rig.Asked.Count);

        Console.WriteLine("  wpd-result-put-away the close asks once per version, only for a result that was not output");
    }

    // The question is asked in one window at a time. A close that is tried while the question of the retake (or of an earlier close) is open
    // is not asked as a second window: it is answered no, and the question that is open is the one that is answered.
    private static async Task ResultPutAwayOneAskingWindowAtATimeAsync()
    {
        using var rig = await PutAwayRigAsync("run-111-10");
        var stage = rig.Stage;
        var inner = new List<bool>();
        var asked = 0;
        stage.Confirm = confirm =>
        {
            asked++;
            rig.Asked.Add(confirm);
            inner.Add(stage.ConfirmCloseWithResult());
            return true;
        };

        stage.RetakeCommand.Execute(null);
        await OneSettleAsync();

        Check.Equal(1, asked);
        Check.Equal(1, rig.Asked.Count);
        Check.True(inner.Count == 1 && !inner[0], "A close tried inside the question is answered no and asks nothing.");
        Check.False(stage.IsResultPanelVisible, "The question that was open was answered yes, and the result is put away.");
        Check.Equal(1, rig.Client.Dismiss.Presses.Count);
        Check.Equal(0, rig.Client.Calls.Count);

        // Once a question is answered the next one can be asked, here with the answer no, for a version that was not let go.
        using var other = await PutAwayRigAsync("run-111-11");
        other.Answer = false;
        Check.False(other.Stage.ConfirmCloseWithResult(), "Going back keeps the window open.");
        Check.Equal(1, other.Asked.Count);
        Check.False(other.Stage.ConfirmCloseWithResult(), "A close that was answered no is asked again.");
        Check.Equal(2, other.Asked.Count);

        Console.WriteLine("  wpd-result-put-away only one asking window is open at a time");
    }
}
