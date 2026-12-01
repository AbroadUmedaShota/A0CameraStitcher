using System.Security.Cryptography;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The pictures of a calibration outcome are opened only after the file's length and SHA-256 are the ones the Agent
/// named, from the place the Agent writes to, and nothing is written here.
/// </summary>
static class WpdCalibrationImageFilesTests
{
    private const string Run = "run-1234567890123-1234567890";

    private static readonly byte[] SampleBytes = [0xff, 0xd8, 0xff, 0xe0, 1, 2, 3, 0xff, 0xd9];
    private static readonly byte[] CropsBytes = [0x89, 0x50, 0x4e, 0x47, 9, 8, 7, 6];

    private static string Digest(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes));

    private static WpdV4OutcomeImage Image(WpdV4OutcomePart part, byte[] bytes) =>
        new() { Part = part, Sha256 = Digest(bytes), Bytes = bytes.Length };

    private static string Write(DirectoryInfo root, WpdCalibrationImageFiles files, WpdV4OutcomePart part, byte[] bytes)
    {
        var path = files.PathOf(Run, part);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllBytes(path, bytes);
        Check.True(path.StartsWith(root.FullName, StringComparison.OrdinalIgnoreCase), "The picture is under the application's folder.");
        return path;
    }

    public static async Task APictureThatCheckedOutIsReadAndNothingIsWrittenAsync()
    {
        var temp = Directory.CreateTempSubdirectory("a0-calibration-images-");
        try
        {
            var files = new WpdCalibrationImageFiles(temp.FullName);
            var samplePath = Write(temp, files, WpdV4OutcomePart.Sample, SampleBytes);
            var cropsPath = Write(temp, files, WpdV4OutcomePart.SeamCrops, CropsBytes);
            var before = Directory.GetFiles(temp.FullName, "*", SearchOption.AllDirectories).Order(StringComparer.Ordinal).ToArray();

            var sample = await files.ReadVerifiedAsync(Run, Image(WpdV4OutcomePart.Sample, SampleBytes), default);
            Check.True(sample is not null && SampleBytes.AsSpan().SequenceEqual(sample), "The sample is read.");
            var crops = await files.ReadVerifiedAsync(Run, Image(WpdV4OutcomePart.SeamCrops, CropsBytes), default);
            Check.True(crops is not null && CropsBytes.AsSpan().SequenceEqual(crops), "The crops are read.");

            // The digest is compared without regard to the case of the hex digits.
            var lower = Image(WpdV4OutcomePart.Sample, SampleBytes) with { Sha256 = Digest(SampleBytes).ToLowerInvariant() };
            Check.True(await files.ReadVerifiedAsync(Run, lower, default) is not null, "A lower-case digest names the same file.");

            // The names are the ones of the Agreement and sit under the run's recalibration folder.
            Check.Equal("recalibration", Path.GetFileName(Path.GetDirectoryName(Path.GetDirectoryName(samplePath))!));
            Check.Equal("review", Path.GetFileName(Path.GetDirectoryName(samplePath))!);
            Check.Equal("uncalibrated-review.jpg", Path.GetFileName(samplePath));
            Check.Equal("seam-crops.png", Path.GetFileName(cropsPath));
            Check.Equal("recalibration", Path.GetFileName(Path.GetDirectoryName(cropsPath))!);

            var after = Directory.GetFiles(temp.FullName, "*", SearchOption.AllDirectories).Order(StringComparer.Ordinal).ToArray();
            Check.SequenceEqual(before, after);
            Check.True(SampleBytes.SequenceEqual(File.ReadAllBytes(samplePath)), "A read leaves the file as it was.");
        }
        finally
        {
            temp.Delete(recursive: true);
        }
    }

    public static async Task APictureThatDoesNotCheckOutIsNotHandedOnAsync()
    {
        var temp = Directory.CreateTempSubdirectory("a0-calibration-images-");
        try
        {
            var files = new WpdCalibrationImageFiles(temp.FullName);
            Write(temp, files, WpdV4OutcomePart.Sample, SampleBytes);
            var good = Image(WpdV4OutcomePart.Sample, SampleBytes);

            Check.True(await files.ReadVerifiedAsync(Run, good with { Sha256 = Digest(CropsBytes) }, default) is null,
                "Another digest is not the file.");
            Check.True(await files.ReadVerifiedAsync(Run, good with { Bytes = good.Bytes + 1 }, default) is null,
                "Another length is not the file.");
            Check.True(await files.ReadVerifiedAsync(Run, good with { Bytes = good.Bytes - 1 }, default) is null,
                "A shorter length is not the file.");
            Check.True(await files.ReadVerifiedAsync(Run, good with { Sha256 = "xyz" }, default) is null, "A digest of a bad form is not read.");
            Check.True(await files.ReadVerifiedAsync(Run, good with { Bytes = 0 }, default) is null, "No length is not a picture.");
            Check.True(await files.ReadVerifiedAsync(Run, good with { Bytes = WpdCalibrationImageFiles.MaximumImageBytes + 1 }, default) is null,
                "A picture over the limit is not opened.");
            Check.True(await files.ReadVerifiedAsync(Run, Image(WpdV4OutcomePart.SeamCrops, CropsBytes), default) is null,
                "A picture that is not there is not a picture.");
            foreach (var run in new[] { "run-1", "../run-1-2", "run-1-2/../../x", "", "RUN-1-2", "run-1-2 ", "C:\\x" })
            {
                Check.True(await files.ReadVerifiedAsync(run, good, default) is null, $"A run of a bad form ('{run}') is not read.");
            }

            // A folder where the file should be is not a regular file.
            var cropsPath = files.PathOf(Run, WpdV4OutcomePart.SeamCrops);
            Directory.CreateDirectory(cropsPath);
            Check.True(await files.ReadVerifiedAsync(Run, Image(WpdV4OutcomePart.SeamCrops, CropsBytes), default) is null,
                "A folder is not a picture.");

            // The file changed after the Agent named it.
            File.WriteAllBytes(files.PathOf(Run, WpdV4OutcomePart.Sample), [.. SampleBytes, 0]);
            Check.True(await files.ReadVerifiedAsync(Run, good, default) is null, "A changed file is not handed on.");

            using var cancelled = new CancellationTokenSource();
            cancelled.Cancel();
            File.WriteAllBytes(files.PathOf(Run, WpdV4OutcomePart.Sample), SampleBytes);
            await Check.ThrowsAsync<OperationCanceledException>(() => files.ReadVerifiedAsync(Run, good, cancelled.Token));
        }
        finally
        {
            temp.Delete(recursive: true);
        }
    }

    public static Task TheLocationIsUnderTheApplicationFolderAndOnAFixedDriveAsync()
    {
        var temp = Directory.CreateTempSubdirectory("a0-calibration-images-");
        try
        {
            var files = new WpdCalibrationImageFiles(temp.FullName);
            var root = Path.Combine(temp.FullName, "A0CameraStitcher", "operator-wpd", "pairs", Run, "recalibration");
            Check.Equal(Path.Combine(root, "review", "uncalibrated-review.jpg"), files.PathOf(Run, WpdV4OutcomePart.Sample));
            Check.Equal(Path.Combine(root, "seam-crops.png"), files.PathOf(Run, WpdV4OutcomePart.SeamCrops));
            Check.True(Throws(() => new WpdCalibrationImageFiles("relative")), "A relative base folder is refused.");
            Check.True(Throws(() => files.PathOf("run-1-2/../x", WpdV4OutcomePart.Sample)), "A run of a bad form has no path.");
            Check.True(Throws(() => files.PathOf(Run, (WpdV4OutcomePart)99)), "An unknown picture has no path.");
            return Task.CompletedTask;
        }
        finally
        {
            temp.Delete(recursive: true);
        }

        static bool Throws(Action action)
        {
            try
            {
                action();
                return false;
            }
            catch (InvalidDataException)
            {
                return true;
            }
        }
    }

    public static Task TheSourceOnlyReadsAsync()
    {
        var source = File.ReadAllText(Path.Combine(
            WpdCameraAgentProtocolV4Tests.FindRepositoryRoot(), "src", "m3", "Foundation", "Hardware", "WpdCalibrationImageFiles.cs"));
        foreach (var word in new[]
        {
            "File.Write", "File.Delete", "File.Move", "File.Copy", "File.Create", "File.Replace", "File.Append", "Directory.CreateDirectory",
            "Directory.Delete", "Directory.Move", "FileMode.Create", "FileMode.Append", "FileMode.OpenOrCreate", "FileMode.Truncate",
            "FileAccess.Write", "FileAccess.ReadWrite", "GetEnvironmentVariable", "Registry", "Process.Start",
        })
        {
            Check.False(source.Contains(word, StringComparison.Ordinal), $"The calibration pictures are only read; found '{word}'.");
        }

        Check.False(
            source.Any(character => character is >= '\u3040' and <= '\u30FF' or >= '\u4E00' and <= '\u9FFF' or >= '\uFF00' and <= '\uFFEF'),
            "The source holds a Japanese character.");
        return Task.CompletedTask;
    }
}
