using System.Reflection;
using System.Text;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// Tests for the display types of the joined video stage (Issue #351, stage 2) and for the rule that decides whether the
/// hand step buttons can be pressed. Every input is read from the samples under <c>tests/fixtures/wpd-camera-agent-v2</c>
/// (the answers an Agent of that stage gives) by the real codec and mapped to the display types by the real mapping, and
/// the screen side comes from the real <see cref="OperatorReadinessEvaluator.Evaluate"/>, not from a hand-made decision.
/// The last test checks that nothing in the shipped path builds or reads these types yet.
/// </summary>
static class LiveCompositeStatusTests
{
    private static readonly string FixtureDirectory =
        Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v2");

    /// <summary>
    /// The day the screen side is evaluated on. It is made from a day count, so the walk does not depend on the clock
    /// and no calendar date is written in the test.
    /// </summary>
    private static readonly DateOnly FixedToday = DateOnly.FromDayNumber(740_000);

    private static readonly string[] StateSamples =
    [
        "initial", "idle", "live", "live-stepped", "live-hand-refused", "live-not-built", "failed",
    ];

    private static readonly string[] NewTypeNames =
    [
        nameof(LiveCompositeStatus), nameof(LiveCompositeDrawState), nameof(LiveCompositePlacementSource),
        nameof(LiveCompositeLevelMark), nameof(LiveCompositeRow), nameof(LiveCompositePlacement),
        nameof(LiveCompositeLevel), nameof(LiveCompositePressPermission), nameof(LiveCompositePicture),
        nameof(LiveHandStepDirection), nameof(LiveHandStepSize), nameof(LiveHandStepOption),
        nameof(LiveHandStepRequest), nameof(LiveHandStepTable), nameof(LiveHandStepCamera),
        nameof(LiveCompositeStatusFromWpdV2),
    ];

    // ---- Reading the samples -------------------------------------------------------------------

    internal static byte[] ReadBytes(string name)
    {
        var path = Path.Combine(FixtureDirectory, name);
        Check.True(File.Exists(path), $"The sample '{name}' was not copied next to the test binary.");
        return File.ReadAllBytes(path);
    }

    internal static string ReadSample(string name) => new UTF8Encoding(false, true).GetString(ReadBytes(name));

    internal static JsonNode Payload(string name) => JsonNode.Parse(ReadBytes(name))!["payload"]!;

    private static JsonNode StepPositionPress(JsonNode payload) =>
        payload["presses"]!.AsArray().Single(press => press!["press"]!.GetValue<string>() == "StepPosition")!;

    internal static string RequestIdOf(string requestFile) => JsonNode.Parse(ReadBytes(requestFile))!["requestId"]!.GetValue<string>();

    /// <summary>What the real codec reads from the hello sample.</summary>
    internal static WpdV2HelloResult Hello()
    {
        var reply = WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(
            ReadSample("hello.response.json"), RequestIdOf("hello.request.json"));
        Check.True(reply.Succeeded, "The hello sample must be accepted by the codec.");
        return reply.Value!;
    }

    /// <summary>What the real codec reads from one state sample, against the aliases the hello sample lists.</summary>
    internal static WpdV2StateResult State(string sample)
    {
        var reply = WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(
            ReadSample($"state-{sample}.response.json"), RequestIdOf("state.request.json"), Hello().Cameras);
        Check.True(reply.Succeeded, $"The state sample '{sample}' must be accepted by the codec.");
        return reply.Value!;
    }

    /// <summary>The status the screen gets from the hello sample (its stage replaced by <paramref name="stage"/>) and one state sample.</summary>
    internal static LiveCompositeStatus BuildStatus(string sample, int stage = LiveCompositeStatus.CompositeStage) =>
        LiveCompositeStatusFromWpdV2.ToStatus(Hello() with { Stage = stage }, State(sample));

    internal static LiveHandStepTable BuildTable() => LiveCompositeStatusFromWpdV2.ToHandStepTable(Hello());

    /// <summary>The picture of the picture sample (frame 12, drawn at position serial 2), as the screen makes it.</summary>
    internal static LiveCompositePicture SamplePicture()
    {
        var reply = WpdCameraAgentProtocolV2Codec.DeserializeCompositeFrameResponse(
            ReadSample("composite-frame.response.json"), RequestIdOf("composite-frame.request.json"));
        Check.True(reply.Succeeded, "The picture sample must be accepted by the codec.");
        return LiveCompositeStatusFromWpdV2.ToPicture(reply.Value!);
    }

    /// <summary>A picture at a chosen number and position serial, made the only way a picture is made: from the Agent's picture answer.</summary>
    internal static LiveCompositePicture PictureAt(int frameNumber, int placementSerial) =>
        LiveCompositeStatusFromWpdV2.ToPicture(new WpdV2CompositeFrameResult
        {
            FrameNumber = frameNumber,
            PlacementSerial = placementSerial,
            Width = 32,
            Height = 16,
            Jpeg = [0xFF, 0xD8, 0xFF, 0xD9],
        });

    internal static LiveHandStepDirection DirectionOf(string name) => name switch
    {
        "left" => LiveHandStepDirection.Left,
        "right" => LiveHandStepDirection.Right,
        "up" => LiveHandStepDirection.Up,
        "down" => LiveHandStepDirection.Down,
        "rotateCcw" => LiveHandStepDirection.RotateCcw,
        "rotateCw" => LiveHandStepDirection.RotateCw,
        _ => throw new InvalidOperationException($"The sample has an unknown direction '{name}'."),
    };

    internal static LiveHandStepSize SizeOf(string name) => name switch
    {
        "fine" => LiveHandStepSize.Fine,
        "coarse" => LiveHandStepSize.Coarse,
        "pixel" => LiveHandStepSize.Pixel,
        _ => throw new InvalidOperationException($"The sample has an unknown step size '{name}'."),
    };

    private static void SameBytes(string expected, string actual, string what)
    {
        Check.True(
            Encoding.UTF8.GetBytes(expected).AsSpan().SequenceEqual(Encoding.UTF8.GetBytes(actual)),
            $"{what} must reach the screen byte for byte.");
    }

