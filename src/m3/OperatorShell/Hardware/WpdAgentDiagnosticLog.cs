using System.IO;
using System.Text;

namespace A0CameraStitcher.M3.OperatorShell.Hardware;

/// <summary>
/// The lines the WPD Camera Agent writes to its standard error, kept for the technical information dialog and
/// never shown on the live stage. Every line passes through <see cref="HardwareCameraAgentDiagnostic.SanitizeStandardError"/>
/// before it is stored, so a path, an identifier or a secret-looking value is already removed when it is kept.
/// </summary>
/// <remarks>
/// <para>
/// The app has no log file of its own: the other Agent routes keep a sanitized standard error only inside the
/// exception or the technical information of the window that raised it. This log follows that practice (memory
/// only, sanitized, read from the technical information dialog) and adds the bounds a long-running Agent needs.
/// </para>
/// <para>
/// Bounds: <see cref="MaximumLines"/> lines, <see cref="MaximumTotalCharacters"/> characters in all, and at most
/// <see cref="MaximumLineInputCharacters"/> characters read for one line (the rest of a longer line is dropped).
/// A line that does not fit is dropped and counted, and the count is shown as one line after the kept ones.
/// Reading never stops because the log is full: the pipe is always emptied so the Agent can never block on it.
/// </para>
/// </remarks>
internal sealed class WpdAgentDiagnosticLog
{
    public const int MaximumLines = 200;
    public const int MaximumTotalCharacters = 32 * 1024;
    public const int MaximumLineInputCharacters = 4096;

    private readonly object _sync = new();
    private readonly Func<string?, string> _sanitize;
    private readonly List<string> _lines = [];
    private int _totalCharacters;
    private long _droppedLines;

    public WpdAgentDiagnosticLog()
        : this(HardwareCameraAgentDiagnostic.SanitizeStandardError)
    {
    }

    /// <param name="sanitize">Removes what must not be kept from a line. Tests substitute one that fails.</param>
    internal WpdAgentDiagnosticLog(Func<string?, string> sanitize)
    {
        _sanitize = sanitize ?? throw new ArgumentNullException(nameof(sanitize));
    }

    /// <summary>How many lines were dropped, or cut short, because a bound was reached or a line could not be handled. A line that is empty once sanitized is not counted.</summary>
    public long DroppedLineCount
    {
        get
        {
            lock (_sync)
            {
                return _droppedLines;
            }
        }
    }

    /// <summary>The kept lines, oldest first. Never carries the dropped-lines note.</summary>
    public IReadOnlyList<string> Lines
    {
        get
        {
            lock (_sync)
            {
                return [.. _lines];
            }
        }
    }

    /// <summary>Sanitizes one raw line and keeps it, or drops and counts it when a bound is reached.</summary>
    public void Append(string? rawLine)
    {
        var sanitized = _sanitize(rawLine);
        if (sanitized.Length == 0)
        {
            return;
        }

        lock (_sync)
        {
            if (_lines.Count >= MaximumLines || _totalCharacters + sanitized.Length > MaximumTotalCharacters)
            {
                _droppedLines++;
                return;
            }

            _lines.Add(sanitized);
            _totalCharacters += sanitized.Length;
        }
    }

    /// <summary>
    /// Reads the reader until it ends and keeps its lines. A line longer than the input bound keeps its first part
    /// and loses the rest. Failures to read end the capture quietly: there is nothing left to read.
    /// </summary>
    public async Task CaptureAsync(TextReader reader)
    {
        ArgumentNullException.ThrowIfNull(reader);
        var buffer = new char[1024];
        var line = new StringBuilder();
        var skippingRestOfLine = false;
        try
        {
            int read;
            while ((read = await reader.ReadAsync(buffer, CancellationToken.None).ConfigureAwait(false)) > 0)
            {
                for (var index = 0; index < read; index++)
                {
                    var character = buffer[index];
                    if (character is '\n' or '\r')
                    {
                        if (line.Length > 0)
                        {
                            AppendOrDrop(line.ToString());
                            line.Clear();
                        }

                        skippingRestOfLine = false;
                    }
                    else if (skippingRestOfLine)
                    {
                        // The rest of an over-long line is not kept.
                    }
                    else if (line.Length >= MaximumLineInputCharacters)
                    {
                        skippingRestOfLine = true;
                        lock (_sync)
                        {
                            _droppedLines++;
                        }
                    }
                    else
                    {
                        line.Append(character);
                    }
                }
            }
        }
        catch (Exception exception) when (exception is IOException or ObjectDisposedException or InvalidOperationException)
        {
            // The process ended or the handle was released. There is nothing to read any more.
        }

        if (line.Length > 0)
        {
            AppendOrDrop(line.ToString());
        }
    }

    // A line whose sanitizing fails is dropped and counted. Nothing that happens to one line may stop the reading,
    // because a pipe nobody reads fills up and then holds the Agent back.
    private void AppendOrDrop(string rawLine)
    {
        try
        {
            Append(rawLine);
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            lock (_sync)
            {
                _droppedLines++;
            }
        }
    }

    /// <summary>The text for the technical information dialog. Empty when nothing was kept and nothing was dropped.</summary>
    public string Format()
    {
        lock (_sync)
        {
            if (_lines.Count == 0 && _droppedLines == 0)
            {
                return string.Empty;
            }

            var builder = new StringBuilder("カメラ用のプログラムの診断（開発者向けの記録です。パスと識別子は消してあります）:");
            foreach (var line in _lines)
            {
                builder.Append('\n').Append(line);
            }

            if (_droppedLines > 0)
            {
                builder.Append('\n').Append("（上限に達したため、").Append(_droppedLines)
                    .Append(" 行は残していないか、途中で切っています）");
            }

            return builder.ToString();
        }
    }
}
