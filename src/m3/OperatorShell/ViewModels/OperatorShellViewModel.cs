using System.Collections.ObjectModel;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Security.Cryptography;
using System.Windows;
using System.Windows.Input;
using System.Windows.Media.Imaging;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.DualCamera;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.Simulated;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

public sealed record CameraSettingRow(string Setting, string RequiredProfile, string CameraA, string CameraB);

/// <summary>保存したファイル1件の控え（保存時刻と実際の出力先）。表示専用。</summary>
public sealed record SavedFileViewModel(string Time, string Path)
{
    public string FileName => System.IO.Path.GetFileName(Path);
}

/// <summary>One completed AF execution (issue #31 focus panel): which camera it ran on, its
/// SIMULATED convergence result, when it ran, and the target reticle position used as the AF
/// area — the fields the panel needs to show "合焦OK/NG・実行時刻・使用した□位置" per
/// docs/OPERATOR_UI_SPEC.md's フォーカス操作 section.</summary>
public sealed record FocusExecutionResult(
    string CameraAlias,
    bool Success,
    DateTimeOffset ExecutedAt,
    double TargetX,
    double TargetY);

public sealed class OperatorShellViewModel : ObservableObject
{
    public const string SimulationBanner = "模擬動作（実機未接続）";
    public const string HardwareDualPendingBanner = "実機2台 / 機体照合の提供元が未接続 / 撮影禁止";
    public const string WpdLiveOnlyBanner = "実機2台 / ライブ表示のみ / 撮影はまだできません";
    internal const string WpdLiveOnlyStartMessage =
        "2 台のカメラのライブ表示ができます。同意のあと［ライブ開始］を押してください。撮影はまだできません。";
    internal const string WpdLiveOnlyConsentedMessage =
        "排他使用へ同意しました。［ライブ開始］を押すと、2 台のカメラのライブ表示が始まります。撮影はまだできません。";
    internal const string WpdCaptureNotYetReason = "撮影はまだできません。いま使えるのはライブ表示だけです。";
    internal const string WpdLiveOnlyStateText = "ライブ表示のみ";
    internal const string WpdAwaitingConsentStateText = "同意待ち";
    internal const string WpdProfileText = "設置の条件は使っていません（ライブ表示のみ）";
    internal const string WpdCameraCheckText = "カメラの確かめ: ライブ開始の時に、登録済みの 2 台かを確かめます";
    // What the live-only screen says in the places that show values of the other routes. None of these claims a
    // check that was not made, and none of them uses a word of the other routes' internal vocabulary.
    internal const string WpdCameraRowText = "撮影の準備（設定・カード）は、まだ確かめていません";
    internal const string WpdSetupStatusText = "設置の判定は、まだしていません";
    internal const string WpdCorrectionText = "自動補正は行いません";
    internal const string WpdPhysicalAdjustmentText = "位置合わせは、この画面ではまだ使えません";
    internal const string WpdBlockerText = "撮影はまだできません（いまはライブ表示のみ）";
    internal const string WpdCautionText = "ピントは、この画面では判定しません";
    internal const string WpdInfoText = "ライブ表示は確認用です。2 台の映像は撮った時刻が違います。";
    internal const string WpdOperatingModeText =
        "この画面はライブ表示だけです。撮影・ピント・設置の判定は、まだ使えません。";
    internal const string WpdCameraSelectionLabel = "ライブ表示（2 台同時）";
    internal const string WpdOutputDirectoryLabel = "保存";
    internal const string WpdOutputDirectoryText = "ライブ表示のみのため、保存はしません";
    internal const string WpdCaptureButtonText = "撮影（まだできません）";
    internal const string WpdFocusUnavailableText = "ピント合わせは、この画面ではまだ使えません。";
    internal const string WpdFocusTargetText = "なし";
    internal const string WpdSafetyAckPendingText = "未同意 — 同意のあとライブ表示ができます";
    internal const string WpdRecheckMessage =
        "この画面では、カメラの再検査はしません。カメラの確かめは、ライブ開始の時に行います。";
    internal const string WpdStatusBarText = "ライブ表示のみ（撮影・原画像・合成は、まだありません）";
    internal const string WpdFooterText = "撮影の設定（画像サイズ・画質）は、まだ確かめていません";
    internal const string WpdHistoryUnavailableText = "この画面では、まだ使えません。";
    internal const string WpdRecordsUnreadableText = "前の撮影の記録を読めませんでした（ライブ表示は使えます）";
    internal static string BuildWpdRecordsText(int acceptedCount, int pendingCount) =>
        $"前の撮影の記録: 採用した結果 {acceptedCount} 件・未確認の結果 {pendingCount} 件";
    public const string HardwareDualCaptureRecoveryOnlyBanner =
        "実機2台 / 撮影・原画像保存のみ / 合成保留 / A0品質未承認";
    private const string SingleModeLabel = "1台構成";
    private const string DualModeLabel = "2台構成";
    private const string StageModeCameraALive = "CAM-A live";
    private const string StageModeCameraBLive = "CAM-B live";
    private const string StageModeCompositePreview = "合成プレビュー";
    private const string StageProcessingPlaceholderMessage = "ライブ表示は停止中（撮影を実行しています）";
    private const string StagePreviewNoteMessage = "確認用の表示のみ・原画像／合成には使いません";
    private const string LoupeZoom100 = "100%";
    private const string LoupeZoom200 = "200%";
    private const string LoupeUnavailableText = "フレーム未取得";
    private const int DefaultGridDivision = 3;
    private const int MinGridDivision = 1;
    private const int MaxGridDivision = 24;
    private const int NoticeVisibleMilliseconds = 3200;
    private const int ResetArmedMilliseconds = 3000;
    private const int MaxSavedFileRows = 6;

    /// <summary>ポインタ移動の再通知を間引く閾値。1px未満の揺れでクロップを作り直さない。</summary>
    private const double PointerEpsilon = 0.0005;

    /// <summary>Scale applied to a drag delta captured inside the loupe, relative to the same
    /// delta captured on the stage — the issue #30 "細かい移動" contract (loupe drags move the
    /// target 1/4 as far as an equivalent stage drag, for fine positioning once roughly placed).</summary>
    public const double TargetFineDragScale = 0.25;

    /// <summary>Fraction of the source frame's smaller dimension the loupe crops at 100% zoom;
    /// halved again at 200% so "zoom in" means "crop a smaller region and stretch it to fill
    /// the same display area", not an additional transform on top of the crop.</summary>
    private const double LoupeBaseCropFraction = 0.32;

    /// <summary>Blur radius (see <see cref="SimulatedLiveViewFrame.BlurRadius"/>) at or below
    /// which SIMULATED AF execution reports 合焦OK. Always 0 outside
    /// <see cref="SimulatedFramePattern.BlurToFocusTransition"/>, so AF only has a chance to
    /// report NG while that pattern is selected and mid-ramp.</summary>
    private const double SharpBlurRadiusThreshold = 1.0;

    private const double MfCoarseStep = 10.0;
    private const double MfFineStep = 2.0;
    private const double MinFocusPositionValue = 0.0;
    private const double MaxFocusPositionValue = 100.0;
    private const double DefaultFocusPositionValue = 50.0;

    private readonly ISimulatedTransactionService _transactionService;
    private readonly IDualCameraProductFlow? _dualCameraFlow;
    private readonly Func<DualCameraCaptureRequest>? _hardwareDualRequestProvider;
    private readonly IHardwareDualCaptureRecoveryOnlyWorkflow? _captureRecoveryOnlyWorkflow;
    private readonly CaptureRecoveryOnlyFiveRunCoordinator? _captureRecoveryOnlyFiveRunCoordinator;
    // Set when the five-pair series wrote its aggregate evidence; tells the reason line below the
    // main button whether there is an evidence to look at after the series has started.
    private bool _captureRecoveryOnlyFiveRunEvidenceSaved;
    private readonly IOperatorReviewStore? _operatorReviewStore;
    private readonly ISimulatedLiveViewFramePump? _liveViewFramePump;
    private readonly ISimulatedLiveViewFrameSource? _liveViewFrameSource;
    private readonly SynchronizationContext? _synchronizationContext = SynchronizationContext.Current;
    private readonly AsyncRelayCommand _captureCommand;
    private readonly AsyncRelayCommand _captureWithAutoFocusCommand;
    private readonly AsyncRelayCommand _diagnosticCommand;
    private readonly AsyncRelayCommand _prepareNewCaptureCommand;
    private readonly AsyncRelayCommand _acceptReviewCommand;
    private readonly RelayCommand _acceptSafetyCommand;
    private readonly RelayCommand _declineSafetyCommand;
    private readonly RelayCommand _toggleLiveViewCommand;
    private readonly AsyncRelayCommand _exportCommand;
    private readonly AsyncRelayCommand _exportCaptureRecoveryOnlyOriginalsCommand;
    private readonly AsyncRelayCommand _restitchCommand;
    private readonly RelayCommand _showDashboardCommand;
    private readonly RelayCommand _showSetupCommand;
    private readonly RelayCommand _showCameraSettingsCommand;
    private readonly RelayCommand _showDiagnosticsCommand;
    private readonly AsyncRelayCommand _autoFocusCommand;
    private readonly RelayCommand _mfCoarseBackwardCommand;
    private readonly RelayCommand _mfCoarseForwardCommand;
    private readonly RelayCommand _mfFineBackwardCommand;
    private readonly RelayCommand _mfFineForwardCommand;
    private readonly RelayCommand _togglePeakingCommand;
    private readonly RelayCommand _switchLiveCameraToTargetDomainCommand;
    private readonly RelayCommand _showConsentCommand;
    private readonly RelayCommand _showBindingDemoCommand;
    private readonly RelayCommand _gridPreset3Command;
    private readonly RelayCommand _gridPreset4Command;
    private readonly RelayCommand _gridPreset5Command;
    private readonly RelayCommand _resetViewCommand;

    private CancellationToken _lifetimeToken;
    private bool _isBusy;
    // InitializeAsync が起動時のdurable journal読取に失敗したら true のまま保持する。
    // HardwareSingleCameraViewModel._stateLoadFailed と同型のラッチ（issue #142/PR #152
    // レビュー指摘）: _transactionService.InitializeAsync を一度も正常に読めていない以上、
    // PrepareNewCapture で見た目だけ Ready に戻すのはfail-closed原則に反するため、
    // 再起動して読取が成功するまでブロックし続ける（この場で再試行はしない）。
    private bool _initializationFailed;
    private bool _safetyAcknowledged;
    private bool _consentOverlayDismissed;
    private bool _physicalShutterAckAccepted;
    private bool _exclusiveUseAckAccepted;
    private bool _captureRecoveryOnlyOperatorApproved;
    private int _gridColumns = DefaultGridDivision;
    private int _gridRows = DefaultGridDivision;
    private string _noticeText = string.Empty;
    private string _noticeKind = "ok";
    private int _noticeGeneration;
    private bool _isResetArmed;
    private int _resetArmGeneration;
    private Guid? _lastNotifiedExportJobId;
    private bool _isPointerOverStage;
    private double _pointerX = 0.5;
    private double _pointerY = 0.5;
    private bool _isLiveViewActive;
    private string _selectedOperatingMode = DualModeLabel;
    private string _selectedCamera = "CAM-A";
    private string _selectedReadinessDemo = "自動補正範囲内";
    private string _selectedDiagnosticScenario = "正常完了";
    private string _selectedPage = "Dashboard";
    private string _selectedStageMode = StageModeCompositePreview;
    private string _selectedSimulatedFramePattern = SimulatedFramePatternCatalog.DefaultLabel;
    /// <summary>Normalized (0..1) position of the single shared target reticle, common to the
    /// stage and the loupe (issue #30). Defaults to the stage center.</summary>
    private double _targetX = 0.5;
    private double _targetY = 0.5;
    private string _selectedLoupeZoom = LoupeZoom100;
    private string _selectedReviewImage = "合成結果";
    private int _currentLiveViewFrameGeneration;
    /// <summary>Timestamps of canonical captured originals (persisted by a completed
    /// capture). Consulted by <see cref="StageCompositeFreshnessText"/> alongside
    /// <see cref="_lastLiveFrameTimestamps"/> — the more recent of the two wins.</summary>
    private readonly Dictionary<string, DateTimeOffset> _lastCapturedOriginalTimestamps = new(StringComparer.Ordinal);
    /// <summary>Timestamps of the last SIMULATED live view frame rendered per alias (not a
    /// capture) — separate from <see cref="_lastCapturedOriginalTimestamps"/> because the two
    /// have different real-world meaning even though both can drive the same freshness badge.</summary>
    private readonly Dictionary<string, DateTimeOffset> _lastLiveFrameTimestamps = new(StringComparer.Ordinal);
    private readonly Dictionary<string, SimulatedLiveViewFrame> _lastLiveFrames = new(StringComparer.Ordinal);
    // Review uses only canonical files produced by the capture/stitch pipeline. Live View
    // frames are intentionally not placed here: a preview must never be presented as an original.
    private readonly Dictionary<string, string> _reviewImagePaths = new(StringComparer.Ordinal);
    private readonly Dictionary<string, string> _reviewOriginalHashes = new(StringComparer.Ordinal);
    /// <summary>Blur radius of the last live-ticked frame per alias (issue #31), read by AF
    /// execution to decide 合焦OK/NG. Populated alongside <see cref="_lastLiveFrames"/> in
    /// <see cref="ApplySimulatedFrameTick"/>; never populated for a non-live/frozen alias.</summary>
    private readonly Dictionary<string, double> _lastLiveFrameBlurRadius = new(StringComparer.Ordinal);
    /// <summary>Per-camera "focus fixed" state (issue #31's A:固定済/B:未固定 chips). Starts
    /// unfixed for both cameras; a successful AF execution fixes the camera it ran on, and any
    /// manual MF step un-fixes it again (a manual nudge invalidates the AF-then-fixed
    /// assumption). Read by <see cref="RebuildReadiness"/> to add a Caution notice — never a
    /// Blocker, per the "撮影のハードゲートにしない" requirement.</summary>
    private readonly Dictionary<string, bool> _focusFixed = new(StringComparer.Ordinal) { ["CAM-A"] = false, ["CAM-B"] = false };
    /// <summary>Per-camera MF position (issue #31), a relative dimensionless 0..100 value —
    /// never an absolute SDK focus position, per the "フォーカス位置の絶対値スライダーは提供
    /// しない" contract in docs/OPERATOR_UI_SPEC.md.</summary>
    private readonly Dictionary<string, double> _focusPositionValues = new(StringComparer.Ordinal);
    private bool _isAutoFocusRunning;
    /// <summary>True only while the issue #33 "撮影+AF" pre-capture AF gate is running (the
    /// stage between the button press and the point where the unchanged existing capture flow
    /// — <see cref="RunCaptureAsync"/> / <see cref="RunFormalDualCameraCaptureAsync"/> — is
    /// invoked). Folded into <see cref="CanCapture"/> so the primary capture button and this
    /// command cannot both run at once, mirroring the standard operation order's "直ちに...全
    /// 競合操作をロック" intent for the small window before <see cref="IsBusy"/> itself would
    /// otherwise be set by the downstream flow.</summary>
    private bool _isPreCaptureAutoFocusRunning;
    /// <summary>GitHub Issue #254: 主ボタン（<see cref="RunCaptureAsync"/>）を受け付けてから、Agent との
    /// 往復（機体照合の再確認・撮影処理への引継ぎ）を待つ間も含めて撮影処理が終わるまで立つラッチ。
    /// <see cref="IsBusy"/> は撮影・回収の本体が始まってからしか立たないため、その前の待ちの間に
    /// 実行承認を外されたり、同じ主ボタンを重ねて押されたりしないよう、最初の await より前に同期で立てる。
    /// <see cref="CanCapture"/> と実行承認チェックボックスの変更可否に畳み込む。</summary>
    private bool _isCaptureStarting;
    private bool _isPeakingEnabled;
    /// <summary>Issue #32 設置ガイドオーバーレイ toggle state. See the "Alignment guide overlays
    /// and tilt reading" region below for the derived visibility/text properties.</summary>
    private bool _isGridOverlayEnabled;
    private bool _isTombOverlayEnabled;
    private bool _isOverlapBandOverlayEnabled = true;
    private bool _isSafeMarginOverlayEnabled;
    /// <summary>issue #34 表示(V)メニューの「傾き読み値の表示切替」トグル。傾き常駐行は#32で
    /// 追加済みの既存表示のため、既定値はON（<see cref="IsOverlapBandOverlayEnabled"/>と同じ
    /// 理由で、新規トグルが既存表示を黙って隠さないようにする）。</summary>
    private bool _isTiltReadingVisible = true;
    private string _tiltToleranceInputText = string.Empty;
    private double? _tiltToleranceDegrees;
    private FocusExecutionResult? _lastFocusResult;
    private OperatorUiState _uiState = OperatorUiState.AwaitingSafetyAck;
    private string _statusMessage = "起動時の安全確認を行ってください。この画面は実機へ接続しません。";
    private string _technicalDetail = "error code: なし / log: ローカルsimulated journal";
    private string _lastTransactionId = "未実行";
    private string _captureResult = "未実行";
    private string _stitchResult = "未実行";
    private string _exportResult = "未実行";
    private string _retainedOriginals = "なし";
    private string _lastStitchJobId = "未実行";
    private string _lastExportPath = "未実行";
    private string _captureRecoveryOnlyTransactionDirectory = string.Empty;
    private string _fixedLocalExportDirectory = string.Empty;
    // GitHub Issue #226: CaptureRecoveryOnlyの保存先は、通常フロー(_fixedLocalExportDirectory)
    // とは別管理にする。通常フローの保存先は合成結果の出力先であり、CaptureRecoveryOnlyは
    // 合成を行わず検証済み原画像だけをbyte-identicalで追加コピーする——意味が異なる操作に
    // 同じ状態を使うと「どちらのための保存先か」が画面上で混ざる。
    private string _captureRecoveryOnlyExportDirectory = string.Empty;
    private string _captureRecoveryOnlyExportResult = CaptureRecoveryOnlyExportNotSavedText;
    private string _captureRecoveryOnlyExportFolderError = string.Empty;
    private string _captureRecoveryOnlyExportedFilesText = string.Empty;
    private bool _isExportingCaptureRecoveryOnlyOriginals;
    // GitHub Issue #226: what the export may use, fixed once per terminal outcome. The transaction
    // ID is the typed Guid from the workflow result (not the display string LastTransactionId),
    // and the export derives the transaction directory again from the workflow's own root.
    private CaptureRecoveryOnlyExportSource? _captureRecoveryOnlyExportSource;
    private bool _cameraInspectionRequired;
    private int _transactionStartCount;
    private CaptureOutcome? _captureOutcome;
    private StitchOutcome? _stitchOutcome;
    private ExportOutcome? _exportOutcome;
    private OperatorReviewRecord? _currentReviewRecord;
    // A failed Accepted save is externally ambiguous: FileOperatorReviewStore may have
    // published it before reporting an I/O failure. Keep the exact first candidate so a
    // later explicit operator retry is an idempotent replay, never a second acceptance.
    private OperatorReviewRecord? _acceptedReviewCandidate;
    private IReadOnlyList<OperatorReviewRecord> _recoveredPendingReviews = [];
    private string _reviewStatusText = "確認対象はありません";
    private ReadinessSnapshot _readiness = null!;
    private OperatorActionAvailability _availability = null!;

    public OperatorShellViewModel(ISimulatedTransactionService transactionService)
        : this(transactionService, null)
    {
    }

    public OperatorShellViewModel(
        ISimulatedTransactionService transactionService,
        IDualCameraProductFlow? dualCameraFlow,
        Func<DualCameraCaptureRequest>? hardwareDualRequestProvider = null,
        ISimulatedLiveViewFramePump? liveViewFramePump = null,
        ISimulatedLiveViewFrameSource? liveViewFrameSource = null,
        IHardwareCameraAgentTransport? dualBindingTransport = null,
        IHardwareDualCaptureRecoveryOnlyWorkflow? captureRecoveryOnlyWorkflow = null,
        CaptureRecoveryOnlyFiveRunCoordinator? captureRecoveryOnlyFiveRunCoordinator = null,
        IOperatorReviewStore? operatorReviewStore = null,
        DualLiveStageOptions? dualLiveStageOptions = null,
        WpdLiveStageViewModel? wpdLiveStage = null,
        WpdCompositeStageViewModel? wpdCompositeStage = null,
        WpdCaptureStageViewModel? wpdCaptureStage = null)
    {
        _transactionService = transactionService ?? throw new ArgumentNullException(nameof(transactionService));
        if (wpdLiveStage is not null && wpdCompositeStage is not null)
        {
            throw new ArgumentException("The WPD route has one stage: the stage 1 one or the joined video one.", nameof(wpdCompositeStage));
        }
        if (wpdCaptureStage is not null && (wpdLiveStage is not null || wpdCompositeStage is not null))
            throw new ArgumentException("The WPD route shows only one stage.", nameof(wpdCaptureStage));

        WpdLiveStage = wpdLiveStage;
        WpdCompositeStage = wpdCompositeStage;
        WpdCaptureStage = wpdCaptureStage;
        if (wpdCaptureStage is not null)
        {
            wpdCaptureStage.PropertyChanged += (_, _) =>
            {
                OnPropertyChanged(nameof(OverallStateText));
                OnPropertyChanged(nameof(CaptureAvailabilityText));
                OnPropertyChanged(nameof(ReadyStatusChipText));
                OnPropertyChanged(nameof(BlockerText));
                OnPropertyChanged(nameof(CalibrationChipText));
                OnPropertyChanged(nameof(HasCalibrationChip));
                OnPropertyChanged(nameof(IsCalibrationEntranceAvailable));
                OnPropertyChanged(nameof(IsCalibrationPlaceholderVisible));
                // The save into this PC's folder waits while the Agent makes the composite again (#456).
                OnPropertyChanged(nameof(CanExport));
                // Wired before the command is made; the stage raises it only later.
                _exportCommand?.NotifyCanExecuteChanged();
            };
            // The flow works in the action zone of the dashboard, so the screen goes there when a read says the flow has started.
            wpdCaptureStage.Calibration.FlowStarted += ShowDashboardWhenCalibrationFlowStarts;
            // The result's calibration button goes to the page that holds the entrance of the calibration.
            wpdCaptureStage.ShowCalibrationPage = ShowCalibrationEntrance;
            wpdCaptureStage.CanShowCalibrationPage = () => CanOpenMaintenance;
            // A file that the output button wrote goes into the list of saved files, as the other saves do.
            wpdCaptureStage.FileSaved = RecordSavedFile;
        }
        if (wpdCompositeStage is not null)
        {
            // What the joined video says is shown in the places of the integration slots, and the one decision for the
            // hand steps (made where a press is made) replaces the placeholder's.
            wpdCompositeStage.JoinedViewChanged += (_, _) =>
                LiveCompositeControls.ApplyJoined(wpdCompositeStage.Status, wpdCompositeStage.Table, wpdCompositeStage.PositionStep);
        }

        _dualCameraFlow = dualCameraFlow;
        _hardwareDualRequestProvider = hardwareDualRequestProvider;
        _captureRecoveryOnlyWorkflow = captureRecoveryOnlyWorkflow;
        _captureRecoveryOnlyFiveRunCoordinator = captureRecoveryOnlyFiveRunCoordinator;
        _operatorReviewStore = operatorReviewStore;
        if (captureRecoveryOnlyFiveRunCoordinator is not null && captureRecoveryOnlyWorkflow is null)
            throw new ArgumentException("The five-run coordinator requires CaptureRecoveryOnly mode.", nameof(captureRecoveryOnlyFiveRunCoordinator));
        var isHardwareDual = IsHardwareDualEnvironment;
        _liveViewFramePump = isHardwareDual ? null : liveViewFramePump;
        _liveViewFrameSource = isHardwareDual ? null : liveViewFrameSource;
        if (_dualCameraFlow is not null)
        {
            _dualCameraFlow.StateChanged += OnDualCameraStateChanged;
            _dualCameraFlow.IdentityChanged += OnDualCameraIdentityChanged;
        }
        if (_liveViewFramePump is not null)
        {
            _liveViewFramePump.Tick += OnSimulatedFrameTick;
        }
        ProgressSteps =
        [
            new("liveview", "ライブ表示停止"),
            new("capture-a", "CAM-A撮影"),
            new("persist-a", "CAM-A原画像の確認"),
            new("capture-b", "CAM-B撮影"),
            new("persist-b", "CAM-B原画像の確認"),
            new("stitch", "合成"),
            new("review", "結果確認"),
            new("export", "保存"),
        ];

        // 機体照合（Dual session binding・ADR-0025）。HardwareDual では binding が Ready に
        // なるまで撮影を開始できない。production composition は、同じ子AgentのPIDに束縛した
        // transport を明示注入する。注入されないHardwareDualは固定パイプ名へは接続せず、
        // NoLauncherProcessIdで必ずfail-closedにするため、模擬bindingを実機合格にはしない。
        if (isHardwareDual)
        {
            _statusMessage = IsWpdRoute
                ? WpdLiveOnlyStartMessage
                : captureRecoveryOnlyWorkflow is null
                ? "実機2台モードです。機体照合が完了するまで撮影は禁止です。"
                : "実機2台の撮影・回収専用モードです。安全確認と機体照合が完了するまで撮影は禁止です。";
            _technicalDetail = "execution=HardwareDual / capture=not-started / automatic retry count: 0";
        }
        IHardwareCameraAgentTransport bindingTransport = dualBindingTransport ?? (isHardwareDual
            ? new NamedPipeHardwareCameraAgentTransport(
                DualBindingCameraAgentProtocol.DefaultPipeName,
                NamedPipeServerIdentity.NoLauncherProcessId)
            : new SimulatedDualBindingAgentTransport(new SimulatedDualBindingAgent()));
        var bindingSession = new DualBindingSessionClient(bindingTransport);
        DualBinding = new DualBindingViewModel(bindingSession, isRequired: isHardwareDual);
        DualBinding.PropertyChanged += OnDualBindingChanged;

        // 二台のライブ表示（Issue #291）。機体照合と同じセッションを共有し、同じ transport で
        // 同じ子Agentへ送る。Agent の起動時刻が読めない transport では、撮影できる残り時間が
        // 分からないので切り替えを出さない（残り時間を捏造しない）。
        var liveStageOptions = dualLiveStageOptions ?? new DualLiveStageOptions();
        if (liveStageOptions.AgentStartTimeUtc is null && bindingTransport is IHardwareCameraAgentStartTimeSource startTimeSource)
        {
            liveStageOptions = liveStageOptions with { AgentStartTimeUtc = () => startTimeSource.CurrentProcessStartTimeUtc };
        }

        DualLiveStage = new DualLiveStageViewModel(
            new DualBoundLiveViewClient(bindingSession),
            DualBinding,
            () => IsDualLiveStageCaptureActive,
            liveStageOptions);
        DualLiveStage.NoticeRaised += text => Notify(text, true);
        LiveCompositeControls.SetCameraAliases(CameraAliases);
        DualBinding.BeforeShutdownCancelAsync = DualLiveStage.StopForShutdownAsync;
        _showBindingDemoCommand = new RelayCommand(
            () => DualBinding.IsRequired = true,
            () => !DualBinding.IsRequired && !IsBusy);

        // 同意は2項目の両方にチェックが入るまで押せない。読まずに流す操作を防ぐため。
        _acceptSafetyCommand = new RelayCommand(
            AcceptSafety,
            () => !SafetyAcknowledged && !IsBusy && IsPhysicalShutterAckAccepted && IsExclusiveUseAckAccepted);
        _declineSafetyCommand = new RelayCommand(DeclineSafety, () => !SafetyAcknowledged && !IsBusy);
        _showConsentCommand = new RelayCommand(ShowConsent, () => !SafetyAcknowledged && !IsBusy);
        _gridPreset3Command = new RelayCommand(() => ApplyGridPreset(3), () => CanUseSimulationStageControls);
        _gridPreset4Command = new RelayCommand(() => ApplyGridPreset(4), () => CanUseSimulationStageControls);
        _gridPreset5Command = new RelayCommand(() => ApplyGridPreset(5), () => CanUseSimulationStageControls);
        _resetViewCommand = new RelayCommand(RequestResetView, () => CanUseSimulationStageControls);
        _captureCommand = new AsyncRelayCommand(() => RunCaptureAsync("正常完了"), () => CanCapture, ShowUnexpectedFailure);
        _captureWithAutoFocusCommand = new AsyncRelayCommand(() => RunCaptureWithAutoFocusAsync("正常完了"), () => CanCaptureWithAutoFocus, ShowUnexpectedFailure);
        _diagnosticCommand = new AsyncRelayCommand(() => RunCaptureAsync(SelectedDiagnosticScenario), () => CanCapture, ShowUnexpectedFailure);
        _prepareNewCaptureCommand = new AsyncRelayCommand(PrepareNewCaptureAsync, () => CanPrepareNewCapture, ShowUnexpectedFailure);
        _acceptReviewCommand = new AsyncRelayCommand(AcceptReviewAsync, () => CanAcceptReview, ShowUnexpectedFailure);
        _toggleLiveViewCommand = new RelayCommand(ToggleLiveView, () => CanUseLiveView);
        _exportCommand = new AsyncRelayCommand(ExportAsync, () => CanExport, ShowUnexpectedFailure);
        _exportCaptureRecoveryOnlyOriginalsCommand = new AsyncRelayCommand(
            ExportCaptureRecoveryOnlyOriginalsAsync, () => CanExportCaptureRecoveryOnlyOriginals, ShowUnexpectedFailure);
        _restitchCommand = new AsyncRelayCommand(RestitchAsync, () => CanRestitch, ShowUnexpectedFailure);
        _showDashboardCommand = new RelayCommand(() => SelectedPage = "Dashboard", () => CanOpenMaintenance);
        _showSetupCommand = new RelayCommand(() => SelectedPage = "Setup", () => CanOpenMaintenance);
        _showCameraSettingsCommand = new RelayCommand(() => SelectedPage = "CameraSettings", () => CanOpenMaintenance);
        _showDiagnosticsCommand = new RelayCommand(() => SelectedPage = "Diagnostics", () => CanOpenMaintenance);
        _autoFocusCommand = new AsyncRelayCommand(ExecuteAutoFocusAsync, () => CanExecuteAutoFocus, ShowUnexpectedFailure);
        _mfCoarseBackwardCommand = new RelayCommand(() => StepFocus(-MfCoarseStep), () => CanUseFocusPanel);
        _mfCoarseForwardCommand = new RelayCommand(() => StepFocus(MfCoarseStep), () => CanUseFocusPanel);
        _mfFineBackwardCommand = new RelayCommand(() => StepFocus(-MfFineStep), () => CanUseFocusPanel);
        _mfFineForwardCommand = new RelayCommand(() => StepFocus(MfFineStep), () => CanUseFocusPanel);
        _togglePeakingCommand = new RelayCommand(() => IsPeakingEnabled = !IsPeakingEnabled, () => IsFocusPanelAvailable);
        _switchLiveCameraToTargetDomainCommand = new RelayCommand(SwitchLiveCameraToTargetDomain, () => CanSwitchLiveCameraToTargetDomain);
        RebuildReadiness();
        ResetProgress();
    }

    public bool IsHardwareDualEnvironment =>
        _dualCameraFlow?.ExecutionEnvironment == DualCameraExecutionEnvironment.HardwareDual;

    /// <summary>True on the WPD route (live display only). The route is chosen once when the window is built and
    /// never changes. Every branch keyed on it only narrows what can be pressed or shown, never widens it.</summary>
    internal bool IsWpdRoute => WpdLiveStage is not null || WpdCompositeStage is not null || WpdCaptureStage is not null;

    /// <summary>The camera assignment overlay belongs to the SDK route. The WPD route has no assignment step: the
    /// camera agent checks the registered cameras each time the live view starts. The gate itself
    /// (<see cref="DualBindingViewModel.IsRequired"/>) stays set, so hiding the overlay opens nothing.</summary>
    public bool IsDualBindingOverlayVisible => DualBinding.IsOverlayVisible && !IsWpdRoute;

    /// <summary>The menu entry that shows the assignment screen is offered on the SDK route only.</summary>
    public bool IsBindingMenuVisible => !IsWpdRoute;

    /// <summary>The capture record part of the bottom band (transaction id, originals, stitch) belongs to the routes
    /// that capture. The live-only route shows one plain line instead.</summary>
    public bool IsStatusBarCaptureRecordVisible => !IsWpdRoute;
    public string StatusBarLiveOnlyText => IsWpdCaptureStageVisible ? WpdCompositeStageText.PermanentNote : WpdStatusBarText;

    public string BlockerLabel => IsWpdRoute ? "止める要因" : "Blocker";
    public string CautionLabel => IsWpdRoute ? "注意" : "Caution";
    public string InfoLabel => IsWpdRoute ? "お知らせ" : "Info";
    public bool IsNoAutoRetryNoteVisible => !IsWpdRoute;

