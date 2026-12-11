using System.Text.Json;

namespace A0CameraStitcher.M3.Foundation.Hardware;

// The optional operation `afAreaMarks` of a0.camera-agent.wpd-dual.v3 (#442): the focus mark of the Live View header of each camera, for
// the colour of the AF frame on the picture of that camera. It has no press and takes no field. The names of the operation and of the
// result code are with the other names of the agreement in WpdCameraAgentProtocolV3.cs; the writer of the request and the reader of the
// answer are here.
//
// The reader makes the checks that the answer decides alone: the types, the cameras being the cameras of hello in its order, a frame
// number of 0 to 2,147,483,647, and a mark that is there exactly when the frame number is not 0. Whether the frame number is the one of
// the frame on the screen is the screen's to decide from the answer of `afArea`: the two are separate reads.

public static partial class WpdCameraAgentProtocolV3Codec
{
    /// <summary>The focus marks of an Agent built with them (#442). Takes no field.</summary>
    public static string CreateAfAreaMarksRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV3.Operations.AfAreaMarks, static _ => { });

    /// <summary>
    /// Reads the answer to <c>afAreaMarks</c> (#442). An Agent built without it refuses with <c>UnsupportedOperation</c>, which is
    /// returned as a refusal: the app then draws the frame of each camera without a mark. <paramref name="registeredAliases"/> is the
    /// list of the accepted <c>hello</c>: the answer has one entry for each of them, in that order. An answer that breaks one rule is a
    /// violation, and no part of it is handed on.
    /// </summary>
    public static WpdV3Reply<WpdV3AfAreaMarks> DeserializeAfAreaMarksResponse(
        string json,
        string expectedRequestId,
        IReadOnlyList<string> registeredAliases)
    {
        RequireRegisteredAliases(registeredAliases);
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3AfAreaMarks>.Refused(ReadRefusal(envelope, AfAreaMarksRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.AfAreaMarks);
        return WpdV3Reply<WpdV3AfAreaMarks>.Accepted(ReadAfAreaMarks(envelope.Payload, registeredAliases));
    }

    private static WpdV3AfAreaMarks ReadAfAreaMarks(JsonElement element, IReadOnlyList<string> registeredAliases)
    {
        var fields = ReadExactObject(element, "cameras");
        var elements = ReadArray(fields["cameras"], "cameras");
        if (elements.Count != registeredAliases.Count)
        {
            throw Violation("InvalidPayload", "The focus marks answer does not have one entry for each camera of hello.");
        }

        var cameras = new List<WpdV3AfAreaMarksCamera>(elements.Count);
        for (var index = 0; index < elements.Count; index++)
        {
            cameras.Add(ReadAfAreaMarksCamera(elements[index], registeredAliases[index]));
        }

        return new WpdV3AfAreaMarks { Cameras = cameras };
    }

    private static WpdV3AfAreaMarksCamera ReadAfAreaMarksCamera(JsonElement element, string expectedAlias)
    {
        var fields = ReadExactObject(element, "alias", "frameNumber", "focusMark");
        if (!string.Equals(ReadString(fields["alias"], "alias"), expectedAlias, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The cameras of the focus marks answer are not the cameras of hello, in its order.");
        }

        var frameNumber = ReadInt(fields["frameNumber"], "frameNumber");
        bool? focusMark = fields["focusMark"].ValueKind == JsonValueKind.Null ? null : ReadBool(fields["focusMark"], "focusMark");
        if (frameNumber < 0 || (frameNumber == 0) != (focusMark is null))
        {
            throw Violation(
                "InvalidPayload",
                "A focus mark has a frame number of 1 to 2,147,483,647, and a camera without a mark has the frame number 0.");
        }

        return new WpdV3AfAreaMarksCamera { Alias = expectedAlias, FrameNumber = frameNumber, FocusMark = focusMark };
    }
}
