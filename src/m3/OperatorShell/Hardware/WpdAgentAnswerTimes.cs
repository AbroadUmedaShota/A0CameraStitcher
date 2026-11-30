using System.Globalization;
using System.Text;

namespace A0CameraStitcher.M3.OperatorShell.Hardware;

/// <summary>
/// How long the Agent took to answer a press, as a number of milliseconds, for the technical information text. It is
/// written by this app, not read from the Agent, and it has a small place of its own: the latest few answers of each
/// kind of press. It never shares the room of the Agent's standard error lines, so a long session cannot crowd those
/// out, and a line here is marked as the app's own. Only the kind of press and the number are kept: no identifier,
/// no path, no time of day.
/// </summary>
internal sealed class WpdAgentAnswerTimes
{
    /// <summary>The most answers kept for one kind of press. The oldest is dropped first.</summary>
    public const int MaximumPerKind = 5;

    /// <summary>What starts every line, so that a reader can tell it from a line the Agent wrote.</summary>
    public const string LinePrefix = "app: ";

    private readonly object _sync = new();
    private readonly List<string> _kinds = [];
    private readonly Dictionary<string, Queue<long>> _latest = new(StringComparer.Ordinal);

    public void Record(string kind, long milliseconds)
    {
        ArgumentException.ThrowIfNullOrEmpty(kind);
        lock (_sync)
        {
            if (!_latest.TryGetValue(kind, out var queue))
            {
                queue = new Queue<long>();
                _latest[kind] = queue;
                _kinds.Add(kind);
            }

            queue.Enqueue(Math.Max(0, milliseconds));
            while (queue.Count > MaximumPerKind)
            {
                queue.Dequeue();
            }
        }
    }

    /// <summary>One line for each kept answer, kind by kind in the order the kinds first answered, oldest answer first. Empty when none.</summary>
    public string Format()
    {
        lock (_sync)
        {
            var builder = new StringBuilder();
            foreach (var kind in _kinds)
            {
                foreach (var milliseconds in _latest[kind])
                {
                    if (builder.Length > 0)
                    {
                        builder.Append('\n');
                    }

                    builder.Append(LinePrefix).Append(kind).Append(" answered in ")
                        .Append(milliseconds.ToString(CultureInfo.InvariantCulture)).Append(" ms");
                }
            }

            return builder.ToString();
        }
    }
}
