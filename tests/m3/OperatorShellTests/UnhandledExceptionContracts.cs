using System.Reflection;
using System.Runtime.CompilerServices;
using A0CameraStitcher.M3.OperatorShell;

// The catch-all for exceptions that nothing expected (#465). The decisions are in UnhandledExceptionPolicy and run here without a window and
// with a clock the test moves. The three registrations and the windows' use of the catch-all are read from the source, because a registration
// that is missing cannot be seen from a test that never starts the application.
internal static class UnhandledExceptionContracts
{
    // Run alone (--unhandled-exception-policy); no window is opened.
    public static void Run()
    {
        OrdinaryExceptionIsTakenAndTold();
        NothingIsTakenBeforeTheWindowIsShown();
        NoticeIsNotStackedWhileOpen();
        UnrecoverableExceptionIsNeverTaken();
        ExceptionsThatKeepComingEndTheTaking();
        CountStartsAgainWhenTimePasses();
        NoticeTextIsTheFixedSentenceAndTheKindOnly();
        SourceRegistersTheThreeEntrances();
        SourceMarksTheWindowShownAfterShow();
        SourceEntrancesAskThePolicyThatWatchesTheMark();
        SourceWindowsUseTheCatchAll();
    }

    // A policy for the time after the main window is shown, which is where the decisions below (taking, telling, counting) apply.
    private static UnhandledExceptionPolicy NewPolicy(Func<long> clock)
    {
        var policy = new UnhandledExceptionPolicy(clock);
        policy.MarkWindowShown();
        return policy;
    }

    // A taken exception whose notice is closed at once, as the application does after the person presses OK.
    private static UnhandledExceptionDecision TakeAndClose(UnhandledExceptionPolicy policy, Exception exception)
    {
        var decision = policy.Evaluate(exception);
        if (decision == UnhandledExceptionDecision.HandleAndNotify)
        {
            policy.NoticeClosed();
        }

        return decision;
    }

    private static void OrdinaryExceptionIsTakenAndTold()
    {
        var policy = NewPolicy(() => 0);
        Require(policy.Evaluate(new InvalidOperationException("x")) == UnhandledExceptionDecision.HandleAndNotify,
            "An ordinary exception is taken and the person is told.");
        Require(UnhandledExceptionPolicy.Window == TimeSpan.FromSeconds(10) && UnhandledExceptionPolicy.MaximumTakenInWindow == 5,
            "The window is 10 seconds and the limit is 5 taken exceptions.");
    }

    // Before the main window is shown nothing is taken: a failure while the window is being made ends the application as it did before, so that
    // no process is left without a window (#465, the review's H1).
    private static void NothingIsTakenBeforeTheWindowIsShown()
    {
        long now = 0;
        var policy = new UnhandledExceptionPolicy(() => now);
        Require(!policy.WindowShown, "A new policy has not been told that the window is shown.");

        // Far more than the limit, inside one window of time: none is taken, none asks for a notice, and none is counted.
        for (var index = 0; index < UnhandledExceptionPolicy.MaximumTakenInWindow * 3; index++)
        {
            now = index;
            Require(policy.Evaluate(new InvalidOperationException("x")) == UnhandledExceptionDecision.Decline,
                $"Exception {index + 1} before the window is shown is not taken.");
            Require(policy.Evaluate(new IOException()) == UnhandledExceptionDecision.Decline, "Any kind of ordinary exception is declined before the window is shown.");
        }

        Require(policy.Evaluate(new OutOfMemoryException()) == UnhandledExceptionDecision.Decline, "An unrecoverable one is declined as always.");
        Require(!policy.WindowShown, "Evaluating does not mark the window as shown.");
        Require(Throws<ArgumentNullException>(() => policy.Evaluate(null!)), "A missing exception is still refused.");

        policy.MarkWindowShown();
        policy.MarkWindowShown();
        Require(policy.WindowShown, "After MarkWindowShown the policy knows the window is shown (and a second call changes nothing).");

        // The declined ones before did not count and did not open a notice: the full limit is still there, and the first one is told.
        for (var index = 0; index < UnhandledExceptionPolicy.MaximumTakenInWindow; index++)
        {
            Require(TakeAndClose(policy, new InvalidOperationException()) == UnhandledExceptionDecision.HandleAndNotify,
                $"After the window is shown, exception {index + 1} is taken and told, as it was before this change.");
        }

        Require(policy.Evaluate(new InvalidOperationException()) == UnhandledExceptionDecision.Decline,
            "And the limit of 5 within 10 seconds holds from then on.");
    }

