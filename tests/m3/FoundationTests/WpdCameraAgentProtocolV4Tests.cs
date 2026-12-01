using System.Reflection;
using System.Runtime.CompilerServices;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// Tests for the C# side of <c>a0.camera-agent.wpd-dual.v4</c> (Issues #351 and #434, stage 4). They read the samples
/// under <c>tests/fixtures/wpd-camera-agent-v4</c>, which the C++ codec's tests read too (the same index, the same
/// codes). A case the C# side cannot write (a request the client refuses to build) is checked from the other end: the
/// client's own refusal, and the answer the Agent gives to it. The samples that break one check of the document's
/// "client verification" (the index names the check of each) are read here and must each be refused; the checks of the calibration (16 to 26) are also
/// broken one at a time by editing a right sample.
/// </summary>
static class WpdCameraAgentProtocolV4Tests
{
    private static readonly string FixtureDirectory =
        Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v4");

    private static readonly string V3FixtureDirectory =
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

    // ---- editing a sample by a path from the payload: "calibration.outcome.images[1].part" ---------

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
        string? ReaderVerdict,
        int? Violates)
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
                item.TryGetProperty("readerVerdict", out var verdict) ? verdict.GetString() : null,
                item.TryGetProperty("violates", out var violates) ? violates.GetInt32() : null));
        }

        return cases;
    }

    private static List<string> IndexList(JsonElement root, string name) =>
        [.. root.GetProperty(name).EnumerateArray().Select(item => item.GetString()!)];

    internal static WpdV4HelloResult Hello()
    {
        var reply = WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(Read("hello.response.json"), RequestIdOf("hello.request.json"));
        Check.True(reply.Succeeded, "The hello sample must be accepted.");
        return reply.Value!;
    }

    private static int IntOr(JsonObject payload, string name, int fallback) =>
        payload[name] is JsonValue value && value.TryGetValue<int>(out var number) ? number : fallback;

    // The press a request file stands for (what the client sends, and what the answer must repeat). A request that
    // is broken on purpose is read as far as it can be: a missing or wrong serial becomes the nearest right one.
    internal static WpdV4PressResult SentOf(string requestFile)
    {
        var payload = Node(requestFile)["payload"]!.AsObject();
        var index = WpdCameraAgentProtocolV4.PressNames.Required.ToList().IndexOf(payload["press"]?.GetValue<string>() ?? string.Empty);
        var press = index < 0 ? WpdV4Press.StartLive : (WpdV4Press)index;
        var pressId = payload["pressId"]!.GetValue<string>();
        var shot = WpdCameraAgentProtocolV4.ShotNames.ToList().IndexOf(payload["shot"]?.GetValue<string>() ?? string.Empty);
        var decision = WpdCameraAgentProtocolV4.DecisionNames.ToList().IndexOf(payload["decision"]?.GetValue<string>() ?? string.Empty);
        return press switch
        {
            WpdV4Press.StepPosition => new WpdV4PressResult
            {
                Press = press,
                PressId = pressId,
                CameraAlias = payload["cameraAlias"]!.GetValue<string>(),
                Direction = (WpdV4StepDirection)WpdCameraAgentProtocolV4.DirectionNames.ToList().IndexOf(payload["direction"]!.GetValue<string>()),
                Size = (WpdV4StepSize)WpdCameraAgentProtocolV4.StepSizeNames.ToList().IndexOf(payload["size"]!.GetValue<string>()),
                SeenSerial = IntOr(payload, "seenSerial", 0),
            },
            WpdV4Press.CapturePair or WpdV4Press.ReturnToAutomatic => new WpdV4PressResult
            {
                Press = press,
                PressId = pressId,
                SeenSerial = IntOr(payload, "seenSerial", 0),
            },
            WpdV4Press.ReleaseCameraHold => new WpdV4PressResult
            {
                Press = press,
                PressId = pressId,
                SeenHoldSerial = Math.Max(1, IntOr(payload, "seenHoldSerial", 1)),
            },
            WpdV4Press.ApproveCaptureSettings => new WpdV4PressResult
            {
                Press = press,
                PressId = pressId,
                SeenSettingsSerial = Math.Max(1, IntOr(payload, "seenSettingsSerial", 1)),
            },
            WpdV4Press.RecalibrationShoot => new WpdV4PressResult
            {
                Press = press,
                PressId = pressId,
                Shot = (WpdV4Shot)Math.Max(0, shot),
                SeenFlowSerial = Math.Max(1, IntOr(payload, "seenFlowSerial", 1)),
            },
            WpdV4Press.RecalibrationAbort or WpdV4Press.RecalibrationLeave => new WpdV4PressResult
            {
                Press = press,
                PressId = pressId,
                SeenFlowSerial = Math.Max(1, IntOr(payload, "seenFlowSerial", 1)),
            },
            WpdV4Press.RecalibrationDecide => new WpdV4PressResult
            {
                Press = press,
                PressId = pressId,
                Decision = (WpdV4Decision)Math.Max(0, decision),
                SeenFlowSerial = Math.Max(1, IntOr(payload, "seenFlowSerial", 1)),
                SeenOutcomeId = Math.Max(1, IntOr(payload, "seenOutcomeId", 1)),
            },
            _ => new WpdV4PressResult { Press = press, PressId = pressId },
        };
    }

    // A value of the request for the writer: a missing or wrong one becomes one the writer refuses.
    private static int IntOfRequest(JsonObject payload, string name) => IntOr(payload, name, -1);

    // Writes the request this client would write for a sample request file. Throws a protocol violation when the
    // client refuses to write it, and an InvalidOperationException when the sample is not a request it can write.
    internal static string Create(string requestFile, IReadOnlyList<string> registeredAliases)
    {
        var request = Node(requestFile);
        var requestId = request["requestId"]!.GetValue<string>();
        var payload = request["payload"]!.AsObject();
        return request["operation"]!.GetValue<string>() switch
        {
            "hello" => WpdCameraAgentProtocolV4Codec.CreateHelloRequest(requestId),
            "state" => WpdCameraAgentProtocolV4Codec.CreateStateRequest(requestId),
            "compositeFrame" => WpdCameraAgentProtocolV4Codec.CreateCompositeFrameRequest(requestId),
            "frame" => WpdCameraAgentProtocolV4Codec.CreateFrameRequest(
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
                return WpdCameraAgentProtocolV4Codec.CreatePressRequest(requestId, name == "StartLive" ? WpdV4Press.StartLive : WpdV4Press.StopLive, pressId);
            case "StepPosition":
            {
                var sent = SentOf(requestFile);
                return WpdCameraAgentProtocolV4Codec.CreateStepPositionRequest(
                    requestId, pressId, sent.CameraAlias!, sent.Direction!.Value, sent.Size!.Value, sent.SeenSerial!.Value, Hello());
            }

            case "CapturePair":
                return WpdCameraAgentProtocolV4Codec.CreateCapturePairRequest(requestId, pressId, IntOfRequest(payload, "seenSerial"));
            case "ReturnToAutomatic":
                return WpdCameraAgentProtocolV4Codec.CreateReturnToAutomaticRequest(requestId, pressId, IntOfRequest(payload, "seenSerial"));
            case "ReleaseCameraHold":
                return WpdCameraAgentProtocolV4Codec.CreateReleaseCameraHoldRequest(requestId, pressId, IntOfRequest(payload, "seenHoldSerial"));
            case "ApproveCaptureSettings":
                return WpdCameraAgentProtocolV4Codec.CreateApproveCaptureSettingsRequest(requestId, pressId, IntOfRequest(payload, "seenSettingsSerial"));
            case "RecalibrationOpen":
                return WpdCameraAgentProtocolV4Codec.CreateRecalibrationOpenRequest(requestId, pressId);
            case "RecalibrationShoot":
                return WpdCameraAgentProtocolV4Codec.CreateRecalibrationShootRequest(
                    requestId,
                    pressId,
                    (WpdV4Shot)WpdCameraAgentProtocolV4.ShotNames.ToList().IndexOf(payload["shot"]?.GetValue<string>() ?? string.Empty),
                    IntOfRequest(payload, "seenFlowSerial"));
            case "RecalibrationAbort":
                return WpdCameraAgentProtocolV4Codec.CreateRecalibrationAbortRequest(requestId, pressId, IntOfRequest(payload, "seenFlowSerial"));
            case "RecalibrationDecide":
                return WpdCameraAgentProtocolV4Codec.CreateRecalibrationDecideRequest(
                    requestId,
                    pressId,
                    (WpdV4Decision)WpdCameraAgentProtocolV4.DecisionNames.ToList().IndexOf(payload["decision"]?.GetValue<string>() ?? string.Empty),
                    IntOfRequest(payload, "seenFlowSerial"),
                    IntOfRequest(payload, "seenOutcomeId"));
            case "RecalibrationLeave":
                return WpdCameraAgentProtocolV4Codec.CreateRecalibrationLeaveRequest(requestId, pressId, IntOfRequest(payload, "seenFlowSerial"));
            default:
                throw new InvalidOperationException("The client has no such press.");
        }
    }

    private static WpdV4Reply<WpdV4StateResult> ReadState(string json) =>
        WpdCameraAgentProtocolV4Codec.DeserializeStateResponse(json, RequestIdOf("state.request.json"), Registered);

    private static void State(string json) => ReadState(json);

    // What the reader of the answers says of a sample: valid, invalid, or a version mismatch (the document's three
    // verdicts). Only the answer to a first hello can be a version mismatch.
    private static WpdV4AnswerVerdict Classify(SampleCase sample, WpdV4HelloResult hello, bool firstHello = true)
    {
        var requestId = RequestIdOf(sample.RequestFile);
        var json = Read(sample.Response);
        try
        {
            switch (sample.Operation)
            {
                case "hello":
                    return WpdCameraAgentProtocolV4Codec.ReadHelloAnswer(json, requestId, firstHello).Verdict;
                case "state":
                    WpdCameraAgentProtocolV4Codec.DeserializeStateResponse(json, requestId, Registered);
                    break;
                case "press":
                    WpdCameraAgentProtocolV4Codec.DeserializePressResponse(json, requestId, SentOf(sample.RequestFile), hello);
                    break;
                default:
                    throw new InvalidOperationException($"{sample.Id}: no reader for this operation.");
            }

            return WpdV4AnswerVerdict.Valid;
        }
        catch (HardwareProtocolViolationException exception)
        {
            return string.Equals(exception.ErrorCode, "WpdDualProtocolRequired", StringComparison.Ordinal)
                ? WpdV4AnswerVerdict.VersionMismatch
                : WpdV4AnswerVerdict.Invalid;
        }
    }

    // ---- the tables --------------------------------------------------------------------------------

    public static Task TablesAreTheTablesOfTheIndexAsync()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var root = document.RootElement;
        Check.Equal(WpdCameraAgentProtocolV4.SchemaVersion, root.GetProperty("schemaVersion").GetString());
        Check.Equal(WpdCameraAgentProtocolV4.Marker, root.GetProperty("marker").GetString());
        var limits = root.GetProperty("limits");
        Check.Equal(WpdCameraAgentProtocolV4.MaximumRequestBytes, limits.GetProperty("maxRequestBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumResponseBytes, limits.GetProperty("maxResponseBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumFrameBytes, limits.GetProperty("maxFrameBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumFrameDimension, limits.GetProperty("maxFrameWidth").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumFrameDimension, limits.GetProperty("maxFrameHeight").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumCompositeFrameBytes, limits.GetProperty("maxCompositeFrameBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumCompositeFrameDimension, limits.GetProperty("maxCompositeFrameWidth").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumCompositeFrameDimension, limits.GetProperty("maxCompositeFrameHeight").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumTextBytes, limits.GetProperty("maxTextBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumCompositeRows, limits.GetProperty("maxCompositeRows").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumRows, limits.GetProperty("maxCalibrationRows").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumCameraCount, limits.GetProperty("maxCameras").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumHolds, limits.GetProperty("maxHolds").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumImages, limits.GetProperty("maxImages").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumWarnings, limits.GetProperty("maxWarnings").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumCalibrationChoices, limits.GetProperty("maxCalibrationChoices").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumOutcomeImages, limits.GetProperty("maxOutcomeImages").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumPressRefusals, limits.GetProperty("maxPressRefusals").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumPresses, limits.GetProperty("maxPresses").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.MaximumCounter, limits.GetProperty("maxCounter").GetInt32());
        Check.Equal(31, limits.GetProperty("holdSerialBits").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV4.PressNames.Required.Count, IndexList(root, "presses").Count);
        Check.Equal(WpdCameraAgentProtocolV4.PressNotAllowedCodes.Count, IndexList(root, "pressNotAllowedCodes").Count);

        Check.SequenceEqual(WpdCameraAgentProtocolV4.DirectionNames, IndexList(root, "directions"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.StepSizeNames, IndexList(root, "sizes"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.PressNames.Required, IndexList(root, "presses"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.HoldKinds, IndexList(root, "holdKinds"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.GroupHoldKinds, IndexList(root, "groupHoldKinds"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.HoldCauses, IndexList(root, "holdCauses"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.PlacementSources, IndexList(root, "placementSources"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.CaptureStatuses, IndexList(root, "captureStatuses"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.CapturePurposes, IndexList(root, "capturePurposes"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.ResultKinds, IndexList(root, "resultKinds"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.CameraSides, IndexList(root, "cameraSides"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.Choices, IndexList(root, "choices"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.WarningCodes, IndexList(root, "warningCodes"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.PhotoCorrectionCodes, IndexList(root, "photoCorrectionCodes"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.SettingsStatuses, IndexList(root, "settingsStatuses"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.PhotoTiltStates, IndexList(root, "photoTiltStates"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.PhotoTiltFigures, IndexList(root, "photoTiltFigures"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.CalibrationPhases, IndexList(root, "calibrationPhases"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.CalibrationActions, IndexList(root, "calibrationChoiceActions"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.ShotNames, IndexList(root, "calibrationShots"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.DecisionNames, IndexList(root, "calibrationDecisions"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.OutcomeVerdicts, IndexList(root, "outcomeVerdicts"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.UnverifiedKinds, IndexList(root, "unverifiedKinds"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.OutcomeImageParts, IndexList(root, "outcomeImageParts"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.InForceMarks, IndexList(root, "inForceMarks"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.CalibrationRowKinds, IndexList(root, "calibrationRowKinds"));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.PressNotAllowedCodes, IndexList(root, "pressNotAllowedCodes"));

        // The two verdicts of the index are names of the three verdicts of the reader (the third is "valid").
        var readerVerdicts = IndexList(root, "readerVerdicts");
        Check.SequenceEqual(new[] { "versionMismatch", "invalid" }, readerVerdicts);
        foreach (var verdict in readerVerdicts)
        {
            Check.True(Enum.GetNames<WpdV4AnswerVerdict>().Any(name => string.Equals(name, verdict, StringComparison.OrdinalIgnoreCase)), $"The verdict '{verdict}' is a verdict of the reader.");
        }

        Check.Equal(3, Enum.GetNames<WpdV4AnswerVerdict>().Length);

        Check.Equal(WpdCameraAgentProtocolV4.PressNames.Required.Count, root.GetProperty("pressCodes").EnumerateObject().Count());
        foreach (var press in root.GetProperty("pressCodes").EnumerateObject())
        {
            // The codes of each press, in the order the Agent decides them.
            Check.SequenceEqual(
                press.Value.EnumerateArray().Select(item => item.GetString()!),
                WpdCameraAgentProtocolV4.PressCodes[press.Name]);
        }

        // Every code a press may be refused with is in the list of codes, and every code of the list is used.
        var used = WpdCameraAgentProtocolV4.PressCodes.Values.SelectMany(codes => codes).Distinct().ToList();
        Check.Equal(WpdCameraAgentProtocolV4.PressNotAllowedCodes.Count, used.Count);
        Check.True(used.All(code => WpdCameraAgentProtocolV4.PressNotAllowedCodes.Contains(code)), "Every press code is in the list.");

        // The enums keep the order of the wire names, so that an index can be turned into the enum.
        AssertEnumFollows<WpdV4Press>(WpdCameraAgentProtocolV4.PressNames.Required);
        AssertEnumFollows<WpdV4StepDirection>(WpdCameraAgentProtocolV4.DirectionNames);
        AssertEnumFollows<WpdV4StepSize>(WpdCameraAgentProtocolV4.StepSizeNames);
        AssertEnumFollows<WpdV4CompositeStatus>(WpdCameraAgentProtocolV4.CompositeStatuses);
        AssertEnumFollows<WpdV4PlacementSource>(WpdCameraAgentProtocolV4.PlacementSources);
        AssertEnumFollows<WpdV4LevelMark>(WpdCameraAgentProtocolV4.LevelMarks);
        AssertEnumFollows<WpdV4PhotoTiltState>(WpdCameraAgentProtocolV4.PhotoTiltStates);
        AssertEnumFollows<WpdV4PhotoTiltFigure>(WpdCameraAgentProtocolV4.PhotoTiltFigures);
        AssertEnumFollows<WpdV4CaptureStatus>(WpdCameraAgentProtocolV4.CaptureStatuses);
        AssertEnumFollows<WpdV4CapturePurpose>(WpdCameraAgentProtocolV4.CapturePurposes);
        AssertEnumFollows<WpdV4ResultKind>(WpdCameraAgentProtocolV4.ResultKinds);
        AssertEnumFollows<WpdV4CameraSide>(WpdCameraAgentProtocolV4.CameraSides);
        AssertEnumFollows<WpdV4Choice>(WpdCameraAgentProtocolV4.Choices);
        AssertEnumFollows<WpdV4ImageRole>(WpdCameraAgentProtocolV4.ImageRoles);
        AssertEnumFollows<WpdV4HoldKind>(WpdCameraAgentProtocolV4.HoldKinds);
        AssertEnumFollows<WpdV4HoldCause>(WpdCameraAgentProtocolV4.HoldCauses);
        AssertEnumFollows<WpdV4SettingsStatus>(WpdCameraAgentProtocolV4.SettingsStatuses);
        AssertEnumFollows<WpdV4CalibrationPhase>(WpdCameraAgentProtocolV4.CalibrationPhases);
        AssertEnumFollows<WpdV4CalibrationAction>(WpdCameraAgentProtocolV4.CalibrationActions);
        AssertEnumFollows<WpdV4Shot>(WpdCameraAgentProtocolV4.ShotNames);
        AssertEnumFollows<WpdV4Decision>(WpdCameraAgentProtocolV4.DecisionNames);
        AssertEnumFollows<WpdV4OutcomeVerdict>(WpdCameraAgentProtocolV4.OutcomeVerdicts);
        AssertEnumFollows<WpdV4UnverifiedKind>(WpdCameraAgentProtocolV4.UnverifiedKinds);
        AssertEnumFollows<WpdV4OutcomePart>(WpdCameraAgentProtocolV4.OutcomeImageParts);
        AssertEnumFollows<WpdV4InForceMark>(WpdCameraAgentProtocolV4.InForceMarks);

        // The refusal sentences are the list of the samples, in its order and word for word.
        using var details = JsonDocument.Parse(Read("refusal-details.json"));
        var listed = details.RootElement.GetProperty("refusals").EnumerateArray()
            .Select(item => (Code: item.GetProperty("code").GetString()!, Detail: item.GetProperty("detail").GetString()!))
            .ToList();
        Check.Equal(listed.Count, WpdCameraAgentProtocolV4.RefusalDetails.Count);
        foreach (var (code, detail) in listed)
        {
            Check.True(WpdCameraAgentProtocolV4.RefusalDetails.TryGetValue(code, out var own), $"The refusal '{code}' has a sentence.");
            Check.Equal(detail, own!);
        }

        // The sentence of the previous version's refusal, which the first hello reads as a version mismatch.
        Check.Equal(
            Node("v3-codec-refuses-v4-hello.response.json")["payload"]!["detail"]!.GetValue<string>(),
            WpdCameraAgentProtocolV4.PreviousProtocolRequiredDetail);
        Check.Equal(
            Node("v3-codec-refuses-v4-hello.response.json")["schemaVersion"]!.GetValue<string>(),
            WpdCameraAgentProtocolV4.PreviousSchemaVersion);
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
        Check.True(accepted.Count > 0 && accepted.Any(sample => sample.Operation == "state") && accepted.Any(sample => sample.Operation == "press"), "The index has accepted samples.");

        byte[]? frameJpeg = null;
        byte[]? compositeJpeg = null;
        var pressesSeen = new HashSet<string>();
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
                    var reply = WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(json, requestId);
                    Check.True(reply.Succeeded, $"{sample.Id}: hello must be accepted.");
                    var hello = reply.Value!;
                    var expected = Node(sample.Response)["payload"]!.AsObject();
                    Check.Equal(WpdCameraAgentProtocolV4.Stage, hello.Stage);
                    Check.SequenceEqual(Registered, hello.Cameras);
                    Check.SequenceEqual(WpdCameraAgentProtocolV4.PressNames.Required, hello.Presses);
                    Check.SequenceEqual(new[] { "CAM-B" }, hello.MovableCameras);
                    Check.Equal(2, hello.Sizes.Count);
                    Check.Equal(WpdV4StepSize.Fine, hello.Sizes[0].Size);
                    Check.Equal(WpdV4StepSize.Coarse, hello.Sizes[1].Size);
                    for (var index = 0; index < 2; index++)
                    {
                        // The amounts are shown as the Agent wrote them.
                        Check.Equal(expected["stepPosition"]!["sizes"]![index]!["text"]!.GetValue<string>(), hello.Sizes[index].Text);
                    }

                    Check.SequenceEqual(WpdCameraAgentProtocolV4.PressNotAllowedCodes, hello.PressRefusals.Select(row => row.Code));
                    for (var index = 0; index < hello.PressRefusals.Count; index++)
                    {
                        // The sentences of the refusal table are shown as the Agent wrote them.
                        Check.Equal(expected["pressRefusals"]![index]!["text"]!.GetValue<string>(), hello.PressRefusals[index].Text);
                    }

                    // The reader says the same: valid, and the first hello is no version mismatch.
                    Check.Equal(WpdV4AnswerVerdict.Valid, WpdCameraAgentProtocolV4Codec.ReadHelloAnswer(json, requestId, firstHello: true).Verdict);
                    break;
                }

                case "state":
                {
                    var reply = WpdCameraAgentProtocolV4Codec.DeserializeStateResponse(json, requestId, Registered);
                    Check.True(reply.Succeeded, $"{sample.Id}: state must be accepted.");
                    CheckState(sample.Id, reply.Value!, Node(sample.Response)["payload"]!.AsObject());
                    break;
                }

                case "press":
                {
                    var sent = SentOf(sample.RequestFile);
                    var reply = WpdCameraAgentProtocolV4Codec.DeserializePressResponse(json, requestId, sent, Hello());
                    Check.True(reply.Succeeded, $"{sample.Id}: the press must be accepted.");
                    Check.Equal(sent.Press, reply.Value!.Press);
                    Check.Equal(sent.PressId, reply.Value.PressId);
                    pressesSeen.Add(WpdCameraAgentProtocolV4.PressNames.Required[(int)sent.Press]);
                    break;
                }

                case "frame":
                {
                    var alias = Node(sample.RequestFile)["payload"]!["cameraAlias"]!.GetValue<string>();
                    var reply = WpdCameraAgentProtocolV4Codec.DeserializeFrameResponse(json, requestId, alias, Registered);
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
                    var reply = WpdCameraAgentProtocolV4Codec.DeserializeCompositeFrameResponse(json, requestId);
                    Check.True(reply.Succeeded, $"{sample.Id}: the composite frame must be accepted.");
                    var expected = Node(sample.Response)["payload"]!.AsObject();
                    var composite = reply.Value!;
                    Check.Equal(expected["frameBytes"]!.GetValue<int>(), composite.Jpeg.Length);
                    Check.Equal(expected["frameNumber"]!.GetValue<int>(), composite.FrameNumber);
                    Check.Equal(expected["placementSerial"]!.GetValue<int>(), composite.PlacementSerial);
                    compositeJpeg = composite.Jpeg;
                    break;
                }

                default:
                    throw new InvalidOperationException($"{sample.Id}: unknown operation in the sample index.");
            }

            Console.WriteLine($"  wpd-v4-case {sample.Id}: accepted");
        }

        Check.SequenceEqual(WpdCameraAgentProtocolV4.PressNames.Required.Order(StringComparer.Ordinal), pressesSeen.Order(StringComparer.Ordinal));
        Check.True(frameJpeg is not null && compositeJpeg is not null && frameJpeg.SequenceEqual(compositeJpeg),
            "The frame sample and the composite frame sample hold the same picture.");
        return Task.CompletedTask;
    }

    // What was read is what was said: the values that the screen and the record will use, against the sample.
    private static void CheckState(string id, WpdV4StateResult state, JsonObject expected)
    {
        Check.SequenceEqual(Registered, state.Cameras.Select(camera => camera.Alias));
        Check.SequenceEqual(Registered, state.Level.Select(entry => entry.Alias));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.PressNames.Required, state.Presses.Select(press => press.Press.ToString()));

        var presses = expected["presses"]!.AsArray();
        Check.Equal(WpdCameraAgentProtocolV4.PressNames.Required.Count, presses.Count);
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
        Check.Equal(placement["source"]!.GetValue<string>(), WpdCameraAgentProtocolV4.PlacementSources[(int)state.Placement.Source]);
        Check.Equal(placement["serial"]!.GetValue<int>(), state.Placement.Serial);

        var level = expected["level"]!.AsArray();
        for (var index = 0; index < level.Count; index++)
        {
            var tilt = level[index]!["photoTilt"]!;
            Check.Equal(level[index]!["text"]!.GetValue<string>(), state.Level[index].Text);
            Check.Equal(tilt["state"]!.GetValue<string>(), WpdCameraAgentProtocolV4.PhotoTiltStates[(int)state.Level[index].PhotoTilt.State]);
            Check.Equal(tilt["figure"]!.GetValue<string>(), WpdCameraAgentProtocolV4.PhotoTiltFigures[(int)state.Level[index].PhotoTilt.Figure]);
            Check.Equal(tilt["old"]!.GetValue<bool>(), state.Level[index].PhotoTilt.Old);
            Check.SequenceEqual(
                tilt["text"]!.AsArray().Select(line => line!.GetValue<string>()),
                state.Level[index].PhotoTilt.Text);
        }

        var capture = expected["capture"]!.AsObject();
        Check.Equal(capture["status"]!.GetValue<string>(), WpdCameraAgentProtocolV4.CaptureStatuses[(int)state.Capture.Status]);
        Check.Equal(capture["purpose"]!.GetValue<string>(), WpdCameraAgentProtocolV4.CapturePurposes[(int)state.Capture.Purpose]);
        Check.Equal(capture["allowed"]!["code"]!.GetValue<string>(), state.Capture.Allowed.Code);
        Check.Equal(capture["allowed"]!["allowed"]!.GetValue<bool>(), state.Capture.Allowed.Allowed);
        Check.Equal(capture["result"] is null, state.Capture.Result is null);
        if (capture["result"] is JsonObject result && state.Capture.Result is { } read)
        {
            Check.Equal(result["runId"]!.GetValue<string>(), read.RunId);
            Check.Equal(result["kind"]!.GetValue<string>(), WpdCameraAgentProtocolV4.ResultKinds[(int)read.Kind]);
            Check.Equal(result["cameraSide"]!.GetValue<string>(), WpdCameraAgentProtocolV4.CameraSides[(int)read.CameraSide]);
            Check.SequenceEqual(
                result["choices"]!.AsArray().Select(choice => choice!.GetValue<string>()),
                read.Choices.Select(choice => WpdCameraAgentProtocolV4.Choices[(int)choice]));
            Check.SequenceEqual(
                result["warnings"]!.AsArray().Select(warning => warning!["code"]!.GetValue<string>()),
                read.Warnings.Select(warning => warning.Code));
            Check.SequenceEqual(
                result["warnings"]!.AsArray().Select(warning => warning!["text"]!.GetValue<string>()),
                read.Warnings.Select(warning => warning.Text));
            Check.SequenceEqual(
                result["rows"]!.AsArray().Select(row => row!["kind"]!.GetValue<string>()),
                read.Rows.Select(row => row.Kind));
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
            Check.Equal(holds[index]!["kind"]!.GetValue<string>(), WpdCameraAgentProtocolV4.HoldKinds[(int)state.Holds[index].Kind]);
            Check.Equal(holds[index]!["action"]!.GetValue<string>(), state.Holds[index].Action);
            Check.Equal(holds[index]!["rows"]!.AsArray().Count, state.Holds[index].Rows.Count);
            Check.Equal(holds[index]!["resultRows"]!.AsArray().Count, state.Holds[index].ResultRows.Count);
            Check.Equal(holds[index]!["confirm"]!["accept"]!.GetValue<string>(), state.Holds[index].Confirm.Accept);
        }

        Check.Equal(expected["holdsReadable"]!.GetValue<bool>(), state.HoldsReadable);

        var settings = expected["settings"]!.AsObject();
        Check.Equal(settings["status"]!.GetValue<string>(), WpdCameraAgentProtocolV4.SettingsStatuses[(int)state.Settings.Status]);
        Check.Equal(settings["settingsSerial"]!.GetValue<int>(), state.Settings.SettingsSerial);
        Check.Equal(settings["action"]!.GetValue<string>(), state.Settings.Action);

        CheckCalibration(id, state.Calibration, expected["calibration"]!.AsObject());
    }

    private static void CheckRows(string id, JsonNode? expected, IReadOnlyList<WpdV4Row> read)
    {
        var rows = expected!.AsArray();
        Check.Equal(rows.Count, read.Count);
        for (var index = 0; index < rows.Count; index++)
        {
            Check.Equal(rows[index]!["kind"]!.GetValue<string>(), read[index].Kind);
            Check.Equal(rows[index]!["text"]!.GetValue<string>(), read[index].Text);
        }

        _ = id;
    }

    // The calibration as it was said: the phase, the choices in their order with the Agent's words, the outcome, the
    // mark in force and the suggestion.
    private static void CheckCalibration(string id, WpdV4Calibration read, JsonObject expected)
    {
        Check.Equal(expected["phase"]!.GetValue<string>(), WpdCameraAgentProtocolV4.CalibrationPhases[(int)read.Phase]);
        Check.Equal(expected["flowSerial"]!.GetValue<int>(), read.FlowSerial);
        Check.Equal(expected["busy"]!.GetValue<bool>(), read.Busy);
        CheckRows(id, expected["entryRows"], read.EntryRows);
        CheckRows(id, expected["rows"], read.Rows);

        var choices = expected["choices"]!.AsArray();
        Check.Equal(choices.Count, read.Choices.Count);
        for (var index = 0; index < choices.Count; index++)
        {
            Check.Equal(choices[index]!["action"]!.GetValue<string>(), WpdCameraAgentProtocolV4.CalibrationActions[(int)read.Choices[index].Action]);
            Check.Equal(choices[index]!["label"]!.GetValue<string>(), read.Choices[index].Label);
            Check.Equal(choices[index]!["enabled"]!.GetValue<bool>(), read.Choices[index].Enabled);
            Check.Equal(choices[index]!["reason"]!.GetValue<string>(), read.Choices[index].Reason);
            Check.Equal(choices[index]!["safe"]!.GetValue<bool>(), read.Choices[index].Safe);
        }

        Check.Equal(expected["outcome"] is null, read.Outcome is null);
        if (expected["outcome"] is JsonObject outcome && read.Outcome is { } readOutcome)
        {
            Check.Equal(outcome["outcomeId"]!.GetValue<int>(), readOutcome.OutcomeId);
            Check.Equal(outcome["verdict"]!.GetValue<string>(), WpdCameraAgentProtocolV4.OutcomeVerdicts[(int)readOutcome.Verdict]);
            Check.Equal(outcome["unverifiedKind"]!.GetValue<string>(), WpdCameraAgentProtocolV4.UnverifiedKinds[(int)readOutcome.UnverifiedKind]);
            Check.Equal(outcome["runId"]!.GetValue<string>(), readOutcome.RunId);
            var images = outcome["images"]!.AsArray();
            Check.Equal(images.Count, readOutcome.Images.Count);
            for (var index = 0; index < images.Count; index++)
            {
                Check.Equal(images[index]!["part"]!.GetValue<string>(), WpdCameraAgentProtocolV4.OutcomeImageParts[(int)readOutcome.Images[index].Part]);
                Check.Equal(images[index]!["sha256"]!.GetValue<string>(), readOutcome.Images[index].Sha256);
                Check.Equal(images[index]!["bytes"]!.GetValue<int>(), readOutcome.Images[index].Bytes);
            }

            Check.Equal(outcome["seamColumns"] is null, readOutcome.SeamColumns is null);
            if (outcome["seamColumns"] is JsonObject seam && readOutcome.SeamColumns is { } readSeam)
            {
                Check.Equal(seam["newPx"]!.GetValue<int>(), readSeam.NewPx);
                Check.Equal(seam["previousPx"]?.GetValue<int>(), readSeam.PreviousPx);
            }
        }

        var inForce = expected["inForce"]!.AsObject();
        Check.Equal(inForce["sequence"]?.GetValue<int>(), read.InForce.Sequence);
        Check.Equal(inForce["mark"]!.GetValue<string>(), WpdCameraAgentProtocolV4.InForceMarks[(int)read.InForce.Mark]);
        Check.Equal(inForce["chip"]!.GetValue<string>(), read.InForce.Chip);
        CheckRows(id, inForce["rows"], read.InForce.Rows);

        Check.Equal(expected["suggest"] is null, read.Suggest is null);
        if (expected["suggest"] is JsonObject suggest && read.Suggest is { } readSuggest)
        {
            CheckRows(id, suggest["rows"], readSuggest.Rows);
        }
    }

    public static Task RefusalSamplesAsync()
    {
        var cases = LoadCases();
        var refused = cases.Where(sample => sample.Kind == "refuse").ToList();
        Check.True(refused.Count > 0, "The index has refusal samples.");
        var hello = Hello();

        var written = 0;
        var notWritten = 0;
        foreach (var sample in refused)
        {
            var requestId = RequestIdOf(sample.RequestFile);
            var json = Read(sample.Response);

            // The answer the Agent gives is read as a typed refusal with the sample's code.
            var refusal = sample.Operation switch
            {
                "state" => WpdCameraAgentProtocolV4Codec.DeserializeStateResponse(json, requestId, Registered).Refusal,
                "press" => WpdCameraAgentProtocolV4Codec.DeserializePressResponse(json, requestId, SentOf(sample.RequestFile), hello).Refusal,
                _ => WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(json, requestId).Refusal,
            };
            Check.True(refusal is not null, $"{sample.Id}: the answer must be a refusal.");
            Check.Equal(sample.ResultCode, refusal!.ResultCode);
            Check.Equal(WpdCameraAgentProtocolV4.RefusalDetails[sample.ResultCode], refusal.Detail);

            var answer = Node(sample.Response)["payload"]!.AsObject();
            if (sample.ResultCode == "PressNotAllowed")
            {
                // The code of the answer, and the sentence of hello's table for it: nothing made by the client.
                var code = answer["code"]!.GetValue<string>();
                Check.Equal(code, refusal.Code!);
                Check.Equal(hello.PressRefusals.Single(row => row.Code == code).Text, refusal.Text!);
                Check.True(
                    WpdCameraAgentProtocolV4.PressCodes[Node(sample.RequestFile)["payload"]!["press"]!.GetValue<string>()].Contains(code),
                    $"{sample.Id}: the code is one of the codes of its press.");
            }
            else
            {
                Check.True(refusal.Code is null && refusal.Text is null, $"{sample.Id}: only a PressNotAllowed answer has a code.");
            }

            // A refusal does not repeat anything the request carried.
            if (sample.SynthesisFrom is null)
            {
                var payload = Node(sample.RequestFile)["payload"]!.AsObject();
                foreach (var key in new[] { "cameraAlias", "direction", "size", "pressId", "shot", "decision" })
                {
                    if (payload[key] is JsonValue value && value.GetValueKind() == JsonValueKind.String)
                    {
                        var needle = "\"" + value.GetValue<string>() + "\"";
                        Check.False(json.Contains(needle, StringComparison.Ordinal), $"{sample.Id}: the refusal repeats the request's {key}.");
                    }
                }
            }

            // A request that the Agent took as far as its press decision (a PressNotAllowed or a PressAlreadySeen
            // answer) is well formed: the client writes it as sampled. Every other refusal answers a request that the
            // client has no way to write (a missing, extra or mistyped field, a serial of 0, a shot or a decision that
            // is not in the table, another marker or schema, a request over the limit).
            var wellFormed = sample.ResultCode is "PressNotAllowed" or "PressAlreadySeen";
            if (wellFormed)
            {
                Check.Equal(Compact(Read(sample.RequestFile)), Create(sample.RequestFile, Registered));
                written++;
            }
            else if (sample.SynthesisFrom is not null)
            {
                // A request over the limit is made by padding a request; the client never writes padding.
                Check.True(Encoding.UTF8.GetByteCount(Create(sample.RequestFile, Registered)) < WpdCameraAgentProtocolV4.MaximumRequestBytes, $"{sample.Id}: the client writes a request over the limit.");
                notWritten++;
            }
            else
            {
                try
                {
                    var made = Create(sample.RequestFile, Registered);
                    Check.True(
                        !string.Equals(made, Compact(Read(sample.RequestFile)), StringComparison.Ordinal),
                        $"{sample.Id}: the client writes the request that the Agent refuses.");
                }
                catch (Exception exception) when (exception is HardwareProtocolViolationException or InvalidOperationException)
                {
                    // The client refuses to write it (or has no call for it), before anything reaches the wire.
                }

                notWritten++;
            }

            Console.WriteLine($"  wpd-v4-case {sample.Id}: refused ({sample.ResultCode})");
        }

        Check.True(written > 0 && notWritten > 0, "Some refusals answer a request the client writes, and some answer one it cannot.");
        Check.Equal(refused.Count, written + notWritten);

        // The 11 codes that the calibration adds are each refused by at least one sample, and so are the first 15.
        var codesSeen = refused.Where(sample => sample.ResultCode == "PressNotAllowed")
            .Select(sample => Node(sample.Response)["payload"]!["code"]!.GetValue<string>())
            .ToHashSet(StringComparer.Ordinal);
        Check.SequenceEqual(
            WpdCameraAgentProtocolV4.PressNotAllowedCodes.Order(StringComparer.Ordinal),
            codesSeen.Order(StringComparer.Ordinal));

        // The requests the client has no way to write are refused before anything reaches the wire.
        var id = new string('c', 32);
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV4Codec.CreateRecalibrationShootRequest("r-1", id, WpdV4Shot.Mat, 0));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV4Codec.CreateRecalibrationShootRequest("r-1", id, (WpdV4Shot)99, 1));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV4Codec.CreateRecalibrationAbortRequest("r-1", id, 0));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV4Codec.CreateRecalibrationLeaveRequest("r-1", id, -1));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV4Codec.CreateRecalibrationDecideRequest("r-1", id, WpdV4Decision.Use, 1, 0));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV4Codec.CreateRecalibrationDecideRequest("r-1", id, WpdV4Decision.Use, 0, 1));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV4Codec.CreateRecalibrationDecideRequest("r-1", id, (WpdV4Decision)99, 1, 1));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV4Codec.CreateReleaseCameraHoldRequest("r-1", id, 0));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV4Codec.CreateCapturePairRequest("r-1", id, -1));
        foreach (var press in new[]
                 {
                     WpdV4Press.CapturePair, WpdV4Press.StepPosition, WpdV4Press.RecalibrationOpen, WpdV4Press.RecalibrationShoot,
                     WpdV4Press.RecalibrationAbort, WpdV4Press.RecalibrationDecide, WpdV4Press.RecalibrationLeave,
                 })
        {
            // The plain call writes StartLive and StopLive only: the others are written by the call of their own name.
            Violates("UnexpectedField", () => WpdCameraAgentProtocolV4Codec.CreatePressRequest("r-1", press, id));
        }

        Violates("UnknownPress", () => WpdCameraAgentProtocolV4Codec.CreatePressRequest("r-1", (WpdV4Press)(-1), id));

        // The one refusal that answers with the id "rejected" (the Agent could not read the request).
        var tooLarge = refused.Single(sample => sample.Id == "refuse-too-large");
        Check.Equal("rejected", Node(tooLarge.Response)["requestId"]!.GetValue<string>());
        return Task.CompletedTask;
    }

    // ---- the reader of the answers: valid, invalid, version mismatch -------------------------------

    public static Task TheReaderTellsAVersionMismatchFromAnInvalidAnswerAsync()
    {
        var hello = Hello();
        var cases = LoadCases();
        var readers = cases.Where(sample => sample.Kind == "reader").ToList();
        Check.True(readers.Count > 0, "The index has samples for the reader.");

        // The two answers of the closed set are a version mismatch, and the codec throws them with the one code that a
        // client reads, before its hello was accepted, as "not an Agent of this agreement".
        var mismatches = readers.Where(sample => sample.ReaderVerdict == "versionMismatch").ToList();
        Check.SequenceEqual(
            new[] { "hello-stage-3-in-v4-envelope", "v3-envelope-refusal-read-as-version-mismatch" },
            mismatches.Select(sample => sample.Id));
        foreach (var sample in mismatches)
        {
            var requestId = RequestIdOf(sample.RequestFile);
            var json = Read(sample.Response);
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(json, requestId));
            Check.Equal(WpdV4AnswerVerdict.VersionMismatch, Classify(sample, hello));

            // The same answer to a hello that is not the first is an invalid answer: a hello that was accepted before
            // does not become a version mismatch.
            Check.Equal(WpdV4AnswerVerdict.Invalid, Classify(sample, hello, firstHello: false));
            Check.True(
                CodeOf(() => WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(json, requestId, firstHello: false)) != "WpdDualProtocolRequired",
                $"{sample.Id}: a hello that is not the first is never read as a version mismatch.");
            Console.WriteLine($"  wpd-v4-case {sample.Id}: read as a version mismatch");
        }

        // The refusal of an envelope of the version before the previous one is an invalid answer, not a mismatch.
        var v2 = readers.Single(sample => sample.Id == "v2-envelope-refusal-read-as-invalid");
        Check.Equal("invalid", v2.ReaderVerdict!);
        Check.Equal(WpdV4AnswerVerdict.Invalid, Classify(v2, hello));
        Violates("InvalidPayload", () => WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(Read(v2.Response), RequestIdOf(v2.RequestFile)));

        // The closed set, edited: a v4 hello of any other stage that is an integer is a mismatch whatever else the
        // payload holds, and nothing else of such a hello is read.
        foreach (var stage in new[] { 0, 1, 2, 3, 5, int.MaxValue })
        {
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(
                Mutate("hello.response.json", root => Put(root, "stage", stage)), "wd-0001"));
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(
                Mutate("hello-stage-3-in-v4-envelope.response.json", root => Put(root, "stage", stage)), "wd-0001"));
        }

        // A stage that is not an integer is a broken field, and so is any answer that is not one of the two.
        foreach (var broken in new JsonNode?[] { JsonValue.Create("4"), JsonValue.Create("3"), JsonNode.Parse("3.0"), JsonNode.Parse("3e0"), JsonNode.Parse("-3"), null })
        {
            var json = Mutate("hello.response.json", root => Put(root, "stage", broken?.DeepClone()));
            Check.Equal(WpdV4AnswerVerdict.Invalid, WpdCameraAgentProtocolV4Codec.ReadHelloAnswer(json, "wd-0001", firstHello: true).Verdict);
        }

        string V3Refusal(Action<JsonObject> edit) => Mutate("v3-codec-refuses-v4-hello.response.json", edit);
        var invalidV3Answers = new[]
        {
            // The sentence is not the fixed one, the payload has another field, or the envelope is not that of a refusal.
            V3Refusal(root => Put(root, "detail", "the request is not the WPD dual v3 protocol for this host.")),
            V3Refusal(root => Put(root, "extra", "x")),
            V3Refusal(root => Drop(root, "detail")),
            V3Refusal(root => root["success"] = true),
            V3Refusal(root => root["simulation"] = true),
            V3Refusal(root => root["marker"] = "HardwareBinding"),
            V3Refusal(root => root["requestId"] = "wd-9999"),
            V3Refusal(root => root["resultCode"] = "AgentHello"),
            V3Refusal(root => root["resultCode"] = "UnsupportedOperation"),
            V3Refusal(root => root["schemaVersion"] = "a0.camera-agent.wpd-dual.v2"),
            V3Refusal(root => root["schemaVersion"] = "a0.camera-agent.wpd-dual.v5"),
            V3Refusal(root => root["extra"] = true),
            V3Refusal(root => root.Remove("payload")),
            Mutate("hello.response.json", root => root["schemaVersion"] = "a0.camera-agent.wpd-dual.v3"),
            Mutate("hello.response.json", root => root["simulation"] = true),
            Mutate("hello.response.json", root => root["success"] = false),
            Mutate("hello.response.json", root => root["marker"] = "HardwareBinding"),
            Mutate("hello-stage-3-in-v4-envelope.response.json", root => root["simulation"] = true),
            Mutate("hello-stage-3-in-v4-envelope.response.json", root => root["success"] = false),
            Mutate("hello-stage-3-in-v4-envelope.response.json", root => root["requestId"] = "wd-9999"),
            Mutate("hello-stage-3-in-v4-envelope.response.json", root => root["resultCode"] = "AgentState"),
        };
        foreach (var json in invalidV3Answers)
        {
            var reading = WpdCameraAgentProtocolV4Codec.ReadHelloAnswer(json, "wd-0001", firstHello: true);
            Check.Equal(WpdV4AnswerVerdict.Invalid, reading.Verdict);
            Check.True(reading.Reply is null && reading.ErrorCode is not null && reading.ErrorCode != "WpdDualProtocolRequired", "An invalid answer carries a code that is not the code of a mismatch.");
        }

        // No answer to another operation is a version mismatch: the answers of the previous version are invalid there.
        Violates("InvalidPayload", () => WpdCameraAgentProtocolV4Codec.DeserializeStateResponse(Read("v3-codec-refuses-v4-hello.response.json"), "wd-0001", Registered));
        Violates("UnexpectedResultCode", () => WpdCameraAgentProtocolV4Codec.DeserializeStateResponse(Read("hello-stage-3-in-v4-envelope.response.json"), "wd-0001", Registered));

        // A hello that is right is valid, and says so.
        var good = WpdCameraAgentProtocolV4Codec.ReadHelloAnswer(Read("hello.response.json"), RequestIdOf("hello.request.json"), firstHello: false);
        Check.Equal(WpdV4AnswerVerdict.Valid, good.Verdict);
        Check.True(good.Reply!.Succeeded && good.ErrorCode is null, "A valid hello has its reply and no code.");

        // The request ID that the answer is read against is a fault of the caller when it is malformed.
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV4Codec.ReadHelloAnswer(Read("hello.response.json"), "bad id", firstHello: true));
        return Task.CompletedTask;
    }

    // The code of the violation that an action throws; the action must throw one.
    private static string CodeOf(Action action)
    {
        try
        {
            action();
        }
        catch (HardwareProtocolViolationException exception)
        {
            return exception.ErrorCode;
        }

        throw new InvalidOperationException("A protocol violation was expected.");
    }

    // ---- the samples that break one check each -------------------------------------------------------

    public static Task EverySampleThatBreaksACheckIsReadAsInvalidAsync()
    {
        var hello = Hello();
        var broken = LoadCases().Where(sample => sample.Id.StartsWith("invalid-", StringComparison.Ordinal)).ToList();
        Check.True(broken.Count > 0, "The index has samples that break a check.");
        var numbers = new SortedSet<int>();
        foreach (var sample in broken)
        {
            Check.Equal("invalid", sample.ReaderVerdict!);
            Check.True(sample.Violates is not null, $"{sample.Id}: the sample names the check it breaks.");
            numbers.Add(sample.Violates!.Value);

            // The sample is read, and it is not valid; a version mismatch is not what it is.
            Check.Equal(WpdV4AnswerVerdict.Invalid, Classify(sample, hello));

            // The violation is a broken answer: its code is never the code of a version mismatch.
            try
            {
                switch (sample.Operation)
                {
                    case "hello":
                        WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(Read(sample.Response), RequestIdOf(sample.RequestFile));
                        break;
                    case "press":
                        WpdCameraAgentProtocolV4Codec.DeserializePressResponse(
                            Read(sample.Response), RequestIdOf(sample.RequestFile), SentOf(sample.RequestFile), hello);
                        break;
                    default:
                        State(Read(sample.Response));
                        break;
                }

                throw new InvalidOperationException($"{sample.Id}: a sample that breaks check {sample.Violates} was read.");
            }
            catch (HardwareProtocolViolationException exception)
            {
                Check.True(exception.ErrorCode != "WpdDualProtocolRequired", $"{sample.Id}: a broken answer is not a version mismatch.");
            }

            Console.WriteLine($"  wpd-v4-case {sample.Id}: invalid (check {sample.Violates})");
        }

        // The samples break checks 3 and 4 and the checks 15 to 26 at least, whatever else the index also names. The
        // rows of the tables below break the same checks again, one field at a time.
        foreach (var number in new[] { 3, 4, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26 })
        {
            Check.True(numbers.Contains(number), $"A sample breaks check {number}.");
        }

        Check.True(numbers.All(number => number is >= 1 and <= 26), "Every number is a number of the document's list.");
        return Task.CompletedTask;
    }

    // ---- the checks of the document, one at a time ------------------------------------------------

    // Each row breaks one check of the document's list, in one sample, and the answer must be a violation with the
    // code the row names. The first column is the number of the check.
    private sealed record Break(int Check, string Sample, string Edit, string ErrorCode, Action<JsonObject> Apply);

    private static JsonNode Rows(int count) =>
        new JsonArray([.. Enumerable.Range(0, count).Select(index => (JsonNode?)new JsonObject { ["kind"] = "text", ["text"] = $"row {index}" })]);

    private static IEnumerable<Break> CalibrationBreaks()
    {
        var resultOutcome = Copy("state-cal-result-usable.response.json", "calibration.outcome");
        var guideChoices = Copy("state-cal-guide.response.json", "calibration.choices");
        var suggestRows = Copy("state-cal-idle-suggest.response.json", "calibration.suggest");
        const string Bad = "InvalidPayload";
        const string Type = "InvalidFieldType";

        // check 16: the phase and what follows from it
        yield return new(16, "state-cal-guide", "a phase that is not agreed", Bad, root => Put(root, "calibration.phase", "waiting"));
        yield return new(16, "state-cal-guide", "an extra field of the calibration", "UnexpectedField", root => Put(root, "calibration.extra", 1));
        yield return new(16, "state-cal-guide", "a calibration without its suggestion", "UnexpectedField", root => Drop(root, "calibration.suggest"));
        yield return new(16, "state-cal-guide", "a state without its calibration", "UnexpectedField", root => root["payload"]!.AsObject().Remove("calibration"));
        yield return new(16, "state-cal-guide", "the choices in another order", Bad, root => Put(root, "calibration.choices", new JsonArray(guideChoices[1]!.DeepClone(), guideChoices[0]!.DeepClone())));
        yield return new(16, "state-cal-guide", "a choice that the phase does not offer", Bad, root => Put(root, "calibration.choices[2]", new JsonObject { ["action"] = "abort", ["label"] = "x", ["enabled"] = true, ["reason"] = string.Empty, ["safe"] = false }));
        yield return new(16, "state-cal-guide", "a choice of an action that is not agreed", Bad, root => Put(root, "calibration.choices[0].action", "start"));
        yield return new(16, "state-cal-guide", "a busy band while the flow waits", Bad, root => Put(root, "calibration.busy", true));
        yield return new(16, "state-cal-computing", "no busy band while the flow works", Bad, root => Put(root, "calibration.busy", false));
        yield return new(16, "state-cal-guide", "a busy that is not a boolean", Type, root => Put(root, "calibration.busy", "false"));
        yield return new(16, "state-cal-guide", "no explanation rows", Bad, root => Put(root, "calibration.entryRows", new JsonArray()));
        yield return new(16, "state-cal-guide", "no rows in the action zone outside idle", Bad, root => Put(root, "calibration.rows", new JsonArray()));
        yield return new(16, "state-cal-guide", "17 explanation rows", Bad, root => Put(root, "calibration.entryRows", Rows(17)));
        yield return new(16, "state-cal-guide", "17 rows in the action zone", Bad, root => Put(root, "calibration.rows", Rows(17)));
        yield return new(16, "state-cal-result-usable", "five choices", Bad, root =>
        {
            Put(root, "calibration.choices[3]", new JsonObject { ["action"] = "leave", ["label"] = "x", ["enabled"] = true, ["reason"] = string.Empty, ["safe"] = false });
            Put(root, "calibration.choices[4]", new JsonObject { ["action"] = "leave", ["label"] = "x", ["enabled"] = true, ["reason"] = string.Empty, ["safe"] = false });
        });
        yield return new(16, "state-cal-result-usable", "a usable verdict that offers the unverified choice", Bad, root => Put(root, "calibration.choices[0].action", "useUnchecked"));
        yield return new(16, "state-cal-result-unusable", "an unusable verdict that offers use", Bad, root => Put(root, "calibration.choices[0].action", "use"));
        yield return new(16, "state-cal-guide", "the guide while a capture runs", Bad, root =>
        {
            Put(root, "capture.status", "capturing");
            Put(root, "capture.purpose", "pair");
        });
        yield return new(16, "state-cal-awaiting-drawing", "the wait for the drawing with an ended capture", Bad, root => Put(root, "capture.status", "ended"));
        yield return new(16, "state-cal-computing", "a camera that is live while the flow computes", Bad, root =>
        {
            Put(root, "cameras[0].state", "live");
            Put(root, "cameras[0].frameCount", 1);
            Put(root, "cameras[0].frameAgeMs", 5);
        });
        yield return new(16, "state-cal-result-usable", "a camera that is starting while the flow shows a result", Bad, root =>
        {
            Put(root, "cameras[1].state", "starting");
            Put(root, "cameras[1].frameCount", 0);
            Put(root, "cameras[1].frameAgeMs", null);
        });
        yield return new(16, "state-cal-capturing-mat", "a capturing phase with the capture not started", Bad, root =>
        {
            Put(root, "capture.status", "none");
            Put(root, "capture.purpose", "none");
        });

        // check 17: the choices and the presses say the same
        yield return new(17, "state-cal-guide", "a choice that is enabled and has a reason", Bad, root => Put(root, "calibration.choices[0].reason", "x"));
        yield return new(17, "state-cal-guide-hold", "a choice that is not enabled and has no reason", Bad, root => Put(root, "calibration.choices[0].reason", string.Empty));
        yield return new(17, "state-cal-guide", "a leave that cannot be pressed", Bad, root =>
        {
            Put(root, "calibration.choices[1].enabled", false);
            Put(root, "calibration.choices[1].reason", "x");
            Put(root, "presses[11].allowed", false);
            Put(root, "presses[11].reason", "x");
        });
        yield return new(17, "state-cal-guide", "a safe choice that is not quit", Bad, root => Put(root, "calibration.choices[0].safe", true));
        yield return new(17, "state-live-ready", "open is enabled and its press is refused", Bad, root =>
        {
            Put(root, "presses[7].allowed", false);
            Put(root, "presses[7].reason", "x");
        });
        yield return new(17, "state-cal-result-usable", "a decision is offered and its press is refused", Bad, root =>
        {
            Put(root, "presses[10].allowed", false);
            Put(root, "presses[10].reason", "x");
        });
        yield return new(17, "state-cal-computing", "leave is allowed and not offered", Bad, root =>
        {
            Put(root, "presses[11].allowed", true);
            Put(root, "presses[11].reason", string.Empty);
        });
        yield return new(17, "state-cal-guide", "the shot press is refused while a shot is offered", Bad, root =>
        {
            Put(root, "presses[8].allowed", false);
            Put(root, "presses[8].reason", "x");
        });
        yield return new(17, "state-cal-guide", "a press row of the flow with a reason while it is allowed", Bad, root => Put(root, "presses[8].reason", "x"));
        yield return new(17, "state-cal-capturing-mat", "the leave press is allowed during a capture", Bad, root =>
        {
            Put(root, "presses[11].allowed", true);
            Put(root, "presses[11].reason", string.Empty);
        });

        // check 18: the earlier presses while the flow is open
        yield return new(18, "state-cal-guide", "a hand step is allowed while the flow is open", Bad, root =>
        {
            Put(root, "presses[2].allowed", true);
            Put(root, "presses[2].reason", string.Empty);
        });
        yield return new(18, "state-cal-guide", "a settings approval is allowed while the flow is open", Bad, root =>
        {
            Put(root, "presses[6].allowed", true);
            Put(root, "presses[6].reason", string.Empty);
        });
        yield return new(18, "state-cal-guide", "a hold release is allowed while the flow is open", Bad, root =>
        {
            Put(root, "presses[5].allowed", true);
            Put(root, "presses[5].reason", string.Empty);
        });
        yield return new(18, "state-cal-guide-manual", "the return is allowed while the flow is open", Bad, root =>
        {
            Put(root, "presses[4].allowed", true);
            Put(root, "presses[4].reason", string.Empty);
        });
        yield return new(18, "state-cal-computing", "the live start is allowed while the flow computes", Bad, root =>
        {
            Put(root, "presses[0].allowed", true);
            Put(root, "presses[0].reason", string.Empty);
        });
        yield return new(18, "state-cal-result-usable", "the live start is allowed while the flow shows a result", Bad, root =>
        {
            Put(root, "presses[0].allowed", true);
            Put(root, "presses[0].reason", string.Empty);
        });

        // check 3 and 4: the capture permission while the flow is open
        yield return new(4, "state-cal-guide", "the capture is refused with a code that is not calibrating", Bad, root => Put(root, "capture.allowed.code", "liveNotRunning"));
        yield return new(4, "state-cal-awaiting-drawing", "the capture is refused with captureRunning without a capture", Bad, root => Put(root, "capture.allowed.code", "captureRunning"));
        yield return new(4, "state-cal-guide", "a hold is listed while the place of the holds cannot be read, with the flow open", Bad, root =>
        {
            Put(root, "holdsReadable", false);
            Put(root, "holds", new JsonArray(Copy("state-hold-power-cycle.response.json", "holds[0]")));
        });
        yield return new(3, "state-cal-guide", "the capture is refused with a code of another press", Bad, root => Put(root, "capture.allowed.code", "busy"));

        // check 19: the outcome
        yield return new(19, "state-cal-result-usable", "a result phase without its outcome", Bad, root => Put(root, "calibration.outcome", null));
        yield return new(19, "state-cal-guide", "an outcome in the guide", Bad, root => Put(root, "calibration.outcome", resultOutcome.DeepClone()));
        yield return new(19, "state-cal-result-usable", "a verdict that is not agreed", Bad, root => Put(root, "calibration.outcome.verdict", "fine"));
        yield return new(19, "state-cal-result-usable", "a kind of unverified that is not agreed", Bad, root => Put(root, "calibration.outcome.unverifiedKind", "maybe"));
        yield return new(19, "state-cal-result-usable", "a usable verdict with an unverified kind", Bad, root => Put(root, "calibration.outcome.unverifiedKind", "unchecked"));
        yield return new(19, "state-cal-result-unchecked", "an unverified verdict without a kind", Bad, root => Put(root, "calibration.outcome.unverifiedKind", "none"));
        yield return new(19, "state-cal-result-unusable", "an unusable verdict with an unverified kind", Bad, root => Put(root, "calibration.outcome.unverifiedKind", "lineNotMet"));
        yield return new(19, "state-cal-result-usable", "an outcome id of 0", Bad, root => Put(root, "calibration.outcome.outcomeId", 0));
        yield return new(19, "state-cal-result-usable", "a run ID that is not of the form", Bad, root => Put(root, "calibration.outcome.runId", "run-1"));
        yield return new(19, "state-cal-result-usable", "a digest of 63 characters", Bad, root => Put(root, "calibration.outcome.images[0].sha256", new string('a', 63)));
        yield return new(19, "state-cal-result-usable", "an image of no bytes", Bad, root => Put(root, "calibration.outcome.images[0].bytes", 0));
        yield return new(19, "state-cal-result-usable", "a part that is not agreed", Bad, root => Put(root, "calibration.outcome.images[1].part", "thumbnail"));
        yield return new(19, "state-cal-result-usable", "the same part twice", Bad, root => Put(root, "calibration.outcome.images[1].part", "sample"));
        yield return new(19, "state-cal-result-usable", "three images", Bad, root => Put(root, "calibration.outcome.images[2]", new JsonObject { ["part"] = "sample", ["sha256"] = new string('a', 64), ["bytes"] = 1 }));
        yield return new(19, "state-cal-result-usable", "seam columns without a sample", Bad, root => Put(root, "calibration.outcome.images", new JsonArray(Get(root, "calibration.outcome.images[1]")!.DeepClone())));
        yield return new(19, "state-cal-result-usable", "a sample without seam columns", Bad, root => Put(root, "calibration.outcome.seamColumns", null));
        yield return new(19, "state-cal-result-usable", "a usable verdict without a sample", Bad, root =>
        {
            Put(root, "calibration.outcome.images", new JsonArray());
            Put(root, "calibration.outcome.seamColumns", null);
        });
        yield return new(19, "state-cal-result-usable", "a seam column below 0", Type, root => Put(root, "calibration.outcome.seamColumns.newPx", JsonNode.Parse("-1")));
        yield return new(19, "state-cal-result-usable", "a seam column that is not an integer", Type, root => Put(root, "calibration.outcome.seamColumns.newPx", JsonNode.Parse("16.5")));
        yield return new(19, "state-cal-result-usable", "an extra field of the seam columns", "UnexpectedField", root => Put(root, "calibration.outcome.seamColumns.extra", 1));

        // check 20: the purpose of the capture
        yield return new(20, "state-cal-capturing-mat", "the first shot with the purpose of the second", Bad, root => Put(root, "capture.purpose", "calibrationDrawing"));
        yield return new(20, "state-cal-capturing-mat", "the first shot with the purpose none", Bad, root => Put(root, "capture.purpose", "none"));
        yield return new(20, "state-cal-capturing-mat", "the first shot with the purpose pair", Bad, root => Put(root, "capture.purpose", "pair"));
        yield return new(20, "state-cal-capturing-drawing", "the second shot with the purpose of the first", Bad, root => Put(root, "capture.purpose", "calibrationMat"));
        yield return new(20, "state-cal-composing-decided", "composing after a decision with the purpose pair", Bad, root => Put(root, "capture.purpose", "pair"));
        yield return new(20, "state-cal-composing-decided", "composing after a decision with the purpose of the first shot", Bad, root => Put(root, "capture.purpose", "calibrationMat"));
        yield return new(20, "state-live", "a purpose without a capture", Bad, root => Put(root, "capture.purpose", "pair"));
        yield return new(20, "state-cal-idle-mat-failed", "an ended capture without a purpose", Bad, root => Put(root, "capture.purpose", "none"));
        yield return new(20, "state-capture-stopping-live", "stopping the live view for a decided composite", Bad, root => Put(root, "capture.purpose", "calibrationDecided"));
        yield return new(20, "state-capture-capturing", "capturing for a decided composite", Bad, root => Put(root, "capture.purpose", "calibrationDecided"));
        yield return new(20, "state-capture-composing", "composing a first shot", Bad, root => Put(root, "capture.purpose", "calibrationMat"));
        yield return new(20, "state-live", "a purpose that is not agreed", Bad, root => Put(root, "capture.purpose", "calibration"));
        yield return new(20, "state-live", "a capture without its purpose", "UnexpectedField", root => Drop(root, "capture.purpose"));

        // check 21: the mark of the calibration in force
        yield return new(21, "state-cal-idle-updated-unchecked", "a mark that is not verified, without a chip", Bad, root => Put(root, "calibration.inForce.chip", string.Empty));
        yield return new(21, "state-cal-idle-updated-unchecked", "a mark that is not verified, without its row", Bad, root => Put(root, "calibration.inForce.rows", new JsonArray()));
        yield return new(21, "state-cal-idle-updated-unchecked", "a mark that is not verified, with two rows", Bad, root => Put(root, "calibration.inForce.rows[1]", Get(root, "calibration.inForce.rows[0]")!.DeepClone()));
        yield return new(21, "state-cal-guide", "a mark that is checked, with a chip", Bad, root => Put(root, "calibration.inForce.chip", "x"));
        yield return new(21, "state-cal-guide", "a mark that is checked, with a row", Bad, root => Put(root, "calibration.inForce.rows", new JsonArray(new JsonObject { ["kind"] = "mark", ["text"] = "x" })));
        yield return new(21, "state-cal-guide", "a mark that is not agreed", Bad, root => Put(root, "calibration.inForce.mark", "good"));
        yield return new(21, "state-cal-guide", "a revision of 0", Bad, root => Put(root, "calibration.inForce.sequence", 0));
        yield return new(21, "state-cal-guide", "a revision of 1,000,000", Bad, root => Put(root, "calibration.inForce.sequence", 1000000));
        yield return new(21, "state-cal-guide", "no revision and a mark that is checked", Bad, root => Put(root, "calibration.inForce.sequence", null));
        yield return new(21, "state-cal-guide", "a revision that is not an integer", Type, root => Put(root, "calibration.inForce.sequence", "3"));
        yield return new(21, "state-initial", "a revision in force while no placement is read", Bad, root =>
        {
            Put(root, "calibration.inForce.sequence", 3);
            Put(root, "calibration.inForce.mark", "checked");
        });

        // check 22: the suggestion
        yield return new(22, "state-cal-guide", "a suggestion outside idle", Bad, root => Put(root, "calibration.suggest", new JsonObject { ["rows"] = suggestRows["rows"]!.DeepClone() }));
        yield return new(22, "state-cal-idle-suggest", "a suggestion without rows", Bad, root => Put(root, "calibration.suggest.rows", new JsonArray()));
        yield return new(22, "state-cal-idle-suggest", "a suggestion of 17 rows", Bad, root => Put(root, "calibration.suggest.rows", Rows(17)));
        yield return new(22, "state-cal-idle-suggest", "a suggestion that is not an object", Type, root => Put(root, "calibration.suggest", "x"));
        yield return new(22, "state-cal-idle-suggest", "a suggestion with an extra field", "UnexpectedField", root => Put(root, "calibration.suggest.extra", 1));

        // check 23: the serial of the flow and the id of the outcome, with the form of an integer (D6)
        yield return new(23, "state-cal-guide", "a flow serial of 0", Bad, root => Put(root, "calibration.flowSerial", 0));
        yield return new(23, "state-cal-guide", "a flow serial beyond 2^31-1", Type, root => Put(root, "calibration.flowSerial", 2147483648L));
        yield return new(23, "state-cal-guide", "a flow serial as a string", Type, root => Put(root, "calibration.flowSerial", "481259"));
        yield return new(23, "state-cal-guide", "a flow serial with a fraction", Type, root => Put(root, "calibration.flowSerial", JsonNode.Parse("481259.0")));
        yield return new(23, "state-cal-guide", "a flow serial with an exponent", Type, root => Put(root, "calibration.flowSerial", JsonNode.Parse("4.81259e5")));
        yield return new(23, "state-cal-guide", "a negative flow serial", Type, root => Put(root, "calibration.flowSerial", JsonNode.Parse("-1")));
        yield return new(23, "state-cal-guide", "a flow serial of minus zero", Type, root => Put(root, "calibration.flowSerial", JsonNode.Parse("-0")));
        yield return new(23, "state-cal-result-usable", "an outcome id beyond 2^31-1", Type, root => Put(root, "calibration.outcome.outcomeId", 2147483648L));

        // check 26: the rule of the result, and the kind of a row
        yield return new(26, "state-cal-idle-mat-failed", "a failed shot that offers a choice", Bad, root => Put(root, "capture.result.choices", new JsonArray("retake")));
        yield return new(26, "state-cal-idle-drawing-deadline", "a composite of the second shot without its choices", Bad, root => Put(root, "capture.result.choices", new JsonArray()));
        yield return new(26, "state-capture-failed", "a result of a pair capture without its choices", Bad, root => Put(root, "capture.result.choices", new JsonArray()));
        yield return new(26, "state-cal-guide", "a row kind with a digit", Bad, root => Put(root, "calibration.rows[0].kind", "head2"));
        yield return new(26, "state-cal-guide", "a row kind of 33 letters", Bad, root => Put(root, "calibration.rows[0].kind", new string('a', 33)));
        yield return new(26, "state-cal-guide", "an empty row kind", Bad, root => Put(root, "calibration.rows[0].kind", string.Empty));
        yield return new(26, "state-cal-guide", "an empty row text", Bad, root => Put(root, "calibration.rows[0].text", string.Empty));
        yield return new(26, "state-cal-guide", "a row with an extra field", "UnexpectedField", root => Put(root, "calibration.rows[0].extra", 1));
    }

    private static IEnumerable<Break> EarlierChecksStillBreak()
    {
        const string Bad = "InvalidPayload";
        var resultFromComposite = Copy("state-capture-composite.response.json", "capture.result");

        // The earlier checks (1 to 14) keep their rules in this version. Each row is one of them, with the sample and
        // the edit that breaks it.
        yield return new(3, "state-live", "the permission has a reason while allowed", Bad, root => Put(root, "capture.allowed.reason", "x"));
        yield return new(4, "state-hold-power-cycle", "a hold is listed and the code is not cameraHold", Bad, root => Put(root, "capture.allowed.code", "liveNotRunning"));
        yield return new(4, "state-holds-unreadable", "unreadable holds and a hold can be released", Bad, root =>
        {
            Put(root, "presses[5].allowed", true);
            Put(root, "presses[5].reason", string.Empty);
        });
        yield return new(4, "state-capture-capturing", "a hold is listed during a capture", Bad, root => Put(root, "holds", new JsonArray(Copy("state-hold-power-cycle.response.json", "holds[0]"))));
        yield return new(5, "state-hold-both", "two holds with one serial", Bad, root => Put(root, "holds[1].holdSerial", Get(root, "holds[0].holdSerial")!.GetValue<int>()));
        yield return new(6, "state-capture-composite", "a composite without the output choice", Bad, root => Drop(root, "capture.result.choices[1]"));
        yield return new(6, "state-capture-composite", "a result without the retake choice", Bad, root => Put(root, "capture.result.choices", new JsonArray("output")));
        yield return new(6, "state-capture-originals-only", "a result that is not a composite and has a warning", Bad, root => Put(root, "capture.result.warnings", new JsonArray(new JsonObject { ["code"] = "time-budget", ["text"] = "x" })));
        yield return new(7, "state-capture-composite", "two originals of one camera", Bad, root => Put(root, "capture.result.images[2].cameraAlias", "CAM-A"));
        yield return new(8, "state-capture-deadline", "a deadline that the record does not know", Bad, root => Put(root, "capture.result.record.pastDeadline", false));
        yield return new(9, "state-live", "a result before a capture ended", Bad, root => Put(root, "capture.result", resultFromComposite.DeepClone()));
        yield return new(10, "state-live", "the return allowed with a position from the condition", Bad, root =>
        {
            Put(root, "presses[4].allowed", true);
            Put(root, "presses[4].reason", string.Empty);
        });
        yield return new(10, "state-live-manual", "the return allowed with one camera starting", Bad, root =>
        {
            Put(root, "cameras[0].state", "starting");
            Put(root, "cameras[0].frameCount", 0);
            Put(root, "cameras[0].frameAgeMs", null);
        });
        yield return new(11, "state-live-settings-pending", "settings that were read have the serial 0", Bad, root => Put(root, "settings.settingsSerial", 0));
        yield return new(13, "state-capture-capturing", "StartLive allowed during a capture", Bad, root =>
        {
            Put(root, "presses[0].allowed", true);
            Put(root, "presses[0].reason", string.Empty);
        });
        yield return new(13, "state-capture-composing", "a press of the calibration allowed during a capture", Bad, root =>
        {
            Put(root, "presses[7].allowed", true);
            Put(root, "presses[7].reason", string.Empty);
        });
        yield return new(14, "state-capture-composite", "a run ID in a sentence", Bad, root => Put(root, "capture.result.rows[0].text", "run-111-1 was made"));
        yield return new(14, "state-capture-composite", "a digest of 65 characters", Bad, root => Put(root, "capture.result.images[0].sha256", new string('a', 65)));

        // D4: the figure of a photo tilt mark follows its state, and the states and figures are the closed tables.
        foreach (var (state, figure) in new[]
                 {
                     ("parallel", "arrowUp"), ("parallel", "none"), ("tilted", "dot"), ("tilted", "none"), ("beyond", "dot"),
                     ("beyond", "none"), ("none", "dot"), ("none", "arrowLeft"), ("refused", "dot"), ("refused", "arrowDown"),
                 })
        {
            yield return new(12, "state-live-tilt-parallel-refused", $"a {state} mark with the figure {figure}", Bad, root =>
            {
                Put(root, "level[0].photoTilt.state", state);
                Put(root, "level[0].photoTilt.figure", figure);
                if (state == "none")
                {
                    Put(root, "level[0].photoTilt.text", new JsonArray());
                    Put(root, "level[0].photoTilt.old", false);
                }
            });
        }

        // D7: no list of rows is longer than 16.
        yield return new(0, "state-live", "17 rows of the capture", Bad, root => Put(root, "capture.rows", Rows(17)));
        yield return new(0, "state-live", "17 rows of the settings", Bad, root => Put(root, "settings.rows", Rows(17)));
        yield return new(0, "state-hold-power-cycle", "17 rows of a hold", Bad, root => Put(root, "holds[0].rows", Rows(17)));
        yield return new(0, "state-hold-power-cycle", "17 result rows of a hold", Bad, root => Put(root, "holds[0].resultRows", Rows(17)));
        yield return new(0, "state-capture-composite", "17 rows of a result", Bad, root => Put(root, "capture.result.rows", Rows(17)));
        yield return new(0, "state-live", "17 rows of the composite", Bad, root => Put(root, "composite.rows", Rows(17)));

        // D3: the numbers of the gate are decimals of the form of the document.
        yield return new(8, "state-capture-composite", "a signed maximum", Bad, root => Put(root, "capture.result.record.gate.maxPx", JsonNode.Parse("-0")));
        yield return new(8, "state-capture-composite", "a line in exponent notation", Bad, root => Put(root, "capture.result.record.gate.linePx", JsonNode.Parse("1e0")));
        yield return new(8, "state-capture-composite", "a line with ten whole digits", Bad, root => Put(root, "capture.result.record.gate.linePx", JsonNode.Parse("1000000000")));
        yield return new(8, "state-capture-composite", "a tolerance with seven fractional digits", Bad, root => Put(root, "capture.result.record.tolerance.px", JsonNode.Parse("1.0000000")));
        yield return new(8, "state-capture-composite", "a tolerance source with a digit", Bad, root => Put(root, "capture.result.record.tolerance.source", "condition2"));
        yield return new(8, "state-capture-composite", "a largest value over the line that the record does not know", Bad, root => Put(root, "capture.result.record.gate.maxPx", JsonNode.Parse("1.000001")));
        yield return new(8, "state-capture-composite-warning", "a largest value that is not over the tolerance by the mark", Bad, root => Put(root, "capture.result.record.tolerance.px", JsonNode.Parse("999999999.999999")));
    }

    public static Task ClientVerificationBreaksOneCheckAtATimeAsync()
    {
        var breaks = CalibrationBreaks().Concat(EarlierChecksStillBreak()).ToList();
        var perCheck = breaks.GroupBy(row => row.Check).ToDictionary(group => group.Key, group => group.Count());
        foreach (var number in new[] { 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 18, 19, 20, 21, 22, 23, 26 })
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

        Console.WriteLine($"  wpd-v4 {breaks.Count} broken states, each refused ({string.Join(", ", perCheck.OrderBy(pair => pair.Key).Select(pair => $"check {pair.Key}: {pair.Value}"))})");

        // Checks 1, 2, 15 and 25 are the ones of the press answers and of the hello.
        HelloBreaks();
        PressBreaks();
        return Task.CompletedTask;
    }

    // checks 2 and 15
    private static void HelloBreaks()
    {
        void Hello(string json) => WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(json, RequestIdOf("hello.request.json"));
        const string Bad = "InvalidPayload";

        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Drop(root, "pressRefusals[25]"))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "pressRefusals", new JsonArray()))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root =>
            Put(root, "pressRefusals[26]", new JsonObject { ["code"] = "lifetimeShort", ["text"] = "x" }))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root =>
        {
            // The sentences of the first 15 codes alone (the table of the previous version) are not the table.
            for (var index = 25; index >= 15; index--)
            {
                Drop(root, $"pressRefusals[{index}]");
            }
        })));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root =>
        {
            // Two sentences swapped: the table is in the order of the list.
            var first = Get(root, "pressRefusals[24]")!.DeepClone();
            var second = Get(root, "pressRefusals[25]")!.DeepClone();
            Put(root, "pressRefusals[24]", second);
            Put(root, "pressRefusals[25]", first);
        })));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "pressRefusals[15].code", "calibrate"))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "pressRefusals[15].text", string.Empty))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "pressRefusals[15].text", "see C:/work/camera"))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "pressRefusals[15].text", "CAM-B is held"))));
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => Put(root, "pressRefusals[15].extra", "x"))));
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => Drop(root, "pressRefusals"))));
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root => Put(root, "pressRefusals", "none"))));

        // The press table is the table of 12, in its order.
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Drop(root, "presses[11]"))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "presses[12]", "RecalibrationRevert"))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root =>
        {
            var first = Get(root, "presses[7]")!.DeepClone();
            var second = Get(root, "presses[8]")!.DeepClone();
            Put(root, "presses[7]", second);
            Put(root, "presses[8]", first);
        })));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "presses", new JsonArray("StartLive", "StopLive", "StepPosition")))));

        // The rest of the hello keeps the rules of the earlier version.
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "cameras", new JsonArray("CAM-A", "CAM-A")))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "stepPosition.cameras", new JsonArray("CAM-A")))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "stepPosition.directions[0]", "Left"))));
        Violates(Bad, () => Hello(Mutate("hello.response.json", root => Put(root, "stepPosition.sizes[1].size", "fine"))));

        // A hello of stage 4 that is read as a second hello: the stage is checked as a field, nothing is a mismatch.
        Check.True(
            WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(Read("hello.response.json"), RequestIdOf("hello.request.json"), firstHello: false).Succeeded,
            "A second hello that is right is accepted.");
    }

    // checks 1 and 25
    private static void PressBreaks()
    {
        var hello = Hello();
        const string Bad = "InvalidPayload";
        var requestId = RequestIdOf("refuse-capture-live-not-running.request.json");
        WpdV4Reply<WpdV4PressResult> ReadAs(string requestFile, string json) =>
            WpdCameraAgentProtocolV4Codec.DeserializePressResponse(json, RequestIdOf(requestFile), SentOf(requestFile), hello);
        WpdV4Reply<WpdV4PressResult> ReadRefused(string json) => ReadAs("refuse-capture-live-not-running.request.json", json);

        // A PressNotAllowed answer has a code; one that is in the table of the press.
        Violates("UnexpectedField", () => ReadRefused(Mutate("refuse-capture-live-not-running.response.json", root => Drop(root, "code"))));
        Violates(Bad, () => ReadRefused(Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "code", "busy"))));
        Violates(Bad, () => ReadRefused(Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "code", "noSuchCode"))));
        Violates(Bad, () => ReadRefused(Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "code", string.Empty))));
        Violates("InvalidFieldType", () => ReadRefused(Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "code", 3))));
        Violates("UnexpectedField", () => ReadRefused(Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "reason", "x"))));
        Violates(Bad, () => ReadRefused(Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "detail", "the press cannot be taken now"))));

        // The code is read against the press that was sent: every code of the list is refused for the presses that
        // do not have it, and taken for the presses that do (the 12 presses by the 26 codes).
        foreach (var press in Enum.GetValues<WpdV4Press>())
        {
            var sent = new WpdV4PressResult
            {
                Press = press,
                PressId = new string('c', 32),
                CameraAlias = "CAM-B",
                Direction = WpdV4StepDirection.Left,
                Size = WpdV4StepSize.Fine,
                SeenSerial = 0,
                SeenHoldSerial = 1,
                SeenSettingsSerial = 1,
                Shot = WpdV4Shot.Mat,
                Decision = WpdV4Decision.Use,
                SeenFlowSerial = 1,
                SeenOutcomeId = 1,
            };
            var own = WpdCameraAgentProtocolV4.PressCodes[WpdCameraAgentProtocolV4.PressNames.Required[(int)press]];
            foreach (var code in WpdCameraAgentProtocolV4.PressNotAllowedCodes)
            {
                var json = Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "code", code));
                if (own.Contains(code))
                {
                    var refusal = WpdCameraAgentProtocolV4Codec.DeserializePressResponse(json, requestId, sent, hello).Refusal;
                    Check.Equal(code, refusal!.Code!);
                    Check.Equal(hello.PressRefusals.Single(row => row.Code == code).Text, refusal.Text!);
                }
                else
                {
                    Violates(Bad, () => WpdCameraAgentProtocolV4Codec.DeserializePressResponse(json, requestId, sent, hello));
                }
            }
        }

        // No other refusal has a code, and no refusal that is not defined for a press is read.
        Violates("UnexpectedField", () => ReadAs("refuse-unknown-press.request.json", Mutate("refuse-unknown-press.response.json", root => Put(root, "code", "liveNotRunning"))));
        Violates("UnexpectedField", () => ReadAs("refuse-press-reuse.request.json", Mutate("refuse-press-reuse.response.json", root => Put(root, "code", "liveNotRunning"))));
        Violates("UnexpectedResultCode", () => ReadAs("refuse-press-reuse.request.json", Mutate("refuse-press-reuse.response.json", root => root["resultCode"] = "LiveViewFrameUnavailable")));

        // A PressNotAllowed answer is not an answer to a hello, a state or a frame.
        Violates("UnexpectedResultCode", () => WpdCameraAgentProtocolV4Codec.DeserializeStateResponse(
            Mutate("refuse-capture-live-not-running.response.json", root => root["requestId"] = "wd-0002"), "wd-0002", Registered));
        Violates("UnexpectedResultCode", () => WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(
            Mutate("refuse-capture-live-not-running.response.json", root => root["requestId"] = "wd-0001"), "wd-0001"));

        // The acceptance of a press repeats it: another press, id, serial, shot or decision is not an acceptance of this one.
        foreach (var name in new[]
                 {
                     "press-recal-open", "press-recal-shoot-mat", "press-recal-shoot-drawing", "press-recal-abort",
                     "press-recal-decide-use", "press-recal-decide-quit", "press-recal-leave", "press-capture",
                 })
        {
            var file = $"{name}.request.json";
            var sent = SentOf(file);
            var id = RequestIdOf(file);
            WpdCameraAgentProtocolV4Codec.DeserializePressResponse(Read($"{name}.response.json"), id, sent, hello);
            Violates(Bad, () => WpdCameraAgentProtocolV4Codec.DeserializePressResponse(
                Mutate($"{name}.response.json", root => Put(root, "pressId", new string('b', 32))), id, sent, hello));
            Violates(Bad, () => WpdCameraAgentProtocolV4Codec.DeserializePressResponse(
                Mutate($"{name}.response.json", root => Put(root, "press", "StartLive")), id, sent, hello));
            Violates("UnexpectedField", () => WpdCameraAgentProtocolV4Codec.DeserializePressResponse(
                Mutate($"{name}.response.json", root => Put(root, "extra", 1)), id, sent, hello));
        }

        var shootSent = SentOf("press-recal-shoot-mat.request.json");
        var shootId = RequestIdOf("press-recal-shoot-mat.request.json");
        Violates(Bad, () => WpdCameraAgentProtocolV4Codec.DeserializePressResponse(
            Mutate("press-recal-shoot-mat.response.json", root => Put(root, "shot", "drawing")), shootId, shootSent, hello));
        Violates(Bad, () => WpdCameraAgentProtocolV4Codec.DeserializePressResponse(
            Mutate("press-recal-shoot-mat.response.json", root => Put(root, "seenFlowSerial", 1)), shootId, shootSent, hello));
        Violates("UnexpectedField", () => WpdCameraAgentProtocolV4Codec.DeserializePressResponse(
            Mutate("press-recal-shoot-mat.response.json", root => Drop(root, "shot")), shootId, shootSent, hello));
        var decideSent = SentOf("press-recal-decide-use.request.json");
        var decideId = RequestIdOf("press-recal-decide-use.request.json");
        Violates(Bad, () => WpdCameraAgentProtocolV4Codec.DeserializePressResponse(
            Mutate("press-recal-decide-use.response.json", root => Put(root, "decision", "quit")), decideId, decideSent, hello));
        Violates(Bad, () => WpdCameraAgentProtocolV4Codec.DeserializePressResponse(
            Mutate("press-recal-decide-use.response.json", root => Put(root, "seenOutcomeId", 1)), decideId, decideSent, hello));
        Violates(Bad, () => WpdCameraAgentProtocolV4Codec.DeserializePressResponse(
            Mutate("press-recal-decide-use.response.json", root => Put(root, "seenFlowSerial", 1)), decideId, decideSent, hello));
        Violates("UnexpectedField", () => WpdCameraAgentProtocolV4Codec.DeserializePressResponse(
            Mutate("press-recal-decide-use.response.json", root => Drop(root, "seenOutcomeId")), decideId, decideSent, hello));

        // What an answer is read against is never left empty: a fault of the caller, not of the Agent.
        var noShot = new WpdV4PressResult { Press = WpdV4Press.RecalibrationShoot, PressId = shootSent.PressId, SeenFlowSerial = 1 };
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV4Codec.DeserializePressResponse(Read("press-recal-shoot-mat.response.json"), shootId, noShot, hello));
        var noOutcome = new WpdV4PressResult { Press = WpdV4Press.RecalibrationDecide, PressId = decideSent.PressId, Decision = WpdV4Decision.Use, SeenFlowSerial = 1 };
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV4Codec.DeserializePressResponse(Read("press-recal-decide-use.response.json"), decideId, noOutcome, hello));
        var zeroFlow = new WpdV4PressResult { Press = WpdV4Press.RecalibrationLeave, PressId = decideSent.PressId, SeenFlowSerial = 0 };
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV4Codec.DeserializePressResponse(Read("press-recal-leave.response.json"), RequestIdOf("press-recal-leave.request.json"), zeroFlow, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV4Codec.DeserializeStateResponse(Read("state-live.response.json"), "wd-0002", []));
    }

    // ---- states that are right are not refused ----------------------------------------------------

    public static Task CorrectStatesAreNotRefusedAsync()
    {
        // Every phase of the flow is a state that is read, and so is each mark in force.
        var phases = new HashSet<string>(StringComparer.Ordinal);
        var marks = new HashSet<string>(StringComparer.Ordinal);
        var purposes = new HashSet<string>(StringComparer.Ordinal);
        foreach (var sample in LoadCases().Where(sample => sample.Accept && sample.Operation == "state"))
        {
            var state = ReadState(Read(sample.Response)).Value!;
            phases.Add(WpdCameraAgentProtocolV4.CalibrationPhases[(int)state.Calibration.Phase]);
            marks.Add(WpdCameraAgentProtocolV4.InForceMarks[(int)state.Calibration.InForce.Mark]);
            purposes.Add(WpdCameraAgentProtocolV4.CapturePurposes[(int)state.Capture.Purpose]);
        }

        Check.SequenceEqual(WpdCameraAgentProtocolV4.CalibrationPhases.Order(StringComparer.Ordinal), phases.Order(StringComparer.Ordinal));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.InForceMarks.Order(StringComparer.Ordinal), marks.Order(StringComparer.Ordinal));
        Check.SequenceEqual(WpdCameraAgentProtocolV4.CapturePurposes.Order(StringComparer.Ordinal), purposes.Order(StringComparer.Ordinal));

        // The choices of a result follow its verdict; only quit is the safe choice; open can be refused.
        var usable = ReadState(Read("state-cal-result-usable.response.json")).Value!.Calibration;
        Check.SequenceEqual(
            new[] { WpdV4CalibrationAction.Use, WpdV4CalibrationAction.Retake, WpdV4CalibrationAction.Quit },
            usable.Choices.Select(choice => choice.Action));
        Check.SequenceEqual(new[] { false, false, true }, usable.Choices.Select(choice => choice.Safe));
        var unchecked_ = ReadState(Read("state-cal-result-unchecked.response.json")).Value!.Calibration;
        Check.SequenceEqual(
            new[] { WpdV4CalibrationAction.UseUnchecked, WpdV4CalibrationAction.Retake, WpdV4CalibrationAction.Quit },
            unchecked_.Choices.Select(choice => choice.Action));
        Check.Equal(WpdV4UnverifiedKind.Unchecked, unchecked_.Outcome!.UnverifiedKind);
        var unusable = ReadState(Read("state-cal-result-unusable.response.json")).Value!.Calibration;
        Check.SequenceEqual(
            new[] { WpdV4CalibrationAction.Retake, WpdV4CalibrationAction.Quit },
            unusable.Choices.Select(choice => choice.Action));
        var guideHold = ReadState(Read("state-cal-guide-hold.response.json")).Value!.Calibration;
        Check.False(guideHold.Choices[0].Enabled, "The shot cannot be taken while a hold stands.");
        Check.True(guideHold.Choices[0].Reason.Length > 0, "A choice that cannot be pressed says why.");
        Check.True(guideHold.Choices[1].Enabled, "Leaving is always possible.");

        // A flow that failed at the first shot has no choice; the result still ended the capture.
        var failed = ReadState(Read("state-cal-idle-mat-failed.response.json")).Value!;
        Check.Equal(WpdV4CapturePurpose.CalibrationMat, failed.Capture.Purpose);
        Check.Equal(0, failed.Capture.Result!.Choices.Count);
        Check.Equal(WpdV4CalibrationPhase.Idle, failed.Calibration.Phase);

        // The second shot that ended at the deadline is composed without a calibration and keeps its choices.
        var deadline = ReadState(Read("state-cal-idle-drawing-deadline.response.json")).Value!;
        Check.Equal(WpdV4CapturePurpose.CalibrationDrawing, deadline.Capture.Purpose);
        Check.True(deadline.Capture.Result!.Choices.Contains(WpdV4Choice.Output), "The composite can be output.");

        // The live view of the earlier checks: right after a capture the cameras run, and while a flow is open the live
        // start is allowed in the guide and in the wait for the drawing.
        Check.True(ReadState(Read("state-cal-awaiting-drawing-live-stopped.response.json")).Value!.Presses[(int)WpdV4Press.StartLive].Allowed, "The live can be started while the drawing is awaited.");

        // The mark of a photo tilt: every arrow is a figure of tilted and of beyond.
        foreach (var figure in WpdCameraAgentProtocolV4.PhotoTiltFigures.Skip(2))
        {
            foreach (var state in new[] { "tilted", "beyond" })
            {
                var json = Mutate("state-live.response.json", root =>
                {
                    Put(root, "level[0].photoTilt.state", state);
                    Put(root, "level[0].photoTilt.figure", figure);
                });
                var tilt = ReadState(json).Value!.Level[0].PhotoTilt;
                Check.Equal(figure, WpdCameraAgentProtocolV4.PhotoTiltFigures[(int)tilt.Figure]);
            }
        }

        // Boundaries of the forms (D3, D6, D7): a run ID of the longest form, an upper-case digest (read, not changed),
        // the largest serial and the largest list of rows, 4 choices and 2 images.
        var wide = Mutate("state-cal-result-usable.response.json", root =>
        {
            Put(root, "calibration.outcome.runId", "run-1234567890123-1234567890");
            Put(root, "calibration.outcome.images[0].sha256", new string('A', 64));
            Put(root, "calibration.outcome.outcomeId", int.MaxValue);
            Put(root, "calibration.flowSerial", int.MaxValue);
            Put(root, "calibration.inForce.sequence", 999999);
            Put(root, "calibration.rows", Rows(16));
            Put(root, "calibration.entryRows", Rows(16));
        });
        var wideState = ReadState(wide).Value!.Calibration;
        Check.Equal(new string('A', 64), wideState.Outcome!.Images[0].Sha256);
        Check.Equal(int.MaxValue, wideState.FlowSerial);
        Check.Equal(16, wideState.Rows.Count);

        // The numbers of the gate are decimals: equal values are not "over", and one millionth over is.
        string Gate(string maximum, string line, bool over) => Mutate("state-capture-composite.response.json", root =>
        {
            Put(root, "capture.result.record.gate.maxPx", JsonNode.Parse(maximum));
            Put(root, "capture.result.record.gate.linePx", JsonNode.Parse(line));
            Put(root, "capture.result.record.overLine", over);
            Put(root, "capture.result.record.tolerance.px", JsonNode.Parse("999999999"));
        });
        Check.True(ReadState(Gate("1.0", "1.0", false)).Succeeded, "A maximum that equals the line is not over it.");
        Check.True(ReadState(Gate("1.000001", "1.0", true)).Succeeded, "A maximum one millionth over the line is over it.");
        Check.True(ReadState(Gate("0.400000", "999999999.999999", false)).Succeeded, "Measures at the edge of the form are read.");
        Violates("InvalidPayload", () => State(Gate("1.0", "1.0", true)));
        Violates("InvalidPayload", () => State(Gate("1.000001", "1.0", false)));

        // An alias may be named by the sentences that the document lists, and by no other.
        var failedCamera = Mutate("state-initial.response.json", root =>
        {
            Put(root, "cameras[0].state", "failed");
            Put(root, "cameras[0].failureText", "CAM-A could not be opened");
        });
        Check.True(ReadState(failedCamera).Succeeded, "A failure text may name its camera.");
        Check.True(ReadState(Mutate("state-hold-power-cycle.response.json", root => Put(root, "holds[0].action", "CAM-B is held"))).Succeeded, "The sentence of a hold may name its camera.");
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
    // camera (the sentences of a hold, the failure text of a camera). The calibration adds seven fields, and the
    // press rows and the table of refusals of the hello carry the sentences of the 12 presses and the 26 codes.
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
        yield return ("step camera", "state-live", false, (root, text) => Put(root, "stepPosition.cameras[0].text", text));
        yield return ("capture row", "state-capture-capturing", false, (root, text) => Put(root, "capture.rows[0].text", text));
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

        // The calibration.
        yield return ("calibration entry row", "state-cal-guide", false, (root, text) => Put(root, "calibration.entryRows[0].text", text));
        yield return ("calibration row", "state-cal-guide", false, (root, text) => Put(root, "calibration.rows[0].text", text));
        yield return ("calibration choice label", "state-cal-guide", false, (root, text) => Put(root, "calibration.choices[0].label", text));
        yield return ("calibration choice reason", "state-cal-guide-hold", false, (root, text) =>
        {
            Put(root, "calibration.choices[0].reason", text);
        });
        yield return ("calibration chip", "state-cal-idle-updated-unchecked", false, (root, text) => Put(root, "calibration.inForce.chip", text));
        yield return ("calibration mark row", "state-cal-idle-updated-unchecked", false, (root, text) => Put(root, "calibration.inForce.rows[0].text", text));
        yield return ("calibration suggestion row", "state-cal-idle-suggest", false, (root, text) => Put(root, "calibration.suggest.rows[0].text", text));
        yield return ("press reason of the flow", "state-cal-guide", false, (root, text) => Put(root, "presses[2].reason", text));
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
            foreach (var text in new[] { "stopped", "version 1.2.3", "frame 12 of 30", "12:3", "2001", "1/125", new string('x', 512) })
            {
                Check.True(ReadState(Mutate($"{sample}.response.json", root => set(root, text))).Succeeded, $"{name}: '{text}' is a sentence.");
            }
        }

        // The sentences of the hello: the table of the 26 refusals and the amounts. None of them names a camera.
        void HelloRead(string json) => WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(json, "wd-0001");
        for (var index = 0; index < WpdCameraAgentProtocolV4.PressNotAllowedCodes.Count; index += 5)
        {
            var path = $"pressRefusals[{index}].text";
            foreach (var text in DisclosingTexts.Concat(AliasTexts))
            {
                Violates("InvalidPayload", () => HelloRead(Mutate("hello.response.json", root => Put(root, path, text))));
            }
        }

        foreach (var text in DisclosingTexts.Concat(AliasTexts))
        {
            Violates("InvalidPayload", () => HelloRead(Mutate("hello.response.json", root => Put(root, "pressRefusals[25].text", text))));
            Violates("InvalidPayload", () => HelloRead(Mutate("hello.response.json", root => Put(root, "stepPosition.sizes[0].text", text))));
        }

        // The refusal detail is the fixed sentence of its code only: a longer or another sentence is refused, and the
        // sentence of the previous version is not the sentence of this one.
        Violates("InvalidPayload", () => WpdCameraAgentProtocolV4Codec.DeserializeStateResponse(
            Mutate("refuse-wrong-marker.response.json", root => Put(root, "detail", "the request is not the WPD dual v4 protocol for this host.")),
            RequestIdOf("refuse-wrong-marker.request.json"),
            Registered));
        Violates("InvalidPayload", () => WpdCameraAgentProtocolV4Codec.DeserializeStateResponse(
            Mutate("refuse-wrong-marker.response.json", root => Put(root, "detail", WpdCameraAgentProtocolV4.PreviousProtocolRequiredDetail)),
            RequestIdOf("refuse-wrong-marker.request.json"),
            Registered));

        Check.True(
            WpdCameraAgentProtocolV4Codec.TextMentionsCameraAlias("xCAM-D") &&
            WpdCameraAgentProtocolV4Codec.TextMentionsCameraAlias("cam-b") &&
            !WpdCameraAgentProtocolV4Codec.TextMentionsCameraAlias("CAM") &&
            !WpdCameraAgentProtocolV4Codec.TextMentionsCameraAlias("CAM-1") &&
            !WpdCameraAgentProtocolV4Codec.TextMentionsCameraAlias("camera A"),
            "The alias form is CAM- and a letter, in any case, wherever it stands in a sentence.");

        // The run ID and the digest are in the structural fields only: no sentence of any sample carries one.
        var runIds = new List<string>();
        var digests = new List<string>();
        var sentences = new List<string>();
        foreach (var sample in LoadCases().Where(sample => sample.Accept && sample.Operation is "state" or "hello"))
        {
            CollectStrings(Node(sample.Response)["payload"]!, string.Empty, runIds, digests, sentences);
        }

        Check.True(runIds.Count > 0 && digests.Count > 0, "The samples have run IDs and digests.");
        Check.True(sentences.Count > LoadCases().Count, "The samples have their sentences.");
        foreach (var sentence in sentences)
        {
            Check.False(WpdCameraAgentProtocolV4Codec.TextCarriesForbiddenContent(sentence), $"A sentence of a sample carries what a sentence may not: {sentence}");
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
                    case "text" or "reason" or "detail" or "action" or "accept" or "cancel" or "position" or "failureText" or "label" or "chip":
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
        Check.Equal(WpdCameraAgentProtocolV4.PressNotAllowedCodes.Count, hello.PressRefusals.Count);

        // Each code of each press: the answer is read with the sentence of the hello table for that code, word for word.
        var seen = new HashSet<string>();
        foreach (var press in Enum.GetValues<WpdV4Press>())
        {
            var sent = new WpdV4PressResult
            {
                Press = press,
                PressId = new string('c', 32),
                CameraAlias = "CAM-B",
                Direction = WpdV4StepDirection.Left,
                Size = WpdV4StepSize.Fine,
                SeenSerial = 0,
                SeenHoldSerial = 1,
                SeenSettingsSerial = 1,
                Shot = WpdV4Shot.Mat,
                Decision = WpdV4Decision.Use,
                SeenFlowSerial = 1,
                SeenOutcomeId = 1,
            };
            foreach (var code in WpdCameraAgentProtocolV4.PressCodes[WpdCameraAgentProtocolV4.PressNames.Required[(int)press]])
            {
                var json = Mutate("refuse-capture-live-not-running.response.json", root => Put(root, "code", code));
                var refusal = WpdCameraAgentProtocolV4Codec.DeserializePressResponse(json, "wd-0100", sent, hello).Refusal!;
                Check.Equal("PressNotAllowed", refusal.ResultCode);
                Check.Equal(hello.PressRefusals.Single(row => row.Code == code).Text, refusal.Text!);
                seen.Add(code);
            }
        }

        Check.Equal(WpdCameraAgentProtocolV4.PressNotAllowedCodes.Count, seen.Count);

        // Another Agent's table gives another sentence for the same code: the client shows the table it was given.
        var other = hello with
        {
            PressRefusals = [.. hello.PressRefusals.Select(row => row with { Text = row.Text + "\u3002" })],
        };
        var sentCapture = SentOf("refuse-capture-live-not-running.request.json");
        var changed = WpdCameraAgentProtocolV4Codec.DeserializePressResponse(
            Read("refuse-capture-live-not-running.response.json"), "wd-0100", sentCapture, other).Refusal!;
        Check.Equal(other.PressRefusals.Single(row => row.Code == "liveNotRunning").Text, changed.Text!);

        // No source of this version holds a sentence of the table and no Japanese text at all.
        foreach (var file in SourceFiles)
        {
            AssertSourceHoldsNoSentence(file, hello);
        }

        return Task.CompletedTask;
    }

    internal static readonly string[] SourceFiles =
    [
        "WpdCameraAgentProtocolV4.cs",
        "WpdCameraAgentCalibrationV4.cs",
        "WpdCameraAgentProtocolV4Codec.cs",
        "WpdCameraAgentClientV4.cs",
    ];

    // A source of the stage 4 codec, types or client holds none of the sentences of the refusal table and no
    // Japanese character: the sentences are the Agent's, and this side shows them as they come.
    internal static void AssertSourceHoldsNoSentence(string fileName, WpdV4HelloResult hello)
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
        var types = typeof(WpdV4StateResult).Assembly.GetTypes()
            .Where(type => type.Namespace == "A0CameraStitcher.M3.Foundation.Hardware" && type.Name.StartsWith("WpdV4", StringComparison.Ordinal) && !type.IsEnum)
            .ToList();
        Check.True(types.Count >= 30, "The types of the answer were found.");
        foreach (var name in new[] { "WpdV4Calibration", "WpdV4CalibrationChoice", "WpdV4CalibrationOutcome", "WpdV4InForce", "WpdV4OutcomeImage", "WpdV4SeamColumns", "WpdV4CalibrationSuggest" })
        {
            Check.True(types.Any(type => type.Name == name), $"The type {name} is one of the types of the answer.");
        }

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
                    type.Name.StartsWith("WpdV4Reply", StringComparison.Ordinal) && method.Name is "Accepted" or "Refused",
                    $"{type.Name}.{method.Name} is a method of a type of the answer.");
            }
        }

        // The numbers of the gate are decimals, as they came: nothing of the types compares them.
        var gate = new WpdV4Gate { MaxPx = 2.0m, LinePx = 1.0m };
        Check.Equal(2.0m, gate.MaxPx!.Value);
        Check.Equal(1.0m, gate.LinePx);

        return Task.CompletedTask;
    }

    // ---- what a screen may ask of the calibration -------------------------------------------------

    public static Task CalibrationControlsAreOpenOnlyForAStageFourAgentAndAnOfferedChoiceAsync()
    {
        var guide = ReadState(Read("state-cal-guide.response.json")).Value!;
        var guideHold = ReadState(Read("state-cal-guide-hold.response.json")).Value!;
        var result = ReadState(Read("state-cal-result-usable.response.json")).Value!;
        var unchecked_ = ReadState(Read("state-cal-result-unchecked.response.json")).Value!;
        var idle = ReadState(Read("state-live-ready.response.json")).Value!;
        var withChip = ReadState(Read("state-cal-idle-updated-unchecked.response.json")).Value!;

        // The choices that the Agent offers and enables can be pressed when the Agent is of stage 4 and the screen allows it.
        Check.True(WpdStage4CalibrationControls.CanPress(4, guide, WpdV4CalibrationAction.ShootMat, true), "The shot is offered and enabled.");
        Check.True(WpdStage4CalibrationControls.CanPress(4, guide, WpdV4CalibrationAction.Leave, true), "Leaving is offered and enabled.");
        Check.True(WpdStage4CalibrationControls.CanPress(4, idle, WpdV4CalibrationAction.Open, true), "The start is offered and enabled.");
        Check.True(WpdStage4CalibrationControls.CanPress(4, result, WpdV4CalibrationAction.Use, true), "A usable result can be used.");
        Check.True(WpdStage4CalibrationControls.CanPress(4, unchecked_, WpdV4CalibrationAction.UseUnchecked, true), "An unverified result can be used as it is.");

        // A choice that the Agent does not offer, or offers and does not enable, is not pressed whatever the screen says.
        Check.False(WpdStage4CalibrationControls.CanPress(4, guide, WpdV4CalibrationAction.Use, true), "A choice that is not offered.");
        Check.False(WpdStage4CalibrationControls.CanPress(4, result, WpdV4CalibrationAction.UseUnchecked, true), "A usable result does not offer the unverified use.");
        Check.False(WpdStage4CalibrationControls.CanPress(4, unchecked_, WpdV4CalibrationAction.Use, true), "An unverified result does not offer the plain use.");
        Check.False(WpdStage4CalibrationControls.CanPress(4, guideHold, WpdV4CalibrationAction.ShootMat, true), "A choice that the Agent does not enable.");
        Check.True(WpdStage4CalibrationControls.CanPress(4, guideHold, WpdV4CalibrationAction.Leave, true), "Leaving stays possible while a hold stands.");

        // The screen can only take away, and an Agent of another stage is never sent a press of the calibration.
        foreach (var action in Enum.GetValues<WpdV4CalibrationAction>())
        {
            foreach (var state in new[] { guide, guideHold, result, unchecked_, idle })
            {
                Check.False(WpdStage4CalibrationControls.CanPress(4, state, action, false), "The screen does not allow it.");
                foreach (var stage in new int?[] { null, 0, 1, 2, 3, 5 })
                {
                    Check.False(WpdStage4CalibrationControls.CanPress(stage, state, action, true), $"An Agent of stage {stage} is not asked.");
                    Check.False(WpdStage4CalibrationControls.CanPress(stage, state, action, false), $"An Agent of stage {stage} is not asked.");
                }
            }

            Check.False(WpdStage4CalibrationControls.CanPress(4, null, action, true), "No state, no press.");
        }

        // The choice is handed on as the Agent said it, and the mark for the title bar is the Agent's own words.
        Check.Equal(guideHold.Calibration.Choices[0].Reason, WpdStage4CalibrationControls.ChoiceOf(guideHold, WpdV4CalibrationAction.ShootMat)!.Reason);
        Check.True(WpdStage4CalibrationControls.ChoiceOf(guide, WpdV4CalibrationAction.Abort) is null, "A choice that is not offered is not made up.");
        Check.True(WpdStage4CalibrationControls.ChoiceOf(null, WpdV4CalibrationAction.Open) is null, "No state, no choice.");
        Check.Equal(withChip.Calibration.InForce.Chip, WpdStage4CalibrationControls.ChipText(withChip)!);
        Check.True(WpdStage4CalibrationControls.ChipText(guide) is null, "A mark that is checked has no chip.");
        Check.True(WpdStage4CalibrationControls.ChipText(null) is null, "No state, no chip.");

        // The helper holds no sentence and no Japanese character.
        var source = File.ReadAllText(Path.Combine(FindRepositoryRoot(), "src", "m3", "Foundation", "Hardware", "WpdStage4CalibrationControls.cs"));
        Check.False(
            source.Any(character => character is >= '\u3040' and <= '\u30FF' or >= '\u4E00' and <= '\u9FFF' or >= '\uFF00' and <= '\uFFEF'),
            "The controls hold no sentence.");
        return Task.CompletedTask;
    }

    // ---- the codecs of the four versions refuse each other ----------------------------------------

    public static Task CodecsOfTheFourVersionsRefuseEachOthersAnswersAsync()
    {
        var v4Cases = LoadCases();

        // The earlier codecs do not read any v4 answer in the v4 envelope: the schema is not their own.
        var v4Answers = 0;
        foreach (var sample in v4Cases)
        {
            var json = Read(sample.Response);
            var node = JsonNode.Parse(json)!;
            if (node["schemaVersion"]!.GetValue<string>() != WpdCameraAgentProtocolV4.SchemaVersion)
            {
                continue;
            }

            var requestId = node["requestId"]!.GetValue<string>();
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(json, requestId));
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(json, requestId, Registered));
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV3Codec.DeserializeCompositeFrameResponse(json, requestId));
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(json, requestId));
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(json, requestId, Registered));
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolV2Codec.DeserializeCompositeFrameResponse(json, requestId));
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolCodec.DeserializeHelloResponse(json, requestId));
            Violates("WpdDualProtocolRequired", () => WpdCameraAgentProtocolCodec.DeserializeStateResponse(json, requestId, Registered));
            v4Answers++;
        }

        Check.True(v4Answers > 0, "The answers of this version were read by the earlier codecs.");

        // The v4 codec does not read any answer of an earlier version as an answer of its own: the answer of the
        // previous version's refusal of this request is the one that the first hello reads as a mismatch, and every
        // other answer is invalid. Nothing is valid, and nothing but that refusal is a mismatch.
        var answers = 0;
        var mismatches = 0;
        foreach (var directory in new[] { V3FixtureDirectory, V2FixtureDirectory, V1FixtureDirectory })
        {
            using var index = JsonDocument.Parse(ReadFrom(directory, "index.json"));
            foreach (var item in index.RootElement.GetProperty("cases").EnumerateArray())
            {
                var json = ReadFrom(directory, item.GetProperty("response").GetString()!);
                var node = JsonNode.Parse(json)!;
                var requestId = node["requestId"]!.GetValue<string>();
                var isPreviousRefusal =
                    node["schemaVersion"]!.GetValue<string>() == WpdCameraAgentProtocolV4.PreviousSchemaVersion &&
                    node["success"]!.GetValue<bool>() == false &&
                    node["resultCode"]!.GetValue<string>() == "WpdDualProtocolRequired" &&
                    node["payload"]!.AsObject().Count == 1 &&
                    node["payload"]!["detail"]?.GetValue<string>() == WpdCameraAgentProtocolV4.PreviousProtocolRequiredDetail;

                var reading = WpdCameraAgentProtocolV4Codec.ReadHelloAnswer(json, requestId, firstHello: true);
                Check.Equal(isPreviousRefusal ? WpdV4AnswerVerdict.VersionMismatch : WpdV4AnswerVerdict.Invalid, reading.Verdict);
                if (isPreviousRefusal)
                {
                    mismatches++;
                }

                // It is never a mismatch in any other operation, and never a mismatch once a hello was accepted.
                Check.Equal(WpdV4AnswerVerdict.Invalid, WpdCameraAgentProtocolV4Codec.ReadHelloAnswer(json, requestId, firstHello: false).Verdict);
                Violates("InvalidPayload", () => WpdCameraAgentProtocolV4Codec.DeserializeStateResponse(json, requestId, Registered));
                Violates("InvalidPayload", () => WpdCameraAgentProtocolV4Codec.DeserializeCompositeFrameResponse(json, requestId));
                answers++;
            }
        }

        Check.True(answers > 0, "The answers of the three earlier versions were read.");
        Check.True(mismatches >= 1, "The previous version's refusal of another version's request is among them.");

        // The four write different requests, and a v4 request names the v4 schema.
        var v4Hello = WpdCameraAgentProtocolV4Codec.CreateHelloRequest("r-1");
        Check.True(v4Hello != WpdCameraAgentProtocolV3Codec.CreateHelloRequest("r-1"), "A v4 hello is not a v3 hello.");
        Check.True(v4Hello != WpdCameraAgentProtocolV2Codec.CreateHelloRequest("r-1"), "A v4 hello is not a v2 hello.");
        Check.True(v4Hello != WpdCameraAgentProtocolCodec.CreateHelloRequest("r-1"), "A v4 hello is not a v1 hello.");
        Check.Equal("a0.camera-agent.wpd-dual.v4", JsonNode.Parse(v4Hello)!["schemaVersion"]!.GetValue<string>());
        Check.True(
            new[]
            {
                WpdCameraAgentProtocol.SchemaVersion, WpdCameraAgentProtocolV2.SchemaVersion,
                WpdCameraAgentProtocolV3.SchemaVersion, WpdCameraAgentProtocolV4.SchemaVersion,
            }.Distinct().Count() == 4,
            "The four schemas differ.");
        Check.Equal(WpdCameraAgentProtocolV3.Marker, WpdCameraAgentProtocolV4.Marker);
        Check.Equal(4, WpdCameraAgentProtocolV4.Stage);
        Check.Equal(3, WpdCameraAgentProtocolV3.Stage);

        // The v3 codec answers a v4 request with its own refusal, which is the answer that this codec reads as a mismatch.
        var v3Refusal = Read("v3-codec-refuses-v4-hello.response.json");
        Check.Equal(
            WpdV4AnswerVerdict.VersionMismatch,
            WpdCameraAgentProtocolV4Codec.ReadHelloAnswer(v3Refusal, "wd-0001", firstHello: true).Verdict);
        Check.Equal("a0.camera-agent.wpd-dual.v3", Node("v3-codec-refuses-v4-hello.response.json")["schemaVersion"]!.GetValue<string>());
        return Task.CompletedTask;
    }

    // ---- requests that the client writes ----------------------------------------------------------

    public static Task PressRequestsAreWrittenFieldForFieldAsync()
    {
        var id = WpdCameraAgentProtocolV4Codec.NewPressId();
        const string Head =
            "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v4\",\"simulation\":false,\"marker\":\"WpdDual\",\"requestId\":\"r-1\",\"operation\":\"press\",\"payload\":{";

        Check.Equal(Head + "\"press\":\"StartLive\",\"pressId\":\"" + id + "\"}}", WpdCameraAgentProtocolV4Codec.CreatePressRequest("r-1", WpdV4Press.StartLive, id));
        Check.Equal(Head + "\"press\":\"StopLive\",\"pressId\":\"" + id + "\"}}", WpdCameraAgentProtocolV4Codec.CreatePressRequest("r-1", WpdV4Press.StopLive, id));
        Check.Equal(
            Head + "\"press\":\"CapturePair\",\"pressId\":\"" + id + "\",\"seenSerial\":7}}",
            WpdCameraAgentProtocolV4Codec.CreateCapturePairRequest("r-1", id, 7));
        Check.Equal(
            Head + "\"press\":\"RecalibrationOpen\",\"pressId\":\"" + id + "\"}}",
            WpdCameraAgentProtocolV4Codec.CreateRecalibrationOpenRequest("r-1", id));
        Check.Equal(
            Head + "\"press\":\"RecalibrationShoot\",\"pressId\":\"" + id + "\",\"shot\":\"mat\",\"seenFlowSerial\":481259}}",
            WpdCameraAgentProtocolV4Codec.CreateRecalibrationShootRequest("r-1", id, WpdV4Shot.Mat, 481259));
        Check.Equal(
            Head + "\"press\":\"RecalibrationShoot\",\"pressId\":\"" + id + "\",\"shot\":\"drawing\",\"seenFlowSerial\":1}}",
            WpdCameraAgentProtocolV4Codec.CreateRecalibrationShootRequest("r-1", id, WpdV4Shot.Drawing, 1));
        Check.Equal(
            Head + "\"press\":\"RecalibrationAbort\",\"pressId\":\"" + id + "\",\"seenFlowSerial\":481263}}",
            WpdCameraAgentProtocolV4Codec.CreateRecalibrationAbortRequest("r-1", id, 481263));
        Check.Equal(
            Head + "\"press\":\"RecalibrationLeave\",\"pressId\":\"" + id + "\",\"seenFlowSerial\":481260}}",
            WpdCameraAgentProtocolV4Codec.CreateRecalibrationLeaveRequest("r-1", id, 481260));
        var names = new[] { "use", "useUnchecked", "retake", "quit" };
        foreach (var decision in Enum.GetValues<WpdV4Decision>())
        {
            Check.Equal(
                Head + "\"press\":\"RecalibrationDecide\",\"pressId\":\"" + id + "\",\"decision\":\"" + names[(int)decision] + "\",\"seenFlowSerial\":481265,\"seenOutcomeId\":733140}}",
                WpdCameraAgentProtocolV4Codec.CreateRecalibrationDecideRequest("r-1", id, decision, 481265, 733140));
        }

        // The largest serials are written.
        Check.True(WpdCameraAgentProtocolV4Codec.CreateRecalibrationLeaveRequest("r-1", id, int.MaxValue).Contains("\"seenFlowSerial\":2147483647}", StringComparison.Ordinal), "The largest flow serial is written.");
        Check.True(WpdCameraAgentProtocolV4Codec.CreateRecalibrationDecideRequest("r-1", id, WpdV4Decision.Quit, int.MaxValue, int.MaxValue).Contains("\"seenOutcomeId\":2147483647}", StringComparison.Ordinal), "The largest outcome id is written.");

        // Every request has a press ID and a request ID of the right form.
        foreach (var write in new Func<string, string, string>[]
                 {
                     (request, press) => WpdCameraAgentProtocolV4Codec.CreateRecalibrationOpenRequest(request, press),
                     (request, press) => WpdCameraAgentProtocolV4Codec.CreateRecalibrationShootRequest(request, press, WpdV4Shot.Mat, 1),
                     (request, press) => WpdCameraAgentProtocolV4Codec.CreateRecalibrationAbortRequest(request, press, 1),
                     (request, press) => WpdCameraAgentProtocolV4Codec.CreateRecalibrationDecideRequest(request, press, WpdV4Decision.Retake, 1, 1),
                     (request, press) => WpdCameraAgentProtocolV4Codec.CreateRecalibrationLeaveRequest(request, press, 1),
                 })
        {
            Violates("InvalidPressId", () => write("r-1", new string('0', 32)));
            Violates("InvalidPressId", () => write("r-1", id.ToUpperInvariant()));
            Violates("InvalidPressId", () => write("r-1", id[..31]));
            Violates("InvalidRequestId", () => write("bad id", id));
            Violates("InvalidRequestId", () => write(string.Empty, id));
        }

        // The checks that run before a press ID is made.
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV4Codec.ValidateRecalibrationShoot(WpdV4Shot.Mat, 0));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV4Codec.ValidateRecalibrationShoot((WpdV4Shot)2, 1));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV4Codec.ValidateRecalibrationDecide(WpdV4Decision.Use, 1, 0));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV4Codec.ValidateRecalibrationDecide((WpdV4Decision)4, 1, 1));
        WpdCameraAgentProtocolV4Codec.ValidateRecalibrationShoot(WpdV4Shot.Drawing, 1);
        WpdCameraAgentProtocolV4Codec.ValidateRecalibrationDecide(WpdV4Decision.UseUnchecked, int.MaxValue, int.MaxValue);
        return Task.CompletedTask;
    }

    // ---- envelope and fields: what the earlier versions refuse, this one refuses -------------------

    public static Task BrokenAnswersAreViolationsAsync()
    {
        var helloId = RequestIdOf("hello.request.json");
        var frameId = RequestIdOf("frame.request.json");
        var compositeId = RequestIdOf("composite-frame.request.json");

        void Hello(string json) => WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(json, helloId);
        void Frame(string json) => WpdCameraAgentProtocolV4Codec.DeserializeFrameResponse(json, frameId, "CAM-A", Registered);
        void Composite(string json) => WpdCameraAgentProtocolV4Codec.DeserializeCompositeFrameResponse(json, compositeId);

        // Envelope.
        Violates("MalformedEnvelope", () => Hello(string.Empty));
        Violates("MalformedEnvelope", () => Hello("[]"));
        Violates("MalformedEnvelope", () => Hello(Read("hello.response.json") + new string(' ', 1024 * 1024)));
        Violates("MalformedEnvelope", () => Hello(Read("hello.response.json").Replace("\"success\": true,", "\"success\": true,/*x*/", StringComparison.Ordinal)));
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => root["extra"] = true)));
        Violates("UnexpectedField", () => Hello(Mutate("hello.response.json", root => root.Remove("success"))));
        Violates("UnexpectedField", () => Hello(Read("hello.response.json").Replace("\"success\": true,", "\"success\": true, \"success\": true,", StringComparison.Ordinal)));
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root => root["success"] = "true")));

        // Another version, marker or simulation flag in a hello is a broken answer here (only two answers are a mismatch).
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => root["simulation"] = true)));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => root["marker"] = "HardwareBinding")));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => root["schemaVersion"] = "a0.camera-agent.wpd-dual.v2")));
        Violates("InvalidPayload", () => Hello(Mutate("hello.response.json", root => root["schemaVersion"] = "a0.camera-agent.wpd-dual.v3")));
        Violates("RequestIdMismatch", () => Hello(Mutate("hello.response.json", root => root["requestId"] = "wd-9999")));
        Violates("UnexpectedResultCode", () => Hello(Mutate("hello.response.json", root => root["resultCode"] = "AgentState")));
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root => root["payload"] = new JsonArray())));
        Violates("InvalidFieldType", () => Hello(Mutate("hello.response.json", root => Put(root, "cameras", "CAM-A"))));

        // A refusal that is not defined for the operation, or that carries a sentence of its own.
        Violates("UnexpectedResultCode", () => Hello(Mutate("refuse-capture-live-not-running.response.json", root => root["requestId"] = helloId)));
        Violates("RequestIdMismatch", () => Hello(Mutate("refuse-too-large.response.json", root => root["resultCode"] = "PressIdTableFull")));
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
        Violates("UnexpectedField", () => Composite(Mutate("composite-frame.response.json", root => Put(root, "extra", 1))));

        // The integers of the wire (D6): no leading zero, no sign, no fraction and no exponent.
        var flowSerial = "\"flowSerial\": " + Node("state-cal-guide.response.json")["payload"]!["calibration"]!["flowSerial"]!.GetValue<int>().ToString(System.Globalization.CultureInfo.InvariantCulture);
        Check.True(Read("state-cal-guide.response.json").Contains(flowSerial, StringComparison.Ordinal), "The flow serial of the sample is written as an integer.");
        Violates("MalformedEnvelope", () => State(Read("state-cal-guide.response.json").Replace(flowSerial, flowSerial.Replace(": ", ": 0", StringComparison.Ordinal), StringComparison.Ordinal)));
        Violates("MalformedEnvelope", () => State(Read("state-cal-guide.response.json").Replace(flowSerial, flowSerial.Replace(": ", ": +", StringComparison.Ordinal), StringComparison.Ordinal)));
        Violates("InvalidFieldType", () => State(Read("state-cal-guide.response.json").Replace(flowSerial, flowSerial + "e0", StringComparison.Ordinal)));
        Violates("InvalidFieldType", () => State(Read("state-live.response.json").Replace("\"serial\": 0", "\"serial\": -0", StringComparison.Ordinal)));

        // The request ID that an answer is read against is a fault of the caller when it is malformed.
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(Read("hello.response.json"), "bad id"));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV4Codec.DeserializeFrameResponse(Read("frame.response.json"), frameId, "CAM-C", Registered));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV4Codec.DeserializeStateResponse(Read("state-live.response.json"), RequestIdOf("state.request.json"), ["CAM-A", "CAM-A"]));
        return Task.CompletedTask;
    }
}
