using System.Text.Json;
using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The tests of the AF area move of <c>a0.camera-agent.wpd-dual.v3</c> (#351, #426): the operation <c>afArea</c> and the press
/// <c>MoveAfArea</c>. The answers of the first tests are built in code; the last test reads the section <c>afArea</c> of the index, as
/// the C++ codec's tests do. The sentences are placeholders: the Agent makes the real ones.
/// </summary>
static partial class WpdCameraAgentProtocolV3Tests
{
    private const string AfAreaRequestId = "wd-8101";
    private static readonly string AfAreaPressId = string.Concat(Enumerable.Repeat("61", 16));

    // ---- the answers and the presses, built in code ---------------------------------------------------

    private static JsonObject AfRect(int x, int y, int width, int height) =>
        new() { ["x"] = x, ["y"] = y, ["width"] = width, ["height"] = height };

    private static JsonObject AfCameraJson(string alias, int frame = 17, JsonNode? reported = null, JsonNode? requested = null) => new()
    {
        ["alias"] = alias,
        ["frameNumber"] = frame,
        ["frameWidth"] = frame == 0 ? 0 : 640,
        ["frameHeight"] = frame == 0 ? 0 : 424,
        ["click"] = new JsonObject
        {
            ["allowed"] = frame != 0,
            ["reason"] = frame == 0 ? "Placeholder reason for a click that is not allowed" : string.Empty,
        },
        ["line"] = string.Empty,
        ["status"] = "Placeholder AF area state",
        ["reported"] = reported,
        ["requested"] = requested,
    };

    internal static JsonObject AfAreaPayload() => new()
    {
        ["mergedHint"] = "Placeholder sentence for the merged picture",
        ["cameras"] = new JsonArray(
            AfCameraJson("CAM-A", 17, AfRect(276, 182, 88, 60), AfRect(296, 200, 88, 60)),
            AfCameraJson("CAM-B", 9, AfRect(240, 150, 88, 60))),
    };

    internal static string AfAreaAnswer(JsonObject payload, string requestId = AfAreaRequestId) =>
        Mutate("hello.response.json", root =>
        {
            root["requestId"] = requestId;
            root["resultCode"] = "AfArea";
            root["payload"] = payload.DeepClone();
        });

    private static WpdV3AfAreaPress AfAreaPress(int x = 300, int y = 210) => new()
    {
        CameraAlias = "CAM-A",
        SeenFrame = 17,
        FrameWidth = 640,
        FrameHeight = 424,
        X = x,
        Y = y,
    };

    private static JsonObject AfCameraOf(JsonObject payload, int index) => payload["cameras"]![index]!.AsObject();

    // ---- the names and the tables ---------------------------------------------------------------------

    public static Task AfAreaNamesAndTablesAreTheNamesOfTheAgreementAsync()
    {
        Check.Equal("afArea", WpdCameraAgentProtocolV3.Operations.AfArea);
        Check.Equal("AfArea", WpdCameraAgentProtocolV3.ResultCodes.AfArea);
        Check.Equal("MoveAfArea", WpdCameraAgentProtocolV3.PressNames.MoveAfArea);

        // The press is outside the fixed table of eleven presses, has its own press type, and is refused with the four codes of the
        // focus presses; the seventeen codes of the fixed table stay as they were.
        Check.False(WpdCameraAgentProtocolV3.PressNames.Required.Contains("MoveAfArea"), "MoveAfArea is outside the fixed press table.");
        Check.Equal(11, WpdCameraAgentProtocolV3.PressNames.Required.Count);
        Check.True(Enum.GetNames<WpdV3Press>().Contains("MoveAfArea"), "The AF area press has its press type.");
        Check.Equal(WpdV3Press.Recalibration + 1, WpdV3Press.MoveAfArea);
        Check.Equal(17, WpdCameraAgentProtocolV3.PressNotAllowedCodes.Count);
        var own = WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.MoveAfArea];
        Check.SequenceEqual(new[] { "liveNotRunning", "captureRunning", "settingsWriteHold", "focusUnavailable" }, own);
        Check.SequenceEqual(WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.Required[(int)WpdV3Press.AutoFocus]], own);
        Check.True(own.All(code => WpdCameraAgentProtocolV3.PressNotAllowedCodes.Contains(code)), "The press uses codes of the fixed refusal table only.");

        // Hello does not name the part, and the samples of the part are not among the counted cases.
        var hello = Read("hello.response.json");
        Check.False(hello.Contains("MoveAfArea", StringComparison.Ordinal) || hello.Contains("afArea", StringComparison.Ordinal), "hello does not name the AF area.");
        Check.False(LoadCases().Any(sample => sample.Id.StartsWith("af-area", StringComparison.Ordinal)), "The AF area samples are not among the counted cases.");
        return Task.CompletedTask;
    }

    public static Task AfAreaRequestHasAnEmptyPayloadAsync()
    {
        var request = WpdCameraAgentProtocolV3Codec.CreateAfAreaRequest(AfAreaRequestId);
        Check.Equal("afArea", JsonNode.Parse(request)!["operation"]!.GetValue<string>());
        Check.Equal(0, JsonNode.Parse(request)!["payload"]!.AsObject().Count);
        Check.Equal(Compact(Read("af-area.request.json")), request);
        return Task.CompletedTask;
    }

    // ---- the press ------------------------------------------------------------------------------------

    public static Task MoveAfAreaPressRequestsAreWrittenFieldForFieldAsync()
    {
        var press = AfAreaPress();
        var request = WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaPressRequest("wd-8201", AfAreaPressId, press, Registered);
        Check.Equal(Compact(Read("af-area-press-move.request.json")), request);
        var payload = JsonNode.Parse(request)!["payload"]!.AsObject();
        Check.SequenceEqual(
            new[] { "press", "pressId", "cameraAlias", "seenFrame", "frameWidth", "frameHeight", "x", "y" },
            payload.Select(pair => pair.Key));

        // The corners of the ranges are written.
        _ = WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaPressRequest(
            "wd-8202", AfAreaPressId, AfAreaPress(0, 0) with { CameraAlias = "CAM-B", SeenFrame = 1, FrameWidth = 1, FrameHeight = 1 }, Registered);
        _ = WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaPressRequest(
            "wd-8202",
            AfAreaPressId,
            AfAreaPress(1023, 1023) with { SeenFrame = int.MaxValue, FrameWidth = 1024, FrameHeight = 1024 },
            Registered);

        // A value that the Agent would refuse is refused before anything is written, with the code the Agent answers.
        void Refused(string code, WpdV3AfAreaPress broken) =>
            Violates(code, () => WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaPressRequest("wd-8203", AfAreaPressId, broken, Registered));
        Refused("InvalidFieldType", press with { SeenFrame = 0 });
        Refused("InvalidFieldType", press with { SeenFrame = -1 });
        Refused("InvalidFieldType", press with { FrameWidth = 0 });
        Refused("InvalidFieldType", press with { FrameWidth = 1025 });
        Refused("InvalidFieldType", press with { FrameHeight = 0 });
        Refused("InvalidFieldType", press with { FrameHeight = 1025 });
        Refused("InvalidFieldType", press with { X = 640 });
        Refused("InvalidFieldType", press with { X = -1 });
        Refused("InvalidFieldType", press with { Y = 424 });
        Refused("InvalidFieldType", press with { Y = -1 });
        Refused("InvalidFieldType", press with { CameraAlias = "cam-a" });
        Refused("InvalidFieldType", press with { CameraAlias = string.Empty });
        Refused("UnknownCameraAlias", press with { CameraAlias = "CAM-Z" });
        Violates("InvalidPressId", () => WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaPressRequest("wd-8203", "short", press, Registered));
        Check.Throws<ArgumentNullException>(() => WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaPressRequest("wd-8203", AfAreaPressId, null!, Registered));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.ValidateMoveAfAreaPress(press, []));

        // The press of a click is made from the entry of the camera that was on the screen, and from nothing else.
        var camera = WpdCameraAgentProtocolV3Codec.DeserializeAfAreaResponse(AfAreaAnswer(AfAreaPayload()), AfAreaRequestId, Registered).Value!.Cameras[0];
        Check.Equal(press, WpdAfAreaPresses.Click(camera, 300, 210));
        Check.Throws<ArgumentOutOfRangeException>(() => WpdAfAreaPresses.Click(camera, 640, 0));
        Check.Throws<ArgumentOutOfRangeException>(() => WpdAfAreaPresses.Click(camera, 0, -1));
        var noFrame = camera with { FrameNumber = 0, FrameWidth = 0, FrameHeight = 0, ClickAllowed = false, ClickReason = "Placeholder" };
        Check.Throws<InvalidOperationException>(() => WpdAfAreaPresses.Click(noFrame, 0, 0));

        // A picture of another size than the entry's: the press carries the entry's frame number and the size of the picture clicked.
        var otherSize = WpdAfAreaPresses.Click(camera, 320, 212, 300, 210);
        Check.True(otherSize.CameraAlias == camera.Alias && otherSize.SeenFrame == camera.FrameNumber &&
                   otherSize.FrameWidth == 320 && otherSize.FrameHeight == 212 && otherSize.X == 300 && otherSize.Y == 210,
            "The press of a picture of another size names the picture's own size.");
        Check.Equal(press, WpdAfAreaPresses.Click(camera, camera.FrameWidth, camera.FrameHeight, 300, 210));
        Check.Throws<ArgumentOutOfRangeException>(() => WpdAfAreaPresses.Click(camera, 320, 212, 320, 0));
        Check.Throws<ArgumentOutOfRangeException>(() => WpdAfAreaPresses.Click(camera, 320, 212, 0, 212));
        Check.Throws<InvalidOperationException>(() => WpdAfAreaPresses.Click(noFrame, 320, 212, 0, 0));
        return Task.CompletedTask;
    }

    // The acceptance repeats the press: a field that differs, is missing or is added is not an acceptance of this press.
    public static Task MoveAfAreaAnswersAreReadAgainstThePressThatWasSentAsync()
    {
        var hello = Hello();
        var press = AfAreaPress();
        var sent = new WpdV3PressResult { Press = WpdV3Press.MoveAfArea, PressId = AfAreaPressId, AfArea = press };
        const string RequestId = "wd-8201";

        string Answer(Action<JsonObject>? edit = null) => Mutate("press-start.response.json", root =>
        {
            root["requestId"] = RequestId;
            root["payload"] = JsonNode.Parse(WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaPressRequest(RequestId, AfAreaPressId, press, Registered))!["payload"]!.DeepClone();
            edit?.Invoke(root["payload"]!.AsObject());
        });

        var accepted = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Answer(), RequestId, sent, hello);
        Check.True(accepted.Succeeded && accepted.Value!.AfArea == press, "The acceptance of the press is read.");

        void Broken(string name, Action<JsonObject> edit) =>
            Check.Throws<HardwareProtocolViolationException>(() =>
                WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Answer(edit), RequestId, sent, hello));
        Broken("another camera", payload => payload["cameraAlias"] = "CAM-B");
        Broken("another frame", payload => payload["seenFrame"] = 18);
        Broken("another width", payload => payload["frameWidth"] = 641);
        Broken("another height", payload => payload["frameHeight"] = 425);
        Broken("another x", payload => payload["x"] = 301);
        Broken("another y", payload => payload["y"] = 211);
        Broken("a field added", payload => payload["action"] = "open");
        Broken("a field missing", payload => payload.Remove("y"));
        Broken("a field of another press", payload => { payload.Remove("x"); payload["seenSerial"] = 1; });
        Broken("a camera that is not a string", payload => payload["cameraAlias"] = 7);
        Broken("an x that is not a number", payload => payload["x"] = "300");

        // A refusal with a code of the press is read with the sentence of the table of hello; a code of another press is a violation.
        string Refusal(string code) => Mutate("refuse-capture-live-not-running.response.json", root =>
        {
            root["requestId"] = RequestId;
            Put(root, "code", code);
        });
        foreach (var code in WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.MoveAfArea])
        {
            var refused = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Refusal(code), RequestId, sent, hello).Refusal!;
            Check.Equal(code, refused.Code!);
            Check.Equal(hello.PressRefusals.Single(row => row.Code == code).Text, refused.Text!);
        }

        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Refusal("seenSerialChanged"), RequestId, sent, hello));

        // What was sent is checked as well: a press with no fields, or with the fields of another press, is a fault of the caller.
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Answer(), RequestId, sent with { AfArea = null }, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Answer(), RequestId, sent with { CameraAlias = "CAM-A" }, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Answer(), RequestId, sent with { AfArea = press with { X = 640 } }, hello));
        return Task.CompletedTask;
    }

    // ---- the answer -----------------------------------------------------------------------------------

    private static WpdV3Reply<WpdV3AfArea> ReadAfAreaAnswer(string json) =>
        WpdCameraAgentProtocolV3Codec.DeserializeAfAreaResponse(json, AfAreaRequestId, Registered);

    public static Task AfAreaAnswerIsReadAsTheAgentSaidItAsync()
    {
        var reply = ReadAfAreaAnswer(AfAreaAnswer(AfAreaPayload()));
        Check.True(reply.Succeeded, "The answer is read as an acceptance.");
        var answer = reply.Value!;
        Check.Equal("Placeholder sentence for the merged picture", answer.MergedHint);
        Check.Equal(2, answer.Cameras.Count);
        Check.SequenceEqual(Registered, answer.Cameras.Select(camera => camera.Alias));
        var first = answer.Cameras[0];
        Check.Equal(17, first.FrameNumber);
        Check.Equal(640, first.FrameWidth);
        Check.Equal(424, first.FrameHeight);
        Check.True(first.ClickAllowed && first.ClickReason.Length == 0, "A click that is allowed has no reason.");
        Check.Equal(new WpdV3AfRect { X = 276, Y = 182, Width = 88, Height = 60 }, first.Reported!);
        Check.Equal(new WpdV3AfRect { X = 296, Y = 200, Width = 88, Height = 60 }, first.Requested!);
        Check.True(answer.Cameras[1].Requested is null && answer.Cameras[1].Reported is not null, "A rectangle that is not there is null.");

        // A camera without a frame, and a move that runs.
        var payload = AfAreaPayload();
        payload["cameras"]!.AsArray()[1] = AfCameraJson("CAM-B", 0);
        var noFrame = ReadAfAreaAnswer(AfAreaAnswer(payload)).Value!.Cameras[1];
        Check.True(noFrame.FrameNumber == 0 && !noFrame.ClickAllowed && noFrame.ClickReason.Length > 0, "A camera without a frame is not clickable.");
        var moving = AfAreaPayload();
        AfCameraOf(moving, 0)["click"] = new JsonObject { ["allowed"] = false, ["reason"] = "Placeholder reason for a click that is not allowed" };
        AfCameraOf(moving, 0)["line"] = "Placeholder line while the AF area moves";
        AfCameraOf(moving, 0)["reported"] = null;
        var running = ReadAfAreaAnswer(AfAreaAnswer(moving)).Value!.Cameras[0];
        Check.True(!running.ClickAllowed && running.Line.Length > 0 && running.Reported is null && running.Requested is not null, "A move that runs is read as it is.");

        // A rectangle that ends on the last pixel is inside.
        var edge = AfAreaPayload();
        AfCameraOf(edge, 0)["reported"] = AfRect(552, 364, 88, 60);
        Check.True(ReadAfAreaAnswer(AfAreaAnswer(edge)).Succeeded, "A rectangle that ends on the last pixel is read.");

        // An Agent without the part refuses the operation; the refusal is returned, not thrown.
        var unsupported = ReadAfAreaAnswer(Mutate("af-area-unsupported.response.json", root => root["requestId"] = AfAreaRequestId));
        Check.True(!unsupported.Succeeded && unsupported.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the AF area refuses it as unknown.");

        // It is the answer of its own request and its own operation, and the aliases it is read against are hello's.
        Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaResponse(AfAreaAnswer(AfAreaPayload()), "wd-8199", Registered));
        Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(AfAreaAnswer(AfAreaPayload()), AfAreaRequestId));
        Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeCalibrationResponse(AfAreaAnswer(AfAreaPayload()), AfAreaRequestId));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaResponse(AfAreaAnswer(AfAreaPayload()), AfAreaRequestId, []));
        return Task.CompletedTask;
    }

    public static Task BrokenAfAreaAnswersAreViolationsAsync()
    {
        void Broken(string name, Action<JsonObject> edit)
        {
            var payload = AfAreaPayload();
            edit(payload);
            try
            {
                Check.Throws<HardwareProtocolViolationException>(() => ReadAfAreaAnswer(AfAreaAnswer(payload)));
            }
            catch (InvalidOperationException exception)
            {
                throw new InvalidOperationException($"{name}: {exception.Message}", exception);
            }
        }

        Broken("a field added to the payload", payload => payload["extra"] = 1);
        Broken("a field missing from the payload", payload => payload.Remove("mergedHint"));
        Broken("an empty hint", payload => payload["mergedHint"] = string.Empty);
        Broken("a hint that is not a string", payload => payload["mergedHint"] = 1);
        Broken("a time in the hint", payload => payload["mergedHint"] = "Seen at 10:25");
        Broken("a camera alias in the hint", payload => payload["mergedHint"] = "Use CAM-A instead");
        Broken("a hint of 513 bytes", payload => payload["mergedHint"] = new string('あ', 171));
        Broken("a camera list that is not a list", payload => payload["cameras"] = new JsonObject());
        Broken("a missing camera", payload => payload["cameras"]!.AsArray().RemoveAt(1));
        Broken("a camera too many", payload => payload["cameras"]!.AsArray().Add(AfCameraJson("CAM-C")));
        Broken("cameras in another order", payload =>
        {
            AfCameraOf(payload, 0)["alias"] = "CAM-B";
            AfCameraOf(payload, 1)["alias"] = "CAM-A";
        });
        Broken("a camera that is not registered", payload => AfCameraOf(payload, 1)["alias"] = "CAM-Z");
        Broken("a field added to a camera", payload => AfCameraOf(payload, 0)["extra"] = 1);
        Broken("a field missing from a camera", payload => AfCameraOf(payload, 0).Remove("line"));
        Broken("a frame number as a string", payload => AfCameraOf(payload, 0)["frameNumber"] = "17");
        Broken("a negative frame number", payload => AfCameraOf(payload, 0)["frameNumber"] = -1);
        Broken("a fractional frame number", payload => AfCameraOf(payload, 0)["frameNumber"] = 17.5);
        Broken("a width of zero with a frame", payload => AfCameraOf(payload, 0)["frameWidth"] = 0);
        Broken("a height past the limit", payload => AfCameraOf(payload, 0)["frameHeight"] = 1025);
        Broken("a size without a frame", payload => AfCameraOf(payload, 0)["frameNumber"] = 0);
        Broken("a click flag that is not a boolean", payload => AfCameraOf(payload, 0)["click"]!["allowed"] = 1);
        Broken("a field added to the click", payload => AfCameraOf(payload, 0)["click"]!["extra"] = 1);
        Broken("a click that is allowed with a reason", payload => AfCameraOf(payload, 0)["click"]!["reason"] = "Placeholder reason");
        Broken("a click that is not allowed without a reason", payload => AfCameraOf(payload, 0)["click"]!["allowed"] = false);
        Broken("a click that is allowed without a frame", payload =>
        {
            payload["cameras"]!.AsArray()[1] = AfCameraJson("CAM-B", 0);
            AfCameraOf(payload, 1)["click"] = new JsonObject { ["allowed"] = true, ["reason"] = string.Empty };
        });
        Broken("a line that is not a string", payload => AfCameraOf(payload, 0)["line"] = 5);
        Broken("a date in the line", payload => AfCameraOf(payload, 0)["line"] = "Moved on 2026-12-09");
        Broken("a run ID in the status", payload => AfCameraOf(payload, 0)["status"] = "From run-12-3");
        Broken("a camera alias in the status", payload => AfCameraOf(payload, 0)["status"] = "Placeholder CAM-A state");
        Broken("a rectangle that is not an object", payload => AfCameraOf(payload, 0)["reported"] = 0);
        Broken("a field missing from a rectangle", payload => AfCameraOf(payload, 0)["reported"]!.AsObject().Remove("x"));
        Broken("a negative edge", payload => AfCameraOf(payload, 0)["reported"]!["x"] = -1);
        Broken("a rectangle of zero width", payload => AfCameraOf(payload, 0)["reported"]!["width"] = 0);
        Broken("a rectangle of zero height", payload => AfCameraOf(payload, 0)["requested"]!["height"] = 0);
        Broken("a rectangle past the right edge", payload => AfCameraOf(payload, 0)["reported"]!["x"] = 600);
        Broken("a rectangle past the bottom edge", payload => AfCameraOf(payload, 0)["requested"]!["y"] = 420);
        Broken("a rectangle that starts outside", payload => AfCameraOf(payload, 0)["reported"] = AfRect(640, 1, 1, 1));
        Broken("a rectangle without a frame", payload =>
        {
            payload["cameras"]!.AsArray()[1] = AfCameraJson("CAM-B", 0, AfRect(0, 0, 1, 1));
        });
        return Task.CompletedTask;
    }

    // ---- the samples ----------------------------------------------------------------------------------

    private static WpdV3AfAreaPress? AfAreaPressOfSample(JsonObject payload)
    {
        int? Number(string name) => payload[name] is JsonValue value && value.TryGetValue<int>(out var number) ? number : null;
        if (payload["cameraAlias"] is not JsonValue alias || !alias.TryGetValue<string>(out var cameraAlias) ||
            Number("seenFrame") is not { } seenFrame || Number("frameWidth") is not { } width || Number("frameHeight") is not { } height ||
            Number("x") is not { } x || Number("y") is not { } y)
        {
            return null;
        }

        return new WpdV3AfAreaPress { CameraAlias = cameraAlias, SeenFrame = seenFrame, FrameWidth = width, FrameHeight = height, X = x, Y = y };
    }

    private static bool ClientWritesAfAreaPress(string requestId, string pressId, WpdV3AfAreaPress? press)
    {
        if (press is null)
        {
            return false;
        }

        try
        {
            _ = WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaPressRequest(requestId, pressId, press, Registered);
            return true;
        }
        catch (HardwareProtocolViolationException)
        {
            return false;
        }
    }

    // The section `afArea` of the index: the tables, then every sample read (the answers) or written and read (the presses) by the codec.
    // An Agent without the part refuses the operation as unknown and the press as an unknown press. Both ends read the same section:
    // the C++ codec's tests judge the same samples.
    public static Task AfAreaSamplesAreReadAndWrittenAsync()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var section = document.RootElement.GetProperty("afArea");
        Check.Equal(WpdCameraAgentProtocolV3.Operations.AfArea, section.GetProperty("operation").GetString()!);
        Check.Equal(WpdCameraAgentProtocolV3.ResultCodes.AfArea, section.GetProperty("resultCode").GetString()!);
        Check.Equal(WpdCameraAgentProtocolV3.PressNames.MoveAfArea, section.GetProperty("press").GetString()!);
        var ownCodes = WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.MoveAfArea];
        Check.SequenceEqual(ownCodes, IndexList(section, "pressNotAllowedCodes"));
        var limits = section.GetProperty("limits");
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCameraCount, limits.GetProperty("maxCameras").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumFrameDimension, limits.GetProperty("maxFrameDimension").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCounter, limits.GetProperty("maxCounter").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumTextBytes, limits.GetProperty("maxTextBytes").GetInt32());

        // The fixed tables and the counts of the cases are the ones before.
        Check.False(LoadCases().Any(sample => sample.Id.StartsWith("af-area", StringComparison.Ordinal)), "The AF area samples are not among the counted cases.");
        Check.False(IndexList(document.RootElement, "presses").Contains(WpdCameraAgentProtocolV3.PressNames.MoveAfArea), "The press table of hello does not hold MoveAfArea.");

        // Every AF area file of the folder is listed once, and every listed file is there.
        var listed = new SortedSet<string>(StringComparer.Ordinal);
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            listed.Add(item.GetProperty("request").GetString()!);
            listed.Add(item.GetProperty("response").GetString()!);
        }

        var inFolder = new SortedSet<string>(
            Directory.EnumerateFiles(FixtureDirectory, "af-area*").Select(path => Path.GetFileName(path)!).Where(name => !name.StartsWith("af-area-joined", StringComparison.Ordinal) &&
                !name.StartsWith("af-area-marks", StringComparison.Ordinal)),
            StringComparer.Ordinal);
        Check.SequenceEqual(inFolder, listed);

        var hello = Hello();
        var ids = new HashSet<string>();
        var codes = new HashSet<string>();
        var refusalResults = new HashSet<string>();
        int states = 0, readRefusals = 0, pressAccepts = 0, pressRefusals = 0;
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            var id = item.GetProperty("id").GetString()!;
            Check.True(ids.Add(id), $"{id}: the id of a sample is its own.");
            var kind = item.GetProperty("kind").GetString()!;
            var resultCode = item.GetProperty("resultCode").GetString()!;
            var requestFile = item.GetProperty("request").GetString()!;
            var responseFile = item.GetProperty("response").GetString()!;
            var requestId = RequestIdOf(requestFile);
            var answer = Read(responseFile);
            Check.Equal(requestId, Node(responseFile)["requestId"]!.GetValue<string>());

            if (item.GetProperty("operation").GetString() == "afArea")
            {
                // The operation has no field: the request is the one the client writes, and a request with a field is not.
                if (id == "af-area-extra-field")
                {
                    Check.False(Compact(Read(requestFile)).Contains("\"payload\":{}", StringComparison.Ordinal), "The extra field is in the request.");
                }
                else
                {
                    Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateAfAreaRequest(requestId));
                }

                var reply = WpdCameraAgentProtocolV3Codec.DeserializeAfAreaResponse(answer, requestId, Registered);
                Check.True(reply.Succeeded == (kind == "accept"), $"{id}: read as an {(kind == "accept" ? "acceptance" : "refusal")}.");
                if (kind != "accept")
                {
                    Check.Equal(resultCode, reply.Refusal!.ResultCode);
                    Check.True(reply.Refusal.Code is null && reply.Refusal.Text is null, $"{id}: the refusal of the read carries no code or sentence.");
                    refusalResults.Add(resultCode);
                    readRefusals++;
                    continue;
                }

                states++;
                var cameras = Node(responseFile)["payload"]!["cameras"]!.AsArray();
                Check.Equal(cameras.Count, reply.Value!.Cameras.Count);
                for (var index = 0; index < cameras.Count; index++)
                {
                    var written = cameras[index]!.AsObject();
                    var read = reply.Value.Cameras[index];
                    Check.Equal(written["alias"]!.GetValue<string>(), read.Alias);
                    Check.Equal(written["frameNumber"]!.GetValue<int>(), read.FrameNumber);
                    Check.Equal(written["click"]!["allowed"]!.GetValue<bool>(), read.ClickAllowed);
                    Check.Equal(written["click"]!["reason"]!.GetValue<string>(), read.ClickReason);
                    Check.Equal(written["line"]!.GetValue<string>(), read.Line);
                    Check.Equal(written["status"]!.GetValue<string>(), read.Status);
                    Check.Equal(written["reported"] is null, read.Reported is null);
                    Check.Equal(written["requested"] is null, read.Requested is null);
                }

                // The answer is not the answer of another request or of another operation.
                Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaResponse(answer, "wd-8199", Registered));
                Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(answer, requestId));
                continue;
            }

            // A press. A request that the client can write is written byte for byte; one that it refuses to write (a number out of its range,
            // a camera that is not registered, a press ID that is not one, a field that is missing) is read from the other end: the answer is
            // a refusal of the form of the request.
            var payload = Node(requestFile)["payload"]!.AsObject();
            var pressId = payload["pressId"]!.GetValue<string>();
            var press = AfAreaPressOfSample(payload);
            var canWrite = ClientWritesAfAreaPress(requestId, pressId, press);
            var placeholder = AfAreaPress();
            var sent = new WpdV3PressResult
            {
                Press = WpdV3Press.MoveAfArea,
                PressId = canWrite ? pressId : new string('d', 32),
                AfArea = canWrite ? press : placeholder,
            };
            if (canWrite)
            {
                Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaPressRequest(requestId, pressId, press!, Registered));
            }
            else
            {
                Check.True(kind == "refuse" && resultCode is "UnexpectedField" or "InvalidFieldType" or "UnknownPress" or "InvalidPressId" or "UnknownCameraAlias",
                    $"{id}: a request that the client does not write is refused by its form.");
                if (press is not null)
                {
                    // The client refuses the fields, or the press id, with the code that the Agent answers.
                    var idToWrite = resultCode == "InvalidPressId" ? pressId : new string('d', 32);
                    Violates(resultCode, () => WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaPressRequest(requestId, idToWrite, press!, Registered));
                }
            }

            var pressReply = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(answer, requestId, sent, hello);
            Check.True(pressReply.Succeeded == (kind == "accept"), $"{id}: read as an {(kind == "accept" ? "acceptance" : "refusal")}.");
            if (kind == "accept")
            {
                pressAccepts++;
                Check.Equal(press!, pressReply.Value!.AfArea!);
                continue;
            }

            pressRefusals++;
            refusalResults.Add(resultCode);
            Check.Equal(resultCode, pressReply.Refusal!.ResultCode);
            if (resultCode == "PressNotAllowed")
            {
                var code = item.GetProperty("code").GetString()!;
                Check.Equal(code, pressReply.Refusal.Code!);
                Check.True(ownCodes.Contains(code), $"{id}: the code is one of the four of the press.");
                Check.Equal(hello.PressRefusals.Single(row => row.Code == code).Text, pressReply.Refusal.Text!);
                codes.Add(code);
            }
            else
            {
                Check.True(pressReply.Refusal.Code is null, $"{id}: only PressNotAllowed has a code.");
            }
        }

        Check.Equal(2, states);
        Check.Equal(2, readRefusals);
        Check.Equal(2, pressAccepts);
        Check.Equal(12, pressRefusals);
        Check.Equal(ownCodes.Count, codes.Count);
        foreach (var needed in new[]
        {
            "UnexpectedField", "InvalidFieldType", "UnknownPress", "InvalidPressId", "PressAlreadySeen", "PressNotAllowed", "UnsupportedOperation", "UnknownCameraAlias",
        })
        {
            Check.True(refusalResults.Contains(needed), $"A refusal of the kind {needed} has a sample.");
        }

        return Task.CompletedTask;
    }

    // The sources of the AF area hold no sentence of the refusal table and no Japanese character: the sentences are the Agent's.
    public static Task TheAfAreaSourcesHoldNoSentenceAsync()
    {
        var hello = Hello();
        foreach (var fileName in new[] { "WpdCameraAgentAfAreaV3.cs", "WpdCameraAgentProtocolV3AfArea.cs" })
        {
            AssertSourceHoldsNoSentence(fileName, hello);
        }

        return Task.CompletedTask;
    }
}
