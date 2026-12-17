using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// Tests for the stage 3 client (Issue #351). They read the samples under <c>tests/fixtures/wpd-camera-agent-v3</c>
/// that the codec's tests read. The codec is the real one, and so is the client; only the pipe is replaced.
/// </summary>
static partial class WpdCameraAgentClientV3Tests
{
    // ---- fakes ------------------------------------------------------------------------------------

    private sealed class ScriptedTransport(Func<string, string> answer) : IHardwareCameraAgentTransport
    {
        private readonly List<string> _requests = [];

        public IReadOnlyList<string> Requests
        {
            get
            {
                lock (_requests)
                {
                    return [.. _requests];
                }
            }
        }

        public Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default)
        {
            lock (_requests)
            {
                _requests.Add(requestJson);
            }

            return Task.FromResult(answer(requestJson));
        }
    }

    // Answers the hello and holds every other request until the caller or the client's own wait cancels it.
    private sealed class HelloThenHangingTransport : IHardwareCameraAgentTransport
    {
        public async Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default)
        {
            if (OperationOf(requestJson) == "hello")
            {
                return AnswerLikeAnAgent(requestJson);
            }

            await Task.Delay(Timeout.Infinite, cancellationToken).ConfigureAwait(false);
            return string.Empty;
        }
    }

    private sealed class CountingPressIds
    {
        private int _count;

        public int Count => Volatile.Read(ref _count);

        public string Next()
        {
            var number = Interlocked.Increment(ref _count);

            // 32 lower-case hex digits that differ from call to call and are not all zero.
            return number.ToString("x").PadLeft(32, 'e');
        }
    }

    private static string OperationOf(string requestJson) =>
        JsonNode.Parse(requestJson)!["operation"]!.GetValue<string>();

    // An Agent of stage 3 in the "live, settings approved" state, answering from the samples.
    private static string AnswerLikeAnAgent(string requestJson)
    {
        var request = JsonNode.Parse(requestJson)!.AsObject();
        var requestId = request["requestId"]!.GetValue<string>();
        var payload = request["payload"]!.AsObject();
        switch (request["operation"]!.GetValue<string>())
        {
            case "hello":
                return WpdCameraAgentProtocolV3Tests.Mutate("hello.response.json", root => root["requestId"] = requestId);
            case "state":
                return WpdCameraAgentProtocolV3Tests.Mutate("state-live-ready.response.json", root => root["requestId"] = requestId);
            case "press":
                return WpdCameraAgentProtocolV3Tests.Mutate("press-start.response.json", root =>
                {
                    // The acceptance of a press repeats the request's fields.
                    root["requestId"] = requestId;
                    root["payload"] = payload.DeepClone();
                });
            case "frame":
                return WpdCameraAgentProtocolV3Tests.Mutate("frame.response.json", root =>
                {
                    root["requestId"] = requestId;
                    root["payload"]!.AsObject()["cameraAlias"] = payload["cameraAlias"]!.GetValue<string>();
                });
            case "compositeFrame":
                return WpdCameraAgentProtocolV3Tests.Mutate("composite-frame.response.json", root => root["requestId"] = requestId);
            default:
                throw new InvalidOperationException("The test Agent has no such operation.");
        }
    }

    private static async Task<WpdCameraAgentClientV3> AcceptedClientAsync(
        IHardwareCameraAgentTransport transport,
        Func<string>? requestIdFactory = null,
        Func<string>? pressIdFactory = null,
        TimeSpan? requestTimeout = null,
        TimeSpan? pressTimeout = null,
        TimeSpan? stage3PressTimeout = null)
    {
        var client = new WpdCameraAgentClientV3(transport, requestIdFactory, pressIdFactory, requestTimeout, pressTimeout, stage3PressTimeout);
        Check.True((await client.HelloAsync()).Succeeded, "The test Agent's hello is accepted.");
        return client;
    }

    // A press, with arguments that the client accepts, by the call of its own name.
    private static Task<WpdV3Reply<WpdV3PressResult>> CallAsync(
        WpdCameraAgentClientV3 client,
        WpdV3Press press,
        CancellationToken cancellationToken = default) =>
        press switch
        {
            WpdV3Press.StartLive or WpdV3Press.StopLive => client.PressAsync(press, cancellationToken),
            WpdV3Press.StepPosition => client.StepPositionAsync("CAM-B", WpdV3StepDirection.Left, WpdV3StepSize.Fine, 0, cancellationToken),
            WpdV3Press.AutoFocus or WpdV3Press.FocusNear or WpdV3Press.FocusFar => client.FocusAsync(press, "CAM-A", cancellationToken),
            WpdV3Press.CapturePair => client.CapturePairAsync(0, cancellationToken),
            WpdV3Press.ReturnToAutomatic => client.ReturnToAutomaticAsync(0, cancellationToken),
            WpdV3Press.AutoAdjust => client.AutoAdjustAsync(0, cancellationToken),
            WpdV3Press.ReleaseCameraHold => client.ReleaseCameraHoldAsync(1, cancellationToken),
            WpdV3Press.ApproveCaptureSettings => client.ApproveCaptureSettingsAsync(1, cancellationToken),
            WpdV3Press.PrepareRecordingDestination => client.PrepareRecordingDestinationAsync(cancellationToken),
            WpdV3Press.CameraSettings => client.CameraSettingsAsync(WpdCameraSettingsPresses.OpenPanel(), cancellationToken),
            WpdV3Press.Recalibration => client.RecalibrationAsync(WpdRecalibrationPresses.Open(), cancellationToken),
            WpdV3Press.MoveAfArea => ((IWpdAfAreaClient)client).MoveAfAreaAsync(AfAreaPressForCalls, cancellationToken),
            WpdV3Press.CaptureOne => ((IWpdOneCameraClient)client).CaptureOneAsync("CAM-A", 0, cancellationToken),
            WpdV3Press.MoveAfAreaJoined => ((IWpdAfAreaJoinedClient)client).MoveJoinedAfAreaAsync(JoinedAfAreaPressForCalls, cancellationToken),
            WpdV3Press.AdjustResult => ((IWpdResultAdjustClient)client).AdjustResultAsync(AdjustResultPressForCalls, cancellationToken),
            WpdV3Press.DismissResult => ((IWpdResultDismissClient)client).DismissResultAsync(DismissResultPressForCalls, cancellationToken),
            WpdV3Press.SwapSides => ((IWpdRigLayoutClient)client).SwapSidesAsync(
                new WpdV3SwapSidesPress { SeenRigLayoutSerial = 1 }, cancellationToken),
            WpdV3Press.TurnCamera => ((IWpdRigLayoutClient)client).TurnCameraAsync(
                new WpdV3TurnCameraPress { SeenRigLayoutSerial = 1, CameraAlias = "CAM-A", Direction = WpdV3TurnDirection.Clockwise },
                cancellationToken),
            WpdV3Press.TurnBoth => ((IWpdRigLayoutClient)client).TurnBothAsync(
                new WpdV3TurnBothPress { SeenRigLayoutSerial = 1, Direction = WpdV3TurnDirection.Clockwise }, cancellationToken),
            _ => throw new InvalidOperationException("No such press."),
        };

    // A press of the hand adjustment of the result screen that the client accepts.
    private static readonly WpdV3AdjustResultPress AdjustResultPressForCalls = new()
    {
        Action = WpdV3ResultAdjustAction.Reset,
        RunId = "run-111-1",
        SeenAdjustSerial = 0,
    };

    // A click on the joined picture that the client accepts.
    private static readonly WpdV3AfAreaJoinedPress JoinedAfAreaPressForCalls = new()
    {
        SeenFrame = 17,
        SeenSerial = 0,
        FrameWidth = 960,
        FrameHeight = 320,
        X = 480,
        Y = 200,
    };

    // A click on the picture of CAM-A that the client accepts.
    private static readonly WpdV3AfAreaPress AfAreaPressForCalls = new()
    {
        CameraAlias = "CAM-A",
        SeenFrame = 17,
        FrameWidth = 640,
        FrameHeight = 424,
        X = 300,
        Y = 210,
    };

    // The call the client makes for a sample press request, with the arguments that the request carries.
    private static Task<WpdV3Reply<WpdV3PressResult>> CallForSampleAsync(IWpdCameraAgentClientV3 client, string requestFile)
    {
        var sent = WpdCameraAgentProtocolV3Tests.SentOf(requestFile);
        return sent.Press switch
        {
            WpdV3Press.StartLive or WpdV3Press.StopLive => client.PressAsync(sent.Press),
            WpdV3Press.StepPosition => client.StepPositionAsync(sent.CameraAlias!, sent.Direction!.Value, sent.Size!.Value, sent.SeenSerial!.Value),
            WpdV3Press.AutoFocus or WpdV3Press.FocusNear or WpdV3Press.FocusFar => client.FocusAsync(sent.Press, sent.CameraAlias!),
            WpdV3Press.CapturePair => client.CapturePairAsync(sent.SeenSerial!.Value),
            WpdV3Press.ReturnToAutomatic => client.ReturnToAutomaticAsync(sent.SeenSerial!.Value),
            WpdV3Press.AutoAdjust => client.AutoAdjustAsync(sent.SeenSerial!.Value),
            WpdV3Press.ReleaseCameraHold => client.ReleaseCameraHoldAsync(sent.SeenHoldSerial!.Value),
            WpdV3Press.ApproveCaptureSettings => client.ApproveCaptureSettingsAsync(sent.SeenSettingsSerial!.Value),
            _ => throw new InvalidOperationException("No such press."),
        };
    }

    // Every call that sends something, as a list: used to show what a client that must not send does not send.
    private static IEnumerable<(string Name, Func<IWpdCameraAgentClientV3, Task> Call)> AllCalls()
    {
        yield return ("state", client => client.GetStateAsync());
        yield return ("StartLive", client => client.PressAsync(WpdV3Press.StartLive));
        yield return ("StopLive", client => client.PressAsync(WpdV3Press.StopLive));
        yield return ("StepPosition", client => client.StepPositionAsync("CAM-B", WpdV3StepDirection.Left, WpdV3StepSize.Fine, 0));
        yield return ("CapturePair", client => client.CapturePairAsync(0));
        yield return ("ReturnToAutomatic", client => client.ReturnToAutomaticAsync(0));
        yield return ("AutoAdjust", client => client.AutoAdjustAsync(0));
        yield return ("ReleaseCameraHold", client => client.ReleaseCameraHoldAsync(1));
        yield return ("ApproveCaptureSettings", client => client.ApproveCaptureSettingsAsync(1));
        foreach (var press in new[] { WpdV3Press.AutoFocus, WpdV3Press.FocusNear, WpdV3Press.FocusFar })
            yield return (press.ToString(), client => client.FocusAsync(press, "CAM-B"));
        yield return ("frame", client => client.GetFrameAsync("CAM-A"));
        yield return ("compositeFrame", client => client.GetCompositeFrameAsync());
        yield return ("cameraSettings", client => ((IWpdCameraSettingsClient)client).ReadCameraSettingsAsync());
        yield return ("CameraSettings", client => ((IWpdCameraSettingsClient)client).CameraSettingsAsync(WpdCameraSettingsPresses.Reread()));
        yield return ("seamView", client => ((IWpdSeamViewClient)client).ReadSeamViewAsync());
        yield return ("calibration", client => ((IWpdCalibrationClient)client).ReadCalibrationAsync());
        yield return ("Recalibration", client => ((IWpdCalibrationClient)client).RecalibrationAsync(WpdRecalibrationPresses.Open()));
        yield return ("afArea", client => ((IWpdAfAreaClient)client).ReadAfAreaAsync());
        yield return ("MoveAfArea", client => ((IWpdAfAreaClient)client).MoveAfAreaAsync(AfAreaPressForCalls));
        yield return ("oneCameraCapture", client => ((IWpdOneCameraClient)client).ReadOneCameraCaptureAsync());
        yield return ("CaptureOne", client => ((IWpdOneCameraClient)client).CaptureOneAsync("CAM-A", 0));
        yield return ("DismissResult", client => ((IWpdResultDismissClient)client).DismissResultAsync(DismissResultPressForCalls));
    }

    // ---- the samples ------------------------------------------------------------------------------

    public static async Task ClientWritesAndReadsEverySampleAsync()
    {
        var accepted = WpdCameraAgentProtocolV3Tests.LoadCases().Where(sample => sample.Accept && sample.Request is not null).ToList();
        Check.Equal(47, accepted.Count);

        foreach (var sample in accepted)
        {
            var currentRequestId = WpdCameraAgentProtocolV3Tests.RequestIdOf("hello.request.json");
            var currentPressId = new string('a', 32);
            var answer = WpdCameraAgentProtocolV3Tests.Read("hello.response.json");
            var transport = new ScriptedTransport(_ => answer);
            var client = new WpdCameraAgentClientV3(transport, () => currentRequestId, () => currentPressId);

            // The first request is the hello, and it is the sample byte for byte.
            Check.True((await client.HelloAsync()).Succeeded, $"{sample.Id}: hello must be accepted.");
            Check.Equal(1, transport.Requests.Count);
            Check.Equal(WpdCameraAgentProtocolV3Tests.Compact(WpdCameraAgentProtocolV3Tests.Read("hello.request.json")), transport.Requests[0]);
            Check.Equal(WpdCameraAgentProtocolV3.Stage, client.AcceptedHello!.Stage);
            Check.SequenceEqual(WpdCameraAgentProtocolV3Tests.Registered, client.RegisteredAliases);
            Check.SequenceEqual(new[] { "CAM-B" }, client.AcceptedHello.MovableCameras);
            if (sample.Operation == "hello")
            {
                continue;
            }

            currentRequestId = WpdCameraAgentProtocolV3Tests.RequestIdOf(sample.Request!);
            answer = WpdCameraAgentProtocolV3Tests.Read(sample.Response);
            var payload = WpdCameraAgentProtocolV3Tests.Node(sample.Request!)["payload"]!.AsObject();
            switch (sample.Operation)
            {
                case "state":
                {
                    var reply = await client.GetStateAsync();
                    Check.True(reply.Succeeded, $"{sample.Id}: state must be accepted.");
                    break;
                }

                case "press":
                {
                    currentPressId = payload["pressId"]!.GetValue<string>();
                    var reply = await CallForSampleAsync(client, sample.Request!);
                    Check.True(reply.Succeeded, $"{sample.Id}: the press must be accepted.");
                    Check.Equal(currentPressId, reply.Value!.PressId);
                    break;
                }

                case "frame":
                {
                    var reply = await client.GetFrameAsync(payload["cameraAlias"]!.GetValue<string>());
                    Check.True(reply.Succeeded, $"{sample.Id}: the frame must be accepted.");
                    break;
                }

                case "compositeFrame":
                {
                    var reply = await client.GetCompositeFrameAsync();
                    Check.True(reply.Succeeded, $"{sample.Id}: the composite frame must be accepted.");
                    Check.True(reply.Value!.Jpeg.Length > 4, $"{sample.Id}: the picture is handed on.");
                    break;
                }

                default:
                    throw new InvalidOperationException($"{sample.Id}: unknown operation in the sample index.");
            }

            // One call, one request, and it is the sample byte for byte.
            Check.Equal(2, transport.Requests.Count);
            Check.Equal(WpdCameraAgentProtocolV3Tests.Compact(WpdCameraAgentProtocolV3Tests.Read(sample.Request!)), transport.Requests[1]);
            Check.False(client.IsDistrusted, $"{sample.Id}: an accepted answer does not distrust the Agent.");
            Check.False(client.IsVersionMismatch, $"{sample.Id}: an accepted answer is not a version mismatch.");
            Console.WriteLine($"  wpd-v3-client {sample.Id}: written as sampled, accepted");
        }

        await RecordingDestinationPreparationIsOptionalAsync();
    }

    private static async Task RecordingDestinationPreparationIsOptionalAsync()
    {
        var supported = false;
        var corruptStatus = false;
        var pressIds = new CountingPressIds();
        var transport = new ScriptedTransport(requestJson =>
        {
            var request = JsonNode.Parse(requestJson)!.AsObject();
            var requestId = request["requestId"]!.GetValue<string>();
            switch (OperationOf(requestJson))
            {
                case "recordingDestinationPreparation" when !supported:
                    return WpdCameraAgentProtocolV3Tests.Mutate("refuse-capture-live-not-running.response.json", root =>
                    {
                        root["requestId"] = requestId;
                        root["resultCode"] = "UnsupportedOperation";
                        root["payload"] = new JsonObject { ["detail"] = "the operation is not supported" };
                    });
                case "recordingDestinationPreparation":
                    return WpdCameraAgentProtocolV3Tests.RecordingDestinationPreparationResponse(requestId, root =>
                    {
                        if (corruptStatus)
                        {
                            WpdCameraAgentProtocolV3Tests.Put(root, "rows[1].alias", "CAM-A");
                        }
                    });
                default:
                    return AnswerLikeAnAgent(requestJson);
            }
        });

        var legacy = new WpdCameraAgentClientV3(transport, pressIdFactory: pressIds.Next);
        await Check.ThrowsAsync<InvalidOperationException>(() => legacy.ReadRecordingDestinationPreparationAsync());
        await Check.ThrowsAsync<InvalidOperationException>(() => legacy.PrepareRecordingDestinationAsync());
        Check.Equal(0, transport.Requests.Count);
        Check.True((await legacy.HelloAsync()).Succeeded, "The old Agent is still accepted.");
        var unavailable = await legacy.ReadRecordingDestinationPreparationAsync();
        Check.Equal(WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation, unavailable.Refusal!.ResultCode);
        Check.Equal(2, transport.Requests.Count);
        Check.Equal(0, pressIds.Count);
        Check.False(legacy.IsDistrusted, "An unsupported extension leaves the baseline connection trusted.");
        Check.True((await legacy.GetStateAsync()).Succeeded, "Baseline state remains available.");

        supported = true;
        var capable = await AcceptedClientAsync(transport, pressIdFactory: pressIds.Next);
        Check.Equal(WpdCameraAgentProtocolV3.PressNames.Required.Count, capable.AcceptedHello!.Presses.Count);
        IWpdRecordingDestinationPreparationClient extension = capable;
        Check.True((await extension.ReadRecordingDestinationPreparationAsync()).Value!.Allowed, "The extension reports readiness.");
        var press = await extension.PrepareRecordingDestinationAsync();
        Check.Equal(WpdV3Press.PrepareRecordingDestination, press.Value!.Press);
        Check.Equal(1, pressIds.Count);
        Check.SequenceEqual(
            ["hello", "recordingDestinationPreparation", "state", "hello", "recordingDestinationPreparation", "press"],
            transport.Requests.Select(OperationOf).ToArray());

        corruptStatus = true;
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => extension.ReadRecordingDestinationPreparationAsync());
        Check.True(capable.IsDistrusted, "An invalid extension response distrusts the Agent.");
        var before = transport.Requests.Count;
        await Check.ThrowsAsync<InvalidOperationException>(() => extension.PrepareRecordingDestinationAsync());
        Check.Equal(before, transport.Requests.Count);
        Check.Equal(1, pressIds.Count);
    }

    public static async Task ClientReadsEveryRefusalSampleAsTypedAsync()
    {
        var refused = WpdCameraAgentProtocolV3Tests.LoadCases().Where(sample => sample.Kind == "refuse").ToList();
        Check.Equal(30, refused.Count);

        // The client writes these as the samples have them; it is the Agent that refuses them.
        string[] writtenAsSampled =
        [
            "refuse-capture-live-not-running", "refuse-capture-composite-not-ready", "refuse-capture-not-allowed-hold",
            "refuse-capture-record-unreadable", "refuse-capture-settings-write-hold", "refuse-capture-seen-serial-changed",
            "refuse-release-live-running", "refuse-release-capture-running", "refuse-release-hold-changed",
            "refuse-release-hold-not-found", "refuse-release-move-failed", "refuse-approve-settings-mismatch",
            "refuse-approve-serial-changed", "refuse-approve-no-settings", "refuse-return-no-manual-position",
            "refuse-auto-adjust-unavailable", "refuse-auto-adjust-live-not-running", "refuse-press-reuse",
        ];

        var helloTable = WpdCameraAgentProtocolV3Tests.Hello().PressRefusals;
        foreach (var sample in refused)
        {
            var answerJson = WpdCameraAgentProtocolV3Tests.Read(sample.Response);
            var answerRequestId = WpdCameraAgentProtocolV3Tests.Node(sample.Response)["requestId"]!.GetValue<string>();
            var currentRequestId = WpdCameraAgentProtocolV3Tests.RequestIdOf("hello.request.json");
            var currentPressId = new string('a', 32);
            var answer = WpdCameraAgentProtocolV3Tests.Read("hello.response.json");
            var transport = new ScriptedTransport(_ => answer);
            var client = new WpdCameraAgentClientV3(transport, () => currentRequestId, () => currentPressId);

            if (sample.Operation == "hello")
            {
                // A refusal of a hello is an answer: the hello is not accepted and nothing else is written.
                currentRequestId = answerRequestId;
                answer = answerJson;
                var helloReply = await client.HelloAsync();
                Check.Equal(sample.ResultCode, helloReply.Refusal!.ResultCode);
                Check.True(client.AcceptedHello is null, $"{sample.Id}: a refused hello is not accepted.");
                Check.False(client.IsVersionMismatch, $"{sample.Id}: a refusal in a v3 envelope is not an Agent of another version.");
                Check.False(client.IsDistrusted, $"{sample.Id}: a refusal does not distrust the Agent.");
                await Check.ThrowsAsync<InvalidOperationException>(() => client.GetStateAsync());
                Check.Equal(1, transport.Requests.Count);
                continue;
            }

            Check.True((await client.HelloAsync()).Succeeded, $"{sample.Id}: hello must be accepted.");
            var before = transport.Requests.Count;
            currentRequestId = answerRequestId;
            answer = answerJson;
            WpdV3Refusal? refusal;
            if (writtenAsSampled.Contains(sample.Id))
            {
                currentPressId = WpdCameraAgentProtocolV3Tests.Node(sample.Request!)["payload"]!["pressId"]!.GetValue<string>();
                refusal = (await CallForSampleAsync(client, sample.Request!)).Refusal;
                Check.Equal(WpdCameraAgentProtocolV3Tests.Compact(WpdCameraAgentProtocolV3Tests.Read(sample.Request!)), transport.Requests[^1]);
            }
            else
            {
                // The client has no way to write this request: let the Agent give this refusal to a call it can make.
                refusal = sample.Operation switch
                {
                    "state" => (await client.GetStateAsync()).Refusal,
                    _ => (await client.PressAsync(WpdV3Press.StartLive)).Refusal,
                };
            }

            Check.True(refusal is not null, $"{sample.Id}: the answer is a refusal.");
            Check.Equal(sample.ResultCode, refusal!.ResultCode);
            Check.Equal(before + 1, transport.Requests.Count);
            if (sample.ResultCode == "PressNotAllowed")
            {
                // The sentence is the one of the Agent's table in hello for the code of the answer.
                var code = WpdCameraAgentProtocolV3Tests.Node(sample.Response)["payload"]!["code"]!.GetValue<string>();
                Check.Equal(code, refusal.Code!);
                Check.Equal(helloTable.Single(row => row.Code == code).Text, refusal.Text!);
            }
            else
            {
                Check.True(refusal.Code is null && refusal.Text is null, $"{sample.Id}: no code and no sentence of the table.");
            }

            Check.False(client.IsDistrusted, $"{sample.Id}: a refusal does not distrust the Agent.");
            Check.False(client.IsVersionMismatch, $"{sample.Id}: a refusal is not a version mismatch.");
            Console.WriteLine($"  wpd-v3-client {sample.Id}: refused ({sample.ResultCode}), typed");
        }
    }

    // ---- the hello comes first; a version that does not match stops the client --------------------

    public static async Task NothingIsWrittenBeforeAnAcceptedHelloAsync()
    {
        var transport = new ScriptedTransport(AnswerLikeAnAgent);
        var client = new WpdCameraAgentClientV3(transport);
        foreach (var (name, call) in AllCalls())
        {
            try
            {
                await call(client);
                throw new InvalidOperationException($"{name}: a request was written before the first answer.");
            }
            catch (InvalidOperationException exception) when (exception.Message.Contains("hello", StringComparison.OrdinalIgnoreCase))
            {
                // Expected: the hello has not been answered yet.
            }
        }

        Check.Equal(0, transport.Requests.Count);

        Check.True((await client.HelloAsync()).Succeeded, "The hello is accepted.");
        Check.Equal(1, transport.Requests.Count);
        Check.Equal("hello", OperationOf(transport.Requests[0]));
        Check.Equal(WpdCameraAgentProtocolV3.Stage, client.AcceptedHello!.Stage);
        Check.Equal(17, client.AcceptedHello.PressRefusals.Count);
    }

    public static async Task AnAgentOfAnotherVersionStopsTheClientAndIsNotDistrustedAsync()
    {
        var mismatches = WpdCameraAgentProtocolV3Tests.LoadCases().Where(sample => sample.Kind == "reader").ToList();
        Check.Equal(2, mismatches.Count);
        foreach (var sample in mismatches)
        {
            // A hello answered in the envelope of another version, or with a stage that is not 3: the first request is
            // the only one this Agent ever gets, and it is not called untrusted.
            var answer = WpdCameraAgentProtocolV3Tests.Read(sample.Response);
            var transport = new ScriptedTransport(_ => answer);
            var client = new WpdCameraAgentClientV3(transport, () => WpdCameraAgentProtocolV3Tests.RequestIdOf("hello.request.json"));

            try
            {
                await client.HelloAsync();
                throw new InvalidOperationException($"{sample.Id}: a hello of another version was accepted.");
            }
            catch (HardwareProtocolViolationException exception)
            {
                Check.Equal("WpdDualProtocolRequired", exception.ErrorCode);
            }

            Check.True(client.IsVersionMismatch, $"{sample.Id}: the versions do not match.");
            Check.False(client.IsDistrusted, $"{sample.Id}: an Agent of another version is not untrusted.");
            Check.True(client.AcceptedHello is null, $"{sample.Id}: no hello was accepted.");
            Check.Equal(1, transport.Requests.Count);

            // Nothing more is sent: not another hello, and no call at all.
            await Check.ThrowsAsync<InvalidOperationException>(() => client.HelloAsync());
            foreach (var (name, call) in AllCalls())
            {
                try
                {
                    await call(client);
                    throw new InvalidOperationException($"{sample.Id}, {name}: a request was sent to an Agent of another version.");
                }
                catch (InvalidOperationException exception) when (exception.Message.Contains("does not speak", StringComparison.Ordinal))
                {
                    // Expected.
                }
            }

            Check.Equal(1, transport.Requests.Count);
            Console.WriteLine($"  wpd-v3-client {sample.Id}: version mismatch, nothing more sent, not distrusted");
        }
    }

    public static async Task AnAnswerThatBreaksTheAgreementAfterTheHelloDistrustsTheAgentAsync()
    {
        var breakAnswer = false;
        var transport = new ScriptedTransport(request =>
            breakAnswer && OperationOf(request) == "state"
                ? WpdCameraAgentProtocolV3Tests.Read("v2-codec-refuses-v3-hello.response.json").Replace("wd-0001", JsonNode.Parse(request)!["requestId"]!.GetValue<string>(), StringComparison.Ordinal)
                : AnswerLikeAnAgent(request));
        var ids = new CountingPressIds();
        var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);

        // After an accepted hello an answer in another form is a broken agreement, not "another version".
        breakAnswer = true;
        try
        {
            await client.GetStateAsync();
            throw new InvalidOperationException("A state in another envelope was accepted.");
        }
        catch (HardwareProtocolViolationException exception)
        {
            Check.Equal("WpdDualProtocolRequired", exception.ErrorCode);
        }

        Check.True(client.IsDistrusted, "The Agent is distrusted.");
        Check.False(client.IsVersionMismatch, "After an accepted hello it is not a version mismatch.");
        breakAnswer = false;

        // A distrusted Agent is sent a hello, a state and a stop, and nothing else.
        var before = transport.Requests.Count;
        foreach (var (name, call) in AllCalls())
        {
            if (name is "state" or "StopLive")
            {
                continue;
            }

            try
            {
                await call(client);
                throw new InvalidOperationException($"{name}: a request was sent to a distrusted Agent.");
            }
            catch (InvalidOperationException exception) when (exception.Message.Contains("broke the agreement", StringComparison.Ordinal))
            {
                // Expected.
            }
        }

        Check.Equal(before, transport.Requests.Count);
        Check.Equal(0, ids.Count);
        Check.True((await client.GetStateAsync()).Succeeded, "A state is still asked for.");
        Check.True((await client.HelloAsync()).Succeeded, "A hello is still asked for.");
        var stop = await client.PressAsync(WpdV3Press.StopLive);
        Check.True(stop.Succeeded, "A stop is still sent to a distrusted Agent.");
        Check.Equal(1, ids.Count);
    }

    public static async Task AHelloThatChangesDistrustsTheAgentAsync()
    {
        var hello = 0;
        var transport = new ScriptedTransport(request =>
        {
            var json = AnswerLikeAnAgent(request);
            if (OperationOf(request) != "hello" || ++hello < 3)
            {
                return json;
            }

            // The third hello says another sentence for one code: nothing in a hello changes while the process runs.
            return WpdCameraAgentProtocolV3Tests.Mutate("hello.response.json", root =>
            {
                root["requestId"] = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                WpdCameraAgentProtocolV3Tests.Put(root, "pressRefusals[0].text", "another sentence");
            });
        });
        var client = await AcceptedClientAsync(transport);
        Check.True((await client.HelloAsync()).Succeeded, "The same hello again is accepted.");
        Check.False(client.IsDistrusted, "The same hello again does not distrust the Agent.");
        try
        {
            await client.HelloAsync();
            throw new InvalidOperationException("A hello that changed was accepted.");
        }
        catch (HardwareProtocolViolationException exception)
        {
            Check.Equal("InvalidPayload", exception.ErrorCode);
        }

        Check.True(client.IsDistrusted, "A hello that changed distrusts the Agent.");
    }

    // ---- one request per call, no retry, no press ID twice ----------------------------------------

    public static async Task NothingIsSentAgainAndNoPressIdIsMadeForARetryAsync()
    {
        foreach (var press in Enum.GetValues<WpdV3Press>())
        {
            // The Agent answers the hello, and then every request fails in the transport.
            var ids = new CountingPressIds();
            var failing = false;
            var transport = new ScriptedTransport(request =>
                failing ? throw new IOException("The pipe closed.") : AnswerLikeAnAgent(request));
            var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
            failing = true;

            var before = transport.Requests.Count;
            await Check.ThrowsAsync<IOException>(() => CallAsync(client, press));
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(1, ids.Count);
            Check.False(client.IsDistrusted, $"{press}: a transport failure is not the Agent's fault.");

            // The person presses again: that is a new request with a new press ID, and only then.
            await Check.ThrowsAsync<IOException>(() => CallAsync(client, press));
            Check.Equal(before + 2, transport.Requests.Count);
            Check.Equal(2, ids.Count);
            var firstId = JsonNode.Parse(transport.Requests[before])!["payload"]!["pressId"]!.GetValue<string>();
            var secondId = JsonNode.Parse(transport.Requests[before + 1])!["payload"]!["pressId"]!.GetValue<string>();
            Check.True(firstId != secondId, $"{press}: the press ID of a new press is a new one.");
        }

        // A refusal is an answer, and it is not sent again either; the press ID it used is spent.
        var refusedIds = new CountingPressIds();
        var refusing = new ScriptedTransport(request => OperationOf(request) == "press"
            ? WpdCameraAgentProtocolV3Tests.Mutate("refuse-capture-live-not-running.response.json", root => root["requestId"] = JsonNode.Parse(request)!["requestId"]!.GetValue<string>())
            : AnswerLikeAnAgent(request));
        var refused = await AcceptedClientAsync(refusing, pressIdFactory: refusedIds.Next);
        var reply = await refused.CapturePairAsync(0);
        Check.Equal("PressNotAllowed", reply.Refusal!.ResultCode);
        Check.Equal(2, refusing.Requests.Count);
        Check.Equal(1, refusedIds.Count);

        // A press ID that was used once is never written again: a factory that repeats one is refused before the wire.
        var sameId = new string('d', 32);
        var transport2 = new ScriptedTransport(AnswerLikeAnAgent);
        var client2 = await AcceptedClientAsync(transport2, pressIdFactory: () => sameId);
        Check.True((await client2.CapturePairAsync(0)).Succeeded, "The first press is sent.");
        var sent = transport2.Requests.Count;
        try
        {
            await client2.CapturePairAsync(0);
            throw new InvalidOperationException("A press ID was used twice.");
        }
        catch (HardwareProtocolViolationException exception)
        {
            Check.Equal("InvalidPressId", exception.ErrorCode);
        }

        Check.Equal(sent, transport2.Requests.Count);
    }

    // ---- the camera settings (optional, #416) -------------------------------------------------------

    // An Agent without the settings refuses the read: a refusal, not a fault of the Agent. One with them answers the screen,
    // and a press of it is one request with a new press ID, refused before a press ID is made when its fields are wrong.
    public static async Task CameraSettingsAreReadAndPressedAsync()
    {
        foreach (var offered in new[] { false, true })
        {
            var ids = new CountingPressIds();
            var transport = new ScriptedTransport(request =>
            {
                var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                if (OperationOf(request) != "cameraSettings")
                {
                    return AnswerLikeAnAgent(request);
                }

                return WpdCameraAgentProtocolV3Tests.Mutate(
                    offered ? "camera-settings-panel-opened.response.json" : "camera-settings-unsupported.response.json",
                    root => root["requestId"] = requestId);
            });
            var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
            IWpdCameraSettingsClient settings = client;
            var reply = await settings.ReadCameraSettingsAsync();
            Check.False(client.IsDistrusted, "Reading the settings screen does not distrust the Agent.");
            if (!offered)
            {
                Check.Equal("UnsupportedOperation", reply.Refusal!.ResultCode);
                continue;
            }

            var state = reply.Value!;
            Check.Equal(1, state.Panel!.Serial);
            var before = transport.Requests.Count;
            var pick = WpdCameraSettingsPresses.Pick("CAM-B", WpdV3CameraSettingsItem.Iso, 2, state.Panel.Serial);
            var answer = await settings.CameraSettingsAsync(pick);
            Check.True(answer.Succeeded && answer.Value!.CameraSettings == pick, "The pick is taken and repeated.");
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(1, ids.Count);
            var written = JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject();
            Check.False(written.ContainsKey("value"), "A pick carries no value.");
            Check.Equal(2, written["entry"]!.GetValue<int>());

            // Wrong fields are refused before a press ID is made and before anything is written.
            foreach (var wrong in new[]
            {
                pick with { CameraAlias = "CAM-Z" },
                pick with { Entry = WpdCameraAgentProtocolV3.MaximumCameraSettingsEntry + 1 },
                pick with { SeenViewSerial = 1 },
                WpdCameraSettingsPresses.ConfirmWrite(0),
            })
            {
                await Check.ThrowsAsync<HardwareProtocolViolationException>(() => settings.CameraSettingsAsync(wrong));
            }

            Check.Equal(1, ids.Count);
            Check.Equal(before + 1, transport.Requests.Count);
            Check.False(client.IsDistrusted, "A press the client refused to write is not the Agent's fault.");
        }
    }

    // ---- the seam view (optional, #351, #418) -------------------------------------------------------

    // An Agent without the seam view refuses the read: a refusal, not a fault of the Agent, and the caller shows no entrance. One with it
    // answers the picture's size, seam, crops and words, or that there is no picture. The read is one request that takes no field, makes
    // no press ID and changes nothing; an answer that breaks the agreement is a violation and distrusts the Agent.
    public static async Task SeamViewIsReadOrRefusedAsUnsupportedAsync()
    {
        foreach (var sample in new[]
        {
            "seam-view-unsupported.response.json", "seam-view-available.response.json", "seam-view-unavailable.response.json",
            "seam-view-absent.response.json",
        })
        {
            var ids = new CountingPressIds();
            var transport = new ScriptedTransport(request =>
            {
                var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                return OperationOf(request) != "seamView"
                    ? AnswerLikeAnAgent(request)
                    : WpdCameraAgentProtocolV3Tests.Mutate(sample, root => root["requestId"] = requestId);
            });
            var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
            var before = transport.Requests.Count;
            var reply = await ((IWpdSeamViewClient)client).ReadSeamViewAsync();
            Check.Equal(before + 1, transport.Requests.Count);
            Check.Equal(0, ids.Count);
            Check.Equal("seamView", OperationOf(transport.Requests[^1]));
            Check.Equal(0, JsonNode.Parse(transport.Requests[^1])!["payload"]!.AsObject().Count);
            Check.False(client.IsDistrusted, $"{sample}: reading the seam view does not distrust the Agent.");
            if (sample.Contains("unsupported", StringComparison.Ordinal))
            {
                Check.True(!reply.Succeeded && reply.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the seam view refuses it as unknown.");
                continue;
            }

            Check.True(reply.Succeeded, $"{sample}: read as an acceptance.");
            Check.Equal(sample.Contains("absent", StringComparison.Ordinal), !reply.Value!.Present);
            Check.Equal(sample.Contains("available.", StringComparison.Ordinal) && !sample.Contains("unavailable", StringComparison.Ordinal),
                reply.Value.Seam.Available);
        }

        // An answer that breaks the agreement: a crop outside the picture is not handed on, and the Agent is distrusted.
        var broken = new ScriptedTransport(request =>
        {
            var requestId = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
            return OperationOf(request) != "seamView"
                ? AnswerLikeAnAgent(request)
                : WpdCameraAgentProtocolV3Tests.Mutate("seam-view-available.response.json", root =>
                {
                    root["requestId"] = requestId;
                    WpdCameraAgentProtocolV3Tests.Put(root, "seam.crops[0].left", 2000);
                });
        });
        var distrusted = await AcceptedClientAsync(broken);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => ((IWpdSeamViewClient)distrusted).ReadSeamViewAsync());
        Check.True(distrusted.IsDistrusted, "An answer that breaks the agreement distrusts the Agent.");
    }

    public static async Task APressThatIsNotSentDoesNotUseAPressIdAsync()
    {
        // Every fault of the arguments is found before a press ID is made and before anything is written, and the
        // fault is the one the codec names for it.
        var ids = new CountingPressIds();
        var transport = new ScriptedTransport(AnswerLikeAnAgent);
        var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
        var sent = transport.Requests.Count;

        async Task Refused(string code, Func<Task> action)
        {
            try
            {
                await action().ConfigureAwait(false);
                throw new InvalidOperationException($"A press that must be refused with {code} was sent.");
            }
            catch (HardwareProtocolViolationException exception)
            {
                Check.Equal(code, exception.ErrorCode);
            }

            Check.Equal(0, ids.Count);
            Check.Equal(sent, transport.Requests.Count);
            Check.False(client.IsDistrusted, "A request that the client refused to write is not the Agent's fault.");
        }

        await Refused("UnknownCameraAlias", () => client.FocusAsync(WpdV3Press.FocusNear, "CAM-Z"));
        await Refused("UnknownPress", () => client.FocusAsync(WpdV3Press.CapturePair, "CAM-A"));
        await Refused("UnknownCameraAlias", () => client.StepPositionAsync("CAM-Z", WpdV3StepDirection.Left, WpdV3StepSize.Fine, 0));
        await Refused("UnknownCameraAlias", () => client.StepPositionAsync("cam-b", WpdV3StepDirection.Left, WpdV3StepSize.Fine, 0));
        await Refused("CameraNotMovable", () => client.StepPositionAsync("CAM-A", WpdV3StepDirection.Left, WpdV3StepSize.Fine, 0));
        await Refused("UnknownDirection", () => client.StepPositionAsync("CAM-B", (WpdV3StepDirection)99, WpdV3StepSize.Fine, 0));
        await Refused("UnknownStepSize", () => client.StepPositionAsync("CAM-B", WpdV3StepDirection.Left, (WpdV3StepSize)99, 0));
        await Refused("InvalidFieldType", () => client.StepPositionAsync("CAM-B", WpdV3StepDirection.Left, WpdV3StepSize.Fine, -1));
        await Refused("InvalidFieldType", () => client.CapturePairAsync(-1));
        await Refused("InvalidFieldType", () => client.ReturnToAutomaticAsync(-1));
        await Refused("InvalidFieldType", () => client.AutoAdjustAsync(-1));
        await Refused("InvalidFieldType", () => client.ReleaseCameraHoldAsync(0));
        await Refused("InvalidFieldType", () => client.ReleaseCameraHoldAsync(-5));
        await Refused("InvalidFieldType", () => client.ApproveCaptureSettingsAsync(0));
        await Refused("InvalidFieldType", () => client.ApproveCaptureSettingsAsync(-5));

        // The two plain presses are the only ones that the plain call sends.
        foreach (var press in new[] { WpdV3Press.StepPosition, WpdV3Press.CapturePair, WpdV3Press.ReturnToAutomatic, WpdV3Press.AutoAdjust, WpdV3Press.ReleaseCameraHold, WpdV3Press.ApproveCaptureSettings })
        {
            await Check.ThrowsAsync<ArgumentException>(() => client.PressAsync(press));
        }

        Check.Equal(0, ids.Count);
        Check.Equal(sent, transport.Requests.Count);

        // The largest serials are sent.
        Check.True((await client.CapturePairAsync(int.MaxValue)).Succeeded, "The largest serial is sent.");
        Check.True((await client.ReleaseCameraHoldAsync(int.MaxValue)).Succeeded, "The largest hold serial is sent.");
        Check.True((await client.ApproveCaptureSettingsAsync(int.MaxValue)).Succeeded, "The largest settings serial is sent.");
        Check.Equal(3, ids.Count);
    }

    // ---- the sentence of a refusal is the Agent's, found by its code -------------------------------

    public static async Task ARefusedPressIsGivenTheSentenceOfHelloForItsCodeAsync()
    {
        var helloTable = WpdCameraAgentProtocolV3Tests.Hello().PressRefusals;
        var seen = new HashSet<string>();
        foreach (var press in Enum.GetValues<WpdV3Press>().Take(WpdCameraAgentProtocolV3.PressNames.Required.Count))
        {
            var codes = WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.Required[(int)press]];
            foreach (var code in codes)
            {
                var transport = new ScriptedTransport(request => OperationOf(request) == "press"
                    ? WpdCameraAgentProtocolV3Tests.Mutate("refuse-capture-live-not-running.response.json", root =>
                    {
                        root["requestId"] = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                        WpdCameraAgentProtocolV3Tests.Put(root, "code", code);
                    })
                    : AnswerLikeAnAgent(request));
                var client = await AcceptedClientAsync(transport);
                var refusal = (await CallAsync(client, press)).Refusal!;
                Check.Equal(code, refusal.Code!);
                Check.Equal(helloTable.Single(row => row.Code == code).Text, refusal.Text!);
                Check.Equal(WpdCameraAgentProtocolV3.RefusalDetails["PressNotAllowed"], refusal.Detail);
                seen.Add(code);
            }
        }

        Check.Equal(WpdCameraAgentProtocolV3.PressNotAllowedCodes.Count, seen.Count);

        // A code that the press cannot be refused with is a broken answer, whatever the table says for it.
        var wrong = new ScriptedTransport(request => OperationOf(request) == "press"
            ? WpdCameraAgentProtocolV3Tests.Mutate("refuse-capture-live-not-running.response.json", root =>
            {
                root["requestId"] = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                WpdCameraAgentProtocolV3Tests.Put(root, "code", "holdChanged");
            })
            : AnswerLikeAnAgent(request));
        var strict = await AcceptedClientAsync(wrong);
        try
        {
            await strict.CapturePairAsync(0);
            throw new InvalidOperationException("A code of another press was accepted.");
        }
        catch (HardwareProtocolViolationException exception)
        {
            Check.Equal("InvalidPayload", exception.ErrorCode);
        }

        Check.True(strict.IsDistrusted, "An answer that breaks the agreement distrusts the Agent.");
    }

    // ---- the waits --------------------------------------------------------------------------------

    public static async Task Stage3PressesWaitFiveSecondsAndTheOthersWaitAsBeforeAsync()
    {
        // The waits of the stage 3 presses and of the rest, against the earlier clients and against the document.
        Check.Equal(TimeSpan.FromSeconds(5), WpdCameraAgentClientV3.DefaultStage3PressTimeout);
        Check.Equal(WpdCameraAgentClientV2.DefaultRequestTimeout, WpdCameraAgentClientV3.DefaultRequestTimeout);
        Check.Equal(WpdCameraAgentClientV2.DefaultPressTimeout, WpdCameraAgentClientV3.DefaultPressTimeout);
        Check.Equal(WpdCameraAgentClient.DefaultRequestTimeout, WpdCameraAgentClientV3.DefaultRequestTimeout);
        Check.Equal(WpdCameraAgentClient.DefaultPressTimeout, WpdCameraAgentClientV3.DefaultPressTimeout);

        foreach (var invalid in new[] { TimeSpan.Zero, TimeSpan.FromSeconds(-1), TimeSpan.FromMinutes(11) })
        {
            var transport = new ScriptedTransport(AnswerLikeAnAgent);
            Check.Throws<ArgumentOutOfRangeException>(() => new WpdCameraAgentClientV3(transport, requestTimeout: invalid));
            Check.Throws<ArgumentOutOfRangeException>(() => new WpdCameraAgentClientV3(transport, pressTimeout: invalid));
            Check.Throws<ArgumentOutOfRangeException>(() => new WpdCameraAgentClientV3(transport, stage3PressTimeout: invalid));
        }

        // Which wait a call has is told by which of three clients lets it go: in each, one wait is short and the other
        // two are long, so a call that waits on the short one ends with a timeout at once, and the others are still
        // waiting when the test stops them.
        var quick = TimeSpan.FromMilliseconds(100);
        var long5 = TimeSpan.FromMinutes(5);
        await CheckWaitsAsync(
            "capture, release, approve",
            requestTimeout: long5,
            pressTimeout: long5,
            stage3PressTimeout: quick,
            quickCalls: ["CapturePair", "ReleaseCameraHold", "ApproveCaptureSettings", "Recalibration", "CaptureOne"]);
        await CheckWaitsAsync(
            "hand step, return, state, pictures",
            requestTimeout: quick,
            pressTimeout: long5,
            stage3PressTimeout: long5,
            quickCalls: ["state", "StepPosition", "ReturnToAutomatic", "AutoAdjust", "AutoFocus", "FocusNear", "FocusFar", "frame", "compositeFrame",
                "cameraSettings", "CameraSettings", "seamView", "calibration", "afArea", "MoveAfArea", "oneCameraCapture"]);
        // The put-away of the result may start Live View before the Agent answers, so it waits as long as a Live press.
        await CheckWaitsAsync(
            "start, stop and the put-away of the result",
            requestTimeout: long5,
            pressTimeout: quick,
            stage3PressTimeout: long5,
            quickCalls: ["StartLive", "StopLive", "DismissResult"]);
    }

    private static async Task CheckWaitsAsync(
        string label,
        TimeSpan requestTimeout,
        TimeSpan pressTimeout,
        TimeSpan stage3PressTimeout,
        string[] quickCalls)
    {
        var ids = new CountingPressIds();
        var requestNumber = 0;
        var client = await AcceptedClientAsync(
            new HelloThenHangingTransport(),
            requestIdFactory: () => $"wd-{Interlocked.Increment(ref requestNumber):D4}",
            pressIdFactory: ids.Next,
            requestTimeout: requestTimeout,
            pressTimeout: pressTimeout,
            stage3PressTimeout: stage3PressTimeout);

        var held = new List<(string Name, Task Task, CancellationTokenSource Source)>();
        foreach (var (name, call) in AllCalls())
        {
            if (quickCalls.Contains(name))
            {
                // The wait of this call is the short one: it ends with a timeout, and the caller did not cancel.
                try
                {
                    await call(client).WaitAsync(TimeSpan.FromSeconds(60));
                    throw new InvalidOperationException($"{label}: {name} got an answer from a transport that holds it.");
                }
                catch (TimeoutException exception) when (exception.Message.Contains("did not answer in time", StringComparison.Ordinal))
                {
                    // Expected: the client's own wait ran out.
                }
            }
            else
            {
                // The wait of this call is a long one: it is still waiting after the short wait would have ended.
                var source = new CancellationTokenSource();
                held.Add((name, Hold(client, name, source.Token), source));
            }
        }

        await Task.Delay(400);
        foreach (var (name, task, source) in held)
        {
            Check.False(task.IsCompleted, $"{label}: {name} ended although its wait is a long one.");
            source.Cancel();
            await Check.ThrowsAsync<OperationCanceledException>(() => task);
            source.Dispose();
        }

        Check.False(client.IsDistrusted, $"{label}: a wait that ran out is not the Agent's fault.");
    }

    private static Task Hold(IWpdCameraAgentClientV3 client, string name, CancellationToken token) => name switch
    {
        "state" => client.GetStateAsync(token),
        "StartLive" => client.PressAsync(WpdV3Press.StartLive, token),
        "StopLive" => client.PressAsync(WpdV3Press.StopLive, token),
        "StepPosition" => client.StepPositionAsync("CAM-B", WpdV3StepDirection.Left, WpdV3StepSize.Fine, 0, token),
        "CapturePair" => client.CapturePairAsync(0, token),
        "ReturnToAutomatic" => client.ReturnToAutomaticAsync(0, token),
        "AutoAdjust" => client.AutoAdjustAsync(0, token),
        "ReleaseCameraHold" => client.ReleaseCameraHoldAsync(1, token),
        "ApproveCaptureSettings" => client.ApproveCaptureSettingsAsync(1, token),
        "AutoFocus" or "FocusNear" or "FocusFar" => client.FocusAsync(Enum.Parse<WpdV3Press>(name), "CAM-B", token),
        "frame" => client.GetFrameAsync("CAM-A", token),
        "compositeFrame" => client.GetCompositeFrameAsync(token),
        "cameraSettings" => ((IWpdCameraSettingsClient)client).ReadCameraSettingsAsync(token),
        "CameraSettings" => ((IWpdCameraSettingsClient)client).CameraSettingsAsync(WpdCameraSettingsPresses.Reread(), token),
        "seamView" => ((IWpdSeamViewClient)client).ReadSeamViewAsync(token),
        "calibration" => ((IWpdCalibrationClient)client).ReadCalibrationAsync(token),
        "Recalibration" => ((IWpdCalibrationClient)client).RecalibrationAsync(WpdRecalibrationPresses.Open(), token),
        "afArea" => ((IWpdAfAreaClient)client).ReadAfAreaAsync(token),
        "MoveAfArea" => ((IWpdAfAreaClient)client).MoveAfAreaAsync(AfAreaPressForCalls, token),
        "oneCameraCapture" => ((IWpdOneCameraClient)client).ReadOneCameraCaptureAsync(token),
        "CaptureOne" => ((IWpdOneCameraClient)client).CaptureOneAsync("CAM-A", 0, token),
        "DismissResult" => ((IWpdResultDismissClient)client).DismissResultAsync(DismissResultPressForCalls, token),
        _ => throw new InvalidOperationException("No such call."),
    };

    public static Task TheClientSourceHoldsNoSentenceOfTheTableAsync()
    {
        WpdCameraAgentProtocolV3Tests.AssertSourceHoldsNoSentence("WpdCameraAgentClientV3.cs", WpdCameraAgentProtocolV3Tests.Hello());
        return Task.CompletedTask;
    }
}
