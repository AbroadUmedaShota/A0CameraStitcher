using System.Windows;
using System.Windows.Media;

namespace A0CameraStitcher.M3.OperatorShell.Controls;

/// <summary>
/// ステージへ重ねる構図グリッド。表示領域を列数・行数でちょうど等分する。
/// タイル塗り（DrawingBrush）ではステージの実寸に関係なく一定間隔になってしまい、
/// 「3×3」「4×4」といった構図の指定にならないため、線を都度引く。
/// 位置合わせの目安であり、撮影の可否判定には使わない。
/// <para>
/// The live grid of the capture screen (#459) uses the same element: <see cref="LineThickness"/> is then a number of screen pixels
/// (<see cref="IsThicknessInScreenPixels"/>), so a line keeps its thickness however much the picture's grid is enlarged by a Viewbox;
/// <see cref="ShowDiagonals"/> adds the two diagonals; <see cref="PictureSource"/> limits the grid to the part that a
/// <c>Stretch="Uniform"</c> image shows, and <see cref="FitsPicture"/> makes it draw nothing while there is no such picture.
/// With none of these set it draws what it always drew.
/// </para>
/// </summary>
public sealed class GridLinesOverlay : FrameworkElement
{
    public static readonly DependencyProperty ColumnsProperty = DependencyProperty.Register(
        nameof(Columns),
        typeof(int),
        typeof(GridLinesOverlay),
        new FrameworkPropertyMetadata(3, FrameworkPropertyMetadataOptions.AffectsRender));

    public static readonly DependencyProperty RowsProperty = DependencyProperty.Register(
        nameof(Rows),
        typeof(int),
        typeof(GridLinesOverlay),
        new FrameworkPropertyMetadata(3, FrameworkPropertyMetadataOptions.AffectsRender));

    public static readonly DependencyProperty LineBrushProperty = DependencyProperty.Register(
        nameof(LineBrush),
        typeof(Brush),
        typeof(GridLinesOverlay),
        new FrameworkPropertyMetadata(Brushes.Gray, FrameworkPropertyMetadataOptions.AffectsRender));

    public static readonly DependencyProperty LineThicknessProperty = DependencyProperty.Register(
        nameof(LineThickness),
        typeof(double),
        typeof(GridLinesOverlay),
        new FrameworkPropertyMetadata(1.0, FrameworkPropertyMetadataOptions.AffectsRender));

    public static readonly DependencyProperty ShowDiagonalsProperty = DependencyProperty.Register(
        nameof(ShowDiagonals),
        typeof(bool),
        typeof(GridLinesOverlay),
        new FrameworkPropertyMetadata(false, FrameworkPropertyMetadataOptions.AffectsRender));

    public static readonly DependencyProperty IsThicknessInScreenPixelsProperty = DependencyProperty.Register(
        nameof(IsThicknessInScreenPixels),
        typeof(bool),
        typeof(GridLinesOverlay),
        new FrameworkPropertyMetadata(false, FrameworkPropertyMetadataOptions.AffectsRender, OnScreenPixelsChanged));

