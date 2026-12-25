using System.ComponentModel;
using System.Runtime.ExceptionServices;
using System.Security.Cryptography;
using A0CameraStitcher.M3.Foundation.Storage;

namespace A0CameraStitcher.M3.Foundation;

/// <summary>
/// What the export needs to know about the app, to check a folder: the app's own folders by name (the Camera Agent's evidence, the app's
/// records and its settings), the same folders to be opened again and compared by identity, and the kind of volume a folder is on.
/// </summary>
internal sealed record WpdExportFolderRules(
    Func<string, bool> RefusesByName,
    IReadOnlyList<string> OwnFolders,
    Func<WpdExportFolderPath, WpdExportVolumeKind> VolumeKindOf);

/// <summary>
/// The one way a file is written into a chosen folder (#458): the composite of the output button and of the export button, and the
/// originals. The folder is checked in two steps (its form and the app's own folders by name, then, holding every folder on its way, the app's own folders by
/// identity), a staging file is made new and written, flushed, read back through the same handle against the expected length and SHA-256,
/// and only then given its name, without replacing a file that is there. Every failure is a <see cref="WpdExportException"/> whose
/// message names the step and never a path, a server or a name; the only file it removes is its own staging file, through its own handle.
/// </summary>
internal static class WpdVerifiedExport
{
    private const string StagingPrefix = ".a0-export-";
    private const string StagingSuffix = ".partial";
    // The Windows code for a name that is taken, kept as the inner error of a name found before the write, as the rename would give it.
    private const int ErrorFileExists = 80;
    // ERROR_HANDLE_DISK_FULL and ERROR_DISK_FULL: what Windows answers to a write when the volume has no room left.
    private const int ErrorHandleDiskFull = 39;
    private const int ErrorDiskFull = 112;

    /// <summary>The first step, which touches nothing: the form of the folder, then the app's own folders by name.</summary>
    internal static WpdExportFailure? FormProblem(WpdExportFolderRules rules, string? folder, out WpdExportFolderPath? path)
    {
        ArgumentNullException.ThrowIfNull(rules);
        path = WpdExportDestination.Parse(folder);
        if (path is null)
            return WpdExportFailure.NotFixedLocal;
        return rules.RefusesByName(path.FullPath) ? WpdExportFailure.OwnFolder : null;
    }

    /// <summary>
    /// Checks a folder the way a write does, and writes nothing. It touches the folder (on a share, the network), so the screen calls it
    /// off its own thread.
    /// </summary>
    internal static WpdExportFolderCheck Check(WpdExportFolderRules rules, string? folder)
    {
        if (FormProblem(rules, folder, out var path) is { } problem)
            return new WpdExportFolderCheck(problem);
        try
        {
            using var pins = Open(rules, path!, out var warnings);
            return new WpdExportFolderCheck(null, warnings);
        }
        catch (WpdExportException exception)
        {
            return new WpdExportFolderCheck(exception.Failure);
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException)
        {
            return new WpdExportFolderCheck(WpdExportFailure.Other);
        }
    }

