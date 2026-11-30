using System.Text;
using System.Text.Json;

namespace A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// What a view model or the Agent's lifetime needs from the WPD dual Camera Agent at stage 2 (Issue #351). A fake of
/// this is what display tests use. It is not used by the app yet.
/// </summary>
public interface IWpdCameraAgentClientV2
{
    /// <summary>The aliases the Agent listed in its accepted <c>hello</c>. Empty until that answer arrived.</summary>
    IReadOnlyList<string> RegisteredAliases { get; }

    /// <summary>The accepted <c>hello</c>: the stage, the press table, the movable cameras and the size texts. Null until then.</summary>
    WpdV2HelloResult? AcceptedHello { get; }

    /// <summary>
    /// True once an answer broke the agreement. From then on only a hello, a state and a stop are sent: the Agent
    /// is not trusted, the live view is stopped and closed, and nothing is retried.
    /// </summary>
    bool IsDistrusted { get; }

    /// <summary>
    /// True when the first <c>hello</c> showed that the Agent does not speak this agreement (an Agent of stage 1
    /// answers with a v1 envelope, or an Agent reports a stage other than 2). From then on nothing at all is sent
    /// to it, and nothing falls back to the stage 1 agreement. The versions are fixed by the build; a mismatch is
    /// a mistake of the build and stopping is the safe answer.
    /// </summary>
    bool IsVersionMismatch { get; }

    Task<WpdCameraAgentReply<WpdV2HelloResult>> HelloAsync(CancellationToken cancellationToken = default);

    Task<WpdCameraAgentReply<WpdV2StateResult>> GetStateAsync(CancellationToken cancellationToken = default);

    /// <summary>StartLive or StopLive. A hand step is sent by <see cref="StepPositionAsync"/>.</summary>
    Task<WpdCameraAgentReply<WpdV2PressResult>> PressAsync(WpdV2Press press, CancellationToken cancellationToken = default);

    /// <summary>
    /// One hand step of one movable camera. <paramref name="seenSerial"/> is the placement serial of the composite
    /// picture that was on the screen when the person pressed.
    /// </summary>
    Task<WpdCameraAgentReply<WpdV2PressResult>> StepPositionAsync(
        string cameraAlias,
        WpdV2StepDirection direction,
        WpdV2StepSize size,
        int seenSerial,
        CancellationToken cancellationToken = default);

    Task<WpdCameraAgentReply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default);

    Task<WpdCameraAgentReply<WpdV2CompositeFrameResult>> GetCompositeFrameAsync(CancellationToken cancellationToken = default);
}

/// <summary>
/// Typed client for <c>a0.camera-agent.wpd-dual.v2</c> (Issue #351, stage 2). One call sends exactly one request.
/// Nothing here retries and nothing sends a press again: a press whose answer did not come is read from
/// <c>state</c> and, if the person wants it, done again by the person with a new press ID. This class never makes
/// a press ID for a press the person did not make.
/// </summary>
/// <remarks>
/// <para>
/// The first request is always <c>hello</c>, and nothing else is written until the Agent's answer was accepted:
/// the stage is read from that answer only. If the answer is a v1 envelope (an Agent of stage 1 refusing a v2
/// request) or reports a stage other than 2, the client stops: it sends nothing more to that Agent and does not
/// speak v1 to it. The one v2 request a stage 1 Agent ever sees is the <c>hello</c>.
/// </para>
/// <para>
/// Every answer is checked by <see cref="WpdCameraAgentProtocolV2Codec"/> before this class hands it on. A
/// violation is rethrown and marks the Agent distrusted; the caller then stops and closes the live view by
/// sending <see cref="WpdV2Press.StopLive"/>, which stays possible once the Agent's hello was accepted. A
/// transport failure (connect, identity check, timeout, a pipe that closes early) is thrown as it is and does not
/// mark the Agent distrusted, because the Agent said nothing wrong.
/// </para>
/// <para>
/// It does not replace <see cref="WpdCameraAgentClient"/>, which speaks v1 and is not changed.
/// </para>
/// </remarks>
public sealed class WpdCameraAgentClientV2 : IWpdCameraAgentClientV2
{
    /// <summary>Longest wait for hello, state, a frame and a hand step. A frame is already in the Agent's memory.</summary>
    public static readonly TimeSpan DefaultRequestTimeout = TimeSpan.FromSeconds(5);

