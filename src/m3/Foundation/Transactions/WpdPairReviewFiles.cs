using System.Security.Cryptography;
using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.Foundation;

// Reads immutable captures from the same fixed layout as the Camera Agent.
// A lease keeps exactly the matched images open against writes and renames.
internal sealed class WpdPairReviewFiles(string root)
{
    internal const int MaximumImageBytes = 64 * 1024 * 1024;
    private const string CompositeName = "uncalibrated-review.jpg";

    internal Task<Lease> VerifyAsync(string runId, WpdPairReviewMetadata metadata, CancellationToken cancellationToken) =>
        VerifyAsync(runId, WpdPairRevision.First, metadata, cancellationToken);

    // Version 1 is the capture's own composite, found in review/ or in review-fallback/. A later version (#445) is found in
    // review-rNNNN/ only: it has no fallback, and the capture's own folders are never looked at for it.
    internal async Task<Lease> VerifyAsync(string runId, int revision, WpdPairReviewMetadata metadata, CancellationToken cancellationToken)
    {
        if (!WpdCameraAgentProtocolV3Codec.IsValidRunId(runId))
            throw new InvalidDataException("The capture record identity is invalid.");
        if (!WpdPairRevision.IsKnown(revision))
            throw new InvalidDataException("The composite version is invalid.");
        metadata.Validate();
        CheckDirectoryChain(root);
        var run = Under(root, "pairs", runId);
        CheckDirectoryChain(run);
        var streams = new List<FileStream>(metadata.Images.Count);
        FileStream? composite = null;
        try
        {
            foreach (var image in metadata.Images)
            {
                var stream = image.Role == "composite"
                    ? await FindCompositeAsync(run, revision, image, cancellationToken).ConfigureAwait(false)
                    : await OpenIfMatchedAsync(OriginalPath(run, image.CameraAlias!),
                        image, cancellationToken).ConfigureAwait(false);
                if (stream is null) throw new InvalidDataException("A capture image could not be verified.");
                streams.Add(stream);
                if (image.Role == "composite") composite = stream;
            }
            return new Lease(composite!, streams);
        }
        catch
        {
            foreach (var stream in streams) stream.Dispose();
            throw;
        }
    }

    // Verifies the one original of a capture that has no composite (a single-camera capture), with the same step and the
    // same fixed layout as the originals of a pair. The picture is handed on only through the returned lease, so nothing
    // is readable before the length and SHA-256 match, and a refusal leaves no file open. Nothing is written.
    internal async Task<OriginalLease> VerifyOriginalAsync(string runId, WpdPairReviewImage image, CancellationToken cancellationToken)
    {
        ArgumentNullException.ThrowIfNull(image);
        if (!WpdCameraAgentProtocolV3Codec.IsValidRunId(runId))
            throw new InvalidDataException("The capture record identity is invalid.");
        if (image.Role != "original" || !WpdCameraAgentProtocolV3Codec.IsValidAlias(image.CameraAlias) ||
            image.Bytes <= 0 || !WpdCameraAgentProtocolV3Codec.IsValidSha256(image.Sha256))
            throw new InvalidDataException("The image facts are incomplete.");
        CheckDirectoryChain(root);
        var run = Under(root, "pairs", runId);
        CheckDirectoryChain(run);
        var stream = await OpenIfMatchedAsync(OriginalPath(run, image.CameraAlias!), image, cancellationToken)
            .ConfigureAwait(false) ?? throw new InvalidDataException("A capture image could not be verified.");
        return new OriginalLease(stream);
    }

    private static string OriginalPath(string run, string cameraAlias) => Under(run, "capture", cameraAlias, "original.jpg");

    private static async Task<FileStream?> FindCompositeAsync(string run, int revision, WpdPairReviewImage image, CancellationToken token)
    {
        if (revision != WpdPairRevision.First)
            return await OpenIfMatchedAsync(Under(run, WpdPairRevision.FolderOf(revision), CompositeName), image, token).ConfigureAwait(false);

        var main = await OpenIfMatchedAsync(Under(run, "review", CompositeName), image, token).ConfigureAwait(false);
        try
        {
            var fallback = await OpenIfMatchedAsync(Under(run, "review-fallback", CompositeName), image, token).ConfigureAwait(false);
            if (main is null) return fallback;
            if (fallback is null) return main;
            fallback.Dispose();
            throw new InvalidDataException("The composite location is ambiguous.");
        }
        catch
        {
            main?.Dispose();
            throw;
        }
    }

