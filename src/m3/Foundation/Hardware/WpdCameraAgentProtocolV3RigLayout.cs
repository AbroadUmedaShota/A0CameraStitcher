using System.Text.Json;

namespace A0CameraStitcher.M3.Foundation.Hardware;

// The placement of the two bodies of a0.camera-agent.wpd-dual.v3 (#463): the optional operation `rigLayout` and the optional presses
// SwapSides, TurnCamera and TurnBoth. The names of the operation, of the result code and of the presses and the codes of the presses are with
// the other names of the agreement in WpdCameraAgentProtocolV3.cs; the writers of the requests and the readers of the answers are here. The
// types are in WpdCameraAgentRigLayoutV3.cs.
//
// The reader makes the checks that the answer decides alone, the ones of CheckWpdAgentV3RigLayout of the Agent's own codec: exactly the eight
// items, the types, the serial is 1 or more, the two bodies are two different cameras (of <c>hello</c> when its cameras are given), the quarter
// turns are 0 to 3, each heading is the words of its side and the alias, the line is a sentence exactly when the placement was not calibrated,
// the sentences and the reasons may be shown (they name no camera), and a change is allowed exactly when its reason is empty. A violation names
// the rule and never a value of the answer.

public static partial class WpdCameraAgentProtocolV3Codec
{
    /// <summary>The placement of the two bodies, of an Agent built with it (#463). Takes no field.</summary>
    public static string CreateRigLayoutRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV3.Operations.RigLayout, static _ => { });

    /// <summary>
    /// The result code of a read of the placement whose answer was not used (#465). It is made here and never sent by an Agent: the Agent
    /// answered inside a valid envelope, but the content of the answer broke a rule of the agreement. It is returned as a refusal of the read
    /// by <see cref="DeserializeRigLayoutResponseForDisplay"/>.
    /// </summary>
    public const string RigLayoutNotUsedResultCode = "RigLayoutNotUsed";

    /// <summary>
    /// Reads the answer to <c>rigLayout</c> (#463). An Agent built without it refuses with <c>UnsupportedOperation</c>, which is returned as
    /// a refusal: the app then keeps the order of <c>hello</c>. An answer that breaks one rule is a violation, and no part of it is handed
    /// on. <paramref name="registeredAliases"/> are the cameras of <c>hello</c>: when they are given, both bodies must be among them; the
    /// client always gives them. The client reads the answer with <see cref="DeserializeRigLayoutResponseForDisplay"/> instead.
    /// </summary>
    public static WpdV3Reply<WpdV3RigLayout> DeserializeRigLayoutResponse(
        string json,
        string requestId,
        IReadOnlyList<string>? registeredAliases = null)
    {
        using var envelope = ParseEnvelope(json, requestId);
        return ReadRigLayoutReply(envelope, registeredAliases);
    }

    /// <summary>
    /// The read of the placement for the client (#465). The placement is only shown, so an answer that sits in a valid envelope for this
    /// request but whose content breaks one rule (a field, a code, a sentence, a refusal the read does not have) is dropped by itself: it is
    /// returned as a refusal with <see cref="RigLayoutNotUsedResultCode"/> and the rule in <see cref="WpdV3Refusal.Detail"/>, never a value of
    /// the answer, and no part of it is handed on. It is not a violation, so the Agent is not distrusted and Live View and capture go on. A
    /// fault of the envelope (the size, the JSON, the version, the request ID) is still a violation: it says that the pipe is not speaking the
    /// agreement, which no read can set aside.
    /// </summary>
    public static WpdV3Reply<WpdV3RigLayout> DeserializeRigLayoutResponseForDisplay(
        string json,
        string requestId,
        IReadOnlyList<string>? registeredAliases = null)
    {
        using var envelope = ParseEnvelope(json, requestId);
        try
        {
            return ReadRigLayoutReply(envelope, registeredAliases);
        }
        catch (HardwareProtocolViolationException exception)
        {
            return WpdV3Reply<WpdV3RigLayout>.Refused(new WpdV3Refusal
            {
                ResultCode = RigLayoutNotUsedResultCode,
                Detail = exception.Message,
            });
        }
    }

    private static WpdV3Reply<WpdV3RigLayout> ReadRigLayoutReply(ParsedEnvelope envelope, IReadOnlyList<string>? registeredAliases)
    {
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3RigLayout>.Refused(ReadRefusal(envelope, RigLayoutRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.RigLayout);
        return WpdV3Reply<WpdV3RigLayout>.Accepted(ReadRigLayout(envelope.Payload, registeredAliases));
    }

    private static WpdV3RigLayout ReadRigLayout(JsonElement element, IReadOnlyList<string>? registeredAliases)
    {
        var fields = ReadExactObject(
            element, "rigLayoutSerial", "left", "right", "calibrated", "line", "recordNote", "swapSides", "turn");
        var serial = ReadInt(fields["rigLayoutSerial"], "rigLayoutSerial");
        if (serial < 1)
        {
            throw Violation("InvalidPayload", "The serial of the placement is not 1 or more.");
        }

        var left = ReadRigLayoutSide(fields["left"], WpdCameraAgentProtocolV3.LeftHeadingPrefix, registeredAliases);
        var right = ReadRigLayoutSide(fields["right"], WpdCameraAgentProtocolV3.RightHeadingPrefix, registeredAliases);
        if (string.Equals(left.Camera, right.Camera, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The two sides of the placement are the same camera.");
        }

        var calibrated = ReadBool(fields["calibrated"], "calibrated");
        var line = ReadDisplayText(fields["line"], "line", allowEmpty: true);
        var recordNote = ReadDisplayText(fields["recordNote"], "recordNote", allowEmpty: true);
        if (calibrated != (line.Length == 0))
        {
            throw Violation("InvalidPayload", "The line and the calibrated flag of the placement disagree.");
        }

        var swapSides = ReadRigLayoutChange(fields["swapSides"], "swapSides");
        WpdV3RigLayoutChange? turn = null;
        if (fields["turn"].ValueKind != JsonValueKind.Null)
        {
            turn = ReadRigLayoutChange(fields["turn"], "turn");
        }

        return new WpdV3RigLayout
        {
            RigLayoutSerial = serial,
            Left = left,
            Right = right,
            Calibrated = calibrated,
            Line = line,
            RecordNote = recordNote,
            SwapSides = swapSides,
            Turn = turn,
        };
    }

    private static WpdV3RigLayoutSide ReadRigLayoutSide(JsonElement element, string headingPrefix, IReadOnlyList<string>? registeredAliases)
    {
        var side = ReadExactObject(element, "camera", "quarterTurns", "heading");
        var camera = ReadString(side["camera"], "camera");
        if (!IsValidAlias(camera) || (registeredAliases is not null && !registeredAliases.Contains(camera, StringComparer.Ordinal)))
        {
            throw Violation("InvalidPayload", "A body of the placement is not a registered camera.");
        }

        var turns = ReadInt(side["quarterTurns"], "quarterTurns");
        if (turns < 0 || turns > 3)
        {
            throw Violation("InvalidPayload", "The quarter turns of a body are not 0 to 3.");
        }

        var heading = ReadString(side["heading"], "heading");
        if (!string.Equals(heading, headingPrefix + camera, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "A heading is not the words of its side and the alias.");
        }

        return new WpdV3RigLayoutSide { Camera = camera, QuarterTurns = turns, Heading = heading };
    }

    private static WpdV3RigLayoutChange ReadRigLayoutChange(JsonElement element, string name)
    {
        var change = ReadExactObject(element, "allowed", "reason");
        var allowed = ReadBool(change["allowed"], "allowed");
        var reason = ReadDisplayText(change["reason"], name + ".reason", allowEmpty: true);
        if (allowed != (reason.Length == 0))
        {
            throw Violation("InvalidPayload", "A reason of the placement and its allowed flag disagree.");
        }

        return new WpdV3RigLayoutChange { Allowed = allowed, Reason = reason };
    }

    // ---- the presses ----------------------------------------------------------------------------------

    /// <summary>The press that swaps the sides. Written only for a person's press. It carries the serial of the answer on the screen only.</summary>
    public static string CreateSwapSidesPressRequest(string requestId, string pressId, WpdV3SwapSidesPress press)
    {
        ValidateSwapSidesPress(press);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV3.PressNames.SwapSides);
            writer.WriteString("pressId", pressId);
            writer.WriteNumber("rigLayoutSerial", press.SeenRigLayoutSerial);
        });
    }

    /// <summary>The press that turns one body: the serial, the body and the direction, and nothing else.</summary>
    public static string CreateTurnCameraPressRequest(string requestId, string pressId, WpdV3TurnCameraPress press)
    {
        ValidateTurnCameraPress(press);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV3.PressNames.TurnCamera);
            writer.WriteString("pressId", pressId);
            writer.WriteNumber("rigLayoutSerial", press.SeenRigLayoutSerial);
            writer.WriteString("cameraAlias", press.CameraAlias);
            writer.WriteString("direction", TurnDirectionName(press.Direction));
        });
    }

    /// <summary>The press that turns both bodies: the serial and the direction, and nothing else.</summary>
    public static string CreateTurnBothPressRequest(string requestId, string pressId, WpdV3TurnBothPress press)
    {
        ValidateTurnBothPress(press);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV3.PressNames.TurnBoth);
            writer.WriteString("pressId", pressId);
            writer.WriteNumber("rigLayoutSerial", press.SeenRigLayoutSerial);
            writer.WriteString("direction", TurnDirectionName(press.Direction));
        });
    }

    /// <summary>The checks of a SwapSides press before anything is written. A violation is thrown with the code the Agent would refuse with.</summary>
    public static void ValidateSwapSidesPress(WpdV3SwapSidesPress press)
    {
        ArgumentNullException.ThrowIfNull(press);
        RequireSwapSidesShape(press);
    }

    public static void ValidateTurnCameraPress(WpdV3TurnCameraPress press)
    {
        ArgumentNullException.ThrowIfNull(press);
        RequireTurnCameraShape(press);
    }

    public static void ValidateTurnBothPress(WpdV3TurnBothPress press)
    {
        ArgumentNullException.ThrowIfNull(press);
        RequireTurnBothShape(press);
    }

    private static void RequireRigLayoutSerial(int serial)
    {
        if (serial < 1)
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, "A placement press names a serial of 1 or more.");
        }
    }

    private static void RequireSwapSidesShape(WpdV3SwapSidesPress press) => RequireRigLayoutSerial(press.SeenRigLayoutSerial);

    private static void RequireTurnCameraShape(WpdV3TurnCameraPress press)
    {
        RequireRigLayoutSerial(press.SeenRigLayoutSerial);
        if (!IsValidAlias(press.CameraAlias))
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownCameraAlias, "The camera of a TurnCamera press is not a camera alias.");
        }

        _ = TurnDirectionName(press.Direction);
    }

    private static void RequireTurnBothShape(WpdV3TurnBothPress press)
    {
        RequireRigLayoutSerial(press.SeenRigLayoutSerial);
        _ = TurnDirectionName(press.Direction);
    }

    private static bool SwapSidesShapeIsValid(WpdV3SwapSidesPress press) => ShapeIsValid(() => RequireSwapSidesShape(press));

    private static bool TurnCameraShapeIsValid(WpdV3TurnCameraPress press) => ShapeIsValid(() => RequireTurnCameraShape(press));

    private static bool TurnBothShapeIsValid(WpdV3TurnBothPress press) => ShapeIsValid(() => RequireTurnBothShape(press));

    private static bool ShapeIsValid(Action require)
    {
        try
        {
            require();
            return true;
        }
        catch (HardwareProtocolViolationException)
        {
            return false;
        }
    }

    private static string TurnDirectionName(WpdV3TurnDirection direction) =>
        Enum.IsDefined(direction)
            ? WpdCameraAgentProtocolV3.TurnDirectionNames[(int)direction]
            : throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownDirection, "The direction is not a direction of a turn.");

    // The fields of the payload of each press, in the order they are written. The acceptance repeats them.
    private static string[] SwapSidesFieldNames() => ["press", "pressId", "rigLayoutSerial"];

    private static string[] TurnCameraFieldNames() => ["press", "pressId", "rigLayoutSerial", "cameraAlias", "direction"];

    private static string[] TurnBothFieldNames() => ["press", "pressId", "rigLayoutSerial", "direction"];

    // The acceptance of a placement press repeats the press: the serial and, for a turn, the body and the direction.
    private static bool SwapSidesAnswerDiffers(Dictionary<string, JsonElement> fields, WpdV3SwapSidesPress sent) =>
        ReadInt(fields["rigLayoutSerial"], "rigLayoutSerial") != sent.SeenRigLayoutSerial;

    private static bool TurnCameraAnswerDiffers(Dictionary<string, JsonElement> fields, WpdV3TurnCameraPress sent) =>
        ReadInt(fields["rigLayoutSerial"], "rigLayoutSerial") != sent.SeenRigLayoutSerial ||
        !string.Equals(ReadString(fields["cameraAlias"], "cameraAlias"), sent.CameraAlias, StringComparison.Ordinal) ||
        !string.Equals(ReadString(fields["direction"], "direction"), TurnDirectionName(sent.Direction), StringComparison.Ordinal);

    private static bool TurnBothAnswerDiffers(Dictionary<string, JsonElement> fields, WpdV3TurnBothPress sent) =>
        ReadInt(fields["rigLayoutSerial"], "rigLayoutSerial") != sent.SeenRigLayoutSerial ||
        !string.Equals(ReadString(fields["direction"], "direction"), TurnDirectionName(sent.Direction), StringComparison.Ordinal);
}
