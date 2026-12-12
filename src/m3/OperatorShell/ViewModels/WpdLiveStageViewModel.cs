using System.Collections.ObjectModel;
using System.Diagnostics;
using System.IO;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>
/// Every word the WPD live stage shows (Issue #351, stage 1), in one place. None of them carries a path or an
/// identifier, and none says the pictures are simultaneous or synchronised: the cameras' pictures are taken at
/// different moments. The sentences that come from the Agent (a failure, a reason a press is not allowed) are
/// checked by the codec before they reach this file and are shown as they are.
/// </summary>
public static class WpdLiveStageText
{
    public const string Heading = "カメラごとのライブ表示";

    public const string PermanentNote =
        "ライブの映像は確認用です。保存せず、撮影にも合成にも使いません。カメラごとの映像は撮った時刻が違います";

    public const string LiveBadge = "Live";
    public const string StartingBadge = "準備中";
    public const string WaitingBadge = "映像待ち";
    public const string StoppingBadge = "停止中";
    public const string FailedBadge = "映像停止";
    public const string NoAgentBadge = "未接続";
    public const string StoppedBadge = "停止";
    public const string ClosedBadge = "表示停止";
    public const string LastReceivedPrefix = "最終受信";

    public const string StartingPlaceholder = "カメラを開いています";
    public const string WaitingPlaceholder = "映像を待っています";
    public const string StoppingPlaceholder = "ライブを止めています";
    public const string FailedPlaceholder = "このカメラの映像が止まりました";
    public const string NoAgentPlaceholder = "カメラ用のプログラムにつながっていません";
    public const string StoppedPlaceholder = "ライブは止まっています";
    public const string ClosedPlaceholder = "表示を閉じました。カメラが止まったかは確かめていません";

    public const string StartLiveButton = "ライブ開始";
    public const string ResumeLiveButton = "ライブ再開";
    public const string StopLiveButton = "ライブ停止";
    public const string RestartAgentButton = "カメラ用のプログラムを起動する";
    public const string ReadAgainButton = "状態を読み直す";

    public const string StatusNotStarted = "カメラ用のプログラムはまだ起動していません";
    public const string StatusStartingAgent = "カメラ用のプログラムを起動しています";
    public const string StatusReadingState = "カメラ用のプログラムの状態を読んでいます";
    public const string StatusStoppedNeverLive = "待機中です。ライブは始めていません";
    public const string StatusStoppedAfterLive = "ライブは止まっています。もう一度映すには [ライブ再開] を押してください";
    public const string StatusStartingLive = "ライブを始めています。カメラを開いています";
    public const string StatusLive = "ライブ表示中です";
    public const string StatusStopping = "ライブを止めています";
    public const string StatusCameraFailed = "ライブは止まっています。失敗したカメラがあります";
    public const string StatusClosing = "アプリを閉じる準備をしています";
    public const string StatusClosed = "カメラ用のプログラムを閉じました";
    public const string StatusWaitingAnswer = "カメラ用のプログラムの答えを待っています";

    public const string StartAccepted = "ライブ開始を受け付けました";
    public const string StopAccepted = "ライブ停止を受け付けました";
    public const string PressRefused = "カメラ用のプログラムがこの操作を受け付けませんでした。状態を読み直しました";
    public const string PressNotAnswered =
        "操作の答えが来ませんでした。送り直しはしません。状態を読んで確かめます";
    public const string UnexpectedFailure = "操作に失敗しました。状態を確認してから、もう一度操作してください";
    public const string UnexpectedFailureReadAgain = "操作に失敗しました。[状態を読み直す] を押して、状態を確かめてください";
    public const string AlertStartFailed =
        "カメラ用のプログラムを起動できませんでした。[カメラ用のプログラムを起動する] を押して、もう一度試してください。同じなら、アプリを閉じて開き直してください";

    public const string AlertAgentGone =
        "カメラ用のプログラムと連絡が取れません。映像の表示は止めました。カメラが止まったかは確かめていません";
    public const string AlertCloseNotConfirmed =
        "カメラ用のプログラムが止まったことを確かめられませんでした。アプリはまだ閉じていません。しばらく待ってから、もう一度閉じてください";
    public const string AlertLostContact =
        "カメラ用のプログラムからの答えが途切れたため、映像の表示を止めて閉じました。カメラが止まったかは確かめていません。自動ではやり直しません。" +
        "[状態を読み直す] で確かめられます";
    public const string AlertDistrustedAgreement =
        "カメラ用のプログラムの答えが決められた形と合いませんでした。映像の表示を止めて閉じました。カメラが止まったかは確かめていません。自動ではやり直しません。" +
        "アプリを閉じて、開き直してください";
    public const string AlertDistrustedFrame =
        "届いた映像が決められた形と合いませんでした（大きさか形式）。映像の表示を止めて閉じました。カメラが止まったかは確かめていません。自動ではやり直しません。" +
        "アプリを閉じて、開き直してください";
    public const string AlertNoCameras = "カメラ用のプログラムが登録済みのカメラを返しませんでした。ライブは始められません";

    public const string ReasonBusy = "操作を送っています";
    public const string ReasonStarting = "カメラ用のプログラムを起動しています";
    public const string ReasonReadingState = "カメラ用のプログラムの状態を読んでいます";
    public const string ReasonClosing = "アプリを閉じる準備をしています";
    /// <summary>The same words as the joined video types use for a state that cannot be read: one definition, in the display types.</summary>
    public const string ReasonDistrusted = LiveCompositeStatus.AgentNotTrusted;
    public const string ReasonStopped = "カメラ用のプログラムを閉じました";
    public const string ReasonAwaitingShell = "ライブを始められるか確認しています";
    public const string ReasonNotAllowedByAgent = "カメラ用のプログラムが今は受け付けません";

