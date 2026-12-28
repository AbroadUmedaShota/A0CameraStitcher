using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Automation.Peers;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Controls;
using A0CameraStitcher.M3.OperatorShell.ViewModels;
using Rectangle = System.Windows.Shapes.Rectangle;

// The callout that follows the mouse over the live pictures and shows the part under the cursor at four times the pixels of the picture.
// The geometry is checked as pure functions; the window checks drive the callout through its entry point with a chosen point (a synthetic
// mouse event takes its position from the real cursor, which is nowhere near a window placed off screen), and send nothing to a camera.
internal static partial class WpdCaptureStageContracts
{
    private static async Task MagnifierAllAsync()
    {
        MagnifierSourceRectStaysInsideThePicture();
        MagnifierSourceRectOfAPictureSmallerThanTheSide();
        MagnifierUnitsPerPixel();
        MagnifierPositionStaysInTheAreaAndOffTheCursor();
        await MagnifierJoinedWindowAsync();
        await MagnifierPerCameraWindowAsync();
        await MagnifierPlainPictureWindowAsync();
        await MagnifierTurnedPictureAsync();
        MagnifierSources();
    }

    private static bool MagnifierNear(double expected, double actual) => Math.Abs(expected - actual) < 1e-6;

    // For sizes that the layout gives: a hundredth of a unit is the layout's own rounding.
    private static bool MagnifierClose(double expected, double actual) => Math.Abs(expected - actual) < 0.01;

    private static void MagnifierRequireRect(Rect actual, double left, double top, double width, double height, string named) =>
        Check.True(!actual.IsEmpty && MagnifierNear(left, actual.X) && MagnifierNear(top, actual.Y) &&
                   MagnifierNear(width, actual.Width) && MagnifierNear(height, actual.Height),
            $"{named}: expected ({left}, {top}, {width}, {height}), got {actual}.");

    // The shown part is a square of the given side centred on the cursor, moved inwards at the edges so that nothing outside the picture is seen.
    private static void MagnifierSourceRectStaysInsideThePicture()
    {
        var content = new Size(640, 424);
        const double side = 59;
        MagnifierRequireRect(WpdPictureMagnifier.SourceRect(content, new Point(320, 212), side), 290.5, 182.5, side, side, "centre");
        MagnifierRequireRect(WpdPictureMagnifier.SourceRect(content, new Point(0, 0), side), 0, 0, side, side, "top left corner");
        MagnifierRequireRect(WpdPictureMagnifier.SourceRect(content, new Point(640, 0), side), 581, 0, side, side, "top right corner");
        MagnifierRequireRect(WpdPictureMagnifier.SourceRect(content, new Point(0, 424), side), 0, 365, side, side, "bottom left corner");
        MagnifierRequireRect(WpdPictureMagnifier.SourceRect(content, new Point(640, 424), side), 581, 365, side, side, "bottom right corner");
        MagnifierRequireRect(WpdPictureMagnifier.SourceRect(content, new Point(10, 212), side), 0, 182.5, side, side, "left edge");
        MagnifierRequireRect(WpdPictureMagnifier.SourceRect(content, new Point(320, 420), side), 290.5, 365, side, side, "bottom edge");

        // Every cursor of the picture, and a few outside it, gives a rectangle that is inside the picture and of the same size.
        for (var x = -20; x <= 660; x += 20)
        {
            for (var y = -20; y <= 444; y += 20)
            {
                var rect = WpdPictureMagnifier.SourceRect(content, new Point(x, y), side);
                Check.True(!rect.IsEmpty && rect.Left >= 0 && rect.Top >= 0 && rect.Right <= content.Width + 1e-9 && rect.Bottom <= content.Height + 1e-9,
                    $"The shown part stays inside the picture at ({x}, {y}).");
                Check.True(MagnifierNear(side, rect.Width) && MagnifierNear(side, rect.Height), $"The shown part keeps its size at ({x}, {y}).");
            }
        }

        // The size is the callout over the zoom, so the callout shows exactly Zoom times the pixels.
        Check.True(MagnifierNear(4.0, WpdPictureMagnifier.Zoom), "The zoom is four times the pixels of the picture.");
        Check.True(MagnifierNear(236.0 / WpdPictureMagnifier.Zoom, 59), "A callout of 236 shows about 59 pixels.");
    }

