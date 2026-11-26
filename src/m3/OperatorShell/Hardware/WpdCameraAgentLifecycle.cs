using System.Globalization;
using System.IO;
using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.Hardware;

/// <summary>Where the WPD dual Camera Agent's life is, as the operator app sees it.</summary>
public enum WpdAgentLifecyclePhase
{
    /// <summary>No Agent has been started.</summary>
    NotStarted,

    /// <summary>An Agent was launched and has not answered its first <c>hello</c> yet.</summary>
    Starting,

    /// <summary>The Agent answered <c>hello</c> and its process is alive. Nothing is live until a person presses.</summary>
    Running,

    /// <summary>The Agent process ended. It is not restarted by itself and nothing is started on a new one.</summary>
    Exited,

    /// <summary>The last start did not complete and the child is confirmed gone. A new start needs a new call.</summary>
    StartFailed,

    /// <summary>A shutdown is in progress.</summary>
    Closing,

    /// <summary>The shutdown finished. This object starts nothing more.</summary>
    Closed,

    /// <summary>
    /// A child of this app may still be alive and was not confirmed stopped. Nothing replaces it and nothing
    /// kills it; a later shutdown call is the only way forward.
    /// </summary>
    Blocked,
}

public enum WpdAgentStartFailure
{
    None,
    ExecutableRejected,
    LaunchFailed,
    ExitedDuringStart,
    NoAnswer,
    PeerNotVerified,
    HelloRefused,
    AgreementBroken,
    PreviousChildNotConfirmedStopped,
    Closed,
}

public sealed record WpdAgentStartResult
{
    private WpdAgentStartResult(IWpdCameraAgentClient? client, WpdAgentStartFailure failure, string message)
    {
        Client = client;
        Failure = failure;
        Message = message;
    }

    /// <summary>The client of the Agent that is running. Null when the start failed.</summary>
    public IWpdCameraAgentClient? Client { get; }

    public WpdAgentStartFailure Failure { get; }

    /// <summary>A fixed sentence for the person. It never carries a path or an identifier.</summary>
    public string Message { get; }

    public bool Succeeded => Client is not null;

    internal static WpdAgentStartResult Started(IWpdCameraAgentClient client) =>
        new(client, WpdAgentStartFailure.None, string.Empty);

    internal static WpdAgentStartResult Failed(WpdAgentStartFailure failure, string message) =>
        new(null, failure, message);
}

public sealed record WpdAgentShutdownResult(bool Completed, string Message);

public sealed record WpdAgentLifecycleSnapshot(
    WpdAgentLifecyclePhase Phase,
    long Generation,
    bool PressAttempted,
    bool IsDistrusted,
    int? ExitCode,
    string Message);

public sealed record WpdAgentLifecycleOptions
{
    /// <summary>How many times the first <c>hello</c> is tried while the Agent builds its pipe. A provisional value, to be measured on real hardware.</summary>
    public int StartupAttempts { get; init; } = 12;

    public TimeSpan StartupRetryDelay { get; init; } = TimeSpan.FromMilliseconds(250);

    /// <summary>How many times <c>state</c> is read while waiting for the live view to stop. A provisional value, to be measured on real hardware.</summary>
    public int StopPollAttempts { get; init; } = 60;

    public TimeSpan StopPollDelay { get; init; } = TimeSpan.FromMilliseconds(500);

    /// <summary>The most stop presses one shutdown sends. An unanswered stop is never sent again.</summary>
    public int MaxStopPresses { get; init; } = 3;

    /// <summary>How long to wait for a child that nothing was ever pressed on to end after it was killed.</summary>
    public TimeSpan TerminateWait { get; init; } = TimeSpan.FromSeconds(5);
}

/// <summary>The process that starts the Agent: its ID and its creation time as a Windows FILETIME.</summary>
public readonly record struct WpdParentIdentity(int ProcessId, long CreationFileTime);

/// <summary>What the lifecycle needs from a child process. A fake of this is what the tests use.</summary>
internal interface IWpdAgentProcess : IDisposable
{
    int Id { get; }

    bool HasExited { get; }

    int? ExitCode { get; }

