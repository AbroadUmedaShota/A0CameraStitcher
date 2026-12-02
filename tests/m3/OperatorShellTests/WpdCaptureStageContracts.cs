using System.IO;
using System.Security.Cryptography;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using Line = System.Windows.Shapes.Line;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

internal static class WpdCaptureStageContracts
{
    public static async Task RunWindowAsync()
    {
        PhotoTiltFigureContracts.RunGeometry();
        PhotoTiltFigureContracts.RunRender();
        await ShutdownWaitsForCaptureAsync();
        var root = Directory.CreateTempSubdirectory("a0-wpd-capture-screen-");
        var client = new FakeClient();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, _ =>
        {
            var drawing = new GeometryDrawing(Brushes.White, null, new RectangleGeometry(new Rect(0, 0, 4, 3)));
            var image = new DrawingImage(drawing);
            image.Freeze();
            return image;
        });
        var window = new MainWindow(root.FullName, stage);
        try
        {
            window.Show();
            await System.Windows.Threading.Dispatcher.Yield();
            var shell = (OperatorShellViewModel)window.DataContext;
            var canvas = (Grid)window.FindName("RootCanvas");
            var ready = State("state-live-ready");
            var frame = new WpdV3CompositeFrameResult
            {
                FrameNumber = ready.Composite.FrameNumber, PlacementSerial = ready.Placement.Serial,
                Width = 4, Height = 3, SeamColumn = 1,
                Jpeg = [0xff, 0xd8, 0xff, 0xc0, 0, 8, 8, 0, 3, 0, 4, 0, 0xff, 0xda, 0xff, 0xd9],
            };
            await stage.ApplyStateAsync(ready, frame);
            Check.False(stage.CaptureCommand.CanExecute(null), "Capture is disabled before an accepted hello and screen consent.");
            client.AcceptHello();
            await stage.ApplyStateAsync(ready, frame);
            Check.False(stage.CaptureCommand.CanExecute(null), "Stage 3 cannot bypass screen consent.");
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);

            await stage.ApplyStateAsync(State("state-initial"));
            Check.False(stage.CanShowSeamLine, "A stopped live view has no seam overlay.");
            Check.Equal(OperatorIntegrationSlots.SeamLineLiveStopped, stage.SeamLineDisabledReason);
            await ((AsyncRelayCommand)stage.LiveCommand).ExecuteAsync(null);
            Check.Equal((WpdV3Press.StartLive, -1), client.Calls.Single());

