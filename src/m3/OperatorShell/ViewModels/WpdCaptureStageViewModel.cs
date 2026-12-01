using System.IO;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>The capture and review surface of an accepted stage-three session.</summary>
public sealed class WpdCaptureStageViewModel : ObservableObject
{
    internal const string CalibrationText = "校正は開発用の画面で行ってください";
    private const string WaitingForState = "カメラ用のプログラムの状態を読み直しています";
    private const string UnconfirmedOperation = "操作の結果を確かめられませんでした";
    private const string ReviewUnavailable = "合成画像を確かめられませんでした";
    private const string SaveUnavailable = "書き出しを完了できませんでした";

    private readonly IWpdCameraAgentClientV3 _client;
    private readonly WpdPairReviewService _reviews;
    private readonly Func<byte[], ImageSource?> _decode;
    private readonly AsyncRelayCommand _capture;
    private readonly AsyncRelayCommand _output;
    private readonly AsyncRelayCommand _export;
    private readonly AsyncRelayCommand<WpdV3Hold> _release;
    private readonly AsyncRelayCommand _approve;
    private readonly AsyncRelayCommand _live;
    private readonly RelayCommand _retake;
    private readonly RelayCommand _calibration;
    private readonly RelayCommand _openSettings;
    private readonly RelayCommand _closeSettings;
    private readonly CancellationTokenSource _lifetime = new();
    private WpdV3StateResult? _state;
    private WpdV3StateResult? _sentAgainst;
    private WpdV3CompositeFrameResult? _liveFrame;
    private int? _displayedPlacementSerial;
    private ImageSource? _liveImage;
    private WpdV3CaptureResult? _result;
    private WpdPairReview? _verifiedReview;
    private ImageSource? _resultImage;
    private IReadOnlyList<WpdV3Row> _resultHoldRows = [];
    private string? _dismissedRunId;
    private bool _screenAllowsActions;
    private bool _showSettings;
    private bool _busy;
    private bool _waitingForCapture;
    private bool _closed;
    private string _notice = string.Empty;

    // The window's opt-in test seam injects a fake client and an isolated LocalAppData directory.
    internal WpdCaptureStageViewModel(IWpdCameraAgentClientV3 client, string syntheticLocalApplicationData,
        Func<byte[], ImageSource?>? decoder = null)
    {
        _client = client;
        _reviews = new WpdPairReviewService(syntheticLocalApplicationData);
        _decode = decoder ?? DecodeJpeg;
        _capture = new AsyncRelayCommand(CaptureAsync, () => CanCapture);
        _output = new AsyncRelayCommand(OutputAsync, () => CanOutput);
        _export = new AsyncRelayCommand(ExportAsync, () => CanExport);
        _release = new AsyncRelayCommand<WpdV3Hold>(ReleaseAsync, CanRelease);
        _approve = new AsyncRelayCommand(ApproveAsync, () => CanApprove);
        _live = new AsyncRelayCommand(LiveAsync, () => IsPreparationVisible && ReadyForAgentPress && AgentAllows(LivePress));
        _retake = new RelayCommand(Retake, () => !_busy && CanRetake);
        _calibration = new RelayCommand(() =>
        {
            _notice = CalibrationText;
            OnPropertyChanged(nameof(Notice));
        }, () => ShowCalibration);
        _openSettings = new RelayCommand(() => SetSettings(true), () => IsPreparationVisible && !_busy);
        _closeSettings = new RelayCommand(() => SetSettings(false), () => IsSettingsVisible && !_busy);
    }

    internal Func<WpdV3Confirm, bool>? Confirm { get; set; }
    internal Func<string?>? ChooseExportFile { get; set; }

