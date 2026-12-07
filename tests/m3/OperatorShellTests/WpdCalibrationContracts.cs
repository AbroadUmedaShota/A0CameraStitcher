using System.IO;
using System.Security.Cryptography;
using System.Windows.Input;
using System.Windows.Media;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>
/// The calibration page of the v3 session, with no camera: a fake client answers the calibration read and records what is pressed. The
/// answers are made here from the types of the agreement (no sentence of the product is read from a file), so every row, label and reason
/// below is a test value, and what is compared is that the screen shows them as they came. Every press is made by the test as the
/// stand-in of a person's click on the one command, which is the only thing allowed to send one.
/// </summary>
internal static class WpdCalibrationContracts
{
    internal static async Task RunAsync()
    {
        await StateIsCopiedAndNothingIsDecidedAsync();
        await TheCalibrationIsReadAtTheRightTimesAsync();
        await AnAgentWithoutTheCalibrationShowsNothingAndIsNotAskedAsync();
        await NothingIsSentWithoutStageScreenConsentAndAnEnabledChoiceAsync();
        await EachPressIsSentOnceWithTheTokensOfTheAnswerAsync();
        await ARefusedOrBrokenPressIsReportedAndTheAgentIsReadAgainAsync();
        await AnAnswerThatChangedWhileWaitingIsNotPressedAgainstAsync();
        await PicturesAreOpenedOnlyAfterTheDigestAndLengthMatchAsync();
        await TheShutdownWaitsWhileTheAgentWorksAsync();
        await ChoicesAreKeptWhileTheAgentOffersTheSameAsync();
        TheSourceSendsOnlyInTheOneCommandAndHoldsNoSentence();
    }

    // ---- the answers of the Agent, made from the types --------------------------------------------------------

    internal static WpdV3Row Row(string kind, string text) => new() { Kind = kind, Text = text };

    internal static IReadOnlyList<WpdV3Row> Rows(string prefix, int count) =>
        [.. Enumerable.Range(1, count).Select(index => Row("note", $"{prefix}-{index}"))];

    internal static WpdV3CalibrationChoice Choice(WpdV3RecalibrationAction action, bool enabled = true, bool safe = false) => new()
    {
        Action = action,
        Label = $"label-{action}",
        Enabled = enabled,
        Reason = enabled ? string.Empty : $"reason-{action}",
        Safe = safe,
    };

    private static WpdV3InForce InForce(string chip) => new()
    {
        Sequence = null,
        Mark = chip.Length > 0 ? WpdV3InForceMark.Unchecked : WpdV3InForceMark.Checked,
        Chip = chip,
        Rows = chip.Length > 0 ? new[] { Row("chip", chip) } : [],
    };

    // The verdict and the kind go together as the agreement says: a kind other than none exactly when the verdict is usableUnverified.
    internal static WpdV3CalibrationOutcome Outcome(int outcomeId = 7, string runId = "run-1-1",
        IReadOnlyList<WpdV3OutcomeImage>? images = null, WpdV3SeamColumns? seam = null,
        WpdV3OutcomeVerdict verdict = WpdV3OutcomeVerdict.Usable,
        WpdV3UnverifiedKind unverifiedKind = WpdV3UnverifiedKind.None) => new()
    {
        OutcomeId = outcomeId,
        Verdict = verdict,
        UnverifiedKind = unverifiedKind,
        RunId = runId,
        Images = images ?? [],
        SeamColumns = seam,
    };

    internal static WpdV3Calibration Make(WpdV3CalibrationPhase phase, int flowSerial = 1, bool busy = false,
        IReadOnlyList<WpdV3CalibrationChoice>? choices = null, WpdV3CalibrationOutcome? outcome = null, string chip = "",
        IReadOnlyList<WpdV3Row>? rows = null, WpdV3CalibrationSuggest? suggest = null) => new()
    {
        Phase = phase,
        FlowSerial = flowSerial,
        EntryRows = Rows("entry", 2),
        Rows = rows ?? (phase == WpdV3CalibrationPhase.Idle ? [] : Rows($"rows-{phase}", 2)),
        Busy = busy,
        Choices = choices ?? [],
        Outcome = outcome,
        InForce = InForce(chip),
        Suggest = suggest,
    };

    // One answer for each phase, with the choices the protocol allows in it (idle: open; guide: shoot the mat and leave; awaiting the drawing:
    // shoot it and leave; computing: abort; result: use or use unchecked, retake, quit; the capturing and the closing phases: none). Only quit
    // is safe, and only open, the two shots and abort may be disabled. Every action is offered by one of them.
    private static IEnumerable<(string Name, WpdV3Calibration Flow)> Samples()
    {
        const WpdV3RecalibrationAction Open = WpdV3RecalibrationAction.Open;
        yield return ("idle", Make(WpdV3CalibrationPhase.Idle, 1, choices: [Choice(Open)]));
        yield return ("idle-closed", Make(WpdV3CalibrationPhase.Idle, 2, choices: [Choice(Open, enabled: false)]));
        yield return ("idle-rows-suggest-chip", Make(WpdV3CalibrationPhase.Idle, 3, choices: [Choice(Open)],
            chip: "chip-text", rows: Rows("idle-row", 2), suggest: new WpdV3CalibrationSuggest { Rows = Rows("suggest", 2) }));
        yield return ("guide", Make(WpdV3CalibrationPhase.Guide, 4,
            choices: [Choice(WpdV3RecalibrationAction.ShootMat), Choice(WpdV3RecalibrationAction.Leave)]));
        yield return ("capturing-mat", Make(WpdV3CalibrationPhase.CapturingMat, 4, busy: true));
        yield return ("awaiting-drawing", Make(WpdV3CalibrationPhase.AwaitingDrawing, 4,
            choices: [Choice(WpdV3RecalibrationAction.ShootDrawing), Choice(WpdV3RecalibrationAction.Leave)]));
        yield return ("capturing-drawing", Make(WpdV3CalibrationPhase.CapturingDrawing, 4, busy: true));
        yield return ("computing", Make(WpdV3CalibrationPhase.Computing, 4, busy: true, choices: [Choice(WpdV3RecalibrationAction.Abort)]));
        yield return ("result", Make(WpdV3CalibrationPhase.Result, 4, outcome: Outcome(),
            choices: [Choice(WpdV3RecalibrationAction.Use), Choice(WpdV3RecalibrationAction.Retake), Choice(WpdV3RecalibrationAction.Quit, safe: true)]));
        yield return ("result-unchecked", Make(WpdV3CalibrationPhase.Result, 5,
            outcome: Outcome(9, verdict: WpdV3OutcomeVerdict.UsableUnverified, unverifiedKind: WpdV3UnverifiedKind.Unchecked),
            choices: [Choice(WpdV3RecalibrationAction.UseUnchecked), Choice(WpdV3RecalibrationAction.Retake), Choice(WpdV3RecalibrationAction.Quit, safe: true)]));
        yield return ("committing", Make(WpdV3CalibrationPhase.Committing, 5, busy: true, outcome: Outcome(9)));
        yield return ("composing", Make(WpdV3CalibrationPhase.Composing, 5, busy: true));
    }

