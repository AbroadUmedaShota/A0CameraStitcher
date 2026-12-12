using System.Text.Json;
using A0CameraStitcher.M3.Foundation.Storage;

namespace A0CameraStitcher.M3.Foundation;

// What the operator app remembers for one-press export: the chosen folder and the naming rule.
// Folder is null until a person has chosen one; the app never picks a place to write on its own.
internal sealed record WpdExportPreferences(string? Folder, WpdExportNamingRule Rule)
{
    internal static WpdExportPreferences Default { get; } = new(null, WpdExportNamingRule.Default);
}

// A small file under the application's own known folder, beside (never inside) the Camera Agent's evidence root and
// the review records. Reading never throws and never guesses: anything not exactly right reads as the default.
internal sealed class WpdExportPreferencesStore
{
    internal const string SchemaVersion = "a0.operator-wpd.export-preferences.v1";
    internal const int MaximumBytes = 16 * 1024;

    /// <summary>The folder under the app's folder that holds the preferences file; an export is never written into it (#456).</summary>
    internal const string FolderName = "operator-wpd-preferences";
    private static readonly string[] Names =
        ["schemaVersion", "folder", "prefix", "suffix", "core", "digits", "nextNumber"];

    private readonly string _path;

    internal static WpdExportPreferencesStore ForKnownFolder() => new(Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
        "A0CameraStitcher", FolderName, "export-preferences.json"));

    // The path is checked when it is used, so building the store never throws.
    internal WpdExportPreferencesStore(string path) => _path = path ?? string.Empty;

    internal WpdExportPreferences Load()
    {
        try
        {
            if (!TryResolve(out var path)) return WpdExportPreferences.Default;
            WpdPairReviewFiles.CheckDirectoryChain(Path.GetDirectoryName(path)!);
            CheckRegularFile(path);
            using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, 4096,
                FileOptions.SequentialScan);
            // The size is taken from the handle that is read, not from a separate query that a swap could outrun.
            CheckRegularFile(path);
            if (stream.Length is <= 0 or > MaximumBytes) return WpdExportPreferences.Default;
            var bytes = new byte[(int)stream.Length];
            stream.ReadExactly(bytes);
            return Parse(bytes) ?? WpdExportPreferences.Default;
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            return WpdExportPreferences.Default;
        }
    }

    // Replaces the file in one step. False when it could not be written; the old file is then left as it was.
    internal bool Save(WpdExportPreferences preferences)
    {
        string? partial = null;
        try
        {
            ArgumentNullException.ThrowIfNull(preferences);
            if (!TryResolve(out var path)) return false;
            var bytes = Serialize(preferences);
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

    private static byte[] Serialize(WpdExportPreferences preferences)
    {
        var rule = (preferences.Rule ?? WpdExportNamingRule.Default).Normalized();
        using var buffer = new MemoryStream();
        using (var writer = new Utf8JsonWriter(buffer, new JsonWriterOptions { Indented = true }))
        {
            writer.WriteStartObject();
            writer.WriteString("schemaVersion", SchemaVersion);
            var folder = AbsoluteOrNull(preferences.Folder);
            if (folder is null) writer.WriteNull("folder");
            else writer.WriteString("folder", folder);
            writer.WriteString("prefix", rule.Prefix);
            writer.WriteString("suffix", rule.Suffix);
            writer.WriteString("core", rule.Core switch
            {
                WpdExportNameCore.Date => "date",
                WpdExportNameCore.DateTime => "dateTime",
                _ => "sequence"
            });
            writer.WriteNumber("digits", rule.Digits);
            writer.WriteNumber("nextNumber", rule.NextNumber);
            writer.WriteEndObject();
        }
        return buffer.ToArray();
    }

    // Null when the file is not exactly the v1 shape: one object, each of the seven names once, nothing else.
    private static WpdExportPreferences? Parse(byte[] bytes)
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

        if (root.GetProperty("schemaVersion").ValueKind != JsonValueKind.String ||
            root.GetProperty("schemaVersion").GetString() != SchemaVersion)
            return null;

        var folderElement = root.GetProperty("folder");
        string? folder;
        switch (folderElement.ValueKind)
        {
            case JsonValueKind.Null: folder = null; break;
            case JsonValueKind.String: folder = AbsoluteOrNull(folderElement.GetString()); break;
            default: return null;
        }

        var prefix = root.GetProperty("prefix");
        var suffix = root.GetProperty("suffix");
        var core = root.GetProperty("core");
        var digits = root.GetProperty("digits");
        var nextNumber = root.GetProperty("nextNumber");
        if (prefix.ValueKind != JsonValueKind.String || suffix.ValueKind != JsonValueKind.String ||
            core.ValueKind != JsonValueKind.String || digits.ValueKind != JsonValueKind.Number ||
            nextNumber.ValueKind != JsonValueKind.Number ||
            !digits.TryGetInt32(out var digitCount) || !nextNumber.TryGetInt32(out var next) ||
            digitCount is < WpdExportNamingRule.MinimumDigits or > WpdExportNamingRule.MaximumDigits ||
            next is < 1 or > WpdExportNamingRule.MaximumNumber)
            return null;

        WpdExportNameCore? kind = core.GetString() switch
        {
            "sequence" => WpdExportNameCore.Sequence,
            "date" => WpdExportNameCore.Date,
            "dateTime" => WpdExportNameCore.DateTime,
            _ => null
        };
        if (kind is not { } value) return null;

        return new WpdExportPreferences(folder,
            new WpdExportNamingRule(prefix.GetString()!, suffix.GetString()!, value, digitCount, next).Normalized());
    }

    // A remembered folder is only used when it is an absolute path with no control character (below U+0020: a line break, a tab and the
    // like); anything else reads as "not chosen yet". Windows allows none of these in a folder name, so no folder that exists is left out.
    private static string? AbsoluteOrNull(string? folder)
    {
        if (string.IsNullOrWhiteSpace(folder)) return null;
        foreach (var character in folder)
        {
            if (character < ' ') return null;
        }
        try
        {
            return Path.IsPathFullyQualified(folder) ? Path.GetFullPath(folder) : null;
        }
        catch (Exception exception) when (exception is ArgumentException or NotSupportedException or PathTooLongException)
        {
            return null;
        }
    }
}
