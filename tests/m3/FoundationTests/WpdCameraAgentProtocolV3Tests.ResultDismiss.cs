using System.Text.Json;
using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The tests of the put-away of the result screen of <c>a0.camera-agent.wpd-dual.v3</c> (#449): the optional press <c>DismissResult</c>.
/// The answers are built in code; the last test reads the samples whose names begin with <c>dismiss-result</c>, when the folder has them,
/// as the C++ codec's tests do.
/// </summary>
static partial class WpdCameraAgentProtocolV3Tests
{
    private const string ResultDismissRequestId = "wd-8601";
    private const string ResultDismissRunId = "run-111-1";
    private static readonly string ResultDismissPressId = string.Concat(Enumerable.Repeat("b4", 16));

    private static WpdV3DismissResultPress ResultDismissPress(string runId = ResultDismissRunId) => new() { RunId = runId };

    private static WpdV3PressResult ResultDismissSent(string? runId = null) => new()
    {
        Press = WpdV3Press.DismissResult,
        PressId = ResultDismissPressId,
        DismissResult = ResultDismissPress(runId ?? ResultDismissRunId),
    };

    private static string ResultDismissAccepted(JsonObject payload) =>
        Mutate("press-start.response.json", root =>
        {
            root["requestId"] = ResultDismissRequestId;
            root["payload"] = payload;
        });

    private static JsonObject ResultDismissEcho(string runId = ResultDismissRunId) => new()
    {
        ["press"] = "DismissResult",
        ["pressId"] = ResultDismissPressId,
        ["runId"] = runId,
    };

    internal static string ResultDismissRefused(string resultCode, string requestId = ResultDismissRequestId) =>
        Mutate("press-start.response.json", root =>
        {
            root["requestId"] = requestId;
            root["success"] = false;
            root["resultCode"] = resultCode;
            root["payload"] = new JsonObject { ["detail"] = WpdCameraAgentProtocolV3.RefusalDetails[resultCode] };
        });

    private static WpdV3Reply<WpdV3PressResult> ReadResultDismissAnswer(string json, WpdV3PressResult? sent = null) =>
        WpdCameraAgentProtocolV3Codec.DeserializePressResponse(json, ResultDismissRequestId, sent ?? ResultDismissSent(), Hello());

    // ---- the names and the tables ---------------------------------------------------------------------

    public static Task ResultDismissNamesAndTablesAreTheNamesOfTheAgreementAsync()
    {
        Check.Equal("DismissResult", WpdCameraAgentProtocolV3.PressNames.DismissResult);

        // The press is outside the fixed table of eleven presses, comes after the presses before it so that no number before it moves (the
        // presses of the placement of #463 come after it), and has no row among the codes of PressNotAllowed: the Agent never refuses it with
        // that code.
        Check.Equal(11, WpdCameraAgentProtocolV3.PressNames.Required.Count);
        Check.Equal(17, WpdCameraAgentProtocolV3.PressNotAllowedCodes.Count);
        Check.False(WpdCameraAgentProtocolV3.PressNames.Required.Contains("DismissResult"), "DismissResult is outside the fixed press table.");
        Check.False(WpdCameraAgentProtocolV3.PressCodes.ContainsKey("DismissResult"), "DismissResult has no codes of PressNotAllowed.");
        Check.Equal(WpdV3Press.AdjustResult + 1, WpdV3Press.DismissResult);
        Check.Equal(WpdV3Press.DismissResult + 1, WpdV3Press.SwapSides);
        Check.Equal(WpdV3Press.TurnBoth, Enum.GetValues<WpdV3Press>().Max());

        // Hello does not name the part.
        Check.False(Read("hello.response.json").Contains("DismissResult", StringComparison.Ordinal), "hello does not name the put-away.");
        return Task.CompletedTask;
    }

    // ---- the press ------------------------------------------------------------------------------------

    public static Task DismissResultPressRequestIsWrittenFieldForFieldAsync()
    {
        var request = WpdCameraAgentProtocolV3Codec.CreateDismissResultPressRequest(
            ResultDismissRequestId, ResultDismissPressId, ResultDismissPress());
        var written = JsonNode.Parse(request)!;
        Check.Equal("press", written["operation"]!.GetValue<string>());
        Check.SequenceEqual(
            new[] { "press", "pressId", "runId" },
            written["payload"]!.AsObject().Select(pair => pair.Key));
        Check.Equal("DismissResult", written["payload"]!["press"]!.GetValue<string>());
        Check.Equal(ResultDismissPressId, written["payload"]!["pressId"]!.GetValue<string>());
        Check.Equal(ResultDismissRunId, written["payload"]!["runId"]!.GetValue<string>());

        // What is refused is refused before anything is written, with the code that the Agent answers.
        foreach (var run in new[] { string.Empty, "latest", "run-1", "run-a-1", "run-111-1 ", "RUN-111-1" })
        {
            Check.ThrowsHardwareProtocol("InvalidFieldType", () =>
                WpdCameraAgentProtocolV3Codec.CreateDismissResultPressRequest(
                    ResultDismissRequestId, ResultDismissPressId, ResultDismissPress(run)));
            Check.ThrowsHardwareProtocol("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.ValidateDismissResultPress(ResultDismissPress(run)));
        }

        foreach (var pressId in new[] { string.Empty, new string('0', 32), "A" + new string('a', 31), new string('a', 31) })
        {
            Check.ThrowsHardwareProtocol("InvalidPressId", () =>
                WpdCameraAgentProtocolV3Codec.CreateDismissResultPressRequest(ResultDismissRequestId, pressId, ResultDismissPress()));
        }

        Check.Throws<ArgumentNullException>(() => WpdCameraAgentProtocolV3Codec.ValidateDismissResultPress(null!));
        return Task.CompletedTask;
    }

    public static Task DismissResultAnswersAreReadAgainstThePressThatWasSentAsync()
    {
        // The acceptance repeats the press and says nothing else.
        var accepted = ReadResultDismissAnswer(ResultDismissAccepted(ResultDismissEcho()));
        Check.True(accepted.Succeeded, "An acceptance that repeats the press is read as one.");
        Check.Equal(WpdV3Press.DismissResult, accepted.Value!.Press);
        Check.Equal(ResultDismissPress(), accepted.Value.DismissResult!);

        // An acceptance of another press, another press ID, another run, or one with a field added or missing, is a violation.
        var otherRun = ResultDismissEcho("run-222-2");
        var otherId = ResultDismissEcho();
        otherId["pressId"] = string.Concat(Enumerable.Repeat("c5", 16));
        var otherPress = ResultDismissEcho();
        otherPress["press"] = "AdjustResult";
        var extra = ResultDismissEcho();
        extra["live"] = "started";
        var missing = ResultDismissEcho();
        missing.Remove("runId");
        var wrongType = ResultDismissEcho();
        wrongType["runId"] = 5;
        foreach (var (name, payload) in new[]
        {
            ("another run", otherRun), ("another press ID", otherId), ("another press", otherPress),
            ("a field added", extra), ("a field missing", missing), ("a run that is not a string", wrongType),
        })
        {
            Check.True(
                Throws<HardwareProtocolViolationException>(() => ReadResultDismissAnswer(ResultDismissAccepted(payload))),
                $"{name}: an acceptance that is not of this press is a violation.");
        }

        // The refusals that the press has are read as answers, without a code of PressNotAllowed.
        foreach (var code in new[]
        {
            "UnknownPress", "InvalidPressId", "PressAlreadySeen", "PressIdTableFull", "UnexpectedField", "InvalidFieldType",
            "UnsupportedOperation", "AgentFailure", "MalformedEnvelope", "RequestTooLarge", "WpdDualProtocolRequired", "InvalidRequestId",
        })
        {
            var refused = ReadResultDismissAnswer(ResultDismissRefused(code));
            Check.True(!refused.Succeeded && refused.Refusal!.ResultCode == code && refused.Refusal.Code is null && refused.Refusal.Text is null,
                $"{code}: the refusal is read as it is.");
        }

        // The press is never refused with PressNotAllowed, and it names no camera: either answer breaks the agreement.
        foreach (var code in new[] { "PressNotAllowed", "UnknownCameraAlias", "UnknownDirection", "UnknownStepSize" })
        {
            Check.True(
                Throws<HardwareProtocolViolationException>(() => ReadResultDismissAnswer(ResultDismissRefused(code))),
                $"{code}: a refusal that the press does not have is a violation.");
        }

        // What was sent is checked before the answer is read: a press with no run, or with other fields, is a fault of the caller.
        foreach (var sent in new[]
        {
            ResultDismissSent() with { DismissResult = null },
            ResultDismissSent() with { SeenSerial = 0 },
            ResultDismissSent() with { CameraAlias = "CAM-A" },
            ResultDismissSent("latest"),
            ResultDismissSent() with { PressId = "short" },
        })
        {
            Check.True(
                Throws<ArgumentException>(() => ReadResultDismissAnswer(ResultDismissAccepted(ResultDismissEcho()), sent)),
                "A press that was sent in another form is not one that an answer can be read against.");
        }

        return Task.CompletedTask;
    }

    private static bool Throws<TException>(Action action) where TException : Exception
    {
        try
        {
            action();
        }
        catch (TException)
        {
            return true;
        }

        return false;
    }

    // ---- the sources ----------------------------------------------------------------------------------

    public static Task TheResultDismissSourcesHoldNoSentenceAsync()
    {
        var hello = Hello();
        foreach (var fileName in new[] { "WpdCameraAgentResultDismissV3.cs", "WpdCameraAgentProtocolV3ResultDismiss.cs" })
        {
            AssertSourceHoldsNoSentence(fileName, hello);
        }

        return Task.CompletedTask;
    }

    // ---- the samples ----------------------------------------------------------------------------------

    // The samples of the put-away (the files whose names begin with dismiss-result, listed by the Agent's side): a request that the client
    // writes is written byte for byte, a request that it does not write is read from the other end as a refusal of the form of the request,
    // and the acceptance of the writable ones repeats the press. The state sample with the row that says Live View is held is read by the
    // state reader, and the row is the last one of the result.
    public static Task ResultDismissSamplesAreReadAndWrittenAsync()
    {
        var requests = Directory.EnumerateFiles(FixtureDirectory, "dismiss-result*.request.json")
            .Select(path => Path.GetFileName(path)!).OrderBy(name => name, StringComparer.Ordinal).ToArray();
        Check.True(requests.Length > 0, "The folder has samples of the put-away.");
        var hello = Hello();
        var accepted = 0;
        foreach (var requestFile in requests)
        {
            var responseFile = requestFile.Replace(".request.json", ".response.json", StringComparison.Ordinal);
            Check.True(File.Exists(Path.Combine(FixtureDirectory, responseFile)), $"{requestFile}: the answer is in the folder.");
            var requestId = RequestIdOf(requestFile);
            Check.Equal(requestId, Node(responseFile)["requestId"]!.GetValue<string>());
            var payload = Node(requestFile)["payload"]!.AsObject();
            var pressId = payload["pressId"]!.GetValue<string>();
            Check.Equal(WpdCameraAgentProtocolV3.PressNames.DismissResult, payload["press"]!.GetValue<string>());

            var run = payload["runId"]?.GetValue<string>();
            var press = run is not null && payload.Count == 3 ? ResultDismissPress(run) : null;
            var canWrite = press is not null && WpdCameraAgentProtocolV3Codec.IsValidPressId(pressId) && Writes(requestId, pressId, press);
            if (canWrite)
            {
                Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateDismissResultPressRequest(requestId, pressId, press!));
            }

            var answer = Read(responseFile);
            var sent = new WpdV3PressResult
            {
                Press = WpdV3Press.DismissResult,
                PressId = canWrite ? pressId : new string('d', 32),
                DismissResult = canWrite ? press : ResultDismissPress(),
            };
            var reply = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(answer, requestId, sent, hello);
            if (reply.Succeeded)
            {
                accepted++;
                Check.True(canWrite, $"{requestFile}: an accepted press is one the client writes.");
                Check.Equal(press!, reply.Value!.DismissResult!);
            }
            else
            {
                Check.True(reply.Refusal!.Code is null, $"{requestFile}: only PressNotAllowed has a code, and this press has none.");
            }
        }

        Check.True(accepted >= 1, "A sample is accepted.");

        var held = "state-capture-composite-live-held.response.json";
        if (File.Exists(Path.Combine(FixtureDirectory, held)))
        {
            var state = WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(Read(held), RequestIdOf("state.request.json"), Registered).Value!;
            Check.True(state.Capture.Result is not null, "The sample has a result.");
            Check.Equal("liveHeld", state.Capture.Result!.Rows[^1].Kind);
        }

        return Task.CompletedTask;

        static bool Writes(string requestId, string pressId, WpdV3DismissResultPress press)
        {
            try
            {
                WpdCameraAgentProtocolV3Codec.CreateDismissResultPressRequest(requestId, pressId, press);
                return true;
            }
            catch (HardwareProtocolViolationException)
            {
                return false;
            }
        }
    }

    // The samples of the rows that say where the Live View stands (#453, the section liveRows of the index): each one is a state that the
    // state reader accepts, and its row is where the index says. liveStarting and drawingSwap are rows of capture.rows (drawingSwap as the
    // last one), liveStopped is the last row of the result. The section adds no case, so the counts of v3 stay.
    public static Task LiveRowSamplesAreReadAsync()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var section = document.RootElement.GetProperty("liveRows");
        Check.SequenceEqual(new[] { "liveStarting", "liveIdle", "drawingSwap", "liveStopped", "cameraMissing" },
            section.GetProperty("rowKinds").EnumerateArray().Select(item => item.GetString()!));
        Check.Equal(WpdCameraAgentProtocolV3.MaximumTextBytes, section.GetProperty("limits").GetProperty("maxTextBytes").GetInt32());

        var idleSample = section.GetProperty("liveIdleSampleInCases").GetString()!;
        Check.True(LoadCases().Any(item => item.Id == idleSample), "The liveIdle sample named by the section is one of the cases.");

        var seen = new List<string>();
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            var id = item.GetProperty("id").GetString()!;
            var kind = item.GetProperty("rowKind").GetString()!;
            var response = item.GetProperty("response").GetString()!;
            Check.Equal("state", item.GetProperty("operation").GetString()!);
            Check.Equal("accept", item.GetProperty("kind").GetString()!);
            Check.Equal(RequestIdOf(item.GetProperty("request").GetString()!), Node(response)["requestId"]!.GetValue<string>());
            Check.False(LoadCases().Any(other => other.Response == response), $"{id}: the sample is not one of the cases.");

            var reply = WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(Read(response), RequestIdOf("state.request.json"), Registered);
            Check.True(reply.Succeeded, $"{id}: the state reader accepts the sample.");
            var state = reply.Value!;
            switch (kind)
            {
                case "liveStarting":
                    Check.True(state.Cameras.Any(camera => camera.State == WpdCameraState.Starting), $"{id}: a camera is starting.");
                    Check.Equal(WpdV3CaptureStatus.None, state.Capture.Status);
                    Check.Equal(1, state.Capture.Rows.Count(row => row.Kind == kind));
                    break;
                case "drawingSwap":
                    Check.True(state.Capture.Rows.Count > 0, $"{id}: the sample has capture rows.");
                    Check.Equal(kind, state.Capture.Rows[^1].Kind);
                    Check.Equal(1, state.Capture.Rows.Count(row => row.Kind == kind));
                    Check.False(state.Capture.Result?.Rows.Any(row => row.Kind == "liveHeld") == true, $"{id}: the result was put away.");
                    break;
                case "liveStopped":
                    Check.True(state.Capture.Result is not null, $"{id}: the sample has a result.");
                    Check.Equal(kind, state.Capture.Result!.Rows[^1].Kind);
                    Check.Equal(1, state.Capture.Result.Rows.Count(row => row.Kind == kind));
                    Check.False(state.Capture.Result.Rows.Any(row => row.Kind == "liveHeld"), $"{id}: liveStopped and liveHeld do not stand together.");
                    Check.False(state.Capture.Rows.Any(row => row.Kind == kind), $"{id}: liveStopped is not a row of capture.rows.");
                    break;
                case "cameraMissing":
                    // The Live View runs with one body of the two (#460): the row is the only capture row, and no capture is shown.
                    Check.Equal(WpdV3CaptureStatus.None, state.Capture.Status);
                    Check.True(state.Capture.Result is null, $"{id}: no result is shown.");
                    Check.Equal(1, state.Capture.Rows.Count);
                    Check.Equal(kind, state.Capture.Rows[0].Kind);
                    Check.Equal(1, state.Cameras.Count(camera => camera.State == WpdCameraState.Live));
                    break;
                default:
                    throw new InvalidOperationException($"{id}: no sample of the row kind {kind} is expected in the section.");
            }

            seen.Add(kind);
        }

        Check.SequenceEqual(new[] { "liveStarting", "drawingSwap", "liveStopped", "cameraMissing", "cameraMissing" }, seen);
        return Task.CompletedTask;
    }
}