    // A picture smaller than the side is shown whole; a measure that is not a number gives nothing.
    private static void MagnifierSourceRectOfAPictureSmallerThanTheSide()
    {
        MagnifierRequireRect(WpdPictureMagnifier.SourceRect(new Size(40, 30), new Point(10, 10), 59), 0, 0, 40, 30, "small picture");
        MagnifierRequireRect(WpdPictureMagnifier.SourceRect(new Size(40, 300), new Point(20, 150), 59), 0, 120.5, 40, 59, "narrow picture");
        Check.True(WpdPictureMagnifier.SourceRect(new Size(0, 30), new Point(0, 0), 59).IsEmpty, "A picture without width shows nothing.");
        Check.True(WpdPictureMagnifier.SourceRect(new Size(640, 0), new Point(0, 0), 59).IsEmpty, "A picture without height shows nothing.");
        Check.True(WpdPictureMagnifier.SourceRect(new Size(640, 424), new Point(0, 0), 0).IsEmpty, "A side of zero shows nothing.");
        Check.True(WpdPictureMagnifier.SourceRect(new Size(640, 424), new Point(double.NaN, 0), 59).IsEmpty, "A cursor that is not a number shows nothing.");
        Check.True(WpdPictureMagnifier.SourceRect(new Size(double.PositiveInfinity, 424), new Point(0, 0), 59).IsEmpty, "An unbounded picture shows nothing.");
    }

    private static void MagnifierUnitsPerPixel()
    {
        var bitmap = BitmapSource.Create(640, 424, 96, 96, PixelFormats.Gray8, null, new byte[640 * 424], 640);
        Check.True(MagnifierNear(1.0, WpdPictureMagnifier.UnitsPerPixel(new Size(640, 424), bitmap)), "A grid sized in pixels takes one unit a pixel.");
        Check.True(MagnifierNear(2.0, WpdPictureMagnifier.UnitsPerPixel(new Size(1280, 848), bitmap)), "A picture shown at twice its size takes two units a pixel.");
        Check.True(MagnifierNear(0.5, WpdPictureMagnifier.UnitsPerPixel(new Size(320, 212), bitmap)), "A picture shown at half its size takes half a unit a pixel.");

        var drawing = new DrawingImage(new GeometryDrawing(Brushes.White, null, new RectangleGeometry(new Rect(0, 0, 4, 3))));
        drawing.Freeze();
        Check.True(MagnifierNear(1.0, WpdPictureMagnifier.UnitsPerPixel(new Size(1280, 848), drawing)), "A source without a pixel size keeps the element's units.");
        Check.True(MagnifierNear(1.0, WpdPictureMagnifier.UnitsPerPixel(new Size(1280, 848), null)), "No source keeps the element's units.");
        Check.True(MagnifierNear(1.0, WpdPictureMagnifier.UnitsPerPixel(new Size(0, 0), bitmap)), "A picture with no shown width keeps the element's units.");
    }

    // The callout is put beside the cursor and on the other side at an edge; it is never outside the area and never on the cursor.
    private static void MagnifierPositionStaysInTheAreaAndOffTheCursor()
    {
        var area = new Size(1000, 800);
        const double side = 236;
        const double gap = 24;
        void Require(Point cursor, double left, double top, string named)
        {
            var position = WpdPictureMagnifier.CalloutPosition(cursor, area, side, gap);
            Check.True(MagnifierNear(left, position.X) && MagnifierNear(top, position.Y),
                $"{named}: expected ({left}, {top}), got {position}.");
        }

        Require(new Point(100, 100), 124, 124, "beside the cursor");
        Require(new Point(900, 100), 640, 124, "right edge goes to the left side");
        Require(new Point(100, 700), 124, 440, "bottom edge goes above");
        Require(new Point(900, 700), 640, 440, "bottom right corner goes up and to the left");
        Require(new Point(10, 790), 34, 530, "bottom left corner goes above");

        for (var x = 0; x <= 1000; x += 25)
        {
            for (var y = 0; y <= 800; y += 25)
            {
                var cursor = new Point(x, y);
                var position = WpdPictureMagnifier.CalloutPosition(cursor, area, side, gap);
                var callout = new Rect(position.X, position.Y, side, side);
                Check.True(position.X >= 0 && position.Y >= 0 && callout.Right <= area.Width + 1e-9 && callout.Bottom <= area.Height + 1e-9,
                    $"The callout stays inside the area at ({x}, {y}).");
                Check.False(callout.Contains(cursor), $"The callout does not cover the cursor at ({x}, {y}).");
            }
        }

        // An area smaller than the callout puts it at the origin instead of outside.
        var tiny = WpdPictureMagnifier.CalloutPosition(new Point(100, 100), new Size(200, 150), side, gap);
        Check.True(tiny.X == 0 && tiny.Y == 0, "An area smaller than the callout puts it at the origin.");
    }

