using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// Client side of <c>a0.camera-agent.wpd-dual.v1</c> (Issue #351, stage 1): the pipe agreement between
/// the operator app and the WPD dual Live View Camera Agent. The wire format and the evaluation order
/// are described in <c>docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V1.md</c>; the samples under
/// <c>tests/fixtures/wpd-camera-agent-v1</c> are read by this codec's tests and by the C++ codec's tests.
/// </summary>
/// <remarks>
/// <para>
/// Four operations only: <c>hello</c>, <c>state</c>, <c>press</c> (StartLive, StopLive) and
/// <c>frame</c>. Nothing in this schema reaches the camera body; the Agent decides what a press does.
/// </para>
/// <para>
/// Unlike the older Camera Agent codecs, a response with a field this document does not list, a missing
/// field, a repeated field, a result code that does not belong to the operation, or a text that carries a
/// path or a device identifier is a protocol violation, not something to skip. The caller treats a
/// violation as an Agent that broke its agreement.
/// </para>
/// </remarks>
public static class WpdCameraAgentProtocol
{
    public const string SchemaVersion = "a0.camera-agent.wpd-dual.v1";

    public const string Marker = "WpdDual";

    /// <summary>The only value of <c>stage</c> this schema version reports.</summary>
    public const int Stage = 1;

    public const int MaximumRequestBytes = 64 * 1024;
    public const int MaximumResponseBytes = 1024 * 1024;
    public const int MaximumJsonDepth = 32;
    public const int MaximumCameraCount = 8;

    /// <summary>Longest <c>reason</c> or <c>failureText</c>, in UTF-8 bytes.</summary>
    public const int MaximumTextBytes = 512;

    /// <summary>Longest refusal <c>detail</c>, in UTF-8 bytes.</summary>
    public const int MaximumDetailBytes = 256;

    /// <summary>JPEG bytes before base64.</summary>
    public const int MaximumFrameBytes = 256 * 1024;

    public const int MaximumFrameDimension = 1024;

    /// <summary>The <c>requestId</c> an answer carries when the Agent could not read the request's own.</summary>
    public const string RejectedRequestId = "rejected";

    public static class Operations
    {
        public const string Hello = "hello";
        public const string State = "state";
        public const string Press = "press";
        public const string Frame = "frame";
    }

    public static class PressNames
    {
        public const string StartLive = "StartLive";
        public const string StopLive = "StopLive";

        /// <summary>The press table, in the order <c>hello</c> and <c>state</c> report it.</summary>
        public static IReadOnlyList<string> Required { get; } = Array.AsReadOnly([StartLive, StopLive]);
    }

    public static class CameraStateNames
    {
        public const string Stopped = "stopped";
        public const string Starting = "starting";
        public const string Live = "live";
        public const string Stopping = "stopping";
        public const string Failed = "failed";
    }

    public static class ResultCodes
    {
        public const string Hello = "AgentHello";
        public const string State = "AgentState";
        public const string PressAccepted = "PressAccepted";
        public const string LiveFrame = "LiveFrame";
    }

    /// <summary>Refusal codes the document defines. Any other code in an answer is a violation.</summary>
    public static class RefusalCodes
    {
        public const string RequestTooLarge = "RequestTooLarge";
        public const string MalformedEnvelope = "MalformedEnvelope";
        public const string UnexpectedField = "UnexpectedField";
        public const string InvalidFieldType = "InvalidFieldType";
        public const string ProtocolRequired = "WpdDualProtocolRequired";
        public const string InvalidRequestId = "InvalidRequestId";
        public const string UnsupportedOperation = "UnsupportedOperation";
        public const string UnknownPress = "UnknownPress";
        public const string InvalidPressId = "InvalidPressId";
        public const string UnknownCameraAlias = "UnknownCameraAlias";
        public const string PressAlreadySeen = "PressAlreadySeen";
        public const string PressIdTableFull = "PressIdTableFull";
        public const string PressNotAllowed = "PressNotAllowed";
        public const string FrameUnavailable = "LiveViewFrameUnavailable";
        public const string FrameTooLarge = "LiveViewFrameTooLarge";
        public const string AgentFailure = "AgentFailure";
    }
}

/// <summary>The two presses of stage 1. A resume is a StartLive after a confirmed stop and close.</summary>
public enum WpdPress
{
    StartLive,
    StopLive,
}

public enum WpdCameraState
{
    Stopped,
    Starting,
    Live,
    Stopping,
    Failed,
}

