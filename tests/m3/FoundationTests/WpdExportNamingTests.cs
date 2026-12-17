using System.Globalization;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.Hardware;

// Tests for the naming rule, the export into a chosen folder and the remembered preferences (#443).
// Every file these tests touch is under a folder of their own below the system temporary folder.
static partial class WpdExportNamingTests
{
    private static readonly DateTime Moment = new(2026, 12, 5, 9, 8, 7);

    internal static Task NamesAreBuiltFromTheRuleAsync()
    {
        var name = WpdExportNaming.NameOf(WpdExportNamingRule.Default, Moment);
        Check.Equal("A0_0001.jpg", name.FileName);
        Check.Equal(WpdExportNameProblem.None, name.Problem);

        Check.Equal("X-005_v.jpg", Name(new("X-", "_v", WpdExportNameCore.Sequence, 3, 5)).FileName);
        Check.Equal("X-12345_v.jpg", Name(new("X-", "_v", WpdExportNameCore.Sequence, 3, 12345)).FileName);
        Check.Equal("07.jpg", Name(new("", "", WpdExportNameCore.Sequence, 2, 7)).FileName);
        Check.Equal("123.jpg", Name(new("", "", WpdExportNameCore.Sequence, 2, 123)).FileName);
        Check.Equal("000001.jpg", Name(new("", "", WpdExportNameCore.Sequence, 6, 1)).FileName);
        Check.Equal("A_20261205_s.jpg", Name(new("A_", "_s", WpdExportNameCore.Date, 4, 9)).FileName);
        Check.Equal("A_20261205-090807_s.jpg", Name(new("A_", "_s", WpdExportNameCore.DateTime, 4, 9)).FileName);
        Check.Equal("20261205-090807.jpg", Name(new("", "", WpdExportNameCore.DateTime, 4, 9)).FileName);

        // Out-of-range values are brought into range, and no null text can reach the name.
        Check.Equal("000009.jpg", Name(new("", "", WpdExportNameCore.Sequence, 10, 9)).FileName);
        Check.Equal("01.jpg", Name(new("", "", WpdExportNameCore.Sequence, 0, -5)).FileName);
        Check.Equal("999999999.jpg", Name(new("", "", WpdExportNameCore.Sequence, 4, int.MaxValue)).FileName);
        Check.Equal("0001.jpg", Name(new(null!, null!, WpdExportNameCore.Sequence, 4, 1)).FileName);

        var normalized = new WpdExportNamingRule(null!, null!, (WpdExportNameCore)99, 1, 0).Normalized();
        Check.Equal(new WpdExportNamingRule("", "", WpdExportNameCore.Sequence, 2, 1), normalized);
        Check.Equal(new WpdExportNamingRule("p", "s", WpdExportNameCore.Date, 6, 999_999_999),
            new WpdExportNamingRule("p", "s", WpdExportNameCore.Date, 99, int.MaxValue).Normalized());
        Check.Equal(2, WpdExportNamingRule.MinimumDigits);
        Check.Equal(6, WpdExportNamingRule.MaximumDigits);
        Check.Equal(999_999_999, WpdExportNamingRule.MaximumNumber);
        return Task.CompletedTask;
    }

    internal static Task NamesDoNotDependOnTheCurrentCultureAsync()
    {
        var before = CultureInfo.CurrentCulture;
        try
        {
            // The Thai calendar would write the year 2569, and some cultures use other digits.
            foreach (var culture in new[] { "th-TH", "ar-SA", "fa-IR" })
            {
                CultureInfo.CurrentCulture = new CultureInfo(culture);
                Check.Equal("A_20261205-090807_0042.jpg",
                    Name(new("A_", "_0042", WpdExportNameCore.DateTime, 4, 1)).FileName);
                Check.Equal("A_0042.jpg", Name(new("A_", "", WpdExportNameCore.Sequence, 4, 42)).FileName);
            }
        }
        finally
        {
            CultureInfo.CurrentCulture = before;
        }
        return Task.CompletedTask;
    }

