using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// Ctrl+Enter on the two-camera route presses the capture button's own command, once, and only where that button could be pressed. The key
// is taken on this route whether or not a capture can start, so that a button that has the keyboard focus is not pressed by it. The keys
// are synthetic and only reach a window that has a fake Agent behind it.
internal static partial class WpdCaptureStageContracts
{
    private static async Task CaptureKeyAllAsync()
    {
        await CaptureKeyPressesOnceAsync("from the window", _ => null);
        await CaptureKeyPressesOnceAsync("from a button that has the focus", grid =>
        {
            var button = new Button { Content = "other button" };
            grid.Children.Add(button);
            return button;
        });
        await CaptureKeyPressesOnceAsync("from a text box that has the focus", grid =>
        {
            var box = new TextBox { AcceptsReturn = true };
            grid.Children.Add(box);
            return box;
        });
        await CaptureKeyNothingWhereTheButtonCannotBePressedAsync();
        CaptureKeySources();
    }

    private static async Task<(MainWindow Window, WpdCaptureStageViewModel Stage, FakeClient Client, DirectoryInfo Root,
        WpdV3StateResult Ready, WpdV3CompositeFrameResult Frame)> CaptureKeyWindowAsync()
    {
        var client = new FakeClient();
        var (window, stage, _, root) = await FocusWindowAsync(client);
        var ready = State("state-live-ready");
        var frame = new WpdV3CompositeFrameResult
        {
            FrameNumber = ready.Composite.FrameNumber,
            PlacementSerial = ready.Placement.Serial,
            Width = JoinedWidth,
            Height = JoinedHeight,
            SeamColumn = 100,
            Jpeg = AfJpeg(JoinedWidth, JoinedHeight),
        };
        await stage.ApplyStateAsync(ready, frame);
        window.UpdateLayout();
        return (window, stage, client, root, ready, frame);
    }

    private static int CapturePresses(FakeClient client) => client.Calls.Count(call => call.Press == WpdV3Press.CapturePair);

