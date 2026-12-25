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
    // The same three folders, opened again just before each write and compared by identity (#458): a junction, a drive letter made for a
    // folder, a short 8.3 name or a share of this PC reaches the same folder by another name. The Camera Agent's settings folder is not
    // among them: nothing in C# finds that folder yet.
    private readonly string[] _identityFolders;

    internal static WpdPairReviewService ForKnownFolder() =>
        new(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData));

    internal WpdPairReviewService(string localApplicationData)
    {
        var app = WpdPairReviewFiles.Under(WpdPairReviewFiles.FixedLocalPath(localApplicationData), "A0CameraStitcher");
        var evidence = WpdPairReviewFiles.Under(app, "operator-wpd");
        _files = new(evidence);
        var records = WpdPairReviewFiles.Under(app, "operator-wpd-review");
        _store = FileOperatorReviewStore.ForWpdPairReviews(records);
        _ownFolders = [records, WpdPairReviewFiles.Under(app, WpdExportPreferencesStore.FolderName)];
        _identityFolders = [evidence, .. _ownFolders];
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

    // The window route (the export button): the file a person chose in the save window. It goes through the same checks and the same write as
    // the folder of the naming card (#458): the file is written as a staging file, read back against the record, and named without
    // replacing a file.
    internal async Task ExportAsync(OperatorReviewRecord displayed, string destination, CancellationToken token = default,
        Action? afterFlushForTesting = null)
    {
        ArgumentNullException.ThrowIfNull(displayed);
        var (folder, fileName) = SplitChosenFile(destination);
        if (WpdVerifiedExport.FormProblem(ExportRules, folder, out var path) is { } problem)
            throw new WpdExportException(problem, problem == WpdExportFailure.OwnFolder
                ? "An export cannot be written into the Camera Agent's evidence or the app's own records and settings."
                : "The export folder cannot be used.");
        if (!IsJpegName(fileName))
            throw new InvalidDataException("Choose a JPEG export file.");
        var (images, composite) = await OpenAcceptedCompositeAsync(displayed, token).ConfigureAwait(false);
        using (images)
        {
            await WpdVerifiedExport.PublishAsync(ExportRules, path!, fileName, images.CopyCompositeAsync, composite.Bytes,
                composite.Sha256, WriteLimit, token, afterFlushForTesting, StagingForTesting).ConfigureAwait(false);
        }
    }

    // Checks the folder (the app's own folders, by name and by identity) and the name, writes a temporary file there through writeContent,
    // reads it back against the expected length and SHA-256, and publishes it without replacing a file. Returns the full path written.
    // Throws WpdExportException (with its Failure) for everything it can name; it deletes only its own temporary file.
    internal async Task<string> PublishVerifiedIntoFolderAsync(
        string folder, string fileName,
        Func<Stream, CancellationToken, Task> writeContent,
        long expectedBytes, string expectedSha256,
        CancellationToken token = default, Action? afterFlushForTesting = null)
    {
        ArgumentNullException.ThrowIfNull(writeContent);
        CheckPlainExportName(fileName);
        if (expectedBytes <= 0 || expectedBytes > WpdPairReviewFiles.MaximumImageBytes ||
            !WpdCameraAgentProtocolV3Codec.IsValidSha256(expectedSha256))
            throw new InvalidDataException("The facts of the file to write are incomplete.");
        var path = CheckedExportFolder(folder, fileName);
        return await WpdVerifiedExport.PublishAsync(ExportRules, path, fileName, writeContent, expectedBytes, expectedSha256,
            WriteLimit, token, afterFlushForTesting, StagingForTesting).ConfigureAwait(false);
    }

    /// <summary>
    /// Which kind of volume an export folder is on. The default asks Windows; a test gives another answer to try a removable drive or a
    /// network share without one.
    /// </summary>
    internal Func<WpdExportFolderPath, WpdExportVolumeKind> VolumeKindOf { get; set; } = WpdExportDestination.KindOf;

    /// <summary>The longest the write of one file may take (<see cref="WpdExportTimeouts.Write"/>); a test sets a shorter one.</summary>
    internal TimeSpan WriteLimit { get; set; } = WpdExportTimeouts.Write;

    /// <summary>Called with the staging file once it is flushed and before it is read back; a test changes it there.</summary>
    internal Action<FileStream>? StagingForTesting { get; set; }

    private WpdExportFolderRules ExportRules => new(RefusesExportInto, _identityFolders, VolumeKindOf);

    // The accepted composite on the screen, checked against its record and against its file; the lease keeps the file as it was checked.
    private async Task<(WpdPairReviewFiles.Lease Images, WpdPairReviewImage Composite)> OpenAcceptedCompositeAsync(
        OperatorReviewRecord displayed, CancellationToken token)
    {
        ArgumentNullException.ThrowIfNull(displayed);
        if (displayed.State != "Accepted" || displayed.WpdPair is not { } metadata)
            throw new InvalidDataException("Only an accepted composite can be exported.");
        var revision = displayed.Revision ?? WpdPairRevision.First;
        var record = await _store.ReadWpdPairAsync(displayed.TransactionId, revision, token).ConfigureAwait(false);
        if (record.State != "Accepted" || record.ResultId != displayed.ResultId || !metadata.SameAs(record.WpdPair))
            throw new InvalidDataException("The accepted composite does not match the displayed review.");
        var composite = metadata.Images.SingleOrDefault(image => image.Role == "composite")
            ?? throw new InvalidDataException("The accepted composite has no image facts.");
        var images = await _files.VerifyAsync(displayed.TransactionId, revision, metadata, token).ConfigureAwait(false);
        return (images, composite);
    }

    // The first step of the folder check, which touches nothing, and the length of the whole path; the rest is done by the write.
    private WpdExportFolderPath CheckedExportFolder(string folder, string fileName)
    {
        if (WpdVerifiedExport.FormProblem(ExportRules, folder, out var path) is { } problem)
            throw new WpdExportException(problem, "The export folder cannot be used.");
        if (WpdExportNaming.PathTooLong(folder, fileName))
            throw new WpdExportException(WpdExportFailure.Other, "The export path is too long.");
        return path!;
    }

    // A name of the naming card: a plain file name with no problem of its own, ending in .jpg or .jpeg.
    private static void CheckPlainExportName(string fileName)
    {
        if (string.IsNullOrEmpty(fileName) || fileName is "." or ".." || Path.GetFileName(fileName) != fileName ||
            WpdExportNaming.ProblemOfFileName(fileName) != WpdExportNameProblem.None)
            throw new InvalidDataException("The export file name must be a plain file name.");
        if (!IsJpegName(fileName))
            throw new InvalidDataException("Choose a JPEG export file.");
    }

    private static bool IsJpegName(string fileName) =>
        Path.GetExtension(fileName).Equals(".jpg", StringComparison.OrdinalIgnoreCase) ||
        Path.GetExtension(fileName).Equals(".jpeg", StringComparison.OrdinalIgnoreCase);

    // The folder and the name of a file chosen in the save window. A path that has no folder of an accepted form is refused by the form
    // check that follows; a name that is not a plain name (a stream after a colon, a separator) is refused here.
    private static (string? Folder, string FileName) SplitChosenFile(string destination)
    {
        if (string.IsNullOrWhiteSpace(destination))
            return (null, string.Empty);
        string? folder;
        string fileName;
        try
        {
            folder = Path.GetDirectoryName(destination);
            fileName = Path.GetFileName(destination);
        }
        catch (Exception exception) when (exception is ArgumentException or NotSupportedException or PathTooLongException)
        {
            return (null, string.Empty);
        }
        if (fileName.Length == 0 || fileName is "." or ".." || fileName.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0 ||
            fileName.Contains(':'))
            throw new InvalidDataException("Choose a JPEG export file.");
        return (folder, fileName);
    }

    // The Camera Agent's evidence, the app's records and the app's settings, each with everything below it. The set is the three folders and
    // nothing else (the owner's answer of 2026-12-15, #456); a folder beside them or above them is not refused here.
    private bool RefusesExportInto(string path) =>
        _files.IsEvidencePath(path) || _ownFolders.Any(folder => WpdPairReviewFiles.IsSameOrBelow(path, folder));

    // Checks the folder alone, for the moment it is chosen and again on the screen before a write. Null means no problem was found.
    // The write checks everything again itself, so an answer here is never what lets a write through.
    internal WpdExportFailure? FolderProblem(string folder) => CheckFolder(folder).Failure;

    // FolderProblem with the warnings of a folder that can be used: a removable drive, a network share, a folder synced outside the PC.
    // It opens the folders on the way, so the screen calls it off its own thread (WpdExportLooks).
    internal WpdExportFolderCheck CheckFolder(string folder) => WpdVerifiedExport.Check(ExportRules, folder);

    // Only the form of the folder and the app's own folders by name: no file is touched, so the screen may call it on its own thread.
    internal WpdExportFailure? FormProblem(string folder) => WpdVerifiedExport.FormProblem(ExportRules, folder, out _);

    // Writes the accepted composite as fileName inside folder through the same checks and the same write as PublishVerifiedIntoFolderAsync,
    // which never replaces a file. Returns the full path that was written.
    internal async Task<string> ExportToFolderAsync(OperatorReviewRecord displayed, string folder, string fileName,
        CancellationToken token = default)
    {
        ArgumentNullException.ThrowIfNull(displayed);
        CheckPlainExportName(fileName);
        var path = CheckedExportFolder(folder, fileName);
        var (images, composite) = await OpenAcceptedCompositeAsync(displayed, token).ConfigureAwait(false);
        using (images)
        {
            return await WpdVerifiedExport.PublishAsync(ExportRules, path, fileName, images.CopyCompositeAsync, composite.Bytes,
                composite.Sha256, WriteLimit, token, null, StagingForTesting).ConfigureAwait(false);
        }
    }
}

