using System.Buffers.Binary;
using System.IO.Pipes;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// Tests for the stage 2 client and the stage 2 parts of the Agent's life (Issue #351). They read the samples under
/// <c>tests/fixtures/wpd-camera-agent-v2</c> that the codec's tests read, and they answer the client with the answer
/// of an Agent of stage 1 (the sample made by the C++ codec of stage 1). The codec is the real one, and so is the
/// client; only the pipe is replaced, except in the one test that uses a real pipe.
/// </summary>
static class WpdCameraAgentClientV2Tests
{
    private static readonly string FixtureDirectory =
        Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v2");

    private const string HelloRequestId = "wd-0001";

    private static string Read(string name)
    {
        var path = Path.Combine(FixtureDirectory, name);
        Check.True(File.Exists(path), $"The sample '{name}' was not copied next to the test binary.");
        return File.ReadAllText(path, new UTF8Encoding(false, true));
    }

    private static JsonObject Node(string name) => JsonNode.Parse(Read(name))!.AsObject();

    private static string RequestIdOf(string requestFile) => Node(requestFile)["requestId"]!.GetValue<string>();

    private static string Mutate(string name, Action<JsonObject> edit)
    {
        var root = Node(name);
        edit(root);
        return root.ToJsonString(new JsonSerializerOptions { Encoder = System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping });
    }

    // The text with the white space outside strings taken out: the form the writers write.
    private static string Compact(string text)
    {
        var output = new StringBuilder(text.Length);
        var inString = false;
        var escaped = false;
        foreach (var character in text)
        {
            if (inString)
            {
                output.Append(character);
                if (escaped)
                {
                    escaped = false;
                }
                else if (character == '\\')
                {
                    escaped = true;
                }
                else if (character == '"')
                {
                    inString = false;
                }

                continue;
            }

            if (character is ' ' or '\n' or '\r' or '\t')
            {
                continue;
            }

            output.Append(character);
            if (character == '"')
            {
                inString = true;
            }
        }

        return output.ToString();
    }

    private sealed record SampleCase(string Id, string Operation, bool Accept, string? Request, string Response, string ResultCode);

    private static List<SampleCase> LoadCases()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var cases = new List<SampleCase>();
        foreach (var item in document.RootElement.GetProperty("cases").EnumerateArray())
        {
            cases.Add(new SampleCase(
                item.GetProperty("id").GetString()!,
                item.GetProperty("operation").GetString()!,
                item.GetProperty("kind").GetString() == "accept",
                item.TryGetProperty("request", out var request) ? request.GetString() : null,
                item.GetProperty("response").GetString()!,
                item.GetProperty("resultCode").GetString()!));
        }

