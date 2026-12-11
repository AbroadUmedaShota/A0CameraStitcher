using System.Text.Json;
using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The tests of the preview of the seam crops of the result screen of <c>a0.camera-agent.wpd-dual.v3</c> (#446): the operation
/// <c>resultPreview</c> with its two request fields and its answer of six fields, whose crop carries one small JPEG. The answers of the
/// first tests are built in code; the last tests read the section <c>resultPreview</c> of the index, as the C++ codec's tests do (the
/// samples are the bytes the C++ writer makes, so a sample that is read here is an answer of the C++ writer read by this reader). The
/// sentences are placeholders: the Agent makes the real ones. The pictures are small synthetic JPEGs and are never decoded.
/// </summary>
static partial class WpdCameraAgentProtocolV3Tests
{
    private const string ResultPreviewRequestId = "wd-8601";
    private const string ResultPreviewRunId = "run-111-1";
    private const int ResultPreviewSerial = 5;

    // ---- the answers, built in code ------------------------------------------------------------------

    // A fake JPEG of the given size: SOI, filler, EOI.
    private static byte[] ResultPreviewJpeg(int size = 64)
    {
        var jpeg = new byte[size];
        Array.Fill(jpeg, (byte)0x11);
        jpeg[0] = 0xFF;
        jpeg[1] = 0xD8;
        jpeg[^2] = 0xFF;
        jpeg[^1] = 0xD9;
        return jpeg;
    }

    private static JsonObject ResultPreviewCropPayload(byte[]? jpeg = null)
    {
        jpeg ??= ResultPreviewJpeg();
        return new JsonObject
        {
            ["slot"] = "middle",
            ["left"] = 480,
            ["top"] = 300,
            ["width"] = 32,
            ["height"] = 16,
            ["seamIndex"] = 16,
            ["label"] = "Placeholder label of the crop",
            ["frameBytes"] = jpeg.Length,
            ["frameBase64"] = Convert.ToBase64String(jpeg),
        };
    }

    internal static JsonObject ResultPreviewPayload(string status = "shown", bool withCrop = true) => new()
    {
        ["runId"] = ResultPreviewRunId,
        ["revision"] = 1,
        ["previewSerial"] = ResultPreviewSerial,
        ["status"] = status,
        ["rows"] = new JsonArray(JsonValue.Create("Placeholder sentence of a row")),
        ["crop"] = withCrop ? ResultPreviewCropPayload() : null,
    };

    private static JsonObject ResultPreviewPayloadWithoutResult() => new()
    {
        ["runId"] = null,
        ["revision"] = null,
        ["previewSerial"] = 0,
        ["status"] = "none",
        ["rows"] = new JsonArray(),
        ["crop"] = null,
    };

    internal static string ResultPreviewAnswer(JsonObject payload, string requestId = ResultPreviewRequestId) =>
        Mutate("hello.response.json", root =>
        {
            root["requestId"] = requestId;
            root["resultCode"] = "ResultPreview";
            root["payload"] = payload.DeepClone();
        });

    private static WpdV3Reply<WpdV3ResultPreview> ReadResultPreviewAnswer(
        JsonObject payload,
        WpdV3SeamCropSlot? askedSlot = WpdV3SeamCropSlot.Middle,
        int askedSerial = ResultPreviewSerial) =>
        WpdCameraAgentProtocolV3Codec.DeserializeResultPreviewResponse(
            ResultPreviewAnswer(payload), ResultPreviewRequestId, askedSlot, askedSerial);

    private static void SetResultPreviewPicture(JsonObject payload, byte[] jpeg)
    {
        payload["crop"]!["frameBytes"] = jpeg.Length;
        payload["crop"]!["frameBase64"] = Convert.ToBase64String(jpeg);
    }

    // ---- the names and the tables --------------------------------------------------------------------

    public static Task ResultPreviewNamesAndTablesAreTheNamesOfTheAgreementAsync()
    {
        Check.Equal("resultPreview", WpdCameraAgentProtocolV3.Operations.ResultPreview);
        Check.Equal("ResultPreview", WpdCameraAgentProtocolV3.ResultCodes.ResultPreview);
        Check.Equal(ResultPreviewRequestId, RequestIdOf("result-preview.request.json"));
        Check.SequenceEqual(new[] { "top", "middle", "bottom" }, WpdCameraAgentProtocolV3.SeamCropSlots);
        Check.Equal(5, Enum.GetValues<WpdV3ResultPreviewStatus>().Length);

        // The operation has no press and no code of its own: the fixed tables stay as they were.
        Check.Equal(11, WpdCameraAgentProtocolV3.PressNames.Required.Count);
        Check.Equal(17, WpdCameraAgentProtocolV3.PressNotAllowedCodes.Count);

        // Hello does not name the part, and the samples of the part are not among the counted cases.
        var hello = Read("hello.response.json");
        Check.False(hello.Contains("resultPreview", StringComparison.OrdinalIgnoreCase), "hello does not name the preview of the result.");
        Check.False(
            LoadCases().Any(sample => sample.Id.StartsWith("result-preview", StringComparison.Ordinal)),
            "The preview samples are not among the counted cases.");
        return Task.CompletedTask;
    }

    // ---- the request ---------------------------------------------------------------------------------

    public static Task ResultPreviewRequestsAreWrittenFieldForFieldAsync()
    {
        // The requests of the samples, byte for byte: the state only (a null slot), a crop, and a crop of an older number.
        Check.Equal(
            Compact(Read("result-preview.request.json")),
            WpdCameraAgentProtocolV3Codec.CreateResultPreviewRequest(ResultPreviewRequestId, null, ResultPreviewSerial));
        Check.Equal(
            Compact(Read("result-preview-crop.request.json")),
            WpdCameraAgentProtocolV3Codec.CreateResultPreviewRequest(ResultPreviewRequestId, WpdV3SeamCropSlot.Middle, ResultPreviewSerial));
        Check.Equal(
            Compact(Read("result-preview-crop-other-serial.request.json")),
            WpdCameraAgentProtocolV3Codec.CreateResultPreviewRequest(ResultPreviewRequestId, WpdV3SeamCropSlot.Middle, 4));

        // Two fields in the order of the agreement, and nothing else: no position, no picture, no run.
        var written = JsonNode.Parse(
            WpdCameraAgentProtocolV3Codec.CreateResultPreviewRequest(ResultPreviewRequestId, WpdV3SeamCropSlot.Top, 7))!;
        Check.Equal("resultPreview", written["operation"]!.GetValue<string>());
        Check.SequenceEqual(new[] { "slot", "previewSerial" }, written["payload"]!.AsObject().Select(pair => pair.Key));
        Check.Equal("top", written["payload"]!["slot"]!.GetValue<string>());
        Check.Equal(7, written["payload"]!["previewSerial"]!.GetValue<int>());
        var stateOnly = JsonNode.Parse(WpdCameraAgentProtocolV3Codec.CreateResultPreviewRequest(ResultPreviewRequestId, null, 0))!;
        Check.True(stateOnly["payload"]!.AsObject().ContainsKey("slot") && stateOnly["payload"]!["slot"] is null, "A request for the state only has a null slot.");
        for (var index = 0; index < 3; index++)
        {
            var slot = (WpdV3SeamCropSlot)index;
            var request = JsonNode.Parse(WpdCameraAgentProtocolV3Codec.CreateResultPreviewRequest(ResultPreviewRequestId, slot, 1))!;
            Check.Equal(WpdCameraAgentProtocolV3.SeamCropSlots[index], request["payload"]!["slot"]!.GetValue<string>());
        }

        // The smallest and the largest serial are written.
        _ = WpdCameraAgentProtocolV3Codec.CreateResultPreviewRequest(ResultPreviewRequestId, null, 0);
        _ = WpdCameraAgentProtocolV3Codec.CreateResultPreviewRequest(ResultPreviewRequestId, WpdV3SeamCropSlot.Bottom, int.MaxValue);

        // A value that the Agent would refuse is refused before anything is written, with the code the Agent answers.
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateResultPreviewRequest(ResultPreviewRequestId, (WpdV3SeamCropSlot)9, 5));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateResultPreviewRequest(ResultPreviewRequestId, (WpdV3SeamCropSlot)(-1), 5));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.CreateResultPreviewRequest(ResultPreviewRequestId, null, -1));
        Violates("InvalidFieldType", () => WpdCameraAgentProtocolV3Codec.ValidateResultPreviewRequest(WpdV3SeamCropSlot.Top, -1));
        WpdCameraAgentProtocolV3Codec.ValidateResultPreviewRequest(WpdV3SeamCropSlot.Top, 0);
        return Task.CompletedTask;
    }

    // ---- the answer ----------------------------------------------------------------------------------

    public static Task ResultPreviewAnswerIsReadAsTheAgentSaidItAsync()
    {
        var reply = ReadResultPreviewAnswer(ResultPreviewPayload());
        Check.True(reply.Succeeded, "The answer is read as an acceptance.");
        var answer = reply.Value!;
        Check.Equal(ResultPreviewRunId, answer.RunId!);
        Check.True(answer.Revision == 1, "The version on the screen is 1.");
        Check.Equal(ResultPreviewSerial, answer.PreviewSerial);
        Check.True(answer.Status == WpdV3ResultPreviewStatus.Shown, "The status is shown.");
        Check.SequenceEqual(new[] { "Placeholder sentence of a row" }, answer.Rows);
        var crop = answer.Crop!;
        Check.True(crop.Place.Slot == WpdV3SeamCropSlot.Middle, "The crop is the crop of the slot middle.");
        Check.True(
            crop.Place.Left == 480 && crop.Place.Top == 300 && crop.Place.Width == 32 && crop.Place.Height == 16 && crop.Place.SeamIndex == 16,
            "The place of the crop is read as it was said.");
        Check.Equal("Placeholder label of the crop", crop.Place.Label);
        Check.SequenceEqual(ResultPreviewJpeg(), crop.Jpeg);

        // The five statuses: only a shown preview carries a crop.
        foreach (var (word, status) in new[]
        {
            ("none", WpdV3ResultPreviewStatus.None),
            ("loading", WpdV3ResultPreviewStatus.Loading),
            ("drawing", WpdV3ResultPreviewStatus.Drawing),
            ("shown", WpdV3ResultPreviewStatus.Shown),
            ("failed", WpdV3ResultPreviewStatus.Failed),
        })
        {
            var read = ReadResultPreviewAnswer(ResultPreviewPayload(word, withCrop: word == "shown")).Value!;
            Check.True(read.Status == status, $"The status {word} is read.");
            Check.Equal(word == "shown", read.Crop is not null);
        }

        // A shown preview for a request that asked no crop carries none; a crop that was asked for may be missing (an older number).
        Check.True(ReadResultPreviewAnswer(ResultPreviewPayload(withCrop: false), null).Value!.Crop is null, "The state only has no crop.");
        Check.True(ReadResultPreviewAnswer(ResultPreviewPayload(withCrop: false)).Value!.Crop is null, "A crop that was asked for may be missing.");
        Check.True(ReadResultPreviewAnswer(ResultPreviewPayload(withCrop: false), WpdV3SeamCropSlot.Middle, 4).Value!.Crop is null, "A crop of an older number is not sent.");

        // The three slots, the largest numbers, the widest crop and the largest picture are read.
        foreach (var index in new[] { 0, 2 })
        {
            var payload = ResultPreviewPayload();
            payload["crop"]!["slot"] = WpdCameraAgentProtocolV3.SeamCropSlots[index];
            var slot = (WpdV3SeamCropSlot)index;
            Check.True(ReadResultPreviewAnswer(payload, slot).Value!.Crop!.Place.Slot == slot, $"The crop of the slot {slot} is read.");
        }

        var largest = ResultPreviewPayload();
        largest["revision"] = 999;
        largest["previewSerial"] = int.MaxValue;
        largest["crop"]!["width"] = 1024;
        largest["crop"]!["height"] = 1024;
        SetResultPreviewPicture(largest, ResultPreviewJpeg(WpdCameraAgentProtocolV3.MaximumFrameBytes));
        var largestRead = ReadResultPreviewAnswer(largest, WpdV3SeamCropSlot.Middle, int.MaxValue).Value!;
        Check.True(
            largestRead.Revision == 999 && largestRead.PreviewSerial == int.MaxValue && largestRead.Crop!.Jpeg.Length == WpdCameraAgentProtocolV3.MaximumFrameBytes &&
            largestRead.Crop.Place.Width == 1024,
            "The largest version, serial, crop and picture are read.");
        var smallest = ResultPreviewPayload();
        SetResultPreviewPicture(smallest, ResultPreviewJpeg(4));
        Check.Equal(4, ReadResultPreviewAnswer(smallest).Value!.Crop!.Jpeg.Length);

        var none = ReadResultPreviewAnswer(ResultPreviewPayloadWithoutResult(), null, 0).Value!;
        Check.True(
            none.RunId is null && none.Revision is null && none.Status == WpdV3ResultPreviewStatus.None && none.Rows.Count == 0 && none.Crop is null,
            "An answer without a result is read as it is.");

        // An Agent without the part refuses the operation; the refusal is returned, not thrown.
        var unsupported = WpdCameraAgentProtocolV3Codec.DeserializeResultPreviewResponse(
            Mutate("result-preview-unsupported.response.json", root => root["requestId"] = ResultPreviewRequestId), ResultPreviewRequestId);
        Check.True(!unsupported.Succeeded && unsupported.Refusal!.ResultCode == "UnsupportedOperation", "An Agent without the preview refuses it as unknown.");

        // It is the answer of its own request and its own operation.
        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializeResultPreviewResponse(ResultPreviewAnswer(ResultPreviewPayload()), "wd-8199"));
        Check.Throws<HardwareProtocolViolationException>(() =>
            WpdCameraAgentProtocolV3Codec.DeserializeResultAdjustResponse(ResultPreviewAnswer(ResultPreviewPayload()), ResultPreviewRequestId));
        Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeResultPreviewResponse(
            ResultAdjustAnswer(ResultAdjustPayload(), ResultPreviewRequestId), ResultPreviewRequestId));
        return Task.CompletedTask;
    }

    public static Task BrokenResultPreviewAnswersAreViolationsAsync()
    {
        void Broken(string name, Action<JsonObject> edit, Func<JsonObject>? baseline = null)
        {
            var payload = (baseline ?? (() => ResultPreviewPayload()))();
            edit(payload);
            try
            {
                // The reader of the answer alone: what was asked for is not in play, so the rule that breaks is the answer's own.
                Check.Throws<HardwareProtocolViolationException>(() =>
                    WpdCameraAgentProtocolV3Codec.DeserializeResultPreviewResponse(ResultPreviewAnswer(payload), ResultPreviewRequestId));
            }
            catch (InvalidOperationException exception)
            {
                throw new InvalidOperationException($"{name}: {exception.Message}", exception);
            }
        }

        Broken("a field added to the payload", payload => payload["extra"] = 1);
        foreach (var field in new[] { "runId", "revision", "previewSerial", "status", "rows", "crop" })
        {
            Broken($"the field {field} missing from the payload", payload => payload.Remove(field));
        }

        Broken("a run that is a number", payload => payload["runId"] = 5);
        Broken("a run that is not a run ID", payload => payload["runId"] = "latest");
        Broken("a run without a version", payload => payload["revision"] = null);
        Broken("a version without a run", payload => payload["runId"] = null);
        Broken("a version that is a string", payload => payload["revision"] = "1");
        Broken("a version of zero", payload => payload["revision"] = 0);
        Broken("a version of 1000", payload => payload["revision"] = 1000);
        Broken("a negative version", payload => payload["revision"] = -1);
        Broken("a fractional version", payload => payload["revision"] = 1.5);
        Broken("a serial as a string", payload => payload["previewSerial"] = "5");
        Broken("a negative serial", payload => payload["previewSerial"] = -1);
        Broken("a fractional serial", payload => payload["previewSerial"] = 2.5);
        Broken("a serial past 2^31 - 1", payload => payload["previewSerial"] = 2147483648L);
        Broken("a status that is not in the table", payload => payload["status"] = "ready");
        Broken("a status in another case", payload => payload["status"] = "Shown");
        Broken("a status that is a number", payload => payload["status"] = 3);

        // A crop is there only while the preview is shown (T-P8).
        foreach (var word in new[] { "none", "loading", "drawing", "failed" })
        {
            Broken($"a crop on the status {word}", payload => payload["status"] = word);
        }

        // An answer without a result shows nothing and says nothing.
        Broken("a shown preview without a result", payload => { payload["runId"] = null; payload["revision"] = null; });
        Broken("an answer without a result that has a crop", payload =>
        {
            payload["runId"] = null;
            payload["revision"] = null;
            payload["status"] = "none";
        });
        Broken("an answer without a result that is not none", payload => payload["status"] = "failed", ResultPreviewPayloadWithoutResult);
        Broken("an answer without a result that says a row", payload => payload["rows"]!.AsArray().Add(JsonValue.Create("Placeholder sentence of a row")), ResultPreviewPayloadWithoutResult);
        Broken("an answer without a result that has a crop of its own", payload => payload["crop"] = ResultPreviewCropPayload(), ResultPreviewPayloadWithoutResult);

        // The rows.
        Broken("rows that are not a list", payload => payload["rows"] = new JsonObject());
        Broken("a row that is not a string", payload => payload["rows"]!.AsArray()[0] = 5);
        Broken("a row that is empty", payload => payload["rows"]!.AsArray()[0] = string.Empty);
        Broken("a row with a time", payload => payload["rows"]!.AsArray()[0] = "Seen at 10:25");
        Broken("a row that names a camera", payload => payload["rows"]!.AsArray()[0] = "Placeholder CAM-B row");
        Broken("a row with a run ID", payload => payload["rows"]!.AsArray()[0] = "From run-12-3");
        Broken("a row of 513 bytes", payload => payload["rows"]!.AsArray()[0] = new string('あ', 171));
        Broken("seventeen rows", payload =>
        {
            for (var index = 0; index < 16; index++)
            {
                payload["rows"]!.AsArray().Add(JsonValue.Create($"Placeholder sentence of row {index}"));
            }
        });

        // The crop: its fields, its place, its label and its picture.
        Broken("a crop that is not an object", payload => payload["crop"] = "none");
        Broken("a crop that is an empty object", payload => payload["crop"] = new JsonObject());
        Broken("a field added to the crop", payload => payload["crop"]!["extra"] = 1);
        foreach (var field in new[] { "slot", "left", "top", "width", "height", "seamIndex", "label", "frameBytes", "frameBase64" })
        {
            Broken($"the field {field} missing from the crop", payload => payload["crop"]!.AsObject().Remove(field));
        }

        Broken("a slot that is not in the table", payload => payload["crop"]!["slot"] = "left");
        Broken("a slot in another case", payload => payload["crop"]!["slot"] = "Middle");
        Broken("a slot that is a number", payload => payload["crop"]!["slot"] = 1);
        Broken("a left that is negative", payload => payload["crop"]!["left"] = -1);
        Broken("a left that is a string", payload => payload["crop"]!["left"] = "480");
        Broken("a left past 65535", payload => payload["crop"]!["left"] = 65536);
        Broken("a top that is negative", payload => payload["crop"]!["top"] = -1);
        Broken("a width of 0", payload => payload["crop"]!["width"] = 0);
        Broken("a width past 1024", payload => payload["crop"]!["width"] = 1025);
        Broken("a height of 0", payload => payload["crop"]!["height"] = 0);
        Broken("a height past 1024", payload => payload["crop"]!["height"] = 1025);
        Broken("a crop that leaves the picture on the right", payload => payload["crop"]!["left"] = 65535);
        Broken("a crop that leaves the picture at the bottom", payload => payload["crop"]!["top"] = 65535);
        Broken("a seam column at the width of the crop", payload => payload["crop"]!["seamIndex"] = 32);
        Broken("a negative seam column", payload => payload["crop"]!["seamIndex"] = -1);
        Broken("a label that is empty", payload => payload["crop"]!["label"] = string.Empty);
        Broken("a label that is not a string", payload => payload["crop"]!["label"] = null);
        Broken("a label with a time", payload => payload["crop"]!["label"] = "Seen at 10:25");
        Broken("a label that names a camera", payload => payload["crop"]!["label"] = "Placeholder CAM-A label");
        Broken("a label of 513 bytes", payload => payload["crop"]!["label"] = new string('あ', 171));

        // The picture (T-P8): a standard base64 JPEG of the declared length, SOI first and EOI last, at most 256 KiB.
        Broken("a byte count that is not the picture's", payload => payload["crop"]!["frameBytes"] = 65);
        Broken("a byte count that is a string", payload => payload["crop"]!["frameBytes"] = "64");
        Broken("a byte count of 3", payload => payload["crop"]!["frameBytes"] = 3);
        Broken("a byte count past 256 KiB", payload => payload["crop"]!["frameBytes"] = WpdCameraAgentProtocolV3.MaximumFrameBytes + 1);
        Broken("a picture past 256 KiB", payload => SetResultPreviewPicture(payload, ResultPreviewJpeg(WpdCameraAgentProtocolV3.MaximumFrameBytes + 1)));
        Broken("a picture of 3 bytes", payload => SetResultPreviewPicture(payload, [0xFF, 0xD8, 0xFF]));
        Broken("a picture that does not start with SOI", payload =>
        {
            var jpeg = ResultPreviewJpeg();
            jpeg[0] = 0x00;
            SetResultPreviewPicture(payload, jpeg);
        });
        Broken("a picture whose second byte is not D8", payload =>
        {
            var jpeg = ResultPreviewJpeg();
            jpeg[1] = 0xD9;
            SetResultPreviewPicture(payload, jpeg);
        });
        Broken("a picture that does not end with EOI", payload =>
        {
            var jpeg = ResultPreviewJpeg();
            jpeg[^1] = 0x00;
            SetResultPreviewPicture(payload, jpeg);
        });
        Broken("a picture that is not a string", payload => payload["crop"]!["frameBase64"] = 5);
        Broken("a picture that is empty", payload => payload["crop"]!["frameBase64"] = string.Empty);
        Broken("a picture that is not base64", payload => payload["crop"]!["frameBase64"] = "!!!!");
        Broken("a picture of the wrong length", payload =>
            payload["crop"]!["frameBase64"] = payload["crop"]!["frameBase64"]!.GetValue<string>()[..^4]);
        Broken("a picture in the url-safe alphabet", payload =>
        {
            var jpeg = ResultPreviewJpeg();
            jpeg[2] = 0xFB;
            jpeg[3] = 0xFF;
            payload["crop"]!["frameBase64"] = Convert.ToBase64String(jpeg).Replace('+', '-').Replace('/', '_');
        });
        return Task.CompletedTask;
    }

    // The crop is held to what was asked for: a picture of another slot or of another number is never accepted as the answer.
    public static Task ResultPreviewCropIsTheCropThatWasAskedForAsync()
    {
        // As asked: the crop of the slot, of the number of the answer.
        Check.True(ReadResultPreviewAnswer(ResultPreviewPayload()).Value!.Crop is not null, "The crop that was asked for is accepted.");

        // No slot was asked for, so no picture comes with the state.
        Check.Throws<HardwareProtocolViolationException>(() => ReadResultPreviewAnswer(ResultPreviewPayload(), null));

        // Another slot was asked for.
        Check.Throws<HardwareProtocolViolationException>(() => ReadResultPreviewAnswer(ResultPreviewPayload(), WpdV3SeamCropSlot.Top));
        Check.Throws<HardwareProtocolViolationException>(() => ReadResultPreviewAnswer(ResultPreviewPayload(), WpdV3SeamCropSlot.Bottom));

        // Another number was asked for: the answer speaks of number 5 and carries a picture.
        Check.Throws<HardwareProtocolViolationException>(() => ReadResultPreviewAnswer(ResultPreviewPayload(), WpdV3SeamCropSlot.Middle, 4));
        Check.Throws<HardwareProtocolViolationException>(() => ReadResultPreviewAnswer(ResultPreviewPayload(), WpdV3SeamCropSlot.Middle, 6));
        Check.Throws<HardwareProtocolViolationException>(() => ReadResultPreviewAnswer(ResultPreviewPayload(), WpdV3SeamCropSlot.Middle, 0));

        // What was asked for is checked as well: a slot that is not one, or a negative number, is a fault of the caller.
        Violates("InvalidFieldType", () => ReadResultPreviewAnswer(ResultPreviewPayload(), (WpdV3SeamCropSlot)9));
        Violates("InvalidFieldType", () => ReadResultPreviewAnswer(ResultPreviewPayload(), WpdV3SeamCropSlot.Middle, -1));
        return Task.CompletedTask;
    }

    // ---- the samples ---------------------------------------------------------------------------------

    // The section `resultPreview` of the index: the tables, then every sample read (the answers) or written and read (the requests) by the
    // codec. Both ends read the same section: the C++ codec's tests judge the same samples, and the samples are the bytes its writer makes.
    public static Task ResultPreviewSamplesAreReadAndWrittenAsync()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var section = document.RootElement.GetProperty("resultPreview");
        Check.Equal(WpdCameraAgentProtocolV3.Operations.ResultPreview, section.GetProperty("operation").GetString()!);
        Check.Equal(WpdCameraAgentProtocolV3.ResultCodes.ResultPreview, section.GetProperty("resultCode").GetString()!);
        Check.SequenceEqual(new[] { "none", "loading", "drawing", "shown", "failed" }, IndexList(section, "statuses"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.SeamCropSlots, IndexList(section, "slots"));
        var limits = section.GetProperty("limits");
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCounter, limits.GetProperty("maxCounter").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumResultRevision, limits.GetProperty("maxRevision").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCompositeRows, limits.GetProperty("maxRows").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumTextBytes, limits.GetProperty("maxTextBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumFrameBytes, limits.GetProperty("maxFrameBytes").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumFrameDimension, limits.GetProperty("maxFrameDimension").GetInt32());

        // Every file of the folder that begins with result-preview is listed once, and every listed file is there.
        var listed = new SortedSet<string>(StringComparer.Ordinal);
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            foreach (var key in new[] { "request", "response" })
            {
                var file = item.GetProperty(key).GetString()!;
                Check.True(File.Exists(Path.Combine(FixtureDirectory, file)), $"The listed file {file} is there.");
                if (file.StartsWith("result-preview", StringComparison.Ordinal))
                {
                    listed.Add(file);
                }
            }
        }

        var inFolder = new SortedSet<string>(
            Directory.EnumerateFiles(FixtureDirectory, "result-preview*").Select(path => Path.GetFileName(path)!), StringComparer.Ordinal);
        Check.SequenceEqual(inFolder, listed);

        var ids = new HashSet<string>();
        var refusalResults = new HashSet<string>();
        var statuses = new HashSet<string>();
        int answers = 0, refusals = 0, crops = 0;
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            var id = item.GetProperty("id").GetString()!;
            Check.True(ids.Add(id), $"{id}: the id of a sample is its own.");
            var kind = item.GetProperty("kind").GetString()!;
            var resultCode = item.GetProperty("resultCode").GetString()!;
            var offered = item.GetProperty("offered").GetBoolean();
            var requestFile = item.GetProperty("request").GetString()!;
            var responseFile = item.GetProperty("response").GetString()!;
            var requestId = RequestIdOf(requestFile);
            var answer = Read(responseFile);
            Check.Equal("resultPreview", item.GetProperty("operation").GetString()!);
            Check.Equal(requestId, Node(responseFile)["requestId"]!.GetValue<string>());
            Check.True(offered || kind == "refuse", $"{id}: an Agent without the part only refuses.");

            // What the request asked for: the slot (null for the state only) and the number.
            var asked = Node(requestFile)["payload"]!.AsObject();
            WpdV3SeamCropSlot? askedSlot = null;
            var askedSlotValid = true;
            if (asked["slot"] is { } slotNode)
            {
                var index = Array.IndexOf(WpdCameraAgentProtocolV3.SeamCropSlots.ToArray(), slotNode.GetValue<string>());
                askedSlotValid = index >= 0;
                askedSlot = askedSlotValid ? (WpdV3SeamCropSlot)index : null;
            }

            var askedSerialValue = asked["previewSerial"]!.GetValue<long>();
            var canWrite = askedSlotValid && asked.Count == 2 && askedSerialValue is >= 0 and <= int.MaxValue;
            var askedSerial = canWrite ? (int)askedSerialValue : 0;
            if (canWrite)
            {
                Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateResultPreviewRequest(requestId, askedSlot, askedSerial));
            }
            else
            {
                // A request that the client does not write: the Agent refuses it by its form, with the code of the sample, and the
                // client refuses a value it can name with the same code.
                Check.True(kind == "refuse" && resultCode is "UnexpectedField" or "InvalidFieldType", $"{id}: a request that the client does not write is refused by its form.");
                if (askedSlotValid && asked.Count == 2 && askedSerialValue < 0)
                {
                    Violates(resultCode, () => WpdCameraAgentProtocolV3Codec.ValidateResultPreviewRequest(askedSlot, -1));
                }
            }

            if (kind != "accept")
            {
                var refused = WpdCameraAgentProtocolV3Codec.DeserializeResultPreviewResponse(answer, requestId);
                Check.True(!refused.Succeeded, $"{id}: read as a refusal.");
                Check.Equal(resultCode, refused.Refusal!.ResultCode);
                Check.True(refused.Refusal.Code is null && refused.Refusal.Text is null, $"{id}: the refusal of the read carries no code or sentence.");
                refusalResults.Add(resultCode);
                refusals++;
                continue;
            }

            answers++;
            Check.True(canWrite, $"{id}: an accepted request is one the client writes.");
            var reply = WpdCameraAgentProtocolV3Codec.DeserializeResultPreviewResponse(answer, requestId, askedSlot, askedSerial);
            Check.True(reply.Succeeded, $"{id}: read as an acceptance.");
            var read = reply.Value!;
            var written = Node(responseFile)["payload"]!.AsObject();
            Check.Equal(written["runId"] is null, read.RunId is null);
            Check.Equal(written["revision"] is null, read.Revision is null);
            if (read.RunId is not null)
            {
                Check.Equal(written["runId"]!.GetValue<string>(), read.RunId);
                Check.Equal(written["revision"]!.GetValue<int>(), read.Revision!.Value);
            }

            Check.Equal(written["previewSerial"]!.GetValue<int>(), read.PreviewSerial);
            Check.Equal(written["status"]!.GetValue<string>(), read.Status.ToString().ToLowerInvariant());
            Check.SequenceEqual(written["rows"]!.AsArray().Select(row => row!.GetValue<string>()).ToList(), read.Rows);
            statuses.Add(written["status"]!.GetValue<string>());

            // A crop is there exactly when the preview is shown, a slot was asked for, and the number asked for is the number of the answer.
            var cropDue = read.Status == WpdV3ResultPreviewStatus.Shown && askedSlot is not null && askedSerial == read.PreviewSerial;
            Check.Equal(cropDue, read.Crop is not null);
            Check.Equal(written["crop"] is not null, read.Crop is not null);
            if (read.Crop is not null)
            {
                crops++;
                var writtenCrop = written["crop"]!.AsObject();
                Check.Equal(writtenCrop["slot"]!.GetValue<string>(), WpdCameraAgentProtocolV3.SeamCropSlots[(int)read.Crop.Place.Slot]);
                Check.True(read.Crop.Place.Slot == askedSlot, $"{id}: the crop is the crop that was asked for.");
                Check.Equal(writtenCrop["left"]!.GetValue<int>(), read.Crop.Place.Left);
                Check.Equal(writtenCrop["top"]!.GetValue<int>(), read.Crop.Place.Top);
                Check.Equal(writtenCrop["width"]!.GetValue<int>(), read.Crop.Place.Width);
                Check.Equal(writtenCrop["height"]!.GetValue<int>(), read.Crop.Place.Height);
                Check.Equal(writtenCrop["seamIndex"]!.GetValue<int>(), read.Crop.Place.SeamIndex);
                Check.Equal(writtenCrop["label"]!.GetValue<string>(), read.Crop.Place.Label);
                Check.Equal(writtenCrop["frameBytes"]!.GetValue<int>(), read.Crop.Jpeg.Length);
                Check.SequenceEqual(Convert.FromBase64String(writtenCrop["frameBase64"]!.GetValue<string>()), read.Crop.Jpeg);
            }

            // The answer is not the answer of another request or of another operation.
            Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeResultPreviewResponse(answer, "wd-8199"));
            Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeResultAdjustResponse(answer, requestId));
        }

        Check.Equal(9, answers);
        Check.Equal(5, refusals);
        Check.Equal(1, crops);
        Check.True(statuses.SetEquals(["none", "loading", "drawing", "shown", "failed"]), "Every status has a sample.");
        foreach (var needed in new[] { "UnexpectedField", "InvalidFieldType", "UnsupportedOperation" })
        {
            Check.True(refusalResults.Contains(needed), $"A refusal of the kind {needed} has a sample.");
        }

        return Task.CompletedTask;
    }

    // The sources of the preview hold no sentence of the refusal table and no Japanese character: the sentences are the Agent's.
    public static Task TheResultPreviewSourcesHoldNoSentenceAsync()
    {
        var hello = Hello();
        foreach (var fileName in new[] { "WpdCameraAgentResultPreviewV3.cs", "WpdCameraAgentProtocolV3ResultPreview.cs" })
        {
            AssertSourceHoldsNoSentence(fileName, hello);
        }

        return Task.CompletedTask;
    }
}
