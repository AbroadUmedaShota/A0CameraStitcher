using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.Controls;

/// <summary>
/// 水準器の行の、写真から測った傾きの図（<see cref="PhotoTiltFigureView"/>）の約束。
/// 形は取り決めの値（状態・図・古い）だけから決まり、角度や長さの数をWPFで計算しない事、値が無い時は輪だけを描く事、
/// 矢印の8方向と注意の色・灰色・点線の輪が仕様どおりに描かれる事を、窓なしの絵で見る。カメラも窓も使わない。
/// </summary>
internal static class PhotoTiltFigureContracts
{
    private const int Size = 64;
    private const int Center = Size / 2;

    private static readonly Color MarkColor = Color.FromRgb(255, 255, 255);
    private static readonly Color MutedColor = Color.FromRgb(128, 128, 128);
    private static readonly Color RingColor = Color.FromRgb(0, 0, 255);
    private static readonly Color CautionColor = Color.FromRgb(255, 165, 0);

    private static readonly (WpdV3PhotoTiltFigure Figure, double Angle)[] Arrows =
    [
        (WpdV3PhotoTiltFigure.ArrowUp, 0),
        (WpdV3PhotoTiltFigure.ArrowUpRight, 45),
        (WpdV3PhotoTiltFigure.ArrowRight, 90),
        (WpdV3PhotoTiltFigure.ArrowDownRight, 135),
        (WpdV3PhotoTiltFigure.ArrowDown, 180),
        (WpdV3PhotoTiltFigure.ArrowDownLeft, 225),
        (WpdV3PhotoTiltFigure.ArrowLeft, 270),
        (WpdV3PhotoTiltFigure.ArrowUpLeft, 315),
    ];

    private static WpdV3PhotoTilt Tilt(WpdV3PhotoTiltState state, WpdV3PhotoTiltFigure figure, bool old = false) =>
        new()
        {
            State = state,
            Figure = figure,
            Old = old,
            Text = state == WpdV3PhotoTiltState.None ? Array.Empty<string>() : new[] { "傾き: 値の行", "値の説明の行" },
        };

    /// <summary>形の決め。数を計算せず、取り決めの値から決まる。</summary>
    public static void RunGeometry()
    {
        foreach (var (figure, angle) in Arrows)
        {
            Check.Equal(angle, PhotoTiltFigureGeometry.DirectionOf(figure) ?? double.NaN);

            var tilted = PhotoTiltFigureGeometry.Of(Tilt(WpdV3PhotoTiltState.Tilted, figure));
            Check.True(
                tilted.Mark == PhotoTiltMark.Arrow && tilted.AngleDegrees == angle &&
                tilted.TipFraction == PhotoTiltFigureGeometry.TiltedTipFraction && !tilted.FilledHead && !tilted.Warning && !tilted.Grey && !tilted.Dotted,
                $"A tilted value is an open arrow between the rings ({figure}).");

            var beyond = PhotoTiltFigureGeometry.Of(Tilt(WpdV3PhotoTiltState.Beyond, figure));
            Check.True(
                beyond.Mark == PhotoTiltMark.Arrow && beyond.AngleDegrees == angle && beyond.TipFraction == PhotoTiltFigureGeometry.BeyondTipFraction &&
                beyond.FilledHead && beyond.Warning && !beyond.Grey && !beyond.Dotted,
                $"A value beyond the range is a filled arrow to the outer ring in the caution colour ({figure}).");

            var old = PhotoTiltFigureGeometry.Of(Tilt(WpdV3PhotoTiltState.Beyond, figure, old: true));
            Check.True(
                old.Mark == PhotoTiltMark.Arrow && old.FilledHead && !old.Warning && old.Grey && old.Dotted,
                $"An old value is grey with dotted rings, also beyond the range ({figure}).");

            var (x, y) = tilted.Unit;
            var radians = angle * Math.PI / 180.0;
            Check.True(
                Math.Abs(x - Math.Sin(radians)) < 1e-12 && Math.Abs(y + Math.Cos(radians)) < 1e-12 && Math.Abs(Math.Sqrt(x * x + y * y) - 1) < 1e-12,
                $"The arrow points to its side of the picture, with a unit length ({figure}).");
        }

        var up = PhotoTiltFigureGeometry.Of(Tilt(WpdV3PhotoTiltState.Tilted, WpdV3PhotoTiltFigure.ArrowUp)).Unit;
        var right = PhotoTiltFigureGeometry.Of(Tilt(WpdV3PhotoTiltState.Tilted, WpdV3PhotoTiltFigure.ArrowRight)).Unit;
        Check.True(Math.Abs(up.X) < 1e-12 && Math.Abs(up.Y + 1) < 1e-12, "Up is toward the top of the picture.");
        Check.True(Math.Abs(right.X - 1) < 1e-12 && Math.Abs(right.Y) < 1e-12, "Right is toward the right of the picture.");

        var dot = PhotoTiltFigureGeometry.Of(Tilt(WpdV3PhotoTiltState.Parallel, WpdV3PhotoTiltFigure.Dot));
        Check.True(dot.Mark == PhotoTiltMark.Dot && !dot.Grey && !dot.Dotted && !dot.Warning, "Parallel is a dot.");
        var oldDot = PhotoTiltFigureGeometry.Of(Tilt(WpdV3PhotoTiltState.Parallel, WpdV3PhotoTiltFigure.Dot, old: true));
        Check.True(oldDot.Mark == PhotoTiltMark.Dot && oldDot.Grey && oldDot.Dotted, "An old parallel value is a grey dot with dotted rings.");
        foreach (var state in new[] { WpdV3PhotoTiltState.None, WpdV3PhotoTiltState.Refused })
        {
            var rings = PhotoTiltFigureGeometry.Of(Tilt(state, WpdV3PhotoTiltFigure.None));
            Check.True(rings.Mark == PhotoTiltMark.RingsOnly && !rings.Warning && !rings.Grey && !rings.Dotted, $"No value is the rings only ({state}).");
        }

        Check.True(PhotoTiltFigureGeometry.DirectionOf(WpdV3PhotoTiltFigure.Dot) is null && PhotoTiltFigureGeometry.DirectionOf(WpdV3PhotoTiltFigure.None) is null,
            "A dot and no figure have no direction.");
        Check.True(PhotoTiltFigureGeometry.InnerRadius < PhotoTiltFigureGeometry.OuterRadius && PhotoTiltFigureGeometry.OuterRadius * 2 < PhotoTiltFigureGeometry.DesignSize,
            "The two rings fit in the figure.");
        Check.Throws<ArgumentNullException>(() => PhotoTiltFigureGeometry.Of(null!));
    }

