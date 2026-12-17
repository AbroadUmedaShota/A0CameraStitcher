using System.ComponentModel;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;

namespace A0CameraStitcher.M3.Foundation.Storage;

// The folder side of a write into a folder a person chose (#458): a removable drive or a network share as well as a fixed drive. It is a
// part of the same class so that it shares the class's Windows calls; none of the members in the other part change, so the evidence, the
// records, the settings and the calibration pictures keep their own checks. Nothing here puts a path, a server name or a folder name into
// an exception message.
internal static partial class WindowsDurableFilePublisher
{
    // The bit of a reparse tag that says the reparse point stands for another name (a symbolic link, a junction, a mount point).
    private const uint ReparseTagNameSurrogate = 0x20000000;
    private const int FileIdInfo = 18;
    private const int ErrorMoreData = 234;
    private const int ErrorConnectionUnavailable = 1201;

    /// <summary>
    /// The identity of a folder: the volume's serial number and the folder's file ID, read from an open handle. The 64-bit serial and
    /// 128-bit ID are read where the file system gives them; the 32-bit serial and 64-bit index are read on every file system that has
    /// them (FAT and exFAT included). Two identities are compared only on a kind of number both carry.
    /// </summary>
    internal readonly record struct FolderIdentity(ulong? LongVolume, UInt128? LongId, uint? Volume, ulong? Index)
    {
        /// <summary>True or false when the two carry the same kind of number; null when they cannot be compared.</summary>
        internal bool? SameAs(FolderIdentity other)
        {
            if (LongVolume is { } volume && LongId is { } id && other.LongVolume is { } otherVolume && other.LongId is { } otherId)
                return volume == otherVolume && id == otherId;
            if (Volume is { } shortVolume && Index is { } index && other.Volume is { } otherShortVolume && other.Index is { } otherIndex)
                return shortVolume == otherShortVolume && index == otherIndex;
            return null;
        }
    }

    /// <summary>What stopped the opening of a chosen folder or a write into it. The names say the kind only.</summary>
    internal enum ExportFolderProblem { Missing, NotADirectory, ReparsePoint, AccessDenied, Unsupported, NameTaken, Other }

    /// <summary>A failure of a step on a chosen folder. The message names the step, never a path; Win32Error is the Windows code or 0.</summary>
    internal sealed class ExportFolderException(ExportFolderProblem problem, int win32Error, string message)
        : IOException(message, win32Error == 0 ? null : new Win32Exception(win32Error))
    {
        internal ExportFolderProblem Problem { get; } = problem;
        internal int Win32Error { get; } = win32Error;
    }

    /// <summary>The kind of problem a Windows error code stands for, in a step on a chosen folder.</summary>
    internal static ExportFolderProblem ProblemOfError(int error) => error switch
    {
        // Not found: a file, a path, a drive, a drive that is not ready, and the network codes for a share that cannot be reached.
        2 or 3 or 15 or 21 or 53 or 59 or 64 or 67 or 1201 or 1203 or 1222 or 1231 or 2250 => ExportFolderProblem.Missing,
        // Access denied, and a medium that is write protected.
        5 or 19 => ExportFolderProblem.AccessDenied,
        80 or 183 => ExportFolderProblem.NameTaken,
        // The file system or the share does not do what was asked (an invalid function, not supported, an invalid parameter).
        1 or 50 or 87 => ExportFolderProblem.Unsupported,
        _ => ExportFolderProblem.Other,
    };

    /// <summary>
    /// The folders from the root of a chosen folder to the folder itself, held open while a file is written into it. Each held folder is
    /// opened without DELETE sharing, so it cannot be renamed or removed while it is held (the same pin as <see cref="PinExistingDirectoryChain"/>).
    /// </summary>
    internal sealed class ExportFolderPins : IDisposable
    {
        private readonly List<SafeFileHandle> _handles = [];

        /// <summary>The identity of each folder that was held, from the root; null where it could not be read.</summary>
        internal List<FolderIdentity?> Identities { get; } = [];

        /// <summary>A reparse point that does not stand for another name (a cloud file folder, a deduplicated folder) is on the way.</summary>
        internal bool Synced { get; set; }

        /// <summary>False when a folder on the way to a network folder could not be opened and was passed over.</summary>
        internal bool AllHeld { get; set; } = true;

        internal void Add(SafeFileHandle handle) => _handles.Add(handle);

