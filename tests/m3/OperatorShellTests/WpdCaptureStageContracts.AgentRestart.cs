using System.IO;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The Agent that ended (#451). The screen reads the end of the Agent's process while it reads the Agent's state, says why in a band (the
// lifecycle's own sentence) and, only where the lifecycle can start another Agent, offers the button that does it. Starting sends nothing
// to the camera: the new Agent is read and nothing else, and Live View is started only by the person's own press. The result of the old
// Agent stays for output and is put away on the screen alone. These tests run the stage on the real lifecycle with a fake process, so that
// the phases are the lifecycle's own.
internal static partial class WpdCaptureStageContracts
{
    // The group alone (--wpd-agent-restart): it opens no window, so it can run while an operator app is open.
    public static Task RunAgentRestartAsync() => AgentRestartAllAsync();

    // The whole group, called from RunWindowAsync with one line. No test of it opens a window.
    private static async Task AgentRestartAllAsync()
    {
        await AgentRestartTheEndShowsTheSentenceAndTheButtonAsync();
        await AgentRestartABlockedLifecycleHasNoButtonAsync();
        await AgentRestartSendsNothingToTheNewAgentAsync();
        await AgentRestartTheOldResultStaysForOutputAsync();
        await AgentRestartTheOldResultIsPutAwayOnTheScreenAloneAsync();
        await AgentRestartAsksTheNewAgentAgainAboutWhatTheOldOneRefusedAsync();
        await AgentRestartAFailedStartKeepsTheButtonAsync();
        await AgentRestartNothingIsOfferedWhileTheWindowClosesAsync();
        await AgentRestartTheLoopThatEndsDoesNotLeaveTheScreenWaitingAsync();
        await AgentRestartAsksTheCalibrationAndTheSettingsAgainAsync();
        await AgentRestartForgetsTheOldAgentsPlacementReasonAsync();
    }

    private sealed class RestartProcess(int id) : IWpdAgentProcess
    {
        private bool _exited;
        private int? _exitCode;

        public int Id { get; } = id;
        public bool HasExited => _exited;
        public int? ExitCode => _exited ? _exitCode : null;
        public bool TerminateWorks { get; set; } = true;

        public void Exit(int code)
        {
            _exited = true;
            _exitCode = code;
        }

        public bool TryTerminate(TimeSpan wait)
        {
            if (TerminateWorks)
                Exit(-1);
            return _exited;
        }

        public void Dispose()
        {
        }
    }

    private sealed class RestartLauncher : IWpdAgentProcessLauncher
    {
        private int _nextProcessId = 7000;

        public List<RestartProcess> Processes { get; } = [];
        public bool FailToStart { get; set; }
        public bool TerminateWorks { get; set; } = true;

        public IWpdAgentProcess Start(string executablePath, IReadOnlyList<string> arguments)
        {
            if (FailToStart)
                throw new IOException("The program could not be started.");
            var process = new RestartProcess(_nextProcessId++) { TerminateWorks = TerminateWorks };
            Processes.Add(process);
            return process;
        }
    }

    // An Agent of the lifecycle: it answers the hello (or does not), then every state read with the state the rig holds. It has the put-away,
    // so that what is sent to it is counted.
    private class RestartClient : AdjustFake, IWpdResultDismissClient, IWpdCameraAgentClientV3
    {
        public DismissRecorder Dismiss { get; } = new();
        public bool NoAnswer { get; init; }
        public int HelloCalls { get; private set; }

        public Task<WpdV3Reply<WpdV3PressResult>> DismissResultAsync(WpdV3DismissResultPress press, CancellationToken cancellationToken = default) =>
            Dismiss.TakeAsync(press);

        public new Task<WpdV3Reply<WpdV3HelloResult>> HelloAsync(CancellationToken cancellationToken = default)
        {
            HelloCalls++;
            if (NoAnswer)
                throw new IOException("The pipe is not there yet.");
            AcceptHello();
            return Task.FromResult(WpdV3Reply<WpdV3HelloResult>.Accepted(AcceptedHello!));
        }
    }

    // An Agent of the lifecycle that has the placement of the cameras: it answers the read of the layout and takes no press (the test presses nothing).
    private sealed class RestartLayoutClient : RestartClient, IWpdRigLayoutClient
    {
        public WpdV3RigLayout? Layout { get; init; }

        public Task<WpdV3Reply<WpdV3RigLayout>> ReadRigLayoutAsync(CancellationToken cancellationToken = default) =>
            Task.FromResult(Layout is { } answer ? WpdV3Reply<WpdV3RigLayout>.Accepted(answer) : WpdV3Reply<WpdV3RigLayout>.Refused(AfUnsupported()));

        public Task<WpdV3Reply<WpdV3PressResult>> SwapSidesAsync(WpdV3SwapSidesPress press, CancellationToken cancellationToken = default) =>
            throw new InvalidOperationException("This test presses nothing on the Agent.");

        public Task<WpdV3Reply<WpdV3PressResult>> TurnCameraAsync(WpdV3TurnCameraPress press, CancellationToken cancellationToken = default) =>
            throw new InvalidOperationException("This test presses nothing on the Agent.");

        public Task<WpdV3Reply<WpdV3PressResult>> TurnBothAsync(WpdV3TurnBothPress press, CancellationToken cancellationToken = default) =>
            throw new InvalidOperationException("This test presses nothing on the Agent.");
    }

    private sealed class RestartRig : IDisposable
    {
        public RestartRig(bool pollLoop)
        {
            Root = Directory.CreateTempSubdirectory("a0-wpd-agent-restart-");
            AppFolder = Directory.CreateTempSubdirectory("a0-wpd-agent-restart-app-");
            var agentPath = Path.Combine(AppFolder.FullName, "agent.exe");
            File.WriteAllBytes(agentPath, [0x4d, 0x5a]);
            CurrentState = State("state-initial");
            Host = new WpdCameraAgentLifecycleV3(AppFolder.FullName, agentPath, Launcher,
                () => new WpdParentIdentity(4321, 133_000_000_000_000_000), WpdCameraAgentLaunch.NewPipeName,
                (_, _) => new UnusedTransport(), _ => NewClient(), (_, _) => Task.CompletedTask,
                new WpdAgentLifecycleOptions { StartupAttempts = 2 });
            Stage = new WpdCaptureStageViewModel(Host, Root.FullName, new WpdLiveStageOptions
            {
                RunPollLoop = pollLoop,
                FrameDecoder = PictureOf,
                Delay = (_, token) => Task.Delay(5, token),
            });
            Stage.SetScreenAllowsActions(true);
            Stage.Confirm = _ => true;
        }

        public DirectoryInfo Root { get; }
        public DirectoryInfo AppFolder { get; }
        public RestartLauncher Launcher { get; } = new();
        public WpdCameraAgentLifecycleV3 Host { get; }
        public WpdCaptureStageViewModel Stage { get; }
        public List<RestartClient> Clients { get; } = [];

        // What every Agent answers to a state read.
        public WpdV3StateResult CurrentState { get; set; }

        // The next Agent does not answer the hello.
        public bool NoAnswerNext { get; set; }

        // Makes the client of the next Agent instead of the plain one (an Agent that has the placement of the cameras).
        public Func<RestartClient>? MakeClient { get; set; }

        public RestartProcess Process => Launcher.Processes[^1];

        private RestartClient NewClient()
        {
            var client = MakeClient?.Invoke() ?? new RestartClient { NoAnswer = NoAnswerNext };
            client.StateReplyOverride = () => Task.FromResult(WpdV3Reply<WpdV3StateResult>.Accepted(CurrentState));
            Clients.Add(client);
            return client;
        }

        public Task PressRestartAsync() => ((AsyncRelayCommand)Stage.RestartAgentCommand).ExecuteAsync(null);

        // The process of the Agent ends, and the stage reads once.
        public async Task EndTheAgentAsync(int exitCode = 1)
        {
            Process.Exit(exitCode);
            await Stage.PollOnceAsync();
        }

        public void Dispose()
        {
            Stage.Close();
            Root.Delete(recursive: true);
            AppFolder.Delete(recursive: true);
        }
    }

    // A stage on the lifecycle with the Agent started and read once, as the window starts it.
    private static async Task<RestartRig> RestartRigAsync(bool pollLoop = false)
    {
        var rig = new RestartRig(pollLoop);
        await rig.Stage.InitializeAsync(CancellationToken.None);
        return rig;
    }

    private static async Task RestartWaitForAsync(Func<bool> condition, string message)
    {
        for (var attempt = 0; attempt < 400 && !condition(); attempt++)
            await Task.Delay(5);
        Check.True(condition(), message);
    }

    // The end of the process is read, the lifecycle's sentence is shown in the band, the reason column says the program ended instead of
    // "reading again", and the button is offered. Nothing starts by itself.
    private static async Task AgentRestartTheEndShowsTheSentenceAndTheButtonAsync()
    {
        using var rig = await RestartRigAsync();
        var stage = rig.Stage;
        Check.Equal(1, rig.Launcher.Processes.Count);
        Check.False(stage.ShowAgentEnded || stage.ShowRestartAgent, "A running Agent has no band and no button.");
        Check.True(stage.CaptureReason != WpdCaptureStageViewModel.AgentEndedReason, "A running Agent has no ended reason.");

        await rig.EndTheAgentAsync();

        var snapshot = rig.Host.Snapshot;
        Check.True(snapshot.Phase == WpdAgentLifecyclePhase.Exited && snapshot.Message.Length > 0, "The lifecycle says the Agent has exited, in its own sentence.");
        Check.True(stage.ShowAgentEnded, "The band is shown.");
        Check.Equal(snapshot.Message, stage.AgentEndedText);
        Check.Equal(WpdCaptureStageViewModel.AgentEndedReason, stage.CaptureReason);
        Check.True(stage.ShowRestartAgent && stage.RestartAgentCommand.CanExecute(null), "The button is offered.");
        Check.Equal(WpdLiveStageText.RestartAgentButton, stage.RestartAgentLabel);

        await stage.PollOnceAsync();
        Check.True(stage.ShowAgentEnded && stage.AgentEndedText == snapshot.Message, "A second read says the same.");
        Check.Equal(1, rig.Launcher.Processes.Count);

        Console.WriteLine("  wpd-agent-restart the end of the Agent shows the lifecycle's sentence and the button, and starts nothing");
    }

    // A start that leaves a child that is not confirmed stopped is the lifecycle's Blocked: the band says so and there is no button.
    private static async Task AgentRestartABlockedLifecycleHasNoButtonAsync()
    {
        using var rig = await RestartRigAsync();
        var stage = rig.Stage;
        await rig.EndTheAgentAsync();
        Check.True(stage.ShowRestartAgent, "The button is offered after the end.");

        // The next Agent does not answer, and its process cannot be ended.
        rig.Launcher.TerminateWorks = false;
        rig.NoAnswerNext = true;
        await rig.PressRestartAsync();

        var snapshot = rig.Host.Snapshot;
        Check.True(snapshot.Phase == WpdAgentLifecyclePhase.Blocked, "The lifecycle is blocked: the earlier child is not confirmed stopped.");
        Check.True(stage.ShowAgentEnded && stage.AgentEndedText == snapshot.Message && snapshot.Message.Length > 0,
            "The band says the lifecycle's sentence for it.");
        Check.False(stage.ShowRestartAgent || stage.RestartAgentCommand.CanExecute(null), "Nothing can be started over a child that may still run.");
        Check.Equal(2, rig.Launcher.Processes.Count);

        Console.WriteLine("  wpd-agent-restart a blocked lifecycle shows its sentence and offers no button");
    }

    // The button starts the Agent once. The new Agent is read, and nothing is pressed on it: no live start, no put-away.
    private static async Task AgentRestartSendsNothingToTheNewAgentAsync()
    {
        using var rig = await RestartRigAsync();
        var stage = rig.Stage;
        await rig.EndTheAgentAsync();

        await rig.PressRestartAsync();

        Check.Equal(2, rig.Launcher.Processes.Count);
        Check.Equal(2, rig.Clients.Count);
        var fresh = rig.Clients[1];
        Check.Equal(1, fresh.HelloCalls);
        Check.Equal(0, fresh.Calls.Count);
        Check.Equal(0, fresh.Dismiss.Presses.Count);
        Check.Equal(0, rig.Clients[0].Calls.Count);
        Check.False(stage.ShowAgentEnded || stage.ShowRestartAgent, "The band goes away when the new Agent answers.");
        Check.False(stage.RestartAgentCommand.CanExecute(null), "There is nothing to start while the Agent runs.");
        Check.True(stage.CaptureReason != WpdCaptureStageViewModel.AgentEndedReason, "The reason column is the Agent's again.");
        Check.True(stage.IsPreparationVisible, "The preparation screen reads the new Agent's state.");

        // Reading the new Agent starts nothing either.
        await stage.PollOnceAsync();
        await stage.PollOnceAsync();
        Check.Equal(0, fresh.Calls.Count);
        Check.Equal(2, rig.Launcher.Processes.Count);

        Console.WriteLine("  wpd-agent-restart the button starts the Agent once and sends nothing to it");
    }

    // The result that the old Agent made stays on the screen with its output; the tools that talk to the old Agent are not offered.
    private static async Task AgentRestartTheOldResultStaysForOutputAsync()
    {
        using var rig = await RestartRigAsync();
        var stage = rig.Stage;
        rig.CurrentState = WriteEvidence(rig.Root.FullName, State("state-capture-composite-warning"), out _);
        await stage.PollOnceAsync();
        Check.True(stage.IsResultPanelVisible && stage.ShowOutput && stage.OutputCommand.CanExecute(null), "The Agent's result is on the screen.");
        var picture = stage.ResultImage;

        rig.CurrentState = State("state-initial");
        await rig.EndTheAgentAsync();
        Check.True(stage.ShowAgentEnded, "The Agent ended.");
        Check.True(stage.IsResultPanelVisible && stage.OutputCommand.CanExecute(null), "The result stays and can be output while the Agent is gone.");
        Check.False(stage.AdjustStepCommand.CanExecute("Up"), "The hand adjustment, which talks to the Agent, is not offered.");

        await rig.PressRestartAsync();
        Check.True(stage.IsResultPanelVisible && stage.ShowOutput && stage.OutputCommand.CanExecute(null),
            "The result stays after the new Agent is read, and can be output.");
        Check.True(ReferenceEquals(picture, stage.ResultImage), "It is the same picture.");
        Check.False(stage.AdjustStepCommand.CanExecute("Up"), "The new Agent never held the result, so nothing adjusts it.");

        Console.WriteLine("  wpd-agent-restart the result of the old Agent stays for output");
    }

    // The retake of a result that an Agent that is gone made clears the screen and sends nothing: the Agent that runs now never held the run.
    private static async Task AgentRestartTheOldResultIsPutAwayOnTheScreenAloneAsync()
    {
        // While the Agent is gone.
        using (var rig = await RestartRigAsync())
        {
            var stage = rig.Stage;
            rig.CurrentState = WriteEvidence(rig.Root.FullName, State("state-capture-composite-warning"), out _);
            await stage.PollOnceAsync();
            Check.True(stage.IsResultPanelVisible, "The result is on the screen.");
            await rig.EndTheAgentAsync();

            stage.RetakeCommand.Execute(null);
            await OneSettleAsync();
            Check.False(stage.IsResultPanelVisible, "The result is put away on the screen.");
            Check.Equal(0, rig.Clients[0].Dismiss.Presses.Count);
            Check.Equal(0, rig.Clients[0].Calls.Count);

            rig.CurrentState = State("state-initial");
            await rig.PressRestartAsync();
            Check.False(stage.IsResultPanelVisible, "The result does not come back.");
            Check.Equal(0, rig.Clients[1].Dismiss.Presses.Count);
            Check.Equal(0, rig.Clients[1].Calls.Count);
        }

        // After the new Agent runs: the run was never its own.
        using (var rig = await RestartRigAsync())
        {
            var stage = rig.Stage;
            rig.CurrentState = WriteEvidence(rig.Root.FullName, State("state-capture-composite-warning"), out _);
            await stage.PollOnceAsync();
            rig.CurrentState = State("state-initial");
            await rig.EndTheAgentAsync();
            await rig.PressRestartAsync();
            Check.True(stage.IsResultPanelVisible && stage.CanRetake, "The old result is still on the screen.");

            stage.RetakeCommand.Execute(null);
            await OneSettleAsync();
            Check.False(stage.IsResultPanelVisible, "The result is put away on the screen.");
            Check.Equal(0, rig.Clients[0].Dismiss.Presses.Count);
            Check.Equal(0, rig.Clients[1].Dismiss.Presses.Count);
            Check.Equal(0, rig.Clients[1].Calls.Count);
        }

        Console.WriteLine("  wpd-agent-restart the retake of the old result clears the screen and sends nothing");
    }

    // What the old Agent refused as unknown is asked again of the new Agent: the memory belonged to the connection that ended.
    private static async Task AgentRestartAsksTheNewAgentAgainAboutWhatTheOldOneRefusedAsync()
    {
        using var rig = await RestartRigAsync();
        var stage = rig.Stage;
        // The first Agent refuses the put-away as an unknown press. The second one, started later, takes it.
        rig.Clients[0].Dismiss.OnPress = _ => DismissUnknownPress();

        rig.CurrentState = EndedWithRun(rig.Root.FullName, "run-111-5", out _);
        await stage.PollOnceAsync();
        stage.RetakeCommand.Execute(null);
        await OneSettleAsync();
        Check.Equal(1, rig.Clients[0].Dismiss.Presses.Count);
        Check.False(stage.IsResultPanelVisible, "The result is put away although the Agent refused the press.");

        // The Agent has said it does not know the press: the next result is put away without sending it again.
        rig.CurrentState = EndedWithRun(rig.Root.FullName, "run-111-6", out _);
        await stage.PollOnceAsync();
        Check.True(stage.IsResultPanelVisible, "The next result is on the screen.");
        stage.RetakeCommand.Execute(null);
        await OneSettleAsync();
        Check.Equal(1, rig.Clients[0].Dismiss.Presses.Count);

        // A new Agent is asked again. Its own result is put away with the one press.
        rig.CurrentState = EndedWithRun(rig.Root.FullName, "run-111-7", out var third);
        await rig.EndTheAgentAsync();
        await rig.PressRestartAsync();
        Check.True(stage.IsResultPanelVisible, "The new Agent's result is on the screen.");
        stage.RetakeCommand.Execute(null);
        await OneSettleAsync();
        Check.False(stage.IsResultPanelVisible, "The result is put away.");
        Check.Equal(1, rig.Clients[1].Dismiss.Presses.Count);
        Check.Equal(third.RunId, rig.Clients[1].Dismiss.Presses[0].RunId);
        Check.Equal(0, rig.Clients[1].Calls.Count);

        Console.WriteLine("  wpd-agent-restart a part that the old Agent refused is asked of the new Agent again");
    }

    // A start that fails says why, with the lifecycle's own sentence, and the button stays for the next try.
    private static async Task AgentRestartAFailedStartKeepsTheButtonAsync()
    {
        using var rig = await RestartRigAsync();
        var stage = rig.Stage;
        await rig.EndTheAgentAsync();

        rig.Launcher.FailToStart = true;
        await rig.PressRestartAsync();

        var snapshot = rig.Host.Snapshot;
        Check.True(snapshot.Phase == WpdAgentLifecyclePhase.StartFailed && snapshot.Message.Length > 0, "The lifecycle says the start failed.");
        Check.True(stage.ShowAgentEnded && stage.AgentEndedText == snapshot.Message, "The band says the lifecycle's sentence.");
        Check.True(stage.ShowRestartAgent && stage.RestartAgentCommand.CanExecute(null), "The button stays.");
        Check.Equal(WpdCaptureStageViewModel.AgentEndedReason, stage.CaptureReason);
        Check.Equal(1, rig.Launcher.Processes.Count);

        // The next try works.
        rig.Launcher.FailToStart = false;
        await rig.PressRestartAsync();
        Check.False(stage.ShowAgentEnded || stage.ShowRestartAgent, "The band is gone when the Agent runs.");
        Check.Equal(2, rig.Launcher.Processes.Count);
        Check.Equal(0, rig.Clients[^1].Calls.Count);

        Console.WriteLine("  wpd-agent-restart a start that failed says why and keeps the button");
    }

    // While the window closes (or after it has) nothing is offered: the Agent is not started again by a window that is going away.
    private static async Task AgentRestartNothingIsOfferedWhileTheWindowClosesAsync()
    {
        using var rig = await RestartRigAsync();
        var stage = rig.Stage;
        await rig.EndTheAgentAsync();
        Check.True(stage.ShowAgentEnded && stage.ShowRestartAgent, "The band and the button are shown before the close.");

        await stage.ShutdownAsync();

        Check.False(stage.ShowAgentEnded, "The band is not shown while the window closes.");
        Check.False(stage.ShowRestartAgent || stage.RestartAgentCommand.CanExecute(null), "The button is not offered while the window closes.");
        Check.Equal(1, rig.Launcher.Processes.Count);

        Console.WriteLine("  wpd-agent-restart nothing is offered while the window closes");
    }

    // The loop that reads the state ends when the Agent is gone, and what it leaves is not "reading again" for good: the band and the
    // button are there. The loop of an Agent that was started again does not bring the band of the old one back, and sees the next end.
    private static async Task AgentRestartTheLoopThatEndsDoesNotLeaveTheScreenWaitingAsync()
    {
        using var rig = await RestartRigAsync(pollLoop: true);
        var stage = rig.Stage;
        Check.False(stage.ShowAgentEnded, "The Agent runs.");

        rig.Process.Exit(1);
        await RestartWaitForAsync(() => stage.ShowAgentEnded, "The loop shows the band when the Agent ends.");
        Check.Equal(WpdCaptureStageViewModel.AgentEndedReason, stage.CaptureReason);
        await RestartWaitForAsync(() => stage.ShowRestartAgent, "The button is offered.");

        await rig.PressRestartAsync();
        Check.False(stage.ShowAgentEnded, "The band goes away when the new Agent answers.");
        await OneSettleAsync();
        await OneSettleAsync();
        Check.False(stage.ShowAgentEnded, "The loop of the old Agent does not bring the band back.");
        Check.Equal(2, rig.Launcher.Processes.Count);

        rig.Process.Exit(2);
        await RestartWaitForAsync(() => stage.ShowAgentEnded && stage.ShowRestartAgent, "The loop of the new Agent shows the next end.");
        Check.Equal(2, rig.Launcher.Processes.Count);

        Console.WriteLine("  wpd-agent-restart the loop that reads the state shows the end and does not leave the screen waiting");
    }

    // #304: the Agent's reason for the placement that was told in the notice is a fact of the Agent that said it. When the person starts
    // another Agent, the notice that was that reason does not stay on the screen as if the new Agent had said it, and the new Agent's own
    // reason is told in its place when a drop is not taken.
    private static async Task AgentRestartForgetsTheOldAgentsPlacementReasonAsync()
    {
        using var rig = new RestartRig(pollLoop: false);
        rig.MakeClient = () => new RestartLayoutClient
        {
            Layout = RigLayoutOf(1 + rig.Clients.Count, "CAM-A", "CAM-B", swapAllowed: false, swapReason: $"reason-agent-{rig.Clients.Count}"),
        };
        await rig.Stage.InitializeAsync(CancellationToken.None);
        var stage = rig.Stage;
        var drop = new WpdBandDrop("CAM-A", "CAM-B");

        await stage.PollOnceAsync();
        Check.True(stage.IsRigLayoutAvailable, "The layout of the first Agent is shown.");
        stage.IsRigLayoutPanelOpen = true;
        Check.True(stage.IsRigLayoutPanelOpen, "The bubble of the placement is open for the first Agent.");
        stage.DropBand(drop);
        Check.Equal("reason-agent-0", stage.Notice);

        await rig.EndTheAgentAsync();
        Check.True(stage.ShowRestartAgent, "The button is offered after the end.");
        await rig.PressRestartAsync();
        Check.Equal(2, rig.Clients.Count);
        Check.Equal(string.Empty, stage.Notice);
        Check.Equal(string.Empty, stage.PlacementAsideReason);
        Check.False(stage.IsRigLayoutPanelOpen, "The bubble of the placement is closed when the connection is let go.");

        await stage.PollOnceAsync();
        Check.True(stage.IsRigLayoutAvailable, "The layout of the new Agent is shown.");
        stage.DropBand(drop);
        Check.Equal("reason-agent-1", stage.Notice);
        Check.Equal(0, rig.Clients[1].Calls.Count);

        Console.WriteLine("  wpd-agent-restart the reason of the old Agent for the placement does not stay on the screen for the new Agent");
    }

    // Whether the Agent has the calibration and the settings screen is a fact of that Agent. The Agent that ended answered both reads as
    // unsupported and was not asked again; the one started in its place is asked once for each, and not again after it has refused.
    private static async Task AgentRestartAsksTheCalibrationAndTheSettingsAgainAsync()
    {
        using var rig = new GuardRig(pollLoop: false);
        await rig.StartAsync();
        var stage = rig.Stage;
        var old = rig.Clients[0];
        Check.Equal(1, old.CalibrationReads);

        // The settings screen is read while the panel is open; the Agent has none.
        Check.True(stage.OpenSettingsCommand.CanExecute(null), "The panel can be opened.");
        stage.OpenSettingsCommand.Execute(null);
        await stage.PollOnceAsync();
        await stage.PollOnceAsync();
        Check.Equal(1, old.SettingsReads);
        Check.Equal(1, old.CalibrationReads);

        rig.Process.Exit(1);
        await stage.PollOnceAsync();
        Check.True(stage.ShowRestartAgent, "The button is offered.");
        await rig.PressRestartAsync();
        Check.Equal(2, rig.Clients.Count);
        var next = rig.Clients[1];
        Check.Equal(1, next.CalibrationReads);
        Check.Equal(0, next.SettingsReads);

        stage.OpenSettingsCommand.Execute(null);
        await stage.PollOnceAsync();
        await stage.PollOnceAsync();
        await stage.PollOnceAsync();
        Check.Equal(1, next.SettingsReads);
        Check.Equal(1, next.CalibrationReads);
        Check.Equal(1, old.SettingsReads);
        Check.Equal(1, old.CalibrationReads);
        Check.Equal(0, next.Calls.Count);

        Console.WriteLine("  wpd-agent-restart the calibration and the settings screen are asked of the new Agent once each");
    }
}
