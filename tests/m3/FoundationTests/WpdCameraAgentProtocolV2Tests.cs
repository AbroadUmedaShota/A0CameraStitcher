using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// Tests for the C# side of <c>a0.camera-agent.wpd-dual.v2</c> (Issue #351, stage 2). They read the samples under
/// <c>tests/fixtures/wpd-camera-agent-v2</c>, which the C++ codec's tests read too (the same index, the same
/// codes). A case the C# side cannot build (a request the client refuses to write) is checked from the other
/// end: the client's own refusal, and the answer the Agent gives to it. They also run the v1 codec of this
/// assembly (the real one, not changed) against the v2 samples, and the v2 codec against the v1 samples.
/// </summary>
static class WpdCameraAgentProtocolV2Tests
{
    private static readonly string FixtureDirectory =
        Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v2");

    private static readonly string V1FixtureDirectory =
        Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v1");

    private static string Read(string name) => ReadFrom(FixtureDirectory, name);

    private static string ReadFrom(string directory, string name)
    {
        var path = Path.Combine(directory, name);
        Check.True(File.Exists(path), $"The sample '{name}' was not copied next to the test binary.");
        return File.ReadAllText(path, new UTF8Encoding(false, true));
    }

    private static JsonObject Node(string name) => JsonNode.Parse(Read(name))!.AsObject();

    private static string RequestIdOf(string requestFile) => Node(requestFile)["requestId"]!.GetValue<string>();

    private static string Mutate(string name, Action<JsonObject> edit)
    {
        var root = Node(name);
        edit(root);
        return root.ToJsonString(new JsonSerializerOptions { Encoder = System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping });
    }

    private static void Violates(string errorCode, Action action, [System.Runtime.CompilerServices.CallerLineNumber] int line = 0)
    {
        try
        {
            Check.ThrowsHardwareProtocol(errorCode, action);
        }
        catch (InvalidOperationException exception)
        {
            throw new InvalidOperationException($"(test line {line}) {exception.Message}", exception);
        }
    }

    // The text with the white space outside strings taken out: the form the writers write.
    private static string Compact(string text)
    {
        var output = new StringBuilder(text.Length);
        var inString = false;
        var escaped = false;
        foreach (var character in text)
        {
            if (inString)
            {
                output.Append(character);
                if (escaped)
                {
                    escaped = false;
                }
                else if (character == '\\')
                {
                    escaped = true;
                }
                else if (character == '"')
                {
                    inString = false;
                }

                continue;
            }

            if (character is ' ' or '\n' or '\r' or '\t')
            {
                continue;
            }

            output.Append(character);
            if (character == '"')
            {
                inString = true;
            }
        }

        return output.ToString();
    }

    private sealed record SampleCase(
        string Id,
        string Operation,
        bool Accept,
        string? Request,
        string? SynthesisFrom,
        string Response,
        string ResultCode);

    private static List<SampleCase> LoadCases(out JsonElement limits, out string[] registeredAliases, out string[] movableAliases)
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var root = document.RootElement;
        Check.Equal(WpdCameraAgentProtocolV2.SchemaVersion, root.GetProperty("schemaVersion").GetString());
        Check.Equal(WpdCameraAgentProtocolV2.Marker, root.GetProperty("marker").GetString());
        limits = root.GetProperty("limits").Clone();
        registeredAliases = root.GetProperty("registeredAliases").EnumerateArray().Select(item => item.GetString()!).ToArray();
        movableAliases = root.GetProperty("movableAliases").EnumerateArray().Select(item => item.GetString()!).ToArray();
        Check.SequenceEqual(WpdCameraAgentProtocolV2.DirectionNames, root.GetProperty("directions").EnumerateArray().Select(item => item.GetString()!));
        Check.SequenceEqual(WpdCameraAgentProtocolV2.StepSizeNames, root.GetProperty("sizes").EnumerateArray().Select(item => item.GetString()!));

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

    private static WpdV2HelloResult Hello()
    {
        var reply = WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(Read("hello.response.json"), RequestIdOf("hello.request.json"));
        Check.True(reply.Succeeded, "The hello sample must be accepted.");
        return reply.Value!;
    }

    private static WpdV2Press PressOf(string name) => name switch
    {
        "StartLive" => WpdV2Press.StartLive,
        "StopLive" => WpdV2Press.StopLive,
        "StepPosition" => WpdV2Press.StepPosition,
        _ => (WpdV2Press)(-1),
    };

    // The press a request file stands for (what the client sends, and what the answer must repeat).
    private static WpdV2PressResult SentOf(string requestFile)
    {
        var payload = Node(requestFile)["payload"]!.AsObject();
        var press = PressOf(payload["press"]!.GetValue<string>());
        if (press != WpdV2Press.StepPosition)
        {
            return new WpdV2PressResult { Press = press, PressId = payload["pressId"]!.GetValue<string>() };
        }

        return new WpdV2PressResult
        {
            Press = press,
            PressId = payload["pressId"]!.GetValue<string>(),
            CameraAlias = payload["cameraAlias"]!.GetValue<string>(),
            Direction = (WpdV2StepDirection)WpdCameraAgentProtocolV2.DirectionNames.ToList().IndexOf(payload["direction"]!.GetValue<string>()),
            Size = (WpdV2StepSize)WpdCameraAgentProtocolV2.StepSizeNames.ToList().IndexOf(payload["size"]!.GetValue<string>()),
            SeenSerial = payload["seenSerial"]!.GetValue<int>(),
        };
    }

    // Writes the request this client would write for a sample request file. Throws a protocol violation
    // when the client refuses to write it.
    private static string Create(string requestFile, IReadOnlyList<string> registeredAliases)
    {
        var request = Node(requestFile);
        var requestId = request["requestId"]!.GetValue<string>();
        var payload = request["payload"]!.AsObject();
        return request["operation"]!.GetValue<string>() switch
        {
            "hello" => WpdCameraAgentProtocolV2Codec.CreateHelloRequest(requestId),
            "state" => WpdCameraAgentProtocolV2Codec.CreateStateRequest(requestId),
            "compositeFrame" => WpdCameraAgentProtocolV2Codec.CreateCompositeFrameRequest(requestId),
            "frame" => WpdCameraAgentProtocolV2Codec.CreateFrameRequest(
                requestId, payload["cameraAlias"]!.GetValue<string>(), registeredAliases),
            "press" => CreatePress(requestId, requestFile),
            _ => throw new InvalidOperationException("The client has no such operation."),
        };
    }

    private static string CreatePress(string requestId, string requestFile)
    {
        var payload = Node(requestFile)["payload"]!.AsObject();
        var pressName = payload["press"]!.GetValue<string>();
        if (pressName is "StartLive" or "StopLive")
        {
            return WpdCameraAgentProtocolV2Codec.CreatePressRequest(requestId, PressOf(pressName), payload["pressId"]!.GetValue<string>());
        }

        if (pressName != "StepPosition")
        {
            throw new InvalidOperationException("The client has no such press.");
        }

        var sent = SentOf(requestFile);
        return WpdCameraAgentProtocolV2Codec.CreateStepPositionRequest(
            requestId, sent.PressId, sent.CameraAlias!, sent.Direction!.Value, sent.Size!.Value, sent.SeenSerial!.Value, Hello());
    }

    // ---- samples ----------------------------------------------------------------------------------

