using System.Text.Json;
using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The tests of the hand adjustment of the result screen of <c>a0.camera-agent.wpd-dual.v3</c> (#445): the operation <c>resultAdjust</c>,
/// the press <c>AdjustResult</c> with its four actions, and the field <c>revision</c> of the result of a composite made again from the
/// saved photos. The answers of the first tests are built in code; the last tests read the section <c>resultAdjust</c> of the index, as
/// the C++ codec's tests do. The sentences are placeholders: the Agent makes the real ones.
/// </summary>
static partial class WpdCameraAgentProtocolV3Tests
{
    private const string ResultAdjustRequestId = "wd-8501";
    private const string ResultAdjustRunId = "run-111-1";

    // The Agent's second sentence of an offered answer (#456), held here only to pin its place in the samples. The screen holds no sentence.
    private const string OnlyThisSheetSentence = "この手直しは、この 1 枚だけに使います。次の撮影には使いません";

    // The same sentence of an Agent that can keep the position as the calibration (#471).
    private const string OnlyThisSheetKeepOfferedSentence =
        "この手直しは、この 1 枚だけに使います。次の撮影とライブの映像にも使う時は、［この位置を校正に入れる］を押してください";
    private static readonly string ResultAdjustKeepPressId = string.Concat(Enumerable.Repeat("a4", 16));
    private static readonly string ResultAdjustStepPressId = string.Concat(Enumerable.Repeat("a5", 16));
    private static readonly string ResultAdjustResetPressId = string.Concat(Enumerable.Repeat("a6", 16));
    private static readonly string ResultAdjustRemakePressId = string.Concat(Enumerable.Repeat("a7", 16));

    // ---- the answers and the presses, built in code ---------------------------------------------------

    private static JsonObject ResultAdjustButtons(bool step, bool reset, bool remake, bool keep = false) => new()
    {
        ["step"] = step,
        ["reset"] = reset,
        ["remake"] = remake,
        ["keep"] = keep,
    };

    internal static JsonObject ResultAdjustPayload() => new()
    {
        ["runId"] = ResultAdjustRunId,
        ["revision"] = 1,
        ["available"] = true,
        ["status"] = "idle",
        ["adjustSerial"] = 3,
        ["entered"] = "Placeholder sentence for the amount entered",
        ["rows"] = new JsonArray(JsonValue.Create("Placeholder sentence of a row")),
        ["allowed"] = ResultAdjustButtons(true, true, true),
    };

    private static JsonObject ResultAdjustPayloadWithoutResult() => new()
    {
        ["runId"] = null,
        ["revision"] = null,
        ["available"] = false,
        ["status"] = "idle",
        ["adjustSerial"] = 0,
        ["entered"] = string.Empty,
        ["rows"] = new JsonArray(),
        ["allowed"] = ResultAdjustButtons(false, false, false),
    };

    internal static string ResultAdjustAnswer(JsonObject payload, string requestId = ResultAdjustRequestId) =>
        Mutate("hello.response.json", root =>
        {
            root["requestId"] = requestId;
            root["resultCode"] = "ResultAdjust";
            root["payload"] = payload.DeepClone();
        });

    private static WpdV3AdjustResultPress ResultAdjustStepPress() => new()
    {
        Action = WpdV3ResultAdjustAction.Step,
        RunId = ResultAdjustRunId,
        SeenAdjustSerial = 3,
        Direction = WpdV3StepDirection.Right,
        Size = WpdV3StepSize.Fine,
    };

    private static WpdV3AdjustResultPress ResultAdjustResetPress() => new()
    {
        Action = WpdV3ResultAdjustAction.Reset,
        RunId = ResultAdjustRunId,
        SeenAdjustSerial = 3,
    };

    private static WpdV3AdjustResultPress ResultAdjustRemakePress() => new()
    {
        Action = WpdV3ResultAdjustAction.Remake,
        RunId = ResultAdjustRunId,
        SeenAdjustSerial = 3,
    };

    private static WpdV3AdjustResultPress ResultAdjustKeepPress() => new()
    {
        Action = WpdV3ResultAdjustAction.Keep,
        RunId = ResultAdjustRunId,
        SeenAdjustSerial = 3,
    };

    private static WpdV3Reply<WpdV3ResultAdjust> ReadResultAdjustAnswer(string json) =>
        WpdCameraAgentProtocolV3Codec.DeserializeResultAdjustResponse(json, ResultAdjustRequestId);

    // ---- the names and the tables ---------------------------------------------------------------------

    public static Task ResultAdjustNamesAndTablesAreTheNamesOfTheAgreementAsync()
    {
        Check.Equal("resultAdjust", WpdCameraAgentProtocolV3.Operations.ResultAdjust);
        Check.Equal("ResultAdjust", WpdCameraAgentProtocolV3.ResultCodes.ResultAdjust);
        Check.Equal("AdjustResult", WpdCameraAgentProtocolV3.PressNames.AdjustResult);
        Check.Equal(999, WpdCameraAgentProtocolV3.MaximumResultRevision);
        Check.Equal(ResultAdjustRequestId, RequestIdOf("result-adjust.request.json"));

        // The press is outside the fixed table of eleven presses, follows MoveAfAreaJoined in the press type, and is refused with three
        // of the codes of the fixed table; the seventeen codes of the table stay as they were.
        Check.Equal(11, WpdCameraAgentProtocolV3.PressNames.Required.Count);
        Check.Equal(17, WpdCameraAgentProtocolV3.PressNotAllowedCodes.Count);
        Check.False(WpdCameraAgentProtocolV3.PressNames.Required.Contains("AdjustResult"), "AdjustResult is outside the fixed press table.");
        Check.Equal(WpdV3Press.MoveAfAreaJoined + 1, WpdV3Press.AdjustResult);
        var ownCodes = WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.AdjustResult];
        Check.SequenceEqual(new[] { "captureRunning", "seenSerialChanged", "compositeNotReady" }, ownCodes);
        foreach (var code in ownCodes)
        {
            Check.True(WpdCameraAgentProtocolV3.PressNotAllowedCodes.Contains(code), $"The code {code} is one of the fixed table.");
        }

        // Hello does not name the part, and the samples of the part are not among the counted cases.
        var hello = Read("hello.response.json");
        Check.False(
            hello.Contains("resultAdjust", StringComparison.OrdinalIgnoreCase) || hello.Contains("AdjustResult", StringComparison.Ordinal),
            "hello does not name the hand adjustment of the result.");
        Check.False(
            LoadCases().Any(sample => sample.Id.StartsWith("result-adjust", StringComparison.Ordinal) || sample.Id == "state-capture-composite-revision"),
            "The hand adjustment samples are not among the counted cases.");
        return Task.CompletedTask;
    }

    public static Task ResultAdjustRequestHasAnEmptyPayloadAsync()
    {
        var request = WpdCameraAgentProtocolV3Codec.CreateResultAdjustRequest(ResultAdjustRequestId);
        Check.Equal("resultAdjust", JsonNode.Parse(request)!["operation"]!.GetValue<string>());
        Check.Equal(0, JsonNode.Parse(request)!["payload"]!.AsObject().Count);
        Check.Equal(Compact(Read("result-adjust.request.json")), request);
        return Task.CompletedTask;
    }

    // ---- the press ------------------------------------------------------------------------------------

    public static Task AdjustResultPressRequestsAreWrittenFieldForFieldAsync()
    {
        string PressIdOf(string file) => Node(file)["payload"]!["pressId"]!.GetValue<string>();

        // A step carries its direction and its size; a reset, a remake and a keep carry neither.
        var step = WpdCameraAgentProtocolV3Codec.CreateAdjustResultPressRequest("wd-8511", ResultAdjustStepPressId, ResultAdjustStepPress());
        Check.Equal(Compact(Read("result-adjust-press-step.request.json")), step);
        Check.SequenceEqual(
            new[] { "press", "pressId", "action", "runId", "seenAdjustSerial", "direction", "size" },
            JsonNode.Parse(step)!["payload"]!.AsObject().Select(pair => pair.Key));

        // Every size of the table is written by its own name.
        Check.SequenceEqual(new[] { "fine", "coarse", "pixel" }, WpdCameraAgentProtocolV3.StepSizeNames);
        foreach (var size in Enum.GetValues<WpdV3StepSize>())
        {
            var sized = WpdCameraAgentProtocolV3Codec.CreateAdjustResultPressRequest("wd-8511", ResultAdjustStepPressId, ResultAdjustStepPress() with { Size = size });
            Check.Equal(WpdCameraAgentProtocolV3.StepSizeNames[(int)size], JsonNode.Parse(sized)!["payload"]!["size"]!.GetValue<string>());
        }

        var reset = WpdCameraAgentProtocolV3Codec.CreateAdjustResultPressRequest("wd-8512", ResultAdjustResetPressId, ResultAdjustResetPress());
        Check.Equal(Compact(Read("result-adjust-press-reset.request.json")), reset);
        Check.SequenceEqual(
            new[] { "press", "pressId", "action", "runId", "seenAdjustSerial" },
            JsonNode.Parse(reset)!["payload"]!.AsObject().Select(pair => pair.Key));

        var remake = WpdCameraAgentProtocolV3Codec.CreateAdjustResultPressRequest("wd-8513", ResultAdjustRemakePressId, ResultAdjustRemakePress());
        Check.Equal(Compact(Read("result-adjust-press-remake.request.json")), remake);
        Check.Equal(PressIdOf("result-adjust-press-remake.request.json"), ResultAdjustRemakePressId);

        var keep = WpdCameraAgentProtocolV3Codec.CreateAdjustResultPressRequest("wd-8515", ResultAdjustKeepPressId, ResultAdjustKeepPress());
        Check.Equal(Compact(Read("result-adjust-press-keep.request.json")), keep);
        Check.SequenceEqual(
            new[] { "press", "pressId", "action", "runId", "seenAdjustSerial" },
            JsonNode.Parse(keep)!["payload"]!.AsObject().Select(pair => pair.Key));

        // The corner: the largest serial, a rotation and a coarse step.
        var corner = new WpdV3AdjustResultPress
        {
            Action = WpdV3ResultAdjustAction.Step,
            RunId = "run-9999999999999-4294967295",
            SeenAdjustSerial = int.MaxValue,
            Direction = WpdV3StepDirection.RotateCcw,
            Size = WpdV3StepSize.Coarse,
        };
        var cornerRequest = WpdCameraAgentProtocolV3Codec.CreateAdjustResultPressRequest("wd-8514", string.Concat(Enumerable.Repeat("a8", 16)), corner);
        Check.Equal(Compact(Read("result-adjust-press-step-corner.request.json")), cornerRequest);
        _ = WpdCameraAgentProtocolV3Codec.CreateAdjustResultPressRequest(
            "wd-8515", ResultAdjustResetPressId, ResultAdjustResetPress() with { SeenAdjustSerial = 0 });

        // A value that the Agent would refuse is refused before anything is written, with the code the Agent answers.
        var press = ResultAdjustStepPress();
        void Refused(string code, WpdV3AdjustResultPress broken) =>
            Violates(code, () => WpdCameraAgentProtocolV3Codec.CreateAdjustResultPressRequest("wd-8503", ResultAdjustStepPressId, broken));
        Refused("UnknownPress", press with { Action = (WpdV3ResultAdjustAction)9 });
        Refused("InvalidFieldType", press with { RunId = "latest" });
        Refused("InvalidFieldType", press with { RunId = string.Empty });
        Refused("InvalidFieldType", press with { SeenAdjustSerial = -1 });
        Refused("UnexpectedField", press with { Direction = null });
        Refused("UnexpectedField", press with { Size = null });
        Refused("UnexpectedField", ResultAdjustResetPress() with { Direction = WpdV3StepDirection.Left });
        Refused("UnexpectedField", ResultAdjustResetPress() with { Size = WpdV3StepSize.Fine });
        Refused("UnexpectedField", ResultAdjustRemakePress() with { Direction = WpdV3StepDirection.Left });
        Refused("UnexpectedField", ResultAdjustRemakePress() with { Size = WpdV3StepSize.Fine });
        Refused("UnexpectedField", ResultAdjustKeepPress() with { Direction = WpdV3StepDirection.Left });
        Refused("UnexpectedField", ResultAdjustKeepPress() with { Size = WpdV3StepSize.Fine });
        Refused("UnknownDirection", press with { Direction = (WpdV3StepDirection)99 });
        Refused("UnknownStepSize", press with { Size = (WpdV3StepSize)99 });
        Violates("InvalidPressId", () => WpdCameraAgentProtocolV3Codec.CreateAdjustResultPressRequest("wd-8503", "short", press));
        Check.Throws<ArgumentNullException>(() => WpdCameraAgentProtocolV3Codec.CreateAdjustResultPressRequest("wd-8503", ResultAdjustStepPressId, null!));
        Check.Throws<ArgumentNullException>(() => WpdCameraAgentProtocolV3Codec.ValidateAdjustResultPress(null!));
        WpdCameraAgentProtocolV3Codec.ValidateAdjustResultPress(press);
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.ValidateAdjustResultPress(press with { SeenAdjustSerial = -1 }));
        return Task.CompletedTask;
    }

    // The acceptance repeats the press: a field that differs, is missing or is added is not an acceptance of this press.
    public static Task AdjustResultAnswersAreReadAgainstThePressThatWasSentAsync()
    {
        var hello = Hello();
        const string RequestId = "wd-8511";

        string Answer(WpdV3AdjustResultPress press, string pressId, Action<JsonObject>? edit = null) => Mutate("press-start.response.json", root =>
        {
            root["requestId"] = RequestId;
            root["payload"] = JsonNode.Parse(WpdCameraAgentProtocolV3Codec.CreateAdjustResultPressRequest(RequestId, pressId, press))!["payload"]!.DeepClone();
            edit?.Invoke(root["payload"]!.AsObject());
        });

        var step = ResultAdjustStepPress();
        var stepSent = new WpdV3PressResult { Press = WpdV3Press.AdjustResult, PressId = ResultAdjustStepPressId, AdjustResult = step };
        var accepted = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Answer(step, ResultAdjustStepPressId), RequestId, stepSent, hello);
        Check.True(
            accepted.Succeeded && accepted.Value!.AdjustResult == step && accepted.Value.Press == WpdV3Press.AdjustResult &&
            accepted.Value.AfAreaJoined is null,
            "The acceptance of the step is read.");

        void BrokenStep(Action<JsonObject> edit) =>
            Check.Throws<HardwareProtocolViolationException>(() =>
                WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Answer(step, ResultAdjustStepPressId, edit), RequestId, stepSent, hello));
        BrokenStep(payload => payload["action"] = "reset");
        BrokenStep(payload => payload["action"] = "remake");
        BrokenStep(payload => payload["runId"] = "run-111-2");
        BrokenStep(payload => payload["seenAdjustSerial"] = 4);
        BrokenStep(payload => payload["direction"] = "left");
        BrokenStep(payload => payload["size"] = "coarse");
        BrokenStep(payload => payload["cameraAlias"] = "CAM-A");
        BrokenStep(payload => payload.Remove("size"));
        BrokenStep(payload => payload.Remove("direction"));
        BrokenStep(payload => payload.Remove("action"));
        BrokenStep(payload => payload["press"] = "MoveAfAreaJoined");
        BrokenStep(payload => payload["pressId"] = ResultAdjustResetPressId);
        BrokenStep(payload => payload["seenAdjustSerial"] = "3");
        BrokenStep(payload => payload["seenAdjustSerial"] = 3.5);
        BrokenStep(payload => payload["direction"] = 1);

        // A reset, a remake and a keep are accepted with their five fields, and a field of a step is one too many.
        foreach (var (press, pressId) in new[]
        {
            (ResultAdjustResetPress(), ResultAdjustResetPressId),
            (ResultAdjustRemakePress(), ResultAdjustRemakePressId),
            (ResultAdjustKeepPress(), ResultAdjustKeepPressId),
        })
        {
            var sent = new WpdV3PressResult { Press = WpdV3Press.AdjustResult, PressId = pressId, AdjustResult = press };
            var read = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Answer(press, pressId), RequestId, sent, hello);
            Check.True(read.Succeeded && read.Value!.AdjustResult == press, $"The acceptance of the {press.Action} is read.");
            Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
                Answer(press, pressId, payload => payload["direction"] = "right"), RequestId, sent, hello));
            Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
                Answer(press, pressId, payload => payload["size"] = "fine"), RequestId, sent, hello));
            Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
                Answer(press, pressId, payload => payload["action"] = press.Action == WpdV3ResultAdjustAction.Reset ? "remake" : "reset"), RequestId, sent, hello));
        }

        // A refusal with a code of the press is read with the sentence of the table of hello; a code of another press is a violation; the
        // press names no camera, so a refusal for a camera is not its own.
        string Refusal(string code) => Mutate("refuse-capture-live-not-running.response.json", root =>
        {
            root["requestId"] = RequestId;
            Put(root, "code", code);
        });
        foreach (var code in WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.AdjustResult])
        {
            var refused = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Refusal(code), RequestId, stepSent, hello).Refusal!;
            Check.Equal("PressNotAllowed", refused.ResultCode);
            Check.Equal(code, refused.Code!);
            Check.Equal(hello.PressRefusals.Single(row => row.Code == code).Text, refused.Text!);
        }

        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Refusal("liveNotRunning"), RequestId, stepSent, hello));
        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Refusal("settingsWriteHold"), RequestId, stepSent, hello));
        Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Mutate("af-area-refuse-unknown-camera-alias.response.json", root => root["requestId"] = RequestId), RequestId, stepSent, hello));

        // An Agent without the part refuses the press as unknown; the refusal is returned, not thrown.
        var unsupported = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Mutate("result-adjust-press-unsupported.response.json", root => root["requestId"] = RequestId), RequestId, stepSent, hello);
        Check.True(!unsupported.Succeeded && unsupported.Refusal!.ResultCode == "UnknownPress", "An Agent without the hand adjustment refuses the press as unknown.");

        // What was sent is checked as well: a press with no fields, or with the fields of another press, is a fault of the caller.
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Answer(step, ResultAdjustStepPressId), RequestId, stepSent with { AdjustResult = null }, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Answer(step, ResultAdjustStepPressId), RequestId, stepSent with { CameraAlias = "CAM-A" }, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Answer(step, ResultAdjustStepPressId), RequestId, stepSent with { AfAreaJoined = AfAreaJoinedPress() }, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Answer(step, ResultAdjustStepPressId), RequestId, stepSent with { AdjustResult = step with { Direction = null } }, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Answer(step, ResultAdjustStepPressId), RequestId, stepSent with { AdjustResult = ResultAdjustResetPress() with { Size = WpdV3StepSize.Fine } }, hello));
        return Task.CompletedTask;
    }

    // ---- the answer -----------------------------------------------------------------------------------

    public static Task ResultAdjustAnswerIsReadAsTheAgentSaidItAsync()
    {
        var reply = ReadResultAdjustAnswer(ResultAdjustAnswer(ResultAdjustPayload()));
        Check.True(reply.Succeeded, "The answer is read as an acceptance.");
        var answer = reply.Value!;
        Check.Equal(ResultAdjustRunId, answer.RunId!);
        Check.True(answer.Revision == 1, "Version 1 is the capture's own composite.");
        Check.True(answer.Available, "The adjustment is offered.");
        Check.True(answer.Status == WpdV3ResultAdjustStatus.Idle, "The status is idle.");
        Check.Equal(3, answer.AdjustSerial);
        Check.Equal("Placeholder sentence for the amount entered", answer.Entered);
        Check.SequenceEqual(new[] { "Placeholder sentence of a row" }, answer.Rows);
        Check.True(answer.Allowed.Step && answer.Allowed.Reset && answer.Allowed.Remake, "The three buttons are allowed as they were said.");
        Check.False(answer.Allowed.Keep, "The keep is off as it was said.");

        var keepOnly = ResultAdjustPayload();
        keepOnly["allowed"] = ResultAdjustButtons(false, false, false, keep: true);
        var keepOnlyAllowed = ReadResultAdjustAnswer(ResultAdjustAnswer(keepOnly)).Value!.Allowed;
        Check.True(keepOnlyAllowed.Keep && !keepOnlyAllowed.Step && !keepOnlyAllowed.Reset && !keepOnlyAllowed.Remake,
            "The keep is read by itself.");

        // The three states, the version of a result made again, and the amount of an answer that is at work.
        foreach (var (word, status) in new[]
        {
            ("idle", WpdV3ResultAdjustStatus.Idle),
            ("remaking", WpdV3ResultAdjustStatus.Remaking),
            ("failed", WpdV3ResultAdjustStatus.Failed),
        })
        {
            var payload = ResultAdjustPayload();
            payload["status"] = word;
            if (status == WpdV3ResultAdjustStatus.Remaking)
            {
                payload["allowed"] = ResultAdjustButtons(false, false, false);
            }

            Check.True(ReadResultAdjustAnswer(ResultAdjustAnswer(payload)).Value!.Status == status, $"The status {word} is read.");
        }

        var revised = ResultAdjustPayload();
        revised["revision"] = 999;
        revised["adjustSerial"] = int.MaxValue;
        revised["allowed"] = ResultAdjustButtons(true, true, false);
        var revisedAnswer = ReadResultAdjustAnswer(ResultAdjustAnswer(revised)).Value!;
        Check.True(revisedAnswer.Revision == 999 && revisedAnswer.AdjustSerial == int.MaxValue && !revisedAnswer.Allowed.Remake,
            "The largest version and serial are read, and a single button may be off.");

        var none = ReadResultAdjustAnswer(ResultAdjustAnswer(ResultAdjustPayloadWithoutResult())).Value!;
        Check.True(none.RunId is null && none.Revision is null && !none.Available && none.Entered.Length == 0 && none.Rows.Count == 0 &&
                   !none.Allowed.Step && !none.Allowed.Reset && !none.Allowed.Remake, "An answer without a result is read as it is.");

        var notOffered = ResultAdjustPayload();
        notOffered["available"] = false;
        notOffered["entered"] = string.Empty;
        notOffered["allowed"] = ResultAdjustButtons(false, false, false);
        var notOfferedAnswer = ReadResultAdjustAnswer(ResultAdjustAnswer(notOffered)).Value!;
        Check.True(notOfferedAnswer.RunId is not null && !notOfferedAnswer.Available && notOfferedAnswer.Rows.Count == 1,
            "A result the adjustment is not offered for keeps its run and its rows.");

        // An Agent without the part refuses the operation; the refusal is returned, not thrown.
        var unsupported = ReadResultAdjustAnswer(Mutate("result-adjust-unsupported.response.json", root => root["requestId"] = ResultAdjustRequestId));
        Check.True(!unsupported.Succeeded && unsupported.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the hand adjustment refuses it as unknown.");

        // It is the answer of its own request and its own operation.
        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializeResultAdjustResponse(ResultAdjustAnswer(ResultAdjustPayload()), "wd-8199"));
        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializeAfAreaJoinedResponse(ResultAdjustAnswer(ResultAdjustPayload()), ResultAdjustRequestId, Registered));
        Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeResultAdjustResponse(
            AfAreaJoinedAnswer(AfAreaJoinedPayload(), ResultAdjustRequestId), ResultAdjustRequestId));
        return Task.CompletedTask;
    }

    public static Task BrokenResultAdjustAnswersAreViolationsAsync()
    {
        void Broken(string name, Action<JsonObject> edit, Func<JsonObject>? baseline = null)
        {
            var payload = (baseline ?? ResultAdjustPayload)();
            edit(payload);
            try
            {
                Check.Throws<HardwareProtocolViolationException>(() => ReadResultAdjustAnswer(ResultAdjustAnswer(payload)));
            }
            catch (InvalidOperationException exception)
            {
                throw new InvalidOperationException($"{name}: {exception.Message}", exception);
            }
        }

        Broken("a field added to the payload", payload => payload["extra"] = 1);
        Broken("a field missing from the payload", payload => payload.Remove("entered"));
        Broken("the run missing from the payload", payload => payload.Remove("runId"));
        Broken("the version missing from the payload", payload => payload.Remove("revision"));
        Broken("a run that is a number", payload => payload["runId"] = 5);
        Broken("a run that is not a run ID", payload => payload["runId"] = "latest");
        Broken("a run without a version", payload => payload["revision"] = null);
        Broken("a version without a run", payload => payload["runId"] = null);
        Broken("a version that is a string", payload => payload["revision"] = "1");
        Broken("a version of zero", payload => payload["revision"] = 0);
        Broken("a version of 1000", payload => payload["revision"] = 1000);
        Broken("a negative version", payload => payload["revision"] = -1);
        Broken("a fractional version", payload => payload["revision"] = 1.5);
        Broken("an offer that is a string", payload => payload["available"] = "true");
        Broken("an offer that is a number", payload => payload["available"] = 1);
        Broken("a status that is not in the table", payload => payload["status"] = "done");
        Broken("a status in another case", payload => payload["status"] = "Idle");
        Broken("a status that is a number", payload => payload["status"] = 0);
        Broken("a serial as a string", payload => payload["adjustSerial"] = "3");
        Broken("a negative serial", payload => payload["adjustSerial"] = -1);
        Broken("a fractional serial", payload => payload["adjustSerial"] = 2.5);
        Broken("a serial past 2^31 - 1", payload => payload["adjustSerial"] = 2147483648L);
        Broken("an amount that is not a string", payload => payload["entered"] = 5);
        Broken("an amount with a date", payload => payload["entered"] = "Entered on 2026-12-09");
        Broken("an amount with a time", payload => payload["entered"] = "Entered at 10:25");
        Broken("an amount with a run ID", payload => payload["entered"] = "From run-12-3");
        Broken("an amount that names a camera", payload => payload["entered"] = "Placeholder CAM-A amount");
        Broken("an amount of 513 bytes", payload => payload["entered"] = new string('あ', 171));
        Broken("rows that are not a list", payload => payload["rows"] = new JsonObject());
        Broken("a row that is not a string", payload => payload["rows"]!.AsArray()[0] = 5);
        Broken("a row that is empty", payload => payload["rows"]!.AsArray()[0] = string.Empty);
        Broken("a row with a time", payload => payload["rows"]!.AsArray()[0] = "Seen at 10:25");
        Broken("a row that names a camera", payload => payload["rows"]!.AsArray()[0] = "Placeholder CAM-B row");
        Broken("a row with a run ID", payload => payload["rows"]!.AsArray()[0] = "From run-12-3");
        Broken("a row of 513 bytes", payload => payload["rows"]!.AsArray()[0] = new string('あ', 171));
        Broken("seventeen rows", payload =>
        {
            for (var index = 0; index < 16; index++)
            {
                payload["rows"]!.AsArray().Add(JsonValue.Create($"Placeholder sentence of row {index}"));
            }
        });
        Broken("buttons that are not an object", payload => payload["allowed"] = true);
        Broken("a button missing", payload => payload["allowed"]!.AsObject().Remove("remake"));
        Broken("a button added", payload => payload["allowed"]!["extra"] = true);
        Broken("a button that is a number", payload => payload["allowed"]!["step"] = 1);
        Broken("a button that is a string", payload => payload["allowed"]!["reset"] = "true");
        Broken("a button that is null", payload => payload["allowed"]!["remake"] = null);
        Broken("the three buttons without the keep", payload => payload["allowed"]!.AsObject().Remove("keep"));
        Broken("a keep that is a string", payload => payload["allowed"]!["keep"] = "true");

        // The rules that tie one field to another.
        Broken("no result with an offer", payload => payload["available"] = true, ResultAdjustPayloadWithoutResult);
        Broken("no result with a status at work", payload => payload["status"] = "remaking", ResultAdjustPayloadWithoutResult);
        Broken("no result with a failed status", payload => payload["status"] = "failed", ResultAdjustPayloadWithoutResult);
        Broken("no result with an amount", payload => payload["entered"] = "Placeholder sentence for the amount entered", ResultAdjustPayloadWithoutResult);
        Broken("no result with a row", payload => payload["rows"]!.AsArray().Add(JsonValue.Create("Placeholder sentence of a row")), ResultAdjustPayloadWithoutResult);
        Broken("no result with a button", payload => payload["allowed"]!["step"] = true, ResultAdjustPayloadWithoutResult);
        Broken("no result with a reset button", payload => payload["allowed"]!["reset"] = true, ResultAdjustPayloadWithoutResult);
        Broken("no result with a remake button", payload => payload["allowed"]!["remake"] = true, ResultAdjustPayloadWithoutResult);
        Broken("no result with a keep button", payload => payload["allowed"]!["keep"] = true, ResultAdjustPayloadWithoutResult);
        Broken("an adjustment that is not offered with a keep button", payload =>
        {
            payload["available"] = false;
            payload["entered"] = string.Empty;
            payload["allowed"] = ResultAdjustButtons(false, false, false, keep: true);
        });
        Broken("a remake at work with a keep button", payload =>
        {
            payload["status"] = "remaking";
            payload["allowed"] = ResultAdjustButtons(false, false, false, keep: true);
        });
        Broken("an adjustment that is not offered but at work", payload =>
        {
            payload["available"] = false;
            payload["status"] = "remaking";
            payload["entered"] = string.Empty;
            payload["allowed"] = ResultAdjustButtons(false, false, false);
        });
        Broken("an adjustment that is not offered but failed", payload =>
        {
            payload["available"] = false;
            payload["status"] = "failed";
            payload["entered"] = string.Empty;
            payload["allowed"] = ResultAdjustButtons(false, false, false);
        });
        Broken("an adjustment that is not offered with an amount", payload =>
        {
            payload["available"] = false;
            payload["allowed"] = ResultAdjustButtons(false, false, false);
        });
        Broken("an adjustment that is not offered with a button", payload =>
        {
            payload["available"] = false;
            payload["entered"] = string.Empty;
        });
        Broken("an adjustment that is not offered with a remake button", payload =>
        {
            payload["available"] = false;
            payload["entered"] = string.Empty;
            payload["allowed"] = ResultAdjustButtons(false, false, true);
        });
        Broken("a remake at work with a step button", payload =>
        {
            payload["status"] = "remaking";
            payload["allowed"] = ResultAdjustButtons(true, false, false);
        });
        Broken("a remake at work with a reset button", payload =>
        {
            payload["status"] = "remaking";
            payload["allowed"] = ResultAdjustButtons(false, true, false);
        });
        Broken("a remake at work with a remake button", payload =>
        {
            payload["status"] = "remaking";
            payload["allowed"] = ResultAdjustButtons(false, false, true);
        });
        return Task.CompletedTask;
    }

    // ---- the version of a result ----------------------------------------------------------------------

    // The field revision is the last field of the result of a composite made again from the saved photos, and only there. It is read only
    // for a composite, from 2 to 999, never with the field oneCamera; a result without it is read as it always was.
    public static Task ResultRevisionIsReadOnlyForAMadeAgainCompositeAsync()
    {
        var made = ReadState(Read("state-capture-composite-revision.response.json")).Value!.Capture.Result!;
        Check.True(made.Revision == 2 && made.Kind == WpdV3ResultKind.Composite, "A composite made again has its version.");
        Check.True(made.Rows.Any(row => row.Kind == "revision"), "The row of the version is read as it was said.");
        Check.True(made.OneCamera is null, "A composite made again is not a result of one camera.");
        Check.True(ReadState(Read("state-capture-composite.response.json")).Value!.Capture.Result!.Revision is null, "A composite of the capture has no version field.");
        Check.True(ReadState(Read("state-capture-originals-only.response.json")).Value!.Capture.Result!.Revision is null, "A result without a composite has no version field.");

        void Broken(string name, string file, Action<JsonObject> edit)
        {
            try
            {
                Check.Throws<HardwareProtocolViolationException>(() => ReadState(Mutate(file, root => edit(root["payload"]!["capture"]!["result"]!.AsObject()))));
            }
            catch (InvalidOperationException exception)
            {
                throw new InvalidOperationException($"{name}: {exception.Message}", exception);
            }
        }

        const string Revised = "state-capture-composite-revision.response.json";
        Broken("a version of 1", Revised, result => result["revision"] = 1);
        Broken("a version of 0", Revised, result => result["revision"] = 0);
        Broken("a negative version", Revised, result => result["revision"] = -2);
        Broken("a version of 1000", Revised, result => result["revision"] = 1000);
        Broken("a version that is a string", Revised, result => result["revision"] = "2");
        Broken("a version that is fractional", Revised, result => result["revision"] = 2.5);
        Broken("a version that is null", Revised, result => result["revision"] = null);
        Broken("a version with a result of one camera", Revised, result => result["oneCamera"] = "CAM-A");
        Broken("a field added next to the version", Revised, result => result["extra"] = 1);
        Broken("a version for a result without a composite", "state-capture-originals-only.response.json", result => result["revision"] = 2);
        return Task.CompletedTask;
    }

    // ---- the samples ----------------------------------------------------------------------------------

    private static WpdV3AdjustResultPress? AdjustResultPressOfSample(JsonObject payload)
    {
        string? Text(string name) => payload[name] is JsonValue value && value.TryGetValue<string>(out var text) ? text : null;
        var action = Text("action") switch
        {
            "step" => (WpdV3ResultAdjustAction?)WpdV3ResultAdjustAction.Step,
            "reset" => WpdV3ResultAdjustAction.Reset,
            "remake" => WpdV3ResultAdjustAction.Remake,
            "keep" => WpdV3ResultAdjustAction.Keep,
            _ => null,
        };
        if (action is null)
        {
            return null;
        }

        var keys = action == WpdV3ResultAdjustAction.Step
            ? new[] { "press", "pressId", "action", "runId", "seenAdjustSerial", "direction", "size" }
            : new[] { "press", "pressId", "action", "runId", "seenAdjustSerial" };
        if (!payload.Select(pair => pair.Key).SequenceEqual(keys))
        {
            return null;
        }

        if (Text("runId") is not { } runId || payload["seenAdjustSerial"] is not JsonValue serialValue || !serialValue.TryGetValue<int>(out var serial))
        {
            return null;
        }

        if (action != WpdV3ResultAdjustAction.Step)
        {
            return new WpdV3AdjustResultPress { Action = action.Value, RunId = runId, SeenAdjustSerial = serial };
        }

        WpdV3StepDirection? direction = Text("direction") switch
        {
            "left" => WpdV3StepDirection.Left,
            "right" => WpdV3StepDirection.Right,
            "up" => WpdV3StepDirection.Up,
            "down" => WpdV3StepDirection.Down,
            "rotateCcw" => WpdV3StepDirection.RotateCcw,
            "rotateCw" => WpdV3StepDirection.RotateCw,
            _ => null,
        };
        WpdV3StepSize? size = Text("size") switch
        {
            "fine" => WpdV3StepSize.Fine,
            "coarse" => WpdV3StepSize.Coarse,
            "pixel" => WpdV3StepSize.Pixel,
            _ => null,
        };
        if (direction is null || size is null)
        {
            return null;
        }

        return new WpdV3AdjustResultPress
        {
            Action = action.Value,
            RunId = runId,
            SeenAdjustSerial = serial,
            Direction = direction,
            Size = size,
        };
    }

    private static bool ClientWritesAdjustResultPress(string requestId, string pressId, WpdV3AdjustResultPress? press)
    {
        if (press is null)
        {
            return false;
        }

        try
        {
            _ = WpdCameraAgentProtocolV3Codec.CreateAdjustResultPressRequest(requestId, pressId, press);
            return true;
        }
        catch (HardwareProtocolViolationException)
        {
            return false;
        }
    }

    // The section `resultAdjust` of the index: the tables, then every sample read (the answers and the state with a version) or written
    // and read (the presses) by the codec. An Agent without the part refuses the operation as unknown and the press as an unknown press.
    // Both ends read the same section: the C++ codec's tests judge the same samples.
    public static Task ResultAdjustSamplesAreReadAndWrittenAsync()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var section = document.RootElement.GetProperty("resultAdjust");
        Check.Equal(WpdCameraAgentProtocolV3.Operations.ResultAdjust, section.GetProperty("operation").GetString()!);
        Check.Equal(WpdCameraAgentProtocolV3.ResultCodes.ResultAdjust, section.GetProperty("resultCode").GetString()!);
        Check.Equal(WpdCameraAgentProtocolV3.PressNames.AdjustResult, section.GetProperty("press").GetString()!);

        // The three codes of the index are the three of the press in the codec (PressCodes), in the same order.
        var ownCodes = WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.AdjustResult];
        Check.SequenceEqual(ownCodes, IndexList(section, "pressNotAllowedCodes"));
        var limits = section.GetProperty("limits");
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCounter, limits.GetProperty("maxCounter").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumResultRevision, limits.GetProperty("maxRevision").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCompositeRows, limits.GetProperty("maxRows").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumTextBytes, limits.GetProperty("maxTextBytes").GetInt32());

        // The fixed tables and the counts of the cases are the ones before.
        Check.False(
            LoadCases().Any(sample => sample.Id.StartsWith("result-adjust", StringComparison.Ordinal) || sample.Id == "state-capture-composite-revision"),
            "The hand adjustment samples are not among the counted cases.");
        var tablePresses = IndexList(document.RootElement, "presses");
        Check.False(tablePresses.Contains(WpdCameraAgentProtocolV3.PressNames.AdjustResult), "The press table of hello does not hold the press.");

        // Every file of the folder that begins with result-adjust is listed once, and every listed file is there.
        var listed = new SortedSet<string>(StringComparer.Ordinal);
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            foreach (var key in new[] { "request", "response" })
            {
                var file = item.GetProperty(key).GetString()!;
                Check.True(File.Exists(Path.Combine(FixtureDirectory, file)), $"The listed file {file} is there.");
                if (file.StartsWith("result-adjust", StringComparison.Ordinal))
                {
                    listed.Add(file);
                }
            }
        }

        var inFolder = new SortedSet<string>(
            Directory.EnumerateFiles(FixtureDirectory, "result-adjust*").Select(path => Path.GetFileName(path)!), StringComparer.Ordinal);
        Check.SequenceEqual(inFolder, listed);

        var hello = Hello();
        var ids = new HashSet<string>();
        var codes = new HashSet<string>();
        var refusalResults = new HashSet<string>();
        var statuses = new HashSet<string>();
        var actions = new HashSet<string>();
        int states = 0, readRefusals = 0, pressAccepts = 0, pressRefusals = 0, withRevision = 0;
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            var id = item.GetProperty("id").GetString()!;
            Check.True(ids.Add(id), $"{id}: the id of a sample is its own.");
            var kind = item.GetProperty("kind").GetString()!;
            var operation = item.GetProperty("operation").GetString()!;
            var resultCode = item.GetProperty("resultCode").GetString()!;
            var offered = item.GetProperty("offered").GetBoolean();
            var requestFile = item.GetProperty("request").GetString()!;
            var responseFile = item.GetProperty("response").GetString()!;
            var requestId = RequestIdOf(requestFile);
            var answer = Read(responseFile);
            Check.Equal(requestId, Node(responseFile)["requestId"]!.GetValue<string>());
            Check.True(offered || kind == "refuse", $"{id}: an Agent without the part only refuses.");

            if (operation == "state")
            {
                // The result of a composite made again is read by the state reader, with its version as the last field of the result.
                withRevision++;
                var result = WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(answer, requestId, Registered).Value!.Capture.Result!;
                var written = Node(responseFile)["payload"]!["capture"]!["result"]!.AsObject();
                Check.Equal(written["revision"]!.GetValue<int>(), result.Revision!.Value);
                Check.Equal(ReadStateResultFieldNames(written).Last(), "revision");
                continue;
            }

            if (operation == "resultAdjust")
            {
                // The operation has no field: the request is the one the client writes, and a request with a field is not.
                if (id == "result-adjust-extra-field")
                {
                    Check.False(Compact(Read(requestFile)).Contains("\"payload\":{}", StringComparison.Ordinal), "The extra field is in the request.");
                }
                else
                {
                    Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateResultAdjustRequest(requestId));
                }

                var reply = WpdCameraAgentProtocolV3Codec.DeserializeResultAdjustResponse(answer, requestId);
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
                Check.Equal(written["runId"] is null, read.RunId is null);
                Check.Equal(written["revision"] is null, read.Revision is null);
                if (read.RunId is not null)
                {
                    Check.Equal(written["runId"]!.GetValue<string>(), read.RunId);
                    Check.Equal(written["revision"]!.GetValue<int>(), read.Revision!.Value);
                }

                Check.Equal(written["available"]!.GetValue<bool>(), read.Available);
                Check.Equal(written["status"]!.GetValue<string>(), read.Status.ToString().ToLowerInvariant());
                Check.Equal(written["adjustSerial"]!.GetValue<int>(), read.AdjustSerial);
                Check.Equal(written["entered"]!.GetValue<string>(), read.Entered);
                Check.SequenceEqual(written["rows"]!.AsArray().Select(row => row!.GetValue<string>()).ToList(), read.Rows);

                // The order of the rows the screen takes by position (#456): an offered answer has the heading, then the sentence of what
                // the adjustment is used for, then the rest; an answer that is not offered has no such sentence. The text is the Agent's
                // (the C++ tests judge the same samples); this test holds it only to pin the place.
                // The sample of an Agent that can keep the position has the sentence that names the button (#471).
                var scopeSentence = id == "result-adjust-state-keep-offered" ? OnlyThisSheetKeepOfferedSentence : OnlyThisSheetSentence;
                if (read.Available)
                {
                    Check.True(read.Rows.Count >= 2 && read.Rows[1] == scopeSentence && !read.Rows.Skip(2).Contains(scopeSentence) &&
                        read.Rows[0] != scopeSentence, $"{id}: the second row of an offered answer is the sentence of what the adjustment is used for.");
                }
                else
                {
                    Check.False(read.Rows.Contains(OnlyThisSheetSentence), $"{id}: an answer that is not offered has no such sentence.");
                }

                Check.Equal(written["allowed"]!["step"]!.GetValue<bool>(), read.Allowed.Step);
                Check.Equal(written["allowed"]!["reset"]!.GetValue<bool>(), read.Allowed.Reset);
                Check.Equal(written["allowed"]!["remake"]!.GetValue<bool>(), read.Allowed.Remake);
                Check.Equal(written["allowed"]!["keep"]!.GetValue<bool>(), read.Allowed.Keep);
                Check.Equal(id == "result-adjust-state-keep-offered", read.Allowed.Keep);
                statuses.Add(written["status"]!.GetValue<string>());

                // The answer is not the answer of another request or of another operation.
                Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeResultAdjustResponse(answer, "wd-8199"));
                Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaJoinedResponse(answer, requestId, Registered));
                continue;
            }

            // A press. A request that the client can write is written byte for byte; one that it refuses to write (a number out of its range,
            // a press ID that is not one, a field that is missing or added, a word that is not in a table) is read from the other end: the
            // answer is a refusal of the form of the request.
            var payload = Node(requestFile)["payload"]!.AsObject();
            var pressId = payload["pressId"]!.GetValue<string>();
            Check.Equal(WpdCameraAgentProtocolV3.PressNames.AdjustResult, payload["press"]!.GetValue<string>());
            var press = AdjustResultPressOfSample(payload);
            var canWrite = ClientWritesAdjustResultPress(requestId, pressId, press);
            if (canWrite)
            {
                Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateAdjustResultPressRequest(requestId, pressId, press!));
            }
            else
            {
                Check.True(kind == "refuse" && resultCode is "UnexpectedField" or "InvalidFieldType" or "UnknownPress" or "InvalidPressId" or "UnknownDirection" or "UnknownStepSize",
                    $"{id}: a request that the client does not write is refused by its form.");
                if (press is not null)
                {
                    // The client refuses the fields, or the press id, with the code that the Agent answers.
                    var idToWrite = resultCode == "InvalidPressId" ? pressId : new string('d', 32);
                    Violates(resultCode, () => WpdCameraAgentProtocolV3Codec.CreateAdjustResultPressRequest(requestId, idToWrite, press!));
                }
            }

            var sent = new WpdV3PressResult
            {
                Press = WpdV3Press.AdjustResult,
                PressId = canWrite ? pressId : new string('d', 32),
                AdjustResult = canWrite ? press : ResultAdjustStepPress(),
            };
            var pressReply = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(answer, requestId, sent, hello);
            Check.True(pressReply.Succeeded == (kind == "accept"), $"{id}: read as an {(kind == "accept" ? "acceptance" : "refusal")}.");
            if (kind == "accept")
            {
                pressAccepts++;
                Check.True(canWrite, $"{id}: an accepted press is one the client writes.");
                Check.Equal(WpdV3Press.AdjustResult, pressReply.Value!.Press);
                Check.Equal(press!, pressReply.Value.AdjustResult!);
                actions.Add(payload["action"]!.GetValue<string>());
                continue;
            }

            pressRefusals++;
            refusalResults.Add(resultCode);
            Check.Equal(resultCode, pressReply.Refusal!.ResultCode);
            if (resultCode == "PressNotAllowed")
            {
                var code = item.GetProperty("code").GetString()!;
                Check.Equal(code, pressReply.Refusal.Code!);
                Check.True(ownCodes.Contains(code), $"{id}: the code is one of the three of the press.");
                Check.Equal(hello.PressRefusals.Single(row => row.Code == code).Text, pressReply.Refusal.Text!);
                codes.Add(code);
            }
            else
            {
                Check.True(pressReply.Refusal.Code is null, $"{id}: only PressNotAllowed has a code.");
            }
        }

        Check.Equal(9, states);
        Check.Equal(2, readRefusals);
        Check.Equal(5, pressAccepts);
        Check.Equal(12, pressRefusals);
        Check.Equal(1, withRevision);
        Check.Equal(ownCodes.Count, codes.Count);
        Check.True(statuses.SetEquals(["idle", "remaking", "failed"]), "The status is idle, remaking and failed in some sample.");
        Check.True(actions.SetEquals(["step", "reset", "remake", "keep"]), "The press is a step, a reset, a remake and a keep in some sample.");
        foreach (var needed in new[]
        {
            "UnexpectedField", "InvalidFieldType", "UnknownPress", "InvalidPressId", "UnknownDirection", "UnknownStepSize", "PressNotAllowed",
            "UnsupportedOperation",
        })
        {
            Check.True(refusalResults.Contains(needed), $"A refusal of the kind {needed} has a sample.");
        }

        return Task.CompletedTask;
    }

    private static IEnumerable<string> ReadStateResultFieldNames(JsonObject result) => result.Select(pair => pair.Key);

    // The sources of the hand adjustment hold no sentence of the refusal table and no Japanese character: the sentences are the Agent's.
    public static Task TheResultAdjustSourcesHoldNoSentenceAsync()
    {
        var hello = Hello();
        foreach (var fileName in new[] { "WpdCameraAgentResultAdjustV3.cs", "WpdCameraAgentProtocolV3ResultAdjust.cs" })
        {
            AssertSourceHoldsNoSentence(fileName, hello);
        }

        return Task.CompletedTask;
    }
}