    private static bool Throws<TException>(Action action)
        where TException : Exception
    {
        try
        {
            action();
            return false;
        }
        catch (TException)
        {
            return true;
        }
    }

    private static void NoticeIsNotStackedWhileOpen()
    {
        var policy = NewPolicy(() => 0);
        Require(policy.Evaluate(new InvalidOperationException()) == UnhandledExceptionDecision.HandleAndNotify, "The first one opens the notice.");
        Require(policy.Evaluate(new IOException()) == UnhandledExceptionDecision.HandleQuietly,
            "While the notice is open, the next exception is taken and no second notice is asked for.");
        Require(policy.Evaluate(new ArgumentException()) == UnhandledExceptionDecision.HandleQuietly, "Still open: still quiet.");
        policy.NoticeClosed();
        Require(policy.Evaluate(new InvalidOperationException()) == UnhandledExceptionDecision.HandleAndNotify,
            "After the notice is closed, a new exception may open a new one (4 taken so far, within the limit).");
    }

    private static void UnrecoverableExceptionIsNeverTaken()
    {
        var policy = NewPolicy(() => 0);
        Exception[] unrecoverable =
        [
            new OutOfMemoryException(),
            new InsufficientMemoryException(),
            new StackOverflowException(),
            new AccessViolationException(),
            new InsufficientExecutionStackException(),
            (Exception)RuntimeHelpers.GetUninitializedObject(typeof(ThreadAbortException)),
            new TargetInvocationException(new OutOfMemoryException()),
            new AggregateException(new InvalidOperationException(), new AccessViolationException()),
            new InvalidOperationException("outer", new OutOfMemoryException()),
        ];
        foreach (var exception in unrecoverable)
        {
            Require(UnhandledExceptionPolicy.IsUnrecoverable(exception), $"{exception.GetType().Name} is unrecoverable.");
            Require(policy.Evaluate(exception) == UnhandledExceptionDecision.Decline, $"{exception.GetType().Name} is not taken.");
        }

        Require(!UnhandledExceptionPolicy.IsUnrecoverable(new InvalidOperationException("a", new IOException())),
            "An ordinary exception with an ordinary inner exception is recoverable.");
        // A declined exception neither counts nor opens a notice.
        for (var index = 0; index < UnhandledExceptionPolicy.MaximumTakenInWindow; index++)
        {
            Require(TakeAndClose(policy, new InvalidOperationException()) == UnhandledExceptionDecision.HandleAndNotify,
                $"Taken exception {index + 1} is taken after the declined ones: they did not count.");
        }
    }

