using System.Globalization;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;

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
/// When a new line does not fit, the oldest kept lines are dropped until it does, so the newest lines (the ones
/// closest to a failure) are always kept. The number of old lines dropped is shown as one line before the kept
/// ones. Reading never stops because the log is full: the pipe is always emptied so the Agent can never block on it.
/// </para>
/// <para>
/// Repeats: a line that names a camera alias (<c>CAM-A</c>, <c>CAM-B</c>, ...) and equals the previous kept line of the
/// same camera is not stored again. The earlier line gets a count (<c>（×N）</c>) instead, and keeps its place.
/// The previous line of a camera is looked up past the lines of other cameras (so two cameras repeating in turn
/// are each folded), but only when no more than one line of each other camera lies between, and never past a
/// line that names no camera, so the order around such a line (a capture result, for example) stays readable.
/// The count suffix, like the heading and the notes, is not part of the character bound.
/// </para>
/// </remarks>
internal sealed partial class WpdAgentDiagnosticLog
{
    public const int MaximumLines = 200;
    public const int MaximumTotalCharacters = 32 * 1024;
    public const int MaximumLineInputCharacters = 4096;

    [GeneratedRegex("(?<![A-Za-z0-9])CAM-[A-Z](?![A-Za-z0-9])", RegexOptions.CultureInvariant)]
    private static partial Regex CameraAlias();

    private readonly object _sync = new();
    private readonly Func<string?, string> _sanitize;
    private readonly LinkedList<Entry> _entries = new();
    private readonly Dictionary<string, LinkedListNode<Entry>> _lastByCamera = new(StringComparer.Ordinal);
    private int _totalCharacters;
    private long _droppedLines;
    private long _evictedLines;

    private sealed class Entry(string text, string? camera)
    {
        public string Text { get; } = text;

        public string? Camera { get; } = camera;

        /// <summary>How many equal lines this entry stands for (at least 1).</summary>
        public long Count { get; set; } = 1;

        public string Display => Count > 1
            ? $"{Text} （×{Count.ToString(CultureInfo.InvariantCulture)}）"
            : Text;
    }

    public WpdAgentDiagnosticLog()
        : this(HardwareCameraAgentDiagnostic.SanitizeStandardError)
    {
    }

    /// <param name="sanitize">Removes what must not be kept from a line. Tests substitute one that fails.</param>
    internal WpdAgentDiagnosticLog(Func<string?, string> sanitize)
    {
        _sanitize = sanitize ?? throw new ArgumentNullException(nameof(sanitize));
    }

    /// <summary>
    /// How many lines were dropped, or cut short, because a bound was reached or a line could not be handled. Old lines
    /// dropped to make room for a newer one are included, and a line folded into an earlier equal line is not. A line
    /// that is empty once sanitized is not counted.
    /// </summary>
    public long DroppedLineCount
    {
        get
        {
            lock (_sync)
            {
                return _droppedLines + _evictedLines;
            }
        }
    }

    /// <summary>The kept lines, oldest first, a folded line with its count. Never carries the dropped-lines notes.</summary>
    public IReadOnlyList<string> Lines
    {
        get
        {
            lock (_sync)
            {
                return [.. _entries.Select(static entry => entry.Display)];
            }
        }
    }

    /// <summary>
    /// Sanitizes one raw line and keeps it. A line equal to the previous line of the same camera is folded into it.
    /// When a bound is reached, the oldest kept lines are dropped and counted so that this line is kept.
    /// </summary>
    public void Append(string? rawLine)
    {
        var sanitized = _sanitize(rawLine);
        if (sanitized.Length == 0)
        {
            return;
        }

        var camera = CameraAliasOf(sanitized);
        lock (_sync)
        {
            if (camera is not null && TryFoldIntoEarlierLine(camera, sanitized))
            {
                return;
            }

            if (sanitized.Length > MaximumTotalCharacters)
            {
                // Not even an empty log could hold it (a sanitizer other than the production one).
                _droppedLines++;
                return;
            }

            while (_entries.Count > 0
                && (_entries.Count >= MaximumLines || _totalCharacters + sanitized.Length > MaximumTotalCharacters))
            {
                DropOldest();
            }

            var node = _entries.AddLast(new Entry(sanitized, camera));
            _totalCharacters += sanitized.Length;
            if (camera is not null)
            {
                _lastByCamera[camera] = node;
            }
        }
    }

    private static string? CameraAliasOf(string line)
    {
        var match = CameraAlias().Match(line);
        return match.Success ? match.Value : null;
    }

    // The caller holds _sync. Folds when the previous line of this camera has the same text and, between it and the end,
    // there is at most one line of each other camera and no line without a camera.
    private bool TryFoldIntoEarlierLine(string camera, string text)
    {
        if (!_lastByCamera.TryGetValue(camera, out var last)
            || last.List is null
            || !string.Equals(last.Value.Text, text, StringComparison.Ordinal))
        {
            return false;
        }

        HashSet<string>? between = null;
        for (var node = _entries.Last; node is not null && !ReferenceEquals(node, last); node = node.Previous)
        {
            var other = node.Value.Camera;
            if (other is null || string.Equals(other, camera, StringComparison.Ordinal)
                || !(between ??= new HashSet<string>(StringComparer.Ordinal)).Add(other))
            {
                return false;
            }
        }

        last.Value.Count++;
        return true;
    }

    // The caller holds _sync and the log is not empty.
    private void DropOldest()
    {
        var first = _entries.First!;
        _entries.RemoveFirst();
        _totalCharacters -= first.Value.Text.Length;
        _evictedLines += first.Value.Count;
        if (first.Value.Camera is { } camera
            && _lastByCamera.TryGetValue(camera, out var last)
            && ReferenceEquals(last, first))
        {
            _lastByCamera.Remove(camera);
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
            if (_entries.Count == 0 && _droppedLines == 0 && _evictedLines == 0)
            {
                return string.Empty;
            }

            var builder = new StringBuilder("カメラ用のプログラムの診断（開発者向けの記録です。パスと識別子は消してあります）:");
            if (_evictedLines > 0)
            {
                // The old lines are the ones missing, so their note stands before the kept (newer) lines.
                builder.Append('\n').Append("（上限に達したため、古い ").Append(_evictedLines)
                    .Append(" 行は残していません）");
            }

            foreach (var entry in _entries)
            {
                builder.Append('\n').Append(entry.Display);
            }

            if (_droppedLines > 0)
            {
                builder.Append('\n').Append("（").Append(_droppedLines)
                    .Append(" 行は読み取れなかったか、長すぎて途中で切っています）");
            }

            return builder.ToString();
        }
    }
}
