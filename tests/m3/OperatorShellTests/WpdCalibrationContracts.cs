using System.IO;
using System.Security.Cryptography;
using System.Text.Json;
using System.Windows.Media;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>
/// The calibration screen of the stage 4 session, with no camera: a fake client records what is pressed, and the
/// states are the samples of the agreement (every state sample, found by listing the sample folder, so a sample added
/// later is covered). Every press here is made by the test as the stand-in of a person's click on a command, which is
/// the only thing allowed to send one (the fake client is the camera-free input).
/// </summary>
internal static class WpdCalibrationContracts
{
    private static readonly string Directory4 = Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v4");

    internal static async Task RunAsync()
    {
        StateIsCopiedAndNothingIsDecided();
        NothingIsSentWithoutStageFourScreenConsentAndAnEnabledChoice();
        await EachPressIsSentOnceWithTheTokensOfTheScreenAsync();
        await ARefusedOrBrokenPressIsReportedAndNeverSentAgainAsync();
        await AStateThatChangedWhileWaitingIsNotPressedAgainstAsync();
        await PicturesAreOpenedOnlyAfterTheDigestAndLengthMatchAsync();
        await TheShutdownWaitsWhileTheAgentWorksAsync();
        ChoicesAreKeptWhileTheAgentOffersTheSame();
        TheSourceSendsOnlyInTheFiveCommandsAndHoldsNoSentence();
    }

    // ---- samples and fakes --------------------------------------------------------------------------------

    private static IEnumerable<(string Name, WpdV4StateResult State)> States()
    {
        var requestId = JsonDocument.Parse(File.ReadAllText(Path.Combine(Directory4, "state.request.json")))
            .RootElement.GetProperty("requestId").GetString()!;
        foreach (var file in System.IO.Directory.GetFiles(Directory4, "state*.response.json").Order(StringComparer.Ordinal))
        {
            var reply = WpdCameraAgentProtocolV4Codec.DeserializeStateResponse(File.ReadAllText(file), requestId, ["CAM-A", "CAM-B"]);
            Check.True(reply.Succeeded, $"{Path.GetFileName(file)}: the state sample is read.");
            yield return (Path.GetFileName(file), reply.Value!);
        }
    }

    private sealed record Call(string Press, int? FlowSerial, int? OutcomeId, WpdV4Shot? Shot, WpdV4Decision? Decision);

    private sealed class FakeClient : IWpdCameraAgentClientV4
    {
        public List<Call> Calls { get; } = [];
        public Func<Task<WpdV4Reply<WpdV4PressResult>>>? Behavior { get; set; }
        public Task? Gate { get; set; }
        public WpdV4HelloResult? AcceptedHello { get; set; }
        public Queue<WpdV4StateResult> States { get; } = new();
        public IReadOnlyList<string> RegisteredAliases => [];
        public bool IsDistrusted => false;
        public bool IsVersionMismatch => false;

        private async Task<WpdV4Reply<WpdV4PressResult>> Record(Call call, WpdV4Press press)
        {
            Calls.Add(call);
            if (Gate is not null)
            {
                await Gate;
            }

            return Behavior is { } behavior
                ? await behavior()
                : WpdV4Reply<WpdV4PressResult>.Accepted(new WpdV4PressResult { Press = press, PressId = "test-press" });
        }

        public Task<WpdV4Reply<WpdV4PressResult>> RecalibrationOpenAsync(CancellationToken cancellationToken = default) =>
            Record(new("Open", null, null, null, null), WpdV4Press.RecalibrationOpen);

        public Task<WpdV4Reply<WpdV4PressResult>> RecalibrationShootAsync(WpdV4Shot shot, int seenFlowSerial, CancellationToken cancellationToken = default) =>
            Record(new("Shoot", seenFlowSerial, null, shot, null), WpdV4Press.RecalibrationShoot);

