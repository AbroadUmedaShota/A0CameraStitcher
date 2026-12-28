using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using A0CameraStitcher.M3.OperatorShell.Controls;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The grid lines and the callout over a camera's picture that is turned by a quarter turn (#464 L-10). The grid lies in the grid that is turned
// with the picture, so a turn of 90 or 270 degrees would show the lines that were set as vertical as horizontal ones. The counts that a
// person set are the counts that are seen on the screen at every turn, with equal spacing; the callout shows the part under the cursor at the
// angle the picture is drawn with. Both are display only: nothing here presses a button or sends anything.
internal static partial class WpdCaptureStageContracts
{
    // The lines of an overlay as they are on the screen: how many go up and down, how many go across, how many go neither way, and where
    // the vertical ones stand from left to right and the horizontal ones from top to bottom.
    private static (int Vertical, int Horizontal, int Other, double[] Xs, double[] Ys) RigGridOnScreen(Window window, GridLinesOverlay overlay)
    {
        var now = overlay.LayoutNow() ?? throw new InvalidOperationException("The grid has a size.");
        var toWindow = overlay.TransformToAncestor(window);
        var xs = new List<double>();
        var ys = new List<double>();
        var other = 0;
        foreach (var line in now.Set.Lines)
        {
            var from = toWindow.Transform(new Point(now.Origin.X + line.From.X, now.Origin.Y + line.From.Y));
            var to = toWindow.Transform(new Point(now.Origin.X + line.To.X, now.Origin.Y + line.To.Y));
            if (Math.Abs(from.X - to.X) < 0.75 && Math.Abs(from.Y - to.Y) > 2)
                xs.Add((from.X + to.X) / 2);
            else if (Math.Abs(from.Y - to.Y) < 0.75 && Math.Abs(from.X - to.X) > 2)
                ys.Add((from.Y + to.Y) / 2);
            else
                other++;
        }

        xs.Sort();
        ys.Sort();
        return (xs.Count, ys.Count, other, xs.ToArray(), ys.ToArray());
    }

    // The gaps between the lines, with the gap to each edge of the picture on the screen: all of them are the same size.
    private static bool RigEvenlySpaced(double[] positions, double start, double end, double tolerance)
    {
        var edges = new[] { start }.Concat(positions).Append(end).ToArray();
        var gaps = edges.Zip(edges.Skip(1), (first, second) => second - first).ToArray();
        return gaps.Max() - gaps.Min() <= tolerance;
    }

