using System.Reflection;

namespace A0CameraStitcher.M3.OperatorShell;

/// <summary>What the application does with one exception that nothing in the code expected (#465).</summary>
internal enum UnhandledExceptionDecision
{
    /// <summary>Not taken: the exception goes on as it did before, and the application ends. This includes every exception before the main window is shown.</summary>
    Decline,

    /// <summary>Taken, and the person is told once: no notice is open now.</summary>
    HandleAndNotify,

    /// <summary>Taken without a second notice: one is already open, or the person was told a moment ago.</summary>
    HandleQuietly,
}

/// <summary>
/// The decisions behind the application's catch-all for exceptions on the window thread: whether to take the
/// exception or let the application end, and whether to tell the person. No window is used here, so the decisions
/// run in a test; <see cref="App"/> only asks and acts on the answer.
/// </summary>
/// <remarks>
/// <para>
/// An exception that leaves the process unable to go on (memory, stack, a bad memory access, an aborted thread) is
/// never taken. Any other exception is taken, so that one unexpected error does not end a running capture session
/// without a word. When exceptions keep coming (more than <see cref="MaximumTakenInWindow"/> within
/// <see cref="Window"/>) the policy stops taking them and the application ends as it did before, so that an error
/// that repeats without end cannot keep the application frozen and open.
/// </para>
/// <para>
/// Only one notice is open at a time. An exception that arrives while the notice is open is taken without another one.
/// Nothing is taken until the main window has been shown (<see cref="MarkWindowShown"/>): an exception while the application is starting ends it as before.
/// </para>
/// </remarks>
internal sealed class UnhandledExceptionPolicy
{
    /// <summary>More than this many taken exceptions within <see cref="Window"/> make the next one be declined.</summary>
    public const int MaximumTakenInWindow = 5;

    public static readonly TimeSpan Window = TimeSpan.FromSeconds(10);

    // 下書き。所有者の確認待ち（#465）
    public const string NoticeTitle = "A0 Camera Stitcher — 想定していないエラー";

    // 下書き。所有者の確認待ち（#465）
    public const string NoticeMessage =
        "アプリの中で、想定していないエラーが起きました。このまま続けて使えますが、画面や動きがおかしい時は、アプリを閉じて開き直してください。";

    // 下書き。所有者の確認待ち（#465）
    public const string NoticeKindLabel = "エラーの種類: ";

    private readonly object _sync = new();
    private readonly Func<long> _nowMilliseconds;
    private readonly Queue<long> _takenAt = new();
    private bool _noticeOpen;
    private volatile bool _windowShown;

    public UnhandledExceptionPolicy()
        : this(static () => Environment.TickCount64)
    {
    }

    /// <param name="nowMilliseconds">A clock that only moves forward, in milliseconds. Tests give their own.</param>
    internal UnhandledExceptionPolicy(Func<long> nowMilliseconds)
    {
        _nowMilliseconds = nowMilliseconds ?? throw new ArgumentNullException(nameof(nowMilliseconds));
    }

    /// <summary>
    /// True when the exception, or one inside it, means the process cannot go on safely. Those are never taken.
    /// A wrapper that only carries another exception (a failed reflection call, a task's aggregate) is looked through.
    /// </summary>
    public static bool IsUnrecoverable(Exception? exception)
    {
        return Check(exception, 0);

        static bool Check(Exception? current, int depth)
        {
            if (current is null || depth > 16)
            {
                return false;
            }

            if (current is OutOfMemoryException or StackOverflowException or AccessViolationException or
                ThreadAbortException or InsufficientExecutionStackException)
            {
                return true;
            }

            if (current is AggregateException aggregate)
            {
                foreach (var inner in aggregate.InnerExceptions)
                {
                    if (Check(inner, depth + 1))
                    {
                        return true;
                    }
                }

                return false;
            }

            return Check(current.InnerException, depth + 1);
        }
    }

    /// <summary>True once <see cref="MarkWindowShown"/> has been called: the main window is open and a person can see a notice and go on.</summary>
    public bool WindowShown => _windowShown;

    /// <summary>
    /// The main window has been shown. Until this is called nothing is taken: a failure while the window is still being made would leave a process
    /// with no window, which a person cannot see or close. Call it right after the window's Show has returned.
    /// </summary>
    public void MarkWindowShown()
    {
        _windowShown = true;
    }

    /// <summary>
    /// Decides for one exception. A taken exception is counted; the notice, when the answer is
    /// <see cref="UnhandledExceptionDecision.HandleAndNotify"/>, counts as open until <see cref="NoticeClosed"/> is called.
    /// Before <see cref="MarkWindowShown"/> the answer is always <see cref="UnhandledExceptionDecision.Decline"/>, and the exception is not counted.
    /// </summary>
    public UnhandledExceptionDecision Evaluate(Exception exception)
    {
        ArgumentNullException.ThrowIfNull(exception);
        if (!_windowShown || IsUnrecoverable(exception))
        {
            return UnhandledExceptionDecision.Decline;
        }

        lock (_sync)
        {
            var now = _nowMilliseconds();
            var windowMilliseconds = (long)Window.TotalMilliseconds;
            while (_takenAt.Count > 0 && now - _takenAt.Peek() >= windowMilliseconds)
            {
                _takenAt.Dequeue();
            }

            if (_takenAt.Count >= MaximumTakenInWindow)
            {
                return UnhandledExceptionDecision.Decline;
            }

            _takenAt.Enqueue(now);
            if (_noticeOpen)
            {
                return UnhandledExceptionDecision.HandleQuietly;
            }

            _noticeOpen = true;
            return UnhandledExceptionDecision.HandleAndNotify;
        }
    }

    /// <summary>The notice that <see cref="Evaluate"/> asked for has been closed. The next exception may open a new one.</summary>
    public void NoticeClosed()
    {
        lock (_sync)
        {
            _noticeOpen = false;
        }
    }

    /// <summary>
    /// The text of the notice: the fixed sentence and the name of the exception's type. The exception's message, its stack and
    /// the paths in them are never shown, because they can hold a person's own folders.
    /// </summary>
    public static string BuildNoticeText(Exception exception)
    {
        ArgumentNullException.ThrowIfNull(exception);
        return NoticeMessage + "\n\n" + NoticeKindLabel + KindName(exception);
    }

    /// <summary>The name of the exception's type, looking through the wrappers that only carry another exception.</summary>
    public static string KindName(Exception exception)
    {
        ArgumentNullException.ThrowIfNull(exception);
        var current = exception;
        for (var depth = 0; depth < 16; depth++)
        {
            if (current is TargetInvocationException { InnerException: { } inner })
            {
                current = inner;
            }
            else if (current is AggregateException { InnerExceptions.Count: 1 } aggregate)
            {
                current = aggregate.InnerExceptions[0];
            }
            else
            {
                break;
            }
        }

        return current.GetType().Name;
    }
}
