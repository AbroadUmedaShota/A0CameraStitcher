using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// Client side of <c>a0.camera-agent.wpd-dual.v2</c> (Issue #351, stage 2): the pipe agreement between the
/// operator app and the WPD dual Live View Camera Agent, with the composite picture, the hand steps of the
/// placement and the body level rows. The wire format and the evaluation order are described in
/// <c>docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V2.md</c>; the samples under <c>tests/fixtures/wpd-camera-agent-v2</c>
/// are read by this codec's tests and by the C++ codec's tests.
/// </summary>
/// <remarks>
/// <para>
/// This codec is not used by the app yet. It does not replace <see cref="WpdCameraAgentProtocolCodec"/>, which
/// speaks <c>a0.camera-agent.wpd-dual.v1</c> and is not changed: the two refuse each other's bytes at the
/// protocol identity check. The stage 2 change that connects the client and the Agent is the one that uses it.
/// </para>
/// <para>
/// As in v1, a response with a field this document does not list, a missing field, a repeated field, a result
/// code that does not belong to the operation, a refusal sentence other than the fixed one of its code, or a
/// text that carries a path or a device identifier is a protocol violation, not something to skip. The
/// sentences of the composite display, the levels, the amounts and the reasons do not name a camera alias
/// either (they use the position words that the Agent makes).
/// </para>
/// </remarks>
public static class WpdCameraAgentProtocolV2
{
    public const string SchemaVersion = "a0.camera-agent.wpd-dual.v2";

    public const string Marker = "WpdDual";

    /// <summary>The only value of <c>stage</c> this schema version reports.</summary>
    public const int Stage = 2;

    public const int MaximumRequestBytes = 64 * 1024;
    public const int MaximumResponseBytes = 1024 * 1024;
    public const int MaximumJsonDepth = 32;
    public const int MaximumCameraCount = 8;

    /// <summary>Longest sentence of a state or a hello, in UTF-8 bytes.</summary>
    public const int MaximumTextBytes = 512;

    /// <summary>Longest refusal <c>detail</c>, in UTF-8 bytes.</summary>
    public const int MaximumDetailBytes = 256;

    public const int MaximumFrameBytes = 256 * 1024;
    public const int MaximumFrameDimension = 1024;

    public const int MaximumCompositeFrameBytes = 256 * 1024;
    public const int MaximumCompositeFrameDimension = 1024;
    public const int MaximumCompositeRows = 16;
    public const int MaximumRowKindLength = 32;

    /// <summary>The largest value of a counter on the wire (serials, frame numbers).</summary>
    public const int MaximumCounter = int.MaxValue;

    /// <summary>The <c>requestId</c> an answer carries when the Agent could not read the request's own.</summary>
    public const string RejectedRequestId = "rejected";

    public static class Operations
    {
        public const string Hello = "hello";
        public const string State = "state";
        public const string Press = "press";
        public const string Frame = "frame";
        public const string CompositeFrame = "compositeFrame";
    }

    public static class PressNames
    {
        public const string StartLive = "StartLive";
        public const string StopLive = "StopLive";
        public const string StepPosition = "StepPosition";

        /// <summary>The press table, in the order <c>hello</c> and <c>state</c> report it.</summary>
        public static IReadOnlyList<string> Required { get; } = Array.AsReadOnly([StartLive, StopLive, StepPosition]);
    }

    /// <summary>The direction table of <c>hello</c>, in its fixed order. Case matters.</summary>
    public static IReadOnlyList<string> DirectionNames { get; } =
        Array.AsReadOnly(["left", "right", "up", "down", "rotateCcw", "rotateCw"]);

    /// <summary>The size table of <c>hello</c>, in its fixed order. Case matters.</summary>
    public static IReadOnlyList<string> StepSizeNames { get; } = Array.AsReadOnly(["fine", "coarse", "pixel"]);

    public static class ResultCodes
    {
        public const string Hello = "AgentHello";
        public const string State = "AgentState";
        public const string PressAccepted = "PressAccepted";
        public const string LiveFrame = "LiveFrame";
        public const string CompositeFrame = "CompositeFrame";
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
        public const string CompositeFrameUnavailable = "CompositeFrameUnavailable";
        public const string CompositeFrameTooLarge = "CompositeFrameTooLarge";
        public const string CameraNotMovable = "CameraNotMovable";
        public const string UnknownDirection = "UnknownDirection";
        public const string UnknownStepSize = "UnknownStepSize";
    }

    /// <summary>
    /// The one fixed sentence of each refusal code. A refusal whose <c>detail</c> is any other sentence (for
    /// example one that repeats a value of the request) is a violation.
    /// </summary>
    public static IReadOnlyDictionary<string, string> RefusalDetails { get; } =
        new Dictionary<string, string>(StringComparer.Ordinal)
        {
            [RefusalCodes.RequestTooLarge] = "the request is larger than the limit",
            [RefusalCodes.MalformedEnvelope] = "the request is not a well-formed protocol JSON object",
            [RefusalCodes.UnexpectedField] = "the payload has a field that is not part of the operation",
            [RefusalCodes.InvalidFieldType] = "a field has a type that is not allowed",
            [RefusalCodes.ProtocolRequired] = "the request is not the WPD dual v2 protocol for this host",
            [RefusalCodes.InvalidRequestId] = "the request id is not a valid request id",
            [RefusalCodes.UnsupportedOperation] = "the operation is not supported",
            [RefusalCodes.UnknownPress] = "the press is not in the press table",
            [RefusalCodes.InvalidPressId] = "the press id is not a valid press id",
            [RefusalCodes.UnknownCameraAlias] = "the camera alias is not a registered alias",
            [RefusalCodes.PressAlreadySeen] = "this press id was already used",
            [RefusalCodes.PressIdTableFull] = "the press id table is full",
            [RefusalCodes.PressNotAllowed] = "the press is not allowed in the current state",
            [RefusalCodes.FrameUnavailable] = "no decoded frame is available for this camera",
            [RefusalCodes.FrameTooLarge] = "the decoded frame is larger than the limit",
            [RefusalCodes.AgentFailure] = "the agent could not handle the request",
            [RefusalCodes.CompositeFrameUnavailable] = "no composite frame is available",
            [RefusalCodes.CompositeFrameTooLarge] = "the composite frame is larger than the limit",
            [RefusalCodes.CameraNotMovable] = "the camera is the reference camera and is not moved",
            [RefusalCodes.UnknownDirection] = "the direction is not in the direction table",
            [RefusalCodes.UnknownStepSize] = "the step size is not in the size table",
        };
}

