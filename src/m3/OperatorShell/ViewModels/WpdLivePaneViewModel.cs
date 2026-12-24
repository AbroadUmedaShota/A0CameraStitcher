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

    // A capture that the Agent says is in progress (#426): the Agent's progress sentence, as it came, and the screen's word for the state of
    // the capture, both as the stage gave them. Empty when no capture is in progress. The Live View may be kept open for the capture, so
    // that the Agent still says the camera is live although it sends no picture until the capture has ended: a pane that has no recent
    // picture of a live camera then says these in place of waiting for a picture. They change no state and drop no picture.
    private string _captureProgressText = string.Empty;
    private string _captureProgressBadge = string.Empty;

    // The AF area move (#351, #426): the Agent's entry for this camera, and the size of the JPEG on screen. Both are dropped together with
    // the picture. The sentences, the rectangles and whether a click may be sent are the Agent's, as they came; nothing here makes one.
    private WpdV3AfAreaCamera? _afArea;

    // The focus mark of the body's own report for this camera (the optional answer afAreaMarks), kept only as it came, and the camera's place in
    // the answer of afArea (hello order; 0 is the camera drawn at the left). Both are dropped with the picture. Nothing here judges the mark.
    private WpdV3AfAreaMarksCamera? _afMark;
    private int _afCameraIndex;

    // The place of this camera in the layout the Agent answered (#463): the heading of its band and the side word of the screen reader's
    // name of its AF frame. Both are the Agent's own words, kept as they came; empty without a layout (an Agent that has none).
    private string _heading = string.Empty;
    private string? _afSideWord;

    // The clockwise angle this camera's own picture is drawn at (#463, stage 2): 90 degrees for each quarter turn of the Agent's layout,
    // 0 without a layout or for an Agent that offers no turn. Only the drawing turns: the picture, its size and a click stay in the pixels
    // of the JPEG as the camera sent it.
    private double _pictureAngle;
    private int _pictureWidth;
    private int _pictureHeight;

    // The capture of one camera (#351): the sentence of this camera's button in the Agent's answer, as it came. Empty when the Agent has no
    // button for this camera. It is not part of the picture, so dropping the picture does not drop it.
    private string _oneCameraButton = string.Empty;
    private string _oneCameraReason = string.Empty;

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
        WpdLivePaneState.Waiting => _captureProgressText.Length > 0 ? _captureProgressBadge : WpdLiveStageText.WaitingBadge,
        WpdLivePaneState.Stopping => WpdLiveStageText.StoppingBadge,
        WpdLivePaneState.Failed => WpdLiveStageText.FailedBadge,
        WpdLivePaneState.NoAgent => WpdLiveStageText.NoAgentBadge,
        WpdLivePaneState.Closed => WpdLiveStageText.ClosedBadge,
        _ => WpdLiveStageText.StoppedBadge,
    };

    public string PlaceholderText => _state switch
    {
        WpdLivePaneState.Starting => WpdLiveStageText.StartingPlaceholder,
        WpdLivePaneState.Waiting => _captureProgressText.Length > 0 ? _captureProgressText : WpdLiveStageText.WaitingPlaceholder,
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

    // ---- the AF area move (#351, #426) ----
    // For an Agent without it none of this is set, and the pane is what it was: the plain picture and no line.

    /// <summary>
    /// True while the Agent has an AF area entry for this camera and a picture of a known size is on screen. The picture is then laid out
    /// in the pixels of its own JPEG (a grid of that size inside a viewbox), which is what the rectangles and a click are placed in.
    /// </summary>
    public bool IsAfPictureActive => _afArea is not null && _image is not null && _pictureWidth > 0 && _pictureHeight > 0;

    /// <summary>The plain picture of the pane, shown whenever the AF picture is not.</summary>
    public bool IsPlainPictureVisible => !IsAfPictureActive;

    /// <summary>The width of the JPEG on screen, in its own pixels. 0 without a picture.</summary>
    public int PictureWidth => _pictureWidth;

    /// <summary>The height of the JPEG on screen, in its own pixels. 0 without a picture.</summary>
    public int PictureHeight => _pictureHeight;

    // The rectangles are in pixels of the Agent's frame; they belong to the picture on screen only when it has the same size. A click is
    // not held to that: it is sent with the size of the picture that was clicked, and the Agent decides whether it still applies.
    private bool AfEntryMatchesPicture => IsAfPictureActive && _afArea!.FrameNumber > 0 &&
        _afArea.FrameWidth == _pictureWidth && _afArea.FrameHeight == _pictureHeight;

    /// <summary>The frame the camera reported, in pixels of the picture, coloured by <see cref="AfReportedStroke"/>. Meaningful only when <see cref="IsAfReportedVisible"/>.</summary>
    public WpdAfRectView AfReported => AfRectOf(AfEntryMatchesPicture ? _afArea!.Reported : null);

    public bool IsAfReportedVisible => AfEntryMatchesPicture && _afArea!.Reported is not null;

    /// <summary>The place that was asked for (a white dotted frame), in pixels of the picture. Meaningful only when <see cref="IsAfRequestedVisible"/>.</summary>
    public WpdAfRectView AfRequested => AfRectOf(AfEntryMatchesPicture ? _afArea!.Requested : null);

    public bool IsAfRequestedVisible => AfEntryMatchesPicture && _afArea!.Requested is not null;

    // The mark of the frame on screen: the mark of afAreaMarks, only when it was read from the same frame as the rectangle of afArea (the
    // frame numbers are the same). A mark of another frame, no mark, or a rectangle that is not drawn gives none, which is the grey.
    // The three values are copied; nothing here decides whether the camera is in focus.
    private bool? AfReportedMark =>
        AfEntryMatchesPicture && _afMark is { } mark && mark.FrameNumber == _afArea!.FrameNumber ? mark.FocusMark : null;

    /// <summary>The colour of the reported frame, from the focus mark of the body's own report: green, red or grey. See <see cref="WpdJoinedAfFrameLook"/>.</summary>
    public string AfReportedStroke => WpdJoinedAfFrameLook.StrokeOf(AfReportedMark);

    /// <summary>The name of the reported frame for a screen reader, with the focus mark in words and the side of the camera. Empty when no frame is drawn.</summary>
    public string AfReportedName => IsAfReportedVisible
        ? (_afSideWord is { } word ? WpdJoinedAfFrameLook.NameOf(word, AfReportedMark) : WpdJoinedAfFrameLook.NameOf(_afCameraIndex, AfReportedMark))
        : string.Empty;

    /// <summary>
    /// The heading of this camera's band, in the Agent's words (for example the side and the camera). Empty for an Agent that answers no
    /// layout, and then the band is not shown.
    /// </summary>
    public string HeadingText => _heading;

    /// <summary>True when the Agent answered a layout, so the heading band is shown and may be grabbed.</summary>
    public bool IsHeadingVisible => _heading.Length > 0;

    /// <summary>
    /// The clockwise angle this camera's own picture is drawn at, in degrees (0, 90, 180 or 270): the picture, the grid over it and the
    /// AF frames turn together. 0 draws the picture as it always was.
    /// </summary>
    public double PictureAngle => _pictureAngle;

    /// <summary>
    /// Takes this camera's place in the layout the Agent answered: the heading of its band, the side word of its AF frame's name and the
    /// angle its picture is drawn at. Null, null and 0 for an Agent without a layout, which gives back the position rule, no band and the
    /// picture as it was.
    /// </summary>
    internal void ApplyPlacement(string? heading, string? afSideWord, double pictureAngle = 0)
    {
        var text = heading ?? string.Empty;
        if (text == _heading && afSideWord == _afSideWord && pictureAngle.Equals(_pictureAngle))
        {
            return;
        }

        var angleChanged = !pictureAngle.Equals(_pictureAngle);
        _heading = text;
        _afSideWord = afSideWord;
        _pictureAngle = pictureAngle;
        OnPropertyChanged(nameof(HeadingText));
        OnPropertyChanged(nameof(IsHeadingVisible));
        OnPropertyChanged(nameof(AfReportedName));
        if (angleChanged)
        {
            OnPropertyChanged(nameof(PictureAngle));
        }
    }

    /// <summary>What the colour of the reported frame means, in words. Empty when no frame is drawn.</summary>
    public string AfReportedHelpText => IsAfReportedVisible ? WpdJoinedAfFrameLook.HelpOf(AfReportedMark) : string.Empty;

    /// <summary>The Agent's sentence of the focus line while the area moves. Empty when it has none.</summary>
    public string AfLineText => _afArea?.Line ?? string.Empty;

    public bool IsAfLineVisible => AfLineText.Length > 0;

    /// <summary>The Agent's sentence of the state of the AF area. Empty when it has none.</summary>
    public string AfStatusText => _afArea?.Status ?? string.Empty;

    public bool IsAfStatusVisible => AfStatusText.Length > 0;

    /// <summary>The Agent's reason why a click is not taken now. Empty exactly when the Agent allows a click.</summary>
    public string AfClickReasonText => _afArea?.ClickReason ?? string.Empty;

    public bool IsAfClickReasonVisible => AfClickReasonText.Length > 0;

    /// <summary>
    /// True when the Agent allows a click on this camera's picture and a picture is on screen. The picture need not be the size the Agent
    /// measured: a click on a picture of another size is sent as it is, and the Agent refuses to send it to the body with its own sentence.
    /// </summary>
    internal bool HasClickableAfEntry => IsAfPictureActive && _afArea!.FrameNumber > 0 && _afArea.ClickAllowed;

    /// <summary>
    /// The press of a click at a position of the picture (in JPEG pixels), or null when the Agent does not take a click on this picture or the
    /// position is outside it. The press is made from the entry that is on the screen, as the Agent's own rule says, with the size of the
    /// picture on the screen.
    /// </summary>
    internal WpdV3AfAreaPress? TryMakeAfPress(double x, double y)
    {
        if (!HasClickableAfEntry || WpdAfClickPixel.FromJpegPosition(x, y, _pictureWidth, _pictureHeight) is not { } pixel)
        {
            return null;
        }

        try
        {
            return WpdAfAreaPresses.Click(_afArea!, _pictureWidth, _pictureHeight, pixel.X, pixel.Y);
        }
        catch (Exception exception) when (exception is InvalidOperationException or ArgumentException)
        {
            // The checks above are those of the press; this is only the way the press says it again.
            return null;
        }
    }

    /// <summary>True when the press is for the picture that is on screen now and the Agent still takes a click on it.</summary>
    internal bool CanSendAfPress(WpdV3AfAreaPress press) =>
        HasClickableAfEntry && press.CameraAlias == Alias && press.FrameWidth == _pictureWidth && press.FrameHeight == _pictureHeight;

    private static WpdAfRectView AfRectOf(WpdV3AfRect? rect) =>
        rect is null ? default : new WpdAfRectView(rect.X, rect.Y, rect.Width, rect.Height);

    /// <summary>
    /// Takes the Agent's entry for this camera. It is kept only with a picture on screen; the rectangles are drawn only when the picture is
    /// the size the Agent measured; a click is taken whatever the size and the Agent judges it.
    /// </summary>
    internal void ApplyAfArea(WpdV3AfAreaCamera? entry, int cameraIndex = 0)
    {
        _afArea = _image is null ? null : entry;
        _afCameraIndex = cameraIndex;
        OnAfAreaChanged();
    }

    /// <summary>
    /// Takes the Agent's focus mark for this camera (the entry of <c>afAreaMarks</c>), or none for an Agent without it or an answer that
    /// has no entry for this camera. It is kept only with a picture on screen, as the entry of <c>afArea</c> is, and it colours the frame
    /// only while its frame number is the one of that entry.
    /// </summary>
    internal void ApplyAfAreaMark(WpdV3AfAreaMarksCamera? mark)
    {
        _afMark = _image is null ? null : mark;
        OnAfAreaChanged();
    }

    // ---- the capture of one camera (#351) ----

    /// <summary>The Agent's sentence for the button that shoots this camera alone. Empty when there is none.</summary>
    public string OneCameraButtonText => _oneCameraButton;

    public bool IsOneCameraButtonVisible => _oneCameraButton.Length > 0;

    internal bool HasOneCameraButton => _oneCameraButton.Length > 0;

    /// <summary>Why this camera's button cannot be pressed now, as the stage decided it. Empty when it can be, or when there is no button.</summary>
    public string OneCameraReason => _oneCameraReason;

    internal void ApplyOneCameraReason(string reason)
    {
        if (_oneCameraReason == reason)
            return;
        _oneCameraReason = reason;
        OnPropertyChanged(nameof(OneCameraReason));
    }

    /// <summary>Takes this camera's button sentence from the Agent's answer; null when the answer has none for this camera.</summary>
    internal void ApplyOneCameraButton(string? sentence)
    {
        _oneCameraButton = sentence ?? string.Empty;
        OnPropertyChanged(nameof(OneCameraButtonText));
        OnPropertyChanged(nameof(IsOneCameraButtonVisible));
    }

    /// <summary>What a screen reader says for this pane. Follows the state, so colour and line style are never the only carriers.</summary>
    public string AccessibleName => _state switch
    {
        WpdLivePaneState.Live => $"{Alias} ライブ表示中",
        WpdLivePaneState.Waiting => _captureProgressText.Length > 0 ? $"{Alias} {_captureProgressText}" : $"{Alias} 映像を待っています",
        WpdLivePaneState.Starting => $"{Alias} 準備中",
        WpdLivePaneState.Stopping => $"{Alias} 停止中",
        WpdLivePaneState.Failed => $"{Alias} 映像停止 失敗",
        WpdLivePaneState.NoAgent => $"{Alias} 未接続",
        WpdLivePaneState.Closed => $"{Alias} 表示停止 カメラが止まったかは確かめていません",
        _ => $"{Alias} 停止",
    };

    /// <summary>
    /// Takes what the Agent says of a capture in progress (#426): its progress sentence, as it came, and the screen's word for the state of
    /// the capture. Both empty when no capture is in progress, and the pane is then what it was. While they are set, a camera that the
    /// Agent says is live but that has no recent picture says the sentence in place of waiting for a picture. A camera with a recent
    /// picture is Live as before, and the other states of a camera (starting, stopping, stopped, failed) are said as before. Nothing is
    /// judged here: whether a capture is in progress and what it says are the Agent's.
    /// </summary>
    internal void ApplyCaptureProgress(string text, string badge)
    {
        ArgumentNullException.ThrowIfNull(text);
        ArgumentNullException.ThrowIfNull(badge);
        // The word is kept only with a sentence: without one no capture is in progress.
        var word = text.Length == 0 ? string.Empty : badge;
        if (text == _captureProgressText && word == _captureProgressBadge)
        {
            return;
        }

        _captureProgressText = text;
        _captureProgressBadge = word;
        // The state and the picture do not follow these: only the three texts of a pane that waits for a picture do.
        OnPropertyChanged(nameof(BadgeText));
        OnPropertyChanged(nameof(PlaceholderText));
        OnPropertyChanged(nameof(AccessibleName));
    }

    /// <summary>
    /// True while the Agent says this camera is live and its newest frame is recent, as the last state that was taken said: a picture of
    /// it is then shown as Live. False after a state that said otherwise, and for a pane that is closed or not confirmed.
    /// </summary>
    internal bool HasRecentFrame => _agentFresh;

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

    /// <summary>
    /// Stores a frame that passed every check. The state is recomputed from it. The size is that of the frame's JPEG, which the check has
    /// already compared with the JPEG itself; it is 0 where the caller does not use the AF area move.
    /// </summary>
    internal void ApplyFrame(ImageSource image, int frameNumber, int width = 0, int height = 0)
    {
        ArgumentNullException.ThrowIfNull(image);
        _image = image;
        _lastFrameNumber = frameNumber;
        _pictureWidth = width;
        _pictureHeight = height;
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
        _captureProgressText = string.Empty;
        _captureProgressBadge = string.Empty;
        DropImage();
        SetState(state);
    }

    private void DropImage()
    {
        _image = null;
        _lastFrameAtUtc = null;
        _lastFrameNumber = 0;
        _pictureWidth = 0;
        _pictureHeight = 0;
        _afArea = null;
        _afMark = null;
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
        OnAfAreaChanged();
    }

    private void OnAfAreaChanged()
    {
        OnPropertyChanged(nameof(IsAfPictureActive));
        OnPropertyChanged(nameof(IsPlainPictureVisible));
        OnPropertyChanged(nameof(PictureWidth));
        OnPropertyChanged(nameof(PictureHeight));
        OnPropertyChanged(nameof(AfReported));
        OnPropertyChanged(nameof(IsAfReportedVisible));
        OnPropertyChanged(nameof(AfReportedStroke));
        OnPropertyChanged(nameof(AfReportedName));
        OnPropertyChanged(nameof(AfReportedHelpText));
        OnPropertyChanged(nameof(AfRequested));
        OnPropertyChanged(nameof(IsAfRequestedVisible));
        OnPropertyChanged(nameof(AfLineText));
        OnPropertyChanged(nameof(IsAfLineVisible));
        OnPropertyChanged(nameof(AfStatusText));
        OnPropertyChanged(nameof(IsAfStatusVisible));
        OnPropertyChanged(nameof(AfClickReasonText));
        OnPropertyChanged(nameof(IsAfClickReasonVisible));
    }
}
