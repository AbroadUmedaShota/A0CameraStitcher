using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The colour of the frame on a camera's own picture (#442). The frame is coloured from the focus mark of the body's own report that the
// Agent gives with the optional answer afAreaMarks: green for true, red for false, grey for none or for a mark read from another frame than
// the frame of the AF area. The place that was asked for is a white dotted frame. The names say the side of the camera (left or right) and
// never its alias. An Agent without the marks, or a read that is refused, leaves the frames grey. The click on one camera's picture is what it
// was. The AF area answers are the Agent's own samples; the marks are built here from the shape of the answer.
internal static partial class WpdCaptureStageContracts
{
    private static async Task AfAreaMarksAllAsync()
    {
        AfMarksLookIsOneTableOfThreeValues();
        await AfMarksClientShapesAsync();
        await AfMarksColourFollowTheMarkAsync();
        await AfMarksOfAnotherFrameGiveGreyAsync();
        await AfMarksAreMatchedByAliasAsync();
        await AfMarksAgentWithoutThemKeepsGreyAndAsksOnceAsync();
        await AfMarksClickOfOneCameraIsUnchangedAsync();
        await AfMarksWindowAsync();
        AfMarksSources();
    }

    // A client that has the AF area and its marks. Nothing set in Marks: the Agent has no marks and refuses the read as unsupported.
    private sealed class MarksFake : FakeClient, IWpdAfAreaClient, IWpdAfAreaMarksClient
    {
        public WpdV3AfArea? Answer { get; set; }
        public WpdV3AfAreaMarks? Marks { get; set; }
        public List<WpdV3AfAreaPress> AfPresses { get; } = [];
        public int AfReads { get; private set; }
        public int MarkReads { get; private set; }

        public Task<WpdV3Reply<WpdV3AfArea>> ReadAfAreaAsync(CancellationToken cancellationToken = default)
        {
            AfReads++;
            return Task.FromResult(Answer is { } answer
                ? WpdV3Reply<WpdV3AfArea>.Accepted(answer)
                : WpdV3Reply<WpdV3AfArea>.Refused(AfUnsupported()));
        }

        public Task<WpdV3Reply<WpdV3PressResult>> MoveAfAreaAsync(WpdV3AfAreaPress press, CancellationToken cancellationToken = default)
        {
            AfPresses.Add(press);
            return Task.FromResult(WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult
                { Press = WpdV3Press.MoveAfArea, PressId = "test-press", AfArea = press }));
        }

