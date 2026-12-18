using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.Hardware;

// The client that the lifecycle hands to the screen carries the placement part (#464, found in the review of #463). The screen reads the
// placement and sends the swap and the turns only through IWpdRigLayoutClient, and the lifecycle wraps the Agent's client in the one that counts
// the presses; a wrapper without the part left the screen without the swap, the turns, the headings and the bands on the real path, while a
// fake that carried the part itself passed every test. Here the client is made the way the product makes it (WpdAgentTalkV3.CreateClient).
internal static partial class WpdCaptureStageContracts
{
    // Run alone (--wpd-rig-layout-client); no window is opened.
    public static async Task RunRigLayoutClientAsync()
    {
        await RigLayoutClientShapesAsync();
    }

    // The placement part held by a shape: the read, and the three presses, each counted apart. Nothing set: the Agent has no placement and
    // refuses the read as unsupported.
    private abstract class RigShapeClient : ShapeClient
    {
        public WpdV3RigLayout? RigAnswer { get; set; }
        public int RigReads { get; private set; }
        public List<WpdV3SwapSidesPress> Swaps { get; } = [];
        public List<WpdV3TurnCameraPress> TurnCameras { get; } = [];
        public List<WpdV3TurnBothPress> TurnBoths { get; } = [];

        public Task<WpdV3Reply<WpdV3RigLayout>> ReadRig()
        {
            RigReads++;
            return Task.FromResult(RigAnswer is { } answer
                ? WpdV3Reply<WpdV3RigLayout>.Accepted(answer)
                : WpdV3Reply<WpdV3RigLayout>.Refused(Unsupported()));
        }

        public Task<WpdV3Reply<WpdV3PressResult>> TakeSwap(WpdV3SwapSidesPress press)
        {
            Swaps.Add(press);
            return Take(WpdV3Press.SwapSides);
        }

        public Task<WpdV3Reply<WpdV3PressResult>> TakeTurnCamera(WpdV3TurnCameraPress press)
        {
            TurnCameras.Add(press);
            return Take(WpdV3Press.TurnCamera);
        }

        public Task<WpdV3Reply<WpdV3PressResult>> TakeTurnBoth(WpdV3TurnBothPress press)
        {
            TurnBoths.Add(press);
            return Take(WpdV3Press.TurnBoth);
        }
    }

    private interface IRigShapePart : IWpdRigLayoutClient
    {
        Task<WpdV3Reply<WpdV3RigLayout>> IWpdRigLayoutClient.ReadRigLayoutAsync(CancellationToken cancellationToken) =>
            ((RigShapeClient)this).ReadRig();

        Task<WpdV3Reply<WpdV3PressResult>> IWpdRigLayoutClient.SwapSidesAsync(WpdV3SwapSidesPress press, CancellationToken cancellationToken) =>
            ((RigShapeClient)this).TakeSwap(press);

        Task<WpdV3Reply<WpdV3PressResult>> IWpdRigLayoutClient.TurnCameraAsync(WpdV3TurnCameraPress press, CancellationToken cancellationToken) =>
            ((RigShapeClient)this).TakeTurnCamera(press);

        Task<WpdV3Reply<WpdV3PressResult>> IWpdRigLayoutClient.TurnBothAsync(WpdV3TurnBothPress press, CancellationToken cancellationToken) =>
            ((RigShapeClient)this).TakeTurnBoth(press);
    }

    private interface IRigCalibrationPart : IWpdCalibrationClient
    {
        Task<WpdV3Reply<WpdV3Calibration>> IWpdCalibrationClient.ReadCalibrationAsync(CancellationToken cancellationToken) =>
            Task.FromResult(WpdV3Reply<WpdV3Calibration>.Refused(ShapeClient.Unsupported()));

        Task<WpdV3Reply<WpdV3PressResult>> IWpdCalibrationClient.RecalibrationAsync(WpdV3RecalibrationPress press,
            CancellationToken cancellationToken) =>
            ((ShapeClient)this).Take(WpdV3Press.Recalibration);
    }

    private sealed class RigOnly : RigShapeClient, IRigShapePart;
    private sealed class RigAllParts : RigShapeClient, IPreparationPart, ISettingsPart, ISeamPart, IRigShapePart;
    private sealed class RigWithCalibration : RigShapeClient, IRigShapePart, IRigCalibrationPart;
    private sealed class RigAllPartsWithCalibration : RigShapeClient, IPreparationPart, ISettingsPart, ISeamPart, IRigShapePart, IRigCalibrationPart;

    private static WpdV3RigLayout RigAnswerForShapes() => new()
    {
        RigLayoutSerial = 3,
        Left = new WpdV3RigLayoutSide { Camera = "CAM-A", QuarterTurns = 0, Heading = "heading-left" },
        Right = new WpdV3RigLayoutSide { Camera = "CAM-B", QuarterTurns = 0, Heading = "heading-right" },
        Calibrated = false,
        Line = "line",
        RecordNote = "record-note",
        SwapSides = new WpdV3RigLayoutChange { Allowed = true, Reason = "" },
        Turn = new WpdV3RigLayoutChange { Allowed = true, Reason = "" },
    };

