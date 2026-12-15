using System.IO;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The loop that reads the Agent's state (#453). A read that fails in a way nobody foresaw is a failed read like any other: the loop goes on,
// and the screen says the Agent cannot be reached once the failures in a row reach the limit. The first read after the Agent was started
// again is guarded the same way. A window that closes does not cancel a read that is already out, and the wait between reads is short
// while the part of the result screen that changes with the Agent's answers is open. Nothing here sends a press.
internal static partial class WpdCaptureStageContracts
{
    // The group alone (--wpd-read-guard): it opens no window, so it can run while an operator app is open.
    public static Task RunReadGuardAsync() => ReadGuardAllAsync();

    // The whole group, called from RunWindowAsync with one line. No test of it opens a window.
    private static async Task ReadGuardAllAsync()
    {
        await ReadGuardUnexpectedFailureKeepsTheLoopAsync();
        await ReadGuardFiveUnexpectedFailuresSayTheAgentIsGoneAsync();
        await ReadGuardRefusedStateReadsSayTheAgentIsGoneAsync();
        await ReadGuardFirstReadAfterRestartStartsTheLoopAsync();
        await ReadGuardShutdownDoesNotCancelARequestInFlightAsync();
        await ReadGuardResultAdjustReadsFastAsync();
    }

    // A client for the lifecycle: it answers the hello, counts its state reads, and has the calibration and the settings screen.
    private sealed class GuardClient : CalibratingFake, IWpdCameraAgentClientV3
    {
        public int Reads { get; set; }

        public new Task<WpdV3Reply<WpdV3HelloResult>> HelloAsync(CancellationToken cancellationToken = default)
        {
            AcceptHello();
            return Task.FromResult(WpdV3Reply<WpdV3HelloResult>.Accepted(AcceptedHello!));
        }
    }

    // A stage on the real lifecycle with a fake process, whose Agents answer every state read with the state the rig holds, unless the test
    // answers that read itself (OnRead is given the number of the Agent, from 0, and the number of its read, from 1).
    private sealed class GuardRig : IDisposable
    {
        public GuardRig(bool pollLoop)
        {
            Root = Directory.CreateTempSubdirectory("a0-wpd-read-guard-");
            AppFolder = Directory.CreateTempSubdirectory("a0-wpd-read-guard-app-");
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
        public List<GuardClient> Clients { get; } = [];
        public WpdV3StateResult CurrentState { get; set; }
        public Func<int, int, Task<WpdV3Reply<WpdV3StateResult>>?>? OnRead { get; set; }

        public RestartProcess Process => Launcher.Processes[^1];

        private GuardClient NewClient()
        {
            var index = Clients.Count;
            var client = new GuardClient();
            client.StateReplyOverride = () =>
            {
                var read = ++client.Reads;
                return OnRead?.Invoke(index, read) ?? Task.FromResult(WpdV3Reply<WpdV3StateResult>.Accepted(CurrentState));
            };
            Clients.Add(client);
            return client;
        }

        public Task StartAsync() => Stage.InitializeAsync(CancellationToken.None);

        public Task PressRestartAsync() => ((AsyncRelayCommand)Stage.RestartAgentCommand).ExecuteAsync(null);

        public void Dispose()
        {
            Stage.Close();
            DeleteWhenFree(Root);
            DeleteWhenFree(AppFolder);
        }

        // The loop of this rig runs for real, so a check of the result (a read of the saved files) may still be under way when a test ends.
        // The folder is deleted once those files are free; a folder that stays in use fails the test as before.
        private static void DeleteWhenFree(DirectoryInfo folder)
        {
            for (var attempt = 0; ; attempt++)
            {
                try
                {
                    folder.Delete(recursive: true);
                    return;
                }
                catch (Exception exception) when (exception is IOException or UnauthorizedAccessException && attempt < 100)
                {
                    Thread.Sleep(50);
                }
            }
        }
    }

    // A state read that fails in a way that no catch of the screen was made for.
    private static Task<WpdV3Reply<WpdV3StateResult>> ReadGuardUnforeseenRead() =>
        throw new InvalidOperationException("The read failed in a way nobody foresaw.");

