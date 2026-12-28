using System.Reflection;
using System.Runtime.CompilerServices;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// Tests for the C# side of <c>a0.camera-agent.wpd-dual.v3</c> (Issue #351, stage 3). They read the samples under
/// <c>tests/fixtures/wpd-camera-agent-v3</c>, which the C++ codec's tests read too (the same index, the same codes).
/// A case the C# side cannot write (a request the client refuses to build) is checked from the other end: the
/// client's own refusal, and the answer the Agent gives to it. The checks of the answers (1 to 14 of the document's
/// "client verification") are each broken at least once in <see cref="ClientVerificationBreaksOneCheckAtATimeAsync"/>.
/// </summary>
static partial class WpdCameraAgentProtocolV3Tests
{
    private static readonly string FixtureDirectory =
        Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v3");

    private static readonly string V2FixtureDirectory =
        Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v2");

    private static readonly string V1FixtureDirectory =
        Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v1");

    internal static readonly string[] Registered = ["CAM-A", "CAM-B"];

    internal static string Read(string name) => ReadFrom(FixtureDirectory, name);

    private static string ReadFrom(string directory, string name)
    {
        var path = Path.Combine(directory, name);
        Check.True(File.Exists(path), $"The sample '{name}' was not copied next to the test binary.");
        return File.ReadAllText(path, new UTF8Encoding(false, true));
    }

    internal static JsonObject Node(string name) => JsonNode.Parse(Read(name))!.AsObject();

    internal static string RequestIdOf(string requestFile) => Node(requestFile)["requestId"]!.GetValue<string>();

    internal static string Mutate(string name, Action<JsonObject> edit)
    {
        var root = Node(name);
        edit(root);
        return root.ToJsonString(new JsonSerializerOptions { Encoder = System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping });
    }

    // ---- editing a sample by a path from the payload: "capture.result.images[1].cameraAlias" -------

    private static List<object> Tokens(string path)
    {
        var tokens = new List<object>();
        foreach (var part in path.Split('.'))
        {
            var bracket = part.IndexOf('[', StringComparison.Ordinal);
            if (bracket < 0)
            {
                tokens.Add(part);
                continue;
            }

            tokens.Add(part[..bracket]);
            foreach (var index in part[bracket..].Split(['[', ']'], StringSplitOptions.RemoveEmptyEntries))
            {
                tokens.Add(int.Parse(index, System.Globalization.CultureInfo.InvariantCulture));
            }
        }

        return tokens;
    }

    private static JsonNode? Step(JsonNode? node, object token) =>
        token is int index ? node!.AsArray()[index] : node!.AsObject()[(string)token];

    internal static JsonNode? Get(JsonObject root, string path)
    {
        JsonNode? node = root["payload"];
        foreach (var token in Tokens(path))
        {
            node = Step(node, token);
        }

        return node;
    }

    internal static void Put(JsonObject root, string path, JsonNode? value)
    {
        var tokens = Tokens(path);
        JsonNode? node = root["payload"];
        foreach (var token in tokens.Take(tokens.Count - 1))
        {
            node = Step(node, token);
        }

        if (tokens[^1] is int index)
        {
            // An index one past the end appends: a sample is made longer by one entry.
            var array = node!.AsArray();
            if (index == array.Count)
            {
                array.Add(value);
            }
            else
            {
                array[index] = value;
            }
        }
        else
        {
            node!.AsObject()[(string)tokens[^1]] = value;
        }
    }

    internal static void Drop(JsonObject root, string path)
    {
        var tokens = Tokens(path);
        JsonNode? node = root["payload"];
        foreach (var token in tokens.Take(tokens.Count - 1))
        {
            node = Step(node, token);
        }

        if (tokens[^1] is int index)
        {
            node!.AsArray().RemoveAt(index);
        }
        else
        {
            node!.AsObject().Remove((string)tokens[^1]);
        }
    }

    private static JsonNode Copy(string sample, string path) => Get(Node(sample), path)!.DeepClone();

    // The text with the white space outside strings taken out: the form the writers write.
    internal static string Compact(string text)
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

    private static void Violates(string errorCode, Action action, [CallerLineNumber] int line = 0)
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

    // ---- the index --------------------------------------------------------------------------------

    internal sealed record SampleCase(
        string Id,
        string Operation,
        string Kind,
        string? Request,
        string? SynthesisFrom,
        string Response,
        string ResultCode,
        string? ReaderVerdict)
    {
        public bool Accept => Kind == "accept";

        // The request file a case stands for: its own file, or the file a synthesized request is built from.
        public string RequestFile => Request ?? SynthesisFrom!;
    }

    internal static List<SampleCase> LoadCases()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var cases = new List<SampleCase>();
        foreach (var item in document.RootElement.GetProperty("cases").EnumerateArray())
        {
            cases.Add(new SampleCase(
                item.GetProperty("id").GetString()!,
                item.GetProperty("operation").GetString()!,
                item.GetProperty("kind").GetString()!,
                item.TryGetProperty("request", out var request) ? request.GetString() : null,
                item.TryGetProperty("requestSynthesis", out var synthesis) ? synthesis.GetProperty("from").GetString() : null,
                item.GetProperty("response").GetString()!,
                item.GetProperty("resultCode").GetString()!,
                item.TryGetProperty("readerVerdict", out var verdict) ? verdict.GetString() : null));
        }