            var pendingSettings = State("state-live-settings-pending");
            await stage.ApplyStateAsync(pendingSettings);
            Reach(window, canvas, "WpdOpenCaptureSettings").Command.Execute(null);
            var approve = Reach(window, canvas, "WpdApproveCaptureSettings");
            stage.Confirm = proposed =>
            {
                Check.Equal(pendingSettings.Settings.Confirm, proposed);
                return false;
            };
            await ((AsyncRelayCommand)approve.Command).ExecuteAsync(null);
            Check.Equal(1, client.Calls.Count);
            stage.Confirm = proposed => proposed == pendingSettings.Settings.Confirm;
            await ((AsyncRelayCommand)approve.Command).ExecuteAsync(null);
            Check.Equal((WpdV3Press.ApproveCaptureSettings, pendingSettings.Settings.SettingsSerial), client.Calls.Last());
            Check.True(stage.SettingsRows.SequenceEqual(pendingSettings.Settings.Rows), "Approval waits for the new Agent state.");
            await stage.ApplyStateAsync(ready, frame);
            Check.True(stage.SettingsRows.SequenceEqual(ready.Settings.Rows), "The screen shows the settings the Agent confirmed.");
            stage.CloseSettingsCommand.Execute(null);

            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            Check.False(stage.CanShowSeamLine, "The individual cameras have no composite seam.");
            Check.Equal(OperatorIntegrationSlots.SeamLineDisabledReason, stage.SeamLineDisabledReason);
            Check.False(stage.CaptureCommand.CanExecute(null), "Capture may not use a hidden composite's placement.");
            Check.False(stage.StepCommand.CanExecute("Left"), "Hand steps may not use a hidden composite's placement.");
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            Check.False(stage.CanShowSeamLine, "Returning to the joined view waits for its picture.");
            Check.Equal(OperatorIntegrationSlots.SeamLineWaitingForPicture, stage.SeamLineDisabledReason);
            await stage.ApplyStateAsync(ready, frame);
            var seam = (Line)window.FindName("WpdCaptureStage_SeamLine");
            var seamMenu = (MenuItem)window.FindName("WpdCaptureStage_SeamMenu");
            Check.True(seamMenu.IsEnabled && seamMenu.IsChecked, "The live seam menu starts enabled and checked with a picture.");
            Check.True(seam.IsVisible && !seam.IsHitTestVisible, "The overlay is shown without intercepting input.");
            Check.Equal(1.5, seam.X1);
            Check.Equal(seam.X1, seam.X2);
            Check.Equal(3.0, seam.Y2);
            var picture = stage.LiveImage;
            seamMenu.SetCurrentValue(MenuItem.IsCheckedProperty, false);
            Check.False(stage.IsSeamLineSelected || seam.IsVisible, "Switching the menu off hides the line.");
            Check.True(ReferenceEquals(picture, stage.LiveImage), "The toggle keeps the displayed picture.");
            seamMenu.SetCurrentValue(MenuItem.IsCheckedProperty, true);
            client.States.Enqueue(ready);
            await stage.PollOnceAsync();
            Check.True(ReferenceEquals(picture, stage.LiveImage) && stage.IsSeamLineVisible, "Polling the displayed frame keeps the picture and its line.");
            Check.Equal(0, client.CompositeReads);
            client.States.Enqueue(ready with { Composite = ready.Composite with { FrameNumber = frame.FrameNumber + 1 } });
            await stage.PollOnceAsync();
            Check.Equal(1, client.CompositeReads);
            Check.True(stage.LiveImage is null && !stage.IsSeamLineVisible && !stage.CanCapture, "A refused new frame clears the picture, line and placement token.");
            Check.Equal(OperatorIntegrationSlots.SeamLineWaitingForPicture, stage.SeamLineDisabledReason);
            await stage.ApplyStateAsync(ready, frame);
            await stage.ApplyStateAsync(State("state-live-manual"));
            Check.Equal(1.5, seam.X1);
            Check.True(stage.ShowReturnToAutomatic, "The fake Agent explicitly permits returning to automatic placement.");
            Check.False(stage.CaptureCommand.CanExecute(null), "Polling a later placement must not move the shown token.");
            await stage.ApplyStateAsync(ready with { }, frame);
            Check.False(stage.ShowReturnToAutomatic, "An Agent that disallows returning to automatic placement has no button for it.");
            var capture = Reach(window, canvas, "WpdCapturePair");
            await ((AsyncRelayCommand)capture.Command).ExecuteAsync(null);
            (WpdV3Press Press, int Serial)[] capturePresses =
            [
                (WpdV3Press.StartLive, -1),
                (WpdV3Press.ApproveCaptureSettings, pendingSettings.Settings.SettingsSerial),
                (WpdV3Press.CapturePair, ready.Placement.Serial),
            ];
            Check.True(client.Calls.SequenceEqual(capturePresses), "The only presses so far are live, approval, and one capture.");
            Check.False(stage.CaptureCommand.CanExecute(null), "Capture acknowledgement does not reopen the capture gate.");

            foreach (var progress in new[] { "state-capture-stopping-live", "state-capture-capturing", "state-capture-composing" })
            {
                await stage.ApplyStateAsync(State(progress));
                Check.False(stage.CaptureCommand.CanExecute(null), "Capture progress cannot start a second capture.");
                Check.False(stage.IsResultVisible || stage.ExportCommand.CanExecute(null), "No capture result is offered during progress.");
            }

            var ended = WriteEvidence(root.FullName, State("state-capture-composite-warning"), out var jpeg);
            var displayedResult = ended.Capture.Result!;
            await stage.ApplyStateAsync(ended);
            Check.False(seam.IsVisible || seamMenu.IsEnabled, "The live overlay and its toggle are unavailable on a capture result.");
            Check.True(stage.ResultImage is not null, "The checked capture composite can be shown.");
            Check.True(stage.ResultRows.SequenceEqual(displayedResult.Rows), "All result rows are carried without rewriting.");
            Check.True(stage.ResultWarnings.SequenceEqual(displayedResult.Warnings), "All native warnings are carried without rewriting.");
            var output = Reach(window, canvas, "WpdOutput");
            Reach(window, canvas, "WpdRetake");
            Check.False(stage.ExportCommand.CanExecute(null), "Opening a result does not allow export.");
            var destination = Path.Combine(root.FullName, "operator-copy.jpg");
            stage.ChooseExportFile = () => destination;
            await ((AsyncRelayCommand)output.Command).ExecuteAsync(null);
            Check.False(File.Exists(destination), "Operator acceptance records a choice without writing a copy.");
            var export = Reach(window, canvas, "WpdExport");
            await ((AsyncRelayCommand)export.Command).ExecuteAsync(null);
            Check.True(File.ReadAllBytes(destination).SequenceEqual(jpeg), "Export keeps exactly the verified bytes.");

