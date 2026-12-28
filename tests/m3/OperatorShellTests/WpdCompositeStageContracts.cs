using System.IO;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>
/// Contracts for the joined video stage of the WPD route (Issue #351, stage 2). The stage is built as the product builds it:
/// the real stage 2 client and codec talk to an Agent that exists only as the other end of the pipe. What is replaced is
/// the border: the process (a fake that is never started), the pipe's transport (a fake Agent that answers with the sample
/// envelopes of the agreement, so the real codec reads them) and the window's product root.
/// </summary>
internal static class WpdCompositeStageContracts
{
    private const string AgentFileName = "A0CameraStitcher.WpdCameraAgent.exe";

    public static async Task RunAsync()
    {
        await TheStageReadsTheAgentsStateAndShowsItsWordsAsync();
        await TheLiveViewStartsOnlyWhenAPersonPressesAndThePictureAppearsAsync();
        await AHandStepIsSentWithThePictureOnTheScreenAndNothingElseAsync();
        await ThePressesNeedTheAgentTheScreenAndStageTwoAsync();
        await AnAgentOfAnotherVersionIsNotTalkedToAndNothingFallsBackAsync();
        await AStateThatCannotBeReadKeepsEveryHandStepOffAndSaysWhyAsync();
        await AStateThatCannotBeReadIsTreatedAsAnAgentThatIsNotTrustedAsync();
        await AStateThatCannotBeReadBeforeAnyPressSendsNothingAsync();
        await NoWordOfTheAgentStaysWhenItIsNotTrustedOrOutOfContactAsync();
        await AnAnswerThatDidNotComeHidesTheLevelUntilTheNextStateAsync();
        await ReadingAgainShowsOnlyTheNewStatesWordsAsync();
        await ContactLostAfterRepeatedSilenceOffersOnlyAReadingAgainAsync();
        await ASentenceTellsWhenAHandStepWasNotSentAsync();
        await ANewAgentStartsWithAnEmptyScreenAsync();
        await TheAgentsNoticeForAnOldPictureIsShownAsItWasSentAsync();
        await AHandStepIsForThePictureSeenWhenTheButtonWasPressedAsync();
        await AnAnswerThatBreaksTheAgreementClosesTheDisplayAsync();
        await TheLoopReadsAgainAndStopsWhenTheAgentIsNotTrustedOrTheStageClosesAsync();
        await ClosingStopsTheLiveViewAndNeverKillsAPressedAgentAsync();
        await TheJoinedVideoIsShownFirstAndTheCamerasOnlyWhenAPersonPicksThemAsync();
        await ThePerCameraViewReadsEachCamerasFrameAndNoJoinedPictureAsync();
        await HandStepsAreOffWhileThePerCameraViewIsShownAsync();
        await APerCameraFrameThatBreaksTheAgreementClosesTheDisplayAsync();
        await ThePerCameraViewNeverSwitchesByItselfAsync();
        await NoWordOfTheAgentStaysInThePanesWhenAnAnswerDoesNotComeAsync();
        await TheTechnicalDetailShowsTheV2AgentLinesAsync();
        await AFailureThatClosedBothCamerasCanBeClearedAndTheLiveViewStartedAgainAsync();
        await APressIsNeverSentAgainWithTheSameIdAsync();
        await AStopThatGotNoAnswerThenNotAllowedReadsTheStateAsync();
        await AFullPressTableOnStartLiveAsksToReopenTheAppAsync();
        await ANewAgentDropsThePictureTheSerialAndTheOldPressIdsAsync();
        TheScriptedClientHandsOverNoStateOfTheShapesTheCodecRefuses();
        TheProductWindowBuildsTheCaptureStageOnTheRealV3AgentLife();
        TheProductWpdWindowMakesNoSdkAgentLife();
        ClosingTheProductWindowEndsTheAgentBeforeTheLease();
        SourcesKeepToTheirPlaces();
    }

