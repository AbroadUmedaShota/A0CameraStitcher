using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The client's part of the AF area move (#351, #426): the read of <c>afArea</c> and the <c>MoveAfArea</c> press. The answers are built
/// in code. The waits of the two calls and the calls that are not written before an accepted hello are covered with the other calls in
/// the tests of the whole client.
/// </summary>
static partial class WpdCameraAgentClientV3Tests
{
    // An Agent without the AF area refuses the read as unknown: a refusal, not a fault of the Agent, and the caller shows no move. One
    // with it answers where a click may be sent. The read is one request that takes no field, makes no press ID and changes nothing;
    // an answer that breaks the agreement is a violation and distrusts the Agent.
    public static async Task AfAreaIsReadOrRefusedAsUnsupportedAsync()
    {
        foreach (var offered in new[] { false, true })
        {
            var ids = new CountingPressIds();
            var transport = new ScriptedTransport(request =>
            {
                var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                if (OperationOf(request) != "afArea")
                {
                    return AnswerLikeAnAgent(request);
                }

                return offered
                    ? WpdCameraAgentProtocolV3Tests.AfAreaAnswer(WpdCameraAgentProtocolV3Tests.AfAreaPayload(), requestId)
                    : WpdCameraAgentProtocolV3Tests.Mutate("af-area-unsupported.response.json", root => root["requestId"] = requestId);
            });
            var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
            var before = transport.Requests.Count;
            var reply = await ((IWpdAfAreaClient)client).ReadAfAreaAsync();
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(0, ids.Count);
            Check.Equal("afArea", OperationOf(transport.Requests[^1]));
            Check.Equal(0, JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject().Count);
            Check.False(client.IsDistrusted, $"offered {offered}: reading the AF area does not distrust the Agent.");
            if (!offered)
            {
                Check.True(!reply.Succeeded && reply.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the AF area refuses it as unknown.");
                continue;
            }

            Check.True(reply.Succeeded, "An answer that is right is read as an acceptance.");
            Check.SequenceEqual(client.RegisteredAliases, reply.Value!.Cameras.Select(camera => camera.Alias));
        }

        // An answer that breaks the agreement: cameras in another order than hello are not handed on, and the Agent is distrusted.
        var broken = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            if (OperationOf(request) != "afArea")
            {
                return AnswerLikeAnAgent(request);
            }

            var payload = WpdCameraAgentProtocolV3Tests.AfAreaPayload();
            payload["cameras"]!.AsArray().RemoveAt(1);
            return WpdCameraAgentProtocolV3Tests.AfAreaAnswer(payload, requestId);
        });
        var distrusted = await AcceptedClientAsync(broken);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdAfAreaClient)distrusted).ReadAfAreaAsync());
        Check.True(distrusted.IsDistrusted, "An answer that breaks the agreement distrusts the Agent.");
    }

    // A click is one request with a new press ID and exactly the eight fields of the press; a click that the codec refuses is refused
    // before a press ID is made and before anything is written, and a refusal of the Agent is an answer.
    public static async Task AfAreaIsMovedByAPressThatNamesTheClickedFrameAsync()
    {
        var ids = new CountingPressIds();
        var refuseNext = false;
        var transport = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            return OperationOf(request) switch
            {
                "afArea" => WpdCameraAgentProtocolV3Tests.AfAreaAnswer(WpdCameraAgentProtocolV3Tests.AfAreaPayload(), requestId),
                "press" when refuseNext => WpdCameraAgentProtocolV3Tests.Mutate(
                    "refuse-capture-live-not-running.response.json", root =>
                    {
                        root["requestId"] = requestId;
                        WpdCameraAgentProtocolV3Tests.Put(root, "code", "focusUnavailable");
                    }),
                _ => AnswerLikeAnAgent(request),
            };
        });
        var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
        var afClient = (IWpdAfAreaClient)client;
        var shown = (await afClient.ReadAfAreaAsync()).Value!.Cameras[0];

        // The press of a click is made from the entry that was on the screen.
        var before = transport.Requests.Count;
        var click = WpdAfAreaPresses.Click(shown, 300, 210);
        var answer = await afClient.MoveAfAreaAsync(click);
        Check.True(answer.Succeeded && answer.Value!.AfArea == click && answer.Value.Press == WpdV3Press.MoveAfArea, "The press is taken and repeated.");
        Check.Equal(before + 1, transport.Requests.Count);
        Check.Equal(1, ids.Count);
        var written = JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject();
        Check.Equal("MoveAfArea", written["press"]!.GetValue<string>());
        Check.Equal("CAM-A", written["cameraAlias"]!.GetValue<string>());
        Check.Equal(shown.FrameNumber, written["seenFrame"]!.GetValue<int>());
        Check.Equal(shown.FrameWidth, written["frameWidth"]!.GetValue<int>());
        Check.Equal(shown.FrameHeight, written["frameHeight"]!.GetValue<int>());
        Check.Equal(300, written["x"]!.GetValue<int>());
        Check.Equal(210, written["y"]!.GetValue<int>());
        Check.Equal(8, written.Count);

        // A press that the codec refuses is refused before a press ID is made and before anything is written.
        var sent = transport.Requests.Count;
        foreach (var wrong in new[]
        {
            click with { X = click.FrameWidth },
            click with { Y = -1 },
            click with { SeenFrame = 0 },
            click with { CameraAlias = "CAM-Z" },
            click with { CameraAlias = "cam-a" },
        })
        {
            await Check.ThrowsAsync<HardwareProtocolViolationException>(() => afClient.MoveAfAreaAsync(wrong));
        }

        await Check.ThrowsAsync<ArgumentNullException>(() => afClient.MoveAfAreaAsync(null!));
        Check.Equal(1, ids.Count);
        Check.Equal(sent, transport.Requests.Count);
        Check.False(client.IsDistrusted, "A press the client refused to write is not the Agent's fault.");

        // A refusal is an answer, with the sentence of the table of hello; the press ID it used is spent, and nothing is sent again.
        refuseNext = true;
        var refused = await afClient.MoveAfAreaAsync(click with { X = 301 });
        Check.Equal("PressNotAllowed", refused.Refusal!.ResultCode);
        Check.Equal("focusUnavailable", refused.Refusal.Code!);
        Check.Equal(
            WpdCameraAgentProtocolV3Tests.Hello().PressRefusals.Single(row => row.Code == "focusUnavailable").Text,
            refused.Refusal.Text!);
        Check.Equal(sent + 1, transport.Requests.Count);
        Check.Equal(2, ids.Count);
        Check.False(client.IsDistrusted, "A refusal does not distrust the Agent.");

        // An acceptance that repeats other fields than the press that was sent distrusts the Agent.
        refuseNext = false;
        var wrongAcceptance = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            return OperationOf(request) == "press"
                ? WpdCameraAgentProtocolV3Tests.Mutate("press-start.response.json", root =>
                {
                    root["requestId"] = requestId;
                    root["payload"] = JsonNode.Parse(request)!["payload"]!.DeepClone();
                    root["payload"]!["x"] = 99;
                })
                : AnswerLikeAnAgent(request);
        });
        var distrusted = await AcceptedClientAsync(wrongAcceptance);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdAfAreaClient)distrusted).MoveAfAreaAsync(click));
        Check.True(distrusted.IsDistrusted, "An acceptance of another press distrusts the Agent.");
    }
}
