using System.Text.RegularExpressions;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.Hardware;

/// <summary>
/// Contracts for <see cref="WpdCameraAgentLifecycleV2"/> (Issue #351, stage 2) and for what it shares with the stage 1
/// lifecycle: the process host. No real Agent is started: the process is a fake and the client is a fake that answers
/// as a script says. The stage 1 contracts (<see cref="WpdCameraAgentLifecycleContracts"/>) run the same host with the
/// stage 1 agreement and are not changed by this file.
/// </summary>
internal static class WpdCameraAgentLifecycleV2Contracts
{
    private const string AgentFileName = "A0CameraStitcher.WpdCameraAgent.exe";

    public static async Task RunAsync()
    {
        await AVersionMismatchEndsAnAgentNothingWasPressedOnAsync();
        await AnUnexpectedErrorInTheFirstHelloEndsTheStartAndKeepsItsTypeOnlyAsync();
        await AHandStepIsCountedAndTheAgentIsNotKilledAsync();
        await APressWithoutAnAnswerIsCountedBeforeItIsSentAsync();
        await AHandStepThatTheChecksRefuseIsNotCountedAsync();
        await ANewAgentGetsANewClientAsync();
        await TheClosingSendsStopsOnlyAndAtMostThreeAsync();
        await AnAgentThatEndsOnItsOwnIsSeenWhileStartingAndWhileClosingAsync();
        TheResultOfTheFirstHelloIsMappedInOnePlace();
        await BothVersionsHoldTheSameCountsAndDelaysAsync();
        await TheTimeOfAStartAndAStopAnswerIsKeptInMemoryAsync();
        await TheCountsAreCheckedWhenTheHouseIsMadeAsync();
        SourcesKeepToTheirPlaces();
    }

    // ---- the contracts -----------------------------------------------------------------------------

    // (a) An Agent of another version: one hello, nothing else, and the child that nothing was pressed on is ended.
    private static async Task AVersionMismatchEndsAnAgentNothingWasPressedOnAsync()
    {
        using var rig = new RigV2(configure: fake => fake.Hello = HelloMode.VersionMismatch);
        var result = await rig.Lifecycle.EnsureStartedAsync();

        Check.False(result.Succeeded, "the start fails");
        Check.Equal(WpdAgentStartFailure.VersionMismatch, result.Failure);
        Check.Equal("カメラ用のプログラムの版がこのアプリと合いません。アプリを入れ直してください。", result.Message);
        rig.Messages.Add(result.Message);

        var client = rig.Clients[0];
        Check.Equal(1, client.HelloCalls);
        Check.Equal(0, client.StateCalls);
        Check.Equal(0, client.Presses.Count);
        Check.Equal(0, client.StepCalls);
        Check.Equal(1, rig.Launcher.Launches[0].Process.TerminateCalls);
        Check.True(rig.Launcher.Launches[0].Process.Disposed, "the confirmed-gone child's handle is released");
        Check.Equal(WpdAgentLifecyclePhase.StartFailed, rig.Lifecycle.Snapshot.Phase);
        Check.Equal(result.Message, rig.Lifecycle.Snapshot.Message);
        Check.Equal(0, rig.Delays.Count);

        // A child that cannot be confirmed gone is kept, and a later shutdown ends it like any child nothing was pressed on.
        using var stuck = new RigV2(configure: fake => fake.Hello = HelloMode.VersionMismatch);
        stuck.Launcher.TerminateWorks = false;
        var stuckResult = await stuck.Lifecycle.EnsureStartedAsync();
        Check.Equal(WpdAgentStartFailure.VersionMismatch, stuckResult.Failure);
        Check.Equal(WpdAgentLifecyclePhase.Blocked, stuck.Lifecycle.Snapshot.Phase);
        var blocked = await stuck.Lifecycle.EnsureStartedAsync();
        Check.Equal(WpdAgentStartFailure.PreviousChildNotConfirmedStopped, blocked.Failure);
        Check.Equal(1, stuck.Launcher.Launches.Count);
        stuck.Launcher.Launches[0].Process.TerminateWorks = true;
        var shutdown = await stuck.Lifecycle.ShutdownAsync();
        Check.True(shutdown.Completed, "the child nothing was pressed on is ended");
        Check.Equal(0, stuck.Clients[0].Presses.Count);
        Check.Equal(WpdAgentLifecyclePhase.Closed, stuck.Lifecycle.Snapshot.Phase);

        // Every other way the first hello can end is a failure of its own, and none of them presses anything.
        foreach (var (mode, failure) in new[]
        {
            (HelloMode.Refuse, WpdAgentStartFailure.HelloRefused),
            (HelloMode.Broken, WpdAgentStartFailure.AgreementBroken),
            (HelloMode.NoAnswer, WpdAgentStartFailure.NoAnswer),
        })
        {
            using var other = new RigV2(configure: fake => fake.Hello = mode);
            var otherResult = await other.Lifecycle.EnsureStartedAsync();
            Check.Equal(failure, otherResult.Failure);
            Check.Equal(0, other.Clients[0].Presses.Count);
            Check.Equal(1, other.Launcher.Launches[0].Process.TerminateCalls);
            other.Messages.Add(otherResult.Message);
            other.AssertMessagesAreClean();
        }

        rig.AssertMessagesAreClean();
        stuck.AssertMessagesAreClean();
    }

    // (a2) Issue #465 B-3: an error that the first hello does not map to a failure of its own ends the start as a failed
    // start (the child nothing was pressed on is ended, the phase is StartFailed) and a new call starts a new Agent. The
    // diagnostic record keeps the type of the error and never its message. The host is the same for every version, so the
    // stage 3 house is covered by this contract as well.
    private static async Task AnUnexpectedErrorInTheFirstHelloEndsTheStartAndKeepsItsTypeOnlyAsync()
    {
        var mode = HelloMode.Unexpected;
        var log = new WpdAgentDiagnosticLog();
        using var rig = new RigV2(diagnostics: log, configure: fake => fake.Hello = mode);

        var result = await rig.Lifecycle.EnsureStartedAsync();
        Check.False(result.Succeeded, "the start fails");
        Check.Equal(WpdAgentStartFailure.NoAnswer, result.Failure);
        rig.Messages.Add(result.Message);
        Check.False(result.Message.Contains("fixture", StringComparison.Ordinal), "the text of the error is not shown");

        var client = rig.Clients[0];
        Check.Equal(1, client.HelloCalls);
        Check.Equal(0, client.StateCalls);
        Check.Equal(0, client.Presses.Count);
        Check.Equal(0, client.StepCalls);
        Check.Equal(0, rig.Delays.Count);
        var process = rig.Launcher.Launches[0].Process;
        Check.Equal(1, process.TerminateCalls);
        Check.True(process.Disposed, "the confirmed-gone child's handle is released");
        Check.Equal(WpdAgentLifecyclePhase.StartFailed, rig.Lifecycle.Snapshot.Phase);
        Check.Equal(result.Message, rig.Lifecycle.Snapshot.Message);

        // The record holds the type of the error and nothing of its text.
        Check.Equal(1, log.Lines.Count);
        Check.True(log.Lines[0].Contains("InvalidOperationException", StringComparison.Ordinal), "the type of the error is kept");
        var text = rig.Lifecycle.DiagnosticText;
        Check.False(text.Contains("fixture", StringComparison.Ordinal) || text.Contains("Users", StringComparison.Ordinal), "the text of the error is not kept");

        // A new call makes a new Agent that is asked hello only.
        mode = HelloMode.Accept;
        var again = await rig.Lifecycle.EnsureStartedAsync();
        Check.True(again.Succeeded, "a new call starts a new Agent");
        Check.Equal(2, rig.Launcher.Launches.Count);
        Check.Equal(WpdAgentLifecyclePhase.Running, rig.Lifecycle.Snapshot.Phase);
        Check.Equal(0, rig.Clients[1].Presses.Count);
        rig.AssertMessagesAreClean();

        // A record that fails to take the line does not change how the start ends.
        using var unlucky = new RigV2(
            diagnostics: new WpdAgentDiagnosticLog(static _ => throw new InvalidOperationException("The sanitizer failed.")),
            configure: fake => fake.Hello = HelloMode.Unexpected);
        var unluckyResult = await unlucky.Lifecycle.EnsureStartedAsync();
        Check.Equal(WpdAgentStartFailure.NoAnswer, unluckyResult.Failure);
        Check.Equal(WpdAgentLifecyclePhase.StartFailed, unlucky.Lifecycle.Snapshot.Phase);
        Check.Equal(1, unlucky.Launcher.Launches[0].Process.TerminateCalls);
        unlucky.Messages.Add(unluckyResult.Message);
        unlucky.AssertMessagesAreClean();
    }

