using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The tests of the placement of the two cameras of <c>a0.camera-agent.wpd-dual.v3</c> (#463): the optional read <c>rigLayout</c> and the
/// presses <c>SwapSides</c>, <c>TurnCamera</c> and <c>TurnBoth</c>. The first tests build their answers in code; the sample test reads the
/// manifest <c>rig-layout-index.json</c> of the fixture folder, which the C++ codec's tests read too (the same files, the same codes).
/// The manifest is its own file because the samples of the placement are not among the counted cases of <c>index.json</c>.
/// </summary>
static partial class WpdCameraAgentProtocolV3Tests
{
    private const string RigLayoutRequestId = "wd-9101";

    private static readonly string RigLayoutPressId = string.Concat(Enumerable.Repeat("a7", 16));

    private static JsonObject RigLayoutSideNode(string camera, int turns, string headingWords) => new()
    {
        ["camera"] = camera,
        ["quarterTurns"] = turns,
        ["heading"] = headingWords + ": " + camera,
    };

    private static JsonObject RigLayoutChangeNode(bool allowed, string reason) => new()
    {
        ["allowed"] = allowed,
        ["reason"] = reason,
    };

    /// <summary>The payload of the answer of the sample <c>rig-layout</c>: B on the left, A on the right, not calibrated, the turns not offered.</summary>
    internal static JsonObject RigLayoutPayload() => new()
    {
        ["rigLayoutSerial"] = 3,
        ["left"] = RigLayoutSideNode("CAM-B", 0, "左"),
        ["right"] = RigLayoutSideNode("CAM-A", 0, "右"),
        ["calibrated"] = false,
        ["line"] = "この並び・向きではまだ校正していません。ずれているかもしれません。「設置・校正」で 1 回校正してください",
        ["recordNote"] = string.Empty,
        ["swapSides"] = RigLayoutChangeNode(true, string.Empty),
        ["turn"] = null,
    };

    internal static string RigLayoutAnswer(JsonObject payload, string requestId = RigLayoutRequestId) =>
        Mutate("hello.response.json", root =>
        {
            root["requestId"] = requestId;
            root["resultCode"] = "RigLayout";
            root["payload"] = payload.DeepClone();
        });

    private static WpdV3Reply<WpdV3RigLayout> ReadRigLayoutAnswer(string json) =>
        WpdCameraAgentProtocolV3Codec.DeserializeRigLayoutResponse(json, RigLayoutRequestId, Registered);

    private static string RigLayoutPressAccepted(JsonObject payload, string requestId = "wd-9201") =>
        Mutate("press-start.response.json", root =>
        {
            root["requestId"] = requestId;
            root["payload"] = payload;
        });

    private static WpdV3PressResult RigLayoutSwapSent(int serial = 3) => new()
    {
        Press = WpdV3Press.SwapSides,
        PressId = RigLayoutPressId,
        SwapSides = new WpdV3SwapSidesPress { SeenRigLayoutSerial = serial },
    };

    private static WpdV3PressResult RigLayoutTurnCameraSent(WpdV3TurnDirection direction = WpdV3TurnDirection.Clockwise) => new()
    {
        Press = WpdV3Press.TurnCamera,
        PressId = RigLayoutPressId,
        TurnCamera = new WpdV3TurnCameraPress { SeenRigLayoutSerial = 3, CameraAlias = "CAM-B", Direction = direction },
    };

    private static WpdV3PressResult RigLayoutTurnBothSent(WpdV3TurnDirection direction = WpdV3TurnDirection.Counterclockwise) => new()
    {
        Press = WpdV3Press.TurnBoth,
        PressId = RigLayoutPressId,
        TurnBoth = new WpdV3TurnBothPress { SeenRigLayoutSerial = 3, Direction = direction },
    };

    private static WpdV3Reply<WpdV3PressResult> ReadRigLayoutPressAnswer(string json, WpdV3PressResult sent, string requestId = "wd-9201") =>
        WpdCameraAgentProtocolV3Codec.DeserializePressResponse(json, requestId, sent, Hello());

    // ---- the names and the tables ---------------------------------------------------------------------

    public static Task RigLayoutNamesAreTheNamesOfTheAgreementAsync()
    {
        Check.Equal("rigLayout", WpdCameraAgentProtocolV3.Operations.RigLayout);
        Check.Equal("RigLayout", WpdCameraAgentProtocolV3.ResultCodes.RigLayout);
        Check.Equal("SwapSides", WpdCameraAgentProtocolV3.PressNames.SwapSides);
        Check.Equal("TurnCamera", WpdCameraAgentProtocolV3.PressNames.TurnCamera);
        Check.Equal("TurnBoth", WpdCameraAgentProtocolV3.PressNames.TurnBoth);
        Check.SequenceEqual(new[] { "clockwise", "counterclockwise" }, WpdCameraAgentProtocolV3.TurnDirectionNames);
        Check.Equal("左: ", WpdCameraAgentProtocolV3.LeftHeadingPrefix);
        Check.Equal("右: ", WpdCameraAgentProtocolV3.RightHeadingPrefix);

        // The presses come after DismissResult, one after the other, and are outside the fixed table of eleven. They have the codes of the
        // placement and no other, and the table of the codes of PressNotAllowed stays at seventeen: no code is added.
        Check.Equal(WpdV3Press.DismissResult + 1, WpdV3Press.SwapSides);
        Check.Equal(WpdV3Press.SwapSides + 1, WpdV3Press.TurnCamera);
        Check.Equal(WpdV3Press.TurnCamera + 1, WpdV3Press.TurnBoth);
        Check.Equal(11, WpdCameraAgentProtocolV3.PressNames.Required.Count);
        Check.Equal(17, WpdCameraAgentProtocolV3.PressNotAllowedCodes.Count);
        foreach (var press in new[] { "SwapSides", "TurnCamera", "TurnBoth" })
        {
            Check.False(WpdCameraAgentProtocolV3.PressNames.Required.Contains(press), $"{press} is outside the fixed press table.");
            Check.SequenceEqual(
                new[] { "captureRunning", "seenSerialChanged", "settingsWriteHold" },
                WpdCameraAgentProtocolV3.PressCodes[press]);
        }

        // Hello does not name any part of it.
        var hello = Read("hello.response.json");
        foreach (var name in new[] { "rigLayout", "SwapSides", "TurnCamera", "TurnBoth" })
        {
            Check.False(hello.Contains(name, StringComparison.Ordinal), $"hello does not name {name}.");
        }

        Check.False(LoadCases().Any(sample => sample.Id.StartsWith("rig-layout", StringComparison.Ordinal)), "The placement samples are not among the counted cases.");
        return Task.CompletedTask;
    }

    // ---- the read -------------------------------------------------------------------------------------

    public static Task RigLayoutRequestHasAnEmptyPayloadAsync()
    {
        var written = JsonNode.Parse(WpdCameraAgentProtocolV3Codec.CreateRigLayoutRequest(RigLayoutRequestId))!;
        Check.Equal("rigLayout", written["operation"]!.GetValue<string>());
        Check.Equal(0, written["payload"]!.AsObject().Count);
        Check.True(JsonNode.DeepEquals(Node("rig-layout.request.json"), written), "The request is the bytes of the sample.");
        return Task.CompletedTask;
    }

    public static Task RigLayoutAnswerIsReadAsTheAgentSaidItAsync()
    {
        var reply = ReadRigLayoutAnswer(RigLayoutAnswer(RigLayoutPayload()));
        Check.True(reply.Succeeded, "An answer that keeps the rules is read as an acceptance.");
        var layout = reply.Value!;
        Check.Equal(3, layout.RigLayoutSerial);
        Check.Equal("CAM-B", layout.Left.Camera);
        Check.Equal("CAM-A", layout.Right.Camera);
        Check.Equal("左: CAM-B", layout.Left.Heading);
        Check.Equal("右: CAM-A", layout.Right.Heading);
        Check.Equal(0, layout.Left.QuarterTurns);
        Check.False(layout.Calibrated, "The placement was not calibrated.");
        Check.True(layout.Line.Length > 0, "The sentence under the pictures is given.");
        Check.Equal(string.Empty, layout.RecordNote);
        Check.True(layout.SwapSides.Allowed && layout.SwapSides.Reason.Length == 0, "The swap is allowed with no reason.");
        Check.True(layout.Turn is null, "The turns are not offered by an Agent from before stage 2.");

        // The other form of the answer: calibrated, a note about the record, the swap refused with its reason, the turns offered and refused.
        var other = RigLayoutPayload();
        other["rigLayoutSerial"] = int.MaxValue;
        other["left"] = RigLayoutSideNode("CAM-A", 3, "左");
        other["right"] = RigLayoutSideNode("CAM-B", 3, "右");
        other["calibrated"] = true;
        other["line"] = string.Empty;
        other["recordNote"] = "前の並びの記録が読めなかったので、校正の時の並びで始めました";
        other["swapSides"] = RigLayoutChangeNode(false, "撮影・校正・カメラの設定の途中は、入れ替えと回転はできません");
        other["turn"] = RigLayoutChangeNode(false, "撮影・校正・カメラの設定の途中は、入れ替えと回転はできません");
        var second = ReadRigLayoutAnswer(RigLayoutAnswer(other));
        Check.True(second.Succeeded, "A calibrated placement with refused changes is read.");
        Check.Equal(int.MaxValue, second.Value!.RigLayoutSerial);
        Check.Equal(3, second.Value.Left.QuarterTurns);
        Check.True(second.Value.Calibrated && second.Value.Line.Length == 0, "A calibrated placement has no line.");
        Check.True(!second.Value.SwapSides.Allowed && second.Value.SwapSides.Reason.Length > 0, "A refused swap has its reason.");
        Check.True(second.Value.Turn is { Allowed: false }, "A refused turn is read.");
        return Task.CompletedTask;
    }

    public static Task BrokenRigLayoutAnswersAreViolationsAsync()
    {
        foreach (var (name, edit) in RigLayoutBreakages())
        {
            var payload = RigLayoutPayload();
            edit(payload);
            Check.True(
                Throws<HardwareProtocolViolationException>(() => ReadRigLayoutAnswer(RigLayoutAnswer(payload))),
                $"{name}: an answer that breaks one rule is a violation.");
        }

        return BrokenRigLayoutEnvelopeAnswersAreViolations();
    }

    // The ways in which the content of the answer of the sample breaks one rule of the agreement. The strict reader throws on each of them; the
    // reader of the client sets each aside as a read that was not used (#465).
    internal static (string Name, Action<JsonObject> Edit)[] RigLayoutBreakages() =>
        new (string Name, Action<JsonObject> Edit)[]
        {
            ("serial 0", payload => payload["rigLayoutSerial"] = 0),
            ("serial as a string", payload => payload["rigLayoutSerial"] = "3"),
            ("serial with a fraction", payload => payload["rigLayoutSerial"] = 3.5),
            ("one camera on both sides", payload => payload["right"] = RigLayoutSideNode("CAM-B", 0, "右")),
            ("a camera that hello does not list", payload => payload["left"] = RigLayoutSideNode("CAM-C", 0, "左")),
            ("a camera that is not an alias", payload => payload["left"] = RigLayoutSideNode("camera b", 0, "左")),
            ("four quarter turns", payload => payload["left"]!["quarterTurns"] = 4),
            ("minus one quarter turn", payload => payload["left"]!["quarterTurns"] = -1),
            ("quarter turns as a string", payload => payload["left"]!["quarterTurns"] = "0"),
            ("a heading of the other side", payload => payload["left"]!["heading"] = "右: CAM-B"),
            ("a heading without its words", payload => payload["left"]!["heading"] = "CAM-B"),
            ("a side with another member", payload => payload["left"]!["extra"] = 1),
            ("a side without its heading", payload => payload["left"]!.AsObject().Remove("heading")),
            ("calibrated as a string", payload => payload["calibrated"] = "false"),
            ("calibrated with a line", payload => payload["calibrated"] = true),
            ("not calibrated without a line", payload => payload["line"] = string.Empty),
            ("a line that names a camera", payload => payload["line"] = "CAM-A をまだ校正していません"),
            ("a note that names a camera", payload => payload["recordNote"] = "CAM-A の記録が読めませんでした"),
            ("a note that is null", payload => payload["recordNote"] = null),
            ("a reason while allowed", payload => payload["swapSides"] = RigLayoutChangeNode(true, "いま")),
            ("a refusal without a reason", payload => payload["swapSides"] = RigLayoutChangeNode(false, string.Empty)),
            ("a reason that names a camera", payload => payload["swapSides"] = RigLayoutChangeNode(false, "CAM-A は使用中です")),
            ("allowed as a number", payload => payload["swapSides"]!["allowed"] = 1),
            ("a change with another member", payload => payload["swapSides"]!["extra"] = 1),
            ("a turn that is false", payload => payload["turn"] = false),
            ("a turn that is empty", payload => payload["turn"] = new JsonObject()),
            ("a turn with a reason while allowed", payload => payload["turn"] = RigLayoutChangeNode(true, "いま")),
            ("a member that is not documented", payload => payload["extra"] = 1),
            ("a member that is missing", payload => payload.Remove("recordNote")),
            ("a member that is missing: the turn", payload => payload.Remove("turn")),
        };

    private static Task BrokenRigLayoutEnvelopeAnswersAreViolations()
    {
        // The envelope: another success code, an answer for another request, a success that says it failed.
        Check.True(
            Throws<HardwareProtocolViolationException>(() => ReadRigLayoutAnswer(Mutate("hello.response.json", root =>
            {
                root["requestId"] = RigLayoutRequestId;
                root["resultCode"] = "Hello";
                root["payload"] = RigLayoutPayload();
            }))),
            "Another success code is a violation.");
        Check.True(
            Throws<HardwareProtocolViolationException>(() => ReadRigLayoutAnswer(RigLayoutAnswer(RigLayoutPayload(), "wd-9999"))),
            "An answer for another request is a violation.");
        // Without the cameras of hello the cameras are only checked for their shape; the client always gives them.
        var other = RigLayoutPayload();
        other["left"] = RigLayoutSideNode("CAM-C", 0, "左");
        Check.True(
            WpdCameraAgentProtocolV3Codec.DeserializeRigLayoutResponse(RigLayoutAnswer(other), RigLayoutRequestId).Succeeded,
            "Without the cameras of hello a camera of a good shape is read.");
        return Task.CompletedTask;
    }

    // The read that the client uses (#465): a broken content is a refusal that was made here, and everything else is read exactly as the strict
    // reader reads it. The sentence is the rule that was broken and holds no value of the answer.
    public static Task RigLayoutDisplayReadSetsAsideTheContentOfABrokenAnswerAsync()
    {
        static WpdV3Reply<WpdV3RigLayout> ForDisplay(string json, string requestId = RigLayoutRequestId) =>
            WpdCameraAgentProtocolV3Codec.DeserializeRigLayoutResponseForDisplay(json, requestId, Registered);

        foreach (var (name, edit) in RigLayoutBreakages())
        {
            var payload = RigLayoutPayload();
            edit(payload);
            var json = RigLayoutAnswer(payload);
            string? strictMessage = null;
            try
            {
                ReadRigLayoutAnswer(json);
            }
            catch (HardwareProtocolViolationException exception)
            {
                strictMessage = exception.Message;
            }

            Check.True(strictMessage is not null, $"{name}: the strict reader throws.");
            var reply = ForDisplay(json);
            Check.True(
                !reply.Succeeded && reply.Refusal!.ResultCode == WpdCameraAgentProtocolV3Codec.RigLayoutNotUsedResultCode,
                $"{name}: a broken content is a read that was not used.");
            Check.Equal(strictMessage!, reply.Refusal!.Detail);
            Check.True(reply.Refusal.Detail.Length > 0, $"{name}: the rule that was broken is written.");
            Check.False(reply.Refusal.Detail.Contains("CAM-", StringComparison.Ordinal), $"{name}: the sentence holds no camera of the answer.");
        }

        // A refusal that the read does not have, and a success code that is not the read's, are content as well.
        var notARefusalOfTheRead = Mutate("rig-layout-unsupported.response.json", root =>
        {
            root["requestId"] = RigLayoutRequestId;
            root["resultCode"] = "PressNotAllowed";
            root["payload"] = new JsonObject { ["detail"] = WpdCameraAgentProtocolV3.RefusalDetails["PressNotAllowed"] };
        });
        Check.Equal(WpdCameraAgentProtocolV3Codec.RigLayoutNotUsedResultCode, ForDisplay(notARefusalOfTheRead).Refusal!.ResultCode);
        var wrongSuccessCode = Mutate("hello.response.json", root =>
        {
            root["requestId"] = RigLayoutRequestId;
            root["resultCode"] = "Hello";
            root["payload"] = RigLayoutPayload();
        });
        Check.Equal(WpdCameraAgentProtocolV3Codec.RigLayoutNotUsedResultCode, ForDisplay(wrongSuccessCode).Refusal!.ResultCode);

        // A good answer and a refusal that the read has are read as the strict reader reads them.
        var good = ForDisplay(RigLayoutAnswer(RigLayoutPayload()));
        Check.True(good.Succeeded && good.Value!.Left.Camera == "CAM-B" && good.Value.RigLayoutSerial == 3, "A good answer is read.");
        var unsupported = ForDisplay(Mutate("rig-layout-unsupported.response.json", root => root["requestId"] = RigLayoutRequestId));
        Check.True(!unsupported.Succeeded && unsupported.Refusal!.ResultCode == "UnsupportedOperation", "A refusal of the read is handed on as it came.");

        // A fault of the envelope is still a violation.
        Check.True(
            Throws<HardwareProtocolViolationException>(() => ForDisplay(RigLayoutAnswer(RigLayoutPayload(), "wd-9999"))),
            "An answer for another request is a violation.");
        Check.True(Throws<HardwareProtocolViolationException>(() => ForDisplay("{ \"requestId\": ")), "A malformed answer is a violation.");
        Check.True(
            Throws<HardwareProtocolViolationException>(() => ForDisplay(Mutate("rig-layout.response.json", root =>
            {
                root["requestId"] = RigLayoutRequestId;
                root["schemaVersion"] = "a0.camera-agent.wpd-dual.v2";
            }))),
            "An envelope of another version is a violation.");
        return Task.CompletedTask;
    }

    public static Task RigLayoutRefusalsAreTheOnesOfTheOperationAsync()
    {
        // An Agent without the read refuses it as unsupported: a refusal, handed on as it came.
        var unsupported = ReadRigLayoutAnswer(Mutate("rig-layout-unsupported.response.json", root => root["requestId"] = RigLayoutRequestId));
        Check.True(!unsupported.Succeeded && unsupported.Refusal!.ResultCode == "UnsupportedOperation", "UnsupportedOperation is a refusal of the read.");
        Check.Equal(WpdCameraAgentProtocolV3.RefusalDetails["UnsupportedOperation"], unsupported.Refusal!.Detail);

        // The refusals that the read has: the common ones. A code of a press, of a camera or of a direction is not one of them.
        foreach (var code in new[]
        {
            "UnsupportedOperation", "UnexpectedField", "InvalidFieldType", "AgentFailure", "MalformedEnvelope", "RequestTooLarge",
            "WpdDualProtocolRequired", "InvalidRequestId",
        })
        {
            var refused = ReadRigLayoutAnswer(Mutate("rig-layout-unsupported.response.json", root =>
            {
                root["requestId"] = RigLayoutRequestId;
                root["resultCode"] = code;
                root["payload"] = new JsonObject { ["detail"] = WpdCameraAgentProtocolV3.RefusalDetails[code] };
            }));
            Check.True(!refused.Succeeded && refused.Refusal!.ResultCode == code, $"{code} is a refusal of the read.");
        }

        foreach (var code in new[] { "UnknownPress", "PressNotAllowed", "UnknownCameraAlias", "UnknownDirection", "InvalidPressId", "PressAlreadySeen" })
        {
            Check.True(
                Throws<HardwareProtocolViolationException>(() => ReadRigLayoutAnswer(Mutate("rig-layout-unsupported.response.json", root =>
                {
                    root["requestId"] = RigLayoutRequestId;
                    root["resultCode"] = code;
                    root["payload"] = new JsonObject { ["detail"] = WpdCameraAgentProtocolV3.RefusalDetails[code] };
                }))),
                $"{code} is not a refusal of the read.");
        }

        // The sentence of a refusal is the fixed one.
        Check.True(
            Throws<HardwareProtocolViolationException>(() => ReadRigLayoutAnswer(Mutate("rig-layout-unsupported.response.json", root =>
            {
                root["requestId"] = RigLayoutRequestId;
                root["payload"] = new JsonObject { ["detail"] = "this Agent has no layout" };
            }))),
            "A refusal with another sentence is a violation.");
        return Task.CompletedTask;
    }

    // ---- the presses ----------------------------------------------------------------------------------

    public static Task RigLayoutPressRequestsAreWrittenFieldForFieldAsync()
    {
        var swap = JsonNode.Parse(WpdCameraAgentProtocolV3Codec.CreateSwapSidesPressRequest(
            "wd-9201", RigLayoutPressId, new WpdV3SwapSidesPress { SeenRigLayoutSerial = 3 }))!;
        Check.Equal("press", swap["operation"]!.GetValue<string>());
        Check.SequenceEqual(new[] { "press", "pressId", "rigLayoutSerial" }, swap["payload"]!.AsObject().Select(pair => pair.Key));
        Check.True(JsonNode.DeepEquals(Node("swap-sides-press.request.json"), swap), "SwapSides is the bytes of the sample.");

        var turnCamera = JsonNode.Parse(WpdCameraAgentProtocolV3Codec.CreateTurnCameraPressRequest(
            "wd-9301", string.Concat(Enumerable.Repeat("d0", 16)),
            new WpdV3TurnCameraPress { SeenRigLayoutSerial = 3, CameraAlias = "CAM-B", Direction = WpdV3TurnDirection.Clockwise }))!;
        Check.SequenceEqual(
            new[] { "press", "pressId", "rigLayoutSerial", "cameraAlias", "direction" },
            turnCamera["payload"]!.AsObject().Select(pair => pair.Key));
        Check.True(JsonNode.DeepEquals(Node("turn-camera-press.request.json"), turnCamera), "TurnCamera is the bytes of the sample.");

        var turnBoth = JsonNode.Parse(WpdCameraAgentProtocolV3Codec.CreateTurnBothPressRequest(
            "wd-9302", string.Concat(Enumerable.Repeat("e1", 16)),
            new WpdV3TurnBothPress { SeenRigLayoutSerial = 3, Direction = WpdV3TurnDirection.Counterclockwise }))!;
        Check.SequenceEqual(new[] { "press", "pressId", "rigLayoutSerial", "direction" }, turnBoth["payload"]!.AsObject().Select(pair => pair.Key));
        Check.True(JsonNode.DeepEquals(Node("turn-both-press.request.json"), turnBoth), "TurnBoth is the bytes of the sample.");

        // What is refused is refused before anything is written, with the code that the Agent answers.
        foreach (var serial in new[] { 0, -1, int.MinValue })
        {
            Check.ThrowsHardwareProtocol("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateSwapSidesPressRequest(
                "wd-9201", RigLayoutPressId, new WpdV3SwapSidesPress { SeenRigLayoutSerial = serial }));
        }

        Check.ThrowsHardwareProtocol("InvalidPressId", () => WpdCameraAgentProtocolV3Codec.CreateSwapSidesPressRequest(
            "wd-9201", "short", new WpdV3SwapSidesPress { SeenRigLayoutSerial = 3 }));
        Check.ThrowsHardwareProtocol("UnknownCameraAlias", () => WpdCameraAgentProtocolV3Codec.CreateTurnCameraPressRequest(
            "wd-9301", RigLayoutPressId,
            new WpdV3TurnCameraPress { SeenRigLayoutSerial = 3, CameraAlias = "camera b", Direction = WpdV3TurnDirection.Clockwise }));
        Check.ThrowsHardwareProtocol("UnknownDirection", () => WpdCameraAgentProtocolV3Codec.CreateTurnBothPressRequest(
            "wd-9302", RigLayoutPressId, new WpdV3TurnBothPress { SeenRigLayoutSerial = 3, Direction = (WpdV3TurnDirection)7 }));
        Check.True(Throws<ArgumentNullException>(() => WpdCameraAgentProtocolV3Codec.ValidateSwapSidesPress(null!)), "A null press is refused.");
        return Task.CompletedTask;
    }

    public static Task RigLayoutPressAnswersAreReadAgainstThePressThatWasSentAsync()
    {
        // The acceptance repeats the press and says nothing else.
        var accepted = ReadRigLayoutPressAnswer(
            RigLayoutPressAccepted(new JsonObject { ["press"] = "SwapSides", ["pressId"] = RigLayoutPressId, ["rigLayoutSerial"] = 3 }),
            RigLayoutSwapSent());
        Check.True(accepted.Succeeded, "An acceptance that repeats the press is read as one.");
        Check.Equal(WpdV3Press.SwapSides, accepted.Value!.Press);
        Check.Equal(3, accepted.Value.SwapSides!.SeenRigLayoutSerial);

        var echo = () => new JsonObject { ["press"] = "SwapSides", ["pressId"] = RigLayoutPressId, ["rigLayoutSerial"] = 3 };
        var otherSerial = echo();
        otherSerial["rigLayoutSerial"] = 4;
        var otherId = echo();
        otherId["pressId"] = string.Concat(Enumerable.Repeat("c5", 16));
        var otherPress = echo();
        otherPress["press"] = "TurnBoth";
        var extra = echo();
        extra["direction"] = "clockwise";
        var missing = echo();
        missing.Remove("rigLayoutSerial");
        var wrongType = echo();
        wrongType["rigLayoutSerial"] = "3";
        foreach (var (name, payload) in new[]
        {
            ("another serial", otherSerial), ("another press ID", otherId), ("another press", otherPress),
            ("a field added", extra), ("a field missing", missing), ("a serial that is not a number", wrongType),
        })
        {
            Check.True(
                Throws<HardwareProtocolViolationException>(() => ReadRigLayoutPressAnswer(RigLayoutPressAccepted(payload), RigLayoutSwapSent())),
                $"{name}: an acceptance that is not of this press is a violation.");
        }

        // A turn is repeated with its body and its direction.
        var turnCamera = RigLayoutTurnCameraSent();
        var turnEcho = () => new JsonObject
        {
            ["press"] = "TurnCamera",
            ["pressId"] = RigLayoutPressId,
            ["rigLayoutSerial"] = 3,
            ["cameraAlias"] = "CAM-B",
            ["direction"] = "clockwise",
        };
        Check.True(ReadRigLayoutPressAnswer(RigLayoutPressAccepted(turnEcho()), turnCamera).Succeeded, "A turn of a camera is read.");
        var otherCamera = turnEcho();
        otherCamera["cameraAlias"] = "CAM-A";
        var otherDirection = turnEcho();
        otherDirection["direction"] = "counterclockwise";
        var unknownDirection = turnEcho();
        unknownDirection["direction"] = "up";
        var noCamera = turnEcho();
        noCamera.Remove("cameraAlias");
        foreach (var (name, payload) in new[]
        {
            ("another camera", otherCamera), ("another direction", otherDirection), ("an unknown direction", unknownDirection),
            ("a missing camera", noCamera),
        })
        {
            Check.True(
                Throws<HardwareProtocolViolationException>(() => ReadRigLayoutPressAnswer(RigLayoutPressAccepted(payload), turnCamera)),
                $"{name}: an acceptance of a turn that is not the turn sent is a violation.");
        }

        var both = ReadRigLayoutPressAnswer(
            RigLayoutPressAccepted(new JsonObject
            {
                ["press"] = "TurnBoth",
                ["pressId"] = RigLayoutPressId,
                ["rigLayoutSerial"] = 3,
                ["direction"] = "counterclockwise",
            }),
            RigLayoutTurnBothSent());
        Check.True(both.Succeeded && both.Value!.TurnBoth!.Direction == WpdV3TurnDirection.Counterclockwise, "A turn of both cameras is read.");
        return Task.CompletedTask;
    }

    public static Task RigLayoutPressRefusalsAreTheOnesOfThePressAsync()
    {
        // The refusals every press of the placement has. UnknownPress is what an Agent without the part answers.
        foreach (var code in new[]
        {
            "UnknownPress", "InvalidPressId", "PressAlreadySeen", "PressIdTableFull", "UnexpectedField", "InvalidFieldType",
            "UnsupportedOperation", "AgentFailure", "MalformedEnvelope", "RequestTooLarge", "WpdDualProtocolRequired", "InvalidRequestId",
        })
        {
            foreach (var sent in new[] { RigLayoutSwapSent(), RigLayoutTurnCameraSent(), RigLayoutTurnBothSent() })
            {
                var reply = ReadRigLayoutPressAnswer(ResultDismissRefused(code, "wd-9201"), sent);
                Check.True(!reply.Succeeded && reply.Refusal!.ResultCode == code, $"{sent.Press}: {code} is a refusal of the press.");
            }
        }

        // A camera that is not registered is a refusal of TurnCamera only; a direction that is not known is one of the turns only.
        Check.True(
            ReadRigLayoutPressAnswer(ResultDismissRefused("UnknownCameraAlias", "wd-9201"), RigLayoutTurnCameraSent()).Refusal!.ResultCode == "UnknownCameraAlias",
            "UnknownCameraAlias is a refusal of TurnCamera.");
        Check.True(
            Throws<HardwareProtocolViolationException>(() => ReadRigLayoutPressAnswer(ResultDismissRefused("UnknownCameraAlias", "wd-9201"), RigLayoutSwapSent())),
            "UnknownCameraAlias is not a refusal of SwapSides.");
        Check.True(
            Throws<HardwareProtocolViolationException>(() => ReadRigLayoutPressAnswer(ResultDismissRefused("UnknownCameraAlias", "wd-9201"), RigLayoutTurnBothSent())),
            "UnknownCameraAlias is not a refusal of TurnBoth.");
        Check.True(
            ReadRigLayoutPressAnswer(ResultDismissRefused("UnknownDirection", "wd-9201"), RigLayoutTurnBothSent()).Refusal!.ResultCode == "UnknownDirection",
            "UnknownDirection is a refusal of TurnBoth.");
        Check.True(
            Throws<HardwareProtocolViolationException>(() => ReadRigLayoutPressAnswer(ResultDismissRefused("UnknownDirection", "wd-9201"), RigLayoutSwapSent())),
            "UnknownDirection is not a refusal of SwapSides.");

        // PressNotAllowed carries one of the three codes of the placement, and no other.
        foreach (var code in new[] { "captureRunning", "seenSerialChanged", "settingsWriteHold" })
        {
            var refused = ReadRigLayoutPressAnswer(
                Mutate("press-start.response.json", root =>
                {
                    root["requestId"] = "wd-9201";
                    root["success"] = false;
                    root["resultCode"] = "PressNotAllowed";
                    root["payload"] = new JsonObject
                    {
                        ["detail"] = WpdCameraAgentProtocolV3.RefusalDetails["PressNotAllowed"],
                        ["code"] = code,
                    };
                }),
                RigLayoutSwapSent());
            Check.True(!refused.Succeeded && refused.Refusal!.Code == code, $"{code} is a code of SwapSides.");
            Check.Equal(Hello().PressRefusals.Single(row => row.Code == code).Text, refused.Refusal!.Text!);
        }

        foreach (var code in new[] { "liveNotRunning", "cameraHold", "autoAdjustUnavailable", "nonsense" })
        {
            Check.True(
                Throws<HardwareProtocolViolationException>(() => ReadRigLayoutPressAnswer(
                    Mutate("press-start.response.json", root =>
                    {
                        root["requestId"] = "wd-9201";
                        root["success"] = false;
                        root["resultCode"] = "PressNotAllowed";
                        root["payload"] = new JsonObject
                        {
                            ["detail"] = WpdCameraAgentProtocolV3.RefusalDetails["PressNotAllowed"],
                            ["code"] = code,
                        };
                    }),
                    RigLayoutSwapSent())),
                $"{code} is not a code of SwapSides.");
        }

        return Task.CompletedTask;
    }

    // ---- the samples ----------------------------------------------------------------------------------

    /// <summary>
    /// The manifest <c>rig-layout-index.json</c> and the samples it lists: every case is read as the C++ codec reads it, the same codes.
    /// A request that the client refuses to build (a field added or missing, a serial of the wrong type, a camera that is not registered,
    /// a direction that is not a turn) is checked from the other end: the answer the Agent gives to it is read as a refusal.
    /// </summary>
    public static Task RigLayoutSamplesAreReadAsTheFixturesSayAsync()
    {
        var manifest = Node("rig-layout-index.json");
        Check.Equal("wpd-camera-agent-v3-rig-layout", manifest["fixtureSet"]!.GetValue<string>());
        Check.SequenceEqual(Registered, manifest["registeredAliases"]!.AsArray().Select(alias => alias!.GetValue<string>()));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.TurnDirectionNames, manifest["turnDirections"]!.AsArray().Select(name => name!.GetValue<string>()));
        foreach (var (press, codes) in manifest["pressCodes"]!.AsObject())
        {
            Check.SequenceEqual(WpdCameraAgentProtocolV3.PressCodes[press], codes!.AsArray().Select(code => code!.GetValue<string>()));
        }

        var cases = manifest["cases"]!.AsArray().Select(item => item!.AsObject()).ToList();
        Check.True(cases.Count >= 30, "The manifest lists the cases.");
        var listed = new HashSet<string>(StringComparer.Ordinal) { "rig-layout-index.json" };
        foreach (var item in cases)
        {
            listed.Add(item["request"]!.GetValue<string>());
            listed.Add(item["response"]!.GetValue<string>());
        }

        var inFolder = Directory.GetFiles(FixtureDirectory)
            .Select(path => Path.GetFileName(path) ?? string.Empty)
            .Where(name => name.StartsWith("rig-layout", StringComparison.Ordinal) || name.StartsWith("swap-sides", StringComparison.Ordinal) ||
                           name.StartsWith("turn-", StringComparison.Ordinal))
            .ToHashSet(StringComparer.Ordinal);
        Check.True(listed.SetEquals(inFolder), "The samples of the placement are exactly the samples of the manifest.");

        foreach (var item in cases)
        {
            var id = item["id"]!.GetValue<string>();
            var kind = item["kind"]!.GetValue<string>();
            var resultCode = item["resultCode"]!.GetValue<string>();
            var requestFile = item["request"]!.GetValue<string>();
            var responseFile = item["response"]!.GetValue<string>();
            var requestId = RequestIdOf(requestFile);
            var request = Node(requestFile);
            var answer = Read(responseFile);

            if (item["operation"]!.GetValue<string>() == "rigLayout")
            {
                // A request that has no field is the request of the client; one with a field is not written by it.
                if (resultCode != "UnexpectedField")
                {
                    Check.True(
                        JsonNode.DeepEquals(request, JsonNode.Parse(WpdCameraAgentProtocolV3Codec.CreateRigLayoutRequest(requestId))),
                        $"{id}: the request is the client's request.");
                }

                if (kind == "invalid")
                {
                    Check.True(
                        Throws<HardwareProtocolViolationException>(() =>
                            WpdCameraAgentProtocolV3Codec.DeserializeRigLayoutResponse(answer, requestId, Registered)),
                        $"{id}: the reader refuses the answer.");
                    continue;
                }

                var reply = WpdCameraAgentProtocolV3Codec.DeserializeRigLayoutResponse(answer, requestId, Registered);
                if (kind == "accept")
                {
                    Check.True(reply.Succeeded, $"{id}: the answer is read.");
                    var payload = Node(responseFile)["payload"]!;
                    Check.Equal(payload["rigLayoutSerial"]!.GetValue<int>(), reply.Value!.RigLayoutSerial);
                    Check.Equal(payload["left"]!["camera"]!.GetValue<string>(), reply.Value.Left.Camera);
                    Check.Equal(payload["right"]!["quarterTurns"]!.GetValue<int>(), reply.Value.Right.QuarterTurns);
                    Check.Equal(payload["calibrated"]!.GetValue<bool>(), reply.Value.Calibrated);
                    Check.Equal(payload["line"]!.GetValue<string>(), reply.Value.Line);
                    Check.Equal(payload["swapSides"]!["allowed"]!.GetValue<bool>(), reply.Value.SwapSides.Allowed);
                    Check.Equal(payload["turn"] is null, reply.Value.Turn is null);
                    // Every field, as the C++ reader reads the same file (wpd_camera_agent_rig_layout_protocol_tests.cpp).
                    Check.Equal(payload["left"]!["quarterTurns"]!.GetValue<int>(), reply.Value.Left.QuarterTurns);
                    Check.Equal(payload["left"]!["heading"]!.GetValue<string>(), reply.Value.Left.Heading);
                    Check.Equal(payload["right"]!["camera"]!.GetValue<string>(), reply.Value.Right.Camera);
                    Check.Equal(payload["right"]!["heading"]!.GetValue<string>(), reply.Value.Right.Heading);
                    Check.Equal(payload["recordNote"]!.GetValue<string>(), reply.Value.RecordNote);
                    Check.Equal(payload["swapSides"]!["reason"]!.GetValue<string>(), reply.Value.SwapSides.Reason);
                    if (payload["turn"] is JsonObject turn)
                    {
                        Check.Equal(turn["allowed"]!.GetValue<bool>(), reply.Value.Turn!.Allowed);
                        Check.Equal(turn["reason"]!.GetValue<string>(), reply.Value.Turn.Reason);
                    }

                    if (id == "rig-layout-opposite")
                    {
                        // The two bodies turned the opposite ways ([10] of the twelve placements): the counts stay with their sides.
                        Check.True(
                            reply.Value.Left is { Camera: "CAM-B", QuarterTurns: 1, Heading: "左: CAM-B" } &&
                            reply.Value.Right is { Camera: "CAM-A", QuarterTurns: 3, Heading: "右: CAM-A" } &&
                            reply.Value.RigLayoutSerial == 5 && !reply.Value.Calibrated && reply.Value.Line.Length > 0 &&
                            reply.Value.SwapSides.Allowed && reply.Value.Turn is { Allowed: true },
                            "rig-layout-opposite: B on the left by 1, A on the right by 3, not calibrated, both changes allowed.");
                    }
                }
                else
                {
                    Check.True(!reply.Succeeded && reply.Refusal!.ResultCode == resultCode, $"{id}: the refusal is read.");
                }

                continue;
            }

            // A press. The sent press is what the request says when the client could have written it.
            var pressName = item["press"]!.GetValue<string>();
            var sent = TryReadSentRigLayoutPress(request, pressName);
            var written = sent is null ? null : WriteRigLayoutPress(requestId, sent);
            if (sent is not null)
            {
                Check.True(JsonNode.DeepEquals(request, JsonNode.Parse(written!)), $"{id}: the request is the client's request.");
            }

            sent ??= pressName switch
            {
                "SwapSides" => RigLayoutSwapSent(),
                "TurnCamera" => RigLayoutTurnCameraSent(),
                _ => RigLayoutTurnBothSent(),
            };
            if (kind == "accept")
            {
                var reply = ReadRigLayoutPressAnswer(answer, sent, requestId);
                Check.True(reply.Succeeded, $"{id}: the acceptance is read.");
                Check.Equal(sent.Press, reply.Value!.Press);
                continue;
            }

            var refused = ReadRigLayoutPressAnswer(answer, sent, requestId);
            Check.True(!refused.Succeeded && refused.Refusal!.ResultCode == resultCode, $"{id}: the refusal is read.");
            if (item["pressCode"] is { } pressCode)
            {
                Check.Equal(pressCode.GetValue<string>(), refused.Refusal!.Code!);
            }
        }

        return Task.CompletedTask;
    }

    // The sent press that a request file says, or null when the client could not have written that request (a field added or missing, the
    // wrong type, a camera that is not registered, a direction that is not a turn, a serial under 1).
    private static WpdV3PressResult? TryReadSentRigLayoutPress(JsonObject request, string pressName)
    {
        var payload = request["payload"]!.AsObject();
        var expected = pressName switch
        {
            "SwapSides" => new[] { "press", "pressId", "rigLayoutSerial" },
            "TurnCamera" => new[] { "press", "pressId", "rigLayoutSerial", "cameraAlias", "direction" },
            _ => new[] { "press", "pressId", "rigLayoutSerial", "direction" },
        };
        if (!payload.Select(pair => pair.Key).SequenceEqual(expected))
        {
            return null;
        }

        if (payload["rigLayoutSerial"] is not JsonValue serialNode || !serialNode.TryGetValue<int>(out var serial) || serial < 1)
        {
            return null;
        }

        var pressId = payload["pressId"]!.GetValue<string>();
        WpdV3TurnDirection? direction = null;
        if (pressName != "SwapSides")
        {
            var name = payload["direction"]!.GetValue<string>();
            var index = Array.IndexOf(WpdCameraAgentProtocolV3.TurnDirectionNames.ToArray(), name);
            if (index < 0)
            {
                return null;
            }

            direction = (WpdV3TurnDirection)index;
        }

        switch (pressName)
        {
            case "SwapSides":
                return new WpdV3PressResult
                {
                    Press = WpdV3Press.SwapSides,
                    PressId = pressId,
                    SwapSides = new WpdV3SwapSidesPress { SeenRigLayoutSerial = serial },
                };
            case "TurnCamera":
                var alias = payload["cameraAlias"]!.GetValue<string>();
                if (!Registered.Contains(alias))
                {
                    return null;
                }

                return new WpdV3PressResult
                {
                    Press = WpdV3Press.TurnCamera,
                    PressId = pressId,
                    TurnCamera = new WpdV3TurnCameraPress { SeenRigLayoutSerial = serial, CameraAlias = alias, Direction = direction!.Value },
                };
            default:
                return new WpdV3PressResult
                {
                    Press = WpdV3Press.TurnBoth,
                    PressId = pressId,
                    TurnBoth = new WpdV3TurnBothPress { SeenRigLayoutSerial = serial, Direction = direction!.Value },
                };
        }
    }

    private static string WriteRigLayoutPress(string requestId, WpdV3PressResult sent) => sent.Press switch
    {
        WpdV3Press.SwapSides => WpdCameraAgentProtocolV3Codec.CreateSwapSidesPressRequest(requestId, sent.PressId, sent.SwapSides!),
        WpdV3Press.TurnCamera => WpdCameraAgentProtocolV3Codec.CreateTurnCameraPressRequest(requestId, sent.PressId, sent.TurnCamera!),
        _ => WpdCameraAgentProtocolV3Codec.CreateTurnBothPressRequest(requestId, sent.PressId, sent.TurnBoth!),
    };
}

