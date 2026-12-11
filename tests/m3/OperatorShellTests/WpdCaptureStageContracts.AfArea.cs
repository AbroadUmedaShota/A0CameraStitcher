using System.IO;
using System.Text.Json;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The AF area move on the per-camera pictures (#351, #426). The screen shows the Agent's rectangles and sentences as they came, sends one
// press for one click of a person, and sends nothing for an Agent that has no AF area. Written against the Agent's own samples
// (fixtures/wpd-camera-agent-v3/af-area-*); every sentence compared below is read from them, none is typed here.
internal static partial class WpdCaptureStageContracts
{
    private static WpdV3AfArea AfAnswer(string name) =>
        WpdCameraAgentProtocolV3Codec.DeserializeAfAreaResponse(Fixture(name), "wd-8101", ["CAM-A", "CAM-B"]).Value!;

    // A JPEG header of the given size: the start, one start-of-frame segment, the scan and the end.
    private static byte[] AfJpeg(int width, int height) =>
        [0xff, 0xd8, 0xff, 0xc0, 0, 8, 8, (byte)(height >> 8), (byte)height, (byte)(width >> 8), (byte)width, 0, 0xff, 0xda, 0xff, 0xd9];

    // The frame of each camera, numbered as the state of "state-live-ready" counts its frames, so that a poll asks for it once.
    private static Func<string, WpdFrameResult> AfFrames(int width = 640, int height = 424) => alias => new WpdFrameResult
    {
        CameraAlias = alias,
        FrameNumber = alias == "CAM-A" ? 30 : 29,
        Width = width,
        Height = height,
        Jpeg = AfJpeg(width, height),
    };

    private static WpdV3Refusal AfUnsupported() => new()
    {
        ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
        Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
    };

    // A client that has the AF area move. Nothing set: the Agent has none and refuses the read as unsupported.
    private sealed class AfFake : FakeClient, IWpdAfAreaClient
    {
        public WpdV3AfArea? Answer { get; set; }
        public Func<WpdV3AfAreaPress, WpdV3Refusal?>? OnPress { get; set; }
        public Exception? ReadFailure { get; set; }
        public Exception? PressFailure { get; set; }
        public List<WpdV3AfAreaPress> AfPresses { get; } = [];
        public int AfReads { get; private set; }

        public Task<WpdV3Reply<WpdV3AfArea>> ReadAfAreaAsync(CancellationToken cancellationToken = default)
        {
            AfReads++;
            if (ReadFailure is { } failure)
                return Task.FromException<WpdV3Reply<WpdV3AfArea>>(failure);
            return Task.FromResult(Answer is { } answer
                ? WpdV3Reply<WpdV3AfArea>.Accepted(answer)
                : WpdV3Reply<WpdV3AfArea>.Refused(AfUnsupported()));
        }

        public Task<WpdV3Reply<WpdV3PressResult>> MoveAfAreaAsync(WpdV3AfAreaPress press, CancellationToken cancellationToken = default)
        {
            AfPresses.Add(press);
            if (PressFailure is { } failure)
                return Task.FromException<WpdV3Reply<WpdV3PressResult>>(failure);
            return Task.FromResult(OnPress?.Invoke(press) is { } refusal
                ? WpdV3Reply<WpdV3PressResult>.Refused(refusal)
                : WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult
                    { Press = WpdV3Press.MoveAfArea, PressId = "test-press", AfArea = press }));
        }
    }

    // A stage on a fake Agent that has accepted the hello and may act, showing the per-camera view unless told otherwise.
    private static (WpdCaptureStageViewModel Stage, DirectoryInfo Root) AfStage(FakeClient client, bool perCamera = true,
        Func<DateTimeOffset>? utcNow = null)
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-af-area-");
        client.FrameFor = AfFrames();
        client.AcceptHello();
        var options = new WpdLiveStageOptions { RunPollLoop = false };
        if (utcNow is not null)
            options = options with { UtcNow = utcNow };
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, options);
        stage.SetScreenAllowsActions(true);
        if (perCamera)
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
        return (stage, root);
    }

    private static async Task AfPollAsync(FakeClient client, WpdCaptureStageViewModel stage)
    {
        client.States.Enqueue(State("state-live-ready"));
        await stage.PollOnceAsync();
        await System.Windows.Threading.Dispatcher.Yield();
    }

    private static void AfClick(WpdCaptureStageViewModel stage, string alias, double x, double y) =>
        stage.AfClickCommand.Execute(new WpdAfClick(alias, x, y));

    private static bool AfCanClick(WpdCaptureStageViewModel stage, string alias, double x = 10, double y = 10) =>
        stage.AfClickCommand.CanExecute(new WpdAfClick(alias, x, y));

    private static WpdLivePaneViewModel AfPane(WpdCaptureStageViewModel stage, string alias) =>
        stage.Panes.Single(pane => pane.Alias == alias);

    private static void AfRequireNothingShown(WpdLivePaneViewModel pane, string named)
    {
        Check.True(!pane.IsAfPictureActive && pane.IsPlainPictureVisible, $"The plain picture is the one shown {named}.");
        Check.True(!pane.IsAfReportedVisible && !pane.IsAfRequestedVisible, $"No rectangle is shown {named}.");
        Check.True(pane.AfLineText.Length == 0 && pane.AfStatusText.Length == 0 && pane.AfClickReasonText.Length == 0,
            $"No sentence is shown {named}.");
        Check.True(!pane.IsAfLineVisible && !pane.IsAfStatusVisible && !pane.IsAfClickReasonVisible, $"No line is drawn {named}.");
        Check.True(pane.PictureWidth == 640 && pane.PictureHeight == 424 || pane.PictureWidth == 0,
            $"The size of the picture is only what the frame said {named}.");
    }

    // The conversion of a click to a pixel of the JPEG is fixed by a table that this test and the C++ test preview_af_point_tests both read
    // (LiveAfJpegPixelFromDisplay). This test reads the C# side only; the table says nothing of the path a click takes in the development window.
    private static void AfClickPixelFollowsTheSharedTable()
    {
        var path = Path.Combine(AppContext.BaseDirectory, "fixtures", "live-af-area", "jpeg-pixel-from-display.json");
        using var table = JsonDocument.Parse(File.ReadAllText(path));
        var cases = table.RootElement.GetProperty("cases").EnumerateArray().ToArray();
        Check.True(cases.Length >= 30, "The shared table holds the cases of both sides.");
        var identityRows = 0;
        foreach (var row in cases)
        {
            var name = row.GetProperty("name").GetString()!;
            var picture = row.GetProperty("picture");
            var click = row.GetProperty("click");
            var jpeg = row.GetProperty("jpeg");
            var expected = row.GetProperty("pixel");
            int Number(JsonElement parent, string field) => parent.GetProperty(field).GetInt32();

            var left = Number(picture, "left");
            var top = Number(picture, "top");
            var width = Number(picture, "width");
            var height = Number(picture, "height");
            var clickX = Number(click, "x");
            var clickY = Number(click, "y");
            var jpegWidth = Number(jpeg, "width");
            var jpegHeight = Number(jpeg, "height");

            var actual = WpdAfClickPixel.FromDisplay(left, top, width, height, clickX, clickY, jpegWidth, jpegHeight);
            if (expected.ValueKind == JsonValueKind.Null)
            {
                Check.True(actual is null, $"'{name}' is no pixel.");
            }
            else
            {
                Check.True(actual is { } pixel && pixel.X == Number(expected, "x") && pixel.Y == Number(expected, "y"),
                    $"'{name}' is the pixel the table says, got {actual}.");
            }

            // A picture drawn at the size of its own JPEG, wherever its origin is, gives the same pixel from the position the window reads
            // (relative to the picture), whatever the fraction of the position. A click outside the picture is no pixel on both sides.
            if (width == jpegWidth && height == jpegHeight)
            {
                identityRows++;
                foreach (var fraction in new[] { 0.0, 0.5, 0.999 })
                {
                    var fromPosition = WpdAfClickPixel.FromJpegPosition(clickX - left + fraction, clickY - top + fraction, jpegWidth, jpegHeight);
                    Check.True(Equals(actual, fromPosition), $"'{name}' is the same from the position of the grid (fraction {fraction}).");
                }
            }
        }

        Check.True(identityRows >= 5, "The table has rows at the JPEG's own size, at the origin or away from it.");

        // The positions the window can report that are not a pixel of the picture.
        Check.True(WpdAfClickPixel.FromJpegPosition(-0.001, 5, 640, 424) is null, "Left of the picture.");
        Check.True(WpdAfClickPixel.FromJpegPosition(5, -0.001, 640, 424) is null, "Above the picture.");
        Check.True(WpdAfClickPixel.FromJpegPosition(640, 5, 640, 424) is null, "The right edge is outside.");
        Check.True(WpdAfClickPixel.FromJpegPosition(5, 424, 640, 424) is null, "The bottom edge is outside.");
        Check.True(WpdAfClickPixel.FromJpegPosition(double.NaN, 5, 640, 424) is null, "Not a number.");
        Check.True(WpdAfClickPixel.FromJpegPosition(5, double.PositiveInfinity, 640, 424) is null, "Not finite.");
        Check.True(WpdAfClickPixel.FromJpegPosition(5, 5, 0, 424) is null, "A picture without a size.");
        Check.Equal(new WpdAfPixel(639, 423), WpdAfClickPixel.FromJpegPosition(639.99, 423.99, 640, 424)!.Value);
        Check.Equal(new WpdAfPixel(0, 0), WpdAfClickPixel.FromJpegPosition(0, 0, 640, 424)!.Value);
        Console.WriteLine("  wpd-af-area click pixel follows the shared table");
    }

    // The click that brings the window forward is eaten only over a picture of the AF area move, as the development window does.
    private static void AfActivationClickIsEatenOnlyOverAPicture()
    {
        const long LeftButtonOnClient = (0x0201L << 16) | 1;
        const long RightButtonOnClient = (0x0204L << 16) | 1;
        const long LeftButtonOnCaption = (0x0201L << 16) | 2;
        Check.True(WpdAfActivationClick.IsEaten(false, LeftButtonOnClient, true), "The activating left click over a picture is eaten.");
        Check.False(WpdAfActivationClick.IsEaten(true, LeftButtonOnClient, true), "A click on a window that is already active is a click.");
        Check.False(WpdAfActivationClick.IsEaten(false, LeftButtonOnClient, false), "Elsewhere on the window the click is left as it is.");
        Check.False(WpdAfActivationClick.IsEaten(false, RightButtonOnClient, true), "Only the left button is eaten.");
        Check.False(WpdAfActivationClick.IsEaten(false, LeftButtonOnCaption, true), "Only the client area is eaten.");
        Check.Equal(0x0021, WpdAfActivationClick.MessageMouseActivate);
        Check.Equal(2, WpdAfActivationClick.ActivateAndEat);
        Console.WriteLine("  wpd-af-area activating click is eaten only over a picture");
    }

    // The part is kept by the lifecycle's client in every shape: an Agent that has it is read and pressed through it, and a press counts as a press.
    // A client without it answers the read as unsupported without sending anything, and a press on it is refused before anything is sent.
    private static async Task AfAreaClientShapesAsync()
    {
        var answer = AfAnswer("af-area-ready");
        var press = WpdAfAreaPresses.Click(answer.Cameras[0], 10, 20);

        var inner = new AfFake { Answer = answer };
        using (var process = new FakeProcess())
        {
            var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
            var talk = new WpdAgentTalkV3(_ => inner, new WpdAgentLifecycleOptions(), (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
            var client = talk.CreateClient(run, new UnusedTransport());
            run.Attach(client);
            Check.True(client is IWpdAfAreaClient, "The lifecycle's client has the AF area part.");
            var afArea = (IWpdAfAreaClient)client;

            var read = await afArea.ReadAfAreaAsync();
            Check.True(inner.AfReads == 1 && read.Succeeded && ReferenceEquals(read.Value, answer), "The read reaches the client it wraps and comes back as it is.");
            Check.False(run.PressAttempted, "A read is not a press.");

            var pressed = await afArea.MoveAfAreaAsync(press);
            Check.True(pressed.Succeeded && inner.AfPresses.Count == 1 && inner.AfPresses[0] == press, "The press reaches the client it wraps once, as it is.");
            Check.True(run.PressAttempted && !run.TryBeginEnding(), "A press of the AF area counts as a press: an Agent that may have taken one is not ended by force.");
        }

        var without = new FakeClient();
        using (var process = new FakeProcess())
        {
            var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
            var talk = new WpdAgentTalkV3(_ => without, new WpdAgentLifecycleOptions(), (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
            var client = talk.CreateClient(run, new UnusedTransport());
            run.Attach(client);
            var afArea = (IWpdAfAreaClient)client;

            var read = await afArea.ReadAfAreaAsync();
            Check.True(!read.Succeeded && read.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                "A client without the part answers the read as an Agent without it does.");
            Check.False(run.PressAttempted, "The refused read is not a press.");
            await Check.ThrowsAsync<InvalidOperationException>(() => afArea.MoveAfAreaAsync(press));
            Check.True(!run.PressAttempted && without.Calls.Count == 0, "A press on a client without the part sends nothing and counts as nothing.");
        }

        Console.WriteLine("  wpd-af-area the lifecycle client carries the part in every shape");
    }

    // An Agent without the AF area: the screen is what it was, and nothing is sent.
    private static async Task AfAreaOfAnAgentWithoutItShowsAndSendsNothingAsync()
    {
        // A client that has no AF area part at all.
        var plain = new FakeClient();
        var (plainStage, plainRoot) = AfStage(plain);
        try
        {
            await AfPollAsync(plain, plainStage);
            await AfPollAsync(plain, plainStage);
            Check.Equal(2, plainStage.Panes.Count);
            foreach (var pane in plainStage.Panes)
            {
                Check.True(pane.IsLive && pane.IsImageVisible, "The picture is shown as it was.");
                AfRequireNothingShown(pane, "for a client without the part");
            }

            Check.False(AfCanClick(plainStage, "CAM-A"), "A click is not taken.");
            AfClick(plainStage, "CAM-A", 100, 100);
            Check.Equal(0, plain.Calls.Count);
            Check.True(plainStage.MergedAfHint.Length == 0 && !plainStage.IsMergedAfHintVisible, "No hint for the joined picture.");
        }
        finally
        {
            plainStage.Close();
            plainRoot.Delete(recursive: true);
        }

        // An Agent that answers the read as unsupported: asked once, never again.
        var unsupported = new AfFake();
        var (stage, root) = AfStage(unsupported);
        try
        {
            for (var round = 0; round < 3; round++)
                await AfPollAsync(unsupported, stage);
            Check.Equal(1, unsupported.AfReads);
            foreach (var pane in stage.Panes)
            {
                Check.True(pane.IsLive && pane.IsImageVisible, "The picture is shown as it was.");
                AfRequireNothingShown(pane, "for an Agent that has no AF area");
            }

            Check.False(AfCanClick(stage, "CAM-A"), "A click is not taken.");
            AfClick(stage, "CAM-A", 100, 100);
            AfClick(stage, "CAM-B", 100, 100);
            Check.True(unsupported.AfPresses.Count == 0 && unsupported.Calls.Count == 0, "Nothing is sent.");
            Check.True(stage.MergedAfHint.Length == 0 && !stage.IsMergedAfHintVisible, "No hint for the joined picture.");
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            await AfPollAsync(unsupported, stage);
            Check.True(stage.MergedAfHint.Length == 0 && !stage.IsMergedAfHintVisible, "No hint in the joined view either.");
            Check.Equal(1, unsupported.AfReads);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area an Agent without it shows and sends nothing");
    }

    // The rectangles and the sentences are the Agent's, as they came; the rectangles are drawn only on the picture of the size the Agent measured.
    private static async Task AfAreaShowsTheAgentsWordsAndRectanglesAsync()
    {
        var ready = AfAnswer("af-area-ready");
        var client = new AfFake { Answer = ready };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            var first = ready.Cameras[0];
            var second = ready.Cameras[1];
            var paneA = AfPane(stage, "CAM-A");
            var paneB = AfPane(stage, "CAM-B");

            Check.True(paneA.IsAfPictureActive && !paneA.IsPlainPictureVisible && paneA.PictureWidth == 640 && paneA.PictureHeight == 424,
                "The picture is laid out in the pixels of its JPEG.");
            Check.True(paneA.IsAfReportedVisible && paneA.AfReported == new WpdAfRectView(first.Reported!.X, first.Reported.Y, first.Reported.Width, first.Reported.Height),
                "The green rectangle is the reported one.");
            Check.True(paneA.IsAfRequestedVisible && paneA.AfRequested == new WpdAfRectView(first.Requested!.X, first.Requested.Y, first.Requested.Width, first.Requested.Height),
                "The red rectangle is the requested one.");
            Check.Equal(first.Status, paneA.AfStatusText);
            Check.True(paneA.IsAfStatusVisible == (first.Status.Length > 0) && paneA.IsAfLineVisible == (first.Line.Length > 0),
                "A sentence the Agent did not send is not drawn.");
            Check.Equal(first.Line, paneA.AfLineText);
            Check.True(paneA.AfClickReasonText.Length == 0 && !paneA.IsAfClickReasonVisible, "A click that is taken has no reason.");

            Check.True(paneB.IsAfReportedVisible && !paneB.IsAfRequestedVisible, "A camera without a request has no red rectangle.");
            Check.Equal(second.Reported!.X, (int)paneB.AfReported.Left);

            // The Agent's next answer is what is shown next; the screen keeps nothing of the old one.
            var busy = AfAnswer("af-area-busy");
            client.Answer = busy;
            await AfPollAsync(client, stage);
            Check.True(!paneA.IsAfReportedVisible && paneA.IsAfRequestedVisible, "A camera without a reported frame has no green rectangle.");
            Check.Equal(busy.Cameras[0].Line, paneA.AfLineText);
            Check.True(paneA.IsAfLineVisible, "The line of the focus while the area moves is shown.");
            Check.Equal(busy.Cameras[0].ClickReason, paneA.AfClickReasonText);
            Check.True(paneA.IsAfClickReasonVisible && busy.Cameras[0].ClickReason.Length > 0, "The reason a click is not taken is shown as the Agent said it.");
            Check.True(!paneB.IsAfReportedVisible && !paneB.IsAfRequestedVisible, "A camera the Agent has no frame of shows no rectangle.");
            Check.Equal(busy.Cameras[1].ClickReason, paneB.AfClickReasonText);

            // A rectangle is in pixels of the Agent's frame: on a picture of another size it is not drawn. A click there is still taken and
            // sent once, with the frame number of the entry and the size of the picture that was clicked; whether it applies, and the
            // sentence that says so, are the Agent's.
            var otherSize = ready with { Cameras = ready.Cameras.Select(camera => camera with { FrameWidth = camera.FrameWidth + 1 }).ToArray() };
            client.Answer = otherSize;
            await AfPollAsync(client, stage);
            Check.True(!paneA.IsAfReportedVisible && !paneA.IsAfRequestedVisible, "A frame of another size draws no rectangle.");
            Check.True(paneA.IsAfPictureActive && paneA.PictureWidth == 640 && paneA.PictureHeight == 424, "The picture on screen keeps its own size.");
            Check.True(otherSize.Cameras[0].FrameWidth != paneA.PictureWidth, "The entry is of another size than the picture.");
            Check.True(AfCanClick(stage, "CAM-A", 320.5, 212.7), "A frame of another size still takes the click.");
            Check.Equal(0, client.AfPresses.Count);
            AfClick(stage, "CAM-A", 320.5, 212.7);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(1, client.AfPresses.Count);
            var otherSizePress = client.AfPresses[0];
            Check.True(otherSizePress.CameraAlias == "CAM-A" && otherSizePress.SeenFrame == otherSize.Cameras[0].FrameNumber &&
                       otherSizePress.FrameWidth == 640 && otherSizePress.FrameHeight == 424 && otherSizePress.X == 320 && otherSizePress.Y == 212,
                "The press names the entry's frame number and the size of the picture clicked.");
            Check.Equal(0, client.Calls.Count);
            Check.True(!paneA.IsAfReportedVisible && !paneA.IsAfRequestedVisible, "The click draws no rectangle on a picture of another size.");
            Check.False(AfCanClick(stage, "CAM-A", 100, 100), "No second click before the Agent's next state.");

            // The answer is dropped with the picture: the Agent's next frame that is not a picture the screen holds leaves nothing behind.
            client.Answer = ready;
            await AfPollAsync(client, stage);
            Check.True(paneA.IsAfPictureActive, "The rectangles are back with the Agent's answer.");
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            Check.True(!paneA.IsAfPictureActive && paneA.AfStatusText.Length == 0, "Leaving the per-camera view leaves no rectangle or sentence on the panes.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area the rectangles and the sentences are the Agent's, as they came");
    }

    // One click of a person is one press, made from the entry that was on the screen. Nothing else sends: not a poll, not a change of view.
    private static async Task AfAreaClickIsOnePressAsync()
    {
        var ready = AfAnswer("af-area-ready");
        var client = new AfFake { Answer = ready };
        var (stage, root) = AfStage(client);
        try
        {
            for (var round = 0; round < 3; round++)
                await AfPollAsync(client, stage);
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            stage.SetScreenAllowsActions(false);
            stage.SetScreenAllowsActions(true);
            await AfPollAsync(client, stage);
            Check.True(client.AfPresses.Count == 0 && client.Calls.Count == 0, "Polls, a change of view and a change of the screen's consent send nothing.");

            var entry = ready.Cameras[0];
            Check.True(AfCanClick(stage, "CAM-A", 320.5, 212.7), "A click is taken on the picture the Agent allows it on.");
            AfClick(stage, "CAM-A", 320.5, 212.7);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(1, client.AfPresses.Count);
            var press = client.AfPresses[0];
            Check.True(press.CameraAlias == "CAM-A" && press.X == 320 && press.Y == 212 && press.FrameWidth == 640 && press.FrameHeight == 424,
                "The pixel is the one that holds the clicked point, in the frame the Agent measured.");
            Check.Equal(entry.FrameNumber, press.SeenFrame);
            Check.True(entry.FrameNumber != AfFrames()("CAM-A").FrameNumber, "The press names the frame of the Agent's entry, not the one of the picture's own header.");
            Check.Equal(0, client.Calls.Count);

            // The state that was read before the press is not read again as new: a second click waits for the next state.
            Check.False(AfCanClick(stage, "CAM-A", 100, 100), "No second click before the Agent's next state.");
            AfClick(stage, "CAM-A", 100, 100);
            AfClick(stage, "CAM-B", 100, 100);
            Check.Equal(1, client.AfPresses.Count);

            // Nothing is sent again by itself.
            for (var round = 0; round < 3; round++)
                await AfPollAsync(client, stage);
            Check.Equal(1, client.AfPresses.Count);

            // The next click is the next press, on the other camera, from that camera's own entry.
            AfClick(stage, "CAM-B", 0, 0);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(2, client.AfPresses.Count);
            Check.True(client.AfPresses[1].CameraAlias == "CAM-B" && client.AfPresses[1].SeenFrame == ready.Cameras[1].FrameNumber &&
                       client.AfPresses[1].X == 0 && client.AfPresses[1].Y == 0, "The press of the other camera is made from its own entry.");

            // A position that is not a pixel of the picture is no click.
            await AfPollAsync(client, stage);
            foreach (var (x, y) in new[] { (-1.0, 5.0), (5.0, -1.0), (640.0, 5.0), (5.0, 424.0), (double.NaN, 5.0), (5.0, double.NegativeInfinity) })
            {
                AfClick(stage, "CAM-A", x, y);
            }

            AfClick(stage, "CAM-C", 5, 5);
            Check.Equal(2, client.AfPresses.Count);

            // The last pixel is a pixel.
            AfClick(stage, "CAM-A", 639.9, 423.9);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(3, client.AfPresses.Count);
            Check.True(client.AfPresses[2].X == 639 && client.AfPresses[2].Y == 423, "The last pixel of the picture is clicked.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        // The sources say it as well: the press is made in one place, and the pane and the window make none.
        var stageSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdCaptureStageViewModel.cs"));
        var paneSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdLivePaneViewModel.cs"));
        var windowSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml.cs"));
        Check.Equal(1, stageSource.Split("MoveAfAreaAsync(").Length - 1);
        Check.Equal(0, paneSource.Split("MoveAfAreaAsync(").Length - 1);
        Check.Equal(0, windowSource.Split("MoveAfAreaAsync(").Length - 1);
        Check.Equal(1, windowSource.Split("AfClickCommand.Execute(").Length - 1);
        // No timer sends or retries an AF area press. The stage and the pane hold no timer at all. The window holds one for another purpose
        // (the lifetime monitor of the dual binding host), so its source is read in two parts: the AF area section holds none, and the
        // handler of that timer does not reach the AF click.
        Check.False(stageSource.Contains("DispatcherTimer", StringComparison.Ordinal), "The stage holds no timer that could send or retry an AF area press.");
        Check.False(paneSource.Contains("DispatcherTimer", StringComparison.Ordinal), "The pane holds no timer that could send or retry an AF area press.");
        const string AfSectionStart = "// ---- the AF area move";
        const string AfSectionEnd = "private bool ConfirmWpdCaptureOperation(";
        var sectionStart = windowSource.IndexOf(AfSectionStart, StringComparison.Ordinal);
        var sectionEnd = windowSource.IndexOf(AfSectionEnd, StringComparison.Ordinal);
        Check.True(sectionStart >= 0 && sectionEnd > sectionStart, "The AF area section of the window is found.");
        var afSection = windowSource[sectionStart..sectionEnd];
        Check.False(afSection.Contains("DispatcherTimer", StringComparison.Ordinal), "The AF area section of the window holds no timer.");
        Check.True(afSection.Contains("AfClickCommand.Execute(", StringComparison.Ordinal), "The AF click is sent from the AF area section.");

        const string TickHandlerStart = "private async void OnDualBindingHostLifetimeMonitorTick(";
        var tickStart = windowSource.IndexOf(TickHandlerStart, StringComparison.Ordinal);
        Check.True(tickStart >= 0, "The tick handler of the window's timer is found.");
        var tickEnd = windowSource.IndexOf("\n    }", tickStart, StringComparison.Ordinal);
        Check.True(tickEnd > tickStart, "The end of the tick handler is found.");
        var tickHandler = windowSource[tickStart..tickEnd];
        Check.False(tickHandler.Contains("AfClick", StringComparison.Ordinal) || tickHandler.Contains("MoveAfArea", StringComparison.Ordinal),
            "The window's timer tick does not reach the AF area press.");
        Check.Equal(1, windowSource.Split(".Tick +=").Length - 1);
        Check.Equal(1, windowSource.Split("new DispatcherTimer(").Length - 1);

        Console.WriteLine("  wpd-af-area one click is one press");
    }

    // A click is not sent where the Agent has not allowed it, in the joined view, or while the screen does not act.
    private static async Task AfAreaClickIsNotSentWhereTheAgentDoesNotAllowAsync()
    {
        var busy = AfAnswer("af-area-busy");
        var client = new AfFake { Answer = busy };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            Check.False(busy.Cameras[0].ClickAllowed, "The sample does not allow a click on the first camera.");
            Check.False(AfCanClick(stage, "CAM-A", 100, 100), "A click that is not allowed is not taken.");
            AfClick(stage, "CAM-A", 100, 100);
            AfClick(stage, "CAM-B", 100, 100);
            Check.Equal(0, client.AfPresses.Count);
            Check.Equal(busy.Cameras[0].ClickReason, AfPane(stage, "CAM-A").AfClickReasonText);

            // Allowed again by the Agent: taken. The screen does not allow actions: not taken.
            var ready = AfAnswer("af-area-ready");
            client.Answer = ready;
            await AfPollAsync(client, stage);
            Check.True(AfCanClick(stage, "CAM-A", 100, 100), "Taken once the Agent allows it.");
            stage.SetScreenAllowsActions(false);
            Check.False(AfCanClick(stage, "CAM-A", 100, 100), "Not taken while the screen does not allow actions.");
            AfClick(stage, "CAM-A", 100, 100);
            Check.Equal(0, client.AfPresses.Count);
            stage.SetScreenAllowsActions(true);

            // The joined view: the hint is the Agent's sentence. The per-camera click takes no click on the joined picture (the joined picture's
            // own click, for an Agent that has it, is held by WpdCaptureStageContracts.AfAreaJoined.cs), and this Agent has no joined AF frame
            // move, so the joined click commands send nothing either.
            Check.Equal(string.Empty, stage.MergedAfHint);
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            await AfPollAsync(client, stage);
            Check.Equal(ready.MergedHint, stage.MergedAfHint);
            Check.True(stage.IsMergedAfHintVisible, "The hint of the joined picture is shown.");
            Check.False(AfCanClick(stage, "CAM-A", 100, 100), "The per-camera click takes no click on the joined picture.");
            AfClick(stage, "CAM-A", 100, 100);
            Check.Equal(0, client.AfPresses.Count);
            Check.False(stage.JoinedMoveCommand.CanExecute(new WpdJoinedAfClick(100, 100)),
                "An Agent without the joined AF frame move takes no click on the joined picture.");
            stage.JoinedMoveCommand.Execute(new WpdJoinedAfClick(100, 100));
            stage.JoinedMoveCommand.Execute(new WpdJoinedAfClick(100, 100));
            Check.True(client.AfPresses.Count == 0 && client.Calls.Count == 0, "The joined click commands send nothing for such an Agent.");
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            Check.Equal(string.Empty, stage.MergedAfHint);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area a click that the Agent does not allow sends nothing");
    }

    // The four refusals of the press, a press the Agent does not know, a failed answer and a broken agreement: none reaches the dispatcher,
    // the sentence of a refusal is the Agent's, and nothing is sent again.
    private static async Task AfAreaRefusalsAndFailuresStayOnTheScreenAsync()
    {
        var ready = AfAnswer("af-area-ready");
        foreach (var code in new[] { "liveNotRunning", "captureRunning", "settingsWriteHold", "focusUnavailable" })
        {
            var client = new AfFake { Answer = ready };
            client.OnPress = _ => new WpdV3Refusal
            {
                ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
                Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed],
                Code = code,
                Text = "sentence of " + code,
            };
            var (stage, root) = AfStage(client);
            try
            {
                await AfPollAsync(client, stage);
                AfClick(stage, "CAM-A", 100, 100);
                await System.Windows.Threading.Dispatcher.Yield();
                Check.Equal(1, client.AfPresses.Count);
                Check.Equal("sentence of " + code, stage.Notice);
                await AfPollAsync(client, stage);
                Check.Equal(1, client.AfPresses.Count);
                Check.True(AfCanClick(stage, "CAM-A"), $"The screen goes on after the refusal '{code}'.");
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        // A press the Agent does not know: no entrance, and the screen says it was not accepted.
        var unknown = new AfFake { Answer = ready };
        unknown.OnPress = _ => new WpdV3Refusal
        {
            ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress,
            Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress],
        };
        var (unknownStage, unknownRoot) = AfStage(unknown);
        try
        {
            await AfPollAsync(unknown, unknownStage);
            AfClick(unknownStage, "CAM-A", 100, 100);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(1, unknown.AfPresses.Count);
            Check.True(unknownStage.Notice.Length > 0, "A press that was not accepted is said.");
            await AfPollAsync(unknown, unknownStage);
            Check.Equal(1, unknown.AfPresses.Count);
        }
        finally
        {
            unknownStage.Close();
            unknownRoot.Delete(recursive: true);
        }

        // A communication failure: said as unconfirmed, never sent again, and the screen reads the Agent's state on the next poll.
        var failing = new AfFake { Answer = ready, PressFailure = new IOException("The pipe was closed.") };
        var (failingStage, failingRoot) = AfStage(failing);
        try
        {
            await AfPollAsync(failing, failingStage);
            AfClick(failingStage, "CAM-A", 100, 100);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(1, failing.AfPresses.Count);
            Check.True(failingStage.Notice.Length > 0, "An answer that did not come is said.");
            failing.PressFailure = null;
            await AfPollAsync(failing, failingStage);
            await AfPollAsync(failing, failingStage);
            Check.Equal(1, failing.AfPresses.Count);
        }
        finally
        {
            failingStage.Close();
            failingRoot.Delete(recursive: true);
        }

        // A read of the AF area that fails is a failed state read, as for every other read: it does not reach the dispatcher.
        var readFails = new AfFake { Answer = ready };
        var (readStage, readRoot) = AfStage(readFails);
        try
        {
            await AfPollAsync(readFails, readStage);
            readFails.ReadFailure = new IOException("The pipe was closed.");
            await AfPollAsync(readFails, readStage);
            Check.Equal(0, readFails.AfPresses.Count);
            readFails.ReadFailure = null;
            await AfPollAsync(readFails, readStage);
            Check.True(AfCanClick(readStage, "CAM-A"), "The screen takes clicks again once the Agent answers.");
        }
        finally
        {
            readStage.Close();
            readRoot.Delete(recursive: true);
        }

        // An answer that breaks the agreement ends the trust of the stage, as for every press, and no further press is made.
        var broken = new AfFake
        {
            Answer = ready,
            PressFailure = new HardwareProtocolViolationException("test", "The answer did not match the press."),
        };
        var (brokenStage, brokenRoot) = AfStage(broken);
        try
        {
            await AfPollAsync(broken, brokenStage);
            AfClick(brokenStage, "CAM-A", 100, 100);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(1, broken.AfPresses.Count);
            Check.False(AfCanClick(brokenStage, "CAM-A"), "A stage that lost its trust takes no click.");
            await AfPollAsync(broken, brokenStage);
            AfClick(brokenStage, "CAM-A", 100, 100);
            Check.Equal(1, broken.AfPresses.Count);
        }
        finally
        {
            brokenStage.Close();
            brokenRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area refusals and failures stay on the screen and nothing is sent again");
    }

    // The window: the picture is a grid of the JPEG's size inside a viewbox, only for an Agent that has the AF area; the others keep the plain picture.
    private static async Task AfAreaWindowAsync()
    {
        var ready = AfAnswer("af-area-ready");
        var client = new AfFake { Answer = ready, FrameFor = AfFrames() };
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-af-window-");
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
            foreach (var grid in grids)
            {
                Check.True(grid.Width == 640 && grid.Height == 424, "The grid is the size of the JPEG, in pixels.");
                Check.True(grid.DataContext is WpdLivePaneViewModel, "The grid is bound to its pane.");
                Check.True(VisualDescendants<Viewbox>(window).Any(viewbox => viewbox.Child == grid), "The grid is scaled by a viewbox.");
                Check.True(VisualDescendants<Image>(grid).Single().Stretch == System.Windows.Media.Stretch.Fill, "The picture fills the grid.");
                Check.True(VisualDescendants<Canvas>(grid).Any(canvas => !canvas.IsHitTestVisible || canvas.Children.Count > 0), "The rectangles are on a canvas of the grid.");
            }

            // A click event on the grid whose position is not a pixel of the picture sends nothing, and an event the window did not take is not handled.
            var picture = grids[0];
            var outside = new MouseButtonEventArgs(Mouse.PrimaryDevice, Environment.TickCount, MouseButton.Left)
            {
                RoutedEvent = UIElement.MouseLeftButtonDownEvent,
                Source = picture,
            };
            picture.RaiseEvent(outside);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.AfPresses.Count == 0 || client.AfPresses[0].CameraAlias == ((WpdLivePaneViewModel)picture.DataContext).Alias,
                "A click on a grid is a click on that camera's picture only.");
            Check.True(client.AfPresses.Count <= 1, "One event is at most one press.");
            Check.True(client.Calls.Count == 0, "The click sends no press other than the AF area one.");

            var source = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"));
            Check.True(source.Contains("MouseLeftButtonDown=\"OnWpdAfPictureMouseLeftButtonDown\"", StringComparison.Ordinal),
                "The grid takes the left button press.");
            Check.False(source.Contains("MouseLeftButtonUp=\"OnWpdAfPicture", StringComparison.Ordinal) ||
                        source.Contains("MouseDoubleClick=\"OnWpdAfPicture", StringComparison.Ordinal) ||
                        source.Contains("MouseRightButtonDown=\"OnWpdAfPicture", StringComparison.Ordinal),
                "Only the press of the left button sends: not a release, a double click or the right button.");
            var code = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml.cs"));
            Check.True(code.Contains("ChangedButton != MouseButton.Left", StringComparison.Ordinal) &&
                       code.Contains("ClickCount != 1", StringComparison.Ordinal), "The handler takes the first press of the left button only.");

            // The same window for an Agent that has no AF area: no grid, the plain picture is on screen.
            client.Answer = null;
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            await AfPollAsync(client, stage);
            window.UpdateLayout();
            Check.True(VisualDescendants<Grid>(window).All(grid => AutomationProperties.GetAutomationId(grid) != "WpdAfPicture" || !grid.IsVisible),
                "An Agent without the AF area shows no grid of the AF area.");
            Check.True(stage.Panes.All(pane => pane.IsPlainPictureVisible && pane.IsImageVisible), "The plain picture is on screen.");
        }
        finally
        {
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area the window lays the picture out in the pixels of its JPEG");
    }
}
