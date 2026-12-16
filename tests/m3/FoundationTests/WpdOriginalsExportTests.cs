using System.Security.Cryptography;
using A0CameraStitcher.M3.Foundation;

// The output of the saved originals of a result that has no composite (#458, S4b and S5). The bytes come from the lease of the result's own
// images (length and SHA-256 checked) and are copied as they are; the folder, the name and the read-back of what was written belong to
// PublishVerifiedIntoFolderAsync, the function every output goes through. Every file these tests touch is under a folder of their own
// below the system temporary folder, and none of them touches the real application folders.
static class WpdOriginalsExportTests
{
    private const string RunId = "run-111-5";
    private static readonly byte[] BytesA = [0xff, 0xd8, 2, 0xff, 0xd9];
    private static readonly byte[] BytesB = [0xff, 0xd8, 3, 0xff, 0xd9];

    private sealed class Material : IDisposable
    {
        private readonly DirectoryInfo _directory = Directory.CreateTempSubdirectory("a0-wpd-originals-export-");

        public Material()
        {
            Service = new WpdPairReviewService(Root);
            Directory.CreateDirectory(Out);
            WriteOriginal("CAM-A", BytesA);
            WriteOriginal("CAM-B", BytesB);
        }

        public WpdPairReviewService Service { get; }
        public string Root => _directory.FullName;
        public string Out => Path.Combine(Root, "out");
        public string Evidence => Path.Combine(Root, "A0CameraStitcher", "operator-wpd");
        public string Run => Path.Combine(Evidence, "pairs", RunId);
        public string OriginalFile(string alias) => Path.Combine(Run, "capture", alias, "original.jpg");

        public void WriteOriginal(string alias, byte[] bytes)
        {
            var path = OriginalFile(alias);
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            File.WriteAllBytes(path, bytes);
        }

        public IReadOnlyList<string> FilesInOut() =>
            Directory.EnumerateFileSystemEntries(Out).Select(path => Path.GetFileName(path)!).Order(StringComparer.Ordinal).ToArray();

        public void Dispose() => _directory.Delete(recursive: true);
    }

    private static WpdOriginalOutput Output(string alias, byte[] bytes, string fileName) => new(new WpdPairReviewImage
    {
        Role = "original",
        CameraAlias = alias,
        Sha256 = Convert.ToHexString(SHA256.HashData(bytes)),
        Bytes = bytes.Length,
    }, fileName);

    private static WpdOriginalOutput[] Pair(string a = "A0_0001_A.jpg", string b = "A0_0001_B.jpg") =>
        [Output("CAM-A", BytesA, a), Output("CAM-B", BytesB, b)];