/// <summary>
/// The client's part of the placement (#463): the read of <c>rigLayout</c> and the three presses. The answers are built in code or taken from
/// the samples. A press is sent for a person's press only: one call sends one request and nothing is sent again.
/// </summary>
static partial class WpdCameraAgentClientV3Tests
{
    // An Agent without the read refuses it as unsupported; one with it answers the placement. The read is one request that takes no field,
    // makes no press ID and changes nothing. An answer that breaks the agreement is a violation and distrusts the Agent.
    public static async Task RigLayoutIsReadOrRefusedAsUnsupportedAsync()
    {
        foreach (var answerKind in new[] { "unsupported", "offered" })
        {
            var ids = new CountingPressIds();
            var transport = new ScriptedTransport(request =>
            {
                var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                if (OperationOf(request) != "rigLayout")
                {
                    return AnswerLikeAnAgent(request);
                }

                return answerKind == "offered"
                    ? WpdCameraAgentProtocolV3Tests.RigLayoutAnswer(WpdCameraAgentProtocolV3Tests.RigLayoutPayload(), requestId)
                    : WpdCameraAgentProtocolV3Tests.Mutate("rig-layout-unsupported.response.json", root => root["requestId"] = requestId);
            });
            var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
            var before = transport.Requests.Count;
            var reply = await ((IWpdRigLayoutClient)client).ReadRigLayoutAsync();
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(0, ids.Count);
            Check.Equal("rigLayout", OperationOf(transport.Requests[^1]));
            Check.Equal(0, JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject().Count);
            Check.False(client.IsDistrusted, $"{answerKind}: reading the placement does not distrust the Agent.");
            if (answerKind == "unsupported")
            {
                Check.True(!reply.Succeeded && reply.Refusal!.ResultCode == "UnsupportedOperation", "The refusal of an Agent without the read is handed on as it came.");
                continue;
            }

            Check.True(reply.Succeeded, "An answer that is right is read as an acceptance.");
            Check.Equal("CAM-B", reply.Value!.Left.Camera);
            Check.Equal("CAM-A", reply.Value.Right.Camera);
        }

        // An answer whose content breaks the agreement is not handed on as a layout. It is set aside as a read that was not used and the Agent
        // stays trusted (#465): one camera on both sides, and a camera that hello did not list (the client gives the cameras of hello to the reader).
        foreach (var breakage in new[] { "same", "camera" })
        {
            var broken = new ScriptedTransport(request =>
            {
                var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                if (OperationOf(request) != "rigLayout")
                {
                    return AnswerLikeAnAgent(request);
                }

                var payload = WpdCameraAgentProtocolV3Tests.RigLayoutPayload();
                if (breakage == "same")
                {
                    payload["right"] = new JsonObject { ["camera"] = "CAM-B", ["quarterTurns"] = 0, ["heading"] = "右: CAM-B" };
                }
                else
                {
                    payload["left"] = new JsonObject { ["camera"] = "CAM-C", ["quarterTurns"] = 0, ["heading"] = "左: CAM-C" };
                }

                return WpdCameraAgentProtocolV3Tests.RigLayoutAnswer(payload, requestId);
            });
            var kept = await AcceptedClientAsync(broken);
            var notUsed = await ((IWpdRigLayoutClient)kept).ReadRigLayoutAsync();
            Check.True(
                !notUsed.Succeeded && notUsed.Refusal!.ResultCode == WpdCameraAgentProtocolV3Codec.RigLayoutNotUsedResultCode,
                $"{breakage}: an answer that breaks the agreement is a read that was not used.");
            Check.False(kept.IsDistrusted, $"{breakage}: an answer that breaks the content does not distrust the Agent.");
        }
    }

