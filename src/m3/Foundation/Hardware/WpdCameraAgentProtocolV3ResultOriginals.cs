using System.Text.Json;

namespace A0CameraStitcher.M3.Foundation.Hardware;

// The optional operation `resultOriginals` of a0.camera-agent.wpd-dual.v3 (#458): whether the saved originals of the result on the screen may
// be output as they are, which they are, and the name of the button and the sentence under it. It has no press and takes no field. The names of
// the operation and of the result code are with the other names of the agreement in WpdCameraAgentProtocolV3.cs; the writer of the request and
// the reader of the answer are here. The types of the answer are in WpdCameraAgentResultOriginalsV3.cs.
//
// The reader makes the checks that the answer decides alone, the ones of CheckWpdAgentV3ResultOriginals of the Agent's own codec: exactly the
// five items, the types, an answer that is not offered carries no run, no original and no sentence, an answer that is offered has a run, one or
// two originals and two sentences that may be shown, and every original has the role of an original (it is not on the wire), a camera, a
// 64-digit SHA-256 and a size of 1 or more, with no camera named twice. When the cameras of `hello` are given, every camera must be one of
// them. A violation names the rule and never a value of the answer: the sentences below are fixed. Whether the answer belongs to the result on
// the screen is the screen's to decide from the run and the originals of that result.

public static partial class WpdCameraAgentProtocolV3Codec
{
    /// <summary>The saved originals of the result on the screen, of an Agent built with it (#458). Takes no field.</summary>
    public static string CreateResultOriginalsRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV3.Operations.ResultOriginals, static _ => { });

    /// <summary>
    /// Reads the answer to <c>resultOriginals</c> (#458). An Agent built without it refuses with <c>UnsupportedOperation</c>, which is
    /// returned as a refusal: the app then offers no output of the originals. An answer that breaks one rule is a violation, and no part of
    /// it is handed on. <paramref name="registeredAliases"/> are the cameras of <c>hello</c>: when they are given, an original must name one
    /// of them; the client always gives them.
    /// </summary>
    public static WpdV3Reply<WpdV3ResultOriginals> DeserializeResultOriginalsResponse(
        string json,
        string requestId,
        IReadOnlyList<string>? registeredAliases = null)
    {
        using var envelope = ParseEnvelope(json, requestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3ResultOriginals>.Refused(ReadRefusal(envelope, ResultOriginalsRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.ResultOriginals);
        return WpdV3Reply<WpdV3ResultOriginals>.Accepted(ReadResultOriginals(envelope.Payload, registeredAliases));
    }

    private static WpdV3ResultOriginals ReadResultOriginals(JsonElement element, IReadOnlyList<string>? registeredAliases)
    {
        var fields = ReadExactObject(element, "offered", "runId", "originals", "label", "note");
        var offered = ReadBool(fields["offered"], "offered");

        string? runId = null;
        if (fields["runId"].ValueKind != JsonValueKind.Null)
        {
            runId = ReadString(fields["runId"], "runId");
            if (!IsValidRunId(runId))
            {
                throw Violation("InvalidPayload", "The run ID is not run-<digits>-<digits>.");
            }
        }

        var originalElements = ReadArray(fields["originals"], "originals");
        if (originalElements.Count > WpdCameraAgentProtocolV3.MaximumResultOriginals)
        {
            throw Violation("InvalidPayload", "The answer lists more originals than the agreed limit.");
        }

        var originals = new List<WpdV3Image>(originalElements.Count);
        var cameras = new HashSet<string>(StringComparer.Ordinal);
        foreach (var originalElement in originalElements)
        {
            var original = ReadExactObject(originalElement, "cameraAlias", "sha256", "bytes");
            var alias = ReadString(original["cameraAlias"], "cameraAlias");
            if (!IsValidAlias(alias) || (registeredAliases is not null && !registeredAliases.Contains(alias, StringComparer.Ordinal)))
            {
                throw Violation("InvalidPayload", "An original names a camera that is not a registered one.");
            }

            if (!cameras.Add(alias))
            {
                throw Violation("InvalidPayload", "Two originals name the same camera.");
            }

            var digest = ReadString(original["sha256"], "sha256");
            if (!IsValidSha256(digest))
            {
                throw Violation("InvalidPayload", "The digest of an original is not 64 hex digits.");
            }

            var bytes = ReadInt(original["bytes"], "bytes");
            if (bytes < 1)
            {
                throw Violation("InvalidPayload", "The byte count of an original is not positive.");
            }

            originals.Add(new WpdV3Image { Role = WpdV3ImageRole.Original, CameraAlias = alias, Sha256 = digest, Bytes = bytes });
        }

        var label = ReadDisplayText(fields["label"], "label", allowEmpty: true);
        var note = ReadDisplayText(fields["note"], "note", allowEmpty: true);

        // The rules that tie one item to another, the ones of CheckWpdAgentV3ResultOriginals of the Agent's own codec.
        if (!offered)
        {
            if (runId is not null || originals.Count > 0 || label.Length > 0 || note.Length > 0)
            {
                throw Violation("InvalidPayload", "An answer that is not offered has no run, no original and no sentence.");
            }
        }
        else if (runId is null || originals.Count < 1 || label.Length == 0 || note.Length == 0)
        {
            throw Violation("InvalidPayload", "An answer that is offered has a run, one or two originals, a name and a sentence.");
        }

        return new WpdV3ResultOriginals
        {
            Offered = offered,
            RunId = runId,
            Originals = originals,
            Label = label,
            Note = note,
        };
    }
}
