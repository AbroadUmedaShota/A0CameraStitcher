using System.Collections.ObjectModel;
using System.IO;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>Every word the joined video stage shows that is the screen's own. The Agent's sentences are shown as they are.</summary>
public static class WpdCompositeStageText
{
    public const string Heading = "つないだ映像";

    public const string PermanentNote =
        "つないだ映像は確認用です。保存せず、撮影にも使いません。この映像はまだ確かめていません";

    public const string PicturePlaceholderNoPicture = "つないだ映像は、ライブを始めると出ます";
    public const string PicturePlaceholderWaiting = "つないだ映像を待っています";
    public const string PicturePlaceholderClosed = "表示を閉じました。カメラが止まったかは確かめていません";

    public const string StepAccepted = "位置を動かす操作を受け付けました";
    public const string StepNotSent = "この操作は送りませんでした。画面の状態を確かめてください";

    /// <summary>Shown when the start of the live view is refused because the camera program can take no more presses.</summary>
    public const string PressTableFull = "アプリを開き直してください";

    /// <summary>Shown when a stop whose answer never came is followed by a stop that is not accepted: the first one may have worked.</summary>
    public const string StopMayHaveWorked = "止める操作は、前の操作で効いたかもしれません。状態を読み直して確かめます";

    /// <summary>Shown in the place of the level lines while there is no state of the camera program that could be read.</summary>
    public const string LevelNotShown = "いまは出していません（カメラ用のプログラムの状態を読めた時に出します）";

    /// <summary>The reason the hand steps are off while the cameras are shown one by one.</summary>
    public const string StepOffPerCameraView = "カメラごとの表示の間は、位置は動かせません。つないだ映像に切り替えてください";

    /// <summary>The reason the hand steps are off while the camera program has ended or cannot be reached and no button is pending.</summary>
    public const string StepOffAgentEnded = "カメラ用のプログラムが動いていないため、位置は動かせません";

    public const string ViewJoinedText = "つないだ映像";
    public const string ViewPerCameraText = "カメラごと";
    public const string ViewModeAutomationName = "表示の切り替え";
}

/// <summary>How the live view is shown. The person picks it; nothing switches it by itself.</summary>
public enum WpdCompositeViewMode
{
    /// <summary>The joined video the camera program draws (the default at every start).</summary>
    Joined,

    /// <summary>Each registered camera's own picture, side by side.</summary>
    PerCamera,
}

/// <summary>One choice of the view switch.</summary>
public sealed record WpdCompositeViewOption(WpdCompositeViewMode Mode, string Text);

/// <summary>
/// The live stage of the WPD route at stage 2 (Issue #351): the joined video of the two cameras, the band the Agent
/// writes under it, the six hand steps, and the level lines. It is the stage 1 stage's counterpart for an Agent that speaks the
/// stage 2 agreement, and the screen's only way to reach one.
/// </summary>
/// <remarks>
/// <para>
/// The Agent's state is the only authority. This object reads it (state, then the joined picture while the cameras run),
/// maps it once to the display types (<see cref="LiveCompositeStatusFromWpdV2.TryToStatus"/> is called in one place) and
/// sends a press only when a person presses a button. Nothing is sent again, nothing starts by itself, and an Agent that
/// speaks another version is stopped at, never answered in the stage 1 agreement.
/// </para>
/// <para>
/// The Agent's sentences (the band, the level lines, the words for the movable cameras, the reason a press is not
/// allowed) are shown as they came. A state that cannot be read is treated as an Agent that is not trusted any more:
/// the display is closed, polling stops, one stop is sent when a press had reached the Agent, and the fixed words for
/// "not trusted" are shown instead of any word of the Agent.
/// </para>
/// <para>
/// While the Agent is not trusted, contact is lost, or an answer did not come, no word and no picture of the Agent stays on
/// the screen (the band, the level lines, the words for the movable cameras, the failure sentence of a camera, the
/// pictures). Only the screen's own fixed words are shown. The band and the level lines come back only from a state that
/// was read after that.
/// </para>
/// <para>
/// The view is the joined video (the default) or each camera's own picture, whichever the person picked. Only the picture
/// of the view that is shown is asked for. Picking a view sends no press, is kept nowhere and never changes by itself.
/// </para>
/// <para>
/// A new Agent is a new client and a clean screen: the status, the table of hand steps and the picture of the old one are
/// dropped when the generation of the Agent's life changes.
/// </para>
/// </remarks>
public sealed class WpdCompositeStageViewModel : ObservableObject
{
    private enum AgentLink
    {
        NotStarted,
        Starting,
        Running,
        Unavailable,
        Exited,
        Blocked,
        VersionMismatch,
        Closed,
    }

    private readonly WpdCameraAgentLifecycleV2 _host;
    private readonly WpdLiveStageOptions _options;
    private readonly Func<TimeSpan, CancellationToken, Task> _delay;
    private readonly Func<byte[], ImageSource?> _decode;
    private readonly SemaphoreSlim _io = new(1, 1);
    private readonly AsyncRelayCommand _primaryCommand;
    private readonly AsyncRelayCommand<string> _stepCommand;

