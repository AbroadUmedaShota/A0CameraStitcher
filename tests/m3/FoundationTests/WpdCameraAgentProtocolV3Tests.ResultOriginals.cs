using System.Text.Json;
using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The tests of the optional read <c>resultOriginals</c> of <c>a0.camera-agent.wpd-dual.v3</c> (#458): whether the saved originals of the
/// result on the screen may be output as they are, which they are, and the name of the button and the sentence under it. The answers of the
/// first tests are built in code; the sample tests read the section <c>resultOriginals</c> of the index, as the C++ codec's tests do. The
/// digests and the sizes are the made-up ones of the samples.
/// </summary>
static partial class WpdCameraAgentProtocolV3Tests
{
    private const string ResultOriginalsRequestId = "wd-8901";

    private const string ResultOriginalsLabel = "元の画像を出力する";

    private const string ResultOriginalsNote = "撮ったままの元の画像を出力します。つないだ画像ではありません";

    private const string ResultOriginalsDigestA = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

    private const string ResultOriginalsDigestB = "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";

    private static readonly string[] ResultOriginalsAliases = ["CAM-A", "CAM-B"];

    private static JsonObject ResultOriginalOf(string alias, string digest, long bytes) => new()
    {
        ["cameraAlias"] = alias,
        ["sha256"] = digest,
        ["bytes"] = bytes,
    };

    /// <summary>The payload of an answer that offers the two originals of a pair: the one of the sample <c>result-originals-two</c>.</summary>
    internal static JsonObject ResultOriginalsPayload() => new()
    {
        ["offered"] = true,
        ["runId"] = "run-111-1",
        ["originals"] = new JsonArray(
            ResultOriginalOf("CAM-A", ResultOriginalsDigestA, 644),
            ResultOriginalOf("CAM-B", ResultOriginalsDigestB, 652)),
        ["label"] = ResultOriginalsLabel,
        ["note"] = ResultOriginalsNote,
    };

    /// <summary>The payload of an answer that offers nothing: no run, no original and no sentence.</summary>
    internal static JsonObject ResultOriginalsNothingPayload() => new()
    {
        ["offered"] = false,
        ["runId"] = null,
        ["originals"] = new JsonArray(),
        ["label"] = string.Empty,
        ["note"] = string.Empty,
    };

    internal static string ResultOriginalsAnswer(JsonObject payload, string requestId = ResultOriginalsRequestId) =>
        Mutate("hello.response.json", root =>
        {
            root["requestId"] = requestId;
            root["resultCode"] = "ResultOriginals";
            root["payload"] = payload.DeepClone();
        });

    private static WpdV3Reply<WpdV3ResultOriginals> ReadResultOriginalsAnswer(string json, IReadOnlyList<string>? aliases = null) =>
        WpdCameraAgentProtocolV3Codec.DeserializeResultOriginalsResponse(json, ResultOriginalsRequestId, aliases ?? ResultOriginalsAliases);

    public static Task ResultOriginalsNamesAreTheNamesOfTheAgreementAsync()
    {
        Check.Equal("resultOriginals", WpdCameraAgentProtocolV3.Operations.ResultOriginals);
        Check.Equal("ResultOriginals", WpdCameraAgentProtocolV3.ResultCodes.ResultOriginals);
        Check.Equal(2, WpdCameraAgentProtocolV3.MaximumResultOriginals);

        // Hello does not name the operation, and the samples of the operation are not among the counted cases.
        Check.False(Read("hello.response.json").Contains("ResultOriginals", StringComparison.OrdinalIgnoreCase), "hello does not name the originals.");
        Check.False(LoadCases().Any(sample => sample.Id.StartsWith("result-originals", StringComparison.Ordinal)), "The originals samples are not among the counted cases.");

        // The three choices of a result are the words they were: the originals are not a choice.
        Check.False(Enum.GetNames<WpdV3Choice>().Any(name => name.Contains("Original", StringComparison.OrdinalIgnoreCase)), "The originals are not a choice of a result.");
        return Task.CompletedTask;
    }

    public static Task ResultOriginalsRequestHasAnEmptyPayloadAsync()
    {
        var request = WpdCameraAgentProtocolV3Codec.CreateResultOriginalsRequest(ResultOriginalsRequestId);
        Check.Equal("resultOriginals", JsonNode.Parse(request)!["operation"]!.GetValue<string>());
        Check.Equal(0, JsonNode.Parse(request)!["payload"]!.AsObject().Count);
        Check.Equal(Compact(Read("result-originals.request.json")), request);
        return Task.CompletedTask;
    }

    public static Task ResultOriginalsAnswerIsReadAsTheAgentSaidItAsync()
    {
        // The two originals of a pair.
        var reply = ReadResultOriginalsAnswer(ResultOriginalsAnswer(ResultOriginalsPayload()));
        Check.True(reply.Succeeded, "An answer that is right is read as an acceptance.");
        var answer = reply.Value!;
        Check.True(answer.Offered, "The answer offers the originals.");
        Check.Equal("run-111-1", answer.RunId!);
        Check.Equal(2, answer.Originals.Count);
        Check.Equal(WpdV3ImageRole.Original, answer.Originals[0].Role);
        Check.Equal("CAM-A", answer.Originals[0].CameraAlias!);
        Check.Equal(ResultOriginalsDigestA, answer.Originals[0].Sha256);
        Check.Equal(644, answer.Originals[0].Bytes);
        Check.Equal(WpdV3ImageRole.Original, answer.Originals[1].Role);
        Check.Equal("CAM-B", answer.Originals[1].CameraAlias!);
        Check.Equal(ResultOriginalsDigestB, answer.Originals[1].Sha256);
        Check.Equal(652, answer.Originals[1].Bytes);
        Check.Equal(ResultOriginalsLabel, answer.Label);
        Check.Equal(ResultOriginalsNote, answer.Note);

        // The bytes of the sample are the bytes that the Agent's writer makes: the payload of the C++ test, in the same order.
        var expectedPayload =
            "\"payload\":{\"offered\":true,\"runId\":\"run-111-1\",\"originals\":[" +
            $"{{\"cameraAlias\":\"CAM-A\",\"sha256\":\"{ResultOriginalsDigestA}\",\"bytes\":644}}," +
            $"{{\"cameraAlias\":\"CAM-B\",\"sha256\":\"{ResultOriginalsDigestB}\",\"bytes\":652}}" +
            $"],\"label\":\"{ResultOriginalsLabel}\",\"note\":\"{ResultOriginalsNote}\"}}}}";
        var sample = Compact(Read("result-originals-two.response.json"));
        Check.True(sample.EndsWith(expectedPayload, StringComparison.Ordinal), "The sample has the bytes of the Agent's writer.");
        Check.Equal(ResultOriginalsLabel, WpdCameraAgentProtocolV3Codec.DeserializeResultOriginalsResponse(
            Read("result-originals-two.response.json"), "wd-8901", ResultOriginalsAliases).Value!.Label);

        // One original: a capture of one camera, or a pair of which one original was saved.
        var onlyB = ResultOriginalsPayload();
        onlyB["originals"] = new JsonArray(ResultOriginalOf("CAM-B", ResultOriginalsDigestB, 652));
        var one = ReadResultOriginalsAnswer(ResultOriginalsAnswer(onlyB));
        Check.True(one.Succeeded && one.Value!.Offered && one.Value.Originals.Count == 1 && one.Value.Originals[0].CameraAlias == "CAM-B",
            "One original is read.");

        // The answer that offers nothing: no run, no original, no sentence.
        var nothing = ReadResultOriginalsAnswer(ResultOriginalsAnswer(ResultOriginalsNothingPayload()));
        Check.True(nothing.Succeeded, "The answer that offers nothing is read as an acceptance.");
        Check.False(nothing.Value!.Offered, "Nothing is offered.");
        Check.True(nothing.Value.RunId is null && nothing.Value.Originals.Count == 0 && nothing.Value.Label.Length == 0 && nothing.Value.Note.Length == 0,
            "The answer that offers nothing has no run, no original and no sentence.");

        // The corners: the smallest and the largest size are read.
        var corner = ResultOriginalsPayload();
        corner["originals"]!.AsArray()[0]!["bytes"] = 1;
        corner["originals"]!.AsArray()[1]!["bytes"] = WpdCameraAgentProtocolV3.MaximumCounter;
        var cornerReply = ReadResultOriginalsAnswer(ResultOriginalsAnswer(corner));
        Check.True(cornerReply.Succeeded, "The corners of the sizes are read.");
        Check.Equal(1, cornerReply.Value!.Originals[0].Bytes);
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCounter, cornerReply.Value.Originals[1].Bytes);

        // An upper-case digest is a digest, as the Agent's own check has it.
        var upper = ResultOriginalsPayload();
        upper["originals"]!.AsArray()[0]!["sha256"] = ResultOriginalsDigestA.ToUpperInvariant();
        Check.True(ReadResultOriginalsAnswer(ResultOriginalsAnswer(upper)).Succeeded, "A digest in upper case is read.");

        // An Agent without the read refuses it as unknown; a refusal is not a violation.
        var refused = ReadResultOriginalsAnswer(Mutate("result-originals-unsupported.response.json", root => root["requestId"] = ResultOriginalsRequestId));
        Check.True(!refused.Succeeded && refused.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the read refuses it as unknown.");

        // The cameras of hello are not asked for: without them the answer is read by its own rules, and the client always gives them.
        var withoutAliases = WpdCameraAgentProtocolV3Codec.DeserializeResultOriginalsResponse(
            ResultOriginalsAnswer(ResultOriginalsPayload()), ResultOriginalsRequestId);
        Check.True(withoutAliases.Succeeded, "An answer is read by its own rules when the cameras of hello are not given.");
        Check.Throws<HardwareProtocolViolationException>(() => ReadResultOriginalsAnswer(ResultOriginalsAnswer(ResultOriginalsPayload()), ["CAM-A"]));
        Check.Throws<HardwareProtocolViolationException>(() => ReadResultOriginalsAnswer(ResultOriginalsAnswer(ResultOriginalsPayload()), []));

        // The answer is not the answer of another request or of another operation.
        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializeResultOriginalsResponse(ResultOriginalsAnswer(ResultOriginalsPayload()), "wd-8199", ResultOriginalsAliases));
        Check.Throws<HardwareProtocolViolationException>(() =>
            ReadResultOriginalsAnswer(
                Mutate("hello.response.json", root =>
                {
                    root["requestId"] = ResultOriginalsRequestId;
                    root["resultCode"] = "CompositeOverlap";
                    root["payload"] = ResultOriginalsPayload();
                })));
        return Task.CompletedTask;
    }

    // A reader accepts the common refusals of an operation that takes no field and names no camera, and no other: a refusal that belongs to
    // another operation is a violation.
    public static Task ResultOriginalsRefusalsAreTheOnesOfTheOperationAsync()
    {
        foreach (var name in new[] { "result-originals-unsupported.response.json", "result-originals-extra-field.response.json" })
        {
            var answer = Mutate(name, root => root["requestId"] = ResultOriginalsRequestId);
            var reply = ReadResultOriginalsAnswer(answer);
            Check.False(reply.Succeeded, $"{name}: a refusal is read as a refusal.");
        }

        foreach (var (code, detail) in new[]
                 {
                     ("CompositeFrameUnavailable", WpdCameraAgentProtocolV3.RefusalDetails["CompositeFrameUnavailable"]),
                     ("CompositeFrameTooLarge", WpdCameraAgentProtocolV3.RefusalDetails["CompositeFrameTooLarge"]),
                     ("LiveViewFrameUnavailable", WpdCameraAgentProtocolV3.RefusalDetails["LiveViewFrameUnavailable"]),
                     ("CameraNotMovable", WpdCameraAgentProtocolV3.RefusalDetails["CameraNotMovable"]),
                     ("UnknownCameraAlias", WpdCameraAgentProtocolV3.RefusalDetails["UnknownCameraAlias"]),
                     ("PressNotAllowed", WpdCameraAgentProtocolV3.RefusalDetails["PressNotAllowed"]),
                 })
        {
            var answer = Mutate("result-originals-unsupported.response.json", root =>
            {
                root["requestId"] = ResultOriginalsRequestId;
                root["resultCode"] = code;
                root["payload"] = new JsonObject { ["detail"] = detail };
            });
            Check.Throws<HardwareProtocolViolationException>(() => ReadResultOriginalsAnswer(answer));
        }

        // A refusal whose sentence is not the fixed one of its code is a violation.
        Check.Throws<HardwareProtocolViolationException>(() => ReadResultOriginalsAnswer(
            Mutate("result-originals-unsupported.response.json", root =>
            {
                root["requestId"] = ResultOriginalsRequestId;
                root["payload"] = new JsonObject { ["detail"] = "no original was saved for run 3" };
            })));
        return Task.CompletedTask;
    }

    public static Task BrokenResultOriginalsAnswersAreViolationsAsync()
    {
        void Broken(string name, Action<JsonObject> edit, JsonObject? payload = null)
        {
            payload ??= ResultOriginalsPayload();
            edit(payload);
            try
            {
                Check.Throws<HardwareProtocolViolationException>(() => ReadResultOriginalsAnswer(ResultOriginalsAnswer(payload)));
            }
            catch (InvalidOperationException exception)
            {
                throw new InvalidOperationException($"{name}: {exception.Message}", exception);
            }
        }

        JsonObject Item(JsonObject payload, int index) => payload["originals"]!.AsArray()[index]!.AsObject();

        Broken("a field added to the payload", payload => payload["path"] = "a");
        Broken("offered missing", payload => payload.Remove("offered"));
        Broken("a run missing", payload => payload.Remove("runId"));
        Broken("originals missing", payload => payload.Remove("originals"));
        Broken("a label missing", payload => payload.Remove("label"));
        Broken("a note missing", payload => payload.Remove("note"));
        Broken("offered as a string", payload => payload["offered"] = "true");
        Broken("offered as a number", payload => payload["offered"] = 1);
        Broken("a run that is a number", payload => payload["runId"] = 111);
        Broken("a run of the wrong form", payload => payload["runId"] = "111");
        Broken("a run that is a path", payload => payload["runId"] = "out/run-111-1");
        Broken("a run that is empty", payload => payload["runId"] = string.Empty);
        Broken("a run that is null when offered", payload => payload["runId"] = null);
        Broken("originals that is not an array", payload => payload["originals"] = new JsonObject());
        Broken("an empty list when offered", payload => payload["originals"] = new JsonArray());
        Broken("three originals", payload => payload["originals"]!.AsArray().Add(ResultOriginalOf("CAM-A", ResultOriginalsDigestA, 10)));
        Broken("an original that is not an object", payload => payload["originals"]!.AsArray()[0] = "CAM-A");
        Broken("an unknown camera", payload => Item(payload, 1)["cameraAlias"] = "CAM-C");
        Broken("a camera named twice", payload => Item(payload, 1)["cameraAlias"] = "CAM-A");
        Broken("a camera of the wrong form", payload => Item(payload, 1)["cameraAlias"] = "cam-b");
        Broken("a camera that is empty", payload => Item(payload, 1)["cameraAlias"] = string.Empty);
        Broken("a camera that is a number", payload => Item(payload, 1)["cameraAlias"] = 2);
        Broken("an original without a camera", payload => Item(payload, 1).Remove("cameraAlias"));
        Broken("an original that has a role", payload => Item(payload, 0)["role"] = "original");
        Broken("an original that has a path", payload => Item(payload, 0)["path"] = "a.jpg");
        Broken("an original without a size", payload => Item(payload, 0).Remove("bytes"));
        Broken("an original without a digest", payload => Item(payload, 0).Remove("sha256"));
        Broken("a digest a character short", payload => Item(payload, 0)["sha256"] = ResultOriginalsDigestA[1..]);
        Broken("a digest a character long", payload => Item(payload, 0)["sha256"] = ResultOriginalsDigestA + "a");
        Broken("a digest that is not hex", payload => Item(payload, 0)["sha256"] = "g" + ResultOriginalsDigestA[1..]);
        Broken("a digest that is a number", payload => Item(payload, 0)["sha256"] = 1);
        Broken("an empty digest", payload => Item(payload, 0)["sha256"] = string.Empty);
        Broken("a size of 0", payload => Item(payload, 0)["bytes"] = 0);
        Broken("a negative size", payload => Item(payload, 0)["bytes"] = -1);
        Broken("a size past the limit", payload => Item(payload, 0)["bytes"] = (long)WpdCameraAgentProtocolV3.MaximumCounter + 1);
        Broken("a fractional size", payload => Item(payload, 0)["bytes"] = 644.5);
        Broken("a size that is a string", payload => Item(payload, 0)["bytes"] = "644");
        Broken("a label that is empty when offered", payload => payload["label"] = string.Empty);
        Broken("a note that is empty when offered", payload => payload["note"] = string.Empty);
        Broken("a label that names a camera", payload => payload["label"] = "CAM-A の画像を出力する");
        Broken("a note that holds a path", payload => payload["note"] = "C:\\out\\a.jpg を出力します。");
        Broken("a note that holds a run id", payload => payload["note"] = "run-111-1 の元の画像を出力します。");
        Broken("a note that is a number", payload => payload["note"] = 1);
        Broken("a note that is too long", payload => payload["note"] = new string('a', 513));

        // Nothing offered, and something that does not belong to it.
        Broken("a run when nothing is offered", payload => payload["runId"] = "run-111-1", ResultOriginalsNothingPayload());
        Broken("an original when nothing is offered",
            payload => payload["originals"]!.AsArray().Add(ResultOriginalOf("CAM-A", ResultOriginalsDigestA, 1)), ResultOriginalsNothingPayload());
        Broken("a label when nothing is offered", payload => payload["label"] = ResultOriginalsLabel, ResultOriginalsNothingPayload());
        Broken("a note when nothing is offered", payload => payload["note"] = ResultOriginalsNote, ResultOriginalsNothingPayload());
        Broken("nothing offered with the originals", payload => payload["offered"] = false);
        return Task.CompletedTask;
    }

    public static Task ResultOriginalsSamplesAreReadAsTheFixturesSayAsync()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var section = document.RootElement.GetProperty("resultOriginals");
        Check.Equal(WpdCameraAgentProtocolV3.Operations.ResultOriginals, section.GetProperty("operation").GetString()!);
        Check.Equal(WpdCameraAgentProtocolV3.ResultCodes.ResultOriginals, section.GetProperty("resultCode").GetString()!);
        var limits = section.GetProperty("limits");
        Check.Equal(1, limits.GetProperty("minOriginals").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumResultOriginals, limits.GetProperty("maxOriginals").GetInt32());
        Check.Equal(1, limits.GetProperty("minBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCounter, limits.GetProperty("maxBytes").GetInt32());
        Check.Equal(64, limits.GetProperty("sha256Length").GetInt32());
        Check.Equal(ResultOriginalsLabel, section.GetProperty("texts").GetProperty("label").GetString()!);
        Check.Equal(ResultOriginalsNote, section.GetProperty("texts").GetProperty("note").GetString()!);
        Check.SequenceEqual(
            new[] { "UnexpectedField", "UnsupportedOperation" },
            section.GetProperty("refusals").EnumerateArray().Select(item => item.GetString()!).OrderBy(code => code, StringComparer.Ordinal));
        Check.False(LoadCases().Any(sample => sample.Id.StartsWith("result-originals", StringComparison.Ordinal)), "The originals samples are not among the counted cases.");

        // Every originals file of the folder is listed once (a case, or an answer of the reader's list), and every listed file is there.
        var listed = new SortedSet<string>(StringComparer.Ordinal);
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            listed.Add(item.GetProperty("request").GetString()!);
            listed.Add(item.GetProperty("response").GetString()!);
        }

        foreach (var item in section.GetProperty("reader").GetProperty("cases").EnumerateArray())
        {
            listed.Add(item.GetProperty("response").GetString()!);
        }

        var inFolder = new SortedSet<string>(
            Directory.EnumerateFiles(FixtureDirectory, "result-originals*").Select(path => Path.GetFileName(path)!), StringComparer.Ordinal);
        Check.SequenceEqual(inFolder, listed);

        var ids = new HashSet<string>();
        var refusalResults = new HashSet<string>();
        var offeredSizes = new HashSet<int>();
        int accepted = 0, refused = 0;
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            var id = item.GetProperty("id").GetString()!;
            Check.True(ids.Add(id), $"{id}: the id of a sample is its own.");
            Check.Equal("resultOriginals", item.GetProperty("operation").GetString()!);
            var kind = item.GetProperty("kind").GetString()!;
            var resultCode = item.GetProperty("resultCode").GetString()!;
            var requestFile = item.GetProperty("request").GetString()!;
            var responseFile = item.GetProperty("response").GetString()!;
            var requestId = RequestIdOf(requestFile);
            var answer = Read(responseFile);
            Check.Equal(requestId, Node(responseFile)["requestId"]!.GetValue<string>());

            // The operation has no field: the request is the one the client writes, and a request with a field is not.
            if (id == "result-originals-extra-field")
            {
                Check.False(Compact(Read(requestFile)).Contains("\"payload\":{}", StringComparison.Ordinal), "The extra field is in the request.");
            }
            else
            {
                Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateResultOriginalsRequest(requestId));
            }

            var reply = WpdCameraAgentProtocolV3Codec.DeserializeResultOriginalsResponse(answer, requestId, ResultOriginalsAliases);
            Check.True(reply.Succeeded == (kind == "accept"), $"{id}: read as an {(kind == "accept" ? "acceptance" : "refusal")}.");
            if (kind != "accept")
            {
                Check.Equal(resultCode, reply.Refusal!.ResultCode);
                Check.True(reply.Refusal.Code is null && reply.Refusal.Text is null, $"{id}: the refusal of the read carries no code or sentence.");
                refusalResults.Add(resultCode);
                refused++;
                continue;
            }

            accepted++;
            var payload = Node(responseFile)["payload"]!.AsObject();
            var value = reply.Value!;
            Check.Equal(payload["offered"]!.GetValue<bool>(), value.Offered);
            Check.Equal(payload["runId"]?.GetValue<string>(), value.RunId);
            Check.Equal(payload["label"]!.GetValue<string>(), value.Label);
            Check.Equal(payload["note"]!.GetValue<string>(), value.Note);
            var originals = payload["originals"]!.AsArray();
            Check.Equal(item.GetProperty("originals").GetInt32(), value.Originals.Count);
            Check.Equal(originals.Count, value.Originals.Count);
            offeredSizes.Add(value.Originals.Count);
            for (var index = 0; index < originals.Count; index++)
            {
                Check.Equal(originals[index]!["cameraAlias"]!.GetValue<string>(), value.Originals[index].CameraAlias!);
                Check.Equal(originals[index]!["sha256"]!.GetValue<string>(), value.Originals[index].Sha256);
                Check.Equal(originals[index]!["bytes"]!.GetValue<int>(), value.Originals[index].Bytes);
                Check.Equal(WpdV3ImageRole.Original, value.Originals[index].Role);
            }

            // The answer is offered exactly when it lists the originals, and the sentences are the Agent's.
            Check.Equal(value.Originals.Count > 0, value.Offered);
            if (value.Offered)
            {
                Check.Equal(ResultOriginalsLabel, value.Label);
                Check.Equal(ResultOriginalsNote, value.Note);
            }

            // The answer is not the answer of another request or of another operation.
            Check.Throws<HardwareProtocolViolationException>(() =>
                WpdCameraAgentProtocolV3Codec.DeserializeResultOriginalsResponse(answer, "wd-8199", ResultOriginalsAliases));
            Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeCompositeOverlapResponse(answer, requestId));
        }

        Check.Equal(3, accepted);
        Check.Equal(2, refused);
        Check.SequenceEqual(new[] { 0, 1, 2 }, offeredSizes.OrderBy(size => size));
        Check.SequenceEqual(new[] { "UnexpectedField", "UnsupportedOperation" }, refusalResults.OrderBy(code => code, StringComparer.Ordinal));
        return Task.CompletedTask;
    }

    // The twenty-six answers of the reader's list are each refused as a violation, and the sentence of a violation names the rule and holds no
    // value of the answer: no run, no digest and no camera.
    public static Task ResultOriginalsReaderCasesAreViolationsWithoutValuesAsync()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var cases = document.RootElement.GetProperty("resultOriginals").GetProperty("reader").GetProperty("cases").EnumerateArray().ToList();
        Check.Equal(26, cases.Count);
        foreach (var item in cases)
        {
            var response = item.GetProperty("response").GetString()!;
            Check.Equal("violation", item.GetProperty("readerVerdict").GetString()!);
            var exception = CaptureResultOriginalsViolation(() =>
                ReadResultOriginalsAnswer(Mutate(response, root => root["requestId"] = ResultOriginalsRequestId)));
            Check.True(exception is not null, $"{response}: the answer is a violation.");
            var text = exception!.Message;
            foreach (var value in new[] { "run-111-1", "CAM-A", "CAM-B", "CAM-C", ResultOriginalsDigestA[..16], ResultOriginalsDigestB[..16], ResultOriginalsLabel, ResultOriginalsNote })
            {
                Check.False(text.Contains(value, StringComparison.Ordinal), $"{response}: the sentence of the violation holds a value of the answer.");
            }
        }

        return Task.CompletedTask;
    }

    private static HardwareProtocolViolationException? CaptureResultOriginalsViolation(Action action)
    {
        try
        {
            action();
        }
        catch (HardwareProtocolViolationException exception)
        {
            return exception;
        }

        return null;
    }

    public static Task TheResultOriginalsSourcesHoldNoSentenceAsync()
    {
        var hello = Hello();
        foreach (var fileName in new[] { "WpdCameraAgentResultOriginalsV3.cs", "WpdCameraAgentProtocolV3ResultOriginals.cs" })
        {
            AssertSourceHoldsNoSentence(fileName, hello);
        }

        return Task.CompletedTask;
    }
}
