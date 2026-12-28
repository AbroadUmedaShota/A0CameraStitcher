using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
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
//   3. The first click on the estimate button, while the bubble of the placement is open, is one press of the estimate.
//
// THIS GROUP MOVES THE REAL MOUSE (--wpd-rig-mouse). It needs an interactive desktop, a window that can come to the front, and a hand that
// stays off the mouse while it runs (about ten seconds). The cursor is put back where it was at the end.
//
// A result is one of three, and the program's exit code tells them apart (0 = passed, 1 = failed, 2 = skipped):
//   FAIL  The window is wrong: the line of the layout is not on the screen after the layout was given, or a place to press is outside the
//         window's own outer frame.
//   SKIP  The desktop cannot take the test, and nothing was pressed that it should not have been: another program of this application is
//         running, the cursor cannot be moved, a place inside the window's frame is covered by another window, or, right before a press, the
//         cursor is not where it was put or is not over this window. The group reports its reason through RigMouseSkipReason; it does not
//         pass for what it did not do.
// The left button is never left down: when a skip comes after a press, the button is let go first.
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

        [StructLayout(LayoutKind.Sequential)]
        public struct Frame
        {
            public int Left;
            public int Top;
            public int Right;
            public int Bottom;
        }

        [DllImport("user32.dll")]
        [return: MarshalAs(UnmanagedType.Bool)]
        public static extern bool GetWindowRect(IntPtr window, out Frame frame);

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

    // True from the moment the left button is sent down until the moment it is sent up.
    private static bool RigMouseButtonDown;

    // The cursor was put at a place within this many pixels, and the place the cursor reads is taken as the same place.
    private const int RigMouseCursorTolerance = 3;

    // Thrown where the desktop cannot take the test (not where the product is wrong); the group turns it into a SKIP and its reason.
    private sealed class RigMouseSkipException(string reason) : Exception(reason);

    public static async Task RunRigMouseAsync()
    {
        RigMouseSkipReason = null;
        RigMouseButtonDown = false;
        if (RigMouseOtherApplicationProcess() is { } running)
        {
            RigMouseSkipReason = running;
            Console.WriteLine($"  wpd-rig-mouse SKIP {running}");
            return;
        }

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

            await RigMouseReadyAsync(window);
            await RigMouseRefusedDragSendsNothingAsync(window, stage, client);
            await RigMouseDragSendsOneSwapAsync(window, stage, client);
            await RigMouseClickOnTurnedPictureReachesTheJpegPixelAsync(window, stage, client);
            await RigMouseFirstClickOnTheEstimateWhileTheBubbleIsOpenAsync(window, stage, client);
        }
        catch (RigMouseSkipException skip)
        {
            RigMouseSkipReason = skip.Message;
            Console.WriteLine($"  wpd-rig-mouse SKIP {skip.Message}");
        }
        finally
        {
            // The button is never left down, whatever ended the group.
            if (RigMouseButtonDown)
            {
                RigMouseNative.mouse_event(RigMouseNative.LeftUp, 0, 0, 0, UIntPtr.Zero);
                RigMouseButtonDown = false;
            }

            if (haveOriginal)
                RigMouseNative.SetCursorPos(original.X, original.Y);
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            stage.Close();
            root.Delete(recursive: true);
        }
    }

    // The window is on a screen that takes the cursor and is the active window, or the group is skipped with its reason. The layout has been
    // given to the window by now, so a line of it that is not on the screen is a fault of the window (FAIL), not of the desktop.
    private static async Task RigMouseReadyAsync(MainWindow window)
    {
        window.Activate();
        await RigMouseWaitAsync(200);
        var line = VisualDescendants<TextBlock>(window)
            .FirstOrDefault(text => AutomationProperties.GetAutomationId(text) == "WpdRigLayoutLine" && text.IsVisible);
        Check.True(line is not null, "The line of the layout (WpdRigLayoutLine), the place of the first click, is on the screen once the layout has been given.");

        var target = RigMouseCenterOf(line!);
        RigMouseRequireReach(window, target, "the line of the layout");

        if (!RigMouseNative.SetCursorPos((int)Math.Round(target.X), (int)Math.Round(target.Y)))
            throw new RigMouseSkipException("the cursor cannot be moved by this process");

        await RigMouseWaitAsync(100);
        var seen = Mouse.GetPosition(window);
        var expected = window.PointFromScreen(target);
        if (Math.Abs(seen.X - expected.X) > 2 || Math.Abs(seen.Y - expected.Y) > 2)
            throw new RigMouseSkipException($"the place the window reads for the cursor ({seen}) is not the place it was put at ({expected}); the screen scaling is not read the same");

        // A click on a part that is neither a picture nor a band activates the window and starts nothing.
        if (!window.IsActive)
        {
            await RigMouseClickAsync(window, target);
            await RigMouseWaitAsync(200);
        }

        if (!window.IsActive)
            throw new RigMouseSkipException("the window cannot be made the active window, so its first click would be taken as the one that activates it");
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
        RigMouseRequireReach(window, screen, "the shown pixel (100, 50) of the picture turned once");

        var hit = window.InputHitTest(window.PointFromScreen(screen)) as DependencyObject;
        Check.True(RigMouseIsInside(hit, turned), "The place of the click is the turned picture and nothing laid over it.");

        var swapsBefore = client.SwapPresses.Count;
        await RigMouseClickAsync(window, screen);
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

    // ---- 3. the first click on a button of the position card while the bubble of the placement is open ----

    // The bubble of the placement is a popup that closes when something outside it is pressed. This step opens it, in the joined view, and
    // clicks the estimate button once with the real mouse: the one click must reach the Agent as exactly one press of the estimate. Whether a
    // click outside a popup that closes by itself is also taken by the button under it is a property of the operating system's message and of
    // the popup, and is not read from the code; a result of two or zero presses is the finding, not a fault of this step.
    private static async Task RigMouseFirstClickOnTheEstimateWhileTheBubbleIsOpenAsync(MainWindow window, WpdCaptureStageViewModel stage, RigAfFake client)
    {
        client.Layout = RigLayoutOf(5, "CAM-A", "CAM-B", turnAllowed: true);
        stage.SelectedViewMode = WpdCompositeViewMode.Joined;
        var ready = State("state-live-ready");
        await stage.ApplyStateAsync(ready, RightColumnFrame(ready));
        window.UpdateLayout();

        var popup = (Popup)window.FindName("WpdCaptureStage_RigLayoutPopup");
        var autoAdjust = (Button)window.FindName("WpdCaptureStage_AutoAdjust");
        Check.True(autoAdjust.IsVisible && autoAdjust.IsEnabled, "The estimate button is shown and can be pressed in the joined view.");

        // The button must be where the click lands (not scrolled out of its area, not under another part); the desktop's own limits are a skip.
        var target = RigMouseCenterOf(autoAdjust);
        if (!RigMouseIsInside(window.InputHitTest(window.PointFromScreen(target)) as DependencyObject, autoAdjust))
            throw new RigMouseSkipException("the estimate button is not fully shown in this window, so its middle is not the place that a click on it would reach");
        RigMouseRequireReach(window, target, "the estimate button");

        stage.IsRigLayoutPanelOpen = true;
        await RigMouseWaitAsync(200);
        Check.True(popup.IsOpen, "The bubble of the placement is open before the click.");
        var before = client.Calls.Count(call => call.Press == WpdV3Press.AutoAdjust);

        await RigMouseClickAsync(window, target);
        await RigMouseUntilAsync(() => client.Calls.Count(call => call.Press == WpdV3Press.AutoAdjust) > before,
            "the one press of the estimate from the first click while the bubble is open");
        await OneSettleAsync();
        await RigMouseWaitAsync(300);

        Check.Equal(before + 1, client.Calls.Count(call => call.Press == WpdV3Press.AutoAdjust));
        Check.False(stage.IsRigLayoutPanelOpen, "The click outside the bubble closed it.");
        Console.WriteLine("  wpd-rig-mouse the first click on the estimate button while the bubble of the placement is open sends one press");
    }

    // ---- the mouse ----

    private static Border[] RigMouseBands(Window window) =>
        VisualDescendants<Border>(window)
            .Where(border => AutomationProperties.GetAutomationId(border) == "WpdPaneBand" && border.IsVisible)
            .OrderBy(border => border.PointToScreen(new Point(0, 0)).X)
            .ToArray();

    private static Point RigMouseCenterOf(FrameworkElement element) =>
        element.PointToScreen(new Point(element.ActualWidth / 2, element.ActualHeight / 2));

    // The place to press is inside the window's own outer frame (a place outside it is a fault of the window: FAIL), on the virtual screen
    // and under this window and no other (what the desktop gives is a SKIP, with its reason).
    private static void RigMouseRequireReach(Window window, Point screen, string what)
    {
        var handle = new WindowInteropHelper(window).Handle;
        var outer = default(RigMouseNative.Frame);
        Check.True(handle != IntPtr.Zero && RigMouseNative.GetWindowRect(handle, out outer), "The outer frame of the window can be read.");
        var x = (int)Math.Round(screen.X);
        var y = (int)Math.Round(screen.Y);
        Check.True(x >= outer.Left && x < outer.Right && y >= outer.Top && y < outer.Bottom,
            $"The place to press for {what} ({x}, {y}) is inside the window's own frame ({outer.Left}, {outer.Top}) to ({outer.Right}, {outer.Bottom}).");

        var left = RigMouseNative.GetSystemMetrics(RigMouseNative.VirtualScreenLeft);
        var top = RigMouseNative.GetSystemMetrics(RigMouseNative.VirtualScreenTop);
        var width = RigMouseNative.GetSystemMetrics(RigMouseNative.VirtualScreenWidth);
        var height = RigMouseNative.GetSystemMetrics(RigMouseNative.VirtualScreenHeight);
        if (x < left || y < top || x >= left + width || y >= top + height)
            throw new RigMouseSkipException($"the place ({x}, {y}) of {what} is outside the screen, so the cursor cannot be put there");

        if (!RigMouseIsTopWindowAt(window, x, y))
            throw new RigMouseSkipException($"another window is over the place ({x}, {y}) of {what}, which is inside the window's own frame");
    }

    private static bool RigMouseIsTopWindowAt(Window window, int x, int y)
    {
        var owner = RigMouseNative.GetAncestor(RigMouseNative.WindowFromPoint(new RigMouseNative.Position { X = x, Y = y }), RigMouseNative.RootAncestor);
        return owner != IntPtr.Zero && owner == new WindowInteropHelper(window).Handle;
    }

    // The cursor is read as it is now: it is where it was put (a hand that touches the mouse moves it) and the top window under it is this one.
    private static void RigMouseRequireCursorOnWindow(Window window, Point expected, string when)
    {
        if (!RigMouseNative.GetCursorPos(out var cursor))
            throw new RigMouseSkipException($"the place of the cursor cannot be read {when}");

        var ex = (int)Math.Round(expected.X);
        var ey = (int)Math.Round(expected.Y);
        if (Math.Abs(cursor.X - ex) > RigMouseCursorTolerance || Math.Abs(cursor.Y - ey) > RigMouseCursorTolerance)
            throw new RigMouseSkipException($"the cursor is at ({cursor.X}, {cursor.Y}) and not at ({ex}, {ey}) where it was put {when}; something else moved it");

        if (!RigMouseIsTopWindowAt(window, cursor.X, cursor.Y))
            throw new RigMouseSkipException($"the top window under the cursor ({cursor.X}, {cursor.Y}) is not the window under test {when}");
    }

    // Another program of this application (the operator app, the camera agent, the development preview) must not be running while the real
    // mouse is used: a press that went to it would be a press on a program that may hold a camera. This program itself is left out.
    private static string? RigMouseOtherApplicationProcess()
    {
        Process[] all;
        try
        {
            all = Process.GetProcesses();
        }
        catch (Exception error) when (error is InvalidOperationException or System.ComponentModel.Win32Exception)
        {
            return "the running programs cannot be listed, so the real mouse is not used";
        }

        var own = Environment.ProcessId;
        string? found = null;
        foreach (var process in all)
        {
            try
            {
                if (process.Id != own && process.ProcessName.StartsWith("A0CameraStitcher", StringComparison.OrdinalIgnoreCase))
                    found ??= "another program of this application is running, so the real mouse is not used (close it and run the group again)";
            }
            catch (Exception error) when (error is InvalidOperationException or System.ComponentModel.Win32Exception)
            {
                // The program ended while it was read: it is not running.
            }
            finally
            {
                process.Dispose();
            }
        }

        return found;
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
            throw new RigMouseSkipException($"the cursor cannot be moved to {screen}");
        await RigMouseWaitAsync(80);
    }

    // The press waits until the last press is no longer one that a second press would make a double click with. Right before the button is
    // sent down (and not before the wait), the cursor is read once more: it must be at `at` and the top window under it must be the window
    // under test, or nothing is pressed and the group is skipped.
    private static async Task RigMousePressAsync(Window window, Point at)
    {
        var needed = (long)RigMouseNative.GetDoubleClickTime() + 150;
        var passed = RigMouseClock.ElapsedMilliseconds - RigMouseLastDownMs;
        if (passed < needed)
            await Task.Delay((int)(needed - passed));
        RigMouseRequireCursorOnWindow(window, at, "right before the press");
        RigMouseLastDownMs = RigMouseClock.ElapsedMilliseconds;
        RigMouseButtonDown = true;
        RigMouseNative.mouse_event(RigMouseNative.LeftDown, 0, 0, 0, UIntPtr.Zero);
        await RigMouseWaitAsync(80);
    }

    private static async Task RigMouseReleaseAsync()
    {
        RigMouseNative.mouse_event(RigMouseNative.LeftUp, 0, 0, 0, UIntPtr.Zero);
        RigMouseButtonDown = false;
        await RigMouseWaitAsync(120);
    }

    private static async Task RigMouseClickAsync(Window window, Point screen)
    {
        await RigMouseMoveAsync(screen);
        try
        {
            await RigMousePressAsync(window, screen);
        }
        finally
        {
            if (RigMouseButtonDown)
                await RigMouseReleaseAsync();
        }
    }

    // The left button is pressed on the middle of one band, the cursor is moved through the middle of the way to the middle of the other band,
    // and the button is let go there. The button is let go whatever happens in between, a skip because the cursor left the window included:
    // after each move of the drag the cursor is read, and one that is not where it was put or is no longer over the window ends the drag.
    private static async Task RigMouseDragAsync(MainWindow window, Border from, Border to)
    {
        var start = RigMouseCenterOf(from);
        var end = RigMouseCenterOf(to);
        RigMouseRequireReach(window, start, "the grabbed band");
        RigMouseRequireReach(window, end, "the other band");
        Check.True(RigMouseIsInside(window.InputHitTest(window.PointFromScreen(start)) as DependencyObject, from), "The start of the drag is the grabbed band.");
        Check.True(RigMouseIsInside(window.InputHitTest(window.PointFromScreen(end)) as DependencyObject, to), "The end of the drag is the other band.");

        await RigMouseMoveAsync(start);
        try
        {
            await RigMousePressAsync(window, start);
            var middle = new Point((start.X + end.X) / 2, (start.Y + end.Y) / 2);
            await RigMouseMoveAsync(middle);
            RigMouseRequireCursorOnWindow(window, middle, "in the middle of the drag");
            await RigMouseMoveAsync(end);
            RigMouseRequireCursorOnWindow(window, end, "at the end of the drag");
            await RigMouseWaitAsync(60);
        }
        finally
        {
            if (RigMouseButtonDown)
                await RigMouseReleaseAsync();
        }
    }
}