    private static void FoundInFile(byte[] file, string text, string what)
    {
        Check.True(
            file.AsSpan().IndexOf(Encoding.UTF8.GetBytes(text)) >= 0,
            $"{what} must be bytes that are in the sample file.");
    }

    // ---- The screen side: the real evaluator over real snapshots ---------------------------------

    private static ReadinessSnapshot Snapshot(bool safetyAcknowledged, bool inspectionRequired) => new()
    {
        SafetyAcknowledged = safetyAcknowledged,
        CapturePlan = CapturePlan.Dual(),
        Cameras =
        [
            new CameraReadiness("CAM-A", true, true, true, true),
            new CameraReadiness("CAM-B", true, true, true, true),
        ],
        Profile = new RigProfileReadiness("RIG-TEST", "1", FixedToday.AddDays(365), true, true),
        Setup = new SetupAssessment(SetupAssessmentStatus.ReadyWithCorrection, "within bounds", ["rotation -0.2"], []),
        OutputDirectory = "simulated-output",
        OutputDirectoryValid = true,
        HasActiveTransaction = false,
        CameraStateRequiresInspection = inspectionRequired,
        Notices = [],
    };

    private sealed record Screen(
        string Name,
        bool SafetyAcknowledged,
        bool InspectionRequired,
        OperatorUiState State,
        OperatorActionAvailability Availability)
    {
        /// <summary>"Not busy and consent given" written out from the flags, not read from the evaluator.</summary>
        public bool ExpectedPermit =>
            SafetyAcknowledged && !InspectionRequired && State is not (OperatorUiState.Capturing or OperatorUiState.Stitching);
    }

    private static List<Screen> Screens()
    {
        var today = FixedToday;
        var screens = new List<Screen>();
        foreach (var (label, acknowledged, inspection) in new[]
        {
            ("no consent", false, false),
            ("consent", true, false),
            ("consent, camera check pending", true, true),
        })
        {
            var snapshot = Snapshot(acknowledged, inspection);
            foreach (var state in Enum.GetValues<OperatorUiState>())
            {
                screens.Add(new Screen(
                    $"{label}/{state}",
                    acknowledged,
                    inspection,
                    state,
                    OperatorReadinessEvaluator.Evaluate(snapshot, state, today, hasExportableResult: true, canRestitch: true)));
            }
        }

        return screens;
    }

    // ---- 1. The Agent's words reach the screen unchanged -------------------------------------------

    public static Task AgentWordsReachTheScreenUnchangedAsync()
    {
        foreach (var sample in StateSamples)
        {
            var file = ReadBytes($"state-{sample}.response.json");
            var payload = JsonNode.Parse(file)!["payload"]!;
            var status = BuildStatus(sample);

            var rows = payload["composite"]!["rows"]!.AsArray();
            Check.Equal(rows.Count, status.Rows.Count);
            for (var index = 0; index < rows.Count; index++)
            {
                Check.Equal(rows[index]!["kind"]!.GetValue<string>(), status.Rows[index].Kind);
                var text = rows[index]!["text"]!.GetValue<string>();
                SameBytes(text, status.Rows[index].Text, $"The band row {index} of '{sample}'");
                FoundInFile(file, status.Rows[index].Text, $"The band row {index} of '{sample}'");
            }

            Check.Equal(LiveCompositeStatus.UnconfirmedRowKind, status.Rows[0].Kind);
            Check.True(payload["composite"]!["unconfirmed"]!.GetValue<bool>(), "The sample must say the joined video is not verified.");

            var levels = payload["level"]!.AsArray();
            Check.Equal(levels.Count, status.Levels.Count);
            for (var index = 0; index < levels.Count; index++)
            {
                Check.Equal(levels[index]!["alias"]!.GetValue<string>(), status.Levels[index].Alias);
                SameBytes(levels[index]!["position"]!.GetValue<string>(), status.Levels[index].Position, $"The position words {index} of '{sample}'");
                FoundInFile(file, status.Levels[index].Position, $"The position words {index} of '{sample}'");
                SameBytes(levels[index]!["text"]!.GetValue<string>(), status.Levels[index].Text, $"The level line {index} of '{sample}'");
                FoundInFile(file, status.Levels[index].Text, $"The level line {index} of '{sample}'");
            }

            var cameras = payload["stepPosition"]!["cameras"]!.AsArray();
            Check.Equal(cameras.Count, status.MovableCameras.Count);
            for (var index = 0; index < cameras.Count; index++)
            {
                Check.Equal(cameras[index]!["alias"]!.GetValue<string>(), status.MovableCameras[index].Alias);
                SameBytes(cameras[index]!["text"]!.GetValue<string>(), status.MovableCameras[index].Text, $"The words for a movable camera {index} of '{sample}'");
                FoundInFile(file, status.MovableCameras[index].Text, $"The words for a movable camera {index} of '{sample}'");
            }

            var press = StepPositionPress(payload);
            Check.Equal(press["allowed"]!.GetValue<bool>(), status.StepPosition.Allowed);
            SameBytes(press["reason"]!.GetValue<string>(), status.StepPosition.Reason, $"The reason of '{sample}'");
            if (status.StepPosition.Reason.Length > 0)
            {
                FoundInFile(file, status.StepPosition.Reason, $"The reason of '{sample}'");
            }

            Check.Equal(payload["composite"]!["frameNumber"]!.GetValue<int>(), status.FrameNumber);
            Check.Equal(payload["placement"]!["serial"]!.GetValue<int>(), status.Placement.Serial);
        }

        // The samples are one kind of text. Words with a space at either end, a full-width space, a no-break space,
        // a tab, doubled spaces and the longest sentence the agreement allows must come through the same way. They are
        // put into what the codec read (the codec's own checks on text are the codec's tests), so the mapping and the
        // display types are what is held to the bytes.
        var awkward = new[]
        {
            "  space at both ends  ",
            "　full-width space first and last　",
            " no-break space ",
            "tab\tinside  and  doubled spaces",
            "trailing newline\n",
            new string('あ', 170) + "ab",
        };
        Check.Equal(512, Encoding.UTF8.GetByteCount(awkward[^1]));
        var hello = Hello();
        var live = State("live");
        var idle = State("idle");
        Check.True(idle.Presses[2].Press == WpdV2Press.StepPosition, "The third press of a state is the hand step.");
        var today = FixedToday;
        foreach (var words in awkward)
        {
            var state = live with
            {
                Composite = live.Composite with
                {
                    Rows = [live.Composite.Rows[0], live.Composite.Rows[1] with { Text = words }, .. live.Composite.Rows.Skip(2)],
                },
                Level = [live.Level[0] with { Text = words, Position = words }, .. live.Level.Skip(1)],
                StepCameras = [live.StepCameras[0] with { Text = words }],
            };
            var status = LiveCompositeStatusFromWpdV2.ToStatus(hello, state);
            SameBytes(words, status.Rows[1].Text, "An awkward band row");
            SameBytes(words, status.Levels[0].Text, "An awkward level line");
            SameBytes(words, status.Levels[0].Position, "An awkward position word");
            SameBytes(words, status.MovableCameras[0].Text, "An awkward word for a movable camera");

            var refusedState = idle with { Presses = [idle.Presses[0], idle.Presses[1], idle.Presses[2] with { Reason = words }] };
            var refused = LiveCompositeStatusFromWpdV2.ToStatus(hello, refusedState);
            SameBytes(words, refused.StepPosition.Reason, "An awkward reason");
            var screen = OperatorReadinessEvaluator.Evaluate(
                Snapshot(true, false), OperatorUiState.Ready, today, hasExportableResult: false, canRestitch: false);
            var decision = OperatorReadinessEvaluator.EvaluatePositionStep(screen, refused, SamplePicture());
            Check.False(decision.Allowed, "The Agent's refusal must keep the press off.");
            SameBytes(words, decision.DisabledReason, "The reason the screen shows");
        }

        return Task.CompletedTask;
    }