    // The content of a read that breaks the agreement is set aside; the Agent stays trusted and live and capture go on (#465). Each breakage is
    // one request that is not sent again, the next requests are answered as before, and a good answer after it is read.
    public static async Task RigLayoutAnswerThatBreaksTheContentIsNotUsedAndDoesNotDistrustAsync()
    {
        var mode = "broken";
        var edit = (Action<JsonObject>)(_ => { });
        var transport = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            if (OperationOf(request) != "rigLayout")
            {
                return AnswerLikeAnAgent(request);
            }

            var payload = WpdCameraAgentProtocolV3Tests.RigLayoutPayload();
            if (mode == "broken")
            {
                edit(payload);
            }

            return WpdCameraAgentProtocolV3Tests.RigLayoutAnswer(payload, requestId);
        });
        var client = await AcceptedClientAsync(transport);
        var rig = (IWpdRigLayoutClient)client;

        foreach (var (name, change) in WpdCameraAgentProtocolV3Tests.RigLayoutBreakages())
        {
            mode = "broken";
            edit = change;
            var before = transport.Requests.Count;
            var reply = await rig.ReadRigLayoutAsync();
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal("rigLayout", OperationOf(transport.Requests[^1]));
            Check.True(
                !reply.Succeeded && reply.Refusal!.ResultCode == WpdCameraAgentProtocolV3Codec.RigLayoutNotUsedResultCode,
                $"{name}: the read is not used.");
            Check.False(client.IsDistrusted, $"{name}: the Agent stays trusted.");

            // What the screen goes on with: the state, a Live View frame and the start of Live View are still answered.
            var state = await client.GetStateAsync();
            Check.True(state.Succeeded, $"{name}: the state is still read.");
            Check.False(client.IsDistrusted, $"{name}: reading the state does not distrust the Agent.");
        }

        mode = "good";
        var good = await rig.ReadRigLayoutAsync();
        Check.True(good.Succeeded, "A good answer after the broken ones is read.");
        Check.Equal("CAM-B", good.Value!.Left.Camera);
        Check.False(client.IsDistrusted, "A good answer does not distrust the Agent.");
    }

    // Only the content is set aside. An answer that is not the envelope of this request (another request ID, a broken envelope) means that the
    // pipe may be out of step, so it still distrusts the Agent as before.
    public static async Task RigLayoutAnswerThatBreaksTheEnvelopeStillDistrustsAsync()
    {
        foreach (var fault in new[] { "request id", "malformed" })
        {
            var transport = new ScriptedTransport(request =>
            {
                if (OperationOf(request) != "rigLayout")
                {
                    return AnswerLikeAnAgent(request);
                }

                return fault == "request id"
                    ? WpdCameraAgentProtocolV3Tests.RigLayoutAnswer(WpdCameraAgentProtocolV3Tests.RigLayoutPayload(), "wd-9999")
                    : "{ \"requestId\": ";
            });
            var client = await AcceptedClientAsync(transport);
            await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdRigLayoutClient)client).ReadRigLayoutAsync());
            Check.True(client.IsDistrusted, $"{fault}: an answer that breaks the envelope distrusts the Agent.");
        }
    }

    // SwapSides is one request with its own press ID and the serial that the person saw. An Agent from before stage 2 refuses the turns as unknown
    // presses, which the client hands on as a refusal (the screen then shows no turn). A turn names a camera of hello only.
    public static async Task RigLayoutPressesAreSentOnceAndTheTurnsAreRefusedAsUnknownAsync()
    {
        var ids = new CountingPressIds();
        var transport = new ScriptedTransport(request =>
        {
            if (OperationOf(request) != "press")
            {
                return AnswerLikeAnAgent(request);
            }

            var node = JsonNode.Parse(request)!;
            var requestId = node["requestId"]!.GetValue<string>();
            var payload = node["payload"]!.AsObject();
            return payload["press"]!.GetValue<string>() == "SwapSides"
                ? WpdCameraAgentProtocolV3Tests.Mutate("press-start.response.json", root =>
                {
                    root["requestId"] = requestId;
                    root["payload"] = payload.DeepClone();
                })
                : WpdCameraAgentProtocolV3Tests.Mutate("swap-sides-press-unsupported.response.json", root => root["requestId"] = requestId);
        });
        var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
        var rig = (IWpdRigLayoutClient)client;

        var before = transport.Requests.Count;
        var swapped = await rig.SwapSidesAsync(new WpdV3SwapSidesPress { SeenRigLayoutSerial = 3 });
        Check.Equal(before + 1, transport.Requests.Count);
        Check.Equal(1, ids.Count);
        Check.True(swapped.Succeeded && swapped.Value!.Press == WpdV3Press.SwapSides && swapped.Value.SwapSides!.SeenRigLayoutSerial == 3, "SwapSides is accepted with the serial that was sent.");
        var written = JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject();
        Check.SequenceEqual(new[] { "press", "pressId", "rigLayoutSerial" }, written.Select(pair => pair.Key));
        Check.False(client.IsDistrusted, "A press that was accepted does not distrust the Agent.");

        // A turn of an Agent from before stage 2: UnknownPress, handed on as a refusal, and the press ID it used is spent.
        var turnedCamera = await rig.TurnCameraAsync(new WpdV3TurnCameraPress
        {
            SeenRigLayoutSerial = 3,
            CameraAlias = "CAM-B",
            Direction = WpdV3TurnDirection.Clockwise,
        });
        Check.True(!turnedCamera.Succeeded && turnedCamera.Refusal!.ResultCode == "UnknownPress", "TurnCamera of an Agent without the turns is a refusal.");
        var turnedBoth = await rig.TurnBothAsync(new WpdV3TurnBothPress { SeenRigLayoutSerial = 3, Direction = WpdV3TurnDirection.Counterclockwise });
        Check.True(!turnedBoth.Succeeded && turnedBoth.Refusal!.ResultCode == "UnknownPress", "TurnBoth of an Agent without the turns is a refusal.");
        Check.Equal(3, ids.Count);
        Check.False(client.IsDistrusted, "A refusal is an answer: it does not distrust the Agent.");

        // What the client cannot write is not sent and spends no press ID.
        var requests = transport.Requests.Count;
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => rig.SwapSidesAsync(new WpdV3SwapSidesPress { SeenRigLayoutSerial = 0 }));
        await Check.ThrowsAsync<ArgumentException>(() => rig.TurnCameraAsync(new WpdV3TurnCameraPress
        {
            SeenRigLayoutSerial = 3,
            CameraAlias = "CAM-C",
            Direction = WpdV3TurnDirection.Clockwise,
        }));
        Check.Equal(requests, transport.Requests.Count);
        Check.Equal(3, ids.Count);
    }

    // A transport failure is not the Agent's fault and the press is not sent again by the client: the person presses again, with a new press ID.
    public static async Task RigLayoutPressIsNotSentAgainAfterATransportFailureAsync()
    {
        var ids = new CountingPressIds();
        var failing = false;
        var transport = new ScriptedTransport(request =>
            failing ? throw new IOException("The pipe closed.") : AnswerLikeAnAgent(request));
        var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
        failing = true;
        var rig = (IWpdRigLayoutClient)client;
        var before = transport.Requests.Count;
        await Check.ThrowsAsync<IOException>(() => rig.SwapSidesAsync(new WpdV3SwapSidesPress { SeenRigLayoutSerial = 3 }));
        Check.Equal(before + 1, transport.Requests.Count);
        Check.Equal(1, ids.Count);
        Check.False(client.IsDistrusted, "A transport failure is not the Agent's fault.");
        await Check.ThrowsAsync<IOException>(() => rig.SwapSidesAsync(new WpdV3SwapSidesPress { SeenRigLayoutSerial = 3 }));
        Check.Equal(before + 2, transport.Requests.Count);
        Check.Equal(2, ids.Count);
        var firstId = JsonNode.Parse(transport.Requests[before])!["payload"]!["pressId"]!.GetValue<string>();
        var secondId = JsonNode.Parse(transport.Requests[before + 1])!["payload"]!["pressId"]!.GetValue<string>();
        Check.True(firstId != secondId, "The press ID of a new press is a new one.");
    }

    // The swap and the two turns make the Agent rebuild the Live View lanes, as a Live View start does (#464), so they wait as long as a start
    // and not as long as a read. Which wait a call has is told by which of two clients lets it go: in the first the wait of a press is the
    // short one, so the three end with the client's own timeout; in the second the wait of a read is the short one, and the three are still
    // waiting when the test stops them. The read of the placement keeps the wait of a read.
    public static async Task RigLayoutPressesWaitAsLongAsALiveStartAsync()
    {
        var quick = TimeSpan.FromMilliseconds(100);
        var long5 = TimeSpan.FromMinutes(5);
        var calls = new (string Name, Func<IWpdRigLayoutClient, CancellationToken, Task> Call)[]
        {
            ("SwapSides", (rig, token) => rig.SwapSidesAsync(new WpdV3SwapSidesPress { SeenRigLayoutSerial = 1 }, token)),
            ("TurnCamera", (rig, token) => rig.TurnCameraAsync(
                new WpdV3TurnCameraPress { SeenRigLayoutSerial = 1, CameraAlias = "CAM-A", Direction = WpdV3TurnDirection.Clockwise }, token)),
            ("TurnBoth", (rig, token) => rig.TurnBothAsync(
                new WpdV3TurnBothPress { SeenRigLayoutSerial = 1, Direction = WpdV3TurnDirection.Clockwise }, token)),
        };

        var quickPress = await AcceptedClientAsync(
            new HelloThenHangingTransport(),
            pressIdFactory: new CountingPressIds().Next,
            requestTimeout: long5,
            pressTimeout: quick,
            stage3PressTimeout: long5);
        foreach (var (name, call) in calls)
        {
            try
            {
                await call(quickPress, CancellationToken.None).WaitAsync(TimeSpan.FromSeconds(60));
                throw new InvalidOperationException($"{name} got an answer from a transport that holds it.");
            }
            catch (TimeoutException exception) when (exception.Message.Contains("did not answer in time", StringComparison.Ordinal))
            {
                // Expected: the wait of a press ran out, and the caller did not cancel.
            }
        }

        Check.False(quickPress.IsDistrusted, "A wait that ran out is not the Agent's fault.");

        var quickRead = await AcceptedClientAsync(
            new HelloThenHangingTransport(),
            pressIdFactory: new CountingPressIds().Next,
            requestTimeout: quick,
            pressTimeout: long5,
            stage3PressTimeout: quick);
        var held = new List<(string Name, Task Task, CancellationTokenSource Source)>();
        foreach (var (name, call) in calls)
        {
            var source = new CancellationTokenSource();
            held.Add((name, call(quickRead, source.Token), source));
        }

        // The read of the placement waits as a read does: it ends with the client's own timeout in the same client.
        try
        {
            await ((IWpdRigLayoutClient)quickRead).ReadRigLayoutAsync().WaitAsync(TimeSpan.FromSeconds(60));
            throw new InvalidOperationException("The read got an answer from a transport that holds it.");
        }
        catch (TimeoutException exception) when (exception.Message.Contains("did not answer in time", StringComparison.Ordinal))
        {
            // Expected.
        }

        await Task.Delay(400);
        foreach (var (name, task, source) in held)
        {
            Check.False(task.IsCompleted, $"{name} ended although its wait is the one of a start.");
            source.Cancel();
            await Check.ThrowsAsync<OperationCanceledException>(() => task);
            source.Dispose();
        }

        Check.False(quickRead.IsDistrusted, "A wait that ran out is not the Agent's fault.");
    }
}
