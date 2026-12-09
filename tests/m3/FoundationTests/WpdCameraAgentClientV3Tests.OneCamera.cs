using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The client's part of the capture of one camera (#351): the read of <c>oneCameraCapture</c> and the <c>CaptureOne</c> press. The
/// answers are built in code. The waits of the two calls and the calls that are not written before an accepted hello are covered with
/// the other calls in the tests of the whole client.
/// </summary>
static partial class WpdCameraAgentClientV3Tests
{
    // An Agent without the capture of one camera refuses the read as unknown: a refusal, not a fault of the Agent, and the caller shows no
    // button of its own. One with it lists the buttons. The read is one request that takes no field, makes no press ID and changes
    // nothing; an answer that breaks the agreement is a violation and distrusts the Agent.
    public static async Task OneCameraCaptureIsReadOrRefusedAsUnsupportedAsync()
    {
        foreach (var offered in new[] { false, true })
        {
            var ids = new CountingPressIds();
            var transport = new ScriptedTransport(request =>
            {
                var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                if (OperationOf(request) != "oneCameraCapture")
                {
                    return AnswerLikeAnAgent(request);
                }

                return offered
                    ? WpdCameraAgentProtocolV3Tests.OneCameraAnswer(WpdCameraAgentProtocolV3Tests.OneCameraPayload(), requestId)
                    : WpdCameraAgentProtocolV3Tests.Mutate("one-camera-unsupported.response.json", root => root["requestId"] = requestId);
            });
            var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
            var before = transport.Requests.Count;
            var reply = await ((IWpdOneCameraClient)client).ReadOneCameraCaptureAsync();
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(0, ids.Count);
            Check.Equal("oneCameraCapture", OperationOf(transport.Requests[^1]));
            Check.Equal(0, JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject().Count);
            Check.False(client.IsDistrusted, $"offered {offered}: reading the capture of one camera does not distrust the Agent.");
            if (!offered)
            {
                Check.True(!reply.Succeeded && reply.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the part refuses it as unknown.");
                continue;
            }

            Check.True(reply.Succeeded, "An answer that is right is read as an acceptance.");
            Check.SequenceEqual(client.RegisteredAliases, reply.Value!.Buttons.Select(button => button.Alias));
        }

        // An answer that breaks the agreement: a button that names another camera is not handed on, and the Agent is distrusted.
        var broken = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            if (OperationOf(request) != "oneCameraCapture")
            {
                return AnswerLikeAnAgent(request);
            }

            var payload = WpdCameraAgentProtocolV3Tests.OneCameraPayload();
            payload["cameras"]![0]!["button"] = "Placeholder button that shoots CAM-B only";
            return WpdCameraAgentProtocolV3Tests.OneCameraAnswer(payload, requestId);
        });
        var distrusted = await AcceptedClientAsync(broken);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdOneCameraClient)distrusted).ReadOneCameraCaptureAsync());
        Check.True(distrusted.IsDistrusted, "An answer that breaks the agreement distrusts the Agent.");
    }

    // A capture of one camera is one request with a new press ID and exactly the four fields of the press; a press that the codec refuses
    // is refused before a press ID is made and before anything is written, and a refusal of the Agent is an answer.
    public static async Task OneCameraIsCapturedByAPressThatNamesTheCameraAndTheSerialAsync()
    {
        var ids = new CountingPressIds();
        var refuseWith = string.Empty;
        var transport = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            return OperationOf(request) switch
            {
                "press" when refuseWith.Length > 0 => WpdCameraAgentProtocolV3Tests.Mutate(
                    "refuse-capture-live-not-running.response.json", root =>
                    {
                        root["requestId"] = requestId;
                        WpdCameraAgentProtocolV3Tests.Put(root, "code", refuseWith);
                    }),
                _ => AnswerLikeAnAgent(request),
            };
        });
        var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
        var oneClient = (IWpdOneCameraClient)client;

        var before = transport.Requests.Count;
        var answer = await oneClient.CaptureOneAsync("CAM-B", 7);
        Check.True(
            answer.Succeeded && answer.Value!.Press == WpdV3Press.CaptureOne && answer.Value.CameraAlias == "CAM-B" && answer.Value.SeenSerial == 7,
            "The press is taken and repeated.");
        Check.Equal(before + 1, transport.Requests.Count);
        Check.Equal(1, ids.Count);
        var written = JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject();
        Check.SequenceEqual(new[] { "press", "pressId", "cameraAlias", "seenSerial" }, written.Select(pair => pair.Key));
        Check.Equal("CaptureOne", written["press"]!.GetValue<string>());
        Check.Equal("CAM-B", written["cameraAlias"]!.GetValue<string>());
        Check.Equal(7, written["seenSerial"]!.GetValue<int>());

        // A press that the codec refuses is refused before a press ID is made and before anything is written.
        var sent = transport.Requests.Count;
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => oneClient.CaptureOneAsync("CAM-Z", 0));
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => oneClient.CaptureOneAsync("cam-a", 0));
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => oneClient.CaptureOneAsync("CAM-A", -1));
        await Check.ThrowsAsync<ArgumentNullException>(() => oneClient.CaptureOneAsync(null!, 0));
        Check.Equal(1, ids.Count);
        Check.Equal(sent, transport.Requests.Count);
        Check.False(client.IsDistrusted, "A press the client refused to write is not the Agent's fault.");

        // A refusal is an answer, with the sentence of the table of hello; the press ID it used is spent, and nothing is sent again.
        refuseWith = "seenSerialChanged";
        var refused = await oneClient.CaptureOneAsync("CAM-A", 8);
        Check.Equal("PressNotAllowed", refused.Refusal!.ResultCode);
        Check.Equal("seenSerialChanged", refused.Refusal.Code!);
        Check.Equal(
            WpdCameraAgentProtocolV3Tests.Hello().PressRefusals.Single(row => row.Code == "seenSerialChanged").Text,
            refused.Refusal.Text!);
        Check.Equal(sent + 1, transport.Requests.Count);
        Check.Equal(2, ids.Count);
        Check.False(client.IsDistrusted, "A refusal does not distrust the Agent.");

        // A code of another press is a violation and distrusts the Agent.
        refuseWith = "focusUnavailable";
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => oneClient.CaptureOneAsync("CAM-A", 9));
        Check.True(client.IsDistrusted, "A refusal code of another press distrusts the Agent.");

        // An acceptance that repeats other fields than the press that was sent distrusts the Agent.
        var wrongAcceptance = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            return OperationOf(request) == "press"
                ? WpdCameraAgentProtocolV3Tests.Mutate("press-start.response.json", root =>
                {
                    root["requestId"] = requestId;
                    root["payload"] = JsonNode.Parse(request)!["payload"]!.DeepClone();
                    root["payload"]!["cameraAlias"] = "CAM-B";
                })
                : AnswerLikeAnAgent(request);
        });
        var other = await AcceptedClientAsync(wrongAcceptance);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdOneCameraClient)other).CaptureOneAsync("CAM-A", 1));
        Check.True(other.IsDistrusted, "An acceptance of another press distrusts the Agent.");
    }
}
