using System.IO;
using System.Security.Cryptography;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using Line = System.Windows.Shapes.Line;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

internal static partial class WpdCaptureStageContracts
{
    // Groups of the window run that could not be run because the screen gave too little room for the window. The checks of such a group are
    // not loosened: the group is reported as not run, the groups after it still run, and the run ends with GroupsNotRunException (exit code 2),
    // which is neither a pass nor a failure.
    internal sealed class GroupsNotRunException(IReadOnlyList<string> groups) : Exception("Not run: " + string.Join("; ", groups))
    {
        public IReadOnlyList<string> Groups { get; } = groups;
    }

    private static readonly List<string> NotRun = [];

    private static async Task RunUnlessRoomIsShortAsync(string group, Func<Task> run)
    {
        try
        {
            await run();
        }
        catch (WindowRoomUnavailableException room)
        {
            NotRun.Add($"{group}: {room.Message}");
            Console.WriteLine($"  NOT RUN {group}: {room.Message}");
        }
    }

    public static async Task RunWindowAsync()
    {
        NotRun.Clear();
        PhotoTiltFigureContracts.RunGeometry();
        PhotoTiltFigureContracts.RunRender();
        await ShutdownWaitsForCaptureAsync();
        await ShutdownWaitsForRecordingDestinationPreparationAsync();
        await RecordingDestinationPreparationWindowAsync();
        await AutoAdjustWindowAsync();
        await RightColumnAllAsync();
        CameraSettingsViewportTracker();
        await CameraSettingsPanelModelAsync();
        await CameraSettingsWindowAsync();
        await CameraSettingsShutdownAsync();
        SeamReviewModel();
        SeamReviewScaleIsPhysicalPixels();
        SeamReviewShowsNothingThatCannotBeCut();
        SeamReviewLineSwitch();
        SeamReviewLineIsAtThePixelCentre();
        SeamReviewLineIsAtTheColumnOfThePicture();
        await SeamViewClientShapesAsync();
        await SeamReviewEntranceAsync();
        await SeamReviewLineStaysOffTheExportAsync();
        await OneStepOutputAllAsync();
        AfClickPixelFollowsTheSharedTable();
        AfActivationClickIsEatenOnlyOverAPicture();
        await AfAreaClientShapesAsync();
        await AfAreaOfAnAgentWithoutItShowsAndSendsNothingAsync();
        await AfAreaShowsTheAgentsWordsAndRectanglesAsync();
        await AfAreaClickIsOnePressAsync();
        await AfAreaClickIsNotSentWhereTheAgentDoesNotAllowAsync();
        await AfAreaRefusalsAndFailuresStayOnTheScreenAsync();
        await AfAreaWindowAsync();
        await AfAreaJoinedAllAsync();
        await FocusAtFramesAllAsync();
        await AfButtonsWindowAsync();
        await CaptureKeyAllAsync();
        await AfAreaMarksAllAsync();
        await OneCameraAllAsync();
        await RigLayoutAllAsync();
        await PlacementPressAllAsync();
        await RigPlacementMarkAllAsync();
        await SettingsReturnAllAsync();
        await RigLayoutClientShapesAsync();
        await ResultAdjustAllAsync();
        await ResultPreviewAllAsync();
        await ResultLiveHoldAllAsync();
        await ResultPutAwayAllAsync();
        await AgentRestartAllAsync();
        await RunCloseWhenSendsEndedAsync();
        await MagnifierAllAsync();
        await OverlapBandWindowAsync();
        await LiveGridWindowAsync();
        await ReadGuardAllAsync();
        await ResultVerifyAllAsync();
        await ReviewWindowAllAsync();
        await WindowFillAllAsync();
        await CalibrationClientShapesAsync();
        await CalibrationStageAsync();
        await CalibrationFlowAndLostStateAsync();
        await CalibrationFlowGivesBackTheHeldResultAndItsOutputAsync();
        await CalibrationOfAnAgentThatRefusesChangesNothingAsync();
        await CalibrationHeldResultIsGivenBackWhenTheAgentIsGoneAsync();
        await CalibrationWindowAsync();
        var root = Directory.CreateTempSubdirectory("a0-wpd-capture-screen-");
        var client = new FakeClient();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, _ =>
        {
            var drawing = new GeometryDrawing(Brushes.White, null, new RectangleGeometry(new Rect(0, 0, 4, 3)));
            var image = new DrawingImage(drawing);
            image.Freeze();
            return image;
        });
        var window = new MainWindow(root.FullName, stage)
        {
            Left = -10000,
            Top = -10000,
            ShowActivated = false,
            ShowInTaskbar = false,
        };
        try
        {
            window.Show();
            await System.Windows.Threading.Dispatcher.Yield();
            var shell = (OperatorShellViewModel)window.DataContext;
            var canvas = (Grid)window.FindName("RootCanvas");
            var pairWarning = new WpdV3Row
            {
                Kind = "settingsWarning",
                Text = "警告　左右でホワイトバランスが違います。色や明るさが異なる場合があります。",
            };
            var readyState = State("state-live-ready");
            var ready = readyState with
            {
                Capture = readyState.Capture with
                {
                    Rows = readyState.Capture.Rows.Append(pairWarning).ToArray(),
                },
            };
            var frame = new WpdV3CompositeFrameResult
            {
                FrameNumber = ready.Composite.FrameNumber, PlacementSerial = ready.Placement.Serial,
                Width = 4, Height = 3, SeamColumn = 1,
                Jpeg = [0xff, 0xd8, 0xff, 0xc0, 0, 8, 8, 0, 3, 0, 4, 0, 0xff, 0xda, 0xff, 0xd9],
            };
            await stage.ApplyStateAsync(ready, frame);
            Check.False(stage.CaptureCommand.CanExecute(null), "Capture is disabled before an accepted hello and screen consent.");
            Check.True(window.BuildTechnicalDetail().Contains("capture=unavailable", StringComparison.Ordinal),
                "The technical dialog distinguishes an unavailable Stage 3 state from no capture.");
            client.AcceptHello();
            await stage.ApplyStateAsync(ready, frame);
            Check.False(stage.CaptureCommand.CanExecute(null), "Stage 3 cannot bypass screen consent.");
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);

            await stage.ApplyStateAsync(State("state-initial"));
            Check.True(window.BuildTechnicalDetail().Contains("WPD stage=3 / capture=none", StringComparison.Ordinal),
                "The dialog uses the confirmed Stage 3 state instead of the common shell's initial text.");
            Check.False(stage.CanShowSeamLine, "A stopped live view has no seam overlay.");
            Check.Equal(OperatorIntegrationSlots.SeamLineLiveStopped, stage.SeamLineDisabledReason);
            await ((AsyncRelayCommand)stage.LiveCommand).ExecuteAsync(null);
            Check.Equal((WpdV3Press.StartLive, -1), client.Calls.Single());