            var held = State("state-capture-composite-held");
            await stage.ApplyStateAsync(held);
            Check.True(stage.ResultRows.SequenceEqual(displayedResult.Rows), "Looking at one result must keep that result.");
            Check.True(stage.ResultHoldRows.SequenceEqual(held.Holds.SelectMany(hold => hold.ResultRows)),
                "The current camera hold rows are shown on a result without a release button.");
            var retake = Reach(window, canvas, "WpdRetake");
            retake.Command.Execute(null);
            Check.True(client.Calls.SequenceEqual(capturePresses), "Retake sends neither a new capture nor a hold release.");
            Check.True(File.ReadAllBytes(destination).SequenceEqual(jpeg), "Retake leaves the exported composite intact.");
            await stage.ApplyStateAsync(ended with { });
            Check.False(stage.IsResultVisible, "Polling the dismissed result stays in preparation.");

            var noCondition = State("state-capture-no-condition");
            await stage.ApplyStateAsync(noCondition with
            {
                Capture = noCondition.Capture with { Result = noCondition.Capture.Result! with { RunId = "run-111-2" } },
            });
            Reach(window, canvas, "WpdCalibration").Command.Execute(null);
            Check.Equal(WpdCaptureStageViewModel.CalibrationText, stage.Notice);
            Check.False(stage.ExportCommand.CanExecute(null), "Originals alone do not enable composite export.");
            Reach(window, canvas, "WpdRetake").Command.Execute(null);
            Check.True(client.Calls.SequenceEqual(capturePresses), "The originals-only result also returns to preparation without a press.");

