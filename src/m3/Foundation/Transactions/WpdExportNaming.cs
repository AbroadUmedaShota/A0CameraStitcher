using System.Globalization;

namespace A0CameraStitcher.M3.Foundation;

// How the operator app names the JPEG it writes into the chosen folder. Pure functions: nothing here touches a file.
internal enum WpdExportNameCore { Sequence, Date, DateTime }

internal sealed record WpdExportNamingRule(string Prefix, string Suffix, WpdExportNameCore Core, int Digits, int NextNumber)
{
    internal const int MinimumDigits = 2;
    internal const int MaximumDigits = 6;
    internal const int MaximumNumber = 999_999_999;

    internal static WpdExportNamingRule Default { get; } = new("A0_", string.Empty, WpdExportNameCore.Sequence, 4, 1);

    // A copy with the digit count and the next number inside their ranges and no null text.
    internal WpdExportNamingRule Normalized() => new(
        Prefix ?? string.Empty,
        Suffix ?? string.Empty,
        Enum.IsDefined(Core) ? Core : WpdExportNameCore.Sequence,
        Math.Clamp(Digits, MinimumDigits, MaximumDigits),
        Math.Clamp(NextNumber, 1, MaximumNumber));
}

internal enum WpdExportNameProblem { None, InvalidCharacter, ReservedName, TooLong }

// FileName is always the name as built; a problem never changes a character.
internal readonly record struct WpdExportName(string FileName, WpdExportNameProblem Problem);

internal static class WpdExportNaming
{
    internal const string Extension = ".jpg";
    internal const int MaximumFileNameLength = 255;
    internal const int MaximumPathLength = 259;

    // The preview and the real save both use this one function, so what is shown is what is written.
    internal static WpdExportName NameOf(WpdExportNamingRule rule, DateTime localNow)
    {
        ArgumentNullException.ThrowIfNull(rule);
        var normalized = rule.Normalized();
        var core = normalized.Core switch
        {
            WpdExportNameCore.Date => localNow.ToString("yyyyMMdd", CultureInfo.InvariantCulture),
            WpdExportNameCore.DateTime => localNow.ToString("yyyyMMdd-HHmmss", CultureInfo.InvariantCulture),
            // "D" pads with zeros up to Digits and grows past it when the number is longer.
            _ => normalized.NextNumber.ToString("D" + normalized.Digits.ToString(CultureInfo.InvariantCulture),
                CultureInfo.InvariantCulture)
        };
        var fileName = normalized.Prefix + core + normalized.Suffix + Extension;
        return new WpdExportName(fileName, ProblemOfFileName(fileName));
    }

    // The rule to use after a file was written: a sequence moves on by one and stops at the maximum.
    internal static WpdExportNamingRule AfterExport(WpdExportNamingRule rule)
    {
        ArgumentNullException.ThrowIfNull(rule);
        var normalized = rule.Normalized();
        return normalized.Core == WpdExportNameCore.Sequence
            ? normalized with { NextNumber = Math.Min(normalized.NextNumber + 1, WpdExportNamingRule.MaximumNumber) }
            : rule;
    }

    // True when the folder and the name together pass the classic Windows limit of 259 characters.
    internal static bool PathTooLong(string folder, string fileName)
    {
        folder ??= string.Empty;
        fileName ??= string.Empty;
        var separator = folder.Length == 0 || Path.EndsInDirectorySeparator(folder) ? 0 : 1;
        return folder.Length + separator + fileName.Length > MaximumPathLength;
    }

    // Checks a whole file name, in this order: characters, then names Windows would change or reserve, then length.
    internal static WpdExportNameProblem ProblemOfFileName(string fileName)
    {
        ArgumentNullException.ThrowIfNull(fileName);
        foreach (var character in fileName)
        {
            if (character < ' ' || character == '\u007f' || @"\/:*?""<>|".Contains(character))
                return WpdExportNameProblem.InvalidCharacter;
        }
        if (IsReserved(fileName)) return WpdExportNameProblem.ReservedName;
        return fileName.Length > MaximumFileNameLength ? WpdExportNameProblem.TooLong : WpdExportNameProblem.None;
    }

    private static bool IsReserved(string fileName)
    {
        // Windows drops a leading or trailing space and trailing dots, so the file would get another name.
        if (fileName.Length == 0 || fileName[0] == ' ') return true;
        var extension = Path.GetExtension(fileName);
        var stem = fileName[..^extension.Length];
        if (stem.Length == 0 || stem[^1] is '.' or ' ') return true;

        var dot = fileName.IndexOf('.');
        var head = (dot < 0 ? fileName : fileName[..dot]).TrimEnd(' ');
        foreach (var reserved in new[] { "CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$" })
        {
            if (head.Equals(reserved, StringComparison.OrdinalIgnoreCase)) return true;
        }
        return head.Length == 4 &&
            (head.StartsWith("COM", StringComparison.OrdinalIgnoreCase) ||
             head.StartsWith("LPT", StringComparison.OrdinalIgnoreCase)) &&
            head[3] is >= '0' and <= '9' or '¹' or '²' or '³';
    }
}
