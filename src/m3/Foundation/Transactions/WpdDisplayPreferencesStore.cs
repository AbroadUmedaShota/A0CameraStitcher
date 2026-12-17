using System.Text.Json;
using A0CameraStitcher.M3.Foundation.Storage;

namespace A0CameraStitcher.M3.Foundation;

// The colour of the lines of the grid drawn over the live pictures.
internal enum WpdGridLineColor { White, Black, Red, LightBlue, YellowGreen }

// What the operator app remembers about the grid drawn over the live pictures: whether it is shown, how many lines
// it has in each direction, how thick they are, whether the two diagonals are drawn, and their colour.
// The grid is a display aid only; none of these values reaches a camera, a composite or a record.
internal sealed record WpdDisplayPreferences(
    bool GridShown, int HorizontalLines, int VerticalLines, int Thickness, bool Diagonals, WpdGridLineColor Color)
{
    internal const int MinimumLines = 1;
    internal const int MaximumLines = 99;
    internal const int MinimumThickness = 1;
    internal const int MaximumThickness = 10;

    internal static WpdDisplayPreferences Default { get; } = new(false, 7, 11, 1, false, WpdGridLineColor.YellowGreen);

    // The same preferences with every number brought into range and an unknown colour replaced by the default colour.
    internal WpdDisplayPreferences Clamped() => this with
    {
        HorizontalLines = Math.Clamp(HorizontalLines, MinimumLines, MaximumLines),
        VerticalLines = Math.Clamp(VerticalLines, MinimumLines, MaximumLines),
        Thickness = Math.Clamp(Thickness, MinimumThickness, MaximumThickness),
        Color = Enum.IsDefined(Color) ? Color : Default.Color
    };
}

// A small file in the same folder as the export preferences, under the application's own known folder, beside (never
// inside) the Camera Agent's evidence root and the review records. Reading never throws and never guesses: anything
// not exactly right reads as the default.
internal sealed class WpdDisplayPreferencesStore
{
    internal const string SchemaVersion = "a0.operator-wpd.display-preferences.v1";
    internal const int MaximumBytes = 4 * 1024;
    internal const string FileName = "display-preferences.json";

    private static readonly string[] Names =
        ["schemaVersion", "gridShown", "horizontalLines", "verticalLines", "thickness", "diagonals", "color"];

    private readonly string _path;

