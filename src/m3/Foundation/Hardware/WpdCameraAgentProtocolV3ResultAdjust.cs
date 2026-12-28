using System.Text.Json;

namespace A0CameraStitcher.M3.Foundation.Hardware;

// The hand adjustment of the result screen of a0.camera-agent.wpd-dual.v3 (#445): the operation `resultAdjust` that reads whether the
// adjustment is offered for the result on the screen, what the Agent is doing, the amount entered and which buttons may be pressed, and
// the optional press `AdjustResult` with its four actions (a step, back to no hand amount, make the composite again from the saved
// photos, keep the position as the calibration, #471). The names of the operation, the press and the codes of the press are with the
// other names of the agreement in WpdCameraAgentProtocolV3.cs; the writer of the press and the reader of the answer are here.
//
// The reader makes the checks that the answer decides alone: the types, the ranges, the sentences, and the rules that tie one field of
// the answer to another (the result there or not, what an answer that is not offered or that is at work allows). Whether a press is really
// allowed now is not tied to a state: `resultAdjust` and `state` are two reads that may be made at different moments, and a press that
// the Agent refuses with one of the codes of the press is not a broken agreement.

public static partial class WpdCameraAgentProtocolV3Codec
{
    private static readonly string[] ResultAdjustStatusWords = ["idle", "remaking", "failed"];

    // ---- the press -----------------------------------------------------------------------------------

