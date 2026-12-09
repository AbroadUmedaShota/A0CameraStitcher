using System.Text.Json;

namespace A0CameraStitcher.M3.Foundation.Hardware;

// The AF area move of a0.camera-agent.wpd-dual.v3 (#351, #426): the operation `afArea` that reads where a click may be sent and the two
// rectangles of each camera, and the optional press `MoveAfArea` that sends a click. The names of the operation and of the press and
// the codes of the press are with the other names of the agreement in WpdCameraAgentProtocolV3.cs; the writer of the press and the
// reader of the answer are here.
//
// The reader makes the checks that the answer decides alone: the types, the ranges, the sentences, the reason of a click that is not
// allowed, the rectangles inside their frame, and the cameras being the cameras of hello in its order. Whether a click is really
// allowed now is not tied to a state: `afArea` and `state` are two reads that may be made at different moments, and a click that the
// Agent refuses with one of the codes of the focus presses is not a broken agreement.

public static partial class WpdCameraAgentProtocolV3Codec
{
    // ---- the press -----------------------------------------------------------------------------------

    /// <summary>The state of the AF area of an Agent built with it (#351, #426). Takes no field.</summary>
    public static string CreateAfAreaRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV3.Operations.AfArea, static _ => { });

    /// <summary>
    /// A press that moves the AF area. Written only for a person's click. It carries the camera, the frame that was clicked and the
    /// clicked pixel, and nothing a position could be written into.
    /// </summary>
    public static string CreateMoveAfAreaPressRequest(
        string requestId,
        string pressId,
        WpdV3AfAreaPress press,
        IReadOnlyList<string> registeredAliases)
    {
        ValidateMoveAfAreaPress(press, registeredAliases);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV3.PressNames.MoveAfArea);
            writer.WriteString("pressId", pressId);
            writer.WriteString("cameraAlias", press.CameraAlias);
            writer.WriteNumber("seenFrame", press.SeenFrame);
            writer.WriteNumber("frameWidth", press.FrameWidth);
            writer.WriteNumber("frameHeight", press.FrameHeight);
            writer.WriteNumber("x", press.X);
            writer.WriteNumber("y", press.Y);
        });
    }

    /// <summary>
    /// The checks of an AF area press before anything is written: the camera is one of <paramref name="registeredAliases"/>, the frame
    /// number and the size are in range and the pixel is inside the frame. A violation is thrown with the code the Agent would refuse with.
    /// </summary>
    public static void ValidateMoveAfAreaPress(WpdV3AfAreaPress press, IReadOnlyList<string> registeredAliases)
    {
        ArgumentNullException.ThrowIfNull(press);
        RequireRegisteredAliases(registeredAliases);
        RequireMoveAfAreaShape(press);
        if (!registeredAliases.Contains(press.CameraAlias, StringComparer.Ordinal))
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownCameraAlias, "The camera of the AF area press is not a registered camera.");
        }
    }

    private static void RequireMoveAfAreaShape(WpdV3AfAreaPress press)
    {
        if (!IsValidAlias(press.CameraAlias) ||
            press.SeenFrame < 1 ||
            press.FrameWidth is < 1 or > WpdCameraAgentProtocolV3.MaximumFrameDimension ||
            press.FrameHeight is < 1 or > WpdCameraAgentProtocolV3.MaximumFrameDimension ||
            press.X < 0 || press.X >= press.FrameWidth ||
            press.Y < 0 || press.Y >= press.FrameHeight)
        {
            throw Violation(
                WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType,
                "An AF area press has a camera alias, a frame number of 1 to 2,147,483,647, a size of 1 to 1,024 and a pixel inside the frame.");
        }
    }

    // The fields of the payload of an AF area press, in the order they are written. The acceptance repeats them.
    private static string[] MoveAfAreaFieldNames() =>
        ["press", "pressId", "cameraAlias", "seenFrame", "frameWidth", "frameHeight", "x", "y"];

    // The acceptance of an AF area press repeats the press: the camera, the frame, its size and the pixel.
    private static bool MoveAfAreaAnswerDiffers(Dictionary<string, JsonElement> fields, WpdV3AfAreaPress sent) =>
        !string.Equals(ReadString(fields["cameraAlias"], "cameraAlias"), sent.CameraAlias, StringComparison.Ordinal) ||
        ReadInt(fields["seenFrame"], "seenFrame") != sent.SeenFrame ||
        ReadInt(fields["frameWidth"], "frameWidth") != sent.FrameWidth ||
        ReadInt(fields["frameHeight"], "frameHeight") != sent.FrameHeight ||
        ReadInt(fields["x"], "x") != sent.X ||
        ReadInt(fields["y"], "y") != sent.Y;

    private static bool MoveAfAreaShapeIsValid(WpdV3AfAreaPress press)
    {
        try
        {
            RequireMoveAfAreaShape(press);
            return true;
        }
        catch (HardwareProtocolViolationException)
        {
            return false;
        }
    }

    // ---- the answer ----------------------------------------------------------------------------------

    /// <summary>
    /// Reads the answer to <c>afArea</c> (#351, #426). An Agent built without the AF area refuses with <c>UnsupportedOperation</c>,
    /// which is returned as a refusal: the app then shows no AF area move. <paramref name="registeredAliases"/> is the list of the
    /// accepted <c>hello</c>: the answer has one entry for each of them, in that order. An answer that breaks one rule is a violation,
    /// and no part of it is handed on.
    /// </summary>
    public static WpdV3Reply<WpdV3AfArea> DeserializeAfAreaResponse(
        string json,
        string expectedRequestId,
        IReadOnlyList<string> registeredAliases)
    {
        RequireRegisteredAliases(registeredAliases);
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3AfArea>.Refused(ReadRefusal(envelope, CommonRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.AfArea);
        return WpdV3Reply<WpdV3AfArea>.Accepted(ReadAfArea(envelope.Payload, registeredAliases));
    }

    private static WpdV3AfArea ReadAfArea(JsonElement element, IReadOnlyList<string> registeredAliases)
    {
        var fields = ReadExactObject(element, "mergedHint", "cameras");
        var hint = ReadDisplayText(fields["mergedHint"], "mergedHint", allowEmpty: false);
        var elements = ReadArray(fields["cameras"], "cameras");
        if (elements.Count != registeredAliases.Count)
        {
            throw Violation("InvalidPayload", "The AF area answer does not have one entry for each camera of hello.");
        }

        var cameras = new List<WpdV3AfAreaCamera>(elements.Count);
        for (var index = 0; index < elements.Count; index++)
        {
            cameras.Add(ReadAfAreaCamera(elements[index], registeredAliases[index]));
        }

        return new WpdV3AfArea { MergedHint = hint, Cameras = cameras };
    }

    private static WpdV3AfAreaCamera ReadAfAreaCamera(JsonElement element, string expectedAlias)
    {
        var fields = ReadExactObject(
            element, "alias", "frameNumber", "frameWidth", "frameHeight", "click", "line", "status", "reported", "requested");
        if (!string.Equals(ReadString(fields["alias"], "alias"), expectedAlias, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The cameras of the AF area answer are not the cameras of hello, in its order.");
        }

        var frameNumber = ReadInt(fields["frameNumber"], "frameNumber");
        var frameWidth = ReadInt(fields["frameWidth"], "frameWidth");
        var frameHeight = ReadInt(fields["frameHeight"], "frameHeight");
        var hasFrame = frameNumber != 0;
        var sizeIsValid = hasFrame
            ? frameWidth is >= 1 and <= WpdCameraAgentProtocolV3.MaximumFrameDimension &&
              frameHeight is >= 1 and <= WpdCameraAgentProtocolV3.MaximumFrameDimension
            : frameWidth == 0 && frameHeight == 0;
        if (frameNumber < 0 || !sizeIsValid)
        {
            throw Violation("InvalidPayload", "A frame of the AF area answer has a number of 1 to 2,147,483,647 and a size of 1 to 1,024, or none of the three.");
        }

        var click = ReadExactObject(fields["click"], "allowed", "reason");
        var allowed = ReadBool(click["allowed"], "allowed");
        var reason = ReadDisplayText(click["reason"], "reason", allowEmpty: true);
        if (allowed == (reason.Length > 0) || (allowed && !hasFrame))
        {
            throw Violation("InvalidPayload", "A click has a reason exactly when it is not allowed, and is never allowed without a frame.");
        }

        return new WpdV3AfAreaCamera
        {
            Alias = expectedAlias,
            FrameNumber = frameNumber,
            FrameWidth = frameWidth,
            FrameHeight = frameHeight,
            ClickAllowed = allowed,
            ClickReason = reason,
            Line = ReadDisplayText(fields["line"], "line", allowEmpty: true),
            Status = ReadDisplayText(fields["status"], "status", allowEmpty: true),
            Reported = ReadAfRect(fields["reported"], "reported", hasFrame, frameWidth, frameHeight),
            Requested = ReadAfRect(fields["requested"], "requested", hasFrame, frameWidth, frameHeight),
        };
    }

    // A rectangle is null or lies inside the picture of the frame: at least one pixel wide and high, not past the right or bottom edge.
    private static WpdV3AfRect? ReadAfRect(JsonElement element, string name, bool hasFrame, int frameWidth, int frameHeight)
    {
        if (element.ValueKind == JsonValueKind.Null)
        {
            return null;
        }

        var fields = ReadExactObject(element, "x", "y", "width", "height");
        var x = ReadInt(fields["x"], "x");
        var y = ReadInt(fields["y"], "y");
        var width = ReadInt(fields["width"], "width");
        var height = ReadInt(fields["height"], "height");
        if (!hasFrame || width < 1 || height < 1 || x < 0 || y < 0 || x >= frameWidth || y >= frameHeight ||
            width > frameWidth - x || height > frameHeight - y)
        {
            throw Violation("InvalidPayload", $"The rectangle '{name}' is not inside the frame.");
        }

        return new WpdV3AfRect { X = x, Y = y, Width = width, Height = height };
    }
}