    // Two reads in a row fail in an unforeseen way. The loop goes on, the next read answers and the screen takes the state. Nothing is sent.
    private static async Task ReadGuardUnexpectedFailureKeepsTheLoopAsync()
    {
        using var rig = new GuardRig(pollLoop: true);
        await rig.StartAsync();
        var stage = rig.Stage;
        var client = rig.Clients[0];
        var before = client.Reads;
        rig.CurrentState = EndedWithRun(rig.Root.FullName, "run-111-5", out _);
        rig.OnRead = (_, read) => read - before <= 2 ? ReadGuardUnforeseenRead() : null;

        await RestartWaitForAsync(() => stage.IsResultPanelVisible, "The loop reads again after the failures and the screen takes the state.");

        Check.True(client.Reads - before >= 3, "The loop went on: the two failed reads are followed by another one.");
        Check.Equal(0, client.Calls.Count);
        Check.False(stage.ShowAgentEnded, "An Agent that runs is not said to have ended.");
        Check.True(stage.Notice != WpdLiveStageText.AlertAgentGone, "Two failures in a row are below the limit.");
        Check.Equal(1, rig.Launcher.Processes.Count);

        Console.WriteLine("  wpd-read-guard a read that fails in an unforeseen way keeps the loop and sends nothing");
    }

    // The limit of failures in a row counts these reads too: at the fifth the screen says the Agent cannot be reached, and an answer
    // takes the sentence away.
    private static async Task ReadGuardFiveUnexpectedFailuresSayTheAgentIsGoneAsync()
    {
        using var rig = new GuardRig(pollLoop: true);
        await rig.StartAsync();
        var stage = rig.Stage;
        var client = rig.Clients[0];
        var before = client.Reads;
        rig.CurrentState = EndedWithRun(rig.Root.FullName, "run-111-5", out _);
        var gate = new TaskCompletionSource<WpdV3Reply<WpdV3StateResult>>(TaskCreationOptions.RunContinuationsAsynchronously);
        rig.OnRead = (_, read) =>
        {
            if (read - before <= 5)
                return ReadGuardUnforeseenRead();
            return read - before == 6 ? gate.Task : null;
        };

        await RestartWaitForAsync(() => client.Reads - before >= 6, "The sixth read is under way.");
        Check.Equal(WpdLiveStageText.AlertAgentGone, stage.Notice);
        Check.False(stage.IsResultPanelVisible, "No state was taken while the reads failed.");
        Check.Equal(0, client.Calls.Count);

        gate.SetResult(WpdV3Reply<WpdV3StateResult>.Accepted(rig.CurrentState));
        await RestartWaitForAsync(() => stage.IsResultPanelVisible && stage.Notice.Length == 0, "An answer takes the sentence away.");
        Check.Equal(0, client.Calls.Count);

        Console.WriteLine("  wpd-read-guard five unforeseen failures in a row say the Agent cannot be reached and an answer takes it away");
    }

    // The Agent refuses a state read: the answer of a running Agent that the screen can take no state from.
    private static WpdV3Reply<WpdV3StateResult> ReadGuardRefusedRead() => WpdV3Reply<WpdV3StateResult>.Refused(new WpdV3Refusal
    {
        ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.AgentFailure,
        Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.AgentFailure],
    });

