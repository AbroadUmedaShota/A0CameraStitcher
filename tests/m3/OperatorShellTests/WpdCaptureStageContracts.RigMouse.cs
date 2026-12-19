using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The placement of the two cameras through the real mouse (#464 M-17). The other groups call the window's handlers or the stage's commands;
// this one moves the real cursor and presses the real left button, so that the whole way is walked: the operating system's message, the
// window's own handlers, the hit test under the cursor, and the stage.
//   1. A heading band dragged onto the other band is one swap press; a drag the Agent does not allow sends nothing and shows its reason.
//   2. A click on the picture of a camera shown turned by a quarter turn reaches the pixel of the JPEG as the camera sent it.
//
// THIS GROUP MOVES THE REAL MOUSE (--wpd-rig-mouse). It needs an interactive desktop, a window that can come to the front, and a hand that
// stays off the mouse while it runs (about ten seconds). The cursor is put back where it was at the end. When the desktop cannot take the
// test (no cursor control, a window that cannot be activated, a target that another window covers), the group reports SKIP and its reason
// through RigMouseSkipReason; it does not pass for what it did not do.
//
// The screen may be portrait (for example 1080 x 1920) or landscape. The window is made to fit the work area of the screen it is on, the canvas
// of the window scales by its aspect ratio, and every target below is read from the window's own visual tree (PointToScreen) and not from a
// constant, so the group does not depend on the orientation or the scale. The tolerance of the clicked pixel follows the measured scale.
internal static partial class WpdCaptureStageContracts
{
    // The reason the group did not run, or null when it ran.
    public static string? RigMouseSkipReason { get; private set; }

    private static class RigMouseNative
    {
        public const uint LeftDown = 0x0002;
        public const uint LeftUp = 0x0004;
        public const int VirtualScreenLeft = 76;
        public const int VirtualScreenTop = 77;
        public const int VirtualScreenWidth = 78;
        public const int VirtualScreenHeight = 79;
        public const uint RootAncestor = 2;

        [StructLayout(LayoutKind.Sequential)]
        public struct Position
        {
            public int X;
            public int Y;
        }

        [DllImport("user32.dll")]
        [return: MarshalAs(UnmanagedType.Bool)]
        public static extern bool SetCursorPos(int x, int y);

        [DllImport("user32.dll")]
        [return: MarshalAs(UnmanagedType.Bool)]
        public static extern bool GetCursorPos(out Position position);

        [DllImport("user32.dll")]
        public static extern void mouse_event(uint flags, uint dx, uint dy, uint data, UIntPtr extraInfo);

        [DllImport("user32.dll")]
        public static extern uint GetDoubleClickTime();

        [DllImport("user32.dll")]
        public static extern int GetSystemMetrics(int index);

        [DllImport("user32.dll")]
        public static extern IntPtr WindowFromPoint(Position point);

        [DllImport("user32.dll")]
        public static extern IntPtr GetAncestor(IntPtr window, uint flags);
    }

    private static readonly Stopwatch RigMouseClock = Stopwatch.StartNew();
    private static long RigMouseLastDownMs = -1_000_000;

    public static async Task RunRigMouseAsync()
    {
        RigMouseSkipReason = null;
        var client = new RigAfFake
        {
            OffersTurns = true,
            Answer = AfAnswer("af-area-ready"),
            Layout = RigLayoutOf(1, "CAM-A", "CAM-B", swapAllowed: false, swapReason: "reason-mouse-refused", turnAllowed: true),
            FrameFor = AfFrames(),
        };
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-rig-mouse-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        var work = SystemParameters.WorkArea;
        var window = new MainWindow(root.FullName, stage)
        {
            WindowStartupLocation = WindowStartupLocation.Manual,
            Left = work.Left,
            Top = work.Top,
            MinWidth = 640,
            MinHeight = 360,
            Width = Math.Min(1600, work.Width),
            Height = Math.Min(900, work.Height),
            ShowActivated = true,
            ShowInTaskbar = false,
            Topmost = true,
        };
        var haveOriginal = RigMouseNative.GetCursorPos(out var original);
        try
        {
            // Nothing of the window takes the mouse while it is set up: the dispatcher runs during the set-up, and a cursor that happens to be over
            // the window must not start anything before the test points at a target.
            window.IsHitTestVisible = false;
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
            window.IsHitTestVisible = true;

            if (!await RigMouseReadyAsync(window))
            {
                Console.WriteLine($"  wpd-rig-mouse SKIP {RigMouseSkipReason}");
                return;
            }

            await RigMouseRefusedDragSendsNothingAsync(window, stage, client);
            await RigMouseDragSendsOneSwapAsync(window, stage, client);
            await RigMouseClickOnTurnedPictureReachesTheJpegPixelAsync(window, stage, client);
        }
        finally
        {
            if (haveOriginal)
                RigMouseNative.SetCursorPos(original.X, original.Y);
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            stage.Close();
            root.Delete(recursive: true);
        }
    }

    // The window is on a screen that takes the cursor and is the active window, or the group is skipped with its reason.
    private static async Task<bool> RigMouseReadyAsync(MainWindow window)
    {
        window.Activate();
        await RigMouseWaitAsync(200);
        var line = VisualDescendants<TextBlock>(window)
            .FirstOrDefault(text => AutomationProperties.GetAutomationId(text) == "WpdRigLayoutLine" && text.IsVisible);
        if (line is null)
        {
            RigMouseSkipReason = "the line of the layout, the place of the first click, is not on the screen";
            return false;
        }

        var target = RigMouseCenterOf(line);
        if (!RigMouseCanReach(window, target, out var why))
        {
            RigMouseSkipReason = why;
            return false;
        }

        if (!RigMouseNative.SetCursorPos((int)Math.Round(target.X), (int)Math.Round(target.Y)))
        {
            RigMouseSkipReason = "the cursor cannot be moved by this process";
            return false;
        }

        await RigMouseWaitAsync(100);
        var seen = Mouse.GetPosition(window);
        var expected = window.PointFromScreen(target);
        if (Math.Abs(seen.X - expected.X) > 2 || Math.Abs(seen.Y - expected.Y) > 2)
        {
            RigMouseSkipReason = $"the place the window reads for the cursor ({seen}) is not the place it was put at ({expected}); the screen scaling is not read the same";
            return false;
        }

        // A click on a part that is neither a picture nor a band activates the window and starts nothing.
        if (!window.IsActive)
        {
            await RigMouseClickAsync(target);
            await RigMouseWaitAsync(200);
        }

        if (!window.IsActive)
        {
            RigMouseSkipReason = "the window cannot be made the active window, so its first click would be taken as the one that activates it";
            return false;
        }

        return true;
    }

    // ---- 1. a drag of a heading band ----

    // A drag the Agent does not allow: nothing is sent, and the screen says the Agent's reason.
    private static async Task RigMouseRefusedDragSendsNothingAsync(MainWindow window, WpdCaptureStageViewModel stage, RigAfFake client)
    {
        var bands = RigMouseBands(window);
        Check.Equal(2, bands.Length);
        Check.Equal("CAM-A,CAM-B", string.Join(",", bands.Select(band => ((WpdLivePaneViewModel)band.DataContext).Alias)));
        Check.False(stage.SwapSidesCommand.CanExecute(null), "The swap is not offered while the Agent does not allow it.");

        await RigMouseDragAsync(window, bands[0], bands[1]);
        await RigMouseWaitAsync(400);

        Check.Equal(0, client.SwapPresses.Count);
        Check.Equal(0, client.Calls.Count);
        Check.Equal(0, client.AfPresses.Count);
        Check.Equal("reason-mouse-refused", stage.Notice);
        Console.WriteLine("  wpd-rig-mouse a heading band dragged onto the other sends nothing and shows the reason while the swap is not allowed");
    }

    // A drag the Agent allows: one swap press, against the layout on the screen, and no AF press (a band is not a picture).
    private static async Task RigMouseDragSendsOneSwapAsync(MainWindow window, WpdCaptureStageViewModel stage, RigAfFake client)
    {
        client.Layout = RigLayoutOf(2, "CAM-A", "CAM-B", turnAllowed: true);
        client.AfterSwap = _ => client.Layout = RigLayoutOf(3, "CAM-B", "CAM-A", turnAllowed: true);
        await AfPollAsync(client, stage);
        window.UpdateLayout();
        var bands = RigMouseBands(window);
        Check.Equal(2, bands.Length);
        Check.Equal("CAM-A,CAM-B", string.Join(",", bands.Select(band => ((WpdLivePaneViewModel)band.DataContext).Alias)));
        Check.True(stage.SwapSidesCommand.CanExecute(null), "The swap is offered while the Agent allows it.");

        await RigMouseDragAsync(window, bands[0], bands[1]);
        await RigMouseUntilAsync(() => client.SwapPresses.Count > 0, "the swap press of the drag");
        await OneSettleAsync();
        await RigMouseWaitAsync(300);

        Check.Equal("2", string.Join(",", client.SwapPresses));
        Check.Equal(0, client.AfPresses.Count);
        await AfPollAsync(client, stage);
        Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(stage)));
        client.AfterSwap = null;
        Console.WriteLine("  wpd-rig-mouse a heading band dragged onto the other sends one swap against the layout on the screen and no AF press");
    }

    // ---- 2. a click on a picture shown turned ----

    // The camera on the left is shown turned by one quarter turn. A click on the shown pixel (100, 50) of its 424 x 640 picture is the pixel
    // (50, 323) of the 640 x 424 JPEG. The place is taken from the picture's own visual (PointToScreen), so it is the same on any screen.
    private static async Task RigMouseClickOnTurnedPictureReachesTheJpegPixelAsync(MainWindow window, WpdCaptureStageViewModel stage, RigAfFake client)
    {
        client.Layout = RigLayoutOf(4, "CAM-A", "CAM-B", leftTurns: 1, turnAllowed: true);
        await AfPollAsync(client, stage);
        window.UpdateLayout();
        var turned = VisualDescendants<Grid>(window)
            .Where(grid => AutomationProperties.GetAutomationId(grid) == "WpdAfPicture" && grid.IsVisible)
            .Single(grid => ((WpdLivePaneViewModel)grid.DataContext).Alias == "CAM-A");
        Check.True(turned.LayoutTransform is RotateTransform { Angle: 90.0 }, "The picture of the camera turned once is drawn turned by 90 degrees.");
        Check.True(turned.Width == 640 && turned.Height == 424, "The turned grid is still the size of the JPEG as it was sent.");

        // The pixel (50, 323) of the JPEG, at its middle, in the grid's own coordinates; on the screen it is the shown pixel (100, 50) of the turned picture.
        var screen = turned.PointToScreen(new Point(50.5, 323.5));
        var deviceUnitsPerPixel = (turned.PointToScreen(new Point(10, 0)) - turned.PointToScreen(new Point(0, 0))).Length / 10;
        Check.True(deviceUnitsPerPixel > 0, "The picture has a size on the screen.");
        var tolerance = (int)Math.Ceiling(1.5 / deviceUnitsPerPixel) + 1;
        if (!RigMouseCanReach(window, screen, out var why))
        {
            RigMouseSkipReason = why;
            Console.WriteLine($"  wpd-rig-mouse SKIP the click on the turned picture: {why}");
            return;
        }

        var hit = window.InputHitTest(window.PointFromScreen(screen)) as DependencyObject;
        Check.True(RigMouseIsInside(hit, turned), "The place of the click is the turned picture and nothing laid over it.");

        var swapsBefore = client.SwapPresses.Count;
        await RigMouseClickAsync(screen);
        await RigMouseUntilAsync(() => client.AfPresses.Count > 0, "the AF press of the click");
        await OneSettleAsync();
        await RigMouseWaitAsync(300);

        Check.Equal(1, client.AfPresses.Count);
        var press = client.AfPresses[0];
        Check.True(press.CameraAlias == "CAM-A" && press.FrameWidth == 640 && press.FrameHeight == 424,
            "The click is sent for its own camera and the JPEG's size.");
        Check.True(Math.Abs(press.X - 50) <= tolerance && Math.Abs(press.Y - 323) <= tolerance,
            $"The click on the shown pixel (100, 50) of the picture turned once reaches the pixel (50, 323) of the JPEG (within {tolerance} for this scale); the press is ({press.X}, {press.Y}).");
        Check.Equal(swapsBefore, client.SwapPresses.Count);
        Console.WriteLine("  wpd-rig-mouse a click on the picture turned once reaches the pixel of the JPEG as it was sent");
    }

    // ---- the mouse ----

    private static Border[] RigMouseBands(Window window) =>
        VisualDescendants<Border>(window)
            .Where(border => AutomationProperties.GetAutomationId(border) == "WpdPaneBand" && border.IsVisible)
            .OrderBy(border => border.PointToScreen(new Point(0, 0)).X)
            .ToArray();

    private static Point RigMouseCenterOf(FrameworkElement element) =>
        element.PointToScreen(new Point(element.ActualWidth / 2, element.ActualHeight / 2));

    // The place is on the virtual screen and the top window there is this one.
    private static bool RigMouseCanReach(Window window, Point screen, out string why)
    {
        var left = RigMouseNative.GetSystemMetrics(RigMouseNative.VirtualScreenLeft);
        var top = RigMouseNative.GetSystemMetrics(RigMouseNative.VirtualScreenTop);
        var width = RigMouseNative.GetSystemMetrics(RigMouseNative.VirtualScreenWidth);
        var height = RigMouseNative.GetSystemMetrics(RigMouseNative.VirtualScreenHeight);
        var x = (int)Math.Round(screen.X);
        var y = (int)Math.Round(screen.Y);
        if (x < left || y < top || x >= left + width || y >= top + height)
        {
            why = $"the place ({x}, {y}) is outside the screen";
            return false;
        }

        var owner = RigMouseNative.GetAncestor(RigMouseNative.WindowFromPoint(new RigMouseNative.Position { X = x, Y = y }), RigMouseNative.RootAncestor);
        if (owner != new WindowInteropHelper(window).Handle)
        {
            why = $"another window is over the place ({x}, {y})";
            return false;
        }

        why = string.Empty;
        return true;
    }

    private static bool RigMouseIsInside(DependencyObject? element, DependencyObject container)
    {
        var current = element;
        while (current is not null)
        {
            if (ReferenceEquals(current, container))
                return true;
            current = current is Visual ? VisualTreeHelper.GetParent(current) : (current as FrameworkContentElement)?.Parent;
        }

        return false;
    }

    private static async Task RigMouseWaitAsync(int milliseconds)
    {
        await Task.Delay(milliseconds);
        await System.Windows.Threading.Dispatcher.Yield();
    }

    private static async Task RigMouseUntilAsync(Func<bool> done, string waitingFor)
    {
        var watch = Stopwatch.StartNew();
        while (!done())
        {
            if (watch.Elapsed > TimeSpan.FromSeconds(5))
                throw new InvalidOperationException($"Waited 5 seconds for {waitingFor}.");
            await Task.Delay(20);
        }
    }

    private static async Task RigMouseMoveAsync(Point screen)
    {
        if (!RigMouseNative.SetCursorPos((int)Math.Round(screen.X), (int)Math.Round(screen.Y)))
            throw new InvalidOperationException($"The cursor could not be moved to {screen}.");
        await RigMouseWaitAsync(80);
    }

    // The press waits until the last press is no longer one that a second press would make a double click with.
    private static async Task RigMousePressAsync()
    {
        var needed = (long)RigMouseNative.GetDoubleClickTime() + 150;
        var passed = RigMouseClock.ElapsedMilliseconds - RigMouseLastDownMs;
        if (passed < needed)
            await Task.Delay((int)(needed - passed));
        RigMouseLastDownMs = RigMouseClock.ElapsedMilliseconds;
        RigMouseNative.mouse_event(RigMouseNative.LeftDown, 0, 0, 0, UIntPtr.Zero);
        await RigMouseWaitAsync(80);
    }

    private static async Task RigMouseReleaseAsync()
    {
        RigMouseNative.mouse_event(RigMouseNative.LeftUp, 0, 0, 0, UIntPtr.Zero);
        await RigMouseWaitAsync(120);
    }

    private static async Task RigMouseClickAsync(Point screen)
    {
        await RigMouseMoveAsync(screen);
        var down = false;
        try
        {
            await RigMousePressAsync();
            down = true;
        }
        finally
        {
            if (down)
                await RigMouseReleaseAsync();
        }
    }

    // The left button is pressed on the middle of one band, the cursor is moved through the middle of the way to the middle of the other band,
    // and the button is let go there. The button is let go whatever happens in between.
    private static async Task RigMouseDragAsync(MainWindow window, Border from, Border to)
    {
        var start = RigMouseCenterOf(from);
        var end = RigMouseCenterOf(to);
        if (!RigMouseCanReach(window, start, out var whyStart) || !RigMouseCanReach(window, end, out var whyEnd))
            throw new InvalidOperationException($"A band cannot be reached by the cursor: {(whyStart.Length > 0 ? whyStart : whyEnd)}.");
        Check.True(RigMouseIsInside(window.InputHitTest(window.PointFromScreen(start)) as DependencyObject, from), "The start of the drag is the grabbed band.");
        Check.True(RigMouseIsInside(window.InputHitTest(window.PointFromScreen(end)) as DependencyObject, to), "The end of the drag is the other band.");

        await RigMouseMoveAsync(start);
        var down = false;
        try
        {
            await RigMousePressAsync();
            down = true;
            await RigMouseMoveAsync(new Point((start.X + end.X) / 2, (start.Y + end.Y) / 2));
            await RigMouseMoveAsync(end);
            await RigMouseWaitAsync(60);
        }
        finally
        {
            if (down)
                await RigMouseReleaseAsync();
        }
    }
}
