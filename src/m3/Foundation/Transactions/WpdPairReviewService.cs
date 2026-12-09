using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.Foundation.Storage;

namespace A0CameraStitcher.M3.Foundation;

// WPD pair confirmation metadata lives beside, and separately from, Agent evidence.
internal sealed class WpdPairReviewService
{
    private readonly FileOperatorReviewStore _store;
    private readonly WpdPairReviewFiles _files;

    internal static WpdPairReviewService ForKnownFolder() =>
        new(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData));

    internal WpdPairReviewService(string localApplicationData)
    {
        var app = WpdPairReviewFiles.Under(WpdPairReviewFiles.FixedLocalPath(localApplicationData), "A0CameraStitcher");
        _files = new(WpdPairReviewFiles.Under(app, "operator-wpd"));
        _store = FileOperatorReviewStore.ForWpdPairReviews(WpdPairReviewFiles.Under(app, "operator-wpd-review"));
    }

    internal async Task<WpdPairReview> OpenAsync(WpdV3CaptureResult result, CancellationToken token = default)
    {
        ArgumentNullException.ThrowIfNull(result);
        var metadata = WpdPairReviewMetadata.FromResult(result);
        using var images = await _files.VerifyAsync(result.RunId, metadata, token).ConfigureAwait(false);
        var record = await GetOrCreatePendingAsync(result.RunId, metadata, token).ConfigureAwait(false);
        return new WpdPairReview(record, await images.ReadCompositeAsync(token).ConfigureAwait(false));
    }

    // The one original of a capture of one camera (#351). It is read only after its length and SHA-256 match the Agent's facts,
    // and no review record is made: there is nothing to accept or export for a single picture.
    internal async Task<byte[]> ReadOneOriginalAsync(string runId, WpdPairReviewImage image, CancellationToken token = default)
    {
        ArgumentNullException.ThrowIfNull(image);
        using var lease = await _files.VerifyOriginalAsync(runId, image, token).ConfigureAwait(false);
        return await lease.ReadAsync(token).ConfigureAwait(false);
    }

    private async Task<OperatorReviewRecord> GetOrCreatePendingAsync(string runId, WpdPairReviewMetadata metadata, CancellationToken token)
    {
        try
        {
            var existing = await _store.ReadWpdPairAsync(runId, token).ConfigureAwait(false);
            if (!metadata.SameAs(existing.WpdPair))
                throw new InvalidDataException("The current capture does not match its review record.");
            return existing;
        }
        catch (FileNotFoundException) { }
        catch (DirectoryNotFoundException) { }

        var pending = new OperatorReviewRecord
        {
            Version = 2,
            CaptureRoute = "WpdDual",
            ResultId = runId,
            TransactionId = runId,
            ReviewKind = "UnconfirmedPair",
            State = "Pending",
            UpdatedAtUtc = DateTimeOffset.UtcNow,
            WpdPair = metadata
        };
        await _store.SaveAsync(pending, token).ConfigureAwait(false);
        return pending;
    }

    internal async Task<OperatorReviewRecord> AcceptAsync(OperatorReviewRecord displayed, CancellationToken token = default)
    {
        var metadata = displayed.WpdPair ?? throw new InvalidDataException("A WPD pair must be verified before acceptance.");
        using var images = await _files.VerifyAsync(displayed.ResultId, metadata, token).ConfigureAwait(false);
        return await _store.AcceptPendingAsync(displayed, token).ConfigureAwait(false);
    }

    internal async Task ExportAsync(OperatorReviewRecord displayed, string destination, CancellationToken token = default,
        Action? afterFlushForTesting = null)
    {
        ArgumentNullException.ThrowIfNull(displayed);
        if (displayed.State != "Accepted" || displayed.WpdPair is not { } metadata)
            throw new InvalidDataException("Only an accepted composite can be exported.");
        var record = await _store.ReadWpdPairAsync(displayed.ResultId, token).ConfigureAwait(false);
        if (record.State != "Accepted" || !metadata.SameAs(record.WpdPair))
            throw new InvalidDataException("The accepted composite does not match the displayed review.");
        using var images = await _files.VerifyAsync(displayed.ResultId, metadata, token).ConfigureAwait(false);

        var path = WpdPairReviewFiles.FixedLocalPath(destination);
        if (_files.IsEvidencePath(path))
            throw new InvalidDataException("An export cannot be written into the Camera Agent's evidence.");
        if (!Path.GetExtension(path).Equals(".jpg", StringComparison.OrdinalIgnoreCase) &&
            !Path.GetExtension(path).Equals(".jpeg", StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Choose a JPEG export file.");
        var parent = Path.GetDirectoryName(path) ?? throw new InvalidDataException("The export destination is unavailable.");
        using var destinationPins = WindowsDurableFilePublisher.PinExistingDirectoryChain(parent);
        var partial = WpdPairReviewFiles.Under(parent, $".a0-export-{Guid.NewGuid():N}.partial");
        using var output = WindowsDurableFilePublisher.CreateLockedForVerifiedPublish(partial);
        try
        {
            await images.CopyCompositeAsync(output, token).ConfigureAwait(false);
            WindowsDurableFilePublisher.PublishLocked(output, path, replaceExisting: false, token, afterFlushForTesting);
        }
        catch
        {
            try { WindowsDurableFilePublisher.DeleteLocked(output); }
            catch (IOException) { } // Preserve the original export failure if cleanup also fails.
            throw;
        }
    }
}