    public static string PrimaryAutomationName(string label, string reason) =>
        reason.Length == 0 ? label : $"{label} {reason}";

    public static string StatusWaitingAnswerWithCount(int failures, int limit) =>
        $"{StatusWaitingAnswer}（連続 {failures} 回／{limit} 回で表示を閉じます）";
}

/// <summary>Where the stage is. Display and gating only: the Agent's own state is the authority.</summary>
public enum WpdLiveStagePhase
{
    NotStarted,
    StartingAgent,
    AgentUnavailable,
    AgentExited,
    AgentBlocked,
    ReadingState,
    Stopped,
    StartingLive,
    Live,
    Stopping,
    CameraFailed,
    LostContact,
    Distrusted,
    Closing,
    Closed,
}

/// <summary>What the one primary button does right now.</summary>
public enum WpdPrimaryActionKind
{
    None,
    StartAgent,
    StartLive,
    StopLive,
    ReadAgain,
}

public sealed record WpdLiveStageOptions
{
    public Func<DateTimeOffset> UtcNow { get; init; } = static () => DateTimeOffset.UtcNow;

    /// <summary>
    /// Time that only moves forward and does not jump when the PC's clock is set: used to measure how long something took, never to say
    /// what time it is. Default: the system's monotonic counter. Tests substitute a counter that they move themselves.
    /// </summary>
    public Func<TimeSpan> Elapsed { get; init; } = static () => Stopwatch.GetElapsedTime(0);

    /// <summary>Waits between polls. Tests substitute a wait that does not sleep.</summary>
    public Func<TimeSpan, CancellationToken, Task>? Delay { get; init; }

    /// <summary>False leaves polling to the caller (a test drives it one poll at a time).</summary>
    public bool RunPollLoop { get; init; } = true;

    /// <summary>Turns frame bytes into an image, or null when they are not an image. Default: WPF imaging.</summary>
    public Func<byte[], ImageSource?>? FrameDecoder { get; init; }

    /// <summary>How many answers in a row may fail before the display is closed. A provisional value, to be measured on real hardware.</summary>
    public int MaxConsecutiveFailures { get; init; } = 5;

    public TimeSpan ActivePollInterval { get; init; } = TimeSpan.FromMilliseconds(100);

    public TimeSpan IdlePollInterval { get; init; } = TimeSpan.FromMilliseconds(500);

    /// <summary>
    /// Replaces the lifecycle's answer to whether the Agent this stage started with is still running. Only the capture stage reads it; a test
    /// that has no lifecycle sets it to end the Agent. Null leaves the lifecycle's answer (no lifecycle means running).
    /// </summary>
    internal Func<bool>? AgentIsRunning { get; init; }
}

/// <summary>
/// The live stage of the WPD route (Issue #351, stage 1): one pane for each camera the Agent registered, and one
/// button that starts, stops and resumes the live view.
/// </summary>
/// <remarks>
/// <para>
/// Why one object owns all of this: the Agent's state is the only authority, and every screen change is a reading
/// of it (state, then a frame for each live camera). Keeping the readings, the presses and the closing next to the
/// few flags they move is what keeps "nothing goes live unless a person presses" checkable in one file.
/// </para>
/// <para>
/// Rules the code below keeps:
/// </para>
/// <list type="bullet">
/// <item>Nothing starts, stops or resumes the live view except a person pressing the one button. Opening the
/// window, launching the Agent, replacing an Agent and a failure send no press. The one press the stage sends
/// by itself is a stop, once, when the Agent is not trusted any more.</item>
/// <item>Nothing is retried. A press whose answer did not come is not sent again; the state is read instead.
/// An Agent that ended is replaced only when a person asks, and the new one starts closed.</item>
/// <item>A frame is shown only after its length, markers and declared size (codec) and the size its own header
/// names (<see cref="WpdLiveFrameCheck"/>) were checked and its decoding worked. A frame that fails any of these
/// is an Agent that broke the agreement: the display is closed and a stop is sent.</item>
/// <item>The number of cameras comes from the Agent's first answer. No pane is fixed to a name.</item>
/// </list>
/// </remarks>
public sealed class WpdLiveStageViewModel : ObservableObject
{
    private enum AgentLink
    {
        NotStarted,
        Starting,
        Running,
        Unavailable,
        Exited,
        Blocked,
        Closed,
    }

    private readonly IWpdAgentHost _host;
    private readonly WpdLiveStageOptions _options;
    private readonly Func<DateTimeOffset> _utcNow;
    private readonly Func<TimeSpan, CancellationToken, Task> _delay;
    private readonly Func<byte[], ImageSource?> _decode;
    private readonly SemaphoreSlim _io = new(1, 1);
    private readonly AsyncRelayCommand _primaryCommand;

    private CancellationTokenSource _lifetime = new();
    private IWpdCameraAgentClient? _client;
    private long _generation = -1;
    private AgentLink _link = AgentLink.NotStarted;
    private string _agentMessage = string.Empty;
    private WpdStateResult? _lastState;
    private bool _initialized;
    private bool _hasBeenLive;
    private bool _pressInFlight;
    private bool _distrusted;
    private string _distrustAlert = string.Empty;
    private bool _distrustStopSent;
    private bool _lostContact;
    private bool _closing;
    private int _consecutiveFailures;
    private string _actionText = string.Empty;
    private string _closeBlockedText = string.Empty;
    private string _unexpectedText = string.Empty;
    private OperatorActionDecision _externalLiveView = OperatorActionDecision.Block(WpdLiveStageText.ReasonAwaitingShell);
    private long _loopId;

