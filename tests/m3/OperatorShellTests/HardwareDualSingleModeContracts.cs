using System.IO;
using System.Reflection;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.DualCamera;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>
/// Contracts for the single-camera operating mode in the hardware dual environment (the route that is not
/// CaptureRecoveryOnly and not the live-only WPD route). That mode only runs the simulated transaction, which takes
/// no picture. In a hardware environment it must not be selectable, an earlier simulated record must not select it
/// at start-up, and nothing may capture on it: no call reaches the simulated transaction service, no request goes to
/// the Agent, and the screen never says that a capture is complete.
///
/// The shells are composed as the hardware dual route is: the hardware dual environment, the product flow on the
/// hardware capture source, the camera assignment required and completed through the screen's own commands. Only
/// the border is replaced (the capture operations, the assignment Agent and the simulated service).
/// </summary>
internal static class HardwareDualSingleModeContracts
{
    private const string SingleLabel = "1台構成";
    private const string DualLabel = "2台構成";

    public static async Task RunAsync()
    {
        await TheModeCannotBeChosenAfterTheAssignmentAndTheAgreementAsync();
        await NothingCapturesOnTheSingleModeEvenIfItGotInAsync();
        await AnEarlierSingleRecordDoesNotChooseTheModeAtStartUpAsync();
        await TheModeStaysChoosableOutsideTheHardwareEnvironmentAsync();
    }

    private static async Task TheModeCannotBeChosenAfterTheAssignmentAndTheAgreementAsync()
    {
        using var scope = new TestRoot();
        var rig = HardwareRoute.Create(scope.Path);
        await rig.Shell.InitializeAsync(CancellationToken.None);
        AgreeAndAssign(rig.Shell);
        await CompleteAssignmentAsync(rig.Shell.DualBinding);

        Check.True(rig.Shell.IsHardwareDualEnvironment, "the shell must be the hardware dual environment");
        Check.False(rig.Shell.IsWpdRoute, "this is the camera assignment route, not the live-only route");
        Check.False(rig.Shell.IsCaptureRecoveryOnlyMode, "this is not the capture-and-recover-only route");
        Check.True(rig.Shell.DualBinding.IsReady, "the assignment must be complete");
        Check.True(rig.Shell.CanCapture, "with the assignment complete and the agreement given, the two-camera capture is open");

        // Before the change the mode was choosable here, and the single mode opened a simulated capture.
        Check.False(rig.Shell.CanChangeOperatingMode, "the operating mode must not be choosable in the hardware environment");
        rig.Shell.SelectedOperatingMode = SingleLabel;
        Check.Equal(DualLabel, rig.Shell.SelectedOperatingMode);
        Check.False(rig.Shell.IsSingleCameraMode, "the setter must not change the mode");
        rig.Shell.IsSingleCameraModeChecked = true;
        Check.False(rig.Shell.IsSingleCameraMode, "the menu's check box must not change the mode");
        Check.True(rig.Shell.IsDualCameraModeChecked, "the two-camera item stays checked");
        Check.True(rig.Shell.CanCapture, "refusing the choice leaves the two-camera capture as it was");
        Check.Equal(0, rig.Service.ExecuteCalls);
    }

