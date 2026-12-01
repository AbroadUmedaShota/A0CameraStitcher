using System.IO;
using System.Reflection;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.DualCamera;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>
/// Contracts for the WPD live stage (Issue #351, stage 1): the screen's states and presses against a fake client
/// and a fake Agent life. No real Agent, no pipe and no camera is involved. A pane is built from the Agent's
/// list of cameras, nothing goes live unless a person presses the one button, a frame is checked before it is
/// decoded, and an Agent that breaks the agreement is stopped and closed.
/// </summary>
internal static class WpdLiveStageContracts
{
    private static readonly ImageSource FakeImage = CreateFakeImage();

    private static ImageSource CreateFakeImage()
    {
        var image = BitmapSource.Create(1, 1, 96, 96, PixelFormats.Gray8, null, new byte[] { 0 }, 1);
        image.Freeze();
        return image;
    }

    public static async Task RunAsync()
    {
        await NothingStartsByItselfAsync();
        await PanesFollowTheAgentsListOfCamerasAsync();
        await TheOneButtonStartsStopsAndResumesAsync();
        await TheButtonNeedsTheShellAndTheAgentAsync();
        await AnAgentThatEndedIsReplacedOnlyWhenAPersonAsksAndStartsClosedAsync();
        await AFailedStartIsShownAndNotRetriedAsync();
        await AnAnswerThatBreaksTheAgreementStopsAndClosesAsync();
        await AnAgentThatWasNeverPressedGetsNoStopAsync();
        await AFailureOfATransportTypeFromADistrustedClientIsNotALostContactAsync();
        await AFrameThatFailsACheckIsNeverDecodedAndStopsAndClosesAsync();
        await AnUnforeseenFailureOfTheStartLeavesTheButtonUsableAsync();
        await AnUnforeseenFailureAfterAPressClosesTheDisplayAndOffersAReadingAsync();
        await TheShellDecisionStartsAsBlockedAsync();
        await TheLastPictureIsNotLiveWhileAStopWaitsForItsAnswerAsync();
        await AFailedPictureKeepsTheRunOfFailuresGoingAsync();
        await RepeatedFailuresCloseTheDisplayAndAPersonReadsAgainAsync();
        await AnUnansweredOrRefusedPressIsNotSentAgainAsync();
        await ACameraFailureIsShownBesideTheOneThatIsStillLiveAsync();
        await ShutdownStopsPollingAndReportsAnUnfinishedEndAsync();
        await TextsCarryNoPathOrIdentifierAndTheNamesContainTheLabelsAsync();
        await TheLoopPollsAndStopsWithoutAnyPressAsync();
        JpegHeaderIsReadBeforeAnyDecoder();
        await TheShellGivesTheStageItsAvailabilityAndHidesTheOtherStagesAsync();
        await TheWpdRouteInTheHardwareCompositionOffersLiveOnlyAsync();
        await TheWpdRouteOpensNoCapturePathFromARecordOfAnEarlierCaptureAsync();
        await TheWpdRouteShowsNothingOfAnEarlierCaptureAndNoValueOfTheOtherRoutesAsync();
        await TheWpdRouteSaysSoInPlainWordsWhenTheEarlierRecordsCannotBeReadAsync();
        await TheOtherRoutesKeepTheirOwnWordsAsync();
        SourcesSendNoPressExceptThroughTheOneButtonAndOneStop();
    }

    // ---- the contracts ------------------------------------------------------------------------

    private static async Task NothingStartsByItselfAsync()
    {
        var rig = Rig.Create("CAM-A", "CAM-B");
        Check.Equal(0, rig.Host.EnsureCalls);
        Check.Equal(WpdLiveStagePhase.NotStarted, rig.Stage.Phase);
        Check.False(rig.Stage.CanUsePrimaryAction, "nothing can be pressed before the Agent is up");
        Check.Equal(0, rig.Stage.AutomaticStartCount);
        Check.Equal(0, rig.Stage.AutomaticRetryCount);

        await rig.Stage.InitializeAsync();
        await rig.Stage.InitializeAsync();
        Check.Equal(1, rig.Host.EnsureCalls);
        Check.Equal(WpdLiveStagePhase.Stopped, rig.Stage.Phase);
        Check.Equal("ライブ開始", rig.Stage.PrimaryActionText);
        Check.True(rig.Stage.CanUsePrimaryAction, "a person may start the live view");

        for (var poll = 0; poll < 5; poll++)
        {
            await rig.Stage.PollOnceAsync();
        }

        // Opening the screen, starting the Agent and reading its state send no press and ask for no frame.
        // One read when the Agent started and five more polls: the count is checked so an empty log cannot pass.
        Check.Equal(6, rig.Client.Log.Count);
        Check.True(rig.Client.Log.All(entry => entry == "state"), "only state reads: " + string.Join(",", rig.Client.Log));
        Check.Equal(0, rig.Client.Presses.Count);
        Check.True(rig.Stage.Panes.All(pane => pane.State == WpdLivePaneState.Stopped), "no pane is live or opening");
    }

    private static async Task PanesFollowTheAgentsListOfCamerasAsync()
    {
        foreach (var aliases in new string[][] { ["CAM-A"], ["CAM-A", "CAM-B"], ["CAM-A", "CAM-B", "CAM-C"] })
        {
            var rig = Rig.Create(aliases);
            await rig.Stage.InitializeAsync();
            Check.True(
                rig.Stage.Panes.Select(pane => pane.Alias).SequenceEqual(aliases),
                "one pane for each camera the Agent listed, in its order");
            Check.True(
                aliases.All(alias => rig.Stage.HeadingText.Contains(alias, StringComparison.Ordinal)),
                "the heading names each camera");
        }
    }

    private static async Task TheOneButtonStartsStopsAndResumesAsync()
    {
        var rig = Rig.Create("CAM-A", "CAM-B");
        await rig.Stage.InitializeAsync();

        await PressAsync(rig.Stage);
        Check.True(rig.Client.Presses.SequenceEqual([WpdPress.StartLive]), "one press, StartLive, from the button");
        Check.Equal(WpdLiveStagePhase.StartingLive, rig.Stage.Phase);
        Check.True(rig.Stage.Panes.All(pane => pane.State == WpdLivePaneState.Starting), "the panes say they are opening");
        Check.True(rig.Stage.StatusText.Contains(WpdLiveStageText.StartAccepted, StringComparison.Ordinal), "the press result is shown");
        Check.Equal("ライブ停止", rig.Stage.PrimaryActionText);

        // The Agent reports live with a frame: the panes show it only after the frame arrived and was decoded.
        rig.Client.GoLive();
        await rig.Stage.PollOnceAsync();
        Check.Equal(WpdLiveStagePhase.Live, rig.Stage.Phase);
        Check.True(rig.Stage.Panes.All(pane => pane.IsLive && pane.Image is not null), "both cameras are live with a picture");
        Check.True(rig.Stage.Panes.All(pane => pane.BadgeText == "Live" && pane.StateKey == "live"), "text and frame style say live");
        Check.Equal(2, rig.DecodeCalls);
        Check.True(rig.Client.Log.Count(entry => entry.StartsWith("frame:", StringComparison.Ordinal)) == 2, "one frame for each camera");

        // The same frame number is not decoded again; a new one is.
        await rig.Stage.PollOnceAsync();
        Check.Equal(2, rig.DecodeCalls);
        rig.Client.NextFrame();
        await rig.Stage.PollOnceAsync();
        Check.Equal(4, rig.DecodeCalls);
        Check.True(rig.Client.Presses.Count == 1, "polling never presses");

        await PressAsync(rig.Stage);
        Check.True(rig.Client.Presses.SequenceEqual([WpdPress.StartLive, WpdPress.StopLive]), "the second press is the stop");
        Check.Equal(WpdLiveStagePhase.Stopped, rig.Stage.Phase);
        Check.True(rig.Stage.Panes.All(pane => !pane.IsLive && pane.Image is null && pane.State == WpdLivePaneState.Stopped),
            "a stopped pane keeps no picture");
        Check.Equal("ライブ再開", rig.Stage.PrimaryActionText);
        Check.True(rig.Stage.StatusText.Contains(WpdLiveStageText.StatusStoppedAfterLive, StringComparison.Ordinal), "the stage says how to resume");

        await PressAsync(rig.Stage);
        Check.True(
            rig.Client.Presses.SequenceEqual([WpdPress.StartLive, WpdPress.StopLive, WpdPress.StartLive]),
            "a resume is a StartLive after the stop, pressed by a person");
        Check.Equal(WpdLiveStagePhase.StartingLive, rig.Stage.Phase);
    }

    private static async Task TheButtonNeedsTheShellAndTheAgentAsync()
    {
        var rig = Rig.Create("CAM-A", "CAM-B");
        await rig.Stage.InitializeAsync();

        // The shell says no (for example, the exclusive use was not agreed to): the reason is shown, nothing is sent.
        rig.Stage.ApplyAvailability(OperatorActionDecision.Block("シェルの理由"));
        Check.False(rig.Stage.CanUsePrimaryAction, "the shell's decision blocks the start");
        Check.Equal("シェルの理由", rig.Stage.PrimaryActionDisabledReason);
        Check.True(rig.Stage.IsPrimaryActionReasonVisible, "the reason is on the screen");
        await PressAsync(rig.Stage);
        Check.Equal(0, rig.Client.Presses.Count);
        rig.Stage.ApplyAvailability(OperatorActionDecision.Permit());
        Check.True(rig.Stage.CanUsePrimaryAction, "both allow");

        // The Agent says no: its own sentence is the reason.
        rig.Client.StartDisallowedReason = "Agent の理由";
        await rig.Stage.PollOnceAsync();
        Check.False(rig.Stage.CanUsePrimaryAction, "the Agent's decision blocks the start");
        Check.Equal("Agent の理由", rig.Stage.PrimaryActionDisabledReason);
        await PressAsync(rig.Stage);
        Check.Equal(0, rig.Client.Presses.Count);

        // A stop needs only the Agent: the shell's decision never keeps a live view from being stopped.
        rig.Client.StartDisallowedReason = string.Empty;
        await rig.Stage.PollOnceAsync();
        await PressAsync(rig.Stage);
        rig.Client.GoLive();
        await rig.Stage.PollOnceAsync();
        rig.Stage.ApplyAvailability(OperatorActionDecision.Block("シェルの理由"));
        Check.Equal("ライブ停止", rig.Stage.PrimaryActionText);
        Check.True(rig.Stage.CanUsePrimaryAction, "the stop is offered whatever the shell says");
    }

    private static async Task AnAgentThatEndedIsReplacedOnlyWhenAPersonAsksAndStartsClosedAsync()
    {
        var rig = Rig.Create("CAM-A", "CAM-B");
        await rig.Stage.InitializeAsync();
        await PressAsync(rig.Stage);
        rig.Client.GoLive();
        await rig.Stage.PollOnceAsync();
        var oldPanes = rig.Stage.Panes.ToArray();
        var oldClient = rig.Client;

        // The Agent ends. The screen shows nothing live and says so. Nothing starts again by itself.
        rig.Host.Phase = WpdAgentLifecyclePhase.Exited;
        rig.Host.ExitCode = 6;
        rig.Host.Message = "カメラ用のプログラムが終了しました。映像の表示は止まりました。もう一度始めるには、操作が必要です。";
        await rig.Stage.PollOnceAsync();
        await rig.Stage.PollOnceAsync();
        Check.Equal(WpdLiveStagePhase.AgentExited, rig.Stage.Phase);
        Check.True(rig.Stage.Panes.All(pane => !pane.IsLive && pane.Image is null && pane.State == WpdLivePaneState.NoAgent),
            "no pane is live after the Agent ended");
        Check.Equal(rig.Host.Message, rig.Stage.AlertText);
        Check.Equal("block", rig.Stage.AlertKind);
        Check.Equal(1, rig.Host.EnsureCalls);
        Check.Equal("カメラ用のプログラムを起動する", rig.Stage.PrimaryActionText);
        Check.True(rig.Stage.CanUsePrimaryAction, "a person may start the Agent again");

        // A person asks: a new Agent, a new client and new panes. Nothing is pressed on it.
        await PressAsync(rig.Stage);
        Check.Equal(2, rig.Host.EnsureCalls);
        Check.False(ReferenceEquals(oldClient, rig.Client), "the client is new");
        Check.True(rig.Stage.Panes.All(pane => !oldPanes.Contains(pane)), "the panes are new");
        Check.Equal(WpdLiveStagePhase.Stopped, rig.Stage.Phase);
        Check.Equal(0, rig.Client.Presses.Count);
        Check.Equal(1, rig.Client.Log.Count);
        Check.True(rig.Client.Log.All(entry => entry == "state"), "the new Agent was only asked for its state");
        Check.Equal("ライブ再開", rig.Stage.PrimaryActionText);
        Check.True(rig.Stage.CanUsePrimaryAction, "a person may resume the live view");
    }

    private static async Task AFailedStartIsShownAndNotRetriedAsync()
    {
        var rig = Rig.Create("CAM-A", "CAM-B");
        rig.Host.Phase = WpdAgentLifecyclePhase.NotStarted;
        const string message = "カメラ用のプログラムを起動できませんでした。";
        rig.Host.ScriptedStarts.Enqueue(WpdAgentStartResult.Failed(WpdAgentStartFailure.LaunchFailed, message));
        await rig.Stage.InitializeAsync();
        Check.Equal(WpdLiveStagePhase.AgentUnavailable, rig.Stage.Phase);
        Check.Equal(message, rig.Stage.AlertText);
        Check.Equal(0, rig.Stage.Panes.Count);

        for (var poll = 0; poll < 3; poll++)
        {
            await rig.Stage.PollOnceAsync();
        }

        Check.Equal(1, rig.Host.EnsureCalls);
        Check.Equal("カメラ用のプログラムを起動する", rig.Stage.PrimaryActionText);

        // A person asks for another try: that is one more start, and still nothing live.
        await PressAsync(rig.Stage);
        Check.Equal(2, rig.Host.EnsureCalls);
        Check.Equal(WpdLiveStagePhase.Stopped, rig.Stage.Phase);
        Check.Equal(0, rig.Client.Presses.Count);

        // An Agent that lists no camera cannot be used.
        var empty = Rig.Create();
        await empty.Stage.InitializeAsync();
        Check.Equal(WpdLiveStagePhase.AgentUnavailable, empty.Stage.Phase);
        Check.Equal(WpdLiveStageText.AlertNoCameras, empty.Stage.AlertText);
    }