    // (b) One hand step is a press for the host: the Agent is never killed after it.
    private static async Task AHandStepIsCountedAndTheAgentIsNotKilledAsync()
    {
        using (var rig = new RigV2(configure: fake => fake.StateAt = _ => StateOf(WpdCameraState.Stopped, stopAllowed: false)))
        {
            var client = (await rig.Lifecycle.EnsureStartedAsync()).Client!;
            Check.False(rig.Lifecycle.Snapshot.PressAttempted, "nothing was pressed yet");
            var step = await client.StepPositionAsync("CAM-B", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0);
            Check.True(step.Succeeded, "the hand step is accepted");
            Check.True(rig.Lifecycle.Snapshot.PressAttempted, "the hand step is counted");

            var process = rig.Launcher.Launches[0].Process;
            var shutdown = await rig.Lifecycle.ShutdownAsync();
            Check.True(shutdown.Completed, "the stop is confirmed");
            Check.Equal(0, process.TerminateCalls);
            Check.True(process.Disposed, "the handle is released");
            Check.True(rig.Clients[0].Presses.SequenceEqual([WpdV2Press.StopLive]), "a stop was asked for, and nothing else");
            Check.Equal(WpdAgentLifecyclePhase.Closed, rig.Lifecycle.Snapshot.Phase);
            rig.AssertMessagesAreClean();
        }

        // The stop is asked for and never confirmed: the Agent is left alone, nothing replaces it, and a later
        // explicit shutdown that sees the live view over completes without a kill.
        using (var rig = new RigV2(configure: fake => fake.StateAt = _ => StateOf(WpdCameraState.Live, stopAllowed: false)))
        {
            var client = (await rig.Lifecycle.EnsureStartedAsync()).Client!;
            await client.StepPositionAsync("CAM-B", WpdV2StepDirection.Right, WpdV2StepSize.Coarse, 0);
            var process = rig.Launcher.Launches[0].Process;

            var first = await rig.Lifecycle.ShutdownAsync();
            Check.False(first.Completed, "the stop is not confirmed");
            Check.Equal(WpdAgentLifecyclePhase.Blocked, rig.Lifecycle.Snapshot.Phase);
            Check.Equal(0, process.TerminateCalls);
            Check.False(process.Disposed, "the handle is kept while the Agent may hold a session");
            rig.Messages.Add(first.Message);

            var blocked = await rig.Lifecycle.EnsureStartedAsync();
            Check.Equal(WpdAgentStartFailure.PreviousChildNotConfirmedStopped, blocked.Failure);
            Check.Equal(1, rig.Launcher.Launches.Count);

            rig.Clients[0].StateAt = _ => StateOf(WpdCameraState.Stopped, stopAllowed: false);
            var second = await rig.Lifecycle.ShutdownAsync();
            Check.True(second.Completed, "the second attempt completes");
            Check.Equal(0, process.TerminateCalls);
            Check.True(process.Disposed, "the handle is released");
            rig.AssertMessagesAreClean();
        }
    }

    // (c) A press and a hand step that got no answer are counted, and they are counted before they are sent.
    private static async Task APressWithoutAnAnswerIsCountedBeforeItIsSentAsync()
    {
        foreach (var useStep in new[] { false, true })
        {
            using var rig = new RigV2(configure: agent =>
            {
                agent.PressAnswer = (_, _) => PressMode.NoAnswer;
                agent.StepAnswer = PressMode.NoAnswer;
                agent.StateAt = _ => StateOf(WpdCameraState.Stopped, stopAllowed: false);
            });
            var client = (await rig.Lifecycle.EnsureStartedAsync()).Client!;
            var fake = rig.Clients[0];
            var countedWhenSent = false;
            fake.OnSend = () => countedWhenSent = rig.Lifecycle.Snapshot.PressAttempted;

            if (useStep)
            {
                await Check.ThrowsAsync<IOException>(() => client.StepPositionAsync("CAM-B", WpdV2StepDirection.Up, WpdV2StepSize.Fine, 0));
            }
            else
            {
                await Check.ThrowsAsync<IOException>(() => client.PressAsync(WpdV2Press.StartLive));
            }

            Check.True(countedWhenSent, "the press was already counted when it was sent");
            Check.True(rig.Lifecycle.Snapshot.PressAttempted, "an unanswered press is counted");

            fake.OnSend = null;
            fake.PressAnswer = (press, _) => press == WpdV2Press.StopLive ? PressMode.Accept : PressMode.NoAnswer;
            var shutdown = await rig.Lifecycle.ShutdownAsync();
            Check.True(shutdown.Completed, "the stop is confirmed");
            Check.Equal(0, rig.Launcher.Launches[0].Process.TerminateCalls);
            Check.True(fake.Presses.Contains(WpdV2Press.StopLive), "a stop was asked for");
            rig.AssertMessagesAreClean();
        }

        // Once the end of an idle child is decided, nothing is pressed on it any more, a hand step included.
        using var stuck = new RigV2();
        stuck.Launcher.TerminateWorks = false;
        var stuckClient = (await stuck.Lifecycle.EnsureStartedAsync()).Client!;
        var stuckShutdown = await stuck.Lifecycle.ShutdownAsync();
        Check.False(stuckShutdown.Completed, "an Agent that is not confirmed ended blocks the shutdown");
        Check.Equal(WpdAgentLifecyclePhase.Blocked, stuck.Lifecycle.Snapshot.Phase);
        await Check.ThrowsAsync<InvalidOperationException>(() => stuckClient.PressAsync(WpdV2Press.StartLive));
        await Check.ThrowsAsync<InvalidOperationException>(
            () => stuckClient.StepPositionAsync("CAM-B", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0));
        Check.Equal(0, stuck.Clients[0].Presses.Count);
        Check.Equal(0, stuck.Clients[0].StepCalls);
        stuck.Messages.Add(stuckShutdown.Message);
        stuck.AssertMessagesAreClean();
    }

