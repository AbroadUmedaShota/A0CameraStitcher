using System.IO.Pipes;
using System.Text.Json;
using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.Hardware;

/// <summary>
/// Contracts for <see cref="WpdCameraAgentLifecycle"/> (Issue #351, stage 1). No real Agent is started: the
/// process is a fake, and the pipe is a fake transport that answers with real protocol envelopes (so the real
/// client and codec run). One test uses a real named pipe, owned by this test process, to reach the server
/// check on the connection.
/// </summary>
internal static class WpdCameraAgentLifecycleContracts
{
    private const string AgentFileName = "A0CameraStitcher.WpdCameraAgent.exe";

    public static async Task RunAsync()
    {
        await StartPassesThreeArgumentsOnlyAndAsksHelloOnlyAsync();
        await ARunningAgentIsReusedAndAReplacementNeverStartsLiveAsync();
        await StartupWaitsForThePipeAndEndsWhenNothingAnswersAsync();
        await AnAgentThatEndsDuringStartIsReportedAsync();
        await AServerThatIsNotTheLaunchedProcessIsNotTalkedToAsync();
        await ABrokenOrRefusedHelloEndsTheStartAsync();
        await AnUnexpectedErrorInTheFirstHelloEndsTheStartAndAStartCanBeMadeAgainAsync();
        await AnErrorWhileEndingTheChildOfAFailedStartNeverLeavesTheStartingPhaseAsync();
        await TheExecutableMustPassThePolicyAndNothingElseIsTriedAsync();
        await ALaunchFailureStartsNothingAsync();
        await AnAgentThatWasPressedIsNeverKilledAsync();
        await ShutdownBeforeAnyPressEndsTheIdleAgentAsync();
        await ShutdownAsksForAStopAndWaitsAsync();
        await AStopIsSentAgainOnlyAfterItWasAnsweredAsync();
        await AnAgentThatEndsWhileStoppingCountsAsClosedAsync();
        await ADistrustedAgentGetsNothingButAStopAsync();
        await TheProductionConstructorStartsNothingAsync();
        await EachAgentExitCodeHasItsOwnFixedSentenceAndNothingStartsAgainAsync();
        await TheAgentsStandardErrorIsKeptSanitizedAndBoundedAsync();
        ArgumentsAndParentIdentityAreChecked();
        SourcesStartNoLiveViewAndKillOnlyThroughOneGate();
    }

    // ---- the contracts -----------------------------------------------------------------------------

    private static async Task StartPassesThreeArgumentsOnlyAndAsksHelloOnlyAsync()
    {
        using var rig = new Rig();
        var result = await rig.Lifecycle.EnsureStartedAsync();

        Check.True(result.Succeeded, "the start succeeds");
        Check.Equal(1, rig.Launcher.Launches.Count);
        var launch = rig.Launcher.Launches[0];
        Check.Equal(rig.ResolvedAgentPath, launch.ExecutablePath);
        Check.Equal(6, launch.Arguments.Count);
        Check.Equal("--pipe-name", launch.Arguments[0]);
        Check.True(
            launch.Arguments[1].StartsWith(WpdCameraAgentLaunch.PipeNamePrefix + ".", StringComparison.Ordinal) &&
            launch.Arguments[1].Length == WpdCameraAgentLaunch.PipeNamePrefix.Length + 1 + 32,
            "the pipe name is the prefix and a new GUID");
        Check.Equal("--parent-process-id", launch.Arguments[2]);
        Check.Equal(Rig.ParentProcessId.ToString(), launch.Arguments[3]);
        Check.Equal("--parent-creation-time", launch.Arguments[4]);
        Check.Equal(Rig.ParentCreationFileTime.ToString(), launch.Arguments[5]);

        // The transport is built for exactly the launched process, so the connection checks that server's ID.
        Check.Equal(1, rig.TransportRequests.Count);
        Check.Equal(launch.Arguments[1], rig.TransportRequests[0].PipeName);
        Check.Equal(launch.Process.Id, rig.TransportRequests[0].AgentProcessId);

        // Starting the Agent asks hello and nothing else: no press, no state, no frame.
        var transport = rig.Transports[0];
        Check.True(transport.Operations.SequenceEqual(["hello"]), "only one hello is sent");
        Check.Equal(0, transport.Presses.Count);
        Check.Equal("stopped", transport.CameraState);

        var snapshot = rig.Lifecycle.Snapshot;
        Check.Equal(WpdAgentLifecyclePhase.Running, snapshot.Phase);
        Check.Equal(1L, snapshot.Generation);
        Check.False(snapshot.PressAttempted, "nothing was pressed");
        Check.Equal(0, rig.Launcher.Launches[0].Process.TerminateCalls);
        rig.AssertMessagesAreClean();
    }

    private static async Task ARunningAgentIsReusedAndAReplacementNeverStartsLiveAsync()
    {
        using var rig = new Rig();
        var first = await rig.Lifecycle.EnsureStartedAsync();
        var again = await rig.Lifecycle.EnsureStartedAsync();
        Check.True(ReferenceEquals(first.Client, again.Client), "a running Agent is reused");
        Check.Equal(1, rig.Launcher.Launches.Count);

        // A person starts the live view; then the Agent ends.
        var press = await first.Client!.PressAsync(WpdPress.StartLive);
        Check.True(press.Succeeded, "the press is accepted");
        Check.Equal("live", rig.Transports[0].CameraState);
        Check.True(rig.Lifecycle.Snapshot.PressAttempted, "the press is counted");
        var oldProcess = rig.Launcher.Launches[0].Process;
        oldProcess.Exit(7);

        // It is not started again by itself.
        var ended = rig.Lifecycle.Snapshot;
        Check.Equal(WpdAgentLifecyclePhase.Exited, ended.Phase);
        Check.Equal(7, ended.ExitCode ?? -1);
        Check.True(ended.Message.Contains("終了コード 7", StringComparison.Ordinal), "the exit code is shown");
        Check.Equal(1, rig.Launcher.Launches.Count);

        // A new call makes a new Agent: new pipe name, new client, new generation, and no press on it.
        var replaced = await rig.Lifecycle.EnsureStartedAsync();
        Check.True(replaced.Succeeded, "the replacement starts");
        Check.Equal(2, rig.Launcher.Launches.Count);
        Check.True(
            rig.Launcher.Launches[0].Arguments[1] != rig.Launcher.Launches[1].Arguments[1],
            "the pipe name is new for the new process");
        Check.False(ReferenceEquals(first.Client, replaced.Client), "the client is made again");
        Check.Equal(2L, rig.Lifecycle.Snapshot.Generation);
        Check.True(rig.Transports[1].Operations.SequenceEqual(["hello"]), "the new Agent is asked hello only");
        Check.Equal(0, rig.Transports[1].Presses.Count);
        Check.Equal("stopped", rig.Transports[1].CameraState);
        Check.False(rig.Lifecycle.Snapshot.PressAttempted, "the new Agent has no press history");
        Check.True(oldProcess.Disposed, "the old handle is released");
        Check.Equal(0, oldProcess.TerminateCalls);
        rig.AssertMessagesAreClean();
    }