    public WpdLiveStageViewModel(IWpdAgentHost host, WpdLiveStageOptions? options = null)
    {
        _host = host ?? throw new ArgumentNullException(nameof(host));
        _options = options ?? new WpdLiveStageOptions();
        if (_options.MaxConsecutiveFailures < 1)
        {
            throw new ArgumentOutOfRangeException(nameof(options), "The failure limit must be at least 1.");
        }

        _utcNow = _options.UtcNow;
        _delay = _options.Delay ?? ((span, token) => Task.Delay(span, token));
        _decode = _options.FrameDecoder ?? new Func<byte[], ImageSource?>(DecodeWithWpf);
        _primaryCommand = new AsyncRelayCommand(ExecutePrimaryAsync, () => ComputePrimary().Allowed, OnUnexpectedFailure);
    }

    /// <summary>One pane for each camera the Agent listed in its first answer. Empty until then.</summary>
    public ObservableCollection<WpdLivePaneViewModel> Panes { get; } = [];

    /// <summary>The one button: start the Agent, start, stop or resume the live view, or read the state again.</summary>
    public ICommand PrimaryActionCommand => _primaryCommand;

    /// <summary>Presses sent without a person asking, other than the one stop for an Agent that is not trusted. Zero by construction.</summary>
    public int AutomaticStartCount => 0;

    /// <summary>Requests repeated without a person asking. Zero by construction: nothing here sends a press again.</summary>
    public int AutomaticRetryCount => 0;

    public string HeadingText => Panes.Count == 0
        ? WpdLiveStageText.Heading
        : $"{WpdLiveStageText.Heading}  {string.Join(" ／ ", Panes.Select(pane => $"{pane.Alias}: {pane.BadgeText}"))}";

    public string PermanentNoteText => WpdLiveStageText.PermanentNote;

    public WpdLiveStagePhase Phase => ComputePhase();

    public string PrimaryActionText => ComputePrimary().Text;

    public bool CanUsePrimaryAction => ComputePrimary().Allowed;

    public string PrimaryActionDisabledReason => ComputePrimary().Reason;

    public bool IsPrimaryActionReasonVisible => ComputePrimary().Reason.Length > 0;

    public string PrimaryActionAutomationName
    {
        get
        {
            var primary = ComputePrimary();
            return WpdLiveStageText.PrimaryAutomationName(primary.Text, primary.Reason);
        }
    }

    /// <summary>Progress and results of what the person asked for. A polite live region.</summary>
    public string StatusText
    {
        get
        {
            var phaseText = ComputePhase() switch
            {
                WpdLiveStagePhase.NotStarted => WpdLiveStageText.StatusNotStarted,
                WpdLiveStagePhase.StartingAgent => WpdLiveStageText.StatusStartingAgent,
                WpdLiveStagePhase.ReadingState => WpdLiveStageText.StatusReadingState,
                WpdLiveStagePhase.Stopped => _hasBeenLive
                    ? WpdLiveStageText.StatusStoppedAfterLive
                    : WpdLiveStageText.StatusStoppedNeverLive,
                WpdLiveStagePhase.StartingLive => WpdLiveStageText.StatusStartingLive,
                WpdLiveStagePhase.Live => WpdLiveStageText.StatusLive,
                WpdLiveStagePhase.Stopping => WpdLiveStageText.StatusStopping,
                WpdLiveStagePhase.CameraFailed => WpdLiveStageText.StatusCameraFailed,
                WpdLiveStagePhase.Closing => WpdLiveStageText.StatusClosing,
                WpdLiveStagePhase.Closed => WpdLiveStageText.StatusClosed,
                _ => string.Empty,
            };
            if (_consecutiveFailures > 0 && !_lostContact && !_distrusted && _link == AgentLink.Running)
            {
                phaseText = WpdLiveStageText.StatusWaitingAnswerWithCount(
                    _consecutiveFailures, _options.MaxConsecutiveFailures);
            }

            return _actionText.Length == 0 ? phaseText : phaseText.Length == 0 ? _actionText : $"{_actionText}。{phaseText}";
        }
    }

    /// <summary>A condition the person has to act on. An assertive live region.</summary>
    public string AlertText => ComputeAlert().Text;

    public bool IsAlertVisible => ComputeAlert().Text.Length > 0;

    /// <summary>block / caution, resolved to colours in XAML.</summary>
    public string AlertKind => ComputeAlert().Kind;

    /// <summary>
    /// Applies the shell's decision about the live view (a person has agreed to exclusive use, nothing else is
    /// running). The Agent's own decision is separate: starting needs both to allow it.
    /// </summary>
    public void ApplyAvailability(OperatorActionDecision liveView)
    {
        ArgumentNullException.ThrowIfNull(liveView);
        _externalLiveView = liveView;
        RaiseAll();
    }

    // ---- Start ------------------------------------------------------------------------------------

