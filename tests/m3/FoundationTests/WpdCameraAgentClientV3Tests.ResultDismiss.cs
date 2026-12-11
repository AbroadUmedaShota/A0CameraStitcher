using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The client's part of the put-away of the result screen (#449): the press <c>DismissResult</c>. The answers are built in code. The waits
/// of the call, the call that is not sent again after a failed transport, and the call that is not written before an accepted hello are
/// covered with the other calls in the tests of the whole client.
/// </summary>
static partial class WpdCameraAgentClientV3Tests
{
    // A press of the put-away that the client accepts.
    private static readonly WpdV3DismissResultPress DismissResultPressForCalls = new() { RunId = "run-111-1" };

    // The press is one request with a press ID of its own and exactly the three fields of the agreement; a press that the codec refuses is
    // refused before a press ID is made and before anything is written; and a refusal of the Agent is an answer that is not sent again.
    public static async Task ResultDismissIsPressedOnceWithAPressIdOfItsOwnAsync()
    {
        var ids = new CountingPressIds();
        string? refuse = null;
        var transport = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            return OperationOf(request) switch
            {
                "press" when refuse is not null => WpdCameraAgentProtocolV3Tests.ResultDismissRefused(refuse, requestId),
                "press" => AcceptedPressEcho(request),
                _ => AnswerLikeAnAgent(request),
            };
        });
        var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
        var dismiss = (IWpdResultDismissClient)client;

        var pressIds = new List<string>();
        for (var count = 1; count <= 2; count++)
        {
            var before = transport.Requests.Count;
            var answer = await dismiss.DismissResultAsync(DismissResultPressForCalls);
            Check.True(
                answer.Succeeded && answer.Value!.Press == WpdV3Press.DismissResult && answer.Value.DismissResult == DismissResultPressForCalls,
                "The press is taken and repeated.");
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(count, ids.Count);
            var written = JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject();
            Check.SequenceEqual(new[] { "press", "pressId", "runId" }, written.Select(pair => pair.Key));
            Check.Equal("DismissResult", written["press"]!.GetValue<string>());
            Check.Equal(DismissResultPressForCalls.RunId, written["runId"]!.GetValue<string>());
            pressIds.Add(written["pressId"]!.GetValue<string>());
        }

        Check.Equal(2, pressIds.Distinct().Count());

        // A press that the codec refuses is refused before a press ID is made and before anything is written.
        var sent = transport.Requests.Count;
        foreach (var run in new[] { "latest", string.Empty, "run-1" })
        {
            await Check.ThrowsAsync<HardwareProtocolViolationException>(() => dismiss.DismissResultAsync(new WpdV3DismissResultPress { RunId = run }));
        }

        await Check.ThrowsAsync<ArgumentNullException>(() => dismiss.DismissResultAsync(null!));
        Check.Equal(2, ids.Count);
        Check.Equal(sent, transport.Requests.Count);
        Check.False(client.IsDistrusted, "A press the client refused to write is not the Agent's fault.");

        // An Agent without the part refuses the press as unknown: one request, an answer, and the Agent is not distrusted. Nothing is sent
        // again, and the press ID that was used is spent.
        refuse = "UnknownPress";
        var beforeRefusal = transport.Requests.Count;
        var refused = await dismiss.DismissResultAsync(DismissResultPressForCalls);
        Check.True(!refused.Succeeded && refused.Refusal!.ResultCode == "UnknownPress", "The refusal is an answer.");
        Check.Equal(beforeRefusal + 1, transport.Requests.Count);
        Check.Equal(3, ids.Count);
        Check.False(client.IsDistrusted, "A refusal that the press has does not distrust the Agent.");

        // A refusal that the press does not have breaks the agreement and distrusts the Agent.
        refuse = "PressNotAllowed";
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => dismiss.DismissResultAsync(DismissResultPressForCalls));
        Check.True(client.IsDistrusted, "A refusal that the press does not have distrusts the Agent.");
    }
}
