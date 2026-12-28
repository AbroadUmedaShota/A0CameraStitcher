using System.IO;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>The capture and review surface of an accepted stage-three session.</summary>
public sealed partial class WpdCaptureStageViewModel : ObservableObject, IWpdCameraSettingsPanelHost
{
    internal const string CalibrationText = "校正は開発用の画面で行ってください";
    private const string WaitingForState = "カメラ用のプログラムの状態を読み直しています";
    internal const string UnconfirmedOperation =
        "操作の結果を確かめられませんでした。画面の表示が変わるまで数秒待ち、変わらなければもう一度押してください";
    // The two cases where UnconfirmedOperation would ask for another press of a button that is not there (#456, the owner's answer of
    // 2026-12-15). The recording destination preparation cannot be pressed again until the app is opened again (the screen keeps that it was
    // requested); a one-camera result offers the retake and no other button.
    internal const string RecordingDestinationUnconfirmed =
        "［PCへ取り込む準備］の結果を確かめられませんでした。もう一度押すには、アプリを閉じて開き直してください";
    internal const string OneCameraUnconfirmed =
        "このカメラの写真を確かめられなかったため、表示していません。要る時は［撮り直す］で撮り直してください";
    internal const string OperationRefused = "この操作は受け付けられませんでした。表示が変わるのを待ってから、もう一度押してください";
    internal const string ReviewUnavailable =
        "合成画像を確かめられませんでした。［もう一度確かめる］を押すか、［撮り直す］で撮り直してください";
    // The two cases where ReviewUnavailable would name a button that is not shown (#456, the owner's answer of 2026-12-15). After the first one
    // the adjustment area is gone (the answer of the Agent names a newer version than the one on the screen) and the press that is offered
    // is the output of the version on the screen; after the second one the record of the adoption was not written, so the press is the output.
    internal const string ReviewNewVersionUnavailable =
        "手直しした画像を確かめられませんでした。前の画像のまま［出力する］か、［撮り直す］を押してください";
    internal const string ReviewNotAdoptedText = "この合成画像を採用できず、出力していません。もう一度［出力する］を押してください";
    internal const string SaveUnavailable = "書き出しを完了できませんでした";
    private const string PreparingRecordingDestination = "左右のカメラの記録先を準備しています";
    private const string UpdatingDisplay = "表示を更新しています";
    private const string ExportNotWrittenText = "この合成画像を採用しましたが、書き出せませんでした。";

    // The sentences of the second #453 bundle that the screen alone knows (a press that was not sent, a file that is already there, a result
    // that was already output). Each is kept in this one place so that it can be changed on one line.
    internal const string RetakeUnconfirmed =
        "［撮り直す］の結果を確かめられませんでした。ライブが始まらない時は［ライブを始める］を押してください";
    internal const string OutputDoneText = "この結果は出力済みです。もう 1 枚残す時は［書き出す］を使ってください";
    internal const string ExportNameTakenText =
        "同じ名前のファイルがあります。上書きはしません。別の名前を選んで、もう一度［書き出す］を押してください";
    internal const string HoldRecordUnreadableText = "撮影を止める記録が読めないため、準備できません。技術担当へ知らせてください";
    internal const string ReleaseHoldInstruction = "カメラの状態を確認し、撮影の準備画面で止めを解いてください";
    internal const string LiveActionStopCapture = "撮影を止める";

    internal static string FocusNotSentText(string alias) =>
        $"{alias} の AF は送りませんでした。ピントを確かめ、要るならもう一度 Ctrl+F を押してください";

    internal static string OutputDoneNotice(string fileName) => $"出力しました: {fileName}";

    // The reason code of a press refused because the panel or the confirmation it named was no longer the one on the screen.
    private const string SeenSerialChangedCode = "seenSerialChanged";

    // The longest the window waits, when it is closed, for the Agent's read or write of the camera settings to end. The Agent's own
    // write takes up to 120 seconds, and it watches the camera for 12 more.
    internal static readonly TimeSpan CameraSettingsCloseWait = TimeSpan.FromSeconds(150);
    private static readonly WpdV3Confirm RecordingDestinationConfirmation = new()
    {
        Text = "記録先をPCに取り込むためのカメラ内メモリーに切り替えます。設定の確認が終わったら、左右それぞれの結果を表示します。",
        Accept = "準備する",
        Cancel = "戻る",
    };

    // The sentences of #451 (the result that was not output, and the Agent that ended). Each is kept in this one place so that it can be
    // changed on one line. The Agent knows nothing of whether the screen output a result or whether its own process ended, so these are
    // the screen's own words, as the sentences above are.
    internal static readonly WpdV3Confirm RetakeConfirmation = new()
    {
        Text = "この結果はまだ出力していません。撮り直すと、この結果はもう表示できません。",
        Accept = "撮り直す",
        Cancel = "戻る",
    };

    internal static readonly WpdV3Confirm CloseConfirmation = new()
    {
        Text = "この結果はまだ出力していません。アプリを閉じると、この結果はもう表示できません。",
        Accept = "閉じる",
        Cancel = "戻る",
    };

    // The questions asked when the window is closed while a capture is under way (#456, the owner's answer of 2026-12-15). The title of the
    // asking window is the fixed 確認. Going on closes as it always did (nothing more is sent to the Agent); going back leaves everything as
    // it was. The first is for the part of a capture that sends the shutters and takes in the photos, the second for the part that makes the
    // composite from the two saved photos.
    internal static readonly WpdV3Confirm CloseDuringCaptureConfirmation = new()
    {
        Text = "撮影の途中です。今閉じると、まだ押していないシャッターは押さず、この撮影の結果は表示できません。終わるまで待つ時は［戻る］を押してください。",
        Accept = "閉じる",
        Cancel = "戻る",
    };

    internal static readonly WpdV3Confirm CloseDuringComposeConfirmation = new()
    {
        Text = "つないだ画像を作っている途中です。撮った写真は保存してあります。今閉じると、この撮影の結果は表示できません。終わるまで待つ時は［戻る］を押してください。",
        Accept = "閉じる",
        Cancel = "戻る",
    };

    // The short reason that stands where the wait sentence stood when the Agent's process has ended. The band carries the long sentence.
    internal const string AgentEndedReason = "カメラ用のプログラムが終了しています";

    // What the screen says when the window was closed with the x and the Agent was not confirmed stopped (#456, the owner's answer of
    // 2026-12-15; the screen is not put back, as decided: only these two sentences are new). The first is the body of the message window, the
    // second the reason that stands where the screen waits for a state it will not read again.
    internal const string CloseNotConfirmedText =
        "カメラ用のプログラムが止まったことを確かめられませんでした。アプリはまだ閉じていません。この画面では、もう撮影できません。しばらく待ってから、もう一度 × で閉じてください。続く時は技術担当へ知らせてください";
    internal const string CloseUnderWayReason = "アプリを閉じる途中です。もう一度 × で閉じてください";

    private IWpdCameraAgentClientV3? _client;
    private readonly WpdCameraAgentLifecycleV3? _host;
    private readonly WpdLiveStageOptions _options;
    private readonly Func<TimeSpan, CancellationToken, Task> _delay;
    private readonly SemaphoreSlim _agentIo = new(1, 1);
    private readonly WpdPairReviewService _reviews;
    private readonly Func<byte[], ImageSource?> _decode;
    private readonly Func<byte[], ImageSource?> _decodeOriginal;
    private readonly AsyncRelayCommand _capture;
    private readonly AsyncRelayCommand _output;
    private readonly AsyncRelayCommand _export;
    private readonly AsyncRelayCommand<WpdV3Hold> _release;
    private readonly AsyncRelayCommand _approve;
    private readonly AsyncRelayCommand _prepareRecordingDestination;
    private readonly AsyncRelayCommand _live;
    private readonly AsyncRelayCommand<string> _step;
    private readonly AsyncRelayCommand _automatic;
    private readonly AsyncRelayCommand _autoAdjust;
    private readonly AsyncRelayCommand _focusAtFrames;
    private readonly AsyncRelayCommand<string> _afOne;
    private readonly AsyncRelayCommand<WpdAfClick> _afClick;
    private readonly AsyncRelayCommand<WpdJoinedAfClick> _joinedMove;
    private readonly AsyncRelayCommand<string> _oneCamera;
    private readonly AsyncRelayCommand _swapSides;
    private readonly AsyncRelayCommand<WpdBandDrop> _swapSidesByDrop;
    private readonly AsyncRelayCommand<string> _turnCameraClockwise;
    private readonly AsyncRelayCommand<string> _turnCameraCounterclockwise;
    private readonly AsyncRelayCommand _turnBothClockwise;
    private readonly AsyncRelayCommand _turnBothCounterclockwise;
    private readonly AsyncRelayCommand<string> _adjustStep;
    private readonly AsyncRelayCommand _adjustReset;
    private readonly AsyncRelayCommand _adjustRemake;
    private readonly AsyncRelayCommand _adjustKeep;
    private readonly AsyncRelayCommand _retake;
    private readonly AsyncRelayCommand _recheckReview;
    private readonly AsyncRelayCommand _restartAgent;
    private readonly RelayCommand _openSeamReview;
    private readonly RelayCommand _calibration;
    private readonly RelayCommand _openCalibrationPage;
    private readonly RelayCommand _openSettings;
    private readonly RelayCommand _closeSettings;
    private readonly WpdCameraSettingsPanelViewModel _settingsPanel;
    private readonly WpdCalibrationViewModel _calibrationPage;

    // True from the time a result was held while the calibration flow was open until the screen has compared it with the Agent's state once
    // after the flow ended. The result is hidden all that time; it is shown again only as the Agent's own answer says.
    private bool _resultSpansFlow;
    private readonly CancellationTokenSource _lifetime = new();
    private CancellationTokenSource? _pollLifetime;
    private long _generation;
    private int _failedReads;
    private bool _trustLost;
    private bool _closing;
    private bool _closeNotConfirmed;
    private WpdV3StateResult? _state;
    private WpdV3StateResult? _sentAgainst;
    private WpdV3RecordingDestinationPreparation? _recordingDestinationPreparation;
    private bool? _supportsRecordingDestinationPreparation;
    private bool _recordingDestinationPreparationRequested;
    private bool _waitingForRecordingDestinationPreparation;
    private WpdV3CompositeFrameResult? _liveFrame;
    private bool _seamLineSelected = true;
    private int? _displayedPlacementSerial;
    private ImageSource? _liveImage;
    private IReadOnlyList<WpdLivePaneViewModel> _panes = [];
    private WpdV3AfArea? _afAnswer;
    private bool? _supportsAfArea;

    // The focus marks of the frames on the cameras' own pictures (#442, optional): an Agent without them answers UnsupportedOperation and the
    // frames are drawn grey. Read beside the AF area, at the same pass; the marks are kept by the panes.
    private bool? _supportsAfAreaMarks;

    // The overlap of the joined live picture (#454, optional): the columns of each row that both cameras cover, painted as a band over the
    // picture and used for nothing else. It is chosen from the menu, starts off at every launch and is kept in memory only: no file, registry
    // value, environment variable or command line sets it. It is read only while it is chosen, the joined picture is shown and live, and a
    // picture is on the screen, once at each state read. An Agent without it answers UnsupportedOperation once and is not asked again. The
    // answer is painted only over the picture it names (placement serial, size and seam column), and it is never saved, exported, logged or
    // shown as a number.
    private bool _overlapBandSelected;
    private bool? _supportsCompositeOverlap;
    private WpdV3CompositeOverlap? _overlapAnswer;
    private WpdOverlapBandShape? _overlapShape;

    // The AF frame move of both cameras from the joined picture (#442, optional): the Agent's answer as it came.
    private WpdV3AfAreaJoined? _joinedAfAnswer;
    private bool? _supportsAfAreaJoined;
    private string[] _joinedAfLines = [];
    private WpdJoinedAfCameraRow[] _joinedAfRows = [];
    private int _sendsInFlight;

    // The AF of Ctrl+F on both cameras: the run that is under way (null when none), and the Agent's sentences about each camera's AF.
    private FocusAtFramesRun? _focusRun;
    private string[] _focusLines = [];

    // The capture of one camera (#351, optional): the Agent's answer, as it came. An Agent without it answers UnsupportedOperation to the first
    // read and is not asked again. The picture is the one original of a one-camera result, held while that result is on the screen.
    private WpdV3OneCameraCapture? _oneCameraAnswer;
    private bool? _supportsOneCamera;

    // The place of the two cameras in the joined picture (#463, optional): the Agent's answer as it came, taken by one reader
    // (<see cref="WpdRigLayoutView"/>). An Agent without it answers UnsupportedOperation to the first read and is not asked again; then the
    // screen is the one it was before the layout existed: the cameras in the order of the state, no band, no button. The screen arranges what
    // it draws by this answer and sends nothing about the layout but the one press a person made; it decides no sentence of it.
    private WpdRigLayoutView? _rigLayout;
    private bool? _supportsRigLayout;

    // Whether the bubble of the placement ([並び・向き]: the swap and the turns) is open. It is a state of the screen only: opening and
    // closing it sends nothing to the Agent. It is open only while the screen offers the layout (see CloseRigLayoutPanelUnlessOffered).
    private bool _rigLayoutPanelOpen;

    // True from the time a press of the placement goes out until a read gives the layout again (#464 U1). The answer to such a press only
    // repeats the press and carries no layout, so while the reads after it are set aside (RigLayoutNotUsed) the screen still shows the order
    // from before the press. The AF button of one camera finds its camera by that order, so both of them are held while this is true; a
    // press the Agent refused changed nothing and puts back what was there before it. Ctrl+F, the AF button of both cameras, the capture,
    // Live View and the output are not held by it.
    private bool _sideAfHeldForLayout;

    // The reads of the layout that gave no layout since that hold began (#465 B-5). The hold waits for a read that gives the layout; a read
    // that is refused, or set aside again and again, would keep the buttons held until the connection is let go. After this many reads in
    // a row without a layout the hold ends, and the screen goes on with the order it holds. Each press of the Agent is still judged by the
    // Agent, so nothing the Agent decides is skipped; the buttons only stop waiting. The end by count is only for a hold that no swap is
    // part of: a swap changes which camera is on which side, the pictures are drawn by the Agent in the new order, and the order the screen
    // holds is then the wrong one for the AF buttons, so a hold with a swap in it goes on until a read gives the layout or the connection
    // is let go (#464 U1, as before).
    private int _layoutReadsMissedWhileSideAfHeld;
    internal const int MaxLayoutReadsMissedWhileSideAfHeld = 5;

    // True while the hold above has a taken swap in it (kept as long as the hold lasts, even when a turn is pressed after the swap).
    private bool _sideAfHeldBySwap;

    // The beginning of the line of the diagnostics for a read of the layout that was set aside.
    private const string RigLayoutNotUsedIssue = "read rig layout answer not used: ";

    // The rule that the last read of the layout set aside broke (#464 S4), kept apart from the one issue line so that another issue shown
    // there does not hide it. One value that is written over, never a line added for each read; let go with the connection.
    private string? _lastRigLayoutNotUsed;

    // The text of the notice when it is the Agent's reason for the placement of a press that was refused or not sent (#464 S3). A notice of
    // another kind is never replaced by the reason of a press that was not sent.
    private string _placementNotice = string.Empty;
    // A press or drop of the placement that was not taken while another notice stayed: the reason is shown beside the layout lines (swap or turn).
    private bool _placementAsideAsked;
    private bool _placementAsideIsSwap;
    private IReadOnlyList<WpdLivePaneViewModel>? _placedPanes;
    private IReadOnlyList<WpdLivePaneViewModel>? _placedPanesFrom;
    private WpdRigLayoutView? _placedPanesFor;
    private ImageSource? _oneCameraImage;

    // The hand adjustment of the result on the screen (#445, optional): the Agent's answer as it came. An Agent without it answers
    // UnsupportedOperation to the first read and is not asked again, and the screen shows nothing of it. While a composite result is held
    // it is read about once a second, and at once after every press of the adjustment.
    private WpdV3ResultAdjust? _adjustAnswer;
    private bool? _supportsResultAdjust;
    private DateTimeOffset _adjustReadAt;
    private bool _adjustReadWanted = true;
    private string[] _adjustRows = [];
    private string[] _adjustDetailRows = [];
    private string _adjustScopeNote = string.Empty;
    private bool _adjustExpanded;

    // The put-away of the result (#449, optional): the retake button tells the Agent once that a person put the result away. An Agent without
    // it answers UnknownPress to the first press and is not sent it again on this connection. Whether Live View starts is the Agent's
    // decision alone; the screen never sends a start of its own for it.
    private bool? _supportsResultDismiss;

    // True while the serial of the answer moved between the last two reads of the same run: the Agent is still taking or checking steps
    // (the answer has no field of its own for that), and the answer is read at every pass until the serial stays.
    private bool _adjustSerialMoving;

    // The steps a person pressed while a step was being sent (#446): kept on the screen, at most StepClickQueueMax, and sent one by one as
    // soon as the step before has been answered. They are put away when the reset, the remake or the keep is pressed and when the result on the
    // screen changes (its run or its version), and are never sent again after a refusal.
    private readonly Queue<PendingStepClick> _stepClicks = new();
    private (string RunId, int Revision)? _stepClicksOf;
    private bool _stepPump;

    // The preview of the result screen (#446, optional): the Agent's answer that names the result on the screen, the three pictures of one
    // preview serial (taken only when all three have come), and the saved composite's own crops. An Agent without it answers
    // UnsupportedOperation to the first read and is not asked again, and the screen keeps the whole picture.
    private bool? _supportsResultPreview;
    private WpdV3ResultPreview? _previewAnswer;
    private int? _previewShownSerial;
    private IReadOnlyList<WpdSeamReviewCropViewModel> _previewCrops = [];
    private IReadOnlyList<WpdSeamReviewCropViewModel> _savedCrops = [];
    private string[] _previewRows = [];

    // The version that the Agent shows and the screen could not check; it is not tried again until another version comes.
    private (string RunId, int Revision)? _rejectedVersion;

    // How many times a version of the result was checked. The check reads files the screen already holds and sends nothing: the first check
    // and two more, each at the next state read. A version that came from a remake counts failed checks the same way, and is refused for good
    // only when the last of them fails.
    private const int MaxReviewAttempts = 3;
    private (string RunId, int Revision)? _reviewAttemptsOf;
    private int _reviewAttempts;
    private bool _verifying;
    private (string RunId, int Revision)? _versionAttemptsOf;
    private int _versionAttempts;

    // The state of the hand adjustment for which the folded part was opened by the screen. The part is opened again only when the answer's
    // state changes, so a part that a person folded stays folded while the Agent keeps saying the same.
    private (string? RunId, WpdV3ResultAdjustStatus Status)? _adjustOpenedFor;

    // True while a window that asks a person is open. Only one is open at a time.
    private bool _confirmOpen;

    // True while a version that the Agent made again is being checked (#445). The output, the export and the retake wait for it.
    private bool _takingVersion;
    private WpdCompositeViewMode _viewMode;
    private string _movableAlias = string.Empty;
    private WpdV3StepSize _stepSize = WpdV3StepSize.Coarse;
    private WpdV3CaptureResult? _result;
    private WpdPairReview? _verifiedReview;

    // True once the output button wrote this result's file into the chosen folder. It goes with the result (ClearResult and a new
    // verified review), so the same result is not written twice and a new one is.
    private bool _exportedToFolder;

    // True once the export button wrote this version of the result to a file the person chose. Like the mark above it goes with the
    // result and is put back when a new version is taken or the result is put away.
    private bool _exportedByDialog;

    // The version (its run and its number) for which a person has answered that the window may be closed while it is not output. Asked
    // again for another version, not for the same one when the window did not close and the close is tried again.
    private (string RunId, int Revision)? _closeConfirmedVersion;
    private ImageSource? _resultImage;
    private WpdSeamReviewViewModel? _seamReview;
    private bool? _supportsSeamView;
    private IReadOnlyList<WpdV3Row> _resultHoldRows = [];
    private string? _dismissedRunId;

    // The Agent that made the result on the screen (the generation of the lifecycle): a result of an Agent that has ended is kept for the
    // output, and is put away on the screen alone, with nothing sent to the Agent that is running now.
    private long _resultGeneration;

    // True from the time the Agent's process was found ended (or could not be started) until a connection to a running one is made again.
    private bool _agentEnded;
    private string _agentEndedText = string.Empty;
    private bool _screenAllowsActions;
    private bool _showSettings;

    // Set once when the Agent took the press that closes the camera settings panel. The Agent starts Live View again after it, and that start
    // shows in a later state, not in the answer to the press. While this is set, the screen shows the setup screen and the panel does not
    // hold it, the first state in which a camera is no longer stopped takes the screen back to the preparation screen the way its own button
    // does (#465 B-1). Only the Agent's camera states decide; nothing is sent. Let go by: the panel being opened again, the setup screen
    // being left or replaced by a result, and the connection being let go.
    private bool _settingsReturnWatch;
    private bool _busy;
    private bool _waitingForCapture;
    private bool _closed;
    private string _notice = string.Empty;

    // The sentence of a press of the position card (the estimate, a hand step, the return to automatic) that the Agent refused, kept beside
    // _notice so that the card can show it where the person pressed. It is in force only while _notice still holds the same sentence, so
    // whatever clears or replaces the notice also ends it, as for the placement's own notice (_placementNotice).
    private string _positionPressNotice = string.Empty;
    private WpdV3Capture? _lastConfirmedCapture;
    private IReadOnlyList<WpdV3Row>? _captureRowsSource;
    private IReadOnlyList<WpdV3Row> _captureRowsShown = [];
    private bool _captureRowsJoined;
    private string _capturePressDiagnostic = "not-requested";
    private string _capturePressName = "CapturePair";
    private string? _lastStateCommunicationIssue;

    internal WpdCaptureStageViewModel(WpdCameraAgentLifecycleV3 host)
        : this(null, host, host.StartsRealAgent ? WpdPairReviewService.ForKnownFolder()
            : throw new ArgumentException("The product capture stage requires the real Agent lifecycle.", nameof(host)),
            new WpdLiveStageOptions(), WpdCalibrationImageFiles.ForKnownFolder(), WpdExportPreferencesStore.ForKnownFolder(),
            WpdDisplayPreferencesStore.ForKnownFolder())
    {
    }

    // The window's opt-in test seam injects a fake client and an isolated LocalAppData directory.
    internal WpdCaptureStageViewModel(IWpdCameraAgentClientV3 client, string syntheticLocalApplicationData,
        Func<byte[], ImageSource?>? decoder = null, WpdLiveStageOptions? options = null)
        : this(client, null, new WpdPairReviewService(syntheticLocalApplicationData),
            (options ?? new WpdLiveStageOptions()) with { FrameDecoder = decoder ?? options?.FrameDecoder },
            new WpdCalibrationImageFiles(syntheticLocalApplicationData), SyntheticPreferences(syntheticLocalApplicationData),
            SyntheticDisplayPreferences(syntheticLocalApplicationData))
    {
    }

    internal WpdCaptureStageViewModel(WpdCameraAgentLifecycleV3 host, string syntheticLocalApplicationData, WpdLiveStageOptions options)
        : this(null, host, new WpdPairReviewService(syntheticLocalApplicationData), options,
            new WpdCalibrationImageFiles(syntheticLocalApplicationData), SyntheticPreferences(syntheticLocalApplicationData),
            SyntheticDisplayPreferences(syntheticLocalApplicationData))
    {
    }

    // A stage on a synthetic folder keeps its naming rule and its output folder under that folder, never in the real settings folder.
    private static WpdExportPreferencesStore SyntheticPreferences(string syntheticLocalApplicationData) =>
        new(Path.Combine(syntheticLocalApplicationData, "A0CameraStitcher", "operator-wpd-preferences", "export-preferences.json"));

    // The same for the live grid's settings (#459): beside the export preferences, under the synthetic folder.
    internal static WpdDisplayPreferencesStore SyntheticDisplayPreferences(string syntheticLocalApplicationData) =>
        new(Path.Combine(syntheticLocalApplicationData, "A0CameraStitcher", WpdExportPreferencesStore.FolderName,
            WpdDisplayPreferencesStore.FileName));

    private WpdCaptureStageViewModel(IWpdCameraAgentClientV3? client, WpdCameraAgentLifecycleV3? host,
        WpdPairReviewService reviews, WpdLiveStageOptions options, WpdCalibrationImageFiles calibrationImages,
        WpdExportPreferencesStore preferences, WpdDisplayPreferencesStore displayPreferences)
    {
        _client = client;
        _host = host;
        _reviews = reviews;
        ExportNaming = new WpdExportNamingViewModel(preferences, folder => reviews.FolderProblem(folder),
            folderCheck: reviews.CheckFolder, formProblem: reviews.FormProblem);
        LiveGrid = new LiveGridViewModel(displayPreferences);
        _options = options;
        ArgumentOutOfRangeException.ThrowIfLessThan(options.MaxConsecutiveFailures, 1);
        _delay = options.Delay ?? Task.Delay;
        _decode = options.FrameDecoder ?? DecodeJpeg;
        _decodeOriginal = options.FrameDecoder ?? DecodeBoundedJpeg;
        _focusAtFrames = new AsyncRelayCommand(FocusAtFramesAsync, () => CanFocusAtFrames);
        _afOne = new AsyncRelayCommand<string>(FocusOneAsync, side => CanFocusOne(side));
        _afClick = new AsyncRelayCommand<WpdAfClick>(AfClickAsync, click => !_busy && AfClickAllowed(click.Alias));
        _joinedMove = new AsyncRelayCommand<WpdJoinedAfClick>(JoinedMoveAsync, _ => !_busy && JoinedMoveAllowed());
        _oneCamera = new AsyncRelayCommand<string>(CaptureOneAsync, alias => OneCameraGate(alias).Pressable);
        _swapSides = new AsyncRelayCommand(() => SwapSidesAsync(null), () => CanSwapSides);
        _swapSidesByDrop = new AsyncRelayCommand<WpdBandDrop>(drop => SwapSidesAsync(drop), drop => CanSwapSidesByDrop(drop));
        _turnCameraClockwise = new AsyncRelayCommand<string>(alias => TurnCameraAsync(alias, WpdV3TurnDirection.Clockwise),
            alias => CanTurnCamera(alias));
        _turnCameraCounterclockwise = new AsyncRelayCommand<string>(alias => TurnCameraAsync(alias, WpdV3TurnDirection.Counterclockwise),
            alias => CanTurnCamera(alias));
        _turnBothClockwise = new AsyncRelayCommand(() => TurnBothAsync(WpdV3TurnDirection.Clockwise), () => CanTurnBoth);
        _turnBothCounterclockwise = new AsyncRelayCommand(() => TurnBothAsync(WpdV3TurnDirection.Counterclockwise), () => CanTurnBoth);
        _capture = new AsyncRelayCommand(CaptureAsync, () => CanCapture);
        _output = new AsyncRelayCommand(OutputAsync, () => CanOutput);
        _export = new AsyncRelayCommand(ExportAsync, () => CanExport);
        _release = new AsyncRelayCommand<WpdV3Hold>(ReleaseAsync, CanRelease);
        _approve = new AsyncRelayCommand(ApproveAsync, () => CanApprove);
        _prepareRecordingDestination = new AsyncRelayCommand(PrepareRecordingDestinationAsync, () => CanPrepareRecordingDestination);
        // The calibration does not decide the live view: while the flow waits for a person (guide, awaitingDrawing) the Agent still allows
        // StartLive and StopLive, and the person is the one who starts it again after the body's limit stopped it.
        _live = new AsyncRelayCommand(LiveAsync,
            () => IsPreparationVisible && ReadyForAgentPress && AgentAllows(LivePress));
        _step = new AsyncRelayCommand<string>(StepAsync, direction => ParseDirection(direction) is not null && CanStep);
        _automatic = new AsyncRelayCommand(ReturnToAutomaticAsync,
            () => CanMoveDisplayedPosition && AgentAllows(WpdV3Press.ReturnToAutomatic));
        _autoAdjust = new AsyncRelayCommand(AutoAdjustAsync, () => CanAutoAdjust);
        _adjustStep = new AsyncRelayCommand<string>(AdjustStepAsync,
            direction => ParseDirection(direction) is not null && CanAdjustStep);
        _adjustReset = new AsyncRelayCommand(AdjustResetAsync, () => CanAdjustReset);
        _adjustRemake = new AsyncRelayCommand(AdjustRemakeAsync, () => CanAdjustRemake);
        _adjustKeep = new AsyncRelayCommand(AdjustKeepAsync, () => CanAdjustKeep);
        _retake = new AsyncRelayCommand(RetakeAsync, () => RetakeAllowed);
        _recheckReview = new AsyncRelayCommand(RecheckReviewAsync, () => CanRecheckReview);
        _restartAgent = new AsyncRelayCommand(RestartAgentAsync, () => CanRestartAgent);
        _openSeamReview = new RelayCommand(OpenSeamReview, () => CanOpenSeamReview);
        _calibration = new RelayCommand(OpenCalibration, () => ShowCalibration && CanOpenCalibrationPage);
        _openCalibrationPage = new RelayCommand(() => ShowCalibrationPage?.Invoke(), () => CanOpenCalibrationPageFromSettings);
        _openSettings = new RelayCommand(() => SetSettings(true),
            () => IsPreparationVisible && !_busy && !CalibrationHoldsCaptureControls);
        _settingsPanel = new WpdCameraSettingsPanelViewModel(this);
        _closeSettings = new RelayCommand(() => SetSettings(false),
            () => IsSettingsVisible && !_busy && !_settingsPanel.HoldsScreen);

        // The calibration page sends through this stage's lock, and only while the screen allows an action. It sends nothing while a
        // Ctrl+F is still open (its second camera waits for a state read), so that no calibration press comes between the two AF presses.
        _calibrationPage = new WpdCalibrationViewModel(() => _client, _agentIo,
            () => !_closing && !_busy && _focusRun is null && _screenAllowsActions && !RecordingDestinationPreparationActive, calibrationImages)
        {
            ProblemReported = OnCalibrationProblemAsync,
        };
        _calibrationPage.PropertyChanged += (_, _) =>
        {
            HoldResultThroughFlow();
            NotifyControls();
        };
        _calibrationPage.FlowStarted += OnCalibrationFlowStarted;
    }