    private static async Task StartupWaitsForThePipeAndEndsWhenNothingAnswersAsync()
    {
        // The pipe is not there for the first three tries.
        using (var rig = new Rig(configureTransport: transport => transport.HelloIoFailures = 3))
        {
            var result = await rig.Lifecycle.EnsureStartedAsync();
            Check.True(result.Succeeded, "the start succeeds once the pipe answers");
            Check.Equal(3, rig.Delays.Count);
            Check.Equal(4, rig.Transports[0].Operations.Count(operation => operation == "hello"));
            Check.Equal(0, rig.Transports[0].Presses.Count);
        }

        // Nothing ever answers: the child that nothing was pressed on is ended, once.
        using (var rig = new Rig(configureTransport: transport => transport.HelloIoFailures = int.MaxValue))
        {
            var result = await rig.Lifecycle.EnsureStartedAsync();
            Check.False(result.Succeeded, "the start fails");
            Check.Equal(WpdAgentStartFailure.NoAnswer, result.Failure);
            rig.Messages.Add(result.Message);
            Check.Equal(Rig.Options.StartupAttempts, rig.Transports[0].Operations.Count);
            Check.Equal(Rig.Options.StartupAttempts - 1, rig.Delays.Count);
            var process = rig.Launcher.Launches[0].Process;
            Check.Equal(1, process.TerminateCalls);
            Check.True(process.Disposed, "the confirmed-gone child's handle is released");
            Check.Equal(WpdAgentLifecyclePhase.StartFailed, rig.Lifecycle.Snapshot.Phase);
            Check.Equal(result.Message, rig.Lifecycle.Snapshot.Message);

            // Nothing retries by itself; a new call starts a new child.
            Check.Equal(1, rig.Launcher.Launches.Count);
            rig.ConfigureNextTransport = transport => transport.HelloIoFailures = 0;
            var retried = await rig.Lifecycle.EnsureStartedAsync();
            Check.True(retried.Succeeded, "a new call can start again");
            Check.Equal(2, rig.Launcher.Launches.Count);
            rig.AssertMessagesAreClean();
        }

        // A child that cannot be confirmed gone is kept and nothing replaces it.
        using (var rig = new Rig(configureTransport: transport => transport.HelloIoFailures = int.MaxValue))
        {
            rig.Launcher.TerminateWorks = false;
            var result = await rig.Lifecycle.EnsureStartedAsync();
            Check.Equal(WpdAgentStartFailure.NoAnswer, result.Failure);
            Check.Equal(WpdAgentLifecyclePhase.Blocked, rig.Lifecycle.Snapshot.Phase);
            var blocked = await rig.Lifecycle.EnsureStartedAsync();
            Check.Equal(WpdAgentStartFailure.PreviousChildNotConfirmedStopped, blocked.Failure);
            rig.Messages.Add(blocked.Message);
            Check.Equal(1, rig.Launcher.Launches.Count);
            Check.False(rig.Launcher.Launches[0].Process.Disposed, "the handle is kept");
            rig.AssertMessagesAreClean();
        }
    }

    private static async Task AnAgentThatEndsDuringStartIsReportedAsync()
    {
        using var rig = new Rig(configureTransport: transport => transport.HelloIoFailures = int.MaxValue);
        rig.OnDelay = () => rig.Launcher.Launches[0].Process.Exit(3);
        var result = await rig.Lifecycle.EnsureStartedAsync();
        Check.Equal(WpdAgentStartFailure.ExitedDuringStart, result.Failure);
        rig.Messages.Add(result.Message);
        Check.True(result.Message.Contains("終了コード 3", StringComparison.Ordinal), "the exit code is shown");
        Check.Equal(0, rig.Launcher.Launches[0].Process.TerminateCalls);
        Check.Equal(WpdAgentLifecyclePhase.StartFailed, rig.Lifecycle.Snapshot.Phase);
        rig.AssertMessagesAreClean();
    }

    private static async Task AServerThatIsNotTheLaunchedProcessIsNotTalkedToAsync()
    {
        // A real named pipe owned by this test process. The "Agent" the fake launcher reports has another
        // process ID, so the connection's server check must refuse it before any request is written.
        var pipeName = WpdCameraAgentLaunch.NewPipeName();
        await using var server = new NamedPipeServerStream(
            pipeName,
            PipeDirection.InOut,
            1,
            PipeTransmissionMode.Byte,
            PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly);
        var accepted = server.WaitForConnectionAsync();

        using var rig = new Rig(
            pipeNameFactory: () => pipeName,
            useRealTransport: true,
            agentProcessId: Environment.ProcessId + 1);
        var result = await rig.Lifecycle.EnsureStartedAsync();

        Check.Equal(WpdAgentStartFailure.PeerNotVerified, result.Failure);
        rig.Messages.Add(result.Message);
        await accepted.AwaitAsync("the test's pipe to be connected");
        Check.Equal(0, rig.Delays.Count);
        Check.Equal(1, rig.Launcher.Launches[0].Process.TerminateCalls);
        Check.Equal(WpdAgentLifecyclePhase.StartFailed, rig.Lifecycle.Snapshot.Phase);
        rig.AssertMessagesAreClean();
    }

    private static async Task ABrokenOrRefusedHelloEndsTheStartAsync()
    {
        using (var rig = new Rig(configureTransport: transport => transport.GarbageHello = true))
        {
            var result = await rig.Lifecycle.EnsureStartedAsync();
            Check.Equal(WpdAgentStartFailure.AgreementBroken, result.Failure);
            rig.Messages.Add(result.Message);
            Check.Equal(1, rig.Transports[0].Operations.Count);
            Check.Equal(0, rig.Delays.Count);
            Check.Equal(1, rig.Launcher.Launches[0].Process.TerminateCalls);
            rig.AssertMessagesAreClean();
        }

        using (var rig = new Rig(configureTransport: transport => transport.RefuseHello = true))
        {
            var result = await rig.Lifecycle.EnsureStartedAsync();
            Check.Equal(WpdAgentStartFailure.HelloRefused, result.Failure);
            rig.Messages.Add(result.Message);
            Check.Equal(1, rig.Transports[0].Operations.Count);
            Check.Equal(1, rig.Launcher.Launches[0].Process.TerminateCalls);
            rig.AssertMessagesAreClean();
        }
    }

    // Issue #465 B-3: an error that the first hello does not map to a failure of its own (not a wrong server, not a broken
    // answer, not an I/O failure) used to leave the phase at Starting with the child alive and no way to start again.
    private static async Task AnUnexpectedErrorInTheFirstHelloEndsTheStartAndAStartCanBeMadeAgainAsync()
    {
        foreach (Exception error in new Exception[]
        {
            new InvalidOperationException("fixture text with C:\\Users\\fixture-user\\fixture.json"),
            new ObjectDisposedException("fixture"),
            new JsonException("fixture"),
            new UnauthorizedAccessException("fixture"),
        })
        {
            using var rig = new Rig(configureTransport: transport => transport.HelloError = error);

            // The start answers with a failure; it does not throw.
            var first = await rig.Lifecycle.EnsureStartedAsync();
            Check.False(first.Succeeded, "the start fails");
            Check.Equal(WpdAgentStartFailure.NoAnswer, first.Failure);
            rig.Messages.Add(first.Message);
            Check.False(first.Message.Contains("fixture", StringComparison.Ordinal), "the text of the error is not shown");

            // One hello, no retry and no wait: the error is not one of the kinds that ask again.
            Check.Equal(1, rig.Transports[0].Operations.Count);
            Check.Equal(0, rig.Delays.Count);

            // The child that nothing was pressed on is ended once and its handle released; the phase is StartFailed.
            var process = rig.Launcher.Launches[0].Process;
            Check.Equal(1, process.TerminateCalls);
            Check.True(process.Disposed, "the confirmed-gone child's handle is released");
            var snapshot = rig.Lifecycle.Snapshot;
            Check.Equal(WpdAgentLifecyclePhase.StartFailed, snapshot.Phase);
            Check.Equal(first.Message, snapshot.Message);
            Check.False(snapshot.PressAttempted, "nothing was pressed");

            // Nothing starts by itself, and a new call makes a new child, which is Running.
            Check.Equal(1, rig.Launcher.Launches.Count);
            rig.ConfigureNextTransport = transport => transport.HelloError = null;
            var again = await rig.Lifecycle.EnsureStartedAsync();
            Check.True(again.Succeeded, "a new call starts a new Agent");
            Check.Equal(2, rig.Launcher.Launches.Count);
            Check.Equal(WpdAgentLifecyclePhase.Running, rig.Lifecycle.Snapshot.Phase);
            Check.Equal(2L, rig.Lifecycle.Snapshot.Generation);
            Check.Equal(0, rig.Launcher.Launches[1].Process.TerminateCalls);
            rig.AssertMessagesAreClean();
        }

        // The caller giving up is not changed: the child is ended, the phase is StartFailed and the cancellation goes on.
        using var source = new CancellationTokenSource();
        using var cancelled = new Rig(configureTransport: transport =>
        {
            transport.OnHello = source.Cancel;
            transport.HelloError = new OperationCanceledException(source.Token);
        });
        await Check.ThrowsAsync<OperationCanceledException>(() => cancelled.Lifecycle.EnsureStartedAsync(source.Token));
        Check.Equal(1, cancelled.Launcher.Launches[0].Process.TerminateCalls);
        Check.Equal(WpdAgentLifecyclePhase.StartFailed, cancelled.Lifecycle.Snapshot.Phase);
        cancelled.AssertMessagesAreClean();
    }

