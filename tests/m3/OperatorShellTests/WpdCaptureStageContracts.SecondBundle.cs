using System.IO;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The sentences and buttons of the screen that the second #453 bundle changes, in the view model (no window). Every sentence below is the one
// in the table the owner is shown; a check compares the text itself, not the constant that holds it. Nothing here sends a press that a
// person did not make, and the checks of files send nothing to the Agent.
internal static partial class WpdCaptureStageContracts
{
    // The group alone (--wpd-second-bundle): it opens no window, so it can run while an operator app is open.
    public static Task RunSecondBundleAsync() => SecondBundleAllAsync();

    // The whole group, also called from RunWindowAsync with one line.
    private static async Task SecondBundleAllAsync()
    {
        SecondBundleSentencesAreTheTableOnes();
        await SecondBundleRefusedAndUnconfirmedPressesSayWhatToDoAsync();
        await SecondBundleRecheckChecksAgainOnAPressAsync();
        await SecondBundleRetakeWithoutAnAnswerSaysItsOwnWordsAsync();
        await SecondBundleSecondFocusNotSentIsSaidAsync();
        await SecondBundleOutputDoneAndTheExportOfATakenNameAsync();
        await SecondBundleLiveActionNamesTheCaptureStopAsync();
        await SecondBundleLiveButtonAcknowledgesAFailureAsync();
        await SecondBundleSettingsOpensTheCalibrationPageAsync();
        SecondBundleSources();
    }

    // The sentences of the table, character for character.
    private static void SecondBundleSentencesAreTheTableOnes()
    {
        Check.Equal("操作の結果を確かめられませんでした。画面の表示が変わるまで数秒待ち、変わらなければもう一度押してください",
            WpdCaptureStageViewModel.UnconfirmedOperation);
        Check.Equal("この操作は受け付けられませんでした。表示が変わるのを待ってから、もう一度押してください",
            WpdCaptureStageViewModel.OperationRefused);
        Check.Equal("合成画像を確かめられませんでした。［もう一度確かめる］を押すか、［撮り直す］で撮り直してください",
            WpdCaptureStageViewModel.ReviewUnavailable);
        Check.Equal("［撮り直す］の結果を確かめられませんでした。ライブが始まらない時は［ライブを始める］を押してください",
            WpdCaptureStageViewModel.RetakeUnconfirmed);
        Check.Equal("この結果は出力済みです。もう 1 枚残す時は［書き出す］を使ってください", WpdCaptureStageViewModel.OutputDoneText);
        Check.Equal("同じ名前のファイルがあります。上書きはしません。別の名前を選んで、もう一度［書き出す］を押してください",
            WpdCaptureStageViewModel.ExportNameTakenText);
        Check.Equal("カメラの状態を確認し、撮影の準備画面で止めを解いてください", WpdCaptureStageViewModel.ReleaseHoldInstruction);
        // The sentences the owner approved on 2026-12-15 (#456), character for character.
        Check.Equal("手直しした画像を確かめられませんでした。前の画像のまま［出力する］か、［撮り直す］を押してください",
            WpdCaptureStageViewModel.ReviewNewVersionUnavailable);
        Check.Equal("この合成画像を採用できず、出力していません。もう一度［出力する］を押してください", WpdCaptureStageViewModel.ReviewNotAdoptedText);
        Check.Equal("［PCへ取り込む準備］の結果を確かめられませんでした。もう一度押すには、アプリを閉じて開き直してください",
            WpdCaptureStageViewModel.RecordingDestinationUnconfirmed);
        Check.Equal("このカメラの写真を確かめられなかったため、表示していません。要る時は［撮り直す］で撮り直してください",
            WpdCaptureStageViewModel.OneCameraUnconfirmed);
        Check.Equal("撮影を止める記録が読めないため、準備できません。技術担当へ知らせてください", WpdCaptureStageViewModel.HoldRecordUnreadableText);
        Check.Equal("同じ名前のファイルがあります。上書きはしません。接頭辞か接尾辞を変えて、もう一度［出力する］を押してください",
            WpdExportNamingViewModel.NameTakenByDateTimeText);
        Check.Equal("このフォルダには出力できません。アプリとカメラ用のプログラムが使う記録や設定のフォルダです。ほかのフォルダを選んでください",
            WpdExportNamingViewModel.OwnFolderText);
        Check.Equal("このフォルダには書き出せません。アプリとカメラ用のプログラムが使う記録や設定のフォルダです。ほかのフォルダを選んでください",
            WpdExportNamingViewModel.OwnFolderExportText);
        Check.Equal("撮影を止める", WpdCaptureStageViewModel.LiveActionStopCapture);
        Check.Equal("CAM-B の AF は送りませんでした。ピントを確かめ、要るならもう一度 Ctrl+F を押してください",
            WpdCaptureStageViewModel.FocusNotSentText("CAM-B"));
        Check.Equal("出力しました: A0_0001.jpg", WpdCaptureStageViewModel.OutputDoneNotice("A0_0001.jpg"));
        Console.WriteLine("  wpd-second-bundle the sentences are the ones of the table");
    }