    // ---- 2. Agent's permission AND the screen's permission AND the Agent's stage AND a picture ------

    public static Task StepPositionNeedsEveryPermissionAsync()
    {
        var screens = Screens();
        Check.Equal(30, screens.Count);
        Check.True(screens.Any(screen => screen.Availability.LiveView.Allowed), "The walk must include screens that allow the press.");
        Check.True(screens.Any(screen => !screen.Availability.LiveView.Allowed), "The walk must include screens that block the press.");
        foreach (var screen in screens)
        {
            Check.Equal(screen.ExpectedPermit, screen.Availability.LiveView.Allowed);
        }

        var picture = SamplePicture();
        var permitted = 0;
        var blockedByScreen = 0;
        var blockedByAgent = 0;
        var blockedByStage = 0;
        var blockedByPicture = 0;
        var refusingSamples = 0;
        var walked = 0;
        foreach (var screen in screens)
        {
            // No Agent word yet (a stage 1 Agent never sends one, and the client has nothing to build from).
            foreach (var shown in new[] { picture, null })
            {
                var none = OperatorReadinessEvaluator.EvaluatePositionStep(screen.Availability, null, shown);
                Check.False(none.Allowed, $"Without an Agent answer the press must stay off ({screen.Name}).");
                Check.Equal(OperatorIntegrationSlots.PositionStepDisabledReason, none.DisabledReason);
                blockedByStage++;
                walked++;
            }

            foreach (var sample in StateSamples)
            {
                var payload = Payload($"state-{sample}.response.json");
                var agentAllows = StepPositionPress(payload)["allowed"]!.GetValue<bool>();
                var agentReason = StepPositionPress(payload)["reason"]!.GetValue<string>();

                // Stage 1: every sample, every screen: the press never turns on, and the words are the placeholder's.
                var stageOne = OperatorReadinessEvaluator.EvaluatePositionStep(
                    screen.Availability, BuildStatus(sample, stage: 1), picture);
                Check.False(stageOne.Allowed, $"A stage 1 Agent must never turn the press on ({screen.Name}, {sample}).");
                Check.Equal(OperatorIntegrationSlots.PositionStepDisabledReason, stageOne.DisabledReason);
                blockedByStage++;
                walked++;

                // Any stage other than 2 is the same.
                foreach (var otherStage in new[] { 0, 3, int.MaxValue })
                {
                    var other = OperatorReadinessEvaluator.EvaluatePositionStep(
                        screen.Availability, BuildStatus(sample, otherStage), picture);
                    Check.False(other.Allowed, $"Only a stage 2 Agent can turn the press on ({screen.Name}, {sample}, stage {otherStage}).");
                    blockedByStage++;
                    walked++;
                }

                var stageTwo = OperatorReadinessEvaluator.EvaluatePositionStep(
                    screen.Availability, BuildStatus(sample), picture);
                walked++;
                Check.Equal(screen.ExpectedPermit && agentAllows, stageTwo.Allowed);
                if (stageTwo.Allowed)
                {
                    Check.Equal(string.Empty, stageTwo.DisabledReason);
                    permitted++;
                }
                else if (!screen.ExpectedPermit)
                {
                    SameBytes(screen.Availability.LiveView.DisabledReason, stageTwo.DisabledReason, "The screen's own reason");
                    Check.True(stageTwo.DisabledReason.Length > 0, "A blocked press must say why.");
                    blockedByScreen++;
                }
                else
                {
                    SameBytes(agentReason, stageTwo.DisabledReason, "The Agent's reason");
                    Check.True(stageTwo.DisabledReason.Length > 0, "A blocked press must say why.");
                    blockedByAgent++;
                }

                // No picture on the screen: whatever allowed the press before no longer does, and the screen says so.
                // When the screen or the Agent already blocks, their reason is the one shown.
                var noPicture = OperatorReadinessEvaluator.EvaluatePositionStep(
                    screen.Availability, BuildStatus(sample), null);
                walked++;
                Check.False(noPicture.Allowed, $"A press with no picture on the screen must stay off ({screen.Name}, {sample}).");
                if (!screen.ExpectedPermit)
                {
                    SameBytes(screen.Availability.LiveView.DisabledReason, noPicture.DisabledReason, "The screen's own reason");
                }
                else if (!agentAllows)
                {
                    SameBytes(agentReason, noPicture.DisabledReason, "The Agent's reason");
                }
                else
                {
                    SameBytes(LiveCompositeStatus.NoPictureOnScreen, noPicture.DisabledReason, "The words for a missing picture");
                    blockedByPicture++;
                }

                // The Agent refuses and gives no reason: such a refusal cannot be made, so there is no status to walk. The
                // 3 samples where the Agent refuses (initial, idle and failed) each carry a reason of their own.
                if (!agentAllows)
                {
                    Check.True(agentReason.Length > 0, "A refusal in the samples carries its reason.");
                    Check.Throws<ArgumentException>(() => LiveCompositePressPermission.Deny(string.Empty));
                    refusingSamples++;
                }
            }
        }

        Check.True(permitted > 0, "The walk must reach a permitted press, or it proves nothing.");
        Check.True(
            blockedByScreen > 0 && blockedByAgent > 0 && blockedByStage > 0 && blockedByPicture > 0,
            "The walk must reach every kind of block.");
        // 30 screens x (2 without an answer (with and without a picture)
        //   + 7 samples x (stage 1 + 3 other stages + stage 2 + stage 2 without a picture)).
        // The walk of a refusal that gave no reason (3 samples per screen) is gone: that status can no longer be made, and
        // the three refusing samples (initial, idle and failed) are counted on their own.
        Check.Equal(30 * (2 + (7 * 6)), walked);
        Check.Equal(30 * 3, refusingSamples);
        return Task.CompletedTask;
    }