        public Task<WpdV4Reply<WpdV4PressResult>> RecalibrationAbortAsync(int seenFlowSerial, CancellationToken cancellationToken = default) =>
            Record(new("Abort", seenFlowSerial, null, null, null), WpdV4Press.RecalibrationAbort);

        public Task<WpdV4Reply<WpdV4PressResult>> RecalibrationDecideAsync(WpdV4Decision decision, int seenFlowSerial, int seenOutcomeId,
            CancellationToken cancellationToken = default) =>
            Record(new("Decide", seenFlowSerial, seenOutcomeId, null, decision), WpdV4Press.RecalibrationDecide);

        public Task<WpdV4Reply<WpdV4PressResult>> RecalibrationLeaveAsync(int seenFlowSerial, CancellationToken cancellationToken = default) =>
            Record(new("Leave", seenFlowSerial, null, null, null), WpdV4Press.RecalibrationLeave);

        public Task<WpdV4Reply<WpdV4HelloResult>> HelloAsync(CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV4Reply<WpdV4StateResult>> GetStateAsync(CancellationToken cancellationToken = default) =>
            States.Count > 0 ? Task.FromResult(WpdV4Reply<WpdV4StateResult>.Accepted(States.Dequeue())) : throw new IOException("No state is queued.");
        public Task<WpdV4Reply<WpdV4PressResult>> PressAsync(WpdV4Press press, CancellationToken cancellationToken = default) =>
            Record(new(press.ToString(), null, null, null, null), press);
        public Task<WpdV4Reply<WpdV4PressResult>> StepPositionAsync(string cameraAlias, WpdV4StepDirection direction, WpdV4StepSize size,
            int seenSerial, CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV4Reply<WpdV4PressResult>> CapturePairAsync(int seenSerial, CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV4Reply<WpdV4PressResult>> ReturnToAutomaticAsync(int seenSerial, CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV4Reply<WpdV4PressResult>> ReleaseCameraHoldAsync(int seenHoldSerial, CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV4Reply<WpdV4PressResult>> ApproveCaptureSettingsAsync(int seenSettingsSerial, CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV4Reply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV4Reply<WpdV4CompositeFrameResult>> GetCompositeFrameAsync(CancellationToken cancellationToken = default) => throw new NotSupportedException();
    }

    private static WpdCalibrationViewModel NewView(FakeClient client, Func<bool> screenAllows, SemaphoreSlim? io = null,
        string? localAppData = null, Func<byte[], WpdCalibrationPicture?>? decoder = null) =>
        new(() => client, io ?? new SemaphoreSlim(1, 1), screenAllows,
            new WpdCalibrationImageFiles(localAppData ?? Path.GetTempPath()), decoder);

    // The five commands and the parameter that stands for each choice of the Agent.
    private static (System.Windows.Input.ICommand Command, object? Parameter) CommandOf(WpdCalibrationViewModel view, WpdV4CalibrationAction action) =>
        action switch
        {
            WpdV4CalibrationAction.Open => (view.OpenCommand, null),
            WpdV4CalibrationAction.ShootMat => (view.ShootCommand, WpdV4Shot.Mat),
            WpdV4CalibrationAction.ShootDrawing => (view.ShootCommand, WpdV4Shot.Drawing),
            WpdV4CalibrationAction.Abort => (view.AbortCommand, null),
            WpdV4CalibrationAction.Use => (view.DecideCommand, WpdV4Decision.Use),
            WpdV4CalibrationAction.UseUnchecked => (view.DecideCommand, WpdV4Decision.UseUnchecked),
            WpdV4CalibrationAction.Retake => (view.DecideCommand, WpdV4Decision.Retake),
            WpdV4CalibrationAction.Quit => (view.DecideCommand, WpdV4Decision.Quit),
            _ => (view.LeaveCommand, null),
        };

    private static void Press(System.Windows.Input.ICommand command, object? parameter)
    {
        // The commands finish at once with the fake client that answers at once; a person's click is this call.
        command.Execute(parameter);
    }

    // ---- what the screen shows -----------------------------------------------------------------------------

    private static void StateIsCopiedAndNothingIsDecided()
    {
        var checkedStates = 0;
        foreach (var (name, state) in States())
        {
            var view = NewView(new FakeClient(), () => true);
            view.Update(4, state);
            var flow = state.Calibration;
            Check.Equal(flow.Choices.Any(choice => choice.Action == WpdV4CalibrationAction.Open), view.IsOffered);
            Check.Equal(flow.Phase != WpdV4CalibrationPhase.Idle, view.IsActive);
            Check.Equal(flow.Choices.Any(choice => choice.Action == WpdV4CalibrationAction.Open), view.OpenChoice is not null);
            Check.Equal((flow.Suggest?.Rows.Count ?? 0) > 0, view.HasSuggest);
            Check.Equal(flow.Busy, view.Busy);
            Check.True(view.EntryRows.SequenceEqual(flow.EntryRows), $"{name}: the entry rows are the Agent's.");
            Check.True(view.Rows.SequenceEqual(flow.Rows), $"{name}: the rows are the Agent's.");
            Check.True(view.InForceRows.SequenceEqual(flow.InForce.Rows), $"{name}: the rows of the calibration in force are the Agent's.");
            Check.True(view.SuggestRows.SequenceEqual(flow.Suggest?.Rows ?? []), $"{name}: the recommendation rows are the Agent's.");
            Check.True((flow.InForce.Chip.Length > 0 ? flow.InForce.Chip : null) == view.Chip, $"{name}: the mark is the Agent's words, set only when it gave some.");

            Check.Equal(flow.Choices.Count, view.Choices.Count);
            for (var index = 0; index < flow.Choices.Count; index++)
            {
                var offered = flow.Choices[index];
                var shown = view.Choices[index];
                Check.Equal(offered.Action, shown.Action);
                Check.Equal(offered.Label, shown.Label);
                Check.Equal(offered.Enabled, shown.Enabled);
                Check.Equal(offered.Reason, shown.Reason);
                Check.Equal(offered.Safe, shown.IsSafe);
                Check.Equal(offered.Reason.Length > 0, shown.HasReason);
                var (command, parameter) = CommandOf(view, offered.Action);
                Check.True(ReferenceEquals(command, shown.Command) && Equals(parameter, shown.CommandParameter),
                    $"{name}: the choice {offered.Action} presses its own command.");
            }

            Check.True(flow.Outcome?.SeamColumns?.NewPx == (view.NewSeamX is { } x ? (int?)x : null), $"{name}: the seam column is the Agent's.");
            Check.True(flow.Outcome?.SeamColumns?.PreviousPx == (view.PreviousSeamX is { } p ? (int?)p : null), $"{name}: the earlier seam column is the Agent's.");
            Check.True(view.SampleImage is null && view.SeamCropsImage is null,
                $"{name}: no picture is shown before its file is read and checked.");

            // An Agent that is not of stage 4, and no state, show nothing of the calibration.
            foreach (int? stage in new int?[] { null, 0, 1, 2, 3, 5 })
            {
                view.Update(stage, state);
                Check.False(view.IsOffered || view.IsActive || view.Busy, $"{name}: stage {stage} offers no calibration.");
                Check.True(view.Choices.Count == 0 && view.Rows.Count == 0 && view.EntryRows.Count == 0 && view.Chip is null,
                    $"{name}: stage {stage} shows no row of the calibration.");
            }

            view.Update(4, null);
            Check.True(!view.IsOffered && view.Choices.Count == 0, "No state shows nothing.");
            checkedStates++;
        }

        Check.True(checkedStates >= 10, "The sample set holds the states of the calibration.");
        Console.WriteLine($"  wpd-calibration-screen {checkedStates} states copied");
    }

    private static void NothingIsSentWithoutStageFourScreenConsentAndAnEnabledChoice()
    {
        var presses = 0;
        foreach (var (name, state) in States())
        {
            foreach (var action in Enum.GetValues<WpdV4CalibrationAction>())
            {
                var client = new FakeClient();
                var allowed = true;
                var view = NewView(client, () => allowed);
                var (command, parameter) = CommandOf(view, action);
                var offeredAndEnabled = state.Calibration.Choices.Any(choice => choice.Action == action && choice.Enabled);

                view.Update(4, state);
                Check.Equal(offeredAndEnabled, command.CanExecute(parameter));

                allowed = false;
                view.NotifyScreenChanged();
                Check.False(command.CanExecute(parameter), $"{name}: the screen does not allow {action}.");
                Press(command, parameter);
                allowed = true;

                foreach (int? stage in new int?[] { null, 3, 5 })
                {
                    view.Update(stage, state);
                    Check.False(command.CanExecute(parameter), $"{name}: an Agent of stage {stage} cannot be pressed.");
                    Press(command, parameter);
                }

                view.Update(4, null);
                Check.False(command.CanExecute(parameter), "No state, no press.");
                Press(command, parameter);
                Check.Equal(0, client.Calls.Count);
                presses++;
            }
        }

        // A parameter that is not the one of the command is not a press.
        var one = NewView(new FakeClient(), () => true);
        one.Update(4, States().First(item => item.State.Calibration.Choices.Any(choice => choice.Enabled)).State);
        Check.False(one.ShootCommand.CanExecute(WpdV4Decision.Use), "A shot command takes a shot.");
        Check.False(one.DecideCommand.CanExecute(WpdV4Shot.Mat), "A decision command takes a decision.");
        Check.False(one.DecideCommand.CanExecute(null), "A decision command takes a decision.");
        Console.WriteLine($"  wpd-calibration-screen {presses} combinations sent nothing");
    }

    // ---- what a press sends ------------------------------------------------------------------------------

    private static async Task EachPressIsSentOnceWithTheTokensOfTheScreenAsync()
    {
        var sent = 0;
        foreach (var (name, state) in States())
        {
            foreach (var choice in state.Calibration.Choices.Where(choice => choice.Enabled))
            {
                var client = new FakeClient();
                var view = NewView(client, () => true);
                view.Update(4, state);
                var (command, parameter) = CommandOf(view, choice.Action);
                Check.Equal(0, client.Calls.Count);
                await Task.Yield();
                Check.Equal(0, client.Calls.Count);

                Press(command, parameter);
                Check.Equal(1, client.Calls.Count);
                var call = client.Calls.Single();
                var flow = state.Calibration;
                var expected = choice.Action switch
                {
                    WpdV4CalibrationAction.Open => new Call("Open", null, null, null, null),
                    WpdV4CalibrationAction.ShootMat => new Call("Shoot", flow.FlowSerial, null, WpdV4Shot.Mat, null),
                    WpdV4CalibrationAction.ShootDrawing => new Call("Shoot", flow.FlowSerial, null, WpdV4Shot.Drawing, null),
                    WpdV4CalibrationAction.Abort => new Call("Abort", flow.FlowSerial, null, null, null),
                    WpdV4CalibrationAction.Use => new Call("Decide", flow.FlowSerial, flow.Outcome!.OutcomeId, null, WpdV4Decision.Use),
                    WpdV4CalibrationAction.UseUnchecked => new Call("Decide", flow.FlowSerial, flow.Outcome!.OutcomeId, null, WpdV4Decision.UseUnchecked),
                    WpdV4CalibrationAction.Retake => new Call("Decide", flow.FlowSerial, flow.Outcome!.OutcomeId, null, WpdV4Decision.Retake),
                    WpdV4CalibrationAction.Quit => new Call("Decide", flow.FlowSerial, flow.Outcome!.OutcomeId, null, WpdV4Decision.Quit),
                    _ => new Call("Leave", flow.FlowSerial, null, null, null),
                };
                Check.Equal(expected, call);

                // Once: neither the same click again nor any other button works until a newer state is read.
                Check.False(command.CanExecute(parameter), $"{name}: the same press waits for a newer state.");
                Press(command, parameter);
                foreach (var other in flow.Choices)
                {
                    var (otherCommand, otherParameter) = CommandOf(view, other.Action);
                    Check.False(otherCommand.CanExecute(otherParameter), $"{name}: nothing else is pressed against the same state.");
                    Press(otherCommand, otherParameter);
                }

                Check.Equal(1, client.Calls.Count);

                // The next state that is read (a new object) ends the wait; the press is still not sent by itself.
                view.Update(4, state with { });
                Check.Equal(1, client.Calls.Count);
                Check.True(command.CanExecute(parameter), $"{name}: a newer state lets the person press again.");
                sent++;
            }
        }

        Check.True(sent >= 10, "Every kind of press was made.");
        Console.WriteLine($"  wpd-calibration-screen {sent} presses sent once each");
    }

    private static async Task ARefusedOrBrokenPressIsReportedAndNeverSentAgainAsync()
    {
        var state = States().First(item => item.State.Calibration.Choices.Any(choice => choice.Enabled)).State;
        var action = state.Calibration.Choices.First(choice => choice.Enabled).Action;

        async Task<(WpdCalibrationPressProblem? Problem, WpdV4Refusal? Refusal, int Calls)> Run(Func<Task<WpdV4Reply<WpdV4PressResult>>> behavior)
        {
            var client = new FakeClient { Behavior = behavior };
            var view = NewView(client, () => true);
            WpdCalibrationPressProblem? problem = null;
            WpdV4Refusal? reported = null;
            view.ProblemReported = (kind, refusal) =>
            {
                problem = kind;
                reported = refusal;
                return Task.CompletedTask;
            };
            view.Update(4, state);
            var (command, parameter) = CommandOf(view, action);
            Press(command, parameter);
            Press(command, parameter);
            Press(command, parameter);
            await Task.Yield();
            return (problem, reported, client.Calls.Count);
        }

        var refusal = new WpdV4Refusal { ResultCode = "PressNotAllowed", Detail = "not now", Code = "busy", Text = "the Agent's own sentence" };
        var refused = await Run(() => Task.FromResult(WpdV4Reply<WpdV4PressResult>.Refused(refusal)));
        Check.Equal(WpdCalibrationPressProblem.Refused, refused.Problem!.Value);
        Check.Equal("the Agent's own sentence", refused.Refusal!.Text!);
        Check.Equal(1, refused.Calls);

        var timeout = await Run(() => throw new TimeoutException());
        Check.Equal(WpdCalibrationPressProblem.Unconfirmed, timeout.Problem!.Value);
        Check.Equal(1, timeout.Calls);

        var io = await Run(() => throw new IOException());
        Check.Equal(WpdCalibrationPressProblem.Unconfirmed, io.Problem!.Value);
        Check.Equal(1, io.Calls);

        var broken = await Run(() => throw new HardwareProtocolViolationException("InvalidPayload", "broken"));
        Check.Equal(WpdCalibrationPressProblem.AgreementBroken, broken.Problem!.Value);
        Check.Equal(1, broken.Calls);

        var succeeded = await Run(() => Task.FromResult(WpdV4Reply<WpdV4PressResult>.Accepted(
            new WpdV4PressResult { Press = WpdV4Press.RecalibrationOpen, PressId = "test-press" })));
        Check.True(succeeded.Problem is null && succeeded.Calls == 1, "A press that went through reports nothing and is sent once.");
    }

    // A press that waits for the one line to the Agent is sent only if the screen still shows the same flow and the
    // Agent still offers the choice when its turn comes.
    private static async Task AStateThatChangedWhileWaitingIsNotPressedAgainstAsync()
    {
        var shown = States().First(item => item.State.Calibration.Choices.Any(choice => choice.Enabled)).State;
        var action = shown.Calibration.Choices.First(choice => choice.Enabled).Action;

        // 1) The flow changed: nothing is sent.
        var client = new FakeClient();
        var io = new SemaphoreSlim(1, 1);
        var view = NewView(client, () => true, io);
        view.Update(4, shown);
        var (command, parameter) = CommandOf(view, action);
        await io.WaitAsync();
        Press(command, parameter);
        Check.Equal(0, client.Calls.Count);
        view.Update(4, shown with { Calibration = shown.Calibration with { FlowSerial = shown.Calibration.FlowSerial + 1 } });
        io.Release();
        await io.WaitAsync();
        io.Release();
        await TestWaits.PollUntilAsync(() => command.CanExecute(parameter), "the waiting press ended");
        Check.Equal(0, client.Calls.Count);

        // 2) The Agent no longer offers the choice: nothing is sent.
        client = new FakeClient();
        io = new SemaphoreSlim(1, 1);
        view = NewView(client, () => true, io);
        view.Update(4, shown);
        (command, parameter) = CommandOf(view, action);
        await io.WaitAsync();
        Press(command, parameter);
        view.Update(4, shown with { Calibration = shown.Calibration with { Choices = [] } });
        io.Release();
        await io.WaitAsync();
        io.Release();
        await Task.Yield();
        Check.Equal(0, client.Calls.Count);

        // 3) A newer state of the same flow that still offers it: it is sent once, with the tokens the person saw.
        client = new FakeClient();
        io = new SemaphoreSlim(1, 1);
        view = NewView(client, () => true, io);
        view.Update(4, shown);
        (command, parameter) = CommandOf(view, action);
        await io.WaitAsync();
        Press(command, parameter);
        view.Update(4, shown with { });
        io.Release();
        await TestWaits.PollUntilAsync(() => client.Calls.Count == 1, "the waiting press was sent");
        await io.WaitAsync();
        io.Release();
        Check.Equal(1, client.Calls.Count);
    }

    // ---- the pictures of an outcome ---------------------------------------------------------------------

    private static async Task PicturesAreOpenedOnlyAfterTheDigestAndLengthMatchAsync()
    {
        var result = States().First(item => item.State.Calibration.Outcome is { Images.Count: 2, SeamColumns: not null }).State;
        var outcome = result.Calibration.Outcome!;
        var temp = System.IO.Directory.CreateTempSubdirectory("a0-calibration-screen-");
        try
        {
            byte[] sampleBytes = [0xff, 0xd8, 0xff, 0xe0, 1, 2, 3, 0xff, 0xd9];
            byte[] cropsBytes = [0x89, 0x50, 0x4e, 0x47, 9, 8, 7, 6];
            var run = Path.Combine(temp.FullName, "A0CameraStitcher", "operator-wpd", "pairs", outcome.RunId, "recalibration");
            System.IO.Directory.CreateDirectory(Path.Combine(run, "review"));
            File.WriteAllBytes(Path.Combine(run, "review", "uncalibrated-review.jpg"), sampleBytes);
            File.WriteAllBytes(Path.Combine(run, "seam-crops.png"), cropsBytes);
            WpdV4OutcomeImage Named(WpdV4OutcomePart part, byte[] bytes) =>
                new() { Part = part, Sha256 = Convert.ToHexString(SHA256.HashData(bytes)), Bytes = bytes.Length };

            var decoded = new List<byte[]>();
            WpdCalibrationPicture? Decode(byte[] bytes)
            {
                decoded.Add(bytes);
                var drawing = new DrawingImage(new GeometryDrawing(Brushes.White, null, new System.Windows.Media.RectangleGeometry(new System.Windows.Rect(0, 0, 4, 3))));
                drawing.Freeze();
                return new WpdCalibrationPicture(drawing, bytes.Length == sampleBytes.Length ? 1000 : 200);
            }

            var withFiles = result with
            {
                Calibration = result.Calibration with
                {
                    Outcome = outcome with
                    {
                        Images = [Named(WpdV4OutcomePart.Sample, sampleBytes), Named(WpdV4OutcomePart.SeamCrops, cropsBytes)],
                        SeamColumns = new WpdV4SeamColumns { NewPx = 250, PreviousPx = 500 },
                    },
                },
            };

            // The files match: both are opened, decoded once each from the checked bytes, and the lines sit at their shares.
            var view = NewView(new FakeClient(), () => true, localAppData: temp.FullName, decoder: Decode);
            view.Update(4, withFiles);
            await TestWaits.PollUntilAsync(() => view.SampleImage is not null && view.SeamCropsImage is not null, "both pictures are shown");
            Check.Equal(2, decoded.Count);
            Check.True(decoded.Any(bytes => bytes.AsSpan().SequenceEqual(sampleBytes)) && decoded.Any(bytes => bytes.AsSpan().SequenceEqual(cropsBytes)),
                "The decoder is given the bytes of the files that checked out.");
            Check.Equal(0.25, view.NewSeamFraction!.Value);
            Check.Equal(0.5, view.PreviousSeamFraction!.Value);

            // A second state of the same outcome does not read the files again.
            view.Update(4, withFiles with { });
            await Task.Delay(100);
            Check.Equal(2, decoded.Count);

            // A digest that does not match: no picture, and the decoder is not given the file.
            decoded.Clear();
            var wrong = withFiles with
            {
                Calibration = withFiles.Calibration with
                {
                    Outcome = withFiles.Calibration.Outcome! with
                    {
                        Images = [Named(WpdV4OutcomePart.Sample, [.. sampleBytes, 0]), Named(WpdV4OutcomePart.SeamCrops, [.. cropsBytes, 0])],
                    },
                },
            };
            var mismatched = NewView(new FakeClient(), () => true, localAppData: temp.FullName, decoder: Decode);
            mismatched.Update(4, wrong);
            await Task.Delay(300);
            Check.True(mismatched.SampleImage is null && mismatched.SeamCropsImage is null && decoded.Count == 0,
                "A file that does not match what the Agent named is not shown and not decoded.");
            Check.True(mismatched.NewSeamFraction is null, "No line is drawn over a picture that is not shown.");

            // Leaving the outcome drops the pictures.
            view.Update(4, result with { Calibration = result.Calibration with { Outcome = null } });
            Check.True(view.SampleImage is null && view.SeamCropsImage is null, "No outcome, no picture.");
            view.Close();
        }
        finally
        {
            temp.Delete(recursive: true);
        }
    }

    // ---- the end of the Agent --------------------------------------------------------------------------------

    // The shutdown sends the one stop that it always sent, and ends only when no capture is open, every camera is
    // stopped and either the live start is offered again or the calibration waits for a person at its result. A flow
    // that is computing, committing or composing keeps it waiting.
    private static async Task TheShutdownWaitsWhileTheAgentWorksAsync()
    {
        var hello = WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(
            File.ReadAllText(Path.Combine(Directory4, "hello.response.json")),
            JsonDocument.Parse(File.ReadAllText(Path.Combine(Directory4, "hello.request.json"))).RootElement.GetProperty("requestId").GetString()!).Value;
        var options = new WpdAgentLifecycleOptions { StopPollAttempts = 1, MaxStopPresses = 1 };
        var seen = new HashSet<WpdV4CalibrationPhase>();
        foreach (var (name, state) in States())
        {
            var stopped = state.Cameras.All(camera => camera.State == WpdCameraState.Stopped);
            var noCapture = state.Capture.Status is WpdV4CaptureStatus.None or WpdV4CaptureStatus.Ended;
            var startOffered = state.Presses.Any(press => press.Press == WpdV4Press.StartLive && press.Allowed);
            var expected = noCapture && stopped && (startOffered || state.Calibration.Phase == WpdV4CalibrationPhase.Result);

            var client = new FakeClient { AcceptedHello = hello };
            client.States.Enqueue(state);
            using var process = new FakeProcess();
            var run = new WpdAgentRun<IWpdCameraAgentClientV4>(process);
            var talk = new WpdAgentTalkV4(_ => client, options, (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
            run.Attach(talk.CreateClient(run, new UnusedTransport()));
            Check.Equal(expected, await talk.StopAndWaitAsync(run, CancellationToken.None));
            Check.True(client.Calls.Count == 1 && client.Calls[0].Press == nameof(WpdV4Press.StopLive),
                $"{name}: the shutdown sends the stop and no press of the calibration.");
            Check.True(run.PressAttempted && !run.TryBeginEnding(), "A press may have reached the Agent; its process is not terminated.");
            if (expected is false && noCapture && stopped)
            {
                seen.Add(state.Calibration.Phase);
            }
        }

        Check.True(seen.Contains(WpdV4CalibrationPhase.Computing) && seen.Contains(WpdV4CalibrationPhase.Committing),
            "The sample set has flows that work with the cameras stopped, and the shutdown waits for them.");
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
        public Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default) => throw new NotSupportedException();
    }

    // ---- the list of choices -----------------------------------------------------------------------------

    private static void ChoicesAreKeptWhileTheAgentOffersTheSame()
    {
        var state = States().First(item => item.State.Calibration.Choices.Count >= 2).State;
        var view = NewView(new FakeClient(), () => true);
        view.Update(4, state);
        var first = view.Choices;
        view.Update(4, state with { });
        Check.True(first.Zip(view.Choices).All(pair => ReferenceEquals(pair.First, pair.Second)),
            "The same offer is not made again, so the first focus stays where it is.");
        view.Update(4, state with { Calibration = state.Calibration with { FlowSerial = state.Calibration.FlowSerial + 1 } });
        Check.True(!first.Zip(view.Choices).Any(pair => ReferenceEquals(pair.First, pair.Second)), "A new flow offers its choices anew.");
    }

    // ---- the source ---------------------------------------------------------------------------------------

    private static void TheSourceSendsOnlyInTheFiveCommandsAndHoldsNoSentence()
    {
        var root = new DirectoryInfo(AppContext.BaseDirectory);
        while (root is not null && !File.Exists(Path.Combine(root.FullName, "AGENTS.md")))
        {
            root = root.Parent;
        }

        Check.True(root is not null, "The repository root was found above the test binary.");
        var source = File.ReadAllText(Path.Combine(root!.FullName, "src", "m3", "OperatorShell", "ViewModels", "WpdCalibrationViewModel.cs"));
        foreach (var call in new[]
        {
            "RecalibrationOpenAsync(", "RecalibrationShootAsync(", "RecalibrationAbortAsync(", "RecalibrationDecideAsync(", "RecalibrationLeaveAsync(",
        })
        {
            Check.Equal(1, source.Split(call).Length - 1);
        }

        foreach (var word in new[] { "PressAsync(WpdV4Press", "CapturePairAsync", "StepPositionAsync", "ReleaseCameraHoldAsync",
                     "ApproveCaptureSettingsAsync", "ReturnToAutomaticAsync", "HelloAsync", "GetStateAsync" })
        {
            Check.False(source.Contains(word, StringComparison.Ordinal), $"The calibration screen does not send '{word}'.");
        }

        Check.False(
            source.Any(character => character is >= '぀' and <= 'ヿ' or >= '一' and <= '鿿' or >= '＀' and <= '￯'),
            "The calibration screen holds no Japanese character: its words are the Agent's.");

        // It judges nothing: no verdict, no mark, no measured number is read, and nothing reads a file, a setting or the environment on its own.
        foreach (var word in new[] { ".Verdict", ".Mark", "UnverifiedKind", "Sequence", "MaxPx", "LinePx", "GetEnvironmentVariable", "Registry",
                     "GetCommandLineArgs", "Process.Start", "File.Write", "File.Delete", "Directory.Create", "BitmapEncoder", "RenderTargetBitmap" })
        {
            Check.False(source.Contains(word, StringComparison.Ordinal), $"The calibration screen does not read or write '{word}'.");
        }
    }
}
