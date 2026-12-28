using System.IO;
using System.Security.Cryptography;
using System.Text.Json;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The hand adjustment of the result screen (#445, T11). The screen reads the Agent's answer about once a second and forwards the presses of a
// person; the sentences, the amount and what may be pressed are the Agent's. A version of the composite that the Agent has made again from
// the saved photos is checked like the first one before it is shown, the output writes the version on the screen, and nothing that changes
// or leaves the result can be pressed while the Agent makes the composite again. The sentences used below are placeholders: what is
// compared is that the screen shows the Agent's text as it came, not what the text says.
internal static partial class WpdCaptureStageContracts
{
    // The whole group, called from RunWindowAsync with one line.
    private static async Task ResultAdjustAllAsync()
    {
        await ResultAdjustShowsOnlyTheAnswerOfTheShownVersionAsync();
        await ResultAdjustScopeNoteIsTakenByPositionAsync();
        await ResultAdjustPressesBeforeARefusalAreSentOnceAndCountedByTheAgentAsync();
        await ResultAdjustPressesFollowTheAnswerAsync();
        await ResultAdjustKeepFollowsTheAnswerAsync();
        await ResultAdjustIsReadAboutOncePerSecondAsync();
        await ResultAdjustNewVersionIsCheckedBeforeItIsShownAsync();
        await ResultAdjustOutputIsTheShownVersionAsync();
        await ResultAdjustRemakingHoldsOutputAndRetakeAsync();
        await ResultAdjustRemakingHoldsExportAsync();
        await ResultAdjustAnAgentWithoutThePartShowsNothingAsync();
        await ResultAdjustNextCaptureStartsOverAsync();
        await ResultAdjustNothingIsWrittenWhileANewVersionIsCheckedAsync();
        await ResultAdjustTheCheckAloneHoldsOutputAsync();
        await ResultAdjustANewVersionDuringAPressAsync();
        await ResultAdjustAnswerAheadOfTheScreenHoldsOutputAsync();
        await ResultAdjustWindowAsync();
    }

    // A press made directly, without the command's check: what a press that came between the check and its execution would do.
    private static Task AdjustPressDirectlyAsync(WpdCaptureStageViewModel stage, string method) =>
        (Task)typeof(WpdCaptureStageViewModel)
            .GetMethod(method, System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)!
            .Invoke(stage, null)!;

    private sealed class AdjustClock
    {
        public DateTimeOffset Now { get; set; } = new(2026, 12, 10, 0, 0, 0, TimeSpan.Zero);
    }

    // A client that has the hand adjustment. Nothing set: the Agent has none and refuses the read as unsupported. The preview of #446 adds
    // its own part to it (PreviewFake).
    private class AdjustFake : FakeClient, IWpdResultAdjustClient
    {
        public WpdV3ResultAdjust? Answer { get; set; }
        public int AdjustReads { get; private set; }
        public List<WpdV3AdjustResultPress> AdjustPresses { get; } = [];
        public Func<WpdV3AdjustResultPress, WpdV3Refusal?>? OnAdjustPress { get; set; }

        // Called after a press that the Agent took, so that a test can change the answer as the Agent would.
        public Action<WpdV3AdjustResultPress>? AfterAdjustPress { get; set; }

        // When set, a press is answered only after the test completes it, so that a press can be under way at a chosen moment.
        public TaskCompletionSource? HoldPress { get; set; }

        public Task<WpdV3Reply<WpdV3ResultAdjust>> ReadResultAdjustAsync(CancellationToken cancellationToken = default)
        {
            AdjustReads++;
            return Task.FromResult(Answer is { } answer
                ? WpdV3Reply<WpdV3ResultAdjust>.Accepted(answer)
                : WpdV3Reply<WpdV3ResultAdjust>.Refused(AfUnsupported()));
        }

        public async Task<WpdV3Reply<WpdV3PressResult>> AdjustResultAsync(WpdV3AdjustResultPress press, CancellationToken cancellationToken = default)
        {
            AdjustPresses.Add(press);
            if (HoldPress is { } hold)
                await hold.Task;
            if (OnAdjustPress?.Invoke(press) is { } refusal)
                return WpdV3Reply<WpdV3PressResult>.Refused(refusal);
            AfterAdjustPress?.Invoke(press);
            return WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult
                { Press = WpdV3Press.AdjustResult, PressId = "test-press", AdjustResult = press });
        }
    }

    // A stage on a fake Agent that has accepted the hello and may act, with the first version of a capture result written where the checks look
    // for it. The clock is the test's own.
    private static (WpdCaptureStageViewModel Stage, DirectoryInfo Root, AdjustClock Clock, WpdV3StateResult First) AdjustStage(
        FakeClient client, Func<byte[], System.Windows.Media.ImageSource?>? decoder = null)
    {
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-result-adjust-");
        var clock = new AdjustClock();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, decoder ?? PictureOf,
            new WpdLiveStageOptions { RunPollLoop = false, UtcNow = () => clock.Now });
        stage.SetScreenAllowsActions(true);
        // The result of these tests is not output when it is put away, by the retake or by closing the window, so the screen asks once (#451).
        // The person answers yes; what the asking itself checks is in the contracts of putting a result away.
        stage.Confirm = _ => true;
        var first = WriteEvidence(root.FullName, State("state-capture-composite-warning"), out _);
        return (stage, root, clock, first);
    }

    // The same capture with a composite made again from the saved photos: version `revision`, in its own folder. The state declares the length
    // and the digest of `declared`; `written` is what is on the disk (the same bytes unless a test wants a file that does not match).
    private static WpdV3StateResult AdjustRemade(string root, WpdV3StateResult first, int revision, byte[] declared, byte[]? written = null)
    {
        var result = first.Capture.Result!;
        var folder = Path.Combine(root, "A0CameraStitcher", "operator-wpd", "pairs", result.RunId, $"review-r{revision:D4}");
        Directory.CreateDirectory(folder);
        File.WriteAllBytes(Path.Combine(folder, "uncalibrated-review.jpg"), written ?? declared);
        var images = result.Images.Select(image => image.Role == WpdV3ImageRole.Composite
            ? image with { Bytes = declared.Length, Sha256 = Convert.ToHexString(SHA256.HashData(declared)) }
            : image).ToArray();
        return first with { Capture = first.Capture with { Result = result with { Revision = revision, Images = images } } };
    }

    // The Agent's answer for a result: its run and version, the permissions given, and the sentences as placeholders.
    private static WpdV3ResultAdjust AdjustAnswerFor(WpdV3CaptureResult shown, int serial = 1, bool available = true,
        WpdV3ResultAdjustStatus status = WpdV3ResultAdjustStatus.Idle, bool step = true, bool reset = true, bool remake = true,
        string entered = "entered-0", IReadOnlyList<string>? rows = null, bool keep = false) => new()
    {
        RunId = shown.RunId,
        Revision = shown.Revision ?? 1,
        Available = available,
        Status = status,
        AdjustSerial = serial,
        Entered = entered,
        // The order the Agent writes for an offered answer: the heading, the sentence of what the adjustment is used for, then the rest (#456).
        Rows = rows ?? new[] { "row-heading", "row-scope", "row-detail" },
        Allowed = new WpdV3ResultAdjustAllowed { Step = step, Reset = reset, Remake = remake, Keep = keep },
    };

    private static async Task AdjustPollAfterAsync(AdjustClock clock, TimeSpan wait, FakeClient client,
        WpdCaptureStageViewModel stage, WpdV3StateResult state)
    {
        clock.Now += wait;
        await OnePollAsync(client, stage, state);
    }

    // The records of the review store, read as they are on the disk: the result identity, the state, the version of the format, the revision.
    private static List<(string ResultId, string State, int Version, int? Revision)> AdjustRecordsOf(string root)
    {
        var folder = Path.Combine(root, "A0CameraStitcher", "operator-wpd-review");
        var records = new List<(string ResultId, string State, int Version, int? Revision)>();
        foreach (var path in Directory.EnumerateFiles(folder, "*.json"))
        {
            using var document = JsonDocument.Parse(File.ReadAllBytes(path));
            var element = document.RootElement;
            int? revision = null;
            if (element.TryGetProperty("revision", out var number))
                revision = number.GetInt32();
            records.Add((element.GetProperty("resultId").GetString()!, element.GetProperty("state").GetString()!,
                element.GetProperty("version").GetInt32(), revision));
        }

        return records;
    }

    // Only the answer that names the run and the version on the screen is shown. What is in it is shown as it came.
    private static async Task ResultAdjustShowsOnlyTheAnswerOfTheShownVersionAsync()
    {
        var client = new AdjustFake();
        var (stage, root, clock, first) = AdjustStage(client);
        try
        {
            var shown = first.Capture.Result!;
            await stage.ApplyStateAsync(first);
            Check.False(stage.IsAdjustVisible, "Nothing is shown before the Agent has answered.");

            var answer = AdjustAnswerFor(shown, serial: 3, entered: "entered-3", keep: true);
            client.Answer = answer;
            await OnePollAsync(client, stage, first);
            Check.True(stage.IsAdjustVisible && stage.IsAdjustOffered && !stage.IsAdjustNotOffered, "The answer of the shown version is shown.");
            Check.Equal("row-heading", stage.AdjustHeading);
            Check.Equal("row-scope", stage.AdjustScopeNote);
            Check.True(stage.HasAdjustScopeNote, "The second sentence is shown as the note of what the adjustment is used for.");
            Check.True(stage.AdjustDetailRows.SequenceEqual(new[] { "row-detail" }), "The other sentences are the Agent's, as they came.");
            Check.Equal("entered-3", stage.AdjustEntered);
            Check.True(stage.HasAdjustEntered, "The entered amount is shown when the Agent gives one.");
            Check.False(stage.IsAdjustExpanded, "The part is folded while nothing is under way.");
            Check.False(stage.IsAdjustRemaking, "An idle answer is not a remake.");

            // An answer for another run, another version or no result is not the answer of this screen.
            foreach (var other in new[]
            {
                answer with { RunId = "run-111-9" },
                answer with { Revision = 2 },
                answer with { RunId = null, Revision = null },
            })
            {
                client.Answer = other;
                await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
                Check.False(stage.IsAdjustVisible || stage.IsAdjustOffered, "An answer about another result or version is not shown.");
                Check.Equal(string.Empty, stage.AdjustHeading);
                Check.False(stage.AdjustStepCommand.CanExecute("Left") || stage.AdjustResetCommand.CanExecute(null) ||
                    stage.AdjustRemakeCommand.CanExecute(null) || stage.AdjustKeepCommand.CanExecute(null),
                    "Nothing can be pressed on an answer about another result or version.");
            }

            // An answer that says the adjustment is not offered shows the Agent's sentences and no control.
            client.Answer = answer with
            {
                Available = false,
                Rows = new[] { "row-why" },
                Allowed = new WpdV3ResultAdjustAllowed { Step = false, Reset = false, Remake = false, Keep = false },
            };
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.True(stage.IsAdjustVisible && !stage.IsAdjustOffered && stage.IsAdjustNotOffered, "A reason without controls is shown.");
            Check.True(stage.AdjustNotOfferedRows.SequenceEqual(new[] { "row-why" }), "The reason is the Agent's sentence.");
            Check.Equal(string.Empty, stage.AdjustHeading);
            Check.False(stage.AdjustStepCommand.CanExecute("Left") || stage.AdjustResetCommand.CanExecute(null) ||
                stage.AdjustRemakeCommand.CanExecute(null) || stage.AdjustKeepCommand.CanExecute(null),
                "Nothing can be pressed when the Agent does not offer the adjustment.");

            // An answer with no sentence at all shows nothing.
            client.Answer = answer with
            {
                Available = false,
                Rows = Array.Empty<string>(),
                Allowed = new WpdV3ResultAdjustAllowed { Step = false, Reset = false, Remake = false, Keep = false },
            };
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.False(stage.IsAdjustVisible, "An unavailable answer without a sentence shows nothing.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust only the answer of the shown version is shown, as it came");
    }

    // The order of the rows of an offered answer is the Agent's own, and the rows carry no kind, so the screen takes them by position only
    // (#456): the first is the heading, the second the note of what the adjustment is used for, the rest are the other sentences. The text
    // is never compared. An answer that gives only the heading (an Agent that does not write the note) is shown without a note. An answer
    // that is not offered has no note, whatever its rows.
    private static async Task ResultAdjustScopeNoteIsTakenByPositionAsync()
    {
        var client = new AdjustFake();
        var (stage, root, clock, first) = AdjustStage(client);
        try
        {
            var shown = first.Capture.Result!;
            await stage.ApplyStateAsync(first);

            // The rows an Agent writes while a check runs: the heading, the note, the sentence of the check.
            client.Answer = AdjustAnswerFor(shown, serial: 1, rows: new[] { "any-1", "any-2", "any-3", "any-4" });
            await OnePollAsync(client, stage, first);
            Check.Equal("any-1", stage.AdjustHeading);
            Check.Equal("any-2", stage.AdjustScopeNote);
            Check.True(stage.AdjustDetailRows.SequenceEqual(new[] { "any-3", "any-4" }),
                "The rows from the third on are the other sentences, in the order they came.");

            // The heading and the note alone: no other sentence.
            client.Answer = AdjustAnswerFor(shown, serial: 2, rows: new[] { "any-1", "any-2" });
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.True(stage.HasAdjustScopeNote && stage.AdjustScopeNote == "any-2" && stage.AdjustDetailRows.Count == 0,
                "A note with no other sentence leaves the rest empty.");

            // An older Agent that gives only the heading: it is shown, with no note and no other sentence.
            client.Answer = AdjustAnswerFor(shown, serial: 3, rows: new[] { "any-1" });
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.True(stage.IsAdjustVisible && stage.IsAdjustOffered && stage.AdjustHeading == "any-1", "A heading alone is shown.");
            Check.False(stage.HasAdjustScopeNote, "An answer with only the heading has no note.");
            Check.Equal(string.Empty, stage.AdjustScopeNote);
            Check.Equal(0, stage.AdjustDetailRows.Count);

            // An answer with no row at all, offered: no heading, no note, nothing to show.
            client.Answer = AdjustAnswerFor(shown, serial: 4, rows: Array.Empty<string>());
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.True(stage.AdjustHeading.Length == 0 && !stage.HasAdjustScopeNote && stage.AdjustDetailRows.Count == 0,
                "An offered answer without a row has no heading, no note and no other sentence.");

            // An answer that is not offered shows its sentences as the reason, and none of them is a note.
            client.Answer = AdjustAnswerFor(shown, serial: 5, available: false, step: false, reset: false, remake: false,
                rows: new[] { "why-1", "why-2" });
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.True(stage.IsAdjustNotOffered && !stage.HasAdjustScopeNote && stage.AdjustNotOfferedRows.SequenceEqual(new[] { "why-1", "why-2" }),
                "The reason of an answer that is not offered is all of its rows and has no note.");

            // The note goes with the answer: when the answer of the same shape comes again with another second sentence, the new one is shown.
            client.Answer = AdjustAnswerFor(shown, serial: 6, rows: new[] { "any-1", "any-2b", "any-3" });
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.Equal("any-2b", stage.AdjustScopeNote);

            // A result put away takes the note with it.
            stage.RetakeCommand.Execute(null);
            Check.False(stage.HasAdjustScopeNote || stage.IsAdjustVisible, "Nothing of the adjustment is left once the result is put away.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust the note of what the adjustment is used for is taken by its place");
    }

    // Q11. The number of presses that were not entered after a refusal is the Agent's: the screen sends every press it takes once, in the
    // order pressed, each naming the serial of the answer that was on the screen when the person pressed it, and shows the Agent's answer as
    // it comes. The screen decides nothing about the count and re-sends nothing. A press is counted once: it was pressed (a), sent (b) and
    // counted by the Agent as one of the dropped, or it was not taken by the screen (c, beyond the queue) and is never sent.
    // The fake Agent of the first two parts has the Agent's rule: a step that names an answer older than the one that carries its refusal is
    // dropped and counted in the sentence (a placeholder with the number); the third part is an Agent without the rule.
    private static async Task ResultAdjustPressesBeforeARefusalAreSentOnceAndCountedByTheAgentAsync()
    {
        var client = new AdjustFake();
        var (stage, root, clock, first) = AdjustStage(client);
        try
        {
            var shown = first.Capture.Result!;
            await stage.ApplyStateAsync(first);
            client.Answer = AdjustAnswerFor(shown, serial: 5);
            await OnePollAsync(client, stage, first);
            stage.StepSize = WpdV3StepSize.Fine;

            var refusedAt = 0;
            var dropped = 0;
            WpdV3ResultAdjust Refusal(int serial) => AdjustAnswerFor(shown, serial: serial, rows: new[] { "row-heading", "row-scope", $"refused-{dropped}" });
            client.AfterAdjustPress = press =>
            {
                if (refusedAt == 0)
                {
                    refusedAt = press.SeenAdjustSerial + 1;
                    client.Answer = Refusal(refusedAt);
                }
                else if (press.SeenAdjustSerial < refusedAt)
                {
                    dropped++;
                    client.Answer = Refusal(client.Answer!.AdjustSerial + 1);
                }
            };

            // (a) Four presses while the first is being sent: the first is refused, the three behind it were pressed before the refusal.
            var hold = new TaskCompletionSource();
            client.HoldPress = hold;
            stage.AdjustStepCommand.Execute("Left");
            await OneSettleAsync();
            stage.AdjustStepCommand.Execute("Right");
            stage.AdjustStepCommand.Execute("Up");
            stage.AdjustStepCommand.Execute("Down");
            await OneSettleAsync();
            Check.Equal(3, stage.PendingStepClicks);
            hold.SetResult();
            await OneSettleAsync();
            Check.Equal(4, client.AdjustPresses.Count);
            Check.True(client.AdjustPresses.Select(press => press.SeenAdjustSerial).SequenceEqual(new[] { 5, 5, 5, 5 }),
                "Every press names the answer that was on the screen when it was pressed, so the Agent can tell the ones before its refusal.");
            Check.True(client.AdjustPresses.Select(press => press.Direction).SequenceEqual(new WpdV3StepDirection?[]
                { WpdV3StepDirection.Left, WpdV3StepDirection.Right, WpdV3StepDirection.Up, WpdV3StepDirection.Down }),
                "Each is sent once, in the order pressed; none is sent again.");
            Check.Equal(0, stage.PendingStepClicks);
            Check.True(stage.AdjustDetailRows.SequenceEqual(new[] { "refused-3" }), "The number shown is the Agent's own count, as it came.");
            Check.Equal(4 - 1, dropped);

            // A press on the answer that carries the refusal is a new press for the Agent: it is not one of the dropped.
            client.HoldPress = null;
            var before = client.AdjustPresses.Count;
            stage.AdjustStepCommand.Execute("Left");
            await OneSettleAsync();
            Check.True(client.AdjustPresses.Count == before + 1 && client.AdjustPresses[^1].SeenAdjustSerial >= refusedAt,
                "A press after the refusal was on the screen names an answer from the refusal on.");
            Check.Equal(3, dropped);

            // (c) Beyond the queue the screen does not take the press, so it is sent to nobody and counted by nobody: pressed = sent + not taken.
            refusedAt = 0;
            dropped = 0;
            client.Answer = AdjustAnswerFor(shown, serial: 40);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            hold = new TaskCompletionSource();
            client.HoldPress = hold;
            before = client.AdjustPresses.Count;
            var pressed = 0;
            stage.AdjustStepCommand.Execute("Left");
            pressed++;
            await OneSettleAsync();
            for (var press = 0; press < WpdCaptureStageViewModel.StepClickQueueMax + 3; press++)
            {
                stage.AdjustStepCommand.Execute("Right");
                pressed++;
            }

            var notTaken = pressed - 1 - stage.PendingStepClicks;
            Check.Equal(3, notTaken);
            hold.SetResult();
            await OneSettleAsync();
            var sent = client.AdjustPresses.Count - before;
            Check.Equal(1 + WpdCaptureStageViewModel.StepClickQueueMax, sent);
            Check.Equal(pressed, sent + notTaken);
            Check.True(stage.AdjustDetailRows.SequenceEqual(new[] { $"refused-{WpdCaptureStageViewModel.StepClickQueueMax}" }) &&
                dropped == sent - 1, "The number shown is what the Agent dropped from what was sent, and the screen added none of its own.");

            // An Agent that does not drop a step because of the serial it names (an older one): every press is sent once, in order, and the
            // sentence is whatever that Agent writes. Today's behaviour is kept.
            client.AfterAdjustPress = _ => client.Answer = client.Answer! with { AdjustSerial = client.Answer.AdjustSerial + 1, Rows = new[] { "row-heading", "row-scope", "old-agent-row" } };
            client.Answer = AdjustAnswerFor(shown, serial: 90);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            hold = new TaskCompletionSource();
            client.HoldPress = hold;
            before = client.AdjustPresses.Count;
            stage.AdjustStepCommand.Execute("Left");
            await OneSettleAsync();
            stage.AdjustStepCommand.Execute("Right");
            stage.AdjustStepCommand.Execute("Up");
            hold.SetResult();
            await OneSettleAsync();
            Check.True(client.AdjustPresses.Skip(before).Select(press => press.Direction).SequenceEqual(new WpdV3StepDirection?[]
                { WpdV3StepDirection.Left, WpdV3StepDirection.Right, WpdV3StepDirection.Up }), "An older Agent is sent each press once, in order.");
            Check.True(stage.AdjustDetailRows.SequenceEqual(new[] { "old-agent-row" }), "Its sentences are shown as they come.");
        }
        finally
        {
            client.HoldPress = null;
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust presses before a refusal are sent once and counted by the Agent");
    }

    // The buttons follow the Agent's allowed. One press of a person sends one request with the run and the serial of the answer on the
    // screen, and the answer is read again at once. Nothing is sent again.
    private static async Task ResultAdjustPressesFollowTheAnswerAsync()
    {
        var client = new AdjustFake();
        var (stage, root, clock, first) = AdjustStage(client);
        try
        {
            var shown = first.Capture.Result!;
            await stage.ApplyStateAsync(first);
            client.Answer = AdjustAnswerFor(shown, serial: 5, step: true, reset: false, remake: false);
            await OnePollAsync(client, stage, first);
            Check.True(stage.AdjustStepCommand.CanExecute("Left"), "A step can be pressed while the Agent allows it.");
            Check.False(stage.AdjustStepCommand.CanExecute("Sideways"), "A direction that is not one of the six is not taken.");
            Check.False(stage.AdjustResetCommand.CanExecute(null), "The reset follows the Agent's allowed.");
            Check.False(stage.AdjustRemakeCommand.CanExecute(null), "The remake follows the Agent's allowed.");
            stage.AdjustResetCommand.Execute(null);
            stage.AdjustRemakeCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(0, client.AdjustPresses.Count);

            // One step: the direction of the button and the size picked on the screen. The Agent's next answer is read in the same hold.
            stage.StepSize = WpdV3StepSize.Fine;
            client.AfterAdjustPress = press => client.Answer = AdjustAnswerFor(shown, serial: press.SeenAdjustSerial + 1, step: true,
                reset: true, remake: true, entered: "entered-after-step");
            var readsBefore = client.AdjustReads;
            stage.AdjustStepCommand.Execute("Left");
            await OneSettleAsync();
            var step = client.AdjustPresses.Single();
            Check.True(step.Action == WpdV3ResultAdjustAction.Step && step.RunId == shown.RunId && step.SeenAdjustSerial == 5 &&
                step.Direction == WpdV3StepDirection.Left && step.Size == stage.StepSize,
                "A step carries the run and the serial of the answer on the screen, the direction and the size.");
            Check.Equal(readsBefore + 1, client.AdjustReads);
            Check.Equal("entered-after-step", stage.AdjustEntered);
            Check.True(stage.AdjustResetCommand.CanExecute(null) && stage.AdjustRemakeCommand.CanExecute(null),
                "The permissions on the screen are the ones after the press.");

            // The reset and the remake carry no direction and no size, and the serial of the answer now on the screen.
            client.AfterAdjustPress = null;
            stage.AdjustResetCommand.Execute(null);
            await OneSettleAsync();
            stage.AdjustRemakeCommand.Execute(null);
            await OneSettleAsync();
            Check.Equal(3, client.AdjustPresses.Count);
            var reset = client.AdjustPresses[1];
            var remake = client.AdjustPresses[2];
            Check.True(reset.Action == WpdV3ResultAdjustAction.Reset && remake.Action == WpdV3ResultAdjustAction.Remake,
                "The reset and the remake are their own presses.");
            Check.True(reset.RunId == shown.RunId && reset.SeenAdjustSerial == 6 && remake.RunId == shown.RunId && remake.SeenAdjustSerial == 6,
                "They carry the run and the serial of the answer on the screen.");
            Check.True(reset.Direction is null && reset.Size is null && remake.Direction is null && remake.Size is null,
                "A press that is not a step carries no direction and no size.");

            // A press the Agent refuses is sent once. It is not sent again by the screen, and the answer is read again.
            client.OnAdjustPress = _ => OnePressNotAllowed("seenSerialChanged", "refusal-text");
            var readsBeforeRefusal = client.AdjustReads;
            stage.AdjustStepCommand.Execute("Right");
            await OneSettleAsync();
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.Equal(4, client.AdjustPresses.Count);
            Check.True(client.AdjustReads > readsBeforeRefusal, "The answer is read again after a refused press.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust the presses follow the Agent's allowed and carry the answer's run and serial");
    }

    // The keep (#471) follows allowed.keep alone. One press sends one keep with the run and the serial of the answer on the screen, with no
    // direction and no size. What came of it is the Agent's sentence; the screen makes none and sends nothing again.
    private static async Task ResultAdjustKeepFollowsTheAnswerAsync()
    {
        var client = new AdjustFake();
        var (stage, root, clock, first) = AdjustStage(client);
        try
        {
            var shown = first.Capture.Result!;
            await stage.ApplyStateAsync(first);
            client.Answer = AdjustAnswerFor(shown, serial: 5);
            await OnePollAsync(client, stage, first);
            Check.False(stage.AdjustKeepCommand.CanExecute(null), "The keep is off while the Agent does not allow it, whatever else it allows.");
            stage.AdjustKeepCommand.Execute(null);
            await OneSettleAsync();
            await AdjustPressDirectlyAsync(stage, "AdjustKeepAsync");
            Check.Equal(0, client.AdjustPresses.Count);

            client.Answer = AdjustAnswerFor(shown, serial: 6, step: false, reset: false, remake: false, keep: true);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.True(stage.AdjustKeepCommand.CanExecute(null), "The keep can be pressed while the Agent allows it.");
            client.AfterAdjustPress = _ => client.Answer = AdjustAnswerFor(shown, serial: 6, step: false, reset: false, remake: false,
                rows: new[] { "row-heading", "row-scope", "row-keeping" });
            var readsBefore = client.AdjustReads;
            stage.AdjustKeepCommand.Execute(null);
            await OneSettleAsync();
            var keep = client.AdjustPresses.Single();
            Check.True(keep.Action == WpdV3ResultAdjustAction.Keep && keep.RunId == shown.RunId && keep.SeenAdjustSerial == 6 &&
                keep.Direction is null && keep.Size is null, "The keep carries the run and the serial of the answer, and nothing of a step.");
            Check.Equal(readsBefore + 1, client.AdjustReads);
            Check.True(stage.AdjustDetailRows.SequenceEqual(new[] { "row-keeping" }), "What the press does is said by the Agent.");
            Check.False(stage.AdjustKeepCommand.CanExecute(null), "The keep is off again when the Agent says so.");

            // A refused keep is sent once.
            client.AfterAdjustPress = null;
            client.OnAdjustPress = _ => OnePressNotAllowed("seenSerialChanged", "refusal-text");
            client.Answer = AdjustAnswerFor(shown, serial: 7, keep: true);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            stage.AdjustKeepCommand.Execute(null);
            await OneSettleAsync();
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.Equal(2, client.AdjustPresses.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust the keep follows allowed.keep and sends one press");
    }

    // About once a second, not at every pass of the poll.
    private static async Task ResultAdjustIsReadAboutOncePerSecondAsync()
    {
        var client = new AdjustFake();
        var (stage, root, clock, first) = AdjustStage(client);
        try
        {
            await stage.ApplyStateAsync(first);
            client.Answer = AdjustAnswerFor(first.Capture.Result!);
            await OnePollAsync(client, stage, first);
            Check.Equal(1, client.AdjustReads);
            await OnePollAsync(client, stage, first);
            Check.Equal(1, client.AdjustReads);
            await AdjustPollAfterAsync(clock, TimeSpan.FromMilliseconds(999), client, stage, first);
            Check.Equal(1, client.AdjustReads);
            await AdjustPollAfterAsync(clock, TimeSpan.FromMilliseconds(1), client, stage, first);
            Check.Equal(2, client.AdjustReads);
            await OnePollAsync(client, stage, first);
            Check.Equal(2, client.AdjustReads);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust the answer is read about once a second");
    }

    // A version that the Agent made again is checked (its file, its length and its digest) before anything of it is shown. One that cannot be
    // checked leaves the version on the screen whole, says so, and is not tried again at every pass.
    private static async Task ResultAdjustNewVersionIsCheckedBeforeItIsShownAsync()
    {
        var client = new AdjustFake();
        var decoded = new List<byte[]>();
        var (stage, root, clock, first) = AdjustStage(client, bytes =>
        {
            decoded.Add(bytes);
            return PictureOf(bytes);
        });
        try
        {
            await stage.ApplyStateAsync(first);
            Check.True(stage.ResultImage is not null, "The first version is shown.");

            byte[] two = [0xff, 0xd8, 7, 0xff, 0xd9];
            var second = AdjustRemade(root.FullName, first, 2, two);
            client.Answer = AdjustAnswerFor(second.Capture.Result!, serial: 2, entered: "entered-2");
            var decodedBefore = decoded.Count;
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, second);
            Check.True(decoded.Count > decodedBefore && decoded[^1].SequenceEqual(two), "The version that was checked is the one that is decoded and shown.");
            Check.Equal(string.Empty, stage.Notice);
            Check.True(stage.IsAdjustVisible && stage.AdjustEntered == "entered-2", "The answer of the new version is shown with it.");
            var shownTwo = stage.ResultImage;

            // A file that is not what the Agent declared: nothing of the new version is taken.
            byte[] three = [0xff, 0xd8, 8, 0xff, 0xd9];
            byte[] wrong = [0xff, 0xd8, 9, 0xff, 0xd9];
            var third = AdjustRemade(root.FullName, first, 3, three, wrong);
            client.Answer = AdjustAnswerFor(third.Capture.Result!, serial: 3, entered: "entered-3");
            var decodedAfterTwo = decoded.Count;
            // The check of a new version is tried at the first read and at the two reads after it (#453). Until the third one fails the
            // version is only late: nothing of it is taken and nothing is said yet.
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, third);
            Check.Equal(decodedAfterTwo, decoded.Count);
            Check.True(ReferenceEquals(shownTwo, stage.ResultImage), "The version on the screen stays whole at the first failed check.");
            Check.Equal(string.Empty, stage.Notice);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, third);
            Check.Equal(decodedAfterTwo, decoded.Count);
            Check.True(ReferenceEquals(shownTwo, stage.ResultImage), "The version on the screen stays whole at the second failed check.");
            Check.Equal(string.Empty, stage.Notice);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, third);
            Check.Equal(decodedAfterTwo, decoded.Count);
            Check.True(ReferenceEquals(shownTwo, stage.ResultImage), "The version on the screen stays whole.");
            Check.True(stage.Notice.Length > 0, "A version that cannot be checked is said so.");
            Check.False(stage.IsAdjustVisible, "The answer of a version that is not on the screen is not shown with the one that is.");
            Check.True(stage.OutputCommand.CanExecute(null), "The version on the screen can still be written.");

            // The file is mended. The version that was refused after its three checks is not tried again by the poll.
            File.WriteAllBytes(Path.Combine(root.FullName, "A0CameraStitcher", "operator-wpd", "pairs", first.Capture.Result!.RunId,
                "review-r0003", "uncalibrated-review.jpg"), three);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, third);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, third);
            Check.Equal(decodedAfterTwo, decoded.Count);
            Check.True(ReferenceEquals(shownTwo, stage.ResultImage), "A refused version is not tried again at every pass.");

            // The next version the Agent makes is checked on its own.
            byte[] four = [0xff, 0xd8, 10, 0xff, 0xd9];
            var fourth = AdjustRemade(root.FullName, first, 4, four);
            client.Answer = AdjustAnswerFor(fourth.Capture.Result!, serial: 4, entered: "entered-4");
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, fourth);
            Check.True(decoded[^1].SequenceEqual(four), "The next version is checked and shown.");
            Check.Equal(string.Empty, stage.Notice);
            Check.True(stage.IsAdjustVisible && stage.AdjustEntered == "entered-4", "The answer of the version on the screen is shown with it.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust a new version is checked again before it is shown; one that fails leaves the old one whole");
    }

    // The output writes the version on the screen. The record of the earlier version is never replaced and stays as it was.
    private static async Task ResultAdjustOutputIsTheShownVersionAsync()
    {
        var client = new AdjustFake();
        var (stage, root, clock, first) = AdjustStage(client);
        try
        {
            await stage.ApplyStateAsync(first);
            var runId = first.Capture.Result!.RunId;
            byte[] two = [0xff, 0xd8, 7, 0xff, 0xd9];
            var second = AdjustRemade(root.FullName, first, 2, two);
            client.Answer = AdjustAnswerFor(second.Capture.Result!, serial: 2);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, second);
            Check.True(stage.OutputCommand.CanExecute(null), "The version on the screen can be written.");

            var destination = Path.Combine(root.FullName, "operator-copy.jpg");
            stage.ChooseExportFile = () => destination;
            await ((AsyncRelayCommand)stage.OutputCommand).ExecuteAsync(null);
            await ((AsyncRelayCommand)stage.ExportCommand).ExecuteAsync(null);
            Check.True(File.ReadAllBytes(destination).SequenceEqual(two), "The file written is the version on the screen.");

            var records = AdjustRecordsOf(root.FullName);
            Check.Equal(2, records.Count);
            var firstRecord = records.Single(record => record.ResultId == runId);
            var secondRecord = records.Single(record => record.ResultId == $"{runId}-r0002");
            Check.True(firstRecord.State == "Pending" && firstRecord.Version == 2 && firstRecord.Revision is null,
                "The record of the first version stays as it was.");
            Check.True(secondRecord.State == "Accepted" && secondRecord.Version == 3 && secondRecord.Revision == 2,
                "The record of the version on the screen is its own, and it is the one that was accepted.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust the output writes the shown version and leaves the earlier record as it was");
    }

    // While the Agent makes the composite again, nothing that writes or puts away the result can be pressed.
    private static async Task ResultAdjustRemakingHoldsOutputAndRetakeAsync()
    {
        var client = new AdjustFake();
        var (stage, root, clock, first) = AdjustStage(client);
        try
        {
            var shown = first.Capture.Result!;
            await stage.ApplyStateAsync(first);
            client.Answer = AdjustAnswerFor(shown);
            await OnePollAsync(client, stage, first);
            Check.True(stage.OutputCommand.CanExecute(null) && stage.RetakeCommand.CanExecute(null), "Both can be pressed while nothing is under way.");
            Check.False(stage.IsAdjustExpanded, "The part is folded while nothing is under way.");

            client.Answer = AdjustAnswerFor(shown, serial: 2, status: WpdV3ResultAdjustStatus.Remaking, step: false, reset: false, remake: false);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.True(stage.IsAdjustRemaking, "A remake under way is known from the Agent's answer.");
            Check.False(stage.OutputCommand.CanExecute(null), "The output cannot be pressed while the Agent makes the composite again.");
            Check.False(stage.RetakeCommand.CanExecute(null), "The retake cannot be pressed while the Agent makes the composite again.");
            Check.True(stage.IsAdjustExpanded, "The part is open while a remake is under way.");
            stage.RetakeCommand.Execute(null);
            Check.True(stage.IsResultPanelVisible, "A retake that is pressed anyway puts nothing away.");

            // The answer of another run does not hold them.
            client.Answer = AdjustAnswerFor(shown, serial: 3, status: WpdV3ResultAdjustStatus.Remaking) with { RunId = "run-111-9" };
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.False(stage.IsAdjustRemaking, "A remake of another run does not hold this result.");
            Check.True(stage.OutputCommand.CanExecute(null) && stage.RetakeCommand.CanExecute(null),
                "Output and retake follow the result on the screen.");

            // A failed remake opens the part and holds nothing.
            client.Answer = AdjustAnswerFor(shown, serial: 4, status: WpdV3ResultAdjustStatus.Failed, rows: new[] { "row-heading", "row-scope", "row-failed" });
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.True(stage.IsAdjustExpanded && !stage.IsAdjustRemaking, "A failure opens the part and holds nothing.");
            Check.True(stage.AdjustDetailRows.SequenceEqual(new[] { "row-failed" }), "The failure is the Agent's sentence.");
            Check.True(stage.OutputCommand.CanExecute(null) && stage.RetakeCommand.CanExecute(null), "After a failure the result can be written or put away.");

            // Idle again, and the retake goes through.
            client.Answer = AdjustAnswerFor(shown, serial: 5);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            stage.RetakeCommand.Execute(null);
            Check.False(stage.IsResultPanelVisible, "The retake puts the result away when nothing is under way.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust output and retake cannot be pressed while the composite is made again");
    }

    // While the Agent makes the composite again, the save into a file cannot be pressed either (#456). It can be pressed again when the remake ends:
    // after a failure the adopted version is still the one on the screen; after a success the new version has to be adopted first.
    private static async Task ResultAdjustRemakingHoldsExportAsync()
    {
        var client = new AdjustFake();
        var (stage, root, clock, first) = AdjustStage(client);
        try
        {
            var shown = first.Capture.Result!;
            await stage.ApplyStateAsync(first);
            client.Answer = AdjustAnswerFor(shown);
            await OnePollAsync(client, stage, first);
            Check.False(stage.ExportCommand.CanExecute(null), "Before the adoption there is nothing to save as a file.");
            stage.ChooseExportFile = () => Path.Combine(root.FullName, "operator-copy.jpg");
            await ((AsyncRelayCommand)stage.OutputCommand).ExecuteAsync(null);
            Check.True(stage.HasAcceptedReview && stage.CanExport && stage.ExportCommand.CanExecute(null),
                "An adopted result can be saved as a file while nothing is under way.");

            client.Answer = AdjustAnswerFor(shown, serial: 2, status: WpdV3ResultAdjustStatus.Remaking, step: false, reset: false, remake: false);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.True(stage.IsAdjustRemaking, "The remake is known from the Agent's answer.");
            Check.False(stage.CanExport || stage.ExportCommand.CanExecute(null), "The file save cannot be pressed while the Agent makes the composite again.");
            await AdjustPressDirectlyAsync(stage, "ExportAsync");
            Check.False(File.Exists(Path.Combine(root.FullName, "operator-copy.jpg")), "A press made anyway writes nothing while the remake is under way.");

            // A remake of another run does not hold this result.
            client.Answer = AdjustAnswerFor(shown, serial: 3, status: WpdV3ResultAdjustStatus.Remaking) with { RunId = "run-111-9" };
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.True(stage.CanExport && stage.ExportCommand.CanExecute(null), "A remake of another run does not hold the file save.");

            // The remake fails: nothing was replaced, and the file save is back.
            client.Answer = AdjustAnswerFor(shown, serial: 4, status: WpdV3ResultAdjustStatus.Remaking, step: false, reset: false, remake: false);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.False(stage.ExportCommand.CanExecute(null), "The next remake holds the file save again.");
            client.Answer = AdjustAnswerFor(shown, serial: 5, status: WpdV3ResultAdjustStatus.Failed, rows: new[] { "row-heading", "row-scope", "row-failed" });
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.True(!stage.IsAdjustRemaking && stage.CanExport && stage.ExportCommand.CanExecute(null), "After a failed remake the file save can be pressed again.");

            // The remake succeeds: the new version is the one on the screen, and it is saved once it is adopted.
            client.Answer = AdjustAnswerFor(shown, serial: 6, status: WpdV3ResultAdjustStatus.Remaking, step: false, reset: false, remake: false);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.False(stage.ExportCommand.CanExecute(null), "The file save is held again.");
            byte[] two = [0xff, 0xd8, 7, 0xff, 0xd9];
            var second = AdjustRemade(root.FullName, first, 2, two);
            client.Answer = AdjustAnswerFor(second.Capture.Result!, serial: 7);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, second);
            Check.False(stage.IsAdjustRemaking, "The remake is over.");
            Check.True(stage.OutputCommand.CanExecute(null), "The new version can be adopted when the remake ends.");
            await ((AsyncRelayCommand)stage.OutputCommand).ExecuteAsync(null);
            Check.True(stage.HasAcceptedReview && stage.ExportCommand.CanExecute(null), "After the adoption the file save can be pressed again.");
            await ((AsyncRelayCommand)stage.ExportCommand).ExecuteAsync(null);
            Check.True(File.ReadAllBytes(Path.Combine(root.FullName, "operator-copy.jpg")).SequenceEqual(two), "The file written is the new version.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust the file save cannot be pressed while the composite is made again");
    }

    // An Agent that has no such part: a client without it, or an Agent that refuses the first read as unsupported. Nothing is shown, nothing
    // can be pressed, and the Agent is not asked again.
    private static async Task ResultAdjustAnAgentWithoutThePartShowsNothingAsync()
    {
        var plain = new FakeClient();
        var (plainStage, plainRoot, plainClock, plainFirst) = AdjustStage(plain);
        try
        {
            await plainStage.ApplyStateAsync(plainFirst);
            await AdjustPollAfterAsync(plainClock, TimeSpan.FromSeconds(2), plain, plainStage, plainFirst);
            Check.False(plainStage.IsAdjustVisible, "A client without the part shows nothing.");
            Check.False(plainStage.AdjustStepCommand.CanExecute("Left") || plainStage.AdjustResetCommand.CanExecute(null) ||
                plainStage.AdjustRemakeCommand.CanExecute(null), "A client without the part has nothing to press.");
            Check.True(plainStage.OutputCommand.CanExecute(null) && plainStage.RetakeCommand.CanExecute(null), "The rest of the result screen is as it was.");
        }
        finally
        {
            plainStage.Close();
            plainRoot.Delete(recursive: true);
        }

        var client = new AdjustFake();
        var (stage, root, clock, first) = AdjustStage(client);
        try
        {
            await stage.ApplyStateAsync(first);
            for (var pass = 0; pass < 3; pass++)
                await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(2), client, stage, first);
            Check.Equal(1, client.AdjustReads);
            Check.False(stage.IsAdjustVisible, "An Agent that refuses the read as unsupported shows nothing.");
            Check.False(stage.AdjustStepCommand.CanExecute("Left") || stage.AdjustResetCommand.CanExecute(null) ||
                stage.AdjustRemakeCommand.CanExecute(null), "An Agent without the part has nothing to press.");
            Check.True(stage.OutputCommand.CanExecute(null) && stage.RetakeCommand.CanExecute(null), "The rest of the result screen is as it was.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust an Agent without the part shows nothing and is asked once");
    }

    // After a retake and the next capture, nothing of the earlier result is left: the first version of the new result, an empty amount, the part
    // folded, and the answer of the new result only.
    private static async Task ResultAdjustNextCaptureStartsOverAsync()
    {
        var client = new AdjustFake();
        var (stage, root, clock, first) = AdjustStage(client);
        try
        {
            await stage.ApplyStateAsync(first);
            byte[] two = [0xff, 0xd8, 7, 0xff, 0xd9];
            var second = AdjustRemade(root.FullName, first, 2, two);
            client.Answer = AdjustAnswerFor(second.Capture.Result!, serial: 2, entered: "entered-2");
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, second);
            stage.IsAdjustExpanded = true;
            Check.True(stage.IsAdjustVisible && stage.HasAdjustEntered, "The remade version has its answer.");

            stage.RetakeCommand.Execute(null);
            Check.False(stage.IsResultPanelVisible, "The result is put away.");
            Check.False(stage.IsAdjustVisible || stage.HasAdjustEntered || stage.IsAdjustExpanded, "Nothing of the adjustment is left on the screen.");
            Check.False(stage.AdjustStepCommand.CanExecute("Left") || stage.AdjustResetCommand.CanExecute(null) ||
                stage.AdjustRemakeCommand.CanExecute(null), "Nothing can be pressed without a result.");

            // The next capture. The answer that is still the Agent's for the earlier result is not shown with it.
            var next = EndedWithRun(root.FullName, "run-111-2", out var nextResult);
            Check.True(nextResult.Revision is null, "A new capture is the first version.");
            await stage.ApplyStateAsync(next);
            Check.True(stage.IsResultPanelVisible && stage.ResultImage is not null, "The new result is shown.");
            Check.False(stage.IsAdjustVisible || stage.HasAdjustEntered || stage.IsAdjustExpanded,
                "The earlier result's answer, amount and open part do not come back.");

            client.Answer = AdjustAnswerFor(nextResult, serial: 1, entered: "entered-new");
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, next);
            Check.True(stage.IsAdjustVisible && stage.AdjustEntered == "entered-new", "The answer of the new result is shown.");
            Check.False(stage.IsAdjustExpanded || stage.IsAdjustRemaking, "The part starts folded.");
            stage.AdjustRemakeCommand.Execute(null);
            await OneSettleAsync();
            var press = client.AdjustPresses.Single();
            Check.True(press.RunId == nextResult.RunId && press.SeenAdjustSerial == 1, "A press names the new result.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust the next capture starts over");
    }

    // While a version that the Agent made again is being checked, nothing that writes or puts away the result can be pressed, and a press
    // made directly writes nothing. A press sent to the Agent that began before the check ended keeps the version it was made on; the new
    // version is taken at the state read after it, and it is the one written.
    private static async Task ResultAdjustNothingIsWrittenWhileANewVersionIsCheckedAsync()
    {
        var client = new AdjustFake();
        byte[] two = [0xff, 0xd8, 7, 0xff, 0xd9];
        // Called once, inside the check of the new version: after its files were read and before anything of it is taken. The checks are
        // made outside, since the decoder's caller turns an exception into a picture that cannot be decoded.
        Action? whileChecked = null;
        var (stage, root, clock, first) = AdjustStage(client, bytes =>
        {
            if (whileChecked is { } once && bytes.SequenceEqual(two))
            {
                whileChecked = null;
                once();
            }

            return PictureOf(bytes);
        });
        try
        {
            var runId = first.Capture.Result!.RunId;
            await stage.ApplyStateAsync(first);
            client.Answer = AdjustAnswerFor(first.Capture.Result!, serial: 1);
            await OnePollAsync(client, stage, first);
            var shownOne = stage.ResultImage;
            Check.True(stage.OutputCommand.CanExecute(null) && stage.RetakeCommand.CanExecute(null),
                "The first version can be written or put away before another one comes.");

            var destination = Path.Combine(root.FullName, "operator-copy.jpg");
            stage.ChooseExportFile = () => destination;
            var second = AdjustRemade(root.FullName, first, 2, two);
            var hold = new TaskCompletionSource();
            bool? pressableWhileChecked = null;
            Task? directOutput = null;
            Task? directExport = null;
            whileChecked = () =>
            {
                pressableWhileChecked = stage.OutputCommand.CanExecute(null) || stage.ExportCommand.CanExecute(null) ||
                    stage.RetakeCommand.CanExecute(null);
                directOutput = AdjustPressDirectlyAsync(stage, "OutputAsync");
                directExport = AdjustPressDirectlyAsync(stage, "ExportAsync");
                stage.RetakeCommand.Execute(null);
                // A press sent to the Agent begins before the check ends, and is still under way when it ends.
                client.HoldPress = hold;
                stage.AdjustStepCommand.Execute("Left");
            };
            await stage.ApplyStateAsync(second);
            Check.True(whileChecked is null && directOutput is not null && directExport is not null,
                "The presses were made while the new version was checked.");
            Check.True(pressableWhileChecked == false,
                "The output, the export and the retake cannot be pressed while a new version is checked.");
            await directOutput!;
            await directExport!;
            Check.True(stage.IsResultPanelVisible, "A retake pressed anyway puts nothing away.");
            Check.True(AdjustRecordsOf(root.FullName).All(record => record.State == "Pending"), "A press made directly adopts nothing.");
            Check.False(File.Exists(destination), "A press made directly writes nothing.");
            Check.Equal(1, client.AdjustPresses.Count);
            Check.True(ReferenceEquals(shownOne, stage.ResultImage),
                "The new version is not taken while a press that began during its check is under way.");
            Check.False(stage.OutputCommand.CanExecute(null) || stage.ExportCommand.CanExecute(null) || stage.RetakeCommand.CanExecute(null),
                "Nothing that writes or puts away the result can be pressed while the Agent holds a version the screen has not taken.");

            hold.SetResult();
            client.HoldPress = null;
            await OneSettleAsync();
            Check.False(stage.OutputCommand.CanExecute(null) || stage.RetakeCommand.CanExecute(null),
                "After the press the screen still waits for the version the Agent holds.");

            // The state read after the press takes the new version; it is not refused, and it is the one written.
            client.Answer = AdjustAnswerFor(second.Capture.Result!, serial: 2);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, second with { });
            Check.False(ReferenceEquals(shownOne, stage.ResultImage), "The new version is taken at the state read after the press.");
            Check.Equal(string.Empty, stage.Notice);
            Check.True(stage.OutputCommand.CanExecute(null) && stage.RetakeCommand.CanExecute(null),
                "The new version can be written or put away.");
            await ((AsyncRelayCommand)stage.OutputCommand).ExecuteAsync(null);
            await ((AsyncRelayCommand)stage.ExportCommand).ExecuteAsync(null);
            Check.True(File.ReadAllBytes(destination).SequenceEqual(two), "The file written is the version on the screen.");
            var records = AdjustRecordsOf(root.FullName);
            var firstRecord = records.Single(record => record.ResultId == runId);
            var secondRecord = records.Single(record => record.ResultId == $"{runId}-r0002");
            Check.True(firstRecord.State == "Pending" && firstRecord.Revision is null, "The record of the first version stays as it was.");
            Check.True(secondRecord.State == "Accepted" && secondRecord.Revision == 2, "The version on the screen is the one adopted.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust nothing is written while a new version is checked, and the new version is written after");
    }

    // The check of a new version holds the output, the export and the retake by itself. The state that named the new version is let go
    // while the check is under way (a read that brought no state), and the Agent's answer goes with it, so nothing but the check is left to
    // hold them: they cannot be pressed, and a press made directly writes nothing and puts nothing away. The first version is adopted
    // beforehand, so that the export has something it could write.
    private static async Task ResultAdjustTheCheckAloneHoldsOutputAsync()
    {
        var client = new AdjustFake();
        byte[] two = [0xff, 0xd8, 7, 0xff, 0xd9];
        // Called once, inside the check of the new version. The checks are made outside: the decoder's caller turns an exception into a
        // picture that cannot be decoded.
        Action? whileChecked = null;
        var (stage, root, _, first) = AdjustStage(client, bytes =>
        {
            if (whileChecked is { } once && bytes.SequenceEqual(two))
            {
                whileChecked = null;
                once();
            }

            return PictureOf(bytes);
        });
        try
        {
            var runId = first.Capture.Result!.RunId;
            await stage.ApplyStateAsync(first);
            await ((AsyncRelayCommand)stage.OutputCommand).ExecuteAsync(null);
            Check.True(AdjustRecordsOf(root.FullName).Single(record => record.ResultId == runId).State == "Accepted",
                "The first version is adopted before the next one comes.");

            // No state and no check under way: a missing state alone holds nothing.
            await stage.ApplyStateAsync(null);
            Check.True(stage.IsResultPanelVisible, "The result stays on the screen when a read brings no state.");
            Check.True(stage.OutputCommand.CanExecute(null) && stage.ExportCommand.CanExecute(null) && stage.RetakeCommand.CanExecute(null),
                "Without a state and without a check under way, the output, the export and the retake can be pressed.");

            var destination = Path.Combine(root.FullName, "operator-copy.jpg");
            var chosen = 0;
            stage.ChooseExportFile = () =>
            {
                chosen++;
                return destination;
            };
            var second = AdjustRemade(root.FullName, first, 2, two);
            Task? withoutState = null;
            bool? outputWhileChecked = null;
            bool? exportWhileChecked = null;
            bool? retakeWhileChecked = null;
            Task? directOutput = null;
            Task? directExport = null;
            Task? directRetake = null;
            whileChecked = () =>
            {
                // The state that named the new version is gone; the check of that version is still under way.
                withoutState = stage.ApplyStateAsync(null);
                outputWhileChecked = stage.OutputCommand.CanExecute(null);
                exportWhileChecked = stage.ExportCommand.CanExecute(null);
                retakeWhileChecked = stage.RetakeCommand.CanExecute(null);
                directOutput = AdjustPressDirectlyAsync(stage, "OutputAsync");
                directExport = AdjustPressDirectlyAsync(stage, "ExportAsync");
                directRetake = AdjustPressDirectlyAsync(stage, "RetakeAsync");
            };
            await stage.ApplyStateAsync(second);
            Check.True(whileChecked is null && withoutState is not null && directOutput is not null && directExport is not null &&
                directRetake is not null, "The presses were made while the new version was checked, after its state was let go.");
            await withoutState!;
            Check.True(outputWhileChecked == false, "The output cannot be pressed while a new version is checked, also without a state.");
            Check.True(exportWhileChecked == false, "The export cannot be pressed while a new version is checked, also without a state.");
            Check.True(retakeWhileChecked == false, "The retake cannot be pressed while a new version is checked, also without a state.");
            await directOutput!;
            await directExport!;
            await directRetake!;
            Check.Equal(0, chosen);
            Check.False(File.Exists(destination), "A press made directly writes nothing.");
            Check.True(stage.IsResultPanelVisible, "A retake made directly puts nothing away.");
            Check.True(AdjustRecordsOf(root.FullName).Where(record => record.ResultId != runId).All(record => record.State == "Pending"),
                "A press made directly adopts nothing of the new version.");
            Check.Equal(0, client.Calls.Count);
            Check.True(stage.OutputCommand.CanExecute(null), "Once the check has ended, the output can be pressed again.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust the check of a new version alone holds the output, the export and the retake");
    }

    // The output is pressed on the version on the screen and the Agent's next version comes while it is under way: the press writes the
    // version it was made on, and the next version is taken after it and can be written. The export by name does the same when the next
    // version comes while its file is chosen: it writes nothing, and the next version can be written after.
    private static async Task ResultAdjustANewVersionDuringAPressAsync()
    {
        var client = new AdjustFake();
        var (stage, root, _, first) = AdjustStage(client);
        try
        {
            var runId = first.Capture.Result!.RunId;
            await stage.ApplyStateAsync(first);
            var shownOne = stage.ResultImage;
            byte[] two = [0xff, 0xd8, 7, 0xff, 0xd9];
            var second = AdjustRemade(root.FullName, first, 2, two);

            // The next version comes while the press is under way. The press tells the controls as soon as it has begun, before it waits
            // for anything, and the state is applied from there: the version arrives inside the press however fast the files are read.
            Task? arrived = null;
            bool? retakeWhilePressed = null;
            var armed = true;
            void OnPressBegan(object? sender, System.ComponentModel.PropertyChangedEventArgs change)
            {
                if (!armed)
                    return;
                armed = false;
                retakeWhilePressed = stage.RetakeCommand.CanExecute(null);
                arrived = stage.ApplyStateAsync(second);
            }

            Check.True(stage.RetakeCommand.CanExecute(null), "The retake can be pressed before the output is pressed.");
            stage.PropertyChanged += OnPressBegan;
            var output = ((AsyncRelayCommand)stage.OutputCommand).ExecuteAsync(null);
            stage.PropertyChanged -= OnPressBegan;
            Check.True(arrived is not null && retakeWhilePressed == false, "The next version came while the output press was under way.");
            await arrived!;
            await output;
            Check.True(AdjustRecordsOf(root.FullName).Single(record => record.ResultId == runId).State == "Accepted",
                "The press adopted the version that was on the screen when it was made.");
            // The new version came while the press was under way and was left for the next state read.
            Check.True(ReferenceEquals(shownOne, stage.ResultImage), "A version that comes while a press is under way is not taken by it.");
            Check.False(stage.OutputCommand.CanExecute(null) || stage.ExportCommand.CanExecute(null) || stage.RetakeCommand.CanExecute(null),
                "Nothing that writes or puts away the result can be pressed until the screen has taken the version the Agent holds.");
            await stage.ApplyStateAsync(second with { });

            Check.False(ReferenceEquals(shownOne, stage.ResultImage), "The new version is taken after the press.");
            Check.True(AdjustRecordsOf(root.FullName).Single(record => record.ResultId == $"{runId}-r0002").State == "Pending",
                "The press made on the first version adopted nothing of the second.");
            await ((AsyncRelayCommand)stage.OutputCommand).ExecuteAsync(null);
            Check.True(stage.ExportCommand.CanExecute(null), "The second version is adopted and can be exported.");

            // The export by name: the next version comes while the file is chosen.
            byte[] three = [0xff, 0xd8, 8, 0xff, 0xd9];
            var third = AdjustRemade(root.FullName, first, 3, three);
            var destination = Path.Combine(root.FullName, "operator-copy.jpg");
            Task? taking = null;
            stage.ChooseExportFile = () =>
            {
                taking = stage.ApplyStateAsync(third);
                return destination;
            };
            await ((AsyncRelayCommand)stage.ExportCommand).ExecuteAsync(null);
            Check.True(taking is not null, "The next version came while the file was chosen.");
            await taking!;
            Check.False(File.Exists(destination), "An export whose version is no longer the one on the screen writes nothing.");

            stage.ChooseExportFile = () => destination;
            await ((AsyncRelayCommand)stage.OutputCommand).ExecuteAsync(null);
            await ((AsyncRelayCommand)stage.ExportCommand).ExecuteAsync(null);
            Check.True(File.ReadAllBytes(destination).SequenceEqual(three), "The file written is the version on the screen.");
            var records = AdjustRecordsOf(root.FullName);
            var firstRecord = records.Single(record => record.ResultId == runId);
            var secondRecord = records.Single(record => record.ResultId == $"{runId}-r0002");
            var thirdRecord = records.Single(record => record.ResultId == $"{runId}-r0003");
            Check.True(firstRecord.State == "Accepted" && firstRecord.Revision is null &&
                secondRecord.State == "Accepted" && secondRecord.Revision == 2 &&
                thirdRecord.State == "Accepted" && thirdRecord.Revision == 3, "Each version keeps its own record.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust a press writes the version it was made on; the next version is written after it");
    }

    // The Agent's answer says the remake has ended and names the next version before the state read brings that version. Until the screen
    // shows it, the output, the export and the retake cannot be pressed, and a press made directly writes nothing.
    private static async Task ResultAdjustAnswerAheadOfTheScreenHoldsOutputAsync()
    {
        var client = new AdjustFake();
        var (stage, root, clock, first) = AdjustStage(client);
        try
        {
            await stage.ApplyStateAsync(first);
            client.Answer = AdjustAnswerFor(first.Capture.Result!, serial: 1);
            await OnePollAsync(client, stage, first);
            await ((AsyncRelayCommand)stage.OutputCommand).ExecuteAsync(null);
            Check.True(stage.OutputCommand.CanExecute(null) && stage.ExportCommand.CanExecute(null) && stage.RetakeCommand.CanExecute(null),
                "The first version can be written, exported or put away.");

            byte[] two = [0xff, 0xd8, 7, 0xff, 0xd9];
            var second = AdjustRemade(root.FullName, first, 2, two);
            client.Answer = AdjustAnswerFor(second.Capture.Result!, serial: 3);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.False(stage.OutputCommand.CanExecute(null) || stage.ExportCommand.CanExecute(null) || stage.RetakeCommand.CanExecute(null),
                "Nothing that writes or puts away the result can be pressed while the Agent's answer names a version the screen does not show.");

            var destination = Path.Combine(root.FullName, "operator-copy.jpg");
            stage.ChooseExportFile = () => destination;
            await AdjustPressDirectlyAsync(stage, "OutputAsync");
            await AdjustPressDirectlyAsync(stage, "ExportAsync");
            stage.RetakeCommand.Execute(null);
            Check.False(File.Exists(destination), "A press made directly writes nothing.");
            Check.True(stage.IsResultPanelVisible, "A retake pressed anyway puts nothing away.");

            // The state read brings the version: it is taken, and it is the one written.
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, second);
            Check.True(stage.OutputCommand.CanExecute(null) && stage.RetakeCommand.CanExecute(null),
                "Once the screen shows the version the Agent holds, it can be written or put away.");
            await ((AsyncRelayCommand)stage.OutputCommand).ExecuteAsync(null);
            await ((AsyncRelayCommand)stage.ExportCommand).ExecuteAsync(null);
            Check.True(File.ReadAllBytes(destination).SequenceEqual(two), "The file written is the version on the screen.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust an answer ahead of the screen holds the output until the screen shows its version");
    }

    // The window: the adjustment is folded and out of the way, and shown only when the Agent offers it. Its buttons are the commands of the
    // stage, enabled as the Agent allows, and the Agent's sentences are shown as they came.
    private static async Task ResultAdjustWindowAsync()
    {
        var client = new AdjustFake();
        var (stage, root, _, first) = AdjustStage(client);
        var window = new MainWindow(root.FullName, stage)
        {
            Left = -10000,
            Top = -10000,
            ShowActivated = false,
            ShowInTaskbar = false,
        };
        try
        {
            window.Show();
            await System.Windows.Threading.Dispatcher.Yield();
            var shell = (OperatorShellViewModel)window.DataContext;
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            stage.SetScreenAllowsActions(true);
            await stage.ApplyStateAsync(first);
            window.UpdateLayout();
            Check.True(stage.IsResultPanelVisible, "The result is on the screen.");
            var panel = VisualDescendants<StackPanel>(window).Single(candidate => candidate.Name == "WpdCaptureStage_ResultAdjust");
            Check.False(panel.IsVisible, "Nothing of the adjustment is on the screen before the Agent offers it.");

            var shown = first.Capture.Result!;
            client.Answer = AdjustAnswerFor(shown, serial: 7, step: true, reset: false, remake: true, entered: "entered-window", keep: true);
            await OnePollAsync(client, stage, first);
            window.UpdateLayout();
            Check.True(panel.IsVisible, "The adjustment is on the screen when the Agent offers it.");
            var fold = VisualDescendants<Expander>(window).Single(candidate => candidate.Name == "WpdCaptureStage_ResultAdjustFold");
            Check.True(fold.IsVisible && !fold.IsExpanded, "It is folded.");
            Check.True(VisualDescendants<TextBlock>(fold).Any(text => text.IsVisible && text.Text == "row-heading"),
                "The title of the fold is the Agent's first sentence.");
            Check.True(VisualDescendants<Button>(window).Where(button => button.IsVisible)
                .All(button => !AutomationProperties.GetAutomationId(button).StartsWith("WpdAdjust", StringComparison.Ordinal)),
                "No button of the adjustment is shown while it is folded.");

            fold.IsExpanded = true;
            window.UpdateLayout();
            Check.True(stage.IsAdjustExpanded, "Opening the fold is the stage's own state.");
            var buttons = VisualDescendants<Button>(window)
                .Where(button => AutomationProperties.GetAutomationId(button).StartsWith("WpdAdjust", StringComparison.Ordinal) && button.IsVisible)
                .ToDictionary(AutomationProperties.GetAutomationId);
            foreach (var id in new[] { "WpdAdjustLeft", "WpdAdjustRight", "WpdAdjustUp", "WpdAdjustDown", "WpdAdjustRotateCcw", "WpdAdjustRotateCw" })
            {
                Check.True(buttons.TryGetValue(id, out var step) && ReferenceEquals(step.Command, stage.AdjustStepCommand) && step.IsEnabled,
                    $"{id} is the step command and is enabled while the Agent allows a step.");
            }

            Check.True(ReferenceEquals(buttons["WpdAdjustReset"].Command, stage.AdjustResetCommand) && !buttons["WpdAdjustReset"].IsEnabled,
                "The reset follows the Agent's allowed.");
            Check.True(ReferenceEquals(buttons["WpdAdjustRemake"].Command, stage.AdjustRemakeCommand) && buttons["WpdAdjustRemake"].IsEnabled,
                "The remake follows the Agent's allowed.");
            Check.True(ReferenceEquals(buttons["WpdAdjustKeep"].Command, stage.AdjustKeepCommand) && buttons["WpdAdjustKeep"].IsEnabled &&
                Equals(buttons["WpdAdjustKeep"].Content, "この位置を校正に入れる"), "The keep follows the Agent's allowed.");
            var texts = VisualDescendants<TextBlock>(window).Where(text => text.IsVisible).Select(text => text.Text).ToArray();
            Check.True(texts.Contains("entered-window") && texts.Contains("row-detail"), "The amount and the sentences are the Agent's, as they came.");

            // The note of what the adjustment is used for is under the heading and above the amount entered, which is above the rest (#456).
            var note = VisualDescendants<TextBlock>(window).Single(text => text.Name == "WpdCaptureStage_ResultAdjustScopeNote");
            var entered = VisualDescendants<TextBlock>(window).Single(text => text.Name == "WpdCaptureStage_ResultAdjustEntered");
            var rest = VisualDescendants<ItemsControl>(window).Single(items => items.Name == "WpdCaptureStage_ResultAdjustRows");
            Check.True(note.IsVisible && note.Text == "row-scope", "The note is shown with the Agent's sentence as it came.");
            double TopOf(UIElement element) => element.TranslatePoint(new Point(0, 0), window).Y;
            Check.True(TopOf(fold) < TopOf(note) && TopOf(note) < TopOf(entered) && TopOf(entered) < TopOf(rest),
                "The note comes after the heading, before the amount entered, and the other sentences come after the amount.");

            // One press of the button is one press of the command.
            buttons["WpdAdjustLeft"].Command.Execute(buttons["WpdAdjustLeft"].CommandParameter);
            await OneSettleAsync();
            Check.Equal(1, client.AdjustPresses.Count);
            Check.True(client.AdjustPresses[0].Direction == WpdV3StepDirection.Left && client.AdjustPresses[0].SeenAdjustSerial == 7,
                "The button sends one step in its own direction.");

            // The adjustment goes with the result.
            stage.RetakeCommand.Execute(null);
            window.UpdateLayout();
            Check.False(panel.IsVisible, "A retake takes the adjustment off the screen.");
        }
        finally
        {
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-adjust the window keeps the adjustment folded and shows the Agent's words");
    }
}