/// <summary>The three presses of stage 2. A resume is a StartLive after a confirmed stop and close.</summary>
public enum WpdV2Press
{
    StartLive,
    StopLive,
    StepPosition,
}

/// <summary>The direction table of <c>hello</c>, in its order.</summary>
public enum WpdV2StepDirection
{
    Left,
    Right,
    Up,
    Down,
    RotateCcw,
    RotateCw,
}

/// <summary>The size table of <c>hello</c>, in its order. The client never sends an amount.</summary>
public enum WpdV2StepSize
{
    Fine,
    Coarse,
    Pixel,
}

public enum WpdV2CompositeStatus
{
    /// <summary>No composite picture can be shown.</summary>
    Unavailable,

    /// <summary>The picture of the current placement exists (it may still be waiting to be redrawn).</summary>
    Drawn,

    /// <summary>The current placement could not be drawn; the picture before it is still the newest.</summary>
    NotBuilt,
}

public enum WpdV2PlacementSource
{
    None,
    FixedCondition,
    Manual,
}

public enum WpdV2LevelMark
{
    None,
    Collecting,
    BodyUnverified,
}

/// <summary>
/// A camera that may be moved: its alias (what is sent) and the position word the screen shows. It is carried by
/// <c>state</c>, not by <c>hello</c>, because the word follows the condition.
/// </summary>
public sealed record WpdV2StepCamera
{
    public required string Alias { get; init; }

    /// <summary>The Agent's own words ("the video on the right"). Never names an alias. Shown as it is.</summary>
    public required string Text { get; init; }
}

public sealed record WpdV2StepSizeText
{
    public required WpdV2StepSize Size { get; init; }

    /// <summary>The amount of the step as a sentence. The client never sends an amount.</summary>
    public required string Text { get; init; }
}

public sealed record WpdV2HelloResult
{
    public required int Stage { get; init; }

    /// <summary>Registered camera aliases, 1 to 8, no duplicates. The first is the reference camera.</summary>
    public required IReadOnlyList<string> Cameras { get; init; }

    public required IReadOnlyList<string> Presses { get; init; }

    /// <summary>The aliases of the cameras that may be moved: <see cref="Cameras"/> without its first alias, in the same order.</summary>
    public required IReadOnlyList<string> MovableCameras { get; init; }

    public required IReadOnlyList<WpdV2StepSizeText> Sizes { get; init; }
}

public sealed record WpdV2PressStatus
{
    public required WpdV2Press Press { get; init; }
    public required bool Allowed { get; init; }

    /// <summary>Non-empty exactly when <see cref="Allowed"/> is false.</summary>
    public required string Reason { get; init; }
}

public sealed record WpdV2CompositeRow
{
    /// <summary>1 to 32 ASCII letters. An open set: a kind this client does not know is shown as it is.</summary>
    public required string Kind { get; init; }

    public required string Text { get; init; }
}

public sealed record WpdV2Composite
{
    public required WpdV2CompositeStatus Status { get; init; }

    /// <summary>Always true. There is no way to take the "unconfirmed" mark off in v2.</summary>
    public required bool Unconfirmed { get; init; }

    /// <summary>0 exactly when <see cref="Status"/> is Unavailable.</summary>
    public required int FrameNumber { get; init; }

    /// <summary>1 to 16 rows; the first is the "unconfirmed" row; no kind twice. Shown in this order, as they are.</summary>
    public required IReadOnlyList<WpdV2CompositeRow> Rows { get; init; }
}

public sealed record WpdV2Placement
{
    public required WpdV2PlacementSource Source { get; init; }

    /// <summary>0 while the source is None.</summary>
    public required int Serial { get; init; }
}

public sealed record WpdV2LevelEntry
{
    public required string Alias { get; init; }

    /// <summary>
    /// The Agent's own words for where the camera is ("the camera on the left"), made from the condition's camera
    /// order. Never empty, never names an alias, and not part of <see cref="Text"/>. Shown as the heading of the row.
    /// </summary>
    public required string Position { get; init; }

    public required WpdV2LevelMark Mark { get; init; }
    public required string Text { get; init; }
}

public sealed record WpdV2StateResult
{
    public required IReadOnlyList<WpdCameraStatus> Cameras { get; init; }
    public required IReadOnlyList<WpdV2PressStatus> Presses { get; init; }
    public required WpdV2Composite Composite { get; init; }
    public required WpdV2Placement Placement { get; init; }
    public required IReadOnlyList<WpdV2LevelEntry> Level { get; init; }

