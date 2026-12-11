using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The tests of the optional operation <c>readSendsEnded</c> of <c>a0.camera-agent.wpd-dual.v3</c> (#451): whether the Agent will send
/// nothing more to any camera. The answers of the first tests are built in code; the one test of the samples reads the files whose names
/// begin with <c>sends-ended</c> in the sample folder, which the C++ codec's tests read too.
/// </summary>
static partial class WpdCameraAgentProtocolV3Tests
{
    private const string SendsEndedRequestId = "wd-8701";

    private static JsonObject SendsEndedPayload(bool ended) => new() { ["ended"] = ended };

    internal static string SendsEndedAnswer(JsonObject payload, string requestId = SendsEndedRequestId) =>
        Mutate("hello.response.json", root =>
        {
            root["requestId"] = requestId;
            root["resultCode"] = "SendsEnded";
            root["payload"] = payload.DeepClone();
        });

    internal static string SendsEndedRefused(string resultCode, string requestId = SendsEndedRequestId) =>
        Mutate("hello.response.json", root =>
        {
            root["requestId"] = requestId;
            root["success"] = false;
            root["resultCode"] = resultCode;
            root["payload"] = new JsonObject { ["detail"] = WpdCameraAgentProtocolV3.RefusalDetails[resultCode] };
        });

    private static WpdV3Reply<WpdV3SendsEnded> ReadSendsEndedAnswer(string json) =>
        WpdCameraAgentProtocolV3Codec.DeserializeSendsEndedResponse(json, SendsEndedRequestId);

    public static Task SendsEndedNamesAreTheNamesOfTheAgreementAsync()
    {
        Check.Equal("readSendsEnded", WpdCameraAgentProtocolV3.Operations.SendsEnded);
        Check.Equal("SendsEnded", WpdCameraAgentProtocolV3.ResultCodes.SendsEnded);

        // The answer has one field and no sentence; hello does not name the operation.
        Check.SequenceEqual(new[] { "Ended" }, typeof(WpdV3SendsEnded).GetProperties().Select(property => property.Name));
        Check.False(Read("hello.response.json").Contains("SendsEnded", StringComparison.OrdinalIgnoreCase), "hello does not name the read of whether the Agent sends nothing more.");
        return Task.CompletedTask;
    }

    public static Task SendsEndedRequestHasAnEmptyPayloadAsync()
    {
        var request = WpdCameraAgentProtocolV3Codec.CreateSendsEndedRequest(SendsEndedRequestId);
        var root = JsonNode.Parse(request)!.AsObject();
        Check.Equal("readSendsEnded", root["operation"]!.GetValue<string>());
        Check.Equal(0, root["payload"]!.AsObject().Count);
        Check.Equal(SendsEndedRequestId, root["requestId"]!.GetValue<string>());
        return Task.CompletedTask;
    }

    public static Task SendsEndedAnswerIsReadAsTheAgentSaidItAsync()
    {
        foreach (var ended in new[] { true, false })
        {
            var reply = ReadSendsEndedAnswer(SendsEndedAnswer(SendsEndedPayload(ended)));
            Check.True(reply.Succeeded, "An answer that is right is read as an acceptance.");
            Check.Equal(ended, reply.Value!.Ended);
        }

        // An Agent without the operation refuses it as unknown, and the other refusals the operation has are refusals as well: not violations.
        var unsupported = ReadSendsEndedAnswer(SendsEndedRefused("UnsupportedOperation"));
        Check.True(!unsupported.Succeeded && unsupported.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the operation refuses it as unknown.");
        Check.True(unsupported.Refusal!.Code is null && unsupported.Refusal.Text is null, "The refusal of a read carries no code or sentence.");
        foreach (var code in new[] { "UnexpectedField", "InvalidFieldType", "AgentFailure" })
        {
            var refused = ReadSendsEndedAnswer(SendsEndedRefused(code));
            Check.True(!refused.Succeeded && refused.Refusal!.ResultCode == code, $"{code} is a refusal of the read.");
        }

        // A refusal the operation does not have breaks the agreement.
        foreach (var code in new[] { "PressNotAllowed", "UnknownPress", "UnknownCameraAlias" })
        {
            Check.Throws<HardwareProtocolViolationException>(() => ReadSendsEndedAnswer(SendsEndedRefused(code)));
        }

        // The answer is not the answer of another request or of another operation.
        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializeSendsEndedResponse(SendsEndedAnswer(SendsEndedPayload(true)), "wd-8199"));
        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializeAfAreaMarksResponse(SendsEndedAnswer(SendsEndedPayload(true)), SendsEndedRequestId, Registered));
        Check.Throws<HardwareProtocolViolationException>(() => ReadSendsEndedAnswer(Mutate("hello.response.json", root =>
        {
            root["requestId"] = SendsEndedRequestId;
            root["resultCode"] = "AfAreaMarks";
            root["payload"] = SendsEndedPayload(true);
        })));
        return Task.CompletedTask;
    }

    public static Task BrokenSendsEndedAnswersAreViolationsAsync()
    {
        void Broken(string name, Action<JsonObject> edit)
        {
            var payload = SendsEndedPayload(true);
            edit(payload);
            try
            {
                Check.Throws<HardwareProtocolViolationException>(() => ReadSendsEndedAnswer(SendsEndedAnswer(payload)));
            }
            catch (InvalidOperationException exception)
            {
                throw new InvalidOperationException($"{name}: {exception.Message}", exception);
            }
        }

        Broken("a field added to the payload", payload => payload["extra"] = 1);
        Broken("a state field next to it", payload => payload["state"] = "ended");
        Broken("the field missing", payload => payload.Remove("ended"));
        Broken("a string", payload => payload["ended"] = "true");
        Broken("a number", payload => payload["ended"] = 1);
        Broken("null", payload => payload["ended"] = null);
        Broken("a list", payload => payload["ended"] = new JsonArray(true));
        Broken("an object", payload => payload["ended"] = new JsonObject { ["ended"] = true });

        // A payload that is not an object.
        Check.Throws<HardwareProtocolViolationException>(() => ReadSendsEndedAnswer(Mutate("hello.response.json", root =>
        {
            root["requestId"] = SendsEndedRequestId;
            root["resultCode"] = "SendsEnded";
            root["payload"] = new JsonArray(true);
        })));
        return Task.CompletedTask;
    }

    // The samples of the folder whose names begin with sends-ended: a request is the one the client writes (or, with a field, one it does not
    // write), and an answer is read as the file says. A sample whose name has "broken" or "violation" in it is an answer that must be a
    // violation. The names of the files and the section of index.json are the C++ side's; this test asks only that the folder has them.
    public static Task SendsEndedSamplesAreReadAsTheFixturesSayAsync()
    {
        var requests = Directory.EnumerateFiles(FixtureDirectory, "sends-ended*.request.json")
            .Select(path => Path.GetFileName(path)!).OrderBy(name => name, StringComparer.Ordinal).ToArray();
        var responses = Directory.EnumerateFiles(FixtureDirectory, "sends-ended*.response.json")
            .Select(path => Path.GetFileName(path)!).OrderBy(name => name, StringComparer.Ordinal).ToArray();
        Check.True(requests.Length > 0 && responses.Length > 0, "The folder has samples of readSendsEnded.");

        foreach (var requestFile in requests)
        {
            var request = Node(requestFile);
            Check.Equal(WpdCameraAgentProtocolV3.Operations.SendsEnded, request["operation"]!.GetValue<string>());
            if (request["payload"]!.AsObject().Count == 0)
            {
                Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateSendsEndedRequest(RequestIdOf(requestFile)));
            }
        }

        var endedValues = new HashSet<bool>();
        var refusalResults = new HashSet<string>();
        foreach (var responseFile in responses)
        {
            var requestId = Node(responseFile)["requestId"]!.GetValue<string>();
            var answer = Read(responseFile);
            if (responseFile.Contains("broken", StringComparison.Ordinal) || responseFile.Contains("violation", StringComparison.Ordinal))
            {
                Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeSendsEndedResponse(answer, requestId));
                continue;
            }

            var reply = WpdCameraAgentProtocolV3Codec.DeserializeSendsEndedResponse(answer, requestId);
            Check.Equal(Node(responseFile)["success"]!.GetValue<bool>(), reply.Succeeded);
            if (!reply.Succeeded)
            {
                Check.True(reply.Refusal!.Code is null && reply.Refusal.Text is null, $"{responseFile}: the refusal of the read carries no code or sentence.");
                refusalResults.Add(reply.Refusal.ResultCode);
                continue;
            }

            var ended = Node(responseFile)["payload"]!["ended"]!.GetValue<bool>();
            Check.Equal(ended, reply.Value!.Ended);
            endedValues.Add(ended);

            // The answer is not the answer of another request or of another operation.
            Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeSendsEndedResponse(answer, "wd-8199"));
            Check.Throws<HardwareProtocolViolationException>(() =>
                WpdCameraAgentProtocolV3Codec.DeserializeAfAreaMarksResponse(answer, requestId, Registered));
        }

        Check.SequenceEqual(new[] { false, true }, endedValues.OrderBy(value => value));
        Check.True(refusalResults.Contains("UnsupportedOperation"), "A sample is the refusal of an Agent without the operation.");
        return Task.CompletedTask;
    }

    public static Task TheSendsEndedSourceHoldsNoSentenceAsync()
    {
        AssertSourceHoldsNoSentence("WpdCameraAgentProtocolV3SendsEnded.cs", Hello());
        return Task.CompletedTask;
    }
}