    /// <summary>
    /// Starts the Agent once, when the window has opened. The Agent starts closed and nothing goes live: a
    /// person starts the live view with the button. Calling it again does nothing.
    /// </summary>
    public async Task InitializeAsync(CancellationToken cancellationToken = default)
    {
        if (_initialized)
        {
            return;
        }

        _initialized = true;
        await StartAgentAsync(cancellationToken).ConfigureAwait(true);
    }

    private async Task StartAgentAsync(CancellationToken cancellationToken)
    {
        await _io.WaitAsync(cancellationToken).ConfigureAwait(true);
        try
        {
            if (_closing || _link == AgentLink.Closed)
            {
                return;
            }

            _link = AgentLink.Starting;
            _actionText = string.Empty;
            RaiseAll();
            WpdAgentStartResult result;
            try
            {
                result = await _host.EnsureStartedAsync(cancellationToken).ConfigureAwait(true);
            }
            catch (OperationCanceledException)
            {
                _link = AgentLink.Unavailable;
                _agentMessage = string.Empty;
                RaiseAll();
                throw;
            }
            catch (Exception exception) when (exception is not OutOfMemoryException)
            {
                // A start that fails in a way nobody foresaw must neither leave the button stuck nor reach the window.
                CloseAllPanes(WpdLivePaneState.NoAgent);
                _client = null;
                _lastState = null;
                _link = AgentLink.Unavailable;
                _agentMessage = WpdLiveStageText.AlertStartFailed;
                StopLoop();
                RaiseAll();
                return;
            }

            if (result.Client is not { } client)
            {
                CloseAllPanes(WpdLivePaneState.NoAgent);
                _client = null;
                _lastState = null;
                _link = AgentLink.Unavailable;
                _agentMessage = result.Message;
                StopLoop();
                RaiseAll();
                return;
            }

            if (!ReferenceEquals(client, _client))
            {
                Attach(client, _host.Snapshot.Generation);
            }

            if (Panes.Count == 0)
            {
                // A running Agent that lists no camera cannot be used.
                _link = AgentLink.Unavailable;
                _agentMessage = WpdLiveStageText.AlertNoCameras;
                StopLoop();
                RaiseAll();
                return;
            }

            _link = AgentLink.Running;
            _agentMessage = string.Empty;
            RaiseAll();
            await PollLockedAsync(cancellationToken).ConfigureAwait(true);
            StartLoop();
        }
        finally
        {
            _io.Release();
            RaiseAll();
        }
    }

    // A new Agent is a new client, a new list of cameras and a clean screen. Nothing of the old one is reused.
    private void Attach(IWpdCameraAgentClient client, long generation)
    {
        _client = client;
        _generation = generation;
        _lastState = null;
        _distrusted = false;
        _distrustAlert = string.Empty;
        _distrustStopSent = false;
        _lostContact = false;
        _consecutiveFailures = 0;
        _pressInFlight = false;
        _unexpectedText = string.Empty;
        Panes.Clear();
        foreach (var alias in client.RegisteredAliases)
        {
            Panes.Add(new WpdLivePaneViewModel(alias, _utcNow));
        }
    }

    // ---- Polling ----------------------------------------------------------------------------------

    private void StartLoop()
    {
        if (!_options.RunPollLoop || _client is null || _closing || _distrusted || _lostContact || _link != AgentLink.Running)
        {
            return;
        }

        var loopId = ++_loopId;
        var client = _client;
        var token = _lifetime.Token;
        _ = RunLoopAsync(loopId, client, token);
    }

    private void StopLoop() => _loopId++;

    private async Task RunLoopAsync(long loopId, IWpdCameraAgentClient client, CancellationToken token)
    {
        try
        {
            while (!token.IsCancellationRequested && loopId == _loopId && ReferenceEquals(client, _client))
            {
                await _io.WaitAsync(token).ConfigureAwait(true);
                try
                {
                    if (loopId != _loopId)
                    {
                        break;
                    }

                    await PollLockedAsync(token).ConfigureAwait(true);
                }
                finally
                {
                    _io.Release();
                }

                if (loopId != _loopId)
                {
                    break;
                }

                await _delay(NextInterval(), token).ConfigureAwait(true);
            }
        }
        catch (OperationCanceledException)
        {
            // The window is closing, or a close attempt began.
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            // A display refresh must never take the window down. The loop ends and the screen says so.
            EnterUnexpectedFailure();
        }
    }

    private TimeSpan NextInterval() =>
        _lastState is { } state && state.Cameras.Any(IsRunning) ? _options.ActivePollInterval : _options.IdlePollInterval;

    /// <summary>Reads the state once, and a frame for each live camera. Used by the loop and by tests.</summary>
    internal async Task PollOnceAsync(CancellationToken cancellationToken = default)
    {
        await _io.WaitAsync(cancellationToken).ConfigureAwait(true);
        try
        {
            await PollLockedAsync(cancellationToken).ConfigureAwait(true);
        }
        finally
        {
            _io.Release();
        }
    }

    // Runs with _io held.
    private async Task PollLockedAsync(CancellationToken token)
    {
        if (_client is not { } client || _link != AgentLink.Running || _closing)
        {
            return;
        }

        if (!ObserveAgent())
        {
            return;
        }

        if (_distrusted || _lostContact)
        {
            return;
        }

        WpdCameraAgentReply<WpdStateResult> reply;
        try
        {
            reply = await client.GetStateAsync(token).ConfigureAwait(true);
        }
        catch (HardwareProtocolViolationException)
        {
            await DistrustAsync(WpdLiveStageText.AlertDistrustedAgreement, token).ConfigureAwait(true);
            return;
        }
        catch (Exception exception) when (IsDistrustedTransportFailure(client, exception, token))
        {
            await DistrustAsync(WpdLiveStageText.AlertDistrustedAgreement, token).ConfigureAwait(true);
            return;
        }
        catch (Exception exception) when (IsTransportFailure(client, exception, token))
        {
            RecordFailure();
            return;
        }

        if (reply.Value is not { } state)
        {
            RecordFailure();
            return;
        }

        ApplyState(state);

        // The run of failed readings ends only when the pictures of this same reading came through too.
        if (await FetchFramesAsync(client, state, token).ConfigureAwait(true))
        {
            _consecutiveFailures = 0;
        }

        RaiseAll();
    }

