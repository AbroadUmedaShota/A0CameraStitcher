using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The client's part of the AF frame move from the joined picture (#442): the read of <c>afAreaJoined</c> and the presses
/// <c>MoveAfAreaJoined</c> and <c>FocusAfterJoinedMove</c>. The answers are built in code. The waits of the calls and the calls that are
/// not written before an accepted hello are covered with the other calls in the tests of the whole client.
/// </summary>
static partial class WpdCameraAgentClientV3Tests
{
    private static string AcceptedPressEcho(string request) =>
        WpdCameraAgentProtocolV3Tests.Mutate("press-start.response.json", root =>
        {
            root["requestId"] = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            root["payload"] = JsonNode.Parse(request)!["payload"]!.DeepClone();
        });

    // An Agent without the joined AF area refuses the read as unknown: a refusal, not a fault of the Agent, and the caller shows no
    // move. One with it answers where a click may be sent. The read is one request that takes no field, makes no press ID and changes
    // nothing; an answer that breaks the agreement is a violation and distrusts the Agent.
    public static async Task AfAreaJoinedIsReadOrRefusedAsUnsupportedAsync()
    {
        foreach (var offered in new[] { false, true })
        {
            var ids = new CountingPressIds();
            var transport = new ScriptedTransport(request =>
            {
                var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                if (OperationOf(request) != "afAreaJoined")
                {
                    return AnswerLikeAnAgent(request);
                }

                return offered
                    ? WpdCameraAgentProtocolV3Tests.AfAreaJoinedAnswer(WpdCameraAgentProtocolV3Tests.AfAreaJoinedPayload(), requestId)
                    : WpdCameraAgentProtocolV3Tests.Mutate("af-area-joined-unsupported.response.json", root => root["requestId"] = requestId);
            });
            var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
            var before = transport.Requests.Count;
            var reply = await ((IWpdAfAreaJoinedClient)client).ReadAfAreaJoinedAsync();
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(0, ids.Count);
            Check.Equal("afAreaJoined", OperationOf(transport.Requests[^1]));
            Check.Equal(0, JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject().Count);
            Check.False(client.IsDistrusted, $"offered {offered}: reading the joined AF area does not distrust the Agent.");
            if (!offered)
            {
                Check.True(!reply.Succeeded && reply.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the joined AF area refuses it as unknown.");
                continue;
            }

            Check.True(reply.Succeeded, "An answer that is right is read as an acceptance.");
            Check.SequenceEqual(client.RegisteredAliases, reply.Value!.Cameras.Select(camera => camera.Alias));
            Check.True(reply.Value.Cameras[0].FocusMark == true && reply.Value.Cameras[1].FocusMark == false, "The focus marks are handed on as they were read.");
        }

        // An answer that breaks the agreement: a missing camera is not handed on, and the Agent is distrusted.
        var broken = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            if (OperationOf(request) != "afAreaJoined")
            {
                return AnswerLikeAnAgent(request);
            }

            var payload = WpdCameraAgentProtocolV3Tests.AfAreaJoinedPayload();
            payload["cameras"]!.AsArray().RemoveAt(1);
            return WpdCameraAgentProtocolV3Tests.AfAreaJoinedAnswer(payload, requestId);
        });
        var distrusted = await AcceptedClientAsync(broken);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdAfAreaJoinedClient)distrusted).ReadAfAreaJoinedAsync());
        Check.True(distrusted.IsDistrusted, "An answer that breaks the agreement distrusts the Agent.");
    }

    // A click is one request with a new press ID and exactly the eight fields of the press, naming no camera; the second click is one
    // request with a new press ID and no field but its name and its ID. A press that the codec refuses is refused before a press ID is
    // made and before anything is written, and a refusal of the Agent is an answer.
    public static async Task AfAreaJoinedIsMovedAndFocusedByPressesAsync()
    {
        var ids = new CountingPressIds();
        var refuseNext = false;
        var transport = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            return OperationOf(request) switch
            {
                "afAreaJoined" => WpdCameraAgentProtocolV3Tests.AfAreaJoinedAnswer(WpdCameraAgentProtocolV3Tests.AfAreaJoinedPayload(), requestId),
                "press" when refuseNext => WpdCameraAgentProtocolV3Tests.Mutate(
                    "refuse-capture-live-not-running.response.json", root =>
                    {
                        root["requestId"] = requestId;
                        WpdCameraAgentProtocolV3Tests.Put(root, "code", "focusUnavailable");
                    }),
                "press" => AcceptedPressEcho(request),
                _ => AnswerLikeAnAgent(request),
            };
        });
        var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
        var joinedClient = (IWpdAfAreaJoinedClient)client;
        var shown = (await joinedClient.ReadAfAreaJoinedAsync()).Value!;

        // The press of the first click carries the picture that was on the screen and the pixel.
        var before = transport.Requests.Count;
        var click = new WpdV3AfAreaJoinedPress
        {
            SeenFrame = shown.FrameNumber,
            SeenSerial = shown.PlacementSerial,
            FrameWidth = shown.FrameWidth,
            FrameHeight = shown.FrameHeight,
            X = 480,
            Y = 200,
        };
        var answer = await joinedClient.MoveJoinedAfAreaAsync(click);
        Check.True(
            answer.Succeeded && answer.Value!.AfAreaJoined == click && answer.Value.Press == WpdV3Press.MoveAfAreaJoined,
            "The press is taken and repeated.");
        Check.Equal(before + 1, transport.Requests.Count);
        Check.Equal(1, ids.Count);
        var written = JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject();
        Check.Equal("MoveAfAreaJoined", written["press"]!.GetValue<string>());
        Check.Equal(shown.FrameNumber, written["seenFrame"]!.GetValue<int>());
        Check.Equal(shown.PlacementSerial, written["seenSerial"]!.GetValue<long>());
        Check.Equal(shown.FrameWidth, written["frameWidth"]!.GetValue<int>());
        Check.Equal(shown.FrameHeight, written["frameHeight"]!.GetValue<int>());
        Check.Equal(480, written["x"]!.GetValue<int>());
        Check.Equal(200, written["y"]!.GetValue<int>());
        Check.Equal(8, written.Count);
        Check.True(written["cameraAlias"] is null, "The press names no camera.");

        // The press of the second click has no field but its name and its ID, and a press ID of its own.
        var focusBefore = transport.Requests.Count;
        var focused = await joinedClient.FocusAfterJoinedMoveAsync();
        Check.True(focused.Succeeded && focused.Value!.Press == WpdV3Press.FocusAfterJoinedMove && focused.Value.AfAreaJoined is null, "The second press is taken and repeated.");
        Check.Equal(focusBefore + 1, transport.Requests.Count);
        Check.Equal(2, ids.Count);
        var focusWritten = JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject();
        Check.Equal("FocusAfterJoinedMove", focusWritten["press"]!.GetValue<string>());
        Check.Equal(2, focusWritten.Count);
        Check.True(focusWritten["pressId"]!.GetValue<string>() != written["pressId"]!.GetValue<string>(), "Each press has a press ID of its own.");

        // A press that the codec refuses is refused before a press ID is made and before anything is written.
        var sent = transport.Requests.Count;
        foreach (var wrong in new[]
        {
            click with { X = click.FrameWidth },
            click with { Y = -1 },
            click with { SeenFrame = 0 },
            click with { SeenSerial = -1 },
            click with { SeenSerial = WpdCameraAgentProtocolV3.MaximumJoinedSerial + 1 },
            click with { FrameWidth = 1025 },
        })
        {
            await Check.ThrowsAsync<HardwareProtocolViolationException>(() => joinedClient.MoveJoinedAfAreaAsync(wrong));
        }

        await Check.ThrowsAsync<ArgumentNullException>(() => joinedClient.MoveJoinedAfAreaAsync(null!));
        Check.Equal(2, ids.Count);
        Check.Equal(sent, transport.Requests.Count);
        Check.False(client.IsDistrusted, "A press the client refused to write is not the Agent's fault.");

        // A refusal is an answer, with the sentence of the table of hello; the press ID it used is spent, and nothing is sent again.
        refuseNext = true;
        var refused = await joinedClient.MoveJoinedAfAreaAsync(click with { X = 481 });
        Check.Equal("PressNotAllowed", refused.Refusal!.ResultCode);
        Check.Equal("focusUnavailable", refused.Refusal.Code!);
        Check.Equal(
            WpdCameraAgentProtocolV3Tests.Hello().PressRefusals.Single(row => row.Code == "focusUnavailable").Text,
            refused.Refusal.Text!);
        Check.Equal(sent + 1, transport.Requests.Count);
        Check.Equal(3, ids.Count);
        var focusRefused = await joinedClient.FocusAfterJoinedMoveAsync();
        Check.Equal("focusUnavailable", focusRefused.Refusal!.Code!);
        Check.Equal(sent + 2, transport.Requests.Count);
        Check.Equal(4, ids.Count);
        Check.False(client.IsDistrusted, "A refusal does not distrust the Agent.");

        // An acceptance that repeats other fields than the press that was sent distrusts the Agent.
        refuseNext = false;
        static ScriptedTransport WrongAcceptance() => new(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            return OperationOf(request) == "press"
                ? WpdCameraAgentProtocolV3Tests.Mutate("press-start.response.json", root =>
                {
                    root["requestId"] = requestId;
                    root["payload"] = JsonNode.Parse(request)!["payload"]!.DeepClone();
                    root["payload"]!["pressId"] = new string('d', 32);
                })
                : AnswerLikeAnAgent(request);
        });
        var distrusted = await AcceptedClientAsync(WrongAcceptance());
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdAfAreaJoinedClient)distrusted).MoveJoinedAfAreaAsync(click));
        Check.True(distrusted.IsDistrusted, "An acceptance of another press distrusts the Agent.");
        var distrustedFocus = await AcceptedClientAsync(WrongAcceptance());
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdAfAreaJoinedClient)distrustedFocus).FocusAfterJoinedMoveAsync());
        Check.True(distrustedFocus.IsDistrusted, "An acceptance of another second press distrusts the Agent.");
    }
}