            var pendingSettings = State("state-live-settings-pending");
            await stage.ApplyStateAsync(pendingSettings);
            Reach(window, canvas, "WpdOpenCaptureSettings").Command.Execute(null);
            client.States.Enqueue(pendingSettings);
            await stage.PollOnceAsync();
            Check.False(stage.ShowRecordingDestinationPreparation, "An older Agent has no recording destination button.");
            var approve = Reach(window, canvas, "WpdApproveCaptureSettings");
            stage.Confirm = proposed =>
            {
                Check.Equal(pendingSettings.Settings.Confirm, proposed);
                return false;
            };
            await ((AsyncRelayCommand)approve.Command).ExecuteAsync(null);
            Check.Equal(1, client.Calls.Count);
            stage.Confirm = proposed => proposed == pendingSettings.Settings.Confirm;
            await ((AsyncRelayCommand)approve.Command).ExecuteAsync(null);
            Check.Equal((WpdV3Press.ApproveCaptureSettings, pendingSettings.Settings.SettingsSerial), client.Calls.Last());
            Check.True(stage.SettingsRows.SequenceEqual(pendingSettings.Settings.Rows), "Approval waits for the new Agent state.");
            await stage.ApplyStateAsync(ready, frame);
            Check.True(stage.SettingsRows.SequenceEqual(ready.Settings.Rows), "The screen shows the settings the Agent confirmed.");
            stage.CloseSettingsCommand.Execute(null);

            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            Check.False(stage.CanShowSeamLine, "The individual cameras have no composite seam.");
            Check.Equal(OperatorIntegrationSlots.SeamLineDisabledReason, stage.SeamLineDisabledReason);
            Check.False(stage.CaptureCommand.CanExecute(null), "Capture may not use a hidden composite's placement.");
            Check.False(stage.StepCommand.CanExecute("Left"), "Hand steps may not use a hidden composite's placement.");
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            Check.False(stage.CanShowSeamLine, "Returning to the joined view waits for its picture.");
            Check.Equal(OperatorIntegrationSlots.SeamLineWaitingForPicture, stage.SeamLineDisabledReason);
            await stage.ApplyStateAsync(ready, frame);
            var seam = (Line)window.FindName("WpdCaptureStage_SeamLine");
            var seamMenu = (MenuItem)window.FindName("WpdCaptureStage_SeamMenu");
            Check.True(seamMenu.IsEnabled && seamMenu.IsChecked, "The live seam menu starts enabled and checked with a picture.");
            Check.True(seam.IsVisible && !seam.IsHitTestVisible, "The overlay is shown without intercepting input.");
            Check.Equal(1.5, seam.X1);
            Check.Equal(seam.X1, seam.X2);
            Check.Equal(3.0, seam.Y2);
            var picture = stage.LiveImage;
            seamMenu.SetCurrentValue(MenuItem.IsCheckedProperty, false);
            Check.False(stage.IsSeamLineSelected || seam.IsVisible, "Switching the menu off hides the line.");
            Check.True(ReferenceEquals(picture, stage.LiveImage), "The toggle keeps the displayed picture.");
            seamMenu.SetCurrentValue(MenuItem.IsCheckedProperty, true);
            client.States.Enqueue(ready);
            await stage.PollOnceAsync();
            Check.True(ReferenceEquals(picture, stage.LiveImage) && stage.IsSeamLineVisible, "Polling the displayed frame keeps the picture and its line.");
            Check.Equal(0, client.CompositeReads);
            client.States.Enqueue(ready with { Composite = ready.Composite with { FrameNumber = frame.FrameNumber + 1 } });
            await stage.PollOnceAsync();
            Check.Equal(1, client.CompositeReads);
            Check.True(stage.LiveImage is null && !stage.IsSeamLineVisible && !stage.CanCapture, "A refused new frame clears the picture, line and placement token.");
            Check.Equal(OperatorIntegrationSlots.SeamLineWaitingForPicture, stage.SeamLineDisabledReason);
            await stage.ApplyStateAsync(ready, frame);
            await stage.ApplyStateAsync(State("state-live-manual"));
            Check.Equal(1.5, seam.X1);
            Check.True(stage.ShowReturnToAutomatic, "The fake Agent explicitly permits returning to automatic placement.");
            Check.False(stage.CaptureCommand.CanExecute(null), "Polling a later placement must not move the shown token.");
            await stage.ApplyStateAsync(ready with { }, frame);
            Check.False(stage.ShowReturnToAutomatic, "An Agent that disallows returning to automatic placement has no button for it.");
            window.UpdateLayout();
            Check.True(VisualDescendants<TextBlock>(window).Any(text => text.IsVisible && text.Text == pairWarning.Text),
                "The approved pair warning is visible on the capture screen.");
            var capture = Reach(window, canvas, "WpdCapturePair");
            Check.True(capture.IsEnabled, "An approved pair warning does not disable capture.");
            await ((AsyncRelayCommand)capture.Command).ExecuteAsync(null);
            (WpdV3Press Press, int Serial)[] capturePresses =
            [
                (WpdV3Press.StartLive, -1),
                (WpdV3Press.ApproveCaptureSettings, pendingSettings.Settings.SettingsSerial),
                (WpdV3Press.CapturePair, ready.Placement.Serial),
            ];
            Check.True(client.Calls.SequenceEqual(capturePresses), "The only presses so far are live, approval, and one capture.");
            Check.False(stage.CaptureCommand.CanExecute(null), "Capture acknowledgement does not reopen the capture gate.");
            Check.True(window.BuildTechnicalDetail().Contains("CapturePair request accepted", StringComparison.Ordinal),
                "The reply confirms acceptance of the request.");

            foreach (var (fixture, phase) in new[]
            {
                ("state-capture-stopping-live", "stoppingLive"),
                ("state-capture-capturing", "capturing"),
                ("state-capture-composing", "composing"),
            })
            {
                await stage.ApplyStateAsync(State(fixture));
                Check.False(stage.CaptureCommand.CanExecute(null), "Capture progress cannot start a second capture.");
                Check.False(stage.HasHeldResult || stage.ExportCommand.CanExecute(null), "No capture result is offered during progress.");
                Check.True(window.BuildTechnicalDetail().Contains($"capture={phase}", StringComparison.Ordinal),
                    "The technical dialog follows the trusted capture phase.");
            }

