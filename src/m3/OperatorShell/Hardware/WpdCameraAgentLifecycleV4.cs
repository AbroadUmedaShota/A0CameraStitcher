using System.Diagnostics;
using System.IO;
using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.Hardware;

/// <summary>One version-four Camera Agent, using the shared process, peer and press-attempt guards.</summary>
internal sealed class WpdCameraAgentLifecycleV4 : IAsyncDisposable
{
    private readonly WpdAgentProcessHost<IWpdCameraAgentClientV4> _host;
    private readonly WpdAgentAnswerTimes _answerTimes = new();

    internal WpdCameraAgentLifecycleV4(string baseDirectory, string agentExecutablePath)
        : this(baseDirectory, agentExecutablePath, new WpdAgentDiagnosticLog())
    {
    }

    private WpdCameraAgentLifecycleV4(string baseDirectory, string agentExecutablePath, WpdAgentDiagnosticLog diagnostics)
        : this(baseDirectory, agentExecutablePath, new SystemWpdAgentProcessLauncher(diagnostics),
            SystemWpdAgentProcessLauncher.CurrentProcessIdentity, WpdCameraAgentLaunch.NewPipeName,
            static (pipeName, processId) => new NamedPipeHardwareCameraAgentTransport(
                pipeName, processId, connectTimeout: WpdCameraAgentLaunch.PipeConnectTimeout),
            static transport => new WpdCameraAgentClientV4(transport), Task.Delay, new WpdAgentLifecycleOptions(), diagnostics)
    {
    }

    internal WpdCameraAgentLifecycleV4(string baseDirectory, string agentExecutablePath,
        IWpdAgentProcessLauncher launcher, Func<WpdParentIdentity> parentIdentity, Func<string> pipeNameFactory,
        Func<string, int, IHardwareCameraAgentTransport> transportFactory,
        Func<IHardwareCameraAgentTransport, IWpdCameraAgentClientV4> clientFactory,
        Func<TimeSpan, CancellationToken, Task> delay, WpdAgentLifecycleOptions options, WpdAgentDiagnosticLog? diagnostics = null)
    {
        StartsRealAgent = launcher is SystemWpdAgentProcessLauncher;
        _host = new WpdAgentProcessHost<IWpdCameraAgentClientV4>(
            baseDirectory, agentExecutablePath, launcher, parentIdentity, pipeNameFactory, transportFactory,
            new WpdAgentTalkV4(clientFactory, options, delay, _answerTimes), options, diagnostics);
    }

    public bool StartsRealAgent { get; }
    public WpdAgentLifecycleSnapshot Snapshot => _host.Snapshot;

    public string DiagnosticText
    {
        get
        {
            var agent = _host.DiagnosticText;
            var own = _answerTimes.Format();
            return agent.Length == 0 ? own : own.Length == 0 ? agent : agent + "\n" + own;
        }
    }

    public Task<WpdAgentStartOutcome<IWpdCameraAgentClientV4>> EnsureStartedAsync(CancellationToken token = default) =>
        _host.EnsureStartedAsync(token);

    public Task<WpdAgentShutdownResult> ShutdownAsync(CancellationToken token = default) => _host.ShutdownAsync(token);

    public ValueTask DisposeAsync() => _host.DisposeAsync();
}