    internal Func<WpdV3Confirm, bool>? Confirm { get; set; }
    internal Func<string?>? ChooseExportFile { get; set; }

    /// <summary>The naming rule card: the name and the folder the output button writes to.</summary>
    public WpdExportNamingViewModel ExportNaming { get; }

    /// <summary>
    /// The grid over the live pictures (#459): whether it is shown, its lines, thickness, diagonals and colour. A display aid kept apart
    /// from the Agent: it sends nothing, and no capture, output or judgement reads it. The joined picture and each camera's own picture
    /// use this one setting.
    /// </summary>
    public LiveGridViewModel LiveGrid { get; }

    /// <summary>Told the full path of a file the output button wrote. Set by the shell, which keeps the list of saved files.</summary>
    internal Action<string>? FileSaved { get; set; }

    /// <summary>
    /// Moves the shell to the page that holds the entrance of the calibration. Set by the shell; the result's calibration button
    /// uses it when the Agent has the calibration.
    /// </summary>
    internal Action? ShowCalibrationPage { get; set; }

    /// <summary>
    /// Whether the shell can move to that page now (it cannot while the maintenance pages are closed). Set by the shell. The result's
    /// calibration button is not offered to press while it is false, so a press never ends without anything happening and without a word.
    /// An Agent without the calibration keeps the button and its old sentence.
    /// </summary>
    internal Func<bool>? CanShowCalibrationPage { get; set; }

    private bool CanOpenCalibrationPage => !_calibrationPage.IsSupported || CanShowCalibrationPage?.Invoke() != false;

    // The calibration button of the settings screen goes to the same page as the result's one. It is offered only for an Agent that has the
    // calibration, while the shell can show that page and the settings panel does not hold the screen. It only moves the shell to the page:
    // nothing is sent, and the press that starts a calibration is a person's press on that page.
    private bool CanOpenCalibrationPageFromSettings =>
        IsSettingsVisible && !_busy && _calibrationPage.IsSupported && ShowCalibrationPage is not null &&
        CanShowCalibrationPage?.Invoke() != false && !_settingsPanel.HoldsScreen;

    /// <summary>The shell's answer to whether the calibration page can be shown changed.</summary>
    internal void NotifyCalibrationPageChanged()
    {
        _calibration.NotifyCanExecuteChanged();
        _openCalibrationPage.NotifyCanExecuteChanged();
    }

    /// <summary>The one-button calibration of the Agent. It has no content for an Agent that does not have it.</summary>
    public WpdCalibrationViewModel Calibration => _calibrationPage;

    /// <summary>
    /// False while the calibration flow is open, while an Agent that has the calibration has no answer of it on the screen (the state
    /// was lost, or it came back and the answer is not read yet), and while a result that was held through the flow has not yet been compared
    /// with the Agent's state: the capture button, its reason and the settings entrance are not shown then. The live button is not among them.
    /// </summary>
    public bool IsCaptureControlsVisible => !CalibrationHoldsCaptureControls;

    // The last term keeps the capture button away from the moment the flow has closed until the state is read: a new capture there would
    // replace a result that nobody chose to retake. It is true only after a result was held while the flow was open (an Agent without the
    // calibration never has one).
    private bool CalibrationHoldsCaptureControls =>
        _calibrationPage.IsActive || _calibrationPage.IsAnswerPending || _resultSpansFlow;

    /// <summary>
    /// The result is on the screen. It is hidden while the calibration flow is open (the flow's page takes the place), and after the flow it
    /// stays hidden until the Agent's state has been compared with it. The picture and the rows of the result (the unconfirmed mark, the
    /// calibration mark, the warnings) are shown by this one condition, so one is never without the other.
    /// </summary>
    public bool IsResultPanelVisible => ResultOnScreen;

    private bool ResultOnScreen => _result is not null && !_calibrationPage.IsFlowOpen && !_resultSpansFlow;

    /// <summary>Opens the seam review window for the model it is given, owned by the main window. Set by the window.</summary>
    internal Action<WpdSeamReviewViewModel>? ShowSeamReview { get; set; }
    internal bool StartsRealAgent => _host?.StartsRealAgent == true;
    internal string DiagnosticText
    {
        get
        {
            var current = TrustedStage && !_closing && CurrentAgentIsRunning() ? _state?.Capture : null;
            var detail = $"execution=HardwareDual / WPD stage=3 / capture={DescribeCapture(current)}" +
                $"\napp: {_capturePressName} {_capturePressDiagnostic}";
            if (current is null && _lastConfirmedCapture is { } previous)
                detail += $"\napp: State last confirmed capture={DescribeCapture(previous)}";
            if (_lastStateCommunicationIssue is { } issue)
                detail += $"\napp: State last communication issue={issue}";
            // A read of the layout that was set aside, while the line above tells another issue (#464 S4): the rule only, as in that line.
            if (_lastRigLayoutNotUsed is { } notUsedRule &&
                _lastStateCommunicationIssue?.StartsWith(RigLayoutNotUsedIssue, StringComparison.Ordinal) != true)
                detail += $"\napp: State last rig layout answer not used={notUsedRule}";
            detail += ResultOriginalsDiagnosticLine;
            return _host?.DiagnosticText is { Length: > 0 } agent ? detail + "\n\n" + agent : detail;
        }
    }

    private static string DescribeCapture(WpdV3Capture? capture)
    {
        if (capture is null)
            return "unavailable";
        var phase = WpdCameraAgentProtocolV3.CaptureStatuses[(int)capture.Status];
        return capture.Result is { } result
            ? $"{phase} / result={WpdCameraAgentProtocolV3.ResultKinds[(int)result.Kind]}" +
                $" / camera side={WpdCameraAgentProtocolV3.CameraSides[(int)result.CameraSide]}"
            : phase;
    }

    private static string DescribeRefusal(WpdV3Refusal refusal)
    {
        var code = WpdCameraAgentProtocolV3.RefusalDetails.ContainsKey(refusal.ResultCode) ? refusal.ResultCode : "unknown";
        return refusal.Code is { } reason && WpdCameraAgentProtocolV3.PressNotAllowedCodes.Contains(reason, StringComparer.Ordinal)
            ? $"refused code={code} reason={reason}"
            : $"refused code={code}";
    }

    private static string DescribeCommunicationFailure(Exception exception) => exception switch
    {
        HardwareCameraAgentServerIdentityException => "peer not verified",
        HardwareProtocolViolationException => "protocol reply rejected",
        TimeoutException => "timed out",
        IOException => "I/O failure",
        OperationCanceledException => "canceled",
        _ => "unconfirmed",
    };

    /// <summary>
    /// Ctrl+F: one AF press for each camera, in the order of the Agent's state, one after the other. Each press is the AF the Agent offers in
    /// that camera's focus row; the screen judges nothing of focus and sends no press the Agent has not allowed.
    /// </summary>
    public ICommand FocusAtFramesCommand => _focusAtFrames;

    /// <summary>The one line that says what Ctrl+F does.</summary>
    public string FocusGuide => FocusGuideText;

    /// <summary>True while that line is shown: on the preparation screen, when the Agent's state has focus rows.</summary>
    public bool IsFocusGuideVisible => IsPreparationVisible && _state is { Focus.Count: > 0 };

    /// <summary>The Agent's sentences about each camera's AF, as they came, each with the camera's name. Empty ones are left out.</summary>
    public IReadOnlyList<string> FocusLines => _focusLines;

    /// <summary>
    /// A person's click on the picture of one camera in the per-camera view: one press that moves that camera's AF area, sent only when the
    /// Agent has said that a click is taken there (#351, #426). It takes a <see cref="WpdAfClick"/> and is gated as the focus presses are.
    /// </summary>
    public ICommand AfClickCommand => _afClick;

    /// <summary>The Agent's sentence for the joined picture, where the AF area cannot be moved. Empty for an Agent without the AF area move.</summary>
    // An Agent that takes a click on the joined picture says what applies there through its own answer, so its hint for an Agent without that is not shown.
    public string MergedAfHint => IsJoinedView && _supportsAfArea == true && _supportsAfAreaJoined != true ? _afAnswer?.MergedHint ?? string.Empty : string.Empty;

    public bool IsMergedAfHintVisible => MergedAfHint.Length > 0;
    // ---- Ctrl+F: one AF on each camera ----
    // The press is the AutoFocus that the Agent offers in each camera's row of its state, and whether it may be sent is that row's own
    // permission: the screen adds only what it alone knows (the preparation screen is shown, no capture is under way, nothing else is being
    // sent). The first camera is sent at once. The next one is sent only after the first state read that follows the first press, only when
    // that read comes within FocusSecondWindow, and only when its conditions still hold then; otherwise it is dropped, not kept for later and
    // not sent again. A press of any other kind, a closed window or a lost trust ends the wait. No timer is involved: the wait ends with the
    // state read, which is what the screen reads at every poll. The window is measured on the clock that only moves forward (the options'
    // Elapsed), so setting the PC's clock neither stretches nor shortens it.

    internal static readonly TimeSpan FocusSecondWindow = TimeSpan.FromSeconds(1);
    internal const string FocusGuideText = "Ctrl+F: 枠（□）の位置で 2 台とも AF";

    private WpdV3PressStatus? FocusPressOf(string alias) => _state?.Focus.FirstOrDefault(row => row.Alias == alias)?.AutoFocus;

    // Whether one camera's AF may be sent now, from the Agent's row and the screen's own conditions. The busy flag and the state the last
    // press was sent against are left out: the press itself sets them, and they are looked at where a press starts.
    private bool FocusAllowedFor(string alias) =>
        !_closing && TrustedStage && _state is not null && _screenAllowsActions && !RecordingDestinationPreparationActive &&
        !_calibrationPage.IsPressing && IsPreparationVisible && !CaptureUnderWay && FocusPressOf(alias) is { Allowed: true };

    // The cameras Ctrl+F sends to, left first and right next as the layout of the joined picture has them (the order of the state without a layout).
    private string[] FocusTargets() =>
        _state is null ? [] : WpdRigPlacement.InPlacedOrder(_state.Focus, row => row.Alias, _rigLayout)
            .Where(row => FocusAllowedFor(row.Alias)).Select(row => row.Alias).ToArray();

    private bool CanFocusAtFrames => _focusRun is null && !_busy && _sentAgainst is null && FocusTargets().Length > 0;

    // The cameras that the Agent allows at the time of the key, in the order of its state; the first is sent now and each next one waits
    // for the state read that follows the press before it.
    private async Task FocusAtFramesAsync()
    {
        if (!CanFocusAtFrames)
            return;
        var targets = FocusTargets();
        var run = new FocusAtFramesRun(_options.Elapsed);
        _focusRun = run;
        try
        {
            for (var index = 0; index < targets.Length; index++)
            {
                if (index > 0 && !await run.NextStateAsync().ConfigureAwait(true))
                {
                    SayFocusNotSent(targets[index], run);
                    return;
                }

                var sent = await SendFocusAsync(targets[index], run, offerNext: index + 1 < targets.Length, later: index > 0).ConfigureAwait(true);
                if (sent == FocusSend.NotSent && index > 0)
                    SayFocusNotSent(targets[index], run);
                if (sent != FocusSend.Answered)
                    return;
            }
        }
        finally
        {
            run.Cancel();
            if (ReferenceEquals(_focusRun, run))
                _focusRun = null;
            NotifyControls();
        }
    }

    // The second camera's AF was not sent: the screen dropped it (the state read came too late, or the Agent no longer allowed it). That is
    // the screen's own decision, so it says so. A run that another press or the closing of the window ended says nothing: that press is
    // the person's own, and its sentence is the one that shows.
    private void SayFocusNotSent(string alias, FocusAtFramesRun run)
    {
        if (run.Cancelled || _closing || _closed)
            return;
        var text = FocusNotSentText(alias);
        _notice = _notice.Length == 0 ? text : _notice + "\n" + text;
    }

    // The one place that sends an AF press: Ctrl+F and the AF button of one camera both go through it.
    private static Task<WpdV3Reply<WpdV3PressResult>> AutoFocusOf(IWpdCameraAgentClientV3 client, string alias, CancellationToken token) =>
        client.FocusAsync(WpdV3Press.AutoFocus, alias, token);

    private enum FocusSend { NotSent, NotAnswered, Answered }

    // Answered: the Agent answered the press: it took it, or it refused it as not allowed in its own state. An answer that did not come,
    // a distrusted Agent and any other refusal send nothing to the next camera. NotSent: the screen did not send the press at all.
    private async Task<FocusSend> SendFocusAsync(string alias, FocusAtFramesRun run, bool offerNext, bool later)
    {
        var answered = false;
        var dispatched = false;
        await SendAsync(async (client, token) =>
            {
                dispatched = true;
                var reply = await AutoFocusOf(client, alias, token).ConfigureAwait(true);
                answered = reply.Succeeded || reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed;
                // Opened while the Agent lock is still held, so that no read of the state can come between the answer and the wait.
                if (answered && offerNext)
                    run.Offer();
                return reply;
            },
            canSend: () => !run.Cancelled && FocusAllowedFor(alias) && (!later || (_sentAgainst is null && run.WithinWindow())),
            focusRun: run).ConfigureAwait(true);
        return answered ? FocusSend.Answered : dispatched ? FocusSend.NotAnswered : FocusSend.NotSent;
    }

    // What one Ctrl+F holds between its presses. The wait for the next camera is opened by the answer to a press and ends with the first
    // state that is applied after it: true when that state came within the window and nothing has ended the run since.
    private sealed class FocusAtFramesRun(Func<TimeSpan> elapsed)
    {
        private TaskCompletionSource<bool>? _next;
        private TimeSpan _offeredAt;

        public bool Cancelled { get; private set; }

        public void Offer()
        {
            _offeredAt = elapsed();
            _next = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
        }

        public bool WithinWindow() => elapsed() - _offeredAt <= FocusSecondWindow;

        public Task<bool> NextStateAsync() => _next?.Task ?? Task.FromResult(false);

        public void StateApplied(bool hasState) => _next?.TrySetResult(hasState && !Cancelled && WithinWindow());

        public void Cancel()
        {
            Cancelled = true;
            _next?.TrySetResult(false);
        }
    }

    // ---- The AF button of one camera ----
    // One press asks for one AF on that camera only: the same AutoFocus press as Ctrl+F sends to it, through the same send, so the same
    // checks apply (the Agent's row allows it, the preparation screen is shown, nothing else is being sent or under way). Left is the first
    // camera of the Agent's state and right the second (the state lists the cameras in the order of the registered identities). The name
    // of the camera is the alias that the state gives. The Agent's row decides whether the press is allowed and says why not; the screen
    // judges nothing of focus. A press sends once: nothing is sent again, and nothing is kept for later when the press cannot be sent.

    internal const string AfSideLeft = "Left";
    internal const string AfSideRight = "Right";

    /// <summary>The AF press of one camera alone. It takes <see cref="AfSideLeft"/> or <see cref="AfSideRight"/>.</summary>
    public ICommand AfOneCommand => _afOne;

    public string AfLeftName => AfOneName(AfSideLeft);
    public string AfRightName => AfOneName(AfSideRight);
    public string AfLeftToolTip => AfOneToolTip(AfSideLeft);
    public string AfRightToolTip => AfOneToolTip(AfSideRight);
    public string AfLeftHelp => AfOneHelp(AfSideLeft);
    public string AfRightHelp => AfOneHelp(AfSideRight);

    /// <summary>
    /// A button is shown only on a side that has a camera row in the state: not before the first state, not when the Agent has no AF row,
    /// and for the right button not when the state has one camera row only. A side without a row is hidden, not collapsed, so that the
    /// other buttons of the cross keep their places (#456).
    /// </summary>
    public System.Windows.Visibility AfLeftVisibility => AfOneVisibility(AfSideLeft);
    public System.Windows.Visibility AfRightVisibility => AfOneVisibility(AfSideRight);

    private System.Windows.Visibility AfOneVisibility(string side) =>
        AfOneRow(side) is null ? System.Windows.Visibility.Hidden : System.Windows.Visibility.Visible;

    internal static string AfOneNameText(string side, string alias) =>
        $"{(side == AfSideLeft ? "左" : "右")}のカメラ（{alias}）だけ AF";

    // The row of the camera at a side of the joined picture: found by its alias in the layout the Agent answered, so a swap sends the AF of a
    // button to the camera that is shown at its side (#463). Without a layout the first row is the left one and the second the right one.
    private WpdV3FocusRow? AfOneRow(string? side) => _state?.Focus is { } rows
        ? side switch
        {
            AfSideLeft => WpdRigPlacement.ItemAt(rows, row => row.Alias, _rigLayout, WpdRigSide.Left),
            AfSideRight => WpdRigPlacement.ItemAt(rows, row => row.Alias, _rigLayout, WpdRigSide.Right),
            _ => null,
        }
        : null;

    private string AfOneName(string side) => AfOneRow(side) is { } row ? AfOneNameText(side, row.Alias) : string.Empty;

    // The Agent's reason while its row does not allow the press; while its row allows it and only the screen holds it back for a reason it
    // knows (AfScreenReason), that sentence; otherwise the name of the button.
    private string AfOneToolTip(string side) => AfOneRow(side) is { } row
        ? row.AutoFocus.Allowed ? AfScreenReason(forBoth: false) is { Length: > 0 } screen ? screen : AfOneNameText(side, row.Alias) : row.AutoFocus.Reason
        : string.Empty;

    private string AfOneHelp(string side) => AfOneRow(side) is { } row
        ? row.AutoFocus.Allowed ? AfScreenReason(forBoth: false) : row.AutoFocus.Reason
        : string.Empty;

    // The sentences of the reasons that only the screen knows (#456, the owner's answer of 2026-12-15). Both are the Agent's own sentences
    // for the same states (the focus reasons of the capture stage text), so the wording does not change when the Agent's row takes over.
    internal const string AfWaitForPreviousText = "前の操作が終わるまで待ってください";
    internal const string AfCaptureRunningText = "撮影中です";

    // Why an AF button cannot be pressed although the Agent's row allows it, when that is something only the screen knows and it is a short
    // wait: a press that was sent and not answered yet (the state it was sent against was not replaced), the Ctrl+F run that waits for its
    // second camera (for the button of both cameras only: the button of one camera ends that wait), a calibration button that was pressed,
    // and the press of the capture button that the Agent has not yet reported as a capture under way. Empty otherwise: a screen that is
    // closing, an Agent that is not trusted, no state, a screen that does not allow actions, the settings screen and the preparation of the
    // recording destination (the card with the buttons is hidden or the Agent's own row gives the reason then) have no sentence of their own.
    private string AfScreenReason(bool forBoth)
    {
        if (_closing || !TrustedStage || _state is null || !_screenAllowsActions || RecordingDestinationPreparationActive || !IsPreparationVisible)
            return string.Empty;
        if (_busy || _sentAgainst is not null || (forBoth && _focusRun is not null))
            return AfWaitForPreviousText;
        // The buttons of one camera wait for the layout after a press of the placement (#464 U1); the button of both cameras does not.
        if (!forBoth && _sideAfHeldForLayout)
            return AfWaitForPreviousText;
        if (_calibrationPage.IsPressing)
            return AfWaitForPreviousText;
        return CaptureUnderWay ? AfCaptureRunningText : string.Empty;
    }

    // The Agent's own reason of one camera's row, whatever the screen holds back: empty while the row allows the press.
    private string AfRowReason(string side) => AfOneRow(side) is { AutoFocus.Allowed: false } row ? row.AutoFocus.Reason : string.Empty;

    // ---- The AF button of both cameras (#456) ----
    // One press does exactly what one press of Ctrl+F does, through the same command (FocusAtFramesCommand), so the same send, the same
    // second-press rule and the same conditions apply, and the button can be pressed exactly when Ctrl+F is acted on. It is shown only when
    // both sides have a camera row (hidden, not collapsed, so that the cross keeps its places). Its words are the existing ones: the guide
    // line of Ctrl+F, and, while the Agent's rows of both cameras do not allow AF, the reasons of the left and the right button.

    /// <summary>The press of the button of both cameras: the same command as Ctrl+F.</summary>
    public ICommand AfBothCommand => _focusAtFrames;

    public System.Windows.Visibility AfBothVisibility =>
        AfOneRow(AfSideLeft) is not null && AfOneRow(AfSideRight) is not null ? System.Windows.Visibility.Visible : System.Windows.Visibility.Hidden;

    public string AfBothName => AfBothVisibility == System.Windows.Visibility.Visible ? FocusGuideText : string.Empty;

    public string AfBothToolTip => AfBothHelp.Length > 0 ? AfBothHelp : AfBothName;

    // The reasons of the left and the right button, only while neither camera's row allows AF (Ctrl+F needs one camera only). While at
    // least one row allows it and only the screen holds the press back, the screen's own sentence (AfScreenReason), as for the buttons of
    // one camera; when it has none, the button has no reason and is pressable.
    public string AfBothHelp
    {
        get
        {
            if (AfBothVisibility != System.Windows.Visibility.Visible)
                return string.Empty;
            string[] rowReasons = [AfRowReason(AfSideLeft), AfRowReason(AfSideRight)];
            return rowReasons.All(reason => reason.Length > 0)
                ? string.Join("\n", rowReasons.Distinct(StringComparer.Ordinal))
                : AfScreenReason(forBoth: true);
        }
    }

    // The press is the Ctrl+F press for one camera. The state the last press was sent against must have been replaced, as for every press,
    // and the layout must have been read after the last press of the placement (#464 U1).
    private bool CanFocusOne(string? side) =>
        !_busy && _sentAgainst is null && !_sideAfHeldForLayout && AfOneRow(side) is { } row && FocusAllowedFor(row.Alias);

    private Task FocusOneAsync(string? side)
    {
        if (!CanFocusOne(side) || AfOneRow(side) is not { } row)
            return Task.CompletedTask;
        var alias = row.Alias;
        // A press of another kind ends a Ctrl+F that waits for its next camera (SendAsync), and a press sent while another is being
        // answered is dropped, not kept: the check is made again where the send starts.
        return SendAsync((client, token) => AutoFocusOf(client, alias, token),
            canSend: () => _sentAgainst is null && !_sideAfHeldForLayout && FocusAllowedFor(alias));
    }

    // The Agent's sentences of each camera's AF: the row's own text and, while AF is not allowed, the reason of the press. The list keeps
    // its instance while its contents are the same, so the screen does not lay its lines out again at every read.
    private void SetFocusLines()
    {
        string[] lines = _state is null ? [] :
            _state.Focus.SelectMany(row => new[] { row.Text, row.AutoFocus.Allowed ? string.Empty : row.AutoFocus.Reason }
                .Where(sentence => sentence.Length > 0).Distinct(StringComparer.Ordinal)
                .Select(sentence => $"{row.Alias}: {sentence}")).ToArray();
        if (!lines.SequenceEqual(_focusLines, StringComparer.Ordinal))
            _focusLines = lines;
    }

    // The click on a camera's picture is taken under the conditions of the focus presses (the screen allows actions, the preparation screen
    // is shown, no capture is waited for, nothing is under way and the state was read after the last press), in the per-camera view only,
    // and only where the Agent's entry for that camera allows a click. The busy flag is left out here because the press itself sets it.
    private bool AfClickAllowed(string alias) =>
        !_closing && TrustedStage && _client is IWpdAfAreaClient && _state is not null && _screenAllowsActions && _sentAgainst is null &&
        !RecordingDestinationPreparationActive && !_calibrationPage.IsPressing && IsPreparationVisible && IsPerCameraView &&
        !CaptureUnderWay && PaneOf(alias) is { HasClickableAfEntry: true };

    private WpdLivePaneViewModel? PaneOf(string alias) => _panes.FirstOrDefault(pane => pane.Alias == alias);

    // A capture is waited for, or the Agent says one is under way. Used by every control that must be off then.
    private bool CaptureUnderWay => _waitingForCapture ||
        _state?.Capture.Status is WpdV3CaptureStatus.StoppingLive or WpdV3CaptureStatus.Capturing or WpdV3CaptureStatus.Composing;

    /// <summary>
    /// The press that shoots one camera alone (#351): one press for the camera named by the parameter, sent only when the camera has a button
    /// from the Agent's answer and the Agent allows a capture. It takes the camera name (a string) and is gated like the focus presses are.
    /// </summary>
    public ICommand OneCameraCommand => _oneCamera;

