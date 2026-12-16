using System.IO;
using System.Windows;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The capture screen while the Live View runs with one body of the registered two (#460). The Agent says the body that was not found when the
// Live View started is stopped, and says why in its own sentences; the screen is not changed for it, so what is checked here is that the
// screen, given those answers, shows and sends what a person needs: the live body's picture and its own capture and AF presses, nothing for
// the body that is not there, and no press that needs both bodies. The states are the Agent's samples (state-live-one-camera-a and -b, the
// capture-of-one-camera answers one-camera-subset-camera-a and one-camera-subset), and the sentences below are the Agent's document's, pinned
// here so that a change of a sentence is a change of these lines. Nothing here touches a camera, a window or a real settings folder.
internal static partial class WpdCaptureStageContracts
{
    private const string OneBodyMissingRowText =
        "登録した 2 台のうち 1 台が見つからなかったので、見つかったカメラだけでライブを映しています。2 台で撮る時は、もう 1 台をつないでから、ライブを止めて、もう一度始めてください";

    private const string OneBodyJoinedStatusText = "カメラが 1 台だけなので、つないだ映像は作れません。カメラごとの表示で確かめてください";
    private const string OneBodyAbsentText = "このカメラは、ライブを始めた時に見つかりませんでした";
    private const string OneBodyTwoOnlyReason = "カメラが 1 台だけなので押せません。1 台で撮る時は、カメラごとの表示のボタンを使ってください";

    // The existing words of the setup screen for a Live View that is still running (the screen's own sentence, unchanged).
    private const string OneBodyStopLiveFirstText = "撮影の準備に戻り、左右のライブを止めてください";

    // The state, the capture-of-one-camera answer, the camera that is there, the one that is not, and the AF button of the side of each
    // (the first camera of the state is the left button, the second the right one).
    private sealed record OneBodyShape(string State, string Answer, string Present, string Absent, string PresentSide, string AbsentSide);

    private static readonly OneBodyShape[] OneBodyShapes =
    [
        new("state-live-one-camera-a", "one-camera-subset-camera-a", "CAM-A", "CAM-B", "Left", "Right"),
        new("state-live-one-camera-b", "one-camera-subset", "CAM-B", "CAM-A", "Right", "Left"),
    ];

    // The group alone (--wpd-one-body-live): it opens no window, so it can run while an operator app is open.
    public static async Task RunOneBodyLiveAsync()
    {
        await OneBodyPanesShowTheLiveBodyAndTheStoppedOneAsync();
        await OneBodyCaptureOneIsThePresentBodysOwnAsync();
        await OneBodyAfClickIsTakenOnTheLiveBodyOnlyAsync();
        await OneBodyAfButtonsFollowTheAgentsRowsAsync();
        await OneBodyCtrlFSendsToTheLiveBodyOnlyAsync();
        await OneBodyJoinedViewSaysWhyAndSendsNothingAsync();
        await OneBodyLiveCanBeStoppedAsync();
        await OneBodySetupScreenDoesNotOfferThePreparationAsync();
        OneBodySources();
    }

    private static string OneBodyAnswerButton(OneBodyShape shape) => OneButtonOf(OneAnswer(shape.Answer), shape.Present);

    // Each camera's own pane: the body that is there is Live with its picture, the other says it is stopped with no picture and no sentence of
    // failure; the pictures are asked for the live body only.
    private static async Task OneBodyPanesShowTheLiveBodyAndTheStoppedOneAsync()
    {
        foreach (var shape in OneBodyShapes)
        {
            var client = new OneFake { Answer = OneAnswer(shape.Answer) };
            var (stage, root) = AfStage(client);
            var asked = new List<string>();
            var frames = AfFrames();
            client.FrameFor = alias =>
            {
                asked.Add(alias);
                return frames(alias);
            };
            try
            {
                await OnePollAsync(client, stage, State(shape.State));
                var live = AfPane(stage, shape.Present);
                var stopped = AfPane(stage, shape.Absent);
                Check.True(live.IsLive && live.State == WpdLivePaneState.Live, $"{shape.State}: the body that is there is Live.");
                Check.Equal(WpdLiveStageText.LiveBadge, live.BadgeText);
                Check.True(live.IsImageVisible, $"{shape.State}: the live body shows its picture.");
                Check.True(stopped.State == WpdLivePaneState.Stopped && !stopped.IsLive, $"{shape.State}: the other body is stopped.");
                Check.Equal(WpdLiveStageText.StoppedBadge, stopped.BadgeText);
                Check.Equal(WpdLiveStageText.StoppedPlaceholder, stopped.PlaceholderText);
                Check.True(!stopped.IsImageVisible && !stopped.IsDetailVisible && stopped.DetailText.Length == 0 && stopped.FooterText.Length == 0,
                    $"{shape.State}: the stopped body shows no picture, no failure sentence and no last-received time.");
                Check.True(asked.SequenceEqual([shape.Present]), $"{shape.State}: a picture is asked for the live body only (asked: {string.Join(",", asked)}).");

                // A second read of the same state asks for no new picture (the frame count has not moved), and sends nothing.
                await OnePollAsync(client, stage, State(shape.State));
                Check.True(asked.SequenceEqual([shape.Present]), $"{shape.State}: a picture is asked for the live body only (asked: {string.Join(",", asked)}).");
                Check.Equal(0, client.Calls.Count);
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        Console.WriteLine("  wpd-one-body-live the pane of the body that is there is Live and the other one says it is stopped, with nothing asked for it");
    }

    // The capture of one camera is the Agent's answer for each camera: the live body has its button and may be pressed although the pair
    // capture is refused, the other has no button and no press. One press sends one CaptureOne for the live body with the serial of the state.
    private static async Task OneBodyCaptureOneIsThePresentBodysOwnAsync()
    {
        foreach (var shape in OneBodyShapes)
        {
            var client = new OneFake { Answer = OneAnswer(shape.Answer) };
            var (stage, root) = AfStage(client);
            try
            {
                var state = State(shape.State);
                Check.False(state.Capture.Allowed.Allowed, $"{shape.State}: the pair capture is refused in the state.");
                await OnePollAsync(client, stage, state);
                var live = AfPane(stage, shape.Present);
                var stopped = AfPane(stage, shape.Absent);
                Check.Equal(OneBodyAnswerButton(shape), live.OneCameraButtonText);
                Check.True(live.IsOneCameraButtonVisible, $"{shape.State}: the live body has its button.");
                Check.Equal(string.Empty, live.OneCameraReason);
                Check.True(stage.OneCameraCommand.CanExecute(shape.Present), $"{shape.State}: the live body's button can be pressed.");
                Check.Equal(string.Empty, stopped.OneCameraButtonText);
                Check.False(stopped.IsOneCameraButtonVisible, $"{shape.State}: the body that is not there has no button.");
                Check.False(stage.OneCameraCommand.CanExecute(shape.Absent), $"{shape.State}: the body that is not there cannot be pressed.");

                // A press for the body that is not there is not sent.
                stage.OneCameraCommand.Execute(shape.Absent);
                await OneSettleAsync();
                Check.Equal(0, client.OnePresses.Count);

                stage.OneCameraCommand.Execute(shape.Present);
                await OneSettleAsync();
                Check.True(client.OnePresses.SequenceEqual([(shape.Present, state.Placement.Serial)]),
                    $"{shape.State}: one press sends one CaptureOne for the live body, with the serial of the state.");
                Check.Equal(0, client.Calls.Count);
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        Console.WriteLine("  wpd-one-body-live the capture of one camera is for the body that is there, whatever the pair capture says");
    }

    // The click on a picture to move the AF frame is taken on the live body and not on the other, which has no picture and no frame.
    private static async Task OneBodyAfClickIsTakenOnTheLiveBodyOnlyAsync()
    {
        foreach (var shape in OneBodyShapes)
        {
            var client = new BothFake { Answer = OneAnswer(shape.Answer), AfAnswerValue = AfAnswer("af-area-ready") };
            var (stage, root) = AfStage(client);
            try
            {
                await OnePollAsync(client, stage, State(shape.State));
                Check.True(AfCanClick(stage, shape.Present), $"{shape.State}: a click on the live body's picture is taken.");
                Check.False(AfCanClick(stage, shape.Absent), $"{shape.State}: a click on the body that is not there is not taken.");
                AfRequireNothingShown(AfPane(stage, shape.Absent), $"for the body that was not found ({shape.State})");
                AfClick(stage, shape.Absent, 100, 100);
                await OneSettleAsync();
                Check.Equal(0, client.AfPressesMade.Count);
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        Console.WriteLine("  wpd-one-body-live the AF click is taken on the live body and not on the body that is not there");
    }

    // The three AF buttons follow the Agent's rows: the live body's button sends, the other's says why not with the Agent's sentence, and the
    // button of both is pressable because one row allows it.
    private static async Task OneBodyAfButtonsFollowTheAgentsRowsAsync()
    {
        foreach (var shape in OneBodyShapes)
        {
            var ctx = await FocusStageAsync(State(shape.State));
            try
            {
                var (stage, client, _, _) = ctx;
                Check.True(stage.AfOneCommand.CanExecute(shape.PresentSide), $"{shape.State}: the live body's AF button can be pressed.");
                Check.False(stage.AfOneCommand.CanExecute(shape.AbsentSide), $"{shape.State}: the AF button of the body that is not there cannot.");
                var presentHelp = shape.PresentSide == "Left" ? stage.AfLeftHelp : stage.AfRightHelp;
                var absentHelp = shape.AbsentSide == "Left" ? stage.AfLeftHelp : stage.AfRightHelp;
                var absentTip = shape.AbsentSide == "Left" ? stage.AfLeftToolTip : stage.AfRightToolTip;
                var absentName = shape.AbsentSide == "Left" ? stage.AfLeftName : stage.AfRightName;
                Check.Equal(string.Empty, presentHelp);
                Check.Equal(OneBodyAbsentText, absentHelp);
                Check.Equal(OneBodyAbsentText, absentTip);
                Check.Equal(WpdCaptureStageViewModel.AfOneNameText(shape.AbsentSide, shape.Absent), absentName);
                Check.True(stage.AfLeftVisibility == Visibility.Visible && stage.AfRightVisibility == Visibility.Visible,
                    $"{shape.State}: both buttons keep their places.");

                // The button of both is the key's command: one row allows it, so it can be pressed and has no reason.
                Check.True(stage.AfBothCommand.CanExecute(null), $"{shape.State}: the button of both cameras can be pressed with one row allowed.");
                Check.Equal(string.Empty, stage.AfBothHelp);

                stage.AfOneCommand.Execute(shape.AbsentSide);
                await FocusSettleAsync();
                FocusSentAre(client, $"{shape.State}: the press for the body that is not there sends nothing.");
                Check.Equal(0, client.Calls.Count);

                stage.AfOneCommand.Execute(shape.PresentSide);
                await FocusSettleAsync();
                FocusSentAre(client, $"{shape.State}: the live body's AF button sends one press to it.", shape.Present);
                Check.True(client.Calls.SequenceEqual([(WpdV3Press.AutoFocus, -1)]), $"{shape.State}: one AutoFocus and nothing else was sent.");
            }
            finally
            {
                FocusDone(ctx);
            }
        }

        Console.WriteLine("  wpd-one-body-live the AF buttons: the live body sends, the other says why not in the Agent's words");
    }

    // Ctrl+F sends to the cameras the Agent allows: the live body alone, and it ends there without waiting for a second camera.
    private static async Task OneBodyCtrlFSendsToTheLiveBodyOnlyAsync()
    {
        foreach (var shape in OneBodyShapes)
        {
            var ctx = await FocusStageAsync(State(shape.State));
            try
            {
                var (stage, client, _, _) = ctx;
                Check.True(stage.FocusAtFramesCommand.CanExecute(null), $"{shape.State}: Ctrl+F is available with one row allowed.");
                await FocusWithinAsync(FocusCmd(stage).ExecuteAsync(null), $"{shape.State}: Ctrl+F ends with the one camera it sends to.");
                FocusSentAre(client, $"{shape.State}: Ctrl+F sends to the live body only.", shape.Present);
                Check.True(client.Calls.SequenceEqual([(WpdV3Press.AutoFocus, -1)]), $"{shape.State}: one AutoFocus and nothing else was sent.");
                Check.Equal(string.Empty, stage.Notice);
            }
            finally
            {
                FocusDone(ctx);
            }
        }

        Console.WriteLine("  wpd-one-body-live Ctrl+F sends to the live body only and ends without waiting for a second camera");
    }

    // The joined view: the capture, the estimate, the hand steps and the return to the automatic position cannot be pressed and say the
    // Agent's one sentence; the joined picture is not asked for; the composite rows say why there is none; the preparation area shows the Agent's
    // cameraMissing row; the place of the picture says nothing.
    private static async Task OneBodyJoinedViewSaysWhyAndSendsNothingAsync()
    {
        foreach (var shape in OneBodyShapes)
        {
            var client = new OneFake { Answer = OneAnswer(shape.Answer) };
            var (stage, root) = AfStage(client, perCamera: false);
            try
            {
                var state = State(shape.State);
                await OnePollAsync(client, stage, state);
                Check.True(stage.IsJoinedView, $"{shape.State}: the joined view is the one shown.");
                Check.Equal(0, client.CompositeReads);

                Check.False(stage.CaptureCommand.CanExecute(null), $"{shape.State}: the pair capture cannot be pressed.");
                Check.Equal(OneBodyTwoOnlyReason, stage.CaptureReason);
                Check.False(stage.AutoAdjustCommand.CanExecute(null), $"{shape.State}: the estimate cannot be pressed.");
                Check.Equal(OneBodyTwoOnlyReason, stage.AutoAdjustReason);
                Check.True(stage.HasAutoAdjustReason, $"{shape.State}: the estimate button says why.");
                Check.Equal(OneBodyTwoOnlyReason, stage.StepReason);
                Check.True(stage.HasStepReason, $"{shape.State}: the position arrows say why.");
                Check.False(stage.ShowReturnToAutomatic, $"{shape.State}: the return to the automatic position is not offered.");
                Check.False(stage.AutomaticCommand.CanExecute(null), $"{shape.State}: the return to the automatic position cannot be pressed.");

                // Nothing is sent by pressing what cannot be pressed.
                await ((AsyncRelayCommand)stage.CaptureCommand).ExecuteAsync(null);
                await ((AsyncRelayCommand)stage.AutoAdjustCommand).ExecuteAsync(null);
                Check.Equal(0, client.Calls.Count);

                // The joined picture's place is a sentence of the composite rows, not a picture and not a wait row.
                Check.True(stage.CompositeRows.Select(row => row.Kind).SequenceEqual(["unconfirmed", "status"]), $"{shape.State}: the composite rows are the unconfirmed row and the status row.");
                Check.Equal(OneBodyJoinedStatusText, stage.CompositeRows[1].Text);
                Check.False(stage.HasLivePlaceholder, $"{shape.State}: the place of the joined picture holds no wait row.");
                Check.Equal(string.Empty, stage.LivePlaceholderText);

                // The preparation area shows the Agent's row as it came.
                Check.True(stage.CaptureRows.Select(row => row.Kind).SequenceEqual(["cameraMissing"]), $"{shape.State}: the capture rows are the one cameraMissing row.");
                Check.Equal(OneBodyMissingRowText, stage.CaptureRows[0].Text);
                Check.True(ReferenceEquals(stage.CaptureRows, stage.CaptureRows), $"{shape.State}: the rows are the state's, not made again at each read.");
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        Console.WriteLine("  wpd-one-body-live the joined view: the pair presses say the one sentence, no picture is asked for, the rows say why");
    }

    // The Live View can be stopped (the way to bring the second body in), and the screen's wording is the one it always has.
    private static async Task OneBodyLiveCanBeStoppedAsync()
    {
        foreach (var shape in OneBodyShapes)
        {
            var client = new OneFake { Answer = OneAnswer(shape.Answer) };
            var (stage, root) = AfStage(client, perCamera: false);
            try
            {
                await OnePollAsync(client, stage, State(shape.State));
                Check.Equal("ライブを止める", stage.LiveAction);
                Check.True(stage.LiveCommand.CanExecute(null), $"{shape.State}: the Live View can be stopped.");
                stage.LiveCommand.Execute(null);
                await OneSettleAsync();
                Check.True(client.Calls.SequenceEqual([(WpdV3Press.StopLive, -1)]), $"{shape.State}: one StopLive was sent.");
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        Console.WriteLine("  wpd-one-body-live the Live View with one body can be stopped");
    }

    // The setup screen: the preparation of the recording destination needs every camera stopped, so it is not offered while one body is live,
    // and the screen says to stop the Live View, as it does for two live bodies.
    private static async Task OneBodySetupScreenDoesNotOfferThePreparationAsync()
    {
        foreach (var shape in OneBodyShapes)
        {
            var client = new FakeClient();
            client.FrameFor = AfFrames();
            client.AcceptHello();
            var root = Directory.CreateTempSubdirectory("a0-wpd-one-body-live-");
            var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
            stage.SetScreenAllowsActions(true);
            try
            {
                var state = State(shape.State);
                await stage.ApplyStateAsync(state);
                stage.OpenSettingsCommand.Execute(null);
                client.States.Enqueue(state with { });
                client.PreparationStates.Enqueue(Preparation(WpdV3RecordingDestinationPreparationStatus.Idle, allowed: true));
                await stage.PollOnceAsync();
                Check.True(stage.ShowRecordingDestinationPreparation, $"{shape.State}: the Agent offers the preparation.");
                Check.False(stage.PrepareRecordingDestinationCommand.CanExecute(null), $"{shape.State}: it cannot be pressed while one body is live.");
                Check.Equal(OneBodyStopLiveFirstText, stage.RecordingDestinationPreparationReason);
                Check.Equal(0, client.Calls.Count);
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        Console.WriteLine("  wpd-one-body-live the preparation of the recording destination is not offered while one body is live");
    }

    // The screen holds none of the sentences and no copy of the row's kind: they are the Agent's, and the screen was not changed for this.
    private static void OneBodySources()
    {
        var model = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdCaptureStageViewModel.cs"));
        var pane = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdLivePaneViewModel.cs"));
        var window = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"));
        foreach (var fragment in new[]
                 {
                     "見つかったカメラだけでライブを映しています", "つないだ映像は作れません", "ライブを始めた時に見つかりませんでした",
                     "カメラが 1 台だけなので押せません", "cameraMissing",
                 })
        {
            Check.False(
                model.Contains(fragment, StringComparison.Ordinal) || pane.Contains(fragment, StringComparison.Ordinal) ||
                window.Contains(fragment, StringComparison.Ordinal),
                $"The screen holds no copy of \"{fragment}\".");
        }

        Console.WriteLine("  wpd-one-body-live the screen holds none of the Agent's sentences");
    }
}
