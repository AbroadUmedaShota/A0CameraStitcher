using System.Reflection;
using System.Text;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// Tests for the mapping from what the stage 2 codec reads to the types the screen reads (Issue #351). The codec's types
/// are the wire's, and a later version of the wire adds values; the display types stay the same and a mapping of that
/// version is added. These tests hold the one mapping of stage 2 to the codec on both sides: every value of every enum
/// goes to one value and back, a value that is not known is refused, and the samples (read by the real codec) come out as
/// the values they stand for.
/// </summary>
static class LiveCompositeStatusFromWpdV2Tests
{
    private static readonly string[] StateSamples =
    [
        "initial", "idle", "live", "live-stepped", "live-hand-refused", "live-not-built", "failed",
    ];

    private static readonly string[] StepRequestSamples =
    [
        "press-step", "press-step-at-edge", "press-step-while-checking",
    ];

    // ---- 1. Every value of every enum, one to one ------------------------------------------------

    public static Task EveryEnumValueIsMappedOneToOneAsync()
    {
        OneToOne<WpdV2StepDirection, LiveHandStepDirection>(LiveCompositeStatusFromWpdV2.ToDisplay);
        OneToOne<WpdV2StepSize, LiveHandStepSize>(LiveCompositeStatusFromWpdV2.ToDisplay);
        OneToOne<WpdV2CompositeStatus, LiveCompositeDrawState>(LiveCompositeStatusFromWpdV2.ToDisplay);
        OneToOne<WpdV2PlacementSource, LiveCompositePlacementSource>(LiveCompositeStatusFromWpdV2.ToDisplay);
        OneToOne<WpdV2LevelMark, LiveCompositeLevelMark>(LiveCompositeStatusFromWpdV2.ToDisplay);

        // The two enums that go back to the codec (a hand step is written from the screen's request) return to the same value.
        foreach (var direction in Enum.GetValues<WpdV2StepDirection>())
        {
            Check.Equal(direction, LiveCompositeStatusFromWpdV2.ToCodec(LiveCompositeStatusFromWpdV2.ToDisplay(direction)));
        }

        foreach (var direction in Enum.GetValues<LiveHandStepDirection>())
        {
            Check.Equal(direction, LiveCompositeStatusFromWpdV2.ToDisplay(LiveCompositeStatusFromWpdV2.ToCodec(direction)));
        }

        foreach (var size in Enum.GetValues<WpdV2StepSize>())
        {
            Check.Equal(size, LiveCompositeStatusFromWpdV2.ToCodec(LiveCompositeStatusFromWpdV2.ToDisplay(size)));
        }

        foreach (var size in Enum.GetValues<LiveHandStepSize>())
        {
            Check.Equal(size, LiveCompositeStatusFromWpdV2.ToDisplay(LiveCompositeStatusFromWpdV2.ToCodec(size)));
        }

        // The names the wire uses for the directions and the sizes are the codec's own tables, in the enum's order, and they
        // are the names the samples use: the display side is held to them through the codec's enum.
        Check.SequenceEqual(
            WpdCameraAgentProtocolV2.DirectionNames,
            Enum.GetValues<LiveHandStepDirection>().Select(direction => WpdCameraAgentProtocolV2.DirectionNames[(int)LiveCompositeStatusFromWpdV2.ToCodec(direction)]));
        return Task.CompletedTask;
    }

    private static void OneToOne<TCodec, TDisplay>(Func<TCodec, TDisplay> map)
        where TCodec : struct, Enum
        where TDisplay : struct, Enum
    {
        var codecValues = Enum.GetValues<TCodec>();
        var displayValues = Enum.GetValues<TDisplay>();
        Check.Equal(displayValues.Length, codecValues.Length);
        var images = new HashSet<TDisplay>();
        foreach (var value in codecValues)
        {
            var image = map(value);
            Check.True(Enum.IsDefined(image), $"'{value}' of {typeof(TCodec).Name} goes to a value that is not defined.");
            Check.True(images.Add(image), $"Two values of {typeof(TCodec).Name} go to '{image}'.");
            // The name and the number are the same on both sides, so a value that moves on one side cannot slip through.
            Check.Equal(Enum.GetName(value), Enum.GetName(image));
            Check.Equal(Convert.ToInt32(value), Convert.ToInt32(image));
        }

        Check.Equal(displayValues.Length, images.Count);
    }