    public static readonly DependencyProperty PictureSourceProperty = DependencyProperty.Register(
        nameof(PictureSource),
        typeof(ImageSource),
        typeof(GridLinesOverlay),
        new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.AffectsRender));

    public static readonly DependencyProperty FitsPictureProperty = DependencyProperty.Register(
        nameof(FitsPicture),
        typeof(bool),
        typeof(GridLinesOverlay),
        new FrameworkPropertyMetadata(false, FrameworkPropertyMetadataOptions.AffectsRender));

    // The map from this element to the screen that the last render used. A change of it (the window or the Viewbox above was resized)
    // draws the grid again, because the thickness that is drawn depends on it.
    private GridScreenMap _renderedMap = GridScreenMap.Identity;
    private bool _watchingLayout;

    public GridLinesOverlay()
    {
        IsHitTestVisible = false;
        Loaded += (_, _) => WatchLayout();
        Unloaded += (_, _) => StopWatchingLayout();
    }

    public int Columns
    {
        get => (int)GetValue(ColumnsProperty);
        set => SetValue(ColumnsProperty, value);
    }

    public int Rows
    {
        get => (int)GetValue(RowsProperty);
        set => SetValue(RowsProperty, value);
    }

    public Brush LineBrush
    {
        get => (Brush)GetValue(LineBrushProperty);
        set => SetValue(LineBrushProperty, value);
    }

    /// <summary>The thickness of a line: layout units, or screen pixels when <see cref="IsThicknessInScreenPixels"/> is on.</summary>
    public double LineThickness
    {
        get => (double)GetValue(LineThicknessProperty);
        set => SetValue(LineThicknessProperty, value);
    }

    /// <summary>Whether the two diagonals of the area are drawn with the grid.</summary>
    public bool ShowDiagonals
    {
        get => (bool)GetValue(ShowDiagonalsProperty);
        set => SetValue(ShowDiagonalsProperty, value);
    }

    /// <summary>
    /// Whether <see cref="LineThickness"/> counts screen pixels. The thickness that is drawn is then the number divided by how much the
    /// element is enlarged on the screen (read from its transform to the window and the window's DPI when it is drawn).
    /// </summary>
    public bool IsThicknessInScreenPixels
    {
        get => (bool)GetValue(IsThicknessInScreenPixelsProperty);
        set => SetValue(IsThicknessInScreenPixelsProperty, value);
    }

    /// <summary>
    /// When set, the grid covers only the part of this element that an image of this source shows with <c>Stretch="Uniform"</c>
    /// (centred, as large as fits). For a picture that is not drawn in a grid of its own pixels.
    /// </summary>
    public ImageSource? PictureSource
    {
        get => (ImageSource?)GetValue(PictureSourceProperty);
        set => SetValue(PictureSourceProperty, value);
    }

    /// <summary>
    /// When on, this grid belongs to a picture that it is fitted to: it covers the part that <see cref="PictureSource"/> shows, and with no
    /// picture (or a picture that has no size) nothing is drawn. When off, a <see cref="PictureSource"/> still limits the grid, and without
    /// one the grid covers the whole element.
    /// </summary>
    public bool FitsPicture
    {
        get => (bool)GetValue(FitsPictureProperty);
        set => SetValue(FitsPictureProperty, value);
    }

    /// <summary>How many times this element has been drawn. A test reads it twice to see that the drawing does not go on repeating.</summary>
    internal int RenderCount { get; private set; }

    protected override void OnRender(DrawingContext drawingContext)
    {
        RenderCount++;

        // The map is recorded before anything is decided about drawing: a render that has nothing to draw (no size, no picture) must still
        // let OnLayoutUpdated see the same map next time, or it would ask for this render again and again.
        var map = CurrentMap();
        _renderedMap = map;

        var brush = LineBrush;
        if (brush is null || LayoutFor(map) is not { } layout || layout.Set.Lines.Count == 0)
        {
            return;
        }

        // At thickness 1 and no enlargement the lines are on the physical pixel boundary, as they always were.
        var pen = new Pen(brush, layout.Set.DrawnThickness);
        if (pen.CanFreeze)
        {
            pen.Freeze();
        }

        var origin = layout.Origin;
        var moved = origin.X != 0 || origin.Y != 0;
        if (moved)
        {
            drawingContext.PushTransform(new TranslateTransform(origin.X, origin.Y));
        }

        foreach (var line in layout.Set.Lines)
        {
            drawingContext.DrawLine(pen, line.From, line.To);
        }

        if (moved)
        {
            drawingContext.Pop();
        }
    }

    /// <summary>
    /// The lines that are drawn now, with the thickness to draw them with and the place of the area they cover (the element's own
    /// origin, or the picture's corner when <see cref="PictureSource"/> is set). Null when there is nothing to draw on (no size, or a
    /// source that has no size, or <see cref="FitsPicture"/> with no source). This is what <see cref="OnRender"/> draws. It only works the
    /// lines out: it changes no state of the element (the map that a render records is written by <see cref="OnRender"/> alone).
    /// </summary>
    internal (GridLineSet Set, Point Origin)? LayoutNow() => LayoutFor(CurrentMap());

    // The map from this element to the screen as it is now. Reads only.
    private GridScreenMap CurrentMap() => IsThicknessInScreenPixels ? ScreenMapNow() : GridScreenMap.Identity;

    // The lines for a given map of the screen. Reads only.
    private (GridLineSet Set, Point Origin)? LayoutFor(GridScreenMap map)
    {
        var width = ActualWidth;
        var height = ActualHeight;
        if (width <= 0 || height <= 0)
        {
            return null;
        }

        var area = new Size(width, height);
        var origin = new Point(0, 0);
        if (PictureSource is { } source)
        {
            var fit = GridLineLayout.FitRect(area, new Size(source.Width, source.Height));
            if (fit.IsEmpty)
            {
                return null;
            }

            area = fit.Size;
            origin = fit.TopLeft;
        }
        else if (FitsPicture)
        {
            // Fitted to a picture that is not there: there is nothing to lay the grid over.
            return null;
        }

        return (GridLineLayout.Layout(area, Columns, Rows, ShowDiagonals, LineThickness, map.Shifted(origin.X, origin.Y)), origin);
    }

    private static void OnScreenPixelsChanged(DependencyObject element, DependencyPropertyChangedEventArgs eventArgs)
    {
        if (element is GridLinesOverlay { IsLoaded: true } overlay)
        {
            overlay.WatchLayout();
        }
    }

    private void WatchLayout()
    {
        if (_watchingLayout || !IsThicknessInScreenPixels)
        {
            return;
        }

        _watchingLayout = true;
        LayoutUpdated += OnLayoutUpdated;
    }

    private void StopWatchingLayout()
    {
        if (!_watchingLayout)
        {
            return;
        }

        _watchingLayout = false;
        LayoutUpdated -= OnLayoutUpdated;
    }

    private void OnLayoutUpdated(object? sender, EventArgs eventArgs)
    {
        if (!IsThicknessInScreenPixels)
        {
            StopWatchingLayout();
            return;
        }

        // An element with no size has nothing to draw, so no map can make it draw again. When it gets a size, the size change itself
        // draws it. Without this a picture that went away (the map of a Viewbox with a 0 by 0 child is not the one that was drawn) could
        // ask for a render at every layout.
        if (!IsVisible || ActualWidth <= 0 || ActualHeight <= 0)
        {
            return;
        }

        // OnRender records the map it saw whatever it draws, so after this request the same conditions compare as the same and no
        // further request follows; only a map that changes again (the window or a Viewbox above was resized) asks once more.
        if (!GridScreenMap.IsSame(_renderedMap, ScreenMapNow()))
        {
            InvalidateVisual();
        }
    }

    // Where this element's own units land on the screen: the transform from the element to the window (every Viewbox between them
    // included) and from the window's units to the device's pixels.
    private GridScreenMap ScreenMapNow()
    {
        if (PresentationSource.FromVisual(this) is not { RootVisual: Visual root, CompositionTarget: { } target })
        {
            return GridScreenMap.Identity;
        }

        try
        {
            var toRoot = TransformToAncestor(root);
            var toDevice = target.TransformToDevice;
            var origin = toDevice.Transform(toRoot.Transform(new Point(0, 0)));
            var atOneX = toDevice.Transform(toRoot.Transform(new Point(1, 0)));
            var atOneY = toDevice.Transform(toRoot.Transform(new Point(0, 1)));
            return GridScreenMap.FromAxes(origin, atOneX, atOneY);
        }
        catch (InvalidOperationException)
        {
            return GridScreenMap.Identity;
        }
    }
}