    private static void ExceptionsThatKeepComingEndTheTaking()
    {
        long now = 0;
        var policy = NewPolicy(() => now);
        for (var index = 0; index < UnhandledExceptionPolicy.MaximumTakenInWindow; index++)
        {
            now = index * 1000;
            Require(TakeAndClose(policy, new InvalidOperationException()) == UnhandledExceptionDecision.HandleAndNotify,
                $"Exception {index + 1} within 10 seconds is taken.");
        }

        now = 5000;
        Require(policy.Evaluate(new InvalidOperationException()) == UnhandledExceptionDecision.Decline,
            "The sixth within 10 seconds is not taken: the application ends as it did before.");

        // The edge of the window: five taken at 0; at 9999 the first still counts, at 10000 it does not.
        now = 0;
        var edge = NewPolicy(() => now);
        for (var index = 0; index < UnhandledExceptionPolicy.MaximumTakenInWindow; index++)
        {
            Require(TakeAndClose(edge, new InvalidOperationException()) == UnhandledExceptionDecision.HandleAndNotify, "Five at time 0 are taken.");
        }

        now = 9999;
        Require(edge.Evaluate(new InvalidOperationException()) == UnhandledExceptionDecision.Decline, "At 9.999 seconds the five still count.");
        now = 10000;
        Require(edge.Evaluate(new InvalidOperationException()) == UnhandledExceptionDecision.HandleAndNotify,
            "At 10 seconds the five taken at time 0 no longer count.");
    }

    private static void CountStartsAgainWhenTimePasses()
    {
        long now = 0;
        var policy = NewPolicy(() => now);
        for (var index = 0; index < UnhandledExceptionPolicy.MaximumTakenInWindow; index++)
        {
            now = index * 1000;
            TakeAndClose(policy, new InvalidOperationException());
        }

        // Well after the window, the count starts again: five more are taken and only the sixth is declined.
        now = 60_000;
        for (var index = 0; index < UnhandledExceptionPolicy.MaximumTakenInWindow; index++)
        {
            Require(TakeAndClose(policy, new InvalidOperationException()) == UnhandledExceptionDecision.HandleAndNotify,
                $"After a quiet minute, exception {index + 1} is taken again.");
        }

        Require(policy.Evaluate(new InvalidOperationException()) == UnhandledExceptionDecision.Decline, "And the count of the new window ends it.");
    }

    private static void NoticeTextIsTheFixedSentenceAndTheKindOnly()
    {
        // The sentence is written out here a second time on purpose: a change of the draft has to be a change of this test too.
        const string Sentence =
            "アプリの中で、想定していないエラーが起きました。このまま続けて使えますが、画面や動きがおかしい時は、アプリを閉じて開き直してください。";
        Require(UnhandledExceptionPolicy.NoticeMessage == Sentence, "The notice sentence is the draft sentence.");
        Require(UnhandledExceptionPolicy.NoticeKindLabel == "エラーの種類: ", "The kind label is the draft label.");

        var secret = @"C:\Users\someone\private-folder\file.bin";
        var text = UnhandledExceptionPolicy.BuildNoticeText(new InvalidOperationException(secret));
        Require(text == Sentence + "\n\nエラーの種類: InvalidOperationException", $"The text is the sentence and the type name only; was: {text}");
        Require(!text.Contains("private-folder", StringComparison.Ordinal) && !text.Contains("at ", StringComparison.Ordinal),
            "The exception's message and stack are not in the text.");

        Require(UnhandledExceptionPolicy.KindName(new TargetInvocationException(new IOException(secret))) == "IOException",
            "A wrapper that only carries another exception is looked through.");
        Require(UnhandledExceptionPolicy.KindName(new AggregateException(new FormatException())) == "FormatException",
            "A task's aggregate of one exception is looked through.");
        Require(UnhandledExceptionPolicy.KindName(new AggregateException(new FormatException(), new IOException())) == "AggregateException",
            "An aggregate of several exceptions keeps its own name.");

        var source = File.ReadAllText(FindSourceFile("src/m3/OperatorShell/UnhandledExceptionPolicy.cs"));
        Require(CountOccurrences(source, "// 下書き。所有者の確認待ち（#465）") >= 3,
            "Each of the new texts carries the draft note (title, sentence, label).");
    }