    private static (WpdAgentRun<IWpdCameraAgentClientV3> Run, IWpdCameraAgentClientV3 Client, FakeProcess Process) ThroughTheLifecycle(
        IWpdCameraAgentClientV3 inner)
    {
        var process = new FakeProcess();
        var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
        var talk = new WpdAgentTalkV3(_ => inner, new WpdAgentLifecycleOptions(), (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
        var client = talk.CreateClient(run, new UnusedTransport());
        run.Attach(client);
        return (run, client, process);
    }

    // The client the lifecycle hands on carries the placement part in every shape of the other parts (the wrapper holds it once, in the one
    // that every shape stands on): the read reaches the client it wraps as it is and is not a press, and each of the three presses reaches it
    // once, as it is, and counts as a press. A client without the part is answered as an Agent without it: the read is refused as unsupported
    // and nothing is sent; a press on it sends nothing and counts as nothing.
    private static async Task RigLayoutClientShapesAsync()
    {
        var answer = RigAnswerForShapes();
        var swap = new WpdV3SwapSidesPress { SeenRigLayoutSerial = 3 };
        var turnCamera = new WpdV3TurnCameraPress
            { SeenRigLayoutSerial = 3, CameraAlias = "CAM-A", Direction = WpdV3TurnDirection.Clockwise };
        var turnBoth = new WpdV3TurnBothPress { SeenRigLayoutSerial = 3, Direction = WpdV3TurnDirection.Counterclockwise };

        RigShapeClient[] withPart = [new RigOnly(), new RigAllParts(), new RigWithCalibration(), new RigAllPartsWithCalibration()];
        foreach (var inner in withPart)
        {
            inner.RigAnswer = answer;
            var named = $"({inner.GetType().Name})";
            Check.True(inner is IWpdRigLayoutClient, $"The test client has the placement part {named}.");

            // The other parts are kept exactly as they were: the placement part changes none of them.
            var (readRun, readClient, readProcess) = ThroughTheLifecycle(inner);
            using (readProcess)
            {
                Check.True(readClient is IWpdRigLayoutClient, $"The lifecycle's client has the placement part {named}.");
                Check.True((readClient is IWpdRecordingDestinationPreparationClient) == (inner is IWpdRecordingDestinationPreparationClient) &&
                           (readClient is IWpdCameraSettingsClient) == (inner is IWpdCameraSettingsClient) &&
                           (readClient is IWpdSeamViewClient) == (inner is IWpdSeamViewClient) &&
                           (readClient is IWpdCalibrationClient) == (inner is IWpdCalibrationClient),
                    $"The other parts are kept exactly when they are there {named}.");

                var rig = (IWpdRigLayoutClient)readClient;
                var read = await rig.ReadRigLayoutAsync();
                Check.True(inner.RigReads == 1 && read.Succeeded && ReferenceEquals(read.Value, answer),
                    $"The read reaches the client it wraps once and its answer comes back as it is {named}.");
                Check.True(!readRun.PressAttempted && inner.PressesTaken == 0, $"Reading the placement is not a press {named}.");

                inner.RigAnswer = null;
                var refused = await rig.ReadRigLayoutAsync();
                Check.True(inner.RigReads == 2 && !refused.Succeeded && refused.Value is null &&
                           refused.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    $"A refusal of the read comes back as it is {named}.");
                Check.True(!readRun.PressAttempted, $"A refused read is not a press either {named}.");
                inner.RigAnswer = answer;
            }

            // Each press is its own run: it counts as a press, and an Agent that may have taken it is not ended by force.
            var pressed = new (string Name, Func<IWpdRigLayoutClient, Task<WpdV3Reply<WpdV3PressResult>>> Send, Func<int> Taken)[]
            {
                ("SwapSides", rig => rig.SwapSidesAsync(swap), () => inner.Swaps.Count(item => item == swap)),
                ("TurnCamera", rig => rig.TurnCameraAsync(turnCamera), () => inner.TurnCameras.Count(item => item == turnCamera)),
                ("TurnBoth", rig => rig.TurnBothAsync(turnBoth), () => inner.TurnBoths.Count(item => item == turnBoth)),
            };
            var before = inner.PressesTaken;
            foreach (var (name, send, taken) in pressed)
            {
                var (run, client, process) = ThroughTheLifecycle(inner);
                using (process)
                {
                    Check.False(run.PressAttempted, $"Nothing has been pressed before {name} {named}.");
                    var reply = await send((IWpdRigLayoutClient)client);
                    Check.True(reply.Succeeded && taken() == 1, $"{name} reaches the client it wraps once, as it is {named}.");
                    Check.True(run.PressAttempted && !run.TryBeginEnding(),
                        $"{name} is a press: an Agent that may have taken it is not ended by force {named}.");
                }
            }

            Check.Equal(before + 3, inner.PressesTaken);
        }

        // A client without the part: the read is refused as unsupported by the wrapper, nothing is sent, and a press is not sent either.
        ShapeClient[] withoutPart = [new ShapeNone(), new ShapeAll(), new CalibrationOnly(), new CalibrationAll()];
        foreach (var inner in withoutPart)
        {
            var named = $"({inner.GetType().Name})";
            Check.False(inner is IWpdRigLayoutClient, $"The test client has no placement part {named}.");
            var (run, client, process) = ThroughTheLifecycle(inner);
            using (process)
            {
                var rig = (IWpdRigLayoutClient)client;
                var read = await rig.ReadRigLayoutAsync();
                Check.True(!read.Succeeded && read.Value is null &&
                           read.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    $"A client without the part answers the read as an Agent without it does {named}.");
                Check.False(run.PressAttempted, $"The refused read is not a press {named}.");

                await Check.ThrowsAsync<InvalidOperationException>(() => rig.SwapSidesAsync(swap));
                await Check.ThrowsAsync<InvalidOperationException>(() => rig.TurnCameraAsync(turnCamera));
                await Check.ThrowsAsync<InvalidOperationException>(() => rig.TurnBothAsync(turnBoth));
                Check.True(!run.PressAttempted && inner.PressesTaken == 0,
                    $"A press on a client without the part sends nothing and counts as nothing {named}.");
            }
        }

        Console.WriteLine("  wpd-rig-layout-client the lifecycle client carries the placement part in every shape");
    }
}
