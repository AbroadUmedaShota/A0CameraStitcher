using System.Diagnostics;
using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.Hardware;

/// <summary>
/// Starts, watches and ends the WPD dual Camera Agent for the stage 2 agreement (Issue #351). The process is kept
/// by <see cref="WpdAgentProcessHost{TClient}"/>, the same host the stage 1 lifecycle uses, so the rule that an
/// Agent a press may have reached is never killed is written once. This class gives the host the stage 2 agreement
/// to speak (<see cref="WpdAgentTalkV2"/>). The counts and the delays are the host's
/// <see cref="WpdAgentLifecycleOptions"/>: this version has no values of its own.
/// </summary>
/// <remarks>
/// <para>
/// The rules that matter most (an Agent that a press may have reached is never killed, a press is counted before it
/// is sent, a shutdown neither kills nor throws) are kept by <see cref="WpdAgentProcessHost{TClient}"/>, not here.
/// </para>
/// <para>
/// The window of the product makes this class (one place, in the public constructor of the window), and the window of a test
/// root makes it on a launcher a test supplies. It starts nothing by itself, presses nothing for the person and sends only
/// what <see cref="WpdCameraAgentLifetimeV2"/> sends: the first <c>hello</c> and the stops of the closing.
/// </para>
/// <para>
/// A client is made for one Agent process and used for that process only. A new Agent gets a new client, a new
/// press history and a new generation. When the first <c>hello</c> shows another version of the agreement, nothing
/// was pressed, so the host ends that child like any child nothing was pressed on, and the start fails as a
/// mismatch of versions. The stage 1 agreement is not used as a way out.
/// </para>
/// </remarks>
internal sealed class WpdCameraAgentLifecycleV2 : IAsyncDisposable
{
    private readonly WpdAgentProcessHost<IWpdCameraAgentClientV2> _host;
    private readonly WpdAgentAnswerTimes _answerTimes = new();

    /// <param name="baseDirectory">The folder the app runs from. The Agent must sit directly in it.</param>
    /// <param name="agentExecutablePath">The Agent's path; checked by <see cref="CameraAgentExecutablePolicy.Resolve"/>.</param>
    public WpdCameraAgentLifecycleV2(string baseDirectory, string agentExecutablePath)
        : this(baseDirectory, agentExecutablePath, new WpdAgentDiagnosticLog())
    {
    }

    private WpdCameraAgentLifecycleV2(string baseDirectory, string agentExecutablePath, WpdAgentDiagnosticLog diagnostics)
        : this(
            baseDirectory,
            agentExecutablePath,
            new SystemWpdAgentProcessLauncher(diagnostics),
            SystemWpdAgentProcessLauncher.CurrentProcessIdentity,
            WpdCameraAgentLaunch.NewPipeName,
            static (pipeName, agentProcessId) => new NamedPipeHardwareCameraAgentTransport(
                pipeName, agentProcessId, connectTimeout: WpdCameraAgentLaunch.PipeConnectTimeout),
            static transport => new WpdCameraAgentClientV2(transport),
            static (delay, cancellationToken) => Task.Delay(delay, cancellationToken),
            new WpdAgentLifecycleOptions(),
            diagnostics)
    {
    }

    internal WpdCameraAgentLifecycleV2(
        string baseDirectory,
        string agentExecutablePath,
        IWpdAgentProcessLauncher launcher,
        Func<WpdParentIdentity> parentIdentity,
        Func<string> pipeNameFactory,
        Func<string, int, IHardwareCameraAgentTransport> transportFactory,
        Func<IHardwareCameraAgentTransport, IWpdCameraAgentClientV2> clientFactory,
        Func<TimeSpan, CancellationToken, Task> delay,
        WpdAgentLifecycleOptions options,
        WpdAgentDiagnosticLog? diagnostics = null)
    {
        StartsRealAgent = launcher is SystemWpdAgentProcessLauncher;
        _host = new WpdAgentProcessHost<IWpdCameraAgentClientV2>(
            baseDirectory,
            agentExecutablePath,
            launcher,
            parentIdentity,
            pipeNameFactory,
            transportFactory,
            new WpdAgentTalkV2(clientFactory, delay, options, _answerTimes),
            options,
            diagnostics);
    }

    /// <summary>
    /// True when this life starts a real Agent process (it launches through the system launcher); false for a life whose launcher
    /// a test supplies. The window of the product takes only the first, and a window on a test root takes only the second.
    /// </summary>
    public bool StartsRealAgent { get; }

    /// <summary>
    /// The Agent's standard error lines, sanitized and bounded, for the technical information dialog; after them,
    /// the app's own lines (each starts with <see cref="WpdAgentAnswerTimes.LinePrefix"/>): how long the latest few
    /// start and stop answers took, in milliseconds. Memory only.
    /// </summary>
    public string DiagnosticText
    {
        get
        {
            var agent = _host.DiagnosticText;
            var own = _answerTimes.Format();
            return agent.Length == 0 ? own : own.Length == 0 ? agent : agent + "\n" + own;
        }
    }