    // The child of a failed start is ended through the one gate. When that step, or the release of its handle, fails
    // too, the start still answers with a failure and the phase never stays at Starting.
    private static async Task AnErrorWhileEndingTheChildOfAFailedStartNeverLeavesTheStartingPhaseAsync()
    {
        // The end of the child fails: it is not confirmed gone, so it is kept (Blocked) and nothing replaces it.
        using (var rig = new Rig(configureTransport: transport => transport.HelloError = new InvalidOperationException("fixture")))
        {
            rig.Launcher.TerminateThrows = true;
            var result = await rig.Lifecycle.EnsureStartedAsync();
            Check.Equal(WpdAgentStartFailure.NoAnswer, result.Failure);
            rig.Messages.Add(result.Message);
            var snapshot = rig.Lifecycle.Snapshot;
            Check.Equal(WpdAgentLifecyclePhase.Blocked, snapshot.Phase);
            var process = rig.Launcher.Launches[0].Process;
            Check.Equal(1, process.TerminateCalls);
            Check.False(process.Disposed, "the handle is kept while the child is not confirmed gone");
            var blocked = await rig.Lifecycle.EnsureStartedAsync();
            Check.Equal(WpdAgentStartFailure.PreviousChildNotConfirmedStopped, blocked.Failure);
            Check.Equal(1, rig.Launcher.Launches.Count);
            rig.Messages.Add(blocked.Message);

            // A later explicit shutdown ends it, like any child nothing was pressed on.
            process.TerminateThrows = false;
            var shutdown = await rig.Lifecycle.ShutdownAsync();
            Check.True(shutdown.Completed, "the child is ended by the shutdown");
            Check.Equal(WpdAgentLifecyclePhase.Closed, rig.Lifecycle.Snapshot.Phase);
            rig.AssertMessagesAreClean();
        }

        // The release of the handle fails: the child is gone, so the start ends as StartFailed and can be made again.
        using (var rig = new Rig(configureTransport: transport => transport.HelloIoFailures = int.MaxValue))
        {
            rig.Launcher.DisposeThrows = true;
            var result = await rig.Lifecycle.EnsureStartedAsync();
            Check.Equal(WpdAgentStartFailure.NoAnswer, result.Failure);
            rig.Messages.Add(result.Message);
            Check.Equal(WpdAgentLifecyclePhase.StartFailed, rig.Lifecycle.Snapshot.Phase);
            Check.Equal(1, rig.Launcher.Launches[0].Process.TerminateCalls);
            rig.ConfigureNextTransport = transport => transport.HelloIoFailures = 0;
            rig.Launcher.DisposeThrows = false;
            Check.True((await rig.Lifecycle.EnsureStartedAsync()).Succeeded, "a new call starts a new Agent");
            rig.AssertMessagesAreClean();
        }

        // The old child's handle that cannot be released does not stop the new start either.
        using (var rig = new Rig())
        {
            rig.Launcher.DisposeThrows = true;
            await rig.Lifecycle.EnsureStartedAsync();
            rig.Launcher.Launches[0].Process.Exit(7);
            var replaced = await rig.Lifecycle.EnsureStartedAsync();
            Check.True(replaced.Succeeded, "the replacement starts");
            Check.Equal(2, rig.Launcher.Launches.Count);
            Check.Equal(WpdAgentLifecyclePhase.Running, rig.Lifecycle.Snapshot.Phase);
            rig.AssertMessagesAreClean();
        }
    }

    private static async Task TheExecutableMustPassThePolicyAndNothingElseIsTriedAsync()
    {
        // A file next to the app that is not the Agent's path, and a path outside the app's folder.
        using var rig = new Rig();
        var outside = Path.Combine(rig.Root, "outside.exe");
        File.WriteAllBytes(outside, [0x4d, 0x5a]);
        var rejectedOutside = new WpdCameraAgentLifecycle(
            rig.BaseDirectory, outside, rig.Launcher, Rig.ParentIdentity, WpdCameraAgentLaunch.NewPipeName,
            rig.CreateTransport, static transport => new WpdCameraAgentClient(transport), rig.DelayAsync, Rig.Options);
        var outsideResult = await rejectedOutside.EnsureStartedAsync();
        Check.Equal(WpdAgentStartFailure.ExecutableRejected, outsideResult.Failure);

        var missing = new WpdCameraAgentLifecycle(
            rig.BaseDirectory, Path.Combine(rig.BaseDirectory, "missing.exe"), rig.Launcher, Rig.ParentIdentity,
            WpdCameraAgentLaunch.NewPipeName, rig.CreateTransport, static transport => new WpdCameraAgentClient(transport),
            rig.DelayAsync, Rig.Options);
        var missingResult = await missing.EnsureStartedAsync();
        Check.Equal(WpdAgentStartFailure.ExecutableRejected, missingResult.Failure);

        // No launch, no transport, and no other Agent: the old route is not a fallback here.
        Check.Equal(0, rig.Launcher.Launches.Count);
        Check.Equal(0, rig.TransportRequests.Count);
        Check.Equal(WpdAgentLifecyclePhase.StartFailed, missing.Snapshot.Phase);
        rig.Messages.Add(outsideResult.Message);
        rig.Messages.Add(missingResult.Message);
        rig.AssertMessagesAreClean();
    }

    private static async Task ALaunchFailureStartsNothingAsync()
    {
        using var rig = new Rig();
        rig.Launcher.ThrowOnStart = true;
        var result = await rig.Lifecycle.EnsureStartedAsync();
        Check.Equal(WpdAgentStartFailure.LaunchFailed, result.Failure);
        rig.Messages.Add(result.Message);
        Check.Equal(0, rig.TransportRequests.Count);
        Check.Equal(WpdAgentLifecyclePhase.StartFailed, rig.Lifecycle.Snapshot.Phase);
        rig.AssertMessagesAreClean();
    }

    private static async Task AnAgentThatWasPressedIsNeverKilledAsync()
    {
        // The stop is asked for, never confirmed, and the Agent is left alone.
        using var rig = new Rig(configureTransport: transport => transport.StopReads = int.MaxValue);
        var client = (await rig.Lifecycle.EnsureStartedAsync()).Client!;
        Check.True((await client.PressAsync(WpdPress.StartLive)).Succeeded, "the press is accepted");
        var process = rig.Launcher.Launches[0].Process;

        var shutdown = await rig.Lifecycle.ShutdownAsync();
        Check.False(shutdown.Completed, "the stop is not confirmed");
        Check.Equal(WpdAgentLifecyclePhase.Blocked, rig.Lifecycle.Snapshot.Phase);
        Check.Equal(0, process.TerminateCalls);
        Check.False(process.Disposed, "the handle is kept while the Agent may hold a session");
        Check.True(rig.Transports[0].Presses.Any(press => press.Press == "StopLive"), "a stop was asked for");

        // Nothing replaces it.
        var blocked = await rig.Lifecycle.EnsureStartedAsync();
        Check.Equal(WpdAgentStartFailure.PreviousChildNotConfirmedStopped, blocked.Failure);
        Check.Equal(1, rig.Launcher.Launches.Count);

        // A later explicit shutdown, once the Agent has stopped, completes without a kill.
        rig.Transports[0].StopReads = 0;
        var stopsBefore = rig.Transports[0].Presses.Count(press => press.Press == "StopLive");
        var second = await rig.Lifecycle.ShutdownAsync();
        Check.True(second.Completed, "the second attempt completes");
        Check.Equal(0, process.TerminateCalls);
        Check.True(process.Disposed, "the handle is released");
        Check.True(
            rig.Transports[0].Presses.Count(press => press.Press == "StopLive") > stopsBefore,
            "the second attempt is a new, explicit stop");
        Check.Equal(WpdAgentLifecyclePhase.Closed, rig.Lifecycle.Snapshot.Phase);

        // A press whose answer never came counts as pressed too.
        using var unanswered = new Rig(configureTransport: transport => transport.PressAnswer =
            (press, index) => press == "StartLive" ? PressOutcome.NoAnswer : PressOutcome.Accept);
        var unansweredClient = (await unanswered.Lifecycle.EnsureStartedAsync()).Client!;
        await Check.ThrowsAsync<IOException>(() => unansweredClient.PressAsync(WpdPress.StartLive));
        Check.True(unanswered.Lifecycle.Snapshot.PressAttempted, "an unanswered press is counted");
        var unansweredShutdown = await unanswered.Lifecycle.ShutdownAsync();
        Check.True(unansweredShutdown.Completed, "the stop is confirmed");
        Check.Equal(0, unanswered.Launcher.Launches[0].Process.TerminateCalls);
        Check.True(unanswered.Transports[0].Presses.Any(press => press.Press == "StopLive"), "a stop was asked for");
        rig.AssertMessagesAreClean();
        unanswered.AssertMessagesAreClean();
    }