    // The words "the camera program does not accept it now" are defined once in the source of the operator app: in the
    // stage 1 text of the shell. The stage 2 types, the rule and the mapping have no words of their own for a refusal
    // without a reason: the Agent's reason is shown as it is, or the refusal is not made.
    public static Task TheWordsForAnAgentThatGaveNoReasonAreDefinedOnceAsync()
    {
        const string Words = "カメラ用のプログラムが今は受け付けません";
        var root = FindRepositoryRoot();
        var holders = new List<string>();
        foreach (var file in Directory.EnumerateFiles(Path.Combine(root, "src", "m3"), "*.cs", SearchOption.AllDirectories))
        {
            if (file.Contains($"{Path.DirectorySeparatorChar}obj{Path.DirectorySeparatorChar}", StringComparison.OrdinalIgnoreCase) ||
                file.Contains($"{Path.DirectorySeparatorChar}bin{Path.DirectorySeparatorChar}", StringComparison.OrdinalIgnoreCase))
            {
                continue;
            }

            var count = Regex.Matches(File.ReadAllText(file), Regex.Escape(Words)).Count;
            holders.AddRange(Enumerable.Repeat(Path.GetFileName(file), count));
        }

        Check.SequenceEqual(["WpdLiveStageViewModel.cs"], holders);
        Check.False(
            typeof(LiveCompositeStatus).GetFields(BindingFlags.Public | BindingFlags.Static | BindingFlags.NonPublic)
                .Any(field => field.IsLiteral && Equals(field.GetRawConstantValue(), Words)),
            "The display types must not hold these words.");
        Check.True(
            typeof(LiveCompositeStatus).GetMethod("PictureIsBehind") is null,
            "The screen does not decide that a picture is old: the Agent does.");
        return Task.CompletedTask;
    }

    internal static void EveryScreenKeepsTheStepOffWithoutAStatus()
    {
        var picture = SamplePicture();
        var screens = Screens();
        foreach (var screen in screens)
        {
            foreach (var shown in new[] { picture, null })
            {
                var decision = OperatorReadinessEvaluator.EvaluatePositionStep(screen.Availability, null, shown);
                Check.False(decision.Allowed, $"With no status no step is pressable ({screen.Name}).");
            }
        }
    }

    // ---- 3. Hand step requests -------------------------------------------------------------------