    /// <summary>The current state. Reads the child's process state each time, so an exit shows without any event.</summary>
    public WpdAgentLifecycleSnapshot Snapshot => _host.Snapshot;

    /// <summary>
    /// Starts an Agent if none is running and returns its client. A running Agent is reused. An Agent that ended
    /// is replaced by a new one (new pipe name, new client) only when this is called again. Nothing here retries a
    /// failed start by itself.
    /// </summary>
    public Task<WpdAgentStartOutcome<IWpdCameraAgentClientV2>> EnsureStartedAsync(CancellationToken cancellationToken = default) =>
        _host.EnsureStartedAsync(cancellationToken);

    /// <summary>
    /// Ends the live view and the Agent for good (the app is closing). It never kills an Agent that a press may
    /// have reached; when the stop is not confirmed the phase is <see cref="WpdAgentLifecyclePhase.Blocked"/>.
    /// </summary>
    public Task<WpdAgentShutdownResult> ShutdownAsync(CancellationToken cancellationToken = default) =>
        _host.ShutdownAsync(cancellationToken);

    public ValueTask DisposeAsync() => _host.DisposeAsync();
}

/// <summary>
/// The stage 2 agreement as the Agent's life speaks it. The first <c>hello</c> and the stop that is waited on are
/// <see cref="WpdCameraAgentLifetimeV2"/>; this class gives them the process's state, the host's counts and delays,
/// and a client that counts every press and every hand step before it is sent.
/// </summary>
internal sealed class WpdAgentTalkV2 : IWpdAgentTalk<IWpdCameraAgentClientV2>
{
    private readonly Func<IHardwareCameraAgentTransport, IWpdCameraAgentClientV2> _clientFactory;
    private readonly Func<TimeSpan, CancellationToken, Task> _delay;
    private readonly WpdAgentLifecycleOptions _options;
    private readonly WpdAgentAnswerTimes? _answerTimes;

    public WpdAgentTalkV2(
        Func<IHardwareCameraAgentTransport, IWpdCameraAgentClientV2> clientFactory,
        Func<TimeSpan, CancellationToken, Task> delay,
        WpdAgentLifecycleOptions options,
        WpdAgentAnswerTimes? answerTimes)
    {
        _clientFactory = clientFactory ?? throw new ArgumentNullException(nameof(clientFactory));
        _delay = delay ?? throw new ArgumentNullException(nameof(delay));
        _options = options ?? throw new ArgumentNullException(nameof(options));
        if (options.MaxStopPresses > WpdCameraAgentLifetimeV2.MaximumStopPressesPerShutdown)
        {
            throw new ArgumentOutOfRangeException(
                nameof(options),
                $"A shutdown sends at most {WpdCameraAgentLifetimeV2.MaximumStopPressesPerShutdown} stops.");
        }

        _answerTimes = answerTimes;
    }

    public IWpdCameraAgentClientV2 CreateClient(WpdAgentRun<IWpdCameraAgentClientV2> run, IHardwareCameraAgentTransport transport) =>
        new PressTrackingClientV2(run, _clientFactory(transport), _answerTimes);

    public bool IsDistrusted(IWpdCameraAgentClientV2 client) => client.IsDistrusted;

    public async Task<WpdAgentStartFailure> HandshakeAsync(
        WpdAgentRun<IWpdCameraAgentClientV2> run,
        CancellationToken cancellationToken)
    {
        var result = await WpdCameraAgentLifetimeV2.HandshakeAsync(
            run.Client,
            () => run.Process.HasExited,
            _options.StartupAttempts,
            _options.StartupRetryDelay,
            _delay,
            cancellationToken).ConfigureAwait(false);
        return ToStartFailure(result);
    }

    public Task<bool> StopAndWaitAsync(WpdAgentRun<IWpdCameraAgentClientV2> run, CancellationToken cancellationToken) =>
        WpdCameraAgentLifetimeV2.StopAndWaitAsync(
            run.Client,
            () => run.Process.HasExited,
            _options.StopPollAttempts,
            _options.StopPollDelay,
            _options.MaxStopPresses,
            _delay,
            cancellationToken);