/// <summary>A typed refusal from the Agent. It is an answer the Agent chose to give, not a violation.</summary>
public sealed record WpdCameraAgentRefusal
{
    public required string ResultCode { get; init; }

    /// <summary>Fixed English sentence for the code. Never echoes the request.</summary>
    public required string Detail { get; init; }
}

/// <summary>Success value or a typed refusal. Exactly one is present.</summary>
public sealed record WpdCameraAgentReply<T> where T : class
{
    private WpdCameraAgentReply(T? value, WpdCameraAgentRefusal? refusal)
    {
        Value = value;
        Refusal = refusal;
    }

    public T? Value { get; }

    public WpdCameraAgentRefusal? Refusal { get; }

    public bool Succeeded => Value is not null;

    public static WpdCameraAgentReply<T> Accepted(T value) => new(value, null);

    public static WpdCameraAgentReply<T> Refused(WpdCameraAgentRefusal refusal) => new(null, refusal);
}

public sealed record WpdHelloResult
{
    public required int Stage { get; init; }

    /// <summary>Registered camera aliases, 1 to 8, no duplicates. Every later alias must be one of them.</summary>
    public required IReadOnlyList<string> Cameras { get; init; }

    public required IReadOnlyList<string> Presses { get; init; }
}

public sealed record WpdCameraStatus
{
    public required string Alias { get; init; }
    public required WpdCameraState State { get; init; }
    public required int FrameCount { get; init; }

    /// <summary>Null exactly when <see cref="FrameCount"/> is 0.</summary>
    public required int? FrameAgeMs { get; init; }

    /// <summary>Non-empty exactly when <see cref="State"/> is Failed.</summary>
    public required string FailureText { get; init; }
}

public sealed record WpdPressStatus
{
    public required WpdPress Press { get; init; }
    public required bool Allowed { get; init; }

    /// <summary>Non-empty exactly when <see cref="Allowed"/> is false.</summary>
    public required string Reason { get; init; }
}

public sealed record WpdStateResult
{
    public required IReadOnlyList<WpdCameraStatus> Cameras { get; init; }
    public required IReadOnlyList<WpdPressStatus> Presses { get; init; }
}

/// <summary>
/// The Agent took the press and entered its procedure. This does not say the live view is running or
/// stopped; the next <c>state</c> does.
/// </summary>
public sealed record WpdPressResult
{
    public required WpdPress Press { get; init; }
    public required string PressId { get; init; }
}

public sealed record WpdFrameResult
{
    public required string CameraAlias { get; init; }
    public required int FrameNumber { get; init; }

    /// <summary>Declared by the Agent from its own decode. The declared range was checked; the JPEG was not read.</summary>
    public required int Width { get; init; }

    public required int Height { get; init; }

    /// <summary>Held only long enough to display. Never written anywhere. Starts with FF D8 and ends with FF D9.</summary>
    public required byte[] Jpeg { get; init; }
}

public static partial class WpdCameraAgentProtocolCodec
{
    private static readonly string[] RejectedAnswerCodes =
    [
        WpdCameraAgentProtocol.RefusalCodes.RequestTooLarge,
        WpdCameraAgentProtocol.RefusalCodes.MalformedEnvelope,
        WpdCameraAgentProtocol.RefusalCodes.UnexpectedField,
        WpdCameraAgentProtocol.RefusalCodes.InvalidFieldType,
        WpdCameraAgentProtocol.RefusalCodes.ProtocolRequired,
        WpdCameraAgentProtocol.RefusalCodes.InvalidRequestId,
    ];

    private static readonly string[] CommonRefusalCodes =
    [
        WpdCameraAgentProtocol.RefusalCodes.RequestTooLarge,
        WpdCameraAgentProtocol.RefusalCodes.MalformedEnvelope,
        WpdCameraAgentProtocol.RefusalCodes.UnexpectedField,
        WpdCameraAgentProtocol.RefusalCodes.InvalidFieldType,
        WpdCameraAgentProtocol.RefusalCodes.ProtocolRequired,
        WpdCameraAgentProtocol.RefusalCodes.InvalidRequestId,
        WpdCameraAgentProtocol.RefusalCodes.UnsupportedOperation,
        WpdCameraAgentProtocol.RefusalCodes.AgentFailure,
    ];

