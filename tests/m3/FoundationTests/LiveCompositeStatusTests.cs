using System.Reflection;
using System.Text;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using A0CameraStitcher.M3.Foundation;

/// <summary>
/// Tests for the display types of the joined video stage (Issue #351, stage 2) and for the rule that decides whether the
/// hand step buttons can be pressed. Every input is read from the samples under <c>tests/fixtures/wpd-camera-agent-v2</c>
/// (the answers an Agent of that stage gives), and the screen side comes from the real
/// <see cref="OperatorReadinessEvaluator.Evaluate"/>, not from a hand-made decision. The last test checks that nothing
/// in the shipped path builds or reads these types yet.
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
    ];

    // ---- Reading the samples -------------------------------------------------------------------

    private static byte[] ReadBytes(string name)
    {
        var path = Path.Combine(FixtureDirectory, name);
        Check.True(File.Exists(path), $"The sample '{name}' was not copied next to the test binary.");
        return File.ReadAllBytes(path);
    }

    private static JsonNode Payload(string name) => JsonNode.Parse(ReadBytes(name))!["payload"]!;

    private static JsonNode StepPositionPress(JsonNode payload) =>
        payload["presses"]!.AsArray().Single(press => press!["press"]!.GetValue<string>() == "StepPosition")!;

    private static LiveCompositeStatus BuildStatus(JsonNode payload, int stage)
    {
        var composite = payload["composite"]!;
        var draw = composite["status"]!.GetValue<string>() switch
        {
            "unavailable" => LiveCompositeDrawState.Unavailable,
            "drawn" => LiveCompositeDrawState.Drawn,
            "notBuilt" => LiveCompositeDrawState.NotBuilt,
            var other => throw new InvalidOperationException($"The sample has an unknown draw state '{other}'."),
        };
        var source = payload["placement"]!["source"]!.GetValue<string>() switch
        {
            "none" => LiveCompositePlacementSource.None,
            "fixed-condition" => LiveCompositePlacementSource.FixedCondition,
            "manual" => LiveCompositePlacementSource.Manual,
            var other => throw new InvalidOperationException($"The sample has an unknown position source '{other}'."),
        };
        var rows = composite["rows"]!.AsArray()
            .Select(row => new LiveCompositeRow(row!["kind"]!.GetValue<string>(), row["text"]!.GetValue<string>()))
            .ToArray();
        var levels = payload["level"]!.AsArray()
            .Select(level => new LiveCompositeLevel(
                level!["alias"]!.GetValue<string>(),
                level["mark"]!.GetValue<string>() switch
                {
                    "none" => LiveCompositeLevelMark.None,
                    "collecting" => LiveCompositeLevelMark.Collecting,
                    "bodyUnverified" => LiveCompositeLevelMark.BodyUnverified,
                    var other => throw new InvalidOperationException($"The sample has an unknown level mark '{other}'."),
                },
                level["text"]!.GetValue<string>()))
            .ToArray();
        var press = StepPositionPress(payload);
        return LiveCompositeStatus.Create(
            stage,
            draw,
            composite["frameNumber"]!.GetValue<long>(),
            rows,
            new LiveCompositePlacement(source, payload["placement"]!["serial"]!.GetValue<long>()),
            levels,
            new LiveCompositePressPermission(press["allowed"]!.GetValue<bool>(), press["reason"]!.GetValue<string>()));
    }

    private static LiveHandStepTable BuildTable()
    {
        var table = Payload("hello.response.json")["stepPosition"]!;
        return LiveHandStepTable.Create(
            table["cameras"]!.AsArray()
                .Select(camera => new LiveHandStepCamera(camera!["alias"]!.GetValue<string>(), camera["text"]!.GetValue<string>()))
                .ToArray(),
            table["directions"]!.AsArray().Select(name => DirectionOf(name!.GetValue<string>())).ToArray(),
            table["sizes"]!.AsArray()
                .Select(size => new LiveHandStepOption(SizeOf(size!["size"]!.GetValue<string>()), size["text"]!.GetValue<string>()))
                .ToArray());
    }

    private static LiveHandStepDirection DirectionOf(string name) => name switch
    {
        "left" => LiveHandStepDirection.Left,
        "right" => LiveHandStepDirection.Right,
        "up" => LiveHandStepDirection.Up,
        "down" => LiveHandStepDirection.Down,
        "rotateCcw" => LiveHandStepDirection.RotateCcw,
        "rotateCw" => LiveHandStepDirection.RotateCw,
        _ => throw new InvalidOperationException($"The sample has an unknown direction '{name}'."),
    };

    private static LiveHandStepSize SizeOf(string name) => name switch
    {
        "fine" => LiveHandStepSize.Fine,
        "coarse" => LiveHandStepSize.Coarse,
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
            var status = BuildStatus(payload, LiveCompositeStatus.CompositeStage);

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
                SameBytes(levels[index]!["text"]!.GetValue<string>(), status.Levels[index].Text, $"The level line {index} of '{sample}'");
                FoundInFile(file, status.Levels[index].Text, $"The level line {index} of '{sample}'");
            }

            var press = StepPositionPress(payload);
            Check.Equal(press["allowed"]!.GetValue<bool>(), status.StepPosition.Allowed);
            SameBytes(press["reason"]!.GetValue<string>(), status.StepPosition.Reason, $"The reason of '{sample}'");
            if (status.StepPosition.Reason.Length > 0)
            {
                FoundInFile(file, status.StepPosition.Reason, $"The reason of '{sample}'");
            }

            Check.Equal(payload["composite"]!["frameNumber"]!.GetValue<long>(), status.FrameNumber);
            Check.Equal(payload["placement"]!["serial"]!.GetValue<long>(), status.Placement.Serial);
        }

        // The samples are one kind of text. Words with a space at either end, a full-width space, a no-break space,
        // a tab, doubled spaces and the longest sentence the agreement allows must come through the same way.
        var awkward = new[]
        {
            "  space at both ends  ",
            "　full-width space first and last　",
            " no-break space ",
            "tab\tinside  and  doubled spaces",
            "trailing newline\n",
            new string('あ', 170) + "ab",
        };
        Check.Equal(512, Encoding.UTF8.GetByteCount(awkward[^1]));
        var today = FixedToday;
        foreach (var words in awkward)
        {
            var payload = Payload("state-live.response.json");
            payload["composite"]!["rows"]![1]!["text"] = words;
            payload["level"]![0]!["text"] = words;
            payload = ReparsedWith(payload);
            var status = BuildStatus(payload, LiveCompositeStatus.CompositeStage);
            SameBytes(words, status.Rows[1].Text, "An awkward band row");
            SameBytes(words, status.Levels[0].Text, "An awkward level line");

            var idle = Payload("state-idle.response.json");
            StepPositionPress(idle)["reason"] = words;
            idle = ReparsedWith(idle);
            var refused = BuildStatus(idle, LiveCompositeStatus.CompositeStage);
            SameBytes(words, refused.StepPosition.Reason, "An awkward reason");
            var screen = OperatorReadinessEvaluator.Evaluate(
                Snapshot(true, false), OperatorUiState.Ready, today, hasExportableResult: false, canRestitch: false);
            var decision = OperatorReadinessEvaluator.EvaluatePositionStep(screen, refused);
            Check.False(decision.Allowed, "The Agent's refusal must keep the press off.");
            SameBytes(words, decision.DisabledReason, "The reason the screen shows");
        }

        return Task.CompletedTask;
    }

    private static JsonNode ReparsedWith(JsonNode payload) => JsonNode.Parse(payload.ToJsonString())!;

    // ---- 2. Agent's permission AND the screen's permission AND the Agent's stage -----------------------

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

        var permitted = 0;
        var blockedByScreen = 0;
        var blockedByAgent = 0;
        var blockedByStage = 0;
        var walked = 0;
        foreach (var screen in screens)
        {
            // No Agent word yet (a stage 1 Agent never sends one, and the client has nothing to build from).
            var none = OperatorReadinessEvaluator.EvaluatePositionStep(screen.Availability, null);
            Check.False(none.Allowed, $"Without an Agent answer the press must stay off ({screen.Name}).");
            Check.Equal(OperatorIntegrationSlots.PositionStepDisabledReason, none.DisabledReason);
            blockedByStage++;
            walked++;

            foreach (var sample in StateSamples)
            {
                var payload = Payload($"state-{sample}.response.json");
                var agentAllows = StepPositionPress(payload)["allowed"]!.GetValue<bool>();
                var agentReason = StepPositionPress(payload)["reason"]!.GetValue<string>();

                // Stage 1: every sample, every screen: the press never turns on, and the words are the placeholder's.
                var stageOne = OperatorReadinessEvaluator.EvaluatePositionStep(
                    screen.Availability, BuildStatus(payload, stage: 1));
                Check.False(stageOne.Allowed, $"A stage 1 Agent must never turn the press on ({screen.Name}, {sample}).");
                Check.Equal(OperatorIntegrationSlots.PositionStepDisabledReason, stageOne.DisabledReason);
                blockedByStage++;
                walked++;

                // Any stage other than 2 is the same.
                foreach (var otherStage in new[] { 0, 3, int.MaxValue })
                {
                    var other = OperatorReadinessEvaluator.EvaluatePositionStep(
                        screen.Availability, BuildStatus(payload, otherStage));
                    Check.False(other.Allowed, $"Only a stage 2 Agent can turn the press on ({screen.Name}, {sample}, stage {otherStage}).");
                    blockedByStage++;
                    walked++;
                }

                var stageTwo = OperatorReadinessEvaluator.EvaluatePositionStep(
                    screen.Availability, BuildStatus(payload, stage: 2));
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

                // The Agent refuses and gives no reason: the screen still says something, and says it is the Agent.
                if (!agentAllows)
                {
                    var spoken = BuildStatus(payload, 2);
                    var silent = LiveCompositeStatus.Create(
                        2,
                        spoken.DrawState,
                        spoken.FrameNumber,
                        spoken.Rows,
                        spoken.Placement,
                        spoken.Levels,
                        new LiveCompositePressPermission(false, string.Empty));
                    var silentDecision = OperatorReadinessEvaluator.EvaluatePositionStep(screen.Availability, silent);
                    Check.False(silentDecision.Allowed, "A refusal without a reason is still a refusal.");
                    Check.True(silentDecision.DisabledReason.Length > 0, "A refusal without a reason still needs words on the screen.");
                    walked++;
                }
            }
        }

        Check.True(permitted > 0, "The walk must reach a permitted press, or it proves nothing.");
        Check.True(blockedByScreen > 0 && blockedByAgent > 0 && blockedByStage > 0, "The walk must reach every kind of block.");
        // 30 screens x (1 without an answer + 7 samples x (stage 1 + 3 other stages + stage 2) + 3 samples where the Agent refuses (silent)):
        // the three refusing samples are initial, idle and failed.
        Check.Equal(30 * (1 + (7 * 5) + 3), walked);
        return Task.CompletedTask;
    }

    // ---- 3. Hand step requests -------------------------------------------------------------------

    public static Task HandStepRequestsFollowTheAgentTableAsync()
    {
        var hello = Payload("hello.response.json");
        var index = JsonNode.Parse(ReadBytes("index.json"))!;
        Check.Equal(LiveCompositeStatus.CompositeStage, hello["stage"]!.GetValue<int>());

        var table = BuildTable();
        Check.SequenceEqual(
            index["movableAliases"]!.AsArray().Select(alias => alias!.GetValue<string>()),
            table.MovableCameras.Select(camera => camera.Alias));
        Check.SequenceEqual(
            index["directions"]!.AsArray().Select(name => DirectionOf(name!.GetValue<string>())),
            table.Directions);
        Check.SequenceEqual(
            index["sizes"]!.AsArray().Select(name => SizeOf(name!.GetValue<string>())),
            table.Sizes.Select(option => option.Size));
        Check.False(
            table.MovableCameras.Any(camera => camera.Alias == hello["cameras"]![0]!.GetValue<string>()),
            "The reference camera must not be movable.");
        var file = ReadBytes("hello.response.json");
        foreach (var option in table.Sizes)
        {
            FoundInFile(file, option.Text, "A step size sentence");
        }

        // The words for a movable camera are the Agent's, held as sent, and they do not carry the camera's name.
        var cameraNodes = hello["stepPosition"]!["cameras"]!.AsArray();
        Check.Equal(cameraNodes.Count, table.MovableCameras.Count);
        for (var position = 0; position < cameraNodes.Count; position++)
        {
            SameBytes(cameraNodes[position]!["text"]!.GetValue<string>(), table.MovableCameras[position].Text, "The words for a movable camera");
            FoundInFile(file, table.MovableCameras[position].Text, "The words for a movable camera");
            foreach (var registered in index["registeredAliases"]!.AsArray())
            {
                Check.False(
                    table.MovableCameras[position].Text.Contains(registered!.GetValue<string>(), StringComparison.Ordinal),
                    "The Agent's words for a camera do not carry a camera name.");
            }
        }

        var seen = new LiveCompositePicture(12, 2);
        var request = table.CreateRequest("CAM-B", LiveHandStepDirection.Right, LiveHandStepSize.Fine, seen);
        Check.Equal("CAM-B", request.CameraAlias);
        Check.Equal(LiveHandStepDirection.Right, request.Direction);
        Check.Equal(LiveHandStepSize.Fine, request.Size);
        Check.Equal(2L, request.SeenSerial);

        var made = 0;
        foreach (var camera in table.MovableCameras)
        {
            foreach (var direction in table.Directions)
            {
                foreach (var option in table.Sizes)
                {
                    var each = table.CreateRequest(camera.Alias, direction, option.Size, new LiveCompositePicture(1, 7));
                    Check.Equal(7L, each.SeenSerial);
                    made++;
                }
            }
        }

        Check.Equal(1 * 6 * 2, made);

        foreach (var wrong in new[] { "CAM-A", "cam-b", "Cam-B", "CAM-C", "CAM-B ", string.Empty })
        {
            Check.Throws<ArgumentException>(() =>
                table.CreateRequest(wrong, LiveHandStepDirection.Left, LiveHandStepSize.Coarse, seen));
        }

        Check.Throws<ArgumentNullException>(() =>
            table.CreateRequest(null!, LiveHandStepDirection.Left, LiveHandStepSize.Coarse, seen));
        Check.Throws<ArgumentNullException>(() =>
            table.CreateRequest("CAM-B", LiveHandStepDirection.Left, LiveHandStepSize.Coarse, null!));
        Check.Throws<ArgumentException>(() =>
            table.CreateRequest("CAM-B", (LiveHandStepDirection)99, LiveHandStepSize.Coarse, seen));
        Check.Throws<ArgumentException>(() =>
            table.CreateRequest("CAM-B", LiveHandStepDirection.Left, (LiveHandStepSize)99, seen));
        Check.Throws<ArgumentException>(() =>
            table.CreateRequest("CAM-B", LiveHandStepDirection.Left, LiveHandStepSize.Coarse, new LiveCompositePicture(1, -1)));

        // A table that offers less than the sample table: what it does not list is refused.
        var narrow = LiveHandStepTable.Create(
            [new LiveHandStepCamera("CAM-B", "words")],
            [LiveHandStepDirection.Left],
            [new LiveHandStepOption(LiveHandStepSize.Coarse, "coarse sentence")]);
        Check.Throws<ArgumentException>(() =>
            narrow.CreateRequest("CAM-B", LiveHandStepDirection.Right, LiveHandStepSize.Coarse, seen));
        Check.Throws<ArgumentException>(() =>
            narrow.CreateRequest("CAM-B", LiveHandStepDirection.Left, LiveHandStepSize.Fine, seen));

        // The table itself refuses repeated or unknown entries.
        Check.Throws<ArgumentException>(() => LiveHandStepTable.Create(
            [new LiveHandStepCamera("CAM-B", "words"), new LiveHandStepCamera("CAM-B", "other words")], [], []));
        Check.Throws<ArgumentException>(() => LiveHandStepTable.Create([new LiveHandStepCamera("CAM-B", null!)], [], []));
        Check.Throws<ArgumentException>(() => LiveHandStepTable.Create([new LiveHandStepCamera(null!, "words")], [], []));
        Check.Throws<ArgumentException>(() => LiveHandStepTable.Create([null!], [], []));
        Check.Throws<ArgumentException>(() => LiveHandStepTable.Create([], [LiveHandStepDirection.Left, LiveHandStepDirection.Left], []));
        Check.Throws<ArgumentException>(() => LiveHandStepTable.Create([], [(LiveHandStepDirection)99], []));
        Check.Throws<ArgumentException>(() => LiveHandStepTable.Create(
            [],
            [],
            [new LiveHandStepOption(LiveHandStepSize.Fine, "a"), new LiveHandStepOption(LiveHandStepSize.Fine, "b")]));

        // The picture counters are only compared.
        var notBuilt = BuildStatus(Payload("state-live-not-built.response.json"), 2);
        Check.Equal(3L, notBuilt.Placement.Serial);
        Check.True(notBuilt.PictureIsBehind(new LiveCompositePicture(12, 2)), "A picture drawn at serial 2 is behind serial 3.");
        Check.False(notBuilt.PictureIsBehind(new LiveCompositePicture(12, 3)), "A picture drawn at serial 3 is current.");
        Check.False(notBuilt.PictureIsBehind(new LiveCompositePicture(13, 4)), "A picture ahead of the position is not behind.");
        var stepped = BuildStatus(Payload("state-live-stepped.response.json"), 2);
        Check.False(stepped.PictureIsBehind(new LiveCompositePicture(12, stepped.Placement.Serial)), "The picture of the same serial is current.");
        return Task.CompletedTask;
    }

    // ---- 4. The "not verified" row cannot be dropped, and the types do not alias what they are given ----

    public static Task StatusRefusesWhatWouldHideTheUnverifiedRowAsync()
    {
        var payload = Payload("state-live.response.json");
        var good = BuildStatus(payload, 2);
        LiveCompositeStatus Make(
            IReadOnlyList<LiveCompositeRow>? rows = null,
            LiveCompositeDrawState draw = LiveCompositeDrawState.Drawn,
            long frameNumber = 7,
            LiveCompositePlacement? placement = null,
            IReadOnlyList<LiveCompositeLevel>? levels = null,
            LiveCompositePressPermission? permission = null) =>
            LiveCompositeStatus.Create(
                2, draw, frameNumber, rows ?? good.Rows, placement ?? good.Placement, levels ?? good.Levels,
                permission ?? good.StepPosition);

        Check.Equal(7L, Make().FrameNumber);
        Check.Throws<ArgumentException>(() => Make(rows: []));
        Check.Throws<ArgumentException>(() => Make(rows: good.Rows.Skip(1).ToArray()));
        Check.Throws<ArgumentException>(() => Make(rows: [good.Rows[1], good.Rows[0], .. good.Rows.Skip(2)]));
        Check.Throws<ArgumentException>(() => Make(rows: [new LiveCompositeRow("Unconfirmed", good.Rows[0].Text), .. good.Rows.Skip(1)]));
        Check.Throws<ArgumentException>(() => Make(rows: [good.Rows[0], new LiveCompositeRow("position", null!)]));
        Check.Throws<ArgumentException>(() => Make(rows: [good.Rows[0], new LiveCompositeRow(null!, "text")]));
        Check.Throws<ArgumentException>(() => Make(rows: [good.Rows[0], null!]));
        Check.Throws<ArgumentException>(() => Make(draw: (LiveCompositeDrawState)9));
        Check.Throws<ArgumentException>(() => Make(frameNumber: -1));
        Check.Throws<ArgumentException>(() => Make(placement: new LiveCompositePlacement(LiveCompositePlacementSource.Manual, -1)));
        Check.Throws<ArgumentException>(() => Make(placement: new LiveCompositePlacement((LiveCompositePlacementSource)9, 0)));
        Check.Throws<ArgumentException>(() => Make(levels: [new LiveCompositeLevel("CAM-A", (LiveCompositeLevelMark)9, "text")]));
        Check.Throws<ArgumentException>(() => Make(levels: [new LiveCompositeLevel("CAM-A", LiveCompositeLevelMark.None, null!)]));
        Check.Throws<ArgumentException>(() => Make(permission: new LiveCompositePressPermission(false, null!)));
        Check.Throws<ArgumentNullException>(() => LiveCompositeStatus.Create(2, LiveCompositeDrawState.Drawn, 0, null!, good.Placement, good.Levels, good.StepPosition));

        // The status owns its own copy of the lists it was given.
        var editable = good.Rows.ToList();
        var copy = Make(rows: editable);
        editable.Clear();
        editable.Add(new LiveCompositeRow("other", "other"));
        Check.Equal(good.Rows.Count, copy.Rows.Count);
        Check.Equal(LiveCompositeStatus.UnconfirmedRowKind, copy.Rows[0].Kind);
        Check.True(copy.Rows is not List<LiveCompositeRow>, "The rows must not be a list the caller can still edit.");
        return Task.CompletedTask;
    }

    // ---- 5. Not in effect yet ---------------------------------------------------------------------

    public static Task NothingInTheShippedPathUsesTheStatusYetAsync()
    {
        // (a) The availability the shell reads is unchanged: every screen walked, the placeholder block and its words,
        //     whether or not a stage 2 status exists.
        var live = BuildStatus(Payload("state-live.response.json"), 2);
        Check.True(live.StepPosition.Allowed, "The sample used as the 'would permit' case must permit.");
        foreach (var screen in Screens())
        {
            Check.Equal(OperatorIntegrationSlots.PositionStep(), screen.Availability.PositionStep);
            Check.Equal(screen.Availability.PositionStep, screen.Availability.For("PositionStep"));
            Check.False(screen.Availability.PositionStep.Allowed, $"The availability must still block the steps ({screen.Name}).");
            Check.Equal(OperatorIntegrationSlots.PositionStepDisabledReason, screen.Availability.PositionStep.DisabledReason);
        }

        // (b) In the built assembly, no method, field, property or signature outside the new types refers to them,
        //     except the one rule that combines the two permissions. The scan is checked against itself first: with no
        //     exception allowed it must find that rule.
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
        //     appear only in the two files that define them.
        var root = FindRepositoryRoot();
        var definingFiles = new[]
        {
            Path.Combine(root, "src", "m3", "Foundation", "OperatorWorkflow", "LiveCompositeStatus.cs"),
            Path.Combine(root, "src", "m3", "Foundation", "OperatorWorkflow", "OperatorWorkflowModel.cs"),
        };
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
            if (definingFiles.Contains(file, StringComparer.OrdinalIgnoreCase))
            {
                continue;
            }

            var match = names.Match(File.ReadAllText(file));
            Check.False(match.Success, $"'{match.Value}' must not appear in {Path.GetFileName(file)} yet.");
        }

        Check.True(scanned > 50, "The source scan must see the operator app and the Foundation sources.");

        // (d) The new file has no way to reach outside the program: no external run, file, registry, environment or native call.
        var source = File.ReadAllText(definingFiles[0]);
        foreach (var word in new[]
        {
            "Process", "File.", "Registry", "Environment", "DllImport", "LibraryImport", "System.IO", "System.Net",
            "System.Diagnostics", "Microsoft.Win32", "Marshal", "Assembly.", "Activator",
        })
        {
            Check.False(source.Contains(word, StringComparison.Ordinal), $"The status source must not contain '{word}'.");
        }

        return Task.CompletedTask;
    }

    private static string FindRepositoryRoot()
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