    /// <summary>
    /// Ends the child and waits for it. Only <see cref="WpdCameraAgentLifecycle"/> calls this, and only for a
    /// child that nothing was ever pressed on.
    /// </summary>
    bool TryTerminate(TimeSpan wait);
}

/// <summary>Starts the Agent with exactly the arguments given. The only place a real process is created.</summary>
internal interface IWpdAgentProcessLauncher
{
    IWpdAgentProcess Start(string executablePath, IReadOnlyList<string> arguments);
}

/// <summary>The three arguments the Agent accepts, and the pipe name they carry.</summary>
public static class WpdCameraAgentLaunch
{
    public const string PipeNamePrefix = "A0CameraStitcher.CameraAgent.WpdDual.v1";

    public const string PipeNameOption = "--pipe-name";

    public const string ParentProcessIdOption = "--parent-process-id";

    public const string ParentCreationTimeOption = "--parent-creation-time";

    /// <summary>A pipe name that is new for each process. It is never fixed and never read from outside.</summary>
    public static string NewPipeName() => $"{PipeNamePrefix}.{Guid.NewGuid():N}";

    /// <summary>
    /// The arguments in the order the Agent requires. Nothing else is passed: no path, no option, no
    /// environment value. The creation time is the decimal FILETIME that <c>GetProcessTimes</c> reports.
    /// </summary>
    public static IReadOnlyList<string> BuildArguments(string pipeName, WpdParentIdentity parent)
    {
        if (!IsSafePipeName(pipeName))
        {
            throw new ArgumentException("The pipe name is not allowed.", nameof(pipeName));
        }

        if (parent.ProcessId <= 0 || parent.CreationFileTime <= 0)
        {
            throw new ArgumentException("The parent identity is not valid.", nameof(parent));
        }

        return Array.AsReadOnly(new[]
        {
            PipeNameOption, pipeName,
            ParentProcessIdOption, parent.ProcessId.ToString(CultureInfo.InvariantCulture),
            ParentCreationTimeOption, parent.CreationFileTime.ToString(CultureInfo.InvariantCulture),
        });
    }

    private static bool IsSafePipeName(string? value) =>
        value is { Length: > 0 and <= 120 } &&
        value.All(character => character is >= 'a' and <= 'z' or >= 'A' and <= 'Z' or >= '0' and <= '9' or '.' or '-' or '_');
}

/// <summary>
/// Starts, watches and ends the WPD dual Camera Agent (Issue #351, stage 1). It has the same shape as
/// <see cref="DualCameraAgentLifecycle"/>: a fresh pipe name for every process, the server's process ID
/// checked on every connection, and no kill once a press may have reached the Agent.
/// </summary>
/// <remarks>
/// <para>
/// What this class never does: start the live view, press anything for the person, or start one again after the
/// Agent was replaced. The Agent starts with its session closed and the app does not send a press unless the
/// person asks. A new Agent has a new client, a new press history and a new <see cref="WpdAgentLifecycleSnapshot.Generation"/>.
/// </para>
/// <para>
/// The Agent is started only from a path that <see cref="CameraAgentExecutablePolicy.Resolve"/> accepts, and it
/// is given three arguments (pipe name, this process's ID, this process's creation time) and nothing else. The
/// Agent checks the parent by ID and creation time and ends when the parent ends.
/// </para>
/// <para>
/// The one place a child is killed is <see cref="TerminateIfNothingWasPressed"/>, which refuses once any press was
/// attempted on that child. A press is counted before it is sent, so an unanswered press counts.
/// </para>
/// </remarks>
public sealed class WpdCameraAgentLifecycle : IWpdAgentHost, IAsyncDisposable
{
    private readonly string _baseDirectory;
    private readonly string _candidateExecutable;
    private readonly IWpdAgentProcessLauncher _launcher;
    private readonly Func<WpdParentIdentity> _parentIdentity;
    private readonly Func<string> _pipeNameFactory;
    private readonly Func<string, int, IHardwareCameraAgentTransport> _transportFactory;
    private readonly Func<IHardwareCameraAgentTransport, IWpdCameraAgentClient> _clientFactory;
    private readonly Func<TimeSpan, CancellationToken, Task> _delay;
    private readonly WpdAgentLifecycleOptions _options;
    private readonly SemaphoreSlim _gate = new(1, 1);
    private readonly object _sync = new();