        return cases;
    }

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

    private sealed class FailingTransport(Func<Exception> failure) : IHardwareCameraAgentTransport
    {
        private int _count;

        public int Count => Volatile.Read(ref _count);

        public Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default)
        {
            Interlocked.Increment(ref _count);
            throw failure();
        }
    }

    private sealed class HangingTransport : IHardwareCameraAgentTransport
    {
        private int _count;

        public int Count => Volatile.Read(ref _count);

        public async Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default)
        {
            Interlocked.Increment(ref _count);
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

    // An Agent of stage 2 in the "live" state, answering from the samples.
    private static string AnswerLikeAnAgent(string requestJson)
    {
        var request = JsonNode.Parse(requestJson)!.AsObject();
        var requestId = request["requestId"]!.GetValue<string>();
        var payload = request["payload"]!.AsObject();
        switch (request["operation"]!.GetValue<string>())
        {
            case "hello":
                return Mutate("hello.response.json", root => root["requestId"] = requestId);
            case "state":
                return Mutate("state-live.response.json", root => root["requestId"] = requestId);
            case "press":
                return Mutate("press-step.response.json", root =>
                {
                    root["requestId"] = requestId;
                    var echo = root["payload"]!.AsObject();
                    var name = payload["press"]!.GetValue<string>();
                    echo["press"] = name;
                    echo["pressId"] = payload["pressId"]!.GetValue<string>();
                    if (name == "StepPosition")
                    {
                        foreach (var key in new[] { "cameraAlias", "direction", "size" })
                        {
                            echo[key] = payload[key]!.GetValue<string>();
                        }

                        echo["seenSerial"] = payload["seenSerial"]!.GetValue<int>();
                    }
                    else
                    {
                        echo.Remove("cameraAlias");
                        echo.Remove("direction");
                        echo.Remove("size");
                        echo.Remove("seenSerial");
                    }
                });
            case "frame":
                return Mutate("frame.response.json", root =>
                {
                    root["requestId"] = requestId;
                    root["payload"]!.AsObject()["cameraAlias"] = payload["cameraAlias"]!.GetValue<string>();
                });
            case "compositeFrame":
                return Mutate("composite-frame.response.json", root => root["requestId"] = requestId);
            default:
                throw new InvalidOperationException("The test Agent has no such operation.");
        }
    }

    private static async Task<WpdCameraAgentClientV2> AcceptedClientAsync(
        IHardwareCameraAgentTransport transport,
        Func<string>? requestIdFactory = null,
        Func<string>? pressIdFactory = null,
        TimeSpan? requestTimeout = null,
        TimeSpan? pressTimeout = null)
    {
        var client = new WpdCameraAgentClientV2(transport, requestIdFactory, pressIdFactory, requestTimeout, pressTimeout);
        Check.True((await client.HelloAsync()).Succeeded, "The test Agent's hello is accepted.");
        return client;
    }

    // ---- the samples ------------------------------------------------------------------------------

    public static async Task ClientWritesAndReadsEverySampleAsync()
    {
        var accepted = LoadCases().Where(sample => sample.Accept && sample.Request is not null).ToList();
        Check.Equal(15, accepted.Count);

        foreach (var sample in accepted)
        {
            var currentRequestId = RequestIdOf("hello.request.json");
            var currentPressId = new string('a', 32);
            var answer = Read("hello.response.json");
            var transport = new ScriptedTransport(_ => answer);
            var client = new WpdCameraAgentClientV2(transport, () => currentRequestId, () => currentPressId);

            // The first request is the hello, and it is the sample byte for byte.
            Check.True((await client.HelloAsync()).Succeeded, $"{sample.Id}: hello must be accepted.");
            Check.Equal(1, transport.Requests.Count);
            Check.Equal(Compact(Read("hello.request.json")), transport.Requests[0]);
            Check.Equal(WpdCameraAgentProtocolV2.Stage, client.AcceptedHello!.Stage);
            Check.SequenceEqual(new[] { "CAM-A", "CAM-B" }, client.RegisteredAliases);
            Check.SequenceEqual(new[] { "CAM-B" }, client.AcceptedHello.MovableCameras);
            if (sample.Operation == "hello")
            {
                continue;
            }

            currentRequestId = RequestIdOf(sample.Request!);
            answer = Read(sample.Response);
            var payload = Node(sample.Request!)["payload"]!.AsObject();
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
                    WpdCameraAgentReply<WpdV2PressResult> reply;
                    var name = payload["press"]!.GetValue<string>();
                    if (name == "StepPosition")
                    {
                        var direction = (WpdV2StepDirection)WpdCameraAgentProtocolV2.DirectionNames.ToList().IndexOf(payload["direction"]!.GetValue<string>());
                        var size = (WpdV2StepSize)WpdCameraAgentProtocolV2.StepSizeNames.ToList().IndexOf(payload["size"]!.GetValue<string>());
                        reply = await client.StepPositionAsync(
                            payload["cameraAlias"]!.GetValue<string>(), direction, size, payload["seenSerial"]!.GetValue<int>());
                        Check.Equal(payload["seenSerial"]!.GetValue<int>(), reply.Value!.SeenSerial!.Value);
                        Check.Equal(direction, reply.Value.Direction!.Value);
                        Check.Equal(size, reply.Value.Size!.Value);
                    }
                    else
                    {
                        reply = await client.PressAsync(name == "StartLive" ? WpdV2Press.StartLive : WpdV2Press.StopLive);
                    }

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
            Check.Equal(Compact(Read(sample.Request!)), transport.Requests[1]);
            Check.False(client.IsDistrusted, $"{sample.Id}: an accepted answer does not distrust the Agent.");
            Check.False(client.IsVersionMismatch, $"{sample.Id}: an accepted answer is not a version mismatch.");
            Console.WriteLine($"  wpd-v2-client {sample.Id}: written as sampled, accepted");
        }
    }

    public static async Task ClientReadsEveryRefusalSampleAsTypedAsync()
    {
        var refused = LoadCases().Where(sample => !sample.Accept).ToList();
        Check.Equal(22, refused.Count);

        // The client writes these as sampled; it is the Agent that refuses them.
        string[] writtenAsSampled = ["refuse-press-reuse", "refuse-step-not-allowed", "frame-unavailable", "composite-frame-unavailable"];

        foreach (var sample in refused)
        {
            var answerJson = Read(sample.Response);
            var answerRequestId = Node(sample.Response)["requestId"]!.GetValue<string>();
            var currentRequestId = RequestIdOf("hello.request.json");
            var currentPressId = new string('a', 32);
            var answer = Read("hello.response.json");
            var transport = new ScriptedTransport(_ => answer);
            var client = new WpdCameraAgentClientV2(transport, () => currentRequestId, () => currentPressId);

            if (sample.Operation == "hello")
            {
                // A refusal of a hello is an answer: the hello is not accepted and nothing else is written.
                currentRequestId = answerRequestId;
                answer = answerJson;
                var helloReply = await client.HelloAsync();
                Check.Equal(sample.ResultCode, helloReply.Refusal!.ResultCode);
                Check.True(client.AcceptedHello is null, $"{sample.Id}: a refused hello is not accepted.");
                Check.False(client.IsVersionMismatch, $"{sample.Id}: a refusal in a v2 envelope is not a v1 Agent.");
                Check.False(client.IsDistrusted, $"{sample.Id}: a refusal does not distrust the Agent.");
                await Check.ThrowsAsync<InvalidOperationException>(() => client.GetStateAsync());
                Check.Equal(1, transport.Requests.Count);
                continue;
            }

            Check.True((await client.HelloAsync()).Succeeded, $"{sample.Id}: hello must be accepted.");
            var before = transport.Requests.Count;
            var requestFile = sample.Request;
            var payload = requestFile is null ? new JsonObject() : Node(requestFile)["payload"]!.AsObject();

            switch (sample.Id)
            {
                case "refuse-step-alias-case":
                case "refuse-step-reference-camera":
                case "refuse-step-unknown-direction":
                case "refuse-step-direction-case":
                case "refuse-step-unknown-size":
                {
                    // The client refuses to write these. Nothing reaches the wire and the Agent is not blamed.
                    var expected = sample.ResultCode;
                    var alias = sample.Id is "refuse-step-alias-case" or "refuse-step-reference-camera"
                        ? payload["cameraAlias"]!.GetValue<string>()
                        : "CAM-B";
                    var direction = sample.Id is "refuse-step-unknown-direction" or "refuse-step-direction-case"
                        ? (WpdV2StepDirection)99
                        : WpdV2StepDirection.Right;
                    var size = sample.Id == "refuse-step-unknown-size" ? (WpdV2StepSize)99 : WpdV2StepSize.Fine;
                    try
                    {
                        await client.StepPositionAsync(alias, direction, size, 0);
                        throw new InvalidOperationException($"{sample.Id}: the client wrote a request that the Agent refuses.");
                    }
                    catch (HardwareProtocolViolationException exception)
                    {
                        Check.Equal(expected, exception.ErrorCode);
                    }

                    Check.Equal(before, transport.Requests.Count);
                    Check.False(client.IsDistrusted, $"{sample.Id}: a request the client refused to write is not the Agent's fault.");
                    break;
                }

                default:
                {
                    // Drive a call the client can make, and let the Agent give this refusal to it.
                    currentRequestId = answerRequestId;
                    answer = answerJson;
                    WpdCameraAgentRefusal? refusal;
                    switch (sample.Operation)
                    {
                        case "press" when payload["press"]?.GetValue<string>() == "StepPosition" && writtenAsSampled.Contains(sample.Id):
                        {
                            currentPressId = payload["pressId"]!.GetValue<string>();
                            var direction = (WpdV2StepDirection)WpdCameraAgentProtocolV2.DirectionNames.ToList().IndexOf(payload["direction"]!.GetValue<string>());
                            var size = (WpdV2StepSize)WpdCameraAgentProtocolV2.StepSizeNames.ToList().IndexOf(payload["size"]!.GetValue<string>());
                            refusal = (await client.StepPositionAsync(
                                payload["cameraAlias"]!.GetValue<string>(), direction, size, payload["seenSerial"]!.GetValue<int>())).Refusal;
                            break;
                        }

                        case "press":
                            refusal = (await client.PressAsync(WpdV2Press.StartLive)).Refusal;
                            break;
                        case "frame":
                            refusal = (await client.GetFrameAsync("CAM-A")).Refusal;
                            break;
                        case "compositeFrame":
                            refusal = (await client.GetCompositeFrameAsync()).Refusal;
                            break;
                        default:
                            refusal = (await client.GetStateAsync()).Refusal;
                            break;
                    }

                    Check.True(refusal is not null, $"{sample.Id}: the answer must be read as a refusal.");
                    Check.Equal(sample.ResultCode, refusal!.ResultCode);
                    Check.Equal(WpdCameraAgentProtocolV2.RefusalDetails[sample.ResultCode], refusal.Detail);
                    Check.Equal(before + 1, transport.Requests.Count);
                    if (writtenAsSampled.Contains(sample.Id))
                    {
                        Check.Equal(Compact(Read(requestFile!)), transport.Requests[^1]);
                    }

                    Check.False(client.IsDistrusted, $"{sample.Id}: a refusal does not distrust the Agent.");
                    Check.False(client.IsVersionMismatch, $"{sample.Id}: a refusal is not a version mismatch.");
                    break;
                }
            }

            Console.WriteLine($"  wpd-v2-client {sample.Id}: refused ({sample.ResultCode}) as typed");
        }
    }

    // ---- the first hello, and an Agent of another version -----------------------------------------

    public static async Task NothingIsWrittenBeforeAnAcceptedHelloAsync()
    {
        var transport = new ScriptedTransport(AnswerLikeAnAgent);
        var pressIds = new CountingPressIds();
        var client = new WpdCameraAgentClientV2(transport, pressIdFactory: pressIds.Next);
        Check.Equal(0, client.RegisteredAliases.Count);
        Check.True(client.AcceptedHello is null, "No hello has been answered.");

        await Check.ThrowsAsync<InvalidOperationException>(() => client.GetStateAsync());
        await Check.ThrowsAsync<InvalidOperationException>(() => client.PressAsync(WpdV2Press.StartLive));
        await Check.ThrowsAsync<InvalidOperationException>(() => client.PressAsync(WpdV2Press.StopLive));
        await Check.ThrowsAsync<InvalidOperationException>(() => client.StepPositionAsync("CAM-B", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0));
        await Check.ThrowsAsync<InvalidOperationException>(() => client.GetFrameAsync("CAM-A"));
        await Check.ThrowsAsync<InvalidOperationException>(() => client.GetCompositeFrameAsync());
        Check.Equal(0, transport.Requests.Count);
        Check.Equal(0, pressIds.Count);

        // A hello whose camera list is empty is refused by the codec; the client then still has no list to hand
        // to the state reader, and still sends nothing but hellos.
        var emptyList = new ScriptedTransport(request =>
        {
            var node = JsonNode.Parse(request)!.AsObject();
            return Mutate("hello.response.json", root =>
            {
                root["requestId"] = node["requestId"]!.GetValue<string>();
                root["payload"]!.AsObject()["cameras"] = new JsonArray();
            });
        });
        var emptyClient = new WpdCameraAgentClientV2(emptyList);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => emptyClient.HelloAsync());
        Check.Equal(0, emptyClient.RegisteredAliases.Count);
        await Check.ThrowsAsync<InvalidOperationException>(() => emptyClient.GetStateAsync());
        Check.Equal(1, emptyList.Requests.Count);

        // The hello that is accepted is the only list the state reader is given, and a different hello later is
        // a broken agreement.
        var changing = false;
        var changingTransport = new ScriptedTransport(request =>
        {
            var node = JsonNode.Parse(request)!.AsObject();
            return Mutate("hello.response.json", root =>
            {
                root["requestId"] = node["requestId"]!.GetValue<string>();
                if (changing)
                {
                    root["payload"]!.AsObject()["stage"] = 2;
                    root["payload"]!["cameras"] = new JsonArray("CAM-A", "CAM-B", "CAM-C");
                    root["payload"]!["stepPosition"]!["cameras"] = new JsonArray("CAM-B", "CAM-C");
                }
            });
        });
        var changingClient = await AcceptedClientAsync(changingTransport);
        Check.SequenceEqual(new[] { "CAM-A", "CAM-B" }, changingClient.RegisteredAliases);
        changing = true;
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => changingClient.HelloAsync());
        Check.True(changingClient.IsDistrusted, "A changed hello distrusts the Agent.");
        Check.SequenceEqual(new[] { "CAM-A", "CAM-B" }, changingClient.RegisteredAliases);
    }

    public static async Task AnAgentOfStageOneStopsTheClientAndNothingFallsBackToV1Async()
    {
        // The answer of the real stage 1 Agent's codec to the v2 hello.
        var v1Answer = Read("v1-codec-refuses-v2-hello.response.json");
        Check.Equal("a0.camera-agent.wpd-dual.v1", Node("v1-codec-refuses-v2-hello.response.json")["schemaVersion"]!.GetValue<string>());

        var pressIds = new CountingPressIds();
        var transport = new ScriptedTransport(_ => v1Answer);
        var client = new WpdCameraAgentClientV2(transport, () => HelloRequestId, pressIds.Next);
        try
        {
            await client.HelloAsync();
            throw new InvalidOperationException("The stage 1 answer was accepted.");
        }
        catch (HardwareProtocolViolationException exception)
        {
            Check.Equal(WpdCameraAgentProtocolV2.RefusalCodes.ProtocolRequired, exception.ErrorCode);
        }

        Check.True(client.IsVersionMismatch, "The client knows that the versions do not match.");
        Check.True(client.IsDistrusted, "The answer is not accepted.");
        Check.True(client.AcceptedHello is null, "Nothing was accepted.");
        Check.Equal(1, transport.Requests.Count);
        Check.Equal(Compact(Read("hello.request.json")), transport.Requests[0]);

        // From now on nothing at all is written: not a state, not a press, not a stop, not another hello.
        await Check.ThrowsAsync<InvalidOperationException>(() => client.HelloAsync());
        await Check.ThrowsAsync<InvalidOperationException>(() => client.GetStateAsync());
        await Check.ThrowsAsync<InvalidOperationException>(() => client.PressAsync(WpdV2Press.StartLive));
        await Check.ThrowsAsync<InvalidOperationException>(() => client.PressAsync(WpdV2Press.StopLive));
        await Check.ThrowsAsync<InvalidOperationException>(() => client.StepPositionAsync("CAM-B", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0));
        await Check.ThrowsAsync<InvalidOperationException>(() => client.GetFrameAsync("CAM-A"));
        await Check.ThrowsAsync<InvalidOperationException>(() => client.GetCompositeFrameAsync());
        Check.Equal(1, transport.Requests.Count);
        Check.Equal(0, pressIds.Count);

        // Everything that was ever written is v2, and no v1 text was written to this Agent.
        foreach (var request in transport.Requests)
        {
            Check.True(request.Contains("\"a0.camera-agent.wpd-dual.v2\"", StringComparison.Ordinal), "A request names the v2 schema.");
            Check.False(request.Contains("wpd-dual.v1", StringComparison.Ordinal), "No request names the v1 schema.");
        }

        // The same for an Agent that speaks the v2 envelope and says it is another stage.
        foreach (var stage in new[] { 1, 3 })
        {
            var other = new ScriptedTransport(_ => Mutate("hello.response.json", root => root["payload"]!.AsObject()["stage"] = stage));
            var otherClient = new WpdCameraAgentClientV2(other, () => HelloRequestId);
            await Check.ThrowsAsync<HardwareProtocolViolationException>(() => otherClient.HelloAsync());
            Check.True(otherClient.IsVersionMismatch, $"Stage {stage} is a version mismatch.");
            await Check.ThrowsAsync<InvalidOperationException>(() => otherClient.PressAsync(WpdV2Press.StopLive));
            Check.Equal(1, other.Requests.Count);
        }

        // Another kind of broken hello is a broken agreement, not a version mismatch; the Agent is distrusted
        // and, as nothing was accepted, nothing but a hello is written.
        var broken = new ScriptedTransport(_ => Mutate("hello.response.json", root => root["payload"]!.AsObject()["stage"] = "two"));
        var brokenClient = new WpdCameraAgentClientV2(broken, () => HelloRequestId);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => brokenClient.HelloAsync());
        Check.True(brokenClient.IsDistrusted && !brokenClient.IsVersionMismatch, "A hello of the wrong form is distrust only.");
        await Check.ThrowsAsync<InvalidOperationException>(() => brokenClient.GetStateAsync());
        Check.Equal(1, broken.Requests.Count);

        // After an accepted v2 hello, a v1 envelope is a broken agreement and the stop stays possible.
        var late = false;
        var lateTransport = new ScriptedTransport(request =>
        {
            if (late)
            {
                return v1Answer.Replace(HelloRequestId, JsonNode.Parse(request)!["requestId"]!.GetValue<string>(), StringComparison.Ordinal);
            }

            return AnswerLikeAnAgent(request);
        });
        var lateClient = await AcceptedClientAsync(lateTransport);
        late = true;
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => lateClient.GetStateAsync());
        Check.True(lateClient.IsDistrusted, "The late answer distrusts the Agent.");
        Check.False(lateClient.IsVersionMismatch, "An Agent that spoke v2 first is not a version mismatch.");
        var before = lateTransport.Requests.Count;
        late = false;
        Check.True((await lateClient.PressAsync(WpdV2Press.StopLive)).Succeeded, "The stop is still sent.");
        Check.Equal(before + 1, lateTransport.Requests.Count);
    }

    // ---- no resending -----------------------------------------------------------------------------

    public static async Task NothingIsSentAgainAndNoPressIdIsMadeForARetryAsync()
    {
        // Each call that sends a press makes one press ID and writes one request. A refusal, a failure and a timeout
        // do not make the client send it again, with the same ID or with a new one.
        var refusingIds = new CountingPressIds();
        var refusing = new ScriptedTransport(request =>
            JsonNode.Parse(request)!["operation"]!.GetValue<string>() == "hello"
                ? AnswerLikeAnAgent(request)
                : Mutate("refuse-step-not-allowed.response.json", root => root["requestId"] = JsonNode.Parse(request)!["requestId"]!.GetValue<string>()));
        var refusingClient = await AcceptedClientAsync(refusing, requestIdFactory: NextRequestId(), pressIdFactory: refusingIds.Next);
        var first = await refusingClient.PressAsync(WpdV2Press.StartLive);
        Check.Equal("PressNotAllowed", first.Refusal!.ResultCode);
        Check.Equal(2, refusing.Requests.Count);
        Check.Equal(1, refusingIds.Count);
        var step = await refusingClient.StepPositionAsync("CAM-B", WpdV2StepDirection.Right, WpdV2StepSize.Coarse, 4);
        Check.Equal("PressNotAllowed", step.Refusal!.ResultCode);
        Check.Equal(3, refusing.Requests.Count);
        Check.Equal(2, refusingIds.Count);
        Check.False(refusingClient.IsDistrusted, "A refusal is an answer, not a broken agreement.");

        // A pipe failure for a press is thrown once.
        var failingIds = new CountingPressIds();
        var failing = new FailingTransport(() => new IOException("The pipe closed before a complete frame was received."));
        var failingClient = new WpdCameraAgentClientV2(failing, pressIdFactory: failingIds.Next);
        await Check.ThrowsAsync<IOException>(() => failingClient.HelloAsync());
        Check.Equal(1, failing.Count);
        Check.Equal(0, failingIds.Count);
        Check.False(failingClient.IsDistrusted, "A pipe failure is not a broken agreement.");

        var failAfterHello = false;
        var halfIds = new CountingPressIds();
        var half = new ScriptedTransport(request =>
            failAfterHello ? throw new IOException("The pipe closed early.") : AnswerLikeAnAgent(request));
        var halfClient = await AcceptedClientAsync(half, pressIdFactory: halfIds.Next);
        failAfterHello = true;
        await Check.ThrowsAsync<IOException>(() => halfClient.PressAsync(WpdV2Press.StartLive));
        Check.Equal(2, half.Requests.Count);
        Check.Equal(1, halfIds.Count);
        await Check.ThrowsAsync<IOException>(() => halfClient.StepPositionAsync("CAM-B", WpdV2StepDirection.Up, WpdV2StepSize.Fine, 0));
        Check.Equal(3, half.Requests.Count);
        Check.Equal(2, halfIds.Count);
        Check.False(halfClient.IsDistrusted, "A pipe failure is not a broken agreement.");

        // No answer in time: one request, a timeout, no second request.
        var hangingIds = new CountingPressIds();
        var hanging = new HangAfterHelloTransport();
        var hangingClient = await AcceptedClientAsync(
            hanging,
            pressIdFactory: hangingIds.Next,
            requestTimeout: TimeSpan.FromMilliseconds(100),
            pressTimeout: TimeSpan.FromMilliseconds(100));
        hanging.Hang = true;
        await Check.ThrowsAsync<TimeoutException>(() => hangingClient.PressAsync(WpdV2Press.StartLive));
        await Check.ThrowsAsync<TimeoutException>(() => hangingClient.StepPositionAsync("CAM-B", WpdV2StepDirection.Down, WpdV2StepSize.Fine, 1));
        Check.Equal(3, hanging.Count);
        Check.Equal(2, hangingIds.Count);
        await Task.Delay(300);
        Check.Equal(3, hanging.Count);
        Check.False(hangingClient.IsDistrusted, "A silent Agent is not a broken agreement.");

        // The caller's own cancellation stays a cancellation.
        using var cancelled = new CancellationTokenSource();
        var cancellable = new HangAfterHelloTransport();
        var cancellableClient = await AcceptedClientAsync(cancellable);
        cancellable.Hang = true;
        var pending = cancellableClient.GetStateAsync(cancelled.Token);
        cancelled.Cancel();
        await Check.ThrowsAsync<OperationCanceledException>(() => pending);

        // A press ID that was used is never used again, and nothing is sent for it.
        var repeating = new ScriptedTransport(AnswerLikeAnAgent);
        var repeatingClient = await AcceptedClientAsync(repeating, pressIdFactory: () => new string('7', 32));
        Check.True((await repeatingClient.PressAsync(WpdV2Press.StartLive)).Succeeded, "The first use is accepted.");
        var sent = repeating.Requests.Count;
        try
        {
            await repeatingClient.PressAsync(WpdV2Press.StopLive);
            throw new InvalidOperationException("A used press ID was used again.");
        }
        catch (HardwareProtocolViolationException exception)
        {
            Check.Equal("InvalidPressId", exception.ErrorCode);
        }

        Check.Equal(sent, repeating.Requests.Count);

        // The client has no loop and no wait of its own: it cannot send a call again by itself. This is a coarse
        // guard on the source; the behaviour is the part above.
        var root = FindRepositoryRoot();
        var source = File.ReadAllText(Path.Combine(root, "src", "m3", "Foundation", "Hardware", "WpdCameraAgentClientV2.cs"));
        foreach (var pattern in new[] { "while (", "for (", "foreach (", "Task.Delay", "goto " })
        {
            Check.False(source.Contains(pattern, StringComparison.Ordinal), $"The stage 2 client has no '{pattern}'.");
        }
    }

    private static Func<string> NextRequestId()
    {
        var counter = 0;
        return () => $"wd-{Interlocked.Increment(ref counter) + 5000:D4}";
    }

    private sealed class HangAfterHelloTransport : IHardwareCameraAgentTransport
    {
        private int _count;

        public bool Hang { get; set; }

        public int Count => Volatile.Read(ref _count);

        public async Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default)
        {
            Interlocked.Increment(ref _count);
            if (!Hang)
            {
                return AnswerLikeAnAgent(requestJson);
            }

            await Task.Delay(Timeout.Infinite, cancellationToken).ConfigureAwait(false);
            return string.Empty;
        }
    }

    public static async Task ADistrustedAgentGetsOnlyHelloStateAndStopAsync()
    {
        var broken = false;
        var transport = new ScriptedTransport(request =>
        {
            if (broken && JsonNode.Parse(request)!["operation"]!.GetValue<string>() == "state")
            {
                return "{\"not\":\"an envelope\"}";
            }

            return AnswerLikeAnAgent(request);
        });
        var client = await AcceptedClientAsync(transport);
        Check.True((await client.GetStateAsync()).Succeeded, "A good state is read.");
        broken = true;
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => client.GetStateAsync());
        Check.True(client.IsDistrusted, "A malformed answer distrusts the Agent.");
        Check.False(client.IsVersionMismatch, "A malformed answer after an accepted hello is not a version mismatch.");

        var before = transport.Requests.Count;
        await Check.ThrowsAsync<InvalidOperationException>(() => client.PressAsync(WpdV2Press.StartLive));
        await Check.ThrowsAsync<InvalidOperationException>(() => client.StepPositionAsync("CAM-B", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0));
        await Check.ThrowsAsync<InvalidOperationException>(() => client.GetFrameAsync("CAM-A"));
        await Check.ThrowsAsync<InvalidOperationException>(() => client.GetCompositeFrameAsync());
        Check.Equal(before, transport.Requests.Count);

        // Only a hello, a state and a stop may still be sent.
        broken = false;
        Check.True((await client.PressAsync(WpdV2Press.StopLive)).Succeeded, "A stop is sent.");
        Check.True((await client.GetStateAsync()).Succeeded, "A state is read.");
        Check.True((await client.HelloAsync()).Succeeded, "A hello is asked.");
        Check.Equal(before + 3, transport.Requests.Count);

        // A StepPosition cannot be sent through the press call.
        await Check.ThrowsAsync<ArgumentException>(() => client.PressAsync(WpdV2Press.StepPosition));
    }

    // ---- the Agent's life -------------------------------------------------------------------------

    public static async Task HandshakeTellsAMismatchFromOtherEndingsAsync()
    {
        var delays = new List<TimeSpan>();
        Task Delay(TimeSpan span, CancellationToken token)
        {
            delays.Add(span);
            return Task.CompletedTask;
        }

        // The pipe is not there for two tries, then the Agent answers.
        var tries = 0;
        var late = new ScriptedTransport(request =>
            ++tries <= 2 ? throw new IOException("The pipe is not there yet.") : AnswerLikeAnAgent(request));
        var lateClient = new WpdCameraAgentClientV2(late);
        var ready = await WpdCameraAgentLifetimeV2.HandshakeAsync(lateClient, () => false, 5, TimeSpan.FromMilliseconds(250), Delay);
        Check.Equal(WpdAgentHandshakeResultV2.Ready, ready);
        Check.Equal(3, late.Requests.Count);
        Check.Equal(2, delays.Count);

        // No answer in all the tries.
        delays.Clear();
        var silent = new FailingTransport(() => new IOException("The pipe is not there yet."));
        var silentClient = new WpdCameraAgentClientV2(silent);
        Check.Equal(WpdAgentHandshakeResultV2.NoAnswer, await WpdCameraAgentLifetimeV2.HandshakeAsync(silentClient, () => false, 3, TimeSpan.Zero, Delay));
        Check.Equal(3, silent.Count);
        Check.Equal(2, delays.Count);

        // The process ended.
        var ended = new FailingTransport(() => new IOException("The pipe is not there yet."));
        var endedClient = new WpdCameraAgentClientV2(ended);
        Check.Equal(WpdAgentHandshakeResultV2.ExitedDuringStart, await WpdCameraAgentLifetimeV2.HandshakeAsync(endedClient, () => true, 3, TimeSpan.Zero, Delay));
        Check.Equal(0, ended.Count);

        // A server that is not the process that was started.
        var stranger = new FailingTransport(() => new HardwareCameraAgentServerIdentityException("pipe", 100, 200, null));
        var strangerClient = new WpdCameraAgentClientV2(stranger);
        Check.Equal(WpdAgentHandshakeResultV2.PeerNotVerified, await WpdCameraAgentLifetimeV2.HandshakeAsync(strangerClient, () => false, 5, TimeSpan.Zero, Delay));
        Check.Equal(1, stranger.Count);

        // An Agent of stage 1: the client stops after the one hello.
        var v1 = new ScriptedTransport(_ => Read("v1-codec-refuses-v2-hello.response.json"));
        var v1Client = new WpdCameraAgentClientV2(v1, () => HelloRequestId);
        Check.Equal(WpdAgentHandshakeResultV2.VersionMismatch, await WpdCameraAgentLifetimeV2.HandshakeAsync(v1Client, () => false, 5, TimeSpan.Zero, Delay));
        Check.Equal(1, v1.Requests.Count);

        // An Agent that says it is another stage.
        var stageOne = new ScriptedTransport(_ => Mutate("hello.response.json", root => root["payload"]!.AsObject()["stage"] = 1));
        var stageOneClient = new WpdCameraAgentClientV2(stageOne, () => HelloRequestId);
        Check.Equal(WpdAgentHandshakeResultV2.VersionMismatch, await WpdCameraAgentLifetimeV2.HandshakeAsync(stageOneClient, () => false, 5, TimeSpan.Zero, Delay));
        Check.Equal(1, stageOne.Requests.Count);

        // A refusal of the hello.
        var refusing = new ScriptedTransport(_ => Mutate("refuse-v1-schema-hello.response.json", root => root["requestId"] = HelloRequestId));
        var refusingClient = new WpdCameraAgentClientV2(refusing, () => HelloRequestId);
        Check.Equal(WpdAgentHandshakeResultV2.HelloRefused, await WpdCameraAgentLifetimeV2.HandshakeAsync(refusingClient, () => false, 5, TimeSpan.Zero, Delay));

        // An answer that breaks the agreement in another way.
        var garbage = new ScriptedTransport(_ => "{}");
        var garbageClient = new WpdCameraAgentClientV2(garbage, () => HelloRequestId);
        Check.Equal(WpdAgentHandshakeResultV2.AgreementBroken, await WpdCameraAgentLifetimeV2.HandshakeAsync(garbageClient, () => false, 5, TimeSpan.Zero, Delay));
        Check.Equal(1, garbage.Requests.Count);
    }

    // An Agent of stage 2 whose state follows a script.
    private sealed class StopScript(
        Func<int, string> stateSample,
        bool answerStops = true,
        bool refuseStops = false,
        Action<JsonObject>? editState = null)
    {
        public int Stops { get; private set; }

        public int States { get; private set; }

        public string Answer(string requestJson)
        {
            var request = JsonNode.Parse(requestJson)!.AsObject();
            switch (request["operation"]!.GetValue<string>())
            {
                case "state":
                {
                    var sample = stateSample(States++);
                    var requestId = request["requestId"]!.GetValue<string>();
                    return Mutate(sample, root =>
                    {
                        root["requestId"] = requestId;
                        editState?.Invoke(root);
                    });
                }

                case "press":
                    Stops++;
                    if (!answerStops)
                    {
                        throw new IOException("The pipe closed early.");
                    }

                    if (refuseStops)
                    {
                        var refusedId = request["requestId"]!.GetValue<string>();
                        return Mutate("refuse-step-not-allowed.response.json", root => root["requestId"] = refusedId);
                    }

                    return AnswerLikeAnAgent(requestJson);
                default:
                    return AnswerLikeAnAgent(requestJson);
            }
        }
    }

    public static async Task StopWaitsForTheLiveViewToEndAndNeverSendsAnUnansweredStopAgainAsync()
    {
        static Task NoDelay(TimeSpan span, CancellationToken token) => Task.CompletedTask;

        // The first state still shows live and allows a stop: a second stop with a new ID. The next state is over.
        var script = new StopScript(count => count == 0 ? "state-live.response.json" : "state-idle.response.json");
        var transport = new ScriptedTransport(script.Answer);
        var client = await AcceptedClientAsync(transport);
        var finished = await WpdCameraAgentLifetimeV2.StopAndWaitAsync(client, () => false, 10, TimeSpan.Zero, 3, NoDelay);
        Check.True(finished, "The stop ends when no camera is running.");
        Check.Equal(2, script.Stops);
        var ids = transport.Requests
            .Select(request => JsonNode.Parse(request)!.AsObject())
            .Where(node => node["operation"]!.GetValue<string>() == "press")
            .Select(node => node["payload"]!["pressId"]!.GetValue<string>())
            .ToList();
        Check.Equal(2, ids.Distinct(StringComparer.Ordinal).Count());

        // A stop that got no answer is never sent again: the state is read, and that is all.
        var silentScript = new StopScript(_ => "state-live.response.json", answerStops: false);
        var silent = new ScriptedTransport(silentScript.Answer);
        var silentClient = await AcceptedClientAsync(silent);
        Check.False(await WpdCameraAgentLifetimeV2.StopAndWaitAsync(silentClient, () => false, 6, TimeSpan.Zero, 3, NoDelay), "The live view was not seen to end.");
        Check.Equal(1, silentScript.Stops);
        Check.Equal(5, silentScript.States);

        // At most the given number of stops.
        var stubbornScript = new StopScript(_ => "state-live.response.json");
        var stubborn = new ScriptedTransport(stubbornScript.Answer);
        var stubbornClient = await AcceptedClientAsync(stubborn);
        Check.False(await WpdCameraAgentLifetimeV2.StopAndWaitAsync(stubbornClient, () => false, 8, TimeSpan.Zero, 3, NoDelay), "The live view never ended.");
        Check.Equal(3, stubbornScript.Stops);

        // The process ends in the middle: that is an end.
        var exitScript = new StopScript(_ => "state-live.response.json");
        var exitTransport = new ScriptedTransport(exitScript.Answer);
        var exitClient = await AcceptedClientAsync(exitTransport);
        var calls = 0;
        Check.True(await WpdCameraAgentLifetimeV2.StopAndWaitAsync(exitClient, () => ++calls > 3, 10, TimeSpan.Zero, 3, NoDelay), "An ended process is an end.");

        // A client that was never accepted, or met another version, has sent no press: nothing is written.
        var never = new ScriptedTransport(AnswerLikeAnAgent);
        var neverClient = new WpdCameraAgentClientV2(never);
        Check.False(await WpdCameraAgentLifetimeV2.StopAndWaitAsync(neverClient, () => false, 5, TimeSpan.Zero, 3, NoDelay), "Nothing was started.");
        Check.True(await WpdCameraAgentLifetimeV2.StopAndWaitAsync(neverClient, () => true, 5, TimeSpan.Zero, 3, NoDelay), "An ended process is an end.");
        Check.Equal(0, never.Requests.Count);

        var v1 = new ScriptedTransport(_ => Read("v1-codec-refuses-v2-hello.response.json"));
        var v1Client = new WpdCameraAgentClientV2(v1, () => HelloRequestId);
        await Check.ThrowsAsync<HardwareProtocolViolationException>(() => v1Client.HelloAsync());
        Check.False(await WpdCameraAgentLifetimeV2.StopAndWaitAsync(v1Client, () => false, 5, TimeSpan.Zero, 3, NoDelay), "Nothing was started.");
        Check.Equal(1, v1.Requests.Count);
    }


    public static async Task AStopIsSentAgainOnlyAfterAnAcceptedStopAndAtMostThreeTimesAsync()
    {
        static Task NoDelay(TimeSpan span, CancellationToken token) => Task.CompletedTask;
        Check.Equal(3, WpdCameraAgentLifetimeV2.MaximumStopPressesPerShutdown);

        // (a) The first stop is refused, and the state still shows the live view and allows a stop: the refusal is the
        // answer of the Agent, so nothing more is sent. The state is read and waited on.
        var refusedScript = new StopScript(_ => "state-live.response.json", refuseStops: true);
        var refusedClient = await AcceptedClientAsync(new ScriptedTransport(refusedScript.Answer));
        Check.False(
            await WpdCameraAgentLifetimeV2.StopAndWaitAsync(refusedClient, () => false, 6, TimeSpan.Zero, 3, NoDelay),
            "A refused stop does not end the live view.");
        Check.Equal(1, refusedScript.Stops);
        Check.Equal(5, refusedScript.States);

        // (b) The stop is accepted, and the next state does not allow a stop: nothing more is sent.
        var notAllowedScript = new StopScript(
            _ => "state-live.response.json",
            editState: root =>
            {
                var stop = root["payload"]!["presses"]!.AsArray()[1]!.AsObject();
                stop["allowed"] = false;
                stop["reason"] = "ライブを止めています";
            });
        var notAllowedClient = await AcceptedClientAsync(new ScriptedTransport(notAllowedScript.Answer));
        Check.False(
            await WpdCameraAgentLifetimeV2.StopAndWaitAsync(notAllowedClient, () => false, 6, TimeSpan.Zero, 3, NoDelay),
            "The live view was not seen to end.");
        Check.Equal(1, notAllowedScript.Stops);

        // (c) Accepted stops, a live view that goes on and a stop that is allowed: exactly the limit.
        var goingOnScript = new StopScript(_ => "state-live.response.json");
        var goingOnClient = await AcceptedClientAsync(new ScriptedTransport(goingOnScript.Answer));
        Check.False(
            await WpdCameraAgentLifetimeV2.StopAndWaitAsync(goingOnClient, () => false, 12, TimeSpan.Zero, 3, NoDelay),
            "The live view never ended.");
        Check.Equal(WpdCameraAgentLifetimeV2.MaximumStopPressesPerShutdown, goingOnScript.Stops);

        // (d) A number of stops outside 1 to the limit is refused before anything is sent.
        var untouched = new ScriptedTransport(AnswerLikeAnAgent);
        var untouchedClient = await AcceptedClientAsync(untouched);
        var sentBefore = untouched.Requests.Count;
        await Check.ThrowsAsync<ArgumentOutOfRangeException>(
            () => WpdCameraAgentLifetimeV2.StopAndWaitAsync(untouchedClient, () => false, 5, TimeSpan.Zero, 4, NoDelay));
        await Check.ThrowsAsync<ArgumentOutOfRangeException>(
            () => WpdCameraAgentLifetimeV2.StopAndWaitAsync(untouchedClient, () => false, 5, TimeSpan.Zero, 0, NoDelay));
        Check.Equal(sentBefore, untouched.Requests.Count);
    }

    public static Task V1AndV2ClientsHoldTheSameTimeoutsAsync()
    {
        // The two clients talk to the same pipe server and the same camera bodies. Both values are still not measured;
        // until they are, a change to one without the other is a mistake that this test shows.
        Check.Equal(WpdCameraAgentClient.DefaultRequestTimeout, WpdCameraAgentClientV2.DefaultRequestTimeout);
        Check.Equal(WpdCameraAgentClient.DefaultPressTimeout, WpdCameraAgentClientV2.DefaultPressTimeout);
        return Task.CompletedTask;
    }

    public static async Task AStepThatIsNotSentDoesNotUseAPressIdAsync()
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
                throw new InvalidOperationException($"A step that must be refused with {code} was sent.");
            }
            catch (HardwareProtocolViolationException exception)
            {
                Check.Equal(code, exception.ErrorCode);
            }

            Check.Equal(0, ids.Count);
            Check.Equal(sent, transport.Requests.Count);
        }

        await Refused("UnknownCameraAlias", () => client.StepPositionAsync("CAM-Z", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0));
        await Refused("UnknownCameraAlias", () => client.StepPositionAsync("cam-b", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0));
        await Refused("CameraNotMovable", () => client.StepPositionAsync("CAM-A", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0));
        await Refused("UnknownDirection", () => client.StepPositionAsync("CAM-B", (WpdV2StepDirection)99, WpdV2StepSize.Fine, 0));
        await Refused("UnknownStepSize", () => client.StepPositionAsync("CAM-B", WpdV2StepDirection.Left, (WpdV2StepSize)99, 0));
        await Refused("InvalidFieldType", () => client.StepPositionAsync("CAM-B", WpdV2StepDirection.Left, WpdV2StepSize.Fine, -1));

        // A good step makes exactly one ID and writes exactly one request.
        Check.True((await client.StepPositionAsync("CAM-B", WpdV2StepDirection.Left, WpdV2StepSize.Fine, 0)).Succeeded, "A good step is sent.");
        Check.Equal(1, ids.Count);
        Check.Equal(sent + 1, transport.Requests.Count);
    }

    // ---- a real pipe ------------------------------------------------------------------------------

    public static async Task ClientTalksOverARealNamedPipeAndAnAnswerLongerThanTheLimitIsCutOffAsync()
    {
        var pipeName = $"a0-camera-stitcher-wpd-dual-v2-{Guid.NewGuid():N}";
        var serverTask = ServeAsync(pipeName);

        // The server runs in this process, so the process id the identity check compares is our own.
        var transport = new NamedPipeHardwareCameraAgentTransport(
            pipeName,
            Environment.ProcessId,
            connectTimeout: TestWaits.Ceiling,
            responseTimeout: TestWaits.Ceiling);
        var client = new WpdCameraAgentClientV2(transport, requestTimeout: TestWaits.Ceiling, pressTimeout: TestWaits.Ceiling);

        Check.True((await client.HelloAsync()).Succeeded, "hello over the pipe.");
        var composite = await client.GetCompositeFrameAsync();
        Check.True(composite.Succeeded && composite.Value!.Jpeg.Length > 4, "A composite frame over the pipe.");

        // The announced length is one byte over the limit of the pipe: the read ends at the header, with an IO
        // error, before a buffer of that size is made. It is not a broken agreement.
        await Check.ThrowsAsync<IOException>(() => client.GetStateAsync());
        Check.False(client.IsDistrusted, "A cut-off answer is a pipe failure, not a broken agreement.");

        var seen = await serverTask;
        Check.SequenceEqual(new[] { "hello", "compositeFrame", "state" }, seen);
    }

    private static async Task<List<string>> ServeAsync(string pipeName)
    {
        var operations = new List<string>();
        using var timeoutSource = new CancellationTokenSource(TestWaits.Ceiling);
        for (var index = 0; index < 3; index++)
        {
            await using var pipe = new NamedPipeServerStream(
                pipeName,
                PipeDirection.InOut,
                maxNumberOfServerInstances: 1,
                PipeTransmissionMode.Byte,
                PipeOptions.Asynchronous);
            await pipe.WaitForConnectionAsync(timeoutSource.Token);

            var header = new byte[sizeof(int)];
            await pipe.ReadExactlyAsync(header, timeoutSource.Token);
            var request = new byte[BinaryPrimitives.ReadInt32LittleEndian(header)];
            await pipe.ReadExactlyAsync(request, timeoutSource.Token);
            var requestJson = Encoding.UTF8.GetString(request);
            operations.Add(JsonNode.Parse(requestJson)!["operation"]!.GetValue<string>());

            if (index == 2)
            {
                BinaryPrimitives.WriteInt32LittleEndian(header, 1024 * 1024 + 1);
                await pipe.WriteAsync(header, timeoutSource.Token);
                await pipe.FlushAsync(timeoutSource.Token);
                try
                {
                    // The client closes the pipe when it cuts the answer off; no acknowledgment comes.
                    var rest = new byte[1];
                    _ = await pipe.ReadAsync(rest, timeoutSource.Token);
                }
                catch (IOException)
                {
                }

                continue;
            }

            var response = Encoding.UTF8.GetBytes(AnswerLikeAnAgent(requestJson));
            BinaryPrimitives.WriteInt32LittleEndian(header, response.Length);
            await pipe.WriteAsync(header, timeoutSource.Token);
            await pipe.WriteAsync(response, timeoutSource.Token);
            await pipe.FlushAsync(timeoutSource.Token);

            var acknowledgment = new byte[1];
            await pipe.ReadExactlyAsync(acknowledgment, timeoutSource.Token);
            Check.Equal((byte)0x06, acknowledgment[0]);
        }

        return operations;
    }

    private static string FindRepositoryRoot()
    {
        var directory = new DirectoryInfo(AppContext.BaseDirectory);
        while (directory is not null)
        {
            if (File.Exists(Path.Combine(directory.FullName, "AGENTS.md")) &&
                Directory.Exists(Path.Combine(directory.FullName, "src", "m3", "Foundation")))
            {
                return directory.FullName;
            }

            directory = directory.Parent;
        }

        throw new InvalidOperationException("The repository root was not found above the test binary.");
    }
}