    private CancellationTokenSource _lifetime = new();
    private IWpdCameraAgentClientV2? _client;
    private long _generation = -1;
    private AgentLink _link = AgentLink.NotStarted;
    private string _agentMessage = string.Empty;
    private WpdV2StateResult? _lastState;
    private LiveCompositeStatus? _status;
    private LiveHandStepTable? _table;
    private LiveCompositePicture? _picture;
    private ImageSource? _pictureImage;
    private WpdCompositeViewMode _viewMode = WpdCompositeViewMode.Joined;
    private readonly Dictionary<string, int> _askedFrameCount = new(StringComparer.Ordinal);
    private bool _initialized;
    private bool _hasBeenLive;
    private bool _pressInFlight;
    private bool _distrusted;
    private string _distrustAlert = string.Empty;
    private bool _distrustStopSent;
    private bool _lostContact;
    private bool _stopAnswerMissing;
    private bool _closing;
    private int _consecutiveFailures;
    private string _actionText = string.Empty;
    private string _closeBlockedText = string.Empty;
    private string _unexpectedText = string.Empty;
    private OperatorActionAvailability? _screen;
    private string _selectedMovableAlias = string.Empty;
    private LiveHandStepSize _selectedStepSize = LiveHandStepSize.Coarse;
    private long _loopId;

    internal WpdCompositeStageViewModel(WpdCameraAgentLifecycleV2 host, WpdLiveStageOptions? options = null)
    {
        _host = host ?? throw new ArgumentNullException(nameof(host));
        _options = options ?? new WpdLiveStageOptions();
        if (_options.MaxConsecutiveFailures < 1)
        {
            throw new ArgumentOutOfRangeException(nameof(options), "The failure limit must be at least 1.");
        }

        _delay = _options.Delay ?? ((span, token) => Task.Delay(span, token));
        _decode = _options.FrameDecoder ?? new Func<byte[], ImageSource?>(DecodeWithWpf);
        _primaryCommand = new AsyncRelayCommand(ExecutePrimaryAsync, () => ComputePrimary().Allowed, OnUnexpectedFailure);
        _stepCommand = new AsyncRelayCommand<string>(
            ExecuteStepAsync, parameter => ParseDirection(parameter) is not null && ComputePositionStep().Allowed, OnUnexpectedFailure);
    }

    /// <summary>
    /// The Agent's standard error lines (sanitized, bounded, memory only) and the app's own answer-time lines, for the
    /// technical information dialog. Never shown on the stage itself.
    /// </summary>
    internal string DiagnosticText => _host.DiagnosticText;

    /// <summary>True when this stage's Agent life starts a real process; false for a life whose launcher a test supplies.</summary>
    internal bool StartsRealAgent => _host.StartsRealAgent;

    /// <summary>Raised when what the joined video controls show changed (the status, the table, the decision for the hand steps).</summary>
    public event EventHandler? JoinedViewChanged;

    // ---- What the screen shows --------------------------------------------------------------------

    public string HeadingText => _viewMode == WpdCompositeViewMode.PerCamera ? WpdLiveStageText.Heading : WpdCompositeStageText.Heading;

    public string PermanentNoteText =>
        _viewMode == WpdCompositeViewMode.PerCamera ? WpdLiveStageText.PermanentNote : WpdCompositeStageText.PermanentNote;

    private static readonly IReadOnlyList<WpdCompositeViewOption> ViewOptions =
    [
        new(WpdCompositeViewMode.Joined, WpdCompositeStageText.ViewJoinedText),
        new(WpdCompositeViewMode.PerCamera, WpdCompositeStageText.ViewPerCameraText),
    ];

    /// <summary>The two choices of the view switch, the joined video first.</summary>
    public IReadOnlyList<WpdCompositeViewOption> ViewModeOptions => ViewOptions;

    public string ViewModeAutomationName => WpdCompositeStageText.ViewModeAutomationName;

    /// <summary>
    /// The view the person picked. The joined video at every start. Picking sends no press and writes nothing, and the view
    /// never changes by itself (not when the joined video cannot be drawn, not when an Agent ends).
    /// </summary>
    public WpdCompositeViewMode SelectedViewMode
    {
        get => _viewMode;
        set
        {
            if (!Enum.IsDefined(value) || value == _viewMode)
            {
                OnPropertyChanged();
                return;
            }

            _viewMode = value;
            _askedFrameCount.Clear();

            // What the view that is no longer shown held is dropped; the view now shown is filled by the next reading.
            DropPicture();
            if (value == WpdCompositeViewMode.PerCamera && ShownState is { } state)
            {
                ApplyPaneStatuses(state);
            }
            else
            {
                ClosePanes(_distrusted ? WpdLivePaneState.Closed : WpdLivePaneState.NoAgent);
            }

            RaiseAll();
        }
    }

    /// <summary>False while the window is closing or the Agent is closed for good.</summary>
    public bool CanSelectViewMode => !_closing && _link != AgentLink.Closed;

    public bool IsJoinedViewSelected => _viewMode == WpdCompositeViewMode.Joined;

    public bool IsPerCameraViewSelected => _viewMode == WpdCompositeViewMode.PerCamera;

    /// <summary>One pane for each camera the hello listed, in its order. Shown while the cameras are shown one by one.</summary>
    public ObservableCollection<WpdLivePaneViewModel> Panes { get; } = [];

    /// <summary>The band belongs to the joined video: shown only with a status and only in the joined view.</summary>
    public bool IsBandVisible => _status is not null && _viewMode == WpdCompositeViewMode.Joined;

    /// <summary>The fixed sentence in the place of the level lines, shown while there is no status.</summary>
    public string LevelNotShownText => WpdCompositeStageText.LevelNotShown;

    public bool IsLevelNotShownVisible => _status is null;

    /// <summary>The joined picture the Agent drew last, or null when none is on the screen.</summary>
    public ImageSource? PictureImage => _pictureImage;

