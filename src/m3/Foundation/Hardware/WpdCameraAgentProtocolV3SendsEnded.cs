using System.Text.Json;

namespace A0CameraStitcher.M3.Foundation.Hardware;

// The optional operation `readSendsEnded` of a0.camera-agent.wpd-dual.v3 (#451): whether the Agent will send nothing more to any camera.
// It has no press and takes no field. The Agent alone knows it: the app asks only when it is closing and the live start is no longer
// offered, and closes the window without ending the Agent when the answer is true (the Agent is never ended by force). The names of the
// operation and of the result code are with the other names of the agreement in WpdCameraAgentProtocolV3.cs; the types, the writer of the
// request and the reader of the answer are here.
//
// The reader makes the checks that the answer decides alone: the one field `ended` is there exactly once and is a boolean. That the answer
// does not go back from true to false within one Agent is the Agent's to keep, and a read of a later moment is not tied to an earlier one
// here: `readSendsEnded` and `state` are two reads that may be made at different moments.

/// <summary>The answer to the operation <c>readSendsEnded</c>.</summary>
public sealed record WpdV3SendsEnded
{
    /// <summary>
    /// True when the Agent will send nothing more to any camera and nothing it does is still going on (no capture, no preparation of the
    /// recording destination, no write of the settings, no calibration at work). The Agent decides it alone; the app does not infer it from
    /// the presses it is offered.
    /// </summary>
    public required bool Ended { get; init; }
}

public static partial class WpdCameraAgentProtocolV3Codec
{
    // The refusals of the operation readSendsEnded: it takes no field and names no camera.
    private static readonly string[] SendsEndedRefusalCodes = [.. CommonRefusalCodes];

    /// <summary>Whether the Agent has ended what it sends to the cameras (#451). Takes no field.</summary>
    public static string CreateSendsEndedRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV3.Operations.SendsEnded, static _ => { });

    /// <summary>
    /// Reads the answer to <c>readSendsEnded</c> (#451). An Agent built without it refuses with <c>UnsupportedOperation</c>, which is
    /// returned as a refusal: the app then closes as it did before the operation existed. An answer that breaks one rule is a violation,
    /// and no part of it is handed on.
    /// </summary>
    public static WpdV3Reply<WpdV3SendsEnded> DeserializeSendsEndedResponse(string json, string expectedRequestId)
    {
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3SendsEnded>.Refused(ReadRefusal(envelope, SendsEndedRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.SendsEnded);
        return WpdV3Reply<WpdV3SendsEnded>.Accepted(ReadSendsEnded(envelope.Payload));
    }

    private static WpdV3SendsEnded ReadSendsEnded(JsonElement element)
    {
        var fields = ReadExactObject(element, "ended");
        return new WpdV3SendsEnded { Ended = ReadBool(fields["ended"], "ended") };
    }
}
