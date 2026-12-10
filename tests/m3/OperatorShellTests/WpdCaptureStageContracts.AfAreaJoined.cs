using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The AF frame move of both cameras from the joined picture (#442). The first click sends one move, the second click of a double click sends
// one AF request after it, a third click sends nothing, an Agent without the part gets nothing and keeps its own sentence, and the per-camera
// click is what it was. The screen shows the Agent's rectangles and sentences as they came and draws a rectangle only on the picture the
// answer was made for. The answers are built here from the shape of the Agent's answer (a0.camera-agent.wpd-dual.v3, afAreaJoined); the
// sentences compared are test data that only have to come back unchanged.
internal static partial class WpdCaptureStageContracts
{
    private const int JoinedWidth = 640;
    private const int JoinedHeight = 212;

    private static async Task AfAreaJoinedAllAsync()
    {
        await AfJoinedAgentWithoutItAsync();
        await AfJoinedClientShapesAsync();
        await AfJoinedFirstClickIsOneMoveAsync();
        await AfJoinedSecondClickIsOneFocusAsync();
        await AfJoinedSecondClickWaitsForTheMoveAsync();
        await AfJoinedNoFocusAfterAMoveThatDidNotHappenAsync();
        await AfJoinedClickIsNotSentWhereTheAgentDoesNotAllowAsync();
        await AfJoinedDrawsOnlyOnThePictureOfTheAnswerAsync();
        await AfJoinedFrameColoursFollowTheFocusMarkAsync();
        await AfJoinedPerCameraClickIsUnchangedAsync();
        await AfJoinedWindowAsync();
        AfJoinedSources();
    }

    // The answer of the Agent as the screen reads it. One place builds it, so a change of its shape is a change here only.
    private static WpdV3AfAreaJoined JoinedAnswer(
        WpdV3StateResult state,
        int width = JoinedWidth,
        int height = JoinedHeight,
        int? serial = null,
        bool clickAllowed = true,
        string clickReason = "",
        bool focusAllowed = true,
        string focusReason = "",
        string line = "joined line of the Agent",
        bool? firstMark = true,
        bool? secondMark = false) => new()
    {
        FrameNumber = state.Composite.FrameNumber,
        PlacementSerial = serial ?? state.Placement.Serial,
        FrameWidth = width,
        FrameHeight = height,
        Click = new() { Allowed = clickAllowed, Reason = clickReason },
        Focus = new() { Allowed = focusAllowed, Reason = focusReason },
        Line = line,
        Requested = new WpdV3AfRect { X = 300, Y = 100, Width = 40, Height = 30 },
        Cameras =
        [
            new() { Alias = "CAM-A", Reported = new WpdV3AfRect { X = 310, Y = 100, Width = 40, Height = 30 }, FocusMark = firstMark, Line = "line of the first camera", Reason = string.Empty },
            new() { Alias = "CAM-B", Reported = new WpdV3AfRect { X = 250, Y = 101, Width = 40, Height = 30 }, FocusMark = secondMark, Line = string.Empty, Reason = "reason of the second camera" },
        ],
    };

    // A client that has the AF area (for the hint of the joined picture and the per-camera click) and the joined AF frame move.
    private sealed class JoinedFake : FakeClient, IWpdAfAreaClient, IWpdAfAreaJoinedClient
    {
        public WpdV3AfArea? CameraAnswer { get; set; }
        public WpdV3AfAreaJoined? Answer { get; set; }
        public WpdV3Refusal? MoveRefusal { get; set; }
        public WpdV3Refusal? FocusRefusal { get; set; }
        public Exception? MoveFailure { get; set; }

        // When set, the answer to the move waits for it. The press has been taken by the client by then.
        public Task? MoveGate { get; set; }
        public List<WpdV3AfAreaJoinedPress> Moves { get; } = [];
        public List<WpdV3AfAreaPress> AfPresses { get; } = [];
        public List<string> Order { get; } = [];
        public int Focuses { get; private set; }
        public int JoinedReads { get; private set; }

        public Task<WpdV3Reply<WpdV3AfArea>> ReadAfAreaAsync(CancellationToken cancellationToken = default) =>
            Task.FromResult(CameraAnswer is { } answer
                ? WpdV3Reply<WpdV3AfArea>.Accepted(answer)
                : WpdV3Reply<WpdV3AfArea>.Refused(AfUnsupported()));

        public Task<WpdV3Reply<WpdV3PressResult>> MoveAfAreaAsync(WpdV3AfAreaPress press, CancellationToken cancellationToken = default)
        {
            AfPresses.Add(press);
            return Task.FromResult(WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult
                { Press = WpdV3Press.MoveAfArea, PressId = "test-press", AfArea = press }));
        }

        public Task<WpdV3Reply<WpdV3AfAreaJoined>> ReadAfAreaJoinedAsync(CancellationToken cancellationToken = default)
        {
            JoinedReads++;
            return Task.FromResult(Answer is { } answer
                ? WpdV3Reply<WpdV3AfAreaJoined>.Accepted(answer)
                : WpdV3Reply<WpdV3AfAreaJoined>.Refused(AfUnsupported()));
        }

        public async Task<WpdV3Reply<WpdV3PressResult>> MoveJoinedAfAreaAsync(
            WpdV3AfAreaJoinedPress press, CancellationToken cancellationToken = default)
        {
            Moves.Add(press);
            Order.Add("move");
            if (MoveGate is { } gate)
                await gate.ConfigureAwait(true);
            if (MoveFailure is { } failure)
                throw failure;
            return MoveRefusal is { } refusal
                ? WpdV3Reply<WpdV3PressResult>.Refused(refusal)
                : WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult { Press = WpdV3Press.MoveAfAreaJoined, PressId = "test-press" });
        }

        public Task<WpdV3Reply<WpdV3PressResult>> FocusAfterJoinedMoveAsync(CancellationToken cancellationToken = default)
        {
            Focuses++;
            Order.Add("focus");
            return Task.FromResult(FocusRefusal is { } refusal
                ? WpdV3Reply<WpdV3PressResult>.Refused(refusal)
                : WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult { Press = WpdV3Press.FocusAfterJoinedMove, PressId = "test-press" }));
        }
    }

    private static WpdV3Refusal JoinedPressRefusal(string code, string text) => new()
    {
        ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
        Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed],
        Code = code,
        Text = text,
    };

    // A stage in the joined view with the joined picture on screen (JoinedWidth by JoinedHeight, the placement of the state) and the Agent's
    // answer read once. The Agent's state is read again at every poll, as it is while the screen runs.
    private static async Task<(WpdCaptureStageViewModel Stage, DirectoryInfo Root, WpdV3StateResult State)> JoinedStageAsync(
        JoinedFake client, bool picture = true)
    {
        var (stage, root) = AfStage(client, perCamera: false);
        var ready = State("state-live-ready");
        client.CameraAnswer = AfAnswer("af-area-ready");
        client.Answer ??= JoinedAnswer(ready);
        if (picture)
        {
            var frame = new WpdV3CompositeFrameResult
            {
                FrameNumber = ready.Composite.FrameNumber,
                PlacementSerial = ready.Placement.Serial,
                Width = JoinedWidth,
                Height = JoinedHeight,
                SeamColumn = 100,
                Jpeg = AfJpeg(JoinedWidth, JoinedHeight),
            };
            await stage.ApplyStateAsync(ready, frame);
        }

        await AfPollAsync(client, stage);
        return (stage, root, ready);
    }

    private static void JoinedClick(WpdCaptureStageViewModel stage, double x, double y) =>
        stage.JoinedMoveCommand.Execute(new WpdJoinedAfClick(x, y));

    private static bool JoinedCanClick(WpdCaptureStageViewModel stage, double x = 10, double y = 10) =>
        stage.JoinedMoveCommand.CanExecute(new WpdJoinedAfClick(x, y));

    // An Agent without the part: the joined view keeps the Agent's own sentence and nothing is sent, whether the client has no such part at
    // all or answers the first read as unsupported (asked once, never again).
    private static async Task AfJoinedAgentWithoutItAsync()
    {
        var ready = AfAnswer("af-area-ready");

        var plain = new AfFake { Answer = ready };
        var (plainStage, plainRoot) = AfStage(plain, perCamera: false);
        try
        {
            for (var round = 0; round < 3; round++)
                await AfPollAsync(plain, plainStage);
            Check.Equal(ready.MergedHint, plainStage.MergedAfHint);
            Check.True(plainStage.IsMergedAfHintVisible, "The Agent's sentence for the joined picture stays.");
            Check.True(plainStage.JoinedAfLines.Count == 0 && plainStage.JoinedAfCameraRows.Count == 0, "No joined line is shown.");
            Check.False(JoinedCanClick(plainStage), "A client without the part takes no click on the joined picture.");
            Check.False(plainStage.JoinedFocusCommand.CanExecute(null), "A client without the part takes no second click.");
            JoinedClick(plainStage, 100, 50);
            plainStage.JoinedFocusCommand.Execute(null);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(plain.AfPresses.Count == 0 && plain.Calls.Count == 0, "Nothing is sent.");
        }
        finally
        {
            plainStage.Close();
            plainRoot.Delete(recursive: true);
        }

        var unsupported = new JoinedFake { Answer = null };
        var (stage, root) = AfStage(unsupported, perCamera: false);
        try
        {
            unsupported.CameraAnswer = ready;
            for (var round = 0; round < 3; round++)
                await AfPollAsync(unsupported, stage);
            Check.Equal(1, unsupported.JoinedReads);
            Check.Equal(ready.MergedHint, stage.MergedAfHint);
            Check.False(JoinedCanClick(stage), "An Agent that answers the read as unsupported takes no click.");
            JoinedClick(stage, 100, 50);
            stage.JoinedFocusCommand.Execute(null);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(unsupported.Moves.Count == 0 && unsupported.Focuses == 0 && unsupported.AfPresses.Count == 0 && unsupported.Calls.Count == 0,
                "Nothing is sent.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area-joined an Agent without it keeps its sentence and sends nothing");
    }

    // The lifecycle's client carries the part in every shape, as it carries the per-camera one: a read is passed through, a press counts as a
    // press, and a client without the part answers the read as unsupported and sends nothing on a press.
    private static async Task AfJoinedClientShapesAsync()
    {
        var ready = State("state-live-ready");
        var answer = JoinedAnswer(ready);
        var press = new WpdV3AfAreaJoinedPress
        {
            SeenFrame = answer.FrameNumber,
            SeenSerial = answer.PlacementSerial,
            FrameWidth = JoinedWidth,
            FrameHeight = JoinedHeight,
            X = 10,
            Y = 20,
        };

        var inner = new JoinedFake { Answer = answer };
        using (var process = new FakeProcess())
        {
            var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
            var talk = new WpdAgentTalkV3(_ => inner, new WpdAgentLifecycleOptions(), (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
            var client = talk.CreateClient(run, new UnusedTransport());
            run.Attach(client);
            Check.True(client is IWpdAfAreaJoinedClient, "The lifecycle's client has the joined AF frame part.");
            var joined = (IWpdAfAreaJoinedClient)client;

            var read = await joined.ReadAfAreaJoinedAsync();
            Check.True(inner.JoinedReads == 1 && read.Succeeded && ReferenceEquals(read.Value, answer), "The read reaches the client it wraps and comes back as it is.");
            Check.False(run.PressAttempted, "A read is not a press.");

            var moved = await joined.MoveJoinedAfAreaAsync(press);
            Check.True(moved.Succeeded && inner.Moves.Count == 1 && inner.Moves[0] == press, "The move reaches the client it wraps once, as it is.");
            Check.True(run.PressAttempted && !run.TryBeginEnding(), "A move counts as a press: an Agent that may have taken one is not ended by force.");
            var focused = await joined.FocusAfterJoinedMoveAsync();
            Check.True(focused.Succeeded && inner.Focuses == 1, "The AF request reaches the client it wraps once.");
        }

        var without = new FakeClient();
        using (var process = new FakeProcess())
        {
            var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
            var talk = new WpdAgentTalkV3(_ => without, new WpdAgentLifecycleOptions(), (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
            var client = talk.CreateClient(run, new UnusedTransport());
            run.Attach(client);
            var joined = (IWpdAfAreaJoinedClient)client;

            var read = await joined.ReadAfAreaJoinedAsync();
            Check.True(!read.Succeeded && read.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                "A client without the part answers the read as an Agent without it does.");
            Check.False(run.PressAttempted, "The refused read is not a press.");
            await Check.ThrowsAsync<InvalidOperationException>(() => joined.MoveJoinedAfAreaAsync(press));
            await Check.ThrowsAsync<InvalidOperationException>(() => joined.FocusAfterJoinedMoveAsync());
            Check.True(!run.PressAttempted && without.Calls.Count == 0, "A press on a client without the part sends nothing and counts as nothing.");
        }

        Console.WriteLine("  wpd-af-area-joined the lifecycle client carries the part in every shape");
    }

    // One click is one move, made from the answer that was on the screen and the picture that was clicked. Nothing else sends it: not a poll,
    // not a change of view, not a change of the screen's consent. A second click waits for the next state, as the per-camera click does.
    private static async Task AfJoinedFirstClickIsOneMoveAsync()
    {
        var client = new JoinedFake();
        var (stage, root, ready) = await JoinedStageAsync(client);
        try
        {
            for (var round = 0; round < 3; round++)
                await AfPollAsync(client, stage);
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            stage.SetScreenAllowsActions(false);
            stage.SetScreenAllowsActions(true);
            Check.True(client.Moves.Count == 0 && client.Focuses == 0 && client.Calls.Count == 0, "Polls, a change of view and of consent send nothing.");

            // The view change dropped the picture; the next state and frame bring it back.
            await JoinedPictureAsync(client, stage, ready);

            var answer = client.Answer!;
            Check.True(JoinedCanClick(stage, 320.5, 106.7), "A click is taken on the joined picture where the Agent allows it.");
            JoinedClick(stage, 320.5, 106.7);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(1, client.Moves.Count);
            var press = client.Moves[0];
            Check.True(press.SeenFrame == answer.FrameNumber && press.SeenSerial == ready.Placement.Serial &&
                       press.FrameWidth == JoinedWidth && press.FrameHeight == JoinedHeight && press.X == 320 && press.Y == 106,
                "The press names the frame of the Agent's answer, the placement and the size of the picture clicked, and the pixel that holds the point.");
            Check.True(client.Focuses == 0 && client.AfPresses.Count == 0 && client.Calls.Count == 0, "A first click sends the move and nothing else.");

            Check.False(JoinedCanClick(stage, 100, 100), "No second move before the Agent's next state.");
            JoinedClick(stage, 100, 100);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(1, client.Moves.Count);

            // Nothing is sent again by itself.
            for (var round = 0; round < 3; round++)
                await AfPollAsync(client, stage);
            Check.True(client.Moves.Count == 1 && client.Focuses == 0, "Nothing is sent again by itself.");

            // The next click is the next move; the last pixel and the first pixel are pixels.
            JoinedClick(stage, JoinedWidth - 0.1, JoinedHeight - 0.1);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.Moves.Count == 2 && client.Moves[1].X == JoinedWidth - 1 && client.Moves[1].Y == JoinedHeight - 1,
                "The last pixel of the picture is clicked.");
            await AfPollAsync(client, stage);
            JoinedClick(stage, 0, 0);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.Moves.Count == 3 && client.Moves[2].X == 0 && client.Moves[2].Y == 0, "The first pixel of the picture is clicked.");

            // A position that is not a pixel of the picture is no click.
            await AfPollAsync(client, stage);
            foreach (var (x, y) in new[] { (-1.0, 5.0), (5.0, -1.0), ((double)JoinedWidth, 5.0), (5.0, (double)JoinedHeight), (double.NaN, 5.0), (5.0, double.NegativeInfinity) })
                JoinedClick(stage, x, y);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(3, client.Moves.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area-joined a first click is one move");
    }

    // The picture and the Agent's answer meet again after a change of view dropped them.
    private static async Task JoinedPictureAsync(JoinedFake client, WpdCaptureStageViewModel stage, WpdV3StateResult ready)
    {
        var frame = new WpdV3CompositeFrameResult
        {
            FrameNumber = ready.Composite.FrameNumber,
            PlacementSerial = ready.Placement.Serial,
            Width = JoinedWidth,
            Height = JoinedHeight,
            SeamColumn = 100,
            Jpeg = AfJpeg(JoinedWidth, JoinedHeight),
        };
        await stage.ApplyStateAsync(ready, frame);
        await AfPollAsync(client, stage);
    }

    // The second click of a double click is one request for AF after the move, with no position and no second move; a third click sends nothing.
    private static async Task AfJoinedSecondClickIsOneFocusAsync()
    {
        var client = new JoinedFake();
        var (stage, root, ready) = await JoinedStageAsync(client);
        try
        {
            Check.False(stage.JoinedFocusCommand.CanExecute(null), "There is no second click before a first one.");
            stage.JoinedFocusCommand.Execute(null);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.Focuses == 0 && client.Moves.Count == 0, "A second click alone sends nothing.");

            JoinedClick(stage, 200, 100);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(1, client.Moves.Count);

            // The state of the first press has not been read again: the second click is taken all the same, once.
            Check.True(stage.JoinedFocusCommand.CanExecute(null), "The second click is taken before the next state is read.");
            stage.JoinedFocusCommand.Execute(null);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.Focuses == 1 && client.Moves.Count == 1, "The second click sends one AF request and no second move.");
            Check.True(client.Order.SequenceEqual(["move", "focus"]), "The AF request follows the move.");
            Check.True(client.AfPresses.Count == 0 && client.Calls.Count == 0, "Nothing else is sent.");

            // A third click, however many, sends nothing.
            Check.False(stage.JoinedFocusCommand.CanExecute(null), "A third click is not taken.");
            stage.JoinedFocusCommand.Execute(null);
            stage.JoinedFocusCommand.Execute(null);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.Focuses == 1 && client.Moves.Count == 1, "A third click sends nothing.");

            // Nothing is sent by a poll, and the AF request is not left over for the next move.
            for (var round = 0; round < 3; round++)
                await AfPollAsync(client, stage);
            Check.True(client.Focuses == 1 && client.Moves.Count == 1, "Nothing is sent again by itself.");
            stage.JoinedFocusCommand.Execute(null);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(1, client.Focuses);

            // The next double click is its own pair of presses.
            JoinedClick(stage, 220, 100);
            await System.Windows.Threading.Dispatcher.Yield();
            stage.JoinedFocusCommand.Execute(null);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.Moves.Count == 2 && client.Focuses == 2, "The next double click sends one move and one AF request.");
            Check.True(client.Order.SequenceEqual(["move", "focus", "move", "focus"]), "Each AF request follows its own move.");

            // A press of another kind between the move and the second click ends the pair: the second click is not the move's.
            await AfPollAsync(client, stage);
            JoinedClick(stage, 230, 100);
            await System.Windows.Threading.Dispatcher.Yield();
            await AfPollAsync(client, stage);
            Check.True(stage.LiveCommand.CanExecute(null), "The live control takes a press in the live state.");
            stage.LiveCommand.Execute(null);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(1, client.Calls.Count);
            Check.False(stage.JoinedFocusCommand.CanExecute(null), "A second click is not taken after a press of another kind.");
            stage.JoinedFocusCommand.Execute(null);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.Focuses == 2 && client.Moves.Count == 3, "No AF request follows a move that another press followed.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area-joined a second click is one AF request and a third sends nothing");
    }

    // The second click comes while the move still waits for the Agent. It queues behind it on the Agent lock, is not turned away by the busy
    // flag or the state of the first press, and is sent after the move's answer, once.
    private static async Task AfJoinedSecondClickWaitsForTheMoveAsync()
    {
        var gate = new TaskCompletionSource();
        var client = new JoinedFake { MoveGate = gate.Task };
        var (stage, root, _) = await JoinedStageAsync(client);
        try
        {
            JoinedClick(stage, 200, 100);
            Check.Equal(1, client.Moves.Count);
            Check.True(client.Focuses == 0, "The move is with the Agent and has not been answered.");
            Check.True(stage.JoinedFocusCommand.CanExecute(null), "The second click is taken while the move is under way.");
            stage.JoinedFocusCommand.Execute(null);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(0, client.Focuses);
            Check.False(stage.JoinedFocusCommand.CanExecute(null), "It is taken once.");

            gate.SetResult();
            for (var wait = 0; wait < 50 && client.Focuses == 0; wait++)
                await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.Moves.Count == 1 && client.Focuses == 1, "The AF request goes out after the answer to the move, once.");
            Check.True(client.Order.SequenceEqual(["move", "focus"]), "The order is the order of the Agent lock.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area-joined the second click waits behind the move");
    }

    // No AF request follows a move that did not happen: one the Agent refused, one whose answer did not come, one the Agent did not offer AF
    // for. The sentence of a refusal is the Agent's, and nothing is sent again.
    private static async Task AfJoinedNoFocusAfterAMoveThatDidNotHappenAsync()
    {
        var refused = new JoinedFake { MoveRefusal = JoinedPressRefusal("liveNotRunning", "sentence of the refusal") };
        var (refusedStage, refusedRoot, _) = await JoinedStageAsync(refused);
        try
        {
            JoinedClick(refusedStage, 200, 100);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(1, refused.Moves.Count);
            Check.Equal("sentence of the refusal", refusedStage.Notice);
            Check.False(refusedStage.JoinedFocusCommand.CanExecute(null), "A refused move leaves no second click.");
            refusedStage.JoinedFocusCommand.Execute(null);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(refused.Focuses == 0 && refused.Moves.Count == 1, "Nothing more is sent for a refused move.");
            await AfPollAsync(refused, refusedStage);
            Check.True(refused.Moves.Count == 1 && refused.Focuses == 0, "Nothing is sent again.");
            Check.True(JoinedCanClick(refusedStage), "The screen goes on after the refusal.");
        }
        finally
        {
            refusedStage.Close();
            refusedRoot.Delete(recursive: true);
        }

        var failing = new JoinedFake { MoveFailure = new IOException("The pipe was closed.") };
        var (failingStage, failingRoot, _) = await JoinedStageAsync(failing);
        try
        {
            JoinedClick(failingStage, 200, 100);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(1, failing.Moves.Count);
            Check.True(failingStage.Notice.Length > 0, "An answer that did not come is said.");
            Check.False(failingStage.JoinedFocusCommand.CanExecute(null), "A move without an answer leaves no second click.");
            failingStage.JoinedFocusCommand.Execute(null);
            failing.MoveFailure = null;
            await AfPollAsync(failing, failingStage);
            failingStage.JoinedFocusCommand.Execute(null);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(failing.Moves.Count == 1 && failing.Focuses == 0, "Nothing is sent again.");
        }
        finally
        {
            failingStage.Close();
            failingRoot.Delete(recursive: true);
        }

        var ready = State("state-live-ready");
        var noFocus = new JoinedFake { Answer = JoinedAnswer(ready, focusAllowed: false, focusReason: "reason AF is not offered") };
        var (noFocusStage, noFocusRoot, _) = await JoinedStageAsync(noFocus);
        try
        {
            Check.True(noFocusStage.JoinedAfLines.Contains("reason AF is not offered"), "The Agent's reason for no AF is shown as it came.");
            JoinedClick(noFocusStage, 200, 100);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(1, noFocus.Moves.Count);
            Check.False(noFocusStage.JoinedFocusCommand.CanExecute(null), "A second click is not taken where the Agent did not offer AF.");
            noFocusStage.JoinedFocusCommand.Execute(null);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(0, noFocus.Focuses);
        }
        finally
        {
            noFocusStage.Close();
            noFocusRoot.Delete(recursive: true);
        }

        // The refusal of the AF request itself is shown as the Agent said it, and the request is not sent again.
        var focusRefused = new JoinedFake { FocusRefusal = JoinedPressRefusal("focusUnavailable", "sentence of the AF refusal") };
        var (focusRefusedStage, focusRefusedRoot, _) = await JoinedStageAsync(focusRefused);
        try
        {
            JoinedClick(focusRefusedStage, 200, 100);
            await System.Windows.Threading.Dispatcher.Yield();
            focusRefusedStage.JoinedFocusCommand.Execute(null);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(focusRefused.Moves.Count == 1 && focusRefused.Focuses == 1, "One move and one AF request were sent.");
            Check.Equal("sentence of the AF refusal", focusRefusedStage.Notice);
            focusRefusedStage.JoinedFocusCommand.Execute(null);
            await AfPollAsync(focusRefused, focusRefusedStage);
            focusRefusedStage.JoinedFocusCommand.Execute(null);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(1, focusRefused.Focuses);
        }
        finally
        {
            focusRefusedStage.Close();
            focusRefusedRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area-joined no AF request follows a move that did not happen");
    }

    // A click is not sent where the Agent has not allowed it, without a picture, in the per-camera view, or while the screen does not act.
    private static async Task AfJoinedClickIsNotSentWhereTheAgentDoesNotAllowAsync()
    {
        var ready = State("state-live-ready");
        var closed = new JoinedFake { Answer = JoinedAnswer(ready, clickAllowed: false, clickReason: "reason a click is not taken") };
        var (stage, root, _) = await JoinedStageAsync(closed);
        try
        {
            Check.False(JoinedCanClick(stage), "A click that is not allowed is not taken.");
            JoinedClick(stage, 100, 100);
            Check.Equal(0, closed.Moves.Count);
            Check.Equal("reason a click is not taken", stage.JoinedAfClickReasonText);
            Check.True(stage.JoinedAfLines.Contains("reason a click is not taken"), "The reason is shown as the Agent said it.");

            closed.Answer = JoinedAnswer(ready);
            await AfPollAsync(closed, stage);
            Check.True(JoinedCanClick(stage, 100, 100), "Taken once the Agent allows it.");
            stage.SetScreenAllowsActions(false);
            Check.False(JoinedCanClick(stage, 100, 100), "Not taken while the screen does not allow actions.");
            JoinedClick(stage, 100, 100);
            Check.Equal(0, closed.Moves.Count);
            stage.SetScreenAllowsActions(true);

            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            await AfPollAsync(closed, stage);
            Check.False(JoinedCanClick(stage, 100, 100), "The per-camera view takes no click on the joined picture.");
            Check.True(stage.JoinedAfLines.Count == 0 && stage.JoinedAfCameraRows.Count == 0 && !stage.IsJoinedAfRequestedVisible,
                "The per-camera view shows nothing of the joined answer.");
            JoinedClick(stage, 100, 100);
            Check.Equal(0, closed.Moves.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        // No joined picture on screen: there is no pixel to make a press from.
        var noPicture = new JoinedFake();
        var (noPictureStage, noPictureRoot, _) = await JoinedStageAsync(noPicture, picture: false);
        try
        {
            Check.False(JoinedCanClick(noPictureStage, 100, 100), "Without a picture there is no click.");
            JoinedClick(noPictureStage, 100, 100);
            Check.Equal(0, noPicture.Moves.Count);
        }
        finally
        {
            noPictureStage.Close();
            noPictureRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area-joined a click that the Agent does not allow sends nothing");
    }

    // The rectangles and the sentences are the Agent's, as they came; the rectangles are drawn only on the picture the answer was made for
    // (the same size and the same placement). A click is taken whatever the size and the Agent judges it.
    private static async Task AfJoinedDrawsOnlyOnThePictureOfTheAnswerAsync()
    {
        var ready = State("state-live-ready");
        var client = new JoinedFake();
        var (stage, root, _) = await JoinedStageAsync(client);
        try
        {
            var answer = client.Answer!;
            Check.True(stage.IsJoinedAfRequestedVisible && stage.JoinedAfRequested == new WpdAfRectView(300, 100, 40, 30), "The requested rectangle is the Agent's requested one.");
            Check.True(stage.IsJoinedAfReported1Visible && stage.JoinedAfReported1 == new WpdAfRectView(310, 100, 40, 30), "The first rectangle is the first camera's.");
            Check.True(stage.IsJoinedAfReported2Visible && stage.JoinedAfReported2 == new WpdAfRectView(250, 101, 40, 30), "The second rectangle is the second camera's.");
            Check.True(stage.JoinedAfLines.SequenceEqual([answer.Line]), "The line is the Agent's and nothing is added to it.");
            Check.True(stage.JoinedAfCameraRows.Count == 2 &&
                       stage.JoinedAfCameraRows[0] == new WpdJoinedAfCameraRow("CAM-A", "line of the first camera", string.Empty) &&
                       stage.JoinedAfCameraRows[1] == new WpdJoinedAfCameraRow("CAM-B", string.Empty, "reason of the second camera"),
                "The sentences of each camera are the Agent's, with the camera's name.");
            Check.Equal(string.Empty, stage.MergedAfHint);

            // Another size than the picture: no rectangle; the click is still taken and carries the size of the picture that was clicked.
            client.Answer = JoinedAnswer(ready, width: JoinedWidth + 1);
            await AfPollAsync(client, stage);
            Check.True(!stage.IsJoinedAfRequestedVisible && !stage.IsJoinedAfReported1Visible && !stage.IsJoinedAfReported2Visible,
                "An answer of another size draws no rectangle.");
            Check.True(stage.JoinedAfLines.Count == 1, "The sentences are still shown.");
            Check.True(JoinedCanClick(stage, 100, 100), "An answer of another size still takes the click.");
            JoinedClick(stage, 100, 100);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.Moves.Count == 1 && client.Moves[0].FrameWidth == JoinedWidth && client.Moves[0].FrameHeight == JoinedHeight,
                "The press carries the size of the picture that was clicked.");

            // Another placement than the picture: no rectangle, and the press names the placement of the picture that was clicked.
            client.Answer = JoinedAnswer(ready, serial: ready.Placement.Serial + 1);
            await AfPollAsync(client, stage);
            Check.True(!stage.IsJoinedAfRequestedVisible && !stage.IsJoinedAfReported1Visible && !stage.IsJoinedAfReported2Visible,
                "An answer of another placement draws no rectangle.");
            JoinedClick(stage, 100, 100);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.Moves.Count == 2 && client.Moves[1].SeenSerial == ready.Placement.Serial,
                "The press names the placement of the picture that was clicked, not the answer's.");

            // The Agent's next answer is what is shown next; a rectangle it does not give is not drawn.
            var onlyOne = JoinedAnswer(ready) with { Requested = null };
            client.Answer = onlyOne with { Cameras = [onlyOne.Cameras[0] with { Reported = null }, onlyOne.Cameras[1]] };
            await AfPollAsync(client, stage);
            Check.True(!stage.IsJoinedAfRequestedVisible && !stage.IsJoinedAfReported1Visible && stage.IsJoinedAfReported2Visible,
                "A rectangle the Agent did not give is not drawn.");

            // Leaving the joined view leaves nothing on the screen.
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            Check.True(!stage.IsJoinedAfReported2Visible && stage.JoinedAfLines.Count == 0 && stage.JoinedAfCameraRows.Count == 0,
                "Leaving the joined view leaves no rectangle or sentence.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area-joined the rectangles are drawn only on the picture of the answer");
    }

    // The colour of each camera's frame copies the three values of the focus mark that the Agent gave with the frame: true is green, false is
    // red, null is grey. The names and help texts say the same in words, so the colour is not the only carrier. The window decides nothing:
    // a frame that is not drawn (the answer does not meet the picture, or the Agent gave no frame) carries no name.
    private static async Task AfJoinedFrameColoursFollowTheFocusMarkAsync()
    {
        var ready = State("state-live-ready");
        var client = new JoinedFake();
        var (stage, root, _) = await JoinedStageAsync(client);
        try
        {
            var marks = new (bool? Mark, string Stroke, string Word, string Colour)[]
            {
                (true, "#00E600", "あり", "緑"),
                (false, "#FF3C3C", "なし", "赤"),
                (null, "#A0A0A0", "読み取れません", "灰色"),
            };
            foreach (var first in marks)
            {
                foreach (var second in marks)
                {
                    client.Answer = JoinedAnswer(ready, firstMark: first.Mark, secondMark: second.Mark);
                    await AfPollAsync(client, stage);
                    Check.True(stage.IsJoinedAfReported1Visible && stage.IsJoinedAfReported2Visible, "Both frames are drawn.");
                    Check.Equal(first.Stroke, stage.JoinedAfReported1Stroke);
                    Check.Equal(second.Stroke, stage.JoinedAfReported2Stroke);
                    Check.Equal($"左のカメラの AF 枠（本体の合焦の印: {first.Word}）", stage.JoinedAfReported1Name);
                    Check.Equal($"右のカメラの AF 枠（本体の合焦の印: {second.Word}）", stage.JoinedAfReported2Name);
                    Check.True(!stage.JoinedAfReported1Name.Contains("CAM-", StringComparison.Ordinal) &&
                               !stage.JoinedAfReported2Name.Contains("CAM-", StringComparison.Ordinal), "A name says the side and never the camera's alias.");
                    Check.True(stage.JoinedAfReported1HelpText.StartsWith($"{first.Colour}の枠", StringComparison.Ordinal) &&
                               stage.JoinedAfReported2HelpText.StartsWith($"{second.Colour}の枠", StringComparison.Ordinal),
                        "The help text names the colour the mark gives.");
                }
            }

            // The same rectangle with the opposite mark changes the colour and nothing else: the frames stay where the Agent put them.
            client.Answer = JoinedAnswer(ready, firstMark: false, secondMark: true);
            await AfPollAsync(client, stage);
            Check.True(stage.JoinedAfReported1 == new WpdAfRectView(310, 100, 40, 30) && stage.JoinedAfReported2 == new WpdAfRectView(250, 101, 40, 30),
                "The mark moves no frame.");
            Check.Equal("#FF3C3C", stage.JoinedAfReported1Stroke);
            Check.Equal("#00E600", stage.JoinedAfReported2Stroke);

            // A frame that is not drawn carries no name, whatever the Agent said of its mark.
            var withMarks = JoinedAnswer(ready, firstMark: true, secondMark: true);
            client.Answer = withMarks with { Cameras = [withMarks.Cameras[0] with { Reported = null }, withMarks.Cameras[1]] };
            await AfPollAsync(client, stage);
            Check.True(!stage.IsJoinedAfReported1Visible && stage.JoinedAfReported1Name.Length == 0 && stage.JoinedAfReported1HelpText.Length == 0,
                "A camera without a frame has no name.");
            Check.True(stage.IsJoinedAfReported2Visible && stage.JoinedAfReported2Name.Length > 0, "The other camera keeps its own.");

            // An answer that does not meet the picture (another size, another placement) draws no frame and names none.
            foreach (var other in new[] { JoinedAnswer(ready, width: JoinedWidth + 1), JoinedAnswer(ready, serial: ready.Placement.Serial + 1) })
            {
                client.Answer = other;
                await AfPollAsync(client, stage);
                Check.True(!stage.IsJoinedAfReported1Visible && !stage.IsJoinedAfReported2Visible, "No frame is drawn.");
                Check.True(stage.JoinedAfReported1Name.Length == 0 && stage.JoinedAfReported2Name.Length == 0 &&
                           stage.JoinedAfReported1HelpText.Length == 0 && stage.JoinedAfReported2HelpText.Length == 0,
                    "No name is given to a frame that is not drawn.");
                Check.True(stage.JoinedAfReported1Stroke == "#A0A0A0" && stage.JoinedAfReported2Stroke == "#A0A0A0", "The colour of a frame that is not drawn is the grey.");
            }

            // The sentences carry no word about focus of their own: they are the Agent's, and the mark is named by the names above only.
            client.Answer = JoinedAnswer(ready, firstMark: true, secondMark: true);
            await AfPollAsync(client, stage);
            Check.True(stage.JoinedAfLines.SequenceEqual(["joined line of the Agent"]), "The screen adds no sentence of focus to the Agent's lines.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area-joined the frame colours copy the focus mark");
    }

    private static string JoinedColourText(string hex) => ((System.Windows.Media.Color)System.Windows.Media.ColorConverter.ConvertFromString(hex)).ToString();

    private static string? JoinedStrokeText(System.Windows.Shapes.Shape shape) =>
        shape.Stroke is System.Windows.Media.SolidColorBrush brush ? brush.Color.ToString() : null;

    // The per-camera click is what it was: one press for one click on a camera's own picture, taken in the per-camera view only. An Agent that
    // has the joined part gets no joined press from it, and the joined click gives no per-camera press.
    private static async Task AfJoinedPerCameraClickIsUnchangedAsync()
    {
        var client = new JoinedFake();
        var (stage, root, ready) = await JoinedStageAsync(client);
        try
        {
            Check.False(AfCanClick(stage, "CAM-A", 100, 100), "The per-camera click is not taken on the joined picture.");
            AfClick(stage, "CAM-A", 100, 100);
            JoinedClick(stage, 100, 100);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.AfPresses.Count == 0 && client.Moves.Count == 1, "The joined click gives a joined move and no per-camera press.");

            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            for (var round = 0; round < 2; round++)
                await AfPollAsync(client, stage);
            Check.False(JoinedCanClick(stage, 100, 100), "The joined click is not taken on the per-camera pictures.");
            Check.True(AfCanClick(stage, "CAM-A", 320.5, 212.7), "The per-camera click is taken where it was.");
            AfClick(stage, "CAM-A", 320.5, 212.7);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.AfPresses.Count == 1 && client.AfPresses[0].CameraAlias == "CAM-A" && client.AfPresses[0].X == 320 && client.AfPresses[0].Y == 212,
                "One click on a camera's own picture is one per-camera press.");
            Check.True(client.Moves.Count == 1 && client.Focuses == 0, "It sends no joined press.");
            Check.False(stage.JoinedFocusCommand.CanExecute(null), "A per-camera press leaves no second click.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area-joined the per-camera click is unchanged");
    }

    // The window: the joined picture takes the left button press and the frames are drawn over it without taking a click. The count of the
    // press says which step it is (1 moves, 2 asks for AF, 3 and more send nothing).
    private static async Task AfJoinedWindowAsync()
    {
        var client = new JoinedFake { FrameFor = AfFrames() };
        client.CameraAnswer = AfAnswer("af-area-ready");
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-af-joined-window-");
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

            var ready = State("state-live-ready");
            client.Answer = JoinedAnswer(ready);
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
            window.UpdateLayout();

            var grids = VisualDescendants<Grid>(window)
                .Where(grid => AutomationProperties.GetAutomationId(grid) == "WpdJoinedPicture" && grid.IsVisible).ToArray();
            Check.Equal(1, grids.Length);
            var picture = grids[0];
            Check.True(picture.Width == JoinedWidth && picture.Height == JoinedHeight, "The grid is the size of the joined JPEG, in pixels.");
            Check.True(ReferenceEquals(picture.DataContext, stage), "The grid is bound to the stage.");
            Check.True(VisualDescendants<Viewbox>(window).Any(viewbox => viewbox.Child == picture), "The grid is scaled by a viewbox.");
            var canvases = VisualDescendants<Canvas>(picture).ToArray();
            Check.True(canvases.Length == 1 && !canvases[0].IsHitTestVisible && canvases[0].Children.Count == 3,
                "The frames are three rectangles on one canvas that takes no click.");
            Check.True(VisualDescendants<System.Windows.Shapes.Rectangle>(canvases[0]).All(rectangle => !rectangle.IsHitTestVisible),
                "No rectangle takes a click.");

            // The frames of the cameras take the colour the stage gives from the focus mark (the default answer: true, then false), and the
            // place that was asked for is white and dotted whatever the mark says.
            var rectangles = canvases[0].Children.OfType<System.Windows.Shapes.Rectangle>().ToArray();
            Check.Equal(3, rectangles.Length);
            Check.True(JoinedStrokeText(rectangles[0]) == JoinedColourText("#00E600") && JoinedStrokeText(rectangles[1]) == JoinedColourText("#FF3C3C"),
                "The frames are green for a mark and red for none.");
            Check.True(rectangles.Take(2).All(rectangle => rectangle.StrokeThickness == 2 && rectangle.StrokeDashArray is null or { Count: 0 }),
                "The frames of the cameras stay solid, 2 pixels wide.");
            Check.True(AutomationProperties.GetName(rectangles[0]) == stage.JoinedAfReported1Name && stage.JoinedAfReported1Name.Length > 0 &&
                       AutomationProperties.GetName(rectangles[1]) == stage.JoinedAfReported2Name && stage.JoinedAfReported2Name.Length > 0 &&
                       AutomationProperties.GetHelpText(rectangles[0]) == stage.JoinedAfReported1HelpText &&
                       AutomationProperties.GetHelpText(rectangles[1]) == stage.JoinedAfReported2HelpText,
                "The frames carry the names and help texts that say the mark in words.");
            Check.True(JoinedStrokeText(rectangles[2]) == JoinedColourText("#FFFFFF") && rectangles[2].StrokeThickness == 2 &&
                       rectangles[2].StrokeDashArray is { Count: > 0 },
                "The place that was asked for is a white dotted frame, 2 pixels wide.");
            Check.Equal(WpdJoinedAfFrameLook.RequestedName, AutomationProperties.GetName(rectangles[2]));

            client.Answer = JoinedAnswer(ready, firstMark: null, secondMark: true);
            await AfPollAsync(client, stage);
            window.UpdateLayout();
            Check.True(JoinedStrokeText(rectangles[0]) == JoinedColourText("#A0A0A0") && JoinedStrokeText(rectangles[1]) == JoinedColourText("#00E600") &&
                       JoinedStrokeText(rectangles[2]) == JoinedColourText("#FFFFFF"),
                "The colours follow the next answer: grey for no readable mark, green for a mark, and the white one stays.");
            client.Answer = JoinedAnswer(ready);
            await AfPollAsync(client, stage);

            MouseButtonEventArgs Press(int count, MouseButton button = MouseButton.Left)
            {
                var press = new MouseButtonEventArgs(Mouse.PrimaryDevice, Environment.TickCount, button)
                {
                    RoutedEvent = UIElement.MouseLeftButtonDownEvent,
                    Source = picture,
                };
                // The count is set by the system for a real press; a synthetic one needs the reflection that reaches its setter.
                typeof(MouseButtonEventArgs).GetProperty(nameof(MouseButtonEventArgs.ClickCount))!.GetSetMethod(nonPublic: true)!
                    .Invoke(press, [count]);
                return press;
            }

            // The first press of the left button is the move; where the window's position is outside the picture, it sends nothing. So the
            // move is made through the command, and the counts that follow are raised on the grid.
            JoinedClick(stage, 200, 100);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.Moves.Count == 1 && client.Focuses == 0, "The move was sent.");

            picture.RaiseEvent(Press(3));
            picture.RaiseEvent(Press(4));
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.Focuses == 0 && client.Moves.Count == 1, "A third or later press sends nothing.");

            picture.RaiseEvent(Press(2, MouseButton.Right));
            await System.Windows.Threading.Dispatcher.Yield();
            Check.Equal(0, client.Focuses);

            picture.RaiseEvent(Press(2));
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.Focuses == 1 && client.Moves.Count == 1, "The second press of a double click asks for AF once, with no second move.");
            picture.RaiseEvent(Press(2));
            picture.RaiseEvent(Press(3));
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(client.Focuses == 1 && client.Moves.Count == 1, "Nothing is sent again.");
        }
        finally
        {
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-af-area-joined the window forwards the count of the press");
    }

    // The sources say it as well: the presses are made in one place each, there is no timer, no entry other than a person's click, the grid of
    // the joined picture takes only the press of the left button, and the camera's own picture keeps its single press.
    private static void AfJoinedSources()
    {
        var stageSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdCaptureStageViewModel.cs"));
        var paneSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdLivePaneViewModel.cs"));
        var windowSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml.cs"));
        var markup = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"));

        Check.Equal(1, stageSource.Split("MoveJoinedAfAreaAsync(").Length - 1);
        Check.Equal(1, stageSource.Split("FocusAfterJoinedMoveAsync(").Length - 1);
        Check.Equal(0, paneSource.Split("MoveJoinedAfAreaAsync(").Length - 1);
        Check.Equal(0, windowSource.Split("MoveJoinedAfAreaAsync(").Length - 1);
        Check.Equal(0, windowSource.Split("FocusAfterJoinedMoveAsync(").Length - 1);
        Check.Equal(1, windowSource.Split("JoinedMoveCommand.Execute(").Length - 1);
        Check.Equal(1, windowSource.Split("JoinedFocusCommand.Execute(").Length - 1);

        // No timer sends or retries a joined press: the stage and the pane hold none, and the window's one timer is the one of the lifetime monitor.
        Check.False(stageSource.Contains("DispatcherTimer", StringComparison.Ordinal), "The stage holds no timer that could send or retry a joined press.");
        const string JoinedSectionStart = "// ---- the AF frames of both cameras from the joined picture";
        var sectionStart = stageSource.IndexOf(JoinedSectionStart, StringComparison.Ordinal);
        var sectionEnd = stageSource.IndexOf("public ICommand CaptureCommand", StringComparison.Ordinal);
        Check.True(sectionStart >= 0 && sectionEnd > sectionStart, "The joined section of the stage is found.");
        var joinedSection = stageSource[sectionStart..sectionEnd];
        Check.False(joinedSection.Contains("Task.Delay", StringComparison.Ordinal) || joinedSection.Contains("_delay", StringComparison.Ordinal),
            "The joined section of the stage waits for nothing.");
        Check.Equal(1, windowSource.Split("new DispatcherTimer(").Length - 1);
        Check.Equal(1, windowSource.Split(".Tick +=").Length - 1);

        // The handler takes the left button and the counts 1 and 2 only; the activating click is eaten over the joined picture as over the others.
        const string HandlerStart = "private void OnWpdJoinedPictureMouseLeftButtonDown(";
        var handlerStart = windowSource.IndexOf(HandlerStart, StringComparison.Ordinal);
        Check.True(handlerStart >= 0, "The handler of the joined picture is found.");
        var handlerEnd = windowSource.IndexOf("\n    }", handlerStart, StringComparison.Ordinal);
        var handler = windowSource[handlerStart..handlerEnd];
        Check.True(handler.Contains("ChangedButton != MouseButton.Left", StringComparison.Ordinal) &&
                   handler.Contains("ClickCount is not (1 or 2)", StringComparison.Ordinal) &&
                   handler.Contains("ClickCount == 1", StringComparison.Ordinal), "The handler takes the first two presses of the left button.");
        Check.False(handler.Contains("DispatcherTimer", StringComparison.Ordinal) || handler.Contains("Task.", StringComparison.Ordinal),
            "The handler waits for nothing and starts nothing.");
        Check.True(windowSource.Contains("\"WpdJoinedPicture\"", StringComparison.Ordinal), "The activating click is eaten over the joined picture.");

        Check.True(markup.Contains("MouseLeftButtonDown=\"OnWpdJoinedPictureMouseLeftButtonDown\"", StringComparison.Ordinal),
            "The grid of the joined picture takes the left button press.");
        Check.False(markup.Contains("MouseLeftButtonUp=\"OnWpdJoined", StringComparison.Ordinal) ||
                    markup.Contains("MouseDoubleClick=\"OnWpdJoined", StringComparison.Ordinal) ||
                    markup.Contains("MouseRightButtonDown=\"OnWpdJoined", StringComparison.Ordinal),
            "Only the press of the left button sends from the joined picture: not a release, a double click or the right button.");
        Check.Equal(1, markup.Split("OnWpdJoinedPictureMouseLeftButtonDown").Length - 1);

        // The colour of a camera's frame is bound to the stage's field, not written into the markup, and the stage only copies the mark: the
        // look is one table of three values, and the stage holds no sentence of its own that says a camera is in focus.
        Check.True(markup.Contains("Stroke=\"{Binding JoinedAfReported1Stroke}\"", StringComparison.Ordinal) &&
                   markup.Contains("Stroke=\"{Binding JoinedAfReported2Stroke}\"", StringComparison.Ordinal),
            "The frames of the cameras take their colour from the stage.");
        Check.True(markup.Contains("Stroke=\"#FFFFFF\" StrokeThickness=\"2\" StrokeDashArray=\"3 3\"", StringComparison.Ordinal),
            "The place that was asked for is a white dotted frame.");
        Check.False(stageSource.Contains("FocusMark ==", StringComparison.Ordinal) || stageSource.Contains("FocusMark is", StringComparison.Ordinal),
            "The stage does not judge the mark.");
        Check.False(stageSource.Contains("合焦", StringComparison.Ordinal), "The stage says nothing of focus in its own words.");

        // The camera's own picture keeps its single press: the double click of the joined picture is read from the count of the press, so no
        // double click event is bound anywhere for the AF area.
        Check.Equal(1, markup.Split("MouseLeftButtonDown=\"OnWpdAfPictureMouseLeftButtonDown\"").Length - 1);
        Check.False(markup.Contains("MouseDoubleClick=\"OnWpdAf", StringComparison.Ordinal), "The camera's own picture takes no double click.");
        Check.True(windowSource.Contains("eventArgs.ClickCount != 1", StringComparison.Ordinal), "The camera's own picture takes the first press only.");

        // No entry for an agent: the joined press is made from a click only; nothing reads the command line, the environment or a file for it.
        foreach (var word in new[] { "GetCommandLineArgs", "GetEnvironmentVariable", "Process.Start", "SendInput", "PostMessage", "UIAutomation" })
        {
            Check.False(stageSource.Contains(word, StringComparison.Ordinal), $"The stage has no entry for an agent ('{word}').");
        }

        Console.WriteLine("  wpd-af-area-joined the sources hold one press each, no timer and no entry for an agent");
    }
}