/// <summary>One straight line of the grid, in the coordinates of the element that draws it.</summary>
internal readonly record struct GridLineSegment(Point From, Point To);

/// <summary>The lines to draw, and the thickness to draw them with (in the element's own units).</summary>
internal readonly record struct GridLineSet(IReadOnlyList<GridLineSegment> Lines, double DrawnThickness);

/// <summary>
/// How the element's own units land on the screen: a scale and an origin (both in device pixels). <see cref="Snaps"/> is true when the
/// element is only scaled and moved (not turned), so that a line can be put on a pixel boundary of the screen.
/// </summary>
internal readonly record struct GridScreenMap(double ScaleX, double ScaleY, double OriginX, double OriginY, bool Snaps)
{
    private const double Tolerance = 1e-6;

    /// <summary>One unit is one pixel and the origin is the origin: the grid as it always was, lines on the unit boundaries.</summary>
    internal static GridScreenMap Identity { get; } = new(1, 1, 0, 0, true);

    /// <summary>How many device pixels one unit covers, for a thickness. Always finite and above zero.</summary>
    internal double Scale =>
        ScaleX > 0 && ScaleY > 0 && double.IsFinite(ScaleX) && double.IsFinite(ScaleY) ? Math.Sqrt(ScaleX * ScaleY) : 1;

    /// <summary>
    /// The map from where the element's (0,0), (1,0) and (0,1) land on the screen. A map that turns or shears keeps only its scale, and
    /// does not snap. A point that is not a finite number gives <see cref="Identity"/>.
    /// </summary>
    internal static GridScreenMap FromAxes(Point origin, Point atOneX, Point atOneY)
    {
        if (!double.IsFinite(origin.X) || !double.IsFinite(origin.Y) || !double.IsFinite(atOneX.X) || !double.IsFinite(atOneX.Y) ||
            !double.IsFinite(atOneY.X) || !double.IsFinite(atOneY.Y))
        {
            return Identity;
        }

        var ex = new Vector(atOneX.X - origin.X, atOneX.Y - origin.Y);
        var ey = new Vector(atOneY.X - origin.X, atOneY.Y - origin.Y);
        if (Math.Abs(ex.Y) <= Tolerance && Math.Abs(ey.X) <= Tolerance && ex.X > 0 && ey.Y > 0)
        {
            return new GridScreenMap(ex.X, ey.Y, origin.X, origin.Y, Snaps: true);
        }

        var determinant = Math.Abs((ex.X * ey.Y) - (ex.Y * ey.X));
        return determinant > 0 ? new GridScreenMap(Math.Sqrt(determinant), Math.Sqrt(determinant), 0, 0, Snaps: false) : Identity;
    }

    /// <summary>The map of a part of the element whose own (0,0) is at (<paramref name="dx"/>, <paramref name="dy"/>) of the element.</summary>
    internal GridScreenMap Shifted(double dx, double dy) =>
        new(ScaleX, ScaleY, OriginX + (dx * ScaleX), OriginY + (dy * ScaleY), Snaps);

    /// <summary>Whether two maps differ by less than a thousandth of a pixel everywhere that matters (so that it need not be drawn again).</summary>
    internal static bool IsSame(GridScreenMap left, GridScreenMap right) =>
        left.Snaps == right.Snaps &&
        Math.Abs(left.ScaleX - right.ScaleX) < 1e-3 && Math.Abs(left.ScaleY - right.ScaleY) < 1e-3 &&
        Math.Abs(left.OriginX - right.OriginX) < 1e-3 && Math.Abs(left.OriginY - right.OriginY) < 1e-3;
}

