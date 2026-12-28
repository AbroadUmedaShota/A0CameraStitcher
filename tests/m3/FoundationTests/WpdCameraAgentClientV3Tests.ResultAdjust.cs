using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The client's part of the hand adjustment of the result screen (#445): the read of <c>resultAdjust</c> and the press
/// <c>AdjustResult</c> with its four actions. The answers are built in code. The waits of the calls and the calls that are not written
/// before an accepted hello are covered with the other calls in the tests of the whole client.
/// </summary>
static partial class WpdCameraAgentClientV3Tests
{
    // An Agent without the hand adjustment refuses the read as unknown: a refusal, not a fault of the Agent, and the caller shows no
    // adjustment. One with it answers what is offered. The read is one request that takes no field, makes no press ID and changes
    // nothing; an answer that breaks the agreement is a violation and distrusts the Agent.
    public static async Task ResultAdjustIsReadOrRefusedAsUnsupportedAsync()
    {
        foreach (var offered in new[] { false, true })
        {
            var ids = new CountingPressIds();
            var transport = new ScriptedTransport(request =>
            {
                var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                if (OperationOf(request) != "resultAdjust")
                {
                    return AnswerLikeAnAgent(request);
                }

                return offered
                    ? WpdCameraAgentProtocolV3Tests.ResultAdjustAnswer(WpdCameraAgentProtocolV3Tests.ResultAdjustPayload(), requestId)
                    : WpdCameraAgentProtocolV3Tests.Mutate("result-adjust-unsupported.response.json", root => root["requestId"] = requestId);
            });
            var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
            var before = transport.Requests.Count;
            var reply = await ((IWpdResultAdjustClient)client).ReadResultAdjustAsync();
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(0, ids.Count);
            Check.Equal("resultAdjust", OperationOf(transport.Requests[^1]));
            Check.Equal(0, JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject().Count);
            Check.False(client.IsDistrusted, $"offered {offered}: reading the hand adjustment does not distrust the Agent.");
            if (!offered)
            {
                Check.True(!reply.Succeeded && reply.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the hand adjustment refuses it as unknown.");
                continue;
            }

            Check.True(reply.Succeeded, "An answer that is right is read as an acceptance.");
            Check.True(
                reply.Value!.Available && reply.Value.Status == WpdV3ResultAdjustStatus.Idle && reply.Value.AdjustSerial == 3 &&
                reply.Value.Allowed.Step && reply.Value.Allowed.Reset && reply.Value.Allowed.Remake && !reply.Value.Allowed.Keep,
                "The answer is handed on as it was read.");
        }

        // An answer that breaks the agreement: a button allowed while the composite is made again is not handed on, and the Agent is distrusted.
        var broken = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            if (OperationOf(request) != "resultAdjust")
            {
                return AnswerLikeAnAgent(request);
            }

            var payload = WpdCameraAgentProtocolV3Tests.ResultAdjustPayload();
            payload["status"] = "remaking";
            return WpdCameraAgentProtocolV3Tests.ResultAdjustAnswer(payload, requestId);
        });
        var distrusted = await AcceptedClientAsync(broken);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdResultAdjustClient)distrusted).ReadResultAdjustAsync());
        Check.True(distrusted.IsDistrusted, "An answer that breaks the agreement distrusts the Agent.");
    }

    // A press is one request with a new press ID and exactly the fields of its action, with no amount; a press that the codec refuses is
    // refused before a press ID is made and before anything is written, and a refusal of the Agent is an answer.
    public static async Task ResultAdjustIsPressedAsAStepAResetOrARemakeAsync()
    {
        var ids = new CountingPressIds();
        string? refuseCode = null;
        var transport = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            return OperationOf(request) switch
            {
                "press" when refuseCode is not null => WpdCameraAgentProtocolV3Tests.Mutate(
                    "refuse-capture-live-not-running.response.json", root =>
                    {
                        root["requestId"] = requestId;
                        WpdCameraAgentProtocolV3Tests.Put(root, "code", refuseCode);
                    }),
                "press" => AcceptedPressEcho(request),
                _ => AnswerLikeAnAgent(request),
            };
        });
        var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
        var adjustClient = (IWpdResultAdjustClient)client;

        // A step carries the direction and the size; a reset, a remake and a keep carry neither. Each press has a press ID of its own.
        var step = new WpdV3AdjustResultPress
        {
            Action = WpdV3ResultAdjustAction.Step,
            RunId = "run-111-1",
            SeenAdjustSerial = 3,
            Direction = WpdV3StepDirection.Right,
            Size = WpdV3StepSize.Fine,
        };
        var reset = new WpdV3AdjustResultPress { Action = WpdV3ResultAdjustAction.Reset, RunId = "run-111-1", SeenAdjustSerial = 4 };
        var remake = new WpdV3AdjustResultPress { Action = WpdV3ResultAdjustAction.Remake, RunId = "run-111-1", SeenAdjustSerial = 5 };
        var keep = new WpdV3AdjustResultPress { Action = WpdV3ResultAdjustAction.Keep, RunId = "run-111-1", SeenAdjustSerial = 6 };
        var pressIds = new List<string>();
        var count = 0;
        foreach (var (press, fieldCount, action) in new[] { (step, 7, "step"), (reset, 5, "reset"), (remake, 5, "remake"), (keep, 5, "keep") })
        {
            var before = transport.Requests.Count;
            var answer = await adjustClient.AdjustResultAsync(press);
            Check.True(
                answer.Succeeded && answer.Value!.AdjustResult == press && answer.Value.Press == WpdV3Press.AdjustResult,
                $"The {action} press is taken and repeated.");
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(++count, ids.Count);
            var written = JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject();
            Check.Equal("AdjustResult", written["press"]!.GetValue<string>());
            Check.Equal(action, written["action"]!.GetValue<string>());
            Check.Equal(press.RunId, written["runId"]!.GetValue<string>());
            Check.Equal(press.SeenAdjustSerial, written["seenAdjustSerial"]!.GetValue<int>());
            Check.Equal(fieldCount, written.Count);
            Check.True(written["cameraAlias"] is null, "The press names no camera.");
            Check.True(written["amount"] is null && written["x"] is null && written["y"] is null, "The press carries no amount.");
            pressIds.Add(written["pressId"]!.GetValue<string>());
        }

        Check.Equal(4, pressIds.Distinct().Count());

        // A press that the codec refuses is refused before a press ID is made and before anything is written.
        var sent = transport.Requests.Count;
        foreach (var wrong in new[]
        {
            step with { RunId = "latest" },
            step with { SeenAdjustSerial = -1 },
            step with { Direction = null },
            step with { Size = null },
            step with { Direction = (WpdV3StepDirection)99 },
            step with { Size = (WpdV3StepSize)99 },
            reset with { Direction = WpdV3StepDirection.Left },
            remake with { Size = WpdV3StepSize.Fine },
            keep with { Direction = WpdV3StepDirection.Left },
            keep with { Size = WpdV3StepSize.Fine },
            step with { Action = (WpdV3ResultAdjustAction)9 },
        })
        {
            await Check.ThrowsAsync<HardwareProtocolViolationException>(() => adjustClient.AdjustResultAsync(wrong));
        }

        await Check.ThrowsAsync<ArgumentNullException>(() => adjustClient.AdjustResultAsync(null!));
        Check.Equal(4, ids.Count);
        Check.Equal(sent, transport.Requests.Count);
        Check.False(client.IsDistrusted, "A press the client refused to write is not the Agent's fault.");

        // A refusal is an answer, with the sentence of the table of hello; the press ID it used is spent, and nothing is sent again.
        var hello = WpdCameraAgentProtocolV3Tests.Hello();
        foreach (var code in WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.AdjustResult])
        {
            refuseCode = code;
            var before = transport.Requests.Count;
            var refused = await adjustClient.AdjustResultAsync(remake);
            Check.Equal("PressNotAllowed", refused.Refusal!.ResultCode);
            Check.Equal(code, refused.Refusal.Code!);
            Check.Equal(hello.PressRefusals.Single(row => row.Code == code).Text, refused.Refusal.Text!);
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(++count, ids.Count);
            Check.False(client.IsDistrusted, "A refusal does not distrust the Agent.");
        }

        // A refusal of a press with a code that is not one of the press is a violation of the agreement and distrusts the Agent.
        refuseCode = "liveNotRunning";
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => adjustClient.AdjustResultAsync(reset));
        Check.True(client.IsDistrusted, "A code of another press distrusts the Agent.");

        // An acceptance that repeats other fields than the press that was sent distrusts the Agent.
        var wrongAcceptance = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            return OperationOf(request) == "press"
                ? WpdCameraAgentProtocolV3Tests.Mutate("press-start.response.json", root =>
                {
                    root["requestId"] = requestId;
                    root["payload"] = JsonNode.Parse(request)!["payload"]!.DeepClone();
                    root["payload"]!["seenAdjustSerial"] = 999;
                })
                : AnswerLikeAnAgent(request);
        });
        var distrusted = await AcceptedClientAsync(wrongAcceptance);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdResultAdjustClient)distrusted).AdjustResultAsync(step));
        Check.True(distrusted.IsDistrusted, "An acceptance of another press distrusts the Agent.");
    }
}