    private readonly WpdAgentDiagnosticLog? _diagnostics;

    private AgentRun? _run;
    private WpdAgentLifecyclePhase _phase = WpdAgentLifecyclePhase.NotStarted;
    private string _message = string.Empty;
    private long _generation;

    /// <param name="baseDirectory">The folder the app runs from. The Agent must sit directly in it.</param>
    /// <param name="agentExecutablePath">The Agent's path; checked by <see cref="CameraAgentExecutablePolicy.Resolve"/>.</param>
    public WpdCameraAgentLifecycle(string baseDirectory, string agentExecutablePath)
        : this(baseDirectory, agentExecutablePath, new WpdAgentDiagnosticLog())
    {
    }

    private WpdCameraAgentLifecycle(string baseDirectory, string agentExecutablePath, WpdAgentDiagnosticLog diagnostics)
        : this(
            baseDirectory,
            agentExecutablePath,
            new SystemWpdAgentProcessLauncher(diagnostics),
            SystemWpdAgentProcessLauncher.CurrentProcessIdentity,
            WpdCameraAgentLaunch.NewPipeName,
            static (pipeName, agentProcessId) => new NamedPipeHardwareCameraAgentTransport(
                pipeName, agentProcessId, connectTimeout: TimeSpan.FromSeconds(2)),
            static transport => new WpdCameraAgentClient(transport),
            static (delay, cancellationToken) => Task.Delay(delay, cancellationToken),
            new WpdAgentLifecycleOptions())
    {
        _diagnostics = diagnostics;
    }

    internal WpdCameraAgentLifecycle(
        string baseDirectory,
        string agentExecutablePath,
        IWpdAgentProcessLauncher launcher,
        Func<WpdParentIdentity> parentIdentity,
        Func<string> pipeNameFactory,
        Func<string, int, IHardwareCameraAgentTransport> transportFactory,
        Func<IHardwareCameraAgentTransport, IWpdCameraAgentClient> clientFactory,
        Func<TimeSpan, CancellationToken, Task> delay,
        WpdAgentLifecycleOptions options)
    {
        _baseDirectory = baseDirectory ?? throw new ArgumentNullException(nameof(baseDirectory));
        _candidateExecutable = agentExecutablePath ?? throw new ArgumentNullException(nameof(agentExecutablePath));
        _launcher = launcher ?? throw new ArgumentNullException(nameof(launcher));
        _parentIdentity = parentIdentity ?? throw new ArgumentNullException(nameof(parentIdentity));
        _pipeNameFactory = pipeNameFactory ?? throw new ArgumentNullException(nameof(pipeNameFactory));
        _transportFactory = transportFactory ?? throw new ArgumentNullException(nameof(transportFactory));
        _clientFactory = clientFactory ?? throw new ArgumentNullException(nameof(clientFactory));
        _delay = delay ?? throw new ArgumentNullException(nameof(delay));
        _options = options ?? throw new ArgumentNullException(nameof(options));
        if (options.StartupAttempts < 1 || options.StopPollAttempts < 1 || options.MaxStopPresses < 1)
        {
            throw new ArgumentOutOfRangeException(nameof(options), "The attempt counts must be at least 1.");
        }
    }

    /// <summary>The Agent's standard error lines, sanitized and bounded, for the technical information dialog.</summary>
    public string DiagnosticText => _diagnostics?.Format() ?? string.Empty;

    /// <summary>The current state. Reads the child's process state each time, so an exit shows without any event.</summary>
    public WpdAgentLifecycleSnapshot Snapshot
    {
        get
        {
            lock (_sync)
            {
                var run = _run;
                var phase = _phase;
                var exited = run is not null && run.Process.HasExited;
                if (phase == WpdAgentLifecyclePhase.Running && exited)
                {
                    phase = WpdAgentLifecyclePhase.Exited;
                }

                return new WpdAgentLifecycleSnapshot(
                    phase,
                    _generation,
                    run?.PressAttempted ?? false,
                    run?.ClientIfAttached?.IsDistrusted ?? false,
                    exited ? run!.Process.ExitCode : null,
                    phase == WpdAgentLifecyclePhase.StartFailed
                        ? _message
                        : MessageFor(phase, exited ? run!.Process.ExitCode : null));
            }
        }
    }