    private static WpdV3HelloResult Hello() => WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(
        File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v3", "hello.response.json")), "wd-0001").Value!;

    private static WpdV3Refusal Unsupported() => new()
    {
        ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
        Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
    };

    // ---- the fakes ----------------------------------------------------------------------------------------

    // A client with no optional part. Anything of it that is used and is not what a test is about throws.
    private class PlainClient : IWpdCameraAgentClientV3
    {
        public List<string> Log { get; } = [];
        public Queue<WpdV3StateResult> States { get; } = new();
        public WpdV3HelloResult? AcceptedHello { get; set; } = Hello();
        public IReadOnlyList<string> RegisteredAliases => [];
        public bool IsDistrusted { get; set; }
        public bool IsVersionMismatch => false;

        public Task<WpdV3Reply<WpdV3HelloResult>> HelloAsync(CancellationToken cancellationToken = default) => throw new NotSupportedException();

        public Task<WpdV3Reply<WpdV3StateResult>> GetStateAsync(CancellationToken cancellationToken = default) =>
            States.Count > 0 ? Task.FromResult(WpdV3Reply<WpdV3StateResult>.Accepted(States.Dequeue())) : throw new IOException("No state is queued.");

        public Task<WpdV3Reply<WpdV3PressResult>> PressAsync(WpdV3Press press, CancellationToken cancellationToken = default)
        {
            Log.Add($"press:{press}");
            return Task.FromResult(WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult { Press = press, PressId = "test-press" }));
        }

        public Task<WpdV3Reply<WpdV3PressResult>> StepPositionAsync(string cameraAlias, WpdV3StepDirection direction, WpdV3StepSize size,
            int seenSerial, CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3PressResult>> CapturePairAsync(int seenSerial, CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3PressResult>> FocusAsync(WpdV3Press action, string alias, CancellationToken cancellationToken = default) =>
            throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3PressResult>> ReturnToAutomaticAsync(int seenSerial, CancellationToken cancellationToken = default) =>
            throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3PressResult>> AutoAdjustAsync(int seenSerial, CancellationToken cancellationToken = default) =>
            throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3PressResult>> ReleaseCameraHoldAsync(int seenHoldSerial, CancellationToken cancellationToken = default) =>
            throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3PressResult>> ApproveCaptureSettingsAsync(int seenSettingsSerial, CancellationToken cancellationToken = default) =>
            throw new NotSupportedException();
        public Task<WpdV3Reply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default) =>
            throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3CompositeFrameResult>> GetCompositeFrameAsync(CancellationToken cancellationToken = default) =>
            throw new NotSupportedException();
    }

    // The same client with the calibration. Nothing set as the current answer: the Agent refuses the read as unsupported. Each read
    // answers with a new object, as a read of the wire does.
    private sealed class Client : PlainClient, IWpdCalibrationClient
    {
        public WpdV3Calibration? Current { get; set; }
        public Func<int, Task<WpdV3Reply<WpdV3Calibration>>>? OnRead { get; set; }
        public Func<WpdV3RecalibrationPress, Task<WpdV3Reply<WpdV3PressResult>>>? OnPress { get; set; }
        public List<WpdV3RecalibrationPress> Presses { get; } = [];
        public int Reads { get; private set; }

        public Task<WpdV3Reply<WpdV3Calibration>> ReadCalibrationAsync(CancellationToken cancellationToken = default)
        {
            Reads++;
            Log.Add("read");
            if (OnRead is { } custom)
            {
                return custom(Reads);
            }

            return Task.FromResult(Current is { } current
                ? WpdV3Reply<WpdV3Calibration>.Accepted(current with { })
                : WpdV3Reply<WpdV3Calibration>.Refused(Unsupported()));
        }

        public Task<WpdV3Reply<WpdV3PressResult>> RecalibrationAsync(WpdV3RecalibrationPress press, CancellationToken cancellationToken = default)
        {
            Presses.Add(press);
            Log.Add($"press:{press.Action}");
            return OnPress is { } custom
                ? custom(press)
                : Task.FromResult(WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult { Press = WpdV3Press.Recalibration, PressId = "test-press" }));
        }
    }

