using System.Security.Cryptography;

namespace A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// Reads the two pictures of a calibration outcome (the sample composite and the crops around the seam) that the Agent
/// checked and put down. The place is the one the Agent writes to: <c>operator-wpd\pairs\&lt;runId&gt;\recalibration</c> under
/// the application's own folder, with <c>review\uncalibrated-review.jpg</c> for the sample and <c>seam-crops.png</c> for the
/// crops. A picture is handed on only after the file's length and SHA-256 are the ones the outcome named, read from the
/// same open stream that is hashed (the stream keeps writers out while it is read). Nothing is written, moved or
/// deleted here. Anything that does not check out (a name of a bad form, a path outside the folder, a link or reparse
/// point on the way, a file that is not a regular file, a size or a digest that differs, a file that is not there) gives
/// no picture and no reason: the screen then shows the Agent's own words only.
/// </summary>
internal sealed class WpdCalibrationImageFiles
{
    /// <summary>The most a picture may hold. A larger file is not opened.</summary>
    internal const int MaximumImageBytes = WpdPairReviewFiles.MaximumImageBytes;

    internal const string RecalibrationFolderName = "recalibration";
    internal const string SampleFileName = "uncalibrated-review.jpg";
    internal const string SampleFolderName = "review";
    internal const string SeamCropsFileName = "seam-crops.png";

    private readonly string _root;

    internal static WpdCalibrationImageFiles ForKnownFolder() =>
        new(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData));

    internal WpdCalibrationImageFiles(string localApplicationData)
    {
        var app = WpdPairReviewFiles.Under(WpdPairReviewFiles.FixedLocalPath(localApplicationData), "A0CameraStitcher");
        _root = WpdPairReviewFiles.Under(app, "operator-wpd");
    }

    /// <summary>The path of a picture under the pairs folder, from the run and the part. Throws for a run of a bad form.</summary>
    internal string PathOf(string runId, WpdV4OutcomePart part)
    {
        if (!WpdCameraAgentProtocolV4Codec.IsValidRunId(runId))
        {
            throw new InvalidDataException("The calibration run identity is invalid.");
        }

        var run = WpdPairReviewFiles.Under(_root, "pairs", runId, RecalibrationFolderName);
        return part switch
        {
            WpdV4OutcomePart.Sample => WpdPairReviewFiles.Under(run, SampleFolderName, SampleFileName),
            WpdV4OutcomePart.SeamCrops => WpdPairReviewFiles.Under(run, SeamCropsFileName),
            _ => throw new InvalidDataException("The calibration picture is unknown."),
        };
    }

    /// <summary>
    /// The bytes of the picture the outcome names, or null when the file does not check out. Cancelling the token ends
    /// the read with the cancellation, not with null.
    /// </summary>
    internal async Task<byte[]?> ReadVerifiedAsync(string runId, WpdV4OutcomeImage image, CancellationToken token)
    {
        ArgumentNullException.ThrowIfNull(image);
        try
        {
            if (!WpdCameraAgentProtocolV4Codec.IsValidSha256(image.Sha256) || image.Bytes <= 0 || image.Bytes > MaximumImageBytes)
            {
                return null;
            }

            var path = PathOf(runId, image.Part);
            WpdPairReviewFiles.CheckDirectoryChain(_root);
            WpdPairReviewFiles.CheckDirectoryChain(Path.GetDirectoryName(path)!);
            CheckRegularFile(path);
            token.ThrowIfCancellationRequested();
            await using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, 81920,
                FileOptions.Asynchronous | FileOptions.SequentialScan);

            // The directory chain and the file are looked at again once the stream holds the file.
            WpdPairReviewFiles.CheckDirectoryChain(Path.GetDirectoryName(path)!);
            CheckRegularFile(path);
            if (stream.Length != image.Bytes)
            {
                return null;
            }

            var digest = Convert.ToHexString(await SHA256.HashDataAsync(stream, token).ConfigureAwait(false));
            if (!string.Equals(digest, image.Sha256, StringComparison.OrdinalIgnoreCase))
            {
                return null;
            }

            stream.Position = 0;
            var bytes = new byte[image.Bytes];
            await stream.ReadExactlyAsync(bytes, token).ConfigureAwait(false);
            return bytes;
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException or InvalidDataException
                                              or ArgumentException or NotSupportedException)
        {
            return null;
        }
    }

    private static void CheckRegularFile(string path)
    {
        if ((File.GetAttributes(path) & (FileAttributes.ReparsePoint | FileAttributes.Directory | FileAttributes.Device)) != 0)
        {
            throw new IOException("A calibration picture is not a regular file.");
        }
    }
}
