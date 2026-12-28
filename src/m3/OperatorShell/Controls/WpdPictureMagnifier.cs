using System.ComponentModel;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;

namespace A0CameraStitcher.M3.OperatorShell.Controls;

/// <summary>
/// A callout that follows the mouse over a live picture and shows the part under the cursor at <see cref="Zoom"/> times the pixels of the picture.
/// It is set on the grid that holds a live picture (the joined picture, or a camera's own picture) or on a plain <see cref="Image"/>, and it
/// draws into one callout element of the window (<see cref="CalloutName"/>). It is a display only: it sends nothing to a camera, keeps no
/// state in a view model, takes no click, and shows only the picture (never the frames or the seam line drawn over it).
/// </summary>
public static class WpdPictureMagnifier
{
    /// <summary>How many times the pixels of the picture are enlarged in the callout.</summary>
    public const double Zoom = 4.0;

    /// <summary>The name of the callout element in the window. It is a border that holds one rectangle, placed on a canvas.</summary>
    public const string CalloutName = "WpdPictureMagnifierCallout";

    // The callout's size when its element gives none, and the gap between the cursor and the callout (the same as the loupe of the window).
    internal const double DefaultCalloutSide = 236;
    internal const double CursorGap = 24;

    // How far outside the picture a cursor may be and still count as on its edge: the rounding of the transforms, far below one pixel.
    private const double EdgeTolerance = 1e-6;

    public static readonly DependencyProperty IsEnabledProperty = DependencyProperty.RegisterAttached(
        "IsEnabled", typeof(bool), typeof(WpdPictureMagnifier), new PropertyMetadata(false, OnIsEnabledChanged));

    private static readonly DependencyProperty CalloutOfProperty = DependencyProperty.RegisterAttached(
        "CalloutOf", typeof(Border), typeof(WpdPictureMagnifier));

    private static readonly DependencyProperty StateProperty = DependencyProperty.RegisterAttached(
        "State", typeof(CalloutState), typeof(WpdPictureMagnifier));

    public static bool GetIsEnabled(DependencyObject element) => (bool)element.GetValue(IsEnabledProperty);

    public static void SetIsEnabled(DependencyObject element, bool value) => element.SetValue(IsEnabledProperty, value);

    // ---- pure geometry ----

    /// <summary>
    /// The square of the picture that the callout shows, <paramref name="side"/> wide and centred on <paramref name="center"/>, moved inwards
    /// so that it never leaves <paramref name="content"/>. A content smaller than the side gives the whole content. A content or a centre that
    /// is not a finite measure gives <see cref="Rect.Empty"/>.
    /// </summary>
    internal static Rect SourceRect(Size content, Point center, double side)
    {
        if (!(content.Width > 0) || !(content.Height > 0) || !(side > 0) ||
            double.IsInfinity(content.Width) || double.IsInfinity(content.Height) ||
            !double.IsFinite(center.X) || !double.IsFinite(center.Y))
        {
            return Rect.Empty;
        }

        var width = Math.Min(side, content.Width);
        var height = Math.Min(side, content.Height);
        var left = Math.Clamp(center.X - width / 2, 0, content.Width - width);
        var top = Math.Clamp(center.Y - height / 2, 0, content.Height - height);
        return new Rect(left, top, width, height);
    }

    /// <summary>
    /// The top left of the callout: beside the cursor, on the opposite side when it does not fit, and always inside the area. This is the way the
    /// loupe of the window is placed.
    /// </summary>
    internal static Point CalloutPosition(Point cursor, Size area, double side, double gap)
    {
        var left = cursor.X + gap;
        if (left + side > area.Width)
        {
            left = cursor.X - gap - side;
        }

        var top = cursor.Y + gap;
        if (top + side > area.Height)
        {
            top = cursor.Y - gap - side;
        }

        return new Point(
            Math.Clamp(left, 0, Math.Max(0, area.Width - side)),
            Math.Clamp(top, 0, Math.Max(0, area.Height - side)));
    }

    /// <summary>
    /// How many layout units one pixel of the picture takes in the element that shows it. A grid sized in the pixels of the picture gives 1.
    /// A picture that is stretched to fit gives its shown width over its pixel width. When the pixel size is not known (a source that is not a
    /// bitmap) the element's own units stand for pixels and the answer is 1.
    /// </summary>
    internal static double UnitsPerPixel(Size shown, ImageSource? source)
    {
        if (source is BitmapSource { PixelWidth: > 0 } bitmap && shown.Width > 0 && double.IsFinite(shown.Width))
        {
            return shown.Width / bitmap.PixelWidth;
        }

        return 1;
    }