    /// <summary>The setup judgement badge is drawn in the accent colours on the routes that judge the setup. The
    /// live-only route does not judge it, so its badge is drawn plainly and cannot be read as a pass.</summary>
    public bool IsSetupStatusEmphasized => !IsWpdRoute;
    public string CameraSpecFooterText => IsWpdCaptureStageVisible
        ? "撮影の設定は「設置・校正」で確認できます"
        : IsWpdRoute
        ? WpdFooterText
        : "CAM-A / CAM-B: Nikon D810 ／ 7360×4912 ／ JPEG Fine L";

    public string HistoricalReviewMenuAutomationName => IsWpdRoute
        ? "未採用の履歴 " + WpdHistoryUnavailableText
        : "未採用の履歴 詳細確認と明示採用 ライブ表示と機体照合の開始前に利用";
    public string SavedConditionsMenuToolTip => IsWpdRoute
        ? WpdHistoryUnavailableText
        : "ライブ表示と機体照合の開始前に利用できます。";
    public string SavedConditionsMenuAutomationName => IsWpdRoute
        ? "ファイル 保存した補正条件を確認 " + WpdHistoryUnavailableText
        : "ファイル 保存した補正条件を確認 設定内容のみ確認 ライブ表示と機体照合の開始前に利用";
    public string FocusPanelUnavailableAutomationName => IsWpdRoute
        ? "フォーカスパネル " + WpdFocusUnavailableText
        : "フォーカスパネル 実機モードでは無効表示 fail-closed 理由";
    public string BannerText => IsCaptureRecoveryOnlyMode
        ? HardwareDualCaptureRecoveryOnlyBanner
        : IsWpdCaptureStageVisible
            ? "実機2台 / 撮影・合成確認"
        : IsWpdRoute
            ? WpdLiveOnlyBanner
            : IsHardwareDualEnvironment
                ? HardwareDualPendingBanner
                : SimulationBanner;
    public string WindowTitle => $"A0 Camera Stitcher — {BannerText}";
    public string WindowAutomationName => IsCaptureRecoveryOnlyMode
        ? $"A0 Camera Stitcher 撮影画面 / {BannerText} / 実シャッター同期未保証"
        : $"A0 Camera Stitcher 撮影画面 / {BannerText}";
    public string EnvironmentStatusAutomationName => IsCaptureRecoveryOnlyMode
        ? $"状態チップ 実行環境と検証範囲 / {BannerText} / 実シャッター同期未保証"
        : $"状態チップ 実行環境と検証範囲 / {BannerText}";
    public string BindingMenuHeader => IsHardwareDualEnvironment
        ? "機体照合を表示(_B)"
        : "機体照合を表示（模擬）(_B)";
    // The spoken name starts with the visible header (WCAG 2.5.3, access key marker removed).
    public string BindingMenuAutomationName => IsHardwareDualEnvironment
        ? "機体照合を表示 実機の機体照合 CAM-A CAM-Bの目視割当"
        : "機体照合を表示（模擬） 模擬動作 実機の合格判定ではない";
    public string MenuBarAutomationName => IsCaptureRecoveryOnlyMode
        ? "メニューバー ファイル カメラ ヘルプ"
        : "メニューバー ファイル カメラ 表示 ツール ヘルプ";
    public bool CanUseSimulationStageControls => !IsHardwareDualEnvironment && !IsCaptureRecoveryOnlyMode && !IsBusy;

    /// <summary>ヘルプ(H)メニューの「バージョン」項目用（issue #34）。実装時点でセマンティック
    /// バージョンの運用ルールは未確定のため、独自の番号を捏造せずビルド済みアセンブリのメタ
    /// データをそのまま表示する。</summary>
    public static string AppVersionText =>
        $"A0 Camera Stitcher M3 OperatorShell — v{Assembly.GetExecutingAssembly().GetName().Version}";
    public IReadOnlyList<string> OperatingModeOptions { get; } = [SingleModeLabel, DualModeLabel];
    public IReadOnlyList<string> CameraAliases { get; } = ["CAM-A", "CAM-B"];
    public IReadOnlyList<string> ReadinessDemoOptions { get; } = ["補正不要", "自動補正範囲内", "物理調整が必要", "CAM-A未接続", "CAM-B未接続", "カード状態要確認"];
    public IReadOnlyList<string> DiagnosticScenarios => IsCaptureRecoveryOnlyMode
        ? ["正常完了"]
        : IsSingleCameraMode
        ? ["正常完了", "Live View停止失敗", "対象カメラ撮影失敗", "cleanup失敗", "Live View再開失敗", "1台目保存後クラッシュ"]
        : ["正常完了", "Live View停止失敗", "CAM-A撮影失敗", "CAM-B撮影失敗", "cleanup失敗", "合成失敗", "Live View再開失敗", "CAM-A保存後クラッシュ"];
    public IReadOnlyList<CameraSettingRow> CameraSettingRows { get; } =
    [
        new("記録形式", "FX / JPEG Fine L", "SIMULATED: 整合", "SIMULATED: 整合"),
        new("露出", "Manual固定 / Auto ISOなし", "SIMULATED: 整合", "SIMULATED: 整合"),
        new("フォーカス", "Manual固定", "SIMULATED: 整合", "SIMULATED: 整合"),
        new("WB", "固定・左右一致", "SIMULATED: 整合", "SIMULATED: 整合"),
        new("VR", "OFF", "SIMULATED: 整合", "SIMULATED: 整合"),
    ];
    public ObservableCollection<ProgressStepViewModel> ProgressSteps { get; }

    /// <summary>Issue #33 アクションゾーン state 2 (自動進捗ストリップ) の watchdog表示。この
    /// シェルのSIMULATED経路（<see cref="ISimulatedTransactionService"/>直結、または
    /// TestSynthetic経由の<see cref="IDualCameraProductFlow"/>）はwatchdog残り秒の実測値を一切
    /// 保持しない — 180秒dispatch watchdogはHardwareDual専用の契約（
    /// <c>src/m3/Foundation/DualCamera/DualHardwareCapture.cs</c>）であり、VMへ公開されていない。
    /// 存在しない値をカウントダウン風に捏造しないため、実データがない今は契約値の静的表示に
    /// 留める。1台構成にはwatchdog契約自体が存在しないため対象外と明記する。</summary>
    public string ProgressWatchdogText => IsSingleCameraMode
        ? "制限時間: 1台構成では なし"
        : "制限時間 180秒（残り秒の実データが未接続のため、数値は固定表示でカウントダウンしません）";

    public ICommand AcceptSafetyCommand => _acceptSafetyCommand;
    public ICommand ShowConsentCommand => _showConsentCommand;

    /// <summary>
    /// 機体照合（Dual session binding）の状態。HardwareDual では Ready になるまで撮影を
    /// 開始できない唯一のゲートで、Single へのフォールバックは無い。
    /// </summary>
    public DualBindingViewModel DualBinding { get; }

    /// <summary>
    /// 二台のライブ表示（Issue #291）。左に CAM-A、右に CAM-B を固定し、選んだ側を Live、
    /// 反対側を最終 frame の静止画にする。機体照合が Ready になるまで操作できない。
    /// </summary>
    public DualLiveStageViewModel DualLiveStage { get; }

    /// <summary>
    /// つないだ映像まわり（自動で合わせる・手で直す・未確認の帯・水準器・左右の設定の違い・校正）の置き場。
    /// 押せるかどうかは <see cref="OperatorActionAvailability"/> の判定に従い、押せない間は理由を出す。
    /// </summary>
    public LiveCompositeControlsViewModel LiveCompositeControls { get; } = new();

    /// <summary>
    /// 新しい経路（WPD 経由の 2 台のライブ）のステージ。経路の札のある組み立てで、起動の旗がある時だけ
    /// 作られる。それ以外の組み立てと起動では null で、画面もこの子へ結ばれない。
    /// </summary>
    public WpdLiveStageViewModel? WpdLiveStage { get; }

    /// <summary>
    /// The stage of the new route for an Agent that speaks the stage 2 agreement (the joined video, the hand steps, the
    /// level lines). Nothing in a product build makes one: the gate for stage 2 is closed, so this is null there, and only a
    /// window built by the test assembly has one.
    /// </summary>
    public WpdCompositeStageViewModel? WpdCompositeStage { get; }

    public WpdCaptureStageViewModel? WpdCaptureStage { get; }
    public bool IsWpdCaptureStageVisible => WpdCaptureStage is not null;

    /// <summary>The joined video stage is shown instead of the stage 1 one. The two never show together.</summary>
    public bool IsWpdCompositeStageVisible => WpdCompositeStage is not null;

    /// <summary>
    /// The side panel's own places for the hand steps and for the automatic adjustment are shown unless the joined video stage is
    /// on the screen: its panel holds the real hand steps, and the camera program of that route has no adjustment to start, so
    /// a button for it would only be one that cannot be pressed. The one place that decides it.
    /// </summary>
    private bool IsSidePanelOfStageOneRoute => WpdCompositeStage is null && WpdCaptureStage is null;

    /// <summary>The place for the hand steps in the side panel is shown unless the joined video stage has its own (its panel is the real one).</summary>
    public bool IsPositionStepSlotVisible => IsSidePanelOfStageOneRoute;

    /// <summary>The place for the automatic adjustment in the side panel is not shown on the joined video stage's route.</summary>
    public bool IsAutoAdjustSlotVisible => IsSidePanelOfStageOneRoute;

    /// <summary>Either stage of the new route is shown (the one-line note at the bottom of the window follows it).</summary>
    public bool IsWpdStageVisible => IsWpdRoute;

    /// <summary>新しい経路のステージを出す。<see cref="IsDualLiveStageVisible"/> とは同時に出ない。</summary>
    public bool IsWpdLiveStageVisible => WpdLiveStage is not null;

    /// <summary>
    /// 実機の二台構成でだけ、主画面のステージに二台のライブ表示を出す。模擬動作の標準ステージ
    /// （<see cref="IsStandardStageVisible"/>）とは同時に出ない。新しい経路のステージがある時は、そちらが出る。
    /// </summary>
    public bool IsDualLiveStageVisible => IsHardwareDualEnvironment && !IsWpdRoute;

    /// <summary>
    /// ライブ表示の操作を止める撮影側の状態。撮影の準備から結果確認までの間は、切り替えも
    /// 更新も受け付けない。
    /// </summary>
    internal bool IsDualLiveStageCaptureActive =>
        IsBusy || _isCaptureStarting || UiState is OperatorUiState.Capturing or OperatorUiState.Stitching or OperatorUiState.Review;

    /// <summary>
    /// 模擬動作で機体照合の流れを確認するための表示切替。実機の合格判定ではない。
    /// </summary>
    public ICommand ShowBindingDemoCommand => _showBindingDemoCommand;
    public ICommand GridPreset3Command => _gridPreset3Command;
    public ICommand GridPreset4Command => _gridPreset4Command;
    public ICommand GridPreset5Command => _gridPreset5Command;
    public ICommand ResetViewCommand => _resetViewCommand;
    public ICommand DeclineSafetyCommand => _declineSafetyCommand;
    public ICommand CaptureCommand => _captureCommand;
    public ICommand CaptureWithAutoFocusCommand => _captureWithAutoFocusCommand;
    public ICommand DiagnosticCommand => _diagnosticCommand;
    public ICommand PrepareNewCaptureCommand => _prepareNewCaptureCommand;
    public ICommand AcceptReviewCommand => _acceptReviewCommand;
    public ICommand ToggleLiveViewCommand => _toggleLiveViewCommand;
    public ICommand ExportCommand => _exportCommand;
    public ICommand ExportCaptureRecoveryOnlyOriginalsCommand => _exportCaptureRecoveryOnlyOriginalsCommand;
    public ICommand RestitchCommand => _restitchCommand;
    public ICommand ShowDashboardCommand => _showDashboardCommand;
    public ICommand ShowSetupCommand => _showSetupCommand;
    public ICommand ShowCameraSettingsCommand => _showCameraSettingsCommand;
    public ICommand ShowDiagnosticsCommand => _showDiagnosticsCommand;
    public ICommand AutoFocusCommand => _autoFocusCommand;
    public ICommand MfCoarseBackwardCommand => _mfCoarseBackwardCommand;
    public ICommand MfCoarseForwardCommand => _mfCoarseForwardCommand;
    public ICommand MfFineBackwardCommand => _mfFineBackwardCommand;
    public ICommand MfFineForwardCommand => _mfFineForwardCommand;
    public ICommand TogglePeakingCommand => _togglePeakingCommand;
    public ICommand SwitchLiveCameraToTargetDomainCommand => _switchLiveCameraToTargetDomainCommand;

    public bool IsBusy
    {
        get => _isBusy;
        private set
        {
            if (SetProperty(ref _isBusy, value))
            {
                var preserveOutcomeState = UiState is OperatorUiState.Capturing or OperatorUiState.Stitching or OperatorUiState.Review or OperatorUiState.FailedPartial or OperatorUiState.Degraded;
                RebuildReadiness(preserveOutcomeState);
                NotifyAllCommands();
                OnPropertyChanged(nameof(ActivityText));
                OnPropertyChanged(nameof(CanChangeOperatingMode));
                OnPropertyChanged(nameof(CanSelectCamera));
                OnPropertyChanged(nameof(CanChangeCaptureRecoveryOnlyApproval));
                OnPropertyChanged(nameof(CanChangeExportDirectory));
                OnPropertyChanged(nameof(CanChangeSimulatedFramePattern));
                RaiseCaptureRecoveryOnlyExportStateChanged();
                RaiseFocusPanelProperties();
                if (IsBusy)
                {
                    // Re-announce the current value so a pattern change attempted while busy
                    // (rejected by the SelectedSimulatedFramePattern setter) doesn't leave the
                    // ComboBox showing a value the ViewModel never actually accepted.
                    OnPropertyChanged(nameof(SelectedSimulatedFramePattern));
                }
            }
        }
    }

    public bool SafetyAcknowledged
    {
        get => _safetyAcknowledged;
        private set
        {
            if (SetProperty(ref _safetyAcknowledged, value))
            {
                OnPropertyChanged(nameof(SafetyAckText));
                OnPropertyChanged(nameof(OverallStateText));
                OnPropertyChanged(nameof(SafetyAckAutomationName));
                OnPropertyChanged(nameof(IsConsentOverlayVisible));
                OnPropertyChanged(nameof(IsSafetyAckPending));
                RebuildReadiness(preserveOutcomeState: UiState == OperatorUiState.FailedPartial);
            }
        }
    }

    public string SafetyAckText => SafetyAcknowledged
        ? "同意済み（アプリ終了時に破棄）"
        : IsWpdRoute ? WpdSafetyAckPendingText : "未同意 — 撮影禁止";
    public string SafetyAckAutomationName => SafetyAckText + " 押すと排他同意の画面を開く";

    /// <summary>起動セッションの排他同意モーダルの表示可否。未同意の間だけ前面に出す。
    /// 「同意しない」を選んだ場合は閲覧できるよう畳み、タイトルバーの再開ボタンから開き直す。</summary>
    public bool IsConsentOverlayVisible => !SafetyAcknowledged && !_consentOverlayDismissed;

    /// <summary>未同意であることをタイトルバーへ常時示すためのフラグ。</summary>
    public bool IsSafetyAckPending => !SafetyAcknowledged;

    /// <summary>同意チェック1: 撮影シーケンス中に物理シャッターへ触れないこと。</summary>
    public bool IsPhysicalShutterAckAccepted
    {
        get => _physicalShutterAckAccepted;
        set
        {
            if (SetProperty(ref _physicalShutterAckAccepted, value))
            {
                NotifyAllCommands();
            }
        }
    }

    /// <summary>同意チェック2: 他のカメラ撮影ソフトでカメラを占有しないこと。</summary>
    public bool IsExclusiveUseAckAccepted
    {
        get => _exclusiveUseAckAccepted;
        set
        {
            if (SetProperty(ref _exclusiveUseAckAccepted, value))
            {
                NotifyAllCommands();
            }
        }
    }

    /// <summary>
    /// Dedicated acceptance mode. Its output is two verified originals only;
    /// ordinary rig/stitch behavior is deliberately not selected by this flag.
    /// </summary>
    public bool IsCaptureRecoveryOnlyMode => _captureRecoveryOnlyWorkflow is not null;
    public bool IsCaptureRecoveryOnlyFiveRunMode => _captureRecoveryOnlyFiveRunCoordinator is not null;
    public string CaptureRecoveryOnlyConfirmationText => IsCaptureRecoveryOnlyFiveRunMode
        ? "専用カード2枚が空であることを確認し、合成・A0品質判定を行わない『撮影・回収のみ』を5回（実シャッター合計10回）実行します。"
        : "専用カード2枚が空であることを確認し、合成・A0品質判定を行わない『撮影・回収のみ』を1回実行します。";
    // The spoken name is the visible sentence itself (WCAG 2.5.3); it follows the run count, and a checkbox
    // already announces that it can be ticked.
    public string CaptureRecoveryOnlyConfirmationAutomationName => CaptureRecoveryOnlyConfirmationText;
    public string CaptureRecoveryOnlyInstructionText => IsCaptureRecoveryOnlyFiveRunMode
        ? "A→Bの順で最大5組を撮影・回収します。最初の失敗で停止し、自動再試行はしません。合成はPending、A0品質はUnapprovedのままです。"
        : "A→Bの順に各1回だけ撮影・回収します。合成はPending、A0品質はUnapprovedのままです。";

    /// <summary>
    /// One explicit operator confirmation covering the two facts that cannot be
    /// inferred by this WPF layer: both dedicated cards were checked empty and
    /// this run is approved as capture/recovery-only (not an A0-quality test).
    /// </summary>
    public bool IsCaptureRecoveryOnlyOperatorApproved
    {
        get => _captureRecoveryOnlyOperatorApproved;
        set
        {
            if (!IsCaptureRecoveryOnlyMode)
            {
                return;
            }

            // GitHub Issue #254: 撮影・回収の実行中と、主ボタンを押してから撮影・回収が始まるまでの
            // Agent 応答待ちの間は承認を変えられない。受け付けなかった値をチェックボックスに残さない
            // よう、現在の値をもう一度通知する。
            if (!CanChangeCaptureRecoveryOnlyApproval)
            {
                OnPropertyChanged(nameof(IsCaptureRecoveryOnlyOperatorApproved));
                return;
            }

            if (!SetProperty(ref _captureRecoveryOnlyOperatorApproved, value))
            {
                return;
            }

            OnPropertyChanged(nameof(CanCapture));
            OnPropertyChanged(nameof(CanCaptureWithAutoFocus));
            OnPropertyChanged(nameof(IsCaptureWithAutoFocusUnavailableReasonVisible));
            OnPropertyChanged(nameof(CaptureWithAutoFocusUnavailableReason));
            OnPropertyChanged(nameof(CaptureAvailabilityText));
            OnPropertyChanged(nameof(CaptureDisabledReason));
            NotifyAllCommands();
        }
    }

    /// <summary>GitHub Issue #254: 『撮影・回収のみ』の実行承認チェックボックスの変更可否。撮影・回収の実行中
    /// （<see cref="IsBusy"/>）と、主ボタンを押してから Agent の応答を待っている間
    /// （<see cref="_isCaptureStarting"/>）は変更できない。</summary>
    public bool CanChangeCaptureRecoveryOnlyApproval =>
        IsCaptureRecoveryOnlyMode && !IsBusy && !_isCaptureStarting;

    public string ActivityText => IsBusy ? "操作をロック中" : "操作受付中";
    public bool IsSingleCameraMode => SelectedOperatingMode == SingleModeLabel;
    // The single-camera operating mode is the simulated flow. A hardware dual environment has no such flow: the
    // mode cannot be chosen there, so it can never be the way a capture is started without a camera.
    public bool CanChangeOperatingMode => !IsWpdRoute && !IsHardwareDualEnvironment && !IsCaptureRecoveryOnlyMode && !IsBusy && !IsLiveViewActive && !_isPreCaptureAutoFocusRunning && !_isCaptureStarting &&
        UiState is OperatorUiState.AwaitingSafetyAck or OperatorUiState.CheckingReadiness or OperatorUiState.NotReady or OperatorUiState.Ready or OperatorUiState.ReadyWithCorrection;
    public bool CanSelectCamera => !IsWpdRoute && !IsCaptureRecoveryOnlyMode && !IsBusy && !IsLiveViewActive && !_isPreCaptureAutoFocusRunning && !_isCaptureStarting &&
        UiState is not (OperatorUiState.Capturing or OperatorUiState.Stitching or OperatorUiState.Review or OperatorUiState.FailedPartial or OperatorUiState.Degraded);
    public bool CanChangeExportDirectory => !IsCaptureRecoveryOnlyMode && !IsBusy;
    /// <summary>GitHub Issue #226: CaptureRecoveryOnlyモード専用の保存先選択ゲート。通常フロー
    /// の<see cref="CanChangeExportDirectory"/>はCaptureRecoveryOnlyを明示的に除外している
    /// （合成結果向けの保存先であり無関係な操作者フォルダを受け付けてはならない）ため、検証済み
    /// 原画像の追加コピー用には別のゲートを持つ。</summary>
    public bool CanChangeCaptureRecoveryOnlyExportDirectory => IsCaptureRecoveryOnlyMode && !IsBusy;
    public string OperatingModeDescription => IsWpdCaptureStageVisible
        ? "2 台の写真から作った合成画像を確認します。"
        : IsWpdRoute
        ? WpdOperatingModeText
        : IsCaptureRecoveryOnlyMode
        ? IsCaptureRecoveryOnlyFiveRunMode
            ? "同じ機体割当でCAM-A→CAM-Bを最大5組撮影し、撮影した原画像をアプリ内に保管します。合成とA0品質判定は行いません。"
            : "CAM-A→CAM-Bを順に撮影し、撮影した原画像2枚をアプリ内に保管します。合成とA0品質判定は行いません。"
        : IsSingleCameraMode
        ? $"{SelectedCamera}だけを撮影し、合成せず検証済み単体原画像を保存します。他方のD810は接続しません。"
        : "CAM-A→CAM-Bを順次撮影し、両原画像を合成します。一台欠けても自動で一台構成へ変更しません。";
    // 結果確認待ち（同じ撮影IDの再確認）の間、主ボタンは撮影ではなく結果確認だけを行う。
    // CaptureRecoveryOnly は RunCaptureAsync が recoverPending で RecoverAsync を呼び、Reserve/Start を
    // 送らない。通常の HardwareDual は RunFormalDualCameraCaptureAsync が RecoverAndStitchAsync だけを
    // 呼び、現在の撮影入力を取りに行かない。どちらも表示と読み上げ名をその動きに合わせる。
    internal const string SameTransactionRecheckButtonText = "同じ撮影IDの結果を確認する（撮影しません）";
    internal const string SameTransactionRecheckButtonAutomationName = "主ボタン " + SameTransactionRecheckButtonText;
    public string CaptureButtonText => IsWpdRoute
        ? WpdCaptureButtonText
        : IsMainButtonRecheckingSameTransaction
        ? SameTransactionRecheckButtonText
        : IsCaptureRecoveryOnlyMode
        ? IsCaptureRecoveryOnlyFiveRunMode
            ? "2台を順次撮影・回収する（最大5回）"
            : "2台を順次撮影・回収する（1回）"
        : IsSingleCameraMode ? $"{SelectedCamera}を撮影する（確認なし）" : "2台を順次撮影する（確認なし）";
    // The spoken name keeps the "主ボタン " prefix, then the visible label verbatim (WCAG 2.5.3), then what the
    // press does. The label follows the mode and the selected camera, so the name is built from it.
    public string CaptureButtonAutomationName => IsWpdRoute
        ? "主ボタン " + WpdCaptureButtonText + " " + WpdCaptureNotYetReason
        : IsMainButtonRecheckingSameTransaction
        ? SameTransactionRecheckButtonAutomationName
        : IsCaptureRecoveryOnlyFiveRunMode
        ? "主ボタン " + CaptureButtonText + " 専用確認済みでCAM-AからCAM-Bを最大5組 実シャッター最大10回 撮影回収する 自動再試行なし"
        : IsCaptureRecoveryOnlyMode
            ? "主ボタン " + CaptureButtonText + " 専用確認済みでCAM-AからCAM-Bを1組 実シャッター2回 撮影回収する 自動再試行なし"
            : "主ボタン " + CaptureButtonText + " 確認なしで明示構成の新しい撮影を一回開始 現在のフォーカス位置のまま撮影";
    public string CameraSelectionLabel => IsWpdRoute
        ? WpdCameraSelectionLabel
        : IsCaptureRecoveryOnlyMode
        ? "CAM-A / CAM-Bは機体照合画面で割り当て"
        : IsSingleCameraMode ? "撮影・ライブ表示の対象" : "ライブ表示するカメラ（1台ずつ）";
    public string ProcessingResultLabel => IsCaptureRecoveryOnlyMode
        ? "原画像2枚（合成保留）"
        : IsSingleCameraMode ? "単体出力" : "合成";
    public string OverallStateText => IsWpdRoute
        ? (SafetyAcknowledged ? WpdCaptureStage?.OverallStateText ?? WpdLiveOnlyStateText : WpdAwaitingConsentStateText)
        : UiState switch
    {
        OperatorUiState.Ready => "撮影可能",
        OperatorUiState.ReadyWithCorrection => "補正予定・撮影可能",
        OperatorUiState.Capturing => "撮影処理中",
        OperatorUiState.Stitching => "合成処理中",
        OperatorUiState.Review => "結果確認",
        OperatorUiState.FailedPartial => "撮影失敗（再開不可）",
        OperatorUiState.Degraded => "警告確認",
        OperatorUiState.CheckingReadiness => "状態確認中",
        _ => "撮影不可",
    };

    public OperatorUiState UiState
    {
        get => _uiState;
        private set
        {
            if (SetProperty(ref _uiState, value))
            {
                OnPropertyChanged(nameof(OverallStateText));
                OnPropertyChanged(nameof(CanChangeOperatingMode));
                OnPropertyChanged(nameof(CanSelectCamera));
                OnPropertyChanged(nameof(CanChangeStageMode));
                OnPropertyChanged(nameof(IsStageProcessingPlaceholder));
                OnPropertyChanged(nameof(IsGridOverlayVisible));
                OnPropertyChanged(nameof(IsTombOverlayVisible));
                OnPropertyChanged(nameof(IsSafeMarginOverlayVisible));
                OnPropertyChanged(nameof(IsStageReviewMode));
                OnPropertyChanged(nameof(IsStageLiveNoteVisible));
                OnPropertyChanged(nameof(IsStageSingleLiveMode));
                OnPropertyChanged(nameof(IsStageCompositePreviewMode));
                OnPropertyChanged(nameof(StageReviewBadgeText));
                OnPropertyChanged(nameof(ReadyStatusChipText));
                OnPropertyChanged(nameof(IsActionZonePreparing));
                OnPropertyChanged(nameof(IsActionZoneProcessing));
                OnPropertyChanged(nameof(IsActionZoneReview));
                RaiseStageFrameProperties();
                RaiseFocusPanelProperties();
                RecalculateAvailability();
            }
        }
    }

    /// <summary>Issue #33 アクションゾーン state 1 (設置判定カード＋撮影ボタン2種): every
    /// pre-capture state, including the two states that precede readiness evaluation itself
    /// (<see cref="OperatorUiState.AwaitingSafetyAck"/>/<see cref="OperatorUiState.CheckingReadiness"/>).
    /// The issue's own state table only enumerates NotReady/Ready/ReadyWithCorrection for this
    /// slot, but the action zone must show *something* in every <see cref="OperatorUiState"/>
    /// value — folding these two earliest states in here (rather than leaving a fourth, unlisted
    /// gap) matches their existing display today: a disabled capture button with
    /// <see cref="CaptureDisabledReason"/> explaining why (未同意, checking, etc.), which is
    /// exactly this state's shape. ※要確認: Designer should confirm this reading if a future spec
    /// revision wants a distinct fourth "起動中" treatment instead.</summary>
    public bool IsActionZonePreparing => WpdCaptureStage is null && (IsWpdRoute ||
        UiState is OperatorUiState.AwaitingSafetyAck or OperatorUiState.CheckingReadiness or
            OperatorUiState.NotReady or OperatorUiState.Ready or OperatorUiState.ReadyWithCorrection);

    /// <summary>Issue #33 アクションゾーン state 2 (自動進捗ストリップ)。</summary>
    public bool IsActionZoneProcessing => !IsWpdRoute && UiState is OperatorUiState.Capturing or OperatorUiState.Stitching;

    /// <summary>Issue #33 アクションゾーン state 3 (結果パネル)。</summary>
    public bool IsActionZoneReview => !IsWpdRoute &&
        UiState is OperatorUiState.Review or OperatorUiState.FailedPartial or OperatorUiState.Degraded;

    public string SelectedOperatingMode
    {
        get => _selectedOperatingMode;
        set
        {
            if (!CanChangeOperatingMode || value is not (SingleModeLabel or DualModeLabel) ||
                !SetProperty(ref _selectedOperatingMode, value))
            {
                return;
            }

            SelectedDiagnosticScenario = "正常完了";
            OnPropertyChanged(nameof(IsSingleCameraMode));
            OnPropertyChanged(nameof(IsRestitchButtonVisible));
            OnPropertyChanged(nameof(IsSingleCameraModeChecked));
            OnPropertyChanged(nameof(IsDualCameraModeChecked));
            OnPropertyChanged(nameof(DualCameraIdentityStatusText));
            OnPropertyChanged(nameof(DualCameraIdentityStatusAutomationName));
            OnPropertyChanged(nameof(OperatingModeDescription));
            OnPropertyChanged(nameof(CaptureButtonText));
            OnPropertyChanged(nameof(CaptureButtonAutomationName));
            OnPropertyChanged(nameof(CameraSelectionLabel));
            OnPropertyChanged(nameof(ProcessingResultLabel));
            OnPropertyChanged(nameof(DiagnosticScenarios));
            OnPropertyChanged(nameof(StageCompositeApplicable));
            OnPropertyChanged(nameof(ShowAutomaticStitchInstruction));
            OnPropertyChanged(nameof(IsOverlapBandVisible));
            OnPropertyChanged(nameof(StageReviewBadgeText));
            OnPropertyChanged(nameof(StageSingleLiveAliasInPlan));
            OnPropertyChanged(nameof(StageSingleLiveText));
            RaiseLoupeProperties();
            RaiseFocusPanelProperties();
            ResetProgress(CurrentCapturePlan);
            RebuildReadiness();
        }
    }

    /// <summary>カメラ(C)メニューの「運用構成」サブメニュー（issue #34）を、<see cref="SelectedOperatingMode"/>
    /// と同じ一意選択の2つのチェック可能<see cref="System.Windows.Controls.MenuItem"/>として
    /// バインドするための補助プロパティ。<see cref="System.Windows.Controls.MenuItem"/>には
    /// <see cref="System.Windows.Controls.RadioButton.GroupName"/>のような相互排他の仕組みが
    /// ないため、排他はこのプロパティのペア自体が担う: 読み取りは<see cref="IsSingleCameraMode"/>
    /// をそのまま反映し、<c>true</c>への書き込みだけが<see cref="SelectedOperatingMode"/>を
    /// 切り替える（もう一方は連動して自動的にfalseへ通知される）。ユーザーが選択中の項目を
    /// 直接<c>false</c>へ外そうとした場合は無視し、WPFのローカル表示だけが先行して不一致に
    /// ならないよう現在値を再通知して戻す。</summary>
    public bool IsSingleCameraModeChecked
    {
        get => IsSingleCameraMode;
        set
        {
            if (value)
            {
                SelectedOperatingMode = SingleModeLabel;
            }
            else
            {
                OnPropertyChanged(nameof(IsSingleCameraModeChecked));
            }
        }
    }

    /// <summary><see cref="IsSingleCameraModeChecked"/>の対（DualCamera側）。</summary>
    public bool IsDualCameraModeChecked
    {
        get => !IsSingleCameraMode;
        set
        {
            if (value)
            {
                SelectedOperatingMode = DualModeLabel;
            }
            else
            {
                OnPropertyChanged(nameof(IsDualCameraModeChecked));
            }
        }
    }

    public string SelectedCamera
    {
        get => _selectedCamera;
        set
        {
            if (CanSelectCamera && value is ("CAM-A" or "CAM-B") && SetProperty(ref _selectedCamera, value))
            {
                OnPropertyChanged(nameof(LiveViewPlaceholder));
                OnPropertyChanged(nameof(LiveViewButtonText));
                OnPropertyChanged(nameof(LiveViewButtonAutomationName));
                OnPropertyChanged(nameof(OperatingModeDescription));
                OnPropertyChanged(nameof(CaptureButtonText));
                OnPropertyChanged(nameof(CaptureButtonAutomationName));
                OnPropertyChanged(nameof(StageCompositeLiveAlias));
                OnPropertyChanged(nameof(StageCompositeStillAlias));
                OnPropertyChanged(nameof(StageSingleLiveAliasInPlan));
                OnPropertyChanged(nameof(StageSingleLiveText));
                RaiseStageFrameProperties();
                RaiseFocusPanelProperties();
                OnPropertyChanged(nameof(CameraAFocusStatusText));
                OnPropertyChanged(nameof(CameraBFocusStatusText));
                OnPropertyChanged(nameof(FocusResultText));
                if (IsSingleCameraMode)
                {
                    SelectedDiagnosticScenario = "正常完了";
                    ResetProgress(CurrentCapturePlan);
                    RebuildReadiness();
                }
            }
        }
    }

