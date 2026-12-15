using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The one-button calibration on the capture stage (#351, #439): the client the lifecycle hands on keeps the calibration part exactly when the
// Agent has it, the stage reads the calibration at the times the agreement names and at no other, the capture buttons give way while the flow
// is open, the flow and the result are one path, and an Agent without the calibration is left exactly as it was. The answers are made from the
// types (WpdCalibrationContracts); no sentence of the product is typed here.
internal static partial class WpdCaptureStageContracts
{
    // ---- The sixteen shapes of the client the Agent talks through ----

    private abstract class CalibrationShape : ShapeClient
    {
        public WpdV3Calibration? CalibrationAnswer { get; set; }
        public int CalibrationReads { get; private set; }
        public List<WpdV3RecalibrationPress> Recalibrations { get; } = [];

        public Task<WpdV3Reply<WpdV3Calibration>> ReadCalibration()
        {
            CalibrationReads++;
            return Task.FromResult(CalibrationAnswer is { } answer
                ? WpdV3Reply<WpdV3Calibration>.Accepted(answer)
                : WpdV3Reply<WpdV3Calibration>.Refused(Unsupported()));
        }

        public Task<WpdV3Reply<WpdV3PressResult>> TakeRecalibration(WpdV3RecalibrationPress press)
        {
            Recalibrations.Add(press);
            return Take(WpdV3Press.Recalibration);
        }
    }

    private interface ICalibrationShapePart : IWpdCalibrationClient
    {
        Task<WpdV3Reply<WpdV3Calibration>> IWpdCalibrationClient.ReadCalibrationAsync(CancellationToken cancellationToken) =>
            ((CalibrationShape)this).ReadCalibration();

        Task<WpdV3Reply<WpdV3PressResult>> IWpdCalibrationClient.RecalibrationAsync(WpdV3RecalibrationPress press,
            CancellationToken cancellationToken) =>
            ((CalibrationShape)this).TakeRecalibration(press);
    }

    private sealed class CalibrationOnly : CalibrationShape, ICalibrationShapePart;
    private sealed class CalibrationSeam : CalibrationShape, ISeamPart, ICalibrationShapePart;
    private sealed class CalibrationSettings : CalibrationShape, ISettingsPart, ICalibrationShapePart;
    private sealed class CalibrationSettingsSeam : CalibrationShape, ISettingsPart, ISeamPart, ICalibrationShapePart;
    private sealed class CalibrationPreparation : CalibrationShape, IPreparationPart, ICalibrationShapePart;
    private sealed class CalibrationPreparationSeam : CalibrationShape, IPreparationPart, ISeamPart, ICalibrationShapePart;
    private sealed class CalibrationPreparationSettings : CalibrationShape, IPreparationPart, ISettingsPart, ICalibrationShapePart;
    private sealed class CalibrationAll : CalibrationShape, IPreparationPart, ISettingsPart, ISeamPart, ICalibrationShapePart;

    // Whatever optional parts the Agent's client has, the client the lifecycle hands on has the same parts and no others. The calibration is the
    // fourth part: a read of it reaches the client it wraps as it is and is not a press, and the Recalibration press is a press that is counted.
    // The eight shapes without it still have no calibration.
    private static async Task CalibrationClientShapesAsync()
    {
        var answer = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Idle, 3,
            choices: [WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.Open)]);
        var shapes = new (bool Preparation, bool Settings, bool SeamView, Func<CalibrationShape> Make)[]
        {
            (false, false, false, () => new CalibrationOnly()),
            (false, false, true, () => new CalibrationSeam()),
            (false, true, false, () => new CalibrationSettings()),
            (false, true, true, () => new CalibrationSettingsSeam()),
            (true, false, false, () => new CalibrationPreparation()),
            (true, false, true, () => new CalibrationPreparationSeam()),
            (true, true, false, () => new CalibrationPreparationSettings()),
            (true, true, true, () => new CalibrationAll()),
        };
        Check.Equal(8, shapes.Select(shape => (shape.Preparation, shape.Settings, shape.SeamView)).Distinct().Count());

        static (WpdAgentRun<IWpdCameraAgentClientV3> Run, IWpdCameraAgentClientV3 Client, FakeProcess Process) Through(IWpdCameraAgentClientV3 inner)
        {
            var process = new FakeProcess();
            var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
            var talk = new WpdAgentTalkV3(_ => inner, new WpdAgentLifecycleOptions(), (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
            var client = talk.CreateClient(run, new UnusedTransport());
            run.Attach(client);
            return (run, client, process);
        }

        foreach (var shape in shapes)
        {
            var named = $"(preparation {shape.Preparation}, settings {shape.Settings}, seam view {shape.SeamView}, calibration True)";
            var inner = shape.Make();
            inner.CalibrationAnswer = answer;
            Check.True((inner is IWpdRecordingDestinationPreparationClient) == shape.Preparation &&
                       (inner is IWpdCameraSettingsClient) == shape.Settings && (inner is IWpdSeamViewClient) == shape.SeamView &&
                       inner is IWpdCalibrationClient, $"The test client has the parts it is named for {named}.");
            var (run, client, process) = Through(inner);
            using (process)
            {
                Check.True((client is IWpdRecordingDestinationPreparationClient) == shape.Preparation, $"The preparation part is kept exactly when it is there {named}.");
                Check.True((client is IWpdCameraSettingsClient) == shape.Settings, $"The settings part is kept exactly when it is there {named}.");
                Check.True((client is IWpdSeamViewClient) == shape.SeamView, $"The seam view part is kept exactly when it is there {named}.");
                Check.True(client is IWpdCalibrationClient, $"The calibration part is kept {named}.");

                var calibration = (IWpdCalibrationClient)client;
                var reply = await calibration.ReadCalibrationAsync();
                Check.True(inner.CalibrationReads == 1 && reply.Succeeded && ReferenceEquals(reply.Value, answer),
                    $"The read reaches the client it wraps once and its answer comes back as it is {named}.");
                Check.True(!run.PressAttempted && inner.PressesTaken == 0, $"Reading the calibration is not a press {named}.");
                inner.CalibrationAnswer = null;
                var refused = await calibration.ReadCalibrationAsync();
                Check.True(inner.CalibrationReads == 2 && !refused.Succeeded && refused.Value is null &&
                           refused.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    $"A refusal of the read comes back as it is {named}.");
                Check.True(!run.PressAttempted, $"A refused read is not a press either {named}.");

                if (shape.SeamView)
                {
                    _ = await ((IWpdSeamViewClient)client).ReadSeamViewAsync();
                    Check.True(inner.SeamReads == 1 && !run.PressAttempted, $"The seam view is still read as before {named}.");
                }

                var press = WpdRecalibrationPresses.Open();
                var taken = await calibration.RecalibrationAsync(press);
                Check.True(taken.Succeeded && inner.Recalibrations.Count == 1 && ReferenceEquals(inner.Recalibrations[0], press) &&
                           inner.PressesTaken == 1 && run.PressAttempted && !run.TryBeginEnding(),
                    $"A Recalibration press is a press: it reaches the client as it is, and an Agent that may have taken it is not ended by force {named}.");
            }
        }

        // The eight shapes of the client without the calibration are chosen as before, and none of them has it.
        ShapeClient[] earlier = [new ShapeNone(), new ShapeSeam(), new ShapeSettings(), new ShapeSettingsSeam(), new ShapePreparation(),
            new ShapePreparationSeam(), new ShapePreparationSettings(), new ShapeAll()];
        foreach (var inner in earlier)
        {
            var (_, client, process) = Through(inner);
            using (process)
            {
                Check.False(client is IWpdCalibrationClient, $"A client without the calibration is not given one ({inner.GetType().Name}).");
                Check.True((client is IWpdRecordingDestinationPreparationClient) == (inner is IWpdRecordingDestinationPreparationClient) &&
                           (client is IWpdCameraSettingsClient) == (inner is IWpdCameraSettingsClient) &&
                           (client is IWpdSeamViewClient) == (inner is IWpdSeamViewClient),
                    $"The three earlier parts are kept as they were ({inner.GetType().Name}).");
            }
        }

        Console.WriteLine("  wpd-calibration-client 16 shapes kept their parts");
    }

    // ---- The stage ----

    // The stage's own client with the calibration. Each read answers with a new object, as a read of the wire does.
    private class CalibratingFake : FakeClient, IWpdCalibrationClient
    {
        public WpdV3Calibration? Current { get; set; }
        public int CalibrationReads { get; private set; }
        public bool CalibrationReadFails { get; set; }
        public List<WpdV3RecalibrationPress> Recalibrations { get; } = [];
        public Func<WpdV3RecalibrationPress, WpdV3Refusal?>? OnRecalibration { get; set; }
        public Action<WpdV3RecalibrationPress>? AfterRecalibration { get; set; }

        public Task<WpdV3Reply<WpdV3Calibration>> ReadCalibrationAsync(CancellationToken cancellationToken = default)
        {
            CalibrationReads++;
            if (CalibrationReadFails)
                throw new IOException("The calibration read has no answer.");
            return Task.FromResult(Current is { } current
                ? WpdV3Reply<WpdV3Calibration>.Accepted(current with { })
                : WpdV3Reply<WpdV3Calibration>.Refused(new WpdV3Refusal
                {
                    ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
                }));
        }

        public Task<WpdV3Reply<WpdV3PressResult>> RecalibrationAsync(WpdV3RecalibrationPress press, CancellationToken cancellationToken = default)
        {
            Recalibrations.Add(press);
            AfterRecalibration?.Invoke(press);
            return Task.FromResult(OnRecalibration?.Invoke(press) is { } refusal
                ? WpdV3Reply<WpdV3PressResult>.Refused(refusal)
                : WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult { Press = WpdV3Press.Recalibration, PressId = "test-press" }));
        }
    }

    private static WpdV3StateResult ResultWithRun(string runId)
    {
        var state = State("state-capture-no-condition");
        return state with { Capture = state.Capture with { Result = state.Capture.Result! with { RunId = runId } } };
    }

    // A result that carries an unconfirmed row among its rows, as the composite of the product does (the row is a test value).
    private static WpdV3StateResult ResultWithUnconfirmedRow(string runId)
    {
        var state = ResultWithRun(runId);
        var result = state.Capture.Result!;
        return state with
        {
            Capture = state.Capture with
            {
                Result = result with { Rows = [.. result.Rows, WpdCalibrationContracts.Row("unconfirmed", "unconfirmed-row-text")] },
            },
        };
    }

    private static WpdV3StateResult WithoutLiveStart(WpdV3StateResult state) => state with
    {
        Presses = [.. state.Presses.Select(press => press.Press == WpdV3Press.StartLive
            ? press with { Allowed = false, Reason = "start-not-offered" } : press)],
    };

    private static WpdV3Refusal NotAllowed() => new()
    {
        ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
        Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed],
        Code = WpdCameraAgentProtocolV3.PressNotAllowedCodes[0],
        Text = null,
    };

    // The calibration is read once after connecting, once after the Agent's answer to a press (taken or refused), and at every state read while its
    // page is open; the reason of a refusal is the row the Agent gives after it; the capture buttons give way to the flow; the flow and the result
    // are one path.
    private static async Task CalibrationStageAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-calibration-stage-");
        var client = new CalibratingFake();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, options: new WpdLiveStageOptions { RunPollLoop = false });
        try
        {
            const WpdV3RecalibrationAction Open = WpdV3RecalibrationAction.Open;
            var idle = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Idle, 1, chip: "chip-text",
                choices: [WpdCalibrationContracts.Choice(Open)]);
            var guide = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Guide, 2,
                choices: [WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.ShootMat), WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.Leave)]);
            var afterRefusal = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Guide, 2, choices: guide.Choices,
                rows: [WpdCalibrationContracts.Row("note", "rows-guide-1"), WpdCalibrationContracts.Row("refusal", "refusal-row-text")]);
            client.Current = idle;
            client.AcceptHello();
            stage.SetScreenAllowsActions(true);
            var quiet = State("state-initial");

            async Task PollAsync()
            {
                client.States.Enqueue(quiet with { });
                await stage.PollOnceAsync();
            }

            // (a) Once after connecting, and an idle flow is not read again.
            Check.Equal(0, client.CalibrationReads);
            await PollAsync();
            Check.Equal(1, client.CalibrationReads);
            Check.True(stage.Calibration.IsSupported && stage.Calibration.IsOffered && stage.Calibration.Chip == "chip-text",
                "The first read shows the entrance and the Agent's mark.");
            await PollAsync();
            await PollAsync();
            Check.Equal(1, client.CalibrationReads);

            // (c) While the page that holds the entrance is shown, every state read reads it.
            stage.Calibration.SetEntranceShown(true);
            await PollAsync();
            await PollAsync();
            Check.Equal(3, client.CalibrationReads);
            stage.Calibration.SetEntranceShown(false);
            await PollAsync();
            Check.Equal(3, client.CalibrationReads);

            // (b) The press is answered and the calibration is read once; the flow it opened is then read at every state read.
            client.AfterRecalibration = _ => client.Current = guide;
            stage.Calibration.PressCommand.Execute(Open);
            Check.Equal(Open, client.Recalibrations.Single().Action);
            Check.Equal(4, client.CalibrationReads);
            Check.True(stage.Calibration.IsActive, "The answer after the press is what the screen shows.");
            Check.True(!stage.IsCaptureControlsVisible && !stage.CaptureCommand.CanExecute(null) && !stage.OpenSettingsCommand.CanExecute(null),
                "The capture buttons give way while the flow is open.");

            // The live button stays: the Agent allows StartLive while the flow waits for a person, and the person starts it again after the
            // body's limit stopped it. The Agent's own list decides whether it can be pressed, as it does without the calibration.
            Check.True(stage.LiveCommand.CanExecute(null), "While the flow is open the live button can be pressed when the Agent allows it.");
            await stage.ApplyStateAsync(WithoutLiveStart(quiet));
            Check.False(stage.LiveCommand.CanExecute(null), "The Agent's refusal of the live start is respected while the flow is open.");
            await stage.ApplyStateAsync(quiet with { });
            Check.True(stage.LiveCommand.CanExecute(null), "The live button is back when the Agent allows it again.");
            await PollAsync();
            await PollAsync();
            Check.Equal(6, client.CalibrationReads);

            // A refusal: the reason is the row the Agent gives after it. No sentence is made from the refusal, and nothing is said in the notice.
            client.OnRecalibration = _ => NotAllowed();
            client.AfterRecalibration = _ => client.Current = afterRefusal;
            var before = client.CalibrationReads;
            stage.Calibration.PressCommand.Execute(WpdV3RecalibrationAction.ShootMat);
            Check.Equal(2, client.Recalibrations.Count);
            Check.Equal(before + 1, client.CalibrationReads);
            Check.True(stage.Notice.Length == 0, "A refusal of the calibration adds no sentence of the screen's own.");
            Check.True(stage.Calibration.Rows.Any(row => row.Kind == "refusal" && row.Text == "refusal-row-text"),
                "The refusal line is the row of the calibration the Agent gave after the refusal.");

            // Even when the refusal carries a sentence of its own, the notice does not show it: for the calibration the reason is the row.
            client.OnRecalibration = _ => NotAllowed() with { Text = "sentence-of-the-refusal" };
            stage.Calibration.PressCommand.Execute(WpdV3RecalibrationAction.ShootMat);
            Check.True(stage.Notice.Length == 0 && !stage.Notice.Contains("sentence-of-the-refusal", StringComparison.Ordinal),
                "The sentence of a refused calibration press is not shown in the notice.");

            // A refusal that is not about the press has no such row, and the screen's earlier sentence is used.
            client.OnRecalibration = _ => new WpdV3Refusal
            {
                ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.PressIdTableFull,
                Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.PressIdTableFull],
            };
            client.AfterRecalibration = _ => client.Current = guide;
            stage.Calibration.PressCommand.Execute(WpdV3RecalibrationAction.Leave);
            Check.Equal(WpdCompositeStageText.PressTableFull, stage.Notice);

            // The flow ends: it is read once more, and then not again.
            client.OnRecalibration = null;
            client.Current = idle;
            before = client.CalibrationReads;
            await PollAsync();
            Check.Equal(before + 1, client.CalibrationReads);
            Check.True(!stage.Calibration.IsActive && stage.IsCaptureControlsVisible, "The capture buttons come back when the flow ends.");
            await PollAsync();
            Check.Equal(before + 1, client.CalibrationReads);

            // The result's calibration button goes to the page of the entrance and leaves the result where it is.
            var navigated = 0;
            stage.ShowCalibrationPage = () => navigated++;
            await stage.ApplyStateAsync(ResultWithRun("run-111-2"));
            Check.True(stage.HasHeldResult && stage.ShowCalibration && stage.IsResultPanelVisible, "The result is shown with its calibration button.");
            stage.CalibrationCommand.Execute(null);
            Check.Equal(1, navigated);
            Check.True(stage.HasHeldResult && stage.Notice.Length == 0, "The button only goes to the page; the result stays and nothing is said.");

            // The flow starts: the result that was held is kept and hidden, with its picture and its rows together, and the screen puts nothing
            // away before the Agent does. The preparation screen stays beside the flow.
            async Task PollStateAsync(WpdV3StateResult state)
            {
                client.States.Enqueue(state);
                await stage.PollOnceAsync();
            }

            var heldRows = stage.ResultRows;
            client.AfterRecalibration = _ => client.Current = guide;
            stage.Calibration.PressCommand.Execute(Open);
            Check.True(stage.Calibration.IsActive && stage.HasHeldResult && !stage.IsResultPanelVisible && stage.IsPreparationVisible,
                "The result is kept and hidden while the flow is open, and the preparation screen stays.");
            await stage.ApplyStateAsync(ResultWithRun("run-111-2"));
            Check.True(!stage.IsResultPanelVisible && ReferenceEquals(heldRows, stage.ResultRows),
                "The Agent still holding the same run changes nothing while the flow is open.");

            // The flow is left at the guide: the Agent still holds the run, so the result comes back as it was, not made again.
            client.Current = idle;
            await PollStateAsync(ResultWithRun("run-111-2"));
            Check.True(!stage.Calibration.IsActive && stage.IsResultPanelVisible && ReferenceEquals(heldRows, stage.ResultRows),
                "The result that the Agent still holds comes back as it was.");

            // The composite that follows the decision is an ordinary result of a new run. It waits behind the held one while the flow is open,
            // and replaces it when the flow has ended.
            stage.Calibration.PressCommand.Execute(Open);
            Check.True(stage.Calibration.IsActive && !stage.IsResultPanelVisible, "The flow is open again and the result is hidden.");
            await stage.ApplyStateAsync(ResultWithRun("run-222-3"));
            Check.True(stage.HasHeldResult && !stage.IsResultPanelVisible && ReferenceEquals(heldRows, stage.ResultRows),
                "A result that arrives while the flow is open is not shown, picture and rows together.");
            client.Current = idle;
            await PollStateAsync(ResultWithRun("run-222-3"));
            Check.True(!stage.Calibration.IsActive && stage.IsResultPanelVisible && !ReferenceEquals(heldRows, stage.ResultRows),
                "The result of the new run replaces the held one when the flow has ended.");
            Check.Equal(1, navigated);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        // An Agent whose client has the part but says the operation is unsupported: asked once, no entrance, the earlier notice stays.
        root = Directory.CreateTempSubdirectory("a0-wpd-calibration-stage-");
        var refusing = new CalibratingFake();
        stage = new WpdCaptureStageViewModel(refusing, root.FullName, options: new WpdLiveStageOptions { RunPollLoop = false });
        try
        {
            refusing.AcceptHello();
            stage.SetScreenAllowsActions(true);
            for (var poll = 0; poll < 3; poll++)
            {
                refusing.States.Enqueue(State("state-initial"));
                await stage.PollOnceAsync();
            }

            Check.Equal(1, refusing.CalibrationReads);
            Check.True(!stage.Calibration.IsSupported && !stage.Calibration.IsOffered && stage.IsCaptureControlsVisible, "No entrance for an Agent without the calibration.");
            var navigated = 0;
            stage.ShowCalibrationPage = () => navigated++;
            await stage.ApplyStateAsync(ResultWithRun("run-111-3"));
            stage.CalibrationCommand.Execute(null);
            Check.Equal(WpdCaptureStageViewModel.CalibrationText, stage.Notice);
            Check.Equal(0, navigated);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        // An Agent whose client has no calibration at all: nothing changes. Nothing is read, nothing is shown, the button says what it said.
        root = Directory.CreateTempSubdirectory("a0-wpd-calibration-stage-");
        var plain = new FakeClient();
        stage = new WpdCaptureStageViewModel(plain, root.FullName, options: new WpdLiveStageOptions { RunPollLoop = false });
        try
        {
            plain.AcceptHello();
            stage.SetScreenAllowsActions(true);
            for (var poll = 0; poll < 3; poll++)
            {
                plain.States.Enqueue(State("state-initial"));
                await stage.PollOnceAsync();
            }

            Check.True(!stage.Calibration.IsSupported && !stage.Calibration.IsActive && stage.Calibration.Choices.Count == 0 &&
                       stage.Calibration.Chip is null && stage.IsCaptureControlsVisible, "Nothing of the calibration is shown.");
            Check.Equal(0, plain.Calls.Count);
            var navigated = 0;
            stage.ShowCalibrationPage = () => navigated++;
            await stage.ApplyStateAsync(ResultWithRun("run-111-4"));
            Check.True(stage.HasHeldResult && stage.IsResultPanelVisible, "The result is shown as it was.");
            stage.CalibrationCommand.Execute(null);
            Check.Equal(WpdCaptureStageViewModel.CalibrationText, stage.Notice);
            Check.Equal(0, navigated);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-calibration-stage read times, refusal rows and the flow-to-result path held");
    }

    // The state is lost in the middle of a flow and comes back: the flow does not start again (no page is moved, the result that was held is
    // kept and stays hidden, the capture button stays hidden even while the answer of the calibration is not read yet). A result is not
    // put away by the screen when the flow opens: it is compared with the Agent's own state when the flow has ended. The settings screen gives
    // way to a flow that starts.
    private static async Task CalibrationFlowAndLostStateAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-calibration-lost-");
        var client = new CalibratingFake();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, options: new WpdLiveStageOptions { RunPollLoop = false });
        try
        {
            const WpdV3RecalibrationAction Open = WpdV3RecalibrationAction.Open;
            var idle = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Idle, 1, choices: [WpdCalibrationContracts.Choice(Open)]);
            var guide = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Guide, 2,
                choices: [WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.ShootMat), WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.Leave)]);
            client.Current = idle;
            client.AcceptHello();
            stage.SetScreenAllowsActions(true);
            var started = 0;
            stage.Calibration.FlowStarted += () => started++;

            async Task PollStateAsync(WpdV3StateResult state)
            {
                client.States.Enqueue(state);
                await stage.PollOnceAsync();
            }

            await PollStateAsync(State("state-initial"));
            Check.True(started == 0 && stage.IsCaptureControlsVisible && !stage.Calibration.IsAnswerPending && !stage.Calibration.IsFlowOpen,
                "An idle flow raises no start, and nothing of the capture screen is held back.");

            // A result is held and the flow opens: the start is raised once, and the result is hidden.
            await stage.ApplyStateAsync(ResultWithRun("run-111-6"));
            var heldRows = stage.ResultRows;
            client.AfterRecalibration = _ => client.Current = guide;
            stage.Calibration.PressCommand.Execute(Open);
            Check.True(started == 1 && stage.Calibration.IsActive && stage.HasHeldResult && !stage.IsResultPanelVisible && !stage.IsCaptureControlsVisible,
                "The flow starts once; the result is held and hidden, and the capture button is not shown.");

            // The state is lost in the middle of the flow. The answer of the calibration is gone, the flow is still taken as open.
            await stage.ApplyStateAsync(null);
            Check.True(!stage.Calibration.IsActive && stage.Calibration.IsAnswerPending && stage.Calibration.IsFlowOpen,
                "With no state there is no answer on the screen, and the flow is still taken as open.");
            Check.True(stage.HasHeldResult && !stage.IsResultPanelVisible && ReferenceEquals(heldRows, stage.ResultRows),
                "The result that was held is kept, and it stays hidden.");
            Check.True(!stage.IsCaptureControlsVisible && !stage.CaptureCommand.CanExecute(null) && !stage.OpenSettingsCommand.CanExecute(null),
                "The capture button is not shown while the state is lost.");

            // The state comes back, and the read of the calibration does not answer: still no capture button, and no new start.
            client.CalibrationReadFails = true;
            await PollStateAsync(ResultWithRun("run-111-6"));
            Check.True(stage.Calibration.IsAnswerPending && !stage.IsCaptureControlsVisible && !stage.CaptureCommand.CanExecute(null),
                "A state that is back while the answer of the calibration is not read keeps the capture button hidden.");
            Check.True(!stage.IsResultPanelVisible && ReferenceEquals(heldRows, stage.ResultRows), "The held result is still hidden.");

            // The answer comes back: the flow is the same flow, so nothing starts and nothing is put away.
            client.CalibrationReadFails = false;
            await PollStateAsync(ResultWithRun("run-111-6"));
            Check.True(started == 1 && stage.Calibration.IsActive && !stage.IsCaptureControlsVisible,
                "The flow that comes back is not a new start.");
            Check.True(stage.HasHeldResult && !stage.IsResultPanelVisible && ReferenceEquals(heldRows, stage.ResultRows),
                "The result that was held is neither shown nor made again.");

            // The flow ends after a calibration shot: the Agent has cleared its result, so none is shown.
            client.Current = idle;
            await PollStateAsync(State("state-initial"));
            Check.True(!stage.Calibration.IsActive && !stage.HasHeldResult && stage.IsPreparationVisible && stage.IsCaptureControlsVisible,
                "The Agent holds no result after the flow, so the screen shows none and goes back to the preparation.");
            await PollStateAsync(ResultWithRun("run-111-6"));
            Check.False(stage.HasHeldResult, "The run that the Agent no longer wanted is not shown again.");

            // The settings screen gives way to a flow that starts.
            await PollStateAsync(State("state-initial"));
            stage.OpenSettingsCommand.Execute(null);
            Check.True(stage.IsSettingsVisible, "The settings screen is shown.");
            stage.Calibration.PressCommand.Execute(Open);
            Check.True(started == 2 && stage.Calibration.IsActive && !stage.IsSettingsVisible,
                "A flow that starts closes the settings screen when the Agent's panel does not hold it.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-calibration-stage a lost state, the held result and the settings screen held");
    }

    // A picture for a decoder that is given the bytes of a checked composite.
    private static System.Windows.Media.ImageSource? PictureOf(byte[] jpeg)
    {
        var picture = new System.Windows.Media.DrawingImage(new System.Windows.Media.GeometryDrawing(
            System.Windows.Media.Brushes.White, null, new System.Windows.Media.RectangleGeometry(new Rect(0, 0, 4, 3))));
        picture.Freeze();
        return picture;
    }

    // A result that is held through the flow comes back whole, with its output button, as the Agent's own state says. Between the flow's closing
    // (a press of the screen can close it) and the next state the capture button is not shown, so a new capture cannot replace a result that
    // nobody chose to retake.
    private static async Task CalibrationFlowGivesBackTheHeldResultAndItsOutputAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-calibration-held-");
        var client = new CalibratingFake();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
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
            var ended = WriteEvidence(root.FullName, State("state-capture-composite-warning"), out _);
            await stage.ApplyStateAsync(ended);
            var heldRows = stage.ResultRows;
            var heldPicture = stage.ResultImage;
            Check.True(stage.IsResultPanelVisible && stage.ShowOutput && heldPicture is not null && stage.OutputCommand.CanExecute(null),
                "A composite result of the Agent is shown with its output button.");

            bool HeldResultIsBack() => stage.IsResultPanelVisible && stage.ShowOutput && stage.OutputCommand.CanExecute(null) &&
                ReferenceEquals(heldRows, stage.ResultRows) && ReferenceEquals(heldPicture, stage.ResultImage);

            // The Agent ends the flow: the Agent still holds the run, so the result comes back, and its output button with it.
            client.AfterRecalibration = _ => client.Current = guide;
            stage.Calibration.PressCommand.Execute(Open);
            Check.True(stage.Calibration.IsActive && stage.HasHeldResult && !stage.IsResultPanelVisible, "The result is held and hidden while the flow is open.");
            client.Current = idle;
            await PollStateAsync(ended with { });
            Check.True(!stage.Calibration.IsFlowOpen && HeldResultIsBack(), "The result and its output button come back as they were, the same objects.");

            // The person leaves the flow with the screen's own press: the flow is closed by the answer to it, and no state has been read since.
            stage.Calibration.PressCommand.Execute(Open);
            Check.True(stage.Calibration.IsActive && !stage.IsResultPanelVisible, "The flow is open again and the result is hidden.");
            client.AfterRecalibration = _ => client.Current = idle;
            stage.Calibration.PressCommand.Execute(WpdV3RecalibrationAction.Leave);
            Check.True(!stage.Calibration.IsActive && !stage.Calibration.IsFlowOpen, "The flow has ended.");
            Check.True(stage.HasHeldResult && !stage.IsResultPanelVisible,
                "The result is still hidden: the screen shows it when the Agent's state has been read, not before.");
            Check.True(!stage.IsCaptureControlsVisible && !stage.CaptureCommand.CanExecute(null) && !stage.OpenSettingsCommand.CanExecute(null),
                "Until then the capture button and the settings entrance are not shown, so no capture replaces the result that is held.");
            await PollStateAsync(ended with { });
            Check.True(HeldResultIsBack(), "After the next state the result is back as it was, with its output button.");
            Check.True(stage.IsCaptureControlsVisible, "The capture button is no longer held back by the flow.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-calibration-stage the held result and its output button come back, the capture button waits for the state");
    }

    // An Agent that has the calibration part and refuses it: the stage is as it was without the part. The capture button stays when the state is
    // lost and comes back, and a result is shown as soon as the Agent has one, with its output button.
    private static async Task CalibrationOfAnAgentThatRefusesChangesNothingAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-calibration-refused-");
        var refusing = new CalibratingFake();
        var stage = new WpdCaptureStageViewModel(refusing, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        try
        {
            refusing.AcceptHello();
            stage.SetScreenAllowsActions(true);
            var quiet = State("state-initial");
            refusing.States.Enqueue(quiet with { });
            await stage.PollOnceAsync();
            Check.True(!stage.Calibration.IsSupported && stage.IsCaptureControlsVisible && stage.OpenSettingsCommand.CanExecute(null),
                "The Agent refused the calibration: its capture button and settings entrance are shown.");

            await stage.ApplyStateAsync(null);
            Check.True(stage.IsCaptureControlsVisible && stage.OpenSettingsCommand.CanExecute(null) && !stage.Calibration.IsAnswerPending,
                "A lost state does not hold the capture button back for an Agent without the calibration.");
            await stage.ApplyStateAsync(quiet with { });
            Check.True(stage.IsCaptureControlsVisible && stage.IsPreparationVisible, "The state that comes back shows the preparation screen as before.");

            var ended = WriteEvidence(root.FullName, State("state-capture-composite-warning"), out _);
            await stage.ApplyStateAsync(ended);
            var heldRows = stage.ResultRows;
            Check.True(stage.IsResultPanelVisible && stage.ShowOutput && stage.OutputCommand.CanExecute(null) && stage.IsCaptureControlsVisible,
                "The result is shown at once, with its output button, and nothing holds it back.");

            await stage.ApplyStateAsync(null);
            Check.True(stage.IsResultPanelVisible && ReferenceEquals(heldRows, stage.ResultRows), "A lost state does not hide the result.");
            await stage.ApplyStateAsync(ended with { });
            Check.True(stage.IsResultPanelVisible && ReferenceEquals(heldRows, stage.ResultRows) && stage.IsCaptureControlsVisible,
                "The state that comes back shows the same result.");
            Check.Equal(1, refusing.CalibrationReads);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-calibration-stage an Agent that refuses the calibration keeps its capture button and its result");
    }

    // The Agent goes away in the middle of a flow: no state is read again, so the result that was held would stay hidden. It is shown as it was
    // held, with its output button, once the Agent is gone. A state that is only missed while the Agent still runs does not show it.
    private static async Task CalibrationHeldResultIsGivenBackWhenTheAgentIsGoneAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-calibration-gone-");
        var client = new CalibratingFake();
        var running = true;
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf,
            new WpdLiveStageOptions { RunPollLoop = false, AgentIsRunning = () => running });
        try
        {
            const WpdV3RecalibrationAction Open = WpdV3RecalibrationAction.Open;
            var idle = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Idle, 1, choices: [WpdCalibrationContracts.Choice(Open)]);
            var guide = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Guide, 2,
                choices: [WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.ShootMat), WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.Leave)]);
            client.Current = idle;
            client.AcceptHello();
            stage.SetScreenAllowsActions(true);
            client.States.Enqueue(State("state-initial"));
            await stage.PollOnceAsync();
            var ended = WriteEvidence(root.FullName, State("state-capture-composite-warning"), out _);
            await stage.ApplyStateAsync(ended);
            var heldRows = stage.ResultRows;
            client.AfterRecalibration = _ => client.Current = guide;
            stage.Calibration.PressCommand.Execute(Open);
            Check.True(stage.Calibration.IsActive && stage.HasHeldResult && !stage.IsResultPanelVisible, "The result is held and hidden while the flow is open.");

            // A state that is missed while the Agent runs: the flow may still be open, and the result stays hidden.
            await stage.ApplyStateAsync(null);
            Check.True(stage.Calibration.IsFlowOpen && stage.HasHeldResult && !stage.IsResultPanelVisible && !stage.IsCaptureControlsVisible,
                "A state that is missed while the Agent runs shows nothing of the held result.");

            // The Agent is gone: the read stops, and the result is shown as it was held, with its output button.
            running = false;
            await stage.PollOnceAsync();
            Check.True(!stage.Calibration.IsFlowOpen && stage.IsResultPanelVisible && stage.ShowOutput && stage.OutputCommand.CanExecute(null) &&
                       ReferenceEquals(heldRows, stage.ResultRows),
                "When the Agent is gone the result that was held is shown with its output button.");
            await stage.PollOnceAsync();
            Check.True(stage.IsResultPanelVisible && ReferenceEquals(heldRows, stage.ResultRows), "It stays shown while the Agent is gone.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-calibration-stage the held result is shown again when the Agent is gone, not when a state is only missed");
    }

    // ---- The window ----

    private static async Task CalibrationWindowAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-calibration-window-");
        var client = new CalibratingFake();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, options: new WpdLiveStageOptions { RunPollLoop = false });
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
            var canvas = (Grid)window.FindName("RootCanvas");
            var idle = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Idle, 1, chip: "chip-text",
                choices: [WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.Open)]);
            var guide = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Guide, 2,
                choices: [WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.ShootMat), WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.Leave)]);
            client.Current = idle;
            client.AcceptHello();
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);

            async Task PollAsync()
            {
                client.States.Enqueue(State("state-initial"));
                await stage.PollOnceAsync();
            }

            await PollAsync();
            window.UpdateLayout();
            Check.True(shell.IsCalibrationEntranceAvailable && !shell.IsCalibrationPlaceholderVisible, "An Agent with the calibration has the entrance, not the placeholder.");
            Check.True(shell.HasCalibrationChip && shell.CalibrationChipText == "chip-text", "The title bar shows the Agent's mark.");
            Check.Equal(Visibility.Visible, ((FrameworkElement)window.FindName("CalibrationChip")).Visibility);
            Check.Equal(Visibility.Visible, ((FrameworkElement)window.FindName("WpdCalibrationEntrance")).Visibility);
            Check.Equal(Visibility.Collapsed, ((FrameworkElement)window.FindName("IntegrationSlot_Recalibrate")).Visibility);

            // The setup page being shown makes every state read read the calibration; leaving it stops that.
            var reads = client.CalibrationReads;
            Check.True(shell.ShowSetupCommand.CanExecute(null), "The setup page can be opened.");
            shell.ShowSetupCommand.Execute(null);
            await PollAsync();
            Check.Equal(reads + 1, client.CalibrationReads);
            shell.ShowDashboardCommand.Execute(null);
            await PollAsync();
            Check.Equal(reads + 1, client.CalibrationReads);

            // The flow starts while the setup page is shown: the screen goes to the dashboard, where the flow's buttons are the Agent's.
            shell.ShowSetupCommand.Execute(null);
            client.AfterRecalibration = _ => client.Current = guide;
            stage.Calibration.PressCommand.Execute(WpdV3RecalibrationAction.Open);
            window.UpdateLayout();
            Check.Equal("Dashboard", shell.SelectedPage);
            var shoot = Reach(window, canvas, "WpdCalibrationShootMat");
            Check.True(ReferenceEquals(shoot.Command, stage.Calibration.PressCommand) && Equals(shoot.CommandParameter, WpdV3RecalibrationAction.ShootMat) &&
                       Equals(shoot.Content, "label-ShootMat"), "The flow's button presses its action, with the Agent's words.");
            Check.False(VisualDescendants<Button>(window).Any(button =>
                    AutomationProperties.GetAutomationId(button) is "WpdCapturePair" or "WpdOpenCaptureSettings" && button.IsVisible),
                "The capture buttons are not shown while the flow is open.");
            Check.True(VisualDescendants<Button>(window).Any(button => button.IsVisible && ReferenceEquals(button.Command, stage.LiveCommand)),
                "The live button is shown while the flow is open.");

            // A person who opens another page while the flow is open stays on it, also when the state is lost and comes back (only the start of
            // the flow moves the screen).
            shell.ShowSetupCommand.Execute(null);
            await stage.ApplyStateAsync(null);
            await PollAsync();
            window.UpdateLayout();
            Check.True(shell.SelectedPage == "Setup" && stage.Calibration.IsActive, "A state that is lost and comes back does not start the flow again.");
            shell.ShowDashboardCommand.Execute(null);
            window.UpdateLayout();

            // The result's calibration button goes to the setup page.
            client.Current = idle;
            await PollAsync();
            var withRow = ResultWithUnconfirmedRow("run-111-5");
            await stage.ApplyStateAsync(withRow);
            window.UpdateLayout();

            // The picture of a result and its rows (the unconfirmed row is one of them) are shown together.
            Check.True(ResultShownOnWindow(window, stage) is (true, true), "The picture of the result and its unconfirmed row are shown together.");
            Reach(window, canvas, "WpdCalibration").Command.Execute(null);
            Check.Equal("Setup", shell.SelectedPage);

            // A flow that opens while the result is held hides the picture and the rows together (never the picture alone, which would show a
            // composite that does not say it is unconfirmed), and the end of the flow shows them together again.
            client.AfterRecalibration = _ => client.Current = guide;
            stage.Calibration.PressCommand.Execute(WpdV3RecalibrationAction.Open);
            window.UpdateLayout();
            Check.True(stage.HasHeldResult && ResultShownOnWindow(window, stage) is (false, false),
                "While the flow is open the held result is hidden, picture and rows together.");
            client.Current = idle;
            client.States.Enqueue(withRow with { });
            await stage.PollOnceAsync();
            window.UpdateLayout();
            Check.True(ResultShownOnWindow(window, stage) is (true, true),
                "When the flow has ended the Agent still holds the run, and its picture and its unconfirmed row come back together.");
        }
        finally
        {
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            stage.Close();
            root.Delete(recursive: true);
        }

        // An Agent without the calibration keeps the placeholder and shows nothing of the calibration.
        root = Directory.CreateTempSubdirectory("a0-wpd-calibration-window-");
        var plain = new FakeClient();
        stage = new WpdCaptureStageViewModel(plain, root.FullName, options: new WpdLiveStageOptions { RunPollLoop = false });
        window = new MainWindow(root.FullName, stage)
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
            plain.AcceptHello();
            plain.States.Enqueue(State("state-initial"));
            await stage.PollOnceAsync();
            window.UpdateLayout();
            Check.True(!shell.IsCalibrationEntranceAvailable && shell.IsCalibrationPlaceholderVisible && !shell.HasCalibrationChip,
                "An Agent without the calibration keeps the placeholder.");
            Check.Equal(Visibility.Collapsed, ((FrameworkElement)window.FindName("CalibrationChip")).Visibility);
            Check.Equal(Visibility.Collapsed, ((FrameworkElement)window.FindName("WpdCalibrationEntrance")).Visibility);
            Check.Equal(Visibility.Visible, ((FrameworkElement)window.FindName("IntegrationSlot_Recalibrate")).Visibility);
        }
        finally
        {
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-calibration-window entrance, chip, flow page and placeholder held");
    }

    // The picture of the result and the unconfirmed row among its rows, as the window shows them. They come from one condition, so the answer
    // is (true, true) or (false, false); a picture without the row is the state this is here to catch.
    private static (bool Picture, bool UnconfirmedRow) ResultShownOnWindow(Window window, WpdCaptureStageViewModel stage)
    {
        var picture = Named<Image>(window, "WpdCaptureStage_ResultImage").IsVisible;
        var unconfirmed = stage.ResultRows.FirstOrDefault(row => row.Kind == "unconfirmed");
        var row = unconfirmed is not null && VisualDescendants<TextBlock>(window).Any(text =>
            text.IsVisible && Equals(text.DataContext, unconfirmed) && text.Text == unconfirmed.Text);
        return (picture, row);
    }
}