    // A hand step that the checks refuse is not sent, so it is not a press: nothing reached the Agent, the child is
    // still one that nothing was pressed on, and no press ID is used for it.
    private static async Task AHandStepThatTheChecksRefuseIsNotCountedAsync()
    {
        using var rig = new RigV2();
        var client = (await rig.Lifecycle.EnsureStartedAsync()).Client!;
        var fake = rig.Clients[0];

        // The reference camera is not movable, an alias that was not registered, a serial below zero.
        foreach (var (alias, serial) in new[] { ("CAM-A", 0), ("CAM-Z", 0), ("CAM-B", -1) })
        {
            await Check.ThrowsAsync<HardwareProtocolViolationException>(
                () => client.StepPositionAsync(alias, WpdV2StepDirection.Left, WpdV2StepSize.Fine, serial));
            Check.False(rig.Lifecycle.Snapshot.PressAttempted, "a refused step is not counted");
        }

        Check.Equal(0, fake.StepCalls);

        // Nothing was pressed, so the idle child is ended at the close like any child nothing was pressed on.
        var shutdown = await rig.Lifecycle.ShutdownAsync();
        Check.True(shutdown.Completed, "the close completes");
        Check.Equal(1, rig.Launcher.Launches[0].Process.TerminateCalls);
        Check.Equal(0, fake.Presses.Count);

        // A step that passes the checks is counted, and it is sent.
        using var passing = new RigV2();
        var passingClient = (await passing.Lifecycle.EnsureStartedAsync()).Client!;
        await passingClient.StepPositionAsync("CAM-B", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0);
        Check.True(passing.Lifecycle.Snapshot.PressAttempted, "a step that is sent is counted");
        Check.Equal(1, passing.Clients[0].StepCalls);
    }

    // (d) A client is made for one Agent process only. A new Agent gets a new client, a new press history and a new generation.
    private static async Task ANewAgentGetsANewClientAsync()
    {
        using var rig = new RigV2();
        var first = await rig.Lifecycle.EnsureStartedAsync();
        var again = await rig.Lifecycle.EnsureStartedAsync();
        Check.True(ReferenceEquals(first.Client, again.Client), "a running Agent keeps its client");
        Check.Equal(1, rig.Clients.Count);
        Check.Equal(1L, rig.Lifecycle.Snapshot.Generation);

        await first.Client!.PressAsync(WpdV2Press.StartLive);
        Check.True(rig.Lifecycle.Snapshot.PressAttempted, "the press is counted");
        var oldProcess = rig.Launcher.Launches[0].Process;
        oldProcess.Exit(7);
        Check.Equal(WpdAgentLifecyclePhase.Exited, rig.Lifecycle.Snapshot.Phase);
        Check.Equal(1, rig.Clients.Count);

        var replaced = await rig.Lifecycle.EnsureStartedAsync();
        Check.True(replaced.Succeeded, "the replacement starts");
        Check.Equal(2, rig.Launcher.Launches.Count);
        Check.Equal(2, rig.Clients.Count);
        Check.False(ReferenceEquals(first.Client, replaced.Client), "the client is made again");
        Check.False(ReferenceEquals(rig.Clients[0], rig.Clients[1]), "the second client is another object");
        Check.False(ReferenceEquals(rig.Transports[0], rig.Transports[1]), "the second client has its own transport");
        Check.True(
            rig.Launcher.Launches[0].Arguments[1] != rig.Launcher.Launches[1].Arguments[1],
            "the pipe name is new for the new process");
        Check.Equal(rig.Launcher.Launches[1].Arguments[1], rig.TransportRequests[1].PipeName);
        Check.Equal(rig.Launcher.Launches[1].Process.Id, rig.TransportRequests[1].AgentProcessId);
        Check.Equal(2L, rig.Lifecycle.Snapshot.Generation);
        Check.False(rig.Lifecycle.Snapshot.PressAttempted, "the new Agent has no press history");
        Check.Equal(1, rig.Clients[1].HelloCalls);
        Check.Equal(0, rig.Clients[1].Presses.Count);
        Check.Equal(1, rig.Clients[0].Presses.Count);
        Check.Equal(1, rig.Clients[0].HelloCalls);
        Check.True(oldProcess.Disposed, "the old handle is released");
        Check.Equal(0, oldProcess.TerminateCalls);
        rig.AssertMessagesAreClean();
    }

    // (e) The closing sends stops only, and at most three. A start and a hand step are the person's presses alone.
    private static async Task TheClosingSendsStopsOnlyAndAtMostThreeAsync()
    {
        // The live view never ends and a stop is always allowed: exactly the limit.
        using (var rig = new RigV2(
                   options: new WpdAgentLifecycleOptions { StartupAttempts = 4, StopPollAttempts = 12, MaxStopPresses = 3 },
                   configure: fake => fake.StateAt = _ => StateOf(WpdCameraState.Live, stopAllowed: true)))
        {
            var client = (await rig.Lifecycle.EnsureStartedAsync()).Client!;
            await client.PressAsync(WpdV2Press.StartLive);
            await client.StepPositionAsync("CAM-B", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0);
            var fake = rig.Clients[0];
            Check.Equal(3, WpdCameraAgentLifetimeV2.MaximumStopPressesPerShutdown);

            var shutdown = await rig.Lifecycle.ShutdownAsync();
            Check.False(shutdown.Completed, "the live view never ended");
            Check.Equal(3, fake.Presses.Count(press => press == WpdV2Press.StopLive));
            Check.Equal(1, fake.Presses.Count(press => press == WpdV2Press.StartLive));
            Check.Equal(1, fake.StepCalls);
            Check.Equal(4, fake.Presses.Count);
            Check.Equal(0, rig.Launcher.Launches[0].Process.TerminateCalls);
            Check.Equal(11, fake.StateCalls);
            Check.Equal(WpdAgentLifecyclePhase.Blocked, rig.Lifecycle.Snapshot.Phase);
        }

        // The number of stops the host's options give is the number that is sent.
        using (var rig = new RigV2(
                   options: new WpdAgentLifecycleOptions { StartupAttempts = 4, StopPollAttempts = 12, MaxStopPresses = 1 },
                   configure: fake => fake.StateAt = _ => StateOf(WpdCameraState.Live, stopAllowed: true)))
        {
            var client = (await rig.Lifecycle.EnsureStartedAsync()).Client!;
            await client.PressAsync(WpdV2Press.StartLive);
            await rig.Lifecycle.ShutdownAsync();
            Check.Equal(1, rig.Clients[0].Presses.Count(press => press == WpdV2Press.StopLive));
        }

        // A refused stop is the Agent's answer: it is not sent again, the state is read and waited on.
        using (var rig = new RigV2(
                   options: new WpdAgentLifecycleOptions { StartupAttempts = 4, StopPollAttempts = 8, MaxStopPresses = 3 },
                   configure: fake =>
                   {
                       fake.PressAnswer = (press, _) => press == WpdV2Press.StopLive ? PressMode.Refuse : PressMode.Accept;
                       fake.StateAt = _ => StateOf(WpdCameraState.Live, stopAllowed: true);
                   }))
        {
            var client = (await rig.Lifecycle.EnsureStartedAsync()).Client!;
            await client.PressAsync(WpdV2Press.StartLive);
            var shutdown = await rig.Lifecycle.ShutdownAsync();
            Check.False(shutdown.Completed, "a refused stop does not end the live view");
            Check.Equal(1, rig.Clients[0].Presses.Count(press => press == WpdV2Press.StopLive));
            Check.Equal(7, rig.Clients[0].StateCalls);
        }
    }

