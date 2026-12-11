using System.Windows;

namespace A0CameraStitcher.M3.OperatorShell;

/// <summary>
/// Sizes the root canvas of <see cref="MainWindow"/> from the room the window gives it. The canvas is laid out in
/// 1920x1080 units and scaled uniformly into the window; so that a window that is not 16:9 shows no band, the canvas
/// itself takes the window's aspect ratio instead. The axis that is short for the window keeps its design length, so
/// type and buttons keep the size they have always had for that window, and the other axis grows to hold more picture.
/// This holds no window and no layout: it only turns two lengths into two lengths.
/// </summary>
internal static class RootCanvasSizing
{
    /// <summary>The design width of the canvas, in layout units.</summary>
    internal const double DesignWidth = 1920;

    /// <summary>The design height of the canvas, in layout units.</summary>
    internal const double DesignHeight = 1080;

    /// <summary>The widest aspect ratio (width over height) the canvas follows. Beyond it the uniform scaling leaves a band.</summary>
    internal const double MaximumAspect = 4.0;

    /// <summary>The narrowest aspect ratio (width over height) the canvas follows. Beyond it the uniform scaling leaves a band.</summary>
    internal const double MinimumAspect = 0.5;

    private const double DesignAspect = DesignWidth / DesignHeight;

    /// <summary>The canvas as it was designed, and the answer when the window gives no usable size.</summary>
    internal static Size Design { get; } = new(DesignWidth, DesignHeight);

    /// <summary>
    /// The canvas size for a window whose content area is <paramref name="availableWidth"/> by <paramref name="availableHeight"/>.
    /// <list type="bullet">
    /// <item>16:9 gives 1920x1080 and not one unit more or less.</item>
    /// <item>Wider than 16:9 keeps the height 1080 and takes the width 1080 times the ratio.</item>
    /// <item>Narrower than 16:9 keeps the width 1920 and takes the height 1920 over the ratio.</item>
    /// <item>A length that is zero, negative, NaN or infinite (a window not laid out yet, a collapsed or minimized window) gives the
    /// design size, so the canvas never collapses and a size that comes later puts it right.</item>
    /// <item>The ratio is held between <see cref="MinimumAspect"/> and <see cref="MaximumAspect"/>, so that an extremely long or
    /// extremely tall window cannot ask for an absurd canvas. Past those limits the uniform scaling of the window leaves room on
    /// the sides that are left over, in the canvas's own colour.</item>
    /// <item>The grown length is rounded to a whole unit. The layout rounds the canvas to whole device pixels anyway (the window sets
    /// UseLayoutRounding), so the whole unit is what the scaling sees, the answer does not depend on that rounding and does not
    /// wander by a fraction while the window is dragged. Scaled uniformly into the window, the canvas then leaves under one unit of
    /// itself on the axis it does not fill: under one pixel of the window while the canvas is shown at its design size or smaller,
    /// and a pixel or two on a larger display. The window paints the room behind the canvas in the canvas's own colour, so that this
    /// remainder is never a line of another colour. The same rounding takes 16:9, whose product is 1919.9999999999998 in floating
    /// point, to exactly 1920.</item>
    /// </list>
    /// </summary>
    internal static Size For(double availableWidth, double availableHeight)
    {
        if (!double.IsFinite(availableWidth) || !double.IsFinite(availableHeight) || !(availableWidth > 0) || !(availableHeight > 0))
        {
            return Design;
        }

        var aspect = Math.Clamp(availableWidth / availableHeight, MinimumAspect, MaximumAspect);
        return aspect >= DesignAspect
            ? new Size(Math.Round(DesignHeight * aspect, MidpointRounding.AwayFromZero), DesignHeight)
            : new Size(DesignWidth, Math.Round(DesignWidth / aspect, MidpointRounding.AwayFromZero));
    }
}