            var holdState = State("state-hold-power-cycle");
            await stage.ApplyStateAsync(holdState);
            var hold = holdState.Holds.Single();
            Check.Equal("CameraInspectionRequired", stage.CaptureBlocker ?? string.Empty);
            Check.False(stage.CaptureCommand.CanExecute(null), "A camera hold blocks another capture.");
            var release = Reach(window, canvas, "WpdReleaseCameraHold");
            stage.Confirm = proposed =>
            {
                Check.Equal(hold.Confirm, proposed);
                return false;
            };
            release.Command.Execute(release.CommandParameter);
            Check.True(client.Calls.SequenceEqual(capturePresses), "Canceling release sends no press.");
            stage.Confirm = proposed => proposed == hold.Confirm;
            release.Command.Execute(release.CommandParameter);
            Check.Equal((WpdV3Press.ReleaseCameraHold, hold.HoldSerial), client.Calls.Last());
            Check.Equal("CameraInspectionRequired", stage.CaptureBlocker ?? string.Empty);

        }
        finally
        {
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            stage.Close();
            root.Delete(recursive: true);
        }
    }

    private static async Task ShutdownWaitsForCaptureAsync()
    {
        var client = new FakeClient();
        client.AcceptHello();
        using var process = new FakeProcess();
        var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
        var options = new WpdAgentLifecycleOptions { StopPollAttempts = 1, MaxStopPresses = 1 };
        var talk = new WpdAgentTalkV3(_ => client, options, (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
        run.Attach(talk.CreateClient(run, new UnusedTransport()));
        await run.Client.CapturePairAsync(1);
        Check.True(run.PressAttempted && !run.TryBeginEnding(), "A press may have reached the Agent; its process cannot be terminated.");

        var active = State("state-capture-composing");
        Check.False(active.Cameras.Any(camera => camera.State is WpdCameraState.Live or WpdCameraState.Starting or WpdCameraState.Stopping),
            "The fixture is still composing after the live cameras stopped.");
        client.States.Enqueue(active);
        Check.False(await talk.StopAndWaitAsync(run, CancellationToken.None),
            "Stopped cameras alone cannot confirm shutdown while capture is active.");
        Check.Equal((WpdV3Press.StopLive, -1), client.Calls.Last());

        client.States.Enqueue(State("state-capture-failed") with
        {
            Cameras = active.Cameras.Select(camera => camera with
                { State = WpdCameraState.Failed, FailureText = "停止を確かめられませんでした" }).ToArray(),
        });
        Check.False(await talk.StopAndWaitAsync(run, CancellationToken.None),
            "A failed camera can still have an unconfirmed close.");

        client.States.Enqueue(State("state-capture-failed"));
        Check.True(await talk.StopAndWaitAsync(run, CancellationToken.None),
            "Shutdown can finish once capture is ended and the cameras are stopped.");
    }

    private static Button Reach(MainWindow window, Grid canvas, string id)
    {
        window.UpdateLayout();
        var button = VisualButtons(window).Single(candidate => AutomationProperties.GetAutomationId(candidate) == id && candidate.IsVisible);
        button.BringIntoView();
        window.UpdateLayout();
        OverlayReach.Require(canvas, button, id);
        return button;
    }

    private static IEnumerable<Button> VisualButtons(DependencyObject element)
    {
        for (var index = 0; index < VisualTreeHelper.GetChildrenCount(element); index++)
        {
            var child = VisualTreeHelper.GetChild(element, index);
            if (child is Button button)
                yield return button;
            foreach (var descendant in VisualButtons(child))
                yield return descendant;
        }
    }

    private static string Fixture(string name) =>
        File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v3", name + ".response.json"));

    private static WpdV3StateResult State(string name) => WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(
        Fixture(name), "wd-0002", ["CAM-A", "CAM-B"]).Value!;

    private static WpdV3StateResult WriteEvidence(string root, WpdV3StateResult state, out byte[] composite)
    {
        var result = state.Capture.Result!;
        var run = Path.Combine(root, "A0CameraStitcher", "operator-wpd", "pairs", result.RunId);
        byte[] jpeg = [0xff, 0xd8, 1, 0xff, 0xd9];
        var images = result.Images.Select(image =>
        {
            var path = image.Role == WpdV3ImageRole.Composite
                ? Path.Combine(run, "review", "uncalibrated-review.jpg")
                : Path.Combine(run, "capture", image.CameraAlias!, "original.jpg");
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            byte[] bytes = image.Role == WpdV3ImageRole.Composite
                ? jpeg
                : [0xff, 0xd8, image.CameraAlias == "CAM-A" ? (byte)2 : (byte)3, 0xff, 0xd9];
            File.WriteAllBytes(path, bytes);
            return image with { Bytes = bytes.Length, Sha256 = Convert.ToHexString(SHA256.HashData(bytes)) };
        }).ToArray();
        composite = jpeg;
        return state with { Capture = state.Capture with { Result = result with { Images = images } } };
    }

    private sealed class FakeClient : IWpdCameraAgentClientV3
    {
        public List<(WpdV3Press Press, int Serial)> Calls { get; } = [];
        public Queue<WpdV3StateResult> States { get; } = new();
        public int CompositeReads { get; private set; }
        public WpdV3HelloResult? AcceptedHello { get; private set; }
        public IReadOnlyList<string> RegisteredAliases => AcceptedHello?.Cameras ?? [];
        public bool IsDistrusted => false;
        public bool IsVersionMismatch => false;

        public void AcceptHello() => AcceptedHello =
            WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(Fixture("hello"), "wd-0001").Value;

        public Task<WpdV3Reply<WpdV3PressResult>> CapturePairAsync(int seenSerial, CancellationToken cancellationToken = default) =>
            Record(WpdV3Press.CapturePair, seenSerial);
        public Task<WpdV3Reply<WpdV3PressResult>> ReleaseCameraHoldAsync(int seenHoldSerial, CancellationToken cancellationToken = default) =>
            Record(WpdV3Press.ReleaseCameraHold, seenHoldSerial);
        public Task<WpdV3Reply<WpdV3PressResult>> ApproveCaptureSettingsAsync(int seenSettingsSerial, CancellationToken cancellationToken = default) =>
            Record(WpdV3Press.ApproveCaptureSettings, seenSettingsSerial);

        private Task<WpdV3Reply<WpdV3PressResult>> Record(WpdV3Press press, int serial)
        {
            Calls.Add((press, serial));
            return Task.FromResult(WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult { Press = press, PressId = "test-press" }));
        }

        public Task<WpdV3Reply<WpdV3HelloResult>> HelloAsync(CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3StateResult>> GetStateAsync(CancellationToken cancellationToken = default) =>
            Task.FromResult(WpdV3Reply<WpdV3StateResult>.Accepted(States.Dequeue()));
        public Task<WpdV3Reply<WpdV3PressResult>> PressAsync(WpdV3Press press, CancellationToken cancellationToken = default) =>
            Record(press, -1);
        public Task<WpdV3Reply<WpdV3PressResult>> StepPositionAsync(string cameraAlias, WpdV3StepDirection direction,
            WpdV3StepSize size, int seenSerial, CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3PressResult>> ReturnToAutomaticAsync(int seenSerial, CancellationToken cancellationToken = default) =>
            throw new NotSupportedException();
        public Task<WpdV3Reply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default) =>
            throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3CompositeFrameResult>> GetCompositeFrameAsync(CancellationToken cancellationToken = default)
        {
            CompositeReads++;
            return Task.FromResult(WpdV3Reply<WpdV3CompositeFrameResult>.Refused(new WpdV3Refusal
            {
                ResultCode = "CompositeFrameUnavailable", Detail = "no composite frame is available",
            }));
        }
    }

    private sealed class FakeProcess : IWpdAgentProcess
    {
        public int Id => 1;
        public bool HasExited => false;
        public int? ExitCode => null;
        public bool TryTerminate(TimeSpan wait) => throw new NotSupportedException();
        public void Dispose() { }
    }

    private sealed class UnusedTransport : IHardwareCameraAgentTransport
    {
        public Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default) =>
            throw new NotSupportedException();
    }
}