    // A state read that the Agent refuses counts as a failed read. Four in a row are below the limit, the fifth shows the sentence, an
    // answer takes it away, and the count starts again from zero after that answer: four more refusals show nothing. Nothing is sent.
    private static async Task ReadGuardRefusedStateReadsSayTheAgentIsGoneAsync()
    {
        using var rig = new GuardRig(pollLoop: true);
        await rig.StartAsync();
        var stage = rig.Stage;
        var client = rig.Clients[0];
        rig.CurrentState = EndedWithRun(rig.Root.FullName, "run-111-5", out _);
        TaskCompletionSource<WpdV3Reply<WpdV3StateResult>> NewGate() => new(TaskCreationOptions.RunContinuationsAsynchronously);
        var fifth = NewGate();
        var sixth = NewGate();
        var afterTheAnswer = NewGate();
        // The loop and this test run on the one thread of the screen, so the numbers below are set between two reads.
        var first = client.Reads + 1;
        var again = 0;
        rig.OnRead = (_, read) =>
        {
            if (read >= first && read < first + 4)
                return Task.FromResult(ReadGuardRefusedRead());
            if (read == first + 4)
                return fifth.Task;
            if (read == first + 5)
                return sixth.Task;
            if (again == 0)
                return null;
            if (read >= again && read < again + 4)
                return Task.FromResult(ReadGuardRefusedRead());
            return read == again + 4 ? afterTheAnswer.Task : null;
        };

        await RestartWaitForAsync(() => client.Reads >= first + 4, "The fifth read is under way.");
        Check.True(stage.Notice != WpdLiveStageText.AlertAgentGone, "Four refusals in a row are below the limit.");
        Check.False(stage.IsResultPanelVisible, "No state was taken while the reads were refused.");

        fifth.SetResult(ReadGuardRefusedRead());
        await RestartWaitForAsync(() => client.Reads >= first + 5, "The sixth read is under way.");
        Check.Equal(WpdLiveStageText.AlertAgentGone, stage.Notice);
        Check.False(stage.IsResultPanelVisible, "No state was taken while the reads were refused.");
        Check.False(stage.ShowAgentEnded, "An Agent that runs is not said to have ended.");
        Check.Equal(0, client.Calls.Count);

        sixth.SetResult(WpdV3Reply<WpdV3StateResult>.Accepted(rig.CurrentState));
        await RestartWaitForAsync(() => stage.IsResultPanelVisible && stage.Notice.Length == 0, "An answer takes the sentence away.");

        again = client.Reads + 1;
        await RestartWaitForAsync(() => client.Reads >= again + 4, "Four more reads were refused and the next one is under way.");
        Check.True(stage.Notice != WpdLiveStageText.AlertAgentGone,
            "The count started again from zero at the answer: four refusals after it are below the limit.");

        afterTheAnswer.SetResult(WpdV3Reply<WpdV3StateResult>.Accepted(rig.CurrentState));
        await RestartWaitForAsync(() => stage.IsResultPanelVisible && stage.Notice.Length == 0, "The screen takes the state again.");
        Check.Equal(0, client.Calls.Count);
        Check.Equal(1, rig.Launcher.Processes.Count);

        Console.WriteLine("  wpd-read-guard refused state reads count as failed reads: five in a row say the Agent cannot be reached, an answer starts the count again");
    }

    // The first read after the person started the Agent again fails in an unforeseen way. The start does not end there: no band says the
    // start failed, and the loop begins, so the next read answers.
    private static async Task ReadGuardFirstReadAfterRestartStartsTheLoopAsync()
    {
        using var rig = new GuardRig(pollLoop: true);
        await rig.StartAsync();
        var stage = rig.Stage;
        rig.Process.Exit(1);
        await RestartWaitForAsync(() => stage.ShowAgentEnded && stage.ShowRestartAgent, "The loop shows the end of the Agent and offers the button.");

        rig.CurrentState = EndedWithRun(rig.Root.FullName, "run-111-5", out _);
        rig.OnRead = (agent, read) => agent == 1 && read == 1 ? ReadGuardUnforeseenRead() : null;
        await rig.PressRestartAsync();

        Check.Equal(2, rig.Launcher.Processes.Count);
        Check.Equal(2, rig.Clients.Count);
        Check.False(stage.ShowAgentEnded, "A first read that failed does not show the band of an Agent that ended.");
        await RestartWaitForAsync(() => rig.Clients[1].Reads >= 2, "The loop of the new Agent reads again.");
        await RestartWaitForAsync(() => stage.IsResultPanelVisible, "The screen takes the state of the new Agent.");
        Check.False(stage.ShowAgentEnded, "The band stays away.");
        Check.Equal(0, rig.Clients[1].Calls.Count);

        Console.WriteLine("  wpd-read-guard a first read after the restart that fails does not end the start and the loop begins");
    }

    // A client whose state read waits for the test, and ends when the token it was given is cancelled, as a read of the wire does.
    private sealed class TokenFake : FakeClient, IWpdCameraAgentClientV3
    {
        public TaskCompletionSource<WpdV3Reply<WpdV3StateResult>> Gate { get; } = new(TaskCreationOptions.RunContinuationsAsynchronously);
        public bool Entered { get; private set; }
        public CancellationToken Seen { get; private set; }