    public static Task HandStepRequestsFollowTheAgentTableAsync()
    {
        var index = JsonNode.Parse(ReadBytes("index.json"))!;
        var helloPayload = Payload("hello.response.json");
        Check.Equal(LiveCompositeStatus.CompositeStage, helloPayload["stage"]!.GetValue<int>());

        var table = BuildTable();
        var status = BuildStatus("live");
        Check.SequenceEqual(
            index["movableAliases"]!.AsArray().Select(alias => alias!.GetValue<string>()),
            status.MovableCameras.Select(camera => camera.Alias));
        Check.SequenceEqual(
            index["directions"]!.AsArray().Select(name => DirectionOf(name!.GetValue<string>())),
            table.Directions);
        Check.SequenceEqual(
            index["sizes"]!.AsArray().Select(name => SizeOf(name!.GetValue<string>())),
            table.Sizes.Select(option => option.Size));
        Check.False(
            status.MovableCameras.Any(camera => camera.Alias == helloPayload["cameras"]![0]!.GetValue<string>()),
            "The reference camera must not be movable.");
        var file = ReadBytes("hello.response.json");
        foreach (var option in table.Sizes)
        {
            FoundInFile(file, option.Text, "A step size sentence");
        }

        // The words for a movable camera come with each state and do not carry the camera's name.
        foreach (var sample in StateSamples)
        {
            var words = BuildStatus(sample).MovableCameras;
            Check.Equal(1, words.Count);
            foreach (var registered in index["registeredAliases"]!.AsArray())
            {
                Check.False(
                    words[0].Text.Contains(registered!.GetValue<string>(), StringComparison.Ordinal),
                    "The Agent's words for a camera do not carry a camera name.");
            }
        }

        var seen = SamplePicture();
        var request = LiveHandStepRequest.Create(table, status, "CAM-B", LiveHandStepDirection.Right, LiveHandStepSize.Fine, seen);
        Check.Equal("CAM-B", request.CameraAlias);
        Check.Equal(LiveHandStepDirection.Right, request.Direction);
        Check.Equal(LiveHandStepSize.Fine, request.Size);
        Check.Equal(2, request.SeenSerial);

        var made = 0;
        foreach (var camera in status.MovableCameras)
        {
            foreach (var direction in table.Directions)
            {
                foreach (var option in table.Sizes)
                {
                    var each = LiveHandStepRequest.Create(table, status, camera.Alias, direction, option.Size, PictureAt(1, 7));
                    Check.Equal(7, each.SeenSerial);
                    made++;
                }
            }
        }

        // One movable camera, six directions and the three sizes of the sample table (coarse, fine and the smallest, #471).
        Check.Equal(1 * 6 * 3, made);

        foreach (var wrong in new[] { "CAM-A", "cam-b", "Cam-B", "CAM-C", "CAM-B ", string.Empty })
        {
            Check.Throws<ArgumentException>(() =>
                LiveHandStepRequest.Create(table, status, wrong, LiveHandStepDirection.Left, LiveHandStepSize.Coarse, seen));
        }

        Check.Throws<ArgumentNullException>(() =>
            LiveHandStepRequest.Create(null!, status, "CAM-B", LiveHandStepDirection.Left, LiveHandStepSize.Coarse, seen));
        Check.Throws<ArgumentNullException>(() =>
            LiveHandStepRequest.Create(table, null!, "CAM-B", LiveHandStepDirection.Left, LiveHandStepSize.Coarse, seen));
        Check.Throws<ArgumentNullException>(() =>
            LiveHandStepRequest.Create(table, status, null!, LiveHandStepDirection.Left, LiveHandStepSize.Coarse, seen));
        Check.Throws<ArgumentNullException>(() =>
            LiveHandStepRequest.Create(table, status, "CAM-B", LiveHandStepDirection.Left, LiveHandStepSize.Coarse, null!));
        Check.Throws<ArgumentException>(() =>
            LiveHandStepRequest.Create(table, status, "CAM-B", (LiveHandStepDirection)99, LiveHandStepSize.Coarse, seen));
        Check.Throws<ArgumentException>(() =>
            LiveHandStepRequest.Create(table, status, "CAM-B", LiveHandStepDirection.Left, (LiveHandStepSize)99, seen));

        // A table that offers less than the sample table: what it does not list is refused.
        var narrow = LiveHandStepTable.Create(
            [LiveHandStepDirection.Left],
            [new LiveHandStepOption(LiveHandStepSize.Coarse, "coarse sentence")]);
        Check.Throws<ArgumentException>(() =>
            LiveHandStepRequest.Create(narrow, status, "CAM-B", LiveHandStepDirection.Right, LiveHandStepSize.Coarse, seen));
        Check.Throws<ArgumentException>(() =>
            LiveHandStepRequest.Create(narrow, status, "CAM-B", LiveHandStepDirection.Left, LiveHandStepSize.Fine, seen));

        // The cameras are looked up in the status that is current when the person presses, not in a list kept from before:
        // a later state that no longer lists a camera as movable makes that camera refused.
        var later = LiveCompositeStatus.Create(
            2, status.DrawState, status.FrameNumber, status.Rows, status.Placement, status.Levels, [], status.StepPosition);
        Check.Throws<ArgumentException>(() =>
            LiveHandStepRequest.Create(table, later, "CAM-B", LiveHandStepDirection.Left, LiveHandStepSize.Coarse, seen));

        // The table itself refuses repeated or unknown entries.
        Check.Throws<ArgumentException>(() => LiveHandStepTable.Create([LiveHandStepDirection.Left, LiveHandStepDirection.Left], []));
        Check.Throws<ArgumentException>(() => LiveHandStepTable.Create([(LiveHandStepDirection)99], []));
        Check.Throws<ArgumentException>(() => LiveHandStepTable.Create(
            [],
            [new LiveHandStepOption(LiveHandStepSize.Fine, "a"), new LiveHandStepOption(LiveHandStepSize.Fine, "b")]));
        Check.Throws<ArgumentException>(() => LiveHandStepTable.Create([], [new LiveHandStepOption(LiveHandStepSize.Fine, null!)]));
        Check.Throws<ArgumentException>(() => LiveHandStepTable.Create([], [new LiveHandStepOption((LiveHandStepSize)99, "a")]));
        Check.Throws<ArgumentException>(() => LiveHandStepTable.Create([], [null!]));

        return Task.CompletedTask;
    }

    // ---- 4. The "not verified" row cannot be dropped, and the types do not alias what they are given ----