    internal static Task NameProblemsAreReportedAndNothingIsRewrittenAsync()
    {
        foreach (var bad in new[] { "a/b", @"a\b", "a:", "a*", "a?", "a\"", "a<", "a>", "a|", "a\u0000", "a\u0001", "a\n", "a\u001f", "a\u007f" })
        {
            var name = Name(WpdExportNamingRule.Default with { Prefix = bad });
            Check.Equal(WpdExportNameProblem.InvalidCharacter, name.Problem);
            Check.Equal(bad + "0001.jpg", name.FileName);
            Check.Equal(WpdExportNameProblem.InvalidCharacter, Name(WpdExportNamingRule.Default with { Prefix = "", Suffix = bad }).Problem);
        }

        foreach (var reserved in new[]
                 {
                     "CON.", "con.", "Con.", "PRN.", "AUX.", "NUL.", "NUL .", "COM0.", "COM1.", "com9.", "LPT0.", "LPT9.", "lpt3.",
                     "COM\u00b9.", "COM\u00b2.", "COM\u00b3.", "LPT\u00b9.", "LPT\u00b2.", "LPT\u00b3.", "CONIN$.", "CONOUT$."
                 })
        {
            var name = Name(WpdExportNamingRule.Default with { Prefix = reserved });
            Check.Equal(WpdExportNameProblem.ReservedName, name.Problem);
            Check.Equal(reserved + "0001.jpg", name.FileName);
        }
        // Only the part before the first dot counts, so a longer first part is an ordinary name.
        foreach (var fine in new[] { "CON", "COM10.", "COMA.", "CONX.", "A.CON.", "XCON.", "LPT.", "COM.", "AUX_" })
            Check.Equal(WpdExportNameProblem.None, Name(WpdExportNamingRule.Default with { Prefix = fine }).Problem);

        // A name Windows would change by itself: a leading space, or a space or dot right before the extension.
        Check.Equal(WpdExportNameProblem.ReservedName, Name(WpdExportNamingRule.Default with { Prefix = " A" }).Problem);
        Check.Equal(WpdExportNameProblem.ReservedName, Name(new("A_", " ", WpdExportNameCore.Date, 4, 1)).Problem);
        Check.Equal(WpdExportNameProblem.ReservedName, Name(new("A_", ".", WpdExportNameCore.Date, 4, 1)).Problem);
        Check.Equal(WpdExportNameProblem.ReservedName, Name(new("A_", "..", WpdExportNameCore.Sequence, 4, 1)).Problem);
        Check.Equal(WpdExportNameProblem.None, Name(new("A_", " v2", WpdExportNameCore.Date, 4, 1)).Problem);
        Check.Equal(WpdExportNameProblem.None, Name(new("A_", ".v2", WpdExportNameCore.Date, 4, 1)).Problem);
        Check.Equal(WpdExportNameProblem.None, Name(new(".", "", WpdExportNameCore.Date, 4, 1)).Problem);

        // 255 characters is the longest name; one more is too long.
        var longest = new string('a', 255 - "0001.jpg".Length);
        Check.Equal(WpdExportNameProblem.None, Name(WpdExportNamingRule.Default with { Prefix = longest }).Problem);
        var tooLong = Name(WpdExportNamingRule.Default with { Prefix = longest + "a" });
        Check.Equal(WpdExportNameProblem.TooLong, tooLong.Problem);
        Check.Equal(256, tooLong.FileName.Length);

        // More than one problem: invalid character first, then reserved name, then length.
        var padding = new string('a', 300);
        Check.Equal(WpdExportNameProblem.InvalidCharacter, Name(WpdExportNamingRule.Default with { Prefix = "CON.:" + padding }).Problem);
        Check.Equal(WpdExportNameProblem.ReservedName, Name(WpdExportNamingRule.Default with { Prefix = "CON." + padding }).Problem);
        Check.Equal(WpdExportNameProblem.TooLong, Name(WpdExportNamingRule.Default with { Prefix = padding }).Problem);
        return Task.CompletedTask;
    }

    internal static Task TheNextNumberMovesOnlyForASequenceAsync()
    {
        var rule = new WpdExportNamingRule("A_", "_s", WpdExportNameCore.Sequence, 5, 41);
        Check.Equal(rule with { NextNumber = 42 }, WpdExportNaming.AfterExport(rule));
        var last = rule with { NextNumber = WpdExportNamingRule.MaximumNumber };
        Check.Equal(last, WpdExportNaming.AfterExport(last));
        Check.Equal(last, WpdExportNaming.AfterExport(rule with { NextNumber = WpdExportNamingRule.MaximumNumber - 1 }));
        foreach (var core in new[] { WpdExportNameCore.Date, WpdExportNameCore.DateTime })
        {
            var dated = rule with { Core = core };
            Check.Equal(dated, WpdExportNaming.AfterExport(dated));
        }
        return Task.CompletedTask;
    }

    internal static Task PathLengthIsCheckedAgainstTheClassicLimitAsync()
    {
        var folder = @"C:\" + new string('a', 230);
        Check.Equal(233, folder.Length);
        Check.False(WpdExportNaming.PathTooLong(folder, new string('b', 25)), "233 + separator + 25 is 259.");
        Check.True(WpdExportNaming.PathTooLong(folder, new string('b', 26)), "233 + separator + 26 is 260.");
        var withSeparator = folder + @"\";
        Check.False(WpdExportNaming.PathTooLong(withSeparator, new string('b', 25)), "A trailing separator is not counted twice.");
        Check.True(WpdExportNaming.PathTooLong(withSeparator, new string('b', 26)), "One more character is over the limit.");
        Check.False(WpdExportNaming.PathTooLong(@"C:\out", "A0_0001.jpg"), "A short path is fine.");
        return Task.CompletedTask;
    }