    // The picture and what the window draws for it, the way the window tests of the AF area set them up.
    private sealed class MagnifierRig : IAsyncDisposable
    {
        public required WpdCaptureStageViewModel Stage { get; init; }
        public required MainWindow Window { get; init; }
        public required DirectoryInfo Root { get; init; }
        public Border Callout => (Border)Window.FindName(WpdPictureMagnifier.CalloutName);
        public Rectangle Surface => (Rectangle)Callout.Child;
        public Canvas Layer => (Canvas)Callout.Parent;

        public async ValueTask DisposeAsync()
        {
            Window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            Stage.Close();
            Root.Delete(recursive: true);
        }
    }

    private static MainWindow MagnifierWindow(string root, WpdCaptureStageViewModel stage) => new(root, stage)
    {
        Left = -10000,
        Top = -10000,
        ShowActivated = false,
        ShowInTaskbar = false,
    };

    // keepMouseAway: nothing of the window takes the mouse while it is set up. The dispatcher runs during the set-up, and a real mouse
    // event that reached a picture then would show the callout before the test points at anything. The window takes the mouse again when
    // the set-up has ended; the checks of the callout that follow are made without the dispatcher running in between.
    private static async Task<MagnifierRig> MagnifierShowAsync(WpdCaptureStageViewModel stage, DirectoryInfo root, Func<Task> arrange,
        bool keepMouseAway = false)
    {
        var window = MagnifierWindow(root.FullName, stage);
        if (keepMouseAway)
            window.IsHitTestVisible = false;
        window.Show();
        await System.Windows.Threading.Dispatcher.Yield();
        var shell = (OperatorShellViewModel)window.DataContext;
        shell.IsPhysicalShutterAckAccepted = true;
        shell.IsExclusiveUseAckAccepted = true;
        shell.AcceptSafetyCommand.Execute(null);
        stage.SetScreenAllowsActions(true);
        await arrange();
        window.UpdateLayout();
        if (keepMouseAway)
            window.IsHitTestVisible = true;
        return new MagnifierRig { Stage = stage, Window = window, Root = root };
    }

    private static Image MagnifierImageOf(FrameworkElement picture) =>
        picture as Image ?? VisualDescendants<Image>(picture).Single();

    private static Point MagnifierCursorInLayer(MagnifierRig rig, FrameworkElement picture, Point point) =>
        picture.TranslatePoint(point, rig.Layer);

    private static Rect MagnifierCalloutBounds(MagnifierRig rig) =>
        new(Canvas.GetLeft(rig.Callout), Canvas.GetTop(rig.Callout), rig.Callout.Width, rig.Callout.Height);

    private static MouseButtonEventArgs MagnifierPress(UIElement source)
    {
        var press = new MouseButtonEventArgs(Mouse.PrimaryDevice, Environment.TickCount, MouseButton.Left)
        {
            RoutedEvent = UIElement.MouseLeftButtonDownEvent,
            Source = source,
        };
        typeof(MouseButtonEventArgs).GetProperty(nameof(MouseButtonEventArgs.ClickCount))!.GetSetMethod(nonPublic: true)!.Invoke(press, [1]);
        return press;
    }

    // What the callout has to be before anyone points at a picture, and the parts that never change: it takes no click, says nothing to a
    // screen reader, holds no text, and sits on a layer that takes no click either.
    private static void MagnifierRequireQuietCallout(MagnifierRig rig)
    {
        var callout = rig.Callout;
        Check.True(callout is not null, "The window holds the callout.");
        Check.True(callout!.Child is Rectangle, "The callout holds one rectangle to draw the picture on.");
        Check.False(callout.IsHitTestVisible || rig.Surface.IsHitTestVisible || rig.Layer.IsHitTestVisible, "The callout and its layer take no click.");
        Check.True(UIElementAutomationPeer.CreatePeerForElement(callout) is null && UIElementAutomationPeer.CreatePeerForElement(rig.Surface) is null &&
                   UIElementAutomationPeer.CreatePeerForElement(rig.Layer) is null, "The callout has no part in the tree a screen reader reads.");
        Check.True(string.IsNullOrEmpty(AutomationProperties.GetName(callout)) && string.IsNullOrEmpty(AutomationProperties.GetHelpText(callout)) &&
                   callout.ToolTip is null, "The callout carries no name, help text or tooltip.");
        Check.False(VisualDescendants<TextBlock>(callout).Any() || VisualDescendants<Image>(callout).Any(), "The callout holds only the drawn picture: no text, no image element.");
        Check.Equal(236.0, callout.Width);
        Check.Equal(236.0, callout.Height);
    }