        public Task<WpdV3Reply<WpdV3AfAreaMarks>> ReadAfAreaMarksAsync(CancellationToken cancellationToken = default)
        {
            MarkReads++;
            return Task.FromResult(Marks is { } marks
                ? WpdV3Reply<WpdV3AfAreaMarks>.Accepted(marks)
                : WpdV3Reply<WpdV3AfAreaMarks>.Refused(AfUnsupported()));
        }
    }

    // The marks of the two cameras of an AF area answer, each read from the frame the answer names (plus the given difference, to make
    // another frame). A mark that is null is the Agent's "no usable header": frame number 0.
    private static WpdV3AfAreaMarks MarksOf(WpdV3AfArea area, bool? first, bool? second, int firstDifference = 0, int secondDifference = 0) => new()
    {
        Cameras =
        [
            new() { Alias = area.Cameras[0].Alias, FrameNumber = first is null ? 0 : area.Cameras[0].FrameNumber + firstDifference, FocusMark = first },
            new() { Alias = area.Cameras[1].Alias, FrameNumber = second is null ? 0 : area.Cameras[1].FrameNumber + secondDifference, FocusMark = second },
        ],
    };

    private static readonly (bool? Mark, string Stroke, string Word, string Colour)[] MarkValues =
    [
        (true, "#00E600", "あり", "緑"),
        (false, "#FF3C3C", "なし", "赤"),
        (null, "#A0A0A0", "読み取れません", "灰色"),
    ];

    // The look is one table of three values; the name says the side by the place in the Agent's answer (hello order), never the alias.
    // ※Assumption (the left camera is the first of hello, as in the Agent's sentences for the joined picture): to be confirmed on the rig (H1).
    private static void AfMarksLookIsOneTableOfThreeValues()
    {
        Check.Equal("#00E600", WpdJoinedAfFrameLook.StrokeOf(true));
        Check.Equal("#FF3C3C", WpdJoinedAfFrameLook.StrokeOf(false));
        Check.Equal("#A0A0A0", WpdJoinedAfFrameLook.StrokeOf(null));
        Check.Equal("#FFFFFF", WpdJoinedAfFrameLook.RequestedStroke);
        Check.Equal("左のカメラの AF 枠（本体の合焦の印: あり）", WpdJoinedAfFrameLook.NameOf(0, true));
        Check.Equal("右のカメラの AF 枠（本体の合焦の印: なし）", WpdJoinedAfFrameLook.NameOf(1, false));
        Check.Equal("左のカメラの AF 枠（本体の合焦の印: 読み取れません）", WpdJoinedAfFrameLook.NameOf(0, null));
        Check.Equal("右のカメラの AF 枠（本体の合焦の印: あり）", WpdJoinedAfFrameLook.NameOf(2, true));
        Check.Equal("クリックした位置の枠（白の点線）", WpdJoinedAfFrameLook.RequestedName);
        foreach (var mark in new bool?[] { true, false, null })
        {
            Check.False(WpdJoinedAfFrameLook.NameOf(0, mark).Contains("CAM-", StringComparison.Ordinal), "A name never says the alias.");
        }

        Console.WriteLine("  wpd-af-area-marks the look is one table of three values and names the side");
    }

    // The lifecycle's client carries the read in every shape: an Agent that has it is read through it and a read is not a press; a client
    // without it answers the read as unsupported and sends nothing.
    private static async Task AfMarksClientShapesAsync()
    {
        var area = AfAnswer("af-area-ready");
        var marks = MarksOf(area, true, false);

        var inner = new MarksFake { Marks = marks };
        using (var process = new FakeProcess())
        {
            var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
            var talk = new WpdAgentTalkV3(_ => inner, new WpdAgentLifecycleOptions(), (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
            var client = talk.CreateClient(run, new UnusedTransport());
            run.Attach(client);
            Check.True(client is IWpdAfAreaMarksClient, "The lifecycle's client has the marks part.");

            var read = await ((IWpdAfAreaMarksClient)client).ReadAfAreaMarksAsync();
            Check.True(inner.MarkReads == 1 && read.Succeeded && ReferenceEquals(read.Value, marks), "The read reaches the client it wraps and comes back as it is.");
            Check.False(run.PressAttempted, "A read is not a press.");
        }

        var without = new FakeClient();
        using (var process = new FakeProcess())
        {
            var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
            var talk = new WpdAgentTalkV3(_ => without, new WpdAgentLifecycleOptions(), (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
            var client = talk.CreateClient(run, new UnusedTransport());
            run.Attach(client);

            var read = await ((IWpdAfAreaMarksClient)client).ReadAfAreaMarksAsync();
            Check.True(!read.Succeeded && read.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                "A client without the part answers the read as an Agent without it does.");
            Check.True(!run.PressAttempted && without.Calls.Count == 0, "The refused read sends nothing and counts as no press.");
        }

        Console.WriteLine("  wpd-af-area-marks the lifecycle client carries the read in every shape");
    }

    // The colour of each frame copies the three values of the mark, for every pair of values: true is green, false is red, null is grey.
    // The names say the side and the mark in words, so the colour is not the only carrier. The marks move no frame.
    private static async Task AfMarksColourFollowTheMarkAsync()
    {
        var area = AfAnswer("af-area-ready");
        var client = new MarksFake { Answer = area, Marks = MarksOf(area, true, true) };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            var paneA = AfPane(stage, "CAM-A");
            var paneB = AfPane(stage, "CAM-B");
            Check.True(paneA.IsAfReportedVisible && paneB.IsAfReportedVisible, "Both reported frames are drawn.");
            var rectA = paneA.AfReported;
            var rectB = paneB.AfReported;

            foreach (var first in MarkValues)
            {
                foreach (var second in MarkValues)
                {
                    client.Marks = MarksOf(area, first.Mark, second.Mark);
                    await AfPollAsync(client, stage);
                    Check.Equal(first.Stroke, paneA.AfReportedStroke);
                    Check.Equal(second.Stroke, paneB.AfReportedStroke);
                    Check.Equal($"左のカメラの AF 枠（本体の合焦の印: {first.Word}）", paneA.AfReportedName);
                    Check.Equal($"右のカメラの AF 枠（本体の合焦の印: {second.Word}）", paneB.AfReportedName);
                    Check.True(paneA.AfReportedHelpText.StartsWith($"{first.Colour}の枠", StringComparison.Ordinal) &&
                               paneB.AfReportedHelpText.StartsWith($"{second.Colour}の枠", StringComparison.Ordinal),
                        "The help text names the colour the mark gives.");
                    Check.True(paneA.AfReported == rectA && paneB.AfReported == rectB, "The mark moves no frame.");
                }
            }

            // A frame that is not drawn carries no name or help, whatever the mark says; the colour is then the grey.
            client.Marks = MarksOf(area, true, true);
            client.Answer = area with { Cameras = [area.Cameras[0] with { Reported = null }, area.Cameras[1]] };
            await AfPollAsync(client, stage);
            Check.True(!paneA.IsAfReportedVisible && paneA.AfReportedName.Length == 0 && paneA.AfReportedHelpText.Length == 0,
                "A camera without a reported frame has no name.");
            Check.True(paneB.IsAfReportedVisible && paneB.AfReportedName.Length > 0, "The other camera keeps its own.");

            // A rectangle of another size than the picture is not drawn, so it carries no name either.
            client.Answer = area with { Cameras = area.Cameras.Select(camera => camera with { FrameWidth = camera.FrameWidth + 1 }).ToArray() };
            await AfPollAsync(client, stage);
            Check.True(!paneA.IsAfReportedVisible && paneA.AfReportedName.Length == 0 && paneB.AfReportedName.Length == 0,
                "A frame of another size draws no frame and names none.");
            Check.True(paneA.AfReportedStroke == "#A0A0A0" && paneB.AfReportedStroke == "#A0A0A0", "The colour of a frame that is not drawn is the grey.");

            // The marks are read in the per-camera view only, and nothing of them stays on the panes when the view is left.
            client.Answer = area;
            await AfPollAsync(client, stage);
            Check.Equal("#00E600", paneA.AfReportedStroke);
            var readsBefore = client.MarkReads;
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            Check.True(!paneA.IsAfPictureActive && paneA.AfReportedName.Length == 0, "Leaving the per-camera view leaves no frame or name.");
            await AfPollAsync(client, stage);
            Check.Equal(readsBefore, client.MarkReads);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area-marks the colour of each frame copies the mark, whatever the pair of values");
    }

    // A mark applies only to the frame it was read from: the same frame number as the entry of the AF area, for each camera on its own.
    // A mark of another frame (older or newer), or a stale answer after the AF area moved on, gives the grey and never the colour of
    // another frame.
    private static async Task AfMarksOfAnotherFrameGiveGreyAsync()
    {
        var area = AfAnswer("af-area-ready");
        var client = new MarksFake { Answer = area, Marks = MarksOf(area, true, false) };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            var paneA = AfPane(stage, "CAM-A");
            var paneB = AfPane(stage, "CAM-B");

            foreach (var difference in new[] { -1, 1 })
            {
                // Both cameras read from another frame.
                client.Marks = MarksOf(area, true, false, difference, difference);
                await AfPollAsync(client, stage);
                Check.True(paneA.IsAfReportedVisible && paneB.IsAfReportedVisible, "The frames are still drawn.");
                Check.True(paneA.AfReportedStroke == "#A0A0A0" && paneB.AfReportedStroke == "#A0A0A0",
                    $"A mark of another frame (difference {difference}) gives the grey for both cameras.");
                Check.True(paneA.AfReportedName.EndsWith("読み取れません）", StringComparison.Ordinal),
                    "The name says that no mark could be read for this frame.");

                // One camera's mark is of its frame and the other's is not: each is decided on its own.
                client.Marks = MarksOf(area, true, false, 0, difference);
                await AfPollAsync(client, stage);
                Check.True(paneA.AfReportedStroke == "#00E600" && paneB.AfReportedStroke == "#A0A0A0",
                    "The camera whose mark is of its frame is coloured, the other is grey.");
            }

            // The AF area moved on to a newer frame and the marks did not: the colour is not kept.
            client.Marks = MarksOf(area, true, false);
            await AfPollAsync(client, stage);
            Check.True(paneA.AfReportedStroke == "#00E600" && paneB.AfReportedStroke == "#FF3C3C", "The marks of the same frames colour the frames.");
            client.Answer = area with { Cameras = area.Cameras.Select(camera => camera with { FrameNumber = camera.FrameNumber + 1 }).ToArray() };
            await AfPollAsync(client, stage);
            Check.True(paneA.IsAfReportedVisible && paneA.AfReportedStroke == "#A0A0A0" && paneB.AfReportedStroke == "#A0A0A0",
                "A frame of the AF area that the marks were not read from is grey.");

            // No usable header (the Agent's null mark, frame number 0) is the grey as well.
            client.Answer = area;
            client.Marks = MarksOf(area, null, null);
            await AfPollAsync(client, stage);
            Check.True(paneA.AfReportedStroke == "#A0A0A0" && paneB.AfReportedStroke == "#A0A0A0", "No usable header is grey.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area-marks a mark of another frame gives the grey");
    }

    // A mark belongs to the pane of its alias, as the entry of the AF area does, never by its place in the list. The side in a name is the
    // place of the camera in the answer of the AF area.
    private static async Task AfMarksAreMatchedByAliasAsync()
    {
        var area = AfAnswer("af-area-ready");
        var forward = MarksOf(area, true, false);
        var client = new MarksFake { Answer = area, Marks = forward };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            var paneA = AfPane(stage, "CAM-A");
            var paneB = AfPane(stage, "CAM-B");

            // The list in the other order: each camera still gets its own mark.
            client.Marks = new WpdV3AfAreaMarks { Cameras = [forward.Cameras[1], forward.Cameras[0]] };
            await AfPollAsync(client, stage);
            Check.Equal("#00E600", paneA.AfReportedStroke);
            Check.Equal("#FF3C3C", paneB.AfReportedStroke);
            Check.True(paneA.AfReportedName.StartsWith("左のカメラ", StringComparison.Ordinal) && paneB.AfReportedName.StartsWith("右のカメラ", StringComparison.Ordinal),
                "The side is the place of the camera in the answer of the AF area, not in the list of marks.");

            // A list that has no entry for a camera leaves that camera grey and the other coloured.
            client.Marks = new WpdV3AfAreaMarks { Cameras = [forward.Cameras[0]] };
            await AfPollAsync(client, stage);
            Check.True(paneA.AfReportedStroke == "#00E600" && paneB.AfReportedStroke == "#A0A0A0", "A camera without an entry is grey.");

            // The list of the AF area in the other order than hello: the side follows its order, the colour follows the alias.
            var swapped = area with { Cameras = [area.Cameras[1], area.Cameras[0]] };
            client.Answer = swapped;
            client.Marks = forward;
            await AfPollAsync(client, stage);
            Check.True(paneB.AfReportedName.StartsWith("左のカメラ", StringComparison.Ordinal) && paneA.AfReportedName.StartsWith("右のカメラ", StringComparison.Ordinal),
                "The side follows the place in the answer of the AF area.");
            Check.True(paneA.AfReportedStroke == "#00E600" && paneB.AfReportedStroke == "#FF3C3C", "The colour follows the alias.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area-marks a mark belongs to the pane of its alias");
    }

    // An Agent without the marks draws the frames as it did, in the grey, and asks once. A refused read leaves the grey and nothing else.
    private static async Task AfMarksAgentWithoutThemKeepsGreyAndAsksOnceAsync()
    {
        var area = AfAnswer("af-area-ready");

        // A client that has no marks part at all.
        var plain = new AfFake { Answer = area };
        var (plainStage, plainRoot) = AfStage(plain);
        try
        {
            for (var round = 0; round < 3; round++)
                await AfPollAsync(plain, plainStage);
            foreach (var pane in plainStage.Panes)
            {
                Check.True(pane.IsAfReportedVisible && pane.AfReportedStroke == "#A0A0A0", "The frame is drawn, in the grey.");
                Check.True(pane.AfReportedName.EndsWith("読み取れません）", StringComparison.Ordinal), "The name says that no mark could be read.");
            }
        }
        finally
        {
            plainStage.Close();
            plainRoot.Delete(recursive: true);
        }

        // An Agent that answers the read as unsupported: asked once, never again, and nothing is sent.
        var unsupported = new MarksFake { Answer = area };
        var (stage, root) = AfStage(unsupported);
        try
        {
            for (var round = 0; round < 3; round++)
                await AfPollAsync(unsupported, stage);
            Check.Equal(1, unsupported.MarkReads);
            Check.True(unsupported.AfReads >= 3, "The AF area itself is still read at every pass.");
            foreach (var pane in stage.Panes)
            {
                Check.True(pane.IsAfReportedVisible && pane.AfReportedStroke == "#A0A0A0", "The frame is drawn, in the grey.");
            }

            // Marks that appear later are not read: an Agent that said it has none is not asked again.
            unsupported.Marks = MarksOf(area, true, false);
            for (var round = 0; round < 2; round++)
                await AfPollAsync(unsupported, stage);
            Check.Equal(1, unsupported.MarkReads);
            Check.Equal("#A0A0A0", AfPane(stage, "CAM-A").AfReportedStroke);
            Check.True(unsupported.AfPresses.Count == 0 && unsupported.Calls.Count == 0, "Nothing is sent.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        // An Agent that has no AF area is not asked for marks at all.
        var noArea = new MarksFake { Marks = MarksOf(area, true, false) };
        var (noAreaStage, noAreaRoot) = AfStage(noArea);
        try
        {
            for (var round = 0; round < 2; round++)
                await AfPollAsync(noArea, noAreaStage);
            Check.Equal(0, noArea.MarkReads);
            Check.True(noAreaStage.Panes.All(pane => !pane.IsAfPictureActive && pane.AfReportedName.Length == 0), "Nothing of the AF area is shown.");
        }
        finally
        {
            noAreaStage.Close();
            noAreaRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area-marks an Agent without them keeps the grey and is asked once");
    }

    // The click on one camera's picture is what it was: one press for one click, from the entry on screen, whatever the marks say, and a read
    // of the marks sends nothing.
    private static async Task AfMarksClickOfOneCameraIsUnchangedAsync()
    {
        var area = AfAnswer("af-area-ready");
        var client = new MarksFake { Answer = area, Marks = MarksOf(area, false, true) };
        var (stage, root) = AfStage(client);
        try
        {
            for (var round = 0; round < 3; round++)
                await AfPollAsync(client, stage);
            Check.True(client.MarkReads >= 3 && client.AfPresses.Count == 0 && client.Calls.Count == 0, "Reading the marks sends nothing.");

            Check.True(AfCanClick(stage, "CAM-A", 320.5, 212.7), "A click is taken where the Agent allows it, whatever the mark says.");
            AfClick(stage, "CAM-A", 320.5, 212.7);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(1, client.AfPresses.Count);
            var press = client.AfPresses[0];
            Check.True(press.CameraAlias == "CAM-A" && press.X == 320 && press.Y == 212 && press.FrameWidth == 640 && press.FrameHeight == 424 &&
                       press.SeenFrame == area.Cameras[0].FrameNumber,
                "The press is the one it was: the clicked pixel, the size of the picture and the frame number of the entry.");
            Check.Equal(0, client.Calls.Count);

            // No second click before the Agent's next state, and nothing is sent again by itself.
            Check.False(AfCanClick(stage, "CAM-A", 100, 100), "No second click before the Agent's next state.");
            for (var round = 0; round < 3; round++)
                await AfPollAsync(client, stage);
            Check.Equal(1, client.AfPresses.Count);

            // A frame whose mark is grey, red or none takes the click as well.
            client.Marks = MarksOf(area, null, null);
            await AfPollAsync(client, stage);
            Check.True(AfCanClick(stage, "CAM-B", 10, 10), "A frame without a mark takes the click.");
            AfClick(stage, "CAM-B", 10, 10);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.AfPresses.Count == 2 && client.AfPresses[1].CameraAlias == "CAM-B", "The next click is the next press, from its own entry.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area-marks the click of one camera is unchanged");
    }

    // The window: the reported frame takes the colour the pane gives, with its name and help text; the place that was asked for is a white
    // dotted frame, 2 pixels wide, as on the joined picture.
    private static async Task AfMarksWindowAsync()
    {
        var area = AfAnswer("af-area-ready");
        var client = new MarksFake { Answer = area, Marks = MarksOf(area, true, false), FrameFor = AfFrames() };
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-af-marks-window-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        var window = new MainWindow(root.FullName, stage)
        {
            Left = -10000,
            Top = -10000,
            ShowActivated = false,
            ShowInTaskbar = false,
        };
        try
        {
            window.Show();
            await System.Windows.Threading.Dispatcher.Yield();
            var shell = (OperatorShellViewModel)window.DataContext;
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            stage.SetScreenAllowsActions(true);
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            await AfPollAsync(client, stage);
            window.UpdateLayout();

            var grids = VisualDescendants<Grid>(window)
                .Where(grid => AutomationProperties.GetAutomationId(grid) == "WpdAfPicture" && grid.IsVisible).ToArray();
            Check.Equal(2, grids.Length);
            var panes = grids.Select(grid => (WpdLivePaneViewModel)grid.DataContext).ToArray();
            Check.True(panes[0].Alias == "CAM-A" && panes[1].Alias == "CAM-B", "The grids are in the order of the cameras.");

            for (var index = 0; index < grids.Length; index++)
            {
                var canvases = VisualDescendants<Canvas>(grids[index]).ToArray();
                Check.True(canvases.Length == 1 && !canvases[0].IsHitTestVisible, "The frames are on one canvas that takes no click.");
                var rectangles = canvases[0].Children.OfType<System.Windows.Shapes.Rectangle>().ToArray();
                Check.Equal(2, rectangles.Length);
                Check.True(rectangles.All(rectangle => !rectangle.IsHitTestVisible && rectangle.StrokeThickness == 2), "No frame takes a click, and each is 2 pixels wide.");

                // The first is the reported frame: the colour, the name and the help text of the pane, and a solid line.
                Check.Equal(JoinedColourText(index == 0 ? "#00E600" : "#FF3C3C"), JoinedStrokeText(rectangles[0])!);
                Check.True(rectangles[0].StrokeDashArray is null or { Count: 0 }, "The reported frame is solid.");
                Check.True(AutomationProperties.GetName(rectangles[0]) == panes[index].AfReportedName && panes[index].AfReportedName.Length > 0 &&
                           AutomationProperties.GetHelpText(rectangles[0]) == panes[index].AfReportedHelpText && panes[index].AfReportedHelpText.Length > 0,
                    "The reported frame carries the name and the help text that say the mark in words.");

                // The second is the place that was asked for: white and dotted whatever the mark says, with the name of that frame.
                Check.True(JoinedStrokeText(rectangles[1]) == JoinedColourText("#FFFFFF") && rectangles[1].StrokeDashArray is { Count: > 0 },
                    "The place that was asked for is a white dotted frame.");
                Check.Equal(WpdJoinedAfFrameLook.RequestedName, AutomationProperties.GetName(rectangles[1]));
            }

            Check.True(AutomationProperties.GetName(VisualDescendants<System.Windows.Shapes.Rectangle>(grids[0]).First()).StartsWith("左のカメラ", StringComparison.Ordinal) &&
                       AutomationProperties.GetName(VisualDescendants<System.Windows.Shapes.Rectangle>(grids[1]).First()).StartsWith("右のカメラ", StringComparison.Ordinal),
                "The names say left and right.");

            // The colours follow the next answer, and the white one stays.
            client.Marks = MarksOf(area, null, true);
            await AfPollAsync(client, stage);
            window.UpdateLayout();
            var first = VisualDescendants<System.Windows.Shapes.Rectangle>(grids[0]).ToArray();
            var second = VisualDescendants<System.Windows.Shapes.Rectangle>(grids[1]).ToArray();
            Check.True(JoinedStrokeText(first[0]) == JoinedColourText("#A0A0A0") && JoinedStrokeText(second[0]) == JoinedColourText("#00E600") &&
                       JoinedStrokeText(first[1]) == JoinedColourText("#FFFFFF") && JoinedStrokeText(second[1]) == JoinedColourText("#FFFFFF"),
                "The colours follow the next answer: grey for no mark, green for a mark, and the white one stays.");
        }
        finally
        {
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area-marks the window draws the colour and the white dotted frame");
    }

    // The sources say it as well: the colour is bound to the pane and written nowhere in the markup, the marks are read in one place, the
    // panes read nothing and judge nothing, and no timer is involved.
    private static void AfMarksSources()
    {
        var stageSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdCaptureStageViewModel.cs"));
        var paneSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdLivePaneViewModel.cs"));
        var markup = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"));

        Check.Equal(1, stageSource.Split("ReadAfAreaMarksAsync(token)").Length - 1);
        Check.Equal(0, paneSource.Split("ReadAfAreaMarksAsync(").Length - 1);
        Check.False(stageSource.Contains("DispatcherTimer", StringComparison.Ordinal) || paneSource.Contains("DispatcherTimer", StringComparison.Ordinal),
            "No timer reads the marks.");
        Check.True(stageSource.Contains("_supportsAfAreaMarks", StringComparison.Ordinal), "The stage remembers an Agent without marks.");

        Check.True(markup.Contains("Stroke=\"{Binding AfReportedStroke}\"", StringComparison.Ordinal),
            "The reported frame of a camera's own picture takes its colour from the pane.");
        Check.False(markup.Contains("Stroke=\"#00E600\"", StringComparison.Ordinal) || markup.Contains("Stroke=\"#FF3C3C\"", StringComparison.Ordinal),
            "No colour of a mark is written into the markup.");
        Check.Equal(2, markup.Split("Stroke=\"#FFFFFF\" StrokeThickness=\"2\" StrokeDashArray=\"3 3\"").Length - 1);

        // The pane only copies: it never says that a camera is in focus in its own words, and it never compares the mark with a value.
        Check.False(paneSource.Contains("合焦", StringComparison.Ordinal), "The pane says nothing of focus in its own words.");
        Check.False(paneSource.Contains("FocusMark ==", StringComparison.Ordinal) || paneSource.Contains("FocusMark is", StringComparison.Ordinal),
            "The pane does not judge the mark.");
        Check.False(stageSource.Contains("FocusMark ==", StringComparison.Ordinal) || stageSource.Contains("FocusMark is", StringComparison.Ordinal),
            "The stage does not judge the mark.");

        Console.WriteLine("  wpd-af-area-marks the sources read the marks in one place and judge nothing");
    }
}