    // ---- 2. A value that is not known is refused -------------------------------------------------

    public static Task AValueThatIsNotKnownIsRefusedAsync()
    {
        foreach (var unknown in new[] { 99, -1, int.MaxValue })
        {
            Check.Throws<ArgumentOutOfRangeException>(() => LiveCompositeStatusFromWpdV2.ToDisplay((WpdV2StepDirection)unknown));
            Check.Throws<ArgumentOutOfRangeException>(() => LiveCompositeStatusFromWpdV2.ToDisplay((WpdV2StepSize)unknown));
            Check.Throws<ArgumentOutOfRangeException>(() => LiveCompositeStatusFromWpdV2.ToDisplay((WpdV2CompositeStatus)unknown));
            Check.Throws<ArgumentOutOfRangeException>(() => LiveCompositeStatusFromWpdV2.ToDisplay((WpdV2PlacementSource)unknown));
            Check.Throws<ArgumentOutOfRangeException>(() => LiveCompositeStatusFromWpdV2.ToDisplay((WpdV2LevelMark)unknown));
            Check.Throws<ArgumentOutOfRangeException>(() => LiveCompositeStatusFromWpdV2.ToCodec((LiveHandStepDirection)unknown));
            Check.Throws<ArgumentOutOfRangeException>(() => LiveCompositeStatusFromWpdV2.ToCodec((LiveHandStepSize)unknown));
        }

        // The same refusal reaches a whole answer: a state or a hello that carries a value that is not known is not mapped,
        // and a request that carries one is not turned into arguments.
        var hello = LiveCompositeStatusTests.Hello();
        var live = LiveCompositeStatusTests.State("live");
        Check.Throws<ArgumentOutOfRangeException>(() => LiveCompositeStatusFromWpdV2.ToStatus(
            hello, live with { Composite = live.Composite with { Status = (WpdV2CompositeStatus)99 } }));
        Check.Throws<ArgumentOutOfRangeException>(() => LiveCompositeStatusFromWpdV2.ToStatus(
            hello, live with { Placement = live.Placement with { Source = (WpdV2PlacementSource)99 } }));
        Check.Throws<ArgumentOutOfRangeException>(() => LiveCompositeStatusFromWpdV2.ToStatus(
            hello, live with { Level = [live.Level[0] with { Mark = (WpdV2LevelMark)99 }, live.Level[1]] }));
        Check.Throws<ArgumentOutOfRangeException>(() => LiveCompositeStatusFromWpdV2.ToHandStepTable(
            hello with { Sizes = [hello.Sizes[0] with { Size = (WpdV2StepSize)99 }, hello.Sizes[1], hello.Sizes[2]] }));
        return Task.CompletedTask;
    }

    // ---- 3. The samples come out as the values they stand for -------------------------------------

    private static LiveCompositeDrawState DrawStateOf(string name) => name switch
    {
        "unavailable" => LiveCompositeDrawState.Unavailable,
        "drawn" => LiveCompositeDrawState.Drawn,
        "notBuilt" => LiveCompositeDrawState.NotBuilt,
        _ => throw new InvalidOperationException($"The sample has an unknown draw state '{name}'."),
    };

    private static LiveCompositePlacementSource SourceOf(string name) => name switch
    {
        "none" => LiveCompositePlacementSource.None,
        "fixed-condition" => LiveCompositePlacementSource.FixedCondition,
        "manual" => LiveCompositePlacementSource.Manual,
        _ => throw new InvalidOperationException($"The sample has an unknown position source '{name}'."),
    };

    private static LiveCompositeLevelMark MarkOf(string name) => name switch
    {
        "none" => LiveCompositeLevelMark.None,
        "collecting" => LiveCompositeLevelMark.Collecting,
        "bodyUnverified" => LiveCompositeLevelMark.BodyUnverified,
        _ => throw new InvalidOperationException($"The sample has an unknown level mark '{name}'."),
    };

