using System.IO;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Threading;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.Foundation.DualCamera;

namespace A0CameraStitcher.M3.OperatorShell;

public partial class App : Application
{
    protected override void OnStartup(StartupEventArgs eventArgs)
    {
        base.OnStartup(eventArgs);
        RegisterUnhandledExceptionHandlers();
        ApplicationLaunchOptions options;
        try
        {
            options = ApplicationLaunchOptions.Parse(eventArgs.Args, AppContext.BaseDirectory);
        }
        catch (ArgumentException exception)
        {
            MessageBox.Show(
                exception.Message,
                exception is WpdDualPathNotReadyException
                    ? "A0 Camera Stitcher — 新しい経路を起動できません"
                    : "A0 Camera Stitcher — 起動引数エラー",
                MessageBoxButton.OK,
                MessageBoxImage.Error);
            Shutdown(2);
            return;
        }

        if (options.RouteRecord is { } routeRecord)
        {
            // The route is fixed at launch and is never switched automatically.
            System.Diagnostics.Trace.TraceInformation(routeRecord);
        }

        Window window;
        try
        {
            window = options.Mode switch
            {
                ApplicationLaunchMode.Simulated => new MainWindow(),
                ApplicationLaunchMode.HardwareSingle => new HardwareSingleCameraWindow(
                    options.SingleCameraAgentExecutablePath,
                    options.SingleHandoffEvidenceSourceSha),
                ApplicationLaunchMode.HardwareDual => new MainWindow(
                    DualCameraExecutionEnvironment.HardwareDual,
                    options.DualCameraAgentExecutablePath,
                    options.DualWpdCameraMapPath,
                    options.CaptureRecoveryOnly,
                    options.ApprovedCaptureProfilePath,
                    options.DualIdentityProofPath,
                    options.CaptureRecoveryRunCount),
                // The window starts its Agent closed. Nothing goes live until a person presses the button.
                ApplicationLaunchMode.HardwareDualWpd => new MainWindow(
                    DualCameraExecutionEnvironment.HardwareDual,
                    wpdCameraAgentExecutablePath: options.WpdCameraAgentExecutablePath
                        ?? throw new InvalidOperationException("The WPD dual route needs its Agent.")),
                _ => new LaunchWindow(options.SingleCameraAgentExecutablePath),
            };
        }
        catch (HardwareSingleAppSessionBusyException exception)
        {
            MessageBox.Show(
                exception.Message,
                "A0 Camera Stitcher — 実機操作は既に使用中",
                MessageBoxButton.OK,
                MessageBoxImage.Warning);
            Shutdown(3);
            return;
        }
        catch (Exception exception) when (exception is ArgumentException or InvalidDataException or IOException or
            UnauthorizedAccessException or NotSupportedException or System.Security.SecurityException)
        {
            MessageBox.Show(
                "実機2台モードのローカル設定を安全に読み込めませんでした。撮影は開始していません。\n" +
                exception.Message,
                "A0 Camera Stitcher — 実機設定エラー",
                MessageBoxButton.OK,
                MessageBoxImage.Error);
            Shutdown(2);
            return;
        }
        MainWindow = window;
        window.Show();
        // #465: the catch-all takes nothing before this point. A failure while the window is being made or shown ends the application as it did
        // before, so that no process is left running without a window. Every route above ends in this one Show.
        UnhandledPolicy.MarkWindowShown();
    }

    // ---- the catch-all for exceptions that nothing expected (#465) ----
    // The decisions (take it or let the application end, tell the person or not) are in UnhandledExceptionPolicy and run without a window.
    // This part only registers the three entrances and acts on the answer.
    private static readonly UnhandledExceptionPolicy UnhandledPolicy = new();

    private void RegisterUnhandledExceptionHandlers()
    {
        DispatcherUnhandledException += OnDispatcherUnhandledException;
        TaskScheduler.UnobservedTaskException += OnUnobservedTaskException;
        AppDomain.CurrentDomain.UnhandledException += OnAppDomainUnhandledException;
    }