    public ICommand CaptureCommand => _capture;
    public ICommand OutputCommand => _output;
    public ICommand ExportCommand => _export;
    public ICommand ReleaseCommand => _release;
    public ICommand ApproveCommand => _approve;
    public ICommand LiveCommand => _live;
    public ICommand RetakeCommand => _retake;
    public ICommand CalibrationCommand => _calibration;
    public ICommand OpenSettingsCommand => _openSettings;
    public ICommand CloseSettingsCommand => _closeSettings;
    public bool IsPreparationVisible => _result is null && !_showSettings;
    public bool IsSettingsVisible => _result is null && _showSettings;
    public bool IsResultVisible => _result is not null;
    public ImageSource? LiveImage => _liveImage;
    public ImageSource? ResultImage => _resultImage;
    public IReadOnlyList<WpdV3Row> CompositeRows => _state?.Composite.Rows ?? [];
    public IReadOnlyList<WpdV3Row> CaptureRows => _state?.Capture.Rows ?? [];
    public IReadOnlyList<WpdV3Hold> Holds => _state?.Holds ?? [];
    public IReadOnlyList<WpdV3Row> SettingsRows => _state?.Settings.Rows ?? [];
    public string SettingsAction => _state?.Settings.Action ?? string.Empty;
    public bool HasSettingsAction => SettingsAction.Length > 0;
    public IReadOnlyList<WpdV3Row> ResultRows => _result?.Rows ?? [];
    public IReadOnlyList<WpdV3Warning> ResultWarnings => _result?.Warnings ?? [];
    public bool HasResultWarnings => ResultWarnings.Count > 0;
    public IReadOnlyList<WpdV3Row> ResultHoldRows => _resultHoldRows;
    public bool CanRetake => _result?.Choices.Contains(WpdV3Choice.Retake) == true;
    public bool ShowOutput => _result?.Choices.Contains(WpdV3Choice.Output) == true;
    public bool ShowCalibration => _result?.Choices.Contains(WpdV3Choice.Calibrate) == true;
    public bool HasAcceptedReview => _verifiedReview?.Record.State == "Accepted";
    public bool CanExport => !_closed && !_busy && HasAcceptedReview;
    public string LiveAction => LivePress == WpdV3Press.StopLive ? "ライブを止める" : "ライブを始める";
    public string LiveReason => _state?.Presses.FirstOrDefault(row => row.Press == LivePress)?.Reason ?? string.Empty;
    public string Notice => _notice;
    public string CaptureReason
    {
        get
        {
            if (_state is not { } state || _sentAgainst is not null || _waitingForCapture)
                return WaitingForState;
            if (!state.Capture.Allowed.Allowed)
                return state.Capture.Allowed.Reason;
            return _displayedPlacementSerial != state.Placement.Serial ? "表示を更新しています" : string.Empty;
        }
    }

    internal string OverallStateText => IsResultVisible ? "結果確認" : _state?.Capture.Status switch
    {
        WpdV3CaptureStatus.StoppingLive or WpdV3CaptureStatus.Capturing => "撮影処理中",
        WpdV3CaptureStatus.Composing => "合成処理中",
        _ => "撮影の準備",
    };

    internal string? CaptureBlocker => WpdStage3CaptureControls.CaptureBlocker(_state);
    internal bool CanCapture => IsPreparationVisible && ReadyForAgentPress && !_waitingForCapture &&
        WpdStage3CaptureControls.CanCapture(_client.AcceptedHello?.Stage, _state, _displayedPlacementSerial, _screenAllowsActions);

    private bool CanOutput => !_closed && !_busy && ShowOutput && _verifiedReview?.Record.State == "Pending";
    private bool CanApprove => IsSettingsVisible && ReadyForAgentPress && HasSettingsAction && _state?.Settings.SettingsSerial > 0 &&
        AgentAllows(WpdV3Press.ApproveCaptureSettings);
    private bool TrustedStage => !_closed && !_client.IsDistrusted && !_client.IsVersionMismatch &&
        _client.AcceptedHello?.Stage == WpdCameraAgentProtocolV3.Stage;
    private bool ReadyForAgentPress => TrustedStage && _state is not null && _sentAgainst is null && !_busy && _screenAllowsActions;

    internal void SetScreenAllowsActions(bool allowed)
    {
        _screenAllowsActions = allowed;
        NotifyControls();
    }

