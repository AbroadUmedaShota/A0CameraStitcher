using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The client's part of the overlap of the joined live picture (#454): the read of <c>compositeOverlap</c>. The answers are built in code.
/// The waits of the calls and the calls that are not written before an accepted hello are covered with the other calls in the tests of the
/// whole client.
/// </summary>
static partial class WpdCameraAgentClientV3Tests
{
    // An Agent without the overlap refuses the read as unknown: a refusal, not a fault of the Agent, and the caller paints no band. One with
    // it answers the rows of the picture. The read is one request that takes no field, makes no press ID and changes nothing; an answer that
    // breaks the agreement is a violation and distrusts the Agent, and a refusal that is the Agent's own (no picture) distrusts nothing.
    public static async Task CompositeOverlapIsReadOrRefusedAsUnsupportedAsync()
    {
        foreach (var answerKind in new[] { "unsupported", "offered", "unavailable", "too-large" })
        {
            var ids = new CountingPressIds();
            var transport = new ScriptedTransport(request =>
            {
                var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                if (OperationOf(request) != "compositeOverlap")
                {
                    return AnswerLikeAnAgent(request);
                }

                return answerKind switch
                {
                    "offered" => WpdCameraAgentProtocolV3Tests.CompositeOverlapAnswer(WpdCameraAgentProtocolV3Tests.CompositeOverlapPayload(), requestId),
                    "unavailable" => WpdCameraAgentProtocolV3Tests.Mutate("composite-overlap-unavailable.response.json", root => root["requestId"] = requestId),
                    "too-large" => WpdCameraAgentProtocolV3Tests.Mutate("composite-overlap-too-large.response.json", root => root["requestId"] = requestId),
                    _ => WpdCameraAgentProtocolV3Tests.Mutate("composite-overlap-unsupported.response.json", root => root["requestId"] = requestId),
                };
            });
            var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
            var before = transport.Requests.Count;
            var reply = await ((IWpdCompositeOverlapClient)client).ReadCompositeOverlapAsync();
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(0, ids.Count);
            Check.Equal("compositeOverlap", OperationOf(transport.Requests[^1]));
            Check.Equal(0, JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject().Count);
            Check.False(client.IsDistrusted, $"{answerKind}: reading the overlap does not distrust the Agent.");
            if (answerKind != "offered")
            {
                var expected = answerKind switch
                {
                    "unavailable" => "CompositeFrameUnavailable",
                    "too-large" => "CompositeFrameTooLarge",
                    _ => "UnsupportedOperation",
                };
                Check.True(!reply.Succeeded && reply.Refusal!.ResultCode == expected, $"{answerKind}: the refusal is handed on as it came.");
                continue;
            }

            Check.True(reply.Succeeded, "An answer that is right is read as an acceptance.");
            Check.Equal(16, reply.Value!.Height);
            Check.Equal(16, reply.Value.First.Count);
            Check.Equal(16, reply.Value.End.Count);
        }

        // An answer that breaks the agreement: a row whose end is at the seam column is not handed on, and the Agent is distrusted.
        var broken = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            if (OperationOf(request) != "compositeOverlap")
            {
                return AnswerLikeAnAgent(request);
            }

            var payload = WpdCameraAgentProtocolV3Tests.CompositeOverlapPayload();
            payload["end"]!.AsArray()[4] = 16;
            return WpdCameraAgentProtocolV3Tests.CompositeOverlapAnswer(payload, requestId);
        });
        var distrusted = await AcceptedClientAsync(broken);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdCompositeOverlapClient)distrusted).ReadCompositeOverlapAsync());
        Check.True(distrusted.IsDistrusted, "An answer that breaks the agreement distrusts the Agent.");
    }
}
