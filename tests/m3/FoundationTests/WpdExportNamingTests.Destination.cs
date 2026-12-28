using System.Diagnostics;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Text;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.Storage;

// The folder of an export since #458: a drive or a network share, a removable drive and a network share with a warning, the app's own
// folders refused by any other name, and a write that is read back before it is given its name. Every folder here is a temporary one below
// the system temporary folder. Nothing reaches a network: a share is either only parsed, refused by its server before anything is opened,
// or given a kind by the test's own VolumeKindOf on a folder of this PC.
static partial class WpdExportNamingTests
{
    private const string Marker = "zq458marker";
    private const uint DddRemoveDefinition = 0x00000002;
    private const uint DddExactMatchOnRemove = 0x00000004;

    // Only the forms X:\... and \\server\share\... are taken, written exactly as Windows writes them back. Nothing here touches a folder.
    internal static Task DestinationFormsAreReadStrictlyAsync()
    {
        foreach (var (folder, form, host) in new (string Folder, WpdExportPathForm Form, string? Host)[]
                 {
                     (@"C:\", WpdExportPathForm.Drive, null),
                     (@"C:\out", WpdExportPathForm.Drive, null),
                     (@"D:\a b\c", WpdExportPathForm.Drive, null),
                     (@"C:\out\", WpdExportPathForm.Drive, null),
                     (@"\\server\share", WpdExportPathForm.Share, "server"),
                     (@"\\server\share\dir", WpdExportPathForm.Share, "server"),
                     (@"\\server.example\share\dir\", WpdExportPathForm.Share, "server.example"),
                 })
        {
            var parsed = WpdExportDestination.Parse(folder);
            Check.True(parsed is not null && parsed.FullPath == folder && parsed.Form == form && parsed.Host == host, "A form that is taken: " + folder);
        }

        foreach (var folder in new[]
                 {
                     null, "", "   ", "C:", "relative", @"relative\dir", @"\rooted", "C:out", "C:/out", @"C:\out\..\out", @"C:\out\.",
                     @"\\?\C:\out", @"\\.\C:\out", @"\\?\UNC\server\share", @"\\.\PhysicalDrive0",
                     @"C:\out:stream", @"C:\out\x.txt:stream:$DATA", @"\\server\share:stream",
                     @"\\wsl$\Ubuntu", @"\\WSL$\Ubuntu\home", @"\\wsl.localhost\Ubuntu", @"\\WSL.LOCALHOST\Ubuntu\home",
                     @"\\server", @"\\server\",
                 })
        {
            Check.True(WpdExportDestination.Parse(folder) is null, "A form that is not taken: " + (folder ?? "(null)"));
        }

        Check.Equal<string?>("server", WpdExportDestination.HostOf(@"\\server\share"));
        Check.Equal<string?>(null, WpdExportDestination.HostOf(@"C:\out"));
        Check.Equal<string?>(null, WpdExportDestination.HostOf(null));
        return Task.CompletedTask;
    }

    // A share of this PC reaches its folders by another name, so it is refused by its server, before anything is opened.
    internal static Task DestinationKnowsThisComputerByItsNamesAsync()
    {
        foreach (var host in new[]
                 {
                     "localhost", "LOCALHOST", "localhost.", "a.localhost", "127.0.0.1", "127.1.2.3", "::1", "0--1.ipv6-literal.net", "0.0.0.0",
                     Environment.MachineName, Environment.MachineName.ToLowerInvariant(),
                 })
        {
            Check.True(WpdExportDestination.IsThisComputer(host), "This PC: " + host);
        }

        // An address of the documentation range is not this PC; its name is compared only, never looked up.
        Check.False(WpdExportDestination.IsThisComputer("192.0.2.1"), "An address that is not this PC's.");
        Check.False(WpdExportDestination.IsThisComputer("a0-not-this-pc.invalid"), "A name that is not this PC's.");
        return Task.CompletedTask;
    }

    // H1: the app's own folders are refused by any other name of the same folder, and nothing is written into them. A junction is a reparse
    // point that stands for another place (refused as such); a drive letter made for a folder and a share of this PC are refused as the app's
    // own folders; a short 8.3 name is not the full path of its folder, so it is refused as a form that is not written to.
    internal static async Task DestinationRefusesTheAppsOwnFoldersByAnyOtherNameAsync()
    {
        using var fixture = await ExportFixture.CreateAsync();
        var app = Path.Combine(fixture.Directory, "A0CameraStitcher");
        var evidence = Path.Combine(app, "operator-wpd");
        var records = Path.Combine(app, "operator-wpd-review");
        var settings = System.IO.Directory.CreateDirectory(Path.Combine(app, WpdExportPreferencesStore.FolderName)).FullName;
        var own = new[] { evidence, records, settings };
        Check.True(own.All(System.IO.Directory.Exists), "The fixture made the three folders.");
        var before = ContentsOf(own);

        // A junction to each of them.
        foreach (var target in own)
        {
            var junction = Path.Combine(fixture.Directory, "junction-" + Path.GetFileName(target));
            if (!TryMakeJunction(junction, target))
            {
                Console.WriteLine("  skipped: a junction could not be made on this PC");
                break;
            }
            try
            {
                await ExpectRefusedEverywhereAsync(fixture, junction, WpdExportFailure.ReparsePoint);
            }
            finally
            {
                System.IO.Directory.Delete(junction);
            }
        }

        // A drive letter made for the evidence folder. It is always taken away again.
        if (OperatingSystem.IsWindows() && FreeDriveLetter() is { } letter)
        {
            var device = letter + ":";
            if (DefineDosDevice(0, device, evidence))
            {
                try
                {
                    await ExpectRefusedEverywhereAsync(fixture, device + Path.DirectorySeparatorChar, WpdExportFailure.OwnFolder);
                    await ExpectRefusedEverywhereAsync(fixture, device + Path.DirectorySeparatorChar + "pairs", WpdExportFailure.OwnFolder);
                }
                finally
                {
                    if (!DefineDosDevice(DddRemoveDefinition | DddExactMatchOnRemove, device, evidence))
                        DefineDosDevice(DddRemoveDefinition, device, null);
                }
                Check.False(System.IO.Directory.Exists(device + Path.DirectorySeparatorChar), "The drive letter made for the test is gone.");
            }
            else
            {
                Console.WriteLine("  skipped: a drive letter could not be made for a folder on this PC");
            }
        }

        // The short 8.3 name of each folder, where the volume makes short names. The full path of such a name is the long name, so the name
        // is refused by its form before the folder is looked at.
        foreach (var target in own)
        {
            if (ShortPathOf(target) is not { } shortName || string.Equals(shortName, target, StringComparison.OrdinalIgnoreCase))
            {
                Console.WriteLine("  skipped: short 8.3 names are not made on this volume");
                break;
            }
            await ExpectRefusedEverywhereAsync(fixture, shortName, WpdExportFailure.NotFixedLocal);
        }

        // A share of this PC: refused by its server before anything is opened, so the refusal needs no rights. Only an administrator's
        // share reaches the folder, so only then is it checked that the alias would have reached it.
        var root = Path.GetPathRoot(evidence)!;
        var rest = evidence[root.Length..];
        foreach (var host in new[] { "localhost", "127.0.0.1", Environment.MachineName })
        {
            var share = $@"\\{host}\{char.ToUpperInvariant(root[0])}$\{rest}";
            await ExpectRefusedEverywhereAsync(fixture, share, WpdExportFailure.ThisComputerShare);
        }
        if (IsAdministrator())
        {
            var adminShare = $@"\\localhost\{char.ToUpperInvariant(root[0])}$\{rest}";
            Check.True(System.IO.Directory.Exists(adminShare), "The share of this PC reaches the evidence folder, so the refusal matters.");
        }
        else
        {
            Console.WriteLine("  skipped: the administrator's share is not checked to reach the folder without administrator rights");
        }

        Check.SequenceEqual(before, ContentsOf(own));
    }

    // H3: a staging file that does not read back as the composite is never given its name, the file that is there keeps its bytes, and no
    // staging file is left. A file that comes under the name after the look is not replaced.
    internal static async Task DestinationNeverPublishesAFileThatDoesNotReadBackAsync()
    {
        using var fixture = await ExportFixture.CreateAsync();
        var folder = fixture.MakeFolder("verified");
        byte[] kept = [0xff, 0xd8, 7, 7, 0xff, 0xd9];
        var keep = Path.Combine(folder, "keep.jpg");
        File.WriteAllBytes(keep, kept);

        foreach (var (what, change) in new (string What, Action<FileStream> Change)[]
                 {
                     ("one byte changed", staging =>
                     {
                         staging.Position = 2;
                         staging.WriteByte(0x00);
                         staging.Flush(flushToDisk: true);
                     }),
                     ("cut short", staging =>
                     {
                         staging.SetLength(staging.Length - 1);
                         staging.Flush(flushToDisk: true);
                     }),
                     ("one byte added", staging =>
                     {
                         staging.Position = staging.Length;
                         staging.WriteByte(0x00);
                         staging.Flush(flushToDisk: true);
                     }),
                 })
        {
            fixture.Service.StagingForTesting = change;
            await ExpectFailureAsync(WpdExportFailure.NotVerified,
                () => fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, "A0_0001.jpg"));
            await ExpectFailureAsync(WpdExportFailure.NotVerified,
                () => fixture.Service.ExportAsync(fixture.Accepted, Path.Combine(folder, "chosen.jpg")));
            Check.SequenceEqual(new[] { "keep.jpg" }, NamesIn(folder));
            Check.Equal(Sha(kept), Sha(File.ReadAllBytes(keep)));
            Console.WriteLine("  wpd-export-destination a staging file that was " + what + " is not given its name");
        }

        // A file that comes under the name after the look: the rename does not replace it, and the staging file goes.
        var late = Path.Combine(folder, "late.jpg");
        fixture.Service.StagingForTesting = _ => File.WriteAllBytes(late, kept);
        await ExpectFailureAsync(WpdExportFailure.NameTaken, () => fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, "late.jpg"));
        Check.Equal(Sha(kept), Sha(File.ReadAllBytes(late)));
        Check.False(System.IO.Directory.EnumerateFileSystemEntries(folder, ".a0-export-*").Any(), "No staging file is left.");

        // A name that is there before the press is refused, and the file keeps its bytes.
        fixture.Service.StagingForTesting = null;
        await ExpectFailureAsync(WpdExportFailure.NameTaken, () => fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, "keep.jpg"));
        Check.Equal(Sha(kept), Sha(File.ReadAllBytes(keep)));

        // The shared entry: content that is not the expected length or SHA-256 is not given its name.
        byte[] other = [1, 2, 3];
        await ExpectFailureAsync(WpdExportFailure.NotVerified,
            () => fixture.Service.PublishVerifiedIntoFolderAsync(folder, "other.jpg", Writes(other), other.Length, Sha([1, 2, 4])));
        await ExpectFailureAsync(WpdExportFailure.NotVerified,
            () => fixture.Service.PublishVerifiedIntoFolderAsync(folder, "other.jpg", Writes(other), other.Length + 1, Sha(other)));
        Check.False(File.Exists(Path.Combine(folder, "other.jpg")), "Content that does not read back is not given its name.");

        // Without a change the same writes go through.
        var written = await fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, "A0_0001.jpg");
        Check.SequenceEqual(fixture.Composite, File.ReadAllBytes(written));
        var published = await fixture.Service.PublishVerifiedIntoFolderAsync(folder, "other.jpg", Writes(other), other.Length, Sha(other));
        Check.Equal(Path.Combine(folder, "other.jpg"), published);
        Check.SequenceEqual(other, File.ReadAllBytes(published));
        Check.False(System.IO.Directory.EnumerateFileSystemEntries(folder, ".a0-export-*").Any(), "No staging file is left.");
    }

    // H3, H4: a write that does not finish in time is given up on and never given its name; its staging file is removed through its handle
    // when the work comes back. A cancelled write is a cancellation and leaves nothing.
    internal static async Task DestinationGivesUpAWriteThatDoesNotFinishAsync()
    {
        using var fixture = await ExportFixture.CreateAsync();
        var folder = fixture.MakeFolder("slow");
        byte[] bytes = [0xff, 0xd8, 5, 0xff, 0xd9];
        fixture.Service.WriteLimit = TimeSpan.FromMilliseconds(300);

        var thrown = await CatchAsync(() => fixture.Service.PublishVerifiedIntoFolderAsync(folder, "slow.jpg", async (stream, token) =>
        {
            await stream.WriteAsync(bytes, token);
            await Task.Delay(Timeout.Infinite, token);
        }, bytes.Length, Sha(bytes)));
        Check.True(thrown is WpdExportException { Failure: WpdExportFailure.TimedOut }, "A write past its limit fails as timed out.");
        Check.False(File.Exists(Path.Combine(folder, "slow.jpg")), "A write past its limit is never given its name.");
        await TestWaits.PollUntilAsync(() => !System.IO.Directory.EnumerateFileSystemEntries(folder, ".a0-export-*").Any(),
            "the staging file of the given-up write is removed through its handle");

        fixture.Service.WriteLimit = WpdExportTimeouts.Write;
        using var cancel = new CancellationTokenSource();
        var cancelled = await CatchAsync(() => fixture.Service.PublishVerifiedIntoFolderAsync(folder, "cancelled.jpg", (stream, token) =>
        {
            cancel.Cancel();
            token.ThrowIfCancellationRequested();
            return stream.WriteAsync(bytes, token).AsTask();
        }, bytes.Length, Sha(bytes), cancel.Token));
        Check.True(cancelled is OperationCanceledException, "A cancelled write is a cancellation.");
        Check.False(System.IO.Directory.EnumerateFileSystemEntries(folder).Any(), "A cancelled write leaves nothing.");

        var written = await fixture.Service.PublishVerifiedIntoFolderAsync(folder, "slow.jpg", Writes(bytes), bytes.Length, Sha(bytes));
        Check.SequenceEqual(bytes, File.ReadAllBytes(written));
    }

    // H6: no failure says a path, a folder name or a file name, in its message, its text or its inner errors.
    internal static async Task DestinationFailuresNameNoPathAsync()
    {
        using var fixture = await ExportFixture.CreateAsync();
        var root = fixture.MakeFolder(Marker + "-root");
        byte[] bytes = [0xff, 0xd8, 6, 0xff, 0xd9];
        File.WriteAllBytes(Path.Combine(root, Marker + ".jpg"), [1]);
        var aFile = Path.Combine(root, Marker + "-file");
        File.WriteAllBytes(aFile, [1]);

        var failures = new List<Exception?>
        {
            await CatchAsync(() => fixture.Service.ExportToFolderAsync(fixture.Accepted, Path.Combine(root, Marker + "-missing"), "A0_0001.jpg")),
            await CatchAsync(() => fixture.Service.ExportToFolderAsync(fixture.Accepted, root, Marker + ".jpg")),
            await CatchAsync(() => fixture.Service.ExportToFolderAsync(fixture.Accepted, aFile, "A0_0001.jpg")),
            await CatchAsync(() => fixture.Service.ExportAsync(fixture.Accepted, Path.Combine(root, Marker + "-nope", Marker + ".jpg"))),
            await CatchAsync(() => fixture.Service.PublishVerifiedIntoFolderAsync(root, Marker + "-throws.jpg",
                (_, _) => throw new IOException("Could not write into " + root), bytes.Length, Sha(bytes))),
            await CatchAsync(() => fixture.Service.PublishVerifiedIntoFolderAsync(root, Marker + "-other.jpg", Writes(bytes), bytes.Length,
                Sha([0]))),
            await CatchAsync(() => fixture.Service.ExportToFolderAsync(fixture.Accepted,
                $@"\\localhost\{char.ToUpperInvariant(root[0])}$\{root[Path.GetPathRoot(root)!.Length..]}", "A0_0001.jpg")),
        };

        fixture.Service.StagingForTesting = staging =>
        {
            staging.SetLength(1);
            staging.Flush(flushToDisk: true);
        };
        failures.Add(await CatchAsync(() => fixture.Service.ExportToFolderAsync(fixture.Accepted, root, Marker + "-bad.jpg")));
        fixture.Service.StagingForTesting = null;

        fixture.Service.WriteLimit = TimeSpan.FromMilliseconds(300);
        failures.Add(await CatchAsync(() => fixture.Service.PublishVerifiedIntoFolderAsync(root, Marker + "-slow.jpg", async (stream, token) =>
        {
            await stream.WriteAsync(bytes, token);
            await Task.Delay(Timeout.Infinite, token);
        }, bytes.Length, Sha(bytes))));
        fixture.Service.WriteLimit = WpdExportTimeouts.Write;
        await TestWaits.PollUntilAsync(() => !System.IO.Directory.EnumerateFileSystemEntries(root, ".a0-export-*").Any(),
            "the staging file of the given-up write is removed through its handle");

        var link = Path.Combine(root, Marker + "-link");
        try
        {
            System.IO.Directory.CreateSymbolicLink(link, fixture.MakeFolder(Marker + "-target"));
            failures.Add(await CatchAsync(() => fixture.Service.ExportToFolderAsync(fixture.Accepted, link, "A0_0001.jpg")));
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            Console.WriteLine("  skipped: a symbolic link could not be made on this PC");
        }

        foreach (var failure in failures)
        {
            Check.True(failure is WpdExportException, "Every failure here is a typed export failure: " + failure?.GetType().Name);
            Check.False(TextOf(failure!).Contains(Marker, StringComparison.OrdinalIgnoreCase),
                $"The failure {((WpdExportException)failure!).Failure} says no path.");
        }

        if (System.IO.Directory.Exists(link))
            System.IO.Directory.Delete(link);
    }

    // A removable drive and a network share are written to with a warning; a kind of drive that is not written to is refused. The kind is
    // given by the test, on a folder of this PC, so no removable drive and no network is needed.
    internal static async Task DestinationWarnsAboutRemovableAndNetworkFoldersAndStillWritesAsync()
    {
        using var fixture = await ExportFixture.CreateAsync();
        var folder = fixture.MakeFolder("kinds");

        foreach (var (kind, warning, name) in new (WpdExportVolumeKind Kind, WpdExportWarnings Warning, string Name)[]
                 {
                     (WpdExportVolumeKind.Removable, WpdExportWarnings.Removable, "A0_0001.jpg"),
                     (WpdExportVolumeKind.Network, WpdExportWarnings.Network, "A0_0002.jpg"),
                 })
        {
            fixture.Service.VolumeKindOf = _ => kind;
            var check = fixture.Service.CheckFolder(folder);
            Check.True(check.Failure is null && check.Warnings == warning, $"A {kind} folder is taken with its warning.");
            Check.Equal<WpdExportFailure?>(null, fixture.Service.FolderProblem(folder));
            var written = await fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, name);
            Check.SequenceEqual(fixture.Composite, File.ReadAllBytes(written));
        }

        fixture.Service.VolumeKindOf = _ => WpdExportVolumeKind.Unsupported;
        Check.Equal<WpdExportFailure?>(WpdExportFailure.NotFixedLocal, fixture.Service.FolderProblem(folder));
        await ExpectFailureAsync(WpdExportFailure.NotFixedLocal, () => fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, "A0_0003.jpg"));
        fixture.Service.VolumeKindOf = _ => WpdExportVolumeKind.Missing;
        Check.Equal<WpdExportFailure?>(WpdExportFailure.FolderMissing, fixture.Service.FolderProblem(folder));

        // The app's own folders stay refused on any kind.
        fixture.Service.VolumeKindOf = _ => WpdExportVolumeKind.Removable;
        var evidence = Path.Combine(fixture.Directory, "A0CameraStitcher", "operator-wpd");
        Check.Equal<WpdExportFailure?>(WpdExportFailure.OwnFolder, fixture.Service.FolderProblem(evidence));

        fixture.Service.VolumeKindOf = WpdExportDestination.KindOf;
        Check.SequenceEqual(new[] { "A0_0001.jpg", "A0_0002.jpg" }, NamesIn(folder));
    }

    // The shared entry checks the name and the facts of the file before it touches the folder.
    internal static async Task DestinationSharedEntryChecksItsArgumentsAsync()
    {
        using var fixture = await ExportFixture.CreateAsync();
        var folder = fixture.MakeFolder("shared");
        byte[] bytes = [0xff, 0xd8, 8, 0xff, 0xd9];

        await Check.ThrowsAsync<ArgumentNullException>(() => fixture.Service.PublishVerifiedIntoFolderAsync(folder, "a.jpg", null!, bytes.Length, Sha(bytes)));
        foreach (var name in new[] { "", "x.png", @"sub\x.jpg", "con.jpg", "x.jpg:s" })
        {
            await Check.ThrowsAsync<InvalidDataException>(
                () => fixture.Service.PublishVerifiedIntoFolderAsync(folder, name, Writes(bytes), bytes.Length, Sha(bytes)));
        }
        foreach (var (length, sha) in new (long Length, string Sha)[]
                 {
                     (0, Sha(bytes)), (-1, Sha(bytes)), (WpdPairReviewFiles.MaximumImageBytes + 1, Sha(bytes)), (bytes.Length, "xyz"), (bytes.Length, ""),
                 })
        {
            await Check.ThrowsAsync<InvalidDataException>(
                () => fixture.Service.PublishVerifiedIntoFolderAsync(folder, "a.jpg", Writes(bytes), length, sha));
        }
        await ExpectFailureAsync(WpdExportFailure.NotFixedLocal,
            () => fixture.Service.PublishVerifiedIntoFolderAsync("relative", "a.jpg", Writes(bytes), bytes.Length, Sha(bytes)));
        await ExpectFailureAsync(WpdExportFailure.OwnFolder, () => fixture.Service.PublishVerifiedIntoFolderAsync(
            Path.Combine(fixture.Directory, "A0CameraStitcher", "operator-wpd"), "a.jpg", Writes(bytes), bytes.Length, Sha(bytes)));
        Check.False(System.IO.Directory.EnumerateFileSystemEntries(folder).Any(), "Nothing is written for a refused argument.");
    }

    // #469: the two Windows codes of a full volume, read from the HRESULT of a failed write. Another code, or the same number outside
    // the Win32 facility, is not a full volume.
    internal static Task DestinationFullIsReadFromTheWin32CodeOfAWriteFailureAsync()
    {
        foreach (var (result, full) in new (uint Result, bool Full)[]
                 {
                     (0x80070070, true), (0x80070027, true),
                     (0x80070026, false), (0x80070028, false), (0x8007006F, false), (0x80070071, false),
                     (0x80070005, false), (0x80070020, false), (0x80070040, false),
                     (0x80131620, false), (0x80130070, false), (0x80130027, false), (0x00000070, false), (0x00000027, false), (0, false),
                 })
        {
            Check.True(WpdVerifiedExport.IsDiskFull(new IOException("synthetic", unchecked((int)result))) == full,
                $"0x{result:X8} is{(full ? string.Empty : " not")} a full volume.");
        }
        Check.False(WpdVerifiedExport.IsDiskFull(new IOException("synthetic")), "A plain IOException is not a full volume.");
        return Task.CompletedTask;
    }

    // #469: a write that meets a full volume, before its first byte, half-way or after the last one, is its own kind. Nothing is left
    // (no staging file, no file of the name), the file that was there stays, no path is said, and the same name writes afterwards.
    internal static async Task DestinationFullDuringTheWriteIsItsOwnKindAndLeavesNothingAsync()
    {
        using var fixture = await ExportFixture.CreateAsync();
        var folder = fixture.MakeFolder(Marker + "-full");
        byte[] kept = [1, 2, 3];
        var keep = Path.Combine(folder, "keep.jpg");
        File.WriteAllBytes(keep, kept);
        byte[] bytes = [0xff, 0xd8, 9, 0xff, 0xd9];

        foreach (var result in new uint[] { 0x80070070, 0x80070027 })
        {
            foreach (var writtenBytes in new[] { 0, 2, bytes.Length })
            {
                var exception = await CatchAsync(() => fixture.Service.PublishVerifiedIntoFolderAsync(folder, "full.jpg",
                    async (stream, token) =>
                    {
                        await stream.WriteAsync(bytes.AsMemory(0, writtenBytes), token);
                        throw new IOException("No room in " + folder, unchecked((int)result));
                    }, bytes.Length, Sha(bytes)));
                if (exception is not WpdExportException typed)
                    throw new InvalidOperationException($"Expected a typed export failure, got {exception?.GetType().Name ?? "no exception"}.");
                Check.Equal(WpdExportFailure.DestinationFull, typed.Failure);
                Check.False(TextOf(typed).Contains(Marker, StringComparison.OrdinalIgnoreCase), "The failure says no path.");
                Check.SequenceEqual(new[] { "keep.jpg" }, NamesIn(folder));
                Check.SequenceEqual(kept, File.ReadAllBytes(keep));
            }
        }

        var written = await fixture.Service.PublishVerifiedIntoFolderAsync(folder, "full.jpg", Writes(bytes), bytes.Length, Sha(bytes));
        Check.SequenceEqual(bytes, File.ReadAllBytes(written));
    }

    // #469: an IOException that does not say the volume is full is the general kind, as before.
    internal static async Task DestinationFullIsNotSaidForAnotherWriteFailureAsync()
    {
        using var fixture = await ExportFixture.CreateAsync();
        var folder = fixture.MakeFolder("not-full");
        byte[] bytes = [0xff, 0xd8, 9, 0xff, 0xd9];

        foreach (var failure in new[]
                 {
                     new IOException("synthetic"),
                     new IOException("synthetic", unchecked((int)0x80070005)),
                     new IOException("synthetic", unchecked((int)0x80070020)),
                     new IOException("synthetic", unchecked((int)0x80070040)),
                     new IOException("synthetic", unchecked((int)0x80130070)),
                 })
        {
            await ExpectFailureAsync(WpdExportFailure.Other, () => fixture.Service.PublishVerifiedIntoFolderAsync(folder, "a.jpg",
                (_, _) => throw failure, bytes.Length, Sha(bytes)));
            Check.False(System.IO.Directory.EnumerateFileSystemEntries(folder).Any(), "A failed write leaves nothing.");
        }
    }

    // #469: making the staging file and naming it cannot meet a full volume without one, and the export has no seam for their codes, so
    // the function that picks the kind from the Windows code is asked directly. The two places that call it are not run by this test.
    internal static Task DestinationFullIsSaidForTheWindowsCodesOfStagingAndNamingAsync()
    {
        var method = typeof(WpdVerifiedExport).GetMethod("FailureOfError", BindingFlags.Static | BindingFlags.NonPublic)
            ?? throw new InvalidOperationException("The function that picks the kind from the Windows code is not there.");
        WpdExportFailure KindOf(WindowsDurableFilePublisher.ExportFolderProblem problem, int code) =>
            (WpdExportFailure)method.Invoke(null, [problem, code])!;

        foreach (var code in new[] { 39, 112 })
        {
            foreach (var problem in Enum.GetValues<WindowsDurableFilePublisher.ExportFolderProblem>())
                Check.Equal(WpdExportFailure.DestinationFull, KindOf(problem, code));
        }

        // Every other code keeps the kind of the folder's table.
        foreach (var code in new[] { 0, 1, 2, 5, 32, 38, 40, 80, 111, 113, 183 })
        {
            var problem = WindowsDurableFilePublisher.ProblemOfError(code);
            Check.Equal(WpdVerifiedExport.FailureOf(problem), KindOf(problem, code));
        }
        Check.Equal(WpdExportFailure.ReparsePoint, KindOf(WindowsDurableFilePublisher.ExportFolderProblem.ReparsePoint, 0));

        // The two places are read in the source instead: the making of the staging file and the naming each hand their Windows code to
        // that function, and nothing else calls it. A place that went back to the table of the folder alone would be seen here.
        var source = File.ReadAllText(Path.Combine(WpdCameraAgentProtocolV3Tests.FindRepositoryRoot(),
            "src", "m3", "Foundation", "Transactions", "WpdVerifiedExport.cs"));
        // Each line is looked for from its first column on, so that a line that was turned into a comment is not taken for it.
        Check.True(source.Contains(
                "\n            throw Fail(FailureOfError(WindowsDurableFilePublisher.ProblemOfError(win32.NativeErrorCode), win32.NativeErrorCode),",
                StringComparison.Ordinal),
            "The making of the staging file picks the kind from its Windows code.");
        Check.True(source.Contains(
                "\n                    throw Fail(FailureOfError(exception.Problem, exception.Win32Error), exception.Win32Error);",
                StringComparison.Ordinal),
            "The naming picks the kind from its Windows code.");
        Check.Equal(3, source.Split("FailureOfError(", StringSplitOptions.None).Length - 1);
        return Task.CompletedTask;
    }

    private static async Task ExpectRefusedEverywhereAsync(ExportFixture fixture, string folder, WpdExportFailure expected)
    {
        byte[] bytes = [0xff, 0xd8, 9, 0xff, 0xd9];
        Check.Equal<WpdExportFailure?>(expected, fixture.Service.FolderProblem(folder));
        await ExpectFailureAsync(expected, () => fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, "A0_0458.jpg"));
        await ExpectFailureAsync(expected, () => fixture.Service.ExportAsync(fixture.Accepted, Path.Combine(folder, "chosen-0458.jpg")));
        await ExpectFailureAsync(expected,
            () => fixture.Service.PublishVerifiedIntoFolderAsync(folder, "one-0458.jpg", Writes(bytes), bytes.Length, Sha(bytes)));
    }

    // Every file below the folders, with its SHA-256, in a fixed order.
    private static List<string> ContentsOf(IEnumerable<string> folders) =>
        folders.SelectMany(folder => System.IO.Directory.EnumerateFiles(folder, "*", SearchOption.AllDirectories))
            .Order(StringComparer.OrdinalIgnoreCase)
            .Select(file => file + " " + Sha(File.ReadAllBytes(file)))
            .ToList();

    private static string[] NamesIn(string folder) =>
        System.IO.Directory.EnumerateFileSystemEntries(folder).Select(entry => Path.GetFileName(entry)!).Order(StringComparer.Ordinal).ToArray();

    private static string Sha(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes));

    private static Func<Stream, CancellationToken, Task> Writes(byte[] bytes) => (stream, token) => stream.WriteAsync(bytes, token).AsTask();

    // The message and the text of an exception and of every inner one.
    private static string TextOf(Exception exception)
    {
        var text = new StringBuilder();
        for (var each = exception; each is not null; each = each.InnerException)
            text.Append(each.Message).Append('\n').Append(each.ToString()).Append('\n');
        return text.ToString();
    }

    // A junction made with the command of Windows itself; false when it could not be made.
    private static bool TryMakeJunction(string junction, string target)
    {
        try
        {
            var start = new ProcessStartInfo("cmd.exe")
            {
                UseShellExecute = false,
                CreateNoWindow = true,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
            };
            start.ArgumentList.Add("/d");
            start.ArgumentList.Add("/c");
            start.ArgumentList.Add("mklink");
            start.ArgumentList.Add("/J");
            start.ArgumentList.Add(junction);
            start.ArgumentList.Add(target);
            using var process = Process.Start(start);
            if (process is null)
                return false;
            process.StandardOutput.ReadToEnd();
            process.StandardError.ReadToEnd();
            process.WaitForExit();
            return process.ExitCode == 0 && System.IO.Directory.Exists(junction);
        }
        catch (Exception exception) when (exception is System.ComponentModel.Win32Exception or InvalidOperationException or IOException)
        {
            return false;
        }
    }

    private static char? FreeDriveLetter()
    {
        var used = DriveInfo.GetDrives().Select(drive => char.ToUpperInvariant(drive.Name[0])).ToHashSet();
        for (var letter = 'Z'; letter >= 'M'; --letter)
        {
            if (!used.Contains(letter) && !System.IO.Directory.Exists(letter + @":\"))
                return letter;
        }
        return null;
    }

    private static string? ShortPathOf(string path)
    {
        var buffer = new char[1024];
        var length = GetShortPathName(path, buffer, buffer.Length);
        return length == 0 || length >= buffer.Length ? null : new string(buffer, 0, length);
    }

    private static bool IsAdministrator()
    {
        if (!OperatingSystem.IsWindows())
            return false;
        using var identity = WindowsIdentity.GetCurrent();
        return new WindowsPrincipal(identity).IsInRole(WindowsBuiltInRole.Administrator);
    }

    [DllImport("kernel32.dll", EntryPoint = "DefineDosDeviceW", SetLastError = true, CharSet = CharSet.Unicode)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool DefineDosDevice(uint flags, string deviceName, string? targetPath);

    [DllImport("kernel32.dll", EntryPoint = "GetShortPathNameW", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern int GetShortPathName(string longPath, [Out] char[] shortPath, int bufferLength);
}
