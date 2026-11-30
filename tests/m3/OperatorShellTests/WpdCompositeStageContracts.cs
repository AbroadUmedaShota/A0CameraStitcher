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
        await ANewAgentStartsWithAnEmptyScreenAsync();
        await TheAgentsNoticeForAnOldPictureIsShownAsItWasSentAsync();
        await AnAnswerThatBreaksTheAgreementClosesTheDisplayAsync();
        await ClosingStopsTheLiveViewAndNeverKillsAPressedAgentAsync();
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

            // The reach of the title bar does not change.
            OverlayReach.RequireTitleBarAboveEveryOverlay(canvas);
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
    /// (the live view with the joined picture, the band and the level lines) and "-3.png" (after hand steps). The pictures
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

        // A press that is not a direction is not a press.
        var before = rig.Agent.Steps.Count;
        Check.False(rig.Stage.StepCommand.CanExecute("Sideways"), "an unknown direction cannot be pressed");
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

        scripted.Client.StateAt = _ => scripted.Client.GoodState with { Level = [] };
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

        // The state is read again once the Agent sends one that belongs to its hello.
        scripted.Client.StateAt = _ => scripted.Client.GoodState;
        await scripted.Stage.PollOnceAsync();
        Check.True(scripted.Stage.Status is not null, "a good state is read again");
        Check.True(scripted.Stage.PositionStep.DisabledReason != LiveCompositeStatus.AgentNotTrusted, "no longer not trusted");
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

    private static async Task AnAnswerThatBreaksTheAgreementClosesTheDisplayAsync()
    {
        using var rig = new Rig();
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

        // One stop was sent, for an Agent a press had reached; no start and no hand step came after the break.
        Check.Equal(1, rig.Agent.Presses.Count(press => press == "StopLive"));
        Check.Equal(1, rig.Agent.Presses.Count(press => press == "StartLive"));
        Check.Equal(0, rig.Agent.Steps.Count);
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

    private static void SourcesKeepToTheirPlaces()
    {
        var stage = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "sources", "WpdCompositeStageViewModel.cs"));

        // The state becomes a status in one place, by the mapping that does not throw, with the hello the Agent's own client holds.
        Check.Equal(1, Count(stage, "LiveCompositeStatusFromWpdV2.TryToStatus("));
        Check.Equal(0, Count(stage, "LiveCompositeStatusFromWpdV2.ToStatus("));
        Check.Equal(0, Count(stage, ".HelloAsync("));
        Check.Equal(2, Count(stage, "client.AcceptedHello"));

        // The screen speaks the stage 2 agreement only: no client of the other one, no codec, no lifetime.
        Check.False(Regex.IsMatch(stage, @"\bWpdCameraAgentClient\b|\bIWpdCameraAgentClient\b|WpdCameraAgentProtocolCodec|WpdCameraAgentProtocolV2|WpdCameraAgentLifetimeV2|\bWpdCameraAgentClientV2\b"),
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

        public int Serial { get; private set; }

        public int FrameNumber { get; private set; } = 12;

        public bool RefuseHandSteps { get; set; }

        /// <summary>The Agent's reason when it does not allow a hand step (a sentence of the test: the Agent's words are the Agent's).</summary>
        public const string StepRefusalReason = "いまは位置を動かせません（試験の文）";

        public bool SayStageOne { get; set; }

        public bool GarbageNextState { get; set; }

        public bool HandNoticeOnNextState { get; set; }

        public List<string> Operations { get; } = [];

        public List<string> Presses { get; } = [];

        public List<JsonNode> Steps { get; } = [];

        public List<string> UnexpectedOperations { get; } = [];

        public int PressCount => Presses.Count + Steps.Count;

        public Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default)
        {
            var request = JsonNode.Parse(requestJson)!;
            var requestId = request["requestId"]!.GetValue<string>();
            var operation = request["operation"]!.GetValue<string>();
            Operations.Add(operation);
            return Task.FromResult(operation switch
            {
                "hello" => Hello(requestId),
                "state" => State(requestId),
                "press" => Press(requestId, request["payload"]!),
                "compositeFrame" => CompositeFrame(requestId),
                _ => Unexpected(operation),
            });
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

            return node.ToJsonString();
        }

        private string Press(string requestId, JsonNode payload)
        {
            var press = payload["press"]!.GetValue<string>();
            var pressId = payload["pressId"]!.GetValue<string>();
            JsonNode node;
            switch (press)
            {
                case "StartLive":
                    Live = true;
                    _everLive = true;
                    Presses.Add(press);
                    node = Sample("press-start.response.json");
                    break;
                case "StopLive":
                    Live = false;
                    Presses.Add(press);
                    node = Sample("press-stop.response.json");
                    break;
                case "StepPosition":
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

            var jpeg = SyntheticPicture.Make(StepCount, out var width, out var height);
            var node = Sample("composite-frame.response.json");
            node["requestId"] = requestId;
            var payload = node["payload"]!;
            payload["frameNumber"] = FrameNumber;
            payload["placementSerial"] = Serial;
            payload["width"] = width;
            payload["height"] = height;
            payload["frameBytes"] = jpeg.Length;
            payload["frameBase64"] = Convert.ToBase64String(jpeg);
            return node.ToJsonString();
        }
    }

    /// <summary>A picture that is made here: two panels with a grid, the right one shifted a little for every hand step. Nothing of a real scene.</summary>
    internal static class SyntheticPicture
    {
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

        public Rig(bool runLoop = false)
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
                new WpdAgentLifecycleOptions());
            Stage = new WpdCompositeStageViewModel(
                House,
                new WpdLiveStageOptions { RunPollLoop = runLoop, Delay = static (_, _) => Task.CompletedTask });
        }

        public bool NextAgentSaysStageOne { get; set; }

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
            GoodState = WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(
                File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v2", "state-initial.response.json")),
                Sample("state-initial.response.json")["requestId"]!.GetValue<string>(),
                registered).Value!;
            StateAt = _ => GoodState;
        }

        public WpdV2StateResult GoodState { get; }

        public Func<int, WpdV2StateResult> StateAt { get; set; }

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
            StateCalls++;
            return Task.FromResult(WpdCameraAgentReply<WpdV2StateResult>.Accepted(state));
        }

        public Task<WpdCameraAgentReply<WpdV2PressResult>> PressAsync(WpdV2Press press, CancellationToken cancellationToken = default) =>
            throw new InvalidOperationException("The script presses nothing.");

        public Task<WpdCameraAgentReply<WpdV2PressResult>> StepPositionAsync(
            string cameraAlias,
            WpdV2StepDirection direction,
            WpdV2StepSize size,
            int seenSerial,
            CancellationToken cancellationToken = default) =>
            throw new InvalidOperationException("The script presses nothing.");

        public Task<WpdCameraAgentReply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default) =>
            throw new InvalidOperationException("The script asks for no frame.");

        public Task<WpdCameraAgentReply<WpdV2CompositeFrameResult>> GetCompositeFrameAsync(CancellationToken cancellationToken = default) =>
            throw new InvalidOperationException("The script asks for no frame.");
    }

    private sealed class ScriptedRig : IDisposable
    {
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
                new WpdLiveStageOptions { RunPollLoop = false, Delay = static (_, _) => Task.CompletedTask });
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
        }
    }

    private sealed class SilentTransport : IHardwareCameraAgentTransport
    {
        public Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default) =>
            throw new InvalidOperationException("A scripted client does not use its transport.");
    }
}