    // The one place that says whether a camera's one-camera button can be pressed and, if not, why. The Agent decides for each camera: the
    // permission is the capture.allowed of that camera in the answer to oneCameraCapture and the reason is its capture.reason, shown as it
    // came. The capture row of the state (the pair capture, which waits for the joined picture) is not looked at here, so a joined picture
    // that is not drawn yet does not hold a one-camera press. The screen adds only what it alone knows: no state yet, a press being sent or
    // answered, a capture under way, the calibration flow, and a screen that does not allow actions. It makes no sentence of its own except
    // the existing wait sentence; a press that the screen holds back for its own reason has no reason shown.
    private (bool Pressable, string Reason) OneCameraGate(string alias)
    {
        if (_oneCameraAnswer is null || PaneOf(alias) is not { HasOneCameraButton: true } || !IsPerCameraView || !IsPreparationVisible)
            return (false, string.Empty);
        if (_oneCameraAnswer.Buttons.FirstOrDefault(button => button.Alias == alias) is not { } entry)
            return (false, string.Empty);
        if (_state is null || _sentAgainst is not null || CaptureUnderWay)
            return (false, WaitingOrEnded);
        if (!entry.CaptureAllowed)
            return (false, entry.CaptureReason);
        var pressable = !CalibrationHoldsCaptureControls && ReadyForAgentPress && _client is IWpdOneCameraClient;
        return (pressable, string.Empty);
    }

    // One press sends one CaptureOne for the camera of the button, against the placement serial the state shows now (the per-camera view has
    // no placed picture, so the serial of the state is the one on the screen). The Agent decides whether that is still the current one and
    // refuses with its own sentence if not. Nothing is sent again, nothing is sent without a person's press, and nothing is sent at start or
    // when the view is switched.
    private Task CaptureOneAsync(string alias)
    {
        if (!OneCameraGate(alias).Pressable || _state is not { } shown)
            return Task.CompletedTask;
        var seenSerial = shown.Placement.Serial;
        _waitingForCapture = true;
        _capturePressName = "CaptureOne";
        return SendAsync((client, token) => ((IWpdOneCameraClient)client).CaptureOneAsync(alias, seenSerial, token), capture: true);
    }

    // ---- the place of the two cameras in the joined picture (#463) ----
    // The Agent answers which camera is at the left and which at the right, the heading of each side, the sentences about the layout and
    // whether the two may be swapped now. The screen arranges its panes by that answer, shows the sentences as they came and sends the one
    // press a person made (the button, or a heading band dragged onto the other). A press names the layout serial of the answer that was on the
    // screen; the Agent checks it. Nothing is sent without a person's press, nothing is sent again, and no timer is involved.

    /// <summary>True when the Agent answered a layout, so the heading bands and the swap button are shown.</summary>
    public bool IsRigLayoutAvailable => _rigLayout is not null && IsPreparationVisible;

    /// <summary>The sentence of the Agent about the layout (what the picture shows). Empty when there is none.</summary>
    public string RigLayoutLine => IsRigLayoutAvailable ? _rigLayout!.Line : string.Empty;

    /// <summary>The sentence of the Agent about the record the layout belongs to. Empty when there is none.</summary>
    public string RigLayoutRecordNote => IsRigLayoutAvailable ? _rigLayout!.RecordNote : string.Empty;

    public bool IsRigLayoutLineVisible => RigLayoutLine.Length > 0;

    public bool IsRigLayoutRecordNoteVisible => RigLayoutRecordNote.Length > 0;

    /// <summary>
    /// True while the Agent's answer says the placement is not the one of the calibration in force. Only the answer's flag decides it: the
    /// sentence is not read. False without an answer (an Agent that gives no layout, or none read yet), so then no mark is shown.
    /// </summary>
    public bool IsRigLayoutNotCalibrated => IsRigLayoutAvailable && !_rigLayout!.Calibrated;

    /// <summary>The Agent's sentence about the layout, as the help text of the [並び・向き] button while its mark is shown. Empty otherwise.</summary>
    public string RigLayoutMarkHelpText => IsRigLayoutNotCalibrated ? RigLayoutLine : string.Empty;

    /// <summary>
    /// True while the joined view has no picture on the screen and the Agent has a sentence about the layout: the sentence is then also said in
    /// the place of the picture. With a picture on the screen (a draft placement that can be drawn) nothing is added above it, and the sentence
    /// stays only under the picture. Nothing here is a condition of capture, output or AF.
    /// </summary>
    public bool IsJoinedPlacementLineVisible => IsJoinedView && _liveImage is null && IsRigLayoutLineVisible;

    /// <summary>The Agent's sentence about the layout, as it came, for the place of the joined picture. Empty while it is not shown there.</summary>
    public string JoinedPlacementLineText => IsJoinedPlacementLineVisible ? RigLayoutLine : string.Empty;

    /// <summary>
    /// True while the bubble under [並び・向き] is open. A state of the screen only: setting it sends nothing to the Agent. It cannot be
    /// opened while the screen does not offer the layout, and it closes when the layout is gone, when a result or the settings replace
    /// the preparation, and when the connection is let go.
    /// </summary>
    public bool IsRigLayoutPanelOpen
    {
        get => _rigLayoutPanelOpen;
        set
        {
            var open = value && IsRigLayoutAvailable;
            if (!SetProperty(ref _rigLayoutPanelOpen, open) && open != value)
            {
                // A request to open that is not taken: the screen is told again, so that its toggle and bubble go back to closed.
                OnPropertyChanged(nameof(IsRigLayoutPanelOpen));
            }
        }
    }

    // The bubble is closed whenever the screen no longer offers the layout (the Agent answers none, a result or the settings are on the
    // screen, the state is gone). The screen is told when it closes.
    private void CloseRigLayoutPanelUnlessOffered()
    {
        if (_rigLayoutPanelOpen && !IsRigLayoutAvailable)
            CloseRigLayoutPanel();
    }

    private void CloseRigLayoutPanel()
    {
        if (!_rigLayoutPanelOpen)
            return;
        _rigLayoutPanelOpen = false;
        OnPropertyChanged(nameof(IsRigLayoutPanelOpen));
    }

    /// <summary>The reason the Agent gives while the swap is not allowed. Empty while it is allowed.</summary>
    public string SwapSidesReason => IsRigLayoutAvailable && !_rigLayout!.SwapAllowed ? _rigLayout.SwapReason : string.Empty;

    public bool IsSwapSidesReasonVisible => SwapSidesReason.Length > 0;

    /// <summary>The press of the swap button: the same as the drop of one heading band onto the other.</summary>
    public ICommand SwapSidesCommand => _swapSides;

    /// <summary>The press made by dropping the heading band of one camera onto the band of the other. It takes a <see cref="WpdBandDrop"/>.</summary>
    public ICommand SwapSidesByDropCommand => _swapSidesByDrop;

    /// <summary>
    /// The window tells that the heading band of one camera was let go over a band. A drop that the command takes is one press of the
    /// swap; a drop of one band on the other that is not taken now says the Agent's reason (the command runs nothing while it cannot
    /// execute, so the reason is told here). Nothing is sent for a drop that is not taken.
    /// </summary>
    internal void DropBand(WpdBandDrop drop)
    {
        if (_swapSidesByDrop.CanExecute(drop))
        {
            _swapSidesByDrop.Execute(drop);
            return;
        }

        SayDropNotTaken(drop);
    }

    // The one place that says whether the two cameras can be swapped now: the Agent's own answer (swapSides.allowed) and the screen's
    // conditions every press has. The Agent's reason is shown as it came while it does not allow.
    private bool CanSwapSides =>
        IsRigLayoutAvailable && _rigLayout!.SwapAllowed && _client is IWpdRigLayoutClient && ReadyForAgentPress && !CaptureUnderWay;

    // The same conditions inside the hold of the press. The press itself is what is busy there, so being busy is not asked again.
    private bool CanSendSwapSides() =>
        IsRigLayoutAvailable && _rigLayout!.SwapAllowed && _client is IWpdRigLayoutClient && !_closing && TrustedStage && _state is not null &&
        _sentAgainst is null && _screenAllowsActions && !RecordingDestinationPreparationActive && !_calibrationPage.IsPressing && !CaptureUnderWay;

    // A drop counts only when it names the two cameras of the layout the screen shows, one on the other.
    private bool CanSwapSidesByDrop(WpdBandDrop drop) =>
        CanSwapSides && _rigLayout is { } layout && layout.SideOf(drop.FromAlias) is { } from && layout.SideOf(drop.OnAlias) is { } on && from != on;

    // One press sends one SwapSides against the layout serial that was on the screen. The layout is read again in the same hold, so the
    // screen shows the order the Agent holds now whether the press was taken or refused; a refusal is told in the Agent's sentence read
    // again (swapSides.reason), and in the sentence of the refusal only when the Agent gives no reason. A press that the screen does not
    // send after all (the layout on the screen changed while it waited) is told as a drop that is not taken is (#464 L-10).
    private async Task SwapSidesAsync(WpdBandDrop? drop)
    {
        if (drop is null ? !CanSwapSides : !CanSwapSidesByDrop(drop))
        {
            SayDropNotTaken(drop);
            return;
        }

        if (_rigLayout is not { } shown)
            return;
        var seenSerial = shown.RigLayoutSerial;
        // Whether this press was refused is kept in this call only: a press of the swap or of a turn made while this one waits for the
        // Agent's lock or for its own end must not read or clear the mark of another (#465).
        var refused = false;
        var sent = false;
        await SendAsync(async (client, token) =>
            {
                sent = true;
                var was = HoldSideAfForPress(swap: true);
                var reply = await ((IWpdRigLayoutClient)client)
                    .SwapSidesAsync(new WpdV3SwapSidesPress { SeenRigLayoutSerial = seenSerial }, token).ConfigureAwait(true);
                await ReadRigLayoutAfterPressAsync(client, reply, was, token).ConfigureAwait(true);
                refused = reply.Refusal is not null;
                return reply;
            },
            canSend: () => CanSendSwapSides() && _rigLayout?.RigLayoutSerial == seenSerial,
            namesOwnSerial: true).ConfigureAwait(true);
        if (refused && _rigLayout is { SwapAllowed: false, SwapReason.Length: > 0 } reread)
        {
            SetPlacementNotice(reread.SwapReason);
        }
        else if (!sent)
        {
            SayPlacementPressNotTaken(SwapSidesReason, swap: true);
        }

        NotifyControls();
    }

    // A band dropped on the band of the other camera that is not taken because the Agent does not allow the swap now: the person has not
    // seen the button, so the Agent's own reason (swapSides.reason) is told in the notice. Nothing is sent. A drop on the same band, on a
    // band of no camera of the layout, or outside the bands is not a swap that was asked for, and says nothing; so does a swap that the Agent
    // allows but the screen holds back (busy), and a reason that the Agent does not give. A notice that tells the Agent has gone stays.
    private void SayDropNotTaken(WpdBandDrop? drop)
    {
        if (drop is null || _closing || _closed || _rigLayout is not { } layout ||
            layout.SideOf(drop.FromAlias) is not { } from || layout.SideOf(drop.OnAlias) is not { } on || from == on)
        {
            return;
        }

        if (SayPlacementPressNotTaken(SwapSidesReason, swap: true))
            NotifyControls();
    }

    // The one place that tells a press of the placement that was not sent: a drop that is not taken, and a press of the swap or of a turn
    // that the screen did not send after all (#464 L-10). The sentence is the Agent's own reason for the layout on the screen now
    // (swapSides.reason or turn.reason); the screen makes none. No reason and a closing screen say nothing. A notice that is already shown
    // stays whatever it tells (the Agent has gone, a press whose answer did not come, the refusal of another press, an export): the reason
    // of a press that was not sent is the least of them and is never written over one. Only a notice that was itself a reason for the
    // placement (this one's earlier text, or the reason read again after a refused press) is replaced, by the reason of the layout shown
    // now. When another notice stays, the reason is shown in the one line beside the layout lines instead (PlacementAsideReason), so that a
    // person who pressed or dropped is told why it was not taken without that notice being erased. True when something on the screen changed.
    private bool SayPlacementPressNotTaken(string reason, bool swap = false)
    {
        if (_closing || _closed)
            return false;
        if (reason.Length == 0)
        {
            // A press that the Agent gives no reason for tells nothing, and takes the line of an earlier press away.
            var hadAside = _placementAsideAsked;
            _placementAsideAsked = false;
            return hadAside;
        }

        if (_notice.Length > 0 && _notice != _placementNotice)
        {
            _placementAsideIsSwap = swap;
            _placementAsideAsked = true;
            return true;
        }

        SetPlacementNotice(reason);
        return true;
    }

    // The notice is the Agent's reason for the placement (swapSides.reason or turn.reason): kept, so that a later reason of the same kind
    // may replace it and a notice of any other kind may not be replaced by it.
    private void SetPlacementNotice(string reason)
    {
        _notice = reason;
        _placementNotice = reason;
        _placementAsideAsked = false;
    }

    // The screen holds no reason of the placement for a connection that ended: the notice that was the old Agent's reason is let go (it would
    // block the reason of the new Agent), and so is the line beside the layout lines. A notice of any other kind stays.
    private void ForgetPlacementNotice()
    {
        if (_placementNotice.Length > 0 && _notice == _placementNotice)
            _notice = string.Empty;
        _placementNotice = string.Empty;
        _placementAsideAsked = false;
    }

    /// <summary>
    /// The Agent's own reason for the press or drop of the placement that was not taken while another notice is on the screen: the notice
    /// stays, and the reason is shown in a line of its own. It is the reason of the layout shown now (swapSides.reason or turn.reason, as the
    /// Agent gave it); the screen makes no sentence. Empty when no such press was made, when the Agent gives no reason, or when no other notice is shown.
    /// </summary>
    public string PlacementAsideReason =>
        _placementAsideAsked && _notice.Length > 0 && _notice != _placementNotice
            ? (_placementAsideIsSwap ? SwapSidesReason : TurnCameraReason)
            : string.Empty;

    public bool IsPlacementAsideReasonVisible => PlacementAsideReason.Length > 0;

    // Called in the hold of a press of the placement, just before it goes out (#464 U1). The AF buttons of one camera are held from here: an
    // answer that does not come may still be a press the Agent took. Gives back whether they were held before, for a refusal to put back.
    private (bool Held, bool BySwap) HoldSideAfForPress(bool swap)
    {
        var was = (Held: _sideAfHeldForLayout, BySwap: _sideAfHeldBySwap);
        _sideAfHeldForLayout = true;
        // A swap in the hold stays in it, also when a turn is pressed after the swap while the layout has not been read.
        _sideAfHeldBySwap |= swap;
        // A press that goes out starts the wait again: the layout that is read after it is the one that is waited for.
        _layoutReadsMissedWhileSideAfHeld = 0;
        return was;
    }

    // The layout is read again in the same hold as the press. A press the Agent refused changed nothing, so the AF buttons of one camera are
    // as they were before it; a press that was taken keeps them held until a read gives the layout (ReadRigLayoutAsync lets them go).
    private Task ReadRigLayoutAfterPressAsync(IWpdCameraAgentClientV3 client, WpdV3Reply<WpdV3PressResult> reply,
        (bool Held, bool BySwap) was, CancellationToken token)
    {
        if (reply.Refusal is not null)
        {
            _sideAfHeldForLayout = was.Held;
            _sideAfHeldBySwap = was.BySwap;
        }

        return ReadRigLayoutAsync(client, token);
    }

    // ---- the turn of one camera's picture (#463, stage 2) ----
    // The Agent answers how many quarter turns each side is shown with and whether a turn may be pressed now (turn.allowed). The screen
    // draws each camera's own picture at that angle and sends the one press a person made: [右に 90° 回す] is Clockwise, [左に 90° 回す] is
    // Counterclockwise, for the camera of the pane the button is in. A press names the layout serial of the answer that was on the screen,
    // the layout is read again in the same hold, and nothing is sent again. An Agent that answers no turn (turn is null) gets no button and
    // its pictures are drawn as they always were. The press of both cameras together (TurnBoth) is one more button beside the swap: it
    // turns the picture of each camera by the same direction in one press, so that two cameras set up sideways are not turned one after the other.

    /// <summary>True when the Agent offers the turn, so each pane shows its two turn buttons.</summary>
    public bool IsRigLayoutTurnOffered => IsRigLayoutAvailable && _rigLayout!.TurnOffered;

    /// <summary>The reason the Agent gives while a turn is not allowed. Empty while it is allowed, and when no turn is offered.</summary>
    public string TurnCameraReason => IsRigLayoutTurnOffered && !_rigLayout!.TurnAllowed ? _rigLayout.TurnReason : string.Empty;

    public bool IsTurnCameraReasonVisible => TurnCameraReason.Length > 0;

    /// <summary>The press of [右に 90° 回す] of a pane. It takes the alias of the pane's camera.</summary>
    public ICommand TurnCameraClockwiseCommand => _turnCameraClockwise;

    /// <summary>The press of [左に 90° 回す] of a pane. It takes the alias of the pane's camera.</summary>
    public ICommand TurnCameraCounterclockwiseCommand => _turnCameraCounterclockwise;

    /// <summary>The press of [2 台とも右に 90° 回す]: the turn of both cameras together, clockwise.</summary>
    public ICommand TurnBothClockwiseCommand => _turnBothClockwise;

    /// <summary>The press of [2 台とも左に 90° 回す]: the turn of both cameras together, counterclockwise.</summary>
    public ICommand TurnBothCounterclockwiseCommand => _turnBothCounterclockwise;

    // The one place that says whether a camera's picture can be turned now: the Agent's own answer (turn.allowed), a camera of the layout,
    // and the screen's conditions every press has.
    private bool CanTurnCamera(string? alias) =>
        IsRigLayoutTurnOffered && _rigLayout!.TurnAllowed && _rigLayout.SideOf(alias) is not null && _client is IWpdRigLayoutClient &&
        ReadyForAgentPress && !CaptureUnderWay;

    // The same conditions inside the hold of the press. The press itself is what is busy there, so being busy is not asked again
    // (ReadyForAgentPress asks it, and SendAsync is busy before it asks this).
    private bool CanSendTurnCamera(string alias) =>
        IsRigLayoutTurnOffered && _rigLayout!.TurnAllowed && _rigLayout.SideOf(alias) is not null && _client is IWpdRigLayoutClient &&
        !_closing && TrustedStage && _state is not null && _sentAgainst is null && _screenAllowsActions &&
        !RecordingDestinationPreparationActive && !_calibrationPage.IsPressing && !CaptureUnderWay;

    // One press sends one TurnCamera against the layout serial that was on the screen, for the camera of the pane. The layout is read again
    // in the same hold, so the screen draws the angle the Agent holds now whether the press was taken or refused; a refusal is told in the
    // Agent's sentence read again (turn.reason), and in the sentence of the refusal only when the Agent gives no reason.
    private async Task TurnCameraAsync(string? alias, WpdV3TurnDirection direction)
    {
        if (alias is null || !CanTurnCamera(alias) || _rigLayout is not { } shown)
            return;
        var seenSerial = shown.RigLayoutSerial;
        // Kept in this call only, as for the swap: the turn of one camera and the turn of both cameras do not share a mark (#465).
        var refused = false;
        var sent = false;
        await SendAsync(async (client, token) =>
            {
                sent = true;
                var was = HoldSideAfForPress(swap: false);
                var reply = await ((IWpdRigLayoutClient)client).TurnCameraAsync(new WpdV3TurnCameraPress
                    {
                        SeenRigLayoutSerial = seenSerial,
                        CameraAlias = alias,
                        Direction = direction,
                    }, token).ConfigureAwait(true);
                await ReadRigLayoutAfterPressAsync(client, reply, was, token).ConfigureAwait(true);
                refused = reply.Refusal is not null;
                return reply;
            },
            canSend: () => CanSendTurnCamera(alias) && _rigLayout?.RigLayoutSerial == seenSerial,
            namesOwnSerial: true).ConfigureAwait(true);
        if (refused && _rigLayout is { TurnOffered: true, TurnAllowed: false, TurnReason.Length: > 0 } reread)
        {
            SetPlacementNotice(reread.TurnReason);
        }
        else if (!sent)
        {
            SayPlacementPressNotTaken(TurnCameraReason);
        }

        NotifyControls();
    }

    // The same conditions as the turn of one camera, for the press of both cameras together: the Agent's own answer (turn.allowed) and the
    // screen's conditions every press has. The reason shown while it is not allowed is the one of the turn (TurnCameraReason).
    private bool CanTurnBoth =>
        IsRigLayoutTurnOffered && _rigLayout!.TurnAllowed && _client is IWpdRigLayoutClient && ReadyForAgentPress && !CaptureUnderWay;

    // The same conditions inside the hold of the press (the press itself is what is busy there).
    private bool CanSendTurnBoth() =>
        IsRigLayoutTurnOffered && _rigLayout!.TurnAllowed && _client is IWpdRigLayoutClient &&
        !_closing && TrustedStage && _state is not null && _sentAgainst is null && _screenAllowsActions &&
        !RecordingDestinationPreparationActive && !_calibrationPage.IsPressing && !CaptureUnderWay;

    // One press sends one TurnBoth against the layout serial that was on the screen. It is made like the turn of one camera: the layout is
    // read again in the same hold, a refusal is told in the Agent's sentence read again (turn.reason), and nothing is sent again.
    private async Task TurnBothAsync(WpdV3TurnDirection direction)
    {
        if (!CanTurnBoth || _rigLayout is not { } shown)
            return;
        var seenSerial = shown.RigLayoutSerial;
        // Kept in this call only: the turn of both cameras does not share its mark with the turn of one camera (#465).
        var refused = false;
        var sent = false;
        await SendAsync(async (client, token) =>
            {
                sent = true;
                var was = HoldSideAfForPress(swap: false);
                var reply = await ((IWpdRigLayoutClient)client).TurnBothAsync(new WpdV3TurnBothPress
                    {
                        SeenRigLayoutSerial = seenSerial,
                        Direction = direction,
                    }, token).ConfigureAwait(true);
                await ReadRigLayoutAfterPressAsync(client, reply, was, token).ConfigureAwait(true);
                refused = reply.Refusal is not null;
                return reply;
            },
            canSend: () => CanSendTurnBoth() && _rigLayout?.RigLayoutSerial == seenSerial,
            namesOwnSerial: true).ConfigureAwait(true);
        if (refused && _rigLayout is { TurnOffered: true, TurnAllowed: false, TurnReason.Length: > 0 } reread)
        {
            SetPlacementNotice(reread.TurnReason);
        }
        else if (!sent)
        {
            SayPlacementPressNotTaken(TurnCameraReason);
        }

        NotifyControls();
    }

    // The layout is optional: an Agent without it answers UnsupportedOperation to the first read and is not asked again. A read that is
    // refused for another reason leaves no layout until one has been read, and is made again at the next pass. After one read, a read that
    // is refused for another reason keeps the layout of the last answer, so that the headings, the angles, the order and the targets of the
    // AF buttons do not fall back to the old order for one pass; a press made against a serial that is no longer the Agent's is refused by the
    // Agent. Nothing is sent here but the read.
    private async Task ReadRigLayoutAsync(IWpdCameraAgentClientV3 client, CancellationToken token)
    {
        if (_supportsRigLayout == false || _closing || client is not IWpdRigLayoutClient layoutClient)
            return;

        var reply = await layoutClient.ReadRigLayoutAsync(token).ConfigureAwait(true);
        if (reply.Value is not { } answer)
        {
            // An answer whose content broke the agreement was set aside by the client (#465). The layout is only shown, so the read is
            // dropped as a refused one is and everything else goes on; the line names the rule and no value of the answer. The layout is
            // read at every pass, so the line is written only while no other issue is told there: a read set aside again does not hide an
            // issue of another read from the diagnostics (#464 U2). While another issue holds that line, the rule is kept in a line of its
            // own, one value written over at each read, so that the read set aside is still told once (#464 S4).
            if (reply.Refusal is { ResultCode: WpdCameraAgentProtocolV3Codec.RigLayoutNotUsedResultCode } notUsed)
            {
                _lastRigLayoutNotUsed = notUsed.Detail;
                if (_lastStateCommunicationIssue is null ||
                    _lastStateCommunicationIssue.StartsWith(RigLayoutNotUsedIssue, StringComparison.Ordinal))
                    _lastStateCommunicationIssue = RigLayoutNotUsedIssue + notUsed.Detail;
            }

            var unsupported = reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation;
            if (_supportsRigLayout != true && unsupported)
                _supportsRigLayout = false;
            if (_supportsRigLayout != true || unsupported)
                _rigLayout = null;
            // A hold that waits for a layout after a turn does not wait for ever (#465 B-5): the reads that gave none are counted, and at the
            // limit the buttons are let go; a turn leaves each camera on its side, so the order the screen holds still finds the camera. A
            // hold with a swap in it is not counted: it goes on until a read gives the layout or the connection is let go (#464 U1).
            if (_sideAfHeldForLayout && !_sideAfHeldBySwap && ++_layoutReadsMissedWhileSideAfHeld >= MaxLayoutReadsMissedWhileSideAfHeld)
            {
                _sideAfHeldForLayout = false;
                _layoutReadsMissedWhileSideAfHeld = 0;
            }

            ApplyRigLayoutToPanes();
            return;
        }

        _supportsRigLayout = true;
        _rigLayout = WpdRigLayoutView.From(answer);
        // The layout after a press of the placement is read: the AF buttons of one camera find their camera by it again (#464 U1).
        _sideAfHeldForLayout = false;
        _sideAfHeldBySwap = false;
        _layoutReadsMissedWhileSideAfHeld = 0;
        ApplyRigLayoutToPanes();
    }

    // The headings, the side words and the angle of each picture go to the panes as the Agent answered them; an Agent without a layout
    // gives the panes none, and their pictures are drawn as they always were.
    private void ApplyRigLayoutToPanes()
    {
        CloseRigLayoutPanelUnlessOffered();
        var layout = IsRigLayoutAvailable ? _rigLayout : null;
        foreach (var pane in _panes)
        {
            if (layout is null)
                pane.ApplyPlacement(null, null);
            else if (layout.SideOf(pane.Alias) is { } side)
                pane.ApplyPlacement(layout.HeadingOf(pane.Alias), side == WpdRigSide.Left ? "左" : "右", layout.PictureAngleOf(pane.Alias));
            else
                pane.ApplyPlacement(null, null);
        }
    }

    private void ApplyOneCameraToPanes()
    {
        foreach (var pane in _panes)
        {
            pane.ApplyOneCameraButton(_oneCameraAnswer?.Buttons.FirstOrDefault(button => button.Alias == pane.Alias)?.Button);
            pane.ApplyOneCameraReason(OneCameraGate(pane.Alias).Reason);
        }
    }

    // One click sends one press. The press is made here, before anything is sent, from the entry that was on the screen when the click was
    // made, and a click that makes none sends nothing. Nothing is sent again, and nothing is sent without a person's click.
    private Task AfClickAsync(WpdAfClick click)
    {
        if (!AfClickAllowed(click.Alias) || PaneOf(click.Alias) is not { } pane || pane.TryMakeAfPress(click.X, click.Y) is not { } press)
            return Task.CompletedTask;
        return SendAsync((client, token) => ((IWpdAfAreaClient)client).MoveAfAreaAsync(press, token),
            canSend: () => AfClickAllowed(click.Alias) && PaneOf(click.Alias)?.CanSendAfPress(press) == true);
    }

