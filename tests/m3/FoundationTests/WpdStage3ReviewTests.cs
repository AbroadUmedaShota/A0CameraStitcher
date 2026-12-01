using System.Runtime.InteropServices;
using System.Security.Cryptography;
using Microsoft.Win32.SafeHandles;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.Foundation.Storage;

static class WpdStage3ReviewTests
{
    private static WpdV3StateResult State(string sample) => WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(
        WpdCameraAgentProtocolV3Tests.Read(sample + ".response.json"), "wd-0002",
        WpdCameraAgentProtocolV3Tests.Registered).Value ?? throw new InvalidDataException("Expected a state fixture.");

    internal static Task CaptureUsesOnlyCurrentStage3StateAsync()
    {
        var ready = State("state-live-ready");
        foreach (int? stage in new int?[] { null, 0, 1, 2, 4 })
            Check.False(WpdStage3CaptureControls.CanCapture(stage, ready, ready.Placement.Serial, true),
                "Only an accepted stage 3 hello allows capture.");
        Check.True(WpdStage3CaptureControls.CanCapture(3, ready, ready.Placement.Serial, true),
            "The shown placement can be captured when the Agent permits it.");
        Check.False(WpdStage3CaptureControls.CanCapture(3, ready, ready.Placement.Serial + 1, true),
            "A different placement is not the position the operator saw.");
        Check.False(WpdStage3CaptureControls.CanCapture(3, ready, null, true), "No displayed placement is not permission.");
        Check.False(WpdStage3CaptureControls.CanCapture(3, ready, ready.Placement.Serial, false), "The review page cannot capture.");
        Check.False(WpdStage3CaptureControls.CanCapture(3, null, ready.Placement.Serial, true), "No state means no permission.");
        foreach (var sample in new[] { "state-hold-power-cycle", "state-holds-unreadable" })
        {
            var blocked = State(sample);
            Check.Equal(WpdStage3CaptureControls.CameraInspectionRequired, WpdStage3CaptureControls.CaptureBlocker(blocked));
            Check.False(WpdStage3CaptureControls.CanCapture(3, blocked, blocked.Placement.Serial, true),
                "A hold or unreadable holds blocks capture.");
        }
        Check.Equal<string?>(null, WpdStage3CaptureControls.CaptureBlocker(ready));
        return Task.CompletedTask;
    }