    // The window: for every quarter turn of each camera, in the picture with the AF frames and in the plain picture, the grid has the vertical
    // and the horizontal counts that were set, spaced evenly across the picture as it is seen; the grid of a picture turned by 90 or 270
    // degrees has its columns and rows exchanged in the picture's own coordinates; the callout is turned like the picture and is centred on
    // the cursor's point. Nothing is pressed.
    private static async Task RigTurnGridAndCalloutAsync()
    {
        var client = new RigAfFake
        {
            OffersTurns = true,
            Answer = AfAnswer("af-area-ready"),
            Layout = RigLayoutOf(1, "CAM-A", "CAM-B", leftTurns: 0, rightTurns: 1, turnAllowed: true),
            FrameFor = AfFrames(),
        };
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-rig-turn-grid-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        await using var rig = await MagnifierShowAsync(stage, root, async () =>
        {
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            await AfPollAsync(client, stage);
        }, keepMouseAway: true);
        var window = rig.Window;
        var live = stage.LiveGrid;
        live.IsShown = true;
        live.ShowDiagonals = false;
        live.VerticalLineCount = 4;
        live.HorizontalLineCount = 2;
        window.UpdateLayout();

        var serial = 1;
        var seenAngles = new HashSet<double>();
        foreach (var plainPicture in new[] { false, true })
        {
            client.Answer = plainPicture ? null : AfAnswer("af-area-ready");
            if (plainPicture)
            {
                stage.SelectedViewMode = WpdCompositeViewMode.Joined;
                stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            }

            foreach (var (leftTurns, rightTurns) in new[] { (0, 1), (1, 2), (2, 3), (3, 0) })
            {
                client.Layout = RigLayoutOf(++serial, "CAM-A", "CAM-B", leftTurns: leftTurns, rightTurns: rightTurns, turnAllowed: true);
                await AfPollAsync(client, stage);
                window.UpdateLayout();

                var overlays = VisualDescendants<GridLinesOverlay>(window).Where(candidate => candidate.IsVisible).ToArray();
                Check.Equal(2, overlays.Length);
                foreach (var overlay in overlays)
                {
                    var pane = (WpdLivePaneViewModel)((FrameworkElement)overlay.Parent).DataContext;
                    var quarterTurns = (int)Math.Round(pane.PictureAngle / 90.0);
                    var named = $"{(plainPicture ? "plain" : "AF")} picture of {pane.Alias} turned {quarterTurns} time(s)";
                    seenAngles.Add(pane.PictureAngle);
                    Check.Equal(quarterTurns == 1 || quarterTurns == 3 ? 3 : 5, overlay.Columns);
                    Check.Equal(quarterTurns == 1 || quarterTurns == 3 ? 5 : 3, overlay.Rows);
                    Check.True(ReferenceEquals(overlay.DataContext, live) && !overlay.IsHitTestVisible && overlay.IsThicknessInScreenPixels,
                        $"{named}: the grid is still the stage's one grid and takes no click.");

                    var seen = RigGridOnScreen(window, overlay);
                    Check.True(seen.Vertical == 4 && seen.Horizontal == 2 && seen.Other == 0,
                        $"{named}: the screen shows {seen.Vertical} vertical and {seen.Horizontal} horizontal lines ({seen.Other} other), not the 4 and 2 that were set.");

                    // The lines are spread evenly over the picture as it is seen.
                    var image = VisualDescendants<Image>(plainPicture ? (DependencyObject)((FrameworkElement)overlay.Parent).Parent : overlay.Parent).First();
                    var picture = image.TransformToAncestor(window).TransformBounds(new Rect(image.RenderSize));
                    Check.True(RigEvenlySpaced(seen.Xs, picture.Left, picture.Right, 2.5), $"{named}: the vertical lines are evenly spaced across {picture}.");
                    Check.True(RigEvenlySpaced(seen.Ys, picture.Top, picture.Bottom, 2.5), $"{named}: the horizontal lines are evenly spaced across {picture}.");
                }

                // The callout over the picture with the AF frames: turned like the picture, centred on the cursor's point, beside the cursor.
                if (plainPicture)
                    continue;
                foreach (var pictureGrid in VisualDescendants<Grid>(window)
                             .Where(candidate => AutomationProperties.GetAutomationId(candidate) == "WpdAfPicture" && candidate.IsVisible))
                {
                    var pane = (WpdLivePaneViewModel)pictureGrid.DataContext;
                    var quarterTurns = (int)Math.Round(pane.PictureAngle / 90.0);
                    var named = $"callout over the picture of {pane.Alias} turned {quarterTurns} time(s)";
                    var point = new Point(300, 200);
                    Check.True(WpdPictureMagnifier.Update(pictureGrid, point), $"{named}: shown.");
                    var brush = (VisualBrush)rig.Surface.Fill;
                    if (quarterTurns == 0)
                    {
                        Check.True(brush.RelativeTransform is null || brush.RelativeTransform.Value.IsIdentity, $"{named}: not turned.");
                    }
                    else
                    {
                        Check.True(brush.RelativeTransform is RotateTransform { CenterX: 0.5, CenterY: 0.5 } turned && turned.Angle == 90.0 * quarterTurns,
                            $"{named}: turned by {90 * quarterTurns} degrees about the middle.");
                    }

                    var shownImage = VisualDescendants<Image>(pictureGrid).Single();
                    var offset = VisualTreeHelper.GetOffset(shownImage);
                    var inImage = pictureGrid.TranslatePoint(point, shownImage);
                    Check.True(MagnifierNear(inImage.X + offset.X, brush.Viewbox.X + brush.Viewbox.Width / 2) &&
                               MagnifierNear(inImage.Y + offset.Y, brush.Viewbox.Y + brush.Viewbox.Height / 2),
                        $"{named}: the cursor's point is at the middle of the shown part.");
                    var cursor = MagnifierCursorInLayer(rig, pictureGrid, point);
                    var bounds = MagnifierCalloutBounds(rig);
                    var expected = WpdPictureMagnifier.CalloutPosition(cursor, new Size(rig.Layer.ActualWidth, rig.Layer.ActualHeight), 236,
                        WpdPictureMagnifier.CursorGap);
                    Check.True(!bounds.Contains(cursor) && MagnifierNear(expected.X, bounds.X) && MagnifierNear(expected.Y, bounds.Y),
                        $"{named}: beside the cursor and off it.");
                    WpdPictureMagnifier.Release(pictureGrid);
                }
            }
        }

        Check.True(seenAngles.SetEquals([0.0, 90.0, 180.0, 270.0]), "Every quarter turn was on the screen.");
        Check.Equal(0, client.SwapPresses.Count);
        Check.Equal(0, client.TurnPresses.Count);
        Check.Equal(0, client.Calls.Count);

        Console.WriteLine("  wpd-rig-turn the grid shows the counts that were set at every quarter turn and the callout follows the picture's angle");
    }
}
