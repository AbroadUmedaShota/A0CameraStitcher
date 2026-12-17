using System.Reflection;
using System.Text;
using A0CameraStitcher.M3.Foundation;

// Tests for the remembered display preferences of the live grid (#459).
// Every file these tests touch is under a folder of their own below the system temporary folder; the application's
// real settings folder is never read or written (the known-folder test only reads the path the store was built with).
static class WpdDisplayPreferencesStoreTests
{
    private static readonly WpdGridLineColor[] AllColors =
        [WpdGridLineColor.White, WpdGridLineColor.Black, WpdGridLineColor.Red, WpdGridLineColor.LightBlue, WpdGridLineColor.YellowGreen];

    internal static Task DefaultsAndClampingAreFixedAsync()
    {
        var shown = WpdDisplayPreferences.Default;
        Check.False(shown.GridShown, "The grid is hidden by default.");
        Check.Equal(7, shown.HorizontalLines);
        Check.Equal(11, shown.VerticalLines);
        Check.Equal(1, shown.Thickness);
        Check.False(shown.Diagonals, "The diagonals are off by default.");
        Check.Equal(WpdGridLineColor.YellowGreen, shown.Color);
        Check.Equal(1, WpdDisplayPreferences.MinimumLines);
        Check.Equal(99, WpdDisplayPreferences.MaximumLines);
        Check.Equal(1, WpdDisplayPreferences.MinimumThickness);
        Check.Equal(10, WpdDisplayPreferences.MaximumThickness);

        Check.Equal(shown, shown.Clamped());
        var inside = new WpdDisplayPreferences(true, 1, 99, 10, true, WpdGridLineColor.Red);
        Check.Equal(inside, inside.Clamped());
        Check.Equal(new WpdDisplayPreferences(true, 1, 99, 1, true, WpdGridLineColor.Red),
            new WpdDisplayPreferences(true, -5, 1000, 0, true, WpdGridLineColor.Red).Clamped());
        Check.Equal(new WpdDisplayPreferences(false, 99, 1, 10, false, WpdGridLineColor.White),
            new WpdDisplayPreferences(false, int.MaxValue, int.MinValue, int.MaxValue, false, WpdGridLineColor.White).Clamped());
        Check.Equal(WpdGridLineColor.YellowGreen,
            (shown with { Color = (WpdGridLineColor)99 }).Clamped().Color);
        return Task.CompletedTask;
    }

    internal static Task PreferencesRoundTripAndAreReplacedInOneStepAsync()
    {
        using var directory = new TempFolder();
        var path = Path.Combine(directory.Path, "prefs", "display-preferences.json");
        var store = new WpdDisplayPreferencesStore(path);

        Check.Equal(WpdDisplayPreferences.Default, store.Load());
        Check.False(Directory.Exists(Path.Combine(directory.Path, "prefs")), "Loading makes nothing.");

        var first = new WpdDisplayPreferences(true, 3, 5, 2, true, WpdGridLineColor.LightBlue);
        Check.True(store.Save(first), "The first save makes the folder and the file.");
        Check.Equal(first, new WpdDisplayPreferencesStore(path).Load());
        var text = File.ReadAllText(path);
        Check.True(text.Contains("a0.operator-wpd.display-preferences.v1", StringComparison.Ordinal), "The schema name is written.");
        Check.True(text.Contains("\"lightBlue\"", StringComparison.Ordinal), "The colour is written by name.");

        // Every colour, with the edge values of each number, in both states of each switch.
        foreach (var color in AllColors)
        {
            foreach (var (lines, thickness) in new[] { (WpdDisplayPreferences.MinimumLines, WpdDisplayPreferences.MinimumThickness),
                         (WpdDisplayPreferences.MaximumLines, WpdDisplayPreferences.MaximumThickness) })
            {
                foreach (var flag in new[] { false, true })
                {
                    var each = new WpdDisplayPreferences(flag, lines, WpdDisplayPreferences.MaximumLines + WpdDisplayPreferences.MinimumLines - lines,
                        thickness, !flag, color);
                    Check.True(store.Save(each), "Each value can be saved: " + each);
                    Check.Equal(each, store.Load());
                }
            }
        }
        Check.SequenceEqual(new[] { "display-preferences.json" },
            Directory.EnumerateFiles(Path.GetDirectoryName(path)!).Select(file => Path.GetFileName(file)!).ToArray());

        // Values are brought into range when they are saved, and what is read back is the brought-in value.
        Check.True(store.Save(new WpdDisplayPreferences(true, 0, 100, 0, false, WpdGridLineColor.Black)), "Out-of-range values are clamped.");
        Check.Equal(new WpdDisplayPreferences(true, 1, 99, 1, false, WpdGridLineColor.Black), store.Load());
        Check.True(store.Save(new WpdDisplayPreferences(false, int.MinValue, int.MaxValue, 11, true, WpdGridLineColor.White)), "Extreme values are clamped.");
        Check.Equal(new WpdDisplayPreferences(false, 1, 99, 10, true, WpdGridLineColor.White), store.Load());
        Check.True(store.Save(WpdDisplayPreferences.Default with { Color = (WpdGridLineColor)42 }), "An unknown colour is written as the default colour.");
        Check.Equal(WpdDisplayPreferences.Default, store.Load());

        // A second store on the same file sees the last save, and the file is the one the first store made.
        Check.True(store.Save(first), "A later save replaces the file.");
        Check.Equal(first, new WpdDisplayPreferencesStore(path).Load());
        Check.SequenceEqual(new[] { "display-preferences.json" },
            Directory.EnumerateFiles(Path.GetDirectoryName(path)!).Select(file => Path.GetFileName(file)!).ToArray());
        return Task.CompletedTask;
    }

