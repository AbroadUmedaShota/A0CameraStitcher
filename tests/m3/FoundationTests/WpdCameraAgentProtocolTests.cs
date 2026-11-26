using System.Buffers.Binary;
using System.IO.Pipes;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// Tests for the C# side of <c>a0.camera-agent.wpd-dual.v1</c> (Issue #351). They read the samples under
/// <c>tests/fixtures/wpd-camera-agent-v1</c>, which the C++ codec's tests read too. A case the C# side
/// cannot build (a request the client refuses to write) is checked from the other end: the client's own
/// refusal, and the answer the Agent gives to it.
/// </summary>
static class WpdCameraAgentProtocolTests
{
    private static readonly string FixtureDirectory =
        Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v1");

    private static string Read(string name)
    {
        var path = Path.Combine(FixtureDirectory, name);
        Check.True(File.Exists(path), $"The sample '{name}' was not copied next to the test binary.");
        return File.ReadAllText(path, new UTF8Encoding(false, true));
    }

    private static JsonObject Node(string name) => JsonNode.Parse(Read(name))!.AsObject();

    private static string RequestIdOf(string requestFile) => Node(requestFile)["requestId"]!.GetValue<string>();

    private static string Mutate(string name, Action<JsonObject> edit)
    {
        var root = Node(name);
        edit(root);
        return root.ToJsonString();
    }

    private static void Violates(string errorCode, Action action) => Check.ThrowsHardwareProtocol(errorCode, action);

    private sealed record SampleCase(
        string Id,
        string Operation,
        bool Accept,
        string? Request,
        string? SynthesisFrom,
        string Response,
        string ResultCode);

    private static List<SampleCase> LoadCases(out JsonElement limits, out string[] registeredAliases)
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var root = document.RootElement;
        Check.Equal(WpdCameraAgentProtocol.SchemaVersion, root.GetProperty("schemaVersion").GetString());
        Check.Equal(WpdCameraAgentProtocol.Marker, root.GetProperty("marker").GetString());
        limits = root.GetProperty("limits").Clone();
        registeredAliases = root.GetProperty("registeredAliases").EnumerateArray().Select(item => item.GetString()!).ToArray();

        var cases = new List<SampleCase>();
        foreach (var item in root.GetProperty("cases").EnumerateArray())
        {
            cases.Add(new SampleCase(
                item.GetProperty("id").GetString()!,
                item.GetProperty("operation").GetString()!,
                item.GetProperty("kind").GetString() == "accept",
                item.TryGetProperty("request", out var request) ? request.GetString() : null,
                item.TryGetProperty("requestSynthesis", out var synthesis) ? synthesis.GetProperty("from").GetString() : null,
                item.GetProperty("response").GetString()!,
                item.GetProperty("resultCode").GetString()!));
        }

