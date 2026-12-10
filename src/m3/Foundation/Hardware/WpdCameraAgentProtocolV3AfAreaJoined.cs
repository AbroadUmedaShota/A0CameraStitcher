using System.Text.Json;

namespace A0CameraStitcher.M3.Foundation.Hardware;

// The AF frame move of both cameras from the joined picture of a0.camera-agent.wpd-dual.v3 (#442): the operation `afAreaJoined` that
// reads where a click may be sent and the places of the answer, and the optional presses `MoveAfAreaJoined` (the first click) and
// `FocusAfterJoinedMove` (the second click of a double click). The names of the operation, the presses and the codes of the presses are
// with the other names of the agreement in WpdCameraAgentProtocolV3.cs; the writers of the presses and the reader of the answer are here.
//
// The reader makes the checks that the answer decides alone: the types, the ranges, the sentences, the reason of a press that is not
// allowed, the rectangles inside the picture, and the cameras being the cameras of hello in its order. Whether a click is really allowed
// now is not tied to a state: `afAreaJoined` and `state` are two reads that may be made at different moments, and a click that the Agent
// refuses with one of the codes of the focus presses is not a broken agreement.

public static partial class WpdCameraAgentProtocolV3Codec
{
    // ---- the presses ---------------------------------------------------------------------------------