    /// <summary>描く事。窓なしで、決まった色の筆で小さな絵にして、色のある画素の場所を見る。</summary>
    public static void RunRender()
    {
        // No tilt: nothing at all is drawn.
        Check.True(Render(null).Count((_, _) => true, minimumAlpha: 1) == 0, "No tilt draws nothing.");

        // No value, a refusal: the rings only, never a mark.
        foreach (var state in new[] { WpdV3PhotoTiltState.None, WpdV3PhotoTiltState.Refused })
        {
            var picture = Render(Tilt(state, WpdV3PhotoTiltFigure.None));
            Check.True(picture.Count(IsRing, 20) > 100, $"The rings are drawn ({state}).");
            Check.True(picture.Count(IsMark, 100) == 0 && picture.Count(IsMuted, 100) == 0 && picture.Count(IsCaution, 100) == 0, $"No mark without a value ({state}).");
        }

        // Parallel: a dot at the middle, inside the inner ring.
        var dot = Render(Tilt(WpdV3PhotoTiltState.Parallel, WpdV3PhotoTiltFigure.Dot));
        Check.True(dot.Count(IsMark, 100) > 5 && dot.Count((x, y, pixel) => IsMark(x, y, pixel) && Distance(x, y) > 5, 100) == 0 &&
            dot.Count(IsMuted, 100) == 0 && dot.Count(IsCaution, 100) == 0, "A parallel value is a white dot at the middle.");

        // The eight arrows: each points to its side, from the middle, and stays inside the outer ring.
        var ringFresh = 0;
        foreach (var (figure, angle) in Arrows)
        {
            var picture = Render(Tilt(WpdV3PhotoTiltState.Tilted, figure));
            var unitX = Math.Sin(angle * Math.PI / 180.0);
            var unitY = -Math.Cos(angle * Math.PI / 180.0);
            var points = picture.Points(IsMark, 100);
            Check.True(points.Count > 15, $"The arrow of {figure} is drawn.");
            var meanX = points.Average(point => point.X) - Center;
            var meanY = points.Average(point => point.Y) - Center;
            var length = Math.Sqrt(meanX * meanX + meanY * meanY);
            Check.True(length > 4 && (meanX * unitX + meanY * unitY) / length > 0.9, $"The arrow of {figure} points to its side.");
            Check.True(points.All(point => Distance(point.X, point.Y) <= PhotoTiltFigureGeometry.OuterRadius), $"The arrow of {figure} stays inside the outer ring.");
            Check.True(picture.Count(IsMuted, 100) == 0 && picture.Count(IsCaution, 100) == 0, $"A tilted value is white ({figure}).");
            if (figure == WpdV3PhotoTiltFigure.ArrowDown)
            {
                ringFresh = picture.Count(IsRing, 20);
            }
        }

        // Beyond the range: the caution colour, the head at the outer ring, nothing past it.
        var beyond = Render(Tilt(WpdV3PhotoTiltState.Beyond, WpdV3PhotoTiltFigure.ArrowRight));
        var beyondPoints = beyond.Points(IsCaution, 100);
        Check.True(beyondPoints.Count > 15 && beyond.Count(IsMark, 100) == 0 && beyond.Count(IsMuted, 100) == 0, "A value beyond the range is drawn in the caution colour only.");
        Check.True(beyondPoints.Max(point => point.X) >= Center + PhotoTiltFigureGeometry.OuterRadius - 3 &&
            beyondPoints.Max(point => point.X) <= Center + PhotoTiltFigureGeometry.OuterRadius + 2, "The head of a value beyond the range is at the outer ring.");
        var tiltedRight = Render(Tilt(WpdV3PhotoTiltState.Tilted, WpdV3PhotoTiltFigure.ArrowRight)).Points(IsMark, 100);
        Check.True(tiltedRight.Max(point => point.X) < Center + PhotoTiltFigureGeometry.OuterRadius - 6, "A tilted value stops between the rings.");

        // Old: grey and dotted, no caution colour even beyond the range, no white.
        var old = Render(Tilt(WpdV3PhotoTiltState.Beyond, WpdV3PhotoTiltFigure.ArrowRight, old: true));
        Check.True(old.Count(IsMuted, 100) > 15 && old.Count(IsCaution, 100) == 0 && old.Count(IsMark, 100) == 0, "An old value is grey, never the caution colour.");
        var ringOld = old.Count(IsRing, 20);
        Check.True(ringOld > 20 && ringOld < ringFresh, "The rings of an old value are dotted: visible, and fewer pixels than solid rings.");
    }