    // ---- the AF frames of both cameras from the joined picture (#442) ----
    // A person's click on the joined picture is sent as a pixel of that picture; the Agent finds each camera's place from the table that drew
    // the picture and decides what applies. Nothing here computes a place, and every sentence shown is the Agent's. One click moves the
    // frames and sends nothing else: the AF at the frames is Ctrl+F. At most one move is sent for one click, nothing is sent again, and no
    // timer is involved.

    /// <summary>A click on the joined picture: one press that moves the AF frame of both cameras. It takes a <see cref="WpdJoinedAfClick"/>.</summary>
    public ICommand JoinedMoveCommand => _joinedMove;

    // The joined picture is the one that is on screen and was drawn from the placement the answer names, at the size the answer measured.
    private bool JoinedAfMatchesPicture => IsJoinedView && _joinedAfAnswer is { FrameNumber: > 0 } answer && _liveFrame is { } frame &&
        answer.FrameWidth == frame.Width && answer.FrameHeight == frame.Height && answer.PlacementSerial == frame.PlacementSerial;

    private static WpdAfRectView JoinedAfRectOf(WpdV3AfRect? rect) =>
        rect is null ? default : new WpdAfRectView(rect.X, rect.Y, rect.Width, rect.Height);

    private WpdV3AfRect? JoinedAfReportedOf(int index) =>
        JoinedAfMatchesPicture && _joinedAfAnswer!.Cameras.Count > index ? _joinedAfAnswer.Cameras[index].Reported : null;

    // The camera of the answer whose frame is drawn on the picture on screen, or null when none is. The colour and the names below are
    // read from the camera's focus mark as the Agent gave it (true, false or null); nothing here judges focus.
    private WpdV3AfAreaJoinedCamera? JoinedAfDrawnCameraOf(int index) =>
        JoinedAfReportedOf(index) is not null ? _joinedAfAnswer!.Cameras[index] : null;

    /// <summary>The colour of the first camera's frame, from the focus mark of the body's own report: green, red or grey. See <see cref="WpdJoinedAfFrameLook"/>.</summary>
    public string JoinedAfReported1Stroke => WpdJoinedAfFrameLook.StrokeOf(JoinedAfDrawnCameraOf(0)?.FocusMark);

    /// <summary>The colour of the second camera's frame, from the focus mark of the body's own report: green, red or grey.</summary>
    public string JoinedAfReported2Stroke => WpdJoinedAfFrameLook.StrokeOf(JoinedAfDrawnCameraOf(1)?.FocusMark);

    /// <summary>The name of the first camera's frame for a screen reader, with the focus mark in words. Empty when no frame is drawn.</summary>
    public string JoinedAfReported1Name => JoinedAfNameOf(0);

    /// <summary>The name of the second camera's frame for a screen reader, with the focus mark in words. Empty when no frame is drawn.</summary>
    public string JoinedAfReported2Name => JoinedAfNameOf(1);

    /// <summary>What the colour of the first camera's frame means, in words. Empty when no frame is drawn.</summary>
    public string JoinedAfReported1HelpText => JoinedAfHelpOf(0);

    /// <summary>What the colour of the second camera's frame means, in words. Empty when no frame is drawn.</summary>
    public string JoinedAfReported2HelpText => JoinedAfHelpOf(1);

    // The name and the help of a camera whose frame is drawn on the joined picture, with the camera's place in the answer saying its side. Empty otherwise.
    private string JoinedAfNameOf(int index) =>
        JoinedAfDrawnCameraOf(index) is { } camera
            ? WpdJoinedAfFrameLook.NameOf(WpdRigPlacement.SideWordOf(camera.Alias, index, _rigLayout), camera.FocusMark)
            : string.Empty;

    private string JoinedAfHelpOf(int index) =>
        JoinedAfDrawnCameraOf(index) is { } camera ? WpdJoinedAfFrameLook.HelpOf(camera.FocusMark) : string.Empty;

    /// <summary>The place that was asked for on the joined picture (a white dotted frame), in pixels of that picture. Meaningful only when <see cref="IsJoinedAfRequestedVisible"/>.</summary>
    public WpdAfRectView JoinedAfRequested => JoinedAfRectOf(JoinedAfMatchesPicture ? _joinedAfAnswer!.Requested : null);

    public bool IsJoinedAfRequestedVisible => JoinedAfMatchesPicture && _joinedAfAnswer!.Requested is not null;

    /// <summary>The frame the first camera of the answer reported (coloured by <see cref="JoinedAfReported1Stroke"/>), in pixels of the joined picture.</summary>
    public WpdAfRectView JoinedAfReported1 => JoinedAfRectOf(JoinedAfReportedOf(0));

    public bool IsJoinedAfReported1Visible => JoinedAfReportedOf(0) is not null;

    /// <summary>The frame the second camera of the answer reported (coloured by <see cref="JoinedAfReported2Stroke"/>), in pixels of the joined picture.</summary>
    public WpdAfRectView JoinedAfReported2 => JoinedAfRectOf(JoinedAfReportedOf(1));

    public bool IsJoinedAfReported2Visible => JoinedAfReportedOf(1) is not null;

    /// <summary>The Agent's reason why a click on the joined picture is not taken now. Empty when it has none.</summary>
    public string JoinedAfClickReasonText => _joinedAfAnswer?.Click.Reason ?? string.Empty;

    /// <summary>The Agent's sentences for the joined picture, as they came: the line and why a click is not taken. Empty ones are left out.</summary>
    public IReadOnlyList<string> JoinedAfLines => _joinedAfLines;

    /// <summary>The Agent's line and reason of each camera, with the camera's name. A camera that has neither is left out.</summary>
    public IReadOnlyList<WpdJoinedAfCameraRow> JoinedAfCameraRows => _joinedAfRows;

    // The one place the answer is taken or dropped. The lists keep their instance while their contents are the same, so the screen does not
    // lay its lines out again at every read.
    private void SetJoinedAfAnswer(WpdV3AfAreaJoined? answer)
    {
        _joinedAfAnswer = answer;
        string[] lines = answer is null ? [] :
            new[] { answer.Line, answer.Click.Reason }.Where(text => text.Length > 0).Distinct(StringComparer.Ordinal).ToArray();
        if (!lines.SequenceEqual(_joinedAfLines, StringComparer.Ordinal))
            _joinedAfLines = lines;
        WpdJoinedAfCameraRow[] rows = answer is null ? [] :
            answer.Cameras.Where(camera => camera.Line.Length > 0 || camera.Reason.Length > 0)
                .Select(camera => new WpdJoinedAfCameraRow(camera.Alias, camera.Line, camera.Reason)).ToArray();
        if (!rows.SequenceEqual(_joinedAfRows))
            _joinedAfRows = rows;
    }

    // The conditions of the AF frame move, in the joined view only, with an Agent that has it.
    private bool JoinedPressGate() =>
        !_closing && TrustedStage && _client is IWpdAfAreaJoinedClient && _state is not null && _screenAllowsActions &&
        !RecordingDestinationPreparationActive && !_calibrationPage.IsPressing && IsPreparationVisible && IsJoinedView && !CaptureUnderWay;

    // A click: the gate of the per-camera click, and only where the Agent says that a click is taken on the joined picture. The busy
    // flag is left out of this method because the press itself sets it.
    private bool JoinedMoveAllowed() =>
        JoinedPressGate() && _sentAgainst is null && _liveFrame is not null && _joinedAfAnswer is { FrameNumber: > 0, Click.Allowed: true };

    // The press is made from the answer that was on the screen when the click was made and the size and the placement serial of the
    // picture that was clicked. A click outside the picture makes none.
    private WpdV3AfAreaJoinedPress? TryMakeJoinedPress(double x, double y)
    {
        if (_joinedAfAnswer is not { FrameNumber: > 0, Click.Allowed: true } answer || _liveFrame is not { } frame ||
            WpdAfClickPixel.FromJpegPosition(x, y, frame.Width, frame.Height) is not { } pixel)
            return null;

        return new WpdV3AfAreaJoinedPress
        {
            SeenFrame = answer.FrameNumber,
            SeenSerial = frame.PlacementSerial,
            FrameWidth = frame.Width,
            FrameHeight = frame.Height,
            X = pixel.X,
            Y = pixel.Y,
        };
    }

    // One click sends one press, and a click that makes none sends nothing.
    private Task JoinedMoveAsync(WpdJoinedAfClick click)
    {
        if (!JoinedMoveAllowed() || TryMakeJoinedPress(click.X, click.Y) is not { } press)
            return Task.CompletedTask;

        return SendAsync((client, token) => ((IWpdAfAreaJoinedClient)client).MoveJoinedAfAreaAsync(press, token),
            canSend: () => JoinedMoveAllowed());
    }

    // ---- the hand adjustment of the result (#445) ----
    // The Agent makes every sentence, every amount and every permission of it: the heading, the amount entered, the refusal of a step,
    // the progress of a remake and what may be pressed now. The screen reads the answer, shows it as it came and forwards the presses of
    // a person: one press sends one request, nothing is sent again, and nothing is computed here. The answer is shown only while it names
    // the result and the version that are on the screen. A version that the Agent has made and the screen has not checked yet is not
    // shown with the answer of another one.

    internal static readonly TimeSpan ResultAdjustReadInterval = TimeSpan.FromSeconds(1);

    /// <summary>One hand step of the result (the parameter is the direction, as for <see cref="StepCommand"/>), by the size picked in <see cref="StepSize"/>.</summary>
    public ICommand AdjustStepCommand => _adjustStep;

    /// <summary>Back to no hand amount.</summary>
    public ICommand AdjustResetCommand => _adjustReset;

    /// <summary>Makes the composite again from the saved photos with the amount entered.</summary>
    public ICommand AdjustRemakeCommand => _adjustRemake;

    /// <summary>
    /// Keeps the position that the amount entered gives as the calibration (#471). The Agent decides when it may be pressed, and says what
    /// came of it in its own sentences.
    /// </summary>
    public ICommand AdjustKeepCommand => _adjustKeep;

    private static int VersionOf(WpdV3CaptureResult result) => result.Revision ?? 1;

    private WpdV3ResultAdjust? AdjustOfShown =>
        ResultOnScreen && _adjustAnswer is { RunId: { } runId, Revision: { } revision } answer &&
        _result is { } shown && runId == shown.RunId && revision == VersionOf(shown) ? answer : null;

    // The screen has not caught up with the version of its result that the Agent holds: a new version is being checked, the Agent's state
    // names another version of the same run, or the Agent's answer names a newer one (a remake that has ended while the state read has not
    // brought its version yet). Until the screen has taken that version, or has refused it and said so, nothing that writes or puts away the
    // result can be pressed, so a press never writes a version other than the one that is shown when it ends. Only the numbers are compared.
    private bool ShownVersionBehind =>
        _takingVersion || (_result is { } shown &&
        ((_state?.Capture.Result is { } held && held.RunId == shown.RunId && VersionOf(held) != VersionOf(shown) &&
          _rejectedVersion != (held.RunId, VersionOf(held))) ||
         (_adjustAnswer is { RunId: { } runId, Revision: { } revision } && runId == shown.RunId && revision > VersionOf(shown) &&
          _rejectedVersion != (runId, revision))));

    /// <summary>Something of the adjustment is shown: its controls, or the Agent's sentence that says why they are not.</summary>
    public bool IsAdjustVisible => AdjustOfShown is { } answer && (answer.Available || _adjustRows.Length > 0);

    /// <summary>The Agent offers the adjustment for this result: the heading, the amount and the controls are shown.</summary>
    public bool IsAdjustOffered => AdjustOfShown is { Available: true };

    /// <summary>The Agent does not offer it and says why: its sentences are shown, with no control.</summary>
    public bool IsAdjustNotOffered => AdjustOfShown is { Available: false } && _adjustRows.Length > 0;

    public IReadOnlyList<string> AdjustNotOfferedRows => IsAdjustNotOffered ? _adjustRows : [];

    /// <summary>The Agent's first sentence of an offered adjustment, shown as the title of the folded part.</summary>
    public string AdjustHeading => IsAdjustOffered && _adjustRows.Length > 0 ? _adjustRows[0] : string.Empty;

    /// <summary>
    /// The Agent's second sentence of an offered adjustment (#456): what the hand adjustment is used for. Shown by its place only, under the
    /// heading and above the amount entered; the rows carry no kind, and the screen does not compare their text. Empty when the Agent gave
    /// only the heading (an Agent that does not write this sentence).
    /// </summary>
    public string AdjustScopeNote => IsAdjustOffered ? _adjustScopeNote : string.Empty;

    public bool HasAdjustScopeNote => AdjustScopeNote.Length > 0;

    /// <summary>The Agent's other sentences (a check, a refusal of a step, the progress, a failure), as they came.</summary>
    public IReadOnlyList<string> AdjustDetailRows => IsAdjustOffered ? _adjustDetailRows : [];

    /// <summary>The Agent's sentence about the amount entered by hand.</summary>
    public string AdjustEntered => AdjustOfShown is { Available: true } answer ? answer.Entered : string.Empty;

    public bool HasAdjustEntered => AdjustEntered.Length > 0;

    /// <summary>True while the Agent makes the composite again. The output, the export and the retake cannot be pressed then.</summary>
    public bool IsAdjustRemaking => _adjustAnswer is { Status: WpdV3ResultAdjustStatus.Remaking, RunId: { } runId } &&
        _result?.RunId == runId;

    /// <summary>
    /// The folded part is open. Folded when a result comes; the screen opens it while a remake is under way or has failed. While it is
    /// open, the place of the result's picture shows the three places of the seam (#446); folding it gives the whole picture back, and the
    /// preview that was read is let go, so that an opened part never shows a preview older than the Agent's next answer.
    /// </summary>
    public bool IsAdjustExpanded
    {
        get => _adjustExpanded;
        set
        {
            if (!SetProperty(ref _adjustExpanded, value))
                return;
            if (!value)
                ClearResultPreview();
            NotifyControls();
        }
    }

    // The permission is the Agent's own (its allowed); the screen adds only what it alone knows: a press is being sent or answered, a capture
    // is under way, the calibration flow is open, and the shown result is not the one the answer names.
    private bool CanAdjust(Func<WpdV3ResultAdjustAllowed, bool> allows) =>
        ReadyForAgentPress && AdjustAllowedByAnswer(allows);

    private bool AdjustAllowedByAnswer(Func<WpdV3ResultAdjustAllowed, bool> allows) =>
        _client is IWpdResultAdjustClient && !CaptureUnderWay && AdjustOfShown is { Available: true } answer && allows(answer.Allowed);

    // The only presses under way are the steps of the hand adjustment: another step is kept for after them, and the reset may be pressed
    // (it puts the kept steps away and is sent after the step that is being answered). Everything else of ReadyForAgentPress still holds.
    private bool StepsAloneUnderWay => _stepPump && _sendsInFlight <= 1;

    private bool CanAdjustBesideSteps(Func<WpdV3ResultAdjustAllowed, bool> allows) =>
        StepsAloneUnderWay && !_closing && TrustedStage && _state is not null && _sentAgainst is null && _screenAllowsActions &&
        !RecordingDestinationPreparationActive && !_calibrationPage.IsPressing && AdjustAllowedByAnswer(allows);

    private bool CanAdjustStep => StepSizes.Any(option => option.Size == StepSize) &&
        (CanAdjust(allowed => allowed.Step) ||
         (_stepClicks.Count < StepClickQueueMax && CanAdjustBesideSteps(allowed => allowed.Step)));

    private bool CanAdjustReset => CanAdjust(allowed => allowed.Reset) || CanAdjustBesideSteps(allowed => allowed.Reset);

    // The remake and the keep act on the amount the person sees: not while a step is being sent or kept to be sent.
    private bool CanAdjustShownAmount(Func<WpdV3ResultAdjustAllowed, bool> allows) =>
        !_stepPump && _stepClicks.Count == 0 && CanAdjust(allows);

    private bool CanAdjustRemake => CanAdjustShownAmount(allowed => allowed.Remake);

    private bool CanAdjustKeep => CanAdjustShownAmount(allowed => allowed.Keep);

    /// <summary>The most steps the screen keeps while a step is being sent (#446). The Agent keeps its own queue of the same length.</summary>
    internal const int StepClickQueueMax = 10;

    /// <summary>How many steps the screen keeps to send after the one being sent. Read by tests.</summary>
    internal int PendingStepClicks => _stepClicks.Count;

    private (string RunId, int Revision)? ShownKey => _result is { } shown ? (shown.RunId, VersionOf(shown)) : null;

    // The kept steps still belong to the result on the screen: the same run and version, and no other version the Agent holds.
    private bool StepClicksStillApply() =>
        _stepClicksOf is { } kept && ShownKey == kept && !ShownVersionBehind && AdjustOfShown is not null;

    // Checked again after the Agent lock is taken, when a state read that finished while the press waited may have changed the answer.
    private bool CanSendAdjust(Func<WpdV3ResultAdjustAllowed, bool> allows) =>
        !_closing && TrustedStage && _client is IWpdResultAdjustClient && _screenAllowsActions && _sentAgainst is null &&
        !RecordingDestinationPreparationActive && !_calibrationPage.IsPressing && !CaptureUnderWay &&
        AdjustOfShown is { Available: true } answer && allows(answer.Allowed);

    // One press of a step. While a step is being sent the press is kept (at most StepClickQueueMax) and sent as soon as the one before has
    // been answered; otherwise it is sent now. The command itself is never held by the sending, so that the next press can be kept.
    private Task AdjustStepAsync(string direction)
    {
        if (ParseDirection(direction) is not { } move || !CanAdjustStep || ShownKey is not { } shown)
            return Task.CompletedTask;
        // The press names the serial of the answer that was on the screen when the person pressed (Q11): the Agent counts a step pressed on
        // an answer older than the one that shows a refusal as one of the presses that were not entered.
        var click = new PendingStepClick(move, StepSize, AdjustOfShown?.AdjustSerial ?? 0);
        if (_stepPump)
        {
            if (_stepClicks.Count < StepClickQueueMax && _stepClicksOf == shown)
                _stepClicks.Enqueue(click);
            NotifyControls();
            return Task.CompletedTask;
        }

        _ = SendStepsAsync(click, shown);
        return Task.CompletedTask;
    }

    // The steps are sent one after the other, each against the serial of the answer that was on the screen when it was pressed (the Agent
    // takes a step against an older serial of the same result). Each is sent once. A step that is refused, not sent, or no longer about the
    // result on the screen ends the run, and what was kept is put away: nothing is sent again and nothing is sent for another result.
    // A step that the Agent takes but drops because it was pressed before the Agent's refusal could be seen is the Agent's to count.
    private async Task SendStepsAsync(PendingStepClick first, (string RunId, int Revision) shown)
    {
        _stepPump = true;
        _stepClicksOf = shown;
        try
        {
            var click = first;
            while (true)
            {
                var step = click;
                var taken = await SendAdjustAsync(() => MakeStepPress(step, shown), allowed => allowed.Step).ConfigureAwait(true);
                if (!taken || _stepClicks.Count == 0 || !StepClicksStillApply())
                    break;
                click = _stepClicks.Dequeue();
            }
        }
        finally
        {
            _stepPump = false;
            _stepClicks.Clear();
            _stepClicksOf = null;
            NotifyControls();
        }
    }

    private WpdV3AdjustResultPress? MakeStepPress(PendingStepClick click, (string RunId, int Revision) shown) =>
        ShownKey == shown && AdjustOfShown is { RunId: { } runId }
            ? new WpdV3AdjustResultPress
            {
                Action = WpdV3ResultAdjustAction.Step,
                RunId = runId,
                SeenAdjustSerial = click.Serial,
                Direction = click.Direction,
                Size = click.Size,
            }
            : null;

    private Task AdjustResetAsync() => AdjustActionAsync(WpdV3ResultAdjustAction.Reset, allowed => allowed.Reset);

    private Task AdjustRemakeAsync() => AdjustActionAsync(WpdV3ResultAdjustAction.Remake, allowed => allowed.Remake);

    private Task AdjustKeepAsync() => AdjustActionAsync(WpdV3ResultAdjustAction.Keep, allowed => allowed.Keep);

    // The reset, the remake and the keep put the kept steps away. The remake and the keep name the serial of the answer on the screen when
    // they were pressed: they act on the amount the person saw, and the Agent refuses them when that is no longer the current one. The reset
    // may be pressed while a step is being answered and is sent after it; like a step, it names the serial read last, of the same result.
    private async Task AdjustActionAsync(WpdV3ResultAdjustAction action, Func<WpdV3ResultAdjustAllowed, bool> allows)
    {
        var onShownAmount = action is WpdV3ResultAdjustAction.Remake or WpdV3ResultAdjustAction.Keep;
        var pressable = onShownAmount ? CanAdjustShownAmount(allows) : CanAdjust(allows) || CanAdjustBesideSteps(allows);
        if (!pressable || ShownKey is not { } shown || AdjustOfShown is not { RunId: { } runId } answer)
            return;
        _stepClicks.Clear();
        NotifyControls();
        var seen = answer.AdjustSerial;
        await SendAdjustAsync(() => ShownKey == shown && AdjustOfShown is { RunId: { } current } latest && current == runId
                ? new WpdV3AdjustResultPress
                {
                    Action = action,
                    RunId = runId,
                    SeenAdjustSerial = onShownAmount ? seen : latest.AdjustSerial,
                }
                : null,
            allows).ConfigureAwait(true);
    }

    // The press is made when it is sent, after the Agent lock is taken (a kept step names the serial read last); the Agent decides whether
    // its serial is one it still takes and refuses with its own sentence if not. What the press did is read at once, in the same hold of the
    // Agent lock, so that the amount, the progress and the permissions on the screen are the ones after it. True when the Agent took it.
    private async Task<bool> SendAdjustAsync(Func<WpdV3AdjustResultPress?> make, Func<WpdV3ResultAdjustAllowed, bool> allows)
    {
        var taken = false;
        WpdV3AdjustResultPress? press = null;
        await SendAsync(async (client, token) =>
            {
                var reply = await ((IWpdResultAdjustClient)client).AdjustResultAsync(press!, token).ConfigureAwait(true);
                taken = reply.Succeeded;
                _adjustReadWanted = true;
                try
                {
                    await ReadResultAdjustAsync(client, token).ConfigureAwait(true);
                }
                catch (Exception exception) when (exception is IOException or TimeoutException)
                {
                    // The press was answered; the answer to the read comes with the next pass.
                    _adjustReadWanted = true;
                }

                return reply;
            },
            canSend: () => CanSendAdjust(allows) && (press = make()) is not null, namesOwnSerial: true).ConfigureAwait(true);
        return taken;
    }

    // The answer is read for a composite result that the screen has not put away, once a second and when a press has just been answered.
    private bool WantsResultAdjustRead(WpdV3StateResult state) =>
        _supportsResultAdjust != false && !_closing && !_trustLost && _client is IWpdResultAdjustClient &&
        !_calibrationPage.IsFlowOpen &&
        state.Capture.Result is { Kind: WpdV3ResultKind.Composite, OneCamera: null } held && held.RunId != _dismissedRunId;

    // At every pass of the state (#446) while steps are kept or sent, while the serial is still moving (the Agent takes or checks steps)
    // and while the preview is loaded or drawn; about once a second otherwise.
    private bool ResultReadsAtEveryPass =>
        _stepPump || _stepClicks.Count > 0 || _adjustSerialMoving ||
        _previewAnswer is { Status: WpdV3ResultPreviewStatus.Loading or WpdV3ResultPreviewStatus.Drawing };

    private bool ResultAdjustReadIsDue()
    {
        var now = _options.UtcNow();
        return _adjustReadWanted || ResultReadsAtEveryPass || now < _adjustReadAt || now - _adjustReadAt >= ResultAdjustReadInterval;
    }

    private async Task ReadResultAdjustAsync(IWpdCameraAgentClientV3 client, CancellationToken token)
    {
        if (_supportsResultAdjust == false || client is not IWpdResultAdjustClient adjust)
            return;

        _adjustReadAt = _options.UtcNow();
        _adjustReadWanted = false;
        var reply = await adjust.ReadResultAdjustAsync(token).ConfigureAwait(true);
        if (reply.Value is not { } answer)
        {
            if (_supportsResultAdjust != true && reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation)
                _supportsResultAdjust = false;
            SetAdjustAnswer(null);
            return;
        }

        _supportsResultAdjust = true;
        var moving = _adjustAnswer is { RunId: { } before } previous && before == answer.RunId &&
            previous.AdjustSerial != answer.AdjustSerial;
        SetAdjustAnswer(answer);
        _adjustSerialMoving = moving;
    }

    // The one place the answer is taken or dropped. The lists keep their instance while their contents are the same, so the screen does not
    // lay its lines out again at every read.
    private void SetAdjustAnswer(WpdV3ResultAdjust? answer)
    {
        _adjustAnswer = answer;
        _adjustSerialMoving = false;
        string[] rows = answer is null ? [] : answer.Rows.ToArray();
        // The order of an offered answer's rows is the Agent's own (the rows carry no kind): the heading, the sentence of what the adjustment
        // is used for (#456), then the rest. Taken by position only; no text is compared. An answer with the heading alone has no second
        // sentence, and its rest is empty.
        var offered = answer is { Available: true };
        var scopeNote = offered && rows.Length >= 2 ? rows[1] : string.Empty;
        string[] detail = offered ? rows.Skip(2).ToArray() : [];
        if (!rows.SequenceEqual(_adjustRows, StringComparer.Ordinal))
            _adjustRows = rows;
        _adjustScopeNote = scopeNote;
        if (!detail.SequenceEqual(_adjustDetailRows, StringComparer.Ordinal))
            _adjustDetailRows = detail;
        // The folded part is opened when the answer's state changes to one that is not idle, not at every read of the same state: a part that a
        // person folded stays folded. A read that gave no answer leaves the mark as it is, so the same state read again does not open it.
        if (answer is { Available: true, Status: not WpdV3ResultAdjustStatus.Idle } &&
            _adjustOpenedFor != (answer.RunId, answer.Status))
        {
            _adjustExpanded = true;
            _adjustOpenedFor = (answer.RunId, answer.Status);
        }
        else if (answer is { Status: WpdV3ResultAdjustStatus.Idle })
        {
            _adjustOpenedFor = null;
        }
    }

    // The counts of the checks belong to the result they were made for.
    private void ForgetReviewAttempts()
    {
        _reviewAttemptsOf = null;
        _reviewAttempts = 0;
        _versionAttemptsOf = null;
        _versionAttempts = 0;
    }

    private void ClearResultAdjust()
    {
        SetAdjustAnswer(null);
        _adjustExpanded = false;
        _adjustOpenedFor = null;
        ForgetReviewAttempts();
        _adjustReadWanted = true;
        _rejectedVersion = null;
        _stepClicks.Clear();
        ClearResultPreview();
    }

    // ---- the preview of the result screen (#446) ----
    // While the hand adjustment is open, the place of the result's picture shows the top, middle and bottom of the seam at native size. With
    // nothing to preview (the Agent's status none) they are the crops of the saved composite on the screen; otherwise they are the Agent's
    // pictures of the preview, taken only when the three of one preview serial have come and then changed at once. Every sentence is the
    // Agent's. The preview is for the eyes only: the output, the export and the records are the version on the screen, as they were, and
    // nothing of the preview is kept anywhere but in these three pictures.

