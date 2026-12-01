using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// Tests for the stage 4 client (Issues #351 and #434). They read the samples under
/// <c>tests/fixtures/wpd-camera-agent-v4</c> that the codec's tests read. The codec is the real one, and so is the
/// client; only the pipe is replaced.
/// </summary>
static class WpdCameraAgentClientV4Tests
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

    // An Agent of stage 4 in the "live, settings approved" state, answering from the samples.
    private static string AnswerLikeAnAgent(string requestJson)
    {
        var request = JsonNode.Parse(requestJson)!.AsObject();
        var requestId = request["requestId"]!.GetValue<string>();
        var payload = request["payload"]!.AsObject();
        switch (request["operation"]!.GetValue<string>())
        {
            case "hello":
                return WpdCameraAgentProtocolV4Tests.Mutate("hello.response.json", root => root["requestId"] = requestId);
            case "state":
                return WpdCameraAgentProtocolV4Tests.Mutate("state-live-ready.response.json", root => root["requestId"] = requestId);
            case "press":
                return WpdCameraAgentProtocolV4Tests.Mutate("press-start.response.json", root =>
                {
                    // The acceptance of a press repeats the request's fields.
                    root["requestId"] = requestId;
                    root["payload"] = payload.DeepClone();
                });
            case "frame":
                return WpdCameraAgentProtocolV4Tests.Mutate("frame.response.json", root =>
                {
                    root["requestId"] = requestId;
                    root["payload"]!.AsObject()["cameraAlias"] = payload["cameraAlias"]!.GetValue<string>();
                });
            case "compositeFrame":
                return WpdCameraAgentProtocolV4Tests.Mutate("composite-frame.response.json", root => root["requestId"] = requestId);
            default:
                throw new InvalidOperationException("The test Agent has no such operation.");
        }
    }

    private static async Task<WpdCameraAgentClientV4> AcceptedClientAsync(
        IHardwareCameraAgentTransport transport,
        Func<string>? requestIdFactory = null,
        Func<string>? pressIdFactory = null,
        TimeSpan? requestTimeout = null,
        TimeSpan? pressTimeout = null,
        TimeSpan? stagePressTimeout = null)
    {
        var client = new WpdCameraAgentClientV4(transport, requestIdFactory, pressIdFactory, requestTimeout, pressTimeout, stagePressTimeout);
        Check.True((await client.HelloAsync()).Succeeded, "The test Agent's hello is accepted.");
        return client;
    }

    // A press, with arguments that the client accepts, by the call of its own name.
    private static Task<WpdV4Reply<WpdV4PressResult>> CallAsync(
        IWpdCameraAgentClientV4 client,
        WpdV4Press press,
        CancellationToken cancellationToken = default) =>
        press switch
        {
            WpdV4Press.StartLive or WpdV4Press.StopLive => client.PressAsync(press, cancellationToken),
            WpdV4Press.StepPosition => client.StepPositionAsync("CAM-B", WpdV4StepDirection.Left, WpdV4StepSize.Fine, 0, cancellationToken),
            WpdV4Press.CapturePair => client.CapturePairAsync(0, cancellationToken),
            WpdV4Press.ReturnToAutomatic => client.ReturnToAutomaticAsync(0, cancellationToken),
            WpdV4Press.ReleaseCameraHold => client.ReleaseCameraHoldAsync(1, cancellationToken),
            WpdV4Press.ApproveCaptureSettings => client.ApproveCaptureSettingsAsync(1, cancellationToken),
            WpdV4Press.RecalibrationOpen => client.RecalibrationOpenAsync(cancellationToken),
            WpdV4Press.RecalibrationShoot => client.RecalibrationShootAsync(WpdV4Shot.Mat, 1, cancellationToken),
            WpdV4Press.RecalibrationAbort => client.RecalibrationAbortAsync(1, cancellationToken),
            WpdV4Press.RecalibrationDecide => client.RecalibrationDecideAsync(WpdV4Decision.Use, 1, 1, cancellationToken),
            WpdV4Press.RecalibrationLeave => client.RecalibrationLeaveAsync(1, cancellationToken),
            _ => throw new InvalidOperationException("No such press."),
        };

    // The call the client makes for a sample press request, with the arguments that the request carries.
    private static Task<WpdV4Reply<WpdV4PressResult>> CallForSampleAsync(IWpdCameraAgentClientV4 client, string requestFile)
    {
        var sent = WpdCameraAgentProtocolV4Tests.SentOf(requestFile);
        return sent.Press switch
        {
            WpdV4Press.StartLive or WpdV4Press.StopLive => client.PressAsync(sent.Press),
            WpdV4Press.StepPosition => client.StepPositionAsync(sent.CameraAlias!, sent.Direction!.Value, sent.Size!.Value, sent.SeenSerial!.Value),
            WpdV4Press.CapturePair => client.CapturePairAsync(sent.SeenSerial!.Value),
            WpdV4Press.ReturnToAutomatic => client.ReturnToAutomaticAsync(sent.SeenSerial!.Value),
            WpdV4Press.ReleaseCameraHold => client.ReleaseCameraHoldAsync(sent.SeenHoldSerial!.Value),
            WpdV4Press.ApproveCaptureSettings => client.ApproveCaptureSettingsAsync(sent.SeenSettingsSerial!.Value),
            WpdV4Press.RecalibrationOpen => client.RecalibrationOpenAsync(),
            WpdV4Press.RecalibrationShoot => client.RecalibrationShootAsync(sent.Shot!.Value, sent.SeenFlowSerial!.Value),
            WpdV4Press.RecalibrationAbort => client.RecalibrationAbortAsync(sent.SeenFlowSerial!.Value),
            WpdV4Press.RecalibrationDecide => client.RecalibrationDecideAsync(sent.Decision!.Value, sent.SeenFlowSerial!.Value, sent.SeenOutcomeId!.Value),
            WpdV4Press.RecalibrationLeave => client.RecalibrationLeaveAsync(sent.SeenFlowSerial!.Value),
            _ => throw new InvalidOperationException("No such press."),
        };
    }

    // Every call that sends something, as a list: used to show what a client that must not send does not send.
    private static IEnumerable<(string Name, Func<IWpdCameraAgentClientV4, Task> Call)> AllCalls()
    {
        yield return ("state", client => client.GetStateAsync());
        yield return ("StartLive", client => client.PressAsync(WpdV4Press.StartLive));
        yield return ("StopLive", client => client.PressAsync(WpdV4Press.StopLive));
        yield return ("StepPosition", client => client.StepPositionAsync("CAM-B", WpdV4StepDirection.Left, WpdV4StepSize.Fine, 0));
        yield return ("CapturePair", client => client.CapturePairAsync(0));
        yield return ("ReturnToAutomatic", client => client.ReturnToAutomaticAsync(0));
        yield return ("ReleaseCameraHold", client => client.ReleaseCameraHoldAsync(1));
        yield return ("ApproveCaptureSettings", client => client.ApproveCaptureSettingsAsync(1));
        yield return ("RecalibrationOpen", client => client.RecalibrationOpenAsync());
        yield return ("RecalibrationShoot", client => client.RecalibrationShootAsync(WpdV4Shot.Mat, 1));
        yield return ("RecalibrationAbort", client => client.RecalibrationAbortAsync(1));
        yield return ("RecalibrationDecide", client => client.RecalibrationDecideAsync(WpdV4Decision.Use, 1, 1));
        yield return ("RecalibrationLeave", client => client.RecalibrationLeaveAsync(1));
        yield return ("frame", client => client.GetFrameAsync("CAM-A"));
        yield return ("compositeFrame", client => client.GetCompositeFrameAsync());
    }

    // ---- the samples ------------------------------------------------------------------------------

    public static async Task ClientWritesAndReadsEverySampleAsync()
    {
        var accepted = WpdCameraAgentProtocolV4Tests.LoadCases().Where(sample => sample.Accept && sample.Request is not null).ToList();
        Check.True(accepted.Count > 0, "The index has accepted samples that carry a request.");

        foreach (var sample in accepted)
        {
            var currentRequestId = WpdCameraAgentProtocolV4Tests.RequestIdOf("hello.request.json");
            var currentPressId = new string('a', 32);
            var answer = WpdCameraAgentProtocolV4Tests.Read("hello.response.json");
            var transport = new ScriptedTransport(_ => answer);
            var client = new WpdCameraAgentClientV4(transport, () => currentRequestId, () => currentPressId);

            // The first request is the hello, and it is the sample byte for byte.
            Check.True((await client.HelloAsync()).Succeeded, $"{sample.Id}: hello must be accepted.");
            Check.Equal(1, transport.Requests.Count);
            Check.Equal(WpdCameraAgentProtocolV4Tests.Compact(WpdCameraAgentProtocolV4Tests.Read("hello.request.json")), transport.Requests[0]);
            Check.Equal(WpdCameraAgentProtocolV4.Stage, client.AcceptedHello!.Stage);
            Check.SequenceEqual(WpdCameraAgentProtocolV4Tests.Registered, client.RegisteredAliases);
            Check.SequenceEqual(new[] { "CAM-B" }, client.AcceptedHello.MovableCameras);
            if (sample.Operation == "hello")
            {
                continue;
            }

            currentRequestId = WpdCameraAgentProtocolV4Tests.RequestIdOf(sample.Request!);
            answer = WpdCameraAgentProtocolV4Tests.Read(sample.Response);
            var payload = WpdCameraAgentProtocolV4Tests.Node(sample.Request!)["payload"]!.AsObject();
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
            Check.Equal(WpdCameraAgentProtocolV4Tests.Compact(WpdCameraAgentProtocolV4Tests.Read(sample.Request!)), transport.Requests[1]);
            Check.False(client.IsDistrusted, $"{sample.Id}: an accepted answer does not distrust the Agent.");
            Check.False(client.IsVersionMismatch, $"{sample.Id}: an accepted answer is not a version mismatch.");
            Console.WriteLine($"  wpd-v4-client {sample.Id}: written as sampled, accepted");
        }
    }

    public static async Task ClientReadsEveryRefusalSampleAsTypedAsync()
    {
        var refused = WpdCameraAgentProtocolV4Tests.LoadCases().Where(sample => sample.Kind == "refuse").ToList();
        Check.True(refused.Count > 0, "The index has refusal samples.");

        var helloTable = WpdCameraAgentProtocolV4Tests.Hello().PressRefusals;
        foreach (var sample in refused)
        {
            var answerJson = WpdCameraAgentProtocolV4Tests.Read(sample.Response);
            var answerRequestId = WpdCameraAgentProtocolV4Tests.Node(sample.Response)["requestId"]!.GetValue<string>();
            var currentRequestId = WpdCameraAgentProtocolV4Tests.RequestIdOf("hello.request.json");
            var currentPressId = new string('a', 32);
            var answer = WpdCameraAgentProtocolV4Tests.Read("hello.response.json");
            var transport = new ScriptedTransport(_ => answer);
            var client = new WpdCameraAgentClientV4(transport, () => currentRequestId, () => currentPressId);

            if (sample.Operation == "hello")
            {
                // A refusal of a hello is an answer: the hello is not accepted and nothing else is written. The refusal
                // is in this version's envelope, so it is not a version mismatch either.
                currentRequestId = answerRequestId;
                answer = answerJson;
                var helloReply = await client.HelloAsync();
                Check.Equal(sample.ResultCode, helloReply.Refusal!.ResultCode);
                Check.True(client.AcceptedHello is null, $"{sample.Id}: a refused hello is not accepted.");
                Check.False(client.IsVersionMismatch, $"{sample.Id}: a refusal in a v4 envelope is not an Agent of another version.");
                Check.False(client.IsDistrusted, $"{sample.Id}: a refusal does not distrust the Agent.");
                await Check.ThrowsAsync<InvalidOperationException>(() => client.GetStateAsync());
                Check.Equal(1, transport.Requests.Count);
                continue;
            }

            Check.True((await client.HelloAsync()).Succeeded, $"{sample.Id}: hello must be accepted.");
            var before = transport.Requests.Count;
            currentRequestId = answerRequestId;
            answer = answerJson;
            WpdV4Refusal? refusal;

            // The client writes the requests that the Agent took as far as its decision as the samples have them; it has
            // no way to write the others (a field missing, extra or mistyped, a serial of 0, a shot or a decision that
            // is not in the table, another marker or schema, a request over the limit).
            if (sample.ResultCode is "PressNotAllowed" or "PressAlreadySeen")
            {
                currentPressId = WpdCameraAgentProtocolV4Tests.Node(sample.Request!)["payload"]!["pressId"]!.GetValue<string>();
                refusal = (await CallForSampleAsync(client, sample.Request!)).Refusal;
                Check.Equal(WpdCameraAgentProtocolV4Tests.Compact(WpdCameraAgentProtocolV4Tests.Read(sample.Request!)), transport.Requests[^1]);
            }
            else
            {
                // The Agent gives this refusal to a call that the client can make.
                refusal = sample.Operation switch
                {
                    "state" => (await client.GetStateAsync()).Refusal,
                    _ => (await client.PressAsync(WpdV4Press.StartLive)).Refusal,
                };
            }

            Check.True(refusal is not null, $"{sample.Id}: the answer is a refusal.");
            Check.Equal(sample.ResultCode, refusal!.ResultCode);
            Check.Equal(before + 1, transport.Requests.Count);
            if (sample.ResultCode == "PressNotAllowed")
            {
                // The sentence is the one of the Agent's table in hello for the code of the answer.
                var code = WpdCameraAgentProtocolV4Tests.Node(sample.Response)["payload"]!["code"]!.GetValue<string>();
                Check.Equal(code, refusal.Code!);
                Check.Equal(helloTable.Single(row => row.Code == code).Text, refusal.Text!);
            }
            else
            {
                Check.True(refusal.Code is null && refusal.Text is null, $"{sample.Id}: no code and no sentence of the table.");
            }

            Check.False(client.IsDistrusted, $"{sample.Id}: a refusal does not distrust the Agent.");
            Check.False(client.IsVersionMismatch, $"{sample.Id}: a refusal is not a version mismatch.");
            Console.WriteLine($"  wpd-v4-client {sample.Id}: refused ({sample.ResultCode}), typed");
        }
    }

    // ---- the hello comes first; a version that does not match stops the client --------------------

    public static async Task NothingIsWrittenBeforeAnAcceptedHelloAsync()
    {
        var transport = new ScriptedTransport(AnswerLikeAnAgent);
        var client = new WpdCameraAgentClientV4(transport);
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
        Check.Equal(WpdCameraAgentProtocolV4.Stage, client.AcceptedHello!.Stage);
        Check.Equal(WpdCameraAgentProtocolV4.PressNotAllowedCodes.Count, client.AcceptedHello.PressRefusals.Count);
        Check.Equal(WpdCameraAgentProtocolV4.PressNames.Required.Count, client.AcceptedHello.Presses.Count);
    }

    public static async Task AnAgentOfAnotherVersionStopsTheClientAndIsNotDistrustedAsync()
    {
        var mismatches = WpdCameraAgentProtocolV4Tests.LoadCases().Where(sample => sample.ReaderVerdict == "versionMismatch").ToList();
        Check.Equal(2, mismatches.Count);
        foreach (var sample in mismatches)
        {
            // The two answers of the closed set: the refusal of the previous version's codec, and a hello of this
            // version's envelope with another stage. The first request is the only one this Agent ever gets, and it is
            // not called untrusted.
            var answer = WpdCameraAgentProtocolV4Tests.Read(sample.Response);
            var transport = new ScriptedTransport(_ => answer);
            var client = new WpdCameraAgentClientV4(transport, () => WpdCameraAgentProtocolV4Tests.RequestIdOf("hello.request.json"));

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
            Console.WriteLine($"  wpd-v4-client {sample.Id}: version mismatch, nothing more sent, not distrusted");
        }

        // Every other answer that is not valid is an invalid answer: the Agent is distrusted, it is not a mismatch,
        // and nothing is sent to it because no hello was accepted.
        var invalidAnswers = new[]
        {
            WpdCameraAgentProtocolV4Tests.Read("v2-envelope-refusal-in-v4-reader.response.json"),
            WpdCameraAgentProtocolV4Tests.Mutate("hello.response.json", root => WpdCameraAgentProtocolV4Tests.Put(root, "stage", "4")),
            WpdCameraAgentProtocolV4Tests.Mutate("v3-codec-refuses-v4-hello.response.json", root => root["success"] = true),
            WpdCameraAgentProtocolV4Tests.Read("invalid-hello-press-count.response.json"),
        };
        foreach (var answer in invalidAnswers)
        {
            var transport = new ScriptedTransport(_ => answer);
            var client = new WpdCameraAgentClientV4(transport, () => WpdCameraAgentProtocolV4Tests.RequestIdOf("hello.request.json"));
            await Check.ThrowsAsync<HardwareProtocolViolationException>(() => client.HelloAsync());
            Check.True(client.IsDistrusted, "An invalid answer distrusts the Agent.");
            Check.False(client.IsVersionMismatch, "An invalid answer is not a version mismatch.");
            Check.True(client.AcceptedHello is null, "An invalid hello is not accepted.");
            Check.Equal(1, transport.Requests.Count);
            await Check.ThrowsAsync<InvalidOperationException>(() => client.GetStateAsync());
            Check.Equal(1, transport.Requests.Count);
        }

        // After an accepted hello, the refusal of the previous version is no more a mismatch than any other broken answer.
        var second = false;
        var after = new ScriptedTransport(request =>
            second && OperationOf(request) == "hello"
                ? WpdCameraAgentProtocolV4Tests.Mutate("v3-codec-refuses-v4-hello.response.json", root => root["requestId"] = JsonNode.Parse(request)!["requestId"]!.GetValue<string>())
                : AnswerLikeAnAgent(request));
        var accepted = await AcceptedClientAsync(after);
        second = true;
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => accepted.HelloAsync());
        Check.True(accepted.IsDistrusted, "A refusal of another version after the hello distrusts the Agent.");
        Check.False(accepted.IsVersionMismatch, "After an accepted hello it is not a version mismatch.");
    }

    public static async Task AnAnswerThatBreaksTheAgreementAfterTheHelloDistrustsTheAgentAsync()
    {
        var breakAnswer = false;
        var transport = new ScriptedTransport(request =>
            breakAnswer && OperationOf(request) == "state"
                ? WpdCameraAgentProtocolV4Tests.Read("v3-codec-refuses-v4-hello.response.json").Replace("wd-0001", JsonNode.Parse(request)!["requestId"]!.GetValue<string>(), StringComparison.Ordinal)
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
            Check.Equal("InvalidPayload", exception.ErrorCode);
        }

        Check.True(client.IsDistrusted, "The Agent is distrusted.");
        Check.False(client.IsVersionMismatch, "After an accepted hello it is not a version mismatch.");
        breakAnswer = false;

        // A distrusted Agent is sent a hello, a state and a stop, and nothing else: no press of the calibration either.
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
        var stop = await client.PressAsync(WpdV4Press.StopLive);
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
            return WpdCameraAgentProtocolV4Tests.Mutate("hello.response.json", root =>
            {
                root["requestId"] = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                WpdCameraAgentProtocolV4Tests.Put(root, "pressRefusals[25].text", "another sentence");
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
        foreach (var press in Enum.GetValues<WpdV4Press>())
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
            ? WpdCameraAgentProtocolV4Tests.Mutate("refuse-recal-open-busy.response.json", root => root["requestId"] = JsonNode.Parse(request)!["requestId"]!.GetValue<string>())
            : AnswerLikeAnAgent(request));
        var refused = await AcceptedClientAsync(refusing, pressIdFactory: refusedIds.Next);
        var reply = await refused.RecalibrationOpenAsync();
        Check.Equal("PressNotAllowed", reply.Refusal!.ResultCode);
        Check.Equal("busy", reply.Refusal.Code!);
        Check.Equal(2, refusing.Requests.Count);
        Check.Equal(1, refusedIds.Count);

        // A press ID that was used once is never written again: a factory that repeats one is refused before the wire.
        var sameId = new string('d', 32);
        var transport2 = new ScriptedTransport(AnswerLikeAnAgent);
        var client2 = await AcceptedClientAsync(transport2, pressIdFactory: () => sameId);
        Check.True((await client2.RecalibrationOpenAsync()).Succeeded, "The first press is sent.");
        var sent = transport2.Requests.Count;
        try
        {
            await client2.RecalibrationLeaveAsync(1);
            throw new InvalidOperationException("A press ID was used twice.");
        }
        catch (HardwareProtocolViolationException exception)
        {
            Check.Equal("InvalidPressId", exception.ErrorCode);
        }

        Check.Equal(sent, transport2.Requests.Count);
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

        await Refused("UnknownCameraAlias", () => client.StepPositionAsync("CAM-Z", WpdV4StepDirection.Left, WpdV4StepSize.Fine, 0));
        await Refused("CameraNotMovable", () => client.StepPositionAsync("CAM-A", WpdV4StepDirection.Left, WpdV4StepSize.Fine, 0));
        await Refused("InvalidFieldType", () => client.CapturePairAsync(-1));
        await Refused("InvalidFieldType", () => client.ReleaseCameraHoldAsync(0));
        await Refused("InvalidFieldType", () => client.ApproveCaptureSettingsAsync(0));
        await Refused("InvalidFieldType", () => client.RecalibrationShootAsync(WpdV4Shot.Mat, 0));
        await Refused("InvalidFieldType", () => client.RecalibrationShootAsync(WpdV4Shot.Drawing, -1));
        await Refused("InvalidFieldType", () => client.RecalibrationShootAsync((WpdV4Shot)9, 1));
        await Refused("InvalidFieldType", () => client.RecalibrationAbortAsync(0));
        await Refused("InvalidFieldType", () => client.RecalibrationAbortAsync(-5));
        await Refused("InvalidFieldType", () => client.RecalibrationDecideAsync(WpdV4Decision.Use, 0, 1));
        await Refused("InvalidFieldType", () => client.RecalibrationDecideAsync(WpdV4Decision.Use, 1, 0));
        await Refused("InvalidFieldType", () => client.RecalibrationDecideAsync((WpdV4Decision)9, 1, 1));
        await Refused("InvalidFieldType", () => client.RecalibrationLeaveAsync(0));
        await Refused("InvalidFieldType", () => client.RecalibrationLeaveAsync(-1));

        // The two plain presses are the only ones that the plain call sends.
        foreach (var press in Enum.GetValues<WpdV4Press>().Where(press => press is not (WpdV4Press.StartLive or WpdV4Press.StopLive)))
        {
            await Check.ThrowsAsync<ArgumentException>(() => client.PressAsync(press));
        }

        Check.Equal(0, ids.Count);
        Check.Equal(sent, transport.Requests.Count);

        // The largest serials are sent, and each press of the calibration is one request with its own press ID.
        Check.True((await client.CapturePairAsync(int.MaxValue)).Succeeded, "The largest serial is sent.");
        Check.True((await client.RecalibrationShootAsync(WpdV4Shot.Drawing, int.MaxValue)).Succeeded, "The largest flow serial is sent.");
        Check.True((await client.RecalibrationDecideAsync(WpdV4Decision.Quit, int.MaxValue, int.MaxValue)).Succeeded, "The largest outcome id is sent.");
        Check.Equal(3, ids.Count);
    }

    // ---- the presses of the calibration -----------------------------------------------------------

    public static async Task EachPressOfTheCalibrationWritesItsOwnRequestAsync()
    {
        var transport = new ScriptedTransport(AnswerLikeAnAgent);
        var ids = new CountingPressIds();
        var client = await AcceptedClientAsync(transport, pressIdFactory: ids.Next);
        var before = transport.Requests.Count;

        var open = await client.RecalibrationOpenAsync();
        var shoot = await client.RecalibrationShootAsync(WpdV4Shot.Drawing, 481261);
        var abort = await client.RecalibrationAbortAsync(481263);
        var decide = await client.RecalibrationDecideAsync(WpdV4Decision.UseUnchecked, 481265, 733140);
        var leave = await client.RecalibrationLeaveAsync(481260);
        Check.Equal(before + 5, transport.Requests.Count);
        Check.Equal(5, ids.Count);

        var expected = new (WpdV4Press Press, string Name)[]
        {
            (WpdV4Press.RecalibrationOpen, "RecalibrationOpen"),
            (WpdV4Press.RecalibrationShoot, "RecalibrationShoot"),
            (WpdV4Press.RecalibrationAbort, "RecalibrationAbort"),
            (WpdV4Press.RecalibrationDecide, "RecalibrationDecide"),
            (WpdV4Press.RecalibrationLeave, "RecalibrationLeave"),
        };
        var replies = new[] { open, shoot, abort, decide, leave };
        for (var index = 0; index < expected.Length; index++)
        {
            var request = JsonNode.Parse(transport.Requests[before + index])!;
            Check.Equal("press", request["operation"]!.GetValue<string>());
            Check.Equal(expected[index].Name, request["payload"]!["press"]!.GetValue<string>());
            Check.Equal(request["payload"]!["pressId"]!.GetValue<string>(), replies[index].Value!.PressId);
            Check.Equal(expected[index].Press, replies[index].Value!.Press);
        }

        Check.Equal(WpdV4Shot.Drawing, shoot.Value!.Shot!.Value);
        Check.Equal(481261, shoot.Value.SeenFlowSerial!.Value);
        Check.Equal(WpdV4Decision.UseUnchecked, decide.Value!.Decision!.Value);
        Check.Equal(733140, decide.Value.SeenOutcomeId!.Value);

        // The Agent that does not repeat what was sent is not trusted: an acceptance of another decision is broken.
        var wrong = new ScriptedTransport(request => OperationOf(request) == "press"
            ? WpdCameraAgentProtocolV4Tests.Mutate("press-recal-decide-use.response.json", root =>
            {
                var requested = JsonNode.Parse(request)!;
                root["requestId"] = requested["requestId"]!.GetValue<string>();
                root["payload"] = requested["payload"]!.DeepClone();
                WpdCameraAgentProtocolV4Tests.Put(root, "decision", "quit");
            })
            : AnswerLikeAnAgent(request));
        var strict = await AcceptedClientAsync(wrong);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => strict.RecalibrationDecideAsync(WpdV4Decision.Use, 1, 1));
        Check.True(strict.IsDistrusted, "An acceptance of another decision breaks the agreement.");
    }

    // ---- the sentence of a refusal is the Agent's, found by its code -------------------------------

    public static async Task ARefusedPressIsGivenTheSentenceOfHelloForItsCodeAsync()
    {
        var helloTable = WpdCameraAgentProtocolV4Tests.Hello().PressRefusals;
        var seen = new HashSet<string>();
        foreach (var press in Enum.GetValues<WpdV4Press>())
        {
            var codes = WpdCameraAgentProtocolV4.PressCodes[WpdCameraAgentProtocolV4.PressNames.Required[(int)press]];
            foreach (var code in codes)
            {
                var transport = new ScriptedTransport(request => OperationOf(request) == "press"
                    ? WpdCameraAgentProtocolV4Tests.Mutate("refuse-capture-live-not-running.response.json", root =>
                    {
                        root["requestId"] = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                        WpdCameraAgentProtocolV4Tests.Put(root, "code", code);
                    })
                    : AnswerLikeAnAgent(request));
                var client = await AcceptedClientAsync(transport);
                var refusal = (await CallAsync(client, press)).Refusal!;
                Check.Equal(code, refusal.Code!);
                Check.Equal(helloTable.Single(row => row.Code == code).Text, refusal.Text!);
                Check.Equal(WpdCameraAgentProtocolV4.RefusalDetails["PressNotAllowed"], refusal.Detail);
                seen.Add(code);
            }
        }

        Check.Equal(WpdCameraAgentProtocolV4.PressNotAllowedCodes.Count, seen.Count);

        // A code that the press cannot be refused with is a broken answer, whatever the table says for it.
        var wrong = new ScriptedTransport(request => OperationOf(request) == "press"
            ? WpdCameraAgentProtocolV4Tests.Mutate("refuse-capture-live-not-running.response.json", root =>
            {
                root["requestId"] = JsonNode.Parse(request)!["requestId"]!.GetValue<string>();
                WpdCameraAgentProtocolV4Tests.Put(root, "code", "flowChanged");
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

    public static async Task StagePressesWaitFiveSecondsAndTheOthersWaitAsBeforeAsync()
    {
        // The waits of the presses that the Agent answers when it has taken them, and of the rest, against the earlier
        // clients and against the document.
        Check.Equal(TimeSpan.FromSeconds(5), WpdCameraAgentClientV4.DefaultStagePressTimeout);
        Check.Equal(WpdCameraAgentClientV3.DefaultStage3PressTimeout, WpdCameraAgentClientV4.DefaultStagePressTimeout);
        Check.Equal(WpdCameraAgentClientV3.DefaultRequestTimeout, WpdCameraAgentClientV4.DefaultRequestTimeout);
        Check.Equal(WpdCameraAgentClientV3.DefaultPressTimeout, WpdCameraAgentClientV4.DefaultPressTimeout);

        foreach (var invalid in new[] { TimeSpan.Zero, TimeSpan.FromSeconds(-1), TimeSpan.FromMinutes(11) })
        {
            var transport = new ScriptedTransport(AnswerLikeAnAgent);
            Check.Throws<ArgumentOutOfRangeException>(() => new WpdCameraAgentClientV4(transport, requestTimeout: invalid));
            Check.Throws<ArgumentOutOfRangeException>(() => new WpdCameraAgentClientV4(transport, pressTimeout: invalid));
            Check.Throws<ArgumentOutOfRangeException>(() => new WpdCameraAgentClientV4(transport, stagePressTimeout: invalid));
        }

        // Which wait a call has is told by which of three clients lets it go: in each, one wait is short and the other
        // two are long, so a call that waits on the short one ends with a timeout at once, and the others are still
        // waiting when the test stops them.
        var quick = TimeSpan.FromMilliseconds(100);
        var long5 = TimeSpan.FromMinutes(5);
        await CheckWaitsAsync(
            "capture, release, approve and the calibration",
            requestTimeout: long5,
            pressTimeout: long5,
            stagePressTimeout: quick,
            quickCalls: ["CapturePair", "ReleaseCameraHold", "ApproveCaptureSettings", "RecalibrationOpen", "RecalibrationShoot", "RecalibrationAbort", "RecalibrationDecide", "RecalibrationLeave"]);
        await CheckWaitsAsync(
            "hand step, return, state, pictures",
            requestTimeout: quick,
            pressTimeout: long5,
            stagePressTimeout: long5,
            quickCalls: ["state", "StepPosition", "ReturnToAutomatic", "frame", "compositeFrame"]);
        await CheckWaitsAsync(
            "start and stop",
            requestTimeout: long5,
            pressTimeout: quick,
            stagePressTimeout: long5,
            quickCalls: ["StartLive", "StopLive"]);
    }

    private static async Task CheckWaitsAsync(
        string label,
        TimeSpan requestTimeout,
        TimeSpan pressTimeout,
        TimeSpan stagePressTimeout,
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
            stagePressTimeout: stagePressTimeout);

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

    private static Task Hold(IWpdCameraAgentClientV4 client, string name, CancellationToken token) => name switch
    {
        "state" => client.GetStateAsync(token),
        "StartLive" => client.PressAsync(WpdV4Press.StartLive, token),
        "StopLive" => client.PressAsync(WpdV4Press.StopLive, token),
        "StepPosition" => client.StepPositionAsync("CAM-B", WpdV4StepDirection.Left, WpdV4StepSize.Fine, 0, token),
        "CapturePair" => client.CapturePairAsync(0, token),
        "ReturnToAutomatic" => client.ReturnToAutomaticAsync(0, token),
        "ReleaseCameraHold" => client.ReleaseCameraHoldAsync(1, token),
        "ApproveCaptureSettings" => client.ApproveCaptureSettingsAsync(1, token),
        "RecalibrationOpen" => client.RecalibrationOpenAsync(token),
        "RecalibrationShoot" => client.RecalibrationShootAsync(WpdV4Shot.Mat, 1, token),
        "RecalibrationAbort" => client.RecalibrationAbortAsync(1, token),
        "RecalibrationDecide" => client.RecalibrationDecideAsync(WpdV4Decision.Use, 1, 1, token),
        "RecalibrationLeave" => client.RecalibrationLeaveAsync(1, token),
        "frame" => client.GetFrameAsync("CAM-A", token),
        "compositeFrame" => client.GetCompositeFrameAsync(token),
        _ => throw new InvalidOperationException("No such call."),
    };

    public static Task TheClientSourceHoldsNoSentenceOfTheTableAsync()
    {
        WpdCameraAgentProtocolV4Tests.AssertSourceHoldsNoSentence("WpdCameraAgentClientV4.cs", WpdCameraAgentProtocolV4Tests.Hello());
        return Task.CompletedTask;
    }
}
