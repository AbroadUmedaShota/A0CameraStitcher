using System.Globalization;
using System.Windows.Media;
using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>What one camera's pane on the WPD live stage is showing.</summary>
public enum WpdLivePaneState
{
    /// <summary>The Agent is not reachable, so nothing is known about this camera.</summary>
    NoAgent,

    /// <summary>The camera is closed. Nothing is live and no picture is kept.</summary>
    Stopped,

    /// <summary>The camera is being opened.</summary>
    Starting,

    /// <summary>The Agent says the camera is live, but no recent picture is on screen yet.</summary>
    Waiting,

    /// <summary>The only state that is shown as Live: the Agent says live and a recent picture is on screen.</summary>
    Live,

    /// <summary>The camera is being stopped.</summary>
    Stopping,

    /// <summary>The camera failed. The Agent's sentence for it is shown.</summary>
    Failed,

    /// <summary>The screen stopped trusting what it shows (lost contact, an Agent that broke the agreement, closing).</summary>
    Closed,
}

/// <summary>
/// One camera's pane on the WPD live stage. The pane is Live only in <see cref="WpdLivePaneState.Live"/>,
/// which needs the Agent's state to say live, a picture received lately and a picture on screen. Leaving
/// that state drops the picture, so a frozen picture is never read as a running one. The badge text, the
/// frame style key and the accessible name are all derived from the state in one place.
/// </summary>
public sealed class WpdLivePaneViewModel : ObservableObject
{
    /// <summary>Longest age of the newest frame, as the Agent reports it, that still counts as live.</summary>
    public static readonly TimeSpan FrameStaleAfter = TimeSpan.FromSeconds(3);

    private readonly Func<DateTimeOffset> _utcNow;
    private WpdLivePaneState _state = WpdLivePaneState.NoAgent;
    private WpdCameraState? _agentState;
    private bool _agentFresh;
    private ImageSource? _image;
    private DateTimeOffset? _lastFrameAtUtc;
    private int _lastFrameNumber;
    private string _failureText = string.Empty;

    public WpdLivePaneViewModel(string alias, Func<DateTimeOffset> utcNow)
    {
        ArgumentException.ThrowIfNullOrEmpty(alias);
        ArgumentNullException.ThrowIfNull(utcNow);
        Alias = alias;
        _utcNow = utcNow;
    }

    public string Alias { get; }

    public WpdLivePaneState State => _state;

    public bool IsLive => _state == WpdLivePaneState.Live;

    /// <summary>The newest frame number shown. 0 when none.</summary>
    internal int LastFrameNumber => _lastFrameNumber;

    public ImageSource? Image => _image;

    public bool IsImageVisible => _image is not null;

    public bool IsPlaceholderVisible => _image is null;

    public DateTimeOffset? LastFrameAtUtc => _lastFrameAtUtc;

    /// <summary>Resolved to a frame colour and line style in XAML: live, failed, or pending (dashed).</summary>
    public string StateKey => _state switch
    {
        WpdLivePaneState.Live => "live",
        WpdLivePaneState.Failed => "failed",
        _ => "pending",
    };

    public string BadgeText => _state switch
    {
        WpdLivePaneState.Live => WpdLiveStageText.LiveBadge,
        WpdLivePaneState.Starting => WpdLiveStageText.StartingBadge,
        WpdLivePaneState.Waiting => WpdLiveStageText.WaitingBadge,
        WpdLivePaneState.Stopping => WpdLiveStageText.StoppingBadge,
        WpdLivePaneState.Failed => WpdLiveStageText.FailedBadge,
        WpdLivePaneState.NoAgent => WpdLiveStageText.NoAgentBadge,
        WpdLivePaneState.Closed => WpdLiveStageText.ClosedBadge,
        _ => WpdLiveStageText.StoppedBadge,
    };

    public string PlaceholderText => _state switch
    {
        WpdLivePaneState.Starting => WpdLiveStageText.StartingPlaceholder,
        WpdLivePaneState.Waiting => WpdLiveStageText.WaitingPlaceholder,
        WpdLivePaneState.Stopping => WpdLiveStageText.StoppingPlaceholder,
        WpdLivePaneState.Failed => WpdLiveStageText.FailedPlaceholder,
        WpdLivePaneState.NoAgent => WpdLiveStageText.NoAgentPlaceholder,
        WpdLivePaneState.Live => string.Empty,
        WpdLivePaneState.Closed => WpdLiveStageText.ClosedPlaceholder,
        _ => WpdLiveStageText.StoppedPlaceholder,
    };

    /// <summary>The Agent's own sentence for a failed camera. Empty otherwise.</summary>
    public string DetailText => _state == WpdLivePaneState.Failed ? _failureText : string.Empty;

    public bool IsDetailVisible => DetailText.Length > 0;

