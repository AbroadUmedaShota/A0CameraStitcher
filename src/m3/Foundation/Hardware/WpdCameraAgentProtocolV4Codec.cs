using System.Globalization;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// Writes the requests and reads the answers of <c>a0.camera-agent.wpd-dual.v4</c>. Every check of the document's
/// "client verification" (1 to 26) that concerns an answer is made here, and an answer that fails one is thrown as a
/// <see cref="HardwareProtocolViolationException"/>: nothing that fails a check is handed on.
/// </summary>
/// <remarks>
/// The reader decides one thing about a version: the answer to the first <c>hello</c> is a version mismatch (code
/// <c>WpdDualProtocolRequired</c>) only when it is the previous version's own refusal of this request or a hello of
/// this version's envelope that reports another stage. Every other answer that is not valid is an invalid answer, with
/// another code. See <see cref="ReadHelloAnswer"/>.
/// </remarks>
public static partial class WpdCameraAgentProtocolV4Codec
{
    private static readonly string[] RejectedAnswerCodes =
    [
        WpdCameraAgentProtocolV4.RefusalCodes.RequestTooLarge,
        WpdCameraAgentProtocolV4.RefusalCodes.MalformedEnvelope,
        WpdCameraAgentProtocolV4.RefusalCodes.UnexpectedField,
        WpdCameraAgentProtocolV4.RefusalCodes.InvalidFieldType,
        WpdCameraAgentProtocolV4.RefusalCodes.ProtocolRequired,
        WpdCameraAgentProtocolV4.RefusalCodes.InvalidRequestId,
    ];

    private static readonly string[] CommonRefusalCodes =
    [
        WpdCameraAgentProtocolV4.RefusalCodes.RequestTooLarge,
        WpdCameraAgentProtocolV4.RefusalCodes.MalformedEnvelope,
        WpdCameraAgentProtocolV4.RefusalCodes.UnexpectedField,
        WpdCameraAgentProtocolV4.RefusalCodes.InvalidFieldType,
        WpdCameraAgentProtocolV4.RefusalCodes.ProtocolRequired,
        WpdCameraAgentProtocolV4.RefusalCodes.InvalidRequestId,
        WpdCameraAgentProtocolV4.RefusalCodes.UnsupportedOperation,
        WpdCameraAgentProtocolV4.RefusalCodes.AgentFailure,
    ];