    private static async Task NothingCapturesOnTheSingleModeEvenIfItGotInAsync()
    {
        using var scope = new TestRoot();
        var rig = HardwareRoute.Create(scope.Path);
        await rig.Shell.InitializeAsync(CancellationToken.None);
        AgreeAndAssign(rig.Shell);
        await CompleteAssignmentAsync(rig.Shell.DualBinding);
        var sendsAfterAssignment = rig.Transport.SendCount;
        var startsBefore = rig.Shell.TransactionStartCount;

        // Put the single mode in by the side, as the pre-change start-up path could, so that the gates behind the
        // setter are tested on their own.
        ForceSingleMode(rig.Shell);
        Check.True(rig.Shell.IsSingleCameraMode, "the test must have the single mode in effect");
        Check.True(rig.Shell.IsHardwareDualEnvironment, "the test must stay in the hardware environment");

        Check.False(rig.Shell.CanCapture, "the single mode must not open capture in the hardware environment");
        Check.False(rig.Shell.CaptureCommand.CanExecute(null), "the main button must not be pressable");
        Check.False(rig.Shell.DiagnosticCommand.CanExecute(null), "the diagnostic button must not be pressable");
        Check.Equal(OperatorShellViewModel.SingleCameraNotAvailableOnHardwareText, rig.Shell.CaptureDisabledReason);

        await ((AsyncRelayCommand)rig.Shell.CaptureCommand).ExecuteAsync(null).WaitAsync(TimeSpan.FromSeconds(30));
        await ((AsyncRelayCommand)rig.Shell.DiagnosticCommand).ExecuteAsync(null).WaitAsync(TimeSpan.FromSeconds(30));
        RequireNothingCaptured(rig, startsBefore, sendsAfterAssignment, "after pressing both buttons");

        // The run itself refuses too: the guard is not only the property the buttons bind to.
        var run = typeof(OperatorShellViewModel).GetMethod(
            "RunLatchedCaptureAsync", BindingFlags.Instance | BindingFlags.NonPublic)
            ?? throw new InvalidOperationException("RunLatchedCaptureAsync was not found");
        await ((Task)run.Invoke(rig.Shell, ["正常完了"])!).WaitAsync(TimeSpan.FromSeconds(30));
        RequireNothingCaptured(rig, startsBefore, sendsAfterAssignment, "after running the capture directly");
        Check.Equal(OperatorShellViewModel.SingleCameraNotAvailableOnHardwareText, rig.Shell.StatusMessage);
    }

    private static void RequireNothingCaptured(HardwareRoute rig, int startsBefore, int sendsBefore, string when)
    {
        Check.Equal(0, rig.Service.ExecuteCalls);
        Check.Equal(startsBefore, rig.Shell.TransactionStartCount);
        Check.Equal(sendsBefore, rig.Transport.SendCount);
        Check.Equal(0, rig.Operations.ReserveCalls);
        Check.Equal(0, rig.Operations.StartCalls);
        foreach (var text in new[]
                 {
                     rig.Shell.StatusMessage, rig.Shell.CaptureResult, rig.Shell.RetainedOriginals,
                     rig.Shell.TechnicalDetail, rig.Shell.CaptureDisabledReason,
                 })
        {
            Check.False(text.Contains("撮影が完了", StringComparison.Ordinal), $"{when}: the screen must not say a capture is complete: {text}");
            Check.False(text.Contains("simulated原画像", StringComparison.Ordinal), $"{when}: the screen must show no simulated original: {text}");
        }
    }

    private static async Task AnEarlierSingleRecordDoesNotChooseTheModeAtStartUpAsync()
    {
        using var scope = new TestRoot();
        var earlier = CountingTransactionService.SingleCameraRecord();
        var rig = HardwareRoute.Create(scope.Path, recovered: [earlier]);
        await rig.Shell.InitializeAsync(CancellationToken.None);

        Check.True(rig.Shell.IsHardwareDualEnvironment, "the shell must be the hardware dual environment");
        Check.False(rig.Shell.IsCaptureRecoveryOnlyMode, "this is not the capture-and-recover-only route");
        Check.Equal(DualLabel, rig.Shell.SelectedOperatingMode);
        Check.False(rig.Shell.IsSingleCameraMode, "an earlier simulated single record must not select the single mode");
        Check.False(rig.Shell.CanChangeOperatingMode, "and the mode stays unchoosable");
        // The records are still taken in as before: only the mode is left alone.
        Check.Equal(earlier.TransactionId.ToString("N"), rig.Shell.LastTransactionId);

        AgreeAndAssign(rig.Shell);
        Check.False(rig.Shell.IsSingleCameraMode, "the agreement must not select it either");
        Check.Equal(0, rig.Service.ExecuteCalls);
    }