    public static Task TheSamplesAreMappedToTheValuesTheyStandForAsync()
    {
        var helloPayload = LiveCompositeStatusTests.Payload("hello.response.json");
        var hello = LiveCompositeStatusTests.Hello();
        var table = LiveCompositeStatusFromWpdV2.ToHandStepTable(hello);

        // The table: the six directions of the agreement in its order, and the sizes with the Agent's sentence for each.
        Check.SequenceEqual(
            helloPayload["stepPosition"]!["directions"]!.AsArray().Select(name => LiveCompositeStatusTests.DirectionOf(name!.GetValue<string>())),
            table.Directions);
        var sizes = helloPayload["stepPosition"]!["sizes"]!.AsArray();
        Check.Equal(sizes.Count, table.Sizes.Count);
        for (var index = 0; index < sizes.Count; index++)
        {
            Check.Equal(LiveCompositeStatusTests.SizeOf(sizes[index]!["size"]!.GetValue<string>()), table.Sizes[index].Size);
            Check.True(
                Encoding.UTF8.GetBytes(sizes[index]!["text"]!.GetValue<string>()).AsSpan().SequenceEqual(Encoding.UTF8.GetBytes(table.Sizes[index].Text)),
                "The sentence of a step size must reach the screen byte for byte.");
        }

        foreach (var sample in StateSamples)
        {
            var payload = LiveCompositeStatusTests.Payload($"state-{sample}.response.json");
            var state = LiveCompositeStatusTests.State(sample);
            var status = LiveCompositeStatusFromWpdV2.ToStatus(hello, state);

            Check.Equal(helloPayload["stage"]!.GetValue<int>(), status.AgentStage);
            Check.Equal(LiveCompositeStatus.CompositeStage, status.AgentStage);
            Check.Equal(DrawStateOf(payload["composite"]!["status"]!.GetValue<string>()), status.DrawState);
            Check.Equal(payload["composite"]!["frameNumber"]!.GetValue<int>(), status.FrameNumber);
            Check.Equal(SourceOf(payload["placement"]!["source"]!.GetValue<string>()), status.Placement.Source);
            Check.Equal(payload["placement"]!["serial"]!.GetValue<int>(), status.Placement.Serial);
            Check.SequenceEqual(
                payload["level"]!.AsArray().Select(level => MarkOf(level!["mark"]!.GetValue<string>())),
                status.Levels.Select(level => level.Mark));
            Check.SequenceEqual(
                payload["level"]!.AsArray().Select(level => level!["alias"]!.GetValue<string>()),
                status.Levels.Select(level => level.Alias));

            // The movable cameras: the aliases are the ones hello listed, and the words are the ones this state says.
            Check.SequenceEqual(
                helloPayload["stepPosition"]!["cameras"]!.AsArray().Select(alias => alias!.GetValue<string>()),
                status.MovableCameras.Select(camera => camera.Alias));
            Check.SequenceEqual(
                payload["stepPosition"]!["cameras"]!.AsArray().Select(camera => camera!["text"]!.GetValue<string>()),
                status.MovableCameras.Select(camera => camera.Text));

            var press = payload["presses"]!.AsArray().Single(entry => entry!["press"]!.GetValue<string>() == "StepPosition")!;
            Check.Equal(press["allowed"]!.GetValue<bool>(), status.StepPosition.Allowed);
            Check.Equal(press["reason"]!.GetValue<string>(), status.StepPosition.Reason);
            // A refusal the codec accepted always has a reason, so the screen's words for "no reason" are never the ones shown.
            Check.True(status.StepPosition.Allowed || status.StepPosition.Reason.Length > 0, $"The refusal of '{sample}' must carry the Agent's reason.");
        }

        // The words for a movable camera follow the state, not the hello: the same hello with two states that say different
        // words gives two statuses with those words, and the hello's aliases.
        var first = LiveCompositeStatusFromWpdV2.ToStatus(hello, LiveCompositeStatusTests.State("initial"));
        var second = LiveCompositeStatusFromWpdV2.ToStatus(hello, LiveCompositeStatusTests.State("live"));
        Check.Equal(first.MovableCameras[0].Alias, second.MovableCameras[0].Alias);
        Check.False(
            string.Equals(first.MovableCameras[0].Text, second.MovableCameras[0].Text, StringComparison.Ordinal),
            "The samples of two states must say different words for the camera, or this check proves nothing.");
        Check.False(
            string.Equals(first.Levels[0].Position, second.Levels[0].Position, StringComparison.Ordinal),
            "The samples of two states must say different position words, or this check proves nothing.");

        // The stage is the hello's: a hello of another stage is passed on as it is, and the rule that decides the press turns it off.
        var other = LiveCompositeStatusFromWpdV2.ToStatus(hello with { Stage = 3 }, LiveCompositeStatusTests.State("live"));
        Check.Equal(3, other.AgentStage);
        return Task.CompletedTask;
    }