    /// <summary>The three places of the seam shown in the place of the result's picture while the adjustment is open; empty otherwise.</summary>
    public IReadOnlyList<WpdSeamReviewCropViewModel> ResultSeamCrops
    {
        get
        {
            if (!ResultPreviewOn)
                return [];
            return _previewAnswer is { Status: WpdV3ResultPreviewStatus.Shown or WpdV3ResultPreviewStatus.Drawing or WpdV3ResultPreviewStatus.Loading } &&
                _previewCrops.Count == WpdCameraAgentProtocolV3.SeamViewCropCount
                ? _previewCrops
                : _savedCrops;
        }
    }

    /// <summary>The three places take the place of the result's picture.</summary>
    public bool IsResultSeamCropsShown => ResultSeamCrops.Count == WpdCameraAgentProtocolV3.SeamViewCropCount;

    /// <summary>The Agent's sentences about the preview, as they came. Shown with the three places only.</summary>
    public IReadOnlyList<string> ResultPreviewRows => IsResultSeamCropsShown ? _previewRows : [];

    // An Agent that has the preview, a composite on the screen whose seam crops are known, and the adjustment offered and open.
    private bool ResultPreviewOn =>
        _supportsResultPreview == true && _adjustExpanded && IsAdjustOffered && _result?.OneCamera is null &&
        _savedCrops.Count == WpdCameraAgentProtocolV3.SeamViewCropCount;

    // Read at every pass of the state while the adjustment is open for a composite whose seam crops are known.
    private bool WantsResultPreviewRead(WpdV3StateResult state) =>
        _supportsResultPreview != false && _supportsResultAdjust == true && _client is IWpdResultPreviewClient &&
        _adjustExpanded && IsAdjustOffered && _savedCrops.Count == WpdCameraAgentProtocolV3.SeamViewCropCount &&
        WantsResultAdjustRead(state);

    private bool PreviewNamesShown(WpdV3ResultPreview answer) =>
        ResultOnScreen && _result is { } shown && answer.RunId == shown.RunId && answer.Revision == VersionOf(shown);

    // The state of the preview is read once (no slot); the three pictures are read only when the Agent says that a preview with a serial the
    // screen has not taken is shown. An answer about another result or version is not this screen's.
    private async Task ReadResultPreviewAsync(IWpdCameraAgentClientV3 client, CancellationToken token)
    {
        if (_supportsResultPreview == false || client is not IWpdResultPreviewClient preview)
            return;

        var reply = await preview.ReadResultPreviewAsync(null, _previewShownSerial ?? 0, token).ConfigureAwait(true);
        if (reply.Value is not { } answer)
        {
            if (_supportsResultPreview != true && reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation)
                _supportsResultPreview = false;
            SetPreviewAnswer(null);
            return;
        }

        _supportsResultPreview = true;
        if (!PreviewNamesShown(answer))
        {
            SetPreviewAnswer(null);
            return;
        }

        SetPreviewAnswer(answer);
        if (answer.Status != WpdV3ResultPreviewStatus.Shown || answer.PreviewSerial == _previewShownSerial)
            return;
        var crops = await ReadPreviewCropsAsync(preview, answer.PreviewSerial, token).ConfigureAwait(true);
        // The screen may have moved on while the pictures were read: another answer, a folded part, another result or version.
        if (crops is null || !ReferenceEquals(_previewAnswer, answer) || !PreviewNamesShown(answer) || !_adjustExpanded)
            return;
        // The pictures and the sentences of the number are taken in one step, with nothing awaited between them.
        _previewCrops = crops;
        _previewShownSerial = answer.PreviewSerial;
        TakePreviewRows(answer);
    }

    // The three pictures of one serial, top, middle and bottom. Any one that is not of that serial, not of its slot, not for the result on
    // the screen, or not a picture of its crop's size leaves the three on the screen as they are; they are asked for again at the next pass.
    private async Task<IReadOnlyList<WpdSeamReviewCropViewModel>?> ReadPreviewCropsAsync(IWpdResultPreviewClient preview, int serial,
        CancellationToken token)
    {
        if (_seamReview is not { } review)
            return null;
        var cell = review.Cell;
        var slots = new[] { WpdV3SeamCropSlot.Top, WpdV3SeamCropSlot.Middle, WpdV3SeamCropSlot.Bottom };
        var crops = new WpdSeamReviewCropViewModel[slots.Length];
        for (var index = 0; index < slots.Length; index++)
        {
            var reply = await preview.ReadResultPreviewAsync(slots[index], serial, token).ConfigureAwait(true);
            if (reply.Value is not { Status: WpdV3ResultPreviewStatus.Shown, Crop: { } crop } answer ||
                answer.PreviewSerial != serial || !PreviewNamesShown(answer) || crop.Place.Slot != slots[index])
                return null;
            if (TryDecode(crop.Jpeg) is not BitmapSource picture)
                return null;
            try
            {
                crops[index] = new WpdSeamReviewCropViewModel(crop.Place, cell, index, picture, ready: true);
            }
            catch (Exception exception) when (exception is ArgumentException or InvalidOperationException)
            {
                return null;
            }
        }

        return crops;
    }

    // The one place the answer of the preview is taken or dropped. Without a preview to show (none, failed, no answer for this result) the
    // pictures of an earlier one are let go, so that a preview is never shown again for a position it was not drawn at. The sentences of a
    // shown preview of a number the screen has no pictures for are not taken here: they wait for the three pictures of that number
    // (ReadResultPreviewAsync), so that the sentences on the screen and the pictures under them are always of the same number. Until
    // then the sentences and the pictures that were taken together stay; if the pictures never come, they stay.
    private void SetPreviewAnswer(WpdV3ResultPreview? answer)
    {
        _previewAnswer = answer;
        if (answer is { Status: WpdV3ResultPreviewStatus.Shown } && answer.PreviewSerial != _previewShownSerial)
            return;
        TakePreviewRows(answer);
        if (answer is null or { Status: WpdV3ResultPreviewStatus.None or WpdV3ResultPreviewStatus.Failed })
        {
            _previewCrops = [];
            _previewShownSerial = null;
        }
    }

    // The sentences are the answer's, as they came. The list keeps its instance while its contents are the same.
    private void TakePreviewRows(WpdV3ResultPreview? answer)
    {
        string[] rows = answer is null ? [] : answer.Rows.ToArray();
        if (!rows.SequenceEqual(_previewRows, StringComparer.Ordinal))
            _previewRows = rows;
    }

    private void ClearResultPreview()
    {
        _previewAnswer = null;
        _previewRows = [];
        _previewCrops = [];
        _previewShownSerial = null;
    }

    // The Agent shows another version of the result that is on the screen (a composite it made again from the saved photos). It is checked
    // like the first one (its files, its length and SHA-256, its record) before anything of it is shown; until then the screen keeps the
    // version it has, whole, and nothing that writes or puts away the result can be pressed (ShownVersionBehind). A version that cannot be
    // checked is left and said so once, and the version on the screen can then be written.
    private async Task TakeNewVersionAsync(WpdV3CaptureResult ended)
    {
        var key = (ended.RunId, VersionOf(ended));
        if (_closed || _closing || _busy || _rejectedVersion == key)
            return;

        WpdPairReview? review = null;
        ImageSource? image = null;
        try
        {
            // Raised inside the try, so that whatever stops the check (the redraw of the controls included) lets the mark go again.
            _takingVersion = true;
            NotifyControls();
            review = await _reviews.OpenAsync(ended, _lifetime.Token).ConfigureAwait(true);
            image = await DecodeResultAsync(review.CompositeJpeg).ConfigureAwait(true);
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            // Not checked, or the window is closing: nothing of the new version is taken.
        }
        finally
        {
            _takingVersion = false;
        }

        // A press that began while the version was checked keeps the version it was made on. Only a press sent to the Agent can begin then:
        // the output, the export and the retake cannot be pressed while a version is checked (ShownVersionBehind). Nothing of the new
        // version is taken now and it is not marked as refused, so the state read after the press takes it.
        if (_busy)
            return;
        if (_closed || _result is not { } shown || shown.RunId != ended.RunId)
            return;
        if (image is null || review is null)
        {
            // Not refused yet: the check is made again at the next state read, and until then the version on the screen is the one that is
            // written (the output and the retake wait, as they do while a version is being checked). The last failed check refuses it.
            if (_versionAttemptsOf != key)
            {
                _versionAttemptsOf = key;
                _versionAttempts = 0;
            }

            if (++_versionAttempts >= MaxReviewAttempts)
            {
                _rejectedVersion = key;
                _notice = ReviewNewVersionUnavailable;
            }

            return;
        }

        _result = ended;
        _resultImage = image;
        _verifiedReview = review;
        _exportedToFolder = false;
        _exportedByDialog = false;
        _rejectedVersion = null;
        ForgetReviewAttempts();
        _notice = string.Empty;
        _adjustReadWanted = true;
        // The steps kept for the version that was on the screen are not sent for this one (#446).
        _stepClicks.Clear();
        ClearSeamReview();
        NotifyControls();
        await ReadSeamViewAsync(ended).ConfigureAwait(true);
    }

    public ICommand CaptureCommand => _capture;
    public ICommand OutputCommand => _output;
    public ICommand ExportCommand => _export;
    public ICommand ReleaseCommand => _release;
    public ICommand ApproveCommand => _approve;
    public ICommand PrepareRecordingDestinationCommand => _prepareRecordingDestination;
    public ICommand LiveCommand => _live;
    public ICommand StepCommand => _step;
    public ICommand AutomaticCommand => _automatic;
    public bool ShowReturnToAutomatic => AgentAllows(WpdV3Press.ReturnToAutomatic);
    public ICommand AutoAdjustCommand => _autoAdjust;

    // Empty exactly when the button can be pressed. The Agent's own reason is shown unchanged; the screen
    // adds only its existing sentences for what the Agent cannot see (the view choice, a pending state read,
    // a picture not yet shown).
    public string AutoAdjustReason
    {
        get
        {
            if (!IsPreparationVisible)
                return string.Empty;
            if (IsPerCameraView)
                return WpdCompositeStageText.StepOffPerCameraView;
            if (_state is not { } state || !ReadyForAgentPress || _waitingForCapture)
                return WaitingOrEnded;
            var press = state.Presses.FirstOrDefault(row => row.Press == WpdV3Press.AutoAdjust);
            if (press is null)
                return WaitingOrEnded;
            if (!press.Allowed)
                return press.Reason;
            return _liveFrame is null ? UpdatingDisplay : string.Empty;
        }
    }

    /// <summary>True while <see cref="AutoAdjustReason"/> has a sentence: the position card shows the line under the button only then.</summary>
    public bool HasAutoAdjustReason => AutoAdjustReason.Length > 0;

    /// <summary>
    /// The Agent's own sentence for a press of the position card that it refused (the estimate, a hand step, the return to automatic), shown in
    /// the card under the estimate button where the person pressed. The screen makes no sentence: it is the sentence of the refusal as it came,
    /// or the screen's existing one when the Agent gave none. Empty when no such press was refused, from the next press on, while the card is
    /// not shown, and when another notice has taken the place of this one.
    /// </summary>
    public string PositionPressNotice =>
        IsPreparationVisible && _positionPressNotice.Length > 0 && _notice == _positionPressNotice ? _positionPressNotice : string.Empty;

    /// <summary>True while <see cref="PositionPressNotice"/> has a sentence: the position card shows the line only then.</summary>
    public bool HasPositionPressNotice => PositionPressNotice.Length > 0;

    /// <summary>
    /// True while the hand steps cannot be pressed and <see cref="StepReason"/> has a sentence: the position card shows the line under the
    /// arrows only then. Which sentence it is, and whether a step may be pressed, are not decided here.
    /// </summary>
    public bool HasStepReason => !CanStep && StepReason.Length > 0;

    /// <summary>True while the position card has any sentence about AF to show: the guide, the Agent's lines or the hint for the joined picture.</summary>
    public bool HasAfSection => IsFocusGuideVisible || IsMergedAfHintVisible || _focusLines.Length > 0 ||
        _joinedAfLines.Length > 0 || _joinedAfRows.Length > 0;
    public ICommand RetakeCommand => _retake;

    /// <summary>Checks the composite on the screen again, from the files the screen already holds. It sends no press to the Agent.</summary>
    public ICommand RecheckReviewCommand => _recheckReview;

    /// <summary>True while the composite on the screen is not checked and the sentence that says so is shown: the button that checks again is offered then.</summary>
    public bool ShowRecheckReview => !_closed && !_closing && !_busy && ReviewProblem.Length > 0;
    public ICommand OpenSeamReviewCommand => _openSeamReview;

    /// <summary>True only while the Agent's seam view answer is the one for the result on the screen. The entrance is shown then.</summary>
    public bool HasSeamReview => _seamReview is not null;

    /// <summary>The entrance's words: the Agent's.</summary>
    public string SeamReviewLabel => _seamReview?.OpenLabel ?? string.Empty;
    public ICommand CalibrationCommand => _calibration;

    /// <summary>The calibration button of the settings screen: moves the shell to the page that holds the calibration. Sends nothing.</summary>
    public ICommand OpenCalibrationPageCommand => _openCalibrationPage;

    /// <summary>True while the settings screen is shown and the Agent has the calibration.</summary>
    public bool ShowCalibrationPageButton => IsSettingsVisible && _calibrationPage.IsSupported;
    public ICommand OpenSettingsCommand => _openSettings;
    public ICommand CloseSettingsCommand => _closeSettings;

    /// <summary>The camera settings panel of the setup screen. It is shown only for an Agent that has the settings screen.</summary>
    public WpdCameraSettingsPanelViewModel SettingsPanel => _settingsPanel;

    // Why the button that returns to the preparation screen cannot be pressed while the settings panel is open or the Agent reads
    // or writes the cameras: the Agent's own line above the settings buttons. Empty when nothing holds the screen.
    public string ReturnToPreparationReason => IsSettingsVisible ? _settingsPanel.HoldReason : string.Empty;
    public bool HasReturnToPreparationReason => ReturnToPreparationReason.Length > 0;
    // A result held while the calibration flow is open is hidden, picture and rows together; the preparation screen is what the flow
    // works beside, so the live view, the focus, the hand steps and the automatic adjustment stay usable. Without a calibration flow
    // ResultOnScreen is the same as having a result, so these are what they were.
    public bool IsPreparationVisible => !ResultOnScreen && !_showSettings;
    public bool IsSettingsVisible => !ResultOnScreen && _showSettings;
    // Whether a result is held, not whether it is on the screen (it is hidden while the calibration flow is open): what is shown is
    // IsResultPanelVisible, and no XAML binds this.
    internal bool HasHeldResult => _result is not null;
    public ImageSource? LiveImage => _liveImage;
    public int LivePictureWidth => _liveFrame?.Width ?? 0;
    public int LivePictureHeight => _liveFrame?.Height ?? 0;
    public double SeamLineCenter => (_liveFrame?.SeamColumn ?? 0) + 0.5;
    public string SeamLineDisabledReason =>
        !IsPreparationVisible || IsPerCameraView ? OperatorIntegrationSlots.SeamLineDisabledReason :
        _state?.Cameras.Any(camera => camera.State == WpdCameraState.Live) != true ? OperatorIntegrationSlots.SeamLineLiveStopped :
        _liveFrame is null ? OperatorIntegrationSlots.SeamLineWaitingForPicture : string.Empty;
    public bool CanShowSeamLine => SeamLineDisabledReason.Length == 0;
    public bool IsSeamLineVisible => _seamLineSelected && CanShowSeamLine;
    public bool IsSeamLineSelected
    {
        get => _seamLineSelected;
        set
        {
            if (SetProperty(ref _seamLineSelected, value))
                OnPropertyChanged(nameof(IsSeamLineVisible));
        }
    }
    public string OverlapBandDisabledReason =>
        !IsPreparationVisible || IsPerCameraView ? OperatorIntegrationSlots.OverlapBandDisabledReason :
        _state?.Cameras.Any(camera => camera.State == WpdCameraState.Live) != true ? OperatorIntegrationSlots.OverlapBandLiveStopped :
        _liveFrame is null ? OperatorIntegrationSlots.OverlapBandWaitingForPicture :
        _supportsCompositeOverlap == false ? OperatorIntegrationSlots.OverlapBandUnsupported : string.Empty;
    public bool CanShowOverlapBand => OverlapBandDisabledReason.Length == 0;
    public bool IsOverlapBandSelected
    {
        get => _overlapBandSelected;
        set
        {
            if (!SetProperty(ref _overlapBandSelected, value))
                return;
            // The answer is let go when the band is turned off, so that turning it on again paints only what is read after that.
            if (!value)
                SetOverlapAnswer(null);
            OnPropertyChanged(nameof(IsOverlapBandVisible));
        }
    }

    // True only for an answer that names the picture on the screen: the placement serial, the size and the seam column must all be the
    // picture's own. An answer of another picture is never painted over this one.
    private bool OverlapMatchesPicture => _overlapAnswer is { } answer && _liveFrame is { } frame &&
        answer.PlacementSerial == frame.PlacementSerial && answer.Width == frame.Width && answer.Height == frame.Height &&
        answer.SeamColumn == frame.SeamColumn;
    public bool IsOverlapBandVisible => _overlapBandSelected && CanShowOverlapBand && _overlapShape is not null && OverlapMatchesPicture;
    public PointCollection? OverlapBandPolygon => _overlapShape?.Polygon;
    public PointCollection? OverlapBandLeftEdge => _overlapShape?.LeftEdge;
    public PointCollection? OverlapBandRightEdge => _overlapShape?.RightEdge;
    public ImageSource? ResultImage => _resultImage;

    // A result of one camera (#351) has no composite: the composite's picture is not shown for it, and its one original is, when it was saved.
    // While the adjustment shows the seam's three crops in the same place (#446), the whole picture is not shown beside them.
    public bool IsCompositeResultImageVisible => _result?.OneCamera is null && !IsResultSeamCropsShown;
    public ImageSource? OneCameraResultImage => _oneCameraImage;
    public bool IsOneCameraImageVisible => _oneCameraImage is not null;
    public string OneCameraImageName => _result?.OneCamera ?? string.Empty;
    public IReadOnlyList<WpdCompositeViewOption> ViewModeOptions { get; } =
        [new(WpdCompositeViewMode.Joined, WpdCompositeStageText.ViewJoinedText),
         new(WpdCompositeViewMode.PerCamera, WpdCompositeStageText.ViewPerCameraText)];
    public WpdCompositeViewMode SelectedViewMode
    {
        get => _viewMode;
        set
        {
            if (_viewMode == value || !Enum.IsDefined(value))
                return;
            _viewMode = value;
            ClearLiveImages();
            NotifyControls();
        }
    }
    public bool IsJoinedView => _viewMode == WpdCompositeViewMode.Joined;
    public bool IsPerCameraView => _viewMode == WpdCompositeViewMode.PerCamera;
    /// <summary>
    /// The cameras' panes, left to right as the layout the Agent answered has them (#463); in the order of the state without a layout. The
    /// same list instance is given while neither the panes nor the layout changed, so the screen rebuilds its panes only when the order does.
    /// </summary>
    public IReadOnlyList<WpdLivePaneViewModel> Panes
    {
        get
        {
            if (_placedPanes is null || !ReferenceEquals(_placedPanesFrom, _panes) || !Equals(_placedPanesFor, _rigLayout))
            {
                var ordered = WpdRigPlacement.InPlacedOrder(_panes, pane => pane.Alias, _rigLayout);
                // A layout that keeps the order the panes have must not rebuild them: the previous instance is kept when it holds the same panes in the same order.
                _placedPanes = _placedPanes is not null && ReferenceEquals(_placedPanesFrom, _panes) && _placedPanes.SequenceEqual(ordered)
                    ? _placedPanes : ordered;
                _placedPanesFrom = _panes;
                _placedPanesFor = _rigLayout;
            }

            return _placedPanes;
        }
    }
    public IReadOnlyList<WpdV3LevelEntry> LevelRows => _state?.Level ?? [];
    public IReadOnlyList<WpdV3StepCamera> MovableCameras => _state?.StepCameras ?? [];
    public IReadOnlyList<WpdV3StepSizeText> StepSizes => TrustedStage && _client?.AcceptedHello is { } hello ? hello.Sizes : [];
    public string MovableAlias
    {
        get => _movableAlias;
        set
        {
            if (MovableCameras.Any(camera => camera.Alias == value) && SetProperty(ref _movableAlias, value))
                _step.NotifyCanExecuteChanged();
        }
    }
    public WpdV3StepSize StepSize
    {
        get => _stepSize;
        set
        {
            if (StepSizes.Any(option => option.Size == value) && SetProperty(ref _stepSize, value))
                _step.NotifyCanExecuteChanged();
        }
    }
    public string StepReason => IsPerCameraView ? WpdCompositeStageText.StepOffPerCameraView :
        _state?.Presses.FirstOrDefault(row => row.Press == WpdV3Press.StepPosition)?.Reason ?? string.Empty;
    public IReadOnlyList<WpdV3Row> CompositeRows => _state?.Composite.Rows ?? [];
    // The capture rows of the preparation area. The two rows that the Agent gives while the live view is not on the screen (it is starting, or it
    // is stopped) are said in the place of the joined picture (LivePlaceholderText), so in the joined view they are left out here and the same
    // sentence is not said twice. In the view of each camera that place is not used (#456), so the two rows stay in this list, as they come.
    // The list is made from the rows of the state that is held now, and again whenever the state or the view is replaced.
    public IReadOnlyList<WpdV3Row> CaptureRows
    {
        get
        {
            var source = _state?.Capture.Rows;
            if (source is null)
                return [];
            var joined = IsJoinedView;
            if (!ReferenceEquals(source, _captureRowsSource) || joined != _captureRowsJoined)
            {
                _captureRowsSource = source;
                _captureRowsJoined = joined;
                _captureRowsShown = joined && source.Any(IsLiveWaitRow) ? [.. source.Where(row => !IsLiveWaitRow(row))] : source;
            }

            return _captureRowsShown;
        }
    }

    private static bool IsLiveWaitRow(WpdV3Row row) => row.Kind is "liveStarting" or "liveIdle";
    private WpdV3Row? LiveWaitRow => _state?.Capture.Rows.FirstOrDefault(IsLiveWaitRow);
    public IReadOnlyList<WpdV3Hold> Holds => _state?.Holds ?? [];
    public IReadOnlyList<WpdV3Row> SettingsRows => _state?.Settings.Rows ?? [];
    public string SettingsAction => _state?.Settings.Action ?? string.Empty;
    public bool HasSettingsAction => SettingsAction.Length > 0;
    public bool ShowRecordingDestinationPreparation => TrustedStage && _supportsRecordingDestinationPreparation == true;
    public IReadOnlyList<WpdV3RecordingDestinationPreparationRow> RecordingDestinationPreparationRows =>
        _recordingDestinationPreparation is { Status: WpdV3RecordingDestinationPreparationStatus.Finished } result
            ? result.Rows : [];
    public string RecordingDestinationPreparationReason
    {
        get
        {
            if (!ShowRecordingDestinationPreparation || !_screenAllowsActions)
                return string.Empty;
            if (_state is not { } state || _recordingDestinationPreparation is not { } preparation)
                return WaitingOrEnded;
            if (RecordingDestinationPreparationActive)
                return PreparingRecordingDestination;
            if (preparation.Status == WpdV3RecordingDestinationPreparationStatus.Finished)
                return preparation.Reason;
            if (_recordingDestinationPreparationRequested)
                return RecordingDestinationUnconfirmed;
            if (_waitingForCapture || state.Capture.Status is not (WpdV3CaptureStatus.None or WpdV3CaptureStatus.Ended))
                return "撮影処理が終わるまでお待ちください";
            // A hold record that cannot be read cannot be released from the screen: the release button is not shown for it, so the sentence
            // that sends a person to it is not said (#456).
            if (!state.HoldsReadable)
                return HoldRecordUnreadableText;
            if (state.Holds.Count > 0)
                return ReleaseHoldInstruction;
            if (state.Cameras.Any(camera => camera.State is WpdCameraState.Live or WpdCameraState.Starting or WpdCameraState.Stopping))
                return "撮影の準備に戻り、左右のライブを止めてください";
            return preparation.Reason;
        }
    }
    public IReadOnlyList<WpdV3Row> ResultRows => _result?.Rows ?? [];
    public IReadOnlyList<WpdV3Warning> ResultWarnings => _result?.Warnings ?? [];
    public bool HasResultWarnings => ResultWarnings.Count > 0;
    public IReadOnlyList<WpdV3Row> ResultHoldRows => _resultHoldRows;
    public bool CanRetake => _result?.Choices.Contains(WpdV3Choice.Retake) == true;
    public bool ShowOutput => _result?.Choices.Contains(WpdV3Choice.Output) == true;
    public bool ShowCalibration => _result?.Choices.Contains(WpdV3Choice.Calibrate) == true;
    public bool HasAcceptedReview => _verifiedReview?.Record.State == "Accepted";

    /// <summary>Why the output button is not offered once this result was written into the folder; empty otherwise.</summary>
    public string OutputDoneReason => ShowOutput && HasAcceptedReview && _exportedToFolder ? OutputDoneText : string.Empty;

    public bool HasOutputDoneReason => OutputDoneReason.Length > 0;
    // Steps kept on the screen are still to be sent between the replies (#446): until they are, the version on the screen is not saved.
    // Nor while the Agent makes the composite again (#456): the file would hold the version that is about to be replaced.
    public bool CanExport => !_closed && !_busy && !_stepPump && HasAcceptedReview && !IsAdjustRemaking && !ShownVersionBehind;
    // While a capture is under way (the live view is being stopped, the shutters are being sent) the stop press asks the Agent not to send the
    // shutters that are not sent yet. The label says that; the press and its permission are the Agent's, as before.
    public string LiveAction => LivePress != WpdV3Press.StopLive ? "ライブを始める" :
        (_state?.Capture.Status is WpdV3CaptureStatus.StoppingLive or WpdV3CaptureStatus.Capturing) ? LiveActionStopCapture : "ライブを止める";
    // While the stop only acknowledges a failure, the sentence beside the button is the camera program's reason for refusing the start
    // (it tells the person to press stop); otherwise it is the reason of the press the button sends (#461).
    public string LiveReason => _state?.Presses.FirstOrDefault(row =>
        row.Press == (StopAcknowledgesFailure ? WpdV3Press.StartLive : LivePress))?.Reason ?? string.Empty;
    public string Notice => _notice.Length > 0 ? _notice : ReviewProblem;

    /// <summary>The notice is shown under the buttons of the result's controls, while the result is on the screen.</summary>
    public bool ShowNoticeInResult => IsResultPanelVisible && Notice.Length > 0;

    /// <summary>
    /// The notice is shown in its place at the bottom of the controls, while no result is on the screen. A refused press of the position card
    /// is told in the card (<see cref="PositionPressNotice"/>) and not here as well, so that one sentence is not said in two places.
    /// </summary>
    public bool ShowNoticeBelow => !IsResultPanelVisible && Notice.Length > 0 && !HasPositionPressNotice;

    // The reason why the composite on the screen is not written, said for as long as it holds: the notice above is cleared by the next press,
    // and this one is not, because the composite is still not checked. It is the screen's existing sentence, and it is empty while a check is
    // under way, while the composite is checked, and for a version that is not the one on the screen.
    internal string ReviewProblem =>
        _result is { Kind: WpdV3ResultKind.Composite } shown && ShowOutput && _verifiedReview is null && !_verifying &&
        _reviewAttemptsOf == (shown.RunId, VersionOf(shown)) && _reviewAttempts > 0 ? ReviewUnavailable : string.Empty;

