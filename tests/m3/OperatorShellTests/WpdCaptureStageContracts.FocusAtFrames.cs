using System.IO;
using System.Reflection;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// Ctrl+F on the two-camera route: one AF press for each camera the Agent allows, in the order of its state, the second only at the first
// state read after the first and within one second. Nothing is queued or sent again, the screen adds no permission of its own, and the
// keyboard path reaches the same command. The right-column focus panel is gone on this route and the screen carries the one guide line and
// the Agent's sentences about each camera. The sentences compared are test data that only have to come back unchanged.
internal static partial class WpdCaptureStageContracts
{
    private static async Task FocusAtFramesAllAsync()
    {
        await FocusSendsBothInOrderAsync();
        await FocusSendsNothingWhereTheScreenOrTheAgentSaysNoAsync();
        await FocusSendsOnlyTheCamerasTheAgentAllowsAsync();
        await FocusSecondCameraIsDroppedAsync();
        await FocusSecondCameraFollowsAnAnswerAsync();
        await FocusNeedsNoFrameMoveAsync();
        await FocusWindowKeysAsync();
        await FocusPanelIsGoneAndLinesShowAsync();
        FocusAtFramesSources();
    }

    // The two clocks of a stage, both the test's own: the PC's clock, which a person can set, and the clock that only moves forward, which
    // the window of the second camera is measured on.
    private sealed class FocusClock
    {
        public DateTimeOffset Now { get; set; } = new(2026, 12, 10, 9, 0, 0, TimeSpan.Zero);

        public TimeSpan Elapsed { get; set; } = TimeSpan.FromHours(1);

        public DateTimeOffset Read() => Now;

        public TimeSpan ReadElapsed() => Elapsed;

        // Time that passes moves both clocks by the same amount.
        public void Pass(TimeSpan time)
        {
            Now += time;
            Elapsed += time;
        }
    }

    private sealed record FocusCtx(WpdCaptureStageViewModel Stage, FakeClient Client, FocusClock Clock, DirectoryInfo Root);

    // A keyboard that reports the modifier keys it was given, so that a synthetic key does not depend on the keys held on the machine.
    private sealed class SyntheticKeyboard(ModifierKeys held) : KeyboardDevice(InputManager.Current)
    {
        protected override KeyStates GetKeyStatesFromSystem(Key key) => key switch
        {
            Key.LeftCtrl when (held & ModifierKeys.Control) != 0 => KeyStates.Down,
            Key.LeftShift when (held & ModifierKeys.Shift) != 0 => KeyStates.Down,
            Key.LeftAlt when (held & ModifierKeys.Alt) != 0 => KeyStates.Down,
            _ => KeyStates.None,
        };
    }

    // The two cameras' focus rows of a state: the Agent's own permission for AF, its reason when it does not allow it, and its sentence.
    // Every call makes a new state object, as every read of the Agent does.
    private static WpdV3StateResult FocusState(string fixture = "state-live-ready", bool a = true, bool b = true,
        string textA = "", string textB = "", string reasonA = "reason A", string reasonB = "reason B")
    {
        var state = State(fixture);
        return state with
        {
            Focus = state.Focus.Select(row => row.Alias == "CAM-A"
                ? FocusRowWith(row, a, reasonA, textA)
                : FocusRowWith(row, b, reasonB, textB)).ToArray(),
        };
    }

    private static WpdV3FocusRow FocusRowWith(WpdV3FocusRow row, bool allowed, string reason, string text) => row with
    {
        AutoFocus = row.AutoFocus with { Allowed = allowed, Reason = allowed ? string.Empty : reason },
        Text = text,
    };