    private static async Task TheModeStaysChoosableOutsideTheHardwareEnvironmentAsync()
    {
        // The simulated shell is untouched: the mode is choosable, and an earlier single record selects it.
        using var scope = new TestRoot();
        var simulated = new OperatorShellViewModel(
            new CountingTransactionService(new SimulationFoundationService(Path.Combine(scope.Path, "simulated")), []));
        await simulated.InitializeAsync(CancellationToken.None);
        Check.False(simulated.IsHardwareDualEnvironment, "the simulated shell is not the hardware environment");
        Check.True(simulated.CanChangeOperatingMode, "the simulated shell lets the mode be chosen");
        simulated.SelectedOperatingMode = SingleLabel;
        Check.True(simulated.IsSingleCameraMode, "the simulated shell switches to the single mode");

        var recoveredSimulated = new OperatorShellViewModel(
            new CountingTransactionService(
                new SimulationFoundationService(Path.Combine(scope.Path, "simulated-2")),
                [CountingTransactionService.SingleCameraRecord()]));
        await recoveredSimulated.InitializeAsync(CancellationToken.None);
        Check.True(recoveredSimulated.IsSingleCameraMode, "the simulated shell still takes the mode of an earlier record");
    }

    private static void AgreeAndAssign(OperatorShellViewModel shell)
    {
        shell.IsPhysicalShutterAckAccepted = true;
        shell.IsExclusiveUseAckAccepted = true;
        shell.AcceptSafetyCommand.Execute(null);
    }

    // The screen's own commands, as an operator presses them: start a session, show and assign each candidate,
    // confirm the summary.
    private static async Task CompleteAssignmentAsync(DualBindingViewModel binding)
    {
        binding.BeginBindingCommand.Execute(null);
        await TestWaits.PollUntilAsync(
            () => binding.Candidates.Count == 2 && !binding.IsBusy,
            "The assignment session did not offer two candidates.");
        foreach (var alias in new[] { "CAM-A", "CAM-B" })
        {
            var candidate = binding.Candidates.First(item => !item.IsAssigned);
            binding.ShowCandidateCommand.Execute(candidate);
            await TestWaits.PollUntilAsync(
                () => binding.SelectedCandidate == candidate && !binding.IsBusy,
                $"The screen did not show {candidate.DisplayName}.");
            var assign = alias == "CAM-A" ? binding.AssignCameraACommand : binding.AssignCameraBCommand;
            assign.Execute(null);
            await TestWaits.PollUntilAsync(
                () => candidate.AssignedAlias == alias && !binding.IsBusy,
                $"{candidate.DisplayName} was not assigned to {alias}.");
        }

        await TestWaits.PollUntilAsync(
            () => binding.Phase == DualBindingPhase.Summary,
            "The assignment did not reach the confirmation summary.");
        binding.CompleteBindingCommand.Execute(null);
        await TestWaits.PollUntilAsync(() => binding.IsReady, "The assignment did not complete.");
    }

    private static void ForceSingleMode(OperatorShellViewModel shell)
    {
        var field = typeof(OperatorShellViewModel).GetField(
            "_selectedOperatingMode", BindingFlags.Instance | BindingFlags.NonPublic)
            ?? throw new InvalidOperationException("_selectedOperatingMode was not found");
        field.SetValue(shell, SingleLabel);
        var rebuild = typeof(OperatorShellViewModel).GetMethod(
            "RebuildReadiness", BindingFlags.Instance | BindingFlags.NonPublic)
            ?? throw new InvalidOperationException("RebuildReadiness was not found");
        rebuild.Invoke(shell, [false]);
    }

    private sealed class TestRoot : IDisposable
    {
        public TestRoot()
        {
            Path = System.IO.Path.Combine(
                System.IO.Path.GetTempPath(), "A0-HardwareSingleMode-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(Path);
        }

        public string Path { get; }

        public void Dispose()
        {
            try
            {
                Directory.Delete(Path, recursive: true);
            }
            catch (IOException)
            {
                // A leftover temporary folder is not a failure of the contract.
            }
        }
    }

