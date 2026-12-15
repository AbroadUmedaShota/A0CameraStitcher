namespace A0CameraStitcher.M3.Foundation.Hardware;

// The type of the answer to the optional operation `compositeOverlap` of a0.camera-agent.wpd-dual.v3 (#454): for each row of the joined
// live picture, the columns that both cameras cover, for the band that a screen paints over that picture. It carries what the Agent said
// and nothing else: no S, no label, no plan and no summary of the rows. The checks that the answer decides alone are made by
// WpdCameraAgentProtocolV3Codec when the answer is read (the file WpdCameraAgentProtocolV3CompositeOverlap.cs). A screen paints the band
// only when PlacementSerial, Width, Height and SeamColumn are those of the picture it shows, and uses it for nothing else.

/// <summary>The answer to the operation <c>compositeOverlap</c>.</summary>
public sealed record WpdV3CompositeOverlap
{
    /// <summary>The number of the frame the overlap belongs to (1 to 2,147,483,647), with the meaning it has in <c>compositeFrame</c>.</summary>
    public required int FrameNumber { get; init; }

    /// <summary>The placement serial of the picture the overlap belongs to (0 to 2,147,483,647), as in <c>compositeFrame</c>.</summary>
    public required int PlacementSerial { get; init; }

    /// <summary>The width of the picture the overlap belongs to (1 to 1024).</summary>
    public required int Width { get; init; }

    /// <summary>The height of the picture the overlap belongs to (1 to 1024), which is also the number of rows of <see cref="First"/> and <see cref="End"/>.</summary>
    public required int Height { get; init; }

    /// <summary>The seam column of the picture the overlap belongs to (0 to <see cref="Width"/> - 1), as in <c>compositeFrame</c>.</summary>
    public required int SeamColumn { get; init; }

    /// <summary>For each row from the top, the first column that both cameras cover. 0 &lt;= First[y] &lt;= <see cref="SeamColumn"/>.</summary>
    public required IReadOnlyList<int> First { get; init; }

    /// <summary>For each row from the top, the column after the last one that both cameras cover. <see cref="SeamColumn"/> &lt; End[y] &lt;= <see cref="Width"/>.</summary>
    public required IReadOnlyList<int> End { get; init; }
}