    private static void SourceRegistersTheThreeEntrances()
    {
        var source = File.ReadAllText(FindSourceFile("src/m3/OperatorShell/App.xaml.cs"));
        Require(source.Contains("DispatcherUnhandledException += OnDispatcherUnhandledException;", StringComparison.Ordinal),
            "App registers DispatcherUnhandledException.");
        Require(source.Contains("TaskScheduler.UnobservedTaskException += OnUnobservedTaskException;", StringComparison.Ordinal),
            "App registers TaskScheduler.UnobservedTaskException.");
        Require(source.Contains("AppDomain.CurrentDomain.UnhandledException += OnAppDomainUnhandledException;", StringComparison.Ordinal),
            "App registers AppDomain.CurrentDomain.UnhandledException.");
        var register = source.IndexOf("RegisterUnhandledExceptionHandlers();", StringComparison.Ordinal);
        var parse = source.IndexOf("ApplicationLaunchOptions.Parse(", StringComparison.Ordinal);
        Require(register >= 0 && parse > register, "The registrations are made in OnStartup before the launch arguments are read.");
        Require(source.Contains("eventArgs.SetObserved();", StringComparison.Ordinal), "An unobserved task exception is observed.");
        Require(source.Contains("eventArgs.Handled = TryReportUnexpected(", StringComparison.Ordinal),
            "The dispatcher entrance takes the exception only when the policy says so.");
    }

    // The mark is set after the one Show in OnStartup, which every route (one camera, two cameras, the WPD route, the composite input and the
    // launcher) ends in; before it nothing is taken, so a failure while the window is made keeps ending the application.
    private static void SourceMarksTheWindowShownAfterShow()
    {
        var app = File.ReadAllText(FindSourceFile("src/m3/OperatorShell/App.xaml.cs"));
        var startupStart = app.IndexOf("protected override void OnStartup(", StringComparison.Ordinal);
        var startupEnd = app.IndexOf("private static readonly UnhandledExceptionPolicy UnhandledPolicy", StringComparison.Ordinal);
        Require(startupStart >= 0 && startupEnd > startupStart, "OnStartup and the catch-all part are found in App.");
        var startup = app.Substring(startupStart, startupEnd - startupStart);

        Require(CountOccurrences(startup, ".Show();") == 1, "OnStartup shows the main window in one place only, so that one mark covers every route.");
        var show = startup.IndexOf("window.Show();", StringComparison.Ordinal);
        var mark = startup.IndexOf("UnhandledPolicy.MarkWindowShown();", StringComparison.Ordinal);
        Require(show >= 0 && mark > show, "The window is marked as shown after Show has returned, not before it.");
        Require(CountOccurrences(app, "MarkWindowShown()") == 1, "The mark is set in one place only.");
        var lastEarlyEnd = startup.LastIndexOf("Shutdown(", StringComparison.Ordinal);
        Require(lastEarlyEnd >= 0 && lastEarlyEnd < show, "Every early end of the start-up comes before the Show, so none of them is marked.");
    }

