using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.Hardware;

/// <summary>
/// The check that runs on a live frame before any image is made from it (Issue #351, stage 1).
/// The codec already checked the length, the start and end markers and the declared size. This reads the
/// size the JPEG itself names, from its header only, and compares it with the declared size. A JPEG that
/// names a large size is refused here, so an image decoder is never asked to allocate for it.
/// </summary>
internal static class WpdLiveFrameCheck
{
    /// <summary>The largest side, in pixels, of a live frame the screen accepts.</summary>
    public const int MaximumDimension = WpdCameraAgentProtocol.MaximumFrameDimension;

    /// <summary>
    /// Reads the width and height from the start-of-frame segment. Reads at most the bytes before the start of
    /// the scan. Returns false when the header is malformed, ends before a size is found or before the scan or
    /// the end of the image, or names a second start-of-frame segment before the scan (a decoder could take its
    /// size instead of the first one).
    /// </summary>
    public static bool TryReadJpegSize(ReadOnlySpan<byte> jpeg, out int width, out int height)
    {
        var accepted = ScanHeader(jpeg, out width, out height);
        if (!accepted)
        {
            width = 0;
            height = 0;
        }

        return accepted;
    }

    private static bool ScanHeader(ReadOnlySpan<byte> jpeg, out int width, out int height)
    {
        width = 0;
        height = 0;
        var found = false;
        if (jpeg.Length < 4 || jpeg[0] != 0xFF || jpeg[1] != 0xD8)
        {
            return false;
        }

        var index = 2;
        while (index < jpeg.Length)
        {
            if (jpeg[index] != 0xFF)
            {
                return false;
            }

            // Any number of 0xFF fill bytes may come before a marker code.
            while (index < jpeg.Length && jpeg[index] == 0xFF)
            {
                index++;
            }

            if (index >= jpeg.Length)
            {
                return false;
            }

            var marker = jpeg[index++];
            if (marker == 0x01 || marker is >= 0xD0 and <= 0xD8)
            {
                // Markers that carry no length.
                continue;
            }

            if (marker is 0xD9 or 0xDA)
            {
                // The image ended, or its data began. That is fine only when a size was named by then.
                return found;
            }

            if (index + 2 > jpeg.Length)
            {
                return false;
            }

            var segmentLength = (jpeg[index] << 8) | jpeg[index + 1];
            if (segmentLength < 2)
            {
                return false;
            }

            var isStartOfFrame = marker is >= 0xC0 and <= 0xCF and not 0xC4 and not 0xC8 and not 0xCC;
            if (isStartOfFrame)
            {
                if (found)
                {
                    // A second frame header before the scan: which size a decoder takes is not settled here.
                    return false;
                }

                // Length (2), precision (1), height (2), width (2).
                if (segmentLength < 8 || index + 7 > jpeg.Length)
                {
                    return false;
                }

                height = (jpeg[index + 3] << 8) | jpeg[index + 4];
                width = (jpeg[index + 5] << 8) | jpeg[index + 6];
                if (width <= 0 || height <= 0)
                {
                    return false;
                }

                found = true;
            }

            index += segmentLength;
        }

        return false;
    }

    /// <summary>
    /// True when the size the JPEG names equals the size the Agent declared and neither side is larger than
    /// <see cref="MaximumDimension"/>.
    /// </summary>
    public static bool IsConsistent(WpdFrameResult frame)
    {
        ArgumentNullException.ThrowIfNull(frame);
        if (frame.Width is < 1 or > MaximumDimension || frame.Height is < 1 or > MaximumDimension)
        {
            return false;
        }

        return TryReadJpegSize(frame.Jpeg, out var width, out var height) &&
            width == frame.Width && height == frame.Height;
    }
}