    /// <summary>
    /// Writes one file into the folder and returns its full path. The work runs on a thread of its own; when it has not given the file its
    /// name within <paramref name="limit"/>, the export fails as <see cref="WpdExportFailure.TimedOut"/> and the staging file is removed
    /// through its handle when the work comes back. A rename that has begun before the limit is waited for, so that what is said is what
    /// happened.
    /// </summary>
    internal static async Task<string> PublishAsync(WpdExportFolderRules rules, WpdExportFolderPath folder, string fileName,
        Func<Stream, CancellationToken, Task> writeContent, long expectedBytes, string expectedSha256, TimeSpan limit,
        CancellationToken token, Action? afterFlushForTesting, Action<FileStream>? stagingForTesting)
    {
        ArgumentNullException.ThrowIfNull(rules);
        ArgumentNullException.ThrowIfNull(folder);
        ArgumentNullException.ThrowIfNull(writeContent);
        token.ThrowIfCancellationRequested();

        var destination = Path.Combine(folder.FullPath, fileName);
        var gate = new PublishGate();
        var stop = CancellationTokenSource.CreateLinkedTokenSource(token);
        var work = Task.Factory.StartNew(
            () => Write(rules, folder, destination, writeContent, expectedBytes, expectedSha256, gate, stop.Token,
                afterFlushForTesting, stagingForTesting),
            CancellationToken.None, TaskCreationOptions.LongRunning, TaskScheduler.Default);
        // The source is let go only when the work has come back: work that was given up on may still look at its token.
        _ = work.ContinueWith(_ => stop.Dispose(), CancellationToken.None, TaskContinuationOptions.ExecuteSynchronously,
            TaskScheduler.Default);

        Task finished;
        // The wait does not end with the caller's token: a cancelled work sees its own token (linked to the caller's), removes its staging
        // file and comes back, so that a cancelled export leaves nothing. Only the limit gives up on a work that does not come back.
        using (var wait = new CancellationTokenSource())
        {
            finished = await Task.WhenAny(work, Task.Delay(limit, wait.Token)).ConfigureAwait(false);
            wait.Cancel();
        }
        if (finished != work && gate.TryGiveUp())
        {
            try
            {
                stop.Cancel();
            }
            catch (ObjectDisposedException)
            {
                // The work came back in the meantime and its source was let go; there is nothing left to stop.
            }
            // Whatever the work ends with is no longer anybody's answer.
            _ = work.ContinueWith(task => _ = task.Exception, CancellationToken.None,
                TaskContinuationOptions.OnlyOnFaulted | TaskContinuationOptions.ExecuteSynchronously, TaskScheduler.Default);
            token.ThrowIfCancellationRequested();
            throw Fail(WpdExportFailure.TimedOut);
        }

        try
        {
            return await work.ConfigureAwait(false);
        }
        catch (TestHookException hook)
        {
            ExceptionDispatchInfo.Throw(hook.InnerException!);
            throw;
        }
        catch (OperationCanceledException) when (token.IsCancellationRequested)
        {
            throw;
        }
        catch (IOException exception) when (exception is not WpdExportException && IsDiskFull(exception))
        {
            // #469: the destination has no room left. Said as its own kind, so that the screen can say what to do. The staging file was
            // already taken back by the work.
            throw Fail(WpdExportFailure.DestinationFull, ErrorDiskFull);
        }
        catch (Exception exception) when (exception is not (WpdExportException or OperationCanceledException or OutOfMemoryException))
        {
            // A failure of the content or of the stream: its own message may hold a path, so only its kind is passed on.
            throw Fail(WpdExportFailure.Other);
        }
        catch (OperationCanceledException)
        {
            // Cancelled from inside (the work was given up on) while the caller still waits: the limit was reached.
            throw Fail(WpdExportFailure.TimedOut);
        }
    }

    // The work on its own thread: hold the folder, make the staging file, write, flush, check, name, flush.
    private static string Write(WpdExportFolderRules rules, WpdExportFolderPath folder, string destination,
        Func<Stream, CancellationToken, Task> writeContent, long expectedBytes, string expectedSha256, PublishGate gate,
        CancellationToken token, Action? afterFlushForTesting, Action<FileStream>? stagingForTesting)
    {
        using var pins = Open(rules, folder, out _);
        token.ThrowIfCancellationRequested();
        // Only advice: the rename below is what never replaces a file (a share may answer this from an old picture of the folder).
        if (Exists(destination))
            throw Fail(WpdExportFailure.NameTaken, ErrorFileExists);

        FileStream staging;
        try
        {
            staging = WindowsDurableFilePublisher.CreateLockedForVerifiedPublish(
                Path.Combine(folder.FullPath, StagingPrefix + Guid.NewGuid().ToString("N") + StagingSuffix));
        }
        catch (IOException exception) when (exception.InnerException is Win32Exception win32)
        {
            // A share where a file can be made but not removed is refused here: the staging file is asked for with DELETE, so that it can
            // always be taken back. Nothing is written straight under the final name instead.
            throw Fail(FailureOfError(WindowsDurableFilePublisher.ProblemOfError(win32.NativeErrorCode), win32.NativeErrorCode),
                win32.NativeErrorCode);
        }

        using (staging)
        {
            var named = false;
            try
            {
                writeContent(staging, token).GetAwaiter().GetResult();
                staging.Flush(flushToDisk: true);
                RunHook(afterFlushForTesting);
                if (stagingForTesting is not null)
                    RunHook(() => stagingForTesting(staging));
                Verify(staging, expectedBytes, expectedSha256, token);
                token.ThrowIfCancellationRequested();
                if (!gate.TryBeginPublish())
                    throw Fail(WpdExportFailure.TimedOut);
                try
                {
                    WindowsDurableFilePublisher.PublishLockedWithoutReplacing(staging, destination);
                }
                catch (WindowsDurableFilePublisher.ExportFolderException exception)
                {
                    throw Fail(FailureOfError(exception.Problem, exception.Win32Error), exception.Win32Error);
                }
                named = true;
                try
                {
                    staging.Flush(flushToDisk: true);
                }
                catch (IOException)
                {
                    // The bytes were flushed and checked before the file was named; this flush only hardens the name.
                }
                return destination;
            }
            catch when (!named)
            {
                try
                {
                    WindowsDurableFilePublisher.DeleteLocked(staging);
                }
                catch (IOException)
                {
                    // Keep the failure that stopped the write; the staging file is left as it is and is never removed by its name.
                }
                throw;
            }
        }
    }