    internal static async Task ExportToFolderWritesTheRecordedCompositeAndNeverReplacesAsync()
    {
        using var fixture = await ExportFixture.CreateAsync();
        var folder = fixture.MakeFolder("out");

        var written = await fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, "A0_0001.jpg");
        Check.Equal(Path.Combine(folder, "A0_0001.jpg"), written);
        Check.SequenceEqual(fixture.Composite, File.ReadAllBytes(written));
        Check.Equal(Convert.ToHexString(SHA256.HashData(fixture.Composite)), Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(written))));
        Check.False(Directory.EnumerateFiles(folder, ".a0-export-*").Any(), "No staging file is left behind.");

        // The second press of the same name stops and tells; the file that is there keeps its bytes.
        await ExpectFailureAsync(WpdExportFailure.NameTaken,
            () => fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, "A0_0001.jpg"));
        Check.SequenceEqual(fixture.Composite, File.ReadAllBytes(written));

        byte[] other = [1, 2, 3];
        var taken = Path.Combine(folder, "taken.jpg");
        File.WriteAllBytes(taken, other);
        await ExpectFailureAsync(WpdExportFailure.NameTaken,
            () => fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, "taken.jpg"));
        await ExpectFailureAsync(WpdExportFailure.NameTaken,
            () => fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, "TAKEN.JPG"));
        Check.SequenceEqual(other, File.ReadAllBytes(taken));

        var directoryWithTheName = Directory.CreateDirectory(Path.Combine(folder, "dir.jpg")).FullName;
        await ExpectFailureAsync(WpdExportFailure.NameTaken,
            () => fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, "dir.jpg"));
        Check.True(Directory.Exists(directoryWithTheName), "A folder with the name stays as it is.");

        Check.SequenceEqual(new[] { "A0_0001.jpg", "taken.jpg" },
            Directory.EnumerateFiles(folder).Select(file => Path.GetFileName(file)!).Order().ToArray());
        Check.False(Directory.EnumerateFileSystemEntries(folder, ".a0-export-*").Any(), "A refused name leaves no staging file.");

        // A name that is free still works afterwards.
        var second = await fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, "A0_0002.jpg");
        Check.SequenceEqual(fixture.Composite, File.ReadAllBytes(second));
        var exception = await CatchAsync(() => fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, "A0_0002.jpg"));
        Check.True(exception is WpdExportException { Failure: WpdExportFailure.NameTaken, InnerException: not null },
            "A failed export keeps the original error.");
        Check.True(exception is IOException, "The typed error is an IOException.");
    }

    internal static async Task ExportToFolderSeparatesFolderProblemsAsync()
    {
        using var fixture = await ExportFixture.CreateAsync();
        var folder = fixture.MakeFolder("out");

        Check.Equal<WpdExportFailure?>(null, fixture.Service.FolderProblem(folder));
        Check.Equal<WpdExportFailure?>(null, fixture.Service.FolderProblem(folder + Path.DirectorySeparatorChar));

        var missing = Path.Combine(fixture.Directory, "not-there");
        Check.Equal<WpdExportFailure?>(WpdExportFailure.FolderMissing, fixture.Service.FolderProblem(missing));
        await ExpectFailureAsync(WpdExportFailure.FolderMissing,
            () => fixture.Service.ExportToFolderAsync(fixture.Accepted, missing, "A0_0001.jpg"));
        Check.False(Directory.Exists(missing), "A missing folder is not made.");

        var aFile = Path.Combine(fixture.Directory, "a-file");
        File.WriteAllBytes(aFile, [1]);
        Check.Equal<WpdExportFailure?>(WpdExportFailure.FolderMissing, fixture.Service.FolderProblem(aFile));
        Check.Equal<WpdExportFailure?>(WpdExportFailure.FolderMissing,
            fixture.Service.FolderProblem(Path.Combine(missing, "deeper")));

        // A share (\\server\share\dir) is a form that is taken since #458; it is tried in WpdExportNamingTests.Destination without a network.
        // What is still not taken: relative paths, device paths, the shares of the Linux subsystem and a stream after the folder.
        foreach (var notLocal in new[]
                 {
                     "", " ", "relative", @"relative\dir", @"\rooted", @"\\?\C:\dir", @"\\.\C:\dir", "C:dir", "C:/out/../out",
                     @"\\wsl$\Ubuntu\home", @"\\wsl.localhost\Ubuntu\home", @"C:\dir:stream",
                 })
        {
            Check.Equal<WpdExportFailure?>(WpdExportFailure.NotFixedLocal, fixture.Service.FolderProblem(notLocal));
            await ExpectFailureAsync(WpdExportFailure.NotFixedLocal,
                () => fixture.Service.ExportToFolderAsync(fixture.Accepted, notLocal, "A0_0001.jpg"));
        }
        Check.Equal<WpdExportFailure?>(WpdExportFailure.NotFixedLocal, fixture.Service.FolderProblem(null!));

        // The Camera Agent's evidence root, and anything under it, is not a place to export to.
        var evidence = Path.Combine(fixture.Directory, "A0CameraStitcher", "operator-wpd");
        Check.True(Directory.Exists(evidence), "The fixture made the evidence folder.");
        Check.Equal<WpdExportFailure?>(WpdExportFailure.OwnFolder, fixture.Service.FolderProblem(evidence));
        Check.Equal<WpdExportFailure?>(WpdExportFailure.OwnFolder, fixture.Service.FolderProblem(Path.Combine(evidence, "pairs")));
        await ExpectFailureAsync(WpdExportFailure.OwnFolder,
            () => fixture.Service.ExportToFolderAsync(fixture.Accepted, evidence, "A0_0001.jpg"));
        Check.False(File.Exists(Path.Combine(evidence, "A0_0001.jpg")), "Nothing is written into the evidence.");

        // A folder that is, or lies below, a reparse point (a symbolic link, a junction) is named as that kind, and nothing is written through it. The rule that refuses it is the one the export had; only its name is new (#453).
        var linkTarget = fixture.MakeFolder("reparse-target");
        System.IO.Directory.CreateDirectory(Path.Combine(linkTarget, "child"));
        var link = Path.Combine(fixture.Directory, "reparse-link");
        System.IO.Directory.CreateSymbolicLink(link, linkTarget);
        try
        {
            Check.Equal<WpdExportFailure?>(WpdExportFailure.ReparsePoint, fixture.Service.FolderProblem(link));
            Check.Equal<WpdExportFailure?>(WpdExportFailure.ReparsePoint, fixture.Service.FolderProblem(Path.Combine(link, "child")));
            await ExpectFailureAsync(WpdExportFailure.ReparsePoint,
                () => fixture.Service.ExportToFolderAsync(fixture.Accepted, link, "A0_0001.jpg"));
            await ExpectFailureAsync(WpdExportFailure.ReparsePoint,
                () => fixture.Service.ExportToFolderAsync(fixture.Accepted, Path.Combine(link, "child"), "A0_0001.jpg"));
            Check.False(File.Exists(Path.Combine(linkTarget, "A0_0001.jpg")) || File.Exists(Path.Combine(linkTarget, "child", "A0_0001.jpg")),
                "Nothing is written through a reparse point.");
        }
        finally
        {
            System.IO.Directory.Delete(link);
        }

        // A name of the longest allowed length makes the whole path pass 259 characters in any folder, so nothing is written.
        var longName = new string('a', 251) + ".jpg";
        Check.Equal(WpdExportNameProblem.None, WpdExportNaming.ProblemOfFileName(longName));
        await ExpectFailureAsync(WpdExportFailure.Other,
            () => fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, longName));
        Check.False(Directory.EnumerateFileSystemEntries(folder).Any(), "A too-long path writes nothing.");
    }

    // The app's own records folder and its settings folder are refused like the evidence folder: the folder itself and anything below it,
    // both when the folder is chosen and when a file is written. A folder that only starts with the same letters is still allowed (#456).
    internal static async Task ExportToFolderRefusesTheAppsOwnRecordsAndSettingsAsync()
    {
        using var fixture = await ExportFixture.CreateAsync();
        var app = Path.Combine(fixture.Directory, "A0CameraStitcher");
        var records = System.IO.Directory.CreateDirectory(Path.Combine(app, "operator-wpd-review")).FullName;
        var settings = System.IO.Directory.CreateDirectory(Path.Combine(app, WpdExportPreferencesStore.FolderName)).FullName;
        var recordsChild = System.IO.Directory.CreateDirectory(Path.Combine(records, "child")).FullName;
        var settingsChild = System.IO.Directory.CreateDirectory(Path.Combine(settings, "child")).FullName;

        foreach (var refused in new[] { records, recordsChild, settings, settingsChild })
        {
            Check.Equal<WpdExportFailure?>(WpdExportFailure.OwnFolder, fixture.Service.FolderProblem(refused));
            await ExpectFailureAsync(WpdExportFailure.OwnFolder,
                () => fixture.Service.ExportToFolderAsync(fixture.Accepted, refused, "A0_0001.jpg"));
            Check.False(File.Exists(Path.Combine(refused, "A0_0001.jpg")), "Nothing is written into the app's own folders.");

            // The write of a chosen file path is refused with the same rule.
            await ExpectFailureAsync(WpdExportFailure.OwnFolder,
                () => fixture.Service.ExportAsync(fixture.Accepted, Path.Combine(refused, "chosen.jpg")));
            Check.False(File.Exists(Path.Combine(refused, "chosen.jpg")), "A chosen file is not written into the app's own folders.");
        }

        // The case of the letters does not matter on Windows.
        Check.Equal<WpdExportFailure?>(WpdExportFailure.OwnFolder, fixture.Service.FolderProblem(records.ToUpperInvariant()));

        // Folders beside them, with a name that starts the same way, are still places to export to.
        foreach (var beside in new[] { "operator-wpd-review-copy", WpdExportPreferencesStore.FolderName + "-copy" })
        {
            var folder = System.IO.Directory.CreateDirectory(Path.Combine(app, beside)).FullName;
            Check.Equal<WpdExportFailure?>(null, fixture.Service.FolderProblem(folder));
            var written = await fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, "A0_0001.jpg");
            Check.SequenceEqual(fixture.Composite, File.ReadAllBytes(written));
        }
    }

    internal static async Task ExportToFolderRefusesNamesThatAreNotPlainNamesAsync()
    {
        using var fixture = await ExportFixture.CreateAsync();
        var folder = fixture.MakeFolder("out");
        foreach (var name in new[]
                 {
                     "", ".", "..", @"sub\x.jpg", "sub/x.jpg", @"..\x.jpg", "../x.jpg", @"C:\x.jpg", "C:x.jpg", "a:b.jpg", "x.jpg:s",
                     "con.jpg", "NUL.jpg", " x.jpg", "x .jpg", "x..jpg", "x*.jpg", new string('a', 252) + ".jpg", "x.png", "x"
                 })
        {
            await Check.ThrowsAsync<InvalidDataException>(() => fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, name));
        }
        await Check.ThrowsAsync<InvalidDataException>(() => fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, null!));
        Check.False(Directory.EnumerateFileSystemEntries(folder).Any(), "A refused name writes nothing.");
        Check.False(Directory.EnumerateFileSystemEntries(fixture.Directory).Any(entry => entry.EndsWith("x.jpg", StringComparison.OrdinalIgnoreCase)),
            "A refused name writes nothing beside the folder either.");
    }

    internal static async Task ExportToFolderKeepsTheEarlierRulesForRecordsAndCancellationAsync()
    {
        using var fixture = await ExportFixture.CreateAsync();
        var folder = fixture.MakeFolder("out");

        // A review that is still pending is refused as before, and nothing is written.
        await Check.ThrowsAsync<InvalidDataException>(() => fixture.Service.ExportToFolderAsync(fixture.Pending, folder, "A0_0001.jpg"));
        Check.False(Directory.EnumerateFileSystemEntries(folder).Any(), "Nothing is exported before acceptance.");
        await Check.ThrowsAsync<ArgumentNullException>(() => fixture.Service.ExportToFolderAsync(null!, folder, "A0_0001.jpg"));

        // A cancelled export is a cancellation, not a typed export failure.
        using var cancelled = new CancellationTokenSource();
        cancelled.Cancel();
        var thrown = await CatchAsync(() => fixture.Service.ExportToFolderAsync(fixture.Accepted, folder, "A0_0001.jpg", cancelled.Token));
        Check.True(thrown is OperationCanceledException, "A cancellation is passed on unwrapped.");
        Check.False(Directory.EnumerateFileSystemEntries(folder).Any(), "A cancelled export leaves nothing.");

        // The earlier single-file export still works the same way next to it.
        var destination = Path.Combine(folder, "plain.jpg");
        await fixture.Service.ExportAsync(fixture.Accepted, destination);
        Check.SequenceEqual(fixture.Composite, File.ReadAllBytes(destination));
        await Check.ThrowsAsync<IOException>(() => fixture.Service.ExportAsync(fixture.Accepted, destination));
    }

    internal static Task PreferencesRoundTripAndAreReplacedInOneStepAsync()
    {
        using var directory = new TempFolder();
        var path = Path.Combine(directory.Path, "prefs", "export-preferences.json");
        var store = new WpdExportPreferencesStore(path);

        Check.Equal(WpdExportPreferences.Default, store.Load());
        Check.Equal<string?>(null, WpdExportPreferences.Default.Folder);
        Check.Equal(WpdExportNamingRule.Default, WpdExportPreferences.Default.Rule);
        Check.False(Directory.Exists(Path.Combine(directory.Path, "prefs")), "Loading makes nothing.");

        var chosen = Directory.CreateDirectory(Path.Combine(directory.Path, "chosen folder")).FullName;
        var first = new WpdExportPreferences(chosen, new("P_", "_S", WpdExportNameCore.DateTime, 5, 77));
        Check.True(store.Save(first), "The first save makes the folder and the file.");
        Check.Equal(first, new WpdExportPreferencesStore(path).Load());
        var text = File.ReadAllText(path);
        Check.True(text.Contains("a0.operator-wpd.export-preferences.v1", StringComparison.Ordinal), "The schema name is written.");
        Check.True(text.Contains("\"dateTime\"", StringComparison.Ordinal), "The core is written by name.");

        var second = new WpdExportPreferences(null, new("日本語", "", WpdExportNameCore.Sequence, 2, 999_999_999));
        Check.True(store.Save(second), "A second save replaces the file.");
        Check.Equal(second, store.Load());
        foreach (var core in new[] { WpdExportNameCore.Sequence, WpdExportNameCore.Date, WpdExportNameCore.DateTime })
        {
            var each = new WpdExportPreferences(chosen, new("a\"b\\c", "<&>", core, 3, 12));
            Check.True(store.Save(each), "Each core can be saved.");
            Check.Equal(each, store.Load());
        }
        Check.SequenceEqual(new[] { "export-preferences.json" },
            Directory.EnumerateFiles(Path.GetDirectoryName(path)!).Select(file => Path.GetFileName(file)!).ToArray());

        // Values are brought into range when they are saved, and a folder that is not absolute is not kept.
        Check.True(store.Save(new WpdExportPreferences(@"relative\folder", new("", "", WpdExportNameCore.Sequence, 99, 0))), "Out-of-range values are normalized.");
        Check.Equal(new WpdExportPreferences(null, new("", "", WpdExportNameCore.Sequence, 6, 1)), store.Load());

        // A folder with a control character is not kept either: it is written as "not chosen", and the rule beside it is kept.
        Check.True(store.Save(new WpdExportPreferences(chosen + "\nx", new("P_", "", WpdExportNameCore.Date, 4, 3))), "The rule is still saved.");
        Check.Equal(new WpdExportPreferences(null, new("P_", "", WpdExportNameCore.Date, 4, 3)), store.Load());
        return Task.CompletedTask;
    }

    internal static Task PreferencesThatAreNotExactlyRightReadAsTheDefaultAsync()
    {
        using var directory = new TempFolder();
        var path = Path.Combine(directory.Path, "export-preferences.json");
        var store = new WpdExportPreferencesStore(path);
        var chosen = directory.Path;
        var json = Json(chosen);
        File.WriteAllText(path, json);
        Check.Equal(new WpdExportPreferences(chosen, new("A_", "_s", WpdExportNameCore.Date, 4, 12)), store.Load());

        var bad = new Dictionary<string, string>
        {
            ["empty file"] = "",
            ["broken text"] = "{",
            ["not an object"] = "[]",
            ["a number"] = "5",
            ["unknown item"] = Json(chosen).Replace("\"nextNumber\"", "\"extra\": 1, \"nextNumber\"", StringComparison.Ordinal),
            ["duplicate item"] = Json(chosen).Replace("\"prefix\"", "\"prefix\": \"Z\", \"prefix\"", StringComparison.Ordinal),
            ["missing item"] = Json(chosen).Replace("\"suffix\": \"_s\",", "", StringComparison.Ordinal),
            ["other schema"] = Json(chosen).Replace(".v1", ".v2", StringComparison.Ordinal),
            ["schema is a number"] = Json(chosen).Replace("\"a0.operator-wpd.export-preferences.v1\"", "1", StringComparison.Ordinal),
            ["digits 1"] = Json(chosen, digits: "1"),
            ["digits 7"] = Json(chosen, digits: "7"),
            ["digits fraction"] = Json(chosen, digits: "4.5"),
            ["digits text"] = Json(chosen, digits: "\"4\""),
            ["next 0"] = Json(chosen, next: "0"),
            ["next above maximum"] = Json(chosen, next: "1000000000"),
            ["next negative"] = Json(chosen, next: "-3"),
            ["next huge"] = Json(chosen, next: "99999999999999999999"),
            ["unknown core"] = Json(chosen, core: "weird"),
            ["core other case"] = Json(chosen, core: "Date"),
            ["core number"] = Json(chosen, core: "1"),
            ["prefix null"] = Json(chosen).Replace("\"prefix\": \"A_\"", "\"prefix\": null", StringComparison.Ordinal),
            ["folder number"] = Json(chosen).Replace(Json(chosen).Split('\n')[2], "\"folder\": 5,", StringComparison.Ordinal),
            ["trailing comma"] = Json(chosen).Replace("\n}", ",\n}", StringComparison.Ordinal),
            ["comment"] = "// note\n" + Json(chosen),
            ["too large"] = Json(chosen, prefix: new string('a', 20_000))
        };
        foreach (var (what, content) in bad)
        {
            File.WriteAllText(path, content, new UTF8Encoding(false));
            Check.True(store.Load() == WpdExportPreferences.Default, "Reads as the default: " + what);
        }

        // A folder that is not absolute becomes "not chosen" and the rest of the file is kept.
        File.WriteAllText(path, Json(@"relative\folder"));
        Check.Equal(new WpdExportPreferences(null, new("A_", "_s", WpdExportNameCore.Date, 4, 12)), store.Load());
        File.WriteAllText(path, Json(""));
        Check.Equal<string?>(null, store.Load().Folder);
        File.WriteAllText(path, Json(null));
        Check.Equal<string?>(null, store.Load().Folder);

        // A folder with a control character (a line break, a tab, anything below U+0020) becomes "not chosen" as well, and the rest of the
        // file is kept. The character is written the way JSON carries it, escaped; the path is absolute apart from it.
        const string Mark = "@@CONTROL@@";
        foreach (var escaped in new[] { "\\n", "\\r", "\\t", "\\u0000", "\\u0001", "\\u001f" })
        {
            File.WriteAllText(path, Json(Path.Combine(directory.Path, "line" + Mark + "break")).Replace(Mark, escaped, StringComparison.Ordinal));
            Check.True(store.Load() == new WpdExportPreferences(null, new("A_", "_s", WpdExportNameCore.Date, 4, 12)),
                "A folder with a control character reads as not chosen, and the rule is kept: " + escaped);
        }

        // A character that Windows allows in a folder name is kept, a direction mark among them.
        var marked = Path.Combine(directory.Path, "right‮left");
        File.WriteAllText(path, Json(marked));
        Check.Equal<string?>(marked, store.Load().Folder);

        // A folder that does not exist is still returned: whether it exists is checked when it is used.
        var gone = Path.Combine(directory.Path, "gone");
        File.WriteAllText(path, Json(gone));
        Check.Equal<string?>(gone, store.Load().Folder);

        // A path that is not an absolute fixed local path reads as the default and cannot be saved to.
        var relative = new WpdExportPreferencesStore("export-preferences.json");
        Check.Equal(WpdExportPreferences.Default, relative.Load());
        Check.False(relative.Save(WpdExportPreferences.Default), "A relative path is not written.");
        Check.False(new WpdExportPreferencesStore(null!).Save(WpdExportPreferences.Default), "No path is not written.");
        Check.Equal(WpdExportPreferences.Default, new WpdExportPreferencesStore(@"\\server\share\x.json").Load());
        Check.False(new WpdExportPreferencesStore(@"\\server\share\x.json").Save(WpdExportPreferences.Default), "A network path is not written.");
        // A directory where the file should be reads as the default.
        Directory.CreateDirectory(Path.Combine(directory.Path, "as-directory.json"));
        Check.Equal(WpdExportPreferences.Default, new WpdExportPreferencesStore(Path.Combine(directory.Path, "as-directory.json")).Load());
        return Task.CompletedTask;
    }

    internal static Task PreferencesThatCannotBeWrittenLeaveTheOldFileAsync()
    {
        using var directory = new TempFolder();
        var path = Path.Combine(directory.Path, "p", "export-preferences.json");
        var store = new WpdExportPreferencesStore(path);
        var first = new WpdExportPreferences(directory.Path, new("A_", "", WpdExportNameCore.Sequence, 4, 3));
        Check.True(store.Save(first), "The first save works.");
        var before = File.ReadAllBytes(path);

        // Too large to be read back, so it is not written.
        Check.False(store.Save(new WpdExportPreferences(null, WpdExportNamingRule.Default with { Prefix = new string('a', 20_000) })),
            "A file the reader would refuse is not written.");
        Check.SequenceEqual(before, File.ReadAllBytes(path));
        Check.Equal(first, store.Load());

        // A file under a plain file cannot be made.
        var blocker = Path.Combine(directory.Path, "blocker");
        File.WriteAllBytes(blocker, [1]);
        Check.False(new WpdExportPreferencesStore(Path.Combine(blocker, "x.json")).Save(first), "A file in the way stops the save.");
        Check.True(new WpdExportPreferencesStore(Path.Combine(blocker, "x.json")).Load() == WpdExportPreferences.Default, "Nothing is read from under a file.");

        // The target is a folder, so the replacement fails and its staging file is removed.
        var asFolder = Path.Combine(directory.Path, "q", "export-preferences.json");
        Directory.CreateDirectory(asFolder);
        Check.False(new WpdExportPreferencesStore(asFolder).Save(first), "A folder in the place of the file stops the save.");
        Check.False(Directory.EnumerateFileSystemEntries(Path.Combine(directory.Path, "q"), "*.partial").Any(), "The staging file is removed.");
        Check.SequenceEqual(new[] { "export-preferences.json" },
            Directory.EnumerateFiles(Path.GetDirectoryName(path)!).Select(file => Path.GetFileName(file)!).ToArray());
        return Task.CompletedTask;
    }

    internal static Task PreferencesKnownFolderIsBesideTheEvidenceAndNotInsideItAsync()
    {
        var field = typeof(WpdExportPreferencesStore).GetField("_path", BindingFlags.Instance | BindingFlags.NonPublic)!;
        var known = (string)field.GetValue(WpdExportPreferencesStore.ForKnownFolder())!;
        var tail = Path.Combine("A0CameraStitcher", "operator-wpd-preferences", "export-preferences.json");
        Check.True(known.EndsWith(Path.DirectorySeparatorChar + tail, StringComparison.Ordinal), "The known folder is the agreed place.");
        Check.False(known.Contains(Path.DirectorySeparatorChar + "operator-wpd" + Path.DirectorySeparatorChar, StringComparison.Ordinal),
            "It is not inside the Camera Agent's evidence root.");
        Check.False(known.Contains("operator-wpd-review", StringComparison.Ordinal), "It is not inside the review records.");
        return Task.CompletedTask;
    }

    private static WpdExportName Name(WpdExportNamingRule rule) => WpdExportNaming.NameOf(rule, Moment);

    private static string Json(string? folder, string digits = "4", string next = "12", string core = "date", string prefix = "A_")
    {
        string FolderText() => folder is null ? "null" : "\"" + folder.Replace("\\", "\\\\", StringComparison.Ordinal) + "\"";
        var coreText = core.StartsWith('\"') || char.IsDigit(core[0]) ? core : "\"" + core + "\"";
        return "{\n" +
            "  \"schemaVersion\": \"a0.operator-wpd.export-preferences.v1\",\n" +
            "  \"folder\": " + FolderText() + ",\n" +
            "  \"prefix\": \"" + prefix + "\",\n" +
            "  \"suffix\": \"_s\",\n" +
            "  \"core\": " + coreText + ",\n" +
            "  \"digits\": " + digits + ",\n" +
            "  \"nextNumber\": " + next + "\n}";
    }

    private static async Task ExpectFailureAsync(WpdExportFailure expected, Func<Task> action)
    {
        var exception = await CatchAsync(action);
        if (exception is not WpdExportException typed)
            throw new InvalidOperationException($"Expected a typed export failure {expected}, got {exception?.GetType().Name ?? "no exception"}.");
        Check.Equal(expected, typed.Failure);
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

    private sealed class TempFolder : IDisposable
    {
        private readonly DirectoryInfo _directory = Directory.CreateTempSubdirectory("a0-wpd-export-prefs-");
        public string Path => _directory.FullName;
        public void Dispose() => _directory.Delete(recursive: true);
    }

    // An accepted review in a folder of its own: the same layout the pair review tests use.
    private sealed class ExportFixture : IDisposable
    {
        private readonly TempFolder _folder;
        internal WpdPairReviewService Service { get; private init; } = null!;
        internal OperatorReviewRecord Pending { get; private init; } = null!;
        internal OperatorReviewRecord Accepted { get; private init; } = null!;
        internal byte[] Composite { get; private init; } = [];
        internal string Directory => _folder.Path;

        internal string MakeFolder(string name) => System.IO.Directory.CreateDirectory(Path.Combine(Directory, name)).FullName;

        internal static async Task<ExportFixture> CreateAsync()
        {
            var folder = new TempFolder();
            try
            {
                var service = new WpdPairReviewService(folder.Path);
                var source = (WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(
                    WpdCameraAgentProtocolV3Tests.Read("state-capture-composite-warning.response.json"), "wd-0002",
                    WpdCameraAgentProtocolV3Tests.Registered).Value ?? throw new InvalidDataException("Expected a state fixture."))
                    .Capture.Result!;
                var run = Path.Combine(folder.Path, "A0CameraStitcher", "operator-wpd", "pairs", source.RunId);
                byte[] composite = [0xff, 0xd8, 1, 0xff, 0xd9];
                byte[] originalA = [0xff, 0xd8, 2, 0xff, 0xd9];
                byte[] originalB = [0xff, 0xd8, 3, 0xff, 0xd9];
                Save(Path.Combine(run, "review-fallback", "uncalibrated-review.jpg"), composite);
                Save(Path.Combine(run, "capture", "CAM-A", "original.jpg"), originalA);
                Save(Path.Combine(run, "capture", "CAM-B", "original.jpg"), originalB);
                var result = source with
                {
                    Images = source.Images.Select(image =>
                    {
                        var bytes = image.Role == WpdV3ImageRole.Composite ? composite :
                            image.CameraAlias == "CAM-A" ? originalA : originalB;
                        return image with { Bytes = bytes.Length, Sha256 = Convert.ToHexString(SHA256.HashData(bytes)) };
                    }).ToArray()
                };
                var pending = await service.OpenAsync(result);
                var accepted = await service.AcceptAsync(pending.Record);
                var fixture = new ExportFixture(folder)
                {
                    Service = service, Pending = pending.Record, Accepted = accepted, Composite = composite
                };
                return fixture;
            }
            catch
            {
                folder.Dispose();
                throw;
            }
        }

        private ExportFixture(TempFolder folder) => _folder = folder;

        private static void Save(string path, byte[] bytes)
        {
            System.IO.Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            File.WriteAllBytes(path, bytes);
        }

        public void Dispose() => _folder.Dispose();
    }
}
