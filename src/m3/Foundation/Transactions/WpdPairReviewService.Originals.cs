namespace A0CameraStitcher.M3.Foundation;

// One saved original of a result (its facts as the Camera Agent gave them) and the plain file name it is output under.
internal sealed record WpdOriginalOutput(WpdPairReviewImage Image, string FileName);

// The step an output of originals stopped at. It is the only thing about a failure that may reach a log or a technical information window:
// never a path, a run identity or a digest.
internal enum WpdOriginalsStage { None, Names, Verify, Write }

// What an output of originals did: the full paths that were written (in order), and the first failure (null when everything asked was written)
// with the step it happened at.
internal sealed record WpdOriginalsOutcome(IReadOnlyList<string> WrittenPaths, WpdExportFailure? Failure, WpdOriginalsStage FailedStage);

// The output of the saved originals of a result that has no composite to a chosen folder. The bytes are the ones of the original that the
// lease of the result's own images verified (length and SHA-256), copied as they are and never encoded again. The folder and the name are
// checked, and what was written is read back, by PublishVerifiedIntoFolderAsync, the same function every other output goes through.
internal sealed partial class WpdPairReviewService
{
    internal async Task<WpdOriginalsOutcome> ExportOriginalsToFolderAsync(string runId, IReadOnlyList<WpdOriginalOutput> outputs,
        string folder, CancellationToken token = default, Action? afterFlushForTesting = null)
    {
        ArgumentNullException.ThrowIfNull(runId);
        ArgumentNullException.ThrowIfNull(outputs);
        ArgumentNullException.ThrowIfNull(folder);
        ValidateOutputs(outputs);

        // Every name is looked at before anything is written: one that is taken, or that cannot be used, stops the whole output.
        // The look runs on a thread of its own, within the limit of a look: a folder that does not answer is not waited for, and the write
        // itself still refuses to replace a file.
        if (await WpdExportLooks.AnswerWithinAsync(() => outputs.Any(output => NameIsTaken(folder, output.FileName)),
            WpdExportTimeouts.Preview, false).ConfigureAwait(false))
            return new WpdOriginalsOutcome([], WpdExportFailure.NameTaken, WpdOriginalsStage.Names);

        var leases = new List<(WpdPairReviewFiles.OriginalLease Lease, WpdOriginalOutput Output)>();
        var written = new List<string>();
        WpdExportFailure? failure = null;
        var stage = WpdOriginalsStage.None;
        try
        {
            // The lease is the only way to the bytes: it holds the file open against writes and renames, and hands it on only when the
            // length and the SHA-256 are the Camera Agent's. An original that does not check out is left out; the others are still output.
            foreach (var output in outputs)
            {
                token.ThrowIfCancellationRequested();
                try
                {
                    leases.Add((await _files.VerifyOriginalAsync(runId, output.Image, token).ConfigureAwait(false), output));
                }
                catch (Exception exception) when (exception is not (OperationCanceledException or OutOfMemoryException))
                {
                    failure ??= WpdExportFailure.Other;
                    if (stage == WpdOriginalsStage.None) stage = WpdOriginalsStage.Verify;
                }
            }

            foreach (var (lease, output) in leases)
            {
                token.ThrowIfCancellationRequested();
                try
                {
                    var bytes = await lease.ReadAsync(token).ConfigureAwait(false);
                    var path = await PublishVerifiedIntoFolderAsync(folder, output.FileName,
                        (stream, writeToken) => stream.WriteAsync(bytes, writeToken).AsTask(),
                        output.Image.Bytes, output.Image.Sha256.ToUpperInvariant(), token, afterFlushForTesting).ConfigureAwait(false);
                    written.Add(path);
                }
                catch (WpdExportException exception)
                {
                    // What is already written stays, and nothing more is written.
                    failure ??= exception.Failure;
                    if (stage == WpdOriginalsStage.None) stage = WpdOriginalsStage.Write;
                    break;
                }
                catch (Exception exception) when (exception is not (OperationCanceledException or OutOfMemoryException))
                {
                    failure ??= WpdExportFailure.Other;
                    if (stage == WpdOriginalsStage.None) stage = WpdOriginalsStage.Write;
                    break;
                }
            }
        }
        finally
        {
            foreach (var (lease, _) in leases)
                lease.Dispose();
        }

        return new WpdOriginalsOutcome(written, failure, stage);
    }

    private static void ValidateOutputs(IReadOnlyList<WpdOriginalOutput> outputs)
    {
        if (outputs.Count is < 1 or > 2 || outputs.Any(output => output is null || output.Image is null || output.Image.Role != "original" ||
                output.Image.CameraAlias is null))
            throw new InvalidDataException("The originals to output are not valid.");
        if (outputs.Select(output => output.Image.CameraAlias).Distinct(StringComparer.Ordinal).Count() != outputs.Count ||
            outputs.Select(output => output.FileName).Distinct(StringComparer.OrdinalIgnoreCase).Count() != outputs.Count)
            throw new InvalidDataException("The originals to output are not valid.");
        foreach (var output in outputs)
        {
            var name = output.FileName;
            if (string.IsNullOrEmpty(name) || name is "." or ".." || Path.GetFileName(name) != name ||
                WpdExportNaming.ProblemOfFileName(name) != WpdExportNameProblem.None)
                throw new InvalidDataException("The export file name must be a plain file name.");
        }
    }

    // Only a look: nothing is made or changed. A folder that cannot be looked into is not taken here; the write itself refuses to replace.
    private static bool NameIsTaken(string folder, string fileName)
    {
        try
        {
            var path = Path.Combine(folder, fileName);
            return File.Exists(path) || Directory.Exists(path);
        }
        catch (Exception exception) when (exception is ArgumentException or NotSupportedException or IOException or UnauthorizedAccessException)
        {
            return false;
        }
    }
}
