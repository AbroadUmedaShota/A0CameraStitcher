using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The client's part of the focus marks of the AF frames (#442): the read of <c>afAreaMarks</c>. The answers are built in code. The
/// waits of the calls and the calls that are not written before an accepted hello are covered with the other calls in the tests of the
/// whole client.
/// </summary>
static partial class WpdCameraAgentClientV3Tests
{
    // An Agent without the focus marks refuses the read as unknown: a refusal, not a fault of the Agent, and the caller draws the frames
    // without a mark. One with them answers one entry for each camera. The read is one request that takes no field, makes no press ID
    // and changes nothing; an answer that breaks the agreement is a violation and distrusts the Agent.
    public static async Task AfAreaMarksAreReadOrRefusedAsUnsupportedAsync()
    {
        foreach (var offered in new[] { false, true })
        {
            var ids = new CountingPressIds();
            var transport = new ScriptedTransport(request =>
            {
                var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                if (OperationOf(request) != "afAreaMarks")
                {
                    return AnswerLikeAnAgent(request);
                }

                return offered
                    ? WpdCameraAgentProtocolV3Tests.AfAreaMarksAnswer(WpdCameraAgentProtocolV3Tests.AfAreaMarksPayload(), requestId)
                    : WpdCameraAgentProtocolV3Tests.Mutate("af-area-marks-unsupported.response.json", root => root["requestId"] = requestId);
            });
            var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
            var before = transport.Requests.Count;
            var reply = await ((IWpdAfAreaMarksClient)client).ReadAfAreaMarksAsync();
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(0, ids.Count);
            Check.Equal("afAreaMarks", OperationOf(transport.Requests[^1]));
            Check.Equal(0, JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject().Count);
            Check.False(client.IsDistrusted, $"offered {offered}: reading the focus marks does not distrust the Agent.");
            if (!offered)
            {
                Check.True(!reply.Succeeded && reply.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the focus marks refuses them as unknown.");
                continue;
            }

            Check.True(reply.Succeeded, "An answer that is right is read as an acceptance.");
            Check.SequenceEqual(client.RegisteredAliases, reply.Value!.Cameras.Select(camera => camera.Alias));
            Check.True(reply.Value.Cameras[0].FocusMark == true && reply.Value.Cameras[1].FocusMark == false, "The focus marks are handed on as they were read.");
            Check.SequenceEqual(new[] { 21, 34 }, reply.Value.Cameras.Select(camera => camera.FrameNumber));
        }

        // An answer that breaks the agreement: a mark without a frame number is not handed on, and the Agent is distrusted.
        var broken = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            if (OperationOf(request) != "afAreaMarks")
            {
                return AnswerLikeAnAgent(request);
            }

            var payload = WpdCameraAgentProtocolV3Tests.AfAreaMarksPayload();
            payload["cameras"]!.AsArray()[0]!["frameNumber"] = 0;
            return WpdCameraAgentProtocolV3Tests.AfAreaMarksAnswer(payload, requestId);
        });
        var distrusted = await AcceptedClientAsync(broken);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdAfAreaMarksClient)distrusted).ReadAfAreaMarksAsync());
        Check.True(distrusted.IsDistrusted, "An answer that breaks the agreement distrusts the Agent.");
    }
}
