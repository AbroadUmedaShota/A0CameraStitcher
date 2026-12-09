using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The tests of the one-button recalibration of <c>a0.camera-agent.wpd-dual.v3</c> (#351, #439): the operation <c>calibration</c> and
/// the press <c>Recalibration</c>. They build their answers in code and read no sample of the calibration, so they stand before the
/// samples of the agreement exist. When the samples arrive, the round trip of every sample (the request written byte for byte, the
/// answer read, the refusals read as refusals) is added here as one more test, modelled on
/// <see cref="SeamViewSamplesAreReadAndWrittenAsync"/> and reading the section <c>calibration</c> of the index.
/// </summary>
static partial class WpdCameraAgentProtocolV3Tests
{
    private const string CalibrationRequestId = "wd-0950";
    private const string CalibrationRun = "run-1234567890123-1234567890";
    private static readonly string CalibrationSample = new('a', 64);
    private static readonly string CalibrationCrops = new('b', 64);

    // ---- the answers, built in code -----------------------------------------------------------------

    private static JsonObject CalibrationRow(string text) => new() { ["kind"] = "info", ["text"] = text };

    // Rows that differ from each other and hold no digit, no word that the text rules forbid and no camera alias.
    private static JsonArray CalibrationRows(int count) =>
        new(Enumerable.Range(0, count).Select(index => (JsonNode?)CalibrationRow("Row " + (char)('A' + index))).ToArray());

    private static JsonObject CalibrationChoice(string action, bool enabled = true, string reason = "") => new()
    {
        ["action"] = action,
        ["label"] = "Go on",
        ["enabled"] = enabled,
        ["reason"] = reason,
        ["safe"] = action == "quit",
    };

    internal static JsonObject CalibrationOutcome(string verdict = "usable", string kind = "none", bool sample = true, bool crops = true)
    {
        var images = new JsonArray();
        if (sample)
        {
            images.Add(new JsonObject { ["part"] = "sample", ["sha256"] = CalibrationSample, ["bytes"] = 2048 });
        }

        if (crops)
        {
            images.Add(new JsonObject { ["part"] = "seamCrops", ["sha256"] = CalibrationCrops, ["bytes"] = 1024 });
        }

        return new JsonObject
        {
            ["outcomeId"] = 9,
            ["verdict"] = verdict,
            ["unverifiedKind"] = kind,
            ["runId"] = CalibrationRun,
            ["images"] = images,
            ["seamColumns"] = sample ? new JsonObject { ["newPx"] = 120, ["previousPx"] = 118 } : null,
        };
    }

    private static JsonObject CalibrationInForce(string mark = "checked", int? sequence = 3, string chip = "", int rows = 0) => new()
    {
        ["sequence"] = sequence,
        ["mark"] = mark,
        ["chip"] = chip,
        ["rows"] = CalibrationRows(rows),
    };

    internal static JsonObject CalibrationPayload(
        string phase,
        string[] actions,
        bool busy,
        JsonObject? outcome = null,
        JsonObject? inForce = null,
        JsonObject? suggest = null) => new()
    {
        ["phase"] = phase,
        ["flowSerial"] = 4,
        ["entryRows"] = CalibrationRows(2),
        ["rows"] = CalibrationRows(phase == "idle" ? 0 : 1),
        ["busy"] = busy,
        ["choices"] = new JsonArray(actions.Select(action => (JsonNode?)CalibrationChoice(action)).ToArray()),
        ["outcome"] = outcome,
        ["inForce"] = inForce ?? CalibrationInForce(),
        ["suggest"] = suggest,
    };

    internal static string CalibrationAnswer(JsonObject payload, string requestId = CalibrationRequestId) =>
        Mutate("hello.response.json", root =>
        {
            root["requestId"] = requestId;
            root["resultCode"] = "Calibration";
            root["payload"] = payload.DeepClone();
        });

    private static WpdV3Reply<WpdV3Calibration> ReadCalibrationAnswer(string json) =>
        WpdCameraAgentProtocolV3Codec.DeserializeCalibrationResponse(json, CalibrationRequestId);

    private static WpdV3Calibration ReadCalibrationPayload(JsonObject payload)
    {
        var reply = ReadCalibrationAnswer(CalibrationAnswer(payload));
        Check.True(reply.Succeeded, "The answer is read as an acceptance.");
        return reply.Value!;
    }

    // Every phase with the choices that its table gives, each in the form the Agent writes it.
    private static IEnumerable<(string Id, JsonObject Payload)> CalibrationPhaseCases()
    {
        yield return ("idle", CalibrationPayload("idle", ["open"], false));
        yield return ("idle with a suggestion", CalibrationPayload("idle", ["open"], false, suggest: new JsonObject { ["rows"] = CalibrationRows(1) }));
        yield return ("guide", CalibrationPayload("guide", ["shootMat", "leave"], false));
        yield return ("capturingMat", CalibrationPayload("capturingMat", [], true));
        yield return ("awaitingDrawing", CalibrationPayload("awaitingDrawing", ["shootDrawing", "leave"], false));
        yield return ("capturingDrawing", CalibrationPayload("capturingDrawing", [], true));
        yield return ("computing", CalibrationPayload("computing", ["abort"], true));
        yield return ("result usable", CalibrationPayload("result", ["use", "retake", "quit"], false, CalibrationOutcome()));
        yield return ("result unchecked", CalibrationPayload("result", ["useUnchecked", "retake", "quit"], false, CalibrationOutcome("usableUnverified", "unchecked")));
        yield return ("result line not met", CalibrationPayload("result", ["useUnchecked", "retake", "quit"], false, CalibrationOutcome("usableUnverified", "lineNotMet")));
        yield return ("result unusable without pictures", CalibrationPayload("result", ["retake", "quit"], false, CalibrationOutcome("unusable", "none", sample: false, crops: false)));
        yield return ("result unusable with the crops", CalibrationPayload("result", ["retake", "quit"], false, CalibrationOutcome("unusable", "none", sample: false)));
        yield return ("committing", CalibrationPayload("committing", [], true, CalibrationOutcome()));
        yield return ("composing", CalibrationPayload("composing", [], true));
    }

    // ---- the names and the tables ---------------------------------------------------------------------

    public static Task RecalibrationNamesAndTablesAreTheNamesOfTheAgreementAsync()
    {
        // The three names of the frame's slots: the operations and the presses (the names of the first two of each pair are only
        // names here; the operations and presses of the autofocus area and of the one-camera capture have no type yet).
        Check.Equal("afArea", WpdCameraAgentProtocolV3.Operations.AfArea);
        Check.Equal("calibration", WpdCameraAgentProtocolV3.Operations.Calibration);
        Check.Equal("oneCameraCapture", WpdCameraAgentProtocolV3.Operations.OneCameraCapture);
        Check.Equal("MoveAfArea", WpdCameraAgentProtocolV3.PressNames.MoveAfArea);
        Check.Equal("Recalibration", WpdCameraAgentProtocolV3.PressNames.Recalibration);
        Check.Equal("CaptureOne", WpdCameraAgentProtocolV3.PressNames.CaptureOne);
        Check.Equal("Calibration", WpdCameraAgentProtocolV3.ResultCodes.Calibration);

        // The presses are outside the fixed table of seven, and only the recalibration has a press type so far.
        foreach (var name in new[]
        {
            WpdCameraAgentProtocolV3.PressNames.MoveAfArea, WpdCameraAgentProtocolV3.PressNames.Recalibration, WpdCameraAgentProtocolV3.PressNames.CaptureOne,
        })
        {
            Check.False(WpdCameraAgentProtocolV3.PressNames.Required.Contains(name), $"{name} is outside the fixed press table.");
        }

        Check.True(Enum.GetNames<WpdV3Press>().Contains("Recalibration"), "The recalibration has its press type.");
        Check.True(Enum.GetNames<WpdV3Press>().Contains("MoveAfArea"), "The autofocus area press has its press type (#426).");
        Check.False(Enum.GetNames<WpdV3Press>().Contains("CaptureOne"), "The one-camera capture press has no type yet.");
        Check.False(Enum.GetNames<WpdV3Press>().Contains("Calibration"), "The calibration operation has no press.");

        // The refusal codes of the press are the seven of the pair capture, and the total of the codes stays 17.
        var expected = new[]
        {
            "liveNotRunning", "captureRunning", "seenSerialChanged", "compositeNotReady", "cameraHold", "holdRecordUnreadable", "settingsWriteHold",
        };
        Check.SequenceEqual(expected, WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.Recalibration]);
        Check.SequenceEqual(
            WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.Required[(int)WpdV3Press.CapturePair]],
            WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.Recalibration]);
        Check.Equal(17, WpdCameraAgentProtocolV3.PressNotAllowedCodes.Count);
        Check.True(
            WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.Recalibration]
                .All(code => WpdCameraAgentProtocolV3.PressNotAllowedCodes.Contains(code)),
            "The press uses codes of the fixed refusal table only.");

        // The words of the tables, in the order of their enums.
        Check.Equal(9, WpdCameraAgentProtocolV3.CalibrationPhases.Count);
        Check.Equal(9, WpdCameraAgentProtocolV3.RecalibrationActions.Count);
        AssertEnumFollows<WpdV3CalibrationPhase>(WpdCameraAgentProtocolV3.CalibrationPhases);
        AssertEnumFollows<WpdV3RecalibrationAction>(WpdCameraAgentProtocolV3.RecalibrationActions);
        AssertEnumFollows<WpdV3OutcomeVerdict>(WpdCameraAgentProtocolV3.OutcomeVerdicts);
        AssertEnumFollows<WpdV3UnverifiedKind>(WpdCameraAgentProtocolV3.UnverifiedKinds);
        AssertEnumFollows<WpdV3OutcomePart>(WpdCameraAgentProtocolV3.OutcomeImageParts);
        AssertEnumFollows<WpdV3InForceMark>(WpdCameraAgentProtocolV3.InForceMarks);
        Check.Equal(16, WpdCameraAgentProtocolV3.MaximumCalibrationRows);
        Check.Equal(4, WpdCameraAgentProtocolV3.MaximumCalibrationChoices);
        Check.Equal(2, WpdCameraAgentProtocolV3.MaximumOutcomeImages);
        Check.Equal(999_999, WpdCameraAgentProtocolV3.MaximumInForceSequence);
        return Task.CompletedTask;
    }

    // ---- the requests -------------------------------------------------------------------------------

    public static Task CalibrationRequestHasAnEmptyPayloadAsync()
    {
        var request = WpdCameraAgentProtocolV3Codec.CreateCalibrationRequest("r-1");
        Check.True(request.EndsWith("\"operation\":\"calibration\",\"payload\":{}}", StringComparison.Ordinal), "calibration is written with an empty payload.");
        Check.Equal("a0.camera-agent.wpd-dual.v3", JsonNode.Parse(request)!["schemaVersion"]!.GetValue<string>());
        Violates("InvalidRequestId", () => WpdCameraAgentProtocolV3Codec.CreateCalibrationRequest("bad id"));
        Violates("InvalidRequestId", () => WpdCameraAgentProtocolV3Codec.CreateCalibrationRequest(string.Empty));
        return Task.CompletedTask;
    }

    // Every action, each with exactly the fields of its action.
    private static IEnumerable<(string Name, string Tail, WpdV3RecalibrationPress Press)> RecalibrationPresses()
    {
        yield return ("open", string.Empty, WpdRecalibrationPresses.Open());
        yield return ("shootMat", ",\"seenFlowSerial\":7", WpdRecalibrationPresses.ShootMat(7));
        yield return ("shootDrawing", ",\"seenFlowSerial\":7", WpdRecalibrationPresses.ShootDrawing(7));
        yield return ("abort", ",\"seenFlowSerial\":7", WpdRecalibrationPresses.Abort(7));
        yield return ("use", ",\"seenFlowSerial\":7,\"seenOutcomeId\":9", WpdRecalibrationPresses.Use(7, 9));
        yield return ("useUnchecked", ",\"seenFlowSerial\":7,\"seenOutcomeId\":9", WpdRecalibrationPresses.UseUnchecked(7, 9));
        yield return ("retake", ",\"seenFlowSerial\":7,\"seenOutcomeId\":9", WpdRecalibrationPresses.Retake(7, 9));
        yield return ("quit", ",\"seenFlowSerial\":7,\"seenOutcomeId\":9", WpdRecalibrationPresses.Quit(7, 9));
        yield return ("leave", ",\"seenFlowSerial\":7", WpdRecalibrationPresses.Leave(7));
    }

    public static Task RecalibrationPressRequestsAreWrittenFieldForFieldAsync()
    {
        var id = WpdCameraAgentProtocolV3Codec.NewPressId();
        const string Head =
            "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v3\",\"simulation\":false,\"marker\":\"WpdDual\",\"requestId\":\"r-1\",\"operation\":\"press\",\"payload\":{";

        var seen = new HashSet<WpdV3RecalibrationAction>();
        foreach (var (name, tail, press) in RecalibrationPresses())
        {
            Check.Equal(
                Head + "\"press\":\"Recalibration\",\"pressId\":\"" + id + "\",\"action\":\"" + name + "\"" + tail + "}}",
                WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest("r-1", id, press));
            Check.Equal(name, WpdCameraAgentProtocolV3.RecalibrationActions[(int)press.Action]);
            seen.Add(press.Action);
        }

        Check.Equal(Enum.GetValues<WpdV3RecalibrationAction>().Length, seen.Count);

        // The largest serial and id are written.
        Check.True(
            WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest("r-1", id, WpdRecalibrationPresses.Use(int.MaxValue, int.MaxValue))
                .EndsWith("\"seenFlowSerial\":2147483647,\"seenOutcomeId\":2147483647}}", StringComparison.Ordinal),
            "The largest serial and id are written.");

        // A press with other fields than the ones of its action is not written.
        foreach (var wrong in new[]
        {
            new WpdV3RecalibrationPress { Action = WpdV3RecalibrationAction.Open, SeenFlowSerial = 1 },
            new WpdV3RecalibrationPress { Action = WpdV3RecalibrationAction.Open, SeenOutcomeId = 1 },
            new WpdV3RecalibrationPress { Action = WpdV3RecalibrationAction.ShootMat },
            new WpdV3RecalibrationPress { Action = WpdV3RecalibrationAction.ShootMat, SeenFlowSerial = 1, SeenOutcomeId = 1 },
            new WpdV3RecalibrationPress { Action = WpdV3RecalibrationAction.ShootDrawing, SeenOutcomeId = 1 },
            new WpdV3RecalibrationPress { Action = WpdV3RecalibrationAction.Abort },
            new WpdV3RecalibrationPress { Action = WpdV3RecalibrationAction.Leave, SeenFlowSerial = 1, SeenOutcomeId = 1 },
            new WpdV3RecalibrationPress { Action = WpdV3RecalibrationAction.Use, SeenFlowSerial = 1 },
            new WpdV3RecalibrationPress { Action = WpdV3RecalibrationAction.UseUnchecked, SeenOutcomeId = 1 },
            new WpdV3RecalibrationPress { Action = WpdV3RecalibrationAction.Retake },
            new WpdV3RecalibrationPress { Action = WpdV3RecalibrationAction.Quit, SeenFlowSerial = 1 },
        })
        {
            Violates("UnexpectedField", () => WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest("r-1", id, wrong));
            Violates("UnexpectedField", () => WpdCameraAgentProtocolV3Codec.ValidateRecalibrationPress(wrong));
        }

        // A serial or an id out of range, and an action that is not one of the nine.
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest("r-1", id, WpdRecalibrationPresses.ShootMat(0)));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest("r-1", id, WpdRecalibrationPresses.Leave(-1)));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest("r-1", id, WpdRecalibrationPresses.Use(1, 0)));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest("r-1", id, WpdRecalibrationPresses.Quit(0, 1)));
        Violates("UnknownPress", () => WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest(
            "r-1", id, new WpdV3RecalibrationPress { Action = (WpdV3RecalibrationAction)99 }));
        Check.Throws<ArgumentNullException>(() => WpdCameraAgentProtocolV3Codec.ValidateRecalibrationPress(null!));

        // Every request has a press ID and a request ID of the right form.
        Violates("InvalidPressId", () => WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest("r-1", new string('0', 32), WpdRecalibrationPresses.Open()));
        Violates("InvalidPressId", () => WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest("r-1", id.ToUpperInvariant(), WpdRecalibrationPresses.Open()));
        Violates("InvalidPressId", () => WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest("r-1", id[..31], WpdRecalibrationPresses.Open()));
        Violates("InvalidRequestId", () => WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest("bad id", id, WpdRecalibrationPresses.Open()));
        Violates("InvalidRequestId", () => WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest(string.Empty, id, WpdRecalibrationPresses.Open()));
        return Task.CompletedTask;
    }

    public static Task RecalibrationPressOfAChoiceNamesTheSerialsOfItsAnswerAsync()
    {
        var result = ReadCalibrationPayload(CalibrationPayload("result", ["use", "retake", "quit"], false, CalibrationOutcome()));
        Check.Equal(WpdRecalibrationPresses.Use(4, 9), WpdRecalibrationPresses.Of(WpdV3RecalibrationAction.Use, result));
        Check.Equal(WpdRecalibrationPresses.Retake(4, 9), WpdRecalibrationPresses.Of(WpdV3RecalibrationAction.Retake, result));
        Check.Equal(WpdRecalibrationPresses.Quit(4, 9), WpdRecalibrationPresses.Of(WpdV3RecalibrationAction.Quit, result));
        Check.Equal(WpdRecalibrationPresses.UseUnchecked(4, 9), WpdRecalibrationPresses.Of(WpdV3RecalibrationAction.UseUnchecked, result));
        Check.Equal(WpdRecalibrationPresses.Open(), WpdRecalibrationPresses.Of(WpdV3RecalibrationAction.Open, result));
        Check.Equal(WpdRecalibrationPresses.ShootMat(4), WpdRecalibrationPresses.Of(WpdV3RecalibrationAction.ShootMat, result));
        Check.Equal(WpdRecalibrationPresses.ShootDrawing(4), WpdRecalibrationPresses.Of(WpdV3RecalibrationAction.ShootDrawing, result));
        Check.Equal(WpdRecalibrationPresses.Abort(4), WpdRecalibrationPresses.Of(WpdV3RecalibrationAction.Abort, result));
        Check.Equal(WpdRecalibrationPresses.Leave(4), WpdRecalibrationPresses.Of(WpdV3RecalibrationAction.Leave, result));

        // A decision of an answer that has no outcome has no id to name; no press is made of it.
        var guide = ReadCalibrationPayload(CalibrationPayload("guide", ["shootMat", "leave"], false));
        foreach (var action in new[]
        {
            WpdV3RecalibrationAction.Use, WpdV3RecalibrationAction.UseUnchecked, WpdV3RecalibrationAction.Retake, WpdV3RecalibrationAction.Quit,
        })
        {
            Check.Throws<InvalidOperationException>(() => WpdRecalibrationPresses.Of(action, guide));
        }

        Check.Throws<ArgumentOutOfRangeException>(() => WpdRecalibrationPresses.Of((WpdV3RecalibrationAction)99, guide));
        return Task.CompletedTask;
    }

    // ---- the answer to a press ----------------------------------------------------------------------

    public static Task RecalibrationAnswersAreReadAgainstThePressThatWasSentAsync()
    {
        var hello = Hello();
        var pressId = new string('d', 32);
        const string RequestId = "wd-0951";
        var words = WpdCameraAgentProtocolV3.RecalibrationActions;
        foreach (var (name, _, press) in RecalibrationPresses())
        {
            var sent = new WpdV3PressResult { Press = WpdV3Press.Recalibration, PressId = pressId, Recalibration = press };
            var request = JsonNode.Parse(WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest(RequestId, pressId, press))!["payload"]!;

            string Answer(Action<JsonObject>? edit = null) => Mutate("press-start.response.json", root =>
            {
                // The acceptance of a press repeats the request's fields.
                root["requestId"] = RequestId;
                root["payload"] = request.DeepClone();
                edit?.Invoke(root["payload"]!.AsObject());
            });

            WpdV3Reply<WpdV3PressResult> ReadAnswer(string json) =>
                WpdCameraAgentProtocolV3Codec.DeserializePressResponse(json, RequestId, sent, hello);

            var accepted = ReadAnswer(Answer());
            Check.True(accepted.Succeeded, $"{name}: the answer that repeats the press is read as an acceptance.");
            Check.Equal(press, accepted.Value!.Recalibration!);

            // An acceptance of another press is not an acceptance of this one.
            var otherAction = words[((int)press.Action + 1) % words.Count];
            Violates("InvalidPayload", () => ReadAnswer(Answer(payload => payload["action"] = otherAction)));
            Violates("InvalidPayload", () => ReadAnswer(Answer(payload => payload["pressId"] = new string('e', 32))));
            Violates("InvalidPayload", () => ReadAnswer(Answer(payload => payload["press"] = "CapturePair")));
            if (press.SeenFlowSerial is { } flow)
            {
                Violates("InvalidPayload", () => ReadAnswer(Answer(payload => payload["seenFlowSerial"] = flow + 1)));
                Violates("UnexpectedField", () => ReadAnswer(Answer(payload => payload.Remove("seenFlowSerial"))));
            }
            else
            {
                Violates("UnexpectedField", () => ReadAnswer(Answer(payload => payload["seenFlowSerial"] = 1)));
            }

            if (press.SeenOutcomeId is { } outcome)
            {
                Violates("InvalidPayload", () => ReadAnswer(Answer(payload => payload["seenOutcomeId"] = outcome + 1)));
                Violates("UnexpectedField", () => ReadAnswer(Answer(payload => payload.Remove("seenOutcomeId"))));
            }
            else
            {
                Violates("UnexpectedField", () => ReadAnswer(Answer(payload => payload["seenOutcomeId"] = 1)));
            }

            Violates("UnexpectedField", () => ReadAnswer(Answer(payload => payload.Remove("action"))));
            Violates("UnexpectedField", () => ReadAnswer(Answer(payload => payload["extra"] = 1)));
            Violates("InvalidFieldType", () => ReadAnswer(Answer(payload => payload["action"] = 1)));
        }

        // A press that cannot be read against is a fault of the caller, not of the Agent.
        var openPress = WpdRecalibrationPresses.Open();
        var accepted0 = Mutate("press-start.response.json", root =>
        {
            root["requestId"] = RequestId;
            root["payload"] = JsonNode.Parse(WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest(RequestId, pressId, openPress))!["payload"]!.DeepClone();
        });
        foreach (var faulty in new[]
        {
            new WpdV3PressResult { Press = WpdV3Press.Recalibration, PressId = pressId },
            new WpdV3PressResult { Press = WpdV3Press.Recalibration, PressId = pressId, Recalibration = openPress, SeenSerial = 0 },
            new WpdV3PressResult { Press = WpdV3Press.Recalibration, PressId = pressId, Recalibration = new WpdV3RecalibrationPress { Action = WpdV3RecalibrationAction.Use } },
            new WpdV3PressResult { Press = WpdV3Press.CameraSettings, PressId = pressId, Recalibration = openPress },
        })
        {
            Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(accepted0, RequestId, faulty, hello));
        }

        return Task.CompletedTask;
    }

    public static Task RecalibrationRefusalsAreReadWithTheCodesOfTheCapturePairAsync()
    {
        var hello = Hello();
        var pressId = new string('d', 32);
        const string RequestId = "wd-0951";
        var press = WpdRecalibrationPresses.ShootMat(4);
        var sent = new WpdV3PressResult { Press = WpdV3Press.Recalibration, PressId = pressId, Recalibration = press };
        var own = WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.Recalibration];

        foreach (var code in WpdCameraAgentProtocolV3.PressNotAllowedCodes)
        {
            var json = Mutate("refuse-capture-live-not-running.response.json", root =>
            {
                root["requestId"] = RequestId;
                Put(root, "code", code);
            });
            if (own.Contains(code))
            {
                var refusal = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(json, RequestId, sent, hello).Refusal!;
                Check.Equal("PressNotAllowed", refusal.ResultCode);
                Check.Equal(code, refusal.Code!);
                Check.True(refusal.Text is null, "The refusal of the recalibration carries no sentence of the table of hello.");
            }
            else
            {
                Violates("InvalidPayload", () => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(json, RequestId, sent, hello));
            }
        }

        // An Agent built without the recalibration does not know the press: a refusal of the earlier kind, which is read as one.
        var unknown = Mutate("refuse-unknown-press.response.json", root => root["requestId"] = RequestId);
        var reply = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(unknown, RequestId, sent, hello);
        Check.False(reply.Succeeded, "An Agent without the recalibration refuses the press.");
        Check.Equal("UnknownPress", reply.Refusal!.ResultCode);
        return Task.CompletedTask;
    }

    // ---- the answer to calibration ---------------------------------------------------------------------

    public static Task CalibrationAnswersOfEveryPhaseAreReadAsync()
    {
        var phases = new HashSet<WpdV3CalibrationPhase>();
        foreach (var (id, payload) in CalibrationPhaseCases())
        {
            var calibration = ReadCalibrationPayload(payload);
            var expectedPhase = (WpdV3CalibrationPhase)WpdCameraAgentProtocolV3.CalibrationPhases.ToList().IndexOf(payload["phase"]!.GetValue<string>());
            Check.Equal(expectedPhase, calibration.Phase);
            phases.Add(calibration.Phase);
            Check.Equal(4, calibration.FlowSerial);
            Check.Equal(payload["busy"]!.GetValue<bool>(), calibration.Busy);
            Check.SequenceEqual(
                payload["choices"]!.AsArray().Select(choice => choice!["action"]!.GetValue<string>()),
                calibration.Choices.Select(choice => WpdCameraAgentProtocolV3.RecalibrationActions[(int)choice.Action]));
            Check.Equal(2, calibration.EntryRows.Count);
            Check.Equal(payload["rows"]!.AsArray().Count, calibration.Rows.Count);
            Check.Equal(payload["outcome"] is not null, calibration.Outcome is not null);
            Check.Equal(payload["suggest"] is not null, calibration.Suggest is not null);
            Check.Equal(WpdV3InForceMark.Checked, calibration.InForce.Mark);
            Check.True(
                (calibration.Phase is WpdV3CalibrationPhase.Result or WpdV3CalibrationPhase.Committing) == (calibration.Outcome is not null),
                $"{id}: the outcome is in its two phases.");
        }

        Check.Equal(Enum.GetValues<WpdV3CalibrationPhase>().Length, phases.Count);
        return Task.CompletedTask;
    }

    public static Task CalibrationAnswerFieldsAreCarriedAsTheAgentSaidThemAsync()
    {
        var payload = CalibrationPayload("result", ["use", "retake", "quit"], false, CalibrationOutcome(), CalibrationInForce("unchecked", 12, "Not verified", 1));
        payload["entryRows"]![0]!["kind"] = "lead";
        payload["entryRows"]![0]!["text"] = "Explain the setup";
        var calibration = ReadCalibrationPayload(payload);
        Check.Equal("lead", calibration.EntryRows[0].Kind);
        Check.Equal("Explain the setup", calibration.EntryRows[0].Text);
        Check.Equal("Row A", calibration.Rows[0].Text);

        var use = calibration.Choices[0];
        Check.Equal(WpdV3RecalibrationAction.Use, use.Action);
        Check.Equal("Go on", use.Label);
        Check.True(use.Enabled && use.Reason.Length == 0 && !use.Safe, "The first choice is enabled, has no reason and is not safe.");
        Check.True(calibration.Choices[2].Safe, "Quit is the safe choice.");

        var outcome = calibration.Outcome!;
        Check.Equal(9, outcome.OutcomeId);
        Check.Equal(WpdV3OutcomeVerdict.Usable, outcome.Verdict);
        Check.Equal(WpdV3UnverifiedKind.None, outcome.UnverifiedKind);
        Check.Equal(CalibrationRun, outcome.RunId);
        Check.Equal(2, outcome.Images.Count);
        Check.Equal(WpdV3OutcomePart.Sample, outcome.Images[0].Part);
        Check.Equal(CalibrationSample, outcome.Images[0].Sha256);
        Check.Equal(2048, outcome.Images[0].Bytes);
        Check.Equal(WpdV3OutcomePart.SeamCrops, outcome.Images[1].Part);
        Check.Equal(CalibrationCrops, outcome.Images[1].Sha256);
        Check.Equal(1024, outcome.Images[1].Bytes);
        Check.Equal(120, outcome.SeamColumns!.NewPx);
        Check.Equal<int?>(118, outcome.SeamColumns.PreviousPx);

        var inForce = calibration.InForce;
        Check.Equal<int?>(12, inForce.Sequence);
        Check.Equal(WpdV3InForceMark.Unchecked, inForce.Mark);
        Check.Equal("Not verified", inForce.Chip);
        Check.Equal(1, inForce.Rows.Count);

        // A column of the calibration before may be absent.
        var first = CalibrationOutcome();
        first["seamColumns"] = new JsonObject { ["newPx"] = 0, ["previousPx"] = null };
        var firstOutcome = ReadCalibrationPayload(CalibrationPayload("result", ["use", "retake", "quit"], false, first)).Outcome!;
        Check.Equal(0, firstOutcome.SeamColumns!.NewPx);
        Check.Equal<int?>(null, firstOutcome.SeamColumns.PreviousPx);

        // A choice that cannot be pressed carries its reason; the four that can be refused are the only ones.
        var idle = CalibrationPayload("idle", [], false);
        idle["choices"] = new JsonArray(CalibrationChoice("open", enabled: false, reason: "Not now"));
        var disabled = ReadCalibrationPayload(idle).Choices.Single();
        Check.True(!disabled.Enabled && disabled.Reason == "Not now", "A choice that is not enabled says why.");

        // The mark in force: each of the five.
        foreach (var (mark, sequence, chip, rows) in new (string Mark, int? Sequence, string Chip, int Rows)[]
        {
            ("checked", 1, string.Empty, 0),
            ("unchecked", 2, "Not verified", 1),
            ("lineNotMet", 999_999, "Line not met", 1),
            ("unknown", 3, "Not known", 1),
            ("notCalibrated", null, string.Empty, 0),
        })
        {
            var read = ReadCalibrationPayload(CalibrationPayload("guide", ["shootMat", "leave"], false, null, CalibrationInForce(mark, sequence, chip, rows))).InForce;
            Check.Equal((WpdV3InForceMark)WpdCameraAgentProtocolV3.InForceMarks.ToList().IndexOf(mark), read.Mark);
            Check.Equal(sequence, read.Sequence);
            Check.Equal(chip, read.Chip);
            Check.Equal(rows, read.Rows.Count);
        }

        // The longest lists of rows.
        var longest = CalibrationPayload("guide", ["shootMat", "leave"], false);
        longest["entryRows"] = CalibrationRows(16);
        longest["rows"] = CalibrationRows(16);
        var read16 = ReadCalibrationPayload(longest);
        Check.Equal(16, read16.EntryRows.Count);
        Check.Equal(16, read16.Rows.Count);
        var idle16 = CalibrationPayload("idle", ["open"], false, suggest: new JsonObject { ["rows"] = CalibrationRows(16) });
        idle16["rows"] = CalibrationRows(16);
        Check.Equal(16, ReadCalibrationPayload(idle16).Suggest!.Rows.Count);
        return Task.CompletedTask;
    }

    // ---- what a screen may ask ------------------------------------------------------------------------

    public static Task CalibrationControlsAreOpenOnlyForAStageThreeAgentAndAnOfferedChoiceAsync()
    {
        var pressable = 0;
        foreach (var (id, payload) in CalibrationPhaseCases())
        {
            var calibration = ReadCalibrationPayload(payload);
            foreach (var action in Enum.GetValues<WpdV3RecalibrationAction>())
            {
                var offered = calibration.Choices.Any(choice => choice.Action == action && choice.Enabled);
                Check.Equal(offered, WpdCalibrationControls.CanPress(WpdCameraAgentProtocolV3.Stage, calibration, action, true));
                Check.False(WpdCalibrationControls.CanPress(WpdCameraAgentProtocolV3.Stage, calibration, action, false), $"{id}: the screen that does not allow it cannot press {action}.");
                Check.False(WpdCalibrationControls.CanPress(WpdCameraAgentProtocolV3.Stage, null, action, true), "No answer means no permission.");
                foreach (int? stage in new int?[] { null, 0, 1, 2, 4 })
                {
                    Check.False(WpdCalibrationControls.CanPress(stage, calibration, action, true), $"{id}: only an accepted stage 3 hello allows {action}.");
                }

                Check.Equal<WpdV3CalibrationChoice?>(
                    calibration.Choices.FirstOrDefault(choice => choice.Action == action),
                    WpdCalibrationControls.ChoiceOf(calibration, action));
                Check.Equal<WpdV3CalibrationChoice?>(null, WpdCalibrationControls.ChoiceOf(null, action));
                pressable += offered ? 1 : 0;
            }

            Check.Equal<string?>(null, WpdCalibrationControls.ChipText(calibration));
        }

        Check.True(pressable >= 9, "The phases offer choices that can be pressed.");

        // A choice that the Agent offers and does not enable is there, with its reason, and cannot be pressed.
        var idle = CalibrationPayload("idle", [], false);
        idle["choices"] = new JsonArray(CalibrationChoice("open", enabled: false, reason: "Not now"));
        var refused = ReadCalibrationPayload(idle);
        Check.False(WpdCalibrationControls.CanPress(WpdCameraAgentProtocolV3.Stage, refused, WpdV3RecalibrationAction.Open, true), "A choice that is not enabled is not pressed.");
        Check.Equal("Not now", WpdCalibrationControls.ChoiceOf(refused, WpdV3RecalibrationAction.Open)!.Reason);

        // The title-bar mark is the Agent's own words, when it gave some.
        var marked = ReadCalibrationPayload(CalibrationPayload("idle", ["open"], false, null, CalibrationInForce("unchecked", 2, "Not verified", 1)));
        Check.Equal<string?>("Not verified", WpdCalibrationControls.ChipText(marked));
        Check.Equal<string?>(null, WpdCalibrationControls.ChipText(null));
        return Task.CompletedTask;
    }

    // The sources of the recalibration hold no sentence of the refusal table and no Japanese character: the sentences are the Agent's.
    public static Task TheRecalibrationSourcesHoldNoSentenceAsync()
    {
        var hello = Hello();
        foreach (var fileName in new[]
        {
            "WpdCameraAgentCalibrationV3.cs", "WpdCameraAgentProtocolV3Calibration.cs", "WpdCalibrationControls.cs",
            "WpdCalibrationImageFiles.cs",
        })
        {
            AssertSourceHoldsNoSentence(fileName, hello);
        }

        return Task.CompletedTask;
    }

    public static Task AnAgentWithoutTheRecalibrationRefusesTheReadAsUnknownAsync()
    {
        var json = Mutate("seam-view-unsupported.response.json", root => root["requestId"] = CalibrationRequestId);
        var reply = ReadCalibrationAnswer(json);
        Check.False(reply.Succeeded, "An Agent without the recalibration refuses the read.");
        Check.Equal("UnsupportedOperation", reply.Refusal!.ResultCode);

        // The envelope is checked as it is for every operation.
        Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeCalibrationResponse(
            CalibrationAnswer(CalibrationPayload("idle", ["open"], false)), "wd-0951"));
        Check.Throws<HardwareProtocolViolationException>(() => ReadCalibrationAnswer(Mutate("hello.response.json", root =>
        {
            root["requestId"] = CalibrationRequestId;
            root["resultCode"] = "SeamView";
            root["payload"] = CalibrationPayload("idle", ["open"], false);
        })));
        Check.Throws<HardwareProtocolViolationException>(() => ReadCalibrationAnswer(string.Empty));
        return Task.CompletedTask;
    }

    public static Task BrokenCalibrationAnswersAreViolationsAsync()
    {
        void Broken(string name, JsonObject start, Action<JsonObject> edit)
        {
            var payload = (JsonObject)start.DeepClone();
            edit(payload);
            try
            {
                ReadCalibrationAnswer(CalibrationAnswer(payload));
            }
            catch (HardwareProtocolViolationException)
            {
                return;
            }

            throw new InvalidOperationException($"{name}: an answer that breaks the agreement was read.");
        }

        var idle = CalibrationPayload("idle", ["open"], false);
        var guide = CalibrationPayload("guide", ["shootMat", "leave"], false);
        var computing = CalibrationPayload("computing", ["abort"], true);
        var result = CalibrationPayload("result", ["use", "retake", "quit"], false, CalibrationOutcome());
        var unchecked1 = CalibrationPayload("result", ["useUnchecked", "retake", "quit"], false, CalibrationOutcome("usableUnverified", "unchecked"));
        var unusable = CalibrationPayload("result", ["retake", "quit"], false, CalibrationOutcome("unusable", "none", sample: false));
        var committing = CalibrationPayload("committing", [], true, CalibrationOutcome());

        // The fields of the answer.
        Broken("an extra field", guide, payload => payload["extra"] = 1);
        foreach (var key in new[] { "phase", "flowSerial", "entryRows", "rows", "busy", "choices", "outcome", "inForce", "suggest" })
        {
            Broken($"no {key}", result, payload => payload.Remove(key));
        }

        // The phase and the serial of the flow.
        Broken("a phase in another case", guide, payload => payload["phase"] = "Guide");
        Broken("a phase that is not in the table", guide, payload => payload["phase"] = "lobby");
        Broken("a phase as a number", guide, payload => payload["phase"] = 1);
        Broken("no phase value", guide, payload => payload["phase"] = null);
        Broken("a serial of 0", guide, payload => payload["flowSerial"] = 0);
        Broken("a negative serial", guide, payload => payload["flowSerial"] = -1);
        Broken("a serial past the limit", guide, payload => payload["flowSerial"] = 2_147_483_648L);
        Broken("a serial as text", guide, payload => payload["flowSerial"] = "4");
        Broken("a fraction serial", guide, payload => payload["flowSerial"] = 4.5);

        // The rows.
        Broken("no entry rows", guide, payload => payload["entryRows"] = new JsonArray());
        Broken("17 entry rows", guide, payload => payload["entryRows"] = CalibrationRows(17));
        Broken("entry rows that are not a list", guide, payload => payload["entryRows"] = "rows");
        Broken("no rows in guide", guide, payload => payload["rows"] = new JsonArray());
        Broken("17 rows in idle", idle, payload => payload["rows"] = CalibrationRows(17));
        Broken("a row with an extra field", guide, payload => payload["rows"]![0]!["extra"] = 1);
        Broken("a row without a text", guide, payload => payload["rows"]![0]!.AsObject().Remove("text"));
        Broken("a row with an empty text", guide, payload => payload["rows"]![0]!["text"] = string.Empty);
        Broken("a row kind with a digit", guide, payload => payload["rows"]![0]!["kind"] = "info1");
        Broken("a row kind that is empty", guide, payload => payload["rows"]![0]!["kind"] = string.Empty);
        Broken("a row that names a camera alias", guide, payload => payload["rows"]![0]!["text"] = "CAM-A is ready");
        Broken("a row with a path", guide, payload => payload["rows"]![0]!["text"] = "Saved to C:\\folder");
        Broken("a row with a control character", guide, payload => payload["rows"]![0]!["text"] = "Row\u0001A");
        Broken("a row with a run ID", guide, payload => payload["rows"]![0]!["text"] = "See run-1-2");
        Broken("a row with the word for a serial number", guide, payload => payload["rows"]![0]!["text"] = "The serial is shown");

        // The busy band shows in the phases that work and in no other.
        Broken("busy in guide", guide, payload => payload["busy"] = true);
        Broken("not busy in computing", computing, payload => payload["busy"] = false);
        Broken("not busy in committing", committing, payload => payload["busy"] = false);
        Broken("busy in result", result, payload => payload["busy"] = true);
        Broken("busy as text", guide, payload => payload["busy"] = "false");

        // The choices of each phase, in their order.
        Broken("the choices of guide reversed", guide, payload => payload["choices"] = new JsonArray(CalibrationChoice("leave"), CalibrationChoice("shootMat")));
        Broken("one choice missing in guide", guide, payload => payload["choices"] = new JsonArray(CalibrationChoice("shootMat")));
        Broken("a choice too many in guide", guide, payload => payload["choices"]!.AsArray().Add(CalibrationChoice("abort")));
        Broken("the choice of another phase in guide", guide, payload => payload["choices"] = new JsonArray(CalibrationChoice("shootDrawing"), CalibrationChoice("leave")));
        Broken("no choice in idle", idle, payload => payload["choices"] = new JsonArray());
        Broken("a choice in capturingMat", CalibrationPayload("capturingMat", [], true), payload => payload["choices"] = new JsonArray(CalibrationChoice("abort")));
        Broken("a choice in committing", committing, payload => payload["choices"] = new JsonArray(CalibrationChoice("quit")));
        Broken("5 choices", result, payload =>
        {
            payload["choices"]!.AsArray().Add(CalibrationChoice("leave"));
            payload["choices"]!.AsArray().Add(CalibrationChoice("open"));
        });
        Broken("choices that are not a list", guide, payload => payload["choices"] = "none");
        Broken("choices of a usable verdict on an unchecked one", unchecked1, payload =>
            payload["choices"] = new JsonArray(CalibrationChoice("use"), CalibrationChoice("retake"), CalibrationChoice("quit")));
        Broken("choices of an unchecked verdict on a usable one", result, payload =>
            payload["choices"] = new JsonArray(CalibrationChoice("useUnchecked"), CalibrationChoice("retake"), CalibrationChoice("quit")));
        Broken("use on an unusable verdict", unusable, payload =>
            payload["choices"] = new JsonArray(CalibrationChoice("use"), CalibrationChoice("retake"), CalibrationChoice("quit")));
        Broken("the order of a usable verdict changed", result, payload =>
            payload["choices"] = new JsonArray(CalibrationChoice("quit"), CalibrationChoice("retake"), CalibrationChoice("use")));

        // The fields of a choice.
        Broken("a choice with an extra field", guide, payload => payload["choices"]![0]!["extra"] = 1);
        Broken("a choice without a label", guide, payload => payload["choices"]![0]!.AsObject().Remove("label"));
        Broken("a choice with an empty label", guide, payload => payload["choices"]![0]!["label"] = string.Empty);
        Broken("a choice with a label that is not text", guide, payload => payload["choices"]![0]!["label"] = 1);
        Broken("a choice that is not enabled and gives no reason", guide, payload => payload["choices"]![0]!["enabled"] = false);
        Broken("a choice that is enabled and gives a reason", guide, payload => payload["choices"]![0]!["reason"] = "Not now");
        Broken("a choice with an action that is not in the table", guide, payload => payload["choices"]![0]!["action"] = "stop");
        Broken("a decision that is not enabled", result, payload =>
        {
            payload["choices"]![0]!["enabled"] = false;
            payload["choices"]![0]!["reason"] = "Not now";
        });
        Broken("leave that is not enabled", guide, payload =>
        {
            payload["choices"]![1]!["enabled"] = false;
            payload["choices"]![1]!["reason"] = "Not now";
        });
        Broken("a safe choice that is not quit", guide, payload => payload["choices"]![0]!["safe"] = true);

        // The outcome is there in result and committing, and in no other phase.
        Broken("an outcome in guide", guide, payload => payload["outcome"] = CalibrationOutcome());
        Broken("an outcome in idle", idle, payload => payload["outcome"] = CalibrationOutcome());
        Broken("no outcome in result", result, payload => payload["outcome"] = null);
        Broken("no outcome in committing", committing, payload => payload["outcome"] = null);
        Broken("an outcome that is not an object", result, payload => payload["outcome"] = "done");

        // The fields of the outcome.
        Broken("an outcome with an extra field", result, payload => payload["outcome"]!["extra"] = 1);
        foreach (var key in new[] { "outcomeId", "verdict", "unverifiedKind", "runId", "images", "seamColumns" })
        {
            Broken($"an outcome without {key}", result, payload => payload["outcome"]!.AsObject().Remove(key));
        }

        Broken("an outcome id of 0", result, payload => payload["outcome"]!["outcomeId"] = 0);
        Broken("a negative outcome id", result, payload => payload["outcome"]!["outcomeId"] = -1);
        Broken("an outcome id as text", result, payload => payload["outcome"]!["outcomeId"] = "9");
        Broken("a verdict that is not in the table", result, payload => payload["outcome"]!["verdict"] = "good");
        Broken("a kind that is not in the table", unchecked1, payload => payload["outcome"]!["unverifiedKind"] = "other");
        Broken("a kind on a usable verdict", result, payload => payload["outcome"]!["unverifiedKind"] = "unchecked");
        Broken("no kind on an unverified verdict", unchecked1, payload => payload["outcome"]!["unverifiedKind"] = "none");
        Broken("a kind on an unusable verdict", unusable, payload => payload["outcome"]!["unverifiedKind"] = "lineNotMet");
        Broken("a run ID without its second part", result, payload => payload["outcome"]!["runId"] = "run-1");
        Broken("a run ID in capitals", result, payload => payload["outcome"]!["runId"] = "RUN-1-2");
        Broken("an empty run ID", result, payload => payload["outcome"]!["runId"] = string.Empty);
        Broken("a run ID with a path", result, payload => payload["outcome"]!["runId"] = "../run-1-2");

        // The pictures of the outcome.
        Broken("a third picture", result, payload => payload["outcome"]!["images"]!.AsArray().Add(
            new JsonObject { ["part"] = "sample", ["sha256"] = CalibrationSample, ["bytes"] = 1 }));
        Broken("the sample twice", result, payload => payload["outcome"]!["images"]![1]!["part"] = "sample");
        Broken("a part that is not in the table", result, payload => payload["outcome"]!["images"]![0]!["part"] = "thumbnail");
        Broken("a digest of 63 characters", result, payload => payload["outcome"]!["images"]![0]!["sha256"] = new string('a', 63));
        Broken("a digest of 65 characters", result, payload => payload["outcome"]!["images"]![0]!["sha256"] = new string('a', 65));
        Broken("a digest that is not hexadecimal", result, payload => payload["outcome"]!["images"]![0]!["sha256"] = new string('g', 64));
        Broken("a size of 0", result, payload => payload["outcome"]!["images"]![0]!["bytes"] = 0);
        Broken("a negative size", result, payload => payload["outcome"]!["images"]![1]!["bytes"] = -1);
        Broken("a size as text", result, payload => payload["outcome"]!["images"]![0]!["bytes"] = "2048");
        Broken("a picture with an extra field", result, payload => payload["outcome"]!["images"]![0]!["extra"] = 1);
        Broken("a picture list that is not a list", result, payload => payload["outcome"]!["images"] = "none");
        Broken("a usable verdict without the sample", result, payload =>
        {
            payload["outcome"]!["images"]!.AsArray().RemoveAt(0);
            payload["outcome"]!["seamColumns"] = null;
        });
        Broken("a sample without the seam columns", result, payload => payload["outcome"]!["seamColumns"] = null);
        Broken("seam columns without the sample", unusable, payload => payload["outcome"]!["seamColumns"] = new JsonObject { ["newPx"] = 1, ["previousPx"] = null });
        Broken("a negative column", result, payload => payload["outcome"]!["seamColumns"]!["newPx"] = -1);
        Broken("a negative column before", result, payload => payload["outcome"]!["seamColumns"]!["previousPx"] = -1);
        Broken("a column as text", result, payload => payload["outcome"]!["seamColumns"]!["newPx"] = "1");
        Broken("seam columns with an extra field", result, payload => payload["outcome"]!["seamColumns"]!["extra"] = 1);
        Broken("seam columns without the column before", result, payload => payload["outcome"]!["seamColumns"]!.AsObject().Remove("previousPx"));

        // The condition in force.
        Broken("an in-force mark with an extra field", guide, payload => payload["inForce"]!["extra"] = 1);
        Broken("a sequence of 0", guide, payload => payload["inForce"]!["sequence"] = 0);
        Broken("a sequence past the limit", guide, payload => payload["inForce"]!["sequence"] = 1_000_000);
        Broken("a sequence as text", guide, payload => payload["inForce"]!["sequence"] = "3");
        Broken("a mark that is not in the table", guide, payload => payload["inForce"]!["mark"] = "good");
        Broken("a chip on a checked mark", guide, payload => payload["inForce"]!["chip"] = "Not verified");
        Broken("a row on a checked mark", guide, payload => payload["inForce"]!["rows"] = CalibrationRows(1));
        Broken("no chip on an unchecked mark", guide, payload => payload["inForce"] = CalibrationInForce("unchecked", 1, string.Empty, 1));
        Broken("no row on an unchecked mark", guide, payload => payload["inForce"] = CalibrationInForce("unchecked", 1, "Not verified", 0));
        Broken("two rows on an unchecked mark", guide, payload => payload["inForce"] = CalibrationInForce("lineNotMet", 1, "Line not met", 2));
        Broken("no chip on an unknown mark", guide, payload => payload["inForce"] = CalibrationInForce("unknown", 1, string.Empty, 1));
        Broken("a chip on a calibration that is not made", guide, payload => payload["inForce"] = CalibrationInForce("notCalibrated", null, "Not verified", 1));
        Broken("no sequence on a checked mark", guide, payload => payload["inForce"]!["sequence"] = null);
        Broken("no sequence on an unchecked mark", guide, payload => payload["inForce"] = CalibrationInForce("unchecked", null, "Not verified", 1));
        Broken("a chip that names a camera alias", guide, payload => payload["inForce"] = CalibrationInForce("unchecked", 1, "CAM-A not verified", 1));
        Broken("17 rows in force", guide, payload => payload["inForce"] = CalibrationInForce("unchecked", 1, "Not verified", 17));

        // The suggestion is for idle, and has 1 to 16 rows.
        var suggest = new JsonObject { ["rows"] = CalibrationRows(1) };
        Broken("a suggestion in guide", guide, payload => payload["suggest"] = suggest.DeepClone());
        Broken("a suggestion in result", result, payload => payload["suggest"] = suggest.DeepClone());
        Broken("a suggestion without rows", idle, payload => payload["suggest"] = new JsonObject { ["rows"] = new JsonArray() });
        Broken("a suggestion of 17 rows", idle, payload => payload["suggest"] = new JsonObject { ["rows"] = CalibrationRows(17) });
        Broken("a suggestion with an extra field", idle, payload => payload["suggest"] = new JsonObject { ["rows"] = CalibrationRows(1), ["extra"] = 1 });
        Broken("a suggestion that is not an object", idle, payload => payload["suggest"] = "now");

        // What is right is read, so that the breaks above are the only reason for the refusals.
        foreach (var (id, payload) in CalibrationPhaseCases())
        {
            Check.True(ReadCalibrationAnswer(CalibrationAnswer(payload)).Succeeded, $"{id}: the answer that is right is read.");
        }

        return Task.CompletedTask;
    }
}