    /// <summary>
    /// Starts an Agent if none is running and returns its client. A running Agent is reused. An Agent that ended
    /// is replaced by a new one (new pipe name, new client) only when this is called again; the replacement
    /// starts nothing live. Nothing here retries a failed start by itself.
    /// </summary>
    public async Task<WpdAgentStartResult> EnsureStartedAsync(CancellationToken cancellationToken = default)
    {
        await _gate.WaitAsync(cancellationToken).ConfigureAwait(false);
        try
        {
            AgentRun? previous;
            WpdAgentLifecyclePhase phase;
            lock (_sync)
            {
                if (_phase is WpdAgentLifecyclePhase.Closing or WpdAgentLifecyclePhase.Closed)
                {
                    return WpdAgentStartResult.Failed(WpdAgentStartFailure.Closed, MessageFor(WpdAgentLifecyclePhase.Closed, null));
                }

                previous = _run;
                phase = _phase;
            }

            if (previous is not null)
            {
                if (!previous.Process.HasExited)
                {
                    // Alive: reuse it, or refuse while an earlier child is not confirmed gone. A distrusted but
                    // alive Agent is not replaced either: a session may be open on it.
                    return phase == WpdAgentLifecyclePhase.Running
                        ? WpdAgentStartResult.Started(previous.Client)
                        : WpdAgentStartResult.Failed(
                            WpdAgentStartFailure.PreviousChildNotConfirmedStopped,
                            MessageFor(WpdAgentLifecyclePhase.Blocked, null));
                }

                // The child ended. Its press history, client and pipe name end with it.
                lock (_sync)
                {
                    _run = null;
                }

                previous.Process.Dispose();
            }

            return await StartNewAsync(cancellationToken).ConfigureAwait(false);
        }
        finally
        {
            _gate.Release();
        }
    }

    private async Task<WpdAgentStartResult> StartNewAsync(CancellationToken cancellationToken)
    {
        SetPhase(WpdAgentLifecyclePhase.Starting);

        string executablePath;
        try
        {
            executablePath = CameraAgentExecutablePolicy.Resolve(_baseDirectory, _candidateExecutable);
        }
        catch (ArgumentException)
        {
            return FailBeforeLaunch(WpdAgentStartFailure.ExecutableRejected);
        }

        IWpdAgentProcess? process = null;
        string pipeName;
        try
        {
            pipeName = _pipeNameFactory();
            var arguments = WpdCameraAgentLaunch.BuildArguments(pipeName, _parentIdentity());
            process = _launcher.Start(executablePath, arguments);
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            return FailBeforeLaunch(WpdAgentStartFailure.LaunchFailed);
        }

        if (process is null)
        {
            return FailBeforeLaunch(WpdAgentStartFailure.LaunchFailed);
        }

        var run = new AgentRun(process);
        try
        {
            // The server's process ID is the one that was just launched. The transport checks it on every connection.
            run.Attach(_clientFactory(_transportFactory(pipeName, process.Id)));
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            return FailAfterLaunch(process, run, WpdAgentStartFailure.LaunchFailed);
        }

        lock (_sync)
        {
            _generation++;
            _run = run;
        }

        try
        {
            var failure = await HandshakeAsync(run, cancellationToken).ConfigureAwait(false);
            if (failure != WpdAgentStartFailure.None)
            {
                return FailAfterLaunch(process, run, failure);
            }
        }
        catch (OperationCanceledException)
        {
            // The caller gave up while the Agent was still starting. Nothing was pressed on it.
            FailAfterLaunch(process, run, WpdAgentStartFailure.NoAnswer);
            throw;
        }

        SetPhase(WpdAgentLifecyclePhase.Running);
        return WpdAgentStartResult.Started(run.Client);
    }

