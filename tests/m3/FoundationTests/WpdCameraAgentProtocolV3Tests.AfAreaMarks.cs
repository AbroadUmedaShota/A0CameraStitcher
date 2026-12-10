using System.Text.Json;
using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The tests of the optional operation <c>afAreaMarks</c> of <c>a0.camera-agent.wpd-dual.v3</c> (#442): the focus mark of the Live View
/// header of each camera, with the number of the frame it was read from. The answers of the first tests are built in code; the last
/// test reads the section <c>afAreaMarks</c> of the index, as the C++ codec's tests do.
/// </summary>
static partial class WpdCameraAgentProtocolV3Tests
{
    private const string AfAreaMarksRequestId = "wd-8401";

    private static JsonObject AfAreaMarksCameraJson(string alias, int frameNumber, bool? mark) => new()
    {
        ["alias"] = alias,
        ["frameNumber"] = frameNumber,
        ["focusMark"] = mark,
    };

    internal static JsonObject AfAreaMarksPayload() => new()
    {
        ["cameras"] = new JsonArray(AfAreaMarksCameraJson("CAM-A", 21, true), AfAreaMarksCameraJson("CAM-B", 34, false)),
    };

    internal static string AfAreaMarksAnswer(JsonObject payload, string requestId = AfAreaMarksRequestId) =>
        Mutate("hello.response.json", root =>
        {
            root["requestId"] = requestId;
            root["resultCode"] = "AfAreaMarks";
            root["payload"] = payload.DeepClone();
        });

    private static JsonObject MarksCameraOf(JsonObject payload, int index) => payload["cameras"]![index]!.AsObject();

    private static WpdV3Reply<WpdV3AfAreaMarks> ReadAfAreaMarksAnswer(string json) =>
        WpdCameraAgentProtocolV3Codec.DeserializeAfAreaMarksResponse(json, AfAreaMarksRequestId, Registered);

    public static Task AfAreaMarksNamesAreTheNamesOfTheAgreementAsync()
    {
        Check.Equal("afAreaMarks", WpdCameraAgentProtocolV3.Operations.AfAreaMarks);
        Check.Equal("AfAreaMarks", WpdCameraAgentProtocolV3.ResultCodes.AfAreaMarks);

        // Hello does not name the operation, and the samples of the operation are not among the counted cases.
        Check.False(Read("hello.response.json").Contains("AfAreaMarks", StringComparison.OrdinalIgnoreCase), "hello does not name the focus marks.");
        Check.False(LoadCases().Any(sample => sample.Id.StartsWith("af-area", StringComparison.Ordinal)), "The focus mark samples are not among the counted cases.");
        return Task.CompletedTask;
    }

    public static Task AfAreaMarksRequestHasAnEmptyPayloadAsync()
    {
        var request = WpdCameraAgentProtocolV3Codec.CreateAfAreaMarksRequest(AfAreaMarksRequestId);
        Check.Equal("afAreaMarks", JsonNode.Parse(request)!["operation"]!.GetValue<string>());
        Check.Equal(0, JsonNode.Parse(request)!["payload"]!.AsObject().Count);
        Check.Equal(Compact(Read("af-area-marks.request.json")), request);
        return Task.CompletedTask;
    }

    public static Task AfAreaMarksAnswerIsReadAsTheAgentSaidItAsync()
    {
        var reply = ReadAfAreaMarksAnswer(AfAreaMarksAnswer(AfAreaMarksPayload()));
        Check.True(reply.Succeeded, "An answer that is right is read as an acceptance.");
        Check.SequenceEqual(Registered, reply.Value!.Cameras.Select(camera => camera.Alias));
        Check.SequenceEqual(new[] { 21, 34 }, reply.Value.Cameras.Select(camera => camera.FrameNumber));
        Check.True(reply.Value.Cameras[0].FocusMark == true && reply.Value.Cameras[1].FocusMark == false, "The marks are handed on as they were read.");

        // A camera without a usable header has no frame number and no mark; the other camera keeps its own.
        var oneSide = AfAreaMarksPayload();
        oneSide["cameras"]!.AsArray()[1] = AfAreaMarksCameraJson("CAM-B", 0, null);
        var oneSideReply = ReadAfAreaMarksAnswer(AfAreaMarksAnswer(oneSide));
        Check.True(oneSideReply.Value!.Cameras[0].FocusMark == true && oneSideReply.Value.Cameras[0].FrameNumber == 21, "The camera with a header keeps its mark.");
        Check.True(oneSideReply.Value.Cameras[1].FocusMark is null && oneSideReply.Value.Cameras[1].FrameNumber == 0, "The camera without a header has none.");

        // The corner of the range is read.
        var corner = AfAreaMarksPayload();
        corner["cameras"]!.AsArray()[0] = AfAreaMarksCameraJson("CAM-A", WpdCameraAgentProtocolV3.MaximumCounter, false);
        Check.Equal(
            WpdCameraAgentProtocolV3.MaximumCounter,
            ReadAfAreaMarksAnswer(AfAreaMarksAnswer(corner)).Value!.Cameras[0].FrameNumber);

        // An Agent without the operation refuses it as unknown; a refusal is not a violation.
        var refused = ReadAfAreaMarksAnswer(Mutate("af-area-marks-unsupported.response.json", root => root["requestId"] = AfAreaMarksRequestId));
        Check.True(!refused.Succeeded && refused.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the focus marks refuses them as unknown.");

        // The answer is not the answer of another request, of another operation, or of one that has no registered camera.
        Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaMarksResponse(AfAreaMarksAnswer(AfAreaMarksPayload()), "wd-8199", Registered));
        Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaResponse(AfAreaMarksAnswer(AfAreaMarksPayload()), AfAreaMarksRequestId, Registered));
        Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaMarksResponse(
            Mutate("hello.response.json", root =>
            {
                root["requestId"] = AfAreaMarksRequestId;
                root["resultCode"] = "AfArea";
                root["payload"] = AfAreaMarksPayload();
            }),
            AfAreaMarksRequestId,
            Registered));
        Check.Throws<ArgumentException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaMarksResponse(AfAreaMarksAnswer(AfAreaMarksPayload()), AfAreaMarksRequestId, []));
        return Task.CompletedTask;
    }

    public static Task BrokenAfAreaMarksAnswersAreViolationsAsync()
    {
        void Broken(string name, Action<JsonObject> edit)
        {
            var payload = AfAreaMarksPayload();
            edit(payload);
            try
            {
                Check.Throws<HardwareProtocolViolationException>(() => ReadAfAreaMarksAnswer(AfAreaMarksAnswer(payload)));
            }
            catch (InvalidOperationException exception)
            {
                throw new InvalidOperationException($"{name}: {exception.Message}", exception);
            }
        }

        Broken("a field added to the payload", payload => payload["extra"] = 1);
        Broken("a camera list that is missing", payload => payload.Remove("cameras"));
        Broken("a camera list that is not a list", payload => payload["cameras"] = new JsonObject());
        Broken("a missing camera", payload => payload["cameras"]!.AsArray().RemoveAt(1));
        Broken("a camera too many", payload => payload["cameras"]!.AsArray().Add(AfAreaMarksCameraJson("CAM-C", 0, null)));
        Broken("cameras in another order", payload =>
        {
            MarksCameraOf(payload, 0)["alias"] = "CAM-B";
            MarksCameraOf(payload, 1)["alias"] = "CAM-A";
        });
        Broken("a camera that is not registered", payload => MarksCameraOf(payload, 1)["alias"] = "CAM-Z");
        Broken("a camera that is not an object", payload => payload["cameras"]!.AsArray()[0] = 0);
        Broken("a field added to a camera", payload => MarksCameraOf(payload, 0)["extra"] = 1);
        Broken("a rectangle in a camera", payload => MarksCameraOf(payload, 0)["reported"] = AfRect(1, 1, 1, 1));
        Broken("a field missing from a camera", payload => MarksCameraOf(payload, 0).Remove("focusMark"));
        Broken("a frame number missing from a camera", payload => MarksCameraOf(payload, 1).Remove("frameNumber"));
        Broken("a frame number as a string", payload => MarksCameraOf(payload, 0)["frameNumber"] = "21");
        Broken("a fractional frame number", payload => MarksCameraOf(payload, 0)["frameNumber"] = 21.5);
        Broken("a negative frame number", payload => MarksCameraOf(payload, 0)["frameNumber"] = -1);
        Broken("a frame number past the limit", payload => MarksCameraOf(payload, 0)["frameNumber"] = (long)WpdCameraAgentProtocolV3.MaximumCounter + 1);
        Broken("a mark without a frame number", payload => MarksCameraOf(payload, 0)["frameNumber"] = 0);
        Broken("a frame number without a mark", payload => MarksCameraOf(payload, 0)["focusMark"] = null);
        Broken("a mark that is a string", payload => MarksCameraOf(payload, 0)["focusMark"] = "true");
        Broken("a mark that is a number", payload => MarksCameraOf(payload, 1)["focusMark"] = 0);
        return Task.CompletedTask;
    }

    public static Task AfAreaMarksSamplesAreReadAsTheFixturesSayAsync()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var section = document.RootElement.GetProperty("afAreaMarks");
        Check.Equal(WpdCameraAgentProtocolV3.Operations.AfAreaMarks, section.GetProperty("operation").GetString()!);
        Check.Equal(WpdCameraAgentProtocolV3.ResultCodes.AfAreaMarks, section.GetProperty("resultCode").GetString()!);
        var limits = section.GetProperty("limits");
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCameraCount, limits.GetProperty("maxCameras").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCounter, limits.GetProperty("maxCounter").GetInt32());
        Check.False(LoadCases().Any(sample => sample.Id.StartsWith("af-area", StringComparison.Ordinal)), "The focus mark samples are not among the counted cases.");

        // Every focus mark file of the folder is listed once, and every listed file is there.
        var listed = new SortedSet<string>(StringComparer.Ordinal);
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            listed.Add(item.GetProperty("request").GetString()!);
            listed.Add(item.GetProperty("response").GetString()!);
        }

        var inFolder = new SortedSet<string>(
            Directory.EnumerateFiles(FixtureDirectory, "af-area-marks*").Select(path => Path.GetFileName(path)!), StringComparer.Ordinal);
        Check.SequenceEqual(inFolder, listed);

        var ids = new HashSet<string>();
        var refusalResults = new HashSet<string>();
        var marks = new HashSet<string>();
        int states = 0, readRefusals = 0;
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            var id = item.GetProperty("id").GetString()!;
            Check.True(ids.Add(id), $"{id}: the id of a sample is its own.");
            Check.Equal("afAreaMarks", item.GetProperty("operation").GetString()!);
            var kind = item.GetProperty("kind").GetString()!;
            var resultCode = item.GetProperty("resultCode").GetString()!;
            var requestFile = item.GetProperty("request").GetString()!;
            var responseFile = item.GetProperty("response").GetString()!;
            var requestId = RequestIdOf(requestFile);
            var answer = Read(responseFile);
            Check.Equal(requestId, Node(responseFile)["requestId"]!.GetValue<string>());

            // The operation has no field: the request is the one the client writes, and a request with a field is not.
            if (id == "af-area-marks-extra-field")
            {
                Check.False(Compact(Read(requestFile)).Contains("\"payload\":{}", StringComparison.Ordinal), "The extra field is in the request.");
            }
            else
            {
                Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateAfAreaMarksRequest(requestId));
            }

            var reply = WpdCameraAgentProtocolV3Codec.DeserializeAfAreaMarksResponse(answer, requestId, Registered);
            Check.True(reply.Succeeded == (kind == "accept"), $"{id}: read as an {(kind == "accept" ? "acceptance" : "refusal")}.");
            if (kind != "accept")
            {
                Check.Equal(resultCode, reply.Refusal!.ResultCode);
                Check.True(reply.Refusal.Code is null && reply.Refusal.Text is null, $"{id}: the refusal of the read carries no code or sentence.");
                refusalResults.Add(resultCode);
                readRefusals++;
                continue;
            }

            states++;
            var cameras = Node(responseFile)["payload"]!["cameras"]!.AsArray();
            Check.Equal(cameras.Count, reply.Value!.Cameras.Count);
            for (var index = 0; index < cameras.Count; index++)
            {
                var camera = cameras[index]!.AsObject();
                var readCamera = reply.Value.Cameras[index];
                Check.Equal(camera["alias"]!.GetValue<string>(), readCamera.Alias);
                Check.Equal(camera["frameNumber"]!.GetValue<int>(), readCamera.FrameNumber);
                var mark = camera["focusMark"] is JsonValue value ? value.GetValue<bool>() : (bool?)null;
                Check.Equal(mark, readCamera.FocusMark);
                marks.Add(mark is null ? "null" : mark.Value ? "true" : "false");
            }

            // The answer is not the answer of another request or of another operation.
            Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaMarksResponse(answer, "wd-8199", Registered));
            Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaResponse(answer, requestId, Registered));
        }

        Check.Equal(3, states);
        Check.Equal(2, readRefusals);
        Check.SequenceEqual(new[] { "UnexpectedField", "UnsupportedOperation" }, refusalResults.OrderBy(code => code, StringComparer.Ordinal));
        Check.SequenceEqual(new[] { "false", "null", "true" }, marks.OrderBy(mark => mark, StringComparer.Ordinal));
        return Task.CompletedTask;
    }

    public static Task TheAfAreaMarksSourcesHoldNoSentenceAsync()
    {
        var hello = Hello();
        foreach (var fileName in new[] { "WpdCameraAgentAfAreaMarksV3.cs", "WpdCameraAgentProtocolV3AfAreaMarks.cs" })
        {
            AssertSourceHoldsNoSentence(fileName, hello);
        }

        return Task.CompletedTask;
    }
}