    /// <summary>The window of the stage 2 route: reach by hit testing, and every press arrives with its fields.</summary>
    public static async Task RunWindowAsync()
    {
        var root = Path.Combine(Path.GetTempPath(), "A0-WpdCompositeWindow-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        using var rig = new Rig(runLoop: false);
        MainWindow? window = null;
        try
        {
            await ATestRootRefusesTheRealV2AgentLifeAsync();
            window = NewWindow(root, rig);
            window.Show();
            var shell = (OperatorShellViewModel)window.DataContext;
            await WaitForAsync(
                () => rig.Agents.Count == 1 && rig.Stage.Status is not null && shell.UiState == OperatorUiState.AwaitingSafetyAck,
                "the Agent is started, its state is read and the consent is asked for");
            window.UpdateLayout();

            var canvas = (Grid)window.FindName("RootCanvas");
            var composite = (FrameworkElement)window.FindName("WpdCompositeStage_Root");
            var stageOne = (FrameworkElement)window.FindName("WpdLiveStage_Root");
            var primary = (Button)window.FindName("WpdCompositeStage_PrimaryButton");
            var picture = (Image)window.FindName("WpdCompositeStage_Picture");
            var band = (FrameworkElement)window.FindName("WpdCompositeStage_Band");
            var level = (FrameworkElement)window.FindName("WpdCompositeStage_Level");
            var close = (Button)window.FindName("TitleBar_CloseButton");
            var stepButtons = new[]
            {
                ("WpdCompositeStage_StepLeft", "Left"), ("WpdCompositeStage_StepRight", "Right"), ("WpdCompositeStage_StepUp", "Up"),
                ("WpdCompositeStage_StepDown", "Down"), ("WpdCompositeStage_RotateLeft", "RotateCcw"),
                ("WpdCompositeStage_RotateRight", "RotateCw"),
            }.Select(entry => (Button: (Button)window.FindName(entry.Item1), Parameter: entry.Item2)).ToArray();

            // The joined video stage is the one that shows; the stage 1 stage and the other stages do not.
            Check.True(composite.IsVisible, "the joined video stage shows");
            Check.False(stageOne.IsVisible, "the stage 1 stage does not show beside it");
            Check.True(shell.IsWpdRoute && shell.IsWpdCompositeStageVisible && !shell.IsWpdLiveStageVisible && !shell.IsStandardStageVisible && !shell.IsDualLiveStageVisible,
                "the route is the new one, with the joined video stage alone");
            Check.True(shell.WpdLiveStage is null, "no stage 1 stage was built");

            // Before the person agreed: the consent overlay is the only overlay, and the buttons are not pressable.
            Check.True(shell.IsConsentOverlayVisible, "the consent overlay is up at the start");
            foreach (var step in stepButtons)
            {
                Check.False(step.Button.IsEnabled, $"{step.Button.Name} cannot be pressed before the agreement");
            }

            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            window.UpdateLayout();
            Check.Equal(0, OverlayReach.ShowingOverlays(canvas).Count);
            OverlayReach.Require(canvas, primary, "the live button after the agreement");
            Check.Equal(WpdLiveStageText.StartLiveButton, (string)primary.Content);
            OverlayReach.Require(canvas, close, "close, after the agreement");
            Check.Equal(0, rig.Agent.PressCount);

            // The live view starts only by the person's press.
            primary.Command.Execute(primary.CommandParameter);
            await WaitForAsync(() => rig.Agent.Live, "the live view was started by the press");
            await rig.Stage.PollOnceAsync();
            await WaitForAsync(() => rig.Stage.HasPicture, "the joined picture is on the screen");
            window.UpdateLayout();
            Check.Equal(WpdLiveStageText.StopLiveButton, (string)primary.Content);
            Check.True(picture.IsVisible && picture.Source is not null, "the picture is shown");
            Check.True(band.IsVisible && level.IsVisible, "the band and the level lines are shown");
            var bandTexts = VisualDescendants<TextBlock>(band).Select(text => text.Text).ToArray();
            var sampleRows = Sample("state-live.response.json")["payload"]!["composite"]!["rows"]!.AsArray()
                .Select(row => row!["text"]!.GetValue<string>()).ToArray();
            Check.True(sampleRows.All(row => bandTexts.Contains(row)), "every row of the band is on the screen, as it was sent");
            Check.True(shell.LiveCompositeControls.IsJoinedViewActive, "the controls of the screen show the joined video");

            // The view switch: two choices, both reachable by a press. Picking sends nothing; the joined video is the default.
            var viewMode = (ListBox)window.FindName("WpdCompositeStage_ViewMode");
            var panes = (ItemsControl)window.FindName("WpdCompositeStage_Panes");
            var levelNotShown = (FrameworkElement)window.FindName("WpdCompositeStage_LevelNotShown");
            Check.Equal(2, viewMode.Items.Count);
            Check.Equal(WpdCompositeViewMode.Joined, (WpdCompositeViewMode)viewMode.SelectedValue);
            Check.False(panes.IsVisible, "the cameras are not shown at first");
            Check.False(levelNotShown.IsVisible, "the level lines are shown, so the fixed sentence is not");
            for (var index = 0; index < viewMode.Items.Count; index++)
            {
                var item = (FrameworkElement)viewMode.ItemContainerGenerator.ContainerFromIndex(index);
                Check.True(OverlayReach.IsReachable(canvas, item), $"view choice {index} is reachable: " + OverlayReach.Describe(canvas, item));
            }

            var operationsBeforePick = rig.Agent.OperationTotal;
            var pressesBeforePick = rig.Agent.PressCount;
            viewMode.SelectedIndex = 1;
            window.UpdateLayout();
            Check.Equal(WpdCompositeViewMode.PerCamera, rig.Stage.SelectedViewMode);
            Check.True(panes.IsVisible && !picture.IsVisible && !band.IsVisible && level.IsVisible, "the cameras show; the joined picture and the band do not; the level place stays");
            Check.Equal(operationsBeforePick, rig.Agent.OperationTotal);
            Check.Equal(pressesBeforePick, rig.Agent.PressCount);
            await rig.Stage.PollOnceAsync();
            window.UpdateLayout();
            Check.Equal(2, VisualDescendants<Image>(panes).Count(image => image.Source is not null));
            foreach (var step in stepButtons)
            {
                Check.False(step.Button.Command.CanExecute(step.Button.CommandParameter), $"{step.Button.Name} cannot be pressed in the per-camera view");
            }

            viewMode.SelectedIndex = 0;
            window.UpdateLayout();
            await rig.Stage.PollOnceAsync();
            window.UpdateLayout();
            Check.True(picture.IsVisible && band.IsVisible && !panes.IsVisible, "the joined video is back");

            // All six hand steps are reachable by a press and enabled.
            foreach (var step in stepButtons)
            {
                Check.True(
                    OverlayReach.IsReachable(canvas, step.Button) && step.Button.Command.CanExecute(step.Button.CommandParameter),
                    $"{step.Button.Name} is reachable and can be pressed: " + OverlayReach.Describe(canvas, step.Button));
            }

            // A press of a button sends that direction, for the camera that was chosen, with the picture's serial.
            var before = rig.Agent.Steps.Count;
            var left = stepButtons[0].Button;
            left.Command.Execute(left.CommandParameter);
            await WaitForAsync(() => rig.Agent.Steps.Count == before + 1, "the hand step arrived");
            var sent = rig.Agent.Steps[^1];
            Check.Equal("CAM-B", sent["cameraAlias"]!.GetValue<string>());
            Check.Equal("left", sent["direction"]!.GetValue<string>());
            Check.Equal("coarse", sent["size"]!.GetValue<string>());
            Check.Equal(0, sent["seenSerial"]!.GetValue<int>());
            Check.Equal(0, rig.Agent.UnexpectedOperations.Count);

            // All six directions, each by the press of its own button in the window (the stage is the one the product builds, on a fake
            // life): each arrives with its own name, for the camera chosen, with the serial of the picture that was on the screen.
            var wire = new Dictionary<string, string>
            {
                ["Left"] = "left", ["Right"] = "right", ["Up"] = "up", ["Down"] = "down", ["RotateCcw"] = "rotateCcw", ["RotateCw"] = "rotateCw",
            };
            foreach (var step in stepButtons)
            {
                await rig.Stage.PollOnceAsync();
                window.UpdateLayout();
                Check.True(
                    OverlayReach.IsReachable(canvas, step.Button) && step.Button.Command.CanExecute(step.Button.CommandParameter),
                    $"{step.Button.Name} can be pressed in the window: " + OverlayReach.Describe(canvas, step.Button));
                var stepsBefore = rig.Agent.Steps.Count;
                var serialOnScreen = rig.Stage.CurrentPictureSerial;
                step.Button.Command.Execute(step.Button.CommandParameter);
                await WaitForAsync(() => rig.Agent.Steps.Count == stepsBefore + 1, $"{step.Button.Name} arrived");
                Check.Equal(wire[step.Parameter], rig.Agent.Steps[^1]["direction"]!.GetValue<string>());
                Check.Equal(serialOnScreen, rig.Agent.Steps[^1]["seenSerial"]!.GetValue<int>());
                Check.Equal("CAM-B", rig.Agent.Steps[^1]["cameraAlias"]!.GetValue<string>());
            }

            // The size of a step: every choice can be pressed, and the one picked is the one that is sent.
            var stepSize = (ListBox)window.FindName("WpdCompositeStage_StepSize");
            Check.Equal(3, stepSize.Items.Count);
            for (var index = 0; index < stepSize.Items.Count; index++)
            {
                var item = (FrameworkElement)stepSize.ItemContainerGenerator.ContainerFromIndex(index);
                Check.True(OverlayReach.IsReachable(canvas, item), $"step size {index} can be pressed: " + OverlayReach.Describe(canvas, item));
            }

            var fineAt = rig.Stage.StepSizes.ToList().FindIndex(option => option.Size == LiveHandStepSize.Fine);
            var coarseAt = rig.Stage.StepSizes.ToList().FindIndex(option => option.Size == LiveHandStepSize.Coarse);
            var pixelAt = rig.Stage.StepSizes.ToList().FindIndex(option => option.Size == LiveHandStepSize.Pixel);
            Check.True(fineAt >= 0 && coarseAt >= 0 && pixelAt >= 0, "the table has the three sizes");
            Check.Equal(coarseAt, stepSize.SelectedIndex);
            stepSize.SelectedIndex = fineAt;
            await rig.Stage.PollOnceAsync();
            var beforeFine = rig.Agent.Steps.Count;
            stepButtons[0].Button.Command.Execute(stepButtons[0].Button.CommandParameter);
            await WaitForAsync(() => rig.Agent.Steps.Count == beforeFine + 1, "the fine step arrived");
            Check.Equal("fine", rig.Agent.Steps[^1]["size"]!.GetValue<string>());
            stepSize.SelectedIndex = pixelAt;
            await rig.Stage.PollOnceAsync();
            var beforePixel = rig.Agent.Steps.Count;
            stepButtons[0].Button.Command.Execute(stepButtons[0].Button.CommandParameter);
            await WaitForAsync(() => rig.Agent.Steps.Count == beforePixel + 1, "the smallest step arrived");
            Check.Equal("pixel", rig.Agent.Steps[^1]["size"]!.GetValue<string>());
            stepSize.SelectedIndex = coarseAt;
            Check.Equal(0, rig.Agent.UnexpectedOperations.Count);

            // The live button stops the live view by a press in the window, and starts it again.
            await rig.Stage.PollOnceAsync();
            window.UpdateLayout();
            OverlayReach.Require(canvas, primary, "the stop button while live");
            Check.Equal(WpdLiveStageText.StopLiveButton, (string)primary.Content);
            primary.Command.Execute(primary.CommandParameter);
            await WaitForAsync(() => !rig.Agent.Live, "the stop arrived");
            await rig.Stage.PollOnceAsync();
            window.UpdateLayout();
            OverlayReach.Require(canvas, primary, "the resume button after the stop");
            // The screen has been live, so the button that starts the live view again reads "resume", not "start" (the start is the first one).
            Check.Equal(WpdLiveStageText.ResumeLiveButton, (string)primary.Content);
            primary.Command.Execute(primary.CommandParameter);
            await WaitForAsync(() => rig.Agent.Live, "the start arrived again");
            Check.Equal(0, rig.Agent.UnexpectedOperations.Count);

            // The automatic adjustment is not offered on this route: its place is collapsed, by the one decision the side panel's
            // hand step place follows too, so a button that cannot be pressed is not on the screen.
            var autoAdjust = (FrameworkElement)window.FindName("IntegrationSlot_AutoAdjust");
            Check.False(shell.IsAutoAdjustSlotVisible, "the shell does not offer the automatic adjustment on the joined video route");
            Check.Equal(shell.IsPositionStepSlotVisible, shell.IsAutoAdjustSlotVisible);
            Check.Equal(Visibility.Collapsed, autoAdjust.Visibility);
            Check.False(autoAdjust.IsVisible, "the automatic adjustment is not on the screen");

            // The technical information of the window carries the lines of the stage 2 life.
            rig.Diagnostics.Append(MapLine);
            Check.True(window.BuildTechnicalDetail().Contains(MapLine, StringComparison.Ordinal), "the window's technical information has the Agent's line");

            // The reach of the title bar does not change.
            OverlayReach.RequireTitleBarAboveEveryOverlay(canvas);
        }
        finally
        {
            if (window is not null)
            {
                window.Close();
                await Task.Yield();
                if (rig.Agents.Count > 0 && rig.Launcher.Launches.Count > 0)
                {
                    // The close ends the live view and releases the Agent's handle.
                    await WaitForAsync(() => !rig.Agent.Live && rig.Launcher.Launches[0].Process.Disposed, "the close stopped the live view and released the Agent");
                }
            }

            Directory.Delete(root, recursive: true);
        }
    }

    /// <summary>
    /// The window of the stage 2 route, built as the product builds it (on a fake life): at eight moments (the start with the consent
    /// overlay, after the agreement, live, after a hand step, the cameras shown one by one, the joined video again, after the stop and
    /// after the Agent ended) no button or menu entry that captures, captures with auto focus or runs the diagnosis can be pressed, and the
    /// operating configuration cannot be changed. Reach is decided by hit testing.
    /// </summary>
    public static async Task RunWindowGatesAsync()
    {
        var root = Path.Combine(Path.GetTempPath(), "A0-WpdCompositeGates-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        using var rig = new Rig(runLoop: false);
        MainWindow? window = null;
        try
        {
            window = NewWindow(root, rig);
            window.Show();
            var shell = (OperatorShellViewModel)window.DataContext;
            await WaitForAsync(
                () => rig.Agents.Count == 1 && rig.Stage.Status is not null && shell.UiState == OperatorUiState.AwaitingSafetyAck,
                "the Agent is started, its state is read and the consent is asked for");
            window.UpdateLayout();

            var canvas = (Grid)window.FindName("RootCanvas");
            var guarded = new (string Name, System.Windows.Input.ICommand Command)[]
            {
                ("capture", shell.CaptureCommand),
                ("capture with auto focus", shell.CaptureWithAutoFocusCommand),
                ("diagnosis", shell.DiagnosticCommand),
            };
            var sources = OverlayReach.LogicalDescendants<System.Windows.Controls.Primitives.ButtonBase>(window)
                .Cast<FrameworkElement>()
                .Concat(OverlayReach.LogicalDescendants<MenuItem>(window))
                .Where(element => element is System.Windows.Input.ICommandSource { Command: { } command } && guarded.Any(entry => ReferenceEquals(entry.Command, command)))
                .ToArray();
            Check.True(sources.Length >= 2, "the buttons that capture were found in the markup");

            var moments = 0;
            void RequireOff(string when)
            {
                window.UpdateLayout();
                moments++;
                foreach (var element in sources)
                {
                    var source = (System.Windows.Input.ICommandSource)element;
                    var pressable = source.Command.CanExecute(source.CommandParameter) &&
                        (element is MenuItem ? element.Visibility == Visibility.Visible : OverlayReach.IsReachable(canvas, element));
                    Check.False(pressable, $"{when}: {element.Name} ({element.GetType().Name}) must not be pressable");
                }

                // What the commands and the shell say, apart from what the markup shows and what a hit test reaches: a command can be
                // run by keyboard or by automation without a pointer ever reaching its button.
                Check.True(shell.IsHardwareDualEnvironment, $"{when}: the route is composed as the hardware dual environment");
                Check.True(shell.IsWpdRoute && shell.IsWpdCompositeStageVisible && !shell.IsWpdLiveStageVisible, $"{when}: the joined video stage is the stage");
                Check.False(shell.IsDualLiveStageVisible || shell.IsStandardStageVisible, $"{when}: no other stage shows");
                Check.False(shell.IsDualBindingOverlayVisible, $"{when}: the assignment overlay is not shown");
                Check.False(shell.IsBindingMenuVisible, $"{when}: the menu entry for the assignment screen is not offered");
                Check.True(shell.DualBinding.IsRequired, $"{when}: the assignment is still required");
                Check.False(shell.DualBinding.IsReady, $"{when}: the assignment is never ready on this route");
                Check.True(shell.DualBinding.IsOverlayVisible, $"{when}: the gate itself is as closed as before");
                Check.False(shell.ShowBindingDemoCommand.CanExecute(null), $"{when}: the assignment screen cannot be called up");
                Check.False(shell.CanCapture, $"{when}: no capture");
                Check.False(shell.CanCaptureWithAutoFocus, $"{when}: no capture with focus");
                Check.False(shell.CaptureCommand.CanExecute(null), $"{when}: capture command");
                Check.False(shell.CaptureWithAutoFocusCommand.CanExecute(null), $"{when}: capture with focus command");
                Check.False(shell.DiagnosticCommand.CanExecute(null), $"{when}: diagnostic capture command");
                Check.False(shell.AutoFocusCommand.CanExecute(null), $"{when}: focus command");
                Check.False(shell.PrepareNewCaptureCommand.CanExecute(null), $"{when}: no preparing of a new capture");
                Check.False(shell.CanOpenHistoricalReview, $"{when}: no history window that can write an adoption");
                Check.False(shell.TryBeginHistoricalReview(), $"{when}: the history window cannot be begun");
                Check.False(shell.CanSelectCamera, $"{when}: the live view of both cameras is not a choice of one");
                Check.Equal(OperatorShellViewModel.WpdCaptureNotYetReason, shell.CaptureDisabledReason);
                Check.Equal(OperatorShellViewModel.WpdLiveOnlyBanner, shell.BannerText);
                Check.False(shell.CanChangeOperatingMode, $"{when}: the operating configuration cannot be changed");
            }

            RequireOff("at the start, with the consent overlay");

            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            RequireOff("after the agreement");

            var primary = (Button)window.FindName("WpdCompositeStage_PrimaryButton");
            primary.Command.Execute(primary.CommandParameter);
            await WaitForAsync(() => rig.Agent.Live, "the live view was started by the press");
            await rig.Stage.PollOnceAsync();
            RequireOff("while live");

            var left = (Button)window.FindName("WpdCompositeStage_StepLeft");
            var stepsBefore = rig.Agent.Steps.Count;
            left.Command.Execute(left.CommandParameter);
            await WaitForAsync(() => rig.Agent.Steps.Count == stepsBefore + 1, "the hand step arrived");
            await rig.Stage.PollOnceAsync();
            RequireOff("after a hand step");

            var viewMode = (ListBox)window.FindName("WpdCompositeStage_ViewMode");
            viewMode.SelectedIndex = 1;
            await rig.Stage.PollOnceAsync();
            RequireOff("with the cameras shown one by one");

            viewMode.SelectedIndex = 0;
            await rig.Stage.PollOnceAsync();
            RequireOff("with the joined video again");

            primary.Command.Execute(primary.CommandParameter);
            await WaitForAsync(() => !rig.Agent.Live, "the live view was stopped by the press");
            await rig.Stage.PollOnceAsync();
            RequireOff("after the stop");

            rig.Launcher.Launches[0].Process.Exit(3);
            await rig.Stage.PollOnceAsync();
            RequireOff("after the Agent ended");

            Check.Equal(8, moments);
            Check.Equal(0, rig.Agent.UnexpectedOperations.Count);
        }
        finally
        {
            if (window is not null)
            {
                window.Close();
                await Task.Yield();
            }

            Directory.Delete(root, recursive: true);
        }
    }

    /// <summary>
    /// Renders the window of the stage 2 route in three states to "&lt;name&gt;-1.png" (right after the start), "-2.png"
    /// (the live view with the joined picture, the band and the level lines), "-3.png" (after hand steps) and "-4.png" (the
    /// cameras shown one by one). The pictures
    /// are made here and are synthetic; the Agent is the fake one.
    /// </summary>
    internal static async Task RenderShotAsync(string outputPath)
    {
        var root = Path.Combine(Path.GetTempPath(), "A0-WpdCompositeShot-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        using var rig = new Rig(runLoop: false);
        MainWindow? window = null;
        try
        {
            window = NewWindow(root, rig);
            window.Show();
            var shell = (OperatorShellViewModel)window.DataContext;
            await WaitForAsync(
                () => rig.Agents.Count == 1 && rig.Stage.Status is not null && shell.UiState == OperatorUiState.AwaitingSafetyAck,
                "the Agent is started and the consent is asked for");
            var stem = Path.Combine(
                Path.GetDirectoryName(Path.GetFullPath(outputPath))!,
                Path.GetFileNameWithoutExtension(outputPath));

            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            await Task.Delay(500);
            RenderCanvas(window, stem + "-1.png");

            var primary = (Button)window.FindName("WpdCompositeStage_PrimaryButton");
            primary.Command.Execute(primary.CommandParameter);
            await WaitForAsync(() => rig.Agent.Live, "the live view was started by the press");
            await rig.Stage.PollOnceAsync();
            await WaitForAsync(() => rig.Stage.HasPicture, "the joined picture is on the screen");
            await Task.Delay(700);
            RenderCanvas(window, stem + "-2.png");

            var right = (Button)window.FindName("WpdCompositeStage_StepRight");
            var up = (Button)window.FindName("WpdCompositeStage_StepUp");
            foreach (var button in new[] { right, right, up })
            {
                var count = rig.Agent.Steps.Count;
                button.Command.Execute(button.CommandParameter);
                await WaitForAsync(() => rig.Agent.Steps.Count == count + 1, "the hand step arrived");
                await rig.Stage.PollOnceAsync();
            }

            await Task.Delay(700);
            RenderCanvas(window, stem + "-3.png");

            // The cameras one by one (the view switch picked by the person).
            var viewMode = (ListBox)window.FindName("WpdCompositeStage_ViewMode");
            viewMode.SelectedIndex = 1;
            await rig.Stage.PollOnceAsync();
            await Task.Delay(700);
            RenderCanvas(window, stem + "-4.png");
        }
        finally
        {
            if (window is not null)
            {
                window.Close();
                await Task.Yield();
            }

            Directory.Delete(root, recursive: true);
        }
    }

    // ---- the contracts -----------------------------------------------------------------------------

    private static async Task TheStageReadsTheAgentsStateAndShowsItsWordsAsync()
    {
        using var rig = new Rig();
        Check.True(rig.Stage.Status is null, "no status before the Agent was started");
        Check.False(rig.Stage.PositionStep.Allowed, "nothing is pressable before the start");

        await rig.Stage.InitializeAsync();
        Check.Equal(1, rig.Agents.Count);
        Check.Equal(2, rig.Agent.Operations.Count(operation => operation is "hello" or "state"));
        Check.True(rig.Agent.Operations.SequenceEqual(["hello", "state"]), "the first things asked are hello and the state: " + string.Join(",", rig.Agent.Operations));
        Check.Equal(0, rig.Agent.PressCount);
        Check.True(rig.Stage.Status is not null, "the state was read");
        Check.True(rig.Stage.Status!.AgentStage == LiveCompositeStatus.CompositeStage, "the stage is the one the hello said");

        // The Agent's words are shown as they were sent (byte for byte), whatever route they took.
        var initial = Sample("state-initial.response.json")["payload"]!;
        var controls = new LiveCompositeControlsViewModel();
        controls.ApplyJoined(rig.Stage.Status, rig.Stage.Table, rig.Stage.PositionStep);
        Check.True(controls.IsJoinedViewActive, "the controls show the joined video");
        Check.True(
            controls.BandRows.Select(row => row.Text).SequenceEqual(initial["composite"]!["rows"]!.AsArray().Select(row => row!["text"]!.GetValue<string>())),
            "the band rows are the Agent's, in order");
        Check.True(
            controls.JoinedLevelRows.Select(row => (row.Alias, row.Position, row.Text)).SequenceEqual(
                initial["level"]!.AsArray().Select(row => (row!["alias"]!.GetValue<string>(), row["position"]!.GetValue<string>(), row["text"]!.GetValue<string>()))),
            "the level lines are the Agent's, with its words for where each camera is");
        Check.True(
            controls.JoinedMovableCameras.Select(camera => (camera.Alias, camera.Text)).SequenceEqual(
                initial["stepPosition"]!["cameras"]!.AsArray().Select(row => (row!["alias"]!.GetValue<string>(), row["text"]!.GetValue<string>()))),
            "the words for the camera that can be moved are the Agent's");
        Check.True(
            controls.JoinedStepSizes.Select(option => option.Text).SequenceEqual(
                Sample("hello.response.json")["payload"]!["stepPosition"]!["sizes"]!.AsArray().Select(row => row!["text"]!.GetValue<string>())),
            "the step sizes are the Agent's words from the hello");

        // The step starts at the coarse size, and a pick that the Agent does not offer falls back to the coarse size, not to the last of the table.
        Check.True(
            rig.Stage.StepSizes.Select(option => option.Size).SequenceEqual([LiveHandStepSize.Fine, LiveHandStepSize.Coarse, LiveHandStepSize.Pixel]),
            "the three sizes, in the order of the table");
        Check.Equal(LiveHandStepSize.Coarse, rig.Stage.SelectedStepSize);
        rig.Stage.SelectedStepSize = LiveHandStepSize.Pixel;
        Check.Equal(LiveHandStepSize.Pixel, rig.Stage.SelectedStepSize);
        rig.Stage.SelectedStepSize = (LiveHandStepSize)99;
        Check.Equal(LiveHandStepSize.Coarse, rig.Stage.SelectedStepSize);
    }

    private static async Task TheLiveViewStartsOnlyWhenAPersonPressesAndThePictureAppearsAsync()
    {
        using var rig = new Rig();
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(liveView: true));

        // Nothing started by itself: the state was read, the live view is stopped, and the button offers a start.
        Check.Equal(0, rig.Agent.PressCount);
        Check.False(rig.Agent.Live, "the live view was not started by opening the screen");
        Check.Equal(WpdLiveStageText.StartLiveButton, rig.Stage.PrimaryActionText);
        Check.True(rig.Stage.CanUsePrimaryAction, "the start can be pressed once the screen and the Agent allow it");
        Check.False(rig.Stage.HasPicture, "no picture before the live view");

        await PressPrimaryAsync(rig.Stage);
        Check.True(rig.Agent.Live, "the person's press started it");
        Check.Equal(1, rig.Agent.PressCount);
        await rig.Stage.PollOnceAsync();
        Check.True(rig.Stage.HasPicture, "the joined picture is shown once the Agent has one");
        Check.Equal(WpdLiveStageText.StopLiveButton, rig.Stage.PrimaryActionText);
        Check.True(rig.Stage.PositionStep.Allowed, "the hand steps can be pressed with a picture on the screen: " + rig.Stage.PositionStep.DisabledReason);
        Check.Equal(0, rig.Agent.UnexpectedOperations.Count);

        // A second poll shows the same picture again without asking for a new decode of the same frame.
        var shown = rig.Stage.PictureImage;
        await rig.Stage.PollOnceAsync();
        Check.True(ReferenceEquals(shown, rig.Stage.PictureImage), "the same frame is not decoded again");

        // The stop is the person's press as well.
        await PressPrimaryAsync(rig.Stage);
        Check.False(rig.Agent.Live, "the person's stop stopped it");
        await rig.Stage.PollOnceAsync();
        Check.False(rig.Stage.HasPicture, "no picture of a live view that ended");
        Check.False(rig.Stage.PositionStep.Allowed, "no hand step without a picture");
    }

    private static async Task AHandStepIsSentWithThePictureOnTheScreenAndNothingElseAsync()
    {
        using var rig = new Rig();
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(liveView: true));
        await PressPrimaryAsync(rig.Stage);
        await rig.Stage.PollOnceAsync();
        var table = rig.Stage.Table!;
        Check.True(table.Directions.Count == 6, "the six directions of the agreement");

        // Every direction is sent as the sample request writes it, with the serial of the picture that was seen.
        var expected = new[]
        {
            (LiveHandStepDirection.Left, "left"), (LiveHandStepDirection.Right, "right"), (LiveHandStepDirection.Up, "up"),
            (LiveHandStepDirection.Down, "down"), (LiveHandStepDirection.RotateCcw, "rotateCcw"), (LiveHandStepDirection.RotateCw, "rotateCw"),
        };
        var seenSerial = rig.Stage.CurrentPictureSerial;
        foreach (var (direction, wire) in expected)
        {
            seenSerial = rig.Stage.CurrentPictureSerial;
            await PressStepAsync(rig.Stage, direction.ToString());
            var sent = rig.Agent.Steps[^1];
            Check.Equal("CAM-B", sent["cameraAlias"]!.GetValue<string>());
            Check.Equal(wire, sent["direction"]!.GetValue<string>());
            Check.Equal("coarse", sent["size"]!.GetValue<string>());
            Check.Equal(seenSerial, sent["seenSerial"]!.GetValue<int>());
            await rig.Stage.PollOnceAsync();
        }

        Check.Equal(6, rig.Agent.Steps.Count);
        Check.Equal(0, rig.Agent.UnexpectedOperations.Count);

        // The fine step is the one of the person's choice; the camera is the one chosen.
        rig.Stage.SelectedStepSize = LiveHandStepSize.Fine;
        await PressStepAsync(rig.Stage, nameof(LiveHandStepDirection.Left));
        Check.Equal("fine", rig.Agent.Steps[^1]["size"]!.GetValue<string>());

        // The position moved: the Agent's band says so in its own words, and the next picture belongs to the new position.
        await rig.Stage.PollOnceAsync();
        Check.True(rig.Stage.CurrentPictureSerial > seenSerial, "the picture was drawn again for the new position");

        // The sentence after a step that the Agent took is the screen's own, and it comes before the phase.
        Check.True(rig.Stage.StatusText.StartsWith(WpdCompositeStageText.StepAccepted, StringComparison.Ordinal), "the step was accepted: " + rig.Stage.StatusText);

        // A press that is not a direction is not a press: only the six names the buttons carry are directions.
        var before = rig.Agent.Steps.Count;
        foreach (var notADirection in new[] { "Sideways", "0", "1", "Left, Right", "left", " Left", "Left ", "" })
        {
            Check.False(rig.Stage.StepCommand.CanExecute(notADirection), $"'{notADirection}' is not a direction and cannot be pressed");
            await PressStepAsync(rig.Stage, notADirection);
        }

        Check.False(rig.Stage.StepCommand.CanExecute(null), "no direction cannot be pressed");
        Check.Equal(before, rig.Agent.Steps.Count);
    }

    // The press is allowed when the Agent allows it, the screen allows it and the Agent is of stage 2 (and a picture is on the
    // screen): the stage's decision is the rule's, whichever of them says no.
    private static async Task ThePressesNeedTheAgentTheScreenAndStageTwoAsync()
    {
        var table = new List<string>();
        foreach (var screenAllows in new[] { true, false })
        {
            foreach (var agentState in new[] { "live", "hand-refused", "idle" })
            {
                using var rig = new Rig();
                await rig.Stage.InitializeAsync();
                rig.Stage.ApplyAvailability(Availability(screenAllows));
                if (agentState != "idle")
                {
                    // The live view is started by the Agent's own state (the person's press is tested above); only the screen's
                    // answer about the live view is applied here, so a blocked screen is walked through the same way.
                    rig.Agent.Live = true;
                    rig.Agent.RefuseHandSteps = agentState == "hand-refused";
                    await rig.Stage.PollOnceAsync();
                }

                var decision = rig.Stage.PositionStep;
                var agentAllows = agentState == "live";
                var pictureOnScreen = rig.Stage.HasPicture;
                var expectAllowed = screenAllows && agentAllows && pictureOnScreen;
                Check.Equal(expectAllowed, decision.Allowed);
                if (!decision.Allowed)
                {
                    Check.True(decision.DisabledReason.Length > 0, "a blocked press says why");
                    if (!screenAllows)
                    {
                        // The screen's own reason comes first, whatever the Agent says.
                        Check.Equal(Availability(false).LiveView.DisabledReason, decision.DisabledReason);
                    }
                    else if (agentState == "hand-refused")
                    {
                        Check.Equal(FakeV2Agent.StepRefusalReason, decision.DisabledReason);
                    }
                }

                // The same decision is the button's: the command can run exactly when the decision allows.
                Check.Equal(decision.Allowed, rig.Stage.StepCommand.CanExecute("Left"));

                // A step that is called when it cannot be pressed sends nothing (the button's reach is not the only guard).
                if (!decision.Allowed)
                {
                    var stepsBefore = rig.Agent.Steps.Count;
                    var operationsBefore = rig.Agent.Operations.Count;
                    foreach (var name in new[] { "Left", "Right", "Up", "Down", "RotateCcw", "RotateCw" })
                    {
                        await rig.Stage.StepAsync(name);
                    }

                    Check.Equal(stepsBefore, rig.Agent.Steps.Count);
                    Check.Equal(operationsBefore, rig.Agent.Operations.Count);
                }
                table.Add($"{screenAllows}/{agentState}/{decision.Allowed}");
            }
        }

        Check.True(table.Contains("True/live/True") && table.Contains("False/live/False") && table.Contains("True/hand-refused/False") && table.Contains("True/idle/False"),
            "the walk reached the permitted press and every kind of block: " + string.Join(", ", table));

        // A stage 1 Agent is never a stage 2 Agent: nothing is pressable and it is not talked to in the other agreement.
        using var stageOne = new Rig();
        stageOne.NextAgentSaysStageOne = true;
        await stageOne.Stage.InitializeAsync();
        stageOne.Stage.ApplyAvailability(Availability(true));
        Check.False(stageOne.Stage.PositionStep.Allowed, "a stage 1 Agent allows no hand step");
        Check.False(stageOne.Stage.CanUsePrimaryAction, "a stage 1 Agent allows no start");
    }

    private static async Task AnAgentOfAnotherVersionIsNotTalkedToAndNothingFallsBackAsync()
    {
        using var rig = new Rig();
        rig.NextAgentSaysStageOne = true;
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));

