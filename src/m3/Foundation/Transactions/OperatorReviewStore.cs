using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace A0CameraStitcher.M3.Foundation;

public sealed record OperatorReviewRecord
{
    public required string ResultId { get; init; }
    public required string TransactionId { get; init; }
    public required string ReviewKind { get; init; }
    public required string State { get; init; }
    public required DateTimeOffset UpdatedAtUtc { get; init; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? Version { get; init; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public string? CaptureRoute { get; init; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public WpdPairReviewMetadata? WpdPair { get; init; }

    // The version of a composite remade from the saved photos (#445), 2 to 999. Absent for the capture's own composite (version 1).
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? Revision { get; init; }
}

public interface IOperatorReviewStore
{
    Task SaveAsync(OperatorReviewRecord record, CancellationToken cancellationToken = default);
    Task<IReadOnlyList<OperatorReviewRecord>> LoadAsync(CancellationToken cancellationToken = default);
}

public sealed record ReviewMetadataPage(IReadOnlyList<OperatorReviewRecord> Records, int? NextOffset, int Total);

// Review metadata is separate from immutable capture originals and product manifests.
// The caller must verify the selected result before recording human acceptance.
public sealed class FileOperatorReviewStore : IOperatorReviewStore
{
    private readonly string _root;
    private readonly bool _wpdPairs;

    public FileOperatorReviewStore(string rootDirectory) : this(rootDirectory, false) { }

    private FileOperatorReviewStore(string rootDirectory, bool wpdPairs)
    {
        _root = Path.GetFullPath(rootDirectory);
        _wpdPairs = wpdPairs;
    }

    internal static FileOperatorReviewStore ForWpdPairReviews(string rootDirectory) => new(rootDirectory, true);
    private static readonly JsonSerializerOptions Options = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        UnmappedMemberHandling = JsonUnmappedMemberHandling.Disallow,
        WriteIndented = true,
    };

    public async Task SaveAsync(OperatorReviewRecord record, CancellationToken cancellationToken = default)
    {
        Validate(record);
        using var lease = AcquireLease();
        // #469: a temporary file that an earlier write left behind does not stop this write (see RefuseIncompleteMetadata).
        var path = RecordPath(record.ResultId);
        if (File.Exists(path))
        {
            var previous = await ReadAsync(path, cancellationToken);
            if (previous.ResultId != record.ResultId || previous.TransactionId != record.TransactionId ||
                previous.ReviewKind != record.ReviewKind || !SameEvidence(previous, record))
                throw new InvalidDataException("Review target cannot be replaced.");
            if (Same(previous, record)) return;
            if (previous.State == "Accepted" || record.UpdatedAtUtc < previous.UpdatedAtUtc)
                throw new InvalidDataException("Review state cannot move backwards or change after acceptance.");
        }
        else if (record.State != "Pending")
        {
            throw new InvalidDataException("A result must be recorded pending before acceptance.");
        }

        var temporary = path + "." + Guid.NewGuid().ToString("N") + ".partial";
        // Preserve incomplete metadata for diagnosis, never delete original images.
        await using (var stream = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write,
                         FileShare.None, 4096, FileOptions.WriteThrough | FileOptions.Asynchronous))
        {
            await JsonSerializer.SerializeAsync(stream, record, Options, cancellationToken);
            await stream.FlushAsync(cancellationToken);
            stream.Flush(flushToDisk: true);
        }
        cancellationToken.ThrowIfCancellationRequested();
        File.Move(temporary, path, overwrite: true);
        // Once published, caller cancellation must not turn a committed acceptance
        // into a cancelled response. Finish verifying the durable result instead.
        if (!Same(await ReadAsync(path, CancellationToken.None), record))
            throw new IOException("Review record reread verification failed.");
    }

    public async Task<IReadOnlyList<OperatorReviewRecord>> LoadAsync(CancellationToken cancellationToken = default)
    {
        using var lease = AcquireLease();
        if (Directory.EnumerateFiles(_root, "*.partial").Any())
            throw new InvalidDataException("Incomplete review metadata requires inspection; no review state was inferred.");
        var records = new List<OperatorReviewRecord>();
        foreach (var path in Directory.EnumerateFiles(_root, "*.json"))
        {
            var record = await ReadAsync(path, cancellationToken);
            if (!string.Equals(path, RecordPath(record.ResultId), StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Review record filename does not match its result.");
            records.Add(record);
        }
        return records.OrderBy(record => record.UpdatedAtUtc).ToArray();
    }

    public async Task<OperatorReviewRecord> ReadOneReadOnlyAsync(string resultId,
        CancellationToken cancellationToken = default)
    {
        if (!Guid.TryParseExact(resultId, "N", out _)) throw new ArgumentException("Result ID must be canonical.", nameof(resultId));
        return await ReadOneAsync(resultId, cancellationToken).ConfigureAwait(false);
    }

    internal Task<OperatorReviewRecord> ReadWpdPairAsync(string runId, CancellationToken cancellationToken) =>
        ReadWpdPairAsync(runId, WpdPairRevision.First, cancellationToken);

    // The record of one version of the capture's composite: the capture's own (revision 1) or one remade from the saved photos.
    internal Task<OperatorReviewRecord> ReadWpdPairAsync(string runId, int revision, CancellationToken cancellationToken)
    {
        if (!_wpdPairs || !Hardware.WpdCameraAgentProtocolV3Codec.IsValidRunId(runId) || !WpdPairRevision.IsKnown(revision))
            throw new ArgumentException("WPD pair identity is invalid.", nameof(runId));
        return ReadOneAsync(WpdPairRevision.ResultIdOf(runId, revision), cancellationToken);
    }

    // A write that stopped half-way leaves its temporary file; it is kept for diagnosis and never deleted here. In the WPD pair store
    // (#469) that file stops nothing: it is never read, and the record itself is replaced in one step, so the record holds the state
    // before the write or the state after it. One failed write (a full disk, a forced end) used to make every later composite
    // unreadable and unexportable, also after a restart. The other stores keep refusing until the file has been looked at. LoadAsync and
    // QueryReadOnlyAsync, which list a whole folder, still refuse in every store; the pair store's service calls neither.
    private void RefuseIncompleteMetadata()
    {
        if (!_wpdPairs && Directory.EnumerateFiles(_root, "*.partial").Any())
            throw new InvalidDataException("Incomplete review metadata requires inspection.");
    }

    private async Task<OperatorReviewRecord> ReadOneAsync(string resultId, CancellationToken cancellationToken)
    {
        cancellationToken.ThrowIfCancellationRequested();
        using var lease = AcquireExistingLease(FileAccess.Read);
        RefuseIncompleteMetadata();
        var path = RecordPath(resultId);
        if (!File.Exists(path)) throw new FileNotFoundException("Review record is unavailable.");
        var record = await ReadAsync(path, cancellationToken).ConfigureAwait(false);
        if (!string.Equals(record.ResultId, resultId, StringComparison.Ordinal))
            throw new InvalidDataException("Review record identity does not match its file name.");
        return record;
    }

    // Internal acceptance transition for an already displayed Pending record.
    // It never creates metadata storage or a lock; callers must explicitly
    // confirm the review after independently re-verifying the artifacts.
    internal async Task<OperatorReviewRecord> AcceptPendingAsync(OperatorReviewRecord expected,
        CancellationToken cancellationToken = default)
    {
        ArgumentNullException.ThrowIfNull(expected);
        Validate(expected);
        if (expected.State != "Pending") throw new InvalidDataException("Only Pending reviews can be accepted.");
        using var lease = AcquireExistingLease();
        RefuseIncompleteMetadata();
        var path = RecordPath(expected.ResultId);
        if (!File.Exists(path)) throw new FileNotFoundException("Expected Pending review is unavailable.");
        var current = await ReadAsync(path, cancellationToken).ConfigureAwait(false);
        if (!Same(current, expected) || current.State != "Pending")
            throw new InvalidDataException("Pending review changed before acceptance.");
        var acceptedAt = DateTimeOffset.UtcNow;
        if (acceptedAt < expected.UpdatedAtUtc) throw new InvalidDataException("Review clock moved backwards.");
        var accepted = expected with { State = "Accepted", UpdatedAtUtc = acceptedAt };
        var temporary = path + "." + Guid.NewGuid().ToString("N") + ".partial";
        await using (var stream = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write,
                         FileShare.None, 4096, FileOptions.WriteThrough | FileOptions.Asynchronous))
        {
            await JsonSerializer.SerializeAsync(stream, accepted, Options, cancellationToken).ConfigureAwait(false);
            await stream.FlushAsync(cancellationToken).ConfigureAwait(false);
            stream.Flush(flushToDisk: true);
        }
        cancellationToken.ThrowIfCancellationRequested();
        File.Move(temporary, path, overwrite: true);
        var reread = await ReadAsync(path, CancellationToken.None).ConfigureAwait(false);
        if (!Same(reread, accepted)) throw new IOException("Accepted review reread verification failed.");
        return reread;
    }

    // Standalone metadata observation only: never initializes storage, accepts a
    // review, verifies image quality, or starts/queries the Camera Agent.
    public async Task<ReviewMetadataPage> QueryReadOnlyAsync(int offset = 0, int limit = 25,
        CancellationToken cancellationToken = default)
    {
        if (offset is < 0 or > 1000 || limit is < 1 or > 25)
            throw new ArgumentOutOfRangeException(nameof(offset), "Review query bounds exceeded.");
        cancellationToken.ThrowIfCancellationRequested();
        for (DirectoryInfo? ancestor = new(_root); ancestor is not null; ancestor = ancestor.Parent)
        {
            if (!ancestor.Exists) throw new DirectoryNotFoundException("Review storage is unavailable.");
            if ((ancestor.Attributes & FileAttributes.ReparsePoint) != 0)
                throw new IOException("Review storage ancestors must not be reparse points.");
        }
        var lockPath = Path.Combine(_root, ".review.lock");
        RejectReparsePoint(lockPath);
        // Existing GUI writers use FileShare.None too. Opening an existing lock
        // for reading prevents an inconsistent observation without creating it.
        using var lease = new FileStream(lockPath, FileMode.Open, FileAccess.Read, FileShare.None);
        if (Directory.EnumerateFiles(_root, "*.partial").Any())
            throw new InvalidDataException("Incomplete review metadata requires inspection.");
        var records = new List<OperatorReviewRecord>();
        foreach (var path in Directory.EnumerateFiles(_root, "*.json"))
        {
            cancellationToken.ThrowIfCancellationRequested();
            if (records.Count == 1000) throw new InvalidDataException("Review query scan limit exceeded.");
            var record = await ReadAsync(path, cancellationToken);
            if (!string.Equals(path, RecordPath(record.ResultId), StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Review filename does not match its result.");
            records.Add(record);
        }
        var page = records.OrderByDescending(record => record.UpdatedAtUtc)
            .ThenBy(record => record.ResultId, StringComparer.Ordinal).Skip(offset).Take(limit).ToArray();
        int? next = offset + page.Length < records.Count ? offset + page.Length : null;
        return new ReviewMetadataPage(page, next, records.Count);
    }

    private FileStream AcquireLease()
    {
        if (_wpdPairs)
        {
            var parent = Path.GetDirectoryName(_root) ?? throw new InvalidDataException("Review directory is unavailable.");
            WpdPairReviewFiles.CheckDirectoryChain(parent);
        }
        Directory.CreateDirectory(_root);
        if ((File.GetAttributes(_root) & FileAttributes.ReparsePoint) != 0)
            throw new IOException("Review directory must not be a reparse point.");
        if (_wpdPairs) WpdPairReviewFiles.CheckDirectoryChain(_root);
        var lockPath = Path.Combine(_root, ".review.lock");
        RejectReparsePoint(lockPath);
        return new FileStream(lockPath, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
    }

    private FileStream AcquireExistingLease(FileAccess access = FileAccess.ReadWrite)
    {
        for (DirectoryInfo? ancestor = new(_root); ancestor is not null; ancestor = ancestor.Parent)
        {
            if (!ancestor.Exists) throw new DirectoryNotFoundException("Review storage is unavailable.");
            if ((ancestor.Attributes & FileAttributes.ReparsePoint) != 0)
                throw new IOException("Review storage ancestors must not be reparse points.");
        }
        var lockPath = Path.Combine(_root, ".review.lock");
        RejectReparsePoint(lockPath);
        return new FileStream(lockPath, FileMode.Open, access, FileShare.None);
    }

    private string RecordPath(string id) => Path.Combine(_root,
        Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(id))).ToLowerInvariant() + ".json");

    private async Task<OperatorReviewRecord> ReadAsync(string path, CancellationToken cancellationToken)
    {
        RejectReparsePoint(path);
        await using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read);
        if (stream.Length > 16384) throw new InvalidDataException("Review record exceeds size limit.");
        var record = await JsonSerializer.DeserializeAsync<OperatorReviewRecord>(stream, Options, cancellationToken)
            ?? throw new InvalidDataException("Review record is empty.");
        Validate(record);
        return record;
    }

    private static void RejectReparsePoint(string path)
    {
        if (File.Exists(path) && (File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
            throw new IOException("Review file must not be a reparse point.");
    }

    private void Validate(OperatorReviewRecord record)
    {
        ArgumentNullException.ThrowIfNull(record);
        if (string.IsNullOrWhiteSpace(record.ResultId) || record.ResultId.Length > 256 ||
            string.IsNullOrWhiteSpace(record.TransactionId) || record.TransactionId.Length > 256 ||
            record.State is not ("Pending" or "Accepted") || record.UpdatedAtUtc == default)
            throw new InvalidDataException("Review record is invalid.");
        if (!_wpdPairs)
        {
            if (record.ReviewKind is not ("Product" or "OriginalsOnly" or "Simulated") ||
                record.Version is not (null or 1) || record.CaptureRoute is not null || record.WpdPair is not null ||
                record.Revision is not null)
                throw new InvalidDataException("Review record is invalid.");
            return;
        }
        if (record.CaptureRoute != "WpdDual" || record.ReviewKind != "UnconfirmedPair" ||
            !Hardware.WpdCameraAgentProtocolV3Codec.IsValidRunId(record.TransactionId) || record.WpdPair is null)
            throw new InvalidDataException("WPD pair review record is invalid.");
        // Version 2 is the capture's own composite (the result is the capture); Version 3 is a composite remade from the saved photos
        // (#445), one record for each version of one capture.
        var identity = record.Version switch
        {
            2 => record.Revision is null && record.ResultId == record.TransactionId,
            3 => record.Revision is { } revision && WpdPairRevision.IsValid(revision) &&
                record.ResultId == WpdPairRevision.ResultIdOf(record.TransactionId, revision),
            _ => false,
        };
        if (!identity)
            throw new InvalidDataException("WPD pair review record is invalid.");
        record.WpdPair.Validate();
    }

    private static bool Same(OperatorReviewRecord left, OperatorReviewRecord right) =>
        left.ResultId == right.ResultId && left.TransactionId == right.TransactionId &&
        left.ReviewKind == right.ReviewKind && left.State == right.State && left.UpdatedAtUtc == right.UpdatedAtUtc &&
        SameEvidence(left, right);

    private static bool SameEvidence(OperatorReviewRecord left, OperatorReviewRecord right) =>
        left.Version == right.Version && left.CaptureRoute == right.CaptureRoute && left.Revision == right.Revision &&
        (left.WpdPair is null ? right.WpdPair is null : left.WpdPair.SameAs(right.WpdPair));
}