    /// <summary>
    /// The first <c>hello</c>. It is a read that opens nothing, so it is tried again while the Agent is still
    /// building its pipe. A wrong server, an answer that breaks the agreement and a refusal end it at once.
    /// </summary>
    private async Task<WpdAgentStartFailure> HandshakeAsync(AgentRun run, CancellationToken cancellationToken)
    {
        for (var attempt = 1; attempt <= _options.StartupAttempts; attempt++)
        {
            if (run.Process.HasExited)
            {
                return WpdAgentStartFailure.ExitedDuringStart;
            }

            try
            {
                var reply = await run.Client.HelloAsync(cancellationToken).ConfigureAwait(false);
                return reply.Succeeded ? WpdAgentStartFailure.None : WpdAgentStartFailure.HelloRefused;
            }
            catch (HardwareCameraAgentServerIdentityException)
            {
                return WpdAgentStartFailure.PeerNotVerified;
            }
            catch (HardwareProtocolViolationException)
            {
                return WpdAgentStartFailure.AgreementBroken;
            }
            catch (Exception exception) when (
                exception is HardwareCameraAgentConnectException or TimeoutException or IOException)
            {
                // The pipe is not there yet, or the answer did not come. Wait and ask again.
            }

            if (attempt < _options.StartupAttempts)
            {
                await _delay(_options.StartupRetryDelay, cancellationToken).ConfigureAwait(false);
            }
        }

        return run.Process.HasExited ? WpdAgentStartFailure.ExitedDuringStart : WpdAgentStartFailure.NoAnswer;
    }

    private WpdAgentStartResult FailBeforeLaunch(WpdAgentStartFailure failure)
    {
        var message = StartFailureMessage(failure, null);
        SetPhase(WpdAgentLifecyclePhase.StartFailed, message);
        return WpdAgentStartResult.Failed(failure, message);
    }

    /// <summary>A start that did not complete after the child was launched. Nothing was pressed on the child.</summary>
    private WpdAgentStartResult FailAfterLaunch(IWpdAgentProcess process, AgentRun run, WpdAgentStartFailure failure)
    {
        var exitCode = process.HasExited ? process.ExitCode : null;
        var message = StartFailureMessage(failure, exitCode);
        if (TerminateIfNothingWasPressed(run))
        {
            lock (_sync)
            {
                _run = null;
            }

            process.Dispose();
            SetPhase(WpdAgentLifecyclePhase.StartFailed, message);
        }
        else
        {
            lock (_sync)
            {
                _run = run;
            }

            SetPhase(WpdAgentLifecyclePhase.Blocked);
        }

        return WpdAgentStartResult.Failed(failure, message);
    }

    /// <summary>
    /// Ends a child that nothing was ever pressed on. A child that a press may have reached is never ended here:
    /// its session may be open, so it is asked to stop and waited for (see <see cref="ShutdownAsync"/>).
    /// Returns true when the child is confirmed gone.
    /// </summary>
    private bool TerminateIfNothingWasPressed(AgentRun run)
    {
        if (run.Process.HasExited)
        {
            return true;
        }

        // Deciding to end the child and counting a press are one step under one lock: a press that is counted
        // first keeps the child alive, and once the end is decided no press is sent to it any more.
        if (!run.TryBeginEnding())
        {
            return false;
        }

        return run.Process.TryTerminate(_options.TerminateWait);
    }