        return cases;
    }

    // The request file a case stands for: its own file, or the file a synthesized request is built from.
    private static string RequestFileOf(SampleCase sample) => sample.Request ?? sample.SynthesisFrom!;

    // Writes the request this client would write for a sample request file. Throws a protocol violation
    // when the client refuses to write it.
    private static string Create(string requestFile, IReadOnlyList<string> registeredAliases)
    {
        var request = Node(requestFile);
        var requestId = request["requestId"]!.GetValue<string>();
        var payload = request["payload"]!.AsObject();
        return request["operation"]!.GetValue<string>() switch
        {
            "hello" => WpdCameraAgentProtocolCodec.CreateHelloRequest(requestId),
            "state" => WpdCameraAgentProtocolCodec.CreateStateRequest(requestId),
            "press" => WpdCameraAgentProtocolCodec.CreatePressRequest(
                requestId,
                payload["press"]!.GetValue<string>() switch
                {
                    "StartLive" => WpdPress.StartLive,
                    "StopLive" => WpdPress.StopLive,
                    _ => (WpdPress)(-1),
                },
                payload["pressId"]!.GetValue<string>()),
            "frame" => WpdCameraAgentProtocolCodec.CreateFrameRequest(
                requestId, payload["cameraAlias"]!.GetValue<string>(), registeredAliases),
            _ => throw new InvalidOperationException("The client has no such operation."),
        };
    }

    // ---- samples ----------------------------------------------------------------------------------

    public static Task AcceptedSamplesAsync()
    {
        var cases = LoadCases(out var limits, out var registered);

        Check.Equal(WpdCameraAgentProtocol.MaximumRequestBytes, limits.GetProperty("maxRequestBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocol.MaximumResponseBytes, limits.GetProperty("maxResponseBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocol.MaximumFrameBytes, limits.GetProperty("maxFrameBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocol.MaximumFrameDimension, limits.GetProperty("maxFrameWidth").GetInt32());
        Check.Equal(WpdCameraAgentProtocol.MaximumFrameDimension, limits.GetProperty("maxFrameHeight").GetInt32());

        var accepted = cases.Where(sample => sample.Accept).ToList();
        Check.True(accepted.Count >= 8, "The samples must carry the accepted cases of all four operations.");

        foreach (var sample in accepted)
        {
            // The request this client writes is the sample, field for field.
            var written = JsonNode.Parse(Create(RequestFileOf(sample), registered));
            Check.True(
                JsonNode.DeepEquals(written, Node(RequestFileOf(sample))),
                $"{sample.Id}: the client's request differs from the sample request.");

            var requestId = RequestIdOf(RequestFileOf(sample));
            var json = Read(sample.Response);
            switch (sample.Operation)
            {
                case "hello":
                {
                    var reply = WpdCameraAgentProtocolCodec.DeserializeHelloResponse(json, requestId);
                    Check.True(reply.Succeeded, $"{sample.Id}: hello must be accepted.");
                    Check.Equal(WpdCameraAgentProtocol.Stage, reply.Value!.Stage);
                    Check.SequenceEqual(registered, reply.Value.Cameras);
                    Check.SequenceEqual(WpdCameraAgentProtocol.PressNames.Required, reply.Value.Presses);
                    break;
                }

                case "state":
                {
                    var reply = WpdCameraAgentProtocolCodec.DeserializeStateResponse(json, requestId, registered);
                    Check.True(reply.Succeeded, $"{sample.Id}: state must be accepted.");
                    var state = reply.Value!;
                    Check.SequenceEqual(registered, state.Cameras.Select(camera => camera.Alias));
                    Check.SequenceEqual(
                        WpdCameraAgentProtocol.PressNames.Required,
                        state.Presses.Select(press => press.Press.ToString()));
                    var expected = Node(sample.Response)["payload"]!["cameras"]!.AsArray();
                    for (var index = 0; index < expected.Count; index++)
                    {
                        Check.Equal(expected[index]!["state"]!.GetValue<string>(), state.Cameras[index].State.ToString().ToLowerInvariant());
                        Check.Equal(expected[index]!["frameCount"]!.GetValue<int>(), state.Cameras[index].FrameCount);
                        Check.Equal(expected[index]!["frameAgeMs"]?.GetValue<int>(), state.Cameras[index].FrameAgeMs);
                        Check.Equal(expected[index]!["failureText"]!.GetValue<string>(), state.Cameras[index].FailureText);
                    }

                    break;
                }

                case "press":
                {
                    var payload = Node(RequestFileOf(sample))["payload"]!.AsObject();
                    var press = payload["press"]!.GetValue<string>() == "StartLive" ? WpdPress.StartLive : WpdPress.StopLive;
                    var pressId = payload["pressId"]!.GetValue<string>();
                    var reply = WpdCameraAgentProtocolCodec.DeserializePressResponse(json, requestId, press, pressId);
                    Check.True(reply.Succeeded, $"{sample.Id}: the press must be accepted.");
                    Check.Equal(press, reply.Value!.Press);
                    Check.Equal(pressId, reply.Value.PressId);
                    break;
                }

                case "frame":
                {
                    var alias = Node(RequestFileOf(sample))["payload"]!["cameraAlias"]!.GetValue<string>();
                    var reply = WpdCameraAgentProtocolCodec.DeserializeFrameResponse(json, requestId, alias);
                    Check.True(reply.Succeeded, $"{sample.Id}: the frame must be accepted.");
                    var expected = Node(sample.Response)["payload"]!.AsObject();
                    var frame = reply.Value!;
                    Check.Equal(expected["frameBytes"]!.GetValue<int>(), frame.Jpeg.Length);
                    Check.Equal(expected["frameNumber"]!.GetValue<int>(), frame.FrameNumber);
                    Check.Equal(expected["width"]!.GetValue<int>(), frame.Width);
                    Check.Equal(expected["height"]!.GetValue<int>(), frame.Height);
                    Check.True(frame.Jpeg[0] == 0xFF && frame.Jpeg[1] == 0xD8, "The frame starts with SOI.");
                    Check.True(frame.Jpeg[^2] == 0xFF && frame.Jpeg[^1] == 0xD9, "The frame ends with EOI.");
                    break;
                }

                default:
                    throw new InvalidOperationException($"{sample.Id}: unknown operation in the sample index.");
            }

            Console.WriteLine($"  wpd-case {sample.Id}: accepted");
        }

        return Task.CompletedTask;
    }

    public static Task RefusalSamplesAsync()
    {
        var cases = LoadCases(out _, out var registered);
        var refused = cases.Where(sample => !sample.Accept).ToList();
        Check.True(refused.Count >= 10, "The samples must carry the refusals.");

        foreach (var sample in refused)
        {
            var requestId = RequestIdOf(RequestFileOf(sample));
            var json = Read(sample.Response);

            // The answer the Agent gives is read as a typed refusal with the sample's code. An operation
            // this client does not have (a request it could never write) is read as any other operation
            // would be: such an answer carries a code every operation may carry.
            var refusal = sample.Operation switch
            {
                "state" => WpdCameraAgentProtocolCodec.DeserializeStateResponse(json, requestId, registered).Refusal,
                "press" => WpdCameraAgentProtocolCodec.DeserializePressResponse(
                    json,
                    requestId,
                    WpdPress.StartLive,
                    Node(RequestFileOf(sample))["payload"]!["pressId"]?.GetValue<string>() ?? new string('1', 32)).Refusal,
                "frame" => WpdCameraAgentProtocolCodec.DeserializeFrameResponse(json, requestId, "CAM-A").Refusal,
                _ => WpdCameraAgentProtocolCodec.DeserializeHelloResponse(json, requestId).Refusal,
            };
            Check.True(refusal is not null, $"{sample.Id}: the answer must be a refusal.");
            Check.Equal(sample.ResultCode, refusal!.ResultCode);
            Check.True(refusal.Detail.Length > 0, $"{sample.Id}: a refusal carries a detail.");

            // What this client does with the request itself: it either writes it exactly, or refuses to
            // write it before anything reaches the wire.
            string outcome;
            switch (sample.Id)
            {
                case "refuse-press-reuse":
                case "refuse-press-not-allowed":
                    // The client can write these two; it is the Agent that refuses them.
                    Check.True(
                        JsonNode.DeepEquals(JsonNode.Parse(Create(RequestFileOf(sample), registered)), Node(RequestFileOf(sample))),
                        $"{sample.Id}: the client's request differs from the sample request.");
                    outcome = "written as sampled; refused by the Agent";
                    break;
                case "frame-unavailable":
                    Check.True(
                        JsonNode.DeepEquals(JsonNode.Parse(Create("frame.request.json", registered)), Node("frame.request.json")),
                        "frame-unavailable: the client's request differs from the sample request.");
                    outcome = "written as sampled; refused by the Agent";
                    break;
                case "refuse-unknown-press":
                    Violates("UnknownPress", () => Create(RequestFileOf(sample), registered));
                    outcome = "client refuses to write it (UnknownPress)";
                    break;
                case "refuse-alias-case":
                case "refuse-alias-unregistered":
                    Violates("UnknownCameraAlias", () => Create(RequestFileOf(sample), registered));
                    outcome = "client refuses to write it (UnknownCameraAlias)";
                    break;
                case "refuse-unknown-operation":
                case "refuse-unknown-field":
                case "refuse-wrong-marker":
                case "refuse-too-large":
                    // The client has no way to write these: no such operation, no extra field, one marker,
                    // and no request near the limit.
                    outcome = "client cannot write it; answer read as a refusal";
                    break;
                default:
                    throw new InvalidOperationException($"{sample.Id}: no expectation for this refusal sample.");
            }

            Console.WriteLine($"  wpd-case {sample.Id}: refused ({sample.ResultCode}); {outcome}");
        }

        // The one refusal that answers with the id "rejected" (the Agent could not read the request).
        var tooLarge = refused.Single(sample => sample.Id == "refuse-too-large");
        Check.Equal("rejected", Node(tooLarge.Response)["requestId"]!.GetValue<string>());
        return Task.CompletedTask;
    }

    // ---- answers that break the agreement ---------------------------------------------------------

    public static Task BrokenAnswersAreViolationsAsync()
    {
        var helloId = RequestIdOf("hello.request.json");
        var stateId = RequestIdOf("state.request.json");
        var frameId = RequestIdOf("frame.request.json");
        var pressRequest = Node("press-start.request.json");
        var pressId = pressRequest["payload"]!["pressId"]!.GetValue<string>();
        var pressRequestId = pressRequest["requestId"]!.GetValue<string>();
        string[] registered = ["CAM-A", "CAM-B"];

        void Hello(string json) => WpdCameraAgentProtocolCodec.DeserializeHelloResponse(json, helloId);
        void State(string json) => WpdCameraAgentProtocolCodec.DeserializeStateResponse(json, stateId, registered);
        void Press(string json) =>
            WpdCameraAgentProtocolCodec.DeserializePressResponse(json, pressRequestId, WpdPress.StartLive, pressId);
        void Frame(string json) => WpdCameraAgentProtocolCodec.DeserializeFrameResponse(json, frameId, "CAM-A");

        // Envelope.
        Violates("MalformedEnvelope", () => Hello(string.Empty));
        Violates("MalformedEnvelope", () => Hello("not json"));
        Violates("MalformedEnvelope", () => Hello("[]"));
        Violates("MalformedEnvelope", () => Hello(Read("hello.response.json") + new string(' ', 1024 * 1024)));
        Violates("MalformedEnvelope", () => Hello(Read("hello.response.json").Replace("\"success\": true,", "\"success\": true,/*x*/")));
        Violates("MalformedEnvelope", () => Hello(Read("hello.response.json").Replace("\"WpdDual\",", "\"WpdDual\",,")));
        Violates("MalformedEnvelope", () => Hello(
            "{\"schemaVersion\":\"" + WpdCameraAgentProtocol.SchemaVersion + "\",\"simulation\":false,\"marker\":\"WpdDual\"," +
            "\"requestId\":\"" + helloId + "\",\"success\":false,\"resultCode\":\"AgentFailure\"," +
            "\"payload\":{\"detail\":\"x\",\"deep\":" + new string('[', 40) + new string(']', 40) + "}}"));
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => root["extra"] = true)));
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => root.Remove("success"))));
        Violates("UnexpectedField", () => Hello(Read("hello.response.json").Replace("\"success\": true,", "\"success\": true, \"success\": true,")));
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root => root["success"] = "true")));
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root => root["simulation"] = 0)));
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root => root["payload"] = new JsonArray())));
        Violates("WpdDualProtocolRequired", () => Hello(Mutate("hello.response.json", root => root["simulation"] = true)));
        Violates("WpdDualProtocolRequired", () => Hello(Mutate("hello.response.json", root => root["marker"] = "HardwareBinding")));
        Violates("WpdDualProtocolRequired", () => Hello(Mutate("hello.response.json", root => root["schemaVersion"] = "a0.camera-agent.wpd-dual.v2")));
        Violates("RequestIdMismatch", () => Hello(Mutate("hello.response.json", root => root["requestId"] = "wd-9999")));
        // "rejected" is allowed only on a refusal that says the Agent could not read the request.
        Violates("RequestIdMismatch", () => Hello(Mutate("hello.response.json", root => root["requestId"] = "rejected")));
        Violates("RequestIdMismatch", () => Press(Mutate("refuse-press-not-allowed.response.json", root => root["requestId"] = "rejected")));
        Check.True(
            WpdCameraAgentProtocolCodec.DeserializeStateResponse(Read("refuse-too-large.response.json"), stateId, registered).Refusal is
                { ResultCode: "RequestTooLarge" },
            "A 'rejected' answer to a request the Agent could not read is a refusal.");

        // Result codes.
        Violates("UnexpectedResultCode", () => Hello(Mutate("hello.response.json", root => root["resultCode"] = "AgentState")));
        Violates("UnexpectedResultCode", () => State(Mutate("state-idle.response.json", root => root["resultCode"] = "AgentHello")));
        Violates("UnexpectedResultCode", () => Press(Mutate("press-start.response.json", root => root["resultCode"] = "Accepted")));
        Violates("UnexpectedResultCode", () => Frame(Mutate("frame.response.json", root => root["resultCode"] = "BoundLiveViewFrame")));
        Violates("UnexpectedResultCode", () => Frame(Mutate("frame-unavailable.response.json", root => root["resultCode"] = "SomethingElse")));
        // A code that belongs to another operation is not a refusal this operation can carry.
        Violates("UnexpectedResultCode", () => Frame(Mutate("frame-unavailable.response.json", root => root["resultCode"] = "PressNotAllowed")));
        Violates("UnexpectedResultCode", () => Hello(Mutate("refuse-unknown-operation.response.json", root =>
        {
            root["requestId"] = helloId;
            root["resultCode"] = "LiveViewFrameUnavailable";
        })));
        Violates("UnexpectedResultCode", () => Press(Mutate("refuse-press-not-allowed.response.json", root =>
        {
            root["requestId"] = pressRequestId;
            root["resultCode"] = "UnknownCameraAlias";
        })));
        // Refusal payload: exactly one detail, a bounded text without a path or an identifier.
        Violates("UnexpectedField", () => Frame(Mutate("frame-unavailable.response.json", root => root["payload"]!.AsObject()["extra"] = 1)));
        Violates("UnexpectedField", () => Frame(Mutate("frame-unavailable.response.json", root => root["payload"] = new JsonObject())));
        Violates("InvalidFieldType", () => Frame(Mutate("frame-unavailable.response.json", root => root["payload"]!.AsObject()["detail"] = 5)));
        Violates("InvalidPayload", () => Frame(Mutate("frame-unavailable.response.json", root => root["payload"]!.AsObject()["detail"] = new string('x', 257))));
        Violates("InvalidPayload", () => Frame(Mutate("frame-unavailable.response.json", root => root["payload"]!.AsObject()["detail"] = "see C:\\work\\log")));

        // hello.
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => root["payload"]!.AsObject()["extra"] = 1)));
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => root["payload"]!.AsObject().Remove("stage"))));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => root["payload"]!.AsObject()["stage"] = 2)));
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root => root["payload"]!.AsObject()["stage"] = "1")));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => root["payload"]!.AsObject()["cameras"] = new JsonArray())));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root =>
            root["payload"]!.AsObject()["cameras"] = new JsonArray("CAM-A", "CAM-A"))));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root =>
            root["payload"]!.AsObject()["cameras"] = new JsonArray("CAM-A", "cam-b"))));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root =>
            root["payload"]!.AsObject()["cameras"] = new JsonArray(
                "CAM-A", "CAM-B", "CAM-C", "CAM-D", "CAM-E", "CAM-F", "CAM-G", "CAM-H", "CAM-I"))));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root =>
            root["payload"]!.AsObject()["presses"] = new JsonArray("StopLive", "StartLive"))));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root =>
            root["payload"]!.AsObject()["presses"] = new JsonArray("StartLive", "StopLive", "PauseLive"))));
        // A larger rig is not a violation: up to 8 cameras are accepted, so the rig is not fixed at 2.
        var eight = new JsonArray("CAM-A", "CAM-B", "CAM-C", "CAM-D", "CAM-E", "CAM-F", "CAM-G", "CAM-H");
        Check.Equal(8, WpdCameraAgentProtocolCodec.DeserializeHelloResponse(
            Mutate("hello.response.json", root => root["payload"]!.AsObject()["cameras"] = eight), helloId).Value!.Cameras.Count);

        // state.
        string StateWith(string file, Action<JsonObject> edit) => Mutate(file, edit);
        JsonObject CameraOf(JsonObject root, int index) => root["payload"]!["cameras"]!.AsArray()[index]!.AsObject();
        JsonObject PressOf(JsonObject root, int index) => root["payload"]!["presses"]!.AsArray()[index]!.AsObject();
        Violates("InvalidPayload", () => State(StateWith("state-live.response.json", root => CameraOf(root, 0)["alias"] = "CAM-B")));
        Violates("InvalidPayload", () => State(StateWith("state-live.response.json", root => root["payload"]!["cameras"]!.AsArray().RemoveAt(1))));
        Violates("InvalidPayload", () => State(StateWith("state-live.response.json", root => CameraOf(root, 0)["state"] = "paused")));
        Violates("InvalidPayload", () => State(StateWith("state-live.response.json", root => CameraOf(root, 0)["state"] = "Live")));
        Violates("InvalidPayload", () => State(StateWith("state-live.response.json", root => CameraOf(root, 0)["frameCount"] = -1)));
        Violates("InvalidFieldType", () => State(StateWith("state-live.response.json", root => CameraOf(root, 0)["frameCount"] = 1.5)));
        Violates("InvalidFieldType", () => State(StateWith("state-live.response.json", root => CameraOf(root, 0)["frameCount"] = "12")));
        Violates("InvalidPayload", () => State(StateWith("state-live.response.json", root => CameraOf(root, 0)["frameAgeMs"] = null)));
        Violates("InvalidPayload", () => State(StateWith("state-idle.response.json", root => CameraOf(root, 0)["frameAgeMs"] = 10)));
        Violates("InvalidPayload", () => State(StateWith("state-live.response.json", root => CameraOf(root, 0)["frameAgeMs"] = -5)));
        Violates("InvalidPayload", () => State(StateWith("state-live.response.json", root => CameraOf(root, 0)["failureText"] = "something failed")));
        Violates("InvalidPayload", () => State(StateWith("state-failed.response.json", root => CameraOf(root, 0)["failureText"] = string.Empty)));
        Violates("UnexpectedField", () => State(StateWith("state-live.response.json", root => CameraOf(root, 0)["extra"] = 1)));
        Violates("UnexpectedField", () => State(StateWith("state-live.response.json", root => root["payload"]!.AsObject()["extra"] = 1)));
        Violates("InvalidPayload", () => State(StateWith("state-live.response.json", root => PressOf(root, 0)["press"] = "StopLive")));
        Violates("InvalidPayload", () => State(StateWith("state-live.response.json", root => root["payload"]!["presses"]!.AsArray().RemoveAt(1))));
        Violates("InvalidPayload", () => State(StateWith("state-live.response.json", root => PressOf(root, 1)["reason"] = "not now")));
        Violates("InvalidPayload", () => State(StateWith("state-live.response.json", root => PressOf(root, 0)["reason"] = string.Empty)));
        Violates("InvalidFieldType", () => State(StateWith("state-live.response.json", root => PressOf(root, 0)["allowed"] = "false")));
        // Texts: a path, a device identifier, a serial digest, a date, a time, a control character, too long.
        foreach (var text in new[]
                 {
                     "camera at C:\\work\\camera",
                     "\\\\?\\usb#vid_0000&pid_0000#0",
                     "device usb#vid_0000 failed",
                     "digest " + new string('a', 64),
                     "digest " + new string('A', 32),
                     "failed on " + string.Join("-", "0000", "01", "02"),
                     "failed at 12:34",
                     "see /home/name/camera",
                     "Serial 12345",
                     "DESKTOP-ABC lost it",
                     "saved to D:/data/camera",
                     "id 01234567-89ab-cdef-0123-456789abcdef",
                     "since 2001\u5e74",
                     "see //host/share/file",
                     "vid_04b0 failed",
                     "line one\nline two",
                     "tab\there",
                     new string('x', 513),
                     new string('\u3042', 171),
                 })
        {
            Violates("InvalidPayload", () => State(StateWith("state-failed.response.json", root => CameraOf(root, 0)["failureText"] = text)));
            Violates("InvalidPayload", () => State(StateWith("state-live.response.json", root => PressOf(root, 0)["reason"] = text)));
        }

        // The longest accepted text is exactly 512 UTF-8 bytes.
        Check.Equal(512, Encoding.UTF8.GetByteCount(new string('x', 512)));
        Check.True(
            WpdCameraAgentProtocolCodec.DeserializeStateResponse(
                StateWith("state-failed.response.json", root => CameraOf(root, 0)["failureText"] = new string('x', 512)),
                stateId,
                registered).Succeeded,
            "A 512-byte text is accepted.");

        // press.
        Violates("InvalidPayload", () => Press(Mutate("press-start.response.json", root => root["payload"]!.AsObject()["press"] = "StopLive")));
        Violates("InvalidPayload", () => Press(Mutate("press-start.response.json", root => root["payload"]!.AsObject()["pressId"] = new string('2', 32))));
        Violates("UnexpectedField", () => Press(Mutate("press-start.response.json", root => root["payload"]!.AsObject()["extra"] = 1)));
        Violates("UnexpectedField", () => Press(Mutate("press-start.response.json", root => root["payload"]!.AsObject().Remove("pressId"))));
        Violates("InvalidFieldType", () => Press(Mutate("press-start.response.json", root => root["payload"]!.AsObject()["pressId"] = 11)));

        // frame.
        JsonObject FramePayload(JsonObject root) => root["payload"]!.AsObject();
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["cameraAlias"] = "CAM-B")));
        Violates("UnexpectedField", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["extra"] = 1)));
        Violates("UnexpectedField", () => Frame(Mutate("frame.response.json", root => FramePayload(root).Remove("width"))));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["frameNumber"] = 0)));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["width"] = 0)));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["width"] = 1025)));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["height"] = 0)));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["height"] = 1025)));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["frameBytes"] = 262145)));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["frameBytes"] = 0)));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["frameBytes"] = 646)));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["frameBytes"] = 648)));
        Violates("InvalidFieldType", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["frameBase64"] = 5)));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["frameBase64"] = string.Empty)));
        var base64 = Node("frame.response.json")["payload"]!["frameBase64"]!.GetValue<string>();
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["frameBase64"] = base64[..^2] + "!!")));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["frameBase64"] = base64[..4] + "\n" + base64[5..])));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["frameBase64"] = base64[..4] + " " + base64[5..])));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["frameBase64"] = base64[..4] + "=" + base64[5..])));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => FramePayload(root)["frameBase64"] = base64 + "AAAA")));
        // URL-safe base64 is not the agreed alphabet.
        Check.True(base64.Contains('/') || base64.Contains('+'), "The sample frame must use a standard-only base64 character.");
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root =>
            FramePayload(root)["frameBase64"] = base64.Replace('/', '_').Replace('+', '-'))));

        var jpeg = Convert.FromBase64String(base64);
        Check.Equal(647, jpeg.Length);
        void FrameWithBytes(byte[] bytes) => Frame(Mutate("frame.response.json", root =>
        {
            FramePayload(root)["frameBytes"] = bytes.Length;
            FramePayload(root)["frameBase64"] = Convert.ToBase64String(bytes);
        }));
        var noSoi = (byte[])jpeg.Clone();
        noSoi[1] = 0x00;
        Violates("InvalidPayload", () => FrameWithBytes(noSoi));
        var noEoi = (byte[])jpeg.Clone();
        noEoi[^1] = 0x00;
        Violates("InvalidPayload", () => FrameWithBytes(noEoi));
        Violates("InvalidPayload", () => FrameWithBytes([0xFF, 0xD8, 0xFF]));
        // The largest frame is accepted; one byte more is not.
        var largest = new byte[WpdCameraAgentProtocol.MaximumFrameBytes];
        largest[0] = 0xFF;
        largest[1] = 0xD8;
        largest[^2] = 0xFF;
        largest[^1] = 0xD9;
        FrameWithBytes(largest);
        Violates("InvalidPayload", () => FrameWithBytes(new byte[WpdCameraAgentProtocol.MaximumFrameBytes + 1]));

        // Requests the client refuses to write.
        Violates("InvalidRequestId", () => WpdCameraAgentProtocolCodec.CreateHelloRequest("bad id"));
        Violates("InvalidRequestId", () => WpdCameraAgentProtocolCodec.CreateStateRequest(new string('r', 129)));
        Violates("InvalidPressId", () => WpdCameraAgentProtocolCodec.CreatePressRequest("r-1", WpdPress.StartLive, new string('0', 32)));
        Violates("InvalidPressId", () => WpdCameraAgentProtocolCodec.CreatePressRequest("r-1", WpdPress.StartLive, new string('A', 32)));
        Violates("InvalidPressId", () => WpdCameraAgentProtocolCodec.CreatePressRequest("r-1", WpdPress.StartLive, new string('a', 31)));
        Violates("UnknownPress", () => WpdCameraAgentProtocolCodec.CreatePressRequest("r-1", (WpdPress)5, pressId));
        Violates("UnknownCameraAlias", () => WpdCameraAgentProtocolCodec.CreateFrameRequest("r-1", "CAM-A", []));
        Violates("UnknownCameraAlias", () => WpdCameraAgentProtocolCodec.CreateFrameRequest("r-1", "CAM-AB", ["CAM-AB"]));
        Check.True(WpdCameraAgentProtocolCodec.IsValidPressId(WpdCameraAgentProtocolCodec.NewPressId()), "A new press ID is valid.");
        Check.False(
            WpdCameraAgentProtocolCodec.NewPressId() == WpdCameraAgentProtocolCodec.NewPressId(),
            "A new press ID differs from the next.");
        return Task.CompletedTask;
    }

    // ---- client -----------------------------------------------------------------------------------

    private sealed class ScriptedTransport(Func<string, string> answer) : IHardwareCameraAgentTransport
    {
        private readonly List<string> _requests = [];

        public IReadOnlyList<string> Requests
        {
            get
            {
                lock (_requests)
                {
                    return [.. _requests];
                }
            }
        }

        public Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default)
        {
            lock (_requests)
            {
                _requests.Add(requestJson);
            }

            return Task.FromResult(answer(requestJson));
        }
    }

    private sealed class HangingTransport : IHardwareCameraAgentTransport
    {
        private int _count;

        public int Count => Volatile.Read(ref _count);

        public async Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default)
        {
            Interlocked.Increment(ref _count);
            await Task.Delay(Timeout.Infinite, cancellationToken).ConfigureAwait(false);
            return string.Empty;
        }
    }

    private sealed class FailingTransport : IHardwareCameraAgentTransport
    {
        public int Count { get; private set; }

        public Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default)
        {
            Count++;
            throw new IOException("The pipe closed before a complete frame was received.");
        }
    }

    // Answers a request the way a well-behaved Agent in the "live" state would, using the samples.
    private static string AnswerFromSamples(string requestJson)
    {
        var request = JsonNode.Parse(requestJson)!.AsObject();
        var requestId = request["requestId"]!.GetValue<string>();
        var payload = request["payload"]!.AsObject();
        switch (request["operation"]!.GetValue<string>())
        {
            case "hello":
                return Mutate("hello.response.json", root => root["requestId"] = requestId);
            case "state":
                return Mutate("state-live.response.json", root => root["requestId"] = requestId);
            case "press":
                return Mutate("press-start.response.json", root =>
                {
                    root["requestId"] = requestId;
                    root["payload"]!.AsObject()["press"] = payload["press"]!.GetValue<string>();
                    root["payload"]!.AsObject()["pressId"] = payload["pressId"]!.GetValue<string>();
                });
            case "frame":
                return Mutate("frame.response.json", root =>
                {
                    root["requestId"] = requestId;
                    root["payload"]!.AsObject()["cameraAlias"] = payload["cameraAlias"]!.GetValue<string>();
                });
            default:
                throw new InvalidOperationException("The test Agent has no such operation.");
        }
    }

    public static async Task ClientSendsOneRequestPerCallAndNeverRetriesAsync()
    {
        // hello first; the other calls need the Agent's own list of cameras.
        var transport = new ScriptedTransport(AnswerFromSamples);
        var client = new WpdCameraAgentClient(transport);
        Check.Equal(0, client.RegisteredAliases.Count);
        await Check.ThrowsAsync<InvalidOperationException>(() => client.GetStateAsync());
        await Check.ThrowsAsync<InvalidOperationException>(() => client.GetFrameAsync("CAM-A"));
        Check.Equal(0, transport.Requests.Count);

        var hello = await client.HelloAsync();
        Check.True(hello.Succeeded, "hello is answered.");
        Check.SequenceEqual(new[] { "CAM-A", "CAM-B" }, client.RegisteredAliases);
        Check.Equal(1, transport.Requests.Count);

        var state = await client.GetStateAsync();
        Check.True(state.Succeeded && state.Value!.Cameras.Count == 2, "state lists the two cameras.");
        var frameB = await client.GetFrameAsync("CAM-B");
        Check.Equal("CAM-B", frameB.Value!.CameraAlias);
        Check.Equal(3, transport.Requests.Count);

        // An alias the Agent did not list is refused before it is sent.
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => client.GetFrameAsync("CAM-C"));
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => client.GetFrameAsync("cam-a"));
        Check.Equal(3, transport.Requests.Count);
        Check.False(client.IsDistrusted, "A request the client refused to write is not the Agent's fault.");

        // A press carries a new press ID each time and is sent once.
        var first = await client.PressAsync(WpdPress.StartLive);
        var second = await client.PressAsync(WpdPress.StopLive);
        Check.True(first.Succeeded && second.Succeeded, "Both presses are accepted.");
        var pressIds = transport.Requests.Skip(3)
            .Select(request => JsonNode.Parse(request)!["payload"]!["pressId"]!.GetValue<string>())
            .ToList();
        Check.Equal(2, pressIds.Count);
        Check.False(pressIds[0] == pressIds[1], "Each press has a new press ID.");
        Check.True(pressIds.All(WpdCameraAgentProtocolCodec.IsValidPressId), "Press IDs are 32 lower-case hex digits.");
        Check.Equal(first.Value!.PressId, pressIds[0]);

        // A press ID that was used is never used again, and nothing is sent for it.
        var repeating = new ScriptedTransport(AnswerFromSamples);
        var repeatingClient = new WpdCameraAgentClient(repeating, pressIdFactory: () => new string('7', 32));
        Check.True((await repeatingClient.PressAsync(WpdPress.StartLive)).Succeeded, "The first use is accepted.");
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => repeatingClient.PressAsync(WpdPress.StartLive));
        Check.Equal(1, repeating.Requests.Count);

        // A transport failure is thrown once, not retried, and does not make the Agent distrusted.
        var failing = new FailingTransport();
        var failingClient = new WpdCameraAgentClient(failing);
        await Check.ThrowsAsync<IOException>(() => failingClient.HelloAsync());
        await Check.ThrowsAsync<IOException>(() => failingClient.PressAsync(WpdPress.StartLive));
        Check.Equal(2, failing.Count);
        Check.False(failingClient.IsDistrusted, "A pipe failure is not a broken agreement.");

        // No answer in time: one request, a timeout, no second request.
        var hanging = new HangingTransport();
        var hangingClient = new WpdCameraAgentClient(
            hanging,
            requestTimeout: TimeSpan.FromMilliseconds(100),
            pressTimeout: TimeSpan.FromMilliseconds(100));
        await Check.ThrowsAsync<TimeoutException>(() => hangingClient.HelloAsync());
        await Check.ThrowsAsync<TimeoutException>(() => hangingClient.PressAsync(WpdPress.StartLive));
        Check.Equal(2, hanging.Count);
        Check.False(hangingClient.IsDistrusted, "A silent Agent is not a broken agreement.");

        // The caller's own cancellation stays a cancellation.
        using var cancelled = new CancellationTokenSource();
        var cancellable = new WpdCameraAgentClient(new HangingTransport());
        var pending = cancellable.HelloAsync(cancelled.Token);
        cancelled.Cancel();
        await Check.ThrowsAsync<OperationCanceledException>(() => pending);

        // A refusal is an answer, not a violation.
        var refusing = new ScriptedTransport(request =>
        {
            var node = JsonNode.Parse(request)!.AsObject();
            return node["operation"]!.GetValue<string>() == "hello"
                ? AnswerFromSamples(request)
                : Mutate("frame-unavailable.response.json", root => root["requestId"] = node["requestId"]!.GetValue<string>());
        });
        var refusingClient = new WpdCameraAgentClient(refusing);
        await refusingClient.HelloAsync();
        var refused = await refusingClient.GetFrameAsync("CAM-A");
        Check.Equal("LiveViewFrameUnavailable", refused.Refusal!.ResultCode);
        Check.False(refusingClient.IsDistrusted, "A refusal does not make the Agent distrusted.");
    }

    public static async Task ClientDistrustsAnAgentThatBreaksTheAgreementAsync()
    {
        var broken = false;
        var transport = new ScriptedTransport(request =>
        {
            var answer = AnswerFromSamples(request);
            if (!broken)
            {
                return answer;
            }

            // After the switch every answer carries a field the agreement does not have.
            var node = JsonNode.Parse(answer)!.AsObject();
            node["payload"]!.AsObject()["path"] = "C:\\somewhere";
            return node.ToJsonString();
        });
        var client = new WpdCameraAgentClient(transport);
        await client.HelloAsync();
        Check.True((await client.GetFrameAsync("CAM-A")).Succeeded, "The first frame is fine.");
        Check.False(client.IsDistrusted, "Nothing is wrong yet.");

        broken = true;
        var before = transport.Requests.Count;
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => client.GetFrameAsync("CAM-A"));
        Check.True(client.IsDistrusted, "The Agent is distrusted after one broken answer.");
        Check.Equal(before + 1, transport.Requests.Count);

        // From now on: no frame and no start. A stop, a hello and a state may still be sent.
        await Check.ThrowsAsync<InvalidOperationException>(() => client.GetFrameAsync("CAM-A"));
        await Check.ThrowsAsync<InvalidOperationException>(() => client.PressAsync(WpdPress.StartLive));
        Check.Equal(before + 1, transport.Requests.Count);

        var stopSent = false;
        try
        {
            await client.PressAsync(WpdPress.StopLive);
        }
        catch (HardwareProtocolViolationException)
        {
            // The test Agent's answer to the stop is still broken. What matters is that it was sent.
            stopSent = true;
        }

        Check.True(stopSent, "A stop is sent to a distrusted Agent.");
        Check.Equal(before + 2, transport.Requests.Count);
        var stop = JsonNode.Parse(transport.Requests[^1])!["payload"]!["press"]!.GetValue<string>();
        Check.Equal("StopLive", stop);

        // An Agent that changes its list of cameras after the first hello is not trusted either.
        var changing = 0;
        var changingClient = new WpdCameraAgentClient(new ScriptedTransport(request =>
        {
            var answer = JsonNode.Parse(AnswerFromSamples(request))!.AsObject();
            if (changing++ > 0)
            {
                answer["payload"]!.AsObject()["cameras"] = new JsonArray("CAM-A");
            }

            return answer.ToJsonString();
        }));
        await changingClient.HelloAsync();
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => changingClient.HelloAsync());
        Check.True(changingClient.IsDistrusted, "A changed camera list breaks the agreement.");
    }

    // ---- over a real named pipe -------------------------------------------------------------------

    public static async Task ClientTalksOverARealNamedPipeAsync()
    {
        var pipeName = $"a0-camera-stitcher-wpd-dual-{Guid.NewGuid():N}";
        const int exchanges = 4;
        var serverTask = ServeAsync(pipeName, exchanges);

        // The server runs in this process, so the process id the identity check compares is our own.
        var transport = new NamedPipeHardwareCameraAgentTransport(
            pipeName,
            Environment.ProcessId,
            connectTimeout: TestWaits.Ceiling,
            responseTimeout: TestWaits.Ceiling);
        var client = new WpdCameraAgentClient(transport, requestTimeout: TestWaits.Ceiling, pressTimeout: TestWaits.Ceiling);

        Check.True((await client.HelloAsync()).Succeeded, "hello over the pipe.");
        var state = await client.GetStateAsync();
        Check.Equal(WpdCameraState.Live, state.Value!.Cameras[0].State);
        var press = await client.PressAsync(WpdPress.StopLive);
        Check.Equal(WpdPress.StopLive, press.Value!.Press);
        var frame = await client.GetFrameAsync("CAM-A");
        Check.Equal(647, frame.Value!.Jpeg.Length);

        var seen = await serverTask;
        Check.SequenceEqual(new[] { "hello", "state", "press", "frame" }, seen);
    }

    private static async Task<List<string>> ServeAsync(string pipeName, int exchanges)
    {
        var operations = new List<string>();
        using var timeoutSource = new CancellationTokenSource(TestWaits.Ceiling);
        for (var index = 0; index < exchanges; index++)
        {
            await using var pipe = new NamedPipeServerStream(
                pipeName,
                PipeDirection.InOut,
                maxNumberOfServerInstances: 1,
                PipeTransmissionMode.Byte,
                PipeOptions.Asynchronous);
            await pipe.WaitForConnectionAsync(timeoutSource.Token);

            var header = new byte[sizeof(int)];
            await pipe.ReadExactlyAsync(header, timeoutSource.Token);
            var request = new byte[BinaryPrimitives.ReadInt32LittleEndian(header)];
            await pipe.ReadExactlyAsync(request, timeoutSource.Token);
            var requestJson = Encoding.UTF8.GetString(request);
            operations.Add(JsonNode.Parse(requestJson)!["operation"]!.GetValue<string>());

            var response = Encoding.UTF8.GetBytes(AnswerFromSamples(requestJson));
            BinaryPrimitives.WriteInt32LittleEndian(header, response.Length);
            await pipe.WriteAsync(header, timeoutSource.Token);
            await pipe.WriteAsync(response, timeoutSource.Token);
            await pipe.FlushAsync(timeoutSource.Token);

            var acknowledgment = new byte[1];
            await pipe.ReadExactlyAsync(acknowledgment, timeoutSource.Token);
            Check.Equal((byte)0x06, acknowledgment[0]);
        }

        return operations;
    }
}