    public static Task StatusRefusesWhatWouldHideTheUnverifiedRowAsync()
    {
        var good = BuildStatus("live");
        LiveCompositeStatus Make(
            IReadOnlyList<LiveCompositeRow>? rows = null,
            LiveCompositeDrawState draw = LiveCompositeDrawState.Drawn,
            int frameNumber = 7,
            LiveCompositePlacement? placement = null,
            IReadOnlyList<LiveCompositeLevel>? levels = null,
            IReadOnlyList<LiveHandStepCamera>? movable = null,
            LiveCompositePressPermission? permission = null) =>
            LiveCompositeStatus.Create(
                2, draw, frameNumber, rows ?? good.Rows, placement ?? good.Placement, levels ?? good.Levels,
                movable ?? good.MovableCameras, permission ?? good.StepPosition);

        Check.Equal(7, Make().FrameNumber);
        Check.Throws<ArgumentException>(() => Make(rows: []));
        Check.Throws<ArgumentException>(() => Make(rows: good.Rows.Skip(1).ToArray()));
        Check.Throws<ArgumentException>(() => Make(rows: [good.Rows[1], good.Rows[0], .. good.Rows.Skip(2)]));
        Check.Throws<ArgumentException>(() => Make(rows: [new LiveCompositeRow("Unconfirmed", good.Rows[0].Text), .. good.Rows.Skip(1)]));
        Check.Throws<ArgumentException>(() => Make(rows: [new LiveCompositeRow(LiveCompositeStatus.UnconfirmedRowKind, string.Empty), .. good.Rows.Skip(1)]));
        Check.Throws<ArgumentException>(() => Make(rows: [good.Rows[0], new LiveCompositeRow("position", null!)]));
        Check.Throws<ArgumentException>(() => Make(rows: [good.Rows[0], new LiveCompositeRow(null!, "text")]));
        Check.Throws<ArgumentException>(() => Make(rows: [good.Rows[0], null!]));
        Check.Throws<ArgumentException>(() => Make(draw: (LiveCompositeDrawState)9));
        Check.Throws<ArgumentException>(() => Make(frameNumber: -1));
        Check.Throws<ArgumentException>(() => Make(placement: new LiveCompositePlacement(LiveCompositePlacementSource.Manual, -1)));
        Check.Throws<ArgumentException>(() => Make(placement: new LiveCompositePlacement((LiveCompositePlacementSource)9, 0)));
        Check.Throws<ArgumentException>(() => Make(levels: [new LiveCompositeLevel("CAM-A", "words", (LiveCompositeLevelMark)9, "text")]));
        Check.Throws<ArgumentException>(() => Make(levels: [new LiveCompositeLevel("CAM-A", "words", LiveCompositeLevelMark.None, null!)]));
        Check.Throws<ArgumentException>(() => Make(levels: [new LiveCompositeLevel("CAM-A", null!, LiveCompositeLevelMark.None, "text")]));
        Check.Throws<ArgumentException>(() => Make(levels: [new LiveCompositeLevel(null!, "words", LiveCompositeLevelMark.None, "text")]));
        Check.Throws<ArgumentException>(() => Make(movable: [new LiveHandStepCamera("CAM-B", "words"), new LiveHandStepCamera("CAM-B", "other words")]));
        Check.Throws<ArgumentException>(() => Make(movable: [new LiveHandStepCamera("CAM-B", null!)]));
        Check.Throws<ArgumentException>(() => Make(movable: [new LiveHandStepCamera(null!, "words")]));
        Check.Throws<ArgumentException>(() => Make(movable: [null!]));
        Check.Throws<ArgumentNullException>(() => LiveCompositeStatus.Create(2, LiveCompositeDrawState.Drawn, 0, null!, good.Placement, good.Levels, good.MovableCameras, good.StepPosition));
        Check.Throws<ArgumentNullException>(() => LiveCompositeStatus.Create(2, LiveCompositeDrawState.Drawn, 0, good.Rows, good.Placement, good.Levels, null!, good.StepPosition));

        // The status owns its own copy of the lists it was given.
        var editable = good.Rows.ToList();
        var copy = Make(rows: editable);
        editable.Clear();
        editable.Add(new LiveCompositeRow("other", "other"));
        Check.Equal(good.Rows.Count, copy.Rows.Count);
        Check.Equal(LiveCompositeStatus.UnconfirmedRowKind, copy.Rows[0].Kind);
        Check.True(copy.Rows is not List<LiveCompositeRow>, "The rows must not be a list the caller can still edit.");
        var editableCameras = good.MovableCameras.ToList();
        var copiedCameras = Make(movable: editableCameras);
        editableCameras.Clear();
        Check.Equal(good.MovableCameras.Count, copiedCameras.MovableCameras.Count);
        Check.True(copiedCameras.MovableCameras is not List<LiveHandStepCamera>, "The movable cameras must not be a list the caller can still edit.");
        return Task.CompletedTask;
    }

    // ---- 4b. The types cannot be made around their own checks --------------------------------------

    public static Task TypesCannotBeMadeAroundTheirChecksAsync()
    {
        // A hand step request, a permission and a picture are made by one call each, which checks what it is given. Nothing
        // that code outside the type can reach (public, or internal and so visible to the screen's project and the tests)
        // makes one in another way.
        const BindingFlags AnyConstructor = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;
        foreach (var type in new[]
        {
            typeof(LiveHandStepRequest), typeof(LiveCompositePressPermission), typeof(LiveCompositePicture),
            typeof(LiveHandStepTable), typeof(LiveCompositeStatus),
        })
        {
            foreach (var constructor in type.GetConstructors(AnyConstructor))
            {
                Check.True(
                    constructor.IsPrivate || constructor.IsFamily,
                    $"'{type.Name}' has a constructor that code outside it can call.");
            }

            // No setter, no init accessor: a copy with a changed value (the "with" form) cannot skip the call that checks.
            foreach (var property in type.GetProperties(BindingFlags.Instance | BindingFlags.Public))
            {
                Check.True(property.SetMethod is null, $"'{type.Name}.{property.Name}' can be set after the object was made.");
            }
        }

        var pictureFactory = typeof(LiveCompositePicture).GetMethod("Create", BindingFlags.Static | BindingFlags.NonPublic | BindingFlags.DeclaredOnly);
        Check.True(pictureFactory is { IsAssembly: true }, "The picture is made by one internal call, which is not public.");

        // A permitted press says no reason; a refusal says one, and a refusal without one is not made.
        var allow = LiveCompositePressPermission.Allow();
        Check.True(allow.Allowed, "Allow() allows.");
        Check.Equal(string.Empty, allow.Reason);
        var deny = LiveCompositePressPermission.Deny("reason words");
        Check.False(deny.Allowed, "Deny() refuses.");
        Check.Equal("reason words", deny.Reason);
        Check.Throws<ArgumentException>(() => LiveCompositePressPermission.Deny(string.Empty));
        Check.Throws<ArgumentNullException>(() => LiveCompositePressPermission.Deny(null!));

        // A picture is not made from a counter that is not a count.
        Check.Throws<ArgumentException>(() => PictureAt(-1, 0));
        Check.Throws<ArgumentException>(() => PictureAt(0, -1));
        return Task.CompletedTask;
    }

    // ---- 5. Not in effect yet ---------------------------------------------------------------------

