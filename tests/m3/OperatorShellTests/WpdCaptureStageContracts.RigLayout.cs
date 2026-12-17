using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The place of the two cameras in the joined picture (#463). The screen arranges its panes by the Agent's answer (rigLayout), shows its
// sentences as they came, finds every row by the camera's alias, and sends one swap for one press of a person (the button, or a heading band
// dropped on the other). An Agent without the answer is the screen it was: the same order, no band, no button, nothing sent. The sentences
// below are test data, not the Agent's wording; only their identity is compared.
internal static partial class WpdCaptureStageContracts
{
    // The whole group, called from RunWindowAsync with one line.
    private static async Task RigLayoutAllAsync()
    {
        await RigLayoutPanesFollowTheAnswerAsync();
        await RigLayoutOfAnAgentWithoutItIsTheOldScreenAsync();
        await RigLayoutAfButtonsFollowTheAliasAsync();
        await RigLayoutDropSendsOneSwapAsync();
        await RigLayoutRefusalShowsTheReadAgainReasonAsync();
        RigLayoutBandDragModel();
        RigLayoutSideWords();
        await RigLayoutWindowAsync();
    }

    // The one place that makes an answer of rigLayout: the names of the answer's parts are used here and nowhere else in this group.
    private static WpdV3RigLayout RigLayoutOf(int serial, string left, string right, bool swapAllowed = true, string swapReason = "") => new()
    {
        RigLayoutSerial = serial,
        Left = new WpdV3RigLayoutSide { Camera = left, QuarterTurns = 0, Heading = $"heading-left-{left}" },
        Right = new WpdV3RigLayoutSide { Camera = right, QuarterTurns = 0, Heading = $"heading-right-{right}" },
        Calibrated = false,
        Line = $"line-{serial}",
        RecordNote = $"record-note-{serial}",
        SwapSides = new WpdV3RigLayoutChange { Allowed = swapAllowed, Reason = swapReason },
    };

    // A client that has the layout. Nothing set: the Agent has none and refuses the read as unsupported.
    private sealed class RigFake : FakeClient, IWpdRigLayoutClient
    {
        public WpdV3RigLayout? Layout { get; set; }
        public int RigReads { get; private set; }
        public List<int> SwapPresses { get; } = [];
        public Func<int, WpdV3Refusal?>? OnSwap { get; set; }

        // What the Agent holds after a press: set by the test, as the Agent changes its own answer.
        public Action<int>? AfterSwap { get; set; }

        public Task<WpdV3Reply<WpdV3RigLayout>> ReadRigLayoutAsync(CancellationToken cancellationToken = default)
        {
            RigReads++;
            return Task.FromResult(Layout is { } answer
                ? WpdV3Reply<WpdV3RigLayout>.Accepted(answer)
                : WpdV3Reply<WpdV3RigLayout>.Refused(AfUnsupported()));
        }

        public Task<WpdV3Reply<WpdV3PressResult>> SwapSidesAsync(WpdV3SwapSidesPress press, CancellationToken cancellationToken = default)
        {
            var seenRigLayoutSerial = press.SeenRigLayoutSerial;
            SwapPresses.Add(seenRigLayoutSerial);
            var refusal = OnSwap?.Invoke(seenRigLayoutSerial);
            AfterSwap?.Invoke(seenRigLayoutSerial);
            return Task.FromResult(refusal is { } refused
                ? WpdV3Reply<WpdV3PressResult>.Refused(refused)
                : WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult
                    { Press = WpdV3Press.SwapSides, PressId = "test-press", SeenSerial = seenRigLayoutSerial }));
        }

        // Stage 1 offers no turn: the Agent refuses both turn presses as unknown, and the screen sends none of them.
        public List<WpdV3Press> TurnPresses { get; } = [];

        public Task<WpdV3Reply<WpdV3PressResult>> TurnCameraAsync(WpdV3TurnCameraPress press, CancellationToken cancellationToken = default)
        {
            TurnPresses.Add(WpdV3Press.TurnCamera);
            return Task.FromResult(WpdV3Reply<WpdV3PressResult>.Refused(DismissUnknownPress()));
        }

        public Task<WpdV3Reply<WpdV3PressResult>> TurnBothAsync(WpdV3TurnBothPress press, CancellationToken cancellationToken = default)
        {
            TurnPresses.Add(WpdV3Press.TurnBoth);
            return Task.FromResult(WpdV3Reply<WpdV3PressResult>.Refused(DismissUnknownPress()));
        }
    }

    private static string[] RigPaneAliases(WpdCaptureStageViewModel stage) => stage.Panes.Select(pane => pane.Alias).ToArray();

    // The panes are drawn left to right as the answer has them; the rows of the state keep the Agent's own order.
    private static async Task RigLayoutPanesFollowTheAnswerAsync()
    {
        var client = new RigFake { Layout = RigLayoutOf(1, "CAM-A", "CAM-B") };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            Check.True(stage.IsRigLayoutAvailable, "The answer is taken.");
            Check.Equal("CAM-A,CAM-B", string.Join(",", RigPaneAliases(stage)));
            Check.Equal("heading-left-CAM-A", AfPane(stage, "CAM-A").HeadingText);
            Check.Equal("heading-right-CAM-B", AfPane(stage, "CAM-B").HeadingText);
            Check.Equal("line-1", stage.RigLayoutLine);
            Check.Equal("record-note-1", stage.RigLayoutRecordNote);
            var before = stage.Panes;
            var stateOrder = stage.LevelRows.Select(row => row.Alias).ToArray();

            // A layout that keeps the order gives the same list again, so the screen rebuilds nothing.
            await AfPollAsync(client, stage);
            Check.True(ReferenceEquals(before, stage.Panes), "The same list is given while the order is the same.");

            client.Layout = RigLayoutOf(2, "CAM-B", "CAM-A");
            await AfPollAsync(client, stage);
            Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(stage)));
            Check.Equal("heading-left-CAM-B", AfPane(stage, "CAM-B").HeadingText);
            Check.Equal("heading-right-CAM-A", AfPane(stage, "CAM-A").HeadingText);
            Check.Equal("line-2", stage.RigLayoutLine);
            Check.Equal(string.Join(",", stateOrder), string.Join(",", stage.LevelRows.Select(row => row.Alias)));

            // The same panes, so the picture and the state of each camera travel with it.
            Check.True(before.All(pane => stage.Panes.Contains(pane)), "The panes are the same objects in the other order.");

            // The layout is read again at every pass, so a change of what the swap may do shows at once.
            client.Layout = RigLayoutOf(3, "CAM-B", "CAM-A", swapAllowed: false, swapReason: "reason-not-now");
            await AfPollAsync(client, stage);
            Check.Equal("reason-not-now", stage.SwapSidesReason);
            Check.False(stage.SwapSidesCommand.CanExecute(null), "The swap is not offered while the Agent does not allow it.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-layout the panes follow the Agent's answer");
    }

    // An Agent that has no layout: the same order, no heading, no button, no sentence, nothing sent; asked once.
    private static async Task RigLayoutOfAnAgentWithoutItIsTheOldScreenAsync()
    {
        var client = new RigFake();
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            await AfPollAsync(client, stage);
            Check.Equal(1, client.RigReads);
            Check.Equal("CAM-A,CAM-B", string.Join(",", RigPaneAliases(stage)));
            Check.False(stage.IsRigLayoutAvailable, "No layout is shown.");
            Check.True(stage.RigLayoutLine.Length == 0 && stage.RigLayoutRecordNote.Length == 0 && stage.SwapSidesReason.Length == 0,
                "No sentence of the layout is shown.");
            foreach (var pane in stage.Panes)
                Check.True(pane.HeadingText.Length == 0 && !pane.IsHeadingVisible, "No band is shown.");
            Check.False(stage.SwapSidesCommand.CanExecute(null), "No swap is taken.");
            Check.False(stage.SwapSidesByDropCommand.CanExecute(new WpdBandDrop("CAM-A", "CAM-B")), "No drop is taken.");
            stage.SwapSidesByDropCommand.Execute(new WpdBandDrop("CAM-A", "CAM-B"));
            await OneSettleAsync();
            Check.Equal(0, client.SwapPresses.Count);

            // A client that has no part of it at all is the same.
            var plain = new FakeClient();
            var (plainStage, plainRoot) = AfStage(plain);
            try
            {
                await AfPollAsync(plain, plainStage);
                Check.Equal("CAM-A,CAM-B", string.Join(",", RigPaneAliases(plainStage)));
                Check.False(plainStage.IsRigLayoutAvailable, "A client without the part shows no layout.");
            }
            finally
            {
                plainStage.Close();
                plainRoot.Delete(recursive: true);
            }
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-layout an Agent without the layout shows the old screen");
    }

    // The left button and the right button find their rows by the alias the layout names, and Ctrl+F goes left first.
    private static async Task RigLayoutAfButtonsFollowTheAliasAsync()
    {
        var client = new RigFake { Layout = RigLayoutOf(1, "CAM-B", "CAM-A") };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            Check.True(stage.AfOneCommand.CanExecute("Left") && stage.AfOneCommand.CanExecute("Right"), "Both buttons can be pressed.");
            Check.True(stage.AfLeftName.Contains("CAM-B", StringComparison.Ordinal) && stage.AfLeftName.StartsWith("左", StringComparison.Ordinal),
                "The left button names the camera that is shown at the left.");
            Check.True(stage.AfRightName.Contains("CAM-A", StringComparison.Ordinal) && stage.AfRightName.StartsWith("右", StringComparison.Ordinal),
                "The right button names the camera that is shown at the right.");

            stage.AfOneCommand.Execute("Left");
            await OneSettleAsync();
            Check.Equal("CAM-B", string.Join(",", client.FocusAliases));

            await AfPollAsync(client, stage);
            stage.AfOneCommand.Execute("Right");
            await OneSettleAsync();
            Check.Equal("CAM-B,CAM-A", string.Join(",", client.FocusAliases));

            // Ctrl+F sends to the camera at the left first.
            client.FocusAliases.Clear();
            await AfPollAsync(client, stage);
            stage.FocusAtFramesCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal("CAM-B", client.FocusAliases.FirstOrDefault() ?? string.Empty);

            // The second camera waits for the next state, as before; let it end.
            await AfPollAsync(client, stage);
            await OneSettleAsync();
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-layout the AF buttons and Ctrl+F follow the layout by alias");
    }

    // A drop of one band on the other sends one swap with the serial that was on the screen; a drop anywhere else sends nothing.
    private static async Task RigLayoutDropSendsOneSwapAsync()
    {
        var client = new RigFake { Layout = RigLayoutOf(7, "CAM-A", "CAM-B") };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            var drop = new WpdBandDrop("CAM-A", "CAM-B");
            Check.True(stage.SwapSidesByDropCommand.CanExecute(drop), "A band dropped on the other band is taken.");
            foreach (var other in new[] { new WpdBandDrop("CAM-A", "CAM-A"), new WpdBandDrop("CAM-A", "CAM-X"), new WpdBandDrop("CAM-X", "CAM-B") })
            {
                Check.False(stage.SwapSidesByDropCommand.CanExecute(other), "A drop that is not one band on the other is not taken.");
                stage.SwapSidesByDropCommand.Execute(other);
            }

            await OneSettleAsync();
            Check.Equal(0, client.SwapPresses.Count);

            client.AfterSwap = _ => client.Layout = RigLayoutOf(8, "CAM-B", "CAM-A");
            stage.SwapSidesByDropCommand.Execute(drop);
            await OneSettleAsync();
            Check.Equal("7", string.Join(",", client.SwapPresses));
            Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(stage)));
            Check.Equal(string.Empty, stage.Notice);
            Check.Equal(0, client.FocusAliases.Count);
            Check.Equal(0, client.Calls.Count);

            // The button is the same press, with the serial the screen holds now.
            await AfPollAsync(client, stage);
            Check.True(stage.SwapSidesCommand.CanExecute(null), "The button can be pressed while the Agent allows the swap.");
            client.AfterSwap = _ => client.Layout = RigLayoutOf(9, "CAM-A", "CAM-B");
            stage.SwapSidesCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal("7,8", string.Join(",", client.SwapPresses));
            Check.Equal("CAM-A,CAM-B", string.Join(",", RigPaneAliases(stage)));
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-layout one drop or one press sends one swap");
    }

    // A swap that the Agent refuses is told in the sentence the Agent gives when its layout is read again, not in the sentence of the refusal.
    private static async Task RigLayoutRefusalShowsTheReadAgainReasonAsync()
    {
        var client = new RigFake { Layout = RigLayoutOf(4, "CAM-A", "CAM-B") };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            client.OnSwap = _ => OnePressNotAllowed("seenSerialChanged", "refusal-sentence");
            client.AfterSwap = _ => client.Layout = RigLayoutOf(5, "CAM-B", "CAM-A", swapAllowed: false, swapReason: "reason-read-again");
            stage.SwapSidesCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(1, client.SwapPresses.Count);
            Check.Equal("reason-read-again", stage.Notice);
            Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(stage)));
            Check.Equal("reason-read-again", stage.SwapSidesReason);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-layout a refused swap shows the reason read again");
    }

    // One drag makes at most one drop, and only on the band of the other camera.
    private static void RigLayoutBandDragModel()
    {
        var drag = new WpdBandDrag();
        Check.True(drag.End("CAM-B") is null, "Nothing was grabbed, so nothing is dropped.");
        drag.Begin("CAM-A");
        Check.True(drag.End(null) is null, "A release over no band drops nothing.");
        Check.False(drag.IsActive, "A release ends the drag.");
        drag.Begin("CAM-A");
        Check.True(drag.End("CAM-A") is null, "A release over the band that was grabbed drops nothing.");
        drag.Begin("CAM-A");
        drag.Cancel();
        Check.True(drag.End("CAM-B") is null, "A drag whose capture was lost drops nothing.");
        drag.Begin("CAM-A");
        var drop = drag.End("CAM-B");
        Check.True(drop is { FromAlias: "CAM-A", OnAlias: "CAM-B" }, "One band on the other is one drop.");
        Check.True(drag.End("CAM-B") is null, "A second release gives no second drop.");
        drag.Begin(string.Empty);
        Check.False(drag.IsActive, "A band without a camera starts no drag.");

        Console.WriteLine("  wpd-rig-layout the band drag makes one drop at most");
    }

    // The side word of a camera comes from the layout; without one it is the place of the camera in the Agent's list, as it was.
    private static void RigLayoutSideWords()
    {
        var swapped = WpdRigLayoutView.From(RigLayoutOf(1, "CAM-B", "CAM-A"));
        Check.Equal("左", WpdRigPlacement.SideWordOf("CAM-B", 1, swapped));
        Check.Equal("右", WpdRigPlacement.SideWordOf("CAM-A", 0, swapped));
        Check.Equal("左", WpdRigPlacement.SideWordOf("CAM-A", 0, null));
        Check.Equal("右", WpdRigPlacement.SideWordOf("CAM-B", 1, null));
        Check.Equal(WpdJoinedAfFrameLook.NameOf(0, true), WpdJoinedAfFrameLook.NameOf("左", true));
        Check.Equal(WpdJoinedAfFrameLook.NameOf(1, false), WpdJoinedAfFrameLook.NameOf("右", false));

        Console.WriteLine("  wpd-rig-layout the side words follow the layout");
    }

    // The window shows a band on each pane and the button only while the Agent answers a layout, and the bands are in the answer's order.
    private static async Task RigLayoutWindowAsync()
    {
        var client = new RigFake { Layout = RigLayoutOf(1, "CAM-B", "CAM-A"), FrameFor = AfFrames() };
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-rig-layout-window-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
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
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            stage.SetScreenAllowsActions(true);
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            await AfPollAsync(client, stage);
            window.UpdateLayout();

            var bands = VisualDescendants<Border>(window)
                .Where(border => AutomationProperties.GetAutomationId(border) == "WpdPaneBand" && border.IsVisible)
                .OrderBy(border => border.TransformToAncestor(window).Transform(new Point(0, 0)).X).ToArray();
            Check.Equal(2, bands.Length);
            Check.Equal("CAM-B,CAM-A", string.Join(",", bands.Select(band => ((WpdLivePaneViewModel)band.DataContext).Alias)));
            Check.Equal("heading-left-CAM-B", ((WpdLivePaneViewModel)bands[0].DataContext).HeadingText);

            var swap = VisualDescendants<Button>(window).Single(button => AutomationProperties.GetAutomationId(button) == "WpdSwapSides");
            Check.True(swap.IsVisible, "The swap button is shown while the Agent answers a layout.");
            Check.True(ReferenceEquals(swap.Command, stage.SwapSidesCommand), "The button is bound to the one command.");

            // An Agent that answers none: no band and no button.
            client.Layout = null;
            await AfPollAsync(client, stage);
            window.UpdateLayout();
            Check.False(VisualDescendants<Border>(window).Any(border =>
                AutomationProperties.GetAutomationId(border) == "WpdPaneBand" && border.IsVisible), "No band is shown without a layout.");
            Check.False(swap.IsVisible, "No swap button is shown without a layout.");
        }
        finally
        {
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-layout the window shows the bands and the button only with a layout");
    }
}
