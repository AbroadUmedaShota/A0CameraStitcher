using System.IO;
using System.Windows;
using System.Windows.Automation;
using Microsoft.Win32;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.DualCamera;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.Foundation.OperatorStatus;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.Simulated;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

namespace A0CameraStitcher.M3.OperatorShell;

public partial class MainWindow : Window
{
    private readonly CancellationTokenSource _lifetime = new();
    private readonly OperatorShellViewModel _viewModel;
    private readonly string _dualProductRoot;
    private readonly string _historicalReviewKind;
    private OperatorStatusServer? _statusServer;
    private OperatorReviewDisplayServer? _reviewDisplayServer;
    private readonly HardwareSingleAppSessionLease? _sessionLease;
    private readonly DualCameraAgentLifecycle? _dualAgentLifecycle;
    private readonly IWpdAgentHost? _wpdAgentHost;
    private readonly DispatcherTimer? _dualBindingHostLifetimeMonitor;
    private readonly ISimulatedLiveViewFrameSource _liveViewFrameSource = new SimulatedTestImageFrameSource();
    private readonly ISimulatedLiveViewFramePump _liveViewFramePump = new SimulatedLiveViewFramePump();

    // Target reticle (□) drag state (issue #30). Mouse capture keeps MouseMove/MouseUp routed
    // to whichever element started the drag even if the pointer leaves its bounds, so a single
    // pair of shared handlers below serves both the stage's coarse drag and the loupe's fine
    // drag — only the reference area (for delta normalization) and the apply delegate (coarse
    // vs. fine) differ per drag source. All target-position math itself lives in the
    // ViewModel (MoveTargetByStageDrag/MoveTargetByLoupeDrag); this code-behind only turns
    // mouse pixel deltas into normalized 0..1 deltas.
    private FrameworkElement? _targetDragElement;
    private FrameworkElement? _targetDragReferenceArea;
    private Point _targetDragLastPoint;
    private Action<double, double>? _targetDragApply;
    private bool _shutdownStarted;
    private bool _shutdownComplete;

    // 拡大エリアの一辺と、カーソルとの間隔。MainWindow.xaml の LoupePanel と合わせる。
    private const double LoupePanelSize = 236;
    private const double LoupeCursorGap = 24;

    public MainWindow(
        DualCameraExecutionEnvironment environment = DualCameraExecutionEnvironment.TestSynthetic,
        string? dualCameraAgentExecutablePath = null,
        string? dualWpdCameraMapPath = null,
        bool captureRecoveryOnly = false,
        string? approvedCaptureProfilePath = null,
        string? dualIdentityProofPath = null,
        int captureRecoveryRunCount = 1,
        string? wpdCameraAgentExecutablePath = null)
        : this(environment, dualCameraAgentExecutablePath, dualWpdCameraMapPath, captureRecoveryOnly,
            approvedCaptureProfilePath, dualIdentityProofPath, captureRecoveryRunCount, null, null, null, null,
            wpdCameraAgentExecutablePath is null
                ? null
                : new WpdCaptureStageViewModel(new WpdCameraAgentLifecycleV3(AppContext.BaseDirectory, wpdCameraAgentExecutablePath)))
    {
    }

    // Isolated software-only product root for the OperatorShell test assembly.
    internal MainWindow(string syntheticTestRoot)
        : this(DualCameraExecutionEnvironment.TestSynthetic, null, null, false, null, null, 1,
            Path.GetFullPath(syntheticTestRoot), null, null, null)
    {
    }

    // Isolated software-only product root with the WPD live stage on a fake Agent life. For the test assembly only.
    // The window is composed as the production WPD route is (the hardware dual environment), so a test sees the
    // same overlays, gates and texts. The only differences are at the border: the product root, the Agent life and
    // no exclusive OS lease, because a test root never touches a camera.
    internal MainWindow(string syntheticTestRoot, IWpdAgentHost wpdAgentHost, WpdLiveStageOptions? wpdLiveStageOptions)
        : this(DualCameraExecutionEnvironment.HardwareDual, null, null, false, null, null, 1,
            Path.GetFullPath(syntheticTestRoot), wpdAgentHost ?? throw new ArgumentNullException(nameof(wpdAgentHost)),
            wpdLiveStageOptions, null)
    {
    }

    // The earlier joined video screen can still be exercised with a fake Agent and isolated data.
    internal MainWindow(string syntheticTestRoot, WpdCompositeStageViewModel compositeStage)
        : this(DualCameraExecutionEnvironment.HardwareDual, null, null, false, null, null, 1,
            Path.GetFullPath(syntheticTestRoot), null, null,
            compositeStage ?? throw new ArgumentNullException(nameof(compositeStage)))
    {
    }

    internal MainWindow(string syntheticTestRoot, WpdCaptureStageViewModel captureStage)
        : this(DualCameraExecutionEnvironment.HardwareDual, null, null, false, null, null, 1,
            Path.GetFullPath(syntheticTestRoot), null, null, null,
            captureStage ?? throw new ArgumentNullException(nameof(captureStage)))
    {
    }