    private static async Task AnAnswerThatBreaksTheAgreementStopsAndClosesAsync()
    {
        // A state answer that breaks the agreement.
        var rig = Rig.Create("CAM-A", "CAM-B");
        await rig.Stage.InitializeAsync();
        await PressAsync(rig.Stage);
        rig.Client.GoLive();
        await rig.Stage.PollOnceAsync();
        Check.True(rig.Stage.Panes.All(pane => pane.IsLive), "live before the break");

        rig.Client.StateFault = () => new HardwareProtocolViolationException("InvalidPayload", "broken");
        await rig.Stage.PollOnceAsync();
        Check.Equal(WpdLiveStagePhase.Distrusted, rig.Stage.Phase);
        Check.True(rig.Stage.Panes.All(pane => !pane.IsLive && pane.Image is null && pane.State == WpdLivePaneState.Closed),
            "the display is closed");
        Check.Equal(WpdLiveStageText.AlertDistrustedAgreement, rig.Stage.AlertText);
        AssertPanesAreClosedWithoutClaimingAStop(rig.Stage, "a stop that was only sent");
        Check.True(rig.Client.Presses.SequenceEqual([WpdPress.StartLive, WpdPress.StopLive]), "exactly one stop was sent");
        Check.False(rig.Stage.CanUsePrimaryAction, "nothing is offered");
        Check.Equal(WpdLiveStageText.ReasonDistrusted, rig.Stage.PrimaryActionDisabledReason);

        var logLength = rig.Client.Log.Count;
        rig.Client.StateFault = null;
        await rig.Stage.PollOnceAsync();
        await PressAsync(rig.Stage);
        Check.Equal(logLength, rig.Client.Log.Count);

        // A press answer that breaks the agreement: the live view that may have started is stopped, not trusted.
        var pressRig = Rig.Create("CAM-A", "CAM-B");
        await pressRig.Stage.InitializeAsync();
        pressRig.Client.PressFault = press =>
            press == WpdPress.StartLive ? new HardwareProtocolViolationException("InvalidPayload", "broken") : null;
        await PressAsync(pressRig.Stage);
        Check.Equal(WpdLiveStagePhase.Distrusted, pressRig.Stage.Phase);
        Check.True(
            pressRig.Client.Presses.SequenceEqual([WpdPress.StartLive, WpdPress.StopLive]),
            "the start, then one stop, and nothing else");

        // The client's own flag counts too: an answer it refused leaves the Agent distrusted.
        var frameRig = Rig.Create("CAM-A");
        await frameRig.Stage.InitializeAsync();
        await PressAsync(frameRig.Stage);
        frameRig.Client.GoLive();
        frameRig.Client.FrameFault = _ => new HardwareProtocolViolationException("InvalidPayload", "broken");
        await frameRig.Stage.PollOnceAsync();
        Check.Equal(WpdLiveStagePhase.Distrusted, frameRig.Stage.Phase);
        Check.Equal(1, frameRig.Client.Presses.Count(press => press == WpdPress.StopLive));
        Check.Equal(0, frameRig.DecodeCalls);
    }

    private static async Task AFrameThatFailsACheckIsNeverDecodedAndStopsAndClosesAsync()
    {
        // The JPEG names a size far above the limit while the Agent declared a small one.
        var cases = new (string Name, Func<WpdFrameResult> Frame, bool DecodeReturnsNull)[]
        {
            ("a JPEG that names a huge size", () => Frame(16, 16, Jpeg(60000, 60000)), false),
            ("a JPEG whose size differs from the declared size", () => Frame(16, 16, Jpeg(32, 16)), false),
            ("a declared size above the limit", () => Frame(2000, 2000, Jpeg(2000, 2000)), false),
            ("bytes with no size in the header", () => Frame(16, 16, [0xFF, 0xD8, 0xFF, 0xD9]), false),
            ("a frame the decoder cannot read", () => Frame(16, 16, Jpeg(16, 16)), true),
        };
        foreach (var (name, frame, decodeReturnsNull) in cases)
        {
            var rig = Rig.Create("CAM-A", "CAM-B");
            rig.DecodeReturnsNull = decodeReturnsNull;
            await rig.Stage.InitializeAsync();
            await PressAsync(rig.Stage);
            rig.Client.GoLive();
            rig.Client.FrameOverride = _ => frame();
            await rig.Stage.PollOnceAsync();
            Check.Equal(WpdLiveStagePhase.Distrusted, rig.Stage.Phase);
            Check.Equal(WpdLiveStageText.AlertDistrustedFrame, rig.Stage.AlertText);
            Check.True(rig.Stage.Panes.All(pane => !pane.IsLive && pane.Image is null), $"{name}: nothing is shown");
            Check.Equal(decodeReturnsNull ? 1 : 0, rig.DecodeCalls);
            Check.True(rig.Client.Presses.SequenceEqual([WpdPress.StartLive, WpdPress.StopLive]), $"{name}: one stop");
            // The first bad frame ends the polling: the second camera's frame is not even asked for.
            Check.Equal(1, rig.Client.Log.Count(entry => entry.StartsWith("frame:", StringComparison.Ordinal)));
        }
    }

    private static async Task RepeatedFailuresCloseTheDisplayAndAPersonReadsAgainAsync()
    {
        var rig = Rig.Create("CAM-A", "CAM-B");
        await rig.Stage.InitializeAsync();
        await PressAsync(rig.Stage);
        rig.Client.GoLive();
        await rig.Stage.PollOnceAsync();
        Check.True(rig.Stage.Panes.All(pane => pane.IsLive), "live before the failures");

        rig.Client.StateFault = () => new IOException("pipe closed");
        for (var failure = 1; failure < 5; failure++)
        {
            await rig.Stage.PollOnceAsync();
            Check.Equal(WpdLiveStagePhase.Live, rig.Stage.Phase);
            // An answer that did not come is not read as live: the pictures go until the Agent answers again.
            Check.True(rig.Stage.Panes.All(pane => !pane.IsLive && pane.Image is null), "no picture while the Agent is silent");
            Check.True(rig.Stage.StatusText.Contains($"連続 {failure} 回", StringComparison.Ordinal), "the count is shown");
        }

        await rig.Stage.PollOnceAsync();
        Check.Equal(WpdLiveStagePhase.LostContact, rig.Stage.Phase);
        Check.Equal(WpdLiveStageText.AlertLostContact, rig.Stage.AlertText);
        Check.True(rig.Stage.Panes.All(pane => pane.State == WpdLivePaneState.NoAgent), "the display is closed");
        Check.Equal("状態を読み直す", rig.Stage.PrimaryActionText);
        Check.True(rig.Stage.CanUsePrimaryAction, "a person may read again");
        Check.Equal(1, rig.Client.Presses.Count);

        // Polling does not go on by itself, and nothing is pressed.
        var logLength = rig.Client.Log.Count;
        await rig.Stage.PollOnceAsync();
        Check.Equal(logLength, rig.Client.Log.Count);

        // A person asks to read again. The Agent answers: the state is shown as it is, nothing is started.
        rig.Client.StateFault = null;
        await PressAsync(rig.Stage);
        Check.Equal(WpdLiveStagePhase.Live, rig.Stage.Phase);
        Check.True(rig.Client.Presses.SequenceEqual([WpdPress.StartLive]), "reading again presses nothing");
    }

    private static async Task AnUnansweredOrRefusedPressIsNotSentAgainAsync()
    {
        var rig = Rig.Create("CAM-A", "CAM-B");
        await rig.Stage.InitializeAsync();
        rig.Client.PressFault = _ => new TimeoutException();
        await PressAsync(rig.Stage);
        Check.True(rig.Stage.StatusText.Contains(WpdLiveStageText.PressNotAnswered, StringComparison.Ordinal), "the unknown outcome is said");
        for (var poll = 0; poll < 3; poll++)
        {
            await rig.Stage.PollOnceAsync();
        }

        Check.Equal(1, rig.Client.Presses.Count);
        // The press may have started the live view: the button says resume, and the stage reads the state to find out.
        Check.Equal("ライブ再開", rig.Stage.PrimaryActionText);

        var refused = Rig.Create("CAM-A", "CAM-B");
        await refused.Stage.InitializeAsync();
        refused.Client.StartLiveRefused = true;
        await PressAsync(refused.Stage);
        Check.True(refused.Stage.StatusText.Contains(WpdLiveStageText.PressRefused, StringComparison.Ordinal), "the refusal is said");
        Check.Equal(1, refused.Client.Presses.Count);
        Check.Equal(WpdLiveStagePhase.Stopped, refused.Stage.Phase);
    }

    private static async Task ACameraFailureIsShownBesideTheOneThatIsStillLiveAsync()
    {
        var rig = Rig.Create("CAM-A", "CAM-B");
        await rig.Stage.InitializeAsync();
        await PressAsync(rig.Stage);
        rig.Client.GoLive();
        rig.Client.Cameras["CAM-B"].State = WpdCameraState.Failed;
        rig.Client.Cameras["CAM-B"].Failure = "カメラを開けませんでした";
        await rig.Stage.PollOnceAsync();
        var a = rig.Stage.Panes[0];
        var b = rig.Stage.Panes[1];
        Check.True(a.IsLive, "the camera that works is live");
        Check.Equal(WpdLivePaneState.Failed, b.State);
        Check.Equal("failed", b.StateKey);
        Check.Equal("カメラを開けませんでした", b.DetailText);
        Check.True(rig.Stage.AlertText.Contains("CAM-B: カメラを開けませんでした", StringComparison.Ordinal), "the failure is on the screen");
        Check.Equal("caution", rig.Stage.AlertKind);
        Check.Equal("ライブ停止", rig.Stage.PrimaryActionText);

        // Every camera failed and nothing is running: the stage says so and offers to start again.
        rig.Client.Cameras["CAM-A"].State = WpdCameraState.Failed;
        rig.Client.Cameras["CAM-A"].Failure = "映像が止まりました";
        await rig.Stage.PollOnceAsync();
        Check.Equal(WpdLiveStagePhase.CameraFailed, rig.Stage.Phase);
        Check.Equal("ライブ再開", rig.Stage.PrimaryActionText);
    }

    private static async Task ShutdownStopsPollingAndReportsAnUnfinishedEndAsync()
    {
        var rig = Rig.Create("CAM-A", "CAM-B");
        await rig.Stage.InitializeAsync();
        await PressAsync(rig.Stage);
        rig.Client.GoLive();
        await rig.Stage.PollOnceAsync();

        rig.Host.ShutdownResult = new WpdAgentShutdownResult(false, "前の カメラ用のプログラムが止まったことを確認できません。確認できるまで、新しく起動しません。");
        var first = await rig.Stage.ShutdownAsync();
        Check.False(first.Completed, "the Agent was not confirmed stopped");
        Check.Equal(1, rig.Host.ShutdownCalls);
        Check.Equal(rig.Host.ShutdownResult.Message, rig.Stage.AlertText);
        Check.True(rig.Stage.Panes.All(pane => !pane.IsLive && pane.Image is null), "nothing shown as live");
        AssertPanesAreClosedWithoutClaimingAStop(rig.Stage, "a close that was not confirmed");
        Check.True(rig.Stage.Phase != WpdLiveStagePhase.Closed, "the stage is not closed: the window stays open");
        Check.True(rig.Client.Presses.SequenceEqual([WpdPress.StartLive]), "the stage sends no stop of its own; the lifecycle does");

        // Closing again is a new attempt.
        rig.Host.ShutdownResult = new WpdAgentShutdownResult(true, string.Empty);
        var second = await rig.Stage.ShutdownAsync();
        Check.True(second.Completed, "the second attempt finished");
        Check.Equal(2, rig.Host.ShutdownCalls);
        Check.Equal(WpdLiveStagePhase.Closed, rig.Stage.Phase);
        Check.True(
            rig.Stage.Panes.All(pane => pane.State == WpdLivePaneState.Stopped && pane.BadgeText == WpdLiveStageText.StoppedBadge),
            "after the Agent answered that it stopped and closed, the panes may say stopped");
        Check.False(rig.Stage.CanUsePrimaryAction, "nothing can be pressed after the Agent is closed");
        var again = await rig.Stage.ShutdownAsync();
        Check.True(again.Completed, "a closed stage closes again without asking");
        Check.Equal(2, rig.Host.ShutdownCalls);
    }

    private static async Task AnAgentThatWasNeverPressedGetsNoStopAsync()
    {
        // A broken answer from an Agent that nothing was pressed on: the display is closed, and no press is sent at all.
        var rig = Rig.Create("CAM-A", "CAM-B");
        await rig.Stage.InitializeAsync();
        rig.Client.StateFault = () => new HardwareProtocolViolationException("InvalidPayload", "broken");
        await rig.Stage.PollOnceAsync();
        Check.Equal(WpdLiveStagePhase.Distrusted, rig.Stage.Phase);
        Check.Equal(0, rig.Client.Presses.Count);
        Check.True(rig.Stage.Panes.All(pane => pane.State == WpdLivePaneState.Closed), "the display is closed");
        Check.False(rig.Stage.CanUsePrimaryAction, "nothing is offered");
    }