    /// <summary>The state of the joined AF area of an Agent built with it (#442). Takes no field.</summary>
    public static string CreateAfAreaJoinedRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV3.Operations.AfAreaJoined, static _ => { });

    /// <summary>
    /// The press of the first click. Written only for a person's click. It carries the picture that was clicked and the clicked pixel,
    /// and nothing a position could be written into.
    /// </summary>
    public static string CreateMoveAfAreaJoinedPressRequest(string requestId, string pressId, WpdV3AfAreaJoinedPress press)
    {
        ValidateMoveAfAreaJoinedPress(press);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV3.PressNames.MoveAfAreaJoined);
            writer.WriteString("pressId", pressId);
            writer.WriteNumber("seenFrame", press.SeenFrame);
            writer.WriteNumber("seenSerial", press.SeenSerial);
            writer.WriteNumber("frameWidth", press.FrameWidth);
            writer.WriteNumber("frameHeight", press.FrameHeight);
            writer.WriteNumber("x", press.X);
            writer.WriteNumber("y", press.Y);
        });
    }

    /// <summary>The press of the second click of a double click: one AF after the move. It carries no field but its name and its ID.</summary>
    public static string CreateFocusAfterJoinedMovePressRequest(string requestId, string pressId) =>
        CreateSimplePressRequest(requestId, WpdCameraAgentProtocolV3.PressNames.FocusAfterJoinedMove, pressId);

    /// <summary>
    /// The checks of a joined AF area press before anything is written: the frame number, the serial and the size are in range and the
    /// pixel is inside the picture. A violation is thrown with the code the Agent would refuse with.
    /// </summary>
    public static void ValidateMoveAfAreaJoinedPress(WpdV3AfAreaJoinedPress press)
    {
        ArgumentNullException.ThrowIfNull(press);
        RequireMoveAfAreaJoinedShape(press);
    }

    private static void RequireMoveAfAreaJoinedShape(WpdV3AfAreaJoinedPress press)
    {
        if (press.SeenFrame < 1 ||
            press.SeenSerial is < 0 or > WpdCameraAgentProtocolV3.MaximumJoinedSerial ||
            press.FrameWidth is < 1 or > WpdCameraAgentProtocolV3.MaximumCompositeFrameDimension ||
            press.FrameHeight is < 1 or > WpdCameraAgentProtocolV3.MaximumCompositeFrameDimension ||
            press.X < 0 || press.X >= press.FrameWidth ||
            press.Y < 0 || press.Y >= press.FrameHeight)
        {
            throw Violation(
                WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType,
                "A joined AF area press has a frame number of 1 to 2,147,483,647, a serial of 0 to 9,007,199,254,740,991, a size of 1 to 1,024 and a pixel inside the picture.");
        }
    }

    // The fields of the payload of a joined AF area press, in the order they are written. The acceptance repeats them.
    private static string[] MoveAfAreaJoinedFieldNames() =>
        ["press", "pressId", "seenFrame", "seenSerial", "frameWidth", "frameHeight", "x", "y"];

    // The acceptance of a joined AF area press repeats the press: the picture and the pixel.
    private static bool MoveAfAreaJoinedAnswerDiffers(Dictionary<string, JsonElement> fields, WpdV3AfAreaJoinedPress sent) =>
        ReadInt(fields["seenFrame"], "seenFrame") != sent.SeenFrame ||
        ReadLong(fields["seenSerial"], "seenSerial") != sent.SeenSerial ||
        ReadInt(fields["frameWidth"], "frameWidth") != sent.FrameWidth ||
        ReadInt(fields["frameHeight"], "frameHeight") != sent.FrameHeight ||
        ReadInt(fields["x"], "x") != sent.X ||
        ReadInt(fields["y"], "y") != sent.Y;

    private static bool MoveAfAreaJoinedShapeIsValid(WpdV3AfAreaJoinedPress press)
    {
        try
        {
            RequireMoveAfAreaJoinedShape(press);
            return true;
        }
        catch (HardwareProtocolViolationException)
        {
            return false;
        }
    }

    // An integer of the agreement that may be larger than 32 bits (the placement serial of the joined picture). It is whole and a JSON
    // number; whether it is in range is the caller's.
    private static long ReadLong(JsonElement element, string name) =>
        element.ValueKind == JsonValueKind.Number && element.TryGetInt64(out var value)
            ? value
            : throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, $"The field '{name}' is not an integer.");

    // ---- the answer ----------------------------------------------------------------------------------

    /// <summary>
    /// Reads the answer to <c>afAreaJoined</c> (#442). An Agent built without it refuses with <c>UnsupportedOperation</c>, which is
    /// returned as a refusal: the app then shows no AF frame move on the joined picture. <paramref name="registeredAliases"/> is the list
    /// of the accepted <c>hello</c>: the answer has one entry for each of them, in that order. An answer that breaks one rule is a
    /// violation, and no part of it is handed on.
    /// </summary>
    public static WpdV3Reply<WpdV3AfAreaJoined> DeserializeAfAreaJoinedResponse(
        string json,
        string expectedRequestId,
        IReadOnlyList<string> registeredAliases)
    {
        RequireRegisteredAliases(registeredAliases);
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3AfAreaJoined>.Refused(ReadRefusal(envelope, AfAreaJoinedRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.AfAreaJoined);
        return WpdV3Reply<WpdV3AfAreaJoined>.Accepted(ReadAfAreaJoined(envelope.Payload, registeredAliases));
    }

    private static WpdV3AfAreaJoined ReadAfAreaJoined(JsonElement element, IReadOnlyList<string> registeredAliases)
    {
        var fields = ReadExactObject(
            element, "frameNumber", "placementSerial", "frameWidth", "frameHeight", "click", "focus", "line", "requested", "cameras");
        var frameNumber = ReadInt(fields["frameNumber"], "frameNumber");
        var placementSerial = ReadLong(fields["placementSerial"], "placementSerial");
        var frameWidth = ReadInt(fields["frameWidth"], "frameWidth");
        var frameHeight = ReadInt(fields["frameHeight"], "frameHeight");
        var hasFrame = frameNumber != 0;
        var shapeIsValid = frameNumber >= 0 && placementSerial is >= 0 and <= WpdCameraAgentProtocolV3.MaximumJoinedSerial &&
            (hasFrame
                ? frameWidth is >= 1 and <= WpdCameraAgentProtocolV3.MaximumCompositeFrameDimension &&
                  frameHeight is >= 1 and <= WpdCameraAgentProtocolV3.MaximumCompositeFrameDimension
                : frameWidth == 0 && frameHeight == 0 && placementSerial == 0);
        if (!shapeIsValid)
        {
            throw Violation(
                "InvalidPayload",
                "The picture of the joined AF area answer has a number of 1 to 2,147,483,647, a serial of 0 to 9,007,199,254,740,991 and a size of 1 to 1,024, or none of the four.");
        }

        var click = ReadAfClick(fields["click"], needsFrame: true, hasFrame);
        var focus = ReadAfClick(fields["focus"], needsFrame: false, hasFrame);
        var line = ReadDisplayText(fields["line"], "line", allowEmpty: true);
        var requested = ReadAfRect(fields["requested"], "requested", hasFrame, frameWidth, frameHeight);
        var elements = ReadArray(fields["cameras"], "cameras");
        if (elements.Count != registeredAliases.Count)
        {
            throw Violation("InvalidPayload", "The joined AF area answer does not have one entry for each camera of hello.");
        }

        var cameras = new List<WpdV3AfAreaJoinedCamera>(elements.Count);
        for (var index = 0; index < elements.Count; index++)
        {
            cameras.Add(ReadAfAreaJoinedCamera(elements[index], registeredAliases[index], hasFrame, frameWidth, frameHeight));
        }

        return new WpdV3AfAreaJoined
        {
            FrameNumber = frameNumber,
            PlacementSerial = placementSerial,
            FrameWidth = frameWidth,
            FrameHeight = frameHeight,
            Click = click,
            Focus = focus,
            Line = line,
            Requested = requested,
            Cameras = cameras,
        };
    }

    private static WpdV3AfClick ReadAfClick(JsonElement element, bool needsFrame, bool hasFrame)
    {
        var fields = ReadExactObject(element, "allowed", "reason");
        var allowed = ReadBool(fields["allowed"], "allowed");
        var reason = ReadDisplayText(fields["reason"], "reason", allowEmpty: true);
        if (allowed == (reason.Length > 0) || (allowed && needsFrame && !hasFrame))
        {
            throw Violation("InvalidPayload", "A press has a reason exactly when it is not allowed, and the first click is never allowed without a picture.");
        }

        return new WpdV3AfClick { Allowed = allowed, Reason = reason };
    }

    private static WpdV3AfAreaJoinedCamera ReadAfAreaJoinedCamera(
        JsonElement element,
        string expectedAlias,
        bool hasFrame,
        int frameWidth,
        int frameHeight)
    {
        var fields = ReadExactObject(element, "alias", "reported", "focusMark", "line", "reason");
        if (!string.Equals(ReadString(fields["alias"], "alias"), expectedAlias, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The cameras of the joined AF area answer are not the cameras of hello, in its order.");
        }

        var reported = ReadAfRect(fields["reported"], "reported", hasFrame, frameWidth, frameHeight);
        bool? focusMark = fields["focusMark"].ValueKind == JsonValueKind.Null ? null : ReadBool(fields["focusMark"], "focusMark");
        if (focusMark is not null && reported is null)
        {
            throw Violation("InvalidPayload", "A focus mark is there without a reported rectangle.");
        }

        return new WpdV3AfAreaJoinedCamera
        {
            Alias = expectedAlias,
            Reported = reported,
            FocusMark = focusMark,
            Line = ReadDisplayText(fields["line"], "line", allowEmpty: true),
            Reason = ReadDisplayText(fields["reason"], "reason", allowEmpty: true),
        };
    }
}