    /// <summary>
    /// Ends the live view and the Agent for good (the app is closing). When a press was attempted, it asks the
    /// Agent to stop and waits until no camera is starting, live or stopping, or until the Agent has ended. It
    /// never kills such an Agent. When the stop is not confirmed, the phase is <see cref="WpdAgentLifecyclePhase.Blocked"/>
    /// and the caller keeps the window open; calling this again is an explicit new attempt.
    /// </summary>
    public async Task<WpdAgentShutdownResult> ShutdownAsync(CancellationToken cancellationToken = default)
    {
        await _gate.WaitAsync(cancellationToken).ConfigureAwait(false);
        try
        {
            AgentRun? run;
            lock (_sync)
            {
                if (_phase == WpdAgentLifecyclePhase.Closed)
                {
                    return new WpdAgentShutdownResult(true, string.Empty);
                }

                run = _run;
            }

            if (run is not null)
            {
                SetPhase(WpdAgentLifecyclePhase.Closing);
                bool finished;
                try
                {
                    finished = run.Process.HasExited
                        || (run.PressAttempted
                            ? await StopAndWaitAsync(run, cancellationToken).ConfigureAwait(false)
                            : TerminateIfNothingWasPressed(run));
                }
                catch (OperationCanceledException)
                {
                    // The caller gave up waiting. The child was not confirmed stopped.
                    SetPhase(WpdAgentLifecyclePhase.Blocked);
                    throw;
                }

                if (!finished)
                {
                    SetPhase(WpdAgentLifecyclePhase.Blocked);
                    return new WpdAgentShutdownResult(false, MessageFor(WpdAgentLifecyclePhase.Blocked, null));
                }

                lock (_sync)
                {
                    _run = null;
                }

                run.Process.Dispose();
            }

            SetPhase(WpdAgentLifecyclePhase.Closed);
            return new WpdAgentShutdownResult(true, string.Empty);
        }
        finally
        {
            _gate.Release();
        }
    }

    /// <summary>
    /// Asks for a stop and reads <c>state</c> until the live view is over. A stop that got an answer may be sent
    /// again (new press ID, at most <see cref="WpdAgentLifecycleOptions.MaxStopPresses"/> in all) if the Agent
    /// still shows a camera starting or live and says a stop is allowed. A stop that got no answer is never sent
    /// again: it is read from <c>state</c>.
    /// </summary>
    private async Task<bool> StopAndWaitAsync(AgentRun run, CancellationToken cancellationToken)
    {
        var stopsSent = 0;
        var lastStopAnswered = true;
        for (var attempt = 0; attempt < _options.StopPollAttempts; attempt++)
        {
            if (run.Process.HasExited)
            {
                return true;
            }

            var stopAllowed = stopsSent == 0;
            if (stopsSent > 0)
            {
                try
                {
                    var state = await run.Client.GetStateAsync(cancellationToken).ConfigureAwait(false);
                    if (state.Value is { } snapshot)
                    {
                        if (!snapshot.Cameras.Any(IsRunning))
                        {
                            return true;
                        }

                        stopAllowed = lastStopAnswered && snapshot.Presses.Any(
                            press => press.Press == WpdPress.StopLive && press.Allowed);
                    }
                }
                catch (Exception exception) when (IsTransportOrAgreementFailure(exception))
                {
                    // The Agent may have ended; the next turn checks. The answer is not trusted, so nothing is sent.
                }
            }

            if (stopAllowed && stopsSent < _options.MaxStopPresses)
            {
                stopsSent++;
                lastStopAnswered = await SendStopAsync(run, cancellationToken).ConfigureAwait(false);
            }

            await _delay(_options.StopPollDelay, cancellationToken).ConfigureAwait(false);
        }

        return run.Process.HasExited;
    }

    private static async Task<bool> SendStopAsync(AgentRun run, CancellationToken cancellationToken)
    {
        try
        {
            // A refusal ("not allowed", because it is already stopped) is an answer too.
            _ = await run.Client.PressAsync(WpdPress.StopLive, cancellationToken).ConfigureAwait(false);
            return true;
        }
        catch (Exception exception) when (IsTransportOrAgreementFailure(exception))
        {
            return false;
        }
    }

    private static bool IsRunning(WpdCameraStatus camera) =>
        camera.State is WpdCameraState.Starting or WpdCameraState.Live or WpdCameraState.Stopping;

    private static bool IsTransportOrAgreementFailure(Exception exception) =>
        exception is HardwareCameraAgentConnectException or TimeoutException or IOException
            or HardwareProtocolViolationException or InvalidOperationException;

    public async ValueTask DisposeAsync()
    {
        // The result is read from ShutdownAsync by a caller that wants it. Disposing never throws and never kills.
        _ = await ShutdownAsync().ConfigureAwait(false);
    }

    private void SetPhase(WpdAgentLifecyclePhase phase, string message = "")
    {
        lock (_sync)
        {
            _phase = phase;
            _message = message;
        }
    }

