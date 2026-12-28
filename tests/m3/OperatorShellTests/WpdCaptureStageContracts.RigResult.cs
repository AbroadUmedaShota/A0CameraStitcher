using System.Windows;
using System.Windows.Automation;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Input;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The placement of the cameras while a result is on the screen (#464 L-10, front half). The swap and the turn belong to the preparation of
// a capture: while a result is shown, the whole preparation part of the window (the swap and turn buttons, the heading bands, the AF buttons)
// is replaced by the result, and nothing of it takes a press. These tests pin that no way is left: no button, no band drop, no command run
// directly, no key and no screen-reader invoke sends a swap or a turn while the result is on the screen, and the markup and the code keep
// the ways to a swap or a turn inside the part that the result replaces.
internal static partial class WpdCaptureStageContracts
{
    private static async Task RigResultAllAsync()
    {
        await RigResultSendsNothingAsync();
        await RigResultTellsNoReasonAsync();
        await RigResultWindowOffersNoWayAsync();
        RigResultSources();
    }

    // Every command of the placement with the way it is asked and run, so that one list serves "can it be pressed" and "press it anyway".
    private static (string Name, Func<bool> CanExecute, Action Execute)[] RigResultPresses(WpdCaptureStageViewModel stage, WpdBandDrop drop) =>
    [
        ("swap button", () => stage.SwapSidesCommand.CanExecute(null), () => stage.SwapSidesCommand.Execute(null)),
        ("swap by a band drop", () => stage.SwapSidesByDropCommand.CanExecute(drop), () => stage.SwapSidesByDropCommand.Execute(drop)),
        ("turn of CAM-A clockwise", () => stage.TurnCameraClockwiseCommand.CanExecute("CAM-A"), () => stage.TurnCameraClockwiseCommand.Execute("CAM-A")),
        ("turn of CAM-B clockwise", () => stage.TurnCameraClockwiseCommand.CanExecute("CAM-B"), () => stage.TurnCameraClockwiseCommand.Execute("CAM-B")),
        ("turn of CAM-A counterclockwise", () => stage.TurnCameraCounterclockwiseCommand.CanExecute("CAM-A"),
            () => stage.TurnCameraCounterclockwiseCommand.Execute("CAM-A")),
        ("turn of CAM-B counterclockwise", () => stage.TurnCameraCounterclockwiseCommand.CanExecute("CAM-B"),
            () => stage.TurnCameraCounterclockwiseCommand.Execute("CAM-B")),
        ("turn of both clockwise", () => stage.TurnBothClockwiseCommand.CanExecute(null), () => stage.TurnBothClockwiseCommand.Execute(null)),
        ("turn of both counterclockwise", () => stage.TurnBothCounterclockwiseCommand.CanExecute(null), () => stage.TurnBothCounterclockwiseCommand.Execute(null)),
    ];

    private static (int Swap, int Turn, int TurnCamera, int TurnBoth, int Calls) RigResultTraffic(RigFake client) =>
        (client.SwapPresses.Count, client.TurnPresses.Count, client.TurnCameraPresses.Count, client.TurnBothPresses.Count, client.Calls.Count);

    // The stage alone. While the screen prepares, every command of the placement can be pressed. While a result is on the screen none can, and
    // each one run anyway sends nothing and says nothing (the command asks its own condition before it runs; the drop, which the window
    // passes to the stage directly, asks the same condition and is run here as the window runs it).
    private static async Task RigResultSendsNothingAsync()
    {
        var client = new RigFake { OffersTurns = true, Layout = RigLayoutOf(1, "CAM-A", "CAM-B", turnAllowed: true) };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            var drop = new WpdBandDrop("CAM-A", "CAM-B");
            var presses = RigResultPresses(stage, drop);
            Check.True(stage.IsPreparationVisible && stage.IsRigLayoutAvailable && stage.IsRigLayoutTurnOffered, "The screen prepares and offers the placement.");
            foreach (var press in presses)
                Check.True(press.CanExecute(), $"The {press.Name} can be pressed while the screen prepares.");

            await stage.ApplyStateAsync(WriteEvidence(root.FullName, State("state-capture-composite-warning"), out _));
            Check.True(stage.IsResultPanelVisible, "The result is on the screen.");
            Check.False(stage.IsPreparationVisible, "The preparation is replaced by the result.");
            Check.False(stage.IsRigLayoutAvailable || stage.IsRigLayoutTurnOffered, "No placement is offered while the result is shown.");
            var before = RigResultTraffic(client);
            foreach (var press in presses)
            {
                Check.False(press.CanExecute(), $"The {press.Name} cannot be pressed while the result is shown.");
                press.Execute();
            }

            stage.DropBand(drop);
            await OneSettleAsync();
            Check.Equal(0, client.SwapPresses.Count);
            Check.Equal(0, client.TurnPresses.Count);
            Check.True(RigResultTraffic(client) == before, "Nothing was sent to the Agent.");
            Check.Equal(string.Empty, stage.Notice);
            Check.Equal(string.Empty, stage.PlacementAsideReason);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-turn while a result is on the screen no command of the placement can be pressed, and one run anyway sends nothing");
    }

    // The Agent's reasons for a swap or a turn that is not allowed are shown while the screen prepares (the drop that is not taken tells the
    // swap's reason). While a result is on the screen the reasons are not shown and a drop tells nothing, though the answer still holds them.
    private static async Task RigResultTellsNoReasonAsync()
    {
        foreach (var onResult in new[] { false, true })
        {
            var client = new RigFake
            {
                OffersTurns = true,
                Layout = RigLayoutOf(1, "CAM-A", "CAM-B", swapAllowed: false, swapReason: "reason-swap-result", turnAllowed: false,
                    turnReason: "reason-turn-result"),
            };
            var (stage, root) = AfStage(client);
            try
            {
                await AfPollAsync(client, stage);
                Check.Equal("reason-swap-result", stage.SwapSidesReason);
                Check.Equal("reason-turn-result", stage.TurnCameraReason);
                if (onResult)
                    await stage.ApplyStateAsync(WriteEvidence(root.FullName, State("state-capture-composite-warning"), out _));
                Check.True(onResult == !stage.IsPreparationVisible, "The result is on the screen only in the second round.");
                Check.Equal(onResult ? string.Empty : "reason-swap-result", stage.SwapSidesReason);
                Check.Equal(onResult ? string.Empty : "reason-turn-result", stage.TurnCameraReason);

                stage.DropBand(new WpdBandDrop("CAM-A", "CAM-B"));
                stage.TurnBothClockwiseCommand.Execute(null);
                stage.TurnCameraClockwiseCommand.Execute("CAM-A");
                await OneSettleAsync();
                Check.Equal(onResult ? string.Empty : "reason-swap-result", stage.Notice);
                Check.Equal(string.Empty, stage.PlacementAsideReason);
                Check.Equal(0, client.SwapPresses.Count + client.TurnPresses.Count);
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        Console.WriteLine("  wpd-rig-turn the reasons of the placement are told while the screen prepares and not while a result is shown");
    }

    private static readonly string[] RigPlacementIds =
    [
        "WpdSwapSides", "WpdTurnBothClockwise", "WpdTurnBothCounterclockwise", "WpdTurnClockwise", "WpdTurnCounterclockwise", "WpdPaneBand",
    ];

    // Every element of the window that is a way to the placement: the buttons (in the bubble of the placement) and the heading bands,
    // whether they are on the screen or not.
    private static FrameworkElement[] RigPlacementControls(Window window) =>
        VisualDescendants<FrameworkElement>(window).Concat(VisualDescendants<FrameworkElement>(RigBubble(window)))
            .Where(element => RigPlacementIds.Contains(AutomationProperties.GetAutomationId(element))).ToArray();

    private static MouseButtonEventArgs RigMouseButton(UIElement source, RoutedEvent routedEvent)
    {
        var args = new MouseButtonEventArgs(Mouse.PrimaryDevice, Environment.TickCount, MouseButton.Left) { RoutedEvent = routedEvent, Source = source };
        typeof(MouseButtonEventArgs).GetProperty(nameof(MouseButtonEventArgs.ClickCount))!.GetSetMethod(nonPublic: true)!.Invoke(args, [1]);
        return args;
    }

    // The window. While the screen prepares the nine elements of the placement are on the screen. While a result is shown none is on the screen
    // (in either view), none of the buttons can be pressed, and the keys, the screen reader's invoke and the mouse sent to them send nothing.
    // The synthetic mouse is weak by nature (a band that is not on the screen cannot be dropped on another), so it is only a probe: the
    // drop itself is pinned by the commands above and by the source checks below. The real mouse is not used.
    private static async Task RigResultWindowOffersNoWayAsync()
    {
        var client = new RigAfFake
        {
            OffersTurns = true,
            Answer = AfAnswer("af-area-ready"),
            Layout = RigLayoutOf(1, "CAM-A", "CAM-B", turnAllowed: true),
        };
        var (window, stage, _, root) = await FocusWindowAsync(client);
        try
        {
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            await AfPollAsync(client, stage);
            window.UpdateLayout();
            var controls = RigPlacementControls(window);
            Check.Equal(9, controls.Length);
            Check.True(controls.All(element => RigPlacementShown(window, element)), "All nine ways to the placement are on the screen while the screen prepares.");
            Check.Equal(7, controls.OfType<Button>().Count());
            Check.Equal(2, controls.OfType<Border>().Count());
            Check.True(controls.OfType<Button>().All(button => button.Command!.CanExecute(button.CommandParameter)),
                "Every button of the placement can be pressed while the screen prepares.");

            await stage.ApplyStateAsync(WriteEvidence(root.FullName, State("state-capture-composite-warning"), out _));
            window.UpdateLayout();
            Check.False(stage.IsPreparationVisible, "The result replaces the preparation.");
            foreach (var view in new[] { WpdCompositeViewMode.PerCamera, WpdCompositeViewMode.Joined })
            {
                stage.SelectedViewMode = view;
                window.UpdateLayout();
                controls = RigPlacementControls(window);
                Check.True(controls.All(element => !RigPlacementShown(window, element)), $"No way to the placement is on the screen while the result is shown ({view}).");
                Check.True(controls.OfType<Button>().All(button => !button.Command!.CanExecute(button.CommandParameter)),
                    $"No button of the placement can be pressed while the result is shown ({view}).");
            }

            var before = RigResultTraffic(client);

            // The keys: every key that is not one of the window's own (A, B, F, G, Ctrl+F, Ctrl+Enter, which the source checks pin) with every
            // modifier, sent to the window and to every element of the placement.
            var keys = new[]
            {
                Key.S, Key.T, Key.R, Key.X, Key.L, Key.Left, Key.Right, Key.Up, Key.Down, Key.Space, Key.Enter, Key.Tab, Key.Escape, Key.Delete,
                Key.F5, Key.OemPlus, Key.OemMinus, Key.D1, Key.D9, Key.OemOpenBrackets, Key.OemCloseBrackets,
            };
            var modifiers = new[]
            {
                ModifierKeys.None, ModifierKeys.Control, ModifierKeys.Shift, ModifierKeys.Alt, ModifierKeys.Control | ModifierKeys.Shift,
                ModifierKeys.Control | ModifierKeys.Alt,
            };
            foreach (var key in keys)
            {
                foreach (var held in modifiers)
                {
                    if (key == Key.Enter && (held & ModifierKeys.Control) != 0)
                        continue;
                    RaiseKey(window, key, held);
                    foreach (var element in controls)
                        RaiseKey(window, key, held, target: element);
                }
            }

            await FocusDrainAsync(window);
            Check.True(RigResultTraffic(client) == before, "No key sent a swap or a turn while the result is shown.");

            // The screen reader's invoke of each button.
            foreach (var button in controls.OfType<Button>())
            {
                if (UIElementAutomationPeer.CreatePeerForElement(button)?.GetPattern(PatternInterface.Invoke) is IInvokeProvider invoke)
                {
                    try
                    {
                        invoke.Invoke();
                    }
                    catch (ElementNotEnabledException)
                    {
                        // A button that cannot be pressed refuses the invoke, which is what is wanted.
                    }
                }
            }

            await FocusDrainAsync(window);
            Check.True(RigResultTraffic(client) == before, "No invoke of a button sent a swap or a turn while the result is shown.");

            // A press and a release of the mouse on the bands that are not on the screen: only a probe, as the comment above says.
            foreach (var band in controls.OfType<Border>())
            {
                try
                {
                    band.RaiseEvent(RigMouseButton(band, UIElement.MouseLeftButtonDownEvent));
                    band.RaiseEvent(RigMouseButton(band, UIElement.MouseLeftButtonUpEvent));
                }
                catch (InvalidOperationException)
                {
                    // An element that is not on the screen cannot say where the pointer is; no drop is made either way.
                }
            }

            await FocusDrainAsync(window);
            Check.True(RigResultTraffic(client) == before, "No press of the mouse on a band sent a swap or a turn while the result is shown.");
            Check.Equal(string.Empty, stage.Notice);
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine("  wpd-rig-turn while a result is on the screen no button, band, key or invoke of the window reaches the placement");
    }

    // The text of a member up to its first semicolon, from the marker.
    private static string RigResultBody(string code, string marker)
    {
        var start = code.IndexOf(marker, StringComparison.Ordinal);
        Check.True(start >= 0 && code.IndexOf(marker, start + 1, StringComparison.Ordinal) < 0, $"'{marker}' is in the code once.");
        return code[start..code.IndexOf(';', start)];
    }

    // The sources. Every way to a swap or a turn is a binding of the markup inside the part that the result replaces, or a command whose
    // condition asks the same question as the part's visibility; no key and no input binding reaches them; no other file runs them.
    private static void RigResultSources()
    {
        var markup = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"));
        var behind = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml.cs"));
        var code = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdCaptureStageViewModel.cs"));

        // The part that the result replaces, and what is in it.
        const string preparation = "<Grid Visibility=\"{Binding IsPreparationVisible,";
        const string result = "<Grid Visibility=\"{Binding IsResultPanelVisible,";
        var from = markup.IndexOf(preparation, StringComparison.Ordinal);
        var to = markup.IndexOf(result, StringComparison.Ordinal);
        Check.True(from >= 0 && markup.IndexOf(preparation, from + 1, StringComparison.Ordinal) < 0, "The preparation part is one element of the markup.");
        Check.True(to > from && markup.IndexOf(result, to + 1, StringComparison.Ordinal) < 0, "The result part follows it, and is one element.");
        foreach (var token in new[]
                 {
                     "Command=\"{Binding SwapSidesCommand}\"",
                     "Command=\"{Binding TurnBothClockwiseCommand}\"",
                     "Command=\"{Binding TurnBothCounterclockwiseCommand}\"",
                     "Command=\"{Binding DataContext.TurnCameraClockwiseCommand,",
                     "Command=\"{Binding DataContext.TurnCameraCounterclockwiseCommand,",
                     "MouseLeftButtonDown=\"OnWpdPaneBandMouseLeftButtonDown\"",
                     "MouseLeftButtonUp=\"OnWpdPaneBandMouseLeftButtonUp\"",
                 })
        {
            var at = markup.IndexOf(token, StringComparison.Ordinal);
            Check.True(at > from && at < to && markup.IndexOf(token, at + 1, StringComparison.Ordinal) < 0,
                $"{token} is in the markup once, inside the part that the result replaces.");
        }

        Check.False(markup.Contains("SwapSidesByDropCommand", StringComparison.Ordinal) || markup.Contains("DropBand(", StringComparison.Ordinal),
            "The markup does not run the drop; only the band handler of the code behind does.");

        // No other way into the markup or the code behind: no key, mouse or command binding; the window's own key handler has four keys and
        // none of them touches the placement; the one drop is the band handler's.
        foreach (var binding in new[] { "<KeyBinding", "<MouseBinding", "<InputBinding", ".InputBindings>", ".CommandBindings>", "<CommandBinding" })
            Check.False(markup.Contains(binding, StringComparison.Ordinal), $"The markup has no {binding}.");
        foreach (var binding in new[] { "InputBindings.Add", "CommandBindings.Add", "new KeyBinding", "new MouseBinding", "new InputBinding", "new CommandBinding" })
            Check.False(behind.Contains(binding, StringComparison.Ordinal), $"The code behind has no {binding}.");
        var handlerStart = behind.IndexOf("private void Window_PreviewKeyDown", StringComparison.Ordinal);
        var handlerEnd = behind.IndexOf("private void ToggleTechnicalDetail_Click", StringComparison.Ordinal);
        Check.True(handlerStart >= 0 && handlerEnd > handlerStart, "The key handler is found.");
        var handler = behind[handlerStart..handlerEnd];
        Check.Equal(4, CountOf(handler, "case Key."));
        foreach (var word in new[] { "SwapSides", "TurnCamera", "TurnBoth", "DropBand" })
            Check.False(handler.Contains(word, StringComparison.Ordinal), $"The key handler does not mention {word}.");
        foreach (var word in new[] { "SwapSides", "TurnCamera", "TurnBoth" })
            Check.Equal(0, CountOf(behind, word));
        Check.Equal(1, CountOf(behind, "stage.DropBand(drop);"));

        // No other file of the screen runs a command of the placement.
        var separator = Path.DirectorySeparatorChar;
        var shell = Path.GetDirectoryName(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"))!;
        foreach (var file in Directory.EnumerateFiles(shell, "*.*", SearchOption.AllDirectories).Where(path => path.EndsWith(".cs", StringComparison.Ordinal) || path.EndsWith(".xaml", StringComparison.Ordinal)))
        {
            if (file.Contains($"{separator}obj{separator}", StringComparison.Ordinal) || file.Contains($"{separator}bin{separator}", StringComparison.Ordinal))
                continue;
            var name = Path.GetFileName(file);
            if (name is "WpdCaptureStageViewModel.cs" or "MainWindow.xaml" or "MainWindow.xaml.cs" or "WpdRigLayoutView.cs" or "WpdCameraAgentLifecycleV3.cs")
                continue;
            var text = File.ReadAllText(file);
            foreach (var word in new[] { "SwapSidesCommand", "SwapSidesByDropCommand", "TurnCameraClockwiseCommand", "TurnCameraCounterclockwiseCommand",
                         "TurnBothClockwiseCommand", "TurnBothCounterclockwiseCommand", ".DropBand(" })
                Check.False(text.Contains(word, StringComparison.Ordinal), $"{name} does not run {word}.");
        }

        // The conditions: the screen offers the layout only while it prepares, and every command of the placement asks that.
        Check.Equal(1, CountOf(code, "public bool IsPreparationVisible => !ResultOnScreen && !_showSettings;"));
        Check.Equal(1, CountOf(code, "public bool IsRigLayoutAvailable => _rigLayout is not null && IsPreparationVisible;"));
        Check.Equal(1, CountOf(code, "public bool IsRigLayoutTurnOffered => IsRigLayoutAvailable && _rigLayout!.TurnOffered;"));
        foreach (var (marker, needle) in new[]
                 {
                     ("private bool CanSwapSides =>", "IsRigLayoutAvailable"),
                     ("private bool CanSendSwapSides() =>", "IsRigLayoutAvailable"),
                     ("private bool CanSwapSidesByDrop(WpdBandDrop drop) =>", "CanSwapSides &&"),
                     ("private bool CanTurnCamera(string? alias) =>", "IsRigLayoutTurnOffered"),
                     ("private bool CanSendTurnCamera(string alias) =>", "IsRigLayoutTurnOffered"),
                     ("private bool CanTurnBoth =>", "IsRigLayoutTurnOffered"),
                     ("private bool CanSendTurnBoth() =>", "IsRigLayoutTurnOffered"),
                 })
            Check.True(RigResultBody(code, marker).Contains(needle, StringComparison.Ordinal), $"{marker} asks {needle}.");

        foreach (var (command, guard) in new[]
                 {
                     ("_swapSides = new AsyncRelayCommand(", "CanSwapSides"),
                     ("_swapSidesByDrop = new AsyncRelayCommand<WpdBandDrop>(", "CanSwapSidesByDrop(drop)"),
                     ("_turnCameraClockwise = new AsyncRelayCommand<string>(", "CanTurnCamera("),
                     ("_turnCameraCounterclockwise = new AsyncRelayCommand<string>(", "CanTurnCamera("),
                     ("_turnBothClockwise = new AsyncRelayCommand(", "CanTurnBoth"),
                     ("_turnBothCounterclockwise = new AsyncRelayCommand(", "CanTurnBoth"),
                 })
            Check.True(RigResultBody(code, command).Contains(guard, StringComparison.Ordinal), $"{command} is guarded by {guard}.");

        // Run directly, each one also asks the same question first.
        Check.Equal(1, CountOf(code, "if (drop is null ? !CanSwapSides : !CanSwapSidesByDrop(drop))"));
        Check.Equal(1, CountOf(code, "if (alias is null || !CanTurnCamera(alias) || _rigLayout is not { } shown)"));
        Check.Equal(1, CountOf(code, "if (!CanTurnBoth || _rigLayout is not { } shown)"));

        Console.WriteLine("  wpd-rig-turn the sources keep every way to a swap or a turn inside the part that a result replaces");
    }
}