    // The lifecycle calls this on the dispatcher with the current state and the joined frame supplied for
    // display. This method owns the decoded image and its placement token, so a read alone cannot move the token.
    internal async Task ApplyStateAsync(WpdV3StateResult? state, WpdV3CompositeFrameResult? frame = null)
    {
        _state = TrustedStage ? state : null;
        if (_state is null || !ReferenceEquals(_state, _sentAgainst))
            _sentAgainst = null;

        if (_state is null || _state.Composite.Status == WpdV3CompositeStatus.Unavailable)
        {
            _liveFrame = null;
            _liveImage = null;
            _displayedPlacementSerial = _state?.Placement.Serial;
        }
        else if (frame is not null && (_liveFrame is not { } displayed || displayed.FrameNumber != frame.FrameNumber ||
                     displayed.PlacementSerial != frame.PlacementSerial))
        {
            _liveImage = TryDecode(frame.Jpeg);
            _liveFrame = _liveImage is null ? null : frame;
            _displayedPlacementSerial = _liveFrame?.PlacementSerial;
        }

        if (_state?.Capture.Status is null or WpdV3CaptureStatus.StoppingLive or WpdV3CaptureStatus.Capturing or WpdV3CaptureStatus.Composing)
            _waitingForCapture = false;

        var ended = _state?.Capture.Result;
        if (ended is not null && ended.RunId != _dismissedRunId && _result is null)
        {
            _waitingForCapture = false;
            _result = ended;
            _resultHoldRows = _state!.Holds.SelectMany(hold => hold.ResultRows).ToArray();
            _notice = string.Empty;
            NotifyControls();
            if (ended.Kind == WpdV3ResultKind.Composite && ShowOutput)
                await VerifyResultAsync(ended).ConfigureAwait(true);
        }
        else if (_result is not null && ended?.RunId == _result.RunId)
        {
            _resultHoldRows = _state!.Holds.SelectMany(hold => hold.ResultRows).ToArray();
        }
        NotifyControls();
    }

    private async Task VerifyResultAsync(WpdV3CaptureResult ended)
    {
        try
        {
            var review = await _reviews.OpenAsync(ended, _lifetime.Token).ConfigureAwait(true);
            if (_closed || !ReferenceEquals(_result, ended))
                return;
            _resultImage = TryDecode(review.CompositeJpeg);
            _verifiedReview = _resultImage is null ? null : review;
            _notice = _verifiedReview is null ? ReviewUnavailable : string.Empty;
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            if (!_closed && ReferenceEquals(_result, ended))
                _notice = ReviewUnavailable;
        }
    }

    private Task CaptureAsync()
    {
        if (!CanCapture || _displayedPlacementSerial is not { } displayed)
            return Task.CompletedTask;
        _waitingForCapture = true;
        return SendAsync(token => _client.CapturePairAsync(displayed, token), capture: true);
    }

    private WpdV3Press LivePress => _state?.Cameras.Any(camera => camera.State == WpdCameraState.Live) == true
        ? WpdV3Press.StopLive : WpdV3Press.StartLive;

    private Task LiveAsync()
    {
        var press = LivePress;
        if (!IsPreparationVisible || !ReadyForAgentPress || !AgentAllows(press))
            return Task.CompletedTask;
        return SendAsync(token => _client.PressAsync(press, token));
    }

    private bool AgentAllows(WpdV3Press press) => _state?.Presses.Any(row => row.Press == press && row.Allowed) == true;

    private bool CanRelease(WpdV3Hold hold) => IsPreparationVisible && ReadyForAgentPress &&
        AgentAllows(WpdV3Press.ReleaseCameraHold) && CurrentHold(hold) is not null;

    private WpdV3Hold? CurrentHold(WpdV3Hold hold) => Holds.FirstOrDefault(current =>
        current.HoldSerial == hold.HoldSerial && current.Confirm == hold.Confirm);

    private Task ReleaseAsync(WpdV3Hold hold)
    {
        if (!CanRelease(hold) || Confirm?.Invoke(hold.Confirm) != true || !CanRelease(hold))
            return Task.CompletedTask;
        return SendAsync(token => _client.ReleaseCameraHoldAsync(hold.HoldSerial, token));
    }