/// <summary>
/// Where the lines of the grid go. It uses no window, so that the positions and the thickness can be tested as numbers.
/// </summary>
internal static class GridLineLayout
{
    /// <summary>
    /// The positions of the lines between <paramref name="divisions"/> equal parts of <paramref name="length"/>: <c>divisions - 1</c> of
    /// them, so that N lines make N + 1 equal parts. Fewer than two parts, or a length that is not above zero, have no line.
    /// </summary>
    internal static IReadOnlyList<double> LinePositions(double length, int divisions)
    {
        if (divisions < 2 || !(length > 0) || !double.IsFinite(length))
        {
            return [];
        }

        var positions = new double[divisions - 1];
        for (var index = 1; index < divisions; index++)
        {
            positions[index - 1] = length * index / divisions;
        }

        return positions;
    }

    /// <summary>
    /// The thickness to draw so that a line is <paramref name="requestedPixels"/> thick on the screen when the element is enlarged
    /// <paramref name="scale"/> times. A scale that is not above zero (or not a number) counts as 1.
    /// </summary>
    internal static double DrawnThickness(double requestedPixels, double scale) =>
        scale > 0 && double.IsFinite(scale) ? requestedPixels / scale : requestedPixels;

    /// <summary>
    /// The rectangle of <paramref name="area"/> that an image of <paramref name="content"/> size fills with <c>Stretch="Uniform"</c>:
    /// as large as fits, centred. <see cref="Rect.Empty"/> when either size is not a finite size above zero.
    /// </summary>
    internal static Rect FitRect(Size area, Size content)
    {
        if (!(area.Width > 0) || !(area.Height > 0) || !(content.Width > 0) || !(content.Height > 0) ||
            double.IsInfinity(area.Width) || double.IsInfinity(area.Height) ||
            double.IsInfinity(content.Width) || double.IsInfinity(content.Height))
        {
            return Rect.Empty;
        }

        var scale = Math.Min(area.Width / content.Width, area.Height / content.Height);
        var width = content.Width * scale;
        var height = content.Height * scale;
        return new Rect((area.Width - width) / 2, (area.Height - height) / 2, width, height);
    }

