using System.IO;
using System.Windows;
using System.Windows.Controls;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The presses of the position card (the estimate, the hand steps and the return to the automatic position) and what the person sees after
// one of them. A refusal of one of these presses is told in the card, beside the button that was pressed, and not only at the end of the right
// column (the sentence is the Agent's own, or the screen's existing one when the Agent gave none). While the layout after a swap or a turn is
// not read again, the same presses stay offered: the hold of the AF buttons of one camera does not reach them, since a layout answer that
// never comes would keep them off for good.
// Nothing here touches a camera or a real settings folder; the window part opens an offscreen window.
internal static partial class WpdCaptureStageContracts
{
    // The whole group, called from RunWindowAsync with one line.
    private static async Task PlacementPressAllAsync()
    {
        await PlacementPressRefusalIsToldInTheCardAsync();
        await PlacementPressOfAnotherKindIsToldBelowAsync();
        await PlacementPressDoesNotWaitForTheLayoutAfterAPressOfThePlacementAsync();
        await PlacementPressWindowAsync();
    }

    // The sample state with the return to the automatic position offered, as the Agent offers it for a position that was moved by hand.
    private static WpdV3StateResult PlacementPressReturnable(WpdV3StateResult state) => state with
    {
        Presses = state.Presses
            .Select(row => row.Press == WpdV3Press.ReturnToAutomatic ? row with { Allowed = true, Reason = string.Empty } : row)
            .ToArray(),
    };

    // Reads a new state of the same content: a press is sent against the state that was shown, and the next state read lets the next press go.
    private static Task PlacementPressShowAsync(WpdCaptureStageViewModel stage, WpdV3StateResult state) =>
        stage.ApplyStateAsync(state with { }, RightColumnFrame(state));

    // A refusal of the estimate, of a step and of the return to automatic is told in the position card with the Agent's own sentence, the
    // sentence at the end of the right column is not drawn for it, a refusal without a sentence is told with the screen's existing one, and
    // the next press clears it.
    private static async Task PlacementPressRefusalIsToldInTheCardAsync()
    {
        var client = new FakeClient();
        var (stage, root) = AfStage(client, perCamera: false);
        try
        {
            var returnable = PlacementPressReturnable(State("state-live-ready"));
            await PlacementPressShowAsync(stage, returnable);
            Check.True(stage.AutoAdjustCommand.CanExecute(null) && stage.StepCommand.CanExecute("Left") && stage.AutomaticCommand.CanExecute(null),
                "The estimate, a step and the return to automatic can be pressed.");
            Check.False(stage.HasPositionPressNotice, "Nothing is told in the card before a press.");
            Check.Equal(string.Empty, stage.PositionPressNotice);

            client.OnPositionPress = press => OnePressNotAllowed($"code-of-{press}", $"sentence-of-{press}");

            void RequireToldInTheCard(string press, string sentence)
            {
                Check.True(stage.HasPositionPressNotice, $"{press}: the refusal is told in the card.");
                Check.Equal(sentence, stage.PositionPressNotice);
                Check.Equal(sentence, stage.Notice);
                Check.False(stage.ShowNoticeBelow, $"{press}: the end of the right column does not tell it again.");
            }

            stage.AutoAdjustCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(1, client.Calls.Count(call => call.Press == WpdV3Press.AutoAdjust));
            RequireToldInTheCard("estimate", "sentence-of-AutoAdjust");

            await PlacementPressShowAsync(stage, returnable);
            stage.StepCommand.Execute("Left");
            await OneSettleAsync();
            Check.Equal(1, client.Calls.Count(call => call.Press == WpdV3Press.StepPosition));
            RequireToldInTheCard("step", "sentence-of-StepPosition");

            await PlacementPressShowAsync(stage, returnable);
            stage.AutomaticCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(1, client.Calls.Count(call => call.Press == WpdV3Press.ReturnToAutomatic));
            RequireToldInTheCard("return to automatic", "sentence-of-ReturnToAutomatic");

            // A refusal without a sentence of its own is told with the screen's existing one, in the card as well.
            await PlacementPressShowAsync(stage, returnable);
            client.OnPositionPress = _ => new WpdV3Refusal
            {
                ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
                Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed],
                Code = "code-without-sentence",
            };
            stage.AutoAdjustCommand.Execute(null);
            await OneSettleAsync();
            RequireToldInTheCard("estimate without a sentence", WpdCaptureStageViewModel.OperationRefused);

            // The next press clears it: a press that is taken leaves no sentence in the card or at the end of the column.
            await PlacementPressShowAsync(stage, returnable);
            client.OnPositionPress = null;
            stage.AutoAdjustCommand.Execute(null);
            await OneSettleAsync();
            Check.False(stage.HasPositionPressNotice, "The next press that is taken clears the card.");
            Check.Equal(string.Empty, stage.PositionPressNotice);
            Check.Equal(string.Empty, stage.Notice);
            Check.False(stage.ShowNoticeBelow, "There is nothing to tell at the end of the right column either.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-placement-press a refusal of the estimate, a step and the return to automatic is told in the position card");
    }