    // False when the Agent is gone or was replaced: the screen then shows no camera as live.
    private bool ObserveAgent()
    {
        var snapshot = _host.Snapshot;
        switch (snapshot.Phase)
        {
            case WpdAgentLifecyclePhase.Running:
                if (snapshot.Generation != _generation)
                {
                    LoseAgent(AgentLink.Unavailable, WpdLiveStageText.AlertAgentGone);
                    return false;
                }

                return true;
            case WpdAgentLifecyclePhase.Exited:
                LoseAgent(AgentLink.Exited, snapshot.Message);
                return false;
            case WpdAgentLifecyclePhase.Blocked:
                LoseAgent(AgentLink.Blocked, snapshot.Message);
                return false;
            default:
                LoseAgent(AgentLink.Unavailable, snapshot.Message.Length > 0 ? snapshot.Message : WpdLiveStageText.AlertAgentGone);
                return false;
        }
    }

    private void LoseAgent(AgentLink link, string message)
    {
        _link = link;
        _agentMessage = message.Length > 0 ? message : WpdLiveStageText.AlertAgentGone;
        _lastState = null;
        _actionText = string.Empty;
        CloseAllPanes(WpdLivePaneState.NoAgent);
        StopLoop();
        RaiseAll();
    }

    private void ApplyState(WpdStateResult state)
    {
        _lastState = state;
        foreach (var status in state.Cameras)
        {
            Pane(status.Alias)?.ApplyStatus(status);
        }

        if (state.Cameras.Any(IsRunning))
        {
            _hasBeenLive = true;
        }
    }

    // True when every picture that was asked for came through. False after a failure was recorded or the Agent was distrusted.
    private async Task<bool> FetchFramesAsync(IWpdCameraAgentClient client, WpdStateResult state, CancellationToken token)
    {
        foreach (var status in state.Cameras)
        {
            if (status.State != WpdCameraState.Live || status.FrameCount == 0 || Pane(status.Alias) is not { } pane)
            {
                continue;
            }

            WpdCameraAgentReply<WpdFrameResult> reply;
            try
            {
                reply = await client.GetFrameAsync(status.Alias, token).ConfigureAwait(true);
            }
            catch (HardwareProtocolViolationException)
            {
                await DistrustAsync(WpdLiveStageText.AlertDistrustedAgreement, token).ConfigureAwait(true);
                return false;
            }
            catch (Exception exception) when (IsDistrustedTransportFailure(client, exception, token))
            {
                await DistrustAsync(WpdLiveStageText.AlertDistrustedAgreement, token).ConfigureAwait(true);
                return false;
            }
            catch (Exception exception) when (IsTransportFailure(client, exception, token))
            {
                RecordFailure();
                return false;
            }

            if (reply.Value is not { } frame)
            {
                if (reply.Refusal?.ResultCode != WpdCameraAgentProtocol.RefusalCodes.FrameUnavailable)
                {
                    RecordFailure();
                    return false;
                }

                // No frame yet is an answer too, not a failure.
                continue;
            }

            if (frame.FrameNumber == pane.LastFrameNumber)
            {
                continue;
            }

            // The size the JPEG names is read from its header and compared before any decoder sees it.
            if (!WpdLiveFrameCheck.IsConsistent(frame))
            {
                await DistrustAsync(WpdLiveStageText.AlertDistrustedFrame, token).ConfigureAwait(true);
                return false;
            }

            var image = Decode(frame.Jpeg);
            if (image is null)
            {
                await DistrustAsync(WpdLiveStageText.AlertDistrustedFrame, token).ConfigureAwait(true);
                return false;
            }

            pane.ApplyFrame(image, frame.FrameNumber);
        }

        return true;
    }

    private ImageSource? Decode(byte[] jpeg)
    {
        try
        {
            return _decode(jpeg);
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            return null;
        }
    }

    private void RecordFailure()
    {
        _consecutiveFailures++;
        if (_consecutiveFailures >= _options.MaxConsecutiveFailures)
        {
            _lostContact = true;
            _actionText = string.Empty;
            CloseAllPanes(WpdLivePaneState.NoAgent);
            StopLoop();
        }
        else
        {
            // An answer that did not come is not read as live: no picture is shown until the Agent answers again.
            foreach (var pane in Panes)
            {
                pane.MarkUnconfirmed();
            }
        }

        RaiseAll();
    }