    // A press that was refused without a sentence of the Agent, and a press whose answer did not come, say what a person does next.
    private static async Task SecondBundleRefusedAndUnconfirmedPressesSayWhatToDoAsync()
    {
        var refused = await FocusStageAsync(FocusState());
        try
        {
            refused.Client.OnFocus = _ => new WpdV3Refusal
            {
                ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.AgentFailure,
                Detail = "test detail",
            };
            await FocusWithinAsync(FocusCmd(refused.Stage).ExecuteAsync(null), "A refused first press ends the run.");
            Check.Equal("この操作は受け付けられませんでした。表示が変わるのを待ってから、もう一度押してください", refused.Stage.Notice);
        }
        finally
        {
            FocusDone(refused);
        }

        var failed = await FocusStageAsync(FocusState());
        try
        {
            failed.Client.FocusFailure = alias => alias == "CAM-A" ? new IOException("test press failure") : null;
            await FocusWithinAsync(FocusCmd(failed.Stage).ExecuteAsync(null), "A press that has no answer ends the run.");
            Check.Equal("操作の結果を確かめられませんでした。画面の表示が変わるまで数秒待ち、変わらなければもう一度押してください",
                failed.Stage.Notice);
            Check.False(failed.Stage.Notice.Contains("AF は送りませんでした", StringComparison.Ordinal),
                "The first camera's own failure is not the sentence about the second camera.");
        }
        finally
        {
            FocusDone(failed);
        }

        Console.WriteLine("  wpd-second-bundle a refused press and a press without an answer say what to do next");
    }