    private static readonly string[] PressRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV4.RefusalCodes.UnknownPress,
        WpdCameraAgentProtocolV4.RefusalCodes.InvalidPressId,
        WpdCameraAgentProtocolV4.RefusalCodes.UnknownCameraAlias,
        WpdCameraAgentProtocolV4.RefusalCodes.UnknownDirection,
        WpdCameraAgentProtocolV4.RefusalCodes.UnknownStepSize,
        WpdCameraAgentProtocolV4.RefusalCodes.PressAlreadySeen,
        WpdCameraAgentProtocolV4.RefusalCodes.PressIdTableFull,
        WpdCameraAgentProtocolV4.RefusalCodes.CameraNotMovable,
        WpdCameraAgentProtocolV4.RefusalCodes.PressNotAllowed,
    ];

    private static readonly string[] FrameRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV4.RefusalCodes.UnknownCameraAlias,
        WpdCameraAgentProtocolV4.RefusalCodes.FrameUnavailable,
        WpdCameraAgentProtocolV4.RefusalCodes.FrameTooLarge,
    ];

    private static readonly string[] CompositeFrameRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV4.RefusalCodes.CompositeFrameUnavailable,
        WpdCameraAgentProtocolV4.RefusalCodes.CompositeFrameTooLarge,
    ];

    private static readonly string[] EnvelopeFields =
        ["schemaVersion", "simulation", "marker", "requestId", "success", "resultCode", "payload"];

    // Words the Agent must never put in a text: a path, a device identifier, a serial digest or the word for a
    // serial number, a PC name marker, a date or a time. The same pattern as the earlier versions, applied to every
    // sentence field of this version; the tests of the codecs run the same samples through it.
    [GeneratedRegex(
        @"\\|//|/Users/|/home/|usb#|vid_|serial|desktop-|[A-Za-z]:/|[0-9A-Fa-f]{32}|[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}|\d{4}[-/]\d{1,2}[-/]\d{1,2}|\d{4}\u5e74|\d{1,2}:\d{2}",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex ForbiddenTextPattern();

    // The form of a run ID, in a sentence. The run ID sits in a structural field only.
    [GeneratedRegex(@"run-\d+-\d+", RegexOptions.CultureInvariant)]
    private static partial Regex RunIdInTextPattern();

    [GeneratedRegex(@"CAM-[A-Za-z]", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex CamAliasPattern();

    [GeneratedRegex(@"\Arun-[0-9]{1,13}-[0-9]{1,10}\z", RegexOptions.CultureInvariant)]
    private static partial Regex RunIdPattern();

    [GeneratedRegex(@"\A[0-9a-fA-F]{64}\z", RegexOptions.CultureInvariant)]
    private static partial Regex Sha256Pattern();

    [GeneratedRegex(@"\A[A-Za-z-]{1,32}\z", RegexOptions.CultureInvariant)]
    private static partial Regex ToleranceSourcePattern();

    [GeneratedRegex(@"\A[a-z0-9-]{0,64}\z", RegexOptions.CultureInvariant)]
    private static partial Regex LastResortPattern();

    [GeneratedRegex(@"\A(?:0|[1-9][0-9]{0,8})(?:\.[0-9]{1,6})?\z", RegexOptions.CultureInvariant)]
    private static partial Regex MeasurePattern();

    [GeneratedRegex(@"\A(?:0|[1-9][0-9]*)\z", RegexOptions.CultureInvariant)]
    private static partial Regex IntegerPattern();

    // ---- requests ---------------------------------------------------------------------------------

    public static string CreateHelloRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV4.Operations.Hello, static _ => { });

    public static string CreateStateRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV4.Operations.State, static _ => { });

    public static string CreateCompositeFrameRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV4.Operations.CompositeFrame, static _ => { });

    /// <summary>StartLive or StopLive. The other presses are written by the call of their own name.</summary>
    public static string CreatePressRequest(string requestId, WpdV4Press press, string pressId)
    {
        var name = PressName(press);
        if (press is not (WpdV4Press.StartLive or WpdV4Press.StopLive))
        {
            throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.UnexpectedField, "This press carries more fields than this call writes.");
        }

        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV4.Operations.Press, writer =>
        {
            writer.WriteString("press", name);
            writer.WriteString("pressId", pressId);
        });
    }

    /// <summary>
    /// A hand step of one camera. Only an alias that <c>hello</c> lists as movable is written; the reference
    /// camera and an alias the Agent did not list are refused here, before anything reaches the wire.
    /// </summary>
    public static string CreateStepPositionRequest(
        string requestId,
        string pressId,
        string cameraAlias,
        WpdV4StepDirection direction,
        WpdV4StepSize size,
        int seenSerial,
        WpdV4HelloResult hello)
    {
        ValidateStepPosition(cameraAlias, direction, size, seenSerial, hello);
        RequirePressId(pressId);
        var directionName = DirectionName(direction);
        var sizeName = SizeName(size);
        return Serialize(requestId, WpdCameraAgentProtocolV4.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV4.PressNames.StepPosition);
            writer.WriteString("pressId", pressId);
            writer.WriteString("cameraAlias", cameraAlias);
            writer.WriteString("direction", directionName);
            writer.WriteString("size", sizeName);
            writer.WriteNumber("seenSerial", seenSerial);
        });
    }

    /// <summary>
    /// A pair capture. <paramref name="seenSerial"/> is the placement serial of the composite picture that was on
    /// the screen when the person pressed; the Agent takes the press only when it equals the serial of the moment.
    /// </summary>
    public static string CreateCapturePairRequest(string requestId, string pressId, int seenSerial)
    {
        ValidateSeenSerial(seenSerial);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV4.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV4.PressNames.CapturePair);
            writer.WriteString("pressId", pressId);
            writer.WriteNumber("seenSerial", seenSerial);
        });
    }

    /// <summary>The return to the position before the first hand step. <paramref name="seenSerial"/> is read as a hand step reads it.</summary>
    public static string CreateReturnToAutomaticRequest(string requestId, string pressId, int seenSerial)
    {
        ValidateSeenSerial(seenSerial);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV4.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV4.PressNames.ReturnToAutomatic);
            writer.WriteString("pressId", pressId);
            writer.WriteNumber("seenSerial", seenSerial);
        });
    }

    /// <summary>
    /// The release of one hold. <paramref name="seenHoldSerial"/> is the <c>holdSerial</c> of the row of the hold
    /// that was on the screen. It is written only when a person pressed the button of that row.
    /// </summary>
    public static string CreateReleaseCameraHoldRequest(string requestId, string pressId, int seenHoldSerial)
    {
        ValidateSeenToken(seenHoldSerial, "The serial of the hold on the screen is 1 to 2,147,483,647.");
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV4.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV4.PressNames.ReleaseCameraHold);
            writer.WriteString("pressId", pressId);
            writer.WriteNumber("seenHoldSerial", seenHoldSerial);
        });
    }

    /// <summary>
    /// The approval of the capture settings that were read. <paramref name="seenSettingsSerial"/> is the
    /// <c>settingsSerial</c> that was on the screen. It is written only when a person pressed the button.
    /// </summary>
    public static string CreateApproveCaptureSettingsRequest(string requestId, string pressId, int seenSettingsSerial)
    {
        ValidateSeenToken(seenSettingsSerial, "The serial of the settings on the screen is 1 to 2,147,483,647.");
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV4.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV4.PressNames.ApproveCaptureSettings);
            writer.WriteString("pressId", pressId);
            writer.WriteNumber("seenSettingsSerial", seenSettingsSerial);
        });
    }

    /// <summary>
    /// The start of the calibration flow. It carries no serial: the flow is idle when it is pressed.
    /// </summary>
    public static string CreateRecalibrationOpenRequest(string requestId, string pressId)
    {
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV4.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV4.PressNames.RecalibrationOpen);
            writer.WriteString("pressId", pressId);
        });
    }

    /// <summary>
    /// One of the two shots of the flow. <paramref name="seenFlowSerial"/> is the <c>flowSerial</c> that was on the
    /// screen; the Agent takes the press only when it equals the serial of the moment.
    /// </summary>
    public static string CreateRecalibrationShootRequest(string requestId, string pressId, WpdV4Shot shot, int seenFlowSerial)
    {
        var shotName = ShotName(shot);
        ValidateSeenToken(seenFlowSerial, FlowSerialMessage);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV4.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV4.PressNames.RecalibrationShoot);
            writer.WriteString("pressId", pressId);
            writer.WriteString("shot", shotName);
            writer.WriteNumber("seenFlowSerial", seenFlowSerial);
        });
    }

    /// <summary>The request to stop the computation at the end of the step it is in.</summary>
    public static string CreateRecalibrationAbortRequest(string requestId, string pressId, int seenFlowSerial)
    {
        ValidateSeenToken(seenFlowSerial, FlowSerialMessage);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV4.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV4.PressNames.RecalibrationAbort);
            writer.WriteString("pressId", pressId);
            writer.WriteNumber("seenFlowSerial", seenFlowSerial);
        });
    }

    /// <summary>
    /// The decision of a person about the outcome that was on the screen. <paramref name="seenFlowSerial"/> and
    /// <paramref name="seenOutcomeId"/> are the serial of the flow and the id of the outcome that were on the screen.
    /// </summary>
    public static string CreateRecalibrationDecideRequest(
        string requestId,
        string pressId,
        WpdV4Decision decision,
        int seenFlowSerial,
        int seenOutcomeId)
    {
        var decisionName = DecisionName(decision);
        ValidateSeenToken(seenFlowSerial, FlowSerialMessage);
        ValidateSeenToken(seenOutcomeId, OutcomeIdMessage);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV4.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV4.PressNames.RecalibrationDecide);
            writer.WriteString("pressId", pressId);
            writer.WriteString("decision", decisionName);
            writer.WriteNumber("seenFlowSerial", seenFlowSerial);
            writer.WriteNumber("seenOutcomeId", seenOutcomeId);
        });
    }

    /// <summary>The leaving of the flow from the guide or from the wait for the drawing.</summary>
    public static string CreateRecalibrationLeaveRequest(string requestId, string pressId, int seenFlowSerial)
    {
        ValidateSeenToken(seenFlowSerial, FlowSerialMessage);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV4.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV4.PressNames.RecalibrationLeave);
            writer.WriteString("pressId", pressId);
            writer.WriteNumber("seenFlowSerial", seenFlowSerial);
        });
    }

    /// <summary>The message of a flow serial that is not 1 to 2,147,483,647.</summary>
    public const string FlowSerialMessage = "The serial of the flow on the screen is 1 to 2,147,483,647.";

    /// <summary>The message of an outcome id that is not 1 to 2,147,483,647.</summary>
    public const string OutcomeIdMessage = "The id of the outcome on the screen is 1 to 2,147,483,647.";

    /// <summary>
    /// The checks of a hand step before anything is written: the alias is one the Agent registered and lists as
    /// movable, the direction and the size are in the tables, and the serial is not negative. A violation is thrown
    /// with the code the Agent would refuse with. The client calls this before it makes a press ID, so that a step
    /// that is not sent does not use one.
    /// </summary>
    public static void ValidateStepPosition(
        string cameraAlias,
        WpdV4StepDirection direction,
        WpdV4StepSize size,
        int seenSerial,
        WpdV4HelloResult hello)
    {
        ArgumentNullException.ThrowIfNull(hello);
        if (!IsValidAlias(cameraAlias) || !hello.Cameras.Contains(cameraAlias, StringComparer.Ordinal))
        {
            throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.UnknownCameraAlias, "The camera alias is not one the Agent registered.");
        }

        if (!hello.MovableCameras.Contains(cameraAlias, StringComparer.Ordinal))
        {
            throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.CameraNotMovable, "The camera is not one the Agent lists as movable.");
        }

        _ = DirectionName(direction);
        _ = SizeName(size);
        ValidateSeenSerial(seenSerial);
    }

    /// <summary>The serial of the picture on the screen is not negative.</summary>
    public static void ValidateSeenSerial(int seenSerial)
    {
        if (seenSerial < 0)
        {
            throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.InvalidFieldType, "The serial of the picture on the screen is not negative.");
        }
    }

    /// <summary>A hold serial or a settings serial that was on the screen: 1 to 2,147,483,647. 0 is the serial of "nothing read".</summary>
    public static void ValidateSeenToken(int seenToken, string message)
    {
        if (seenToken < 1)
        {
            throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.InvalidFieldType, message);
        }
    }

    /// <summary>The checks of a shot press before anything is written: the shot is in the table, the serial is 1 or more.</summary>
    public static void ValidateRecalibrationShoot(WpdV4Shot shot, int seenFlowSerial)
    {
        _ = ShotName(shot);
        ValidateSeenToken(seenFlowSerial, FlowSerialMessage);
    }

    /// <summary>The checks of a decision press before anything is written: the decision is in the table, the serials are 1 or more.</summary>
    public static void ValidateRecalibrationDecide(WpdV4Decision decision, int seenFlowSerial, int seenOutcomeId)
    {
        _ = DecisionName(decision);
        ValidateSeenToken(seenFlowSerial, FlowSerialMessage);
        ValidateSeenToken(seenOutcomeId, OutcomeIdMessage);
    }

    public static string CreateFrameRequest(
        string requestId,
        string cameraAlias,
        IReadOnlyList<string> registeredAliases)
    {
        ArgumentNullException.ThrowIfNull(registeredAliases);
        if (!IsValidAlias(cameraAlias) || !registeredAliases.Contains(cameraAlias, StringComparer.Ordinal))
        {
            // Refused before it reaches the wire: only an alias the Agent listed in hello is asked for.
            throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.UnknownCameraAlias, "The camera alias is not one the Agent registered.");
        }

        return Serialize(requestId, WpdCameraAgentProtocolV4.Operations.Frame, writer =>
            writer.WriteString("cameraAlias", cameraAlias));
    }

    /// <summary>A new press ID: a new GUID as 32 lower-case hex digits ("N" format).</summary>
    public static string NewPressId() => WpdCameraAgentProtocolCodec.NewPressId();

    /// <summary><c>CAM-</c> and one upper-case ASCII letter. Case matters.</summary>
    public static bool IsValidAlias(string? alias) => WpdCameraAgentProtocolCodec.IsValidAlias(alias);

    /// <summary>32 lower-case hex digits, not all zero.</summary>
    public static bool IsValidPressId(string? pressId) => WpdCameraAgentProtocolCodec.IsValidPressId(pressId);

    /// <summary>1 to 32 ASCII letters.</summary>
    public static bool IsValidRowKind(string? kind) =>
        kind is { Length: >= 1 and <= WpdCameraAgentProtocolV4.MaximumRowKindLength } && kind.All(char.IsAsciiLetter);

    /// <summary><c>run-</c>, digits, <c>-</c>, digits: the form of a run ID.</summary>
    public static bool IsValidRunId(string? runId) => runId is not null && RunIdPattern().IsMatch(runId);

    /// <summary>64 hex digits.</summary>
    public static bool IsValidSha256(string? digest) => digest is not null && Sha256Pattern().IsMatch(digest);

    /// <summary>True when the text has the form of a camera alias ("CAM-" and a letter, in any case).</summary>
    public static bool TextMentionsCameraAlias(string? text) => text is not null && CamAliasPattern().IsMatch(text);

    /// <summary>True when the text carries what a sentence may not: a path, an identifier, a date or time, the run ID form.</summary>
    public static bool TextCarriesForbiddenContent(string? text) =>
        text is not null && (ForbiddenTextPattern().IsMatch(text) || RunIdInTextPattern().IsMatch(text));

    // ---- responses --------------------------------------------------------------------------------

    /// <summary>
    /// Reads the answer to a <c>hello</c>. <paramref name="firstHello"/> is true while no hello was accepted: only
    /// then can the answer be a version mismatch (thrown with <c>WpdDualProtocolRequired</c>). A second hello that is
    /// the previous version's refusal, or reports another stage, is an invalid answer like any other.
    /// </summary>
    public static WpdV4Reply<WpdV4HelloResult> DeserializeHelloResponse(
        string json,
        string expectedRequestId,
        bool firstHello = true)
    {
        RequireRequestIdShape(expectedRequestId);
        if (firstHello && IsVersionMismatchAnswer(json, expectedRequestId))
        {
            throw Violation(
                WpdCameraAgentProtocolV4.RefusalCodes.ProtocolRequired,
                "The Agent is not an Agent of this version.");
        }

        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV4Reply<WpdV4HelloResult>.Refused(ReadRefusal(envelope, CommonRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV4.ResultCodes.Hello);

        var fields = ReadExactObject(envelope.Payload, "stage", "cameras", "presses", "stepPosition", "pressRefusals");
        var stage = ReadInt(fields["stage"], "stage");
        if (stage != WpdCameraAgentProtocolV4.Stage)
        {
            // Only the first hello reads another stage as a version mismatch (above); here it is a broken answer.
            throw Violation("InvalidPayload", "The Agent reports a stage this client does not speak.");
        }

        var cameras = ReadStringArray(fields["cameras"], "cameras");
        if (cameras.Count is < 1 or > WpdCameraAgentProtocolV4.MaximumCameraCount ||
            cameras.Any(alias => !IsValidAlias(alias)) ||
            cameras.Distinct(StringComparer.Ordinal).Count() != cameras.Count)
        {
            throw Violation("InvalidPayload", "The camera list is empty, too long, repeated or not made of camera aliases.");
        }

        // Check 15: the press table is the table of the document, in its order.
        var presses = ReadStringArray(fields["presses"], "presses");
        if (!presses.SequenceEqual(WpdCameraAgentProtocolV4.PressNames.Required, StringComparer.Ordinal))
        {
            throw Violation("InvalidPayload", "The press table is not the stage 4 table.");
        }

        var step = ReadExactObject(fields["stepPosition"], "cameras", "directions", "sizes");
        var movableCameras = ReadStringArray(step["cameras"], "cameras");
        if (!movableCameras.SequenceEqual(cameras.Skip(1), StringComparer.Ordinal))
        {
            throw Violation("InvalidPayload", "The movable cameras are not the cameras without the first one.");
        }

        if (!ReadStringArray(step["directions"], "directions").SequenceEqual(WpdCameraAgentProtocolV4.DirectionNames, StringComparer.Ordinal))
        {
            throw Violation("InvalidPayload", "The direction table is not the fixed table.");
        }

        var sizeElements = ReadArray(step["sizes"], "sizes");
        if (sizeElements.Count != WpdCameraAgentProtocolV4.StepSizeNames.Count)
        {
            throw Violation("InvalidPayload", "The size table is not the fixed table.");
        }

        var sizes = new List<WpdV4StepSizeText>();
        for (var index = 0; index < sizeElements.Count; index++)
        {
            var entry = ReadExactObject(sizeElements[index], "size", "text");
            if (!string.Equals(ReadString(entry["size"], "size"), WpdCameraAgentProtocolV4.StepSizeNames[index], StringComparison.Ordinal))
            {
                throw Violation("InvalidPayload", "The size table is not the fixed table.");
            }

            sizes.Add(new WpdV4StepSizeText
            {
                Size = (WpdV4StepSize)index,
                Text = ReadDisplayText(entry["text"], "text", allowEmpty: false),
            });
        }

        // Checks 2 and 15: one sentence for every code of the code list (26), in the order of the list.
        var refusalElements = ReadArray(fields["pressRefusals"], "pressRefusals");
        if (refusalElements.Count != WpdCameraAgentProtocolV4.PressNotAllowedCodes.Count)
        {
            throw Violation("InvalidPayload", "The table of refusal sentences does not hold one sentence for each code.");
        }

        var pressRefusals = new List<WpdV4PressRefusalText>(refusalElements.Count);
        for (var index = 0; index < refusalElements.Count; index++)
        {
            var entry = ReadExactObject(refusalElements[index], "code", "text");
            if (!string.Equals(ReadString(entry["code"], "code"), WpdCameraAgentProtocolV4.PressNotAllowedCodes[index], StringComparison.Ordinal))
            {
                throw Violation("InvalidPayload", "The table of refusal sentences is not in the order of the code list.");
            }

            pressRefusals.Add(new WpdV4PressRefusalText
            {
                Code = WpdCameraAgentProtocolV4.PressNotAllowedCodes[index],
                Text = ReadDisplayText(entry["text"], "text", allowEmpty: false),
            });
        }

        return WpdV4Reply<WpdV4HelloResult>.Accepted(new WpdV4HelloResult
        {
            Stage = stage,
            Cameras = cameras,
            Presses = presses,
            MovableCameras = movableCameras,
            Sizes = sizes,
            PressRefusals = pressRefusals,
        });
    }

    /// <summary>
    /// Reads the answer to a hello and says what it is: Valid, Invalid or VersionMismatch (the document's "reader
    /// of the answers"). A fault of the caller (a malformed expected request ID) is thrown as an
    /// <see cref="ArgumentException"/>, not turned into a verdict.
    /// </summary>
    public static WpdV4HelloReading ReadHelloAnswer(string json, string expectedRequestId, bool firstHello)
    {
        try
        {
            var reply = DeserializeHelloResponse(json, expectedRequestId, firstHello);
            return new WpdV4HelloReading { Verdict = WpdV4AnswerVerdict.Valid, Reply = reply };
        }
        catch (HardwareProtocolViolationException exception)
        {
            var mismatch = string.Equals(
                exception.ErrorCode, WpdCameraAgentProtocolV4.RefusalCodes.ProtocolRequired, StringComparison.Ordinal);
            return new WpdV4HelloReading
            {
                Verdict = mismatch ? WpdV4AnswerVerdict.VersionMismatch : WpdV4AnswerVerdict.Invalid,
                ErrorCode = exception.ErrorCode,
            };
        }
    }

    // The two answers, and only the two, that a first hello reads as a version mismatch: the refusal of the previous
    // version's own codec (its envelope, its fixed sentence, nothing else), and a successful hello in this version's
    // envelope whose stage is an integer other than this version's. Nothing else of a hello of another stage is read.
    private static bool IsVersionMismatchAnswer(string json, string expectedRequestId)
    {
        if (string.IsNullOrEmpty(json) ||
            Encoding.UTF8.GetByteCount(json) > WpdCameraAgentProtocolV4.MaximumResponseBytes)
        {
            return false;
        }

        try
        {
            using var document = JsonDocument.Parse(json, new JsonDocumentOptions
            {
                AllowTrailingCommas = false,
                CommentHandling = JsonCommentHandling.Disallow,
                MaxDepth = WpdCameraAgentProtocolV4.MaximumJsonDepth,
            });
            var root = document.RootElement;
            if (root.ValueKind != JsonValueKind.Object)
            {
                return false;
            }

            var fields = ReadExactObject(root, EnvelopeFields);
            if (fields["simulation"].ValueKind != JsonValueKind.False ||
                fields["success"].ValueKind is not (JsonValueKind.True or JsonValueKind.False) ||
                fields["schemaVersion"].ValueKind != JsonValueKind.String ||
                fields["marker"].ValueKind != JsonValueKind.String ||
                fields["requestId"].ValueKind != JsonValueKind.String ||
                fields["resultCode"].ValueKind != JsonValueKind.String ||
                fields["payload"].ValueKind != JsonValueKind.Object ||
                !string.Equals(fields["marker"].GetString(), WpdCameraAgentProtocolV4.Marker, StringComparison.Ordinal) ||
                !string.Equals(fields["requestId"].GetString(), expectedRequestId, StringComparison.Ordinal))
            {
                return false;
            }

            var schema = fields["schemaVersion"].GetString();
            var resultCode = fields["resultCode"].GetString();
            var success = fields["success"].GetBoolean();
            if (string.Equals(schema, WpdCameraAgentProtocolV4.PreviousSchemaVersion, StringComparison.Ordinal))
            {
                if (success ||
                    !string.Equals(resultCode, WpdCameraAgentProtocolV4.RefusalCodes.ProtocolRequired, StringComparison.Ordinal))
                {
                    return false;
                }

                var payload = ReadExactObject(fields["payload"], "detail");
                return payload["detail"].ValueKind == JsonValueKind.String &&
                    string.Equals(
                        payload["detail"].GetString(),
                        WpdCameraAgentProtocolV4.PreviousProtocolRequiredDetail,
                        StringComparison.Ordinal);
            }

            if (string.Equals(schema, WpdCameraAgentProtocolV4.SchemaVersion, StringComparison.Ordinal) &&
                success &&
                string.Equals(resultCode, WpdCameraAgentProtocolV4.ResultCodes.Hello, StringComparison.Ordinal) &&
                fields["payload"].TryGetProperty("stage", out var stageElement) &&
                IsStrictInteger(stageElement, out var reportedStage))
            {
                return reportedStage != WpdCameraAgentProtocolV4.Stage;
            }

            return false;
        }
        catch (JsonException)
        {
            return false;
        }
        catch (HardwareProtocolViolationException)
        {
            // A field that is repeated, missing or not in the envelope: not one of the two answers.
            return false;
        }
    }

    // What an answer is read against is never left empty or malformed: an expectation that is, is a fault of the
    // caller (an ArgumentException), not of the Agent, so it does not mark the Agent as breaking the agreement.
    private static void RequireRequestIdShape(string expectedRequestId)
    {
        try
        {
            DualBindingCameraAgentProtocolCodec.ValidateRequestId(expectedRequestId);
        }
        catch (HardwareProtocolViolationException exception)
        {
            throw new ArgumentException("The request ID that the answer is read against is not a request ID.", nameof(expectedRequestId), exception);
        }
    }

    // The list a state is read against is the one the Agent gave in hello: 1 to 8 camera aliases, none twice.
    private static void RequireRegisteredAliases(IReadOnlyList<string> registeredAliases)
    {
        ArgumentNullException.ThrowIfNull(registeredAliases);
        if (registeredAliases.Count is < 1 or > WpdCameraAgentProtocolV4.MaximumCameraCount ||
            registeredAliases.Any(alias => !IsValidAlias(alias)) ||
            registeredAliases.Distinct(StringComparer.Ordinal).Count() != registeredAliases.Count)
        {
            throw new ArgumentException(
                "The registered aliases are 1 to 8 camera aliases without repeats.",
                nameof(registeredAliases));
        }
    }

    public static WpdV4Reply<WpdV4StateResult> DeserializeStateResponse(
        string json,
        string expectedRequestId,
        IReadOnlyList<string> registeredAliases)
    {
        RequireRegisteredAliases(registeredAliases);
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV4Reply<WpdV4StateResult>.Refused(ReadRefusal(envelope, CommonRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV4.ResultCodes.State);
        var fields = ReadExactObject(
            envelope.Payload,
            "cameras",
            "presses",
            "composite",
            "placement",
            "level",
            "stepPosition",
            "capture",
            "holds",
            "holdsReadable",
            "settings",
            "calibration");

        var cameraElements = ReadArray(fields["cameras"], "cameras");
        if (cameraElements.Count != registeredAliases.Count)
        {
            throw Violation("InvalidPayload", "The state does not list exactly the registered cameras.");
        }

        var cameras = new List<WpdCameraStatus>(cameraElements.Count);
        for (var index = 0; index < cameraElements.Count; index++)
        {
            cameras.Add(ReadCameraStatus(cameraElements[index], registeredAliases[index]));
        }

        var pressElements = ReadArray(fields["presses"], "presses");
        if (pressElements.Count != WpdCameraAgentProtocolV4.PressNames.Required.Count)
        {
            throw Violation("InvalidPayload", "The state does not list exactly the stage 4 presses.");
        }

        var presses = new List<WpdV4PressStatus>(pressElements.Count);
        for (var index = 0; index < pressElements.Count; index++)
        {
            presses.Add(ReadPressStatus(pressElements[index], index));
        }

        var composite = ReadComposite(fields["composite"]);
        var placement = ReadPlacement(fields["placement"]);

        var levelElements = ReadArray(fields["level"], "level");
        if (levelElements.Count != registeredAliases.Count)
        {
            throw Violation("InvalidPayload", "The state does not list one level entry per registered camera.");
        }

        var level = new List<WpdV4LevelEntry>(levelElements.Count);
        for (var index = 0; index < levelElements.Count; index++)
        {
            level.Add(ReadLevelEntry(levelElements[index], registeredAliases[index]));
        }

        var stepFields = ReadExactObject(fields["stepPosition"], "cameras");
        var stepElements = ReadArray(stepFields["cameras"], "cameras");
        if (stepElements.Count != registeredAliases.Count - 1)
        {
            throw Violation("InvalidPayload", "The movable cameras are not the cameras without the first one.");
        }

        var stepCameras = new List<WpdV4StepCamera>(stepElements.Count);
        for (var index = 0; index < stepElements.Count; index++)
        {
            var entry = ReadExactObject(stepElements[index], "alias", "text");
            if (!string.Equals(ReadString(entry["alias"], "alias"), registeredAliases[index + 1], StringComparison.Ordinal))
            {
                throw Violation("InvalidPayload", "The movable cameras are not the cameras without the first one.");
            }

            stepCameras.Add(new WpdV4StepCamera
            {
                Alias = registeredAliases[index + 1],
                Text = ReadDisplayText(entry["text"], "text", allowEmpty: false),
            });
        }

        var capture = ReadCapture(fields["capture"], registeredAliases);
        var holdsReadable = ReadBool(fields["holdsReadable"], "holdsReadable");
        var holds = ReadHolds(fields["holds"], registeredAliases);
        var settings = ReadSettings(fields["settings"]);
        var calibration = ReadCalibration(fields["calibration"]);

        var state = new WpdV4StateResult
        {
            Cameras = cameras,
            Presses = presses,
            Composite = composite,
            Placement = placement,
            Level = level,
            StepCameras = stepCameras,
            Capture = capture,
            Holds = holds,
            HoldsReadable = holdsReadable,
            Settings = settings,
            Calibration = calibration,
        };
        RequireStateAgrees(state);
        return WpdV4Reply<WpdV4StateResult>.Accepted(state);
    }

    /// <summary>
    /// Reads the answer to a press. <paramref name="sent"/> is the press that was sent; the answer must repeat it.
    /// <paramref name="hello"/> is the accepted <c>hello</c>: a <c>PressNotAllowed</c> refusal is given the
    /// sentence that its table holds for the code.
    /// </summary>
    public static WpdV4Reply<WpdV4PressResult> DeserializePressResponse(
        string json,
        string expectedRequestId,
        WpdV4PressResult sent,
        WpdV4HelloResult hello)
    {
        ArgumentNullException.ThrowIfNull(sent);
        ArgumentNullException.ThrowIfNull(hello);
        RequireSentPress(sent);

        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV4Reply<WpdV4PressResult>.Refused(ReadRefusal(envelope, PressRefusalCodes, sent.Press, hello));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV4.ResultCodes.PressAccepted);
        var fields = ReadExactObject(envelope.Payload, [.. AcceptedFieldNames(sent.Press)]);
        var mismatch = !string.Equals(ReadString(fields["press"], "press"), PressName(sent.Press), StringComparison.Ordinal) ||
            !string.Equals(ReadString(fields["pressId"], "pressId"), sent.PressId, StringComparison.Ordinal);
        switch (sent.Press)
        {
            case WpdV4Press.StepPosition:
                mismatch |= !string.Equals(ReadString(fields["cameraAlias"], "cameraAlias"), sent.CameraAlias, StringComparison.Ordinal) ||
                    !string.Equals(ReadString(fields["direction"], "direction"), sent.Direction is { } direction ? DirectionName(direction) : null, StringComparison.Ordinal) ||
                    !string.Equals(ReadString(fields["size"], "size"), sent.Size is { } size ? SizeName(size) : null, StringComparison.Ordinal) ||
                    ReadInt(fields["seenSerial"], "seenSerial") != sent.SeenSerial;
                break;
            case WpdV4Press.CapturePair:
            case WpdV4Press.ReturnToAutomatic:
                mismatch |= ReadInt(fields["seenSerial"], "seenSerial") != sent.SeenSerial;
                break;
            case WpdV4Press.ReleaseCameraHold:
                mismatch |= ReadInt(fields["seenHoldSerial"], "seenHoldSerial") != sent.SeenHoldSerial;
                break;
            case WpdV4Press.ApproveCaptureSettings:
                mismatch |= ReadInt(fields["seenSettingsSerial"], "seenSettingsSerial") != sent.SeenSettingsSerial;
                break;
            case WpdV4Press.RecalibrationShoot:
                mismatch |= !string.Equals(ReadString(fields["shot"], "shot"), sent.Shot is { } shot ? ShotName(shot) : null, StringComparison.Ordinal) ||
                    ReadInt(fields["seenFlowSerial"], "seenFlowSerial") != sent.SeenFlowSerial;
                break;
            case WpdV4Press.RecalibrationAbort:
            case WpdV4Press.RecalibrationLeave:
                mismatch |= ReadInt(fields["seenFlowSerial"], "seenFlowSerial") != sent.SeenFlowSerial;
                break;
            case WpdV4Press.RecalibrationDecide:
                mismatch |= !string.Equals(ReadString(fields["decision"], "decision"), sent.Decision is { } decision ? DecisionName(decision) : null, StringComparison.Ordinal) ||
                    ReadInt(fields["seenFlowSerial"], "seenFlowSerial") != sent.SeenFlowSerial ||
                    ReadInt(fields["seenOutcomeId"], "seenOutcomeId") != sent.SeenOutcomeId;
                break;
        }

        if (mismatch)
        {
            // An acceptance that names a different press is not an acceptance of this one.
            throw Violation("InvalidPayload", "The Agent accepted a press other than the one that was sent.");
        }

        return WpdV4Reply<WpdV4PressResult>.Accepted(sent);
    }

    /// <summary>
    /// Reads the answer to a frame request. <paramref name="expectedAlias"/> is the camera that was asked for, and
    /// it is one of <paramref name="registeredAliases"/>, the list the Agent gave in <c>hello</c>; an alias that is
    /// empty or malformed, or a list that is, is a fault of the caller.
    /// </summary>
    public static WpdV4Reply<WpdFrameResult> DeserializeFrameResponse(
        string json,
        string expectedRequestId,
        string expectedAlias,
        IReadOnlyList<string> registeredAliases)
    {
        RequireRegisteredAliases(registeredAliases);
        if (!IsValidAlias(expectedAlias) || !registeredAliases.Contains(expectedAlias, StringComparer.Ordinal))
        {
            throw new ArgumentException("The camera that the frame is read against is not a registered camera.", nameof(expectedAlias));
        }

        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV4Reply<WpdFrameResult>.Refused(ReadRefusal(envelope, FrameRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV4.ResultCodes.LiveFrame);
        var fields = ReadExactObject(
            envelope.Payload, "cameraAlias", "frameNumber", "width", "height", "frameBytes", "frameBase64");

        if (!string.Equals(ReadString(fields["cameraAlias"], "cameraAlias"), expectedAlias, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The frame is not from the camera that was asked for.");
        }

        var jpeg = ReadPicture(
            fields,
            WpdCameraAgentProtocolV4.MaximumFrameBytes,
            WpdCameraAgentProtocolV4.MaximumFrameDimension,
            out var frameNumber,
            out var width,
            out var height);
        return WpdV4Reply<WpdFrameResult>.Accepted(new WpdFrameResult
        {
            CameraAlias = expectedAlias,
            FrameNumber = frameNumber,
            Width = width,
            Height = height,
            Jpeg = jpeg,
        });
    }

    public static WpdV4Reply<WpdV4CompositeFrameResult> DeserializeCompositeFrameResponse(
        string json,
        string expectedRequestId)
    {
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV4Reply<WpdV4CompositeFrameResult>.Refused(
                ReadRefusal(envelope, CompositeFrameRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV4.ResultCodes.CompositeFrame);
        var fields = ReadExactObject(
            envelope.Payload, "frameNumber", "placementSerial", "width", "height", "frameBytes", "frameBase64");
        var placementSerial = ReadInt(fields["placementSerial"], "placementSerial");
        if (placementSerial < 0)
        {
            throw Violation("InvalidPayload", "The placement serial is negative.");
        }

        var jpeg = ReadPicture(
            fields,
            WpdCameraAgentProtocolV4.MaximumCompositeFrameBytes,
            WpdCameraAgentProtocolV4.MaximumCompositeFrameDimension,
            out var frameNumber,
            out var width,
            out var height);
        return WpdV4Reply<WpdV4CompositeFrameResult>.Accepted(new WpdV4CompositeFrameResult
        {
            FrameNumber = frameNumber,
            PlacementSerial = placementSerial,
            Width = width,
            Height = height,
            Jpeg = jpeg,
        });
    }

    // What a press was sent as is checked as well: an acceptance is read against the fields that were sent, and an
    // empty or undefined one is a fault of the caller, not of the Agent.
    private static void RequireSentPress(WpdV4PressResult sent)
    {
        const string Fault = "What the press was sent as is not a press that the answer can be read against.";
        if (!IsValidPressId(sent.PressId) || !Enum.IsDefined(sent.Press))
        {
            throw new ArgumentException(Fault, nameof(sent));
        }

        var valid = sent.Press switch
        {
            WpdV4Press.StartLive or WpdV4Press.StopLive => true,
            WpdV4Press.StepPosition =>
                sent.CameraAlias is not null && IsValidAlias(sent.CameraAlias) && sent.SeenSerial is >= 0 &&
                sent.Direction is { } sentDirection && Enum.IsDefined(sentDirection) &&
                sent.Size is { } sentSize && Enum.IsDefined(sentSize),
            WpdV4Press.CapturePair or WpdV4Press.ReturnToAutomatic => sent.SeenSerial is >= 0,
            WpdV4Press.ReleaseCameraHold => sent.SeenHoldSerial is >= 1,
            WpdV4Press.ApproveCaptureSettings => sent.SeenSettingsSerial is >= 1,
            WpdV4Press.RecalibrationOpen => true,
            WpdV4Press.RecalibrationShoot =>
                sent.Shot is { } sentShot && Enum.IsDefined(sentShot) && sent.SeenFlowSerial is >= 1,
            WpdV4Press.RecalibrationAbort or WpdV4Press.RecalibrationLeave => sent.SeenFlowSerial is >= 1,
            WpdV4Press.RecalibrationDecide =>
                sent.Decision is { } sentDecision && Enum.IsDefined(sentDecision) &&
                sent.SeenFlowSerial is >= 1 && sent.SeenOutcomeId is >= 1,
            _ => false,
        };
        if (!valid)
        {
            throw new ArgumentException(Fault, nameof(sent));
        }
    }

    // The fields of the payload of an acceptance: the ones of the request, in its order.
    private static string[] AcceptedFieldNames(WpdV4Press press) => press switch
    {
        WpdV4Press.StartLive or WpdV4Press.StopLive => ["press", "pressId"],
        WpdV4Press.StepPosition => ["press", "pressId", "cameraAlias", "direction", "size", "seenSerial"],
        WpdV4Press.CapturePair or WpdV4Press.ReturnToAutomatic => ["press", "pressId", "seenSerial"],
        WpdV4Press.ReleaseCameraHold => ["press", "pressId", "seenHoldSerial"],
        WpdV4Press.ApproveCaptureSettings => ["press", "pressId", "seenSettingsSerial"],
        WpdV4Press.RecalibrationOpen => ["press", "pressId"],
        WpdV4Press.RecalibrationShoot => ["press", "pressId", "shot", "seenFlowSerial"],
        WpdV4Press.RecalibrationAbort or WpdV4Press.RecalibrationLeave => ["press", "pressId", "seenFlowSerial"],
        WpdV4Press.RecalibrationDecide => ["press", "pressId", "decision", "seenFlowSerial", "seenOutcomeId"],
        _ => throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.UnknownPress, "The press is not in the stage 4 table."),
    };

    // ---- pictures ---------------------------------------------------------------------------------

    // Everything cheap is checked first, so that a picture that breaks the agreement is not decoded and never
    // reaches an image decoder.
    private static byte[] ReadPicture(
        Dictionary<string, JsonElement> fields,
        int maximumBytes,
        int maximumDimension,
        out int frameNumber,
        out int width,
        out int height)
    {
        frameNumber = ReadInt(fields["frameNumber"], "frameNumber");
        width = ReadInt(fields["width"], "width");
        height = ReadInt(fields["height"], "height");
        var frameBytes = ReadInt(fields["frameBytes"], "frameBytes");
        if (frameNumber < 1 ||
            width < 1 || width > maximumDimension ||
            height < 1 || height > maximumDimension ||
            frameBytes < 4 || frameBytes > maximumBytes)
        {
            throw Violation("InvalidPayload", "The frame number, size or byte count is outside the agreed range.");
        }

        var base64 = ReadString(fields["frameBase64"], "frameBase64");
        if (base64.Length != EncodedLength(frameBytes) || !IsStandardBase64(base64))
        {
            throw Violation("InvalidPayload", "The frame is not standard base64 of the declared length.");
        }

        byte[] jpeg;
        try
        {
            jpeg = Convert.FromBase64String(base64);
        }
        catch (FormatException exception)
        {
            throw Violation("InvalidPayload", "The frame is not valid base64.", exception);
        }

        if (jpeg.Length != frameBytes ||
            jpeg[0] != 0xFF || jpeg[1] != 0xD8 ||
            jpeg[^2] != 0xFF || jpeg[^1] != 0xD9)
        {
            throw Violation("InvalidPayload", "The frame is not a JPEG of the declared length (SOI and EOI).");
        }

        return jpeg;
    }

    // ---- envelope ---------------------------------------------------------------------------------

    private sealed class ParsedEnvelope(JsonDocument document, bool success, string resultCode, JsonElement payload) : IDisposable
    {
        public bool Success { get; } = success;
        public string ResultCode { get; } = resultCode;
        public JsonElement Payload { get; } = payload;

        public void Dispose() => document.Dispose();
    }

    private static ParsedEnvelope ParseEnvelope(string json, string expectedRequestId)
    {
        RequireRequestIdShape(expectedRequestId);
        if (string.IsNullOrEmpty(json) ||
            Encoding.UTF8.GetByteCount(json) > WpdCameraAgentProtocolV4.MaximumResponseBytes)
        {
            throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.MalformedEnvelope, "The response size is invalid.");
        }

        JsonDocument document;
        try
        {
            document = JsonDocument.Parse(json, new JsonDocumentOptions
            {
                AllowTrailingCommas = false,
                CommentHandling = JsonCommentHandling.Disallow,
                MaxDepth = WpdCameraAgentProtocolV4.MaximumJsonDepth,
            });
        }
        catch (JsonException exception)
        {
            throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.MalformedEnvelope, "The response is malformed.", exception);
        }

        try
        {
            var root = document.RootElement;
            if (root.ValueKind != JsonValueKind.Object)
            {
                throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.MalformedEnvelope, "The response is not an object.");
            }

            var fields = ReadExactObject(root, EnvelopeFields);

            if (fields["simulation"].ValueKind is not (JsonValueKind.True or JsonValueKind.False) ||
                fields["success"].ValueKind is not (JsonValueKind.True or JsonValueKind.False))
            {
                throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.InvalidFieldType, "An envelope field has the wrong type.");
            }

            // An envelope of another version or another marker is not an answer of this version. It is a broken
            // answer, not a version mismatch: the two answers that are read as a version mismatch are told apart
            // before this point, and only in the first hello (see IsVersionMismatchAnswer).
            if (!string.Equals(ReadString(fields["schemaVersion"], "schemaVersion"), WpdCameraAgentProtocolV4.SchemaVersion, StringComparison.Ordinal) ||
                !string.Equals(ReadString(fields["marker"], "marker"), WpdCameraAgentProtocolV4.Marker, StringComparison.Ordinal) ||
                fields["simulation"].GetBoolean())
            {
                throw Violation("InvalidPayload", "The response is not the WPD dual v4 protocol.");
            }

            var requestId = ReadString(fields["requestId"], "requestId");
            var success = fields["success"].GetBoolean();
            var resultCode = ReadString(fields["resultCode"], "resultCode");
            var payload = fields["payload"];
            if (payload.ValueKind != JsonValueKind.Object)
            {
                throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.InvalidFieldType, "The payload must be an object.");
            }

            var echoesRequest = string.Equals(requestId, expectedRequestId, StringComparison.Ordinal);
            var isRejectedAnswer = !success &&
                string.Equals(requestId, WpdCameraAgentProtocolV4.RejectedRequestId, StringComparison.Ordinal) &&
                RejectedAnswerCodes.Contains(resultCode, StringComparer.Ordinal);
            if (!echoesRequest && !isRejectedAnswer)
            {
                throw Violation("RequestIdMismatch", "The response does not match the request.");
            }

            return new ParsedEnvelope(document, success, resultCode, payload);
        }
        catch
        {
            document.Dispose();
            throw;
        }
    }

    private static void RequireResultCode(ParsedEnvelope envelope, string expected)
    {
        if (!string.Equals(envelope.ResultCode, expected, StringComparison.Ordinal))
        {
            throw Violation("UnexpectedResultCode", "A successful response has the wrong result code.");
        }
    }

    // Check 1: a PressNotAllowed answer has a code, and the code is one of the press that was sent. Every other
    // refusal has the sentence of its code and nothing else.
    private static WpdV4Refusal ReadRefusal(
        ParsedEnvelope envelope,
        string[] allowedCodes,
        WpdV4Press? sentPress,
        WpdV4HelloResult? hello)
    {
        if (!allowedCodes.Contains(envelope.ResultCode, StringComparer.Ordinal))
        {
            // A code this document does not define for this operation is not a refusal to interpret.
            throw Violation("UnexpectedResultCode", "The refusal code is not defined for this operation.");
        }

        var isPressNotAllowed = string.Equals(
            envelope.ResultCode, WpdCameraAgentProtocolV4.RefusalCodes.PressNotAllowed, StringComparison.Ordinal);
        var fields = isPressNotAllowed
            ? ReadExactObject(envelope.Payload, "detail", "code")
            : ReadExactObject(envelope.Payload, "detail");
        var detail = ReadText(fields["detail"], "detail", WpdCameraAgentProtocolV4.MaximumDetailBytes);
        if (!WpdCameraAgentProtocolV4.RefusalDetails.TryGetValue(envelope.ResultCode, out var fixedSentence) ||
            !string.Equals(detail, fixedSentence, StringComparison.Ordinal))
        {
            // The sentence is the one of the code. Anything else could repeat a value of the request.
            throw Violation("InvalidPayload", "The refusal sentence is not the fixed sentence of its code.");
        }

        if (!isPressNotAllowed)
        {
            return new WpdV4Refusal { ResultCode = envelope.ResultCode, Detail = detail };
        }

        if (sentPress is null || hello is null)
        {
            throw Violation("UnexpectedResultCode", "The refusal code is not defined for this operation.");
        }

        var code = ReadString(fields["code"], "code");
        if (!WpdCameraAgentProtocolV4.PressCodes[PressName(sentPress.Value)].Contains(code, StringComparer.Ordinal))
        {
            throw Violation("InvalidPayload", "The reason code is not one of the codes of the press that was sent.");
        }

        // The sentence is the Agent's own, from the table of hello. Nothing here makes a sentence from the code.
        var entry = hello.PressRefusals.FirstOrDefault(row => string.Equals(row.Code, code, StringComparison.Ordinal));
        if (entry is null)
        {
            throw Violation("InvalidPayload", "The Agent's table of refusal sentences has no sentence for the reason code.");
        }

        return new WpdV4Refusal
        {
            ResultCode = envelope.ResultCode,
            Detail = detail,
            Code = code,
            Text = entry.Text,
        };
    }

    private static WpdCameraStatus ReadCameraStatus(JsonElement element, string expectedAlias)
    {
        var fields = ReadExactObject(element, "alias", "state", "frameCount", "frameAgeMs", "failureText");
        if (!string.Equals(ReadString(fields["alias"], "alias"), expectedAlias, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The state lists the cameras in a different order than hello.");
        }

        var state = ReadString(fields["state"], "state") switch
        {
            WpdCameraAgentProtocol.CameraStateNames.Stopped => WpdCameraState.Stopped,
            WpdCameraAgentProtocol.CameraStateNames.Starting => WpdCameraState.Starting,
            WpdCameraAgentProtocol.CameraStateNames.Live => WpdCameraState.Live,
            WpdCameraAgentProtocol.CameraStateNames.Stopping => WpdCameraState.Stopping,
            WpdCameraAgentProtocol.CameraStateNames.Failed => WpdCameraState.Failed,
            _ => throw Violation("InvalidPayload", "The camera state is not one of the agreed codes."),
        };

        var frameCount = ReadInt(fields["frameCount"], "frameCount");
        if (frameCount < 0)
        {
            throw Violation("InvalidPayload", "The frame count is negative.");
        }

        int? frameAgeMs;
        if (fields["frameAgeMs"].ValueKind == JsonValueKind.Null)
        {
            frameAgeMs = null;
        }
        else
        {
            frameAgeMs = ReadInt(fields["frameAgeMs"], "frameAgeMs");
            if (frameAgeMs < 0)
            {
                throw Violation("InvalidPayload", "The frame age is negative.");
            }
        }

        if ((frameCount == 0) != (frameAgeMs is null))
        {
            throw Violation("InvalidPayload", "The frame age is null exactly when no frame has been decoded.");
        }

        // The failure text is shown with the camera's own tab; it follows the text rules and may name the alias.
        var failureText = ReadText(fields["failureText"], "failureText", WpdCameraAgentProtocolV4.MaximumTextBytes);
        if ((state == WpdCameraState.Failed) != (failureText.Length > 0))
        {
            throw Violation("InvalidPayload", "The failure text is present exactly when the camera has failed.");
        }

        return new WpdCameraStatus
        {
            Alias = expectedAlias,
            State = state,
            FrameCount = frameCount,
            FrameAgeMs = frameAgeMs,
            FailureText = failureText,
        };
    }

    private static WpdV4PressStatus ReadPressStatus(JsonElement element, int index)
    {
        var fields = ReadExactObject(element, "press", "allowed", "reason");
        if (!string.Equals(ReadString(fields["press"], "press"), WpdCameraAgentProtocolV4.PressNames.Required[index], StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The state lists the presses in a different order than hello.");
        }

        var allowed = ReadBool(fields["allowed"], "allowed");
        var reason = ReadDisplayText(fields["reason"], "reason", allowEmpty: true);
        if (allowed == (reason.Length > 0))
        {
            throw Violation("InvalidPayload", "The reason is present exactly when the press is not allowed.");
        }

        return new WpdV4PressStatus
        {
            Press = (WpdV4Press)index,
            Allowed = allowed,
            Reason = reason,
        };
    }

    private static WpdV4Composite ReadComposite(JsonElement element)
    {
        var fields = ReadExactObject(element, "status", "unconfirmed", "frameNumber", "rows");
        var status = (WpdV4CompositeStatus)ReadChoice(fields["status"], "status", WpdCameraAgentProtocolV4.CompositeStatuses);

        if (!ReadBool(fields["unconfirmed"], "unconfirmed"))
        {
            throw Violation("InvalidPayload", "The composite is not marked unconfirmed.");
        }

        var frameNumber = ReadInt(fields["frameNumber"], "frameNumber");
        if (frameNumber < 0 || (frameNumber == 0) != (status == WpdV4CompositeStatus.Unavailable))
        {
            throw Violation("InvalidPayload", "The composite frame number and the composite status disagree.");
        }

        var rowElements = ReadArray(fields["rows"], "rows");
        if (rowElements.Count is < 1 or > WpdCameraAgentProtocolV4.MaximumCompositeRows)
        {
            throw Violation("InvalidPayload", "The number of composite rows is outside the allowed range.");
        }

        var rows = ReadRows(fields["rows"], "rows", allowAlias: false);
        if (rows.Select(row => row.Kind).Distinct(StringComparer.Ordinal).Count() != rows.Count)
        {
            throw Violation("InvalidPayload", "A composite row kind is listed twice.");
        }

        if (!string.Equals(rows[0].Kind, "unconfirmed", StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The first composite row is not the unconfirmed row.");
        }

        return new WpdV4Composite
        {
            Status = status,
            Unconfirmed = true,
            FrameNumber = frameNumber,
            Rows = rows,
        };
    }

    private static WpdV4Placement ReadPlacement(JsonElement element)
    {
        var fields = ReadExactObject(element, "source", "serial");
        var source = (WpdV4PlacementSource)ReadChoice(fields["source"], "source", WpdCameraAgentProtocolV4.PlacementSources);

        // Check 10 (first half): a placement that was never read has serial 0.
        var serial = ReadInt(fields["serial"], "serial");
        if (serial < 0 || (source == WpdV4PlacementSource.None && serial != 0))
        {
            throw Violation("InvalidPayload", "The placement serial is negative, or not 0 while the source is none.");
        }

        return new WpdV4Placement { Source = source, Serial = serial };
    }

    private static WpdV4LevelEntry ReadLevelEntry(JsonElement element, string expectedAlias)
    {
        var fields = ReadExactObject(element, "alias", "position", "mark", "text", "photoTilt");
        if (!string.Equals(ReadString(fields["alias"], "alias"), expectedAlias, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The level entries are not in the order of the cameras.");
        }

        return new WpdV4LevelEntry
        {
            Alias = expectedAlias,
            Position = ReadDisplayText(fields["position"], "position", allowEmpty: false),
            Mark = (WpdV4LevelMark)ReadChoice(fields["mark"], "mark", WpdCameraAgentProtocolV4.LevelMarks),
            Text = ReadDisplayText(fields["text"], "text", allowEmpty: false),
            PhotoTilt = ReadPhotoTilt(fields["photoTilt"]),
        };
    }

    // Check 12: no state means no figure and no text; an old mark is a mark of a state.
    private static WpdV4PhotoTilt ReadPhotoTilt(JsonElement element)
    {
        var fields = ReadExactObject(element, "state", "figure", "old", "text");
        var state = (WpdV4PhotoTiltState)ReadChoice(fields["state"], "state", WpdCameraAgentProtocolV4.PhotoTiltStates);
        var figure = (WpdV4PhotoTiltFigure)ReadChoice(fields["figure"], "figure", WpdCameraAgentProtocolV4.PhotoTiltFigures);
        var old = ReadBool(fields["old"], "old");
        var lines = ReadArray(fields["text"], "text")
            .Select(line => ReadDisplayText(line, "text", allowEmpty: false))
            .ToList();
        if (lines.Count > 2)
        {
            throw Violation("InvalidPayload", "A photo tilt mark has at most two lines.");
        }

        // The figure follows the state: a dot for parallel, one of the eight arrows for tilted and beyond, none for
        // none and refused.
        var figureFollowsState = state switch
        {
            WpdV4PhotoTiltState.Parallel => figure == WpdV4PhotoTiltFigure.Dot,
            WpdV4PhotoTiltState.Tilted or WpdV4PhotoTiltState.Beyond => figure >= WpdV4PhotoTiltFigure.ArrowUp,
            _ => figure == WpdV4PhotoTiltFigure.None,
        };
        if (!figureFollowsState)
        {
            throw Violation("InvalidPayload", "The figure of a photo tilt mark does not follow its state.");
        }

        if (state == WpdV4PhotoTiltState.None)
        {
            if (lines.Count != 0 || old)
            {
                throw Violation("InvalidPayload", "A photo tilt mark without a state has no figure, no text and is not old.");
            }
        }
        else if (lines.Count == 0)
        {
            throw Violation("InvalidPayload", "A photo tilt mark with a state has text.");
        }

        return new WpdV4PhotoTilt { State = state, Figure = figure, Old = old, Text = lines };
    }

    private static WpdV4Capture ReadCapture(JsonElement element, IReadOnlyList<string> registeredAliases)
    {
        var fields = ReadExactObject(element, "status", "purpose", "rows", "allowed", "result");
        var status = (WpdV4CaptureStatus)ReadChoice(fields["status"], "status", WpdCameraAgentProtocolV4.CaptureStatuses);
        var purpose = (WpdV4CapturePurpose)ReadChoice(fields["purpose"], "purpose", WpdCameraAgentProtocolV4.CapturePurposes);
        var rows = ReadRows(fields["rows"], "rows", allowAlias: false);

        var allowedFields = ReadExactObject(fields["allowed"], "allowed", "code", "reason");
        var allowed = ReadBool(allowedFields["allowed"], "allowed");
        var code = ReadString(allowedFields["code"], "code");
        var reason = ReadDisplayText(allowedFields["reason"], "reason", allowEmpty: true);
        if (allowed != (code.Length == 0) ||
            allowed == (reason.Length > 0) ||
            (!allowed && !WpdCameraAgentProtocolV4.PressCodes[WpdCameraAgentProtocolV4.PressNames.CapturePair].Contains(code, StringComparer.Ordinal)))
        {
            throw Violation("InvalidPayload", "The capture permission has a code and a reason exactly when it is not allowed, and the code is one of the capture codes.");
        }

        // Check 9: the result is there exactly when the capture ended.
        WpdV4CaptureResult? result = null;
        if (fields["result"].ValueKind == JsonValueKind.Null)
        {
            if (status == WpdV4CaptureStatus.Ended)
            {
                throw Violation("InvalidPayload", "A capture that ended has a result.");
            }
        }
        else
        {
            if (status != WpdV4CaptureStatus.Ended)
            {
                throw Violation("InvalidPayload", "A capture that has not ended has no result.");
            }

            result = ReadResult(fields["result"], registeredAliases, purpose);
        }

        return new WpdV4Capture
        {
            Status = status,
            Purpose = purpose,
            Rows = rows,
            Allowed = new WpdV4CaptureAllowed { Allowed = allowed, Code = code, Reason = reason },
            Result = result,
        };
    }

    private static WpdV4CaptureResult ReadResult(JsonElement element, IReadOnlyList<string> registeredAliases, WpdV4CapturePurpose purpose)
    {
        var fields = ReadExactObject(
            element, "runId", "kind", "cameraSide", "rows", "choices", "warnings", "record", "images", "seamColumn");

        // Check 14: the run ID has its form; it is a structural field and is read as it is.
        var runId = ReadString(fields["runId"], "runId");
        if (!IsValidRunId(runId))
        {
            throw Violation("InvalidPayload", "The run ID is not run-<digits>-<digits>.");
        }

        var kind = (WpdV4ResultKind)ReadChoice(fields["kind"], "kind", WpdCameraAgentProtocolV4.ResultKinds);
        var cameraSide = (WpdV4CameraSide)ReadChoice(fields["cameraSide"], "cameraSide", WpdCameraAgentProtocolV4.CameraSides);
        var rows = ReadRows(fields["rows"], "rows", allowAlias: false);

        var choiceElements = ReadArray(fields["choices"], "choices");
        var choices = new List<WpdV4Choice>(choiceElements.Count);
        foreach (var choiceElement in choiceElements)
        {
            var choice = (WpdV4Choice)ReadChoice(choiceElement, "choices", WpdCameraAgentProtocolV4.Choices);
            if (choices.Contains(choice))
            {
                throw Violation("InvalidPayload", "A choice is listed twice.");
            }

            choices.Add(choice);
        }

        var warnings = ReadWarnings(fields["warnings"]);
        var record = ReadRecord(fields["record"]);
        var images = ReadImages(fields["images"], registeredAliases);

        int? seamColumn = null;
        if (fields["seamColumn"].ValueKind != JsonValueKind.Null)
        {
            seamColumn = ReadInt(fields["seamColumn"], "seamColumn");
            if (seamColumn < 0)
            {
                throw Violation("InvalidPayload", "The seam column is negative.");
            }
        }

        var result = new WpdV4CaptureResult
        {
            RunId = runId,
            Kind = kind,
            CameraSide = cameraSide,
            Rows = rows,
            Choices = choices,
            Warnings = warnings,
            Record = record,
            Images = images,
            SeamColumn = seamColumn,
        };
        RequireResultAgrees(result, purpose);
        return result;
    }

    private static List<WpdV4Warning> ReadWarnings(JsonElement element)
    {
        var elements = ReadArray(element, "warnings");
        var warnings = new List<WpdV4Warning>(elements.Count);
        foreach (var warningElement in elements)
        {
            var fields = ReadExactObject(warningElement, "code", "text");
            var code = ReadString(fields["code"], "code");
            if (!WpdCameraAgentProtocolV4.WarningCodes.Contains(code, StringComparer.Ordinal) ||
                warnings.Any(existing => string.Equals(existing.Code, code, StringComparison.Ordinal)))
            {
                throw Violation("InvalidPayload", "A warning code is not one of the agreed codes, or is listed twice.");
            }

            warnings.Add(new WpdV4Warning
            {
                Code = code,
                Text = ReadDisplayText(fields["text"], "text", allowEmpty: false),
            });
        }

        return warnings;
    }

    private static WpdV4Record ReadRecord(JsonElement element)
    {
        var fields = ReadExactObject(
            element, "decision", "gate", "tolerance", "lastResort", "photoCorrection", "pastDeadline", "overLine");

        var decision = ReadString(fields["decision"], "decision");
        if (!WpdCameraAgentProtocolV4.Decisions.Contains(decision, StringComparer.Ordinal))
        {
            throw Violation("InvalidPayload", "The decision is not one of the agreed codes.");
        }

        WpdV4Gate? gate = null;
        if (fields["gate"].ValueKind != JsonValueKind.Null)
        {
            var gateFields = ReadExactObject(fields["gate"], "maxPx", "linePx");
            gate = new WpdV4Gate
            {
                MaxPx = gateFields["maxPx"].ValueKind == JsonValueKind.Null ? null : ReadMeasure(gateFields["maxPx"], "maxPx"),
                LinePx = ReadMeasure(gateFields["linePx"], "linePx"),
            };
        }

        WpdV4Tolerance? tolerance = null;
        if (fields["tolerance"].ValueKind != JsonValueKind.Null)
        {
            var toleranceFields = ReadExactObject(fields["tolerance"], "px", "source");
            var source = ReadString(toleranceFields["source"], "source");
            if (!ToleranceSourcePattern().IsMatch(source))
            {
                throw Violation("InvalidPayload", "The tolerance source is not 1 to 32 letters and hyphens.");
            }

            tolerance = new WpdV4Tolerance { Px = ReadMeasure(toleranceFields["px"], "px"), Source = source };
        }

        var lastResort = ReadString(fields["lastResort"], "lastResort");
        if (!LastResortPattern().IsMatch(lastResort))
        {
            throw Violation("InvalidPayload", "The last resort is not empty and not a code.");
        }

        var photoCorrection = ReadString(fields["photoCorrection"], "photoCorrection");
        if (!WpdCameraAgentProtocolV4.PhotoCorrectionCodes.Contains(photoCorrection, StringComparer.Ordinal))
        {
            throw Violation("InvalidPayload", "The photo correction is not one of the agreed codes.");
        }

        return new WpdV4Record
        {
            Decision = decision,
            Gate = gate,
            Tolerance = tolerance,
            LastResort = lastResort,
            PhotoCorrection = photoCorrection,
            PastDeadline = ReadBool(fields["pastDeadline"], "pastDeadline"),
            OverLine = ReadBool(fields["overLine"], "overLine"),
        };
    }

    // Check 7 (first half) and check 14: the shape of each image. The composite has no camera, an original has a
    // registered one, the digest is 64 hex digits and is kept out of every sentence.
    private static List<WpdV4Image> ReadImages(JsonElement element, IReadOnlyList<string> registeredAliases)
    {
        var elements = ReadArray(element, "images");
        if (elements.Count > WpdCameraAgentProtocolV4.MaximumImages)
        {
            throw Violation("InvalidPayload", "There are more images than the agreed limit.");
        }

        var images = new List<WpdV4Image>(elements.Count);
        foreach (var imageElement in elements)
        {
            var fields = ReadExactObject(imageElement, "role", "cameraAlias", "sha256", "bytes");
            var role = (WpdV4ImageRole)ReadChoice(fields["role"], "role", WpdCameraAgentProtocolV4.ImageRoles);

            string? alias = null;
            if (fields["cameraAlias"].ValueKind != JsonValueKind.Null)
            {
                alias = ReadString(fields["cameraAlias"], "cameraAlias");
            }

            if ((role == WpdV4ImageRole.Composite) != (alias is null) ||
                (alias is not null && !registeredAliases.Contains(alias, StringComparer.Ordinal)))
            {
                throw Violation("InvalidPayload", "An image has a camera exactly when it is an original, and the camera is a registered one.");
            }

            var digest = ReadString(fields["sha256"], "sha256");
            if (!IsValidSha256(digest))
            {
                throw Violation("InvalidPayload", "The digest of an image is not 64 hex digits.");
            }

            var bytes = ReadInt(fields["bytes"], "bytes");
            if (bytes < 1)
            {
                throw Violation("InvalidPayload", "The byte count of an image is not positive.");
            }

            images.Add(new WpdV4Image { Role = role, CameraAlias = alias, Sha256 = digest, Bytes = bytes });
        }

        return images;
    }

    private static List<WpdV4Hold> ReadHolds(JsonElement element, IReadOnlyList<string> registeredAliases)
    {
        var elements = ReadArray(element, "holds");
        if (elements.Count > WpdCameraAgentProtocolV4.MaximumHolds)
        {
            throw Violation("InvalidPayload", "There are more holds than the agreed limit.");
        }

        var holds = new List<WpdV4Hold>(elements.Count);
        foreach (var holdElement in elements)
        {
            var fields = ReadExactObject(
                holdElement, "alias", "kind", "cause", "holdSerial", "rows", "resultRows", "action", "confirm");

            string? alias = null;
            if (fields["alias"].ValueKind != JsonValueKind.Null)
            {
                alias = ReadString(fields["alias"], "alias");
                if (!registeredAliases.Contains(alias, StringComparer.Ordinal))
                {
                    throw Violation("InvalidPayload", "A hold names a camera that is not registered.");
                }
            }

            var kind = (WpdV4HoldKind)ReadChoice(fields["kind"], "kind", WpdCameraAgentProtocolV4.HoldKinds);
            WpdV4HoldCause? cause = null;
            if (fields["cause"].ValueKind != JsonValueKind.Null)
            {
                cause = (WpdV4HoldCause)ReadChoice(fields["cause"], "cause", WpdCameraAgentProtocolV4.HoldCauses);
            }

            var holdSerial = ReadInt(fields["holdSerial"], "holdSerial");
            if (holdSerial < 1)
            {
                throw Violation("InvalidPayload", "A hold serial is 1 to 2,147,483,647.");
            }

            // The text of a hold may name its camera, so the button and the dialog read the same word.
            holds.Add(new WpdV4Hold
            {
                Alias = alias,
                Kind = kind,
                Cause = cause,
                HoldSerial = holdSerial,
                Rows = ReadRows(fields["rows"], "rows", allowAlias: true),
                ResultRows = ReadRows(fields["resultRows"], "resultRows", allowAlias: true),
                Action = ReadHoldText(fields["action"], "action"),
                Confirm = ReadConfirm(fields["confirm"], allowAlias: true),
            });
        }

        return holds;
    }

    private static WpdV4Settings ReadSettings(JsonElement element)
    {
        var fields = ReadExactObject(element, "status", "settingsSerial", "rows", "action", "confirm");
        return new WpdV4Settings
        {
            Status = (WpdV4SettingsStatus)ReadChoice(fields["status"], "status", WpdCameraAgentProtocolV4.SettingsStatuses),
            SettingsSerial = ReadInt(fields["settingsSerial"], "settingsSerial"),
            Rows = ReadRows(fields["rows"], "rows", allowAlias: false),
            Action = ReadDisplayText(fields["action"], "action", allowEmpty: false),
            Confirm = ReadConfirm(fields["confirm"], allowAlias: false),
        };
    }

    private static WpdV4Confirm ReadConfirm(JsonElement element, bool allowAlias)
    {
        var fields = ReadExactObject(element, "text", "accept", "cancel");
        string Sentence(string name) => allowAlias
            ? ReadHoldText(fields[name], name)
            : ReadDisplayText(fields[name], name, allowEmpty: false);
        return new WpdV4Confirm { Text = Sentence("text"), Accept = Sentence("accept"), Cancel = Sentence("cancel") };
    }

    // ---- the calibration: reading its fields (the checks of one field and of one phase) -------------

    private static WpdV4Calibration ReadCalibration(JsonElement element)
    {
        var fields = ReadExactObject(
            element, "phase", "flowSerial", "entryRows", "rows", "busy", "choices", "outcome", "inForce", "suggest");
        var phase = (WpdV4CalibrationPhase)ReadChoice(fields["phase"], "phase", WpdCameraAgentProtocolV4.CalibrationPhases);

        // Check 23: the serial of the flow is 1 to 2,147,483,647.
        var flowSerial = ReadInt(fields["flowSerial"], "flowSerial");
        if (flowSerial < 1)
        {
            throw Violation("InvalidPayload", "The serial of the flow is 1 to 2,147,483,647.");
        }

        var entryRows = ReadRows(fields["entryRows"], "entryRows", allowAlias: false);
        var rows = ReadRows(fields["rows"], "rows", allowAlias: false);
        if (entryRows.Count < 1 || (phase != WpdV4CalibrationPhase.Idle && rows.Count < 1))
        {
            throw Violation("InvalidPayload", "The rows of the calibration are 1 to 16 (the action zone may be empty only when idle).");
        }

        var busy = ReadBool(fields["busy"], "busy");
        var choices = ReadCalibrationChoices(fields["choices"]);

        WpdV4CalibrationOutcome? outcome = null;
        if (fields["outcome"].ValueKind != JsonValueKind.Null)
        {
            outcome = ReadOutcome(fields["outcome"]);
        }

        var inForce = ReadInForce(fields["inForce"]);

        WpdV4CalibrationSuggest? suggest = null;
        if (fields["suggest"].ValueKind != JsonValueKind.Null)
        {
            var suggestFields = ReadExactObject(fields["suggest"], "rows");
            var suggestRows = ReadRows(suggestFields["rows"], "rows", allowAlias: false);
            if (suggestRows.Count < 1)
            {
                throw Violation("InvalidPayload", "A suggestion has 1 to 16 rows.");
            }

            suggest = new WpdV4CalibrationSuggest { Rows = suggestRows };
        }

        // Check 16 (the part that does not look at another field): the busy band and the choices follow the phase.
        var isBusy = phase is WpdV4CalibrationPhase.CapturingMat or WpdV4CalibrationPhase.CapturingDrawing or
            WpdV4CalibrationPhase.Computing or WpdV4CalibrationPhase.Committing or WpdV4CalibrationPhase.Composing;
        if (busy != isBusy)
        {
            throw Violation("InvalidPayload", "The busy band is shown exactly in the phases that work.");
        }

        if (!choices.Select(choice => choice.Action).SequenceEqual(ExpectedActions(phase, outcome)))
        {
            throw Violation("InvalidPayload", "The choices are not the choices of the phase, in the order of the table.");
        }

        // Check 19 (the part that does not look at another field): the outcome is there in result and committing.
        if ((outcome is not null) != (phase is WpdV4CalibrationPhase.Result or WpdV4CalibrationPhase.Committing))
        {
            throw Violation("InvalidPayload", "An outcome is there exactly in the phases result and committing.");
        }

        // Check 22: a suggestion is there in idle only.
        if (suggest is not null && phase != WpdV4CalibrationPhase.Idle)
        {
            throw Violation("InvalidPayload", "A suggestion is there in idle only.");
        }

        return new WpdV4Calibration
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

    // The choices of each phase, in their order. In result they follow the verdict of the outcome. A phase that works
    // offers none, except computing, which can be asked to stop.
    private static WpdV4CalibrationAction[] ExpectedActions(WpdV4CalibrationPhase phase, WpdV4CalibrationOutcome? outcome) =>
        phase switch
        {
            WpdV4CalibrationPhase.Idle => [WpdV4CalibrationAction.Open],
            WpdV4CalibrationPhase.Guide => [WpdV4CalibrationAction.ShootMat, WpdV4CalibrationAction.Leave],
            WpdV4CalibrationPhase.AwaitingDrawing => [WpdV4CalibrationAction.ShootDrawing, WpdV4CalibrationAction.Leave],
            WpdV4CalibrationPhase.Computing => [WpdV4CalibrationAction.Abort],
            WpdV4CalibrationPhase.Result => outcome?.Verdict switch
            {
                WpdV4OutcomeVerdict.Usable =>
                    [WpdV4CalibrationAction.Use, WpdV4CalibrationAction.Retake, WpdV4CalibrationAction.Quit],
                WpdV4OutcomeVerdict.UsableUnverified =>
                    [WpdV4CalibrationAction.UseUnchecked, WpdV4CalibrationAction.Retake, WpdV4CalibrationAction.Quit],
                WpdV4OutcomeVerdict.Unusable => [WpdV4CalibrationAction.Retake, WpdV4CalibrationAction.Quit],
                _ => throw Violation("InvalidPayload", "The phase result has no outcome to choose from."),
            },
            _ => [],
        };

    private static List<WpdV4CalibrationChoice> ReadCalibrationChoices(JsonElement element)
    {
        var elements = ReadArray(element, "choices");
        if (elements.Count > WpdCameraAgentProtocolV4.MaximumCalibrationChoices)
        {
            throw Violation("InvalidPayload", "There are more calibration choices than the agreed limit.");
        }

        var choices = new List<WpdV4CalibrationChoice>(elements.Count);
        foreach (var choiceElement in elements)
        {
            var fields = ReadExactObject(choiceElement, "action", "label", "enabled", "reason", "safe");
            var action = (WpdV4CalibrationAction)ReadChoice(fields["action"], "action", WpdCameraAgentProtocolV4.CalibrationActions);
            var label = ReadDisplayText(fields["label"], "label", allowEmpty: false);
            var enabled = ReadBool(fields["enabled"], "enabled");
            var reason = ReadDisplayText(fields["reason"], "reason", allowEmpty: true);
            var safe = ReadBool(fields["safe"], "safe");

            // Check 17: a choice that cannot be pressed says why; only four of them can be refused; only quit is safe.
            var canBeRefused = action is WpdV4CalibrationAction.Open or WpdV4CalibrationAction.ShootMat or
                WpdV4CalibrationAction.ShootDrawing or WpdV4CalibrationAction.Abort;
            if (enabled == (reason.Length > 0) || (!enabled && !canBeRefused) || (safe && action != WpdV4CalibrationAction.Quit))
            {
                throw Violation("InvalidPayload", "A calibration choice has a reason exactly when it is not enabled, and only some choices can be refused or safe.");
            }

            choices.Add(new WpdV4CalibrationChoice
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

    // Check 19: the shape of the outcome.
    private static WpdV4CalibrationOutcome ReadOutcome(JsonElement element)
    {
        var fields = ReadExactObject(element, "outcomeId", "verdict", "unverifiedKind", "runId", "images", "seamColumns");
        var outcomeId = ReadInt(fields["outcomeId"], "outcomeId");
        if (outcomeId < 1)
        {
            throw Violation("InvalidPayload", "The id of an outcome is 1 to 2,147,483,647.");
        }

        var verdict = (WpdV4OutcomeVerdict)ReadChoice(fields["verdict"], "verdict", WpdCameraAgentProtocolV4.OutcomeVerdicts);
        var kind = (WpdV4UnverifiedKind)ReadChoice(fields["unverifiedKind"], "unverifiedKind", WpdCameraAgentProtocolV4.UnverifiedKinds);
        if ((verdict == WpdV4OutcomeVerdict.UsableUnverified) != (kind != WpdV4UnverifiedKind.None))
        {
            throw Violation("InvalidPayload", "The kind of a verdict that is not verified is unchecked or lineNotMet, and none for every other verdict.");
        }

        var runId = ReadString(fields["runId"], "runId");
        if (!IsValidRunId(runId))
        {
            throw Violation("InvalidPayload", "The run ID is not run-<digits>-<digits>.");
        }

        var imageElements = ReadArray(fields["images"], "images");
        if (imageElements.Count > WpdCameraAgentProtocolV4.MaximumOutcomeImages)
        {
            throw Violation("InvalidPayload", "There are more outcome images than the agreed limit.");
        }

        var images = new List<WpdV4OutcomeImage>(imageElements.Count);
        foreach (var imageElement in imageElements)
        {
            var imageFields = ReadExactObject(imageElement, "part", "sha256", "bytes");
            var part = (WpdV4OutcomePart)ReadChoice(imageFields["part"], "part", WpdCameraAgentProtocolV4.OutcomeImageParts);
            var digest = ReadString(imageFields["sha256"], "sha256");
            var bytes = ReadInt(imageFields["bytes"], "bytes");
            if (!IsValidSha256(digest) || bytes < 1 || images.Any(existing => existing.Part == part))
            {
                throw Violation("InvalidPayload", "An outcome image has a digest of 64 hex digits, a positive size, and a part that is not listed twice.");
            }

            images.Add(new WpdV4OutcomeImage { Part = part, Sha256 = digest, Bytes = bytes });
        }

        WpdV4SeamColumns? seamColumns = null;
        if (fields["seamColumns"].ValueKind != JsonValueKind.Null)
        {
            var seamFields = ReadExactObject(fields["seamColumns"], "newPx", "previousPx");
            seamColumns = new WpdV4SeamColumns
            {
                NewPx = ReadInt(seamFields["newPx"], "newPx"),
                PreviousPx = seamFields["previousPx"].ValueKind == JsonValueKind.Null ? null : ReadInt(seamFields["previousPx"], "previousPx"),
            };
        }

        var hasSample = images.Any(image => image.Part == WpdV4OutcomePart.Sample);
        if ((seamColumns is not null) != hasSample || (verdict != WpdV4OutcomeVerdict.Unusable && !hasSample))
        {
            throw Violation("InvalidPayload", "The seam columns are there exactly with the sample, and every verdict but unusable has a sample.");
        }

        return new WpdV4CalibrationOutcome
        {
            OutcomeId = outcomeId,
            Verdict = verdict,
            UnverifiedKind = kind,
            RunId = runId,
            Images = images,
            SeamColumns = seamColumns,
        };
    }

    // Check 21: the shape of the mark of the calibration in force.
    private static WpdV4InForce ReadInForce(JsonElement element)
    {
        var fields = ReadExactObject(element, "sequence", "mark", "chip", "rows");
        int? sequence = null;
        if (fields["sequence"].ValueKind != JsonValueKind.Null)
        {
            sequence = ReadInt(fields["sequence"], "sequence");
            if (sequence is < 1 or > WpdCameraAgentProtocolV4.MaximumInForceSequence)
            {
                throw Violation("InvalidPayload", "The sequence in force is 1 to 999,999.");
            }
        }

        var mark = (WpdV4InForceMark)ReadChoice(fields["mark"], "mark", WpdCameraAgentProtocolV4.InForceMarks);
        var chip = ReadDisplayText(fields["chip"], "chip", allowEmpty: true);
        var rows = ReadRows(fields["rows"], "rows", allowAlias: false);
        var showsChip = mark is WpdV4InForceMark.Unchecked or WpdV4InForceMark.LineNotMet or WpdV4InForceMark.Unknown;
        if ((chip.Length > 0) != showsChip ||
            rows.Count != (showsChip ? 1 : 0) ||
            (sequence is null && mark != WpdV4InForceMark.NotCalibrated))
        {
            throw Violation("InvalidPayload", "The mark in force has a chip and one row exactly when it is not verified, and no sequence only when it is not calibrated.");
        }

        return new WpdV4InForce { Sequence = sequence, Mark = mark, Chip = chip, Rows = rows };
    }

    // ---- the checks that tie fields together (the numbers are those of the document's list) --------

    private static bool IsCaptureRunning(WpdV4CaptureStatus status) =>
        status is WpdV4CaptureStatus.StoppingLive or WpdV4CaptureStatus.Capturing or WpdV4CaptureStatus.Composing;

    private static void RequireStateAgrees(WpdV4StateResult state)
    {
        var capturePress = state.Presses[(int)WpdV4Press.CapturePair];
        var captureRunning = IsCaptureRunning(state.Capture.Status);
        var flowOpen = state.Calibration.Phase != WpdV4CalibrationPhase.Idle;

        // Check 3: the permission of the capture is the CapturePair row of the presses.
        if (state.Capture.Allowed.Allowed != capturePress.Allowed ||
            !string.Equals(state.Capture.Allowed.Reason, capturePress.Reason, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The capture permission is not the CapturePair row of the presses.");
        }

        // Check 4: holds, the flow and the permission of the capture. While a capture runs it is the running capture
        // that refuses (the holds are not listed); then an open flow (which lists no hold either when their place
        // cannot be read); otherwise an unreadable place of the holds, then any hold, refuses.
        if (captureRunning)
        {
            if (state.Holds.Count != 0 ||
                state.Capture.Allowed.Allowed ||
                !string.Equals(state.Capture.Allowed.Code, "captureRunning", StringComparison.Ordinal))
            {
                throw Violation("InvalidPayload", "While a capture runs no hold is listed and the capture is refused with captureRunning.");
            }
        }
        else if (flowOpen)
        {
            if (state.Capture.Allowed.Allowed ||
                !string.Equals(state.Capture.Allowed.Code, "calibrating", StringComparison.Ordinal))
            {
                throw Violation("InvalidPayload", "While the calibration flow is open the capture is refused with calibrating.");
            }

            if (!state.HoldsReadable && state.Holds.Count != 0)
            {
                throw Violation("InvalidPayload", "When the holds cannot be read none is listed, also while the calibration flow is open.");
            }
        }
        else if (!state.HoldsReadable)
        {
            if (state.Holds.Count != 0 ||
                state.Capture.Allowed.Allowed ||
                !string.Equals(state.Capture.Allowed.Code, "holdRecordUnreadable", StringComparison.Ordinal) ||
                state.Presses[(int)WpdV4Press.ReleaseCameraHold].Allowed)
            {
                throw Violation("InvalidPayload", "When the holds cannot be read none is listed, the capture is refused with holdRecordUnreadable and no hold can be released.");
            }
        }
        else if (state.Holds.Count > 0 &&
                 (state.Capture.Allowed.Allowed || !string.Equals(state.Capture.Allowed.Code, "cameraHold", StringComparison.Ordinal)))
        {
            throw Violation("InvalidPayload", "While a hold is listed the capture is refused with cameraHold.");
        }

        RequireHoldsAgree(state.Holds);

        // Check 13: while a capture runs, StopLive is the only press that can be taken.
        if (captureRunning)
        {
            foreach (var press in state.Presses)
            {
                if (press.Press != WpdV4Press.StopLive && press.Allowed)
                {
                    throw Violation("InvalidPayload", "While a capture runs every press but StopLive is refused.");
                }
            }
        }

        // Check 10 (second half): the return to the automatic position is for a hand-moved position, with all
        // cameras live, outside a capture and outside the calibration flow.
        if (state.Presses[(int)WpdV4Press.ReturnToAutomatic].Allowed &&
            (state.Placement.Source != WpdV4PlacementSource.Manual ||
             captureRunning ||
             flowOpen ||
             !state.Cameras.All(camera => camera.State == WpdCameraState.Live)))
        {
            throw Violation("InvalidPayload", "ReturnToAutomatic is allowed only for a hand-moved position, with all cameras live, no capture running and no calibration open.");
        }

        // Check 11: the serial of the settings is 0 exactly when they were not read.
        var unread = state.Settings.Status == WpdV4SettingsStatus.Unread;
        if (unread != (state.Settings.SettingsSerial == 0) || state.Settings.SettingsSerial < 0)
        {
            throw Violation("InvalidPayload", "The settings serial is 0 exactly when the settings were not read.");
        }

        RequireCalibrationAgrees(state);
    }

    // Checks 16 to 21: the calibration against the presses, the capture, the cameras and the placement.
    private static void RequireCalibrationAgrees(WpdV4StateResult state)
    {
        var calibration = state.Calibration;
        var phase = calibration.Phase;
        var status = state.Capture.Status;
        var purpose = state.Capture.Purpose;

        // Check 16 (the part that looks at the capture and the cameras): the table of the phases.
        var statusFits = phase switch
        {
            WpdV4CalibrationPhase.Idle => true,
            WpdV4CalibrationPhase.Guide => status is WpdV4CaptureStatus.None or WpdV4CaptureStatus.Ended,
            WpdV4CalibrationPhase.CapturingMat or WpdV4CalibrationPhase.CapturingDrawing =>
                status is WpdV4CaptureStatus.StoppingLive or WpdV4CaptureStatus.Capturing,
            WpdV4CalibrationPhase.Composing => status == WpdV4CaptureStatus.Composing,
            _ => status == WpdV4CaptureStatus.None,
        };
        var camerasStopped = state.Cameras.All(camera => camera.State == WpdCameraState.Stopped);
        var camerasMustBeStopped = phase is WpdV4CalibrationPhase.Computing or WpdV4CalibrationPhase.Result or
            WpdV4CalibrationPhase.Committing or WpdV4CalibrationPhase.Composing;
        if (!statusFits || (camerasMustBeStopped && !camerasStopped))
        {
            throw Violation("InvalidPayload", "The status of the capture and the state of the cameras do not fit the phase of the calibration.");
        }

        // Check 17: the choices and the presses of the flow say the same.
        bool Offered(WpdV4CalibrationAction action) => calibration.Choices.Any(choice => choice.Action == action);
        bool Pressable(WpdV4CalibrationAction action) =>
            calibration.Choices.Any(choice => choice.Action == action && choice.Enabled);
        bool Row(WpdV4Press press) => state.Presses[(int)press].Allowed;
        var decisionOffered = Offered(WpdV4CalibrationAction.Use) || Offered(WpdV4CalibrationAction.UseUnchecked) ||
            Offered(WpdV4CalibrationAction.Retake) || Offered(WpdV4CalibrationAction.Quit);
        if (Row(WpdV4Press.RecalibrationOpen) != Pressable(WpdV4CalibrationAction.Open) ||
            Row(WpdV4Press.RecalibrationShoot) != (Pressable(WpdV4CalibrationAction.ShootMat) || Pressable(WpdV4CalibrationAction.ShootDrawing)) ||
            Row(WpdV4Press.RecalibrationAbort) != Pressable(WpdV4CalibrationAction.Abort) ||
            Row(WpdV4Press.RecalibrationDecide) != decisionOffered ||
            Row(WpdV4Press.RecalibrationLeave) != Offered(WpdV4CalibrationAction.Leave))
        {
            throw Violation("InvalidPayload", "The presses of the calibration are not the choices of the calibration.");
        }

        // Check 18: while the flow is open the earlier presses are refused, and StartLive only where the flow lets the
        // live view be started again (the guide and the wait for the drawing).
        if (phase != WpdV4CalibrationPhase.Idle)
        {
            if (Row(WpdV4Press.StepPosition) || Row(WpdV4Press.CapturePair) || Row(WpdV4Press.ReturnToAutomatic) ||
                Row(WpdV4Press.ReleaseCameraHold) || Row(WpdV4Press.ApproveCaptureSettings) ||
                (Row(WpdV4Press.StartLive) &&
                 phase is not (WpdV4CalibrationPhase.Guide or WpdV4CalibrationPhase.AwaitingDrawing)))
            {
                throw Violation("InvalidPayload", "While the calibration flow is open the presses of the capture, the position, the holds and the settings are refused.");
            }
        }

        // Check 20: the purpose of the capture.
        var purposeFits = status switch
        {
            WpdV4CaptureStatus.None => purpose == WpdV4CapturePurpose.None,
            WpdV4CaptureStatus.StoppingLive or WpdV4CaptureStatus.Capturing =>
                purpose is WpdV4CapturePurpose.Pair or WpdV4CapturePurpose.CalibrationMat or WpdV4CapturePurpose.CalibrationDrawing,
            WpdV4CaptureStatus.Composing =>
                purpose is WpdV4CapturePurpose.Pair or WpdV4CapturePurpose.CalibrationDrawing or WpdV4CapturePurpose.CalibrationDecided,
            _ => purpose != WpdV4CapturePurpose.None,
        };
        var phaseFits = phase switch
        {
            WpdV4CalibrationPhase.CapturingMat => purpose == WpdV4CapturePurpose.CalibrationMat,
            WpdV4CalibrationPhase.CapturingDrawing => purpose == WpdV4CapturePurpose.CalibrationDrawing,
            WpdV4CalibrationPhase.Composing =>
                purpose is WpdV4CapturePurpose.CalibrationDecided or WpdV4CapturePurpose.CalibrationDrawing,
            _ => true,
        };
        if (!purposeFits || !phaseFits)
        {
            throw Violation("InvalidPayload", "The purpose of the capture does not fit its status and the phase of the calibration.");
        }

        // Check 21 (second half): no placement, no revision in force.
        if (state.Placement.Source == WpdV4PlacementSource.None && calibration.InForce.Sequence is not null)
        {
            throw Violation("InvalidPayload", "No placement is read, so no revision is in force.");
        }
    }

    // Check 5.
    private static void RequireHoldsAgree(IReadOnlyList<WpdV4Hold> holds)
    {
        if (holds.Select(hold => hold.HoldSerial).Distinct().Count() != holds.Count)
        {
            throw Violation("InvalidPayload", "Two holds have the same serial.");
        }

        var groupHolds = 0;
        var seen = new HashSet<(string?, WpdV4HoldKind)>();
        foreach (var hold in holds)
        {
            var kindName = WpdCameraAgentProtocolV4.HoldKinds[(int)hold.Kind];
            var isGroupKind = WpdCameraAgentProtocolV4.GroupHoldKinds.Contains(kindName, StringComparer.Ordinal);
            if (hold.Alias is null)
            {
                groupHolds++;
                if (!isGroupKind || hold.Cause is not null)
                {
                    throw Violation("InvalidPayload", "A hold of the group has a group kind and no cause.");
                }
            }
            else if (isGroupKind || hold.Cause is null)
            {
                throw Violation("InvalidPayload", "A hold of a camera has a camera kind and a cause.");
            }

            if (!seen.Add((hold.Alias, hold.Kind)))
            {
                throw Violation("InvalidPayload", "A camera has the same kind of hold twice.");
            }
        }

        if (groupHolds > 1 ||
            (holds.Count > 1 && holds.Any(hold => hold.Kind is WpdV4HoldKind.RecordsMissing or WpdV4HoldKind.RegistrationChanged)))
        {
            throw Violation("InvalidPayload", "At most one hold of the group is listed, and the two that move everything stand alone.");
        }
    }

    // Checks 6, 7, 8 and 14 of a result. The comparisons of the gate are made here and only here; the types carry
    // the numbers as they came and make no comparison of their own.
    private static void RequireResultAgrees(WpdV4CaptureResult result, WpdV4CapturePurpose purpose)
    {
        var isComposite = result.Kind == WpdV4ResultKind.Composite;

        // Check 6 (and check 26): a shot of the calibration that came to nothing offers no choice, because the flow
        // says what happened and returns to the setup page. Every other result offers retake, and output exactly for
        // a composite.
        var failedCalibrationShot = purpose is WpdV4CapturePurpose.CalibrationMat or WpdV4CapturePurpose.CalibrationDrawing &&
            result.Kind == WpdV4ResultKind.None;
        if (failedCalibrationShot
            ? result.Choices.Count != 0
            : isComposite != result.Choices.Contains(WpdV4Choice.Output) ||
              (result.Choices.Contains(WpdV4Choice.Calibrate) && result.Kind != WpdV4ResultKind.OriginalsOnly) ||
              !result.Choices.Contains(WpdV4Choice.Retake))
        {
            throw Violation("InvalidPayload", "The choices do not agree with the kind of the result.");
        }

        if (result.Warnings.Count > 0 && !isComposite)
        {
            throw Violation("InvalidPayload", "A result that is not a composite has no warning.");
        }

        // Check 7 (second half).
        var composites = result.Images.Count(image => image.Role == WpdV4ImageRole.Composite);
        if (composites != (isComposite ? 1 : 0))
        {
            throw Violation("InvalidPayload", "A result has a composite image exactly when it is a composite.");
        }

        var originals = result.Images.Where(image => image.Role == WpdV4ImageRole.Original).Select(image => image.CameraAlias).ToList();
        if (originals.Distinct(StringComparer.Ordinal).Count() != originals.Count)
        {
            throw Violation("InvalidPayload", "Two originals are of the same camera.");
        }

        // Check 8.
        if (result.Record.PastDeadline != (result.CameraSide == WpdV4CameraSide.Deadline))
        {
            throw Violation("InvalidPayload", "The deadline of the record and the camera side disagree.");
        }

        var hasGate = result.Record.Gate is not null;
        if (isComposite != hasGate || isComposite != (result.Record.Tolerance is not null) || isComposite != (result.SeamColumn is not null))
        {
            throw Violation("InvalidPayload", "A composite has a gate, a tolerance and a seam column, and any other result has none.");
        }

        if (!isComposite)
        {
            return;
        }

        var gate = result.Record.Gate!;
        var tolerance = result.Record.Tolerance!;
        var hasUnmeasuredWarning = result.Warnings.Any(
            warning => warning.Code is "seam-unmeasurable" or "gate-not-run");
        var hasDisplacementWarning = result.Warnings.Any(warning => warning.Code == "seam-displacement");
        if (gate.MaxPx is null)
        {
            if (!hasUnmeasuredWarning || result.Record.OverLine || hasDisplacementWarning)
            {
                throw Violation("InvalidPayload", "A gate that measured nothing has a warning that says so, is not over the line and has no displacement warning.");
            }
        }
        else
        {
            if (hasUnmeasuredWarning ||
                result.Record.OverLine != (gate.MaxPx > gate.LinePx) ||
                hasDisplacementWarning != (gate.MaxPx > tolerance.Px))
            {
                throw Violation("InvalidPayload", "The over-the-line mark and the displacement warning do not follow the gate and the tolerance.");
            }
        }
    }

    // ---- reading helpers --------------------------------------------------------------------------

    /// <summary>The object must have exactly these fields: none missing, none extra, none repeated.</summary>
    private static Dictionary<string, JsonElement> ReadExactObject(JsonElement element, params string[] names)
    {
        if (element.ValueKind != JsonValueKind.Object)
        {
            throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.InvalidFieldType, "An object was expected.");
        }

        var fields = new Dictionary<string, JsonElement>(StringComparer.Ordinal);
        foreach (var property in element.EnumerateObject())
        {
            if (!names.Contains(property.Name, StringComparer.Ordinal) || !fields.TryAdd(property.Name, property.Value))
            {
                throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.UnexpectedField, "A field is not part of the agreement or is repeated.");
            }
        }

        if (fields.Count != names.Length)
        {
            throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.UnexpectedField, "A field of the agreement is missing.");
        }

        return fields;
    }

    private static string ReadString(JsonElement element, string name) =>
        element.ValueKind == JsonValueKind.String
            ? element.GetString() ?? string.Empty
            : throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.InvalidFieldType, $"The field '{name}' is not a string.");

    // An integer of the wire: 0 or a digit string without a sign, a point, an exponent or a leading zero, not larger
    // than 2,147,483,647.
    private static int ReadInt(JsonElement element, string name) =>
        IsStrictInteger(element, out var value)
            ? value
            : throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.InvalidFieldType, $"The field '{name}' is not an integer.");

    private static bool IsStrictInteger(JsonElement element, out int value)
    {
        value = 0;
        return element.ValueKind == JsonValueKind.Number &&
            IntegerPattern().IsMatch(element.GetRawText()) &&
            element.TryGetInt32(out value);
    }

    // A measure of pixels: a decimal number written as the document says, compared as a decimal and never as a
    // binary floating point number.
    private static decimal ReadMeasure(JsonElement element, string name)
    {
        if (element.ValueKind != JsonValueKind.Number)
        {
            throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.InvalidFieldType, $"The field '{name}' is not a number.");
        }

        if (!MeasurePattern().IsMatch(element.GetRawText()))
        {
            throw Violation("InvalidPayload", $"The field '{name}' is not a pixel measure of the allowed form.");
        }

        return decimal.Parse(element.GetRawText(), NumberStyles.AllowDecimalPoint, CultureInfo.InvariantCulture);
    }

    private static bool ReadBool(JsonElement element, string name) =>
        element.ValueKind is JsonValueKind.True or JsonValueKind.False
            ? element.GetBoolean()
            : throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.InvalidFieldType, $"The field '{name}' is not a boolean.");

    /// <summary>The index of the word in the closed set; a word that is not in it is a violation. The enums keep the order of the set.</summary>
    private static int ReadChoice(JsonElement element, string name, IReadOnlyList<string> words)
    {
        var text = ReadString(element, name);
        for (var index = 0; index < words.Count; index++)
        {
            if (string.Equals(words[index], text, StringComparison.Ordinal))
            {
                return index;
            }
        }

        throw Violation("InvalidPayload", $"The field '{name}' is not one of the agreed codes.");
    }

    private static List<JsonElement> ReadArray(JsonElement element, string name)
    {
        if (element.ValueKind != JsonValueKind.Array)
        {
            throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.InvalidFieldType, $"The field '{name}' is not an array.");
        }

        return [.. element.EnumerateArray()];
    }

    private static List<string> ReadStringArray(JsonElement element, string name) =>
        [.. ReadArray(element, name).Select(item => ReadString(item, name))];

    /// <summary>Rows of <c>{kind, text}</c>: the kind is an open set of letters, the text follows the sentence rules.</summary>
    private static List<WpdV4Row> ReadRows(JsonElement element, string name, bool allowAlias)
    {
        var elements = ReadArray(element, name);
        if (elements.Count > WpdCameraAgentProtocolV4.MaximumRows)
        {
            throw Violation("InvalidPayload", "A list of rows has more rows than the agreed limit.");
        }

        var rows = new List<WpdV4Row>(elements.Count);
        foreach (var rowElement in elements)
        {
            var row = ReadExactObject(rowElement, "kind", "text");
            var kind = ReadString(row["kind"], "kind");
            if (!IsValidRowKind(kind))
            {
                throw Violation("InvalidPayload", "A row kind is not 1 to 32 letters.");
            }

            rows.Add(new WpdV4Row
            {
                Kind = kind,
                Text = allowAlias ? ReadHoldText(row["text"], "text") : ReadDisplayText(row["text"], "text", allowEmpty: false),
            });
        }

        return rows;
    }

    /// <summary>A text: bounded, no control characters, and no path, no identifier, no time and no run ID.</summary>
    private static string ReadText(JsonElement element, string name, int maximumBytes)
    {
        var text = ReadString(element, name);
        if (Encoding.UTF8.GetByteCount(text) > maximumBytes ||
            text.Any(character => character < 0x20 || character == 0x7F) ||
            TextCarriesForbiddenContent(text))
        {
            throw Violation("InvalidPayload", $"The text '{name}' is too long, has a control character, or carries a path or an identifier.");
        }

        return text;
    }

    /// <summary>A sentence of the display: no camera alias either.</summary>
    private static string ReadDisplayText(JsonElement element, string name, bool allowEmpty)
    {
        var text = ReadText(element, name, WpdCameraAgentProtocolV4.MaximumTextBytes);
        if ((text.Length == 0 && !allowEmpty) || CamAliasPattern().IsMatch(text))
        {
            throw Violation("InvalidPayload", $"The text '{name}' is empty where it may not be, or names a camera alias.");
        }

        return text;
    }

    /// <summary>A sentence of a hold: it may name its camera (the name of the button is the same word). It is never empty.</summary>
    private static string ReadHoldText(JsonElement element, string name)
    {
        var text = ReadText(element, name, WpdCameraAgentProtocolV4.MaximumTextBytes);
        if (text.Length == 0)
        {
            throw Violation("InvalidPayload", $"The text '{name}' is empty where it may not be.");
        }

        return text;
    }

    private static int EncodedLength(int byteCount) => (byteCount + 2) / 3 * 4;

    private static bool IsStandardBase64(string text)
    {
        var padding = 0;
        for (var index = 0; index < text.Length; index++)
        {
            var character = text[index];
            if (character == '=')
            {
                // Padding is the last one or two characters, and only there.
                if (index < text.Length - 2)
                {
                    return false;
                }

                padding++;
            }
            else if (padding > 0 ||
                !(char.IsAsciiLetterOrDigit(character) || character is '+' or '/'))
            {
                return false;
            }
        }

        return true;
    }

    // ---- writing helpers --------------------------------------------------------------------------

    private static void RequirePressId(string pressId)
    {
        if (!IsValidPressId(pressId))
        {
            throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.InvalidPressId, "A press ID is 32 lower-case hex digits and not all zero.");
        }
    }

    private static string PressName(WpdV4Press press) =>
        Enum.IsDefined(press)
            ? WpdCameraAgentProtocolV4.PressNames.Required[(int)press]
            : throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.UnknownPress, "The press is not in the stage 4 table.");

    private static string ShotName(WpdV4Shot shot) =>
        Enum.IsDefined(shot)
            ? WpdCameraAgentProtocolV4.ShotNames[(int)shot]
            : throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.InvalidFieldType, "The shot is not in the shot table.");

    private static string DecisionName(WpdV4Decision decision) =>
        Enum.IsDefined(decision)
            ? WpdCameraAgentProtocolV4.DecisionNames[(int)decision]
            : throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.InvalidFieldType, "The decision is not in the decision table.");

    private static string DirectionName(WpdV4StepDirection direction) =>
        Enum.IsDefined(direction)
            ? WpdCameraAgentProtocolV4.DirectionNames[(int)direction]
            : throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.UnknownDirection, "The direction is not in the direction table.");

    private static string SizeName(WpdV4StepSize size) =>
        Enum.IsDefined(size)
            ? WpdCameraAgentProtocolV4.StepSizeNames[(int)size]
            : throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.UnknownStepSize, "The step size is not in the size table.");

    private static string Serialize(string requestId, string operation, Action<Utf8JsonWriter> writePayload)
    {
        DualBindingCameraAgentProtocolCodec.ValidateRequestId(requestId);

        using var buffer = new MemoryStream();
        using (var writer = new Utf8JsonWriter(buffer))
        {
            writer.WriteStartObject();
            writer.WriteString("schemaVersion", WpdCameraAgentProtocolV4.SchemaVersion);
            writer.WriteBoolean("simulation", false);
            writer.WriteString("marker", WpdCameraAgentProtocolV4.Marker);
            writer.WriteString("requestId", requestId);
            writer.WriteString("operation", operation);
            writer.WritePropertyName("payload");
            writer.WriteStartObject();
            writePayload(writer);
            writer.WriteEndObject();
            writer.WriteEndObject();
        }

        var json = Encoding.UTF8.GetString(buffer.ToArray());
        if (Encoding.UTF8.GetByteCount(json) > WpdCameraAgentProtocolV4.MaximumRequestBytes)
        {
            throw Violation(WpdCameraAgentProtocolV4.RefusalCodes.RequestTooLarge, "The request is larger than the limit.");
        }

        return json;
    }

    private static HardwareProtocolViolationException Violation(
        string errorCode,
        string message,
        Exception? innerException = null) =>
        DualBindingCameraAgentProtocolCodec.Violation(errorCode, message, innerException);
}
