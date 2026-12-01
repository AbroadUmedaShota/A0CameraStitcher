using System.IO;
using System.Security.Cryptography;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

internal static class WpdCaptureStageContracts
{
    public static async Task RunWindowAsync()
    {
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
                Width = 4, Height = 3, Jpeg = [],
            };
            await stage.ApplyStateAsync(ready, frame);
            Check.False(stage.CaptureCommand.CanExecute(null), "Capture is disabled before an accepted hello and screen consent.");
            client.AcceptHello();
            await stage.ApplyStateAsync(ready, frame);
            Check.False(stage.CaptureCommand.CanExecute(null), "Stage 3 cannot bypass screen consent.");
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            await stage.ApplyStateAsync(ready with { Placement = ready.Placement with { Serial = ready.Placement.Serial + 1 } });
            Check.False(stage.CaptureCommand.CanExecute(null), "Polling a later placement must not move the shown token.");
            await stage.ApplyStateAsync(ready with { }, frame);
            var capture = Reach(window, canvas, "WpdCapturePair");
            await ((AsyncRelayCommand)capture.Command).ExecuteAsync(null);
            Check.Equal((WpdV3Press.CapturePair, ready.Placement.Serial), client.Calls.Single());
            Check.False(stage.CaptureCommand.CanExecute(null), "Capture acknowledgement does not reopen the capture gate.");

            var ended = WriteEvidence(root.FullName, State("state-capture-composite-warning"), out var jpeg);
            var displayedResult = ended.Capture.Result!;
            await stage.ApplyStateAsync(ended);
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
            Check.Equal(1, client.Calls.Count);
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
            Check.Equal(1, client.Calls.Count);

            var holdState = State("state-hold-power-cycle");
            await stage.ApplyStateAsync(holdState);
            var hold = holdState.Holds.Single();
            Check.Equal("CameraInspectionRequired", stage.CaptureBlocker);
            Check.False(stage.CaptureCommand.CanExecute(null), "A camera hold blocks another capture.");
            var release = Reach(window, canvas, "WpdReleaseCameraHold");
            stage.Confirm = proposed =>
            {
                Check.Equal(hold.Confirm, proposed);
                return false;
            };
            release.Command.Execute(release.CommandParameter);
            Check.Equal(1, client.Calls.Count);
            stage.Confirm = proposed => proposed == hold.Confirm;
            release.Command.Execute(release.CommandParameter);
            Check.Equal((WpdV3Press.ReleaseCameraHold, hold.HoldSerial), client.Calls.Last());
            Check.Equal("CameraInspectionRequired", stage.CaptureBlocker);

            var pendingSettings = State("state-live-settings-pending");
            await stage.ApplyStateAsync(pendingSettings);
            Reach(window, canvas, "WpdOpenCaptureSettings").Command.Execute(null);
            var approve = Reach(window, canvas, "WpdApproveCaptureSettings");
            stage.Confirm = proposed => proposed == pendingSettings.Settings.Confirm;
            await ((AsyncRelayCommand)approve.Command).ExecuteAsync(null);
            Check.Equal((WpdV3Press.ApproveCaptureSettings, pendingSettings.Settings.SettingsSerial), client.Calls.Last());
            Check.True(stage.SettingsRows.SequenceEqual(pendingSettings.Settings.Rows), "Approval waits for the new Agent state.");
        }
        finally
        {
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            stage.Close();
            root.Delete(recursive: true);
        }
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
            File.WriteAllBytes(path, jpeg);
            return image with { Bytes = jpeg.Length, Sha256 = Convert.ToHexString(SHA256.HashData(jpeg)) };
        }).ToArray();
        composite = jpeg;
        return state with { Capture = state.Capture with { Result = result with { Images = images } } };
    }

    private sealed class FakeClient : IWpdCameraAgentClientV3
    {
        public List<(WpdV3Press Press, int Serial)> Calls { get; } = [];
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
        public Task<WpdV3Reply<WpdV3StateResult>> GetStateAsync(CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3PressResult>> PressAsync(WpdV3Press press, CancellationToken cancellationToken = default) =>
            throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3PressResult>> StepPositionAsync(string cameraAlias, WpdV3StepDirection direction,
            WpdV3StepSize size, int seenSerial, CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3PressResult>> ReturnToAutomaticAsync(int seenSerial, CancellationToken cancellationToken = default) =>
            throw new NotSupportedException();
        public Task<WpdV3Reply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default) =>
            throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3CompositeFrameResult>> GetCompositeFrameAsync(CancellationToken cancellationToken = default) =>
            throw new NotSupportedException();
    }
}