    // The window thread. An exception that can be survived is taken and the application goes on; the person is told once.
    // One that cannot be survived, that keeps coming, or that comes before the main window is shown is not taken, and the application ends as it did before.
    private void OnDispatcherUnhandledException(object sender, DispatcherUnhandledExceptionEventArgs eventArgs)
    {
        eventArgs.Handled = TryReportUnexpected(eventArgs.Exception, "dispatcher");
    }

    // A task that nobody waited for. It only goes to the diagnostic record: the person is not told, and nothing ends.
    private static void OnUnobservedTaskException(object? sender, UnobservedTaskExceptionEventArgs eventArgs)
    {
        eventArgs.SetObserved();
        TraceUnexpected("unobserved-task", eventArgs.Exception);
    }

    // Nothing here can stop the end of the process; the exception is only written to the diagnostic record, as far as that can be done.
    private static void OnAppDomainUnhandledException(object sender, UnhandledExceptionEventArgs eventArgs)
    {
        TraceUnexpected(eventArgs.IsTerminating ? "appdomain-terminating" : "appdomain", eventArgs.ExceptionObject as Exception);
        System.Diagnostics.Trace.Flush();
    }

    /// <summary>
    /// For a place that catches an unexpected exception itself (a handler that returns nothing, such as an async void one): asks the
    /// same policy, writes the diagnostic record and, when the policy says so, tells the person once. False means the exception is
    /// not to be taken: the caller throws it again so that it ends the application as it did before. That is also the answer for every exception
    /// that comes before the main window has been shown; it is only written to the diagnostic record then.
    /// </summary>
    internal static bool TryReportUnexpected(Exception exception, string source)
    {
        var decision = UnhandledPolicy.Evaluate(exception);
        TraceUnexpected(source, exception);
        switch (decision)
        {
            case UnhandledExceptionDecision.Decline:
                return false;
            case UnhandledExceptionDecision.HandleAndNotify:
                ShowUnexpectedNotice(exception);
                return true;
            default:
                return true;
        }
    }

    private static void ShowUnexpectedNotice(Exception exception)
    {
        try
        {
            // The window thread may be ending: nothing is shown then, and nothing in this method may throw.
            if (Current is { Dispatcher.HasShutdownStarted: false })
            {
                var text = UnhandledExceptionPolicy.BuildNoticeText(exception);
                if (TryGetNoticeOwner() is { } owner)
                {
                    MessageBox.Show(owner, text, UnhandledExceptionPolicy.NoticeTitle, MessageBoxButton.OK, MessageBoxImage.Warning);
                }
                else
                {
                    MessageBox.Show(text, UnhandledExceptionPolicy.NoticeTitle, MessageBoxButton.OK, MessageBoxImage.Warning);
                }
            }
        }
        catch (Exception noticeFailure) when (!UnhandledExceptionPolicy.IsUnrecoverable(noticeFailure))
        {
            TraceUnexpected("notice", noticeFailure);
        }
        finally
        {
            UnhandledPolicy.NoticeClosed();
        }
    }

    // The window that the notice belongs to, when one can own it: the main window, loaded and visible, with a handle of its own, and enabled (the
    // window turns itself off while it closes). Otherwise null, and the notice has no owner, as before. Nothing here throws.
    private static Window? TryGetNoticeOwner()
    {
        try
        {
            if (Current?.MainWindow is { IsLoaded: true, IsVisible: true, IsEnabled: true } window &&
                new WindowInteropHelper(window).Handle != IntPtr.Zero)
            {
                return window;
            }
        }
        catch (Exception ownerFailure) when (!UnhandledExceptionPolicy.IsUnrecoverable(ownerFailure))
        {
            TraceUnexpected("notice-owner", ownerFailure);
        }

        return null;
    }