        public void Dispose()
        {
            for (var index = _handles.Count - 1; index >= 0; --index)
                _handles[index].Dispose();
            _handles.Clear();
        }
    }

    /// <summary>
    /// Opens and holds every folder from the root to the chosen folder. A folder whose reparse point stands for another name (a symbolic
    /// link, a junction, a mount point) is refused; one whose reparse point does not is passed and marked <see cref="ExportFolderPins.Synced"/>.
    /// On a file system that does not give the reparse tag (FAT, exFAT) the attributes alone are used: such a folder has no reparse point.
    /// On a network folder, a folder on the way that cannot be opened (a share whose middle folders cannot be listed) is passed over; the
    /// chosen folder itself must always be opened.
    /// </summary>
    internal static ExportFolderPins PinExportFolder(string folder, bool network)
    {
        if (!OperatingSystem.IsWindows())
            throw new PlatformNotSupportedException("Verified publication requires Windows.");

        var directories = new Stack<string>();
        for (DirectoryInfo? entry = new(folder); entry is not null; entry = entry.Parent)
            directories.Push(entry.FullName);
        var pins = new ExportFolderPins();
        try
        {
            var count = directories.Count;
            var index = 0;
            foreach (var directory in directories)
            {
                var isFolder = ++index == count;
                var handle = CreateFile(OpenableDirectoryName(directory), FileListDirectory | FileReadAttributes, FileShare.ReadWrite,
                    IntPtr.Zero, OpenExisting, FileFlagBackupSemantics | FileFlagOpenReparsePoint, IntPtr.Zero);
                if (handle.IsInvalid)
                {
                    var error = Marshal.GetLastPInvokeError();
                    handle.Dispose();
                    if (network && !isFolder)
                    {
                        pins.AllHeld = false;
                        continue;
                    }
                    throw new ExportFolderException(ProblemOfError(error), error, "A folder on the way to the export folder could not be opened.");
                }
                pins.Add(handle);
                var attributes = AttributesOf(handle, out var tag, out var identity);
                if (attributes is null)
                {
                    if (network && !isFolder)
                    {
                        pins.Identities.Add(null);
                        continue;
                    }
                    throw new ExportFolderException(ExportFolderProblem.Unsupported, 0, "The attributes of a folder on the way could not be read.");
                }
                if ((attributes.Value & FileAttributes.Directory) == 0)
                    throw new ExportFolderException(ExportFolderProblem.NotADirectory, 0, "A part of the export path is not a folder.");
                if ((attributes.Value & FileAttributes.ReparsePoint) != 0)
                {
                    // A reparse point whose kind cannot be told is refused, as one that stands for another name is.
                    if (tag is not { } known)
                        throw new ExportFolderException(ExportFolderProblem.Unsupported, 0, "The kind of a reparse point on the way is unknown.");
                    if ((known & ReparseTagNameSurrogate) != 0)
                        throw new ExportFolderException(ExportFolderProblem.ReparsePoint, 0, "A folder on the way stands for another place.");
                    pins.Synced = true;
                }
                pins.Identities.Add(identity);
            }
            return pins;
        }
        catch
        {
            pins.Dispose();
            throw;
        }
    }

    /// <summary>
    /// The identity of a folder that the app itself writes into, read from a handle opened now and following links, as the app does when
    /// it writes there. Null when the folder is not there or its identity cannot be read; <paramref name="missing"/> says which.
    /// </summary>
    internal static FolderIdentity? IdentityOfExistingFolder(string folder, out bool missing)
    {
        missing = false;
        if (!OperatingSystem.IsWindows())
            return null;
        using var handle = CreateFile(folder, FileReadAttributes, FileShare.ReadWrite | FileShare.Delete, IntPtr.Zero, OpenExisting,
            FileFlagBackupSemantics, IntPtr.Zero);
        if (handle.IsInvalid)
        {
            missing = ProblemOfError(Marshal.GetLastPInvokeError()) == ExportFolderProblem.Missing;
            return null;
        }
        return IdentityOf(handle);
    }

    /// <summary>The share a drive letter is mapped to (<c>\\server\share</c>), or null when it is not a mapped network drive.</summary>
    internal static unsafe string? MappedShareOf(char driveLetter)
    {
        if (!OperatingSystem.IsWindows() || !char.IsAsciiLetter(driveLetter))
            return null;
        var local = driveLetter + ":";
        var length = 512;
        for (var attempt = 0; attempt < 2; attempt++)
        {
            var buffer = new char[length];
            int result;
            fixed (char* remote = buffer)
                result = WNetGetConnection(local, remote, ref length);
            if (result is 0 or ErrorConnectionUnavailable)
            {
                var end = Array.IndexOf(buffer, '\0');
                var name = new string(buffer, 0, end < 0 ? buffer.Length : end);
                return name.Length == 0 ? null : name;
            }
            if (result != ErrorMoreData || length <= buffer.Length)
                return null;
        }
        return null;
    }

