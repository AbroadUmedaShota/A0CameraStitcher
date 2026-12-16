using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The client's part of the saved originals of the result on the screen (#458): the read of <c>resultOriginals</c>. The answers are built in
/// code. The waits of the calls and the calls that are not written before an accepted hello are covered with the other calls in the tests of
/// the whole client.
/// </summary>
static partial class WpdCameraAgentClientV3Tests
{
    // An Agent without the read refuses it as unknown: a refusal, not a fault of the Agent, and the caller offers no output of the originals.
    // One with it answers the originals or that nothing is offered. The read is one request that takes no field, makes no press ID and
    // changes nothing; an answer that breaks the agreement is a violation and distrusts the Agent.
    public static async Task ResultOriginalsIsReadOrRefusedAsUnsupportedAsync()
    {
        foreach (var answerKind in new[] { "unsupported", "offered", "not-offered" })
        {
            var ids = new CountingPressIds();
            var transport = new ScriptedTransport(request =>
            {
                var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                if (OperationOf(request) != "resultOriginals")
                {
                    return AnswerLikeAnAgent(request);
                }

                return answerKind switch
                {
                    "offered" => WpdCameraAgentProtocolV3Tests.ResultOriginalsAnswer(WpdCameraAgentProtocolV3Tests.ResultOriginalsPayload(), requestId),
                    "not-offered" => WpdCameraAgentProtocolV3Tests.ResultOriginalsAnswer(WpdCameraAgentProtocolV3Tests.ResultOriginalsNothingPayload(), requestId),
                    _ => WpdCameraAgentProtocolV3Tests.Mutate("result-originals-unsupported.response.json", root => root["requestId"] = requestId),
                };
            });
            var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
            var before = transport.Requests.Count;
            var reply = await ((IWpdResultOriginalsClient)client).ReadResultOriginalsAsync();
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(0, ids.Count);
            Check.Equal("resultOriginals", OperationOf(transport.Requests[^1]));
            Check.Equal(0, JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject().Count);
            Check.False(client.IsDistrusted, $"{answerKind}: reading the originals does not distrust the Agent.");
            if (answerKind == "unsupported")
            {
                Check.True(!reply.Succeeded && reply.Refusal!.ResultCode == "UnsupportedOperation", "The refusal of an Agent without the read is handed on as it came.");
                continue;
            }

            Check.True(reply.Succeeded, $"{answerKind}: an answer that is right is read as an acceptance.");
            if (answerKind == "offered")
            {
                Check.True(reply.Value!.Offered, "The originals are offered.");
                Check.Equal(2, reply.Value.Originals.Count);
                Check.Equal("CAM-A", reply.Value.Originals[0].CameraAlias!);
                Check.Equal("CAM-B", reply.Value.Originals[1].CameraAlias!);
                Check.Equal("run-111-1", reply.Value.RunId!);
            }
            else
            {
                Check.False(reply.Value!.Offered, "Nothing is offered.");
                Check.True(reply.Value.RunId is null && reply.Value.Originals.Count == 0, "The answer that offers nothing has no run and no original.");
            }
        }

        // An answer that breaks the agreement is not handed on, and the Agent is distrusted: a digest of the wrong length, and a camera that
        // hello did not list (the client gives the cameras of hello to the reader).
        foreach (var breakage in new[] { "digest", "camera" })
        {
            var broken = new ScriptedTransport(request =>
            {
                var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                if (OperationOf(request) != "resultOriginals")
                {
                    return AnswerLikeAnAgent(request);
                }

                var payload = WpdCameraAgentProtocolV3Tests.ResultOriginalsPayload();
                var first = payload["originals"]!.AsArray()[0]!.AsObject();
                if (breakage == "digest")
                {
                    first["sha256"] = first["sha256"]!.GetValue<string>()[1..];
                }
                else
                {
                    first["cameraAlias"] = "CAM-C";
                }

                return WpdCameraAgentProtocolV3Tests.ResultOriginalsAnswer(payload, requestId);
            });
            var distrusted = await AcceptedClientAsync(broken);
            await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdResultOriginalsClient)distrusted).ReadResultOriginalsAsync());
            Check.True(distrusted.IsDistrusted, $"{breakage}: an answer that breaks the agreement distrusts the Agent.");
        }
    }
}