    public string SelectedReadinessDemo
    {
        get => _selectedReadinessDemo;
        set
        {
            if (!IsBusy && SetProperty(ref _selectedReadinessDemo, value))
            {
                RebuildReadiness();
            }
        }
    }

    public string SelectedDiagnosticScenario
    {
        get => _selectedDiagnosticScenario;
        set
        {
            if (!IsBusy && DiagnosticScenarios.Contains(value, StringComparer.Ordinal))
            {
                SetProperty(ref _selectedDiagnosticScenario, value);
            }
        }
    }
    public string SelectedPage
    {
        get => _selectedPage;
        private set
        {
            if (!SetProperty(ref _selectedPage, value))
                return;
            OnPropertyChanged(nameof(PageTitle));
            // The Agent's calibration is read at every state read while the page that holds its entrance is shown.
            WpdCaptureStage?.Calibration.SetEntranceShown(value == "Setup");
        }
    }

    /// <summary>The mark of the calibration in force, in the Agent's own words. Empty when the Agent gave none.</summary>
    public string CalibrationChipText => WpdCaptureStage?.Calibration.Chip ?? string.Empty;
    public bool HasCalibrationChip => CalibrationChipText.Length > 0;

    /// <summary>True when the Agent has the calibration: the setup page shows its entrance, not the placeholder of the old slot.</summary>
    public bool IsCalibrationEntranceAvailable => WpdCaptureStage?.Calibration.IsSupported == true;
    public bool IsCalibrationPlaceholderVisible => !IsCalibrationEntranceAvailable;

    private void ShowCalibrationEntrance()
    {
        if (CanOpenMaintenance)
            SelectedPage = "Setup";
    }

    // Only the start of the flow moves the screen, and the start is the Agent's answer changing from idle to a step of the flow (the
    // calibration view model raises it once). A state that was lost and came back in the middle of a flow is not a start, and a person
    // who opens another page while the flow is open stays on it.
    private void ShowDashboardWhenCalibrationFlowStarts()
    {
        if (SelectedPage != "Dashboard")
            SelectedPage = "Dashboard";
    }
    public string PageTitle => SelectedPage switch { "Setup" => "設置・校正", "CameraSettings" => "カメラ設定（read-only）", "Diagnostics" => "保存・診断", _ => "撮影ダッシュボード" };
    public string LiveViewPlaceholder => IsHardwareDualEnvironment
        ? "実機のライブ表示は、機体照合の後にステージで切り替えます。\n主画面には模擬画像を表示しません。"
        : $"{SelectedCamera}\n\n模擬動作のライブ表示（実画像ではありません）\n原画像・合成入力には使いません";
    public string LiveViewButtonText => IsLiveViewActive ? $"{SelectedCamera} ライブ表示を停止" : $"{SelectedCamera} ライブ表示を開始";
    public string LiveViewButtonAutomationName => LiveViewButtonText + " ライブ表示の開始と停止を切り替える";
    public bool IsLiveViewActive
    {
        get => _isLiveViewActive;
        private set
        {
            if (SetProperty(ref _isLiveViewActive, value))
            {
                // The pump is the sole SIMULATED frame supply gate: it only runs between
                // Start/Stop, so no frame is ever produced while Live View is OFF. The
                // generation Start() returns is remembered so a tick from a since-stopped
                // session (including OFF then back ON for the same alias) can be told apart
                // from one belonging to the session that is current right now.
                if (value)
                {
                    _currentLiveViewFrameGeneration = _liveViewFramePump?.Start(SelectedCamera, CurrentSimulatedFramePattern) ?? 0;
                }
                else
                {
                    _liveViewFramePump?.Stop();
                    _currentLiveViewFrameGeneration = 0;
                }
                OnPropertyChanged(nameof(LiveViewButtonText));
                OnPropertyChanged(nameof(LiveViewButtonAutomationName));
                OnPropertyChanged(nameof(CanChangeOperatingMode));
                OnPropertyChanged(nameof(CanSelectCamera));
                RaiseStageFrameProperties();
                RaiseFocusPanelProperties();
                RebuildReadiness();
            }
        }
    }
    public IReadOnlyList<string> StageModeOptions { get; } = [StageModeCameraALive, StageModeCameraBLive, StageModeCompositePreview];

    public string SelectedStageMode
    {
        get => _selectedStageMode;
        set
        {
            if (value is not (StageModeCameraALive or StageModeCameraBLive or StageModeCompositePreview) ||
                !SetProperty(ref _selectedStageMode, value))
            {
                return;
            }

            OnPropertyChanged(nameof(IsStageSingleLiveMode));
            OnPropertyChanged(nameof(IsStageCompositePreviewMode));
            OnPropertyChanged(nameof(StageSingleLiveAlias));
            OnPropertyChanged(nameof(StageSingleLiveAliasInPlan));
            OnPropertyChanged(nameof(StageSingleLiveText));
            RaiseStageFrameProperties();
        }
    }

    public IReadOnlyList<string> SimulatedFramePatternOptions { get; } = SimulatedFramePatternCatalog.Labels;

    public bool IsSimulatedFrameSourceAvailable =>
        !IsHardwareDualEnvironment && _liveViewFramePump is not null && _liveViewFrameSource is not null;

    public bool CanChangeSimulatedFramePattern => !IsHardwareDualEnvironment && !IsBusy;

    public string SelectedSimulatedFramePattern
    {
        get => _selectedSimulatedFramePattern;
        set
        {
            if (CanChangeSimulatedFramePattern && SimulatedFramePatternCatalog.TryGetPattern(value, out var pattern))
            {
                if (SetProperty(ref _selectedSimulatedFramePattern, value))
                {
                    _liveViewFramePump?.SetPattern(pattern);
                }
                return;
            }

            // Rejected (busy, or a value that doesn't map to a known pattern somehow reached
            // the binding): re-announce the current value so the ComboBox snaps back to it
            // instead of silently displaying a selection the ViewModel never accepted.
            OnPropertyChanged(nameof(SelectedSimulatedFramePattern));
        }
    }

    private SimulatedFramePattern CurrentSimulatedFramePattern =>
        SimulatedFramePatternCatalog.TryGetPattern(_selectedSimulatedFramePattern, out var pattern)
            ? pattern
            : SimulatedFramePatternCatalog.DefaultPattern;

    public bool CanChangeStageMode => !IsHardwareDualEnvironment && !IsCaptureRecoveryOnlyMode &&
        UiState is not (OperatorUiState.Capturing or OperatorUiState.Stitching or OperatorUiState.Review);

    /// <summary>A / B キーからのステージ表示切替。表示モードを変えるだけで、
    /// 撮影対象カメラ（<see cref="SelectedCamera"/>）やライブ表示の開閉には触らない。
    /// 切替できない状態のときは黙って無視する（キーで状態ゲートを迂回させない）。</summary>
    public void SelectStageCamera(string alias)
    {
        if (IsWpdRoute)
        {
            // The WPD stage has one button for the live view; these keys do nothing there.
            return;
        }

        if (IsHardwareDualEnvironment)
        {
            // Issue #291: on the real rig the same keys move the Live View, through the same gates
            // as the pane's own button (including the time left to capture). ※要確認: one key press
            // starts a few seconds of Agent traffic; remove the keys if mistaken presses show up.
            if (DualLiveStage.SwitchLiveCommand.CanExecute(alias))
            {
                DualLiveStage.SwitchLiveCommand.Execute(alias);
            }

            return;
        }

        if (!CanChangeStageMode)
        {
            return;
        }

        if (alias == "CAM-B" && IsSingleCameraMode)
        {
            return;
        }

        SelectedStageMode = alias == "CAM-B" ? StageModeCameraBLive : StageModeCameraALive;
    }
    public bool IsStageProcessingPlaceholder => UiState is OperatorUiState.Capturing or OperatorUiState.Stitching;
    public bool IsStageReviewMode => UiState == OperatorUiState.Review;
    public bool IsStandardStageVisible => !IsHardwareDualEnvironment && !IsCaptureRecoveryOnlyMode && !IsWpdRoute;
    /// <summary>GitHub Issue #226: the generic 合成結果/単体原画像 export button
    /// (<see cref="ExportCommand"/>) is meaningless for CaptureRecoveryOnly, which never
    /// stitches. It is hidden there in favor of the dedicated
    /// <see cref="ExportCaptureRecoveryOnlyOriginalsCommand"/> panel. Unlike
    /// <see cref="IsStandardStageVisible"/> this does not also hide the button for ordinary
    /// HardwareDual, which still exports its stitched result through the generic path.</summary>
    public bool IsStandardExportVisible => !IsCaptureRecoveryOnlyMode;
    public bool IsStageLiveNoteVisible => !IsStageProcessingPlaceholder && !IsStageReviewMode;
    public bool IsStageSingleLiveMode => IsStageLiveNoteVisible && SelectedStageMode != StageModeCompositePreview;
    public bool IsStageCompositePreviewMode => IsStageLiveNoteVisible && SelectedStageMode == StageModeCompositePreview;
    public string StageProcessingPlaceholderText => StageProcessingPlaceholderMessage;
    public string StagePreviewNoteText => StagePreviewNoteMessage;
    public string StageReviewBadgeText => IsCaptureRecoveryOnlyMode
        ? "撮影した原画像（合成なし）"
        : IsSingleCameraMode ? "検証済み原本" : "合成結果";
    public string CaptureAvailabilityText => (WpdCaptureStage?.CanCapture ?? CanCapture) ? "撮影可" : "撮影不可";
    public string ReadyStatusChipText => $"{OverallStateText} / {CaptureAvailabilityText}";

    public string StageSingleLiveAlias => SelectedStageMode == StageModeCameraBLive ? "CAM-B" : "CAM-A";
    public bool StageSingleLiveAliasInPlan =>
        CurrentCapturePlan.RequiredCameraAliases.Contains(StageSingleLiveAlias, StringComparer.Ordinal);
    public string StageSingleLiveText => StageSingleLiveAliasInPlan
        ? $"{StageSingleLiveAlias}\n\n全画面の模擬ライブ表示（実画像ではありません）\n{StagePreviewNoteMessage}"
        : $"{StageSingleLiveAlias}\n\n1台構成のため対象外（運用対象は{SelectedCamera}のみ）";

    public bool StageCompositeApplicable => !IsSingleCameraMode;
    public bool ShowAutomaticStitchInstruction => StageCompositeApplicable && !IsCaptureRecoveryOnlyMode && !IsWpdRoute;
    public bool ShowCaptureRecoveryOnlyInstruction => IsCaptureRecoveryOnlyMode;
    public string StageCompositeLiveAlias => SelectedCamera;
    public string StageCompositeStillAlias => SelectedCamera == "CAM-A" ? "CAM-B" : "CAM-A";
    public string StageCompositeOverlapBandText => "重複帯\n幅px実測未接続";
    public string StageCompositeFreshnessText => FreshnessText(StageCompositeStillAlias);

    /// <summary>Either a completed capture or a SIMULATED live view frame can be the more
    /// recent "last known state" of <paramref name="alias"/>; whichever is newer drives the
    /// freshness badge (a live frame taken after the last capture is more current, and vice
    /// versa). Shared by the stage's composite "still" badge and the loupe badge so the two
    /// never drift apart.</summary>
    private string FreshnessText(string alias)
    {
        var hasCapturedOriginal = _lastCapturedOriginalTimestamps.TryGetValue(alias, out var capturedAt);
        var hasLiveFrame = _lastLiveFrameTimestamps.TryGetValue(alias, out var liveFrameAt);
        if (!hasCapturedOriginal && !hasLiveFrame)
        {
            return "静止画 未取得";
        }

        var mostRecent = hasCapturedOriginal && (!hasLiveFrame || capturedAt >= liveFrameAt) ? capturedAt : liveFrameAt;
        var elapsedSeconds = Math.Max(0, (int)(DateTimeOffset.UtcNow - mostRecent).TotalSeconds);
        return $"静止画 {elapsedSeconds}秒前";
    }

    // --- Target reticle (□) and loupe (拡大エリア): issue #30. The reticle is a single
    // shared position, common to the stage and the loupe; the loupe crops the same
    // SIMULATED frame dictionary the stage already reads from (_lastLiveFrames), so it
    // never needs its own frame supply or preview-image contract. ---

    public double TargetX { get => _targetX; private set => SetProperty(ref _targetX, value); }
    public double TargetY { get => _targetY; private set => SetProperty(ref _targetY, value); }

    /// <summary>True once the reticle is left-of-center. In composite preview (and Review,
    /// which shows the same left/right split frozen), the stage lays the live camera out on
    /// the left and the still camera on the right — see MainWindow.xaml's Grid.Column 0/2 —
    /// so this is the same left/right split used to decide which camera's frame the loupe
    /// should crop. It is a simplified proxy for "which camera's physical capture area the
    /// target sits in": the real A0 layout geometry (rotation, measured overlap) does not
    /// exist yet (still a placeholder per StageCompositeOverlapBandText), so an exact
    /// document-space boundary is not available to route on. ※要確認: Architect should confirm
    /// this half-split proxy is acceptable until #29/#32 geometry lands.</summary>
    public bool IsTargetOnLiveSide => TargetX < 0.5;

    public bool CanAdjustTarget => !IsStageProcessingPlaceholder;
    public bool IsTargetOverlayVisible => !IsStageProcessingPlaceholder;

    /// <summary>拡大エリアが切り出す中心。ステージにポインタが載っている間はその位置を、
    /// 離れている間は共通ターゲット□の位置を使う。見たい場所へポインタを運べばそこが
    /// 拡大されるという、原稿を覗き込む動作に一番近い形にするため。</summary>
    public double LoupeFocusX => _isPointerOverStage ? _pointerX : TargetX;

    public double LoupeFocusY => _isPointerOverStage ? _pointerY : TargetY;

    /// <summary>拡大エリアを出すかどうか。ライブ表示中にポインタがステージ上にある間だけ。
    /// 常時出しっぱなしにすると、見たい場所をルーペ自身が隠す。</summary>
    public bool IsLoupeVisible => IsStageLiveNoteVisible && _isPointerOverStage;

    /// <summary>ステージ上のポインタ位置を受け取る。位置そのものは撮影の可否や
    /// ターゲット位置には影響しない（表示の中心が動くだけ）。</summary>
    public void UpdatePointerPosition(double x, double y)
    {
        var clampedX = Math.Clamp(x, 0.0, 1.0);
        var clampedY = Math.Clamp(y, 0.0, 1.0);
        if (_isPointerOverStage && Math.Abs(_pointerX - clampedX) < PointerEpsilon && Math.Abs(_pointerY - clampedY) < PointerEpsilon)
        {
            return;
        }

        _pointerX = clampedX;
        _pointerY = clampedY;
        _isPointerOverStage = true;
        RaiseLoupeProperties();
    }

    /// <summary>ポインタがステージから外れた。拡大エリアを畳み、切り出し中心を
    /// ターゲット□へ戻す。</summary>
    public void ClearPointerPosition()
    {
        if (!_isPointerOverStage)
        {
            return;
        }

        _isPointerOverStage = false;
        RaiseLoupeProperties();
    }

    /// <summary>Moves the target in response to a stage-area drag: a direct (coarse) move,
    /// expressed as a delta already normalized to the drag surface's own size (0..1, same
    /// space as <see cref="TargetX"/>/<see cref="TargetY"/>). The code-behind mouse handler
    /// computes this normalization; this method only owns the resulting state change so it
    /// stays testable without a live WPF visual tree.</summary>
    public void MoveTargetByStageDrag(double normalizedDeltaX, double normalizedDeltaY) =>
        SetTargetPosition(_targetX + normalizedDeltaX, _targetY + normalizedDeltaY);

    /// <summary>Moves the target in response to a loupe-area drag: the same normalized delta
    /// as <see cref="MoveTargetByStageDrag"/>, but scaled by <see cref="TargetFineDragScale"/>
    /// so the same physical drag distance produces a finer position change — the issue #30
    /// "ルーペ表示内のドラッグ = 細かい移動" contract.</summary>
    public void MoveTargetByLoupeDrag(double normalizedDeltaX, double normalizedDeltaY) =>
        SetTargetPosition(_targetX + (normalizedDeltaX * TargetFineDragScale), _targetY + (normalizedDeltaY * TargetFineDragScale));

    /// <summary>Sets the target's normalized position directly, clamped to the 0..1 stage
    /// bounds. Public (not just reachable via the drag deltas) so tests can place the target
    /// exactly without simulating a drag gesture.</summary>
    public void SetTargetPosition(double x, double y)
    {
        var changedX = SetProperty(ref _targetX, Math.Clamp(x, 0.0, 1.0), nameof(TargetX));
        var changedY = SetProperty(ref _targetY, Math.Clamp(y, 0.0, 1.0), nameof(TargetY));
        if (changedX || changedY)
        {
            RaiseLoupeProperties();
            RaiseFocusPanelProperties();
        }
    }

    public IReadOnlyList<string> LoupeZoomOptions { get; } = [LoupeZoom100, LoupeZoom200];

    public string SelectedLoupeZoom
    {
        get => _selectedLoupeZoom;
        set
        {
            if (value is (LoupeZoom100 or LoupeZoom200) && SetProperty(ref _selectedLoupeZoom, value))
            {
                RaiseLoupeProperties();
                return;
            }

            if (value is not (LoupeZoom100 or LoupeZoom200))
            {
                // Re-announce the current value so a bound ComboBox reverts instead of keeping
                // an unrecognized selection on screen (same rejection pattern as
                // SelectedSimulatedFramePattern).
                OnPropertyChanged(nameof(SelectedLoupeZoom));
            }
        }
    }

    private double LoupeZoomFactor => SelectedLoupeZoom == LoupeZoom200 ? 2.0 : 1.0;

    /// <summary>表示(V)メニューの「拡大エリア倍率」サブメニュー（issue #34）を、
    /// <see cref="SelectedLoupeZoom"/>と同じ一意選択の2つのチェック可能MenuItemペアとして
    /// バインドするための補助プロパティ。<see cref="IsSingleCameraModeChecked"/>と同じ理由・
    /// 同じ再通知パターンを使う。</summary>
    public bool IsLoupeZoom100Checked
    {
        get => SelectedLoupeZoom == LoupeZoom100;
        set
        {
            if (value)
            {
                SelectedLoupeZoom = LoupeZoom100;
            }
            else
            {
                OnPropertyChanged(nameof(IsLoupeZoom100Checked));
            }
        }
    }

    /// <summary><see cref="IsLoupeZoom100Checked"/>の対（200%側）。</summary>
    public bool IsLoupeZoom200Checked
    {
        get => SelectedLoupeZoom == LoupeZoom200;
        set
        {
            if (value)
            {
                SelectedLoupeZoom = LoupeZoom200;
            }
            else
            {
                OnPropertyChanged(nameof(IsLoupeZoom200Checked));
            }
        }
    }

    /// <summary>Which camera alias the loupe currently crops. Mirrors the stage's own mode
    /// gating: a single-camera live stage mode (CAM-A live / CAM-B live) always shows that one
    /// camera; composite preview and Review split left/right by <see cref="IsTargetOnLiveSide"/>,
    /// matching the alias the stage itself renders on that side (<see cref="StageCompositeLiveAlias"/>
    /// / <see cref="StageCompositeStillAlias"/>).</summary>
    public string LoupeCameraAlias =>
        IsSingleCameraMode
            ? SelectedCamera
            : IsStageCompositePreviewMode || IsStageReviewMode
                ? (LoupeFocusX < 0.5 ? StageCompositeLiveAlias : StageCompositeStillAlias)
                : StageSingleLiveAlias;

    /// <summary>True only when the loupe's current alias is actually streaming right now
    /// (Live View on, not paused for Review/processing, and it is the alias Live View is
    /// bound to). False covers every "frozen" case: non-live composite side, Review (Live
    /// View is always stopped by the time Review is reached), and the processing placeholder.</summary>
    public bool IsLoupeSourceLive =>
        !IsStageProcessingPlaceholder && !IsStageReviewMode && IsLiveViewActive &&
        string.Equals(LoupeCameraAlias, SelectedCamera, StringComparison.Ordinal);

    /// <summary>The full (uncropped) SIMULATED frame the loupe crops from — the same
    /// preview-only frame dictionary the stage reads, looked up for <see cref="LoupeCameraAlias"/>
    /// instead of the stage's own alias. Null whenever the stage itself would show a
    /// placeholder for that alias (no frame ever supplied while not live, and not retained
    /// across a "新しい撮影を準備" reset).</summary>
    private BitmapSource? LoupeBaseImage =>
        _lastLiveFrames.TryGetValue(LoupeCameraAlias, out var frame) ? frame.Image : null;

    /// <summary>The crop rectangle (in <see cref="LoupeBaseImage"/> pixel space) centered on
    /// the target, sized by <see cref="LoupeBaseCropFraction"/> / <see cref="LoupeZoomFactor"/>
    /// and clamped so it always stays fully inside the source frame — including degenerate
    /// tiny frames (down to 1x1, as used by headless tests), which is why this clamps the crop
    /// size itself rather than assuming the frame is at least crop-sized.</summary>
    private Int32Rect? LoupeCropRect
    {
        get
        {
            var image = LoupeBaseImage;
            if (image is null || image.PixelWidth <= 0 || image.PixelHeight <= 0)
            {
                return null;
            }

            var fraction = LoupeBaseCropFraction / LoupeZoomFactor;
            var cropWidth = Math.Clamp((int)Math.Round(image.PixelWidth * fraction), 1, image.PixelWidth);
            var cropHeight = Math.Clamp((int)Math.Round(image.PixelHeight * fraction), 1, image.PixelHeight);
            var x = Math.Clamp((int)Math.Round((LoupeFocusX * image.PixelWidth) - (cropWidth / 2.0)), 0, image.PixelWidth - cropWidth);
            var y = Math.Clamp((int)Math.Round((LoupeFocusY * image.PixelHeight) - (cropHeight / 2.0)), 0, image.PixelHeight - cropHeight);
            return new Int32Rect(x, y, cropWidth, cropHeight);
        }
    }

    public BitmapSource? LoupeImage
    {
        get
        {
            var image = LoupeBaseImage;
            var cropRect = LoupeCropRect;
            if (image is null || cropRect is null)
            {
                return null;
            }

            var cropped = new CroppedBitmap(image, cropRect.Value);
            cropped.Freeze();
            return cropped;
        }
    }

    public bool IsLoupeImageVisible => LoupeImage is not null;
    public bool IsLoupePlaceholderVisible => LoupeImage is null;
    public string LoupePlaceholderText => LoupeUnavailableText;
    public string LoupeSourceLabelText => IsLoupeSourceLive ? $"表示: {LoupeCameraAlias} / Live" : $"表示: {LoupeCameraAlias}";
    public string LoupeFreshnessText => FreshnessText(LoupeCameraAlias);
    public bool IsLoupeFreshnessVisible => IsLoupeImageVisible && !IsLoupeSourceLive;

    /// <summary>Where the target sits within <see cref="LoupeCropRect"/>, as a 0..1 fraction
    /// of the crop's own width/height. Equal to the crop's center (0.5, 0.5) except when the
    /// target is near a frame edge and the crop had to be clamped to stay inside the source
    /// frame — at which point the reticle drawn inside the loupe should shift off-center to
    /// stay accurate, instead of silently pretending the target is still centered.</summary>
    public double LoupeMarkerRelativeX
    {
        get
        {
            var image = LoupeBaseImage;
            var cropRect = LoupeCropRect;
            return image is null || cropRect is null
                ? 0.5
                : ComputeMarkerRelative(TargetX, image.PixelWidth, cropRect.Value.X, cropRect.Value.Width);
        }
    }

    public double LoupeMarkerRelativeY
    {
        get
        {
            var image = LoupeBaseImage;
            var cropRect = LoupeCropRect;
            return image is null || cropRect is null
                ? 0.5
                : ComputeMarkerRelative(TargetY, image.PixelHeight, cropRect.Value.Y, cropRect.Value.Height);
        }
    }

    /// <summary>拡大エリア内にターゲット□の枠線を出すかどうか。切り出しはポインタ位置を
    /// 中心にするので、ターゲットが切り出し範囲の外にあることがある。範囲外のときに枠線を
    /// 端へ張り付けて描くと、そこにターゲットがあるように見えてしまうため出さない。</summary>
    public bool IsLoupeMarkerVisible
    {
        get
        {
            var image = LoupeBaseImage;
            var cropRect = LoupeCropRect;
            if (image is null || cropRect is null)
            {
                return false;
            }

            var crop = cropRect.Value;
            var targetPixelX = TargetX * image.PixelWidth;
            var targetPixelY = TargetY * image.PixelHeight;
            return targetPixelX >= crop.X && targetPixelX <= crop.X + crop.Width &&
                   targetPixelY >= crop.Y && targetPixelY <= crop.Y + crop.Height;
        }
    }

    private static double ComputeMarkerRelative(double targetFraction, int imageExtent, int cropOrigin, int cropExtent)
    {
        if (cropExtent <= 0)
        {
            return 0.5;
        }

        var targetPixel = targetFraction * imageExtent;
        return Math.Clamp((targetPixel - cropOrigin) / cropExtent, 0.0, 1.0);
    }

    // --- Alignment guide overlays and tilt reading (issue #32): grid/トンボ/overlap-band/safe-
    // margin stage overlays and a bottom-of-stage ROLL tilt readout, both purely advisory per
    // docs/OPERATOR_UI_SPEC.md's 設置ガイドオーバーレイと傾き読み値 section. Detection runs
    // through DocumentTiltDetector, a pure BitmapSource->double? function. Neither the overlay
    // toggle state nor the detected angle is ever read by RebuildReadiness/RecalculateAvailability
    // or folded into CanCapture — the常時禁止 "原稿エッジ検出・傾き読み値による撮影可否の判定と
    // 自動補正への接続" is enforced structurally by never wiring these properties into that path. ---

    /// <summary>方眼グリッド overlay toggle. Off by default — a newly introduced guide layer the
    /// operator opts into, not a change to any pre-existing stage display.</summary>
    public bool IsGridOverlayEnabled
    {
        get => _isGridOverlayEnabled;
        set { if (SetProperty(ref _isGridOverlayEnabled, value)) OnPropertyChanged(nameof(IsGridOverlayVisible)); }
    }

    /// <summary>トンボ（四隅＋辺中央の合わせマーク） overlay toggle. Off by default, same
    /// reasoning as <see cref="IsGridOverlayEnabled"/>.</summary>
    public bool IsTombOverlayEnabled
    {
        get => _isTombOverlayEnabled;
        set { if (SetProperty(ref _isTombOverlayEnabled, value)) OnPropertyChanged(nameof(IsTombOverlayVisible)); }
    }

    /// <summary>重複帯 overlay toggle. On by default: the band display already existed
    /// unconditionally before this issue made it toggleable
    /// (<see cref="StageCompositeOverlapBandText"/>), so the default preserves that existing
    /// behavior instead of silently hiding something operators already relied on.</summary>
    public bool IsOverlapBandOverlayEnabled
    {
        get => _isOverlapBandOverlayEnabled;
        set { if (SetProperty(ref _isOverlapBandOverlayEnabled, value)) OnPropertyChanged(nameof(IsOverlapBandVisible)); }
    }

    /// <summary>安全マージン（SAFE MARGIN 枠） overlay toggle. Off by default, same reasoning as
    /// <see cref="IsGridOverlayEnabled"/>.</summary>
    public bool IsSafeMarginOverlayEnabled
    {
        get => _isSafeMarginOverlayEnabled;
        set { if (SetProperty(ref _isSafeMarginOverlayEnabled, value)) OnPropertyChanged(nameof(IsSafeMarginOverlayVisible)); }
    }

    /// <summary>表示(V)メニューの「傾き読み値の表示」トグル（issue #34）。ステージ下部の傾き
    /// 読み値常駐行（#32で追加済み）自体の表示・非表示だけを切り替える — 検出結果や許容範囲の
    /// 判定ロジックには一切触れない、純粋な表示トグル。</summary>
    public bool IsTiltReadingVisible
    {
        get => _isTiltReadingVisible;
        set => SetProperty(ref _isTiltReadingVisible, value);
    }

    public bool IsGridOverlayVisible => IsGridOverlayEnabled && !IsStageProcessingPlaceholder;
    public bool IsTombOverlayVisible => IsTombOverlayEnabled && !IsStageProcessingPlaceholder;
    public bool IsSafeMarginOverlayVisible => IsSafeMarginOverlayEnabled && !IsStageProcessingPlaceholder;

    /// <summary>構図グリッドの列数。ステージ表示領域をこの数でちょうど等分する。
    /// 原稿サイズや割り付けは案件ごとに違うため、3分割固定にはしない。</summary>
    public int GridColumns
    {
        get => _gridColumns;
        set
        {
            var clamped = ClampGridDivision(value);
            var changed = SetProperty(ref _gridColumns, clamped);
            if (changed)
            {
                OnPropertyChanged(nameof(GridDivisionText));
                OnPropertyChanged(nameof(GridSettingsToggleAutomationName));
            }
            else if (clamped != value)
            {
                // 範囲外の入力を丸めた結果が今の値と同じだと変更通知が出ず、
                // 入力欄には拒否したはずの値が残ってしまう。丸めたことを必ず返す。
                OnPropertyChanged(nameof(GridColumns));
            }
        }
    }

    /// <summary>構図グリッドの行数。<see cref="GridColumns"/> の対。</summary>
    public int GridRows
    {
        get => _gridRows;
        set
        {
            var clamped = ClampGridDivision(value);
            var changed = SetProperty(ref _gridRows, clamped);
            if (changed)
            {
                OnPropertyChanged(nameof(GridDivisionText));
                OnPropertyChanged(nameof(GridSettingsToggleAutomationName));
            }
            else if (clamped != value)
            {
                OnPropertyChanged(nameof(GridRows));
            }
        }
    }

    public string GridDivisionText => $"{GridColumns} × {GridRows}";
    // The button face reads "グリッド <列数> × <行数>"; the spoken name starts with the same words.
    public string GridSettingsToggleAutomationName => $"グリッド {GridDivisionText} 設定を開く 列数と行数の指定";

    /// <summary>入力欄からの直接指定を受けるため、範囲外はここで丸める（1未満・24超は作らない）。</summary>
    private static int ClampGridDivision(int value) => Math.Clamp(value, MinGridDivision, MaxGridDivision);

    public void ApplyGridPreset(int division)
    {
        GridColumns = division;
        GridRows = division;
        IsGridOverlayEnabled = true;
    }

    /// <summary>ステージ下部に一時的に出す通知。3.2秒で自然に消える。</summary>
    public string NoticeText
    {
        get => _noticeText;
        private set
        {
            if (SetProperty(ref _noticeText, value))
            {
                OnPropertyChanged(nameof(IsNoticeVisible));
            }
        }
    }

    public bool IsNoticeVisible => !string.IsNullOrEmpty(NoticeText);

    /// <summary>通知の種別。"ok" は完了、"warn" は注意。色はXAML側でトークンへ解決する。</summary>
    public string NoticeKind
    {
        get => _noticeKind;
        private set => SetProperty(ref _noticeKind, value);
    }

    /// <summary>通知を出す。世代番号で上書きを判定するので、連続して出しても
    /// 古い通知のタイマーが新しい通知を消してしまうことはない。</summary>
    public void Notify(string text, bool succeeded)
    {
        NoticeKind = succeeded ? "ok" : "warn";
        NoticeText = text;
        var generation = ++_noticeGeneration;
        _ = DismissNoticeAsync(generation);
    }

    private async Task DismissNoticeAsync(int generation)
    {
        try
        {
            await Task.Delay(NoticeVisibleMilliseconds, _lifetimeToken).ConfigureAwait(true);
        }
        catch (OperationCanceledException)
        {
            return;
        }

        if (_noticeGeneration == generation)
        {
            NoticeText = string.Empty;
        }
    }

    /// <summary>表示設定の一括リセット。誤操作で構図やピント表示が消えると撮り直しになるため、
    /// 1回目で確認待ちにし、2回目の押下で確定する。3秒放置で解除。</summary>
    public bool IsResetArmed
    {
        get => _isResetArmed;
        private set
        {
            if (SetProperty(ref _isResetArmed, value))
            {
                OnPropertyChanged(nameof(ResetButtonText));
                OnPropertyChanged(nameof(ResetButtonAutomationName));
            }
        }
    }

    public string ResetButtonText => IsResetArmed ? "もう一度で初期化" : "リセット";
    public string ResetButtonAutomationName => ResetButtonText + " 表示設定のリセット 2回押しで確定";