        public new Task<WpdV3Reply<WpdV3StateResult>> GetStateAsync(CancellationToken cancellationToken = default)
        {
            Entered = true;
            Seen = cancellationToken;
            cancellationToken.Register(() => Gate.TrySetCanceled(cancellationToken));
            return Gate.Task;
        }
    }

    // The loop's token ends the wait for a turn and the wait between reads, not a read that has gone out. The shutdown waits for that read
    // and the token the client was given is not cancelled by it.
    private static async Task ReadGuardShutdownDoesNotCancelARequestInFlightAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-read-guard-shutdown-");
        var client = new TokenFake();
        client.AcceptHello();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        try
        {
            using var loop = new CancellationTokenSource();
            var poll = stage.PollOnceAsync(loop.Token);
            await RestartWaitForAsync(() => client.Entered, "The state read is out.");

            loop.Cancel();
            var shutdown = stage.ShutdownAsync();
            await OneSettleAsync();
            Check.False(client.Seen.IsCancellationRequested, "The token of the read in flight is not cancelled by the end of the loop or by the shutdown.");
            Check.False(poll.IsCompleted, "The read in flight is still waited for.");
            Check.False(shutdown.IsCompleted, "The shutdown waits for the read in flight.");
            Check.Equal(0, client.Calls.Count);

            client.Gate.SetResult(WpdV3Reply<WpdV3StateResult>.Accepted(State("state-initial")));
            await poll;
            await shutdown;
            Check.False(client.Seen.IsCancellationRequested, "The read ended with its answer, not with a cancel.");
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-read-guard a closing screen does not cancel a read in flight and waits for it");
    }

    private static WpdV3StateResult ReadGuardWithoutStopLive(WpdV3StateResult state) => state with
    {
        Presses = [.. state.Presses.Select(press => press.Press == WpdV3Press.StopLive
            ? press with { Allowed = false, Reason = "stop-not-offered" } : press)],
    };

    // While the hand adjustment on the result screen is open, or its remake is under way, the Agent's answers change what the person
    // watches, so the state is read at the short interval. Folded and idle, it is read at the long one. Only the wait changes.
    private static async Task ReadGuardResultAdjustReadsFastAsync()
    {
        var client = new AdjustFake();
        var (stage, root, clock, first) = AdjustStage(client);
        try
        {
            var defaults = new WpdLiveStageOptions();
            var idle = ReadGuardWithoutStopLive(first);
            var shown = idle.Capture.Result!;
            Check.True(defaults.ActivePollInterval < defaults.IdlePollInterval, "The two intervals differ.");

            // No result yet: the long wait.
            Check.Equal(defaults.IdlePollInterval, stage.NextPollInterval);

            await stage.ApplyStateAsync(idle);
            client.Answer = AdjustAnswerFor(shown);
            await OnePollAsync(client, stage, idle);
            Check.True(stage.IsResultPanelVisible && stage.IsAdjustOffered && !stage.IsAdjustExpanded, "The result is on the screen with the adjustment folded.");
            Check.Equal(defaults.IdlePollInterval, stage.NextPollInterval);

            stage.IsAdjustExpanded = true;
            Check.Equal(defaults.ActivePollInterval, stage.NextPollInterval);
            stage.IsAdjustExpanded = false;
            Check.Equal(defaults.IdlePollInterval, stage.NextPollInterval);

            // A remake under way is read at the short interval, folded or not.
            client.Answer = AdjustAnswerFor(shown, serial: 2, status: WpdV3ResultAdjustStatus.Remaking, step: false, reset: false, remake: false);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, idle);
            Check.True(stage.IsAdjustRemaking, "The remake is known from the Agent's answer.");
            Check.Equal(defaults.ActivePollInterval, stage.NextPollInterval);
            stage.IsAdjustExpanded = false;
            Check.Equal(defaults.ActivePollInterval, stage.NextPollInterval);

            // Idle again, and folded by the person: the long wait is back.
            client.Answer = AdjustAnswerFor(shown, serial: 3);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, idle);
            Check.False(stage.IsAdjustRemaking, "The remake is over.");
            Check.Equal(defaults.IdlePollInterval, stage.NextPollInterval);
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-read-guard the state is read at the short interval while the adjustment is open or being remade");
    }
}
