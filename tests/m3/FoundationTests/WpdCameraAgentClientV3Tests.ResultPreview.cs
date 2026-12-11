using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The client's part of the preview of the seam crops of the result screen (#446): the read of <c>resultPreview</c>. The answers are
/// built in code. The waits of the call and the calls that are not written before an accepted hello are covered with the other calls in
/// the tests of the whole client.
/// </summary>
static partial class WpdCameraAgentClientV3Tests
{
    // An Agent without the preview refuses the read as unknown: a refusal, not a fault of the Agent, and the caller keeps the saved
    // crops. One with it answers the state and, for a crop that was asked for and is shown, the picture. The read is one request that
    // makes no press ID and changes nothing; an answer that breaks the agreement is a violation and distrusts the Agent.
    public static async Task ResultPreviewIsReadOrRefusedAsUnsupportedAsync()
    {
        foreach (var offered in new[] { false, true })
        {
            var ids = new CountingPressIds();
            var transport = new ScriptedTransport(request =>
            {
                var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                if (OperationOf(request) != "resultPreview")
                {
                    return AnswerLikeAnAgent(request);
                }

                return offered
                    ? WpdCameraAgentProtocolV3Tests.ResultPreviewAnswer(WpdCameraAgentProtocolV3Tests.ResultPreviewPayload(), requestId)
                    : WpdCameraAgentProtocolV3Tests.Mutate("result-preview-unsupported.response.json", root => root["requestId"] = requestId);
            });
            var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
            var before = transport.Requests.Count;
            var reply = await ((IWpdResultPreviewClient)client).ReadResultPreviewAsync(WpdV3SeamCropSlot.Middle, 5);
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(0, ids.Count);
            Check.Equal("resultPreview", OperationOf(transport.Requests[^1]));
            var written = JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject();
            Check.SequenceEqual(new[] { "slot", "previewSerial" }, written.Select(pair => pair.Key));
            Check.Equal("middle", written["slot"]!.GetValue<string>());
            Check.Equal(5, written["previewSerial"]!.GetValue<int>());
            Check.False(client.IsDistrusted, $"offered {offered}: reading the preview does not distrust the Agent.");
            if (!offered)
            {
                Check.True(!reply.Succeeded && reply.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the preview refuses it as unknown.");
                continue;
            }

            Check.True(reply.Succeeded, "An answer that is right is read as an acceptance.");
            Check.True(
                reply.Value!.Status == WpdV3ResultPreviewStatus.Shown && reply.Value.PreviewSerial == 5 &&
                reply.Value.Crop is not null && reply.Value.Crop.Place.Slot == WpdV3SeamCropSlot.Middle && reply.Value.Crop.Jpeg.Length == 64,
                "The answer, picture included, is handed on as it was read.");
        }

        // The state only: no slot is asked for, the request says so, and the answer carries no picture.
        var stateTransport = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            return OperationOf(request) == "resultPreview"
                ? WpdCameraAgentProtocolV3Tests.ResultPreviewAnswer(WpdCameraAgentProtocolV3Tests.ResultPreviewPayload("drawing", withCrop: false), requestId)
                : AnswerLikeAnAgent(request);
        });
        var stateClient = await AcceptedClientAsync(stateTransport);
        var state = await ((IWpdResultPreviewClient)stateClient).ReadResultPreviewAsync(null, 5);
        var stateRequest = JsonNode.Parse(stateTransport.Requests[^1])!["payload"]!.AsObject();
        Check.True(stateRequest.ContainsKey("slot") && stateRequest["slot"] is null, "A read of the state only asks for no crop.");
        Check.True(state.Succeeded && state.Value!.Status == WpdV3ResultPreviewStatus.Drawing && state.Value.Crop is null, "The state is read with no picture.");

        // A request the codec refuses is refused before anything is written, and it is not the Agent's fault.
        var sent = stateTransport.Requests.Count;
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() =>
            ((IWpdResultPreviewClient)stateClient).ReadResultPreviewAsync((WpdV3SeamCropSlot)9, 5));
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() =>
            ((IWpdResultPreviewClient)stateClient).ReadResultPreviewAsync(WpdV3SeamCropSlot.Top, -1));
        Check.Equal(sent, stateTransport.Requests.Count);
        Check.False(stateClient.IsDistrusted, "A request the client refused to write is not the Agent's fault.");

        // An answer that breaks the agreement is not handed on, and the Agent is distrusted: a crop on a preview that is not shown, a crop
        // of another number than the one asked for, a crop of another slot, and a crop when none was asked for.
        var breaks = new (string Name, Func<JsonObject> Payload, WpdV3SeamCropSlot? Slot, int Serial)[]
        {
            ("a crop on a preview that is not shown", () =>
            {
                var payload = WpdCameraAgentProtocolV3Tests.ResultPreviewPayload();
                payload["status"] = "drawing";
                return payload;
            }, WpdV3SeamCropSlot.Middle, 5),
            ("a crop of another number", () => WpdCameraAgentProtocolV3Tests.ResultPreviewPayload(), WpdV3SeamCropSlot.Middle, 4),
            ("a crop of another slot", () => WpdCameraAgentProtocolV3Tests.ResultPreviewPayload(), WpdV3SeamCropSlot.Top, 5),
            ("a crop when none was asked for", () => WpdCameraAgentProtocolV3Tests.ResultPreviewPayload(), null, 5),
        };
        foreach (var (name, payload, slot, serial) in breaks)
        {
            var broken = new ScriptedTransport(request =>
            {
                var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                return OperationOf(request) == "resultPreview"
                    ? WpdCameraAgentProtocolV3Tests.ResultPreviewAnswer(payload(), requestId)
                    : AnswerLikeAnAgent(request);
            });
            var distrusted = await AcceptedClientAsync(broken);
            await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdResultPreviewClient)distrusted).ReadResultPreviewAsync(slot, serial));
            Check.True(distrusted.IsDistrusted, $"{name} distrusts the Agent.");
        }
    }
}