    private void RequestResetView()
    {
        if (!IsResetArmed)
        {
            IsResetArmed = true;
            var generation = ++_resetArmGeneration;
            _ = DisarmResetAsync(generation);
            return;
        }

        _resetArmGeneration++;
        IsResetArmed = false;
        GridColumns = DefaultGridDivision;
        GridRows = DefaultGridDivision;
        IsGridOverlayEnabled = false;
        IsTombOverlayEnabled = false;
        IsSafeMarginOverlayEnabled = false;
        IsOverlapBandOverlayEnabled = true;
        IsTiltReadingVisible = true;
        SelectedLoupeZoom = LoupeZoom100;
        Notify("表示設定を初期状態へ戻しました（撮影データは変えていません）", true);
    }

    private async Task DisarmResetAsync(int generation)
    {
        try
        {
            await Task.Delay(ResetArmedMilliseconds, _lifetimeToken).ConfigureAwait(true);
        }
        catch (OperationCanceledException)
        {
            return;
        }

        if (_resetArmGeneration == generation)
        {
            IsResetArmed = false;
        }
    }

    /// <summary>保存したファイルの控え。保存を押して実際に出力できたときだけ増える
    /// （自動保存はしないので、ここが増えていれば操作者が保存したということ）。</summary>
    public ObservableCollection<SavedFileViewModel> SavedFiles { get; } = [];

    public bool HasSavedFiles => SavedFiles.Count > 0;

    // The rows above are a short list of the latest files; this counts every file saved in the session (#469: the text showed the
    // length of the list and stood still at its cap from the next save on).
    private int _savedFileCount;

    public string SavedFileCountText => $"このセッション {_savedFileCount} 件";

    private void RecordSavedFile(string path)
    {
        if (string.IsNullOrWhiteSpace(path) || path == "未実行")
        {
            return;
        }

        if (SavedFiles.Any(saved => string.Equals(saved.Path, path, StringComparison.OrdinalIgnoreCase)))
        {
            return;
        }

        SavedFiles.Insert(0, new SavedFileViewModel(DateTime.Now.ToString("HH:mm", CultureInfo.InvariantCulture), path));
        _savedFileCount++;
        while (SavedFiles.Count > MaxSavedFileRows)
        {
            SavedFiles.RemoveAt(SavedFiles.Count - 1);
        }

        OnPropertyChanged(nameof(HasSavedFiles));
        OnPropertyChanged(nameof(SavedFileCountText));
    }

    /// <summary>Combines the new #32 toggle with the pre-existing
    /// <see cref="StageCompositeApplicable"/> gate the band's Border already used, so turning the
    /// toggle off actually hides it instead of being overridden by the older binding.</summary>
    public bool IsOverlapBandVisible => IsOverlapBandOverlayEnabled && StageCompositeApplicable;

    /// <summary>The SIMULATED live camera's most recently rendered frame — the same "preview
    /// only, never original/stitch input" source the stage image bindings already read from
    /// (<see cref="StageSingleLiveImage"/>/<see cref="StageCompositeLiveImage"/>), reused here so
    /// the tilt reading always reflects "Live View frameからの原稿エッジ検出" per
    /// docs/OPERATOR_UI_SPEC.md, and only ever reflects the live camera — never a frozen still.</summary>
    private BitmapSource? CurrentLiveTiltSourceImage =>
        IsLiveViewActive && _lastLiveFrames.TryGetValue(SelectedCamera, out var liveFrame) ? liveFrame.Image : null;

    /// <summary>The detected in-plane rotation (ROLL) of the live camera's current frame, or
    /// null when there is nothing to detect from — not live, no frame yet, or
    /// <see cref="DocumentTiltDetector"/> itself could not find the document
    /// (<see cref="TiltRollDegreesText"/>'s 検出不能 case). This property and everything derived
    /// from it are read-only display data: nothing in this VM feeds it back into
    /// <see cref="CanCapture"/>, <see cref="RebuildReadiness"/>, or any other readiness/capture
    /// path (docs/OPERATOR_UI_SPEC.md's 常時禁止).</summary>
    public double? TiltRollDegrees => DocumentTiltDetector.DetectRollDegrees(CurrentLiveTiltSourceImage);

    public string TiltRollDegreesText => TiltRollDegrees is { } degrees ? $"傾き {degrees:F2}°" : "傾き 検出不能";

    /// <summary>Operator-entered tolerance, typed as free text (issue #32's "設定手段は簡素な
    /// 入力" — a menu-based settings surface is #34's scope). Deliberately starts empty/unset:
    /// the issue's own contract text says "許容値は設定値とし、初期値の決定は実装時に操作者へ
    /// 確認する（勝手に既定値を作らない）" — with no operator available to ask during this
    /// automated implementation, leaving it unset is the compliant choice docs/OPERATOR_UI_SPEC.md
    /// itself allows ("本仕様では既定値を定めない"), not a stand-in default value.</summary>
    public string TiltToleranceInputText
    {
        get => _tiltToleranceInputText;
        set
        {
            var trimmed = value?.Trim() ?? string.Empty;
            if (trimmed.Length == 0)
            {
                if (SetProperty(ref _tiltToleranceInputText, trimmed))
                {
                    _tiltToleranceDegrees = null;
                    OnPropertyChanged(nameof(TiltToleranceDegrees));
                    OnPropertyChanged(nameof(TiltToleranceChipText));
                }
                return;
            }

            if (double.TryParse(trimmed, NumberStyles.Float, CultureInfo.InvariantCulture, out var parsed) && parsed >= 0)
            {
                if (SetProperty(ref _tiltToleranceInputText, trimmed))
                {
                    _tiltToleranceDegrees = parsed;
                    OnPropertyChanged(nameof(TiltToleranceDegrees));
                    OnPropertyChanged(nameof(TiltToleranceChipText));
                }
                return;
            }

            // Reject: re-announce the last accepted value so the TextBox reverts, matching the
            // rejection pattern used elsewhere in this VM (e.g. SelectedSimulatedFramePattern).
            OnPropertyChanged(nameof(TiltToleranceInputText));
        }
    }

    public double? TiltToleranceDegrees => _tiltToleranceDegrees;

    /// <summary>The 許容範囲チップ text. While unset, this deliberately shows only "許容値未設定"
    /// and never a 許容内/超過 judgment — docs/OPERATOR_UI_SPEC.md: "許容値は設定値とし、本仕様
    /// では既定値を定めない" together with issue #32's "未設定の間はチップに『許容値未設定』と表示
    /// し、判定（許容内/超過）を出さない". Once the operator sets a tolerance, this chip does
    /// describe whether the current reading sits inside it — but purely as display text on this
    /// VM's own properties; it is never read by CanCapture or any readiness path, so it stays a
    /// guide-only annotation, not the Go/NoGo judgment (which remains ReadinessSnapshot's alone).</summary>
    public string TiltToleranceChipText
    {
        get
        {
            if (TiltToleranceDegrees is not { } tolerance)
            {
                return "許容値未設定";
            }

            return TiltRollDegrees is { } degrees
                ? $"許容 ±{tolerance:F2}° 内 / {(Math.Abs(degrees) <= tolerance ? "許容内" : "許容超過")}"
                : $"許容 ±{tolerance:F2}° 内 / 検出不能のため判定不可";
        }
    }

    // --- Focus panel (issue #31): AF execution, MF stepping, focus peaking, and per-camera
    // fixed-state chips. UI and SIMULATED (fake backend) only, per #35 Option A — the panel is
    // disabled with a shown reason whenever the DualCamera flow's execution environment is
    // HardwareDual (real hardware pending human-gate approval), regardless of the operating
    // mode selected. No real AF/MF command is ever sent; every result below is derived from
    // this shell's own SIMULATED state (target position, blur radius of the last live-ticked
    // frame). ---

    /// <summary>False whenever the DualCamera flow was composed against real hardware
    /// (<see cref="DualCameraExecutionEnvironment.HardwareDual"/>) — mirrors the same check
    /// <see cref="BannerText"/> uses. The focus panel is a 撮影系操作 per docs/OPERATOR_UI_SPEC.md
    /// and must stay invisible/disabled here until a hardware-required Issue and human gate
    /// approve real AF/MF wiring (#35 Option A); this VM never reaches that approval, so the
    /// gate here is unconditional for HardwareDual.</summary>
    public bool IsFocusPanelAvailable =>
        _dualCameraFlow?.ExecutionEnvironment != DualCameraExecutionEnvironment.HardwareDual;

    /// <summary>Show the placeholder on hardware routes without the capture-stage focus panel.</summary>
    public bool IsFocusPanelUnavailable => !IsFocusPanelAvailable && !IsWpdCaptureStageVisible;

    public string FocusPanelUnavailableReason => IsWpdRoute
        ? WpdFocusUnavailableText
        : "実機モードでは、承認までフォーカスパネルを無効表示とします（fail-closed）。UIとSIMULATEDだけを先行実装しており、実機へのAF・MFコマンド配線はhardware-requiredの別Issueとhuman gate承認後にだけ有効化します。";

    /// <summary>The camera the focus panel operates on — always the camera currently in Live
    /// View, since SIMULATED contrast AF (like the real D810 capability table) only makes sense
    /// while Live View is streaming.</summary>
    public string FocusPanelCameraAlias => IsWpdRoute ? WpdFocusTargetText : SelectedCamera;

    /// <summary>Which camera alias physically owns the target reticle's current position, under
    /// a fixed left-half=CAM-A / right-half=CAM-B document split. This is deliberately NOT
    /// <see cref="IsTargetOnLiveSide"/>: that property is screen-column-relative (whichever
    /// alias is live is always drawn in the left column, so X&lt;0.5 always means "the column
    /// currently showing the live feed" and does not change when the live alias is switched) —
    /// using it here would make the one-click switch button never actually resolve the block
    /// (switching cameras would leave the target on the same screen-column-relative side).
    /// This property instead anchors the split to a fixed alias, mirroring the physical rig
    /// fact that CAM-A/CAM-B each cover a fixed half of the document regardless of which one
    /// currently has Live View open. ※要確認: like <see cref="IsTargetOnLiveSide"/>, this is a
    /// placeholder proxy for the real A0 layout geometry (#29/#32); Architect should confirm
    /// the fixed-alias split (rather than the live-relative one) is the correct reading for AF
    /// domain gating once that geometry lands.</summary>
    private string TargetDomainCameraAlias => TargetX < 0.5 ? "CAM-A" : "CAM-B";

    /// <summary>True when the shared target reticle (issue #30) sits in a document half owned
    /// by the camera that is not currently live (see <see cref="TargetDomainCameraAlias"/>). AF
    /// cannot aim at a domain the live camera cannot see, so AF execution is disabled and a
    /// one-click switch-to-live button for the owning camera is offered instead. Always false in
    /// SingleCamera mode, where there is only one camera and no domain split.</summary>
    public bool IsFocusTargetOutsideLiveCameraDomain =>
        !IsSingleCameraMode && !string.Equals(TargetDomainCameraAlias, SelectedCamera, StringComparison.Ordinal);

    public bool ShowSwitchLiveCameraButton => IsFocusPanelAvailable && IsFocusTargetOutsideLiveCameraDomain;

    public bool ShowAutoFocusButton => IsFocusPanelAvailable && !IsFocusTargetOutsideLiveCameraDomain;

    public string SwitchLiveCameraButtonText => $"{TargetDomainCameraAlias} live に切替";
    public string SwitchLiveCameraButtonAutomationName =>
        SwitchLiveCameraButtonText + " 共通ターゲット□が非ライブ側カメラの担当域にあります ワンクリックでライブ表示を切り替え 自動では切り替えません";

    /// <summary>Base gate shared by AF and MF: the focus panel must be available (see
    /// <see cref="IsFocusPanelAvailable"/>), Live View must actually be streaming (contrast AF
    /// and MF stepping both operate on the live camera), no other lock (busy / in-flight AF /
    /// the Capturing-Stitching processing placeholder) may be active.</summary>
    public bool CanUseFocusPanel => IsFocusPanelAvailable && IsLiveViewActive && !IsBusy && !IsAutoFocusRunning && CanAdjustTarget;

    public bool CanExecuteAutoFocus => CanUseFocusPanel && !IsFocusTargetOutsideLiveCameraDomain;

    /// <summary>Mirrors <see cref="CanSelectCamera"/>'s UiState condition exactly (rather than
    /// <see cref="CanAdjustTarget"/>'s looser one) because <see cref="SwitchLiveCameraToTargetDomain"/>
    /// relies on <c>SelectedCamera</c>'s own setter succeeding once Live View is stopped — if
    /// this were true while <see cref="CanSelectCamera"/> could still be false (e.g. UiState is
    /// Review with Live View re-enabled ahead of a new capture), the camera switch would
    /// silently no-op. Also requires <see cref="CanUseLiveView"/> directly: the switch writes
    /// <see cref="IsLiveViewActive"/> straight through (bypassing <see cref="ToggleLiveViewCommand"/>'s
    /// own CanExecute check), so this is the only thing stopping it from turning Live View back
    /// on while it is blocked (e.g. <c>CameraStateRequiresInspection</c>).</summary>
    public bool CanSwitchLiveCameraToTargetDomain =>
        IsFocusPanelAvailable && !IsSingleCameraMode && !IsBusy && !IsAutoFocusRunning && CanUseLiveView &&
        IsFocusTargetOutsideLiveCameraDomain &&
        UiState is not (OperatorUiState.Capturing or OperatorUiState.Stitching or OperatorUiState.Review or OperatorUiState.FailedPartial or OperatorUiState.Degraded);

    public bool IsAutoFocusRunning
    {
        get => _isAutoFocusRunning;
        private set
        {
            if (SetProperty(ref _isAutoFocusRunning, value))
            {
                OnPropertyChanged(nameof(CanOpenHistoricalReview));
                RaiseFocusPanelProperties();
            }
        }
    }

    public string FocusResultText => _lastFocusResult is { } result
        ? $"{(result.Success ? "合焦OK" : "合焦NG")} / {result.CameraAlias} / {result.ExecutedAt:HH:mm:ss} / □ ({result.TargetX:F2}, {result.TargetY:F2})"
        : "AF未実行";

    /// <summary>SIMULATED contract hook for issue #33's future "撮影+AF" action-zone button:
    /// #33 can call <see cref="RecordPreCaptureAutoFocusOutcome"/> immediately before starting a
    /// capture to record whether pre-capture AF ran and its outcome, giving the eventual
    /// capture flow a typed result to write into its journal (AF実行の有無と結果) and to
    /// fail-closed before opening the shutter if AF did not converge. This VM never calls it
    /// itself and never gates capture on it — wiring an actual "撮影+AF" button, running AF for
    /// each required camera in sequence, and stopping before the shutter on NG is #33's scope
    /// (see issue #31's 対象外: "「撮影」「撮影+AF」ボタン自体の設置（#33）").</summary>
    public FocusExecutionResult? LastPreCaptureAutoFocusResult { get; private set; }

    public void RecordPreCaptureAutoFocusOutcome(FocusExecutionResult result)
    {
        LastPreCaptureAutoFocusResult = result ?? throw new ArgumentNullException(nameof(result));
        OnPropertyChanged(nameof(LastPreCaptureAutoFocusResult));
    }

    public double FocusPositionValue =>
        _focusPositionValues.TryGetValue(SelectedCamera, out var value) ? value : DefaultFocusPositionValue;

    public string FocusPositionText => $"{FocusPositionValue:F0} / 100（相対値・無次元・read-only表示）";

    public string CameraAFocusStatusText => FormatFocusChip("CAM-A");
    public string CameraBFocusStatusText => FormatFocusChip("CAM-B");

    private string FormatFocusChip(string alias) =>
        $"{alias}: {(_focusFixed.TryGetValue(alias, out var fixedState) && fixedState ? "固定済" : "未固定")}";

    public bool IsPeakingEnabled
    {
        get => _isPeakingEnabled;
        private set
        {
            if (SetProperty(ref _isPeakingEnabled, value))
            {
                OnPropertyChanged(nameof(PeakingButtonText));
                OnPropertyChanged(nameof(PeakingButtonAutomationName));
                RaiseStageFrameProperties();
            }
        }
    }

    public string PeakingButtonText => IsPeakingEnabled ? "ピーキング OFF" : "ピーキング ON";
    public string PeakingButtonAutomationName =>
        PeakingButtonText + " ライブ画像のピントが合った縁を強調 プレビューだけで保存画像には影響しない";

    /// <summary>Preview-only edge-highlight overlay (see <see cref="FocusPeakingOverlayRenderer"/>)
    /// for the stage's single-live full-frame image. Null whenever peaking is off or no base
    /// image exists — never computed unless <see cref="IsPeakingEnabled"/>, so the per-tick cost
    /// is zero while the toggle is off.</summary>
    public BitmapSource? StageSingleLivePeakingOverlay =>
        IsPeakingEnabled ? FocusPeakingOverlayRenderer.BuildOverlay(StageSingleLiveImage) : null;
    public bool IsStageSingleLivePeakingOverlayVisible => StageSingleLivePeakingOverlay is not null;

    public BitmapSource? StageCompositeLivePeakingOverlay =>
        IsPeakingEnabled ? FocusPeakingOverlayRenderer.BuildOverlay(StageCompositeLiveImage) : null;
    public bool IsStageCompositeLivePeakingOverlayVisible => StageCompositeLivePeakingOverlay is not null;

    public BitmapSource? LoupePeakingOverlay =>
        IsPeakingEnabled ? FocusPeakingOverlayRenderer.BuildOverlay(LoupeImage) : null;
    public bool IsLoupePeakingOverlayVisible => LoupePeakingOverlay is not null;

    private async Task ExecuteAutoFocusAsync()
    {
        if (!CanExecuteAutoFocus)
        {
            return;
        }

        var alias = SelectedCamera;
        var targetX = TargetX;
        var targetY = TargetY;
        IsAutoFocusRunning = true;
        StatusMessage = $"{alias}: AF実行中です（AFエリア＝□ {targetX:F2}, {targetY:F2}）。";
        try
        {
            await Task.Delay(TimeSpan.FromMilliseconds(150), _lifetimeToken).ConfigureAwait(true);
        }
        catch (OperationCanceledException) when (_lifetimeToken.IsCancellationRequested)
        {
            IsAutoFocusRunning = false;
            return;
        }

        var blurRadius = _lastLiveFrameBlurRadius.TryGetValue(alias, out var radius) ? radius : 0.0;
        var success = blurRadius <= SharpBlurRadiusThreshold;
        _lastFocusResult = new FocusExecutionResult(alias, success, DateTimeOffset.Now, targetX, targetY);
        if (success)
        {
            _focusFixed[alias] = true;
            StatusMessage = $"{alias}: AF実行完了 — 合焦OK。原稿撮影の運用方針どおり撮影前固定として扱います。";
        }
        else
        {
            StatusMessage = $"{alias}: AF実行完了 — 合焦NGです（ボケ→合焦遷移パターンの遷移中に実行されました）。再実行してください。";
        }

        OnPropertyChanged(nameof(FocusResultText));
        OnPropertyChanged(nameof(CameraAFocusStatusText));
        OnPropertyChanged(nameof(CameraBFocusStatusText));
        RebuildReadiness(preserveOutcomeState: true);
        IsAutoFocusRunning = false;
    }

    /// <summary>Issue #33's "撮影+AF" 従ボタン: runs a SIMULATED pre-capture AF check for every
    /// camera <see cref="CurrentCapturePlan"/> requires (A→B順, per docs/OPERATOR_UI_SPEC.md's
    /// 標準操作順 5), then — only if every camera converges — calls the unchanged existing capture
    /// entry point (<see cref="RunCaptureAsync"/>) exactly as the primary <see cref="CaptureCommand"/>
    /// does. AF is deliberately prepended in front of the existing flow rather than woven into it
    /// (a scoped simplification directed by the issue's own contract text: "撮影シーケンス・合成
    /// ロジック自体を変更しない…AF段を前置してから既存フローを呼ぶ構造にする"), so the spec's more
    /// precise technical description — this AF runs after each camera's own Live View stop, as a
    /// phase-detection AF — is intentionally not modeled: this method's AF stage runs once, before
    /// the (unmodified) flow performs its own single Live View stop. Any convergence failure stops
    /// here with no shutter ever fired (fail-closed, no automatic retry) and never reaches
    /// <see cref="RunCaptureAsync"/>.</summary>
    private async Task RunCaptureWithAutoFocusAsync(string scenario)
    {
        if (!CanCaptureWithAutoFocus)
        {
            return;
        }

        var capturePlan = CurrentCapturePlan;
        _isPreCaptureAutoFocusRunning = true;
        RaisePreCaptureAutoFocusGateProperties();
        var allFocused = true;
        try
        {
            StatusMessage = "撮影+AF: 撮影直前AFを実行しています。合焦を確認するまでシャッターは切りません。";
            var afSummaries = new List<string>();
            foreach (var alias in capturePlan.RequiredCameraAliases)
            {
                try
                {
                    await Task.Delay(TimeSpan.FromMilliseconds(150), _lifetimeToken).ConfigureAwait(true);
                }
                catch (OperationCanceledException) when (_lifetimeToken.IsCancellationRequested)
                {
                    return;
                }

                var afResult = SimulatePreCaptureAutoFocus(alias);
                RecordPreCaptureAutoFocusOutcome(afResult);
                afSummaries.Add($"{alias}:{(afResult.Success ? "合焦OK" : "合焦NG")}");
                OnPropertyChanged(nameof(FocusResultText));
                OnPropertyChanged(nameof(CameraAFocusStatusText));
                OnPropertyChanged(nameof(CameraBFocusStatusText));

                if (!afResult.Success)
                {
                    allFocused = false;
                    CaptureResult = $"未実行（{alias} 撮影直前AF NG）";
                    TechnicalDetail = $"error code: PreCaptureAutoFocusFailed / camera: {alias} / capture calls: 0 / automatic retry count: 0 / 撮影+AF: {string.Join(" / ", afSummaries)}";
                    StatusMessage = $"撮影+AF: {alias}の撮影直前AFが合焦しなかったため、シャッターを実行せず撮影失敗（再開不可）で停止しました。{NoRetryMessage(capturePlan)}";
                    UiState = OperatorUiState.FailedPartial;
                    break;
                }
            }

            if (allFocused)
            {
                TechnicalDetail = $"error code: なし / 撮影+AF: {string.Join(" / ", afSummaries)}";
            }
        }
        finally
        {
            _isPreCaptureAutoFocusRunning = false;
            RaisePreCaptureAutoFocusGateProperties();
            RebuildReadiness(preserveOutcomeState: !allFocused);
        }

        if (allFocused)
        {
            await RunCaptureAsync(scenario).ConfigureAwait(true);
        }
    }

    /// <summary>SIMULATED stand-in for the 撮影+AF pre-capture phase-detection AF check (docs/
    /// OPERATOR_UI_SPEC.md 標準操作順 5): unlike <see cref="ExecuteAutoFocusAsync"/> (contrast AF,
    /// which requires <paramref name="alias"/> to currently be the live-streaming camera), this
    /// does not require Live View to be active on <paramref name="alias"/> — matching the spec's
    /// description of this AF running after Live View has stopped. It reuses whatever blur radius
    /// was last recorded for that alias while it *was* live (defaulting to sharp/0 — this shell's
    /// existing "no data recorded means sharp" convention — when the camera was never live-ticked),
    /// so the same 合焦NG scenario used for the Focus panel's "AF実行" button (the blur-to-focus
    /// ramp pattern on the live camera) also exercises a 撮影+AF failure.</summary>
    private FocusExecutionResult SimulatePreCaptureAutoFocus(string alias)
    {
        var blurRadius = _lastLiveFrameBlurRadius.TryGetValue(alias, out var radius) ? radius : 0.0;
        var success = blurRadius <= SharpBlurRadiusThreshold;
        var result = new FocusExecutionResult(alias, success, DateTimeOffset.Now, TargetX, TargetY);
        _lastFocusResult = result;
        if (success)
        {
            _focusFixed[alias] = true;
        }
        return result;
    }

    private void StepFocus(double delta)
    {
        if (!CanUseFocusPanel)
        {
            return;
        }

        var alias = SelectedCamera;
        var current = _focusPositionValues.TryGetValue(alias, out var value) ? value : DefaultFocusPositionValue;
        var updated = Math.Clamp(current + delta, MinFocusPositionValue, MaxFocusPositionValue);
        _focusPositionValues[alias] = updated;
        // A manual nudge after AF invalidates the "AF実行後に固定" assumption until re-confirmed.
        _focusFixed[alias] = false;
        OnPropertyChanged(nameof(FocusPositionValue));
        OnPropertyChanged(nameof(FocusPositionText));
        OnPropertyChanged(nameof(CameraAFocusStatusText));
        OnPropertyChanged(nameof(CameraBFocusStatusText));
        StatusMessage = $"{alias}: MFステップ {(delta > 0 ? "+" : string.Empty)}{delta:F0} を適用しました（相対値 {updated:F0}/100）。";
        RebuildReadiness(preserveOutcomeState: true);
    }

    /// <summary>Explicit, one-click operator action (never automatic — see docs/OPERATOR_UI_SPEC.md's
    /// 常時禁止 "ターゲット□位置によるLive Viewカメラの自動切替"): stops Live View for the
    /// currently selected camera, selects the other camera, then restarts Live View for it, so
    /// a single click actually lands on the camera whose domain the target reticle sits in.</summary>
    private void SwitchLiveCameraToTargetDomain()
    {
        if (!CanSwitchLiveCameraToTargetDomain)
        {
            return;
        }

        var targetAlias = TargetDomainCameraAlias;
        StatusMessage = $"{targetAlias} のライブ表示へ切り替えます（操作者の明示クリックのみ・自動切替ではありません）。";
        IsLiveViewActive = false;
        SelectedCamera = targetAlias;
        IsLiveViewActive = true;
    }

    private void RaiseFocusPanelProperties()
    {
        OnPropertyChanged(nameof(FocusPanelCameraAlias));
        OnPropertyChanged(nameof(IsFocusTargetOutsideLiveCameraDomain));
        OnPropertyChanged(nameof(ShowSwitchLiveCameraButton));
        OnPropertyChanged(nameof(ShowAutoFocusButton));
        OnPropertyChanged(nameof(SwitchLiveCameraButtonText));
        OnPropertyChanged(nameof(SwitchLiveCameraButtonAutomationName));
        OnPropertyChanged(nameof(CanUseFocusPanel));
        OnPropertyChanged(nameof(CanExecuteAutoFocus));
        OnPropertyChanged(nameof(CanSwitchLiveCameraToTargetDomain));
        OnPropertyChanged(nameof(FocusPositionValue));
        OnPropertyChanged(nameof(FocusPositionText));
        OnPropertyChanged(nameof(CanCaptureWithAutoFocus));
        OnPropertyChanged(nameof(IsCaptureWithAutoFocusUnavailableReasonVisible));
        OnPropertyChanged(nameof(CaptureWithAutoFocusUnavailableReason));
        NotifyAllCommands();
    }

    /// <summary>Refreshes every binding gated by <see cref="_isPreCaptureAutoFocusRunning"/> or
    /// <see cref="_isCaptureStarting"/> — called when issue #33's "撮影+AF" pre-capture AF gate starts
    /// and ends, and when the capture-start latch (GitHub Issue #254) is set and released, mirroring how
    /// <see cref="IsBusy"/>'s own setter refreshes the equivalent set of dependent bindings.</summary>
    private void RaisePreCaptureAutoFocusGateProperties()
    {
        OnPropertyChanged(nameof(CanOpenHistoricalReview));
        OnPropertyChanged(nameof(CanCapture));
        OnPropertyChanged(nameof(CanCaptureWithAutoFocus));
        OnPropertyChanged(nameof(IsCaptureWithAutoFocusUnavailableReasonVisible));
        OnPropertyChanged(nameof(CaptureWithAutoFocusUnavailableReason));
        OnPropertyChanged(nameof(CaptureAvailabilityText));
        OnPropertyChanged(nameof(ReadyStatusChipText));
        OnPropertyChanged(nameof(CaptureDisabledReason));
        OnPropertyChanged(nameof(CanChangeOperatingMode));
        OnPropertyChanged(nameof(CanSelectCamera));
        OnPropertyChanged(nameof(CanChangeCaptureRecoveryOnlyApproval));
        NotifyAllCommands();
    }

    // Stage frame wiring: preview-only images sourced from the SIMULATED live view frame
    // pump (see Simulated/). Every one of these falls back to null/false — and the
    // existing text placeholders stay visible — when no pump was injected or no frame has
    // arrived yet, so the headless ViewModel tests that construct this class without a pump
    // keep behaving exactly as before.
    public BitmapSource? StageSingleLiveImage =>
        IsLiveViewActive && string.Equals(SelectedCamera, StageSingleLiveAlias, StringComparison.Ordinal) &&
        _lastLiveFrames.TryGetValue(StageSingleLiveAlias, out var singleLiveFrame)
            ? singleLiveFrame.Image
            : null;
    public bool IsStageSingleLiveImageVisible => IsStageSingleLiveMode && StageSingleLiveImage is not null;
    public bool IsStageSingleLivePlaceholderVisible => IsStageSingleLiveMode && StageSingleLiveImage is null;

    public BitmapSource? StageCompositeLiveImage =>
        IsLiveViewActive && _lastLiveFrames.TryGetValue(StageCompositeLiveAlias, out var compositeLiveFrame)
            ? compositeLiveFrame.Image
            : null;
    public bool IsStageCompositeLiveImageVisible => StageCompositeApplicable && StageCompositeLiveImage is not null;
    public bool IsStageCompositeLivePlaceholderVisible => StageCompositeApplicable && StageCompositeLiveImage is null;

    /// <summary>The still alias never receives live frames directly (Live View is
    /// one-camera-at-a-time); this is simply the last frame captured while that alias was
    /// selected, frozen in place — the "非ライブ側は最終フレームの静止画" contract.</summary>
    public BitmapSource? StageCompositeStillImage =>
        _lastLiveFrames.TryGetValue(StageCompositeStillAlias, out var compositeStillFrame) ? compositeStillFrame.Image : null;
    public bool IsStageCompositeStillImageVisible => StageCompositeApplicable && StageCompositeStillImage is not null;
    public bool IsStageCompositeStillPlaceholderVisible => StageCompositeApplicable && StageCompositeStillImage is null;

    public string StatusMessage { get => _statusMessage; private set => SetProperty(ref _statusMessage, value); }
    public string TechnicalDetail { get => _technicalDetail; private set => SetProperty(ref _technicalDetail, value); }
    public string LastTransactionId { get => _lastTransactionId; private set => SetProperty(ref _lastTransactionId, value); }
    public string CaptureResult { get => _captureResult; private set => SetProperty(ref _captureResult, value); }
    public string StitchResult { get => _stitchResult; private set => SetProperty(ref _stitchResult, value); }
    public string ExportResult { get => _exportResult; private set => SetProperty(ref _exportResult, value); }
    public string RetainedOriginals { get => _retainedOriginals; private set => SetProperty(ref _retainedOriginals, value); }
    public string LastStitchJobId { get => _lastStitchJobId; private set => SetProperty(ref _lastStitchJobId, value); }
    public string LastExportPath { get => _lastExportPath; private set => SetProperty(ref _lastExportPath, value); }
    public int TransactionStartCount { get => _transactionStartCount; private set => SetProperty(ref _transactionStartCount, value); }
    /// <summary>GitHub Issue #226: result of the dedicated CaptureRecoveryOnly raw-original
    /// export, kept separate from <see cref="ExportResult"/> — that field already reports the
    /// automatic save into the fixed Camera Agent transaction folder
    /// (<see cref="OutputDirectory"/>), which is a different event from this explicit,
    /// operator-chosen additional copy.</summary>
    public string CaptureRecoveryOnlyExportResult { get => _captureRecoveryOnlyExportResult; private set => SetProperty(ref _captureRecoveryOnlyExportResult, value); }

    public string FixedLocalExportDirectory
    {
        get => _fixedLocalExportDirectory;
        set
        {
            if (CanChangeExportDirectory && SetProperty(ref _fixedLocalExportDirectory, value?.Trim() ?? string.Empty))
            {
                OnPropertyChanged(nameof(OutputDirectory));
                OnPropertyChanged(nameof(CanExport));
                NotifyAllCommands();
            }
        }
    }

    /// <summary>GitHub Issue #226: the operator-chosen local folder for the CaptureRecoveryOnly
    /// byte-identical original export. Kept separate from <see cref="FixedLocalExportDirectory"/>
    /// (see <see cref="CanChangeCaptureRecoveryOnlyExportDirectory"/>).</summary>
    public string CaptureRecoveryOnlyExportDirectory => _captureRecoveryOnlyExportDirectory;

    public string CaptureRecoveryOnlyExportDirectoryDisplay => string.IsNullOrWhiteSpace(_captureRecoveryOnlyExportDirectory)
        ? "未選択 — 「選択…」からフォルダを選んでください"
        : _captureRecoveryOnlyExportDirectory;

