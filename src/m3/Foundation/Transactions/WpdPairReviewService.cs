using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.Foundation.Storage;

namespace A0CameraStitcher.M3.Foundation;

// WPD pair confirmation metadata lives beside, and separately from, Agent evidence.
internal sealed partial class WpdPairReviewService
{
    private readonly FileOperatorReviewStore _store;
    private readonly WpdPairReviewFiles _files;
    // The folders of the app's own records and settings: an export is refused there, like in the Camera Agent's evidence (#456).
    private readonly string[] _ownFolders;

    internal static WpdPairReviewService ForKnownFolder() =>
        new(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData));

    internal WpdPairReviewService(string localApplicationData)
    {
        var app = WpdPairReviewFiles.Under(WpdPairReviewFiles.FixedLocalPath(localApplicationData), "A0CameraStitcher");
        _files = new(WpdPairReviewFiles.Under(app, "operator-wpd"));
        var records = WpdPairReviewFiles.Under(app, "operator-wpd-review");
        _store = FileOperatorReviewStore.ForWpdPairReviews(records);
        _ownFolders = [records, WpdPairReviewFiles.Under(app, WpdExportPreferencesStore.FolderName)];
    }

    internal async Task<WpdPairReview> OpenAsync(WpdV3CaptureResult result, CancellationToken token = default)
    {
        ArgumentNullException.ThrowIfNull(result);
        var metadata = WpdPairReviewMetadata.FromResult(result);
        // A result without a revision is the capture's own composite (version 1); a remade one names its version (#445).
        var revision = result.Revision ?? WpdPairRevision.First;
        using var images = await _files.VerifyAsync(result.RunId, revision, metadata, token).ConfigureAwait(false);
        var record = await GetOrCreatePendingAsync(result.RunId, revision, metadata, token).ConfigureAwait(false);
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

    // One record for each version of a capture's composite. A later version never replaces the record of an earlier one: it has its own
    // result identity, so the earlier record stays as it was, Pending or Accepted.
    private async Task<OperatorReviewRecord> GetOrCreatePendingAsync(string runId, int revision, WpdPairReviewMetadata metadata,
        CancellationToken token)
    {
        try
        {
            var existing = await _store.ReadWpdPairAsync(runId, revision, token).ConfigureAwait(false);
            if (!metadata.SameAs(existing.WpdPair))
                throw new InvalidDataException("The current capture does not match its review record.");
            return existing;
        }
        catch (FileNotFoundException) { }
        catch (DirectoryNotFoundException) { }

        var first = revision == WpdPairRevision.First;
        var pending = new OperatorReviewRecord
        {
            Version = first ? 2 : 3,
            CaptureRoute = "WpdDual",
            ResultId = WpdPairRevision.ResultIdOf(runId, revision),
            TransactionId = runId,
            ReviewKind = "UnconfirmedPair",
            State = "Pending",
            UpdatedAtUtc = DateTimeOffset.UtcNow,
            WpdPair = metadata,
            Revision = first ? null : revision
        };
        await _store.SaveAsync(pending, token).ConfigureAwait(false);
        return pending;
    }

    internal async Task<OperatorReviewRecord> AcceptAsync(OperatorReviewRecord displayed, CancellationToken token = default)
    {
        var metadata = displayed.WpdPair ?? throw new InvalidDataException("A WPD pair must be verified before acceptance.");
        using var images = await _files.VerifyAsync(displayed.TransactionId, displayed.Revision ?? WpdPairRevision.First, metadata, token)
            .ConfigureAwait(false);
        return await _store.AcceptPendingAsync(displayed, token).ConfigureAwait(false);
    }

    internal async Task ExportAsync(OperatorReviewRecord displayed, string destination, CancellationToken token = default,
        Action? afterFlushForTesting = null)
    {
        ArgumentNullException.ThrowIfNull(displayed);
        if (displayed.State != "Accepted" || displayed.WpdPair is not { } metadata)
            throw new InvalidDataException("Only an accepted composite can be exported.");
        var revision = displayed.Revision ?? WpdPairRevision.First;
        var record = await _store.ReadWpdPairAsync(displayed.TransactionId, revision, token).ConfigureAwait(false);
        if (record.State != "Accepted" || record.ResultId != displayed.ResultId || !metadata.SameAs(record.WpdPair))
            throw new InvalidDataException("The accepted composite does not match the displayed review.");
        using var images = await _files.VerifyAsync(displayed.TransactionId, revision, metadata, token).ConfigureAwait(false);

        var path = WpdPairReviewFiles.FixedLocalPath(destination);
        if (RefusesExportInto(path))
            throw new WpdExportException(WpdExportFailure.OwnFolder, "An export cannot be written into the Camera Agent's evidence or the app's own records and settings.");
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

    // The Camera Agent's evidence, the app's records and the app's settings, each with everything below it. The set is the three folders and
    // nothing else (the owner's answer of 2026-12-15, #456); a folder beside them or above them is not refused here.
    private bool RefusesExportInto(string path) =>
        _files.IsEvidencePath(path) || _ownFolders.Any(folder => WpdPairReviewFiles.IsSameOrBelow(path, folder));

    // Checks the folder alone, for the moment it is chosen and again just before a write. Null means no problem was found.
    internal WpdExportFailure? FolderProblem(string folder)
    {
        string path;
        try
        {
            path = WpdPairReviewFiles.FixedLocalPath(folder);
        }
        catch (Exception exception) when (exception is InvalidDataException or ArgumentException or NotSupportedException)
        {
            return WpdExportFailure.NotFixedLocal;
        }
        catch (PathTooLongException)
        {
            return WpdExportFailure.Other;
        }
        if (RefusesExportInto(path)) return WpdExportFailure.OwnFolder;
        if (!Directory.Exists(path)) return WpdExportFailure.FolderMissing;
        try
        {
            // The same rule as the export itself: no reparse point anywhere on the way to the folder.
            WpdPairReviewFiles.CheckDirectoryChain(path);
        }
        catch (ReparsePointPathException)
        {
            return WpdExportFailure.ReparsePoint;
        }
        catch (Exception exception) when (exception is FileNotFoundException or DirectoryNotFoundException)
        {
            return WpdExportFailure.FolderMissing;
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            return WpdExportFailure.Other;
        }
        return null;
    }

    // Writes the accepted composite as fileName inside folder through ExportAsync, which never replaces a file.
    // Returns the full path that was written.
    internal async Task<string> ExportToFolderAsync(OperatorReviewRecord displayed, string folder, string fileName,
        CancellationToken token = default)
    {
        ArgumentNullException.ThrowIfNull(displayed);
        if (string.IsNullOrEmpty(fileName) || fileName is "." or ".." || Path.GetFileName(fileName) != fileName ||
            WpdExportNaming.ProblemOfFileName(fileName) != WpdExportNameProblem.None)
            throw new InvalidDataException("The export file name must be a plain file name.");

        if (FolderProblem(folder) is { } folderProblem)
            throw new WpdExportException(folderProblem, "The export folder cannot be used.");
        var path = Path.Combine(WpdPairReviewFiles.FixedLocalPath(folder), fileName);
        if (WpdExportNaming.PathTooLong(folder, fileName))
            throw new WpdExportException(WpdExportFailure.Other, "The export path is too long.");

        try
        {
            await ExportAsync(displayed, path, token).ConfigureAwait(false);
            return path;
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            if (exception is WpdExportException) throw;
            throw new WpdExportException(Classify(exception, WpdPairReviewFiles.FixedLocalPath(folder), path),
                "The composite could not be exported.", exception);
        }
    }

    // ExportAsync fails with an IOException for a name that is taken (the publishing rename refuses to replace),
    // a folder that went away, and everything else, so the folder and the path are looked at again here.
    private static WpdExportFailure Classify(Exception exception, string folder, string path)
    {
        if (exception is not (FileNotFoundException or DirectoryNotFoundException))
        {
            const int FileExists = 80;
            const int AlreadyExists = 183;
            if (exception.InnerException is System.ComponentModel.Win32Exception { NativeErrorCode: FileExists or AlreadyExists } ||
                File.Exists(path) || Directory.Exists(path))
                return WpdExportFailure.NameTaken;
        }
        return Directory.Exists(folder) ? WpdExportFailure.Other : WpdExportFailure.FolderMissing;
    }
}

// OwnFolder: the folder is one of the app's own (the Camera Agent's evidence, the app's records or its settings), which an export never writes into.
internal enum WpdExportFailure { NameTaken, FolderMissing, NotFixedLocal, ReparsePoint, Other, OwnFolder }

// A failed export to a chosen folder. Failure says which kind; InnerException is the original error when there is one.
internal sealed class WpdExportException(WpdExportFailure failure, string message, Exception? innerException = null)
    : IOException(message, innerException)
{
    internal WpdExportFailure Failure { get; } = failure;
}