    public bool HasPicture => _pictureImage is not null;

    public bool IsPicturePlaceholderVisible => _pictureImage is null;

    // Only the screen's own words: nothing of the Agent is shown while the Agent is not trusted or out of contact.
    public string PicturePlaceholderText => _link switch
    {
        AgentLink.Closed => WpdCompositeStageText.PicturePlaceholderClosed,
        AgentLink.Running when _distrusted || _lostContact => WpdCompositeStageText.PicturePlaceholderClosed,
        AgentLink.Running when _lastState is not null && _lastState.Cameras.Any(IsRunning) => WpdCompositeStageText.PicturePlaceholderWaiting,
        _ => WpdCompositeStageText.PicturePlaceholderNoPicture,
    };

    /// <summary>The one button: start the Agent, start or stop the live view, or read the state again.</summary>
    public ICommand PrimaryActionCommand => _primaryCommand;

    /// <summary>One hand step; the parameter is the name of the direction (<see cref="LiveHandStepDirection"/>).</summary>
    public ICommand StepCommand => _stepCommand;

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

    /// <summary>The position serial of the picture that is on the screen, or -1 when there is none.</summary>
    internal int CurrentPictureSerial => _picture?.PlacementSerial ?? -1;

    /// <summary>One hand step, as the button sends it (the direction's name). The same path as the command, awaited by the caller.</summary>
    internal Task StepAsync(string direction) => ExecuteStepAsync(direction);

    /// <summary>The newest status read from the Agent's state. Null until one was read, and null for a state that cannot be read.</summary>
    internal LiveCompositeStatus? Status => _status;

    internal LiveHandStepTable? Table => _table;

    /// <summary>Whether the hand steps can be pressed now, with the reason when not. One decision for the whole screen.</summary>
    public OperatorActionDecision PositionStep => ComputePositionStep();

    public IReadOnlyList<LiveHandStepCamera> MovableCameras => _status?.MovableCameras ?? [];

    public IReadOnlyList<LiveHandStepOption> StepSizes => _table?.Sizes ?? [];

    /// <summary>The alias of the camera to move. One of <see cref="MovableCameras"/>; the first when none was picked.</summary>
    public string SelectedMovableAlias
    {
        get
        {
            var movable = MovableCameras;
            return movable.Any(camera => camera.Alias == _selectedMovableAlias)
                ? _selectedMovableAlias
                : movable.Count > 0 ? movable[0].Alias : string.Empty;
        }
        set
        {
            _selectedMovableAlias = value ?? string.Empty;
            OnPropertyChanged();
        }
    }

    /// <summary>
    /// The size of the next hand step: the picked one while the camera program offers it, and the coarse one when it does not.
    /// </summary>
    public LiveHandStepSize SelectedStepSize
    {
        get => StepSizes.Any(option => option.Size == _selectedStepSize)
            ? _selectedStepSize
            : LiveHandStepSize.Coarse;
        set
        {
            _selectedStepSize = value;
            OnPropertyChanged();
        }
    }

    /// <summary>Progress and results of what the person asked for. A polite live region.</summary>
    public string StatusText
    {
        get
        {
            var phaseText = PhaseText();
            return _actionText.Length == 0 ? phaseText : phaseText.Length == 0 ? _actionText : $"{_actionText}。{phaseText}";
        }
    }

    /// <summary>A condition the person has to act on. An assertive live region.</summary>
    public string AlertText => ComputeAlert().Text;

    public bool IsAlertVisible => ComputeAlert().Text.Length > 0;

    /// <summary>block / caution, resolved to colours in XAML.</summary>
    public string AlertKind => ComputeAlert().Kind;

    /// <summary>Presses sent without a person asking, other than the one stop for an Agent that is not trusted. Zero by construction.</summary>
    public int AutomaticStartCount => 0;

    /// <summary>
    /// Applies the shell's decisions (a person has agreed to exclusive use, nothing else is running). The Agent's own
    /// decision is separate: a press needs both to allow it.
    /// </summary>
    public void ApplyAvailability(OperatorActionAvailability availability)
    {
        ArgumentNullException.ThrowIfNull(availability);
        _screen = availability;
        RaiseAll();
    }

    // ---- Start ------------------------------------------------------------------------------------