    /// <summary>Mirrors <see cref="ChangeExportDirectory"/>'s folder-picker validation (reject
    /// network shares/removable media/reparse points, this-PC-only) for the CaptureRecoveryOnly
    /// original export folder.</summary>
    public void ChangeCaptureRecoveryOnlyExportDirectory(string folder)
    {
        if (!CanChangeCaptureRecoveryOnlyExportDirectory || string.IsNullOrWhiteSpace(folder))
        {
            return;
        }

        // A relative path or a drive-relative path ("C:foo") would be silently resolved against
        // the process's current directory/drive by GetFullPath, so it is refused before any
        // normalization. The folder dialog always returns a fully-qualified path.
        if (!Path.IsPathFullyQualified(folder))
        {
            RejectCaptureRecoveryOnlyExportDirectory("export folder is not a fully-qualified path: " + folder);
            return;
        }

        string normalized;
        try
        {
            normalized = Path.GetFullPath(folder);
            WindowsLocalPathGuard.EnsureExistingChainIsLocalAndNotReparse(normalized);
            Directory.CreateDirectory(normalized);
            WindowsLocalPathGuard.EnsureExistingChainIsLocalAndNotReparse(normalized);
        }
        catch (Exception exception) when (exception is IOException or ArgumentException or NotSupportedException or UnauthorizedAccessException or InvalidDataException)
        {
            RejectCaptureRecoveryOnlyExportDirectory(exception.Message);
            return;
        }

        _captureRecoveryOnlyExportDirectory = normalized;
        SetCaptureRecoveryOnlyExportFolderError(string.Empty);
        OnPropertyChanged(nameof(CaptureRecoveryOnlyExportDirectory));
        OnPropertyChanged(nameof(CaptureRecoveryOnlyExportDirectoryDisplay));
        RaiseCaptureRecoveryOnlyExportStateChanged();
        NotifyAllCommands();
        Notify("原画像の保存先を設定しました", true);
    }

    // The operator sees only the plain-language guidance; the exception text stays in the
    // technical detail. The guidance stays under the folder field until a folder is accepted,
    // because the toast alone disappears while the field still shows the old folder.
    private void RejectCaptureRecoveryOnlyExportDirectory(string technicalReason)
    {
        TechnicalDetail += $"\ncapture_recovery_only_export_folder_rejected: {technicalReason}";
        SetCaptureRecoveryOnlyExportFolderError(BuildCaptureRecoveryOnlyExportFolderRejectedText(
            _captureRecoveryOnlyExportDirectory));
        Notify(CaptureRecoveryOnlyExportFolderRejectedNoticeText, false);
    }

    /// <summary>One line shown under the export folder field after a rejected folder choice;
    /// empty until a choice is rejected and again after the next accepted choice.</summary>
    public string CaptureRecoveryOnlyExportFolderError => _captureRecoveryOnlyExportFolderError;

    public bool HasCaptureRecoveryOnlyExportFolderError => _captureRecoveryOnlyExportFolderError.Length > 0;

    private void SetCaptureRecoveryOnlyExportFolderError(string text)
    {
        if (SetProperty(ref _captureRecoveryOnlyExportFolderError, text, nameof(CaptureRecoveryOnlyExportFolderError)))
        {
            OnPropertyChanged(nameof(HasCaptureRecoveryOnlyExportFolderError));
        }
    }

    internal static string BuildCaptureRecoveryOnlyExportFolderRejectedText(string currentFolder) =>
        "選んだフォルダは保存先にできませんでした。" +
        (string.IsNullOrWhiteSpace(currentFolder)
            ? "保存先はまだ選ばれていません。"
            : $"保存先は {currentFolder} のままです。") +
        "このPCの内蔵ドライブ（例: C: や D:）にあるフォルダを選んでください。" +
        "ネットワーク上のフォルダ、USB メモリ、ショートカット先のフォルダは使えません。";

    internal const string CaptureRecoveryOnlyExportFolderRejectedNoticeText =
        "選んだフォルダは保存先にできませんでした。理由は保存先の欄の下をご覧ください。";

    public string ProfileText => IsCaptureRecoveryOnlyMode
        ? "撮影・回収のみ / 合成保留 / A0品質未承認"
        : IsWpdRoute
        ? WpdProfileText
        : $"{_readiness.Profile.ProfileId} / v{_readiness.Profile.Version} / 期限 {_readiness.Profile.ExpiresOn:yyyy-MM-dd}";
    public string OutputDirectory => IsCaptureRecoveryOnlyMode
        ? (string.IsNullOrWhiteSpace(_captureRecoveryOnlyTransactionDirectory)
            ? _captureRecoveryOnlyWorkflow!.TransactionRoot
            : _captureRecoveryOnlyTransactionDirectory)
        : IsWpdCaptureStageVisible ? "合成の採用後に、このPCの内蔵ドライブへ書き出せます"
        : IsWpdRoute
        ? WpdOutputDirectoryText
        : _dualCameraFlow is not null && !IsSingleCameraMode
        ? (string.IsNullOrWhiteSpace(FixedLocalExportDirectory) ? "未選択 — 「選択…」からフォルダを選んでください" : FixedLocalExportDirectory)
        : _readiness.OutputDirectory;
    public string OutputDirectoryLabel => IsCaptureRecoveryOnlyMode
        ? (string.IsNullOrWhiteSpace(_captureRecoveryOnlyTransactionDirectory)
            ? "アプリ内の保管場所（撮影ごとに作成）"
            : "アプリ内の保管場所（自動・変更不可）")
        : IsWpdRoute ? WpdOutputDirectoryLabel : "保存先（このPC内のフォルダのみ）";

    // CaptureRecoveryOnly saves the captured originals into the app's own store automatically.
    // The result grid labels say so, to keep it apart from the explicit export panel.
    public string ExportResultLabel => IsCaptureRecoveryOnlyMode ? "アプリ内の保管" : "保存";
    public string ExportPathLabel => IsCaptureRecoveryOnlyMode ? "保管場所" : "出力先";

    /// <summary>フォルダ選択ダイアログで選ばれた保存先を受け取る。ネットワーク共有・
    /// リムーバブルメディア・reparse point 先はここで弾く。撮り終えてから保存に失敗すると
    /// 撮り直しになるので、選んだ時点で判定して理由を返す。</summary>
    public void ChangeExportDirectory(string folder)
    {
        if (!CanChangeExportDirectory || string.IsNullOrWhiteSpace(folder))
        {
            return;
        }

        string normalized;
        try
        {
            normalized = Path.GetFullPath(folder);
            WindowsLocalPathGuard.EnsureExistingChainIsLocalAndNotReparse(normalized);
        }
        catch (Exception exception) when (exception is IOException or ArgumentException or NotSupportedException or UnauthorizedAccessException or InvalidDataException)
        {
            Notify("この場所は保存先にできません: " + exception.Message, false);
            return;
        }

        FixedLocalExportDirectory = normalized;
        Notify("保存先を設定しました", true);
    }
    public string CameraAStatus => IsCaptureRecoveryOnlyMode
        ? "実機状態は未判定（機体照合で確認）"
        : IsWpdRoute
        ? WpdCameraRowText
        : FormatCamera(_readiness.Cameras.Single(camera => camera.Alias == "CAM-A"), CurrentCapturePlan.RequiredCameraAliases.Contains("CAM-A"));
    public string CameraBStatus => IsCaptureRecoveryOnlyMode
        ? "実機状態は未判定（機体照合で確認）"
        : IsWpdRoute
        ? WpdCameraRowText
        : FormatCamera(_readiness.Cameras.Single(camera => camera.Alias == "CAM-B"), CurrentCapturePlan.RequiredCameraAliases.Contains("CAM-B"));
    public string SetupStatusText => IsCaptureRecoveryOnlyMode
        ? "撮影・回収のみ（設置品質は未判定）"
        : IsWpdRoute ? WpdSetupStatusText : _readiness.Setup.Summary;
    public string CorrectionText => IsCaptureRecoveryOnlyMode
        ? "自動補正は行いません"
        : IsWpdRoute
        ? WpdCorrectionText
        : _readiness.Setup.PlannedCorrections.Count == 0 ? "予定補正なし" : string.Join(" / ", _readiness.Setup.PlannedCorrections);
    public string PhysicalAdjustmentText => IsCaptureRecoveryOnlyMode
        ? "固定リグ・A0品質は別途確認"
        : IsWpdRoute
        ? WpdPhysicalAdjustmentText
        : _readiness.Setup.PhysicalAdjustments.Count == 0 ? "物理調整なし" : string.Join(" / ", _readiness.Setup.PhysicalAdjustments);
    public string BlockerText => WpdCaptureStage is { } captureStage ? captureStage.CaptureReason : IsWpdRoute
        ? WpdBlockerText
        : FormatNotices(OperatorWarningSeverity.Blocker, "撮影を止める要因はありません");
    public string CautionText => IsCaptureRecoveryOnlyMode
        ? "合成・A0品質・実シャッター同期は未承認です。フォーカスはこの画面では判定しません。"
        : IsWpdRoute
        ? WpdCautionText
        : FormatNotices(OperatorWarningSeverity.Caution, "注意する点はありません");
    public string InfoText => IsCaptureRecoveryOnlyMode
        ? "機体照合画面のLive Viewは割当確認専用です。保存されるのは撮影した原画像（合成なし）です。"
        : IsWpdRoute
        ? WpdInfoText
        : FormatNotices(OperatorWarningSeverity.Info, "原画像はPCに保持 ／ ライブ表示は原画像ではありません ／ 2台のシャッター時刻差は保証しません");
    // CaptureRecoveryOnly builds the ordinary flow on the same product root, so an ordinary
    // response-unknown transaction left by an older build is restored into the ordinary flow too.
    // That state belongs to the ordinary same-ID recovery only; CaptureRecoveryOnly gates on its own
    // workflow (HasRecoverableCaptureRecoveryOnlyTransaction), and must still require the operator's
    // approval and the pre-capture binding re-verification (GitHub Issue #253).
    private bool HasRecoverableHardwareDualTransaction =>
        !IsCaptureRecoveryOnlyMode && HasOrdinaryResponseUnknownTransaction;

    // The ordinary HardwareDual flow's response-unknown transaction, as reported by the flow itself.
    // Both the ordinary same-ID recovery and the CaptureRecoveryOnly new-capture blocker read it here.
    private bool HasOrdinaryResponseUnknownTransaction => TryGetOrdinaryResponseUnknownTransactionId(out _);

    private bool TryGetOrdinaryResponseUnknownTransactionId(out Guid transactionId)
    {
        if (!IsSingleCameraMode &&
            _dualCameraFlow is
            {
                ExecutionEnvironment: DualCameraExecutionEnvironment.HardwareDual,
                Current: { FailureCode: DualCameraFailureCode.AgentResponseUnknown } current,
            })
        {
            transactionId = current.TransactionId;
            return true;
        }

        transactionId = Guid.Empty;
        return false;
    }

    private bool HasRecoverableCaptureRecoveryOnlyTransaction =>
        IsCaptureRecoveryOnlyMode && _captureRecoveryOnlyWorkflow!.HasPendingRecovery;

    // GitHub Issue #256: the ordinary response-unknown transaction above is the only record that the
    // shutter may have fired in an older ordinary session. CaptureRecoveryOnly cannot recover it (its own
    // workflow does not know it), and must not discard it, so it only blocks NEW captures here. CaptureRecoveryOnly's
    // own same-ID recovery is not affected: it is gated by HasRecoverableCaptureRecoveryOnlyTransaction.
    // When the ordinary flow itself is unavailable it cannot report that record at all (its Current is always empty),
    // so the absence of a report proves nothing: new captures are blocked on the safe side instead.
    private bool OrdinaryFlowBlocksNewCapture =>
        IsCaptureRecoveryOnlyMode && (HasOrdinaryResponseUnknownTransaction || IsOrdinaryFlowStateUnverifiable);

    private bool IsOrdinaryFlowStateUnverifiable =>
        !IsSingleCameraMode &&
        _dualCameraFlow is
        {
            ExecutionEnvironment: DualCameraExecutionEnvironment.HardwareDual,
            IsAvailable: false,
        };

    internal static string BuildUnconfirmedOrdinaryTransactionBlockerText(Guid transactionId) =>
        "前回の通常撮影" +
        (transactionId == Guid.Empty ? string.Empty : $"（撮影ID {transactionId:N}）") +
        "の結果が確定していないため、新しい撮影はできません。新しい撮影は開始していません。" +
        "この記録は消さずに残しています。結果の確認は通常の二台撮影の画面で行うため、技術担当者に連絡してください。";

    internal const string OrdinaryFlowUnverifiableBlockerText =
        "通常の二台撮影側の状態を確認できないため、前回の撮影の結果が確定しているか分からず、新しい撮影はできません。" +
        "新しい撮影は開始していません。記録は変更していません。技術担当者に連絡してください。";

    /// <summary>True while pressing the main button only re-checks the stored transaction ID. It
    /// follows the routing of <see cref="RunCaptureAsync"/>: CaptureRecoveryOnly mode asks its
    /// workflow, every other dual mode asks the ordinary HardwareDual flow.</summary>
    private bool IsMainButtonRecheckingSameTransaction =>
        IsCaptureRecoveryOnlyMode
            ? HasRecoverableCaptureRecoveryOnlyTransaction
            : HasRecoverableHardwareDualTransaction;

    // 新規撮影は、必要な機体照合が Ready になるまで開始できない。Single へのフォールバックも
    // 無い——未確定の binding で 2 台を撮ると、片方の本体の画像がもう片方の alias として
    // 記録され、後から誰も判別できない（ADR-0025）。
    // ordinary HardwareDual の同一撮影ID読み直しは既存host契約どおりbinding gate対象外。
    // CaptureRecoveryOnlyは再起動後の新しいAgentがbinding pipeから始まるため、同一ID照会だけでも
    // CAM-A/Bを再割当してcapture hostへactivationしなければならない（新規撮影は送らない）。
    // The WPD route shows the live view only. The first term keeps every capture path closed there, including the
    // same-ID re-read below, which reads a record root shared with the SDK route. Only a later stage may lift it.
    // The WPD start-up branch of InitializeAsync does not take the earlier records into the screen state, and so
    // skips the check made when they are taken in. When this term is lifted for the WPD route, take the records in
    // at start-up and run that check again first.
    public bool CanCapture => !IsWpdRoute && !IsSingleCameraModeBarredByEnvironment && !_historicalReviewOpen && !_isPreCaptureAutoFocusRunning && !_isCaptureStarting &&
        (HasRecoverableHardwareDualTransaction ||
        (HasRecoverableCaptureRecoveryOnlyTransaction &&
         (!DualBinding.IsRequired || DualBinding.IsReady) &&
         _availability.Capture.Allowed) ||
        ((!DualBinding.IsRequired || DualBinding.IsReady) &&
        _availability.Capture.Allowed &&
        (IsCaptureRecoveryOnlyMode
            ? CaptureRecoveryOnlyNewCaptureConditionsMet
            : IsSingleCameraMode || _dualCameraFlow is null ||
            (_dualCameraFlow.IdentitySnapshot.IsReady &&
             (_dualCameraFlow.ExecutionEnvironment != DualCameraExecutionEnvironment.HardwareDual ||
              _hardwareDualRequestProvider is not null)))));

    /// <summary>True when the single-camera mode is in effect in a hardware dual environment other than
    /// CaptureRecoveryOnly. That mode only runs the simulated transaction, which takes no picture, so no capture may
    /// start on it. The mode is not selectable there (<see cref="CanChangeOperatingMode"/>); this term keeps capture
    /// closed even if a value got in some other way. CaptureRecoveryOnly has its own gates and is left as it was.</summary>
    private bool IsSingleCameraModeBarredByEnvironment =>
        IsHardwareDualEnvironment && !IsCaptureRecoveryOnlyMode && IsSingleCameraMode;

    internal const string SingleCameraNotAvailableOnHardwareText =
        "実機を使う構成では、1台構成の撮影はできません。撮影は開始していません。";

    // GitHub Issue #254: 新規撮影に進むために CaptureRecoveryOnly が満たすべき条件。CanCapture と、
    // Agent 応答待ちの後の再確認（AbortCaptureStartIfConditionsChanged）が、この同じ式を共有する。
    // 再確認は文言を選ぶために条件を個別にも確かめ、最後にこの式で取りこぼしを拾う。
    private bool CaptureRecoveryOnlyNewCaptureConditionsMet =>
        IsCaptureRecoveryOnlyMode && !IsSingleCameraMode && IsCaptureRecoveryOnlyOperatorApproved &&
        !OrdinaryFlowBlocksNewCapture &&
        _captureRecoveryOnlyFiveRunCoordinator?.HasStarted != true &&
        _captureRecoveryOnlyWorkflow!.CanStartNewCapture;

    internal const string CaptureStartingReasonText =
        "撮影の開始処理中です。機体照合とAgentの応答を待っています。完了までお待ちください。";

    public string CaptureDisabledReason => IsWpdRoute
        ? WpdCaptureNotYetReason
        : IsSingleCameraModeBarredByEnvironment
        ? SingleCameraNotAvailableOnHardwareText
        : _isPreCaptureAutoFocusRunning
        ? "撮影+AF: 各カメラの撮影直前AFを実行中です。完了までお待ちください。"
        : _isCaptureStarting && !IsBusy
        ? CaptureStartingReasonText
        : CanCapture
        ? IsMainButtonRecheckingSameTransaction
            ? IsCaptureRecoveryOnlyMode
                ? "この撮影IDの結果だけを再確認します。新しい撮影は始めません。"
                : "この撮影IDの結果を確認します。新しい撮影は始めません。結果がそろっていれば合成まで進みます。"
            : "準備完了。確認ダイアログなしで一度だけ開始します。"
        // 通常経路の未確定結果（#256）は、割当や承認では解消できない。先に出して無駄な操作をさせない。
        // CaptureRecoveryOnly 自身の同一ID照会は塞がないので、その間は従来の並びに任せる。
        : OrdinaryFlowBlocksNewCapture && !HasRecoverableCaptureRecoveryOnlyTransaction
            ? TryGetOrdinaryResponseUnknownTransactionId(out var unconfirmedTransactionId)
                ? BuildUnconfirmedOrdinaryTransactionBlockerText(unconfirmedTransactionId)
                : OrdinaryFlowUnverifiableBlockerText
        // binding が先に来る。identity が Pending でも、操作者にとっては「まず割当を終わらせる」
        // が次の一手なので、そちらを名指しする。
        : DualBinding.IsRequired && !DualBinding.IsReady
            ? "機体照合（CAM-A / CAM-B の割当）が未完了です — 撮影禁止"
        : HasRecoverableCaptureRecoveryOnlyTransaction
            ? _availability.Capture.DisabledReason
        : IsCaptureRecoveryOnlyMode && !IsCaptureRecoveryOnlyOperatorApproved
            ? "専用カード2枚が空であることと『撮影・回収のみ』の実行承認を確認してください — 撮影禁止"
        : _captureRecoveryOnlyFiveRunCoordinator?.HasStarted == true
            ? _captureRecoveryOnlyFiveRunEvidenceSaved
                ? "最大5組の受入系列は開始済みです。追加撮影せず証跡を確認して終了してください。"
                : "最大5組の受入系列は開始済みです。この系列ではもう撮影できません。アプリを終了してください。"
        : IsCaptureRecoveryOnlyMode && !_captureRecoveryOnlyWorkflow!.CanStartNewCapture
            ? $"CaptureRecoveryOnly開始条件を満たしていません: {_captureRecoveryOnlyWorkflow.NewCaptureBlocker} — 撮影禁止"
        : !IsCaptureRecoveryOnlyMode && !IsSingleCameraMode && _dualCameraFlow is not null && !_dualCameraFlow.IdentitySnapshot.IsReady
            ? $"2台の機体照合: {_dualCameraFlow.IdentitySnapshot.Status} — 撮影禁止"
            : !IsCaptureRecoveryOnlyMode && !IsSingleCameraMode && _dualCameraFlow?.ExecutionEnvironment == DualCameraExecutionEnvironment.HardwareDual &&
              _hardwareDualRequestProvider is null
                ? "HardwareDual approved profiles and explicit operator confirmations are unavailable — 撮影禁止"
            : _availability.Capture.DisabledReason;

    /// <summary>Issue #33 従ボタン「撮影+AF」のゲート。撮影可否そのものは<see cref="CanCapture"/>
    /// を完全に共有し、それに加えて#31の実機フォーカスゲート（<see cref="IsFocusPanelAvailable"/>）
    /// を要求する。HardwareDualでは常にfalseになり、#35 Option Aの「実機モードでは撮影+AFを実行不可」
    /// をこのVMの外へ一切コマンドを出さずに満たす。主ボタンが同じ撮影IDの結果を確認するだけの間
    /// （<see cref="IsMainButtonRecheckingSameTransaction"/>）は、撮影直前AFを前置する意味が無いので
    /// 押せない（#242）。</summary>
    public bool CanCaptureWithAutoFocus =>
        CanCapture && IsFocusPanelAvailable && !IsMainButtonRecheckingSameTransaction;

    /// <summary>主ボタンは押せる（<see cref="CanCapture"/>）のに「撮影+AF」だけが押せない場合（
    /// HardwareDualゲート、または主ボタンが結果確認だけを行っている間）に表示する、撮影+AF専用の理由行。
    /// 両方とも無効なときは共通の<see cref="CaptureDisabledReason"/> が既に理由を説明しているため、二重表示しない。</summary>
    public bool IsCaptureWithAutoFocusUnavailableReasonVisible => CanCapture && !CanCaptureWithAutoFocus;

    /// <summary>撮影+AFだけが押せない理由。実機モードの理由を優先し、それ以外で結果確認中のときは
    /// 主ボタンが撮影をしないことを理由にする。</summary>
    public string CaptureWithAutoFocusUnavailableReason =>
        IsFocusPanelAvailable && IsMainButtonRecheckingSameTransaction
            ? "撮影+AFは、主ボタンで同じ撮影IDの結果を確認し終えるまで使えません。"
            : FocusPanelUnavailableReason;
    /// <summary>カメラ(C)メニューの「identity状態」項目用（issue #34）の読み取り専用表示。
    /// <see cref="CaptureDisabledReason"/>が既に読んでいる同じ<see cref="IDualCameraProductFlow.IdentitySnapshot"/>
    /// を専用の表示文字列として公開するだけで、新しい業務ロジックは追加しない — 撮影失敗を
    /// 待たずにidentity状態を確認できるようにする目的のみ。</summary>
    public string DualCameraIdentityStatusText => IsWpdRoute
        ? WpdCameraCheckText
        : IsCaptureRecoveryOnlyMode
        ? $"同一Agent内の機体照合: {DualBinding.Phase} / 撮影引継ぎ: {(DualBinding.IsCaptureHostActivated ? "完了" : "未実施")}"
        : _dualCameraFlow is null
        ? "DualCamera未接続"
        : IsSingleCameraMode
            ? "1台構成のため対象外"
            : $"機体照合: {_dualCameraFlow.IdentitySnapshot.Status}（{_dualCameraFlow.IdentitySnapshot.ReasonCode}）";

    /// <summary>identity状態の項目の読み上げ名。表示文字列で始め、操作できない表示であることを続ける。</summary>
    public string DualCameraIdentityStatusAutomationName => DualCameraIdentityStatusText + " 読み取り専用の表示";

    public bool CanUseLiveView =>
        !IsHardwareDualEnvironment && !IsCaptureRecoveryOnlyMode && _availability.LiveView.Allowed;
    public bool CanExport => !IsCaptureRecoveryOnlyMode && _availability.Export.Allowed && WpdCaptureStage?.IsAdjustRemaking != true &&
        (_dualCameraFlow is null || IsSingleCameraMode || Directory.Exists(FixedLocalExportDirectory));
    /// <summary>GitHub Issue #226: enables the dedicated CaptureRecoveryOnly byte-identical
    /// original export. Requires a terminal, non-pending outcome with at least one app-verified
    /// original (Succeeded: two; FailedPartial with CAM-A retained: one) and an
    /// operator-chosen local export folder. A RecoveryPending outcome keeps no export source
    /// at all, and <see cref="HasRecoverableCaptureRecoveryOnlyTransaction"/> independently
    /// blocks the export while a same-ID recovery is outstanding.</summary>
    public bool CanExportCaptureRecoveryOnlyOriginals =>
        IsCaptureRecoveryOnlyMode && !IsBusy && !HasRecoverableCaptureRecoveryOnlyTransaction &&
        ResolveCaptureRecoveryOnlyExportSource() is not null &&
        !string.IsNullOrWhiteSpace(_captureRecoveryOnlyExportDirectory);

    internal const string CaptureRecoveryOnlyExportFolderNotChosenText =
        "先に『選択…』で保存先のフォルダを選んでください。";
    // The main button reads SameTransactionRecheckButtonText while this reason is shown. It sits
    // on the capture screen, which the result panel leaves through the "撮り直しの準備へ" button.
    internal const string CaptureRecoveryOnlyExportPendingText =
        "撮影結果がまだ確定していないため保存できません。「撮り直しの準備へ」で撮影画面に戻り、" +
        "「同じ撮影IDの結果を確認する」を押してください（新しい撮影はしません）。確認が終わると保存できます。";
    internal const string CaptureRecoveryOnlyExportNoResultYetText =
        "撮影が終わると、ここから原画像を保存できます。保存先のフォルダは今のうちに選んでおけます。";
    internal const string CaptureRecoveryOnlyExportNoOriginalsText =
        "この撮影では保存できる原画像がありません（カメラから画像を受け取れませんでした）。";
    internal const string CaptureRecoveryOnlyExportOtherBusyText = "処理中です。終わるまでお待ちください。";
    internal const string CaptureRecoveryOnlyExportUnconfirmedText =
        "撮影結果を確認できないため保存できません。技術担当者に連絡してください。";

    /// <summary>Why the original-export button is disabled, in plain language for the operator;
    /// empty while it is enabled (or outside CaptureRecoveryOnly).</summary>
    public string CaptureRecoveryOnlyExportDisabledReason
    {
        get
        {
            if (!IsCaptureRecoveryOnlyMode || CanExportCaptureRecoveryOnlyOriginals)
            {
                return string.Empty;
            }
            // While saving, the result field already says "saving"; a second line would repeat it.
            if (_isExportingCaptureRecoveryOnlyOriginals)
            {
                return string.Empty;
            }
            if (IsBusy)
            {
                return CaptureRecoveryOnlyExportOtherBusyText;
            }
            if (HasRecoverableCaptureRecoveryOnlyTransaction || _captureRecoveryOnlyExportSource?.RecoveryPending == true)
            {
                return CaptureRecoveryOnlyExportPendingText;
            }
            // No outcome yet (start-up, right after preparing a new capture, or before a
            // transaction ID exists) is a normal waiting state, not a problem.
            if (_captureRecoveryOnlyExportSource is null && _captureOutcome is null)
            {
                return CaptureRecoveryOnlyExportNoResultYetText;
            }
            if (_captureRecoveryOnlyExportSource is not { Originals.Count: > 0 })
            {
                return CaptureRecoveryOnlyExportNoOriginalsText;
            }
            if (ResolveCaptureRecoveryOnlyExportSource() is null)
            {
                return CaptureRecoveryOnlyExportUnconfirmedText;
            }
            return CaptureRecoveryOnlyExportFolderNotChosenText;
        }
    }

    public bool HasCaptureRecoveryOnlyExportDisabledReason =>
        !string.IsNullOrEmpty(CaptureRecoveryOnlyExportDisabledReason);

    /// <summary>True while the reason is a normal wait ("nothing captured yet", or a capture or
    /// save still running), which the screen shows in the muted style instead of the caution
    /// colour.</summary>
    public bool IsCaptureRecoveryOnlyExportDisabledReasonMuted =>
        string.Equals(
            CaptureRecoveryOnlyExportDisabledReason,
            CaptureRecoveryOnlyExportNoResultYetText,
            StringComparison.Ordinal) ||
        string.Equals(
            CaptureRecoveryOnlyExportDisabledReason,
            CaptureRecoveryOnlyExportOtherBusyText,
            StringComparison.Ordinal);

    public string CaptureRecoveryOnlyExportPanelTitle => "撮影した原画像の保存（合成はしていません）";

    public string CaptureRecoveryOnlyExportNote =>
        "CAM-A・CAM-B が撮った画像を、そのまま1枚ずつ保存します。つなぎ合わせた A0 画像ではありません。" +
        (IsCaptureRecoveryOnlyFiveRunMode ? "直前に撮影した1組を保存します。" : string.Empty);

    /// <summary>File names written by the last successful original export, one per line.</summary>
    public string CaptureRecoveryOnlyExportedFilesText => _captureRecoveryOnlyExportedFilesText;

    public bool HasCaptureRecoveryOnlyExportedFiles => _captureRecoveryOnlyExportedFilesText.Length > 0;

    private sealed record CaptureRecoveryOnlyExportSource(
        string TransactionId,
        string TransactionDirectory,
        IReadOnlyList<CanonicalJpegOriginal> Originals,
        bool RecoveryPending);

    private static CaptureRecoveryOnlyExportSource? BuildCaptureRecoveryOnlyExportSource(
        HardwareDualCaptureRecoveryOnlyExecution outcome) =>
        outcome.TransactionId == Guid.Empty
            ? null
            : new CaptureRecoveryOnlyExportSource(
                outcome.TransactionId.ToString("N"),
                outcome.TransactionDirectory,
                // A same-ID recovery that is still outstanding is not a final result: its
                // originals are shown but never kept as something exportable.
                outcome.RecoveryPending ? [] : outcome.Originals.ToArray(),
                outcome.RecoveryPending);

    /// <summary>Returns the export source only when it is usable: final (not RecoveryPending),
    /// one or two originals, and a transaction directory equal to the one derived again from the
    /// workflow's own transaction root and the transaction ID.</summary>
    private (CaptureRecoveryOnlyExportSource Source, string TransactionDirectory)? ResolveCaptureRecoveryOnlyExportSource()
    {
        var source = _captureRecoveryOnlyExportSource;
        if (source is null || source.RecoveryPending || source.Originals.Count is not (1 or 2) ||
            _captureRecoveryOnlyWorkflow is null || string.IsNullOrWhiteSpace(source.TransactionDirectory))
        {
            return null;
        }

        var derived = Path.GetFullPath(Path.Combine(_captureRecoveryOnlyWorkflow.TransactionRoot, source.TransactionId));
        return string.Equals(derived, Path.GetFullPath(source.TransactionDirectory), StringComparison.OrdinalIgnoreCase)
            ? (source, derived)
            : null;
    }

    private void RaiseCaptureRecoveryOnlyExportStateChanged()
    {
        OnPropertyChanged(nameof(CanExportCaptureRecoveryOnlyOriginals));
        OnPropertyChanged(nameof(CaptureRecoveryOnlyExportDisabledReason));
        OnPropertyChanged(nameof(HasCaptureRecoveryOnlyExportDisabledReason));
        OnPropertyChanged(nameof(IsCaptureRecoveryOnlyExportDisabledReasonMuted));
    }
    public bool CanRestitch => !IsCaptureRecoveryOnlyMode && _availability.Restitch.Allowed;
    /// <summary>The re-stitch button belongs to the ordinary two-camera path only. CaptureRecoveryOnly
    /// never stitches and one-camera mode has nothing to stitch, so the button is not shown there
    /// instead of sitting disabled under another one (#242).</summary>
    public bool IsRestitchButtonVisible => !IsCaptureRecoveryOnlyMode && !IsSingleCameraMode;
    // _initializationFailed が立っている間は PrepareNewCapture 自体をブロックする。
    // durable journal を一度も読めていない状態で見た目だけ Ready に戻さないための
    // ラッチ（issue #142/PR #152 レビュー指摘・要修正2）。
    private bool _historyInitializationComplete;
    private bool _historicalReviewOpen;

    // Binding Ready can still own a native preview session. Until closure is
    // independently represented, history is available only before binding begins.
    // The live-only route opens no history window: that window can write an adoption of a result of the other routes.
    public bool CanOpenHistoricalReview => !IsWpdRoute && _historyInitializationComplete && !_initializationFailed &&
        !_historicalReviewOpen && !IsBusy && !IsLiveViewActive && !IsAutoFocusRunning &&
        !_isPreCaptureAutoFocusRunning && !_isCaptureStarting && !_cameraInspectionRequired && !IsCaptureRecoveryOnlyMode &&
        !DualBinding.IsBusy && !DualBinding.IsShutdownBlocked && !DualBinding.IsCaptureHostActivated &&
        DualBinding.Phase == DualBindingPhase.NotStarted &&
        UiState is OperatorUiState.AwaitingSafetyAck or OperatorUiState.NotReady or
            OperatorUiState.Ready or OperatorUiState.ReadyWithCorrection or OperatorUiState.Review;

    internal bool TryBeginHistoricalReview()
    {
        if (!CanOpenHistoricalReview) return false;
        _historicalReviewOpen = true;
        IsBusy = true;
        return true;
    }