    internal static WpdDisplayPreferencesStore ForKnownFolder() => new(Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
        "A0CameraStitcher", WpdExportPreferencesStore.FolderName, FileName));

    // The path is checked when it is used, so building the store never throws.
    internal WpdDisplayPreferencesStore(string path) => _path = path ?? string.Empty;

    internal WpdDisplayPreferences Load()
    {
        try
        {
            if (!TryResolve(out var path)) return WpdDisplayPreferences.Default;
            WpdPairReviewFiles.CheckDirectoryChain(Path.GetDirectoryName(path)!);
            CheckRegularFile(path);
            using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, 4096,
                FileOptions.SequentialScan);
            // The size is taken from the handle that is read, not from a separate query that a swap could outrun.
            CheckRegularFile(path);
            if (stream.Length is <= 0 or > MaximumBytes) return WpdDisplayPreferences.Default;
            var bytes = new byte[(int)stream.Length];
            stream.ReadExactly(bytes);
            return Parse(bytes) ?? WpdDisplayPreferences.Default;
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            return WpdDisplayPreferences.Default;
        }
    }

    // Replaces the file in one step. False when it could not be written; the old file is then left as it was.
    internal bool Save(WpdDisplayPreferences preferences)
    {
        string? partial = null;
        try
        {
            ArgumentNullException.ThrowIfNull(preferences);
            if (!TryResolve(out var path)) return false;
            var bytes = Serialize(preferences.Clamped());
            if (bytes.Length > MaximumBytes) return false;

            var directory = Path.GetDirectoryName(path)!;
            EnsureExistingChainIsNotReparse(directory);
            Directory.CreateDirectory(directory);
            WpdPairReviewFiles.CheckDirectoryChain(directory);

            partial = $"{path}.{Guid.NewGuid():N}.partial";
            using (var stream = new FileStream(partial, FileMode.CreateNew, FileAccess.Write, FileShare.None, 4096,
                       FileOptions.WriteThrough))
            {
                stream.Write(bytes);
                stream.Flush(flushToDisk: true);
            }
            WindowsDurableFilePublisher.Publish(partial, path, replaceExisting: true);
            partial = null;
            return true;
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            if (partial is not null)
            {
                try { File.Delete(partial); }
                catch (Exception cleanup) when (cleanup is IOException or UnauthorizedAccessException) { }
            }
            return false;
        }
    }

    private bool TryResolve(out string path)
    {
        try
        {
            path = WpdPairReviewFiles.FixedLocalPath(_path);
            return true;
        }
        catch (Exception exception) when (exception is InvalidDataException or ArgumentException or
            NotSupportedException or IOException)
        {
            path = string.Empty;
            return false;
        }
    }

    private static void CheckRegularFile(string path)
    {
        if ((File.GetAttributes(path) & (FileAttributes.ReparsePoint | FileAttributes.Directory | FileAttributes.Device)) != 0)
            throw new IOException("The preferences file is not a regular file.");
    }

    // Like the strict chain check, but a folder that does not exist yet is allowed: the existing part is what matters.
    private static void EnsureExistingChainIsNotReparse(string directory)
    {
        var directories = new Stack<string>();
        for (DirectoryInfo? current = new(directory); current is not null; current = current.Parent)
            directories.Push(current.FullName);
        foreach (var entry in directories)
        {
            FileAttributes attributes;
            try { attributes = File.GetAttributes(entry); }
            catch (Exception exception) when (exception is FileNotFoundException or DirectoryNotFoundException) { continue; }
            if ((attributes & FileAttributes.ReparsePoint) != 0)
                throw new IOException("The preferences folder cannot use reparse points.");
        }
    }

    private static byte[] Serialize(WpdDisplayPreferences preferences)
    {
        using var buffer = new MemoryStream();
        using (var writer = new Utf8JsonWriter(buffer, new JsonWriterOptions { Indented = true }))
        {
            writer.WriteStartObject();
            writer.WriteString("schemaVersion", SchemaVersion);
            writer.WriteBoolean("gridShown", preferences.GridShown);
            writer.WriteNumber("horizontalLines", preferences.HorizontalLines);
            writer.WriteNumber("verticalLines", preferences.VerticalLines);
            writer.WriteNumber("thickness", preferences.Thickness);
            writer.WriteBoolean("diagonals", preferences.Diagonals);
            writer.WriteString("color", preferences.Color switch
            {
                WpdGridLineColor.White => "white",
                WpdGridLineColor.Black => "black",
                WpdGridLineColor.Red => "red",
                WpdGridLineColor.LightBlue => "lightBlue",
                _ => "yellowGreen"
            });
            writer.WriteEndObject();
        }
        return buffer.ToArray();
    }

    // Null when the file is not exactly the v1 shape: one object, each of the seven names once, nothing else.
    private static WpdDisplayPreferences? Parse(byte[] bytes)
    {
        using var document = JsonDocument.Parse(bytes,
            new JsonDocumentOptions { AllowTrailingCommas = false, CommentHandling = JsonCommentHandling.Disallow });
        var root = document.RootElement;
        if (root.ValueKind != JsonValueKind.Object) return null;

        var seen = new HashSet<string>(StringComparer.Ordinal);
        foreach (var property in root.EnumerateObject())
        {
            if (!seen.Add(property.Name) || Array.IndexOf(Names, property.Name) < 0) return null;
        }
        if (seen.Count != Names.Length) return null;

        var schema = root.GetProperty("schemaVersion");
        if (schema.ValueKind != JsonValueKind.String || schema.GetString() != SchemaVersion) return null;

        if (!TryBoolean(root.GetProperty("gridShown"), out var gridShown) ||
            !TryBoolean(root.GetProperty("diagonals"), out var diagonals) ||
            !TryInteger(root.GetProperty("horizontalLines"), WpdDisplayPreferences.MinimumLines,
                WpdDisplayPreferences.MaximumLines, out var horizontal) ||
            !TryInteger(root.GetProperty("verticalLines"), WpdDisplayPreferences.MinimumLines,
                WpdDisplayPreferences.MaximumLines, out var vertical) ||
            !TryInteger(root.GetProperty("thickness"), WpdDisplayPreferences.MinimumThickness,
                WpdDisplayPreferences.MaximumThickness, out var thickness))
            return null;

        var colorElement = root.GetProperty("color");
        if (colorElement.ValueKind != JsonValueKind.String) return null;
        WpdGridLineColor? color = colorElement.GetString() switch
        {
            "white" => WpdGridLineColor.White,
            "black" => WpdGridLineColor.Black,
            "red" => WpdGridLineColor.Red,
            "lightBlue" => WpdGridLineColor.LightBlue,
            "yellowGreen" => WpdGridLineColor.YellowGreen,
            _ => null
        };
        if (color is not { } value) return null;

        return new WpdDisplayPreferences(gridShown, horizontal, vertical, thickness, diagonals, value);
    }

    private static bool TryBoolean(JsonElement element, out bool value)
    {
        value = element.ValueKind == JsonValueKind.True;
        return element.ValueKind is JsonValueKind.True or JsonValueKind.False;
    }

    private static bool TryInteger(JsonElement element, int minimum, int maximum, out int value)
    {
        value = 0;
        return element.ValueKind == JsonValueKind.Number && element.TryGetInt32(out value) &&
            value >= minimum && value <= maximum;
    }
}