    private Task ApproveAsync()
    {
        if (!CanApprove || _state?.Settings is not { } shown || Confirm?.Invoke(shown.Confirm) != true ||
            !CanApprove || _state?.Settings is not { } current ||
            current.SettingsSerial != shown.SettingsSerial || current.Confirm != shown.Confirm)
            return Task.CompletedTask;
        return SendAsync(token => _client.ApproveCaptureSettingsAsync(shown.SettingsSerial, token));
    }

    private async Task SendAsync(Func<CancellationToken, Task<WpdV3Reply<WpdV3PressResult>>> send, bool capture = false)
    {
        _busy = true;
        _sentAgainst = _state;
        _notice = string.Empty;
        NotifyControls();
        try
        {
            var reply = await send(_lifetime.Token).ConfigureAwait(true);
            if (reply.Refusal is { } refusal)
            {
                _notice = refusal.Text;
                if (capture)
                    _waitingForCapture = false;
            }
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            // A later state read can settle an unanswered press. This surface never resends it.
            await ApplyStateAsync(null).ConfigureAwait(true);
            _notice = UnconfirmedOperation;
        }
        finally
        {
            _busy = false;
            NotifyControls();
        }
    }

    private void Retake()
    {
        if (_busy || !CanRetake)
            return;
        _dismissedRunId = _result?.RunId;
        _result = null;
        _verifiedReview = null;
        _resultImage = null;
        _resultHoldRows = [];
        _notice = string.Empty;
        _showSettings = false;
        NotifyControls();
    }

    private async Task OutputAsync()
    {
        if (!CanOutput || _verifiedReview is not { } displayed)
            return;
        await SaveAsync(async token =>
        {
            var accepted = await _reviews.AcceptAsync(displayed.Record, token).ConfigureAwait(true);
            _verifiedReview = displayed with { Record = accepted };
        }, "この合成画像を採用しました", ReviewUnavailable).ConfigureAwait(true);
    }

    private async Task ExportAsync()
    {
        if (!CanExport || _verifiedReview is not { } displayed || ChooseExportFile?.Invoke() is not { } destination ||
            !CanExport || !ReferenceEquals(_verifiedReview, displayed))
            return;
        await SaveAsync(token => _reviews.ExportAsync(displayed.Record.ResultId, destination, token),
            "書き出しました", SaveUnavailable).ConfigureAwait(true);
    }

    private async Task SaveAsync(Func<CancellationToken, Task> save, string success, string failure)
    {
        _busy = true;
        NotifyControls();
        try
        {
            await save(_lifetime.Token).ConfigureAwait(true);
            _notice = success;
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            _notice = failure;
        }
        finally
        {
            _busy = false;
            NotifyControls();
        }
    }

    private void SetSettings(bool show)
    {
        _showSettings = show;
        NotifyControls();
    }

    internal void Close()
    {
        if (_closed)
            return;
        _closed = true;
        _lifetime.Cancel();
        _lifetime.Dispose();
    }

    private void NotifyControls()
    {
        OnPropertyChanged(string.Empty);
        _capture.NotifyCanExecuteChanged();
        _retake.NotifyCanExecuteChanged();
        _output.NotifyCanExecuteChanged();
        _export.NotifyCanExecuteChanged();
        _release.NotifyCanExecuteChanged();
        _approve.NotifyCanExecuteChanged();
        _live.NotifyCanExecuteChanged();
        _calibration.NotifyCanExecuteChanged();
        _openSettings.NotifyCanExecuteChanged();
        _closeSettings.NotifyCanExecuteChanged();
    }

    private ImageSource? TryDecode(byte[] jpeg)
    {
        try { return _decode(jpeg); }
        catch (Exception exception) when (exception is not OutOfMemoryException) { return null; }
    }

    private static ImageSource DecodeJpeg(byte[] jpeg)
    {
        using var stream = new MemoryStream(jpeg, writable: false);
        var image = new BitmapImage();
        image.BeginInit();
        image.CacheOption = BitmapCacheOption.OnLoad;
        image.StreamSource = stream;
        image.EndInit();
        image.Freeze();
        return image;
    }
}