    private static async Task<FileStream?> OpenIfMatchedAsync(string path, WpdPairReviewImage image, CancellationToken token)
    {
        token.ThrowIfCancellationRequested();
        if (image.Bytes > MaximumImageBytes) throw new InvalidDataException("A capture image exceeds the supported size.");
        try
        {
            CheckDirectoryChain(Path.GetDirectoryName(path)!);
            CheckRegularFile(path);
        }
        catch (FileNotFoundException) { return null; }
        catch (DirectoryNotFoundException) { return null; }

        var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, 81920,
            FileOptions.Asynchronous | FileOptions.SequentialScan);
        try
        {
            CheckDirectoryChain(Path.GetDirectoryName(path)!);
            CheckRegularFile(path);
            if (stream.Length == image.Bytes &&
                string.Equals(Convert.ToHexString(await SHA256.HashDataAsync(stream, token).ConfigureAwait(false)),
                    image.Sha256, StringComparison.OrdinalIgnoreCase))
            {
                stream.Position = 0;
                return stream;
            }
        }
        catch
        {
            stream.Dispose();
            throw;
        }
        stream.Dispose();
        return null;
    }

    internal static string FixedLocalPath(string path)
    {
        if (!Path.IsPathFullyQualified(path) || path.Length < 3 || !char.IsAsciiLetter(path[0]) ||
            path[1] != ':' || path[2] != Path.DirectorySeparatorChar || path.AsSpan(2).Contains(':'))
            throw new InvalidDataException("The capture location must use a fixed local drive.");
        var fullPath = Path.GetFullPath(path);
        if (!string.Equals(fullPath, path, StringComparison.Ordinal) ||
            new DriveInfo(Path.GetPathRoot(fullPath)!).DriveType != DriveType.Fixed)
            throw new InvalidDataException("The capture location must be canonical and fixed local.");
        return fullPath;
    }

    internal static string Under(string parent, params string[] segments)
    {
        var full = Path.GetFullPath(Path.Combine([parent, .. segments]));
        var prefix = Path.EndsInDirectorySeparator(parent) ? parent : parent + Path.DirectorySeparatorChar;
        if (!full.StartsWith(prefix,
                StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("A capture path is outside its storage.");
        return full;
    }

    internal bool IsEvidencePath(string path) => IsSameOrBelow(path, root);

    // True for the folder itself and for anything below it; a folder that only starts with the same letters is not below it.
    internal static bool IsSameOrBelow(string path, string folder) =>
        path.Equals(folder, StringComparison.OrdinalIgnoreCase) ||
        path.StartsWith(folder + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase);

    internal static void CheckDirectoryChain(string path)
    {
        var directories = new Stack<string>();
        for (DirectoryInfo? current = new(path); current is not null; current = current.Parent)
            directories.Push(current.FullName);
        foreach (var directory in directories)
        {
            var attributes = File.GetAttributes(directory);
            if ((attributes & FileAttributes.ReparsePoint) != 0)
                throw new ReparsePointPathException("Capture storage cannot use reparse points.");
            if ((attributes & FileAttributes.Directory) == 0)
                throw new IOException("A capture directory is unavailable.");
        }
    }

    private static void CheckRegularFile(string path)
    {
        if ((File.GetAttributes(path) & (FileAttributes.ReparsePoint | FileAttributes.Directory | FileAttributes.Device)) != 0)
            throw new IOException("A capture image is not a regular file.");
    }

    internal sealed class Lease(FileStream composite, List<FileStream> streams) : IDisposable
    {
        internal async Task<byte[]> ReadCompositeAsync(CancellationToken token)
        {
            composite.Position = 0;
            var bytes = new byte[checked((int)composite.Length)];
            await composite.ReadExactlyAsync(bytes, token).ConfigureAwait(false);
            return bytes;
        }

        internal Task CopyCompositeAsync(Stream target, CancellationToken token)
        {
            composite.Position = 0;
            return composite.CopyToAsync(target, token);
        }

        public void Dispose()
        {
            foreach (var stream in streams) stream.Dispose();
        }
    }

    // Keeps the one verified original open against writes and renames; its bytes can only be read through this lease.
    internal sealed class OriginalLease(FileStream original) : IDisposable
    {
        internal async Task<byte[]> ReadAsync(CancellationToken token)
        {
            original.Position = 0;
            var bytes = new byte[checked((int)original.Length)];
            await original.ReadExactlyAsync(bytes, token).ConfigureAwait(false);
            return bytes;
        }

        public void Dispose() => original.Dispose();
    }
}

// A directory on the way to a capture or export path is a reparse point (a symbolic link, a junction, or any other kind of reparse point).
// It is an IOException so every caller that already catches that keeps working; the export's folder check names it.
internal sealed class ReparsePointPathException(string message) : IOException(message);
