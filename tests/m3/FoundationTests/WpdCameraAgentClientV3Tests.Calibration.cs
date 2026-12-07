using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The client's part of the one-button recalibration (#351, #439): the read of <c>calibration</c> and the <c>Recalibration</c> press.
/// The answers are built in code, so the tests stand before the samples of the agreement exist. The waits of the two calls and the
/// calls that are not written before an accepted hello are covered with the other calls in the tests of the whole client.
/// </summary>
static partial class WpdCameraAgentClientV3Tests
{
    // An Agent without the recalibration refuses the read as unknown: a refusal, not a fault of the Agent, and the caller shows no
    // page of it. One with it answers the state of the flow. The read is one request that takes no field, makes no press ID and
    // changes nothing; an answer that breaks the agreement is a violation and distrusts the Agent.
    public static async Task CalibrationIsReadOrRefusedAsUnsupportedAsync()
    {
        foreach (var offered in new[] { false, true })
        {
            var ids = new CountingPressIds();
            var transport = new ScriptedTransport(request =>
            {
                var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                if (OperationOf(request) != "calibration")
                {
                    return AnswerLikeAnAgent(request);
                }

                return offered
                    ? WpdCameraAgentProtocolV3Tests.CalibrationAnswer(
                        WpdCameraAgentProtocolV3Tests.CalibrationPayload("guide", ["shootMat", "leave"], false), requestId)
                    : WpdCameraAgentProtocolV3Tests.Mutate("seam-view-unsupported.response.json", root => root["requestId"] = requestId);
            });
            var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
            var before = transport.Requests.Count;
            var reply = await ((IWpdCalibrationClient)client).ReadCalibrationAsync();
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(0, ids.Count);
            Check.Equal("calibration", OperationOf(transport.Requests[^1]));
            Check.Equal(0, JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject().Count);
            Check.False(client.IsDistrusted, $"offered {offered}: reading the calibration does not distrust the Agent.");
            if (!offered)
            {
                Check.True(!reply.Succeeded && reply.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the recalibration refuses it as unknown.");
                continue;
            }

            Check.True(reply.Succeeded, "An answer that is right is read as an acceptance.");
            Check.Equal(WpdV3CalibrationPhase.Guide, reply.Value!.Phase);
            Check.Equal(4, reply.Value.FlowSerial);
        }

        // An answer that breaks the agreement: the choices of another phase are not handed on, and the Agent is distrusted.
        var broken = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            return OperationOf(request) != "calibration"
                ? AnswerLikeAnAgent(request)
                : WpdCameraAgentProtocolV3Tests.CalibrationAnswer(
                    WpdCameraAgentProtocolV3Tests.CalibrationPayload("guide", ["shootDrawing", "leave"], false), requestId);
        });
        var distrusted = await AcceptedClientAsync(broken);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdCalibrationClient)distrusted).ReadCalibrationAsync());
        Check.True(distrusted.IsDistrusted, "An answer that breaks the agreement distrusts the Agent.");
    }

    // A press of the recalibration is one request with a new press ID, with exactly the fields of its action; a press with other
    // fields is refused before a press ID is made and before anything is written, and a refusal of the Agent is an answer.
    public static async Task RecalibrationIsPressedWithTheSerialsOfTheAnswerAsync()
    {
        var ids = new CountingPressIds();
        var refuseNext = false;
        var transport = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            return OperationOf(request) switch
            {
                "calibration" => WpdCameraAgentProtocolV3Tests.CalibrationAnswer(
                    WpdCameraAgentProtocolV3Tests.CalibrationPayload(
                        "result", ["use", "retake", "quit"], false, WpdCameraAgentProtocolV3Tests.CalibrationOutcome()),
                    requestId),
                "press" when refuseNext => WpdCameraAgentProtocolV3Tests.Mutate(
                    "refuse-capture-live-not-running.response.json", root =>
                    {
                        root["requestId"] = requestId;
                        WpdCameraAgentProtocolV3Tests.Put(root, "code", "seenSerialChanged");
                    }),
                _ => AnswerLikeAnAgent(request),
            };
        });
        var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
        var calibrationClient = (IWpdCalibrationClient)client;
        var shown = (await calibrationClient.ReadCalibrationAsync()).Value!;

        // The press of a choice names the serials of the answer that was on the screen.
        var before = transport.Requests.Count;
        var use = WpdRecalibrationPresses.Of(WpdV3RecalibrationAction.Use, shown);
        var answer = await calibrationClient.RecalibrationAsync(use);
        Check.True(answer.Succeeded && answer.Value!.Recalibration == use && answer.Value.Press == WpdV3Press.Recalibration, "The press is taken and repeated.");
        Check.Equal(before + 1, transport.Requests.Count);
        Check.Equal(1, ids.Count);
        var written = JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject();
        Check.Equal("Recalibration", written["press"]!.GetValue<string>());
        Check.Equal("use", written["action"]!.GetValue<string>());
        Check.Equal(shown.FlowSerial, written["seenFlowSerial"]!.GetValue<int>());
        Check.Equal(shown.Outcome!.OutcomeId, written["seenOutcomeId"]!.GetValue<int>());
        Check.Equal(5, written.Count);

        // The press that opens the flow carries no serial at all.
        var open = await calibrationClient.RecalibrationAsync(WpdRecalibrationPresses.Open());
        Check.True(open.Succeeded, "The opening press is taken.");
        Check.Equal(2, ids.Count);
        Check.Equal(3, JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject().Count);

        // Wrong fields are refused before a press ID is made and before anything is written.
        var sent = transport.Requests.Count;
        foreach (var wrong in new[]
        {
            new WpdV3RecalibrationPress { Action = WpdV3RecalibrationAction.Use, SeenFlowSerial = shown.FlowSerial },
            new WpdV3RecalibrationPress { Action = WpdV3RecalibrationAction.Open, SeenFlowSerial = shown.FlowSerial },
            new WpdV3RecalibrationPress { Action = WpdV3RecalibrationAction.Leave },
            WpdRecalibrationPresses.Quit(0, 1),
            new WpdV3RecalibrationPress { Action = (WpdV3RecalibrationAction)99 },
        })
        {
            await Check.ThrowsAsync<HardwareProtocolViolationException>(() => calibrationClient.RecalibrationAsync(wrong));
        }

        await Check.ThrowsAsync<ArgumentNullException>(() => calibrationClient.RecalibrationAsync(null!));
        Check.Equal(2, ids.Count);
        Check.Equal(sent, transport.Requests.Count);
        Check.False(client.IsDistrusted, "A press the client refused to write is not the Agent's fault.");

        // A refusal is an answer; the press ID it used is spent, and nothing is sent again.
        refuseNext = true;
        var refused = await calibrationClient.RecalibrationAsync(WpdRecalibrationPresses.Leave(shown.FlowSerial));
        Check.Equal("PressNotAllowed", refused.Refusal!.ResultCode);
        Check.Equal("seenSerialChanged", refused.Refusal.Code!);
        Check.Equal(sent + 1, transport.Requests.Count);
        Check.Equal(3, ids.Count);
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
                    root["payload"]!["seenFlowSerial"] = 99;
                })
                : AnswerLikeAnAgent(request);
        });
        var distrusted = await AcceptedClientAsync(wrongAcceptance);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() =>
            ((IWpdCalibrationClient)distrusted).RecalibrationAsync(WpdRecalibrationPresses.Leave(shown.FlowSerial)));
        Check.True(distrusted.IsDistrusted, "An acceptance of another press distrusts the Agent.");
    }
}