    private static WpdV3Reply<WpdV3PressResult> Taken() =>
        WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult { Press = WpdV3Press.Recalibration, PressId = "test-press" });

    private static WpdCalibrationViewModel NewView(PlainClient client, Func<bool>? screenAllows = null, SemaphoreSlim? io = null,
        string? localAppData = null, Func<byte[], WpdCalibrationPicture?>? decoder = null) =>
        new(() => client, io ?? new SemaphoreSlim(1, 1), screenAllows ?? (() => true),
            new WpdCalibrationImageFiles(localAppData ?? Path.GetTempPath()), decoder);

    // A view that has read the answer once and knows the stage of the Agent, as the stage does after connecting.
    private static async Task<WpdCalibrationViewModel> ReadyViewAsync(Client client, WpdV3Calibration flow, Func<bool>? screenAllows = null,
        SemaphoreSlim? io = null, string? localAppData = null, Func<byte[], WpdCalibrationPicture?>? decoder = null)
    {
        client.Current = flow;
        var view = NewView(client, screenAllows, io, localAppData, decoder);
        await view.ReadAsync(CancellationToken.None);
        view.SetStage(WpdCameraAgentProtocolV3.Stage);
        return view;
    }

    private static void Press(WpdCalibrationViewModel view, WpdV3RecalibrationAction action)
    {
        // The command finishes at once with a fake client that answers at once; a person's click is this call.
        view.PressCommand.Execute(action);
    }

    private static bool IsDecision(WpdV3RecalibrationAction action) =>
        action is WpdV3RecalibrationAction.Use or WpdV3RecalibrationAction.UseUnchecked or WpdV3RecalibrationAction.Retake or
            WpdV3RecalibrationAction.Quit;

    // ---- what the screen shows -----------------------------------------------------------------------------

    private static async Task StateIsCopiedAndNothingIsDecidedAsync()
    {
        var checkedStates = 0;
        foreach (var (name, flow) in Samples())
        {
            var client = new Client { Current = flow };
            var view = NewView(client);
            Check.False(view.IsSupported || view.IsActive || view.IsOffered, "Nothing of the calibration is shown before it was read.");
            await view.ReadAsync(CancellationToken.None);
            Check.False(view.IsActive || view.IsOffered || view.Choices.Count > 0, $"{name}: nothing is shown before the stage of the Agent is known.");
            view.SetStage(WpdCameraAgentProtocolV3.Stage);

            Check.True(view.IsSupported, $"{name}: the Agent answered, so it has the calibration.");
            Check.Equal(flow.Choices.Any(choice => choice.Action == WpdV3RecalibrationAction.Open), view.IsOffered);
            Check.Equal(flow.Phase != WpdV3CalibrationPhase.Idle, view.IsActive);
            Check.Equal(flow.Choices.Any(choice => choice.Action == WpdV3RecalibrationAction.Open), view.OpenChoice is not null);
            Check.Equal((flow.Suggest?.Rows.Count ?? 0) > 0, view.HasSuggest);
            Check.Equal(flow.Busy, view.Busy);
            Check.True(view.EntryRows.SequenceEqual(flow.EntryRows), $"{name}: the entry rows are the Agent's.");
            Check.True(view.Rows.SequenceEqual(flow.Phase == WpdV3CalibrationPhase.Idle ? [] : flow.Rows), $"{name}: the rows of the flow are the Agent's.");
            Check.True(view.IdleRows.SequenceEqual(flow.Phase == WpdV3CalibrationPhase.Idle ? flow.Rows : []), $"{name}: the idle rows are the Agent's.");
            Check.Equal(flow.Phase == WpdV3CalibrationPhase.Idle && flow.Rows.Count > 0, view.HasIdleRows);
            Check.True(view.InForceRows.SequenceEqual(flow.InForce.Rows), $"{name}: the rows of the calibration in force are the Agent's.");
            Check.True(view.SuggestRows.SequenceEqual(flow.Suggest?.Rows ?? []), $"{name}: the recommendation rows are the Agent's.");
            Check.True((flow.InForce.Chip.Length > 0 ? flow.InForce.Chip : null) == view.Chip, $"{name}: the mark is the Agent's words, set only when it gave some.");

            Check.Equal(flow.Choices.Count, view.Choices.Count);
            for (var index = 0; index < flow.Choices.Count; index++)
            {
                var offered = flow.Choices[index];
                var shown = view.Choices[index];
                Check.Equal(offered.Action, shown.Action);
                Check.Equal(offered.Label, shown.Label);
                Check.Equal(offered.Enabled, shown.Enabled);
                Check.Equal(offered.Reason, shown.Reason);
                Check.Equal(offered.Safe, shown.IsSafe);
                Check.Equal(offered.Reason.Length > 0, shown.HasReason);
                Check.True(ReferenceEquals(shown.Command, view.PressCommand) && Equals(shown.CommandParameter, offered.Action),
                    $"{name}: the choice {offered.Action} presses its own action through the one command.");
            }

            Check.True(flow.Outcome?.SeamColumns?.NewPx == (view.NewSeamX is { } x ? (int?)x : null), $"{name}: the seam column is the Agent's.");
            Check.True(view.SampleImage is null && view.SeamCropsImage is null, $"{name}: no picture is shown before its file is read and checked.");
            Check.Equal(1, client.Reads);

            // An Agent that is not of stage 3, and a lost state, show nothing of the calibration. That the Agent has it stays known.
            foreach (int? stage in new int?[] { null, 0, 1, 2, 4 })
            {
                view.SetStage(stage);
                Check.False(view.IsOffered || view.IsActive || view.Busy, $"{name}: stage {stage} offers no calibration.");
                Check.True(view.Choices.Count == 0 && view.Rows.Count == 0 && view.EntryRows.Count == 0 && view.Chip is null,
                    $"{name}: stage {stage} shows no row of the calibration.");
                Check.True(view.IsSupported, "Stage does not decide whether the Agent has the calibration.");
            }

            view.SetStage(WpdCameraAgentProtocolV3.Stage);
            Check.Equal(flow.Phase != WpdV3CalibrationPhase.Idle, view.IsActive);
            view.Reset();
            Check.True(!view.IsOffered && !view.IsActive && view.Choices.Count == 0 && view.IsSupported, "A lost state shows nothing and keeps what is known of the Agent.");
            checkedStates++;
        }

        Check.True(checkedStates >= 10, "The sample set holds the phases of the calibration.");
        Console.WriteLine($"  wpd-calibration-screen {checkedStates} answers copied");
    }

    // ---- when it is read -----------------------------------------------------------------------------------

    // Once after connecting; once after the Agent's answer to a press (taken or refused); at every state read while the page is open (the
    // flow is not idle, or the setup page that holds the entrance is shown). Otherwise it is not read.
    private static async Task TheCalibrationIsReadAtTheRightTimesAsync()
    {
        var idle = Make(WpdV3CalibrationPhase.Idle, 1, choices: [Choice(WpdV3RecalibrationAction.Open)]);
        var guide = Make(WpdV3CalibrationPhase.Guide, 2, choices: [Choice(WpdV3RecalibrationAction.ShootMat), Choice(WpdV3RecalibrationAction.Leave)]);

        var client = new Client { Current = idle };
        var view = NewView(client);
        Check.True(view.WantsRead, "The first question is asked after connecting.");
        await view.ReadAsync(CancellationToken.None);
        view.SetStage(WpdCameraAgentProtocolV3.Stage);
        Check.Equal(1, client.Reads);
        Check.False(view.WantsRead, "An idle flow with its page not shown is not read.");

        view.SetEntranceShown(true);
        Check.True(view.WantsRead, "The page that holds the entrance is open: it is read at every state read.");
        view.SetEntranceShown(false);
        Check.False(view.WantsRead, "The page is closed: no read.");
        view.SetStage(WpdCameraAgentProtocolV3.Stage);
        view.SetStage(null);
        view.SetStage(WpdCameraAgentProtocolV3.Stage);
        Check.Equal(1, client.Reads);

        // The press is answered: one press, then one read, and then nothing is read again by itself.
        client.OnPress = _ =>
        {
            client.Current = guide;
            return Task.FromResult(Taken());
        };
        Press(view, WpdV3RecalibrationAction.Open);
        Check.True(client.Log.SequenceEqual(["read", "press:Open", "read"]), $"A press is followed by one read of the calibration ({string.Join(",", client.Log)}).");
        Check.True(view.IsActive, "The answer after the press is what the screen shows.");
        Check.True(view.WantsRead, "A flow that is not idle is read at every state read while it is open.");

        // A refused press is followed by one read too.
        client.Log.Clear();
        client.OnPress = _ => Task.FromResult(WpdV3Reply<WpdV3PressResult>.Refused(new WpdV3Refusal
        {
            ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
            Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed],
            Code = WpdCameraAgentProtocolV3.PressNotAllowedCodes[0],
            Text = null,
        }));
        Press(view, WpdV3RecalibrationAction.Leave);
        Check.True(client.Log.SequenceEqual(["press:Leave", "read"]), $"A refused press is followed by one read ({string.Join(",", client.Log)}).");

        // The flow ends: idle, page not shown, nothing owed.
        client.Current = idle;
        await view.ReadAsync(CancellationToken.None);
        Check.False(view.WantsRead, "After the flow ended the calibration is not read again by itself.");
        Console.WriteLine("  wpd-calibration-screen read times held");
    }

    private static async Task AnAgentWithoutTheCalibrationShowsNothingAndIsNotAskedAsync()
    {
        // A client that has no calibration part: nothing is sent to it and nothing is shown.
        var plain = new PlainClient();
        var view = NewView(plain);
        Check.True(view.WantsRead, "Before the first question a read is wanted.");
        await view.ReadAsync(CancellationToken.None);
        view.SetStage(WpdCameraAgentProtocolV3.Stage);
        Check.True(!view.IsSupported && !view.IsActive && !view.IsOffered && view.Choices.Count == 0 && view.Chip is null,
            "An Agent without the calibration shows none.");
        Check.False(view.WantsRead, "An Agent without the calibration is not asked again.");
        view.SetEntranceShown(true);
        Check.False(view.WantsRead, "Not even while the setup page is open.");
        Check.True(plain.Log.Count == 0, "Nothing was sent to the Agent.");
        view.Reset();
        Check.False(view.WantsRead, "Losing the state does not make the Agent be asked again.");

        // An Agent whose client has the part but answers that the operation is unsupported: asked once.
        var refusing = new Client();
        view = NewView(refusing);
        await view.ReadAsync(CancellationToken.None);
        view.SetStage(WpdCameraAgentProtocolV3.Stage);
        Check.True(!view.IsSupported && !view.WantsRead && view.Choices.Count == 0 && !view.IsOffered, "UnsupportedOperation: no entrance, not asked again.");
        view.SetEntranceShown(true);
        Check.False(view.WantsRead, "UnsupportedOperation is final.");
        Check.Equal(1, refusing.Reads);

        // An Agent that does not answer the first question: asked a few times, then taken as having none.
        var silent = new Client { OnRead = _ => throw new IOException("no answer") };
        view = NewView(silent);
        await view.ReadAsync(CancellationToken.None);
        await view.ReadAsync(CancellationToken.None);
        Check.True(view.WantsRead && !view.IsSupported, "A question without an answer is asked again.");
        await view.ReadAsync(CancellationToken.None);
        Check.True(!view.WantsRead && !view.IsSupported, "After three questions without an answer the Agent is taken as having none.");

        // An Agent that has it and then does not answer: what the screen shows stays, and the next state read asks again.
        var flaky = new Client { Current = Make(WpdV3CalibrationPhase.Guide, 2, choices: [Choice(WpdV3RecalibrationAction.ShootMat), Choice(WpdV3RecalibrationAction.Leave)]) };
        view = NewView(flaky);
        await view.ReadAsync(CancellationToken.None);
        view.SetStage(WpdCameraAgentProtocolV3.Stage);
        flaky.OnRead = _ => throw new TimeoutException();
        await view.ReadAsync(CancellationToken.None);
        Check.True(view.IsSupported && view.IsActive && view.WantsRead, "A read that got no answer changes nothing on the screen.");

        // An answer that breaks the agreement is the caller's to handle: it comes up as it is.
        flaky.OnRead = _ => throw new HardwareProtocolViolationException("InvalidPayload", "broken");
        var raised = false;
        try
        {
            await view.ReadAsync(CancellationToken.None);
        }
        catch (HardwareProtocolViolationException)
        {
            raised = true;
        }

        Check.True(raised, "A violation of the agreement is not swallowed by the read.");
        Console.WriteLine("  wpd-calibration-screen an Agent without the calibration is left alone");
    }

    // ---- who may send ----------------------------------------------------------------------------------------

    private static async Task NothingIsSentWithoutStageScreenConsentAndAnEnabledChoiceAsync()
    {
        var combinations = 0;
        foreach (var (name, flow) in Samples())
        {
            foreach (var action in Enum.GetValues<WpdV3RecalibrationAction>())
            {
                var client = new Client();
                var allowed = true;
                var view = await ReadyViewAsync(client, flow, () => allowed);
                var offeredAndEnabled = flow.Choices.Any(choice => choice.Action == action && choice.Enabled);
                Check.Equal(offeredAndEnabled, view.PressCommand.CanExecute(action));

                allowed = false;
                view.NotifyScreenChanged();
                Check.False(view.PressCommand.CanExecute(action), $"{name}: the screen does not allow {action}.");
                Press(view, action);
                allowed = true;

                foreach (int? stage in new int?[] { null, 2, 4 })
                {
                    view.SetStage(stage);
                    Check.False(view.PressCommand.CanExecute(action), $"{name}: an Agent of stage {stage} cannot be pressed.");
                    Press(view, action);
                }

                view.SetStage(WpdCameraAgentProtocolV3.Stage);
                client.IsDistrusted = true;
                view.NotifyScreenChanged();
                Check.False(view.PressCommand.CanExecute(action), "An Agent that is not trusted is not pressed.");
                Press(view, action);
                client.IsDistrusted = false;

                view.Reset();
                Check.False(view.PressCommand.CanExecute(action), "No state, no press.");
                Press(view, action);
                Check.Equal(0, client.Presses.Count);
                combinations++;
            }
        }

        // A parameter that is not an action is not a press.
        var one = await ReadyViewAsync(new Client(), Samples().First(item => item.Flow.Choices.Any(choice => choice.Enabled)).Flow);
        Check.False(one.PressCommand.CanExecute(null), "The command takes an action.");
        Check.False(one.PressCommand.CanExecute("Open"), "The command takes an action, not a word.");

        // A decision of an answer that has no outcome has nothing to name and is not sent.
        var noOutcome = new Client();
        var broken = await ReadyViewAsync(noOutcome, Make(WpdV3CalibrationPhase.Result, 3, choices: [Choice(WpdV3RecalibrationAction.Use)]));
        Check.False(broken.PressCommand.CanExecute(WpdV3RecalibrationAction.Use), "A decision without an outcome is not pressed.");
        Press(broken, WpdV3RecalibrationAction.Use);
        Check.Equal(0, noOutcome.Presses.Count);
        Console.WriteLine($"  wpd-calibration-screen {combinations} combinations sent nothing");
    }

    // ---- what a press sends ------------------------------------------------------------------------------

    private static WpdV3RecalibrationPress Expected(WpdV3RecalibrationAction action, WpdV3Calibration flow) => action switch
    {
        WpdV3RecalibrationAction.Open => new() { Action = action },
        _ when IsDecision(action) => new() { Action = action, SeenFlowSerial = flow.FlowSerial, SeenOutcomeId = flow.Outcome!.OutcomeId },
        _ => new() { Action = action, SeenFlowSerial = flow.FlowSerial },
    };

    private static async Task EachPressIsSentOnceWithTheTokensOfTheAnswerAsync()
    {
        var sent = 0;
        var actions = new HashSet<WpdV3RecalibrationAction>();
        foreach (var (name, flow) in Samples())
        {
            foreach (var choice in flow.Choices.Where(choice => choice.Enabled))
            {
                actions.Add(choice.Action);
                // The read that follows the press does not answer, so the screen does not yet hold an answer that is newer than the press.
                var client = new Client();
                var view = await ReadyViewAsync(client, flow);
                client.OnRead = _ => throw new IOException("no answer");
                Check.Equal(0, client.Presses.Count);
                await Task.Yield();
                Check.Equal(0, client.Presses.Count);

                Press(view, choice.Action);
                Check.Equal(1, client.Presses.Count);
                Check.Equal(Expected(choice.Action, flow), client.Presses.Single());
                Check.True(client.Log.SequenceEqual(["read", $"press:{choice.Action}", "read"]), $"{name}: one press and one read ({string.Join(",", client.Log)}).");

                // Once: neither the same click again nor any other button works until a newer answer is read.
                Check.False(view.PressCommand.CanExecute(choice.Action), $"{name}: the same press waits for a newer answer.");
                Press(view, choice.Action);
                foreach (var other in flow.Choices)
                {
                    Check.False(view.PressCommand.CanExecute(other.Action), $"{name}: nothing else is pressed against the same answer.");
                    Press(view, other.Action);
                }

                Check.Equal(1, client.Presses.Count);

                // The next answer that is read (a new object) ends the wait; the press is still not sent by itself.
                client.OnRead = null;
                client.Current = flow;
                await view.ReadAsync(CancellationToken.None);
                Check.Equal(1, client.Presses.Count);
                Check.True(view.PressCommand.CanExecute(choice.Action), $"{name}: a newer answer lets the person press again.");
                sent++;
            }
        }

        Check.Equal(Enum.GetValues<WpdV3RecalibrationAction>().Length, actions.Count);
        Check.True(sent >= 13, "Every kind of press was made.");
        Console.WriteLine($"  wpd-calibration-screen {sent} presses sent once each");
    }

    private static async Task ARefusedOrBrokenPressIsReportedAndTheAgentIsReadAgainAsync()
    {
        var shown = Make(WpdV3CalibrationPhase.Guide, 4,
            choices: [Choice(WpdV3RecalibrationAction.ShootMat), Choice(WpdV3RecalibrationAction.Leave)]);
        var afterRefusal = Make(WpdV3CalibrationPhase.Guide, 4, rows: [Row("note", "rows-guide-1"), Row("refusal", "refusal-row-text")],
            choices: shown.Choices);

        async Task<(WpdCalibrationPressProblem? Problem, WpdV3Refusal? Refusal, int Presses, int Reads, WpdCalibrationViewModel View, Client Fake)> Run(
            Func<Task<WpdV3Reply<WpdV3PressResult>>> behavior)
        {
            var client = new Client();
            var view = await ReadyViewAsync(client, shown);
            client.OnPress = _ =>
            {
                client.Current = afterRefusal;
                return behavior();
            };
            WpdCalibrationPressProblem? problem = null;
            WpdV3Refusal? reported = null;
            view.ProblemReported = (kind, given) =>
            {
                problem = kind;
                reported = given;
                return Task.CompletedTask;
            };
            Press(view, WpdV3RecalibrationAction.ShootMat);
            await Task.Yield();
            return (problem, reported, client.Presses.Count, client.Reads, view, client);
        }

        // Refused: the reason is a row of the calibration read again after the answer. No sentence comes from the refusal.
        var sentRefusal = new WpdV3Refusal
        {
            ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
            Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed],
            Code = WpdCameraAgentProtocolV3.PressNotAllowedCodes[0],
            Text = null,
        };
        var refused = await Run(() => Task.FromResult(WpdV3Reply<WpdV3PressResult>.Refused(sentRefusal)));
        Check.Equal(WpdCalibrationPressProblem.Refused, refused.Problem!.Value);
        Check.True(ReferenceEquals(sentRefusal, refused.Refusal), "The refusal is handed on as it came.");
        Check.Equal(1, refused.Presses);
        Check.Equal(2, refused.Reads);
        Check.True(refused.View.Rows.Any(row => row.Kind == "refusal" && row.Text == "refusal-row-text"), "The refusal line is the row the Agent gave after the refusal.");
        Check.True(refused.View.PressCommand.CanExecute(WpdV3RecalibrationAction.ShootMat), "The person may decide again on the newer answer.");

        // Taken: nothing is reported, one press, one read.
        var succeeded = await Run(() => Task.FromResult(Taken()));
        Check.True(succeeded.Problem is null && succeeded.Presses == 1 && succeeded.Reads == 2, "A press that went through reports nothing, and is read once after.");

        // No answer: reported as unconfirmed, never sent again, and no read of its own (the next state read settles it).
        foreach (var lostBehavior in new Func<Task<WpdV3Reply<WpdV3PressResult>>>[] { () => throw new TimeoutException(), () => throw new IOException() })
        {
            var lost = await Run(lostBehavior);
            Check.Equal(WpdCalibrationPressProblem.Unconfirmed, lost.Problem!.Value);
            Check.Equal(1, lost.Presses);
            Check.Equal(1, lost.Reads);
            Check.True(lost.View.WantsRead, "A press that was not answered is settled by the next read.");
            Check.False(lost.View.PressCommand.CanExecute(WpdV3RecalibrationAction.ShootMat), "A press that was not answered is not sent again.");
            Press(lost.View, WpdV3RecalibrationAction.ShootMat);
            Check.Equal(1, lost.Fake.Presses.Count);
            await lost.View.ReadAsync(CancellationToken.None);
            Check.True(lost.View.PressCommand.CanExecute(WpdV3RecalibrationAction.ShootMat), "A newer answer ends the wait.");
        }

        var broken = await Run(() => throw new HardwareProtocolViolationException("InvalidPayload", "broken"));
        Check.Equal(WpdCalibrationPressProblem.AgreementBroken, broken.Problem!.Value);
        Check.Equal(1, broken.Presses);
    }

    // A press that waits for the one line to the Agent is sent only if the screen still shows the same flow and the Agent still offers the
    // choice when its turn comes.
    private static async Task AnAnswerThatChangedWhileWaitingIsNotPressedAgainstAsync()
    {
        var shown = Make(WpdV3CalibrationPhase.Guide, 4,
            choices: [Choice(WpdV3RecalibrationAction.ShootMat), Choice(WpdV3RecalibrationAction.Leave)]);
        const WpdV3RecalibrationAction Action = WpdV3RecalibrationAction.ShootMat;

        // 1) The flow changed: nothing is sent.
        var client = new Client();
        var io = new SemaphoreSlim(1, 1);
        var view = await ReadyViewAsync(client, shown, io: io);
        await io.WaitAsync();
        Press(view, Action);
        Check.Equal(0, client.Presses.Count);
        client.Current = shown with { FlowSerial = shown.FlowSerial + 1 };
        await view.ReadAsync(CancellationToken.None);
        io.Release();
        await TestWaits.PollUntilAsync(() => view.PressCommand.CanExecute(Action), "the waiting press ended");
        Check.Equal(0, client.Presses.Count);

        // 2) The Agent no longer offers the choice: nothing is sent.
        client = new Client();
        io = new SemaphoreSlim(1, 1);
        view = await ReadyViewAsync(client, shown, io: io);
        await io.WaitAsync();
        Press(view, Action);
        client.Current = shown with { Choices = [] };
        await view.ReadAsync(CancellationToken.None);
        io.Release();
        await io.WaitAsync();
        io.Release();
        await Task.Yield();
        Check.Equal(0, client.Presses.Count);

        // 3) A newer answer of the same flow that still offers it: it is sent once, with the tokens the person saw.
        client = new Client();
        io = new SemaphoreSlim(1, 1);
        view = await ReadyViewAsync(client, shown, io: io);
        await io.WaitAsync();
        Press(view, Action);
        client.Current = shown with { };
        await view.ReadAsync(CancellationToken.None);
        io.Release();
        await TestWaits.PollUntilAsync(() => client.Presses.Count == 1, "the waiting press was sent");
        await io.WaitAsync();
        io.Release();
        Check.Equal(1, client.Presses.Count);
        Check.Equal(Expected(Action, shown), client.Presses.Single());
    }

    // ---- the pictures of an outcome ---------------------------------------------------------------------

    private static async Task PicturesAreOpenedOnlyAfterTheDigestAndLengthMatchAsync()
    {
        const string RunId = "run-12-34";
        var temp = Directory.CreateTempSubdirectory("a0-calibration-screen-");
        try
        {
            byte[] sampleBytes = [0xff, 0xd8, 0xff, 0xe0, 1, 2, 3, 0xff, 0xd9];
            byte[] cropsBytes = [0x89, 0x50, 0x4e, 0x47, 9, 8, 7, 6];
            var run = Path.Combine(temp.FullName, "A0CameraStitcher", "operator-wpd", "pairs", RunId, "recalibration");
            Directory.CreateDirectory(Path.Combine(run, "review"));
            File.WriteAllBytes(Path.Combine(run, "review", "uncalibrated-review.jpg"), sampleBytes);
            File.WriteAllBytes(Path.Combine(run, "seam-crops.png"), cropsBytes);
            WpdV3OutcomeImage Named(WpdV3OutcomePart part, byte[] bytes) =>
                new() { Part = part, Sha256 = Convert.ToHexString(SHA256.HashData(bytes)), Bytes = bytes.Length };

            var decoded = new List<byte[]>();
            WpdCalibrationPicture? Decode(byte[] bytes)
            {
                lock (decoded)
                {
                    decoded.Add(bytes);
                }

                var drawing = new DrawingImage(new GeometryDrawing(Brushes.White, null, new RectangleGeometry(new System.Windows.Rect(0, 0, 4, 3))));
                drawing.Freeze();
                return new WpdCalibrationPicture(drawing, bytes.Length == sampleBytes.Length ? 1000 : 200);
            }

            var result = Make(WpdV3CalibrationPhase.Result, 4,
                choices: [Choice(WpdV3RecalibrationAction.Use), Choice(WpdV3RecalibrationAction.Retake),
                    Choice(WpdV3RecalibrationAction.Quit, safe: true)],
                outcome: Outcome(7, RunId,
                    [Named(WpdV3OutcomePart.Sample, sampleBytes), Named(WpdV3OutcomePart.SeamCrops, cropsBytes)],
                    new WpdV3SeamColumns { NewPx = 250, PreviousPx = 500 }));

            // The files match: both are opened, decoded once each from the checked bytes, and the lines sit at their shares.
            var client = new Client();
            var view = await ReadyViewAsync(client, result, localAppData: temp.FullName, decoder: Decode);
            await TestWaits.PollUntilAsync(() => view.SampleImage is not null && view.SeamCropsImage is not null, "both pictures are shown");
            Check.Equal(2, decoded.Count);
            Check.True(decoded.Any(bytes => bytes.AsSpan().SequenceEqual(sampleBytes)) && decoded.Any(bytes => bytes.AsSpan().SequenceEqual(cropsBytes)),
                "The decoder is given the bytes of the files that checked out.");
            Check.Equal(0.25, view.NewSeamFraction!.Value);
            Check.Equal(0.5, view.PreviousSeamFraction!.Value);

            // A second answer of the same outcome does not read the files again.
            await view.ReadAsync(CancellationToken.None);
            await Task.Delay(100);
            Check.Equal(2, decoded.Count);

            // A digest that does not match: no picture, and the decoder is not given the file.
            decoded.Clear();
            var wrong = result with
            {
                Outcome = result.Outcome! with
                {
                    Images = [Named(WpdV3OutcomePart.Sample, [.. sampleBytes, 0]), Named(WpdV3OutcomePart.SeamCrops, [.. cropsBytes, 0])],
                },
            };
            var mismatched = await ReadyViewAsync(new Client(), wrong, localAppData: temp.FullName, decoder: Decode);
            await Task.Delay(300);
            Check.True(mismatched.SampleImage is null && mismatched.SeamCropsImage is null && decoded.Count == 0,
                "A file that does not match what the Agent named is not shown and not decoded.");
            Check.True(mismatched.NewSeamFraction is null, "No line is drawn over a picture that is not shown.");

            // Leaving the outcome drops the pictures.
            client.Current = Make(WpdV3CalibrationPhase.Idle, 5, choices: [Choice(WpdV3RecalibrationAction.Open)]);
            await view.ReadAsync(CancellationToken.None);
            Check.True(view.SampleImage is null && view.SeamCropsImage is null, "No outcome, no picture.");
            view.Close();
            mismatched.Close();
        }
        finally
        {
            temp.Delete(recursive: true);
        }
    }

    // ---- the end of the Agent --------------------------------------------------------------------------------

    private sealed class FakeProcess : IWpdAgentProcess
    {
        public int Id => 1;
        public bool HasExited => false;
        public int? ExitCode => null;
        public bool TryTerminate(TimeSpan wait) => throw new NotSupportedException();
        public void Dispose() { }
    }

    private sealed class UnusedTransport : IHardwareCameraAgentTransport
    {
        public Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default) => throw new NotSupportedException();
    }

    private static WpdV3StateResult QuietState(bool startOffered)
    {
        var state = WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(
            File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v3", "state-initial.response.json")),
            "wd-0002", ["CAM-A", "CAM-B"]).Value!;
        Check.True(state.Capture.Status is WpdV3CaptureStatus.None or WpdV3CaptureStatus.Ended &&
                   state.Cameras.All(camera => camera.State == WpdCameraState.Stopped) &&
                   state.Presses.Any(press => press.Press == WpdV3Press.StartLive && press.Allowed),
            "The quiet state sample has no capture, stopped cameras and the live start offered.");
        return startOffered
            ? state
            : state with
            {
                Presses = [.. state.Presses.Select(press => press.Press == WpdV3Press.StartLive
                    ? press with { Allowed = false, Reason = "start-not-offered" } : press)],
            };
    }

    // The shutdown sends the one stop that it always sent, and ends only when no capture is open, every camera is stopped and either the
    // live start is offered again or the calibration waits for a person at its result. A flow that shoots, computes, commits or composes
    // keeps it waiting, and an Agent without the calibration is never asked about it.
    private static async Task TheShutdownWaitsWhileTheAgentWorksAsync()
    {
        var options = new WpdAgentLifecycleOptions { StopPollAttempts = 1, MaxStopPresses = 1 };

        async Task<(bool Ended, PlainClient Fake, int Reads)> Shut(PlainClient client, WpdV3StateResult state)
        {
            client.States.Enqueue(state);
            using var process = new FakeProcess();
            var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
            var talk = new WpdAgentTalkV3(_ => client, options, (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
            run.Attach(talk.CreateClient(run, new UnusedTransport()));
            var ended = await talk.StopAndWaitAsync(run, CancellationToken.None);
            Check.True(client.Log.Count > 0 && client.Log[0] == $"press:{WpdV3Press.StopLive}" && client.Log.All(entry => entry != "press:Recalibration"),
                "The shutdown sends the stop and no press of the calibration.");
            Check.True(run.PressAttempted && !run.TryBeginEnding(), "A press may have reached the Agent; its process is not terminated.");
            return (ended, client, (client as Client)?.Reads ?? 0);
        }

        var checkedPhases = 0;
        foreach (var (name, flow) in Samples())
        {
            // The live start is offered: the shutdown ends without asking about the calibration.
            var offered = await Shut(new Client { Current = flow, AcceptedHello = Hello() }, QuietState(startOffered: true));
            Check.True(offered.Ended && offered.Reads == 0, $"{name}: with the live start offered the shutdown ends and does not read the calibration.");

            // The live start is not offered: only a calibration that waits at its result lets it end.
            var waiting = await Shut(new Client { Current = flow, AcceptedHello = Hello() }, QuietState(startOffered: false));
            Check.Equal(flow.Phase == WpdV3CalibrationPhase.Result, waiting.Ended);
            Check.Equal(1, waiting.Reads);
            checkedPhases++;
        }

        // An Agent without the calibration, and one whose read does not answer: the shutdown keeps waiting.
        var plain = await Shut(new PlainClient(), QuietState(startOffered: false));
        Check.False(plain.Ended, "An Agent without the calibration and without the live start keeps the shutdown waiting.");
        var silent = await Shut(new Client { OnRead = _ => throw new IOException() }, QuietState(startOffered: false));
        Check.False(silent.Ended, "A calibration that does not answer keeps the shutdown waiting.");
        Check.True(checkedPhases >= 10, "Every phase was tried.");

        // The client of the product always has the part, so an Agent without the calibration answers the read as unsupported. A shutdown that
        // keeps waiting for three reads of the state asks it at most once, and not at all when it already said so while it was connected.
        async Task<(bool Ended, int Reads)> ShutWaitingThreeTimes(bool askedWhileConnected)
        {
            var refusing = new Client { AcceptedHello = Hello() };
            for (var count = 0; count < 3; count++)
            {
                refusing.States.Enqueue(QuietState(startOffered: false));
            }

            using var process = new FakeProcess();
            var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
            var talk = new WpdAgentTalkV3(_ => refusing, new WpdAgentLifecycleOptions { StopPollAttempts = 3, MaxStopPresses = 1 },
                (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
            var wrapped = talk.CreateClient(run, new UnusedTransport());
            run.Attach(wrapped);
            if (askedWhileConnected)
            {
                var first = await ((IWpdCalibrationClient)wrapped).ReadCalibrationAsync();
                Check.True(first.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    "The Agent refuses the read as unsupported while connected.");
            }

            var ended = await talk.StopAndWaitAsync(run, CancellationToken.None);
            return (ended, refusing.Reads);
        }

        var askedInShutdown = await ShutWaitingThreeTimes(askedWhileConnected: false);
        Check.True(!askedInShutdown.Ended && askedInShutdown.Reads == 1,
            $"An Agent that refuses the calibration read is asked once in the shutdown, not at every wait ({askedInShutdown.Reads} reads).");
        var askedWhenConnected = await ShutWaitingThreeTimes(askedWhileConnected: true);
        Check.True(!askedWhenConnected.Ended && askedWhenConnected.Reads == 1,
            $"An Agent that refused the read while connected is not asked in the shutdown (one read in all, {askedWhenConnected.Reads}).");
    }

    // ---- the list of choices -----------------------------------------------------------------------------

    private static async Task ChoicesAreKeptWhileTheAgentOffersTheSameAsync()
    {
        var flow = Samples().First(item => item.Flow.Choices.Count >= 2).Flow;
        var client = new Client();
        var view = await ReadyViewAsync(client, flow);
        var first = view.Choices;
        await view.ReadAsync(CancellationToken.None);
        Check.True(first.Zip(view.Choices).All(pair => ReferenceEquals(pair.First, pair.Second)),
            "The same offer is not made again, so the first focus stays where it is.");
        client.Current = flow with { FlowSerial = flow.FlowSerial + 1 };
        await view.ReadAsync(CancellationToken.None);
        Check.True(!first.Zip(view.Choices).Any(pair => ReferenceEquals(pair.First, pair.Second)), "A new flow offers its choices anew.");
    }

    // ---- the source ---------------------------------------------------------------------------------------

    private static void TheSourceSendsOnlyInTheOneCommandAndHoldsNoSentence()
    {
        var root = new DirectoryInfo(AppContext.BaseDirectory);
        while (root is not null && !File.Exists(Path.Combine(root.FullName, "AGENTS.md")))
        {
            root = root.Parent;
        }

        Check.True(root is not null, "The repository root was found above the test binary.");
        var source = File.ReadAllText(Path.Combine(root!.FullName, "src", "m3", "OperatorShell", "ViewModels", "WpdCalibrationViewModel.cs"));
        Check.Equal(1, source.Split("RecalibrationAsync(").Length - 1);
        Check.Equal(1, source.Split("ReadCalibrationAsync(").Length - 1);

        foreach (var word in new[] { "PressAsync(WpdV3Press", "CapturePairAsync", "StepPositionAsync", "ReleaseCameraHoldAsync",
                     "ApproveCaptureSettingsAsync", "ReturnToAutomaticAsync", "HelloAsync", "GetStateAsync" })
        {
            Check.False(source.Contains(word, StringComparison.Ordinal), $"The calibration screen does not send '{word}'.");
        }

        Check.False(
            source.Any(character => character is >= '぀' and <= 'ヿ' or >= '一' and <= '鿿' or >= '＀' and <= '￯'),
            "The calibration screen holds no Japanese character: its words are the Agent's.");

        // The rest of the app does not send a Recalibration press and does not press the calibration command for the person: the one command
        // of the calibration screen is the only way to send, and a press is made only by the person's choice.
        foreach (var name in new[] { Path.Combine("ViewModels", "WpdCaptureStageViewModel.cs"), Path.Combine("ViewModels", "OperatorShellViewModel.cs"),
                     "MainWindow.xaml.cs" })
        {
            var other = File.ReadAllText(Path.Combine(root!.FullName, "src", "m3", "OperatorShell", name));
            Check.Equal(0, other.Split("RecalibrationAsync(").Length - 1);
            Check.Equal(0, other.Split("PressCommand.Execute").Length - 1);
        }

        // Having a result is not being shown: no XAML binds the stage's "is a result held" (the picture and the rows of a result are shown by
        // IsResultPanelVisible alone, so the picture is never shown without its unconfirmed row). The old name of it is gone as well.
        var xamlFiles = Directory.EnumerateFiles(Path.Combine(root!.FullName, "src", "m3"), "*.xaml", SearchOption.AllDirectories)
            .Where(path => !path.Contains($"{Path.DirectorySeparatorChar}obj{Path.DirectorySeparatorChar}", StringComparison.OrdinalIgnoreCase) &&
                           !path.Contains($"{Path.DirectorySeparatorChar}bin{Path.DirectorySeparatorChar}", StringComparison.OrdinalIgnoreCase))
            .ToArray();
        Check.True(xamlFiles.Length > 0, "The XAML files of the app were found.");
        foreach (var xaml in xamlFiles)
        {
            var markup = File.ReadAllText(xaml);
            Check.False(markup.Contains("IsResultVisible", StringComparison.Ordinal) || markup.Contains("HasHeldResult", StringComparison.Ordinal),
                $"No XAML binds whether a result is held ({Path.GetFileName(xaml)}).");
        }

        // It judges nothing: no verdict, no mark, no measured number is read, and nothing reads a file, a setting or the environment on its own.
        // It builds no sentence from a refusal either: the reason of a refusal is a row of the calibration read again after it.
        foreach (var word in new[] { ".Verdict", ".Mark", "UnverifiedKind", "Sequence", "MaxPx", "LinePx", "GetEnvironmentVariable", "Registry",
                     "GetCommandLineArgs", "Process.Start", "File.Write", "File.Delete", "Directory.Create", "BitmapEncoder", "RenderTargetBitmap",
                     ".Detail", ".Code", "Refusal?.Text", "refusal.Text", ".PressRefusals" })
        {
            Check.False(source.Contains(word, StringComparison.Ordinal), $"The calibration screen does not read or write '{word}'.");
        }
    }
}
