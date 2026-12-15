using System.Text.Json;
using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The tests of the optional operation <c>compositeOverlap</c> of <c>a0.camera-agent.wpd-dual.v3</c> (#454): for each row of the joined live
/// picture, the columns that both cameras cover. The answers of the first tests are built in code; the sample test reads the section
/// <c>compositeOverlap</c> of the index, as the C++ codec's tests do. All numbers are the synthetic ones of the samples.
/// </summary>
static partial class WpdCameraAgentProtocolV3Tests
{
    private const string CompositeOverlapRequestId = "wd-8801";

    internal static JsonObject CompositeOverlapPayload() => new()
    {
        ["frameNumber"] = 12,
        ["placementSerial"] = 0,
        ["width"] = 32,
        ["height"] = 16,
        ["seamColumn"] = 16,
        ["first"] = IntArray(10, 10, 10, 11, 11, 11, 12, 12, 12, 12, 11, 11, 11, 10, 10, 10),
        ["end"] = IntArray(22, 22, 23, 23, 23, 24, 24, 24, 24, 23, 23, 23, 22, 22, 22, 22),
    };

    private static JsonArray IntArray(params int[] values)
    {
        var array = new JsonArray();
        foreach (var value in values)
        {
            array.Add(value);
        }

        return array;
    }

    internal static string CompositeOverlapAnswer(JsonObject payload, string requestId = CompositeOverlapRequestId) =>
        Mutate("hello.response.json", root =>
        {
            root["requestId"] = requestId;
            root["resultCode"] = "CompositeOverlap";
            root["payload"] = payload.DeepClone();
        });

    private static WpdV3Reply<WpdV3CompositeOverlap> ReadCompositeOverlapAnswer(string json) =>
        WpdCameraAgentProtocolV3Codec.DeserializeCompositeOverlapResponse(json, CompositeOverlapRequestId);

    public static Task CompositeOverlapNamesAreTheNamesOfTheAgreementAsync()
    {
        Check.Equal("compositeOverlap", WpdCameraAgentProtocolV3.Operations.CompositeOverlap);
        Check.Equal("CompositeOverlap", WpdCameraAgentProtocolV3.ResultCodes.CompositeOverlap);

        // Hello does not name the operation, and the samples of the operation are not among the counted cases.
        Check.False(Read("hello.response.json").Contains("CompositeOverlap", StringComparison.OrdinalIgnoreCase), "hello does not name the overlap.");
        Check.False(LoadCases().Any(sample => sample.Id.StartsWith("composite-overlap", StringComparison.Ordinal)), "The overlap samples are not among the counted cases.");
        return Task.CompletedTask;
    }

    public static Task CompositeOverlapRequestHasAnEmptyPayloadAsync()
    {
        var request = WpdCameraAgentProtocolV3Codec.CreateCompositeOverlapRequest(CompositeOverlapRequestId);
        Check.Equal("compositeOverlap", JsonNode.Parse(request)!["operation"]!.GetValue<string>());
        Check.Equal(0, JsonNode.Parse(request)!["payload"]!.AsObject().Count);
        Check.Equal(Compact(Read("composite-overlap.request.json")), request);
        return Task.CompletedTask;
    }

    public static Task CompositeOverlapAnswerIsReadAsTheAgentSaidItAsync()
    {
        var reply = ReadCompositeOverlapAnswer(CompositeOverlapAnswer(CompositeOverlapPayload()));
        Check.True(reply.Succeeded, "An answer that is right is read as an acceptance.");
        var overlap = reply.Value!;
        Check.Equal(12, overlap.FrameNumber);
        Check.Equal(0, overlap.PlacementSerial);
        Check.Equal(32, overlap.Width);
        Check.Equal(16, overlap.Height);
        Check.Equal(16, overlap.SeamColumn);
        Check.SequenceEqual(new[] { 10, 10, 10, 11, 11, 11, 12, 12, 12, 12, 11, 11, 11, 10, 10, 10 }, overlap.First);
        Check.SequenceEqual(new[] { 22, 22, 23, 23, 23, 24, 24, 24, 24, 23, 23, 23, 22, 22, 22, 22 }, overlap.End);

        // The corners of the ranges are read: the largest picture whose every row covers the whole width, and the largest counters.
        var corner = new JsonObject
        {
            ["frameNumber"] = WpdCameraAgentProtocolV3.MaximumCounter,
            ["placementSerial"] = WpdCameraAgentProtocolV3.MaximumCounter,
            ["width"] = 1024,
            ["height"] = 1024,
            ["seamColumn"] = 0,
            ["first"] = IntArray(new int[1024]),
            ["end"] = IntArray(Enumerable.Repeat(1024, 1024).ToArray()),
        };
        var cornerReply = ReadCompositeOverlapAnswer(CompositeOverlapAnswer(corner));
        Check.True(cornerReply.Succeeded, "The corner of the range is read.");
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCounter, cornerReply.Value!.FrameNumber);
        Check.Equal(1024, cornerReply.Value.End.Count);

        // The smallest picture: one column and one row, the seam column 0, the band the column itself.
        var smallest = new JsonObject
        {
            ["frameNumber"] = 1,
            ["placementSerial"] = 0,
            ["width"] = 1,
            ["height"] = 1,
            ["seamColumn"] = 0,
            ["first"] = IntArray(0),
            ["end"] = IntArray(1),
        };
        Check.True(ReadCompositeOverlapAnswer(CompositeOverlapAnswer(smallest)).Succeeded, "The smallest picture is read.");

        // An Agent without the operation refuses it as unknown; a refusal is not a violation.
        var refused = ReadCompositeOverlapAnswer(Mutate("composite-overlap-unsupported.response.json", root => root["requestId"] = CompositeOverlapRequestId));
        Check.True(!refused.Succeeded && refused.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the overlap refuses it as unknown.");

        // The answer is not the answer of another request or of another operation.
        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializeCompositeOverlapResponse(CompositeOverlapAnswer(CompositeOverlapPayload()), "wd-8199"));
        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializeCompositeOverlapResponse(
                Mutate("hello.response.json", root =>
                {
                    root["requestId"] = CompositeOverlapRequestId;
                    root["resultCode"] = "CompositeFrame";
                    root["payload"] = CompositeOverlapPayload();
                }),
                CompositeOverlapRequestId));
        return Task.CompletedTask;
    }

    // A reader accepts the refusals of compositeFrame (the common ones, no picture, a picture over the limit) and no other: a refusal that
    // belongs to another operation is a violation.
    public static Task CompositeOverlapRefusalsAreTheOnesOfTheOperationAsync()
    {
        foreach (var name in new[]
                 {
                     "composite-overlap-unavailable.response.json",
                     "composite-overlap-too-large.response.json",
                     "composite-overlap-unsupported.response.json",
                     "composite-overlap-extra-field.response.json",
                 })
        {
            var answer = Mutate(name, root => root["requestId"] = CompositeOverlapRequestId);
            var reply = ReadCompositeOverlapAnswer(answer);
            Check.False(reply.Succeeded, $"{name}: a refusal is read as a refusal.");
        }

        foreach (var (code, detail) in new[]
                 {
                     ("LiveViewFrameUnavailable", WpdCameraAgentProtocolV3.RefusalDetails["LiveViewFrameUnavailable"]),
                     ("CameraNotMovable", WpdCameraAgentProtocolV3.RefusalDetails["CameraNotMovable"]),
                     ("UnknownCameraAlias", WpdCameraAgentProtocolV3.RefusalDetails["UnknownCameraAlias"]),
                     ("PressNotAllowed", WpdCameraAgentProtocolV3.RefusalDetails["PressNotAllowed"]),
                 })
        {
            var answer = Mutate("composite-overlap-unavailable.response.json", root =>
            {
                root["requestId"] = CompositeOverlapRequestId;
                root["resultCode"] = code;
                root["payload"] = new JsonObject { ["detail"] = detail };
            });
            Check.Throws<HardwareProtocolViolationException>(() => ReadCompositeOverlapAnswer(answer));
        }

        // A refusal whose sentence is not the fixed one of its code is a violation.
        Check.Throws<HardwareProtocolViolationException>(() => ReadCompositeOverlapAnswer(
            Mutate("composite-overlap-unavailable.response.json", root =>
            {
                root["requestId"] = CompositeOverlapRequestId;
                root["payload"] = new JsonObject { ["detail"] = "no composite frame is available for row 3" };
            })));
        return Task.CompletedTask;
    }

    public static Task BrokenCompositeOverlapAnswersAreViolationsAsync()
    {
        void Broken(string name, Action<JsonObject> edit)
        {
            var payload = CompositeOverlapPayload();
            edit(payload);
            try
            {
                Check.Throws<HardwareProtocolViolationException>(() => ReadCompositeOverlapAnswer(CompositeOverlapAnswer(payload)));
            }
            catch (InvalidOperationException exception)
            {
                throw new InvalidOperationException($"{name}: {exception.Message}", exception);
            }
        }

        Broken("a field added to the payload", payload => payload["bandWidth"] = 12);
        Broken("a frame number missing", payload => payload.Remove("frameNumber"));
        Broken("a placement serial missing", payload => payload.Remove("placementSerial"));
        Broken("a width missing", payload => payload.Remove("width"));
        Broken("a height missing", payload => payload.Remove("height"));
        Broken("a seam column missing", payload => payload.Remove("seamColumn"));
        Broken("first missing", payload => payload.Remove("first"));
        Broken("end missing", payload => payload.Remove("end"));
        Broken("a frame number of 0", payload => payload["frameNumber"] = 0);
        Broken("a frame number past the limit", payload => payload["frameNumber"] = (long)WpdCameraAgentProtocolV3.MaximumCounter + 1);
        Broken("a frame number as a string", payload => payload["frameNumber"] = "12");
        Broken("a fractional frame number", payload => payload["frameNumber"] = 12.5);
        Broken("a negative placement serial", payload => payload["placementSerial"] = -1);
        Broken("a placement serial past the limit", payload => payload["placementSerial"] = (long)WpdCameraAgentProtocolV3.MaximumCounter + 1);
        Broken("a width of 0", payload => payload["width"] = 0);
        Broken("a width past the limit", payload => payload["width"] = 1025);
        Broken("a height of 0", payload => payload["height"] = 0);
        Broken("a height past the limit", payload => payload["height"] = 1025);
        Broken("a seam column below 0", payload => payload["seamColumn"] = -1);
        Broken("a seam column at the width", payload => payload["seamColumn"] = 32);
        Broken("first that is not an array", payload => payload["first"] = 10);
        Broken("end that is an object", payload => payload["end"] = new JsonObject());
        Broken("first too short", payload => payload["first"]!.AsArray().RemoveAt(15));
        Broken("first too long", payload => payload["first"]!.AsArray().Add(10));
        Broken("end too short", payload => payload["end"]!.AsArray().RemoveAt(0));
        Broken("end too long", payload => payload["end"]!.AsArray().Add(22));
        Broken("an entry of first that is a string", payload => payload["first"]!.AsArray()[3] = "11");
        Broken("an entry of end that is fractional", payload => payload["end"]!.AsArray()[3] = 23.5);
        Broken("an entry of first that is null", payload => payload["first"]!.AsArray()[0] = null);
        Broken("a first below 0", payload => payload["first"]!.AsArray()[5] = -1);
        Broken("a first past the seam column", payload => payload["first"]!.AsArray()[7] = 17);
        Broken("an end at the seam column", payload => payload["end"]!.AsArray()[10] = 16);
        Broken("an end below the seam column", payload => payload["end"]!.AsArray()[10] = 3);
        Broken("an end past the width", payload => payload["end"]!.AsArray()[7] = 33);
        Broken("a row whose entry is far outside the range of an integer", payload => payload["end"]!.AsArray()[7] = 99999999999L);
        return Task.CompletedTask;
    }

    // Rows at the limits of the rule are accepted: first at 0, first at the seam column, end one past the seam column, end at the width.
    public static Task CompositeOverlapRowsAtTheLimitsAreAcceptedAsync()
    {
        var payload = CompositeOverlapPayload();
        payload["first"]!.AsArray()[0] = 0;
        payload["first"]!.AsArray()[1] = 16;
        payload["end"]!.AsArray()[2] = 17;
        payload["end"]!.AsArray()[3] = 32;
        var reply = ReadCompositeOverlapAnswer(CompositeOverlapAnswer(payload));
        Check.True(reply.Succeeded, "A row on the limit of the rule is read.");
        Check.Equal(0, reply.Value!.First[0]);
        Check.Equal(16, reply.Value.First[1]);
        Check.Equal(17, reply.Value.End[2]);
        Check.Equal(32, reply.Value.End[3]);
        return Task.CompletedTask;
    }

    public static Task CompositeOverlapSamplesAreReadAsTheFixturesSayAsync()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var section = document.RootElement.GetProperty("compositeOverlap");
        Check.Equal(WpdCameraAgentProtocolV3.Operations.CompositeOverlap, section.GetProperty("operation").GetString()!);
        Check.Equal(WpdCameraAgentProtocolV3.ResultCodes.CompositeOverlap, section.GetProperty("resultCode").GetString()!);
        var limits = section.GetProperty("limits");
        Check.Equal(1, limits.GetProperty("minSide").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCompositeFrameDimension, limits.GetProperty("maxSide").GetInt32());
        Check.Equal(1, limits.GetProperty("minFrameNumber").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCounter, limits.GetProperty("maxFrameNumber").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCounter, limits.GetProperty("maxPlacementSerial").GetInt32());
        Check.False(LoadCases().Any(sample => sample.Id.StartsWith("composite-overlap", StringComparison.Ordinal)), "The overlap samples are not among the counted cases.");

        // Every overlap file of the folder is listed once (a case, or an answer of the reader's list), and every listed file is there.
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
            Directory.EnumerateFiles(FixtureDirectory, "composite-overlap*").Select(path => Path.GetFileName(path)!), StringComparer.Ordinal);
        Check.SequenceEqual(inFolder, listed);

        var ids = new HashSet<string>();
        var refusalResults = new HashSet<string>();
        int accepted = 0, refused = 0;
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            var id = item.GetProperty("id").GetString()!;
            Check.True(ids.Add(id), $"{id}: the id of a sample is its own.");
            Check.Equal("compositeOverlap", item.GetProperty("operation").GetString()!);
            var kind = item.GetProperty("kind").GetString()!;
            var resultCode = item.GetProperty("resultCode").GetString()!;
            var requestFile = item.GetProperty("request").GetString()!;
            var responseFile = item.GetProperty("response").GetString()!;
            var requestId = RequestIdOf(requestFile);
            var answer = Read(responseFile);
            Check.Equal(requestId, Node(responseFile)["requestId"]!.GetValue<string>());

            // The operation has no field: the request is the one the client writes, and a request with a field is not.
            if (id == "composite-overlap-extra-field")
            {
                Check.False(Compact(Read(requestFile)).Contains("\"payload\":{}", StringComparison.Ordinal), "The extra field is in the request.");
            }
            else
            {
                Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateCompositeOverlapRequest(requestId));
            }

            var reply = WpdCameraAgentProtocolV3Codec.DeserializeCompositeOverlapResponse(answer, requestId);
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
            var overlap = reply.Value!;
            Check.Equal(payload["frameNumber"]!.GetValue<int>(), overlap.FrameNumber);
            Check.Equal(payload["placementSerial"]!.GetValue<int>(), overlap.PlacementSerial);
            Check.Equal(payload["width"]!.GetValue<int>(), overlap.Width);
            Check.Equal(payload["height"]!.GetValue<int>(), overlap.Height);
            Check.Equal(payload["seamColumn"]!.GetValue<int>(), overlap.SeamColumn);
            Check.SequenceEqual(payload["first"]!.AsArray().Select(entry => entry!.GetValue<int>()), overlap.First);
            Check.SequenceEqual(payload["end"]!.AsArray().Select(entry => entry!.GetValue<int>()), overlap.End);

            // The answer is not the answer of another request or of another operation.
            Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeCompositeOverlapResponse(answer, "wd-8199"));
            Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeCompositeFrameResponse(answer, requestId));
        }

        Check.Equal(1, accepted);
        Check.Equal(4, refused);
        Check.SequenceEqual(
            new[] { "CompositeFrameTooLarge", "CompositeFrameUnavailable", "UnexpectedField", "UnsupportedOperation" },
            refusalResults.OrderBy(code => code, StringComparer.Ordinal));
        return Task.CompletedTask;
    }

    // The nine answers of the reader's list are each refused as a violation, and the sentence of a violation names the rule and holds no value
    // of the answer: no digit stays once the one fixed rule sentence (which holds a 0) is taken out.
    public static Task CompositeOverlapReaderCasesAreViolationsWithoutValuesAsync()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var cases = document.RootElement.GetProperty("compositeOverlap").GetProperty("reader").GetProperty("cases").EnumerateArray().ToList();
        Check.Equal(9, cases.Count);
        const string RuleSentence = "A row of the overlap does not satisfy 0 <= first <= seam column < end <= width.";
        foreach (var item in cases)
        {
            var response = item.GetProperty("response").GetString()!;
            Check.Equal("violation", item.GetProperty("readerVerdict").GetString()!);
            var exception = CaptureViolation(() => ReadCompositeOverlapAnswer(Mutate(response, root => root["requestId"] = CompositeOverlapRequestId)));
            Check.True(exception is not null, $"{response}: the answer is a violation.");
            var text = exception!.Message.Replace(RuleSentence, string.Empty, StringComparison.Ordinal);
            Check.False(text.Any(char.IsDigit), $"{response}: the sentence of the violation holds a number.");
            Check.False(exception.Message.Contains('[', StringComparison.Ordinal), $"{response}: the sentence of the violation holds a part of the answer.");
        }

        return Task.CompletedTask;
    }

    private static HardwareProtocolViolationException? CaptureViolation(Action action)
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

    public static Task TheCompositeOverlapSourcesHoldNoSentenceAsync()
    {
        var hello = Hello();
        foreach (var fileName in new[] { "WpdCameraAgentCompositeOverlapV3.cs", "WpdCameraAgentProtocolV3CompositeOverlap.cs" })
        {
            AssertSourceHoldsNoSentence(fileName, hello);
        }

        return Task.CompletedTask;
    }
}