            var ended = WriteEvidence(root.FullName, State("state-capture-composite-warning"), out var jpeg);
            var displayedResult = ended.Capture.Result!;
            await stage.ApplyStateAsync(ended);
            var finishedDetail = window.BuildTechnicalDetail();
            Check.True(finishedDetail.Contains("capture=ended / result=composite / camera side=complete", StringComparison.Ordinal),
                "The technical dialog includes the verified Agent result category.");
            Check.False(finishedDetail.Contains(displayedResult.RunId, StringComparison.Ordinal) ||
                displayedResult.Images.Any(image => finishedDetail.Contains(image.Sha256, StringComparison.Ordinal)),
                "Snapshot diagnostics exclude the run ID and file digests.");
            Check.False(seam.IsVisible || seamMenu.IsEnabled, "The live overlay and its toggle are unavailable on a capture result.");
            Check.True(stage.ResultImage is not null, "The checked capture composite can be shown.");
            Check.True(stage.ResultRows.SequenceEqual(displayedResult.Rows), "All result rows are carried without rewriting.");
            Check.True(stage.ResultWarnings.SequenceEqual(displayedResult.Warnings), "All native warnings are carried without rewriting.");
            var output = Reach(window, canvas, "WpdOutput");
            var firstResultRow = displayedResult.Rows[0];
            var resultText = VisualDescendants<TextBlock>(window).First(text =>
                text.IsVisible && Equals(text.DataContext, firstResultRow) && text.Text == firstResultRow.Text);
            var primaryText = (SolidColorBrush)window.FindResource("TextPrimaryBrush");
            Check.True(resultText.Foreground is SolidColorBrush foreground && foreground.Color == primaryText.Color,
                "The capture result uses the light text color of the dark theme.");
            // The confirm window is built in code on the card colour. The main window sets no Foreground of its own, so taking its value
            // gives the system's black there; the window and its message take the theme's text colour by name.
            var confirmSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml.cs"));
            var confirmStart = confirmSource.IndexOf("private bool ConfirmWpdCaptureOperation(", StringComparison.Ordinal);
            var confirmEnd = confirmSource.IndexOf("dialog.ShowDialog()", Math.Max(confirmStart, 0), StringComparison.Ordinal);
            Check.True(confirmStart >= 0 && confirmEnd > confirmStart, "The confirm window's code is found.");
            var confirmCode = confirmSource[confirmStart..confirmEnd];
            Check.False(confirmCode.Contains("Foreground = Foreground", StringComparison.Ordinal),
                "The confirm window does not take the main window's own text colour.");
            Check.Equal(2, confirmCode.Split("Foreground = (Brush)FindResource(\"TextPrimaryBrush\")").Length - 1);
            var unconfirmedRow = displayedResult.Rows.Single(row => row.Kind == "unconfirmed");
            Check.True(unconfirmedRow.Text.Contains("未確認", StringComparison.Ordinal) && VisualDescendants<TextBlock>(window).Any(text =>
                    text.IsVisible && Equals(text.DataContext, unconfirmedRow) && text.Text == unconfirmedRow.Text),
                "The unconfirmed row of a result with a composite image is shown as the Agent wrote it.");
            Reach(window, canvas, "WpdRetake");
            Check.False(stage.ExportCommand.CanExecute(null), "Opening a result does not allow export.");
            var destination = Path.Combine(root.FullName, "operator-copy.jpg");
            stage.ChooseExportFile = () => destination;
            await ((AsyncRelayCommand)output.Command).ExecuteAsync(null);
            Check.False(File.Exists(destination), "Operator acceptance records a choice without writing a copy.");
            var export = Reach(window, canvas, "WpdExport");
            await ((AsyncRelayCommand)export.Command).ExecuteAsync(null);
            Check.True(File.ReadAllBytes(destination).SequenceEqual(jpeg), "Export keeps exactly the verified bytes.");

            var held = State("state-capture-composite-held");
            await stage.ApplyStateAsync(held);
            Check.True(stage.ResultRows.SequenceEqual(displayedResult.Rows), "Looking at one result must keep that result.");
            Check.True(stage.ResultHoldRows.SequenceEqual(held.Holds.SelectMany(hold => hold.ResultRows)),
                "The current camera hold rows are shown on a result without a release button.");
            var retake = Reach(window, canvas, "WpdRetake");
            retake.Command.Execute(null);
            Check.True(client.Calls.SequenceEqual(capturePresses), "Retake sends neither a new capture nor a hold release.");
            Check.True(File.ReadAllBytes(destination).SequenceEqual(jpeg), "Retake leaves the exported composite intact.");
            await stage.ApplyStateAsync(ended with { });
            Check.False(stage.HasHeldResult, "Polling the dismissed result stays in preparation.");

            var noCondition = State("state-capture-no-condition");
            await stage.ApplyStateAsync(noCondition with
            {
                Capture = noCondition.Capture with { Result = noCondition.Capture.Result! with { RunId = "run-111-2" } },
            });
            Reach(window, canvas, "WpdCalibration").Command.Execute(null);
            Check.Equal(WpdCaptureStageViewModel.CalibrationText, stage.Notice);
            Check.False(stage.ExportCommand.CanExecute(null), "Originals alone do not enable composite export.");
            Reach(window, canvas, "WpdRetake").Command.Execute(null);
            Check.True(client.Calls.SequenceEqual(capturePresses), "The originals-only result also returns to preparation without a press.");

            var holdState = State("state-hold-power-cycle");
            await stage.ApplyStateAsync(holdState);
            var hold = holdState.Holds.Single();
            Check.Equal("CameraInspectionRequired", stage.CaptureBlocker ?? string.Empty);
            Check.False(stage.CaptureCommand.CanExecute(null), "A camera hold blocks another capture.");
            Check.True(stage.HasHeldResult, "An uncertain shutter first shows the result and its hold.");
            Reach(window, canvas, "WpdRetake").Command.Execute(null);
            Check.True(stage.IsPreparationVisible && stage.Holds.Single() == hold,
                "Returning to preparation keeps the hold until its own confirmed action.");
            var release = Reach(window, canvas, "WpdReleaseCameraHold");
            Check.True(release.IsEnabled && release.Command == stage.ReleaseCommand, "The hold action reaches the capture stage.");
            stage.Confirm = proposed =>
            {
                Check.Equal(hold.Confirm, proposed);
                return false;
            };
            release.Command.Execute(release.CommandParameter);
            Check.True(client.Calls.SequenceEqual(capturePresses), "Canceling release sends no press.");
            stage.Confirm = proposed => proposed == hold.Confirm;
            release.Command.Execute(release.CommandParameter);
            Check.Equal((WpdV3Press.ReleaseCameraHold, hold.HoldSerial), client.Calls.Last());
            Check.Equal("CameraInspectionRequired", stage.CaptureBlocker ?? string.Empty);
            Check.False(stage.FocusAtFramesCommand.CanExecute(null), "No focus is sent from a stopped camera.");
            var beforeFocus = client.Calls.Count;

            // The AF of the two cameras is Ctrl+F; its sending and its keys are in the contracts of the AF at the frames.
            Check.True(stage.FocusLines.SequenceEqual(holdState.Focus.SelectMany(row =>
                    new[] { row.Text, row.AutoFocus.Reason }.Where(sentence => sentence.Length > 0).Distinct()
                        .Select(sentence => $"{row.Alias}: {sentence}"))),
                "The Agent's own reasons for AF are shown with the camera's name.");
            Check.False(VisualDescendants<Button>(window).Any(button => button.IsVisible &&
                    AutomationProperties.GetAutomationId(button) is "WpdAutoFocus" or "WpdFocusNear" or "WpdFocusFar"),
                "The two-camera route has no AF, near or far button.");
            Check.Equal(beforeFocus, client.Calls.Count);