    // The button that checks the composite again is offered while the sentence that says it was not checked is shown. A press puts the count
    // of the automatic checks back, checks once from the files the screen holds, and sends nothing to the Agent.
    private static async Task SecondBundleRecheckChecksAgainOnAPressAsync()
    {
        // A press that fails again leaves the button, and the checks of the next state reads follow it.
        var client = new AdjustFake();
        var decoded = new List<byte[]>();
        var (stage, root, clock, first) = AdjustStage(client, bytes =>
        {
            decoded.Add(bytes);
            return PictureOf(bytes);
        });
        client.Answer = AdjustAnswerFor(first.Capture.Result!);
        FileStream? held = null;
        try
        {
            Check.False(stage.ShowRecheckReview || stage.RecheckReviewCommand.CanExecute(null), "With no result there is nothing to check again.");
            held = ResultVerifyHoldLock(root);
            await stage.ApplyStateAsync(first);
            Check.True(stage.ShowRecheckReview && stage.RecheckReviewCommand.CanExecute(null), "The button is offered with the sentence.");
            Check.Equal(WpdCaptureStageViewModel.ReviewUnavailable, stage.Notice);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.True(stage.ShowRecheckReview, "The button stays after the automatic checks have ended.");

            await ((AsyncRelayCommand)stage.RecheckReviewCommand).ExecuteAsync(null);
            Check.True(stage.ShowRecheckReview && stage.Notice == WpdCaptureStageViewModel.ReviewUnavailable &&
                       !stage.OutputCommand.CanExecute(null) && decoded.Count == 0,
                "A check that fails again leaves the composite unchecked, the sentence and the button.");

            held.Dispose();
            held = null;
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.True(stage.OutputCommand.CanExecute(null) && decoded.Count == 1, "The press put the count back, so the next state read checked it.");
            Check.Equal(string.Empty, stage.Notice);
            Check.False(stage.ShowRecheckReview || stage.RecheckReviewCommand.CanExecute(null), "The button goes with the sentence.");
            Check.Equal(0, client.Calls.Count);
            Check.Equal(0, client.AdjustPresses.Count);
        }
        finally
        {
            held?.Dispose();
            stage.Close();
            root.Delete(recursive: true);
        }

        // A press once the record can be read again checks the composite and offers the output at once.
        var second = new AdjustFake();
        var secondDecoded = new List<byte[]>();
        var (stageTwo, rootTwo, clockTwo, firstTwo) = AdjustStage(second, bytes =>
        {
            secondDecoded.Add(bytes);
            return PictureOf(bytes);
        });
        second.Answer = AdjustAnswerFor(firstTwo.Capture.Result!);
        try
        {
            held = ResultVerifyHoldLock(rootTwo);
            await stageTwo.ApplyStateAsync(firstTwo);
            await AdjustPollAfterAsync(clockTwo, TimeSpan.FromSeconds(1), second, stageTwo, firstTwo);
            await AdjustPollAfterAsync(clockTwo, TimeSpan.FromSeconds(1), second, stageTwo, firstTwo);
            held.Dispose();
            held = null;
            await AdjustPollAfterAsync(clockTwo, TimeSpan.FromSeconds(1), second, stageTwo, firstTwo);
            Check.True(!stageTwo.OutputCommand.CanExecute(null) && secondDecoded.Count == 0, "Three checks were made, and no more by themselves.");

            await ((AsyncRelayCommand)stageTwo.RecheckReviewCommand).ExecuteAsync(null);
            Check.True(stageTwo.OutputCommand.CanExecute(null) && secondDecoded.Count == 1, "The press checked the composite and the output is offered.");
            Check.Equal(string.Empty, stageTwo.Notice);
            Check.False(stageTwo.ShowRecheckReview, "Nothing is left to check again.");
            Check.Equal(0, second.Calls.Count);
            Check.Equal(0, second.AdjustPresses.Count);
        }
        finally
        {
            held?.Dispose();
            stageTwo.Close();
            rootTwo.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-second-bundle the button checks the composite again from the files and sends nothing");
    }

    // A retake whose answer did not come says it in the words of that button. A refusal without a sentence says the general one.
    private static async Task SecondBundleRetakeWithoutAnAnswerSaysItsOwnWordsAsync()
    {
        var client = new DismissFake();
        client.Dismiss.Failure = new IOException("The pipe closed.");
        var (stage, root, _, first) = AdjustStage(client);
        try
        {
            await stage.ApplyStateAsync(first);
            stage.RetakeCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(1, client.Dismiss.Presses.Count);
            Check.False(stage.IsResultPanelVisible, "The result is put away although the Agent did not answer.");
            Check.Equal("［撮り直す］の結果を確かめられませんでした。ライブが始まらない時は［ライブを始める］を押してください", stage.Notice);
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        var refusing = new DismissFake();
        refusing.Dismiss.OnPress = _ => new WpdV3Refusal
        {
            ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.AgentFailure,
            Detail = "test detail",
        };
        var (refusedStage, refusedRoot, _, refusedFirst) = AdjustStage(refusing);
        try
        {
            await refusedStage.ApplyStateAsync(refusedFirst);
            refusedStage.RetakeCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal("この操作は受け付けられませんでした。表示が変わるのを待ってから、もう一度押してください", refusedStage.Notice);
        }
        finally
        {
            refusedStage.Close();
            refusedRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-second-bundle a retake without an answer says its own words");
    }

    // The second camera of Ctrl+F that the screen did not send is said, with the camera's name as the screen names it. A sentence of the first
    // camera's refusal stays in front of it.
    private static async Task SecondBundleSecondFocusNotSentIsSaidAsync()
    {
        var ctx = await FocusStageAsync(FocusState());
        try
        {
            ctx.Client.OnFocus = alias => alias == "CAM-A" ? JoinedPressRefusal("focusNotAllowed", "refused text") : null;
            var run = FocusCmd(ctx.Stage).ExecuteAsync(null);
            FocusSentAre(ctx.Client, "The first camera was sent.", "CAM-A");
            ctx.Clock.Pass(TimeSpan.FromSeconds(1.5));
            await ctx.Stage.ApplyStateAsync(FocusState());
            await FocusWithinAsync(run, "The run ends.");
            FocusSentAre(ctx.Client, "The second camera was not sent.", "CAM-A");
            Check.Equal("refused text\n" + WpdCaptureStageViewModel.FocusNotSentText("CAM-B"), ctx.Stage.Notice);
            Check.Equal(1, ctx.Client.Calls.Count);
        }
        finally
        {
            FocusDone(ctx);
        }

        // Both cameras sent: nothing is said.
        var both = await FocusStageAsync(FocusState());
        try
        {
            var run = FocusCmd(both.Stage).ExecuteAsync(null);
            both.Clock.Pass(TimeSpan.FromSeconds(0.5));
            await both.Stage.ApplyStateAsync(FocusState());
            await FocusWithinAsync(run, "The run ends.");
            FocusSentAre(both.Client, "Both cameras were sent.", "CAM-A", "CAM-B");
            Check.Equal(string.Empty, both.Stage.Notice);
        }
        finally
        {
            FocusDone(both);
        }

        Console.WriteLine("  wpd-second-bundle the second camera of Ctrl+F that was not sent is said");
    }

    // After the output button wrote the file, the screen says why the button is gone, and says "output" for it. A name that is taken in the
    // window route is not written and is said; a free name is written as before.
    private static async Task SecondBundleOutputDoneAndTheExportOfATakenNameAsync()
    {
        using var rig = await OneStepRigAsync("run-453-2");
        var stage = rig.Stage;
        rig.ChooseFolder();
        Check.False(stage.HasOutputDoneReason, "Before the output nothing is said about it.");
        Check.Equal(string.Empty, stage.OutputDoneReason);

        await rig.PressOutputAsync();
        Check.Equal("出力しました: A0_0001.jpg", stage.Notice);
        Check.True(stage.HasOutputDoneReason, "Once written, the screen says why the output button is gone.");
        Check.Equal("この結果は出力済みです。もう 1 枚残す時は［書き出す］を使ってください", stage.OutputDoneReason);
        Check.False(stage.OutputCommand.CanExecute(null), "The button is gone, as before.");

        var taken = Path.Combine(rig.Folder.FullName, "taken.jpg");
        byte[] before = [1, 2, 3];
        File.WriteAllBytes(taken, before);
        stage.ChooseExportFile = () => taken;
        Check.True(stage.ExportCommand.CanExecute(null), "The window route is offered.");
        await ((AsyncRelayCommand)stage.ExportCommand).ExecuteAsync(null);
        Check.Equal("同じ名前のファイルがあります。上書きはしません。別の名前を選んで、もう一度［書き出す］を押してください", stage.Notice);
        Check.True(File.ReadAllBytes(taken).SequenceEqual(before), "A file that is there is not replaced.");
        Check.True(SameItems(rig.FileNames(), "A0_0001.jpg", "taken.jpg"), "Nothing else was written.");
        Check.True(stage.ExportCommand.CanExecute(null), "The person may choose another name.");

        var free = Path.Combine(rig.Folder.FullName, "free.jpg");
        stage.ChooseExportFile = () => free;
        await ((AsyncRelayCommand)stage.ExportCommand).ExecuteAsync(null);
        Check.Equal("書き出しました", stage.Notice);
        Check.True(rig.WasWrittenFromTheComposite("free.jpg"), "A name that is free is written with the verified composite.");

        stage.RetakeCommand.Execute(null);
        Check.False(stage.HasOutputDoneReason, "The sentence goes with the result.");
        Console.WriteLine("  wpd-second-bundle the output says why its button is gone and a taken name is not written over");
    }

    // The label of the live button says "stop the capture" while the live view is being stopped and the shutters are being sent, and keeps
    // its old words at the other times (it is the same press).
    private static async Task SecondBundleLiveActionNamesTheCaptureStopAsync()
    {
        var client = new FakeClient();
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-second-bundle-live-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        stage.SetScreenAllowsActions(true);
        try
        {
            await OnePollAsync(client, stage, State("state-initial"));
            Check.Equal("ライブを始める", stage.LiveAction);
            await OnePollAsync(client, stage, State("state-live"));
            Check.Equal("ライブを止める", stage.LiveAction);
            await OnePollAsync(client, stage, State("state-capture-stopping-live"));
            Check.Equal("撮影を止める", stage.LiveAction);
            await OnePollAsync(client, stage, State("state-capture-capturing"));
            Check.Equal("撮影を止める", stage.LiveAction);
            await OnePollAsync(client, stage, State("state-capture-composing"));
            Check.Equal("ライブを止める", stage.LiveAction);
            await OnePollAsync(client, stage, State("state-live"));
            Check.Equal("ライブを止める", stage.LiveAction);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-second-bundle the live button says it stops the capture while a capture is being started");
    }

    // The camera program's own sentence for a start that it refuses because a failure is still shown (the stop clears it).
    private const string FailureStopSentence = "前の失敗の表示が残っています。停止を押して消してから、もう一度開始してください";

    // A state made from state-initial, so that the shared fixtures stay as the C++ side checks them. An empty startReason means that
    // StartLive is allowed; a stop that is not allowed says its reason in the same words as the initial state.
    private static WpdV3StateResult LiveFailureState(WpdCameraState first, WpdCameraState second, bool stopAllowed, string startReason)
    {
        var initial = State("state-initial");
        static WpdCameraStatus Camera(WpdCameraStatus camera, WpdCameraState state) => camera with
        {
            State = state,
            FailureText = state == WpdCameraState.Failed ? "ライブが止まりました" : string.Empty,
        };

        return initial with
        {
            Cameras = [Camera(initial.Cameras[0], first), Camera(initial.Cameras[1], second)],
            Presses = initial.Presses.Select(row => row.Press switch
            {
                WpdV3Press.StartLive => row with { Allowed = startReason.Length == 0, Reason = startReason },
                WpdV3Press.StopLive => row with { Allowed = stopAllowed, Reason = stopAllowed ? string.Empty : "ライブは止まっています" },
                _ => row,
            }).ToArray(),
        };
    }

    // After a failure the camera program keeps the failed camera on the screen and refuses StartLive until a stop is pressed (the stop is the
    // acknowledgement). The one live button then offers the stop with the program's own sentence, sends one StopLive, and is the start again
    // once the failure is cleared (#461). When the program allows neither press, the button stays the start and cannot be pressed.
    private static async Task SecondBundleLiveButtonAcknowledgesAFailureAsync()
    {
        var failures = new (string Name, WpdV3StateResult State)[]
        {
            ("both failed", LiveFailureState(WpdCameraState.Failed, WpdCameraState.Failed, true, FailureStopSentence)),
            ("one failed, one stopped", LiveFailureState(WpdCameraState.Failed, WpdCameraState.Stopped, true, FailureStopSentence)),
            ("one stopped, one failed", LiveFailureState(WpdCameraState.Stopped, WpdCameraState.Failed, true, FailureStopSentence)),
        };
        foreach (var (name, failed) in failures)
        {
            var client = new FakeClient();
            client.AcceptHello();
            var root = Directory.CreateTempSubdirectory("a0-wpd-second-bundle-live-failure-");
            var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
            stage.SetScreenAllowsActions(true);
            try
            {
                await OnePollAsync(client, stage, failed);
                Check.Equal("ライブを止める", stage.LiveAction);
                Check.True(stage.LiveCommand.CanExecute(null), $"{name}: the stop that clears the failure can be pressed.");
                Check.Equal(FailureStopSentence, stage.LiveReason);
                await ((AsyncRelayCommand)stage.LiveCommand).ExecuteAsync(null);
                Check.True(client.Calls.SequenceEqual([(WpdV3Press.StopLive, -1)]), $"{name}: one StopLive was sent and no StartLive.");

                await OnePollAsync(client, stage, State("state-initial"));
                Check.Equal("ライブを始める", stage.LiveAction);
                Check.Equal(string.Empty, stage.LiveReason);
                Check.True(stage.LiveCommand.CanExecute(null), $"{name}: once the failure is cleared the start can be pressed.");
                await ((AsyncRelayCommand)stage.LiveCommand).ExecuteAsync(null);
                Check.True(client.Calls.SequenceEqual([(WpdV3Press.StopLive, -1), (WpdV3Press.StartLive, -1)]),
                    $"{name}: the start sent one StartLive.");
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        // Neither press is allowed (the cleanup is not confirmed): the button is the start as before, cannot be pressed and says why.
        const string notConfirmed = "後片付けが済んだか確認できません。カメラの電源を入れ直してから、もう一度開始してください";
        var blockedClient = new FakeClient();
        blockedClient.AcceptHello();
        var blockedRoot = Directory.CreateTempSubdirectory("a0-wpd-second-bundle-live-block-");
        var blocked = new WpdCaptureStageViewModel(blockedClient, blockedRoot.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        blocked.SetScreenAllowsActions(true);
        try
        {
            await OnePollAsync(blockedClient, blocked,
                LiveFailureState(WpdCameraState.Failed, WpdCameraState.Failed, false, notConfirmed));
            Check.Equal("ライブを始める", blocked.LiveAction);
            Check.False(blocked.LiveCommand.CanExecute(null), "With neither press allowed nothing can be pressed.");
            Check.Equal(notConfirmed, blocked.LiveReason);
            Check.Equal(0, blockedClient.Calls.Count);
        }
        finally
        {
            blocked.Close();
            blockedRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-second-bundle the live button offers the stop that clears a failure and is the start again after it");
    }

    // The calibration button of the settings screen: offered for an Agent that has the calibration while the settings screen is shown, it
    // moves the shell to the page and sends nothing. It is not offered without the calibration, while the shell cannot show the page, or
    // outside the settings screen.
    private static async Task SecondBundleSettingsOpensTheCalibrationPageAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-second-bundle-calibration-");
        var client = new CalibratingFake();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, options: new WpdLiveStageOptions { RunPollLoop = false });
        try
        {
            client.Current = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Idle, 1, chip: "chip-text",
                choices: [WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.Open)]);
            client.AcceptHello();
            stage.SetScreenAllowsActions(true);
            await OnePollAsync(client, stage, State("state-initial"));
            Check.True(stage.Calibration.IsSupported, "The Agent has the calibration.");
            Check.False(stage.ShowCalibrationPageButton || stage.OpenCalibrationPageCommand.CanExecute(null),
                "On the preparation screen the settings screen's button is not offered.");

            var navigated = 0;
            stage.ShowCalibrationPage = () => navigated++;
            stage.OpenSettingsCommand.Execute(null);
            Check.True(stage.IsSettingsVisible, "The settings screen is shown.");
            Check.True(stage.ShowCalibrationPageButton && stage.OpenCalibrationPageCommand.CanExecute(null), "The button is offered on it.");
            var calls = client.Calls.Count;
            stage.OpenCalibrationPageCommand.Execute(null);
            Check.Equal(1, navigated);
            Check.Equal(calls, client.Calls.Count);
            Check.Equal(0, client.Recalibrations.Count);
            Check.Equal(string.Empty, stage.Notice);

            stage.CanShowCalibrationPage = () => false;
            Check.False(stage.OpenCalibrationPageCommand.CanExecute(null), "A page that the shell cannot show is not offered.");
            stage.CanShowCalibrationPage = () => true;
            Check.True(stage.OpenCalibrationPageCommand.CanExecute(null), "It is offered again when the shell can show it.");
            stage.ShowCalibrationPage = null;
            Check.False(stage.OpenCalibrationPageCommand.CanExecute(null), "With no shell to move there is nothing to press.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        // An Agent without the calibration: no button on the settings screen.
        var plain = new FakeClient();
        plain.AcceptHello();
        var plainRoot = Directory.CreateTempSubdirectory("a0-wpd-second-bundle-calibration-");
        var plainStage = new WpdCaptureStageViewModel(plain, plainRoot.FullName, options: new WpdLiveStageOptions { RunPollLoop = false });
        plainStage.SetScreenAllowsActions(true);
        try
        {
            await OnePollAsync(plain, plainStage, State("state-initial"));
            plainStage.ShowCalibrationPage = () => throw new InvalidOperationException("The page must not be shown.");
            plainStage.OpenSettingsCommand.Execute(null);
            Check.True(plainStage.IsSettingsVisible, "The settings screen is shown.");
            Check.False(plainStage.ShowCalibrationPageButton || plainStage.OpenCalibrationPageCommand.CanExecute(null),
                "An Agent without the calibration has no button on the settings screen.");
            Check.Equal(0, plain.Calls.Count);
        }
        finally
        {
            plainStage.Close();
            plainRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-second-bundle the settings screen's calibration button moves to the page and sends nothing");
    }

    // What the text of the view model has to hold: the button that checks again reads files and sends no press, and the output's two notices
    // come from the one place.
    private static void SecondBundleSources()
    {
        var source = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdCaptureStageViewModel.cs"));
        var recheck = ResultVerifyMemberOf(source, "private async Task RecheckReviewAsync(");
        Check.True(recheck.Contains("VerifyResultAsync(", StringComparison.Ordinal), "The button checks the composite the way a state read does.");
        Check.False(recheck.Contains("SendAsync(", StringComparison.Ordinal) || recheck.Contains("client.", StringComparison.Ordinal),
            "The button sends no press.");
        var export = ResultVerifyMemberOf(source, "private async Task<string> ExportToFolderAsync(");
        Check.True(export.Contains("OutputDoneNotice(", StringComparison.Ordinal), "The output's notice says \"output\".");
        Console.WriteLine("  wpd-second-bundle the button that checks again sends no press");
    }
}