    /// <summary>The state of the hand adjustment of an Agent built with it (#445). Takes no field.</summary>
    public static string CreateResultAdjustRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV3.Operations.ResultAdjust, static _ => { });

    /// <summary>
    /// The press of the hand adjustment. Written only for a person's press. It carries the action, the run and the serial of the answer
    /// that was on the screen, and for a step a direction and a size; there is no field for an amount.
    /// </summary>
    public static string CreateAdjustResultPressRequest(string requestId, string pressId, WpdV3AdjustResultPress press)
    {
        ValidateAdjustResultPress(press);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV3.PressNames.AdjustResult);
            writer.WriteString("pressId", pressId);
            writer.WriteString("action", AdjustActionName(press.Action));
            writer.WriteString("runId", press.RunId);
            writer.WriteNumber("seenAdjustSerial", press.SeenAdjustSerial);
            if (press.Action == WpdV3ResultAdjustAction.Step)
            {
                writer.WriteString("direction", DirectionName(press.Direction!.Value));
                writer.WriteString("size", SizeName(press.Size!.Value));
            }
        });
    }

    /// <summary>
    /// The checks of an AdjustResult press before anything is written: the action is one of the four, the run has its form, the serial is
    /// not negative, a step has a direction and a size and a reset, a remake or a keep has neither. A violation is thrown with the code
    /// the Agent would refuse with.
    /// </summary>
    public static void ValidateAdjustResultPress(WpdV3AdjustResultPress press)
    {
        ArgumentNullException.ThrowIfNull(press);
        RequireAdjustResultShape(press);
    }

    private static void RequireAdjustResultShape(WpdV3AdjustResultPress press)
    {
        if (!Enum.IsDefined(press.Action))
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress, "The action of an AdjustResult press is step, reset, remake or keep.");
        }

        if (!IsValidRunId(press.RunId) || press.SeenAdjustSerial < 0)
        {
            throw Violation(
                WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType,
                "An AdjustResult press has a run of the form run-<digits>-<digits> and a serial of 0 to 2,147,483,647.");
        }

        if (press.Action == WpdV3ResultAdjustAction.Step)
        {
            if (press.Direction is null || press.Size is null)
            {
                throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnexpectedField, "A step has a direction and a size.");
            }

            if (!Enum.IsDefined(press.Direction.Value))
            {
                throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownDirection, "The direction is not in the direction table.");
            }

            if (!Enum.IsDefined(press.Size.Value))
            {
                throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownStepSize, "The step size is not in the size table.");
            }
        }
        else if (press.Direction is not null || press.Size is not null)
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnexpectedField, "A reset, a remake and a keep have no direction and no size.");
        }
    }

    private static bool AdjustResultShapeIsValid(WpdV3AdjustResultPress press)
    {
        try
        {
            RequireAdjustResultShape(press);
            return true;
        }
        catch (HardwareProtocolViolationException)
        {
            return false;
        }
    }

    private static string AdjustActionName(WpdV3ResultAdjustAction action) => action switch
    {
        WpdV3ResultAdjustAction.Step => "step",
        WpdV3ResultAdjustAction.Reset => "reset",
        WpdV3ResultAdjustAction.Remake => "remake",
        WpdV3ResultAdjustAction.Keep => "keep",
        _ => throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress, "The action of an AdjustResult press is step, reset, remake or keep."),
    };

    // The fields of the payload of an AdjustResult press, in the order they are written. The acceptance repeats them.
    private static string[] AdjustResultFieldNames(WpdV3AdjustResultPress press) =>
        press.Action == WpdV3ResultAdjustAction.Step
            ? new[] { "press", "pressId", "action", "runId", "seenAdjustSerial", "direction", "size" }
            : new[] { "press", "pressId", "action", "runId", "seenAdjustSerial" };

    // The acceptance of an AdjustResult press repeats the press: the action, the run, the serial and, for a step, the direction and the size.
    private static bool AdjustResultAnswerDiffers(Dictionary<string, JsonElement> fields, WpdV3AdjustResultPress sent)
    {
        var differs =
            !string.Equals(ReadString(fields["action"], "action"), AdjustActionName(sent.Action), StringComparison.Ordinal) ||
            !string.Equals(ReadString(fields["runId"], "runId"), sent.RunId, StringComparison.Ordinal) ||
            ReadInt(fields["seenAdjustSerial"], "seenAdjustSerial") != sent.SeenAdjustSerial;
        if (sent.Action == WpdV3ResultAdjustAction.Step)
        {
            differs |= !string.Equals(ReadString(fields["direction"], "direction"), DirectionName(sent.Direction!.Value), StringComparison.Ordinal) ||
                !string.Equals(ReadString(fields["size"], "size"), SizeName(sent.Size!.Value), StringComparison.Ordinal);
        }

        return differs;
    }

    // ---- the answer ----------------------------------------------------------------------------------

    /// <summary>
    /// Reads the answer to <c>resultAdjust</c> (#445). An Agent built without it refuses with <c>UnsupportedOperation</c>, which is
    /// returned as a refusal: the app then shows no hand adjustment on the result screen. An answer that breaks one rule is a violation,
    /// and no part of it is handed on.
    /// </summary>
    public static WpdV3Reply<WpdV3ResultAdjust> DeserializeResultAdjustResponse(string json, string requestId)
    {
        using var envelope = ParseEnvelope(json, requestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3ResultAdjust>.Refused(ReadRefusal(envelope, ResultAdjustRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.ResultAdjust);
        return WpdV3Reply<WpdV3ResultAdjust>.Accepted(ReadResultAdjust(envelope.Payload));
    }

    private static WpdV3ResultAdjust ReadResultAdjust(JsonElement element)
    {
        var fields = ReadExactObject(
            element, "runId", "revision", "available", "status", "adjustSerial", "entered", "rows", "allowed");

        // The run and the version are there together or not at all.
        var hasRun = fields["runId"].ValueKind != JsonValueKind.Null;
        if (hasRun != (fields["revision"].ValueKind != JsonValueKind.Null))
        {
            throw Violation("InvalidPayload", "The run and the version of the hand adjustment answer are there together or not at all.");
        }

        string? runId = null;
        int? revision = null;
        if (hasRun)
        {
            runId = ReadString(fields["runId"], "runId");
            if (!IsValidRunId(runId))
            {
                throw Violation("InvalidPayload", "The run ID is not run-<digits>-<digits>.");
            }

            revision = ReadInt(fields["revision"], "revision");
            if (revision is < 1 or > WpdCameraAgentProtocolV3.MaximumResultRevision)
            {
                throw Violation("InvalidPayload", "The version of the hand adjustment answer is not a whole number from 1 to 999.");
            }
        }

        var available = ReadBool(fields["available"], "available");
        var status = (WpdV3ResultAdjustStatus)ReadChoice(fields["status"], "status", ResultAdjustStatusWords);
        var adjustSerial = ReadInt(fields["adjustSerial"], "adjustSerial");
        if (adjustSerial < 0)
        {
            throw Violation("InvalidPayload", "The adjust serial is negative.");
        }

        var entered = ReadDisplayText(fields["entered"], "entered", allowEmpty: true);
        var rowElements = ReadArray(fields["rows"], "rows");
        if (rowElements.Count > WpdCameraAgentProtocolV3.MaximumCompositeRows)
        {
            throw Violation("InvalidPayload", "The hand adjustment answer has more rows than the limit.");
        }

        var rows = new List<string>(rowElements.Count);
        foreach (var rowElement in rowElements)
        {
            rows.Add(ReadDisplayText(rowElement, "rows", allowEmpty: false));
        }

        var buttons = ReadExactObject(fields["allowed"], "step", "reset", "remake", "keep");
        var allowed = new WpdV3ResultAdjustAllowed
        {
            Step = ReadBool(buttons["step"], "step"),
            Reset = ReadBool(buttons["reset"], "reset"),
            Remake = ReadBool(buttons["remake"], "remake"),
            Keep = ReadBool(buttons["keep"], "keep"),
        };
        var nothingAllowed = !allowed.Step && !allowed.Reset && !allowed.Remake && !allowed.Keep;

        // The rules that tie one field to another, the ones of CheckWpdAgentV3ResultAdjust of the Agent's own codec.
        if (!hasRun && (available || status != WpdV3ResultAdjustStatus.Idle || entered.Length > 0 || rows.Count > 0 || !nothingAllowed))
        {
            throw Violation("InvalidPayload", "A hand adjustment answer without a result offers nothing and says nothing.");
        }

        if (!available && (status != WpdV3ResultAdjustStatus.Idle || entered.Length > 0 || !nothingAllowed))
        {
            throw Violation("InvalidPayload", "A hand adjustment answer that is not available is idle, enters nothing and allows nothing.");
        }

        if (status == WpdV3ResultAdjustStatus.Remaking && !nothingAllowed)
        {
            throw Violation("InvalidPayload", "A button is allowed while the composite is made again.");
        }

        return new WpdV3ResultAdjust
        {
            RunId = runId,
            Revision = revision,
            Available = available,
            Status = status,
            AdjustSerial = adjustSerial,
            Entered = entered,
            Rows = rows,
            Allowed = allowed,
        };
    }
}