    internal static async Task WpdReviewVerifiesOpenAcceptAndExportAsync()
    {
        using var directory = new TestDirectory();
        var service = new WpdPairReviewService(directory.Path);
        var source = State("state-capture-composite-warning").Capture.Result!;
        var run = Path.Combine(directory.Path, "A0CameraStitcher", "operator-wpd", "pairs", source.RunId);
        var review = Path.Combine(run, "review", "uncalibrated-review.jpg");
        var fallback = Path.Combine(run, "review-fallback", "uncalibrated-review.jpg");
        var a = Path.Combine(run, "capture", "CAM-A", "original.jpg");
        var b = Path.Combine(run, "capture", "CAM-B", "original.jpg");
        byte[] composite = [0xff, 0xd8, 1, 0xff, 0xd9];
        byte[] originalA = [0xff, 0xd8, 2, 0xff, 0xd9];
        byte[] originalB = [0xff, 0xd8, 3, 0xff, 0xd9];
        Save(fallback, composite);
        Save(a, originalA);
        Save(b, originalB);
        var result = source with
        {
            Images = source.Images.Select(image =>
            {
                var bytes = image.Role == WpdV3ImageRole.Composite ? composite :
                    image.CameraAlias == "CAM-A" ? originalA : originalB;
                return image with { Bytes = bytes.Length, Sha256 = Convert.ToHexString(SHA256.HashData(bytes)) };
            }).ToArray()
        };
        var changed = (byte[])composite.Clone();
        changed[2] = 8;

        await Check.ThrowsAsync<InvalidDataException>(() => service.OpenAsync(result with { RunId = "../pairs" }));
        Save(fallback, changed);
        await Check.ThrowsAsync<InvalidDataException>(() => service.OpenAsync(result));
        Save(fallback, composite);
        Save(review, composite);
        await Check.ThrowsAsync<InvalidDataException>(() => service.OpenAsync(result));
        File.Delete(review);

        var pending = await service.OpenAsync(result);
        var facts = pending.Record.WpdPair!;
        Check.SequenceEqual(composite, pending.CompositeJpeg);
        Check.Equal("Pending", pending.Record.State);
        Check.Equal<int?>(2, pending.Record.Version);
        Check.Equal("WpdDual", pending.Record.CaptureRoute);
        Check.Equal("UnconfirmedPair", pending.Record.ReviewKind);
        Check.SequenceEqual(source.Warnings.Select(warning => warning.Code), facts.WarningCodes);
        Check.Equal(source.Record.Decision, facts.Decision);
        Check.Equal(source.Record.Gate, facts.Gate);
        Check.Equal(source.Record.Tolerance, facts.Tolerance);
        Check.Equal(source.Record.OverLine, facts.OverLine);

        var exportFolder = Directory.CreateDirectory(Path.Combine(directory.Path, "export")).FullName;
        var destination = Path.Combine(exportFolder, "export.jpg");
        await Check.ThrowsAsync<InvalidDataException>(() => service.ExportAsync(pending.Record, destination));
        Check.False(File.Exists(destination), "Opening a review does not write an export.");
        Save(a, changed);
        await Check.ThrowsAsync<InvalidDataException>(() => service.AcceptAsync(pending.Record));
        Save(a, originalA);
        var reopened = await service.OpenAsync(result);
        Check.Equal(pending.Record.UpdatedAtUtc, reopened.Record.UpdatedAtUtc);
        var accepted = await service.AcceptAsync(reopened.Record);
        Check.Equal("Accepted", accepted.State);
        Check.False(File.Exists(destination), "Acceptance does not write an export.");
        Check.SequenceEqual(facts.WarningCodes, accepted.WpdPair!.WarningCodes);

        Save(fallback, changed);
        await Check.ThrowsAsync<InvalidDataException>(() => service.ExportAsync(accepted, destination));
        var metadata = Path.Combine(directory.Path, "A0CameraStitcher", "operator-wpd-review");
        var metadataPath = Directory.EnumerateFiles(metadata, "*.json").Single();
        var approvedJson = File.ReadAllText(metadataPath);
        var approvedHash = facts.Images.Single(image => image.Role == "composite").Sha256;
        var changedHash = Convert.ToHexString(SHA256.HashData(changed));
        var changedJson = approvedJson.Replace(approvedHash, changedHash, StringComparison.Ordinal);
        Check.False(changedJson == approvedJson, "The fixture changes the accepted composite hash.");
        File.WriteAllText(metadataPath, changedJson);
        await Check.ThrowsAsync<InvalidDataException>(() => service.ExportAsync(accepted, destination));
        Check.False(File.Exists(destination), "Retaining the run ID cannot substitute a different accepted composite.");
        File.WriteAllText(metadataPath, approvedJson);
        Save(fallback, composite);
        await Check.ThrowsAsync<InvalidDataException>(() => service.ExportAsync(accepted, Path.Combine(run, "export.jpg")));
        var observedStagingFile = false;
        await service.ExportAsync(accepted, destination, afterFlushForTesting: () =>
        {
            observedStagingFile = true;
            var staging = Directory.EnumerateFiles(exportFolder, ".a0-export-*.partial").Single();
            Check.Throws<IOException>(() => File.Move(staging, Path.Combine(exportFolder, "swapped.jpg")));
            Check.Throws<IOException>(() => Directory.Move(exportFolder, Path.Combine(directory.Path, "redirected")));
            Check.Throws<IOException>(() => File.WriteAllBytes(staging, changed));
        });
        Check.True(observedStagingFile, "The export exercised the open output handle after its durable flush.");
        Check.SequenceEqual(composite, File.ReadAllBytes(destination));
        await Check.ThrowsAsync<IOException>(() => service.ExportAsync(accepted, destination));
        Check.SequenceEqual(composite, File.ReadAllBytes(destination));
        Check.False(Directory.EnumerateFiles(exportFolder, ".a0-export-*.partial").Any(),
            "A failed publication drops only its own staging file.");

        await Check.ThrowsAsync<InvalidDataException>(() => new FileOperatorReviewStore(metadata).QueryReadOnlyAsync());
        Check.False(Directory.Exists(Path.Combine(directory.Path, "A0CameraStitcher", "operator-review")),
            "WPD records stay separate from the legacy store.");
    }