    // The process ends on its own: while the first hello is waited for, and while the stop is waited for. Both are seen
    // through the process's own state, so an Agent that ended is never waited on to the end and never ended again.
    private static async Task AnAgentThatEndsOnItsOwnIsSeenWhileStartingAndWhileClosingAsync()
    {
        using (var rig = new RigV2(configure: fake => fake.Hello = HelloMode.NoAnswer))
        {
            rig.OnDelay = () =>
            {
                if (rig.Delays.Count == 2)
                {
                    rig.Launcher.Launches[0].Process.Exit(3);
                }
            };
            var result = await rig.Lifecycle.EnsureStartedAsync();
            Check.Equal(WpdAgentStartFailure.ExitedDuringStart, result.Failure);
            Check.True(result.Message.Contains("終了コード 3", StringComparison.Ordinal), "the exit code is in the sentence");
            Check.Equal(0, rig.Launcher.Launches[0].Process.TerminateCalls);
            Check.True(rig.Clients[0].HelloCalls < RigV2.DefaultOptions.StartupAttempts, "the wait for the hello ended when the process did");
            Check.Equal(WpdAgentLifecyclePhase.StartFailed, rig.Lifecycle.Snapshot.Phase);
            rig.Messages.Add(result.Message);
            rig.AssertMessagesAreClean();
        }

        using (var rig = new RigV2(configure: fake => fake.StateAt = _ => StateOf(WpdCameraState.Live, stopAllowed: false)))
        {
            var client = (await rig.Lifecycle.EnsureStartedAsync()).Client!;
            await client.PressAsync(WpdV2Press.StartLive);
            var process = rig.Launcher.Launches[0].Process;
            var delaysBefore = rig.Delays.Count;
            rig.OnDelay = () =>
            {
                if (rig.Delays.Count == delaysBefore + 2)
                {
                    process.Exit(0);
                }
            };

            var shutdown = await rig.Lifecycle.ShutdownAsync();
            Check.True(shutdown.Completed, "an Agent that ended has nothing left open");
            Check.Equal(WpdAgentLifecyclePhase.Closed, rig.Lifecycle.Snapshot.Phase);
            Check.Equal(0, process.TerminateCalls);
            Check.True(process.Disposed, "the handle is released");
            Check.True(rig.Clients[0].StateCalls < RigV2.DefaultOptions.StopPollAttempts, "the wait for the stop ended when the process did");
            rig.AssertMessagesAreClean();
        }
    }

    private static void TheResultOfTheFirstHelloIsMappedInOnePlace()
    {
        var expected = new Dictionary<WpdAgentHandshakeResultV2, WpdAgentStartFailure>
        {
            [WpdAgentHandshakeResultV2.Ready] = WpdAgentStartFailure.None,
            [WpdAgentHandshakeResultV2.ExitedDuringStart] = WpdAgentStartFailure.ExitedDuringStart,
            [WpdAgentHandshakeResultV2.NoAnswer] = WpdAgentStartFailure.NoAnswer,
            [WpdAgentHandshakeResultV2.PeerNotVerified] = WpdAgentStartFailure.PeerNotVerified,
            [WpdAgentHandshakeResultV2.HelloRefused] = WpdAgentStartFailure.HelloRefused,
            [WpdAgentHandshakeResultV2.VersionMismatch] = WpdAgentStartFailure.VersionMismatch,
            [WpdAgentHandshakeResultV2.AgreementBroken] = WpdAgentStartFailure.AgreementBroken,
        };

        // Every value of the result has a row, and no two values share a failure.
        var all = Enum.GetValues<WpdAgentHandshakeResultV2>();
        Check.Equal(all.Length, expected.Count);
        Check.Equal(all.Length, expected.Values.Distinct().Count());
        foreach (var result in all)
        {
            Check.Equal(expected[result], WpdAgentTalkV2.ToStartFailure(result));
        }

        Check.Throws<ArgumentOutOfRangeException>(() => WpdAgentTalkV2.ToStartFailure((WpdAgentHandshakeResultV2)999));
        Check.True(
            Enum.GetValues<WpdAgentHandshakeResultV2>().Count(result => WpdAgentTalkV2.ToStartFailure(result) == WpdAgentStartFailure.VersionMismatch) == 1,
            "only a mismatch of versions is reported as one");
    }

    // The two versions are given the same options, and the same fake process and options give the same counts and
    // delays: the answerless hello and the wait for the stop. A change to the values of one version alone shows here.
    private static async Task BothVersionsHoldTheSameCountsAndDelaysAsync()
    {
        var defaults = new WpdAgentLifecycleOptions();
        Check.Equal(12, defaults.StartupAttempts);
        Check.Equal(TimeSpan.FromMilliseconds(250), defaults.StartupRetryDelay);
        Check.Equal(60, defaults.StopPollAttempts);
        Check.Equal(TimeSpan.FromMilliseconds(500), defaults.StopPollDelay);
        Check.Equal(3, defaults.MaxStopPresses);

        var v1 = await MeasureStageOneAsync();
        var v2 = await MeasureStageTwoAsync();

        Check.Equal(defaults.StartupAttempts, v1.HelloTries);
        Check.Equal(defaults.StartupAttempts, v2.HelloTries);
        Check.True(
            v1.StartupDelays.SequenceEqual(Enumerable.Repeat(defaults.StartupRetryDelay, defaults.StartupAttempts - 1)),
            "the stage 1 hello waits the default time between its tries");
        Check.True(v1.StartupDelays.SequenceEqual(v2.StartupDelays), "both versions wait the same between hello tries");

        Check.Equal(defaults.StopPollAttempts, v1.StopDelays.Count);
        Check.True(
            v1.StopDelays.SequenceEqual(Enumerable.Repeat(defaults.StopPollDelay, defaults.StopPollAttempts)),
            "the stage 1 wait for the stop waits the default time at every turn");
        Check.True(v1.StopDelays.SequenceEqual(v2.StopDelays), "both versions wait the same for the stop");
        Check.Equal(v1.StateReads, v2.StateReads);
        Check.Equal(defaults.StopPollAttempts - 1, v2.StateReads);
        Check.Equal(v1.Stops, v2.Stops);
        Check.Equal(1, v2.Stops);
    }

