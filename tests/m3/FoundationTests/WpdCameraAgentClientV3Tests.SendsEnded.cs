using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The client's part of the read of whether the Agent sends nothing more (#451): the read of <c>readSendsEnded</c>. The answers are built in
/// code. The waits of the calls are covered with the other calls in the tests of the whole client.
/// </summary>
static partial class WpdCameraAgentClientV3Tests
{
    // An Agent without the operation refuses the read as unknown: a refusal, not a fault of the Agent, and the app closes as it did before
    // the operation existed. One with it answers the one field. The read is one request that takes no field, makes no press ID and changes
    // nothing; an answer that breaks the agreement is a violation and distrusts the Agent.
    public static async Task SendsEndedIsReadOrRefusedAsUnsupportedAsync()
    {
        foreach (var mode in new[] { "ended", "running", "unsupported" })
        {
            var ids = new CountingPressIds();
            var transport = new ScriptedTransport(request =>
            {
                var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                if (OperationOf(request) != "readSendsEnded")
                {
                    return AnswerLikeAnAgent(request);
                }

                return mode switch
                {
                    "ended" => WpdCameraAgentProtocolV3Tests.SendsEndedAnswer(new JsonObject { ["ended"] = true }, requestId),
                    "running" => WpdCameraAgentProtocolV3Tests.SendsEndedAnswer(new JsonObject { ["ended"] = false }, requestId),
                    _ => WpdCameraAgentProtocolV3Tests.SendsEndedRefused("UnsupportedOperation", requestId),
                };
            });
            var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
            var before = transport.Requests.Count;
            var reply = await ((IWpdSendsEndedClient)client).ReadSendsEndedAsync();
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(0, ids.Count);
            Check.Equal("readSendsEnded", OperationOf(transport.Requests[^1]));
            Check.Equal(0, JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject().Count);
            Check.False(client.IsDistrusted, $"{mode}: reading whether the Agent sends nothing more does not distrust the Agent.");
            if (mode == "unsupported")
            {
                Check.True(!reply.Succeeded && reply.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the operation refuses it as unknown.");
                continue;
            }

            Check.True(reply.Succeeded, "An answer that is right is read as an acceptance.");
            Check.Equal(mode == "ended", reply.Value!.Ended);
        }

        // An answer that breaks the agreement is not handed on, and the Agent is distrusted. A distrusted Agent is not asked again.
        var broken = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            return OperationOf(request) != "readSendsEnded"
                ? AnswerLikeAnAgent(request)
                : WpdCameraAgentProtocolV3Tests.SendsEndedAnswer(new JsonObject { ["ended"] = "true" }, requestId);
        });
        var distrusted = await AcceptedClientAsync(broken);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdSendsEndedClient)distrusted).ReadSendsEndedAsync());
        Check.True(distrusted.IsDistrusted, "An answer that breaks the agreement distrusts the Agent.");
        var sentBeforeAsking = broken.Requests.Count;
        await Check.ThrowsAsync<InvalidOperationException>(() => ((IWpdSendsEndedClient)distrusted).ReadSendsEndedAsync());
        Check.Equal(sentBeforeAsking, broken.Requests.Count);

        // A refusal the operation does not have breaks the agreement as well.
        var notAllowed = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            return OperationOf(request) != "readSendsEnded"
                ? AnswerLikeAnAgent(request)
                : WpdCameraAgentProtocolV3Tests.SendsEndedRefused("PressNotAllowed", requestId);
        });
        var refusedWrongly = await AcceptedClientAsync(notAllowed);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdSendsEndedClient)refusedWrongly).ReadSendsEndedAsync());
        Check.True(refusedWrongly.IsDistrusted, "A refusal the operation does not have distrusts the Agent.");

        // Nothing is written before the Agent's hello was accepted.
        var silent = new ScriptedTransport(AnswerLikeAnAgent);
        var withoutHello = new WpdCameraAgentClientV3(silent);
        await Check.ThrowsAsync<InvalidOperationException>(() => ((IWpdSendsEndedClient)withoutHello).ReadSendsEndedAsync());
        Check.Equal(0, silent.Requests.Count);
    }
}
