using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The bubble of the placement (#463). The swap button, the two buttons that turn both cameras and the two buttons of each camera are not on
// the screen all the time: they are in a bubble that the button [並び・向き] opens. Opening and closing it is a state of the screen only and
// sends nothing; a press in the bubble sends the one press it always sent, and does not close it; it closes when the layout is gone, when a
// result replaces the preparation and when the connection is let go. The sentences below are test data, not the Agent's wording; the words
// of the button and of its tooltip are the two drafts of rig_layout_text.hpp.
internal static partial class WpdCaptureStageContracts
{
    // Every way to a swap or a turn that has a button. They are in the bubble and nowhere else in the window.
    private static readonly string[] RigPanelButtonIds =
    [
        "WpdSwapSides", "WpdTurnBothClockwise", "WpdTurnBothCounterclockwise", "WpdTurnClockwise", "WpdTurnCounterclockwise",
    ];

    private static async Task RigPanelAllAsync()
    {
        await RigPanelStateAsync();
        await RigPanelWindowAsync();
        RigPanelSources();
    }

    // The content of the bubble. A closed bubble is not on the screen, so it is laid out on its own, as it would be laid out when it opens,
    // to read what it holds; an open one is laid out where it is.
    private static FrameworkElement RigBubble(Window window)
    {
        var popup = window.FindName("WpdCaptureStage_RigLayoutPopup") as Popup;
        Check.True(popup?.Child is FrameworkElement, "The window has the bubble of the placement.");
        var content = (FrameworkElement)popup!.Child;
        if (System.Windows.Media.VisualTreeHelper.GetParent(content) is null)
        {
            content.InvalidateMeasure();
            content.Measure(new Size(double.PositiveInfinity, double.PositiveInfinity));
            content.Arrange(new Rect(content.DesiredSize));
            // A binding that looks for an ancestor is tied when the dispatcher next runs its data binding work, as it does before a person
            // sees an opened bubble; let it run, so that what is read here is what the opened bubble holds.
            content.Dispatcher.Invoke(System.Windows.Threading.DispatcherPriority.ApplicationIdle, static () => { });
            content.UpdateLayout();
        }
        else
        {
            content.UpdateLayout();
        }

        return content;
    }

    // Whether the element and everything between it and the root are shown (not hidden and not collapsed). The bubble is not in the
    // window's tree, so IsVisible says nothing of what it holds.
    private static bool RigVisibleIn(UIElement element, UIElement root)
    {
        for (DependencyObject? at = element; at is not null; at = System.Windows.Media.VisualTreeHelper.GetParent(at))
        {
            if (at is UIElement shown && shown.Visibility != Visibility.Visible)
                return false;
            if (ReferenceEquals(at, root))
                return true;
        }

        return false;
    }

    private static bool RigIsIn(DependencyObject element, DependencyObject root)
    {
        for (DependencyObject? at = element; at is not null; at = System.Windows.Media.VisualTreeHelper.GetParent(at))
        {
            if (ReferenceEquals(at, root))
                return true;
        }

        return false;
    }

    // The buttons of the bubble with the automation id, shown or not.
    private static Button[] RigBubbleButtons(Window window, string automationId) =>
        VisualDescendants<Button>(RigBubble(window)).Where(button => AutomationProperties.GetAutomationId(button) == automationId).ToArray();

    // Whether an element of the placement is on the screen: an element of the bubble is shown when the bubble would show it, and any other when it is visible.
    private static bool RigPlacementShown(Window window, FrameworkElement element)
    {
        var bubble = RigBubble(window);
        return RigIsIn(element, bubble) ? RigVisibleIn(element, bubble) : element.IsVisible;
    }

    private static double RigPanelTop(FrameworkElement element, FrameworkElement bubble) =>
        element.TransformToAncestor(bubble).Transform(new Point(0, 0)).Y;

    // The stage alone: the state of the bubble and what sends and what does not.
    private static async Task RigPanelStateAsync()
    {
        // An Agent without the layout: there is nothing to open, and the screen is told so that a button that asked goes back.
        var plain = new FakeClient();
        var (plainStage, plainRoot) = AfStage(plain);
        try
        {
            await AfPollAsync(plain, plainStage);
            var told = new List<string?>();
            plainStage.PropertyChanged += (_, arguments) => told.Add(arguments.PropertyName);
            plainStage.IsRigLayoutPanelOpen = true;
            Check.False(plainStage.IsRigLayoutPanelOpen, "The bubble is not opened while the Agent answers no layout.");
            Check.True(told.Contains(nameof(WpdCaptureStageViewModel.IsRigLayoutPanelOpen)),
                "The screen is told that the bubble stays closed.");
        }
        finally
        {
            plainStage.Close();
            plainRoot.Delete(recursive: true);
        }

        var client = new RigFake { OffersTurns = true, Layout = RigLayoutOf(1, "CAM-B", "CAM-A", turnAllowed: true) };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            Check.False(stage.IsRigLayoutPanelOpen, "The bubble is closed at first.");
            var traffic = RigResultTraffic(client);
            stage.IsRigLayoutPanelOpen = true;
            Check.True(stage.IsRigLayoutPanelOpen, "The bubble opens while the Agent answers a layout.");
            stage.IsRigLayoutPanelOpen = false;
            Check.False(stage.IsRigLayoutPanelOpen, "The bubble closes.");
            stage.IsRigLayoutPanelOpen = true;
            await OneSettleAsync();
            Check.True(RigResultTraffic(client) == traffic, "Opening and closing the bubble sends nothing to the Agent.");

            // A press in the bubble does not close it, so that turns can follow one another.
            stage.SwapSidesCommand.Execute(null);
            await OneSettleAsync();
            stage.TurnBothClockwiseCommand.Execute(null);
            await OneSettleAsync();
            stage.TurnCameraCounterclockwiseCommand.Execute("CAM-B");
            await OneSettleAsync();
            Check.Equal(1, client.SwapPresses.Count);
            Check.Equal(1, client.TurnBothPresses.Count);
            Check.Equal(1, client.TurnCameraPresses.Count);
            Check.True(stage.IsRigLayoutPanelOpen, "A press does not close the bubble.");

            // The Agent no longer answers the layout: the bubble closes and the screen is told.
            var told = new List<string?>();
            stage.PropertyChanged += (_, arguments) => told.Add(arguments.PropertyName);
            client.Layout = null;
            await AfPollAsync(client, stage);
            Check.False(stage.IsRigLayoutAvailable, "No layout is offered.");
            Check.False(stage.IsRigLayoutPanelOpen, "The bubble closes when the Agent no longer answers the layout.");
            Check.True(told.Contains(nameof(WpdCaptureStageViewModel.IsRigLayoutPanelOpen)), "The screen is told that the bubble closed.");

            // It does not open again by itself when the layout is back.
            client.Layout = RigLayoutOf(2, "CAM-B", "CAM-A", turnAllowed: true);
            await AfPollAsync(client, stage);
            Check.True(stage.IsRigLayoutAvailable, "The layout is back.");
            Check.False(stage.IsRigLayoutPanelOpen, "The bubble stays closed when the layout comes back.");

            // A result replaces the preparation: the bubble closes, and cannot be opened while the result is on the screen.
            stage.IsRigLayoutPanelOpen = true;
            Check.True(stage.IsRigLayoutPanelOpen, "The bubble is open before the result.");
            await stage.ApplyStateAsync(WriteEvidence(root.FullName, State("state-capture-composite-warning"), out _));
            Check.False(stage.IsPreparationVisible, "The result replaces the preparation.");
            Check.False(stage.IsRigLayoutPanelOpen, "The bubble closes when a result is on the screen.");
            stage.IsRigLayoutPanelOpen = true;
            Check.False(stage.IsRigLayoutPanelOpen, "The bubble cannot be opened while a result is on the screen.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-turn the bubble of the placement opens only with a layout, sends nothing, stays open through a press and closes with the layout or a result");
    }

    // The window: the button that opens the bubble, the bubble's content in its order, a press from it, its reasons, and its closing.
    private static async Task RigPanelWindowAsync()
    {
        var client = new RigAfFake
        {
            OffersTurns = true,
            Answer = AfAnswer("af-area-ready"),
            Layout = RigLayoutOf(1, "CAM-B", "CAM-A", turnAllowed: true),
        };
        var (window, stage, _, root) = await FocusWindowAsync(client);
        try
        {
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            await AfPollAsync(client, stage);
            window.UpdateLayout();

            // The button: shown only with the layout, with the drafts' words, and the bubble is closed at first.
            var toggle = LiveGridNamed<ToggleButton>(window, "WpdCaptureStage_RigLayoutPanelToggle");
            var popup = LiveGridNamed<Popup>(window, "WpdCaptureStage_RigLayoutPopup");
            Check.True(Equals(toggle.Content, "並び・向き") && Equals(toggle.ToolTip, "左右の入れ替えと、映像の回転を開く") &&
                       AutomationProperties.GetAutomationId(toggle) == "WpdRigLayoutPanelToggle", "The button reads the draft words and is named.");
            Check.True(toggle.IsVisible, "The button is shown while the Agent answers a layout.");
            Check.True(toggle.IsChecked == false && !popup.IsOpen, "The bubble is closed at first.");
            Check.False(popup.StaysOpen, "A press outside the bubble closes it.");
            Check.Equal(2, VisualDescendants<Border>(window).Count(border => AutomationProperties.GetAutomationId(border) == "WpdPaneBand" && border.IsVisible));

            // None of the buttons is on the screen outside the bubble: not beside the view choice and not in a camera's own row.
            bool ButtonOutsideBubble() => VisualDescendants<Button>(window).Any(button => RigPanelButtonIds.Contains(AutomationProperties.GetAutomationId(button)));
            Check.False(ButtonOutsideBubble(), "No button of the placement is on the screen while the bubble is closed.");

            stage.IsRigLayoutPanelOpen = true;
            Check.True(toggle.IsChecked == true && popup.IsOpen, "Opening the bubble checks the button and opens the popup.");
            Check.False(ButtonOutsideBubble(), "No button of the placement is in a camera's row or beside the view choice while the bubble is open.");

            // The content: the swap button, the two buttons for both cameras, and a row for each camera, the left camera first.
            var bubble = RigBubble(window);
            var swap = RigBubbleButtons(window, "WpdSwapSides").Single();
            var bothClockwise = RigBubbleButtons(window, "WpdTurnBothClockwise").Single();
            var bothCounterclockwise = RigBubbleButtons(window, "WpdTurnBothCounterclockwise").Single();
            var clockwise = RigBubbleButtons(window, "WpdTurnClockwise");
            var counterclockwise = RigBubbleButtons(window, "WpdTurnCounterclockwise");
            Check.Equal(2, clockwise.Length);
            Check.Equal(2, counterclockwise.Length);
            Check.True(new[] { swap, bothClockwise, bothCounterclockwise }.Concat(clockwise).Concat(counterclockwise).All(button => RigVisibleIn(button, bubble)),
                "All seven buttons are shown in the bubble.");
            Check.True(swap.Content is "左右を入れ替える" && bothClockwise.Content is "2 台とも右に 90° 回す" && bothCounterclockwise.Content is "2 台とも左に 90° 回す" &&
                       clockwise.All(button => button.Content is "右に 90° 回す") && counterclockwise.All(button => button.Content is "左に 90° 回す"),
                "The buttons read the words they always read.");
            Check.True(ReferenceEquals(swap.Command, stage.SwapSidesCommand) && ReferenceEquals(bothClockwise.Command, stage.TurnBothClockwiseCommand) &&
                       ReferenceEquals(bothCounterclockwise.Command, stage.TurnBothCounterclockwiseCommand) &&
                       clockwise.All(button => ReferenceEquals(button.Command, stage.TurnCameraClockwiseCommand)) &&
                       counterclockwise.All(button => ReferenceEquals(button.Command, stage.TurnCameraCounterclockwiseCommand)),
                "Each button is bound to its own command.");
            Check.Equal("CAM-B,CAM-A", string.Join(",", clockwise.OrderBy(button => RigPanelTop(button, bubble)).Select(button => button.CommandParameter)));
            Check.Equal("CAM-B,CAM-A", string.Join(",", counterclockwise.OrderBy(button => RigPanelTop(button, bubble)).Select(button => button.CommandParameter)));
            var headings = VisualDescendants<TextBlock>(bubble).Where(text => text.Text.StartsWith("heading-", StringComparison.Ordinal) && RigVisibleIn(text, bubble))
                .OrderBy(text => RigPanelTop(text, bubble)).ToArray();
            Check.Equal("heading-left-CAM-B,heading-right-CAM-A", string.Join(",", headings.Select(text => text.Text)));
            Check.True(RigPanelTop(swap, bubble) < RigPanelTop(bothClockwise, bubble) && RigPanelTop(bothClockwise, bubble) < RigPanelTop(headings[0], bubble) &&
                       RigPanelTop(headings[0], bubble) < clockwise.Min(button => RigPanelTop(button, bubble)) &&
                       clockwise.Max(button => RigPanelTop(button, bubble)) > RigPanelTop(headings[1], bubble),
                "The swap button is first, then the two buttons for both cameras, then each camera under its heading.");
            Check.True(clockwise.Concat(counterclockwise).All(button =>
                           AutomationProperties.GetLabeledBy(button) is TextBlock heading && heading.Text == ((WpdLivePaneViewModel)button.DataContext).HeadingText),
                "Each camera's buttons are tied to its heading.");
            Check.True(clockwise.Concat(counterclockwise).All(button => Equals(button.CommandParameter, ((WpdLivePaneViewModel)button.DataContext).Alias)),
                "Each camera's buttons send the alias of their own camera.");
            Check.False(VisualDescendants<TextBlock>(bubble).Any(text => text.Text.StartsWith("reason-", StringComparison.Ordinal) && RigVisibleIn(text, bubble)),
                "No reason is shown while the Agent allows the swap and the turn.");

            // A press in the bubble sends the one press, for the camera of its own row.
            swap.Command!.Execute(swap.CommandParameter);
            await OneSettleAsync();
            Check.Equal(1, client.SwapPresses.Count);
            Check.Equal(1, client.SwapPresses[0]);
            bothClockwise.Command!.Execute(bothClockwise.CommandParameter);
            await OneSettleAsync();
            bothCounterclockwise.Command!.Execute(bothCounterclockwise.CommandParameter);
            await OneSettleAsync();
            Check.Equal(2, client.TurnBothPresses.Count);
            Check.True(client.TurnBothPresses[0] is { SeenRigLayoutSerial: 1, Direction: WpdV3TurnDirection.Clockwise } &&
                       client.TurnBothPresses[1] is { SeenRigLayoutSerial: 1, Direction: WpdV3TurnDirection.Counterclockwise },
                "The buttons for both cameras send one turn of both, each in its own direction.");
            var rightClockwise = clockwise.Single(button => Equals(button.CommandParameter, "CAM-A"));
            var leftCounterclockwise = counterclockwise.Single(button => Equals(button.CommandParameter, "CAM-B"));
            Check.True(rightClockwise.Command!.CanExecute(rightClockwise.CommandParameter), "A camera's button can be pressed while the Agent allows the turn.");
            rightClockwise.Command.Execute(rightClockwise.CommandParameter);
            await OneSettleAsync();
            leftCounterclockwise.Command!.Execute(leftCounterclockwise.CommandParameter);
            await OneSettleAsync();
            Check.Equal(2, client.TurnCameraPresses.Count);
            Check.True(client.TurnCameraPresses[0] is { SeenRigLayoutSerial: 1, CameraAlias: "CAM-A", Direction: WpdV3TurnDirection.Clockwise } &&
                       client.TurnCameraPresses[1] is { SeenRigLayoutSerial: 1, CameraAlias: "CAM-B", Direction: WpdV3TurnDirection.Counterclockwise },
                "A camera's button sends the turn of its own camera in its own direction.");
            Check.Equal(1, client.SwapPresses.Count);

            // The Agent does not allow the swap or the turn: the buttons stay, cannot be pressed, and the Agent's reasons are told in the bubble.
            client.Layout = RigLayoutOf(2, "CAM-B", "CAM-A", swapAllowed: false, swapReason: "reason-swap-bubble", turnAllowed: false, turnReason: "reason-turn-bubble");
            await AfPollAsync(client, stage);
            bubble = RigBubble(window);
            var reasons = VisualDescendants<TextBlock>(bubble).Where(text => text.Text.StartsWith("reason-", StringComparison.Ordinal) && RigVisibleIn(text, bubble))
                .OrderBy(text => RigPanelTop(text, bubble)).Select(text => text.Text).ToArray();
            Check.Equal("reason-swap-bubble,reason-turn-bubble", string.Join(",", reasons));
            Check.True(new[] { swap, bothClockwise, bothCounterclockwise }.Concat(clockwise).Concat(counterclockwise).All(button => !button.IsEnabled),
                "No button of the bubble can be pressed while the Agent does not allow it.");
            Check.True(Equals(swap.ToolTip, "reason-swap-bubble") && AutomationProperties.GetHelpText(swap) == "reason-swap-bubble" &&
                       clockwise.Concat(counterclockwise).Append(bothClockwise).Append(bothCounterclockwise)
                           .All(button => Equals(button.ToolTip, "reason-turn-bubble") && AutomationProperties.GetHelpText(button) == "reason-turn-bubble"),
                "The buttons give the Agent's reason as it came.");

            // The Agent no longer answers the layout: no button, and the bubble is closed.
            client.Layout = null;
            await AfPollAsync(client, stage);
            window.UpdateLayout();
            Check.False(stage.IsRigLayoutPanelOpen, "The bubble closes with the layout.");
            Check.True(toggle.IsChecked == false && !popup.IsOpen && !toggle.IsVisible, "The button is gone and the popup is closed.");
            bubble = RigBubble(window);
            Check.False(new[] { swap, bothClockwise, bothCounterclockwise }.Concat(clockwise).Concat(counterclockwise).Any(button => RigVisibleIn(button, bubble)),
                "No button of the bubble is shown without a layout.");

            // The layout is back and a result replaces the preparation: the bubble closes with the button.
            client.Layout = RigLayoutOf(3, "CAM-B", "CAM-A", turnAllowed: true);
            await AfPollAsync(client, stage);
            window.UpdateLayout();
            Check.True(toggle.IsVisible && toggle.IsChecked == false && !popup.IsOpen, "The button is back and the bubble is closed.");
            stage.IsRigLayoutPanelOpen = true;
            Check.True(toggle.IsChecked == true && popup.IsOpen, "The bubble opens again.");
            await stage.ApplyStateAsync(WriteEvidence(root.FullName, State("state-capture-composite-warning"), out _));
            window.UpdateLayout();
            Check.False(stage.IsRigLayoutPanelOpen, "The bubble closes when a result replaces the preparation.");
            Check.True(toggle.IsChecked == false && !popup.IsOpen && !toggle.IsVisible, "The button is gone and the popup is closed while the result is shown.");

            Check.Equal(2, client.TurnBothPresses.Count);
            Check.Equal(2, client.TurnCameraPresses.Count);
            Check.Equal(1, client.SwapPresses.Count);
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine("  wpd-rig-turn the button [並び・向き] opens a bubble with the swap, the turns of both cameras and each camera's turns, left camera first, and a press from it sends the one press");
    }

    // The sources: the buttons are in the bubble and nowhere else, the bubble is closed by an outside press only, and nothing in the code
    // behind or in the setter sends anything for it.
    private static void RigPanelSources()
    {
        var markup = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"));
        var behind = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml.cs"));
        var code = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdCaptureStageViewModel.cs"));

        var popupStart = markup.IndexOf("<Popup x:Name=\"WpdCaptureStage_RigLayoutPopup\"", StringComparison.Ordinal);
        Check.True(popupStart >= 0 && markup.IndexOf("<Popup x:Name=\"WpdCaptureStage_RigLayoutPopup\"", popupStart + 1, StringComparison.Ordinal) < 0,
            "The bubble is one element of the markup.");
        var popupEnd = markup.IndexOf("</Popup>", popupStart, StringComparison.Ordinal);
        Check.True(popupEnd > popupStart, "The bubble is closed.");
        var bubble = markup[popupStart..popupEnd];
        Check.True(bubble.Contains("StaysOpen=\"False\"", StringComparison.Ordinal) &&
                   bubble.Contains("IsOpen=\"{Binding IsRigLayoutPanelOpen, Mode=TwoWay}\"", StringComparison.Ordinal),
            "The bubble closes by a press outside it and is the one state of the screen.");
        Check.False(bubble.Contains("Click=", StringComparison.Ordinal) || bubble.Contains("IsOpen=\"False\"", StringComparison.Ordinal),
            "Nothing in the bubble closes it.");
        foreach (var id in RigPanelButtonIds)
        {
            var mark = $"AutomationProperties.AutomationId=\"{id}\"";
            Check.Equal(1, CountOf(markup, mark));
            Check.True(bubble.Contains(mark, StringComparison.Ordinal), $"{id} is in the bubble.");
        }

        var preparation = markup.IndexOf("<Grid Visibility=\"{Binding IsPreparationVisible,", StringComparison.Ordinal);
        var result = markup.IndexOf("<Grid Visibility=\"{Binding IsResultPanelVisible,", StringComparison.Ordinal);
        Check.True(preparation >= 0 && popupStart > preparation && popupStart < result, "The bubble is in the part that a result replaces.");

        var toggleStart = markup.IndexOf("<ToggleButton x:Name=\"WpdCaptureStage_RigLayoutPanelToggle\"", StringComparison.Ordinal);
        Check.True(toggleStart >= 0, "The button of the bubble is in the markup.");
        var toggle = markup[toggleStart..markup.IndexOf("/>", toggleStart, StringComparison.Ordinal)];
        Check.True(toggle.Contains("IsChecked=\"{Binding IsRigLayoutPanelOpen, Mode=TwoWay}\"", StringComparison.Ordinal) &&
                   toggle.Contains("Visibility=\"{Binding IsRigLayoutAvailable,", StringComparison.Ordinal) &&
                   !toggle.Contains("Command=", StringComparison.Ordinal),
            "The button only opens and closes the bubble, and is shown only with the layout.");
        Check.Equal(1, CountOf(markup, "Content=\"並び・向き\""));
        Check.Equal(1, CountOf(markup, "ToolTip=\"左右の入れ替えと、映像の回転を開く\""));

        // Nothing but the markup's two bindings opens or closes it, and the setter sends nothing.
        Check.Equal(0, CountOf(behind, "IsRigLayoutPanelOpen"));
        var from = code.IndexOf("public bool IsRigLayoutPanelOpen", StringComparison.Ordinal);
        var to = code.IndexOf("private void CloseRigLayoutPanel()", StringComparison.Ordinal);
        Check.True(from >= 0 && to > from, "The state of the bubble is found in the code.");
        var state = code[from..to];
        Check.False(state.Contains("SendAsync", StringComparison.Ordinal) || state.Contains("Client", StringComparison.Ordinal),
            "The state of the bubble sends nothing.");

        Console.WriteLine("  wpd-rig-turn the sources keep every button of the placement in the bubble, and the bubble a state of the screen that sends nothing");
    }
}