    private static async Task ShutdownBeforeAnyPressEndsTheIdleAgentAsync()
    {
        using var rig = new Rig();
        await rig.Lifecycle.EnsureStartedAsync();
        var process = rig.Launcher.Launches[0].Process;

        var shutdown = await rig.Lifecycle.ShutdownAsync();
        Check.True(shutdown.Completed, "the shutdown completes");
        Check.Equal(1, process.TerminateCalls);
        Check.True(process.Disposed, "the handle is released");
        Check.Equal(0, rig.Transports[0].Presses.Count);
        Check.Equal(WpdAgentLifecyclePhase.Closed, rig.Lifecycle.Snapshot.Phase);

        // Closed stays closed: nothing starts again, and a second shutdown is a no-op.
        var after = await rig.Lifecycle.EnsureStartedAsync();
        Check.Equal(WpdAgentStartFailure.Closed, after.Failure);
        Check.Equal(1, rig.Launcher.Launches.Count);
        Check.True((await rig.Lifecycle.ShutdownAsync()).Completed, "a second shutdown is a no-op");
        rig.Messages.Add(after.Message);
        rig.AssertMessagesAreClean();

        // When the idle Agent cannot be confirmed ended, nothing is pressed on it afterwards either.
        using var stuck = new Rig();
        stuck.Launcher.TerminateWorks = false;
        var stuckClient = (await stuck.Lifecycle.EnsureStartedAsync()).Client!;
        var stuckShutdown = await stuck.Lifecycle.ShutdownAsync();
        Check.False(stuckShutdown.Completed, "an Agent that is not confirmed ended blocks the shutdown");
        Check.Equal(WpdAgentLifecyclePhase.Blocked, stuck.Lifecycle.Snapshot.Phase);
        Check.False(stuck.Launcher.Launches[0].Process.Disposed, "the handle is kept");
        await Check.ThrowsAsync<InvalidOperationException>(() => stuckClient.PressAsync(WpdPress.StartLive));
        Check.Equal(0, stuck.Transports[0].Presses.Count);
        stuck.Messages.Add(stuckShutdown.Message);
        stuck.AssertMessagesAreClean();
    }

    private static async Task ShutdownAsksForAStopAndWaitsAsync()
    {
        using var rig = new Rig(configureTransport: transport => transport.StopReads = 2);
        var client = (await rig.Lifecycle.EnsureStartedAsync()).Client!;
        await client.PressAsync(WpdPress.StartLive);
        var transport = rig.Transports[0];
        var process = rig.Launcher.Launches[0].Process;
        var delaysBefore = rig.Delays.Count;

        var shutdown = await rig.Lifecycle.DisposeAndReadAsync();
        Check.True(shutdown.Completed, "the shutdown completes once both cameras are stopped");
        Check.Equal(1, transport.Presses.Count(press => press.Press == "StopLive"));
        Check.Equal(0, process.TerminateCalls);
        Check.True(process.Disposed, "the handle is released");
        Check.True(rig.Delays.Count > delaysBefore, "it waited between reads");
        Check.Equal("stopped", transport.CameraState);
        Check.Equal(WpdAgentLifecyclePhase.Closed, rig.Lifecycle.Snapshot.Phase);
        rig.AssertMessagesAreClean();
    }

    private static async Task AStopIsSentAgainOnlyAfterItWasAnsweredAsync()
    {
        // A refused stop (it was answered) may be sent again while the Agent still shows a live camera.
        using (var rig = new Rig(configureTransport: transport => transport.PressAnswer =
                   (press, index) => press == "StopLive" && index == 0 ? PressOutcome.Refuse : PressOutcome.Accept))
        {
            var client = (await rig.Lifecycle.EnsureStartedAsync()).Client!;
            await client.PressAsync(WpdPress.StartLive);
            var shutdown = await rig.Lifecycle.ShutdownAsync();
            Check.True(shutdown.Completed, "the second stop completes the shutdown");
            var stops = rig.Transports[0].Presses.Where(press => press.Press == "StopLive").ToList();
            Check.Equal(2, stops.Count);
            Check.True(stops[0].Id != stops[1].Id, "each stop has a new press ID");
            Check.Equal(0, rig.Launcher.Launches[0].Process.TerminateCalls);
        }

        // A stop whose answer never came is not sent again; state is read instead.
        using (var rig = new Rig(configureTransport: transport =>
               {
                   transport.StopReads = int.MaxValue;
                   transport.PressAnswer = (press, index) => press == "StopLive" ? PressOutcome.NoAnswer : PressOutcome.Accept;
               }))
        {
            var client = (await rig.Lifecycle.EnsureStartedAsync()).Client!;
            await client.PressAsync(WpdPress.StartLive);
            var shutdown = await rig.Lifecycle.ShutdownAsync();
            Check.False(shutdown.Completed, "an unconfirmed stop does not complete");
            Check.Equal(1, rig.Transports[0].Presses.Count(press => press.Press == "StopLive"));
            Check.True(rig.Transports[0].Operations.Count(operation => operation == "state") >= Rig.Options.StopPollAttempts - 1,
                "state was read for the whole wait");
            Check.Equal(0, rig.Launcher.Launches[0].Process.TerminateCalls);
            Check.Equal(WpdAgentLifecyclePhase.Blocked, rig.Lifecycle.Snapshot.Phase);
        }
    }

    private static async Task AnAgentThatEndsWhileStoppingCountsAsClosedAsync()
    {
        using var rig = new Rig(configureTransport: transport => transport.StopReads = int.MaxValue);
        var client = (await rig.Lifecycle.EnsureStartedAsync()).Client!;
        await client.PressAsync(WpdPress.StartLive);
        var process = rig.Launcher.Launches[0].Process;
        rig.OnDelay = () => process.Exit(0);

        var shutdown = await rig.Lifecycle.ShutdownAsync();
        Check.True(shutdown.Completed, "an Agent that ended has nothing left open");
        Check.Equal(0, process.TerminateCalls);
        Check.True(process.Disposed, "the handle is released");
        rig.AssertMessagesAreClean();
    }

    private static async Task ADistrustedAgentGetsNothingButAStopAsync()
    {
        using var rig = new Rig(configureTransport: transport => transport.PressAnswer =
            (press, index) => press == "StartLive" ? PressOutcome.Garbage : PressOutcome.Accept);
        var client = (await rig.Lifecycle.EnsureStartedAsync()).Client!;
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => client.PressAsync(WpdPress.StartLive));
        Check.True(rig.Lifecycle.Snapshot.IsDistrusted, "the broken answer marks the Agent as distrusted");
        Check.True(rig.Lifecycle.Snapshot.PressAttempted, "the press is counted");

        // The Agent is alive and may hold a session: it is neither replaced nor killed.
        var again = await rig.Lifecycle.EnsureStartedAsync();
        Check.True(again.Succeeded && ReferenceEquals(client, again.Client), "the same Agent is kept");
        Check.Equal(1, rig.Launcher.Launches.Count);