    /// <summary>
    /// The movable cameras with the words for them: the cameras of the accepted <c>hello</c> without the first, in
    /// the same order.
    /// </summary>
    public required IReadOnlyList<WpdV2StepCamera> StepCameras { get; init; }
}

/// <summary>
/// The Agent took the press and entered its procedure (or, as the expected value of a read, the press that was
/// sent). This does not say that the position changed; the next <c>state</c> and its rows do.
/// </summary>
public sealed record WpdV2PressResult
{
    public required WpdV2Press Press { get; init; }
    public required string PressId { get; init; }

    /// <summary>StepPosition only.</summary>
    public string? CameraAlias { get; init; }

    /// <summary>StepPosition only.</summary>
    public WpdV2StepDirection? Direction { get; init; }

    /// <summary>StepPosition only.</summary>
    public WpdV2StepSize? Size { get; init; }

    /// <summary>StepPosition only: the serial of the composite that was on the screen.</summary>
    public int? SeenSerial { get; init; }
}

public sealed record WpdV2CompositeFrameResult
{
    public required int FrameNumber { get; init; }

    /// <summary>The serial of the placement this picture was drawn from. Smaller than the state's serial while the picture is old.</summary>
    public required int PlacementSerial { get; init; }

    public required int Width { get; init; }
    public required int Height { get; init; }

    /// <summary>Held only long enough to display. Never written anywhere. Starts with FF D8 and ends with FF D9.</summary>
    public required byte[] Jpeg { get; init; }
}

public static partial class WpdCameraAgentProtocolV2Codec
{
    private static readonly string[] RejectedAnswerCodes =
    [
        WpdCameraAgentProtocolV2.RefusalCodes.RequestTooLarge,
        WpdCameraAgentProtocolV2.RefusalCodes.MalformedEnvelope,
        WpdCameraAgentProtocolV2.RefusalCodes.UnexpectedField,
        WpdCameraAgentProtocolV2.RefusalCodes.InvalidFieldType,
        WpdCameraAgentProtocolV2.RefusalCodes.ProtocolRequired,
        WpdCameraAgentProtocolV2.RefusalCodes.InvalidRequestId,
    ];

    private static readonly string[] CommonRefusalCodes =
    [
        WpdCameraAgentProtocolV2.RefusalCodes.RequestTooLarge,
        WpdCameraAgentProtocolV2.RefusalCodes.MalformedEnvelope,
        WpdCameraAgentProtocolV2.RefusalCodes.UnexpectedField,
        WpdCameraAgentProtocolV2.RefusalCodes.InvalidFieldType,
        WpdCameraAgentProtocolV2.RefusalCodes.ProtocolRequired,
        WpdCameraAgentProtocolV2.RefusalCodes.InvalidRequestId,
        WpdCameraAgentProtocolV2.RefusalCodes.UnsupportedOperation,
        WpdCameraAgentProtocolV2.RefusalCodes.AgentFailure,
    ];