    // ---- 4. A state that does not belong to the hello is refused -----------------------------------

    public static Task AStateThatDoesNotBelongToTheHelloIsRefusedAsync()
    {
        var hello = LiveCompositeStatusTests.Hello();
        var live = LiveCompositeStatusTests.State("live");
        Check.Equal("CAM-B", hello.MovableCameras[0]);

        Check.Throws<ArgumentException>(() => LiveCompositeStatusFromWpdV2.ToStatus(
            hello, live with { StepCameras = [] }));
        Check.Throws<ArgumentException>(() => LiveCompositeStatusFromWpdV2.ToStatus(
            hello, live with { StepCameras = [new WpdV2StepCamera { Alias = "CAM-A", Text = "words" }] }));
        Check.Throws<ArgumentException>(() => LiveCompositeStatusFromWpdV2.ToStatus(
            hello, live with { StepCameras = [live.StepCameras[0], live.StepCameras[0]] }));
        Check.Throws<ArgumentException>(() => LiveCompositeStatusFromWpdV2.ToStatus(
            hello with { MovableCameras = [] }, live));

        // The level lines are for the cameras hello listed, in its order: a state of another Agent is refused.
        Check.SequenceEqual(hello.Cameras, live.Level.Select(entry => entry.Alias));
        Check.Throws<ArgumentException>(() => LiveCompositeStatusFromWpdV2.ToStatus(hello, live with { Level = [] }));
        Check.Throws<ArgumentException>(() => LiveCompositeStatusFromWpdV2.ToStatus(
            hello, live with { Level = [live.Level[0]] }));
        Check.Throws<ArgumentException>(() => LiveCompositeStatusFromWpdV2.ToStatus(
            hello, live with { Level = [.. live.Level, live.Level[0] with { Alias = "CAM-C" }] }));
        Check.Throws<ArgumentException>(() => LiveCompositeStatusFromWpdV2.ToStatus(
            hello, live with { Level = [live.Level[1], live.Level[0]] }));
        Check.Throws<ArgumentException>(() => LiveCompositeStatusFromWpdV2.ToStatus(
            hello, live with { Level = [live.Level[0], live.Level[1] with { Alias = "CAM-Z" }] }));
        Check.Throws<ArgumentException>(() => LiveCompositeStatusFromWpdV2.ToStatus(
            hello with { Cameras = ["CAM-A"], MovableCameras = [] }, live with { StepCameras = [] }));

        // The hand step permission is carried once.
        Check.Throws<ArgumentException>(() => LiveCompositeStatusFromWpdV2.ToStatus(
            hello, live with { Presses = [live.Presses[0], live.Presses[1]] }));
        Check.Throws<ArgumentException>(() => LiveCompositeStatusFromWpdV2.ToStatus(
            hello, live with { Presses = [.. live.Presses, live.Presses[2]] }));

        // The joined video is never shown as verified.
        Check.Throws<ArgumentException>(() => LiveCompositeStatusFromWpdV2.ToStatus(
            hello, live with { Composite = live.Composite with { Unconfirmed = false } }));

        Check.Throws<ArgumentNullException>(() => LiveCompositeStatusFromWpdV2.ToStatus(null!, live));
        Check.Throws<ArgumentNullException>(() => LiveCompositeStatusFromWpdV2.ToStatus(hello, null!));
        Check.Throws<ArgumentNullException>(() => LiveCompositeStatusFromWpdV2.ToHandStepTable(null!));
        Check.Throws<ArgumentNullException>(() => LiveCompositeStatusFromWpdV2.ToPicture(null!));
        Check.Throws<ArgumentNullException>(() => LiveCompositeStatusFromWpdV2.ToStepArguments(null!));
        return Task.CompletedTask;
    }

