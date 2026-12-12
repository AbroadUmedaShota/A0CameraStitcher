using System.IO;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The put-away of the result screen (#449). The retake button puts the result away on the spot, as it did, and then tells the Agent once
// that a person did (the press DismissResult). The screen never decides whether Live View starts: it sends the press for every kind of
// result, it sends no start of its own, and nothing but a person's press on the retake button sends it (not a read, not a timer, not a change
// of the screen). The row that says the camera is held is the Agent's: the screen shows it as the last row of the result and, when the
// Agent drops it while the calibration flow is open, takes the Agent's rows again and nothing else of the result.
internal static partial class WpdCaptureStageContracts
{
    // The group alone (--wpd-result-live-hold): it opens no window, so it can run while an operator app is open.
    public static Task RunResultLiveHoldAsync() => ResultLiveHoldAllAsync();

    // The whole group, called from RunWindowAsync with one line. No test of it opens a window.
    private static async Task ResultLiveHoldAllAsync()
    {
        await ResultLiveHoldRetakePutsTheResultAwayThenTellsTheAgentOnceAsync();
        await ResultLiveHoldTheKindOfTheResultDoesNotDecideAsync();
        await ResultLiveHoldAnAgentWithoutThePartIsToldNothingAsync();
        await ResultLiveHoldARefusedPressIsNotSentAgainAsync();
        await ResultLiveHoldALineFailureIsNotSentAgainAsync();
        await ResultLiveHoldAGuardedRetakeSendsNothingAsync();
        await ResultLiveHoldLeavingTheFlowTakesTheAgentsRowsAsync();
        await ResultLiveHoldAMatShotSendsNothingAsync();
        await ResultLiveHoldLifecycleClientCarriesThePartAsync();
    }

    // What a fake Agent that has the put-away keeps of the presses it was sent.
    private sealed class DismissRecorder
    {
        public List<WpdV3DismissResultPress> Presses { get; } = [];
        public Func<WpdV3DismissResultPress, WpdV3Refusal?>? OnPress { get; set; }
        public Exception? Failure { get; set; }

        // When set, a press is answered only after the test completes it, so that a press can be under way at a chosen moment.
        public TaskCompletionSource? Hold { get; set; }

        public async Task<WpdV3Reply<WpdV3PressResult>> TakeAsync(WpdV3DismissResultPress press)
        {
            Presses.Add(press);
            if (Hold is { } hold)
                await hold.Task;
            if (Failure is { } failure)
                throw failure;
            return OnPress?.Invoke(press) is { } refusal
                ? WpdV3Reply<WpdV3PressResult>.Refused(refusal)
                : WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult
                    { Press = WpdV3Press.DismissResult, PressId = "test-press", DismissResult = press });
        }
    }

    // A client that has the hand adjustment (for the guards of the retake) and the put-away.
    private sealed class DismissFake : AdjustFake, IWpdResultDismissClient
    {
        public DismissRecorder Dismiss { get; } = new();

        public Task<WpdV3Reply<WpdV3PressResult>> DismissResultAsync(WpdV3DismissResultPress press, CancellationToken cancellationToken = default) =>
            Dismiss.TakeAsync(press);
    }

    // A client that has the calibration and the put-away (for the result that comes back from the calibration flow).
    private sealed class CalibratingDismissFake : CalibratingFake, IWpdResultDismissClient
    {
        public DismissRecorder Dismiss { get; } = new();

        public Task<WpdV3Reply<WpdV3PressResult>> DismissResultAsync(WpdV3DismissResultPress press, CancellationToken cancellationToken = default) =>
            Dismiss.TakeAsync(press);
    }

    private static WpdV3Refusal DismissUnknownPress() => new()
    {
        ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress,
        Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress],
    };

    // The row of the Agent that says the camera is held while the result is shown. Its text is a placeholder: the screen shows the Agent's own.
    private static WpdV3Row HeldRow() => new() { Kind = "liveHeld", Text = "held-row-text" };

    private static WpdV3StateResult WithResultRows(WpdV3StateResult state, IReadOnlyList<WpdV3Row> rows) => state with
    {
        Capture = state.Capture with { Result = state.Capture.Result! with { Rows = rows } },
    };

    // A stage with the given Agent, which has accepted the hello and may act. Nothing of the result is written to the disk.
    private static (WpdCaptureStageViewModel Stage, DirectoryInfo Root) LiveHoldStage(FakeClient client)
    {
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-result-live-hold-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        stage.SetScreenAllowsActions(true);
        // These tests are about what the retake sends; a person who is asked about an unoutput result says yes.
        stage.Confirm = _ => true;
        return (stage, root);
    }

    // The retake puts the result away before anything is awaited, then the Agent is told once, with the run of the result that was shown.
    // Nothing else sends it: reads and the clock do not, and a second press of the button has nothing to put away.
    private static async Task ResultLiveHoldRetakePutsTheResultAwayThenTellsTheAgentOnceAsync()
    {
        var client = new DismissFake();
        var (stage, root, clock, first) = AdjustStage(client);
        stage.Confirm = _ => true;
        try
        {
            var runId = first.Capture.Result!.RunId;
            var withHeldRow = WithResultRows(first, [.. first.Capture.Result.Rows, HeldRow()]);
            await stage.ApplyStateAsync(withHeldRow);
            Check.True(stage.IsResultPanelVisible && stage.RetakeCommand.CanExecute(null), "The result is on the screen and can be put away.");
            Check.True(stage.ResultRows[^1] == HeldRow(), "The Agent's row that says the camera is held is shown as the last row, as it came.");

            // Reading the state and the passing of time send nothing of the put-away.
            for (var pass = 0; pass < 3; pass++)
                await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(2), client, stage, withHeldRow with { });
            Check.Equal(0, client.Dismiss.Presses.Count);

            var hold = new TaskCompletionSource();
            client.Dismiss.Hold = hold;
            stage.RetakeCommand.Execute(null);

            // The screen does not wait for the Agent: the result is already put away.
            Check.False(stage.IsResultPanelVisible, "The result is put away at once.");
            Check.True(stage.IsPreparationVisible, "The preparation screen is back at once.");
            Check.True(stage.ResultRows.Count == 0, "No row of the result is left.");
            await OneSettleAsync();
            Check.Equal(1, client.Dismiss.Presses.Count);
            Check.Equal(runId, client.Dismiss.Presses[0].RunId);
            Check.False(stage.RetakeCommand.CanExecute(null), "While the press is under way there is nothing to press again.");
            stage.RetakeCommand.Execute(null);
            Check.Equal(1, client.Dismiss.Presses.Count);

            hold.SetResult();
            client.Dismiss.Hold = null;
            await OneSettleAsync();
            Check.Equal(1, client.Dismiss.Presses.Count);
            Check.Equal(0, client.Calls.Count);
            Check.Equal(string.Empty, stage.Notice);

            // The same run is not shown again, and nothing more is sent for it, however often the Agent's state still holds it.
            for (var pass = 0; pass < 2; pass++)
                await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(2), client, stage, withHeldRow with { });
            Check.False(stage.IsResultPanelVisible, "The run that was put away is not shown again.");
            Check.Equal(1, client.Dismiss.Presses.Count);
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-live-hold the retake puts the result away at once and tells the Agent once");
    }

    // The screen does not choose by the kind of the result: a composite, a failed capture and a capture of one camera all send the one press,
    // with their own run. Whether Live View starts is the Agent's to decide.
    private static async Task ResultLiveHoldTheKindOfTheResultDoesNotDecideAsync()
    {
        foreach (var sample in new[] { "state-capture-composite-warning", "state-capture-failed", "one-camera-state-not-saved" })
        {
            var client = new DismissFake();
            var (stage, root) = LiveHoldStage(client);
            try
            {
                var state = WriteEvidence(root.FullName, State(sample), out _);
                await stage.ApplyStateAsync(state);
                Check.True(stage.IsResultPanelVisible && stage.CanRetake, $"{sample}: the result is on the screen and the retake is offered.");
                stage.RetakeCommand.Execute(null);
                Check.False(stage.IsResultPanelVisible, $"{sample}: the result is put away.");
                await OneSettleAsync();
                Check.Equal(1, client.Dismiss.Presses.Count);
                Check.Equal(state.Capture.Result!.RunId, client.Dismiss.Presses[0].RunId);
                Check.Equal(0, client.Calls.Count);
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        Console.WriteLine("  wpd-result-live-hold a composite, a failure and a capture of one camera send the same press");
    }

    // An Agent that is not given the part (a client without it) is sent nothing, and the retake is what it was.
    private static async Task ResultLiveHoldAnAgentWithoutThePartIsToldNothingAsync()
    {
        var client = new AdjustFake();
        var (stage, root, _, first) = AdjustStage(client);
        stage.Confirm = _ => true;
        try
        {
            await stage.ApplyStateAsync(first);
            stage.RetakeCommand.Execute(null);
            Check.False(stage.IsResultPanelVisible, "The result is put away.");
            Check.True(stage.IsPreparationVisible, "The preparation screen is back.");
            await OneSettleAsync();
            Check.Equal(0, client.Calls.Count);
            Check.Equal(string.Empty, stage.Notice);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-live-hold an Agent without the part is sent nothing");
    }

    // An Agent that refuses the press as unknown: no sentence is shown, and the press is not sent again on this connection.
    private static async Task ResultLiveHoldARefusedPressIsNotSentAgainAsync()
    {
        var client = new DismissFake();
        client.Dismiss.OnPress = _ => DismissUnknownPress();
        var (stage, root) = LiveHoldStage(client);
        try
        {
            var first = WriteEvidence(root.FullName, State("state-capture-composite-warning"), out _);
            await stage.ApplyStateAsync(first);
            stage.RetakeCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(1, client.Dismiss.Presses.Count);
            Check.Equal(string.Empty, stage.Notice);
            Check.True(stage.IsPreparationVisible, "The retake went through.");

            // The next result is put away the same way, and nothing is sent for it.
            var next = EndedWithRun(root.FullName, "run-111-2", out var nextResult);
            await stage.ApplyStateAsync(next);
            Check.True(stage.IsResultPanelVisible && stage.CanRetake, "The next result is on the screen.");
            stage.RetakeCommand.Execute(null);
            await OneSettleAsync();
            Check.False(stage.IsResultPanelVisible, "The next result is put away.");
            Check.Equal(1, client.Dismiss.Presses.Count);
            Check.Equal(string.Empty, stage.Notice);
            Check.True(nextResult.RunId == "run-111-2" && client.Calls.Count == 0, "Nothing else was sent.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-live-hold a press refused as unknown is not sent again and says nothing");
    }

    // A press that has no answer is not sent again. The result is put away, the notice is the one of every press that was not answered, and the
    // preparation screen's live button is the way to start Live View (a person's press).
    private static async Task ResultLiveHoldALineFailureIsNotSentAgainAsync()
    {
        var client = new DismissFake();
        client.Dismiss.Failure = new IOException("The pipe closed.");
        var (stage, root, clock, first) = AdjustStage(client);
        stage.Confirm = _ => true;
        try
        {
            await stage.ApplyStateAsync(first);
            stage.RetakeCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(1, client.Dismiss.Presses.Count);
            Check.False(stage.IsResultPanelVisible, "The result is put away although the Agent did not answer.");
            Check.True(stage.Notice.Length > 0, "The press that was not answered is said.");

            // The next read of the state brings the screen back; the live button is the person's.
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(2), client, stage, State("state-initial"));
            Check.True(stage.IsPreparationVisible && stage.LiveCommand.CanExecute(null), "The live button can be pressed when the Agent allows it.");
            Check.Equal(1, client.Dismiss.Presses.Count);
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-live-hold a press that has no answer is not sent again");
    }

    // A retake that the guards do not allow sends nothing and puts nothing away, also when it is made directly, without the command's check
    // (a press that came between the check and its execution): while the Agent makes the composite again, while the Agent holds a version
    // that the screen has not taken, and while a step of the hand adjustment is being sent.
    private static async Task ResultLiveHoldAGuardedRetakeSendsNothingAsync()
    {
        var client = new DismissFake();
        var (stage, root, clock, first) = AdjustStage(client);
        stage.Confirm = _ => true;
        try
        {
            var shown = first.Capture.Result!;
            await stage.ApplyStateAsync(first);
            client.Answer = AdjustAnswerFor(shown, serial: 1, status: WpdV3ResultAdjustStatus.Remaking, step: false, reset: false, remake: false);
            await OnePollAsync(client, stage, first);
            Check.True(stage.IsAdjustRemaking, "The Agent is making the composite again.");
            Check.False(stage.RetakeCommand.CanExecute(null), "The retake cannot be pressed.");
            await AdjustPressDirectlyAsync(stage, "RetakeAsync");
            Check.True(stage.IsResultPanelVisible, "A retake made directly puts nothing away.");
            Check.Equal(0, client.Dismiss.Presses.Count);

            // The answer names a version that the screen does not show yet.
            byte[] two = [0xff, 0xd8, 7, 0xff, 0xd9];
            var second = AdjustRemade(root.FullName, first, 2, two);
            client.Answer = AdjustAnswerFor(second.Capture.Result!, serial: 3);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.False(stage.RetakeCommand.CanExecute(null), "The retake cannot be pressed while the Agent holds a version the screen has not taken.");
            await AdjustPressDirectlyAsync(stage, "RetakeAsync");
            Check.True(stage.IsResultPanelVisible, "A retake made directly puts nothing away.");
            Check.Equal(0, client.Dismiss.Presses.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        // A step of the hand adjustment is being sent: its answer has not come yet.
        var stepping = new DismissFake();
        var (steppingStage, steppingRoot, _, steppingFirst) = AdjustStage(stepping);
        try
        {
            await steppingStage.ApplyStateAsync(steppingFirst);
            stepping.Answer = AdjustAnswerFor(steppingFirst.Capture.Result!, serial: 5);
            await OnePollAsync(stepping, steppingStage, steppingFirst);
            Check.True(steppingStage.RetakeCommand.CanExecute(null), "The retake can be pressed before a step is sent.");

            var hold = new TaskCompletionSource();
            stepping.HoldPress = hold;
            steppingStage.AdjustStepCommand.Execute("Left");
            await OneSettleAsync();
            Check.Equal(1, stepping.AdjustPresses.Count);
            Check.False(steppingStage.RetakeCommand.CanExecute(null), "The retake cannot be pressed while a step is being sent.");
            await AdjustPressDirectlyAsync(steppingStage, "RetakeAsync");
            Check.True(steppingStage.IsResultPanelVisible, "A retake made directly puts nothing away while a step is being sent.");
            Check.Equal(0, stepping.Dismiss.Presses.Count);

            // The answer to the step sends nothing of the put-away either: the retake that was held is not kept for later.
            hold.SetResult();
            stepping.HoldPress = null;
            await OneSettleAsync();
            Check.True(steppingStage.IsResultPanelVisible, "The result is still on the screen after the step was answered.");
            Check.Equal(0, stepping.Dismiss.Presses.Count);
        }
        finally
        {
            steppingStage.Close();
            steppingRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-live-hold a retake that the guards do not allow sends nothing");
    }

    // The result is held through the calibration flow. When the flow ends and the Agent still holds the run, the screen takes the Agent's rows
    // again (the row that says the camera is held is gone when the Agent used its one start to open the flow) and nothing else of the result:
    // the picture, the output and the choices are the objects they were. Rows that are the same are not replaced. Nothing is sent by the flow.
    private static async Task ResultLiveHoldLeavingTheFlowTakesTheAgentsRowsAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-result-live-hold-flow-");
        var client = new CalibratingDismissFake();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        stage.Confirm = _ => true;
        try
        {
            const WpdV3RecalibrationAction Open = WpdV3RecalibrationAction.Open;
            var idle = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Idle, 1, choices: [WpdCalibrationContracts.Choice(Open)]);
            var guide = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Guide, 2,
                choices: [WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.ShootMat), WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.Leave)]);
            client.Current = idle;
            client.AcceptHello();
            stage.SetScreenAllowsActions(true);

            async Task PollStateAsync(WpdV3StateResult state)
            {
                client.States.Enqueue(state);
                await stage.PollOnceAsync();
            }

            await PollStateAsync(State("state-initial"));
            var plain = WriteEvidence(root.FullName, State("state-capture-composite-warning"), out _);
            var plainRows = plain.Capture.Result!.Rows;
            var held = WithResultRows(plain, [.. plainRows, HeldRow()]);
            await stage.ApplyStateAsync(held);
            Check.True(stage.IsResultPanelVisible && stage.ResultRows[^1] == HeldRow(), "The result is shown with the Agent's row.");
            var picture = stage.ResultImage;

            // The flow is opened and the Agent used its one start; the state that comes after the flow has no such row.
            client.AfterRecalibration = _ => client.Current = guide;
            stage.Calibration.PressCommand.Execute(Open);
            Check.True(stage.Calibration.IsActive && stage.HasHeldResult && !stage.IsResultPanelVisible, "The result is held and hidden while the flow is open.");
            client.Current = idle;
            await PollStateAsync(WithResultRows(held, plainRows));
            Check.True(!stage.Calibration.IsFlowOpen && stage.IsResultPanelVisible, "The result comes back.");
            Check.True(stage.ResultRows.SequenceEqual(plainRows) && stage.ResultRows.All(row => row.Kind != "liveHeld"),
                "The row that the Agent dropped is not shown, and the others are the Agent's rows.");
            Check.True(ReferenceEquals(picture, stage.ResultImage), "The picture of the result is the same object.");
            Check.True(stage.ShowOutput && stage.OutputCommand.CanExecute(null) && stage.CanRetake,
                "The output and the retake are offered as before.");
            Check.Equal(0, client.Dismiss.Presses.Count);

            // Rows that are the same are not replaced: the screen holds the same list.
            var rowsBefore = stage.ResultRows;
            stage.Calibration.PressCommand.Execute(Open);
            Check.True(stage.Calibration.IsActive && !stage.IsResultPanelVisible, "The flow is open again.");
            client.Current = idle;
            await PollStateAsync(WithResultRows(held, plainRows));
            Check.True(stage.IsResultPanelVisible && ReferenceEquals(rowsBefore, stage.ResultRows),
                "The same rows are the same list, not a copy.");
            Check.Equal(0, client.Dismiss.Presses.Count);

            // The retake after the flow sends the one press, with the run of the result.
            stage.RetakeCommand.Execute(null);
            await OneSettleAsync();
            Check.False(stage.IsResultPanelVisible, "The result is put away.");
            Check.Equal(1, client.Dismiss.Presses.Count);
            Check.Equal(plain.Capture.Result.RunId, client.Dismiss.Presses[0].RunId);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-live-hold the result that comes back from the flow takes the Agent's rows and nothing else");
    }

    // The Agent clears the result when a calibration shot is taken. The screen follows it, as it did, and sends no put-away for it.
    private static async Task ResultLiveHoldAMatShotSendsNothingAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-result-live-hold-mat-");
        var client = new CalibratingDismissFake();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        stage.Confirm = _ => true;
        try
        {
            const WpdV3RecalibrationAction Open = WpdV3RecalibrationAction.Open;
            var idle = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Idle, 1, choices: [WpdCalibrationContracts.Choice(Open)]);
            var guide = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Guide, 2,
                choices: [WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.ShootMat), WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.Leave)]);
            client.Current = idle;
            client.AcceptHello();
            stage.SetScreenAllowsActions(true);

            async Task PollStateAsync(WpdV3StateResult state)
            {
                client.States.Enqueue(state);
                await stage.PollOnceAsync();
            }

            await PollStateAsync(State("state-initial"));
            var plain = WriteEvidence(root.FullName, State("state-capture-composite-warning"), out _);
            await stage.ApplyStateAsync(WithResultRows(plain, [.. plain.Capture.Result!.Rows, HeldRow()]));
            Check.True(stage.IsResultPanelVisible, "The result is on the screen.");

            client.AfterRecalibration = _ => client.Current = guide;
            stage.Calibration.PressCommand.Execute(Open);
            Check.True(stage.Calibration.IsActive && stage.HasHeldResult, "The flow is open and the result is held.");
            client.Current = idle;
            await PollStateAsync(State("state-initial"));
            Check.True(!stage.HasHeldResult && !stage.IsResultPanelVisible, "The result is gone with the Agent's.");
            await OneSettleAsync();
            Check.Equal(0, client.Dismiss.Presses.Count);
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-live-hold a result that the Agent cleared is followed and sends no put-away");
    }

    // The lifecycle's client carries the part in every shape: the press goes through the tracking like every other press, and a client without
    // the part is not pressed.
    private static async Task ResultLiveHoldLifecycleClientCarriesThePartAsync()
    {
        var inner = new DismissFake();
        using (var process = new FakeProcess())
        {
            var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
            var talk = new WpdAgentTalkV3(_ => inner, new WpdAgentLifecycleOptions(), (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
            var client = talk.CreateClient(run, new UnusedTransport());
            run.Attach(client);
            Check.True(client is IWpdResultDismissClient, "The lifecycle's client has the put-away part.");
            var press = new WpdV3DismissResultPress { RunId = "run-111-1" };
            var reply = await ((IWpdResultDismissClient)client).DismissResultAsync(press);
            Check.True(reply.Succeeded && reply.Value!.DismissResult == press, "The answer comes back as it is.");
            Check.True(inner.Dismiss.Presses.Count == 1 && inner.Dismiss.Presses[0] == press, "The press reaches the client it wraps once.");
            Check.True(run.PressAttempted, "The put-away is a press, and it is tracked as one.");
        }

        var without = new FakeClient();
        using (var process = new FakeProcess())
        {
            var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
            var talk = new WpdAgentTalkV3(_ => without, new WpdAgentLifecycleOptions(), (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
            var client = talk.CreateClient(run, new UnusedTransport());
            run.Attach(client);
            await Check.ThrowsAsync<InvalidOperationException>(() =>
                ((IWpdResultDismissClient)client).DismissResultAsync(new WpdV3DismissResultPress { RunId = "run-111-1" }));
            Check.True(!run.PressAttempted && without.Calls.Count == 0, "A client without the part is not pressed.");
        }

        Console.WriteLine("  wpd-result-live-hold the lifecycle client carries the put-away part");
    }
}
