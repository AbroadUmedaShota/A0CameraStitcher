using System.Diagnostics;
using System.IO;
using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.Hardware;

/// <summary>One version-three Camera Agent, using the shared process, peer and press-attempt guards.</summary>
internal sealed class WpdCameraAgentLifecycleV3 : IAsyncDisposable
{
    private readonly WpdAgentProcessHost<IWpdCameraAgentClientV3> _host;
    private readonly WpdAgentAnswerTimes _answerTimes = new();

    internal WpdCameraAgentLifecycleV3(string baseDirectory, string agentExecutablePath)
        : this(baseDirectory, agentExecutablePath, new WpdAgentDiagnosticLog())
    {
    }

    private WpdCameraAgentLifecycleV3(string baseDirectory, string agentExecutablePath, WpdAgentDiagnosticLog diagnostics)
        : this(baseDirectory, agentExecutablePath, new SystemWpdAgentProcessLauncher(diagnostics),
            SystemWpdAgentProcessLauncher.CurrentProcessIdentity, WpdCameraAgentLaunch.NewPipeName,
            static (pipeName, processId) => new NamedPipeHardwareCameraAgentTransport(
                pipeName, processId, connectTimeout: WpdCameraAgentLaunch.PipeConnectTimeout),
            static transport => new WpdCameraAgentClientV3(transport), Task.Delay, new WpdAgentLifecycleOptions(), diagnostics)
    {
    }

    internal WpdCameraAgentLifecycleV3(string baseDirectory, string agentExecutablePath,
        IWpdAgentProcessLauncher launcher, Func<WpdParentIdentity> parentIdentity, Func<string> pipeNameFactory,
        Func<string, int, IHardwareCameraAgentTransport> transportFactory,
        Func<IHardwareCameraAgentTransport, IWpdCameraAgentClientV3> clientFactory,
        Func<TimeSpan, CancellationToken, Task> delay, WpdAgentLifecycleOptions options, WpdAgentDiagnosticLog? diagnostics = null)
    {
        StartsRealAgent = launcher is SystemWpdAgentProcessLauncher;
        _host = new WpdAgentProcessHost<IWpdCameraAgentClientV3>(
            baseDirectory, agentExecutablePath, launcher, parentIdentity, pipeNameFactory, transportFactory,
            new WpdAgentTalkV3(clientFactory, options, delay, _answerTimes), options, diagnostics);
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

    public Task<WpdAgentStartOutcome<IWpdCameraAgentClientV3>> EnsureStartedAsync(CancellationToken token = default) =>
        _host.EnsureStartedAsync(token);

    public Task<WpdAgentShutdownResult> ShutdownAsync(CancellationToken token = default) => _host.ShutdownAsync(token);

    public ValueTask DisposeAsync() => _host.DisposeAsync();
}

internal sealed class WpdAgentTalkV3(
    Func<IHardwareCameraAgentTransport, IWpdCameraAgentClientV3> createClient,
    WpdAgentLifecycleOptions options,
    Func<TimeSpan, CancellationToken, Task> delay,
    WpdAgentAnswerTimes answerTimes) : IWpdAgentTalk<IWpdCameraAgentClientV3>
{
    public IWpdCameraAgentClientV3 CreateClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IHardwareCameraAgentTransport transport)
    {
        var client = createClient(transport);
        // The optional parts of the client stay reachable through the wrapper that counts the presses, each only when the client has it.
        // Four optional parts make sixteen shapes. The first three make eight (below); the calibration is the fourth, and each of the eight has
        // a twin that also carries it. Reading the seam view or the calibration is not a press and is passed through as the settings read is;
        // the press of the calibration is counted like every other press.
        // The calibration part is held by a wrapper that remembers when the Agent answered the read as unsupported, so the shutdown does
        // not ask an Agent again about what it said it does not have (the client of the product always has the part; the Agent may not).
        var calibration = client as IWpdCalibrationClient;
        return calibration is null
            ? WithoutCalibration(run, client)
            : WithCalibration(run, client, new CalibrationAnswerMemory(calibration));
    }

    private PressTrackingClient WithoutCalibration(WpdAgentRun<IWpdCameraAgentClientV3> run, IWpdCameraAgentClientV3 client) =>
        (client as IWpdRecordingDestinationPreparationClient, client as IWpdCameraSettingsClient, client as IWpdSeamViewClient) switch
        {
            ({ } preparation, { } settings, { } seamView) =>
                new PreparationCameraSettingsAndSeamViewPressTrackingClient(run, client, preparation, settings, seamView, answerTimes),
            ({ } preparation, { } settings, null) =>
                new PreparationAndCameraSettingsPressTrackingClient(run, client, preparation, settings, answerTimes),
            ({ } preparation, null, { } seamView) =>
                new RecordingDestinationAndSeamViewPressTrackingClient(run, client, preparation, seamView, answerTimes),
            ({ } preparation, null, null) => new RecordingDestinationPressTrackingClient(run, client, preparation, answerTimes),
            (null, { } settings, { } seamView) =>
                new CameraSettingsAndSeamViewPressTrackingClient(run, client, settings, seamView, answerTimes),
            (null, { } settings, null) => new CameraSettingsPressTrackingClient(run, client, settings, answerTimes),
            (null, null, { } seamView) => new SeamViewPressTrackingClient(run, client, seamView, answerTimes),
            _ => new PressTrackingClient(run, client, answerTimes),
        };