    /// <summary>
    /// The one place a stage 2 hello result becomes a failure of the start. An Agent of another version
    /// (<see cref="WpdAgentHandshakeResultV2.VersionMismatch"/>) is told apart from every other broken agreement.
    /// </summary>
    internal static WpdAgentStartFailure ToStartFailure(WpdAgentHandshakeResultV2 result) => result switch
    {
        WpdAgentHandshakeResultV2.Ready => WpdAgentStartFailure.None,
        WpdAgentHandshakeResultV2.ExitedDuringStart => WpdAgentStartFailure.ExitedDuringStart,
        WpdAgentHandshakeResultV2.NoAnswer => WpdAgentStartFailure.NoAnswer,
        WpdAgentHandshakeResultV2.PeerNotVerified => WpdAgentStartFailure.PeerNotVerified,
        WpdAgentHandshakeResultV2.HelloRefused => WpdAgentStartFailure.HelloRefused,
        WpdAgentHandshakeResultV2.VersionMismatch => WpdAgentStartFailure.VersionMismatch,
        WpdAgentHandshakeResultV2.AgreementBroken => WpdAgentStartFailure.AgreementBroken,
        _ => throw new ArgumentOutOfRangeException(nameof(result), result, "The hello result is not known."),
    };

    /// <summary>
    /// Counts a press and a hand step before it is sent, so one whose answer never came still counts. The count is
    /// what decides that the Agent is not killed. A hand step that its own checks refuse (the camera, the direction, the
    /// size, the serial) is not sent, so it is not counted. A press that reaches a client that is distrusted is counted
    /// even when it is not sent: the Agent is then not killed. The answer to a press is timed (a number of milliseconds,
    /// kept in memory for the technical information dialog).
    /// The check of a hand step throws where the call is made, and the press is counted in the same place: a caller awaits
    /// every call to this client inside a try.
    /// </summary>
    private sealed class PressTrackingClientV2(
        WpdAgentRun<IWpdCameraAgentClientV2> run,
        IWpdCameraAgentClientV2 inner,
        WpdAgentAnswerTimes? answerTimes) : IWpdCameraAgentClientV2
    {
        public IReadOnlyList<string> RegisteredAliases => inner.RegisteredAliases;

        public WpdV2HelloResult? AcceptedHello => inner.AcceptedHello;

        public bool IsDistrusted => inner.IsDistrusted;

        public bool IsVersionMismatch => inner.IsVersionMismatch;

        public Task<WpdCameraAgentReply<WpdV2HelloResult>> HelloAsync(CancellationToken cancellationToken = default) =>
            inner.HelloAsync(cancellationToken);

        public Task<WpdCameraAgentReply<WpdV2StateResult>> GetStateAsync(CancellationToken cancellationToken = default) =>
            inner.GetStateAsync(cancellationToken);

        public Task<WpdCameraAgentReply<WpdV2PressResult>> PressAsync(
            WpdV2Press press,
            CancellationToken cancellationToken = default)
        {
            CountBeforeSending();
            var started = Stopwatch.GetTimestamp();
            return AnswerWithTimeAsync(press, started, inner.PressAsync(press, cancellationToken));
        }

        public Task<WpdCameraAgentReply<WpdV2PressResult>> StepPositionAsync(
            string cameraAlias,
            WpdV2StepDirection direction,
            WpdV2StepSize size,
            int seenSerial,
            CancellationToken cancellationToken = default)
        {
            // The checks the client makes before it sends are made here first, so that a step they refuse is not
            // counted as a press: nothing reaches the Agent for it.
            if (inner.AcceptedHello is { } hello && !inner.IsDistrusted && !inner.IsVersionMismatch)
            {
                WpdCameraAgentProtocolV2Codec.ValidateStepPosition(cameraAlias, direction, size, seenSerial, hello);
            }

            CountBeforeSending();
            return inner.StepPositionAsync(cameraAlias, direction, size, seenSerial, cancellationToken);
        }

        public Task<WpdCameraAgentReply<WpdFrameResult>> GetFrameAsync(
            string cameraAlias,
            CancellationToken cancellationToken = default) =>
            inner.GetFrameAsync(cameraAlias, cancellationToken);

        public Task<WpdCameraAgentReply<WpdV2CompositeFrameResult>> GetCompositeFrameAsync(
            CancellationToken cancellationToken = default) =>
            inner.GetCompositeFrameAsync(cancellationToken);

        private void CountBeforeSending()
        {
            if (!run.TryMarkPressAttempted())
            {
                throw new InvalidOperationException("The Agent is being ended; nothing is pressed on it.");
            }
        }

        private async Task<WpdCameraAgentReply<WpdV2PressResult>> AnswerWithTimeAsync(
            WpdV2Press press,
            long started,
            Task<WpdCameraAgentReply<WpdV2PressResult>> answer)
        {
            var reply = await answer.ConfigureAwait(false);
            RecordAnswerTime(press, started);
            return reply;
        }

        private void RecordAnswerTime(WpdV2Press press, long started)
        {
            answerTimes?.Record(press.ToString(), (long)Stopwatch.GetElapsedTime(started).TotalMilliseconds);
        }
    }
}