    private static double Distance(int x, int y) => Math.Sqrt((x - Center) * (x - Center) + (y - Center) * (y - Center));

    private static bool IsMark(int x, int y, Pixel pixel) => pixel.Near(MarkColor);

    private static bool IsMuted(int x, int y, Pixel pixel) => pixel.Near(MutedColor);

    private static bool IsRing(int x, int y, Pixel pixel) => pixel.Near(RingColor);

    private static bool IsCaution(int x, int y, Pixel pixel) => pixel.Near(CautionColor);

    private static Picture Render(WpdV3PhotoTilt? tilt)
    {
        var view = new PhotoTiltFigureView
        {
            Width = Size,
            Height = Size,
            Tilt = tilt,
            MarkBrush = Frozen(MarkColor),
            MutedBrush = Frozen(MutedColor),
            RingBrush = Frozen(RingColor),
            CautionBrush = Frozen(CautionColor),
        };
        view.Measure(new Size(Size, Size));
        view.Arrange(new Rect(0, 0, Size, Size));
        view.UpdateLayout();
        var bitmap = new RenderTargetBitmap(Size, Size, 96, 96, PixelFormats.Pbgra32);
        bitmap.Render(view);
        var pixels = new byte[Size * Size * 4];
        bitmap.CopyPixels(pixels, Size * 4, 0);
        return new Picture(pixels);
    }

    private static SolidColorBrush Frozen(Color color)
    {
        var brush = new SolidColorBrush(color);
        brush.Freeze();
        return brush;
    }

    private readonly record struct Pixel(int Alpha, int Red, int Green, int Blue)
    {
        /// <summary>透明度を戻した色が、その色に近い（半透明の縁の画素は <see cref="Picture"/> の下限の透明度で外す）。</summary>
        public bool Near(Color color) =>
            Math.Abs(Red - color.R) <= 40 && Math.Abs(Green - color.G) <= 40 && Math.Abs(Blue - color.B) <= 40;
    }

    private sealed class Picture(byte[] pixels)
    {
        public Pixel At(int x, int y)
        {
            var offset = (y * Size + x) * 4;
            var alpha = pixels[offset + 3];
            if (alpha == 0)
            {
                return new Pixel(0, 0, 0, 0);
            }

            // Pbgra32: the colour is multiplied by the opacity.
            return new Pixel(
                alpha,
                Math.Min(255, pixels[offset + 2] * 255 / alpha),
                Math.Min(255, pixels[offset + 1] * 255 / alpha),
                Math.Min(255, pixels[offset] * 255 / alpha));
        }

        /// <summary>透明度が <paramref name="minimumAlpha"/> 以上で、色が <paramref name="match"/> に当たる画素の数。</summary>
        public int Count(Func<int, int, Pixel, bool> match, int minimumAlpha) => Points(match, minimumAlpha).Count;

        public int Count(Func<int, int, bool> any, int minimumAlpha)
        {
            var count = 0;
            for (var y = 0; y < Size; y++)
            {
                for (var x = 0; x < Size; x++)
                {
                    if (At(x, y).Alpha >= minimumAlpha && any(x, y))
                    {
                        count++;
                    }
                }
            }

            return count;
        }

        public List<(int X, int Y)> Points(Func<int, int, Pixel, bool> match, int minimumAlpha)
        {
            var points = new List<(int X, int Y)>();
            for (var y = 0; y < Size; y++)
            {
                for (var x = 0; x < Size; x++)
                {
                    var pixel = At(x, y);
                    if (pixel.Alpha >= minimumAlpha && match(x, y, pixel))
                    {
                        points.Add((x, y));
                    }
                }
            }

            return points;
        }
    }
}