    public string FooterText => _state == WpdLivePaneState.Live && _lastFrameAtUtc is { } at
        ? $"{WpdLiveStageText.LastReceivedPrefix} {at.ToLocalTime().ToString("HH:mm:ss", CultureInfo.InvariantCulture)}"
        : string.Empty;

    public bool IsFooterTextVisible => FooterText.Length > 0;

    /// <summary>What a screen reader says for this pane. Follows the state, so colour and line style are never the only carriers.</summary>
    public string AccessibleName => _state switch
    {
        WpdLivePaneState.Live => $"{Alias} ライブ表示中",
        WpdLivePaneState.Waiting => $"{Alias} 映像を待っています",
        WpdLivePaneState.Starting => $"{Alias} 準備中",
        WpdLivePaneState.Stopping => $"{Alias} 停止中",
        WpdLivePaneState.Failed => $"{Alias} 映像停止 失敗",
        WpdLivePaneState.NoAgent => $"{Alias} 未接続",
        WpdLivePaneState.Closed => $"{Alias} 表示停止 カメラが止まったかは確かめていません",
        _ => $"{Alias} 停止",
    };

    /// <summary>
    /// Takes the Agent's state of this camera. A picture is kept only while the Agent says live and its newest
    /// frame is recent. The pane counts as live only when a picture is also on screen.
    /// </summary>
    internal void ApplyStatus(WpdCameraStatus status)
    {
        ArgumentNullException.ThrowIfNull(status);
        _agentState = status.State;
        _failureText = status.State == WpdCameraState.Failed ? status.FailureText : string.Empty;
        _agentFresh = status.State == WpdCameraState.Live && status.FrameCount > 0 &&
            status.FrameAgeMs is { } age && age <= FrameStaleAfter.TotalMilliseconds;
        if (!_agentFresh)
        {
            // Not live, or live without a recent frame: a picture from before is not shown.
            DropImage();
        }

        Recompute();
    }

    /// <summary>Stores a frame that passed every check. The state is recomputed from it.</summary>
    internal void ApplyFrame(ImageSource image, int frameNumber)
    {
        ArgumentNullException.ThrowIfNull(image);
        _image = image;
        _lastFrameNumber = frameNumber;
        _lastFrameAtUtc = _utcNow();
        Recompute();
    }

    /// <summary>
    /// The Agent did not answer the last reading. A picture from before is not shown and the pane is not live
    /// until the Agent answers again and a new frame is on screen.
    /// </summary>
    internal void MarkUnconfirmed()
    {
        _agentFresh = false;
        DropImage();
        Recompute();
    }

    /// <summary>
    /// Drops the picture and shows a state that is not live: the Agent is gone, contact was lost, the Agent
    /// was not trusted, or the app is closing.
    /// </summary>
    internal void Close(WpdLivePaneState state)
    {
        if (state is WpdLivePaneState.Live or WpdLivePaneState.Waiting)
        {
            throw new ArgumentOutOfRangeException(nameof(state), "A closed pane is not live.");
        }

        _agentState = null;
        _agentFresh = false;
        _failureText = string.Empty;
        DropImage();
        SetState(state);
    }

    private void DropImage()
    {
        _image = null;
        _lastFrameAtUtc = null;
        _lastFrameNumber = 0;
    }

    private void Recompute()
    {
        var state = _agentState switch
        {
            WpdCameraState.Live => _agentFresh && _image is not null ? WpdLivePaneState.Live : WpdLivePaneState.Waiting,
            WpdCameraState.Starting => WpdLivePaneState.Starting,
            WpdCameraState.Stopping => WpdLivePaneState.Stopping,
            WpdCameraState.Failed => WpdLivePaneState.Failed,
            WpdCameraState.Stopped => WpdLivePaneState.Stopped,
            _ => _state,
        };
        SetState(state);
    }

    private void SetState(WpdLivePaneState state)
    {
        _state = state;
        // The picture and the texts change together with the state, so everything is raised at once.
        OnPropertyChanged(nameof(State));
        OnPropertyChanged(nameof(IsLive));
        OnPropertyChanged(nameof(StateKey));
        OnPropertyChanged(nameof(BadgeText));
        OnPropertyChanged(nameof(PlaceholderText));
        OnPropertyChanged(nameof(DetailText));
        OnPropertyChanged(nameof(IsDetailVisible));
        OnPropertyChanged(nameof(FooterText));
        OnPropertyChanged(nameof(IsFooterTextVisible));
        OnPropertyChanged(nameof(AccessibleName));
        OnPropertyChanged(nameof(Image));
        OnPropertyChanged(nameof(IsImageVisible));
        OnPropertyChanged(nameof(IsPlaceholderVisible));
        OnPropertyChanged(nameof(LastFrameAtUtc));
    }
}