    // A refusal of a press that is not of the position card (the AF button of a camera) is told where it always was, and not in the card.
    private static async Task PlacementPressOfAnotherKindIsToldBelowAsync()
    {
        var client = new FakeClient { OnFocus = _ => OnePressNotAllowed("code-of-af", "sentence-of-af") };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            Check.True(stage.AfOneCommand.CanExecute("Left"), "The AF button of the left camera can be pressed.");
            stage.AfOneCommand.Execute("Left");
            await OneSettleAsync();
            Check.Equal(1, client.FocusAliases.Count);
            Check.Equal("sentence-of-af", stage.Notice);
            Check.False(stage.HasPositionPressNotice, "A refusal of an AF press is not told in the position card.");
            Check.True(stage.ShowNoticeBelow, "It is told at the end of the right column, as before.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-placement-press a refusal of an AF press is still told at the end of the right column");
    }

    // After a swap or a turn that was taken, the estimate, the steps and the return to automatic stay offered while the layout is not read
    // again, however long that lasts: they say nothing about a wait, and a press goes to the Agent, which refuses one that names an old
    // picture by its serial. A swap's hold of the AF buttons of one camera has no count that ends it, so it must not reach these presses.
    private static async Task PlacementPressDoesNotWaitForTheLayoutAfterAPressOfThePlacementAsync()
    {
        var client = new RigFake { OffersTurns = true, Layout = RigLayoutOf(1, "CAM-A", "CAM-B", turnAllowed: true) };
        var (stage, root) = AfStage(client, perCamera: false);
        try
        {
            var returnable = PlacementPressReturnable(State("state-live-ready"));

            // A pass reads the layout; the state and the picture of the position card are then the ones of the test.
            async Task PassAsync()
            {
                await AfPollAsync(client, stage);
                await PlacementPressShowAsync(stage, returnable);
            }

            void RequirePressable(string when)
            {
                Check.True(stage.AutoAdjustCommand.CanExecute(null), $"{when}: the estimate can be pressed.");
                Check.True(stage.StepCommand.CanExecute("Left"), $"{when}: a step can be pressed.");
                Check.True(stage.AutomaticCommand.CanExecute(null), $"{when}: the return to automatic can be pressed.");
                Check.False(stage.HasAutoAdjustReason || stage.HasStepReason, $"{when}: nothing is said under the buttons.");
                Check.False(stage.AutoAdjustReason == WpdCaptureStageViewModel.AfWaitForPreviousText ||
                    stage.StepReason == WpdCaptureStageViewModel.AfWaitForPreviousText, $"{when}: the wait of the AF buttons is not said here.");
            }

            await PassAsync();
            RequirePressable("before a swap");

            // A swap that is taken, and a read of the layout after it that is set aside.
            client.AfterSwap = _ => client.ReadRefusal = RigNotUsed();
            stage.SwapSidesCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(1, client.SwapPresses.Count);
            await PlacementPressShowAsync(stage, returnable);
            RequirePressable("after the swap");
            var sent = client.Calls.Count;
            stage.AutoAdjustCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(sent + 1, client.Calls.Count);

            // The read is set aside again and again (more often than the count that ends a turn's hold): they stay offered throughout.
            for (var pass = 0; pass < 8; ++pass)
            {
                await PassAsync();
                RequirePressable($"after read {pass + 1} that is set aside");
            }
            sent = client.Calls.Count;
            stage.AutoAdjustCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(sent + 1, client.Calls.Count);

            // The next read that gives the layout changes nothing for them.
            client.ReadRefusal = null;
            client.Layout = RigLayoutOf(2, "CAM-B", "CAM-A", turnAllowed: true);
            await PassAsync();
            RequirePressable("after the layout is read");

            // A turn the Agent refuses and a turn that is taken leave them offered as well.
            client.OnTurnBoth = _ => OnePressNotAllowed("busy-now", "busy-sentence");
            client.AfterTurnBoth = _ => client.ReadRefusal = RigNotUsed();
            stage.TurnBothClockwiseCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(1, client.TurnBothPresses.Count);
            await PlacementPressShowAsync(stage, returnable);
            Check.True(stage.AutoAdjustCommand.CanExecute(null) && stage.StepCommand.CanExecute("Left") && stage.AutomaticCommand.CanExecute(null),
                "After a turn that was refused the three presses are offered.");

            client.OnTurnBoth = null;
            client.AfterTurnBoth = null;
            client.ReadRefusal = null;
            await PassAsync();
            client.AfterTurn = _ => client.ReadRefusal = RigNotUsed();
            stage.TurnCameraClockwiseCommand.Execute("CAM-A");
            await OneSettleAsync();
            Check.Equal(1, client.TurnCameraPresses.Count);
            await PlacementPressShowAsync(stage, returnable);
            RequirePressable("after a turn that was taken");
            client.ReadRefusal = null;
            await PassAsync();
            RequirePressable("after the layout is read again");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-placement-press the estimate, the steps and the return to automatic do not wait for the layout after a swap or a turn");
    }

    // The window: after a refusal of the estimate the sentence is in the position card, visible, read out when it appears, and the sentence at
    // the end of the right column is not drawn.
    private static async Task PlacementPressWindowAsync()
    {
        var client = new FakeClient();
        var (window, stage, _, root) = await FocusWindowAsync(client);
        try
        {
            stage.SetScreenAllowsActions(true);
            var inCard = (TextBlock)window.FindName("WpdCaptureStage_PositionPressNotice");
            // Inside a data template, so it has no name in the window's own scope: found in the tree, as the result's window test finds it.
            var below = Named<TextBlock>(window, "WpdCaptureStage_Notice");
            var card = (Border)window.FindName("WpdCaptureStage_PositionCard");

            var ready = State("state-live-ready");
            await PlacementPressShowAsync(stage, ready);
            window.UpdateLayout();
            Check.False(inCard.IsVisible, "The line in the card takes no room before a press.");

            client.OnPositionPress = _ => OnePressNotAllowed("code-in-window", "sentence-in-window");
            stage.AutoAdjustCommand.Execute(null);
            await OneSettleAsync();
            window.UpdateLayout();
            Check.Equal(1, client.Calls.Count(call => call.Press == WpdV3Press.AutoAdjust));
            Check.True(inCard.IsVisible && inCard.Text == "sentence-in-window", "The refusal is shown in the position card.");
            Check.True(ReferenceEquals(AncestorOf<Border>(inCard), card), "The line is inside the position card.");
            Check.True(below.Visibility == Visibility.Collapsed, "The sentence at the end of the right column is not drawn for it.");
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine("  wpd-placement-press the window shows the refusal of the estimate in the position card only");
    }
}