    // A state that cannot be read as the agreement says (here, a refusal of the hand step that gives no reason) is not read
    // at all: no status, no hand step pressable, and the fixed words for the screen.
    public static Task AStateThatCannotBeReadKeepsEveryHandStepOffAsync()
    {
        var hello = LiveCompositeStatusTests.Hello();
        var idle = LiveCompositeStatusTests.State("idle");
        var live = LiveCompositeStatusTests.State("live");
        Check.True(idle.Presses[2].Press == WpdV2Press.StepPosition && !idle.Presses[2].Allowed, "The idle sample refuses the hand step.");
        var silent = idle with { Presses = [idle.Presses[0], idle.Presses[1], idle.Presses[2] with { Reason = string.Empty }] };

        // The mapping refuses it, and the refusal is the type's own: the Agent's reason is never replaced by words of the screen.
        Check.Throws<ArgumentException>(() => LiveCompositeStatusFromWpdV2.ToStatus(hello, silent));
        Check.False(LiveCompositeStatusFromWpdV2.TryToStatus(hello, silent, out var none), "A refusal without a reason is not read.");
        Check.True(none is null, "No status is made from it.");

        // A state that belongs to another Agent is not read either.
        Check.False(LiveCompositeStatusFromWpdV2.TryToStatus(hello, live with { Level = [] }, out none), "A state of another Agent is not read.");
        Check.True(none is null, "No status is made from it.");

        // A good state is read, and the same status is made as by the throwing call.
        Check.True(LiveCompositeStatusFromWpdV2.TryToStatus(hello, live, out var read), "A good state is read.");
        var direct = LiveCompositeStatusFromWpdV2.ToStatus(hello, live);
        Check.Equal(direct.StepPosition, read!.StepPosition);
        Check.Equal(direct.FrameNumber, read.FrameNumber);
        Check.Equal(direct.Placement, read.Placement);

        // Nothing else is hidden: a missing argument is the caller's mistake and still throws.
        Check.Throws<ArgumentNullException>(() => LiveCompositeStatusFromWpdV2.TryToStatus(null!, live, out _));
        Check.Throws<ArgumentNullException>(() => LiveCompositeStatusFromWpdV2.TryToStatus(hello, null!, out _));

        // With no status, no screen presses a step, and the words are the fixed ones.
        LiveCompositeStatusTests.EveryScreenKeepsTheStepOffWithoutAStatus();

        var words = LiveCompositeStatusFromWpdV2.NotTrustedDecision();
        Check.False(words.Allowed, "The decision for a state that cannot be read is not pressable.");
        Check.Equal(LiveCompositeStatus.AgentNotTrusted, words.DisabledReason);
        Check.True(words.DisabledReason.Length > 0, "It says why.");
        return Task.CompletedTask;
    }

    // ---- 5. A request of the screen is written as the sample request is ----------------------------