    // The Agent answers no hello for the whole start; then it answers, a person presses once, and the live view
    // never ends and no further stop is allowed, so the wait for the stop runs to its last turn.
    private static async Task<Measure> MeasureStageOneAsync()
    {
        using var folder = new AppFolder();
        var delays = new List<TimeSpan>();
        var client = new FakeClientV1 { Hello = HelloMode.NoAnswer };
        var lifecycle = new WpdCameraAgentLifecycle(
            folder.BaseDirectory, folder.AgentPath, new FakeLauncher(), AppFolder.ParentIdentity,
            WpdCameraAgentLaunch.NewPipeName, static (_, _) => new SilentTransport(), _ => client,
            (span, _) => Record(delays, span), new WpdAgentLifecycleOptions());

        var failed = await lifecycle.EnsureStartedAsync();
        Check.Equal(WpdAgentStartFailure.NoAnswer, failed.Failure);
        var helloTries = client.HelloCalls;
        var startupDelays = delays.ToList();

        client.Hello = HelloMode.Accept;
        var started = await lifecycle.EnsureStartedAsync();
        await started.Client!.PressAsync(WpdPress.StartLive);
        delays.Clear();
        await lifecycle.ShutdownAsync();
        return new Measure(helloTries, startupDelays, delays.ToList(), client.StateCalls, client.Presses.Count(press => press == WpdPress.StopLive));
    }

    private static async Task<Measure> MeasureStageTwoAsync()
    {
        using var folder = new AppFolder();
        var delays = new List<TimeSpan>();
        var client = new FakeClientV2
        {
            Hello = HelloMode.NoAnswer,
            StateAt = _ => StateOf(WpdCameraState.Live, stopAllowed: false),
        };
        var lifecycle = new WpdCameraAgentLifecycleV2(
            folder.BaseDirectory, folder.AgentPath, new FakeLauncher(), AppFolder.ParentIdentity,
            WpdCameraAgentLaunch.NewPipeName, static (_, _) => new SilentTransport(), _ => client,
            (span, _) => Record(delays, span), new WpdAgentLifecycleOptions());

        var failed = await lifecycle.EnsureStartedAsync();
        Check.Equal(WpdAgentStartFailure.NoAnswer, failed.Failure);
        var helloTries = client.HelloCalls;
        var startupDelays = delays.ToList();

        client.Hello = HelloMode.Accept;
        var started = await lifecycle.EnsureStartedAsync();
        await started.Client!.PressAsync(WpdV2Press.StartLive);
        delays.Clear();
        await lifecycle.ShutdownAsync();
        return new Measure(helloTries, startupDelays, delays.ToList(), client.StateCalls, client.Presses.Count(press => press == WpdV2Press.StopLive));
    }

    private static Task Record(List<TimeSpan> delays, TimeSpan span)
    {
        delays.Add(span);
        return Task.CompletedTask;
    }

    private sealed record Measure(int HelloTries, List<TimeSpan> StartupDelays, List<TimeSpan> StopDelays, int StateReads, int Stops);

    // The answer time of a press is kept as a number of milliseconds and nothing else, in a place of its own: the latest
    // few of each kind, after the Agent's lines, each marked as the app's own.
    private static async Task TheTimeOfAStartAndAStopAnswerIsKeptInMemoryAsync()
    {
        var log = new WpdAgentDiagnosticLog();
        using var rig = new RigV2(
            diagnostics: log,
            configure: fake =>
            {
                fake.PressAnswer = (press, _) => press == WpdV2Press.StopLive ? PressMode.Refuse : PressMode.Accept;
                fake.StateAt = _ => StateOf(WpdCameraState.Stopped, stopAllowed: false);
            });
        Check.Equal(string.Empty, rig.Lifecycle.DiagnosticText);
        var client = (await rig.Lifecycle.EnsureStartedAsync()).Client!;
        await client.PressAsync(WpdV2Press.StartLive);
        await client.PressAsync(WpdV2Press.StopLive);
        await client.StepPositionAsync("CAM-B", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0);

        var lines = rig.Lifecycle.DiagnosticText.Split('\n');
        Check.Equal(2, lines.Length);
        Check.True(Regex.IsMatch(lines[0], "^app: StartLive answered in [0-9]+ ms$"), "the first line is the start answer time");
        Check.True(Regex.IsMatch(lines[1], "^app: StopLive answered in [0-9]+ ms$"), "a refused stop is an answer too");
        Check.Equal(0, log.Lines.Count);

        // A press that got no answer has no answer time.
        rig.Clients[0].PressAnswer = (_, _) => PressMode.NoAnswer;
        await Check.ThrowsAsync<IOException>(() => client.PressAsync(WpdV2Press.StartLive));
        Check.Equal(2, rig.Lifecycle.DiagnosticText.Split('\n').Length);

        // Only the latest few of each kind are kept, and the Agent's own lines keep their room: a full standard
        // error record neither loses an answer time nor is crowded by one.
        rig.Clients[0].PressAnswer = (_, _) => PressMode.Accept;
        for (var index = 0; index < 12; index++)
        {
            await client.PressAsync(WpdV2Press.StartLive);
        }

        for (var index = 0; index < WpdAgentDiagnosticLog.MaximumLines + 20; index++)
        {
            log.Append($"agent line {index}");
        }

        var text = rig.Lifecycle.DiagnosticText;
        var kept = text.Split('\n');
        Check.Equal(WpdAgentDiagnosticLog.MaximumLines + 2 + WpdAgentAnswerTimes.MaximumPerKind + 1, kept.Length);
        Check.Equal(WpdAgentAnswerTimes.MaximumPerKind, kept.Count(line => line.StartsWith("app: StartLive answered in ", StringComparison.Ordinal)));
        Check.Equal(1, kept.Count(line => line.StartsWith("app: StopLive answered in ", StringComparison.Ordinal)));
        Check.True(kept.Take(kept.Length - WpdAgentAnswerTimes.MaximumPerKind - 1).All(line => !line.StartsWith("app: ", StringComparison.Ordinal)), "the app's lines come after the Agent's");
        Check.True(
            kept.Where(line => line.StartsWith("app: ", StringComparison.Ordinal))
                .All(line => Regex.IsMatch(line, "^app: (StartLive|StopLive) answered in [0-9]+ ms$")),
            "the app's lines hold the kind of press and a number only");

        // The production constructor starts nothing, and its text is empty until something is recorded.
        using var production = new AppFolder();
        await using var lifecycle = new WpdCameraAgentLifecycleV2(production.BaseDirectory, production.AgentPath);
        var snapshot = lifecycle.Snapshot;
        Check.Equal(WpdAgentLifecyclePhase.NotStarted, snapshot.Phase);
        Check.Equal(0L, snapshot.Generation);
        Check.False(snapshot.PressAttempted, "nothing was pressed");
        Check.Equal(string.Empty, lifecycle.DiagnosticText);
        Check.True((await lifecycle.ShutdownAsync()).Completed, "closing a never-started lifecycle completes");
    }