    // The diagnostic record is System.Diagnostics.Trace, as the launch record is. No file is written. The exception's text goes through the
    // sanitizer that the Agent's lines go through, so a folder or an identifier in it is already removed.
    private static void TraceUnexpected(string source, Exception? exception)
    {
        try
        {
            var kind = exception is null ? "unknown" : UnhandledExceptionPolicy.KindName(exception);
            var detail = exception is null ? string.Empty : HardwareCameraAgentDiagnostic.SanitizeStandardError(exception.ToString());
            System.Diagnostics.Trace.TraceError($"unexpected-exception source={source} kind={kind} detail={detail}");
        }
        catch (Exception traceFailure) when (!UnhandledExceptionPolicy.IsUnrecoverable(traceFailure))
        {
            // The record is the last thing that may fail the application.
        }
    }
}

/// <summary>The WPD route cannot start: its Agent is missing or was not accepted. Not an error in the arguments.</summary>
public sealed class WpdDualPathNotReadyException()
    : ArgumentException(ApplicationLaunchOptions.WpdDualPathNotReadyMessage)
{
}

public enum ApplicationLaunchMode
{
    Launcher,
    Simulated,
    HardwareSingle,
    HardwareDual,
    HardwareDualWpd,
}

public sealed record ApplicationLaunchOptions(
    ApplicationLaunchMode Mode,
    string SingleCameraAgentExecutablePath,
    string DualCameraAgentExecutablePath,
    string? DualWpdCameraMapPath,
    bool CaptureRecoveryOnly,
    string? ApprovedCaptureProfilePath,
    string? DualIdentityProofPath,
    int CaptureRecoveryRunCount,
    string? SingleHandoffEvidenceSourceSha,
    string? WpdCameraAgentExecutablePath = null)
{
    /// <summary>
    /// File name of the Agent that the WPD dual route starts. It is looked up directly under the application
    /// directory and checked with the same executable policy as the other Agents.
    /// </summary>
    public const string WpdCameraAgentExecutableName = "A0CameraStitcher.WpdCameraAgent.exe";

    public const string WpdDualOptionName = "--hardware-dual-wpd";

    public const string WpdDualRouteRecord = "route=wpd-dual";

    public const string WpdDualPathNotReadyMessage =
        "新しい 2台の経路を始められません。カメラ用のプログラムが見つからないか、確認に通りませんでした。" +
        "今の経路には切り替えないため、起動を中止しました。アプリを入れ直してから、もう一度起動してください。";

    /// <summary>
    /// True only when the build carries the A0_WPD_DUAL_PATH symbol (MSBuild property A0EnableWpdDualPath=true).
    /// It is fixed when the assembly is built and nothing read at run time changes it.
    /// </summary>
    public static readonly bool WpdDualPathCompiledIn =
#if A0_WPD_DUAL_PATH
        true;
#else
        false;
#endif

    /// <summary>The one-line launch record of the chosen route. Null for every route that existed before.</summary>
    public string? RouteRecord => Mode == ApplicationLaunchMode.HardwareDualWpd ? WpdDualRouteRecord : null;

    public static ApplicationLaunchOptions Parse(IReadOnlyList<string> arguments, string baseDirectory) =>
        Parse(arguments, baseDirectory, WpdDualPathCompiledIn);

    // The extra parameter exists for tests. The application calls only the two-argument overload, which passes
    // the build-time value.
    internal static ApplicationLaunchOptions Parse(
        IReadOnlyList<string> arguments,
        string baseDirectory,
        bool wpdDualPathEnabled)
    {
        ArgumentNullException.ThrowIfNull(arguments);
        if (string.IsNullOrWhiteSpace(baseDirectory))
        {
            throw new ArgumentException("Application base directory is unavailable.", nameof(baseDirectory));
        }

        var mode = ApplicationLaunchMode.Launcher;
        string? configuredAgent = null;
        string? configuredWpdCameraMap = null;
        string? configuredApprovedCaptureProfile = null;
        string? configuredDualIdentityProof = null;
        var captureRecoveryOnly = false;
        int? configuredCaptureRecoveryRunCount = null;
        int? configuredSingleHandoffCount = null;
        string? configuredSingleHandoffSourceSha = null;
        var modeSeen = false;
        for (var index = 0; index < arguments.Count; index++)
        {
            switch (arguments[index])
            {
                case "--simulated":
                    if (modeSeen)
                    {
                        throw new ArgumentException("起動モードは一つだけ指定してください。");
                    }

                    modeSeen = true;
                    mode = ApplicationLaunchMode.Simulated;
                    break;
                case "--hardware-single":
                    if (modeSeen)
                    {
                        throw new ArgumentException("起動モードは一つだけ指定してください。");
                    }

                    modeSeen = true;
                    mode = ApplicationLaunchMode.HardwareSingle;
                    break;
                case "--hardware-dual":
                    if (modeSeen)
                    {
                        throw new ArgumentException("起動モードは一つだけ指定してください。");
                    }
                    modeSeen = true;
                    mode = ApplicationLaunchMode.HardwareDual;
                    break;
                case WpdDualOptionName when wpdDualPathEnabled:
                    if (modeSeen)
                    {
                        throw new ArgumentException("起動モードは一つだけ指定してください。");
                    }

                    modeSeen = true;
                    mode = ApplicationLaunchMode.HardwareDualWpd;
                    break;
                case "--camera-agent":
                    if (configuredAgent is not null || ++index >= arguments.Count ||
                        string.IsNullOrWhiteSpace(arguments[index]))
                    {
                        throw new ArgumentException("--camera-agent には重複しない実行ファイルパスが必要です。");
                    }

                    configuredAgent = arguments[index];
                    break;
                case "--wpd-camera-map":
                    if (configuredWpdCameraMap is not null || ++index >= arguments.Count ||
                        string.IsNullOrWhiteSpace(arguments[index]))
                    {
                        throw new ArgumentException("--wpd-camera-map には重複しない既存ファイルのパスが必要です。");
                    }

                    configuredWpdCameraMap = arguments[index];
                    break;
                case "--capture-recovery-only":
                    if (captureRecoveryOnly)
                    {
                        throw new ArgumentException("--capture-recovery-only は一度だけ指定してください。");
                    }

                    captureRecoveryOnly = true;
                    break;
                case "--capture-recovery-run-count":
                    if (configuredCaptureRecoveryRunCount is not null || ++index >= arguments.Count ||
                        !int.TryParse(arguments[index], out var runCount) || runCount != 5)
                    {
                        throw new ArgumentException("--capture-recovery-run-count は明示値 5 を一度だけ指定してください。");
                    }

                    configuredCaptureRecoveryRunCount = runCount;
                    break;
                case "--single-handoff-acceptance-count":
                    if (configuredSingleHandoffCount is not null || ++index >= arguments.Count ||
                        !int.TryParse(arguments[index], out var handoffCount) || handoffCount != 5)
                    {
                        throw new ArgumentException("--single-handoff-acceptance-count は明示値 5 を一度だけ指定してください。");
                    }

                    configuredSingleHandoffCount = handoffCount;
                    break;
                case "--source-sha":
                    if (configuredSingleHandoffSourceSha is not null || ++index >= arguments.Count ||
                        !IsLowerHex(arguments[index], 40))
                    {
                        throw new ArgumentException("--source-sha は40文字のlower-hexを一度だけ指定してください。");
                    }

                    configuredSingleHandoffSourceSha = arguments[index];
                    break;
                case "--approved-capture-profile":
                    if (configuredApprovedCaptureProfile is not null || ++index >= arguments.Count ||
                        string.IsNullOrWhiteSpace(arguments[index]))
                    {
                        throw new ArgumentException("--approved-capture-profile には重複しない既存ファイルのパスが必要です。");
                    }

                    configuredApprovedCaptureProfile = arguments[index];
                    break;
                case "--dual-identity-proof":
                    if (configuredDualIdentityProof is not null || ++index >= arguments.Count ||
                        string.IsNullOrWhiteSpace(arguments[index]))
                    {
                        throw new ArgumentException("--dual-identity-proof には重複しない既存ファイルのパスが必要です。");
                    }

                    configuredDualIdentityProof = arguments[index];
                    break;
                default:
                    throw new ArgumentException($"未対応の起動引数です: {arguments[index]}");
            }
        }

        if (configuredAgent is not null && mode == ApplicationLaunchMode.Simulated)
        {
            throw new ArgumentException("--camera-agent はSIMULATEDモードでは指定できません。");
        }
        if (configuredAgent is not null && mode == ApplicationLaunchMode.HardwareDualWpd)
        {
            throw new ArgumentException("--camera-agent は" + WpdDualOptionName + " では指定できません。");
        }
        if (configuredWpdCameraMap is not null && mode != ApplicationLaunchMode.HardwareDual)
        {
            throw new ArgumentException("--wpd-camera-map は--hardware-dual と一緒に指定してください。");
        }
        if (mode == ApplicationLaunchMode.HardwareDual && configuredWpdCameraMap is null)
        {
            throw new ArgumentException("--hardware-dual には既存の --wpd-camera-map が必要です。");
        }
        if (captureRecoveryOnly && mode != ApplicationLaunchMode.HardwareDual)
        {
            throw new ArgumentException("--capture-recovery-only は--hardware-dual と一緒に指定してください。");
        }
        if ((configuredApprovedCaptureProfile is not null || configuredDualIdentityProof is not null) &&
            mode != ApplicationLaunchMode.HardwareDual)
        {
            throw new ArgumentException("--approved-capture-profile と --dual-identity-proof は--hardware-dual と一緒に指定してください。");
        }
        if (!captureRecoveryOnly && (configuredApprovedCaptureProfile is not null || configuredDualIdentityProof is not null))
        {
            throw new ArgumentException("--approved-capture-profile と --dual-identity-proof には --capture-recovery-only が必要です。");
        }
        if (captureRecoveryOnly && (configuredApprovedCaptureProfile is null || configuredDualIdentityProof is null))
        {
            throw new ArgumentException("--capture-recovery-only には既存の --approved-capture-profile と --dual-identity-proof が必要です。");
        }
        if (configuredCaptureRecoveryRunCount is not null && !captureRecoveryOnly)
        {
            throw new ArgumentException("--capture-recovery-run-count 5 には --capture-recovery-only が必要です。");
        }
        if ((configuredSingleHandoffCount is not null || configuredSingleHandoffSourceSha is not null) &&
            mode != ApplicationLaunchMode.HardwareSingle)
        {
            throw new ArgumentException("Single handoff acceptance引数は--hardware-singleと一緒に指定してください。");
        }
        if ((configuredSingleHandoffCount is null) != (configuredSingleHandoffSourceSha is null))
        {
            throw new ArgumentException("--single-handoff-acceptance-count 5 と --source-sha は両方必要です。");
        }

        var normalizedBase = Path.GetFullPath(baseDirectory);
        var singleDefault = Path.Combine(normalizedBase, "A0CameraStitcher.CameraAgent.exe");
        var dualDefault = Path.Combine(normalizedBase, "A0CameraStitcher.DualCameraAgent.exe");
        var singlePath = mode switch
        {
            // --hardware-single 明示指定時のみ、起動直後にEXE実在等を検証しfail-closedを維持する。
            ApplicationLaunchMode.HardwareSingle =>
                CameraAgentExecutablePolicy.Resolve(normalizedBase, configuredAgent ?? singleDefault),
            // Launcher（引数なし起動）は既定パス（singleDefault）についてのみResolveの必須対象
            // から外す。既定パスが指すEXEがパッケージから欠けていても、実在確認はLaunchWindowの
            // 表示、および実機Single画面を開く際のPersistentHardwareCameraAgentOperations.
            // AgentExecutableAvailable による独立したfail-closed判定に委ねる（issue #142 症状1）。
            // 一方 --camera-agent で明示指定された値は、Launcherモードでも配置先直下・.exe拡張子・
            // トラバーサル拒否等の封じ込めをResolveで検証する。ここを素通りさせると
            // `A0CameraStitcher.exe --camera-agent <任意のパス>` がLauncherモードのまま通り、
            // 「実機1台」クリック経由で未検証の実行ファイルを起動できてしまう。
            ApplicationLaunchMode.Launcher => configuredAgent is null
                ? singleDefault
                : CameraAgentExecutablePolicy.Resolve(normalizedBase, configuredAgent),
            _ => singleDefault,
        };
        if (mode == ApplicationLaunchMode.HardwareSingle)
        {
            // Direct CLI launch must not bypass the software-candidate launcher gate.
            // Packaging metadata never establishes SDK or camera readiness.
            var candidate = HardwareSingleCandidateManifest.Inspect(singlePath);
            if (!candidate.CanStartHardware)
            {
                throw new ArgumentException(candidate.AvailabilityText);
            }
        }
        var dualPath = mode == ApplicationLaunchMode.HardwareDual
            ? CameraAgentExecutablePolicy.Resolve(normalizedBase, configuredAgent ?? dualDefault)
            : dualDefault;
        var wpdAgentPath = mode == ApplicationLaunchMode.HardwareDualWpd
            ? ResolveWpdCameraAgent(normalizedBase)
            : null;
        var dualWpdMapPath = mode == ApplicationLaunchMode.HardwareDual
            ? ResolveExistingFixedLocalMap(configuredWpdCameraMap!)
            : null;
        var approvedCaptureProfilePath = captureRecoveryOnly
            ? ResolveExistingFixedLocalFile(configuredApprovedCaptureProfile!, "--approved-capture-profile")
            : null;
        var dualIdentityProofPath = captureRecoveryOnly
            ? ResolveExistingFixedLocalFile(configuredDualIdentityProof!, "--dual-identity-proof")
            : null;
        return new ApplicationLaunchOptions(
            mode,
            singlePath,
            dualPath,
            dualWpdMapPath,
            captureRecoveryOnly,
            approvedCaptureProfilePath,
            dualIdentityProofPath,
            configuredCaptureRecoveryRunCount ?? 1,
            configuredSingleHandoffSourceSha,
            wpdAgentPath);
    }

    // The WPD route does not fall back to the existing route. A missing or rejected Agent ends the launch.
    private static string ResolveWpdCameraAgent(string normalizedBase)
    {
        try
        {
            return CameraAgentExecutablePolicy.Resolve(
                normalizedBase,
                Path.Combine(normalizedBase, WpdCameraAgentExecutableName));
        }
        catch (ArgumentException)
        {
            throw new WpdDualPathNotReadyException();
        }
    }

    private static string ResolveExistingFixedLocalMap(string candidate)
        => ResolveExistingFixedLocalFile(candidate, "--wpd-camera-map");

    private static string ResolveExistingFixedLocalFile(string candidate, string optionName)
    {
        try
        {
            var normalized = Path.GetFullPath(candidate);
            WindowsLocalPathGuard.EnsureExistingChainIsLocalAndNotReparse(normalized);
            if (!File.Exists(normalized))
            {
                throw new InvalidDataException("The WPD map does not exist.");
            }

            var attributes = File.GetAttributes(normalized);
            if ((attributes & (FileAttributes.Directory | FileAttributes.ReparsePoint | FileAttributes.Device)) != 0)
            {
                throw new InvalidDataException("The WPD map is not a regular file.");
            }

            return normalized;
        }
        catch (Exception exception) when (exception is ArgumentException or IOException or UnauthorizedAccessException or
            NotSupportedException or System.Security.SecurityException or InvalidDataException)
        {
            throw new ArgumentException($"{optionName} は固定ローカルドライブ上の既存通常ファイルである必要があります。");
        }
    }

    private static bool IsLowerHex(string value, int length) =>
        value.Length == length && value.All(character =>
            character is >= '0' and <= '9' or >= 'a' and <= 'f');
}