    internal static Task PreferencesThatAreNotExactlyRightReadAsTheDefaultAsync()
    {
        using var directory = new TempFolder();
        var path = Path.Combine(directory.Path, "display-preferences.json");
        var store = new WpdDisplayPreferencesStore(path);

        // The baseline is read as written, with values that differ from the default in every item.
        File.WriteAllText(path, Json(Baseline));
        Check.Equal(new WpdDisplayPreferences(true, 3, 5, 2, true, WpdGridLineColor.LightBlue), store.Load());

        var bad = new Dictionary<string, string>
        {
            ["empty file"] = "",
            ["broken text"] = "{",
            ["not an object"] = "[]",
            ["a number"] = "5",
            ["null"] = "null",
            ["unknown item"] = Json([.. Baseline, ("extra", "1")]),
            ["duplicate item"] = Json([.. Baseline, ("thickness", "3")]),
            ["missing schema"] = Json(Without("schemaVersion")),
            ["missing grid"] = Json(Without("gridShown")),
            ["missing horizontal"] = Json(Without("horizontalLines")),
            ["missing vertical"] = Json(Without("verticalLines")),
            ["missing thickness"] = Json(Without("thickness")),
            ["missing diagonals"] = Json(Without("diagonals")),
            ["missing color"] = Json(Without("color")),
            ["other schema version"] = Json(With("schemaVersion", "\"a0.operator-wpd.display-preferences.v2\"")),
            ["other schema name"] = Json(With("schemaVersion", "\"a0.operator-wpd.export-preferences.v1\"")),
            ["schema is a number"] = Json(With("schemaVersion", "1")),
            ["schema is null"] = Json(With("schemaVersion", "null")),
            ["grid is a number"] = Json(With("gridShown", "1")),
            ["grid is text"] = Json(With("gridShown", "\"true\"")),
            ["grid is null"] = Json(With("gridShown", "null")),
            ["diagonals is a number"] = Json(With("diagonals", "0")),
            ["diagonals is text"] = Json(With("diagonals", "\"false\"")),
            ["horizontal 0"] = Json(With("horizontalLines", "0")),
            ["horizontal 100"] = Json(With("horizontalLines", "100")),
            ["horizontal negative"] = Json(With("horizontalLines", "-1")),
            ["horizontal fraction"] = Json(With("horizontalLines", "4.5")),
            ["horizontal text"] = Json(With("horizontalLines", "\"7\"")),
            ["horizontal null"] = Json(With("horizontalLines", "null")),
            ["horizontal huge"] = Json(With("horizontalLines", "99999999999999999999")),
            ["vertical 0"] = Json(With("verticalLines", "0")),
            ["vertical 100"] = Json(With("verticalLines", "100")),
            ["vertical fraction"] = Json(With("verticalLines", "1.5")),
            ["vertical text"] = Json(With("verticalLines", "\"11\"")),
            ["vertical bool"] = Json(With("verticalLines", "true")),
            ["thickness 0"] = Json(With("thickness", "0")),
            ["thickness 11"] = Json(With("thickness", "11")),
            ["thickness negative"] = Json(With("thickness", "-2")),
            ["thickness fraction"] = Json(With("thickness", "2.5")),
            ["thickness text"] = Json(With("thickness", "\"2\"")),
            ["unknown color"] = Json(With("color", "\"pink\"")),
            ["colour in another case"] = Json(With("color", "\"LightBlue\"")),
            ["empty color"] = Json(With("color", "\"\"")),
            ["color is a number"] = Json(With("color", "1")),
            ["color is null"] = Json(With("color", "null")),
            ["trailing comma"] = Json(Baseline).Replace("\n}", ",\n}", StringComparison.Ordinal),
            ["comment"] = "// note\n" + Json(Baseline),
            ["text after the object"] = Json(Baseline) + " {}",
            ["too large"] = Json(Baseline) + new string(' ', WpdDisplayPreferencesStore.MaximumBytes + 1)
        };
        foreach (var (what, content) in bad)
        {
            File.WriteAllText(path, content, new UTF8Encoding(false));
            Check.True(store.Load() == WpdDisplayPreferences.Default, "Reads as the default: " + what);
        }

        // The size limit is a limit on the file: a file just inside it that is exactly right is still read.
        File.WriteAllText(path, Json(Baseline) + new string(' ', WpdDisplayPreferencesStore.MaximumBytes - Json(Baseline).Length));
        Check.Equal(new WpdDisplayPreferences(true, 3, 5, 2, true, WpdGridLineColor.LightBlue), store.Load());

        // Every colour name the writer produces is read back, and a value on each edge is accepted.
        foreach (var (name, color) in new[] { ("white", WpdGridLineColor.White), ("black", WpdGridLineColor.Black), ("red", WpdGridLineColor.Red),
                     ("lightBlue", WpdGridLineColor.LightBlue), ("yellowGreen", WpdGridLineColor.YellowGreen) })
        {
            File.WriteAllText(path, Json(With("color", "\"" + name + "\"")));
            Check.Equal(color, store.Load().Color);
        }
        File.WriteAllText(path, Json(With("horizontalLines", "1", With("verticalLines", "99", With("thickness", "10")))));
        Check.Equal(new WpdDisplayPreferences(true, 1, 99, 10, true, WpdGridLineColor.LightBlue), store.Load());

        // A path that is not an absolute fixed local path reads as the default and cannot be saved to.
        var relative = new WpdDisplayPreferencesStore("display-preferences.json");
        Check.Equal(WpdDisplayPreferences.Default, relative.Load());
        Check.False(relative.Save(WpdDisplayPreferences.Default), "A relative path is not written.");
        Check.False(new WpdDisplayPreferencesStore(null!).Save(WpdDisplayPreferences.Default), "No path is not written.");
        Check.Equal(WpdDisplayPreferences.Default, new WpdDisplayPreferencesStore(null!).Load());
        Check.Equal(WpdDisplayPreferences.Default, new WpdDisplayPreferencesStore(@"\\server\share\x.json").Load());
        Check.False(new WpdDisplayPreferencesStore(@"\\server\share\x.json").Save(WpdDisplayPreferences.Default), "A network path is not written.");

        // A directory where the file should be reads as the default, and so does a file under a plain file.
        Directory.CreateDirectory(Path.Combine(directory.Path, "as-directory.json"));
        Check.Equal(WpdDisplayPreferences.Default, new WpdDisplayPreferencesStore(Path.Combine(directory.Path, "as-directory.json")).Load());
        var blocker = Path.Combine(directory.Path, "blocker");
        File.WriteAllBytes(blocker, [1]);
        Check.Equal(WpdDisplayPreferences.Default, new WpdDisplayPreferencesStore(Path.Combine(blocker, "x.json")).Load());
        return Task.CompletedTask;
    }

