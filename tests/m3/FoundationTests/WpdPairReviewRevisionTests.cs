using System.Security.Cryptography;
using System.Text;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.Hardware;

// The versions of one capture's composite (#445, T10). The capture's own composite is version 1 and keeps its record as it was (Version 2
// of the store's format, no revision). A composite remade from the saved photos is version 2 to 999: it lives in review-rNNNN/, it has its
// own record (Version 3, with its revision, and a result identity of its own), and the record of an earlier version is never replaced.
static class WpdPairReviewRevisionTests
{
    private static WpdV3CaptureResult Source() => WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(
        WpdCameraAgentProtocolV3Tests.Read("state-capture-composite-warning.response.json"), "wd-0002",
        WpdCameraAgentProtocolV3Tests.Registered).Value!.Capture.Result!;

    // The files of one capture: its own composite, the composite of the version 2, and the two originals.
    private sealed class Material : IDisposable
    {
        private readonly DirectoryInfo _directory = Directory.CreateTempSubdirectory("a0-wpd-revision-");
        private readonly WpdV3CaptureResult _source = Source();

        public byte[] First { get; } = [0xff, 0xd8, 1, 0xff, 0xd9];
        public byte[] Remade { get; } = [0xff, 0xd8, 5, 0xff, 0xd9];
        public byte[] OriginalA { get; } = [0xff, 0xd8, 2, 0xff, 0xd9];
        public byte[] OriginalB { get; } = [0xff, 0xd8, 3, 0xff, 0xd9];

        public string Root => _directory.FullName;
        public string OperatorRoot => Path.Combine(Root, "A0CameraStitcher", "operator-wpd");
        public string MetadataRoot => Path.Combine(Root, "A0CameraStitcher", "operator-wpd-review");
        public string RunId => _source.RunId;
        public string Run => Path.Combine(OperatorRoot, "pairs", RunId);

        public string CompositePath(string folder) => Path.Combine(Run, folder, "uncalibrated-review.jpg");

        public void WriteOriginals()
        {
            Save(Path.Combine(Run, "capture", "CAM-A", "original.jpg"), OriginalA);
            Save(Path.Combine(Run, "capture", "CAM-B", "original.jpg"), OriginalB);
        }

        public void WriteFolder(string folder, byte[] composite) => Save(CompositePath(folder), composite);

        // The Agent's result of one version: the facts of the composite it names, and the revision from version 2 on.
        public WpdV3CaptureResult Result(int? revision, byte[] composite) => _source with
        {
            Revision = revision,
            Images = _source.Images.Select(image =>
            {
                var bytes = image.Role == WpdV3ImageRole.Composite ? composite :
                    image.CameraAlias == "CAM-A" ? OriginalA : OriginalB;
                return image with { Bytes = bytes.Length, Sha256 = Convert.ToHexString(SHA256.HashData(bytes)) };
            }).ToArray(),
        };

        public WpdPairReviewMetadata Metadata(int? revision, byte[] composite) =>
            WpdPairReviewMetadata.FromResult(Result(revision, composite));