        var operationsBefore = rig.Transports[0].Operations.Count;
        var shutdown = await rig.Lifecycle.ShutdownAsync();
        Check.True(shutdown.Completed, "the stop is confirmed");
        var after = rig.Transports[0].Operations.Skip(operationsBefore).ToList();
        Check.True(after.All(operation => operation is "press" or "state"), "only a stop and state reads are sent");
        Check.True(
            rig.Transports[0].Presses.Skip(1).All(press => press.Press == "StopLive"),
            "the only press sent after the broken answer is a stop");
        Check.Equal(0, rig.Launcher.Launches[0].Process.TerminateCalls);
        rig.AssertMessagesAreClean();
    }

    private static async Task TheProductionConstructorStartsNothingAsync()
    {
        using var rig = new Rig();
        await using var lifecycle = new WpdCameraAgentLifecycle(rig.BaseDirectory, rig.AgentPath);
        var snapshot = lifecycle.Snapshot;
        Check.Equal(WpdAgentLifecyclePhase.NotStarted, snapshot.Phase);
        Check.Equal(0L, snapshot.Generation);
        Check.False(snapshot.PressAttempted, "nothing was pressed");

        // The parent identity the app hands to the Agent is this process's ID and creation time.
        var parent = SystemWpdAgentProcessLauncher.CurrentProcessIdentity();
        Check.Equal(Environment.ProcessId, parent.ProcessId);
        using var current = System.Diagnostics.Process.GetCurrentProcess();
        Check.Equal(current.StartTime.ToFileTimeUtc(), parent.CreationFileTime);
        Check.True(parent.CreationFileTime > 0, "the creation time is a FILETIME");

        // The value is the one GetProcessTimes reports for this process (a UTC FILETIME), which is what the Agent compares.
        Check.True(
            NativeProcessTimes.GetProcessTimes(current.SafeHandle, out var creation, out _, out _, out _),
            "GetProcessTimes answers for this process");
        Check.Equal(creation, parent.CreationFileTime);
        Check.Equal(creation.ToString(), WpdCameraAgentLaunch.BuildArguments("ok", parent)[5]);

        // Closing something that never started is complete and starts nothing.
        Check.True((await lifecycle.ShutdownAsync()).Completed, "closing a never-started lifecycle completes");
    }

    private static async Task EachAgentExitCodeHasItsOwnFixedSentenceAndNothingStartsAgainAsync()
    {
        // The entry's exit codes: 2 arguments, 3 parent, 4 SDK module, 5 COM, 6 lease, 7 serving, 8 pipe, 9 session fault,
        // 10 session not confirmed closed. Each reaches the person as its own fixed sentence, with the code, no path
        // and no restart.
        var sentences = new Dictionary<int, string>();

        // What a person is told to do next. Code 0 of a running Agent is the end of its fixed running time (#451): the person starts it again with the button.
        static string[] NextStepWords(int code) => code == 0 ? new[] { "起動する" } : new[] { "もう一度始め", "開き直", "入れ直" };

        foreach (var code in new[] { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 })
        {
            // The Agent ends while it is starting.
            using var starting = new Rig(configureTransport: transport => transport.HelloIoFailures = int.MaxValue);
            starting.OnDelay = () => starting.Launcher.Launches[0].Process.Exit(code);
            var failed = await starting.Lifecycle.EnsureStartedAsync();
            Check.Equal(WpdAgentStartFailure.ExitedDuringStart, failed.Failure);
            Check.True(failed.Message.Contains($"終了コード {code}", StringComparison.Ordinal), "the code is in the sentence");
            Check.False(failed.Message.Contains("決まった時間", StringComparison.Ordinal), "an Agent that ended while it was starting did not reach the end of its running time");
            starting.Messages.Add(failed.Message);
            starting.AssertMessagesAreClean();
            Check.Equal(1, starting.Launcher.Launches.Count);

            // The Agent ends while it is running.
            using var running = new Rig();
            await running.Lifecycle.EnsureStartedAsync();
            running.Launcher.Launches[0].Process.Exit(code);
            var ended = running.Lifecycle.Snapshot;
            Check.Equal(WpdAgentLifecyclePhase.Exited, ended.Phase);
            Check.True(ended.Message.Contains($"終了コード {code}", StringComparison.Ordinal), "the code is in the sentence");
            Check.True(NextStepWords(code).Any(word => ended.Message.Contains(word, StringComparison.Ordinal)) && ended.Message.Contains("映像の表示は止まりました", StringComparison.Ordinal) && !ended.Message.Contains("ライブは止まっています", StringComparison.Ordinal), "the display is stopped, the camera is not said to be stopped, and a person has to start it again");
            // The sentence says "ended" once: what happened, why, what became of the display, what to do.
            Check.Equal(1, System.Text.RegularExpressions.Regex.Count(ended.Message, "終了しました"));
            var displayAt = ended.Message.IndexOf("映像の表示は止まりました", StringComparison.Ordinal);
            var codeAt = ended.Message.IndexOf($"終了コード {code}", StringComparison.Ordinal);
            Check.True(codeAt >= 0 && codeAt < displayAt, "the cause comes before what became of the display");
            Check.True(
                NextStepWords(code).Any(word => ended.Message.IndexOf(word, displayAt, StringComparison.Ordinal) > displayAt),
                "what to do next comes last");
            if (code == 0)
            {
                // The end of the running time is said as that, and does not ask the person to report it (#451). The length of the time is not in the sentence.
                Check.True(ended.Message.Contains("決まった時間", StringComparison.Ordinal) && ended.Message.Contains("[カメラ用のプログラムを起動する]", StringComparison.Ordinal),
                    "code 0 says the fixed running time ended and names the button");
                Check.False(ended.Message.Contains("連絡してください", StringComparison.Ordinal), "code 0 does not ask the person to report it");
                Check.False(ended.Message.Contains("時間です", StringComparison.Ordinal) || System.Text.RegularExpressions.Regex.IsMatch(ended.Message, "[0-9０-９]+ ?時間"),
                    "code 0 does not write the length of the running time");
            }
            running.AssertMessagesAreClean();
            Check.Equal(1, running.Launcher.Launches.Count);

            sentences[code] = WpdCameraAgentLifecycle.ExitReason(code);
        }

        // Codes 2 to 10 each have a sentence of their own; the rest share the plain form.
        var own = new[] { 2, 3, 4, 5, 6, 7, 8, 9, 10 };
        Check.Equal(own.Length, own.Select(code => sentences[code].Replace(code.ToString(System.Globalization.CultureInfo.InvariantCulture), string.Empty)).Distinct().Count());
        Check.True(
            own.All(code => !sentences[code].StartsWith("終了コード", StringComparison.Ordinal)),
            "each entry exit code has its own sentence");
        Check.True(sentences[11].StartsWith("終了コード", StringComparison.Ordinal), "an unknown code has the plain sentence");
        // Code 4 is the SDK module found inside the Agent itself. It is not another app that was running.
        Check.True(sentences[4].Contains("部品", StringComparison.Ordinal) && !sentences[4].Contains("ほかのカメラ用アプリ", StringComparison.Ordinal), "code 4 names the module inside the program");
        // Code 10 means the stop was not confirmed: no sentence for it says the camera stopped.
        Check.True(sentences[10].Contains("確かめられない", StringComparison.Ordinal) && !sentences[10].Contains("止まりました", StringComparison.Ordinal), "code 10 does not claim a stop");
        Check.True(sentences[1].StartsWith("終了コード", StringComparison.Ordinal), "an ordinary code has the plain sentence");
        Check.True(
            !sentences[0].StartsWith("終了コード", StringComparison.Ordinal) && sentences[0].Contains("決まった時間", StringComparison.Ordinal) &&
            !sentences[0].Contains("連絡", StringComparison.Ordinal),
            "code 0 has its own sentence, which is the end of the running time and not a fault to report");
        Check.True(
            sentences.Values.All(sentence => sentence.IndexOfAny(['\\', '/']) < 0 && !sentence.Contains("自動で", StringComparison.Ordinal)),
            "no sentence has a path or promises a restart");
    }

    private static async Task TheAgentsStandardErrorIsKeptSanitizedAndBoundedAsync()
    {
        // Fake values only: a user-profile path, a user name inside a path, a 32-digit identifier and a labelled value.
        const string fakePath = "C:\\Users\\fixture-user\\AppData\\Local\\Fixture\\map.json";
        const string fakeIdentifier = "0123456789abcdef0123456789abcdef";
        var log = new WpdAgentDiagnosticLog();
        var text = string.Join(
            "\n",
            $"camera failure: cannot read {fakePath}",
            $"alias CAM-A opened id {fakeIdentifier}",
            "serial=FIXTURE-SERIAL-0001 ready",
            "plain line without anything private");
        await log.CaptureAsync(new StringReader(text));

        var kept = log.Lines;
        Check.Equal(4, kept.Count);
        var formatted = log.Format();
        foreach (var secret in new[] { "fixture-user", "AppData", fakeIdentifier, "FIXTURE-SERIAL-0001", "C:\\" })
        {
            Check.False(formatted.Contains(secret, StringComparison.Ordinal), $"the kept log carries no '{secret}'");
        }

        Check.True(formatted.Contains("plain line without anything private", StringComparison.Ordinal), "an ordinary line is kept");
        Check.Equal(0L, log.DroppedLineCount);

        // A carriage return ends a line as well, and empty lines are not kept.
        var crlf = new WpdAgentDiagnosticLog();
        await crlf.CaptureAsync(new StringReader("one\r\n\r\ntwo\rthree"));
        Check.True(crlf.Lines.SequenceEqual(["one", "two", "three"]), "lines are split on any line break");

        // The number of lines is bounded. The oldest lines are the ones dropped, so the newest line is always kept.
        // The dropped count is one line of the text, after the heading and before the kept lines.
        var many = new WpdAgentDiagnosticLog();
        await many.CaptureAsync(new StringReader(string.Join("\n", Enumerable.Range(0, WpdAgentDiagnosticLog.MaximumLines + 25).Select(index => $"line {index}"))));
        Check.Equal(WpdAgentDiagnosticLog.MaximumLines, many.Lines.Count);
        Check.Equal(25L, many.DroppedLineCount);
        Check.Equal(WpdAgentDiagnosticLog.MaximumLines + 2, many.Format().Split('\n').Length);
        Check.Equal("line 25", many.Lines[0]);
        Check.Equal($"line {WpdAgentDiagnosticLog.MaximumLines + 24}", many.Lines[^1]);
        Check.False(many.Lines.Contains("line 24"), "the oldest lines are the ones dropped");
        var manyText = many.Format().Split('\n');
        Check.True(manyText[0].StartsWith("カメラ用のプログラムの診断（開発者向けの記録です", StringComparison.Ordinal), "the heading says who the record is for");
        Check.Equal("（上限に達したため、古い 25 行は残していません）", manyText[1]);
        Check.Equal("line 25", manyText[2]);
        Check.Equal($"line {WpdAgentDiagnosticLog.MaximumLines + 24}", manyText[^1]);

        // The same line of one camera, repeated, is one line with a count. Two cameras answering in turn are each folded,
        // and the folding never uses up the line bound.
        const string failureA = "wpd_camera_agent CAM-A transport_command_failed=1 operation=0 dispatch=0x0 command=0x0 mtp=0x2019 error=6";
        const string failureB = "wpd_camera_agent CAM-B transport_command_failed=1 operation=0 dispatch=0x0 command=0x0 mtp=0x2019 error=6";
        var alternating = new WpdAgentDiagnosticLog();
        for (var turn = 0; turn < 48; turn++)
        {
            alternating.Append(failureA);
            alternating.Append(failureB);
        }

        Check.True(alternating.Lines.SequenceEqual([$"{failureA} （×48）", $"{failureB} （×48）"]), "two cameras repeating in turn are two counted lines, in the order they first came");
        Check.Equal(0L, alternating.DroppedLineCount);
        var longRun = new WpdAgentDiagnosticLog();
        for (var turn = 0; turn < 5000; turn++)
        {
            longRun.Append(failureA);
        }

        Check.True(longRun.Lines.SequenceEqual([$"{failureA} （×5000）"]), "a long run is one line");
        Check.Equal(0L, longRun.DroppedLineCount);

        // A line that differs, a line that names no camera, or more than one line of the other camera in between ends the run.
        const string capture = "capture_pair stage=hold outcome=failed reason=out-of-focus";
        var mixed = new WpdAgentDiagnosticLog();
        foreach (var line in new[] { failureA, failureA, capture, failureA, failureA, failureB, "wpd_camera_agent CAM-A other=1", failureA })
        {
            mixed.Append(line);
        }

        Check.True(
            mixed.Lines.SequenceEqual([$"{failureA} （×2）", capture, $"{failureA} （×2）", failureB, "wpd_camera_agent CAM-A other=1", failureA]),
            "a capture line is a barrier and a different line of the camera ends its run");
        var crowded = new WpdAgentDiagnosticLog();
        foreach (var line in new[] { failureA, failureB, "wpd_camera_agent CAM-B other=1", failureA })
        {
            crowded.Append(line);
        }

        Check.Equal(4, crowded.Lines.Count);

        // A repeat is still sanitized before it is compared and kept: a path or an identifier never survives in a counted line.
        var repeatedSecret = new WpdAgentDiagnosticLog();
        for (var index = 0; index < 3; index++)
        {
            repeatedSecret.Append($"wpd_camera_agent CAM-A failed serial=FIXTURE-SERIAL-0002 at {fakePath}");
        }

        Check.Equal(1, repeatedSecret.Lines.Count);
        Check.True(repeatedSecret.Lines[0].EndsWith("（×3）", StringComparison.Ordinal), "the three equal lines are folded");
        foreach (var secret in new[] { "fixture-user", "AppData", "FIXTURE-SERIAL-0002", "C:\\" })
        {
            Check.False(repeatedSecret.Format().Contains(secret, StringComparison.Ordinal), $"the folded line carries no '{secret}'");
        }

        // Dropping an old counted line counts every line it stood for, and the newer lines stay.
        var evicting = new WpdAgentDiagnosticLog();
        for (var index = 0; index < 5; index++)
        {
            evicting.Append(failureA);
        }

        for (var index = 0; index < WpdAgentDiagnosticLog.MaximumLines; index++)
        {
            evicting.Append($"later line {index}");
        }

        Check.Equal(WpdAgentDiagnosticLog.MaximumLines, evicting.Lines.Count);
        Check.Equal(5L, evicting.DroppedLineCount);
        Check.Equal("later line 0", evicting.Lines[0]);
        Check.True(evicting.Format().Contains("古い 5 行は残していません", StringComparison.Ordinal), "the count of the old lines is in the text");
        evicting.Append(failureA);
        Check.Equal(failureA, evicting.Lines[^1]);
        Check.Equal(6L, evicting.DroppedLineCount);

        // A line that is cut for being too long is not an old line: it has its own note, at the end.
        var cut = new WpdAgentDiagnosticLog();
        await cut.CaptureAsync(new StringReader(new string('b', 2 * WpdAgentDiagnosticLog.MaximumLineInputCharacters) + "\nafter"));
        var cutText = cut.Format().Split('\n');
        Check.Equal("after", cutText[^2]);
        Check.True(cutText[^1].StartsWith("（1 行は読み取れなかったか、長すぎて途中で切っています", StringComparison.Ordinal), "a cut line has its own note");
        Check.False(cut.Format().Contains("古い", StringComparison.Ordinal), "a cut line is not called old");

        // A line the sanitizer cannot handle is dropped and counted, and the reading goes on to the end.
        var unlucky = new WpdAgentDiagnosticLog(line => line!.Contains("boom", StringComparison.Ordinal)
            ? throw new InvalidOperationException("The sanitizer failed.")
            : line!);
        await unlucky.CaptureAsync(new StringReader("first\nboom one\nsecond\nboom two\nthird"));
        Check.True(unlucky.Lines.SequenceEqual(["first", "second", "third"]), "lines after a failing line are still read");
        Check.Equal(2L, unlucky.DroppedLineCount);

        // The total size is bounded.
        var wide = new WpdAgentDiagnosticLog();
        var longLine = new string('x', 400) + " end";
        await wide.CaptureAsync(new StringReader(string.Join("\n", Enumerable.Repeat(longLine, 150))));
        Check.True(wide.Lines.Sum(line => line.Length) <= WpdAgentDiagnosticLog.MaximumTotalCharacters, "the total size is bounded");
        Check.True(wide.Lines.Count < 150 && wide.DroppedLineCount == 150 - wide.Lines.Count, "what does not fit is counted");

        // One very long line is cut, not kept whole, and is counted. Reading goes on to the end after it.
        var huge = new WpdAgentDiagnosticLog();
        var hugeText = new string('a', 3 * WpdAgentDiagnosticLog.MaximumLineInputCharacters) + "\nlast line";
        await huge.CaptureAsync(new StringReader(hugeText));
        Check.True(huge.Lines.All(line => line.Length <= 512), "a kept line is at most the sanitizer's output bound");
        Check.True(huge.Lines.Contains("last line"), "reading went on to the end after a long line");
        Check.Equal(1L, huge.DroppedLineCount);

        // A reader that fails mid-way ends the capture without throwing.
        var failing = new WpdAgentDiagnosticLog();
        await failing.CaptureAsync(new FailingReader("before the failure\n"));
        Check.True(failing.Lines.Contains("before the failure"), "lines read before the failure are kept");

        // The stage never carries this text: its sources do not touch the log, and the host only exposes it as its own text.
        foreach (var name in new[] { "WpdLiveStageViewModel.cs", "WpdLivePaneViewModel.cs" })
        {
            var source = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "sources", name));
            Check.False(
                source.Contains("DiagnosticText", StringComparison.Ordinal) || source.Contains("WpdAgentDiagnosticLog", StringComparison.Ordinal),
                $"{name} does not read the Agent's diagnostic log");
        }

        // The production lifecycle starts with an empty log.
        using var rig = new Rig();
        await using var lifecycle = new WpdCameraAgentLifecycle(rig.BaseDirectory, rig.AgentPath);
        Check.Equal(string.Empty, lifecycle.DiagnosticText);
    }

    private sealed class FailingReader(string first) : TextReader
    {
        private bool _gaveFirst;

        public override ValueTask<int> ReadAsync(Memory<char> buffer, CancellationToken cancellationToken = default)
        {
            if (_gaveFirst)
            {
                throw new IOException("The handle was released.");
            }

            _gaveFirst = true;
            first.AsSpan().CopyTo(buffer.Span);
            return ValueTask.FromResult(first.Length);
        }
    }

    private static class NativeProcessTimes
    {
        [System.Runtime.InteropServices.DllImport("kernel32.dll", SetLastError = true)]
        [return: System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.Bool)]
        public static extern bool GetProcessTimes(
            Microsoft.Win32.SafeHandles.SafeProcessHandle process,
            out long creationTime,
            out long exitTime,
            out long kernelTime,
            out long userTime);
    }

    private static void ArgumentsAndParentIdentityAreChecked()
    {
        var parent = new WpdParentIdentity(10, 20);
        Check.Equal(6, WpdCameraAgentLaunch.BuildArguments("ok.name-1_x", parent).Count);
        foreach (var bad in new[] { "", "has space", "has\\slash", "a/b", "名前", new string('a', 121) })
        {
            Check.Throws<ArgumentException>(() => WpdCameraAgentLaunch.BuildArguments(bad, parent));
        }

        Check.Throws<ArgumentException>(() => WpdCameraAgentLaunch.BuildArguments("ok", new WpdParentIdentity(0, 20)));
        Check.Throws<ArgumentException>(() => WpdCameraAgentLaunch.BuildArguments("ok", new WpdParentIdentity(10, 0)));
        var first = WpdCameraAgentLaunch.NewPipeName();
        var second = WpdCameraAgentLaunch.NewPipeName();
        Check.True(first != second, "a pipe name is new every time");
        Check.True(
            first.Length <= 120 && first.All(character => char.IsAsciiLetterOrDigit(character) || character is '.' or '-' or '_'),
            "the pipe name uses only allowed characters");
    }

    private static void SourcesStartNoLiveViewAndKillOnlyThroughOneGate()
    {
        var lifecycle = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "sources", "WpdCameraAgentLifecycle.cs"));
        var launcher = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "sources", "SystemWpdAgentProcessLauncher.cs"));

        // The lifecycle never presses a start, never asks for a frame, never kills, and starts no process itself.
        Check.False(lifecycle.Contains("WpdPress.StartLive", StringComparison.Ordinal), "no start press in the lifecycle");
        Check.False(lifecycle.Contains("Client.GetFrameAsync(", StringComparison.Ordinal), "no frame request in the lifecycle");
        Check.False(lifecycle.Contains(".Kill(", StringComparison.Ordinal), "no kill in the lifecycle");
        Check.False(lifecycle.Contains("ProcessStartInfo", StringComparison.Ordinal), "no process start in the lifecycle");
        Check.False(lifecycle.Contains("Environment.", StringComparison.Ordinal), "no environment in the lifecycle");
        Check.False(lifecycle.Contains("DllImport", StringComparison.Ordinal) ||
                    lifecycle.Contains("LibraryImport", StringComparison.Ordinal), "no native call in the lifecycle");

        // The one place a child is ended is guarded by the press count.
        Check.Equal(1, CountOccurrences(lifecycle, ".TryTerminate("));
        var gateStart = lifecycle.IndexOf("private bool TerminateIfNothingWasPressed(", StringComparison.Ordinal);
        Check.True(gateStart > 0, "the gate method exists");
        var gate = lifecycle[gateStart..];
        gate = gate[..gate.IndexOf("/// <summary>", StringComparison.Ordinal)];
        Check.True(
            gate.Contains("TryBeginEnding(", StringComparison.Ordinal) &&
            gate.IndexOf("TryBeginEnding(", StringComparison.Ordinal) < gate.IndexOf(".TryTerminate(", StringComparison.Ordinal),
            "the press count is checked before the child is ended");

        // The launcher adds arguments one by one from the given list, and adds no environment value.
        Check.True(launcher.Contains("startInfo.ArgumentList.Add(argument)", StringComparison.Ordinal), "arguments come from the list");
        Check.False(launcher.Contains("Environment", StringComparison.Ordinal), "the launcher adds no environment value");
        Check.Equal(1, CountOccurrences(launcher, "ArgumentList.Add("));
        Check.Equal(1, CountOccurrences(launcher, "process.Start()"));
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

    private static async Task<WpdAgentShutdownResult> DisposeAndReadAsync(this WpdCameraAgentLifecycle lifecycle)
    {
        // DisposeAsync never throws and never kills; its result is the snapshot afterwards.
        await lifecycle.DisposeAsync();
        var snapshot = lifecycle.Snapshot;
        return new WpdAgentShutdownResult(snapshot.Phase == WpdAgentLifecyclePhase.Closed, snapshot.Message);
    }

    private enum PressOutcome
    {
        Accept,
        Refuse,
        NoAnswer,
        Garbage,
    }

    private sealed class FakeProcess(int id) : IWpdAgentProcess
    {
        private bool _exited;
        private int? _exitCode;

        public int Id { get; } = id;

        public bool HasExited => _exited;

        public int? ExitCode => _exited ? _exitCode : null;

        public bool TerminateWorks { get; set; } = true;

        /// <summary>The end of the child throws (a handle or a right that the real process could not use), as no real process is expected to.</summary>
        public bool TerminateThrows { get; set; }

        /// <summary>The release of the handle throws.</summary>
        public bool DisposeThrows { get; set; }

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
            if (TerminateThrows)
            {
                throw new UnauthorizedAccessException("The fake process cannot be ended.");
            }

            if (TerminateWorks)
            {
                Exit(-1);
            }

            return _exited;
        }

        public void Dispose()
        {
            if (DisposeThrows)
            {
                throw new InvalidOperationException("The fake handle cannot be released.");
            }

            Disposed = true;
        }
    }

    private sealed record LaunchRecord(string ExecutablePath, IReadOnlyList<string> Arguments, FakeProcess Process);

    private sealed class FakeLauncher : IWpdAgentProcessLauncher
    {
        private int _nextProcessId = 5000;

        public List<LaunchRecord> Launches { get; } = [];

        public bool ThrowOnStart { get; set; }

        public bool TerminateWorks { get; set; } = true;

        /// <summary>Given to every child started from now on.</summary>
        public bool TerminateThrows { get; set; }

        /// <summary>Given to every child started from now on.</summary>
        public bool DisposeThrows { get; set; }

        public int? FixedProcessId { get; set; }

        public IWpdAgentProcess Start(string executablePath, IReadOnlyList<string> arguments)
        {
            if (ThrowOnStart)
            {
                throw new InvalidOperationException("The fake launcher refuses to start.");
            }

            var process = new FakeProcess(FixedProcessId ?? _nextProcessId++)
            {
                TerminateWorks = TerminateWorks,
                TerminateThrows = TerminateThrows,
                DisposeThrows = DisposeThrows,
            };
            Launches.Add(new LaunchRecord(executablePath, arguments.ToArray(), process));
            return process;
        }
    }

    /// <summary>
    /// An Agent that speaks the real protocol: it echoes the request ID and builds real envelopes, so the real
    /// client and codec check the answers. It records every request it sees.
    /// </summary>
    private sealed class FakeAgentTransport : IHardwareCameraAgentTransport
    {
        private static readonly string[] Aliases = ["CAM-A", "CAM-B"];
        private int _stopReadsLeft = -1;

        public List<string> Operations { get; } = [];

        public List<(string Press, string Id)> Presses { get; } = [];

        public string CameraState { get; private set; } = "stopped";

        public int HelloIoFailures { get; set; }

        /// <summary>An error the first hello throws, whatever its kind. Null means the hello is answered.</summary>
        public Exception? HelloError { get; set; }

        /// <summary>Called when a hello arrives, before it is answered or its error is thrown.</summary>
        public Action? OnHello { get; set; }

        public bool GarbageHello { get; set; }

        public bool RefuseHello { get; set; }

        /// <summary>How many state reads show "stopping" after a stop is accepted. <see cref="int.MaxValue"/> means never.</summary>
        public int StopReads { get; set; }

        public Func<string, int, PressOutcome> PressAnswer { get; set; } = static (_, _) => PressOutcome.Accept;

        public Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default)
        {
            using var request = JsonDocument.Parse(requestJson);
            var root = request.RootElement;
            var requestId = root.GetProperty("requestId").GetString()!;
            var operation = root.GetProperty("operation").GetString()!;
            Operations.Add(operation);
            return Task.FromResult(operation switch
            {
                "hello" => Hello(requestId),
                "state" => State(requestId),
                "press" => Press(requestId, root.GetProperty("payload")),
                _ => throw new InvalidOperationException("The lifecycle sent an operation it must not send."),
            });
        }

        private string Hello(string requestId)
        {
            OnHello?.Invoke();
            if (HelloError is { } error)
            {
                throw error;
            }

            if (HelloIoFailures > 0)
            {
                if (HelloIoFailures != int.MaxValue)
                {
                    HelloIoFailures--;
                }

                throw new IOException("The pipe is not there yet.");
            }

            if (GarbageHello)
            {
                return "not json";
            }

            if (RefuseHello)
            {
                return Envelope(requestId, false, WpdCameraAgentProtocol.RefusalCodes.AgentFailure, Detail());
            }

            return Envelope(requestId, true, WpdCameraAgentProtocol.ResultCodes.Hello, new JsonObject
            {
                ["stage"] = WpdCameraAgentProtocol.Stage,
                ["cameras"] = new JsonArray(Aliases.Select(alias => (JsonNode?)alias).ToArray()),
                ["presses"] = new JsonArray("StartLive", "StopLive"),
            });
        }

        private string State(string requestId)
        {
            if (_stopReadsLeft == 0)
            {
                CameraState = "stopped";
                _stopReadsLeft = -1;
            }
            else if (_stopReadsLeft > 0 && _stopReadsLeft != int.MaxValue)
            {
                _stopReadsLeft--;
            }

            var live = CameraState is "live" or "stopping";
            var cameras = new JsonArray(Aliases.Select(alias => (JsonNode?)new JsonObject
            {
                ["alias"] = alias,
                ["state"] = CameraState,
                ["frameCount"] = live ? 5 : 0,
                ["frameAgeMs"] = live ? 40 : null,
                ["failureText"] = string.Empty,
            }).ToArray());
            var startAllowed = CameraState == "stopped";
            var stopAllowed = CameraState == "live";
            return Envelope(requestId, true, WpdCameraAgentProtocol.ResultCodes.State, new JsonObject
            {
                ["cameras"] = cameras,
                ["presses"] = new JsonArray(
                    new JsonObject
                    {
                        ["press"] = "StartLive",
                        ["allowed"] = startAllowed,
                        ["reason"] = startAllowed ? string.Empty : "ライブは動いています",
                    },
                    new JsonObject
                    {
                        ["press"] = "StopLive",
                        ["allowed"] = stopAllowed,
                        ["reason"] = stopAllowed ? string.Empty : "ライブは止まっています",
                    }),
            });
        }

        private string Press(string requestId, JsonElement payload)
        {
            var press = payload.GetProperty("press").GetString()!;
            var pressId = payload.GetProperty("pressId").GetString()!;
            var index = Presses.Count(existing => existing.Press == press);
            Presses.Add((press, pressId));
            switch (PressAnswer(press, index))
            {
                case PressOutcome.NoAnswer:
                    throw new IOException("The pipe closed before an answer came.");
                case PressOutcome.Garbage:
                    return "not json";
                case PressOutcome.Refuse:
                    return Envelope(requestId, false, WpdCameraAgentProtocol.RefusalCodes.PressNotAllowed, Detail());
            }

            if (press == "StartLive")
            {
                CameraState = "live";
            }
            else if (press == "StopLive")
            {
                CameraState = StopReads == 0 ? "stopped" : "stopping";
                _stopReadsLeft = StopReads;
            }

            return Envelope(requestId, true, WpdCameraAgentProtocol.ResultCodes.PressAccepted, new JsonObject
            {
                ["press"] = press,
                ["pressId"] = pressId,
            });
        }

        private static JsonObject Detail() => new() { ["detail"] = "The request was not accepted." };

        private static string Envelope(string requestId, bool success, string resultCode, JsonObject payload) =>
            new JsonObject
            {
                ["schemaVersion"] = WpdCameraAgentProtocol.SchemaVersion,
                ["simulation"] = false,
                ["marker"] = WpdCameraAgentProtocol.Marker,
                ["requestId"] = requestId,
                ["success"] = success,
                ["resultCode"] = resultCode,
                ["payload"] = payload,
            }.ToJsonString();
    }

    private sealed class Rig : IDisposable
    {
        public const int ParentProcessId = 4321;
        public const long ParentCreationFileTime = 133_000_000_000_000_000;

        public static readonly WpdAgentLifecycleOptions Options = new()
        {
            StartupAttempts = 4,
            StopPollAttempts = 6,
            MaxStopPresses = 3,
        };

        private readonly Action<FakeAgentTransport>? _configureTransport;
        private readonly bool _useRealTransport;

        public Rig(
            Action<FakeAgentTransport>? configureTransport = null,
            Func<string>? pipeNameFactory = null,
            bool useRealTransport = false,
            int? agentProcessId = null)
        {
            _configureTransport = configureTransport;
            _useRealTransport = useRealTransport;
            Root = Path.Combine(Path.GetTempPath(), "A0CameraStitcher-wpd-lifecycle", Guid.NewGuid().ToString("N"));
            BaseDirectory = Path.Combine(Root, "app");
            Directory.CreateDirectory(BaseDirectory);
            AgentPath = Path.Combine(BaseDirectory, AgentFileName);
            File.WriteAllBytes(AgentPath, [0x4d, 0x5a]);
            ResolvedAgentPath = Path.GetFullPath(AgentPath);
            Launcher = new FakeLauncher { FixedProcessId = agentProcessId };
            Lifecycle = new WpdCameraAgentLifecycle(
                BaseDirectory,
                AgentPath,
                Launcher,
                ParentIdentity,
                pipeNameFactory ?? WpdCameraAgentLaunch.NewPipeName,
                CreateTransport,
                static transport => new WpdCameraAgentClient(transport),
                DelayAsync,
                Options);
        }

        public string Root { get; }

        public string BaseDirectory { get; }

        public string AgentPath { get; }

        public string ResolvedAgentPath { get; }

        public FakeLauncher Launcher { get; }

        public WpdCameraAgentLifecycle Lifecycle { get; }

        public List<FakeAgentTransport> Transports { get; } = [];

        public List<(string PipeName, int AgentProcessId)> TransportRequests { get; } = [];

        public List<TimeSpan> Delays { get; } = [];

        public List<string> Messages { get; } = [];

        public Action<FakeAgentTransport>? ConfigureNextTransport { get; set; }

        public Action? OnDelay { get; set; }

        public static WpdParentIdentity ParentIdentity() => new(ParentProcessId, ParentCreationFileTime);

        public IHardwareCameraAgentTransport CreateTransport(string pipeName, int agentProcessId)
        {
            TransportRequests.Add((pipeName, agentProcessId));
            if (_useRealTransport)
            {
                return new NamedPipeHardwareCameraAgentTransport(pipeName, agentProcessId, TimeSpan.FromSeconds(10));
            }

            var transport = new FakeAgentTransport();
            (ConfigureNextTransport ?? _configureTransport)?.Invoke(transport);
            ConfigureNextTransport = null;
            Transports.Add(transport);
            return transport;
        }

        public Task DelayAsync(TimeSpan delay, CancellationToken cancellationToken)
        {
            Delays.Add(delay);
            OnDelay?.Invoke();
            return Task.CompletedTask;
        }

        /// <summary>The words shown to the person carry no path, no device identifier and no machine or user name.</summary>
        public void AssertMessagesAreClean()
        {
            var snapshot = Lifecycle.Snapshot;
            Messages.Add(snapshot.Message);
            foreach (var message in Messages)
            {
                Check.False(message.Contains('\\') || message.Contains('/'), "a message holds no path separator");
                Check.False(message.Contains(Root, StringComparison.OrdinalIgnoreCase), "a message holds no test path");
                Check.False(message.Contains(AgentFileName, StringComparison.OrdinalIgnoreCase), "a message holds no file name");
                Check.False(message.Contains("usb#", StringComparison.OrdinalIgnoreCase), "a message holds no device identifier");
                foreach (var name in new[] { Environment.MachineName, Environment.UserName })
                {
                    // A very short name would match ordinary words, so only names of six letters or more are looked for.
                    Check.False(
                        name.Length >= 6 && message.Contains(name, StringComparison.OrdinalIgnoreCase),
                        "a message holds no machine or user name");
                }
                Check.False(message.Contains(WpdCameraAgentLaunch.PipeNamePrefix, StringComparison.Ordinal), "a message holds no pipe name");
            }
        }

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
}
