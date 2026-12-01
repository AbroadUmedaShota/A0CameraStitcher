using System.ComponentModel;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32.SafeHandles;

namespace A0CameraStitcher.M3.Foundation.Storage;

internal static partial class WindowsDurableFilePublisher
{
    private const uint DeleteAccess = 0x00010000;
    private const uint GenericRead = 0x80000000;
    private const uint GenericWrite = 0x40000000;
    private const uint FileListDirectory = 0x00000001;
    private const uint FileReadAttributes = 0x00000080;
    private const uint FileAttributeNormal = 0x00000080;
    private const uint FileFlagOpenReparsePoint = 0x00200000;
    private const uint FileFlagBackupSemantics = 0x02000000;
    private const uint FileFlagSequentialScan = 0x08000000;
    private const uint FileFlagWriteThrough = 0x80000000;
    private const uint CreateNew = 1;
    private const uint OpenExisting = 3;
    private const int FileRenameInfo = 3;
    private const int FileDispositionInfo = 4;
    private const int FileAttributeTagInfo = 9;
    private const uint MoveFileReplaceExisting = 0x00000001;
    private const uint MoveFileWriteThrough = 0x00000008;

    public static FileStream OpenLockedForVerifiedPublish(string sourcePath) =>
        OpenLocked(sourcePath, OpenExisting, FileShare.Read | FileShare.Delete, 0);

    public static FileStream CreateLockedForVerifiedPublish(string sourcePath) =>
        OpenLocked(sourcePath, CreateNew, FileShare.None, FileFlagOpenReparsePoint);

    private static FileStream OpenLocked(string sourcePath, uint disposition, FileShare share, uint extraFlags)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(sourcePath);
        if (!OperatingSystem.IsWindows())
        {
            throw new PlatformNotSupportedException("Verified publication requires Windows.");
        }

        var handle = CreateFile(
            sourcePath,
            GenericRead | GenericWrite | DeleteAccess,
            share,
            IntPtr.Zero,
            disposition,
            FileAttributeNormal | FileFlagSequentialScan | FileFlagWriteThrough | extraFlags,
            IntPtr.Zero);
        if (handle.IsInvalid)
        {
            var error = Marshal.GetLastPInvokeError();
            handle.Dispose();
            throw new IOException(
                "The staged export could not be locked for verified publication.",
                new Win32Exception(error));
        }