    private PressTrackingClient WithCalibration(WpdAgentRun<IWpdCameraAgentClientV3> run, IWpdCameraAgentClientV3 client,
        IWpdCalibrationClient calibration) =>
        (client as IWpdRecordingDestinationPreparationClient, client as IWpdCameraSettingsClient, client as IWpdSeamViewClient) switch
        {
            ({ } preparation, { } settings, { } seamView) =>
                new PreparationCameraSettingsSeamViewAndCalibrationPressTrackingClient(
                    run, client, preparation, settings, seamView, calibration, answerTimes),
            ({ } preparation, { } settings, null) =>
                new PreparationCameraSettingsAndCalibrationPressTrackingClient(run, client, preparation, settings, calibration, answerTimes),
            ({ } preparation, null, { } seamView) =>
                new RecordingDestinationSeamViewAndCalibrationPressTrackingClient(run, client, preparation, seamView, calibration, answerTimes),
            ({ } preparation, null, null) =>
                new RecordingDestinationAndCalibrationPressTrackingClient(run, client, preparation, calibration, answerTimes),
            (null, { } settings, { } seamView) =>
                new CameraSettingsSeamViewAndCalibrationPressTrackingClient(run, client, settings, seamView, calibration, answerTimes),
            (null, { } settings, null) =>
                new CameraSettingsAndCalibrationPressTrackingClient(run, client, settings, calibration, answerTimes),
            (null, null, { } seamView) =>
                new SeamViewAndCalibrationPressTrackingClient(run, client, seamView, calibration, answerTimes),
            _ => new CalibrationPressTrackingClient(run, client, calibration, answerTimes),
        };

    public bool IsDistrusted(IWpdCameraAgentClientV3 client) => client.IsDistrusted;

    public async Task<WpdAgentStartFailure> HandshakeAsync(WpdAgentRun<IWpdCameraAgentClientV3> run, CancellationToken token)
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
                return run.Client.AcceptedHello?.Stage == WpdCameraAgentProtocolV3.Stage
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

    public async Task<bool> StopAndWaitAsync(WpdAgentRun<IWpdCameraAgentClientV3> run, CancellationToken token)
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
                // While preparation can still own a settings connection, the Agent disables StartLive.
                // The shutdown also ends when the calibration waits for a person at its result, where StartLive is not offered.
                if (state.Capture.Status is WpdV3CaptureStatus.None or WpdV3CaptureStatus.Ended &&
                    state.Cameras.All(camera => camera.State == WpdCameraState.Stopped) &&
                    (state.Presses.Any(press => press.Press == WpdV3Press.StartLive && press.Allowed) ||
                     await WaitsAtCalibrationResultAsync(client, token).ConfigureAwait(false)))
                    return true;
                // The live start may never be offered again (a hold the Agent keeps until the app is closed). The Agent then says whether it
                // will send nothing more to any camera; only that answer, with no capture open and every camera stopped or failed, lets the
                // shutdown end. The process is not ended by force.
                if (state.Capture.Status is WpdV3CaptureStatus.None or WpdV3CaptureStatus.Ended &&
                    state.Cameras.All(camera => camera.State is WpdCameraState.Stopped or WpdCameraState.Failed) &&
                    await AgentSaysSendsEndedAsync(client, token).ConfigureAwait(false))
                    return true;
                if (lastStopAccepted && stopsSent < maxStops &&
                    state.Presses.Any(press => press.Press == WpdV3Press.StopLive && press.Allowed))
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

    // A calibration that waits for a person at its result has written nothing and writes nothing before a decision, so the Agent can be
    // left (the shutdown of the version four Agent did the same). One that shoots, computes, writes or composes keeps the shutdown
    // waiting. Only an Agent that has the calibration is asked, and the read is not a press. An Agent that has answered the read as
    // unsupported, at any time since it was connected, is not asked in the shutdown at all: its wire stays as it was before the calibration.
    private static async Task<bool> WaitsAtCalibrationResultAsync(IWpdCameraAgentClientV3 client, CancellationToken token) =>
        client is IWpdCalibrationClient calibration &&
        client is not ICalibrationPart { Calibration: CalibrationAnswerMemory { SaidUnsupported: true } } &&
        await calibration.ReadCalibrationAsync(token).ConfigureAwait(false) is { Value.Phase: WpdV3CalibrationPhase.Result };

