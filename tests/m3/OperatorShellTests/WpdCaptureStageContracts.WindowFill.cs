using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The root canvas takes the aspect ratio of the window (#448): a window that is not 16:9 has no band, and what the canvas grows by goes to the
// places that are laid out with * (the stage and the live pictures), not to the right column, the bars or the type. The size is a pure function
// of the room the window gives (RootCanvasSizing), checked without a window; the window checks put the real MainWindow at several shapes and
// resize it. They send nothing to a camera.
internal static partial class WpdCaptureStageContracts
{
    // The pure part: no window, no layout. This is also the entry of `--root-canvas-sizing`.
    public static void RunRootCanvasSizing()
    {
        RootCanvasSizingKeepsSixteenByNine();
        RootCanvasSizingGrowsTheLongAxis();
        RootCanvasSizingRoundsToWholeUnitsAndKeepsTheRatio();
        RootCanvasSizingHoldsOnUnusableAndExtremeInput();
    }

    // The screen gave the window less room than a check asks for. The window checks of this group are then not run (reported by
    // RunUnlessRoomIsShortAsync and the exit code of the entry); the pure checks and the source checks are run in any case.
    internal sealed class WindowRoomUnavailableException(string message) : Exception(message);

    private static async Task WindowFillAllAsync()
    {
        RunRootCanvasSizing();
        await RunUnlessRoomIsShortAsync("window fill (window)", WindowFillWindowAsync);
        WindowFillSources();
    }

    private static void WindowFillRequireSize(Size actual, double width, double height, string named) =>
        Check.True(actual.Width == width && actual.Height == height, $"{named}: expected {width}x{height}, got {actual.Width}x{actual.Height}.");

    // 16:9 is the design size and nothing else, at every scale of it, and the smallest window is one of them.
    private static void RootCanvasSizingKeepsSixteenByNine()
    {
        WindowFillRequireSize(RootCanvasSizing.Design, 1920, 1080, "the design size");
        foreach (var (width, height) in new[] { (1600d, 900d), (1920d, 1080d), (1280d, 720d), (3840d, 2160d), (2560d, 1440d), (800d, 450d) })
            WindowFillRequireSize(RootCanvasSizing.For(width, height), 1920, 1080, $"{width}x{height}");

        // A shape that is 16:9 to within a pixel (1366x768) is within a unit of the design size.
        var near = RootCanvasSizing.For(1366, 768);
        Check.True(near.Height == 1080 && Math.Abs(near.Width - 1920) <= 1, $"1366x768 stays within a unit of the design size, got {near}.");

        // The smallest window of the app is not changed by this.
        WindowFillRequireSize(RootCanvasSizing.For(1280, 720), 1920, 1080, "the smallest window");
    }

    // Wider than 16:9 keeps the height and grows the width by the ratio; narrower keeps the width and grows the height.
    private static void RootCanvasSizingGrowsTheLongAxis()
    {
        WindowFillRequireSize(RootCanvasSizing.For(2000, 900), 2400, 1080, "wide 2000x900");
        WindowFillRequireSize(RootCanvasSizing.For(1440, 720), 2160, 1080, "wide 1440x720 (the smallest height)");
        WindowFillRequireSize(RootCanvasSizing.For(3440, 1440), 2580, 1080, "ultrawide 3440x1440");
        WindowFillRequireSize(RootCanvasSizing.For(1800, 900), 2160, 1080, "wide 1800x900");
        WindowFillRequireSize(RootCanvasSizing.For(1500, 900), 1920, 1152, "tall 1500x900");
        WindowFillRequireSize(RootCanvasSizing.For(1280, 1000), 1920, 1500, "tall 1280x1000");
        WindowFillRequireSize(RootCanvasSizing.For(1280, 820), 1920, 1230, "tall 1280x820");
        WindowFillRequireSize(RootCanvasSizing.For(1000, 1000), 1920, 1920, "square");
        WindowFillRequireSize(RootCanvasSizing.For(1280, 2560), 1920, 3840, "the narrowest the canvas follows (1:2)");
        WindowFillRequireSize(RootCanvasSizing.For(4320, 1080), 4320, 1080, "the widest the canvas follows (4:1)");

        // The length that is not grown never changes, whatever the other one is.
        for (var width = 1280; width <= 3600; width += 37)
            for (var height = 720; height <= 1500; height += 29)
            {
                var size = RootCanvasSizing.For(width, height);
                var aspect = (double)width / height;
                Check.True(aspect >= 1920d / 1080 ? size.Height == 1080 && size.Width >= 1920 : size.Width == 1920 && size.Height >= 1080,
                    $"{width}x{height}: the short axis keeps its design length and the other one only grows, got {size}.");
            }

        // A wider window never gives a narrower canvas, and a taller one never a shorter canvas.
        var before = RootCanvasSizing.For(1280, 720).Width;
        for (var width = 1281; width <= 3000; width++)
        {
            var now = RootCanvasSizing.For(width, 720).Width;
            Check.True(now >= before, $"The canvas width does not shrink as the window gets wider (at {width}).");
            before = now;
        }

        var beforeHeight = RootCanvasSizing.For(1280, 720).Height;
        for (var height = 721; height <= 2400; height++)
        {
            var now = RootCanvasSizing.For(1280, height).Height;
            Check.True(now >= beforeHeight, $"The canvas height does not shrink as the window gets taller (at {height}).");
            beforeHeight = now;
        }
    }

    // The grown length is a whole number of units, half a unit from the exact one at most. Scaled into the window, the canvas then leaves
    // under one unit of itself on the axis it does not fill (half a unit when the grown axis is the one left short; half a unit times the
    // ratio, which is under 16:9 there, when the rounding went up and the other axis is left short). That is under one pixel of the window
    // while the canvas is shown at its design size or smaller; the room behind the canvas has the canvas's own colour (WindowFillSources),
    // so the remainder is never a line of another colour.
    private static void RootCanvasSizingRoundsToWholeUnitsAndKeepsTheRatio()
    {
        // 1637x893 is wider than 16:9: the height stays and the width grows.
        var size = RootCanvasSizing.For(1637, 893);
        Check.Equal(Math.Round(1080d * 1637 / 893, MidpointRounding.AwayFromZero), size.Width);
        Check.Equal(1080d, size.Height);

        // 1537x893 is narrower than 16:9: the width stays and the height grows.
        size = RootCanvasSizing.For(1537, 893);
        Check.Equal(1920d, size.Width);
        Check.Equal(Math.Round(1920d * 893 / 1537, MidpointRounding.AwayFromZero), size.Height);

        for (var width = 1280; width <= 3600; width += 11)
            for (var height = 720; height <= 1500; height += 7)
            {
                var canvas = RootCanvasSizing.For(width, height);
                Check.True(canvas.Width == Math.Floor(canvas.Width) && canvas.Height == Math.Floor(canvas.Height),
                    $"{width}x{height}: the canvas is a whole number of units, got {canvas}.");
                var aspect = (double)width / height;
                if (aspect >= RootCanvasSizing.MinimumAspect && aspect <= RootCanvasSizing.MaximumAspect)
                {
                    // Scaled to the window, the canvas leaves under one unit of itself on the axis it does not fill.
                    var scale = Math.Min(width / canvas.Width, height / canvas.Height);
                    var limit = 0.5 * (16d / 9) + 1e-9;
                    Check.True(width / scale - canvas.Width <= limit && height / scale - canvas.Height <= limit,
                        $"{width}x{height}: scaled into the window the canvas {canvas} leaves a unit or more.");
                    if (scale <= 1)
                        Check.True(width - canvas.Width * scale < 1 && height - canvas.Height * scale < 1,
                            $"{width}x{height}: scaled into the window the canvas {canvas} leaves a pixel or more.");
                }
            }
    }

    // A window that has no size yet, or an absurd one, gives a canvas that is never zero, never NaN and never beyond what the ratio limits allow.
    private static void RootCanvasSizingHoldsOnUnusableAndExtremeInput()
    {
        var unusable = new[]
        {
            (0d, 0d), (0d, 900d), (1600d, 0d), (-1d, 900d), (1600d, -5d), (-1600d, -900d),
            (double.NaN, 900d), (1600d, double.NaN), (double.NaN, double.NaN),
            (double.PositiveInfinity, 900d), (1600d, double.PositiveInfinity), (double.NegativeInfinity, 900d), (double.PositiveInfinity, double.PositiveInfinity),
        };
        foreach (var (width, height) in unusable)
            WindowFillRequireSize(RootCanvasSizing.For(width, height), 1920, 1080, $"unusable {width}x{height}");

        // Beyond the limits the canvas stops following the ratio; the uniform scaling of the window leaves the band there.
        WindowFillRequireSize(RootCanvasSizing.For(10000, 1000), 4320, 1080, "far wider than the limit");
        WindowFillRequireSize(RootCanvasSizing.For(1000, 10000), 1920, 3840, "far taller than the limit");
        WindowFillRequireSize(RootCanvasSizing.For(double.MaxValue, 1e-300), 4320, 1080, "a ratio that overflows");
        WindowFillRequireSize(RootCanvasSizing.For(1e-300, double.MaxValue), 1920, 3840, "a ratio that underflows");
        WindowFillRequireSize(RootCanvasSizing.For(double.Epsilon, double.Epsilon), 1920, 1920, "the smallest positive lengths");
        WindowFillRequireSize(RootCanvasSizing.For(1, 1), 1920, 1920, "one unit square");
    }

    // The window sized so that the room under its frame (the host of the scaled canvas) is exactly the given one: the frame is measured once,
    // from the difference between the window and the host, and the window is set again with it.
    private static async Task WindowFillSetHostSizeAsync(MainWindow window, double width, double height)
    {
        var host = (Grid)window.FindName("CanvasHost");
        var askedWidth = 0d;
        var askedHeight = 0d;
        for (var attempt = 0; attempt < 3; attempt++)
        {
            askedWidth = width + (window.ActualWidth - host.ActualWidth);
            askedHeight = height + (window.ActualHeight - host.ActualHeight);
            window.Width = askedWidth;
            window.Height = askedHeight;
            await System.Windows.Threading.Dispatcher.Yield();
            window.UpdateLayout();
            window.UpdateLayout();
            if (Math.Abs(host.ActualWidth - width) < 0.01 && Math.Abs(host.ActualHeight - height) < 0.01)
                return;
        }

        // Only a window that did not take the size it was asked for (a screen that is too small) is a test that could not be run. A window
        // that took its size while the room under its frame did not is a fault of the layout, and fails as any other check does.
        var sizes = $"the window was asked for {askedWidth}x{askedHeight} and is {window.ActualWidth}x{window.ActualHeight}, " +
            $"and the room is {host.ActualWidth}x{host.ActualHeight}";
        if (Math.Abs(window.ActualWidth - askedWidth) >= 0.01 || Math.Abs(window.ActualHeight - askedHeight) >= 0.01)
            throw new WindowRoomUnavailableException($"The window could not be given {width}x{height} of room: {sizes}.");
        Check.True(false, $"The window took its size, and the room under its frame is not {width}x{height}: {sizes}.");
    }

    // The canvas is the size the function gives for the room, and, scaled into the host, it fills the host: no band on any side.
    private static void WindowFillRequireFilled(MainWindow window, string named)
    {
        var host = (Grid)window.FindName("CanvasHost");
        var canvas = (Grid)window.FindName("RootCanvas");
        var expected = RootCanvasSizing.For(host.ActualWidth, host.ActualHeight);
        Check.True(canvas.Width == expected.Width && canvas.Height == expected.Height,
            $"{named}: the canvas is set to {canvas.Width}x{canvas.Height}, the room {host.ActualWidth}x{host.ActualHeight} gives {expected}.");
        var bounds = canvas.TransformToAncestor(host).TransformBounds(new Rect(0, 0, canvas.Width, canvas.Height));
        Check.True(bounds.Left > -0.01 && bounds.Top > -0.01 && bounds.Right < host.ActualWidth + 0.01 && bounds.Bottom < host.ActualHeight + 0.01,
            $"{named}: the scaled canvas {bounds} is outside the room {host.ActualWidth}x{host.ActualHeight}.");
        Check.True(bounds.Left < 1 && bounds.Top < 1 && host.ActualWidth - bounds.Right < 1 && host.ActualHeight - bounds.Bottom < 1,
            $"{named}: the scaled canvas {bounds} leaves a band in the room {host.ActualWidth}x{host.ActualHeight}.");
    }

    private sealed record WindowFillMeasure(
        double CanvasWidth, double CanvasHeight, double StageWidth, double StageHeight, double PictureCellWidth, double PictureCellHeight, double SideWidth);

    private static WindowFillMeasure WindowFillMeasureOf(MainWindow window, FrameworkElement picture)
    {
        var canvas = (Grid)window.FindName("RootCanvas");
        var stageArea = (Grid)window.FindName("StageDisplayArea");
        // The place of the live picture is the cell of the grid that holds the picture's scaler (the star row and the star column). The scaler
        // itself is only as large as the picture it shows: a picture that the width limits does not grow with the height of its place.
        var scaler = VisualDescendants<Viewbox>(window).Single(viewbox => ReferenceEquals(viewbox.Child, picture));
        var place = (Grid)VisualTreeHelper.GetParent(scaler);
        var row = place.RowDefinitions[Grid.GetRow(scaler)];
        var column = place.ColumnDefinitions[Grid.GetColumn(scaler)];
        Check.True(row.Height.IsStar && column.Width.IsStar, "The live picture sits in the star row and the star column of its grid.");
        var side = (ScrollViewer)window.FindName("WpdCaptureStage_LevelColumn");
        return new WindowFillMeasure(canvas.ActualWidth, canvas.ActualHeight, stageArea.ActualWidth, stageArea.ActualHeight,
            column.ActualWidth, row.ActualHeight, side.ActualWidth);
    }

    private static T AncestorOf<T>(DependencyObject element) where T : DependencyObject
    {
        for (var parent = VisualTreeHelper.GetParent(element); parent is not null; parent = VisualTreeHelper.GetParent(parent))
            if (parent is T match)
                return match;

        throw new InvalidOperationException($"{element.GetType().Name} has no {typeof(T).Name} above it.");
    }

    // The window: at each shape the canvas fills the room; what it grows by is taken by the stage and by the place of the live picture, and
    // by nothing that is fixed (the bars, the right column of the stage, the type); and the picture is still where a click on it is read.
    private static async Task WindowFillWindowAsync()
    {
        var client = new JoinedFake { FrameFor = AfFrames() };
        client.CameraAnswer = AfAnswer("af-area-ready");
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-window-fill-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        await using var rig = await MagnifierShowAsync(stage, root, async () =>
        {
            var ready = State("state-live-ready");
            client.Answer = JoinedAnswer(ready);
            await stage.ApplyStateAsync(ready, new A0CameraStitcher.M3.Foundation.Hardware.WpdV3CompositeFrameResult
            {
                FrameNumber = ready.Composite.FrameNumber,
                PlacementSerial = ready.Placement.Serial,
                Width = JoinedWidth,
                Height = JoinedHeight,
                SeamColumn = 100,
                Jpeg = AfJpeg(JoinedWidth, JoinedHeight),
            });
            await AfPollAsync(client, stage);
        });
        var window = rig.Window;
        var canvas = (Grid)window.FindName("RootCanvas");
        var picture = VisualDescendants<Grid>(window)
            .Single(grid => AutomationProperties.GetAutomationId(grid) == "WpdJoinedPicture" && grid.IsVisible);

        // 16:9: the design size, as it was.
        await WindowFillSetHostSizeAsync(window, 1600, 900);
        WindowFillRequireFilled(window, "16:9");
        Check.True(canvas.Width == 1920 && canvas.Height == 1080 && canvas.ActualWidth == 1920 && canvas.ActualHeight == 1080,
            "A 16:9 window has the canvas of 1920x1080 and nothing else.");
        var rows = canvas.RowDefinitions.Select(row => row.ActualHeight).ToArray();
        Check.True(rows[0] == 40 && rows[1] == 30 && rows[3] == 28, "The title bar, the menu bar and the status bar keep their heights.");
        var baseline = WindowFillMeasureOf(window, picture);
        Check.True(baseline.SideWidth > 0, "The right column of the stage is there to be compared.");

        // #452: at 16:9 the column beside the live picture is 176 wide (it was 226 before the position card moved to the right column), and the
        // cell of the live picture is the rest of the width of its grid.
        var pictureGrid = (Grid)((ScrollViewer)window.FindName("WpdCaptureStage_LevelColumn")).Parent;
        Check.True(Math.Abs(pictureGrid.ColumnDefinitions[1].ActualWidth - 176) <= 0.5,
            $"16:9: the column beside the live picture is 176 wide, got {pictureGrid.ColumnDefinitions[1].ActualWidth}.");
        Check.True(Math.Abs(baseline.PictureCellWidth - (pictureGrid.ActualWidth - 176)) <= 0.5,
            $"16:9: the cell of the live picture is the width of its grid minus 176 ({pictureGrid.ActualWidth - 176}), got {baseline.PictureCellWidth}.");

        // The smallest window is the same canvas.
        await WindowFillSetHostSizeAsync(window, 1280, 720);
        WindowFillRequireFilled(window, "smallest");
        Check.True(canvas.ActualWidth == 1920 && canvas.ActualHeight == 1080, "The smallest window has the design canvas.");

        // Wider than 16:9: the height stays, the width grows, and the stage and the cell of the live picture take all of the growth.
        await WindowFillSetHostSizeAsync(window, 1440, 720);
        WindowFillRequireFilled(window, "wide");
        var wide = WindowFillMeasureOf(window, picture);
        Check.True(wide.CanvasWidth == 2160 && wide.CanvasHeight == 1080, $"wide: the canvas is 2160x1080, got {wide.CanvasWidth}x{wide.CanvasHeight}.");
        var grewBy = wide.CanvasWidth - baseline.CanvasWidth;
        Check.True(Math.Abs(wide.StageWidth - baseline.StageWidth - grewBy) < 1, "wide: the stage takes the whole of the width the canvas grew by.");
        Check.True(Math.Abs(wide.PictureCellWidth - baseline.PictureCellWidth - grewBy) < 1, "wide: the place of the live picture takes the whole of it.");
        Check.True(Math.Abs(wide.SideWidth - baseline.SideWidth) < 0.5, "wide: the right column of the stage keeps its width.");
        Check.True(canvas.RowDefinitions[0].ActualHeight == 40 && canvas.RowDefinitions[3].ActualHeight == 28, "wide: the bars keep their heights.");
        WindowFillRequirePictureStaysTrue(window, picture, "wide");

        // Taller than 16:9: the width stays, the height grows, and the stage and the place of the picture take the height.
        await WindowFillSetHostSizeAsync(window, 1280, 820);
        WindowFillRequireFilled(window, "tall");
        var tall = WindowFillMeasureOf(window, picture);
        Check.True(tall.CanvasWidth == 1920 && tall.CanvasHeight == 1230, $"tall: the canvas is 1920x1230, got {tall.CanvasWidth}x{tall.CanvasHeight}.");
        var grewHigh = tall.CanvasHeight - baseline.CanvasHeight;
        Check.True(Math.Abs(tall.StageHeight - baseline.StageHeight - grewHigh) < 1, "tall: the stage takes the whole of the height the canvas grew by.");
        Check.True(Math.Abs(tall.PictureCellHeight - baseline.PictureCellHeight - grewHigh) < 1, "tall: the place of the live picture takes the whole of it.");
        Check.True(Math.Abs(tall.StageWidth - baseline.StageWidth) < 0.5 && Math.Abs(tall.SideWidth - baseline.SideWidth) < 0.5,
            "tall: the widths are as they were.");
        WindowFillRequirePictureStaysTrue(window, picture, "tall");

        // A size that is changed once more, and one that goes back, is followed: the design canvas comes back exactly.
        await WindowFillSetHostSizeAsync(window, 1500, 900);
        WindowFillRequireFilled(window, "1500x900");
        Check.True(canvas.Width == 1920 && canvas.Height == 1152, "1500x900 gives 1920x1152.");
        await WindowFillSetHostSizeAsync(window, 1600, 900);
        WindowFillRequireFilled(window, "back to 16:9");
        Check.True(canvas.Width == 1920 && canvas.Height == 1080 && WindowFillMeasureOf(window, picture) == baseline,
            "Back at 16:9 the screen is what it was, to the unit.");

        // Maximizing is not driven here: a window placed off screen would jump onto a monitor. The canvas is sized from the room that the host
        // of the scaled canvas has, whatever made it that size, which is what the steps above change.
        Console.WriteLine("  wpd-window-fill the canvas follows the shape of the window");
    }

    // A point of the joined picture is where the picture's own pixels say it is, in the widened or heightened stage: the pixels stay square, the
    // picture is inside the stage, the press at a pixel lands on the picture, and the frames are drawn at their pixels of it.
    private static void WindowFillRequirePictureStaysTrue(MainWindow window, FrameworkElement picture, string named)
    {
        var host = (Grid)window.FindName("CanvasHost");
        var stageArea = (Grid)window.FindName("StageDisplayArea");
        var origin = picture.TranslatePoint(new Point(0, 0), host);
        var corner = picture.TranslatePoint(new Point(JoinedWidth, JoinedHeight), host);
        var scaleX = (corner.X - origin.X) / JoinedWidth;
        var scaleY = (corner.Y - origin.Y) / JoinedHeight;
        Check.True(scaleX > 0 && Math.Abs(scaleX - scaleY) < 1e-6, $"{named}: the pixels of the picture stay square ({scaleX} by {scaleY}).");
        var area = stageArea.TransformToAncestor(host).TransformBounds(new Rect(0, 0, stageArea.ActualWidth, stageArea.ActualHeight));
        Check.True(origin.X >= area.Left - 0.5 && origin.Y >= area.Top - 0.5 && corner.X <= area.Right + 0.5 && corner.Y <= area.Bottom + 0.5,
            $"{named}: the picture is inside the stage.");

        var press = picture.TranslatePoint(new Point(200, 100), host);
        var hit = host.InputHitTest(press) as Visual;
        Check.True(hit is not null && (ReferenceEquals(hit, picture) || hit.IsDescendantOf(picture)), $"{named}: a press at pixel (200, 100) lands on the picture.");
        var back = host.TranslatePoint(press, picture);
        Check.True(Math.Abs(back.X - 200) < 1e-6 && Math.Abs(back.Y - 100) < 1e-6, $"{named}: the press is read as pixel (200, 100) of the picture, got {back}.");

        var frames = VisualDescendants<System.Windows.Shapes.Rectangle>(picture).Where(rectangle => rectangle.IsVisible).ToArray();
        Check.True(frames.Length > 0, $"{named}: the frames of the picture are drawn.");
        foreach (var frame in frames)
        {
            var frameOrigin = frame.TranslatePoint(new Point(0, 0), host);
            var expected = picture.TranslatePoint(new Point(Canvas.GetLeft(frame), Canvas.GetTop(frame)), host);
            Check.True(Math.Abs(frameOrigin.X - expected.X) < 1e-6 && Math.Abs(frameOrigin.Y - expected.Y) < 1e-6,
                $"{named}: a frame is at its own pixels of the picture.");
            var frameCorner = frame.TranslatePoint(new Point(frame.Width, frame.Height), host);
            Check.True(Math.Abs((frameCorner.X - frameOrigin.X) / scaleX - frame.Width) < 1e-6 && Math.Abs((frameCorner.Y - frameOrigin.Y) / scaleY - frame.Height) < 1e-6,
                $"{named}: a frame is as many pixels of the picture as it says.");
        }
    }

    // The sources: the canvas is sized in one place, from the host's size, and nothing else sets it.
    private static void WindowFillSources()
    {
        var markup = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"));
        var code = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml.cs"));
        Check.Equal(1, markup.Split("SizeChanged=\"CanvasHost_SizeChanged\"").Length - 1);
        Check.True(markup.Contains("<Viewbox Stretch=\"Uniform\">", StringComparison.Ordinal), "The canvas is still scaled uniformly.");
        // The room behind the canvas and the canvas have one colour: the half unit that the rounding can leave is not a line of another colour.
        Check.True(markup.Contains("<Grid x:Name=\"CanvasHost\" Background=\"{StaticResource WindowBrush}\"", StringComparison.Ordinal),
            "The room behind the canvas has the canvas's colour.");
        Check.True(markup.Contains("<Grid x:Name=\"RootCanvas\" Width=\"1920\" Height=\"1080\" Background=\"{StaticResource WindowBrush}\"", StringComparison.Ordinal),
            "The canvas has the window's colour.");
        Check.Equal(1, code.Split("RootCanvasSizing.For(").Length - 1);
        Check.Equal(1, code.Split("RootCanvas.Width = ").Length - 1);
        Check.Equal(1, code.Split("RootCanvas.Height = ").Length - 1);
        Check.True(code.Contains("DpiChanged += ", StringComparison.Ordinal), "A change of the display scale sizes the canvas again.");
    }
}