    private static async Task<FocusCtx> FocusStageAsync(WpdV3StateResult? state)
    {
        var client = new FakeClient();
        var clock = new FocusClock();
        // The stage that AfStage makes for the joined view, made here so that both of its clocks are the test's own.
        var root = Directory.CreateTempSubdirectory("a0-wpd-focus-at-frames-");
        client.FrameFor = AfFrames();
        client.AcceptHello();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf,
            new WpdLiveStageOptions { RunPollLoop = false, UtcNow = clock.Read, Elapsed = clock.ReadElapsed });
        stage.SetScreenAllowsActions(true);
        if (state is not null)
            await stage.ApplyStateAsync(state);
        return new FocusCtx(stage, client, clock, root);
    }

    private static void FocusDone(FocusCtx ctx, bool close = true)
    {
        if (close)
            ctx.Stage.Close();
        ctx.Root.Delete(recursive: true);
    }

    private static AsyncRelayCommand FocusCmd(WpdCaptureStageViewModel stage) => (AsyncRelayCommand)stage.FocusAtFramesCommand;

    private static async Task FocusSettleAsync()
    {
        for (var wait = 0; wait < 20; wait++)
            await System.Windows.Threading.Dispatcher.Yield();
    }

    private static async Task FocusWithinAsync(Task task, string why)
    {
        await Task.WhenAny(task, Task.Delay(TimeSpan.FromSeconds(10)));
        Check.True(task.IsCompleted, why);
        await task;
    }

    private static void FocusSentAre(FakeClient client, string why, params string[] expected) =>
        Check.True(client.FocusAliases.SequenceEqual(expected), $"{why} (sent: {string.Join(",", client.FocusAliases)})");

    // Both cameras are sent in the order of the Agent's state: the first at once, the second after the first state read that follows it. A
    // second Ctrl+F while one runs does nothing, and the next one needs a state that was read after the last press.
    private static async Task FocusSendsBothInOrderAsync()
    {
        var ctx = await FocusStageAsync(FocusState());
        try
        {
            var (stage, client, clock, _) = ctx;
            Check.True(stage.FocusAtFramesCommand.CanExecute(null), "Both cameras offer AF, so Ctrl+F is available.");
            var run = FocusCmd(stage).ExecuteAsync(null);
            FocusSentAre(client, "The first camera is sent at once.", "CAM-A");
            Check.False(run.IsCompleted, "The second camera waits for a state read.");
            Check.True(client.Calls.SequenceEqual([(WpdV3Press.AutoFocus, -1)]), "The press is the AutoFocus the Agent offers.");

            Check.False(stage.FocusAtFramesCommand.CanExecute(null), "A Ctrl+F that is running takes no second one.");
            stage.FocusAtFramesCommand.Execute(null);
            await FocusSettleAsync();
            FocusSentAre(client, "A second Ctrl+F while one runs sends nothing.", "CAM-A");

            clock.Pass(TimeSpan.FromSeconds(0.9));
            await stage.ApplyStateAsync(FocusState());
            await FocusWithinAsync(run, "The second camera is sent or dropped by the first state read.");
            FocusSentAre(client, "The second camera follows the first state read within the window.", "CAM-A", "CAM-B");
            Check.True(client.Calls.All(call => call == (WpdV3Press.AutoFocus, -1)) && client.Calls.Count == 2,
                "Each camera got one AutoFocus and nothing else.");

            Check.False(stage.FocusAtFramesCommand.CanExecute(null), "The next Ctrl+F needs a state read after the last press.");
            await stage.ApplyStateAsync(FocusState());
            Check.True(stage.FocusAtFramesCommand.CanExecute(null), "A new state makes Ctrl+F available again.");

            var again = FocusCmd(stage).ExecuteAsync(null);
            FocusSentAre(client, "Each Ctrl+F starts from the first camera.", "CAM-A", "CAM-B", "CAM-A");
            await stage.ApplyStateAsync(FocusState());
            await FocusWithinAsync(again, "The second Ctrl+F ends.");
            FocusSentAre(client, "Each Ctrl+F sends both.", "CAM-A", "CAM-B", "CAM-A", "CAM-B");
        }
        finally
        {
            FocusDone(ctx);
        }

        Console.WriteLine("  wpd-focus-at-frames both cameras are sent in the order of the state");
    }

    // The permission is the Agent's row, and the screen adds only what it alone knows. Nothing is sent, and the command is not available.
    private static async Task FocusSendsNothingWhereTheScreenOrTheAgentSaysNoAsync()
    {
        async Task Nothing(string why, WpdV3StateResult? state, Func<FocusCtx, Task>? setup = null)
        {
            var ctx = await FocusStageAsync(state);
            try
            {
                if (setup is not null)
                    await setup(ctx);
                Check.False(ctx.Stage.FocusAtFramesCommand.CanExecute(null), why + ": the command is not available.");
                await FocusCmd(ctx.Stage).ExecuteAsync(null);
                ctx.Stage.FocusAtFramesCommand.Execute(null);
                await FocusSettleAsync();
                Check.True(ctx.Client.FocusAliases.Count == 0 && ctx.Client.Calls.Count == 0, why + ": nothing is sent.");
            }
            finally
            {
                FocusDone(ctx);
            }
        }

        await Nothing("no state has been read", null);
        await Nothing("Live is stopped and the Agent says so", FocusState(a: false, b: false));
        foreach (var fixture in new[] { "state-capture-stopping-live", "state-capture-capturing", "state-capture-composing" })
            await Nothing($"a capture is under way ({fixture}), whatever the rows say", FocusState(fixture, a: true, b: true));
        await Nothing("the screen does not allow actions", FocusState(),
            ctx => { ctx.Stage.SetScreenAllowsActions(false); return Task.CompletedTask; });
        await Nothing("the settings screen is open", FocusState(), ctx =>
        {
            ctx.Stage.OpenSettingsCommand.Execute(null);
            Check.True(ctx.Stage.IsSettingsVisible, "The settings screen opened.");
            return Task.CompletedTask;
        });
        await Nothing("the Agent is not trusted", FocusState(), async ctx =>
        {
            ctx.Client.IsDistrusted = true;
            await ctx.Stage.ApplyStateAsync(FocusState());
        });
        await Nothing("the result screen is shown, whatever the rows say", null, async ctx =>
        {
            var ended = WriteEvidence(ctx.Root.FullName, State("state-capture-composite-warning"), out _);
            await ctx.Stage.ApplyStateAsync(ended with { Focus = FocusState().Focus });
            Check.False(ctx.Stage.IsPreparationVisible, "The result is on the screen.");
        });

        Console.WriteLine("  wpd-focus-at-frames nothing is sent where the Agent or the screen says no");
    }

    // A camera the Agent does not allow is left out; the allowed one is sent, without a wait when it is the only one. A camera that becomes
    // allowed only after the key was pressed is not sent.
    private static async Task FocusSendsOnlyTheCamerasTheAgentAllowsAsync()
    {
        foreach (var (a, b, expected) in new[] { (false, true, "CAM-B"), (true, false, "CAM-A") })
        {
            var ctx = await FocusStageAsync(FocusState(a: a, b: b));
            try
            {
                Check.True(ctx.Stage.FocusAtFramesCommand.CanExecute(null), "One camera is enough for Ctrl+F.");
                await FocusWithinAsync(FocusCmd(ctx.Stage).ExecuteAsync(null), "A single camera needs no second state read.");
                FocusSentAre(ctx.Client, $"Only {expected} is sent.", expected);
                Check.True(ctx.Client.Calls.SequenceEqual([(WpdV3Press.AutoFocus, -1)]), "One AutoFocus press was sent.");
            }
            finally
            {
                FocusDone(ctx);
            }
        }

        var later = await FocusStageAsync(FocusState(a: false, b: true));
        try
        {
            await FocusWithinAsync(FocusCmd(later.Stage).ExecuteAsync(null), "The only allowed camera ends the run.");
            await later.Stage.ApplyStateAsync(FocusState());
            await FocusSettleAsync();
            FocusSentAre(later.Client, "A camera that becomes allowed after the key is not sent.", "CAM-B");
        }
        finally
        {
            FocusDone(later);
        }

        Console.WriteLine("  wpd-focus-at-frames only the cameras that the Agent allows are sent");
    }

    // The second camera is dropped, never kept for later and never sent again, when anything of its conditions fails.
    private static async Task FocusSecondCameraIsDroppedAsync()
    {
        // says: true when the screen dropped the second camera and says so, false when another press or the closing of the window ended the
        // run (that press's own sentence is the one that shows), null when the case does not look at the sentence.
        async Task Dropped(string why, Func<FocusCtx, Task> between, bool closes = false, bool? says = null)
        {
            var ctx = await FocusStageAsync(FocusState());
            try
            {
                var run = FocusCmd(ctx.Stage).ExecuteAsync(null);
                FocusSentAre(ctx.Client, why + ": the first camera was sent.", "CAM-A");
                Check.False(run.IsCompleted, why + ": the second camera waits.");
                await between(ctx);
                await FocusWithinAsync(run, why + ": the run ends.");
                await FocusSettleAsync();
                FocusSentAre(ctx.Client, why + ": the second camera is not sent.", "CAM-A");
                if (says is { } said)
                {
                    var focusSentence = WpdCaptureStageViewModel.FocusNotSentText("CAM-B");
                    Check.True(ctx.Stage.Notice.Contains(focusSentence, StringComparison.Ordinal) == said,
                        why + (said ? ": the screen says that the second camera's AF was not sent." : ": the screen does not say it."));
                }

                if (!closes)
                {
                    await ctx.Stage.ApplyStateAsync(FocusState());
                    await FocusSettleAsync();
                    await ctx.Stage.ApplyStateAsync(FocusState());
                    await FocusSettleAsync();
                    FocusSentAre(ctx.Client, why + ": the dropped camera is not kept for a later state.", "CAM-A");
                }
            }
            finally
            {
                FocusDone(ctx, close: !closes);
            }
        }

        await Dropped("another press ends the wait", async ctx =>
        {
            // The press comes before the waiting Ctrl+F has taken its next step, which is how a person's next click arrives.
            var applied = ctx.Stage.ApplyStateAsync(FocusState());
            Check.True(applied.IsCompleted, "The state was applied without a wait.");
            Check.True(ctx.Stage.LiveCommand.CanExecute(null), "The Agent offers a Live press now.");
            ctx.Stage.LiveCommand.Execute(null);
            await applied;
        }, says: false);
        await Dropped("a state read after the window", async ctx =>
        {
            ctx.Clock.Pass(TimeSpan.FromSeconds(1.5));
            await ctx.Stage.ApplyStateAsync(FocusState());
        }, says: true);
        // The window is measured on the clock that only moves forward: a PC clock that stood still, or was set back, does not stretch it.
        await Dropped("a state read after the window while the PC's clock stood still", async ctx =>
        {
            ctx.Clock.Elapsed += TimeSpan.FromSeconds(1.5);
            await ctx.Stage.ApplyStateAsync(FocusState());
        }, says: true);
        await Dropped("a state read after the window while the PC's clock was set back", async ctx =>
        {
            ctx.Clock.Now -= TimeSpan.FromHours(1);
            ctx.Clock.Elapsed += TimeSpan.FromSeconds(1.5);
            await ctx.Stage.ApplyStateAsync(FocusState());
        }, says: true);
        // The state is let go when its joined picture is not the size the Agent declared. That is no state for the camera that waits.
        await Dropped("the joined picture of the next state is not trusted", async ctx =>
        {
            var next = FocusState();
            await ctx.Stage.ApplyStateAsync(next, new WpdV3CompositeFrameResult
            {
                FrameNumber = next.Composite.FrameNumber,
                PlacementSerial = next.Placement.Serial,
                Width = JoinedWidth + 1,
                Height = JoinedHeight,
                SeamColumn = 100,
                Jpeg = AfJpeg(JoinedWidth, JoinedHeight),
            });
            Check.False(ctx.Stage.LiveCommand.CanExecute(null),
                "A joined picture of another size than declared lets the state go: no press is offered.");
        });
        await Dropped("a capture is under way in the next state", ctx =>
            ctx.Stage.ApplyStateAsync(FocusState("state-capture-capturing", a: true, b: true)), says: true);
        await Dropped("the result screen is shown", async ctx =>
        {
            var ended = WriteEvidence(ctx.Root.FullName, State("state-capture-composite-warning"), out _);
            await ctx.Stage.ApplyStateAsync(ended with { Focus = FocusState().Focus });
        });
        await Dropped("the screen stops allowing actions", async ctx =>
        {
            ctx.Stage.SetScreenAllowsActions(false);
            await ctx.Stage.ApplyStateAsync(FocusState());
        });
        await Dropped("the next state does not allow the second camera", ctx =>
            ctx.Stage.ApplyStateAsync(FocusState(b: false)), says: true);
        await Dropped("the Agent is no longer trusted", async ctx =>
        {
            ctx.Client.IsDistrusted = true;
            await ctx.Stage.ApplyStateAsync(FocusState());
        });
        await Dropped("the state read fails", async ctx =>
        {
            ctx.Client.StateReplyOverride = () => Task.FromException<WpdV3Reply<WpdV3StateResult>>(new IOException("test read failure"));
            await ctx.Stage.PollOnceAsync();
            ctx.Client.StateReplyOverride = null;
        });
        await Dropped("the stage is closed", ctx =>
        {
            ctx.Stage.Close();
            return Task.CompletedTask;
        }, closes: true, says: false);

        // Inside the window the second camera is sent: the same wait, only shorter than the limit.
        var inside = await FocusStageAsync(FocusState());
        try
        {
            var run = FocusCmd(inside.Stage).ExecuteAsync(null);
            inside.Clock.Pass(TimeSpan.FromSeconds(0.99));
            await inside.Stage.ApplyStateAsync(FocusState());
            await FocusWithinAsync(run, "The run ends.");
            FocusSentAre(inside.Client, "A state read just inside the window sends the second camera.", "CAM-A", "CAM-B");
        }
        finally
        {
            FocusDone(inside);
        }

        // A PC clock that was set while the second camera waited, forward or back, does not shorten the window: the state read came half a
        // second after the first press, and the second camera is sent.
        foreach (var set in new[] { TimeSpan.FromHours(2), TimeSpan.FromHours(-2) })
        {
            var jumped = await FocusStageAsync(FocusState());
            try
            {
                var run = FocusCmd(jumped.Stage).ExecuteAsync(null);
                jumped.Clock.Now += set;
                jumped.Clock.Elapsed += TimeSpan.FromSeconds(0.5);
                await jumped.Stage.ApplyStateAsync(FocusState());
                await FocusWithinAsync(run, "The run ends.");
                FocusSentAre(jumped.Client, $"A PC clock set by {set.TotalHours} hours inside the window still sends the second camera.",
                    "CAM-A", "CAM-B");
            }
            finally
            {
                FocusDone(jumped);
            }
        }

        Console.WriteLine("  wpd-focus-at-frames the second camera is dropped and never kept");
    }

    // An answer to the first camera decides what follows: a refusal as not allowed is an answer, and the second camera goes on; no answer,
    // or any other refusal, sends nothing to the second.
    private static async Task FocusSecondCameraFollowsAnAnswerAsync()
    {
        var refused = await FocusStageAsync(FocusState());
        try
        {
            refused.Client.OnFocus = alias => alias == "CAM-A" ? JoinedPressRefusal("focusNotAllowed", "refused text") : null;
            var run = FocusCmd(refused.Stage).ExecuteAsync(null);
            FocusSentAre(refused.Client, "The first camera was sent.", "CAM-A");
            Check.False(run.IsCompleted, "A not-allowed refusal of the first camera still waits for the second.");
            await refused.Stage.ApplyStateAsync(FocusState());
            await FocusWithinAsync(run, "The run ends.");
            FocusSentAre(refused.Client, "A refusal of the first camera as not allowed leaves the second camera's AF going.", "CAM-A", "CAM-B");
        }
        finally
        {
            FocusDone(refused);
        }

        var failed = await FocusStageAsync(FocusState());
        try
        {
            failed.Client.FocusFailure = alias => alias == "CAM-A" ? new IOException("test press failure") : null;
            await FocusWithinAsync(FocusCmd(failed.Stage).ExecuteAsync(null), "A failed first press ends the run at once.");
            await failed.Stage.ApplyStateAsync(FocusState());
            await FocusSettleAsync();
            FocusSentAre(failed.Client, "A press whose answer did not come sends nothing to the second camera.", "CAM-A");
        }
        finally
        {
            FocusDone(failed);
        }

        var other = await FocusStageAsync(FocusState());
        try
        {
            other.Client.OnFocus = alias => alias == "CAM-A"
                ? new WpdV3Refusal { ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.AgentFailure, Detail = "test detail" }
                : null;
            await FocusWithinAsync(FocusCmd(other.Stage).ExecuteAsync(null), "Another refusal of the first press ends the run at once.");
            await other.Stage.ApplyStateAsync(FocusState());
            await FocusSettleAsync();
            FocusSentAre(other.Client, "Another refusal sends nothing to the second camera.", "CAM-A");
        }
        finally
        {
            FocusDone(other);
        }

        Console.WriteLine("  wpd-focus-at-frames the answer to the first camera decides the second");
    }

    // Ctrl+F is its own entry: it sends AF to both cameras with no frame move before it, as the joined picture's click is only a move.
    private static async Task FocusNeedsNoFrameMoveAsync()
    {
        var client = new JoinedFake();
        var clock = new FocusClock();
        var (stage, root, _) = await JoinedStageAsync(client, picture: true, utcNow: clock.Read);
        try
        {
            var run = FocusCmd(stage).ExecuteAsync(null);
            FocusSentAre(client, "Ctrl+F sends the first camera without a frame move.", "CAM-A");
            await AfPollAsync(client, stage);
            await FocusWithinAsync(run, "The run ends after the poll.");
            FocusSentAre(client, "Ctrl+F sends both cameras without a frame move.", "CAM-A", "CAM-B");
            Check.True(client.Moves.Count == 0 && client.AfPresses.Count == 0 && client.Focuses == 0,
                "No frame is moved and no AF after a move is asked for.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-focus-at-frames Ctrl+F needs no frame move");
    }

    private static async Task<(MainWindow Window, WpdCaptureStageViewModel Stage, FocusClock Clock, DirectoryInfo Root)> FocusWindowAsync(
        FakeClient client)
    {
        client.FrameFor = AfFrames();
        client.AcceptHello();
        var clock = new FocusClock();
        var root = Directory.CreateTempSubdirectory("a0-wpd-focus-window-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf,
            new WpdLiveStageOptions { RunPollLoop = false, UtcNow = clock.Read, Elapsed = clock.ReadElapsed });
        // A result that was not output is put away by the retake or by closing the window only after the screen asks once (#451). It is
        // set before the window, which would otherwise take the asking dialog; the person answers yes.
        stage.Confirm = _ => true;
        var window = new MainWindow(root.FullName, stage)
        {
            Left = -10000,
            Top = -10000,
            ShowActivated = false,
            ShowInTaskbar = false,
        };
        window.Show();
        await System.Windows.Threading.Dispatcher.Yield();
        var shell = (OperatorShellViewModel)window.DataContext;
        shell.IsPhysicalShutterAckAccepted = true;
        shell.IsExclusiveUseAckAccepted = true;
        shell.AcceptSafetyCommand.Execute(null);
        stage.SetScreenAllowsActions(true);
        return (window, stage, clock, root);
    }

    private static async Task FocusWindowDoneAsync(MainWindow window, WpdCaptureStageViewModel stage, DirectoryInfo root)
    {
        window.Close();
        await System.Windows.Threading.Dispatcher.Yield();
        stage.Close();
        root.Delete(recursive: true);
    }

    // A synthetic key down, tunnelled from the target (the window itself unless told otherwise). The modifier keys are the ones given, not
    // the ones held on the machine. The returned arguments say whether the window took the key.
    private static KeyEventArgs RaiseKey(MainWindow window, Key key, ModifierKeys held, bool repeat = false, UIElement? target = null)
    {
        var args = new KeyEventArgs(new SyntheticKeyboard(held), PresentationSource.FromVisual(window)!, Environment.TickCount, key)
        {
            RoutedEvent = Keyboard.PreviewKeyDownEvent,
        };
        if (repeat)
        {
            typeof(KeyEventArgs).GetMethod("SetRepeat", BindingFlags.Instance | BindingFlags.NonPublic)!.Invoke(args, [true]);
        }

        var source = target ?? window;
        args.Source = source;
        source.RaiseEvent(args);
        return args;
    }

    // The logical focus of the window only. Focus() would activate the hidden test window and take the keyboard of the machine away from
    // the person who is using it, and their keys would then arrive in this window. The window's key handler does not read the focus for a
    // Ctrl chord, and the key is raised from the element itself.
    private static void FocusWithoutActivating(MainWindow window, UIElement? element)
    {
        if (element is not null)
            FocusManager.SetFocusedElement(window, element);
    }

    private static Task FocusDrainAsync(MainWindow window) =>
        window.Dispatcher.InvokeAsync(static () => { }, System.Windows.Threading.DispatcherPriority.ApplicationIdle).Task;

    // The keyboard: Ctrl+F reaches the stage's command and is taken; the same key held down is taken but sends nothing more; other chords
    // and the plain key keep what they did.
    private static async Task FocusWindowKeysAsync()
    {
        var client = new FakeClient();
        var (window, stage, _, root) = await FocusWindowAsync(client);
        try
        {
            await stage.ApplyStateAsync(FocusState(a: false, b: false));
            Check.False(stage.FocusAtFramesCommand.CanExecute(null), "A stopped Live offers no AF.");
            var stopped = RaiseKey(window, Key.F, ModifierKeys.Control);
            await FocusDrainAsync(window);
            Check.True(stopped.Handled, "Ctrl+F is taken on this route even when nothing can be sent.");
            Check.True(client.FocusAliases.Count == 0 && client.Calls.Count == 0, "Nothing is sent from a stopped Live.");

            // A press that waits for a state read cannot use a permission that the read withdraws.
            await stage.ApplyStateAsync(FocusState());
            var laterState = new TaskCompletionSource<WpdV3Reply<WpdV3StateResult>>(TaskCreationOptions.RunContinuationsAsynchronously);
            client.StateReplyOverride = () => laterState.Task;
            var poll = stage.PollOnceAsync();
            Check.True(RaiseKey(window, Key.F, ModifierKeys.Control).Handled, "Ctrl+F is taken while a state is being read.");
            RaiseKey(window, Key.F, ModifierKeys.Control);
            laterState.SetResult(WpdV3Reply<WpdV3StateResult>.Accepted(FocusState(a: false, b: false)));
            await poll;
            // The waiting press resumes on the dispatcher after the read; the queue is drained below every pending step before it is judged.
            await FocusDrainAsync(window);
            client.StateReplyOverride = null;
            Check.True(client.FocusAliases.Count == 0 && client.Calls.Count == 0,
                "A Ctrl+F that waited for a state read sends nothing when that read withdraws the permission.");

            await stage.ApplyStateAsync(FocusState());
            Check.True(stage.FocusAtFramesCommand.CanExecute(null), "Both cameras offer AF.");
            var sent = RaiseKey(window, Key.F, ModifierKeys.Control);
            Check.True(sent.Handled, "Ctrl+F is taken.");
            FocusSentAre(client, "Ctrl+F sends the first camera.", "CAM-A");
            await stage.ApplyStateAsync(FocusState());
            await FocusDrainAsync(window);
            FocusSentAre(client, "The state read sends the second camera.", "CAM-A", "CAM-B");

            // A key that is held down repeats; it is taken, and it sends nothing.
            await stage.ApplyStateAsync(FocusState());
            var repeated = RaiseKey(window, Key.F, ModifierKeys.Control, repeat: true);
            await FocusDrainAsync(window);
            Check.True(repeated.IsRepeat && repeated.Handled, "The repeat of Ctrl+F is taken.");
            FocusSentAre(client, "A repeat sends nothing.", "CAM-A", "CAM-B");

            // Other chords are left alone.
            var shifted = RaiseKey(window, Key.F, ModifierKeys.Control | ModifierKeys.Shift);
            await FocusDrainAsync(window);
            Check.False(shifted.Handled, "Ctrl+Shift+F is not taken.");
            FocusSentAre(client, "Ctrl+Shift+F sends nothing.", "CAM-A", "CAM-B");
            var calls = client.Calls.Count;
            RaiseKey(window, Key.F, ModifierKeys.None);
            await FocusDrainAsync(window);
            Check.True(client.FocusAliases.Count == 2 && client.Calls.Count == calls,
                "The plain F key does not reach the stage's two-camera AF.");

            // A text box that has the focus does not stop Ctrl+F: a Ctrl chord types no character.
            var rootGrid = (Grid)window.FindName("RootCanvas");
            var box = new TextBox();
            rootGrid.Children.Add(box);
            window.UpdateLayout();
            FocusWithoutActivating(window, box);
            await stage.ApplyStateAsync(FocusState());
            var fromBox = RaiseKey(window, Key.F, ModifierKeys.Control, target: box);
            Check.True(fromBox.Handled, "Ctrl+F from a text box is taken.");
            FocusSentAre(client, "Ctrl+F from a text box sends the first camera.", "CAM-A", "CAM-B", "CAM-A");
            await stage.ApplyStateAsync(FocusState());
            await FocusDrainAsync(window);
            FocusSentAre(client, "And the second.", "CAM-A", "CAM-B", "CAM-A", "CAM-B");
            rootGrid.Children.Remove(box);
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine("  wpd-focus-at-frames the keyboard reaches the command");
    }

    // The right-column focus panel has nothing on this route; under the video there is the one guide line and the Agent's own sentences.
    private static async Task FocusPanelIsGoneAndLinesShowAsync()
    {
        var client = new FakeClient();
        var (window, stage, _, root) = await FocusWindowAsync(client);
        try
        {
            await stage.ApplyStateAsync(FocusState());
            window.UpdateLayout();
            var shown = VisualDescendants<Button>(window)
                .Where(button => button.IsVisible).Select(AutomationProperties.GetAutomationId).ToArray();
            Check.False(shown.Any(id => id is "WpdAutoFocus" or "WpdFocusNear" or "WpdFocusFar"),
                "The AF, near and far buttons of the right column are not shown on the two-camera route.");

            var guide = (TextBlock)window.FindName("WpdCaptureStage_FocusGuide");
            Check.True(guide.IsVisible, "The guide line is shown on the preparation screen.");
            Check.Equal("Ctrl+F: 枠（□）の位置で 2 台とも AF", guide.Text);
            var muted = (SolidColorBrush)window.FindResource("TextMutedBrush");
            Check.True(guide.Foreground is SolidColorBrush foreground && foreground.Color == muted.Color, "The guide uses the muted text colour.");
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            window.UpdateLayout();
            Check.True(guide.IsVisible, "The guide is also shown in the per-camera view.");
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            window.UpdateLayout();
            Check.True(guide.IsVisible, "And in the joined view.");

            stage.OpenSettingsCommand.Execute(null);
            window.UpdateLayout();
            Check.False(guide.IsVisible, "The guide is not shown on the settings screen.");
            stage.CloseSettingsCommand.Execute(null);
            window.UpdateLayout();
            Check.True(guide.IsVisible, "The guide is shown again on the preparation screen.");

            var withoutRows = FocusState();
            await stage.ApplyStateAsync(withoutRows with { Focus = [] });
            window.UpdateLayout();
            Check.False(guide.IsVisible, "A state without focus rows shows no guide.");

            var ended = WriteEvidence(root.FullName, State("state-capture-composite-warning"), out _);
            await stage.ApplyStateAsync(ended with { Focus = FocusState().Focus });
            window.UpdateLayout();
            Check.False(guide.IsVisible, "The result screen shows no guide.");
            // The result is put away, as a person does with retake, so that the preparation screen is back for the lines below.
            stage.RetakeCommand.Execute(null);
            Check.True(stage.IsPreparationVisible, "The preparation screen is back after the result is put away.");

            // The Agent's sentences: the row's own text, and the reason of the press while it is not allowed, each with the camera's name.
            var lines = (ItemsControl)window.FindName("WpdCaptureStage_FocusLines");
            string[] LinesOnScreen()
            {
                window.UpdateLayout();
                return VisualDescendants<TextBlock>(lines).Where(text => text.IsVisible).Select(text => text.Text).ToArray();
            }

            await stage.ApplyStateAsync(State("state-live-ready"));
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            await stage.ApplyStateAsync(FocusState(a: true, b: false, textA: "status A", textB: "status B", reasonA: "reason A", reasonB: "reason B"));
            string[] expected = ["CAM-A: status A", "CAM-B: status B", "CAM-B: reason B"];
            Check.True(stage.FocusLines.SequenceEqual(expected), "The lines are the row text and the reason of a press that is not allowed.");
            Check.True(LinesOnScreen().SequenceEqual(expected), "The screen shows exactly those lines.");
            var primary = (SolidColorBrush)window.FindResource("TextPrimaryBrush");
            Check.True(VisualDescendants<TextBlock>(lines).Where(text => text.IsVisible)
                    .All(text => text.Foreground is SolidColorBrush brush && brush.Color == primary.Color),
                "The lines use the primary text colour.");

            await stage.ApplyStateAsync(FocusState(a: true, b: false, textA: "same", textB: "same sentence", reasonA: "not shown", reasonB: "same sentence"));
            Check.True(stage.FocusLines.SequenceEqual(["CAM-A: same", "CAM-B: same sentence"]),
                "A reason that equals the text is not repeated, and the reason of an allowed press is not shown.");
            await stage.ApplyStateAsync(FocusState());
            Check.Equal(0, stage.FocusLines.Count);
            Check.Equal(0, LinesOnScreen().Length);

            var hold = State("state-hold-power-cycle");
            await stage.ApplyStateAsync(hold);
            Check.True(stage.FocusLines.SequenceEqual(hold.Focus.SelectMany(row =>
                    new[] { row.Text, row.AutoFocus.Reason }.Where(sentence => sentence.Length > 0).Distinct().Select(sentence => $"{row.Alias}: {sentence}"))),
                "The Agent's own reasons come back unchanged with the camera's name.");
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine("  wpd-focus-at-frames the focus panel is gone and the lines are the Agent's");
    }

    // The sources say it as well: one entry for the key, one place that sends AF, no near or far path in the stage, and no timer where the
    // second camera waits.
    private static void FocusAtFramesSources()
    {
        var stageSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdCaptureStageViewModel.cs"));
        var windowSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml.cs"));
        var xamlSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"));

        var handlerStart = windowSource.IndexOf("private void Window_PreviewKeyDown", StringComparison.Ordinal);
        var handlerEnd = windowSource.IndexOf("private void ToggleTechnicalDetail_Click", StringComparison.Ordinal);
        Check.True(handlerStart >= 0 && handlerEnd > handlerStart, "The key handler is found.");
        var handler = windowSource[handlerStart..handlerEnd];
        Check.True(handler.Contains("ModifierKeys.Control", StringComparison.Ordinal) && handler.Contains("Key.F", StringComparison.Ordinal) &&
                   handler.Contains("FocusAtFramesCommand", StringComparison.Ordinal) && handler.Contains("IsRepeat", StringComparison.Ordinal),
            "The handler has the Ctrl+F branch with the repeat check.");
        Check.True(handler.IndexOf("Key.F", StringComparison.Ordinal) < handler.IndexOf("TextBoxBase", StringComparison.Ordinal),
            "The Ctrl+F branch comes before the early return for a text box.");
        Check.Equal(1, CountOf(windowSource, "FocusAtFramesCommand.Execute("));

        Check.Equal(1, CountOf(stageSource, ".FocusAsync("));
        Check.False(stageSource.Contains("FocusNear", StringComparison.Ordinal) || stageSource.Contains("FocusFar", StringComparison.Ordinal),
            "The stage has no near or far path.");
        var start = stageSource.IndexOf("// ---- Ctrl+F: one AF on each camera ----", StringComparison.Ordinal);
        var end = stageSource.IndexOf("private void SetFocusLines()", StringComparison.Ordinal);
        Check.True(start >= 0 && end > start, "The Ctrl+F section is found.");
        var section = stageSource[start..end];
        foreach (var banned in new[] { "Task.Delay", "_delay", "DispatcherTimer", "Timer", "Stopwatch" })
            Check.False(section.Contains(banned, StringComparison.Ordinal), $"The Ctrl+F section has no {banned}.");

        Check.True(xamlSource.Contains("WpdCaptureStage_FocusGuide", StringComparison.Ordinal) &&
                   xamlSource.Contains("WpdCaptureStage_FocusLines", StringComparison.Ordinal), "The guide and the lines are on the screen.");

        Console.WriteLine("  wpd-focus-at-frames the sources have one entry and no timer");
    }
}