    internal static Task PreferencesThatCannotBeWrittenAreReportedAndNothingThrowsAsync()
    {
        using var directory = new TempFolder();
        var path = Path.Combine(directory.Path, "p", "display-preferences.json");
        var store = new WpdDisplayPreferencesStore(path);
        var first = new WpdDisplayPreferences(true, 4, 6, 3, false, WpdGridLineColor.Red);
        Check.True(store.Save(first), "The first save works.");
        var before = File.ReadAllBytes(path);

        // A file under a plain file cannot be made.
        var blocker = Path.Combine(directory.Path, "blocker");
        File.WriteAllBytes(blocker, [1]);
        Check.False(new WpdDisplayPreferencesStore(Path.Combine(blocker, "x.json")).Save(first), "A file in the way stops the save.");
        Check.SequenceEqual(new byte[] { 1 }, File.ReadAllBytes(blocker));

        // The target is a folder, so the replacement fails, the staging file is removed and nothing else is touched.
        var asFolder = Path.Combine(directory.Path, "q", "display-preferences.json");
        Directory.CreateDirectory(asFolder);
        Check.False(new WpdDisplayPreferencesStore(asFolder).Save(first), "A folder in the place of the file stops the save.");
        Check.False(Directory.EnumerateFileSystemEntries(Path.Combine(directory.Path, "q"), "*.partial").Any(), "The staging file is removed.");
        Check.True(Directory.Exists(asFolder), "The folder in the way is left as it was.");

        // A null value is a refusal, not an exception.
        Check.False(store.Save(null!), "No preferences are not written.");

        // The earlier file is the one that is read after all of these.
        Check.SequenceEqual(before, File.ReadAllBytes(path));
        Check.Equal(first, store.Load());
        Check.SequenceEqual(new[] { "display-preferences.json" },
            Directory.EnumerateFiles(Path.GetDirectoryName(path)!).Select(file => Path.GetFileName(file)!).ToArray());

        // A file that is not exactly right is replaced by the next save, not repaired in place.
        File.WriteAllText(path, "{");
        Check.Equal(WpdDisplayPreferences.Default, store.Load());
        Check.True(store.Save(first), "A bad file is replaced.");
        Check.Equal(first, store.Load());
        return Task.CompletedTask;
    }