    /// <summary>
    /// The whole clockwise quarter turns (0 to 3) that <paramref name="element"/> is drawn with in <paramref name="area"/>: 1 for a picture
    /// held by a grid turned by 90 degrees. A scale or a move does not count. A turn that is not a whole quarter turn, a mirror, or two
    /// elements that do not share a window give 0, and the callout is drawn as it always was.
    /// </summary>
    internal static int QuarterTurnsOnScreen(Visual element, Visual area)
    {
        Matrix matrix;
        try
        {
            if (element.TransformToVisual(area) is not Transform transform)
            {
                return 0;
            }

            matrix = transform.Value;
        }
        catch (InvalidOperationException)
        {
            return 0;
        }

        // A mirror has a negative determinant; it is never a turn of a camera's picture.
        if (!double.IsFinite(matrix.M11) || !double.IsFinite(matrix.M12) || matrix.Determinant <= 0)
        {
            return 0;
        }

        var degrees = Math.Atan2(matrix.M12, matrix.M11) * 180.0 / Math.PI;
        var quarters = (int)Math.Round(degrees / 90.0);
        if (Math.Abs(degrees - (quarters * 90.0)) > 0.5)
        {
            return 0;
        }

        return ((quarters % 4) + 4) % 4;
    }

    // ---- the callout ----

    /// <summary>
    /// Shows the callout for <paramref name="picture"/> with the cursor at <paramref name="pointInPicture"/> (the picture's own coordinates).
    /// Returns false, and hides the callout when this picture owns it, when nothing can be shown: no callout in the window, no picture, the cursor
    /// outside the picture, or the picture hidden.
    /// </summary>
    internal static bool Update(FrameworkElement picture, Point pointInPicture)
    {
        var callout = FindCallout(picture);
        if (callout is null)
        {
            return false;
        }

        var state = StateOf(callout);
        var image = FindImage(picture);
        if (image is null || !picture.IsVisible || !image.IsVisible || image.Source is null ||
            !(image.RenderSize.Width > 0) || !(image.RenderSize.Height > 0) ||
            callout.Parent is not Canvas canvas || callout.Child is not Rectangle surface ||
            !(canvas.ActualWidth > 0) || !(canvas.ActualHeight > 0))
        {
            Release(picture);
            return false;
        }

        var inImage = ReferenceEquals(picture, image) ? pointInPicture : picture.TranslatePoint(pointInPicture, image);
        var shown = image.RenderSize;
        // The way from the picture to its image goes through the transforms of the window and back, which leaves a rounding error: a cursor
        // on the very edge of the picture is still on the picture.
        if (!(inImage.X >= -EdgeTolerance && inImage.Y >= -EdgeTolerance &&
              inImage.X <= shown.Width + EdgeTolerance && inImage.Y <= shown.Height + EdgeTolerance))
        {
            Release(picture);
            return false;
        }

        var surfaceSide = SurfaceSide(callout);
        var side = surfaceSide / Zoom * UnitsPerPixel(shown, image.Source);
        var rect = SourceRect(shown, inImage, side);
        if (rect.IsEmpty)
        {
            Release(picture);
            return false;
        }

        // The brush reads the picture's own element, so the callout follows each new frame by itself. An absolute viewbox is measured in the
        // space that holds the element, which includes the element's offset inside its parent (a picture centred in its cell has one).
        rect.Offset(VisualTreeHelper.GetOffset(image));
        var brush = state.Brush;
        if (brush is null || !ReferenceEquals(state.Image, image))
        {
            Unwatch(state);
            state.Image = image;
            brush = new VisualBrush(image)
            {
                ViewboxUnits = BrushMappingMode.Absolute,
                Stretch = Stretch.Uniform,
            };
            state.Brush = brush;
            state.SourceChanged = (_, _) => OnSourceChanged(callout);
            DependencyPropertyDescriptor.FromProperty(Image.SourceProperty, typeof(Image))?.AddValueChanged(image, state.SourceChanged);
        }

        brush.Viewbox = rect;
        // A picture drawn turned (a camera's picture in a turned grid, #463) is shown turned in the callout too, so that the callout looks
        // like the screen. The brush draws the element without the turn of the grids that hold it, so the same quarter turns are put on the
        // brush, about the middle of the square callout. A picture that is not turned keeps the brush as it was.
        var angle = 90.0 * QuarterTurnsOnScreen(image, canvas);
        if (brush.RelativeTransform is RotateTransform turned ? !turned.Angle.Equals(angle) : angle != 0)
        {
            brush.RelativeTransform = angle == 0 ? Transform.Identity : new RotateTransform(angle, 0.5, 0.5);
        }

        if (!ReferenceEquals(surface.Fill, brush))
        {
            surface.Fill = brush;
        }

        var calloutSide = CalloutSide(callout);
        var cursor = picture.TranslatePoint(pointInPicture, canvas);
        var position = CalloutPosition(cursor, new Size(canvas.ActualWidth, canvas.ActualHeight), calloutSide, CursorGap);
        Canvas.SetLeft(callout, position.X);
        Canvas.SetTop(callout, position.Y);
        callout.Visibility = Visibility.Visible;
        picture.SetValue(CalloutOfProperty, callout);
        state.Owner = picture;
        state.LastPoint = pointInPicture;
        return true;
    }

