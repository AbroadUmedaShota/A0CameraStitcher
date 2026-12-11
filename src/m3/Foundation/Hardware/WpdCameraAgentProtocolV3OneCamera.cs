using System.Text.Json;

namespace A0CameraStitcher.M3.Foundation.Hardware;

// The capture of one camera of a0.camera-agent.wpd-dual.v3 (#351): the operation `oneCameraCapture` that lists the cameras a capture of
// one camera may be asked for and the sentence of each button, the optional press `CaptureOne` that asks for it, and the optional field
// `oneCamera` of a result. The names of the operation and of the press and the codes of the press are with the other names of the
// agreement in WpdCameraAgentProtocolV3.cs; the writer of the press, the reader of the answer and the rules of a result of one camera
// are here.
//
// The answer says for each button whether a press of CaptureOne would be taken now, and the sentence that says why not when it would
// not. The Agent makes it from the function that judges the press (the rule of CapturePair with the same seven codes, except that a
// capture of one camera does not wait for the composite), and with the sentence that the CapturePair row says in the same situation.

public static partial class WpdCameraAgentProtocolV3Codec
{
    // ---- the press -----------------------------------------------------------------------------------

    /// <summary>The cameras a capture of one camera may be asked for (#351). Takes no field.</summary>
    public static string CreateOneCameraCaptureRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV3.Operations.OneCameraCapture, static _ => { });

    /// <summary>
    /// A capture of one camera. <paramref name="seenSerial"/> is the placement serial of the picture that was on the screen when the
    /// person pressed, as for a pair capture. Written only for a person's press.
    /// </summary>
    public static string CreateCaptureOnePressRequest(
        string requestId,
        string pressId,
        string cameraAlias,
        int seenSerial,
        IReadOnlyList<string> registeredAliases)
    {
        ValidateCaptureOnePress(cameraAlias, seenSerial, registeredAliases);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV3.PressNames.CaptureOne);
            writer.WriteString("pressId", pressId);
            writer.WriteString("cameraAlias", cameraAlias);
            writer.WriteNumber("seenSerial", seenSerial);
        });
    }

    /// <summary>
    /// The checks of a press of the capture of one camera before anything is written: the camera is one of
    /// <paramref name="registeredAliases"/> and the serial is not negative. A violation is thrown with the code the Agent would
    /// refuse with.
    /// </summary>
    public static void ValidateCaptureOnePress(string cameraAlias, int seenSerial, IReadOnlyList<string> registeredAliases)
    {
        ArgumentNullException.ThrowIfNull(cameraAlias);
        RequireRegisteredAliases(registeredAliases);
        RequireCaptureOneShape(cameraAlias, seenSerial);
        if (!registeredAliases.Contains(cameraAlias, StringComparer.Ordinal))
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownCameraAlias, "The camera of the capture of one camera is not a registered camera.");
        }
    }

    private static void RequireCaptureOneShape(string cameraAlias, int seenSerial)
    {
        if (!IsValidAlias(cameraAlias))
        {
            throw Violation(
                WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType,
                "A press of the capture of one camera has a camera alias of the form CAM- and a letter.");
        }

        ValidateSeenSerial(seenSerial);
    }

    // The fields of the payload of a press of the capture of one camera, in the order they are written. The acceptance repeats them.
    private static string[] CaptureOneFieldNames() => ["press", "pressId", "cameraAlias", "seenSerial"];

    // The acceptance repeats the press: the camera and the serial of the picture that was on the screen.
    private static bool CaptureOneAnswerDiffers(Dictionary<string, JsonElement> fields, WpdV3PressResult sent) =>
        !string.Equals(ReadString(fields["cameraAlias"], "cameraAlias"), sent.CameraAlias, StringComparison.Ordinal) ||
        ReadInt(fields["seenSerial"], "seenSerial") != sent.SeenSerial;

    private static bool CaptureOneShapeIsValid(WpdV3PressResult sent)
    {
        try
        {
            RequireCaptureOneShape(sent.CameraAlias ?? string.Empty, sent.SeenSerial ?? -1);
            return true;
        }
        catch (HardwareProtocolViolationException)
        {
            return false;
        }
    }

    // ---- the answer ----------------------------------------------------------------------------------

    /// <summary>
    /// Reads the answer to <c>oneCameraCapture</c> (#351). An Agent built without the capture of one camera refuses with
    /// <c>UnsupportedOperation</c>, which is returned as a refusal: the app then shows no button of its own for one camera.
    /// <paramref name="registeredAliases"/> is the list of the accepted <c>hello</c>: the answer lists some of them, each once, in
    /// that order. An answer that breaks one rule is a violation, and no part of it is handed on.
    /// </summary>
    public static WpdV3Reply<WpdV3OneCameraCapture> DeserializeOneCameraCaptureResponse(
        string json,
        string expectedRequestId,
        IReadOnlyList<string> registeredAliases)
    {
        RequireRegisteredAliases(registeredAliases);
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3OneCameraCapture>.Refused(ReadRefusal(envelope, CommonRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.OneCameraCapture);
        return WpdV3Reply<WpdV3OneCameraCapture>.Accepted(ReadOneCameraCapture(envelope.Payload, registeredAliases));
    }

    private static WpdV3OneCameraCapture ReadOneCameraCapture(JsonElement element, IReadOnlyList<string> registeredAliases)
    {
        var fields = ReadExactObject(element, "cameras");
        var elements = ReadArray(fields["cameras"], "cameras");
        if (elements.Count < 1 || elements.Count > registeredAliases.Count)
        {
            throw Violation("InvalidPayload", "The capture of one camera lists at least one camera and no more than hello has.");
        }

        var buttons = new List<WpdV3OneCameraButton>(elements.Count);
        var next = 0;
        foreach (var buttonElement in elements)
        {
            var button = ReadExactObject(buttonElement, "alias", "button", "capture");
            var alias = ReadString(button["alias"], "alias");

            // The cameras are cameras of hello, once each, in its order: the list is hello's list with some cameras left out.
            var position = -1;
            for (var index = next; index < registeredAliases.Count; index++)
            {
                if (string.Equals(registeredAliases[index], alias, StringComparison.Ordinal))
                {
                    position = index;
                    break;
                }
            }

            if (position < 0)
            {
                throw Violation("InvalidPayload", "The cameras of the capture of one camera are not cameras of hello, once each, in its order.");
            }

            next = position + 1;
            var sentence = ReadHoldText(button["button"], "button");
            if (!TextNamesOnlyAlias(sentence, alias))
            {
                throw Violation("InvalidPayload", "The button of a camera names that camera and no other.");
            }

            var capture = ReadExactObject(button["capture"], "allowed", "reason");
            var allowed = ReadBool(capture["allowed"], "allowed");
            var reason = ReadDisplayText(capture["reason"], "reason", allowEmpty: true);
            if (allowed != (reason.Length == 0))
            {
                throw Violation("InvalidPayload", "A capture of one camera has a reason exactly when it is not allowed.");
            }

            buttons.Add(new WpdV3OneCameraButton { Alias = alias, Button = sentence, CaptureAllowed = allowed, CaptureReason = reason });
        }

        return new WpdV3OneCameraCapture { Buttons = buttons };
    }

    // True when the sentence names a camera alias (CAM- and an ASCII letter, in any case) at least once and every such name is exactly
    // the alias. A button that says another camera, or says its camera in another case, is the wrong button. Every start position is
    // tried, so names that overlap (CAM-CAM-A) are both counted. This is the same scan as the C++ codec's, and it compares ASCII only,
    // so the UTF-16 text here and the UTF-8 bytes there give the same answer.
    private static bool TextNamesOnlyAlias(string text, string alias)
    {
        var named = false;
        for (var index = 0; index + 4 < text.Length; index++)
        {
            if (text[index] is 'C' or 'c' && text[index + 1] is 'A' or 'a' && text[index + 2] is 'M' or 'm' &&
                text[index + 3] == '-' && char.IsAsciiLetter(text[index + 4]))
            {
                if (!text.AsSpan(index, 5).Equals(alias, StringComparison.Ordinal))
                {
                    return false;
                }

                named = true;
            }
        }

        return named;
    }

    // ---- the result ----------------------------------------------------------------------------------

    // The field `oneCamera` of a result: a string of the form of a camera alias. Whether the camera is registered, and the other rules
    // of the result, are checked once the whole result is read (RequireOneCameraResult).
    private static string ReadOneCameraAlias(JsonElement element)
    {
        var alias = ReadString(element, "oneCamera");
        if (!IsValidAlias(alias))
        {
            throw Violation("InvalidPayload", "The camera of a result of one camera has the form CAM- and a letter.");
        }

        return alias;
    }

    // The rules of a result that has the field `oneCamera` (#351). They come on top of the rules every result keeps, and a result
    // without the field is not looked at here. The camera is a registered one; the result is not a composite and offers the retake
    // choice only; it has no warning, no gate, no tolerance, no seam column and nothing of a composite's decision; and it holds the
    // original of that camera when it was saved (kind originalsOnly) and no image when it was not (kind none).
    private static void RequireOneCameraResult(WpdV3CaptureResult result, IReadOnlyList<string> registeredAliases)
    {
        if (result.OneCamera is not { } camera)
        {
            return;
        }

        var saved = result.Kind == WpdV3ResultKind.OriginalsOnly;
        var original = result.Images.Count == 1 ? result.Images[0] : null;
        if (!IsValidAlias(camera) ||
            !registeredAliases.Contains(camera, StringComparer.Ordinal) ||
            result.Kind == WpdV3ResultKind.Composite ||
            result.Choices.Count != 1 || result.Choices[0] != WpdV3Choice.Retake ||
            result.Warnings.Count > 0 ||
            result.SeamColumn is not null ||
            result.Record.Gate is not null || result.Record.Tolerance is not null ||
            !string.Equals(result.Record.Decision, "none", StringComparison.Ordinal) ||
            !string.Equals(result.Record.PhotoCorrection, "not-given", StringComparison.Ordinal) ||
            result.Record.OverLine)
        {
            throw Violation(
                "InvalidPayload",
                "A result of one camera names a registered camera, offers the retake choice only, and has no composite, warning, gate, tolerance, seam column or decision.");
        }

        if (saved
            ? original is not { Role: WpdV3ImageRole.Original } || !string.Equals(original.CameraAlias, camera, StringComparison.Ordinal)
            : result.Images.Count != 0)
        {
            throw Violation(
                "InvalidPayload",
                "A result of one camera that was saved holds the original of that camera only, and one that was not saved holds no image.");
        }
    }
}
