using System.Diagnostics;
using System.IO;

namespace A0CameraStitcher.M3.OperatorShell.Hardware;

/// <summary>
/// Starts the WPD dual Camera Agent as a real child process. This is the only place the WPD route creates a
/// process, and the tests do not run it: they use a fake <see cref="IWpdAgentProcessLauncher"/>.
/// </summary>
/// <remarks>
/// The arguments are exactly the list given. The environment is inherited as it is and nothing is added to it.
/// Standard output is read and dropped so that a full pipe can never stop the Agent. Standard error is read to the
/// end as well; its lines go, sanitized and bounded, to the diagnostic log when there is one, and are dropped
/// otherwise. Neither is shown on the live stage.
/// </remarks>
internal sealed class SystemWpdAgentProcessLauncher : IWpdAgentProcessLauncher
{
    private readonly WpdAgentDiagnosticLog? _diagnostics;

    public SystemWpdAgentProcessLauncher(WpdAgentDiagnosticLog? diagnostics = null)
    {
        _diagnostics = diagnostics;
    }

    /// <summary>
    /// This process's ID and creation time as a UTC FILETIME, the value <c>GetProcessTimes</c> reports and the
    /// Agent compares (in decimal).
    /// </summary>
    public static WpdParentIdentity CurrentProcessIdentity()
    {
        using var current = Process.GetCurrentProcess();
        return new WpdParentIdentity(current.Id, current.StartTime.ToFileTimeUtc());
    }

    public IWpdAgentProcess Start(string executablePath, IReadOnlyList<string> arguments)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(executablePath);
        ArgumentNullException.ThrowIfNull(arguments);

        var startInfo = new ProcessStartInfo
        {
            FileName = executablePath,
            WorkingDirectory = Path.GetDirectoryName(executablePath)!,
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
        };
        foreach (var argument in arguments)
        {
            startInfo.ArgumentList.Add(argument);
        }

        var process = new Process { StartInfo = startInfo };
        try
        {
            if (!process.Start())
            {
                throw new InvalidOperationException("The Camera Agent process did not start.");
            }
        }
        catch
        {
            process.Dispose();
            throw;
        }

        _ = DrainAsync(process.StandardOutput);
        _ = _diagnostics is { } diagnostics
            ? diagnostics.CaptureAsync(process.StandardError)
            : DrainAsync(process.StandardError);
        return new SystemWpdAgentProcess(process);
    }

    private static async Task DrainAsync(TextReader reader)
    {
        var buffer = new char[1024];
        try
        {
            while (await reader.ReadAsync(buffer, CancellationToken.None).ConfigureAwait(false) > 0)
            {
            }
        }
        catch (Exception exception) when (exception is IOException or ObjectDisposedException or InvalidOperationException)
        {
            // The process ended or the handle was released. There is nothing to read any more.
        }
    }

    private sealed class SystemWpdAgentProcess(Process process) : IWpdAgentProcess
    {
        public int Id { get; } = process.Id;

        public bool HasExited
        {
            get
            {
                try
                {
                    return process.HasExited;
                }
                catch (Exception exception) when (exception is InvalidOperationException or ObjectDisposedException)
                {
                    // A handle that cannot be read is treated as gone, as DualCameraAgentLifecycle does.
                    return true;
                }
            }
        }

        public int? ExitCode
        {
            get
            {
                try
                {
                    return process.HasExited ? process.ExitCode : null;
                }
                catch (Exception exception) when (exception is InvalidOperationException or ObjectDisposedException)
                {
                    return null;
                }
            }
        }

        public bool TryTerminate(TimeSpan wait)
        {
            try
            {
                if (!process.HasExited)
                {
                    process.Kill(entireProcessTree: true);
                    if (!process.WaitForExit((int)wait.TotalMilliseconds))
                    {
                        return false;
                    }
                }

                return process.HasExited;
            }
            catch (Exception exception) when (
                exception is InvalidOperationException or System.ComponentModel.Win32Exception or NotSupportedException)
            {
                return false;
            }
        }

        // Releases the handle only. Dropping the handle does not end the child.
        public void Dispose() => process.Dispose();
    }
}