    // While a capture runs the joined picture is gone; its place shows the Agent's own progress row (the same row as in the capture rows),
    // or the screen's existing sentence for the state when the Agent gives no such row. While no capture runs and there is no picture, its place
    // shows the Agent's row for the live view that is starting or stopped, as it is; with no such row it says nothing. Every sentence is the
    // Agent's, read from the state that is held now; the screen makes none and counts no seconds.
    public string LivePlaceholderText =>
        !IsJoinedView || _liveImage is not null ? string.Empty :
        PlaceholderShowsCaptureProgress
            ? CaptureRows.FirstOrDefault(row => row.Kind == "progress")?.Text ?? OverallStateText
            // The Agent alone decides when it gives a wait row (it gives the starting row after a result is put away too, while the status of
            // the capture is still ended), so the row is shown whenever no capture is in progress.
            : LiveWaitRow?.Text ?? string.Empty;

    // The one place that says which of the two the place of the picture shows: the progress of a capture that the Agent says is in progress,
    // or the Agent's wait row. The sentence and the key it is read out on both ask here, so they cannot disagree.
    private bool PlaceholderShowsCaptureProgress =>
        _state?.Capture.Status is WpdV3CaptureStatus.StoppingLive or WpdV3CaptureStatus.Capturing or WpdV3CaptureStatus.Composing;

    public bool HasLivePlaceholder => LivePlaceholderText.Length > 0;

    // What the place of the picture is read out on: the kind of the Agent's wait row while one is shown, so that the seconds in its sentence
    // changing is not read again, and the sentence itself at other times, so that a new progress sentence is read as before. Which one it is
    // comes from the state, as the sentence does, not from comparing the sentence with the row's.
    public string LivePlaceholderAnnounceKey
    {
        get
        {
            var text = LivePlaceholderText;
            if (text.Length == 0)
                return string.Empty;
            return !PlaceholderShowsCaptureProgress && LiveWaitRow is { } row ? row.Kind : text;
        }
    }

    public string CaptureReason
    {
        get
        {
            if (_state is not { } state || _sentAgainst is not null || _waitingForCapture)
                return WaitingOrEnded;
            if (!state.Capture.Allowed.Allowed)
                return state.Capture.Allowed.Reason;
            if (IsPerCameraView)
                return "つないだ映像に切り替えてください";
            return _displayedPlacementSerial != state.Placement.Serial ? UpdatingDisplay : string.Empty;
        }
    }

    internal string OverallStateText => IsResultPanelVisible ? "結果確認" : CaptureInProgressWord(_state?.Capture.Status) ?? "撮影の準備";

    // The screen's word for a capture that the Agent says is in progress; null for a status that is not one. The one place of the two words:
    // the overall state above and the badge of a camera's pane during a capture (ReadCameraPanesAsync) both ask here.
    private static string? CaptureInProgressWord(WpdV3CaptureStatus? status) => status switch
    {
        WpdV3CaptureStatus.StoppingLive or WpdV3CaptureStatus.Capturing => "撮影処理中",
        WpdV3CaptureStatus.Composing => "合成処理中",
        _ => null,
    };

    internal string? CaptureBlocker => WpdStage3CaptureControls.CaptureBlocker(_state);
    internal bool CanCapture => IsPreparationVisible && !CalibrationHoldsCaptureControls && IsJoinedView && ReadyForAgentPress && !_waitingForCapture &&
        WpdStage3CaptureControls.CanCapture(_client?.AcceptedHello?.Stage, _state, _displayedPlacementSerial, _screenAllowsActions);

    // A pending result is adopted and written; an adopted one that this screen has not written yet (the write stopped) is only written.
    // The version on the screen is the one that is written; while the Agent makes another from the saved photos, and until the screen has
    // taken the version the Agent holds, nothing is written.
    private bool CanOutput => !_closed && !_busy && !_stepPump && ShowOutput && !IsAdjustRemaking && !ShownVersionBehind &&
        (_verifiedReview?.Record.State == "Pending" || (HasAcceptedReview && !_exportedToFolder));
    private bool CanApprove => IsSettingsVisible && ReadyForAgentPress && HasSettingsAction && _state?.Settings.SettingsSerial > 0 &&
        AgentAllows(WpdV3Press.ApproveCaptureSettings);
    private bool TrustedStage => !_closed && !_trustLost &&
        _client is { IsDistrusted: false, IsVersionMismatch: false, AcceptedHello.Stage: WpdCameraAgentProtocolV3.Stage };
    private bool ReadyForAgentPress => !_closing && TrustedStage && _state is not null &&
        _sentAgainst is null && !_busy && _screenAllowsActions && !RecordingDestinationPreparationActive &&
        !_calibrationPage.IsPressing;
    private bool RecordingDestinationPreparationActive => _waitingForRecordingDestinationPreparation ||
        _recordingDestinationPreparation?.Status == WpdV3RecordingDestinationPreparationStatus.Running;
    private bool CanPrepareRecordingDestination => ReadyForAgentPress && CanStartRecordingDestinationPreparation;
    private bool CanStartRecordingDestinationPreparation =>
        IsSettingsVisible && _screenAllowsActions && _sentAgainst is null && ShowRecordingDestinationPreparation &&
        !_waitingForCapture && !_recordingDestinationPreparationRequested &&
        _recordingDestinationPreparation is { Status: WpdV3RecordingDestinationPreparationStatus.Idle, Allowed: true } &&
        _state is { HoldsReadable: true, Holds.Count: 0, Capture.Status: WpdV3CaptureStatus.None or WpdV3CaptureStatus.Ended } state &&
        state.Cameras.Count == 2 && state.Cameras.All(camera => camera.State == WpdCameraState.Stopped);
    // The presses that move the displayed position (the estimate, the hand steps, the return to automatic) do not wait for the layout to be
    // read again after a press of the placement (_sideAfHeldForLayout): a swap's hold has no count that ends it, so a layout answer that
    // never comes would keep them off for good. Each of them names the serial of the picture it was pressed on, and the Agent refuses a
    // press that names an old one.
    private bool CanMoveDisplayedPosition => IsPreparationVisible && IsJoinedView && _liveFrame is not null && ReadyForAgentPress;
    private bool CanAutoAdjust => CanMoveDisplayedPosition && !_waitingForCapture && AgentAllows(WpdV3Press.AutoAdjust);

    // Checked again after the state lock is taken, when the busy flag is already set: a state read that
    // finished while the press waited decides with its own permission, not the one the press was made with.
    private bool CanSendAutoAdjust() => !_closing && _screenAllowsActions && _sentAgainst is null &&
        !_waitingForCapture && !RecordingDestinationPreparationActive && IsPreparationVisible && IsJoinedView &&
        _liveFrame is not null && AgentAllows(WpdV3Press.AutoAdjust);
    private bool CanStep => CanMoveDisplayedPosition && AgentAllows(WpdV3Press.StepPosition) &&
        MovableCameras.Any(camera => camera.Alias == MovableAlias) && StepSizes.Any(option => option.Size == StepSize);

    // ---- the Agent that ended (#451) ----
    // The screen reads the end of the Agent's process in the loop that reads its state, says why in a band (the lifecycle's sentence) and, when
    // the lifecycle can start another one, offers the person a button for it. Nothing starts the Agent again by itself, and starting it
    // sends no press: the new Agent is closed, and Live View is started only by the person's own press on the live button.

    /// <summary>The Agent's process ended, or could not be started. The band is shown then.</summary>
    public bool ShowAgentEnded => _agentEnded && !_closing && !_closed;

    /// <summary>The lifecycle's sentence for how the Agent ended (the cause and what to do), as the lifecycle made it.</summary>
    public string AgentEndedText => _agentEndedText;

    /// <summary>The button that starts the Agent again. Shown only where the lifecycle can: the Agent ended or its start failed.</summary>
    public bool ShowRestartAgent => CanRestartAgent;

    public string RestartAgentLabel => WpdLiveStageText.RestartAgentButton;

    public ICommand RestartAgentCommand => _restartAgent;

    // Not while an earlier child is not confirmed stopped (Blocked), not after the window began to close or the Agent was not trusted any
    // more (the screen then asks to close and open the app), and not while a press is being sent.
    private bool CanRestartAgent => _agentEnded && !_trustLost && !_closing && !_closed && !_busy &&
        _host is { Snapshot.Phase: WpdAgentLifecyclePhase.Exited or WpdAgentLifecyclePhase.StartFailed };

    // After a close that could not be confirmed (#456) the screen is not reading the Agent again, so it does not say it is: it says the app is
    // being closed and what to do. The mark is set only by a close that failed, so that a close that is still under way (the flag _closing is
    // already true then) keeps saying what it said.
    private string WaitingOrEnded => _closeNotConfirmed ? CloseUnderWayReason : _agentEnded ? AgentEndedReason : WaitingForState;

    // Remembers that the Agent's process is gone, with the lifecycle's own sentence for it. Not while the window closes, and not after the
    // Agent was distrusted (the screen has its own sentence for that and the lifecycle was told to close).
    private void ObserveAgentEnd()
    {
        if (_closing || _closed || _trustLost)
            return;
        var message = _host?.Snapshot.Message ?? string.Empty;
        var text = message.Length > 0 ? message : WpdAgentLifecycleText.MessageFor(WpdAgentLifecyclePhase.Exited, null);
        if (_agentEnded && _agentEndedText == text)
            return;
        _agentEnded = true;
        _agentEndedText = text;
        NotifyControls();
    }

    // What the screen holds of the connection that ended is let go, so that nothing an old Agent said is used against the new one. The result
    // on the screen stays (it can still be output), and so do the marks that belong to it and not to the connection. What the old Agent did
    // not have is asked of the new one again.
    private void ForgetConnection()
    {
        _pollLifetime?.Cancel();
        _pollLifetime?.Dispose();
        _pollLifetime = null;
        _focusRun?.Cancel();
        _focusRun = null;
        _focusLines = [];
        _client = null;
        _state = null;
        _sentAgainst = null;
        _lastConfirmedCapture = null;
        _lastStateCommunicationIssue = null;
        _lastRigLayoutNotUsed = null;
        ForgetPlacementNotice();
        _failedReads = 0;
        _waitingForCapture = false;
        _resultSpansFlow = false;
        _showSettings = false;
        _settingsReturnWatch = false;
        ClearLiveImages();
        _afAnswer = null;
        _oneCameraAnswer = null;
        _rigLayout = null;
        CloseRigLayoutPanel();
        _sideAfHeldForLayout = false;
        _sideAfHeldBySwap = false;
        _layoutReadsMissedWhileSideAfHeld = 0;
        _recordingDestinationPreparation = null;
        _recordingDestinationPreparationRequested = false;
        _waitingForRecordingDestinationPreparation = false;
        // Whether the old Agent had the calibration and the settings screen is a fact of that Agent: the new one is asked about both.
        _settingsPanel.ForgetAgent();
        _calibrationPage.ForgetAgent();
        SetAdjustAnswer(null);
        _adjustReadWanted = true;
        _adjustExpanded = false;
        _adjustOpenedFor = null;
        _stepClicks.Clear();
        _stepClicksOf = null;
        ClearSeamReview();
        _supportsRecordingDestinationPreparation = null;
        _supportsAfArea = null;
        _supportsAfAreaMarks = null;
        _supportsCompositeOverlap = null;
        SetOverlapAnswer(null);
        _supportsAfAreaJoined = null;
        _supportsOneCamera = null;
        _supportsRigLayout = null;
        _supportsResultAdjust = null;
        _supportsResultOriginals = null;
        _supportsResultPreview = null;
        _supportsResultDismiss = null;
        _supportsSeamView = null;
    }

    private async Task RestartAgentAsync()
    {
        if (!CanRestartAgent)
            return;
        _busy = true;
        NotifyControls();
        try
        {
            // The old connection is let go while the lock is held, so that a read of it does not run beside the new one.
            await _agentIo.WaitAsync(_lifetime.Token).ConfigureAwait(true);
            try
            {
                if (_closing || _closed)
                    return;
                ForgetConnection();
            }
            finally
            {
                _agentIo.Release();
            }

            await ConnectAsync(_lifetime.Token).ConfigureAwait(true);
        }
        catch (Exception exception) when (exception is not (OutOfMemoryException or OperationCanceledException))
        {
            // A start that fails in a way nobody foresaw must neither leave the button stuck nor reach the window.
            _agentEnded = true;
            _agentEndedText = WpdLiveStageText.AlertStartFailed;
        }
        finally
        {
            _busy = false;
            NotifyControls();
        }
    }

    internal async Task InitializeAsync(CancellationToken token)
    {
        if (_host is null || _closed || _closing || _client is not null)
            return;
        await ConnectAsync(token).ConfigureAwait(true);
    }

    // Starts the Agent when none runs (or takes the one that runs), reads its state once and starts the one loop that reads it again. Used
    // by the first connection and by the person's restart of an Agent that ended. It sends no press: nothing here starts Live View.
    // False when no running Agent was reached; the band then says why (the lifecycle's own sentence for the start that failed).
    private async Task<bool> ConnectAsync(CancellationToken token)
    {
        var start = await _host!.EnsureStartedAsync(token).ConfigureAwait(true);
        if (start.Client is not { } connected)
        {
            _agentEnded = true;
            // A start that leaves an earlier child not confirmed stopped is told by the lifecycle's own sentence for that phase.
            var snapshot = _host.Snapshot;
            _agentEndedText = snapshot.Phase == WpdAgentLifecyclePhase.Blocked && snapshot.Message.Length > 0 ? snapshot.Message : start.Message;
            NotifyControls();
            return false;
        }
        _client = connected;
        _generation = _host.Snapshot.Generation;
        // Cleared before the first read, so that an Agent found ended again by that read is not hidden by this.
        _agentEnded = false;
        _agentEndedText = string.Empty;
        await PollGuardedAsync(token).ConfigureAwait(true);
        if (_options.RunPollLoop && !_trustLost && !_closed && !_closing)
        {
            _pollLifetime = CancellationTokenSource.CreateLinkedTokenSource(_lifetime.Token);
            _ = PollLoopAsync(_pollLifetime.Token);
        }
        return true;
    }

    internal async Task PollOnceAsync(CancellationToken token = default)
    {
        if (_client is not { } client || _closing || _closed || _trustLost)
            return;
        await _agentIo.WaitAsync(token).ConfigureAwait(true);
        var checkpoint = "read state";
        try
        {
            // The loop's token ends the wait for the lock and the wait between reads. A read that has gone out is not taken back by it: the
            // Agent's answer to it is always taken, and only Close() ends the requests. A connection that was let go while this read waited
            // for the lock (the Agent was started again) is not read by this loop.
            if (_closed || token.IsCancellationRequested || !ReferenceEquals(_client, client))
                return;
            var requests = _lifetime.Token;
            if (!CurrentAgentIsRunning() || _closing)
            {
                _lastStateCommunicationIssue = "agent unavailable";
                ObserveAgentEnd();
                await ApplyStateAsync(null).ConfigureAwait(true);
                return;
            }

            var reply = await client.GetStateAsync(requests).ConfigureAwait(true);
            var state = reply.Value;
            // Only the state read counts as a failed read when it is refused: the optional reads below are refused by an Agent
            // that has no such operation, and say nothing about whether the state can be read.
            var stateRefused = state is null && reply.Refusal is not null;
            if (state is not null && TrustedStage && CurrentAgentIsRunning() && !_closing)
                _lastConfirmedCapture = state.Capture;
            else if (reply.Refusal is { } refusal)
                _lastStateCommunicationIssue = $"{checkpoint} {DescribeRefusal(refusal)}";
            if (state is not null && (IsSettingsVisible || RecordingDestinationPreparationActive))
            {
                checkpoint = "read recording destination preparation";
                await ReadRecordingDestinationPreparationAsync(client, requests).ConfigureAwait(true);
            }
            if (state is not null && IsSettingsVisible)
            {
                checkpoint = "read camera settings";
                await ReadCameraSettingsAsync(client, requests).ConfigureAwait(true);
            }
            // The calibration is read once after connecting, once after an answer to a press (by the page), and here at every
            // state read while its page is open. An Agent that has none is asked once and not again.
            if (state is not null && TrustedStage && _calibrationPage.WantsRead && CurrentAgentIsRunning() && !_closing)
            {
                checkpoint = "read calibration";
                await _calibrationPage.ReadAsync(requests).ConfigureAwait(true);
            }
            // The layout of the two cameras is read before the pictures, at every pass: the panes are arranged by it, and what a swap may do
            // (swapSides) changes with the capture and the settings. It is read again after a press of the swap, in the same hold.
            if (state is not null && IsPreparationVisible && !_trustLost && !_closing)
            {
                checkpoint = "read rig layout";
                await ReadRigLayoutAsync(client, requests).ConfigureAwait(true);
            }
            WpdV3CompositeFrameResult? frame = null;
            if (state is not null && IsPreparationVisible)
            {
                if (IsJoinedView && state.Composite.Status != WpdV3CompositeStatus.Unavailable &&
                    state.Cameras.Any(camera => camera.State == WpdCameraState.Live) &&
                    _liveFrame?.FrameNumber != state.Composite.FrameNumber)
                {
                    checkpoint = "read composite frame";
                    var compositeReply = await client.GetCompositeFrameAsync(requests).ConfigureAwait(true);
                    if (!compositeReply.Succeeded)
                        ClearLiveImages();
                    frame = compositeReply.Value;
                }
                else if (IsPerCameraView)
                {
                    checkpoint = "read camera frame";
                    await ReadCameraPanesAsync(client, state, requests).ConfigureAwait(true);
                }
                if (!_trustLost)
                {
                    checkpoint = "read AF area";
                    await ReadAfAreaAsync(client, requests).ConfigureAwait(true);
                }
                if (!_trustLost)
                {
                    checkpoint = "read AF area marks";
                    await ReadAfAreaMarksAsync(client, requests).ConfigureAwait(true);
                }
                if (!_trustLost)
                {
                    checkpoint = "read AF area joined";
                    await ReadAfAreaJoinedAsync(client, requests).ConfigureAwait(true);
                }
                if (!_trustLost)
                {
                    checkpoint = "read one camera capture";
                    await ReadOneCameraAsync(client, requests).ConfigureAwait(true);
                }
            }
            if (state is not null && !_trustLost)
            {
                checkpoint = "read composite overlap";
                await ReadCompositeOverlapAsync(client, state, frame, requests).ConfigureAwait(true);
            }
            if (state is not null && !_trustLost && WantsResultAdjustRead(state) && ResultAdjustReadIsDue())
            {
                checkpoint = "read result adjust";
                await ReadResultAdjustAsync(client, requests).ConfigureAwait(true);
            }
            if (state is not null && !_trustLost && WantsResultOriginalsRead(state))
            {
                checkpoint = "read result originals";
                await ReadResultOriginalsAsync(client, state.Capture.Result!, requests).ConfigureAwait(true);
            }
            // The preview is read once a state pass while the adjustment is open; its crops only when a new one is shown (#446).
            if (state is not null && !_trustLost && WantsResultPreviewRead(state))
            {
                checkpoint = "read result preview";
                await ReadResultPreviewAsync(client, requests).ConfigureAwait(true);
            }
            if (!CurrentAgentIsRunning() || _closing)
            {
                _lastStateCommunicationIssue = "agent unavailable";
                ObserveAgentEnd();
                state = null;
                stateRefused = false;
            }
            checkpoint = "apply state";
            await ApplyStateAsync(state, frame).ConfigureAwait(true);
            if (_trustLost)
            {
                _lastStateCommunicationIssue = "composite frame image rejected";
                await StopAfterDistrustAsync(WpdLiveStageText.AlertDistrustedFrame).ConfigureAwait(true);
            }
            if (state is not null && !_trustLost)
            {
                _failedReads = 0;
                if (_notice == WpdLiveStageText.AlertAgentGone)
                {
                    _notice = string.Empty;
                    NotifyControls();
                }
            }
            else if (stateRefused && !_trustLost)
            {
                // A state read that a running Agent refuses is a failed read, as one that could not be completed is: without the count
                // the screen stays without a picture and without a sentence for as long as the refusals go on.
                _failedReads++;
                if (_failedReads >= _options.MaxConsecutiveFailures)
                {
                    _notice = WpdLiveStageText.AlertAgentGone;
                    NotifyControls();
                }
            }
        }
        catch (Exception exception) when (exception is HardwareProtocolViolationException or HardwareCameraAgentServerIdentityException)
        {
            _lastStateCommunicationIssue = $"{checkpoint} {DescribeCommunicationFailure(exception)}";
            await StopAfterDistrustAsync(WpdLiveStageText.AlertDistrustedAgreement).ConfigureAwait(true);
        }
        catch (Exception exception) when (exception is IOException or TimeoutException)
        {
            _lastStateCommunicationIssue = $"{checkpoint} {DescribeCommunicationFailure(exception)}";
            await ApplyStateAsync(null).ConfigureAwait(true);
            _failedReads++;
            if (_failedReads >= _options.MaxConsecutiveFailures)
            {
                _notice = WpdLiveStageText.AlertAgentGone;
                NotifyControls();
            }
        }
        finally
        {
            _agentIo.Release();
        }
    }

    // A read that fails in a way nobody foresaw counts as a failed read, as a read that could not be completed does: the loop goes on, the
    // screen reads again, and it says the Agent cannot be reached once the failures in a row reach the limit. Without it such a read ends
    // the loop for good and no sentence is shown. Only the end of the loop itself (its token cancelled) passes through.
    private async Task PollGuardedAsync(CancellationToken token)
    {
        try
        {
            await PollOnceAsync(token).ConfigureAwait(true);
        }
        catch (Exception exception) when (exception is not OutOfMemoryException &&
                                          !(exception is OperationCanceledException && token.IsCancellationRequested))
        {
            _lastStateCommunicationIssue = $"unexpected {exception.GetType().Name}";
            try
            {
                await ApplyStateAsync(null).ConfigureAwait(true);
            }
            catch (Exception again) when (again is not OutOfMemoryException)
            {
                // The state is already let go; what is left of the failure is the count below.
            }

            _failedReads++;
            if (_failedReads >= _options.MaxConsecutiveFailures)
                _notice = WpdLiveStageText.AlertAgentGone;
            NotifyControls();
        }
    }

    // The wait before the next read: short while something the person watches changes with the Agent's answers (the live stop is offered,
    // the settings panel or the calibration flow works, a hand adjustment is open or its remake is under way on the result screen), and
    // long otherwise. Only the interval of the reads; nothing is sent.
    internal TimeSpan NextPollInterval =>
        _state?.Presses.Any(press => press.Press == WpdV3Press.StopLive && press.Allowed) == true ||
        _settingsPanel.Busy || _calibrationPage.IsFlowOpen ||
        (ResultOnScreen && (IsAdjustRemaking || (_adjustExpanded && IsAdjustOffered)))
            ? _options.ActivePollInterval : _options.IdlePollInterval;

    private bool CurrentAgentIsRunning() => _options.AgentIsRunning?.Invoke() ?? (_host is null ||
        _host.Snapshot is { Phase: WpdAgentLifecyclePhase.Running } snapshot && snapshot.Generation == _generation);

    private async Task ReadRecordingDestinationPreparationAsync(IWpdCameraAgentClientV3 client, CancellationToken token)
    {
        if (_supportsRecordingDestinationPreparation == false || client is not IWpdRecordingDestinationPreparationClient preparation)
            return;

        var reply = await preparation.ReadRecordingDestinationPreparationAsync(token).ConfigureAwait(true);
        if (reply.Value is not { } state)
        {
            _recordingDestinationPreparation = null;
            if (!_recordingDestinationPreparationRequested && reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation)
                _supportsRecordingDestinationPreparation = false;
            return;
        }

        _supportsRecordingDestinationPreparation = true;
        _recordingDestinationPreparation = state;
        if (!_waitingForRecordingDestinationPreparation || state.Status == WpdV3RecordingDestinationPreparationStatus.Running)
            return;
        _waitingForRecordingDestinationPreparation = false;
        if (state.Status == WpdV3RecordingDestinationPreparationStatus.Finished)
            _notice = string.Empty;
        else
            _notice = RecordingDestinationUnconfirmed;
    }

    // The settings screen is optional: an Agent without it answers UnsupportedOperation to the first read and is not asked again.
    private async Task ReadCameraSettingsAsync(IWpdCameraAgentClientV3 client, CancellationToken token)
    {
        if (!_settingsPanel.WantsRead)
            return;
        if (client is not IWpdCameraSettingsClient settings)
        {
            _settingsPanel.ApplyRead(WpdV3Reply<WpdV3CameraSettings>.Refused(new WpdV3Refusal
            {
                ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
            }));
            return;
        }

        _settingsPanel.ApplyRead(await settings.ReadCameraSettingsAsync(token).ConfigureAwait(true));
    }

    private async Task ReadCameraPanesAsync(IWpdCameraAgentClientV3 client, WpdV3StateResult state, CancellationToken token)
    {
        if (_panes.Count == 0)
        {
            _panes = state.Cameras.Select(camera => new WpdLivePaneViewModel(camera.Alias, _options.UtcNow)).ToArray();
            ApplyOneCameraToPanes();
            ApplyRigLayoutToPanes();
        }
        // A capture that the Agent says is in progress (#426): the Live View may be kept open for it, so that the Agent still says a camera is
        // live although it sends no picture until the capture has ended. Each pane is given the Agent's progress row (the row that the place of
        // the joined picture says, or the screen's existing word when the Agent gives none) and the screen's word for the state: a pane
        // without a recent picture of a live camera says them in place of waiting for a picture, and that old picture is not asked for
        // again meanwhile. A camera with a recent picture is shown as before. With no capture in progress both are empty and the panes are
        // what they were. The state that was just read is asked, not the one that is held.
        var captureWord = CaptureInProgressWord(state.Capture.Status) ?? string.Empty;
        var captureRow = state.Capture.Rows.FirstOrDefault(row => row.Kind == "progress")?.Text;
        var captureProgress = captureWord.Length == 0 ? string.Empty : string.IsNullOrEmpty(captureRow) ? captureWord : captureRow;
        foreach (var pane in _panes)
        {
            if (!IsPerCameraView || !IsPreparationVisible || _closing)
                break;
            var camera = state.Cameras.Single(status => status.Alias == pane.Alias);
            pane.ApplyCaptureProgress(captureProgress, captureWord);
            pane.ApplyStatus(camera);
            if (camera.State != WpdCameraState.Live || camera.FrameCount == 0 || camera.FrameCount == pane.LastFrameNumber ||
                (captureWord.Length > 0 && !pane.HasRecentFrame))
                continue;
            var frame = (await client.GetFrameAsync(camera.Alias, token).ConfigureAwait(true)).Value;
            if (frame is null || !IsPerCameraView || !IsPreparationVisible || _closing)
                continue;
            if (!WpdLiveFrameCheck.IsConsistent(frame) || TryDecode(frame.Jpeg) is not { } image)
            {
                _trustLost = true;
                break;
            }
            pane.ApplyFrame(image, frame.FrameNumber, frame.Width, frame.Height);
        }
    }