    internal void EndHistoricalReview()
    {
        if (!_historicalReviewOpen) return;
        _historicalReviewOpen = false;
        IsBusy = false;
    }

    internal void ObserveHistoricalAcceptance(OperatorReviewRecord accepted)
    {
        if (accepted.State != "Accepted") throw new ArgumentException("Only verified acceptance may be observed.");
        _recoveredPendingReviews = _recoveredPendingReviews.Where(item => item.ResultId != accepted.ResultId).ToArray();
        _historicalAcceptanceNotice = $"起動時の未確認履歴：残り {_recoveredPendingReviews.Count} 件。履歴を開いて最新の一覧を確認できます。";
        if (_currentReviewRecord is null)
        {
            _reviewStatusText = "履歴から採用を記録しました。次の撮影は自動開始しません。";
            RaiseReviewProperties();
            return;
        }
        if (_currentReviewRecord is not { } current || current.ResultId != accepted.ResultId ||
            current.TransactionId != accepted.TransactionId || current.ReviewKind != accepted.ReviewKind)
        {
            RaiseReviewProperties();
            return;
        }
        _currentReviewRecord = accepted;
        _acceptedReviewCandidate = null;
        _reviewStatusText = "履歴から採用を記録しました。次の撮影は自動開始しません。";
        RaiseReviewProperties();
    }

    // An Accepted record whose save threw may already be durable. Until the
    // operator explicitly confirms that same result again, leaving this screen
    // would hide the only result that can resolve the ambiguous write.
    public bool CanPrepareNewCapture => !IsWpdCaptureStageVisible && _availability.PrepareNewCapture.Allowed &&
        !_initializationFailed && _acceptedReviewCandidate is null;
    /// <summary>人による採用は、今回の成功済み結果を Pending として耐久記録できた後だけ許可する。
    /// 起動時に見つけた未確認記録は、画像を再検証していないためここから採用できない。</summary>
    public bool CanAcceptReview => !IsBusy && UiState == OperatorUiState.Review &&
        _currentReviewRecord is { State: "Pending" } current &&
        string.Equals(current.ResultId, CurrentReviewResultId, StringComparison.Ordinal) &&
        string.Equals(current.TransactionId, LastTransactionId, StringComparison.Ordinal) &&
        ReviewImageAvailable && IsCurrentResultReviewable();
    private string _historicalAcceptanceNotice = string.Empty;
    public string ReviewStatusText => string.IsNullOrEmpty(_historicalAcceptanceNotice)
        ? _reviewStatusText : _reviewStatusText + "\n" + _historicalAcceptanceNotice;
    public IReadOnlyList<string> ReviewImageOptions =>
        [.. new[] { ("合成結果", "stitched"), ("左原画像", "CAM-A"), ("右原画像", "CAM-B") }
            .Where(item => _reviewImagePaths.TryGetValue(item.Item2, out var path) && File.Exists(path))
            .Select(item => item.Item1)];
    public string SelectedReviewImage
    {
        get => _selectedReviewImage;
        set
        {
            if (ReviewImageOptions.Contains(value, StringComparer.Ordinal) && SetProperty(ref _selectedReviewImage, value))
            {
                OnPropertyChanged(nameof(ReviewImagePath));
                OnPropertyChanged(nameof(ReviewImageAvailable));
                OnPropertyChanged(nameof(IsReviewImageUnavailable));
                OnPropertyChanged(nameof(CanAcceptReview));
            }
        }
    }
    public string? ReviewImagePath => _reviewImagePaths.TryGetValue(ReviewImageKey, out var path) && File.Exists(path) ? path : null;
    public bool ReviewImageAvailable => ReviewImagePath is not null;
    public bool IsReviewImageUnavailable => !ReviewImageAvailable;
    public string ReviewPrimaryActionText => IsCaptureRecoveryOnlyMode || IsSingleCameraMode
        ? "原画像を確認して次へ"
        : "採用して次へ";
    // The spoken name starts with the visible label (WCAG 2.5.3) and then says what the button does.
    public string ReviewPrimaryActionAutomationName =>
        ReviewPrimaryActionText + " 人の確認を記録後のみ撮影準備へ進む";
    public string PrepareNewCaptureText => "撮り直しの準備へ";
    public string PrepareNewCaptureAutomationName => PrepareNewCaptureText + " 旧原画像をアプリ内に保管したまま撮影を開始しない";
    public bool CanOpenMaintenance => !IsCaptureRecoveryOnlyMode && _availability.OpenMaintenance.Allowed;

    private CapturePlan CurrentCapturePlan => IsSingleCameraMode ? CapturePlan.Single(SelectedCamera) : CapturePlan.Dual();
    private string ReviewImageKey => SelectedReviewImage switch
    {
        "左原画像" => "CAM-A",
        "右原画像" => "CAM-B",
        _ => "stitched",
    };
    private string CurrentReviewResultId => _stitchOutcome?.Succeeded == true && LastStitchJobId != "未実行"
        ? LastStitchJobId : LastTransactionId;

    public async Task InitializeAsync(CancellationToken cancellationToken)
    {
        _lifetimeToken = cancellationToken;
        UiState = OperatorUiState.CheckingReadiness;
        StatusMessage = "未完了の記録を検査中です。自動再開はしません。";
        IsBusy = true;
        try
        {
            var recovered = await _transactionService.InitializeAsync(cancellationToken).ConfigureAwait(true);
            if (_operatorReviewStore is not null)
            {
                var reviews = await _operatorReviewStore.LoadAsync(cancellationToken).ConfigureAwait(true);
                _recoveredPendingReviews = reviews.Where(review => review.State == "Pending").ToArray();
                var acceptedCount = reviews.Count(review => review.State == "Accepted");
                _reviewStatusText = IsWpdRoute
                    ? BuildWpdRecordsText(acceptedCount, _recoveredPendingReviews.Count)
                    : _recoveredPendingReviews.Count == 0
                    ? $"過去の採用済み結果 {acceptedCount}件を確認（未確認なし）"
                    : $"未確認の結果 {_recoveredPendingReviews.Count}件、採用済み {acceptedCount}件を検出: " +
                      string.Join(", ", _recoveredPendingReviews.Select(review => review.ResultId)) +
                      "（ファイル → 未採用の履歴から合成結果を確認・採用できます）";
                OnPropertyChanged(nameof(ReviewStatusText));
            }
            if (recovered.Count > 0 && IsWpdRoute)
            {
                // The earlier incomplete captures belong to the routes that capture. The live-only screen does not
                // adopt them as its own state or show their ids; the count stays in the technical detail.
                // This branch also skips the check that ApplyCaptureResult runs on the records, which latches
                // _initializationFailed. CanCapture is closed for this route, so nothing depends on it yet. Before
                // opening capture on this route, take the records in here and run that check again.
                TechnicalDetail += $"\nearlier incomplete captures on record: {recovered.Count}";
                UiState = OperatorUiState.AwaitingSafetyAck;
                StatusMessage = WpdLiveOnlyStartMessage;
            }
            else if (recovered.Count > 0)
            {
                ApplyCaptureResult(recovered[^1]);
                UiState = OperatorUiState.FailedPartial;
                StatusMessage = $"撮影失敗（再開不可）の撮影ID {recovered.Count}件を検出しました。同じ撮影IDは再開しません。";
            }
            else
            {
                UiState = OperatorUiState.AwaitingSafetyAck;
                StatusMessage = "物理シャッターを操作せず、他のカメラアプリを使わないことへ同意してください。";
            }
        }
        catch (Exception exception) when (exception is not OperationCanceledException and not OutOfMemoryException)
        {
            // HardwareSingleCameraViewModel.InitializeAsync の fail-closed catch に倣う
            // （issue #142 症状3）。_transactionService.InitializeAsync は journal 破損時に
            // InvalidDataException 等を投げうるため、ここで確実に捕捉しユーザーへ状態を
            // 伝える。黙って握り潰さず、新規撮影は禁止のまま停止する。
            //
            // _initializationFailed を立てるのは、UiState=FailedPartial だけだと
            // PrepareNewCapture が1クリックで CheckingReadiness→RebuildReadiness 経由の
            // 見た目上の Ready に戻ってしまうため（PrepareNewCaptureAsync は
            // _transactionService.InitializeAsync を再実行しない）。durable journal を
            // 一度も読めていない以上、このラッチで再起動までブロックし続ける
            // （PR #152 レビュー指摘・要修正2）。
            UiState = OperatorUiState.FailedPartial;
            _initializationFailed = true;
            StatusMessage = IsWpdRoute
                ? WpdRecordsUnreadableText
                : "起動時の状態確認に失敗しました。fail-closedのため新規撮影はできません。";
            if (IsWpdRoute)
            {
                // The live-only screen shows no result band, so the status message is not on screen there. The
                // record line is the one place that can tell the person the earlier records were not read.
                _reviewStatusText = WpdRecordsUnreadableText;
                OnPropertyChanged(nameof(ReviewStatusText));
            }
            TechnicalDetail = $"error code: {exception.GetType().Name} / {exception.Message}";
        }
        finally
        {
            _historyInitializationComplete = !cancellationToken.IsCancellationRequested && !_initializationFailed;
            IsBusy = false;
            RebuildReadiness(preserveOutcomeState: recoveredStateShouldRemain());
        }

        bool recoveredStateShouldRemain() => UiState == OperatorUiState.FailedPartial;
    }

    /// <summary>
    /// 新しい経路の Agent を起動する（ライブは始めない）。画面を開いたあと 1 回だけ呼ぶ。
    /// 新しい経路でない時は何もしない。
    /// </summary>
    public Task InitializeWpdLiveStageAsync(CancellationToken cancellationToken) =>
        WpdCaptureStage is { } captureStage
            ? captureStage.InitializeAsync(cancellationToken)
            : WpdLiveStage is { } stage
            ? stage.InitializeAsync(cancellationToken)
            : WpdCompositeStage is { } compositeStage ? compositeStage.InitializeAsync(cancellationToken) : Task.CompletedTask;

    private void AcceptSafety()
    {
        SafetyAcknowledged = true;
        StatusMessage = IsWpdCaptureStageVisible
            ? "排他使用へ同意しました。"
            : IsWpdRoute
            ? WpdLiveOnlyConsentedMessage
            : "排他使用へ同意しました。撮影できる状態かを確認しました。";
        RebuildReadiness(preserveOutcomeState: UiState == OperatorUiState.FailedPartial);
    }

    private void DeclineSafety()
    {
        StatusMessage = "同意しなかったため撮影は禁止されています。閲覧と終了のみ可能です。";
        // 閲覧はできるようモーダルを畳む。撮影が禁止されたままであることは
        // タイトルバーの未同意表示と Blocker が示し続ける。
        _consentOverlayDismissed = true;
        OnPropertyChanged(nameof(IsConsentOverlayVisible));
        UiState = OperatorUiState.AwaitingSafetyAck;
    }

    private void ShowConsent()
    {
        _consentOverlayDismissed = false;
        OnPropertyChanged(nameof(IsConsentOverlayVisible));
    }

    private async Task RunCaptureAsync(string scenario)
    {
        if (!CanCapture)
        {
            return;
        }

        // GitHub Issue #254: 最初の await より前に、同期で「撮影開始中」のラッチを立てる。これ以降は
        // 撮影処理が終わる（例外・拒否で抜ける場合を含む）まで CanCapture が偽になり、実行承認も変えられない。
        // ラッチは try の中で立てる。通知中に例外が出ても finally で必ず戻す。
        try
        {
            _isCaptureStarting = true;
            RaisePreCaptureAutoFocusGateProperties();
            await RunLatchedCaptureAsync(scenario).ConfigureAwait(true);
        }
        finally
        {
            _isCaptureStarting = false;
            RaisePreCaptureAutoFocusGateProperties();
        }
    }

    private async Task RunLatchedCaptureAsync(string scenario)
    {
        // GitHub Issue #254: 経路は最初の await より前に固定する。Agent の応答を待つ間に状態が動いても、
        // 待つ前に選んだ経路を後から評価し直して別の経路（承認なしの新規撮影など）へ進まない。
        var routeIsCaptureRecoveryOnly = IsCaptureRecoveryOnlyMode;
        var routeIsSingleCamera = IsSingleCameraMode;
        var recoverPending = routeIsCaptureRecoveryOnly && HasRecoverableCaptureRecoveryOnlyTransaction;
        var recoverOrdinaryTransaction = HasRecoverableHardwareDualTransaction;

        // The route fixed above is refused here, before anything is sent to an Agent, as well as by CanCapture.
        if (IsHardwareDualEnvironment && !routeIsCaptureRecoveryOnly && routeIsSingleCamera)
        {
            StatusMessage = SingleCameraNotAvailableOnHardwareText;
            Notify(StatusMessage, false);
            OnPropertyChanged(nameof(CanCapture));
            OnPropertyChanged(nameof(CaptureDisabledReason));
            return;
        }

        // Issue #291: ライブ表示を開いたことがあるなら、撮影の transaction ID を作る前に、Agent が
        // Live View と SDK の source を閉じたことを確かめる。確かめられなければ試行に数えずに止まる
        // （この時点ではまだ transaction ID を作っておらず、予約も開始も送っていない）。開いたことが
        // ないなら何も送らない。ordinary HardwareDual の同一撮影ID読み直しは機体照合の対象外なので、
        // ここでも対象外にする。
        if (!recoverOrdinaryTransaction &&
            !await DualLiveStage.PrepareForCaptureAsync().ConfigureAwait(true))
        {
            StatusMessage = "ライブ表示を閉じたことを確認できなかったため、撮影は開始していません。機体照合をやり直してください。";
            Notify(StatusMessage, false);
            OnPropertyChanged(nameof(CanCapture));
            OnPropertyChanged(nameof(CaptureDisabledReason));
            return;
        }

        // 機体照合が確定してからシャッターを切るまでの間にも本体は抜ける。request/response の
        // protocol は誰かが訊ねるまで無効化を伝えられないので、撮影を始める直前にここで訊ねる。
        // ordinary HardwareDualだけは既存hostで同一IDを読める。CaptureRecoveryOnlyはAgent再起動時に
        // capture pipeへ到達するため再binding/activationが必要だが、新規Reserve/Startは送らない。
        if (!recoverOrdinaryTransaction &&
            !await DualBinding.VerifyBindingIsCurrentAsync().ConfigureAwait(true))
        {
            StatusMessage = "機体照合が無効になりました。撮影は開始していません。";
            Notify(StatusMessage, false);
            OnPropertyChanged(nameof(CanCapture));
            OnPropertyChanged(nameof(CaptureDisabledReason));
            return;
        }

        if (AbortCaptureStartIfConditionsChanged(
                routeIsCaptureRecoveryOnly, routeIsSingleCamera, recoverPending, recoverOrdinaryTransaction,
                afterActivation: false))
        {
            return;
        }

        if (routeIsCaptureRecoveryOnly)
        {
            if (!await DualBinding.ActivateCaptureAsync(_lifetimeToken).ConfigureAwait(true))
            {
                StatusMessage = "機体照合を撮影処理へ引き継げなかったため、撮影は開始していません。";
                Notify(StatusMessage, false);
                OnPropertyChanged(nameof(CanCapture));
                OnPropertyChanged(nameof(CaptureDisabledReason));
                return;
            }

            if (AbortCaptureStartIfConditionsChanged(
                    routeIsCaptureRecoveryOnly, routeIsSingleCamera, recoverPending, recoverOrdinaryTransaction,
                    afterActivation: true))
            {
                return;
            }

            await RunCaptureRecoveryOnlyAsync(recoverPending).ConfigureAwait(true);
            return;
        }

        if (!IsSingleCameraMode && _dualCameraFlow is not null)
        {
            await RunFormalDualCameraCaptureAsync(scenario).ConfigureAwait(true);
            return;
        }

        IsBusy = true;
        var capturePlan = CurrentCapturePlan;
        TransactionStartCount++;
        var transactionId = Guid.NewGuid();
        LastTransactionId = transactionId.ToString("N");
        CaptureResult = "処理中";
        StitchResult = "未実行";
        ExportResult = "未実行";
        _captureOutcome = null;
        _stitchOutcome = null;
        _exportOutcome = null;
        _currentReviewRecord = null;
        _acceptedReviewCandidate = null;
        _reviewImagePaths.Clear();
        _reviewOriginalHashes.Clear();
        RaiseReviewImageProperties();
        ResetProgress(capturePlan);
        UiState = OperatorUiState.Capturing;
        StatusMessage = $"{scenario}: 操作を受け付けず、表示中のライブ表示を停止します。";

        try
        {
            SetStep("liveview", "current");
            if (scenario == "Live View停止失敗")
            {
                var liveViewFailure = await _transactionService.ExecuteAsync(
                    transactionId,
                    capturePlan,
                    SimulatedWorkflowScenario.FailLiveViewStop,
                    _lifetimeToken).ConfigureAwait(true);
                ApplyCaptureResult(liveViewFailure);
                UiState = OperatorUiState.FailedPartial;
                TechnicalDetail = $"error code: {liveViewFailure.TerminalReason} / capture calls: 0 / automatic retry count: {liveViewFailure.AutomaticRetryCount}";
                StatusMessage = "ライブ表示を安全に停止できなかったため、シャッターを切らず終了しました。";
                return;
            }

            IsLiveViewActive = false;
            SetStep("liveview", "completed");
            SetStep(CaptureStep(capturePlan.RequiredCameraAliases[0]), "current");
            var foundationScenario = scenario switch
            {
                "CAM-A撮影失敗" => SimulatedWorkflowScenario.FailCaptureA,
                "CAM-B撮影失敗" => SimulatedWorkflowScenario.FailCaptureB,
                "対象カメラ撮影失敗" when capturePlan.RequiredCameraAliases[0] == "CAM-A" => SimulatedWorkflowScenario.FailCaptureA,
                "対象カメラ撮影失敗" => SimulatedWorkflowScenario.FailCaptureB,
                "CAM-A保存後クラッシュ" => SimulatedWorkflowScenario.CrashAfterPersistA,
                "1台目保存後クラッシュ" => SimulatedWorkflowScenario.CrashAfterPersistA,
                _ => SimulatedWorkflowScenario.Success,
            };
            var result = await _transactionService.ExecuteAsync(
                transactionId,
                capturePlan,
                foundationScenario,
                _lifetimeToken).ConfigureAwait(true);
            ApplyCaptureResult(result);

            if (!result.IsTerminal)
            {
                UiState = OperatorUiState.FailedPartial;
                StatusMessage = "擬似クラッシュで未完了の記録を残しました。再起動時の検査で撮影失敗（再開不可）として閉じ、再開しません。";
                return;
            }

            if (result.State == SimulatedTransactionState.FailedPartial)
            {
                UiState = OperatorUiState.FailedPartial;
                StatusMessage = $"撮影を撮影失敗（再開不可）で終了しました。{NoRetryMessage(capturePlan)}";
                return;
            }

            MarkCaptureStepsCompleted(capturePlan);
            if (scenario == "cleanup失敗")
            {
                _cameraInspectionRequired = true;
                if (capturePlan.OperatingMode == CameraOperatingMode.SingleCamera)
                {
                    SetStep("stitch", "skipped");
                    StitchResult = "対象外（1台構成）";
                    _stitchOutcome = null;
                }
                else
                {
                    SetStep("stitch", "completed");
                    CreateSuccessfulStitch("cleanup異常あり");
                }
                UiState = OperatorUiState.Review;
                StatusMessage = capturePlan.OperatingMode == CameraOperatingMode.SingleCamera
                    ? "PC単体原本は利用できますが、カード状態を再確認するまで新規撮影は禁止です。"
                    : "PC原本と合成結果は利用できますが、カード状態を再確認するまで新規撮影は禁止です。";
                TechnicalDetail = "error code: EmptyAfterCheckFailed / exact-object cleanup: simulated";
                return;
            }

            if (capturePlan.OperatingMode == CameraOperatingMode.SingleCamera)
            {
                SetStep("stitch", "skipped");
                StitchResult = "対象外（1台構成）";
                _stitchOutcome = null;
                UiState = scenario == "Live View再開失敗" ? OperatorUiState.Degraded : OperatorUiState.Review;
                if (scenario == "Live View再開失敗")
                {
                    _cameraInspectionRequired = true;
                    StatusMessage = "単体の原画像を保持しました。ライブ表示を再開できなかったため、カメラの状態を確認するまで新しい撮影を禁止します。";
                    TechnicalDetail = "error code: LiveViewResumeFailed / single original retained: true";
                }
                else
                {
                    StatusMessage = $"{capturePlan.RequiredCameraAliases[0]}の撮影が完了しました。合成は行わず、検証済み単体原画像を明示保存できます。";
                    TechnicalDetail = "error code: なし / stitch: NotApplicable / automatic retry count: 0";
                }
                return;
            }

            UiState = OperatorUiState.Stitching;
            SetStep("stitch", "current");
            if (scenario == "合成失敗")
            {
                SetStep("stitch", "failure");
                StitchResult = "失敗（撮影原画像は確定済み）";
                _stitchOutcome = new StitchOutcome(Guid.NewGuid(), false, StitchResult, [], "SimulatedStitchFailure");
                LastStitchJobId = _stitchOutcome.StitchJobId.ToString("N");
                UiState = OperatorUiState.Review;
                StatusMessage = "合成に失敗しました。『再合成』は別のstitch jobとして実行できます。";
                TechnicalDetail = "error code: SimulatedStitchFailure";
                return;
            }

            CreateSuccessfulStitch("自動合成完了");
            SetStep("stitch", "completed");
            UiState = scenario == "Live View再開失敗" ? OperatorUiState.Degraded : OperatorUiState.Review;
            if (scenario == "Live View再開失敗")
            {
                _cameraInspectionRequired = true;
                StatusMessage = "撮影・合成結果を保持しました。ライブ表示を再開できなかったため、カメラの状態を確認するまで新しい撮影を禁止します。";
                TechnicalDetail = "error code: LiveViewResumeFailed / result retained: true";
            }
            else
            {
                StatusMessage = "撮影と自動合成が完了しました。結果を確認し、必要なら明示的に保存してください。";
                TechnicalDetail = "error code: なし / automatic retry count: 0";
            }
        }
        catch (OperationCanceledException) when (_lifetimeToken.IsCancellationRequested)
        {
            UiState = OperatorUiState.FailedPartial;
            StatusMessage = "アプリ終了により中断しました。次回起動時に撮影失敗（再開不可）として閉じます。";
        }
        finally
        {
            if (UiState == OperatorUiState.Review)
            {
                await RecordCurrentReviewPendingAsync().ConfigureAwait(true);
            }
            IsBusy = false;
            RebuildReadiness(preserveOutcomeState: true);
        }
    }

    // GitHub Issue #254: Agent の応答を待った後、撮影の入口で固定した経路と開始条件がまだ成り立つかを
    // 確かめる。外れていれば Reserve・Start を含む以降の Agent への送信を 0 回にして中止する。
    // 文面は何が起きたか／撮影していないこと／次の操作の順で、その時点で画面に見えている操作だけを挙げる。
    internal static string BuildCaptureStartApprovalWithdrawnText(string captureButtonText) =>
        "実行承認が外れたため、撮影を開始しませんでした。シャッターは切っていません。" +
        $"撮影する場合は『撮影・回収のみ』の実行承認にチェックを入れ直してから、「{captureButtonText}」を押してください。";

    internal const string CaptureStartFiveRunAlreadyStartedText =
        "最大5組の受入系列が開始済みになったため、撮影を開始しませんでした。この操作ではシャッターは切っていません。" +
        "追加撮影はせず、結果と証跡を確認してください。";

    internal const string CaptureStartConditionsNoLongerMetText =
        "撮影の開始条件を満たさなくなったため、撮影を開始しませんでした。シャッターは切っていません。" +
        "撮影ボタンの下に表示される理由を確認してください。";

    // 押した操作が同一撮影IDの照会だった場合、経路が変わった後の主ボタンは新規撮影を指していることがある。
    // その場合はボタン名を出して押し直しを促さない（新規撮影へ誘導しない）。新規撮影として押した場合は、
    // 変化後のボタンが同一IDの照会を指すので、ボタン名を出してよい。
    internal static string BuildCaptureStartRouteChangedText(string captureButtonText, bool pressedAsSameIdRecheck) =>
        pressedAsSameIdRecheck
            ? "撮影の状態が変わったため、確認を開始しませんでした。この操作ではシャッターは切っていません。" +
              "主ボタンの表示が変わっています。次に押すと新しい撮影になる場合があるため、表示と実行承認を確かめてから操作してください。"
            : "撮影の状態が変わったため、撮影を開始しませんでした。シャッターは切っていません。" +
              $"画面の表示を確認し、押せる場合は「{captureButtonText}」を押し直してください。";

    // 再確認は、文言を選ぶために条件を個別に確かめ（経路・承認・5組の開始・新規撮影の可否）、最後に CanCapture と
    // 共有の式（CaptureRecoveryOnlyNewCaptureConditionsMet ほか）で個別の判定が取りこぼした変化を拾う。
    // 通常経路の同一撮影ID照会は、押下時にも _availability を見ないので、ここでも見ない。
    private bool AbortCaptureStartIfConditionsChanged(
        bool routeIsCaptureRecoveryOnly,
        bool routeIsSingleCamera,
        bool recoverPending,
        bool recoverOrdinaryTransaction,
        bool afterActivation)
    {
        string? reason = null;
        string? classification = null;
        if (IsCaptureRecoveryOnlyMode != routeIsCaptureRecoveryOnly ||
            IsSingleCameraMode != routeIsSingleCamera ||
            HasRecoverableHardwareDualTransaction != recoverOrdinaryTransaction ||
            (routeIsCaptureRecoveryOnly && HasRecoverableCaptureRecoveryOnlyTransaction != recoverPending))
        {
            reason = BuildCaptureStartRouteChangedText(CaptureButtonText, recoverPending || recoverOrdinaryTransaction);
            classification = "route_changed";
        }
        else if (routeIsCaptureRecoveryOnly && !recoverPending)
        {
            if (!IsCaptureRecoveryOnlyOperatorApproved)
            {
                reason = BuildCaptureStartApprovalWithdrawnText(CaptureButtonText);
                classification = "approval_withdrawn";
            }
            else if (_captureRecoveryOnlyFiveRunCoordinator?.HasStarted == true)
            {
                reason = CaptureStartFiveRunAlreadyStartedText;
                classification = "five_run_already_started";
            }
            else if (!_captureRecoveryOnlyWorkflow!.CanStartNewCapture)
            {
                reason = CaptureStartConditionsNoLongerMetText;
                classification = "new_capture_not_allowed";
            }
        }

        // 個別の判定が拾わなかった変化（_availability の変化・機体照合の未完了など）を、CanCapture と共有の式で拾う。
        if (reason is null && routeIsCaptureRecoveryOnly &&
            (!_availability.Capture.Allowed ||
             (DualBinding.IsRequired && !DualBinding.IsReady) ||
             (!recoverPending && !CaptureRecoveryOnlyNewCaptureConditionsMet)))
        {
            reason = CaptureStartConditionsNoLongerMetText;
            classification = "conditions_no_longer_met";
        }

        if (reason is null)
        {
            return false;
        }

        StatusMessage = reason;
        TechnicalDetail =
            $"capture_start_aborted: after_activation={(afterActivation ? "true" : "false")} reserve=0 start=0 reason={classification}";
        Notify(reason, false);
        OnPropertyChanged(nameof(CanCapture));
        OnPropertyChanged(nameof(CaptureDisabledReason));
        return true;
    }

    private async Task RunCaptureRecoveryOnlyAsync(bool recoverPending)
    {
        var workflow = _captureRecoveryOnlyWorkflow ??
            throw new InvalidOperationException("CaptureRecoveryOnly workflow is unavailable.");
        IsBusy = true;
        if (!recoverPending && !IsCaptureRecoveryOnlyFiveRunMode)
        {
            TransactionStartCount++;
        }
        CaptureResult = recoverPending
            ? "同じ撮影IDの結果確認中"
            : IsCaptureRecoveryOnlyFiveRunMode
                ? "CAM-A→CAM-B 最大5組を撮影・回収中"
                : "CAM-A→CAM-B 撮影・回収中";
        StitchResult = "保留（CaptureRecoveryOnly）";
        ExportResult = "原画像の固定ローカル保存を確認中";
        _captureOutcome = null;
        _stitchOutcome = null;
        _exportOutcome = null;
        _currentReviewRecord = null;
        _acceptedReviewCandidate = null;
        _reviewImagePaths.Clear();
        _reviewOriginalHashes.Clear();
        // GitHub Issue #226: a new attempt (or a same-ID recovery query still in flight) must
        // never leave a stale prior result exportable — ApplyCaptureRecoveryOnlyExecution
        // repopulates this once the outcome of *this* attempt is known.
        _captureRecoveryOnlyExportSource = null;
        ResetCaptureRecoveryOnlyExportResult();
        RaiseCaptureRecoveryOnlyExportStateChanged();
        RaiseReviewImageProperties();
        ResetProgress(CapturePlan.Dual());
        SetStep("liveview", "completed");
        SetStep("capture-a", "current");
        UiState = OperatorUiState.Capturing;
        StatusMessage = recoverPending
            ? "新しい撮影は行わず、同じ撮影IDの結果だけを確認します。"
            : IsCaptureRecoveryOnlyFiveRunMode
                ? "同じAgentの割当を使い、CAM-A→CAM-Bを最大5組撮影・回収します。最初の失敗で停止し、自動再試行はしません。"
                : "同じAgentの割当を使い、CAM-A→CAM-Bを各1回だけ撮影・回収します。";

        try
        {
            HardwareDualCaptureRecoveryOnlyExecution outcome;
            if (recoverPending)
            {
                outcome = await workflow.RecoverAsync(_lifetimeToken).ConfigureAwait(true);
            }
            else
            {
                var observedAtUtc = DateTimeOffset.UtcNow;
                var identity = new DualCameraIdentitySnapshot(
                    DualCameraIdentityStatus.Ready,
                    "same_agent_operator_binding",
                    observedAtUtc,
                    observedAtUtc.AddMinutes(5));
                if (_captureRecoveryOnlyFiveRunCoordinator is not null)
                {
                    var runId = "run-" + Guid.NewGuid().ToString("N");
                    var run = await _captureRecoveryOnlyFiveRunCoordinator
                        .RunAsync(runId, identity, _lifetimeToken)
                        .ConfigureAwait(true);
                    TransactionStartCount += run.AttemptedCount;
                    if (run.LastOutcome is not null)
                    {
                        ApplyCaptureRecoveryOnlyExecution(run.LastOutcome);
                    }
                    else
                    {
                        UiState = OperatorUiState.NotReady;
                        CaptureResult = "開始条件不成立（シャッター0回）";
                    }

                    // The coordinator's detail is English and diagnostic, so the operator gets the status text
                    // for how the series ended (GitHub Issue #251). The detail, the internal verdict names and
                    // the evidence report path move to the technical detail. The storage row and the folder
                    // row (LastExportPath, set above to the last pair's fixed folder) show the originals.
                    _captureRecoveryOnlyFiveRunEvidenceSaved = run.EvidenceFiles is not null;
                    ExportResult = CaptureRecoveryOnlyFiveRunStatusText.BuildExportResult(run);
                    StatusMessage = CaptureRecoveryOnlyFiveRunStatusText.Build(run);
                    TechnicalDetail = CaptureRecoveryOnlyFiveRunStatusText.BuildTechnicalDetail(runId, run);
                    if (run.LastOutcome is null)
                    {
                        // No result panel in this case: the capture screen (action zone state 1) stays and
                        // does not show StatusMessage, so the text is also put in the notice.
                        Notify(StatusMessage, false);
                    }

                    return;
                }

                outcome = await workflow.CaptureAsync(identity, _lifetimeToken).ConfigureAwait(true);
            }
            ApplyCaptureRecoveryOnlyExecution(outcome);
        }
        catch (OperationCanceledException) when (_lifetimeToken.IsCancellationRequested)
        {
            UiState = OperatorUiState.FailedPartial;
            CaptureResult = "中断（結果不明）";
            StitchResult = "保留（CaptureRecoveryOnly）";
            ExportResult = "受け取れた原画像があればアプリ内に保管しています";
            StatusMessage = CaptureRecoveryOnlyInterruptedStatusText;
            TechnicalDetail = "capturePurpose=CaptureRecoveryOnly / stitchOutcome=Pending / a0QualityApproval=Unapproved / automatic retry count: 0";
        }
        finally
        {
            if (UiState == OperatorUiState.Review)
            {
                await RecordCurrentReviewPendingAsync().ConfigureAwait(true);
            }
            IsBusy = false;
            RebuildReadiness(preserveOutcomeState: true);
        }
    }

    internal const string CaptureRecoveryOnlyStoppedWithoutOriginalsText =
        "撮影・回収を途中で停止しました。カメラから受け取れた原画像はありません。";