    // The Agent is not trusted any more: close what is shown, stop polling, and send one stop. Nothing is started.
    private async Task DistrustAsync(string alert, CancellationToken token)
    {
        _distrusted = true;
        _distrustAlert = alert;
        _actionText = string.Empty;
        CloseAllPanes(WpdLivePaneState.Closed);
        StopLoop();
        RaiseAll();
        if (_distrustStopSent || _client is null)
        {
            return;
        }

        // An Agent that was never pressed has nothing to stop. Sending it a press would only count as one, and the
        // lifecycle ends such an Agent itself when the app closes.
        if (!_host.Snapshot.PressAttempted)
        {
            return;
        }

        _distrustStopSent = true;
        try
        {
            _ = await _client.PressAsync(WpdPress.StopLive, token).ConfigureAwait(true);
        }
        catch (Exception exception) when (IsTransportFailureType(exception, token) || exception is HardwareProtocolViolationException)
        {
            // The stop is best effort here. Closing the app asks again and waits for the Agent to end.
        }
    }

    // ---- The one button ---------------------------------------------------------------------------

    private async Task ExecutePrimaryAsync()
    {
        var primary = ComputePrimary();
        if (!primary.Allowed)
        {
            return;
        }

        var token = _lifetime.Token;
        switch (primary.Kind)
        {
            case WpdPrimaryActionKind.StartAgent:
                await StartAgentAsync(token).ConfigureAwait(true);
                break;
            case WpdPrimaryActionKind.StartLive:
                await PressAsync(WpdPrimaryActionKind.StartLive, WpdPress.StartLive, token).ConfigureAwait(true);
                break;
            case WpdPrimaryActionKind.StopLive:
                await PressAsync(WpdPrimaryActionKind.StopLive, WpdPress.StopLive, token).ConfigureAwait(true);
                break;
            case WpdPrimaryActionKind.ReadAgain:
                await ReadAgainAsync(token).ConfigureAwait(true);
                break;
        }
    }

    private async Task PressAsync(WpdPrimaryActionKind kind, WpdPress press, CancellationToken token)
    {
        await _io.WaitAsync(token).ConfigureAwait(true);
        try
        {
            // The state may have moved while this waited for its turn. What is pressed is what the button showed.
            var again = ComputePrimary();
            if (again.Kind != kind || !again.Allowed || _client is not { } client)
            {
                return;
            }

            _pressInFlight = true;
            _actionText = string.Empty;
            _unexpectedText = string.Empty;
            if (press == WpdPress.StartLive)
            {
                // Counted when it is sent: an answer that never comes may still have started the live view.
                _hasBeenLive = true;
            }
            else
            {
                // Until the answer comes, the last picture is not shown as live.
                foreach (var pane in Panes)
                {
                    pane.MarkUnconfirmed();
                }
            }

            RaiseAll();
            try
            {
                var reply = await client.PressAsync(press, token).ConfigureAwait(true);
                _actionText = reply.Value is not null
                    ? (press == WpdPress.StartLive ? WpdLiveStageText.StartAccepted : WpdLiveStageText.StopAccepted)
                    : WpdLiveStageText.PressRefused;
            }
            catch (HardwareProtocolViolationException)
            {
                _pressInFlight = false;
                await DistrustAsync(WpdLiveStageText.AlertDistrustedAgreement, token).ConfigureAwait(true);
                return;
            }
            catch (Exception exception) when (IsDistrustedTransportFailure(client, exception, token))
            {
                _pressInFlight = false;
                await DistrustAsync(WpdLiveStageText.AlertDistrustedAgreement, token).ConfigureAwait(true);
                return;
            }
            catch (Exception exception) when (IsTransportFailure(client, exception, token))
            {
                // The press may or may not have arrived. It is not sent again; the state tells.
                _actionText = WpdLiveStageText.PressNotAnswered;
            }
            finally
            {
                _pressInFlight = false;
            }

            await PollLockedAsync(token).ConfigureAwait(true);
        }
        finally
        {
            _io.Release();
            RaiseAll();
        }
    }

    // A person asks to read the state again after contact was lost. Nothing is started.
    private async Task ReadAgainAsync(CancellationToken token)
    {
        await _io.WaitAsync(token).ConfigureAwait(true);
        try
        {
            if (!_lostContact || _client is null || _distrusted || _closing)
            {
                return;
            }

            _lostContact = false;
            _consecutiveFailures = 0;
            _actionText = string.Empty;
            _unexpectedText = string.Empty;
            RaiseAll();
            await PollLockedAsync(token).ConfigureAwait(true);
            StartLoop();
        }
        finally
        {
            _io.Release();
            RaiseAll();
        }
    }

    private void OnUnexpectedFailure(Exception exception)
    {
        if (exception is OperationCanceledException)
        {
            return;
        }

        _pressInFlight = false;
        EnterUnexpectedFailure();
    }

    // Something nobody foresaw went wrong. What is on screen can no longer be trusted: the display is closed and
    // the one button offers a new reading of the state. Nothing is sent by itself.
    private void EnterUnexpectedFailure()
    {
        _unexpectedText = WpdLiveStageText.UnexpectedFailure;
        _actionText = string.Empty;
        if (_link == AgentLink.Running && !_distrusted)
        {
            _lostContact = true;
            _unexpectedText = WpdLiveStageText.UnexpectedFailureReadAgain;
            CloseAllPanes(WpdLivePaneState.NoAgent);
        }

        StopLoop();
        RaiseAll();
    }

    private readonly record struct Primary(WpdPrimaryActionKind Kind, string Text, bool Allowed, string Reason);

