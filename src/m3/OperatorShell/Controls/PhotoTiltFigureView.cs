using System.Windows;
using System.Windows.Media;
using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.Controls;

/// <summary>
/// 写真から測った傾きの図の形（描く前の決め）。形は取り決めの <see cref="WpdV3PhotoTilt"/> の値だけから決め、
/// 角度や大きさの数は計算しない（向きは C++ が決めた矢印の8方向、長さは状態から2通り）。
/// 輪は2つで、内側の輪は「平行」、外側の輪は「補正できる範囲」の境を表す。
/// </summary>
internal enum PhotoTiltMark
{
    RingsOnly,
    Dot,
    Arrow,
}

/// <param name="Mark">輪だけ・点・矢印</param>
/// <param name="AngleDegrees">矢印の向き。上を 0 として時計回り（右が 90）。矢印だけ</param>
/// <param name="TipFraction">矢印の先の位置。0 が内側の輪、1 が外側の輪。矢印だけ</param>
/// <param name="FilledHead">矢の頭を塗る（補正できる範囲の外）</param>
/// <param name="Warning">注意の色で描く（補正できる範囲の外で、古くない時）</param>
/// <param name="Grey">灰色で描く（古い値）</param>
/// <param name="Dotted">輪を点線で描く（古い値）</param>
internal readonly record struct PhotoTiltShape(
    PhotoTiltMark Mark, double AngleDegrees, double TipFraction, bool FilledHead, bool Warning, bool Grey, bool Dotted)
{
    /// <summary>矢印の向きの単位ベクトル（x は右、y は下）。</summary>
    public (double X, double Y) Unit
    {
        get
        {
            var radians = AngleDegrees * Math.PI / 180.0;
            return (Math.Sin(radians), -Math.Cos(radians));
        }
    }
}

internal static class PhotoTiltFigureGeometry
{
    /// <summary>図を設計した大きさ。実際の大きさに合わせて同じ比で拡げ縮める。</summary>
    public const double DesignSize = 64;

    public const double OuterRadius = 28;
    public const double InnerRadius = 9;
    public const double DotRadius = 3;
    public const double HeadLength = 7;
    public const double HeadHalfWidth = 4;

    /// <summary>
    /// 矢の長さ。取り決めは傾きの数を渡さないので、「補正できる範囲の内」は2つの輪の中ほど、
    /// 「補正できる範囲の外」は外側の輪までにする（開発用の画面は傾きに比例させる）。
    /// </summary>
    public const double TiltedTipFraction = 0.5;

    public const double BeyondTipFraction = 1.0;

    public static PhotoTiltShape Of(WpdV3PhotoTilt tilt)
    {
        ArgumentNullException.ThrowIfNull(tilt);
        var old = tilt.Old;
        if (tilt.Figure == WpdV3PhotoTiltFigure.Dot)
        {
            return new PhotoTiltShape(PhotoTiltMark.Dot, 0, 0, false, false, old, old);
        }

        if (DirectionOf(tilt.Figure) is { } angle)
        {
            var beyond = tilt.State == WpdV3PhotoTiltState.Beyond;
            return new PhotoTiltShape(
                PhotoTiltMark.Arrow, angle, beyond ? BeyondTipFraction : TiltedTipFraction, beyond, beyond && !old, old, old);
        }

        return new PhotoTiltShape(PhotoTiltMark.RingsOnly, 0, 0, false, false, old, old);
    }

    /// <summary>矢印の8方向の角度（上が 0、時計回り）。矢印でなければ null。</summary>
    public static double? DirectionOf(WpdV3PhotoTiltFigure figure) => figure switch
    {
        WpdV3PhotoTiltFigure.ArrowUp => 0,
        WpdV3PhotoTiltFigure.ArrowUpRight => 45,
        WpdV3PhotoTiltFigure.ArrowRight => 90,
        WpdV3PhotoTiltFigure.ArrowDownRight => 135,
        WpdV3PhotoTiltFigure.ArrowDown => 180,
        WpdV3PhotoTiltFigure.ArrowDownLeft => 225,
        WpdV3PhotoTiltFigure.ArrowLeft => 270,
        WpdV3PhotoTiltFigure.ArrowUpLeft => 315,
        _ => null,
    };
}