    /// <summary>
    /// Renames the staging file held by <paramref name="stagingFile"/> to <paramref name="destinationPath"/> without replacing a file that
    /// is there. The name is set on the open handle, so the file that is renamed is the one that was written and checked.
    /// </summary>
    internal static void PublishLockedWithoutReplacing(FileStream stagingFile, string destinationPath)
    {
        ArgumentNullException.ThrowIfNull(stagingFile);
        try
        {
            RenameOpenHandle(stagingFile.SafeFileHandle, Path.GetFullPath(destinationPath), replaceExisting: false);
        }
        catch (IOException exception) when (exception.InnerException is Win32Exception win32)
        {
            throw new ExportFolderException(ProblemOfError(win32.NativeErrorCode), win32.NativeErrorCode,
                "The checked export could not be given its name.");
        }
    }

    // A root (C:\ or \\server\share) is opened with its separator: a share without it is not a folder that can be opened.
    private static string OpenableDirectoryName(string directory) =>
        Path.EndsInDirectorySeparator(directory) || !string.Equals(Path.GetPathRoot(directory), directory, StringComparison.OrdinalIgnoreCase)
            ? directory
            : directory + Path.DirectorySeparatorChar;

    // The attributes of an open folder and, where the file system gives it, its reparse tag. FAT and exFAT are expected not to answer the
    // tag query (not yet seen on a real drive): the attributes are then read with the query every file system answers, and the tag stays
    // unknown.
    private static FileAttributes? AttributesOf(SafeFileHandle handle, out uint? tag, out FolderIdentity? identity)
    {
        tag = null;
        identity = IdentityOf(handle);
        if (GetFileInformationByHandleEx(handle, FileAttributeTagInfo, out var information, 2 * sizeof(uint)))
        {
            tag = information.ReparseTag;
            return (FileAttributes)information.Attributes;
        }
        return GetFileInformationByHandle(handle, out var basic) ? (FileAttributes)basic.Attributes : null;
    }

    private static FolderIdentity? IdentityOf(SafeFileHandle handle)
    {
        ulong? longVolume = null;
        UInt128? longId = null;
        uint? volume = null;
        ulong? index = null;
        if (GetFileIdInformation(handle, FileIdInfo, out var id, (uint)Marshal.SizeOf<FileIdInformation>()))
        {
            longVolume = id.VolumeSerialNumber;
            longId = new UInt128(id.FileIdHigh, id.FileIdLow);
        }
        if (GetFileInformationByHandle(handle, out var basic))
        {
            volume = basic.VolumeSerialNumber;
            index = ((ulong)basic.FileIndexHigh << 32) | basic.FileIndexLow;
        }
        return longVolume is null && volume is null ? null : new FolderIdentity(longVolume, longId, volume, index);
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct FileIdInformation
    {
        public ulong VolumeSerialNumber;
        public ulong FileIdLow;
        public ulong FileIdHigh;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct ByHandleFileInformation
    {
        public uint Attributes;
        public uint CreationTimeLow;
        public uint CreationTimeHigh;
        public uint LastAccessTimeLow;
        public uint LastAccessTimeHigh;
        public uint LastWriteTimeLow;
        public uint LastWriteTimeHigh;
        public uint VolumeSerialNumber;
        public uint FileSizeHigh;
        public uint FileSizeLow;
        public uint NumberOfLinks;
        public uint FileIndexHigh;
        public uint FileIndexLow;
    }

    [LibraryImport("kernel32.dll", EntryPoint = "GetFileInformationByHandleEx", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool GetFileIdInformation(SafeFileHandle file, int informationClass,
        out FileIdInformation information, uint bufferSize);

    [LibraryImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool GetFileInformationByHandle(SafeFileHandle file, out ByHandleFileInformation information);

    [LibraryImport("mpr.dll", EntryPoint = "WNetGetConnectionW", StringMarshalling = StringMarshalling.Utf16)]
    private static unsafe partial int WNetGetConnection(string localName, char* remoteName, ref int length);
}