    private MainWindow(DualCameraExecutionEnvironment environment, string? dualCameraAgentExecutablePath,
        string? dualWpdCameraMapPath, bool captureRecoveryOnly, string? approvedCaptureProfilePath,
        string? dualIdentityProofPath, int captureRecoveryRunCount, string? syntheticTestRoot,
        IWpdAgentHost? wpdAgentHost, WpdLiveStageOptions? wpdLiveStageOptions,
        WpdCompositeStageViewModel? compositeStage, WpdCaptureStageViewModel? captureStage = null)
    {
        if (captureRecoveryOnly && environment != DualCameraExecutionEnvironment.HardwareDual)
        {
            throw new ArgumentException(
                "CaptureRecoveryOnly requires the explicit HardwareDual environment.",
                nameof(captureRecoveryOnly));
        }
        if (captureRecoveryOnly &&
            (string.IsNullOrWhiteSpace(approvedCaptureProfilePath) ||
             string.IsNullOrWhiteSpace(dualIdentityProofPath)))
        {
            throw new ArgumentException(
                "CaptureRecoveryOnly requires explicit approved capture-profile and dual-identity-proof files.",
                nameof(approvedCaptureProfilePath));
        }
        if (captureRecoveryRunCount is not (1 or CaptureRecoveryOnlyFiveRunCoordinator.RequestedCount) ||
            (captureRecoveryRunCount == CaptureRecoveryOnlyFiveRunCoordinator.RequestedCount && !captureRecoveryOnly))
        {
            throw new ArgumentException(
                "CaptureRecoveryOnly run count must be the default 1 or the explicit value 5.",
                nameof(captureRecoveryRunCount));
        }

        // A test root may stand in for the hardware environment only together with a fake WPD Agent life.
        if (syntheticTestRoot is not null && environment != DualCameraExecutionEnvironment.TestSynthetic &&
            wpdAgentHost is null && compositeStage is null && captureStage is null)
            throw new ArgumentException("Synthetic test root cannot be used with hardware.", nameof(syntheticTestRoot));
        if (wpdAgentHost is not null && environment != DualCameraExecutionEnvironment.HardwareDual)
            throw new ArgumentException("The WPD route runs only in the hardware environment.", nameof(wpdAgentHost));
        // A test root never starts a real Agent: the host that does is refused there.
        if (syntheticTestRoot is not null && wpdAgentHost is WpdCameraAgentLifecycle)
            throw new ArgumentException("A test root cannot be combined with the real Agent life.", nameof(wpdAgentHost));
        if (compositeStage is not null &&
            (environment != DualCameraExecutionEnvironment.HardwareDual || syntheticTestRoot is null ||
             compositeStage.StartsRealAgent || wpdAgentHost is not null))
            throw new ArgumentException("The stage 2 window requires a fake Agent and an isolated hardware-dual test root.", nameof(compositeStage));
        if (captureStage is not null &&
            (environment != DualCameraExecutionEnvironment.HardwareDual || wpdAgentHost is not null || compositeStage is not null))
            throw new ArgumentException("The capture stage requires the hardware dual WPD route.", nameof(captureStage));
        if (captureStage is not null && captureStage.StartsRealAgent != (syntheticTestRoot is null))
            throw new ArgumentException("The capture stage requires a product root for a real Agent or an isolated root for a fake Agent.", nameof(captureStage));
        if ((wpdAgentHost is not null || compositeStage is not null || captureStage is not null) &&
            (captureRecoveryOnly || dualWpdCameraMapPath is not null || dualCameraAgentExecutablePath is not null))
            throw new ArgumentException("The WPD route takes none of the dual Camera Agent options.");

        // The WPD route takes the same lease: it is a hardware operator window too.
        _wpdAgentHost = wpdAgentHost;
        // HardwareDual shares the same exclusive OS-lease Single uses: at most one
        // hardware operator window (Single or Dual) may be open in this Windows logon
        // session, so a mode switch can only start Dual after Single has fully exited.
        // A window on a test root takes no lease: it never touches a camera, and tests build windows one after another.
        _sessionLease = environment == DualCameraExecutionEnvironment.HardwareDual && syntheticTestRoot is null
            ? HardwareSingleAppSessionLease.Acquire()
            : null;
        try
        {
            InitializeComponent();
            var simulatedRoot = syntheticTestRoot is null ? Path.Combine(
                Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                "A0CameraStitcher",
                "m3-simulated") : Path.Combine(syntheticTestRoot, "simulated");
            var dualProductRoot = syntheticTestRoot is null ? Path.Combine(
                Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                "A0CameraStitcher",
                environment == DualCameraExecutionEnvironment.HardwareDual
                    ? "dual-camera-hardware-products"
                    : "dual-camera-test-synthetic-products") : Path.Combine(syntheticTestRoot, "product");
            IHardwareDualCaptureRecoveryOnlyWorkflow? captureRecoveryOnlyWorkflow = null;
            CaptureRecoveryOnlyFiveRunCoordinator? captureRecoveryOnlyFiveRunCoordinator = null;
            // The WPD route has no dual Camera Agent and no WPD camera map: its Agent finds its own.
            if (environment == DualCameraExecutionEnvironment.HardwareDual && captureStage is null && _wpdAgentHost is null && compositeStage is null &&
                syntheticTestRoot is null)
            {
                var resolvedCaptureProfilePath = captureRecoveryOnly
                    ? Path.GetFullPath(approvedCaptureProfilePath!)
                    : Path.Combine(dualProductRoot, "camera-agent", "approved-dual-capture-profile.json");
                var resolvedIdentityProofPath = captureRecoveryOnly
                    ? Path.GetFullPath(dualIdentityProofPath!)
                    : Path.Combine(dualProductRoot, "phase0", "dual-identity-proof.json");
                _dualAgentLifecycle = new DualCameraAgentLifecycle(
                    CameraAgentExecutablePolicy.Resolve(
                        AppContext.BaseDirectory,
                        dualCameraAgentExecutablePath ?? Path.Combine(
                            AppContext.BaseDirectory,
                            "A0CameraStitcher.DualCameraAgent.exe")),
                    Path.Combine(dualProductRoot, "agent-pair-journal"),
                    resolvedCaptureProfilePath,
                    resolvedIdentityProofPath,
                    dualWpdCameraMapPath ?? throw new ArgumentException(
                        "HardwareDual requires an existing WPD camera map.",
                        nameof(dualWpdCameraMapPath)));
                if (captureRecoveryOnly)
                {
                    var captureProfile = HardwareDualCaptureRecoveryOnlyProfileFile.Load(
                        resolvedCaptureProfilePath);
                    captureRecoveryOnlyWorkflow = new HardwareDualCaptureRecoveryOnlyWorkflow(
                        dualProductRoot,
                        _dualAgentLifecycle,
                        _dualAgentLifecycle,
                        captureProfile);
                    if (captureRecoveryRunCount == CaptureRecoveryOnlyFiveRunCoordinator.RequestedCount)
                    {
                        var evidenceWriter = new CaptureRecoveryOnlyRunEvidenceWriter(
                            Path.Combine(dualProductRoot, "capture-recovery-only-evidence"));
                        captureRecoveryOnlyFiveRunCoordinator = new CaptureRecoveryOnlyFiveRunCoordinator(
                            captureRecoveryOnlyWorkflow,
                            evidenceWriter);
                    }
                }
            }
            // The product identity source remains unconfigured (HardwarePending):
            // wiring the operator's one-process binding transport does not make the
            // product capture identity Ready or permit a capture by itself.
            _dualProductRoot = dualProductRoot;
            _historicalReviewKind = environment == DualCameraExecutionEnvironment.HardwareDual ? "Product" : "Simulated";
            if (captureStage is not null)
            {
                captureStage.Confirm ??= ConfirmWpdCaptureOperation;
                captureStage.ChooseExportFile ??= ChooseWpdExportFile;
                captureStage.ExportNaming.ChooseFolder ??= ChooseWpdExportFolder;
                captureStage.ShowSeamReview ??= ShowWpdSeamReview;
            }
            _viewModel = new OperatorShellViewModel(
                new SimulationFoundationService(simulatedRoot),
                DualCameraProductComposition.Create(dualProductRoot, environment, _dualAgentLifecycle),
                liveViewFramePump: environment == DualCameraExecutionEnvironment.HardwareDual
                    ? null
                    : _liveViewFramePump,
                liveViewFrameSource: environment == DualCameraExecutionEnvironment.HardwareDual
                    ? null
                    : _liveViewFrameSource,
                dualBindingTransport: _dualAgentLifecycle,
                captureRecoveryOnlyWorkflow: captureRecoveryOnlyWorkflow,
                captureRecoveryOnlyFiveRunCoordinator: captureRecoveryOnlyFiveRunCoordinator,
                operatorReviewStore: new FileOperatorReviewStore(Path.Combine(dualProductRoot, "operator-review")),
                wpdLiveStage: _wpdAgentHost is null ? null : new WpdLiveStageViewModel(_wpdAgentHost, wpdLiveStageOptions),
                wpdCompositeStage: compositeStage,
                wpdCaptureStage: captureStage);
            DataContext = _viewModel;
            if (_dualAgentLifecycle is not null)
            {
                _dualBindingHostLifetimeMonitor = new DispatcherTimer(
                    DispatcherPriority.Background,
                    Dispatcher)
                {
                    Interval = TimeSpan.FromMilliseconds(500),
                };
                _dualBindingHostLifetimeMonitor.Tick += OnDualBindingHostLifetimeMonitorTick;
            }
            Loaded += OnLoaded;
            SourceInitialized += OnSourceInitialized;
            DpiChanged += (_, _) => FitRootCanvas();
            Closing += OnClosing;
            // Start last: a later constructor failure must not leave an observation endpoint alive.
            // Observation only: reads the same UI gates on the Dispatcher and never dispatches commands.
            try
            {
                _statusServer = new OperatorStatusServer(async token =>
                    await Dispatcher.InvokeAsync(() => new OperatorStatusSnapshot(
                        environment == DualCameraExecutionEnvironment.HardwareDual ? "HardwareDual" : "Simulated",
                        _viewModel.UiState.ToString(), _viewModel.IsBusy, _viewModel.IsLiveViewActive,
                        !_shutdownStarted && _viewModel.CanCapture,
                        !_shutdownStarted && _viewModel.CanOpenHistoricalReview, _shutdownStarted),
                        DispatcherPriority.Background, token));
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidOperationException or NotSupportedException)
            {
                // Missing observation is not a camera failure and must not change existing operation gates.
                _statusServer = null;
            }
            if (_statusServer is not null)
            {
                try { _reviewDisplayServer = new OperatorReviewDisplayServer(ShowVerifiedReviewAsync); }
                catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidOperationException or NotSupportedException)
                {
                    _reviewDisplayServer = null;
                }
            }
        }
        catch
        {
            _liveViewFramePump.Dispose();
            _sessionLease?.Dispose();
            throw;
        }
    }

    private async void OnLoaded(object sender, RoutedEventArgs eventArgs)
    {
        Loaded -= OnLoaded;
        try
        {
            await _viewModel.InitializeAsync(_lifetime.Token);
            // The WPD route starts its Agent here, closed. The live view starts only when a person presses the button.
            await _viewModel.InitializeWpdLiveStageAsync(_lifetime.Token);
            _dualBindingHostLifetimeMonitor?.Start();
        }
        catch (OperationCanceledException) when (_lifetime.IsCancellationRequested)
        {
            // HardwareSingleCameraWindow.OnLoaded と同様、ウィンドウを閉じたことによる
            // 起動時クエリのキャンセルは無視する（issue #142 症状3）。それ以外の失敗は
            // OperatorShellViewModel.InitializeAsync 側で fail-closed に捕捉済み。
        }
        catch (Exception exception)
        {
            // #465: async void の中で想定外の例外が出ると、窓を出したままにせず、何も言わずにアプリごと落ちていた。
            // 取れる例外はここで受けて、窓は出したまま 1 回だけ知らせる。続けられない例外と、短い間に続けて出る例外は
            // 受けず、これまでどおり落とす。この例外には、カメラ用のプログラムの起動の失敗として出す口が無いので
            // （WpdCaptureStageViewModel の中の持ち場）、アプリ全体の知らせと同じ文を使う。
            if (!App.TryReportUnexpected(exception, "main-window-loaded"))
            {
                throw;
            }

            // 起動の後で始める見張りは、起動が途中で終わっても止めたままにしない（見張りは見るだけで、何も送らない）。
            if (!_lifetime.IsCancellationRequested)
            {
                _dualBindingHostLifetimeMonitor?.Start();
            }
        }
    }

    private void OnOpenHistoricalReview(object sender, RoutedEventArgs eventArgs)
    {
        if (_shutdownStarted || !_viewModel.TryBeginHistoricalReview()) return;
        try
        {
            var adapter = DualCameraProductComposition.CreateHistoricalReviewAdapter();
            var history = new HistoricalReviewWindow(_dualProductRoot, adapter, _historicalReviewKind) { Owner = this };
            history.ShowDialog();
            foreach (var accepted in history.AcceptedReviews) _viewModel.ObserveHistoricalAcceptance(accepted);
        }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or ArgumentException or NotSupportedException)
        {
            MessageBox.Show(this, "履歴を正常に処理できませんでした。採用状態は履歴を読み直して確認してください。", "未採用の履歴", MessageBoxButton.OK, MessageBoxImage.Warning);
        }
        finally { _viewModel.EndHistoricalReview(); }
    }

    private void OnOpenSavedEvaluationConditions(object sender, RoutedEventArgs eventArgs)
    {
        if (_shutdownStarted || !_viewModel.TryBeginHistoricalReview()) return;
        try { new SavedEvaluationConditionsWindow { Owner = this }.ShowDialog(); }
        finally { _viewModel.EndHistoricalReview(); }
    }

    private async Task<ReviewDisplayOutcome> ShowVerifiedReviewAsync(ReviewDisplayRequest request, CancellationToken token)
    {
        var reserved = await Dispatcher.InvokeAsync(() =>
            !_shutdownStarted && IsLoaded && _viewModel.TryBeginHistoricalReview(),
            DispatcherPriority.Background, token);
        if (!reserved) return ReviewDisplayOutcome.NotReady;
        var shown = false;
        try
        {
            var store = new FileOperatorReviewStore(Path.Combine(_dualProductRoot, "operator-review"));
            var pending = await store.ReadOneReadOnlyAsync(request.ResultId, token).ConfigureAwait(false);
            if (pending.State != "Pending" || pending.ReviewKind != _historicalReviewKind)
                return ReviewDisplayOutcome.Unavailable;
            var adapter = DualCameraProductComposition.CreateHistoricalReviewAdapter();
            var artifacts = await adapter.VerifyHistoricalReviewAsync(_dualProductRoot, pending, token).ConfigureAwait(false);
            var after = await store.ReadOneReadOnlyAsync(request.ResultId, token).ConfigureAwait(false);
            if (after != pending) return ReviewDisplayOutcome.Unavailable;
            var selected = request.Image switch
            {
                "stitched" => (Path: artifacts.StitchedPath, Hash: artifacts.StitchedSha256),
                "cam-a" => SelectOriginal("CAM-A"),
                "cam-b" => SelectOriginal("CAM-B"),
                _ => throw new ArgumentException("Invalid image choice."),
            };
            (string Path, string Hash) SelectOriginal(string alias)
            {
                var original = artifacts.Originals.Single(item => item.Alias == alias);
                return (original.Path, original.Sha256);
            }
            var outcome = await Dispatcher.InvokeAsync(() =>
            {
                token.ThrowIfCancellationRequested();
                if (_shutdownStarted || !IsLoaded) return ReviewDisplayOutcome.NotReady;
                var seam = request.Image == "stitched"
                    ? StitchSeamNavigationManifestReader.TryReadForStitchedOutput(selected.Path) : null;
                var viewer = new ReviewImageWindow(selected.Path, seam, selected.Hash)
                {
                    Owner = this,
                    Title = _historicalReviewKind == "Simulated"
                        ? "模擬結果の照会（SIMULATED・採用不可）" : "保存結果の照会（採用不可）",
                };
                viewer.Closed += (_, _) => _viewModel.EndHistoricalReview();
                viewer.Show();
                shown = true;
                return ReviewDisplayOutcome.Displayed;
            }, DispatcherPriority.Background, token);
            return outcome;
        }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or
            ArgumentException or InvalidOperationException or NotSupportedException or System.Text.Json.JsonException or
            FormatException or System.ComponentModel.Win32Exception)
        {
            return ReviewDisplayOutcome.Unavailable;
        }
        finally
        {
            if (!shown && !Dispatcher.HasShutdownStarted)
                await Dispatcher.InvokeAsync(() => _viewModel.EndHistoricalReview(), DispatcherPriority.Background);
        }
    }

    private void OnOpenReviewImage(object sender, RoutedEventArgs eventArgs)
    {
        var path = _viewModel.ReviewImagePath;
        if (string.IsNullOrWhiteSpace(path) || !File.Exists(path))
        {
            MessageBox.Show(this, "検証済みの画像ファイルを開けません。採用はできません。", "結果確認", MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }

        try
        {
            var seamPoint = _viewModel.SelectedReviewImage == "合成結果"
                ? StitchSeamNavigationManifestReader.TryReadForStitchedOutput(path)
                : null;
            new ReviewImageWindow(path, seamPoint) { Owner = this }.ShowDialog();
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException or NotSupportedException or ArgumentException)
        {
            MessageBox.Show(this, $"画像を開けませんでした: {exception.GetType().Name}", "結果確認", MessageBoxButton.OK, MessageBoxImage.Warning);
        }
    }

    // GitHub Issue #94: 以前は async void の Closed ハンドラで await していたが、最後の
    // ウィンドウの Closed 後は WPF(既定 ShutdownMode=OnLastWindowClose)が即
    // Application.Shutdown() を呼び、Dispatcher が停止して await 以降の継続が二度と
    // 実行されなかった(_dualAgentLifecycle.DisposeAsync・_liveViewFramePump.Dispose 等が
    // 飛ぶ)。Closing でいったんキャンセルしてウィンドウ(と Dispatcher)を生かしたまま
    // 非同期シャットダウンを完走させ、完了後に改めて Close() する。
    private async void OnClosing(object? sender, System.ComponentModel.CancelEventArgs eventArgs)
    {
        if (_shutdownComplete)
        {
            return;
        }
        eventArgs.Cancel = true;
        if (_shutdownStarted)
        {
            return;
        }
        // A result that was not output is put away only after a person says so (#451). Going back leaves everything as it was.
        if (_viewModel.WpdCaptureStage is { } captureStage && !captureStage.ConfirmCloseWithResult())
        {
            return;
        }
        _shutdownStarted = true;
        // Issue #239: the order of this close attempt lives in HardwareDualWindowCloseSequence so
        // that the tests run the same code. This handler only supplies the window's own actions.
        var monitorWasRunning = false;
        HardwareDualWindowAgentCloseSteps? agentSteps = null;
        if (_dualAgentLifecycle is { } agentLifecycle)
        {
            agentSteps = new HardwareDualWindowAgentCloseSteps(
                BeginConfirmation: () => _viewModel.DualBinding.BeginShutdownConfirmation(),
                CancelBindingAsync: () => _viewModel.DualBinding.CancelBindingOnShutdownAsync(),
                DisposeAgentAsync: agentLifecycle.DisposeAsync,
                ReleaseExclusiveLease: () => _sessionLease?.Dispose(),
                EstimateRemainingAgentLifetime: () => DualCameraAgentLifecycle.EstimateRemainingAgentLifetime(
                    agentLifecycle.CurrentProcessStartTimeUtc, DateTimeOffset.UtcNow),
                ReportBlocked: (code, detail, remaining) =>
                    _viewModel.DualBinding.ReportShutdownBlocked(code, detail, remaining),
                EndConfirmation: () => _viewModel.DualBinding.EndShutdownConfirmation(),
                EnableWindow: () =>
                {
                    _shutdownStarted = false;
                    IsEnabled = true;
                },
                RestartHostLifetimeMonitor: () =>
                {
                    if (monitorWasRunning)
                    {
                        _dualBindingHostLifetimeMonitor?.Start();
                    }
                });
        }

        try
        {
            var outcome = await HardwareDualWindowCloseSequence.RunAsync(new HardwareDualWindowCloseSteps(
                StopHostLifetimeMonitor: () =>
                {
                    monitorWasRunning = _dualBindingHostLifetimeMonitor?.IsEnabled == true;
                    _dualBindingHostLifetimeMonitor?.Stop();
                },
                DisableWindow: () => IsEnabled = false,
                CancelWindowLifetime: () => _lifetime.Cancel(),
                Agent: agentSteps));
            if (!outcome.Completed)
            {
                return;
            }

            if (!await ShutdownWpdLiveStageAsync())
            {
                return;
            }
        }
        catch (Exception exception) when (!UnhandledExceptionPolicy.IsUnrecoverable(exception))
        {
            // #465: 想定外の例外がカメラ用プログラムの停止の確認より前に出た。窓を無効にしたまま「閉じている途中」で止まると、
            // 押せない窓が残り、もう一度閉じる事もできない。停止は確認できていないので、閉じる流れは進めず、窓を使える状態に戻して
            // 知らせる（確認できない時の今までの扱いと同じ。もう一度閉じる操作は新しい試みになる）。
            _shutdownStarted = false;
            IsEnabled = true;
            if (monitorWasRunning)
            {
                _dualBindingHostLifetimeMonitor?.Start();
            }

            if (!App.TryReportUnexpected(exception, "main-window-closing"))
            {
                throw;
            }

            return;
        }

        // カメラ用プログラムの停止は確認できた。ここから先は片付けだけなので、1 つが失敗しても残りを続けて、閉じる流れを終わらせる。
        await FinishCloseStepAsync(async () =>
        {
            if (_reviewDisplayServer is not null) await _reviewDisplayServer.DisposeAsync();
        });
        await FinishCloseStepAsync(async () =>
        {
            if (_statusServer is not null) await _statusServer.DisposeAsync();
        });
        await FinishCloseStepAsync(() =>
        {
            _viewModel.WpdCaptureStage?.Close();
            return Task.CompletedTask;
        });
        await FinishCloseStepAsync(() =>
        {
            _liveViewFramePump.Dispose();
            return Task.CompletedTask;
        });
        await FinishCloseStepAsync(() =>
        {
            _lifetime.Dispose();
            return Task.CompletedTask;
        });
        await FinishCloseStepAsync(() =>
        {
            _sessionLease?.Dispose();
            return Task.CompletedTask;
        });
        _shutdownComplete = true;
        Close();
    }

    // One clean-up step after the Agent is confirmed stopped. A failure is written to the diagnostic record and does not stop the steps
    // after it: the window must end up closed, not disabled halfway (#465). The order of the steps is the caller's and is not changed.
    private static async Task FinishCloseStepAsync(Func<Task> step)
    {
        try
        {
            await step().ConfigureAwait(true);
        }
        catch (Exception exception) when (!UnhandledExceptionPolicy.IsUnrecoverable(exception))
        {
            System.Diagnostics.Trace.TraceError(
                $"close-step-failed kind={UnhandledExceptionPolicy.KindName(exception)}");
        }
    }

    // The WPD route's Agent is asked to stop and waited for before the window closes. An Agent that is not confirmed
    // stopped keeps the window open and says why; closing again is a new attempt.
    private async Task<bool> ShutdownWpdLiveStageAsync()
    {
        if (_viewModel.WpdLiveStage is null && _viewModel.WpdCompositeStage is null && _viewModel.WpdCaptureStage is null)
        {
            return true;
        }

        WpdAgentShutdownResult result;
        try
        {
            result = _viewModel.WpdCaptureStage is { } captureStage
                ? await captureStage.ShutdownAsync()
                : _viewModel.WpdLiveStage is { } wpdStage
                ? await wpdStage.ShutdownAsync()
                : await _viewModel.WpdCompositeStage!.ShutdownAsync();
        }
        catch (OperationCanceledException)
        {
            // The sentence of the capture screen is the screen's own (the stage says it and marks the screen); the other routes keep theirs.
            result = _viewModel.WpdCaptureStage is { } stage
                ? stage.CloseNotConfirmed()
                : new WpdAgentShutdownResult(false, WpdLiveStageText.AlertCloseNotConfirmed);
        }

        if (result.Completed)
        {
            return true;
        }

        _shutdownStarted = false;
        IsEnabled = true;
        MessageBox.Show(
            this,
            result.Message.Length > 0 ? result.Message : WpdLiveStageText.AlertCloseNotConfirmed,
            "A0 Camera Stitcher — カメラ用のプログラムを閉じられません",
            MessageBoxButton.OK,
            MessageBoxImage.Warning);
        return false;
    }

    // ---- the swap of the two cameras by dragging a heading band onto the other (#463) ----
    // The window only forwards one drag: the band of a camera is grabbed, and it is let go over the band of the other camera. The capture stage
    // decides whether the swap may be sent, and the Agent decides the rest. A drag that ends anywhere else, or whose capture is lost, sends
    // nothing; the click that activates the window is eaten over a band (OnWindowMessage), so it never starts a drag; and a drag never sends an
    // AF press, because the bands are not the pictures.
    private const string WpdPaneBandId = "WpdPaneBand";
    private readonly WpdBandDrag _bandDrag = new();

    private void OnWpdPaneBandMouseLeftButtonDown(object sender, MouseButtonEventArgs eventArgs)
    {
        if (eventArgs.ChangedButton != MouseButton.Left || eventArgs.ClickCount != 1 ||
            sender is not FrameworkElement { DataContext: WpdLivePaneViewModel pane } band)
        {
            return;
        }

        _bandDrag.Begin(pane.Alias);
        band.CaptureMouse();
        eventArgs.Handled = true;
    }

    private void OnWpdPaneBandMouseLeftButtonUp(object sender, MouseButtonEventArgs eventArgs)
    {
        if (!_bandDrag.IsActive || sender is not FrameworkElement band)
        {
            return;
        }

        // The band under the pointer is found by a hit test: the grabbed band holds the mouse, so the event names the grabbed band itself.
        var drop = _bandDrag.End(BandAliasUnderPointer());
        band.ReleaseMouseCapture();
        eventArgs.Handled = true;
        if (drop is not null && _viewModel.WpdCaptureStage is { } stage)
        {
            stage.DropBand(drop);
        }
    }

    private void OnWpdPaneBandLostMouseCapture(object sender, MouseEventArgs eventArgs) => _bandDrag.Cancel();

    private string? BandAliasUnderPointer()
    {
        var current = InputHitTest(Mouse.GetPosition(this)) as DependencyObject;
        while (current is not null)
        {
            if (current is FrameworkElement { DataContext: WpdLivePaneViewModel pane } element &&
                AutomationProperties.GetAutomationId(element) == WpdPaneBandId)
            {
                return pane.Alias;
            }

            current = current is Visual ? VisualTreeHelper.GetParent(current) : (current as FrameworkContentElement)?.Parent;
        }

        return null;
    }

    // ---- the AF area move on the per-camera pictures (#351, #426) and on the joined picture (#442) ----
    // The window only forwards a person's left click on the picture of one camera or on the joined picture, with the position in the pixels of that picture's JPEG.
    // What the Agent allows, the pixel and the press are decided by the capture stage; nothing is computed here.

    private void OnWpdAfPictureMouseLeftButtonDown(object sender, MouseButtonEventArgs eventArgs)
    {
        // One press of the left button is one click. The second press of a double click and any other button send nothing.
        if (eventArgs.ChangedButton != MouseButton.Left || eventArgs.ClickCount != 1 ||
            sender is not FrameworkElement { DataContext: WpdLivePaneViewModel pane } picture ||
            _viewModel.WpdCaptureStage is not { } stage)
        {
            return;
        }

        // The position is in the grid's own coordinates, which are the pixels of the JPEG as the camera sent it. A picture drawn turned
        // (#463) is turned by the grid's layout transform, which GetPosition takes back, so the click reaches the same pixel either way.
        var position = eventArgs.GetPosition(picture);
        eventArgs.Handled = true;
        stage.AfClickCommand.Execute(new WpdAfClick(pane.Alias, position.X, position.Y));
    }

    // The same for the joined picture (#442): one press of the left button moves the AF frames of both cameras, and the second and later presses
    // of a double click send nothing (the AF at the frames is Ctrl+F, below). The position is in the pixels of the joined picture's JPEG; the
    // Agent finds each camera's place and decides what applies.
    private void OnWpdJoinedPictureMouseLeftButtonDown(object sender, MouseButtonEventArgs eventArgs)
    {
        if (eventArgs.ChangedButton != MouseButton.Left ||
            sender is not FrameworkElement picture || _viewModel.WpdCaptureStage is not { } stage)
        {
            return;
        }

        // The second and later presses of a double click are taken here and send nothing, so that nothing above the picture acts on them.
        if (eventArgs.ClickCount != 1)
        {
            eventArgs.Handled = true;
            return;
        }

        var position = eventArgs.GetPosition(picture);
        eventArgs.Handled = true;
        stage.JoinedMoveCommand.Execute(new WpdJoinedAfClick(position.X, position.Y));
    }

    private void OnSourceInitialized(object? sender, EventArgs eventArgs)
    {
        SourceInitialized -= OnSourceInitialized;
        if (PresentationSource.FromVisual(this) is HwndSource source)
        {
            source.AddHook(OnWindowMessage);
        }
    }

    // The click that brings the window to the front is not an instruction: over a picture of the AF area move (a camera's own picture or the
    // joined one) it activates the window and is eaten, as in the development window, so it never reaches the handlers above.
    private IntPtr OnWindowMessage(IntPtr hwnd, int message, IntPtr wParam, IntPtr lParam, ref bool handled)
    {
        if (message != WpdAfActivationClick.MessageMouseActivate || IsActive)
        {
            return IntPtr.Zero;
        }

        try
        {
            if (!WpdAfActivationClick.IsEaten(IsActive, lParam.ToInt64(), IsMouseOverWpdAfPicture()))
            {
                return IntPtr.Zero;
            }
        }
        catch (Exception exception) when (exception is InvalidOperationException or ArgumentException)
        {
            // A window that cannot say where the cursor is leaves the click as it is.
            return IntPtr.Zero;
        }

        handled = true;
        return (IntPtr)WpdAfActivationClick.ActivateAndEat;
    }

    private bool IsMouseOverWpdAfPicture()
    {
        var current = InputHitTest(Mouse.GetPosition(this)) as DependencyObject;
        while (current is not null)
        {
            if (current is FrameworkElement element &&
                AutomationProperties.GetAutomationId(element) is "WpdAfPicture" or "WpdJoinedPicture" or WpdPaneBandId)
            {
                return true;
            }

            current = current is Visual ? VisualTreeHelper.GetParent(current) : (current as FrameworkContentElement)?.Parent;
        }

        return false;
    }

    private bool ConfirmWpdCaptureOperation(WpdV3Confirm confirm)
    {
        var dialog = new Window
        {
            Owner = this,
            Title = "確認",
            Width = 470,
            SizeToContent = SizeToContent.Height,
            WindowStartupLocation = WindowStartupLocation.CenterOwner,
            ResizeMode = ResizeMode.NoResize,
            ShowInTaskbar = false,
            Background = (Brush)FindResource("CardBrush"),
            // The main window sets no Foreground, so its own value is the system's black, which cannot be read on the card colour.
            Foreground = (Brush)FindResource("TextPrimaryBrush"),
            FontFamily = FontFamily,
            Resources = Resources,
        };
        var accept = new Button { Content = confirm.Accept, MinWidth = 100, Padding = new Thickness(10, 5, 10, 5) };
        accept.Click += (_, _) => dialog.DialogResult = true;
        var cancel = new Button { Content = confirm.Cancel, IsCancel = true, MinWidth = 100, Margin = new Thickness(8, 0, 0, 0) };
        var buttons = new WrapPanel { HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 16, 0, 0) };
        buttons.Children.Add(accept);
        buttons.Children.Add(cancel);
        var content = new StackPanel { Margin = new Thickness(16) };
        content.Children.Add(new TextBlock
        {
            Text = confirm.Text,
            TextWrapping = TextWrapping.Wrap,
            Foreground = (Brush)FindResource("TextPrimaryBrush"),
        });
        content.Children.Add(buttons);
        dialog.Content = content;
        return dialog.ShowDialog() == true;
    }

    // The window owns nothing of the picture: it shows the model the stage made from the checked bytes of the result.
    private void ShowWpdSeamReview(WpdSeamReviewViewModel model) =>
        new WpdSeamReviewWindow(model) { Owner = this }.ShowDialog();

    private string? ChooseWpdExportFile()
    {
        var dialog = new SaveFileDialog
        {
            Title = "合成画像を書き出す",
            Filter = "JPEG 画像 (*.jpg;*.jpeg)|*.jpg;*.jpeg",
            DefaultExt = ".jpg",
            AddExtension = true,
            // The export never replaces a file, so the Windows question "replace it?" would promise something that does not happen.
            OverwritePrompt = false,
        };
        return dialog.ShowDialog(this) == true ? dialog.FileName : null;
    }

    // The folder the output button writes into. Whether the chosen folder can be used is decided by the naming card, not here.
    private string? ChooseWpdExportFolder(string? current)
    {
        var dialog = new OpenFolderDialog
        {
            Title = "撮影結果の保存先を選択",
            Multiselect = false,
        };
        // The naming card gives the present folder only when its last look, made off this thread, found it (#458). The folder is not
        // looked at here, where a share that does not answer would hold the window.
        if (!string.IsNullOrWhiteSpace(current))
        {
            dialog.InitialDirectory = current;
        }

        return dialog.ShowDialog(this) == true ? dialog.FolderName : null;
    }

    // #465: the tick comes every half second. An exception that came out of it each time would reach the application's catch-all
    // twice a second, which would then give up (it ends the application when exceptions keep coming). The monitor only looks and
    // sends nothing, so the first failure is told once, the later ones go to the diagnostic record only, and the ticks go on.
    private bool _monitorTickFailureReported;

    private async void OnDualBindingHostLifetimeMonitorTick(object? sender, EventArgs eventArgs)
    {
        try
        {
            _viewModel.DualBinding.ObserveBindingHostLifetime();
            // Issue #291: the same half-second tick keeps the time left to capture and the "N seconds
            // ago" texts current, and closes the stage when the time to capture runs out. TickAsync
            // does not throw.
            await _viewModel.DualLiveStage.TickAsync().ConfigureAwait(true);
        }
        catch (Exception exception) when (!UnhandledExceptionPolicy.IsUnrecoverable(exception))
        {
            if (_monitorTickFailureReported)
            {
                System.Diagnostics.Trace.TraceError(
                    $"host-lifetime-monitor-tick-failed kind={UnhandledExceptionPolicy.KindName(exception)}");
            }
            else
            {
                _monitorTickFailureReported = true;
                if (!App.TryReportUnexpected(exception, "host-lifetime-monitor-tick"))
                {
                    throw;
                }
            }
        }
    }

    // メニューバー（issue #34）の code-behind ハンドラ。「保存先を指定」「技術情報」
    // 「バージョン」「終了」はVMへ新しいコマンド/状態を追加しない純粋なUI操作（既存の
    // 常時表示フィールドへフォーカスする・既存の読み取り専用テキストをダイアログで見せる・
    // ウィンドウを閉じる）のため、既存のドラッグハンドラと同じくcode-behindに留める。
    // 保存先はフォルダ選択ダイアログで選ぶ。手入力だと綴り違いや存在しないパスが
    // そのまま撮影可否の判定材料になり、撮り終えてから保存で失敗することになる。
    // 選んだ先がこのPC内かどうかは ViewModel 側で検証し、外部メディアや共有は拒否する。
    private void ChooseExportDirectory_Click(object sender, RoutedEventArgs eventArgs)
    {
        if (!_viewModel.CanChangeExportDirectory)
        {
            return;
        }

        var current = _viewModel.FixedLocalExportDirectory;
        var dialog = new OpenFolderDialog
        {
            Title = "撮影結果の保存先を選択（このPC内のフォルダのみ）",
            Multiselect = false,
        };
        if (!string.IsNullOrWhiteSpace(current) && Directory.Exists(current))
        {
            dialog.InitialDirectory = current;
        }

        if (dialog.ShowDialog(this) == true)
        {
            _viewModel.ChangeExportDirectory(dialog.FolderName);
        }
    }

    // GitHub Issue #226: CaptureRecoveryOnlyの検証済み原画像は、通常フロー(ChooseExportDirectory_Click)
    // とは別の保存先を持つ(ViewModel.CanChangeCaptureRecoveryOnlyExportDirectory)。選んだ先が
    // このPC内かどうかの検証はViewModel側（WindowsLocalPathGuard）で行う。
    private void ChooseCaptureRecoveryOnlyExportDirectory_Click(object sender, RoutedEventArgs eventArgs)
    {
        if (!_viewModel.CanChangeCaptureRecoveryOnlyExportDirectory)
        {
            return;
        }

        var current = _viewModel.CaptureRecoveryOnlyExportDirectory;
        var dialog = new OpenFolderDialog
        {
            Title = "原画像の保存先を選択（このPC内のフォルダのみ）",
            Multiselect = false,
        };
        if (!string.IsNullOrWhiteSpace(current) && Directory.Exists(current))
        {
            dialog.InitialDirectory = current;
        }

        if (dialog.ShowDialog(this) == true)
        {
            _viewModel.ChangeCaptureRecoveryOnlyExportDirectory(dialog.FolderName);
        }
    }

    private void ShowTechnicalDetail_Click(object sender, RoutedEventArgs eventArgs) =>
        MessageBox.Show(this, BuildTechnicalDetail(), "技術情報（error code・ログ位置）", MessageBoxButton.OK, MessageBoxImage.Information);

    // Stage 3 reports the state from its own Agent. Earlier routes still use the shell's summary.
    internal string BuildTechnicalDetail()
    {
        if (_viewModel.WpdCaptureStage is { } capture)
            return capture.DiagnosticText;

        var detail = _viewModel.TechnicalDetail;
        var agentDiagnostics = _wpdAgentHost?.DiagnosticText ?? _viewModel.WpdCompositeStage?.DiagnosticText ?? string.Empty;
        if (agentDiagnostics.Length > 0)
        {
            detail = $"{detail}\n\n{agentDiagnostics}";
        }

        return detail;
    }

    private void ShowVersion_Click(object sender, RoutedEventArgs eventArgs) =>
        MessageBox.Show(this, OperatorShellViewModel.AppVersionText + "\nGUI instance（状態照会・保存結果の照会表示）: " +
            (_statusServer is not null && !_statusServer.Completion.IsCompleted ? _statusServer.InstanceId : "取得不能") +
            "\n保存結果の照会表示: " +
            (_reviewDisplayServer is not null && !_reviewDisplayServer.Completion.IsCompleted ? "利用可能" : "取得不能"),
            "バージョン", MessageBoxButton.OK, MessageBoxImage.Information);

    private void ExitMenuItem_Click(object sender, RoutedEventArgs eventArgs) => Close();

    private void CanvasHost_SizeChanged(object sender, SizeChangedEventArgs eventArgs) => FitRootCanvas();

    // The canvas takes the aspect ratio of the room the window gives it (the actual size of the host of the Viewbox, so a maximized window
    // that the frame makes a few pixels larger or smaller than the screen is followed as it is laid out). The scale of the Viewbox then
    // fills the host on both axes and no band is left. A change too small to see is not applied, so that a size that only differs by
    // the noise of a DPI conversion does not lay the window out again.
    private void FitRootCanvas()
    {
        var size = RootCanvasSizing.For(CanvasHost.ActualWidth, CanvasHost.ActualHeight);
        if (Math.Abs(RootCanvas.Width - size.Width) > 1e-6)
        {
            RootCanvas.Width = size.Width;
        }

        if (Math.Abs(RootCanvas.Height - size.Height) > 1e-6)
        {
            RootCanvas.Height = size.Height;
        }
    }

    // タイトルバーは基準 1920×1080 のキャンバスの中にあり、ウィンドウの拡大縮小率に応じて実際の高さが変わる。
    // OS の caption 判定（WindowChrome.CaptionHeight）は物理座標で効くため実領域とずれる。
    // そこで CaptionHeight=0 とし、移動・最大化の操作をここで受ける。
    private void TitleBar_MouseLeftButtonDown(object sender, MouseButtonEventArgs eventArgs)
    {
        if (eventArgs.ChangedButton != MouseButton.Left)
        {
            return;
        }

        if (eventArgs.ClickCount == 2)
        {
            ToggleMaximizedState();
            return;
        }

        if (WindowState == WindowState.Maximized)
        {
            // 最大化のままではドラッグで動かせないため、掴んだ位置の比率を保ったまま復元する。
            // PointToScreen はデバイスピクセルを返すのに Left/Top は DIP なので、変換を挟まないと
            // 150% 表示などで復元位置がカーソルから離れていく。復元後の寸法は RestoreBounds で取る
            // （この時点の Width/Height はまだ最大化時の値のことがある）。
            var grabPoint = eventArgs.GetPosition(this);
            var grabRatioX = grabPoint.X / Math.Max(1.0, ActualWidth);
            var grabRatioY = grabPoint.Y / Math.Max(1.0, ActualHeight);
            var deviceToDip = PresentationSource.FromVisual(this)?.CompositionTarget?.TransformFromDevice
                ?? Matrix.Identity;
            var cursorOnScreen = deviceToDip.Transform(PointToScreen(grabPoint));
            var restored = RestoreBounds;
            var restoredWidth = restored.Width > 0 ? restored.Width : Width;
            var restoredHeight = restored.Height > 0 ? restored.Height : Height;

            WindowState = WindowState.Normal;
            Left = cursorOnScreen.X - (restoredWidth * grabRatioX);
            Top = cursorOnScreen.Y - (restoredHeight * grabRatioY);
        }

        DragMove();
    }

    private void ToggleMaximizedState() =>
        WindowState = WindowState == WindowState.Maximized ? WindowState.Normal : WindowState.Maximized;

    private void MinimizeWindow_Click(object sender, RoutedEventArgs eventArgs) =>
        WindowState = WindowState.Minimized;

    private void MaximizeWindow_Click(object sender, RoutedEventArgs eventArgs) => ToggleMaximizedState();

    private void CloseWindow_Click(object sender, RoutedEventArgs eventArgs) => Close();

    // A / B で表示カメラを切り替え、F でAFを実行する（docs/OPERATOR_UI_SPEC.md キー操作）。
    // Window.InputBindings に置くと修飾キーなしの1文字が文字入力より先に走り、保存先へ
    // "F:\..." と打っただけでAFが動いてしまう。入力欄にフォーカスがある間は何もしない。
    //
    // Ctrl+F and Ctrl+Enter are the keys with a modifier. On the two-camera route Ctrl+F asks for one AF on each camera, whatever has the
    // keyboard focus (a text box included, since a Ctrl chord types no character). A key that is held down repeats and is taken once. On the
    // other routes the chords are left alone.
    private void Window_PreviewKeyDown(object sender, KeyEventArgs eventArgs)
    {
        if (eventArgs.Handled)
        {
            return;
        }

        if (eventArgs.KeyboardDevice.Modifiers == ModifierKeys.Control && eventArgs.Key == Key.F)
        {
            if (_viewModel.WpdCaptureStage is { } stage)
            {
                if (!eventArgs.IsRepeat && stage.FocusAtFramesCommand.CanExecute(null))
                {
                    stage.FocusAtFramesCommand.Execute(null);
                }

                eventArgs.Handled = true;
            }

            return;
        }

        // Ctrl+Enter presses the capture button of the two-camera route: the same command, taken only when the button's own condition
        // holds. It is always taken on that route, so that a button that has the keyboard focus is not pressed by this Enter. A held key
        // is taken once. On the other routes the chord is left alone.
        if (eventArgs.KeyboardDevice.Modifiers == ModifierKeys.Control && eventArgs.Key == Key.Enter)
        {
            if (_viewModel.WpdCaptureStage is { } captureStage)
            {
                if (!eventArgs.IsRepeat && captureStage.CaptureCommand.CanExecute(null))
                {
                    captureStage.CaptureCommand.Execute(null);
                }

                eventArgs.Handled = true;
            }

            return;
        }

        if (eventArgs.KeyboardDevice.Modifiers != ModifierKeys.None ||
            Keyboard.FocusedElement is TextBoxBase or PasswordBox)
        {
            return;
        }

        switch (eventArgs.Key)
        {
            case Key.A:
                _viewModel.SelectStageCamera("CAM-A");
                break;
            case Key.B:
                _viewModel.SelectStageCamera("CAM-B");
                break;
            case Key.F:
                if (_viewModel.AutoFocusCommand.CanExecute(null))
                {
                    _viewModel.AutoFocusCommand.Execute(null);
                }

                break;
            case Key.G:
                // The live grid of the two-camera capture screen (#459): the same switch as the button and the menu item. It is taken only
                // while that screen is shown, and a held key switches it once.
                if (_viewModel is { IsWpdCaptureStageVisible: true, WpdCaptureStage: { } gridStage })
                {
                    if (!eventArgs.IsRepeat)
                    {
                        gridStage.LiveGrid.IsShown = !gridStage.LiveGrid.IsShown;
                    }

                    break;
                }

                return;
            default:
                return;
        }

        eventArgs.Handled = true;
    }

    private void ToggleTechnicalDetail_Click(object sender, RoutedEventArgs eventArgs)
    {
        var showing = TechnicalDetailRow.Visibility != Visibility.Visible;
        TechnicalDetailRow.Visibility = showing ? Visibility.Visible : Visibility.Collapsed;
        TechnicalDetailToggle.Content = showing ? "▾ 詳細情報" : "▸ 詳細情報";
    }

    // The menu item that opens the settings window of the live grid (#459). A window that stays open only while it has the focus is closed
    // again at once when it is opened while the menu is still closing, so it is opened after the menu has closed.
    private void LiveGridSettingsMenu_Click(object sender, RoutedEventArgs eventArgs)
    {
        if (_viewModel.WpdCaptureStage is not { } stage)
        {
            return;
        }

        Dispatcher.BeginInvoke(DispatcherPriority.Background, new Action(() => stage.LiveGrid.OpenSettingsCommand.Execute(null)));
    }

    private void StageDragHandle_MouseLeftButtonDown(object sender, MouseButtonEventArgs eventArgs) =>
        BeginTargetDrag(sender, eventArgs, StageDisplayArea, _viewModel.MoveTargetByStageDrag);

    private void LoupeDragHandle_MouseLeftButtonDown(object sender, MouseButtonEventArgs eventArgs) =>
        BeginTargetDrag(sender, eventArgs, LoupeDisplayArea, _viewModel.MoveTargetByLoupeDrag);

    private void BeginTargetDrag(object sender, MouseButtonEventArgs eventArgs, FrameworkElement referenceArea, Action<double, double> applyDelta)
    {
        if (sender is not FrameworkElement element || !_viewModel.CanAdjustTarget)
        {
            return;
        }

        _targetDragElement = element;
        _targetDragReferenceArea = referenceArea;
        _targetDragLastPoint = eventArgs.GetPosition(referenceArea);
        _targetDragApply = applyDelta;
        element.CaptureMouse();
        eventArgs.Handled = true;
    }

    // 拡大エリアはポインタが指した場所を映す。ステージ上の移動をそのまま ViewModel の
    // 切り出し中心へ渡し、パネル自体はカーソルの脇へ寄せて置く（カーソル直下に重ねると
    // 見たい場所をルーペが隠す）。ドラッグ中は中心を動かさない — 拡大像が流れると
    // ターゲットをどこへ動かしているのか分からなくなるため。
    private void UpdateLoupeFollow(MouseEventArgs eventArgs)
    {
        if (_targetDragElement is not null || StageDisplayArea.ActualWidth <= 0 || StageDisplayArea.ActualHeight <= 0)
        {
            return;
        }

        var point = eventArgs.GetPosition(StageDisplayArea);
        var width = StageDisplayArea.ActualWidth;
        var height = StageDisplayArea.ActualHeight;
        if (point.X < 0 || point.Y < 0 || point.X > width || point.Y > height)
        {
            _viewModel.ClearPointerPosition();
            return;
        }

        _viewModel.UpdatePointerPosition(point.X / width, point.Y / height);

        var left = point.X + LoupeCursorGap;
        if (left + LoupePanelSize > width)
        {
            left = point.X - LoupeCursorGap - LoupePanelSize;
        }

        var top = point.Y + LoupeCursorGap;
        if (top + LoupePanelSize > height)
        {
            top = point.Y - LoupeCursorGap - LoupePanelSize;
        }

        LoupePanel.Margin = new Thickness(
            Math.Clamp(left, 0, Math.Max(0, width - LoupePanelSize)),
            Math.Clamp(top, 0, Math.Max(0, height - LoupePanelSize)),
            0,
            0);
    }

    private void StageHandle_MouseLeave(object sender, MouseEventArgs eventArgs)
    {
        if (_targetDragElement is not null)
        {
            return;
        }

        // ステージ内の別要素へ移っただけの離脱では畳まない。実際にステージの外へ
        // 出たときだけ拡大エリアを消す。
        var point = eventArgs.GetPosition(StageDisplayArea);
        if (point.X < 0 || point.Y < 0 || point.X > StageDisplayArea.ActualWidth || point.Y > StageDisplayArea.ActualHeight)
        {
            _viewModel.ClearPointerPosition();
        }
    }

    private void TargetDragHandle_MouseMove(object sender, MouseEventArgs eventArgs)
    {
        UpdateLoupeFollow(eventArgs);

        if (_targetDragElement is null || _targetDragReferenceArea is null || _targetDragApply is null)
        {
            return;
        }

        var referenceArea = _targetDragReferenceArea;
        if (referenceArea.ActualWidth <= 0 || referenceArea.ActualHeight <= 0)
        {
            return;
        }

        var currentPoint = eventArgs.GetPosition(referenceArea);
        var normalizedDeltaX = (currentPoint.X - _targetDragLastPoint.X) / referenceArea.ActualWidth;
        var normalizedDeltaY = (currentPoint.Y - _targetDragLastPoint.Y) / referenceArea.ActualHeight;
        _targetDragApply(normalizedDeltaX, normalizedDeltaY);
        _targetDragLastPoint = currentPoint;
    }

    private void TargetDragHandle_MouseLeftButtonUp(object sender, MouseButtonEventArgs eventArgs)
    {
        if (_targetDragElement is null)
        {
            return;
        }

        _targetDragElement.ReleaseMouseCapture();
        _targetDragElement = null;
        _targetDragReferenceArea = null;
        _targetDragApply = null;
        eventArgs.Handled = true;
    }
}