    // The callout for the picture of one grid or element: it shows, follows the cursor, magnifies by four, stays on the picture's own pixels and
    // goes away when the cursor leaves, the picture is gone or the picture is hidden.
    private static void MagnifierRequireShowsAndGoes(
        MagnifierRig rig, FrameworkElement picture, Point inside, string named)
    {
        var image = MagnifierImageOf(picture);
        var callout = rig.Callout;
        Check.True(WpdPictureMagnifier.GetIsEnabled(picture), $"{named}: the picture carries the callout.");
        // What the mouse is over and where the window is are said with a failure, so that a callout shown by a real mouse event can be told
        // from one that the part itself showed.
        var window = rig.Window;
        Check.True(callout.Visibility == Visibility.Collapsed,
            $"{named}: nothing is shown before the cursor comes (the mouse is over {Mouse.DirectlyOver?.GetType().Name ?? "nothing"} of this " +
            $"process; the window is at {window.Left},{window.Top}, {window.ActualWidth}x{window.ActualHeight}, {window.WindowState}).");

        Check.True(WpdPictureMagnifier.Update(picture, inside), $"{named}: a cursor on the picture shows the callout.");
        rig.Window.UpdateLayout();
        Check.True(callout.Visibility == Visibility.Visible, $"{named}: the callout is shown.");

        // It draws the picture's own element, so a new frame is followed without a new call, and it holds nothing but that picture.
        Check.True(rig.Surface.Fill is VisualBrush { ViewboxUnits: BrushMappingMode.Absolute } brush && ReferenceEquals(brush.Visual, image),
            $"{named}: the callout is painted from the picture's own element.");
        var shownBrush = (VisualBrush)rig.Surface.Fill;
        var unitsPerPixel = WpdPictureMagnifier.UnitsPerPixel(image.RenderSize, image.Source);
        Check.True(MagnifierNear(shownBrush.Viewbox.Width, shownBrush.Viewbox.Height), $"{named}: the shown part is a square.");
        Check.True(MagnifierClose(rig.Surface.ActualWidth / WpdPictureMagnifier.Zoom * unitsPerPixel, shownBrush.Viewbox.Width),
            $"{named}: the shown part is a quarter of the callout, in the pixels of the picture.");
        Check.True(MagnifierClose(rig.Surface.ActualWidth, rig.Surface.ActualHeight) && MagnifierClose(234, rig.Surface.ActualWidth),
            $"{named}: the picture is drawn on the callout inside its border.");

        // The shown part is centred on the cursor (in the picture's own units) when it is clear of the edges.
        var offset = VisualTreeHelper.GetOffset(image);
        var inImage = ReferenceEquals(picture, image) ? inside : picture.TranslatePoint(inside, image);
        Check.True(MagnifierNear(inImage.X + offset.X, shownBrush.Viewbox.X + shownBrush.Viewbox.Width / 2) &&
                   MagnifierNear(inImage.Y + offset.Y, shownBrush.Viewbox.Y + shownBrush.Viewbox.Height / 2),
            $"{named}: the cursor is at the middle of the shown part.");

        // It sits beside the cursor, inside the layer, and does not cover the cursor.
        var cursor = MagnifierCursorInLayer(rig, picture, inside);
        var bounds = MagnifierCalloutBounds(rig);
        Check.False(bounds.Contains(cursor), $"{named}: the callout does not cover the cursor.");
        Check.True(bounds.Left >= -1e-9 && bounds.Top >= -1e-9 && bounds.Right <= rig.Layer.ActualWidth + 1e-9 && bounds.Bottom <= rig.Layer.ActualHeight + 1e-9,
            $"{named}: the callout is inside the layer.");
        var expected = WpdPictureMagnifier.CalloutPosition(cursor, new Size(rig.Layer.ActualWidth, rig.Layer.ActualHeight), 236, WpdPictureMagnifier.CursorGap);
        Check.True(MagnifierNear(expected.X, bounds.X) && MagnifierNear(expected.Y, bounds.Y), $"{named}: the callout is placed like the loupe.");

        // It follows the mouse.
        var before = shownBrush.Viewbox;
        var moved = new Point(inside.X + 10, inside.Y + 6);
        Check.True(WpdPictureMagnifier.Update(picture, moved), $"{named}: a second cursor position keeps it shown.");
        Check.True(MagnifierNear(before.X + (ReferenceEquals(picture, image) ? 10 : picture.TranslatePoint(moved, image).X - inImage.X), shownBrush.Viewbox.X) &&
                   MagnifierNear(before.Y + (ReferenceEquals(picture, image) ? 6 : picture.TranslatePoint(moved, image).Y - inImage.Y), shownBrush.Viewbox.Y),
            $"{named}: the shown part moves with the cursor.");
        var movedCursor = MagnifierCursorInLayer(rig, picture, moved);
        var movedBounds = MagnifierCalloutBounds(rig);
        var movedExpected = WpdPictureMagnifier.CalloutPosition(movedCursor, new Size(rig.Layer.ActualWidth, rig.Layer.ActualHeight), 236, WpdPictureMagnifier.CursorGap);
        Check.True(MagnifierNear(movedExpected.X, movedBounds.X) && MagnifierNear(movedExpected.Y, movedBounds.Y) && !movedBounds.Contains(movedCursor),
            $"{named}: the callout moves with the cursor and stays off it.");
        Check.True(ReferenceEquals(rig.Surface.Fill, shownBrush), $"{named}: the same brush goes on reading the same picture.");

        // The picture's own corners: the shown part stays on the picture and is of the same size.
        foreach (var corner in new[] { new Point(0, 0), new Point(image.RenderSize.Width, 0), new Point(0, image.RenderSize.Height), new Point(image.RenderSize.Width, image.RenderSize.Height) })
        {
            var cornerInPicture = ReferenceEquals(picture, image) ? corner : image.TranslatePoint(corner, picture);
            Check.True(WpdPictureMagnifier.Update(picture, cornerInPicture), $"{named}: a corner of the picture shows the callout.");
            var part = ((VisualBrush)rig.Surface.Fill).Viewbox;
            Check.True(part.Left >= offset.X - 1e-9 && part.Top >= offset.Y - 1e-9 &&
                       part.Right <= offset.X + image.RenderSize.Width + 1e-9 && part.Bottom <= offset.Y + image.RenderSize.Height + 1e-9 &&
                       MagnifierNear(shownBrush.Viewbox.Width, part.Width),
                $"{named}: at a corner the shown part stays on the picture.");
        }

        // A cursor outside the picture shows nothing.
        Check.False(WpdPictureMagnifier.Update(picture, new Point(-5, 10)), $"{named}: a cursor left of the picture shows nothing.");
        Check.True(callout.Visibility == Visibility.Collapsed && rig.Surface.Fill is null, $"{named}: the callout is gone and holds no brush.");

        // The mouse leaving the picture.
        Check.True(WpdPictureMagnifier.Update(picture, inside), $"{named}: it is shown again.");
        picture.RaiseEvent(new MouseEventArgs(Mouse.PrimaryDevice, Environment.TickCount) { RoutedEvent = UIElement.MouseLeaveEvent, Source = picture });
        Check.True(callout.Visibility == Visibility.Collapsed, $"{named}: the mouse leaving the picture hides the callout.");

        // The picture being replaced keeps it; the picture going leaves nothing to show.
        Check.True(WpdPictureMagnifier.Update(picture, inside), $"{named}: it is shown again for the frames.");
        var replacement = new DrawingImage(new GeometryDrawing(Brushes.Black, null, new RectangleGeometry(new Rect(0, 0, 4, 3))));
        replacement.Freeze();
        var sourceBefore = image.Source;
        image.Source = replacement;
        Check.True(callout.Visibility == Visibility.Visible && rig.Surface.Fill is VisualBrush { Visual: var followed } && ReferenceEquals(followed, image),
            $"{named}: a new picture is followed.");
        image.Source = null!;
        Check.True(callout.Visibility == Visibility.Collapsed, $"{named}: no picture hides the callout.");
        Check.False(WpdPictureMagnifier.Update(picture, inside), $"{named}: no picture shows nothing.");
        image.Source = sourceBefore;
    }

