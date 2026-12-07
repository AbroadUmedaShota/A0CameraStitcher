using System.Text.Json;

namespace A0CameraStitcher.M3.Foundation.Hardware;

// The one-button recalibration of a0.camera-agent.wpd-dual.v3 (#351, #439): the operation `calibration` that reads the state of the
// flow, and the optional press `Recalibration` that answers a choice of it. The names of the operation and of the press and the codes
// of the press are with the other names of the agreement in WpdCameraAgentProtocolV3.cs; the tables and the limits of the answer are
// here, and so are the writer of the press and the reader of the answer.
//
// The reader makes the checks that the answer decides alone: the types, the ranges, the closed sets, the rows and their limits, the
// choices of each phase (the phase and the choices are in the same answer), the outcome and the phases that have one, the condition in
// force and the suggestion. The checks that tie the answer to a state (the capture status and its purpose, the cameras that must be
// stopped, the rows of the press table, the placement) are not made: `calibration` and `state` are two reads that may be made at
// different moments, and a state that changed between them is not a broken agreement. The Agent's own tests keep those rules.

public static partial class WpdCameraAgentProtocolV3
{
    // ---- the one-button recalibration (optional, #351, #439) ----

    /// <summary>The longest list of rows of the answer: <c>entryRows</c> (1 to 16), <c>rows</c> (0 to 16), the rows of the condition in force and of the suggestion.</summary>
    public const int MaximumCalibrationRows = 16;

    /// <summary>The most choices a phase offers.</summary>
    public const int MaximumCalibrationChoices = 4;

    /// <summary>The sample and the crops.</summary>
    public const int MaximumOutcomeImages = 2;

    /// <summary>The largest revision number of the condition in force.</summary>
    public const int MaximumInForceSequence = 999_999;

    public static IReadOnlyList<string> CalibrationPhases { get; } = Array.AsReadOnly(
    [
        "idle",
        "guide",
        "capturingMat",
        "awaitingDrawing",
        "capturingDrawing",
        "computing",
        "result",
        "committing",
        "composing",
    ]);

    /// <summary>The nine actions of a choice and of the <c>Recalibration</c> press, in the order of the matching enum.</summary>
    public static IReadOnlyList<string> RecalibrationActions { get; } = Array.AsReadOnly(
    [
        "open",
        "shootMat",
        "shootDrawing",
        "abort",
        "use",
        "useUnchecked",
        "retake",
        "quit",
        "leave",
    ]);

    public static IReadOnlyList<string> OutcomeVerdicts { get; } = Array.AsReadOnly(["usable", "usableUnverified", "unusable"]);

    public static IReadOnlyList<string> UnverifiedKinds { get; } = Array.AsReadOnly(["none", "unchecked", "lineNotMet"]);

    public static IReadOnlyList<string> OutcomeImageParts { get; } = Array.AsReadOnly(["sample", "seamCrops"]);

    public static IReadOnlyList<string> InForceMarks { get; } =
        Array.AsReadOnly(["checked", "unchecked", "lineNotMet", "unknown", "notCalibrated"]);
}

public static partial class WpdCameraAgentProtocolV3Codec
{
    // ---- the press -----------------------------------------------------------------------------------