    // Every entrance that can take an exception goes through TryReportUnexpected, which asks the policy; the policy looks at the mark before it
    // counts anything. The notice is given an owner only when the main window is loaded, visible and enabled.
    private static void SourceEntrancesAskThePolicyThatWatchesTheMark()
    {
        var app = File.ReadAllText(FindSourceFile("src/m3/OperatorShell/App.xaml.cs"));
        var reportStart = app.IndexOf("internal static bool TryReportUnexpected(", StringComparison.Ordinal);
        var reportEnd = app.IndexOf("private static void ShowUnexpectedNotice(", StringComparison.Ordinal);
        Require(reportStart >= 0 && reportEnd > reportStart, "TryReportUnexpected is found in App.");
        var report = app.Substring(reportStart, reportEnd - reportStart);
        Require(report.Contains("UnhandledPolicy.Evaluate(exception)", StringComparison.Ordinal),
            "TryReportUnexpected asks the policy, which is the one that holds the mark.");
        Require(!report.Contains("MarkWindowShown", StringComparison.Ordinal), "TryReportUnexpected never sets the mark.");
        Require(CountOccurrences(app, "Handled = true") == 0, "No entrance takes an exception on its own: they all go through TryReportUnexpected.");

        var policy = File.ReadAllText(FindSourceFile("src/m3/OperatorShell/UnhandledExceptionPolicy.cs"));
        var evaluate = policy.IndexOf("public UnhandledExceptionDecision Evaluate(", StringComparison.Ordinal);
        Require(evaluate >= 0, "Evaluate is found in the policy.");
        var check = policy.IndexOf("!_windowShown", evaluate, StringComparison.Ordinal);
        var enter = policy.IndexOf("lock (_sync)", evaluate, StringComparison.Ordinal);
        var count = policy.IndexOf("_takenAt.Enqueue(", evaluate, StringComparison.Ordinal);
        Require(check > evaluate && check < enter && enter < count, "Evaluate looks at the mark before it counts anything.");

        Require(app.Contains("TryGetNoticeOwner() is { } owner", StringComparison.Ordinal) &&
                app.Contains("MessageBox.Show(owner, text,", StringComparison.Ordinal),
            "The notice is given the main window as its owner when there is one.");
        Require(app.Contains("MainWindow is { IsLoaded: true, IsVisible: true, IsEnabled: true } window", StringComparison.Ordinal),
            "The owner is the main window only when it is loaded, visible and enabled (the close turns it off).");
    }

    private static void SourceWindowsUseTheCatchAll()
    {
        var window = File.ReadAllText(FindSourceFile("src/m3/OperatorShell/MainWindow.xaml.cs"));
        Require(window.Contains("App.TryReportUnexpected(exception, \"main-window-loaded\")", StringComparison.Ordinal),
            "MainWindow.OnLoaded reports an unexpected exception instead of ending the application.");
        Require(window.Contains("App.TryReportUnexpected(exception, \"main-window-closing\")", StringComparison.Ordinal),
            "MainWindow.OnClosing gives the window back when an unexpected exception comes before the Agent is confirmed stopped.");
        Require(window.Contains("App.TryReportUnexpected(exception, \"host-lifetime-monitor-tick\")", StringComparison.Ordinal),
            "The host-lifetime tick reports an unexpected exception once.");
        // The order of the close is unchanged: the sequence (the Agent's stop and its wait) comes before every clean-up step.
        var sequence = window.IndexOf("HardwareDualWindowCloseSequence.RunAsync(", StringComparison.Ordinal);
        var agentStop = window.IndexOf("await ShutdownWpdLiveStageAsync()", StringComparison.Ordinal);
        var firstCleanup = window.IndexOf("await FinishCloseStepAsync(", StringComparison.Ordinal);
        Require(sequence >= 0 && agentStop > sequence && firstCleanup > agentStop,
            "The close sequence, then the Agent's stop, then the clean-up steps, in that order.");
        Require(!window.Contains("Process.Kill", StringComparison.Ordinal) && !window.Contains(".Kill(", StringComparison.Ordinal),
            "The window never ends the Agent by force.");
    }

    private static int CountOccurrences(string text, string value)
    {
        var count = 0;
        for (var at = text.IndexOf(value, StringComparison.Ordinal); at >= 0; at = text.IndexOf(value, at + value.Length, StringComparison.Ordinal))
        {
            count++;
        }

        return count;
    }

    private static string FindSourceFile(string relativePath)
    {
        for (var directory = new DirectoryInfo(AppContext.BaseDirectory); directory is not null; directory = directory.Parent)
        {
            var candidate = Path.Combine(directory.FullName, relativePath);
            if (File.Exists(candidate))
            {
                return candidate;
            }
        }

        throw new FileNotFoundException($"{relativePath} was not found above {AppContext.BaseDirectory}.");
    }

    private static void Require(bool condition, string message)
    {
        if (!condition)
        {
            throw new InvalidOperationException(message);
        }
    }
}