    /// <summary>
    /// Starts the Agent once, when the window has opened. The Agent starts closed and nothing goes live: a person starts the
    /// live view with the button. Calling it again does nothing.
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
            WpdAgentStartOutcome<IWpdCameraAgentClientV2> result;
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
                Forget(AgentLink.Unavailable, WpdLiveStageText.AlertStartFailed);
                return;
            }

            if (result.Client is not { } client)
            {
                // An Agent of another version is never talked to in the stage 1 agreement: the start ends here, and
                // starting again would only meet the same Agent.
                Forget(
                    result.Failure == WpdAgentStartFailure.VersionMismatch ? AgentLink.VersionMismatch : AgentLink.Unavailable,
                    result.Message);
                return;
            }

            if (!ReferenceEquals(client, _client))
            {
                if (!Attach(client, _host.Snapshot.Generation))
                {
                    Forget(AgentLink.Unavailable, WpdLiveStageText.AlertNoCameras);
                    return;
                }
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

    private void Forget(AgentLink link, string message)
    {
        DropJoinedView();
        ClosePanes(WpdLivePaneState.NoAgent);
        _client = null;
        _lastState = null;
        _link = link;
        _agentMessage = message;
        StopLoop();
        RaiseAll();
    }

    // A new Agent is a new client, a new table and a clean screen. Nothing of the old one is reused. False when the Agent
    // gave no hello or no camera that this screen could show.
    private bool Attach(IWpdCameraAgentClientV2 client, long generation)
    {
        DropJoinedView();
        _client = client;
        _generation = generation;
        _lastState = null;
        _distrusted = false;
        _distrustAlert = string.Empty;
        _distrustStopSent = false;
        _lostContact = false;
        _stopAnswerMissing = false;
        _consecutiveFailures = 0;
        _pressInFlight = false;
        _unexpectedText = string.Empty;
        if (client.AcceptedHello is not { } hello || hello.Cameras.Count == 0)
        {
            return false;
        }

        try
        {
            _table = LiveCompositeStatusFromWpdV2.ToHandStepTable(hello);
        }
        catch (ArgumentException)
        {
            _table = null;
            return false;
        }

        // One pane for each camera the hello listed, in its order: the cameras are never a fixed pair.
        Panes.Clear();
        foreach (var alias in hello.Cameras)
        {
            Panes.Add(new WpdLivePaneViewModel(alias, _options.UtcNow));
        }

        return true;
    }

    private void DropJoinedView()
    {
        _status = null;
        _table = null;
        _picture = null;
        _pictureImage = null;
        _askedFrameCount.Clear();
    }

    private WpdLivePaneViewModel? Pane(string alias) =>
        Panes.FirstOrDefault(pane => string.Equals(pane.Alias, alias, StringComparison.Ordinal));

    private void ClosePanes(WpdLivePaneState state)
    {
        foreach (var pane in Panes)
        {
            pane.Close(state);
        }
    }

    private void ApplyPaneStatuses(WpdV2StateResult state)
    {
        foreach (var status in state.Cameras)
        {
            Pane(status.Alias)?.ApplyStatus(status);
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

    private async Task RunLoopAsync(long loopId, IWpdCameraAgentClientV2 client, CancellationToken token)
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

    /// <summary>Reads the state once, and the joined picture while the cameras run. Used by the loop and by tests.</summary>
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

        WpdCameraAgentReply<WpdV2StateResult> reply;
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

        if (!TryApplyState(client, state))
        {
            // A state that cannot be read is not read at all: the Agent is treated as one that is not trusted any more.
            await DistrustAsync(WpdLiveStageText.AlertDistrustedAgreement, token).ConfigureAwait(true);
            return;
        }

        // The run of failed readings ends only when the picture of this same reading came through too. Only the picture of
        // the view that is shown is asked for.
        var pictureCame = _viewMode == WpdCompositeViewMode.PerCamera
            ? await FetchFramesAsync(client, state, token).ConfigureAwait(true)
            : await FetchPictureAsync(client, state, token).ConfigureAwait(true);
        if (pictureCame)
        {
            _consecutiveFailures = 0;
        }

        RaiseAll();
    }

    // False when the Agent is gone or was replaced: the screen then shows no picture.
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
        DropJoinedView();
        ClosePanes(WpdLivePaneState.NoAgent);
        StopLoop();
        RaiseAll();
    }

    // The one place a state becomes a status. The hello it is read with is the one the Agent's own client holds. False when the
    // state cannot be read: nothing of it is kept.
    private bool TryApplyState(IWpdCameraAgentClientV2 client, WpdV2StateResult state)
    {
        if (client.AcceptedHello is not { } hello || !LiveCompositeStatusFromWpdV2.TryToStatus(hello, state, out var status))
        {
            return false;
        }

        _lastState = state;
        _status = status;
        if (state.Cameras.Any(IsRunning))
        {
            _hasBeenLive = true;
        }
        else
        {
            // No camera runs: the picture of the live view that ended is not shown any more.
            DropPicture();
        }

        if (_viewMode == WpdCompositeViewMode.PerCamera)
        {
            ApplyPaneStatuses(state);
        }

        return true;
    }

    // True when the picture that was asked for came through, or none was asked for. False after a failure was recorded or the
    // Agent was distrusted.
    private async Task<bool> FetchPictureAsync(IWpdCameraAgentClientV2 client, WpdV2StateResult state, CancellationToken token)
    {
        if (!state.Cameras.Any(camera => camera.State == WpdCameraState.Live) ||
            state.Composite.Status == WpdV2CompositeStatus.Unavailable ||
            state.Composite.FrameNumber == 0)
        {
            return true;
        }

        WpdCameraAgentReply<WpdV2CompositeFrameResult> reply;
        try
        {
            reply = await client.GetCompositeFrameAsync(token).ConfigureAwait(true);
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

        if (_viewMode != WpdCompositeViewMode.Joined)
        {
            // The person picked the other view while the answer was on its way: this picture is not shown.
            return true;
        }

        if (reply.Value is not { } frame)
        {
            // No picture yet is an answer too, not a failure: the screen keeps what it had.
            return true;
        }

        if (_picture is { } shown && shown.FrameNumber == frame.FrameNumber && shown.PlacementSerial == frame.PlacementSerial)
        {
            return true;
        }

        // The size the JPEG names is read from its header and compared before any decoder sees it.
        if (!WpdLiveFrameCheck.TryReadJpegSize(frame.Jpeg, out var width, out var height) || width != frame.Width || height != frame.Height)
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

        _picture = LiveCompositeStatusFromWpdV2.ToPicture(frame);
        _pictureImage = image;
        return true;
    }

    // The cameras shown one by one: for each camera that is live and whose frame count moved, its own picture is asked for, and
    // only that (the joined picture is not asked for). True when every picture that was asked for came through, or none was
    // asked for. False after a failure was recorded or the Agent was distrusted.
    private async Task<bool> FetchFramesAsync(IWpdCameraAgentClientV2 client, WpdV2StateResult state, CancellationToken token)
    {
        foreach (var status in state.Cameras)
        {
            if (status.State != WpdCameraState.Live || status.FrameCount == 0 || Pane(status.Alias) is not { } pane)
            {
                continue;
            }

            if (pane.IsImageVisible && _askedFrameCount.TryGetValue(status.Alias, out var asked) && asked == status.FrameCount)
            {
                // The frame count did not move, so the picture on the screen is the newest one.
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

            if (_viewMode != WpdCompositeViewMode.PerCamera)
            {
                // The person picked the other view while the answer was on its way: this picture is not shown.
                return true;
            }

            if (reply.Value is not { } frame)
            {
                if (reply.Refusal?.ResultCode != WpdCameraAgentProtocolV2.RefusalCodes.FrameUnavailable)
                {
                    RecordFailure();
                    return false;
                }

                // No frame yet is an answer too, not a failure.
                continue;
            }

            if (frame.FrameNumber == pane.LastFrameNumber)
            {
                _askedFrameCount[status.Alias] = status.FrameCount;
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
            _askedFrameCount[status.Alias] = status.FrameCount;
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

    // The longest time the screen goes without an answer before it says contact is lost: the failure limit times the wait for
    // one request and the pause between readings. By the defaults in the code, 5 x (5 s + 100 ms) = 25.5 s
    // (WpdLiveStageOptions.MaxConsecutiveFailures, the client's default request timeout, WpdLiveStageOptions.ActivePollInterval).
    // These are the defaults as written, not measured values.
    private void RecordFailure()
    {
        _consecutiveFailures++;

        // An answer that did not come is not read as live: no word and no picture of the Agent stays until it answers
        // again. The table of hand steps is the hello's and stays; a later state brings the status back.
        _status = null;
        DropPicture();

        // The panes hold the camera program's words too (the failure sentence of a camera): they are closed with the rest, in the
        // screen's fixed words, until a state is read again. Dropping the pictures alone would leave those sentences on the screen.
        ClosePanes(WpdLivePaneState.NoAgent);
        if (_consecutiveFailures >= _options.MaxConsecutiveFailures)
        {
            _lostContact = true;
            _actionText = string.Empty;
            _lastState = null;
            StopLoop();
        }

        RaiseAll();
    }

    // The joined picture is not shown, and no camera's own picture is shown as live until the Agent answers again.
    private void DropPicture()
    {
        _picture = null;
        _pictureImage = null;
        foreach (var pane in Panes)
        {
            pane.MarkUnconfirmed();
        }

        _askedFrameCount.Clear();
    }

    // The Agent is not trusted any more: close what is shown, stop polling, and send one stop. Nothing is started.
    private async Task DistrustAsync(string alert, CancellationToken token)
    {
        _distrusted = true;
        _distrustAlert = alert;
        _actionText = string.Empty;

        // Nothing the Agent said stays on the screen, and the Agent's state is not used for any decision from now on.
        _status = null;
        _table = null;
        _lastState = null;
        DropPicture();
        ClosePanes(WpdLivePaneState.Closed);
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
            _ = await _client.PressAsync(WpdV2Press.StopLive, token).ConfigureAwait(true);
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
                await PressAsync(WpdPrimaryActionKind.StartLive, WpdV2Press.StartLive, token).ConfigureAwait(true);
                break;
            case WpdPrimaryActionKind.StopLive:
                await PressAsync(WpdPrimaryActionKind.StopLive, WpdV2Press.StopLive, token).ConfigureAwait(true);
                break;
            case WpdPrimaryActionKind.ReadAgain:
                await ReadAgainAsync(token).ConfigureAwait(true);
                break;
        }
    }

    private async Task PressAsync(WpdPrimaryActionKind kind, WpdV2Press press, CancellationToken token)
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
            if (press == WpdV2Press.StartLive)
            {
                // Counted when it is sent: an answer that never comes may still have started the live view.
                _hasBeenLive = true;
            }
            else
            {
                // Until the answer comes, the last picture is not shown as live.
                DropPicture();
            }

            RaiseAll();
            try
            {
                var reply = await client.PressAsync(press, token).ConfigureAwait(true);
                _actionText = reply.Value is not null
                    ? (press == WpdV2Press.StartLive ? WpdLiveStageText.StartAccepted : WpdLiveStageText.StopAccepted)
                    : RefusalText(press, reply.Refusal?.ResultCode);
                _stopAnswerMissing = false;
            }
            catch (Exception exception) when (
                exception is HardwareProtocolViolationException || IsDistrustedTransportFailure(client, exception, token))
            {
                _pressInFlight = false;
                await DistrustAsync(WpdLiveStageText.AlertDistrustedAgreement, token).ConfigureAwait(true);
                return;
            }
            catch (Exception exception) when (IsTransportFailure(client, exception, token))
            {
                // The press may or may not have arrived. It is not sent again; the state tells.
                _actionText = WpdLiveStageText.PressNotAnswered;
                _stopAnswerMissing = press == WpdV2Press.StopLive;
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

    // The words for a press the Agent did not accept. A stop whose answer never came may have worked, so a later stop that
    // is not allowed is read that way and not as a plain refusal; the state read that follows every press tells which it was.
    private string RefusalText(WpdV2Press press, string? resultCode)
    {
        if (press == WpdV2Press.StartLive &&
            string.Equals(resultCode, WpdCameraAgentProtocolV2.RefusalCodes.PressIdTableFull, StringComparison.Ordinal))
        {
            return WpdCompositeStageText.PressTableFull;
        }

        if (press == WpdV2Press.StopLive && _stopAnswerMissing &&
            string.Equals(resultCode, WpdCameraAgentProtocolV2.RefusalCodes.PressNotAllowed, StringComparison.Ordinal))
        {
            return WpdCompositeStageText.StopMayHaveWorked;
        }

        return WpdLiveStageText.PressRefused;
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

    // ---- A hand step ------------------------------------------------------------------------------

    // The six names the buttons carry, and nothing else: a number or a list of names is not a direction.
    private static readonly (string Name, LiveHandStepDirection Direction)[] DirectionNames =
    [
        ("Left", LiveHandStepDirection.Left),
        ("Right", LiveHandStepDirection.Right),
        ("Up", LiveHandStepDirection.Up),
        ("Down", LiveHandStepDirection.Down),
        ("RotateCcw", LiveHandStepDirection.RotateCcw),
        ("RotateCw", LiveHandStepDirection.RotateCw),
    ];

    private static LiveHandStepDirection? ParseDirection(string? name)
    {
        foreach (var entry in DirectionNames)
        {
            if (string.Equals(entry.Name, name, StringComparison.Ordinal))
            {
                return entry.Direction;
            }
        }

        return null;
    }

    // One hand step, only when a person presses its button. The request is made from what the screen holds (the status,
    // the table and the picture that is on the screen); a step the screen cannot make is not sent. Every call that reaches
    // the Agent is awaited inside a try, so a failure of any kind ends here and never reaches the window.
    private async Task ExecuteStepAsync(string parameter)
    {
        if (ParseDirection(parameter) is not { } direction)
        {
            return;
        }

        var token = _lifetime.Token;

        // The picture the person was looking at when the button was pressed. A reading that replaces it while this waits for
        // its turn does not change which picture the step is for: the Agent judges whether it is still the newest.
        var seenPicture = _picture;
        await _io.WaitAsync(token).ConfigureAwait(true);
        try
        {
            // The state may have moved while this waited for its turn. What is pressed is what the button showed.
            if (!ComputePositionStep().Allowed ||
                _client is not { } client || _status is not { } status || _table is not { } table || seenPicture is not { } picture)
            {
                return;
            }

            LiveHandStepRequest request;
            try
            {
                request = LiveHandStepRequest.Create(table, status, SelectedMovableAlias, direction, SelectedStepSize, picture);
            }
            catch (ArgumentException)
            {
                _actionText = WpdCompositeStageText.StepNotSent;
                return;
            }

            var arguments = LiveCompositeStatusFromWpdV2.ToStepArguments(request);
            _pressInFlight = true;
            _actionText = string.Empty;
            _unexpectedText = string.Empty;
            RaiseAll();
            try
            {
                var reply = await client.StepPositionAsync(
                    arguments.CameraAlias, arguments.Direction, arguments.Size, arguments.SeenSerial, token).ConfigureAwait(true);
                _actionText = reply.Value is not null ? WpdCompositeStageText.StepAccepted : WpdLiveStageText.PressRefused;
            }
            catch (Exception exception) when (
                exception is HardwareProtocolViolationException || IsDistrustedTransportFailure(client, exception, token))
            {
                // The checks before a request is written refused it, or the answer broke the agreement. Only an Agent
                // that is distrusted (the answer broke it) closes the display; a step that was not written does not.
                _pressInFlight = false;
                if (client.IsDistrusted)
                {
                    await DistrustAsync(WpdLiveStageText.AlertDistrustedAgreement, token).ConfigureAwait(true);
                    return;
                }

                _actionText = WpdCompositeStageText.StepNotSent;
            }
            catch (Exception exception) when (IsTransportFailureType(exception, token))
            {
                // The step may or may not have arrived. It is not sent again; the state tells.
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

    private void OnUnexpectedFailure(Exception exception)
    {
        if (exception is OperationCanceledException)
        {
            return;
        }

        _pressInFlight = false;
        EnterUnexpectedFailure();
    }

    // Something nobody foresaw went wrong. What is on screen can no longer be trusted: the picture is closed and the one
    // button offers a new reading of the state. Nothing is sent by itself.
    private void EnterUnexpectedFailure()
    {
        _unexpectedText = WpdLiveStageText.UnexpectedFailure;
        _actionText = string.Empty;
        if (_link == AgentLink.Running && !_distrusted)
        {
            _lostContact = true;
            _unexpectedText = WpdLiveStageText.UnexpectedFailureReadAgain;
            _status = null;
            _lastState = null;
            DropPicture();
            ClosePanes(WpdLivePaneState.NoAgent);
        }

        StopLoop();
        RaiseAll();
    }

    // ---- What may be pressed ----------------------------------------------------------------------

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
            case AgentLink.VersionMismatch:
                return new(WpdPrimaryActionKind.None, WpdLiveStageText.StartLiveButton, false, _agentMessage);
            case AgentLink.Unavailable:
            case AgentLink.Exited:
                return new(
                    WpdPrimaryActionKind.StartAgent,
                    WpdLiveStageText.RestartAgentButton,
                    !_pressInFlight,
                    _pressInFlight ? WpdLiveStageText.ReasonBusy : string.Empty);
            case AgentLink.Blocked:
                return new(WpdPrimaryActionKind.None, WpdLiveStageText.RestartAgentButton, false, _agentMessage);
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

        // The button is decided only from a state that was read and is still the newest one: with no state (not read yet, or
        // an answer did not come) it says the state is being read.
        if (ShownState is not { } state)
        {
            return new(
                WpdPrimaryActionKind.None,
                _hasBeenLive ? WpdLiveStageText.ResumeLiveButton : WpdLiveStageText.StartLiveButton,
                false,
                WpdLiveStageText.ReasonReadingState);
        }

        if (state.Cameras.Any(IsRunning))
        {
            var allowed = PressStatus(state, WpdV2Press.StopLive);
            var reason = _pressInFlight
                ? WpdLiveStageText.ReasonBusy
                : allowed.Allowed ? string.Empty : allowed.Reason;
            return new(WpdPrimaryActionKind.StopLive, stopText, allowed.Allowed && !_pressInFlight, reason);
        }

        var start = PressStatus(state, WpdV2Press.StartLive);

        // After a failure the camera program keeps the failed camera on the screen until a stop is pressed (the stop is the
        // acknowledgement), and it starts nothing before that. No camera runs then, but the program allows a stop and not a start:
        // the one button offers the stop, with the program's own sentence beside it (it tells the person to press stop). Without
        // this the button would read "resume", could not be pressed, and no other button could clear the failure.
        if (!start.Allowed && PressStatus(state, WpdV2Press.StopLive).Allowed)
        {
            return new(WpdPrimaryActionKind.StopLive, stopText, !_pressInFlight, _pressInFlight ? WpdLiveStageText.ReasonBusy : start.Reason);
        }

        var startText = _hasBeenLive ? WpdLiveStageText.ResumeLiveButton : WpdLiveStageText.StartLiveButton;
        string startReason;
        if (_pressInFlight)
        {
            startReason = WpdLiveStageText.ReasonBusy;
        }
        else if (_screen is null)
        {
            startReason = WpdLiveStageText.ReasonAwaitingShell;
        }
        else if (!_screen.LiveView.Allowed)
        {
            startReason = _screen.LiveView.DisabledReason;
        }
        else
        {
            startReason = start.Allowed ? string.Empty : start.Reason;
        }

        return new(WpdPrimaryActionKind.StartLive, startText, startReason.Length == 0, startReason);
    }

    // The state the screen decides from and shows: the one that was read and not given up since. Not while the Agent is not trusted,
    // contact is lost or an answer did not come (the status is gone then), whatever was read before.
    private WpdV2StateResult? ShownState => _status is null ? null : _lastState;

    // A press the state does not list is not allowed. The words for it are the screen's own: a state the codec read never
    // lacks a press, and one that is not allowed carries the Agent's reason.
    private static WpdV2PressStatus PressStatus(WpdV2StateResult state, WpdV2Press press) =>
        state.Presses.FirstOrDefault(item => item.Press == press)
        ?? new WpdV2PressStatus { Press = press, Allowed = false, Reason = WpdLiveStageText.ReasonDistrusted };

    // The one decision for the six hand steps: the Agent's permission, the screen's, the stage 2 Agent and a picture on
    // the screen, in the order the rule gives (EvaluatePositionStep). A state that was not read yet and a state that cannot
    // be read are told apart: the first says the state is being read, the second says the answer is not trusted.
    private OperatorActionDecision ComputePositionStep()
    {
        if (_closing)
        {
            return OperatorActionDecision.Block(WpdLiveStageText.ReasonClosing);
        }

        if (_link != AgentLink.Running)
        {
            var primaryReason = ComputePrimary().Reason;
            if (primaryReason.Length > 0)
            {
                return OperatorActionDecision.Block(primaryReason);
            }

            // An Agent that ended or cannot be reached has no reason on the button when the button can restart it.
            return OperatorActionDecision.Block(
                _link is AgentLink.Unavailable or AgentLink.Exited ? WpdCompositeStageText.StepOffAgentEnded : WpdLiveStageText.ReasonStarting);
        }

        if (_distrusted)
        {
            return LiveCompositeStatusFromWpdV2.NotTrustedDecision();
        }

        if (_lostContact)
        {
            return OperatorActionDecision.Block(WpdLiveStageText.AlertLostContact);
        }

        if (_status is null || _table is null)
        {
            return OperatorActionDecision.Block(WpdLiveStageText.ReasonReadingState);
        }

        if (_viewMode == WpdCompositeViewMode.PerCamera)
        {
            return OperatorActionDecision.Block(WpdCompositeStageText.StepOffPerCameraView);
        }

        if (_screen is null)
        {
            return OperatorActionDecision.Block(WpdLiveStageText.ReasonAwaitingShell);
        }

        if (_pressInFlight)
        {
            return OperatorActionDecision.Block(WpdLiveStageText.ReasonBusy);
        }

        return OperatorReadinessEvaluator.EvaluatePositionStep(_screen, _status, _picture);
    }

    // ---- Phase and alert --------------------------------------------------------------------------

    private string PhaseText()
    {
        if (_link == AgentLink.Closed)
        {
            return WpdLiveStageText.StatusClosed;
        }

        if (_closing)
        {
            return WpdLiveStageText.StatusClosing;
        }

        switch (_link)
        {
            case AgentLink.NotStarted:
                return WpdLiveStageText.StatusNotStarted;
            case AgentLink.Starting:
                return WpdLiveStageText.StatusStartingAgent;
            case AgentLink.Running:
                break;
            default:
                return string.Empty;
        }

        if (_distrusted || _lostContact)
        {
            return string.Empty;
        }

        if (_consecutiveFailures > 0)
        {
            return WpdLiveStageText.StatusWaitingAnswerWithCount(_consecutiveFailures, _options.MaxConsecutiveFailures);
        }

        if (ShownState is not { } state)
        {
            return WpdLiveStageText.StatusReadingState;
        }

        if (state.Cameras.Any(camera => camera.State == WpdCameraState.Stopping))
        {
            return WpdLiveStageText.StatusStopping;
        }

        if (state.Cameras.Any(camera => camera.State == WpdCameraState.Starting))
        {
            return WpdLiveStageText.StatusStartingLive;
        }

        if (state.Cameras.Any(camera => camera.State == WpdCameraState.Live))
        {
            return WpdLiveStageText.StatusLive;
        }

        if (state.Cameras.Any(camera => camera.State == WpdCameraState.Failed))
        {
            return WpdLiveStageText.StatusCameraFailed;
        }

        return _hasBeenLive ? WpdLiveStageText.StatusStoppedAfterLive : WpdLiveStageText.StatusStoppedNeverLive;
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

        switch (_link)
        {
            case AgentLink.Unavailable:
            case AgentLink.Exited:
            case AgentLink.Blocked:
            case AgentLink.VersionMismatch:
                return (_agentMessage.Length > 0 ? _agentMessage : WpdLiveStageText.AlertAgentGone, "block");
            case AgentLink.Running:
                break;
            default:
                return (string.Empty, "caution");
        }

        if (_distrusted)
        {
            return (_distrustAlert, "block");
        }

        if (_lostContact)
        {
            return (WpdLiveStageText.AlertLostContact, "block");
        }

        if (ShownState is { } state)
        {
            var failed = state.Cameras
                .Where(camera => camera.State == WpdCameraState.Failed && camera.FailureText.Length > 0)
                .Select(camera => $"{camera.Alias}: {camera.FailureText}")
                .ToArray();
            if (failed.Length > 0)
            {
                return (string.Join(" ／ ", failed), "caution");
            }
        }

        return (string.Empty, "caution");
    }

    // ---- Closing ----------------------------------------------------------------------------------

    /// <summary>
    /// Stops polling and ends the live view and the Agent for good (the window is closing). When a press was sent, the
    /// lifecycle asks the Agent to stop and waits; it never kills such an Agent. An unfinished shutdown is returned as it
    /// is: the caller keeps the window open and says why, and calling this again is a new attempt.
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
            DropPicture();
            ClosePanes(WpdLivePaneState.Closed);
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
                DropJoinedView();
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

    private static bool IsRunning(WpdCameraStatus camera) =>
        camera.State is WpdCameraState.Starting or WpdCameraState.Live or WpdCameraState.Stopping;

    // A transport failure, a timeout or a pipe that closed early: the Agent said nothing wrong. A cancel by the caller's
    // own token is not one.
    private static bool IsTransportFailureType(Exception exception, CancellationToken token) =>
        exception switch
        {
            OperationCanceledException => false,
            TimeoutException or IOException or InvalidOperationException => !token.IsCancellationRequested,
            _ => false,
        };

    private static bool IsTransportFailure(IWpdCameraAgentClientV2 client, Exception exception, CancellationToken token) =>
        !client.IsDistrusted && IsTransportFailureType(exception, token);

    private static bool IsDistrustedTransportFailure(IWpdCameraAgentClientV2 client, Exception exception, CancellationToken token) =>
        client.IsDistrusted && IsTransportFailureType(exception, token);

    private void RaiseAll()
    {
        // The controls of the screen take what the stage holds first, so that the lists they feed (the movable cameras, the
        // step sizes) are in place before the selections that point into them are announced.
        JoinedViewChanged?.Invoke(this, EventArgs.Empty);
        OnPropertyChanged(nameof(HeadingText));
        OnPropertyChanged(nameof(PermanentNoteText));
        OnPropertyChanged(nameof(SelectedViewMode));
        OnPropertyChanged(nameof(CanSelectViewMode));
        OnPropertyChanged(nameof(IsJoinedViewSelected));
        OnPropertyChanged(nameof(IsPerCameraViewSelected));
        OnPropertyChanged(nameof(IsBandVisible));
        OnPropertyChanged(nameof(IsLevelNotShownVisible));
        OnPropertyChanged(nameof(PictureImage));
        OnPropertyChanged(nameof(HasPicture));
        OnPropertyChanged(nameof(IsPicturePlaceholderVisible));
        OnPropertyChanged(nameof(PicturePlaceholderText));
        OnPropertyChanged(nameof(PrimaryActionText));
        OnPropertyChanged(nameof(CanUsePrimaryAction));
        OnPropertyChanged(nameof(PrimaryActionDisabledReason));
        OnPropertyChanged(nameof(IsPrimaryActionReasonVisible));
        OnPropertyChanged(nameof(PrimaryActionAutomationName));
        OnPropertyChanged(nameof(PositionStep));
        OnPropertyChanged(nameof(MovableCameras));
        OnPropertyChanged(nameof(StepSizes));
        OnPropertyChanged(nameof(SelectedMovableAlias));
        OnPropertyChanged(nameof(SelectedStepSize));
        OnPropertyChanged(nameof(StatusText));
        OnPropertyChanged(nameof(AlertText));
        OnPropertyChanged(nameof(IsAlertVisible));
        OnPropertyChanged(nameof(AlertKind));
        _primaryCommand.NotifyCanExecuteChanged();
        _stepCommand.NotifyCanExecuteChanged();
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