    // The Agent's own answer to whether it will send nothing more to any camera (#451). Only an Agent that has the part and is still trusted
    // is asked, the read is not a press, and an Agent that has said it does not have the part, at any time since it was connected, is not
    // asked in the shutdown at all: its wire stays as it was before the part. A read that fails is not an answer, and the shutdown goes on
    // as it did before.
    private static async Task<bool> AgentSaysSendsEndedAsync(IWpdCameraAgentClientV3 client, CancellationToken token)
    {
        if (client.IsDistrusted || client is not IWpdSendsEndedClient sendsEnded || client is PressTrackingClient { SendsEndedSaidUnsupported: true })
            return false;
        try
        {
            return await sendsEnded.ReadSendsEndedAsync(token).ConfigureAwait(false) is { Value.Ended: true };
        }
        catch (Exception exception) when (IsReadFailure(exception))
        {
            return false;
        }
    }

    // Passes the calibration part through and remembers one thing: that the Agent refused the read as unsupported. The press is passed
    // through untouched (the twin that holds this counts it).
    private sealed class CalibrationAnswerMemory(IWpdCalibrationClient inner) : IWpdCalibrationClient
    {
        private volatile bool _saidUnsupported;

        public bool SaidUnsupported => _saidUnsupported;

        public async Task<WpdV3Reply<WpdV3Calibration>> ReadCalibrationAsync(CancellationToken cancellationToken = default)
        {
            var reply = await inner.ReadCalibrationAsync(cancellationToken).ConfigureAwait(false);
            if (reply.Value is null && reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation)
                _saidUnsupported = true;
            return reply;
        }

        public Task<WpdV3Reply<WpdV3PressResult>> RecalibrationAsync(WpdV3RecalibrationPress press,
            CancellationToken cancellationToken = default) =>
            inner.RecalibrationAsync(press, cancellationToken);
    }

    private static async Task<bool> SendStopAsync(IWpdCameraAgentClientV3 client, CancellationToken token)
    {
        try
        {
            return (await client.PressAsync(WpdV3Press.StopLive, token).ConfigureAwait(false)).Succeeded;
        }
        catch (Exception exception) when (IsReadFailure(exception))
        {
            return false;
        }
    }

    private static bool IsReadFailure(Exception exception) =>
        exception is IOException or TimeoutException or HardwareProtocolViolationException or InvalidOperationException;