    private Primary ComputePrimary()
    {
        var stopText = WpdLiveStageText.StopLiveButton;
        if (_closing)
        {
            return new(WpdPrimaryActionKind.None, stopText, false, WpdLiveStageText.ReasonClosing);
        }

        switch (_link)
        {
            case AgentLink.Closed:
                return new(WpdPrimaryActionKind.None, stopText, false, WpdLiveStageText.ReasonStopped);
            case AgentLink.NotStarted:
            case AgentLink.Starting:
                return new(WpdPrimaryActionKind.None, WpdLiveStageText.StartLiveButton, false, WpdLiveStageText.ReasonStarting);
            case AgentLink.Unavailable:
            case AgentLink.Exited:
                return new(
                    WpdPrimaryActionKind.StartAgent,
                    WpdLiveStageText.RestartAgentButton,
                    !_pressInFlight,
                    _pressInFlight ? WpdLiveStageText.ReasonBusy : string.Empty);
            case AgentLink.Blocked:
                return new(
                    WpdPrimaryActionKind.None,
                    WpdLiveStageText.RestartAgentButton,
                    false,
                    _agentMessage);
        }

        if (_distrusted)
        {
            return new(WpdPrimaryActionKind.None, stopText, false, WpdLiveStageText.ReasonDistrusted);
        }

        if (_lostContact)
        {
            return new(
                WpdPrimaryActionKind.ReadAgain,
                WpdLiveStageText.ReadAgainButton,
                !_pressInFlight,
                _pressInFlight ? WpdLiveStageText.ReasonBusy : string.Empty);
        }

        if (_lastState is not { } state)
        {
            return new(
                WpdPrimaryActionKind.None,
                _hasBeenLive ? WpdLiveStageText.ResumeLiveButton : WpdLiveStageText.StartLiveButton,
                false,
                WpdLiveStageText.ReasonReadingState);
        }

        if (state.Cameras.Any(IsRunning))
        {
            var allowed = PressStatus(state, WpdPress.StopLive);
            var reason = _pressInFlight
                ? WpdLiveStageText.ReasonBusy
                : allowed.Allowed ? string.Empty : AgentReason(allowed);
            return new(WpdPrimaryActionKind.StopLive, stopText, allowed.Allowed && !_pressInFlight, reason);
        }

        var startText = _hasBeenLive ? WpdLiveStageText.ResumeLiveButton : WpdLiveStageText.StartLiveButton;
        var start = PressStatus(state, WpdPress.StartLive);
        string startReason;
        if (_pressInFlight)
        {
            startReason = WpdLiveStageText.ReasonBusy;
        }
        else if (!_externalLiveView.Allowed)
        {
            startReason = _externalLiveView.DisabledReason;
        }
        else
        {
            startReason = start.Allowed ? string.Empty : AgentReason(start);
        }

        return new(WpdPrimaryActionKind.StartLive, startText, startReason.Length == 0, startReason);
    }

    private static WpdPressStatus PressStatus(WpdStateResult state, WpdPress press) =>
        state.Presses.FirstOrDefault(item => item.Press == press)
        ?? new WpdPressStatus { Press = press, Allowed = false, Reason = WpdLiveStageText.ReasonNotAllowedByAgent };

    private static string AgentReason(WpdPressStatus status) =>
        status.Reason.Length > 0 ? status.Reason : WpdLiveStageText.ReasonNotAllowedByAgent;

    // ---- Phase and alert --------------------------------------------------------------------------

    private WpdLiveStagePhase ComputePhase()
    {
        if (_link == AgentLink.Closed)
        {
            return WpdLiveStagePhase.Closed;
        }

        if (_closing)
        {
            return WpdLiveStagePhase.Closing;
        }

        switch (_link)
        {
            case AgentLink.NotStarted:
                return WpdLiveStagePhase.NotStarted;
            case AgentLink.Starting:
                return WpdLiveStagePhase.StartingAgent;
            case AgentLink.Unavailable:
                return WpdLiveStagePhase.AgentUnavailable;
            case AgentLink.Exited:
                return WpdLiveStagePhase.AgentExited;
            case AgentLink.Blocked:
                return WpdLiveStagePhase.AgentBlocked;
        }

        if (_distrusted)
        {
            return WpdLiveStagePhase.Distrusted;
        }

        if (_lostContact)
        {
            return WpdLiveStagePhase.LostContact;
        }

        if (_lastState is not { } state)
        {
            return WpdLiveStagePhase.ReadingState;
        }

        if (state.Cameras.Any(camera => camera.State == WpdCameraState.Stopping))
        {
            return WpdLiveStagePhase.Stopping;
        }

        if (state.Cameras.Any(camera => camera.State == WpdCameraState.Starting))
        {
            return WpdLiveStagePhase.StartingLive;
        }

        if (state.Cameras.Any(camera => camera.State == WpdCameraState.Live))
        {
            return WpdLiveStagePhase.Live;
        }

        return state.Cameras.Any(camera => camera.State == WpdCameraState.Failed)
            ? WpdLiveStagePhase.CameraFailed
            : WpdLiveStagePhase.Stopped;
    }

    private (string Text, string Kind) ComputeAlert()
    {
        if (_closeBlockedText.Length > 0)
        {
            return (_closeBlockedText, "block");
        }

        if (_unexpectedText.Length > 0)
        {
            return (_unexpectedText, "caution");
        }

        switch (ComputePhase())
        {
            case WpdLiveStagePhase.Distrusted:
                return (_distrustAlert, "block");
            case WpdLiveStagePhase.LostContact:
                return (WpdLiveStageText.AlertLostContact, "block");
            case WpdLiveStagePhase.AgentUnavailable:
            case WpdLiveStagePhase.AgentExited:
            case WpdLiveStagePhase.AgentBlocked:
                return (_agentMessage.Length > 0 ? _agentMessage : WpdLiveStageText.AlertAgentGone, "block");
        }

        var failed = Panes
            .Where(pane => pane.State == WpdLivePaneState.Failed && pane.DetailText.Length > 0)
            .Select(pane => $"{pane.Alias}: {pane.DetailText}")
            .ToArray();
        return failed.Length == 0 ? (string.Empty, "caution") : (string.Join(" ／ ", failed), "caution");
    }

