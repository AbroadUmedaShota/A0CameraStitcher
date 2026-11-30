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

    public const string HandStepHeading = "手で直す";
    public const string MovableImageLabel = "動かす映像";
    public const string StepSizeLabel = "刻み";
    public const string LevelHeading = "水準器";

    public const string AlertVersionMismatchKind = "block";
}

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
/// allowed) are shown as they came. A state that cannot be read is not read at all: no status exists, no hand step is
/// pressable, and the fixed words for "not trusted" are shown instead of any word of the Agent.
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
    private bool _unreadable;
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

    /// <summary>Raised when what the joined video controls show changed (the status, the table, the decision for the hand steps).</summary>
    public event EventHandler? JoinedViewChanged;

    // ---- What the screen shows --------------------------------------------------------------------

    public string HeadingText => WpdCompositeStageText.Heading;

    public string PermanentNoteText => WpdCompositeStageText.PermanentNote;

    /// <summary>The joined picture the Agent drew last, or null when none is on the screen.</summary>
    public ImageSource? PictureImage => _pictureImage;

    public bool HasPicture => _pictureImage is not null;

    public bool IsPicturePlaceholderVisible => _pictureImage is null;

    public string PicturePlaceholderText => _link switch
    {
        AgentLink.Closed => WpdCompositeStageText.PicturePlaceholderClosed,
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

    public LiveHandStepSize SelectedStepSize
    {
        get => StepSizes.Any(option => option.Size == _selectedStepSize)
            ? _selectedStepSize
            : StepSizes.Count > 0 ? StepSizes[^1].Size : _selectedStepSize;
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

        return true;
    }

    private void DropJoinedView()
    {
        _status = null;
        _table = null;
        _picture = null;
        _pictureImage = null;
        _unreadable = false;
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

        ApplyState(client, state);

        // The run of failed readings ends only when the picture of this same reading came through too.
        if (await FetchPictureAsync(client, state, token).ConfigureAwait(true))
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
        StopLoop();
        RaiseAll();
    }

    // The one place a state becomes a status. The hello it is read with is the one the Agent's own client holds.
    private void ApplyState(IWpdCameraAgentClientV2 client, WpdV2StateResult state)
    {
        _lastState = state;
        if (state.Cameras.Any(IsRunning))
        {
            _hasBeenLive = true;
        }
        else
        {
            // No camera runs: the picture of the live view that ended is not shown any more.
            _picture = null;
            _pictureImage = null;
        }

        if (client.AcceptedHello is { } hello && LiveCompositeStatusFromWpdV2.TryToStatus(hello, state, out var status))
        {
            _status = status;
            _unreadable = false;
        }
        else
        {
            // A state that cannot be read is not read at all: no status, and so no hand step.
            _status = null;
            _unreadable = true;
        }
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
            DropPicture();
            StopLoop();
        }
        else
        {
            // An answer that did not come is not read as live: no picture is shown until the Agent answers again.
            DropPicture();
        }

        RaiseAll();
    }

    private void DropPicture()
    {
        _picture = null;
        _pictureImage = null;
    }

    // The Agent is not trusted any more: close what is shown, stop polling, and send one stop. Nothing is started.
    private async Task DistrustAsync(string alert, CancellationToken token)
    {
        _distrusted = true;
        _distrustAlert = alert;
        _actionText = string.Empty;
        DropPicture();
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
                    : WpdLiveStageText.PressRefused;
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

    // ---- A hand step ------------------------------------------------------------------------------

    private static LiveHandStepDirection? ParseDirection(string? name) =>
        Enum.TryParse<LiveHandStepDirection>(name, ignoreCase: false, out var direction) && Enum.IsDefined(direction)
            ? direction
            : null;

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
        await _io.WaitAsync(token).ConfigureAwait(true);
        try
        {
            // The state may have moved while this waited for its turn. What is pressed is what the button showed.
            if (!ComputePositionStep().Allowed ||
                _client is not { } client || _status is not { } status || _table is not { } table || _picture is not { } picture)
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
            DropPicture();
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
            var allowed = PressStatus(state, WpdV2Press.StopLive);
            var reason = _pressInFlight
                ? WpdLiveStageText.ReasonBusy
                : allowed.Allowed ? string.Empty : allowed.Reason;
            return new(WpdPrimaryActionKind.StopLive, stopText, allowed.Allowed && !_pressInFlight, reason);
        }

        var startText = _hasBeenLive ? WpdLiveStageText.ResumeLiveButton : WpdLiveStageText.StartLiveButton;
        var start = PressStatus(state, WpdV2Press.StartLive);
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
            return OperatorActionDecision.Block(ComputePrimary().Reason.Length > 0 ? ComputePrimary().Reason : WpdLiveStageText.ReasonStarting);
        }

        if (_distrusted || _unreadable)
        {
            return LiveCompositeStatusFromWpdV2.NotTrustedDecision();
        }

        if (_lostContact)
        {
            return OperatorActionDecision.Block(WpdLiveStageText.AlertLostContact);
        }

        if (_status is null)
        {
            return OperatorActionDecision.Block(WpdLiveStageText.ReasonReadingState);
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

        if (_lastState is not { } state)
        {
            return WpdLiveStageText.StatusReadingState;
        }

        if (_consecutiveFailures > 0)
        {
            return WpdLiveStageText.StatusWaitingAnswerWithCount(_consecutiveFailures, _options.MaxConsecutiveFailures);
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

        if (_lastState is { } state)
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