    private sealed class HardwareRoute
    {
        public required OperatorShellViewModel Shell { get; init; }
        public required CountingTransactionService Service { get; init; }
        public required CountingDualBindingTransport Transport { get; init; }
        public required WpfHardwareDualFakeOperations Operations { get; init; }

        public static HardwareRoute Create(string root, IReadOnlyList<SimulatedWorkflowState>? recovered = null)
        {
            var adapter = new M2OfflineStitcherProcessAdapter(
                Path.Combine(AppContext.BaseDirectory, "A0CameraStitcher.M2Adapter.exe"));
            var productRoot = Path.Combine(root, "product");
            var service = new CountingTransactionService(
                new SimulationFoundationService(Path.Combine(root, "simulated")), recovered ?? []);
            var operations = new WpfHardwareDualFakeOperations(adapter);
            var transport = new CountingDualBindingTransport(new SimulatedDualBindingAgent(new SimulatedDualBindingOptions
            {
                LiveViewFrameBase64 =
                    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=",
            }));
            var shell = new OperatorShellViewModel(
                service,
                new DualCameraProductFlow(
                    productRoot,
                    new HardwareDualCaptureSource(
                        operations,
                        recoveryStore: new HardwareDualTransactionSnapshotStore(productRoot)),
                    adapter,
                    new FixedDualCameraIdentitySnapshotSource(DualCameraIdentitySnapshot.AnonymousTestSyntheticReady())),
                () => DualCameraCaptureRequest.CreateHardwareDual(
                    DualCameraRigProfile.ApprovedSynthetic(),
                    HardwareDualCaptureProfile.ApprovedSynthetic(),
                    new HardwareDualOperatorConfirmations(true, true, true, true, true),
                    Guid.NewGuid()),
                dualBindingTransport: transport);
            return new HardwareRoute { Shell = shell, Service = service, Transport = transport, Operations = operations };
        }
    }

    /// <summary>The simulated transaction service with a count of the runs that reach it, and earlier records that
    /// the test chooses.</summary>
    private sealed class CountingTransactionService(
        ISimulatedTransactionService inner,
        IReadOnlyList<SimulatedWorkflowState> recovered) : ISimulatedTransactionService
    {
        public int ExecuteCalls { get; private set; }

        public static SimulatedWorkflowState SingleCameraRecord() => new()
        {
            Simulation = true,
            Marker = SimulatedTransactionProtocol.Marker,
            TransactionId = Guid.NewGuid(),
            OperatingMode = CameraOperatingMode.SingleCamera,
            RequiredCameraAliases = ["CAM-A"],
            State = SimulatedTransactionState.FailedPartial,
            IsTerminal = true,
            RetainedOriginalAliases = [],
            TerminalReason = "SimulatedCrashRecovered",
            AutomaticRetryCount = 0,
        };

        public async Task<IReadOnlyList<SimulatedWorkflowState>> InitializeAsync(CancellationToken cancellationToken = default)
        {
            var own = await inner.InitializeAsync(cancellationToken).ConfigureAwait(false);
            return recovered.Count > 0 ? recovered : own;
        }

        public Task<SimulatedWorkflowState> ExecuteAsync(
            Guid transactionId, SimulatedWorkflowScenario scenario, CancellationToken cancellationToken = default)
        {
            ExecuteCalls++;
            return inner.ExecuteAsync(transactionId, scenario, cancellationToken);
        }

        public Task<SimulatedWorkflowState> ExecuteAsync(
            Guid transactionId, CapturePlan capturePlan, SimulatedWorkflowScenario scenario,
            CancellationToken cancellationToken = default)
        {
            ExecuteCalls++;
            return inner.ExecuteAsync(transactionId, capturePlan, scenario, cancellationToken);
        }
    }
}