internal sealed class WpdAgentTalkV4(
    Func<IHardwareCameraAgentTransport, IWpdCameraAgentClientV4> createClient,
    WpdAgentLifecycleOptions options,
    Func<TimeSpan, CancellationToken, Task> delay,
    WpdAgentAnswerTimes answerTimes) : IWpdAgentTalk<IWpdCameraAgentClientV4>
{
    public IWpdCameraAgentClientV4 CreateClient(WpdAgentRun<IWpdCameraAgentClientV4> run,
        IHardwareCameraAgentTransport transport) => new PressTrackingClient(run, createClient(transport), answerTimes);

    public bool IsDistrusted(IWpdCameraAgentClientV4 client) => client.IsDistrusted;

    public async Task<WpdAgentStartFailure> HandshakeAsync(WpdAgentRun<IWpdCameraAgentClientV4> run, CancellationToken token)
    {
        for (var attempt = 0; attempt < options.StartupAttempts; attempt++)
        {
            if (run.Process.HasExited)
                return WpdAgentStartFailure.ExitedDuringStart;
            try
            {
                var reply = await run.Client.HelloAsync(token).ConfigureAwait(false);
                if (!reply.Succeeded)
                    return WpdAgentStartFailure.HelloRefused;
                return run.Client.AcceptedHello?.Stage == WpdCameraAgentProtocolV4.Stage
                    ? WpdAgentStartFailure.None : WpdAgentStartFailure.VersionMismatch;
            }
            catch (HardwareCameraAgentServerIdentityException)
            {
                return WpdAgentStartFailure.PeerNotVerified;
            }
            catch (HardwareProtocolViolationException)
            {
                return run.Client.IsVersionMismatch
                    ? WpdAgentStartFailure.VersionMismatch : WpdAgentStartFailure.AgreementBroken;
            }
            catch (Exception exception) when (exception is IOException or TimeoutException)
            {
                if (attempt + 1 < options.StartupAttempts)
                    await delay(options.StartupRetryDelay, token).ConfigureAwait(false);
            }
        }
        return run.Process.HasExited ? WpdAgentStartFailure.ExitedDuringStart : WpdAgentStartFailure.NoAnswer;
    }

    public async Task<bool> StopAndWaitAsync(WpdAgentRun<IWpdCameraAgentClientV4> run, CancellationToken token)
    {
        var client = run.Client;
        if (client.IsVersionMismatch || client.AcceptedHello is null || run.Process.HasExited)
            return run.Process.HasExited;

        var stopsSent = 1;
        var maxStops = Math.Min(options.MaxStopPresses, WpdCameraAgentLifetimeV2.MaximumStopPressesPerShutdown);
        var lastStopAccepted = await SendStopAsync(client, token).ConfigureAwait(false);
        for (var attempt = 0; attempt < options.StopPollAttempts; attempt++)
        {
            if (run.Process.HasExited)
                return true;
            await delay(options.StopPollDelay, token).ConfigureAwait(false);
            try
            {
                if (await client.GetStateAsync(token).ConfigureAwait(false) is not { Value: { } state })
                    continue;
                // Stopping the live view does not end a capture whose shutter may already
                // have fired. Keep waiting for completion and any automatic live restart.
                if (IsQuiet(state))
                    return true;
                if (lastStopAccepted && stopsSent < maxStops &&
                    state.Presses.Any(press => press.Press == WpdV4Press.StopLive && press.Allowed))
                {
                    stopsSent++;
                    lastStopAccepted = await SendStopAsync(client, token).ConfigureAwait(false);
                }
            }
            catch (Exception exception) when (IsReadFailure(exception))
            {
                // Keep the process handle after an unconfirmed stop.
            }
        }
        return run.Process.HasExited;
    }

    // The Agent can be left when no capture is open, every camera is stopped, and either the Agent offers the live start
    // again or the calibration waits for a person at its result (nothing is written before a decision). A calibration
    // that is computing, committing or composing keeps the shutdown waiting.
    private static bool IsQuiet(WpdV4StateResult state) =>
        state.Capture.Status is WpdV4CaptureStatus.None or WpdV4CaptureStatus.Ended &&
        state.Cameras.All(camera => camera.State == WpdCameraState.Stopped) &&
        (state.Presses.Any(press => press.Press == WpdV4Press.StartLive && press.Allowed) ||
         state.Calibration.Phase == WpdV4CalibrationPhase.Result);

    private static async Task<bool> SendStopAsync(IWpdCameraAgentClientV4 client, CancellationToken token)
    {
        try
        {
            return (await client.PressAsync(WpdV4Press.StopLive, token).ConfigureAwait(false)).Succeeded;
        }
        catch (Exception exception) when (IsReadFailure(exception))
        {
            return false;
        }
    }

    private static bool IsReadFailure(Exception exception) =>
        exception is IOException or TimeoutException or HardwareProtocolViolationException or InvalidOperationException;

    private sealed class PressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV4> run,
        IWpdCameraAgentClientV4 inner, WpdAgentAnswerTimes times) : IWpdCameraAgentClientV4
    {
        public IReadOnlyList<string> RegisteredAliases => inner.RegisteredAliases;
        public WpdV4HelloResult? AcceptedHello => inner.AcceptedHello;
        public bool IsDistrusted => inner.IsDistrusted;
        public bool IsVersionMismatch => inner.IsVersionMismatch;

        public Task<WpdV4Reply<WpdV4HelloResult>> HelloAsync(CancellationToken cancellationToken = default) =>
            inner.HelloAsync(cancellationToken);

        public Task<WpdV4Reply<WpdV4StateResult>> GetStateAsync(CancellationToken cancellationToken = default) =>
            inner.GetStateAsync(cancellationToken);

        public Task<WpdV4Reply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default) =>
            inner.GetFrameAsync(cameraAlias, cancellationToken);

        public Task<WpdV4Reply<WpdV4CompositeFrameResult>> GetCompositeFrameAsync(CancellationToken cancellationToken = default) =>
            inner.GetCompositeFrameAsync(cancellationToken);

        public Task<WpdV4Reply<WpdV4PressResult>> PressAsync(WpdV4Press press, CancellationToken cancellationToken = default) =>
            SendAsync(press, () => inner.PressAsync(press, cancellationToken));

        public Task<WpdV4Reply<WpdV4PressResult>> StepPositionAsync(string cameraAlias, WpdV4StepDirection direction,
            WpdV4StepSize size, int seenSerial, CancellationToken cancellationToken = default) =>
            SendAsync(WpdV4Press.StepPosition, () => inner.StepPositionAsync(cameraAlias, direction, size, seenSerial, cancellationToken));

        public Task<WpdV4Reply<WpdV4PressResult>> CapturePairAsync(int seenSerial, CancellationToken cancellationToken = default) =>
            SendAsync(WpdV4Press.CapturePair, () => inner.CapturePairAsync(seenSerial, cancellationToken));

        public Task<WpdV4Reply<WpdV4PressResult>> ReturnToAutomaticAsync(int seenSerial, CancellationToken cancellationToken = default) =>
            SendAsync(WpdV4Press.ReturnToAutomatic, () => inner.ReturnToAutomaticAsync(seenSerial, cancellationToken));

        public Task<WpdV4Reply<WpdV4PressResult>> ReleaseCameraHoldAsync(int seenHoldSerial, CancellationToken cancellationToken = default) =>
            SendAsync(WpdV4Press.ReleaseCameraHold, () => inner.ReleaseCameraHoldAsync(seenHoldSerial, cancellationToken));

        public Task<WpdV4Reply<WpdV4PressResult>> ApproveCaptureSettingsAsync(int seenSettingsSerial, CancellationToken cancellationToken = default) =>
            SendAsync(WpdV4Press.ApproveCaptureSettings, () => inner.ApproveCaptureSettingsAsync(seenSettingsSerial, cancellationToken));

        public Task<WpdV4Reply<WpdV4PressResult>> RecalibrationOpenAsync(CancellationToken cancellationToken = default) =>
            SendAsync(WpdV4Press.RecalibrationOpen, () => inner.RecalibrationOpenAsync(cancellationToken));

        public Task<WpdV4Reply<WpdV4PressResult>> RecalibrationShootAsync(WpdV4Shot shot, int seenFlowSerial,
            CancellationToken cancellationToken = default) =>
            SendAsync(WpdV4Press.RecalibrationShoot, () => inner.RecalibrationShootAsync(shot, seenFlowSerial, cancellationToken));

        public Task<WpdV4Reply<WpdV4PressResult>> RecalibrationAbortAsync(int seenFlowSerial,
            CancellationToken cancellationToken = default) =>
            SendAsync(WpdV4Press.RecalibrationAbort, () => inner.RecalibrationAbortAsync(seenFlowSerial, cancellationToken));

        public Task<WpdV4Reply<WpdV4PressResult>> RecalibrationDecideAsync(WpdV4Decision decision, int seenFlowSerial,
            int seenOutcomeId, CancellationToken cancellationToken = default) =>
            SendAsync(WpdV4Press.RecalibrationDecide,
                () => inner.RecalibrationDecideAsync(decision, seenFlowSerial, seenOutcomeId, cancellationToken));

        public Task<WpdV4Reply<WpdV4PressResult>> RecalibrationLeaveAsync(int seenFlowSerial,
            CancellationToken cancellationToken = default) =>
            SendAsync(WpdV4Press.RecalibrationLeave, () => inner.RecalibrationLeaveAsync(seenFlowSerial, cancellationToken));

        private async Task<WpdV4Reply<WpdV4PressResult>> SendAsync(WpdV4Press press, Func<Task<WpdV4Reply<WpdV4PressResult>>> send)
        {
            if (!run.TryMarkPressAttempted())
                throw new InvalidOperationException("The Agent is being ended; nothing is pressed on it.");
            var started = Stopwatch.GetTimestamp();
            var reply = await send().ConfigureAwait(false);
            times.Record(press.ToString(), (long)Stopwatch.GetElapsedTime(started).TotalMilliseconds);
            return reply;
        }
    }
}