    // With the callout over part of the picture, the picture still takes the press of the left button where the callout is, and the press
    // reaches the handler that moves the AF frame.
    private static void MagnifierRequireTakesNoClick(MagnifierRig rig, FrameworkElement picture, Point inside, string named)
    {
        Check.True(WpdPictureMagnifier.Update(picture, inside), $"{named}: the callout is shown.");
        rig.Window.UpdateLayout();
        var root = (Grid)rig.Window.FindName("RootCanvas");
        var bounds = MagnifierCalloutBounds(rig);
        var centre = new Point(bounds.Left + bounds.Width / 2, bounds.Top + bounds.Height / 2);
        var inPicture = rig.Layer.TranslatePoint(centre, picture);
        Check.True(inPicture.X > 0 && inPicture.Y > 0 && inPicture.X < picture.ActualWidth && inPicture.Y < picture.ActualHeight,
            $"{named}: the middle of the callout is over the picture.");

        // The hit test of the mouse (InputHitTest) is the one that leaves out what takes no click; VisualTreeHelper.HitTest does not.
        var hit = root.InputHitTest(rig.Layer.TranslatePoint(centre, root)) as Visual;
        Check.True(hit is Visual target && !ReferenceEquals(target, rig.Callout) && !target.IsDescendantOf(rig.Callout) &&
                   (ReferenceEquals(target, picture) || target.IsDescendantOf(picture)),
            $"{named}: a click at the callout lands on the picture under it.");

        var press = MagnifierPress(picture);
        picture.RaiseEvent(press);
        Check.True(press.Handled, $"{named}: the press of the left button is taken by the picture's own handler while the callout is shown.");
        Check.True(rig.Callout.Visibility == Visibility.Visible, $"{named}: a press does not hide the callout.");
        WpdPictureMagnifier.Release(picture);
    }

