using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The AF buttons on the two-camera route: the AF button of one camera (#455) and the button of both cameras (#456), three buttons in the
// middle of the cross of position arrows, left, both and right. The button of both cameras does what Ctrl+F does, through its command. One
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
        await AfButtonIsHiddenOnASideWithoutACameraRowAsync();
        await AfButtonIsNotPressableWhereTheAgentOrTheScreenSaysNoAsync();
        await AfButtonSecondPressIsNotSentWhileOneIsUnderWayAsync();
        await AfButtonAnswersAreNotSentAgainAsync();
        await AfButtonEndsACtrlFThatWaitsAsync();
        await AfBothButtonIsCtrlFAsync();
        await AfBothButtonIsHiddenAndWordedAsync();
        await AfButtonsSayWhyWhenOnlyTheScreenHoldsThemBackAsync();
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

    // A side that has no camera row has its button hidden: before the first state, with no AF row, and for the right one with a single row.
    // Hidden is not collapsed, so the markup binds the two Visibility properties and the other buttons of the cross keep their places (#456).
    private static async Task AfButtonIsHiddenOnASideWithoutACameraRowAsync()
    {
        var ctx = await FocusStageAsync(null);
        try
        {
            var (stage, _, _, _) = ctx;
            Check.True(stage.AfLeftVisibility == Visibility.Hidden && stage.AfRightVisibility == Visibility.Hidden,
                "Before the first state there is no camera row, so both buttons are hidden.");

            var state = FocusState();
            await stage.ApplyStateAsync(state);
            Check.True(stage.AfLeftVisibility == Visibility.Visible && stage.AfRightVisibility == Visibility.Visible,
                "With two camera rows both buttons are shown.");

            await stage.ApplyStateAsync(state with { Focus = [state.Focus[0]] });
            Check.True(stage.AfLeftVisibility == Visibility.Visible && stage.AfRightVisibility == Visibility.Hidden,
                "With one camera row the right button is hidden and the left one is shown.");

            await stage.ApplyStateAsync(state with { Focus = [] });
            Check.True(stage.AfLeftVisibility == Visibility.Hidden && stage.AfRightVisibility == Visibility.Hidden,
                "A state without the AF rows hides both buttons.");

            await stage.ApplyStateAsync(state);
            Check.True(stage.AfLeftVisibility == Visibility.Visible && stage.AfRightVisibility == Visibility.Visible,
                "The buttons come back with the rows.");
        }
        finally
        {
            FocusDone(ctx);
        }

        var xamlSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"));
        Check.Equal(1, CountOf(xamlSource, "Visibility=\"{Binding AfLeftVisibility}\""));
        Check.Equal(1, CountOf(xamlSource, "Visibility=\"{Binding AfRightVisibility}\""));

        Console.WriteLine("  wpd-af-buttons a side without a camera row has its button hidden and keeps its place");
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

    // What one press of Ctrl+F sends, and what it sends at the second camera's turn, is recorded for each way of pressing it: the keyboard's
    // command and the button's command. The two must send the same presses, left then right, and drop the second one under the same rule.
    private static async Task<(string[] First, string[] WithinWindow, string[] AfterWindow, (WpdV3Press, int)[] Calls)> AfBothRunAsync(
        Func<WpdCaptureStageViewModel, ICommand> command)
    {
        string[] first, within;
        (WpdV3Press, int)[] calls;
        var ctx = await FocusStageAsync(FocusState());
        try
        {
            var (stage, client, _, _) = ctx;
            Check.True(command(stage).CanExecute(null), "Both cameras offer AF, so the command can be run.");
            command(stage).Execute(null);
            await FocusSettleAsync();
            first = client.FocusAliases.ToArray();
            await stage.ApplyStateAsync(FocusState());
            await FocusSettleAsync();
            within = client.FocusAliases.ToArray();
            calls = client.Calls.ToArray();
        }
        finally
        {
            FocusDone(ctx);
        }

        var late = await FocusStageAsync(FocusState());
        string[] after;
        try
        {
            command(late.Stage).Execute(null);
            late.Clock.Pass(TimeSpan.FromSeconds(1.5));
            await late.Stage.ApplyStateAsync(FocusState());
            await FocusSettleAsync();
            after = late.Client.FocusAliases.ToArray();
        }
        finally
        {
            FocusDone(late);
        }

        return (first, within, after, calls);
    }

    // The button of both cameras sends what Ctrl+F sends: the first camera at once, the second at the first state read within the window, and
    // nothing else; past the window the second one is dropped, as for Ctrl+F. It is the same command, so it can be pressed exactly when Ctrl+F is
    // acted on.
    private static async Task AfBothButtonIsCtrlFAsync()
    {
        var keyboard = await AfBothRunAsync(stage => stage.FocusAtFramesCommand);
        var button = await AfBothRunAsync(stage => stage.AfBothCommand);
        Check.True(keyboard.First.SequenceEqual(["CAM-A"]) && keyboard.WithinWindow.SequenceEqual(["CAM-A", "CAM-B"]) &&
                keyboard.AfterWindow.SequenceEqual(["CAM-A"]),
            "Ctrl+F: the first camera at once, the second within the window, and only the first past it.");
        Check.True(button.First.SequenceEqual(keyboard.First) && button.WithinWindow.SequenceEqual(keyboard.WithinWindow) &&
                button.AfterWindow.SequenceEqual(keyboard.AfterWindow),
            "The button sends the same presses as Ctrl+F, left then right, with the same rule for the second one.");
        Check.True(button.Calls.SequenceEqual(keyboard.Calls) && button.Calls.SequenceEqual([(WpdV3Press.AutoFocus, -1), (WpdV3Press.AutoFocus, -1)]),
            "Nothing but the two AutoFocus presses is sent.");

        // The same conditions: wherever Ctrl+F can or cannot be acted on, the button can or cannot be pressed.
        async Task Same(string why, WpdV3StateResult? state, Func<FocusCtx, Task>? setup = null)
        {
            var ctx = await FocusStageAsync(state);
            try
            {
                if (setup is not null)
                    await setup(ctx);
                Check.True(ctx.Stage.AfBothCommand.CanExecute(null) == ctx.Stage.FocusAtFramesCommand.CanExecute(null),
                    why + ": the button and Ctrl+F are available together.");
                ctx.Stage.AfBothCommand.Execute(null);
                await FocusSettleAsync();
                Check.True(ctx.Stage.AfBothCommand.CanExecute(null) == ctx.Stage.FocusAtFramesCommand.CanExecute(null),
                    why + ": they stay available together after a press.");
            }
            finally
            {
                FocusDone(ctx);
            }
        }

        await Same("both cameras offer AF", FocusState());
        await Same("no state has been read", null);
        await Same("one camera offers AF", FocusState(a: false, b: true));
        await Same("neither camera offers AF", FocusState(a: false, b: false));
        await Same("a capture is under way", FocusState("state-capture-capturing", a: true, b: true));
        await Same("the screen does not allow actions", FocusState(), ctx => { ctx.Stage.SetScreenAllowsActions(false); return Task.CompletedTask; });

        Console.WriteLine("  wpd-af-buttons the button of both cameras sends what Ctrl+F sends, under the same conditions");
    }

    // The button is shown only when both sides have a camera row (hidden, not collapsed), and its words are the existing ones: the guide line of
    // Ctrl+F, and the reasons of the left and the right button while neither row allows AF.
    private static async Task AfBothButtonIsHiddenAndWordedAsync()
    {
        var ctx = await FocusStageAsync(null);
        try
        {
            var (stage, _, _, _) = ctx;
            Check.True(stage.AfBothVisibility == Visibility.Hidden && stage.AfBothName.Length == 0 && stage.AfBothToolTip.Length == 0 &&
                    stage.AfBothHelp.Length == 0,
                "Before the first state the button is hidden and has no sentence.");

            var state = FocusState();
            await stage.ApplyStateAsync(state);
            Check.True(stage.AfBothVisibility == Visibility.Visible, "With two camera rows the button is shown.");
            Check.Equal(WpdCaptureStageViewModel.FocusGuideText, stage.AfBothName);
            Check.Equal(WpdCaptureStageViewModel.FocusGuideText, stage.AfBothToolTip);
            Check.Equal(string.Empty, stage.AfBothHelp);

            await stage.ApplyStateAsync(state with { Focus = [state.Focus[0]] });
            Check.True(stage.AfBothVisibility == Visibility.Hidden, "With one camera row the button is hidden.");

            await stage.ApplyStateAsync(state with { Focus = [] });
            Check.True(stage.AfBothVisibility == Visibility.Hidden, "A state without the AF rows hides the button.");

            // One camera that does not offer AF leaves the button as it is (Ctrl+F needs one camera); both together give the Agent's reasons.
            await stage.ApplyStateAsync(FocusState(a: false, b: true));
            Check.True(stage.AfBothVisibility == Visibility.Visible && stage.AfBothHelp.Length == 0 &&
                    stage.AfBothToolTip == WpdCaptureStageViewModel.FocusGuideText,
                "One row that allows AF keeps the guide line and shows no reason.");
            await stage.ApplyStateAsync(FocusState(a: false, b: false, reasonA: "reason given for A", reasonB: "reason given for B"));
            Check.Equal("reason given for A\nreason given for B", stage.AfBothHelp);
            Check.Equal(stage.AfBothHelp, stage.AfBothToolTip);
            Check.Equal(WpdCaptureStageViewModel.FocusGuideText, stage.AfBothName);
            Check.True(stage.AfLeftHelp == "reason given for A" && stage.AfRightHelp == "reason given for B",
                "The reasons are the ones of the left and the right button.");
            await stage.ApplyStateAsync(FocusState(a: false, b: false, reasonA: "same reason", reasonB: "same reason"));
            Check.Equal("same reason", stage.AfBothHelp);
        }
        finally
        {
            FocusDone(ctx);
        }

        var xamlSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"));
        Check.Equal(1, CountOf(xamlSource, "Visibility=\"{Binding AfBothVisibility}\""));
        Check.Equal(1, CountOf(xamlSource, "Command=\"{Binding AfBothCommand}\""));
        Check.Equal(1, CountOf(xamlSource, "ToolTip=\"{Binding AfBothToolTip}\""));
        Check.Equal(1, CountOf(xamlSource, "AutomationProperties.Name=\"{Binding AfBothName}\""));
        Check.Equal(1, CountOf(xamlSource, "AutomationProperties.HelpText=\"{Binding AfBothHelp}\""));

        Console.WriteLine("  wpd-af-buttons the button of both cameras is hidden without both rows and uses the existing words");
    }

    // The reasons that only the screen knows (#456, the owner's answer of 2026-12-15): while the Agent's row allows AF and the screen holds the press
    // back for a short wait, the buttons say so with the two sentences the Agent itself uses for the same states. The Agent's own reason of a row
    // that does not allow AF still wins, and a screen that holds a press back for any other reason (no state, a screen that does not allow
    // actions, the settings screen, a distrusted Agent) has no sentence of its own, as before.
    private static async Task AfButtonsSayWhyWhenOnlyTheScreenHoldsThemBackAsync()
    {
        Check.Equal("前の操作が終わるまで待ってください", WpdCaptureStageViewModel.AfWaitForPreviousText);
        Check.Equal("撮影中です", WpdCaptureStageViewModel.AfCaptureRunningText);

        // A press that was sent and not answered yet: the next one waits for the answer.
        var waiting = await FocusStageAsync(FocusState());
        try
        {
            var (stage, client, _, _) = waiting;
            var release = new TaskCompletionSource<WpdV3Reply<WpdV3PressResult>>(TaskCreationOptions.RunContinuationsAsynchronously);
            client.OnFocusReply = _ => release.Task;
            AfPressOf(stage, "Left");
            await FocusSettleAsync();
            FocusSentAre(client, "The press is sent.", "CAM-A");
            foreach (var text in new[] { stage.AfLeftToolTip, stage.AfRightToolTip, stage.AfBothToolTip, stage.AfLeftHelp, stage.AfRightHelp, stage.AfBothHelp })
                Check.Equal("前の操作が終わるまで待ってください", text);
            Check.Equal("左のカメラ（CAM-A）だけ AF", stage.AfLeftName);
            Check.Equal(WpdCaptureStageViewModel.FocusGuideText, stage.AfBothName);
            release.SetResult(WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult { Press = WpdV3Press.AutoFocus, PressId = "test-press" }));
            await FocusSettleAsync();
            await stage.ApplyStateAsync(FocusState());
            Check.Equal("左のカメラ（CAM-A）だけ AF", stage.AfLeftToolTip);
            Check.Equal("右のカメラ（CAM-B）だけ AF", stage.AfRightToolTip);
            Check.Equal(WpdCaptureStageViewModel.FocusGuideText, stage.AfBothToolTip);
            Check.True(stage.AfLeftHelp.Length == 0 && stage.AfRightHelp.Length == 0 && stage.AfBothHelp.Length == 0,
                "Once the state that follows the press is read, the buttons are back to their names.");
        }
        finally
        {
            FocusDone(waiting);
        }

        // Ctrl+F that waits for its second camera: the press it sent has not been answered by a state read yet, so the button of both cameras
        // says the wait.
        var run = await FocusStageAsync(FocusState());
        try
        {
            var (stage, _, _, _) = run;
            var started = FocusCmd(stage).ExecuteAsync(null);
            Check.Equal("前の操作が終わるまで待ってください", stage.AfBothToolTip);
            var applied = stage.ApplyStateAsync(FocusState());
            await applied;
            await FocusWithinAsync(started, "The run ends.");
        }
        finally
        {
            FocusDone(run);
        }

        // A capture under way (the Agent's rows say AF is allowed): the screen says the capture runs.
        var capturing = await FocusStageAsync(FocusState("state-capture-capturing", a: true, b: true));
        try
        {
            var stage = capturing.Stage;
            foreach (var text in new[] { stage.AfLeftToolTip, stage.AfRightToolTip, stage.AfBothToolTip, stage.AfLeftHelp, stage.AfRightHelp, stage.AfBothHelp })
                Check.Equal("撮影中です", text);
            Check.False(stage.AfOneCommand.CanExecute("Left") || stage.AfOneCommand.CanExecute("Right") || stage.AfBothCommand.CanExecute(null),
                "A capture that is under way holds every AF button back.");
        }
        finally
        {
            FocusDone(capturing);
        }

        // The Agent's own reason wins for a row that does not allow AF. For the button of both cameras, one row that does not allow it is not a
        // reason of its own: the screen's sentence is said; both rows that do not allow it say both reasons, as before.
        var oneRow = await FocusStageAsync(FocusState("state-capture-capturing", a: false, b: true, reasonA: "reason given by the Agent"));
        try
        {
            var stage = oneRow.Stage;
            Check.Equal("reason given by the Agent", stage.AfLeftToolTip);
            Check.Equal("reason given by the Agent", stage.AfLeftHelp);
            Check.Equal("撮影中です", stage.AfRightToolTip);
            Check.Equal("撮影中です", stage.AfRightHelp);
            Check.Equal("撮影中です", stage.AfBothToolTip);
            Check.Equal("撮影中です", stage.AfBothHelp);
            await stage.ApplyStateAsync(FocusState("state-capture-capturing", a: false, b: false, reasonA: "reason A", reasonB: "reason B"));
            Check.Equal("reason A\nreason B", stage.AfBothHelp);
            Check.Equal("reason A", stage.AfLeftToolTip);
            Check.Equal("reason B", stage.AfRightToolTip);
        }
        finally
        {
            FocusDone(oneRow);
        }

        // The other reasons that hold a press back have no sentence of their own: the buttons say their names.
        async Task NoSentence(string why, WpdV3StateResult? state, Func<FocusCtx, Task>? setup = null)
        {
            var ctx = await FocusStageAsync(state);
            try
            {
                if (setup is not null)
                    await setup(ctx);
                var stage = ctx.Stage;
                Check.False(stage.AfOneCommand.CanExecute("Left") || stage.AfBothCommand.CanExecute(null), why + ": the buttons cannot be pressed.");
                foreach (var text in new[] { stage.AfLeftHelp, stage.AfRightHelp, stage.AfBothHelp })
                    Check.Equal(string.Empty, text);
                foreach (var text in new[] { stage.AfLeftToolTip, stage.AfRightToolTip, stage.AfBothToolTip })
                {
                    Check.False(text == WpdCaptureStageViewModel.AfWaitForPreviousText || text == WpdCaptureStageViewModel.AfCaptureRunningText,
                        why + ": the screen has no sentence of its own for it.");
                }
            }
            finally
            {
                FocusDone(ctx);
            }
        }

        await NoSentence("the screen does not allow actions", FocusState(), ctx => { ctx.Stage.SetScreenAllowsActions(false); return Task.CompletedTask; });
        await NoSentence("the settings screen is open", FocusState(), ctx =>
        {
            ctx.Stage.OpenSettingsCommand.Execute(null);
            return Task.CompletedTask;
        });
        await NoSentence("the Agent is not trusted", FocusState(), async ctx =>
        {
            ctx.Client.IsDistrusted = true;
            await ctx.Stage.ApplyStateAsync(FocusState());
        });

        Console.WriteLine("  wpd-af-buttons the buttons say why when only the screen holds them back, and the Agent's reason still wins");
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
        Check.Equal(1, CountOf(xamlSource, "AutomationProperties.AutomationId=\"WpdAfBoth\""));
        Check.True(xamlSource.IndexOf("AutomationId=\"WpdAfLeft\"", StringComparison.Ordinal) < xamlSource.IndexOf("AutomationId=\"WpdAfBoth\"", StringComparison.Ordinal) &&
                xamlSource.IndexOf("AutomationId=\"WpdAfBoth\"", StringComparison.Ordinal) < xamlSource.IndexOf("AutomationId=\"WpdAfRight\"", StringComparison.Ordinal),
            "In the markup the three buttons are in the order left, both, right.");
        Check.True(CountOf(stageSource, "new AsyncRelayCommand(FocusAtFramesAsync") == 1 && stageSource.Contains("AfBothCommand => _focusAtFrames;", StringComparison.Ordinal),
            "The button of both cameras has no command of its own: it is the command of Ctrl+F.");
        Check.False(stageSource.Contains("CAM-A", StringComparison.Ordinal) || stageSource.Contains("CAM-B", StringComparison.Ordinal),
            "The stage names no camera of its own.");

        Console.WriteLine("  wpd-af-buttons the sources have one place that sends AF, no near or far path and the two ids");
    }

    // The window on the two-camera capture screen: the three buttons are in the middle cell of the cross, in the order of the keyboard between
    // the left and the right arrow, the up and the down arrow are as wide as the three together, and the sentences are the stage's.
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
            string[] order = ["↺", "↑", "↻", "←", "左AF", "両方AF", "右AF", "→", "↓"];
            Check.True(buttons.Select(button => button.Content?.ToString() ?? string.Empty).SequenceEqual(order),
                "The buttons of the cross are in the reading order, which is the order of the keyboard.");

            Button Named(string content) => buttons.Single(button => button.Content?.ToString() == content);
            var left = Named("左AF");
            var both = Named("両方AF");
            var right = Named("右AF");
            Check.Equal("WpdAfLeft", AutomationProperties.GetAutomationId(left));
            Check.Equal("WpdAfBoth", AutomationProperties.GetAutomationId(both));
            Check.Equal("WpdAfRight", AutomationProperties.GetAutomationId(right));
            Rect Box(Button button) => button.TransformToAncestor(cross).TransformBounds(new Rect(0, 0, button.ActualWidth, button.ActualHeight));
            bool Close(double first, double second) => Math.Abs(first - second) < 0.5;
            var (arrowLeft, arrowRight, up, down) = (Box(Named("←")), Box(Named("→")), Box(Named("↑")), Box(Named("↓")));
            var (leftBox, bothBox, rightBox) = (Box(left), Box(both), Box(right));
            Check.True(Close(leftBox.Width, 48) && Close(leftBox.Height, 34) && Close(rightBox.Width, 48) && Close(rightBox.Height, 34),
                "The left and the right button are the size of an arrow.");
            Check.True(Close(bothBox.Width, 64) && Close(bothBox.Height, 34), "The button of both cameras is as high as an arrow and 64 wide.");
            Check.True(Close(leftBox.Top, arrowLeft.Top) && Close(bothBox.Top, arrowLeft.Top) && Close(rightBox.Top, arrowLeft.Top) &&
                    Close(arrowRight.Top, arrowLeft.Top),
                "They are on the row of the left and the right arrow.");
            Check.True(Close(leftBox.Left, arrowLeft.Right + 4) && Close(bothBox.Left, leftBox.Right + 4) && Close(rightBox.Left, bothBox.Right + 4) &&
                    Close(arrowRight.Left, rightBox.Right + 4),
                "They are in the middle cell, 4 apart, between the left and the right arrow, the one of both cameras in the middle.");
            Check.True(Close(up.Left, leftBox.Left) && Close(up.Right, rightBox.Right) && Close(down.Left, leftBox.Left) && Close(down.Right, rightBox.Right),
                "The up and the down arrow are as wide as the three buttons together.");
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

            // The button of both cameras carries the guide line of Ctrl+F, and is enabled while Ctrl+F is available.
            Check.Equal(WpdCaptureStageViewModel.FocusGuideText, both.ToolTip as string ?? string.Empty);
            Check.Equal(WpdCaptureStageViewModel.FocusGuideText, AutomationProperties.GetName(both));
            Check.Equal(string.Empty, AutomationProperties.GetHelpText(both));
            Check.True(ToolTipService.GetShowOnDisabled(both) && both.IsEnabled && both.Visibility == Visibility.Visible,
                "The button of both cameras is shown and enabled while Ctrl+F is available.");
            Check.True(ReferenceEquals(both.Command, stage.FocusAtFramesCommand), "The button's command is the command of Ctrl+F.");

            // A press of the button reaches the Agent through the command, once, for its own camera.
            left.Command.Execute(left.CommandParameter);
            await FocusSettleAsync();
            FocusSentAre(client, "The press of the left button is sent to the first camera.", "CAM-A");

            // With one camera row the right button is hidden, but its place stays: nothing in the cross moves.
            var before = (Box(left), Box(right), Box(Named("→")), Box(Named("↑")), Box(Named("↓")), Box(both));
            var oneRow = FocusState(a: true, b: false);
            await stage.ApplyStateAsync(oneRow with { Focus = [oneRow.Focus[0]] });
            window.UpdateLayout();
            Check.True(left.Visibility == Visibility.Visible && right.Visibility == Visibility.Hidden && both.Visibility == Visibility.Hidden,
                "The button of the side without a camera row is hidden, and so is the one of both cameras.");
            Check.True(Box(left) == before.Item1 && Box(right) == before.Item2 && Box(Named("→")) == before.Item3 &&
                    Box(Named("↑")) == before.Item4 && Box(Named("↓")) == before.Item5 && Box(both) == before.Item6,
                "Hiding the button does not move any button of the cross.");
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine("  wpd-af-buttons the window has the three buttons in the middle of the cross, in the order of the keyboard");
    }
}