    /// <summary>
    /// The lines of a grid of <paramref name="columns"/> by <paramref name="rows"/> parts over <paramref name="area"/> (the vertical
    /// lines first, then the horizontal ones, then the two diagonals when asked), and the thickness to draw them with.
    /// </summary>
    /// <remarks>
    /// With <see cref="GridScreenMap.Identity"/> a line of thickness 1 is put on <c>Round(position) + 0.5</c>, which is what the grid
    /// always did. With a map of the screen, <paramref name="requestedThickness"/> counts screen pixels: the thickness drawn is divided by
    /// the map's scale, and when the map allows it each line is put on the screen's pixel boundary (the middle of a pixel for an odd
    /// thickness, a boundary for an even one). The diagonals are not moved.
    /// </remarks>
    internal static GridLineSet Layout(
        Size area, int columns, int rows, bool diagonals, double requestedThickness, GridScreenMap map)
    {
        if (!(area.Width > 0) || !(area.Height > 0) || !double.IsFinite(area.Width) || !double.IsFinite(area.Height) ||
            !(requestedThickness > 0) || !double.IsFinite(requestedThickness))
        {
            return new GridLineSet([], requestedThickness);
        }

        var drawn = DrawnThickness(requestedThickness, map.Scale);
        var oddThickness = ((long)Math.Max(1, Math.Round(requestedThickness)) & 1) == 1;
        var lines = new List<GridLineSegment>();

        double Snap(double position, double scale, double origin)
        {
            if (!map.Snaps)
            {
                return position;
            }

            var device = (position * scale) + origin;
            var snapped = Math.Round(device) + (oddThickness ? 0.5 : 0);
            return (snapped - origin) / scale;
        }

        foreach (var position in LinePositions(area.Width, columns))
        {
            var x = Snap(position, map.ScaleX, map.OriginX);
            lines.Add(new GridLineSegment(new Point(x, 0), new Point(x, area.Height)));
        }

        foreach (var position in LinePositions(area.Height, rows))
        {
            var y = Snap(position, map.ScaleY, map.OriginY);
            lines.Add(new GridLineSegment(new Point(0, y), new Point(area.Width, y)));
        }

        if (diagonals)
        {
            lines.Add(new GridLineSegment(new Point(0, 0), new Point(area.Width, area.Height)));
            lines.Add(new GridLineSegment(new Point(area.Width, 0), new Point(0, area.Height)));
        }

        return new GridLineSet(lines, drawn);
    }
}