    private static string Sha(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes));

    // Both originals are written under their own names, byte for byte (the SHA-256 of each file is the original's), and nothing else is left.
    internal static async Task BothOriginalsAreCopiedByteForByteAsync()
    {
        using var material = new Material();
        var outcome = await material.Service.ExportOriginalsToFolderAsync(RunId, Pair(), material.Out);

        Check.Equal<WpdExportFailure?>(null, outcome.Failure);
        Check.Equal(WpdOriginalsStage.None, outcome.FailedStage);
        Check.SequenceEqual(new[] { Path.Combine(material.Out, "A0_0001_A.jpg"), Path.Combine(material.Out, "A0_0001_B.jpg") }, outcome.WrittenPaths);
        Check.Equal(Sha(BytesA), Sha(File.ReadAllBytes(Path.Combine(material.Out, "A0_0001_A.jpg"))));
        Check.Equal(Sha(BytesB), Sha(File.ReadAllBytes(Path.Combine(material.Out, "A0_0001_B.jpg"))));
        Check.SequenceEqual(new[] { "A0_0001_A.jpg", "A0_0001_B.jpg" }, material.FilesInOut());
        Check.SequenceEqual(BytesA, File.ReadAllBytes(material.OriginalFile("CAM-A")));

        // One original alone is written alone.
        var single = await material.Service.ExportOriginalsToFolderAsync(RunId, [Output("CAM-B", BytesB, "single_B.jpg")], material.Out);
        Check.Equal<WpdExportFailure?>(null, single.Failure);
        Check.Equal(1, single.WrittenPaths.Count);
        Check.Equal(Sha(BytesB), Sha(File.ReadAllBytes(Path.Combine(material.Out, "single_B.jpg"))));
    }

    // A file that is already there is never replaced, and one taken name stops the whole output: the other file is not written either.
    internal static async Task ATakenNameStopsTheWholeOutputAndReplacesNothingAsync()
    {
        using var material = new Material();
        byte[] other = [1, 2, 3];
        var taken = Path.Combine(material.Out, "A0_0001_B.jpg");
        File.WriteAllBytes(taken, other);

        var outcome = await material.Service.ExportOriginalsToFolderAsync(RunId, Pair(), material.Out);

        Check.Equal<WpdExportFailure?>(WpdExportFailure.NameTaken, outcome.Failure);
        Check.Equal(WpdOriginalsStage.Names, outcome.FailedStage);
        Check.Equal(0, outcome.WrittenPaths.Count);
        Check.SequenceEqual(other, File.ReadAllBytes(taken));
        Check.SequenceEqual(new[] { "A0_0001_B.jpg" }, material.FilesInOut());

        // A folder with the name counts as taken too.
        Directory.CreateDirectory(Path.Combine(material.Out, "dir_A.jpg"));
        var withDirectory = await material.Service.ExportOriginalsToFolderAsync(RunId, Pair("dir_A.jpg", "free_B.jpg"), material.Out);
        Check.Equal<WpdExportFailure?>(WpdExportFailure.NameTaken, withDirectory.Failure);
        Check.False(File.Exists(Path.Combine(material.Out, "free_B.jpg")), "Nothing is written when one name is taken.");
    }

    // An original that is not what the Camera Agent said (one byte changed, a missing file, only a .partial) is not output, and nothing
    // is written for it. The other original, which checks out, is still output.
    internal static async Task AnOriginalThatDoesNotCheckOutIsNotOutputAsync()
    {
        using var material = new Material();
        var changed = (byte[])BytesA.Clone();
        changed[2] ^= 1;
        material.WriteOriginal("CAM-A", changed);

        var one = await material.Service.ExportOriginalsToFolderAsync(RunId, [Output("CAM-A", BytesA, "one_A.jpg")], material.Out);
        Check.Equal<WpdExportFailure?>(WpdExportFailure.Other, one.Failure);
        Check.Equal(WpdOriginalsStage.Verify, one.FailedStage);
        Check.Equal(0, one.WrittenPaths.Count);
        Check.Equal(0, material.FilesInOut().Count);

        var pair = await material.Service.ExportOriginalsToFolderAsync(RunId, Pair(), material.Out);
        Check.Equal<WpdExportFailure?>(WpdExportFailure.Other, pair.Failure);
        Check.Equal(WpdOriginalsStage.Verify, pair.FailedStage);
        Check.SequenceEqual(new[] { Path.Combine(material.Out, "A0_0001_B.jpg") }, pair.WrittenPaths);
        Check.SequenceEqual(new[] { "A0_0001_B.jpg" }, material.FilesInOut());
        Check.SequenceEqual(changed, File.ReadAllBytes(material.OriginalFile("CAM-A")));

        // Only a .partial: no original.jpg is not a source.
        File.Delete(material.OriginalFile("CAM-B"));
        File.WriteAllBytes(material.OriginalFile("CAM-B") + ".partial", BytesB);
        var partialOnly = await material.Service.ExportOriginalsToFolderAsync(RunId, [Output("CAM-B", BytesB, "partial_B.jpg")], material.Out);
        Check.Equal<WpdExportFailure?>(WpdExportFailure.Other, partialOnly.Failure);
        Check.Equal(0, partialOnly.WrittenPaths.Count);
        Check.False(File.Exists(Path.Combine(material.Out, "partial_B.jpg")), "A .partial is never used as a source.");
    }

    // The second file fails after the first was written: the first stays, nothing more is written, and the outcome says what was written.
    internal static async Task AFailureAfterTheFirstFileKeepsTheFirstFileAsync()
    {
        using var material = new Material();
        var calls = 0;
        var outcome = await material.Service.ExportOriginalsToFolderAsync(RunId, Pair(), material.Out,
            afterFlushForTesting: () =>
            {
                if (++calls == 2)
                    throw new IOException("stop after the second flush");
            });

        Check.True(outcome.Failure is not null, "The second file's failure is reported.");
        Check.Equal(WpdOriginalsStage.Write, outcome.FailedStage);
        Check.SequenceEqual(new[] { Path.Combine(material.Out, "A0_0001_A.jpg") }, outcome.WrittenPaths);
        Check.Equal(Sha(BytesA), Sha(File.ReadAllBytes(Path.Combine(material.Out, "A0_0001_A.jpg"))));
        Check.SequenceEqual(new[] { "A0_0001_A.jpg" }, material.FilesInOut());
        Check.False(Directory.EnumerateFileSystemEntries(material.Out, ".a0-export-*").Any(), "No staging file is left behind.");
    }

    // The folders of the app itself are not a place to output to, through the same check as every other output.
    internal static async Task TheAppsOwnFoldersAreRefusedAsync()
    {
        using var material = new Material();
        Directory.CreateDirectory(material.Evidence);
        var outcome = await material.Service.ExportOriginalsToFolderAsync(RunId, Pair(), material.Evidence);
        Check.Equal<WpdExportFailure?>(WpdExportFailure.OwnFolder, outcome.Failure);
        Check.Equal(0, outcome.WrittenPaths.Count);
        Check.False(Directory.EnumerateFiles(material.Evidence, "*_A.jpg", SearchOption.AllDirectories).Any(), "Nothing is written into the evidence.");
    }

    // The source is the original of the result's own images only: a camera folder that is a link is not followed.
    internal static async Task ALinkedCameraFolderIsNotASourceAsync()
    {
        using var material = new Material();
        var target = Directory.CreateDirectory(Path.Combine(material.Root, "elsewhere")).FullName;
        File.WriteAllBytes(Path.Combine(target, "original.jpg"), BytesA);
        var camera = Path.GetDirectoryName(material.OriginalFile("CAM-A"))!;
        Directory.Delete(camera, recursive: true);
        try
        {
            Directory.CreateSymbolicLink(camera, target);
        }
        catch (Exception exception) when (exception is UnauthorizedAccessException or IOException)
        {
            // A machine that does not allow a link to be made cannot run this check; the other checks do not depend on it.
            return;
        }

        var outcome = await material.Service.ExportOriginalsToFolderAsync(RunId, [Output("CAM-A", BytesA, "linked_A.jpg")], material.Out);
        Check.Equal<WpdExportFailure?>(WpdExportFailure.Other, outcome.Failure);
        Check.Equal(0, outcome.WrittenPaths.Count);
        Check.Equal(0, material.FilesInOut().Count);
    }

    // What the output is asked to do is checked first: one or two originals, each of a different camera and under a plain name.
    internal static async Task OutputsThatAreNotValidAreRefusedBeforeAnythingIsReadAsync()
    {
        using var material = new Material();
        var composite = new WpdOriginalOutput(new WpdPairReviewImage { Role = "composite", CameraAlias = null, Sha256 = Sha(BytesA), Bytes = 5 }, "c.jpg");
        var cases = new (string Name, IReadOnlyList<WpdOriginalOutput> Outputs)[]
        {
            ("none", []),
            ("a composite", [composite]),
            ("three", [.. Pair(), Output("CAM-C", BytesA, "c_C.jpg")]),
            ("the same camera twice", [Output("CAM-A", BytesA, "x_A.jpg"), Output("CAM-A", BytesA, "y_A.jpg")]),
            ("the same name twice", [Output("CAM-A", BytesA, "x.jpg"), Output("CAM-B", BytesB, "X.JPG")]),
            ("a name with a folder", [Output("CAM-A", BytesA, @"sub\x_A.jpg")]),
            ("a name with a character that is not allowed", [Output("CAM-A", BytesA, "x*_A.jpg")]),
            ("a dot name", [Output("CAM-A", BytesA, "..")]),
        };
        foreach (var (name, outputs) in cases)
        {
            var exception = await CatchAsync(() => material.Service.ExportOriginalsToFolderAsync(RunId, outputs, material.Out));
            Check.True(exception is InvalidDataException, $"Refused: {name}.");
            AssertNoLeak(exception!.Message, material);
        }
        Check.Equal(0, material.FilesInOut().Count);
    }

    // Nothing that a failure says (the outcome, an exception's text) carries the folder, the run or a digest.
    internal static async Task NoFailureNamesAPathARunOrADigestAsync()
    {
        using var material = new Material();
        File.WriteAllBytes(Path.Combine(material.Out, "A0_0001_A.jpg"), [9]);
        var changed = (byte[])BytesB.Clone();
        changed[2] ^= 1;
        material.WriteOriginal("CAM-B", changed);

        var outcomes = new List<WpdOriginalsOutcome>
        {
            await material.Service.ExportOriginalsToFolderAsync(RunId, Pair(), material.Out),
            await material.Service.ExportOriginalsToFolderAsync(RunId, Pair("free_A.jpg", "free_B.jpg"), material.Out),
            await material.Service.ExportOriginalsToFolderAsync(RunId, Pair(), material.Evidence),
        };
        foreach (var outcome in outcomes)
            AssertNoLeak(outcome.Failure + " " + outcome.FailedStage, material);
        var missing = await CatchAsync(() => material.Service.ExportOriginalsToFolderAsync("run-999-9", Pair("m_A.jpg", "m_B.jpg"), material.Out));
        Check.True(missing is null, "A run that has no folder is a verify failure in the outcome, not an exception.");
    }

    private static void AssertNoLeak(string text, Material material)
    {
        foreach (var secret in new[] { material.Root, RunId, Sha(BytesA), Sha(BytesB), Sha(BytesA).ToLowerInvariant(), Sha(BytesB).ToLowerInvariant() })
            Check.False(text.Contains(secret, StringComparison.OrdinalIgnoreCase), "A failure names no path, run or digest.");
    }

    private static async Task<Exception?> CatchAsync(Func<Task> action)
    {
        try
        {
            await action();
            return null;
        }
        catch (Exception exception)
        {
            return exception;
        }
    }
}