        // Only the one hello was sent, and the process that nothing was pressed on was ended, not kept.
        Check.Equal(1, rig.Agents.Count);
        Check.True(rig.Agent.Operations.SequenceEqual(["hello"]), "only a hello was sent: " + string.Join(",", rig.Agent.Operations));
        Check.Equal(1, rig.Launcher.Launches[0].Process.TerminateCalls);
        Check.False(rig.Stage.CanUsePrimaryAction, "no button starts anything");
        Check.Equal("カメラ用のプログラムの版がこのアプリと合いません。アプリを入れ直してください。", rig.Stage.AlertText);
        Check.True(rig.Stage.IsAlertVisible && rig.Stage.AlertKind == "block", "the person is told");
        Check.True(rig.Stage.Status is null && !rig.Stage.PositionStep.Allowed, "no status and no hand step");
        Check.False(rig.Stage.HasPicture, "no picture");
        Check.Equal(1, rig.Launcher.Launches.Count);
        Check.Equal(0, rig.Agent.PressCount);
    }

    private static async Task AStateThatCannotBeReadKeepsEveryHandStepOffAndSaysWhyAsync()
    {
        // Before the first state arrives the stage says it is reading; a state that cannot be read says the answer is not
        // trusted. The two do not look alike.
        using var scripted = new ScriptedRig();
        await scripted.Stage.InitializeAsync();
        scripted.Stage.ApplyAvailability(Availability(true));
        Check.True(scripted.Stage.Status is not null, "the first state is read");

        scripted.Client.SayAStateTheCodecRefuses(scripted.Client.GoodState with { Level = [] });
        await scripted.Stage.PollOnceAsync();
        Check.True(scripted.Stage.Status is null, "a state of another Agent gives no status");
        Check.False(scripted.Stage.PositionStep.Allowed, "no hand step");
        Check.Equal(LiveCompositeStatus.AgentNotTrusted, scripted.Stage.PositionStep.DisabledReason);
        Check.Equal(LiveCompositeStatus.AgentNotTrusted, WpdLiveStageText.ReasonDistrusted);
        Check.False(scripted.Stage.StepCommand.CanExecute("Left"), "the command cannot run");

        var controls = new LiveCompositeControlsViewModel();
        controls.ApplyJoined(scripted.Stage.Status, scripted.Stage.Table, scripted.Stage.PositionStep);
        Check.False(controls.CanStepPosition, "the controls of the screen cannot step");
        Check.Equal(LiveCompositeStatus.AgentNotTrusted, controls.PositionStepDisabledReason);
        Check.True(controls.BandRows.Count == 0 && controls.JoinedLevelRows.Count == 0, "nothing of the unread state is shown");

        // The same screen with no state read yet says that the state is being read, and not that the answer is not trusted.
        using var waiting = new ScriptedRig();
        waiting.Client.StateAt = _ => throw new IOException("The pipe is not there yet.");
        await waiting.Stage.InitializeAsync();
        waiting.Stage.ApplyAvailability(Availability(true));
        Check.True(waiting.Stage.Status is null, "no state was read");
        Check.False(waiting.Stage.PositionStep.Allowed, "no hand step");
        Check.True(waiting.Stage.PositionStep.DisabledReason != LiveCompositeStatus.AgentNotTrusted, "not reading yet is not the same as not trusted");
        Check.Equal(WpdLiveStageText.ReasonReadingState, waiting.Stage.PositionStep.DisabledReason);

        // An Agent that sent a state that cannot be read is not trusted any more: it is not read again, whatever it sends next
        // (the person closes the app and opens it again, as the words say).
        var stateCalls = scripted.Client.StateCalls;
        scripted.Client.StateAt = _ => scripted.Client.GoodState;
        await scripted.Stage.PollOnceAsync();
        Check.Equal(stateCalls, scripted.Client.StateCalls);
        Check.True(scripted.Stage.Status is null, "a good state after it does not bring the status back");
        Check.Equal(LiveCompositeStatus.AgentNotTrusted, scripted.Stage.PositionStep.DisabledReason);
    }

    // ---- a state that cannot be read, an answer that broke the agreement, silence: the screen holds nothing of the Agent ----

    private static async Task StartScriptedLiveAsync(ScriptedRig rig)
    {
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));

        // The scripted Agent takes the start and its answer does not come; the next reading says live.
        await PressPrimaryAsync(rig.Stage);
        await rig.Stage.PollOnceAsync();
        Check.True(rig.Stage.HasPicture && rig.Stage.Status is not null, "live, with a picture and a status");
        Check.True(rig.Stage.PositionStep.Allowed, "the hand steps can be pressed: " + rig.Stage.PositionStep.DisabledReason);
    }

    // What the screen shows when the Agent is not trusted, out of contact or silent: only the screen's fixed words.
    private static async Task AssertNoWordOfTheAgentStaysAsync(WpdCompositeStageViewModel stage, Bound bound, string expectedAlert, string what)
    {
        Check.True(stage.Status is null, $"{what}: no status");
        Check.False(stage.HasPicture, $"{what}: no picture");
        Check.Equal(0, stage.MovableCameras.Count);
        Check.True(stage.Panes.All(pane => !pane.IsImageVisible), $"{what}: no picture of a camera");
        Check.False(bound.Controls.IsJoinedViewActive, $"{what}: the controls show no joined video");
        Check.Equal(0, bound.Controls.BandRows.Count);
        Check.Equal(0, bound.Controls.JoinedLevelRows.Count);
        Check.Equal(0, bound.Controls.JoinedMovableCameras.Count);
        Check.Equal(0, bound.Controls.JoinedStepSizes.Count);
        Check.False(stage.IsBandVisible, $"{what}: no band");
        Check.True(stage.IsLevelNotShownVisible, $"{what}: the level place says it shows nothing");
        Check.Equal(WpdCompositeStageText.LevelNotShown, stage.LevelNotShownText);
        Check.Equal(WpdCompositeStageText.PicturePlaceholderClosed, stage.PicturePlaceholderText);
        Check.Equal(expectedAlert, stage.AlertText);
        Check.Equal(string.Empty, stage.StatusText);
        Check.False(stage.PositionStep.Allowed, $"{what}: no hand step");
        Check.False(stage.StepCommand.CanExecute("Left"), $"{what}: the command cannot run");
        foreach (var name in new[] { "Left", "Right", "Up", "Down", "RotateCcw", "RotateCw" })
        {
            await stage.StepAsync(name);
        }
    }

    private static async Task AStateThatCannotBeReadIsTreatedAsAnAgentThatIsNotTrustedAsync()
    {
        using var rig = new ScriptedRig();
        var bound = new Bound(rig.Stage);
        await StartScriptedLiveAsync(rig);
        Check.Equal(1, rig.Client.Presses.Count(press => press == "StartLive"));
        var frameCalls = rig.Client.CompositeFrameCalls;

        // A state of another Agent: its level lines are not the cameras of the hello. The codec of the pipe refuses such a
        // state before it gets this far (it reads every line against the same cameras), so only a client at the interface can
        // hand it over: this is the one place where the screen's own handling of an unreadable state is tested alone.
        rig.Client.SayAStateTheCodecRefuses(rig.Client.LiveState with { Level = [] });
        await rig.Stage.PollOnceAsync();
        await AssertNoWordOfTheAgentStaysAsync(rig.Stage, bound, WpdLiveStageText.AlertDistrustedAgreement, "an unreadable state");
        Check.True(rig.Stage.Table is null, "the Agent is not used any more, so its table is dropped");
        Check.False(rig.Stage.CanUsePrimaryAction, "nothing can be started or stopped");
        Check.Equal(WpdLiveStageText.ReasonDistrusted, rig.Stage.PrimaryActionDisabledReason);
        Check.Equal(LiveCompositeStatus.AgentNotTrusted, rig.Stage.PositionStep.DisabledReason);

        // One stop for an Agent a press had reached, and nothing else: no picture is asked for, no step is sent.
        Check.Equal(1, rig.Client.Presses.Count(press => press == "StopLive"));
        Check.Equal(1, rig.Client.Presses.Count(press => press == "StartLive"));
        Check.Equal(0, rig.Client.Steps.Count);
        Check.Equal(frameCalls, rig.Client.CompositeFrameCalls);

        // It is not read again.
        var stateCalls = rig.Client.StateCalls;
        await rig.Stage.PollOnceAsync();
        Check.Equal(stateCalls, rig.Client.StateCalls);
        Check.Equal(frameCalls, rig.Client.CompositeFrameCalls);
        Check.Equal(1, rig.Client.Presses.Count(press => press == "StopLive"));
    }

    private static async Task AStateThatCannotBeReadBeforeAnyPressSendsNothingAsync()
    {
        using var rig = new ScriptedRig();
        var bound = new Bound(rig.Stage);
        rig.Client.SayAStateTheCodecRefuses(rig.Client.GoodState with { Level = [] });
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));
        await AssertNoWordOfTheAgentStaysAsync(rig.Stage, bound, WpdLiveStageText.AlertDistrustedAgreement, "an unreadable first state");
        Check.Equal(0, rig.Client.Presses.Count);
        Check.Equal(0, rig.Client.Steps.Count);
        Check.Equal(0, rig.Client.CompositeFrameCalls);
    }

    private static async Task NoWordOfTheAgentStaysWhenItIsNotTrustedOrOutOfContactAsync()
    {
        // What the Agent said before: a camera that failed, with the Agent's own sentence for it.
        var scenarios = new (string What, string Alert, bool OffersReadingAgain, Func<ScriptedRig, Task> Arrange)[]
        {
            (
                "a state that cannot be read",
                WpdLiveStageText.AlertDistrustedAgreement,
                false,
                async rig =>
                {
                    rig.Client.SayAStateTheCodecRefuses(rig.Client.LiveState with { Level = [] });
                    await rig.Stage.PollOnceAsync();
                }),
            (
                "an answer that breaks the agreement",
                WpdLiveStageText.AlertDistrustedAgreement,
                false,
                async rig =>
                {
                    rig.Client.StateAt = _ => throw new HardwareProtocolViolationException("InvalidPayload", "A test answer that breaks the agreement.");
                    await rig.Stage.PollOnceAsync();
                }),
            (
                "answers that stopped coming",
                WpdLiveStageText.AlertLostContact,
                true,
                async rig =>
                {
                    rig.Client.StateAt = _ => throw new IOException("The pipe went away (a test).");
                    for (var attempt = 0; attempt < ScriptedRig.FailureLimit; attempt++)
                    {
                        await rig.Stage.PollOnceAsync();
                    }
                }),
            (
                "a failure nobody foresaw",
                WpdLiveStageText.UnexpectedFailureReadAgain,
                true,
                async rig =>
                {
                    rig.Client.StateAt = _ => rig.Client.LiveState;
                    await rig.Stage.PollOnceAsync();
                    rig.Client.CompositeFrameAt = () => throw new NullReferenceException("A test failure nobody foresaw.");
                    await PressPrimaryAsync(rig.Stage);
                }),
        };

        foreach (var scenario in scenarios)
        {
            using var rig = new ScriptedRig();
            var bound = new Bound(rig.Stage);
            await StartScriptedLiveAsync(rig);

            // The Agent has said something with its own words: a failed camera.
            rig.Client.StateAt = _ => rig.Client.FailedState;
            await rig.Stage.PollOnceAsync();
            var failureText = rig.Client.FailedState.Cameras.Single(camera => camera.State == WpdCameraState.Failed).FailureText;
            Check.True(failureText.Length > 0 && rig.Stage.AlertText.Contains(failureText, StringComparison.Ordinal), "the Agent's sentence about the failed camera is shown while it is read");

            await scenario.Arrange(rig);
            await AssertNoWordOfTheAgentStaysAsync(rig.Stage, bound, scenario.Alert, scenario.What);
            Check.False(rig.Stage.AlertText.Contains(failureText, StringComparison.Ordinal), $"{scenario.What}: the failure sentence of the camera is gone");
            Check.Equal(0, rig.Client.Steps.Count);
            if (scenario.OffersReadingAgain)
            {
                Check.Equal(WpdLiveStageText.ReadAgainButton, rig.Stage.PrimaryActionText);
                Check.True(rig.Stage.CanUsePrimaryAction, $"{scenario.What}: the person can read the state again");
                Check.True(rig.Stage.Table is not null, $"{scenario.What}: the table of the hello is kept for the reading again");
            }
            else
            {
                Check.False(rig.Stage.CanUsePrimaryAction, $"{scenario.What}: nothing can be pressed");
                Check.Equal(WpdLiveStageText.ReasonDistrusted, rig.Stage.PrimaryActionDisabledReason);
                Check.True(rig.Stage.Table is null, $"{scenario.What}: the table is dropped with the Agent");
            }
        }
    }

    private static async Task AnAnswerThatDidNotComeHidesTheLevelUntilTheNextStateAsync()
    {
        using var rig = new ScriptedRig();
        var bound = new Bound(rig.Stage);
        await StartScriptedLiveAsync(rig);
        var liveLevelTexts = bound.Controls.JoinedLevelRows.Select(row => row.Text).ToArray();
        Check.True(liveLevelTexts.Length == 2 && bound.Controls.BandRows.Count > 0, "the level lines and the band are shown while the state is read");

        // One answer that did not come: no word of the Agent is shown, and nothing is decided from the state before it.
        rig.Client.StateAt = _ => throw new IOException("The pipe went away (a test).");
        await rig.Stage.PollOnceAsync();
        Check.True(rig.Stage.Status is null, "no status");
        Check.Equal(0, bound.Controls.JoinedLevelRows.Count);
        Check.Equal(0, bound.Controls.BandRows.Count);
        Check.True(rig.Stage.IsLevelNotShownVisible && !rig.Stage.IsBandVisible, "the level place says it shows nothing, and there is no band");
        Check.True(rig.Stage.StatusText.Contains(WpdLiveStageText.StatusWaitingAnswerWithCount(1, ScriptedRig.FailureLimit), StringComparison.Ordinal), "the state says how many answers did not come: " + rig.Stage.StatusText);
        Check.False(rig.Stage.HasPicture, "no picture");
        Check.False(rig.Stage.PositionStep.Allowed, "no hand step");
        Check.Equal(WpdLiveStageText.ReasonReadingState, rig.Stage.PositionStep.DisabledReason);
        Check.False(rig.Stage.CanUsePrimaryAction, "the button is not decided from the state before");
        Check.Equal(WpdLiveStageText.ReasonReadingState, rig.Stage.PrimaryActionDisabledReason);
        Check.Equal(string.Empty, rig.Stage.AlertText);

        // The next state that is read brings the level lines back, from that state.
        rig.Client.StateAt = _ => rig.Client.LiveState with { Level = ChangedLevel(rig.Client.LiveState, "試験の新しい水準器の文") };
        await rig.Stage.PollOnceAsync();
        Check.True(rig.Stage.Status is not null, "the status is back");
        Check.True(bound.Controls.JoinedLevelRows.All(row => row.Text == "試験の新しい水準器の文") && bound.Controls.JoinedLevelRows.Count == 2, "the level lines are the new state's");
        Check.True(rig.Stage.IsBandVisible && !rig.Stage.IsLevelNotShownVisible, "the band is back and the fixed sentence is gone");
        Check.True(rig.Stage.HasPicture, "the picture is back");
        Check.True(rig.Stage.StatusText.Contains(WpdLiveStageText.StatusLive, StringComparison.Ordinal), "the state says live: " + rig.Stage.StatusText);
    }

    private static IReadOnlyList<WpdV2LevelEntry> ChangedLevel(WpdV2StateResult state, string text) =>
        state.Level.Select(entry => entry with { Text = text }).ToArray();

    private static async Task ReadingAgainShowsOnlyTheNewStatesWordsAsync()
    {
        using var rig = new ScriptedRig();
        var bound = new Bound(rig.Stage);
        await StartScriptedLiveAsync(rig);
        var oldWords = bound.Controls.JoinedLevelRows.Select(row => row.Text).Distinct().ToArray();
        Check.True(oldWords.Length > 0, "the first state's level words are on the screen");

        var beforeSilence = bound.Log.Count;
        rig.Client.StateAt = _ => throw new IOException("The pipe went away (a test).");
        for (var attempt = 0; attempt < ScriptedRig.FailureLimit; attempt++)
        {
            await rig.Stage.PollOnceAsync();
        }

        Check.Equal(WpdLiveStageText.AlertLostContact, rig.Stage.AlertText);
        Check.Equal(WpdLiveStageText.ReadAgainButton, rig.Stage.PrimaryActionText);

        // The Agent now says other words. From this point on, no old word may be shown at any moment.
        const string newWords = "試験の読み直しの後の水準器の文";
        rig.Client.StateAt = _ => rig.Client.LiveState with { Level = ChangedLevel(rig.Client.LiveState, newWords) };
        var firstNewMoment = bound.Log.Count;
        await PressPrimaryAsync(rig.Stage);
        Check.True(rig.Stage.Status is not null, "the state was read again");
        Check.True(bound.Controls.JoinedLevelRows.Count == 2 && bound.Controls.JoinedLevelRows.All(row => row.Text == newWords), "the new state's words are on the screen");
        Check.True(bound.Log.Count > firstNewMoment, "the screen was updated by the reading");
        foreach (var moment in bound.Log.Skip(beforeSilence))
        {
            foreach (var oldWord in oldWords)
            {
                Check.False(moment.Contains(oldWord, StringComparison.Ordinal), "an old word of the Agent was shown after contact was lost");
            }
        }

        Check.Equal(string.Empty, rig.Stage.AlertText);
        Check.Equal(0, rig.Client.Steps.Count);
        Check.Equal(1, rig.Client.Presses.Count);
    }

    // A hand step that the checks before the request is written refuse is not sent, and the screen says so in its own words;
    // the Agent is not distrusted for it.
    private static async Task ASentenceTellsWhenAHandStepWasNotSentAsync()
    {
        using var rig = new ScriptedRig();
        await StartScriptedLiveAsync(rig);
        rig.Client.StepFailure = new HardwareProtocolViolationException("InvalidPayload", "A test refusal before the request is written.");
        await rig.Stage.StepAsync(nameof(LiveHandStepDirection.Left));
        Check.True(rig.Stage.StatusText.StartsWith(WpdCompositeStageText.StepNotSent, StringComparison.Ordinal), "the screen says the step was not sent: " + rig.Stage.StatusText);
        Check.True(rig.Stage.Status is not null && rig.Stage.AlertText.Length == 0, "the Agent is still trusted");
        Check.Equal(0, rig.Client.Presses.Count(press => press == "StopLive"));
    }

    private static async Task ContactLostAfterRepeatedSilenceOffersOnlyAReadingAgainAsync()
    {
        // The pipe's own fake: the transport throws, so the real client and codec are on the path.
        using var rig = new Rig();
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));
        await PressPrimaryAsync(rig.Stage);
        await rig.Stage.PollOnceAsync();
        Check.True(rig.Stage.HasPicture, "a picture before the silence");

        rig.Agent.ThrowOnState = true;
        for (var attempt = 0; attempt < Rig.FailureLimit; attempt++)
        {
            await rig.Stage.PollOnceAsync();
            Check.False(rig.Stage.HasPicture, "no picture while an answer did not come");
            Check.True(rig.Stage.Status is null, "no status while an answer did not come");
        }

        Check.False(rig.Stage.HasPicture, "no picture");
        Check.True(rig.Stage.Status is null, "no status");
        Check.False(rig.Stage.PositionStep.Allowed, "no hand step");
        Check.Equal(WpdLiveStageText.AlertLostContact, rig.Stage.PositionStep.DisabledReason);
        Check.Equal(WpdLiveStageText.AlertLostContact, rig.Stage.AlertText);
        Check.Equal(WpdLiveStageText.ReadAgainButton, rig.Stage.PrimaryActionText);
        Check.True(rig.Stage.CanUsePrimaryAction, "reading again can be pressed");
        var pressCount = rig.Agent.PressCount;
        var operations = rig.Agent.Operations.Count;

        // A poll of a screen that lost contact asks nothing.
        await rig.Stage.PollOnceAsync();
        Check.Equal(operations, rig.Agent.Operations.Count);

        // Reading again is the person's press; it reads the state and sends no press to the Agent.
        rig.Agent.ThrowOnState = false;
        await PressPrimaryAsync(rig.Stage);
        Check.True(rig.Stage.Status is not null, "the state was read again");
        Check.Equal(pressCount, rig.Agent.PressCount);
        Check.Equal(0, rig.Agent.UnexpectedOperations.Count);
        Check.Equal(string.Empty, rig.Stage.AlertText);
    }

    private static async Task ANewAgentStartsWithAnEmptyScreenAsync()
    {
        using var rig = new Rig();
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));
        await PressPrimaryAsync(rig.Stage);
        await rig.Stage.PollOnceAsync();
        Check.True(rig.Stage.HasPicture && rig.Stage.Status is not null, "a picture and a status of the first Agent");
        var firstStatus = rig.Stage.Status;

        // The Agent ends. Nothing of it stays on the screen.
        rig.Launcher.Launches[0].Process.Exit(7);
        await rig.Stage.PollOnceAsync();
        Check.False(rig.Stage.HasPicture, "no picture of an Agent that ended");
        Check.True(rig.Stage.Status is null, "no status of an Agent that ended");
        Check.False(rig.Stage.PositionStep.Allowed, "no hand step");
        Check.Equal(WpdCompositeStageText.StepOffAgentEnded, rig.Stage.PositionStep.DisabledReason);
        Check.Equal(WpdLiveStageText.RestartAgentButton, rig.Stage.PrimaryActionText);

        // A new Agent is started only by the person's press, and it starts closed with a clean screen.
        Check.Equal(1, rig.Launcher.Launches.Count);
        await PressPrimaryAsync(rig.Stage);
        Check.Equal(2, rig.Launcher.Launches.Count);
        Check.Equal(2, rig.Agents.Count);
        Check.False(rig.Agents[1].Live, "the new Agent starts closed");
        Check.Equal(0, rig.Agents[1].PressCount);
        Check.False(rig.Stage.HasPicture, "no picture is carried over");
        Check.False(ReferenceEquals(firstStatus, rig.Stage.Status), "the status is the new Agent's own");
        Check.False(rig.Stage.PositionStep.Allowed, "no hand step before the person starts the live view of the new Agent");
    }

    private static async Task TheAgentsNoticeForAnOldPictureIsShownAsItWasSentAsync()
    {
        using var rig = new Rig();
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));
        await PressPrimaryAsync(rig.Stage);
        await rig.Stage.PollOnceAsync();

        // The Agent takes a press for a picture that is no longer the newest and answers with a notice in its band.
        rig.Agent.HandNoticeOnNextState = true;
        await PressStepAsync(rig.Stage, nameof(LiveHandStepDirection.Left));
        var notice = Sample("state-live-hand-refused.response.json")["payload"]!["composite"]!["rows"]!.AsArray()
            .Single(row => row!["kind"]!.GetValue<string>() == "handNotice")!["text"]!.GetValue<string>();
        var controls = new LiveCompositeControlsViewModel();
        controls.ApplyJoined(rig.Stage.Status, rig.Stage.Table, rig.Stage.PositionStep);
        Check.True(controls.BandRows.Any(row => row.Kind == "handNotice" && row.Text == notice), "the Agent's notice is in the band, as it was sent");
        Check.True(
            System.Text.Encoding.UTF8.GetBytes(controls.BandRows.Single(row => row.Kind == "handNotice").Text)
                .SequenceEqual(System.Text.Encoding.UTF8.GetBytes(notice)),
            "the notice is the same bytes");
    }

    // A hand step is for the picture the person saw when the button was pressed, not for one that a reading put on the
    // screen while the press waited for its turn. The Agent judges whether the picture is still the newest.
    private static async Task AHandStepIsForThePictureSeenWhenTheButtonWasPressedAsync()
    {
        using var rig = new Rig();
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));
        await PressPrimaryAsync(rig.Stage);
        await rig.Stage.PollOnceAsync();
        var seenSerial = rig.Stage.CurrentPictureSerial;
        Check.Equal(0, seenSerial);

        // A reading is on its way (the Agent's answer is held), and the Agent has drawn a picture for a newer position.
        var gate = new TaskCompletionSource();
        rig.Agent.StateGate = gate.Task;
        rig.Agent.Serial = 5;
        rig.Agent.FrameNumber++;
        var reading = rig.Stage.PollOnceAsync();
        await WaitForAsync(() => rig.Agent.StateGateReached, "the reading waits for the Agent's answer");

        // The person presses; the press waits for the reading to end.
        var step = rig.Stage.StepAsync(nameof(LiveHandStepDirection.Left));
        Check.Equal(0, rig.Agent.Steps.Count);
        gate.SetResult();
        await reading;
        await step;

        Check.Equal(1, rig.Agent.Steps.Count);
        Check.Equal(5, rig.Agent.SerialAtLastStep);
        Check.Equal(seenSerial, rig.Agent.Steps[0]["seenSerial"]!.GetValue<int>());
        Check.Equal(0, rig.Agent.UnexpectedOperations.Count);
    }

    private static async Task AnAnswerThatBreaksTheAgreementClosesTheDisplayAsync()
    {
        using var rig = new Rig();
        var bound = new Bound(rig.Stage);
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));
        await PressPrimaryAsync(rig.Stage);
        await rig.Stage.PollOnceAsync();
        Check.True(rig.Stage.HasPicture, "a picture before the break");

        rig.Agent.GarbageNextState = true;
        await rig.Stage.PollOnceAsync();
        Check.False(rig.Stage.HasPicture, "the display is closed");
        Check.Equal(WpdLiveStageText.AlertDistrustedAgreement, rig.Stage.AlertText);
        Check.False(rig.Stage.PositionStep.Allowed, "no hand step");
        Check.Equal(LiveCompositeStatus.AgentNotTrusted, rig.Stage.PositionStep.DisabledReason);
        Check.False(rig.Stage.CanUsePrimaryAction, "nothing can be started");
        Check.Equal(WpdLiveStageText.ReasonDistrusted, rig.Stage.PrimaryActionDisabledReason);

        // Nothing of the Agent stays: no status, and the band and the level lines are gone as the window shows them.
        Check.True(rig.Stage.Status is null, "no status after the break");
        Check.False(bound.Controls.IsJoinedViewActive, "the controls show no joined video");
        Check.True(bound.Controls.BandRows.Count == 0 && bound.Controls.JoinedLevelRows.Count == 0, "no band and no level lines");

        // One stop was sent, for an Agent a press had reached; no start and no hand step came after the break.
        Check.Equal(1, rig.Agent.Presses.Count(press => press == "StopLive"));
        Check.Equal(1, rig.Agent.Presses.Count(press => press == "StartLive"));
        Check.Equal(0, rig.Agent.Steps.Count);
    }

    // The loop of readings (the one the window runs) keeps reading while the Agent is trusted, and not after: not once the Agent
    // is not trusted, and not once the stage is closed. A wait that does not end is the Agent's answer being late.
    private static async Task TheLoopReadsAgainAndStopsWhenTheAgentIsNotTrustedOrTheStageClosesAsync()
    {
        var delay = new HeldDelay();
        using var rig = new Rig(runLoop: true, delay: delay.WaitAsync);
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));
        await WaitForAsync(() => delay.Waiting == 1, "the loop waits between two readings");
        var statesRead = rig.Agent.CountOf("state");
        Check.True(statesRead >= 2, "the loop read the state again after the first reading: " + statesRead);

        // Each end of a wait is one more reading.
        delay.Release();
        await WaitForAsync(() => delay.Waiting == 1 && rig.Agent.CountOf("state") > statesRead, "one more reading");
        Check.Equal(0, rig.Agent.PressCount);

        // An answer that breaks the agreement ends the loop: no reading after it, whatever the wait does.
        rig.Agent.GarbageNextState = true;
        delay.Release();
        await WaitForAsync(() => rig.Stage.AlertText == WpdLiveStageText.AlertDistrustedAgreement, "the answer that breaks the agreement was read");
        // A reading taken through the stage's own lock ends only after the loop has left its turn, so what the loop does next
        // (wait again, or end) has been decided when it returns: a loop that went on would be waiting.
        await rig.Stage.PollOnceAsync();
        var operations = rig.Agent.OperationTotal;
        delay.Release();
        await rig.Stage.PollOnceAsync();
        Check.Equal(operations, rig.Agent.OperationTotal);
        Check.Equal(0, delay.Waiting);

        // The close ends the loop of another stage as well, and no reading comes after the close.
        var delay2 = new HeldDelay();
        using var rig2 = new Rig(runLoop: true, delay: delay2.WaitAsync);
        await rig2.Stage.InitializeAsync();
        rig2.Stage.ApplyAvailability(Availability(true));
        await WaitForAsync(() => delay2.Waiting == 1, "the loop of the second stage waits");
        var result = await rig2.Stage.ShutdownAsync();
        Check.True(result.Completed, "the close is confirmed");

        // The close cancels the wait itself: no wait is left, and letting go of any wait reads nothing.
        Check.Equal(0, delay2.Waiting);
        var closed = rig2.Agent.OperationTotal;
        delay2.Release();
        Check.Equal(closed, rig2.Agent.OperationTotal);
        Check.Equal(0, delay2.Waiting);
        Check.True(rig2.Launcher.Launches[0].Process.Disposed, "the handle is released");
    }

    private static async Task ClosingStopsTheLiveViewAndNeverKillsAPressedAgentAsync()
    {
        using var rig = new Rig();
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));
        await PressPrimaryAsync(rig.Stage);
        await rig.Stage.PollOnceAsync();
        var process = rig.Launcher.Launches[0].Process;

        var result = await rig.Stage.ShutdownAsync();
        Check.True(result.Completed, "the close is confirmed");
        Check.Equal(0, process.TerminateCalls);
        Check.True(process.Disposed, "the handle is released");
        Check.False(rig.Agent.Live, "the live view was stopped before the close");
        Check.False(rig.Stage.HasPicture, "no picture after the close");
        Check.False(rig.Stage.PositionStep.Allowed, "no hand step after the close");

        // An idle Agent (nothing was pressed) is ended by the close.
        using var idle = new Rig();
        await idle.Stage.InitializeAsync();
        var idleResult = await idle.Stage.ShutdownAsync();
        Check.True(idleResult.Completed, "the idle close is confirmed");
        Check.Equal(1, idle.Launcher.Launches[0].Process.TerminateCalls);
        Check.Equal(0, idle.Agent.PressCount);
    }

    // ---- the view switch: the joined video, or each camera's own picture --------------------------------------

    private static async Task<Rig> LiveRigAsync()
    {
        var rig = new Rig();
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));
        await PressPrimaryAsync(rig.Stage);
        await rig.Stage.PollOnceAsync();
        Check.True(rig.Stage.HasPicture, "the joined picture is on the screen");
        return rig;
    }

    private static async Task TheJoinedVideoIsShownFirstAndTheCamerasOnlyWhenAPersonPicksThemAsync()
    {
        using var rig = await LiveRigAsync();
        Check.Equal(WpdCompositeViewMode.Joined, rig.Stage.SelectedViewMode);
        Check.True(rig.Stage.ViewModeOptions.Select(option => (option.Mode, option.Text)).SequenceEqual(
            [(WpdCompositeViewMode.Joined, "つないだ映像"), (WpdCompositeViewMode.PerCamera, "カメラごと")]), "two choices, the joined video first");
        Check.Equal(0, rig.Agent.CountOf("frame"));
        Check.True(rig.Agent.CountOf("compositeFrame") >= 1, "the joined picture was asked for");

        // Picking sends nothing at all: no press, no step, no operation.
        var operations = rig.Agent.OperationTotal;
        var presses = rig.Agent.PressCount;
        rig.Stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
        Check.Equal(WpdCompositeViewMode.PerCamera, rig.Stage.SelectedViewMode);
        Check.Equal(operations, rig.Agent.OperationTotal);
        Check.Equal(presses, rig.Agent.PressCount);
        Check.False(rig.Stage.HasPicture, "the joined picture that is no longer shown is dropped");

        // A new stage starts with the default again: the choice is kept nowhere.
        using var other = new Rig();
        Check.Equal(WpdCompositeViewMode.Joined, other.Stage.SelectedViewMode);

        // A value that is not a choice changes nothing.
        rig.Stage.SelectedViewMode = (WpdCompositeViewMode)7;
        Check.Equal(WpdCompositeViewMode.PerCamera, rig.Stage.SelectedViewMode);
        Check.Equal(0, rig.Agent.UnexpectedOperations.Count);
    }

    private static async Task ThePerCameraViewReadsEachCamerasFrameAndNoJoinedPictureAsync()
    {
        using var rig = await LiveRigAsync();
        var composites = rig.Agent.CountOf("compositeFrame");
        rig.Stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
        Check.Equal(2, rig.Stage.Panes.Count);
        Check.True(rig.Stage.Panes.Select(pane => pane.Alias).SequenceEqual(["CAM-A", "CAM-B"]), "one pane for each camera of the hello, in its order");
        await rig.Stage.PollOnceAsync();

        Check.True(rig.Agent.FrameRequests.SequenceEqual(["CAM-A", "CAM-B"]), "each camera's frame, in the hello's order: " + string.Join(",", rig.Agent.FrameRequests));
        Check.Equal(composites, rig.Agent.CountOf("compositeFrame"));
        Check.True(rig.Stage.Panes.All(pane => pane.IsLive && pane.IsImageVisible), "both panes are live with a picture");
        Check.False(rig.Stage.HasPicture, "no joined picture");
        Check.False(rig.Stage.IsBandVisible, "no band in the per-camera view");
        Check.True(rig.Stage.Status is not null && !rig.Stage.IsLevelNotShownVisible, "the level lines are still shown");
        Check.Equal(WpdLiveStageText.Heading, rig.Stage.HeadingText);
        Check.Equal(WpdLiveStageText.PermanentNote, rig.Stage.PermanentNoteText);

        // The frame count did not move: nothing is asked for again.
        await rig.Stage.PollOnceAsync();
        Check.Equal(2, rig.Agent.FrameRequests.Count);

        // Back to the joined video: the joined picture is asked for again, and no frame of a camera.
        rig.Stage.SelectedViewMode = WpdCompositeViewMode.Joined;
        Check.True(rig.Stage.Panes.All(pane => !pane.IsImageVisible), "the pictures of the cameras are dropped");
        await rig.Stage.PollOnceAsync();
        Check.True(rig.Stage.HasPicture, "the joined picture is back");
        Check.Equal(2, rig.Agent.FrameRequests.Count);
        Check.True(rig.Stage.IsBandVisible, "the band is back");
        Check.Equal(WpdCompositeStageText.Heading, rig.Stage.HeadingText);
        Check.Equal(0, rig.Agent.UnexpectedOperations.Count);
    }

    private static async Task HandStepsAreOffWhileThePerCameraViewIsShownAsync()
    {
        using var rig = await LiveRigAsync();
        Check.True(rig.Stage.PositionStep.Allowed, "the hand steps can be pressed with the joined picture");

        rig.Stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
        await rig.Stage.PollOnceAsync();
        Check.False(rig.Stage.PositionStep.Allowed, "no hand step in the per-camera view");
        Check.Equal(WpdCompositeStageText.StepOffPerCameraView, rig.Stage.PositionStep.DisabledReason);
        Check.False(rig.Stage.StepCommand.CanExecute("Left"), "the command cannot run");
        foreach (var name in new[] { "Left", "Right", "Up", "Down", "RotateCcw", "RotateCw" })
        {
            await rig.Stage.StepAsync(name);
        }

        Check.Equal(0, rig.Agent.Steps.Count);

        // The start and stop of the live view are still the person's to press in this view.
        Check.True(rig.Stage.CanUsePrimaryAction, "the live view can still be stopped from this view");

        // Back in the joined view with its picture on the screen, the hand steps can be pressed again.
        rig.Stage.SelectedViewMode = WpdCompositeViewMode.Joined;
        Check.False(rig.Stage.PositionStep.Allowed, "no picture yet");
        await rig.Stage.PollOnceAsync();
        Check.True(rig.Stage.PositionStep.Allowed, "the hand steps can be pressed again: " + rig.Stage.PositionStep.DisabledReason);
        await rig.Stage.StepAsync("Left");
        Check.Equal(1, rig.Agent.Steps.Count);
    }

    private static async Task APerCameraFrameThatBreaksTheAgreementClosesTheDisplayAsync()
    {
        using var rig = await LiveRigAsync();
        var bound = new Bound(rig.Stage);
        rig.Stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
        rig.Agent.FrameWidthLie = true;
        await rig.Stage.PollOnceAsync();

        Check.Equal(WpdLiveStageText.AlertDistrustedFrame, rig.Stage.AlertText);
        Check.True(rig.Stage.Panes.All(pane => pane.State == WpdLivePaneState.Closed && !pane.IsImageVisible), "the panes are closed with no picture");
        Check.True(rig.Stage.Status is null && rig.Stage.Table is null, "nothing of the Agent is kept");
        Check.False(rig.Stage.CanUsePrimaryAction, "nothing can be pressed");
        Check.Equal(1, rig.Agent.Presses.Count(press => press == "StopLive"));
        Check.Equal(0, rig.Agent.Steps.Count);
        var operations = rig.Agent.OperationTotal;
        await rig.Stage.PollOnceAsync();
        Check.Equal(operations, rig.Agent.OperationTotal);
        Check.True(bound.Controls.BandRows.Count == 0 && bound.Controls.JoinedLevelRows.Count == 0, "no band and no level lines");
    }

    // In the cameras view each pane holds the camera program's words too (the failure sentence of a camera). When an answer does
    // not come, contact is lost or the Agent is not trusted, none of those words stays in any pane, and no picture.
    private static async Task NoWordOfTheAgentStaysInThePanesWhenAnAnswerDoesNotComeAsync()
    {
        const string failureSentence = "試験のカメラの失敗の文";
        var scenarios = new (string What, WpdLivePaneState PaneState, bool Recovers, Func<Rig, Task> Arrange)[]
        {
            (
                "one answer that did not come",
                WpdLivePaneState.NoAgent,
                true,
                async rig =>
                {
                    rig.Agent.ThrowOnState = true;
                    await rig.Stage.PollOnceAsync();
                }),
            (
                "answers that stopped coming",
                WpdLivePaneState.NoAgent,
                false,
                async rig =>
                {
                    rig.Agent.ThrowOnState = true;
                    for (var attempt = 0; attempt < Rig.FailureLimit; attempt++)
                    {
                        await rig.Stage.PollOnceAsync();
                    }
                }),
            (
                "an answer that breaks the agreement",
                WpdLivePaneState.Closed,
                false,
                async rig =>
                {
                    rig.Agent.GarbageNextState = true;
                    await rig.Stage.PollOnceAsync();
                }),
        };

        foreach (var scenario in scenarios)
        {
            using var rig = await LiveRigAsync();

            // The first camera has failed, with the Agent's sentence for it; the second one is live.
            rig.Agent.MutatePayload = payload =>
            {
                var camera = payload["cameras"]![0]!;
                camera["state"] = "failed";
                camera["failureText"] = failureSentence;
                camera["frameAgeMs"] = 3000;
            };
            rig.Stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            await rig.Stage.PollOnceAsync();
            var failedPane = rig.Stage.Panes[0];
            var livePane = rig.Stage.Panes[1];
            Check.True(failedPane.DetailText == failureSentence && failedPane.IsDetailVisible, $"{scenario.What}: the Agent's sentence for the failed camera is shown while it is read");
            Check.True(livePane.IsLive && livePane.IsImageVisible, $"{scenario.What}: the other camera is live with a picture");

            await scenario.Arrange(rig);
            foreach (var pane in rig.Stage.Panes)
            {
                Check.Equal(scenario.PaneState, pane.State);
                Check.Equal(string.Empty, pane.DetailText);
                Check.False(pane.IsDetailVisible, $"{scenario.What}: no detail in {pane.Alias}");
                Check.False(pane.IsImageVisible, $"{scenario.What}: no picture in {pane.Alias}");
                Check.False(pane.IsLive, $"{scenario.What}: {pane.Alias} is not live");
            }

            Check.False(rig.Stage.AlertText.Contains(failureSentence, StringComparison.Ordinal), $"{scenario.What}: the alert holds no word of the camera program's failure sentence");

            if (scenario.Recovers)
            {
                // The next state that is read brings the panes back, from that state.
                rig.Agent.ThrowOnState = false;
                await rig.Stage.PollOnceAsync();
                Check.True(rig.Stage.Panes[0].DetailText == failureSentence, "the failed camera's sentence is the new state's");
                Check.True(rig.Stage.Panes[1].IsLive && rig.Stage.Panes[1].IsImageVisible, "the live camera is back with a picture");
            }
        }
    }

    private static async Task ThePerCameraViewNeverSwitchesByItselfAsync()
    {
        using var rig = new Rig();
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));
        rig.Agent.MutatePayload = payload =>
        {
            // The joined video cannot be drawn.
            payload["composite"]!["status"] = "unavailable";
            payload["composite"]!["frameNumber"] = 0;
        };
        await PressPrimaryAsync(rig.Stage);
        for (var attempt = 0; attempt < 4; attempt++)
        {
            await rig.Stage.PollOnceAsync();
            Check.Equal(WpdCompositeViewMode.Joined, rig.Stage.SelectedViewMode);
        }

        Check.False(rig.Stage.HasPicture, "no joined picture when the Agent cannot draw one");
        Check.Equal(0, rig.Agent.CountOf("frame"));
        Check.Equal(0, rig.Agent.CountOf("compositeFrame"));

        // The Agent ending changes nothing either.
        rig.Launcher.Launches[0].Process.Exit(3);
        await rig.Stage.PollOnceAsync();
        Check.Equal(WpdCompositeViewMode.Joined, rig.Stage.SelectedViewMode);
        Check.Equal(0, rig.Agent.CountOf("frame"));
    }

    // The Agent's standard error lines reach the technical information through the stage 2 life. The line that tells which
    // table of live view values the Agent drew with (the source and an eight-character label) is kept as it was written, so a
    // person can compare it with the label of the other program; a long identifier on the same path is still removed.
    private const string MapLine = "live_view_map=measured live_view_map_id=0a1b2c3d";

    private static async Task TheTechnicalDetailShowsTheV2AgentLinesAsync()
    {
        using var rig = new Rig();
        Check.Equal(string.Empty, rig.Stage.DiagnosticText);

        rig.Diagnostics.Append(MapLine);
        rig.Diagnostics.Append("check=0123456789abcdef0123456789abcdef");
        await rig.Stage.InitializeAsync();

        var text = rig.Stage.DiagnosticText;
        Check.True(text.Contains(MapLine, StringComparison.Ordinal), "the line with the label of the live view values is kept: " + text);
        Check.True(text.Contains("[redacted-identifier]", StringComparison.Ordinal), "a long identifier is still removed: " + text);
        Check.False(text.Contains("0123456789abcdef", StringComparison.Ordinal), "the long identifier itself is not kept");
        Check.Equal(rig.House.DiagnosticText, text);
    }

    // One camera fails during the live view and the Agent closes both. Until a stop is pressed (the acknowledgement) the Agent allows
    // no start, and no camera runs: the one button must then offer the stop, in step with the Agent's sentence that says to press stop.
    // Once the Agent has cleared the failure the button reads resume, can be pressed, and the press is a start. Without this a person
    // would have no button that works and would have to open the app again.
    private static async Task AFailureThatClosedBothCamerasCanBeClearedAndTheLiveViewStartedAgainAsync()
    {
        using var rig = new Rig();
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));
        await PressPrimaryAsync(rig.Stage);
        await rig.Stage.PollOnceAsync();
        Check.True(rig.Stage.HasPicture, "the live view runs");

        // One camera fails and the Agent closes both.
        rig.Agent.Live = false;
        rig.Agent.ClosedAfterFailure = true;
        await rig.Stage.PollOnceAsync();
        Check.False(rig.Stage.HasPicture, "no picture of a live view that ended");
        Check.Equal(WpdLiveStageText.StopLiveButton, rig.Stage.PrimaryActionText);
        Check.True(rig.Stage.CanUsePrimaryAction, "the button can be pressed: " + rig.Stage.PrimaryActionDisabledReason);
        Check.Equal(FakeV2Agent.AcknowledgeReason, rig.Stage.PrimaryActionDisabledReason);
        Check.True(rig.Stage.IsPrimaryActionReasonVisible, "the Agent's sentence that says to press stop is shown beside the button");
        Check.False(rig.Stage.PositionStep.Allowed, "no hand step without a picture");

        // The press is the stop, the acknowledgement. Then the button reads resume and can be pressed.
        await PressPrimaryAsync(rig.Stage);
        Check.Equal(2, rig.Agent.Presses.Count);
        Check.Equal("StopLive", rig.Agent.Presses[^1]);
        Check.False(rig.Agent.ClosedAfterFailure, "the Agent cleared the failure");
        Check.Equal(WpdLiveStageText.ResumeLiveButton, rig.Stage.PrimaryActionText);
        Check.True(rig.Stage.CanUsePrimaryAction, "the resume can be pressed: " + rig.Stage.PrimaryActionDisabledReason);
        Check.Equal(string.Empty, rig.Stage.PrimaryActionDisabledReason);

        await PressPrimaryAsync(rig.Stage);
        Check.Equal(3, rig.Agent.Presses.Count);
        Check.Equal("StartLive", rig.Agent.Presses[^1]);
        Check.True(rig.Agent.Live, "the live view started again without opening the app again");
        Check.Equal(0, rig.Agent.UnexpectedOperations.Count);
    }

    // A press ID is used once. A person's press whose answer never came is not sent again by the screen, and every new press
    // (a start, a stop, a hand step) carries an ID the Agent has not seen.
    private static async Task APressIsNeverSentAgainWithTheSameIdAsync()
    {
        using var rig = new Rig();
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));

        rig.Agent.DropNextPressAnswer = true;
        await PressPrimaryAsync(rig.Stage);
        Check.True(rig.Stage.StatusText.StartsWith(WpdLiveStageText.PressNotAnswered, StringComparison.Ordinal), "the press had no answer: " + rig.Stage.StatusText);
        await rig.Stage.PollOnceAsync();
        await rig.Stage.PollOnceAsync();
        Check.Equal(1, rig.Agent.PressIds.Count);
        Check.Equal(1, rig.Agent.Presses.Count);

        // The person presses again, once for each press: every one carries a new ID.
        await PressStepAsync(rig.Stage, nameof(LiveHandStepDirection.Left));
        await PressStepAsync(rig.Stage, nameof(LiveHandStepDirection.Left));
        await PressPrimaryAsync(rig.Stage);
        Check.Equal(4, rig.Agent.PressIds.Count);
        Check.Equal(4, rig.Agent.PressIds.Distinct(StringComparer.Ordinal).Count());
        Check.True(
            rig.Agent.PressIds.All(id => id.Length == 32 && id.All(character => character is >= '0' and <= '9' or >= 'a' and <= 'f') && id.Any(character => character != '0')),
            "every ID is 32 lower-case hex digits and not all zero");
        Check.Equal(0, rig.Agent.UnexpectedOperations.Count);
    }

    // A stop whose answer never came may have worked. When the next stop is then not allowed, the screen does not say the stop
    // failed: it says the first may have worked, and reads the state again, which decides.
    private static async Task AStopThatGotNoAnswerThenNotAllowedReadsTheStateAsync()
    {
        using var rig = new Rig();
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));
        await PressPrimaryAsync(rig.Stage);
        await rig.Stage.PollOnceAsync();
        Check.Equal(WpdLiveStageText.StopLiveButton, rig.Stage.PrimaryActionText);

        // The stop reaches the Agent, but its answer does not come back.
        rig.Agent.DropNextPressAnswer = true;
        await PressPrimaryAsync(rig.Stage);
        Check.False(rig.Agent.Live, "the stop was carried out");
        Check.True(rig.Stage.StatusText.StartsWith(WpdLiveStageText.PressNotAnswered, StringComparison.Ordinal), "no answer: " + rig.Stage.StatusText);

        // The screen is shown live again (the Agent says so), the next stop is not allowed: the first may have worked.
        rig.Agent.Live = true;
        await rig.Stage.PollOnceAsync();
        Check.Equal(WpdLiveStageText.StopLiveButton, rig.Stage.PrimaryActionText);
        var statesBefore = rig.Agent.CountOf("state");
        rig.Agent.RefuseNextPressWith = WpdCameraAgentProtocolV2.RefusalCodes.PressNotAllowed;
        await PressPrimaryAsync(rig.Stage);
        Check.True(rig.Stage.StatusText.StartsWith(WpdCompositeStageText.StopMayHaveWorked, StringComparison.Ordinal), "read as maybe worked: " + rig.Stage.StatusText);
        Check.False(rig.Stage.StatusText.Contains(WpdLiveStageText.PressRefused, StringComparison.Ordinal), "not read as a plain refusal");
        Check.True(rig.Agent.CountOf("state") > statesBefore, "the state was read again");

        // The same refusal when no stop went unanswered is a plain refusal.
        await PressPrimaryAsync(rig.Stage);
        Check.False(rig.Agent.Live, "a stop that was answered");
        rig.Agent.Live = true;
        await rig.Stage.PollOnceAsync();
        rig.Agent.RefuseNextPressWith = WpdCameraAgentProtocolV2.RefusalCodes.PressNotAllowed;
        await PressPrimaryAsync(rig.Stage);
        Check.True(rig.Stage.StatusText.StartsWith(WpdLiveStageText.PressRefused, StringComparison.Ordinal), "a plain refusal: " + rig.Stage.StatusText);
    }

    // The Agent can take only so many presses. A start the Agent refuses for that reason says to reopen the app, in the screen's
    // own words; any other refusal keeps the plain words.
    private static async Task AFullPressTableOnStartLiveAsksToReopenTheAppAsync()
    {
        using var rig = new Rig();
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));

        rig.Agent.RefuseNextPressWith = WpdCameraAgentProtocolV2.RefusalCodes.PressIdTableFull;
        await PressPrimaryAsync(rig.Stage);
        Check.True(rig.Stage.StatusText.StartsWith(WpdCompositeStageText.PressTableFull, StringComparison.Ordinal), "reopen the app: " + rig.Stage.StatusText);
        Check.False(rig.Agent.Live, "nothing started");
        Check.Equal(0, rig.Agent.Presses.Count);

        rig.Agent.RefuseNextPressWith = WpdCameraAgentProtocolV2.RefusalCodes.PressNotAllowed;
        await PressPrimaryAsync(rig.Stage);
        Check.True(rig.Stage.StatusText.StartsWith(WpdLiveStageText.PressRefused, StringComparison.Ordinal), "another refusal keeps the plain words: " + rig.Stage.StatusText);
        Check.False(rig.Stage.StatusText.Contains(WpdCompositeStageText.PressTableFull, StringComparison.Ordinal), "the words are not shown for another refusal");
    }

    // A new Agent is a new client: the picture and the serial of the old one are dropped, and no press ID of the old one is sent again.
    private static async Task ANewAgentDropsThePictureTheSerialAndTheOldPressIdsAsync()
    {
        using var rig = new Rig();
        await rig.Stage.InitializeAsync();
        rig.Stage.ApplyAvailability(Availability(true));
        await PressPrimaryAsync(rig.Stage);
        await rig.Stage.PollOnceAsync();
        await PressStepAsync(rig.Stage, nameof(LiveHandStepDirection.Left));
        await rig.Stage.PollOnceAsync();
        Check.True(rig.Stage.HasPicture && rig.Stage.CurrentPictureSerial >= 0, "a picture with a serial of the first Agent");
        var oldIds = rig.Agents[0].PressIds.ToArray();
        Check.Equal(2, oldIds.Length);

        rig.Launcher.Launches[0].Process.Exit(7);
        await rig.Stage.PollOnceAsync();
        Check.False(rig.Stage.HasPicture, "no picture of an Agent that ended");
        Check.Equal(-1, rig.Stage.CurrentPictureSerial);

        // The new Agent starts with nothing: no picture or serial of the old one, and the one press that is sent has a new ID.
        await PressPrimaryAsync(rig.Stage);
        Check.Equal(2, rig.Agents.Count);
        Check.Equal(-1, rig.Stage.CurrentPictureSerial);
        Check.Equal(0, rig.Agents[1].PressIds.Count);
        rig.Stage.ApplyAvailability(Availability(true));
        await PressPrimaryAsync(rig.Stage);
        Check.Equal(1, rig.Agents[1].PressIds.Count);
        Check.False(oldIds.Contains(rig.Agents[1].PressIds[0], StringComparer.Ordinal), "an ID of the old Agent is not sent again");
        Check.Equal(0, rig.Agents[1].Steps.Count);
    }

    // The scripted client stands in for the pipe's client. It must not be a way to hand the screen a state of the shapes the codec
    // never lets through (the cameras, the level lines or the movable cameras are not the hello's, or the presses are not the three):
    // such a state is refused by the codec, and so by the scripted client unless a test says it wants it. The refusal is an exception of
    // a type the screen does not catch, and every refusal is counted, so a script that forgot to say so is not read as a lost contact.
    private static void TheScriptedClientHandsOverNoStateOfTheShapesTheCodecRefuses()
    {
        using var rig = new ScriptedRig();
        var client = rig.Client;
        var readable = new[]
        {
            client.GoodState, client.LiveState, client.FailedState,
            client.LiveState with { Level = ChangedLevel(client.LiveState, "試験の水準器の文") },
        };
        foreach (var state in readable)
        {
            Check.False(client.CodecWouldRefuse(state), "a state read by the codec is handed over");
        }

        // The same change in the Agent's own JSON (no level lines) is refused by the real codec.
        var json = Sample("state-live.response.json");
        json["payload"]!["level"] = new JsonArray();
        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(json.ToJsonString(), json["requestId"]!.GetValue<string>(), client.RegisteredAliases));

        // And the scripted client does not hand it over.
        var unreadable = client.LiveState with { Level = [] };
        Check.True(client.CodecWouldRefuse(unreadable), "a state with no level lines is one the codec refuses");
        client.StateAt = _ => unreadable;
        Check.Throws<ScriptedStateRefusedException>(() => _ = client.GetStateAsync());
        Check.False(client.AllowStatesTheCodecRefuses, "nothing allowed it");
        Check.Equal(0, client.StateCalls);
        Check.Equal(1, client.RefusedHandOvers);
        rig.ExpectedRefusedHandOvers = 1;

        // A test that wants the screen's own handling of such a state says so by name, and only then is it handed over.
        client.SayAStateTheCodecRefuses(unreadable);
        Check.True(client.AllowStatesTheCodecRefuses, "allowed by name");
        Check.True(client.GetStateAsync().Result.Value is not null, "handed over once it was asked for by name");
    }

    private static string WindowSource() =>
        File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "sources", "MainWindow.xaml.cs"));

    // The product's public window creates the real stage 3 lifetime and its capture screen.
    private static void TheProductWindowBuildsTheCaptureStageOnTheRealV3AgentLife()
    {
        var window = WindowSource();
        var publicAt = window.IndexOf("public MainWindow(", StringComparison.Ordinal);
        var internalAt = window.IndexOf("internal MainWindow(string syntheticTestRoot)", StringComparison.Ordinal);
        Check.True(publicAt > 0 && internalAt > publicAt, "the public constructor was found");
        var publicConstructor = window[publicAt..internalAt];

        Check.Equal(1, Count(window, "public MainWindow("));
        Check.Equal(1, Count(publicConstructor, ": this("));
        Check.Equal(1, Count(window, "new WpdCaptureStageViewModel("));
        Check.Equal(1, Count(window, "new WpdCameraAgentLifecycleV3("));
        Check.True(
            publicConstructor.Contains("new WpdCaptureStageViewModel(new WpdCameraAgentLifecycleV3(AppContext.BaseDirectory, wpdCameraAgentExecutablePath))", StringComparison.Ordinal),
            "the public constructor makes the capture stage and the stage 3 life from the supplied Agent path");
        Check.False(Regex.IsMatch(window, @"new\s+WpdCameraAgentLifecycle(?:V2)?\s*\("), "the window constructs only the stage 3 life");
        Check.True(window.Contains("captureStage.StartsRealAgent != (syntheticTestRoot is null)", StringComparison.Ordinal),
            "the production path requires a real lifecycle and the isolated path requires a fake one");

        // Nothing chooses the stage: no argument, no environment value, no setting, no registry.
        foreach (var word in new[] { "GetEnvironmentVariable", "Environment.GetCommandLineArgs", "Registry", "Settings.Default", "ConfigurationManager" })
        {
            Check.False(window.Contains(word, StringComparison.Ordinal), $"the window must not read '{word}' to choose a stage");
        }
    }

    // The WPD route's window makes no shell for the SDK Agent (it would look for a WPD camera map the route does not have).
    private static void TheProductWpdWindowMakesNoSdkAgentLife()
    {
        var window = WindowSource();
        Check.True(
            Regex.IsMatch(window, @"captureStage is null && _wpdAgentHost is null && compositeStage is null &&\s*syntheticTestRoot is null\)"),
            "the SDK Agent life is made only when there is no WPD stage or test root");
        Check.Equal(1, Count(window, "new DualCameraAgentLifecycle("));
    }

    // The window ends the Agent (it is asked to stop and waited for) before the exclusive lease is let go: the lease is the only
    // thing that keeps a second window from opening a camera while the first Agent still runs.
    private static void ClosingTheProductWindowEndsTheAgentBeforeTheLease()
    {
        var window = WindowSource();

        // The lease is let go in three places, and each is named: the constructor's failure path, the SDK Agent's own close steps
        // (there is none on the WPD route) and the end of the closing.
        // The release at the end of the closing is one of the closing's clean-up steps (#465): the step holds nothing else, and the
        // closing is marked complete right after it.
        Check.Equal(3, Count(window, "_sessionLease?.Dispose()"));
        Check.Equal(1, Regex.Matches(window, @"_liveViewFramePump\.Dispose\(\);\s*_sessionLease\?\.Dispose\(\);\s*throw;").Count);
        Check.Equal(1, Regex.Matches(window, @"ReleaseExclusiveLease: \(\) => _sessionLease\?\.Dispose\(\),").Count);
        var finalRelease = Regex.Matches(window, @"_sessionLease\?\.Dispose\(\);\s*return Task\.CompletedTask;\s*\}\);\s*_shutdownComplete = true;");
        Check.Equal(1, finalRelease.Count);

        // In the closing itself, the window waits for the Agent to end (and goes no further when it is not confirmed) before the
        // lease at the end of the closing.
        var closingAt = window.IndexOf("private async void OnClosing(", StringComparison.Ordinal);
        var closingEnd = window.IndexOf("private async Task<bool> ShutdownWpdLiveStageAsync(", StringComparison.Ordinal);
        Check.True(closingAt > 0 && closingEnd > closingAt, "the closing was found");
        var closing = window[closingAt..closingEnd];
        var guard = Regex.Matches(closing, @"if \(!await ShutdownWpdLiveStageAsync\(\)\)\s*\{\s*return;\s*\}");
        Check.Equal(1, guard.Count);
        Check.Equal(1, Count(window, "await ShutdownWpdLiveStageAsync()"));
        var finalAt = closingAt + Regex.Match(closing, @"_sessionLease\?\.Dispose\(\);\s*return Task\.CompletedTask;\s*\}\);\s*_shutdownComplete = true;").Index;
        Check.True(closingAt + guard[0].Index < finalAt, "the Agent is ended before the lease at the end of the closing is let go");
        Check.Equal(finalRelease[0].Index, finalAt);
        Check.True(
            Regex.IsMatch(window, @"await _viewModel\.WpdCompositeStage!\.ShutdownAsync\(\)"),
            "the joined stage's own shutdown, which stops the live view and waits for the Agent, is the one the window waits for");
        Check.True(
            Regex.IsMatch(window, @"_viewModel\.WpdCaptureStage is \{ \} captureStage\s*\? await captureStage\.ShutdownAsync\(\)"),
            "the window waits for capture-aware shutdown before completing its close");
    }

    /// <summary>
    /// A joined video stage on a fake Agent life, for the guard contract of the window's constructor. The caller disposes the second
    /// part when it is done.
    /// </summary>
    internal static (WpdCompositeStageViewModel Stage, IDisposable Cleanup) NewStageOnAFakeLife()
    {
        var rig = new Rig();
        return (rig.Stage, rig);
    }

    // A window on a test root never starts a real Agent: the stage on the life that does is refused there.
    private static async Task ATestRootRefusesTheRealV2AgentLifeAsync()
    {
        var folder = Path.Combine(Path.GetTempPath(), "A0-WpdCompositeRealLife-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(folder);
        WpdCameraAgentLifecycleV2? realLife = null;
        try
        {
            var agentPath = Path.Combine(folder, AgentFileName);
            File.WriteAllBytes(agentPath, [0x4d, 0x5a]);
            realLife = new WpdCameraAgentLifecycleV2(folder, agentPath);
            Check.True(realLife.StartsRealAgent, "the life made with the app's own constructor starts the real Agent");
            var realStage = new WpdCompositeStageViewModel(realLife);
            Check.True(realStage.StartsRealAgent, "the stage on it says so");
            Check.Throws<ArgumentException>(() => _ = new MainWindow(Path.Combine(folder, "root"), realStage));

            using var rig = new Rig();
            Check.False(rig.House.StartsRealAgent, "a life on a launcher a test supplies does not start the real Agent");
            Check.False(rig.Stage.StartsRealAgent, "nor does its stage");
        }
        finally
        {
            if (realLife is not null)
            {
                await realLife.DisposeAsync();
            }

            Directory.Delete(folder, recursive: true);
        }
    }

    private static void SourcesKeepToTheirPlaces()
    {
        var stage = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "sources", "WpdCompositeStageViewModel.cs"));

        // The state becomes a status in one place, by the mapping that does not throw, with the hello the Agent's own client holds.
        Check.Equal(1, Count(stage, "LiveCompositeStatusFromWpdV2.TryToStatus("));
        Check.Equal(0, Count(stage, "LiveCompositeStatusFromWpdV2.ToStatus("));
        Check.Equal(0, Count(stage, ".HelloAsync("));
        Check.Equal(2, Count(stage, "client.AcceptedHello"));

        // The screen speaks the stage 2 agreement only: no client of the other one, no codec, no lifetime.
        Check.False(Regex.IsMatch(stage, @"\bWpdCameraAgentClient\b|\bIWpdCameraAgentClient\b|WpdCameraAgentProtocolCodec|WpdCameraAgentProtocolV2(?!\.RefusalCodes\.)|WpdCameraAgentLifetimeV2|\bWpdCameraAgentClientV2\b"),
            "the stage names no other client and no codec");

        // It writes nothing: no file, no registry, no environment, no process, no argument.
        foreach (var word in new[]
                 {
                     "File.", "FileStream", "StreamWriter", "BinaryWriter", ".Save(", "Directory.", "Registry", "Environment.",
                     "Process.", "GetCommandLineArgs", "DllImport", "LibraryImport", "GetEnvironmentVariable",
                 })
        {
            Check.False(stage.Contains(word, StringComparison.Ordinal), $"the stage must not contain '{word}': the joined video is shown, never written");
        }

        // Every call that reaches the Agent from a press is awaited inside a try (a check of a hand step throws where the call is made).
        Check.True(Regex.IsMatch(stage, @"try\s*\{\s*var reply = await client\.StepPositionAsync\("), "the hand step is awaited inside a try");
        Check.True(Regex.IsMatch(stage, @"try\s*\{\s*var reply = await client\.PressAsync\("), "the press is awaited inside a try");
        Check.Equal(1, Count(stage, "client.StepPositionAsync("));
        Check.Equal(2, Count(stage, "client.PressAsync("));
        Check.Equal(1, Count(stage, "_client.PressAsync("));
        Check.Equal(1, Count(stage, "client.GetCompositeFrameAsync("));
        Check.Equal(1, Count(stage, "client.GetStateAsync("));

        // Each camera's own frame is asked for in one place, inside a try, and the joined picture and the camera's picture are never both asked for.
        Check.Equal(1, Count(stage, "client.GetFrameAsync("));
        Check.True(Regex.IsMatch(stage, @"try\s*\{\s*reply = await client\.GetFrameAsync\("), "the camera's frame is awaited inside a try");
        Check.True(Regex.IsMatch(stage, @"try\s*\{\s*reply = await client\.GetCompositeFrameAsync\("), "the joined picture is awaited inside a try");
        Check.False(stage.Contains("_unreadable", StringComparison.Ordinal), "a state that cannot be read has no flag of its own: it is the not-trusted path");

        // The screen takes the stage 2 constant for "no frame yet" and the other refusals it reads, and no constant of the stage 1 agreement.
        Check.Equal(WpdCameraAgentProtocolV2.RefusalCodes.FrameUnavailable, WpdCameraAgentProtocol.RefusalCodes.FrameUnavailable);
        Check.Equal(0, Count(stage, "WpdCameraAgentProtocol.RefusalCodes"));
        Check.Equal(1, Count(stage, "WpdCameraAgentProtocolV2.RefusalCodes.FrameUnavailable"));

        // The view is kept nowhere: the stage holds it in a field and nothing reads or writes a setting.
        Check.Equal(0, Count(stage, "Settings"));
    }

    // ---- helpers --------------------------------------------------------------------------------

    private static int Count(string text, string value)
    {
        var count = 0;
        var index = 0;
        while ((index = text.IndexOf(value, index, StringComparison.Ordinal)) >= 0)
        {
            count++;
            index += value.Length;
        }

        return count;
    }

    private static OperatorActionAvailability Availability(bool liveView)
    {
        var block = OperatorActionDecision.Block("撮影の準備を確認しています");
        return new OperatorActionAvailability
        {
            Capture = block,
            LiveView = liveView ? OperatorActionDecision.Permit() : OperatorActionDecision.Block("撮影の同意がまだです"),
            Export = block,
            Restitch = block,
            PrepareNewCapture = block,
            OpenMaintenance = block,
            AutoAdjust = OperatorIntegrationSlots.AutoAdjust(),
            PositionStep = OperatorIntegrationSlots.PositionStep(),
            Recalibrate = OperatorIntegrationSlots.Recalibrate(),
        };
    }

    private static Task PressPrimaryAsync(WpdCompositeStageViewModel stage) =>
        ((AsyncRelayCommand)stage.PrimaryActionCommand).ExecuteAsync(null);

    private static Task PressStepAsync(WpdCompositeStageViewModel stage, string direction) => stage.StepAsync(direction);

    private static JsonNode Sample(string name) =>
        JsonNode.Parse(File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v2", name)))!;

    private static MainWindow NewWindow(string root, Rig rig) =>
        new(root, rig.Stage)
        {
            Left = -10000,
            Top = -10000,
            ShowActivated = false,
            ShowInTaskbar = false,
        };

    // The lines of a list are made by its template, so they are in the visual tree and not in the logical one.
    private static IEnumerable<T> VisualDescendants<T>(DependencyObject root)
        where T : DependencyObject
    {
        for (var index = 0; index < VisualTreeHelper.GetChildrenCount(root); index++)
        {
            var child = VisualTreeHelper.GetChild(root, index);
            if (child is T match)
            {
                yield return match;
            }

            foreach (var inner in VisualDescendants<T>(child))
            {
                yield return inner;
            }
        }
    }

    private static void RenderCanvas(MainWindow window, string path)
    {
        window.UpdateLayout();
        var canvas = (Grid)window.FindName("RootCanvas");
        var width = (int)canvas.ActualWidth;
        var height = (int)canvas.ActualHeight;
        var bitmap = new RenderTargetBitmap(width, height, 96, 96, PixelFormats.Pbgra32);
        bitmap.Render(canvas);
        var encoder = new PngBitmapEncoder();
        encoder.Frames.Add(BitmapFrame.Create(bitmap));
        using var stream = File.Create(path);
        encoder.Save(stream);
        Console.WriteLine($"saved {width}x{height} {Path.GetFileName(path)}");
    }

    private static async Task WaitForAsync(Func<bool> condition, string description)
    {
        var deadline = DateTime.UtcNow + TimeSpan.FromSeconds(20);
        while (!condition())
        {
            if (DateTime.UtcNow > deadline)
            {
                throw new TimeoutException($"Timed out waiting for: {description}");
            }

            // Lets the dispatcher run the window's own start-up work.
            await Task.Delay(25);
        }
    }

    // ---- fakes ---------------------------------------------------------------------------------------

    private sealed class FakeProcess(int id) : IWpdAgentProcess
    {
        private bool _exited;
        private int? _exitCode;

        public int Id { get; } = id;

        public bool HasExited => _exited;

        public int? ExitCode => _exited ? _exitCode : null;

        public int TerminateCalls { get; private set; }

        public bool Disposed { get; private set; }

        public void Exit(int code)
        {
            _exited = true;
            _exitCode = code;
        }

        public bool TryTerminate(TimeSpan wait)
        {
            TerminateCalls++;
            Exit(-1);
            return true;
        }

        public void Dispose() => Disposed = true;
    }

    private sealed record LaunchRecord(string ExecutablePath, IReadOnlyList<string> Arguments, FakeProcess Process);

    private sealed class FakeLauncher : IWpdAgentProcessLauncher
    {
        private int _nextProcessId = 9000;

        public List<LaunchRecord> Launches { get; } = [];

        public IWpdAgentProcess Start(string executablePath, IReadOnlyList<string> arguments)
        {
            var process = new FakeProcess(_nextProcessId++);
            Launches.Add(new LaunchRecord(executablePath, arguments.ToArray(), process));
            return process;
        }
    }

    /// <summary>
    /// An Agent that exists only as the other end of the pipe. It answers with the sample envelopes of the agreement (the
    /// requests' IDs and the presses' fields are echoed as the agreement says), so the real client and codec read it. A picture
    /// is a synthetic one, made here. It records everything it was asked.
    /// </summary>
    private sealed class FakeV2Agent : IHardwareCameraAgentTransport
    {
        private bool _everLive;

        public bool Live { get; set; }

        public int StepCount { get; private set; }

        public int Serial { get; set; }

        /// <summary>The position serial the Agent held when the newest hand step arrived (before it moved).</summary>
        public int SerialAtLastStep { get; private set; } = -1;

        public int FrameNumber { get; set; } = 12;

        public bool RefuseHandSteps { get; set; }

        /// <summary>The Agent's reason when it does not allow a hand step (a sentence of the test: the Agent's words are the Agent's).</summary>
        public const string StepRefusalReason = "いまは位置を動かせません（試験の文）";

        public bool SayStageOne { get; set; }

        public bool GarbageNextState { get; set; }

        public bool HandNoticeOnNextState { get; set; }

        private readonly object _operationsLock = new();
        private TaskCompletionSource? _gateReached;

        /// <summary>Every operation that reached the Agent, in order. Read through <see cref="CountOf"/> while a loop may be running.</summary>
        public List<string> Operations { get; } = [];

        public int OperationTotal
        {
            get
            {
                lock (_operationsLock)
                {
                    return Operations.Count;
                }
            }
        }

        public int CountOf(string operation)
        {
            lock (_operationsLock)
            {
                return Operations.Count(item => item == operation);
            }
        }

        /// <summary>When set, the answer to the next states waits for this task (the reading is late).</summary>
        public Task? StateGate { get; set; }

        public bool StateGateReached => _gateReached?.Task.IsCompleted ?? false;

        /// <summary>The transport breaks (the pipe went away) for every state while true.</summary>
        public bool ThrowOnState { get; set; }

        /// <summary>The width a camera's frame declares is not the width of its picture while true.</summary>
        public bool FrameWidthLie { get; set; }

        /// <summary>Changes the payload of every state before it is sent (a test shapes what the Agent says).</summary>
        public Action<JsonNode>? MutatePayload { get; set; }

        public List<string> FrameRequests { get; } = [];

        public List<string> Presses { get; } = [];

        /// <summary>The ID of every press and hand step that reached the Agent, in order.</summary>
        public List<string> PressIds { get; } = [];

        /// <summary>
        /// One camera failed and the Agent closed both: the failed camera stays on its list until a stop is pressed (the stop is the
        /// acknowledgement), no camera runs, and the Agent allows a stop but not a start. A start sent now is not allowed and is recorded.
        /// </summary>
        public bool ClosedAfterFailure { get; set; }

        /// <summary>The sentence the Agent gives for the start it does not allow after a failure.</summary>
        public const string AcknowledgeReason = "前の失敗の表示が残っています。停止を押して消してから、もう一度開始してください";

        /// <summary>The Agent refuses the next press with this code (the press is not carried out). Cleared after one press.</summary>
        public string? RefuseNextPressWith { get; set; }

        /// <summary>The next press is carried out but its answer never comes (the pipe breaks). Cleared after one press.</summary>
        public bool DropNextPressAnswer { get; set; }

        public List<JsonNode> Steps { get; } = [];

        public List<string> UnexpectedOperations { get; } = [];

        public int PressCount => Presses.Count + Steps.Count;

        public async Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default)
        {
            var request = JsonNode.Parse(requestJson)!;
            var requestId = request["requestId"]!.GetValue<string>();
            var operation = request["operation"]!.GetValue<string>();
            lock (_operationsLock)
            {
                Operations.Add(operation);
            }

            if (operation == "state")
            {
                if (ThrowOnState)
                {
                    throw new IOException("The pipe went away (a test).");
                }

                if (StateGate is { } gate)
                {
                    StateGate = null;
                    _gateReached = new TaskCompletionSource();
                    _gateReached.SetResult();
                    await gate.ConfigureAwait(false);
                }
            }

            return operation switch
            {
                "hello" => Hello(requestId),
                "state" => State(requestId),
                "press" => Press(requestId, request["payload"]!),
                "compositeFrame" => CompositeFrame(requestId),
                "frame" => Frame(requestId, request["payload"]!),
                _ => Unexpected(operation),
            };
        }

        private string Unexpected(string operation)
        {
            UnexpectedOperations.Add(operation);
            throw new InvalidOperationException("The screen sent an operation it must not send: " + operation);
        }

        private string Hello(string requestId)
        {
            if (SayStageOne)
            {
                var v1 = Sample("v1-codec-refuses-v2-hello.response.json");
                v1["requestId"] = requestId;
                return v1.ToJsonString();
            }

            var node = Sample("hello.response.json");
            node["requestId"] = requestId;
            return node.ToJsonString();
        }

        private string State(string requestId)
        {
            if (GarbageNextState)
            {
                GarbageNextState = false;
                return "not json";
            }

            if (ClosedAfterFailure)
            {
                var closed = Sample("state-failed.response.json");
                closed["requestId"] = requestId;
                var closedPayload = closed["payload"]!;
                closedPayload["cameras"]![1] = Sample("state-idle.response.json")["payload"]!["cameras"]![1]!.DeepClone();
                closedPayload["presses"]![0]!["reason"] = AcknowledgeReason;
                MutatePayload?.Invoke(closedPayload);
                return closed.ToJsonString();
            }

            var name = !Live
                ? (_everLive ? "state-idle.response.json" : "state-initial.response.json")
                : HandNoticeOnNextState
                    ? "state-live-hand-refused.response.json"
                    : StepCount > 0 ? "state-live-stepped.response.json" : "state-live.response.json";
            HandNoticeOnNextState = false;
            var node = Sample(name);
            node["requestId"] = requestId;
            if (Live)
            {
                var payload = node["payload"]!;
                payload["composite"]!["frameNumber"] = FrameNumber;
                payload["placement"]!["source"] = StepCount > 0 ? "manual" : "fixed-condition";
                payload["placement"]!["serial"] = Serial;
                if (RefuseHandSteps)
                {
                    var step = payload["presses"]!.AsArray().Single(press => press!["press"]!.GetValue<string>() == "StepPosition")!;
                    step["allowed"] = false;
                    step["reason"] = StepRefusalReason;
                }
            }

            MutatePayload?.Invoke(node["payload"]!);
            return node.ToJsonString();
        }

        private string Frame(string requestId, JsonNode payload)
        {
            var alias = payload["cameraAlias"]!.GetValue<string>();
            lock (_operationsLock)
            {
                FrameRequests.Add(alias);
            }

            if (!Live)
            {
                var none = Sample("frame-unavailable.response.json");
                none["requestId"] = requestId;
                return none.ToJsonString();
            }

            var jpeg = SyntheticPicture.MakeCamera(alias, out var width, out var height);
            var node = Sample("frame.response.json");
            node["requestId"] = requestId;
            var answer = node["payload"]!;
            answer["cameraAlias"] = alias;
            answer["frameNumber"] = alias == "CAM-A" ? 12 : 11;
            answer["width"] = FrameWidthLie ? width + 8 : width;
            answer["height"] = height;
            answer["frameBytes"] = jpeg.Length;
            answer["frameBase64"] = Convert.ToBase64String(jpeg);
            return node.ToJsonString();
        }

        private string Press(string requestId, JsonNode payload)
        {
            var press = payload["press"]!.GetValue<string>();
            var pressId = payload["pressId"]!.GetValue<string>();
            PressIds.Add(pressId);
            if (RefuseNextPressWith is { } code)
            {
                RefuseNextPressWith = null;
                var refusal = Sample("refuse-step-not-allowed.response.json");
                refusal["requestId"] = requestId;
                refusal["resultCode"] = code;
                refusal["payload"]!["detail"] = WpdCameraAgentProtocolV2.RefusalDetails[code];
                return refusal.ToJsonString();
            }

            JsonNode node;
            switch (press)
            {
                case "StartLive":
                    if (ClosedAfterFailure)
                    {
                        UnexpectedOperations.Add("StartLive while the failure is not acknowledged");
                        throw new InvalidOperationException("The screen sent a start the Agent does not allow.");
                    }

                    Live = true;
                    _everLive = true;
                    Presses.Add(press);
                    node = Sample("press-start.response.json");
                    break;
                case "StopLive":
                    Live = false;
                    ClosedAfterFailure = false;
                    Presses.Add(press);
                    node = Sample("press-stop.response.json");
                    break;
                case "StepPosition":
                    SerialAtLastStep = Serial;
                    StepCount++;
                    Serial = StepCount;
                    FrameNumber++;
                    Steps.Add(payload.DeepClone());
                    node = Sample("press-step.response.json");
                    foreach (var field in new[] { "cameraAlias", "direction", "size", "seenSerial" })
                    {
                        node["payload"]![field] = payload[field]!.DeepClone();
                    }

                    break;
                default:
                    UnexpectedOperations.Add(press);
                    throw new InvalidOperationException("The screen sent a press it must not send: " + press);
            }

            node["requestId"] = requestId;
            node["payload"]!["pressId"] = pressId;
            if (DropNextPressAnswer)
            {
                DropNextPressAnswer = false;
                throw new IOException("The pipe went away after the press was taken (a test).");
            }

            return node.ToJsonString();
        }

        private string CompositeFrame(string requestId)
        {
            if (!Live)
            {
                var none = Sample("composite-frame-unavailable.response.json");
                none["requestId"] = requestId;
                return none.ToJsonString();
            }

            return SyntheticPicture.CompositeJson(requestId, FrameNumber, Serial, StepCount);
        }
    }

    /// <summary>A picture that is made here: two panels with a grid, the right one shifted a little for every hand step. Nothing of a real scene.</summary>
    internal static class SyntheticPicture
    {
        /// <summary>The Agent's answer for the joined picture, as the sample writes it, with a picture made here.</summary>
        public static string CompositeJson(string requestId, int frameNumber, int placementSerial, int steps)
        {
            var jpeg = Make(steps, out var width, out var height);
            var node = Sample("composite-frame.response.json");
            node["requestId"] = requestId;
            var payload = node["payload"]!;
            payload["frameNumber"] = frameNumber;
            payload["placementSerial"] = placementSerial;
            payload["width"] = width;
            payload["height"] = height;
            payload["frameBytes"] = jpeg.Length;
            payload["frameBase64"] = Convert.ToBase64String(jpeg);
            return node.ToJsonString();
        }

        /// <summary>One camera's own picture: one panel of one colour (blue for the first camera, orange for the others) with a grid and a small square.</summary>
        public static byte[] MakeCamera(string alias, out int width, out int height)
        {
            width = 320;
            height = 212;
            var first = alias == "CAM-A";
            var pixels = new byte[width * height * 3];
            for (var y = 0; y < height; y++)
            {
                for (var x = 0; x < width; x++)
                {
                    var blue = first ? (byte)(120 + (x * 100 / width)) : (byte)40;
                    var green = (byte)((first ? 70 : 110) + (y * 60 / height));
                    var red = first ? (byte)40 : (byte)(200 + (x * 50 / width));
                    if (x % 40 == 0 || y % 40 == 0)
                    {
                        blue = (byte)(blue / 2);
                        green = (byte)(green / 2);
                        red = (byte)(red / 2);
                    }

                    if (x >= 60 && x < 76 && y >= 80 && y < 96)
                    {
                        blue = green = red = 245;
                    }

                    var offset = ((y * width) + x) * 3;
                    pixels[offset] = blue;
                    pixels[offset + 1] = green;
                    pixels[offset + 2] = red;
                }
            }

            var bitmap = BitmapSource.Create(width, height, 96, 96, PixelFormats.Bgr24, null, pixels, width * 3);
            var encoder = new JpegBitmapEncoder { QualityLevel = 85 };
            encoder.Frames.Add(BitmapFrame.Create(bitmap));
            using var stream = new MemoryStream();
            encoder.Save(stream);
            return stream.ToArray();
        }

        public static byte[] Make(int steps, out int width, out int height)
        {
            width = 640;
            height = 212;
            var shift = Math.Min(steps, 20) * 6;
            var pixels = new byte[width * height * 3];
            for (var y = 0; y < height; y++)
            {
                for (var x = 0; x < width; x++)
                {
                    var rightStart = 300 + shift;
                    byte blue;
                    byte green;
                    byte red;
                    if (x < rightStart)
                    {
                        // The left panel: blue shades that grow to the right.
                        blue = (byte)(120 + (x * 100 / 360));
                        green = (byte)(70 + (y * 60 / height));
                        red = 40;
                    }
                    else
                    {
                        // The right panel: orange shades that grow downwards.
                        blue = 40;
                        green = (byte)(110 + (y * 60 / height));
                        red = (byte)(200 + ((x - rightStart) * 50 / 340));
                    }

                    if (x >= rightStart && x < 360)
                    {
                        // The overlap of the two panels: an even mix.
                        blue = 120;
                        green = 120;
                        red = 120;
                    }

                    if (x % 40 == 0 || y % 40 == 0)
                    {
                        blue = (byte)(blue / 2);
                        green = (byte)(green / 2);
                        red = (byte)(red / 2);
                    }

                    // A small white square that moves with the right panel.
                    if (x >= rightStart + 40 && x < rightStart + 56 && y >= 80 && y < 96)
                    {
                        blue = green = red = 245;
                    }

                    var offset = ((y * width) + x) * 3;
                    pixels[offset] = blue;
                    pixels[offset + 1] = green;
                    pixels[offset + 2] = red;
                }
            }

            var bitmap = BitmapSource.Create(width, height, 96, 96, PixelFormats.Bgr24, null, pixels, width * 3);
            var encoder = new JpegBitmapEncoder { QualityLevel = 85 };
            encoder.Frames.Add(BitmapFrame.Create(bitmap));
            using var stream = new MemoryStream();
            encoder.Save(stream);
            return stream.ToArray();
        }
    }

    /// <summary>The stage on the real client and codec over the fake Agent, with the process faked at the border.</summary>
    private sealed class Rig : IDisposable
    {
        private readonly string _root = Path.Combine(Path.GetTempPath(), "A0CameraStitcher-wpd-composite", Guid.NewGuid().ToString("N"));

        /// <summary>How many answers in a row may fail before contact counts as lost, for the stages of these contracts.</summary>
        public const int FailureLimit = 3;

        public Rig(bool runLoop = false, Func<TimeSpan, CancellationToken, Task>? delay = null)
        {
            var baseDirectory = Path.Combine(_root, "app");
            Directory.CreateDirectory(baseDirectory);
            var agentPath = Path.Combine(baseDirectory, AgentFileName);
            File.WriteAllBytes(agentPath, [0x4d, 0x5a]);
            Launcher = new FakeLauncher();
            House = new WpdCameraAgentLifecycleV2(
                baseDirectory,
                agentPath,
                Launcher,
                static () => new WpdParentIdentity(4321, 133_000_000_000_000_000),
                WpdCameraAgentLaunch.NewPipeName,
                (pipeName, agentProcessId) =>
                {
                    var agent = new FakeV2Agent();
                    if (NextAgentSaysStageOne)
                    {
                        agent.SayStageOne = true;
                        NextAgentSaysStageOne = false;
                    }

                    Agents.Add(agent);
                    return agent;
                },
                static transport => new WpdCameraAgentClientV2(transport),
                static (_, _) => Task.CompletedTask,
                new WpdAgentLifecycleOptions(),
                Diagnostics);
            Stage = new WpdCompositeStageViewModel(
                House,
                new WpdLiveStageOptions
                {
                    RunPollLoop = runLoop,
                    Delay = delay ?? (static (_, _) => Task.CompletedTask),
                    MaxConsecutiveFailures = FailureLimit,
                });
        }

        public bool NextAgentSaysStageOne { get; set; }

        /// <summary>The log the Agent life keeps the Agent's standard error lines in; a test appends the lines the Agent would write.</summary>
        public WpdAgentDiagnosticLog Diagnostics { get; } = new();

        public FakeLauncher Launcher { get; }

        public WpdCameraAgentLifecycleV2 House { get; }

        public WpdCompositeStageViewModel Stage { get; }

        public List<FakeV2Agent> Agents { get; } = [];

        /// <summary>The Agent of the newest process.</summary>
        public FakeV2Agent Agent => Agents[^1];

        public void Dispose()
        {
            try
            {
                Directory.Delete(_root, recursive: true);
            }
            catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
            {
                // A leftover test folder under the temp directory is harmless.
            }
        }
    }

    /// <summary>A client that says what a script says: the state is read from the samples by the real codec, then changed.</summary>
    private sealed class ScriptedClient : IWpdCameraAgentClientV2
    {
        private readonly WpdV2HelloResult _hello;

        public ScriptedClient()
        {
            var registered = new[] { "CAM-A", "CAM-B" };
            _hello = WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(
                File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v2", "hello.response.json")), "wd-0001").Value!;
            WpdV2StateResult Read(string name) =>
                WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(
                    File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v2", name)),
                    Sample(name)["requestId"]!.GetValue<string>(),
                    registered).Value!;
            GoodState = Read("state-initial.response.json");
            LiveState = Read("state-live.response.json");
            FailedState = Read("state-failed.response.json");
            StateAt = _ => Live ? LiveState : GoodState;
            CompositeFrameAt = () => WpdCameraAgentProtocolV2Codec.DeserializeCompositeFrameResponse(
                SyntheticPicture.CompositeJson("wd-0001", 12, 0, 0), "wd-0001");
        }

        public WpdV2StateResult GoodState { get; }

        public WpdV2StateResult LiveState { get; }

        public WpdV2StateResult FailedState { get; }

        /// <summary>What the scripted Agent says it is doing: the press that reached it set this, though its answer never comes.</summary>
        public bool Live { get; set; }

        public Func<int, WpdV2StateResult> StateAt { get; set; }

        /// <summary>
        /// False (the default): the scripted Agent hands over only a state the real codec would have read, so a script cannot make
        /// the screen meet a state that the pipe's codec refuses before it gets that far. A test that wants the screen's own handling
        /// of such a state alone says so by <see cref="SayAStateTheCodecRefuses"/>.
        /// </summary>
        public bool AllowStatesTheCodecRefuses { get; private set; }

        /// <summary>How many times the script asked to hand over a state the codec refuses, without saying so by name.</summary>
        public int RefusedHandOvers { get; private set; }

        /// <summary>Hands over this state from now on, though the codec of the pipe would refuse it. For the screen's own handling of an unreadable state only.</summary>
        public void SayAStateTheCodecRefuses(WpdV2StateResult state)
        {
            Check.True(CodecWouldRefuse(state), "the state is one the codec reads: say it through StateAt");
            AllowStatesTheCodecRefuses = true;
            StateAt = _ => state;
        }

        /// <summary>The cameras, the level lines and the movable cameras of a state are the hello's cameras, in its order, and there are the three presses: what the codec reads a state against.</summary>
        public bool CodecWouldRefuse(WpdV2StateResult state)
        {
            var aliases = _hello.Cameras;
            return !state.Cameras.Select(camera => camera.Alias).SequenceEqual(aliases, StringComparer.Ordinal) ||
                !state.Level.Select(entry => entry.Alias).SequenceEqual(aliases, StringComparer.Ordinal) ||
                !state.StepCameras.Select(camera => camera.Alias).SequenceEqual(aliases.Skip(1), StringComparer.Ordinal) ||
                state.Presses.Count != WpdCameraAgentProtocolV2.PressNames.Required.Count;
        }

        public Func<WpdCameraAgentReply<WpdV2CompositeFrameResult>> CompositeFrameAt { get; set; }

        public List<string> Presses { get; } = [];

        public List<string> Steps { get; } = [];

        public int CompositeFrameCalls { get; private set; }

        /// <summary>When set, a hand step fails with it instead of waiting for an answer that does not come.</summary>
        public Exception? StepFailure { get; set; }

        public int StateCalls { get; private set; }

        public IReadOnlyList<string> RegisteredAliases => _hello.Cameras;

        public WpdV2HelloResult? AcceptedHello => _hello;

        public bool IsDistrusted => false;

        public bool IsVersionMismatch => false;

        public Task<WpdCameraAgentReply<WpdV2HelloResult>> HelloAsync(CancellationToken cancellationToken = default) =>
            Task.FromResult(WpdCameraAgentReply<WpdV2HelloResult>.Accepted(_hello));

        public Task<WpdCameraAgentReply<WpdV2StateResult>> GetStateAsync(CancellationToken cancellationToken = default)
        {
            var state = StateAt(StateCalls);
            if (!AllowStatesTheCodecRefuses && CodecWouldRefuse(state))
            {
                RefusedHandOvers++;
                throw new ScriptedStateRefusedException();
            }

            StateCalls++;
            return Task.FromResult(WpdCameraAgentReply<WpdV2StateResult>.Accepted(state));
        }

        // A press reaches the scripted Agent and changes what it says, and its answer never comes (the pipe is silent after it).
        public Task<WpdCameraAgentReply<WpdV2PressResult>> PressAsync(WpdV2Press press, CancellationToken cancellationToken = default)
        {
            Presses.Add(press.ToString());
            Live = press == WpdV2Press.StartLive;
            return Task.FromException<WpdCameraAgentReply<WpdV2PressResult>>(new IOException("The answer to a press did not come (a test)."));
        }

        public Task<WpdCameraAgentReply<WpdV2PressResult>> StepPositionAsync(
            string cameraAlias,
            WpdV2StepDirection direction,
            WpdV2StepSize size,
            int seenSerial,
            CancellationToken cancellationToken = default)
        {
            Steps.Add($"{cameraAlias}/{direction}/{size}/{seenSerial}");
            return Task.FromException<WpdCameraAgentReply<WpdV2PressResult>>(StepFailure ?? new IOException("The answer to a step did not come (a test)."));
        }

        public Task<WpdCameraAgentReply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default) =>
            throw new InvalidOperationException("The script asks for no frame.");

        public Task<WpdCameraAgentReply<WpdV2CompositeFrameResult>> GetCompositeFrameAsync(CancellationToken cancellationToken = default)
        {
            CompositeFrameCalls++;
            return Task.FromResult(CompositeFrameAt());
        }
    }

    /// <summary>
    /// A script asked the scripted client for a state that the codec of the pipe refuses. Not an I/O, timeout or operation exception: the
    /// screen takes those for a failed answer and goes on, and a script that forgot to say so would then look like a lost contact.
    /// </summary>
    private sealed class ScriptedStateRefusedException()
        : Exception("The scripted Agent cannot say a state the codec of the pipe refuses.");

    private sealed class ScriptedRig : IDisposable
    {
        /// <summary>How many refusals of the scripted client the test expects (a test of the guard itself expects them).</summary>
        public int ExpectedRefusedHandOvers { get; set; }

        /// <summary>How many answers in a row may fail before contact counts as lost.</summary>
        public const int FailureLimit = 3;

        private readonly string _root = Path.Combine(Path.GetTempPath(), "A0CameraStitcher-wpd-composite", Guid.NewGuid().ToString("N"));

        public ScriptedRig()
        {
            var baseDirectory = Path.Combine(_root, "app");
            Directory.CreateDirectory(baseDirectory);
            var agentPath = Path.Combine(baseDirectory, AgentFileName);
            File.WriteAllBytes(agentPath, [0x4d, 0x5a]);
            Client = new ScriptedClient();
            var house = new WpdCameraAgentLifecycleV2(
                baseDirectory,
                agentPath,
                new FakeLauncher(),
                static () => new WpdParentIdentity(4321, 133_000_000_000_000_000),
                WpdCameraAgentLaunch.NewPipeName,
                static (_, _) => new SilentTransport(),
                _ => Client,
                static (_, _) => Task.CompletedTask,
                new WpdAgentLifecycleOptions());
            Stage = new WpdCompositeStageViewModel(
                house,
                new WpdLiveStageOptions { RunPollLoop = false, Delay = static (_, _) => Task.CompletedTask, MaxConsecutiveFailures = FailureLimit });
        }

        public ScriptedClient Client { get; }

        public WpdCompositeStageViewModel Stage { get; }

        public void Dispose()
        {
            try
            {
                Directory.Delete(_root, recursive: true);
            }
            catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
            {
                // A leftover test folder under the temp directory is harmless.
            }

            // A script that asked for a state the codec refuses without saying so is a mistake of the test, not a scene.
            Check.Equal(ExpectedRefusedHandOvers, Client.RefusedHandOvers);
        }
    }

    /// <summary>The controls of the screen, fed the way the window feeds them, with a record of what they held at every update.</summary>
    private sealed class Bound
    {
        public Bound(WpdCompositeStageViewModel stage)
        {
            Controls = new LiveCompositeControlsViewModel();
            stage.JoinedViewChanged += (_, _) =>
            {
                Controls.ApplyJoined(stage.Status, stage.Table, stage.PositionStep);
                Log.Add(string.Join("|", Controls.JoinedLevelRows.Select(row => row.Text).Concat(Controls.BandRows.Select(row => row.Text))));
            };
        }

        public LiveCompositeControlsViewModel Controls { get; }

        /// <summary>The words of the level lines and the band at each update, oldest first.</summary>
        public List<string> Log { get; } = [];
    }

    /// <summary>A wait between two readings that ends only when the test lets it (or when it is cancelled).</summary>
    private sealed class HeldDelay
    {
        private readonly List<TaskCompletionSource> _waiters = [];

        public int Waiting
        {
            get
            {
                lock (_waiters)
                {
                    return _waiters.Count(waiter => !waiter.Task.IsCompleted);
                }
            }
        }

        public Task WaitAsync(TimeSpan span, CancellationToken token)
        {
            var waiter = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
            lock (_waiters)
            {
                _waiters.Add(waiter);
            }

            token.Register(() => waiter.TrySetCanceled(token));
            return waiter.Task;
        }

        public void Release()
        {
            lock (_waiters)
            {
                foreach (var waiter in _waiters)
                {
                    waiter.TrySetResult();
                }
            }
        }
    }

    private sealed class SilentTransport : IHardwareCameraAgentTransport
    {
        public Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default) =>
            throw new InvalidOperationException("A scripted client does not use its transport.");
    }
}