    // Holds the folder and everything on its way, after the kind of volume and the server have been looked at, and compares each held
    // folder with the app's own folders by identity.
    private static WindowsDurableFilePublisher.ExportFolderPins Open(WpdExportFolderRules rules, WpdExportFolderPath path,
        out WpdExportWarnings warnings)
    {
        var kind = rules.VolumeKindOf(path);
        if (kind == WpdExportVolumeKind.Missing)
            throw Fail(WpdExportFailure.FolderMissing);
        if (kind == WpdExportVolumeKind.Unsupported)
            throw Fail(WpdExportFailure.NotFixedLocal);
        var network = kind == WpdExportVolumeKind.Network;
        var host = path.Host ?? (network && path.Form == WpdExportPathForm.Drive
            ? WpdExportDestination.HostOf(WindowsDurableFilePublisher.MappedShareOf(path.FullPath[0]))
            : null);
        if (host is not null && WpdExportDestination.IsThisComputer(host))
            throw Fail(WpdExportFailure.ThisComputerShare);

        WindowsDurableFilePublisher.ExportFolderPins pins;
        try
        {
            pins = WindowsDurableFilePublisher.PinExportFolder(path.FullPath, network);
        }
        catch (WindowsDurableFilePublisher.ExportFolderException exception)
        {
            throw Fail(FailureOf(exception.Problem), exception.Win32Error);
        }

        try
        {
            // On a fixed or a removable drive every folder on the way has an identity; one that cannot be read cannot be compared.
            if (!network && pins.Identities.Any(identity => identity is null))
                throw Fail(WpdExportFailure.Unsupported);
            foreach (var own in rules.OwnFolders)
            {
                // Read now, never kept from an earlier look: the folder may have been made, moved or reached by a new name since.
                if (WindowsDurableFilePublisher.IdentityOfExistingFolder(own, out _) is not { } ownIdentity)
                    continue;
                if (pins.Identities.Any(held => held is { } identity && identity.SameAs(ownIdentity) == true))
                    throw Fail(WpdExportFailure.OwnFolder);
            }

            warnings = kind switch
            {
                WpdExportVolumeKind.Removable => WpdExportWarnings.Removable,
                WpdExportVolumeKind.Network => WpdExportWarnings.Network,
                _ => WpdExportWarnings.None,
            };
            if (pins.Synced)
                warnings |= WpdExportWarnings.Synced;
            return pins;
        }
        catch
        {
            pins.Dispose();
            throw;
        }
    }

    // The bytes behind the handle, read back from the start, must be the expected length and SHA-256.
    private static void Verify(FileStream staging, long expectedBytes, string expectedSha256, CancellationToken token)
    {
        if (staging.Length != expectedBytes)
            throw Fail(WpdExportFailure.NotVerified);
        staging.Position = 0;
        using var hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        var buffer = new byte[128 * 1024];
        long total = 0;
        int read;
        while ((read = staging.Read(buffer, 0, buffer.Length)) > 0)
        {
            token.ThrowIfCancellationRequested();
            hash.AppendData(buffer, 0, read);
            total += read;
        }
        if (total != expectedBytes ||
            !string.Equals(Convert.ToHexString(hash.GetHashAndReset()), expectedSha256, StringComparison.OrdinalIgnoreCase))
            throw Fail(WpdExportFailure.NotVerified);
    }