// OwnFolder: the folder is one of the app's own (the Camera Agent's evidence, the app's records or its settings), which an export never writes
// into, by its name or by another name of the same folder.
// NotFixedLocal: the folder is not of a form an export accepts (a drive letter path or a \\server\share path), or its drive is of a kind that
// cannot be written (a CD drive, a RAM disk). The name is kept from when only the PC's own drives were accepted.
// AccessDenied: the folder cannot be written, or the file written there cannot be deleted again by the app.
// Unsupported: the folder's drive cannot tell what the folder is, or cannot write a file in the checked way.
// NotVerified: the file read back did not match the expected length or SHA-256; nothing was left.
// TimedOut: the write did not finish in time; nothing was left.
// ThisComputerShare: a share of this PC (localhost, its own name or address), which may reach the app's own folders by another name.
internal enum WpdExportFailure
{
    NameTaken, FolderMissing, NotFixedLocal, ReparsePoint, Other, OwnFolder,
    AccessDenied, Unsupported, NotVerified, TimedOut, ThisComputerShare,
    // #469: the destination has no room left for the file. Added last, so that no value moved.
    DestinationFull
}

// A failed export to a chosen folder. Failure says which kind; InnerException is the original error when there is one.
internal sealed class WpdExportException(WpdExportFailure failure, string message, Exception? innerException = null)
    : IOException(message, innerException)
{
    internal WpdExportFailure Failure { get; } = failure;
}
