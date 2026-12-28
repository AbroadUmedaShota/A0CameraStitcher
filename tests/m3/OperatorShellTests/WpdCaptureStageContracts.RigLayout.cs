using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Controls;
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
        await RigLayoutDropNotTakenSaysTheReasonAsync();
        await RigLayoutIsKeptWhenOneReadIsRefusedAsync();
        await RigLayoutSideAfWaitsForTheLayoutAfterAPressAsync();
        await RigLayoutSetAsideReadsDoNotHideAnotherIssueAsync();
        await RigLayoutPressNotSentSaysTheReasonAsync();
        await RigLayoutDropNotTakenDoesNotCoverAnotherNoticeAsync();
        await RigLayoutRefusalOfOneTurnIsNotToldForAnotherAsync();
        RigLayoutBandDragModel();
        RigLayoutSideWords();
        await RigLayoutWindowAsync();
        await RigTurnAllAsync();
    }

    // The groups that the turn of a camera's picture touches, run alone (--wpd-rig-turn). The windows are not resized, so the group runs on
    // a screen of any width.
    public static async Task RunRigTurnAsync()
    {
        await RigLayoutAllAsync();
        await MagnifierAllAsync();
        await AfAreaWindowAsync();
        await LiveGridPerCameraWindowAsync();
    }

    // The one place that makes an answer of rigLayout: the names of the answer's parts are used here and nowhere else in this group.
    // The turn (stage 2): turnAllowed null is an Agent that offers no turn (turn is null); a value is the Agent's turn.allowed.
    private static WpdV3RigLayout RigLayoutOf(int serial, string left, string right, bool swapAllowed = true, string swapReason = "",
        int leftTurns = 0, int rightTurns = 0, bool? turnAllowed = null, string turnReason = "") => new()
    {
        RigLayoutSerial = serial,
        Left = new WpdV3RigLayoutSide { Camera = left, QuarterTurns = leftTurns, Heading = $"heading-left-{left}" },
        Right = new WpdV3RigLayoutSide { Camera = right, QuarterTurns = rightTurns, Heading = $"heading-right-{right}" },
        Calibrated = false,
        Line = $"line-{serial}",
        RecordNote = $"record-note-{serial}",
        SwapSides = new WpdV3RigLayoutChange { Allowed = swapAllowed, Reason = swapReason },
        Turn = turnAllowed is { } allowed ? new WpdV3RigLayoutChange { Allowed = allowed, Reason = turnReason } : null,
    };

    // A client that has the layout. Nothing set: the Agent has none and refuses the read as unsupported.
    private class RigFake : FakeClient, IWpdRigLayoutClient
    {
        public WpdV3RigLayout? Layout { get; set; }
        public int RigReads { get; private set; }
        public List<int> SwapPresses { get; } = [];
        public Func<int, WpdV3Refusal?>? OnSwap { get; set; }

        // What the Agent holds after a press: set by the test, as the Agent changes its own answer.
        public Action<int>? AfterSwap { get; set; }

        // Holds the next read of the layout until the task it gives ends (used once): a read that a state read is in the middle of.
        public Func<Task>? ReadGate { get; set; }

        // A read that the Agent refuses for a reason other than "no such part" (#464 M-10). It wins over Layout while it is set.
        public WpdV3Refusal? ReadRefusal { get; set; }

        public async Task<WpdV3Reply<WpdV3RigLayout>> ReadRigLayoutAsync(CancellationToken cancellationToken = default)
        {
            RigReads++;
            if (ReadGate is { } gate)
            {
                ReadGate = null;
                await gate();
            }

            if (ReadRefusal is { } refusal)
                return WpdV3Reply<WpdV3RigLayout>.Refused(refusal);
            return Layout is { } answer
                ? WpdV3Reply<WpdV3RigLayout>.Accepted(answer)
                : WpdV3Reply<WpdV3RigLayout>.Refused(AfUnsupported());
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

        // An Agent of stage 1 offers no turn: it refuses both turn presses as unknown. An Agent of stage 2 (OffersTurns) takes TurnCamera
        // and TurnBoth; the screen sends TurnBoth only for the press of the two buttons beside the swap (#464 M-14).
        public List<WpdV3Press> TurnPresses { get; } = [];
        public bool OffersTurns { get; set; }
        public List<WpdV3TurnCameraPress> TurnCameraPresses { get; } = [];
        public Func<WpdV3TurnCameraPress, WpdV3Refusal?>? OnTurn { get; set; }
        public Action<WpdV3TurnCameraPress>? AfterTurn { get; set; }

        public Task<WpdV3Reply<WpdV3PressResult>> TurnCameraAsync(WpdV3TurnCameraPress press, CancellationToken cancellationToken = default)
        {
            TurnPresses.Add(WpdV3Press.TurnCamera);
            if (!OffersTurns)
                return Task.FromResult(WpdV3Reply<WpdV3PressResult>.Refused(DismissUnknownPress()));
            TurnCameraPresses.Add(press);
            var refusal = OnTurn?.Invoke(press);
            AfterTurn?.Invoke(press);
            return Task.FromResult(refusal is { } refused
                ? WpdV3Reply<WpdV3PressResult>.Refused(refused)
                : WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult
                    { Press = WpdV3Press.TurnCamera, PressId = "test-press", SeenSerial = press.SeenRigLayoutSerial }));
        }

        public List<WpdV3TurnBothPress> TurnBothPresses { get; } = [];
        public Func<WpdV3TurnBothPress, WpdV3Refusal?>? OnTurnBoth { get; set; }
        public Action<WpdV3TurnBothPress>? AfterTurnBoth { get; set; }

        public Task<WpdV3Reply<WpdV3PressResult>> TurnBothAsync(WpdV3TurnBothPress press, CancellationToken cancellationToken = default)
        {
            TurnPresses.Add(WpdV3Press.TurnBoth);
            if (!OffersTurns)
                return Task.FromResult(WpdV3Reply<WpdV3PressResult>.Refused(DismissUnknownPress()));
            TurnBothPresses.Add(press);
            var refusal = OnTurnBoth?.Invoke(press);
            AfterTurnBoth?.Invoke(press);
            return Task.FromResult(refusal is { } refused
                ? WpdV3Reply<WpdV3PressResult>.Refused(refused)
                : WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult
                    { Press = WpdV3Press.TurnBoth, PressId = "test-press", SeenSerial = press.SeenRigLayoutSerial, TurnBoth = press }));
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
                stage.DropBand(other);
            }

            await OneSettleAsync();
            Check.Equal(0, client.SwapPresses.Count);

            // The window tells every drop through DropBand: the taken one is one press, by this entrance and not by the command alone.
            client.AfterSwap = _ => client.Layout = RigLayoutOf(8, "CAM-B", "CAM-A");
            stage.DropBand(drop);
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

    // #464 M-8: a band dropped on the band of the other camera while the Agent does not allow the swap is not taken, and the person, who has
    // not seen the button, is told the Agent's reason in the notice. Nothing is sent and the layout is not read again. A drop on the same band,
    // on a camera that is not in the layout or outside the bands says nothing, as before; so does an Agent that gives no reason.
    private static async Task RigLayoutDropNotTakenSaysTheReasonAsync()
    {
        var client = new RigFake { Layout = RigLayoutOf(3, "CAM-A", "CAM-B", swapAllowed: false, swapReason: "reason-drop-not-now") };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            var drop = new WpdBandDrop("CAM-A", "CAM-B");
            Check.False(stage.SwapSidesByDropCommand.CanExecute(drop), "The drop is not taken while the Agent does not allow the swap.");
            Check.Equal(string.Empty, stage.Notice);

            foreach (var other in new[] { new WpdBandDrop("CAM-A", "CAM-A"), new WpdBandDrop("CAM-A", "CAM-X"), new WpdBandDrop("CAM-X", "CAM-B") })
            {
                stage.DropBand(other);
                await OneSettleAsync();
                Check.Equal(string.Empty, stage.Notice);
            }

            var readsBefore = client.RigReads;
            stage.DropBand(drop);
            await OneSettleAsync();
            Check.Equal("reason-drop-not-now", stage.Notice);
            Check.Equal(0, client.SwapPresses.Count);
            Check.Equal(readsBefore, client.RigReads);
            Check.Equal(0, client.FocusAliases.Count);
            Check.Equal(0, client.Calls.Count);
            Check.Equal("CAM-A,CAM-B", string.Join(",", RigPaneAliases(stage)));
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        // An Agent that does not allow the swap and gives no reason: the drop says nothing.
        var silent = new RigFake { Layout = RigLayoutOf(4, "CAM-A", "CAM-B", swapAllowed: false, swapReason: string.Empty) };
        var (silentStage, silentRoot) = AfStage(silent);
        try
        {
            await AfPollAsync(silent, silentStage);
            silentStage.DropBand(new WpdBandDrop("CAM-A", "CAM-B"));
            await OneSettleAsync();
            Check.Equal(string.Empty, silentStage.Notice);
            Check.Equal(0, silent.SwapPresses.Count);
        }
        finally
        {
            silentStage.Close();
            silentRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-layout a drop that is not taken tells the Agent's reason and sends nothing");
    }

    // #464 M-10: a read of the layout that the Agent refuses for a reason other than "no such part" does not send the screen back to the old
    // order for that pass once a layout has been read. The headings, the angle, the order and the target of the AF button stay as the last
    // answer had them. Before any read, and for "no such part", the screen is as it was.
    private static async Task RigLayoutIsKeptWhenOneReadIsRefusedAsync()
    {
        var client = new RigFake { OffersTurns = true, Layout = RigLayoutOf(5, "CAM-B", "CAM-A", leftTurns: 1, turnAllowed: true) };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(stage)));
            Check.Equal(90.0, AfPane(stage, "CAM-B").PictureAngle);

            client.ReadRefusal = OnePressNotAllowed("busy-now", "busy-sentence");
            await AfPollAsync(client, stage);
            Check.True(stage.IsRigLayoutAvailable, "The layout of the last answer is kept while one read is refused.");
            Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(stage)));
            Check.Equal("heading-left-CAM-B", AfPane(stage, "CAM-B").HeadingText);
            Check.Equal("heading-right-CAM-A", AfPane(stage, "CAM-A").HeadingText);
            Check.Equal(90.0, AfPane(stage, "CAM-B").PictureAngle);
            Check.Equal("line-5", stage.RigLayoutLine);
            Check.True(stage.IsRigLayoutTurnOffered && stage.SwapSidesCommand.CanExecute(null), "The buttons stay.");

            // The AF button of the left goes to the camera that is shown at the left, as before the refused read.
            Check.True(stage.AfOneCommand.CanExecute("Left"), "The left AF button can be pressed.");
            stage.AfOneCommand.Execute("Left");
            await OneSettleAsync();
            Check.Equal("CAM-B", string.Join(",", client.FocusAliases));

            // The next read that is answered is the answer.
            client.ReadRefusal = null;
            client.Layout = RigLayoutOf(6, "CAM-A", "CAM-B");
            await AfPollAsync(client, stage);
            Check.Equal("CAM-A,CAM-B", string.Join(",", RigPaneAliases(stage)));
            Check.Equal("line-6", stage.RigLayoutLine);

            // "No such part" is still the old screen, also after a layout was read.
            client.Layout = null;
            await AfPollAsync(client, stage);
            Check.False(stage.IsRigLayoutAvailable, "A read refused as unsupported leaves no layout.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        // Before any layout has been read, a refused read leaves none, and is made again at the next pass.
        var fresh = new RigFake { ReadRefusal = OnePressNotAllowed("busy-now", "busy-sentence"), Layout = RigLayoutOf(1, "CAM-B", "CAM-A") };
        var (freshStage, freshRoot) = AfStage(fresh);
        try
        {
            await AfPollAsync(fresh, freshStage);
            Check.False(freshStage.IsRigLayoutAvailable, "No layout is kept when none has been read.");
            Check.Equal("CAM-A,CAM-B", string.Join(",", RigPaneAliases(freshStage)));
            fresh.ReadRefusal = null;
            await AfPollAsync(fresh, freshStage);
            Check.True(freshStage.IsRigLayoutAvailable, "The read is made again at the next pass.");
            Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(freshStage)));
        }
        finally
        {
            freshStage.Close();
            freshRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-layout one refused read keeps the layout of the last answer");
    }

    // A read of the layout whose answer the client set aside (#465): the rule is test data, not the client's wording.
    private static WpdV3Refusal RigNotUsed(string rule = "rule-of-the-test") => new()
    {
        ResultCode = WpdCameraAgentProtocolV3Codec.RigLayoutNotUsedResultCode,
        Detail = rule,
    };

    // #464 U1: the answer to a press of the placement carries no layout. While the reads after a press that was taken are set aside, the AF
    // buttons of one camera, which find their camera by the order on the screen, are held; the next read that gives the layout lets them go.
    // A press the Agent refused changed nothing and holds nothing. Ctrl+F (the AF of both cameras) is not held.
    private static async Task RigLayoutSideAfWaitsForTheLayoutAfterAPressAsync()
    {
        var client = new RigFake { OffersTurns = true, Layout = RigLayoutOf(1, "CAM-B", "CAM-A", turnAllowed: true) };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            Check.True(stage.AfOneCommand.CanExecute("Left") && stage.AfOneCommand.CanExecute("Right"), "Both buttons can be pressed.");

            // A swap that is taken, and a read after it that is set aside.
            client.AfterSwap = _ => client.ReadRefusal = RigNotUsed();
            stage.SwapSidesCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(1, client.SwapPresses.Count);
            Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(stage)));
            Check.False(stage.AfOneCommand.CanExecute("Left") || stage.AfOneCommand.CanExecute("Right"),
                "The AF buttons of one camera are held while the layout after the swap is not read.");
            Check.Equal(WpdCaptureStageViewModel.AfWaitForPreviousText, stage.AfLeftHelp);
            Check.True(stage.FocusAtFramesCommand.CanExecute(null), "Ctrl+F and the button of both cameras are not held.");
            stage.AfOneCommand.Execute("Left");
            await OneSettleAsync();
            Check.Equal(0, client.FocusAliases.Count);

            // A pass whose read is set aside again keeps them held.
            await AfPollAsync(client, stage);
            Check.False(stage.AfOneCommand.CanExecute("Left"), "A read set aside again keeps the button held.");

            // The next read that gives the layout lets them go, and the left button goes to the camera now at the left.
            client.ReadRefusal = null;
            client.Layout = RigLayoutOf(2, "CAM-A", "CAM-B", turnAllowed: true);
            await AfPollAsync(client, stage);
            Check.True(stage.AfOneCommand.CanExecute("Left") && stage.AfOneCommand.CanExecute("Right"), "The layout is read: both can be pressed.");
            stage.AfOneCommand.Execute("Left");
            await OneSettleAsync();
            Check.Equal("CAM-A", string.Join(",", client.FocusAliases));

            // A press the Agent refuses holds nothing, even when the read after it is set aside.
            await AfPollAsync(client, stage);
            client.OnTurnBoth = _ => OnePressNotAllowed("busy-now", "busy-sentence");
            client.AfterTurnBoth = _ => client.ReadRefusal = RigNotUsed();
            stage.TurnBothClockwiseCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(1, client.TurnBothPresses.Count);
            Check.True(stage.AfOneCommand.CanExecute("Left") && stage.AfOneCommand.CanExecute("Right"), "A refused press holds nothing.");

            // A turn of one camera that is taken holds them as the swap does.
            client.OnTurnBoth = null;
            client.AfterTurnBoth = null;
            client.ReadRefusal = null;
            await AfPollAsync(client, stage);
            client.AfterTurn = _ => client.ReadRefusal = RigNotUsed();
            stage.TurnCameraClockwiseCommand.Execute("CAM-A");
            await OneSettleAsync();
            Check.Equal(1, client.TurnCameraPresses.Count);
            Check.False(stage.AfOneCommand.CanExecute("Left") || stage.AfOneCommand.CanExecute("Right"),
                "A turn that is taken holds the buttons until the layout is read.");
            client.ReadRefusal = null;
            await AfPollAsync(client, stage);
            Check.True(stage.AfOneCommand.CanExecute("Left"), "The layout is read: the button can be pressed.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-layout the AF buttons of one camera wait for the layout after a press of the placement");
    }

    // #464 U2: the layout is read at every pass. A read that is set aside is told in the diagnostics only while no other issue is told there:
    // the issue of another read is not written over by the reads set aside after it.
    private static async Task RigLayoutSetAsideReadsDoNotHideAnotherIssueAsync()
    {
        var client = new RigFake { Layout = RigLayoutOf(1, "CAM-A", "CAM-B") };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            Check.Equal(string.Empty, RigStageIssueLine(stage));

            // With no other issue, the read set aside is told.
            client.ReadRefusal = RigNotUsed("rule-one");
            await AfPollAsync(client, stage);
            await AfPollAsync(client, stage);
            Check.True(RigStageIssueLine(stage).EndsWith("read rig layout answer not used: rule-one", StringComparison.Ordinal),
                "The read set aside is told while no other issue is.");
            Check.Equal(0, RigSetAsideLines(stage).Length);

            // A state read that is refused is told over it, and the reads set aside after it do not write over that.
            client.StateReplyOverride = () => Task.FromResult(WpdV3Reply<WpdV3StateResult>.Refused(OnePressNotAllowed("busy-now", "busy-sentence")));
            await stage.PollOnceAsync();
            await System.Windows.Threading.Dispatcher.Yield();
            client.StateReplyOverride = null;
            var other = RigStageIssueLine(stage);
            Check.True(other.Contains("read state refused", StringComparison.Ordinal), "The refused state read is told.");
            var readsBefore = client.RigReads;
            for (var pass = 0; pass < 3; pass++)
                await AfPollAsync(client, stage);
            Check.Equal(readsBefore + 3, client.RigReads);
            Check.Equal(other, RigStageIssueLine(stage));

            // #464 S4: the read set aside is still told, in a line of its own that holds the rule only, and the passes do not add lines.
            var told = RigSetAsideLines(stage);
            Check.Equal(1, told.Length);
            Check.True(told[0].EndsWith("=rule-one", StringComparison.Ordinal), "The rule of the read set aside is told beside the other issue.");
            client.ReadRefusal = RigNotUsed("rule-two");
            for (var pass = 0; pass < 3; pass++)
                await AfPollAsync(client, stage);
            told = RigSetAsideLines(stage);
            Check.Equal(1, told.Length);
            Check.True(told[0].EndsWith("=rule-two", StringComparison.Ordinal), "The line holds the rule of the last read set aside.");
            Check.False(told[0].Contains("CAM-", StringComparison.Ordinal), "The line holds no value of the answer.");
            Check.Equal(other, RigStageIssueLine(stage));
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-layout reads set aside again do not hide another issue from the diagnostics");
    }

    // The lines of the diagnostic text that tell the rule of a read of the layout that was set aside while another issue holds the issue line.
    private static string[] RigSetAsideLines(WpdCaptureStageViewModel stage) =>
        stage.DiagnosticText.Split('\n').Select(line => line.TrimEnd('\r'))
            .Where(line => line.Contains("State last rig layout answer not used=", StringComparison.Ordinal)).ToArray();

    // Starts a state read whose read of the layout is held, makes a press while it waits, and lets the read give the next layout before the
    // press goes out: the press then names a serial that is no longer the one on the screen.
    private static async Task RigPressWhileTheLayoutChangesAsync(RigFake client, WpdCaptureStageViewModel stage, Action press, WpdV3RigLayout next)
    {
        var gate = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        client.ReadGate = () => gate.Task;
        client.States.Enqueue(State("state-live-ready"));
        var poll = stage.PollOnceAsync();
        press();
        client.Layout = next;
        gate.SetResult();
        await poll;
        await OneSettleAsync();
    }

    // #464 L-10: a press of the placement that the screen does not send because the layout changed while it waited is not dropped without a
    // word: the Agent's own reason for the layout now on the screen is told, as for a band drop that is not taken. Nothing is sent, and a
    // layout that still allows the press gives no reason and says nothing.
    private static async Task RigLayoutPressNotSentSaysTheReasonAsync()
    {
        var client = new RigFake { OffersTurns = true, Layout = RigLayoutOf(20, "CAM-A", "CAM-B", turnAllowed: true) };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            await RigPressWhileTheLayoutChangesAsync(client, stage, () => stage.SwapSidesCommand.Execute(null),
                RigLayoutOf(21, "CAM-B", "CAM-A", swapAllowed: false, swapReason: "reason-swap-after-change", turnAllowed: true));
            Check.Equal(0, client.SwapPresses.Count);
            Check.Equal("reason-swap-after-change", stage.Notice);

            client.Layout = RigLayoutOf(22, "CAM-B", "CAM-A", turnAllowed: true);
            await AfPollAsync(client, stage);
            await RigPressWhileTheLayoutChangesAsync(client, stage, () => stage.TurnCameraClockwiseCommand.Execute("CAM-A"),
                RigLayoutOf(23, "CAM-B", "CAM-A", turnAllowed: false, turnReason: "reason-turn-after-change"));
            Check.Equal(0, client.TurnCameraPresses.Count);
            Check.Equal("reason-turn-after-change", stage.Notice);

            client.Layout = RigLayoutOf(24, "CAM-B", "CAM-A", turnAllowed: true);
            await AfPollAsync(client, stage);
            await RigPressWhileTheLayoutChangesAsync(client, stage, () => stage.TurnBothClockwiseCommand.Execute(null),
                RigLayoutOf(25, "CAM-B", "CAM-A", turnAllowed: false, turnReason: "reason-both-after-change"));
            Check.Equal(0, client.TurnBothPresses.Count);
            Check.Equal("reason-both-after-change", stage.Notice);

            // A layout that still allows the swap gives no reason: nothing is said, and nothing is sent.
            client.Layout = RigLayoutOf(26, "CAM-B", "CAM-A", turnAllowed: true);
            await AfPollAsync(client, stage);
            await RigPressWhileTheLayoutChangesAsync(client, stage, () => stage.SwapSidesCommand.Execute(null),
                RigLayoutOf(27, "CAM-A", "CAM-B", turnAllowed: true));
            Check.Equal(0, client.SwapPresses.Count);
            Check.Equal(string.Empty, stage.Notice);
            Check.Equal(0, client.FocusAliases.Count);
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-layout a press of the placement not sent after the layout changed tells the Agent's reason");
    }

    // #464 S3: the reason of a band drop that is not taken fills an empty notice or replaces an earlier reason of the placement, and is never
    // written over a notice of another kind. Here that other notice is the one of a press whose answer did not come (the first text a person
    // needs to act on); the reason of the drop is told once that notice is gone.
    private static async Task RigLayoutDropNotTakenDoesNotCoverAnotherNoticeAsync()
    {
        var client = new RigFake { Layout = RigLayoutOf(3, "CAM-A", "CAM-B", swapAllowed: false, swapReason: "reason-drop-first") };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            var drop = new WpdBandDrop("CAM-A", "CAM-B");

            // A press whose answer did not come: the notice that says so is shown, and the drop does not take its place.
            client.FocusFailure = _ => new IOException("answer did not come");
            Check.True(stage.AfOneCommand.CanExecute("Left"), "The AF button of the left camera can be pressed.");
            stage.AfOneCommand.Execute("Left");
            await OneSettleAsync();
            Check.Equal(WpdCaptureStageViewModel.UnconfirmedOperation, stage.Notice);
            client.FocusFailure = null;
            await AfPollAsync(client, stage);
            Check.True(stage.IsRigLayoutAvailable, "The layout is read again once the state is back.");
            Check.Equal(WpdCaptureStageViewModel.UnconfirmedOperation, stage.Notice);
            stage.DropBand(drop);
            await OneSettleAsync();
            Check.Equal(WpdCaptureStageViewModel.UnconfirmedOperation, stage.Notice);
            Check.Equal(0, client.SwapPresses.Count);
            // #304: the notice stays, and the Agent's reason of the drop is shown in the line of its own (W2), as the Agent gave it.
            Check.Equal("reason-drop-first", stage.PlacementAsideReason);
            Check.True(stage.IsPlacementAsideReasonVisible, "The line of the reason is shown beside the notice.");

            // With no notice shown, the reason is told; a later reason of the placement replaces it, as the layout on the screen changed.
            await AfPollAsync(client, stage);
            stage.AfOneCommand.Execute("Left");
            await OneSettleAsync();
            Check.Equal(string.Empty, stage.Notice);
            Check.Equal(string.Empty, stage.PlacementAsideReason);
            Check.False(stage.IsPlacementAsideReasonVisible, "The next press of any kind takes the line away.");
            stage.DropBand(drop);
            await OneSettleAsync();
            Check.Equal("reason-drop-first", stage.Notice);
            client.Layout = RigLayoutOf(4, "CAM-A", "CAM-B", swapAllowed: false, swapReason: "reason-drop-later");
            await AfPollAsync(client, stage);
            Check.Equal("reason-drop-first", stage.Notice);
            stage.DropBand(drop);
            await OneSettleAsync();
            Check.Equal("reason-drop-later", stage.Notice);

            // A notice of another kind that comes after the reason is kept as well.
            client.FocusFailure = _ => new IOException("answer did not come");
            await AfPollAsync(client, stage);
            stage.AfOneCommand.Execute("Left");
            await OneSettleAsync();
            client.FocusFailure = null;
            await AfPollAsync(client, stage);
            Check.Equal(WpdCaptureStageViewModel.UnconfirmedOperation, stage.Notice);
            stage.DropBand(drop);
            await OneSettleAsync();
            Check.Equal(WpdCaptureStageViewModel.UnconfirmedOperation, stage.Notice);
            Check.Equal(0, client.SwapPresses.Count);
            Check.Equal("reason-drop-later", stage.PlacementAsideReason);

            // The reason follows the layout on the screen: an Agent that gives no reason leaves the line empty, and the notice stays.
            client.Layout = RigLayoutOf(5, "CAM-A", "CAM-B", swapAllowed: false, swapReason: string.Empty);
            await AfPollAsync(client, stage);
            stage.DropBand(drop);
            await OneSettleAsync();
            Check.Equal(WpdCaptureStageViewModel.UnconfirmedOperation, stage.Notice);
            Check.Equal(string.Empty, stage.PlacementAsideReason);
            Check.False(stage.IsPlacementAsideReasonVisible, "No reason of the Agent, no line.");
            Check.Equal(0, client.SwapPresses.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-layout a drop that is not taken does not cover another notice, and its reason is shown beside it");
    }

    // #464 S2: whether a press was refused is kept in the call of that press. A turn that the Agent refused is told in its own reason; the next
    // press of another turn button that the Agent takes is told nothing, whatever the refusal before it left behind.
    private static async Task RigLayoutRefusalOfOneTurnIsNotToldForAnotherAsync()
    {
        var client = new RigFake { OffersTurns = true, Layout = RigLayoutOf(1, "CAM-A", "CAM-B", turnAllowed: true) };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            client.OnTurn = _ => OnePressNotAllowed("busy-now", "busy-sentence");
            client.AfterTurn = _ => client.Layout = RigLayoutOf(2, "CAM-A", "CAM-B", turnAllowed: false, turnReason: "reason-turn-refused");
            stage.TurnCameraClockwiseCommand.Execute("CAM-A");
            await OneSettleAsync();
            Check.Equal(1, client.TurnCameraPresses.Count);
            Check.Equal("reason-turn-refused", stage.Notice);

            // The Agent allows a turn again; the press of both cameras is taken, and nothing of the refusal before it is told.
            client.OnTurn = null;
            client.AfterTurn = null;
            client.Layout = RigLayoutOf(3, "CAM-A", "CAM-B", turnAllowed: true);
            await AfPollAsync(client, stage);
            client.AfterTurnBoth = _ => client.Layout = RigLayoutOf(4, "CAM-A", "CAM-B", leftTurns: 1, rightTurns: 1, turnAllowed: true);
            stage.TurnBothClockwiseCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(1, client.TurnBothPresses.Count);
            Check.Equal(string.Empty, stage.Notice);

            // The same the other way: a refused press of both cameras is not told for the turn of one camera that is taken after it.
            client.OnTurnBoth = _ => OnePressNotAllowed("busy-now", "busy-sentence");
            client.AfterTurnBoth = _ => client.Layout = RigLayoutOf(5, "CAM-A", "CAM-B", leftTurns: 1, rightTurns: 1, turnAllowed: false, turnReason: "reason-both-refused");
            await AfPollAsync(client, stage);
            stage.TurnBothClockwiseCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(2, client.TurnBothPresses.Count);
            Check.Equal("reason-both-refused", stage.Notice);
            client.OnTurnBoth = null;
            client.AfterTurnBoth = null;
            client.Layout = RigLayoutOf(6, "CAM-A", "CAM-B", leftTurns: 1, rightTurns: 1, turnAllowed: true);
            await AfPollAsync(client, stage);
            stage.TurnCameraClockwiseCommand.Execute("CAM-B");
            await OneSettleAsync();
            Check.Equal(2, client.TurnCameraPresses.Count);
            Check.Equal(string.Empty, stage.Notice);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-layout the refusal of one turn press is not told for another");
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

            // The swap button is in the bubble of the placement, which [並び・向き] opens; it is not on the screen outside the bubble.
            var toggle = LiveGridNamed<ToggleButton>(window, "WpdCaptureStage_RigLayoutPanelToggle");
            Check.True(toggle.IsVisible, "The button of the placement is shown while the Agent answers a layout.");
            Check.False(VisualDescendants<Button>(window).Any(button => AutomationProperties.GetAutomationId(button) == "WpdSwapSides"),
                "The swap button is not on the screen outside the bubble.");
            var swap = RigBubbleButtons(window, "WpdSwapSides").Single();
            Check.True(RigVisibleIn(swap, RigBubble(window)), "The swap button is shown in the bubble while the Agent answers a layout.");
            Check.True(ReferenceEquals(swap.Command, stage.SwapSidesCommand), "The button is bound to the one command.");

            // An Agent that answers none: no band and no button.
            client.Layout = null;
            await AfPollAsync(client, stage);
            window.UpdateLayout();
            Check.False(VisualDescendants<Border>(window).Any(border =>
                AutomationProperties.GetAutomationId(border) == "WpdPaneBand" && border.IsVisible), "No band is shown without a layout.");
            Check.False(toggle.IsVisible, "No button of the placement is shown without a layout.");
            Check.False(RigVisibleIn(swap, RigBubble(window)), "No swap button is shown without a layout.");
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

    // ---- the turn of one camera's picture (stage 2) ----
    // The Agent answers how many clockwise quarter turns each side is shown with and whether a turn may be pressed now. The screen draws each
    // camera's own picture at that angle (the joined picture is not turned), turns the AF frames, the grid and the callout with it, takes a
    // click back to the pixel of the JPEG as the camera sent it, and sends one TurnCamera for one press. An Agent that answers no turn keeps
    // the screen as it was. The sentences below are test data, not the Agent's wording.

    private static async Task RigTurnAllAsync()
    {
        RigTurnClickReachesTheStoredPixel();
        RigTurnPlainPictureAndItsGridStayInThePane();
        RigTurnAnglesFollowTheAnswer();
        await RigTurnFixturesAsync();
        await RigTurnTwelvePlacementsAsync();
        await RigTurnOfAnAgentWithoutItAsync();
        await RigTurnSendsOnePressAsync();
        await RigTurnRefusalShowsTheReadAgainReasonAsync();
        await RigTurnChangedSerialSendsNothingAsync();
        await RigTurnBothSendsOnePressAsync();
        await RigTurnBothRefusalShowsTheReadAgainReasonAsync();
        await RigTurnBothChangedSerialSendsNothingAsync();
        await RigTurnBothIsNotOfferedWithoutTheTurnAsync();
        RigTurnSources();
        await RigTurnWindowAsync();
        await RigPanelAllAsync();
        await RigTurnGridAndCalloutAsync();
        await RigResultAllAsync();
    }

    // The pixel of the picture as the camera sent it (width x height) that is shown at (u, v) of the picture drawn turned by k clockwise
    // quarter turns: the rule of the Agent's quarter turn (UnturnPoint of quarter_turn.hpp), written out here so that the screen is held to it.
    private static (int X, int Y) RigUnturnPoint(int k, int u, int v, int width, int height) => k switch
    {
        0 => (u, v),
        1 => (v, height - 1 - u),
        2 => (width - 1 - u, height - 1 - v),
        3 => (width - 1 - v, u),
        _ => throw new ArgumentOutOfRangeException(nameof(k)),
    };

    private static bool RigSameRect(Rect expected, Rect actual, double tolerance) =>
        Math.Abs(expected.X - actual.X) <= tolerance && Math.Abs(expected.Y - actual.Y) <= tolerance &&
        Math.Abs(expected.Width - actual.Width) <= tolerance && Math.Abs(expected.Height - actual.Height) <= tolerance;

    private static bool RigInside(Rect inner, double width, double height, double tolerance) =>
        inner.Left >= -tolerance && inner.Top >= -tolerance && inner.Right <= width + tolerance && inner.Bottom <= height + tolerance;

    // R3 (click): a grid of the JPEG's pixels turned by k quarter turns with its layout transform, in a viewbox, in a landscape pane. The
    // middle of every shown pixel taken back into the grid's own coordinates (the map the window's click reads with GetPosition) is the middle
    // of the pixel the quarter turn put there, so the click reaches that pixel of the JPEG. The turned grid fits the pane and keeps its shape.
    private static void RigTurnClickReachesTheStoredPixel()
    {
        const int width = 640;
        const int height = 424;
        for (var k = 0; k < 4; k++)
        {
            var picture = new Grid { Width = width, Height = height, UseLayoutRounding = false };
            if (k != 0)
                picture.LayoutTransform = new RotateTransform(90.0 * k);
            var pane = new Grid { Width = 600, Height = 300 };
            pane.Children.Add(new Viewbox { Stretch = Stretch.Uniform, Child = picture });
            pane.Measure(new Size(600, 300));
            pane.Arrange(new Rect(0, 0, 600, 300));
            pane.UpdateLayout();

            var turnedWidth = k % 2 == 0 ? width : height;
            var turnedHeight = k % 2 == 0 ? height : width;
            var shown = picture.TransformToAncestor(pane).TransformBounds(new Rect(0, 0, width, height));
            Check.True(Math.Abs(shown.Width / shown.Height - (double)turnedWidth / turnedHeight) < 1e-6,
                $"k={k}: the picture is shown {turnedWidth} by {turnedHeight} in shape; it is {shown}.");
            Check.True(RigInside(shown, 600, 300, 0.5), $"k={k}: the turned picture stays inside the landscape pane; it is {shown}.");

            var scale = shown.Width / turnedWidth;
            var points = new[]
            {
                (0, 0), (turnedWidth - 1, 0), (0, turnedHeight - 1), (turnedWidth - 1, turnedHeight - 1), (turnedWidth / 2, turnedHeight / 2), (100, 50),
            };
            foreach (var (u, v) in points)
            {
                var onScreen = new Point(shown.X + (u + 0.5) * scale, shown.Y + (v + 0.5) * scale);
                var local = pane.TranslatePoint(onScreen, picture);
                var (x, y) = RigUnturnPoint(k, u, v, width, height);
                Check.True(Math.Abs(local.X - (x + 0.5)) < 0.5 && Math.Abs(local.Y - (y + 0.5)) < 0.5,
                    $"k={k}: the shown pixel ({u}, {v}) is the pixel ({x}, {y}) of the JPEG; the grid reads {local}.");
                Check.True(WpdAfClickPixel.FromJpegPosition(local.X, local.Y, width, height) == new WpdAfPixel(x, y),
                    $"k={k}: a click on the shown pixel ({u}, {v}) is sent as the pixel ({x}, {y}).");
            }
        }

        Console.WriteLine("  wpd-rig-turn a click on a turned picture reaches the pixel of the JPEG as it was sent, for every quarter turn");
    }

    // R3 (grid, fit): a plain picture (Stretch=Uniform) and its grid in one turned grid, in a landscape cell. The picture stays inside the
    // cell and is drawn standing for an odd quarter turn, and the grid is laid over exactly the part the picture fills.
    private static void RigTurnPlainPictureAndItsGridStayInThePane()
    {
        var bitmap = BitmapSource.Create(640, 424, 96, 96, PixelFormats.Gray8, null, new byte[640 * 424], 640);
        bitmap.Freeze();
        for (var k = 0; k < 4; k++)
        {
            var image = new Image { Source = bitmap, Stretch = Stretch.Uniform };
            var overlay = new GridLinesOverlay { FitsPicture = true, PictureSource = bitmap, Columns = 4, Rows = 4, LineBrush = Brushes.White };
            var turned = new Grid();
            if (k != 0)
                turned.LayoutTransform = new RotateTransform(90.0 * k);
            turned.Children.Add(image);
            turned.Children.Add(overlay);
            var cell = new Grid { Width = 600, Height = 300 };
            cell.Children.Add(turned);
            cell.Measure(new Size(600, 300));
            cell.Arrange(new Rect(0, 0, 600, 300));
            cell.UpdateLayout();

            var drawn = image.TransformToAncestor(cell).TransformBounds(new Rect(image.RenderSize));
            Check.True(drawn.Width > 0 && drawn.Height > 0 && RigInside(drawn, 600, 300, 0.5), $"k={k}: the plain picture stays inside the cell; it is {drawn}.");
            Check.True(k % 2 == 0 ? drawn.Width > drawn.Height : drawn.Height > drawn.Width, $"k={k}: the picture is drawn in the turned shape; it is {drawn}.");

            var fit = GridLineLayout.FitRect(new Size(overlay.ActualWidth, overlay.ActualHeight), new Size(bitmap.Width, bitmap.Height));
            var fitInCell = overlay.TransformToAncestor(cell).TransformBounds(fit);
            Check.True(RigSameRect(drawn, fitInCell, 0.5), $"k={k}: the grid covers the picture exactly: the picture is at {drawn}, the grid at {fitInCell}.");
            Check.True(overlay.LayoutNow() is { } now && Math.Abs(now.Origin.X - fit.X) < 1e-9 && Math.Abs(now.Origin.Y - fit.Y) < 1e-9 && now.Set.Lines.Count > 0,
                $"k={k}: the lines start at the picture's corner in the turned grid.");
        }

        Console.WriteLine("  wpd-rig-turn a turned plain picture and its grid stay in a landscape pane and cover each other");
    }

    // The angle of each camera's picture is the Agent's quarter turns of its side, only while the Agent offers the turn.
    private static void RigTurnAnglesFollowTheAnswer()
    {
        var offered = WpdRigLayoutView.From(RigLayoutOf(1, "CAM-B", "CAM-A", leftTurns: 1, rightTurns: 3, turnAllowed: true));
        Check.Equal(1, offered.QuarterTurnsOf("CAM-B"));
        Check.Equal(3, offered.QuarterTurnsOf("CAM-A"));
        Check.Equal(0, offered.QuarterTurnsOf("CAM-X"));
        Check.Equal(0, offered.QuarterTurnsOf(null));
        Check.Equal(90.0, offered.PictureAngleOf("CAM-B"));
        Check.Equal(270.0, offered.PictureAngleOf("CAM-A"));
        Check.Equal(0.0, offered.PictureAngleOf("CAM-X"));
        Check.True(offered.TurnOffered && offered.TurnAllowed && offered.TurnReason.Length == 0, "A turn the Agent allows is offered with no reason.");

        var none = WpdRigLayoutView.From(RigLayoutOf(1, "CAM-B", "CAM-A", leftTurns: 1, rightTurns: 3));
        Check.False(none.TurnOffered || none.TurnAllowed, "An answer without the turn offers none.");
        Check.True(none.PictureAngleOf("CAM-B") == 0 && none.PictureAngleOf("CAM-A") == 0, "An answer without the turn turns no picture.");

        var refused = WpdRigLayoutView.From(RigLayoutOf(1, "CAM-A", "CAM-B", turnAllowed: false, turnReason: "reason-turn"));
        Check.True(refused.TurnOffered && !refused.TurnAllowed, "A turn the Agent does not allow is offered and not allowed.");
        Check.Equal("reason-turn", refused.TurnReason);

        Console.WriteLine("  wpd-rig-turn the angle of a picture is the Agent's quarter turns of its side");
    }

    private static WpdV3RigLayout RigFixture(string name, string requestId) =>
        WpdCameraAgentProtocolV3Codec.DeserializeRigLayoutResponse(Fixture(name), requestId, ["CAM-A", "CAM-B"]).Value!;

    // The shared answers of the Agent: no turn, both turned three times, each turned its own way, and a turn not allowed with its reason.
    private static async Task RigTurnFixturesAsync()
    {
        var client = new RigFake { OffersTurns = true, Layout = RigFixture("rig-layout", "wd-9101") };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            Check.True(stage.IsRigLayoutAvailable && !stage.IsRigLayoutTurnOffered, "An answer whose turn is null offers no turn button.");
            Check.True(stage.Panes.All(pane => pane.PictureAngle == 0), "An answer whose turn is null turns no picture.");
            Check.False(stage.TurnCameraClockwiseCommand.CanExecute("CAM-A") || stage.TurnCameraCounterclockwiseCommand.CanExecute("CAM-B"),
                "No turn can be pressed.");
            Check.Equal(string.Empty, stage.TurnCameraReason);

            var turned = RigFixture("rig-layout-turned", "wd-9103");
            client.Layout = turned;
            await AfPollAsync(client, stage);
            Check.True(stage.IsRigLayoutTurnOffered, "An answer with the turn offers the buttons.");
            Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(stage)));
            Check.Equal(270.0, AfPane(stage, "CAM-B").PictureAngle);
            Check.Equal(270.0, AfPane(stage, "CAM-A").PictureAngle);
            Check.Equal(turned.Left.Heading, AfPane(stage, "CAM-B").HeadingText);
            Check.True(stage.TurnCameraClockwiseCommand.CanExecute("CAM-A") && stage.TurnCameraCounterclockwiseCommand.CanExecute("CAM-B"),
                "Both turns can be pressed while the Agent allows them.");
            Check.Equal(string.Empty, stage.TurnCameraReason);

            client.Layout = RigFixture("rig-layout-opposite", "wd-9106");
            await AfPollAsync(client, stage);
            Check.Equal(90.0, AfPane(stage, "CAM-B").PictureAngle);
            Check.Equal(270.0, AfPane(stage, "CAM-A").PictureAngle);

            var calibrated = RigFixture("rig-layout-calibrated", "wd-9102");
            client.Layout = calibrated;
            await AfPollAsync(client, stage);
            Check.True(stage.IsRigLayoutTurnOffered, "A turn that is not allowed keeps its buttons.");
            Check.Equal("CAM-A,CAM-B", string.Join(",", RigPaneAliases(stage)));
            Check.True(stage.Panes.All(pane => pane.PictureAngle == 0), "No picture is turned at no quarter turn.");
            Check.False(stage.TurnCameraClockwiseCommand.CanExecute("CAM-A") || stage.TurnCameraCounterclockwiseCommand.CanExecute("CAM-B"),
                "No turn can be pressed while the Agent does not allow it.");
            Check.Equal(calibrated.Turn!.Reason, stage.TurnCameraReason);
            Check.Equal(0, client.TurnPresses.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-turn the shared answers are drawn at their angles and offer the buttons as they say");
    }

    // The twelve placements of the two cameras (left / right, quarter turns): each pane is in its place and drawn at its own angle.
    private static async Task RigTurnTwelvePlacementsAsync()
    {
        (string Left, int LeftTurns, string Right, int RightTurns)[] placements =
        [
            ("CAM-A", 0, "CAM-B", 0), ("CAM-B", 0, "CAM-A", 0), ("CAM-A", 1, "CAM-B", 1), ("CAM-B", 1, "CAM-A", 1),
            ("CAM-A", 2, "CAM-B", 2), ("CAM-B", 2, "CAM-A", 2), ("CAM-A", 3, "CAM-B", 3), ("CAM-B", 3, "CAM-A", 3),
            ("CAM-A", 1, "CAM-B", 3), ("CAM-A", 3, "CAM-B", 1), ("CAM-B", 1, "CAM-A", 3), ("CAM-B", 3, "CAM-A", 1),
        ];
        var client = new RigFake { OffersTurns = true };
        var (stage, root) = AfStage(client);
        try
        {
            for (var index = 0; index < placements.Length; index++)
            {
                var (left, leftTurns, right, rightTurns) = placements[index];
                client.Layout = RigLayoutOf(index + 1, left, right, leftTurns: leftTurns, rightTurns: rightTurns, turnAllowed: true);
                await AfPollAsync(client, stage);
                Check.Equal($"{left},{right}", string.Join(",", RigPaneAliases(stage)));
                Check.Equal(90.0 * leftTurns, AfPane(stage, left).PictureAngle);
                Check.Equal(90.0 * rightTurns, AfPane(stage, right).PictureAngle);
                Check.Equal($"heading-left-{left}", AfPane(stage, left).HeadingText);
                Check.Equal($"heading-right-{right}", AfPane(stage, right).HeadingText);
                Check.True(stage.TurnCameraClockwiseCommand.CanExecute(left) && stage.TurnCameraCounterclockwiseCommand.CanExecute(right),
                    $"Placement {index}: the turn of each camera can be pressed.");
            }

            Check.Equal(0, client.TurnPresses.Count);
            Check.Equal(0, client.SwapPresses.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-turn the twelve placements put each camera in its place at its own angle");
    }

    // An Agent that answers no turn, and an Agent with no layout at all: no button, no angle, nothing sent.
    private static async Task RigTurnOfAnAgentWithoutItAsync()
    {
        var client = new RigFake { Layout = RigLayoutOf(1, "CAM-B", "CAM-A") };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            Check.False(stage.IsRigLayoutTurnOffered, "No turn is offered.");
            Check.True(stage.Panes.All(pane => pane.PictureAngle == 0), "No picture is turned.");
            Check.Equal(string.Empty, stage.TurnCameraReason);
            Check.False(stage.TurnCameraClockwiseCommand.CanExecute("CAM-A") || stage.TurnCameraCounterclockwiseCommand.CanExecute("CAM-B"),
                "No turn can be pressed.");
            stage.TurnCameraClockwiseCommand.Execute("CAM-A");
            stage.TurnCameraCounterclockwiseCommand.Execute("CAM-B");
            await OneSettleAsync();
            Check.Equal(0, client.TurnPresses.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        var plain = new RigFake();
        var (plainStage, plainRoot) = AfStage(plain);
        try
        {
            await AfPollAsync(plain, plainStage);
            Check.False(plainStage.IsRigLayoutTurnOffered, "An Agent without the layout offers no turn.");
            Check.True(plainStage.Panes.All(pane => pane.PictureAngle == 0), "An Agent without the layout turns no picture.");
            plainStage.TurnCameraClockwiseCommand.Execute("CAM-A");
            await OneSettleAsync();
            Check.Equal(0, plain.TurnPresses.Count);
        }
        finally
        {
            plainStage.Close();
            plainRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-turn an Agent without the turn keeps the screen as it was and is sent nothing");
    }

    // One press sends one TurnCamera with the serial that was on the screen, the camera of the pane and the direction of the button, and the
    // layout is read again once in the same hold. The press goes out although the press itself has made the screen busy. A turn is not a swap.
    private static async Task RigTurnSendsOnePressAsync()
    {
        var client = new RigFake { OffersTurns = true, Layout = RigLayoutOf(7, "CAM-A", "CAM-B", turnAllowed: true) };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            var clockwise = stage.TurnCameraClockwiseCommand;
            var counterclockwise = stage.TurnCameraCounterclockwiseCommand;
            Check.True(clockwise.CanExecute("CAM-A") && counterclockwise.CanExecute("CAM-B"), "Each camera's turn can be pressed.");
            Check.False(clockwise.CanExecute("CAM-X") || clockwise.CanExecute(null), "A camera that is not in the layout has no turn.");

            var readsBefore = client.RigReads;
            client.AfterTurn = _ => client.Layout = RigLayoutOf(8, "CAM-A", "CAM-B", leftTurns: 1, turnAllowed: true);
            clockwise.Execute("CAM-A");
            await OneSettleAsync();
            Check.Equal(1, client.TurnCameraPresses.Count);
            Check.True(client.TurnCameraPresses[0] is { SeenRigLayoutSerial: 7, CameraAlias: "CAM-A", Direction: WpdV3TurnDirection.Clockwise },
                "The press names the serial on the screen, the camera of the pane and Clockwise.");
            Check.Equal(readsBefore + 1, client.RigReads);
            Check.Equal(90.0, AfPane(stage, "CAM-A").PictureAngle);
            Check.Equal(0.0, AfPane(stage, "CAM-B").PictureAngle);
            Check.Equal("CAM-A,CAM-B", string.Join(",", RigPaneAliases(stage)));
            Check.Equal(string.Empty, stage.Notice);

            await AfPollAsync(client, stage);
            client.AfterTurn = _ => client.Layout = RigLayoutOf(9, "CAM-A", "CAM-B", leftTurns: 1, rightTurns: 3, turnAllowed: true);
            counterclockwise.Execute("CAM-B");
            await OneSettleAsync();
            Check.Equal(2, client.TurnCameraPresses.Count);
            Check.True(client.TurnCameraPresses[1] is { SeenRigLayoutSerial: 8, CameraAlias: "CAM-B", Direction: WpdV3TurnDirection.Counterclockwise },
                "The other button names the other camera and Counterclockwise.");
            Check.Equal(270.0, AfPane(stage, "CAM-B").PictureAngle);

            // A turn is not a swap, and nothing else is sent: no swap, no press of both cameras together, no AF, no other press.
            Check.Equal(0, client.SwapPresses.Count);
            Check.False(client.TurnPresses.Contains(WpdV3Press.TurnBoth), "The press of one camera does not send the press of both cameras together.");
            Check.Equal(0, client.FocusAliases.Count);
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-turn one press sends one turn of that camera and reads the layout again once");
    }

    // A turn that the Agent refuses is told in the sentence the Agent gives when its layout is read again, and is not sent again.
    private static async Task RigTurnRefusalShowsTheReadAgainReasonAsync()
    {
        var client = new RigFake { OffersTurns = true, Layout = RigLayoutOf(4, "CAM-A", "CAM-B", turnAllowed: true) };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            client.OnTurn = _ => OnePressNotAllowed("seenSerialChanged", "refusal-sentence");
            client.AfterTurn = _ => client.Layout = RigLayoutOf(5, "CAM-A", "CAM-B", turnAllowed: false, turnReason: "reason-turn-read-again");
            stage.TurnCameraClockwiseCommand.Execute("CAM-A");
            await OneSettleAsync();
            Check.Equal(1, client.TurnCameraPresses.Count);
            Check.Equal("reason-turn-read-again", stage.Notice);
            Check.Equal("reason-turn-read-again", stage.TurnCameraReason);
            Check.True(stage.IsRigLayoutTurnOffered, "The buttons stay while the Agent does not allow the turn.");
            Check.False(stage.TurnCameraClockwiseCommand.CanExecute("CAM-A"), "The turn cannot be pressed while the Agent does not allow it.");

            await AfPollAsync(client, stage);
            await OneSettleAsync();
            Check.Equal(1, client.TurnCameraPresses.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-turn a refused turn shows the reason read again and is not sent again");
    }

    // A press made while a state read holds the Agent waits for it; when that read brings a new layout, the press is for a layout that is no
    // longer on the screen, and nothing is sent.
    private static async Task RigTurnChangedSerialSendsNothingAsync()
    {
        var client = new RigFake { OffersTurns = true, Layout = RigLayoutOf(20, "CAM-A", "CAM-B", turnAllowed: true) };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            var gate = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
            client.ReadGate = () => gate.Task;
            client.States.Enqueue(State("state-live-ready"));
            var poll = stage.PollOnceAsync();
            Check.True(stage.TurnCameraClockwiseCommand.CanExecute("CAM-A"), "The turn can be pressed while a state read is under way.");
            stage.TurnCameraClockwiseCommand.Execute("CAM-A");
            client.Layout = RigLayoutOf(21, "CAM-B", "CAM-A", turnAllowed: true);
            gate.SetResult();
            await poll;
            await OneSettleAsync();
            Check.True(client.ReadGate is null, "The read of the layout was held while the press waited.");
            Check.Equal(0, client.TurnCameraPresses.Count);
            Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(stage)));
            Check.True(stage.TurnCameraClockwiseCommand.CanExecute("CAM-A"), "The turn can be pressed again on the layout now on the screen.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-turn a press against a layout that changed before it went out sends nothing");
    }

    // #464 M-14: one press of a both-cameras button sends one TurnBoth with the serial that was on the screen and the direction of the button,
    // and the layout is read again once in the same hold. Nothing else is sent: no turn of one camera, no swap, no AF.
    private static async Task RigTurnBothSendsOnePressAsync()
    {
        var client = new RigFake { OffersTurns = true, Layout = RigLayoutOf(7, "CAM-A", "CAM-B", turnAllowed: true) };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            var clockwise = stage.TurnBothClockwiseCommand;
            var counterclockwise = stage.TurnBothCounterclockwiseCommand;
            Check.True(clockwise.CanExecute(null) && counterclockwise.CanExecute(null), "Both buttons can be pressed while the Agent allows the turn.");

            var readsBefore = client.RigReads;
            client.AfterTurnBoth = _ => client.Layout = RigLayoutOf(8, "CAM-A", "CAM-B", leftTurns: 1, rightTurns: 1, turnAllowed: true);
            clockwise.Execute(null);
            await OneSettleAsync();
            Check.Equal(1, client.TurnBothPresses.Count);
            Check.True(client.TurnBothPresses[0] is { SeenRigLayoutSerial: 7, Direction: WpdV3TurnDirection.Clockwise },
                "The press names the serial on the screen and Clockwise.");
            Check.Equal(readsBefore + 1, client.RigReads);
            Check.Equal(90.0, AfPane(stage, "CAM-A").PictureAngle);
            Check.Equal(90.0, AfPane(stage, "CAM-B").PictureAngle);
            Check.Equal(string.Empty, stage.Notice);

            await AfPollAsync(client, stage);
            client.AfterTurnBoth = _ => client.Layout = RigLayoutOf(9, "CAM-A", "CAM-B", turnAllowed: true);
            counterclockwise.Execute(null);
            await OneSettleAsync();
            Check.Equal(2, client.TurnBothPresses.Count);
            Check.True(client.TurnBothPresses[1] is { SeenRigLayoutSerial: 8, Direction: WpdV3TurnDirection.Counterclockwise },
                "The other button names the serial now on the screen and Counterclockwise.");
            Check.Equal(0.0, AfPane(stage, "CAM-A").PictureAngle);
            Check.Equal(0.0, AfPane(stage, "CAM-B").PictureAngle);

            Check.Equal(0, client.TurnCameraPresses.Count);
            Check.Equal(0, client.SwapPresses.Count);
            Check.Equal(0, client.FocusAliases.Count);
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-turn one press of both cameras sends one turn of both and reads the layout again once");
    }

    // A turn of both cameras that the Agent refuses is told in the sentence the Agent gives when its layout is read again, and is not sent again.
    private static async Task RigTurnBothRefusalShowsTheReadAgainReasonAsync()
    {
        var client = new RigFake { OffersTurns = true, Layout = RigLayoutOf(4, "CAM-A", "CAM-B", turnAllowed: true) };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            client.OnTurnBoth = _ => OnePressNotAllowed("seenSerialChanged", "refusal-sentence");
            client.AfterTurnBoth = _ => client.Layout = RigLayoutOf(5, "CAM-A", "CAM-B", turnAllowed: false, turnReason: "reason-turn-both-read-again");
            stage.TurnBothClockwiseCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(1, client.TurnBothPresses.Count);
            Check.Equal("reason-turn-both-read-again", stage.Notice);
            Check.Equal("reason-turn-both-read-again", stage.TurnCameraReason);
            Check.True(stage.IsRigLayoutTurnOffered, "The buttons stay while the Agent does not allow the turn.");
            Check.False(stage.TurnBothClockwiseCommand.CanExecute(null) || stage.TurnBothCounterclockwiseCommand.CanExecute(null),
                "The turn of both cameras cannot be pressed while the Agent does not allow it.");

            // A press that the screen no longer offers sends nothing.
            stage.TurnBothCounterclockwiseCommand.Execute(null);
            await AfPollAsync(client, stage);
            await OneSettleAsync();
            Check.Equal(1, client.TurnBothPresses.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-turn a refused turn of both shows the reason read again and is not sent again");
    }

    // A press made while a state read holds the Agent waits for it; when that read brings a new layout, the press is for a layout that is no
    // longer on the screen, and nothing is sent.
    private static async Task RigTurnBothChangedSerialSendsNothingAsync()
    {
        var client = new RigFake { OffersTurns = true, Layout = RigLayoutOf(20, "CAM-A", "CAM-B", turnAllowed: true) };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            var gate = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
            client.ReadGate = () => gate.Task;
            client.States.Enqueue(State("state-live-ready"));
            var poll = stage.PollOnceAsync();
            Check.True(stage.TurnBothClockwiseCommand.CanExecute(null), "The turn of both cameras can be pressed while a state read is under way.");
            stage.TurnBothClockwiseCommand.Execute(null);
            client.Layout = RigLayoutOf(21, "CAM-B", "CAM-A", turnAllowed: true);
            gate.SetResult();
            await poll;
            await OneSettleAsync();
            Check.True(client.ReadGate is null, "The read of the layout was held while the press waited.");
            Check.Equal(0, client.TurnBothPresses.Count);
            Check.True(stage.TurnBothClockwiseCommand.CanExecute(null), "The turn can be pressed again on the layout now on the screen.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-turn a turn of both against a layout that changed before it went out sends nothing");
    }

    // An Agent that answers no turn, or no layout, offers no turn of both cameras and is sent nothing; an Agent that does not allow the turn
    // is sent nothing either. An older Agent that answers a turn but refuses TurnBoth as unknown is sent the one press and nothing more.
    private static async Task RigTurnBothIsNotOfferedWithoutTheTurnAsync()
    {
        var noTurn = new RigFake { OffersTurns = true, Layout = RigLayoutOf(1, "CAM-A", "CAM-B") };
        var (noTurnStage, noTurnRoot) = AfStage(noTurn);
        try
        {
            await AfPollAsync(noTurn, noTurnStage);
            Check.False(noTurnStage.IsRigLayoutTurnOffered, "An Agent that answers no turn offers none.");
            Check.False(noTurnStage.TurnBothClockwiseCommand.CanExecute(null) || noTurnStage.TurnBothCounterclockwiseCommand.CanExecute(null),
                "No turn of both cameras is taken without the turn.");
            noTurnStage.TurnBothClockwiseCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(0, noTurn.TurnPresses.Count);
        }
        finally
        {
            noTurnStage.Close();
            noTurnRoot.Delete(recursive: true);
        }

        var plain = new FakeClient();
        var (plainStage, plainRoot) = AfStage(plain);
        try
        {
            await AfPollAsync(plain, plainStage);
            Check.False(plainStage.TurnBothClockwiseCommand.CanExecute(null), "A client without the layout offers no turn of both cameras.");
            plainStage.TurnBothCounterclockwiseCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(0, plain.Calls.Count);
        }
        finally
        {
            plainStage.Close();
            plainRoot.Delete(recursive: true);
        }

        var notAllowed = new RigFake { OffersTurns = true, Layout = RigLayoutOf(2, "CAM-A", "CAM-B", turnAllowed: false, turnReason: "reason-turn-both-now") };
        var (notAllowedStage, notAllowedRoot) = AfStage(notAllowed);
        try
        {
            await AfPollAsync(notAllowed, notAllowedStage);
            Check.Equal("reason-turn-both-now", notAllowedStage.TurnCameraReason);
            Check.False(notAllowedStage.TurnBothClockwiseCommand.CanExecute(null), "The turn of both cameras is not taken while the Agent does not allow it.");
            notAllowedStage.TurnBothClockwiseCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(0, notAllowed.TurnPresses.Count);
        }
        finally
        {
            notAllowedStage.Close();
            notAllowedRoot.Delete(recursive: true);
        }

        var older = new RigFake { OffersTurns = false, Layout = RigLayoutOf(3, "CAM-A", "CAM-B", turnAllowed: true) };
        var (olderStage, olderRoot) = AfStage(older);
        try
        {
            await AfPollAsync(older, olderStage);
            olderStage.TurnBothClockwiseCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal("TurnBoth", string.Join(",", older.TurnPresses));
            Check.Equal(0, older.TurnBothPresses.Count);
            Check.Equal(0, older.SwapPresses.Count);
        }
        finally
        {
            olderStage.Close();
            olderRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-turn the turn of both cameras is not offered without the turn and is not sent when the Agent does not allow it");
    }

    // The sources: the check made inside the hold of the press does not ask whether the screen is busy (the press itself is what is busy
    // there), the press is held to the serial on the screen, the turn of both cameras is sent from one place made the same way, the buttons
    // are written once, and only the cameras' own pictures are turned (the joined picture is not).
    private static void RigTurnSources()
    {
        var code = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdCaptureStageViewModel.cs"));
        var start = code.IndexOf("private bool CanSendTurnCamera(", StringComparison.Ordinal);
        Check.True(start >= 0, "The check inside the hold of the turn is one place.");
        var body = code[start..code.IndexOf(';', start)];
        Check.False(body.Contains("_busy", StringComparison.Ordinal) || body.Contains("ReadyForAgentPress", StringComparison.Ordinal),
            "The check inside the hold does not ask whether the screen is busy.");
        Check.True(code.Contains("canSend: () => CanSendTurnCamera(alias) && _rigLayout?.RigLayoutSerial == seenSerial", StringComparison.Ordinal),
            "The turn is sent only against the serial that was on the screen.");

        // The press of both cameras together (#464 M-14) is made like the turn of one camera: one place sends it, against the serial on the
        // screen, and the check inside the hold does not ask whether the screen is busy.
        Check.Equal(1, code.Split("((IWpdRigLayoutClient)client).TurnBothAsync(").Length - 1);
        Check.True(code.Contains("canSend: () => CanSendTurnBoth() && _rigLayout?.RigLayoutSerial == seenSerial", StringComparison.Ordinal),
            "The turn of both cameras is sent only against the serial that was on the screen.");
        var bothStart = code.IndexOf("private bool CanSendTurnBoth(", StringComparison.Ordinal);
        Check.True(bothStart >= 0, "The check inside the hold of the turn of both cameras is one place.");
        var bothBody = code[bothStart..code.IndexOf(';', bothStart)];
        Check.False(bothBody.Contains("_busy", StringComparison.Ordinal) || bothBody.Contains("ReadyForAgentPress", StringComparison.Ordinal),
            "The check inside the hold of the turn of both cameras does not ask whether the screen is busy.");

        var markup = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"));
        Check.Equal(1, markup.Split("Content=\"右に 90° 回す\"").Length - 1);
        Check.Equal(1, markup.Split("Content=\"左に 90° 回す\"").Length - 1);
        Check.Equal(1, markup.Split("Content=\"2 台とも右に 90° 回す\"").Length - 1);
        Check.Equal(1, markup.Split("Content=\"2 台とも左に 90° 回す\"").Length - 1);
        // Each camera's own picture is turned in two places (the picture without the AF frame, and the one with it), by the angle of the
        // layout alone; no other place of the window binds that angle.
        Check.Equal(2, markup.Split("<RotateTransform Angle=\"{Binding PictureAngle}\" />").Length - 1);
        Check.Equal(2, markup.Split("{Binding PictureAngle}").Length - 1);
        var joined = markup.IndexOf("AutomationProperties.AutomationId=\"WpdJoinedPicture\"", StringComparison.Ordinal);
        Check.True(joined >= 0, "The joined picture is in the window.");
        var tag = markup[markup.LastIndexOf('<', joined)..markup.IndexOf('>', joined)];
        Check.False(tag.Contains("WpdPaneTurnStyle", StringComparison.Ordinal) || tag.Contains("LayoutTransform", StringComparison.Ordinal),
            "The joined picture is not turned.");

        Console.WriteLine("  wpd-rig-turn the sources send one turn against the serial on the screen and turn only the cameras' own pictures");
    }

    // A client that has the layout with the turn and the AF area, for the window: each camera's picture is laid out in its JPEG's pixels.
    private sealed class RigAfFake : RigFake, IWpdAfAreaClient
    {
        public WpdV3AfArea? Answer { get; set; }
        public List<WpdV3AfAreaPress> AfPresses { get; } = [];

        public Task<WpdV3Reply<WpdV3AfArea>> ReadAfAreaAsync(CancellationToken cancellationToken = default) =>
            Task.FromResult(Answer is { } answer
                ? WpdV3Reply<WpdV3AfArea>.Accepted(answer)
                : WpdV3Reply<WpdV3AfArea>.Refused(AfUnsupported()));

        public Task<WpdV3Reply<WpdV3PressResult>> MoveAfAreaAsync(WpdV3AfAreaPress press, CancellationToken cancellationToken = default)
        {
            AfPresses.Add(press);
            return Task.FromResult(WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult
                { Press = WpdV3Press.MoveAfArea, PressId = "test-press", AfArea = press }));
        }
    }

    private static T RigAncestor<T>(DependencyObject element) where T : DependencyObject
    {
        for (var parent = VisualTreeHelper.GetParent(element); parent is not null; parent = VisualTreeHelper.GetParent(parent))
        {
            if (parent is T found)
                return found;
        }

        throw new InvalidOperationException($"No {typeof(T).Name} holds the element.");
    }

    private static bool RigIsInsideBand(DependencyObject element)
    {
        for (var parent = VisualTreeHelper.GetParent(element); parent is not null; parent = VisualTreeHelper.GetParent(parent))
        {
            if (parent is Border border && AutomationProperties.GetAutomationId(border) == "WpdPaneBand")
                return true;
        }

        return false;
    }

    // The buttons with the automation id that are on the screen: those of the bubble of the placement that it shows, and any in the window
    // itself (none is expected there; one back in a camera's row is counted).
    private static Button[] RigTurnButtons(Window window, string automationId) =>
        VisualDescendants<Button>(window).Where(button => AutomationProperties.GetAutomationId(button) == automationId && button.IsVisible)
            .Concat(RigBubbleButtons(window, automationId).Where(button => RigVisibleIn(button, RigBubble(window)))).ToArray();

    // The position in a camera's picture grid of the middle of the shown pixel (u, v), the picture being shown turnedWidth pixels wide: the
    // place on the screen taken back into the grid's own coordinates, as the window's click handler reads it (GetPosition on the grid).
    private static Point RigClickAt(Grid picture, int turnedWidth, int u, int v)
    {
        var viewbox = RigAncestor<Viewbox>(picture);
        var shown = picture.TransformToAncestor(viewbox).TransformBounds(new Rect(0, 0, picture.Width, picture.Height));
        var scale = shown.Width / turnedWidth;
        return viewbox.TranslatePoint(new Point(shown.X + (u + 0.5) * scale, shown.Y + (v + 0.5) * scale), picture);
    }

    // The window: the two buttons of each camera in the bubble of the placement (not in the pane, so that a press never starts a drag of the
    // heading band), named by their own words and tied to the heading, the camera's picture
    // turned with its frames and grid, a click on it reaching the pixel of the JPEG, the callout turned with it, the plain picture and its
    // grid turned together, the reason of a turn not allowed on the buttons, and no button and no turn for an Agent without the turn.
    // No button is pressed and nothing is sent but one AF click of each camera, as a person's click would.
    private static async Task RigTurnWindowAsync()
    {
        var client = new RigAfFake
        {
            OffersTurns = true,
            Answer = AfAnswer("af-area-ready"),
            Layout = RigLayoutOf(1, "CAM-A", "CAM-B", leftTurns: 1, turnAllowed: true),
            FrameFor = AfFrames(),
        };
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-rig-turn-window-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        await using var rig = await MagnifierShowAsync(stage, root, async () =>
        {
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            await AfPollAsync(client, stage);
        }, keepMouseAway: true);
        var window = rig.Window;

        // The buttons: in the bubble of the placement, none of them in a pane.
        Check.False(VisualDescendants<Button>(window).Any(button =>
                AutomationProperties.GetAutomationId(button) is "WpdTurnClockwise" or "WpdTurnCounterclockwise"),
            "No turn button is in a camera's pane.");
        var clockwise = RigTurnButtons(window, "WpdTurnClockwise");
        var counterclockwise = RigTurnButtons(window, "WpdTurnCounterclockwise");
        Check.Equal(2, clockwise.Length);
        Check.Equal(2, counterclockwise.Length);
        var named = clockwise.Select(one => (Button: one, Words: "右に 90° 回す", Command: stage.TurnCameraClockwiseCommand))
            .Concat(counterclockwise.Select(one => (Button: one, Words: "左に 90° 回す", Command: stage.TurnCameraCounterclockwiseCommand)));
        foreach (var (button, words, command) in named)
        {
            var pane = (WpdLivePaneViewModel)button.DataContext;
            Check.True(Equals(button.Content, words) && AutomationProperties.GetName(button) == words, $"The button reads '{words}' and is named so.");
            Check.True(ReferenceEquals(button.Command, command), "The button is bound to the turn of a camera.");
            Check.True(Equals(button.CommandParameter, pane.Alias), "The button sends the turn of its own pane's camera.");
            Check.True(AutomationProperties.GetLabeledBy(button) is TextBlock heading && heading.Text == pane.HeadingText,
                "The button is tied to the heading of its pane.");
            Check.False(RigIsInsideBand(button), "The button is outside the heading band, so a press on it starts no drag.");
            Check.True(button.IsEnabled, "The button can be pressed while the Agent allows the turn.");
        }

        // The buttons of both cameras together (#464 M-14): in the same bubble as the swap button, outside the panes and the bands, named by
        // their own words and bound to their own commands.
        var swapButton = RigBubbleButtons(window, "WpdSwapSides").Single();
        var bothButtons = new[]
        {
            (Id: "WpdTurnBothClockwise", Words: "2 台とも右に 90° 回す", Command: stage.TurnBothClockwiseCommand),
            (Id: "WpdTurnBothCounterclockwise", Words: "2 台とも左に 90° 回す", Command: stage.TurnBothCounterclockwiseCommand),
        };
        foreach (var (id, words, command) in bothButtons)
        {
            var found = RigTurnButtons(window, id);
            Check.Equal(1, found.Length);
            var button = found[0];
            Check.True(Equals(button.Content, words), $"The button reads '{words}'.");
            Check.True(ReferenceEquals(button.Command, command), "The button is bound to the command of the turn of both cameras.");
            Check.True(RigVisibleIn(button, RigBubble(window)) && RigVisibleIn(swapButton, RigBubble(window)), "The button is in the same bubble as the swap button.");
            Check.False(RigIsInsideBand(button), "The button is outside the heading bands.");
            Check.True(button.IsEnabled, "The button can be pressed while the Agent allows the turn.");
        }

        // The bubble belongs to the row above both views, so the view of the joined picture shows them as well.
        stage.SelectedViewMode = WpdCompositeViewMode.Joined;
        Check.Equal(1, RigTurnButtons(window, "WpdTurnBothClockwise").Length);
        Check.Equal(1, RigTurnButtons(window, "WpdTurnBothCounterclockwise").Length);
        stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
        await AfPollAsync(client, stage);
        window.UpdateLayout();

        // The picture of the camera with a quarter turn is turned with its frames and grid; the other is drawn as it always was.
        var pictures = VisualDescendants<Grid>(window)
            .Where(grid => AutomationProperties.GetAutomationId(grid) == "WpdAfPicture" && grid.IsVisible).ToArray();
        Check.Equal(2, pictures.Length);
        var turned = pictures.Single(grid => ((WpdLivePaneViewModel)grid.DataContext).Alias == "CAM-A");
        var straight = pictures.Single(grid => ((WpdLivePaneViewModel)grid.DataContext).Alias == "CAM-B");
        Check.True(turned.LayoutTransform is RotateTransform { Angle: 90.0 }, "The picture of the camera turned once is drawn turned by 90 degrees.");
        Check.True(straight.LayoutTransform is null || straight.LayoutTransform.Value.IsIdentity, "The picture of the camera at no turn is not transformed.");
        Check.True(turned.Width == 640 && turned.Height == 424, "The turned grid is still the size of the JPEG as it was sent.");
        var dock = RigAncestor<DockPanel>(turned);
        Check.True(RigInside(turned.TransformToAncestor(dock).TransformBounds(new Rect(0, 0, 640, 424)), dock.ActualWidth, dock.ActualHeight, 0.5),
            "The turned picture stays inside its pane.");

        // The callout of the turned picture is turned with it; the other one is not.
        MagnifierRequireShowsAndGoes(rig, turned, new Point(300, 200), "turned camera picture");
        Check.True(WpdPictureMagnifier.Update(turned, new Point(300, 200)), "The callout is shown over the turned picture.");
        Check.True(rig.Surface.Fill is VisualBrush { RelativeTransform: RotateTransform { Angle: 90.0 } }, "The callout of the turned picture is turned by 90 degrees.");
        Check.True(WpdPictureMagnifier.Update(straight, new Point(300, 200)), "The callout is shown over the other picture.");
        Check.True(rig.Surface.Fill is VisualBrush shownStraight && (shownStraight.RelativeTransform is null || shownStraight.RelativeTransform.Value.IsIdentity),
            "The callout of the picture at no turn is not turned.");
        WpdPictureMagnifier.Release(straight);

        // The grid of the turned picture covers the turned picture.
        stage.LiveGrid.IsShown = true;
        window.UpdateLayout();
        var overlay = turned.Children.OfType<GridLinesOverlay>().Single();
        var image = turned.Children.OfType<Image>().Single();
        var overlayOnScreen = overlay.TransformToAncestor(window).TransformBounds(new Rect(0, 0, overlay.ActualWidth, overlay.ActualHeight));
        var imageOnScreen = image.TransformToAncestor(window).TransformBounds(new Rect(image.RenderSize));
        Check.True(RigSameRect(imageOnScreen, overlayOnScreen, 0.5), $"The grid covers the turned picture: the picture is at {imageOnScreen}, the grid at {overlayOnScreen}.");
        Check.True(imageOnScreen.Height > imageOnScreen.Width, "The picture turned once is drawn standing.");
        Check.True(overlay.LayoutNow() is { } gridNow && gridNow.Set.Lines.Count > 0, "The grid has lines on the turned picture.");

        // A click on the turned picture reaches the pixel of the JPEG the turn put there; on the other picture it is the shown pixel.
        var turnedClick = RigClickAt(turned, 424, 100, 50);
        Check.True(WpdAfClickPixel.FromJpegPosition(turnedClick.X, turnedClick.Y, 640, 424) == new WpdAfPixel(50, 323),
            $"The shown pixel (100, 50) of the picture turned once is the pixel (50, 323) of the JPEG; the grid reads {turnedClick}.");
        stage.AfClickCommand.Execute(new WpdAfClick("CAM-A", turnedClick.X, turnedClick.Y));
        await OneSettleAsync();
        Check.Equal(1, client.AfPresses.Count);
        Check.True(client.AfPresses[0] is { CameraAlias: "CAM-A", X: 50, Y: 323, FrameWidth: 640, FrameHeight: 424 },
            "The AF click of the turned picture is sent in the pixels of the JPEG as it was sent.");
        await AfPollAsync(client, stage);
        var straightClick = RigClickAt(straight, 640, 100, 50);
        Check.True(WpdAfClickPixel.FromJpegPosition(straightClick.X, straightClick.Y, 640, 424) == new WpdAfPixel(100, 50),
            $"The shown pixel (100, 50) of the picture at no turn is the same pixel of the JPEG; the grid reads {straightClick}.");
        stage.AfClickCommand.Execute(new WpdAfClick("CAM-B", straightClick.X, straightClick.Y));
        await OneSettleAsync();
        Check.Equal(2, client.AfPresses.Count);
        Check.True(client.AfPresses[1] is { CameraAlias: "CAM-B", X: 100, Y: 50 }, "The AF click of the picture at no turn is the pixel it was.");

        // The plain picture (an Agent without the AF area) and its grid are turned together, and the grid covers the picture.
        client.Answer = null;
        stage.SelectedViewMode = WpdCompositeViewMode.Joined;
        stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
        await AfPollAsync(client, stage);
        window.UpdateLayout();
        Check.True(stage.Panes.All(pane => pane.IsPlainPictureVisible && pane.IsImageVisible), "The plain pictures are on screen.");
        var plain = VisualDescendants<GridLinesOverlay>(window).Where(candidate => candidate.IsVisible && candidate.PictureSource is not null).ToArray();
        Check.Equal(2, plain.Length);
        Grid? turnedCell = null;
        foreach (var plainOverlay in plain)
        {
            var wrapper = (Grid)plainOverlay.Parent;
            var cell = (Grid)wrapper.Parent;
            var plainImage = cell.Children.OfType<Image>().Single();
            var alias = ((WpdLivePaneViewModel)wrapper.DataContext).Alias;
            var source = plainOverlay.PictureSource!;
            var fit = GridLineLayout.FitRect(new Size(plainOverlay.ActualWidth, plainOverlay.ActualHeight), new Size(source.Width, source.Height));
            var fitOnScreen = plainOverlay.TransformToAncestor(window).TransformBounds(fit);
            var drawn = plainImage.TransformToAncestor(window).TransformBounds(new Rect(plainImage.RenderSize));
            Check.True(RigSameRect(drawn, fitOnScreen, 1.5), $"{alias}: the grid covers the plain picture: the picture is at {drawn}, the grid at {fitOnScreen}.");
            Check.True(alias == "CAM-A" ? drawn.Height > drawn.Width : drawn.Width > drawn.Height, $"{alias}: the plain picture is drawn at its own angle.");
            Check.True(RigInside(cell.TransformToAncestor(RigAncestor<DockPanel>(cell)).TransformBounds(new Rect(cell.RenderSize)),
                RigAncestor<DockPanel>(cell).ActualWidth, RigAncestor<DockPanel>(cell).ActualHeight, 0.5), $"{alias}: the plain picture stays inside its pane.");
            if (alias == "CAM-A")
            {
                turnedCell = cell;
                Check.True(cell.LayoutTransform is RotateTransform { Angle: 90.0 }, "The plain picture and its grid are turned together.");
                Check.True(WpdPictureMagnifier.Update(plainImage, new Point(plainImage.RenderSize.Width / 2, plainImage.RenderSize.Height / 2)),
                    "The callout is shown over the turned plain picture.");
                Check.True(rig.Surface.Fill is VisualBrush { RelativeTransform: RotateTransform { Angle: 90.0 } }, "The callout of the turned plain picture is turned.");
                WpdPictureMagnifier.Release(plainImage);
            }
        }

        // A turn the Agent does not allow: the buttons stay and cannot be pressed, and say the Agent's reason.
        client.Layout = RigLayoutOf(2, "CAM-A", "CAM-B", leftTurns: 1, turnAllowed: false, turnReason: "reason-turn-window");
        await AfPollAsync(client, stage);
        window.UpdateLayout();
        var refused = RigTurnButtons(window, "WpdTurnClockwise").Concat(RigTurnButtons(window, "WpdTurnCounterclockwise")).ToArray();
        Check.Equal(4, refused.Length);
        Check.True(refused.All(button => !button.IsEnabled && Equals(button.ToolTip, "reason-turn-window") &&
                                         AutomationProperties.GetHelpText(button) == "reason-turn-window"),
            "The buttons cannot be pressed and give the Agent's reason as it came.");
        var bothRefused = RigTurnButtons(window, "WpdTurnBothClockwise").Concat(RigTurnButtons(window, "WpdTurnBothCounterclockwise")).ToArray();
        Check.Equal(2, bothRefused.Length);
        Check.True(bothRefused.All(button => !button.IsEnabled && Equals(button.ToolTip, "reason-turn-window") &&
                                             AutomationProperties.GetHelpText(button) == "reason-turn-window"),
            "The buttons of both cameras cannot be pressed and give the Agent's reason as it came.");

        // An Agent without the turn: no button, and nothing turned.
        client.Layout = RigLayoutOf(3, "CAM-A", "CAM-B", leftTurns: 1);
        await AfPollAsync(client, stage);
        window.UpdateLayout();
        Check.Equal(0, RigTurnButtons(window, "WpdTurnClockwise").Length + RigTurnButtons(window, "WpdTurnCounterclockwise").Length);
        Check.Equal(0, RigTurnButtons(window, "WpdTurnBothClockwise").Length + RigTurnButtons(window, "WpdTurnBothCounterclockwise").Length);
        Check.True(turnedCell is not null && (turnedCell.LayoutTransform is null || turnedCell.LayoutTransform.Value.IsIdentity),
            "The picture is drawn as it always was for an Agent without the turn.");

        Check.Equal(0, client.TurnPresses.Count);
        Check.Equal(0, client.SwapPresses.Count);
        Check.Equal(0, client.Calls.Count);

        Console.WriteLine("  wpd-rig-turn the window turns each camera's picture, frames, grid and callout together and takes a click back to the JPEG");
    }
}
