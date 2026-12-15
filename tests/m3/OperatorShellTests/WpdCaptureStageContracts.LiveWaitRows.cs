using System.IO;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The rows that the Agent gives for the live view that is starting or stopped (kinds liveStarting and liveIdle) and for the advice after a
// result was put away (kind drawingSwap), in the view model (no window). The rows are built here from the sentences of the table the owner is
// shown; a check compares the text itself. The screen makes none of these sentences, counts no seconds and sends nothing.
internal static partial class WpdCaptureStageContracts
{
    private const string LiveWaitStarting3 = "ライブを始めています（3 秒）";
    private const string LiveWaitStarting4 = "ライブを始めています（4 秒）";
    private const string LiveWaitStarting65 = "ライブを始めています（1 分 5 秒）";
    private const string LiveWaitIdle = "ライブは止まっています。［ライブを始める］で始まります";
    private const string LiveWaitDrawingSwap = "図面を入れ替えた時は、手を離してから［自動調整］を押し、それから撮影してください";

    // The row kind of the sentence about the size of one pixel of the live picture against the shot (#456). One constant, so that a rename
    // on the Agent's side is one change here. The text is placeholder data: what is compared is that the row is shown as it came.
    // ※仮定: the kind is livePixelScale.
    private const string LivePixelScaleKind = "livePixelScale";
    private const string LivePixelScaleText = "row-live-pixel-scale";

    // The group alone (--wpd-live-wait-rows): it opens no window, so it can run while an operator app is open.
    public static Task RunLiveWaitRowsAsync() => LiveWaitRowsAllAsync();

    private static async Task LiveWaitRowsAllAsync()
    {
        await LiveWaitRowsAreSaidInThePlaceOfThePictureAsync();
        await LiveWaitRowsAreSaidAfterACaptureEndedAsync();
        await LiveWaitRowsAreLeftOutOfTheCaptureRowsAsync();
        await LivePixelScaleRowIsShownAmongTheCaptureRowsAsync();
        await LiveWaitRowsStayInTheCaptureRowsOfTheViewOfEachCameraAsync();
        await LiveWaitRowsChangeNothingForOtherStatesAsync();
        await LiveWaitRowsOfTheSharedSamplesAsync();
        LiveWaitRowsSources();
    }

