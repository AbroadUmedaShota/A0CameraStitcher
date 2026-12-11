using System.Text.Json;
using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The samples of the one-button recalibration of <c>a0.camera-agent.wpd-dual.v3</c> (#351, #439): the section <c>calibration</c> of
/// <c>index.json</c> and the files <c>calibration*</c> next to it. The C++ codec's tests read the same section and judge the same
/// samples the same way. The samples are not among <c>cases</c>, so the counts and the fixed tables of the other tests do not change.
/// The tests that build their answers in code are in <c>WpdCameraAgentProtocolV3Tests.Calibration.cs</c>.
/// </summary>
static partial class WpdCameraAgentProtocolV3Tests
{
    // The press that the fields of a request stand for, or null when they stand for none: no action, an action that is not a string, a
    // word that is not one of the nine, or a number that is not a whole number. What a request is broken in is then read from the answer.
    private static WpdV3RecalibrationPress? RecalibrationPressOfSample(JsonObject payload)
    {
        if (payload["action"] is not JsonValue word || !word.TryGetValue<string>(out var name))
        {
            return null;
        }

        var index = WpdCameraAgentProtocolV3.RecalibrationActions.ToList().IndexOf(name);
        if (index < 0)
        {
            return null;
        }

        var broken = false;
        int? Number(string field)
        {
            if (!payload.ContainsKey(field))
            {
                return null;
            }

            if (payload[field] is JsonValue value && value.TryGetValue<int>(out var number))
            {
                return number;
            }

            broken = true;
            return null;
        }

        var flow = Number("seenFlowSerial");
        var outcome = Number("seenOutcomeId");
        return broken
            ? null
            : new WpdV3RecalibrationPress { Action = (WpdV3RecalibrationAction)index, SeenFlowSerial = flow, SeenOutcomeId = outcome };
    }

    // True when the client writes the press (the fields of its action, in range, and a valid press id); it refuses to write any other.
    private static bool ClientWritesRecalibrationPress(string pressId, WpdV3RecalibrationPress? press)
    {
        if (press is null)
        {
            return false;
        }

        try
        {
            _ = WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest("wd-0990", pressId, press);
            return true;
        }
        catch (HardwareProtocolViolationException)
        {
            return false;
        }
    }

    private static void AssertCalibrationRowsAreTheSample(string id, string where, JsonNode? sample, IReadOnlyList<WpdV3Row> rows)
    {
        var expected = sample!.AsArray();
        Check.Equal(expected.Count, rows.Count);
        for (var index = 0; index < rows.Count; index++)
        {
            Check.Equal(expected[index]!["kind"]!.GetValue<string>(), rows[index].Kind);
            Check.Equal(expected[index]!["text"]!.GetValue<string>(), rows[index].Text);
        }

        Check.True(rows.Count <= WpdCameraAgentProtocolV3.MaximumCalibrationRows, $"{id}: {where} has at most 16 rows.");
    }

    // The read answer, field for field the sample: nothing is made, judged or reordered on this side.
    private static void AssertCalibrationIsTheSample(string id, JsonObject sample, WpdV3Calibration read)
    {
        Check.Equal(sample["phase"]!.GetValue<string>(), WpdCameraAgentProtocolV3.CalibrationPhases[(int)read.Phase]);
        Check.Equal(sample["flowSerial"]!.GetValue<int>(), read.FlowSerial);
        AssertCalibrationRowsAreTheSample(id, "entryRows", sample["entryRows"], read.EntryRows);
        AssertCalibrationRowsAreTheSample(id, "rows", sample["rows"], read.Rows);
        Check.Equal(sample["busy"]!.GetValue<bool>(), read.Busy);

        var choices = sample["choices"]!.AsArray();
        Check.Equal(choices.Count, read.Choices.Count);
        for (var index = 0; index < choices.Count; index++)
        {
            var written = choices[index]!;
            var choice = read.Choices[index];
            Check.Equal(written["action"]!.GetValue<string>(), WpdCameraAgentProtocolV3.RecalibrationActions[(int)choice.Action]);
            Check.Equal(written["label"]!.GetValue<string>(), choice.Label);
            Check.Equal(written["enabled"]!.GetValue<bool>(), choice.Enabled);
            Check.Equal(written["reason"]!.GetValue<string>(), choice.Reason);
            Check.Equal(written["safe"]!.GetValue<bool>(), choice.Safe);
        }

        if (sample["outcome"] is not JsonObject outcome)
        {
            Check.True(read.Outcome is null, $"{id}: no outcome is made up.");
        }
        else
        {
            var outcomeRead = read.Outcome!;
            Check.Equal(outcome["outcomeId"]!.GetValue<int>(), outcomeRead.OutcomeId);
            Check.Equal(outcome["verdict"]!.GetValue<string>(), WpdCameraAgentProtocolV3.OutcomeVerdicts[(int)outcomeRead.Verdict]);
            Check.Equal(outcome["unverifiedKind"]!.GetValue<string>(), WpdCameraAgentProtocolV3.UnverifiedKinds[(int)outcomeRead.UnverifiedKind]);
            Check.Equal(outcome["runId"]!.GetValue<string>(), outcomeRead.RunId);
            var images = outcome["images"]!.AsArray();
            Check.Equal(images.Count, outcomeRead.Images.Count);
            for (var index = 0; index < images.Count; index++)
            {
                Check.Equal(images[index]!["part"]!.GetValue<string>(), WpdCameraAgentProtocolV3.OutcomeImageParts[(int)outcomeRead.Images[index].Part]);
                Check.Equal(images[index]!["sha256"]!.GetValue<string>(), outcomeRead.Images[index].Sha256);
                Check.Equal(images[index]!["bytes"]!.GetValue<int>(), outcomeRead.Images[index].Bytes);
            }

            if (outcome["seamColumns"] is not JsonObject columns)
            {
                Check.True(outcomeRead.SeamColumns is null, $"{id}: no seam columns are made up.");
            }
            else
            {
                Check.Equal(columns["newPx"]!.GetValue<int>(), outcomeRead.SeamColumns!.NewPx);
                Check.Equal(columns["previousPx"]?.GetValue<int>(), outcomeRead.SeamColumns.PreviousPx);
            }
        }

        var inForce = sample["inForce"]!.AsObject();
        Check.Equal(inForce["sequence"]?.GetValue<int>(), read.InForce.Sequence);
        Check.Equal(inForce["mark"]!.GetValue<string>(), WpdCameraAgentProtocolV3.InForceMarks[(int)read.InForce.Mark]);
        Check.Equal(inForce["chip"]!.GetValue<string>(), read.InForce.Chip);
        AssertCalibrationRowsAreTheSample(id, "inForce.rows", inForce["rows"], read.InForce.Rows);

        if (sample["suggest"] is not JsonObject suggest)
        {
            Check.True(read.Suggest is null, $"{id}: no suggestion is made up.");
        }
        else
        {
            AssertCalibrationRowsAreTheSample(id, "suggest.rows", suggest["rows"], read.Suggest!.Rows);
        }
    }

    // The section `calibration` of the index: the tables, then every sample read (the answers) or written and read (the presses) by the
    // codec. An Agent without the recalibration refuses the operation as unknown and the press as an unknown press. Both ends read the
    // same section: the C++ codec's tests judge the same samples.
    public static Task CalibrationSamplesAreReadAndWrittenAsync()
    {
        using var document = JsonDocument.Parse(Read("index.json"));
        var section = document.RootElement.GetProperty("calibration");
        Check.Equal(WpdCameraAgentProtocolV3.Operations.Calibration, section.GetProperty("operation").GetString()!);
        Check.Equal(WpdCameraAgentProtocolV3.ResultCodes.Calibration, section.GetProperty("resultCode").GetString()!);
        Check.Equal(WpdCameraAgentProtocolV3.PressNames.Recalibration, section.GetProperty("press").GetString()!);
        Check.SequenceEqual(WpdCameraAgentProtocolV3.CalibrationPhases, IndexList(section, "phases"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.RecalibrationActions, IndexList(section, "actions"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.OutcomeVerdicts, IndexList(section, "verdicts"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.UnverifiedKinds, IndexList(section, "unverifiedKinds"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.OutcomeImageParts, IndexList(section, "imageParts"));
        Check.SequenceEqual(WpdCameraAgentProtocolV3.InForceMarks, IndexList(section, "marks"));
        var ownCodes = WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.Recalibration];
        Check.SequenceEqual(ownCodes, IndexList(section, "pressNotAllowedCodes"));
        AssertEnumFollows<WpdV3CalibrationPhase>(IndexList(section, "phases"));
        AssertEnumFollows<WpdV3RecalibrationAction>(IndexList(section, "actions"));
        var limits = section.GetProperty("limits");
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCalibrationRows, limits.GetProperty("maxRows").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCalibrationChoices, limits.GetProperty("maxChoices").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumOutcomeImages, limits.GetProperty("maxImages").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumInForceSequence, limits.GetProperty("maxSequence").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumCounter, limits.GetProperty("maxCounter").GetInt32());
        Check.Equal(WpdCameraAgentProtocolV3.MaximumTextBytes, limits.GetProperty("maxTextBytes").GetInt32());

        // The fixed tables and the counts of the cases are the ones before.
        Check.False(LoadCases().Any(sample => sample.Id.StartsWith("calibration", StringComparison.Ordinal)),
            "The calibration samples are not among the counted cases.");
        Check.False(IndexList(document.RootElement, "presses").Contains(WpdCameraAgentProtocolV3.PressNames.Recalibration),
            "The press table of hello does not hold Recalibration.");
        Check.False(Read("hello.response.json").Contains("alibration", StringComparison.Ordinal), "hello does not name the recalibration.");

        // Every calibration file of the folder is listed once, and every listed file is there.
        var listed = new SortedSet<string>(StringComparer.Ordinal);
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            listed.Add(item.GetProperty("request").GetString()!);
            listed.Add(item.GetProperty("response").GetString()!);
        }

        var inFolder = new SortedSet<string>(
            Directory.EnumerateFiles(FixtureDirectory, "calibration*").Select(path => Path.GetFileName(path)!), StringComparer.Ordinal);
        Check.SequenceEqual(inFolder, listed);

        var hello = Hello();
        var ids = new HashSet<string>();
        var phases = new HashSet<string>();
        var verdicts = new HashSet<string>();
        var marks = new HashSet<string>();
        var acceptedActions = new HashSet<string>();
        var codes = new HashSet<string>();
        var refusalResults = new HashSet<string>();
        int states = 0, invalid = 0, readRefusals = 0, pressAccepts = 0, pressRefusals = 0;
        foreach (var item in section.GetProperty("cases").EnumerateArray())
        {
            var id = item.GetProperty("id").GetString()!;
            Check.True(ids.Add(id), $"{id}: the id of a sample is its own.");
            var kind = item.GetProperty("kind").GetString()!;
            var resultCode = item.GetProperty("resultCode").GetString()!;
            var requestFile = item.GetProperty("request").GetString()!;
            var responseFile = item.GetProperty("response").GetString()!;
            var requestId = RequestIdOf(requestFile);
            var answer = Read(responseFile);
            Check.Equal(requestId, Node(responseFile)["requestId"]!.GetValue<string>());

            if (item.GetProperty("operation").GetString() == "calibration")
            {
                // The operation has no field: the request is the one the client writes, and a request with a field is not.
                if (id == "calibration-extra-field")
                {
                    Check.False(Compact(Read(requestFile)).Contains("\"payload\":{}", StringComparison.Ordinal), "The extra field is in the request.");
                }
                else
                {
                    Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateCalibrationRequest(requestId));
                }

                if (kind == "invalid")
                {
                    // An answer that breaks one rule is a violation: nothing of it is handed on.
                    Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeCalibrationResponse(answer, requestId));
                    invalid++;
                    continue;
                }

                var reply = WpdCameraAgentProtocolV3Codec.DeserializeCalibrationResponse(answer, requestId);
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
                var calibration = reply.Value!;
                AssertCalibrationIsTheSample(id, Node(responseFile)["payload"]!.AsObject(), calibration);
                Check.Equal(item.GetProperty("phase").GetString()!, WpdCameraAgentProtocolV3.CalibrationPhases[(int)calibration.Phase]);
                Check.Equal(item.GetProperty("mark").GetString()!, WpdCameraAgentProtocolV3.InForceMarks[(int)calibration.InForce.Mark]);
                phases.Add(WpdCameraAgentProtocolV3.CalibrationPhases[(int)calibration.Phase]);
                marks.Add(WpdCameraAgentProtocolV3.InForceMarks[(int)calibration.InForce.Mark]);
                if (calibration.Outcome is { } outcome)
                {
                    var verdict = WpdCameraAgentProtocolV3.OutcomeVerdicts[(int)outcome.Verdict];
                    Check.Equal(item.GetProperty("verdict").GetString()!, verdict);
                    verdicts.Add(verdict);
                }
                else
                {
                    Check.False(item.TryGetProperty("verdict", out _), $"{id}: a sample without an outcome names no verdict.");
                }

                // The answer is not the answer of another request or of another operation.
                Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeCalibrationResponse(answer, "wd-0990"));
                Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(answer, requestId));
                continue;
            }

            // A press. A request that the client can write is written byte for byte; one that it refuses to write (the fields of no action)
            // is read from the other end: the answer is a refusal of the form of the request.
            var payload = Node(requestFile)["payload"]!.AsObject();
            var pressId = payload["pressId"]!.GetValue<string>();
            var press = RecalibrationPressOfSample(payload);
            var written = ClientWritesRecalibrationPress(pressId, press);
            var sent = new WpdV3PressResult
            {
                Press = WpdV3Press.Recalibration,
                PressId = written ? pressId : new string('d', 32),
                Recalibration = written ? press : WpdRecalibrationPresses.Open(),
            };
            if (written)
            {
                Check.Equal(Compact(Read(requestFile)), WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest(requestId, pressId, press!));
            }
            else
            {
                Check.True(kind == "refuse" && resultCode is "UnexpectedField" or "InvalidFieldType" or "UnknownPress" or "InvalidPressId",
                    $"{id}: a request that the client does not write is refused by its form.");
                if (press is not null)
                {
                    // The client refuses the fields, or the press id, with the code that the Agent answers.
                    var idToWrite = resultCode == "InvalidPressId" ? pressId : new string('d', 32);
                    Violates(resultCode, () => WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest(requestId, idToWrite, press!));
                }
            }

            var pressReply = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(answer, requestId, sent, hello);
            Check.True(pressReply.Succeeded == (kind == "accept"), $"{id}: read as an {(kind == "accept" ? "acceptance" : "refusal")}.");
            if (kind == "accept")
            {
                pressAccepts++;
                Check.Equal(press!, pressReply.Value!.Recalibration!);
                Check.Equal(item.GetProperty("action").GetString()!, WpdCameraAgentProtocolV3.RecalibrationActions[(int)pressReply.Value.Recalibration!.Action]);
                acceptedActions.Add(item.GetProperty("action").GetString()!);
                continue;
            }

            pressRefusals++;
            refusalResults.Add(resultCode);
            Check.Equal(resultCode, pressReply.Refusal!.ResultCode);
            if (resultCode == "PressNotAllowed")
            {
                var code = item.GetProperty("code").GetString()!;
                Check.Equal(code, pressReply.Refusal.Code!);
                Check.True(ownCodes.Contains(code), $"{id}: the code is one of the seven of the press.");
                Check.True(pressReply.Refusal.Text is null, $"{id}: the refusal of the recalibration carries no sentence of the table of hello.");
                codes.Add(code);
            }
            else
            {
                Check.True(pressReply.Refusal.Code is null, $"{id}: only PressNotAllowed has a code.");
            }
        }

        Check.Equal(29, states);
        Check.Equal(15, invalid);
        Check.Equal(2, readRefusals);
        Check.Equal(9, pressAccepts);
        Check.Equal(30, pressRefusals);

        // What the samples cover: every phase, every verdict, every mark, every action and every code of the press, and a refusal of
        // every kind (the Agent's own, the form of the request, the ledger, an Agent without the recalibration).
        Check.SequenceEqual(WpdCameraAgentProtocolV3.CalibrationPhases.OrderBy(name => name, StringComparer.Ordinal), phases.OrderBy(name => name, StringComparer.Ordinal));
        Check.Equal(WpdCameraAgentProtocolV3.OutcomeVerdicts.Count, verdicts.Count);
        Check.Equal(WpdCameraAgentProtocolV3.InForceMarks.Count, marks.Count);
        Check.Equal(WpdCameraAgentProtocolV3.RecalibrationActions.Count, acceptedActions.Count);
        Check.Equal(ownCodes.Count, codes.Count);
        foreach (var needed in new[] { "UnexpectedField", "InvalidFieldType", "UnknownPress", "InvalidPressId", "PressAlreadySeen", "PressNotAllowed", "UnsupportedOperation" })
        {
            Check.True(refusalResults.Contains(needed), $"A refusal of the kind {needed} has a sample.");
        }

        // The answer of an Agent without the recalibration is read as a refusal, and the press is the press that was sent.
        var unsupported = WpdCameraAgentProtocolV3Codec.DeserializeCalibrationResponse(
            Read("calibration-unsupported.response.json"), RequestIdOf("calibration.request.json"));
        Check.False(unsupported.Succeeded, "An Agent without the recalibration refuses the read.");
        Check.Equal("UnsupportedOperation", unsupported.Refusal!.ResultCode);
        return Task.CompletedTask;
    }
}