    public static Task ARequestOfTheScreenIsWrittenAsTheSampleRequestIsAsync()
    {
        var hello = LiveCompositeStatusTests.Hello();
        var table = LiveCompositeStatusFromWpdV2.ToHandStepTable(hello);
        var status = LiveCompositeStatusTests.BuildStatus("live-stepped");
        foreach (var sample in StepRequestSamples)
        {
            var file = $"{sample}.request.json";
            var node = JsonNode.Parse(LiveCompositeStatusTests.ReadSample(file))!;
            var payload = node["payload"]!;
            var seen = payload["seenSerial"]!.GetValue<int>();

            var request = LiveHandStepRequest.Create(
                table,
                status,
                payload["cameraAlias"]!.GetValue<string>(),
                LiveCompositeStatusTests.DirectionOf(payload["direction"]!.GetValue<string>()),
                LiveCompositeStatusTests.SizeOf(payload["size"]!.GetValue<string>()),
                LiveCompositeStatusTests.PictureAt(12, seen));
            var arguments = LiveCompositeStatusFromWpdV2.ToStepArguments(request);
            Check.Equal(request.CameraAlias, arguments.CameraAlias);
            Check.Equal(seen, arguments.SeenSerial);

            var written = WpdCameraAgentProtocolV2Codec.CreateStepPositionRequest(
                node["requestId"]!.GetValue<string>(),
                payload["pressId"]!.GetValue<string>(),
                arguments.CameraAlias,
                arguments.Direction,
                arguments.Size,
                arguments.SeenSerial,
                hello);
            var expected = node.ToJsonString();
            Check.True(
                Encoding.UTF8.GetBytes(expected).AsSpan().SequenceEqual(Encoding.UTF8.GetBytes(written)),
                $"The request made through the mapping for '{sample}' must be the sample request, byte for byte (the sample, compact).");
        }

        // Every pair of direction and size the table offers goes through, and the codec's own table names it.
        foreach (var direction in table.Directions)
        {
            foreach (var option in table.Sizes)
            {
                var request = LiveHandStepRequest.Create(
                    table, status, "CAM-B", direction, option.Size, LiveCompositeStatusTests.PictureAt(12, 2));
                var arguments = LiveCompositeStatusFromWpdV2.ToStepArguments(request);
                var written = JsonNode.Parse(WpdCameraAgentProtocolV2Codec.CreateStepPositionRequest(
                    "r-1", WpdCameraAgentProtocolV2Codec.NewPressId(), arguments.CameraAlias, arguments.Direction, arguments.Size, arguments.SeenSerial, hello))!;
                Check.Equal(WpdCameraAgentProtocolV2.DirectionNames[(int)arguments.Direction], written["payload"]!["direction"]!.GetValue<string>());
                Check.Equal(WpdCameraAgentProtocolV2.StepSizeNames[(int)arguments.Size], written["payload"]!["size"]!.GetValue<string>());
            }
        }

        return Task.CompletedTask;
    }

    // ---- 6. A picture is made from the Agent's picture answer, and from nothing else ---------------

    public static Task APictureIsMadeFromThePictureAnswerOnlyAsync()
    {
        var reply = WpdCameraAgentProtocolV2Codec.DeserializeCompositeFrameResponse(
            LiveCompositeStatusTests.ReadSample("composite-frame.response.json"),
            LiveCompositeStatusTests.RequestIdOf("composite-frame.request.json"));
        Check.True(reply.Succeeded, "The picture sample must be accepted by the codec.");
        var picture = LiveCompositeStatusFromWpdV2.ToPicture(reply.Value!);
        Check.Equal(reply.Value!.FrameNumber, picture.FrameNumber);
        Check.Equal(reply.Value!.PlacementSerial, picture.PlacementSerial);
        Check.Equal(12, picture.FrameNumber);
        Check.Equal(2, picture.PlacementSerial);

        // The serial a hand step carries is the picture's, not the position the Agent holds now: for a state whose position has moved
        // on, the request still says the picture that was seen.
        var notBuilt = LiveCompositeStatusTests.BuildStatus("live-not-built");
        Check.Equal(3, notBuilt.Placement.Serial);
        var request = LiveHandStepRequest.Create(
            LiveCompositeStatusTests.BuildTable(), notBuilt, "CAM-B", LiveHandStepDirection.Left, LiveHandStepSize.Fine, picture);
        Check.Equal(2, request.SeenSerial);

        // In the built assembly only two members give back a picture: the one that makes it from the answer, and the make call of
        // the picture's own type, which that member calls.
        const BindingFlags All = BindingFlags.Instance | BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly;
        var makers = typeof(LiveCompositeStatus).Assembly.GetTypes()
            .SelectMany(type => type.GetMethods(All))
            .Where(method => method.ReturnType == typeof(LiveCompositePicture) && !method.Name.StartsWith('<'))
            .Select(method => $"{method.DeclaringType!.Name}.{method.Name}")
            .Order(StringComparer.Ordinal)
            .ToArray();
        Check.SequenceEqual(
            new[] { "LiveCompositePicture.Create", "LiveCompositeStatusFromWpdV2.ToPicture" },
            makers);
        var parameter = typeof(LiveCompositeStatusFromWpdV2).GetMethod(nameof(LiveCompositeStatusFromWpdV2.ToPicture))!.GetParameters();
        Check.Equal(1, parameter.Length);
        Check.Equal(typeof(WpdV2CompositeFrameResult), parameter[0].ParameterType);

        // In the source of the app and the Foundation, the make call is named in the mapping file alone, and the picture's
        // own constructor only in its own file.
        var root = LiveCompositeStatusTests.FindRepositoryRoot();
        var foundation = Path.Combine(root, "src", "m3", "Foundation", "OperatorWorkflow");
        var mapping = Path.GetFullPath(Path.Combine(foundation, "LiveCompositeStatusFromWpdV2.cs"));
        var own = Path.GetFullPath(Path.Combine(foundation, "LiveCompositeStatus.cs"));
        var namedMake = 0;
        var scanned = 0;
        foreach (var file in EnumerateSource(root))
        {
            scanned++;
            var text = File.ReadAllText(file);
            var full = Path.GetFullPath(file);
            if (text.Contains("LiveCompositePicture.Create(", StringComparison.Ordinal))
            {
                Check.True(string.Equals(full, mapping, StringComparison.OrdinalIgnoreCase), $"'{Path.GetFileName(file)}' makes a picture, which only the mapping does.");
                namedMake++;
            }

            if (Regex.IsMatch(text, @"new\s+LiveCompositePicture\s*\("))
            {
                Check.True(string.Equals(full, own, StringComparison.OrdinalIgnoreCase), $"'{Path.GetFileName(file)}' builds a picture with its constructor.");
            }
        }

        Check.True(scanned > 50, "The source scan must see the operator app and the Foundation sources.");
        Check.Equal(1, namedMake);
        return Task.CompletedTask;
    }