    private static readonly string[] PressRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocol.RefusalCodes.UnknownPress,
        WpdCameraAgentProtocol.RefusalCodes.InvalidPressId,
        WpdCameraAgentProtocol.RefusalCodes.PressAlreadySeen,
        WpdCameraAgentProtocol.RefusalCodes.PressIdTableFull,
        WpdCameraAgentProtocol.RefusalCodes.PressNotAllowed,
    ];

    private static readonly string[] FrameRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocol.RefusalCodes.UnknownCameraAlias,
        WpdCameraAgentProtocol.RefusalCodes.FrameUnavailable,
        WpdCameraAgentProtocol.RefusalCodes.FrameTooLarge,
    ];

    private static readonly string[] EnvelopeFields =
        ["schemaVersion", "simulation", "marker", "requestId", "success", "resultCode", "payload"];

    // Words the Agent must never put in a text: a path, a device identifier, a serial digest or the word for a
    // serial number, a PC name marker, a date or a time. The Agent checks the same things before it sends; the
    // client checks at least as broadly again so that a text that slipped through is not shown.
    [GeneratedRegex(
        @"\\|//|/Users/|/home/|usb#|vid_|serial|desktop-|[A-Za-z]:/|[0-9A-Fa-f]{32}|[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}|\d{4}[-/]\d{1,2}[-/]\d{1,2}|\d{4}\u5e74|\d{1,2}:\d{2}",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex ForbiddenTextPattern();

    // ---- requests ---------------------------------------------------------------------------------

    public static string CreateHelloRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocol.Operations.Hello, static _ => { });

    public static string CreateStateRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocol.Operations.State, static _ => { });

    public static string CreatePressRequest(string requestId, WpdPress press, string pressId)
    {
        var name = PressName(press);
        if (!IsValidPressId(pressId))
        {
            throw Violation(WpdCameraAgentProtocol.RefusalCodes.InvalidPressId, "A press ID is 32 lower-case hex digits and not all zero.");
        }

        return Serialize(requestId, WpdCameraAgentProtocol.Operations.Press, writer =>
        {
            writer.WriteString("press", name);
            writer.WriteString("pressId", pressId);
        });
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
            throw Violation(WpdCameraAgentProtocol.RefusalCodes.UnknownCameraAlias, "The camera alias is not one the Agent registered.");
        }

        return Serialize(requestId, WpdCameraAgentProtocol.Operations.Frame, writer =>
            writer.WriteString("cameraAlias", cameraAlias));
    }

    /// <summary>A new press ID: a new GUID as 32 lower-case hex digits ("N" format).</summary>
    public static string NewPressId()
    {
        while (true)
        {
            var id = Guid.NewGuid().ToString("N");
            if (IsValidPressId(id))
            {
                return id;
            }
        }
    }

    /// <summary><c>CAM-</c> and one upper-case ASCII letter. Case matters.</summary>
    public static bool IsValidAlias(string? alias) =>
        alias is { Length: 5 } && alias.StartsWith("CAM-", StringComparison.Ordinal) && alias[4] is >= 'A' and <= 'Z';

    /// <summary>32 lower-case hex digits, not all zero.</summary>
    public static bool IsValidPressId(string? pressId)
    {
        if (pressId is not { Length: 32 })
        {
            return false;
        }

        var anyNonZero = false;
        foreach (var character in pressId)
        {
            if (character is not (>= '0' and <= '9' or >= 'a' and <= 'f'))
            {
                return false;
            }

            anyNonZero |= character != '0';
        }

        return anyNonZero;
    }

    // ---- responses --------------------------------------------------------------------------------

    public static WpdCameraAgentReply<WpdHelloResult> DeserializeHelloResponse(string json, string expectedRequestId)
    {
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdCameraAgentReply<WpdHelloResult>.Refused(
                ReadRefusal(envelope, CommonRefusalCodes));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocol.ResultCodes.Hello);
        var fields = ReadExactObject(envelope.Payload, "stage", "cameras", "presses");
        var stage = ReadInt(fields["stage"], "stage");
        if (stage != WpdCameraAgentProtocol.Stage)
        {
            throw Violation("InvalidPayload", "The Agent reports a stage this client does not speak.");
        }

        var cameras = ReadStringArray(fields["cameras"], "cameras");
        if (cameras.Count is < 1 or > WpdCameraAgentProtocol.MaximumCameraCount ||
            cameras.Any(alias => !IsValidAlias(alias)) ||
            cameras.Distinct(StringComparer.Ordinal).Count() != cameras.Count)
        {
            throw Violation("InvalidPayload", "The camera list is empty, too long, repeated or not made of camera aliases.");
        }

        var presses = ReadStringArray(fields["presses"], "presses");
        if (!presses.SequenceEqual(WpdCameraAgentProtocol.PressNames.Required, StringComparer.Ordinal))
        {
            throw Violation("InvalidPayload", "The press table is not the stage 1 table.");
        }

        return WpdCameraAgentReply<WpdHelloResult>.Accepted(new WpdHelloResult
        {
            Stage = stage,
            Cameras = cameras,
            Presses = presses,
        });
    }

    public static WpdCameraAgentReply<WpdStateResult> DeserializeStateResponse(
        string json,
        string expectedRequestId,
        IReadOnlyList<string> registeredAliases)
    {
        ArgumentNullException.ThrowIfNull(registeredAliases);
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdCameraAgentReply<WpdStateResult>.Refused(
                ReadRefusal(envelope, CommonRefusalCodes));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocol.ResultCodes.State);
        var fields = ReadExactObject(envelope.Payload, "cameras", "presses");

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
        if (pressElements.Count != WpdCameraAgentProtocol.PressNames.Required.Count)
        {
            throw Violation("InvalidPayload", "The state does not list exactly the stage 1 presses.");
        }

        var presses = new List<WpdPressStatus>(pressElements.Count);
        for (var index = 0; index < pressElements.Count; index++)
        {
            presses.Add(ReadPressStatus(pressElements[index], WpdCameraAgentProtocol.PressNames.Required[index]));
        }

        return WpdCameraAgentReply<WpdStateResult>.Accepted(new WpdStateResult
        {
            Cameras = cameras,
            Presses = presses,
        });
    }

    public static WpdCameraAgentReply<WpdPressResult> DeserializePressResponse(
        string json,
        string expectedRequestId,
        WpdPress expectedPress,
        string expectedPressId)
    {
        var expectedName = PressName(expectedPress);
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdCameraAgentReply<WpdPressResult>.Refused(
                ReadRefusal(envelope, PressRefusalCodes));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocol.ResultCodes.PressAccepted);
        var fields = ReadExactObject(envelope.Payload, "press", "pressId");
        if (!string.Equals(ReadString(fields["press"], "press"), expectedName, StringComparison.Ordinal) ||
            !string.Equals(ReadString(fields["pressId"], "pressId"), expectedPressId, StringComparison.Ordinal))
        {
            // An acceptance that names a different press is not an acceptance of this one.
            throw Violation("InvalidPayload", "The Agent accepted a press other than the one that was sent.");
        }

        return WpdCameraAgentReply<WpdPressResult>.Accepted(new WpdPressResult
        {
            Press = expectedPress,
            PressId = expectedPressId,
        });
    }

    public static WpdCameraAgentReply<WpdFrameResult> DeserializeFrameResponse(
        string json,
        string expectedRequestId,
        string expectedAlias)
    {
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdCameraAgentReply<WpdFrameResult>.Refused(
                ReadRefusal(envelope, FrameRefusalCodes));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocol.ResultCodes.LiveFrame);
        var fields = ReadExactObject(
            envelope.Payload, "cameraAlias", "frameNumber", "width", "height", "frameBytes", "frameBase64");

        // Everything cheap is checked first, so that a frame that breaks the agreement is not decoded and
        // never reaches an image decoder.
        if (!string.Equals(ReadString(fields["cameraAlias"], "cameraAlias"), expectedAlias, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The frame is not from the camera that was asked for.");
        }

        var frameNumber = ReadInt(fields["frameNumber"], "frameNumber");
        var width = ReadInt(fields["width"], "width");
        var height = ReadInt(fields["height"], "height");
        var frameBytes = ReadInt(fields["frameBytes"], "frameBytes");
        if (frameNumber < 1 ||
            width is < 1 or > WpdCameraAgentProtocol.MaximumFrameDimension ||
            height is < 1 or > WpdCameraAgentProtocol.MaximumFrameDimension ||
            frameBytes is < 4 or > WpdCameraAgentProtocol.MaximumFrameBytes)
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

        return WpdCameraAgentReply<WpdFrameResult>.Accepted(new WpdFrameResult
        {
            CameraAlias = expectedAlias,
            FrameNumber = frameNumber,
            Width = width,
            Height = height,
            Jpeg = jpeg,
        });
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
        if (string.IsNullOrEmpty(json) ||
            Encoding.UTF8.GetByteCount(json) > WpdCameraAgentProtocol.MaximumResponseBytes)
        {
            throw Violation(WpdCameraAgentProtocol.RefusalCodes.MalformedEnvelope, "The response size is invalid.");
        }

        JsonDocument document;
        try
        {
            document = JsonDocument.Parse(json, new JsonDocumentOptions
            {
                AllowTrailingCommas = false,
                CommentHandling = JsonCommentHandling.Disallow,
                MaxDepth = WpdCameraAgentProtocol.MaximumJsonDepth,
            });
        }
        catch (JsonException exception)
        {
            throw Violation(WpdCameraAgentProtocol.RefusalCodes.MalformedEnvelope, "The response is malformed.", exception);
        }

        try
        {
            var root = document.RootElement;
            if (root.ValueKind != JsonValueKind.Object)
            {
                throw Violation(WpdCameraAgentProtocol.RefusalCodes.MalformedEnvelope, "The response is not an object.");
            }

            var fields = ReadExactObject(root, EnvelopeFields);

            if (fields["simulation"].ValueKind is not (JsonValueKind.True or JsonValueKind.False) ||
                fields["success"].ValueKind is not (JsonValueKind.True or JsonValueKind.False))
            {
                throw Violation(WpdCameraAgentProtocol.RefusalCodes.InvalidFieldType, "An envelope field has the wrong type.");
            }

            if (!string.Equals(ReadString(fields["schemaVersion"], "schemaVersion"), WpdCameraAgentProtocol.SchemaVersion, StringComparison.Ordinal) ||
                !string.Equals(ReadString(fields["marker"], "marker"), WpdCameraAgentProtocol.Marker, StringComparison.Ordinal) ||
                fields["simulation"].GetBoolean())
            {
                throw Violation(
                    WpdCameraAgentProtocol.RefusalCodes.ProtocolRequired,
                    "The response is not the WPD dual v1 protocol.");
            }

            var requestId = ReadString(fields["requestId"], "requestId");
            var success = fields["success"].GetBoolean();
            var resultCode = ReadString(fields["resultCode"], "resultCode");
            var payload = fields["payload"];
            if (payload.ValueKind != JsonValueKind.Object)
            {
                throw Violation(WpdCameraAgentProtocol.RefusalCodes.InvalidFieldType, "The payload must be an object.");
            }

            var echoesRequest = string.Equals(requestId, expectedRequestId, StringComparison.Ordinal);
            var isRejectedAnswer = !success &&
                string.Equals(requestId, WpdCameraAgentProtocol.RejectedRequestId, StringComparison.Ordinal) &&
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

    private static WpdCameraAgentRefusal ReadRefusal(ParsedEnvelope envelope, string[] allowedCodes)
    {
        if (!allowedCodes.Contains(envelope.ResultCode, StringComparer.Ordinal))
        {
            // A code this document does not define for this operation is not a refusal to interpret.
            throw Violation("UnexpectedResultCode", "The refusal code is not defined for this operation.");
        }

        var fields = ReadExactObject(envelope.Payload, "detail");
        var detail = ReadText(fields["detail"], "detail", WpdCameraAgentProtocol.MaximumDetailBytes);
        return new WpdCameraAgentRefusal { ResultCode = envelope.ResultCode, Detail = detail };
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

        var failureText = ReadText(fields["failureText"], "failureText", WpdCameraAgentProtocol.MaximumTextBytes);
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

    private static WpdPressStatus ReadPressStatus(JsonElement element, string expectedName)
    {
        var fields = ReadExactObject(element, "press", "allowed", "reason");
        if (!string.Equals(ReadString(fields["press"], "press"), expectedName, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The state lists the presses in a different order than hello.");
        }

        if (fields["allowed"].ValueKind is not (JsonValueKind.True or JsonValueKind.False))
        {
            throw Violation(WpdCameraAgentProtocol.RefusalCodes.InvalidFieldType, "The press permission is not a boolean.");
        }

        var allowed = fields["allowed"].GetBoolean();
        var reason = ReadText(fields["reason"], "reason", WpdCameraAgentProtocol.MaximumTextBytes);
        if (allowed == (reason.Length > 0))
        {
            throw Violation("InvalidPayload", "The reason is present exactly when the press is not allowed.");
        }

        return new WpdPressStatus
        {
            Press = expectedName == WpdCameraAgentProtocol.PressNames.StartLive ? WpdPress.StartLive : WpdPress.StopLive,
            Allowed = allowed,
            Reason = reason,
        };
    }

    // ---- reading helpers --------------------------------------------------------------------------

    /// <summary>The object must have exactly these fields: none missing, none extra, none repeated.</summary>
    private static Dictionary<string, JsonElement> ReadExactObject(JsonElement element, params string[] names)
    {
        if (element.ValueKind != JsonValueKind.Object)
        {
            throw Violation(WpdCameraAgentProtocol.RefusalCodes.InvalidFieldType, "An object was expected.");
        }

        var fields = new Dictionary<string, JsonElement>(StringComparer.Ordinal);
        foreach (var property in element.EnumerateObject())
        {
            if (!names.Contains(property.Name, StringComparer.Ordinal) || !fields.TryAdd(property.Name, property.Value))
            {
                throw Violation(WpdCameraAgentProtocol.RefusalCodes.UnexpectedField, "A field is not part of the agreement or is repeated.");
            }
        }

        if (fields.Count != names.Length)
        {
            throw Violation(WpdCameraAgentProtocol.RefusalCodes.UnexpectedField, "A field of the agreement is missing.");
        }

        return fields;
    }

    private static string ReadString(JsonElement element, string name) =>
        element.ValueKind == JsonValueKind.String
            ? element.GetString() ?? string.Empty
            : throw Violation(WpdCameraAgentProtocol.RefusalCodes.InvalidFieldType, $"The field '{name}' is not a string.");

    private static int ReadInt(JsonElement element, string name) =>
        element.ValueKind == JsonValueKind.Number && element.TryGetInt32(out var value)
            ? value
            : throw Violation(WpdCameraAgentProtocol.RefusalCodes.InvalidFieldType, $"The field '{name}' is not an integer.");

    private static List<JsonElement> ReadArray(JsonElement element, string name)
    {
        if (element.ValueKind != JsonValueKind.Array)
        {
            throw Violation(WpdCameraAgentProtocol.RefusalCodes.InvalidFieldType, $"The field '{name}' is not an array.");
        }

        return [.. element.EnumerateArray()];
    }

    private static List<string> ReadStringArray(JsonElement element, string name) =>
        [.. ReadArray(element, name).Select(item => ReadString(item, name))];

    /// <summary>A display text: bounded, no control characters, and no path or identifier.</summary>
    private static string ReadText(JsonElement element, string name, int maximumBytes)
    {
        var text = ReadString(element, name);
        if (Encoding.UTF8.GetByteCount(text) > maximumBytes ||
            text.Any(character => character < 0x20 || character == 0x7F) ||
            ForbiddenTextPattern().IsMatch(text))
        {
            throw Violation("InvalidPayload", $"The text '{name}' is too long, has a control character, or carries a path or an identifier.");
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

    private static string PressName(WpdPress press) => press switch
    {
        WpdPress.StartLive => WpdCameraAgentProtocol.PressNames.StartLive,
        WpdPress.StopLive => WpdCameraAgentProtocol.PressNames.StopLive,
        _ => throw Violation(WpdCameraAgentProtocol.RefusalCodes.UnknownPress, "The press is not in the stage 1 table."),
    };

    private static string Serialize(string requestId, string operation, Action<Utf8JsonWriter> writePayload)
    {
        DualBindingCameraAgentProtocolCodec.ValidateRequestId(requestId);

        using var buffer = new MemoryStream();
        using (var writer = new Utf8JsonWriter(buffer))
        {
            writer.WriteStartObject();
            writer.WriteString("schemaVersion", WpdCameraAgentProtocol.SchemaVersion);
            writer.WriteBoolean("simulation", false);
            writer.WriteString("marker", WpdCameraAgentProtocol.Marker);
            writer.WriteString("requestId", requestId);
            writer.WriteString("operation", operation);
            writer.WritePropertyName("payload");
            writer.WriteStartObject();
            writePayload(writer);
            writer.WriteEndObject();
            writer.WriteEndObject();
        }

        var json = Encoding.UTF8.GetString(buffer.ToArray());
        if (Encoding.UTF8.GetByteCount(json) > WpdCameraAgentProtocol.MaximumRequestBytes)
        {
            throw Violation(WpdCameraAgentProtocol.RefusalCodes.RequestTooLarge, "The request is larger than the limit.");
        }

        return json;
    }

    private static HardwareProtocolViolationException Violation(
        string errorCode,
        string message,
        Exception? innerException = null) =>
        DualBindingCameraAgentProtocolCodec.Violation(errorCode, message, innerException);
}