    /// <summary>Longest wait for a StartLive or StopLive answer. StartLive opens the camera bodies. Not measured yet.</summary>
    public static readonly TimeSpan DefaultPressTimeout = TimeSpan.FromSeconds(60);

    private readonly IHardwareCameraAgentTransport _transport;
    private readonly Func<string> _requestIdFactory;
    private readonly Func<string> _pressIdFactory;
    private readonly TimeSpan _requestTimeout;
    private readonly TimeSpan _pressTimeout;
    private readonly object _gate = new();
    private readonly HashSet<string> _usedPressIds = new(StringComparer.Ordinal);
    private WpdV2HelloResult? _acceptedHello;
    private bool _distrusted;
    private bool _versionMismatch;

    public WpdCameraAgentClientV2(
        IHardwareCameraAgentTransport transport,
        Func<string>? requestIdFactory = null,
        Func<string>? pressIdFactory = null,
        TimeSpan? requestTimeout = null,
        TimeSpan? pressTimeout = null)
    {
        _transport = transport ?? throw new ArgumentNullException(nameof(transport));
        _requestIdFactory = requestIdFactory ?? (() => $"wd-{Guid.NewGuid():N}");
        _pressIdFactory = pressIdFactory ?? WpdCameraAgentProtocolV2Codec.NewPressId;
        _requestTimeout = ValidateTimeout(requestTimeout ?? DefaultRequestTimeout, nameof(requestTimeout));
        _pressTimeout = ValidateTimeout(pressTimeout ?? DefaultPressTimeout, nameof(pressTimeout));
    }

    public IReadOnlyList<string> RegisteredAliases
    {
        get
        {
            lock (_gate)
            {
                return _acceptedHello?.Cameras ?? [];
            }
        }
    }

    public WpdV2HelloResult? AcceptedHello
    {
        get
        {
            lock (_gate)
            {
                return _acceptedHello;
            }
        }
    }

    public bool IsDistrusted
    {
        get
        {
            lock (_gate)
            {
                return _distrusted;
            }
        }
    }

    public bool IsVersionMismatch
    {
        get
        {
            lock (_gate)
            {
                return _versionMismatch;
            }
        }
    }

    public async Task<WpdCameraAgentReply<WpdV2HelloResult>> HelloAsync(CancellationToken cancellationToken = default)
    {
        ThrowIfVersionMismatch();
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV2Codec.CreateHelloRequest(requestId);
        var reply = await ExchangeAsync(
            request,
            _requestTimeout,
            isHello: true,
            json => WpdCameraAgentProtocolV2Codec.DeserializeHelloResponse(json, requestId),
            cancellationToken).ConfigureAwait(false);

        if (reply.Value is { } hello)
        {
            lock (_gate)
            {
                if (_acceptedHello is null)
                {
                    _acceptedHello = hello;
                }
                else if (!SameHello(_acceptedHello, hello))
                {
                    _distrusted = true;
                    throw new HardwareProtocolViolationException(
                        "InvalidPayload",
                        "The Agent changed its hello after the first one.");
                }
            }
        }

        return reply;
    }

    public async Task<WpdCameraAgentReply<WpdV2StateResult>> GetStateAsync(CancellationToken cancellationToken = default)
    {
        var aliases = RequireHello().Cameras;
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV2Codec.CreateStateRequest(requestId);
        return await ExchangeAsync(
            request,
            _requestTimeout,
            isHello: false,
            json => WpdCameraAgentProtocolV2Codec.DeserializeStateResponse(json, requestId, aliases),
            cancellationToken).ConfigureAwait(false);
    }