    // The AF area move is optional: an Agent without it answers UnsupportedOperation to the first read and is not asked again, and the
    // screen shows nothing of it. The answer is read after the pictures of the cameras, so that the entries meet the pictures on screen.
    private async Task ReadAfAreaAsync(IWpdCameraAgentClientV3 client, CancellationToken token)
    {
        if (_supportsAfArea == false || _closing || !IsPreparationVisible || client is not IWpdAfAreaClient afArea)
            return;

        var reply = await afArea.ReadAfAreaAsync(token).ConfigureAwait(true);
        if (reply.Value is not { } answer)
        {
            if (_supportsAfArea != true && reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation)
                _supportsAfArea = false;
            _afAnswer = null;
            foreach (var pane in _panes)
                pane.ApplyAfArea(null);
            return;
        }

        _supportsAfArea = true;
        _afAnswer = answer;
        foreach (var pane in _panes)
        {
            // The place of the camera in the answer (hello order) is what says left or right, as it does in the Agent's own sentences.
            var index = IndexOfAlias(answer.Cameras, camera => camera.Alias, pane.Alias);
            pane.ApplyAfArea(index < 0 ? null : answer.Cameras[index], Math.Max(index, 0));
        }
    }

    private static int IndexOfAlias<T>(IReadOnlyList<T> cameras, Func<T, string> aliasOf, string alias)
    {
        for (var index = 0; index < cameras.Count; index++)
        {
            if (aliasOf(cameras[index]) == alias)
                return index;
        }

        return -1;
    }

    // The focus marks of the frames of the cameras' own pictures are optional: an Agent without them answers UnsupportedOperation to the
    // first read and is not asked again, and the frames stay grey. They are read at the pass of the AF area, after it, in the per-camera view
    // only (the joined picture takes its marks from the answer of afAreaJoined) and only while the AF area is answered, so that the marks meet
    // the entries on screen. A mark belongs to a pane by its alias, as the entry of the AF area does, never by its place in the list: a list
    // that differs in order or length then cannot give one camera another's mark. A refused read leaves every frame grey. Nothing is sent here
    // but the read, and no timer is involved.
    private async Task ReadAfAreaMarksAsync(IWpdCameraAgentClientV3 client, CancellationToken token)
    {
        if (_supportsAfAreaMarks == false || _closing || !IsPreparationVisible || !IsPerCameraView || _afAnswer is null ||
            client is not IWpdAfAreaMarksClient marksClient)
            return;

        var reply = await marksClient.ReadAfAreaMarksAsync(token).ConfigureAwait(true);
        if (reply.Value is not { } marks)
        {
            if (_supportsAfAreaMarks != true && reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation)
                _supportsAfAreaMarks = false;
            foreach (var pane in _panes)
                pane.ApplyAfAreaMark(null);
            return;
        }

        _supportsAfAreaMarks = true;
        foreach (var pane in _panes)
            pane.ApplyAfAreaMark(marks.Cameras.FirstOrDefault(camera => camera.Alias == pane.Alias));
    }

    // The overlap of the joined picture is optional (#454). It is read once at a state read, and only while all of these hold: it is chosen
    // from the menu, the joined picture is shown, a camera is live and a picture is on the screen (or was read in this pass). Otherwise
    // nothing is asked and the answer is let go. An Agent without it answers UnsupportedOperation, and is then never asked again (the memory
    // goes with the Agent: a new Agent is asked again). Every other refusal only takes the band away: it is not counted as a failed read
    // and it does not touch the trust in the Agent. An answer that breaks the agreement is a violation thrown by the reader, as for every
    // other read. Nothing is sent but the read, and no value of the answer is written anywhere.
    private async Task ReadCompositeOverlapAsync(
        IWpdCameraAgentClientV3 client,
        WpdV3StateResult state,
        WpdV3CompositeFrameResult? frame,
        CancellationToken token)
    {
        var wanted = _overlapBandSelected && _supportsCompositeOverlap != false && !_closing && IsPreparationVisible && IsJoinedView &&
            state.Composite.Status != WpdV3CompositeStatus.Unavailable &&
            state.Cameras.Any(camera => camera.State == WpdCameraState.Live) &&
            (frame is not null || _liveFrame is not null);
        if (!wanted)
        {
            SetOverlapAnswer(null);
            return;
        }

        // A client that has no such part is an Agent built without it: nothing is sent, and it is not asked again.
        if (client is not IWpdCompositeOverlapClient overlapClient)
        {
            _supportsCompositeOverlap = false;
            SetOverlapAnswer(null);
            return;
        }

        var reply = await overlapClient.ReadCompositeOverlapAsync(token).ConfigureAwait(true);
        if (reply.Value is not { } answer)
        {
            if (reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation)
                _supportsCompositeOverlap = false;
            SetOverlapAnswer(null);
            return;
        }

        _supportsCompositeOverlap = true;
        SetOverlapAnswer(answer);
    }

    // The shape is made again only when the rows, the size or the seam column differ from the shape that is kept: the state is read about
    // ten times a second, and an answer that is the same as the last one keeps its frozen points.
    private void SetOverlapAnswer(WpdV3CompositeOverlap? answer)
    {
        _overlapAnswer = answer;
        if (answer is null)
            _overlapShape = null;
        else if (_overlapShape is null || !_overlapShape.IsShapeOf(answer))
            _overlapShape = WpdOverlapBandShape.Create(answer);
    }

    // The joined AF frame move is optional: an Agent without it answers UnsupportedOperation to the first read and is not asked again, and
    // the screen keeps the Agent's sentence for the joined picture (the merged hint). It is read only while the joined picture is shown,
    // after the picture, so that the answer meets the picture on screen.
    private async Task ReadAfAreaJoinedAsync(IWpdCameraAgentClientV3 client, CancellationToken token)
    {
        if (!IsJoinedView)
        {
            SetJoinedAfAnswer(null);
            return;
        }

        if (_supportsAfAreaJoined == false || _closing || !IsPreparationVisible || client is not IWpdAfAreaJoinedClient joined)
            return;

        var reply = await joined.ReadAfAreaJoinedAsync(token).ConfigureAwait(true);
        if (reply.Value is not { } answer)
        {
            if (_supportsAfAreaJoined != true && reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation)
                _supportsAfAreaJoined = false;
            SetJoinedAfAnswer(null);
            return;
        }

        _supportsAfAreaJoined = true;
        SetJoinedAfAnswer(answer);
    }

    // The capture of one camera is optional: an Agent without it answers UnsupportedOperation to the first read and is not asked again.
    // An Agent with it is read at every pass, like the AF area, because what the answer allows can change. A read that is refused for another
    // reason leaves no button and is made again at the next pass. Nothing is sent here but the read.
    private async Task ReadOneCameraAsync(IWpdCameraAgentClientV3 client, CancellationToken token)
    {
        if (_supportsOneCamera == false || _closing || !IsPreparationVisible || client is not IWpdOneCameraClient oneCamera)
            return;

        var reply = await oneCamera.ReadOneCameraCaptureAsync(token).ConfigureAwait(true);
        if (reply.Value is not { } answer)
        {
            if (_supportsOneCamera != true && reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation)
                _supportsOneCamera = false;
            _oneCameraAnswer = null;
            ApplyOneCameraToPanes();
            return;
        }

        _supportsOneCamera = true;
        _oneCameraAnswer = answer;
        ApplyOneCameraToPanes();
    }

    private async Task PollLoopAsync(CancellationToken token)
    {
        try
        {
            while (!token.IsCancellationRequested && !_trustLost && !_closing && CurrentAgentIsRunning())
            {
                await _delay(NextPollInterval, token).ConfigureAwait(true);
                await PollGuardedAsync(token).ConfigureAwait(true);
            }
            // A loop that was let go (the stage closes, or the Agent was started again) leaves the screen to the one that replaced it.
            if (token.IsCancellationRequested)
                return;
            if (!_closing && !_trustLost)
            {
                ObserveAgentEnd();
                await ApplyStateAsync(null).ConfigureAwait(true);
            }
        }
        catch (OperationCanceledException) when (token.IsCancellationRequested)
        {
        }
    }

    private async Task StopAfterDistrustAsync(string notice)
    {
        _trustLost = true;
        await ApplyStateAsync(null).ConfigureAwait(true);
        _notice = notice;
        NotifyControls();
        if (_host is not null)
            await _host.ShutdownAsync().ConfigureAwait(true);
    }

    internal void SetScreenAllowsActions(bool allowed)
    {
        _screenAllowsActions = allowed;
        NotifyControls();
    }

    // The lifecycle calls this on the dispatcher with the current state and the joined frame supplied for
    // display. This method owns the decoded image and its placement token, so a read alone cannot move the token.
    internal async Task ApplyStateAsync(WpdV3StateResult? state, WpdV3CompositeFrameResult? frame = null)
    {
        // A name with a time changes with the clock; the state is read at least twice a second, so the preview follows it from here.
        ExportNaming.Refresh();
        _state = TrustedStage ? state : null;
        if (_state is null)
            _calibrationPage.Reset();
        else
            _calibrationPage.SetStage(WpdCameraAgentProtocolV3.Stage);
        if (_state is not null)
            _lastConfirmedCapture = _state.Capture;
        if (_state is null || !ReferenceEquals(_state, _sentAgainst))
            _sentAgainst = null;

        if (_state is null)
        {
            ClearLiveImages();
            _afAnswer = null;
            SetJoinedAfAnswer(null);
            // The one-camera answer goes with the state it was read beside: no button is left that cannot be pressed.
            _oneCameraAnswer = null;
            ApplyOneCameraToPanes();
            // The layout goes with the state it was read beside: no swap is offered that cannot be pressed.
            _rigLayout = null;
            CloseRigLayoutPanel();
            _recordingDestinationPreparation = null;
            _settingsPanel.Reset();
            // The adjustment's answer goes with the state it was read beside, and is read again when a state is back.
            SetAdjustAnswer(null);
            _adjustReadWanted = true;
            // The preview goes with the same state; the saved crops stay, as they are about the version on the screen.
            ClearResultPreview();
        }
        if (!IsJoinedView || _state is null || _state.Composite.Status == WpdV3CompositeStatus.Unavailable)
        {
            _liveFrame = null;
            _liveImage = null;
            _displayedPlacementSerial = IsJoinedView ? _state?.Placement.Serial : null;
        }

        if (_state is not null && !MovableCameras.Any(camera => camera.Alias == _movableAlias))
            _movableAlias = MovableCameras.FirstOrDefault()?.Alias ?? string.Empty;
        if (IsJoinedView && _state is not null && _state.Composite.Status != WpdV3CompositeStatus.Unavailable &&
            frame is not null && (_liveFrame is not { } displayed || displayed.FrameNumber != frame.FrameNumber ||
                     displayed.PlacementSerial != frame.PlacementSerial))
        {
            var sizeIsConsistent = frame.Width is > 0 and <= WpdCameraAgentProtocolV3.MaximumFrameDimension &&
                frame.Height is > 0 and <= WpdCameraAgentProtocolV3.MaximumFrameDimension &&
                WpdLiveFrameCheck.TryReadJpegSize(frame.Jpeg, out var width, out var height) &&
                width == frame.Width && height == frame.Height;
            _liveImage = sizeIsConsistent ? TryDecode(frame.Jpeg) : null;
            _liveFrame = _liveImage is null ? null : frame;
            _displayedPlacementSerial = _liveFrame?.PlacementSerial;
            if (_liveFrame is null)
            {
                _trustLost = true;
                _state = null;
            }
        }

        // The first state applied after a press of Ctrl+F is the one that its next camera waits for. It is told here, after the joined picture
        // was checked, so that a state let go with a picture that was not trusted ends the wait as no state does; and before anything is
        // awaited below (the check of a result, a new version), so that the next camera does not lose its window to that work.
        _focusRun?.StateApplied(_state is not null);

        if (_state?.Capture.Status is null or WpdV3CaptureStatus.StoppingLive or WpdV3CaptureStatus.Capturing or WpdV3CaptureStatus.Composing)
            _waitingForCapture = false;

        // An Agent that is gone sends no state again, so a result held through a flow would stay hidden for good and could not be output. It is
        // shown as it was held. A state that is only missed while the Agent still runs is not this, and the result stays hidden.
        if (_state is null && !_closing && !CurrentAgentIsRunning())
        {
            _calibrationPage.OnAgentGone();
            _resultSpansFlow = false;
        }

        ReconcileResultAfterCalibration();
        var ended = _state?.Capture.Result;
        if (ended is not null && ended.RunId != _dismissedRunId && _result is null)
        {
            _waitingForCapture = false;
            _result = ended;
            _resultGeneration = _generation;
            _resultHoldRows = _state!.Holds.SelectMany(hold => hold.ResultRows).ToArray();
            _notice = string.Empty;
            ClearSeamReview();
            HoldResultThroughFlow();
            NotifyControls();
            if (ended.Kind == WpdV3ResultKind.Composite && ShowOutput)
                await VerifyResultAsync(ended).ConfigureAwait(true);
            else if (ended.OneCamera is not null)
                await VerifyOneCameraResultAsync(ended).ConfigureAwait(true);
        }
        else if (_result is not null && ended?.RunId == _result.RunId)
        {
            _resultHoldRows = _state!.Holds.SelectMany(hold => hold.ResultRows).ToArray();
            // The Agent made another version of this result (#445). It is shown only after it is checked; the result of a run that was
            // put away is never taken again.
            if (VersionOf(ended!) != VersionOf(_result))
                await TakeNewVersionAsync(ended!).ConfigureAwait(true);
            else if (ReviewRetryDue)
                await VerifyResultAsync(_result!).ConfigureAwait(true);
        }
        ReturnFromSettingsWhenLiveStartedAgain();
        SetFocusLines();
        NotifyControls();
    }

    // The panel was closed with the Agent's own button and the Agent has started Live View again (#465 B-1): the setup screen draws no
    // picture and offers no Live View button, so it is left the way its own button leaves it. The decision is the Agent's camera states
    // alone: a camera that is no longer stopped, while the setup screen is shown and the panel does not hold it. A camera that stays stopped
    // leaves the screen where it is, and so does a setup screen that was opened without the panel (nothing was kept for it). Sends nothing.
    private void ReturnFromSettingsWhenLiveStartedAgain()
    {
        if (!_settingsReturnWatch)
            return;
        // Left, or covered by a result, by some other way: what was kept is of no use any more.
        if (!IsSettingsVisible)
        {
            _settingsReturnWatch = false;
            return;
        }

        if (_state is null || _settingsPanel.HoldsScreen || !_state.Cameras.Any(camera => camera.State != WpdCameraState.Stopped))
            return;
        SetSettings(false);
    }

    // True when a state has been read and it lists at least one camera, every one of them stopped. No state yet, or no camera in it, is false.
    private bool AllCamerasStoppedInLastState() =>
        _state is { } state && state.Cameras.Any() && state.Cameras.All(camera => camera.State == WpdCameraState.Stopped);

    // The composite on the screen could not be checked and has been checked fewer than MaxReviewAttempts times: it is checked again at this
    // state read. Reading the files sends nothing to the Agent, and nothing here is a press. A press that is under way keeps the screen as it is.
    private bool ReviewRetryDue => !_closing && !_closed && !_busy && !_verifying &&
        _result is { Kind: WpdV3ResultKind.Composite } shown && ShowOutput && _verifiedReview is null &&
        _reviewAttemptsOf == (shown.RunId, VersionOf(shown)) && _reviewAttempts < MaxReviewAttempts;

    // A result of one camera has no composite and nothing to review or accept. Its one original, when it was saved, is shown only after its
    // length and SHA-256 match the Agent's facts; an original that cannot be read or checked is shown as no picture, with the existing
    // sentence for an unconfirmed result, and the Agent's rows stay. The result has no image at all when nothing was saved.
    private async Task VerifyOneCameraResultAsync(WpdV3CaptureResult ended)
    {
        if (ended.Images.Count != 1 || ended.Images[0] is not { Role: WpdV3ImageRole.Original } original)
            return;
        try
        {
            var jpeg = await _reviews.ReadOneOriginalAsync(ended.RunId, new WpdPairReviewImage
            {
                Role = "original",
                CameraAlias = original.CameraAlias,
                Sha256 = original.Sha256,
                Bytes = original.Bytes,
            }, _lifetime.Token).ConfigureAwait(true);
            if (_closed || !ReferenceEquals(_result, ended))
                return;
            var image = await DecodeOriginalAsync(jpeg).ConfigureAwait(true);
            // The screen may have moved on while the picture was opened off the screen's thread.
            if (_closed || !ReferenceEquals(_result, ended))
                return;
            _oneCameraImage = image;
            _notice = _oneCameraImage is null ? OneCameraUnconfirmed : string.Empty;
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            // Not checked (wrong length or digest, no file, a file that cannot be opened) or the window is closing: no picture.
            if (!_closed && ReferenceEquals(_result, ended))
                _notice = OneCameraUnconfirmed;
        }
    }

    // The composite of the result is checked (its files, its length and SHA-256, its record) and opened. It is tried at most MaxReviewAttempts
    // times for one version, the first at the result's arrival and the others at the next state reads. A check that fails leaves no sentence
    // in the notice: ReviewProblem says it for as long as the composite is not checked, so that the next press does not clear it.
    private async Task VerifyResultAsync(WpdV3CaptureResult ended)
    {
        var key = (ended.RunId, VersionOf(ended));
        if (_reviewAttemptsOf != key)
        {
            _reviewAttemptsOf = key;
            _reviewAttempts = 0;
        }

        _reviewAttempts++;
        _verifying = true;
        try
        {
            var review = await _reviews.OpenAsync(ended, _lifetime.Token).ConfigureAwait(true);
            if (_closed || !ReferenceEquals(_result, ended))
                return;
            var image = await DecodeResultAsync(review.CompositeJpeg).ConfigureAwait(true);
            // The screen may have moved on while the picture was opened off the screen's thread.
            if (_closed || !ReferenceEquals(_result, ended))
                return;
            _resultImage = image;
            _verifiedReview = image is null ? null : review;
            _exportedToFolder = false;
            _exportedByDialog = false;
            // Only the sentence about the check itself is taken away by a check that passed. A sentence that another press left while the
            // composite was unchecked (a refusal, a save that stopped) is not about the check and stays until the next press.
            if (_verifiedReview is not null && _notice == ReviewUnavailable)
                _notice = string.Empty;
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            // Not checked, or the window is closing: the composite stays unchecked and ReviewProblem says so.
        }
        finally
        {
            _verifying = false;
        }

        await ReadSeamViewAsync(ended).ConfigureAwait(true);
    }

    private bool CanRecheckReview => ShowRecheckReview && !_takingVersion;

    // The person's own check again of a composite that could not be checked. The count of the automatic checks is put back, so that the
    // checks of the next state reads follow this one as they follow the first. It reads the files the screen already holds and sends no
    // press; the one read of the seam view that follows a check that passed goes under the Agent lock, as it does at a state read.
    private async Task RecheckReviewAsync()
    {
        if (!CanRecheckReview || _result is not { Kind: WpdV3ResultKind.Composite } shown)
            return;
        _busy = true;
        NotifyControls();
        try
        {
            await _agentIo.WaitAsync(_lifetime.Token).ConfigureAwait(true);
            try
            {
                if (_closing || _closed || !ReferenceEquals(_result, shown) || _verifiedReview is not null || _verifying)
                    return;
                _reviewAttempts = 0;
                await VerifyResultAsync(shown).ConfigureAwait(true);
            }
            catch (Exception exception) when (exception is HardwareProtocolViolationException or HardwareCameraAgentServerIdentityException)
            {
                await StopAfterDistrustAsync(WpdLiveStageText.AlertDistrustedAgreement).ConfigureAwait(true);
            }
            finally
            {
                _agentIo.Release();
            }
        }
        catch (OperationCanceledException) when (_lifetime.IsCancellationRequested)
        {
            // The window is closing: nothing more is checked.
        }
        finally
        {
            _busy = false;
            NotifyControls();
        }
    }

    // The seam review is optional: an Agent without it answers UnsupportedOperation to the first read and is not asked again. It is
    // asked once for a result, after the picture of the result was checked and decoded, and only the answer that names this run,
    // this composite and this size opens the entrance. A read that could not be completed leaves the entrance hidden and is not
    // repeated; an answer that breaks the agreement is raised to the caller as every other read of the Agent is.
    private async Task ReadSeamViewAsync(WpdV3CaptureResult ended)
    {
        if (_supportsSeamView == false || _client is not IWpdSeamViewClient seamClient || !TrustedStage || _closing ||
            !CurrentAgentIsRunning() || !ReferenceEquals(_result, ended) || _verifiedReview is not { } verified ||
            _resultImage is not BitmapSource image)
            return;
        var composites = ended.Images.Where(candidate => candidate.Role == WpdV3ImageRole.Composite).ToArray();
        if (composites.Length != 1)
            return;

        WpdV3Reply<WpdV3SeamView> reply;
        try
        {
            reply = await seamClient.ReadSeamViewAsync(_lifetime.Token).ConfigureAwait(true);
        }
        catch (Exception exception) when (exception is IOException or TimeoutException or OperationCanceledException or InvalidOperationException)
        {
            return;
        }

        if (reply.Value is not { } answer)
        {
            if (_supportsSeamView != true && reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation)
                _supportsSeamView = false;
            return;
        }

        _supportsSeamView = true;
        // The screen may have moved on while the Agent answered: another result, a retake, a closed window.
        if (_closed || _closing || !ReferenceEquals(_result, ended) || !ReferenceEquals(_resultImage, image) ||
            !ReferenceEquals(_verifiedReview?.CompositeJpeg, verified.CompositeJpeg))
            return;
        _seamReview = WpdSeamReviewViewModel.TryCreate(answer, ended.RunId, composites[0].Sha256, image);
        // The saved composite's own crops for the result screen (#446): a set of their own, cut from the same picture.
        _savedCrops = _seamReview?.MakeCrops() ?? [];
        NotifyControls();
    }

    // The crops of the result screen and the preview go with the seam view: they are about the version it names.
    private void ClearSeamReview()
    {
        _seamReview = null;
        _savedCrops = [];
        ClearResultPreview();
    }

    private bool CanOpenSeamReview => !_closed && !_busy && _seamReview is not null && ShowSeamReview is not null;

    private void OpenSeamReview()
    {
        if (!CanOpenSeamReview || _seamReview is not { } review)
            return;
        // The model is kept for as long as the result is on the screen, so a window that is opened again starts from what a new window
        // shows (no seam line, the whole picture) whatever the window itself does.
        review.Reset();
        ShowSeamReview!(review);
    }

    private Task CaptureAsync()
    {
        if (!CanCapture || _displayedPlacementSerial is not { } displayed)
            return Task.CompletedTask;
        _waitingForCapture = true;
        _capturePressName = "CapturePair";
        return SendAsync((client, token) => client.CapturePairAsync(displayed, token), capture: true);
    }

    private bool LiveIsRunning => _state?.Capture.Status is
            WpdV3CaptureStatus.StoppingLive or WpdV3CaptureStatus.Capturing or WpdV3CaptureStatus.Composing ||
        _state?.Cameras.Any(camera => camera.State is WpdCameraState.Starting or WpdCameraState.Live or WpdCameraState.Stopping) == true;

    // After a failure the camera program keeps the failed camera on the screen until a stop is pressed (the stop is the acknowledgement),
    // and it starts nothing before that. No camera runs then, StartLive is refused and StopLive is allowed: the one button offers the stop,
    // as the composite screen does. Without this the button stays "start", cannot be pressed, and nothing else clears the failure (#461).
    private bool StopAcknowledgesFailure =>
        !LiveIsRunning && !AgentAllows(WpdV3Press.StartLive) && AgentAllows(WpdV3Press.StopLive);

    private WpdV3Press LivePress => LiveIsRunning || StopAcknowledgesFailure ? WpdV3Press.StopLive : WpdV3Press.StartLive;

    private Task LiveAsync()
    {
        var press = LivePress;
        if (!IsPreparationVisible || !ReadyForAgentPress || !AgentAllows(press))
            return Task.CompletedTask;
        return SendAsync((client, token) => client.PressAsync(press, token));
    }

    private static WpdV3StepDirection? ParseDirection(string direction) =>
        Enum.TryParse<WpdV3StepDirection>(direction, out var parsed) && Enum.IsDefined(parsed) ? parsed : null;

    private Task StepAsync(string direction)
    {
        if (!CanStep || _liveFrame is not { } frame || ParseDirection(direction) is not { } move)
            return Task.CompletedTask;
        var alias = MovableAlias;
        var size = StepSize;
        return SendAsync((client, token) => client.StepPositionAsync(alias, move, size, frame.PlacementSerial, token), positionPress: true);
    }

    private Task ReturnToAutomaticAsync()
    {
        if (!CanMoveDisplayedPosition || !AgentAllows(WpdV3Press.ReturnToAutomatic) || _liveFrame is not { } frame)
            return Task.CompletedTask;
        return SendAsync((client, token) => client.ReturnToAutomaticAsync(frame.PlacementSerial, token), positionPress: true);
    }

    // One press sends one AutoAdjust against the shown picture. The Agent answers an old picture by leaving the
    // position alone and saying so in the band, so the serial is taken here and not refreshed before sending.
    private Task AutoAdjustAsync()
    {
        if (!CanAutoAdjust || _liveFrame is not { } frame)
            return Task.CompletedTask;
        var seenSerial = frame.PlacementSerial;
        return SendAsync((client, token) => client.AutoAdjustAsync(seenSerial, token), canSend: CanSendAutoAdjust, positionPress: true);
    }

    private void ClearLiveImages()
    {
        _liveFrame = null;
        _liveImage = null;
        _displayedPlacementSerial = null;
        SetOverlapAnswer(null);
        SetJoinedAfAnswer(null);
        foreach (var pane in _panes)
            pane.Close(WpdLivePaneState.NoAgent);
    }

    private bool AgentAllows(WpdV3Press press) => _state?.Presses.Any(row => row.Press == press && row.Allowed) == true;

    private bool CanRelease(WpdV3Hold hold) => IsPreparationVisible && ReadyForAgentPress &&
        AgentAllows(WpdV3Press.ReleaseCameraHold) && CurrentHold(hold) is not null;

    private WpdV3Hold? CurrentHold(WpdV3Hold hold) => Holds.FirstOrDefault(current =>
        current.HoldSerial == hold.HoldSerial && current.Confirm == hold.Confirm);

    private Task ReleaseAsync(WpdV3Hold hold)
    {
        if (!CanRelease(hold) || !AskOnce(hold.Confirm) || !CanRelease(hold))
            return Task.CompletedTask;
        return SendAsync((client, token) => client.ReleaseCameraHoldAsync(hold.HoldSerial, token));
    }

    // One asking window at a time. The window that asks is modal, but the screen goes on reading meanwhile and a second ask can come (the
    // window's close, tried again). A second ask while one is open is answered "go back": nothing is put away and nothing is sent.
    private bool AskOnce(WpdV3Confirm confirm)
    {
        if (_confirmOpen || Confirm is not { } ask)
            return false;
        _confirmOpen = true;
        try
        {
            return ask(confirm);
        }
        finally
        {
            _confirmOpen = false;
        }
    }

    private Task ApproveAsync()
    {
        if (!CanApprove || _state?.Settings is not { } shown || !AskOnce(shown.Confirm) ||
            !CanApprove || _state?.Settings is not { } current ||
            current.SettingsSerial != shown.SettingsSerial || current.Confirm != shown.Confirm)
            return Task.CompletedTask;
        return SendAsync((client, token) => client.ApproveCaptureSettingsAsync(shown.SettingsSerial, token));
    }