    private static string StartFailureMessage(WpdAgentStartFailure failure, int? exitCode) => failure switch
    {
        WpdAgentStartFailure.ExecutableRejected => "カメラ用のプログラムが見つからないか、確認に通りませんでした。アプリを入れ直してから、もう一度起動してください。",
        WpdAgentStartFailure.LaunchFailed => "カメラ用のプログラムを起動できませんでした。アプリを閉じて、もう一度起動してください。",
        WpdAgentStartFailure.ExitedDuringStart => exitCode is { } code
            ? $"カメラ用のプログラムが起動の途中で終了しました。{ExitReason(code)}"
            : "カメラ用のプログラムが起動の途中で終了しました。アプリを閉じて、もう一度起動してください。",
        WpdAgentStartFailure.NoAnswer => "カメラ用のプログラムから応答がありませんでした。しばらく待ってから、もう一度起動してください。",
        WpdAgentStartFailure.PeerNotVerified => "接続先が、起動したカメラ用のプログラムであることを確認できませんでした。安全のため接続していません。アプリを閉じて、もう一度起動してください。",
        WpdAgentStartFailure.HelloRefused => "カメラ用のプログラムが最初の確認を受け付けませんでした。アプリを閉じて、もう一度起動してください。",
        WpdAgentStartFailure.AgreementBroken => "カメラ用のプログラムの答えが、決められた形と合いませんでした。アプリを閉じて、もう一度起動してください。",
        WpdAgentStartFailure.PreviousChildNotConfirmedStopped => MessageFor(WpdAgentLifecyclePhase.Blocked, null),
        _ => MessageFor(WpdAgentLifecyclePhase.Closed, null),
    };

    /// <summary>
    /// The sentence for an Agent exit code (the entry's codes: 2 arguments, 3 parent, 4 the camera maker's SDK
    /// module found loaded inside the Agent itself, 5 COM, 6 lease, 7 serving failed, 8 pipe cut, 9 session
    /// fault, 10 the session was not confirmed closed): the cause, then what to do. Each is a fixed sentence with
    /// the code in it; none carries a path or an identifier, none says the Agent will be started again, because it
    /// is not, and code 10 does not say the camera stopped. Whatever the Agent wrote to standard error is not part
    /// of it: that goes, sanitized, to the diagnostic log.
    /// </summary>
    internal static string ExitReason(int exitCode)
    {
        var (cause, action) = ExitParts(exitCode);
        return cause + action;
    }

    // The cause ends with a full stop and names the code; the action is what a person does next.
    private static (string Cause, string Action) ExitParts(int exitCode) => exitCode switch
    {
        2 => ($"起動の指定が合わなかったためです（終了コード {exitCode}）。", "もう一度始めても同じなら、この終了コードを添えて連絡してください。"),
        3 => ($"起動元のアプリを確認できなかったためです（終了コード {exitCode}）。", "アプリを閉じて、開き直してください。"),
        4 => ($"カメラ用のプログラムの中に、読み込んではいけない部品が入っていたためです（終了コード {exitCode}）。", "アプリを入れ直してください。同じなら、この終了コードを添えて連絡してください。"),
        5 => ($"Windows の部品を準備できなかったためです（終了コード {exitCode}）。", "パソコンを再起動してから、もう一度始めてください。"),
        6 => ($"カメラを別のアプリが使っている可能性があります（終了コード {exitCode}）。", "ほかのカメラ用アプリを閉じてから、もう一度始めてください。"),
        7 => ($"カメラ用のプログラムがアプリからの呼びかけを受け付けられなくなったためです（終了コード {exitCode}）。", "アプリを閉じて、開き直してください。同じなら、この終了コードを添えて連絡してください。"),
        8 => ($"アプリとの通信が切れたためです（終了コード {exitCode}）。", "アプリを閉じて、開き直してください。"),
        9 => ($"カメラ用のプログラムの動きに異常があったためです（終了コード {exitCode}）。", "アプリを閉じて、開き直してください。同じなら、この終了コードを添えて連絡してください。"),
        10 => ($"カメラが止まったかを確かめられないまま終わったためです（終了コード {exitCode}）。", "アプリを閉じて、開き直してください。同じなら、この終了コードを添えて連絡してください。"),
        _ => ($"終了コード {exitCode}。", "もう一度始めても同じなら、この終了コードを添えて連絡してください。"),
    };