    private static async Task AFailureOfATransportTypeFromADistrustedClientIsNotALostContactAsync()
    {
        // The client broke the agreement and then threw the kind of exception a lost answer throws. It is not counted
        // towards a lost contact: the Agent is distrusted at once.
        var state = Rig.Create("CAM-A", "CAM-B");
        await state.Stage.InitializeAsync();
        await PressAsync(state.Stage);
        state.Client.GoLive();
        await state.Stage.PollOnceAsync();
        state.Client.FaultMarksDistrusted = true;
        state.Client.StateFault = () => new InvalidOperationException("The connection is not usable any more.");
        await state.Stage.PollOnceAsync();
        Check.Equal(WpdLiveStagePhase.Distrusted, state.Stage.Phase);
        Check.Equal(WpdLiveStageText.AlertDistrustedAgreement, state.Stage.AlertText);
        Check.True(state.Client.Presses.SequenceEqual([WpdPress.StartLive, WpdPress.StopLive]), "one stop was sent");

        // The same for a frame.
        var frame = Rig.Create("CAM-A", "CAM-B");
        await frame.Stage.InitializeAsync();
        await PressAsync(frame.Stage);
        frame.Client.GoLive();
        frame.Client.FaultMarksDistrusted = true;
        frame.Client.FrameFault = _ => new InvalidOperationException("The connection is not usable any more.");
        await frame.Stage.PollOnceAsync();
        Check.Equal(WpdLiveStagePhase.Distrusted, frame.Stage.Phase);

        // A plain lost answer from a client that is still trusted is still a lost answer.
        var plain = Rig.Create("CAM-A", "CAM-B");
        await plain.Stage.InitializeAsync();
        plain.Client.StateFault = () => new InvalidOperationException("The pipe is closing.");
        await plain.Stage.PollOnceAsync();
        Check.True(plain.Stage.StatusText.Contains("連続 1 回", StringComparison.Ordinal), "one lost answer is counted");
        Check.True(plain.Stage.Phase != WpdLiveStagePhase.Distrusted, "a lost answer is not a broken agreement");
    }

    private static async Task AnUnforeseenFailureOfTheStartLeavesTheButtonUsableAsync()
    {
        var rig = Rig.Create("CAM-A", "CAM-B");
        rig.Host.StartFault = () => new FormatException("An unforeseen failure.");
        await rig.Stage.InitializeAsync();
        Check.Equal(WpdLiveStagePhase.AgentUnavailable, rig.Stage.Phase);
        Check.Equal(WpdLiveStageText.AlertStartFailed, rig.Stage.AlertText);
        Check.Equal(WpdLiveStageText.RestartAgentButton, rig.Stage.PrimaryActionText);
        Check.True(rig.Stage.CanUsePrimaryAction, "the button is usable again");
        Check.Equal(0, rig.Client.Presses.Count);
        Check.Equal(1, rig.Host.EnsureCalls);

        // A person presses it once more. Nothing started it again by itself.
        rig.Host.StartFault = null;
        await PressAsync(rig.Stage);
        Check.Equal(2, rig.Host.EnsureCalls);
        Check.Equal(WpdLiveStagePhase.Stopped, rig.Stage.Phase);
        Check.Equal(0, rig.Client.Presses.Count);
    }

    private static async Task AnUnforeseenFailureAfterAPressClosesTheDisplayAndOffersAReadingAsync()
    {
        var rig = Rig.Create("CAM-A", "CAM-B");
        await rig.Stage.InitializeAsync();
        rig.Client.StateFault = () => new FormatException("An unforeseen failure.");
        await PressAsync(rig.Stage);
        Check.Equal(WpdLiveStagePhase.LostContact, rig.Stage.Phase);
        Check.Equal(WpdLiveStageText.UnexpectedFailureReadAgain, rig.Stage.AlertText);
        Check.True(rig.Stage.Panes.All(pane => pane.State == WpdLivePaneState.NoAgent && pane.Image is null), "the display is closed");
        Check.Equal(WpdLiveStageText.ReadAgainButton, rig.Stage.PrimaryActionText);
        Check.True(rig.Stage.CanUsePrimaryAction, "a person may read the state again");
        Check.True(rig.Client.Presses.SequenceEqual([WpdPress.StartLive]), "only the one press the person made");

        rig.Client.StateFault = null;
        await PressAsync(rig.Stage);
        Check.Equal(0, rig.Stage.AlertText.Length);
        Check.Equal(WpdLiveStagePhase.StartingLive, rig.Stage.Phase);
        Check.True(rig.Client.Presses.SequenceEqual([WpdPress.StartLive]), "reading again presses nothing");
    }

    private static async Task TheShellDecisionStartsAsBlockedAsync()
    {
        var rig = Rig.Create(["CAM-A", "CAM-B"], runLoop: false, realDecoder: false, shellPermits: false);
        await rig.Stage.InitializeAsync();
        Check.False(rig.Stage.CanUsePrimaryAction, "no start before the shell has spoken");
        Check.Equal(WpdLiveStageText.ReasonAwaitingShell, rig.Stage.PrimaryActionDisabledReason);
        await PressAsync(rig.Stage);
        Check.Equal(0, rig.Client.Presses.Count);
        rig.Stage.ApplyAvailability(OperatorActionDecision.Permit());
        Check.True(rig.Stage.CanUsePrimaryAction, "the shell allows");
    }

    private static async Task TheLastPictureIsNotLiveWhileAStopWaitsForItsAnswerAsync()
    {
        var rig = Rig.Create("CAM-A", "CAM-B");
        await rig.Stage.InitializeAsync();
        await PressAsync(rig.Stage);
        rig.Client.GoLive();
        await rig.Stage.PollOnceAsync();
        Check.True(rig.Stage.Panes.All(pane => pane.IsLive), "live before the stop");

        rig.Client.StopHold = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var stopping = PressAsync(rig.Stage);
        await WaitForAsync(() => rig.Client.StopHoldEntered == 1, "the stop is on its way");
        Check.True(
            rig.Stage.Panes.All(pane => !pane.IsLive && pane.Image is null && pane.State == WpdLivePaneState.Waiting),
            "the last picture is not shown as live while the answer to the stop is awaited");
        rig.Client.StopHold.SetResult();
        await stopping;
        Check.True(rig.Client.Presses.SequenceEqual([WpdPress.StartLive, WpdPress.StopLive]), "one stop");
        Check.True(rig.Stage.Panes.All(pane => pane.State == WpdLivePaneState.Stopped), "stopped after the answer");
    }

    private static async Task AFailedPictureKeepsTheRunOfFailuresGoingAsync()
    {
        var rig = Rig.Create("CAM-A", "CAM-B");
        await rig.Stage.InitializeAsync();
        await PressAsync(rig.Stage);
        rig.Client.GoLive();
        rig.Client.FrameFault = _ => new IOException("The pipe was cut.");

        // The state answers every time but the pictures do not: the run of failures is not cut by the state.
        for (var poll = 1; poll < rig.Options.MaxConsecutiveFailures; poll++)
        {
            await rig.Stage.PollOnceAsync();
            Check.Equal(WpdLiveStagePhase.Live, rig.Stage.Phase);
            Check.True(
                rig.Stage.StatusText.Contains($"連続 {poll} 回", StringComparison.Ordinal),
                $"{poll} failed readings are counted");
        }

        await rig.Stage.PollOnceAsync();
        Check.Equal(WpdLiveStagePhase.LostContact, rig.Stage.Phase);
        Check.Equal(WpdLiveStageText.ReadAgainButton, rig.Stage.PrimaryActionText);

        // A reading whose pictures came through ends the run.
        var steady = Rig.Create("CAM-A", "CAM-B");
        await steady.Stage.InitializeAsync();
        await PressAsync(steady.Stage);
        steady.Client.GoLive();
        steady.Client.FrameFault = _ => new IOException("The pipe was cut.");
        await steady.Stage.PollOnceAsync();
        await steady.Stage.PollOnceAsync();
        Check.True(steady.Stage.StatusText.Contains("連続 2 回", StringComparison.Ordinal), "two failed readings");
        steady.Client.FrameFault = null;
        steady.Client.NextFrame();
        await steady.Stage.PollOnceAsync();
        Check.False(steady.Stage.StatusText.Contains("連続", StringComparison.Ordinal), "the run ended with a reading that came through whole");
    }

    // A display that was only closed says so. It never says the camera stopped, because that was not confirmed.
    private static void AssertPanesAreClosedWithoutClaimingAStop(WpdLiveStageViewModel stage, string situation)
    {
        Check.True(
            stage.Panes.All(pane => !pane.IsLive && pane.Image is null && pane.State == WpdLivePaneState.Closed),
            $"{situation}: the display is closed");
        foreach (var pane in stage.Panes)
        {
            Check.Equal(WpdLiveStageText.ClosedBadge, pane.BadgeText);
            Check.Equal(WpdLiveStageText.ClosedPlaceholder, pane.PlaceholderText);
            Check.True(pane.PlaceholderText.Contains("確かめていません", StringComparison.Ordinal), $"{situation}: the pane says it is not confirmed");
            Check.True(
                !pane.BadgeText.Contains("止まって", StringComparison.Ordinal) &&
                !pane.PlaceholderText.Contains("止まっています", StringComparison.Ordinal) &&
                !pane.AccessibleName.Contains("止まっています", StringComparison.Ordinal),
                $"{situation}: nothing says the camera is stopped");
        }

        Check.True(
            !stage.AlertText.Contains("ライブは止まっています", StringComparison.Ordinal),
            $"{situation}: the alert does not say the live view is stopped");
    }