    // ---- Closing ----------------------------------------------------------------------------------

    /// <summary>
    /// Stops polling and ends the live view and the Agent for good (the window is closing). When a press was
    /// sent, the lifecycle asks the Agent to stop and waits; it never kills such an Agent. An unfinished
    /// shutdown is returned as it is: the caller keeps the window open and says why, and calling this again
    /// is a new attempt.
    /// </summary>
    public async Task<WpdAgentShutdownResult> ShutdownAsync(CancellationToken cancellationToken = default)
    {
        if (_link == AgentLink.Closed)
        {
            return new WpdAgentShutdownResult(true, string.Empty);
        }

        _closing = true;
        _closeBlockedText = string.Empty;
        StopLoop();
        try
        {
            _lifetime.Cancel();
        }
        catch (ObjectDisposedException)
        {
            // Already cancelled by an earlier attempt.
        }

        RaiseAll();
        var completed = false;
        await _io.WaitAsync(cancellationToken).ConfigureAwait(true);
        try
        {
            CloseAllPanes(WpdLivePaneState.Closed);
            WpdAgentShutdownResult result;
            try
            {
                result = await _host.ShutdownAsync(cancellationToken).ConfigureAwait(true);
            }
            catch (OperationCanceledException)
            {
                _closeBlockedText = WpdLiveStageText.AlertCloseNotConfirmed;
                throw;
            }

            if (result.Completed)
            {
                completed = true;
                _link = AgentLink.Closed;
                _client = null;
                _lastState = null;

                // The Agent answered that it stopped and closed: this is a stop that was confirmed, unlike the
                // display-only close above.
                CloseAllPanes(WpdLivePaneState.Stopped);
                return result;
            }

            _closeBlockedText = result.Message.Length > 0 ? result.Message : WpdLiveStageText.AlertCloseNotConfirmed;
            return result;
        }
        finally
        {
            if (!completed)
            {
                // Not closed: the window stays open, so polling is allowed again. The old token is spent.
                _closing = false;
                _lifetime.Dispose();
                _lifetime = new CancellationTokenSource();
                if (_link == AgentLink.Running && !_distrusted && !_lostContact)
                {
                    StartLoop();
                }
            }

            _io.Release();
            RaiseAll();
        }
    }

    // ---- Helpers ----------------------------------------------------------------------------------

    private WpdLivePaneViewModel? Pane(string alias) =>
        Panes.FirstOrDefault(pane => string.Equals(pane.Alias, alias, StringComparison.Ordinal));

    private void CloseAllPanes(WpdLivePaneState state)
    {
        foreach (var pane in Panes)
        {
            pane.Close(state);
        }
    }

    private static bool IsRunning(WpdCameraStatus camera) =>
        camera.State is WpdCameraState.Starting or WpdCameraState.Live or WpdCameraState.Stopping;

    // A transport failure, a timeout or a pipe that closed early: the Agent said nothing wrong. A cancel by the
    // caller's own token is not one.
    private static bool IsTransportFailureType(Exception exception, CancellationToken token) =>
        exception switch
        {
            OperationCanceledException => false,
            TimeoutException or IOException or InvalidOperationException => !token.IsCancellationRequested,
            _ => false,
        };

    // A failure of that kind from a client that has already broken the agreement is not a plain lost answer: the
    // Agent is distrusted instead of being counted towards a lost contact.
    private static bool IsTransportFailure(IWpdCameraAgentClient client, Exception exception, CancellationToken token) =>
        !client.IsDistrusted && IsTransportFailureType(exception, token);

    private static bool IsDistrustedTransportFailure(IWpdCameraAgentClient client, Exception exception, CancellationToken token) =>
        client.IsDistrusted && IsTransportFailureType(exception, token);

    private void RaiseAll()
    {
        OnPropertyChanged(nameof(HeadingText));
        OnPropertyChanged(nameof(Phase));
        OnPropertyChanged(nameof(PrimaryActionText));
        OnPropertyChanged(nameof(CanUsePrimaryAction));
        OnPropertyChanged(nameof(PrimaryActionDisabledReason));
        OnPropertyChanged(nameof(IsPrimaryActionReasonVisible));
        OnPropertyChanged(nameof(PrimaryActionAutomationName));
        OnPropertyChanged(nameof(StatusText));
        OnPropertyChanged(nameof(AlertText));
        OnPropertyChanged(nameof(IsAlertVisible));
        OnPropertyChanged(nameof(AlertKind));
        _primaryCommand.NotifyCanExecuteChanged();
    }

    private static ImageSource? DecodeWithWpf(byte[] bytes)
    {
        try
        {
            var image = new BitmapImage();
            image.BeginInit();
            image.CacheOption = BitmapCacheOption.OnLoad;
            image.StreamSource = new MemoryStream(bytes, writable: false);
            image.EndInit();
            image.Freeze();
            return image;
        }
        catch (Exception exception) when (
            exception is NotSupportedException or ArgumentException or IOException or FormatException or
                InvalidOperationException)
        {
            return null;
        }
    }
}