    public static Task AcceptedSamplesAsync()
    {
        var cases = LoadCases(out var limits, out var registered, out var movable);

        Check.Equal(WpdCameraAgentProtocolV2.MaximumRequestBytes, limits.GetProperty("maxRequestBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV2.MaximumResponseBytes, limits.GetProperty("maxResponseBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV2.MaximumFrameBytes, limits.GetProperty("maxFrameBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV2.MaximumFrameDimension, limits.GetProperty("maxFrameWidth").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV2.MaximumFrameDimension, limits.GetProperty("maxFrameHeight").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV2.MaximumCompositeFrameBytes, limits.GetProperty("maxCompositeFrameBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV2.MaximumCompositeFrameDimension, limits.GetProperty("maxCompositeFrameWidth").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV2.MaximumCompositeFrameDimension, limits.GetProperty("maxCompositeFrameHeight").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV2.MaximumTextBytes, limits.GetProperty("maxTextBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV2.MaximumCompositeRows, limits.GetProperty("maxCompositeRows").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV2.MaximumCameraCount, limits.GetProperty("maxCameras").GetInt32());

        var accepted = cases.Where(sample => sample.Accept).ToList();
        Check.Equal(16, accepted.Count);
        Check.SequenceEqual(registered.Skip(1), movable);

        byte[]? frameJpeg = null;
        byte[]? compositeJpeg = null;
        foreach (var sample in accepted)
        {
            // The request this client writes is the sample, byte for byte (the sample without its indentation).
            Check.Equal(
                Compact(Read(RequestFileOf(sample))),
                Create(RequestFileOf(sample), registered));

            var requestId = RequestIdOf(RequestFileOf(sample));
            var json = Read(sample.Response);
            switch (sample.Operation)
            {
                case "hello":
                {
                    var reply = WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(json, requestId);
                    Check.True(reply.Succeeded, $"{sample.Id}: hello must be accepted.");
                    var hello = reply.Value!;
                    Check.Equal(WpdCameraAgentProtocolV2.Stage, hello.Stage);
                    Check.SequenceEqual(registered, hello.Cameras);
                    Check.SequenceEqual(WpdCameraAgentProtocolV2.PressNames.Required, hello.Presses);
                    Check.SequenceEqual(movable, hello.MovableCameras);
                    Check.Equal(3, hello.Sizes.Count);
                    Check.Equal(WpdV2StepSize.Fine, hello.Sizes[0].Size);
                    Check.Equal(WpdV2StepSize.Coarse, hello.Sizes[1].Size);
                    Check.Equal(WpdV2StepSize.Pixel, hello.Sizes[2].Size);
                    var expected = Node(sample.Response)["payload"]!["stepPosition"]!["sizes"]!.AsArray();
                    for (var index = 0; index < expected.Count; index++)
                    {
                        // The amounts are shown as the Agent wrote them.
                        Check.Equal(expected[index]!["text"]!.GetValue<string>(), hello.Sizes[index].Text);
                    }

                    break;
                }

                case "state":
                {
                    var reply = WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(json, requestId, registered);
                    Check.True(reply.Succeeded, $"{sample.Id}: state must be accepted.");
                    CheckState(sample.Id, reply.Value!, Node(sample.Response)["payload"]!.AsObject(), registered);
                    break;
                }

                case "press":
                {
                    var sent = SentOf(RequestFileOf(sample));
                    var reply = WpdCameraAgentProtocolV2Codec.DeserializePressResponse(json, requestId, sent);
                    Check.True(reply.Succeeded, $"{sample.Id}: the press must be accepted.");
                    Check.Equal(sent.Press, reply.Value!.Press);
                    Check.Equal(sent.PressId, reply.Value.PressId);
                    break;
                }

                case "frame":
                {
                    var alias = Node(RequestFileOf(sample))["payload"]!["cameraAlias"]!.GetValue<string>();
                    var reply = WpdCameraAgentProtocolV2Codec.DeserializeFrameResponse(json, requestId, alias, registered);
                    Check.True(reply.Succeeded, $"{sample.Id}: the frame must be accepted.");
                    var expected = Node(sample.Response)["payload"]!.AsObject();
                    var frame = reply.Value!;
                    Check.Equal(expected["frameBytes"]!.GetValue<int>(), frame.Jpeg.Length);
                    Check.Equal(expected["frameNumber"]!.GetValue<int>(), frame.FrameNumber);
                    Check.Equal(expected["width"]!.GetValue<int>(), frame.Width);
                    Check.Equal(expected["height"]!.GetValue<int>(), frame.Height);
                    frameJpeg = frame.Jpeg;
                    break;
                }

                case "compositeFrame":
                {
                    var reply = WpdCameraAgentProtocolV2Codec.DeserializeCompositeFrameResponse(json, requestId);
                    Check.True(reply.Succeeded, $"{sample.Id}: the composite frame must be accepted.");
                    var expected = Node(sample.Response)["payload"]!.AsObject();
                    var composite = reply.Value!;
                    Check.Equal(expected["frameBytes"]!.GetValue<int>(), composite.Jpeg.Length);
                    Check.Equal(expected["frameNumber"]!.GetValue<int>(), composite.FrameNumber);
                    Check.Equal(expected["placementSerial"]!.GetValue<int>(), composite.PlacementSerial);
                    Check.Equal(expected["width"]!.GetValue<int>(), composite.Width);
                    Check.Equal(expected["height"]!.GetValue<int>(), composite.Height);
                    Check.True(composite.Jpeg[0] == 0xFF && composite.Jpeg[1] == 0xD8, "The composite frame starts with SOI.");
                    Check.True(composite.Jpeg[^2] == 0xFF && composite.Jpeg[^1] == 0xD9, "The composite frame ends with EOI.");
                    compositeJpeg = composite.Jpeg;
                    break;
                }

                default:
                    throw new InvalidOperationException($"{sample.Id}: unknown operation in the sample index.");
            }

            Console.WriteLine($"  wpd-v2-case {sample.Id}: accepted");
        }

        Check.True(frameJpeg is not null && compositeJpeg is not null && frameJpeg.SequenceEqual(compositeJpeg),
            "The frame sample and the composite frame sample hold the same picture.");
        return Task.CompletedTask;
    }

    private static void CheckState(string id, WpdV2StateResult state, JsonObject expected, IReadOnlyList<string> registered)
    {
        Check.SequenceEqual(registered, state.Cameras.Select(camera => camera.Alias));
        Check.SequenceEqual(registered, state.Level.Select(entry => entry.Alias));
        Check.SequenceEqual(
            WpdCameraAgentProtocolV2.PressNames.Required,
            state.Presses.Select(press => press.Press.ToString()));

        var cameras = expected["cameras"]!.AsArray();
        for (var index = 0; index < cameras.Count; index++)
        {
            Check.Equal(cameras[index]!["state"]!.GetValue<string>(), state.Cameras[index].State.ToString().ToLowerInvariant());
            Check.Equal(cameras[index]!["frameCount"]!.GetValue<int>(), state.Cameras[index].FrameCount);
            Check.Equal(cameras[index]!["frameAgeMs"]?.GetValue<int>(), state.Cameras[index].FrameAgeMs);
            Check.Equal(cameras[index]!["failureText"]!.GetValue<string>(), state.Cameras[index].FailureText);
        }

        var presses = expected["presses"]!.AsArray();
        for (var index = 0; index < presses.Count; index++)
        {
            Check.Equal(presses[index]!["allowed"]!.GetValue<bool>(), state.Presses[index].Allowed);
            Check.Equal(presses[index]!["reason"]!.GetValue<string>(), state.Presses[index].Reason);
        }

        var composite = expected["composite"]!.AsObject();
        Check.Equal(composite["status"]!.GetValue<string>(), state.Composite.Status switch
        {
            WpdV2CompositeStatus.Unavailable => "unavailable",
            WpdV2CompositeStatus.Drawn => "drawn",
            _ => "notBuilt",
        });
        Check.True(state.Composite.Unconfirmed, $"{id}: the composite is marked unconfirmed.");
        Check.Equal(composite["frameNumber"]!.GetValue<int>(), state.Composite.FrameNumber);
        var rows = composite["rows"]!.AsArray();
        Check.Equal(rows.Count, state.Composite.Rows.Count);
        for (var index = 0; index < rows.Count; index++)
        {
            // The rows are shown in the order they came, with the words they came with.
            Check.Equal(rows[index]!["kind"]!.GetValue<string>(), state.Composite.Rows[index].Kind);
            Check.Equal(rows[index]!["text"]!.GetValue<string>(), state.Composite.Rows[index].Text);
            Check.False(
                WpdCameraAgentProtocolV2Codec.TextMentionsCameraAlias(state.Composite.Rows[index].Text),
                $"{id}: a band row does not name a camera alias.");
        }

        Check.Equal("unconfirmed", state.Composite.Rows[0].Kind);
        var kinds = state.Composite.Rows.Select(row => row.Kind).ToList();
        Check.False(kinds.Contains("seamCalibration"), $"{id}: there is no calibration seam row in stage 2.");
        Check.Equal(state.Placement.Source != WpdV2PlacementSource.None, kinds.Contains("seamStill"));
        Check.Equal(state.Composite.Status != WpdV2CompositeStatus.Unavailable, kinds.Contains("seamVideo"));

        var placement = expected["placement"]!.AsObject();
        Check.Equal(placement["source"]!.GetValue<string>(), state.Placement.Source switch
        {
            WpdV2PlacementSource.None => "none",
            WpdV2PlacementSource.FixedCondition => "fixed-condition",
            _ => "manual",
        });
        Check.Equal(placement["serial"]!.GetValue<int>(), state.Placement.Serial);
        if (state.Placement.Source == WpdV2PlacementSource.Manual)
        {
            Check.True(state.Placement.Serial >= 1, $"{id}: a hand-moved placement has a serial.");
        }

        var level = expected["level"]!.AsArray();
        for (var index = 0; index < level.Count; index++)
        {
            Check.Equal(level[index]!["text"]!.GetValue<string>(), state.Level[index].Text);
            Check.Equal(level[index]!["position"]!.GetValue<string>(), state.Level[index].Position);
            Check.False(
                string.IsNullOrEmpty(state.Level[index].Position) ||
                WpdCameraAgentProtocolV2Codec.TextMentionsCameraAlias(state.Level[index].Position),
                $"{id}: a level position is not empty and does not name a camera alias.");
            Check.False(
                state.Level[index].Text.Contains(state.Level[index].Position, StringComparison.Ordinal),
                $"{id}: the level text does not carry the position word.");
            Check.False(
                WpdCameraAgentProtocolV2Codec.TextMentionsCameraAlias(state.Level[index].Text),
                $"{id}: a level row does not name a camera alias.");
            if (state.Level[index].Mark == WpdV2LevelMark.None)
            {
                // One fixed sentence: no number, no direction, nothing that says parallel or level.
                Check.False(state.Level[index].Text.Any(char.IsAsciiDigit), $"{id}: the none level text has no number.");
                Check.True(
                    !state.Level[index].Text.Contains("平行") && !state.Level[index].Text.Contains("水平です") &&
                    !state.Level[index].Text.Contains("合って") && !state.Level[index].Text.Contains("通った") &&
                    !state.Level[index].Text.Any(character => character is '←' or '→' or '↑' or '↓'),
                    $"{id}: the none level text does not say parallel, level, passed or give a direction.");
            }
        }
        var stepExpected = expected["stepPosition"]!["cameras"]!.AsArray();
        Check.Equal(stepExpected.Count, state.StepCameras.Count);
        Check.SequenceEqual(registered.Skip(1), state.StepCameras.Select(camera => camera.Alias));
        for (var index = 0; index < stepExpected.Count; index++)
        {
            Check.Equal(stepExpected[index]!["text"]!.GetValue<string>(), state.StepCameras[index].Text);
            Check.False(
                string.IsNullOrEmpty(state.StepCameras[index].Text) ||
                WpdCameraAgentProtocolV2Codec.TextMentionsCameraAlias(state.StepCameras[index].Text),
                $"{id}: a movable camera has a position word that does not name a camera alias.");
        }
    }

    public static Task RefusalSamplesAsync()
    {
        var cases = LoadCases(out _, out var registered, out _);
        var refused = cases.Where(sample => !sample.Accept).ToList();
        Check.Equal(22, refused.Count);

        foreach (var sample in refused)
        {
            var requestId = RequestIdOf(RequestFileOf(sample));
            var json = Read(sample.Response);

            // The answer the Agent gives is read as a typed refusal with the sample's code.
            var sent = new WpdV2PressResult { Press = WpdV2Press.StartLive, PressId = new string('a', 32) };
            var refusal = sample.Operation switch
            {
                "state" => WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(json, requestId, registered).Refusal,
                "press" => WpdCameraAgentProtocolV2Codec.DeserializePressResponse(json, requestId, sent).Refusal,
                "frame" => WpdCameraAgentProtocolV2Codec.DeserializeFrameResponse(json, requestId, "CAM-A", registered).Refusal,
                "compositeFrame" => WpdCameraAgentProtocolV2Codec.DeserializeCompositeFrameResponse(json, requestId).Refusal,
                _ => WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(json, requestId).Refusal,
            };
            Check.True(refusal is not null, $"{sample.Id}: the answer must be a refusal.");
            Check.Equal(sample.ResultCode, refusal!.ResultCode);
            Check.Equal(WpdCameraAgentProtocolV2.RefusalDetails[sample.ResultCode], refusal.Detail);

            // A refusal does not repeat anything the request carried.
            if (sample.SynthesisFrom is null)
            {
                var payload = Node(RequestFileOf(sample))["payload"]!.AsObject();
                foreach (var key in new[] { "cameraAlias", "direction", "size", "seenSerial", "pressId" })
                {
                    // A number (the serial) is not looked for: it is a short run of digits that any text has.
                    if (payload[key] is { } value && value.GetValueKind() == JsonValueKind.String)
                    {
                        var needle = "\"" + value.GetValue<string>() + "\"";
                        Check.False(json.Contains(needle, StringComparison.Ordinal), $"{sample.Id}: the refusal repeats the request's {key}.");
                    }
                }
            }

            // What this client does with the request itself: it either writes it exactly, or refuses to
            // write it before anything reaches the wire.
            string outcome;
            switch (sample.Id)
            {
                case "refuse-press-reuse":
                case "refuse-step-not-allowed":
                case "frame-unavailable":
                case "composite-frame-unavailable":
                    // The client can write these; it is the Agent that refuses them.
                    Check.Equal(Compact(Read(RequestFileOf(sample))), Create(RequestFileOf(sample), registered));
                    outcome = "written as sampled; refused by the Agent";
                    break;
                case "refuse-step-alias-case":
                    Violates("UnknownCameraAlias", () => Create(RequestFileOf(sample), registered));
                    outcome = "client refuses to write it (UnknownCameraAlias)";
                    break;
                case "refuse-step-reference-camera":
                    Violates("CameraNotMovable", () => Create(RequestFileOf(sample), registered));
                    outcome = "client refuses to write it (CameraNotMovable)";
                    break;
                case "refuse-step-unknown-direction":
                case "refuse-step-direction-case":
                    // The client names a direction by its enum; a value outside the table is not written.
                    Violates("UnknownDirection", () => WpdCameraAgentProtocolV2Codec.CreateStepPositionRequest(
                        "r-1", NewId(), "CAM-B", (WpdV2StepDirection)99, WpdV2StepSize.Fine, 0, Hello()));
                    outcome = "client has no such direction (UnknownDirection)";
                    break;
                case "refuse-step-unknown-size":
                    Violates("UnknownStepSize", () => WpdCameraAgentProtocolV2Codec.CreateStepPositionRequest(
                        "r-1", NewId(), "CAM-B", WpdV2StepDirection.Left, (WpdV2StepSize)99, 0, Hello()));
                    outcome = "client has no such size (UnknownStepSize)";
                    break;
                case "refuse-unknown-operation":
                case "refuse-unknown-press":
                case "refuse-unknown-field":
                case "refuse-start-with-step-field":
                case "refuse-step-missing-field":
                case "refuse-step-missing-seen-serial":
                case "refuse-step-seen-serial-type":
                case "refuse-composite-frame-unknown-field":
                case "refuse-wrong-marker":
                case "refuse-too-large":
                case "refuse-v1-schema-hello":
                case "refuse-v1-schema-step":
                case "refuse-v1-schema-composite-frame":
                    // The client has no way to write these: no such operation or press, no extra or missing
                    // field, a whole number for the serial, one marker and one schema, and no request near the
                    // limit.
                    outcome = "client cannot write it; answer read as a refusal";
                    break;
                default:
                    throw new InvalidOperationException($"{sample.Id}: no expectation for this refusal sample.");
            }

            Console.WriteLine($"  wpd-v2-case {sample.Id}: refused ({sample.ResultCode}); {outcome}");
        }

        // The one refusal that answers with the id "rejected" (the Agent could not read the request).
        var tooLarge = refused.Single(sample => sample.Id == "refuse-too-large");
        Check.Equal("rejected", Node(tooLarge.Response)["requestId"]!.GetValue<string>());
        return Task.CompletedTask;
    }

    private static string NewId() => new string('c', 32);

    // ---- requests that the client writes ----------------------------------------------------------

    public static Task StepRequestsAreWrittenFieldForFieldAsync()
    {
        var hello = Hello();
        var id = WpdCameraAgentProtocolV2Codec.NewPressId();
        var index = 0;
        foreach (var direction in Enum.GetValues<WpdV2StepDirection>())
        {
            foreach (var size in Enum.GetValues<WpdV2StepSize>())
            {
                var seen = index++;
                var written = WpdCameraAgentProtocolV2Codec.CreateStepPositionRequest("r-1", id, "CAM-B", direction, size, seen, hello);
                var expected =
                    "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v2\",\"simulation\":false,\"marker\":\"WpdDual\"," +
                    "\"requestId\":\"r-1\",\"operation\":\"press\",\"payload\":{\"press\":\"StepPosition\",\"pressId\":\"" + id +
                    "\",\"cameraAlias\":\"CAM-B\",\"direction\":\"" + WpdCameraAgentProtocolV2.DirectionNames[(int)direction] +
                    "\",\"size\":\"" + WpdCameraAgentProtocolV2.StepSizeNames[(int)size] + "\",\"seenSerial\":" + seen + "}}";
                Check.Equal(expected, written);
            }
        }

        // seenSerial: 0 and the largest are written, a negative one is not.
        Check.True(WpdCameraAgentProtocolV2Codec.CreateStepPositionRequest("r-1", id, "CAM-B", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0, hello).Contains("\"seenSerial\":0}"),
            "seenSerial 0 is written.");
        Check.True(WpdCameraAgentProtocolV2Codec.CreateStepPositionRequest("r-1", id, "CAM-B", WpdV2StepDirection.Left, WpdV2StepSize.Fine, int.MaxValue, hello).Contains("\"seenSerial\":2147483647}"),
            "the largest seenSerial is written.");
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV2Codec.CreateStepPositionRequest("r-1", id, "CAM-B", WpdV2StepDirection.Left, WpdV2StepSize.Fine, -1, hello));

        // Only a movable camera that the Agent listed is moved.
        Violates("CameraNotMovable", () => WpdCameraAgentProtocolV2Codec.CreateStepPositionRequest("r-1", id, "CAM-A", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0, hello));
        Violates("UnknownCameraAlias", () => WpdCameraAgentProtocolV2Codec.CreateStepPositionRequest("r-1", id, "cam-b", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0, hello));
        Violates("UnknownCameraAlias", () => WpdCameraAgentProtocolV2Codec.CreateStepPositionRequest("r-1", id, "CAM-C", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0, hello));
        Violates("InvalidPressId", () => WpdCameraAgentProtocolV2Codec.CreateStepPositionRequest("r-1", new string('0', 32), "CAM-B", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0, hello));
        Violates("InvalidPressId", () => WpdCameraAgentProtocolV2Codec.CreateStepPositionRequest("r-1", id.ToUpperInvariant(), "CAM-B", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0, hello));
        Violates("InvalidRequestId", () => WpdCameraAgentProtocolV2Codec.CreateStepPositionRequest("bad id", id, "CAM-B", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0, hello));

        // A StepPosition is not written by the call for the two plain presses.
        Violates("UnexpectedField", () => WpdCameraAgentProtocolV2Codec.CreatePressRequest("r-1", WpdV2Press.StepPosition, id));
        Violates("UnknownPress", () => WpdCameraAgentProtocolV2Codec.CreatePressRequest("r-1", (WpdV2Press)(-1), id));
        Check.True(WpdCameraAgentProtocolV2Codec.CreatePressRequest("r-1", WpdV2Press.StopLive, id).Contains("\"press\":\"StopLive\",\"pressId\":\"" + id + "\"}}"),
            "StopLive is written with two fields.");
        Check.True(WpdCameraAgentProtocolV2Codec.CreateCompositeFrameRequest("r-1").EndsWith("\"operation\":\"compositeFrame\",\"payload\":{}}", StringComparison.Ordinal),
            "compositeFrame is written with an empty payload.");
        Violates("InvalidRequestId", () => WpdCameraAgentProtocolV2Codec.CreateCompositeFrameRequest(string.Empty));

        // Every request carries the v2 schema.
        foreach (var json in new[]
                 {
                     WpdCameraAgentProtocolV2Codec.CreateHelloRequest("r-1"),
                     WpdCameraAgentProtocolV2Codec.CreateStateRequest("r-1"),
                     WpdCameraAgentProtocolV2Codec.CreateCompositeFrameRequest("r-1"),
                     WpdCameraAgentProtocolV2Codec.CreateFrameRequest("r-1", "CAM-A", hello.Cameras),
                 })
        {
            Check.Equal("a0.camera-agent.wpd-dual.v2", JsonNode.Parse(json)!["schemaVersion"]!.GetValue<string>());
        }

        return Task.CompletedTask;
    }

    // ---- the two versions refuse each other -------------------------------------------------------

    public static Task V1CodecAndV2CodecRefuseEachOtherAsync()
    {
        var cases = LoadCases(out _, out var registered, out _);

        // The v1 codec of this assembly (the real one) does not read any v2 answer: the schema is not its own.
        foreach (var sample in cases)
        {
            var json = Read(sample.Response);
            var requestId = Node(sample.Response)["requestId"]!.GetValue<string>();
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolCodec.DeserializeHelloResponse(json, requestId));
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolCodec.DeserializeStateResponse(json, requestId, registered));
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolCodec.DeserializePressResponse(json, requestId, WpdPress.StartLive, new string('a', 32)));
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolCodec.DeserializeFrameResponse(json, requestId, "CAM-A"));
        }