    private static async Task TextsCarryNoPathOrIdentifierAndTheNamesContainTheLabelsAsync()
    {
        var forbidden = new Regex(@"\\|[A-Za-z]:[\\/]|usb#vid_|[0-9A-Fa-f]{32}|同時|同期", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
        var texts = new List<string>();
        var rig = Rig.Create("CAM-A", "CAM-B");

        void Collect(string step)
        {
            var stage = rig.Stage;
            var own = new[]
            {
                stage.HeadingText, stage.StatusText, stage.AlertText, stage.PrimaryActionText,
                stage.PrimaryActionDisabledReason, stage.PrimaryActionAutomationName, stage.PermanentNoteText,
            };
            texts.AddRange(own);
            Check.True(
                stage.PrimaryActionAutomationName.StartsWith(stage.PrimaryActionText, StringComparison.Ordinal),
                $"{step}: the accessible name of the button starts with its label");
            foreach (var pane in stage.Panes)
            {
                texts.AddRange([pane.BadgeText, pane.PlaceholderText, pane.DetailText, pane.FooterText, pane.AccessibleName]);
                Check.True(pane.AccessibleName.StartsWith(pane.Alias, StringComparison.Ordinal), $"{step}: a pane is named by its camera");
                Check.True(pane.BadgeText.Length > 0, $"{step}: a pane always says its state in words");
            }
        }

        Collect("before the start");
        await rig.Stage.InitializeAsync();
        Collect("started");
        await PressAsync(rig.Stage);
        Collect("starting");
        rig.Client.GoLive();
        await rig.Stage.PollOnceAsync();
        Collect("live");
        rig.Client.Cameras["CAM-B"].State = WpdCameraState.Failed;
        rig.Client.Cameras["CAM-B"].Failure = "映像が止まりました";
        await rig.Stage.PollOnceAsync();
        Collect("one failed");
        await PressAsync(rig.Stage);
        Collect("stopped");
        rig.Host.Phase = WpdAgentLifecyclePhase.Exited;
        rig.Host.Message = "カメラ用のプログラムが終了しました。映像の表示は止まりました。もう一度始めるには、操作が必要です。";
        await rig.Stage.PollOnceAsync();
        Collect("ended");
        await PressAsync(rig.Stage);
        Collect("replaced");
        rig.Client.StateFault = () => new HardwareProtocolViolationException("InvalidPayload", "broken");
        await rig.Stage.PollOnceAsync();
        Collect("distrusted");

        foreach (var constant in typeof(WpdLiveStageText).GetFields()
                     .Where(field => field.IsLiteral && field.FieldType == typeof(string))
                     .Select(field => (string)field.GetRawConstantValue()!))
        {
            texts.Add(constant);
        }

        foreach (var text in texts.Where(text => text.Length > 0))
        {
            Check.False(forbidden.IsMatch(text), $"a text carries a path, an identifier or a banned word: {text}");
        }

        // A sentence for a lost or unconfirmed Agent says what was confirmed (the display) and what was not (the camera).
        Check.True(
            !WpdLiveStageText.AlertAgentGone.Contains("ライブは止まっています", StringComparison.Ordinal) &&
            WpdLiveStageText.AlertAgentGone.Contains("確かめていません", StringComparison.Ordinal),
            "a lost Agent does not claim that the live view stopped");
        foreach (var closed in new[] { WpdLiveStageText.AlertLostContact, WpdLiveStageText.AlertDistrustedAgreement, WpdLiveStageText.AlertDistrustedFrame })
        {
            Check.True(
                closed.Contains("映像の表示を止めて閉じました", StringComparison.Ordinal) &&
                closed.Contains("カメラが止まったかは確かめていません", StringComparison.Ordinal) &&
                !closed.Contains("映像を止めて", StringComparison.Ordinal),
                $"a warning that closed the display does not say the video was stopped: {closed}");
        }

        Check.True(
            WpdLiveStageText.AlertCloseNotConfirmed.Contains("確かめられませんでした", StringComparison.Ordinal) &&
            !WpdLiveStageText.AlertCloseNotConfirmed.Contains("止まっています", StringComparison.Ordinal),
            "a close that was not confirmed says so");

        // Every state the stage can be in names itself in words, so a colour or a line is never the only sign.
        Check.True(texts.Count > 50, "the walk reached many texts");
    }

    private static async Task TheLoopPollsAndStopsWithoutAnyPressAsync()
    {
        var rig = Rig.Create(new[] { "CAM-A", "CAM-B" }, runLoop: true);
        await rig.Stage.InitializeAsync();
        await PressAsync(rig.Stage);
        rig.Client.GoLive();
        // The loop reads on its own until the test has seen what it needs.
        await TestWaits.PollUntilAsync(
            () => rig.Stage.Panes.All(pane => pane.IsLive),
            "the loop shows both cameras as live");
        Check.True(rig.Client.Presses.SequenceEqual([WpdPress.StartLive]), "the loop pressed nothing");

        var result = await rig.Stage.ShutdownAsync();
        Check.True(result.Completed, "the stage closes");
        var logLength = rig.Client.Log.Count;
        await Task.Delay(50);
        Check.Equal(logLength, rig.Client.Log.Count);
    }

    private static void JpegHeaderIsReadBeforeAnyDecoder()
    {
        Check.True(WpdLiveFrameCheck.TryReadJpegSize(Jpeg(640, 480), out var width, out var height), "a plain header is read");
        Check.Equal(640, width);
        Check.Equal(480, height);
        Check.True(WpdLiveFrameCheck.TryReadJpegSize(Jpeg(60000, 60000), out width, out height), "a large size is read, not allocated");
        Check.Equal(60000, width);
        Check.Equal(60000, height);
        Check.True(WpdLiveFrameCheck.TryReadJpegSize(Jpeg(8, 8, fillBytes: 3), out width, out height), "fill bytes before a marker are skipped");
        Check.Equal(8, width);

        Check.False(WpdLiveFrameCheck.TryReadJpegSize([], out _, out _), "empty");
        Check.False(WpdLiveFrameCheck.TryReadJpegSize([0xFF, 0xD8], out _, out _), "only the start marker");
        Check.False(WpdLiveFrameCheck.TryReadJpegSize([0xFF, 0xD8, 0xFF, 0xD9], out _, out _), "the end before any size");
        Check.False(WpdLiveFrameCheck.TryReadJpegSize([0xFF, 0xD8, 0xFF, 0xDA, 0x00, 0x02, 0xFF, 0xD9], out _, out _), "the scan before any size");
        Check.False(WpdLiveFrameCheck.TryReadJpegSize([0x00, 0xD8, 0xFF, 0xC0, 0, 11, 8, 0, 8, 0, 8, 1, 1, 0x11, 0], out _, out _), "no start marker");
        Check.False(WpdLiveFrameCheck.TryReadJpegSize([0xFF, 0xD8, 0xFF, 0xC0, 0x00, 0x0B, 0x08, 0x00, 0x08], out _, out _), "cut inside the size");
        Check.False(WpdLiveFrameCheck.TryReadJpegSize([0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x01, 0xFF, 0xD9], out _, out _), "a segment shorter than its own length field");
        Check.False(WpdLiveFrameCheck.TryReadJpegSize(Jpeg(0, 8), out _, out _), "zero width");
        Check.False(WpdLiveFrameCheck.TryReadJpegSize([0xFF, 0xD8, 0xFF, 0xE0, 0x7F, 0xFF, 0x00], out _, out _), "a segment longer than the data");

        // A second frame header before the scan is refused, whatever size it names: a decoder may take either.
        byte[] StartOfFrame(int w, int h) =>
            [0xFF, 0xC0, 0x00, 0x0B, 0x08, (byte)(h >> 8), (byte)h, (byte)(w >> 8), (byte)w, 0x01, 0x01, 0x11, 0x00];
        byte[] Join(params byte[][] parts) => parts.SelectMany(part => part).ToArray();
        byte[] start = [0xFF, 0xD8];
        byte[] tableThenScan = [0xFF, 0xC4, 0x00, 0x04, 0x00, 0x00, 0xFF, 0xDA, 0x00, 0x02, 0x00];
        byte[] end = [0xFF, 0xD9];
        Check.True(WpdLiveFrameCheck.TryReadJpegSize(Join(start, StartOfFrame(32, 16), tableThenScan), out width, out height), "one frame header, then a table and the scan");
        Check.Equal(32, width);
        Check.Equal(16, height);
        Check.False(WpdLiveFrameCheck.TryReadJpegSize(Join(start, StartOfFrame(32, 16), StartOfFrame(32, 16), end), out width, out height), "two frame headers with the same size");
        Check.Equal(0, width);
        Check.False(WpdLiveFrameCheck.TryReadJpegSize(Join(start, StartOfFrame(32, 16), StartOfFrame(60000, 60000), tableThenScan), out _, out _), "a second frame header that names a large size");
        Check.False(WpdLiveFrameCheck.IsConsistent(Frame(32, 16, Join(start, StartOfFrame(32, 16), StartOfFrame(64, 64), end))), "the stage refuses two frame headers");
        Check.False(WpdLiveFrameCheck.TryReadJpegSize(Join(start, StartOfFrame(32, 16)), out _, out _), "no scan and no end after the frame header");

        Check.True(WpdLiveFrameCheck.IsConsistent(Frame(640, 480, Jpeg(640, 480))), "the declared size is the named size");
        Check.False(WpdLiveFrameCheck.IsConsistent(Frame(640, 480, Jpeg(480, 640))), "swapped sides");
        Check.False(WpdLiveFrameCheck.IsConsistent(Frame(1025, 480, Jpeg(1025, 480))), "above the limit by one");
        Check.True(WpdLiveFrameCheck.IsConsistent(Frame(1024, 1024, Jpeg(1024, 1024))), "at the limit");
        Check.False(WpdLiveFrameCheck.IsConsistent(Frame(0, 480, Jpeg(0, 480))), "a zero side");
    }

    private static async Task TheShellGivesTheStageItsAvailabilityAndHidesTheOtherStagesAsync()
    {
        var root = Path.Combine(Path.GetTempPath(), "A0CameraStitcher-M3-OperatorShellTests", Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try
        {
            // The ordinary shell has no WPD stage and nothing of it reaches the screen.
            var ordinary = new OperatorShellViewModel(new SimulationFoundationService(Path.Combine(root, "ordinary")));
            Check.True(ordinary.WpdLiveStage is null, "no WPD stage without the route");
            Check.False(ordinary.IsWpdLiveStageVisible, "the WPD stage is not shown");
            Check.True(ordinary.IsStandardStageVisible, "the ordinary stage is shown as before");
            Check.True(
                ordinary.CameraAStatus.Contains("機体照合", StringComparison.Ordinal) &&
                ordinary.CameraAStatus.Contains("ライブ表示 OFF", StringComparison.Ordinal),
                "without the WPD stage the camera row is as it was, with its live view flag");
            await ordinary.InitializeWpdLiveStageAsync(CancellationToken.None);

            // The WPD shell starts the Agent when asked, and starts the live view only after the person agreed.
            // It is composed as the window composes it for the WPD route (the hardware dual environment).
            var rig = Rig.Create("CAM-A", "CAM-B");
            var shell = WpdRouteShell.Create(Path.Combine(root, "wpd"), rig);
            await shell.InitializeAsync(CancellationToken.None);
            Check.Equal(0, rig.Host.EnsureCalls);
            await shell.InitializeWpdLiveStageAsync(CancellationToken.None);
            Check.Equal(1, rig.Host.EnsureCalls);
            Check.True(shell.IsWpdLiveStageVisible, "the WPD stage is shown");
            foreach (var row in new[] { shell.CameraAStatus, shell.CameraBStatus })
            {
                Check.Equal(OperatorShellViewModel.WpdCameraRowText, row);
            }

            Check.False(shell.IsStandardStageVisible, "the ordinary stage is hidden");
            Check.False(shell.IsDualLiveStageVisible, "the other live stage is hidden");

            Check.False(rig.Stage.CanUsePrimaryAction, "no start before the person agreed to exclusive use");
            Check.True(rig.Stage.PrimaryActionDisabledReason.Contains("排他同意", StringComparison.Ordinal), "the shell's reason is shown");
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            Check.True(rig.Stage.CanUsePrimaryAction, "the start is offered after the agreement");
            Check.Equal(0, rig.Client.Presses.Count);
        }
        finally
        {
            Directory.Delete(root, recursive: true);
        }
    }

    /// <summary>
    /// The shell of the WPD route as the production window composes it: the hardware dual environment, no assignment
    /// transport and no capture request provider. This is the only place of this file that passes a WPD stage to a
    /// shell, so no contract builds a combination the product never builds.
    /// </summary>
    private static class WpdRouteShell
    {
        /// <param name="withoutFlow">Builds the shell with no dual flow at all. The product never does; it is used
        /// to show that the closed capture gate does not rest on the flow.</param>
        /// <param name="transactionService">Replaces the transaction service, to make the start-up check fail.</param>
        public static OperatorShellViewModel Create(
            string root,
            Rig rig,
            bool withoutFlow = false,
            ISimulatedTransactionService? transactionService = null)
        {
            var productRoot = Path.Combine(root, "product");
            return new OperatorShellViewModel(
                transactionService ?? new SimulationFoundationService(Path.Combine(root, "simulated")),
                withoutFlow
                    ? null
                    : DualCameraProductComposition.Create(productRoot, DualCameraExecutionEnvironment.HardwareDual, null),
                dualBindingTransport: null,
                operatorReviewStore: new FileOperatorReviewStore(Path.Combine(productRoot, "operator-review")),
                wpdLiveStage: rig.Stage);
        }
    }

    /// <summary>Words of the other routes' inner vocabulary: a person of the live-only screen must not meet them
    /// anywhere, in a menu or in a spoken name either.</summary>
    private static readonly string[] InnerWordsNotShownOnTheWpdRoute =
    [
        "機体照合", "提供元", "binding", "Agent", "pipe", "Hardware", "SIMULATED", "fail-closed", "hardware-required",
        "human gate", "Blocker", "Caution", "NO AUTO RETRY", "RIG-SIM",
    ];

    /// <summary>What is on screen must also claim no check that was not made and show no capture record.</summary>
    private static readonly string[] WordsNotShownOnTheWpdRoute =
    [
        ..InnerWordsNotShownOnTheWpdRoute, "readiness", "撮影可能", "整合", "空を確認", "撮影ID",
    ];

    private static void RequireOrdinaryWords(string name, string text)
    {
        foreach (var word in WordsNotShownOnTheWpdRoute)
        {
            Check.False(text.Contains(word, StringComparison.OrdinalIgnoreCase), $"{name} must not say '{word}': {text}");
        }

        // "同意済み" is the person's own agreement and "登録済み" names the cameras the live view will look for; both
        // are true. Any other "済" says a check was made.
        var withoutTrueWords = text
            .Replace("同意済み", string.Empty, StringComparison.Ordinal)
            .Replace("登録済み", string.Empty, StringComparison.Ordinal);
        Check.False(withoutTrueWords.Contains('済'), $"{name} must not say that something is done or checked: {text}");

        Check.False(Regex.IsMatch(text, "[0-9a-fA-F]{16,}"), $"{name} must not show an identifier: {text}");
        Check.False(
            text.Contains(":\\", StringComparison.Ordinal) || text.Contains("\\\\?\\", StringComparison.Ordinal),
            $"{name} must not show a path: {text}");
    }

    private static async Task TheWpdRouteInTheHardwareCompositionOffersLiveOnlyAsync()
    {
        var root = Path.Combine(Path.GetTempPath(), "A0CameraStitcher-M3-OperatorShellTests", Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try
        {
            var rig = Rig.Create("CAM-A", "CAM-B");
            var shell = WpdRouteShell.Create(root, rig);

            void Probe(string when)
            {
                Check.True(shell.IsHardwareDualEnvironment, $"{when}: the route is composed as the hardware dual environment");
                Check.True(shell.IsWpdRoute && shell.IsWpdLiveStageVisible, $"{when}: the WPD stage is the stage");
                Check.False(shell.IsDualLiveStageVisible || shell.IsStandardStageVisible, $"{when}: no other stage shows");

                // The assignment screen is hidden, and hiding it opens no capture gate: the requirement stays and
                // nothing can complete it.
                Check.False(shell.IsDualBindingOverlayVisible, $"{when}: the assignment overlay is not shown");
                Check.False(shell.IsBindingMenuVisible, $"{when}: the menu entry for the assignment screen is not offered");
                Check.True(shell.DualBinding.IsRequired, $"{when}: the assignment is still required");
                Check.False(shell.DualBinding.IsReady, $"{when}: the assignment is never ready on this route");
                Check.True(shell.DualBinding.IsOverlayVisible, $"{when}: the gate itself is as closed as before");
                Check.False(shell.ShowBindingDemoCommand.CanExecute(null), $"{when}: the assignment screen cannot be called up");

                // Nothing that captures, focuses, or changes the operating mode can be pressed.
                Check.False(shell.CanCapture, $"{when}: no capture");
                Check.False(shell.CanCaptureWithAutoFocus, $"{when}: no capture with focus");
                Check.False(shell.CanChangeOperatingMode, $"{when}: the operating mode cannot change");
                Check.False(shell.CaptureCommand.CanExecute(null), $"{when}: capture command");
                Check.False(shell.CaptureWithAutoFocusCommand.CanExecute(null), $"{when}: capture with focus command");
                Check.False(shell.DiagnosticCommand.CanExecute(null), $"{when}: diagnostic capture command");
                Check.False(shell.AutoFocusCommand.CanExecute(null), $"{when}: focus command");
                Check.Equal(OperatorShellViewModel.WpdCaptureNotYetReason, shell.CaptureDisabledReason);
                Check.Equal(OperatorShellViewModel.WpdLiveOnlyBanner, shell.BannerText);
                Check.Equal(OperatorShellViewModel.WpdCameraCheckText, shell.DualCameraIdentityStatusText);
                Check.Equal(
                    shell.SafetyAcknowledged
                        ? OperatorShellViewModel.WpdLiveOnlyStateText
                        : OperatorShellViewModel.WpdAwaitingConsentStateText,
                    shell.OverallStateText);
                Check.Equal(OperatorShellViewModel.WpdProfileText, shell.ProfileText);

                foreach (var (name, text) in new[]
                {
                    ("banner", shell.BannerText),
                    ("window title", shell.WindowTitle),
                    ("window name", shell.WindowAutomationName),
                    ("environment chip name", shell.EnvironmentStatusAutomationName),
                    ("status message", shell.StatusMessage),
                    ("capture reason", shell.CaptureDisabledReason),
                    ("camera check", shell.DualCameraIdentityStatusText),
                    ("camera check name", shell.DualCameraIdentityStatusAutomationName),
                    ("overall state", shell.OverallStateText),
                    ("status chip", shell.ReadyStatusChipText),
                    ("profile line", shell.ProfileText),
                    ("camera A row", shell.CameraAStatus),
                    ("camera B row", shell.CameraBStatus),
                    ("setup judgement", shell.SetupStatusText),
                    ("planned correction", shell.CorrectionText),
                    ("physical adjustment", shell.PhysicalAdjustmentText),
                    ("blocker", shell.BlockerText),
                    ("caution", shell.CautionText),
                    ("info", shell.InfoText),
                    ("blocker label", shell.BlockerLabel),
                    ("caution label", shell.CautionLabel),
                    ("info label", shell.InfoLabel),
                    ("operating mode description", shell.OperatingModeDescription),
                    ("camera selection label", shell.CameraSelectionLabel),
                    ("output label", shell.OutputDirectoryLabel),
                    ("output", shell.OutputDirectory),
                    ("capture button", shell.CaptureButtonText),
                    ("capture button name", shell.CaptureButtonAutomationName),
                    ("focus reason", shell.FocusPanelUnavailableReason),
                    ("focus reason name", shell.FocusPanelUnavailableAutomationName),
                    ("focus target", shell.FocusPanelCameraAlias),
                    ("consent state", shell.SafetyAckText),
                    ("earlier records", shell.ReviewStatusText),
                    ("bottom band", shell.StatusBarLiveOnlyText),
                    ("footer", shell.CameraSpecFooterText),
                    ("transaction id", shell.LastTransactionId),
                    ("history menu name", shell.HistoricalReviewMenuAutomationName),
                    ("saved conditions tip", shell.SavedConditionsMenuToolTip),
                    ("saved conditions name", shell.SavedConditionsMenuAutomationName),
                })
                {
                    RequireOrdinaryWords($"{when}: {name}", text);
                }

                // The live-only screen says what it does and does not do, in its own words.
                Check.Equal(OperatorShellViewModel.WpdCameraRowText, shell.CameraAStatus);
                Check.Equal(OperatorShellViewModel.WpdCameraRowText, shell.CameraBStatus);
                Check.Equal(OperatorShellViewModel.WpdSetupStatusText, shell.SetupStatusText);
                Check.Equal(OperatorShellViewModel.WpdCorrectionText, shell.CorrectionText);
                Check.Equal(OperatorShellViewModel.WpdPhysicalAdjustmentText, shell.PhysicalAdjustmentText);
                Check.Equal(OperatorShellViewModel.WpdBlockerText, shell.BlockerText);
                Check.Equal(OperatorShellViewModel.WpdCautionText, shell.CautionText);
                Check.Equal(OperatorShellViewModel.WpdInfoText, shell.InfoText);
                Check.Equal(OperatorShellViewModel.WpdOperatingModeText, shell.OperatingModeDescription);
                Check.Equal(OperatorShellViewModel.WpdCaptureButtonText, shell.CaptureButtonText);
                Check.Equal(OperatorShellViewModel.WpdFocusUnavailableText, shell.FocusPanelUnavailableReason);
                Check.Equal(OperatorShellViewModel.WpdOutputDirectoryText, shell.OutputDirectory);
                Check.Equal(OperatorShellViewModel.WpdStatusBarText, shell.StatusBarLiveOnlyText);
                Check.Equal(OperatorShellViewModel.WpdFooterText, shell.CameraSpecFooterText);

                // What belongs to the routes that capture is not offered or shown.
                Check.False(shell.CanOpenHistoricalReview, $"{when}: no history window that can write an adoption");
                Check.False(shell.TryBeginHistoricalReview(), $"{when}: the history window cannot be begun");
                Check.False(shell.CanSelectCamera, $"{when}: the live view of both cameras is not a choice of one");
                Check.True(shell.IsActionZonePreparing && !shell.IsActionZoneReview && !shell.IsActionZoneProcessing, $"{when}: only the preparing part of the action zone");
                Check.False(shell.ShowAutomaticStitchInstruction, $"{when}: no instruction to stitch");
                Check.False(shell.IsStatusBarCaptureRecordVisible, $"{when}: no capture record in the bottom band");
                Check.False(shell.IsNoAutoRetryNoteVisible, $"{when}: no retry note of the capture routes");
                Check.False(shell.IsSetupStatusEmphasized, $"{when}: the setup badge is plain, as nothing was judged");
                Check.False(shell.PrepareNewCaptureCommand.CanExecute(null), $"{when}: no preparing of a new capture");
                Check.False(
                    OperatorShellViewModel.WpdCameraRowText.Contains("接続", StringComparison.Ordinal),
                    $"{when}: the camera row leaves the connection to the live view");
            }

            Probe("built");
            Check.Equal(OperatorShellViewModel.WpdLiveOnlyStartMessage, shell.StatusMessage);
            await shell.InitializeAsync(CancellationToken.None);
            Probe("initialized");
            await shell.InitializeWpdLiveStageAsync(CancellationToken.None);
            Probe("agent started");

            // The operating mode does not change, and the stage keys do nothing.
            var modeBefore = shell.SelectedOperatingMode;
            shell.SelectedOperatingMode = shell.OperatingModeOptions.Single(option => option != modeBefore);
            Check.Equal(modeBefore, shell.SelectedOperatingMode);
            var otherStageBefore = shell.DualLiveStage.State;
            var stageModeBefore = shell.SelectedStageMode;
            shell.SelectStageCamera("CAM-A");
            shell.SelectStageCamera("CAM-B");
            Check.Equal(otherStageBefore, shell.DualLiveStage.State);
            Check.True(shell.DualLiveStage.LiveAlias is null, "no key moved the other route's live view");
            Check.Equal(stageModeBefore, shell.SelectedStageMode);
            Check.Equal(0, rig.Client.Presses.Count);
            Probe("keys pressed");

            Check.False(rig.Stage.CanUsePrimaryAction, "no start before the person agreed");
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            Check.Equal(OperatorShellViewModel.WpdLiveOnlyConsentedMessage, shell.StatusMessage);
            Probe("consented");
            Check.True(rig.Stage.CanUsePrimaryAction, "the live view can be started after the agreement");
            Check.Equal(0, rig.Client.Presses.Count);

            await PressAsync(rig.Stage);
            Probe("starting");
            rig.Client.GoLive();
            await rig.Stage.PollOnceAsync();
            Check.Equal(WpdLiveStagePhase.Live, rig.Stage.Phase);
            Probe("live");
            await PressAsync(rig.Stage);
            Probe("stopped");

            // The only presses that reached the Agent are the two the person made on the one button.
            Check.True(
                rig.Client.Presses.SequenceEqual([WpdPress.StartLive, WpdPress.StopLive]),
                "only the start and the stop were pressed");
        }
        finally
        {
            Directory.Delete(root, recursive: true);
        }
    }

    private static async Task TheWpdRouteOpensNoCapturePathFromARecordOfAnEarlierCaptureAsync()
    {
        var root = Path.Combine(Path.GetTempPath(), "A0CameraStitcher-M3-OperatorShellTests", Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try
        {
            // A capture of the other route whose answer never arrived is on record in the same product root. The other
            // route may read that record again; the WPD route must not.
            var productRoot = Path.Combine(root, "product");
            var transactionId = Guid.NewGuid();
            var startedAt = DateTimeOffset.UtcNow;
            new HardwareDualTransactionSnapshotStore(productRoot).SavePending(new DualHardwareCaptureRequest(
                transactionId,
                Path.Combine(productRoot, "transactions", transactionId.ToString("N")),
                DualCameraIdentitySnapshot.AnonymousTestSyntheticReady(),
                HardwareDualCaptureProfile.ApprovedSynthetic(),
                DualCameraRigProfile.ApprovedSynthetic(),
                new HardwareDualOperatorConfirmations(true, true, true, true, true),
                startedAt,
                startedAt.AddSeconds(180)));

            var otherRouteFlow = DualCameraProductComposition.Create(productRoot, DualCameraExecutionEnvironment.HardwareDual, null);
            Check.True(
                otherRouteFlow.Current?.FailureCode == DualCameraFailureCode.AgentResponseUnknown,
                "the record of the unanswered capture is restored into the flow");
            var otherRoute = new OperatorShellViewModel(new SimulationFoundationService(Path.Combine(root, "other")), otherRouteFlow);
            Check.True(
                otherRoute.CanCapture,
                "the other route offers to read the unanswered capture again (so this scenario would open a path)");

            var rig = Rig.Create("CAM-A", "CAM-B");
            var shell = WpdRouteShell.Create(root, rig);
            await shell.InitializeAsync(CancellationToken.None);
            await shell.InitializeWpdLiveStageAsync(CancellationToken.None);
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            Check.False(shell.CanCapture, "the WPD route offers no capture, not even a re-read of an earlier one");
            Check.False(shell.CaptureCommand.CanExecute(null), "the capture command is closed");
            Check.Equal(OperatorShellViewModel.WpdCaptureNotYetReason, shell.CaptureDisabledReason);
            Check.Equal(0, rig.Client.Presses.Count);

            // The gate is the outermost term of the capture condition, so it holds without a flow as well, which the
            // single-camera and no-flow branches of the condition would otherwise let through.
            var noFlowRig = Rig.Create("CAM-A", "CAM-B");
            var noFlow = WpdRouteShell.Create(Path.Combine(root, "no-flow"), noFlowRig, withoutFlow: true);
            await noFlow.InitializeAsync(CancellationToken.None);
            noFlow.IsPhysicalShutterAckAccepted = true;
            noFlow.IsExclusiveUseAckAccepted = true;
            noFlow.AcceptSafetyCommand.Execute(null);
            Check.False(noFlow.CanCapture, "no capture without a flow either");
            Check.False(noFlow.CaptureCommand.CanExecute(null), "the capture command is closed without a flow");
            Check.False(noFlow.CanChangeOperatingMode, "the operating mode cannot change without a flow");
            Check.Equal(0, noFlowRig.Client.Presses.Count);
        }
        finally
        {
            Directory.Delete(root, recursive: true);
        }
    }

    /// <summary>
    /// Puts records of earlier captures in every root the window reads: a failed one-camera capture of the simulation, an
    /// unanswered capture of the other hardware route, and a pending and an accepted result in the review store.
    /// </summary>
    private static async Task SeedRecordsOfEarlierCapturesAsync(string root)
    {
        var seed = new OperatorShellViewModel(new SimulationFoundationService(Path.Combine(root, "simulated")));
        await seed.InitializeAsync(CancellationToken.None);
        seed.SelectedOperatingMode = "1台構成";
        seed.SelectedCamera = "CAM-B";
        seed.AcceptSafetyCommand.Execute(null);
        seed.SelectedDiagnosticScenario = "Live View停止失敗";
        seed.DiagnosticCommand.Execute(null);
        await WaitForAsync(() => seed.TransactionStartCount == 1 && !seed.IsBusy, "the earlier failed capture is on record");
        Check.Equal(OperatorUiState.FailedPartial, seed.UiState);

        var productRoot = Path.Combine(root, "product");
        var transactionId = Guid.NewGuid();
        var startedAt = DateTimeOffset.UtcNow;
        new HardwareDualTransactionSnapshotStore(productRoot).SavePending(new DualHardwareCaptureRequest(
            transactionId,
            Path.Combine(productRoot, "transactions", transactionId.ToString("N")),
            DualCameraIdentitySnapshot.AnonymousTestSyntheticReady(),
            HardwareDualCaptureProfile.ApprovedSynthetic(),
            DualCameraRigProfile.ApprovedSynthetic(),
            new HardwareDualOperatorConfirmations(true, true, true, true, true),
            startedAt,
            startedAt.AddSeconds(180)));

        var reviews = new FileOperatorReviewStore(Path.Combine(productRoot, "operator-review"));
        // One result that was recorded pending and then accepted, and one that is still pending.
        var accepted = new OperatorReviewRecord
        {
            ResultId = Guid.NewGuid().ToString("N"),
            TransactionId = Guid.NewGuid().ToString("N"),
            ReviewKind = "Product",
            State = "Pending",
            UpdatedAtUtc = DateTimeOffset.UtcNow,
        };
        await reviews.SaveAsync(accepted);
        await reviews.SaveAsync(accepted with { State = "Accepted", UpdatedAtUtc = DateTimeOffset.UtcNow });
        await reviews.SaveAsync(new OperatorReviewRecord
        {
            ResultId = Guid.NewGuid().ToString("N"),
            TransactionId = Guid.NewGuid().ToString("N"),
            ReviewKind = "Product",
            State = "Pending",
            UpdatedAtUtc = DateTimeOffset.UtcNow,
        });
    }

    private static async Task TheWpdRouteShowsNothingOfAnEarlierCaptureAndNoValueOfTheOtherRoutesAsync()
    {
        var root = Path.Combine(Path.GetTempPath(), "A0CameraStitcher-M3-OperatorShellTests", Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try
        {
            await SeedRecordsOfEarlierCapturesAsync(root);
            var rig = Rig.Create("CAM-A", "CAM-B");
            var shell = WpdRouteShell.Create(root, rig);
            await shell.InitializeAsync(CancellationToken.None);
            await shell.InitializeWpdLiveStageAsync(CancellationToken.None);

            // The records are read (they stay on record and in the technical detail), and none of them is shown.
            Check.True(
                shell.TechnicalDetail.Contains("earlier incomplete captures on record: 1", StringComparison.Ordinal),
                "the earlier failed capture was found: " + shell.TechnicalDetail);
            Check.Equal(OperatorShellViewModel.BuildWpdRecordsText(1, 1), shell.ReviewStatusText);
            Check.Equal(OperatorShellViewModel.WpdLiveOnlyStartMessage, shell.StatusMessage);
            Check.False(shell.IsSingleCameraMode, "an earlier one-camera capture does not make the live-only screen a one-camera screen");
            Check.Equal("2台構成", shell.SelectedOperatingMode);
            Check.Equal(OperatorUiState.AwaitingSafetyAck, shell.UiState);
            Check.False(Regex.IsMatch(shell.LastTransactionId, "[0-9a-fA-F]{16,}"), "no transaction id is shown: " + shell.LastTransactionId);

            void Probe(string when)
            {
                Check.False(shell.CanCapture, $"{when}: no capture, with or without a record of an earlier one");
                Check.Equal(OperatorShellViewModel.WpdCaptureButtonText, shell.CaptureButtonText);
                Check.Equal(OperatorShellViewModel.WpdCaptureNotYetReason, shell.CaptureDisabledReason);
                foreach (var (name, text) in new[]
                {
                    ("banner", shell.BannerText),
                    ("window title", shell.WindowTitle),
                    ("status message", shell.StatusMessage),
                    ("capture button", shell.CaptureButtonText),
                    ("capture button name", shell.CaptureButtonAutomationName),
                    ("capture reason", shell.CaptureDisabledReason),
                    ("earlier records", shell.ReviewStatusText),
                    ("transaction id", shell.LastTransactionId),
                    ("originals", shell.RetainedOriginals),
                    ("stitch", shell.StitchResult),
                    ("capture result", shell.CaptureResult),
                    ("camera A row", shell.CameraAStatus),
                    ("camera B row", shell.CameraBStatus),
                    ("overall", shell.OverallStateText),
                    ("operating mode", shell.SelectedOperatingMode),
                    ("operating mode description", shell.OperatingModeDescription),
                })
                {
                    RequireOrdinaryWords($"{when}: {name}", text);
                }
            }

            Probe("initialized");
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            Probe("consented");
            Check.True(rig.Stage.CanUsePrimaryAction, "the records of earlier captures do not stop the live view");
            await PressAsync(rig.Stage);
            rig.Client.GoLive();
            await rig.Stage.PollOnceAsync();
            Probe("live");
            Check.True(rig.Client.Presses.SequenceEqual([WpdPress.StartLive]), "only the start was pressed");
        }
        finally
        {
            Directory.Delete(root, recursive: true);
        }
    }

    /// <summary>
    /// When the check of the earlier records fails at start-up, the live-only screen says so in plain words, and what
    /// can be pressed does not change: the live view can still be started after the agreement, and no capture or
    /// preparing of a new capture opens.
    /// </summary>
    private static async Task TheWpdRouteSaysSoInPlainWordsWhenTheEarlierRecordsCannotBeReadAsync()
    {
        var root = Path.Combine(Path.GetTempPath(), "A0CameraStitcher-M3-OperatorShellTests", Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try
        {
            var rig = Rig.Create("CAM-A", "CAM-B");
            var shell = WpdRouteShell.Create(root, rig, transactionService: new FailingInitializeTransactionService());
            await shell.InitializeAsync(CancellationToken.None);
            await shell.InitializeWpdLiveStageAsync(CancellationToken.None);

            void Probe(string when)
            {
                Check.Equal(OperatorShellViewModel.WpdRecordsUnreadableText, shell.ReviewStatusText);
                RequireOrdinaryWords($"{when}: the line of the earlier records", shell.ReviewStatusText);
                RequireOrdinaryWords($"{when}: the status message", shell.StatusMessage);
                Check.False(shell.CanCapture, $"{when}: no capture");
                Check.False(shell.PrepareNewCaptureCommand.CanExecute(null), $"{when}: no preparing of a new capture");
                Check.False(shell.CanOpenHistoricalReview, $"{when}: no history window");
            }

            Probe("initialized");
            Check.Equal(OperatorShellViewModel.WpdRecordsUnreadableText, shell.StatusMessage);
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            Probe("consented");
            Check.True(rig.Stage.CanUsePrimaryAction, "the unreadable records do not stop the live view, as the words say");
            await PressAsync(rig.Stage);
            rig.Client.GoLive();
            await rig.Stage.PollOnceAsync();
            Probe("live");
            Check.True(rig.Client.Presses.SequenceEqual([WpdPress.StartLive]), "only the start was pressed");
        }
        finally
        {
            Directory.Delete(root, recursive: true);
        }
    }

    /// <summary>The other routes say what they said before: the live-only branches change nothing there.</summary>
    private static async Task TheOtherRoutesKeepTheirOwnWordsAsync()
    {
        var root = Path.Combine(Path.GetTempPath(), "A0CameraStitcher-M3-OperatorShellTests", Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try
        {
            var simulated = new OperatorShellViewModel(new SimulationFoundationService(Path.Combine(root, "simulated")));
            var hardware = new OperatorShellViewModel(
                new SimulationFoundationService(Path.Combine(root, "hardware")),
                DualCameraProductComposition.Create(Path.Combine(root, "product"), DualCameraExecutionEnvironment.HardwareDual, null));
            await simulated.InitializeAsync(CancellationToken.None);
            await hardware.InitializeAsync(CancellationToken.None);
            foreach (var (name, shell) in new[] { ("simulated", simulated), ("hardware", hardware) })
            {
                Check.False(shell.IsWpdRoute, $"{name}: not the live-only route");
                Check.Equal("Blocker", shell.BlockerLabel);
                Check.Equal("Caution", shell.CautionLabel);
                Check.Equal("Info", shell.InfoLabel);
                Check.True(shell.IsNoAutoRetryNoteVisible && shell.IsStatusBarCaptureRecordVisible, $"{name}: the capture parts stay");
                Check.True(shell.IsSetupStatusEmphasized, $"{name}: the setup badge keeps its colours");
                Check.Equal("CAM-A / CAM-B: Nikon D810 ／ 7360×4912 ／ JPEG Fine L", shell.CameraSpecFooterText);
                Check.Equal("2台を順次撮影する（確認なし）", shell.CaptureButtonText);
                Check.Equal("CAM-A→CAM-Bを順次撮影し、両原画像を合成します。一台欠けても自動で一台構成へ変更しません。", shell.OperatingModeDescription);
                Check.Equal("ライブ表示するカメラ（1台ずつ）", shell.CameraSelectionLabel);
                Check.Equal("保存先（このPC内のフォルダのみ）", shell.OutputDirectoryLabel);
                Check.Equal("未同意 — 撮影禁止", shell.SafetyAckText);
                Check.Equal("実機モードでは、承認までフォーカスパネルを無効表示とします（fail-closed）。UIとSIMULATEDだけを先行実装しており、実機へのAF・MFコマンド配線はhardware-requiredの別Issueとhuman gate承認後にだけ有効化します。", shell.FocusPanelUnavailableReason);
                Check.Equal("フォーカスパネル 実機モードでは無効表示 fail-closed 理由", shell.FocusPanelUnavailableAutomationName);
                Check.Equal("未採用の履歴 詳細確認と明示採用 ライブ表示と機体照合の開始前に利用", shell.HistoricalReviewMenuAutomationName);
                Check.Equal("ライブ表示と機体照合の開始前に利用できます。", shell.SavedConditionsMenuToolTip);
                Check.True(shell.CanSelectCamera, $"{name}: the choice of a camera stays");
                Check.True(shell.CanOpenHistoricalReview, $"{name}: the history window stays");
                Check.Equal("CAM-A", shell.FocusPanelCameraAlias);
            }
        }
        finally
        {
            Directory.Delete(root, recursive: true);
        }
    }

    private static void SourcesSendNoPressExceptThroughTheOneButtonAndOneStop()
    {
        var text = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "sources", "WpdLiveStageViewModel.cs"));
        var pressCalls = Regex.Matches(text, @"\.PressAsync\(").Count;
        // The one press method is reached only from the button (a start or a stop); the only other press is the
        // one stop for an Agent that is not trusted.
        Check.Equal(2, Regex.Matches(text, @"await PressAsync\(WpdPrimaryActionKind\.").Count);
        Check.Equal(2, pressCalls);
        Check.True(
            Regex.Matches(text, @"_client\.PressAsync\(WpdPress\.StopLive").Count == 1,
            "the one stage-sent press is a stop");
        Check.False(text.Contains("GetEnvironmentVariable", StringComparison.Ordinal), "no environment");
        Check.False(text.Contains("Process.Start", StringComparison.Ordinal), "no process");
        Check.False(text.Contains("File.Write", StringComparison.Ordinal), "no file is written");
        Check.False(text.Contains("DllImport", StringComparison.Ordinal) || text.Contains("LibraryImport", StringComparison.Ordinal) || text.Contains("ComImport", StringComparison.Ordinal), "no native call");
        var pane = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "sources", "WpdLivePaneViewModel.cs"));
        Check.False(pane.Contains("File.", StringComparison.Ordinal) || pane.Contains("Save(", StringComparison.Ordinal), "a picture is held in memory only");
    }

    // ---- window ---------------------------------------------------------------------------------

    /// <summary>Builds the real window on a fake Agent life and checks that the markup binds to the stage.</summary>
    internal static async Task RunWindowAsync()
    {
        var root = Path.Combine(Path.GetTempPath(), "A0-WpdLiveStage-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        var rig = Rig.Create(["CAM-A", "CAM-B"], runLoop: false, realDecoder: true);
        rig.Client.RealJpeg = true;
        MainWindow? window = null;
        try
        {
            window = new MainWindow(root, rig.Host, rig.Options)
            {
                Left = -10000,
                Top = -10000,
                ShowActivated = false,
                ShowInTaskbar = false,
            };
            window.Show();
            var shell = (OperatorShellViewModel)window.DataContext;
            await WaitForAsync(() => rig.Host.EnsureCalls == 1 && shell.WpdLiveStage!.Panes.Count == 2, "the Agent is started and the panes are built");
            window.UpdateLayout();

            var panes = (ItemsControl)window.FindName("WpdLiveStage_Panes");
            var button = (Button)window.FindName("WpdLiveStage_PrimaryButton");
            Check.Equal(2, panes.Items.Count);
            Check.True(panes.ItemContainerGenerator.ContainerFromIndex(1) is not null, "both panes were made");
            Check.Equal("ライブ開始", (string)button.Content);
            Check.Equal(shell.WpdLiveStage!.CanUsePrimaryAction, button.IsEnabled);
            Check.Equal(0, rig.Client.Presses.Count);
            Check.True(((UIElement)window.FindName("WpdLiveStage_Root")).IsVisible, "the WPD stage is on screen");

            // Live frames go through the real decoder.
            rig.Client.GoLive();
            await shell.WpdLiveStage!.PollOnceAsync();
            window.UpdateLayout();
            Check.True(shell.WpdLiveStage.Panes.All(pane => pane.IsLive && pane.Image is not null), "real JPEG frames were decoded");
            Check.Equal("ライブ停止", (string)button.Content);
            Check.Equal(0, rig.Client.Presses.Count);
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
    /// The window of the WPD route, built as the product builds it (the hardware dual environment) on a fake Agent
    /// life, and what a press reaches in it. The window controls must be reachable under every overlay; the live
    /// button must be reachable once the person agreed, with nothing else covering the stage; and no button that
    /// captures can be pressed. Reach is decided by hit testing, not by the enabled and visible flags, which stay
    /// true under an overlay.
    /// </summary>
    internal static async Task RunWindowReachAsync()
    {
        var root = Path.Combine(Path.GetTempPath(), "A0-WpdReach-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        var rig = Rig.Create(["CAM-A", "CAM-B"], runLoop: false, realDecoder: true);
        rig.Client.RealJpeg = true;
        MainWindow? window = null;
        try
        {
            window = NewWpdWindow(root, rig);
            window.Show();
            var shell = (OperatorShellViewModel)window.DataContext;
            await WaitForAsync(
                () => rig.Host.EnsureCalls == 1 && shell.WpdLiveStage!.Panes.Count == 2 && shell.UiState == OperatorUiState.AwaitingSafetyAck,
                "the Agent is started, the panes are built and the consent is asked for");
            window.UpdateLayout();

            var canvas = (Grid)window.FindName("RootCanvas");
            var close = (Button)window.FindName("TitleBar_CloseButton");
            var live = (Button)window.FindName("WpdLiveStage_PrimaryButton");
            var bindingOverlay = (FrameworkElement)window.FindName("DualBindingOverlay");
            var captureButtons = OverlayReach.LogicalDescendants<Button>(window)
                .Where(button => ReferenceEquals(button.Command, shell.CaptureCommand) ||
                                 ReferenceEquals(button.Command, shell.CaptureWithAutoFocusCommand))
                .ToArray();
            var bindingMenu = OverlayReach.LogicalDescendants<MenuItem>(window)
                .Single(item => ReferenceEquals(item.Command, shell.ShowBindingDemoCommand));
            Check.True(captureButtons.Length >= 2, "the capture buttons were found in the markup");

            void RequireNothingPressesCapture(string when)
            {
                foreach (var button in captureButtons)
                {
                    Check.False(
                        OverlayReach.IsReachable(canvas, button) && button.Command.CanExecute(button.CommandParameter),
                        $"{when}: a capture button must not be pressable.");
                }

                Check.False(bindingOverlay.IsVisible, $"{when}: the assignment overlay must not show on the WPD route.");
                Check.True(bindingMenu.Visibility != Visibility.Visible, $"{when}: the assignment menu entry must not be offered.");
            }

            // At the start: the consent overlay is up. It is the only one, and the window controls are above it.
            Check.True(shell.IsConsentOverlayVisible, "the consent overlay is up at the start");
            Check.True(
                OverlayReach.ShowingOverlays(canvas).SequenceEqual(["overlay with ZIndex 10"]),
                "only the consent overlay (ZIndex 10) is up: " + string.Join(", ", OverlayReach.ShowingOverlays(canvas)));
            OverlayReach.Require(canvas, close, "close, with the consent overlay showing");
            RequireNothingPressesCapture("start");

            // After the agreement: nothing covers the stage, and the live button is the one thing to press.
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            window.UpdateLayout();
            Check.Equal(0, OverlayReach.ShowingOverlays(canvas).Count);
            OverlayReach.Require(canvas, live, "the live button after the agreement");
            Check.Equal("ライブ開始", (string)live.Content);
            OverlayReach.Require(canvas, close, "close, after the agreement");
            RequireNothingPressesCapture("after the agreement");
            Check.Equal(0, rig.Client.Presses.Count);

            // While live: the same button now stops it.
            rig.Client.GoLive();
            await shell.WpdLiveStage!.PollOnceAsync();
            window.UpdateLayout();
            Check.Equal(0, OverlayReach.ShowingOverlays(canvas).Count);
            Check.Equal("ライブ停止", (string)live.Content);
            OverlayReach.Require(canvas, live, "the stop button while live");
            OverlayReach.Require(canvas, close, "close, while live");
            RequireNothingPressesCapture("while live");
            Check.Equal(0, rig.Client.Presses.Count);

            // The reason the controls stay reachable: the title bar is above every other direct child of the canvas.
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
    /// The window built for tests may stand in for the hardware environment only with a fake Agent life, never starts
    /// the SDK Agent life, takes no exclusive session lease, and refuses every option of the other routes.
    /// </summary>
    internal static async Task RunWindowGuardsAsync()
    {
        var root = Path.Combine(Path.GetTempPath(), "A0-WpdGuards-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        MainWindow? window = null;
        try
        {
            var rig = Rig.Create("CAM-A", "CAM-B");
            var windowConstructor = typeof(MainWindow)
                .GetConstructors(BindingFlags.NonPublic | BindingFlags.Instance)
                .Single(candidate => candidate.GetParameters().Length == 11);

            void Rejects(string what, params object?[] arguments)
            {
                try
                {
                    // The last parameter, the joined video stage, is none on the stage 1 route.
                    var built = (MainWindow)windowConstructor.Invoke([.. arguments, null]);
                    built.Close();
                }
                catch (TargetInvocationException error) when (error.InnerException is ArgumentException)
                {
                    return;
                }

                throw new InvalidOperationException($"{what}: the window must not be built.");
            }

            // The same with the joined video stage (on a fake Agent life) as the last parameter. Every one of these is refused before the
            // exclusive lease is taken, so none of them touches the operating system's lease.
            void RejectsJoined(string what, WpdCompositeStageViewModel stage, params object?[] arguments)
            {
                try
                {
                    var built = (MainWindow)windowConstructor.Invoke([.. arguments, stage]);
                    built.Close();
                }
                catch (TargetInvocationException error) when (error.InnerException is ArgumentException)
                {
                    return;
                }

                throw new InvalidOperationException($"{what}: the window must not be built.");
            }

            // Parameters: environment, SDK Agent path, camera map, recovery-only, profile, proof, run count, test root,
            // WPD Agent life, stage options (and the joined video stage, which Rejects adds as none).
            var hardware = DualCameraExecutionEnvironment.HardwareDual;
            var synthetic = DualCameraExecutionEnvironment.TestSynthetic;
            Rejects("the hardware environment on a test root without a fake Agent life", hardware, null, null, false, null, null, 1, root, null, null);
            Rejects("a fake Agent life outside the hardware environment", synthetic, null, null, false, null, null, 1, root, rig.Host, rig.Options);
            var realLifeFile = Path.Combine(root, "A0CameraStitcher.WpdCameraAgent.exe");
            File.WriteAllBytes(realLifeFile, [0]);
            Rejects(
                "the real Agent life on a test root",
                hardware, null, null, false, null, null, 1, root, new WpdCameraAgentLifecycle(AppContext.BaseDirectory, realLifeFile), null);
            Rejects("the SDK Agent path on the WPD route", hardware, realLifeFile, null, false, null, null, 1, root, rig.Host, rig.Options);
            Rejects("a camera map on the WPD route", hardware, null, realLifeFile, false, null, null, 1, root, rig.Host, rig.Options);
            Rejects("recovery-only on the WPD route", hardware, null, null, true, realLifeFile, realLifeFile, 1, root, rig.Host, rig.Options);

            var (joined, joinedCleanup) = WpdCompositeStageContracts.NewStageOnAFakeLife();
            try
            {
                RejectsJoined("the product (no test root) on a fake Agent life", joined, hardware, null, null, false, null, null, 1, null, null, null);
                RejectsJoined("the joined video stage outside the hardware environment", joined, synthetic, null, null, false, null, null, 1, root, null, null);
                RejectsJoined("the joined video stage beside a stage 1 Agent life", joined, hardware, null, null, false, null, null, 1, root, rig.Host, rig.Options);
                RejectsJoined("the SDK Agent path on the joined video route", joined, hardware, realLifeFile, null, false, null, null, 1, root, null, null);
                RejectsJoined("a camera map on the joined video route", joined, hardware, null, realLifeFile, false, null, null, 1, root, null, null);
                RejectsJoined("recovery-only on the joined video route", joined, hardware, null, null, true, realLifeFile, realLifeFile, 1, root, null, null);
            }
            finally
            {
                joinedCleanup.Dispose();
            }

            // The window that is built takes no lease and makes no SDK Agent life.
            window = NewWpdWindow(root, rig);
            window.Show();
            var fields = BindingFlags.NonPublic | BindingFlags.Instance;
            Check.True(typeof(MainWindow).GetField("_sessionLease", fields)!.GetValue(window) is null, "a window on a test root takes no session lease");
            Check.True(typeof(MainWindow).GetField("_dualAgentLifecycle", fields)!.GetValue(window) is null, "a window on a test root makes no SDK Agent life");
            var shell = (OperatorShellViewModel)window.DataContext;
            Check.True(shell.IsWpdRoute && shell.IsHardwareDualEnvironment, "it is the live-only route in the hardware environment");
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

    private sealed class ShownTexts
    {
        /// <summary>Text a person reads on the window now (text blocks, text boxes, the window title).</summary>
        public List<string> Texts { get; } = [];

        /// <summary>Spoken names, help texts and tool tips of what is on screen.</summary>
        public List<string> Names { get; } = [];

        /// <summary>Headers, tool tips and spoken names of the menu entries that are offered (a closed menu has its
        /// entries in the logical tree only).</summary>
        public List<string> MenuTexts { get; } = [];
    }

    /// <summary>
    /// Gathers every text of the window that a person can see: the visible part of the visual tree, in any state of
    /// the overlays (a text under an overlay counts, as the person sees it through the scrim), and the menu entries
    /// that are offered.
    /// </summary>
    private static ShownTexts CollectShownTexts(MainWindow window)
    {
        window.UpdateLayout();
        var shown = new ShownTexts();
        void Add(List<string> into, string? text)
        {
            if (!string.IsNullOrWhiteSpace(text))
            {
                into.Add(text);
            }
        }

        void Walk(DependencyObject node)
        {
            if (node is UIElement { IsVisible: false })
            {
                return;
            }

            switch (node)
            {
                case TextBlock textBlock:
                    Add(shown.Texts, textBlock.Text);
                    break;
                case TextBox textBox:
                    Add(shown.Texts, textBox.Text);
                    break;
            }

            if (node is FrameworkElement element)
            {
                Add(shown.Names, System.Windows.Automation.AutomationProperties.GetName(element));
                Add(shown.Names, System.Windows.Automation.AutomationProperties.GetHelpText(element));
                if (ToolTipService.GetToolTip(element) is string tip)
                {
                    Add(shown.Names, tip);
                }
            }

            if (node is Visual)
            {
                for (var index = 0; index < VisualTreeHelper.GetChildrenCount(node); index++)
                {
                    Walk(VisualTreeHelper.GetChild(node, index));
                }
            }
        }

        Add(shown.Texts, window.Title);
        Walk(window);

        void AddMenu(ItemsControl parent)
        {
            foreach (var item in parent.Items.OfType<MenuItem>().Where(item => item.Visibility == Visibility.Visible))
            {
                Add(shown.MenuTexts, item.Header as string);
                Add(shown.MenuTexts, System.Windows.Automation.AutomationProperties.GetName(item));
                if (item.ToolTip is string tip)
                {
                    Add(shown.MenuTexts, tip);
                }

                AddMenu(item);
            }
        }

        foreach (var menu in OverlayReach.LogicalDescendants<Menu>(window).Where(menu => menu.IsVisible))
        {
            AddMenu(menu);
        }

        return shown;
    }

    private static void RequireNoInnerWords(string name, string text)
    {
        foreach (var word in InnerWordsNotShownOnTheWpdRoute)
        {
            Check.False(text.Contains(word, StringComparison.OrdinalIgnoreCase), $"{name} must not say '{word}': {text}");
        }

        Check.False(Regex.IsMatch(text, "[0-9a-fA-F]{16,}"), $"{name} must not show an identifier: {text}");
    }

    /// <summary>
    /// The real window of the WPD route, built as the product builds it, over roots that hold records of earlier
    /// captures: in each state, no text a person can see says a word of the other routes' inner vocabulary, claims a
    /// check that was not made, or shows an identifier of an earlier capture.
    /// </summary>
    internal static async Task RunWindowTextAsync()
    {
        var root = Path.Combine(Path.GetTempPath(), "A0-WpdText-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        MainWindow? window = null;
        try
        {
            await SeedRecordsOfEarlierCapturesAsync(root);
            var rig = Rig.Create(["CAM-A", "CAM-B"], runLoop: false, realDecoder: true);
            rig.Client.RealJpeg = true;
            window = NewWpdWindow(root, rig);
            window.Show();
            var shell = (OperatorShellViewModel)window.DataContext;
            await WaitForAsync(
                () => rig.Host.EnsureCalls == 1 && shell.WpdLiveStage!.Panes.Count == 2 && shell.UiState == OperatorUiState.AwaitingSafetyAck,
                "the Agent is started, the panes are built and the consent is asked for");

            void RequireNothingWrongIsShown(string when)
            {
                var shown = CollectShownTexts(window!);
                Check.True(shown.Texts.Count >= 25, $"{when}: the walk reached the texts of the window (found {shown.Texts.Count})");
                Check.True(shown.MenuTexts.Count >= 8, $"{when}: the walk reached the menu entries (found {shown.MenuTexts.Count})");
                Check.True(shown.Texts.Contains(OperatorShellViewModel.WpdLiveOnlyBanner), $"{when}: the status chip is on screen");
                Check.True(shown.Texts.Contains(OperatorShellViewModel.WpdStatusBarText), $"{when}: the bottom band says there is no capture");
                Check.True(shown.Texts.Contains(OperatorShellViewModel.WpdCameraRowText), $"{when}: the camera rows say nothing was checked");
                // The records of earlier captures reached the window: their counts are on screen and in the technical
                // detail. Without this the walk would pass over an empty root as well.
                Check.True(
                    shown.Texts.Contains(OperatorShellViewModel.BuildWpdRecordsText(1, 1)),
                    $"{when}: the counts of the earlier records are on screen");
                Check.True(
                    shell.TechnicalDetail.Contains("earlier incomplete captures on record: 1", StringComparison.Ordinal),
                    $"{when}: the earlier incomplete capture was read: {shell.TechnicalDetail}");
                Check.False(shown.Texts.Contains("Blocker") || shown.Texts.Contains("Caution"), $"{when}: no English severity tag");
                foreach (var text in shown.Texts)
                {
                    RequireOrdinaryWords($"{when}: a text on screen", text);
                }

                foreach (var text in shown.Names)
                {
                    RequireNoInnerWords($"{when}: a spoken name or tool tip of what is on screen", text);
                }

                foreach (var text in shown.MenuTexts)
                {
                    RequireNoInnerWords($"{when}: a menu entry", text);
                }
            }

            RequireNothingWrongIsShown("at the start, with the consent overlay");

            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            RequireNothingWrongIsShown("after the agreement");

            rig.Client.GoLive();
            await shell.WpdLiveStage!.PollOnceAsync();
            Check.Equal(WpdLiveStagePhase.Live, shell.WpdLiveStage.Phase);
            RequireNothingWrongIsShown("while live");
            Check.Equal(0, rig.Client.Presses.Count);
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

    private static MainWindow NewWpdWindow(string root, Rig rig) =>
        new(root, rig.Host, rig.Options)
        {
            Left = -10000,
            Top = -10000,
            ShowActivated = false,
            ShowInTaskbar = false,
        };

    /// <summary>
    /// Renders the real window of the WPD route (built as the product builds it) in three states to
    /// "&lt;name&gt;-1.png" (at the start, with the consent overlay), "-2.png" (after the agreement, nothing pressed)
    /// and "-3.png" (a fake client that is live; nothing pressed). The pictures are made here, with real JPEG
    /// encoding, and say that they are test pictures.
    /// </summary>
    internal static async Task RenderShotAsync(string outputPath)
    {
        var root = Path.Combine(Path.GetTempPath(), "A0-WpdLiveShot-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        var rig = Rig.Create(["CAM-A", "CAM-B"], runLoop: false, realDecoder: true);
        rig.Client.RealJpeg = true;
        MainWindow? window = null;
        try
        {
            window = NewWpdWindow(root, rig);
            window.Show();
            var shell = (OperatorShellViewModel)window.DataContext;
            await WaitForAsync(
                () => rig.Host.EnsureCalls == 1 && shell.WpdLiveStage!.Panes.Count == 2 && shell.UiState == OperatorUiState.AwaitingSafetyAck,
                "the panes are built and the consent is asked for");
            var stem = Path.Combine(
                Path.GetDirectoryName(Path.GetFullPath(outputPath))!,
                Path.GetFileNameWithoutExtension(outputPath));

            await Task.Delay(500);
            RenderCanvas(window, stem + "-1.png");

            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            await Task.Delay(500);
            RenderCanvas(window, stem + "-2.png");

            rig.Client.GoLive();
            await shell.WpdLiveStage!.PollOnceAsync();
            await WaitForAsync(() => shell.WpdLiveStage.Panes.All(pane => pane.IsLive), "both panes are live");
            await Task.Delay(1500);
            RenderCanvas(window, stem + "-3.png");
            Check.Equal(0, rig.Client.Presses.Count);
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

    // ---- helpers --------------------------------------------------------------------------------

    private static Task PressAsync(WpdLiveStageViewModel stage) => ((AsyncRelayCommand)stage.PrimaryActionCommand).ExecuteAsync(null);

    private static WpdFrameResult Frame(int width, int height, byte[] jpeg, string alias = "CAM-A", int number = 1) =>
        new() { CameraAlias = alias, FrameNumber = number, Width = width, Height = height, Jpeg = jpeg };

    /// <summary>A header that names a size: start, one application segment, one start-of-frame segment, end.</summary>
    private static byte[] Jpeg(int width, int height, int fillBytes = 0)
    {
        var bytes = new List<byte> { 0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x04, 0x4A, 0x46 };
        bytes.AddRange(Enumerable.Repeat((byte)0xFF, fillBytes));
        bytes.AddRange([
            0xFF, 0xC0, 0x00, 0x0B, 0x08,
            (byte)(height >> 8), (byte)height, (byte)(width >> 8), (byte)width,
            0x01, 0x01, 0x11, 0x00,
            0xFF, 0xD9,
        ]);
        return bytes.ToArray();
    }

    /// <summary>A real JPEG of a plain picture, encoded here. It carries a label that says it is a test picture.</summary>
    private static byte[] RealJpeg(string alias, int number, int width = 640, int height = 427)
    {
        var visual = new DrawingVisual();
        using (var context = visual.RenderOpen())
        {
            var hue = alias == "CAM-A" ? Color.FromRgb(30, 70, 120) : Color.FromRgb(30, 105, 80);
            context.DrawRectangle(
                new LinearGradientBrush(hue, Color.FromRgb(15, 20, 28), 35),
                null,
                new Rect(0, 0, width, height));
            var grid = new Pen(new SolidColorBrush(Color.FromArgb(70, 255, 255, 255)), 1);
            for (var x = 0; x <= width; x += 64)
            {
                context.DrawLine(grid, new Point(x, 0), new Point(x, height));
            }

            for (var y = 0; y <= height; y += 64)
            {
                context.DrawLine(grid, new Point(0, y), new Point(width, y));
            }

            var label = new FormattedText(
                $"{alias}  test picture  frame {number}",
                System.Globalization.CultureInfo.InvariantCulture,
                FlowDirection.LeftToRight,
                new Typeface("Segoe UI"),
                26,
                Brushes.White,
                1.0);
            context.DrawText(label, new Point(20, height - 56));
        }

        var target = new RenderTargetBitmap(width, height, 96, 96, PixelFormats.Pbgra32);
        target.Render(visual);
        var encoder = new JpegBitmapEncoder { QualityLevel = 85 };
        encoder.Frames.Add(BitmapFrame.Create(target));
        using var stream = new MemoryStream();
        encoder.Save(stream);
        return stream.ToArray();
    }

    private sealed class CameraScript
    {
        public WpdCameraState State { get; set; } = WpdCameraState.Stopped;

        public int FrameCount { get; set; }

        public int AgeMs { get; set; } = 40;

        public string Failure { get; set; } = string.Empty;

        /// <summary>The newest frame number. 0 when there is none.</summary>
        public int FrameNumber { get; set; }
    }

    private sealed class FakeClient : IWpdCameraAgentClient
    {
        private readonly List<string> _aliases;

        public FakeClient(IReadOnlyList<string> aliases)
        {
            _aliases = [.. aliases];
            foreach (var alias in aliases)
            {
                Cameras[alias] = new CameraScript();
            }
        }

        public Dictionary<string, CameraScript> Cameras { get; } = new(StringComparer.Ordinal);

        public List<string> Log { get; } = [];

        public List<WpdPress> Presses { get; } = [];

        public bool IsDistrusted { get; set; }

        public IReadOnlyList<string> RegisteredAliases => _aliases;

        public Func<Exception?>? StateFault { get; set; }

        public Func<WpdPress, Exception?>? PressFault { get; set; }

        public Func<string, Exception?>? FrameFault { get; set; }

        public Func<string, WpdFrameResult>? FrameOverride { get; set; }

        public bool StartLiveRefused { get; set; }

        /// <summary>When true, any fault this client throws also marks it distrusted, as the real client does for a broken answer.</summary>
        public bool FaultMarksDistrusted { get; set; }

        /// <summary>When set, a stop waits for it before it is answered.</summary>
        public TaskCompletionSource? StopHold { get; set; }

        public int StopHoldEntered { get; private set; }

        public string StartDisallowedReason { get; set; } = string.Empty;

        public bool RealJpeg { get; set; }

        public void GoLive()
        {
            foreach (var camera in Cameras.Values)
            {
                camera.State = WpdCameraState.Live;
                camera.FrameCount = 1;
                camera.FrameNumber = 1;
            }
        }

        public void NextFrame()
        {
            foreach (var camera in Cameras.Values)
            {
                camera.FrameCount++;
                camera.FrameNumber++;
            }
        }

        public Task<WpdCameraAgentReply<WpdHelloResult>> HelloAsync(CancellationToken cancellationToken = default) =>
            Task.FromResult(WpdCameraAgentReply<WpdHelloResult>.Accepted(new WpdHelloResult
            {
                Stage = 1,
                Cameras = _aliases,
                Presses = WpdCameraAgentProtocol.PressNames.Required,
            }));

        public Task<WpdCameraAgentReply<WpdStateResult>> GetStateAsync(CancellationToken cancellationToken = default)
        {
            Log.Add("state");
            if (StateFault?.Invoke() is { } fault)
            {
                if (fault is HardwareProtocolViolationException || FaultMarksDistrusted)
                {
                    IsDistrusted = true;
                }

                throw fault;
            }

            var running = Cameras.Values.Any(camera =>
                camera.State is WpdCameraState.Starting or WpdCameraState.Live or WpdCameraState.Stopping);
            var startReason = running ? "ライブは動いています" : StartDisallowedReason;
            return Task.FromResult(WpdCameraAgentReply<WpdStateResult>.Accepted(new WpdStateResult
            {
                Cameras = _aliases.Select(alias =>
                {
                    var camera = Cameras[alias];
                    return new WpdCameraStatus
                    {
                        Alias = alias,
                        State = camera.State,
                        FrameCount = camera.FrameCount,
                        FrameAgeMs = camera.FrameCount == 0 ? null : camera.AgeMs,
                        FailureText = camera.State == WpdCameraState.Failed ? camera.Failure : string.Empty,
                    };
                }).ToArray(),
                Presses =
                [
                    new WpdPressStatus { Press = WpdPress.StartLive, Allowed = startReason.Length == 0, Reason = startReason },
                    new WpdPressStatus
                    {
                        Press = WpdPress.StopLive,
                        Allowed = running,
                        Reason = running ? string.Empty : "ライブは動いていません",
                    },
                ],
            }));
        }

        public async Task<WpdCameraAgentReply<WpdPressResult>> PressAsync(WpdPress press, CancellationToken cancellationToken = default)
        {
            Log.Add($"press:{press}");
            Presses.Add(press);
            if (PressFault?.Invoke(press) is { } fault)
            {
                if (fault is HardwareProtocolViolationException || FaultMarksDistrusted)
                {
                    IsDistrusted = true;
                }

                throw fault;
            }

            if (press == WpdPress.StopLive && StopHold is { } hold)
            {
                StopHoldEntered++;
                await hold.Task.ConfigureAwait(true);
            }

            if (press == WpdPress.StartLive && StartLiveRefused)
            {
                return WpdCameraAgentReply<WpdPressResult>.Refused(new WpdCameraAgentRefusal
                {
                    ResultCode = WpdCameraAgentProtocol.RefusalCodes.PressNotAllowed,
                    Detail = "Not allowed.",
                });
            }

            foreach (var camera in Cameras.Values)
            {
                if (press == WpdPress.StartLive)
                {
                    camera.State = WpdCameraState.Starting;
                }
                else
                {
                    camera.State = WpdCameraState.Stopped;
                    camera.FrameCount = 0;
                    camera.FrameNumber = 0;
                    camera.Failure = string.Empty;
                }
            }

            return WpdCameraAgentReply<WpdPressResult>.Accepted(
                new WpdPressResult { Press = press, PressId = new string('1', 32) });
        }

        public Task<WpdCameraAgentReply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default)
        {
            Log.Add($"frame:{cameraAlias}");
            if (FrameFault?.Invoke(cameraAlias) is { } fault)
            {
                if (fault is HardwareProtocolViolationException || FaultMarksDistrusted)
                {
                    IsDistrusted = true;
                }

                throw fault;
            }

            if (FrameOverride is { } over)
            {
                return Task.FromResult(WpdCameraAgentReply<WpdFrameResult>.Accepted(over(cameraAlias)));
            }

            var camera = Cameras[cameraAlias];
            if (camera.FrameNumber == 0)
            {
                return Task.FromResult(WpdCameraAgentReply<WpdFrameResult>.Refused(new WpdCameraAgentRefusal
                {
                    ResultCode = WpdCameraAgentProtocol.RefusalCodes.FrameUnavailable,
                    Detail = "No frame yet.",
                }));
            }

            var jpeg = RealJpeg ? WpdLiveStageContracts.RealJpeg(cameraAlias, camera.FrameNumber) : Jpeg(16, 16);
            return Task.FromResult(WpdCameraAgentReply<WpdFrameResult>.Accepted(
                RealJpeg
                    ? Frame(640, 427, jpeg, cameraAlias, camera.FrameNumber)
                    : Frame(16, 16, jpeg, cameraAlias, camera.FrameNumber)));
        }
    }

    private sealed class FakeHost : IWpdAgentHost
    {
        private readonly Func<FakeClient> _newClient;

        public FakeHost(Func<FakeClient> newClient)
        {
            _newClient = newClient;
            Client = newClient();
        }

        public FakeClient Client { get; private set; }

        public WpdAgentLifecyclePhase Phase { get; set; } = WpdAgentLifecyclePhase.Running;

        public long Generation { get; private set; } = 1;

        public string Message { get; set; } = string.Empty;

        public int? ExitCode { get; set; }

        public int EnsureCalls { get; private set; }

        public int ShutdownCalls { get; private set; }

        public Queue<WpdAgentStartResult> ScriptedStarts { get; } = new();

        /// <summary>When set, the next start throws it instead of answering.</summary>
        public Func<Exception?>? StartFault { get; set; }

        public WpdAgentShutdownResult ShutdownResult { get; set; } = new(true, string.Empty);

        public WpdAgentLifecycleSnapshot Snapshot => new(
            Phase, Generation, Client.Presses.Count > 0, Client.IsDistrusted, ExitCode, Message);

        public Task<WpdAgentStartResult> EnsureStartedAsync(CancellationToken cancellationToken = default)
        {
            EnsureCalls++;
            if (StartFault?.Invoke() is { } startFault)
            {
                throw startFault;
            }

            if (ScriptedStarts.Count > 0)
            {
                return Task.FromResult(ScriptedStarts.Dequeue());
            }

            if (Phase is WpdAgentLifecyclePhase.Exited or WpdAgentLifecyclePhase.StartFailed or WpdAgentLifecyclePhase.NotStarted)
            {
                Client = _newClient();
                Generation++;
                Phase = WpdAgentLifecyclePhase.Running;
                ExitCode = null;
                Message = string.Empty;
            }

            return Task.FromResult(WpdAgentStartResult.Started(Client));
        }

        public Task<WpdAgentShutdownResult> ShutdownAsync(CancellationToken cancellationToken = default)
        {
            ShutdownCalls++;
            return Task.FromResult(ShutdownResult);
        }
    }

    private sealed class Rig
    {
        private int _clockSeconds;

        public required FakeHost Host { get; init; }

        public required WpdLiveStageViewModel Stage { get; init; }

        public required WpdLiveStageOptions Options { get; init; }

        public FakeClient Client => Host.Client;

        public int DecodeCalls { get; private set; }

        public bool DecodeReturnsNull { get; set; }

        public static Rig Create(params string[] aliases) => Create(aliases, runLoop: false);

        public static Rig Create(string[] aliases, bool runLoop, bool realDecoder = false, bool shellPermits = true)
        {
            Rig? rig = null;
            var options = new WpdLiveStageOptions
            {
                RunPollLoop = runLoop,
                Delay = (_, token) => Task.Delay(1, token),
                UtcNow = () => DateTimeOffset.UnixEpoch.AddSeconds(rig!._clockSeconds++),
                FrameDecoder = realDecoder
                    ? null
                    : _ =>
                    {
                        rig!.DecodeCalls++;
                        return rig.DecodeReturnsNull ? null : FakeImage;
                    },
            };
            var host = new FakeHost(() => new FakeClient(aliases));
            rig = new Rig
            {
                Host = host,
                Options = options,
                Stage = new WpdLiveStageViewModel(host, options),
            };
            if (shellPermits)
            {
                // The stage starts blocked until the shell speaks. Most contracts are about the Agent, so the shell allows.
                rig.Stage.ApplyAvailability(OperatorActionDecision.Permit());
            }

            return rig;
        }
    }
}