    // Says what the operator can do next; nothing runs by itself after this text is shown. The
    // result panel does not show the main button, so the text names the two steps: the button of
    // the result panel that returns to the capture screen, then the main button found there.
    internal const string CaptureRecoveryOnlyUnconfirmedStatusText =
        "結果が確定していません。「撮り直しの準備へ」で撮影画面に戻り、「同じ撮影IDの結果を確認する」を押すと、" +
        "新しい撮影も自動再試行もせずに結果だけを確認します。";

    // Shown when the app's closing stopped the run; the same two steps apply.
    internal const string CaptureRecoveryOnlyInterruptedStatusText =
        "終了操作で中断しました。「撮り直しの準備へ」で撮影画面に戻り、「同じ撮影IDの結果を確認する」を押すと、" +
        "新しい撮影も自動再試行もせずに結果だけを確認します。";

    // The terminal-state and failure-code names stay in the technical detail; the operator only
    // needs to know whether any original reached the PC.
    internal static string BuildCaptureRecoveryOnlyStoppedText(IReadOnlyList<string> retainedAliases) =>
        retainedAliases.Count == 0
            ? CaptureRecoveryOnlyStoppedWithoutOriginalsText
            : "撮影・回収を途中で停止しました。カメラから受け取れた原画像（" +
              string.Join("・", retainedAliases) + "）はアプリ内に保管しています。";

    // The "撮影" row of the result list: one short line, the details are in the technical detail.
    internal static string BuildCaptureRecoveryOnlyStoppedResultText(int retainedCount) =>
        retainedCount == 0
            ? "途中で停止（受け取れた原画像なし・詳細は技術情報）"
            : $"途中で停止（原画像{retainedCount}枚を保管・詳細は技術情報）";

    private void ApplyCaptureRecoveryOnlyExecution(HardwareDualCaptureRecoveryOnlyExecution outcome)
    {
        if (outcome.BindingInvalidationReason != DualBindingInvalidationReason.None)
        {
            // The binding pipe was retired during activation. Do not probe or cancel it; the
            // typed capture result is the only safe signal that the old CAM-A/CAM-B assignment
            // must be discarded.
            DualBinding.ReportActivatedCaptureInvalidation(outcome.BindingInvalidationReason);
        }
        LastTransactionId = outcome.TransactionId == Guid.Empty
            ? "未実行"
            : outcome.TransactionId.ToString("N");
        var originals = outcome.Originals;
        RetainedOriginals = originals.Count == 0
            ? "なし"
            : string.Join(" / ", originals.Select(original =>
                $"{original.Alias}: original.jpg {original.SizeBytes} bytes SHA-256 {original.Sha256[..12]}…"));
        // GitHub Issue #226: these are the same app-verified originals the Camera Agent just
        // persisted into the fixed transaction folder — kept (as an immutable record together
        // with the typed transaction ID and directory) so the operator can additionally export
        // byte-identical copies of them (ExportCaptureRecoveryOnlyOriginalsAsync). A
        // RecoveryPending outcome keeps no originals in the record.
        _captureRecoveryOnlyExportSource = BuildCaptureRecoveryOnlyExportSource(outcome);
        RaiseCaptureRecoveryOnlyExportStateChanged();
        foreach (var original in originals)
        {
            _lastCapturedOriginalTimestamps[original.Alias] = DateTimeOffset.UtcNow;
            _reviewImagePaths[original.Alias] = original.Path;
            _reviewOriginalHashes[original.Alias] = original.Sha256;
            RecordSavedFile(original.Path);
            SetStep(original.Alias == "CAM-A" ? "capture-a" : "capture-b", "completed");
            SetStep(original.Alias == "CAM-A" ? "persist-a" : "persist-b", "completed");
        }

        if (outcome.Succeeded)
        {
            SetStep("capture-a", "completed");
            SetStep("persist-a", "completed");
            SetStep("capture-b", "completed");
            SetStep("persist-b", "completed");
        }
        else if (!outcome.RecoveryPending)
        {
            var failedStep = originals.Any(item => item.Alias == "CAM-A")
                ? "capture-b"
                : "capture-a";
            SetStep(failedStep, "failure");
        }
        SetStep("stitch", "skipped");
        SetStep("review", outcome.RecoveryPending ? "pending" : "completed");
        SetStep("export", "skipped");

        _captureOutcome = new CaptureOutcome(
            outcome.TransactionId,
            CapturePlan.Dual(),
            outcome.Succeeded ? SimulatedTransactionState.Complete : SimulatedTransactionState.FailedPartial,
            originals.Select(original => original.Alias).ToArray(),
            outcome.Succeeded ? "二原本検証済み" : "撮影・回収または原画像検証が未完了",
            outcome.FailureCode == DualCameraFailureCode.None ? null : outcome.FailureCode.ToString(),
            DateTimeOffset.UtcNow);
        CaptureResult = outcome.Succeeded
            ? "CAM-A/CAM-B JPEG 7360×4912・SHA-256再検証済み"
            : outcome.RecoveryPending
                ? "結果不明（同じ撮影IDの結果だけを確認できます）"
                : BuildCaptureRecoveryOnlyStoppedResultText(originals.Count);
        StitchResult = "Pending（未実施・A0品質未承認）";
        ExportResult = originals.Count == 0
            ? "アプリ内に保管した原画像はありません"
            : "撮影した原画像をアプリ内に保管しました（自動）";
        _captureRecoveryOnlyTransactionDirectory = outcome.TransactionDirectory;
        LastExportPath = string.IsNullOrWhiteSpace(outcome.TransactionDirectory)
            ? "未確定"
            : outcome.TransactionDirectory;
        OnPropertyChanged(nameof(OutputDirectory));
        OnPropertyChanged(nameof(OutputDirectoryLabel));
        _stitchOutcome = null;
        _exportOutcome = null;
        UiState = outcome.Succeeded ? OperatorUiState.Review : OperatorUiState.FailedPartial;
        _cameraInspectionRequired = !outcome.Succeeded && !outcome.RecoveryPending;
        StatusMessage = outcome.Succeeded
            ? "原画像2枚の撮影・回収・再検証が完了しました。合成は実施せず、A0品質は未承認です。"
            : outcome.RecoveryPending
                ? CaptureRecoveryOnlyUnconfirmedStatusText
                : BuildCaptureRecoveryOnlyStoppedText(originals.Select(original => original.Alias).ToArray());
        TechnicalDetail =
            $"capturePurpose={HardwareDualCaptureRecoveryOnlyExecution.CapturePurpose} / " +
            $"stitchOutcome={HardwareDualCaptureRecoveryOnlyExecution.StitchOutcome} / " +
            $"a0QualityApproval={HardwareDualCaptureRecoveryOnlyExecution.A0QualityApproval} / " +
            $"automatic retry count: {outcome.AutomaticRetryCount} / terminalState={outcome.TerminalState} / failure={outcome.FailureCode} / " +
            $"bindingInvalidationReason={outcome.BindingInvalidationReason} / " +
            $"failureReason={outcome.FailureReason ?? "(none)"}";
        OnPropertyChanged(nameof(StageCompositeFreshnessText));
        RaiseReviewImageProperties();
        RaiseLoupeProperties();
        RecalculateAvailability();
    }

    private async Task RunFormalDualCameraCaptureAsync(string scenario)
    {
        var flow = _dualCameraFlow ?? throw new InvalidOperationException("DualCamera product flow is unavailable.");
        var recoveringUnknownTransaction =
            flow.ExecutionEnvironment == DualCameraExecutionEnvironment.HardwareDual &&
            flow.Current is { FailureCode: DualCameraFailureCode.AgentResponseUnknown };
        IsBusy = true;
        if (!recoveringUnknownTransaction)
        {
            TransactionStartCount++;
        }
        CaptureResult = recoveringUnknownTransaction
            ? "同じ撮影IDの結果を確認中（撮影しません）"
            : "DualCamera撮影処理中";
        StitchResult = "未実行";
        ExportResult = "未実行";
        _captureOutcome = null;
        _stitchOutcome = null;
        _exportOutcome = null;
        _currentReviewRecord = null;
        _acceptedReviewCandidate = null;
        _reviewImagePaths.Clear();
        _reviewOriginalHashes.Clear();
        RaiseReviewImageProperties();
        ResetProgress(CapturePlan.Dual());
        SetStep("liveview", scenario == "Live View停止失敗" ? "current" : "completed");
        UiState = OperatorUiState.Capturing;
        StatusMessage = recoveringUnknownTransaction
            ? "新しい撮影は行わず、同じ撮影IDの結果を確認します。結果がそろっていれば、そのまま合成まで進みます。"
            : "CAM-A→CAM-Bを一回ずつ撮影し、それぞれの原画像を確認します。";
        try
        {
            DualCameraCaptureRequest? request = null;
            if (!recoveringUnknownTransaction)
            {
                request = flow.ExecutionEnvironment == DualCameraExecutionEnvironment.HardwareDual
                    ? (_hardwareDualRequestProvider?.Invoke() ??
                        throw new DualCameraFlowException(DualCameraFailureCode.HardwarePending, "HardwareDual approved profiles and operator confirmations are unavailable."))
                    : DualCameraCaptureRequest.CreateTestSynthetic(DualCameraRigProfile.ApprovedSynthetic()) with
                    {
                        TestFault = scenario switch
                        {
                            "Live View停止失敗" => DualCameraTestFault.FailBeforeCapture,
                            "CAM-A撮影失敗" => DualCameraTestFault.FailCaptureCameraA,
                            "CAM-B撮影失敗" => DualCameraTestFault.FailCaptureCameraB,
                            "CAM-A保存後クラッシュ" => DualCameraTestFault.InterruptAfterCameraA,
                            "合成失敗" => DualCameraTestFault.FailStitch,
                            _ => DualCameraTestFault.None,
                        },
                    };
            }
            var state = recoveringUnknownTransaction
                ? await flow.RecoverAndStitchAsync(flow.Current!.TransactionId, _lifetimeToken).ConfigureAwait(true)
                : await flow.CaptureAndStitchAsync(request!, _lifetimeToken).ConfigureAwait(true);
            ApplyFormalDualCameraState(state);
            if (scenario == "Live View停止失敗")
            {
                SetStep("liveview", "failure");
            }
            else if (state.FailureCode == DualCameraFailureCode.None && scenario is "cleanup失敗" or "Live View再開失敗")
            {
                _cameraInspectionRequired = true;
                UiState = OperatorUiState.Degraded;
                StatusMessage = scenario == "cleanup失敗"
                    ? "実JPEG製品結果は保持しましたが、TestSynthetic cleanup確認失敗として新規撮影を禁止します。"
                    : "実JPEGの結果は保持しましたが、ライブ表示を再開できなかったため新しい撮影を禁止します。";
            }
        }
        finally
        {
            if (UiState == OperatorUiState.Review)
            {
                await RecordCurrentReviewPendingAsync().ConfigureAwait(true);
            }
            IsBusy = false;
            RebuildReadiness(preserveOutcomeState: true);
        }
    }

    private void OnDualCameraStateChanged(object? sender, DualCameraProductState state)
    {
        if (_synchronizationContext is not null && SynchronizationContext.Current != _synchronizationContext)
        {
            _synchronizationContext.Post(_ => ApplyFormalDualCameraState(state), null);
            return;
        }
        ApplyFormalDualCameraState(state);
    }

    // 機体照合が Ready/未 Ready を跨いだ瞬間に撮影ボタンの可否が変わる。ここで拾わないと、
    // binding 完了後もボタンが無効なまま残る。
    private void OnDualBindingChanged(object? sender, System.ComponentModel.PropertyChangedEventArgs args)
    {
        if (args.PropertyName is not (nameof(DualBindingViewModel.IsReady)
            or nameof(DualBindingViewModel.IsRequired)
            or nameof(DualBindingViewModel.IsCaptureHostActivated)
            or nameof(DualBindingViewModel.IsBusy)
            or nameof(DualBindingViewModel.IsShutdownBlocked)
            or nameof(DualBindingViewModel.IsOverlayVisible)
            or nameof(DualBindingViewModel.Phase)))
        {
            return;
        }

        if (_synchronizationContext is not null && SynchronizationContext.Current != _synchronizationContext)
        {
            _synchronizationContext.Post(_ => NotifyBindingGateChanged(), null);
            return;
        }

        NotifyBindingGateChanged();
    }

    private void NotifyBindingGateChanged()
    {
        OnPropertyChanged(nameof(IsDualBindingOverlayVisible));
        OnPropertyChanged(nameof(CanOpenHistoricalReview));
        OnPropertyChanged(nameof(CanCapture));
        OnPropertyChanged(nameof(CanCaptureWithAutoFocus));
        OnPropertyChanged(nameof(IsCaptureWithAutoFocusUnavailableReasonVisible));
        OnPropertyChanged(nameof(CaptureWithAutoFocusUnavailableReason));
        OnPropertyChanged(nameof(CaptureDisabledReason));
        OnPropertyChanged(nameof(DualCameraIdentityStatusText));
        OnPropertyChanged(nameof(DualCameraIdentityStatusAutomationName));
        _showBindingDemoCommand.NotifyCanExecuteChanged();
        _captureCommand.NotifyCanExecuteChanged();
        _captureWithAutoFocusCommand.NotifyCanExecuteChanged();
        _diagnosticCommand.NotifyCanExecuteChanged();
    }

    private void OnDualCameraIdentityChanged(object? sender, DualCameraIdentitySnapshot snapshot)
    {
        _ = snapshot;
        if (_synchronizationContext is not null && SynchronizationContext.Current != _synchronizationContext)
        {
            _synchronizationContext.Post(_ => RebuildReadiness(preserveOutcomeState: true), null);
            return;
        }
        RebuildReadiness(preserveOutcomeState: true);
    }

    private void OnSimulatedFrameTick(object? sender, SimulatedLiveViewFrameTick tick)
    {
        if (_synchronizationContext is not null && SynchronizationContext.Current != _synchronizationContext)
        {
            // A callback posted through SynchronizationContext.Post that throws becomes an
            // unhandled Dispatcher exception in WPF (it does not propagate back to the
            // caller), so ApplySimulatedFrameTick must never throw — it wraps its own body in
            // try/catch below, precisely so this posted lambda cannot surface an exception.
            _synchronizationContext.Post(_ => ApplySimulatedFrameTick(tick), null);
            return;
        }
        ApplySimulatedFrameTick(tick);
    }

    /// <summary>
    /// Turns one pump tick into an actual rendered frame (the WPF rendering call itself
    /// happens here, on whichever thread this runs on — the UI thread once marshalled via
    /// SynchronizationContext.Post) and applies it, or drops it. A tick is dropped — without
    /// throwing — when: Live View is OFF, the tick's camera alias no longer matches the
    /// selected camera, the tick's generation no longer matches the current Live View
    /// session's generation (guards the OFF-then-back-ON-for-the-same-alias race, which alias
    /// and IsLiveViewActive alone cannot detect), the frame source produced a frame missing
    /// the Simulated marker, or rendering itself threw.
    /// </summary>
    private void ApplySimulatedFrameTick(SimulatedLiveViewFrameTick tick)
    {
        try
        {
            if (!IsLiveViewActive ||
                tick.Generation != _currentLiveViewFrameGeneration ||
                !string.Equals(tick.CameraAlias, SelectedCamera, StringComparison.Ordinal))
            {
                return;
            }

            var frameSource = _liveViewFrameSource;
            if (frameSource is null)
            {
                return;
            }

            var frame = frameSource.CreateFrame(tick.CameraAlias, tick.Pattern, tick.SequenceNumber, tick.CapturedAtUtc);
            if (!frame.Simulation || !string.Equals(frame.Marker, "Simulated", StringComparison.Ordinal))
            {
                StatusMessage = "SIMULATED live view frame sourceがSimulated markerのないフレームを返したため破棄しました。";
                return;
            }

            _lastLiveFrames[frame.CameraAlias] = frame;
            _lastLiveFrameTimestamps[frame.CameraAlias] = frame.CapturedAtUtc;
            _lastLiveFrameBlurRadius[frame.CameraAlias] = frame.BlurRadius;
            RaiseStageFrameProperties();
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            StatusMessage = $"SIMULATED live view frameの生成に失敗したため破棄しました: {exception.GetType().Name}.";
        }
    }

    private void ApplyFormalDualCameraState(DualCameraProductState state)
    {
        if (state.Mode != CameraOperatingMode.DualCamera || _dualCameraFlow is null ||
            state.ExecutionEnvironment != _dualCameraFlow.ExecutionEnvironment)
        {
            throw new InvalidDataException("Formal WPF accepts only the configured typed DualCamera execution environment.");
        }

        LastTransactionId = state.TransactionId == Guid.Empty ? "未実行" : state.TransactionId.ToString("N");
        foreach (var stage in state.Stages)
        {
            var stepId = stage.Stage switch
            {
                DualCameraProductStage.CaptureCameraA => "capture-a",
                DualCameraProductStage.ValidateCameraA => "persist-a",
                DualCameraProductStage.CaptureCameraB => "capture-b",
                DualCameraProductStage.ValidateCameraB => "persist-b",
                DualCameraProductStage.Stitch => "stitch",
                DualCameraProductStage.Review => "review",
                DualCameraProductStage.Export => "export",
                _ => null,
            };
            if (stepId is null) continue;
            SetStep(stepId, stage.Status switch
            {
                DualCameraStageStatus.Active => "current",
                DualCameraStageStatus.Succeeded => "completed",
                DualCameraStageStatus.Failed => "failure",
                _ => "pending",
            });
        }

        var originals = state.Capture?.Originals ?? [];
        RetainedOriginals = originals.Count == 0
            ? "なし"
            : string.Join(" / ", originals.Select(original =>
                $"{original.Alias}: original.jpg {original.SizeBytes} bytes SHA-256 {original.Sha256[..12]}…"));
        foreach (var original in originals)
        {
            _lastCapturedOriginalTimestamps[original.Alias] = DateTimeOffset.UtcNow;
            _reviewImagePaths[original.Alias] = original.Path;
            _reviewOriginalHashes[original.Alias] = original.Sha256;
        }
        OnPropertyChanged(nameof(StageCompositeFreshnessText));
        RaiseReviewImageProperties();
        RaiseLoupeProperties();
        if (state.Capture is not null)
        {
            _captureOutcome = new CaptureOutcome(
                state.TransactionId,
                CapturePlan.Dual(),
                state.Capture.Succeeded ? SimulatedTransactionState.Complete : SimulatedTransactionState.FailedPartial,
                originals.Select(original => original.Alias).ToArray(),
                state.Capture.Succeeded ? "二原本検証済み" : "撮影または原本検証失敗",
                state.Capture.FailureCode == DualCameraFailureCode.None ? null : state.Capture.FailureCode.ToString(),
                DateTimeOffset.UtcNow);
            CaptureResult = state.Capture.Succeeded ? "CAM-A/CAM-B canonical JPEG検証済み" : "FailedPartial";
        }

        if (state.Stitch is not null)
        {
            LastStitchJobId = state.Stitch.JobId.ToString("N");
            StitchResult = state.Stitch.Succeeded
                ? $"実JPEG合成完了 / 別job {state.Stitch.JobId:N} / stitched.jpg"
                : $"合成失敗 / job {state.Stitch.JobId:N}: {state.Stitch.FailureReason}";
            _stitchOutcome = new StitchOutcome(
                state.Stitch.JobId,
                state.Stitch.Succeeded,
                StitchResult,
                _readiness.Setup.PlannedCorrections,
                state.Stitch.Succeeded ? null : state.Stitch.FailureCode.ToString());
            if (state.Stitch.Succeeded)
            {
                _reviewImagePaths["stitched"] = state.Stitch.OutputPath;
                _reviewOriginalHashes["stitched"] = HashFile(state.Stitch.OutputPath);
                // A newly completed product opens on its stitched result; subsequent manual
                // selection remains untouched until a new result replaces this set.
                _selectedReviewImage = "合成結果";
                OnPropertyChanged(nameof(SelectedReviewImage));
            }
            RaiseReviewImageProperties();
        }

        if (state.Export is not null)
        {
            LastExportPath = state.Export.OutputPath ?? "未公開";
            ExportResult = state.Export.Succeeded
                ? "このPCのフォルダへ保存しました（画像は無加工）"
                : $"export失敗: {state.Export.FailureReason}";
            _exportOutcome = new ExportOutcome(
                state.Export.JobId,
                state.Export.Succeeded,
                state.Export.OutputPath,
                ExportResult,
                state.Export.Succeeded ? null : state.Export.FailureCode.ToString());

            // 直近のexportはこの後の状態（再合成など）へも引き継がれるため、
            // job IDが変わったときだけ通知する。そうしないと再合成のたびに
            // 保存していないのに「保存しました」と出てしまう。
            if (_lastNotifiedExportJobId != state.Export.JobId)
            {
                _lastNotifiedExportJobId = state.Export.JobId;
                if (state.Export.Succeeded)
                {
                    RecordSavedFile(state.Export.OutputPath ?? string.Empty);
                    Notify("このPCのフォルダへ保存しました（画像は無加工）", true);
                }
                else
                {
                    Notify("保存できませんでした。撮影データは保持しています", false);
                }
            }
        }

        var activeStage = state.Stages.FirstOrDefault(stage => stage.Status == DualCameraStageStatus.Active)?.Stage;
        UiState = activeStage switch
        {
            DualCameraProductStage.Stitch => OperatorUiState.Stitching,
            DualCameraProductStage.Review or DualCameraProductStage.Export => OperatorUiState.Review,
            _ when state.IsActive => OperatorUiState.Capturing,
            _ => state.FailureCode switch
            {
                DualCameraFailureCode.None => OperatorUiState.Review,
                DualCameraFailureCode.StitchFailed or DualCameraFailureCode.ExportFailed => OperatorUiState.Review,
                _ => OperatorUiState.FailedPartial,
            },
        };
        StatusMessage = state.IsActive
            ? activeStage is null ? "DualCamera product flow処理中" : $"進行中: {activeStage}"
            : state.FailureCode == DualCameraFailureCode.None
                ? "撮影・原本検証・合成が完了しました。結果確認後に明示exportできます。"
                : $"{state.FailureCode}: {state.FailureReason}";
        TechnicalDetail = $"mode={state.Mode} / execution={state.ExecutionEnvironment} / profile={state.ProfileId} v{state.ProfileVersion} / automatic retry count: {state.AutomaticRetryCount} / failure={state.FailureCode}";
        RecalculateAvailability();
    }

    private bool IsCurrentResultReviewable()
    {
        var outcome = _captureOutcome;
        if (_cameraInspectionRequired || outcome is null || outcome.State != SimulatedTransactionState.Complete || outcome.TransactionId == Guid.Empty ||
            !outcome.CapturePlan.RequiredCameraAliases.All(alias => outcome.RetainedOriginalAliases.Contains(alias, StringComparer.Ordinal)))
        {
            return false;
        }

        if (!outcome.CapturePlan.RequiredCameraAliases.All(alias =>
                _reviewImagePaths.TryGetValue(alias, out var path) && File.Exists(path)))
        {
            return false;
        }

        // CaptureRecoveryOnly and one-camera flows deliberately have no stitched product. They
        // can only record that verified originals were reviewed, never an A0-quality acceptance.
        return IsCaptureRecoveryOnlyMode || outcome.CapturePlan.OperatingMode == CameraOperatingMode.SingleCamera ||
            (_stitchOutcome?.Succeeded == true && _reviewImagePaths.TryGetValue("stitched", out var stitched) && File.Exists(stitched));
    }

    private OperatorReviewRecord? CreatePendingReviewRecord()
    {
        if (!IsCurrentResultReviewable() || _captureOutcome is null)
        {
            return null;
        }

        var kind = IsCaptureRecoveryOnlyMode || _captureOutcome.CapturePlan.OperatingMode == CameraOperatingMode.SingleCamera
            ? "OriginalsOnly"
            : _dualCameraFlow?.ExecutionEnvironment == DualCameraExecutionEnvironment.HardwareDual ? "Product" : "Simulated";
        var resultId = CurrentReviewResultId;
        return new OperatorReviewRecord
        {
            ResultId = resultId,
            TransactionId = LastTransactionId,
            ReviewKind = kind,
            State = "Pending",
            UpdatedAtUtc = DateTimeOffset.UtcNow,
        };
    }

    private async Task RecordCurrentReviewPendingAsync()
    {
        var pending = CreatePendingReviewRecord();
        if (pending is null || _operatorReviewStore is null)
        {
            _currentReviewRecord = null;
            _reviewStatusText = pending is null
                ? "この結果は採用できません（原画像または合成の検証が未完了です）"
                : "確認記録の保存先が未接続のため、採用できません";
            RaiseReviewProperties();
            return;
        }

        try
        {
            await _operatorReviewStore.SaveAsync(pending, _lifetimeToken).ConfigureAwait(true);
            _currentReviewRecord = pending;
            _reviewStatusText = "人による確認待ち（原画像と結果を確認してください）";
        }
        catch (Exception exception) when (exception is not OperationCanceledException and not OutOfMemoryException)
        {
            _currentReviewRecord = null;
            _reviewStatusText = $"確認記録を保存できないため、採用できません: {exception.GetType().Name}";
        }
        RaiseReviewProperties();
    }

    private async Task AcceptReviewAsync()
    {
        if (!CanAcceptReview || _currentReviewRecord is null || _operatorReviewStore is null)
        {
            return;
        }

        IsBusy = true;
        try
        {
            if (!ReviewFilesRemainVerified())
            {
                _reviewStatusText = "画像ファイルが撮影時の検証状態と一致しないため、採用できません。結果を保持して確認してください。";
                RaiseReviewProperties();
                return;
            }
            var accepted = _acceptedReviewCandidate ??= _currentReviewRecord with
            {
                State = "Accepted",
                UpdatedAtUtc = DateTimeOffset.UtcNow,
            };
            await _operatorReviewStore.SaveAsync(accepted, _lifetimeToken).ConfigureAwait(true);
            _currentReviewRecord = accepted;
            _acceptedReviewCandidate = null;
            _reviewStatusText = "採用を記録しました。次の原稿の準備へ進みます。";
            RaiseReviewProperties();
            await PrepareNewCaptureAsync().ConfigureAwait(true);
            _reviewStatusText = "採用済みです。次の原稿を準備してから、撮影するを押してください。";
            RaiseReviewProperties();
        }
        catch (Exception exception) when (exception is not OperationCanceledException and not OutOfMemoryException)
        {
            _reviewStatusText = $"採用の保存結果を確認できません。結果画面を維持し、自動では再送せず、同じ採用操作で確認してください: {exception.GetType().Name}";
            RaiseReviewProperties();
        }
        finally
        {
            IsBusy = false;
        }
    }