        // The v1 codec's client cannot even word a stage 2 press: its press table has two presses.
        Check.Equal(2, Enum.GetValues<WpdPress>().Length);

        // What a stage 1 Agent says to a v2 hello is a v1 refusal. The v1 codec reads it as a typed refusal ...
        var helloId = RequestIdOf("hello.request.json");
        var v1Answer = Read("v1-codec-refuses-v2-hello.response.json");
        var v1Reading = WpdCameraAgentProtocolCodec.DeserializeHelloResponse(v1Answer, helloId);
        Check.True(v1Reading.Refusal is { ResultCode: "WpdDualProtocolRequired" }, "The v1 codec reads its own refusal.");
        // ... and the v2 codec does not take it as a v2 answer: a client that sees this stops (no fall back to v1).
        Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(v1Answer, helloId));

        // The v2 codec does not read any v1 answer either.
        using var v1Index = JsonDocument.Parse(ReadFrom(V1FixtureDirectory, "index.json"));
        var answers = 0;
        foreach (var item in v1Index.RootElement.GetProperty("cases").EnumerateArray())
        {
            var json = ReadFrom(V1FixtureDirectory, item.GetProperty("response").GetString()!);
            var requestId = JsonNode.Parse(json)!["requestId"]!.GetValue<string>();
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(json, requestId));
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(json, requestId, registered));
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV2Codec.DeserializeCompositeFrameResponse(json, requestId));
            answers++;
        }

        Check.True(answers >= 15, "The v1 samples were read.");

        // The two codecs name the same schema differently and write different requests.
        Check.True(WpdCameraAgentProtocol.SchemaVersion != WpdCameraAgentProtocolV2.SchemaVersion, "The schemas differ.");
        Check.Equal(WpdCameraAgentProtocol.Marker, WpdCameraAgentProtocolV2.Marker);
        Check.True(
            WpdCameraAgentProtocolCodec.CreateHelloRequest("r-1") != WpdCameraAgentProtocolV2Codec.CreateHelloRequest("r-1"),
            "A v1 hello is not a v2 hello.");
        return Task.CompletedTask;
    }

    // ---- text rules: the same as v1, and no alias -------------------------------------------------

    private static readonly string[] DisclosingTexts =
    [
        "camera at C:\\work\\camera",
        "\\\\?\\usb#vid_0000&pid_0000#0",
        "device usb#vid_0000 failed",
        "digest " + new string('a', 64),
        "digest " + new string('A', 32),
        "failed on 2001-02-03",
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
    ];

    private static readonly string[] AliasTexts =
    [
        "CAM-A is stopped",
        "stopped: cam-b",
        "Cam-C",
        "xCAM-D",
        "the video CAM-Z",
    ];

    public static Task TextRulesAreTheV1RulesAndNameNoAliasAsync()
    {
        var helloId = RequestIdOf("hello.request.json");
        var stateId = RequestIdOf("state.request.json");
        string[] registered = ["CAM-A", "CAM-B"];

        void State(string json) => WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(json, stateId, registered);
        void Hello(string json) => WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(json, helloId);
        JsonObject Camera(JsonObject root, int index) => root["payload"]!["cameras"]!.AsArray()[index]!.AsObject();
        JsonObject Press(JsonObject root, int index) => root["payload"]!["presses"]!.AsArray()[index]!.AsObject();
        JsonObject Row(JsonObject root, int index) => root["payload"]!["composite"]!["rows"]!.AsArray()[index]!.AsObject();
        JsonObject Level(JsonObject root, int index) => root["payload"]!["level"]!.AsArray()[index]!.AsObject();
        JsonObject Size(JsonObject root, int index) => root["payload"]!["stepPosition"]!["sizes"]!.AsArray()[index]!.AsObject();
        JsonObject Step(JsonObject root, int index) => root["payload"]!["stepPosition"]!["cameras"]!.AsArray()[index]!.AsObject();

        // Every text field refuses what v1 refuses.
        foreach (var text in DisclosingTexts)
        {
            Violates("InvalidPayload", () => State(Mutate("state-failed.response.json", root => Camera(root, 0)["failureText"] = text)));
            Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Press(root, 0)["reason"] = text)));
            Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Row(root, 1)["text"] = text)));
            Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Level(root, 0)["text"] = text)));
            Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Level(root, 0)["position"] = text)));
            Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => Size(root, 1)["text"] = text)));
            Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Step(root, 0)["text"] = text)));
            // The v1 codec refuses the same texts in its own failure text.
            Violates("InvalidPayload", () => WpdCameraAgentProtocolCodec.DeserializeStateResponse(
                MutateV1("state-failed.response.json", root => root["payload"]!["cameras"]!.AsArray()[0]!["failureText"] = text),
                stateId,
                registered));
        }

        // Texts that v1 takes are taken by v2 (failure text) and the same texts are taken in the other fields.
        foreach (var text in new[] { "stopped", "version 1.2.3", "frame 12 of 30", "ライブが止まりました", "12:3", "2001", new string('x', 512) })
        {
            WpdCameraAgentProtocolCodec.DeserializeStateResponse(
                MutateV1("state-failed.response.json", root => root["payload"]!["cameras"]!.AsArray()[0]!["failureText"] = text),
                stateId,
                registered);
            State(Mutate("state-failed.response.json", root => Camera(root, 0)["failureText"] = text));
            State(Mutate("state-live.response.json", root => Row(root, 1)["text"] = text));
            State(Mutate("state-live.response.json", root => Level(root, 0)["text"] = text));
            State(Mutate("state-live.response.json", root => Level(root, 0)["position"] = text));
            State(Mutate("state-live.response.json", root => Press(root, 0)["reason"] = text));
        }

        // The sentences of the composite display, the levels, the amounts, the reasons and the position words
        // do not name a camera alias, in any case.
        foreach (var text in AliasTexts)
        {
            Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Row(root, 1)["text"] = text)));
            Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Level(root, 0)["text"] = text)));
            Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Level(root, 0)["position"] = text)));
            Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Press(root, 0)["reason"] = text)));
            Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => Size(root, 0)["text"] = text)));
            Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Step(root, 0)["text"] = text)));
        }

        // The failure text of a camera is shown with the camera's own tab; it may name the alias.
        Check.True(
            WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(
                Mutate("state-failed.response.json", root => Camera(root, 0)["failureText"] = "CAM-A could not be read"),
                stateId,
                registered).Succeeded,
            "A failure text may name the camera it belongs to.");
        Check.True(WpdCameraAgentProtocolV2Codec.TextMentionsCameraAlias("xCAM-D") &&
                   WpdCameraAgentProtocolV2Codec.TextMentionsCameraAlias("cam-b") &&
                   !WpdCameraAgentProtocolV2Codec.TextMentionsCameraAlias("CAM") &&
                   !WpdCameraAgentProtocolV2Codec.TextMentionsCameraAlias("CAM-1") &&
                   !WpdCameraAgentProtocolV2Codec.TextMentionsCameraAlias("camera A"),
            "The alias form is CAM- and a letter, in any case.");

        // The longest text is 512 bytes.
        State(Mutate("state-live.response.json", root => Row(root, 1)["text"] = new string('x', 512)));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Row(root, 1)["text"] = new string('x', 513))));
        return Task.CompletedTask;
    }

    private static string MutateV1(string name, Action<JsonObject> edit)
    {
        var root = JsonNode.Parse(ReadFrom(V1FixtureDirectory, name))!.AsObject();
        edit(root);
        return root.ToJsonString(new JsonSerializerOptions { Encoder = System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping });
    }

    // ---- answers that break the agreement ---------------------------------------------------------

    public static Task BrokenAnswersAreViolationsAsync()
    {
        var helloId = RequestIdOf("hello.request.json");
        var stateId = RequestIdOf("state.request.json");
        var frameId = RequestIdOf("frame.request.json");
        var compositeId = RequestIdOf("composite-frame.request.json");
        var stepSent = SentOf("press-step.request.json");
        var stepId = RequestIdOf("press-step.request.json");
        var startSent = SentOf("press-start.request.json");
        var startId = RequestIdOf("press-start.request.json");
        string[] registered = ["CAM-A", "CAM-B"];

        void Hello(string json) => WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(json, helloId);
        void State(string json) => WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(json, stateId, registered);
        void Step(string json) => WpdCameraAgentProtocolV2Codec.DeserializePressResponse(json, stepId, stepSent);
        void Start(string json) => WpdCameraAgentProtocolV2Codec.DeserializePressResponse(json, startId, startSent);
        void Frame(string json) => WpdCameraAgentProtocolV2Codec.DeserializeFrameResponse(json, frameId, "CAM-A", registered);
        void Composite(string json) => WpdCameraAgentProtocolV2Codec.DeserializeCompositeFrameResponse(json, compositeId);
        JsonObject Payload(JsonObject root) => root["payload"]!.AsObject();
        JsonObject CompositeOf(JsonObject root) => root["payload"]!["composite"]!.AsObject();
        JsonObject Row(JsonObject root, int index) => root["payload"]!["composite"]!["rows"]!.AsArray()[index]!.AsObject();
        JsonObject Level(JsonObject root, int index) => root["payload"]!["level"]!.AsArray()[index]!.AsObject();
        JsonObject CameraOf(JsonObject root, int index) => root["payload"]!["cameras"]!.AsArray()[index]!.AsObject();
        JsonObject PressOf(JsonObject root, int index) => root["payload"]!["presses"]!.AsArray()[index]!.AsObject();

        // Envelope.
        Violates("MalformedEnvelope", () => Hello(string.Empty));
        Violates("MalformedEnvelope", () => Hello("[]"));
        Violates("MalformedEnvelope", () => Hello(Read("hello.response.json") + new string(' ', 1024 * 1024)));
        Violates("MalformedEnvelope", () => Hello(Read("hello.response.json").Replace("\"success\": true,", "\"success\": true,/*x*/")));
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => root["extra"] = true)));
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => root.Remove("success"))));
        Violates("UnexpectedField", () => Hello(Read("hello.response.json").Replace("\"success\": true,", "\"success\": true, \"success\": true,")));
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root => root["success"] = "true")));
        Violates("WpdDualProtocolRequired", () => Hello(Mutate("hello.response.json", root => root["simulation"] = true)));
        Violates("WpdDualProtocolRequired", () => Hello(Mutate("hello.response.json", root => root["marker"] = "HardwareBinding")));
        Violates("WpdDualProtocolRequired", () => Hello(Mutate("hello.response.json", root => root["schemaVersion"] = "a0.camera-agent.wpd-dual.v1")));
        Violates("WpdDualProtocolRequired", () => Hello(Mutate("hello.response.json", root => root["schemaVersion"] = "a0.camera-agent.wpd-dual.v3")));
        Violates("RequestIdMismatch", () => Hello(Mutate("hello.response.json", root => root["requestId"] = "wd-9999")));
        // "rejected" is allowed only on a refusal that says the Agent could not read the request.
        Violates("RequestIdMismatch", () => Hello(Mutate("hello.response.json", root => root["requestId"] = "rejected")));
        Check.True(
            WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(Read("refuse-too-large.response.json"), stateId, registered).Refusal is
                { ResultCode: "RequestTooLarge" },
            "A 'rejected' answer to a request the Agent could not read is a refusal.");

        // Result codes.
        Violates("UnexpectedResultCode", () => Hello(Mutate("hello.response.json", root => root["resultCode"] = "AgentState")));
        Violates("UnexpectedResultCode", () => State(Mutate("state-idle.response.json", root => root["resultCode"] = "AgentHello")));
        Violates("UnexpectedResultCode", () => Frame(Mutate("frame.response.json", root => root["resultCode"] = "CompositeFrame")));
        Violates("UnexpectedResultCode", () => Composite(Mutate("composite-frame.response.json", root => root["resultCode"] = "LiveFrame")));
        // A code that belongs to another operation is not a refusal this operation can carry.
        Violates("UnexpectedResultCode", () => Frame(Mutate("frame-unavailable.response.json", root => root["resultCode"] = "CompositeFrameUnavailable")));
        Violates("UnexpectedResultCode", () => Composite(Mutate("composite-frame-unavailable.response.json", root => root["resultCode"] = "LiveViewFrameUnavailable")));
        Violates("UnexpectedResultCode", () => Hello(Mutate("refuse-unknown-operation.response.json", root =>
        {
            root["requestId"] = helloId;
            root["resultCode"] = "CameraNotMovable";
        })));
        Violates("UnexpectedResultCode", () => Start(Mutate("refuse-step-not-allowed.response.json", root =>
        {
            root["requestId"] = startId;
            root["resultCode"] = "CompositeFrameUnavailable";
        })));

        // Refusal payload: exactly one detail, and it is the fixed sentence of the code.
        Violates("UnexpectedField", () => Composite(Mutate("composite-frame-unavailable.response.json", root => Payload(root)["reason"] = "NotLive")));
        Violates("UnexpectedField", () => Composite(Mutate("composite-frame-unavailable.response.json", root => root["payload"] = new JsonObject())));
        Violates("InvalidFieldType", () => Composite(Mutate("composite-frame-unavailable.response.json", root => Payload(root)["detail"] = 5)));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame-unavailable.response.json", root => Payload(root)["detail"] = string.Empty)));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame-unavailable.response.json", root => Payload(root)["detail"] = new string('x', 257))));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame-unavailable.response.json", root => Payload(root)["detail"] = "see C:\\work\\log")));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame-unavailable.response.json", root => Payload(root)["detail"] = "no composite frame is available (not live)")));
        Violates("InvalidPayload", () => Step(Mutate("refuse-step-unknown-direction.response.json", root =>
        {
            root["requestId"] = stepId;
            Payload(root)["detail"] = "the direction forward is not in the direction table";
        })));
        Violates("InvalidPayload", () => Step(Mutate("refuse-step-alias-case.response.json", root =>
        {
            root["requestId"] = stepId;
            Payload(root)["detail"] = "the camera alias cam-b is not a registered alias";
        })));
        Violates("InvalidPayload", () => Step(Mutate("refuse-step-seen-serial-type.response.json", root =>
        {
            root["requestId"] = stepId;
            Payload(root)["detail"] = "a field has a type that is not allowed: 2";
        })));
        // A sentence of another code (even a v1 sentence of another code) is not the fixed sentence.
        Violates("InvalidPayload", () => Step(Mutate("refuse-step-unknown-size.response.json", root =>
        {
            root["requestId"] = stepId;
            Payload(root)["detail"] = "the direction is not in the direction table";
        })));
        // The v1 sentence of the protocol identity check names v1.
        Violates("InvalidPayload", () => Hello(Mutate("refuse-wrong-marker.response.json", root =>
        {
            root["requestId"] = helloId;
            Payload(root)["detail"] = "the request is not the WPD dual v1 protocol for this host";
        })));

        // hello.
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => Payload(root)["extra"] = 1)));
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => Payload(root).Remove("stage"))));
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => Payload(root).Remove("stepPosition"))));
        // A v2 envelope that says another stage is not an Agent of this agreement: the same code as another schema.
        Violates("WpdDualProtocolRequired", () => Hello(Mutate("hello.response.json", root => Payload(root)["stage"] = 1)));
        Violates("WpdDualProtocolRequired", () => Hello(Mutate("hello.response.json", root => Payload(root)["stage"] = 3)));
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root => Payload(root)["stage"] = JsonNode.Parse("3.0"))));
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root => Payload(root)["stage"] = "2")));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => Payload(root)["cameras"] = new JsonArray())));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => Payload(root)["cameras"] = new JsonArray("CAM-A", "CAM-A"))));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => Payload(root)["cameras"] = new JsonArray("CAM-A", "cam-b"))));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => Payload(root)["presses"] = new JsonArray("StartLive", "StopLive"))));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => Payload(root)["presses"] = new JsonArray("StepPosition", "StartLive", "StopLive"))));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => Payload(root)["presses"] = new JsonArray("StartLive", "StopLive", "StepPosition", "PauseLive"))));
        JsonObject StepPosition(JsonObject root) => root["payload"]!["stepPosition"]!.AsObject();
        JsonObject Movable(string alias, string text) => new() { ["alias"] = alias, ["text"] = text };
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => StepPosition(root)["extra"] = 1)));
        // hello carries the aliases of the movable cameras only; the words for them are in state.
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root =>
            StepPosition(root)["cameras"] = new JsonArray(Movable("CAM-B", "right side")))));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root =>
            StepPosition(root)["cameras"] = new JsonArray("CAM-A", "CAM-B"))));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root =>
            StepPosition(root)["cameras"] = new JsonArray("CAM-A"))));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => StepPosition(root)["cameras"] = new JsonArray())));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => StepPosition(root)["cameras"]!.AsArray()[0] = "cam-b")));
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root => StepPosition(root)["cameras"]!.AsArray()[0] = 1)));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root =>
            StepPosition(root)["directions"] = new JsonArray("right", "left", "up", "down", "rotateCcw", "rotateCw"))));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root =>
            StepPosition(root)["directions"] = new JsonArray("left", "right", "up", "down", "rotateCcw"))));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root =>
            StepPosition(root)["directions"] = new JsonArray("Left", "right", "up", "down", "rotateCcw", "rotateCw"))));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => StepPosition(root)["sizes"]!.AsArray()[0]!["size"] = "medium")));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => StepPosition(root)["sizes"]!.AsArray()[0]!["size"] = "coarse")));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => StepPosition(root)["sizes"]!.AsArray()[0]!["text"] = string.Empty)));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => StepPosition(root)["sizes"]!.AsArray().RemoveAt(1))));
        // The table of an Agent without the smallest size is another table.
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => StepPosition(root)["sizes"]!.AsArray().RemoveAt(2))));
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => StepPosition(root)["sizes"]!.AsArray()[0]!.AsObject()["extra"] = 1)));
        // A larger rig is not a violation: up to 8 cameras are accepted, so the rig is not fixed at 2.
        var eight = new[] { "CAM-A", "CAM-B", "CAM-C", "CAM-D", "CAM-E", "CAM-F", "CAM-G", "CAM-H" };
        var eightHello = WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(
            Mutate("hello.response.json", root =>
            {
                Payload(root)["cameras"] = new JsonArray(eight.Select(alias => (JsonNode?)alias).ToArray());
                StepPosition(root)["cameras"] = new JsonArray(eight.Skip(1).Select(alias => (JsonNode?)alias).ToArray());
            }),
            helloId);
        Check.Equal(8, eightHello.Value!.Cameras.Count);
        Check.Equal(7, eightHello.Value.MovableCameras.Count);
        // A one camera rig has nothing to move; that is not a violation either.
        var oneHello = WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(
            Mutate("hello.response.json", root =>
            {
                Payload(root)["cameras"] = new JsonArray("CAM-A");
                StepPosition(root)["cameras"] = new JsonArray();
            }),
            helloId);
        Check.Equal(0, oneHello.Value!.MovableCameras.Count);

        // state: fields.
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => Payload(root)["extra"] = 1)));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => Payload(root).Remove("composite"))));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => Payload(root).Remove("placement"))));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => Payload(root).Remove("level"))));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => CompositeOf(root)["extra"] = 1)));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => CompositeOf(root).Remove("rows"))));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => root["payload"]!["placement"]!.AsObject()["extra"] = 1)));
        // The table of moves of the earlier draft is not a field of v2.
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => root["payload"]!["placement"]!.AsObject()["moves"] = new JsonArray())));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => root["payload"]!["placement"]!.AsObject().Remove("serial"))));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => Row(root, 0)["extra"] = 1)));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => Row(root, 0).Remove("kind"))));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => Level(root, 0)["extra"] = 1)));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => Level(root, 0).Remove("mark"))));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => Level(root, 0).Remove("position"))));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => CameraOf(root, 0)["extra"] = 1)));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => PressOf(root, 0)["extra"] = 1)));

        // state: values.
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => CompositeOf(root)["status"] = "condition")));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => CompositeOf(root)["status"] = "Drawn")));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => CompositeOf(root)["unconfirmed"] = false)));
        Violates("InvalidFieldType", () => State(Mutate("state-live.response.json", root => CompositeOf(root)["unconfirmed"] = "true")));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => CompositeOf(root)["frameNumber"] = 0)));
        Violates("InvalidFieldType", () => State(Mutate("state-live.response.json", root => CompositeOf(root)["frameNumber"] = "7")));
        Violates("InvalidFieldType", () => State(Mutate("state-live.response.json", root => CompositeOf(root)["frameNumber"] = 2147483648L)));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => CompositeOf(root)["frameNumber"] = -1)));
        Violates("InvalidPayload", () => State(Mutate("state-initial.response.json", root => CompositeOf(root)["frameNumber"] = 1)));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => CompositeOf(root)["rows"] = new JsonArray())));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Row(root, 0)["kind"] = "position")));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Row(root, 1)["kind"] = "unconfirmed")));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Row(root, 1)["kind"] = "seam2")));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Row(root, 1)["kind"] = string.Empty)));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Row(root, 1)["kind"] = new string('a', 33))));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Row(root, 1)["text"] = string.Empty)));
        Violates("InvalidFieldType", () => State(Mutate("state-live.response.json", root => Row(root, 1)["text"] = 1)));
        Violates("InvalidFieldType", () => State(Mutate("state-live.response.json", root => Level(root, 0)["position"] = 1)));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root =>
        {
            var rows = CompositeOf(root)["rows"]!.AsArray();
            for (var index = 0; index < 14; index++)
            {
                rows.Add(new JsonObject { ["kind"] = "extra" + new string((char)('a' + index), 1), ["text"] = "text" });
            }
        })));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => root["payload"]!["placement"]!["source"] = "hand")));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => root["payload"]!["placement"]!["source"] = "condition")));
        Violates("InvalidFieldType", () => State(Mutate("state-live.response.json", root => root["payload"]!["placement"]!["serial"] = 2147483648L)));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => root["payload"]!["placement"]!["serial"] = -1)));
        Violates("InvalidFieldType", () => State(Mutate("state-live.response.json", root => root["payload"]!["placement"]!["serial"] = "0")));
        Violates("InvalidPayload", () => State(Mutate("state-initial.response.json", root => root["payload"]!["placement"]!["serial"] = 1)));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Level(root, 0)["mark"] = "bodyVerified")));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Level(root, 0)["mark"] = "None")));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Level(root, 0)["alias"] = "CAM-B")));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => root["payload"]!["level"] = new JsonArray())));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Level(root, 0)["text"] = string.Empty)));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => Level(root, 0)["position"] = string.Empty)));
        JsonObject StepWord(JsonObject root, int index) => root["payload"]!["stepPosition"]!["cameras"]!.AsArray()[index]!.AsObject();
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => StepWord(root, 0)["text"] = string.Empty)));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => StepWord(root, 0)["text"] = "CAM-B")));
        Violates("InvalidFieldType", () => State(Mutate("state-live.response.json", root => StepWord(root, 0)["text"] = 1)));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => StepWord(root, 0)["alias"] = "cam-b")));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => StepWord(root, 0)["alias"] = "CAM-A")));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => root["payload"]!["stepPosition"]!["cameras"] = new JsonArray())));
        Violates("InvalidFieldType", () => State(Mutate("state-live.response.json", root => root["payload"]!["stepPosition"]!["cameras"] = new JsonArray("CAM-B"))));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => StepWord(root, 0)["extra"] = 1)));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => StepWord(root, 0).Remove("text"))));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => root["payload"]!["stepPosition"]!.AsObject()["extra"] = 1)));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => root["payload"]!["stepPosition"]!.AsObject().Remove("cameras"))));
        Violates("UnexpectedField", () => State(Mutate("state-live.response.json", root => Payload(root).Remove("stepPosition"))));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => PressOf(root, 2)["press"] = "StopLive")));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => PressOf(root, 2)["reason"] = "not now")));
        Violates("InvalidPayload", () => State(Mutate("state-idle.response.json", root => PressOf(root, 1)["reason"] = string.Empty)));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => root["payload"]!["presses"]!.AsArray().RemoveAt(2))));
        Violates("InvalidFieldType", () => State(Mutate("state-live.response.json", root => PressOf(root, 0)["allowed"] = "false")));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => CameraOf(root, 0)["alias"] = "CAM-B")));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => CameraOf(root, 0)["state"] = "Live")));
        Violates("InvalidPayload", () => State(Mutate("state-live.response.json", root => CameraOf(root, 0)["frameAgeMs"] = null)));
        Violates("InvalidPayload", () => State(Mutate("state-failed.response.json", root => CameraOf(root, 0)["failureText"] = string.Empty)));

        // press.
        Violates("InvalidPayload", () => Step(Mutate("press-step.response.json", root => Payload(root)["press"] = "StartLive")));
        Violates("InvalidPayload", () => Step(Mutate("press-step.response.json", root => Payload(root)["pressId"] = new string('b', 32))));
        Violates("InvalidPayload", () => Step(Mutate("press-step.response.json", root => Payload(root)["cameraAlias"] = "CAM-A")));
        Violates("InvalidPayload", () => Step(Mutate("press-step.response.json", root => Payload(root)["direction"] = "forward")));
        Violates("InvalidPayload", () => Step(Mutate("press-step.response.json", root => Payload(root)["direction"] = "up")));
        Violates("InvalidPayload", () => Step(Mutate("press-step.response.json", root => Payload(root)["size"] = "coarse")));
        Violates("InvalidPayload", () => Step(Mutate("press-step.response.json", root => Payload(root)["seenSerial"] = 1)));
        Violates("InvalidFieldType", () => Step(Mutate("press-step.response.json", root => Payload(root)["seenSerial"] = "0")));
        Violates("InvalidFieldType", () => Step(Mutate("press-step.response.json", root => Payload(root)["seenSerial"] = 2147483648L)));
        Violates("UnexpectedField", () => Step(Mutate("press-step.response.json", root => Payload(root).Remove("seenSerial"))));
        Violates("UnexpectedField", () => Step(Mutate("press-step.response.json", root => Payload(root)["extra"] = 1)));
        Violates("UnexpectedField", () => Start(Mutate("press-start.response.json", root => Payload(root)["direction"] = "left")));
        Violates("UnexpectedField", () => Start(Mutate("press-start.response.json", root => Payload(root).Remove("pressId"))));
        Violates("InvalidFieldType", () => Start(Mutate("press-start.response.json", root => Payload(root)["pressId"] = 11)));
        Violates("InvalidPayload", () => Start(Mutate("press-start.response.json", root => Payload(root)["press"] = "StopLive")));

        // frame (the same rules as v1).
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => Payload(root)["cameraAlias"] = "CAM-B")));
        Violates("UnexpectedField", () => Frame(Mutate("frame.response.json", root => Payload(root)["extra"] = 1)));
        Violates("UnexpectedField", () => Frame(Mutate("frame.response.json", root => Payload(root)["placementSerial"] = 1)));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => Payload(root)["frameNumber"] = 0)));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => Payload(root)["width"] = 1025)));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => Payload(root)["frameBytes"] = 262145)));

        // compositeFrame.
        Violates("UnexpectedField", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["extra"] = 1)));
        Violates("UnexpectedField", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["cameraAlias"] = "CAM-A")));
        Violates("UnexpectedField", () => Composite(Mutate("composite-frame.response.json", root => Payload(root).Remove("placementSerial"))));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["frameNumber"] = 0)));
        Violates("InvalidFieldType", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["placementSerial"] = 2147483648L)));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["placementSerial"] = -1)));
        Violates("InvalidFieldType", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["placementSerial"] = "2")));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["width"] = 0)));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["width"] = 1025)));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["height"] = 1025)));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["frameBytes"] = 0)));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["frameBytes"] = 262145)));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["frameBytes"] = 645)));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["frameBytes"] = 643)));
        Violates("InvalidFieldType", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["frameBase64"] = 5)));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["frameBase64"] = string.Empty)));
        var base64 = Node("composite-frame.response.json")["payload"]!["frameBase64"]!.GetValue<string>();
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["frameBase64"] = base64[..^2] + "!!")));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["frameBase64"] = base64[..4] + "\n" + base64[5..])));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame.response.json", root => Payload(root)["frameBase64"] = base64 + "AAAA")));
        Check.True(base64.Contains('/') || base64.Contains('+'), "The sample picture must use a standard-only base64 character.");
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame.response.json", root =>
            Payload(root)["frameBase64"] = base64.Replace('/', '_').Replace('+', '-'))));

        var jpeg = Convert.FromBase64String(base64);
        Check.Equal(644, jpeg.Length);
        void CompositeWithBytes(byte[] bytes) => Composite(Mutate("composite-frame.response.json", root =>
        {
            Payload(root)["frameBytes"] = bytes.Length;
            Payload(root)["frameBase64"] = Convert.ToBase64String(bytes);
        }));
        foreach (var position in new[] { 0, 1, jpeg.Length - 2, jpeg.Length - 1 })
        {
            var broken = (byte[])jpeg.Clone();
            broken[position] ^= 0x01;
            Violates("InvalidPayload", () => CompositeWithBytes(broken));
        }

        CompositeWithBytes(jpeg);

        // A composite frame of exactly 256 KiB is read; one byte more is not.
        byte[] Sized(int size)
        {
            var bytes = new byte[size];
            bytes[0] = 0xFF;
            bytes[1] = 0xD8;
            bytes[^2] = 0xFF;
            bytes[^1] = 0xD9;
            return bytes;
        }

        CompositeWithBytes(Sized(WpdCameraAgentProtocolV2.MaximumCompositeFrameBytes));
        Violates("InvalidPayload", () => CompositeWithBytes(Sized(WpdCameraAgentProtocolV2.MaximumCompositeFrameBytes + 1)));
        return Task.CompletedTask;
    }

    // ---- the v2 codec is not used by anything that runs yet ---------------------------------------

    // The one fixed sentence of each of the 21 refusal codes. Seven of the codes have no refusal sample, so this
    // list is what keeps this table and the C++ table the same text. The C++ tests read the same file.
    public static Task RefusalDetailTableAsync()
    {
        using var index = JsonDocument.Parse(Read("index.json"));
        var fileName = index.RootElement.GetProperty("refusalDetails").GetString()!;
        using var list = JsonDocument.Parse(Read(fileName));
        var rows = list.RootElement.GetProperty("refusals").EnumerateArray()
            .Select(row => (Code: row.GetProperty("code").GetString()!, Detail: row.GetProperty("detail").GetString()!))
            .ToList();

        Check.Equal(21, rows.Count);
        Check.Equal(21, WpdCameraAgentProtocolV2.RefusalDetails.Count);
        Check.Equal(21, rows.Select(row => row.Code).Distinct(StringComparer.Ordinal).Count());
        foreach (var (code, detail) in rows)
        {
            Check.True(
                WpdCameraAgentProtocolV2.RefusalDetails.TryGetValue(code, out var own),
                $"{code}: the table has no sentence for this code.");
            Check.Equal(detail, own!);
        }

        // Every code constant of the codec is in the list, so a code cannot be added without its sentence.
        var constants = typeof(WpdCameraAgentProtocolV2.RefusalCodes)
            .GetFields(System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.Static)
            .Where(field => field.IsLiteral && field.FieldType == typeof(string))
            .Select(field => (string)field.GetRawConstantValue()!)
            .OrderBy(code => code, StringComparer.Ordinal)
            .ToList();
        Check.SequenceEqual(constants, rows.Select(row => row.Code).OrderBy(code => code, StringComparer.Ordinal));

        // Every refusal answer of the samples carries the sentence of its code.
        foreach (var sample in LoadCases(out _, out _, out _).Where(sample => !sample.Accept))
        {
            var detail = Node(sample.Response)["payload"]!["detail"]!.GetValue<string>();
            Check.Equal(rows.Single(row => row.Code == sample.ResultCode).Detail, detail);
        }

        return Task.CompletedTask;
    }

    // A state is read against the list the Agent gave in hello. A list that is empty, too long, repeated or not
    // made of camera aliases is refused before the answer is read, so that a state with no cameras and no level
    // rows is never accepted.
    public static Task StateReaderRefusesAMalformedAliasListAsync()
    {
        var json = Read("state-live.response.json");
        var requestId = RequestIdOf("state.request.json");
        string[] registered = ["CAM-A", "CAM-B"];
        Check.True(WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(json, requestId, registered).Succeeded, "The sample is accepted with the right list.");

        string[][] bad =
        [
            Array.Empty<string>(),
            ["CAM-A", "CAM-A"],
            ["CAM-A", "cam-b"],
            ["CAM-A", ""],
            ["CAM-A", "CAM-B", "CAM-C", "CAM-D", "CAM-E", "CAM-F", "CAM-G", "CAM-H", "CAM-I"],
        ];
        foreach (var list in bad)
        {
            Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(json, requestId, list));
        }

        // A state that lists no camera and no level row is not accepted against an empty list.
        var empty = Mutate("state-live.response.json", root =>
        {
            root["payload"]!["cameras"] = new JsonArray();
            root["payload"]!["level"] = new JsonArray();
        });
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(empty, requestId, []));
        Check.Throws<ArgumentNullException>(() => WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(json, requestId, null!));
        return Task.CompletedTask;
    }

    // The stage 2 client, the stage 2 parts of the Agent's life and the joined video stage are what the product's WPD route
    // speaks: the public constructor of the window makes the stage and its Agent life, once each, and nothing else under src
    // does. This test is what holds that, by the names of the stage 2 types and by the one place that makes them. Every source file under src, whatever its kind (the operator app, the review tool, the
    // projects, the project files), may not name a stage 2 type, except the three files that define them and the two
    // files that are held by a check of their own: the one that maps what the codec reads to the screen's display
    // types (LiveCompositeStatusFromWpdV2.cs) and the one that gives the Agent's life the stage 2 agreement to speak
    // (WpdCameraAgentLifecycleV2.cs). The v1 client is among the files that are scanned, so it cannot name one
    // either, and neither can the process host that the two versions of the Agent's life share.
    //
    // The mapping file may name the nine stage 2 types of what the codec reads (the hello, the state, the picture
    // answer, the press names and the five enums) and no other one, so it can name neither the client, nor the
    // lifetime, nor the codec's static classes. The Agent's life may name the client and its interface, the lifetime
    // and its hello result, its own two classes, and the types the client's members are written in (the hello, the
    // state, the press and the picture answers, the press names, the direction and the size of a hand step), and
    // the codec's static class (only for the check of a hand step, which it makes before it counts the step as a
    // press), and no other one.
    //
    // The joined video stage (WpdCompositeStageViewModel.cs) is held the same way, by a check of its own: it may name the
    // client's interface, the stage 2 lifecycle it is given, the state, the press and the picture types it reads, and the
    // protocol class for its refusal codes (RefusalCodes) alone, and no other one, so it names neither the codec, nor the
    // lifetime, nor the concrete client; and it never says "hello" to the client (the first hello is the lifecycle's). The
    // screen reaches the stage 2 Agent only through that file.
    //
    // Only the isolated test constructor and the private constructor still receive the joined video stage.
    // A change that names a stage 2 type in a file other than these six (the connecting change, or another part of
    // the code that maps the stage 2 types to the screen's display types) removes the names it uses from the list
    // below, in the same commit, and adds a check of its own for the files that may name them, as the two files
    // above have. A file that is held this way is left out of the scan of the list, so the check of its own is the
    // only thing that holds it, and the other files stay held by the whole list.
    public static Task V2CodecIsNotReferencedByTheAppAsync()
    {
        var root = FindRepositoryRoot();
        var source = Path.Combine(root, "src");
        Check.True(Directory.Exists(source), "The source folder was not found next to the repository root.");

        string[] definingFiles =
        [
            Path.Combine(source, "m3", "Foundation", "Hardware", "WpdCameraAgentProtocolV2.cs"),
            Path.Combine(source, "m3", "Foundation", "Hardware", "WpdCameraAgentClientV2.cs"),
            Path.Combine(source, "m3", "Foundation", "Hardware", "WpdCameraAgentLifetimeV2.cs"),
        ];
        foreach (var file in definingFiles)
        {
            Check.True(File.Exists(file), $"The stage 2 file '{Path.GetFileName(file)}' was not found.");
        }

        var mappingFile = Path.Combine(source, "m3", "Foundation", "OperatorWorkflow", "LiveCompositeStatusFromWpdV2.cs");
        Check.True(File.Exists(mappingFile), "The file that maps the stage 2 types to the display types was not found.");
        string[] mappingMayName =
        [
            "WpdV2HelloResult", "WpdV2StateResult", "WpdV2CompositeFrameResult", "WpdV2Press", "WpdV2StepDirection",
            "WpdV2StepSize", "WpdV2CompositeStatus", "WpdV2PlacementSource", "WpdV2LevelMark",
        ];

        var houseFile = Path.Combine(source, "m3", "OperatorShell", "Hardware", "WpdCameraAgentLifecycleV2.cs");
        Check.True(File.Exists(houseFile), "The file that gives the Agent's life the stage 2 agreement was not found.");
        string[] houseMayName =
        [
            "WpdCameraAgentLifecycleV2", "WpdAgentTalkV2", "WpdCameraAgentClientV2", "IWpdCameraAgentClientV2",
            "WpdCameraAgentLifetimeV2", "WpdAgentHandshakeResultV2", "WpdV2HelloResult", "WpdV2StateResult",
            "WpdV2PressResult", "WpdV2CompositeFrameResult", "WpdV2Press", "WpdV2StepDirection", "WpdV2StepSize",
            "WpdCameraAgentProtocolV2Codec",
        ];

        var stageFile = Path.Combine(source, "m3", "OperatorShell", "ViewModels", "WpdCompositeStageViewModel.cs");
        Check.True(File.Exists(stageFile), "The file of the joined video stage was not found.");
        var windowFile = Path.Combine(source, "m3", "OperatorShell", "MainWindow.xaml.cs");
        Check.True(File.Exists(windowFile), "The file of the operator window was not found.");
        string[] stageMayName =
        [
            "IWpdCameraAgentClientV2", "WpdCameraAgentLifecycleV2", "WpdV2StateResult", "WpdV2Press", "WpdV2PressStatus",
            "WpdV2CompositeFrameResult", "WpdV2CompositeStatus", "WpdCameraAgentProtocolV2",
        ];

        string[] names =
        [
            "WpdCameraAgentProtocolV2", "WpdCameraAgentClientV2", "IWpdCameraAgentClientV2", "WpdCameraAgentLifetimeV2",
            "WpdCameraAgentLifecycleV2", "WpdAgentTalkV2", "WpdAgentHandshakeResultV2", "WpdV2", "WpdV2StepDirection",
            "WpdV2StepSize", "WpdV2CompositeStatus", "WpdV2PlacementSource", "WpdV2LevelMark",
        ];
        var scanned = 0;
        foreach (var file in Directory.EnumerateFiles(source, "*", SearchOption.AllDirectories))
        {
            var relative = Path.GetRelativePath(source, file);
            var parts = relative.Split(Path.DirectorySeparatorChar);
            if (parts.Contains("bin") || parts.Contains("obj"))
            {
                continue;
            }

            var extension = Path.GetExtension(file);
            if (extension is not (".cs" or ".xaml" or ".csproj" or ".props" or ".targets" or ".json" or ".ps1" or ".cpp" or ".hpp" or ".h"))
            {
                continue;
            }

            scanned++;
            if (definingFiles.Any(own => string.Equals(Path.GetFullPath(file), Path.GetFullPath(own), StringComparison.OrdinalIgnoreCase)))
            {
                continue;
            }

            var text = File.ReadAllText(file);
            if (string.Equals(Path.GetFullPath(file), Path.GetFullPath(mappingFile), StringComparison.OrdinalIgnoreCase))
            {
                foreach (Match named in Regex.Matches(text, @"(?<![A-Za-z0-9_])Wpd\w*V2\w*"))
                {
                    Check.True(
                        mappingMayName.Contains(named.Value, StringComparer.Ordinal),
                        $"The mapping file mentions '{named.Value}', which it may not name.");
                }

                Check.True(
                    mappingMayName.Any(allowed => text.Contains(allowed, StringComparison.Ordinal)),
                    "The mapping file was read but names none of the stage 2 types, so the scan of it proves nothing.");
                continue;
            }

            if (string.Equals(Path.GetFullPath(file), Path.GetFullPath(houseFile), StringComparison.OrdinalIgnoreCase))
            {
                foreach (Match named in Regex.Matches(text, @"(?<![A-Za-z0-9_])I?Wpd\w*V2\w*"))
                {
                    Check.True(
                        houseMayName.Contains(named.Value, StringComparer.Ordinal),
                        $"The file of the Agent's life for stage 2 mentions '{named.Value}', which it may not name.");
                }

                Check.True(
                    houseMayName.Any(allowed => text.Contains(allowed, StringComparison.Ordinal)),
                    "The file of the Agent's life for stage 2 was read but names none of the stage 2 types, so the scan of it proves nothing.");
                continue;
            }

            if (string.Equals(Path.GetFullPath(file), Path.GetFullPath(stageFile), StringComparison.OrdinalIgnoreCase))
            {
                foreach (Match named in Regex.Matches(text, @"(?<![A-Za-z0-9_])I?Wpd\w*V2\w*"))
                {
                    Check.True(
                        stageMayName.Contains(named.Value, StringComparer.Ordinal),
                        $"The joined video stage mentions '{named.Value}', which it may not name.");
                }

                Check.True(
                    stageMayName.Any(allowed => text.Contains(allowed, StringComparison.Ordinal)),
                    "The joined video stage was read but names none of the stage 2 types, so the scan of it proves nothing.");
                Check.False(text.Contains("HelloAsync", StringComparison.Ordinal), "The joined video stage never says hello: the first hello is the lifecycle's.");

                // The protocol class is named for the refusal codes it reads and for nothing else, and it is named at least once.
                Check.Equal(0, Regex.Matches(text, @"(?<![A-Za-z0-9_])WpdCameraAgentProtocolV2(?!\.RefusalCodes\.)").Count);
                Check.True(
                    Regex.IsMatch(text, @"(?<![A-Za-z0-9_])WpdCameraAgentProtocolV2\.RefusalCodes\."),
                    "The joined video stage reads the refusal codes of the stage 2 agreement.");

                // The stage's own file is held too (the scan of the other files does not read it): its name is written twice (the
                // class and its one constructor), the constructor is internal and takes the lifecycle it is given, nothing makes
                // a lifecycle here, and the lifecycle is assigned in the constructor only. A public way in, a factory, or a stage
                // that makes its own lifecycle (in any spelling, a target-typed new among them) would break one of these.
                Check.Equal(2, Regex.Matches(text, @"\bWpdCompositeStageViewModel\b").Count);
                Check.True(
                    Regex.IsMatch(text, @"\binternal\s+WpdCompositeStageViewModel\s*\(\s*WpdCameraAgentLifecycleV2\s+host\b"),
                    "The joined video stage has one constructor, internal, that takes the lifecycle it is given.");
                Check.False(
                    Regex.IsMatch(text, @"\bnew\s+WpdCameraAgentLifecycleV2\b"),
                    "The joined video stage must not make a stage 2 lifecycle.");
                Check.Equal(1, Regex.Matches(text, @"\b_host\s*=(?!=)").Count);
                continue;
            }

            // The name of the joined video stage appears only where it is passed on: the window's constructors and the shell's
            // constructor and property. A file that names it more (to make it, to hold it) changes a count here.
            var stageNameCount = Regex.Matches(text, @"\bWpdCompositeStageViewModel\b").Count;
            var isWindowFile = string.Equals(Path.GetFullPath(file), Path.GetFullPath(windowFile), StringComparison.OrdinalIgnoreCase);
            var stageNameAllowed = isWindowFile ? 2 : Path.GetFileName(file) == "OperatorShellViewModel.cs" ? 2 : 0;
            Check.True(
                stageNameCount == stageNameAllowed,
                $"The source file '{relative}' names the joined video stage {stageNameCount} times; it may name it {stageNameAllowed} times.");

            // Exclude only the two documentation references and the shutdown bound shared with the capture route.
            var reference = relative.Replace(Path.DirectorySeparatorChar, '/') switch
            {
                "m3/Foundation/Hardware/WpdCameraAgentProtocolV3.cs" => "<see cref=\"WpdCameraAgentProtocolV2Codec\"/>",
                "m3/Foundation/Hardware/WpdCameraAgentClientV3.cs" => "<see cref=\"WpdCameraAgentClientV2\"/>",
                "m3/OperatorShell/Hardware/WpdCameraAgentLifecycleV3.cs" =>
                    "Math.Min(options.MaxStopPresses, WpdCameraAgentLifetimeV2.MaximumStopPressesPerShutdown)",
                _ => null,
            };
            if (reference is not null)
            {
                Check.Equal(1, Regex.Matches(text, Regex.Escape(reference)).Count);
                text = text.Replace(reference, string.Empty, StringComparison.Ordinal);
            }
            foreach (var name in names)
            {
                var namedTimes = Regex.Matches(text, Regex.Escape(name)).Count;
                Check.True(
                    namedTimes == 0,
                    $"The source file '{relative}' unexpectedly mentions '{name}' {namedTimes} times.");
            }

            // The product window now constructs the capture route.
            var makers = Regex.Matches(text, @"new\s+(WpdCameraAgentLifecycleV2|WpdCompositeStageViewModel)\s*\(").Count;
            Check.True(
                makers == 0,
                $"The source file '{relative}' constructs the earlier stage {makers} times.");
        }

        // The operator app and the other projects of the solution are among the files that were scanned.
        Check.True(scanned > 50, "The scan found too few files to be a scan of the source folder.");
        Check.True(File.Exists(Path.Combine(source, "m3", "Foundation", "Hardware", "WpdCameraAgentClient.cs")), "The v1 client is in the scanned folder.");
        Check.True(File.Exists(Path.Combine(source, "m3", "OperatorShell", "Hardware", "WpdCameraAgentLifecycle.cs")), "The operator app's lifecycle is in the scanned folder.");
        Check.True(Directory.Exists(Path.Combine(source, "m3", "OperatorShell")), "The operator shell is in the scanned folder.");
        return Task.CompletedTask;
    }

    // The first hello and the wait for the stop are each sent from one place. The lifetime calls the client's hello
    // and nothing else does, apart from the client of the Agent's life for stage 2 that counts the presses (it passes
    // a hello through and decides nothing); the lifetime's wait is called from the Agent's life for stage 2 and from
    // nowhere else; and the process host asks its version's talk for the hello and for the wait from one place each.
    public static Task V2HelloAndStopWaitHaveOneCallerEachAsync()
    {
        var root = FindRepositoryRoot();
        var source = Path.Combine(root, "src");
        var lifetimeFile = Path.Combine(source, "m3", "Foundation", "Hardware", "WpdCameraAgentLifetimeV2.cs");
        var houseFile = Path.Combine(source, "m3", "OperatorShell", "Hardware", "WpdCameraAgentLifecycleV2.cs");
        var hostFile = Path.Combine(source, "m3", "OperatorShell", "Hardware", "WpdCameraAgentLifecycle.cs");
        foreach (var file in new[] { lifetimeFile, houseFile, hostFile })
        {
            Check.True(File.Exists(file), $"The source '{Path.GetFileName(file)}' was not found.");
        }

        var helloCallers = new List<string>();
        var waitCallers = new List<string>();
        foreach (var file in Directory.EnumerateFiles(source, "*.cs", SearchOption.AllDirectories))
        {
            var parts = Path.GetRelativePath(source, file).Split(Path.DirectorySeparatorChar);
            if (parts.Contains("bin") || parts.Contains("obj"))
            {
                continue;
            }

            var text = File.ReadAllText(file);
            var name = Path.GetFileName(file);
            // Any file that names the stage 2 client in any spelling (its interface, the concrete client), the lifetime, the
            // Agent's life for stage 2 is counted, so a screen that holds the client through "var" and names only the life is not
            // missed.
            // The capture route references only the earlier shutdown bound. Its hellos use the capture client.
            if (Path.GetRelativePath(source, file).Replace(Path.DirectorySeparatorChar, '/') ==
                "m3/OperatorShell/Hardware/WpdCameraAgentLifecycleV3.cs")
            {
                text = text.Replace("WpdCameraAgentLifetimeV2.MaximumStopPressesPerShutdown", string.Empty, StringComparison.Ordinal);
            }
            if (!text.Contains("IWpdCameraAgentClientV2", StringComparison.Ordinal) &&
                !text.Contains("WpdCameraAgentClientV2", StringComparison.Ordinal) &&
                !text.Contains("WpdCameraAgentLifetimeV2", StringComparison.Ordinal) &&
                !text.Contains("WpdCameraAgentLifecycleV2", StringComparison.Ordinal))
            {
                continue;
            }

            helloCallers.AddRange(Enumerable.Repeat(name, Regex.Matches(text, @"\.HelloAsync\(").Count));
            waitCallers.AddRange(Enumerable.Repeat(name, Regex.Matches(text, @"WpdCameraAgentLifetimeV2\.StopAndWaitAsync\(").Count));
        }

        Check.SequenceEqual(
            ["WpdCameraAgentLifecycleV2.cs", "WpdCameraAgentLifetimeV2.cs"],
            helloCallers.Order(StringComparer.Ordinal));
        Check.SequenceEqual(["WpdCameraAgentLifecycleV2.cs"], waitCallers);

        var host = File.ReadAllText(hostFile);
        Check.Equal(1, Regex.Matches(host, Regex.Escape("_talk.HandshakeAsync(")).Count);
        Check.Equal(1, Regex.Matches(host, Regex.Escape("_talk.StopAndWaitAsync(")).Count);
        var shutdown = host.IndexOf("public async Task<WpdAgentShutdownResult> ShutdownAsync(", StringComparison.Ordinal);
        var dispose = host.IndexOf("public async ValueTask DisposeAsync()", StringComparison.Ordinal);
        var stopAt = host.IndexOf("_talk.StopAndWaitAsync(", StringComparison.Ordinal);
        Check.True(shutdown > 0 && dispose > shutdown && stopAt > shutdown && stopAt < dispose, "The wait for the stop is asked for from the shutdown only.");
        return Task.CompletedTask;
    }

    // An answer is never read against nothing: a request ID, a camera or a press ID that is empty or malformed, and a
    // list of cameras that is empty, are faults of the caller. They are refused before the answer is looked at, with an
    // ArgumentException (not a violation of the agreement, which would make the Agent distrusted).
    public static Task AnAnswerIsNotReadAgainstAnEmptyExpectationAsync()
    {
        string[] registered = ["CAM-A", "CAM-B"];
        var sent = new WpdV2PressResult { Press = WpdV2Press.StartLive, PressId = new string('a', 32) };
        var hello = Read("hello.response.json");
        var state = Read("state-live.response.json");
        var press = Read("press-start.response.json");
        var frame = Read("frame.response.json");
        var composite = Read("composite-frame.response.json");

        // The good calls are read.
        Check.True(WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(hello, RequestIdOf("hello.request.json")).Succeeded, "A good hello is read.");
        Check.True(WpdCameraAgentProtocolV2Codec.DeserializeFrameResponse(frame, RequestIdOf("frame.request.json"), "CAM-A", registered).Succeeded, "A good frame is read.");

        foreach (var badId in new[] { string.Empty, "bad id", new string('x', 129) })
        {
            Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(hello, badId));
            Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(state, badId, registered));
            Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV2Codec.DeserializePressResponse(press, badId, sent));
            Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV2Codec.DeserializeFrameResponse(frame, badId, "CAM-A", registered));
            Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV2Codec.DeserializeCompositeFrameResponse(composite, badId));
        }

        var frameId = RequestIdOf("frame.request.json");
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV2Codec.DeserializeFrameResponse(frame, frameId, string.Empty, registered));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV2Codec.DeserializeFrameResponse(frame, frameId, "cam-a", registered));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV2Codec.DeserializeFrameResponse(frame, frameId, "CAM-Z", registered));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV2Codec.DeserializeFrameResponse(frame, frameId, "CAM-A", []));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV2Codec.DeserializeFrameResponse(frame, frameId, "CAM-A", ["CAM-B", "CAM-C"]));

        // A hand step is read against what was sent as a hand step: an empty or undefined camera, direction, size or serial is
        // a fault of the caller.
        var stepRequestId = RequestIdOf("press-step.request.json");
        var stepResponse = Read("press-step.response.json");
        var goodStep = new WpdV2PressResult
        {
            Press = WpdV2Press.StepPosition,
            PressId = "efefefefefefefefefefefefefefefef",
            CameraAlias = "CAM-B",
            Direction = WpdV2StepDirection.Right,
            Size = WpdV2StepSize.Fine,
            SeenSerial = 0,
        };
        Check.True(WpdCameraAgentProtocolV2Codec.DeserializePressResponse(stepResponse, stepRequestId, goodStep).Succeeded, "A hand step is read against what was sent.");
        foreach (var badStep in new[]
                 {
                     goodStep with { CameraAlias = null },
                     goodStep with { CameraAlias = string.Empty },
                     goodStep with { CameraAlias = "cam-b" },
                     goodStep with { Direction = null },
                     goodStep with { Direction = (WpdV2StepDirection)99 },
                     goodStep with { Size = null },
                     goodStep with { Size = (WpdV2StepSize)99 },
                     goodStep with { SeenSerial = null },
                     goodStep with { SeenSerial = -1 },
                 })
        {
            Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV2Codec.DeserializePressResponse(stepResponse, stepRequestId, badStep));
        }

        var pressId = RequestIdOf("press-start.request.json");
        foreach (var badPressId in new[] { string.Empty, "ABABABABABABABABABABABABABABABAB", new string('0', 32), "abab" })
        {
            Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV2Codec.DeserializePressResponse(
                press, pressId, new WpdV2PressResult { Press = WpdV2Press.StartLive, PressId = badPressId }));
        }

        return Task.CompletedTask;
    }

    // The part of the Agent's life that talks to it only stops the live view. It never makes a press that a person
    // did not make, other than the stops of the closing, so it names neither StartLive nor a hand step.
    public static Task LifetimeSourceSendsNoStartAndNoHandStepAsync()
    {
        var path = Path.Combine(
            FindRepositoryRoot(), "src", "m3", "Foundation", "Hardware", "WpdCameraAgentLifetimeV2.cs");
        Check.True(File.Exists(path), "The stage 2 lifetime source was not found.");
        var text = File.ReadAllText(path);
        Check.True(text.Contains("StopLive", StringComparison.Ordinal), "The lifetime sends the stop.");
        foreach (var word in new[] { "StartLive", "StepPosition" })
        {
            Check.False(
                text.Contains(word, StringComparison.Ordinal),
                $"The lifetime source names '{word}'; the closing sends stops only.");
        }

        return Task.CompletedTask;
    }

    private static string FindRepositoryRoot()
    {
        var directory = new DirectoryInfo(AppContext.BaseDirectory);
        while (directory is not null)
        {
            if (File.Exists(Path.Combine(directory.FullName, "AGENTS.md")) &&
                Directory.Exists(Path.Combine(directory.FullName, "src", "m3", "Foundation")))
            {
                return directory.FullName;
            }

            directory = directory.Parent;
        }

        throw new InvalidOperationException("The repository root was not found above the test binary.");
    }
}