    private static readonly string[] PressRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV2.RefusalCodes.UnknownPress,
        WpdCameraAgentProtocolV2.RefusalCodes.InvalidPressId,
        WpdCameraAgentProtocolV2.RefusalCodes.UnknownCameraAlias,
        WpdCameraAgentProtocolV2.RefusalCodes.UnknownDirection,
        WpdCameraAgentProtocolV2.RefusalCodes.UnknownStepSize,
        WpdCameraAgentProtocolV2.RefusalCodes.PressAlreadySeen,
        WpdCameraAgentProtocolV2.RefusalCodes.PressIdTableFull,
        WpdCameraAgentProtocolV2.RefusalCodes.CameraNotMovable,
        WpdCameraAgentProtocolV2.RefusalCodes.PressNotAllowed,
    ];

    private static readonly string[] FrameRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV2.RefusalCodes.UnknownCameraAlias,
        WpdCameraAgentProtocolV2.RefusalCodes.FrameUnavailable,
        WpdCameraAgentProtocolV2.RefusalCodes.FrameTooLarge,
    ];

    private static readonly string[] CompositeFrameRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV2.RefusalCodes.CompositeFrameUnavailable,
        WpdCameraAgentProtocolV2.RefusalCodes.CompositeFrameTooLarge,
    ];

    private static readonly string[] EnvelopeFields =
        ["schemaVersion", "simulation", "marker", "requestId", "success", "resultCode", "payload"];

    // Words the Agent must never put in a text: a path, a device identifier, a serial digest or the word for a
    // serial number, a PC name marker, a date or a time. Written for v1 and kept the same here; the tests of both
    // codecs run the same samples through it. The text of the composite display, the levels, the amounts and the
    // reasons also may not name a camera alias (CamAliasPattern).
    [GeneratedRegex(
        @"\\|//|/Users/|/home/|usb#|vid_|serial|desktop-|[A-Za-z]:/|[0-9A-Fa-f]{32}|[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}|\d{4}[-/]\d{1,2}[-/]\d{1,2}|\d{4}\u5e74|\d{1,2}:\d{2}",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex ForbiddenTextPattern();

    [GeneratedRegex(@"CAM-[A-Za-z]", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex CamAliasPattern();

    // ---- requests ---------------------------------------------------------------------------------

    public static string CreateHelloRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV2.Operations.Hello, static _ => { });

    public static string CreateStateRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV2.Operations.State, static _ => { });

    public static string CreateCompositeFrameRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV2.Operations.CompositeFrame, static _ => { });

    /// <summary>StartLive or StopLive. A StepPosition is written by <see cref="CreateStepPositionRequest"/>.</summary>
    public static string CreatePressRequest(string requestId, WpdV2Press press, string pressId)
    {
        if (press == WpdV2Press.StepPosition)
        {
            throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.UnexpectedField, "A StepPosition carries more fields than this call writes.");
        }

        var name = PressName(press);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV2.Operations.Press, writer =>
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
        WpdV2StepDirection direction,
        WpdV2StepSize size,
        int seenSerial,
        WpdV2HelloResult hello)
    {
        ValidateStepPosition(cameraAlias, direction, size, seenSerial, hello);
        RequirePressId(pressId);
        var directionName = DirectionName(direction);
        var sizeName = SizeName(size);
        return Serialize(requestId, WpdCameraAgentProtocolV2.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV2.PressNames.StepPosition);
            writer.WriteString("pressId", pressId);
            writer.WriteString("cameraAlias", cameraAlias);
            writer.WriteString("direction", directionName);
            writer.WriteString("size", sizeName);
            writer.WriteNumber("seenSerial", seenSerial);
        });
    }

    /// <summary>
    /// The checks of a hand step before anything is written: the alias is one the Agent registered and lists as
    /// movable, the direction and the size are in the tables, and the serial is not negative. A violation is thrown
    /// with the code the Agent would refuse with. The client calls this before it makes a press ID, so that a step
    /// that is not sent does not use one; <see cref="CreateStepPositionRequest"/> calls it first too, so the two
    /// cannot hold different rules.
    /// </summary>
    public static void ValidateStepPosition(
        string cameraAlias,
        WpdV2StepDirection direction,
        WpdV2StepSize size,
        int seenSerial,
        WpdV2HelloResult hello)
    {
        ArgumentNullException.ThrowIfNull(hello);
        if (!IsValidAlias(cameraAlias) || !hello.Cameras.Contains(cameraAlias, StringComparer.Ordinal))
        {
            throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.UnknownCameraAlias, "The camera alias is not one the Agent registered.");
        }

        if (!hello.MovableCameras.Contains(cameraAlias, StringComparer.Ordinal))
        {
            throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.CameraNotMovable, "The camera is not one the Agent lists as movable.");
        }

        _ = DirectionName(direction);
        _ = SizeName(size);
        if (seenSerial < 0)
        {
            throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.InvalidFieldType, "The serial of the picture on the screen is not negative.");
        }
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
            throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.UnknownCameraAlias, "The camera alias is not one the Agent registered.");
        }

        return Serialize(requestId, WpdCameraAgentProtocolV2.Operations.Frame, writer =>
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
        kind is { Length: >= 1 and <= WpdCameraAgentProtocolV2.MaximumRowKindLength } && kind.All(char.IsAsciiLetter);

    /// <summary>True when the text has the form of a camera alias ("CAM-" and a letter, in any case).</summary>
    public static bool TextMentionsCameraAlias(string? text) => text is not null && CamAliasPattern().IsMatch(text);

    // ---- responses --------------------------------------------------------------------------------

    public static WpdCameraAgentReply<WpdV2HelloResult> DeserializeHelloResponse(string json, string expectedRequestId)
    {
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdCameraAgentReply<WpdV2HelloResult>.Refused(ReadRefusal(envelope, CommonRefusalCodes));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV2.ResultCodes.Hello);
        var fields = ReadExactObject(envelope.Payload, "stage", "cameras", "presses", "stepPosition");
        var stage = ReadInt(fields["stage"], "stage");
        if (stage != WpdCameraAgentProtocolV2.Stage)
        {
            // The envelope is v2 but the stage is not: not an Agent of this agreement, like an answer with another schema.
            throw Violation(
                WpdCameraAgentProtocolV2.RefusalCodes.ProtocolRequired,
                "The Agent reports a stage this client does not speak.");
        }

        var cameras = ReadStringArray(fields["cameras"], "cameras");
        if (cameras.Count is < 1 or > WpdCameraAgentProtocolV2.MaximumCameraCount ||
            cameras.Any(alias => !IsValidAlias(alias)) ||
            cameras.Distinct(StringComparer.Ordinal).Count() != cameras.Count)
        {
            throw Violation("InvalidPayload", "The camera list is empty, too long, repeated or not made of camera aliases.");
        }

        var presses = ReadStringArray(fields["presses"], "presses");
        if (!presses.SequenceEqual(WpdCameraAgentProtocolV2.PressNames.Required, StringComparer.Ordinal))
        {
            throw Violation("InvalidPayload", "The press table is not the stage 2 table.");
        }

        var step = ReadExactObject(fields["stepPosition"], "cameras", "directions", "sizes");
        var movableCameras = ReadStringArray(step["cameras"], "cameras");
        if (!movableCameras.SequenceEqual(cameras.Skip(1), StringComparer.Ordinal))
        {
            throw Violation("InvalidPayload", "The movable cameras are not the cameras without the first one.");
        }

        if (!ReadStringArray(step["directions"], "directions").SequenceEqual(WpdCameraAgentProtocolV2.DirectionNames, StringComparer.Ordinal))
        {
            throw Violation("InvalidPayload", "The direction table is not the fixed table.");
        }

        var sizeElements = ReadArray(step["sizes"], "sizes");
        if (sizeElements.Count != WpdCameraAgentProtocolV2.StepSizeNames.Count)
        {
            throw Violation("InvalidPayload", "The size table is not the fixed table.");
        }

        var sizes = new List<WpdV2StepSizeText>();
        for (var index = 0; index < sizeElements.Count; index++)
        {
            var entry = ReadExactObject(sizeElements[index], "size", "text");
            if (!string.Equals(ReadString(entry["size"], "size"), WpdCameraAgentProtocolV2.StepSizeNames[index], StringComparison.Ordinal))
            {
                throw Violation("InvalidPayload", "The size table is not the fixed table.");
            }

            sizes.Add(new WpdV2StepSizeText
            {
                Size = (WpdV2StepSize)index,
                Text = ReadDisplayText(entry["text"], "text", allowEmpty: false),
            });
        }

        return WpdCameraAgentReply<WpdV2HelloResult>.Accepted(new WpdV2HelloResult
        {
            Stage = stage,
            Cameras = cameras,
            Presses = presses,
            MovableCameras = movableCameras,
            Sizes = sizes,
        });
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

    // The list a state is read against is the one the Agent gave in hello: 1 to 8 camera aliases, none twice. An
    // empty or malformed list would let a state with no cameras and no level rows be accepted, so it is refused
    // before anything is read. This is a fault of the caller, not of the Agent.
    private static void RequireRegisteredAliases(IReadOnlyList<string> registeredAliases)
    {
        ArgumentNullException.ThrowIfNull(registeredAliases);
        if (registeredAliases.Count is < 1 or > WpdCameraAgentProtocolV2.MaximumCameraCount ||
            registeredAliases.Any(alias => !IsValidAlias(alias)) ||
            registeredAliases.Distinct(StringComparer.Ordinal).Count() != registeredAliases.Count)
        {
            throw new ArgumentException(
                "The registered aliases are 1 to 8 camera aliases without repeats.",
                nameof(registeredAliases));
        }
    }

    public static WpdCameraAgentReply<WpdV2StateResult> DeserializeStateResponse(
        string json,
        string expectedRequestId,
        IReadOnlyList<string> registeredAliases)
    {
        RequireRegisteredAliases(registeredAliases);
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdCameraAgentReply<WpdV2StateResult>.Refused(ReadRefusal(envelope, CommonRefusalCodes));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV2.ResultCodes.State);
        var fields = ReadExactObject(envelope.Payload, "cameras", "presses", "composite", "placement", "level", "stepPosition");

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
        if (pressElements.Count != WpdCameraAgentProtocolV2.PressNames.Required.Count)
        {
            throw Violation("InvalidPayload", "The state does not list exactly the stage 2 presses.");
        }

        var presses = new List<WpdV2PressStatus>(pressElements.Count);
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

        var level = new List<WpdV2LevelEntry>(levelElements.Count);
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

        var stepCameras = new List<WpdV2StepCamera>(stepElements.Count);
        for (var index = 0; index < stepElements.Count; index++)
        {
            var entry = ReadExactObject(stepElements[index], "alias", "text");
            if (!string.Equals(ReadString(entry["alias"], "alias"), registeredAliases[index + 1], StringComparison.Ordinal))
            {
                throw Violation("InvalidPayload", "The movable cameras are not the cameras without the first one.");
            }

            stepCameras.Add(new WpdV2StepCamera
            {
                Alias = registeredAliases[index + 1],
                Text = ReadDisplayText(entry["text"], "text", allowEmpty: false),
            });
        }

        return WpdCameraAgentReply<WpdV2StateResult>.Accepted(new WpdV2StateResult
        {
            Cameras = cameras,
            Presses = presses,
            Composite = composite,
            Placement = placement,
            Level = level,
            StepCameras = stepCameras,
        });
    }

    /// <summary>Reads the answer to a press. <paramref name="sent"/> is the press that was sent; the answer must repeat it.</summary>
    public static WpdCameraAgentReply<WpdV2PressResult> DeserializePressResponse(
        string json,
        string expectedRequestId,
        WpdV2PressResult sent)
    {
        ArgumentNullException.ThrowIfNull(sent);
        if (!IsValidPressId(sent.PressId))
        {
            throw new ArgumentException("The press ID that the answer is read against is not a press ID.", nameof(sent));
        }

        // What a hand step was sent as is checked as well: an acceptance is read against the camera, the direction, the
        // size and the serial that were sent, and an empty or undefined one is a fault of the caller, not of the Agent.
        if (sent.Press == WpdV2Press.StepPosition &&
            (sent.CameraAlias is null || !IsValidAlias(sent.CameraAlias) || sent.SeenSerial is null or < 0 ||
             sent.Direction is not { } sentDirection || !Enum.IsDefined(sentDirection) ||
             sent.Size is not { } sentSize || !Enum.IsDefined(sentSize)))
        {
            throw new ArgumentException("What the hand step was sent as is not a hand step that the answer can be read against.", nameof(sent));
        }

        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdCameraAgentReply<WpdV2PressResult>.Refused(ReadRefusal(envelope, PressRefusalCodes));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV2.ResultCodes.PressAccepted);
        var step = sent.Press == WpdV2Press.StepPosition;
        var fields = step
            ? ReadExactObject(envelope.Payload, "press", "pressId", "cameraAlias", "direction", "size", "seenSerial")
            : ReadExactObject(envelope.Payload, "press", "pressId");
        var mismatch = !string.Equals(ReadString(fields["press"], "press"), PressName(sent.Press), StringComparison.Ordinal) ||
            !string.Equals(ReadString(fields["pressId"], "pressId"), sent.PressId, StringComparison.Ordinal);
        if (step)
        {
            mismatch |= !string.Equals(ReadString(fields["cameraAlias"], "cameraAlias"), sent.CameraAlias, StringComparison.Ordinal) ||
                !string.Equals(ReadString(fields["direction"], "direction"), sent.Direction is { } direction ? DirectionName(direction) : null, StringComparison.Ordinal) ||
                !string.Equals(ReadString(fields["size"], "size"), sent.Size is { } size ? SizeName(size) : null, StringComparison.Ordinal) ||
                ReadInt(fields["seenSerial"], "seenSerial") != sent.SeenSerial;
        }

        if (mismatch)
        {
            // An acceptance that names a different press is not an acceptance of this one.
            throw Violation("InvalidPayload", "The Agent accepted a press other than the one that was sent.");
        }

        return WpdCameraAgentReply<WpdV2PressResult>.Accepted(sent);
    }

    /// <summary>
    /// Reads the answer to a frame request. <paramref name="expectedAlias"/> is the camera that was asked for, and
    /// it is one of <paramref name="registeredAliases"/>, the list the Agent gave in <c>hello</c>; an alias that is
    /// empty or malformed, or a list that is, is a fault of the caller.
    /// </summary>
    public static WpdCameraAgentReply<WpdFrameResult> DeserializeFrameResponse(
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
            return WpdCameraAgentReply<WpdFrameResult>.Refused(ReadRefusal(envelope, FrameRefusalCodes));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV2.ResultCodes.LiveFrame);
        var fields = ReadExactObject(
            envelope.Payload, "cameraAlias", "frameNumber", "width", "height", "frameBytes", "frameBase64");

        if (!string.Equals(ReadString(fields["cameraAlias"], "cameraAlias"), expectedAlias, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The frame is not from the camera that was asked for.");
        }

        var jpeg = ReadPicture(
            fields,
            WpdCameraAgentProtocolV2.MaximumFrameBytes,
            WpdCameraAgentProtocolV2.MaximumFrameDimension,
            out var frameNumber,
            out var width,
            out var height);
        return WpdCameraAgentReply<WpdFrameResult>.Accepted(new WpdFrameResult
        {
            CameraAlias = expectedAlias,
            FrameNumber = frameNumber,
            Width = width,
            Height = height,
            Jpeg = jpeg,
        });
    }

    public static WpdCameraAgentReply<WpdV2CompositeFrameResult> DeserializeCompositeFrameResponse(
        string json,
        string expectedRequestId)
    {
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdCameraAgentReply<WpdV2CompositeFrameResult>.Refused(
                ReadRefusal(envelope, CompositeFrameRefusalCodes));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV2.ResultCodes.CompositeFrame);
        var fields = ReadExactObject(
            envelope.Payload, "frameNumber", "placementSerial", "width", "height", "frameBytes", "frameBase64");
        var placementSerial = ReadInt(fields["placementSerial"], "placementSerial");
        if (placementSerial < 0)
        {
            throw Violation("InvalidPayload", "The placement serial is negative.");
        }

        var jpeg = ReadPicture(
            fields,
            WpdCameraAgentProtocolV2.MaximumCompositeFrameBytes,
            WpdCameraAgentProtocolV2.MaximumCompositeFrameDimension,
            out var frameNumber,
            out var width,
            out var height);
        return WpdCameraAgentReply<WpdV2CompositeFrameResult>.Accepted(new WpdV2CompositeFrameResult
        {
            FrameNumber = frameNumber,
            PlacementSerial = placementSerial,
            Width = width,
            Height = height,
            Jpeg = jpeg,
        });
    }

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
            Encoding.UTF8.GetByteCount(json) > WpdCameraAgentProtocolV2.MaximumResponseBytes)
        {
            throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.MalformedEnvelope, "The response size is invalid.");
        }

        JsonDocument document;
        try
        {
            document = JsonDocument.Parse(json, new JsonDocumentOptions
            {
                AllowTrailingCommas = false,
                CommentHandling = JsonCommentHandling.Disallow,
                MaxDepth = WpdCameraAgentProtocolV2.MaximumJsonDepth,
            });
        }
        catch (JsonException exception)
        {
            throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.MalformedEnvelope, "The response is malformed.", exception);
        }

        try
        {
            var root = document.RootElement;
            if (root.ValueKind != JsonValueKind.Object)
            {
                throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.MalformedEnvelope, "The response is not an object.");
            }

            var fields = ReadExactObject(root, EnvelopeFields);

            if (fields["simulation"].ValueKind is not (JsonValueKind.True or JsonValueKind.False) ||
                fields["success"].ValueKind is not (JsonValueKind.True or JsonValueKind.False))
            {
                throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.InvalidFieldType, "An envelope field has the wrong type.");
            }

            // A v1 envelope (an Agent of stage 1 answering a v2 request with its own refusal) is not a v2
            // answer: this is where a client learns that the versions do not match, and it stops.
            if (!string.Equals(ReadString(fields["schemaVersion"], "schemaVersion"), WpdCameraAgentProtocolV2.SchemaVersion, StringComparison.Ordinal) ||
                !string.Equals(ReadString(fields["marker"], "marker"), WpdCameraAgentProtocolV2.Marker, StringComparison.Ordinal) ||
                fields["simulation"].GetBoolean())
            {
                throw Violation(
                    WpdCameraAgentProtocolV2.RefusalCodes.ProtocolRequired,
                    "The response is not the WPD dual v2 protocol.");
            }

            var requestId = ReadString(fields["requestId"], "requestId");
            var success = fields["success"].GetBoolean();
            var resultCode = ReadString(fields["resultCode"], "resultCode");
            var payload = fields["payload"];
            if (payload.ValueKind != JsonValueKind.Object)
            {
                throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.InvalidFieldType, "The payload must be an object.");
            }

            var echoesRequest = string.Equals(requestId, expectedRequestId, StringComparison.Ordinal);
            var isRejectedAnswer = !success &&
                string.Equals(requestId, WpdCameraAgentProtocolV2.RejectedRequestId, StringComparison.Ordinal) &&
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
        var detail = ReadText(fields["detail"], "detail", WpdCameraAgentProtocolV2.MaximumDetailBytes);
        if (!WpdCameraAgentProtocolV2.RefusalDetails.TryGetValue(envelope.ResultCode, out var fixedSentence) ||
            !string.Equals(detail, fixedSentence, StringComparison.Ordinal))
        {
            // The sentence is the one of the code. Anything else could repeat a value of the request.
            throw Violation("InvalidPayload", "The refusal sentence is not the fixed sentence of its code.");
        }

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

        // The failure text is shown with the camera's own tab; it follows the text rules and may name the alias.
        var failureText = ReadText(fields["failureText"], "failureText", WpdCameraAgentProtocolV2.MaximumTextBytes);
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

    private static WpdV2PressStatus ReadPressStatus(JsonElement element, int index)
    {
        var fields = ReadExactObject(element, "press", "allowed", "reason");
        if (!string.Equals(ReadString(fields["press"], "press"), WpdCameraAgentProtocolV2.PressNames.Required[index], StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The state lists the presses in a different order than hello.");
        }

        if (fields["allowed"].ValueKind is not (JsonValueKind.True or JsonValueKind.False))
        {
            throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.InvalidFieldType, "The press permission is not a boolean.");
        }

        var allowed = fields["allowed"].GetBoolean();
        var reason = ReadDisplayText(fields["reason"], "reason", allowEmpty: true);
        if (allowed == (reason.Length > 0))
        {
            throw Violation("InvalidPayload", "The reason is present exactly when the press is not allowed.");
        }

        return new WpdV2PressStatus
        {
            Press = (WpdV2Press)index,
            Allowed = allowed,
            Reason = reason,
        };
    }

    private static WpdV2Composite ReadComposite(JsonElement element)
    {
        var fields = ReadExactObject(element, "status", "unconfirmed", "frameNumber", "rows");
        var status = ReadString(fields["status"], "status") switch
        {
            "unavailable" => WpdV2CompositeStatus.Unavailable,
            "drawn" => WpdV2CompositeStatus.Drawn,
            "notBuilt" => WpdV2CompositeStatus.NotBuilt,
            _ => throw Violation("InvalidPayload", "The composite status is not one of the agreed codes."),
        };

        if (fields["unconfirmed"].ValueKind is not (JsonValueKind.True or JsonValueKind.False))
        {
            throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.InvalidFieldType, "The unconfirmed mark is not a boolean.");
        }

        if (!fields["unconfirmed"].GetBoolean())
        {
            throw Violation("InvalidPayload", "The composite is not marked unconfirmed.");
        }

        var frameNumber = ReadInt(fields["frameNumber"], "frameNumber");
        if (frameNumber < 0 || (frameNumber == 0) != (status == WpdV2CompositeStatus.Unavailable))
        {
            throw Violation("InvalidPayload", "The composite frame number and the composite status disagree.");
        }

        var rowElements = ReadArray(fields["rows"], "rows");
        if (rowElements.Count is < 1 or > WpdCameraAgentProtocolV2.MaximumCompositeRows)
        {
            throw Violation("InvalidPayload", "The number of composite rows is outside the allowed range.");
        }

        var rows = new List<WpdV2CompositeRow>(rowElements.Count);
        var kinds = new HashSet<string>(StringComparer.Ordinal);
        foreach (var rowElement in rowElements)
        {
            var row = ReadExactObject(rowElement, "kind", "text");
            var kind = ReadString(row["kind"], "kind");
            if (!IsValidRowKind(kind))
            {
                throw Violation("InvalidPayload", "A composite row kind is not 1 to 32 letters.");
            }

            if (!kinds.Add(kind))
            {
                throw Violation("InvalidPayload", "A composite row kind is listed twice.");
            }

            rows.Add(new WpdV2CompositeRow
            {
                Kind = kind,
                Text = ReadDisplayText(row["text"], "text", allowEmpty: false),
            });
        }

        if (!string.Equals(rows[0].Kind, "unconfirmed", StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The first composite row is not the unconfirmed row.");
        }

        return new WpdV2Composite
        {
            Status = status,
            Unconfirmed = true,
            FrameNumber = frameNumber,
            Rows = rows,
        };
    }

    private static WpdV2Placement ReadPlacement(JsonElement element)
    {
        var fields = ReadExactObject(element, "source", "serial");
        var source = ReadString(fields["source"], "source") switch
        {
            "none" => WpdV2PlacementSource.None,
            "fixed-condition" => WpdV2PlacementSource.FixedCondition,
            "manual" => WpdV2PlacementSource.Manual,
            _ => throw Violation("InvalidPayload", "The placement source is not one of the agreed codes."),
        };

        var serial = ReadInt(fields["serial"], "serial");
        if (serial < 0 || (source == WpdV2PlacementSource.None && serial != 0))
        {
            throw Violation("InvalidPayload", "The placement serial is negative, or not 0 while the source is none.");
        }

        return new WpdV2Placement { Source = source, Serial = serial };
    }

    private static WpdV2LevelEntry ReadLevelEntry(JsonElement element, string expectedAlias)
    {
        var fields = ReadExactObject(element, "alias", "position", "mark", "text");
        if (!string.Equals(ReadString(fields["alias"], "alias"), expectedAlias, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The level entries are not in the order of the cameras.");
        }

        var mark = ReadString(fields["mark"], "mark") switch
        {
            "none" => WpdV2LevelMark.None,
            "collecting" => WpdV2LevelMark.Collecting,
            "bodyUnverified" => WpdV2LevelMark.BodyUnverified,
            _ => throw Violation("InvalidPayload", "The level mark is not one of the agreed codes."),
        };

        return new WpdV2LevelEntry
        {
            Alias = expectedAlias,
            Position = ReadDisplayText(fields["position"], "position", allowEmpty: false),
            Mark = mark,
            Text = ReadDisplayText(fields["text"], "text", allowEmpty: false),
        };
    }

    // ---- reading helpers --------------------------------------------------------------------------

    /// <summary>The object must have exactly these fields: none missing, none extra, none repeated.</summary>
    private static Dictionary<string, JsonElement> ReadExactObject(JsonElement element, params string[] names)
    {
        if (element.ValueKind != JsonValueKind.Object)
        {
            throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.InvalidFieldType, "An object was expected.");
        }

        var fields = new Dictionary<string, JsonElement>(StringComparer.Ordinal);
        foreach (var property in element.EnumerateObject())
        {
            if (!names.Contains(property.Name, StringComparer.Ordinal) || !fields.TryAdd(property.Name, property.Value))
            {
                throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.UnexpectedField, "A field is not part of the agreement or is repeated.");
            }
        }

        if (fields.Count != names.Length)
        {
            throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.UnexpectedField, "A field of the agreement is missing.");
        }

        return fields;
    }

    private static string ReadString(JsonElement element, string name) =>
        element.ValueKind == JsonValueKind.String
            ? element.GetString() ?? string.Empty
            : throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.InvalidFieldType, $"The field '{name}' is not a string.");

    private static int ReadInt(JsonElement element, string name) =>
        element.ValueKind == JsonValueKind.Number && element.TryGetInt32(out var value)
            ? value
            : throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.InvalidFieldType, $"The field '{name}' is not an integer.");

    private static List<JsonElement> ReadArray(JsonElement element, string name)
    {
        if (element.ValueKind != JsonValueKind.Array)
        {
            throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.InvalidFieldType, $"The field '{name}' is not an array.");
        }

        return [.. element.EnumerateArray()];
    }

    private static List<string> ReadStringArray(JsonElement element, string name) =>
        [.. ReadArray(element, name).Select(item => ReadString(item, name))];

    /// <summary>A text: bounded, no control characters, and no path or identifier.</summary>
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

    /// <summary>A sentence of the composite display, the levels, the amounts or the reasons: no camera alias either.</summary>
    private static string ReadDisplayText(JsonElement element, string name, bool allowEmpty)
    {
        var text = ReadText(element, name, WpdCameraAgentProtocolV2.MaximumTextBytes);
        if ((text.Length == 0 && !allowEmpty) || CamAliasPattern().IsMatch(text))
        {
            throw Violation("InvalidPayload", $"The text '{name}' is empty where it may not be, or names a camera alias.");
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
            throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.InvalidPressId, "A press ID is 32 lower-case hex digits and not all zero.");
        }
    }

    private static string PressName(WpdV2Press press) => press switch
    {
        WpdV2Press.StartLive => WpdCameraAgentProtocolV2.PressNames.StartLive,
        WpdV2Press.StopLive => WpdCameraAgentProtocolV2.PressNames.StopLive,
        WpdV2Press.StepPosition => WpdCameraAgentProtocolV2.PressNames.StepPosition,
        _ => throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.UnknownPress, "The press is not in the stage 2 table."),
    };

    private static string DirectionName(WpdV2StepDirection direction) =>
        Enum.IsDefined(direction)
            ? WpdCameraAgentProtocolV2.DirectionNames[(int)direction]
            : throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.UnknownDirection, "The direction is not in the direction table.");

    private static string SizeName(WpdV2StepSize size) =>
        Enum.IsDefined(size)
            ? WpdCameraAgentProtocolV2.StepSizeNames[(int)size]
            : throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.UnknownStepSize, "The step size is not in the size table.");

    private static string Serialize(string requestId, string operation, Action<Utf8JsonWriter> writePayload)
    {
        DualBindingCameraAgentProtocolCodec.ValidateRequestId(requestId);

        using var buffer = new MemoryStream();
        using (var writer = new Utf8JsonWriter(buffer))
        {
            writer.WriteStartObject();
            writer.WriteString("schemaVersion", WpdCameraAgentProtocolV2.SchemaVersion);
            writer.WriteBoolean("simulation", false);
            writer.WriteString("marker", WpdCameraAgentProtocolV2.Marker);
            writer.WriteString("requestId", requestId);
            writer.WriteString("operation", operation);
            writer.WritePropertyName("payload");
            writer.WriteStartObject();
            writePayload(writer);
            writer.WriteEndObject();
            writer.WriteEndObject();
        }

        var json = Encoding.UTF8.GetString(buffer.ToArray());
        if (Encoding.UTF8.GetByteCount(json) > WpdCameraAgentProtocolV2.MaximumRequestBytes)
        {
            throw Violation(WpdCameraAgentProtocolV2.RefusalCodes.RequestTooLarge, "The request is larger than the limit.");
        }

        return json;
    }

    private static HardwareProtocolViolationException Violation(
        string errorCode,
        string message,
        Exception? innerException = null) =>
        DualBindingCameraAgentProtocolCodec.Violation(errorCode, message, innerException);
}