    private bool ReviewFilesRemainVerified()
    {
        try
        {
            foreach (var (alias, expectedHash) in _reviewOriginalHashes)
            {
                if (!_reviewImagePaths.TryGetValue(alias, out var path) || !File.Exists(path)) return false;
                using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read);
                var actualHash = Convert.ToHexString(SHA256.HashData(stream));
                if (!string.Equals(actualHash, expectedHash, StringComparison.OrdinalIgnoreCase)) return false;
            }

            return ReviewImagePath is not null &&
                   (IsCaptureRecoveryOnlyMode || IsSingleCameraMode || _reviewOriginalHashes.ContainsKey("stitched"));
        }
        catch (IOException) { return false; }
        catch (UnauthorizedAccessException) { return false; }
    }

    private static string HashFile(string path)
    {
        using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read);
        return Convert.ToHexString(SHA256.HashData(stream));
    }

    private Task PrepareNewCaptureAsync()
    {
        UiState = OperatorUiState.CheckingReadiness;
        StatusMessage = IsWpdRoute
            ? WpdRecheckMessage
            : "read-onlyで接続・identity・profile・設置・カード・保存先を再検査しました。";
        _cameraInspectionRequired = false;
        ResetProgress(CurrentCapturePlan);
        CaptureResult = "新しい撮影待ち（過去画像は再利用しません）";
        StitchResult = "未実行";
        ExportResult = "未実行";
        _stitchOutcome = null;
        _exportOutcome = null;
        _captureOutcome = null;
        _currentReviewRecord = null;
        _acceptedReviewCandidate = null;
        _reviewImagePaths.Clear();
        _reviewOriginalHashes.Clear();
        _reviewStatusText = "撮り直しの準備中。前回の原画像はアプリ内に保管しています。";
        _lastCapturedOriginalTimestamps.Clear();
        _lastLiveFrameTimestamps.Clear();
        _lastLiveFrames.Clear();
        _lastLiveFrameBlurRadius.Clear();
        _focusFixed["CAM-A"] = false;
        _focusFixed["CAM-B"] = false;
        _focusPositionValues.Clear();
        _lastFocusResult = null;
        LastPreCaptureAutoFocusResult = null;
        if (IsCaptureRecoveryOnlyMode)
        {
            _captureRecoveryOnlyOperatorApproved = false;
            _captureRecoveryOnlyTransactionDirectory = string.Empty;
            // GitHub Issue #226: the prior transaction's originals belong to a now-superseded
            // result; moving on to prepare the next capture must not leave them exportable.
            _captureRecoveryOnlyExportSource = null;
            ResetCaptureRecoveryOnlyExportResult();
            LastExportPath = "未実行";
            OnPropertyChanged(nameof(IsCaptureRecoveryOnlyOperatorApproved));
            OnPropertyChanged(nameof(OutputDirectory));
            OnPropertyChanged(nameof(OutputDirectoryLabel));
            RaiseCaptureRecoveryOnlyExportStateChanged();
        }
        RaiseStageFrameProperties();
        RaiseFocusPanelProperties();
        OnPropertyChanged(nameof(FocusResultText));
        OnPropertyChanged(nameof(CameraAFocusStatusText));
        OnPropertyChanged(nameof(CameraBFocusStatusText));
        OnPropertyChanged(nameof(LastPreCaptureAutoFocusResult));
        RaiseReviewProperties();
        RaiseReviewImageProperties();
        RebuildReadiness();
        return Task.CompletedTask;
    }

    private void ToggleLiveView()
    {
        if (!CanUseLiveView)
        {
            return;
        }

        IsLiveViewActive = !IsLiveViewActive;
        StatusMessage = IsLiveViewActive
            ? $"{SelectedCamera} のSimulated Live Viewを開始しました。プレビューは非原画像です。"
            : $"{SelectedCamera} のSimulated Live Viewを停止しました。";
    }

    private async Task RestitchAsync()
    {
        if (_dualCameraFlow is not null && _captureOutcome?.CapturePlan.OperatingMode == CameraOperatingMode.DualCamera)
        {
            IsBusy = true;
            UiState = OperatorUiState.Stitching;
            SetStep("stitch", "current");
            StatusMessage = "同じ二原本から別のstitch jobを開始しました。";
            try
            {
                var state = await _dualCameraFlow.RestitchAsync(_lifetimeToken).ConfigureAwait(true);
                ApplyFormalDualCameraState(state);
                if (UiState == OperatorUiState.Review)
                {
                    await RecordCurrentReviewPendingAsync().ConfigureAwait(true);
                }
            }
            finally
            {
                IsBusy = false;
                RebuildReadiness(preserveOutcomeState: true);
            }
            return;
        }

        var jobId = Guid.NewGuid();
        LastStitchJobId = jobId.ToString("N");
        StitchResult = $"別jobで再合成成功 ({jobId:N})";
        _stitchOutcome = new StitchOutcome(jobId, true, StitchResult, _readiness.Setup.PlannedCorrections, null);
        UiState = OperatorUiState.Review;
        await RecordCurrentReviewPendingAsync().ConfigureAwait(true);
        StatusMessage = "保持済みの左右原画像から、新しいstitch jobとして再合成しました。撮影transactionは変更していません。";
        RebuildReadiness(preserveOutcomeState: true);
        await Task.CompletedTask;
    }

    private async Task ExportAsync()
    {
        if (_dualCameraFlow is not null && _captureOutcome?.CapturePlan.OperatingMode == CameraOperatingMode.DualCamera)
        {
            IsBusy = true;
            StatusMessage = "このPCの選んだフォルダへ保存しています。";
            try
            {
                var state = await _dualCameraFlow.ExportAsync(FixedLocalExportDirectory, _lifetimeToken).ConfigureAwait(true);
                ApplyFormalDualCameraState(state);
            }
            finally
            {
                IsBusy = false;
                RebuildReadiness(preserveOutcomeState: true);
            }
            return;
        }

        var exportId = Guid.NewGuid();
        var exportDirectory = Path.Combine(Path.GetTempPath(), "A0CameraStitcher", "simulated-exports");
        Directory.CreateDirectory(exportDirectory);
        var outputPath = Path.Combine(exportDirectory, $"{exportId:N}.simulated-export.txt");
        var singleOutput = _captureOutcome?.CapturePlan.OperatingMode == CameraOperatingMode.SingleCamera;
        var resultKind = singleOutput ? "single-canonical-original" : "stitched-result";
        File.WriteAllText(outputPath, $"Simulated export only{Environment.NewLine}transaction={LastTransactionId}{Environment.NewLine}resultKind={resultKind}{Environment.NewLine}stitchJob={LastStitchJobId}");
        var message = singleOutput
            ? "明示操作でSIMULATED単体原画像を保存しました（JPEGではありません）"
            : "明示操作でSIMULATED合成出力を保存しました（JPEGではありません）";
        _exportOutcome = new ExportOutcome(exportId, true, outputPath, message, null);
        LastExportPath = _exportOutcome.OutputPath ?? "未実行";
        ExportResult = _exportOutcome.OperatorMessage;
        StatusMessage = "保存が完了しました。原画像を上書き・削除していません。";
        RecordSavedFile(LastExportPath);
        Notify(message, true);
        RecalculateAvailability();
        await Task.CompletedTask;
    }

    /// <summary>GitHub Issue #226: lets the operator additionally copy the app-verified
    /// CaptureRecoveryOnly original(s) — already saved once by the Camera Agent into the fixed
    /// transaction folder under <see cref="OutputDirectory"/> — out to a folder of their choice,
    /// as byte-identical copies. This never touches a camera or Agent, never stitches, and never
    /// changes the Pending/Unapproved composite/A0-quality state; it reuses the same staged
    /// write → lock → reread-verify → rename primitives as the single-camera export
    /// (<see cref="HardwareOriginalExporter"/>).</summary>
    private async Task ExportCaptureRecoveryOnlyOriginalsAsync()
    {
        var resolved = ResolveCaptureRecoveryOnlyExportSource();
        if (!CanExportCaptureRecoveryOnlyOriginals || resolved is null)
        {
            return;
        }

        var (source, transactionDirectory) = resolved.Value;

        var exportDirectory = _captureRecoveryOnlyExportDirectory;
        _isExportingCaptureRecoveryOnlyOriginals = true;
        IsBusy = true;
        SetCaptureRecoveryOnlyExportResult("原画像を保存しています…", string.Empty);
        try
        {
            var exporter = new HardwareOriginalExporter(
                exportDirectory,
                afterLockedVerificationForTesting: null,
                CaptureRecoveryOnlyExportBeforePublishForTesting);
            try
            {
                exporter.EnsureExportDirectoryIsSafe();
            }
            catch (Exception exception) when (exception is IOException or ArgumentException or NotSupportedException or UnauthorizedAccessException or InvalidDataException)
            {
                ReportCaptureRecoveryOnlyExportFailure(CaptureRecoveryOnlyExportFolderUnusableText, exception);
                return;
            }

            var exportedPaths = await exporter.ExportDualOriginalsAsync(
                    source.Originals,
                    source.TransactionId,
                    transactionDirectory,
                    DateTimeOffset.UtcNow,
                    _lifetimeToken)
                .ConfigureAwait(true);
            foreach (var path in exportedPaths)
            {
                RecordSavedFile(path);
            }

            var saved = BuildCaptureRecoveryOnlyExportSavedText(source.Originals, exportDirectory);
            SetCaptureRecoveryOnlyExportResult(
                saved + "\n" + CaptureRecoveryOnlyExportSuccessTechnicalText,
                string.Join("\n", exportedPaths.Select(Path.GetFileName)));
            // The result field carries the folder and the "save again" note; the toast only points to it.
            Notify(BuildCaptureRecoveryOnlyExportSavedNoticeText(source.Originals), true);
        }
        catch (DualExportPartiallyPublishedException exception)
        {
            // The first file is already published and is not rolled back: record and show it.
            foreach (var path in exception.PublishedPaths)
            {
                RecordSavedFile(path);
            }
            ReportCaptureRecoveryOnlyExportFailure(
                BuildCaptureRecoveryOnlyExportPartiallyPublishedText(source.Originals, exception.PublishedPaths),
                exception,
                string.Join("\n", exception.PublishedPaths.Select(Path.GetFileName)),
                CaptureRecoveryOnlyExportPartiallyPublishedNoticeText);
        }
        catch (OperationCanceledException) when (_lifetimeToken.IsCancellationRequested)
        {
            // The application is closing: say so in the result field and let the caller's own
            // shutdown continue, as the capture path does.
            SetCaptureRecoveryOnlyExportResult(
                "保存を中断しました。もう一度保存してください。撮影した原画像はアプリ内に残っています。", string.Empty);
        }
        catch (ExportSourceUnavailableException exception)
        {
            ReportCaptureRecoveryOnlyExportFailure(CaptureRecoveryOnlyExportSourceFailedText, exception);
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            // Everything else happened while writing to, locking or reading back from the
            // chosen folder (I/O errors, full disk, access denied, name collisions, a read-back
            // mismatch, no free file name).
            ReportCaptureRecoveryOnlyExportFailure(CaptureRecoveryOnlyExportDestinationFailedText, exception);
        }
        finally
        {
            _isExportingCaptureRecoveryOnlyOriginals = false;
            IsBusy = false;
        }
    }

    internal const string CaptureRecoveryOnlyExportFolderUnusableText =
        "保存できませんでした。保存先のフォルダが使えません。『選択…』で、このPC内の別のフォルダを選び直してから、" +
        "もう一度保存してください。撮影した原画像はアプリ内に残っています。";
    // The app's own copy could not be checked or read: nothing was written, and pressing again
    // cannot help, so the text does not promise the original is still there.
    internal const string CaptureRecoveryOnlyExportSourceFailedText =
        "保存できませんでした。アプリ内に保管した原画像を確認できませんでした。この撮影の原画像はここからは保存できません。" +
        "アプリ内の保管場所のファイルは消さずに、技術担当者に連絡してください。";
    // Writing to the chosen folder did not finish (full disk, access denied, a name collision,
    // a failed read-back, ...): trying again may work, and the app's copy is untouched.
    internal const string CaptureRecoveryOnlyExportDestinationFailedText =
        "保存できませんでした。保存先のフォルダへの書き込みが最後まで完了しませんでした。" +
        "空き容量を確認して、もう一度保存してください。続けて失敗する場合は技術担当者に連絡してください。" +
        "撮影した原画像はアプリ内に残っています。";
    internal const string CaptureRecoveryOnlyExportPartiallyPublishedNoticeText =
        "一部だけ保存できました。パネルの結果欄をご覧ください。";
    internal const string CaptureRecoveryOnlyExportFailedNoticeText =
        "原画像を保存できませんでした。理由はパネルの結果欄をご覧ください。";
    internal const string CaptureRecoveryOnlyExportNotSavedText = "まだ保存していません";
    internal const string CaptureRecoveryOnlyExportFailureTechnicalText = "技術担当者向け: 技術情報に記録しました";
    internal const string CaptureRecoveryOnlyExportSuccessTechnicalText =
        "技術情報: 元の原画像と同一（SHA-256 一致）／合成 Pending・A0 品質 Unapproved";
    internal const string CaptureRecoveryOnlyExportAgainText = "もう一度押すと、同じ画像を別の名前で追加保存します。";

    // Plain-language failure text stays in the result field; the notice only points to it. The
    // exception text — English and path-bearing — goes to the technical detail only.
    private void ReportCaptureRecoveryOnlyExportFailure(
        string operatorText,
        Exception exception,
        string exportedFilesText = "",
        string noticeText = CaptureRecoveryOnlyExportFailedNoticeText)
    {
        TechnicalDetail += $"\ncapture_recovery_only_export_failed: {exception.GetType().Name}: {exception.Message}";
        SetCaptureRecoveryOnlyExportResult(
            operatorText + "\n" + CaptureRecoveryOnlyExportFailureTechnicalText, exportedFilesText);
        Notify(noticeText, false);
    }

    // The first files of a two-original export are already in the folder when a later rename
    // fails. The aliases come from the published paths' position in the fixed CAM-A, CAM-B order.
    private static string BuildCaptureRecoveryOnlyExportPartiallyPublishedText(
        IReadOnlyList<CanonicalJpegOriginal> originals,
        IReadOnlyList<string> publishedPaths)
    {
        var published = originals.Take(publishedPaths.Count).Select(original => original.Alias).ToArray();
        var failed = originals.Skip(publishedPaths.Count).Select(original => original.Alias).ToArray();
        var publishedLabel = string.Join("・", published);
        // The saved file names are listed once, in the file list under the result.
        return $"一部だけ保存できました。{publishedLabel} の画像は正しく保存しました。" +
               $"{string.Join("・", failed)} の画像は保存できませんでした。\n" +
               $"もう一度保存すると、{string.Join("・", originals.Select(original => original.Alias))} の" +
               $"{originals.Count}枚を別の名前でそろえて保存します。" +
               $"先に保存した {publishedLabel} のファイルはそのまま使えます。\n" +
               "撮影した原画像はアプリ内に残っています。";
    }

    internal static string BuildCaptureRecoveryOnlyExportSavedNoticeText(IReadOnlyList<CanonicalJpegOriginal> originals)
    {
        var aliases = originals.Select(original => original.Alias).ToArray();
        var count = aliases.Length == 1
            ? $"1枚（{aliases[0]} のみ）"
            : $"{aliases.Length}枚";
        return $"原画像を{count}保存しました。保存先はパネルの結果欄をご覧ください。";
    }

    private static string BuildCaptureRecoveryOnlyExportSavedText(
        IReadOnlyList<CanonicalJpegOriginal> originals,
        string exportDirectory)
    {
        var aliases = originals.Select(original => original.Alias).ToArray();
        var count = aliases.Length == 1 && aliases[0] == "CAM-A"
            ? "1枚（CAM-A のみ。CAM-B の画像は受け取れませんでした）"
            : $"{aliases.Length}枚（{string.Join("・", aliases)}）";
        return $"保存しました: {count}。合成していない原画像です。保存先: {exportDirectory}\n" +
               CaptureRecoveryOnlyExportAgainText;
    }

    private void SetCaptureRecoveryOnlyExportResult(string result, string exportedFilesText)
    {
        CaptureRecoveryOnlyExportResult = result;
        if (SetProperty(ref _captureRecoveryOnlyExportedFilesText, exportedFilesText, nameof(CaptureRecoveryOnlyExportedFilesText)))
        {
            OnPropertyChanged(nameof(HasCaptureRecoveryOnlyExportedFiles));
        }
    }

    private void ResetCaptureRecoveryOnlyExportResult() =>
        SetCaptureRecoveryOnlyExportResult(CaptureRecoveryOnlyExportNotSavedText, string.Empty);

    /// <summary>Test seam: called before each rename of the dual-original export with the number
    /// of files already published (0 = right after staging completed) and the file about to be
    /// published.</summary>
    internal Func<int, string, CancellationToken, Task>? CaptureRecoveryOnlyExportBeforePublishForTesting { get; set; }

    private void ApplyCaptureResult(SimulatedWorkflowState result)
    {
        if (!result.Simulation || !string.Equals(result.Marker, "Simulated", StringComparison.Ordinal))
        {
            throw new InvalidDataException("実機非接続shellはSimulated markerのない結果を表示できません。");
        }

        var resultPlan = new CapturePlan
        {
            OperatingMode = result.OperatingMode,
            RequiredCameraAliases = result.RequiredCameraAliases,
        };
        resultPlan.Validate();
        // A record of the simulated single-camera flow does not move the operating mode of a hardware dual
        // environment (outside CaptureRecoveryOnly): that mode has no capture there.
        if (!(IsHardwareDualEnvironment && !IsCaptureRecoveryOnlyMode))
        {
            _selectedOperatingMode = resultPlan.OperatingMode == CameraOperatingMode.SingleCamera
                ? SingleModeLabel
                : DualModeLabel;
            if (resultPlan.OperatingMode == CameraOperatingMode.SingleCamera)
            {
                _selectedCamera = resultPlan.RequiredCameraAliases[0];
            }
        }
        OnPropertyChanged(nameof(SelectedOperatingMode));
        OnPropertyChanged(nameof(SelectedCamera));
        OnPropertyChanged(nameof(IsSingleCameraMode));
        OnPropertyChanged(nameof(IsRestitchButtonVisible));
        OnPropertyChanged(nameof(OperatingModeDescription));
        OnPropertyChanged(nameof(CaptureButtonText));
        OnPropertyChanged(nameof(CaptureButtonAutomationName));
        OnPropertyChanged(nameof(CameraSelectionLabel));
        OnPropertyChanged(nameof(ProcessingResultLabel));
        OnPropertyChanged(nameof(DiagnosticScenarios));
        OnPropertyChanged(nameof(StageCompositeApplicable));
        OnPropertyChanged(nameof(StageReviewBadgeText));
        OnPropertyChanged(nameof(StageSingleLiveAliasInPlan));
        OnPropertyChanged(nameof(StageSingleLiveText));

        LastTransactionId = result.TransactionId.ToString("N");
        CaptureResult = result.State.ToString();
        RetainedOriginals = result.RetainedOriginalAliases.Count == 0 ? "なし" : string.Join(", ", result.RetainedOriginalAliases) + "（simulated原画像）";
        foreach (var alias in result.RetainedOriginalAliases)
        {
            _lastCapturedOriginalTimestamps[alias] = DateTimeOffset.UtcNow;
        }
        OnPropertyChanged(nameof(StageCompositeFreshnessText));
        RaiseLoupeProperties();
        _captureOutcome = new CaptureOutcome(
            result.TransactionId,
            resultPlan,
            result.State,
            result.RetainedOriginalAliases,
            CaptureResult,
            result.TerminalReason,
            DateTimeOffset.Now);
        ApplyProgressFromResult(result);
        TechnicalDetail = $"error code: {result.TerminalReason ?? "なし"} / transaction: {result.TransactionId:N}";
    }

    private void ApplyProgressFromResult(SimulatedWorkflowState result)
    {
        var resultPlan = new CapturePlan
        {
            OperatingMode = result.OperatingMode,
            RequiredCameraAliases = result.RequiredCameraAliases,
        };
        resultPlan.Validate();
        ResetProgress(resultPlan);
        if (string.Equals(result.TerminalReason, "LiveViewStopFailed", StringComparison.Ordinal))
        {
            SetStep("liveview", "failure");
            return;
        }

        SetStep("liveview", "completed");
        if (result.RetainedOriginalAliases.Contains("CAM-A"))
        {
            SetStep("capture-a", "completed");
            SetStep("persist-a", "completed");
        }
        if (result.RetainedOriginalAliases.Contains("CAM-B"))
        {
            SetStep("capture-b", "completed");
            SetStep("persist-b", "completed");
        }
        if (result.State == SimulatedTransactionState.FailedPartial)
        {
            var failedAlias = resultPlan.RequiredCameraAliases
                .FirstOrDefault(alias => !result.RetainedOriginalAliases.Contains(alias, StringComparer.Ordinal));
            if (failedAlias is not null)
            {
                SetStep(CaptureStep(failedAlias), "failure");
            }
        }
    }

    private void MarkCaptureStepsCompleted(CapturePlan capturePlan)
    {
        SetStep("liveview", "completed");
        foreach (var alias in capturePlan.RequiredCameraAliases)
        {
            SetStep(CaptureStep(alias), "completed");
            SetStep(PersistStep(alias), "completed");
        }
    }

    private void CreateSuccessfulStitch(string description)
    {
        var jobId = Guid.NewGuid();
        LastStitchJobId = jobId.ToString("N");
        StitchResult = $"{description} / job {jobId:N}";
        _stitchOutcome = new StitchOutcome(jobId, true, StitchResult, _readiness.Setup.PlannedCorrections, null);
    }

    private void RebuildReadiness(bool preserveOutcomeState = false)
    {
        var capturePlan = CurrentCapturePlan;
        var setup = IsSingleCameraMode
            ? SelectedReadinessDemo switch
            {
                "物理調整が必要" => new SetupAssessment(SetupAssessmentStatus.PhysicalAdjustmentRequired, "選択カメラの物理調整が必要 — 撮影禁止", [], [$"{SelectedCamera}の原稿範囲を調整"]),
                _ => new SetupAssessment(SetupAssessmentStatus.Ready, "1台構成 — 合成補正なし・撮影可能", [], []),
            }
            : SelectedReadinessDemo switch
        {
            "補正不要" => new SetupAssessment(SetupAssessmentStatus.Ready, "補正不要 — 撮影可能", [], []),
            "物理調整が必要" => new SetupAssessment(SetupAssessmentStatus.PhysicalAdjustmentRequired, "物理調整が必要 — 撮影禁止", [], ["CAM-Bを左へ2.4 mm", "時計回りに0.8°"]),
            _ => new SetupAssessment(SetupAssessmentStatus.ReadyWithCorrection, "自動補正範囲内 — 撮影可能", ["位置 +0.7 mm", "回転 -0.2°", "露出 +0.1 EV"], []),
        };
        var camAConnected = IsSingleCameraMode
            ? SelectedCamera == "CAM-A" && SelectedReadinessDemo != "CAM-A未接続"
            : SelectedReadinessDemo != "CAM-A未接続";
        var camBConnected = IsSingleCameraMode
            ? SelectedCamera == "CAM-B" && SelectedReadinessDemo != "CAM-B未接続"
            : SelectedReadinessDemo != "CAM-B未接続";
        var cardsKnownEmpty = SelectedReadinessDemo != "カード状態要確認" && !_cameraInspectionRequired;
        var outputDirectory = Path.Combine(Path.GetTempPath(), "A0CameraStitcher", "simulated-exports");
        // Focus-not-fixed is Caution-only, never a Blocker (撮影のハードゲートにしない):
        // OperatorReadinessEvaluator.BuildNotices concatenates snapshot.Notices verbatim and its
        // Blocker gate is what CanCapture ultimately checks, so a Caution severity here cannot
        // by itself disable capture — see docs/OPERATOR_UI_SPEC.md's フォーカス操作 section.
        var focusNotices = capturePlan.RequiredCameraAliases
            .Where(alias => !_focusFixed.TryGetValue(alias, out var fixedState) || !fixedState)
            .Select(alias => new OperatorNotice(
                OperatorWarningSeverity.Caution,
                "FocusNotFixed",
                $"{alias}: フォーカス未固定です。AF実行後の固定、または手動調整の確認を推奨します。"))
            .ToArray();
        _readiness = new ReadinessSnapshot
        {
            SafetyAcknowledged = SafetyAcknowledged,
            CapturePlan = capturePlan,
            Cameras =
            [
                new("CAM-A", camAConnected, camAConnected, true, cardsKnownEmpty, IsLiveViewActive && SelectedCamera == "CAM-A"),
                new("CAM-B", camBConnected, camBConnected, true, cardsKnownEmpty, IsLiveViewActive && SelectedCamera == "CAM-B"),
            ],
            Profile = new(IsSingleCameraMode ? $"SINGLE-SIM-{SelectedCamera}" : "RIG-SIM-A0", "0.4", new DateOnly(2027, 3, 31), true, true),
            Setup = setup,
            OutputDirectory = outputDirectory,
            OutputDirectoryValid = true,
            HasActiveTransaction = IsBusy,
            CameraStateRequiresInspection = _cameraInspectionRequired,
            Notices = focusNotices,
        };
        RecalculateAvailability();
        // _initializationFailed のときは preserveOutcomeState の値によらず自動遷移させない
        // （PR #152 レビュー指摘・要修正2の再差し戻し）。preserveOutcomeState だけに頼ると、
        // ここを preserveOutcomeState: false（既定）で呼ぶ通常のUI操作（運用構成/カメラ選択/
        // 確認シナリオのコンボ/Live View切替/オートフォーカス等、いずれもゲート無しか
        // IsBusy 程度のゲートしか持たない setter 経由）のたびに GetReadyState が再計算され、
        // durable journal を一度も読めていないのに UiState が Ready 系へ書き換わってしまう
        // （Capturing/Stitching と同様、_initializationFailed もここで凍結する）。
        if (!preserveOutcomeState && !_initializationFailed &&
            UiState is not (OperatorUiState.Capturing or OperatorUiState.Stitching))
        {
            UiState = OperatorReadinessEvaluator.GetReadyState(_readiness, DateOnly.FromDateTime(DateTime.Today));
        }
        RaiseReadinessProperties();
    }

    private void RecalculateAvailability()
    {
        if (_readiness is null) return;
        var outcomePlan = _captureOutcome?.CapturePlan;
        var hasRequiredOriginals = _captureOutcome is not null && outcomePlan is not null &&
            outcomePlan.RequiredCameraAliases.All(alias =>
                _captureOutcome.RetainedOriginalAliases.Contains(alias, StringComparer.Ordinal));
        var hasExportableResult = outcomePlan?.OperatingMode == CameraOperatingMode.SingleCamera
            ? hasRequiredOriginals
            : _stitchOutcome?.Succeeded == true;
        var canRestitch = outcomePlan?.OperatingMode == CameraOperatingMode.DualCamera && hasRequiredOriginals;
        _availability = OperatorReadinessEvaluator.Evaluate(
            _readiness,
            UiState,
            DateOnly.FromDateTime(DateTime.Today),
            hasExportableResult,
            canRestitch);
        LiveCompositeControls.Apply(_availability);
        // The WPD stage starts the live view only when this decision and the Agent's own both allow it.
        WpdLiveStage?.ApplyAvailability(_availability.LiveView);
        WpdCompositeStage?.ApplyAvailability(_availability);
        WpdCaptureStage?.SetScreenAllowsActions(SafetyAcknowledged && !IsBusy && !_initializationFailed);
        OnPropertyChanged(nameof(CanCapture));
        OnPropertyChanged(nameof(CaptureButtonText));
        OnPropertyChanged(nameof(CaptureButtonAutomationName));
        OnPropertyChanged(nameof(CanCaptureWithAutoFocus));
        OnPropertyChanged(nameof(IsCaptureWithAutoFocusUnavailableReasonVisible));
        OnPropertyChanged(nameof(CaptureWithAutoFocusUnavailableReason));
        OnPropertyChanged(nameof(CaptureAvailabilityText));
        OnPropertyChanged(nameof(ReadyStatusChipText));
        OnPropertyChanged(nameof(CaptureDisabledReason));
        OnPropertyChanged(nameof(CanUseLiveView));
        OnPropertyChanged(nameof(CanExport));
        RaiseCaptureRecoveryOnlyExportStateChanged();
        OnPropertyChanged(nameof(CanChangeCaptureRecoveryOnlyExportDirectory));
        OnPropertyChanged(nameof(CanRestitch));
        OnPropertyChanged(nameof(CanPrepareNewCapture));
        OnPropertyChanged(nameof(CanOpenHistoricalReview));
        OnPropertyChanged(nameof(CanAcceptReview));
        OnPropertyChanged(nameof(CanOpenMaintenance));
        WpdCaptureStage?.NotifyCalibrationPageChanged();
        OnPropertyChanged(nameof(CanChangeOperatingMode));
        OnPropertyChanged(nameof(CanSelectCamera));
        NotifyAllCommands();
    }

    private void RaiseReviewProperties()
    {
        OnPropertyChanged(nameof(ReviewStatusText));
        OnPropertyChanged(nameof(ReviewPrimaryActionText));
        OnPropertyChanged(nameof(ReviewPrimaryActionAutomationName));
        OnPropertyChanged(nameof(PrepareNewCaptureText));
        OnPropertyChanged(nameof(PrepareNewCaptureAutomationName));
        OnPropertyChanged(nameof(CanPrepareNewCapture));
        OnPropertyChanged(nameof(CanAcceptReview));
        _prepareNewCaptureCommand.NotifyCanExecuteChanged();
        _acceptReviewCommand.NotifyCanExecuteChanged();
    }

    private void RaiseReviewImageProperties()
    {
        OnPropertyChanged(nameof(ReviewImageOptions));
        if (!ReviewImageOptions.Contains(SelectedReviewImage, StringComparer.Ordinal))
        {
            _selectedReviewImage = ReviewImageOptions.FirstOrDefault() ?? "合成結果";
            OnPropertyChanged(nameof(SelectedReviewImage));
        }
        OnPropertyChanged(nameof(ReviewImagePath));
        OnPropertyChanged(nameof(ReviewImageAvailable));
        OnPropertyChanged(nameof(IsReviewImageUnavailable));
        OnPropertyChanged(nameof(CanAcceptReview));
    }

    private void RaiseReadinessProperties()
    {
        foreach (var name in new[] { nameof(ProfileText), nameof(OutputDirectory), nameof(CameraAStatus), nameof(CameraBStatus), nameof(SetupStatusText), nameof(CorrectionText), nameof(PhysicalAdjustmentText), nameof(BlockerText), nameof(CautionText), nameof(InfoText), nameof(OperatingModeDescription), nameof(CaptureButtonText), nameof(CaptureButtonAutomationName), nameof(ProcessingResultLabel), nameof(StageCompositeFreshnessText), nameof(StageSingleLiveText), nameof(StageSingleLiveAliasInPlan), nameof(StageCompositeApplicable), nameof(StageReviewBadgeText), nameof(DualCameraIdentityStatusText), nameof(DualCameraIdentityStatusAutomationName) }) OnPropertyChanged(name);
    }

    /// <summary>
    /// Refreshes every stage Image/placeholder-visibility binding at once. Called whenever
    /// something that feeds those computed properties changes: Live View on/off, the
    /// selected camera or stage mode, a newly produced SIMULATED frame, or a state reset.
    /// </summary>
    private void RaiseStageFrameProperties()
    {
        OnPropertyChanged(nameof(StageSingleLiveImage));
        OnPropertyChanged(nameof(IsStageSingleLiveImageVisible));
        OnPropertyChanged(nameof(IsStageSingleLivePlaceholderVisible));
        OnPropertyChanged(nameof(StageCompositeLiveImage));
        OnPropertyChanged(nameof(IsStageCompositeLiveImageVisible));
        OnPropertyChanged(nameof(IsStageCompositeLivePlaceholderVisible));
        OnPropertyChanged(nameof(StageCompositeStillImage));
        OnPropertyChanged(nameof(IsStageCompositeStillImageVisible));
        OnPropertyChanged(nameof(IsStageCompositeStillPlaceholderVisible));
        OnPropertyChanged(nameof(StageCompositeFreshnessText));
        OnPropertyChanged(nameof(StageSingleLivePeakingOverlay));
        OnPropertyChanged(nameof(IsStageSingleLivePeakingOverlayVisible));
        OnPropertyChanged(nameof(StageCompositeLivePeakingOverlay));
        OnPropertyChanged(nameof(IsStageCompositeLivePeakingOverlayVisible));
        OnPropertyChanged(nameof(TiltRollDegrees));
        OnPropertyChanged(nameof(TiltRollDegreesText));
        OnPropertyChanged(nameof(TiltToleranceChipText));
        RaiseLoupeProperties();
    }

    /// <summary>Refreshes every loupe binding at once. Called by <see cref="RaiseStageFrameProperties"/>
    /// (so any change that could move a stage image also refreshes the loupe crop of it) and
    /// directly by the target-position and zoom setters (which do not otherwise touch the
    /// stage image properties).</summary>
    private void RaiseLoupeProperties()
    {
        OnPropertyChanged(nameof(LoupeCameraAlias));
        OnPropertyChanged(nameof(IsLoupeSourceLive));
        OnPropertyChanged(nameof(LoupeImage));
        OnPropertyChanged(nameof(IsLoupeImageVisible));
        OnPropertyChanged(nameof(IsLoupePlaceholderVisible));
        OnPropertyChanged(nameof(LoupeFreshnessText));
        OnPropertyChanged(nameof(IsLoupeFreshnessVisible));
        OnPropertyChanged(nameof(LoupeSourceLabelText));
        OnPropertyChanged(nameof(LoupeMarkerRelativeX));
        OnPropertyChanged(nameof(LoupeMarkerRelativeY));
        OnPropertyChanged(nameof(IsTargetOverlayVisible));
        OnPropertyChanged(nameof(CanAdjustTarget));
        OnPropertyChanged(nameof(LoupePeakingOverlay));
        OnPropertyChanged(nameof(IsLoupePeakingOverlayVisible));
        OnPropertyChanged(nameof(IsLoupeZoom100Checked));
        OnPropertyChanged(nameof(IsLoupeZoom200Checked));
        OnPropertyChanged(nameof(LoupeFocusX));
        OnPropertyChanged(nameof(LoupeFocusY));
        OnPropertyChanged(nameof(IsLoupeVisible));
        OnPropertyChanged(nameof(IsLoupeMarkerVisible));
    }

    private string FormatNotices(OperatorWarningSeverity severity, string emptyText)
    {
        var messages = OperatorReadinessEvaluator.BuildNotices(_readiness, DateOnly.FromDateTime(DateTime.Today)).Where(notice => notice.Severity == severity).Select(notice => notice.Message).Distinct().ToArray();
        return messages.Length == 0 ? emptyText : string.Join("\n", messages);
    }

    private static string FormatCamera(CameraReadiness camera, bool required) =>
        required
            ? $"構成対象 / {(camera.Connected ? "接続" : "未接続")} / 機体照合 {(camera.IdentityBound ? "済" : "未登録")} / 設定 {(camera.SettingsMatch ? "整合" : "不整合")} / カード {(camera.CardKnownEmpty ? "空を確認" : "要確認")} / ライブ表示 {(camera.LiveViewActive ? "ON" : "OFF")}"
            : "構成対象外 / 一台構成では接続しません";

    private void SetStep(string id, string state)
    {
        var step = ProgressSteps.Single(item => item.Id == id);
        switch (state) { case "completed": step.SetCompleted(); break; case "current": step.SetCurrent(); break; case "failure": step.SetFailure(); break; case "skipped": step.SetSkipped(); break; default: step.SetPending(); break; }
    }

    private void ResetProgress(CapturePlan? capturePlan = null)
    {
        capturePlan ??= CurrentCapturePlan;
        foreach (var step in ProgressSteps) step.SetPending();
        foreach (var alias in new[] { "CAM-A", "CAM-B" }.Where(alias => !capturePlan.RequiredCameraAliases.Contains(alias, StringComparer.Ordinal)))
        {
            SetStep(CaptureStep(alias), "skipped");
            SetStep(PersistStep(alias), "skipped");
        }
        if (capturePlan.OperatingMode == CameraOperatingMode.SingleCamera)
        {
            SetStep("stitch", "skipped");
        }
    }

    private static string CaptureStep(string alias) => alias == "CAM-A" ? "capture-a" : "capture-b";

    private static string PersistStep(string alias) => alias == "CAM-A" ? "persist-a" : "persist-b";

    private static string NoRetryMessage(CapturePlan capturePlan) =>
        capturePlan.OperatingMode == CameraOperatingMode.SingleCamera
            ? "NO AUTO RETRY: FailedPartial後は同じtransactionを再開せず、選択カメラを新しいtransactionで撮り直します。"
            : "NO AUTO RETRY: FailedPartial後は同じtransactionを再開せず、両カメラを新しいtransactionで撮り直します。";

    private void ShowUnexpectedFailure(Exception exception)
    {
        UiState = OperatorUiState.FailedPartial;
        StatusMessage = "SIMULATED shell内で予期しないエラーが発生しました。同じtransactionは再開しません。";
        TechnicalDetail = $"error code: {exception.GetType().Name} / {exception.Message}";
        IsBusy = false;
        RebuildReadiness(preserveOutcomeState: true);
    }

    private void NotifyAllCommands()
    {
        _acceptSafetyCommand.NotifyCanExecuteChanged();
        _declineSafetyCommand.NotifyCanExecuteChanged();
        _captureCommand.NotifyCanExecuteChanged();
        _captureWithAutoFocusCommand.NotifyCanExecuteChanged();
        _diagnosticCommand.NotifyCanExecuteChanged();
        _prepareNewCaptureCommand.NotifyCanExecuteChanged();
        _acceptReviewCommand.NotifyCanExecuteChanged();
        _toggleLiveViewCommand.NotifyCanExecuteChanged();
        _exportCommand.NotifyCanExecuteChanged();
        _exportCaptureRecoveryOnlyOriginalsCommand.NotifyCanExecuteChanged();
        _restitchCommand.NotifyCanExecuteChanged();
        _showDashboardCommand.NotifyCanExecuteChanged();
        _showSetupCommand.NotifyCanExecuteChanged();
        _showCameraSettingsCommand.NotifyCanExecuteChanged();
        _showDiagnosticsCommand.NotifyCanExecuteChanged();
        _autoFocusCommand.NotifyCanExecuteChanged();
        _mfCoarseBackwardCommand.NotifyCanExecuteChanged();
        _mfCoarseForwardCommand.NotifyCanExecuteChanged();
        _mfFineBackwardCommand.NotifyCanExecuteChanged();
        _mfFineForwardCommand.NotifyCanExecuteChanged();
        _togglePeakingCommand.NotifyCanExecuteChanged();
        _switchLiveCameraToTargetDomainCommand.NotifyCanExecuteChanged();
        _showConsentCommand.NotifyCanExecuteChanged();
        _showBindingDemoCommand.NotifyCanExecuteChanged();
        _gridPreset3Command.NotifyCanExecuteChanged();
        _gridPreset4Command.NotifyCanExecuteChanged();
        _gridPreset5Command.NotifyCanExecuteChanged();
        _resetViewCommand.NotifyCanExecuteChanged();
    }
}