    // ---- 7. The dependency runs one way: the mapping knows both sides, neither side knows the other ----

    public static Task TheDependencyRunsOneWayAsync()
    {
        var root = LiveCompositeStatusTests.FindRepositoryRoot();
        var workflow = Path.Combine(root, "src", "m3", "Foundation", "OperatorWorkflow");
        var mapping = Path.GetFullPath(Path.Combine(workflow, "LiveCompositeStatusFromWpdV2.cs"));
        var hardware = Path.Combine(root, "src", "m3", "Foundation", "Hardware");
        Check.True(Directory.Exists(hardware) && Directory.Exists(workflow), "The Foundation folders were not found.");

        // The display side (every file of the workflow folder but the mapping) does not name the wire or the Agent's types.
        var workflowFiles = Directory.EnumerateFiles(workflow, "*.cs", SearchOption.TopDirectoryOnly)
            .Where(file => !string.Equals(Path.GetFullPath(file), mapping, StringComparison.OrdinalIgnoreCase))
            .ToArray();
        Check.True(workflowFiles.Length >= 3, "The scan must see the workflow sources.");
        foreach (var file in workflowFiles)
        {
            var text = File.ReadAllText(file);
            Check.False(Regex.IsMatch(text, @"\bWpd\w*"), $"'{Path.GetFileName(file)} names an Agent or wire type.");
            Check.False(text.Contains("Foundation.Hardware", StringComparison.Ordinal), $"'{Path.GetFileName(file)}' uses the hardware namespace.");
        }

        // The hardware side does not name a display type.
        var hardwareFiles = Directory.EnumerateFiles(hardware, "*.cs", SearchOption.AllDirectories)
            .Where(file => !file.Contains($"{Path.DirectorySeparatorChar}obj{Path.DirectorySeparatorChar}", StringComparison.OrdinalIgnoreCase))
            .ToArray();
        Check.True(hardwareFiles.Length >= 5, "The scan must see the hardware sources.");
        foreach (var file in hardwareFiles)
        {
            var text = File.ReadAllText(file);
            Check.False(
                Regex.IsMatch(text, @"\b(LiveComposite\w*|LiveHandStep\w*|OperatorReadinessEvaluator)\b"),
                $"'{Path.GetFileName(file)}' names a display type.");
        }

        return Task.CompletedTask;
    }

    private static IEnumerable<string> EnumerateSource(string root) =>
        Directory.EnumerateFiles(Path.Combine(root, "src", "m3"), "*.cs", SearchOption.AllDirectories)
            .Where(file =>
                !file.Contains($"{Path.DirectorySeparatorChar}obj{Path.DirectorySeparatorChar}", StringComparison.OrdinalIgnoreCase) &&
                !file.Contains($"{Path.DirectorySeparatorChar}bin{Path.DirectorySeparatorChar}", StringComparison.OrdinalIgnoreCase));
}
