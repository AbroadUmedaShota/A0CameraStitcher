using System.Text.Json;
using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The tests of the AF frame move of both cameras from the joined picture of <c>a0.camera-agent.wpd-dual.v3</c> (#442): the operation
/// <c>afAreaJoined</c> and the presses <c>MoveAfAreaJoined</c> and <c>FocusAfterJoinedMove</c>. The answers of the first tests are built
/// in code; the last tests read the section <c>afAreaJoined</c> of the index, as the C++ codec's tests do. The sentences are
/// placeholders: the Agent makes the real ones.
/// </summary>
static partial class WpdCameraAgentProtocolV3Tests
{
    private const string AfAreaJoinedRequestId = "wd-8301";
    private static readonly string AfAreaJoinedMovePressId = string.Concat(Enumerable.Repeat("62", 16));
    private static readonly string AfAreaJoinedFocusPressId = string.Concat(Enumerable.Repeat("63", 16));

    // ---- the answers and the presses, built in code ---------------------------------------------------

    private static JsonObject JoinedCameraJson(string alias, JsonNode? reported, bool? mark, string line = "", string reason = "") => new()
    {
        ["alias"] = alias,
        ["reported"] = reported,
        ["focusMark"] = mark,
        ["line"] = line,
        ["reason"] = reason,
    };

    private static JsonObject JoinedPressJson(string? reason) => new() { ["allowed"] = reason is null, ["reason"] = reason ?? string.Empty };

    internal static JsonObject AfAreaJoinedPayload() => new()
    {
        ["frameNumber"] = 21,
        ["placementSerial"] = 5,
        ["frameWidth"] = 960,
        ["frameHeight"] = 400,
        ["click"] = JoinedPressJson(null),
        ["focus"] = JoinedPressJson(null),
        ["line"] = string.Empty,
        ["requested"] = AfRect(480, 180, 96, 64),
        ["cameras"] = new JsonArray(
            JoinedCameraJson("CAM-A", AfRect(300, 150, 96, 64), true),
            JoinedCameraJson("CAM-B", AfRect(640, 160, 96, 64), false)),
    };

    private static JsonObject AfAreaJoinedPayloadWithoutPicture() => new()
    {
        ["frameNumber"] = 0,
        ["placementSerial"] = 0,
        ["frameWidth"] = 0,
        ["frameHeight"] = 0,
        ["click"] = JoinedPressJson("Placeholder reason for a picture that is not there yet"),
        ["focus"] = JoinedPressJson("Placeholder reason for a picture that is not there yet"),
        ["line"] = string.Empty,
        ["requested"] = null,
        ["cameras"] = new JsonArray(JoinedCameraJson("CAM-A", null, null), JoinedCameraJson("CAM-B", null, null)),
    };

    internal static string AfAreaJoinedAnswer(JsonObject payload, string requestId = AfAreaJoinedRequestId) =>
        Mutate("hello.response.json", root =>
        {
            root["requestId"] = requestId;
            root["resultCode"] = "AfAreaJoined";
            root["payload"] = payload.DeepClone();
        });

    private static WpdV3AfAreaJoinedPress AfAreaJoinedPress(int x = 480, int y = 200) => new()
    {
        SeenFrame = 21,
        SeenSerial = 5,
        FrameWidth = 960,
        FrameHeight = 400,
        X = x,
        Y = y,
    };

    private static JsonObject JoinedCameraOf(JsonObject payload, int index) => payload["cameras"]![index]!.AsObject();

    private static WpdV3Reply<WpdV3AfAreaJoined> ReadAfAreaJoinedAnswer(string json) =>
        WpdCameraAgentProtocolV3Codec.DeserializeAfAreaJoinedResponse(json, AfAreaJoinedRequestId, Registered);

    // ---- the names and the tables ---------------------------------------------------------------------

    public static Task AfAreaJoinedNamesAndTablesAreTheNamesOfTheAgreementAsync()
    {
        Check.Equal("afAreaJoined", WpdCameraAgentProtocolV3.Operations.AfAreaJoined);
        Check.Equal("AfAreaJoined", WpdCameraAgentProtocolV3.ResultCodes.AfAreaJoined);
        Check.Equal("MoveAfAreaJoined", WpdCameraAgentProtocolV3.PressNames.MoveAfAreaJoined);
        Check.Equal("FocusAfterJoinedMove", WpdCameraAgentProtocolV3.PressNames.FocusAfterJoinedMove);
        Check.Equal(9_007_199_254_740_991L, WpdCameraAgentProtocolV3.MaximumJoinedSerial);

        // Both presses are outside the fixed table of eleven presses, follow CaptureOne in the press type, and are refused with the four
        // codes of the focus presses; the seventeen codes of the fixed table stay as they were.
        Check.Equal(11, WpdCameraAgentProtocolV3.PressNames.Required.Count);
        Check.Equal(17, WpdCameraAgentProtocolV3.PressNotAllowedCodes.Count);
        Check.False(WpdCameraAgentProtocolV3.PressNames.Required.Contains("MoveAfAreaJoined"), "MoveAfAreaJoined is outside the fixed press table.");
        Check.False(WpdCameraAgentProtocolV3.PressNames.Required.Contains("FocusAfterJoinedMove"), "FocusAfterJoinedMove is outside the fixed press table.");
        Check.Equal(WpdV3Press.CaptureOne + 1, WpdV3Press.MoveAfAreaJoined);
        Check.Equal(WpdV3Press.MoveAfAreaJoined + 1, WpdV3Press.FocusAfterJoinedMove);
        var focusCodes = WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.Required[(int)WpdV3Press.AutoFocus]];
        foreach (var name in new[] { WpdCameraAgentProtocolV3.PressNames.MoveAfAreaJoined, WpdCameraAgentProtocolV3.PressNames.FocusAfterJoinedMove })
        {
            Check.SequenceEqual(new[] { "liveNotRunning", "captureRunning", "settingsWriteHold", "focusUnavailable" }, WpdCameraAgentProtocolV3.PressCodes[name]);
            Check.SequenceEqual(focusCodes, WpdCameraAgentProtocolV3.PressCodes[name]);
        }

        // Hello does not name the part, and the samples of the part are not among the counted cases.
        var hello = Read("hello.response.json");
        Check.False(
            hello.Contains("AfAreaJoined", StringComparison.OrdinalIgnoreCase) || hello.Contains("FocusAfterJoinedMove", StringComparison.Ordinal),
            "hello does not name the joined AF area.");
        Check.False(LoadCases().Any(sample => sample.Id.StartsWith("af-area", StringComparison.Ordinal)), "The joined AF area samples are not among the counted cases.");
        return Task.CompletedTask;
    }

    public static Task AfAreaJoinedRequestHasAnEmptyPayloadAsync()
    {
        var request = WpdCameraAgentProtocolV3Codec.CreateAfAreaJoinedRequest(AfAreaJoinedRequestId);
        Check.Equal("afAreaJoined", JsonNode.Parse(request)!["operation"]!.GetValue<string>());
        Check.Equal(0, JsonNode.Parse(request)!["payload"]!.AsObject().Count);
        Check.Equal(Compact(Read("af-area-joined.request.json")), request);
        return Task.CompletedTask;
    }

    // ---- the presses ----------------------------------------------------------------------------------

    public static Task MoveAfAreaJoinedPressRequestsAreWrittenFieldForFieldAsync()
    {
        var press = AfAreaJoinedPress();
        var request = WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaJoinedPressRequest("wd-8311", AfAreaJoinedMovePressId, press);
        Check.Equal(Compact(Read("af-area-joined-press-move.request.json")), request);
        var payload = JsonNode.Parse(request)!["payload"]!.AsObject();
        Check.SequenceEqual(
            new[] { "press", "pressId", "seenFrame", "seenSerial", "frameWidth", "frameHeight", "x", "y" },
            payload.Select(pair => pair.Key));

        // The corners of the ranges are written, and the serial keeps 53 bits.
        _ = WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaJoinedPressRequest(
            "wd-8312", AfAreaJoinedMovePressId, AfAreaJoinedPress(0, 0) with { SeenFrame = 1, SeenSerial = 0, FrameWidth = 1, FrameHeight = 1 });
        var corner = AfAreaJoinedPress(1023, 1023) with
        {
            SeenFrame = int.MaxValue,
            SeenSerial = WpdCameraAgentProtocolV3.MaximumJoinedSerial,
            FrameWidth = 1024,
            FrameHeight = 1024,
        };
        var cornerRequest = WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaJoinedPressRequest("wd-8312", AfAreaJoinedMovePressId, corner);
        Check.Equal(Compact(Read("af-area-joined-press-move-corner.request.json")), cornerRequest);
        Check.Equal(WpdCameraAgentProtocolV3.MaximumJoinedSerial, JsonNode.Parse(cornerRequest)!["payload"]!["seenSerial"]!.GetValue<long>());

        // A value that the Agent would refuse is refused before anything is written, with the code the Agent answers.
        void Refused(string code, WpdV3AfAreaJoinedPress broken) =>
            Violates(code, () => WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaJoinedPressRequest("wd-8203", AfAreaJoinedMovePressId, broken));
        Refused("InvalidFieldType", press with { SeenFrame = 0 });
        Refused("InvalidFieldType", press with { SeenFrame = -1 });
        Refused("InvalidFieldType", press with { SeenSerial = -1 });
        Refused("InvalidFieldType", press with { SeenSerial = WpdCameraAgentProtocolV3.MaximumJoinedSerial + 1 });
        Refused("InvalidFieldType", press with { FrameWidth = 0 });
        Refused("InvalidFieldType", press with { FrameWidth = 1025 });
        Refused("InvalidFieldType", press with { FrameHeight = 0 });
        Refused("InvalidFieldType", press with { FrameHeight = 1025 });
        Refused("InvalidFieldType", press with { X = 960 });
        Refused("InvalidFieldType", press with { X = -1 });
        Refused("InvalidFieldType", press with { Y = 400 });
        Refused("InvalidFieldType", press with { Y = -1 });
        Violates("InvalidPressId", () => WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaJoinedPressRequest("wd-8203", "short", press));
        Check.Throws<ArgumentNullException>(() => WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaJoinedPressRequest("wd-8203", AfAreaJoinedMovePressId, null!));

        // The second press carries its name and its ID, and nothing else.
        var focus = WpdCameraAgentProtocolV3Codec.CreateFocusAfterJoinedMovePressRequest("wd-8321", AfAreaJoinedFocusPressId);
        Check.Equal(Compact(Read("af-area-joined-press-focus.request.json")), focus);
        Check.SequenceEqual(new[] { "press", "pressId" }, JsonNode.Parse(focus)!["payload"]!.AsObject().Select(pair => pair.Key));
        Violates("InvalidPressId", () => WpdCameraAgentProtocolV3Codec.CreateFocusAfterJoinedMovePressRequest("wd-8321", "short"));
        return Task.CompletedTask;
    }

    // The acceptance repeats the press: a field that differs, is missing or is added is not an acceptance of this press.
    public static Task AfAreaJoinedAnswersAreReadAgainstThePressThatWasSentAsync()
    {
        var hello = Hello();
        var press = AfAreaJoinedPress();
        var sent = new WpdV3PressResult { Press = WpdV3Press.MoveAfAreaJoined, PressId = AfAreaJoinedMovePressId, AfAreaJoined = press };
        const string RequestId = "wd-8311";

        string Answer(Action<JsonObject>? edit = null) => Mutate("press-start.response.json", root =>
        {
            root["requestId"] = RequestId;
            root["payload"] = JsonNode.Parse(WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaJoinedPressRequest(RequestId, AfAreaJoinedMovePressId, press))!["payload"]!.DeepClone();
            edit?.Invoke(root["payload"]!.AsObject());
        });

        var accepted = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Answer(), RequestId, sent, hello);
        Check.True(accepted.Succeeded && accepted.Value!.AfAreaJoined == press && accepted.Value.Press == WpdV3Press.MoveAfAreaJoined, "The acceptance of the press is read.");

        void Broken(Action<JsonObject> edit) =>
            Check.Throws<HardwareProtocolViolationException>(() =>
                WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Answer(edit), RequestId, sent, hello));
        Broken(payload => payload["seenFrame"] = 22);
        Broken(payload => payload["seenSerial"] = 6);
        Broken(payload => payload["frameWidth"] = 961);
        Broken(payload => payload["frameHeight"] = 401);
        Broken(payload => payload["x"] = 481);
        Broken(payload => payload["y"] = 201);
        Broken(payload => payload["cameraAlias"] = "CAM-A");
        Broken(payload => payload.Remove("y"));
        Broken(payload => payload["press"] = "MoveAfArea");
        Broken(payload => payload["pressId"] = AfAreaJoinedFocusPressId);
        Broken(payload => payload["x"] = "480");
        Broken(payload => payload["seenSerial"] = 5.5);
        Broken(payload => payload["seenSerial"] = "5");

        // A refusal with a code of the press is read with the sentence of the table of hello; a code of another press is a violation; the
        // press names no camera, so a refusal for a camera is not its own.
        string Refusal(string code) => Mutate("refuse-capture-live-not-running.response.json", root =>
        {
            root["requestId"] = RequestId;
            Put(root, "code", code);
        });
        foreach (var code in WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.MoveAfAreaJoined])
        {
            var refused = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Refusal(code), RequestId, sent, hello).Refusal!;
            Check.Equal(code, refused.Code!);
            Check.Equal(hello.PressRefusals.Single(row => row.Code == code).Text, refused.Text!);
        }

        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Refusal("seenSerialChanged"), RequestId, sent, hello));
        Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Mutate("af-area-refuse-unknown-camera-alias.response.json", root => root["requestId"] = RequestId), RequestId, sent, hello));

        // What was sent is checked as well: a press with no fields, or with the fields of another press, is a fault of the caller.
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Answer(), RequestId, sent with { AfAreaJoined = null }, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Answer(), RequestId, sent with { CameraAlias = "CAM-A" }, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Answer(), RequestId, sent with { AfAreaJoined = press with { X = 960 } }, hello));

        // The second press: the acceptance repeats its name and its ID only.
        const string FocusRequestId = "wd-8321";
        var focusSent = new WpdV3PressResult { Press = WpdV3Press.FocusAfterJoinedMove, PressId = AfAreaJoinedFocusPressId };
        string FocusAnswer(Action<JsonObject>? edit = null) => Mutate("press-start.response.json", root =>
        {
            root["requestId"] = FocusRequestId;
            root["payload"] = JsonNode.Parse(WpdCameraAgentProtocolV3Codec.CreateFocusAfterJoinedMovePressRequest(FocusRequestId, AfAreaJoinedFocusPressId))!["payload"]!.DeepClone();
            edit?.Invoke(root["payload"]!.AsObject());
        });
        var focusAccepted = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(FocusAnswer(), FocusRequestId, focusSent, hello);
        Check.True(focusAccepted.Succeeded && focusAccepted.Value!.Press == WpdV3Press.FocusAfterJoinedMove && focusAccepted.Value.AfAreaJoined is null,
            "The acceptance of the second press is read.");
        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializePressResponse(FocusAnswer(payload => payload["cameraAlias"] = "CAM-A"), FocusRequestId, focusSent, hello));
        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializePressResponse(FocusAnswer(payload => payload["pressId"] = AfAreaJoinedMovePressId), FocusRequestId, focusSent, hello));
        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializePressResponse(FocusAnswer(payload => payload["press"] = "MoveAfAreaJoined"), FocusRequestId, focusSent, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            FocusAnswer(), FocusRequestId, focusSent with { AfAreaJoined = press }, hello));
        return Task.CompletedTask;
    }

    // ---- the answer -----------------------------------------------------------------------------------

    public static Task AfAreaJoinedAnswerIsReadAsTheAgentSaidItAsync()
    {
        var reply = ReadAfAreaJoinedAnswer(AfAreaJoinedAnswer(AfAreaJoinedPayload()));
        Check.True(reply.Succeeded, "The answer is read as an acceptance.");
        var answer = reply.Value!;
        Check.Equal(21, answer.FrameNumber);
        Check.Equal(5L, answer.PlacementSerial);
        Check.Equal(960, answer.FrameWidth);
        Check.Equal(400, answer.FrameHeight);
        Check.True(answer.Click.Allowed && answer.Click.Reason.Length == 0, "A press that is allowed has no reason.");
        Check.True(answer.Focus.Allowed && answer.Focus.Reason.Length == 0, "A focus that is allowed has no reason.");
        Check.Equal(string.Empty, answer.Line);
        Check.Equal(new WpdV3AfRect { X = 480, Y = 180, Width = 96, Height = 64 }, answer.Requested!);
        Check.SequenceEqual(Registered, answer.Cameras.Select(camera => camera.Alias));
        Check.Equal(new WpdV3AfRect { X = 300, Y = 150, Width = 96, Height = 64 }, answer.Cameras[0].Reported!);
        Check.True(answer.Cameras[0].FocusMark == true && answer.Cameras[1].FocusMark == false, "The focus marks are read as they were said.");

        // A mark that is not known, a camera that is not placed, a move that runs, and no picture.
        var unknownMark = AfAreaJoinedPayload();
        JoinedCameraOf(unknownMark, 0)["focusMark"] = null;
        var unknown = ReadAfAreaJoinedAnswer(AfAreaJoinedAnswer(unknownMark)).Value!.Cameras[0];
        Check.True(unknown.FocusMark is null && unknown.Reported is not null, "A mark that is not known is null.");
        var oneSide = AfAreaJoinedPayload();
        oneSide["cameras"]!.AsArray()[1] = JoinedCameraJson("CAM-B", null, null, string.Empty, "Placeholder reason for a camera that has no frame on this place");
        oneSide["focus"] = JoinedPressJson("Placeholder reason for AF that is not offered");
        var side = ReadAfAreaJoinedAnswer(AfAreaJoinedAnswer(oneSide)).Value!;
        Check.True(side.Cameras[1].Reported is null && side.Cameras[1].FocusMark is null && side.Cameras[1].Reason.Length > 0 &&
                   side.Click.Allowed && !side.Focus.Allowed && side.Focus.Reason.Length > 0, "An answer in which only one camera is placed is read as it is.");
        var busy = AfAreaJoinedPayload();
        busy["click"] = JoinedPressJson("Placeholder reason for a press that is not allowed");
        busy["focus"] = JoinedPressJson("Placeholder reason for a press that is not allowed");
        busy["line"] = "Placeholder line while the AF frames move";
        var running = ReadAfAreaJoinedAnswer(AfAreaJoinedAnswer(busy)).Value!;
        Check.True(!running.Click.Allowed && !running.Focus.Allowed && running.Line.Length > 0 && running.Requested is not null, "A move that runs is read as it is.");
        var empty = ReadAfAreaJoinedAnswer(AfAreaJoinedAnswer(AfAreaJoinedPayloadWithoutPicture())).Value!;
        Check.True(empty.FrameNumber == 0 && empty.PlacementSerial == 0 && empty.FrameWidth == 0 && empty.FrameHeight == 0 && !empty.Click.Allowed &&
                   empty.Requested is null && empty.Cameras.All(camera => camera.Reported is null && camera.FocusMark is null), "An answer without a picture is read as it is.");

        // The largest numbers and a rectangle that ends on the last pixel are inside.
        var edge = AfAreaJoinedPayload();
        edge["frameNumber"] = int.MaxValue;
        edge["placementSerial"] = WpdCameraAgentProtocolV3.MaximumJoinedSerial;
        edge["frameWidth"] = 1024;
        edge["frameHeight"] = 1024;
        edge["requested"] = AfRect(928, 960, 96, 64);
        JoinedCameraOf(edge, 0)["reported"] = AfRect(0, 0, 1024, 1024);
        var edgeAnswer = ReadAfAreaJoinedAnswer(AfAreaJoinedAnswer(edge)).Value!;
        Check.Equal(WpdCameraAgentProtocolV3.MaximumJoinedSerial, edgeAnswer.PlacementSerial);

        // An Agent without the part refuses the operation; the refusal is returned, not thrown.
        var unsupported = ReadAfAreaJoinedAnswer(Mutate("af-area-joined-unsupported.response.json", root => root["requestId"] = AfAreaJoinedRequestId));
        Check.True(!unsupported.Succeeded && unsupported.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the joined AF area refuses it as unknown.");

        // It is the answer of its own request and its own operation, and the aliases it is read against are hello's.
        Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaJoinedResponse(AfAreaJoinedAnswer(AfAreaJoinedPayload()), "wd-8199", Registered));
        Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaResponse(AfAreaJoinedAnswer(AfAreaJoinedPayload()), AfAreaJoinedRequestId, Registered));
        Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaJoinedResponse(AfAreaAnswer(AfAreaPayload(), AfAreaJoinedRequestId), AfAreaJoinedRequestId, Registered));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaJoinedResponse(AfAreaJoinedAnswer(AfAreaJoinedPayload()), AfAreaJoinedRequestId, []));
        return Task.CompletedTask;
    }

    public static Task BrokenAfAreaJoinedAnswersAreViolationsAsync()
    {
        void Broken(string name, Action<JsonObject> edit)
        {
            var payload = AfAreaJoinedPayload();
            edit(payload);
            try
            {
                Check.Throws<HardwareProtocolViolationException>(() => ReadAfAreaJoinedAnswer(AfAreaJoinedAnswer(payload)));
            }
            catch (InvalidOperationException exception)
            {
                throw new InvalidOperationException($"{name}: {exception.Message}", exception);
            }
        }

        Broken("a field added to the payload", payload => payload["extra"] = 1);
        Broken("a field missing from the payload", payload => payload.Remove("line"));
        Broken("a frame number as a string", payload => payload["frameNumber"] = "21");
        Broken("a negative frame number", payload => payload["frameNumber"] = -1);
        Broken("a fractional frame number", payload => payload["frameNumber"] = 21.5);
        Broken("a serial as a string", payload => payload["placementSerial"] = "5");
        Broken("a negative serial", payload => payload["placementSerial"] = -1);
        Broken("a serial of 2^53", payload => payload["placementSerial"] = WpdCameraAgentProtocolV3.MaximumJoinedSerial + 1);
        Broken("a fractional serial", payload => payload["placementSerial"] = 5.5);
        Broken("a width of zero with a picture", payload => payload["frameWidth"] = 0);
        Broken("a width past the limit", payload => payload["frameWidth"] = 1025);
        Broken("a height of zero with a picture", payload => payload["frameHeight"] = 0);
        Broken("a height past the limit", payload => payload["frameHeight"] = 1025);
        Broken("a size without a picture", payload => payload["frameNumber"] = 0);
        Broken("a field added to a press", payload => payload["click"]!["extra"] = 1);
        Broken("a press flag that is not a boolean", payload => payload["click"]!["allowed"] = 1);
        Broken("a click that is allowed with a reason", payload => payload["click"]!["reason"] = "Placeholder reason");
        Broken("a click that is not allowed without a reason", payload => payload["click"]!["allowed"] = false);
        Broken("a focus that is allowed with a reason", payload => payload["focus"]!["reason"] = "Placeholder reason");
        Broken("a focus that is not allowed without a reason", payload => payload["focus"]!["allowed"] = false);
        Broken("a reason with a camera alias", payload => payload["click"] = JoinedPressJson("Use CAM-A instead"));
        Broken("a reason with a time", payload => payload["focus"] = JoinedPressJson("Seen at 10:25"));
        Broken("a reason of 513 bytes", payload => payload["click"] = JoinedPressJson(new string('あ', 171)));
        Broken("a click that is allowed without a picture", payload =>
        {
            var empty = AfAreaJoinedPayloadWithoutPicture();
            empty["click"] = JoinedPressJson(null);
            foreach (var key in payload.Select(pair => pair.Key).ToList())
            {
                payload.Remove(key);
            }

            foreach (var pair in empty.ToList())
            {
                empty.Remove(pair.Key);
                payload[pair.Key] = pair.Value;
            }
        });
        Broken("a line that is not a string", payload => payload["line"] = 5);
        Broken("a date in the line", payload => payload["line"] = "Moved on 2026-12-09");
        Broken("a requested rectangle that is not an object", payload => payload["requested"] = 0);
        Broken("a field missing from the requested rectangle", payload => payload["requested"]!.AsObject().Remove("x"));
        Broken("a requested rectangle of zero width", payload => payload["requested"]!["width"] = 0);
        Broken("a requested rectangle past the right edge", payload => payload["requested"]!["x"] = 900);
        Broken("a requested rectangle past the bottom edge", payload => payload["requested"]!["y"] = 396);
        Broken("a requested rectangle that starts outside", payload => payload["requested"] = AfRect(960, 1, 1, 1));
        Broken("a camera list that is not a list", payload => payload["cameras"] = new JsonObject());
        Broken("a missing camera", payload => payload["cameras"]!.AsArray().RemoveAt(1));
        Broken("a camera too many", payload => payload["cameras"]!.AsArray().Add(JoinedCameraJson("CAM-C", null, null)));
        Broken("cameras in another order", payload =>
        {
            JoinedCameraOf(payload, 0)["alias"] = "CAM-B";
            JoinedCameraOf(payload, 1)["alias"] = "CAM-A";
        });
        Broken("a camera that is not registered", payload => JoinedCameraOf(payload, 1)["alias"] = "CAM-Z");
        Broken("a field added to a camera", payload => JoinedCameraOf(payload, 0)["extra"] = 1);
        Broken("a field missing from a camera", payload => JoinedCameraOf(payload, 0).Remove("focusMark"));
        Broken("a camera line that is not a string", payload => JoinedCameraOf(payload, 0)["line"] = 5);
        Broken("a run ID in a camera line", payload => JoinedCameraOf(payload, 0)["line"] = "From run-12-3");
        Broken("a camera alias in a camera reason", payload => JoinedCameraOf(payload, 1)["reason"] = "Placeholder CAM-B reason");
        Broken("a camera reason that is not a string", payload => JoinedCameraOf(payload, 1)["reason"] = null);
        Broken("a reported rectangle that is not an object", payload => JoinedCameraOf(payload, 0)["reported"] = 0);
        Broken("a negative edge", payload => JoinedCameraOf(payload, 0)["reported"]!["x"] = -1);
        Broken("a reported rectangle of zero height", payload => JoinedCameraOf(payload, 0)["reported"]!["height"] = 0);
        Broken("a reported rectangle past the right edge", payload => JoinedCameraOf(payload, 0)["reported"]!["x"] = 950);
        Broken("a reported rectangle without a picture", payload =>
        {
            payload["cameras"]!.AsArray()[0] = JoinedCameraJson("CAM-A", AfRect(0, 0, 1, 1), null);
            payload["frameNumber"] = 0;
            payload["frameWidth"] = 0;
            payload["frameHeight"] = 0;
            payload["placementSerial"] = 0;
            payload["requested"] = null;
            payload["click"] = JoinedPressJson("Placeholder reason");
            payload["focus"] = JoinedPressJson("Placeholder reason");
        });
        Broken("a focus mark that is a string", payload => JoinedCameraOf(payload, 0)["focusMark"] = "true");
        Broken("a focus mark that is a number", payload => JoinedCameraOf(payload, 1)["focusMark"] = 0);
        Broken("a focus mark without a reported rectangle", payload => JoinedCameraOf(payload, 0)["reported"] = null);
        return Task.CompletedTask;
    }

    // ---- the samples ----------------------------------------------------------------------------------

    private static readonly string[] MoveAfAreaJoinedPayloadKeys = ["press", "pressId", "seenFrame", "seenSerial", "frameWidth", "frameHeight", "x", "y"];

    private static WpdV3AfAreaJoinedPress? AfAreaJoinedPressOfSample(JsonObject payload)
    {
        if (!payload.Select(pair => pair.Key).SequenceEqual(MoveAfAreaJoinedPayloadKeys))
        {
            return null;
        }

        int? Int(string name) => payload[name] is JsonValue value && value.TryGetValue<int>(out var number) ? number : null;
        long? Long(string name) => payload[name] is JsonValue value && value.TryGetValue<long>(out var number) ? number : null;
        if (Int("seenFrame") is not { } seenFrame || Long("seenSerial") is not { } seenSerial || Int("frameWidth") is not { } width ||
            Int("frameHeight") is not { } height || Int("x") is not { } x || Int("y") is not { } y)
        {
            return null;
        }

        return new WpdV3AfAreaJoinedPress { SeenFrame = seenFrame, SeenSerial = seenSerial, FrameWidth = width, FrameHeight = height, X = x, Y = y };
    }

    private static bool ClientWritesAfAreaJoinedPress(string requestId, string pressId, WpdV3AfAreaJoinedPress? press)
    {
        if (press is null)
        {
            return false;
        }

        try
        {
            _ = WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaJoinedPressRequest(requestId, pressId, press);
            return true;
        }
        catch (HardwareProtocolViolationException)
        {
            return false;
        }
    }

    // The section `afAreaJoined` of the index: the tables, then every sample read (the answers) or written and read (the presses) by the
    // codec. An Agent without the part refuses the operation as unknown and the presses as unknown presses. Both ends read the same
    // section: the C++ codec's tests judge the same samples.
    public static Task AfAreaJoinedSamplesAreReadAndWrittenAsync()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var section = document.RootElement.GetProperty("afAreaJoined");
        Check.Equal(WpdCameraAgentProtocolV3.Operations.AfAreaJoined, section.GetProperty("operation").GetString()!);
        Check.Equal(WpdCameraAgentProtocolV3.ResultCodes.AfAreaJoined, section.GetProperty("resultCode").GetString()!);
        Check.Equal(WpdCameraAgentProtocolV3.PressNames.MoveAfAreaJoined, section.GetProperty("press").GetString()!);
        Check.Equal(WpdCameraAgentProtocolV3.PressNames.FocusAfterJoinedMove, section.GetProperty("focusPress").GetString()!);
        var ownCodes = WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.MoveAfAreaJoined];
        Check.SequenceEqual(ownCodes, IndexList(section, "pressNotAllowedCodes"));
        var limits = section.GetProperty("limits");
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCameraCount, limits.GetProperty("maxCameras").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCompositeFrameDimension, limits.GetProperty("maxFrameDimension").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCounter, limits.GetProperty("maxCounter").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumJoinedSerial, limits.GetProperty("maxSerial").GetInt64());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumTextBytes, limits.GetProperty("maxTextBytes").GetInt32());

        // The fixed tables and the counts of the cases are the ones before.
        Check.False(LoadCases().Any(sample => sample.Id.StartsWith("af-area", StringComparison.Ordinal)), "The joined AF area samples are not among the counted cases.");
        var tablePresses = IndexList(document.RootElement, "presses");
        Check.False(tablePresses.Contains(WpdCameraAgentProtocolV3.PressNames.MoveAfAreaJoined) || tablePresses.Contains(WpdCameraAgentProtocolV3.PressNames.FocusAfterJoinedMove),
            "The press table of hello does not hold the joined presses.");

        // Every joined AF area file of the folder is listed once, and every listed file is there.
        var listed = new SortedSet<string>(StringComparer.Ordinal);
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            listed.Add(item.GetProperty("request").GetString()!);
            listed.Add(item.GetProperty("response").GetString()!);
        }

        var inFolder = new SortedSet<string>(
            Directory.EnumerateFiles(FixtureDirectory, "af-area-joined*").Select(path => Path.GetFileName(path)!), StringComparer.Ordinal);
        Check.SequenceEqual(inFolder, listed);

        var hello = Hello();
        var ids = new HashSet<string>();
        var codes = new HashSet<string>();
        var refusalResults = new HashSet<string>();
        var marks = new HashSet<string>();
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

            if (item.GetProperty("operation").GetString() == "afAreaJoined")
            {
                // The operation has no field: the request is the one the client writes, and a request with a field is not.
                if (id == "af-area-joined-extra-field")
                {
                    Check.False(Compact(Read(requestFile)).Contains("\"payload\":{}", StringComparison.Ordinal), "The extra field is in the request.");
                }
                else
                {
                    Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateAfAreaJoinedRequest(requestId));
                }

                var reply = WpdCameraAgentProtocolV3Codec.DeserializeAfAreaJoinedResponse(answer, requestId, Registered);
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
                var written = Node(responseFile)["payload"]!.AsObject();
                var read = reply.Value!;
                Check.Equal(written["frameNumber"]!.GetValue<int>(), read.FrameNumber);
                Check.Equal(written["placementSerial"]!.GetValue<long>(), read.PlacementSerial);
                Check.Equal(written["frameWidth"]!.GetValue<int>(), read.FrameWidth);
                Check.Equal(written["frameHeight"]!.GetValue<int>(), read.FrameHeight);
                Check.Equal(written["click"]!["allowed"]!.GetValue<bool>(), read.Click.Allowed);
                Check.Equal(written["click"]!["reason"]!.GetValue<string>(), read.Click.Reason);
                Check.Equal(written["focus"]!["allowed"]!.GetValue<bool>(), read.Focus.Allowed);
                Check.Equal(written["focus"]!["reason"]!.GetValue<string>(), read.Focus.Reason);
                Check.Equal(written["line"]!.GetValue<string>(), read.Line);
                Check.Equal(written["requested"] is null, read.Requested is null);
                var cameras = written["cameras"]!.AsArray();
                Check.Equal(cameras.Count, read.Cameras.Count);
                for (var index = 0; index < cameras.Count; index++)
                {
                    var camera = cameras[index]!.AsObject();
                    var readCamera = read.Cameras[index];
                    Check.Equal(camera["alias"]!.GetValue<string>(), readCamera.Alias);
                    Check.Equal(camera["reported"] is null, readCamera.Reported is null);
                    Check.Equal(camera["line"]!.GetValue<string>(), readCamera.Line);
                    Check.Equal(camera["reason"]!.GetValue<string>(), readCamera.Reason);
                    var mark = camera["focusMark"] is JsonValue value ? value.GetValue<bool>() : (bool?)null;
                    Check.Equal(mark, readCamera.FocusMark);
                    marks.Add(mark is null ? "null" : mark.Value ? "true" : "false");
                }

                // The answer is not the answer of another request or of another operation.
                Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaJoinedResponse(answer, "wd-8199", Registered));
                Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaResponse(answer, requestId, Registered));
                continue;
            }

            // A press. A request that the client can write is written byte for byte; one that it refuses to write (a number out of its range,
            // a press ID that is not one, a field that is missing or added) is read from the other end: the answer is a refusal of the form of
            // the request.
            var payload = Node(requestFile)["payload"]!.AsObject();
            var pressName = payload["press"]!.GetValue<string>();
            var pressId = payload["pressId"]!.GetValue<string>();
            var isFocus = pressName == WpdCameraAgentProtocolV3.PressNames.FocusAfterJoinedMove;
            Check.True(isFocus || pressName == WpdCameraAgentProtocolV3.PressNames.MoveAfAreaJoined, $"{id}: the press is a joined press.");
            var press = isFocus ? null : AfAreaJoinedPressOfSample(payload);
            bool canWrite;
            if (isFocus)
            {
                canWrite = payload.Count == 2 && ClientWritesFocusAfterJoinedMovePress(requestId, pressId);
                if (canWrite)
                {
                    Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateFocusAfterJoinedMovePressRequest(requestId, pressId));
                }
            }
            else
            {
                canWrite = ClientWritesAfAreaJoinedPress(requestId, pressId, press);
                if (canWrite)
                {
                    Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaJoinedPressRequest(requestId, pressId, press!));
                }
            }

            if (!canWrite)
            {
                Check.True(kind == "refuse" && resultCode is "UnexpectedField" or "InvalidFieldType" or "UnknownPress" or "InvalidPressId",
                    $"{id}: a request that the client does not write is refused by its form.");
                if (press is not null)
                {
                    // The client refuses the fields, or the press id, with the code that the Agent answers.
                    var idToWrite = resultCode == "InvalidPressId" ? pressId : new string('d', 32);
                    Violates(resultCode, () => WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaJoinedPressRequest(requestId, idToWrite, press!));
                }
            }

            var sent = isFocus
                ? new WpdV3PressResult { Press = WpdV3Press.FocusAfterJoinedMove, PressId = canWrite ? pressId : new string('d', 32) }
                : new WpdV3PressResult
                {
                    Press = WpdV3Press.MoveAfAreaJoined,
                    PressId = canWrite ? pressId : new string('d', 32),
                    AfAreaJoined = canWrite ? press : AfAreaJoinedPress(),
                };
            var pressReply = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(answer, requestId, sent, hello);
            Check.True(pressReply.Succeeded == (kind == "accept"), $"{id}: read as an {(kind == "accept" ? "acceptance" : "refusal")}.");
            if (kind == "accept")
            {
                pressAccepts++;
                Check.Equal(isFocus ? WpdV3Press.FocusAfterJoinedMove : WpdV3Press.MoveAfAreaJoined, pressReply.Value!.Press);
                if (isFocus)
                {
                    Check.True(pressReply.Value.AfAreaJoined is null, $"{id}: the acceptance of the second press carries no fields.");
                }
                else
                {
                    Check.Equal(press!, pressReply.Value.AfAreaJoined!);
                }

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

        Check.Equal(4, states);
        Check.Equal(2, readRefusals);
        Check.Equal(3, pressAccepts);
        Check.Equal(20, pressRefusals);
        Check.Equal(ownCodes.Count, codes.Count);
        Check.True(marks.SetEquals(["true", "false", "null"]), "The focus mark is true, false and null in some sample.");
        foreach (var needed in new[] { "UnexpectedField", "InvalidFieldType", "UnknownPress", "InvalidPressId", "PressAlreadySeen", "PressNotAllowed", "UnsupportedOperation" })
        {
            Check.True(refusalResults.Contains(needed), $"A refusal of the kind {needed} has a sample.");
        }

        return Task.CompletedTask;
    }

    private static bool ClientWritesFocusAfterJoinedMovePress(string requestId, string pressId)
    {
        try
        {
            _ = WpdCameraAgentProtocolV3Codec.CreateFocusAfterJoinedMovePressRequest(requestId, pressId);
            return true;
        }
        catch (HardwareProtocolViolationException)
        {
            return false;
        }
    }

    // The sources of the joined AF area hold no sentence of the refusal table and no Japanese character: the sentences are the Agent's.
    public static Task TheAfAreaJoinedSourcesHoldNoSentenceAsync()
    {
        var hello = Hello();
        foreach (var fileName in new[] { "WpdCameraAgentAfAreaJoinedV3.cs", "WpdCameraAgentProtocolV3AfAreaJoined.cs" })
        {
            AssertSourceHoldsNoSentence(fileName, hello);
        }

        return Task.CompletedTask;
    }
}
