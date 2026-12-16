using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Shapes;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Controls;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The band over the joined live picture that shows the columns both cameras cover (#454). The Agent's optional answer compositeOverlap gives, for
// each row of the picture, the columns [first, end) that both cameras cover; the screen only paints them. It is off at every launch and is read
// only while it is chosen, the joined picture is shown, a camera is live and a picture is on the screen, once at each state read. It paints
// only over the picture that the answer names (placement serial, width, height and seam column), never sends anything, and changes nothing of
// what a click on the joined picture sends. The answers are built here from the shape of the Agent's answer with synthetic numbers.
internal static partial class WpdCaptureStageContracts
{
    private const string OverlapBandNotJoinedReason = "つないだ映像を表示している時だけ、重なりの範囲を出せます";
    private const string OverlapBandLiveStoppedReason = "ライブが止まっているので、重なりの範囲は出せません";
    private const string OverlapBandWaitingReason = "つないだ映像がまだ出ていないので、重なりの範囲は出せません";
    private const string OverlapBandUnsupportedReason = "このカメラ用プログラムでは、重なりの範囲は出せません";

    // The groups that open no window (--wpd-overlap-band): they can run while an operator app is open.
    public static Task RunOverlapBandAsync() => OverlapBandAllAsync();

    private static async Task OverlapBandAllAsync()
    {
        OverlapBandShapeIsTheRowsAsPolygon();
        await OverlapBandIsOffAtFirstAndNotReadWhileOffAsync();
        await OverlapBandIsReadOncePerStateReadAndPaintedAsync();
        await OverlapBandIsPaintedOnlyOverThePictureItNamesAsync();
        await OverlapBandReasonsAreTheFixedSentencesAsync();
        await OverlapBandUnsupportedIsAskedOnceAsync();
        await OverlapBandIsAskedAgainOfAnAgentStartedAgainAsync();
        await OverlapBandOtherRefusalsOnlyTakeTheBandAwayAsync();
        await OverlapBandChangesNothingOfAClickAsync();
        OverlapBandSources();
    }

    // The answer of the Agent as the screen reads it: 212 rows on a 640-pixel picture, the seam at column 100, the band 60 to 146 columns wide
    // and different from row to row. One place builds it, so a change of its shape is a change here only.
    private static WpdV3CompositeOverlap OverlapOf(
        WpdV3StateResult state,
        int width = JoinedWidth,
        int height = JoinedHeight,
        int seam = 100,
        int? serial = null,
        int? frameNumber = null,
        int shift = 0)
    {
        var first = new int[height];
        var end = new int[height];
        for (var row = 0; row < height; row++)
        {
            first[row] = 60 + shift + (row % 5);
            end[row] = 140 + shift + (row % 7);
        }

        return new()
        {
            FrameNumber = frameNumber ?? state.Composite.FrameNumber,
            PlacementSerial = serial ?? state.Placement.Serial,
            Width = width,
            Height = height,
            SeamColumn = seam,
            First = first,
            End = end,
        };
    }

    // A client that has the joined AF frame move (to see what a click sends) and the overlap. Nothing set in Overlap: the Agent answers the
    // read with OverlapRefusal, or, when none is set, as an Agent without the part does.
    private sealed class OverlapFake : JoinedFake, IWpdCompositeOverlapClient
    {
        public WpdV3CompositeOverlap? Overlap { get; set; }
        public WpdV3Refusal? OverlapRefusal { get; set; }
        public int OverlapReads { get; private set; }

        public Task<WpdV3Reply<WpdV3CompositeOverlap>> ReadCompositeOverlapAsync(CancellationToken cancellationToken = default)
        {
            OverlapReads++;
            return Task.FromResult(Overlap is { } answer
                ? WpdV3Reply<WpdV3CompositeOverlap>.Accepted(answer)
                : WpdV3Reply<WpdV3CompositeOverlap>.Refused(OverlapRefusal ?? AfUnsupported()));
        }
    }

    private static WpdV3Refusal OverlapRefusalOf(string code) => new()
    {
        ResultCode = code,
        Detail = WpdCameraAgentProtocolV3.RefusalDetails[code],
    };

    // The shape: the left edge goes down the picture and the right edge goes back up, every row is one pixel high, the points are frozen and
    // are the pixels of the picture; the shape of an answer with the same rows is kept.
    private static void OverlapSameSequence<T>(IEnumerable<T> expected, IEnumerable<T> actual)
    {
        var left = expected.ToArray();
        var right = actual.ToArray();
        Check.True(left.SequenceEqual(right), $"The sequences differ (expected {left.Length} entries, got {right.Length}).");
    }

    private static void OverlapBandShapeIsTheRowsAsPolygon()
    {
        var answer = new WpdV3CompositeOverlap
        {
            FrameNumber = 12, PlacementSerial = 0, Width = 32, Height = 3, SeamColumn = 16,
            First = [10, 11, 12],
            End = [22, 23, 24],
        };
        var shape = WpdOverlapBandShape.Create(answer);
        Check.True(shape.Polygon.IsFrozen && shape.LeftEdge.IsFrozen && shape.RightEdge.IsFrozen, "The points are frozen.");
        OverlapSameSequence(
            new[] { new Point(10, 0), new Point(10, 1), new Point(11, 1), new Point(11, 2), new Point(12, 2), new Point(12, 3) },
            shape.LeftEdge);
        OverlapSameSequence(
            new[] { new Point(22, 0), new Point(22, 1), new Point(23, 1), new Point(23, 2), new Point(24, 2), new Point(24, 3) },
            shape.RightEdge);
        Check.Equal(12, shape.Polygon.Count);
        OverlapSameSequence(shape.LeftEdge.Concat(shape.RightEdge.Reverse()), shape.Polygon);

        Check.True(shape.IsShapeOf(answer with { FrameNumber = 13 }), "The number of the frame is not part of the shape.");
        Check.False(shape.IsShapeOf(answer with { First = [10, 11, 13] }), "Another row is another shape.");
        Check.False(shape.IsShapeOf(answer with { End = [22, 23, 25] }), "Another row is another shape.");
        Check.False(shape.IsShapeOf(answer with { SeamColumn = 15 }), "Another seam column is another shape.");
        Check.False(shape.IsShapeOf(answer with { Width = 33 }), "Another width is another shape.");

        Console.WriteLine("  wpd-overlap-band the shape is the rows of the answer, left edge down and right edge up, in the pixels of the picture");
    }

    // It starts off, and while it is off the Agent is not asked at all, whatever the screen shows.
    private static async Task OverlapBandIsOffAtFirstAndNotReadWhileOffAsync()
    {
        var client = new OverlapFake();
        var (stage, root, ready) = await JoinedStageAsync(client);
        try
        {
            client.Overlap = OverlapOf(ready);
            Check.False(stage.IsOverlapBandSelected, "The band is off when the screen opens.");
            Check.True(stage.CanShowOverlapBand, "The item can be chosen while the joined picture is live.");
            for (var round = 0; round < 4; round++)
                await AfPollAsync(client, stage);
            Check.Equal(0, client.OverlapReads);
            Check.False(stage.IsOverlapBandVisible, "Nothing is painted while it is off.");
            Check.True(stage.OverlapBandPolygon is null, "No shape is kept while it is off.");

            // On and off again: a read per state read while it is on, and none after it is turned off.
            stage.IsOverlapBandSelected = true;
            await AfPollAsync(client, stage);
            Check.Equal(1, client.OverlapReads);
            Check.True(stage.IsOverlapBandVisible, "The band is painted once it is read.");
            stage.IsOverlapBandSelected = false;
            Check.False(stage.IsOverlapBandVisible, "Turning it off takes the band away at once.");
            Check.True(stage.OverlapBandPolygon is null, "The shape is let go when it is turned off.");
            for (var round = 0; round < 3; round++)
                await AfPollAsync(client, stage);
            Check.Equal(1, client.OverlapReads);
            Check.False(stage.IsOverlapBandVisible, "It stays off.");
            Check.True(client.Calls.Count == 0 && client.Moves.Count == 0 && client.AfPresses.Count == 0,
                "Nothing but reads was sent.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-overlap-band it is off at first and is not read while it is off");
    }

    // One read for each state read while it is chosen. The shape is made again only when the rows differ; an answer with the same rows keeps
    // the frozen points, and an answer of other rows replaces them.
    private static async Task OverlapBandIsReadOncePerStateReadAndPaintedAsync()
    {
        var client = new OverlapFake();
        var (stage, root, ready) = await JoinedStageAsync(client);
        try
        {
            client.Overlap = OverlapOf(ready);
            stage.IsOverlapBandSelected = true;
            await AfPollAsync(client, stage);
            Check.Equal(1, client.OverlapReads);
            Check.True(stage.IsOverlapBandVisible, "The band is painted over the picture that the answer names.");
            var polygon = stage.OverlapBandPolygon;
            Check.True(polygon is { IsFrozen: true } && polygon.Count == JoinedHeight * 4, "The outline has four points for each row.");
            Check.True(stage.OverlapBandLeftEdge is { IsFrozen: true } left && left.Count == JoinedHeight * 2 &&
                       stage.OverlapBandRightEdge is { IsFrozen: true } right && right.Count == JoinedHeight * 2, "Each edge has two points for each row.");
            Check.Equal(new Point(60, 0), stage.OverlapBandLeftEdge![0]);
            Check.Equal(new Point(60, 1), stage.OverlapBandLeftEdge[1]);
            Check.Equal(new Point(140, 0), stage.OverlapBandRightEdge![0]);

            for (var round = 2; round <= 5; round++)
            {
                await AfPollAsync(client, stage);
                Check.Equal(round, client.OverlapReads);
            }

            Check.True(ReferenceEquals(polygon, stage.OverlapBandPolygon), "An answer with the same rows keeps the points that were made.");

            // The number of the frame moves on and the rows stay: the same points. The rows change: new points.
            client.Overlap = OverlapOf(ready, frameNumber: ready.Composite.FrameNumber + 1);
            await AfPollAsync(client, stage);
            Check.True(stage.IsOverlapBandVisible && ReferenceEquals(polygon, stage.OverlapBandPolygon), "The number of the frame is not part of the shape.");
            client.Overlap = OverlapOf(ready, shift: 3);
            await AfPollAsync(client, stage);
            Check.True(stage.IsOverlapBandVisible && !ReferenceEquals(polygon, stage.OverlapBandPolygon) && stage.OverlapBandLeftEdge![0] == new Point(63, 0),
                "Other rows make a new shape.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-overlap-band it is read once at each state read and the shape is kept while the rows stay");
    }

    // The answer paints only over the picture it names: the placement serial, the width, the height and the seam column must each be the
    // picture's own. One that differs in any of them paints nothing, and the picture is not touched.
    private static async Task OverlapBandIsPaintedOnlyOverThePictureItNamesAsync()
    {
        var client = new OverlapFake();
        var (stage, root, ready) = await JoinedStageAsync(client);
        try
        {
            stage.IsOverlapBandSelected = true;
            client.Overlap = OverlapOf(ready);
            await AfPollAsync(client, stage);
            Check.True(stage.IsOverlapBandVisible, "The answer of the picture on the screen is painted.");

            var others = new (string Name, WpdV3CompositeOverlap Answer)[]
            {
                ("placement serial", OverlapOf(ready, serial: ready.Placement.Serial + 1)),
                ("width", OverlapOf(ready, width: JoinedWidth + 1)),
                ("height", OverlapOf(ready, height: JoinedHeight + 1)),
                ("seam column", OverlapOf(ready, seam: 101)),
            };
            foreach (var (name, answer) in others)
            {
                client.Overlap = answer;
                await AfPollAsync(client, stage);
                Check.False(stage.IsOverlapBandVisible, $"An answer of another {name} paints nothing.");
                Check.Equal(JoinedWidth, stage.LivePictureWidth);
                Check.Equal(JoinedHeight, stage.LivePictureHeight);
                client.Overlap = OverlapOf(ready);
                await AfPollAsync(client, stage);
                Check.True(stage.IsOverlapBandVisible, $"The right answer paints again after the one of another {name}.");
            }

            // A placement that moved on after the answer was read: the picture on the screen is replaced, the old answer is not painted over it.
            var moved = ready with { Placement = ready.Placement with { Serial = ready.Placement.Serial + 1 } };
            await stage.ApplyStateAsync(moved, new WpdV3CompositeFrameResult
            {
                FrameNumber = moved.Composite.FrameNumber + 1,
                PlacementSerial = moved.Placement.Serial,
                Width = JoinedWidth,
                Height = JoinedHeight,
                SeamColumn = 100,
                Jpeg = AfJpeg(JoinedWidth, JoinedHeight),
            });
            Check.False(stage.IsOverlapBandVisible, "An answer is not painted over a picture of another placement.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-overlap-band it paints only over the picture its serial, size and seam column name");
    }

    // The item cannot be chosen in the view of each camera, while Live is stopped, while no picture is on the screen and for an Agent without
    // the part, and each time the reason is the fixed sentence. Nothing is read in any of them, though the item is chosen.
    private static async Task OverlapBandReasonsAreTheFixedSentencesAsync()
    {
        // The view of each camera.
        var client = new OverlapFake();
        var (stage, root, ready) = await JoinedStageAsync(client);
        try
        {
            client.Overlap = OverlapOf(ready);
            stage.IsOverlapBandSelected = true;
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            Check.False(stage.CanShowOverlapBand, "The item is off in the view of each camera.");
            Check.Equal(OverlapBandNotJoinedReason, stage.OverlapBandDisabledReason);
            Check.False(stage.IsOverlapBandVisible, "Nothing is painted in the view of each camera.");
            var reads = client.OverlapReads;
            for (var round = 0; round < 3; round++)
                await AfPollAsync(client, stage);
            Check.Equal(reads, client.OverlapReads);

            // Live is stopped.
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            await OnePollAsync(client, stage, State("state-initial"));
            Check.False(stage.CanShowOverlapBand, "The item is off while Live is stopped.");
            Check.Equal(OverlapBandLiveStoppedReason, stage.OverlapBandDisabledReason);
            Check.False(stage.IsOverlapBandVisible, "Nothing is painted while Live is stopped.");
            Check.Equal(reads, client.OverlapReads);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        // Live runs and no picture is on the screen yet.
        var waiting = new OverlapFake();
        var (waitingStage, waitingRoot, waitingReady) = await JoinedStageAsync(waiting, picture: false);
        try
        {
            waiting.Overlap = OverlapOf(waitingReady);
            waitingStage.IsOverlapBandSelected = true;
            await OnePollAsync(waiting, waitingStage, State("state-initial"));
            await OnePollAsync(waiting, waitingStage, State("state-live-ready"));
            Check.False(waitingStage.CanShowOverlapBand, "The item is off while no picture is on the screen.");
            Check.Equal(OverlapBandWaitingReason, waitingStage.OverlapBandDisabledReason);
            Check.Equal(0, waiting.OverlapReads);
        }
        finally
        {
            waitingStage.Close();
            waitingRoot.Delete(recursive: true);
        }

        // An Agent that has no such part (a client without it): nothing can be sent, nothing is, and the sentence says so.
        var plain = new JoinedFake();
        var (plainStage, plainRoot, _) = await JoinedStageAsync(plain);
        try
        {
            plainStage.IsOverlapBandSelected = true;
            for (var round = 0; round < 3; round++)
                await AfPollAsync(plain, plainStage);
            Check.False(plainStage.CanShowOverlapBand, "The item is off for a client without the part.");
            Check.Equal(OverlapBandUnsupportedReason, plainStage.OverlapBandDisabledReason);
            Check.False(plainStage.IsOverlapBandVisible, "Nothing is painted for a client without the part.");
            Check.True(plain.Calls.Count == 0 && plain.Moves.Count == 0 && plain.AfPresses.Count == 0, "Nothing is sent.");
        }
        finally
        {
            plainStage.Close();
            plainRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-overlap-band the item cannot be chosen where it cannot be shown, and the reason is the fixed sentence");
    }

    // The first UnsupportedOperation ends the asking: the Agent is not asked again, whatever it would answer, and the item stays off.
    private static async Task OverlapBandUnsupportedIsAskedOnceAsync()
    {
        var client = new OverlapFake();
        var (stage, root, ready) = await JoinedStageAsync(client);
        try
        {
            stage.IsOverlapBandSelected = true;
            await AfPollAsync(client, stage);
            Check.Equal(1, client.OverlapReads);
            Check.False(stage.CanShowOverlapBand, "The item is off after the Agent said it does not know the operation.");
            Check.Equal(OverlapBandUnsupportedReason, stage.OverlapBandDisabledReason);
            Check.False(stage.IsOverlapBandVisible, "Nothing is painted.");

            client.Overlap = OverlapOf(ready);
            for (var round = 0; round < 4; round++)
                await AfPollAsync(client, stage);
            Check.Equal(1, client.OverlapReads);
            Check.False(stage.IsOverlapBandVisible, "An Agent that said it does not know the operation is not asked again.");

            // Turning the item off and on does not ask again either.
            stage.IsOverlapBandSelected = false;
            stage.IsOverlapBandSelected = true;
            await AfPollAsync(client, stage);
            Check.Equal(1, client.OverlapReads);
            Check.True(client.Calls.Count == 0 && client.Moves.Count == 0 && client.AfPresses.Count == 0,
                "Nothing but the one read was sent.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-overlap-band an Agent that does not know the operation is asked once");
    }

    // An Agent of the lifecycle that has the overlap: it answers the hello, and the read with its answer or, with none, as an Agent that
    // does not know the operation.
    private sealed class OverlapRestartClient : JoinedFake, IWpdCompositeOverlapClient, IWpdCameraAgentClientV3
    {
        public WpdV3CompositeOverlap? Overlap { get; init; }
        public int OverlapReads { get; private set; }

        public Task<WpdV3Reply<WpdV3CompositeOverlap>> ReadCompositeOverlapAsync(CancellationToken cancellationToken = default)
        {
            OverlapReads++;
            return Task.FromResult(Overlap is { } answer
                ? WpdV3Reply<WpdV3CompositeOverlap>.Accepted(answer)
                : WpdV3Reply<WpdV3CompositeOverlap>.Refused(AfUnsupported()));
        }

        public new Task<WpdV3Reply<WpdV3HelloResult>> HelloAsync(CancellationToken cancellationToken = default)
        {
            AcceptHello();
            return Task.FromResult(WpdV3Reply<WpdV3HelloResult>.Accepted(AcceptedHello!));
        }
    }

    // That an Agent does not know the operation is remembered for that Agent only. An Agent that a person starts again is asked once more:
    // one that does not know it either is asked that once and no more, and one that answers gets its band painted. The stage runs on the
    // real lifecycle with a fake process, as the tests of the Agent that ended do, so the start is the lifecycle's own.
    private static async Task OverlapBandIsAskedAgainOfAnAgentStartedAgainAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-overlap-band-restart-");
        var appFolder = Directory.CreateTempSubdirectory("a0-wpd-overlap-band-restart-app-");
        var agentPath = System.IO.Path.Combine(appFolder.FullName, "agent.exe");
        File.WriteAllBytes(agentPath, [0x4d, 0x5a]);
        var ready = State("state-live-ready");
        var launcher = new RestartLauncher();
        var clients = new List<OverlapRestartClient>();
        // The first two Agents do not know the operation; the third answers the read.
        var host = new WpdCameraAgentLifecycleV3(appFolder.FullName, agentPath, launcher,
            () => new WpdParentIdentity(4321, 133_000_000_000_000_000), WpdCameraAgentLaunch.NewPipeName,
            (_, _) => new UnusedTransport(), _ =>
            {
                var client = new OverlapRestartClient { Overlap = clients.Count < 2 ? null : OverlapOf(ready) };
                client.StateReplyOverride = () => Task.FromResult(WpdV3Reply<WpdV3StateResult>.Accepted(ready));
                clients.Add(client);
                return client;
            }, (_, _) => Task.CompletedTask, new WpdAgentLifecycleOptions { StartupAttempts = 2 });
        var stage = new WpdCaptureStageViewModel(host, root.FullName, new WpdLiveStageOptions { RunPollLoop = false, FrameDecoder = PictureOf });
        stage.SetScreenAllowsActions(true);
        var frame = new WpdV3CompositeFrameResult
        {
            FrameNumber = ready.Composite.FrameNumber,
            PlacementSerial = ready.Placement.Serial,
            Width = JoinedWidth,
            Height = JoinedHeight,
            SeamColumn = 100,
            Jpeg = AfJpeg(JoinedWidth, JoinedHeight),
        };

        // The picture comes, and the state is read three times.
        async Task PictureAndThreeReadsAsync()
        {
            await stage.ApplyStateAsync(ready, frame);
            for (var round = 0; round < 3; round++)
                await stage.PollOnceAsync();
        }

        // The Agent's process ends, the stage reads that, and a person presses the button that starts it again.
        async Task StartAgainAsync()
        {
            launcher.Processes[^1].Exit(1);
            await stage.PollOnceAsync();
            Check.True(stage.RestartAgentCommand.CanExecute(null), "The button that starts the Agent again is offered.");
            await ((AsyncRelayCommand)stage.RestartAgentCommand).ExecuteAsync(null);
        }

        try
        {
            await stage.InitializeAsync(CancellationToken.None);
            Check.Equal(1, clients.Count);
            stage.IsOverlapBandSelected = true;
            await PictureAndThreeReadsAsync();
            Check.Equal(1, clients[0].OverlapReads);
            Check.Equal(OverlapBandUnsupportedReason, stage.OverlapBandDisabledReason);

            // The second Agent has no picture on the screen yet, so nothing is asked; what the first one said is not said about it.
            await StartAgainAsync();
            Check.Equal(2, clients.Count);
            Check.True(stage.IsOverlapBandSelected, "The item stays chosen through the start.");
            Check.Equal(0, clients[1].OverlapReads);
            Check.Equal(OverlapBandWaitingReason, stage.OverlapBandDisabledReason);

            // With a picture it is asked: once, as it does not know the operation either.
            await PictureAndThreeReadsAsync();
            Check.Equal(1, clients[1].OverlapReads);
            Check.Equal(OverlapBandUnsupportedReason, stage.OverlapBandDisabledReason);
            Check.False(stage.IsOverlapBandVisible, "Nothing is painted for an Agent that does not know the operation.");

            // The third Agent answers: it is asked again, and its band is painted.
            await StartAgainAsync();
            Check.Equal(3, clients.Count);
            Check.Equal(0, clients[2].OverlapReads);
            await PictureAndThreeReadsAsync();
            Check.Equal(3, clients[2].OverlapReads);
            Check.True(stage.CanShowOverlapBand && stage.IsOverlapBandVisible, "The band of the Agent that answers is painted.");

            Check.True(clients[0].OverlapReads == 1 && clients[1].OverlapReads == 1, "An Agent that ended is not asked again.");
            Check.True(clients.All(client => client.Calls.Count == 0 && client.Moves.Count == 0 && client.AfPresses.Count == 0),
                "Nothing but reads was sent to any Agent.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
            appFolder.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-overlap-band an Agent that is started again is asked once more about the overlap");
    }

    // Every other refusal only takes the band away: the item stays available, the Agent is asked at the next state read, and the screen does
    // not stop, distrust the Agent or count a failed read.
    private static async Task OverlapBandOtherRefusalsOnlyTakeTheBandAwayAsync()
    {
        var client = new OverlapFake();
        var (stage, root, ready) = await JoinedStageAsync(client);
        try
        {
            stage.IsOverlapBandSelected = true;
            client.Overlap = OverlapOf(ready);
            await AfPollAsync(client, stage);
            Check.True(stage.IsOverlapBandVisible, "The band is painted before the refusals.");

            var reads = client.OverlapReads;
            foreach (var code in new[]
                     {
                         WpdCameraAgentProtocolV3.RefusalCodes.CompositeFrameUnavailable,
                         WpdCameraAgentProtocolV3.RefusalCodes.CompositeFrameTooLarge,
                         WpdCameraAgentProtocolV3.RefusalCodes.AgentFailure,
                         WpdCameraAgentProtocolV3.RefusalCodes.UnexpectedField,
                     })
            {
                client.Overlap = null;
                client.OverlapRefusal = OverlapRefusalOf(code);
                for (var round = 0; round < 3; round++)
                {
                    await AfPollAsync(client, stage);
                    reads++;
                    Check.Equal(reads, client.OverlapReads);
                }

                Check.False(stage.IsOverlapBandVisible, $"{code}: no band is painted.");
                Check.True(stage.OverlapBandPolygon is null, $"{code}: no shape is kept.");
                Check.True(stage.CanShowOverlapBand && stage.OverlapBandDisabledReason.Length == 0, $"{code}: the item stays available.");
                Check.False(client.IsDistrusted, $"{code}: the Agent is not distrusted.");
                Check.True(stage.LivePictureWidth == JoinedWidth && stage.LivePictureHeight == JoinedHeight, $"{code}: the picture stays.");

                client.Overlap = OverlapOf(ready);
                await AfPollAsync(client, stage);
                reads++;
                Check.True(stage.IsOverlapBandVisible, $"{code}: the band is painted again from the next answer.");
            }

            Check.True(client.Calls.Count == 0 && client.Moves.Count == 0 && client.AfPresses.Count == 0, "Nothing but reads was sent.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-overlap-band any other refusal only takes the band away");
    }

    // A click on the joined picture sends the same move whether the band is painted or not: the frame, the placement, the size of the picture
    // and the pixel are the ones of the picture, not of the band.
    private static async Task OverlapBandChangesNothingOfAClickAsync()
    {
        var client = new OverlapFake();
        var (stage, root, ready) = await JoinedStageAsync(client);
        try
        {
            client.Overlap = OverlapOf(ready);

            async Task<WpdV3AfAreaJoinedPress> ClickAsync()
            {
                await AfPollAsync(client, stage);
                var before = client.Moves.Count;
                Check.True(JoinedCanClick(stage, 100.5, 60.5), "A click is taken on the joined picture.");
                JoinedClick(stage, 100.5, 60.5);
                await System.Windows.Threading.Dispatcher.Yield();
                Check.Equal(before + 1, client.Moves.Count);
                return client.Moves[^1];
            }

            var off = await ClickAsync();
            stage.IsOverlapBandSelected = true;
            await AfPollAsync(client, stage);
            Check.True(stage.IsOverlapBandVisible, "The band is painted while the click is made.");
            var on = await ClickAsync();
            stage.IsOverlapBandSelected = false;
            var offAgain = await ClickAsync();

            foreach (var press in new[] { on, offAgain })
            {
                Check.Equal(off.X, press.X);
                Check.Equal(off.Y, press.Y);
                Check.Equal(off.FrameWidth, press.FrameWidth);
                Check.Equal(off.FrameHeight, press.FrameHeight);
                Check.Equal(off.SeenSerial, press.SeenSerial);
            }

            Check.True(off.FrameWidth == JoinedWidth && off.FrameHeight == JoinedHeight && off.X == 100 && off.Y == 60,
                "The press is made from the picture's own size and pixel.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-overlap-band the move sent by a click is the same with the band painted or not");
    }

    // The part of the stage that handles the overlap sends nothing, takes no part in a press, saves nothing and writes nothing to a log; the
    // answer's files keep no sentence and no way out of the screen either.
    private static void OverlapBandSources()
    {
        var stageSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdCaptureStageViewModel.cs"));
        const string Begin = "// The overlap of the joined picture is optional (#454).";
        const string End = "// The joined AF frame move is optional";
        var from = stageSource.IndexOf(Begin, StringComparison.Ordinal);
        var to = stageSource.IndexOf(End, StringComparison.Ordinal);
        Check.True(from >= 0 && to > from, "The part of the stage that reads the overlap is found.");
        var part = stageSource[from..to];
        foreach (var word in new[]
                 {
                     "SendAsync", "PressAsync", "MoveJoinedAfAreaAsync", "FocusAfterJoinedMove", "AfClick", "Calls.Add", "File.", "Directory.",
                     "Clipboard", "Console", "Debug.", "Trace", "Log(", "_lastStateCommunicationIssue", "_notice", "ExportNaming",
                 })
        {
            Check.False(part.Contains(word, StringComparison.Ordinal), $"The part of the stage that reads the overlap has no '{word}'.");
        }

        Check.Equal(1, stageSource.Split("MoveJoinedAfAreaAsync(").Length - 1);

        // Nothing else of the screen reads the overlap into an AF point, a position or a decision: the answer is used in this one file's
        // painting members and in the shape.
        var shellRoot = System.IO.Path.GetDirectoryName(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"))!;
        var users = Directory.EnumerateFiles(shellRoot, "*.cs", SearchOption.AllDirectories)
            .Where(path => !path.Contains($"{System.IO.Path.DirectorySeparatorChar}obj{System.IO.Path.DirectorySeparatorChar}", StringComparison.Ordinal) &&
                           !path.Contains($"{System.IO.Path.DirectorySeparatorChar}bin{System.IO.Path.DirectorySeparatorChar}", StringComparison.Ordinal))
            .Where(path => File.ReadAllText(path).Contains("WpdV3CompositeOverlap", StringComparison.Ordinal))
            .Select(file => System.IO.Path.GetFileName(file))
            .OrderBy(name => name, StringComparer.Ordinal)
            .ToArray();
        OverlapSameSequence(new[] { "WpdCameraAgentLifecycleV3.cs", "WpdCaptureStageViewModel.cs", "WpdOverlapBandShape.cs" }, users);

        var shapeSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdOverlapBandShape.cs"));
        foreach (var word in new[] { "File.", "Directory.", "Clipboard", "Console", "Debug.", "Trace", "Log(", "Encoder", "Save" })
            Check.False(shapeSource.Contains(word, StringComparison.Ordinal), $"The shape of the band has no '{word}'.");

        var foundation = System.IO.Path.Combine(System.IO.Path.GetDirectoryName(shellRoot)!, "Foundation", "Hardware");
        foreach (var name in new[] { "WpdCameraAgentCompositeOverlapV3.cs", "WpdCameraAgentProtocolV3CompositeOverlap.cs" })
        {
            var source = File.ReadAllText(System.IO.Path.Combine(foundation, name));
            foreach (var word in new[] { "File.", "Directory.", "Clipboard", "Console", "Debug.", "Trace", "Log(", "GetRawText", "ToString()" })
                Check.False(source.Contains(word, StringComparison.Ordinal), $"{name}: no '{word}'.");
        }

        Console.WriteLine("  wpd-overlap-band the sources read the answer only to paint it, and write it nowhere");
    }

    // The window: the item of the menu, the band's layer (it takes no click and sits between the picture and the seam line), the picture's size
    // and place unchanged, and the magnifier that still shows the picture alone. Not run while an operator app is open: it opens a window.
    private static async Task OverlapBandWindowAsync()
    {
        var client = new OverlapFake { FrameFor = AfFrames() };
        client.CameraAnswer = AfAnswer("af-area-ready");
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-overlap-band-window-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        await using var rig = await MagnifierShowAsync(stage, root, async () =>
        {
            var ready = State("state-live-ready");
            client.Answer = JoinedAnswer(ready);
            client.Overlap = OverlapOf(ready);
            await stage.ApplyStateAsync(ready, new WpdV3CompositeFrameResult
            {
                FrameNumber = ready.Composite.FrameNumber,
                PlacementSerial = ready.Placement.Serial,
                Width = JoinedWidth,
                Height = JoinedHeight,
                SeamColumn = 100,
                Jpeg = AfJpeg(JoinedWidth, JoinedHeight),
            });
            await AfPollAsync(client, stage);
        });
        var window = rig.Window;

        // The item of the menu.
        var menu = (MenuItem)window.FindName("WpdCaptureStage_OverlapMenu");
        Check.True(menu is not null, "The View menu has the item.");
        Check.Equal("重なりの範囲", (string)menu!.Header);
        Check.True(menu.IsCheckable, "The item is a check item.");
        Check.Equal("表示 重なりの範囲表示切替", AutomationProperties.GetName(menu));
        Check.False(menu.IsChecked, "The item starts unchecked.");
        Check.True(menu.IsEnabled, "The item can be chosen while the joined picture is live.");
        var seamMenu = (MenuItem)window.FindName("WpdCaptureStage_SeamMenu");
        Check.True(ReferenceEquals(menu.Parent, seamMenu.Parent) &&
                   ((MenuItem)menu.Parent).Items.IndexOf(menu) == ((MenuItem)menu.Parent).Items.IndexOf(seamMenu) + 1,
            "The item is right below the seam line item.");

        // The picture and what is drawn over it.
        var picture = VisualDescendants<Grid>(window)
            .Single(grid => AutomationProperties.GetAutomationId(grid) == "WpdJoinedPicture" && grid.IsVisible);
        var image = (Image)window.FindName("WpdCaptureStage_LiveImage");
        var band = (Polygon)window.FindName("WpdCaptureStage_OverlapBand");
        var seamLine = (Line)window.FindName("WpdCaptureStage_SeamLine");
        Check.True(band is not null && seamLine is not null && image is not null, "The band, the seam line and the picture are in the window.");
        var edges = picture.Children.OfType<Polyline>().ToArray();
        Check.Equal(2, edges.Length);
        Check.Equal("重なりの範囲（両方のカメラが写っている所）", AutomationProperties.GetName(band!));
        Check.True(!band!.IsHitTestVisible && edges.All(edge => !edge.IsHitTestVisible), "The band and its edges take no click.");
        Check.True(band.Visibility == Visibility.Collapsed && edges.All(edge => edge.Visibility == Visibility.Collapsed), "Nothing is drawn while it is off.");

        // The order of the layers: the picture, the band, its edges, the live grid (#459), the seam line, the frames.
        var order = picture.Children.Cast<UIElement>().ToList();
        var canvas = picture.Children.OfType<Canvas>().Single();
        var liveGrid = (GridLinesOverlay)window.FindName("WpdCaptureStage_LiveGrid");
        Check.True(liveGrid is not null, "The live grid is in the window.");
        Check.Equal(7, order.Count);
        Check.True(order.IndexOf(image!) < order.IndexOf(band) && order.IndexOf(band!) < order.IndexOf(edges[0]) &&
                   order.IndexOf(edges[0]) < order.IndexOf(edges[1]) && order.IndexOf(edges[1]) < order.IndexOf(liveGrid!) &&
                   order.IndexOf(liveGrid!) < order.IndexOf(seamLine!) && order.IndexOf(seamLine!) < order.IndexOf(canvas),
            "The layers are the picture, the band, its edges, the live grid, the seam line and the AF frames, in that order.");

        // Choosing the item paints the band at the next read, and changes nothing of the picture's size, place or transform.
        var imageSize = image!.RenderSize;
        var pictureSize = new Size(picture.ActualWidth, picture.ActualHeight);
        var pictureTransform = picture.RenderTransform;
        var imageOffset = VisualTreeHelper.GetOffset(image);
        menu.IsChecked = true;
        Check.True(stage.IsOverlapBandSelected, "Choosing the item turns the band on.");
        await AfPollAsync(client, stage);
        window.UpdateLayout();
        Check.True(band.Visibility == Visibility.Visible && edges.All(edge => edge.Visibility == Visibility.Visible), "The band and its edges are drawn.");
        Check.Equal(JoinedHeight * 4, band.Points.Count);
        Check.True(edges.All(edge => edge.Points.Count == JoinedHeight * 2), "Each edge has two points for each row.");
        Check.True(image.RenderSize == imageSize && new Size(picture.ActualWidth, picture.ActualHeight) == pictureSize &&
                   ReferenceEquals(picture.RenderTransform, pictureTransform) && VisualTreeHelper.GetOffset(image) == imageOffset,
            "The picture's size, place and transform are those they were without the band.");
        Check.True(picture.Width == JoinedWidth && picture.Height == JoinedHeight, "The grid is still the size of the joined JPEG.");

        // A click goes through the band to the picture. The hit test of the mouse (InputHitTest) is the one that leaves out what takes no click;
        // VisualTreeHelper.HitTest does not.
        var hit = picture.InputHitTest(new Point(100, 100));
        Check.True(hit is not null && hit is not Shape, "A point inside the band is not taken by it or its edges.");

        // The magnifier still shows the picture alone: its brush reads the picture's own element, not the grid that holds the band.
        MagnifierRequireShowsAndGoes(rig, picture, new Point(200, 100), "joined picture with the band");
        Check.True(WpdPictureMagnifier.Update(picture, new Point(100, 100)), "The callout is shown over the band.");
        Check.True(rig.Surface.Fill is VisualBrush shown && ReferenceEquals(shown.Visual, image),
            "The callout is painted from the picture's element alone, so the band is not in it.");
        WpdPictureMagnifier.Release(picture);

        // In the view of each camera the item is off, and says why.
        stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
        window.UpdateLayout();
        Check.False(menu.IsEnabled, "The item is off in the view of each camera.");
        Check.Equal(OverlapBandNotJoinedReason, (string)menu.ToolTip);
        Check.Equal(OverlapBandNotJoinedReason, AutomationProperties.GetHelpText(menu));

        Console.WriteLine("  wpd-overlap-band the window: the menu item, the band's layer under the seam line, the picture unchanged and the callout showing the picture alone");
    }
}