    /// <summary>Hides the callout when <paramref name="picture"/> is the picture that it is showing.</summary>
    internal static void Release(FrameworkElement picture)
    {
        if (FindCallout(picture) is not { } callout)
        {
            return;
        }

        var state = StateOf(callout);
        if (state.Owner is null || !ReferenceEquals(state.Owner, picture))
        {
            return;
        }

        Hide(callout, state);
    }

    private static void Hide(Border callout, CalloutState state)
    {
        callout.Visibility = Visibility.Collapsed;
        if (callout.Child is Rectangle surface)
        {
            surface.Fill = null;
        }

        Unwatch(state);
        state.Owner = null;
        state.Image = null;
        state.Brush = null;
    }

    private static void Unwatch(CalloutState state)
    {
        if (state.Image is { } image && state.SourceChanged is { } handler)
        {
            DependencyPropertyDescriptor.FromProperty(Image.SourceProperty, typeof(Image))?.RemoveValueChanged(image, handler);
        }

        state.SourceChanged = null;
    }

    // A new picture may be of another size, or gone: the callout is drawn again at the last cursor position, and goes when there is no picture.
    private static void OnSourceChanged(Border callout)
    {
        var state = StateOf(callout);
        if (state.Owner is { } owner)
        {
            Update(owner, state.LastPoint);
        }
    }

    private static double CalloutSide(Border callout) =>
        double.IsFinite(callout.Width) && callout.Width > 0 ? callout.Width : DefaultCalloutSide;

    // The side of the area that the picture is drawn in: the callout without its border, so that what is seen is exactly Zoom times the pixels.
    private static double SurfaceSide(Border callout) =>
        Math.Max(1, CalloutSide(callout) - callout.BorderThickness.Left - callout.BorderThickness.Right);

    // A picture that left the window can no longer find the window, so the callout it last drew into is kept on the picture.
    private static Border? FindCallout(FrameworkElement picture) =>
        Window.GetWindow(picture)?.FindName(CalloutName) as Border ?? picture.GetValue(CalloutOfProperty) as Border;

    private static CalloutState StateOf(Border callout)
    {
        if (callout.GetValue(StateProperty) is not CalloutState state)
        {
            state = new CalloutState();
            callout.SetValue(StateProperty, state);
        }

        return state;
    }

    private static Image? FindImage(DependencyObject root)
    {
        if (root is Image image)
        {
            return image;
        }

        for (var index = 0; index < VisualTreeHelper.GetChildrenCount(root); index++)
        {
            if (FindImage(VisualTreeHelper.GetChild(root, index)) is { } found)
            {
                return found;
            }
        }

        return null;
    }

    // ---- wiring ----

    private static void OnIsEnabledChanged(DependencyObject element, DependencyPropertyChangedEventArgs eventArgs)
    {
        if (element is not FrameworkElement picture)
        {
            return;
        }

        picture.MouseMove -= OnMouseMove;
        picture.MouseLeave -= OnMouseLeave;
        picture.IsVisibleChanged -= OnIsVisibleChanged;
        picture.Unloaded -= OnUnloaded;
        if ((bool)eventArgs.NewValue)
        {
            picture.MouseMove += OnMouseMove;
            picture.MouseLeave += OnMouseLeave;
            picture.IsVisibleChanged += OnIsVisibleChanged;
            picture.Unloaded += OnUnloaded;
        }
        else
        {
            Release(picture);
        }
    }

    private static void OnMouseMove(object sender, MouseEventArgs eventArgs)
    {
        if (sender is FrameworkElement picture)
        {
            Update(picture, eventArgs.GetPosition(picture));
        }
    }

    private static void OnMouseLeave(object sender, MouseEventArgs eventArgs)
    {
        if (sender is FrameworkElement picture)
        {
            Release(picture);
        }
    }

    private static void OnIsVisibleChanged(object sender, DependencyPropertyChangedEventArgs eventArgs)
    {
        if (sender is FrameworkElement picture && !picture.IsVisible)
        {
            Release(picture);
        }
    }

    private static void OnUnloaded(object sender, RoutedEventArgs eventArgs)
    {
        if (sender is FrameworkElement picture)
        {
            Release(picture);
        }
    }

    private sealed class CalloutState
    {
        public FrameworkElement? Owner { get; set; }
        public Image? Image { get; set; }
        public VisualBrush? Brush { get; set; }
        public EventHandler? SourceChanged { get; set; }
        public Point LastPoint { get; set; }
    }
}