    public static Task NothingInTheShippedPathUsesTheStatusYetAsync()
    {
        // (a) The availability the shell reads is unchanged: every screen walked, the placeholder block and its words,
        //     whether or not a stage 2 status exists.
        var live = BuildStatus("live");
        Check.True(live.StepPosition.Allowed, "The sample used as the 'would permit' case must permit.");
        foreach (var screen in Screens())
        {
            Check.Equal(OperatorIntegrationSlots.PositionStep(), screen.Availability.PositionStep);
            Check.Equal(screen.Availability.PositionStep, screen.Availability.For("PositionStep"));
            Check.False(screen.Availability.PositionStep.Allowed, $"The availability must still block the steps ({screen.Name}).");
            Check.Equal(OperatorIntegrationSlots.PositionStepDisabledReason, screen.Availability.PositionStep.DisabledReason);
        }

        // (b) In the built assembly, no method, field, property or signature outside the new types (the mapping is one of
        //     them) refers to them, except the one rule that combines the permissions. The scan is checked against itself
        //     first: with no exception allowed it must find that rule.
        var assembly = typeof(OperatorReadinessEvaluator).Assembly;
        var everything = FindReferencesToNewTypes(assembly, allowed: static _ => false);
        Check.True(
            everything.Contains("OperatorReadinessEvaluator.EvaluatePositionStep"),
            "The scan must find the rule that combines the permissions, or it cannot see anything.");
        var bodiesOnly = FindReferencesToNewTypes(assembly, allowed: static _ => false, readSignatures: false);
        Check.True(
            bodiesOnly.Contains("OperatorReadinessEvaluator.EvaluatePositionStep"),
            "Reading the compiled bodies alone must also find the rule that combines the permissions.");
        var outside = FindReferencesToNewTypes(
            assembly,
            allowed: static member => member is { Name: "EvaluatePositionStep", DeclaringType.Name: nameof(OperatorReadinessEvaluator) });
        Check.True(outside.Count == 0, "Nothing else in the Foundation assembly may build or read the status: " + string.Join(", ", outside));

        // (c) In the source of the whole operator app and its Foundation (the executable's side), the new names and the rule
        //     appear only in the three files that define them (the display types, the rule, the mapping).
        var root = FindRepositoryRoot();
        var definingFiles = new[]
        {
            Path.Combine(root, "src", "m3", "Foundation", "OperatorWorkflow", "LiveCompositeStatus.cs"),
            Path.Combine(root, "src", "m3", "Foundation", "OperatorWorkflow", "LiveCompositeStatusFromWpdV2.cs"),
            Path.Combine(root, "src", "m3", "Foundation", "OperatorWorkflow", "OperatorWorkflowModel.cs"),
        };

        // The two files of the screen that show the joined video: the stage that reads the Agent and decides the presses, and
        // the controls that show what it said. Only the stage may use the mapping and the rule; the controls hold the display
        // types and nothing else.
        var stageFile = Path.Combine(root, "src", "m3", "OperatorShell", "ViewModels", "WpdCompositeStageViewModel.cs");
        var controlsFile = Path.Combine(root, "src", "m3", "OperatorShell", "ViewModels", "LiveCompositeControlsViewModel.cs");

        // The stage 1 text of the shell holds the one definition of the words for "not trusted" by reference to the display types'
        // constant, and nothing else of them.
        var stageOneTextFile = Path.Combine(root, "src", "m3", "OperatorShell", "ViewModels", "WpdLiveStageViewModel.cs");
        var names = new Regex(
            @"\b(" + string.Join("|", NewTypeNames.Select(Regex.Escape)) + @"|EvaluatePositionStep)\b",
            RegexOptions.CultureInvariant);
        var scanned = 0;
        foreach (var file in Directory.EnumerateFiles(Path.Combine(root, "src", "m3"), "*.*", SearchOption.AllDirectories))
        {
            var extension = Path.GetExtension(file);
            if (extension is not (".cs" or ".xaml") ||
                file.Contains($"{Path.DirectorySeparatorChar}obj{Path.DirectorySeparatorChar}", StringComparison.OrdinalIgnoreCase) ||
                file.Contains($"{Path.DirectorySeparatorChar}bin{Path.DirectorySeparatorChar}", StringComparison.OrdinalIgnoreCase))
            {
                continue;
            }

            scanned++;
            if (definingFiles.Contains(file, StringComparer.OrdinalIgnoreCase) ||
                string.Equals(file, stageFile, StringComparison.OrdinalIgnoreCase))
            {
                continue;
            }

            if (string.Equals(file, stageOneTextFile, StringComparison.OrdinalIgnoreCase))
            {
                var stageOneText = File.ReadAllText(file);
                var uses = names.Matches(stageOneText).Select(use => use.Value).ToList();
                Check.True(uses.Count > 0 && uses.All(use => use == nameof(LiveCompositeStatus)), "The stage 1 text may name only the display types' constant.");
                Check.Equal(uses.Count, Regex.Matches(stageOneText, @"LiveCompositeStatus\.AgentNotTrusted").Count);
                continue;
            }

            if (string.Equals(file, controlsFile, StringComparison.OrdinalIgnoreCase))
            {
                var controlsText = File.ReadAllText(file);
                Check.False(
                    controlsText.Contains("LiveCompositeStatusFromWpdV2", StringComparison.Ordinal) ||
                    controlsText.Contains("EvaluatePositionStep", StringComparison.Ordinal),
                    "The controls of the screen must not use the mapping or the rule: they only show.");
                continue;
            }

            var match = names.Match(File.ReadAllText(file));
            Check.False(match.Success, $"'{match.Value}' must not appear in {Path.GetFileName(file)} yet.");
        }

        Check.True(scanned > 50, "The source scan must see the operator app and the Foundation sources.");

        // (d) The new files have no way to reach outside the program: no external run, file, registry, environment or native call.
        foreach (var definingFile in definingFiles.Take(2))
        {
            var source = File.ReadAllText(definingFile);
            foreach (var word in new[]
            {
                "Process", "File.", "Registry", "Environment", "DllImport", "LibraryImport", "System.IO", "System.Net",
                "System.Diagnostics", "Microsoft.Win32", "Marshal", "Assembly.", "Activator",
            })
            {
                Check.False(source.Contains(word, StringComparison.Ordinal), $"'{Path.GetFileName(definingFile)}' must not contain '{word}'.");
            }
        }

        return Task.CompletedTask;
    }