        public string RecordFile(string resultId) => Path.Combine(MetadataRoot,
            Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(resultId))).ToLowerInvariant() + ".json");

        public void Dispose() => _directory.Delete(recursive: true);
    }

    // Version 2 is written and read back; the record of version 1 is left exactly as it was, and each version has its own.
    internal static async Task ARemadeCompositeHasItsOwnRecordAndTheEarlierOneStaysAsync()
    {
        using var material = new Material();
        material.WriteOriginals();
        material.WriteFolder("review", material.First);
        material.WriteFolder("review-r0002", material.Remade);
        var service = new WpdPairReviewService(material.Root);

        var first = await service.OpenAsync(material.Result(null, material.First));
        Check.Equal<int?>(2, first.Record.Version);
        Check.Equal<int?>(null, first.Record.Revision);
        Check.Equal(material.RunId, first.Record.ResultId);
        Check.Equal(material.RunId, first.Record.TransactionId);
        var firstFile = material.RecordFile(material.RunId);
        var firstBytes = File.ReadAllBytes(firstFile);
        Check.False(Encoding.UTF8.GetString(firstBytes).Contains("\"revision\"", StringComparison.Ordinal),
            "The record of the capture's own composite keeps its format: it names no revision.");

        var remade = await service.OpenAsync(material.Result(2, material.Remade));
        var remadeId = $"{material.RunId}-r0002";
        Check.SequenceEqual(material.Remade, remade.CompositeJpeg);
        Check.Equal<int?>(3, remade.Record.Version);
        Check.Equal<int?>(2, remade.Record.Revision);
        Check.Equal(remadeId, remade.Record.ResultId);
        Check.Equal(material.RunId, remade.Record.TransactionId);
        Check.Equal("Pending", remade.Record.State);
        Check.Equal("WpdDual", remade.Record.CaptureRoute);
        Check.Equal("UnconfirmedPair", remade.Record.ReviewKind);
        Check.SequenceEqual(firstBytes, File.ReadAllBytes(firstFile));
        var remadeText = File.ReadAllText(material.RecordFile(remadeId));
        Check.True(remadeText.Contains("\"revision\": 2", StringComparison.Ordinal) &&
            remadeText.Contains("\"version\": 3", StringComparison.Ordinal),
            "The record of a remade composite writes its version and its revision.");

        // The same version is the same record, read back as it was written.
        var again = await service.OpenAsync(material.Result(2, material.Remade));
        SameRecord(remade.Record, again.Record);
        Check.Equal(2, Directory.EnumerateFiles(material.MetadataRoot, "*.json").Count());

        // Another reader of the same store sees both.
        var store = FileOperatorReviewStore.ForWpdPairReviews(material.MetadataRoot);
        var all = await store.LoadAsync();
        Check.SequenceEqual(new[] { material.RunId, remadeId }.Order(StringComparer.Ordinal),
            all.Select(record => record.ResultId).Order(StringComparer.Ordinal));
        SameRecord(first.Record, await store.ReadWpdPairAsync(material.RunId, default));
        SameRecord(first.Record, await store.ReadWpdPairAsync(material.RunId, 1, default));
        SameRecord(remade.Record, await store.ReadWpdPairAsync(material.RunId, 2, default));
        await Check.ThrowsAsync<FileNotFoundException>(() => store.ReadWpdPairAsync(material.RunId, 3, default));
        await Check.ThrowsAsync<ArgumentException>(() => store.ReadWpdPairAsync(material.RunId, 0, default));
        await Check.ThrowsAsync<ArgumentException>(() => store.ReadWpdPairAsync(material.RunId, 1000, default));
        await Check.ThrowsAsync<ArgumentException>(() => store.ReadWpdPairAsync("../pairs", 2, default));

        // Accepting the later version moves only its own record. The earlier one stays Pending, byte for byte.
        var accepted = await service.AcceptAsync(remade.Record);
        Check.Equal("Accepted", accepted.State);
        Check.Equal(remadeId, accepted.ResultId);
        Check.Equal<int?>(2, accepted.Revision);
        Check.SequenceEqual(firstBytes, File.ReadAllBytes(firstFile));
        Check.Equal("Pending", (await store.ReadWpdPairAsync(material.RunId, 1, default)).State);
        Check.Equal("Accepted", (await store.ReadWpdPairAsync(material.RunId, 2, default)).State);

        // A record of the first version that is read after the later one was accepted is still the first version's.
        var reopenedFirst = await service.OpenAsync(material.Result(null, material.First));
        SameRecord(first.Record, reopenedFirst.Record);
    }

    // A record whose result identity, revision and version do not agree is refused, and a record of the old form still reads.
    internal static async Task ARecordWhoseNamesDoNotAgreeIsRefusedAsync()
    {
        using var material = new Material();
        var metadata = material.Metadata(null, material.First);
        var run = material.RunId;
        var now = DateTimeOffset.UtcNow;
        OperatorReviewRecord Record(string resultId, int? version, int? revision, string? transaction = null) => new()
        {
            ResultId = resultId,
            TransactionId = transaction ?? run,
            ReviewKind = "UnconfirmedPair",
            State = "Pending",
            UpdatedAtUtc = now,
            Version = version,
            CaptureRoute = "WpdDual",
            WpdPair = metadata,
            Revision = revision,
        };

        var store = FileOperatorReviewStore.ForWpdPairReviews(material.MetadataRoot);
        foreach (var broken in new[]
        {
            Record(run, 3, null),                     // Version 3 without a revision
            Record($"{run}-r0002", 3, null),
            Record(run, 3, 2),                        // the result identity of the capture's own composite
            Record($"{run}-r0003", 3, 2),             // the revision of another version
            Record($"{run}-r2", 3, 2),                // the digits are four
            Record($"{run}-r00002", 3, 2),
            Record($"{run}-R0002", 3, 2),
            Record($"{run}-r0001", 3, 1),             // version 1 has no record of its own form
            Record($"{run}-r0000", 3, 0),
            Record($"{run}-r1000", 3, 1000),
            Record($"{run}-r0002", 3, -2),
            Record($"{run}-r0002", 2, 2),             // Version 2 names no revision
            Record(run, 2, 2),
            Record($"{run}-r0002", 2, null),
            Record(run, 4, null),
            Record(run, null, null),
            Record(run, 3, 2, transaction: "../pairs"),
            Record("../pairs", 2, null, transaction: "../pairs"),
        })
        {
            await Check.ThrowsAsync<InvalidDataException>(() => store.SaveAsync(broken));
        }
        Check.False(Directory.Exists(material.MetadataRoot) && Directory.EnumerateFiles(material.MetadataRoot, "*.json").Any(),
            "A refused record writes nothing.");

        // The store checks the folder above its own before it makes its own, so a capture's folder has to be there, as it is after a capture.
        Directory.CreateDirectory(Path.GetDirectoryName(material.MetadataRoot)!);
        foreach (var good in new[] { Record(run, 2, null), Record($"{run}-r0002", 3, 2), Record($"{run}-r0999", 3, 999) })
            await store.SaveAsync(good);
        Check.Equal(3, (await store.LoadAsync()).Count);

        // A file that carries the wrong names is refused when it is read, not only when it is written.
        var path = material.RecordFile($"{run}-r0002");
        var text = File.ReadAllText(path);
        File.WriteAllText(path, text.Replace("\"revision\": 2", "\"revision\": 3", StringComparison.Ordinal));
        await Check.ThrowsAsync<InvalidDataException>(() => store.ReadWpdPairAsync(run, 2, default));
        File.WriteAllText(path, text);
        Check.Equal(2, (await store.ReadWpdPairAsync(run, 2, default)).Revision ?? 0);

        // The store of the other kinds of review never takes a revision.
        var legacyRoot = Directory.CreateTempSubdirectory("a0-wpd-revision-legacy-");
        try
        {
            await Check.ThrowsAsync<InvalidDataException>(() => new FileOperatorReviewStore(legacyRoot.FullName).SaveAsync(
                new OperatorReviewRecord
                {
                    ResultId = Guid.NewGuid().ToString("N"),
                    TransactionId = Guid.NewGuid().ToString("N"),
                    ReviewKind = "Product",
                    State = "Pending",
                    UpdatedAtUtc = now,
                    Revision = 2,
                }));
        }
        finally
        {
            legacyRoot.Delete(recursive: true);
        }
    }

    // A later version is found in review-rNNNN/ and nowhere else; version 1 is found where it always was.
    internal static async Task VerifyLooksOnlyAtTheFolderOfTheVersionAsync()
    {
        using var material = new Material();
        material.WriteOriginals();
        material.WriteFolder("review", material.First);
        material.WriteFolder("review-r0002", material.Remade);
        var files = new WpdPairReviewFiles(material.OperatorRoot);
        var first = material.Metadata(null, material.First);
        var remade = material.Metadata(2, material.Remade);

        using (var lease = await files.VerifyAsync(material.RunId, 2, remade, default))
            Check.SequenceEqual(material.Remade, await lease.ReadCompositeAsync(default));
        using (var lease = await files.VerifyAsync(material.RunId, 1, first, default))
            Check.SequenceEqual(material.First, await lease.ReadCompositeAsync(default));
        using (var lease = await files.VerifyAsync(material.RunId, first, default))
            Check.SequenceEqual(material.First, await lease.ReadCompositeAsync(default));

        // The facts of one version do not open the other's file.
        await Check.ThrowsAsync<InvalidDataException>(() => files.VerifyAsync(material.RunId, 2, first, default));
        await Check.ThrowsAsync<InvalidDataException>(() => files.VerifyAsync(material.RunId, 1, remade, default));
        await Check.ThrowsAsync<InvalidDataException>(() => files.VerifyAsync(material.RunId, remade, default));

        // Another version's folder does not stand in for it.
        await Check.ThrowsAsync<InvalidDataException>(() => files.VerifyAsync(material.RunId, 3, remade, default));
        material.WriteFolder("review-r0003", material.Remade);
        using (var lease = await files.VerifyAsync(material.RunId, 3, remade, default))
            Check.SequenceEqual(material.Remade, await lease.ReadCompositeAsync(default));
        using (var lease = await files.VerifyAsync(material.RunId, 2, remade, default))
            Check.SequenceEqual(material.Remade, await lease.ReadCompositeAsync(default));

        // A version number outside 1 to 999 is refused before a file is looked at.
        foreach (var number in new[] { 0, -1, 1000, int.MaxValue, int.MinValue })
            await Check.ThrowsAsync<InvalidDataException>(() => files.VerifyAsync(material.RunId, number, remade, default));
        await Check.ThrowsAsync<InvalidDataException>(() => files.VerifyAsync("../pairs", 2, remade, default));

        // The originals are the capture's own, whatever the version.
        var originalA = Path.Combine(material.Run, "capture", "CAM-A", "original.jpg");
        File.WriteAllBytes(originalA, [0xff, 0xd8, 9, 0xff, 0xd9]);
        await Check.ThrowsAsync<InvalidDataException>(() => files.VerifyAsync(material.RunId, 2, remade, default));
        File.WriteAllBytes(originalA, material.OriginalA);
        using (await files.VerifyAsync(material.RunId, 2, remade, default)) { }

        // A version that has only the capture's folders (no review-rNNNN/, only review/ or review-fallback/) is not found.
        File.Delete(Path.Combine(material.Run, "review-r0002", "uncalibrated-review.jpg"));
        material.WriteFolder("review", material.Remade);
        await Check.ThrowsAsync<InvalidDataException>(() => files.VerifyAsync(material.RunId, 2, remade, default));
        material.WriteFolder("review-fallback", material.Remade);
        await Check.ThrowsAsync<InvalidDataException>(() => files.VerifyAsync(material.RunId, 2, remade, default));

        // Version 1 keeps its own rule: a composite in both of its folders is ambiguous.
        material.WriteFolder("review", material.First);
        material.WriteFolder("review-fallback", material.First);
        await Check.ThrowsAsync<InvalidDataException>(() => files.VerifyAsync(material.RunId, 1, first, default));
    }

    // The service opens a later version only from its own folder, and makes no record for a version it could not check.
    internal static async Task OpeningALaterVersionNeedsItsFolderAndMakesNoRecordWithoutItAsync()
    {
        using var material = new Material();
        material.WriteOriginals();
        material.WriteFolder("review", material.First);
        var service = new WpdPairReviewService(material.Root);

        await Check.ThrowsAsync<InvalidDataException>(() => service.OpenAsync(material.Result(2, material.First)));
        await Check.ThrowsAsync<InvalidDataException>(() => service.OpenAsync(material.Result(2, material.Remade)));
        foreach (var number in new[] { 0, 1000 })
            await Check.ThrowsAsync<InvalidDataException>(() => service.OpenAsync(material.Result(number, material.First)));
        Check.False(Directory.Exists(material.MetadataRoot) && Directory.EnumerateFiles(material.MetadataRoot, "*.json").Any(),
            "No record is made for a version that was not checked.");

        material.WriteFolder("review-r0002", material.Remade);
        var remade = await service.OpenAsync(material.Result(2, material.Remade));
        Check.Equal<int?>(2, remade.Record.Revision);

        // A file that changed after its version was recorded is not shown again as that version.
        material.WriteFolder("review-r0002", material.First);
        await Check.ThrowsAsync<InvalidDataException>(() => service.OpenAsync(material.Result(2, material.Remade)));
        await Check.ThrowsAsync<InvalidDataException>(() => service.AcceptAsync(remade.Record));
        material.WriteFolder("review-r0002", material.Remade);

        // Facts that differ from the recorded ones are not taken as the same version.
        var named = material.Result(2, material.Remade);
        Check.True(named.Warnings.Count > 0, "The sample of the result names a warning.");
        await Check.ThrowsAsync<InvalidDataException>(() => service.OpenAsync(named with { Warnings = [] }));
    }

    // The output of a version writes that version's composite, whatever the other versions hold.
    internal static async Task ExportWritesTheCompositeOfTheVersionThatWasAcceptedAsync()
    {
        using var material = new Material();
        material.WriteOriginals();
        material.WriteFolder("review", material.First);
        material.WriteFolder("review-r0002", material.Remade);
        var service = new WpdPairReviewService(material.Root);
        var first = await service.OpenAsync(material.Result(null, material.First));
        var remade = await service.OpenAsync(material.Result(2, material.Remade));
        var folder = Directory.CreateDirectory(Path.Combine(material.Root, "export")).FullName;

        // Nothing of a version is written before that version is accepted.
        await Check.ThrowsAsync<InvalidDataException>(() => service.ExportAsync(remade.Record, Path.Combine(folder, "a.jpg")));
        var accepted = await service.AcceptAsync(remade.Record);
        await service.ExportAsync(accepted, Path.Combine(folder, "remade.jpg"));
        Check.SequenceEqual(material.Remade, File.ReadAllBytes(Path.Combine(folder, "remade.jpg")));

        // The other version's record is still Pending, so it is not written either.
        await Check.ThrowsAsync<InvalidDataException>(() => service.ExportAsync(first.Record, Path.Combine(folder, "first.jpg")));
        Check.False(File.Exists(Path.Combine(folder, "first.jpg")), "The earlier version was not accepted and is not written.");
        var firstAccepted = await service.AcceptAsync(first.Record);
        await service.ExportAsync(firstAccepted, Path.Combine(folder, "first.jpg"));
        Check.SequenceEqual(material.First, File.ReadAllBytes(Path.Combine(folder, "first.jpg")));

        // A change in the other version's folder does not touch this version, and a change in this version's folder does.
        material.WriteFolder("review", material.Remade);
        await service.ExportAsync(accepted, Path.Combine(folder, "remade-again.jpg"));
        Check.SequenceEqual(material.Remade, File.ReadAllBytes(Path.Combine(folder, "remade-again.jpg")));
        await Check.ThrowsAsync<InvalidDataException>(() => service.ExportAsync(firstAccepted, Path.Combine(folder, "first-again.jpg")));
        material.WriteFolder("review-r0002", material.First);
        await Check.ThrowsAsync<InvalidDataException>(() => service.ExportAsync(accepted, Path.Combine(folder, "remade-changed.jpg")));
        Check.False(File.Exists(Path.Combine(folder, "remade-changed.jpg")), "A composite that changed is not written.");

        // A record that names the other version's identity does not stand in for it.
        await Check.ThrowsAsync<InvalidDataException>(() => service.ExportAsync(
            accepted with { ResultId = material.RunId, Version = 2, Revision = null }, Path.Combine(folder, "mixed.jpg")));
        Check.False(File.Exists(Path.Combine(folder, "mixed.jpg")), "Names that disagree write nothing.");
    }

    // #469: a temporary file that an earlier write of a record left behind stops neither the save, the read nor the acceptance in the
    // WPD pair store, whether it belongs to another result or to this one. It is never read (the last content below would turn the
    // record into Accepted if it were) and never removed. The two listings of a whole folder still refuse.
    internal static async Task ALeftoverTemporaryRecordStopsNothingInThePairStoreAsync()
    {
        foreach (var ofThisResult in new[] { false, true })
        {
            using var material = new Material();
            material.WriteOriginals();
            material.WriteFolder("review", material.First);
            Directory.CreateDirectory(material.MetadataRoot);
            var target = ofThisResult ? material.RunId : "run-999-9";
            var planted = new Dictionary<string, byte[]>(StringComparer.OrdinalIgnoreCase);
            void Leave(byte[] content)
            {
                var path = material.RecordFile(target) + "." + Guid.NewGuid().ToString("N") + ".partial";
                File.WriteAllBytes(path, content);
                planted.Add(path, content);
            }

            // A write that stopped before its first byte, and one that stopped half-way. Both are there before the first save.
            Leave([]);
            Leave(Encoding.UTF8.GetBytes("{\"resultId\": \"" + target));
            var service = new WpdPairReviewService(material.Root);
            var pending = await service.OpenAsync(material.Result(null, material.First));
            Check.Equal("Pending", pending.Record.State);
            SameRecord(pending.Record, (await service.OpenAsync(material.Result(null, material.First))).Record);

            // A whole Accepted record under a temporary name: an acceptance that stopped before it took the record's name.
            var text = File.ReadAllText(material.RecordFile(material.RunId));
            var acceptedText = text.Replace("\"state\": \"Pending\"", "\"state\": \"Accepted\"", StringComparison.Ordinal);
            Check.False(string.Equals(text, acceptedText, StringComparison.Ordinal), "The planted copy differs from the record.");
            Leave(Encoding.UTF8.GetBytes(acceptedText));
            var store = FileOperatorReviewStore.ForWpdPairReviews(material.MetadataRoot);
            Check.Equal("Pending", (await store.ReadWpdPairAsync(material.RunId, default)).State);

            var accepted = await service.AcceptAsync(pending.Record);
            Check.Equal("Accepted", accepted.State);
            Check.Equal("Accepted", (await store.ReadWpdPairAsync(material.RunId, default)).State);

            // After a start of the app again, the result is still read and output.
            var again = new WpdPairReviewService(material.Root);
            var reopened = await again.OpenAsync(material.Result(null, material.First));
            SameRecord(accepted, reopened.Record);
            var folder = Directory.CreateDirectory(Path.Combine(material.Root, "export")).FullName;
            await again.ExportAsync(reopened.Record, Path.Combine(folder, "a.jpg"));
            Check.SequenceEqual(material.First, File.ReadAllBytes(Path.Combine(folder, "a.jpg")));

            await Check.ThrowsAsync<InvalidDataException>(() => store.LoadAsync());
            await Check.ThrowsAsync<InvalidDataException>(() => store.QueryReadOnlyAsync());

            // Every leftover is there with its bytes, and the writes that succeeded left none of their own.
            Check.Equal(planted.Count, Directory.EnumerateFiles(material.MetadataRoot, "*.partial").Count());
            foreach (var (path, content) in planted)
                Check.SequenceEqual(content, File.ReadAllBytes(path));
        }
    }

    // The stores of the other kinds of review are as they were (#469 changes the WPD pair store only): a leftover, of another record or
    // of this one, refuses the read, the acceptance and both listings, and is kept. A save was never refused for it here.
    internal static async Task ALeftoverTemporaryRecordStillRefusesInTheOtherStoresAsync()
    {
        foreach (var ofThisResult in new[] { false, true })
        {
            var directory = Directory.CreateTempSubdirectory("a0-review-leftover-");
            try
            {
                var store = new FileOperatorReviewStore(directory.FullName);
                var pending = new OperatorReviewRecord
                {
                    ResultId = Guid.NewGuid().ToString("N"),
                    TransactionId = Guid.NewGuid().ToString("N"),
                    ReviewKind = "OriginalsOnly",
                    State = "Pending",
                    UpdatedAtUtc = new DateTimeOffset(2026, 9, 21, 0, 0, 0, TimeSpan.Zero),
                };
                await store.SaveAsync(pending);
                var record = Directory.EnumerateFiles(directory.FullName, "*.json").Single();
                var bytes = File.ReadAllBytes(record);
                var leftover = (ofThisResult ? record : Path.Combine(directory.FullName, "other.json")) +
                    "." + Guid.NewGuid().ToString("N") + ".partial";
                File.WriteAllText(leftover, "{");

                await Check.ThrowsAsync<InvalidDataException>(() => store.ReadOneReadOnlyAsync(pending.ResultId));
                await Check.ThrowsAsync<InvalidDataException>(() => store.AcceptPendingAsync(pending));
                await Check.ThrowsAsync<InvalidDataException>(() => store.LoadAsync());
                await Check.ThrowsAsync<InvalidDataException>(() => store.QueryReadOnlyAsync());
                Check.SequenceEqual(bytes, File.ReadAllBytes(record));

                await store.SaveAsync(pending with { ResultId = Guid.NewGuid().ToString("N") });
                Check.Equal(2, Directory.EnumerateFiles(directory.FullName, "*.json").Count());
                Check.Equal("{", File.ReadAllText(leftover));
            }
            finally
            {
                directory.Delete(recursive: true);
            }
        }
    }

    // The records are compared by their names and facts: the lists inside a record are compared by reference.
    private static void SameRecord(OperatorReviewRecord expected, OperatorReviewRecord actual)
    {
        Check.Equal(expected.ResultId, actual.ResultId);
        Check.Equal(expected.TransactionId, actual.TransactionId);
        Check.Equal(expected.State, actual.State);
        Check.Equal(expected.UpdatedAtUtc, actual.UpdatedAtUtc);
        Check.Equal(expected.Version, actual.Version);
        Check.Equal(expected.Revision, actual.Revision);
        Check.True(expected.WpdPair!.SameAs(actual.WpdPair), "The record keeps the facts of its version.");
    }

    private static void Save(string path, byte[] bytes)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllBytes(path, bytes);
    }
}