        return cases;
    }

    private static List<string> IndexList(JsonElement root, string name) =>
        [.. root.GetProperty(name).EnumerateArray().Select(item => item.GetString()!)];

    internal static WpdV3HelloResult Hello()
    {
        var reply = WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(Read("hello.response.json"), RequestIdOf("hello.request.json"));
        Check.True(reply.Succeeded, "The hello sample must be accepted.");
        return reply.Value!;
    }

    private static int IntOr(JsonObject payload, string name, int fallback) =>
        payload[name] is JsonValue value && value.TryGetValue<int>(out var number) ? number : fallback;

    // The press a request file stands for (what the client sends, and what the answer must repeat). A request that
    // is broken on purpose is read as far as it can be: a missing or wrong serial becomes the nearest right one.
    internal static WpdV3PressResult SentOf(string requestFile)
    {
        var payload = Node(requestFile)["payload"]!.AsObject();
        var index = WpdCameraAgentProtocolV3.PressNames.Required.ToList().IndexOf(payload["press"]?.GetValue<string>() ?? string.Empty);
        var press = index < 0 ? WpdV3Press.StartLive : (WpdV3Press)index;
        var pressId = payload["pressId"]!.GetValue<string>();
        return press switch
        {
            WpdV3Press.AutoFocus or WpdV3Press.FocusNear or WpdV3Press.FocusFar => new WpdV3PressResult
            { Press = press, PressId = pressId, CameraAlias = payload["cameraAlias"]!.GetValue<string>() },
            WpdV3Press.StepPosition => new WpdV3PressResult
            {
                Press = press,
                PressId = pressId,
                CameraAlias = payload["cameraAlias"]!.GetValue<string>(),
                Direction = (WpdV3StepDirection)WpdCameraAgentProtocolV3.DirectionNames.ToList().IndexOf(payload["direction"]!.GetValue<string>()),
                Size = (WpdV3StepSize)WpdCameraAgentProtocolV3.StepSizeNames.ToList().IndexOf(payload["size"]!.GetValue<string>()),
                SeenSerial = IntOr(payload, "seenSerial", 0),
            },
            WpdV3Press.CapturePair or WpdV3Press.ReturnToAutomatic or WpdV3Press.AutoAdjust => new WpdV3PressResult
            {
                Press = press,
                PressId = pressId,
                SeenSerial = IntOr(payload, "seenSerial", 0),
            },
            WpdV3Press.ReleaseCameraHold => new WpdV3PressResult
            {
                Press = press,
                PressId = pressId,
                SeenHoldSerial = Math.Max(1, IntOr(payload, "seenHoldSerial", 1)),
            },
            WpdV3Press.ApproveCaptureSettings => new WpdV3PressResult
            {
                Press = press,
                PressId = pressId,
                SeenSettingsSerial = Math.Max(1, IntOr(payload, "seenSettingsSerial", 1)),
            },
            _ => new WpdV3PressResult { Press = press, PressId = pressId },
        };
    }

    // Writes the request this client would write for a sample request file. Throws a protocol violation when the
    // client refuses to write it, and an InvalidOperationException when the sample is not a request it can write.
    internal static string Create(string requestFile, IReadOnlyList<string> registeredAliases)
    {
        var request = Node(requestFile);
        var requestId = request["requestId"]!.GetValue<string>();
        var payload = request["payload"]!.AsObject();
        return request["operation"]!.GetValue<string>() switch
        {
            "hello" => WpdCameraAgentProtocolV3Codec.CreateHelloRequest(requestId),
            "state" => WpdCameraAgentProtocolV3Codec.CreateStateRequest(requestId),
            "compositeFrame" => WpdCameraAgentProtocolV3Codec.CreateCompositeFrameRequest(requestId),
            "frame" => WpdCameraAgentProtocolV3Codec.CreateFrameRequest(
                requestId, payload["cameraAlias"]!.GetValue<string>(), registeredAliases),
            "press" => CreatePress(requestId, requestFile),
            _ => throw new InvalidOperationException("The client has no such operation."),
        };
    }

    private static string CreatePress(string requestId, string requestFile)
    {
        var payload = Node(requestFile)["payload"]!.AsObject();
        var name = payload["press"]!.GetValue<string>();
        var pressId = payload["pressId"]!.GetValue<string>();
        switch (name)
        {
            case "StartLive":
            case "StopLive":
                return WpdCameraAgentProtocolV3Codec.CreatePressRequest(requestId, name == "StartLive" ? WpdV3Press.StartLive : WpdV3Press.StopLive, pressId);
            case "AutoFocus" or "FocusNear" or "FocusFar":
                return WpdCameraAgentProtocolV3Codec.CreateFocusRequest(requestId, pressId, Enum.Parse<WpdV3Press>(name), payload["cameraAlias"]!.GetValue<string>(), Hello());
            case "StepPosition":
            {
                var sent = SentOf(requestFile);
                return WpdCameraAgentProtocolV3Codec.CreateStepPositionRequest(
                    requestId, pressId, sent.CameraAlias!, sent.Direction!.Value, sent.Size!.Value, sent.SeenSerial!.Value, Hello());
            }

            case "CapturePair":
                return WpdCameraAgentProtocolV3Codec.CreateCapturePairRequest(requestId, pressId, payload["seenSerial"]!.GetValue<int>());
            case "ReturnToAutomatic":
                return WpdCameraAgentProtocolV3Codec.CreateReturnToAutomaticRequest(requestId, pressId, payload["seenSerial"]!.GetValue<int>());
            case "AutoAdjust":
                return WpdCameraAgentProtocolV3Codec.CreateAutoAdjustRequest(requestId, pressId, payload["seenSerial"]!.GetValue<int>());
            case "ReleaseCameraHold":
                return WpdCameraAgentProtocolV3Codec.CreateReleaseCameraHoldRequest(requestId, pressId, payload["seenHoldSerial"]!.GetValue<int>());
            case "ApproveCaptureSettings":
                return WpdCameraAgentProtocolV3Codec.CreateApproveCaptureSettingsRequest(requestId, pressId, payload["seenSettingsSerial"]!.GetValue<int>());
            default:
                throw new InvalidOperationException("The client has no such press.");
        }
    }

    private static WpdV3Reply<WpdV3StateResult> ReadState(string json) =>
        WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(json, RequestIdOf("state.request.json"), Registered);

    private static void State(string json) => ReadState(json);

    // ---- the tables --------------------------------------------------------------------------------

    public static Task TablesAreTheTablesOfTheIndexAsync()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var root = document.RootElement;
        Check.Equal(WpdCameraAgentProtocolV3.SchemaVersion, root.GetProperty("schemaVersion").GetString());
        Check.Equal(WpdCameraAgentProtocolV3.Marker, root.GetProperty("marker").GetString());
        var limits = root.GetProperty("limits");
        Check.Equal(WpdCameraAgentProtocolV3.MaximumRequestBytes, limits.GetProperty("maxRequestBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumResponseBytes, limits.GetProperty("maxResponseBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumFrameBytes, limits.GetProperty("maxFrameBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumFrameDimension, limits.GetProperty("maxFrameWidth").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumFrameDimension, limits.GetProperty("maxFrameHeight").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCompositeFrameBytes, limits.GetProperty("maxCompositeFrameBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCompositeFrameDimension, limits.GetProperty("maxCompositeFrameWidth").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCompositeFrameDimension, limits.GetProperty("maxCompositeFrameHeight").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumTextBytes, limits.GetProperty("maxTextBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCompositeRows, limits.GetProperty("maxCompositeRows").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCameraCount, limits.GetProperty("maxCameras").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumHolds, limits.GetProperty("maxHolds").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumImages, limits.GetProperty("maxImages").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumWarnings, limits.GetProperty("maxWarnings").GetInt32());
        Check.Equal(31, limits.GetProperty("holdSerialBits").GetInt32());

        Check.SequenceEqual(WpdCameraAgentProtocolV3.DirectionNames, IndexList(root, "directions"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.StepSizeNames, IndexList(root, "sizes"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.PressNames.Required, IndexList(root, "presses"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.HoldKinds, IndexList(root, "holdKinds"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.GroupHoldKinds, IndexList(root, "groupHoldKinds"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.HoldCauses, IndexList(root, "holdCauses"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.PlacementSources, IndexList(root, "placementSources"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.CaptureStatuses, IndexList(root, "captureStatuses"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.ResultKinds, IndexList(root, "resultKinds"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.CameraSides, IndexList(root, "cameraSides"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.Choices, IndexList(root, "choices"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.WarningCodes, IndexList(root, "warningCodes"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.PhotoCorrectionCodes, IndexList(root, "photoCorrectionCodes"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.SettingsStatuses, IndexList(root, "settingsStatuses"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.PhotoTiltStates, IndexList(root, "photoTiltStates"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.PressNotAllowedCodes, IndexList(root, "pressNotAllowedCodes"));
        Check.Equal(WpdCameraAgentProtocolV3.PressNames.Required.Count, root.GetProperty("pressCodes").EnumerateObject().Count());
        foreach (var press in root.GetProperty("pressCodes").EnumerateObject())
        {
            Check.SequenceEqual(
                press.Value.EnumerateArray().Select(item => item.GetString()!),
                WpdCameraAgentProtocolV3.PressCodes[press.Name]);
        }

        // Every code a press may be refused with is in the list of codes, and every code of the list is used.
        var used = WpdCameraAgentProtocolV3.PressCodes.Values.SelectMany(codes => codes).Distinct().ToList();
        Check.Equal(WpdCameraAgentProtocolV3.PressNotAllowedCodes.Count, used.Count);
        Check.True(used.All(code => WpdCameraAgentProtocolV3.PressNotAllowedCodes.Contains(code)), "Every press code is in the list.");

        // The enums keep the order of the wire names, so that an index can be turned into the enum.
        // The preparation press is an opt-in extension outside the seven required wire names.
        AssertEnumFollows<WpdV3Press>(WpdCameraAgentProtocolV3.PressNames.Required
            .Append(nameof(WpdV3Press.PrepareRecordingDestination))
            .Append(WpdCameraAgentProtocolV3.PressNames.CameraSettings)
            .Append(WpdCameraAgentProtocolV3.PressNames.Recalibration)
            .Append(WpdCameraAgentProtocolV3.PressNames.MoveAfArea)
            .Append(WpdCameraAgentProtocolV3.PressNames.CaptureOne)
            .Append(WpdCameraAgentProtocolV3.PressNames.MoveAfAreaJoined)
            .Append(WpdCameraAgentProtocolV3.PressNames.AdjustResult)
            .Append(WpdCameraAgentProtocolV3.PressNames.DismissResult)
            .Append(WpdCameraAgentProtocolV3.PressNames.SwapSides)
            .Append(WpdCameraAgentProtocolV3.PressNames.TurnCamera)
            .Append(WpdCameraAgentProtocolV3.PressNames.TurnBoth).ToArray());
        AssertEnumFollows<WpdV3StepDirection>(WpdCameraAgentProtocolV3.DirectionNames);
        AssertEnumFollows<WpdV3StepSize>(WpdCameraAgentProtocolV3.StepSizeNames);
        AssertEnumFollows<WpdV3CompositeStatus>(WpdCameraAgentProtocolV3.CompositeStatuses);
        AssertEnumFollows<WpdV3PlacementSource>(WpdCameraAgentProtocolV3.PlacementSources);
        AssertEnumFollows<WpdV3LevelMark>(WpdCameraAgentProtocolV3.LevelMarks);
        AssertEnumFollows<WpdV3PhotoTiltState>(WpdCameraAgentProtocolV3.PhotoTiltStates);
        AssertEnumFollows<WpdV3PhotoTiltFigure>(WpdCameraAgentProtocolV3.PhotoTiltFigures);
        AssertEnumFollows<WpdV3CaptureStatus>(WpdCameraAgentProtocolV3.CaptureStatuses);
        AssertEnumFollows<WpdV3ResultKind>(WpdCameraAgentProtocolV3.ResultKinds);
        AssertEnumFollows<WpdV3CameraSide>(WpdCameraAgentProtocolV3.CameraSides);
        AssertEnumFollows<WpdV3Choice>(WpdCameraAgentProtocolV3.Choices);
        AssertEnumFollows<WpdV3ImageRole>(WpdCameraAgentProtocolV3.ImageRoles);
        AssertEnumFollows<WpdV3HoldKind>(WpdCameraAgentProtocolV3.HoldKinds);
        AssertEnumFollows<WpdV3HoldCause>(WpdCameraAgentProtocolV3.HoldCauses);
        AssertEnumFollows<WpdV3SettingsStatus>(WpdCameraAgentProtocolV3.SettingsStatuses);

        // The 21 refusal sentences are the list of the samples, in its order and word for word.
        using var details = JsonDocument.Parse(Read("refusal-details.json"));
        var listed = details.RootElement.GetProperty("refusals").EnumerateArray()
            .Select(item => (Code: item.GetProperty("code").GetString()!, Detail: item.GetProperty("detail").GetString()!))
            .ToList();
        Check.Equal(21, listed.Count);
        Check.Equal(listed.Count, WpdCameraAgentProtocolV3.RefusalDetails.Count);
        foreach (var (code, detail) in listed)
        {
            Check.True(WpdCameraAgentProtocolV3.RefusalDetails.TryGetValue(code, out var own), $"The refusal '{code}' has a sentence.");
            Check.Equal(detail, own!);
        }

        return Task.CompletedTask;
    }

    // ---- the camera settings (optional, #416) -------------------------------------------------------

    // The section `cameraSettings` of the index: the tables, then every sample read (and every request written) by the codec.
    // An Agent without the settings refuses the operation and the press as unknown, which the client reads as refusals.
    public static Task CameraSettingsSamplesAreReadAndWrittenAsync()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var section = document.RootElement.GetProperty("cameraSettings");
        Check.SequenceEqual(WpdCameraAgentProtocolV3.CameraSettingsActions, IndexList(section, "actions"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.CameraSettingsItems, IndexList(section, "items"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.CameraSettingsRowItems, IndexList(section, "rowItems"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.CameraSettingsSteps, IndexList(section, "steps"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.CameraSettingsControls, IndexList(section, "controls"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.CameraSettingsPressCodes, IndexList(section, "pressCodes"));
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCameraSettingsEntry, section.GetProperty("limits").GetProperty("maxEntry").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCameraSettingsViewLines, section.GetProperty("limits").GetProperty("maxViewLines").GetInt32());
        AssertEnumFollows<WpdV3CameraSettingsAction>(WpdCameraAgentProtocolV3.CameraSettingsActions);
        AssertEnumFollows<WpdV3CameraSettingsItem>(WpdCameraAgentProtocolV3.CameraSettingsItems);
        AssertEnumFollows<WpdV3CameraSettingsRowItem>(WpdCameraAgentProtocolV3.CameraSettingsRowItems);
        AssertEnumFollows<WpdV3CameraSettingsStep>(WpdCameraAgentProtocolV3.CameraSettingsSteps);
        AssertEnumFollows<WpdV3CameraSettingsControl>(WpdCameraAgentProtocolV3.CameraSettingsControls);
        Check.True(WpdCameraAgentProtocolV3.CameraSettingsPressCodes.All(code => WpdCameraAgentProtocolV3.PressNotAllowedCodes.Contains(code)),
            "The settings press uses codes of the fixed refusal table only.");
        Check.False(WpdCameraAgentProtocolV3.PressNames.Required.Contains(WpdCameraAgentProtocolV3.PressNames.CameraSettings),
            "The settings press is outside the fixed press table.");

        var hello = Hello();
        var cases = 0;
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            cases++;
            var id = item.GetProperty("id").GetString()!;
            var accept = item.GetProperty("kind").GetString() == "accept";
            var resultCode = item.GetProperty("resultCode").GetString()!;
            var requestFile = item.GetProperty("request").GetString()!;
            var response = Read(item.GetProperty("response").GetString()!);
            var requestId = RequestIdOf(requestFile);
            if (item.GetProperty("operation").GetString() == "cameraSettings")
            {
                Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateCameraSettingsRequest(requestId));
                var reply = WpdCameraAgentProtocolV3Codec.DeserializeCameraSettingsResponse(response, requestId, Registered);
                Check.True(reply.Succeeded == accept, $"{id}: read as an {(accept ? "acceptance" : "refusal")}.");
                if (!accept)
                {
                    Check.Equal(resultCode, reply.Refusal!.ResultCode);
                }

                continue;
            }

            var payload = Node(requestFile)["payload"]!.AsObject();
            var pressId = payload["pressId"]!.GetValue<string>();
            var press = CameraSettingsPressOf(payload);
            if (press is null)
            {
                // A request the client cannot make (a value, an entry past the list, an item other than the five): the Agent's
                // refusal is read against the press the client would have sent.
                press = WpdCameraSettingsPresses.Pick("CAM-B", WpdV3CameraSettingsItem.Iso, 2, 1);
            }
            else
            {
                Check.Equal(Compact(Read(requestFile)),
                    WpdCameraAgentProtocolV3Codec.CreateCameraSettingsPressRequest(requestId, pressId, press, Registered));
            }

            var sent = new WpdV3PressResult { Press = WpdV3Press.CameraSettings, PressId = pressId, CameraSettings = press };
            var answer = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(response, requestId, sent, hello);
            Check.True(answer.Succeeded == accept, $"{id}: read as an {(accept ? "acceptance" : "refusal")}.");
            if (!accept)
            {
                Check.Equal(resultCode, answer.Refusal!.ResultCode);
                if (item.TryGetProperty("sessionCode", out var code))
                {
                    Check.Equal(code.GetString()!, answer.Refusal.Code!);
                    Check.Equal(hello.PressRefusals.Single(row => row.Code == code.GetString()).Text, answer.Refusal.Text!);
                }
            }
        }

        Check.Equal(16, cases);
        return Task.CompletedTask;
    }

    // The press a sample request stands for, or null when the client cannot make it.
    private static WpdV3CameraSettingsPress? CameraSettingsPressOf(JsonObject payload)
    {
        if (payload.ContainsKey("value"))
        {
            return null;
        }

        var action = WpdCameraAgentProtocolV3.CameraSettingsActions.ToList().IndexOf(payload["action"]!.GetValue<string>());
        var itemIndex = payload.TryGetPropertyValue("item", out var item) ? WpdCameraAgentProtocolV3.CameraSettingsItems.ToList().IndexOf(item!.GetValue<string>()) : 0;
        var entry = payload.TryGetPropertyValue("entry", out var entryNode) ? entryNode!.GetValue<int>() : 0;
        if (action < 0 || itemIndex < 0 || entry > WpdCameraAgentProtocolV3.MaximumCameraSettingsEntry)
        {
            return null;
        }

        int Serial(string name) => payload[name]!.GetValue<int>();
        return (WpdV3CameraSettingsAction)action switch
        {
            WpdV3CameraSettingsAction.Pick => WpdCameraSettingsPresses.Pick(
                payload["cameraAlias"]!.GetValue<string>(), (WpdV3CameraSettingsItem)itemIndex, entry, Serial("seenPanelSerial")),
            WpdV3CameraSettingsAction.PickSameAsA => WpdCameraSettingsPresses.PickSameAsA((WpdV3CameraSettingsItem)itemIndex, Serial("seenPanelSerial")),
            WpdV3CameraSettingsAction.CancelPicks => WpdCameraSettingsPresses.CancelPicks(Serial("seenPanelSerial")),
            WpdV3CameraSettingsAction.PlanPicks => WpdCameraSettingsPresses.PlanPicks(Serial("seenPanelSerial")),
            WpdV3CameraSettingsAction.ConfirmWrite => WpdCameraSettingsPresses.ConfirmWrite(Serial("seenViewSerial")),
            WpdV3CameraSettingsAction.DiscardPlan => WpdCameraSettingsPresses.DiscardPlan(Serial("seenViewSerial")),
            WpdV3CameraSettingsAction.OpenPanel => WpdCameraSettingsPresses.OpenPanel(),
            WpdV3CameraSettingsAction.ClosePanel => WpdCameraSettingsPresses.ClosePanel(),
            WpdV3CameraSettingsAction.CopyAToB => WpdCameraSettingsPresses.CopyAToB(),
            _ => WpdCameraSettingsPresses.Reread(),
        };
    }

    // A settings press has no place for a value, and the client writes only the fields of its action.
    public static Task CameraSettingsPressCarriesNoValueAsync()
    {
        var properties = typeof(WpdV3CameraSettingsPress).GetProperties(BindingFlags.Public | BindingFlags.Instance)
            .Where(property => property.Name != "EqualityContract").Select(property => property.Name).OrderBy(name => name, StringComparer.Ordinal);
        Check.SequenceEqual(new[] { "Action", "CameraAlias", "Entry", "Item", "SeenPanelSerial", "SeenViewSerial" }, properties);

        var presses = new[]
        {
            WpdCameraSettingsPresses.OpenPanel(), WpdCameraSettingsPresses.ClosePanel(),
            WpdCameraSettingsPresses.Pick("CAM-A", WpdV3CameraSettingsItem.Metering, WpdCameraAgentProtocolV3.MaximumCameraSettingsEntry, int.MaxValue),
            WpdCameraSettingsPresses.PickSameAsA(WpdV3CameraSettingsItem.WhiteBalance, 1), WpdCameraSettingsPresses.CancelPicks(1),
            WpdCameraSettingsPresses.PlanPicks(1), WpdCameraSettingsPresses.CopyAToB(), WpdCameraSettingsPresses.ConfirmWrite(1),
            WpdCameraSettingsPresses.DiscardPlan(1), WpdCameraSettingsPresses.Reread(),
        };
        Check.Equal(WpdCameraAgentProtocolV3.CameraSettingsActions.Count, presses.Select(press => press.Action).Distinct().Count());
        const string PressId = "d1d1d1d1d1d1d1d1d1d1d1d1d1d1d1d1";
        foreach (var press in presses)
        {
            var json = JsonNode.Parse(WpdCameraAgentProtocolV3Codec.CreateCameraSettingsPressRequest("wd-7300", PressId, press, Registered))!;
            var names = json["payload"]!.AsObject().Select(field => field.Key).ToList();
            var allowed = new[] { "press", "pressId", "action", "cameraAlias", "item", "entry", "seenPanelSerial", "seenViewSerial" };
            Check.True(names.All(allowed.Contains), $"{press.Action}: only the fields of the agreement are written.");
            Check.Equal(WpdCameraAgentProtocolV3.CameraSettingsActions[(int)press.Action], json["payload"]!["action"]!.GetValue<string>());
        }

        // A press whose fields are not those of its action, an unregistered camera, a list place past the longest list, an item
        // other than the five, a serial of 0: the client refuses to write it, with the code the Agent would answer.
        var pick = WpdCameraSettingsPresses.Pick("CAM-B", WpdV3CameraSettingsItem.Iso, 2, 1);
        Violates("UnexpectedField", () => WpdCameraAgentProtocolV3Codec.CreateCameraSettingsPressRequest("wd-7300", PressId, pick with { SeenViewSerial = 1 }, Registered));
        Violates("UnexpectedField", () => WpdCameraAgentProtocolV3Codec.CreateCameraSettingsPressRequest("wd-7300", PressId, pick with { Entry = null }, Registered));
        Violates("UnexpectedField", () => WpdCameraAgentProtocolV3Codec.CreateCameraSettingsPressRequest(
            "wd-7300", PressId, WpdCameraSettingsPresses.OpenPanel() with { CameraAlias = "CAM-B" }, Registered));
        Violates("UnknownCameraAlias", () => WpdCameraAgentProtocolV3Codec.CreateCameraSettingsPressRequest("wd-7300", PressId, pick with { CameraAlias = "CAM-C" }, Registered));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateCameraSettingsPressRequest(
            "wd-7300", PressId, pick with { Entry = WpdCameraAgentProtocolV3.MaximumCameraSettingsEntry + 1 }, Registered));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateCameraSettingsPressRequest("wd-7300", PressId, pick with { Entry = -1 }, Registered));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateCameraSettingsPressRequest(
            "wd-7300", PressId, pick with { Item = (WpdV3CameraSettingsItem)5 }, Registered));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateCameraSettingsPressRequest("wd-7300", PressId, pick with { SeenPanelSerial = 0 }, Registered));
        Violates("UnknownPress", () => WpdCameraAgentProtocolV3Codec.CreateCameraSettingsPressRequest(
            "wd-7300", PressId, pick with { Action = (WpdV3CameraSettingsAction)10 }, Registered));
        return Task.CompletedTask;
    }

    // A settings state broken in one place is a violation; one sentence may name a camera and be 512 bytes, not 513.
    public static Task BrokenCameraSettingsStatesAreViolationsAsync()
    {
        const string Sample = "camera-settings-confirming.response.json";
        Check.True(WpdCameraAgentProtocolV3Codec.DeserializeCameraSettingsResponse(Read(Sample), "wd-0901", Registered).Succeeded,
            "The confirming sample is read.");
        void Broken(string name, Action<JsonObject> edit) =>
            Check.Throws<HardwareProtocolViolationException>(() =>
                WpdCameraAgentProtocolV3Codec.DeserializeCameraSettingsResponse(Mutate(Sample, edit), "wd-0901", Registered));
        Broken("unknown step", root => Put(root, "step", "sending"));
        Broken("busy while confirming", root => Put(root, "busy", true));
        Broken("confirming without its confirmation", root => Put(root, "view.confirmation", false));
        Broken("seven controls", root => root["payload"]!["controls"]!.AsArray().RemoveAt(7));
        Broken("controls out of order", root => Put(root, "controls[0].control", "closePanel"));
        Broken("a value on a control", root => root["payload"]!["controls"]![0]!.AsObject()["value"] = 200);
        Broken("rows out of order", root => Put(root, "panel.rows[2].item", "shutterSpeed"));
        Broken("a third camera", root => root["payload"]!["panel"]!["rows"]![2]!["cameras"]!.AsArray().Add(
            root["payload"]!["panel"]!["rows"]![2]!["cameras"]![0]!.DeepClone()));
        Broken("cells out of order", root => Put(root, "panel.rows[2].cameras[0].alias", "CAM-B"));
        Broken("a value on a pickable row", root => Put(root, "panel.rows[2].cameras[0].value", "200"));
        Broken("a drop-down on a read-only row", root => Put(root, "panel.rows[0].cameras[0].selected", 0));
        Broken("same-as-A on a read-only row", root => Put(root, "panel.rows[0].sameAsA",
            root["payload"]!["panel"]!["rows"]![2]!["sameAsA"]!.DeepClone()));
        Broken("a shown entry outside the list", root => Put(root, "panel.rows[2].cameras[0].selected", 6));
        Broken("a value behind an entry", root => root["payload"]!["panel"]!["rows"]![2]!["cameras"]![0]!["entries"]![0]!.AsObject()["value"] = 64);
        Broken("a difference that is not a mark", root => Put(root, "panel.rows[2].difference", "!="));
        Broken("a panel serial of 0", root => Put(root, "panel.serial", 0));
        Broken("a view serial of 0", root => Put(root, "view.serial", 0));
        Broken("a time in the notice", root => Put(root, "notice", "12:30"));
        Broken("a path in a line", root => Put(root, "view.lines[0]", "C:/Users/a"));
        Broken("a time in the stop notice", root => Put(root, "stopNotice", "12:30"));
        Broken("a stop notice that is not a string", root => Put(root, "stopNotice", 1));
        Broken("no stop notice field", root => Drop(root, "stopNotice"));
        Broken("a sentence of 513 bytes", root => Put(root, "notice", new string('\u3042', 171)));
        Broken("a stop sentence of 513 bytes", root => Put(root, "stopNotice", new string('\u3042', 171)));
        Broken("an empty offer", root => Put(root, "offer", string.Empty));
        Check.True(WpdCameraAgentProtocolV3Codec.DeserializeCameraSettingsResponse(
            Mutate(Sample, root => Put(root, "notice", new string('\u3042', 170) + "aa")), "wd-0901", Registered).Succeeded,
            "A sentence of 512 bytes is read.");
        Check.True(WpdCameraAgentProtocolV3Codec.DeserializeCameraSettingsResponse(
            Mutate(Sample, root =>
            {
                Put(root, "notice", new string('\u3042', 170) + "aa");
                Put(root, "stopNotice", new string('\u3042', 170) + "aa");
            }), "wd-0901", Registered).Succeeded,
            "A line and a stop sentence of 512 bytes each are read, one in each field.");
        var state = WpdCameraAgentProtocolV3Codec.DeserializeCameraSettingsResponse(Read(Sample), "wd-0901", Registered).Value!;
        Check.Equal(string.Empty, state.StopNotice);
        // The panel that opens while a mismatch of a copy holds the capture and a record is damaged: the line and the stop sentence
        // are two fields, and both are read whole (joined with a space they would be over 512 bytes, 575, each alone is not).
        var held = WpdCameraAgentProtocolV3Codec.DeserializeCameraSettingsResponse(
            Read("camera-settings-panel-opened-held.response.json"), "wd-0901", Registered).Value!;
        var utf8 = System.Text.Encoding.UTF8;
        Check.True(held.CaptureHeld && held.Notice.Length != 0 && held.StopNotice.Length != 0, "The held sample carries the line and the stop sentence.");
        Check.True(utf8.GetByteCount(held.Notice) <= 512 && utf8.GetByteCount(held.StopNotice) <= 512, "Each of the two is at most 512 bytes.");
        Check.Equal(575, utf8.GetByteCount(held.Notice) + 1 + utf8.GetByteCount(held.StopNotice));
        Check.True(state.Panel!.Headers[1].StartsWith("CAM-A", StringComparison.Ordinal), "A sentence of the panel names the camera.");
        Check.Equal(state.View!.Serial, WpdCameraSettingsPresses.Of(WpdV3CameraSettingsControl.ConfirmWrite, state).SeenViewSerial!.Value);
        return Task.CompletedTask;
    }

    // ---- the seam view (optional, #351, #418) ---------------------------------------------------------

    private const string SeamViewAvailable = "seam-view-available.response.json";
    private const string SeamViewUnavailable = "seam-view-unavailable.response.json";
    private const string SeamViewAbsent = "seam-view-absent.response.json";

    // The section `seamView` of the index: the tables, then every sample read (and every request written) by the codec. An Agent
    // without the seam view refuses the operation as unknown, which the client reads as a refusal. The operation has no press.
    public static Task SeamViewSamplesAreReadAndWrittenAsync()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var section = document.RootElement.GetProperty("seamView");
        Check.Equal(WpdCameraAgentProtocolV3.Operations.SeamView, section.GetProperty("operation").GetString()!);
        Check.Equal(WpdCameraAgentProtocolV3.ResultCodes.SeamView, section.GetProperty("resultCode").GetString()!);
        Check.SequenceEqual(WpdCameraAgentProtocolV3.SeamCropSlots, IndexList(section, "slots"));
        AssertEnumFollows<WpdV3SeamCropSlot>(WpdCameraAgentProtocolV3.SeamCropSlots);
        Check.Equal(WpdCameraAgentProtocolV3.MaximumSeamViewDimension, section.GetProperty("limits").GetProperty("maxDimension").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.SeamViewCropCount, section.GetProperty("limits").GetProperty("cropCount").GetInt32());
        Check.False(Enum.GetNames<WpdV3Press>().Contains("SeamView"), "The seam view has no press.");
        Check.False(LoadCases().Any(sample => sample.Id.StartsWith("seam-view", StringComparison.Ordinal)),
            "The seam view samples are not among the counted cases.");

        var cases = 0;
        var accepts = 0;
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            cases++;
            var id = item.GetProperty("id").GetString()!;
            var accept = item.GetProperty("kind").GetString() == "accept";
            accepts += accept ? 1 : 0;
            var requestFile = item.GetProperty("request").GetString()!;
            var requestId = RequestIdOf(requestFile);
            if (Node(requestFile)["payload"]!.AsObject().Count == 0)
            {
                Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateSeamViewRequest(requestId));
            }

            var reply = WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(Read(item.GetProperty("response").GetString()!), requestId);
            Check.True(reply.Succeeded == accept, $"{id}: read as an {(accept ? "acceptance" : "refusal")}.");
            if (!accept)
            {
                Check.Equal(item.GetProperty("resultCode").GetString()!, reply.Refusal!.ResultCode);
            }
        }

        Check.Equal(5, cases);
        Check.Equal(3, accepts);

        // The available sample, field for field: nothing is made or judged on this side.
        var expected = Node(SeamViewAvailable)["payload"]!.AsObject();
        var view = WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(Read(SeamViewAvailable), "wd-0901").Value!;
        Check.True(view.Present, "The picture is present.");
        Check.Equal(expected["runId"]!.GetValue<string>(), view.RunId);
        Check.Equal(expected["jpegSha256"]!.GetValue<string>(), view.JpegSha256);
        Check.Equal(2400, view.Width);
        Check.Equal(1800, view.Height);
        Check.True(view.Seam.Available && view.Seam.Reason.Length == 0, "The seam is available and has no reason.");
        Check.Equal(1203, view.Seam.Column);
        Check.Equal(1203.5, view.Seam.Point!.X);
        Check.Equal(900.0, view.Seam.Point.Y);
        Check.Equal(WpdCameraAgentProtocolV3.SeamViewCropCount, view.Seam.Crops.Count);
        for (var index = 0; index < view.Seam.Crops.Count; index++)
        {
            var crop = view.Seam.Crops[index];
            var written = expected["seam"]!["crops"]![index]!;
            Check.Equal((WpdV3SeamCropSlot)index, crop.Slot);
            Check.Equal(WpdCameraAgentProtocolV3.SeamCropSlots[index], written["slot"]!.GetValue<string>());
            Check.Equal(written["left"]!.GetValue<int>(), crop.Left);
            Check.Equal(written["top"]!.GetValue<int>(), crop.Top);
            Check.Equal(written["width"]!.GetValue<int>(), crop.Width);
            Check.Equal(written["height"]!.GetValue<int>(), crop.Height);
            Check.Equal(written["seamIndex"]!.GetValue<int>(), crop.SeamIndex);
            Check.Equal(written["label"]!.GetValue<string>(), crop.Label);
        }

        Check.Equal(481, view.Cell.Width);
        Check.Equal(640, view.Cell.Height);
        Check.Equal(8, view.Cell.Gap);
        Check.Equal(expected["title"]!.GetValue<string>(), view.Title);
        Check.SequenceEqual(expected["help"]!.AsArray().Select(line => line!.GetValue<string>()), view.Help);
        Check.SequenceEqual(expected["summary"]!.AsArray().Select(line => line!.GetValue<string>()), view.Summary);
        Check.SequenceEqual(expected["lines"]!.AsArray().Select(line => line!.GetValue<string>()), view.Lines);
        Check.True(view.Lines.Count == 5 && view.Lines[1].Length == 0 && view.Lines[2].Length == 0, "An empty line of the numbers panel is a line.");
        var labels = expected["labels"]!;
        Check.Equal(labels["open"]!.GetValue<string>(), view.Labels!.Open);
        Check.Equal(labels["fit"]!.GetValue<string>(), view.Labels.Fit);
        Check.Equal(labels["actual"]!.GetValue<string>(), view.Labels.Actual);
        Check.Equal(labels["twice"]!.GetValue<string>(), view.Labels.Twice);
        Check.Equal(labels["toSeam"]!.GetValue<string>(), view.Labels.ToSeam);
        Check.Equal(labels["seamShow"]!.GetValue<string>(), view.Labels.SeamShow);
        Check.Equal(labels["seamHide"]!.GetValue<string>(), view.Labels.SeamHide);
        Check.Equal(labels["crops"]!.GetValue<string>(), view.Labels.Crops);
        Check.Equal(labels["cropsBack"]!.GetValue<string>(), view.Labels.CropsBack);
        var notices = expected["notices"]!;
        Check.Equal(notices["initial"]!.GetValue<string>(), view.Notices!.Initial);
        Check.Equal(notices["seamShown"]!.GetValue<string>(), view.Notices.SeamShown);
        Check.Equal(notices["seamHidden"]!.GetValue<string>(), view.Notices.SeamHidden);
        Check.Equal(notices["cropsShown"]!.GetValue<string>(), view.Notices.CropsShown);
        Check.Equal(notices["cropsBack"]!.GetValue<string>(), view.Notices.CropsBack);
        Check.Equal(notices["cropsUnavailable"]!.GetValue<string>(), view.Notices.CropsUnavailable);

        // A seam that is not one column: the picture and the words stay, the seam says why it is not there.
        var unavailable = WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(Read(SeamViewUnavailable), "wd-0901").Value!;
        Check.True(unavailable.Present && !unavailable.Seam.Available && unavailable.Seam.Crops.Count == 0 && unavailable.Seam.Point is null,
            "An unavailable seam has no column, point or crop.");
        Check.Equal(unavailable.Notices!.CropsUnavailable, unavailable.Seam.Reason);
        Check.Equal(2400, unavailable.Width);

        // No picture: the one field, and nothing else is carried.
        var absent = WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(Read(SeamViewAbsent), "wd-0901").Value!;
        Check.True(!absent.Present && absent.Labels is null && absent.Notices is null && absent.Lines.Count == 0 && !absent.Seam.Available,
            "An answer without a picture carries nothing.");

        // The operation takes no field: the request is the one the sample shows, and an answer to another request is not its answer.
        Check.Equal(
            "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v3\",\"simulation\":false,\"marker\":\"WpdDual\",\"requestId\":\"wd-7400\",\"operation\":\"seamView\",\"payload\":{}}",
            WpdCameraAgentProtocolV3Codec.CreateSeamViewRequest("wd-7400"));
        Check.Throws<HardwareProtocolViolationException>(
            () => WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(Read(SeamViewAvailable), "wd-0902"));
        Check.Throws<HardwareProtocolViolationException>(
            () => WpdCameraAgentProtocolV3Codec.DeserializeCameraSettingsResponse(Read(SeamViewAvailable), "wd-0901", Registered));
        Check.Throws<HardwareProtocolViolationException>(
            () => WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(Read("camera-settings-confirming.response.json"), "wd-0901"));

        // The refusals this operation reads are the codes of the request's form, UnsupportedOperation and the Agent's failure.
        foreach (var code in new[] { "RequestTooLarge", "MalformedEnvelope", "UnexpectedField", "InvalidFieldType", "WpdDualProtocolRequired",
            "InvalidRequestId", "UnsupportedOperation", "AgentFailure" })
        {
            var refusal = WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(
                Mutate("seam-view-unsupported.response.json", root =>
                {
                    root["resultCode"] = code;
                    root["payload"]!["detail"] = WpdCameraAgentProtocolV3.RefusalDetails[code];
                }), "wd-0901");
            Check.True(!refusal.Succeeded && refusal.Refusal!.ResultCode == code, $"{code}: read as a refusal of the seam view.");
        }

        foreach (var code in new[] { "UnknownPress", "UnknownCameraAlias", "PressAlreadySeen", "LiveViewFrameUnavailable", "CompositeFrameUnavailable" })
        {
            Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(
                Mutate("seam-view-unsupported.response.json", root =>
                {
                    root["resultCode"] = code;
                    root["payload"]!["detail"] = WpdCameraAgentProtocolV3.RefusalDetails[code];
                }), "wd-0901"));
        }

        return Task.CompletedTask;
    }

    // The point of the go-to-seam command in the forms the Agent writes. The agreement's pixel measure is a whole number of up to nine digits
    // without a leading zero, with up to six decimals (the grammar the Agent's writer and its reader hold alike); the C++ capture writes a whole
    // value as "900" and a fractional one as "1200.5", the shared measure writer as "900.0". All of them are read as the number they say.
    public static Task SeamViewPointIsReadInTheFormsTheAgentWritesAsync()
    {
        var forms = new (string Lexeme, double Value)[]
        {
            ("900", 900.0), ("900.0", 900.0), ("1200.5", 1200.5), ("0", 0.0), ("0.0", 0.0), ("0.000001", 0.000001),
            ("999999999", 999999999.0), ("999999999.999999", 999999999.999999), ("10", 10.0), ("100.25", 100.25),
        };
        foreach (var (lexeme, value) in forms)
        {
            var view = WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(Mutate(SeamViewAvailable, root =>
            {
                Put(root, "seam.point.x", JsonNode.Parse(lexeme));
                Put(root, "seam.point.y", JsonNode.Parse(lexeme));
            }), "wd-0901").Value!;
            Check.True(view.Seam.Point is { } point && point.X == value && point.Y == value, $"The point {lexeme} is read as {value}.");
        }

        foreach (var lexeme in new[] { "1000000000", "0.1234567", "1E3", "1e3", "-0", "-1" })
        {
            Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(
                Mutate(SeamViewAvailable, root => Put(root, "seam.point.x", JsonNode.Parse(lexeme))), "wd-0901"));
        }

        return Task.CompletedTask;
    }

    // A seam view answer broken in one place is a violation; a sentence of 512 bytes, a picture of the largest side and a gap of 0 are not.
    public static Task BrokenSeamViewAnswersAreViolationsAsync()
    {
        void Broken(string sample, string name, Action<JsonObject> edit) =>
            Check.Throws<HardwareProtocolViolationException>(() =>
                WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(Mutate(sample, edit), "wd-0901"));
        var text512 = new string('\u3042', 170) + "aa";
        JsonObject Seam(JsonObject root) => root["payload"]!["seam"]!.AsObject();
        JsonArray CropList(JsonObject root) => root["payload"]!["seam"]!["crops"]!.AsArray();

        // The fields of the answer.
        Broken(SeamViewAvailable, "present as text", root => Put(root, "present", "true"));
        Broken(SeamViewAvailable, "an extra field", root => root["payload"]!.AsObject()["extra"] = 1);
        Broken(SeamViewAvailable, "a field of the settings", root => root["payload"]!.AsObject()["notice"] = "x");
        foreach (var key in new[] { "runId", "jpegSha256", "width", "height", "seam", "cell", "title", "help", "summary", "lines", "labels", "notices" })
        {
            Broken(SeamViewAvailable, $"no {key}", root => Drop(root, key));
        }

        Broken(SeamViewAbsent, "a picture field after present false", root => root["payload"]!.AsObject()["runId"] = "run-1-1");
        Broken(SeamViewAbsent, "present true and nothing else", root => Put(root, "present", true));
        Check.True(WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(Read(SeamViewAbsent), "wd-0901").Succeeded, "An answer without a picture is read.");

        // The picture's identity and size.
        Broken(SeamViewAvailable, "a run id without its second part", root => Put(root, "runId", "run-1"));
        Broken(SeamViewAvailable, "a run id of another form", root => Put(root, "runId", "11-1"));
        Broken(SeamViewAvailable, "a digest of 63 characters", root => Put(root, "jpegSha256", new string('a', 63)));
        Broken(SeamViewAvailable, "a digest that is not hexadecimal", root => Put(root, "jpegSha256", new string('g', 64)));
        Broken(SeamViewAvailable, "a width of 0", root => Put(root, "width", 0));
        Broken(SeamViewAvailable, "a width past the limit", root => Put(root, "width", 65536));
        Broken(SeamViewAvailable, "a fraction width", root => Put(root, "width", 2400.5));
        Broken(SeamViewAvailable, "a negative width", root => Put(root, "width", -1));
        Broken(SeamViewAvailable, "a width as text", root => Put(root, "width", "2400"));
        Broken(SeamViewAvailable, "a height of 0", root => Put(root, "height", 0));
        Broken(SeamViewAvailable, "a height past the limit", root => Put(root, "height", 65536));
        Broken(SeamViewAvailable, "a cell width of 0", root => Put(root, "cell.width", 0));
        Broken(SeamViewAvailable, "a cell height past the limit", root => Put(root, "cell.height", 65536));
        Broken(SeamViewAvailable, "a gap past the limit", root => Put(root, "cell.gap", 65536));
        Broken(SeamViewAvailable, "a negative gap", root => Put(root, "cell.gap", -1));
        Broken(SeamViewAvailable, "a cell without its gap", root => Drop(root, "cell.gap"));
        Check.True(WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(
            Mutate(SeamViewAvailable, root =>
            {
                Put(root, "cell.gap", 0);
                Put(root, "width", 65535);
                Put(root, "height", 65535);
            }), "wd-0901").Succeeded, "A gap of 0 and a picture of the largest side are read.");

        // The seam: its column, its point and its three crops, inside the picture and in order.
        Broken(SeamViewAvailable, "a column at the width", root => Put(root, "seam.column", 2400));
        Broken(SeamViewAvailable, "a negative column", root => Put(root, "seam.column", -1));
        Broken(SeamViewAvailable, "a negative point", root => Put(root, "seam.point.x", -1.5));
        Broken(SeamViewAvailable, "a point of ten whole digits", root => Put(root, "seam.point.x", 1234567890.5));
        Broken(SeamViewAvailable, "a point of seven fraction digits", root => Put(root, "seam.point.y", 0.1234567));
        Broken(SeamViewAvailable, "a point with an exponent", root => Put(root, "seam.point.x", JsonNode.Parse("1e3")));
        Broken(SeamViewAvailable, "a point that is text", root => Put(root, "seam.point.y", "900.0"));
        Broken(SeamViewAvailable, "a point with a third coordinate", root => root["payload"]!["seam"]!["point"]!.AsObject()["z"] = 0);
        Broken(SeamViewAvailable, "two crops", root => CropList(root).RemoveAt(2));
        Broken(SeamViewAvailable, "four crops", root => CropList(root).Add(CropList(root)[0]!.DeepClone()));
        Broken(SeamViewAvailable, "crops out of order", root => Put(root, "seam.crops[0].slot", "middle"));
        Broken(SeamViewAvailable, "a slot that is not known", root => Put(root, "seam.crops[0].slot", "left"));
        Broken(SeamViewAvailable, "a slot in another case", root => Put(root, "seam.crops[0].slot", "Top"));
        Broken(SeamViewAvailable, "a crop past the right edge", root => Put(root, "seam.crops[0].left", 2000));
        Broken(SeamViewAvailable, "a crop past the bottom edge", root => Put(root, "seam.crops[2].top", 1500));
        Broken(SeamViewAvailable, "a crop of width 0", root => Put(root, "seam.crops[1].width", 0));
        Broken(SeamViewAvailable, "a crop of height 0", root => Put(root, "seam.crops[1].height", 0));
        Broken(SeamViewAvailable, "a crop wider than the picture", root => Put(root, "seam.crops[1].width", 2401));
        Broken(SeamViewAvailable, "a seam index at the crop width", root => Put(root, "seam.crops[0].seamIndex", 481));
        Broken(SeamViewAvailable, "a negative seam index", root => Put(root, "seam.crops[0].seamIndex", -1));
        Broken(SeamViewAvailable, "a crop with a value", root => CropList(root)[0]!.AsObject()["value"] = 1);
        Broken(SeamViewAvailable, "an empty crop label", root => Put(root, "seam.crops[0].label", string.Empty));
        Broken(SeamViewAvailable, "a time in a crop label", root => Put(root, "seam.crops[0].label", "12:30"));
        Broken(SeamViewAvailable, "a camera in a crop label", root => Put(root, "seam.crops[0].label", "CAM-A top"));
        Broken(SeamViewAvailable, "a reason on an available seam", root => Seam(root)["reason"] = "x");
        Broken(SeamViewAvailable, "an available seam without crops", root => Drop(root, "seam.crops"));
        Broken(SeamViewAvailable, "the seam is null", root => Put(root, "seam", null));
        Broken(SeamViewUnavailable, "an unavailable seam without its reason", root => Put(root, "seam.reason", string.Empty));
        Broken(SeamViewUnavailable, "an unavailable seam with a column", root => Seam(root)["column"] = 5);
        Broken(SeamViewUnavailable, "an unavailable seam with crops", root => Seam(root)["crops"] = new JsonArray());
        Broken(SeamViewUnavailable, "a reason that is not text", root => Put(root, "seam.reason", 1));
        Broken(SeamViewUnavailable, "an unavailable seam without its availability", root => Drop(root, "seam.available"));
        Broken(SeamViewUnavailable, "a camera in the reason", root => Put(root, "seam.reason", "CAM-B"));

        // The sentences.
        Broken(SeamViewAvailable, "a path in the title", root => Put(root, "title", "C:/Users/a"));
        Broken(SeamViewAvailable, "an empty title", root => Put(root, "title", string.Empty));
        Broken(SeamViewAvailable, "a title of 513 bytes", root => Put(root, "title", new string('\u3042', 171)));
        Broken(SeamViewAvailable, "a camera in the title", root => Put(root, "title", "CAM-B"));
        foreach (var list in new[] { "help", "summary", "lines" })
        {
            Broken(SeamViewAvailable, $"seventeen {list}", root =>
            {
                var values = root["payload"]![list]!.AsArray();
                while (values.Count <= WpdCameraAgentProtocolV3.MaximumCompositeRows)
                {
                    values.Add("x");
                }
            });
            Broken(SeamViewAvailable, $"a number in {list}", root => root["payload"]![list]!.AsArray().Add(1));
        }

        Broken(SeamViewAvailable, "an empty help line", root => Put(root, "help[0]", string.Empty));
        Broken(SeamViewAvailable, "an empty summary line", root => Put(root, "summary[0]", string.Empty));
        Broken(SeamViewAvailable, "a time in a numbers line", root => Put(root, "lines[0]", "12:30"));
        Broken(SeamViewAvailable, "a camera in a numbers line", root => Put(root, "lines[0]", "CAM-A"));
        Broken(SeamViewAvailable, "a numbers line of 513 bytes", root => Put(root, "lines[0]", new string('\u3042', 171)));
        Broken(SeamViewAvailable, "the lines are not a list", root => Put(root, "lines", "x"));
        Broken(SeamViewAvailable, "the help is null", root => Put(root, "help", null));
        foreach (var key in new[] { "open", "fit", "actual", "twice", "toSeam", "seamShow", "seamHide", "crops", "cropsBack" })
        {
            Broken(SeamViewAvailable, $"no label {key}", root => Drop(root, $"labels.{key}"));
            Broken(SeamViewAvailable, $"an empty label {key}", root => Put(root, $"labels.{key}", string.Empty));
        }

        Broken(SeamViewAvailable, "a label under another name", root =>
        {
            Drop(root, "labels.twice");
            Put(root, "labels.double", "200%");
        });
        Broken(SeamViewAvailable, "a label of 513 bytes", root => Put(root, "labels.fit", new string('\u3042', 171)));
        foreach (var key in new[] { "initial", "seamShown", "seamHidden", "cropsShown", "cropsBack", "cropsUnavailable" })
        {
            Broken(SeamViewAvailable, $"no notice {key}", root => Drop(root, $"notices.{key}"));
            Broken(SeamViewAvailable, $"an empty notice {key}", root => Put(root, $"notices.{key}", string.Empty));
        }

        Broken(SeamViewAvailable, "a notice that is not text", root => Put(root, "notices.initial", 1));
        Broken(SeamViewAvailable, "a notice with a date", root => Put(root, "notices.initial", "2026/12/07 saved"));

        // The limits are inclusive: a sentence of 512 bytes everywhere and a list of 16 are read.
        var largest = WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(
            Mutate(SeamViewAvailable, root =>
            {
                Put(root, "title", text512);
                Put(root, "labels.fit", text512);
                Put(root, "notices.initial", text512);
                Put(root, "seam.crops[0].label", text512);
                foreach (var list in new[] { "help", "summary", "lines" })
                {
                    var values = root["payload"]![list]!.AsArray();
                    values.Clear();
                    for (var index = 0; index < WpdCameraAgentProtocolV3.MaximumCompositeRows; index++)
                    {
                        values.Add(text512);
                    }
                }

                Put(root, "lines[3]", string.Empty);
            }), "wd-0901");
        Check.True(largest.Succeeded, "The largest sentences and lists are read.");
        Check.True(largest.Value!.Help.Count == 16 && largest.Value.Lines.Count == 16 && largest.Value.Lines[3].Length == 0,
            "The lists are of the largest size and an empty line is a line.");
        return Task.CompletedTask;
    }

    private static void AssertEnumFollows<T>(IReadOnlyList<string> wire)
        where T : struct, Enum
    {
        var names = Enum.GetNames<T>();
        Check.Equal(wire.Count, names.Length);
        for (var index = 0; index < wire.Count; index++)
        {
            Check.Equal(
                wire[index].Replace("-", string.Empty, StringComparison.Ordinal).ToLowerInvariant(),
                names[index].ToLowerInvariant());
        }
    }

    // ---- samples ----------------------------------------------------------------------------------

    public static Task AcceptedSamplesAsync()
    {
        var cases = LoadCases();
        var accepted = cases.Where(sample => sample.Accept).ToList();
        Check.Equal(48, accepted.Count);
        Check.Equal(31, accepted.Count(sample => sample.Operation == "state"));

        byte[]? frameJpeg = null;
        byte[]? compositeJpeg = null;
        foreach (var sample in accepted)
        {
            // The request this client writes is the sample, byte for byte (the sample without its indentation).
            Check.Equal(Compact(Read(sample.RequestFile)), Create(sample.RequestFile, Registered));

            var requestId = RequestIdOf(sample.RequestFile);
            var json = Read(sample.Response);
            switch (sample.Operation)
            {
                case "hello":
                {
                    var reply = WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(json, requestId);
                    Check.True(reply.Succeeded, $"{sample.Id}: hello must be accepted.");
                    var hello = reply.Value!;
                    var expected = Node(sample.Response)["payload"]!.AsObject();
                    Check.Equal(WpdCameraAgentProtocolV3.Stage, hello.Stage);
                    Check.SequenceEqual(Registered, hello.Cameras);
                    Check.SequenceEqual(WpdCameraAgentProtocolV3.PressNames.Required, hello.Presses);
                    Check.SequenceEqual(new[] { "CAM-B" }, hello.MovableCameras);
                    Check.Equal(3, hello.Sizes.Count);
                    Check.Equal(WpdV3StepSize.Fine, hello.Sizes[0].Size);
                    Check.Equal(WpdV3StepSize.Coarse, hello.Sizes[1].Size);
                    Check.Equal(WpdV3StepSize.Pixel, hello.Sizes[2].Size);
                    for (var index = 0; index < 3; index++)
                    {
                        // The amounts are shown as the Agent wrote them.
                        Check.Equal(expected["stepPosition"]!["sizes"]![index]!["text"]!.GetValue<string>(), hello.Sizes[index].Text);
                    }

                    Check.SequenceEqual(WpdCameraAgentProtocolV3.PressNotAllowedCodes, hello.PressRefusals.Select(row => row.Code));
                    for (var index = 0; index < hello.PressRefusals.Count; index++)
                    {
                        // The sentences of the refusal table are shown as the Agent wrote them.
                        Check.Equal(expected["pressRefusals"]![index]!["text"]!.GetValue<string>(), hello.PressRefusals[index].Text);
                    }

                    break;
                }

                case "state":
                {
                    var reply = WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(json, requestId, Registered);
                    Check.True(reply.Succeeded, $"{sample.Id}: state must be accepted.");
                    CheckState(sample.Id, reply.Value!, Node(sample.Response)["payload"]!.AsObject());
                    break;
                }

                case "press":
                {
                    var sent = SentOf(sample.RequestFile);
                    var reply = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(json, requestId, sent, Hello());
                    Check.True(reply.Succeeded, $"{sample.Id}: the press must be accepted.");
                    Check.Equal(sent.Press, reply.Value!.Press);
                    Check.Equal(sent.PressId, reply.Value.PressId);
                    break;
                }

                case "frame":
                {
                    var alias = Node(sample.RequestFile)["payload"]!["cameraAlias"]!.GetValue<string>();
                    var reply = WpdCameraAgentProtocolV3Codec.DeserializeFrameResponse(json, requestId, alias, Registered);
                    Check.True(reply.Succeeded, $"{sample.Id}: the frame must be accepted.");
                    var expected = Node(sample.Response)["payload"]!.AsObject();
                    var frame = reply.Value!;
                    Check.Equal(expected["frameBytes"]!.GetValue<int>(), frame.Jpeg.Length);
                    Check.Equal(expected["frameNumber"]!.GetValue<int>(), frame.FrameNumber);
                    frameJpeg = frame.Jpeg;
                    break;
                }

                case "compositeFrame":
                {
                    var reply = WpdCameraAgentProtocolV3Codec.DeserializeCompositeFrameResponse(json, requestId);
                    Check.True(reply.Succeeded, $"{sample.Id}: the composite frame must be accepted.");
                    var expected = Node(sample.Response)["payload"]!.AsObject();
                    var composite = reply.Value!;
                    Check.Equal(expected["frameBytes"]!.GetValue<int>(), composite.Jpeg.Length);
                    Check.Equal(expected["frameNumber"]!.GetValue<int>(), composite.FrameNumber);
                    Check.Equal(expected["placementSerial"]!.GetValue<int>(), composite.PlacementSerial);
                    Check.Equal(16, composite.SeamColumn);
                    compositeJpeg = composite.Jpeg;
                    break;
                }

                default:
                    throw new InvalidOperationException($"{sample.Id}: unknown operation in the sample index.");
            }

            Console.WriteLine($"  wpd-v3-case {sample.Id}: accepted");
        }

        Check.True(frameJpeg is not null && compositeJpeg is not null && frameJpeg.SequenceEqual(compositeJpeg),
            "The frame sample and the composite frame sample hold the same picture.");
        return Task.CompletedTask;
    }

    // What was read is what was said: the values that the screen and the record will use, against the sample.
    private static void CheckState(string id, WpdV3StateResult state, JsonObject expected)
    {
        Check.SequenceEqual(Registered, state.Cameras.Select(camera => camera.Alias));
        Check.SequenceEqual(Registered, state.Level.Select(entry => entry.Alias));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.PressNames.Required, state.Presses.Select(press => press.Press.ToString()));

        var presses = expected["presses"]!.AsArray();
        for (var index = 0; index < presses.Count; index++)
        {
            Check.Equal(presses[index]!["allowed"]!.GetValue<bool>(), state.Presses[index].Allowed);
            Check.Equal(presses[index]!["reason"]!.GetValue<string>(), state.Presses[index].Reason);
        }

        var composite = expected["composite"]!.AsObject();
        Check.Equal(composite["frameNumber"]!.GetValue<int>(), state.Composite.FrameNumber);
        Check.Equal("unconfirmed", state.Composite.Rows[0].Kind);
        for (var index = 0; index < state.Composite.Rows.Count; index++)
        {
            Check.Equal(composite["rows"]![index]!["text"]!.GetValue<string>(), state.Composite.Rows[index].Text);
        }

        var placement = expected["placement"]!.AsObject();
        Check.Equal(placement["source"]!.GetValue<string>(), WpdCameraAgentProtocolV3.PlacementSources[(int)state.Placement.Source]);
        Check.Equal(placement["serial"]!.GetValue<int>(), state.Placement.Serial);

        var level = expected["level"]!.AsArray();
        for (var index = 0; index < level.Count; index++)
        {
            var tilt = level[index]!["photoTilt"]!;
            Check.Equal(level[index]!["text"]!.GetValue<string>(), state.Level[index].Text);
            Check.Equal(tilt["state"]!.GetValue<string>(), WpdCameraAgentProtocolV3.PhotoTiltStates[(int)state.Level[index].PhotoTilt.State]);
            Check.Equal(tilt["figure"]!.GetValue<string>(), WpdCameraAgentProtocolV3.PhotoTiltFigures[(int)state.Level[index].PhotoTilt.Figure]);
            Check.Equal(tilt["old"]!.GetValue<bool>(), state.Level[index].PhotoTilt.Old);
            Check.SequenceEqual(
                tilt["text"]!.AsArray().Select(line => line!.GetValue<string>()),
                state.Level[index].PhotoTilt.Text);
        }

        var capture = expected["capture"]!.AsObject();
        Check.Equal(capture["status"]!.GetValue<string>(), WpdCameraAgentProtocolV3.CaptureStatuses[(int)state.Capture.Status]);
        Check.Equal(capture["allowed"]!["code"]!.GetValue<string>(), state.Capture.Allowed.Code);
        Check.Equal(capture["allowed"]!["allowed"]!.GetValue<bool>(), state.Capture.Allowed.Allowed);
        Check.Equal(capture["result"] is null, state.Capture.Result is null);
        if (capture["result"] is JsonObject result && state.Capture.Result is { } read)
        {
            Check.Equal(result["runId"]!.GetValue<string>(), read.RunId);
            Check.Equal(result["kind"]!.GetValue<string>(), WpdCameraAgentProtocolV3.ResultKinds[(int)read.Kind]);
            Check.Equal(result["cameraSide"]!.GetValue<string>(), WpdCameraAgentProtocolV3.CameraSides[(int)read.CameraSide]);
            Check.SequenceEqual(
                result["choices"]!.AsArray().Select(choice => choice!.GetValue<string>()),
                read.Choices.Select(choice => WpdCameraAgentProtocolV3.Choices[(int)choice]));
            Check.SequenceEqual(
                result["warnings"]!.AsArray().Select(warning => warning!["code"]!.GetValue<string>()),
                read.Warnings.Select(warning => warning.Code));
            Check.SequenceEqual(
                result["warnings"]!.AsArray().Select(warning => warning!["text"]!.GetValue<string>()),
                read.Warnings.Select(warning => warning.Text));
            Check.SequenceEqual(
                result["rows"]!.AsArray().Select(row => row!["text"]!.GetValue<string>()),
                read.Rows.Select(row => row.Text));
            Check.Equal(result["images"]!.AsArray().Count, read.Images.Count);
            Check.Equal(result["record"]!["photoCorrection"]!.GetValue<string>(), read.Record.PhotoCorrection);
            Check.Equal(result["record"]!["overLine"]!.GetValue<bool>(), read.Record.OverLine);
            Check.Equal(result["record"]!["pastDeadline"]!.GetValue<bool>(), read.Record.PastDeadline);
            Check.Equal(result["record"]!["gate"] is null, read.Record.Gate is null);
            if (read.Record.Gate is { } gate)
            {
                Check.Equal(result["record"]!["gate"]!["maxPx"] is null, gate.MaxPx is null);
            }
        }

        var holds = expected["holds"]!.AsArray();
        Check.Equal(holds.Count, state.Holds.Count);
        for (var index = 0; index < holds.Count; index++)
        {
            Check.Equal(holds[index]!["holdSerial"]!.GetValue<int>(), state.Holds[index].HoldSerial);
            Check.Equal(holds[index]!["alias"]?.GetValue<string>(), state.Holds[index].Alias);
            Check.Equal(holds[index]!["kind"]!.GetValue<string>(), WpdCameraAgentProtocolV3.HoldKinds[(int)state.Holds[index].Kind]);
            Check.Equal(holds[index]!["action"]!.GetValue<string>(), state.Holds[index].Action);
            Check.Equal(holds[index]!["rows"]!.AsArray().Count, state.Holds[index].Rows.Count);
            Check.Equal(holds[index]!["resultRows"]!.AsArray().Count, state.Holds[index].ResultRows.Count);
            Check.Equal(holds[index]!["confirm"]!["accept"]!.GetValue<string>(), state.Holds[index].Confirm.Accept);
        }

        Check.Equal(expected["holdsReadable"]!.GetValue<bool>(), state.HoldsReadable);

        var settings = expected["settings"]!.AsObject();
        Check.Equal(settings["status"]!.GetValue<string>(), WpdCameraAgentProtocolV3.SettingsStatuses[(int)state.Settings.Status]);
        Check.Equal(settings["settingsSerial"]!.GetValue<int>(), state.Settings.SettingsSerial);
        Check.Equal(settings["action"]!.GetValue<string>(), state.Settings.Action);
    }

    public static Task RefusalSamplesAsync()
    {
        var cases = LoadCases();
        var refused = cases.Where(sample => sample.Kind == "refuse").ToList();
        Check.Equal(30, refused.Count);
        var hello = Hello();

        // The client can write these as sampled; it is the Agent that refuses them.
        string[] writtenAsSampled =
        [
            "refuse-capture-live-not-running",
            "refuse-capture-composite-not-ready",
            "refuse-capture-not-allowed-hold",
            "refuse-capture-record-unreadable",
            "refuse-capture-settings-write-hold",
            "refuse-capture-seen-serial-changed",
            "refuse-release-live-running",
            "refuse-release-capture-running",
            "refuse-release-hold-changed",
            "refuse-release-hold-not-found",
            "refuse-release-move-failed",
            "refuse-approve-settings-mismatch",
            "refuse-approve-serial-changed",
            "refuse-approve-no-settings",
            "refuse-return-no-manual-position",
            "refuse-auto-adjust-unavailable",
            "refuse-auto-adjust-live-not-running",
            "refuse-press-reuse",
        ];

        // The client has no way to write these: no such press, a missing, extra or mistyped field, a serial of 0,
        // another marker or schema, and no request over the limit.
        string[] cannotBeWritten =
        [
            "refuse-capture-missing-seen-serial",
            "refuse-capture-unknown-field",
            "refuse-release-missing-hold-serial",
            "refuse-release-hold-serial-type",
            "refuse-release-hold-serial-range",
            "refuse-approve-missing-settings-serial",
            "refuse-approve-settings-serial-range",
            "refuse-unknown-press",
            "refuse-wrong-marker",
            "refuse-v2-schema-hello",
            "refuse-v2-schema-capture",
            "refuse-too-large",
        ];

        foreach (var sample in refused)
        {
            var requestId = RequestIdOf(sample.RequestFile);
            var json = Read(sample.Response);

            // The answer the Agent gives is read as a typed refusal with the sample's code.
            var refusal = sample.Operation switch
            {
                "state" => WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(json, requestId, Registered).Refusal,
                "press" => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(json, requestId, SentOf(sample.RequestFile), hello).Refusal,
                _ => WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(json, requestId).Refusal,
            };
            Check.True(refusal is not null, $"{sample.Id}: the answer must be a refusal.");
            Check.Equal(sample.ResultCode, refusal!.ResultCode);
            Check.Equal(WpdCameraAgentProtocolV3.RefusalDetails[sample.ResultCode], refusal.Detail);

            var answer = Node(sample.Response)["payload"]!.AsObject();
            if (sample.ResultCode == "PressNotAllowed")
            {
                // The code of the answer, and the sentence of hello's table for it: nothing made by the client.
                var code = answer["code"]!.GetValue<string>();
                Check.Equal(code, refusal.Code!);
                Check.Equal(hello.PressRefusals.Single(row => row.Code == code).Text, refusal.Text!);
            }
            else
            {
                Check.True(refusal.Code is null && refusal.Text is null, $"{sample.Id}: only a PressNotAllowed answer has a code.");
            }

            // A refusal does not repeat anything the request carried.
            if (sample.SynthesisFrom is null)
            {
                var payload = Node(sample.RequestFile)["payload"]!.AsObject();
                foreach (var key in new[] { "cameraAlias", "direction", "size", "pressId" })
                {
                    if (payload[key] is JsonValue value && value.GetValueKind() == JsonValueKind.String)
                    {
                        var needle = "\"" + value.GetValue<string>() + "\"";
                        Check.False(json.Contains(needle, StringComparison.Ordinal), $"{sample.Id}: the refusal repeats the request's {key}.");
                    }
                }
            }

            if (writtenAsSampled.Contains(sample.Id))
            {
                Check.Equal(Compact(Read(sample.RequestFile)), Create(sample.RequestFile, Registered));
            }
            else if (!cannotBeWritten.Contains(sample.Id))
            {
                throw new InvalidOperationException($"{sample.Id}: no expectation for this refusal sample.");
            }

            Console.WriteLine($"  wpd-v3-case {sample.Id}: refused ({sample.ResultCode})");
        }

        // The requests the client has no way to write are refused before anything reaches the wire.
        var id = new string('c', 32);
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateReleaseCameraHoldRequest("r-1", id, 0));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateApproveCaptureSettingsRequest("r-1", id, 0));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateCapturePairRequest("r-1", id, -1));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateReturnToAutomaticRequest("r-1", id, -1));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateAutoAdjustRequest("r-1", id, -1));
        Violates("UnexpectedField", () => WpdCameraAgentProtocolV3Codec.CreatePressRequest("r-1", WpdV3Press.AutoAdjust, id));
        Violates("UnexpectedField", () => WpdCameraAgentProtocolV3Codec.CreatePressRequest("r-1", WpdV3Press.CapturePair, id));
        Violates("UnexpectedField", () => WpdCameraAgentProtocolV3Codec.CreatePressRequest("r-1", WpdV3Press.StepPosition, id));
        Violates("UnknownPress", () => WpdCameraAgentProtocolV3Codec.CreatePressRequest("r-1", (WpdV3Press)(-1), id));

        // The one refusal that answers with the id "rejected" (the Agent could not read the request).
        var tooLarge = refused.Single(sample => sample.Id == "refuse-too-large");
        Check.Equal("rejected", Node(tooLarge.Response)["requestId"]!.GetValue<string>());
        return Task.CompletedTask;
    }

    // ---- versions that do not match are not a broken agreement ------------------------------------

    public static Task AVersionThatDoesNotMatchIsReadAsOneAsync()
    {
        var readers = LoadCases().Where(sample => sample.Kind == "reader").ToList();
        Check.Equal(2, readers.Count);
        Check.SequenceEqual(
            new[] { "hello-stage-2-in-v3-envelope", "v2-envelope-refusal-read-as-version-mismatch" },
            readers.Select(sample => sample.Id));
        foreach (var sample in readers)
        {
            Check.Equal("versionMismatch", sample.ReaderVerdict!);
            var requestId = RequestIdOf(sample.RequestFile);
            var json = Read(sample.Response);

            // Both are thrown with the one code that a client reads, before its hello was accepted, as "not an Agent of
            // this agreement": the Agent is not called untrusted for it (that is the client's rule, tested there).
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(json, requestId));
            Console.WriteLine($"  wpd-v3-case {sample.Id}: read as a version mismatch");
        }

        // An answer in the v2 envelope that is not the refusal is read the same way: it is not a v3 answer.
        var v2Hello = Mutate("v2-codec-refuses-v3-hello.response.json", root => root["resultCode"] = "AgentHello");
        Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(v2Hello, "wd-0001"));

        // A v3 envelope with a stage that is not 3 is a version mismatch whatever else the payload holds.
        foreach (var stage in new[] { 0, 1, 2, 4, int.MaxValue })
        {
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(
                Mutate("hello.response.json", root => Put(root, "stage", stage)), "wd-0001"));
        }

        // A stage that is not a number is a broken field, not a version.
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(
            Mutate("hello.response.json", root => Put(root, "stage", "3")), "wd-0001"));
        return Task.CompletedTask;
    }

    // ---- the checks of the document, one at a time ------------------------------------------------

    // Each row breaks one check of the document's list of 14, in one sample, and the answer must be a violation with
    // the code the row names. The first column is the number of the check.
    private sealed record Break(int Check, string Sample, string Edit, string ErrorCode, Action<JsonObject> Apply);

    private static IEnumerable<Break> StateBreaks()
    {
        var holdFromPowerCycle = Copy("state-hold-power-cycle.response.json", "holds[0]");
        var groupHold = Copy("state-hold-records-missing.response.json", "holds[0]");
        var resultFromComposite = Copy("state-capture-composite.response.json", "capture.result");
        const string Bad = "InvalidPayload";
        yield return new(0, "state-live-ready", "focus targets the wrong body", Bad, root => Put(root, "focus[0].alias", "CAM-B"));
        yield return new(0, "state-live-ready", "a running focus still allows a press", Bad, root => Put(root, "focus[0].status", "running"));
        yield return new(0, "state-live-ready", "a focus press table disagrees with its cameras", Bad, root =>
        {
            Put(root, "presses[7].allowed", false);
            Put(root, "presses[7].reason", "準備中です");
        });

        // check 3: the capture permission is the CapturePair row of the presses
        yield return new(3, "state-live", "the permission has a reason while allowed", Bad, root => Put(root, "capture.allowed.reason", "x"));
        yield return new(3, "state-live", "the CapturePair row refuses while the permission allows", Bad, root =>
        {
            Put(root, "presses[3].allowed", false);
            Put(root, "presses[3].reason", "x");
        });
        yield return new(3, "state-live", "the permission refuses with a code that is not a capture code", Bad, root =>
        {
            Put(root, "capture.allowed.allowed", false);
            Put(root, "capture.allowed.code", "settingsMismatch");
            Put(root, "capture.allowed.reason", "x");
            Put(root, "presses[3].allowed", false);
            Put(root, "presses[3].reason", "x");
        });
        yield return new(3, "state-hold-power-cycle", "the permission reason differs from the press row", Bad, root => Put(root, "capture.allowed.reason", "x"));
        yield return new(3, "state-hold-power-cycle", "a refusal without a code", Bad, root => Put(root, "capture.allowed.code", string.Empty));

        // check 4: holds and the permission to capture
        yield return new(4, "state-live", "a hold is listed and the capture is allowed", Bad, root => Put(root, "holds", new JsonArray(holdFromPowerCycle.DeepClone())));
        yield return new(4, "state-hold-power-cycle", "a hold is listed and the code is not cameraHold", Bad, root => Put(root, "capture.allowed.code", "liveNotRunning"));
        yield return new(4, "state-holds-unreadable", "unreadable holds with a hold listed", Bad, root => Put(root, "holds", new JsonArray(holdFromPowerCycle.DeepClone())));
        yield return new(4, "state-holds-unreadable", "unreadable holds with another code", Bad, root => Put(root, "capture.allowed.code", "cameraHold"));
        yield return new(4, "state-holds-unreadable", "unreadable holds and a hold can be released", Bad, root =>
        {
            Put(root, "presses[5].allowed", true);
            Put(root, "presses[5].reason", string.Empty);
        });
        yield return new(4, "state-capture-capturing", "a hold is listed during a capture", Bad, root => Put(root, "holds", new JsonArray(holdFromPowerCycle.DeepClone())));
        yield return new(4, "state-capture-capturing", "the capture is refused with cameraHold during a capture", Bad, root => Put(root, "capture.allowed.code", "cameraHold"));
        yield return new(4, "state-capture-capturing", "the capture is allowed during a capture", Bad, root =>
        {
            Put(root, "capture.allowed.allowed", true);
            Put(root, "capture.allowed.code", string.Empty);
            Put(root, "capture.allowed.reason", string.Empty);
            Put(root, "presses[3].allowed", true);
            Put(root, "presses[3].reason", string.Empty);
        });

        // check 5: holds
        yield return new(5, "state-hold-both", "two holds with one serial", Bad, root => Put(root, "holds[1].holdSerial", Get(root, "holds[0].holdSerial")!.GetValue<int>()));
        yield return new(5, "state-hold-power-cycle", "hold serial 0", Bad, root => Put(root, "holds[0].holdSerial", 0));
        yield return new(5, "state-hold-power-cycle", "hold serial beyond 2^31-1", "InvalidFieldType", root => Put(root, "holds[0].holdSerial", 2147483648L));
        yield return new(5, "state-hold-power-cycle", "hold serial as a string", "InvalidFieldType", root => Put(root, "holds[0].holdSerial", "29517"));
        yield return new(5, "state-hold-records-missing", "a hold of the group with a cause", Bad, root => Put(root, "holds[0].cause", "inFlight"));
        yield return new(5, "state-hold-power-cycle", "a hold of a camera without a cause", Bad, root => Put(root, "holds[0].cause", null));
        yield return new(5, "state-hold-power-cycle", "a hold of a camera with a group kind", Bad, root => Put(root, "holds[0].kind", "recordsMissing"));
        yield return new(5, "state-hold-records-missing", "a hold of the group with a camera kind", Bad, root => Put(root, "holds[0].kind", "powerCycle"));
        yield return new(5, "state-hold-power-cycle", "a hold that names an unregistered camera", Bad, root => Put(root, "holds[0].alias", "CAM-Z"));
        yield return new(5, "state-hold-power-cycle", "a hold with an unknown kind", Bad, root => Put(root, "holds[0].kind", "burnt"));
        yield return new(5, "state-hold-power-cycle", "a hold with an unknown cause", Bad, root => Put(root, "holds[0].cause", "burnt"));
        yield return new(5, "state-hold-power-cycle", "the same kind of hold twice for one camera", Bad, root =>
        {
            var twin = holdFromPowerCycle.DeepClone();
            twin["holdSerial"] = 11;
            Put(root, "holds[1]", twin);
        });
        yield return new(5, "state-hold-unknown-record", "two holds of the group", Bad, root =>
        {
            var second = groupHold.DeepClone();
            second["holdSerial"] = 12;
            second["kind"] = "registrationChanged";
            Put(root, "holds[2]", second);
        });
        yield return new(5, "state-hold-records-missing", "a hold of the group that moves everything and another hold", Bad, root =>
        {
            var other = holdFromPowerCycle.DeepClone();
            other["holdSerial"] = 13;
            Put(root, "holds[1]", other);
        });
        yield return new(5, "state-hold-power-cycle", "a hold row whose kind is not letters", Bad, root => Put(root, "holds[0].rows[0].kind", "bad kind"));
        yield return new(5, "state-hold-power-cycle", "a hold with a dialog that has an extra field", "UnexpectedField", root => Put(root, "holds[0].confirm.extra", "x"));

        // check 6: choices, warnings and the kind of the result
        yield return new(6, "state-capture-composite", "a composite without the output choice", Bad, root => Drop(root, "capture.result.choices[1]"));
        yield return new(6, "state-capture-originals-only", "a result that is not a composite and has the output choice", Bad, root => Put(root, "capture.result.choices", new JsonArray("retake", "output")));
        yield return new(6, "state-capture-failed", "a result that is not a composite and has a warning", Bad, root => Put(root, "capture.result.warnings", new JsonArray(new JsonObject { ["code"] = "time-budget", ["text"] = "x" })));
        yield return new(6, "state-capture-composite-warning", "a warning code listed twice", Bad, root => Put(root, "capture.result.warnings[1].code", "seam-displacement"));
        yield return new(6, "state-capture-composite-warning", "a warning with a code that is not agreed", Bad, root => Put(root, "capture.result.warnings[1].code", "seam-wobble"));
        yield return new(6, "state-capture-composite", "a composite with the calibrate choice", Bad, root => Put(root, "capture.result.choices", new JsonArray("retake", "output", "calibrate")));
        yield return new(6, "state-capture-composite", "a result without the retake choice", Bad, root => Put(root, "capture.result.choices", new JsonArray("output")));
        yield return new(6, "state-capture-composite", "a choice that is not agreed", Bad, root => Put(root, "capture.result.choices", new JsonArray("retake", "output", "delete")));
        yield return new(6, "state-capture-composite", "a choice listed twice", Bad, root => Put(root, "capture.result.choices", new JsonArray("retake", "output", "output")));
        yield return new(6, "state-capture-composite", "a kind that is not agreed", Bad, root => Put(root, "capture.result.kind", "success"));
        yield return new(6, "state-capture-composite", "a camera side that is not agreed", Bad, root => Put(root, "capture.result.cameraSide", "success"));

        // check 7: images
        yield return new(7, "state-capture-composite", "a composite without its image", Bad, root => Drop(root, "capture.result.images[0]"));
        yield return new(7, "state-capture-composite", "two composite images", Bad, root => Put(root, "capture.result.images[1].role", "composite"));
        yield return new(7, "state-capture-failed", "an image in a result that is not a composite", Bad, root => Put(root, "capture.result.images", Copy("state-capture-composite.response.json", "capture.result.images")));
        yield return new(7, "state-capture-composite", "an original of an unregistered camera", Bad, root => Put(root, "capture.result.images[1].cameraAlias", "CAM-Z"));
        yield return new(7, "state-capture-composite", "two originals of one camera", Bad, root => Put(root, "capture.result.images[2].cameraAlias", "CAM-A"));
        yield return new(7, "state-capture-composite", "an original without a camera", Bad, root => Put(root, "capture.result.images[1].cameraAlias", null));
        yield return new(7, "state-capture-composite", "the composite image with a camera", Bad, root => Put(root, "capture.result.images[0].cameraAlias", "CAM-A"));
        yield return new(7, "state-capture-composite", "an image without bytes", Bad, root => Put(root, "capture.result.images[0].bytes", 0));
        yield return new(7, "state-capture-composite", "an image role that is not agreed", Bad, root => Put(root, "capture.result.images[0].role", "thumbnail"));

        // check 8: the deadline, the gate and the marks that follow it
        yield return new(8, "state-capture-deadline", "a deadline that the record does not know", Bad, root => Put(root, "capture.result.record.pastDeadline", false));
        yield return new(8, "state-capture-composite", "a record past the deadline that the camera side does not know", Bad, root => Put(root, "capture.result.record.pastDeadline", true));
        yield return new(8, "state-capture-originals-only", "a gate in a result that is not a composite", Bad, root => Put(root, "capture.result.record.gate", new JsonObject { ["maxPx"] = 0.5, ["linePx"] = 1.0 }));
        yield return new(8, "state-capture-originals-only", "a tolerance in a result that is not a composite", Bad, root => Put(root, "capture.result.record.tolerance", new JsonObject { ["px"] = 1.0, ["source"] = "condition" }));
        yield return new(8, "state-capture-originals-only", "a seam column in a result that is not a composite", Bad, root => Put(root, "capture.result.seamColumn", 16));
        yield return new(8, "state-capture-composite", "a composite without a gate", Bad, root => Put(root, "capture.result.record.gate", null));
        yield return new(8, "state-capture-composite", "a composite without a tolerance", Bad, root => Put(root, "capture.result.record.tolerance", null));
        yield return new(8, "state-capture-composite", "a composite without a seam column", Bad, root => Put(root, "capture.result.seamColumn", null));
        yield return new(8, "state-capture-composite", "a line that is not a number", "InvalidFieldType", root => Put(root, "capture.result.record.gate.linePx", "1.0"));
        yield return new(8, "state-capture-composite", "a tolerance that is not a number", "InvalidFieldType", root => Put(root, "capture.result.record.tolerance.px", null));
        yield return new(8, "state-capture-composite", "a signed maximum", Bad, root => Put(root, "capture.result.record.gate.maxPx", JsonNode.Parse("-0")));
        yield return new(8, "state-capture-composite", "a line in exponent notation", Bad, root => Put(root, "capture.result.record.gate.linePx", JsonNode.Parse("1e0")));
        yield return new(8, "state-capture-composite", "a line with ten whole digits", Bad, root => Put(root, "capture.result.record.gate.linePx", JsonNode.Parse("1000000000")));
        yield return new(8, "state-capture-composite", "a tolerance with seven fractional digits", Bad, root => Put(root, "capture.result.record.tolerance.px", JsonNode.Parse("1.0000000")));
        yield return new(8, "state-capture-composite", "a tolerance source with a digit", Bad, root => Put(root, "capture.result.record.tolerance.source", "condition2"));
        yield return new(8, "state-capture-composite", "an uppercase last-resort code", Bad, root => Put(root, "capture.result.record.lastResort", "Fallback"));
        yield return new(8, "state-capture-composite", "a last-resort code with 65 characters", Bad, root => Put(root, "capture.result.record.lastResort", new string('a', 65)));
        yield return new(8, "state-capture-composite-unmeasured", "a gate without a largest value and without its warning", Bad, root => Put(root, "capture.result.warnings", new JsonArray()));
        yield return new(8, "state-capture-composite-unmeasured", "a gate without a largest value that is over the line", Bad, root => Put(root, "capture.result.record.overLine", true));
        yield return new(8, "state-capture-composite-unmeasured", "a gate without a largest value and a displacement warning", Bad, root => Put(root, "capture.result.warnings[1]", new JsonObject { ["code"] = "seam-displacement", ["text"] = "x" }));
        yield return new(8, "state-capture-composite", "a largest value with a warning that it was not measured", Bad, root => Put(root, "capture.result.warnings", new JsonArray(new JsonObject { ["code"] = "gate-not-run", ["text"] = "x" })));
        yield return new(8, "state-capture-composite", "a largest value of null without a warning", Bad, root => Put(root, "capture.result.record.gate.maxPx", null));
        yield return new(8, "state-capture-composite-warning", "over the line without the mark", Bad, root => Put(root, "capture.result.record.overLine", false));
        yield return new(8, "state-capture-composite", "the mark over the line while the largest value is below it", Bad, root => Put(root, "capture.result.record.overLine", true));
        yield return new(8, "state-capture-composite-warning", "over the tolerance without the displacement warning", Bad, root => Drop(root, "capture.result.warnings[0]"));
        yield return new(8, "state-capture-composite", "the displacement warning below the tolerance", Bad, root => Put(root, "capture.result.warnings", new JsonArray(new JsonObject { ["code"] = "seam-displacement", ["text"] = "x" })));
        yield return new(8, "state-capture-composite-warning", "a decision that is not agreed", Bad, root => Put(root, "capture.result.record.decision", "approved"));
        yield return new(8, "state-capture-composite-warning", "a photo correction that is not agreed", Bad, root => Put(root, "capture.result.record.photoCorrection", "applied"));

        // check 9: the result is there exactly when the capture ended
        yield return new(9, "state-capture-composite", "an ended capture without a result", Bad, root => Put(root, "capture.result", null));
        yield return new(9, "state-live", "a result before a capture ended", Bad, root => Put(root, "capture.result", resultFromComposite.DeepClone()));
        yield return new(9, "state-capture-capturing", "a result while the capture runs", Bad, root => Put(root, "capture.result", resultFromComposite.DeepClone()));
        yield return new(9, "state-live", "a status that is not agreed", Bad, root => Put(root, "capture.status", "done"));

        // check 10: the placement
        yield return new(10, "state-initial", "a placement that was never read has a serial", Bad, root => Put(root, "placement.serial", 1));
        yield return new(10, "state-initial", "a placement source that is not agreed", Bad, root => Put(root, "placement.source", "automatic"));
        yield return new(10, "state-live-auto-adjusted", "an estimated position spelled another way", Bad, root => Put(root, "placement.source", "auto"));
        yield return new(10, "state-live-auto-adjusted", "the return allowed with a position from the estimate", Bad, root =>
        {
            Put(root, "presses[4].allowed", true);
            Put(root, "presses[4].reason", string.Empty);
        });
        yield return new(10, "state-live", "the return allowed with a position from the condition", Bad, root =>
        {
            Put(root, "presses[4].allowed", true);
            Put(root, "presses[4].reason", string.Empty);
        });
        yield return new(10, "state-live-manual", "the return allowed with a position from a photo", Bad, root => Put(root, "placement.source", "after-capture"));
        yield return new(10, "state-live-manual", "the return allowed with the live not running", Bad, root =>
        {
            foreach (var index in new[] { 0, 1 })
            {
                Put(root, $"cameras[{index}].state", "stopped");
                Put(root, $"cameras[{index}].frameCount", 0);
                Put(root, $"cameras[{index}].frameAgeMs", null);
            }
        });
        foreach (var state in new[] { "starting", "stopping" })
        {
            yield return new(10, "state-live-manual", $"the return allowed while one camera is {state}", Bad, root =>
            {
                Put(root, "cameras[0].state", state);
                Put(root, "cameras[0].frameCount", 0);
                Put(root, "cameras[0].frameAgeMs", null);
            });
        }

        // check 16: the estimate button is for a running live, outside a capture
        yield return new(16, "state-initial", "the estimate allowed with the live stopped", Bad, root =>
        {
            Put(root, "presses[10].allowed", true);
            Put(root, "presses[10].reason", string.Empty);
        });
        yield return new(16, "state-live", "the estimate allowed while one camera is stopping", Bad, root =>
        {
            Put(root, "cameras[0].state", "stopping");
            Put(root, "cameras[0].frameCount", 0);
            Put(root, "cameras[0].frameAgeMs", null);
        });
        yield return new(16, "state-capture-capturing", "the estimate allowed while a capture runs", Bad, root =>
        {
            Put(root, "presses[10].allowed", true);
            Put(root, "presses[10].reason", string.Empty);
        });

        // check 11: the serial of the settings
        yield return new(11, "state-initial", "settings that were not read have a serial", Bad, root => Put(root, "settings.settingsSerial", 5));
        yield return new(11, "state-live-settings-pending", "settings that were read have the serial 0", Bad, root => Put(root, "settings.settingsSerial", 0));
        yield return new(11, "state-live-settings-pending", "a negative serial", Bad, root => Put(root, "settings.settingsSerial", -1));
        yield return new(11, "state-live-settings-pending", "a serial beyond 2^31-1", "InvalidFieldType", root => Put(root, "settings.settingsSerial", 2147483648L));
        yield return new(11, "state-live-settings-pending", "a status that is not agreed", Bad, root => Put(root, "settings.status", "approvedForever"));
        yield return new(11, "state-live-settings-pending", "an extra field of the settings", "UnexpectedField", root => Put(root, "settings.expires", "never"));

        // check 12: the photo tilt mark
        yield return new(12, "state-live", "no state with a figure", Bad, root => Put(root, "level[0].photoTilt.state", "none"));
        yield return new(12, "state-initial", "no state with text", Bad, root => Put(root, "level[0].photoTilt.text", new JsonArray("x")));
        yield return new(12, "state-initial", "no state with an old mark", Bad, root => Put(root, "level[0].photoTilt.old", true));
        yield return new(12, "state-initial", "no state with a figure", Bad, root => Put(root, "level[0].photoTilt.figure", "dot"));
        yield return new(12, "state-live", "a state without text", Bad, root => Put(root, "level[0].photoTilt.text", new JsonArray()));
        yield return new(12, "state-live", "a state that is not agreed", Bad, root => Put(root, "level[0].photoTilt.state", "flat"));
        yield return new(12, "state-live", "a figure that is not agreed", Bad, root => Put(root, "level[0].photoTilt.figure", "arrowSideways"));
        yield return new(12, "state-live", "three lines of text", Bad, root => Put(root, "level[0].photoTilt.text", new JsonArray("a", "b", "c")));
        yield return new(12, "state-live", "an old mark that is not a boolean", "InvalidFieldType", root => Put(root, "level[0].photoTilt.old", "yes"));

        // check 13: during a capture only StopLive can be taken
        yield return new(13, "state-capture-capturing", "StartLive allowed during a capture", Bad, root =>
        {
            Put(root, "presses[0].allowed", true);
            Put(root, "presses[0].reason", string.Empty);
        });
        yield return new(13, "state-capture-composing", "ApproveCaptureSettings allowed during a capture", Bad, root =>
        {
            Put(root, "presses[6].allowed", true);
            Put(root, "presses[6].reason", string.Empty);
        });
        yield return new(13, "state-capture-stopping-live", "ReleaseCameraHold allowed during a capture", Bad, root =>
        {
            Put(root, "presses[5].allowed", true);
            Put(root, "presses[5].reason", string.Empty);
        });

        // check 14: the run ID and the digest are structural and have their forms; they are in no sentence
        foreach (var runId in new[]
                 {
                     "run-1", "run-1-2-3", "RUN-1-2", "run--1", "run-a-1", "run-1-", "x run-1-2", "run-1-2\n",
                     "run-12345678901234-1", "run-1-12345678901", "run-\u0661-1", string.Empty,
                 })
        {
            yield return new(14, "state-capture-composite", $"the run ID '{runId.Replace("\n", "\\n", StringComparison.Ordinal)}'", Bad, root => Put(root, "capture.result.runId", runId));
        }

        yield return new(14, "state-capture-composite", "a run ID that is not a string", "InvalidFieldType", root => Put(root, "capture.result.runId", 111));
        foreach (var digest in new[] { new string('a', 63), new string('a', 65), new string('g', 64), string.Empty })
        {
            yield return new(14, "state-capture-composite", $"a digest of {digest.Length} characters", Bad, root => Put(root, "capture.result.images[0].sha256", digest));
        }

        yield return new(14, "state-capture-composite", "a run ID in a sentence", Bad, root => Put(root, "capture.result.rows[0].text", "run-111-1 was made"));
        yield return new(14, "state-capture-composite", "a digest in a sentence", Bad, root => Put(root, "capture.result.rows[0].text", new string('a', 64)));
        yield return new(14, "state-capture-composite", "a digest in the text of a warning", Bad, root => Put(root, "capture.result.rows[1].text", "digest " + new string('b', 64)));

        // the composite and the other fields keep the rules of the earlier version
        yield return new(0, "state-live", "the composite is not marked unconfirmed", Bad, root => Put(root, "composite.unconfirmed", false));
        yield return new(0, "state-live", "the first composite row is not the unconfirmed row", Bad, root => Put(root, "composite.rows[0].kind", "position"));
        yield return new(0, "state-live", "a composite row kind twice", Bad, root => Put(root, "composite.rows[1].kind", "unconfirmed"));
        yield return new(0, "state-live", "a composite status that is not agreed", Bad, root => Put(root, "composite.status", "fine"));
        yield return new(0, "state-live", "a composite frame number that disagrees with its status", Bad, root => Put(root, "composite.frameNumber", 0));
        yield return new(0, "state-live", "an unknown field of the state", "UnexpectedField", root => Put(root, "extra", true));
        yield return new(0, "state-live", "a missing field of the state", "UnexpectedField", root => Drop(root, "settings"));
        yield return new(0, "state-live", "holdsReadable that is not a boolean", "InvalidFieldType", root => Put(root, "holdsReadable", "true"));
        yield return new(0, "state-live", "a press row in another order", Bad, root => Put(root, "presses[3].press", "StopLive"));
        yield return new(0, "state-live", "a missing press", Bad, root => Drop(root, "presses[6]"));
        yield return new(0, "state-live", "a level entry in another order", Bad, root => Put(root, "level[0].alias", "CAM-B"));
        yield return new(0, "state-live", "a camera of the state that is not the registered one", Bad, root => Put(root, "cameras[1].alias", "CAM-C"));
        yield return new(0, "state-live", "a reason of an allowed press", Bad, root => Put(root, "presses[1].reason", "x"));
        yield return new(0, "state-capture-composite", "a camera that is live with no frame age", Bad, root => Put(root, "cameras[0].frameAgeMs", null));
        yield return new(0, "state-live", "a failure text of a camera that did not fail", Bad, root => Put(root, "cameras[0].failureText", "x"));
    }

    public static Task ClientVerificationBreaksOneCheckAtATimeAsync()
    {
        var breaks = StateBreaks().ToList();
        var perCheck = breaks.GroupBy(row => row.Check).ToDictionary(group => group.Key, group => group.Count());
        foreach (var number in Enumerable.Range(3, 12))
        {
            Check.True(perCheck.ContainsKey(number) && perCheck[number] >= 1, $"Check {number} is broken by at least one case.");
        }

        foreach (var row in breaks)
        {
            var json = Mutate($"{row.Sample}.response.json", row.Apply);
            try
            {
                Violates(row.ErrorCode, () => State(json));
            }
            catch (InvalidOperationException exception)
            {
                throw new InvalidOperationException($"check {row.Check}, {row.Sample}, {row.Edit}: {exception.Message}", exception);
            }
        }

        Console.WriteLine($"  wpd-v3 {breaks.Count} broken states, each refused ({string.Join(", ", perCheck.OrderBy(pair => pair.Key).Select(pair => $"check {pair.Key}: {pair.Value}"))})");

        // Checks 1 and 2 are the ones of the press answers and of the hello.
        HelloBreaks();
        PressBreaks();
        return Task.CompletedTask;
    }

    // check 2 (and the rules of the earlier hello)
    private static void HelloBreaks()
    {
        void Hello(string json) => WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(json, RequestIdOf("hello.request.json"));
        const string Bad = "InvalidPayload";

        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Drop(root, "pressRefusals[14]"))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "pressRefusals", new JsonArray()))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root =>
            Put(root, "pressRefusals[17]", new JsonObject { ["code"] = "noManualPosition", ["text"] = "x" }))));
        // An Agent of the table of ten presses and sixteen codes (before AutoAdjust) is not this agreement: its hello is
        // refused, so the client stops there and sends it nothing else.
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Drop(root, "presses[10]"))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Drop(root, "pressRefusals[16]"))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root =>
        {
            // Two sentences swapped: the table is in the order of the list.
            var first = Get(root, "pressRefusals[0]")!.DeepClone();
            var second = Get(root, "pressRefusals[1]")!.DeepClone();
            Put(root, "pressRefusals[0]", second);
            Put(root, "pressRefusals[1]", first);
        })));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "pressRefusals[3].code", "seenSerialChange"))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "pressRefusals[3].text", string.Empty))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "pressRefusals[3].text", "see C:/work/camera"))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "pressRefusals[3].text", "CAM-B is held"))));
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => Put(root, "pressRefusals[3].extra", "x"))));
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => Drop(root, "pressRefusals"))));
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root => Put(root, "pressRefusals", "none"))));

        // The rest of the hello keeps the rules of the earlier version.
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "presses", new JsonArray("StartLive", "StopLive", "StepPosition")))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Drop(root, "presses[6]"))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "cameras", new JsonArray("CAM-A", "CAM-A")))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "stepPosition.cameras", new JsonArray("CAM-A")))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "stepPosition.directions[0]", "Left"))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "stepPosition.sizes[1].size", "fine"))));
        // The table of an Agent without the smallest size is another table.
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Drop(root, "stepPosition.sizes[2]"))));
    }

    // check 1
    private static void PressBreaks()
    {
        var hello = Hello();
        const string Bad = "InvalidPayload";
        var requestId = RequestIdOf("refuse-capture-live-not-running.request.json");
        WpdV3Reply<WpdV3PressResult> ReadAs(string requestFile, string json) =>
            WpdCameraAgentProtocolV3Codec.DeserializePressResponse(json, RequestIdOf(requestFile), SentOf(requestFile), hello);
        WpdV3Reply<WpdV3PressResult> ReadRefused(string json) => ReadAs("refuse-capture-live-not-running.request.json", json);

        // A PressNotAllowed answer has a code; one that is in the table of the press.
        Violates("UnexpectedField", () => ReadRefused(Mutate("refuse-capture-live-not-running.response.json", root => Drop(root, "code"))));
        Violates(Bad, () => ReadRefused(Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "code", "holdChanged"))));
        Violates(Bad, () => ReadRefused(Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "code", "noSuchCode"))));
        Violates(Bad, () => ReadRefused(Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "code", string.Empty))));
        Violates("InvalidFieldType", () => ReadRefused(Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "code", 3))));
        Violates("InvalidFieldType", () => ReadRefused(Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "code", null))));
        Violates("UnexpectedField", () => ReadRefused(Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "reason", "x"))));
        Violates(Bad, () => ReadRefused(Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "detail", "the press cannot be taken now"))));

        // The code is read against the press that was sent: every code of the list is refused for the presses that
        // do not have it, and taken for the presses that do.
        foreach (var press in Enum.GetValues<WpdV3Press>().Take(WpdCameraAgentProtocolV3.PressNames.Required.Count))
        {
            var sent = new WpdV3PressResult
            {
                Press = press,
                PressId = new string('c', 32),
                CameraAlias = "CAM-B",
                Direction = WpdV3StepDirection.Left,
                Size = WpdV3StepSize.Fine,
                SeenSerial = 0,
                SeenHoldSerial = 1,
                SeenSettingsSerial = 1,
            };
            var own = WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.Required[(int)press]];
            foreach (var code in WpdCameraAgentProtocolV3.PressNotAllowedCodes)
            {
                var json = Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "code", code));
                if (own.Contains(code))
                {
                    var refusal = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(json, requestId, sent, hello).Refusal;
                    Check.Equal(code, refusal!.Code!);
                    Check.Equal(hello.PressRefusals.Single(row => row.Code == code).Text, refusal.Text!);
                }
                else
                {
                    Violates(Bad, () => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(json, requestId, sent, hello));
                }
            }
        }

        // No other refusal has a code, and no refusal that is not defined for a press is read.
        Violates("UnexpectedField", () => ReadAs("refuse-unknown-press.request.json", Mutate("refuse-unknown-press.response.json", root => Put(root, "code", "liveNotRunning"))));
        Violates("UnexpectedField", () => ReadAs("refuse-press-reuse.request.json", Mutate("refuse-press-reuse.response.json", root => Put(root, "code", "liveNotRunning"))));
        Violates(Bad, () => ReadAs("refuse-press-reuse.request.json", Mutate("refuse-press-reuse.response.json", root => Put(root, "detail", "this press id was already used: " + new string('a', 32)))));
        Violates("UnexpectedResultCode", () => ReadAs("refuse-press-reuse.request.json", Mutate("refuse-press-reuse.response.json", root => root["resultCode"] = "LiveViewFrameUnavailable")));
        Violates("UnexpectedResultCode", () => ReadAs("refuse-press-reuse.request.json", Mutate("refuse-press-reuse.response.json", root => root["resultCode"] = "SomethingElse")));

        // A PressNotAllowed answer is not an answer to a hello, a state or a frame.
        Violates("UnexpectedResultCode", () => WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(
            Mutate("refuse-capture-live-not-running.response.json", root => root["requestId"] = "wd-0002"), "wd-0002", Registered));
        Violates("UnexpectedResultCode", () => WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(
            Mutate("refuse-capture-live-not-running.response.json", root => root["requestId"] = "wd-0001"), "wd-0001"));

        // The acceptance of a press repeats it: another press, id or serial is not an acceptance of this one.
        var captureSent = SentOf("press-capture.request.json");
        var captureId = RequestIdOf("press-capture.request.json");
        WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Read("press-capture.response.json"), captureId, captureSent, hello);
        Violates(Bad, () => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Mutate("press-capture.response.json", root => Put(root, "seenSerial", 1)), captureId, captureSent, hello));
        Violates(Bad, () => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Mutate("press-capture.response.json", root => Put(root, "pressId", new string('b', 32))), captureId, captureSent, hello));
        Violates(Bad, () => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Mutate("press-capture.response.json", root => Put(root, "press", "ReturnToAutomatic")), captureId, captureSent, hello));
        Violates("UnexpectedField", () => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Mutate("press-capture.response.json", root => Drop(root, "seenSerial")), captureId, captureSent, hello));
        Violates("UnexpectedField", () => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Mutate("press-capture.response.json", root => Put(root, "seenHoldSerial", 1)), captureId, captureSent, hello));
        var releaseSent = SentOf("press-release-hold.request.json");
        var releaseId = RequestIdOf("press-release-hold.request.json");
        Violates(Bad, () => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Mutate("press-release-hold.response.json", root => Put(root, "seenHoldSerial", 1)), releaseId, releaseSent, hello));
        var approveSent = SentOf("press-approve-settings.request.json");
        var approveId = RequestIdOf("press-approve-settings.request.json");
        Violates(Bad, () => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Mutate("press-approve-settings.response.json", root => Put(root, "seenSettingsSerial", 1)), approveId, approveSent, hello));

        // What an answer is read against is never left empty: a fault of the caller, not of the Agent.
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Read("press-capture.response.json"), captureId, new WpdV3PressResult { Press = WpdV3Press.CapturePair, PressId = captureSent.PressId }, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Read("press-release-hold.response.json"), releaseId, new WpdV3PressResult { Press = WpdV3Press.ReleaseCameraHold, PressId = releaseSent.PressId, SeenHoldSerial = 0 }, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Read("press-capture.response.json"), captureId, new WpdV3PressResult { Press = WpdV3Press.CapturePair, PressId = "not an id", SeenSerial = 0 }, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(Read("state-live.response.json"), "wd-0002", []));
    }

    // ---- the warning codes: every code of the registration record is a code of the agreement ------

    private static JsonArray WarningsOf(IEnumerable<string> codes) =>
        new(codes.Select((code, index) => (JsonNode)new JsonObject
        {
            ["code"] = code,
            ["text"] = $"warning {index + 1} of the result",
        }).ToArray());

    public static Task EveryWarningCodeOfTheRecordIsReadAsync()
    {
        var codes = WpdCameraAgentProtocolV3.WarningCodes;
        string[] firstTen =
        [
            "seam-displacement", "seam-dx-unmeasured", "seam-unmeasurable", "placement-unverified", "placement-mismatch",
            "gate-configuration", "gate-not-run", "geometry-level", "time-budget", "capture-deadline",
        ];
        string[] added =
        [
            "camera-position", "camera-rotation", "camera-tilt", "camera-height", "surface-height", "surface-tilt",
            "output-edge-uncovered", "seam-lift", "seam-lift-limit", "fold-near-seam", "gutter-in-band", "seam-wide-search",
            "position-by-hand", "position-from-live", "estimate-beyond-envelope", "seam-unused-rows-beyond",
        ];
        Check.Equal(26, codes.Count);
        Check.Equal(codes.Count, WpdCameraAgentProtocolV3.MaximumWarnings);
        Check.Equal(codes.Count, codes.Distinct(StringComparer.Ordinal).Count());
        Check.SequenceEqual(firstTen, codes.Take(firstTen.Length));
        Check.SequenceEqual(added, codes.Skip(firstTen.Length));

        // Over the tolerance (the displacement warning is there, the two "not measured" warnings are not): every other code is read.
        var overTolerance = codes.Where(code => code is not ("seam-unmeasurable" or "gate-not-run")).ToList();
        var over = ReadState(Mutate("state-capture-composite-warning.response.json", root =>
            Put(root, "capture.result.warnings", WarningsOf(overTolerance))));
        Check.True(over.Succeeded, "A result with every code the rules let in over the tolerance is read.");
        Check.SequenceEqual(overTolerance, over.Value!.Capture.Result!.Warnings.Select(warning => warning.Code));

        // Not measured (a "not measured" warning is there, the displacement warning is not): every other code is read.
        var notMeasured = codes.Where(code => code != "seam-displacement").ToList();
        var unmeasured = ReadState(Mutate("state-capture-composite-unmeasured.response.json", root =>
            Put(root, "capture.result.warnings", WarningsOf(notMeasured))));
        Check.True(unmeasured.Succeeded, "A result with every code the rules let in when nothing was measured is read.");
        Check.SequenceEqual(notMeasured, unmeasured.Value!.Capture.Result!.Warnings.Select(warning => warning.Code));

        // The rules of the gate stay: the three codes that the record's largest value rules out are refused where they do not belong.
        Violates("InvalidPayload", () => State(Mutate("state-capture-composite-warning.response.json", root =>
            Put(root, "capture.result.warnings", WarningsOf(codes)))));
        Violates("InvalidPayload", () => State(Mutate("state-capture-composite-warning.response.json", root =>
            Put(root, "capture.result.warnings", WarningsOf(overTolerance.Append("seam-unmeasurable"))))));
        return Task.CompletedTask;
    }

    // ---- states that are right are not refused ----------------------------------------------------

    public static Task CorrectStatesAreNotRefusedAsync()
    {
        // The live view after a capture: running (the Agent started it once) and stopped (a deadline, a failure, a hold,
        // a stop at the settings). The reader does not know that a state is "right after a capture".
        foreach (var name in new[]
                 {
                     "state-capture-composite", "state-capture-composite-warning", "state-capture-corrected", "state-capture-kept-by-hand",
                     "state-capture-originals-only", "state-capture-no-condition", "state-capture-deadline", "state-capture-composite-held",
                     "state-capture-failed", "state-capture-stopped-settings", "state-capture-stopped-settings-mismatch",
                 })
        {
            Check.True(ReadState(Read($"{name}.response.json")).Succeeded, $"{name}: a state that is right is read.");
        }

        // The live view started again by a person while the result of the capture stays ("ended" lasts until the next
        // capture): the deadline sample, with the cameras, the presses and the focus rows of a running live view (the
        // focus rows and the focus presses of the press table agree, so they are taken together).
        var running = Mutate("state-capture-deadline.response.json", root =>
        {
            Put(root, "cameras", Copy("state-live-ready.response.json", "cameras"));
            Put(root, "presses", Copy("state-live-ready.response.json", "presses"));
            Put(root, "focus", Copy("state-live-ready.response.json", "focus"));
            Put(root, "capture.allowed", Copy("state-live-ready.response.json", "capture.allowed"));
        });
        var runningState = ReadState(running).Value!;
        Check.Equal(WpdV3CaptureStatus.Ended, runningState.Capture.Status);
        Check.Equal(WpdV3CameraSide.Deadline, runningState.Capture.Result!.CameraSide);
        Check.True(runningState.Cameras.All(camera => camera.State == WpdCameraState.Live), "The live view of the state runs.");

        // The same for a failed capture and for one that was stopped at the settings.
        foreach (var name in new[] { "state-capture-failed", "state-capture-stopped-settings" })
        {
            var again = Mutate($"{name}.response.json", root =>
            {
                Put(root, "cameras", Copy("state-live-ready.response.json", "cameras"));
                Put(root, "presses", Copy("state-live-ready.response.json", "presses"));
                Put(root, "focus", Copy("state-live-ready.response.json", "focus"));
                Put(root, "capture.allowed", Copy("state-live-ready.response.json", "capture.allowed"));
            });
            Check.True(ReadState(again).Succeeded, $"{name}: the live view started again after the end of the capture is read.");
        }

        // A capture that was stopped before its shutters by a settings write that is not confirmed (#458): the rows of the result are the stop and
        // the write, and the settings it read are still not approved. The approval is not what stopped it.
        var stopped = ReadState(Read("state-capture-stopped-settings.response.json")).Value!;
        Check.Equal(WpdV3CameraSide.NotSent, stopped.Capture.Result!.CameraSide);
        Check.SequenceEqual(new[] { "result", "settings" }, stopped.Capture.Result.Rows.Select(row => row.Kind));
        Check.Equal(WpdV3SettingsStatus.NotApproved, stopped.Settings.Status);
        Check.False(stopped.Capture.Result.Rows.Any(row => row.Text.Contains("承認", StringComparison.Ordinal)), "A stop for a settings write does not speak of the approval.");

        // A pair capture that was shot with settings that were not approved carries one more row in its result, of the kind settingsUnapproved
        // (#458). The reader takes the kind as it takes any other, keeps the row where the Agent put it (after the leading rows that are never
        // dropped) and does not count it among the warnings or the choices. The sample has no such row, so it is made from the composite sample.
        var shotWithoutApproval = Mutate("state-capture-composite.response.json", root =>
        {
            var rows = Get(root, "capture.result.rows")!.AsArray();
            rows.Insert(2, new JsonObject
            {
                ["kind"] = "settingsUnapproved",
                ["text"] = "警告　承認していない撮影の設定で撮りました。設置・校正の画面で設定を確かめ、よければ『この設定で承認』を押してください",
            });
        });
        var warned = ReadState(shotWithoutApproval);
        Check.True(warned.Succeeded, "A result with the row of unapproved settings is read.");
        var warnedResult = warned.Value!.Capture.Result!;
        Check.SequenceEqual(new[] { "result", "unconfirmed", "settingsUnapproved", "seam", "correction" }, warnedResult.Rows.Select(row => row.Kind));
        Check.Equal(0, warnedResult.Warnings.Count);
        Check.True(warnedResult.Choices.Contains(WpdV3Choice.Output) && warnedResult.Choices.Contains(WpdV3Choice.Retake), "The warning row takes no choice away.");

        // A composite whose gate could not measure: no largest value, a warning, both choices, the output stays.
        var unmeasured = ReadState(Read("state-capture-composite-unmeasured.response.json")).Value!.Capture.Result!;
        Check.True(unmeasured.Record.Gate!.MaxPx is null, "The largest value is not given.");
        Check.True(unmeasured.Choices.Contains(WpdV3Choice.Output) && unmeasured.Choices.Contains(WpdV3Choice.Retake), "The output is a choice.");
        Check.True(unmeasured.Warnings.Any(warning => warning.Code == "seam-unmeasurable"), "The warning says it was not measured.");

        var maximumWidths = Mutate("state-capture-composite.response.json", root =>
        {
            Put(root, "capture.result.runId", "run-1234567890123-1234567890");
            Put(root, "capture.result.images[0].sha256", new string('A', 64));
            Put(root, "capture.result.record.gate.maxPx", JsonNode.Parse("0.400000"));
            Put(root, "capture.result.record.gate.linePx", JsonNode.Parse("999999999.999999"));
            Put(root, "capture.result.record.tolerance.px", JsonNode.Parse("999999999"));
            Put(root, "capture.result.record.tolerance.source", "seam-line");
            Put(root, "capture.result.record.lastResort", new string('a', 61) + "-42");
        });
        Check.True(ReadState(maximumWidths).Succeeded, "A composite with boundary measures, a record-store run ID, and an uppercase digest is read.");
        var manual = ReadState(Read("state-live-manual.response.json")).Value!;
        Check.True(manual.Presses[(int)WpdV3Press.ReturnToAutomatic].Allowed, "Return to automatic is allowed for a manual position with both cameras live.");

        // A tilt mark that is old: the body said it is near level after the photo.
        var level = ReadState(Read("state-live.response.json")).Value!.Level;
        Check.True(level[0].PhotoTilt.Old && level[0].PhotoTilt.State == WpdV3PhotoTiltState.Tilted, "An old mark of a state is read.");
        Check.False(level[1].PhotoTilt.Old, "A mark that is not old is read.");

        // Every state of the samples with every hold: a hold of a camera in the middle of a capture is not listed, and one
        // that is listed after it is.
        var held = ReadState(Read("state-hold-unknown-record.response.json")).Value!;
        Check.Equal(2, held.Holds.Count);
        Check.True(held.Holds[0].Alias is null && held.Holds[0].Cause is null, "The hold of the group has no camera and no cause.");
        Check.Equal(WpdV3HoldCause.InFlight, held.Holds[1].Cause!.Value);

        // A failed camera has a failure text and may name its camera; the sentences of a hold may too.
        var failed = Mutate("state-initial.response.json", root =>
        {
            Put(root, "cameras[0].state", "failed");
            Put(root, "cameras[0].failureText", "CAM-A could not be opened");
        });
        Check.True(ReadState(failed).Succeeded, "A failure text may name its camera.");
        foreach (var text in new[] { "CAM-B is held", "cam-b: wait" })
        {
            Check.True(ReadState(Mutate("state-hold-power-cycle.response.json", root => Put(root, "holds[0].action", text))).Succeeded, "The sentence of a hold may name its camera.");
            Check.True(ReadState(Mutate("state-hold-power-cycle.response.json", root => Put(root, "holds[0].resultRows[0].text", text))).Succeeded, "The result rows of a hold may name its camera.");
            Check.True(ReadState(Mutate("state-hold-power-cycle.response.json", root => Put(root, "holds[0].confirm.text", text))).Succeeded, "The dialog of a hold may name its camera.");
        }

        return Task.CompletedTask;
    }

    // ---- text rules: the earlier rules, on every sentence of this version -------------------------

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
        "run-111-1 ended",
        "line one\nline two",
        "tab\there",
        new string('x', 513),
        new string('\u3042', 171),
    ];

    private static readonly string[] AliasTexts = ["CAM-A is stopped", "stopped: cam-b", "Cam-C", "xCAM-D", "the video CAM-Z"];

    // The sentence fields of the state, by the sample that has them. The second flag says whether the field may name a
    // camera (the sentences of a hold, the failure text of a camera).
    private static IEnumerable<(string Name, string Sample, bool AliasAllowed, Action<JsonObject, string> Set)> TextFields()
    {
        yield return ("camera failure text", "state-initial", true, (root, text) =>
        {
            Put(root, "cameras[0].state", "failed");
            Put(root, "cameras[0].failureText", text);
        });
        yield return ("press reason", "state-live", false, (root, text) => Put(root, "presses[0].reason", text));
        yield return ("composite row", "state-live", false, (root, text) => Put(root, "composite.rows[1].text", text));
        yield return ("level position", "state-live", false, (root, text) => Put(root, "level[0].position", text));
        yield return ("level text", "state-live", false, (root, text) => Put(root, "level[0].text", text));
        yield return ("photo tilt line 1", "state-live", false, (root, text) => Put(root, "level[0].photoTilt.text[0]", text));
        yield return ("photo tilt line 2", "state-live", false, (root, text) => Put(root, "level[0].photoTilt.text[1]", text));
        yield return ("step camera", "state-live", false, (root, text) => Put(root, "stepPosition.cameras[0].text", text));
        yield return ("capture row", "state-capture-capturing", false, (root, text) => Put(root, "capture.rows[0].text", text));
        yield return ("capture permission reason", "state-hold-power-cycle", false, (root, text) =>
        {
            Put(root, "capture.allowed.reason", text);
            Put(root, "presses[3].reason", text);
        });
        yield return ("result row", "state-capture-composite-warning", false, (root, text) => Put(root, "capture.result.rows[0].text", text));
        yield return ("warning text", "state-capture-composite-warning", false, (root, text) => Put(root, "capture.result.warnings[0].text", text));
        yield return ("hold row", "state-hold-power-cycle", true, (root, text) => Put(root, "holds[0].rows[0].text", text));
        yield return ("hold result row", "state-hold-power-cycle", true, (root, text) => Put(root, "holds[0].resultRows[1].text", text));
        yield return ("hold action", "state-hold-power-cycle", true, (root, text) => Put(root, "holds[0].action", text));
        yield return ("hold dialog text", "state-hold-power-cycle", true, (root, text) => Put(root, "holds[0].confirm.text", text));
        yield return ("hold dialog accept", "state-hold-power-cycle", true, (root, text) => Put(root, "holds[0].confirm.accept", text));
        yield return ("hold dialog cancel", "state-hold-power-cycle", true, (root, text) => Put(root, "holds[0].confirm.cancel", text));
        yield return ("settings row", "state-live-ready", false, (root, text) => Put(root, "settings.rows[0].text", text));
        yield return ("settings action", "state-live-ready", false, (root, text) => Put(root, "settings.action", text));
        yield return ("settings dialog text", "state-live-ready", false, (root, text) => Put(root, "settings.confirm.text", text));
        yield return ("settings dialog accept", "state-live-ready", false, (root, text) => Put(root, "settings.confirm.accept", text));
        yield return ("settings dialog cancel", "state-live-ready", false, (root, text) => Put(root, "settings.confirm.cancel", text));
    }

    public static Task TextRulesAreTheEarlierRulesOnEverySentenceAsync()
    {
        foreach (var (name, sample, aliasAllowed, set) in TextFields())
        {
            // The sample itself is read; the field that is changed is a sentence of the Agent.
            Check.True(ReadState(Read($"{sample}.response.json")).Succeeded, $"{name}: the sample is read.");

            foreach (var text in DisclosingTexts)
            {
                var json = Mutate($"{sample}.response.json", root => set(root, text));
                try
                {
                    Violates("InvalidPayload", () => State(json));
                }
                catch (InvalidOperationException exception)
                {
                    throw new InvalidOperationException($"{name}: '{text.Replace("\n", "\\n", StringComparison.Ordinal)}': {exception.Message}", exception);
                }
            }

            foreach (var text in AliasTexts)
            {
                var json = Mutate($"{sample}.response.json", root => set(root, text));
                if (aliasAllowed)
                {
                    Check.True(ReadState(json).Succeeded, $"{name}: a sentence of a hold or a failure text may name its camera.");
                }
                else
                {
                    Violates("InvalidPayload", () => State(json));
                }
            }

            // A text that the earlier versions take is taken; the longest text is 512 bytes.
            foreach (var text in new[] { "stopped", "version 1.2.3", "frame 12 of 30", "ライブが止まりました", "12:3", "2001", "1/125", new string('x', 512) })
            {
                Check.True(ReadState(Mutate($"{sample}.response.json", root => set(root, text))).Succeeded, $"{name}: '{text}' is a sentence.");
            }
        }

        // The sentences of the hello: the table of the refusals and the amounts.
        void Hello(string json) => WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(json, "wd-0001");
        foreach (var text in DisclosingTexts.Concat(AliasTexts))
        {
            Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => Put(root, "pressRefusals[8].text", text))));
            Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => Put(root, "stepPosition.sizes[0].text", text))));
        }

        // The refusal detail is the fixed sentence of its code only: a longer or another sentence is refused.
        Violates("InvalidPayload", () => WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(
            Mutate("refuse-wrong-marker.response.json", root => Put(root, "detail", "the request is not the WPD dual v3 protocol for this host.")),
            RequestIdOf("refuse-wrong-marker.request.json"),
            Registered));

        Check.True(
            WpdCameraAgentProtocolV3Codec.TextMentionsCameraAlias("xCAM-D") &&
            WpdCameraAgentProtocolV3Codec.TextMentionsCameraAlias("cam-b") &&
            !WpdCameraAgentProtocolV3Codec.TextMentionsCameraAlias("CAM") &&
            !WpdCameraAgentProtocolV3Codec.TextMentionsCameraAlias("CAM-1") &&
            !WpdCameraAgentProtocolV3Codec.TextMentionsCameraAlias("camera A"),
            "The alias form is CAM- and a letter, in any case.");

        // The run ID and the digest are in the structural fields only: no sentence of any sample carries one.
        var runIds = new List<string>();
        var digests = new List<string>();
        var sentences = new List<string>();
        foreach (var sample in LoadCases().Where(sample => sample.Accept && sample.Operation is "state" or "hello"))
        {
            CollectStrings(Node(sample.Response)["payload"]!, string.Empty, runIds, digests, sentences);
        }

        Check.True(runIds.Count > 0 && digests.Count > 0, "The samples have run IDs and digests.");
        foreach (var sentence in sentences)
        {
            Check.False(WpdCameraAgentProtocolV3Codec.TextCarriesForbiddenContent(sentence), $"A sentence of a sample carries what a sentence may not: {sentence}");
            foreach (var runId in runIds)
            {
                Check.False(sentence.Contains(runId, StringComparison.Ordinal), "A run ID is in a sentence.");
            }

            foreach (var digest in digests)
            {
                Check.False(sentence.Contains(digest, StringComparison.Ordinal), "A digest is in a sentence.");
            }
        }

        return Task.CompletedTask;
    }

    // Walks a payload: the structural strings are told apart from the sentences by the name of their field.
    private static void CollectStrings(JsonNode node, string name, List<string> runIds, List<string> digests, List<string> sentences)
    {
        switch (node)
        {
            case JsonObject obj:
                foreach (var pair in obj)
                {
                    if (pair.Value is not null)
                    {
                        CollectStrings(pair.Value, pair.Key, runIds, digests, sentences);
                    }
                }

                break;
            case JsonArray array:
                foreach (var item in array)
                {
                    if (item is not null)
                    {
                        CollectStrings(item, name, runIds, digests, sentences);
                    }
                }

                break;
            case JsonValue value when value.GetValueKind() == JsonValueKind.String:
            {
                var text = value.GetValue<string>();
                switch (name)
                {
                    case "runId":
                        runIds.Add(text);
                        break;
                    case "sha256":
                        digests.Add(text);
                        break;
                    case "text" or "reason" or "detail" or "action" or "accept" or "cancel" or "position" or "failureText":
                        sentences.Add(text);
                        break;
                }

                break;
            }
        }
    }

    // ---- the sentence of a refusal is the Agent's, from hello -------------------------------------

    public static Task RefusalSentencesComeFromHelloAndNotFromTheSourceAsync()
    {
        var hello = Hello();
        Check.Equal(17, hello.PressRefusals.Count);

        // Each code of each press: the answer is read with the sentence of the hello table for that code, word for word.
        var seen = new HashSet<string>();
        foreach (var press in Enum.GetValues<WpdV3Press>().Take(WpdCameraAgentProtocolV3.PressNames.Required.Count))
        {
            var sent = new WpdV3PressResult
            {
                Press = press,
                PressId = new string('c', 32),
                CameraAlias = "CAM-B",
                Direction = WpdV3StepDirection.Left,
                Size = WpdV3StepSize.Fine,
                SeenSerial = 0,
                SeenHoldSerial = 1,
                SeenSettingsSerial = 1,
            };
            foreach (var code in WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.Required[(int)press]])
            {
                var json = Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "code", code));
                var refusal = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(json, "wd-0100", sent, hello).Refusal!;
                Check.Equal("PressNotAllowed", refusal.ResultCode);
                Check.Equal(hello.PressRefusals.Single(row => row.Code == code).Text, refusal.Text!);
                seen.Add(code);
            }
        }

        Check.Equal(17, seen.Count);

        // Another Agent's table gives another sentence for the same code: the client shows the table it was given.
        var other = hello with
        {
            PressRefusals = [.. hello.PressRefusals.Select(row => row with { Text = row.Text + "。" })],
        };
        var sentCapture = SentOf("refuse-capture-live-not-running.request.json");
        var changed = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Read("refuse-capture-live-not-running.response.json"), "wd-0100", sentCapture, other).Refusal!;
        Check.Equal(other.PressRefusals.Single(row => row.Code == "liveNotRunning").Text, changed.Text!);

        // The source of the codec holds no sentence of the table and no Japanese text at all.
        AssertSourceHoldsNoSentence("WpdCameraAgentProtocolV3.cs", hello);

        return Task.CompletedTask;
    }

    // A source of the stage 3 codec or client holds none of the sentences of the refusal table and no Japanese character:
    // the sentences are the Agent's, and this side shows them as they come.
    internal static void AssertSourceHoldsNoSentence(string fileName, WpdV3HelloResult hello)
    {
        var file = Path.Combine(FindRepositoryRoot(), "src", "m3", "Foundation", "Hardware", fileName);
        Check.True(File.Exists(file), $"The source '{fileName}' was not found.");
        var source = File.ReadAllText(file);
        foreach (var row in hello.PressRefusals)
        {
            Check.False(source.Contains(row.Text, StringComparison.Ordinal), $"{fileName} holds the sentence of the code {row.Code}.");
        }

        Check.False(
            source.Any(character => character is >= '\u3040' and <= '\u30FF' or >= '\u4E00' and <= '\u9FFF' or >= '\uFF00' and <= '\uFFEF'),
            $"{fileName} holds a Japanese character; the sentences are the Agent's.");
    }

    internal static string FindRepositoryRoot()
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

    // ---- the types hold what was said and judge nothing ---------------------------------------------

    public static Task TypesHoldTheAnswerAndMakeNoComparisonAsync()
    {
        // ADR-0050 (f): a type of the answer carries the fields and has no method of its own (no comparison of numbers,
        // no judgment). The checks that tie the fields together live in the codec.
        var allowed = new HashSet<string>(StringComparer.Ordinal)
        {
            "Equals", "GetHashCode", "ToString", "PrintMembers", "Deconstruct", "<Clone>$",
        };
        var types = typeof(WpdV3StateResult).Assembly.GetTypes()
            .Where(type => type.Namespace == "A0CameraStitcher.M3.Foundation.Hardware" && type.Name.StartsWith("WpdV3", StringComparison.Ordinal) && !type.IsEnum)
            .ToList();
        Check.True(types.Count >= 20, "The types of the answer were found.");
        foreach (var type in types)
        {
            foreach (var method in type.GetMethods(BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.Static | BindingFlags.DeclaredOnly))
            {
                if (method.IsSpecialName || allowed.Contains(method.Name))
                {
                    continue;
                }

                // The two ways to make a reply are the only methods that are not made by the compiler.
                Check.True(
                    type.Name.StartsWith("WpdV3Reply", StringComparison.Ordinal) && method.Name is "Accepted" or "Refused",
                    $"{type.Name}.{method.Name} is a method of a type of the answer.");
            }
        }

        // The numbers of the gate are as they came: nothing of the types compares them.
        var gate = new WpdV3Gate { MaxPx = 2.0, LinePx = 1.0 };
        Check.Equal(2.0, gate.MaxPx!.Value);
        Check.Equal(1.0, gate.LinePx);
        return Task.CompletedTask;
    }

    // ---- the codecs of the three versions refuse each other ---------------------------------------

    public static Task CodecsOfTheThreeVersionsRefuseEachOthersAnswersAsync()
    {
        var v3Cases = LoadCases();

        // The v2 codec and the v1 codec do not read any v3 answer: the schema is not their own.
        foreach (var sample in v3Cases)
        {
            var json = Read(sample.Response);
            var requestId = Node(sample.Response)["requestId"]!.GetValue<string>();
            if (sample.Id == "v2-envelope-refusal-read-as-version-mismatch")
            {
                // This reply comes from the v2 host. Its own readers must recognize the refusal.
                Check.Equal("WpdDualProtocolRequired", WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(json, requestId).Refusal!.ResultCode);
                Check.Equal("WpdDualProtocolRequired", WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(json, requestId, Registered).Refusal!.ResultCode);
                Check.Equal("WpdDualProtocolRequired", WpdCameraAgentProtocolV2Codec.DeserializeCompositeFrameResponse(json, requestId).Refusal!.ResultCode);
            }
            else
            {
                Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(json, requestId));
                Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(json, requestId, Registered));
                Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV2Codec.DeserializeCompositeFrameResponse(json, requestId));
            }
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolCodec.DeserializeHelloResponse(json, requestId));
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolCodec.DeserializeStateResponse(json, requestId, Registered));
        }

        // The v3 codec does not read any v2 or v1 answer either, and reads the refusal of the v2 codec as a mismatch.
        var answers = 0;
        foreach (var directory in new[] { V2FixtureDirectory, V1FixtureDirectory })
        {
            using var index = JsonDocument.Parse(ReadFrom(directory, "index.json"));
            foreach (var item in index.RootElement.GetProperty("cases").EnumerateArray())
            {
                var json = ReadFrom(directory, item.GetProperty("response").GetString()!);
                var requestId = JsonNode.Parse(json)!["requestId"]!.GetValue<string>();
                Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(json, requestId));
                Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(json, requestId, Registered));
                Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV3Codec.DeserializeCompositeFrameResponse(json, requestId));
                answers++;
            }
        }

        Check.True(answers >= 30, "The answers of the two earlier versions were read.");
        var v2Refusal = Read("v2-codec-refuses-v3-hello.response.json");
        Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(v2Refusal, "wd-0001"));
        Check.Equal("a0.camera-agent.wpd-dual.v2", Node("v2-codec-refuses-v3-hello.response.json")["schemaVersion"]!.GetValue<string>());

        // The three write different requests, and a v3 request names the v3 schema.
        var v3Hello = WpdCameraAgentProtocolV3Codec.CreateHelloRequest("r-1");
        Check.True(v3Hello != WpdCameraAgentProtocolV2Codec.CreateHelloRequest("r-1"), "A v3 hello is not a v2 hello.");
        Check.True(v3Hello != WpdCameraAgentProtocolCodec.CreateHelloRequest("r-1"), "A v3 hello is not a v1 hello.");
        Check.Equal("a0.camera-agent.wpd-dual.v3", JsonNode.Parse(v3Hello)!["schemaVersion"]!.GetValue<string>());
        Check.True(
            new[] { WpdCameraAgentProtocol.SchemaVersion, WpdCameraAgentProtocolV2.SchemaVersion, WpdCameraAgentProtocolV3.SchemaVersion }.Distinct().Count() == 3,
            "The three schemas differ.");
        Check.Equal(WpdCameraAgentProtocolV2.Marker, WpdCameraAgentProtocolV3.Marker);
        Check.Equal(3, WpdCameraAgentProtocolV3.Stage);
        Check.Equal(2, WpdCameraAgentProtocolV2.Stage);

        // The stage of the earlier header is not changed by this one.
        Check.Equal(1, WpdCameraAgentProtocol.Stage);
        return Task.CompletedTask;
    }

    // ---- requests that the client writes ----------------------------------------------------------

    public static Task PressRequestsAreWrittenFieldForFieldAsync()
    {
        var hello = Hello();
        var id = WpdCameraAgentProtocolV3Codec.NewPressId();
        const string Head =
            "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v3\",\"simulation\":false,\"marker\":\"WpdDual\",\"requestId\":\"r-1\",\"operation\":\"press\",\"payload\":{";

        Check.Equal(Head + "\"press\":\"StartLive\",\"pressId\":\"" + id + "\"}}", WpdCameraAgentProtocolV3Codec.CreatePressRequest("r-1", WpdV3Press.StartLive, id));
        Check.Equal(Head + "\"press\":\"StopLive\",\"pressId\":\"" + id + "\"}}", WpdCameraAgentProtocolV3Codec.CreatePressRequest("r-1", WpdV3Press.StopLive, id));
        Check.Equal(
            Head + "\"press\":\"CapturePair\",\"pressId\":\"" + id + "\",\"seenSerial\":7}}",
            WpdCameraAgentProtocolV3Codec.CreateCapturePairRequest("r-1", id, 7));
        Check.Equal(
            Head + "\"press\":\"ReturnToAutomatic\",\"pressId\":\"" + id + "\",\"seenSerial\":0}}",
            WpdCameraAgentProtocolV3Codec.CreateReturnToAutomaticRequest("r-1", id, 0));
        Check.Equal(
            Head + "\"press\":\"ReleaseCameraHold\",\"pressId\":\"" + id + "\",\"seenHoldSerial\":29517}}",
            WpdCameraAgentProtocolV3Codec.CreateReleaseCameraHoldRequest("r-1", id, 29517));
        Check.Equal(
            Head + "\"press\":\"ApproveCaptureSettings\",\"pressId\":\"" + id + "\",\"seenSettingsSerial\":73519}}",
            WpdCameraAgentProtocolV3Codec.CreateApproveCaptureSettingsRequest("r-1", id, 73519));

        var index = 0;
        foreach (var direction in Enum.GetValues<WpdV3StepDirection>())
        {
            foreach (var size in Enum.GetValues<WpdV3StepSize>())
            {
                var seen = index++;
                Check.Equal(
                    Head + "\"press\":\"StepPosition\",\"pressId\":\"" + id + "\",\"cameraAlias\":\"CAM-B\",\"direction\":\"" +
                    WpdCameraAgentProtocolV3.DirectionNames[(int)direction] + "\",\"size\":\"" + WpdCameraAgentProtocolV3.StepSizeNames[(int)size] +
                    "\",\"seenSerial\":" + seen + "}}",
                    WpdCameraAgentProtocolV3Codec.CreateStepPositionRequest("r-1", id, "CAM-B", direction, size, seen, hello));
            }
        }

        // The largest serials are written.
        Check.True(WpdCameraAgentProtocolV3Codec.CreateCapturePairRequest("r-1", id, int.MaxValue).Contains("\"seenSerial\":2147483647}", StringComparison.Ordinal), "The largest serial is written.");
        Check.True(WpdCameraAgentProtocolV3Codec.CreateReleaseCameraHoldRequest("r-1", id, int.MaxValue).Contains("\"seenHoldSerial\":2147483647}", StringComparison.Ordinal), "The largest hold serial is written.");
        Check.True(WpdCameraAgentProtocolV3Codec.CreateApproveCaptureSettingsRequest("r-1", id, int.MaxValue).Contains("\"seenSettingsSerial\":2147483647}", StringComparison.Ordinal), "The largest settings serial is written.");

        // A hand step goes to a movable camera only, and every request has a press ID and a request ID of the right form.
        Violates("CameraNotMovable", () => WpdCameraAgentProtocolV3Codec.CreateStepPositionRequest("r-1", id, "CAM-A", WpdV3StepDirection.Left, WpdV3StepSize.Fine, 0, hello));
        Violates("UnknownCameraAlias", () => WpdCameraAgentProtocolV3Codec.CreateStepPositionRequest("r-1", id, "cam-b", WpdV3StepDirection.Left, WpdV3StepSize.Fine, 0, hello));
        Violates("UnknownDirection", () => WpdCameraAgentProtocolV3Codec.CreateStepPositionRequest("r-1", id, "CAM-B", (WpdV3StepDirection)99, WpdV3StepSize.Fine, 0, hello));
        Violates("UnknownStepSize", () => WpdCameraAgentProtocolV3Codec.CreateStepPositionRequest("r-1", id, "CAM-B", WpdV3StepDirection.Left, (WpdV3StepSize)99, 0, hello));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateStepPositionRequest("r-1", id, "CAM-B", WpdV3StepDirection.Left, WpdV3StepSize.Fine, -1, hello));
        foreach (var write in new Func<string, string, string>[]
                 {
                     (request, press) => WpdCameraAgentProtocolV3Codec.CreateCapturePairRequest(request, press, 0),
                     (request, press) => WpdCameraAgentProtocolV3Codec.CreateReturnToAutomaticRequest(request, press, 0),
                     (request, press) => WpdCameraAgentProtocolV3Codec.CreateReleaseCameraHoldRequest(request, press, 1),
                     (request, press) => WpdCameraAgentProtocolV3Codec.CreateApproveCaptureSettingsRequest(request, press, 1),
                     (request, press) => WpdCameraAgentProtocolV3Codec.CreatePressRequest(request, WpdV3Press.StopLive, press),
                 })
        {
            Violates("InvalidPressId", () => write("r-1", new string('0', 32)));
            Violates("InvalidPressId", () => write("r-1", id.ToUpperInvariant()));
            Violates("InvalidPressId", () => write("r-1", id[..31]));
            Violates("InvalidRequestId", () => write("bad id", id));
            Violates("InvalidRequestId", () => write(string.Empty, id));
        }

        Check.True(WpdCameraAgentProtocolV3Codec.CreateCompositeFrameRequest("r-1").EndsWith("\"operation\":\"compositeFrame\",\"payload\":{}}", StringComparison.Ordinal), "compositeFrame is written with an empty payload.");
        Violates("UnknownCameraAlias", () => WpdCameraAgentProtocolV3Codec.CreateFrameRequest("r-1", "CAM-C", hello.Cameras));
        Check.Equal(
            Head + "\"press\":\"PrepareRecordingDestination\",\"pressId\":\"" + id + "\"}}",
            WpdCameraAgentProtocolV3Codec.CreatePrepareRecordingDestinationRequest("r-1", id));
        Check.True(WpdCameraAgentProtocolV3Codec.CreateRecordingDestinationPreparationRequest("r-1").EndsWith(
            "\"operation\":\"recordingDestinationPreparation\",\"payload\":{}}", StringComparison.Ordinal),
            "The recording destination state request has an empty payload.");
        Violates("InvalidPressId", () => WpdCameraAgentProtocolV3Codec.CreatePrepareRecordingDestinationRequest("r-1", new string('0', 32)));
        CheckRecordingDestinationPreparationResponses();
        return Task.CompletedTask;
    }

    internal static string RecordingDestinationPreparationResponse(string requestId, Action<JsonObject>? edit = null) =>
        Mutate("hello.response.json", root =>
        {
            root["requestId"] = requestId;
            root["resultCode"] = "RecordingDestinationPreparation";
            root["payload"] = JsonNode.Parse("""
                {"status":"idle","allowed":true,"reason":"","rows":[
                    {"alias":"CAM-A","text":"確認待ち"},{"alias":"CAM-B","text":"確認待ち"}
                ]}
                """);
            edit?.Invoke(root);
        });

    private static void CheckRecordingDestinationPreparationResponses()
    {
        const string requestId = "wd-0100";
        WpdV3Reply<WpdV3RecordingDestinationPreparation> ReadPreparation(string json) =>
            WpdCameraAgentProtocolV3Codec.DeserializeRecordingDestinationPreparationResponse(json, requestId, Registered);

        var idle = ReadPreparation(RecordingDestinationPreparationResponse(requestId)).Value!;
        Check.Equal(WpdV3RecordingDestinationPreparationStatus.Idle, idle.Status);
        Check.True(idle.Allowed, "The registered pair can be prepared.");
        Check.SequenceEqual(Registered, idle.Rows.Select(row => row.Alias));

        var running = ReadPreparation(RecordingDestinationPreparationResponse(requestId, root =>
        {
            Put(root, "status", "running");
            Put(root, "allowed", false);
            Put(root, "reason", "確認中");
        })).Value!;
        Check.Equal(WpdV3RecordingDestinationPreparationStatus.Running, running.Status);
        Check.Equal("確認中", running.Reason);

        Violates("InvalidPayload", () => ReadPreparation(RecordingDestinationPreparationResponse(requestId, root => Put(root, "status", "running"))));
        Violates("InvalidPayload", () => ReadPreparation(RecordingDestinationPreparationResponse(requestId, root => Put(root, "status", "unknown"))));
        Violates("InvalidPayload", () => ReadPreparation(RecordingDestinationPreparationResponse(requestId, root => Put(root, "allowed", false))));
        Violates("InvalidPayload", () => ReadPreparation(RecordingDestinationPreparationResponse(requestId, root => Put(root, "rows[0].alias", "CAM-B"))));
        Violates("InvalidPayload", () => ReadPreparation(RecordingDestinationPreparationResponse(requestId, root => Drop(root, "rows[1]"))));
        Violates("InvalidPayload", () => ReadPreparation(RecordingDestinationPreparationResponse(requestId, root => Put(root, "rows[0].text", @"C:\private\capture.jpg"))));
        Violates("UnexpectedField", () => ReadPreparation(RecordingDestinationPreparationResponse(requestId, root => Put(root, "rows[0].property", "memory"))));

        var hello = Hello();
        var sent = new WpdV3PressResult { Press = WpdV3Press.PrepareRecordingDestination, PressId = new string('c', 32) };
        foreach (var code in WpdCameraAgentProtocolV3.PressNotAllowedCodes)
        {
            var json = Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "code", code));
            if (code is "liveRunning" or "captureRunning" or "cameraHold" or "holdRecordUnreadable" or "settingsWriteHold")
            {
                var refusal = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(json, requestId, sent, hello).Refusal!;
                Check.Equal(hello.PressRefusals.Single(row => row.Code == code).Text, refusal.Text);
            }
            else
            {
                Violates("InvalidPayload", () => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(json, requestId, sent, hello));
            }
        }
    }

    // ---- envelope and fields: what the earlier versions refuse, this one refuses -------------------

    public static Task BrokenAnswersAreViolationsAsync()
    {
        var helloId = RequestIdOf("hello.request.json");
        var stateId = RequestIdOf("state.request.json");
        var frameId = RequestIdOf("frame.request.json");
        var compositeId = RequestIdOf("composite-frame.request.json");

        void Hello(string json) => WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(json, helloId);
        void Frame(string json) => WpdCameraAgentProtocolV3Codec.DeserializeFrameResponse(json, frameId, "CAM-A", Registered);
        void Composite(string json) => WpdCameraAgentProtocolV3Codec.DeserializeCompositeFrameResponse(json, compositeId);

        // Envelope.
        Violates("MalformedEnvelope", () => Hello(string.Empty));
        Violates("MalformedEnvelope", () => Hello("[]"));
        Violates("MalformedEnvelope", () => Hello(Read("hello.response.json") + new string(' ', 1024 * 1024)));
        Violates("MalformedEnvelope", () => Hello(Read("hello.response.json").Replace("\"success\": true,", "\"success\": true,/*x*/", StringComparison.Ordinal)));
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => root["extra"] = true)));
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => root.Remove("success"))));
        Violates("UnexpectedField", () => Hello(Read("hello.response.json").Replace("\"success\": true,", "\"success\": true, \"success\": true,", StringComparison.Ordinal)));
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root => root["success"] = "true")));
        Violates("WpdDualProtocolRequired", () => Hello(Mutate("hello.response.json", root => root["simulation"] = true)));
        Violates("WpdDualProtocolRequired", () => Hello(Mutate("hello.response.json", root => root["marker"] = "HardwareBinding")));
        Violates("WpdDualProtocolRequired", () => Hello(Mutate("hello.response.json", root => root["schemaVersion"] = "a0.camera-agent.wpd-dual.v2")));
        Violates("WpdDualProtocolRequired", () => Hello(Mutate("hello.response.json", root => root["schemaVersion"] = "a0.camera-agent.wpd-dual.v4")));
        Violates("RequestIdMismatch", () => Hello(Mutate("hello.response.json", root => root["requestId"] = "wd-9999")));
        Violates("UnexpectedResultCode", () => Hello(Mutate("hello.response.json", root => root["resultCode"] = "AgentState")));
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root => root["payload"] = new JsonArray())));
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root => Put(root, "cameras", "CAM-A"))));

        // A refusal that is not defined for the operation, or that carries a sentence of its own.
        Violates("UnexpectedResultCode", () => Hello(Mutate("refuse-capture-live-not-running.response.json", root => root["requestId"] = helloId)));
        Violates("RequestIdMismatch", () => Hello(Mutate("refuse-too-large.response.json", root => root["resultCode"] = "PressIdTableFull")));
        Violates("UnexpectedResultCode", () => Hello(Mutate("refuse-too-large.response.json", root =>
        {
            root["requestId"] = helloId;
            root["resultCode"] = "PressIdTableFull";
        })));
        Violates("InvalidPayload", () => Hello(Mutate("refuse-too-large.response.json", root => Put(root, "detail", "the request is larger than 65536 bytes"))));
        Violates("UnexpectedField", () => Hello(Mutate("refuse-too-large.response.json", root => Put(root, "code", "x"))));

        // Pictures.
        Violates("UnexpectedField", () => Frame(Mutate("frame.response.json", root => Drop(root, "frameBytes"))));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => Put(root, "cameraAlias", "CAM-B"))));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => Put(root, "frameNumber", 0))));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => Put(root, "width", 1025))));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => Put(root, "frameBytes", 262145))));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => Put(root, "frameBase64", "AAAA"))));
        Violates("InvalidPayload", () => Frame(Mutate("frame.response.json", root => Put(root, "frameBytes", 643))));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame.response.json", root => Put(root, "placementSerial", -1))));
        Violates("InvalidFieldType", () => Composite(Mutate("composite-frame.response.json", root => Put(root, "placementSerial", "0"))));
        Violates("UnexpectedField", () => Composite(Read("composite-frame-seam-missing.response.json")));
        Violates("InvalidPayload", () => Composite(Read("composite-frame-seam-outside.response.json")));
        Violates("InvalidPayload", () => Composite(Mutate("composite-frame.response.json", root => Put(root, "seamColumn", -1))));
        Violates("InvalidFieldType", () => Composite(Mutate("composite-frame.response.json", root => Put(root, "seamColumn", "16"))));
        foreach (var column in new[] { 0, 31 })
        {
            var json = Mutate("composite-frame.response.json", root => Put(root, "seamColumn", column));
            Check.Equal(column, WpdCameraAgentProtocolV3Codec.DeserializeCompositeFrameResponse(json, compositeId).Value!.SeamColumn);
        }
        Violates("UnexpectedField", () => Composite(Mutate("composite-frame.response.json", root => Put(root, "extra", 1))));

        // The request ID that an answer is read against is a fault of the caller when it is malformed.
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(Read("hello.response.json"), "bad id"));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializeFrameResponse(Read("frame.response.json"), frameId, "CAM-C", Registered));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(Read("state-live.response.json"), stateId, ["CAM-A", "CAM-A"]));
        return Task.CompletedTask;
    }
}