    internal static string FindRepositoryRoot()
    {
        for (var directory = new DirectoryInfo(AppContext.BaseDirectory); directory is not null; directory = directory.Parent)
        {
            if (File.Exists(Path.Combine(directory.FullName, "src", "m3", "Foundation", "OperatorWorkflow", "LiveCompositeStatus.cs")))
            {
                return directory.FullName;
            }
        }

        throw new InvalidOperationException("The repository root was not found above the test binary.");
    }

    private static bool IsNewType(Type? type)
    {
        for (var current = type; current is not null; current = current.DeclaringType)
        {
            if (current.Namespace == "A0CameraStitcher.M3.Foundation" && NewTypeNames.Contains(current.Name))
            {
                return true;
            }
        }

        return false;
    }

    private static bool MentionsNewType(Type? type)
    {
        if (type is null)
        {
            return false;
        }

        if (type.HasElementType)
        {
            return MentionsNewType(type.GetElementType());
        }

        return IsNewType(type) || (type.IsGenericType && type.GetGenericArguments().Any(MentionsNewType));
    }

    private static bool MemberMentionsNewType(MemberInfo member) => member switch
    {
        Type type => MentionsNewType(type),
        FieldInfo field => IsNewType(field.DeclaringType) || MentionsNewType(field.FieldType),
        MethodBase method =>
            IsNewType(method.DeclaringType) ||
            (method is MethodInfo info && MentionsNewType(info.ReturnType)) ||
            method.GetParameters().Any(parameter => MentionsNewType(parameter.ParameterType)),
        _ => IsNewType(member.DeclaringType),
    };

    private static readonly Dictionary<short, System.Reflection.Emit.OpCode> OpCodes = typeof(System.Reflection.Emit.OpCodes)
        .GetFields(BindingFlags.Public | BindingFlags.Static)
        .Select(field => (System.Reflection.Emit.OpCode)field.GetValue(null)!)
        .ToDictionary(code => code.Value);

    /// <summary>The metadata tokens that the instructions of one method body carry as operands, read instruction by instruction.</summary>
    private static IEnumerable<int> OperandTokens(byte[] il)
    {
        var offset = 0;
        while (offset < il.Length)
        {
            short value = il[offset++];
            if (value == 0xFE)
            {
                value = (short)(0xFE00 | il[offset++]);
            }

            var code = OpCodes[value];
            switch (code.OperandType)
            {
                case System.Reflection.Emit.OperandType.InlineNone:
                    break;
                case System.Reflection.Emit.OperandType.ShortInlineBrTarget:
                case System.Reflection.Emit.OperandType.ShortInlineI:
                case System.Reflection.Emit.OperandType.ShortInlineVar:
                    offset += 1;
                    break;
                case System.Reflection.Emit.OperandType.InlineVar:
                    offset += 2;
                    break;
                case System.Reflection.Emit.OperandType.InlineI8:
                case System.Reflection.Emit.OperandType.InlineR:
                    offset += 8;
                    break;
                case System.Reflection.Emit.OperandType.InlineSwitch:
                    var count = BitConverter.ToInt32(il, offset);
                    offset += 4 + (4 * count);
                    break;
                case System.Reflection.Emit.OperandType.InlineField:
                case System.Reflection.Emit.OperandType.InlineMethod:
                case System.Reflection.Emit.OperandType.InlineTok:
                case System.Reflection.Emit.OperandType.InlineType:
                    yield return BitConverter.ToInt32(il, offset);
                    offset += 4;
                    break;
                default:
                    offset += 4;
                    break;
            }
        }
    }

    /// <summary>
    /// Names the members (outside the new types) whose signature or compiled body refers to a new type. A body is read instruction by instruction,
    /// and the field, method and type operands of its instructions are resolved.
    /// </summary>
    private static List<string> FindReferencesToNewTypes(Assembly assembly, Func<MemberInfo, bool> allowed, bool readSignatures = true)
    {
        const BindingFlags All = BindingFlags.Instance | BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly;
        var found = new List<string>();
        foreach (var type in assembly.GetTypes())
        {
            if (IsNewType(type))
            {
                continue;
            }

            foreach (var field in type.GetFields(All))
            {
                if (readSignatures && MentionsNewType(field.FieldType) && !allowed(field))
                {
                    found.Add($"{type.Name}.{field.Name}");
                }
            }

            foreach (var method in type.GetMethods(All).Cast<MethodBase>().Concat(type.GetConstructors(All)))
            {
                if (allowed(method))
                {
                    continue;
                }

                var name = $"{type.Name}.{method.Name}";
                var hit = readSignatures &&
                    ((method is MethodInfo info && MentionsNewType(info.ReturnType)) ||
                    method.GetParameters().Any(parameter => MentionsNewType(parameter.ParameterType)));
                if (!hit && method.GetMethodBody() is { } body)
                {
                    hit = body.LocalVariables.Any(local => MentionsNewType(local.LocalType));
                    foreach (var token in OperandTokens(body.GetILAsByteArray()!))
                    {
                        if (hit)
                        {
                            break;
                        }

                        try
                        {
                            var typeArguments = type.IsGenericType ? type.GetGenericArguments() : null;
                            var methodArguments = method.IsGenericMethod ? method.GetGenericArguments() : null;
                            hit = MemberMentionsNewType(method.Module.ResolveMember(token, typeArguments, methodArguments)!);
                        }
                        catch (Exception)
                        {
                            // A token that does not resolve is not a reference to anything.
                        }
                    }
                }

                if (hit)
                {
                    found.Add(name);
                }
            }
        }

        return found;
    }
}