    private static string MessageFor(WpdAgentLifecyclePhase phase, int? exitCode) => phase switch
    {
        // What happened, why, what became of the display, what to do next.
        WpdAgentLifecyclePhase.Exited => exitCode is { } code
            ? $"カメラ用のプログラムが終了しました。{ExitParts(code).Cause}映像の表示は止まりました。{ExitParts(code).Action}"
            : "カメラ用のプログラムが終了しました。映像の表示は止まりました。もう一度始めるには、[カメラ用のプログラムを起動する] を押してください。",
        WpdAgentLifecyclePhase.Blocked =>
            "前のカメラ用のプログラムが止まったことを確認できません。確認できるまで、新しく起動しません。しばらく待ってから、もう一度閉じてください。",
        WpdAgentLifecyclePhase.Closed => "カメラ用のプログラムは閉じました。使うには、アプリを開き直してください。",
        _ => string.Empty,
    };

    /// <summary>One Agent process, its client and whether anything was pressed on it. A new Agent is a new run.</summary>
    private sealed class AgentRun(IWpdAgentProcess process)
    {
        private readonly object _pressLock = new();
        private bool _pressAttempted;
        private bool _ending;

        public IWpdAgentProcess Process { get; } = process;

        private IWpdCameraAgentClient? _client;

        /// <summary>The client that is handed out. Every press through it is counted.</summary>
        public IWpdCameraAgentClient Client =>
            _client ?? throw new InvalidOperationException("The Agent's client has not been attached.");

        /// <summary>The same client, or null when it was not attached (a start that failed before that).</summary>
        public IWpdCameraAgentClient? ClientIfAttached => _client;

        public bool PressAttempted
        {
            get
            {
                lock (_pressLock)
                {
                    return _pressAttempted;
                }
            }
        }

        public void Attach(IWpdCameraAgentClient inner) => _client = new PressTrackingClient(this, inner);

        /// <summary>Counts a press that is about to be sent. False once the child is being ended: nothing is sent then.</summary>
        public bool TryMarkPressAttempted()
        {
            lock (_pressLock)
            {
                if (_ending)
                {
                    return false;
                }

                _pressAttempted = true;
                return true;
            }
        }

        /// <summary>Decides to end the child. False when a press was ever attempted on it.</summary>
        public bool TryBeginEnding()
        {
            lock (_pressLock)
            {
                if (_pressAttempted)
                {
                    return false;
                }

                _ending = true;
                return true;
            }
        }
    }

    /// <summary>
    /// Counts a press before it is sent, so a press whose answer never came still counts. The count is what
    /// decides that the Agent is not killed.
    /// </summary>
    private sealed class PressTrackingClient(AgentRun run, IWpdCameraAgentClient inner) : IWpdCameraAgentClient
    {
        public IReadOnlyList<string> RegisteredAliases => inner.RegisteredAliases;

        public bool IsDistrusted => inner.IsDistrusted;

        public Task<WpdCameraAgentReply<WpdHelloResult>> HelloAsync(CancellationToken cancellationToken = default) =>
            inner.HelloAsync(cancellationToken);

        public Task<WpdCameraAgentReply<WpdStateResult>> GetStateAsync(CancellationToken cancellationToken = default) =>
            inner.GetStateAsync(cancellationToken);

        public Task<WpdCameraAgentReply<WpdPressResult>> PressAsync(
            WpdPress press,
            CancellationToken cancellationToken = default)
        {
            if (!run.TryMarkPressAttempted())
            {
                throw new InvalidOperationException("The Agent is being ended; nothing is pressed on it.");
            }

            return inner.PressAsync(press, cancellationToken);
        }

        public Task<WpdCameraAgentReply<WpdFrameResult>> GetFrameAsync(
            string cameraAlias,
            CancellationToken cancellationToken = default) =>
            inner.GetFrameAsync(cameraAlias, cancellationToken);
    }
}
