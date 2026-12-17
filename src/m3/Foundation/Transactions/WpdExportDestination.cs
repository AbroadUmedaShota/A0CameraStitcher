using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;

namespace A0CameraStitcher.M3.Foundation;

/// <summary>
/// The time limits of the export to a chosen folder (#458). Both are assumptions, to be changed after they are seen on the operator PC,
/// and they are kept here only.
/// </summary>
internal static class WpdExportTimeouts
{
    /// <summary>One look at the folder, or at a name in it, made when the folder or the name changes.</summary>
    internal static readonly TimeSpan Preview = TimeSpan.FromSeconds(5);

    /// <summary>The write of one file, from the first touch of the folder to the rename that publishes it.</summary>
    internal static readonly TimeSpan Write = TimeSpan.FromSeconds(300);

    /// <summary>
    /// How long the screen waits for a look before it goes on without the answer. A folder on a fixed drive answers well inside it, so the
    /// screen shows the answer at once; a folder that does not answer holds the screen no longer than this, and its answer is shown when it
    /// comes, within <see cref="Preview"/>.
    /// </summary>
    internal static readonly TimeSpan ScreenWait = TimeSpan.FromMilliseconds(250);
}

/// <summary>The two forms of a folder an export may be written into: a drive (<c>X:\…</c>) and a network share (<c>\\server\share\…</c>).</summary>
internal enum WpdExportPathForm { Drive, Share }

/// <summary>The kind of volume an export folder is on. Unsupported is a kind that is not written to (a CD, a RAM disk, an unknown kind).</summary>
internal enum WpdExportVolumeKind { Fixed, Removable, Network, Unsupported, Missing }

/// <summary>What the screen warns about for an export folder. None of these stops the export.</summary>
[Flags]
internal enum WpdExportWarnings
{
    None = 0,
    Removable = 1,
    Network = 2,
    // A folder whose contents a program keeps in step with a place outside the PC (a reparse point that does not stand for another name).
    Synced = 4,
}

/// <summary>A folder in one of the two accepted forms, exactly as it was given. Host is the server of a share; null for a drive.</summary>
internal sealed record WpdExportFolderPath(string FullPath, WpdExportPathForm Form, string? Host)
{
    internal string Root => Path.GetPathRoot(FullPath)!;
}

/// <summary>One look at an export folder: the failure when it cannot be written into (null when it can), and the warnings when it can.</summary>
internal sealed record WpdExportFolderCheck(WpdExportFailure? Failure, WpdExportWarnings Warnings = WpdExportWarnings.None);

/// <summary>
/// The rules for the folder of an export (#458), used only by the export: the evidence, the records, the settings and the calibration
/// pictures keep <see cref="WpdPairReviewFiles.FixedLocalPath"/>. A folder is taken in two forms only, <c>X:\…</c> and
/// <c>\\server\share\…</c>, written exactly as Windows writes it back. A removable drive and a network share are taken with a warning.
/// </summary>
internal static class WpdExportDestination
{
    /// <summary>
    /// The folder in one of the two accepted forms, or null for anything else: a relative or drive-relative path, <c>\\?\</c> and
    /// <c>\\.\</c>, a path with a colon after the drive (an alternate data stream), a path that Windows would write differently, and the
    /// shares of the Windows Subsystem for Linux.
    /// </summary>
    internal static WpdExportFolderPath? Parse(string? folder)
    {
        if (string.IsNullOrWhiteSpace(folder) || folder.Length < 3)
            return null;
        try
        {
            if (!Path.IsPathFullyQualified(folder) || !string.Equals(Path.GetFullPath(folder), folder, StringComparison.Ordinal))
                return null;
        }
        catch (Exception exception) when (exception is ArgumentException or NotSupportedException or PathTooLongException)
        {
            return null;
        }

        if (char.IsAsciiLetter(folder[0]) && folder[1] == ':' && folder[2] == Path.DirectorySeparatorChar)
            return folder.AsSpan(2).Contains(':') ? null : new WpdExportFolderPath(folder, WpdExportPathForm.Drive, null);

        if (folder[0] != Path.DirectorySeparatorChar || folder[1] != Path.DirectorySeparatorChar ||
            folder[2] is '?' or '.' || folder.AsSpan(2).Contains(':'))
            return null;
        var parts = folder[2..].Split(Path.DirectorySeparatorChar);
        if (parts.Length < 2 || parts[0].Length == 0 || parts[1].Length == 0)
            return null;
        var host = parts[0];
        if (host.Equals("wsl$", StringComparison.OrdinalIgnoreCase) || host.Equals("wsl.localhost", StringComparison.OrdinalIgnoreCase))
            return null;
        return new WpdExportFolderPath(folder, WpdExportPathForm.Share, host);
    }