            // The diagnostic checks below read the last confirmed capture of the hold state (ended).
            await stage.ApplyStateAsync(holdState with { });
            client.StateReplyOverride = () => Task.FromResult(WpdV3Reply<WpdV3StateResult>.Refused(new WpdV3Refusal
            {
                ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.AgentFailure,
                Detail = "a detail that must stay out of the diagnostic snapshot",
            }));
            await stage.PollOnceAsync();
            var refusedDetail = window.BuildTechnicalDetail();
            Check.True(refusedDetail.Contains("capture=unavailable", StringComparison.Ordinal) &&
                refusedDetail.Contains("last confirmed capture=ended", StringComparison.Ordinal) &&
                refusedDetail.Contains("read state refused code=AgentFailure", StringComparison.Ordinal),
                "The technical dialog preserves the last confirmed capture when the current state is refused.");
            Check.False(refusedDetail.Contains("must stay out", StringComparison.Ordinal),
                "The diagnostic snapshot uses fixed refusal codes rather than diagnostic input strings.");
            client.StateReplyOverride = () => Task.FromException<WpdV3Reply<WpdV3StateResult>>(
                new IOException("a message that must stay out of the diagnostic snapshot"));
            await stage.PollOnceAsync();
            var failedDetail = window.BuildTechnicalDetail();
            Check.True(failedDetail.Contains("read state I/O failure", StringComparison.Ordinal) &&
                failedDetail.Contains("last confirmed capture=ended", StringComparison.Ordinal),
                "An I/O failure keeps the last confirmed result available to the diagnostic dialog.");
            Check.False(failedDetail.Contains("must stay out", StringComparison.Ordinal),
                "The diagnostic snapshot excludes exception messages.");

        }
        finally
        {
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            stage.Close();
            root.Delete(recursive: true);
        }

        // Every group has been run by now; the ones that could not be run for want of room are named, and the run is not a pass.
        if (NotRun.Count > 0)
            throw new GroupsNotRunException(NotRun.ToArray());
    }

    private static async Task RecordingDestinationPreparationWindowAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-recording-destination-screen-");
        var client = new FakeClient();
        var stage = new WpdCaptureStageViewModel(client, root.FullName);
        var window = new MainWindow(root.FullName, stage)
        {
            Left = -10000,
            Top = -10000,
            ShowActivated = false,
            ShowInTaskbar = false,
        };
        try
        {
            window.Show();
            await System.Windows.Threading.Dispatcher.Yield();
            var shell = (OperatorShellViewModel)window.DataContext;
            var canvas = (Grid)window.FindName("RootCanvas");
            var stopped = State("state-initial");
            var ready = Preparation(WpdV3RecordingDestinationPreparationStatus.Idle, allowed: true);
            client.AcceptHello();
            await stage.ApplyStateAsync(stopped);
            stage.OpenSettingsCommand.Execute(null);
            await PollAsync(stopped, ready);
            Check.False(stage.PrepareRecordingDestinationCommand.CanExecute(null), "The preparation requires screen consent.");

            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            await PollAsync(State("state-live-ready"), ready);
            Check.False(stage.PrepareRecordingDestinationCommand.CanExecute(null), "Preparation is refused while either live camera is active.");
            Check.True(stage.RecordingDestinationPreparationReason.Contains("ライブを止めてください", StringComparison.Ordinal),
                "The setup screen explains how to make the action available.");
            await PollAsync(State("state-capture-composing"), ready);
            Check.False(stage.PrepareRecordingDestinationCommand.CanExecute(null), "Preparation is refused while capture is composing.");
            await PollAsync(stopped with { HoldsReadable = false }, ready);
            Check.False(stage.PrepareRecordingDestinationCommand.CanExecute(null), "Unreadable holds block preparation.");
            // A hold record that cannot be read cannot be released from the screen, so the reason does not send a person to the release (#456).
            Check.Equal(WpdCaptureStageViewModel.HoldRecordUnreadableText, stage.RecordingDestinationPreparationReason);
            await PollAsync(stopped with { Holds = State("state-hold-power-cycle").Holds }, ready);
            Check.False(stage.PrepareRecordingDestinationCommand.CanExecute(null), "An unresolved hold blocks preparation.");
            Check.Equal(WpdCaptureStageViewModel.ReleaseHoldInstruction, stage.RecordingDestinationPreparationReason);
            await PollAsync(stopped, ready with { Allowed = false });
            Check.False(stage.PrepareRecordingDestinationCommand.CanExecute(null), "The Agent must allow the operation.");

            await PollAsync(stopped, ready);
            var button = Reach(window, canvas, "WpdPrepareRecordingDestination");
            Check.Equal("PCへ取り込む準備", button.Content?.ToString() ?? string.Empty);
            stage.Confirm = confirmation =>
            {
                Check.True(confirmation.Text.Contains("カメラ内メモリー", StringComparison.Ordinal),
                    "The confirmation explains the camera setting before any press.");
                return false;
            };
            await ((AsyncRelayCommand)button.Command).ExecuteAsync(null);
            Check.Equal(0, client.Calls.Count);
            stage.Confirm = _ =>
            {
                stage.SetScreenAllowsActions(false);
                return true;
            };
            await ((AsyncRelayCommand)button.Command).ExecuteAsync(null);
            Check.Equal(0, client.Calls.Count);

            stage.SetScreenAllowsActions(true);
            stage.Confirm = _ => true;
            await ((AsyncRelayCommand)button.Command).ExecuteAsync(null);
            Check.Equal((WpdV3Press.PrepareRecordingDestination, -1), client.Calls.Single());
            Check.False(stage.PrepareRecordingDestinationCommand.CanExecute(null), "An acknowledgement cannot enable another press.");
            Check.Equal(0, stage.RecordingDestinationPreparationRows.Count);
            stage.CloseSettingsCommand.Execute(null);
            Check.False(stage.LiveCommand.CanExecute(null), "An acknowledged preparation blocks Live View until it settles.");
            stage.OpenSettingsCommand.Execute(null);

            // The Agent's state read after the press shows no run and no result: the screen does not say "press again" for a button that is
            // not offered again, and says how it can be pressed again (#456).
            await PollAsync(stopped, ready);
            Check.Equal(WpdCaptureStageViewModel.RecordingDestinationUnconfirmed, stage.Notice);
            Check.Equal(WpdCaptureStageViewModel.RecordingDestinationUnconfirmed, stage.RecordingDestinationPreparationReason);
            Check.False(stage.PrepareRecordingDestinationCommand.CanExecute(null), "The preparation is not offered again.");

            await PollAsync(stopped, Preparation(WpdV3RecordingDestinationPreparationStatus.Running));
            Check.False(stage.PrepareRecordingDestinationCommand.CanExecute(null), "An active preparation has no second press.");
            Check.Equal(0, stage.RecordingDestinationPreparationRows.Count);
            Check.True(stage.RecordingDestinationPreparationReason.Contains("準備しています", StringComparison.Ordinal),
                "The setup screen distinguishes preparation in progress from completion.");

            await PollAsync(stopped, Preparation(WpdV3RecordingDestinationPreparationStatus.Finished, rows:
            [
                new() { Alias = "CAM-A", Text = "カメラ内メモリーを確認しました" },
                new() { Alias = "CAM-B", Text = "設定を確認できませんでした" },
            ]));
            window.UpdateLayout();
            var rowText = VisualDescendants<TextBlock>(window)
                .Where(text => text.IsVisible && text.DataContext is WpdV3RecordingDestinationPreparationRow).ToArray();
            var primaryText = (SolidColorBrush)window.FindResource("TextPrimaryBrush");
            foreach (var row in stage.RecordingDestinationPreparationRows)
            {
                foreach (var sentence in new[] { row.Alias, row.Text })
                    Check.True(rowText.Any(text => text.Text == sentence &&
                        text.Foreground is SolidColorBrush foreground && foreground.Color == primaryText.Color),
                        "Each fixed camera alias and its own result use the light text color.");
            }
            Check.Equal(2, stage.RecordingDestinationPreparationRows.Count);
            Check.False(stage.PrepareRecordingDestinationCommand.CanExecute(null), "Completed preparation is not repeated.");
            stage.CloseSettingsCommand.Execute(null);
            Check.True(stage.LiveCommand.CanExecute(null), "A confirmed close returns control to the usual live gate.");
            Check.Equal(1, client.Calls.Count);
        }
        finally
        {
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            stage.Close();
            root.Delete(recursive: true);
        }

        async Task PollAsync(WpdV3StateResult state, WpdV3RecordingDestinationPreparation preparation)
        {
            client.States.Enqueue(state with { });
            client.PreparationStates.Enqueue(preparation);
            await stage.PollOnceAsync();
        }
    }

    // The AutoAdjust button of the position section: always shown on the preparation screen, one press sends one
    // AutoAdjust, a disabled button carries the Agent's own reason, and the band shows the Agent's rows unchanged.
    private static async Task AutoAdjustWindowAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-auto-adjust-screen-");
        var client = new FakeClient();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, _ =>
        {
            var drawing = new GeometryDrawing(Brushes.White, null, new RectangleGeometry(new Rect(0, 0, 4, 3)));
            var image = new DrawingImage(drawing);
            image.Freeze();
            return image;
        });
        var window = new MainWindow(root.FullName, stage)
        {
            Left = -10000,
            Top = -10000,
            ShowActivated = false,
            ShowInTaskbar = false,
        };
        try
        {
            window.Show();
            await System.Windows.Threading.Dispatcher.Yield();
            var shell = (OperatorShellViewModel)window.DataContext;
            var canvas = (Grid)window.FindName("RootCanvas");
            client.AcceptHello();
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);

            // Stopped live view: the button stays in place, disabled, with the Agent's reason.
            var stopped = State("state-initial");
            await stage.ApplyStateAsync(stopped);
            var shownButton = Shown(window, "WpdAutoAdjust");
            Check.True(shownButton is not null, "The position section always shows the AutoAdjust button on the preparation screen.");
            var button = shownButton!;
            Check.Equal("自動調整", button.Content?.ToString() ?? string.Empty);
            Check.False(button.IsEnabled, "AutoAdjust cannot be pressed while live view is stopped.");
            RequireReason(window, button, stage, AutoAdjustRow(stopped).Reason);

            // Keyboard order: the button is the first control of the position section, before the hand steps.
            var section = (Panel)VisualTreeHelper.GetParent(button);
            var at = section.Children.IndexOf(button);
            Check.True(section.Children[0] is TextBlock { Text: "位置合わせ" } && at == 1,
                "AutoAdjust sits directly under the position section title.");
            Check.True(section.Children.OfType<Grid>().Count() >= 2 &&
                    section.Children.OfType<Grid>().All(child => section.Children.IndexOf(child) > at),
                "AutoAdjust comes before the camera choice, the step size and the arrow buttons.");
            Check.True(button.Focusable && button.IsTabStop &&
                    System.Windows.Input.KeyboardNavigation.GetTabIndex(button) == int.MaxValue,
                "AutoAdjust is reached by Tab in the order of the section.");

            // Live with a shown picture and the Agent's permission: one press sends one AutoAdjust.
            var ready = State("state-live-ready");
            var frame = new WpdV3CompositeFrameResult
            {
                FrameNumber = ready.Composite.FrameNumber, PlacementSerial = ready.Placement.Serial,
                Width = 4, Height = 3, SeamColumn = 1,
                Jpeg = [0xff, 0xd8, 0xff, 0xc0, 0, 8, 8, 0, 3, 0, 4, 0, 0xff, 0xda, 0xff, 0xd9],
            };
            Check.True(AutoAdjustRow(ready).Allowed, "The live fixture allows AutoAdjust.");
            await stage.ApplyStateAsync(ready, frame);
            button = Reach(window, canvas, "WpdAutoAdjust");
            Check.Equal(string.Empty, stage.AutoAdjustReason);
            await ((AsyncRelayCommand)button.Command).ExecuteAsync(null);
            await ((AsyncRelayCommand)button.Command).ExecuteAsync(null);
            (WpdV3Press Press, int Serial)[] onePress = [(WpdV3Press.AutoAdjust, frame.PlacementSerial)];
            Check.True(client.Calls.SequenceEqual(onePress),
                "One press sends one AutoAdjust against the shown picture, and a second press waits for a new state.");
            window.UpdateLayout();
            Check.False(button.IsEnabled, "An AutoAdjust acknowledgement still needs a new state.");
            Check.Equal(stage.CaptureReason, stage.AutoAdjustReason);
            Check.True(stage.AutoAdjustReason.Length > 0, "The waiting button explains why it cannot be pressed.");

            // A press that waits for a state read decides with the permission that read brings, not the old one.
            await stage.ApplyStateAsync(ready with { }, frame);
            Check.True(stage.AutoAdjustCommand.CanExecute(null), "A new state reopens AutoAdjust.");
            var refusedRow = AutoAdjustRow(State("state-capture-no-condition"));
            Check.False(refusedRow.Allowed || refusedRow.Reason.Length == 0, "The no-condition fixture carries the Agent's refusal text.");
            var refused = ready with
            {
                Presses = ready.Presses.Select(press => press.Press == WpdV3Press.AutoAdjust
                    ? press with { Allowed = false, Reason = refusedRow.Reason } : press).ToArray(),
            };
            var laterState = new TaskCompletionSource<WpdV3Reply<WpdV3StateResult>>(TaskCreationOptions.RunContinuationsAsynchronously);
            client.StateReplyOverride = () => laterState.Task;
            var before = client.Calls.Count;
            var poll = stage.PollOnceAsync();
            // The two presses are held, so that the press that waited for the read has ended before the reason is read.
            var firstPress = ((AsyncRelayCommand)button.Command).ExecuteAsync(null);
            var secondPress = ((AsyncRelayCommand)button.Command).ExecuteAsync(null);
            laterState.SetResult(WpdV3Reply<WpdV3StateResult>.Accepted(refused));
            await poll;
            await firstPress;
            await secondPress;
            // Drained below every pending dispatcher step before judging, as for the focus press above.
            await window.Dispatcher.InvokeAsync(static () => { }, System.Windows.Threading.DispatcherPriority.ApplicationIdle);
            client.StateReplyOverride = null;
            Check.Equal(before, client.Calls.Count);
            window.UpdateLayout();
            Check.False(button.IsEnabled, "An AutoAdjust press waiting for a state read cannot use a stale permission.");
            RequireReason(window, button, stage, refusedRow.Reason);

            // A capture in progress: the Agent's own reason.
            var capturing = State("state-capture-capturing");
            await stage.ApplyStateAsync(capturing);
            button = Shown(window, "WpdAutoAdjust")!;
            Check.False(button.IsEnabled, "AutoAdjust cannot be pressed during a capture.");
            RequireReason(window, button, stage, AutoAdjustRow(capturing).Reason);

            // A position decided from the live view (auto-button, then auto-start): the screen neither refuses the
            // state nor offers the return to automatic, and the band carries the Agent's rows unchanged.
            var adjusted = State("state-live-auto-adjusted");
            Check.Equal(WpdV3PlacementSource.AutoButton, adjusted.Placement.Source);
            foreach (var state in new[]
            {
                adjusted,
                adjusted with { Placement = adjusted.Placement with { Source = WpdV3PlacementSource.AutoStart } },
            })
            {
                var adjustedFrame = frame with
                {
                    FrameNumber = state.Composite.FrameNumber, PlacementSerial = state.Placement.Serial,
                };
                await stage.ApplyStateAsync(state, adjustedFrame);
                Check.True(stage.LiveImage is not null, "A live-view position keeps the shown picture.");
                Check.False(stage.ShowReturnToAutomatic, "A live-view position is not a hand-moved one.");
                Check.True(stage.CompositeRows.SequenceEqual(state.Composite.Rows), "The band rows are carried without rewriting.");
                window.UpdateLayout();
                var note = state.Composite.Rows.Single(row => row.Kind == "placementNote");
                Check.True(VisualDescendants<TextBlock>(window).Any(text => text.IsVisible && text.Text == note.Text),
                    "The Agent's placement note is visible in the band.");
                button = Reach(window, canvas, "WpdAutoAdjust");
                await ((AsyncRelayCommand)button.Command).ExecuteAsync(null);
                Check.Equal((WpdV3Press.AutoAdjust, state.Placement.Serial), client.Calls.Last());
            }

            // The individual cameras: the screen's existing sentence for a position that cannot move.
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            window.UpdateLayout();
            Check.False(button.IsEnabled, "AutoAdjust may not use a hidden composite's placement.");
            RequireReason(window, button, stage, WpdCompositeStageText.StepOffPerCameraView);
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            await stage.ApplyStateAsync(ready with { });
            window.UpdateLayout();
            Check.False(button.IsEnabled, "AutoAdjust waits for the joined picture.");
            RequireReason(window, button, stage, "表示を更新しています");

            // The capture result and the settings screen have no AutoAdjust.
            var callsBeforeScreens = client.Calls.Count;
            await stage.ApplyStateAsync(State("state-capture-no-condition"));
            Check.True(stage.HasHeldResult && Shown(window, "WpdAutoAdjust") is null,
                "The capture result screen has no AutoAdjust.");
            Check.False(stage.AutoAdjustCommand.CanExecute(null), "AutoAdjust cannot be pressed from the result screen.");
            Reach(window, canvas, "WpdRetake").Command.Execute(null);
            await stage.ApplyStateAsync(ready with { }, frame);
            stage.OpenSettingsCommand.Execute(null);
            Check.True(stage.IsSettingsVisible && Shown(window, "WpdAutoAdjust") is null,
                "The settings screen has no AutoAdjust.");
            Check.False(stage.AutoAdjustCommand.CanExecute(null), "AutoAdjust cannot be pressed from the settings screen.");
            stage.CloseSettingsCommand.Execute(null);
            Check.Equal(callsBeforeScreens, client.Calls.Count);
            Check.Equal(3, client.Calls.Count);
            Check.True(client.Calls.All(call => call.Press == WpdV3Press.AutoAdjust), "This screen sent nothing but AutoAdjust.");
        }
        finally
        {
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            stage.Close();
            root.Delete(recursive: true);
        }

        static WpdV3PressStatus AutoAdjustRow(WpdV3StateResult state) =>
            state.Presses.Single(press => press.Press == WpdV3Press.AutoAdjust);

        static void RequireReason(MainWindow window, Button button, WpdCaptureStageViewModel stage, string reason)
        {
            window.UpdateLayout();
            Check.Equal(reason, stage.AutoAdjustReason);
            Check.Equal(reason, button.ToolTip as string ?? string.Empty);
            Check.Equal(reason, AutomationProperties.GetHelpText(button));
            var shown = (TextBlock)window.FindName("WpdCaptureStage_AutoAdjustReason");
            Check.True(shown.IsVisible && shown.Text == reason, "The reason is written under the button, not only in its tooltip.");
        }
    }

    private static Button? Shown(MainWindow window, string id)
    {
        window.UpdateLayout();
        return VisualDescendants<Button>(window).SingleOrDefault(candidate =>
            AutomationProperties.GetAutomationId(candidate) == id && candidate.IsVisible);
    }

    private static async Task ShutdownWaitsForRecordingDestinationPreparationAsync()
    {
        var client = new FakeClient();
        client.AcceptHello();
        using var process = new FakeProcess();
        var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
        var options = new WpdAgentLifecycleOptions { StopPollAttempts = 1, MaxStopPresses = 1 };
        var talk = new WpdAgentTalkV3(_ => client, options, (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
        run.Attach(talk.CreateClient(run, new UnusedTransport()));
        var preparation = (IWpdRecordingDestinationPreparationClient)run.Client;
        await preparation.PrepareRecordingDestinationAsync(CancellationToken.None);
        Check.True(run.PressAttempted && !run.TryBeginEnding(), "A preparation press prevents force-ending the Agent.");

        var stopped = State("state-initial");
        client.IsDistrusted = true;
        client.StopLiveRefused = true;
        foreach (var reason in new[] { "2台の記録先を準備しています。", "カメラとの接続が閉じたことを確認できませんでした。" })
        {
            // The Agent's regular state covers both cases even when the trusted extension cannot be read.
            client.States.Enqueue(stopped with
            {
                Presses = stopped.Presses.Select(press => press with { Allowed = false, Reason = reason }).ToArray(),
            });
            var before = client.Calls.Count;
            Check.False(await talk.StopAndWaitAsync(run, CancellationToken.None), "Stopped Live View does not confirm the settings connection closed.");
            Check.Equal((WpdV3Press.StopLive, -1), client.Calls.Skip(before).Single());
        }

        client.States.Enqueue(stopped);
        Check.True(await talk.StopAndWaitAsync(run, CancellationToken.None), "The regular state confirms shutdown after the connection closes, even when the Agent is distrusted.");
        Check.Equal((WpdV3Press.StopLive, -1), client.Calls[^1]);
        Check.Equal(4, client.Calls.Count);
    }

    private static WpdV3RecordingDestinationPreparation Preparation(WpdV3RecordingDestinationPreparationStatus status,
        bool allowed = false, IReadOnlyList<WpdV3RecordingDestinationPreparationRow>? rows = null) =>
        new()
        {
            Status = status,
            Allowed = allowed,
            Reason = allowed ? string.Empty : "この操作は受け付けられません",
            Rows = rows ?? [],
        };

    private static async Task ShutdownWaitsForCaptureAsync()
    {
        var client = new FakeClient();
        client.AcceptHello();
        using var process = new FakeProcess();
        var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
        var options = new WpdAgentLifecycleOptions { StopPollAttempts = 1, MaxStopPresses = 1 };
        var talk = new WpdAgentTalkV3(_ => client, options, (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
        run.Attach(talk.CreateClient(run, new UnusedTransport()));
        await run.Client.CapturePairAsync(1);
        Check.True(run.PressAttempted && !run.TryBeginEnding(), "A press may have reached the Agent; its process cannot be terminated.");

        var active = State("state-capture-composing");
        Check.False(active.Cameras.Any(camera => camera.State is WpdCameraState.Live or WpdCameraState.Starting or WpdCameraState.Stopping),
            "The fixture is still composing after the live cameras stopped.");
        client.States.Enqueue(active);
        Check.False(await talk.StopAndWaitAsync(run, CancellationToken.None),
            "Stopped cameras alone cannot confirm shutdown while capture is active.");
        Check.Equal((WpdV3Press.StopLive, -1), client.Calls.Last());

        client.States.Enqueue(State("state-capture-failed") with
        {
            Cameras = active.Cameras.Select(camera => camera with
                { State = WpdCameraState.Failed, FailureText = "停止を確かめられませんでした" }).ToArray(),
        });
        Check.False(await talk.StopAndWaitAsync(run, CancellationToken.None),
            "A failed camera can still have an unconfirmed close.");

        client.States.Enqueue(State("state-capture-failed"));
        Check.True(await talk.StopAndWaitAsync(run, CancellationToken.None),
            "Shutdown can finish once capture is ended and the cameras are stopped.");
    }

    private static Button Reach(MainWindow window, Grid canvas, string id)
    {
        window.UpdateLayout();
        var button = VisualDescendants<Button>(window).Single(candidate => AutomationProperties.GetAutomationId(candidate) == id && candidate.IsVisible);
        button.BringIntoView();
        window.UpdateLayout();
        OverlayReach.Require(canvas, button, id);
        return button;
    }

    private static IEnumerable<T> VisualDescendants<T>(DependencyObject element) where T : DependencyObject
    {
        for (var index = 0; index < VisualTreeHelper.GetChildrenCount(element); index++)
        {
            var child = VisualTreeHelper.GetChild(element, index);
            if (child is T match)
                yield return match;
            foreach (var descendant in VisualDescendants<T>(child))
                yield return descendant;
        }
    }

    private static string Fixture(string name) =>
        File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v3", name + ".response.json"));

    private static WpdV3StateResult State(string name) => WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(
        Fixture(name), "wd-0002", ["CAM-A", "CAM-B"]).Value!;

    private static WpdV3StateResult WriteEvidence(string root, WpdV3StateResult state, out byte[] composite)
    {
        var result = state.Capture.Result!;
        var run = Path.Combine(root, "A0CameraStitcher", "operator-wpd", "pairs", result.RunId);
        byte[] jpeg = [0xff, 0xd8, 1, 0xff, 0xd9];
        var images = result.Images.Select(image =>
        {
            var path = image.Role == WpdV3ImageRole.Composite
                ? Path.Combine(run, "review", "uncalibrated-review.jpg")
                : Path.Combine(run, "capture", image.CameraAlias!, "original.jpg");
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            byte[] bytes = image.Role == WpdV3ImageRole.Composite
                ? jpeg
                : [0xff, 0xd8, image.CameraAlias == "CAM-A" ? (byte)2 : (byte)3, 0xff, 0xd9];
            File.WriteAllBytes(path, bytes);
            return image with { Bytes = bytes.Length, Sha256 = Convert.ToHexString(SHA256.HashData(bytes)) };
        }).ToArray();
        composite = jpeg;
        return state with { Capture = state.Capture with { Result = result with { Images = images } } };
    }

    private class FakeClient : IWpdCameraAgentClientV3, IWpdRecordingDestinationPreparationClient, IWpdCameraSettingsClient,
        IWpdSeamViewClient
    {
        // The seam review (#418). Nothing set: the Agent has no seam view and refuses the read as unsupported.
        public WpdV3SeamView? SeamViewAnswer { get; set; }
        public Func<Task<WpdV3Reply<WpdV3SeamView>>>? SeamViewReplyOverride { get; set; }
        public int SeamViewReads { get; private set; }

        public Task<WpdV3Reply<WpdV3SeamView>> ReadSeamViewAsync(CancellationToken cancellationToken = default)
        {
            SeamViewReads++;
            if (SeamViewReplyOverride is { } custom)
                return custom();
            return Task.FromResult(SeamViewAnswer is { } answer
                ? WpdV3Reply<WpdV3SeamView>.Accepted(answer)
                : WpdV3Reply<WpdV3SeamView>.Refused(new WpdV3Refusal
                {
                    ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
                }));
        }

        // The settings screen (#416). Nothing set: the Agent has no settings screen and refuses the read as unsupported.
        public WpdV3CameraSettings? CurrentSettings { get; set; }
        public Func<int, WpdV3CameraSettings?>? SettingsByRead { get; set; }
        public Func<WpdV3CameraSettingsPress, WpdV3Refusal?>? OnSettingsPress { get; set; }
        public List<WpdV3CameraSettingsPress> SettingsPresses { get; } = [];
        public int SettingsReads { get; private set; }

        public Task<WpdV3Reply<WpdV3CameraSettings>> ReadCameraSettingsAsync(CancellationToken cancellationToken = default)
        {
            var current = SettingsByRead is { } byRead ? byRead(SettingsReads) : CurrentSettings;
            SettingsReads++;
            return Task.FromResult(current is { } settings
                ? WpdV3Reply<WpdV3CameraSettings>.Accepted(settings)
                : WpdV3Reply<WpdV3CameraSettings>.Refused(new WpdV3Refusal
                {
                    ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
                }));
        }

        public Task<WpdV3Reply<WpdV3PressResult>> CameraSettingsAsync(WpdV3CameraSettingsPress press, CancellationToken cancellationToken = default)
        {
            SettingsPresses.Add(press);
            return Task.FromResult(OnSettingsPress?.Invoke(press) is { } refusal
                ? WpdV3Reply<WpdV3PressResult>.Refused(refusal)
                : WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult
                    { Press = WpdV3Press.CameraSettings, PressId = "test-press", CameraSettings = press }));
        }

        public List<(WpdV3Press Press, int Serial)> Calls { get; } = [];
        public Queue<WpdV3StateResult> States { get; } = new();
        public Func<Task<WpdV3Reply<WpdV3StateResult>>>? StateReplyOverride { get; set; }
        public Queue<WpdV3RecordingDestinationPreparation> PreparationStates { get; } = new();
        public int CompositeReads { get; private set; }
        public WpdV3HelloResult? AcceptedHello { get; private set; }
        public IReadOnlyList<string> RegisteredAliases => AcceptedHello?.Cameras ?? [];
        public bool IsDistrusted { get; set; }
        public bool IsVersionMismatch => false;
        public bool StopLiveRefused { get; set; }

        public void AcceptHello() => AcceptedHello =
            WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(Fixture("hello"), "wd-0001").Value;

        public Task<WpdV3Reply<WpdV3PressResult>> CapturePairAsync(int seenSerial, CancellationToken cancellationToken = default) =>
            Record(WpdV3Press.CapturePair, seenSerial);
        public Task<WpdV3Reply<WpdV3PressResult>> ReleaseCameraHoldAsync(int seenHoldSerial, CancellationToken cancellationToken = default) =>
            Record(WpdV3Press.ReleaseCameraHold, seenHoldSerial);
        public Task<WpdV3Reply<WpdV3PressResult>> ApproveCaptureSettingsAsync(int seenSettingsSerial, CancellationToken cancellationToken = default) =>
            Record(WpdV3Press.ApproveCaptureSettings, seenSettingsSerial);
        public Task<WpdV3Reply<WpdV3PressResult>> PrepareRecordingDestinationAsync(CancellationToken cancellationToken = default) =>
            Record(WpdV3Press.PrepareRecordingDestination, -1);
        public Task<WpdV3Reply<WpdV3RecordingDestinationPreparation>> ReadRecordingDestinationPreparationAsync(
            CancellationToken cancellationToken = default)
        {
            if (IsDistrusted)
                throw new InvalidOperationException("The distrusted Agent cannot answer the extension.");
            return Task.FromResult(PreparationStates.TryDequeue(out var state)
                ? WpdV3Reply<WpdV3RecordingDestinationPreparation>.Accepted(state)
                : WpdV3Reply<WpdV3RecordingDestinationPreparation>.Refused(new WpdV3Refusal
                {
                    ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
                }));
        }

        private Task<WpdV3Reply<WpdV3PressResult>> Record(WpdV3Press press, int serial)
        {
            Calls.Add((press, serial));
            return Task.FromResult(WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult { Press = press, PressId = "test-press" }));
        }

        public Task<WpdV3Reply<WpdV3HelloResult>> HelloAsync(CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3StateResult>> GetStateAsync(CancellationToken cancellationToken = default) =>
            StateReplyOverride?.Invoke() ?? Task.FromResult(WpdV3Reply<WpdV3StateResult>.Accepted(States.Dequeue()));
        public Task<WpdV3Reply<WpdV3PressResult>> PressAsync(WpdV3Press press, CancellationToken cancellationToken = default)
        {
            if (press != WpdV3Press.StopLive || !StopLiveRefused)
                return Record(press, -1);
            Calls.Add((press, -1));
            return Task.FromResult(WpdV3Reply<WpdV3PressResult>.Refused(new WpdV3Refusal
            {
                ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
                Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed],
                Code = "liveNotRunning",
            }));
        }
        // The presses of the position card (the estimate, a step, the return to automatic). OnPositionPress answers one with a refusal; set, a step
        // and the return to automatic are recorded like the estimate, and unset they stay unsupported.
        public Func<WpdV3Press, WpdV3Refusal?>? OnPositionPress { get; set; }
        private Task<WpdV3Reply<WpdV3PressResult>> PositionPress(WpdV3Press press, int seenSerial)
        {
            if (OnPositionPress?.Invoke(press) is { } refusal)
            {
                Calls.Add((press, seenSerial));
                return Task.FromResult(WpdV3Reply<WpdV3PressResult>.Refused(refusal));
            }

            return Record(press, seenSerial);
        }

        public Task<WpdV3Reply<WpdV3PressResult>> StepPositionAsync(string cameraAlias, WpdV3StepDirection direction,
            WpdV3StepSize size, int seenSerial, CancellationToken cancellationToken = default) =>
            OnPositionPress is null ? throw new NotSupportedException() : PositionPress(WpdV3Press.StepPosition, seenSerial);
        public string? LastFocusAlias { get; private set; }

        // The AF presses of Ctrl+F, in the order they were sent. OnFocus answers a press with a refusal and FocusFailure with a failed answer;
        // both are asked with the camera's alias and send nothing by default.
        public List<string> FocusAliases { get; } = [];
        public Func<string, WpdV3Refusal?>? OnFocus { get; set; }
        public Func<string, Exception?>? FocusFailure { get; set; }

        // An answer that comes later, as the test lets it: set, a press is sent and then waits for the task this returns.
        public Func<string, Task<WpdV3Reply<WpdV3PressResult>>?>? OnFocusReply { get; set; }
        public Task<WpdV3Reply<WpdV3PressResult>> FocusAsync(WpdV3Press action, string alias, CancellationToken cancellationToken = default)
        {
            LastFocusAlias = alias;
            FocusAliases.Add(alias);
            if (OnFocusReply?.Invoke(alias) is { } later)
            {
                Calls.Add((action, -1));
                return later;
            }

            if (FocusFailure?.Invoke(alias) is { } failure)
            {
                Calls.Add((action, -1));
                return Task.FromException<WpdV3Reply<WpdV3PressResult>>(failure);
            }

            if (OnFocus?.Invoke(alias) is { } refusal)
            {
                Calls.Add((action, -1));
                return Task.FromResult(WpdV3Reply<WpdV3PressResult>.Refused(refusal));
            }

            return Record(action, -1);
        }
        public Task<WpdV3Reply<WpdV3PressResult>> ReturnToAutomaticAsync(int seenSerial, CancellationToken cancellationToken = default) =>
            OnPositionPress is null ? throw new NotSupportedException() : PositionPress(WpdV3Press.ReturnToAutomatic, seenSerial);
        public Task<WpdV3Reply<WpdV3PressResult>> AutoAdjustAsync(int seenSerial, CancellationToken cancellationToken = default) =>
            PositionPress(WpdV3Press.AutoAdjust, seenSerial);
        // The picture of a camera in the per-camera view. Nothing set: the test does not ask for one.
        public Func<string, WpdFrameResult>? FrameFor { get; set; }
        public Task<WpdV3Reply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default) =>
            FrameFor is { } frame
                ? Task.FromResult(WpdV3Reply<WpdFrameResult>.Accepted(frame(cameraAlias)))
                : throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3CompositeFrameResult>> GetCompositeFrameAsync(CancellationToken cancellationToken = default)
        {
            CompositeReads++;
            return Task.FromResult(WpdV3Reply<WpdV3CompositeFrameResult>.Refused(new WpdV3Refusal
            {
                ResultCode = "CompositeFrameUnavailable", Detail = "no composite frame is available",
            }));
        }
    }

    private sealed class FakeProcess : IWpdAgentProcess
    {
        public int Id => 1;
        public bool HasExited => false;
        public int? ExitCode => null;
        public bool TryTerminate(TimeSpan wait) => throw new NotSupportedException();
        public void Dispose() { }
    }

    private sealed class UnusedTransport : IHardwareCameraAgentTransport
    {
        public Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default) =>
            throw new NotSupportedException();
    }
}
