using System.Text.Json;

namespace A0CameraStitcher.M3.Foundation.Hardware;

// The optional operation `compositeOverlap` of a0.camera-agent.wpd-dual.v3 (#454): for each row of the joined live picture, the columns that
// both cameras cover, for the band that a screen paints over that picture. It has no press and takes no field. The names of the operation
// and of the result code are with the other names of the agreement in WpdCameraAgentProtocolV3.cs; the writer of the request and the
// reader of the answer are here.
//
// The reader makes the checks that the answer decides alone: exactly the seven fields, integers, the ranges of compositeFrame for the
// number of the frame, the placement serial, the size and the seam column, two arrays whose length is the height (checked before any
// entry is read), and in every row 0 <= first <= seamColumn < end <= width. A violation names the rule and never a value of the answer:
// the sentences below are fixed. Whether the answer belongs to the picture on the screen is the screen's to decide from the answer of
// `compositeFrame`.

public static partial class WpdCameraAgentProtocolV3Codec
{
    /// <summary>The overlap of the joined live picture of an Agent built with it (#454). Takes no field.</summary>
    public static string CreateCompositeOverlapRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV3.Operations.CompositeOverlap, static _ => { });

    /// <summary>
    /// Reads the answer to <c>compositeOverlap</c> (#454). An Agent built without it refuses with <c>UnsupportedOperation</c>, which is
    /// returned as a refusal: the app then paints no band. An answer that breaks one rule is a violation, and no part of it is handed on.
    /// </summary>
    public static WpdV3Reply<WpdV3CompositeOverlap> DeserializeCompositeOverlapResponse(string json, string expectedRequestId)
    {
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3CompositeOverlap>.Refused(ReadRefusal(envelope, CompositeFrameRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.CompositeOverlap);
        return WpdV3Reply<WpdV3CompositeOverlap>.Accepted(ReadCompositeOverlap(envelope.Payload));
    }

    private static WpdV3CompositeOverlap ReadCompositeOverlap(JsonElement element)
    {
        var fields = ReadExactObject(
            element, "frameNumber", "placementSerial", "width", "height", "seamColumn", "first", "end");
        var frameNumber = ReadInt(fields["frameNumber"], "frameNumber");
        var placementSerial = ReadInt(fields["placementSerial"], "placementSerial");
        var width = ReadInt(fields["width"], "width");
        var height = ReadInt(fields["height"], "height");
        var seamColumn = ReadInt(fields["seamColumn"], "seamColumn");
        const int Maximum = WpdCameraAgentProtocolV3.MaximumCompositeFrameDimension;
        if (frameNumber < 1 || placementSerial < 0 ||
            width < 1 || width > Maximum ||
            height < 1 || height > Maximum)
        {
            throw Violation("InvalidPayload", "The frame number, placement serial or size of the overlap is outside the agreed range.");
        }

        if (seamColumn < 0 || seamColumn >= width)
        {
            throw Violation("InvalidPayload", "The seam column is outside the composite picture.");
        }

        var first = ReadOverlapColumns(fields["first"], "first", height);
        var end = ReadOverlapColumns(fields["end"], "end", height);
        for (var row = 0; row < height; row++)
        {
            if (first[row] < 0 || first[row] > seamColumn || end[row] <= seamColumn || end[row] > width)
            {
                throw Violation("InvalidPayload", "A row of the overlap does not satisfy 0 <= first <= seam column < end <= width.");
            }
        }

        return new WpdV3CompositeOverlap
        {
            FrameNumber = frameNumber,
            PlacementSerial = placementSerial,
            Width = width,
            Height = height,
            SeamColumn = seamColumn,
            First = first,
            End = end,
        };
    }

    // The length is compared with the height before the first entry is read, so that an array of any other length is never walked.
    private static int[] ReadOverlapColumns(JsonElement element, string name, int height)
    {
        if (element.ValueKind != JsonValueKind.Array)
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, $"The field '{name}' is not an array.");
        }

        if (element.GetArrayLength() != height)
        {
            throw Violation("InvalidPayload", $"The field '{name}' does not have one entry for each row of the picture.");
        }

        var columns = new int[height];
        var row = 0;
        foreach (var entry in element.EnumerateArray())
        {
            columns[row++] = ReadInt(entry, name);
        }

        return columns;
    }
}