/// <summary>
/// 水準器の行の、写真から測った傾きの図。カメラ用プログラムが決めた形（点・矢印の8方向・古い・状態）をそのまま描く。
/// 角度は計算せず、文も持たない（文はカメラ用プログラムの2行を別の欄が写す）。値が無い時（状態 none・refused）は輪だけを描く。
/// 表示だけの図で、撮影してよいかの判定にも合成にも使わない。
/// </summary>
public sealed class PhotoTiltFigureView : FrameworkElement
{
    public static readonly DependencyProperty TiltProperty = DependencyProperty.Register(
        nameof(Tilt),
        typeof(WpdV3PhotoTilt),
        typeof(PhotoTiltFigureView),
        new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.AffectsRender));

    public static readonly DependencyProperty MarkBrushProperty = DependencyProperty.Register(
        nameof(MarkBrush),
        typeof(Brush),
        typeof(PhotoTiltFigureView),
        new FrameworkPropertyMetadata(Brushes.Gainsboro, FrameworkPropertyMetadataOptions.AffectsRender));

    public static readonly DependencyProperty MutedBrushProperty = DependencyProperty.Register(
        nameof(MutedBrush),
        typeof(Brush),
        typeof(PhotoTiltFigureView),
        new FrameworkPropertyMetadata(Brushes.Gray, FrameworkPropertyMetadataOptions.AffectsRender));

    public static readonly DependencyProperty RingBrushProperty = DependencyProperty.Register(
        nameof(RingBrush),
        typeof(Brush),
        typeof(PhotoTiltFigureView),
        new FrameworkPropertyMetadata(Brushes.DimGray, FrameworkPropertyMetadataOptions.AffectsRender));

    public static readonly DependencyProperty CautionBrushProperty = DependencyProperty.Register(
        nameof(CautionBrush),
        typeof(Brush),
        typeof(PhotoTiltFigureView),
        new FrameworkPropertyMetadata(Brushes.Orange, FrameworkPropertyMetadataOptions.AffectsRender));

    public PhotoTiltFigureView() => IsHitTestVisible = false;

    public WpdV3PhotoTilt? Tilt
    {
        get => (WpdV3PhotoTilt?)GetValue(TiltProperty);
        set => SetValue(TiltProperty, value);
    }

    public Brush MarkBrush
    {
        get => (Brush)GetValue(MarkBrushProperty);
        set => SetValue(MarkBrushProperty, value);
    }

    public Brush MutedBrush
    {
        get => (Brush)GetValue(MutedBrushProperty);
        set => SetValue(MutedBrushProperty, value);
    }

    public Brush RingBrush
    {
        get => (Brush)GetValue(RingBrushProperty);
        set => SetValue(RingBrushProperty, value);
    }

    public Brush CautionBrush
    {
        get => (Brush)GetValue(CautionBrushProperty);
        set => SetValue(CautionBrushProperty, value);
    }

    protected override Size MeasureOverride(Size availableSize) =>
        new(Math.Min(PhotoTiltFigureGeometry.DesignSize, availableSize.Width),
            Math.Min(PhotoTiltFigureGeometry.DesignSize, availableSize.Height));

    protected override void OnRender(DrawingContext drawingContext)
    {
        var tilt = Tilt;
        if (tilt is null || ActualWidth <= 0 || ActualHeight <= 0)
        {
            return;
        }

        var shape = PhotoTiltFigureGeometry.Of(tilt);
        var scale = Math.Min(ActualWidth, ActualHeight) / PhotoTiltFigureGeometry.DesignSize;
        var center = new Point(ActualWidth / 2, ActualHeight / 2);

        // 点線の点は、線の端が丸くないと長さ 0 の線になって見えない。
        var ringPen = new Pen(RingBrush, 1) { DashStyle = shape.Dotted ? DashStyles.Dot : DashStyles.Solid, DashCap = PenLineCap.Round };
        ringPen.Freeze();
        var outer = PhotoTiltFigureGeometry.OuterRadius * scale;
        var inner = PhotoTiltFigureGeometry.InnerRadius * scale;
        drawingContext.DrawEllipse(null, ringPen, center, outer, outer);
        drawingContext.DrawEllipse(null, ringPen, center, inner, inner);

        var mark = shape.Warning ? CautionBrush : shape.Grey ? MutedBrush : MarkBrush;
        if (shape.Mark == PhotoTiltMark.Dot)
        {
            var dot = PhotoTiltFigureGeometry.DotRadius * scale;
            drawingContext.DrawEllipse(mark, null, center, dot, dot);
            return;
        }

        if (shape.Mark != PhotoTiltMark.Arrow)
        {
            return;
        }

        var (unitX, unitY) = shape.Unit;
        var length = inner + shape.TipFraction * (outer - inner);
        var tip = new Point(center.X + unitX * length, center.Y + unitY * length);
        var markPen = new Pen(mark, 1.5) { StartLineCap = PenLineCap.Round, EndLineCap = PenLineCap.Round, LineJoin = PenLineJoin.Round };
        markPen.Freeze();
        drawingContext.DrawLine(markPen, center, tip);

        var headLength = PhotoTiltFigureGeometry.HeadLength * scale;
        var headHalf = PhotoTiltFigureGeometry.HeadHalfWidth * scale;
        var back = new Point(tip.X - unitX * headLength, tip.Y - unitY * headLength);
        var left = new Point(back.X - unitY * headHalf, back.Y + unitX * headHalf);
        var right = new Point(back.X + unitY * headHalf, back.Y - unitX * headHalf);
        var head = new StreamGeometry();
        using (var context = head.Open())
        {
            // 塗る頭は閉じた三角形、塗らない頭は先を挟む2本の線。
            context.BeginFigure(left, shape.FilledHead, shape.FilledHead);
            context.LineTo(tip, true, true);
            context.LineTo(right, true, true);
        }

        head.Freeze();
        drawingContext.DrawGeometry(shape.FilledHead ? mark : null, markPen, head);
    }
}
