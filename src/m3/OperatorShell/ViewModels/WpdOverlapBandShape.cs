using System.Windows;
using System.Windows.Media;
using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>
/// The shape of the band that the capture screen paints over the joined live picture (#454), made from the answer of
/// <c>compositeOverlap</c>. The points are in the pixels of the joined picture's JPEG, the coordinates of the grid that holds the picture, so
/// the window size, the DPI and the zoom do not change them. Row y of the answer covers the columns [first[y], end[y]) of the pixel row
/// [y, y + 1): the left edge goes down the picture and the right edge goes back up, and every row is one pixel high. The shape is for
/// painting only: it is not saved, exported, logged or shown as a number, and nothing is computed from it.
/// </summary>
internal sealed class WpdOverlapBandShape
{
    private readonly WpdV3CompositeOverlap _source;

    private WpdOverlapBandShape(WpdV3CompositeOverlap source, PointCollection polygon, PointCollection leftEdge, PointCollection rightEdge)
    {
        _source = source;
        Polygon = polygon;
        LeftEdge = leftEdge;
        RightEdge = rightEdge;
    }

    /// <summary>The closed outline of the band: the left edge from the top to the bottom, then the right edge from the bottom to the top. Frozen.</summary>
    public PointCollection Polygon { get; }

    /// <summary>The left edge of the band from the top to the bottom. Frozen.</summary>
    public PointCollection LeftEdge { get; }

    /// <summary>The right edge of the band from the top to the bottom. Frozen.</summary>
    public PointCollection RightEdge { get; }

    public static WpdOverlapBandShape Create(WpdV3CompositeOverlap answer)
    {
        var height = answer.Height;
        var left = new PointCollection(height * 2);
        var right = new PointCollection(height * 2);
        var polygon = new PointCollection(height * 4);
        for (var row = 0; row < height; row++)
        {
            left.Add(new Point(answer.First[row], row));
            left.Add(new Point(answer.First[row], row + 1));
            right.Add(new Point(answer.End[row], row));
            right.Add(new Point(answer.End[row], row + 1));
        }

        foreach (var point in left)
            polygon.Add(point);
        for (var index = right.Count - 1; index >= 0; index--)
            polygon.Add(right[index]);

        left.Freeze();
        right.Freeze();
        polygon.Freeze();
        return new WpdOverlapBandShape(answer, polygon, left, right);
    }

    /// <summary>
    /// True when <paramref name="answer"/> has the same rows, size and seam column as the answer this shape was made from, so that the
    /// shape is kept and no new points are made. The number of the frame is not part of the shape.
    /// </summary>
    public bool IsShapeOf(WpdV3CompositeOverlap answer) =>
        answer.Width == _source.Width && answer.Height == _source.Height && answer.SeamColumn == _source.SeamColumn &&
        answer.First.SequenceEqual(_source.First) && answer.End.SequenceEqual(_source.End);
}