    private static bool Exists(string path)
    {
        try
        {
            return File.Exists(path) || Directory.Exists(path);
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException)
        {
            return false;
        }
    }

    private static void RunHook(Action? hook)
    {
        if (hook is null)
            return;
        try
        {
            hook();
        }
        catch (Exception exception)
        {
            throw new TestHookException(exception);
        }
    }

    internal static WpdExportFailure FailureOf(WindowsDurableFilePublisher.ExportFolderProblem problem) => problem switch
    {
        WindowsDurableFilePublisher.ExportFolderProblem.Missing or WindowsDurableFilePublisher.ExportFolderProblem.NotADirectory =>
            WpdExportFailure.FolderMissing,
        WindowsDurableFilePublisher.ExportFolderProblem.ReparsePoint => WpdExportFailure.ReparsePoint,
        WindowsDurableFilePublisher.ExportFolderProblem.AccessDenied => WpdExportFailure.AccessDenied,
        WindowsDurableFilePublisher.ExportFolderProblem.Unsupported => WpdExportFailure.Unsupported,
        WindowsDurableFilePublisher.ExportFolderProblem.NameTaken => WpdExportFailure.NameTaken,
        _ => WpdExportFailure.Other,
    };

    // #469: making the staging file or naming the file can meet a full volume too; the Windows code says so where the folder's table
    // of problems has no kind for it.
    private static WpdExportFailure FailureOfError(WindowsDurableFilePublisher.ExportFolderProblem problem, int win32Error) =>
        win32Error is ErrorHandleDiskFull or ErrorDiskFull ? WpdExportFailure.DestinationFull : FailureOf(problem);

    // Whether a failed write says that the volume is full: the Windows code in the low word of an HRESULT of the Win32 facility.
    internal static bool IsDiskFull(IOException exception)
    {
        var result = unchecked((uint)exception.HResult);
        return (result & 0xFFFF0000) == 0x80070000 && (result & 0xFFFF) is ErrorHandleDiskFull or ErrorDiskFull;
    }

    // The message names the step only. The Windows code, when there is one, is kept as the inner exception (its text has no path).
    private static WpdExportException Fail(WpdExportFailure failure, int win32Error = 0) =>
        new(failure, MessageOf(failure), win32Error == 0 ? null : new Win32Exception(win32Error));

    private static string MessageOf(WpdExportFailure failure) => failure switch
    {
        WpdExportFailure.NameTaken => "A file of that name is already in the export folder.",
        WpdExportFailure.FolderMissing => "The export folder is not there.",
        WpdExportFailure.NotFixedLocal => "The export folder is not in a form or on a kind of drive that is written to.",
        WpdExportFailure.ReparsePoint => "A folder on the way to the export folder stands for another place.",
        WpdExportFailure.OwnFolder => "An export cannot be written into the Camera Agent's evidence or the app's own records and settings.",
        WpdExportFailure.AccessDenied => "The export folder does not let a file be written and removed.",
        WpdExportFailure.Unsupported => "The export folder cannot be written to with the checks the export needs.",
        WpdExportFailure.NotVerified => "The written file did not read back as the expected bytes.",
        WpdExportFailure.TimedOut => "The export did not finish within its time.",
        WpdExportFailure.ThisComputerShare => "A share of this PC is not written to; its folder is chosen from its drive.",
        WpdExportFailure.DestinationFull => "The export folder's drive has no room left for the file.",
        _ => "The export could not be written.",
    };

    // Open, then either name the file (the work does it) or give up waiting (the caller does it); never both.
    private sealed class PublishGate
    {
        private const int Working = 0;
        private const int Publishing = 1;
        private const int GivenUp = 2;
        private int _state;

        internal bool TryBeginPublish() => Interlocked.CompareExchange(ref _state, Publishing, Working) == Working;

        internal bool TryGiveUp() => Interlocked.CompareExchange(ref _state, GivenUp, Working) == Working;
    }

    // A failure of a test's own hook, passed back to the test as it was thrown.
    private sealed class TestHookException(Exception inner) : Exception("A test hook failed.", inner);
}