    // One Ctrl+Enter is one capture press, with the placement the screen shows; the key is taken, the focused control is not pressed, and
    // a second one while the capture is waited for sends nothing.
    private static async Task CaptureKeyPressesOnceAsync(string name, Func<Grid, UIElement?> addTarget)
    {
        var (window, stage, client, root, ready, _) = await CaptureKeyWindowAsync();
        try
        {
            var target = addTarget((Grid)window.FindName("RootCanvas"));
            window.UpdateLayout();
            var clicks = 0;
            if (target is Button button)
                button.Click += (_, _) => clicks++;
            FocusWithoutActivating(window, target);
            Check.True(stage.CanCapture, $"{name}: the capture button can be pressed.");

            var key = RaiseKey(window, Key.Enter, ModifierKeys.Control, target: target);
            Check.True(key.Handled, $"{name}: Ctrl+Enter is taken.");
            await FocusDrainAsync(window);
            Check.True(client.Calls.SequenceEqual([(WpdV3Press.CapturePair, ready.Placement.Serial)]),
                $"{name}: one capture press with the placement on the screen.");
            Check.Equal(0, clicks);

            var second = RaiseKey(window, Key.Enter, ModifierKeys.Control, target: target);
            await FocusDrainAsync(window);
            Check.True(second.Handled && CapturePresses(client) == 1, $"{name}: a second Ctrl+Enter sends nothing more.");
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine($"  wpd-capture-key Ctrl+Enter presses the capture once ({name})");
    }

    // Where the capture button cannot be pressed nothing is sent, and the key is still taken: the per-camera view, a capture under way and
    // the result screen. A held key, the plain Enter and Ctrl+Shift+Enter are not a capture press.
    private static async Task CaptureKeyNothingWhereTheButtonCannotBePressedAsync()
    {
        var (window, stage, client, root, ready, frame) = await CaptureKeyWindowAsync();
        try
        {
            Check.True(stage.CanCapture, "The capture button can be pressed in the joined view.");
            var plain = RaiseKey(window, Key.Enter, ModifierKeys.None);
            Check.False(plain.Handled, "The plain Enter is left to the control that has it.");
            var shifted = RaiseKey(window, Key.Enter, ModifierKeys.Control | ModifierKeys.Shift);
            Check.False(shifted.Handled, "Ctrl+Shift+Enter is not taken.");
            var repeated = RaiseKey(window, Key.Enter, ModifierKeys.Control, repeat: true);
            Check.True(repeated.IsRepeat && repeated.Handled, "The repeat of Ctrl+Enter is taken.");
            await FocusDrainAsync(window);
            Check.Equal(0, CapturePresses(client));
            Check.True(client.Calls.Count == 0, "Nothing at all was sent by these keys.");

            var rootGrid = (Grid)window.FindName("RootCanvas");
            var other = new Button { Content = "other button" };
            var clicks = 0;
            other.Click += (_, _) => clicks++;
            rootGrid.Children.Add(other);
            window.UpdateLayout();
            FocusWithoutActivating(window, other);

            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            Check.False(stage.CanCapture, "The per-camera view cannot capture.");
            var perCamera = RaiseKey(window, Key.Enter, ModifierKeys.Control, target: other);
            await FocusDrainAsync(window);
            Check.True(perCamera.Handled && clicks == 0, "The key is taken in the per-camera view and the focused button is not pressed.");
            Check.Equal(0, CapturePresses(client));

            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            await stage.ApplyStateAsync(ready, frame);
            foreach (var fixture in new[] { "state-capture-stopping-live", "state-capture-capturing", "state-capture-composing" })
            {
                await stage.ApplyStateAsync(State(fixture));
                Check.False(stage.CanCapture, $"A capture is under way ({fixture}).");
                var underWay = RaiseKey(window, Key.Enter, ModifierKeys.Control, target: other);
                await FocusDrainAsync(window);
                Check.True(underWay.Handled && clicks == 0, $"The key is taken while a capture is under way ({fixture}).");
                Check.Equal(0, CapturePresses(client));
            }

            var ended = WriteEvidence(root.FullName, State("state-capture-composite-warning"), out _);
            await stage.ApplyStateAsync(ended);
            window.UpdateLayout();
            Check.False(stage.CanCapture, "The result screen cannot capture.");
            var onResult = RaiseKey(window, Key.Enter, ModifierKeys.Control, target: other);
            await FocusDrainAsync(window);
            Check.True(onResult.Handled && clicks == 0, "The key is taken on the result screen and the focused button is not pressed.");
            Check.True(CapturePresses(client) == 0 && client.Calls.Count == 0, "Nothing was sent from any of these screens.");
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine("  wpd-capture-key Ctrl+Enter sends nothing where the capture button cannot be pressed");
    }

    // The sources say it as well: one entry that executes the stage's own capture command under its own CanExecute, before the early
    // return for a text box, with the repeat check, and no capture condition of its own.
    private static void CaptureKeySources()
    {
        var windowSource = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml.cs"));
        var start = windowSource.IndexOf("private void Window_PreviewKeyDown", StringComparison.Ordinal);
        var end = windowSource.IndexOf("private void ToggleTechnicalDetail_Click", StringComparison.Ordinal);
        Check.True(start >= 0 && end > start, "The key handler is found.");
        var handler = windowSource[start..end];
        Check.True(handler.Contains("Key.Enter", StringComparison.Ordinal) && handler.Contains("IsRepeat", StringComparison.Ordinal),
            "The handler has a Ctrl+Enter branch with the repeat check.");
        Check.Equal(1, CountOf(windowSource, "CaptureCommand.Execute("));
        Check.Equal(1, CountOf(handler, "CaptureCommand.CanExecute("));
        Check.True(handler.IndexOf("Key.Enter", StringComparison.Ordinal) < handler.IndexOf("TextBoxBase", StringComparison.Ordinal),
            "The Ctrl+Enter branch comes before the early return for a text box.");
        Check.False(handler.Contains("CanCapture", StringComparison.Ordinal),
            "The handler asks the command, not a condition of its own.");

        Console.WriteLine("  wpd-capture-key the sources have one entry and no condition of their own");
    }
}