    /// <summary>
    /// A press of the recalibration. Written only for a person's press of a choice. It carries the action and, for that action, the
    /// serials of the answer that was on the screen; there is nothing a value could be written into.
    /// </summary>
    public static string CreateRecalibrationPressRequest(string requestId, string pressId, WpdV3RecalibrationPress press)
    {
        ValidateRecalibrationPress(press);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV3.PressNames.Recalibration);
            writer.WriteString("pressId", pressId);
            writer.WriteString("action", WpdCameraAgentProtocolV3.RecalibrationActions[(int)press.Action]);
            if (press.SeenFlowSerial is { } flow) writer.WriteNumber("seenFlowSerial", flow);
            if (press.SeenOutcomeId is { } outcome) writer.WriteNumber("seenOutcomeId", outcome);
        });
    }

    /// <summary>
    /// The checks of a recalibration press before anything is written: the action is one of the nine and has exactly its fields, and
    /// the serials are in range. A violation is thrown with the code the Agent would refuse with.
    /// </summary>
    public static void ValidateRecalibrationPress(WpdV3RecalibrationPress press)
    {
        ArgumentNullException.ThrowIfNull(press);
        RequireRecalibrationShape(press);
    }

    private static void RequireRecalibrationShape(WpdV3RecalibrationPress press)
    {
        var action = press.Action;
        if (!Enum.IsDefined(action))
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress, "The recalibration action is not one of the nine.");
        }

        if (RecalibrationActionNamesFlow(action) != (press.SeenFlowSerial is not null) ||
            RecalibrationActionNamesOutcome(action) != (press.SeenOutcomeId is not null))
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnexpectedField, "The recalibration press does not carry exactly the fields of its action.");
        }

        if (press.SeenFlowSerial is < 1 || press.SeenOutcomeId is < 1)
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, "A serial or an id of the recalibration press is 1 to 2,147,483,647.");
        }
    }

    private static bool RecalibrationActionNamesFlow(WpdV3RecalibrationAction action) => action != WpdV3RecalibrationAction.Open;

    private static bool RecalibrationActionNamesOutcome(WpdV3RecalibrationAction action) =>
        action is WpdV3RecalibrationAction.Use or WpdV3RecalibrationAction.UseUnchecked or
            WpdV3RecalibrationAction.Retake or WpdV3RecalibrationAction.Quit;

    // The fields of the payload of a recalibration press, in the order they are written. The acceptance repeats them.
    private static string[] RecalibrationFieldNames(WpdV3RecalibrationPress press)
    {
        var names = new List<string> { "press", "pressId", "action" };
        if (RecalibrationActionNamesFlow(press.Action)) names.Add("seenFlowSerial");
        if (RecalibrationActionNamesOutcome(press.Action)) names.Add("seenOutcomeId");
        return [.. names];
    }

    // The acceptance of a recalibration press repeats the press: the action and every field the action has.
    private static bool RecalibrationAnswerDiffers(Dictionary<string, JsonElement> fields, WpdV3RecalibrationPress sent)
    {
        var differs = ReadChoice(fields["action"], "action", WpdCameraAgentProtocolV3.RecalibrationActions) != (int)sent.Action;
        if (sent.SeenFlowSerial is { } flow)
            differs |= ReadInt(fields["seenFlowSerial"], "seenFlowSerial") != flow;
        if (sent.SeenOutcomeId is { } outcome)
            differs |= ReadInt(fields["seenOutcomeId"], "seenOutcomeId") != outcome;
        return differs;
    }

    private static bool RecalibrationShapeIsValid(WpdV3RecalibrationPress press)
    {
        try
        {
            RequireRecalibrationShape(press);
            return true;
        }
        catch (HardwareProtocolViolationException)
        {
            return false;
        }
    }

    // ---- the answer ----------------------------------------------------------------------------------

    /// <summary>
    /// Reads the answer to <c>calibration</c> (#351, #439). An Agent built without the recalibration refuses with
    /// <c>UnsupportedOperation</c>, which is returned as a refusal: the app then shows no calibration page of the Agent. The answer is
    /// checked by what it decides alone (see the top of this file); an answer that breaks one rule is a violation, and no part of it
    /// is handed on.
    /// </summary>
    public static WpdV3Reply<WpdV3Calibration> DeserializeCalibrationResponse(string json, string expectedRequestId)
    {
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3Calibration>.Refused(ReadRefusal(envelope, CommonRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.Calibration);
        return WpdV3Reply<WpdV3Calibration>.Accepted(ReadCalibration(envelope.Payload));
    }

    private static WpdV3Calibration ReadCalibration(JsonElement element)
    {
        var fields = ReadExactObject(
            element, "phase", "flowSerial", "entryRows", "rows", "busy", "choices", "outcome", "inForce", "suggest");
        var phase = (WpdV3CalibrationPhase)ReadChoice(fields["phase"], "phase", WpdCameraAgentProtocolV3.CalibrationPhases);

        var flowSerial = ReadInt(fields["flowSerial"], "flowSerial");
        if (flowSerial < 1)
        {
            throw Violation("InvalidPayload", "The serial of the flow is 1 to 2,147,483,647.");
        }

        var entryRows = ReadCalibrationRows(fields["entryRows"], "entryRows");
        var rows = ReadCalibrationRows(fields["rows"], "rows");
        if (entryRows.Count < 1 || (phase != WpdV3CalibrationPhase.Idle && rows.Count < 1))
        {
            throw Violation("InvalidPayload", "The rows of the calibration are 1 to 16 (the action zone may be empty only when idle).");
        }

        var busy = ReadBool(fields["busy"], "busy");

        WpdV3CalibrationOutcome? outcome = null;
        if (fields["outcome"].ValueKind != JsonValueKind.Null)
        {
            outcome = ReadCalibrationOutcome(fields["outcome"]);
        }

        // An outcome is there exactly in the phases result and committing.
        if ((outcome is not null) != (phase is WpdV3CalibrationPhase.Result or WpdV3CalibrationPhase.Committing))
        {
            throw Violation("InvalidPayload", "An outcome is there exactly in the phases result and committing.");
        }

        var choices = ReadCalibrationChoices(fields["choices"]);
        if (!choices.Select(choice => choice.Action).SequenceEqual(ExpectedCalibrationActions(phase, outcome)))
        {
            throw Violation("InvalidPayload", "The choices are not the choices of the phase, in the order of the table.");
        }

        // The progress band is shown exactly in the phases that work.
        var isBusy = phase is WpdV3CalibrationPhase.CapturingMat or WpdV3CalibrationPhase.CapturingDrawing or
            WpdV3CalibrationPhase.Computing or WpdV3CalibrationPhase.Committing or WpdV3CalibrationPhase.Composing;
        if (busy != isBusy)
        {
            throw Violation("InvalidPayload", "The busy band is shown exactly in the phases that work.");
        }

        var inForce = ReadCalibrationInForce(fields["inForce"]);

        WpdV3CalibrationSuggest? suggest = null;
        if (fields["suggest"].ValueKind != JsonValueKind.Null)
        {
            // A suggestion is there in idle only, and has 1 to 16 rows.
            var suggestFields = ReadExactObject(fields["suggest"], "rows");
            var suggestRows = ReadCalibrationRows(suggestFields["rows"], "rows");
            if (phase != WpdV3CalibrationPhase.Idle || suggestRows.Count < 1)
            {
                throw Violation("InvalidPayload", "A suggestion is there in idle only and has 1 to 16 rows.");
            }

            suggest = new WpdV3CalibrationSuggest { Rows = suggestRows };
        }

        return new WpdV3Calibration
        {
            Phase = phase,
            FlowSerial = flowSerial,
            EntryRows = entryRows,
            Rows = rows,
            Busy = busy,
            Choices = choices,
            Outcome = outcome,
            InForce = inForce,
            Suggest = suggest,
        };
    }

    // The rows of the answer: at most 16, each a kind and a sentence of the display (no camera alias).
    private static List<WpdV3Row> ReadCalibrationRows(JsonElement element, string name)
    {
        var elements = ReadArray(element, name);
        if (elements.Count > WpdCameraAgentProtocolV3.MaximumCalibrationRows)
        {
            throw Violation("InvalidPayload", "A list of rows of the calibration has more rows than the agreed limit.");
        }

        return ReadRows(element, name, allowAlias: false);
    }

    // The choices of each phase, in their order. In result they follow the verdict of the outcome. A phase that works offers none,
    // except computing, which can be asked to stop.
    private static WpdV3RecalibrationAction[] ExpectedCalibrationActions(WpdV3CalibrationPhase phase, WpdV3CalibrationOutcome? outcome) =>
        phase switch
        {
            WpdV3CalibrationPhase.Idle => [WpdV3RecalibrationAction.Open],
            WpdV3CalibrationPhase.Guide => [WpdV3RecalibrationAction.ShootMat, WpdV3RecalibrationAction.Leave],
            WpdV3CalibrationPhase.AwaitingDrawing => [WpdV3RecalibrationAction.ShootDrawing, WpdV3RecalibrationAction.Leave],
            WpdV3CalibrationPhase.Computing => [WpdV3RecalibrationAction.Abort],
            WpdV3CalibrationPhase.Result => outcome?.Verdict switch
            {
                WpdV3OutcomeVerdict.Usable =>
                    [WpdV3RecalibrationAction.Use, WpdV3RecalibrationAction.Retake, WpdV3RecalibrationAction.Quit],
                WpdV3OutcomeVerdict.UsableUnverified =>
                    [WpdV3RecalibrationAction.UseUnchecked, WpdV3RecalibrationAction.Retake, WpdV3RecalibrationAction.Quit],
                WpdV3OutcomeVerdict.Unusable => [WpdV3RecalibrationAction.Retake, WpdV3RecalibrationAction.Quit],
                _ => throw Violation("InvalidPayload", "The phase result has no outcome to choose from."),
            },
            _ => [],
        };

    private static List<WpdV3CalibrationChoice> ReadCalibrationChoices(JsonElement element)
    {
        var elements = ReadArray(element, "choices");
        if (elements.Count > WpdCameraAgentProtocolV3.MaximumCalibrationChoices)
        {
            throw Violation("InvalidPayload", "There are more calibration choices than the agreed limit.");
        }

        var choices = new List<WpdV3CalibrationChoice>(elements.Count);
        foreach (var choiceElement in elements)
        {
            var fields = ReadExactObject(choiceElement, "action", "label", "enabled", "reason", "safe");
            var action = (WpdV3RecalibrationAction)ReadChoice(fields["action"], "action", WpdCameraAgentProtocolV3.RecalibrationActions);
            var label = ReadDisplayText(fields["label"], "label", allowEmpty: false);
            var enabled = ReadBool(fields["enabled"], "enabled");
            var reason = ReadDisplayText(fields["reason"], "reason", allowEmpty: true);
            var safe = ReadBool(fields["safe"], "safe");

            // A choice that cannot be pressed says why; only four of them can be refused; only quit is safe.
            var canBeRefused = action is WpdV3RecalibrationAction.Open or WpdV3RecalibrationAction.ShootMat or
                WpdV3RecalibrationAction.ShootDrawing or WpdV3RecalibrationAction.Abort;
            if (enabled == (reason.Length > 0) || (!enabled && !canBeRefused) || (safe && action != WpdV3RecalibrationAction.Quit))
            {
                throw Violation("InvalidPayload", "A calibration choice has a reason exactly when it is not enabled, and only some choices can be refused or safe.");
            }

            choices.Add(new WpdV3CalibrationChoice
            {
                Action = action,
                Label = label,
                Enabled = enabled,
                Reason = reason,
                Safe = safe,
            });
        }

        return choices;
    }

    // The shape of the outcome.
    private static WpdV3CalibrationOutcome ReadCalibrationOutcome(JsonElement element)
    {
        var fields = ReadExactObject(element, "outcomeId", "verdict", "unverifiedKind", "runId", "images", "seamColumns");
        var outcomeId = ReadInt(fields["outcomeId"], "outcomeId");
        if (outcomeId < 1)
        {
            throw Violation("InvalidPayload", "The id of an outcome is 1 to 2,147,483,647.");
        }

        var verdict = (WpdV3OutcomeVerdict)ReadChoice(fields["verdict"], "verdict", WpdCameraAgentProtocolV3.OutcomeVerdicts);
        var kind = (WpdV3UnverifiedKind)ReadChoice(fields["unverifiedKind"], "unverifiedKind", WpdCameraAgentProtocolV3.UnverifiedKinds);
        if ((verdict == WpdV3OutcomeVerdict.UsableUnverified) != (kind != WpdV3UnverifiedKind.None))
        {
            throw Violation("InvalidPayload", "The kind of a verdict that is not verified is unchecked or lineNotMet, and none for every other verdict.");
        }

        var runId = ReadString(fields["runId"], "runId");
        if (!IsValidRunId(runId))
        {
            throw Violation("InvalidPayload", "The run ID is not run-<digits>-<digits>.");
        }

        var imageElements = ReadArray(fields["images"], "images");
        if (imageElements.Count > WpdCameraAgentProtocolV3.MaximumOutcomeImages)
        {
            throw Violation("InvalidPayload", "There are more outcome images than the agreed limit.");
        }

        var images = new List<WpdV3OutcomeImage>(imageElements.Count);
        foreach (var imageElement in imageElements)
        {
            var imageFields = ReadExactObject(imageElement, "part", "sha256", "bytes");
            var part = (WpdV3OutcomePart)ReadChoice(imageFields["part"], "part", WpdCameraAgentProtocolV3.OutcomeImageParts);
            var digest = ReadString(imageFields["sha256"], "sha256");
            var bytes = ReadInt(imageFields["bytes"], "bytes");
            if (!IsValidSha256(digest) || bytes < 1 || images.Any(existing => existing.Part == part))
            {
                throw Violation("InvalidPayload", "An outcome image has a digest of 64 hex digits, a positive size, and a part that is not listed twice.");
            }

            images.Add(new WpdV3OutcomeImage { Part = part, Sha256 = digest, Bytes = bytes });
        }

        WpdV3SeamColumns? seamColumns = null;
        if (fields["seamColumns"].ValueKind != JsonValueKind.Null)
        {
            var seamFields = ReadExactObject(fields["seamColumns"], "newPx", "previousPx");
            var newPx = ReadInt(seamFields["newPx"], "newPx");
            int? previousPx = seamFields["previousPx"].ValueKind == JsonValueKind.Null ? null : ReadInt(seamFields["previousPx"], "previousPx");
            if (newPx < 0 || previousPx is < 0)
            {
                throw Violation("InvalidPayload", "A seam column of the outcome is negative.");
            }

            seamColumns = new WpdV3SeamColumns { NewPx = newPx, PreviousPx = previousPx };
        }

        var hasSample = images.Any(image => image.Part == WpdV3OutcomePart.Sample);
        if ((seamColumns is not null) != hasSample || (verdict != WpdV3OutcomeVerdict.Unusable && !hasSample))
        {
            throw Violation("InvalidPayload", "The seam columns are there exactly with the sample, and every verdict but unusable has a sample.");
        }

        return new WpdV3CalibrationOutcome
        {
            OutcomeId = outcomeId,
            Verdict = verdict,
            UnverifiedKind = kind,
            RunId = runId,
            Images = images,
            SeamColumns = seamColumns,
        };
    }

    // The shape of the mark of the calibration in force.
    private static WpdV3InForce ReadCalibrationInForce(JsonElement element)
    {
        var fields = ReadExactObject(element, "sequence", "mark", "chip", "rows");
        int? sequence = null;
        if (fields["sequence"].ValueKind != JsonValueKind.Null)
        {
            sequence = ReadInt(fields["sequence"], "sequence");
            if (sequence is < 1 or > WpdCameraAgentProtocolV3.MaximumInForceSequence)
            {
                throw Violation("InvalidPayload", "The sequence in force is 1 to 999,999.");
            }
        }

        var mark = (WpdV3InForceMark)ReadChoice(fields["mark"], "mark", WpdCameraAgentProtocolV3.InForceMarks);
        var chip = ReadDisplayText(fields["chip"], "chip", allowEmpty: true);
        var rows = ReadCalibrationRows(fields["rows"], "rows");
        var showsChip = mark is WpdV3InForceMark.Unchecked or WpdV3InForceMark.LineNotMet or WpdV3InForceMark.Unknown;
        if ((chip.Length > 0) != showsChip ||
            rows.Count != (showsChip ? 1 : 0) ||
            (sequence is null && mark != WpdV3InForceMark.NotCalibrated))
        {
            throw Violation("InvalidPayload", "The mark in force has a chip and one row exactly when it is not verified, and no sequence only when it is not calibrated.");
        }

        return new WpdV3InForce { Sequence = sequence, Mark = mark, Chip = chip, Rows = rows };
    }
}