    private static async Task TheCountsAreCheckedWhenTheHouseIsMadeAsync()
    {
        using var folder = new AppFolder();
        WpdCameraAgentLifecycleV2 Make(WpdAgentLifecycleOptions options) => new(
            folder.BaseDirectory, folder.AgentPath, new FakeLauncher(), AppFolder.ParentIdentity,
            WpdCameraAgentLaunch.NewPipeName, static (_, _) => new SilentTransport(), static _ => new FakeClientV2(),
            static (_, _) => Task.CompletedTask, options);

        await using var accepted = Make(new WpdAgentLifecycleOptions());
        await using var lowest = Make(new WpdAgentLifecycleOptions { MaxStopPresses = 1 });
        Check.Throws<ArgumentOutOfRangeException>(() => Make(new WpdAgentLifecycleOptions { MaxStopPresses = 4 }));
        Check.Throws<ArgumentOutOfRangeException>(() => Make(new WpdAgentLifecycleOptions { MaxStopPresses = 0 }));
        Check.Throws<ArgumentOutOfRangeException>(() => Make(new WpdAgentLifecycleOptions { StartupAttempts = 0 }));
        Check.Throws<ArgumentOutOfRangeException>(() => Make(new WpdAgentLifecycleOptions { StopPollAttempts = 0 }));
        Check.Throws<ArgumentNullException>(() => Make(null!));
    }

