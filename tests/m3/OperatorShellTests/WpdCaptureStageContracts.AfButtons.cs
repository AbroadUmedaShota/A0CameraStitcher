using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The AF button of one camera on the two-camera route (#455): two buttons in the middle of the cross of position arrows, left and right. One
// press sends one AF press to that camera only, the left one to the first camera of the Agent's state and the right one to the second, with
// the name of the camera taken from the state. Whether it may be sent is the Agent's row of that camera; the sentence of a row that does not
// allow it is the Agent's own. Ctrl+F is unchanged. The sentences compared are test data that only have to come back unchanged, except the
// two fixed words of the button's name.
internal static partial class WpdCaptureStageContracts
{
    // The groups that open no window (--wpd-af-buttons): they can run while an operator app is open.
    public static Task RunAfButtonsAsync() => AfButtonsWindowlessAsync();

    private static async Task AfButtonsWindowlessAsync()
    {
        await AfButtonSendsOnePressToOneCameraAsync();
        await AfButtonNamesComeFromTheStateAsync();
        await AfButtonIsNotPressableWhereTheAgentOrTheScreenSaysNoAsync();
        await AfButtonSecondPressIsNotSentWhileOneIsUnderWayAsync();
        await AfButtonAnswersAreNotSentAgainAsync();
        await AfButtonEndsACtrlFThatWaitsAsync();
        AfButtonSources();
    }

    private static void AfPressOf(WpdCaptureStageViewModel stage, string side) => stage.AfOneCommand.Execute(side);

    // One press, one AF press, for the camera of that side only: the left button to the first camera and the right button to the second, whichever
    // is pressed first. Nothing else is sent with it.
    private static async Task AfButtonSendsOnePressToOneCameraAsync()
    {
        foreach (var (side, expected, other) in new[] { ("Left", "CAM-A", "CAM-B"), ("Right", "CAM-B", "CAM-A") })
        {
            var ctx = await FocusStageAsync(FocusState());
            try
            {
                var (stage, client, _, _) = ctx;
                Check.True(stage.AfOneCommand.CanExecute(side), $"{side}: both cameras offer AF, so the button can be pressed.");
                AfPressOf(stage, side);
                await FocusSettleAsync();
                FocusSentAre(client, $"{side}: the press goes to {expected} only.", expected);
                Check.False(client.FocusAliases.Contains(other), $"{side}: nothing goes to {other}.");
                Check.True(client.Calls.SequenceEqual([(WpdV3Press.AutoFocus, -1)]), $"{side}: one AutoFocus press and nothing else was sent.");

                // A press is answered by the next read of the state; until then no second press is sent, to either camera.
                Check.False(stage.AfOneCommand.CanExecute("Left") || stage.AfOneCommand.CanExecute("Right"),
                    $"{side}: no button can be pressed before a state is read after the press.");
                AfPressOf(stage, "Left");
                AfPressOf(stage, "Right");
                await FocusSettleAsync();
                FocusSentAre(client, $"{side}: nothing more is sent before the next state.", expected);

                await stage.ApplyStateAsync(FocusState());
                Check.True(stage.AfOneCommand.CanExecute("Left") && stage.AfOneCommand.CanExecute("Right"), $"{side}: a new state offers both again.");
                AfPressOf(stage, other == "CAM-A" ? "Left" : "Right");
                await FocusSettleAsync();
                FocusSentAre(client, $"{side}: the other button sends to the other camera.", expected, other);
            }
            finally
            {
                FocusDone(ctx);
            }
        }

        Console.WriteLine("  wpd-af-buttons one press sends one AF to the camera of its side only");
    }

    // The camera's name is the alias of the state's row, not a fixed one, and the words of the name are the fixed ones.
    private static async Task AfButtonNamesComeFromTheStateAsync()
    {
        var ctx = await FocusStageAsync(null);
        try
        {
            var (stage, client, _, _) = ctx;
            Check.True(stage.AfLeftName.Length == 0 && stage.AfRightName.Length == 0 && stage.AfLeftToolTip.Length == 0 &&
                    stage.AfRightToolTip.Length == 0 && stage.AfLeftHelp.Length == 0 && stage.AfRightHelp.Length == 0,
                "Before the first state there is no camera and no sentence.");
            Check.False(stage.AfOneCommand.CanExecute("Left") || stage.AfOneCommand.CanExecute("Right"), "Before the first state nothing can be pressed.");

            await stage.ApplyStateAsync(FocusState());
            Check.Equal("左のカメラ（CAM-A）だけ AF", stage.AfLeftName);
            Check.Equal("右のカメラ（CAM-B）だけ AF", stage.AfRightName);
            Check.Equal(stage.AfLeftName, stage.AfLeftToolTip);
            Check.Equal(stage.AfRightName, stage.AfRightToolTip);
            Check.True(stage.AfLeftHelp.Length == 0 && stage.AfRightHelp.Length == 0, "An allowed press has no reason to show.");

            // The names that the state gives are the ones that are shown and sent: other aliases give other sentences and other targets.
            var state = FocusState();
            var renamed = state with { Focus = [state.Focus[0] with { Alias = "ALIAS-ONE" }, state.Focus[1] with { Alias = "ALIAS-TWO" }] };
            await stage.ApplyStateAsync(renamed);
            Check.Equal("左のカメラ（ALIAS-ONE）だけ AF", stage.AfLeftName);
            Check.Equal("右のカメラ（ALIAS-TWO）だけ AF", stage.AfRightName);
            AfPressOf(stage, "Right");
            await FocusSettleAsync();
            FocusSentAre(client, "The right button sends to the alias of the second row.", "ALIAS-TWO");
            Check.True(WpdCaptureStageViewModel.AfOneNameText("Left", "X") == "左のカメラ（X）だけ AF" &&
                    WpdCaptureStageViewModel.AfOneNameText("Right", "X") == "右のカメラ（X）だけ AF",
                "The sentence has the two fixed words and the alias.");

            // A state with one camera row has a left button only.
            await stage.ApplyStateAsync(state with { Focus = [state.Focus[0]] });
            Check.True(stage.AfLeftName.Length > 0 && stage.AfRightName.Length == 0, "With one row the right button has no camera.");
            Check.False(stage.AfOneCommand.CanExecute("Right"), "With one row the right button cannot be pressed.");
        }
        finally
        {
            FocusDone(ctx);
        }

        Console.WriteLine("  wpd-af-buttons the camera's name is the state's alias in the fixed sentence");
    }

    // The permission is the Agent's row of that camera, and its sentence comes back unchanged. The screen adds only what it alone knows.
    private static async Task AfButtonIsNotPressableWhereTheAgentOrTheScreenSaysNoAsync()
    {
        var ctx = await FocusStageAsync(FocusState(a: false, b: true, reasonA: "reason given by the Agent"));
        try
        {
            var (stage, client, _, _) = ctx;
            Check.False(stage.AfOneCommand.CanExecute("Left"), "A row that is not allowed cannot be pressed.");
            Check.True(stage.AfOneCommand.CanExecute("Right"), "The other camera's row decides the other button.");
            Check.Equal("reason given by the Agent", stage.AfLeftToolTip);
            Check.Equal("reason given by the Agent", stage.AfLeftHelp);
            Check.Equal("右のカメラ（CAM-B）だけ AF", stage.AfRightToolTip);
            Check.Equal(string.Empty, stage.AfRightHelp);
            AfPressOf(stage, "Left");
            await FocusSettleAsync();
            Check.True(client.FocusAliases.Count == 0 && client.Calls.Count == 0, "Nothing is sent for a row that is not allowed.");
            Check.Equal("左のカメラ（CAM-A）だけ AF", stage.AfLeftName);
        }
        finally
        {
            FocusDone(ctx);
        }

        async Task Nothing(string why, WpdV3StateResult? state, Func<FocusCtx, Task>? setup = null)
        {
            var screen = await FocusStageAsync(state);
            try
            {
                if (setup is not null)
                    await setup(screen);
                Check.False(screen.Stage.AfOneCommand.CanExecute("Left") || screen.Stage.AfOneCommand.CanExecute("Right"),
                    why + ": the buttons cannot be pressed.");
                AfPressOf(screen.Stage, "Left");
                AfPressOf(screen.Stage, "Right");
                await FocusSettleAsync();
                Check.True(screen.Client.FocusAliases.Count == 0 && screen.Client.Calls.Count == 0, why + ": nothing is sent.");
            }
            finally
            {
                FocusDone(screen);
            }
        }

        await Nothing("no state has been read", null);
        foreach (var fixture in new[] { "state-capture-stopping-live", "state-capture-capturing", "state-capture-composing" })
            await Nothing($"a capture is under way ({fixture}), whatever the rows say", FocusState(fixture, a: true, b: true));
        await Nothing("the screen does not allow actions", FocusState(),
            screen => { screen.Stage.SetScreenAllowsActions(false); return Task.CompletedTask; });
        await Nothing("the settings screen is open", FocusState(), screen =>
        {
            screen.Stage.OpenSettingsCommand.Execute(null);
            Check.True(screen.Stage.IsSettingsVisible, "The settings screen opened.");
            return Task.CompletedTask;
        });
        await Nothing("the Agent is not trusted", FocusState(), async screen =>
        {
            screen.Client.IsDistrusted = true;
            await screen.Stage.ApplyStateAsync(FocusState());
        });
        await Nothing("the result screen is shown, whatever the rows say", null, async screen =>
        {
            var ended = WriteEvidence(screen.Root.FullName, State("state-capture-composite-warning"), out _);
            await screen.Stage.ApplyStateAsync(ended with { Focus = FocusState().Focus });
            Check.False(screen.Stage.IsPreparationVisible, "The result is on the screen.");
        });

        Console.WriteLine("  wpd-af-buttons the button is not pressable where the Agent or the screen says no, and the sentence is the Agent's");
    }

    // While a press is being answered, a second press is not sent: the press that is queued behind it checks again where its send starts.
    private static async Task AfButtonSecondPressIsNotSentWhileOneIsUnderWayAsync()
    {
        var ctx = await FocusStageAsync(FocusState());
        try
        {
            var (stage, client, _, _) = ctx;
            var release = new TaskCompletionSource<WpdV3Reply<WpdV3PressResult>>(TaskCreationOptions.RunContinuationsAsynchronously);
            client.OnFocusReply = _ => release.Task;
            AfPressOf(stage, "Left");
            await FocusSettleAsync();
            FocusSentAre(client, "The first press is sent.", "CAM-A");
            Check.False(stage.AfOneCommand.CanExecute("Left") || stage.AfOneCommand.CanExecute("Right"),
                "While the answer is awaited no button can be pressed.");
            AfPressOf(stage, "Right");
            AfPressOf(stage, "Left");
            stage.FocusAtFramesCommand.Execute(null);
            await FocusSettleAsync();
            FocusSentAre(client, "No second press is sent while one is under way.", "CAM-A");
            release.SetResult(WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult { Press = WpdV3Press.AutoFocus, PressId = "test-press" }));
            await FocusSettleAsync();
            FocusSentAre(client, "Nothing that was refused is kept for later.", "CAM-A");
            await stage.ApplyStateAsync(FocusState());
            await FocusSettleAsync();
            FocusSentAre(client, "A later state sends nothing of what was refused.", "CAM-A");
        }
        finally
        {
            FocusDone(ctx);
        }

        Console.WriteLine("  wpd-af-buttons no second press is sent while one is under way");
    }

    // A refusal, a failed answer and an answer that does not come each leave one press sent and nothing sent again.
    private static async Task AfButtonAnswersAreNotSentAgainAsync()
    {
        var refused = await FocusStageAsync(FocusState());
        try
        {
            refused.Client.OnFocus = _ => JoinedPressRefusal("focusNotAllowed", "refused text");
            AfPressOf(refused.Stage, "Right");
            await FocusSettleAsync();
            FocusSentAre(refused.Client, "A refused press was sent once.", "CAM-B");
            Check.True(refused.Stage.Notice.Length > 0, "The refusal is told on the screen.");
            await refused.Stage.ApplyStateAsync(FocusState());
            await FocusSettleAsync();
            FocusSentAre(refused.Client, "A refused press is not sent again.", "CAM-B");
        }
        finally
        {
            FocusDone(refused);
        }

        var failed = await FocusStageAsync(FocusState());
        try
        {
            failed.Client.FocusFailure = _ => new IOException("test failure");
            AfPressOf(failed.Stage, "Left");
            await FocusSettleAsync();
            FocusSentAre(failed.Client, "A press that got no answer was sent once.", "CAM-A");
            Check.Equal(WpdCaptureStageViewModel.UnconfirmedOperation, failed.Stage.Notice);
            failed.Client.FocusFailure = null;
            await failed.Stage.ApplyStateAsync(FocusState());
            await FocusSettleAsync();
            FocusSentAre(failed.Client, "A press that got no answer is not sent again.", "CAM-A");
        }
        finally
        {
            FocusDone(failed);
        }

        Console.WriteLine("  wpd-af-buttons a refused or unanswered press is sent once and not again");
    }

    // Ctrl+F waits for a state read before its second camera. A press of the button comes in that gap as any other press does and ends the
    // wait: the second camera of Ctrl+F is not sent, and the button's own press is.
    private static async Task AfButtonEndsACtrlFThatWaitsAsync()
    {
        var ctx = await FocusStageAsync(FocusState());
        try
        {
            var (stage, client, _, _) = ctx;
            var run = FocusCmd(stage).ExecuteAsync(null);
            FocusSentAre(client, "Ctrl+F sent its first camera.", "CAM-A");
            Check.False(run.IsCompleted, "Ctrl+F waits for its second camera.");
            Check.False(stage.AfOneCommand.CanExecute("Right"), "The button cannot be pressed before the state read that follows Ctrl+F's first press.");

            var applied = stage.ApplyStateAsync(FocusState());
            Check.True(applied.IsCompleted, "The state was applied without a wait.");
            Check.True(stage.AfOneCommand.CanExecute("Left"), "The button can be pressed at the first state read.");
            AfPressOf(stage, "Left");
            await applied;
            await FocusWithinAsync(run, "The Ctrl+F run ends.");
            await FocusSettleAsync();
            FocusSentAre(client, "The button's press is sent and Ctrl+F's second camera is dropped.", "CAM-A", "CAM-A");
            Check.False(stage.Notice.Contains(WpdCaptureStageViewModel.FocusNotSentText("CAM-B"), StringComparison.Ordinal),
                "The press of the person is the one that shows: Ctrl+F says nothing of its dropped camera.");
        }
        finally
        {
            FocusDone(ctx);
        }

        Console.WriteLine("  wpd-af-buttons a press in the wait of Ctrl+F ends the wait");
    }

    // The sources: one entry for the button, the same one place that sends AF as Ctrl+F, no near or far path, and the markup names.
    private static void AfButtonSources()
    {
        var stageSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdCaptureStageViewModel.cs"));
        var xamlSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"));
        Check.Equal(1, CountOf(stageSource, ".FocusAsync("));
        Check.Equal(2, CountOf(stageSource, "AutoFocusOf(client, alias, token)"));
        Check.False(stageSource.Contains("FocusNear", StringComparison.Ordinal) || stageSource.Contains("FocusFar", StringComparison.Ordinal),
            "The stage has no near or far path.");
        Check.False(xamlSource.Contains("WpdAutoFocus", StringComparison.Ordinal) || xamlSource.Contains("WpdFocusNear", StringComparison.Ordinal) ||
                xamlSource.Contains("WpdFocusFar", StringComparison.Ordinal),
            "The markup has no AF, near or far button of the old focus panel.");
        Check.Equal(1, CountOf(xamlSource, "AutomationProperties.AutomationId=\"WpdAfLeft\""));
        Check.Equal(1, CountOf(xamlSource, "AutomationProperties.AutomationId=\"WpdAfRight\""));
        Check.False(stageSource.Contains("CAM-A", StringComparison.Ordinal) || stageSource.Contains("CAM-B", StringComparison.Ordinal),
            "The stage names no camera of its own.");

        Console.WriteLine("  wpd-af-buttons the sources have one place that sends AF, no near or far path and the two ids");
    }

    // The window on the two-camera capture screen: the two buttons are in the middle cell of the cross, in the order of the keyboard between
    // the left and the right arrow, the up and the down arrow are as wide as the two together, and the sentences are the stage's.
    private static async Task AfButtonsWindowAsync()
    {
        var client = new FakeClient();
        var (window, stage, _, root) = await FocusWindowAsync(client);
        try
        {
            await stage.ApplyStateAsync(FocusState(a: true, b: false, reasonB: "reason given by the Agent"));
            window.UpdateLayout();
            var cross = (Grid)window.FindName("WpdCaptureStage_PositionCross");
            var buttons = VisualDescendants<Button>(cross).ToArray();
            string[] order = ["↺", "↑", "↻", "←", "左AF", "右AF", "→", "↓"];
            Check.True(buttons.Select(button => button.Content?.ToString() ?? string.Empty).SequenceEqual(order),
                "The buttons of the cross are in the reading order, which is the order of the keyboard.");

            Button Named(string content) => buttons.Single(button => button.Content?.ToString() == content);
            var left = Named("左AF");
            var right = Named("右AF");
            Check.Equal("WpdAfLeft", AutomationProperties.GetAutomationId(left));
            Check.Equal("WpdAfRight", AutomationProperties.GetAutomationId(right));
            Rect Box(Button button) => button.TransformToAncestor(cross).TransformBounds(new Rect(0, 0, button.ActualWidth, button.ActualHeight));
            bool Close(double first, double second) => Math.Abs(first - second) < 0.5;
            var (arrowLeft, arrowRight, up, down) = (Box(Named("←")), Box(Named("→")), Box(Named("↑")), Box(Named("↓")));
            var (leftBox, rightBox) = (Box(left), Box(right));
            Check.True(Close(leftBox.Width, 48) && Close(leftBox.Height, 34) && Close(rightBox.Width, 48) && Close(rightBox.Height, 34),
                "The two buttons are the size of an arrow.");
            Check.True(Close(leftBox.Top, arrowLeft.Top) && Close(rightBox.Top, arrowLeft.Top) && Close(arrowRight.Top, arrowLeft.Top),
                "They are on the row of the left and the right arrow.");
            Check.True(Close(leftBox.Left, arrowLeft.Right + 4) && Close(rightBox.Left, leftBox.Right + 4) && Close(arrowRight.Left, rightBox.Right + 4),
                "They are in the middle cell, 4 apart, between the left and the right arrow.");
            Check.True(Close(up.Left, leftBox.Left) && Close(up.Right, rightBox.Right) && Close(down.Left, leftBox.Left) && Close(down.Right, rightBox.Right),
                "The up and the down arrow are as wide as the two buttons together.");
            Check.True(up.Bottom <= leftBox.Top + 0.5 && down.Top >= leftBox.Bottom - 0.5, "The up arrow is over them and the down arrow under them.");

            // The words and the reason are the stage's; a row that is not allowed shows the Agent's sentence in the tooltip and the help text.
            Check.Equal("左のカメラ（CAM-A）だけ AF", left.ToolTip as string ?? string.Empty);
            Check.Equal("左のカメラ（CAM-A）だけ AF", AutomationProperties.GetName(left));
            Check.Equal(string.Empty, AutomationProperties.GetHelpText(left));
            Check.Equal("reason given by the Agent", right.ToolTip as string ?? string.Empty);
            Check.Equal("右のカメラ（CAM-B）だけ AF", AutomationProperties.GetName(right));
            Check.Equal("reason given by the Agent", AutomationProperties.GetHelpText(right));
            Check.True(ToolTipService.GetShowOnDisabled(left) && ToolTipService.GetShowOnDisabled(right), "The tooltip is shown on a disabled button.");
            Check.True(left.IsEnabled && !right.IsEnabled, "The button of an allowed row is enabled and the other is not.");

            // A press of the button reaches the Agent through the command, once, for its own camera.
            left.Command.Execute(left.CommandParameter);
            await FocusSettleAsync();
            FocusSentAre(client, "The press of the left button is sent to the first camera.", "CAM-A");
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine("  wpd-af-buttons the window has the two buttons in the middle of the cross, in the order of the keyboard");
    }
}