    internal static Task ExportDirectoryPinRefusesOnlyRemovalAsync()
    {
        using var directory = new TestDirectory();
        var outer = Directory.CreateDirectory(Path.Combine(directory.Path, "outer")).FullName;
        var export = Directory.CreateDirectory(Path.Combine(outer, "export")).FullName;
        var staged = Path.Combine(export, ".a0-export-test.partial");
        File.WriteAllBytes(staged, [1]);
        var pinned = new[] { export, outer, directory.Path };

        using (WindowsDurableFilePublisher.PinExistingDirectoryChain(export))
        {
            // The publish step renames the staged file inside the pinned directory.
            var published = Path.Combine(export, "published.jpg");
            File.Move(staged, published);
            Check.True(File.Exists(published), "Renaming a file inside a pinned directory succeeds.");

            // Another opener that writes to a pinned directory is not refused by the pin.
            using (var writer = DirectoryProbe.Open(export, DirectoryProbe.AddFile, FileShare.ReadWrite))
                Check.False(writer.IsInvalid, "A pinned directory can still be opened for writing.");

            // Removing or renaming a pinned directory needs DELETE access, which the pin refuses.
            foreach (var path in pinned)
            {
                using var remover = DirectoryProbe.Open(path, DirectoryProbe.Delete, FileShare.ReadWrite | FileShare.Delete);
                Check.True(remover.IsInvalid, "A pinned directory cannot be opened for deletion.");
                Check.Equal(DirectoryProbe.SharingViolation, Marshal.GetLastPInvokeError());
            }
            Check.Throws<IOException>(() => Directory.Move(export, Path.Combine(directory.Path, "redirected")));
            Check.Throws<IOException>(() => Directory.Move(outer, Path.Combine(directory.Path, "redirected")));
        }

        foreach (var path in pinned)
        {
            using var remover = DirectoryProbe.Open(path, DirectoryProbe.Delete, FileShare.ReadWrite | FileShare.Delete);
            Check.False(remover.IsInvalid, "Releasing the pin lets a directory be opened for deletion again.");
        }
        return Task.CompletedTask;
    }

    internal static async Task LegacyReviewWithoutVersionStillReadsAsync()
    {
        using var directory = new TestDirectory();
        var store = new FileOperatorReviewStore(directory.Path);
        var old = new OperatorReviewRecord
        {
            ResultId = Guid.NewGuid().ToString("N"), TransactionId = Guid.NewGuid().ToString("N"),
            ReviewKind = "Product", State = "Pending", UpdatedAtUtc = DateTimeOffset.UtcNow
        };
        await store.SaveAsync(old);
        var content = File.ReadAllText(Directory.EnumerateFiles(directory.Path, "*.json").Single());
        Check.False(content.Contains("\"version\"", StringComparison.Ordinal), "Legacy records keep their format.");
        Check.Equal(old, await store.ReadOneReadOnlyAsync(old.ResultId));
    }

    private static void Save(string path, byte[] bytes)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllBytes(path, bytes);
    }

    private sealed class TestDirectory : IDisposable
    {
        private readonly DirectoryInfo _directory = Directory.CreateTempSubdirectory("a0-wpd-review-");
        public string Path => _directory.FullName;
        public void Dispose() => _directory.Delete(recursive: true);
    }
}

static class DirectoryProbe
{
    internal const uint AddFile = 0x00000002;
    internal const uint Delete = 0x00010000;
    internal const int SharingViolation = 32;
    private const uint OpenExisting = 3;
    private const uint FileFlagBackupSemantics = 0x02000000;

    internal static SafeFileHandle Open(string directory, uint access, FileShare share) =>
        CreateFile(directory, access, share, IntPtr.Zero, OpenExisting, FileFlagBackupSemantics, IntPtr.Zero);

    [DllImport("kernel32.dll", EntryPoint = "CreateFileW", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern SafeFileHandle CreateFile(string fileName, uint desiredAccess, FileShare shareMode,
        IntPtr securityAttributes, uint creationDisposition, uint flagsAndAttributes, IntPtr templateFile);
}