    internal static Task PreferencesKnownFolderIsTheSettingsFolderOfTheExportPreferencesAsync()
    {
        var field = typeof(WpdDisplayPreferencesStore).GetField("_path", BindingFlags.Instance | BindingFlags.NonPublic)!;
        var known = (string)field.GetValue(WpdDisplayPreferencesStore.ForKnownFolder())!;
        var tail = Path.Combine("A0CameraStitcher", "operator-wpd-preferences", "display-preferences.json");
        Check.True(known.EndsWith(Path.DirectorySeparatorChar + tail, StringComparison.Ordinal), "The known folder is the agreed place.");
        Check.False(known.Contains(Path.DirectorySeparatorChar + "operator-wpd" + Path.DirectorySeparatorChar, StringComparison.Ordinal),
            "It is not inside the Camera Agent's evidence root.");
        Check.False(known.Contains("operator-wpd-review", StringComparison.Ordinal), "It is not inside the review records.");

        // Same folder as the export preferences, so the folder an export refuses to write into covers this file too.
        var exportField = typeof(WpdExportPreferencesStore).GetField("_path", BindingFlags.Instance | BindingFlags.NonPublic)!;
        var exportKnown = (string)exportField.GetValue(WpdExportPreferencesStore.ForKnownFolder())!;
        Check.Equal(Path.GetDirectoryName(exportKnown), Path.GetDirectoryName(known));
        Check.Equal(WpdExportPreferencesStore.FolderName, Path.GetFileName(Path.GetDirectoryName(known)));
        Check.True(known != exportKnown, "The two files are different files.");
        return Task.CompletedTask;
    }

    private static readonly (string Name, string Raw)[] Baseline =
    [
        ("schemaVersion", "\"a0.operator-wpd.display-preferences.v1\""),
        ("gridShown", "true"),
        ("horizontalLines", "3"),
        ("verticalLines", "5"),
        ("thickness", "2"),
        ("diagonals", "true"),
        ("color", "\"lightBlue\"")
    ];

    private static (string Name, string Raw)[] With(string name, string raw) =>
        [.. Baseline.Select(item => item.Name == name ? (item.Name, raw) : item)];

    private static (string Name, string Raw)[] With(string name, string raw, (string Name, string Raw)[] items) =>
        [.. items.Select(item => item.Name == name ? (item.Name, raw) : item)];

    private static (string Name, string Raw)[] Without(string name) =>
        [.. Baseline.Where(item => item.Name != name)];

    // The file as the writer lays it out: one name per line, so the text can be cut at a line.
    private static string Json((string Name, string Raw)[] items) =>
        "{\n" + string.Join(",\n", items.Select(item => $"  \"{item.Name}\": {item.Raw}")) + "\n}";

    private sealed class TempFolder : IDisposable
    {
        private readonly DirectoryInfo _directory = Directory.CreateTempSubdirectory("a0-wpd-display-prefs-");
        public string Path => _directory.FullName;
        public void Dispose() => _directory.Delete(recursive: true);
    }
}