    // Every shape also carries the AF area move (#351, #426), the AF frame move of both cameras from the joined picture (#442), the capture
    // of one camera (#351), the hand adjustment of the result (#445), its preview (#446), its put-away (#449) and the read of whether the Agent
    // sends nothing more (#451) and the placement of the two cameras with its swap and turns (#463, #464), each as one part held here
    // and not as further parts that double the shapes: the read is passed through, and for a client that has no such part it answers
    // UnsupportedOperation without sending anything, which is what an Agent built without it answers. The press goes through the
    // tracking like every other press.
    private class PressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IWpdCameraAgentClientV3 inner, WpdAgentAnswerTimes times)
        : IWpdCameraAgentClientV3, IWpdAfAreaClient, IWpdAfAreaJoinedClient, IWpdAfAreaMarksClient, IWpdCompositeOverlapClient,
            IWpdOneCameraClient, IWpdResultAdjustClient, IWpdResultPreviewClient, IWpdResultDismissClient, IWpdSendsEndedClient,
            IWpdResultOriginalsClient, IWpdRigLayoutClient
    {
        private volatile bool _sendsEndedSaidUnsupported;

        /// <summary>True once the Agent answered the read of whether it sends nothing more as unsupported, or has no such part.</summary>
        public bool SendsEndedSaidUnsupported => _sendsEndedSaidUnsupported;

        public IReadOnlyList<string> RegisteredAliases => inner.RegisteredAliases;
        public WpdV3HelloResult? AcceptedHello => inner.AcceptedHello;
        public bool IsDistrusted => inner.IsDistrusted;
        public bool IsVersionMismatch => inner.IsVersionMismatch;

        public Task<WpdV3Reply<WpdV3HelloResult>> HelloAsync(CancellationToken cancellationToken = default) =>
            inner.HelloAsync(cancellationToken);

        public Task<WpdV3Reply<WpdV3StateResult>> GetStateAsync(CancellationToken cancellationToken = default) =>
            inner.GetStateAsync(cancellationToken);

        public Task<WpdV3Reply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default) =>
            inner.GetFrameAsync(cameraAlias, cancellationToken);

        public Task<WpdV3Reply<WpdV3CompositeFrameResult>> GetCompositeFrameAsync(CancellationToken cancellationToken = default) =>
            inner.GetCompositeFrameAsync(cancellationToken);

        public Task<WpdV3Reply<WpdV3PressResult>> PressAsync(WpdV3Press press, CancellationToken cancellationToken = default) =>
            SendAsync(press, () => inner.PressAsync(press, cancellationToken));

        public Task<WpdV3Reply<WpdV3PressResult>> StepPositionAsync(string cameraAlias, WpdV3StepDirection direction,
            WpdV3StepSize size, int seenSerial, CancellationToken cancellationToken = default) =>
            SendAsync(WpdV3Press.StepPosition, () => inner.StepPositionAsync(cameraAlias, direction, size, seenSerial, cancellationToken));

        public Task<WpdV3Reply<WpdV3PressResult>> CapturePairAsync(int seenSerial, CancellationToken cancellationToken = default) =>
            SendAsync(WpdV3Press.CapturePair, () => inner.CapturePairAsync(seenSerial, cancellationToken));

        public Task<WpdV3Reply<WpdV3PressResult>> FocusAsync(WpdV3Press action, string alias, CancellationToken cancellationToken = default) =>
            SendAsync(action, () => inner.FocusAsync(action, alias, cancellationToken));

        public Task<WpdV3Reply<WpdV3PressResult>> ReturnToAutomaticAsync(int seenSerial, CancellationToken cancellationToken = default) =>
            SendAsync(WpdV3Press.ReturnToAutomatic, () => inner.ReturnToAutomaticAsync(seenSerial, cancellationToken));

        public Task<WpdV3Reply<WpdV3PressResult>> AutoAdjustAsync(int seenSerial, CancellationToken cancellationToken = default) =>
            SendAsync(WpdV3Press.AutoAdjust, () => inner.AutoAdjustAsync(seenSerial, cancellationToken));

        public Task<WpdV3Reply<WpdV3PressResult>> ReleaseCameraHoldAsync(int seenHoldSerial, CancellationToken cancellationToken = default) =>
            SendAsync(WpdV3Press.ReleaseCameraHold, () => inner.ReleaseCameraHoldAsync(seenHoldSerial, cancellationToken));

        public Task<WpdV3Reply<WpdV3PressResult>> ApproveCaptureSettingsAsync(int seenSettingsSerial, CancellationToken cancellationToken = default) =>
            SendAsync(WpdV3Press.ApproveCaptureSettings, () => inner.ApproveCaptureSettingsAsync(seenSettingsSerial, cancellationToken));

        public Task<WpdV3Reply<WpdV3AfArea>> ReadAfAreaAsync(CancellationToken cancellationToken = default) =>
            inner is IWpdAfAreaClient afArea
                ? afArea.ReadAfAreaAsync(cancellationToken)
                : Task.FromResult(WpdV3Reply<WpdV3AfArea>.Refused(new WpdV3Refusal
                {
                    ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
                }));

        public Task<WpdV3Reply<WpdV3PressResult>> MoveAfAreaAsync(WpdV3AfAreaPress press, CancellationToken cancellationToken = default) =>
            inner is IWpdAfAreaClient afArea
                ? SendAsync(WpdV3Press.MoveAfArea, () => afArea.MoveAfAreaAsync(press, cancellationToken))
                : throw new InvalidOperationException("The Agent's client has no AF area move; nothing is pressed on it.");

        public Task<WpdV3Reply<WpdV3AfAreaJoined>> ReadAfAreaJoinedAsync(CancellationToken cancellationToken = default) =>
            inner is IWpdAfAreaJoinedClient joined
                ? joined.ReadAfAreaJoinedAsync(cancellationToken)
                : Task.FromResult(WpdV3Reply<WpdV3AfAreaJoined>.Refused(new WpdV3Refusal
                {
                    ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
                }));

        public Task<WpdV3Reply<WpdV3PressResult>> MoveJoinedAfAreaAsync(WpdV3AfAreaJoinedPress press, CancellationToken cancellationToken = default) =>
            inner is IWpdAfAreaJoinedClient joined
                ? SendAsync(WpdV3Press.MoveAfAreaJoined, () => joined.MoveJoinedAfAreaAsync(press, cancellationToken))
                : throw new InvalidOperationException("The Agent's client has no AF frame move from the joined picture; nothing is pressed on it.");

        public Task<WpdV3Reply<WpdV3AfAreaMarks>> ReadAfAreaMarksAsync(CancellationToken cancellationToken = default) =>
            inner is IWpdAfAreaMarksClient marks
                ? marks.ReadAfAreaMarksAsync(cancellationToken)
                : Task.FromResult(WpdV3Reply<WpdV3AfAreaMarks>.Refused(new WpdV3Refusal
                {
                    ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
                }));

        public Task<WpdV3Reply<WpdV3CompositeOverlap>> ReadCompositeOverlapAsync(CancellationToken cancellationToken = default) =>
            inner is IWpdCompositeOverlapClient overlap
                ? overlap.ReadCompositeOverlapAsync(cancellationToken)
                : Task.FromResult(WpdV3Reply<WpdV3CompositeOverlap>.Refused(new WpdV3Refusal
                {
                    ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
                }));

        public Task<WpdV3Reply<WpdV3OneCameraCapture>> ReadOneCameraCaptureAsync(CancellationToken cancellationToken = default) =>
            inner is IWpdOneCameraClient oneCamera
                ? oneCamera.ReadOneCameraCaptureAsync(cancellationToken)
                : Task.FromResult(WpdV3Reply<WpdV3OneCameraCapture>.Refused(new WpdV3Refusal
                {
                    ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
                }));

        public Task<WpdV3Reply<WpdV3PressResult>> CaptureOneAsync(string cameraAlias, int seenSerial, CancellationToken cancellationToken = default) =>
            inner is IWpdOneCameraClient oneCamera
                ? SendAsync(WpdV3Press.CaptureOne, () => oneCamera.CaptureOneAsync(cameraAlias, seenSerial, cancellationToken))
                : throw new InvalidOperationException("The Agent's client has no capture of one camera; nothing is pressed on it.");

        public Task<WpdV3Reply<WpdV3ResultAdjust>> ReadResultAdjustAsync(CancellationToken cancellationToken = default) =>
            inner is IWpdResultAdjustClient adjust
                ? adjust.ReadResultAdjustAsync(cancellationToken)
                : Task.FromResult(WpdV3Reply<WpdV3ResultAdjust>.Refused(new WpdV3Refusal
                {
                    ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
                }));

        // A read and not a press (#458): it is passed through without the tracking, like the read of the adjustment above, and an Agent's
        // client that has no such part is answered as an Agent that refuses the operation.
        public Task<WpdV3Reply<WpdV3ResultOriginals>> ReadResultOriginalsAsync(CancellationToken cancellationToken = default) =>
            inner is IWpdResultOriginalsClient originals
                ? originals.ReadResultOriginalsAsync(cancellationToken)
                : Task.FromResult(WpdV3Reply<WpdV3ResultOriginals>.Refused(new WpdV3Refusal
                {
                    ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
                }));

        // A read and not a press (#464): it is passed through without the tracking, and a client that has no such part is answered as an
        // Agent that refuses the operation. The swap and the two turns are presses and go through the tracking like every other press.
        public Task<WpdV3Reply<WpdV3RigLayout>> ReadRigLayoutAsync(CancellationToken cancellationToken = default) =>
            inner is IWpdRigLayoutClient rigLayout
                ? rigLayout.ReadRigLayoutAsync(cancellationToken)
                : Task.FromResult(WpdV3Reply<WpdV3RigLayout>.Refused(new WpdV3Refusal
                {
                    ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
                }));

        public Task<WpdV3Reply<WpdV3PressResult>> SwapSidesAsync(WpdV3SwapSidesPress press, CancellationToken cancellationToken = default) =>
            inner is IWpdRigLayoutClient rigLayout
                ? SendAsync(WpdV3Press.SwapSides, () => rigLayout.SwapSidesAsync(press, cancellationToken))
                : throw new InvalidOperationException("The Agent's client has no swap of the sides; nothing is pressed on it.");

        public Task<WpdV3Reply<WpdV3PressResult>> TurnCameraAsync(WpdV3TurnCameraPress press, CancellationToken cancellationToken = default) =>
            inner is IWpdRigLayoutClient rigLayout
                ? SendAsync(WpdV3Press.TurnCamera, () => rigLayout.TurnCameraAsync(press, cancellationToken))
                : throw new InvalidOperationException("The Agent's client has no turn of a camera; nothing is pressed on it.");

        public Task<WpdV3Reply<WpdV3PressResult>> TurnBothAsync(WpdV3TurnBothPress press, CancellationToken cancellationToken = default) =>
            inner is IWpdRigLayoutClient rigLayout
                ? SendAsync(WpdV3Press.TurnBoth, () => rigLayout.TurnBothAsync(press, cancellationToken))
                : throw new InvalidOperationException("The Agent's client has no turn of both cameras; nothing is pressed on it.");

        public Task<WpdV3Reply<WpdV3PressResult>> AdjustResultAsync(WpdV3AdjustResultPress press, CancellationToken cancellationToken = default) =>
            inner is IWpdResultAdjustClient adjust
                ? SendAsync(WpdV3Press.AdjustResult, () => adjust.AdjustResultAsync(press, cancellationToken))
                : throw new InvalidOperationException("The Agent's client has no hand adjustment of the result; nothing is pressed on it.");

        public Task<WpdV3Reply<WpdV3PressResult>> DismissResultAsync(WpdV3DismissResultPress press, CancellationToken cancellationToken = default) =>
            inner is IWpdResultDismissClient dismiss
                ? SendAsync(WpdV3Press.DismissResult, () => dismiss.DismissResultAsync(press, cancellationToken))
                : throw new InvalidOperationException("The Agent's client has no put-away of the result; nothing is pressed on it.");

        // A read and not a press (#446): it is passed through without the tracking, like the read of the adjustment above.
        public Task<WpdV3Reply<WpdV3ResultPreview>> ReadResultPreviewAsync(WpdV3SeamCropSlot? slot, int previewSerial,
            CancellationToken cancellationToken = default) =>
            inner is IWpdResultPreviewClient preview
                ? preview.ReadResultPreviewAsync(slot, previewSerial, cancellationToken)
                : Task.FromResult(WpdV3Reply<WpdV3ResultPreview>.Refused(new WpdV3Refusal
                {
                    ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
                }));

        // A read and not a press (#451): it is passed through without the tracking, and it is never counted as a press. An Agent that has
        // no such part, or that refuses the read as unsupported, is remembered so that the shutdown does not ask it again.
        public async Task<WpdV3Reply<WpdV3SendsEnded>> ReadSendsEndedAsync(CancellationToken cancellationToken = default)
        {
            if (inner is not IWpdSendsEndedClient sendsEnded)
            {
                _sendsEndedSaidUnsupported = true;
                return WpdV3Reply<WpdV3SendsEnded>.Refused(new WpdV3Refusal
                {
                    ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
                });
            }

            var reply = await sendsEnded.ReadSendsEndedAsync(cancellationToken).ConfigureAwait(false);
            if (reply.Value is null && reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation)
                _sendsEndedSaidUnsupported = true;
            return reply;
        }

        protected async Task<WpdV3Reply<WpdV3PressResult>> SendAsync(WpdV3Press press, Func<Task<WpdV3Reply<WpdV3PressResult>>> send)
        {
            if (!run.TryMarkPressAttempted())
                throw new InvalidOperationException("The Agent is being ended; nothing is pressed on it.");
            var started = Stopwatch.GetTimestamp();
            var reply = await send().ConfigureAwait(false);
            times.Record(press.ToString(), (long)Stopwatch.GetElapsedTime(started).TotalMilliseconds);
            return reply;
        }
    }

    private class RecordingDestinationPressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IWpdCameraAgentClientV3 inner, IWpdRecordingDestinationPreparationClient preparation, WpdAgentAnswerTimes times)
        : PressTrackingClient(run, inner, times), IWpdRecordingDestinationPreparationClient
    {
        public Task<WpdV3Reply<WpdV3RecordingDestinationPreparation>> ReadRecordingDestinationPreparationAsync(
            CancellationToken cancellationToken = default) =>
            preparation.ReadRecordingDestinationPreparationAsync(cancellationToken);

        public Task<WpdV3Reply<WpdV3PressResult>> PrepareRecordingDestinationAsync(CancellationToken cancellationToken = default) =>
            SendAsync(WpdV3Press.PrepareRecordingDestination, () => preparation.PrepareRecordingDestinationAsync(cancellationToken));
    }

    private class CameraSettingsPressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IWpdCameraAgentClientV3 inner, IWpdCameraSettingsClient settings, WpdAgentAnswerTimes times)
        : PressTrackingClient(run, inner, times), IWpdCameraSettingsClient
    {
        public Task<WpdV3Reply<WpdV3CameraSettings>> ReadCameraSettingsAsync(CancellationToken cancellationToken = default) =>
            settings.ReadCameraSettingsAsync(cancellationToken);

        public Task<WpdV3Reply<WpdV3PressResult>> CameraSettingsAsync(WpdV3CameraSettingsPress press, CancellationToken cancellationToken = default) =>
            SendAsync(WpdV3Press.CameraSettings, () => settings.CameraSettingsAsync(press, cancellationToken));
    }

    private class PreparationAndCameraSettingsPressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IWpdCameraAgentClientV3 inner, IWpdRecordingDestinationPreparationClient preparation, IWpdCameraSettingsClient settings,
        WpdAgentAnswerTimes times)
        : RecordingDestinationPressTrackingClient(run, inner, preparation, times), IWpdCameraSettingsClient
    {
        public Task<WpdV3Reply<WpdV3CameraSettings>> ReadCameraSettingsAsync(CancellationToken cancellationToken = default) =>
            settings.ReadCameraSettingsAsync(cancellationToken);

        public Task<WpdV3Reply<WpdV3PressResult>> CameraSettingsAsync(WpdV3CameraSettingsPress press, CancellationToken cancellationToken = default) =>
            SendAsync(WpdV3Press.CameraSettings, () => settings.CameraSettingsAsync(press, cancellationToken));
    }

    private class SeamViewPressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IWpdCameraAgentClientV3 inner, IWpdSeamViewClient seamView, WpdAgentAnswerTimes times)
        : PressTrackingClient(run, inner, times), IWpdSeamViewClient
    {
        public Task<WpdV3Reply<WpdV3SeamView>> ReadSeamViewAsync(CancellationToken cancellationToken = default) =>
            seamView.ReadSeamViewAsync(cancellationToken);
    }

    private class RecordingDestinationAndSeamViewPressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IWpdCameraAgentClientV3 inner, IWpdRecordingDestinationPreparationClient preparation, IWpdSeamViewClient seamView,
        WpdAgentAnswerTimes times)
        : RecordingDestinationPressTrackingClient(run, inner, preparation, times), IWpdSeamViewClient
    {
        public Task<WpdV3Reply<WpdV3SeamView>> ReadSeamViewAsync(CancellationToken cancellationToken = default) =>
            seamView.ReadSeamViewAsync(cancellationToken);
    }

    private class CameraSettingsAndSeamViewPressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IWpdCameraAgentClientV3 inner, IWpdCameraSettingsClient settings, IWpdSeamViewClient seamView, WpdAgentAnswerTimes times)
        : CameraSettingsPressTrackingClient(run, inner, settings, times), IWpdSeamViewClient
    {
        public Task<WpdV3Reply<WpdV3SeamView>> ReadSeamViewAsync(CancellationToken cancellationToken = default) =>
            seamView.ReadSeamViewAsync(cancellationToken);
    }

    private class PreparationCameraSettingsAndSeamViewPressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IWpdCameraAgentClientV3 inner, IWpdRecordingDestinationPreparationClient preparation, IWpdCameraSettingsClient settings,
        IWpdSeamViewClient seamView, WpdAgentAnswerTimes times)
        : PreparationAndCameraSettingsPressTrackingClient(run, inner, preparation, settings, times), IWpdSeamViewClient
    {
        public Task<WpdV3Reply<WpdV3SeamView>> ReadSeamViewAsync(CancellationToken cancellationToken = default) =>
            seamView.ReadSeamViewAsync(cancellationToken);
    }

    // ---- the twins that also carry the calibration ----

    // The calibration part as one default interface implementation, so that each twin below only says which client it forwards to and how
    // its press is counted. The read is passed through; the press goes through the tracking of the shape it extends.
    private interface ICalibrationPart : IWpdCalibrationClient
    {
        IWpdCalibrationClient Calibration { get; }

        Task<WpdV3Reply<WpdV3PressResult>> TrackRecalibrationAsync(WpdV3RecalibrationPress press, CancellationToken cancellationToken);

        Task<WpdV3Reply<WpdV3Calibration>> IWpdCalibrationClient.ReadCalibrationAsync(CancellationToken cancellationToken) =>
            Calibration.ReadCalibrationAsync(cancellationToken);

        Task<WpdV3Reply<WpdV3PressResult>> IWpdCalibrationClient.RecalibrationAsync(
            WpdV3RecalibrationPress press, CancellationToken cancellationToken) =>
            TrackRecalibrationAsync(press, cancellationToken);
    }

    private sealed class CalibrationPressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IWpdCameraAgentClientV3 inner, IWpdCalibrationClient calibration, WpdAgentAnswerTimes times)
        : PressTrackingClient(run, inner, times), ICalibrationPart
    {
        IWpdCalibrationClient ICalibrationPart.Calibration => calibration;

        Task<WpdV3Reply<WpdV3PressResult>> ICalibrationPart.TrackRecalibrationAsync(
            WpdV3RecalibrationPress press, CancellationToken cancellationToken) =>
            SendAsync(WpdV3Press.Recalibration, () => calibration.RecalibrationAsync(press, cancellationToken));
    }

    private sealed class RecordingDestinationAndCalibrationPressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IWpdCameraAgentClientV3 inner, IWpdRecordingDestinationPreparationClient preparation, IWpdCalibrationClient calibration,
        WpdAgentAnswerTimes times)
        : RecordingDestinationPressTrackingClient(run, inner, preparation, times), ICalibrationPart
    {
        IWpdCalibrationClient ICalibrationPart.Calibration => calibration;

        Task<WpdV3Reply<WpdV3PressResult>> ICalibrationPart.TrackRecalibrationAsync(
            WpdV3RecalibrationPress press, CancellationToken cancellationToken) =>
            SendAsync(WpdV3Press.Recalibration, () => calibration.RecalibrationAsync(press, cancellationToken));
    }

    private sealed class CameraSettingsAndCalibrationPressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IWpdCameraAgentClientV3 inner, IWpdCameraSettingsClient settings, IWpdCalibrationClient calibration, WpdAgentAnswerTimes times)
        : CameraSettingsPressTrackingClient(run, inner, settings, times), ICalibrationPart
    {
        IWpdCalibrationClient ICalibrationPart.Calibration => calibration;

        Task<WpdV3Reply<WpdV3PressResult>> ICalibrationPart.TrackRecalibrationAsync(
            WpdV3RecalibrationPress press, CancellationToken cancellationToken) =>
            SendAsync(WpdV3Press.Recalibration, () => calibration.RecalibrationAsync(press, cancellationToken));
    }

    private sealed class PreparationCameraSettingsAndCalibrationPressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IWpdCameraAgentClientV3 inner, IWpdRecordingDestinationPreparationClient preparation, IWpdCameraSettingsClient settings,
        IWpdCalibrationClient calibration, WpdAgentAnswerTimes times)
        : PreparationAndCameraSettingsPressTrackingClient(run, inner, preparation, settings, times), ICalibrationPart
    {
        IWpdCalibrationClient ICalibrationPart.Calibration => calibration;

        Task<WpdV3Reply<WpdV3PressResult>> ICalibrationPart.TrackRecalibrationAsync(
            WpdV3RecalibrationPress press, CancellationToken cancellationToken) =>
            SendAsync(WpdV3Press.Recalibration, () => calibration.RecalibrationAsync(press, cancellationToken));
    }

    private sealed class SeamViewAndCalibrationPressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IWpdCameraAgentClientV3 inner, IWpdSeamViewClient seamView, IWpdCalibrationClient calibration, WpdAgentAnswerTimes times)
        : SeamViewPressTrackingClient(run, inner, seamView, times), ICalibrationPart
    {
        IWpdCalibrationClient ICalibrationPart.Calibration => calibration;

        Task<WpdV3Reply<WpdV3PressResult>> ICalibrationPart.TrackRecalibrationAsync(
            WpdV3RecalibrationPress press, CancellationToken cancellationToken) =>
            SendAsync(WpdV3Press.Recalibration, () => calibration.RecalibrationAsync(press, cancellationToken));
    }

    private sealed class RecordingDestinationSeamViewAndCalibrationPressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IWpdCameraAgentClientV3 inner, IWpdRecordingDestinationPreparationClient preparation, IWpdSeamViewClient seamView,
        IWpdCalibrationClient calibration, WpdAgentAnswerTimes times)
        : RecordingDestinationAndSeamViewPressTrackingClient(run, inner, preparation, seamView, times), ICalibrationPart
    {
        IWpdCalibrationClient ICalibrationPart.Calibration => calibration;

        Task<WpdV3Reply<WpdV3PressResult>> ICalibrationPart.TrackRecalibrationAsync(
            WpdV3RecalibrationPress press, CancellationToken cancellationToken) =>
            SendAsync(WpdV3Press.Recalibration, () => calibration.RecalibrationAsync(press, cancellationToken));
    }

    private sealed class CameraSettingsSeamViewAndCalibrationPressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IWpdCameraAgentClientV3 inner, IWpdCameraSettingsClient settings, IWpdSeamViewClient seamView,
        IWpdCalibrationClient calibration, WpdAgentAnswerTimes times)
        : CameraSettingsAndSeamViewPressTrackingClient(run, inner, settings, seamView, times), ICalibrationPart
    {
        IWpdCalibrationClient ICalibrationPart.Calibration => calibration;

        Task<WpdV3Reply<WpdV3PressResult>> ICalibrationPart.TrackRecalibrationAsync(
            WpdV3RecalibrationPress press, CancellationToken cancellationToken) =>
            SendAsync(WpdV3Press.Recalibration, () => calibration.RecalibrationAsync(press, cancellationToken));
    }

    private sealed class PreparationCameraSettingsSeamViewAndCalibrationPressTrackingClient(WpdAgentRun<IWpdCameraAgentClientV3> run,
        IWpdCameraAgentClientV3 inner, IWpdRecordingDestinationPreparationClient preparation, IWpdCameraSettingsClient settings,
        IWpdSeamViewClient seamView, IWpdCalibrationClient calibration, WpdAgentAnswerTimes times)
        : PreparationCameraSettingsAndSeamViewPressTrackingClient(run, inner, preparation, settings, seamView, times), ICalibrationPart
    {
        IWpdCalibrationClient ICalibrationPart.Calibration => calibration;

        Task<WpdV3Reply<WpdV3PressResult>> ICalibrationPart.TrackRecalibrationAsync(
            WpdV3RecalibrationPress press, CancellationToken cancellationToken) =>
            SendAsync(WpdV3Press.Recalibration, () => calibration.RecalibrationAsync(press, cancellationToken));
    }
}