    private static void SourcesKeepToTheirPlaces()
    {
        var host = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "sources", "WpdCameraAgentLifecycle.cs"));
        var house = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "sources", "WpdCameraAgentLifecycleV2.cs"));

        // The host does not know a version: it names no stage 2 type, and it asks the version's talk for the hello
        // and the stop in one place each.
        Check.Equal(0, Regex.Matches(host, @"Wpd\w*V2\w*").Count);
        Check.Equal(1, CountOccurrences(host, "_talk.HandshakeAsync("));
        Check.Equal(1, CountOccurrences(host, "_talk.StopAndWaitAsync("));
        var shutdownStart = host.IndexOf("public async Task<WpdAgentShutdownResult> ShutdownAsync(", StringComparison.Ordinal);
        var shutdownEnd = host.IndexOf("public async ValueTask DisposeAsync()", StringComparison.Ordinal);
        Check.True(shutdownStart > 0 && shutdownEnd > shutdownStart, "the host's shutdown was found");
        Check.True(
            host.IndexOf("_talk.StopAndWaitAsync(", StringComparison.Ordinal) is var stopAt && stopAt > shutdownStart && stopAt < shutdownEnd,
            "the stop is asked for only from the shutdown");

        // The stage 2 talk sends the hello and the stop through the lifetime, in one place each, and starts nothing.
        Check.Equal(1, CountOccurrences(house, "WpdCameraAgentLifetimeV2.HandshakeAsync("));
        Check.Equal(1, CountOccurrences(house, "WpdCameraAgentLifetimeV2.StopAndWaitAsync("));
        Check.Equal(1, CountOccurrences(house, "inner.PressAsync("));
        Check.Equal(1, CountOccurrences(house, "inner.StepPositionAsync("));
        Check.Equal(1, CountOccurrences(house, "inner.HelloAsync("));
        Check.Equal(2, CountOccurrences(house, "CountBeforeSending();"));
        Check.False(house.Contains("WpdV2Press.StartLive", StringComparison.Ordinal), "the house starts no live view");
        Check.False(house.Contains("WpdV2Press.StepPosition", StringComparison.Ordinal), "the house moves no camera");
        Check.False(house.Contains(".Kill(", StringComparison.Ordinal) || house.Contains("TryTerminate", StringComparison.Ordinal), "the house ends no process");
        Check.False(house.Contains("ProcessStartInfo", StringComparison.Ordinal), "the house starts no process");
        Check.Equal(1, CountOccurrences(house, "WpdCameraAgentProtocolV2"));
        Check.Equal(1, CountOccurrences(house, "WpdCameraAgentProtocolV2Codec.ValidateStepPosition("));

        // The two versions get their counts, delays and connect time from one place each: the same options type with its
        // own defaults, never a value written for one version, and the one connect time. The talk is not handed the
        // host's options through another way, so the text of the stage 1 talk stays as it was.
        foreach (var source in new[] { host, house })
        {
            // The one place that makes the options is the plain constructor with nothing set, handed on as it is: any other
            // way to write them (an initializer after the parentheses, a copy with changed values, a target-typed new)
            // either changes the count of the first line or adds one of the next two.
            Check.Equal(1, Regex.Matches(source, @"new WpdAgentLifecycleOptions\b").Count);
            Check.Equal(1, Regex.Matches(source, @"new WpdAgentLifecycleOptions\(\)\s*,").Count);
            Check.Equal(0, Regex.Matches(source, @"\bwith\s*\{").Count);
            Check.Equal(0, Regex.Matches(source, @"\bnew\s*\(\s*\)\s*\{").Count);
            Check.Equal(1, CountOccurrences(source, "connectTimeout: WpdCameraAgentLaunch.PipeConnectTimeout"));
        }

        // The count of presses is decided in the host's run: the host ends a child through it, and the stage 2 file
        // never reaches it.
        Check.Equal(2, CountOccurrences(host, "TryBeginEnding("));
        Check.Equal(0, CountOccurrences(house, "TryBeginEnding("));

        // The result of the first hello is written as a failure of the start in one function.
        Check.Equal(1, CountOccurrences(house, "WpdAgentStartFailure.VersionMismatch"));
        Check.Equal(1, CountOccurrences(house, "ToStartFailure(result)"));
    }

    private static int CountOccurrences(string text, string value)
    {
        var count = 0;
        var index = 0;
        while ((index = text.IndexOf(value, index, StringComparison.Ordinal)) >= 0)
        {
            count++;
            index += value.Length;
        }

        return count;
    }

    // ---- fakes ---------------------------------------------------------------------------------------

    private static WpdV2StateResult StateOf(WpdCameraState camera, bool stopAllowed) => new()
    {
        Cameras =
        [
            new WpdCameraStatus { Alias = "CAM-A", State = camera, FrameCount = 0, FrameAgeMs = null, FailureText = string.Empty },
            new WpdCameraStatus { Alias = "CAM-B", State = camera, FrameCount = 0, FrameAgeMs = null, FailureText = string.Empty },
        ],
        Presses =
        [
            new WpdV2PressStatus { Press = WpdV2Press.StartLive, Allowed = false, Reason = "not now" },
            new WpdV2PressStatus { Press = WpdV2Press.StopLive, Allowed = stopAllowed, Reason = stopAllowed ? string.Empty : "not now" },
            new WpdV2PressStatus { Press = WpdV2Press.StepPosition, Allowed = false, Reason = "not now" },
        ],
        Composite = new WpdV2Composite
        {
            Status = WpdV2CompositeStatus.Unavailable,
            Unconfirmed = true,
            FrameNumber = 0,
            Rows = [new WpdV2CompositeRow { Kind = "unconfirmed", Text = "unconfirmed" }],
        },
        Placement = new WpdV2Placement { Source = WpdV2PlacementSource.None, Serial = 0 },
        Level = [],
        StepCameras = [new WpdV2StepCamera { Alias = "CAM-B", Text = "the other video" }],
    };

    private enum HelloMode
    {
        Accept,
        Refuse,
        Broken,
        VersionMismatch,
        NoAnswer,

        /// <summary>The first hello throws an error that is none of the kinds the hello maps (here an invalid operation).</summary>
        Unexpected,
    }

    private enum PressMode
    {
        Accept,
        Refuse,
        NoAnswer,
    }

    private sealed class SilentTransport : IHardwareCameraAgentTransport
    {
        public Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default) =>
            throw new InvalidOperationException("A fake client does not use its transport.");
    }

    private sealed class FakeProcess(int id) : IWpdAgentProcess
    {
        private bool _exited;
        private int? _exitCode;

        public int Id { get; } = id;

        public bool HasExited => _exited;

        public int? ExitCode => _exited ? _exitCode : null;

        public bool TerminateWorks { get; set; } = true;

        public int TerminateCalls { get; private set; }

        public bool Disposed { get; private set; }

        public void Exit(int code)
        {
            _exited = true;
            _exitCode = code;
        }

        public bool TryTerminate(TimeSpan wait)
        {
            TerminateCalls++;
            if (TerminateWorks)
            {
                Exit(-1);
            }

            return _exited;
        }

        public void Dispose() => Disposed = true;
    }

    private sealed record LaunchRecord(string ExecutablePath, IReadOnlyList<string> Arguments, FakeProcess Process);

    private sealed class FakeLauncher : IWpdAgentProcessLauncher
    {
        private int _nextProcessId = 7000;

        public List<LaunchRecord> Launches { get; } = [];

        public bool TerminateWorks { get; set; } = true;

        public IWpdAgentProcess Start(string executablePath, IReadOnlyList<string> arguments)
        {
            var process = new FakeProcess(_nextProcessId++) { TerminateWorks = TerminateWorks };
            Launches.Add(new LaunchRecord(executablePath, arguments.ToArray(), process));
            return process;
        }
    }

    /// <summary>An Agent of stage 2 as a client sees it. Its answers follow the script; every call is recorded.</summary>
    private sealed class FakeClientV2 : IWpdCameraAgentClientV2
    {
        private WpdV2HelloResult? _accepted;
        private bool _mismatch;
        private bool _distrusted;

        public HelloMode Hello { get; set; } = HelloMode.Accept;

        public Func<int, WpdV2StateResult> StateAt { get; set; } = _ => StateOf(WpdCameraState.Stopped, stopAllowed: false);

        public Func<WpdV2Press, int, PressMode> PressAnswer { get; set; } = static (_, _) => PressMode.Accept;

        public PressMode StepAnswer { get; set; } = PressMode.Accept;

        public Action? OnSend { get; set; }

        public int HelloCalls { get; private set; }

        public int StateCalls { get; private set; }

        public int StepCalls { get; private set; }

        public List<WpdV2Press> Presses { get; } = [];

        public IReadOnlyList<string> RegisteredAliases => _accepted?.Cameras ?? [];

        public WpdV2HelloResult? AcceptedHello => _accepted;

        public bool IsDistrusted => _distrusted;

        public bool IsVersionMismatch => _mismatch;

        public Task<WpdCameraAgentReply<WpdV2HelloResult>> HelloAsync(CancellationToken cancellationToken = default)
        {
            HelloCalls++;
            switch (Hello)
            {
                case HelloMode.NoAnswer:
                    throw new IOException("The pipe is not there yet.");
                case HelloMode.Unexpected:
                    throw new InvalidOperationException("fixture text with C:\\Users\\fixture-user\\fixture.json");
                case HelloMode.VersionMismatch:
                    _mismatch = true;
                    throw new HardwareProtocolViolationException("WpdDualProtocolRequired", "The Agent does not speak this version.");
                case HelloMode.Broken:
                    _distrusted = true;
                    throw new HardwareProtocolViolationException("InvalidFieldType", "The answer is not in the agreed form.");
                case HelloMode.Refuse:
                    return Task.FromResult(WpdCameraAgentReply<WpdV2HelloResult>.Refused(Refusal()));
            }

            _accepted = new WpdV2HelloResult
            {
                Stage = 2,
                Cameras = ["CAM-A", "CAM-B"],
                Presses = ["StartLive", "StopLive", "StepPosition"],
                MovableCameras = ["CAM-B"],
                Sizes =
                [
                    new WpdV2StepSizeText { Size = WpdV2StepSize.Fine, Text = "fine" },
                    new WpdV2StepSizeText { Size = WpdV2StepSize.Coarse, Text = "coarse" },
                    new WpdV2StepSizeText { Size = WpdV2StepSize.Pixel, Text = "pixel" },
                ],
            };
            return Task.FromResult(WpdCameraAgentReply<WpdV2HelloResult>.Accepted(_accepted));
        }

        public Task<WpdCameraAgentReply<WpdV2StateResult>> GetStateAsync(CancellationToken cancellationToken = default)
        {
            var state = StateAt(StateCalls);
            StateCalls++;
            return Task.FromResult(WpdCameraAgentReply<WpdV2StateResult>.Accepted(state));
        }

        public Task<WpdCameraAgentReply<WpdV2PressResult>> PressAsync(WpdV2Press press, CancellationToken cancellationToken = default)
        {
            OnSend?.Invoke();
            Presses.Add(press);
            return Answer(PressAnswer(press, Presses.Count(existing => existing == press) - 1), press, null);
        }

        public Task<WpdCameraAgentReply<WpdV2PressResult>> StepPositionAsync(
            string cameraAlias,
            WpdV2StepDirection direction,
            WpdV2StepSize size,
            int seenSerial,
            CancellationToken cancellationToken = default)
        {
            OnSend?.Invoke();
            StepCalls++;
            return Answer(StepAnswer, WpdV2Press.StepPosition, cameraAlias);
        }

        public Task<WpdCameraAgentReply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default) =>
            throw new InvalidOperationException("The lifecycle asks for no frame.");

        public Task<WpdCameraAgentReply<WpdV2CompositeFrameResult>> GetCompositeFrameAsync(CancellationToken cancellationToken = default) =>
            throw new InvalidOperationException("The lifecycle asks for no frame.");

        private static Task<WpdCameraAgentReply<WpdV2PressResult>> Answer(PressMode mode, WpdV2Press press, string? alias) => mode switch
        {
            PressMode.NoAnswer => throw new IOException("The pipe closed before an answer came."),
            PressMode.Refuse => Task.FromResult(WpdCameraAgentReply<WpdV2PressResult>.Refused(Refusal())),
            _ => Task.FromResult(WpdCameraAgentReply<WpdV2PressResult>.Accepted(
                new WpdV2PressResult { Press = press, PressId = "press-id", CameraAlias = alias })),
        };

        private static WpdCameraAgentRefusal Refusal() =>
            new() { ResultCode = "PressNotAllowed", Detail = "The request was not accepted." };
    }

    /// <summary>An Agent of stage 1 as a client sees it, for the one test that compares the two versions.</summary>
    private sealed class FakeClientV1 : IWpdCameraAgentClient
    {
        private bool _accepted;

        public HelloMode Hello { get; set; } = HelloMode.Accept;

        public int HelloCalls { get; private set; }

        public int StateCalls { get; private set; }

        public List<WpdPress> Presses { get; } = [];

        public IReadOnlyList<string> RegisteredAliases => _accepted ? ["CAM-A", "CAM-B"] : [];

        public bool IsDistrusted => false;

        public Task<WpdCameraAgentReply<WpdHelloResult>> HelloAsync(CancellationToken cancellationToken = default)
        {
            HelloCalls++;
            if (Hello == HelloMode.NoAnswer)
            {
                throw new IOException("The pipe is not there yet.");
            }

            _accepted = true;
            return Task.FromResult(WpdCameraAgentReply<WpdHelloResult>.Accepted(new WpdHelloResult
            {
                Stage = 1,
                Cameras = ["CAM-A", "CAM-B"],
                Presses = ["StartLive", "StopLive"],
            }));
        }

        public Task<WpdCameraAgentReply<WpdStateResult>> GetStateAsync(CancellationToken cancellationToken = default)
        {
            StateCalls++;
            return Task.FromResult(WpdCameraAgentReply<WpdStateResult>.Accepted(new WpdStateResult
            {
                Cameras =
                [
                    new WpdCameraStatus { Alias = "CAM-A", State = WpdCameraState.Live, FrameCount = 0, FrameAgeMs = null, FailureText = string.Empty },
                    new WpdCameraStatus { Alias = "CAM-B", State = WpdCameraState.Live, FrameCount = 0, FrameAgeMs = null, FailureText = string.Empty },
                ],
                Presses =
                [
                    new WpdPressStatus { Press = WpdPress.StartLive, Allowed = false, Reason = "not now" },
                    new WpdPressStatus { Press = WpdPress.StopLive, Allowed = false, Reason = "not now" },
                ],
            }));
        }

        public Task<WpdCameraAgentReply<WpdPressResult>> PressAsync(WpdPress press, CancellationToken cancellationToken = default)
        {
            Presses.Add(press);
            return Task.FromResult(WpdCameraAgentReply<WpdPressResult>.Accepted(new WpdPressResult { Press = press, PressId = "press-id" }));
        }

        public Task<WpdCameraAgentReply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default) =>
            throw new InvalidOperationException("The lifecycle asks for no frame.");
    }

    /// <summary>A folder with the Agent's file in it, where the executable policy accepts it.</summary>
    private sealed class AppFolder : IDisposable
    {
        public const int ParentProcessId = 4321;
        public const long ParentCreationFileTime = 133_000_000_000_000_000;

        public AppFolder()
        {
            Root = Path.Combine(Path.GetTempPath(), "A0CameraStitcher-wpd-lifecycle-v2", Guid.NewGuid().ToString("N"));
            BaseDirectory = Path.Combine(Root, "app");
            Directory.CreateDirectory(BaseDirectory);
            AgentPath = Path.Combine(BaseDirectory, AgentFileName);
            File.WriteAllBytes(AgentPath, [0x4d, 0x5a]);
        }

        public string Root { get; }

        public string BaseDirectory { get; }

        public string AgentPath { get; }

        public static WpdParentIdentity ParentIdentity() => new(ParentProcessId, ParentCreationFileTime);

        public void Dispose()
        {
            try
            {
                Directory.Delete(Root, recursive: true);
            }
            catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
            {
                // A leftover test folder under the temp directory is harmless.
            }
        }
    }

    private sealed class RigV2 : IDisposable
    {
        public static readonly WpdAgentLifecycleOptions DefaultOptions = new()
        {
            StartupAttempts = 4,
            StopPollAttempts = 6,
            MaxStopPresses = 3,
        };

        private readonly AppFolder _folder = new();
        private readonly Action<FakeClientV2>? _configure;

        public RigV2(
            Action<FakeClientV2>? configure = null,
            WpdAgentLifecycleOptions? options = null,
            WpdAgentDiagnosticLog? diagnostics = null)
        {
            _configure = configure;
            Launcher = new FakeLauncher();
            Lifecycle = new WpdCameraAgentLifecycleV2(
                _folder.BaseDirectory,
                _folder.AgentPath,
                Launcher,
                AppFolder.ParentIdentity,
                WpdCameraAgentLaunch.NewPipeName,
                CreateTransport,
                CreateClient,
                DelayAsync,
                options ?? DefaultOptions,
                diagnostics);
        }

        public FakeLauncher Launcher { get; }

        public WpdCameraAgentLifecycleV2 Lifecycle { get; }

        public List<FakeClientV2> Clients { get; } = [];

        public List<IHardwareCameraAgentTransport> Transports { get; } = [];

        public List<(string PipeName, int AgentProcessId)> TransportRequests { get; } = [];

        public List<TimeSpan> Delays { get; } = [];

        public List<string> Messages { get; } = [];

        public Action? OnDelay { get; set; }

        private IHardwareCameraAgentTransport CreateTransport(string pipeName, int agentProcessId)
        {
            TransportRequests.Add((pipeName, agentProcessId));
            return new SilentTransport();
        }

        private IWpdCameraAgentClientV2 CreateClient(IHardwareCameraAgentTransport transport)
        {
            var client = new FakeClientV2();
            _configure?.Invoke(client);
            Clients.Add(client);
            Transports.Add(transport);
            return client;
        }

        private Task DelayAsync(TimeSpan delay, CancellationToken cancellationToken)
        {
            Delays.Add(delay);
            OnDelay?.Invoke();
            return Task.CompletedTask;
        }

        /// <summary>The words shown to the person carry no path, no device identifier and no machine or user name.</summary>
        public void AssertMessagesAreClean()
        {
            Messages.Add(Lifecycle.Snapshot.Message);
            foreach (var message in Messages)
            {
                Check.False(message.Contains('\\') || message.Contains('/'), "a message holds no path separator");
                Check.False(message.Contains(_folder.Root, StringComparison.OrdinalIgnoreCase), "a message holds no test path");
                Check.False(message.Contains(AgentFileName, StringComparison.OrdinalIgnoreCase), "a message holds no file name");
                Check.False(message.Contains(WpdCameraAgentLaunch.PipeNamePrefix, StringComparison.Ordinal), "a message holds no pipe name");
                foreach (var name in new[] { Environment.MachineName, Environment.UserName })
                {
                    // A very short name would match ordinary words, so only names of six letters or more are looked for.
                    Check.False(
                        name.Length >= 6 && message.Contains(name, StringComparison.OrdinalIgnoreCase),
                        "a message holds no machine or user name");
                }
            }
        }

        public void Dispose() => _folder.Dispose();
    }
}