    // The same rows read from the samples that the Agent's side also compares with its session (#453, #304; the section liveRows of the
    // index): the screen says the starting row in the place of the picture, shows the drawingSwap row among the capture rows, and leaves the
    // liveStopped row of a result out of both.
    private static async Task LiveWaitRowsOfTheSharedSamplesAsync()
    {
        var client = new FakeClient();
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-live-wait-rows-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        stage.SetScreenAllowsActions(true);
        try
        {
            var starting = State("state-live-starting");
            var startingRow = starting.Capture.Rows.Single(row => row.Kind == "liveStarting");
            await OnePollAsync(client, stage, starting);
            Check.Equal(startingRow.Text, stage.LivePlaceholderText);
            Check.Equal("liveStarting", stage.LivePlaceholderAnnounceKey);
            Check.False(stage.CaptureRows.Any(row => row.Kind == "liveStarting"), "The starting row of the sample is not said twice.");

            var swap = State("state-capture-drawing-swap");
            var swapRow = swap.Capture.Rows[^1];
            Check.Equal("drawingSwap", swapRow.Kind);
            await OnePollAsync(client, stage, swap);
            Check.True(stage.CaptureRows.Any(row => row.Kind == "drawingSwap" && row.Text == swapRow.Text),
                "The drawingSwap row of the sample is shown among the capture rows.");
            Check.False(stage.LivePlaceholderText == swapRow.Text, "The drawingSwap row is not said in the place of the picture.");

            var stopped = State("state-capture-composite-live-stopped");
            var stoppedRow = stopped.Capture.Result!.Rows[^1];
            Check.Equal("liveStopped", stoppedRow.Kind);
            await OnePollAsync(client, stage, stopped);
            Check.False(stage.CaptureRows.Any(row => row.Kind == "liveStopped"), "The liveStopped row of a result is not a capture row.");
            Check.False(stage.LivePlaceholderText == stoppedRow.Text, "The liveStopped row is not said in the place of the picture.");

            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-live-wait-rows the shared samples of the three rows are said where the rows belong");
    }

    private static WpdV3Row LiveWaitRow(string kind, string text) => new() { Kind = kind, Text = text };

    private static WpdV3StateResult LiveWaitStateWith(WpdV3StateResult state, params WpdV3Row[] rows) =>
        state with { Capture = state.Capture with { Rows = [.. state.Capture.Rows, .. rows] } };

    // No capture and no picture: the place of the picture says the Agent's row as it comes, each read, and the key that the read-out follows
    // is the kind of the row, so that seconds changing in the sentence do not read it out again.
    private static async Task LiveWaitRowsAreSaidInThePlaceOfThePictureAsync()
    {
        var client = new FakeClient();
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-live-wait-rows-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        stage.SetScreenAllowsActions(true);
        try
        {
            var plain = State("state-live");
            Check.True(plain.Capture.Status == WpdV3CaptureStatus.None && plain.Capture.Rows.Count == 0,
                "The fixture is a state with no capture and no rows.");

            // No row: as before.
            await OnePollAsync(client, stage, plain);
            Check.Equal(string.Empty, stage.LivePlaceholderText);
            Check.False(stage.HasLivePlaceholder, "With no row the place of the picture says nothing.");
            Check.Equal(string.Empty, stage.LivePlaceholderAnnounceKey);

            // The live view is starting: the sentence is the Agent's, and the next read's sentence replaces it.
            await OnePollAsync(client, stage, LiveWaitStateWith(plain, LiveWaitRow("liveStarting", LiveWaitStarting3)));
            Check.Equal(LiveWaitStarting3, stage.LivePlaceholderText);
            Check.True(stage.HasLivePlaceholder, "The place of the picture says the row.");
            Check.Equal("liveStarting", stage.LivePlaceholderAnnounceKey);

            await OnePollAsync(client, stage, LiveWaitStateWith(plain, LiveWaitRow("liveStarting", LiveWaitStarting4)));
            Check.Equal(LiveWaitStarting4, stage.LivePlaceholderText);
            Check.Equal("liveStarting", stage.LivePlaceholderAnnounceKey);

            await OnePollAsync(client, stage, LiveWaitStateWith(plain, LiveWaitRow("liveStarting", LiveWaitStarting65)));
            Check.Equal(LiveWaitStarting65, stage.LivePlaceholderText);
            Check.Equal("liveStarting", stage.LivePlaceholderAnnounceKey);

            // The live view is stopped: the other kind, with its own key.
            await OnePollAsync(client, stage, LiveWaitStateWith(plain, LiveWaitRow("liveIdle", LiveWaitIdle)));
            Check.Equal(LiveWaitIdle, stage.LivePlaceholderText);
            Check.Equal("liveIdle", stage.LivePlaceholderAnnounceKey);

            // A read without the row says nothing: no row of an earlier read is kept.
            await OnePollAsync(client, stage, plain);
            Check.Equal(string.Empty, stage.LivePlaceholderText);
            Check.False(stage.HasLivePlaceholder, "The row of the earlier read is not kept.");
            Check.Equal(string.Empty, stage.LivePlaceholderAnnounceKey);

            // The advice after a result is not a row of the picture's place.
            await OnePollAsync(client, stage, LiveWaitStateWith(plain, LiveWaitRow("drawingSwap", LiveWaitDrawingSwap)));
            Check.Equal(string.Empty, stage.LivePlaceholderText);
            Check.False(stage.HasLivePlaceholder, "The drawingSwap row is not said in the place of the picture.");

            // The individual cameras show no line in the place of the joined picture.
            await OnePollAsync(client, stage, LiveWaitStateWith(plain, LiveWaitRow("liveIdle", LiveWaitIdle)));
            Check.Equal(LiveWaitIdle, stage.LivePlaceholderText);
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            Check.Equal(string.Empty, stage.LivePlaceholderText);
            Check.False(stage.HasLivePlaceholder, "The place of the joined picture is not used in the view of each camera.");
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            Check.Equal(LiveWaitIdle, stage.LivePlaceholderText);

            // The screen sent nothing of its own.
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-live-wait-rows the place of the picture says the Agent's row of each read and its key is the kind");
    }

    // After a capture the status of the capture stays ended in the Agent, also when Live View starts again after the result was put away. The
    // Agent alone decides when it gives a wait row, so the place of the picture says it in that status too, and the row is still left out of the
    // capture rows.
    private static async Task LiveWaitRowsAreSaidAfterACaptureEndedAsync()
    {
        var client = new FakeClient();
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-live-wait-rows-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        stage.SetScreenAllowsActions(true);
        try
        {
            var ended = State("state-capture-failed");
            Check.True(ended.Capture.Status == WpdV3CaptureStatus.Ended, "The fixture is a state whose capture ended.");

            await OnePollAsync(client, stage, ended);
            Check.Equal(string.Empty, stage.LivePlaceholderText);

            await OnePollAsync(client, stage, LiveWaitStateWith(ended, LiveWaitRow("liveStarting", LiveWaitStarting3)));
            Check.Equal(LiveWaitStarting3, stage.LivePlaceholderText);
            Check.Equal("liveStarting", stage.LivePlaceholderAnnounceKey);
            Check.False(stage.CaptureRows.Any(row => row.Kind == "liveStarting"), "The starting row is not said twice.");

            await OnePollAsync(client, stage, LiveWaitStateWith(ended, LiveWaitRow("liveIdle", LiveWaitIdle)));
            Check.Equal(LiveWaitIdle, stage.LivePlaceholderText);
            Check.Equal("liveIdle", stage.LivePlaceholderAnnounceKey);

            await OnePollAsync(client, stage, ended);
            Check.Equal(string.Empty, stage.LivePlaceholderText);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-live-wait-rows the place of the picture says the Agent's row after a capture ended too");
    }

    // The preparation area does not say the two rows again; every other row, the drawingSwap row included, is shown as it comes.
    private static async Task LiveWaitRowsAreLeftOutOfTheCaptureRowsAsync()
    {
        var client = new FakeClient();
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-live-wait-rows-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        stage.SetScreenAllowsActions(true);
        try
        {
            var plain = State("state-live");

            // No wait row: the list is the Agent's own list.
            await OnePollAsync(client, stage, plain);
            Check.Equal(0, stage.CaptureRows.Count);
            var progressOnly = State("state-capture-capturing");
            await OnePollAsync(client, stage, progressOnly);
            Check.True(stage.CaptureRows.SequenceEqual(progressOnly.Capture.Rows), "With nothing to leave out the Agent's rows are shown as they are.");
            await OnePollAsync(client, stage, plain);

            var starting = LiveWaitStateWith(plain, LiveWaitRow("liveStarting", LiveWaitStarting3),
                LiveWaitRow("drawingSwap", LiveWaitDrawingSwap));
            await OnePollAsync(client, stage, starting);
            Check.True(stage.CaptureRows.Select(row => row.Kind).SequenceEqual(["drawingSwap"]),
                "The starting row is left out and the drawingSwap row is shown.");
            Check.Equal(LiveWaitDrawingSwap, stage.CaptureRows[0].Text);
            Check.True(ReferenceEquals(stage.CaptureRows, stage.CaptureRows), "The same state gives the same list.");

            var idle = LiveWaitStateWith(plain, LiveWaitRow("liveIdle", LiveWaitIdle));
            await OnePollAsync(client, stage, idle);
            Check.Equal(0, stage.CaptureRows.Count);

            // The row that stays in the list follows the state that is held now.
            await OnePollAsync(client, stage, LiveWaitStateWith(plain, LiveWaitRow("drawingSwap", LiveWaitDrawingSwap)));
            Check.True(stage.CaptureRows.Select(row => row.Kind).SequenceEqual(["drawingSwap"]),
                "The drawingSwap row of the state that is held now is the only row.");
            await OnePollAsync(client, stage, plain);
            Check.Equal(0, stage.CaptureRows.Count);

            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-live-wait-rows the capture rows leave out the two wait rows and keep the drawingSwap row");
    }

    // A row of the kind livePixelScale is an open-set kind: it is not left out like the two wait rows, it is not said in the place of the
    // picture, and it keeps its place after the rows that come before it (the position rows).
    private static async Task LivePixelScaleRowIsShownAmongTheCaptureRowsAsync()
    {
        var client = new FakeClient();
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-live-pixel-scale-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        stage.SetScreenAllowsActions(true);
        try
        {
            var plain = State("state-live");
            await OnePollAsync(client, stage, plain);
            Check.Equal(0, stage.CaptureRows.Count);

            var position = LiveWaitRow("position", "row-position");
            var scale = LiveWaitRow(LivePixelScaleKind, LivePixelScaleText);
            await OnePollAsync(client, stage, LiveWaitStateWith(plain, position, scale));
            Check.True(stage.CaptureRows.Select(row => row.Kind).SequenceEqual(["position", LivePixelScaleKind]),
                "The row is shown among the capture rows, after the position row.");
            Check.Equal(LivePixelScaleText, stage.CaptureRows[1].Text);
            Check.False(stage.HasLivePlaceholder || stage.LivePlaceholderText == LivePixelScaleText,
                "The row is not said in the place of the picture.");

            // With a wait row beside it only the wait row is left out, and the order of the others is the Agent's.
            await OnePollAsync(client, stage, LiveWaitStateWith(plain, position, LiveWaitRow("liveStarting", LiveWaitStarting3), scale,
                LiveWaitRow("drawingSwap", LiveWaitDrawingSwap)));
            Check.True(stage.CaptureRows.Select(row => row.Kind).SequenceEqual(["position", LivePixelScaleKind, "drawingSwap"]),
                "Only the starting row is left out.");
            Check.Equal("liveStarting", stage.LivePlaceholderAnnounceKey);

            // The row follows the state that is held now: a state without it shows none.
            await OnePollAsync(client, stage, LiveWaitStateWith(plain, position));
            Check.True(stage.CaptureRows.Select(row => row.Kind).SequenceEqual(["position"]), "A state without the row shows no such row.");
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-live-wait-rows a livePixelScale row is shown among the capture rows as it comes");
    }

    // In the view of each camera the place of the joined picture is not used, so the two wait rows are said among the capture rows, as they
    // come (#456, the owner's answer of 2026-12-15). The list follows the view the moment it changes, and the sentences are not changed.
    private static async Task LiveWaitRowsStayInTheCaptureRowsOfTheViewOfEachCameraAsync()
    {
        // The view of each camera reads the picture of each camera at a state read, so the fake gives one.
        var client = new FakeClient { FrameFor = AfFrames() };
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-live-wait-rows-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        stage.SetScreenAllowsActions(true);
        try
        {
            var plain = State("state-live");
            var changed = new List<string>();
            stage.PropertyChanged += (_, args) => changed.Add(args.PropertyName ?? string.Empty);

            // The joined view leaves the two rows out; the view of each camera keeps them, in the Agent's order, with the other rows.
            var starting = LiveWaitStateWith(plain, LiveWaitRow("position", "row-position"), LiveWaitRow("liveStarting", LiveWaitStarting3),
                LiveWaitRow("drawingSwap", LiveWaitDrawingSwap));
            await OnePollAsync(client, stage, starting);
            Check.True(stage.IsJoinedView && stage.CaptureRows.Select(row => row.Kind).SequenceEqual(["position", "drawingSwap"]),
                "The joined view leaves the starting row out.");

            changed.Clear();
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            Check.True(changed.Contains(string.Empty) || changed.Contains(nameof(WpdCaptureStageViewModel.CaptureRows)), "The change of the view is told.");
            Check.True(stage.CaptureRows.Select(row => row.Kind).SequenceEqual(["position", "liveStarting", "drawingSwap"]),
                "The view of each camera keeps the starting row among the capture rows.");
            Check.Equal(LiveWaitStarting3, stage.CaptureRows[1].Text);
            Check.Equal(string.Empty, stage.LivePlaceholderText);

            // The next read's sentence replaces it, and the idle row is kept in the same way.
            await OnePollAsync(client, stage, LiveWaitStateWith(plain, LiveWaitRow("liveStarting", LiveWaitStarting4)));
            Check.True(stage.CaptureRows.Select(row => row.Text).SequenceEqual([LiveWaitStarting4]), "The row of the state that is held now is shown.");
            await OnePollAsync(client, stage, LiveWaitStateWith(plain, LiveWaitRow("liveIdle", LiveWaitIdle)));
            Check.True(stage.CaptureRows.Select(row => row.Text).SequenceEqual([LiveWaitIdle]), "The stopped row is shown in the view of each camera.");
            await OnePollAsync(client, stage, plain);
            Check.Equal(0, stage.CaptureRows.Count);

            // Back to the joined view the rows are left out again, and the same state gives the same list.
            await OnePollAsync(client, stage, LiveWaitStateWith(plain, LiveWaitRow("liveIdle", LiveWaitIdle)));
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            Check.Equal(0, stage.CaptureRows.Count);
            Check.Equal(LiveWaitIdle, stage.LivePlaceholderText);
            Check.True(ReferenceEquals(stage.CaptureRows, stage.CaptureRows), "The same state and view give the same list.");
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-live-wait-rows the view of each camera keeps the two wait rows among the capture rows");
    }

    // While a capture runs the place of the picture says the progress row as it did; a wait row that comes with it is not said there, and the
    // read-out follows the sentence itself as before.
    private static async Task LiveWaitRowsChangeNothingForOtherStatesAsync()
    {
        var client = new FakeClient();
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-live-wait-rows-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        stage.SetScreenAllowsActions(true);
        try
        {
            foreach (var name in new[] { "state-capture-stopping-live", "state-capture-capturing", "state-capture-composing" })
            {
                var state = State(name);
                var progress = state.Capture.Rows.First(row => row.Kind == "progress").Text;

                await OnePollAsync(client, stage, state);
                Check.Equal(progress, stage.LivePlaceholderText);
                Check.Equal(progress, stage.LivePlaceholderAnnounceKey);

                var withWait = LiveWaitStateWith(state, LiveWaitRow("liveStarting", LiveWaitStarting3));
                await OnePollAsync(client, stage, withWait);
                Check.Equal(progress, stage.LivePlaceholderText);
                Check.Equal(progress, stage.LivePlaceholderAnnounceKey);
                Check.False(stage.CaptureRows.Any(row => row.Kind == "liveStarting"), $"{name}: the wait row is not in the capture rows.");
                Check.True(stage.CaptureRows.Any(row => row.Kind == "progress"), $"{name}: the progress row is.");
            }

            // A state with no row and no capture: as before.
            await OnePollAsync(client, stage, State("state-live"));
            Check.Equal(string.Empty, stage.LivePlaceholderText);
            Check.Equal(string.Empty, stage.LivePlaceholderAnnounceKey);
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-live-wait-rows a capture that runs keeps saying its progress row and the screen sent nothing");
    }

    // The screen holds none of the three sentences and no second counter: the sentences are the Agent's. The read-out of the place of the picture
    // follows the key that the view model gives.
    private static void LiveWaitRowsSources()
    {
        var model = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdCaptureStageViewModel.cs"));
        var window = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"));
        foreach (var fragment in new[] { "ライブを始めています（", "［ライブを始める］で始まります", "手を離してから" })
        {
            Check.False(model.Contains(fragment, StringComparison.Ordinal) || window.Contains(fragment, StringComparison.Ordinal),
                $"The screen holds no copy of the Agent's sentence \"{fragment}\".");
        }

        Check.True(window.Contains("controls:LiveRegion.AnnounceKey=\"{Binding LivePlaceholderAnnounceKey}\"", StringComparison.Ordinal),
            "The place of the picture is read out by the key of its row.");
        Console.WriteLine("  wpd-live-wait-rows the screen holds none of the Agent's sentences");
    }
}