    /// <summary>The server of a share written as <c>\\server\share…</c>, or null.</summary>
    internal static string? HostOf(string? share) =>
        share is { Length: > 2 } && share[0] == Path.DirectorySeparatorChar && share[1] == Path.DirectorySeparatorChar &&
        share[2..].Split(Path.DirectorySeparatorChar)[0] is { Length: > 0 } host
            ? host
            : null;

    /// <summary>
    /// The kind of volume the folder is on, as Windows reports it. A share is always a network folder; a drive is asked about. This is the
    /// default of <see cref="WpdPairReviewService.VolumeKindOf"/>; tests give another to try a removable drive or a share without one.
    /// </summary>
    internal static WpdExportVolumeKind KindOf(WpdExportFolderPath path)
    {
        ArgumentNullException.ThrowIfNull(path);
        if (path.Form == WpdExportPathForm.Share)
            return WpdExportVolumeKind.Network;
        try
        {
            return new DriveInfo(path.Root).DriveType switch
            {
                DriveType.Fixed => WpdExportVolumeKind.Fixed,
                DriveType.Removable => WpdExportVolumeKind.Removable,
                DriveType.Network => WpdExportVolumeKind.Network,
                DriveType.NoRootDirectory => WpdExportVolumeKind.Missing,
                _ => WpdExportVolumeKind.Unsupported,
            };
        }
        catch (Exception exception) when (exception is ArgumentException or IOException or UnauthorizedAccessException)
        {
            return WpdExportVolumeKind.Missing;
        }
    }

    /// <summary>
    /// True when the server of a share is this PC: localhost, a loopback address (127.x, ::1), an address of this PC, or this PC's name.
    /// A share of this PC could reach the app's own folders by another name, so it is not written to; the same folder can be chosen from
    /// its drive.
    /// </summary>
    internal static bool IsThisComputer(string host)
    {
        ArgumentNullException.ThrowIfNull(host);
        var name = host.TrimEnd('.');
        if (name.Length == 0)
            return true;
        if (name.Equals("localhost", StringComparison.OrdinalIgnoreCase) ||
            name.EndsWith(".localhost", StringComparison.OrdinalIgnoreCase))
            return true;

        const string Ipv6Literal = ".ipv6-literal.net";
        var literal = name.EndsWith(Ipv6Literal, StringComparison.OrdinalIgnoreCase)
            ? name[..^Ipv6Literal.Length].Replace('-', ':').Replace('s', '%')
            : name;
        if (IPAddress.TryParse(literal, out var address))
            return IPAddress.IsLoopback(address) || address.Equals(IPAddress.Any) || address.Equals(IPAddress.IPv6Any) ||
                OwnAddresses().Any(own => own.Equals(address));

        return OwnNames().Any(own => name.Equals(own, StringComparison.OrdinalIgnoreCase));
    }

    private static IEnumerable<string> OwnNames()
    {
        var names = new List<string> { Environment.MachineName };
        try
        {
            names.Add(Dns.GetHostName());
            var properties = IPGlobalProperties.GetIPGlobalProperties();
            names.Add(properties.HostName);
            if (properties.DomainName.Length > 0)
                names.Add(properties.HostName + "." + properties.DomainName);
        }
        catch (Exception exception) when (exception is SocketException or NetworkInformationException or PlatformNotSupportedException)
        {
            // The names that could be read are still compared.
        }
        return names.Where(name => name.Length > 0);
    }

    private static IEnumerable<IPAddress> OwnAddresses()
    {
        try
        {
            return NetworkInterface.GetAllNetworkInterfaces()
                .SelectMany(network => network.GetIPProperties().UnicastAddresses)
                .Select(unicast => unicast.Address)
                .ToArray();
        }
        catch (Exception exception) when (exception is NetworkInformationException or PlatformNotSupportedException)
        {
            return [];
        }
    }
}

/// <summary>
/// Looks at an export folder on a thread of its own, so that a folder that does not answer (a share that went away, a drive whose
/// network is cut) never holds the window. One look is one thread; a look that does not answer within its limit is given up on, and its
/// answer is not waited for.
/// </summary>
internal static class WpdExportLooks
{
    /// <summary>Starts a look on a thread of its own. The look must not throw: what it cannot find out is a value of its answer.</summary>
    internal static Task<T> Start<T>(Func<T> look) =>
        Task.Factory.StartNew(look, CancellationToken.None, TaskCreationOptions.LongRunning, TaskScheduler.Default);

    /// <summary>The answer of a look, or <paramref name="late"/> when it does not answer within <paramref name="limit"/>.</summary>
    internal static async Task<T> AnswerWithinAsync<T>(Func<T> look, TimeSpan limit, T late)
    {
        var task = Start(look);
        var finished = await Task.WhenAny(task, Task.Delay(limit)).ConfigureAwait(false);
        return finished == task ? await task.ConfigureAwait(false) : late;
    }
}