        try
        {
            return new FileStream(
                handle,
                FileAccess.ReadWrite,
                bufferSize: 128 * 1024,
                isAsync: false);
        }
        catch
        {
            handle.Dispose();
            throw;
        }
    }

    public static IDisposable PinExistingDirectoryChain(string directoryPath)
    {
        if (!OperatingSystem.IsWindows())
            throw new PlatformNotSupportedException("Verified publication requires Windows.");

        return new DirectoryPins(directoryPath);
    }

    private sealed class DirectoryPins : IDisposable
    {
        private readonly List<SafeFileHandle> _handles = [];

        internal DirectoryPins(string directoryPath)
        {
            var directories = new Stack<string>();
            for (DirectoryInfo? entry = new(directoryPath); entry is not null; entry = entry.Parent)
                directories.Push(entry.FullName);

            try
            {
                foreach (var directory in directories)
                {
                    // Listing access makes the handle participate in sharing checks. Only DELETE is
                    // withheld from other openers: renaming or removing a pinned directory needs it,
                    // so the pin still blocks a swap. Write sharing stays on because publishing renames
                    // the staged file inside a pinned directory, and an open on that directory for
                    // writing (the rename target, or another process that has the root or a parent
                    // open for writing) must not be refused by this handle.
                    var handle = CreateFile(directory, FileListDirectory | FileReadAttributes, FileShare.ReadWrite,
                        IntPtr.Zero, OpenExisting, FileFlagBackupSemantics | FileFlagOpenReparsePoint, IntPtr.Zero);
                    if (handle.IsInvalid)
                    {
                        var error = Marshal.GetLastPInvokeError();
                        handle.Dispose();
                        throw new IOException("The export directory could not be pinned.", new Win32Exception(error));
                    }
                    _handles.Add(handle);

                    if (!GetFileInformationByHandleEx(handle, FileAttributeTagInfo, out var information, 2 * sizeof(uint)))
                        throw new IOException("The export directory attributes are unavailable.",
                            new Win32Exception(Marshal.GetLastPInvokeError()));
                    var attributes = (FileAttributes)information.Attributes;
                    if ((attributes & (FileAttributes.Directory | FileAttributes.ReparsePoint)) != FileAttributes.Directory)
                        throw new IOException("The export directory must be a regular directory.");
                }
            }
            catch
            {
                Dispose();
                throw;
            }
        }

        public void Dispose()
        {
            for (var index = _handles.Count - 1; index >= 0; --index)
                _handles[index].Dispose();
            _handles.Clear();
        }
    }

    public static void PublishLocked(
        FileStream verifiedStagingFile,
        string destinationPath,
        bool replaceExisting,
        CancellationToken cancellationToken = default,
        Action? afterFlushForTesting = null)
    {
        ArgumentNullException.ThrowIfNull(verifiedStagingFile);
        ArgumentException.ThrowIfNullOrWhiteSpace(destinationPath);
        if (!verifiedStagingFile.CanRead || !verifiedStagingFile.CanWrite)
        {
            throw new InvalidOperationException(
                "Verified publication requires the locked read/write staging handle.");
        }

        verifiedStagingFile.Flush(flushToDisk: true);
        afterFlushForTesting?.Invoke();
        cancellationToken.ThrowIfCancellationRequested();
        RenameOpenHandle(
            verifiedStagingFile.SafeFileHandle,
            Path.GetFullPath(destinationPath),
            replaceExisting);
    }

    /// <summary>
    /// Marks the exact locked staging handle for deletion; the file disappears when the last
    /// handle closes. Unlike deleting by path, a path that was replaced in the meantime can
    /// never be the file that gets removed. The handle must have been opened with DELETE access
    /// (<see cref="OpenLockedForVerifiedPublish"/>).
    /// </summary>
    public static void DeleteLocked(FileStream lockedStagingFile)
    {
        ArgumentNullException.ThrowIfNull(lockedStagingFile);
        var buffer = Marshal.AllocHGlobal(sizeof(int));
        try
        {
            Marshal.WriteInt32(buffer, 1);
            if (!SetFileInformationByHandle(
                    lockedStagingFile.SafeFileHandle,
                    FileDispositionInfo,
                    buffer,
                    sizeof(int)))
            {
                var error = Marshal.GetLastPInvokeError();
                throw new IOException(
                    "Windows did not mark the exact verified staging handle for deletion.",
                    new Win32Exception(error));
            }
        }
        finally
        {
            Marshal.FreeHGlobal(buffer);
        }
    }

    public static void Publish(string sourcePath, string destinationPath, bool replaceExisting)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(sourcePath);
        ArgumentException.ThrowIfNullOrWhiteSpace(destinationPath);
        if (!OperatingSystem.IsWindows())
        {
            throw new PlatformNotSupportedException("Durable file publication requires Windows.");
        }

        var flags = MoveFileWriteThrough | (replaceExisting ? MoveFileReplaceExisting : 0u);
        if (!MoveFileEx(sourcePath, destinationPath, flags))
        {
            var error = Marshal.GetLastPInvokeError();
            throw new IOException(
                "Windows did not durably publish the staged file.",
                new Win32Exception(error));
        }
    }

    private static void RenameOpenHandle(
        SafeFileHandle handle,
        string destinationPath,
        bool replaceExisting)
    {
        var fileNameBytes = Encoding.Unicode.GetBytes(destinationPath);
        var rootDirectoryOffset = IntPtr.Size == 8 ? 8 : 4;
        var fileNameLengthOffset = rootDirectoryOffset + IntPtr.Size;
        var fileNameOffset = fileNameLengthOffset + sizeof(int);
        // FILE_RENAME_INFO.FileNameLength excludes the terminator, but keeping
        // a trailing UTF-16 NUL avoids filesystem/provider implementations
        // reading past the variable-length name buffer.
        var bufferSize = checked(fileNameOffset + fileNameBytes.Length + sizeof(char));
        var buffer = Marshal.AllocHGlobal(bufferSize);
        try
        {
            for (var offset = 0; offset < bufferSize; offset++)
            {
                Marshal.WriteByte(buffer, offset, 0);
            }

            Marshal.WriteByte(buffer, 0, replaceExisting ? (byte)1 : (byte)0);
            Marshal.WriteIntPtr(buffer, rootDirectoryOffset, IntPtr.Zero);
            Marshal.WriteInt32(buffer, fileNameLengthOffset, fileNameBytes.Length);
            Marshal.Copy(fileNameBytes, 0, IntPtr.Add(buffer, fileNameOffset), fileNameBytes.Length);
            if (!SetFileInformationByHandle(
                    handle,
                    FileRenameInfo,
                    buffer,
                    checked((uint)bufferSize)))
            {
                var error = Marshal.GetLastPInvokeError();
                throw new IOException(
                    "Windows did not publish the exact verified staging handle.",
                    new Win32Exception(error));
            }
        }
        finally
        {
            Marshal.FreeHGlobal(buffer);
        }
    }

    [LibraryImport("kernel32.dll", EntryPoint = "CreateFileW", SetLastError = true,
        StringMarshalling = StringMarshalling.Utf16)]
    private static partial SafeFileHandle CreateFile(
        string fileName,
        uint desiredAccess,
        FileShare shareMode,
        IntPtr securityAttributes,
        uint creationDisposition,
        uint flagsAndAttributes,
        IntPtr templateFile);

    [StructLayout(LayoutKind.Sequential)]
    private struct FileAttributeTagInformation
    {
        public uint Attributes;
        public uint ReparseTag;
    }

    [LibraryImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool GetFileInformationByHandleEx(SafeFileHandle file, int informationClass,
        out FileAttributeTagInformation information, uint bufferSize);

    [LibraryImport("kernel32.dll", EntryPoint = "SetFileInformationByHandle", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool SetFileInformationByHandle(
        SafeFileHandle file,
        int fileInformationClass,
        IntPtr fileInformation,
        uint bufferSize);

    [LibraryImport("kernel32.dll", EntryPoint = "MoveFileExW", SetLastError = true,
        StringMarshalling = StringMarshalling.Utf16)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool MoveFileEx(
        string existingFileName,
        string newFileName,
        uint flags);
}