    private static async Task MagnifierJoinedWindowAsync()
    {
        var client = new JoinedFake { FrameFor = AfFrames() };
        client.CameraAnswer = AfAnswer("af-area-ready");
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-magnifier-joined-");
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
        }, keepMouseAway: true);

        MagnifierRequireQuietCallout(rig);
        var picture = VisualDescendants<Grid>(rig.Window)
            .Single(grid => AutomationProperties.GetAutomationId(grid) == "WpdJoinedPicture" && grid.IsVisible);
        Check.True(picture.Width == JoinedWidth && picture.Height == JoinedHeight, "The joined grid is the size of the joined JPEG.");

        MagnifierRequireShowsAndGoes(rig, picture, new Point(200, 100), "joined");

        // In the grid's own units the shown part is the pixels of the JPEG: the grid is sized in them and the picture fills it.
        Check.True(WpdPictureMagnifier.Update(picture, new Point(200, 100)), "The joined callout is shown for the pixel check.");
        var part = ((VisualBrush)rig.Surface.Fill).Viewbox;
        Check.True(MagnifierNear(234 / WpdPictureMagnifier.Zoom, part.Width) && MagnifierNear(170.75, part.X) && MagnifierNear(70.75, part.Y),
            "The joined callout shows 58.5 pixels of the JPEG around the cursor, four times enlarged.");
        MagnifierRequireTakesNoClick(rig, picture, new Point(100, 60), "joined");

        // The callout is the joined picture's alone: hiding the picture (the view of the cameras) takes it away.
        Check.True(WpdPictureMagnifier.Update(picture, new Point(200, 100)), "The joined callout is shown before the view changes.");
        stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
        rig.Window.UpdateLayout();
        Check.False(picture.IsVisible, "The joined picture is hidden in the view of the cameras.");
        Check.True(rig.Callout.Visibility == Visibility.Collapsed, "A hidden picture takes its callout away.");
        Check.False(WpdPictureMagnifier.Update(picture, new Point(200, 100)), "A hidden picture shows nothing.");

        Console.WriteLine("  wpd-magnifier the joined picture shows a callout of four times its pixels");
    }

    private static async Task MagnifierPerCameraWindowAsync()
    {
        var client = new AfFake { Answer = AfAnswer("af-area-ready"), FrameFor = AfFrames() };
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-magnifier-camera-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        await using var rig = await MagnifierShowAsync(stage, root, async () =>
        {
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            await AfPollAsync(client, stage);
        }, keepMouseAway: true);

        MagnifierRequireQuietCallout(rig);
        var grids = VisualDescendants<Grid>(rig.Window)
            .Where(grid => AutomationProperties.GetAutomationId(grid) == "WpdAfPicture" && grid.IsVisible).ToArray();
        Check.Equal(2, grids.Length);
        Check.True(grids.All(grid => grid.Width == 640 && grid.Height == 424), "Both grids are the size of the camera JPEG.");

        MagnifierRequireShowsAndGoes(rig, grids[0], new Point(300, 200), "camera 1");
        MagnifierRequireShowsAndGoes(rig, grids[1], new Point(120, 90), "camera 2");
        MagnifierRequireTakesNoClick(rig, grids[0], new Point(100, 60), "camera 1");

        // One callout serves both pictures: the picture that was pointed at last owns it, and the other one leaving does not hide it.
        Check.True(WpdPictureMagnifier.Update(grids[0], new Point(300, 200)), "The first picture shows the callout.");
        Check.True(WpdPictureMagnifier.Update(grids[1], new Point(120, 90)), "The second picture takes it over.");
        Check.True(ReferenceEquals(((VisualBrush)rig.Surface.Fill).Visual, MagnifierImageOf(grids[1])), "The callout shows the second picture.");
        WpdPictureMagnifier.Release(grids[0]);
        Check.True(rig.Callout.Visibility == Visibility.Visible, "The first picture leaving does not hide the callout of the second.");
        WpdPictureMagnifier.Release(grids[1]);
        Check.True(rig.Callout.Visibility == Visibility.Collapsed, "The second picture leaving hides it.");

        Console.WriteLine("  wpd-magnifier the cameras' own pictures share one callout");
    }

    // A camera whose Agent has no AF area shows a plain picture (Uniform, centred in its cell, scaled from its pixels): the same four times the
    // pixels, counted from the pixel size of the bitmap and the offset of the picture in its cell.
    private static async Task MagnifierPlainPictureWindowAsync()
    {
        var client = new AfFake { Answer = null, FrameFor = AfFrames() };
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-magnifier-plain-");
        ImageSource? Bitmap(byte[] jpeg)
        {
            var bitmap = BitmapSource.Create(640, 424, 96, 96, PixelFormats.Gray8, null, new byte[640 * 424], 640);
            bitmap.Freeze();
            return bitmap;
        }

        var stage = new WpdCaptureStageViewModel(client, root.FullName, Bitmap, new WpdLiveStageOptions { RunPollLoop = false });
        await using var rig = await MagnifierShowAsync(stage, root, async () =>
        {
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            await AfPollAsync(client, stage);
        }, keepMouseAway: true);

        var pictures = VisualDescendants<Image>(rig.Window)
            .Where(image => WpdPictureMagnifier.GetIsEnabled(image) && image.IsVisible && image.Source is BitmapSource).ToArray();
        Check.Equal(2, pictures.Length);
        var picture = pictures[0];
        Check.True(picture.Stretch == Stretch.Uniform, "The plain picture is fitted, not stretched.");

        var middle = new Point(picture.RenderSize.Width / 2, picture.RenderSize.Height / 2);
        MagnifierRequireShowsAndGoes(rig, picture, middle, "plain");

        // The shown part is 58.5 pixels of the bitmap, whatever size the picture is shown at.
        Check.True(WpdPictureMagnifier.Update(picture, middle), "The plain callout is shown for the pixel check.");
        var part = ((VisualBrush)rig.Surface.Fill).Viewbox;
        var unitsPerPixel = picture.RenderSize.Width / 640;
        Check.True(MagnifierNear(58.5 * unitsPerPixel, part.Width), "The plain callout shows 58.5 pixels of the bitmap.");
        var offset = VisualTreeHelper.GetOffset(picture);
        Check.True(MagnifierNear(middle.X + offset.X, part.X + part.Width / 2) && MagnifierNear(middle.Y + offset.Y, part.Y + part.Height / 2),
            "The shown part is centred on the cursor in the space that holds the picture.");
        WpdPictureMagnifier.Release(picture);

        Console.WriteLine("  wpd-magnifier a plain picture is counted from the pixels of its bitmap");
    }

    // Whether the pixel of a drawn bitmap is the red of the test picture.
    private static bool MagnifierIsRed(BitmapSource bitmap, int x, int y)
    {
        var pixel = new byte[4];
        bitmap.CopyPixels(new Int32Rect(x, y, 1, 1), pixel, 4, 0);
        return pixel[2] > 200 && pixel[1] < 60 && pixel[0] < 60;
    }

    // R3 (callout): a picture drawn turned (a camera's picture in a grid turned by k quarter turns, #463) is shown turned the same way in the
    // callout. The picture is red in its top left corner alone; with the cursor on that corner the callout shows the red where the screen
    // shows it: top left, top right, bottom right, bottom left for k = 0, 1, 2, 3. The callout is drawn into a bitmap; nothing is sent anywhere.
    private static async Task MagnifierTurnedPictureAsync()
    {
        const int width = 640;
        const int height = 424;
        var pixels = new byte[width * height * 4];
        for (var y = 0; y < height; y++)
        {
            for (var x = 0; x < width; x++)
            {
                var at = (y * width + x) * 4;
                pixels[at + 2] = x < 40 && y < 40 ? (byte)255 : (byte)0;
                pixels[at + 3] = 255;
            }
        }

        var bitmap = BitmapSource.Create(width, height, 96, 96, PixelFormats.Bgra32, null, pixels, width * 4);
        bitmap.Freeze();
        string[] corners = ["top left", "top right", "bottom right", "bottom left"];
        (int X, int Y)[] samples = [(20, 20), (214, 20), (214, 214), (20, 214)];
        for (var k = 0; k < 4; k++)
        {
            var image = new Image { Source = bitmap, Stretch = Stretch.Fill };
            var picture = new Grid { Width = width, Height = height, UseLayoutRounding = false };
            if (k != 0)
                picture.LayoutTransform = new RotateTransform(90.0 * k);
            picture.Children.Add(image);
            var surface = new Rectangle { IsHitTestVisible = false };
            var callout = new Border
            {
                Width = 236,
                Height = 236,
                BorderThickness = new Thickness(1),
                BorderBrush = Brushes.Gray,
                Child = surface,
                Visibility = Visibility.Collapsed,
                IsHitTestVisible = false,
            };
            var layer = new Canvas { IsHitTestVisible = false };
            layer.Children.Add(callout);
            var mirrored = new Border { Width = 10, Height = 10, RenderTransform = new ScaleTransform(-1, 1) };
            var slanted = new Border { Width = 10, Height = 10, RenderTransform = new RotateTransform(45) };
            var content = new Grid();
            content.Children.Add(new Viewbox { Stretch = Stretch.Uniform, Child = picture });
            content.Children.Add(mirrored);
            content.Children.Add(slanted);
            content.Children.Add(layer);
            var window = new Window
            {
                Left = -10000,
                Top = -10000,
                Width = 900,
                Height = 900,
                ShowActivated = false,
                ShowInTaskbar = false,
                WindowStyle = WindowStyle.None,
                IsHitTestVisible = false,
                Content = content,
            };
            NameScope.SetNameScope(window, new NameScope());
            window.RegisterName(WpdPictureMagnifier.CalloutName, callout);
            try
            {
                window.Show();
                await System.Windows.Threading.Dispatcher.Yield();
                window.UpdateLayout();

                Check.Equal(k, WpdPictureMagnifier.QuarterTurnsOnScreen(image, layer));
                if (k == 0)
                {
                    Check.Equal(0, WpdPictureMagnifier.QuarterTurnsOnScreen(mirrored, layer));
                    Check.Equal(0, WpdPictureMagnifier.QuarterTurnsOnScreen(slanted, layer));
                    Check.Equal(0, WpdPictureMagnifier.QuarterTurnsOnScreen(new Border(), layer));
                }

                Check.True(WpdPictureMagnifier.Update(picture, new Point(0, 0)), $"k={k}: the callout is shown at the red corner.");
                Check.True(surface.Fill is VisualBrush { ViewboxUnits: BrushMappingMode.Absolute } brush && ReferenceEquals(brush.Visual, image),
                    $"k={k}: the callout is painted from the picture's own element.");
                var visual = new DrawingVisual();
                using (var context = visual.RenderOpen())
                {
                    context.DrawRectangle(surface.Fill, null, new Rect(0, 0, 234, 234));
                }

                var drawn = new RenderTargetBitmap(234, 234, 96, 96, PixelFormats.Pbgra32);
                drawn.Render(visual);
                for (var corner = 0; corner < corners.Length; corner++)
                {
                    var red = MagnifierIsRed(drawn, samples[corner].X, samples[corner].Y);
                    Check.True(red == (corner == k), $"k={k}: the {corners[corner]} of the callout is {(red ? "red" : "not red")}.");
                }

                WpdPictureMagnifier.Release(picture);
                Check.True(callout.Visibility == Visibility.Collapsed, $"k={k}: the callout goes when the picture lets it go.");
            }
            finally
            {
                window.Close();
                await System.Windows.Threading.Dispatcher.Yield();
            }
        }

        Console.WriteLine("  wpd-magnifier the callout of a turned picture is turned the same way");
    }

    // The sources say it as well: three pictures carry the callout, it is in the window's markup as one inert element, and the part holds no
    // entry to a camera, no view model and no text of its own.
    private static void MagnifierSources()
    {
        var markup = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"));
        var code = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "Controls", "WpdPictureMagnifier.cs"));
        var windowCode = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml.cs"));

        Check.Equal(3, markup.Split("controls:WpdPictureMagnifier.IsEnabled=\"True\"").Length - 1);
        Check.Equal(1, markup.Split("x:Name=\"" + WpdPictureMagnifier.CalloutName + "\"").Length - 1);
        var start = markup.IndexOf("x:Name=\"" + WpdPictureMagnifier.CalloutName + "\"", StringComparison.Ordinal);
        var end = markup.IndexOf("</Border>", start, StringComparison.Ordinal);
        var callout = markup[start..end];
        Check.True(callout.Contains("IsHitTestVisible=\"False\"", StringComparison.Ordinal) &&
                   callout.Contains("Visibility=\"Collapsed\"", StringComparison.Ordinal), "The callout starts hidden and takes no click.");
        Check.False(callout.Contains("AutomationProperties.Name", StringComparison.Ordinal) || callout.Contains("ToolTip", StringComparison.Ordinal) ||
                    callout.Contains("<TextBlock", StringComparison.Ordinal) || callout.Contains("{Binding", StringComparison.Ordinal),
            "The callout has no text, name, tooltip or binding.");
        Check.False(windowCode.Contains("WpdPictureMagnifier", StringComparison.Ordinal), "The window's code does not take part in the callout.");
        foreach (var word in new[] { "ViewModel", "Command", "Client", "Press", "Process.Start", "GetEnvironmentVariable", "DispatcherTimer" })
        {
            Check.False(code.Contains(word, StringComparison.Ordinal), $"The callout has no part in a camera or a timer ('{word}').");
        }

        Console.WriteLine("  wpd-magnifier the sources hold one inert callout and no entry to a camera");
    }
}