    private Task PrepareRecordingDestinationAsync()
    {
        if (!CanPrepareRecordingDestination || _client is not IWpdRecordingDestinationPreparationClient preparation ||
            !AskOnce(RecordingDestinationConfirmation) || !CanPrepareRecordingDestination ||
            !ReferenceEquals(preparation, _client) || !CurrentAgentIsRunning())
            return Task.CompletedTask;
        return SendAsync((_, token) => preparation.PrepareRecordingDestinationAsync(token), recordingDestinationPreparation: true);
    }

    private async Task SendAsync(Func<IWpdCameraAgentClientV3, CancellationToken, Task<WpdV3Reply<WpdV3PressResult>>> send,
        bool capture = false, bool recordingDestinationPreparation = false, Func<bool>? canSend = null, bool settings = false,
        FocusAtFramesRun? focusRun = null, bool namesOwnSerial = false, string? silentResultCode = null, bool positionPress = false)
    {
        // A press of any other kind ends a Ctrl+F that is waiting to send to its next camera.
        if (focusRun is null)
            _focusRun?.Cancel();
        if (capture)
            _capturePressDiagnostic = "not-sent";
        _sendsInFlight++;
        _placementAsideAsked = false;
        _busy = true;
        _notice = string.Empty;
        _positionPressNotice = string.Empty;
        NotifyControls();
        try
        {
            await _agentIo.WaitAsync(_lifetime.Token).ConfigureAwait(true);
            try
            {
                if (_closing || !TrustedStage || _client is not { } active || !CurrentAgentIsRunning())
                {
                    await ApplyStateAsync(null).ConfigureAwait(true);
                    return;
                }
                if (canSend is not null && !canSend())
                    return;
                if (recordingDestinationPreparation && !CanStartRecordingDestinationPreparation)
                    return;
                // A settings press names its own serials, which the Agent checks; it does not wait for the next state. So does a press of
                // the result's hand adjustment, whose answer is read again in the same hold.
                if (!settings && !namesOwnSerial)
                    _sentAgainst = _state;
                if (recordingDestinationPreparation)
                {
                    _recordingDestinationPreparationRequested = true;
                    _waitingForRecordingDestinationPreparation = true;
                }
                if (capture)
                    _capturePressDiagnostic = "waiting for reply";
                var reply = await send(active, _lifetime.Token).ConfigureAwait(true);
                if (capture)
                    _capturePressDiagnostic = reply.Refusal is { } captureRefusal ? DescribeRefusal(captureRefusal) :
                        reply.Succeeded ? "request accepted" : "reply unavailable";
                if (reply.Refusal is { } refusal)
                {
                    // The sentence of the old-picture refusal is about the picture; a settings press that named an old panel is
                    // answered by reading the panel again, below.
                    // A press that an Agent without that part refuses (UnknownPress) is not a failure to tell the person about.
                    if (!(settings && refusal.Code == SeenSerialChangedCode) && refusal.ResultCode != silentResultCode)
                    {
                        _notice = RefusalNotice(refusal);
                        // A refused press of the position card is told in the card beside the button the person pressed (PositionPressNotice).
                        if (positionPress)
                            _positionPressNotice = _notice;
                    }
                    if (capture)
                        _waitingForCapture = false;
                    if (recordingDestinationPreparation)
                    {
                        _recordingDestinationPreparationRequested = false;
                        _waitingForRecordingDestinationPreparation = false;
                    }
                }
                // Whatever the Agent answered, the screen is drawn again from what it holds now.
                if (settings)
                    await ReadCameraSettingsAsync(active, _lifetime.Token).ConfigureAwait(true);
            }
            catch (Exception exception) when (exception is HardwareProtocolViolationException or HardwareCameraAgentServerIdentityException)
            {
                if (capture)
                    _capturePressDiagnostic = DescribeCommunicationFailure(exception);
                await StopAfterDistrustAsync(WpdLiveStageText.AlertDistrustedAgreement).ConfigureAwait(true);
            }
            finally
            {
                _agentIo.Release();
            }
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            // A later state read can settle an unanswered press. This surface never resends it.
            if (capture)
                _capturePressDiagnostic = DescribeCommunicationFailure(exception);
            await ApplyStateAsync(null).ConfigureAwait(true);
            // The press that prepares the recording destination is not offered again once it was sent (the screen keeps that it was
            // requested), so it does not ask for another press.
            _notice = recordingDestinationPreparation && _recordingDestinationPreparationRequested
                ? RecordingDestinationUnconfirmed : UnconfirmedOperation;
        }
        finally
        {
            // Presses may queue for the Agent lock together; the screen is busy until the last one has ended.
            if (--_sendsInFlight == 0)
                _busy = false;
            NotifyControls();
        }
    }

    // While the Agent makes the composite again, or the screen has not taken the version it made, a retake would put away the result
    // that its answer is about.
    private bool RetakeAllowed => !_busy && !_stepPump && CanRetake && !IsAdjustRemaking && !ShownVersionBehind;

    /// <summary>
    /// The result on the screen can be output (its choices offer it) and has not been: neither the output button nor the export button
    /// wrote this version. Putting such a result away, by the retake or by closing the window, is asked once (#451).
    /// </summary>
    internal bool HasUnoutputResult => _result is not null && ShowOutput && !_exportedToFolder && !_exportedByDialog;

    /// <summary>
    /// Asked by the window when it is closed. True when the window may go on closing: the result on the screen was output, there is none, or
    /// a person answered that it may be closed (once for a version: a close that did not finish and is tried again does not ask again).
    /// False when nothing is to be closed, because the person chose to go back or there is no screen that asks.
    /// </summary>
    internal bool ConfirmCloseWithResult()
    {
        // A capture that is under way is asked about first: the window is not closed over it without a person saying so. A close that was
        // answered with a yes is under way (the screen is closing), and a close that is tried again is not asked again.
        if (CloseDuringCapture is { } running && !AskOnce(running))
            return false;
        if (!HasUnoutputResult)
            return true;
        var asked = ShownKey;
        if (asked is not null && asked == _closeConfirmedVersion)
            return true;
        if (!AskOnce(CloseConfirmation))
            return false;
        _closeConfirmedVersion = asked;
        return true;
    }

    // The question for a capture that is under way, or null. The stage that sends the shutters (the live view is being stopped, the shutters
    // are sent, the photos are taken in) and a press of the capture button that the Agent has not yet reported both ask the first question;
    // the composite that is being made asks the second. Only a capture the screen knows of asks: a screen that has no state asks nothing.
    private WpdV3Confirm? CloseDuringCapture =>
        _closing || _closed ? null :
        _state?.Capture.Status is WpdV3CaptureStatus.Composing ? CloseDuringComposeConfirmation :
        _waitingForCapture || _state?.Capture.Status is WpdV3CaptureStatus.StoppingLive or WpdV3CaptureStatus.Capturing
            ? CloseDuringCaptureConfirmation : null;

    private async Task RetakeAsync()
    {
        if (!RetakeAllowed || _result is not { } shown)
            return;
        // A result that was not output is put away only after a person says so. Without the screen that asks, nothing is put away. The
        // asking window is modal and the state is read meanwhile, so what was checked above is checked again, for the same version of the
        // same result; when it is not the same any more nothing is put away and nothing is sent.
        if (HasUnoutputResult)
        {
            var asked = ShownKey;
            if (!AskOnce(RetakeConfirmation))
                return;
            if (!RetakeAllowed || _result is null || ShownKey != asked)
                return;
        }
        // The result is put away here, before anything is awaited: the screen does not wait for the Agent. Then the Agent is told once.
        // It alone decides whether Live View starts; the screen does not choose by the kind of the result.
        var runId = shown.RunId;
        // A result that an Agent that has ended made (or one that an earlier Agent made, when another has been started since) is put away
        // on the screen alone: the Agent that runs now never held it, and the one start that was kept for it went with that Agent.
        var madeByRunningAgent = !_agentEnded && _resultGeneration == _generation;
        ClearResult();
        NotifyControls();
        if (!madeByRunningAgent || _supportsResultDismiss == false || _client is not IWpdResultDismissClient)
            return;
        var press = new WpdV3DismissResultPress { RunId = runId };
        await SendAsync(async (client, token) =>
            {
                var reply = await ((IWpdResultDismissClient)client).DismissResultAsync(press, token).ConfigureAwait(true);
                if (reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress)
                    _supportsResultDismiss = false;
                else if (reply.Succeeded)
                    _supportsResultDismiss = true;
                return reply;
            },
            silentResultCode: WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress).ConfigureAwait(true);
        // An answer that did not come is told in the words of this button: what a person does next is to start Live View by hand.
        if (_notice == UnconfirmedOperation)
        {
            _notice = RetakeUnconfirmed;
            NotifyControls();
        }
    }

    // The result on the screen is put away, and the same run is not shown again.
    private void ClearResult()
    {
        _dismissedRunId = _result?.RunId;
        _result = null;
        _verifiedReview = null;
        _exportedToFolder = false;
        _exportedByDialog = false;
        _resultImage = null;
        _oneCameraImage = null;
        ClearSeamReview();
        ClearResultAdjust();
        ClearResultOriginals();
        _resultHoldRows = [];
        _notice = string.Empty;
        _showSettings = false;
        _settingsReturnWatch = false;
    }

    // The result's calibration button: with an Agent that has the calibration it goes to the page that holds the entrance, and the
    // result stays until the flow starts. With an Agent that does not, the screen keeps its old sentence.
    private void OpenCalibration()
    {
        if (_calibrationPage.IsSupported && ShowCalibrationPage is { } show)
        {
            show();
            return;
        }

        // The notice has two places (ShowNoticeInResult, ShowNoticeBelow): all of them are told, not the text alone.
        _notice = CalibrationText;
        NotifyControls();
    }

    // The flow and the result are one path, and the screen puts nothing away before the Agent does. While the flow is open the result that
    // was held is hidden and kept (ResultOnScreen), and a result that arrives is kept the same way. When the flow has ended and the state is
    // read, the screen follows the Agent's capture.result: the same run is shown again as it was (output button and all), another run takes
    // its place, and no run means nothing is shown (the Agent clears the result when a calibration shot is taken). The screen never decides
    // that a result comes back or does not; it only compares. While a press of the screen is under way (a save) this waits for the next state.
    private void ReconcileResultAfterCalibration()
    {
        if (_result is null)
        {
            _resultSpansFlow = false;
            return;
        }

        if (_calibrationPage.IsFlowOpen)
        {
            HoldResultThroughFlow();
            return;
        }

        if (!_resultSpansFlow || _state is null || _busy)
            return;
        _resultSpansFlow = false;
        if (_state.Capture.Result is { } held && held.RunId == _result.RunId)
        {
            // Only the Agent's rows are taken again (#449): a row such as the one that says the camera is held is the Agent's to add and to
            // drop while the flow is open, and the same result must not show a row that the Agent no longer says. The record, the images, the
            // choices and the version stay as they were shown. The checks that wait on a result compare its run and its version, not the
            // instance, and none of them is under way here (this runs at the start of applying a state, under the Agent lock).
            if (!held.Rows.SequenceEqual(_result.Rows))
                _result = _result with { Rows = held.Rows };
            return;
        }
        // The sentence that the flow left in the notice (a refused press) is not about this result and stays.
        var notice = _notice;
        ClearResult();
        _notice = notice;
    }

    // A result that is held while the flow is open stays hidden until the flow has ended and the Agent's state has been compared with it.
    // This is told by the flow's change and by a result that arrives, besides the comparison above.
    private void HoldResultThroughFlow()
    {
        if (_result is not null && _calibrationPage.IsFlowOpen)
            _resultSpansFlow = true;
    }

    // A flow that starts while the settings screen is shown takes its place beside the preparation screen. The settings screen is closed
    // the way its close button does it: not when the Agent's panel holds the screen, so nothing of the panel's work in progress is broken.
    private void OnCalibrationFlowStarted()
    {
        if (_showSettings)
            SetSettings(false);
    }

    private Task OnCalibrationProblemAsync(WpdCalibrationPressProblem problem, WpdV3Refusal? refusal)
    {
        switch (problem)
        {
            case WpdCalibrationPressProblem.Refused:
                // The reason of a refused press of the calibration is a line of the rows that the Agent gives after it. Only a refusal
                // that is not about the press itself has no such line and gets the screen's existing sentence.
                _notice = refusal is { } refused && refused.ResultCode != WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed
                    ? RefusalNotice(refused) : string.Empty;
                NotifyControls();
                return Task.CompletedTask;
            case WpdCalibrationPressProblem.AgreementBroken:
                return StopAfterDistrustAsync(WpdLiveStageText.AlertDistrustedAgreement);
            default:
                _notice = UnconfirmedOperation;
                NotifyControls();
                return Task.CompletedTask;
        }
    }

    private static string RefusalNotice(WpdV3Refusal refusal) =>
        refusal.Text ?? (refusal.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.PressIdTableFull
            ? WpdCompositeStageText.PressTableFull : OperationRefused);

    // One press adopts the result and writes it into the folder of the naming rule card, with the name the card shows. The adoption is kept
    // when the write stops; the press that follows only writes.
    private async Task OutputAsync()
    {
        if (!CanOutput || _verifiedReview is not { } displayed)
            return;
        _busy = true;
        NotifyControls();
        try
        {
            if (displayed.Record.State == "Pending")
            {
                try
                {
                    var accepted = await _reviews.AcceptAsync(displayed.Record, _lifetime.Token).ConfigureAwait(true);
                    // The screen may hold another version than the one this press was made on. Then nothing is put back and nothing
                    // is written: only the version shown at the press is ever written.
                    if (!ReferenceEquals(_verifiedReview, displayed))
                        return;
                    displayed = displayed with { Record = accepted };
                    _verifiedReview = displayed;
                }
                catch (Exception exception) when (exception is not OutOfMemoryException)
                {
                    _notice = ReviewNotAdoptedText;
                    return;
                }
            }

            _notice = await ExportToFolderAsync(displayed).ConfigureAwait(true);
        }
        finally
        {
            _busy = false;
            NotifyControls();
        }
    }

    private async Task<string> ExportToFolderAsync(WpdPairReview displayed)
    {
        var naming = ExportNaming;
        var reason = ExportNotWrittenText;
        if (naming.Folder is not { } folder)
            return reason + WpdExportNamingViewModel.FolderNotChosenText;
        var name = WpdExportNaming.NameOf(naming.Rule, naming.Now());
        if (WpdExportNamingViewModel.ProblemOf(name, folder) is { } problem)
            return reason + problem;
        string path;
        try
        {
            path = await _reviews.ExportToFolderAsync(displayed.Record, folder, name.FileName, _lifetime.Token).ConfigureAwait(true);
        }
        catch (WpdExportException exception)
        {
            return reason + WpdExportNamingViewModel.FailureText(exception.Failure, naming.Rule.Core);
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            return reason + SaveUnavailable;
        }

        // The mark goes with the version that was written, not with one the screen may have taken since.
        if (ReferenceEquals(_verifiedReview, displayed))
            _exportedToFolder = true;
        naming.AfterExport();
        FileSaved?.Invoke(path);
        // The first output into a removable drive or a network share after the start says so once (#458); it never stops the output.
        var warning = naming.TakeFirstOutputWarning();
        return warning.Length == 0 ? OutputDoneNotice(name.FileName) : OutputDoneNotice(name.FileName) + "\n" + warning;
    }

    private async Task ExportAsync()
    {
        if (!CanExport || _verifiedReview is not { } displayed || ChooseExportFile?.Invoke() is not { } destination ||
            !CanExport || !ReferenceEquals(_verifiedReview, displayed))
            return;
        // A file that is already there is never replaced, so nothing is written and the sentence says why (the choosing window does not ask).
        // The look runs off the window's thread and is given up after the preview limit (#458): the write itself never replaces a file.
        var taken = await ExportTargetTakenAsync(destination).ConfigureAwait(true);
        if (!CanExport || !ReferenceEquals(_verifiedReview, displayed))
            return;
        if (taken)
        {
            _notice = ExportNameTakenText;
            NotifyControls();
            return;
        }

        var written = await SaveAsync(token => _reviews.ExportAsync(displayed.Record, destination, token),
            "書き出しました", SaveUnavailable).ConfigureAwait(true);
        // The file may have been made between the check and the write: the write refuses to replace it, and the sentence is the same.
        if (!written && _notice == SaveUnavailable && await ExportTargetTakenAsync(destination).ConfigureAwait(true))
        {
            _notice = ExportNameTakenText;
            NotifyControls();
        }

        // #469: a file written through the dialog is a saved file too; it used to be left out of the session's list and count.
        if (written)
            FileSaved?.Invoke(destination);

        // The mark goes with the version that was written, not with one the screen may have taken since.
        if (written && ReferenceEquals(_verifiedReview, displayed))
        {
            _exportedByDialog = true;
            NotifyControls();
        }
    }

    private static Task<bool> ExportTargetTakenAsync(string destination) =>
        WpdExportLooks.AnswerWithinAsync(() => ExportTargetTaken(destination), WpdExportTimeouts.Preview, false);

    private static bool ExportTargetTaken(string destination)
    {
        try
        {
            return File.Exists(destination) || Directory.Exists(destination);
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException)
        {
            return false;
        }
    }

    // True when the file was written.
    private async Task<bool> SaveAsync(Func<CancellationToken, Task> save, string success, string failure)
    {
        _busy = true;
        NotifyControls();
        try
        {
            await save(_lifetime.Token).ConfigureAwait(true);
            _notice = success;
            return true;
        }
        catch (WpdExportException exception) when (exception.Failure == WpdExportFailure.OwnFolder)
        {
            // The file was chosen in one of the app's own folders: nothing was written, and the sentence says why.
            _notice = WpdExportNamingViewModel.OwnFolderExportText;
            return false;
        }
        catch (WpdExportException exception) when (exception.Failure == WpdExportFailure.DestinationFull)
        {
            // #469: the drive of the chosen file has no room left: nothing of that name was made, and the sentence says what to do.
            _notice = WpdExportNamingViewModel.DestinationFullSaveText;
            return false;
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            _notice = failure;
            return false;
        }
        finally
        {
            _busy = false;
            NotifyControls();
        }
    }

    private void SetSettings(bool show)
    {
        if (!show && _settingsPanel.HoldsScreen)
            return;
        _showSettings = show;
        _settingsReturnWatch = false;
        if (show && _recordingDestinationPreparation?.Status == WpdV3RecordingDestinationPreparationStatus.Idle)
            _recordingDestinationPreparation = null;
        NotifyControls();
    }

    // The settings panel sends nothing itself. Its press goes through the same lock and the same busy flag as every other press.
    private bool SettingsPressAllowed => !_closing && TrustedStage && _state is not null && _screenAllowsActions &&
        IsSettingsVisible && _sentAgainst is null && !RecordingDestinationPreparationActive && _client is IWpdCameraSettingsClient;

    bool IWpdCameraSettingsPanelHost.CanPress => !_busy && SettingsPressAllowed;

    Task IWpdCameraSettingsPanelHost.PressAsync(Func<WpdV3CameraSettingsPress?> make)
    {
        if (_busy || !SettingsPressAllowed)
            return Task.CompletedTask;
        WpdV3CameraSettingsPress? press = null;
        return SendAsync(
            async (client, token) =>
            {
                var sent = press!;
                // A panel that is opened again is a new panel: what was kept for the close of the one before it goes.
                if (sent.Action == WpdV3CameraSettingsAction.OpenPanel)
                    _settingsReturnWatch = false;
                var reply = await ((IWpdCameraSettingsClient)client).CameraSettingsAsync(sent, token).ConfigureAwait(true);
                // The close that the Agent took is kept once; a refused close changed nothing and keeps nothing. It is kept only when the last
                // state has every camera stopped: a camera that was already failed (or otherwise not stopped) when the panel closed is not a
                // start, and the panel's own sentence about Live View staying stopped is then read where it is, not left at once.
                if (sent.Action == WpdV3CameraSettingsAction.ClosePanel && reply.Succeeded && AllCamerasStoppedInLastState())
                    _settingsReturnWatch = true;
                return reply;
            },
            canSend: () => SettingsPressAllowed && (press = make()) is not null,
            settings: true);
    }

    internal void Close()
    {
        if (_closed)
            return;
        _closed = true;
        _focusRun?.Cancel();
        _calibrationPage.Close();
        _pollLifetime?.Cancel();
        _pollLifetime?.Dispose();
        _lifetime.Cancel();
        _lifetime.Dispose();
    }

    internal async Task<WpdAgentShutdownResult> ShutdownAsync()
    {
        _closing = true;
        _pollLifetime?.Cancel();
        NotifyControls();
        await _agentIo.WaitAsync().ConfigureAwait(true);
        try
        {
            await WaitForCameraSettingsAsync().ConfigureAwait(true);
            await ApplyStateAsync(null).ConfigureAwait(true);
            if (_host is null)
                return new WpdAgentShutdownResult(true, string.Empty);
            var result = await _host.ShutdownAsync().ConfigureAwait(true);
            return result.Completed ? result : CloseNotConfirmed();
        }
        finally
        {
            _agentIo.Release();
        }
    }

    /// <summary>
    /// The result of a close that could not be confirmed, with the screen's own sentence for the message window. The lifecycle's sentence
    /// is not used here: it is also the sentence of a start that is held back, and it says nothing of what the person can do on this screen.
    /// </summary>
    internal WpdAgentShutdownResult CloseNotConfirmed()
    {
        _closeNotConfirmed = true;
        NotifyControls();
        return new WpdAgentShutdownResult(false, CloseNotConfirmedText);
    }

    // A read or a write of the camera settings is the Agent's work and is not stopped from here. When the window is closed during one,
    // it is waited for (the Agent's own line stays on the screen), up to the longest it can take; the shutdown that follows asks the
    // Agent to stop, and an Agent that has not ended is not forced.
    private async Task WaitForCameraSettingsAsync()
    {
        if (!_settingsPanel.Busy || _client is not IWpdCameraSettingsClient settings)
            return;
        var deadline = _options.UtcNow() + CameraSettingsCloseWait;
        try
        {
            while (_settingsPanel.Busy && _options.UtcNow() < deadline)
            {
                await _delay(_options.ActivePollInterval, _lifetime.Token).ConfigureAwait(true);
                _settingsPanel.ApplyRead(await settings.ReadCameraSettingsAsync(_lifetime.Token).ConfigureAwait(true));
                NotifyControls();
            }
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            // The Agent could not be read any more: the shutdown below goes on and asks it to stop.
        }
    }

    private void NotifyControls()
    {
        // The card is changed only while the stage is idle: not during a capture or a save, and not after the window closed.
        ExportNaming.SetEditable(!_busy && !_waitingForCapture && !_closed);
        OnPropertyChanged(string.Empty);
        _focusAtFrames.NotifyCanExecuteChanged();
        _afOne.NotifyCanExecuteChanged();
        _capture.NotifyCanExecuteChanged();
        _oneCamera.NotifyCanExecuteChanged();
        _swapSides.NotifyCanExecuteChanged();
        _swapSidesByDrop.NotifyCanExecuteChanged();
        _turnCameraClockwise.NotifyCanExecuteChanged();
        _turnCameraCounterclockwise.NotifyCanExecuteChanged();
        _turnBothClockwise.NotifyCanExecuteChanged();
        _turnBothCounterclockwise.NotifyCanExecuteChanged();
        _adjustStep.NotifyCanExecuteChanged();
        _adjustReset.NotifyCanExecuteChanged();
        _adjustRemake.NotifyCanExecuteChanged();
        _adjustKeep.NotifyCanExecuteChanged();
        _joinedMove.NotifyCanExecuteChanged();
        ApplyOneCameraToPanes();
        ApplyRigLayoutToPanes();
        _retake.NotifyCanExecuteChanged();
        _recheckReview.NotifyCanExecuteChanged();
        _restartAgent.NotifyCanExecuteChanged();
        _openSeamReview.NotifyCanExecuteChanged();
        _output.NotifyCanExecuteChanged();
        NotifyResultOriginalsControls();
        _export.NotifyCanExecuteChanged();
        _release.NotifyCanExecuteChanged();
        _approve.NotifyCanExecuteChanged();
        _prepareRecordingDestination.NotifyCanExecuteChanged();
        _live.NotifyCanExecuteChanged();
        _step.NotifyCanExecuteChanged();
        _automatic.NotifyCanExecuteChanged();
        _autoAdjust.NotifyCanExecuteChanged();
        _calibration.NotifyCanExecuteChanged();
        _openCalibrationPage.NotifyCanExecuteChanged();
        _openSettings.NotifyCanExecuteChanged();
        _closeSettings.NotifyCanExecuteChanged();
        _settingsPanel.NotifyHostChanged();
        _calibrationPage.NotifyScreenChanged();
    }

    private ImageSource? TryDecode(byte[] jpeg)
    {
        try { return _decode(jpeg); }
        catch (Exception exception) when (exception is not OutOfMemoryException) { return null; }
    }

    private ImageSource? TryDecodeOriginal(byte[] jpeg)
    {
        try { return _decodeOriginal(jpeg); }
        catch (Exception exception) when (exception is not OutOfMemoryException) { return null; }
    }

    // A picture of the result that is opened from a file is opened off the screen's thread, so that the window keeps drawing and taking
    // input meanwhile. What comes back is frozen, so the screen's thread may use it at once. The size is the file's own: the composite is
    // never decoded smaller (the seam review and the crops of the result screen cut the same pixels). A decoder that a test supplies is
    // called on the screen's thread as it was, so that a test's picture is made as it was.
    internal static Task<ImageSource?> DecodeOffThreadAsync(byte[] jpeg, Func<byte[], ImageSource> decode) =>
        Task.Run<ImageSource?>(() =>
        {
            try { return decode(jpeg); }
            catch (Exception exception) when (exception is not OutOfMemoryException) { return null; }
        });

    private Task<ImageSource?> DecodeResultAsync(byte[] jpeg) =>
        _options.FrameDecoder is null ? DecodeOffThreadAsync(jpeg, DecodeJpeg) : Task.FromResult(TryDecode(jpeg));

    private Task<ImageSource?> DecodeOriginalAsync(byte[] jpeg) =>
        _options.FrameDecoder is null ? DecodeOffThreadAsync(jpeg, DecodeBoundedJpeg) : Task.FromResult(TryDecodeOriginal(jpeg));

    // The header is read first; only a file wider than the limit is decoded smaller, so a small picture is never enlarged and an original
    // is never expanded at full size for the screen. The same rule as the calibration page's pictures.
    internal static ImageSource DecodeBoundedJpeg(byte[] jpeg)
    {
        int width;
        using (var probe = new MemoryStream(jpeg, writable: false))
        {
            width = BitmapDecoder.Create(probe, BitmapCreateOptions.DelayCreation, BitmapCacheOption.None).Frames[0].PixelWidth;
        }

        using var stream = new MemoryStream(jpeg, writable: false);
        var image = new BitmapImage();
        image.BeginInit();
        image.CacheOption = BitmapCacheOption.OnLoad;
        image.StreamSource = stream;
        if (width > WpdCalibrationViewModel.MaximumDecodedWidth)
            image.DecodePixelWidth = WpdCalibrationViewModel.MaximumDecodedWidth;
        image.EndInit();
        image.Freeze();
        return image;
    }

    internal static ImageSource DecodeJpeg(byte[] jpeg)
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

    // A step pressed while the one before it is still being sent: its direction and size as they were at the press (#446), and the serial of
    // the answer that was on the screen at the press.
    private readonly record struct PendingStepClick(WpdV3StepDirection Direction, WpdV3StepSize Size, int Serial);
}
