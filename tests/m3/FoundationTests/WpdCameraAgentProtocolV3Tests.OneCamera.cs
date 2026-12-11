using System.Text.Json;
using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The tests of the capture of one camera of <c>a0.camera-agent.wpd-dual.v3</c> (#351): the operation <c>oneCameraCapture</c>, the
/// press <c>CaptureOne</c> and the field <c>oneCamera</c> of a result. The answers of the first tests are built in code; the results
/// and the last test read the samples named <c>one-camera-*</c> and the section <c>oneCamera</c> of the index, as the C++ codec's tests
/// do. The sentences are placeholders: the Agent makes the real ones.
/// </summary>
static partial class WpdCameraAgentProtocolV3Tests
{
    private const string OneCameraRequestId = "wd-8301";
    private static readonly string OneCameraPressId = string.Concat(Enumerable.Repeat("71", 16));

    // ---- the answers, built in code -------------------------------------------------------------------

    // The reason of a capture that is not allowed: a display sentence, which names no camera. The same sentence as in the C++ codec's test.
    private const string OneCameraReason = "Placeholder reason that the capture is not taken now";

    private static JsonObject OneCameraButtonJson(string alias, string? button = null, bool allowed = true, string reason = "") => new()
    {
        ["alias"] = alias,
        ["button"] = button ?? $"Placeholder button that shoots {alias} only",
        ["capture"] = new JsonObject { ["allowed"] = allowed, ["reason"] = reason },
    };

    // The first camera may be shot, the second may not and says why.
    internal static JsonObject OneCameraPayload() => new()
    {
        ["cameras"] = new JsonArray(OneCameraButtonJson("CAM-A"), OneCameraButtonJson("CAM-B", allowed: false, reason: OneCameraReason)),
    };

    internal static string OneCameraAnswer(JsonObject payload, string requestId = OneCameraRequestId) =>
        Mutate("hello.response.json", root =>
        {
            root["requestId"] = requestId;
            root["resultCode"] = "OneCameraCapture";
            root["payload"] = payload.DeepClone();
        });

    private static WpdV3Reply<WpdV3OneCameraCapture> ReadOneCameraAnswer(string json) =>
        WpdCameraAgentProtocolV3Codec.DeserializeOneCameraCaptureResponse(json, OneCameraRequestId, Registered);

    // ---- the names and the tables ---------------------------------------------------------------------

    public static Task OneCameraNamesAndTablesAreTheNamesOfTheAgreementAsync()
    {
        Check.Equal("oneCameraCapture", WpdCameraAgentProtocolV3.Operations.OneCameraCapture);
        Check.Equal("OneCameraCapture", WpdCameraAgentProtocolV3.ResultCodes.OneCameraCapture);
        Check.Equal("CaptureOne", WpdCameraAgentProtocolV3.PressNames.CaptureOne);

        // The press is outside the fixed table of eleven presses, has its own press type after the AF area press, and is refused with the
        // seven codes of the pair capture; the seventeen codes of the fixed table stay as they were.
        Check.False(WpdCameraAgentProtocolV3.PressNames.Required.Contains("CaptureOne"), "CaptureOne is outside the fixed press table.");
        Check.Equal(11, WpdCameraAgentProtocolV3.PressNames.Required.Count);
        Check.True(Enum.GetNames<WpdV3Press>().Contains("CaptureOne"), "The one-camera capture press has its press type.");
        Check.Equal(WpdV3Press.MoveAfArea + 1, WpdV3Press.CaptureOne);
        Check.Equal(17, WpdCameraAgentProtocolV3.PressNotAllowedCodes.Count);
        var own = WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.CaptureOne];
        Check.SequenceEqual(
            new[] { "liveNotRunning", "captureRunning", "seenSerialChanged", "compositeNotReady", "cameraHold", "holdRecordUnreadable", "settingsWriteHold" },
            own);
        Check.SequenceEqual(WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.CapturePair], own);
        Check.True(own.All(code => WpdCameraAgentProtocolV3.PressNotAllowedCodes.Contains(code)), "The press uses codes of the fixed refusal table only.");

        // Hello does not name the part, and the samples of the part are not among the counted cases.
        var hello = Read("hello.response.json");
        Check.False(
            hello.Contains("CaptureOne", StringComparison.Ordinal) || hello.Contains("oneCameraCapture", StringComparison.Ordinal),
            "hello does not name the capture of one camera.");
        Check.False(LoadCases().Any(sample => sample.Id.StartsWith("one-camera", StringComparison.Ordinal)), "The one-camera samples are not among the counted cases.");
        Check.Equal(80, LoadCases().Count());
        return Task.CompletedTask;
    }

    public static Task OneCameraRequestHasAnEmptyPayloadAsync()
    {
        var request = WpdCameraAgentProtocolV3Codec.CreateOneCameraCaptureRequest(OneCameraRequestId);
        Check.Equal("oneCameraCapture", JsonNode.Parse(request)!["operation"]!.GetValue<string>());
        Check.Equal(0, JsonNode.Parse(request)!["payload"]!.AsObject().Count);
        Check.Equal(Compact(Read("one-camera.request.json")), request);
        return Task.CompletedTask;
    }

    // ---- the press ------------------------------------------------------------------------------------

    public static Task CaptureOnePressRequestsAreWrittenFieldForFieldAsync()
    {
        var request = WpdCameraAgentProtocolV3Codec.CreateCaptureOnePressRequest("wd-8401", OneCameraPressId, "CAM-A", 3, Registered);
        Check.Equal(Compact(Read("one-camera-press-capture-a.request.json")), request);
        Check.SequenceEqual(
            new[] { "press", "pressId", "cameraAlias", "seenSerial" },
            JsonNode.Parse(request)!["payload"]!.AsObject().Select(pair => pair.Key));
        Check.Equal(
            Compact(Read("one-camera-press-capture-b.request.json")),
            WpdCameraAgentProtocolV3Codec.CreateCaptureOnePressRequest("wd-8402", string.Concat(Enumerable.Repeat("72", 16)), "CAM-B", 0, Registered));

        // The largest serial is written.
        _ = WpdCameraAgentProtocolV3Codec.CreateCaptureOnePressRequest("wd-8403", OneCameraPressId, "CAM-A", int.MaxValue, Registered);

        // A value that the Agent would refuse is refused before anything is written, with the code the Agent answers.
        void Refused(string code, string alias, int seenSerial) =>
            Violates(code, () => WpdCameraAgentProtocolV3Codec.CreateCaptureOnePressRequest("wd-8404", OneCameraPressId, alias, seenSerial, Registered));
        Refused("InvalidFieldType", "CAM-A", -1);
        Refused("InvalidFieldType", "cam-a", 3);
        Refused("InvalidFieldType", string.Empty, 3);
        Refused("UnknownCameraAlias", "CAM-Z", 3);
        Violates("InvalidPressId", () => WpdCameraAgentProtocolV3Codec.CreateCaptureOnePressRequest("wd-8404", "short", "CAM-A", 3, Registered));
        Check.Throws<ArgumentNullException>(() => WpdCameraAgentProtocolV3Codec.CreateCaptureOnePressRequest("wd-8404", OneCameraPressId, null!, 3, Registered));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.ValidateCaptureOnePress("CAM-A", 3, []));
        return Task.CompletedTask;
    }

    // The acceptance repeats the press: a field that differs, is missing or is added is not an acceptance of this press.
    public static Task CaptureOneAnswersAreReadAgainstThePressThatWasSentAsync()
    {
        var hello = Hello();
        var sent = new WpdV3PressResult { Press = WpdV3Press.CaptureOne, PressId = OneCameraPressId, CameraAlias = "CAM-A", SeenSerial = 3 };
        const string RequestId = "wd-8401";

        string Answer(Action<JsonObject>? edit = null) => Mutate("press-start.response.json", root =>
        {
            root["requestId"] = RequestId;
            root["payload"] = JsonNode.Parse(
                WpdCameraAgentProtocolV3Codec.CreateCaptureOnePressRequest(RequestId, OneCameraPressId, "CAM-A", 3, Registered))!["payload"]!.DeepClone();
            edit?.Invoke(root["payload"]!.AsObject());
        });

        var accepted = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Answer(), RequestId, sent, hello);
        Check.True(accepted.Succeeded && accepted.Value!.Press == WpdV3Press.CaptureOne && accepted.Value.CameraAlias == "CAM-A", "The acceptance of the press is read.");

        void Broken(Action<JsonObject> edit) =>
            Check.Throws<HardwareProtocolViolationException>(() =>
                WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Answer(edit), RequestId, sent, hello));
        Broken(payload => payload["cameraAlias"] = "CAM-B");
        Broken(payload => payload["seenSerial"] = 4);
        Broken(payload => payload["press"] = "CapturePair");
        Broken(payload => payload["pressId"] = new string('a', 32));
        Broken(payload => payload["seenFrame"] = 1);
        Broken(payload => payload.Remove("seenSerial"));
        Broken(payload => payload.Remove("cameraAlias"));
        Broken(payload => payload["cameraAlias"] = 7);
        Broken(payload => payload["seenSerial"] = "3");

        // A refusal with a code of the press is read with the sentence of the table of hello; a code of another press is a violation.
        string Refusal(string code) => Mutate("refuse-capture-live-not-running.response.json", root =>
        {
            root["requestId"] = RequestId;
            Put(root, "code", code);
        });
        foreach (var code in WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.CaptureOne])
        {
            var refused = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Refusal(code), RequestId, sent, hello).Refusal!;
            Check.Equal(code, refused.Code!);
            Check.Equal(hello.PressRefusals.Single(row => row.Code == code).Text, refused.Text!);
        }

        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Refusal("focusUnavailable"), RequestId, sent, hello));
        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Refusal("autoAdjustUnavailable"), RequestId, sent, hello));

        // A refusal by the form of the request is one of the codes that the press may be refused with.
        foreach (var name in new[] { "UnknownCameraAlias", "PressAlreadySeen", "UnknownPress", "InvalidPressId", "PressIdTableFull" })
        {
            var reply = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
                Mutate("refuse-capture-live-not-running.response.json", root =>
                {
                    root["requestId"] = RequestId;
                    root["resultCode"] = name;
                    root["payload"] = new JsonObject { ["detail"] = WpdCameraAgentProtocolV3.RefusalDetails[name] };
                }),
                RequestId,
                sent,
                hello);
            Check.Equal(name, reply.Refusal!.ResultCode);
        }

        // What was sent is checked as well: a press with no fields, or with the fields of another press, is a fault of the caller.
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Answer(), RequestId, sent with { CameraAlias = null }, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Answer(), RequestId, sent with { SeenSerial = null }, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Answer(), RequestId, sent with { SeenSerial = -1 }, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Answer(), RequestId, sent with { CameraAlias = "cam-a" }, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Answer(), RequestId, sent with { SeenHoldSerial = 1 }, hello));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(
            Answer(), RequestId, sent with { Direction = WpdV3StepDirection.Left }, hello));
        return Task.CompletedTask;
    }

    // ---- the answer -----------------------------------------------------------------------------------

    public static Task OneCameraAnswerIsReadAsTheAgentSaidItAsync()
    {
        var reply = ReadOneCameraAnswer(OneCameraAnswer(OneCameraPayload()));
        Check.True(reply.Succeeded, "The answer is read as an acceptance.");
        var answer = reply.Value!;
        Check.SequenceEqual(Registered, answer.Buttons.Select(button => button.Alias));
        Check.Equal("Placeholder button that shoots CAM-A only", answer.Buttons[0].Button);
        Check.Equal("Placeholder button that shoots CAM-B only", answer.Buttons[1].Button);
        Check.True(answer.Buttons[0].CaptureAllowed && answer.Buttons[0].CaptureReason.Length == 0, "A capture that is allowed has no reason.");
        Check.True(!answer.Buttons[1].CaptureAllowed && answer.Buttons[1].CaptureReason == OneCameraReason, "A capture that is not allowed has its reason.");

        // Every camera allowed, or every camera not allowed, is an answer too.
        var allAllowed = OneCameraPayload();
        allAllowed["cameras"]![1] = OneCameraButtonJson("CAM-B");
        Check.True(ReadOneCameraAnswer(OneCameraAnswer(allAllowed)).Value!.Buttons.All(button => button.CaptureAllowed), "Every capture allowed is read.");
        var noneAllowed = OneCameraPayload();
        noneAllowed["cameras"]![0] = OneCameraButtonJson("CAM-A", allowed: false, reason: OneCameraReason);
        Check.True(ReadOneCameraAnswer(OneCameraAnswer(noneAllowed)).Value!.Buttons.All(button => !button.CaptureAllowed), "Every capture not allowed is read.");

        // A reason of 512 bytes is the longest. The letter is not a hex digit: a run of 32 hex digits is an identifier, never a sentence.
        var longest = OneCameraPayload();
        longest["cameras"]![1] = OneCameraButtonJson("CAM-B", allowed: false, reason: new string('z', 512));
        Check.True(ReadOneCameraAnswer(OneCameraAnswer(longest)).Succeeded, "A reason of the byte limit is read.");

        // A camera may be left out; the cameras that are listed stay in the order of hello.
        var subset = OneCameraPayload();
        subset["cameras"]!.AsArray().RemoveAt(0);
        Check.SequenceEqual(new[] { "CAM-B" }, ReadOneCameraAnswer(OneCameraAnswer(subset)).Value!.Buttons.Select(button => button.Alias));

        // A button may name its camera more than once, and anywhere in the sentence.
        var twice = OneCameraPayload();
        twice["cameras"]![0]!["button"] = "CAM-A: shoot CAM-A only";
        Check.True(ReadOneCameraAnswer(OneCameraAnswer(twice)).Succeeded, "A button that names its camera twice is read.");

        // An Agent without the part refuses the operation; the refusal is returned, not thrown.
        var unsupported = ReadOneCameraAnswer(Mutate("one-camera-unsupported.response.json", root => root["requestId"] = OneCameraRequestId));
        Check.True(!unsupported.Succeeded && unsupported.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the part refuses it as unknown.");

        // It is the answer of its own request and its own operation, and the aliases it is read against are hello's.
        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializeOneCameraCaptureResponse(OneCameraAnswer(OneCameraPayload()), "wd-8399", Registered));
        Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaResponse(OneCameraAnswer(OneCameraPayload()), OneCameraRequestId, Registered));
        Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeCalibrationResponse(OneCameraAnswer(OneCameraPayload()), OneCameraRequestId));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializeOneCameraCaptureResponse(OneCameraAnswer(OneCameraPayload()), OneCameraRequestId, []));
        return Task.CompletedTask;
    }

    public static Task BrokenOneCameraAnswersAreViolationsAsync()
    {
        void Broken(string name, Action<JsonObject> edit)
        {
            var payload = OneCameraPayload();
            edit(payload);
            try
            {
                Check.Throws<HardwareProtocolViolationException>(() => ReadOneCameraAnswer(OneCameraAnswer(payload)));
            }
            catch (InvalidOperationException exception)
            {
                throw new InvalidOperationException($"{name}: {exception.Message}", exception);
            }
        }

        JsonObject ButtonOf(JsonObject payload, int index) => payload["cameras"]![index]!.AsObject();
        Broken("a field added to the payload", payload => payload["extra"] = 1);
        Broken("a field missing from the payload", payload => payload.Remove("cameras"));
        Broken("a camera list that is not a list", payload => payload["cameras"] = new JsonObject());
        Broken("no camera", payload => payload["cameras"] = new JsonArray());
        Broken("a camera too many", payload => payload["cameras"]!.AsArray().Add(OneCameraButtonJson("CAM-C")));
        Broken("cameras in another order", payload =>
        {
            ButtonOf(payload, 0)["alias"] = "CAM-B";
            ButtonOf(payload, 0)["button"] = "Placeholder button that shoots CAM-B only";
            ButtonOf(payload, 1)["alias"] = "CAM-A";
            ButtonOf(payload, 1)["button"] = "Placeholder button that shoots CAM-A only";
        });
        Broken("a camera twice", payload =>
        {
            ButtonOf(payload, 1)["alias"] = "CAM-A";
            ButtonOf(payload, 1)["button"] = "Placeholder button that shoots CAM-A only";
        });
        Broken("a camera that is not registered", payload =>
        {
            ButtonOf(payload, 1)["alias"] = "CAM-Z";
            ButtonOf(payload, 1)["button"] = "Placeholder button that shoots CAM-Z only";
        });
        Broken("an alias that is not a string", payload => ButtonOf(payload, 0)["alias"] = 1);
        Broken("a field added to a button", payload => ButtonOf(payload, 0)["extra"] = 1);
        Broken("an allowed flag in a button", payload => ButtonOf(payload, 0)["allowed"] = true);
        Broken("a field missing from a button", payload => ButtonOf(payload, 0).Remove("button"));
        Broken("a button that is not a string", payload => ButtonOf(payload, 0)["button"] = 5);
        Broken("an empty button", payload => ButtonOf(payload, 0)["button"] = string.Empty);
        Broken("a button that names no camera", payload => ButtonOf(payload, 0)["button"] = "Placeholder button that shoots one camera");
        Broken("a button that names another camera", payload => ButtonOf(payload, 0)["button"] = "Placeholder button that shoots CAM-B only");
        Broken("a button that names two cameras", payload => ButtonOf(payload, 0)["button"] = "Placeholder button for CAM-A and CAM-B");
        Broken("a button in lower case", payload => ButtonOf(payload, 0)["button"] = "Placeholder button that shoots cam-a only");
        Broken("a button with a time", payload => ButtonOf(payload, 0)["button"] = "Placeholder button for CAM-A at 10:25");
        Broken("a button with a date", payload => ButtonOf(payload, 0)["button"] = "Placeholder button for CAM-A on 2026-12-09");
        Broken("a button with a run id", payload => ButtonOf(payload, 0)["button"] = "Placeholder button for CAM-A from run-12-3");
        Broken("a button of 513 bytes", payload => ButtonOf(payload, 0)["button"] = "CAM-A" + new string('z', 508));
        Broken("a camera without its capture", payload => ButtonOf(payload, 0).Remove("capture"));
        Broken("a capture that is not an object", payload => ButtonOf(payload, 0)["capture"] = true);
        Broken("a field added to a capture", payload => ButtonOf(payload, 0)["capture"]!["extra"] = 1);
        Broken("a capture without allowed", payload => ButtonOf(payload, 0)["capture"]!.AsObject().Remove("allowed"));
        Broken("a capture without reason", payload => ButtonOf(payload, 0)["capture"]!.AsObject().Remove("reason"));
        Broken("an allowed that is not a boolean", payload => ButtonOf(payload, 0)["capture"]!["allowed"] = 1);
        Broken("a reason that is not a string", payload => ButtonOf(payload, 0)["capture"]!["reason"] = null);
        Broken("a capture that is allowed and has a reason", payload => ButtonOf(payload, 0)["capture"]!["reason"] = OneCameraReason);
        Broken("a capture that is not allowed and has no reason", payload => ButtonOf(payload, 1)["capture"]!["reason"] = string.Empty);
        Broken("a reason that names a camera", payload => ButtonOf(payload, 1)["capture"]!["reason"] = "Placeholder reason about CAM-A");
        Broken("a reason that names a camera in another case", payload => ButtonOf(payload, 1)["capture"]!["reason"] = "Placeholder reason about cam-b");
        Broken("a reason with a time", payload => ButtonOf(payload, 1)["capture"]!["reason"] = "Placeholder reason since 10:25");
        Broken("a reason with a date", payload => ButtonOf(payload, 1)["capture"]!["reason"] = "Placeholder reason since 2026-12-09");
        Broken("a reason with a run id", payload => ButtonOf(payload, 1)["capture"]!["reason"] = "Placeholder reason of run-12-3");
        Broken("a reason of 513 bytes", payload => ButtonOf(payload, 1)["capture"]!["reason"] = new string('z', 513));
        return Task.CompletedTask;
    }

    // The names in a button are counted at every start position, so names that overlap (CAM-CAM-A) are both counted. The table is the same
    // as the one in the C++ codec's test (CheckOneCameraAnswer); only ASCII letters make a name, so characters that fold to an ASCII
    // letter in another alphabet (U+212A, U+017F) are not part of one. Three cameras are registered so that CAM-C has a button.
    public static Task OneCameraButtonNamesAreCountedAtEveryPositionAsync()
    {
        string[] three = ["CAM-A", "CAM-B", "CAM-C"];
        (string Alias, string Button, bool Accepted)[] names =
        [
            ("CAM-C", "Placeholder CAM-CAM-A", false),
            ("CAM-A", "Placeholder CAM-CAM-A", false),
            ("CAM-C", "Placeholder cam-c only", false),
            ("CAM-C", "Placeholder CAM-c only", false),
            ("CAM-C", "Placeholder CAM- only", false),
            ("CAM-C", "Placeholder CAM-7 only", false),
            ("CAM-C", "Placeholder CAM-\u212A only", false),
            ("CAM-C", "Placeholder CAM-\u017F only", false),
            ("CAM-C", "Placeholder CAM-A CAM-C", false),
            ("CAM-C", "Placeholder CAM-CAM-C", true),
            ("CAM-C", "Placeholder CAM-C CAM-7", true),
            ("CAM-C", "Placeholder CAM-C and CAM-", true),
            ("CAM-C", "Placeholder CAM-C CAM-\u212A", true),
            ("CAM-C", "Placeholder CAM-\u017F CAM-C", true),
            ("CAM-C", "Placeholder \u212ACAM-C\u017F", true),
            ("CAM-C", "CAM-C", true),
        ];

        foreach (var (alias, button, accepted) in names)
        {
            var payload = new JsonObject { ["cameras"] = new JsonArray(OneCameraButtonJson(alias, button)) };
            try
            {
                if (accepted)
                {
                    var reply = WpdCameraAgentProtocolV3Codec.DeserializeOneCameraCaptureResponse(OneCameraAnswer(payload), OneCameraRequestId, three);
                    Check.True(reply.Succeeded && reply.Value!.Buttons.Count == 1 && reply.Value.Buttons[0].Button == button, "The button is read.");
                }
                else
                {
                    Check.Throws<HardwareProtocolViolationException>(() =>
                        WpdCameraAgentProtocolV3Codec.DeserializeOneCameraCaptureResponse(OneCameraAnswer(payload), OneCameraRequestId, three));
                }
            }
            catch (Exception exception) when (exception is InvalidOperationException or HardwareProtocolViolationException)
            {
                throw new InvalidOperationException($"{alias} with '{button}' (accepted: {accepted}): {exception.Message}", exception);
            }
        }

        return Task.CompletedTask;
    }

    // ---- the result -----------------------------------------------------------------------------------

    private static WpdV3Reply<WpdV3StateResult> ReadStateAnswer(string json) =>
        WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(json, RequestIdOf("state.request.json"), Registered);

    private static WpdV3CaptureResult ReadOneCameraResult(string file) => ReadStateAnswer(Read(file)).Value!.Capture.Result!;

    // The three results of one camera: a saved original of either camera, and a capture that was not saved.
    public static Task OneCameraResultsAreReadAsTheAgentSaidThemAsync()
    {
        var savedA = ReadOneCameraResult("one-camera-state-saved.response.json");
        Check.Equal("CAM-A", savedA.OneCamera!);
        Check.Equal(WpdV3ResultKind.OriginalsOnly, savedA.Kind);
        Check.True(savedA.Images.Count == 1 && savedA.Images[0].Role == WpdV3ImageRole.Original && savedA.Images[0].CameraAlias == "CAM-A", "A saved result holds the original of its camera.");
        Check.SequenceEqual(new[] { WpdV3Choice.Retake }, savedA.Choices);
        Check.True(savedA.Warnings.Count == 0 && savedA.SeamColumn is null && savedA.Record.Gate is null && savedA.Record.Tolerance is null, "A result of one camera has no composite field.");
        Check.True(savedA.Rows.Any(row => row.Kind == "noComposite"), "The row kind noComposite is read.");

        var savedB = ReadOneCameraResult("one-camera-state-saved-camera-b.response.json");
        Check.True(savedB.OneCamera == "CAM-B" && savedB.Images.Count == 1 && savedB.Images[0].CameraAlias == "CAM-B", "A saved result of the other camera is read.");

        var notSaved = ReadOneCameraResult("one-camera-state-not-saved.response.json");
        Check.True(notSaved.OneCamera == "CAM-A" && notSaved.Kind == WpdV3ResultKind.None && notSaved.Images.Count == 0, "A capture that was not saved is a result of kind none without an image.");
        Check.SequenceEqual(new[] { WpdV3Choice.Retake }, notSaved.Choices);
        return Task.CompletedTask;
    }

    // Every way a result of one camera can break its rules is a violation, one by one.
    public static Task BrokenOneCameraResultsAreViolationsAsync()
    {
        foreach (var file in new[]
        {
            "one-camera-state-invalid-output-choice.response.json",
            "one-camera-state-invalid-calibrate-choice.response.json",
            "one-camera-state-invalid-two-originals.response.json",
            "one-camera-state-invalid-other-camera-original.response.json",
            "one-camera-state-invalid-unregistered-camera.response.json",
            "one-camera-state-invalid-seam-column.response.json",
            "one-camera-state-invalid-none-with-image.response.json",
            "one-camera-state-invalid-originals-only-without-image.response.json",
            "one-camera-state-invalid-photo-correction.response.json",
            "one-camera-state-invalid-composite-kind.response.json",
        })
        {
            Check.Throws<HardwareProtocolViolationException>(() => ReadStateAnswer(Read(file)));
        }

        void Broken(string sample, string name, Action<JsonObject> edit)
        {
            var json = Mutate(sample, root => edit(root["payload"]!["capture"]!["result"]!.AsObject()));
            try
            {
                Check.Throws<HardwareProtocolViolationException>(() => ReadStateAnswer(json));
            }
            catch (InvalidOperationException exception)
            {
                throw new InvalidOperationException($"{name}: {exception.Message}", exception);
            }
        }

        const string Saved = "one-camera-state-saved.response.json";
        const string NotSaved = "one-camera-state-not-saved.response.json";
        Broken(Saved, "oneCamera is a number", result => result["oneCamera"] = 1);
        Broken(Saved, "oneCamera is null", result => result["oneCamera"] = null);
        Broken(Saved, "oneCamera is empty", result => result["oneCamera"] = string.Empty);
        Broken(Saved, "oneCamera is in lower case", result => result["oneCamera"] = "cam-a");
        Broken(Saved, "oneCamera is not registered", result => result["oneCamera"] = "CAM-Z");
        Broken(Saved, "oneCamera is not the camera of the original", result => result["oneCamera"] = "CAM-B");
        Broken(Saved, "another field in the result", result => result["extra"] = 1);
        Broken(Saved, "no images field", result => result.Remove("images"));
        Broken(Saved, "no seamColumn field", result => result.Remove("seamColumn"));
        Broken(Saved, "no retake choice", result => result["choices"] = new JsonArray());
        Broken(Saved, "a warning", result => result["warnings"] = new JsonArray(new JsonObject { ["code"] = "seam-displacement", ["text"] = "Placeholder warning" }));
        Broken(Saved, "a decision of a composite", result => result["record"]!["decision"] = "accepted");
        Broken(Saved, "a gate", result => result["record"]!["gate"] = new JsonObject { ["maxPx"] = 0.5, ["linePx"] = 1.0 });
        Broken(Saved, "a tolerance", result => result["record"]!["tolerance"] = new JsonObject { ["px"] = 1.0, ["source"] = "condition" });
        Broken(Saved, "an over line mark", result => result["record"]!["overLine"] = true);
        // The rules of one camera that the general rules of a result have no row for: only the rule of one camera refuses them.
        Broken(Saved, "a calibrate choice", result => result["choices"] = new JsonArray("retake", "calibrate"));
        Broken(Saved, "a photo correction", result => result["record"]!["photoCorrection"] = "corrected");
        Broken(Saved, "a composite image", result => result["images"] = new JsonArray(new JsonObject
        {
            ["role"] = "composite",
            ["cameraAlias"] = null,
            ["sha256"] = new string('a', 64),
            ["bytes"] = 100,
        }));
        Broken(NotSaved, "a result that was not saved with the original", result => result["images"] = Node(Saved)["payload"]!["capture"]!["result"]!["images"]!.DeepClone());
        Broken(NotSaved, "a result that was not saved with the kind of a saved one", result => result["kind"] = "originalsOnly");
        Broken(NotSaved, "a result that was not saved that is a composite", result => result["kind"] = "composite");
        // A composite is read as it was; the same composite that names a camera is refused by the rule of one camera alone.
        var composite = Mutate("state-capture-composite-warning.response.json", root => Put(root, "capture.result.oneCamera", "CAM-A"));
        Check.Throws<HardwareProtocolViolationException>(() => ReadStateAnswer(composite));
        return Task.CompletedTask;
    }

    // A result without the field is the one it always was: the same fields, the same rules and no word of the new field.
    public static Task ResultsWithoutTheOneCameraFieldAreAsTheyWereAsync()
    {
        foreach (var file in new[]
        {
            "state-capture-originals-only.response.json",
            "state-capture-no-condition.response.json",
            "state-capture-composite-warning.response.json",
        })
        {
            var result = ReadOneCameraResult(file);
            Check.True(result.OneCamera is null, $"{file}: a result of a pair has no camera.");
            Check.False(Read(file).Contains("oneCamera", StringComparison.Ordinal), $"{file}: the sample does not name the field.");
        }

        // An originals-only result of a pair holds both originals, and may offer calibrate where it did.
        var both = ReadOneCameraResult("state-capture-originals-only.response.json");
        Check.True(both.Kind == WpdV3ResultKind.OriginalsOnly && both.Images.Count == 2, "An originals-only result of a pair holds both originals.");
        var noCondition = ReadOneCameraResult("state-capture-no-condition.response.json");
        Check.True(noCondition.Kind == WpdV3ResultKind.OriginalsOnly && noCondition.Choices.Contains(WpdV3Choice.Calibrate), "An originals-only result of a pair may offer calibrate.");

        // The rules of a result of a pair are not loosened.
        Violates("InvalidPayload", () => ReadStateAnswer(Mutate("state-capture-originals-only.response.json", root =>
            Put(root, "capture.result.choices", new JsonArray("retake", "output")))));
        Violates("InvalidPayload", () => ReadStateAnswer(Mutate("state-capture-originals-only.response.json", root =>
            Put(root, "capture.result.seamColumn", 16))));

        // The field is the only addition: an unknown field is still refused.
        Check.Throws<HardwareProtocolViolationException>(() => ReadStateAnswer(Mutate("state-capture-originals-only.response.json", root =>
            Put(root, "capture.result.oneCameras", "CAM-A"))));
        return Task.CompletedTask;
    }

    // ---- the samples ----------------------------------------------------------------------------------

    // The press that the client could have written from the payload of a sample: null when the payload has a field the press does not
    // have (the client has no way to write it), or when a field is missing or of another type.
    private static (string Alias, int SeenSerial)? OneCameraPressOfSample(JsonObject payload)
    {
        if (payload.Any(field => field.Key is not ("press" or "pressId" or "cameraAlias" or "seenSerial")))
        {
            return null;
        }

        if (payload["cameraAlias"] is not JsonValue alias || !alias.TryGetValue<string>(out var cameraAlias) ||
            payload["seenSerial"] is not JsonValue serial || !serial.TryGetValue<int>(out var seenSerial))
        {
            return null;
        }

        return (cameraAlias, seenSerial);
    }

    private static bool ClientWritesCaptureOnePress(string requestId, string pressId, (string Alias, int SeenSerial)? press)
    {
        if (press is null)
        {
            return false;
        }

        try
        {
            _ = WpdCameraAgentProtocolV3Codec.CreateCaptureOnePressRequest(requestId, pressId, press.Value.Alias, press.Value.SeenSerial, Registered);
            return true;
        }
        catch (HardwareProtocolViolationException)
        {
            return false;
        }
    }

    // The section `oneCamera` of the index: the tables, then every sample read (the answers and the states) or written and read (the
    // presses) by the codec. An Agent without the part refuses the operation as unknown and the press as an unknown press. Both ends
    // read the same section: the C++ codec's tests judge the same samples.
    public static Task OneCameraSamplesAreReadAndWrittenAsync()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var section = document.RootElement.GetProperty("oneCamera");
        Check.Equal(WpdCameraAgentProtocolV3.Operations.OneCameraCapture, section.GetProperty("operation").GetString()!);
        Check.Equal(WpdCameraAgentProtocolV3.ResultCodes.OneCameraCapture, section.GetProperty("resultCode").GetString()!);
        Check.Equal(WpdCameraAgentProtocolV3.PressNames.CaptureOne, section.GetProperty("press").GetString()!);
        Check.Equal("oneCamera", section.GetProperty("resultField").GetString()!);
        Check.Equal("noComposite", section.GetProperty("resultRowKind").GetString()!);
        var ownCodes = WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.CaptureOne];
        Check.SequenceEqual(ownCodes, IndexList(section, "pressNotAllowedCodes"));
        var limits = section.GetProperty("limits");
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCameraCount, limits.GetProperty("maxCameras").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumFrameDimension, limits.GetProperty("maxFrameDimension").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCounter, limits.GetProperty("maxCounter").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumTextBytes, limits.GetProperty("maxTextBytes").GetInt32());

        // The fixed tables and the counts of the cases are the ones before.
        Check.Equal(80, LoadCases().Count());
        Check.False(LoadCases().Any(sample => sample.Id.StartsWith("one-camera", StringComparison.Ordinal)), "The one-camera samples are not among the counted cases.");
        Check.False(IndexList(document.RootElement, "presses").Contains(WpdCameraAgentProtocolV3.PressNames.CaptureOne), "The press table of hello does not hold CaptureOne.");

        // Every one-camera file of the folder is listed once, and every listed file is there.
        // A state sample reads the state request of the cases (state.request.json): it is a file of the folder that is not a
        // one-camera file, and it must be there.
        var listed = new SortedSet<string>(StringComparer.Ordinal) { "one-camera.request.json" };
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            foreach (var field in new[] { "request", "response" })
            {
                var name = item.GetProperty(field).GetString()!;
                if (name.StartsWith("one-camera", StringComparison.Ordinal))
                {
                    listed.Add(name);
                }
                else
                {
                    Check.True(File.Exists(Path.Combine(FixtureDirectory, name)), $"{name}: a listed file that is not a one-camera file is in the folder.");
                }
            }
        }

        var inFolder = new SortedSet<string>(
            Directory.EnumerateFiles(FixtureDirectory, "one-camera*").Select(path => Path.GetFileName(path)!), StringComparer.Ordinal);
        Check.SequenceEqual(inFolder, listed);

        var hello = Hello();
        var ids = new HashSet<string>();
        var codes = new HashSet<string>();
        var refusalResults = new HashSet<string>();
        int answers = 0, answerViolations = 0, readRefusals = 0, pressAccepts = 0, pressRefusals = 0, states = 0, stateViolations = 0;
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            var id = item.GetProperty("id").GetString()!;
            Check.True(ids.Add(id), $"{id}: the id of a sample is its own.");
            var kind = item.GetProperty("kind").GetString()!;
            var resultCode = item.GetProperty("resultCode").GetString()!;
            var operation = item.GetProperty("operation").GetString()!;
            var requestFile = item.GetProperty("request").GetString()!;
            var responseFile = item.GetProperty("response").GetString()!;
            var requestId = RequestIdOf(requestFile);
            var answer = Read(responseFile);
            Check.Equal(requestId, Node(responseFile)["requestId"]!.GetValue<string>());

            if (operation == "state")
            {
                // A result of one camera is read by the state reader, and a violation is refused there.
                if (kind == "violation")
                {
                    stateViolations++;
                    Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(answer, requestId, Registered));
                    continue;
                }

                states++;
                var result = WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(answer, requestId, Registered).Value!.Capture.Result!;
                var written = Node(responseFile)["payload"]!["capture"]!["result"]!.AsObject();
                Check.Equal(written["oneCamera"]!.GetValue<string>(), result.OneCamera!);
                Check.Equal(written["images"]!.AsArray().Count, result.Images.Count);
                continue;
            }

            if (operation == "oneCameraCapture")
            {
                // The operation has no field: the request is the one the client writes, and a request with a field is not.
                if (id == "one-camera-extra-field")
                {
                    Check.False(Compact(Read(requestFile)).Contains("\"payload\":{}", StringComparison.Ordinal), "The extra field is in the request.");
                }
                else
                {
                    Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateOneCameraCaptureRequest(requestId));
                }

                if (kind == "violation")
                {
                    answerViolations++;
                    Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeOneCameraCaptureResponse(answer, requestId, Registered));
                    continue;
                }

                var reply = WpdCameraAgentProtocolV3Codec.DeserializeOneCameraCaptureResponse(answer, requestId, Registered);
                Check.True(reply.Succeeded == (kind == "accept"), $"{id}: read as an {(kind == "accept" ? "acceptance" : "refusal")}.");
                if (kind != "accept")
                {
                    Check.Equal(resultCode, reply.Refusal!.ResultCode);
                    Check.True(reply.Refusal.Code is null && reply.Refusal.Text is null, $"{id}: the refusal of the read carries no code or sentence.");
                    refusalResults.Add(resultCode);
                    readRefusals++;
                    continue;
                }

                answers++;
                var buttons = Node(responseFile)["payload"]!["cameras"]!.AsArray();
                Check.Equal(buttons.Count, reply.Value!.Buttons.Count);
                for (var index = 0; index < buttons.Count; index++)
                {
                    Check.Equal(buttons[index]!["alias"]!.GetValue<string>(), reply.Value.Buttons[index].Alias);
                    Check.Equal(buttons[index]!["button"]!.GetValue<string>(), reply.Value.Buttons[index].Button);
                    Check.Equal(buttons[index]!["capture"]!["allowed"]!.GetValue<bool>(), reply.Value.Buttons[index].CaptureAllowed);
                    Check.Equal(buttons[index]!["capture"]!["reason"]!.GetValue<string>(), reply.Value.Buttons[index].CaptureReason);
                }

                // The answer is not the answer of another request or of another operation.
                Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeOneCameraCaptureResponse(answer, "wd-8399", Registered));
                Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(answer, requestId));
                continue;
            }

            // A press. A request that the client can write is written byte for byte; one that it refuses to write (a number out of its
            // range, a camera that is not registered, a press ID that is not one, a field that is missing) is read from the other end: the
            // answer is a refusal of the form of the request.
            var payload = Node(requestFile)["payload"]!.AsObject();
            var pressId = payload["pressId"]!.GetValue<string>();
            var press = OneCameraPressOfSample(payload);
            var canWrite = ClientWritesCaptureOnePress(requestId, pressId, press);
            var sent = new WpdV3PressResult
            {
                Press = WpdV3Press.CaptureOne,
                PressId = canWrite ? pressId : new string('d', 32),
                CameraAlias = canWrite ? press!.Value.Alias : "CAM-A",
                SeenSerial = canWrite ? press!.Value.SeenSerial : 3,
            };
            if (canWrite)
            {
                Check.Equal(
                    Compact(Read(requestFile)),
                    WpdCameraAgentProtocolV3Codec.CreateCaptureOnePressRequest(requestId, pressId, press!.Value.Alias, press.Value.SeenSerial, Registered));
            }
            else
            {
                Check.True(kind == "refuse" && resultCode is "UnexpectedField" or "InvalidFieldType" or "UnknownPress" or "InvalidPressId" or "UnknownCameraAlias",
                    $"{id}: a request that the client does not write is refused by its form.");
                if (press is not null)
                {
                    // The client refuses the fields, or the press id, with the code that the Agent answers.
                    var idToWrite = resultCode == "InvalidPressId" ? pressId : new string('d', 32);
                    Violates(resultCode, () => WpdCameraAgentProtocolV3Codec.CreateCaptureOnePressRequest(requestId, idToWrite, press.Value.Alias, press.Value.SeenSerial, Registered));
                }
            }

            var pressReply = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(answer, requestId, sent, hello);
            Check.True(pressReply.Succeeded == (kind == "accept"), $"{id}: read as an {(kind == "accept" ? "acceptance" : "refusal")}.");
            if (kind == "accept")
            {
                pressAccepts++;
                Check.True(pressReply.Value!.CameraAlias == press!.Value.Alias && pressReply.Value.SeenSerial == press.Value.SeenSerial, $"{id}: the acceptance repeats the press.");
                continue;
            }

            pressRefusals++;
            refusalResults.Add(resultCode);
            Check.Equal(resultCode, pressReply.Refusal!.ResultCode);
            if (resultCode == "PressNotAllowed")
            {
                var code = item.GetProperty("code").GetString()!;
                Check.Equal(code, pressReply.Refusal.Code!);
                Check.True(ownCodes.Contains(code), $"{id}: the code is one of the seven of the press.");
                Check.Equal(hello.PressRefusals.Single(row => row.Code == code).Text, pressReply.Refusal.Text!);
                codes.Add(code);
            }
            else
            {
                Check.True(pressReply.Refusal.Code is null, $"{id}: only PressNotAllowed has a code.");
            }
        }

        Check.Equal(3, answers);
        Check.Equal(17, answerViolations);
        Check.Equal(2, readRefusals);
        Check.Equal(2, pressAccepts);
        Check.Equal(16, pressRefusals);
        Check.Equal(3, states);
        Check.Equal(10, stateViolations);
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

    // The sources of the capture of one camera hold no sentence of the refusal table and no Japanese character: the sentences are the Agent's.
    public static Task TheOneCameraSourcesHoldNoSentenceAsync()
    {
        var hello = Hello();
        foreach (var fileName in new[] { "WpdCameraAgentOneCameraV3.cs", "WpdCameraAgentProtocolV3OneCamera.cs" })
        {
            AssertSourceHoldsNoSentence(fileName, hello);
        }

        return Task.CompletedTask;
    }
}