    /// <summary>
    /// Sends one StartLive or StopLive with a new press ID and returns the Agent's answer. A thrown exception, a
    /// timeout or a refusal leaves the press as it is; it is not sent again. The caller reads <c>state</c>.
    /// </summary>
    public async Task<WpdCameraAgentReply<WpdV2PressResult>> PressAsync(
        WpdV2Press press,
        CancellationToken cancellationToken = default)
    {
        if (press is not (WpdV2Press.StartLive or WpdV2Press.StopLive))
        {
            throw new ArgumentException("Only StartLive and StopLive are sent by this call.", nameof(press));
        }

        RequireHello();
        if (IsDistrusted && press != WpdV2Press.StopLive)
        {
            throw DistrustedException();
        }

        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV2Codec.CreatePressRequest(requestId, press, pressId);
        var sent = new WpdV2PressResult { Press = press, PressId = pressId };
        return await ExchangeAsync(
            request,
            _pressTimeout,
            isHello: false,
            json => WpdCameraAgentProtocolV2Codec.DeserializePressResponse(json, requestId, sent),
            cancellationToken).ConfigureAwait(false);
    }

    /// <summary>
    /// Sends one hand step with a new press ID. Only a camera that <c>hello</c> lists as movable is written; the
    /// reference camera and an alias the Agent did not list are refused here, before anything reaches the wire.
    /// A step whose answer did not come is not sent again: the person presses again if they want it.
    /// </summary>
    public async Task<WpdCameraAgentReply<WpdV2PressResult>> StepPositionAsync(
        string cameraAlias,
        WpdV2StepDirection direction,
        WpdV2StepSize size,
        int seenSerial,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireHello();
        if (IsDistrusted)
        {
            throw DistrustedException();
        }

        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV2Codec.CreateStepPositionRequest(
            requestId, pressId, cameraAlias, direction, size, seenSerial, hello);
        var sent = new WpdV2PressResult
        {
            Press = WpdV2Press.StepPosition,
            PressId = pressId,
            CameraAlias = cameraAlias,
            Direction = direction,
            Size = size,
            SeenSerial = seenSerial,
        };
        return await ExchangeAsync(
            request,
            _requestTimeout,
            isHello: false,
            json => WpdCameraAgentProtocolV2Codec.DeserializePressResponse(json, requestId, sent),
            cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdCameraAgentReply<WpdFrameResult>> GetFrameAsync(
        string cameraAlias,
        CancellationToken cancellationToken = default)
    {
        var aliases = RequireHello().Cameras;
        if (IsDistrusted)
        {
            throw DistrustedException();
        }

        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV2Codec.CreateFrameRequest(requestId, cameraAlias, aliases);
        return await ExchangeAsync(
            request,
            _requestTimeout,
            isHello: false,
            json => WpdCameraAgentProtocolV2Codec.DeserializeFrameResponse(json, requestId, cameraAlias),
            cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdCameraAgentReply<WpdV2CompositeFrameResult>> GetCompositeFrameAsync(
        CancellationToken cancellationToken = default)
    {
        RequireHello();
        if (IsDistrusted)
        {
            throw DistrustedException();
        }

        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV2Codec.CreateCompositeFrameRequest(requestId);
        return await ExchangeAsync(
            request,
            _requestTimeout,
            isHello: false,
            json => WpdCameraAgentProtocolV2Codec.DeserializeCompositeFrameResponse(json, requestId),
            cancellationToken).ConfigureAwait(false);
    }

    private async Task<WpdCameraAgentReply<T>> ExchangeAsync<T>(
        string requestJson,
        TimeSpan timeout,
        bool isHello,
        Func<string, WpdCameraAgentReply<T>> deserialize,
        CancellationToken cancellationToken)
        where T : class
    {
        string responseJson;
        using (var timeoutSource = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken))
        {
            timeoutSource.CancelAfter(timeout);
            try
            {
                responseJson = await _transport.SendAsync(requestJson, timeoutSource.Token).ConfigureAwait(false);
            }
            catch (OperationCanceledException) when (!cancellationToken.IsCancellationRequested)
            {
                // The caller did not cancel: the wait ran out. The request may have reached the Agent.
                throw new TimeoutException("The Camera Agent did not answer in time; the request is not sent again.");
            }
        }

        try
        {
            return deserialize(responseJson);
        }
        catch (HardwareProtocolViolationException exception)
        {
            lock (_gate)
            {
                _distrusted = true;

                // Only before a hello was accepted can the answer show a build that pairs this client with an
                // Agent of another stage. After an accepted hello an Agent that answers in another form has
                // broken the agreement, and a stop must still be possible.
                if (_acceptedHello is null &&
                    (string.Equals(exception.ErrorCode, WpdCameraAgentProtocolV2.RefusalCodes.ProtocolRequired, StringComparison.Ordinal) ||
                        (isHello && ReportsAStageOtherThanTwo(responseJson))))
                {
                    _versionMismatch = true;
                }
            }

            throw;
        }
    }

    // The codec has already refused this answer. This only tells a stage mismatch (an Agent that speaks the v2
    // envelope and says it is another stage) from other violations, so that the person is told the right thing.
    // It reads one number and widens nothing: the answer is not accepted whatever it says.
    private static bool ReportsAStageOtherThanTwo(string json)
    {
        if (string.IsNullOrEmpty(json) ||
            Encoding.UTF8.GetByteCount(json) > WpdCameraAgentProtocolV2.MaximumResponseBytes)
        {
            return false;
        }

        try
        {
            using var document = JsonDocument.Parse(json, new JsonDocumentOptions
            {
                MaxDepth = WpdCameraAgentProtocolV2.MaximumJsonDepth,
            });
            var root = document.RootElement;
            return root.ValueKind == JsonValueKind.Object &&
                root.TryGetProperty("schemaVersion", out var schema) &&
                schema.ValueKind == JsonValueKind.String &&
                string.Equals(schema.GetString(), WpdCameraAgentProtocolV2.SchemaVersion, StringComparison.Ordinal) &&
                root.TryGetProperty("payload", out var payload) &&
                payload.ValueKind == JsonValueKind.Object &&
                payload.TryGetProperty("stage", out var stage) &&
                stage.ValueKind == JsonValueKind.Number &&
                stage.TryGetInt32(out var value) &&
                value != WpdCameraAgentProtocolV2.Stage;
        }
        catch (JsonException)
        {
            return false;
        }
    }

    // A press ID is used once, whatever happens to the answer. A press ID is made only here, once for each call
    // that sends a press: no call makes a second one to send the same press again.
    private string NewUnusedPressId()
    {
        var pressId = _pressIdFactory();
        lock (_gate)
        {
            if (!WpdCameraAgentProtocolV2Codec.IsValidPressId(pressId) || !_usedPressIds.Add(pressId))
            {
                throw new HardwareProtocolViolationException(
                    WpdCameraAgentProtocolV2.RefusalCodes.InvalidPressId,
                    "A press ID must be new, 32 lower-case hex digits and not all zero.");
            }
        }

        return pressId;
    }

    // Nothing but a hello is written before the Agent's hello was accepted, and nothing at all once the versions
    // are known not to match.
    private WpdV2HelloResult RequireHello()
    {
        ThrowIfVersionMismatch();
        return AcceptedHello ?? throw new InvalidOperationException("The Agent's hello has not been answered yet.");
    }

    private void ThrowIfVersionMismatch()
    {
        if (IsVersionMismatch)
        {
            throw new InvalidOperationException(
                "The Agent does not speak the stage 2 agreement; nothing is sent to it and the stage 1 agreement is not used.");
        }
    }

    private static bool SameHello(WpdV2HelloResult first, WpdV2HelloResult second) =>
        first.Stage == second.Stage &&
        first.Cameras.SequenceEqual(second.Cameras, StringComparer.Ordinal) &&
        first.Presses.SequenceEqual(second.Presses, StringComparer.Ordinal) &&
        first.MovableCameras.SequenceEqual(second.MovableCameras, StringComparer.Ordinal) &&
        first.Sizes.SequenceEqual(second.Sizes);

    private static InvalidOperationException DistrustedException() =>
        new("The Agent broke the agreement; only a stop is sent to it.");

    private static TimeSpan ValidateTimeout(TimeSpan value, string parameterName) =>
        value > TimeSpan.Zero && value <= TimeSpan.FromMinutes(10)
            ? value
            : throw new ArgumentOutOfRangeException(parameterName, "The timeout is outside the allowed range.");
}
