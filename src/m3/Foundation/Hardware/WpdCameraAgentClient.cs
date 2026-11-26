namespace A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// What a view model needs from the WPD dual Camera Agent (Issue #351, stage 1). A fake of this is what
/// the display tests use.
/// </summary>
public interface IWpdCameraAgentClient
{
    /// <summary>The aliases the Agent listed in its first <c>hello</c>. Empty until that answer arrived.</summary>
    IReadOnlyList<string> RegisteredAliases { get; }

    /// <summary>
    /// True once an answer broke the agreement. From then on only a stop, a hello and a state are sent:
    /// the Agent is not trusted, the live view is stopped and closed, and nothing is retried.
    /// </summary>
    bool IsDistrusted { get; }

    Task<WpdCameraAgentReply<WpdHelloResult>> HelloAsync(CancellationToken cancellationToken = default);

    Task<WpdCameraAgentReply<WpdStateResult>> GetStateAsync(CancellationToken cancellationToken = default);

    Task<WpdCameraAgentReply<WpdPressResult>> PressAsync(WpdPress press, CancellationToken cancellationToken = default);

    Task<WpdCameraAgentReply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default);
}

/// <summary>
/// Typed client for <c>a0.camera-agent.wpd-dual.v1</c>. One call sends exactly one request. Nothing here
/// retries and nothing sends a press again: a press whose answer did not come is read from <c>state</c>
/// and, if the person wants it, done again with a new press ID.
/// </summary>
/// <remarks>
/// <para>
/// Every answer is checked by <see cref="WpdCameraAgentProtocolCodec"/> before this class hands it on.
/// A violation is rethrown and marks the Agent distrusted; the caller then stops and closes the live view
/// by sending <see cref="WpdPress.StopLive"/>, which stays possible.
/// </para>
/// <para>
/// A transport failure (connect, identity check, timeout, a pipe that closes early) is thrown as it is.
/// It does not mark the Agent distrusted, because the Agent said nothing wrong.
/// </para>
/// </remarks>
public sealed class WpdCameraAgentClient : IWpdCameraAgentClient
{
    /// <summary>Longest wait for hello, state and frame. A frame is already in the Agent's memory.</summary>
    public static readonly TimeSpan DefaultRequestTimeout = TimeSpan.FromSeconds(5);

    /// <summary>Longest wait for a press answer. StartLive opens the camera bodies. Not measured yet.</summary>
    public static readonly TimeSpan DefaultPressTimeout = TimeSpan.FromSeconds(60);

    private readonly IHardwareCameraAgentTransport _transport;
    private readonly Func<string> _requestIdFactory;
    private readonly Func<string> _pressIdFactory;
    private readonly TimeSpan _requestTimeout;
    private readonly TimeSpan _pressTimeout;
    private readonly object _gate = new();
    private readonly HashSet<string> _usedPressIds = new(StringComparer.Ordinal);
    private IReadOnlyList<string> _registeredAliases = [];
    private bool _distrusted;

    public WpdCameraAgentClient(
        IHardwareCameraAgentTransport transport,
        Func<string>? requestIdFactory = null,
        Func<string>? pressIdFactory = null,
        TimeSpan? requestTimeout = null,
        TimeSpan? pressTimeout = null)
    {
        _transport = transport ?? throw new ArgumentNullException(nameof(transport));
        _requestIdFactory = requestIdFactory ?? (() => $"wd-{Guid.NewGuid():N}");
        _pressIdFactory = pressIdFactory ?? WpdCameraAgentProtocolCodec.NewPressId;
        _requestTimeout = ValidateTimeout(requestTimeout ?? DefaultRequestTimeout, nameof(requestTimeout));
        _pressTimeout = ValidateTimeout(pressTimeout ?? DefaultPressTimeout, nameof(pressTimeout));
    }

    public IReadOnlyList<string> RegisteredAliases
    {
        get
        {
            lock (_gate)
            {
                return _registeredAliases;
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

    public async Task<WpdCameraAgentReply<WpdHelloResult>> HelloAsync(CancellationToken cancellationToken = default)
    {
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolCodec.CreateHelloRequest(requestId);
        var reply = await ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolCodec.DeserializeHelloResponse(json, requestId),
            cancellationToken).ConfigureAwait(false);

        if (reply.Value is { } hello)
        {
            lock (_gate)
            {
                if (_registeredAliases.Count == 0)
                {
                    _registeredAliases = hello.Cameras;
                }
                else if (!_registeredAliases.SequenceEqual(hello.Cameras, StringComparer.Ordinal))
                {
                    _distrusted = true;
                    throw new HardwareProtocolViolationException(
                        "InvalidPayload",
                        "The Agent changed its camera list after the first hello.");
                }
            }
        }

        return reply;
    }

    public async Task<WpdCameraAgentReply<WpdStateResult>> GetStateAsync(CancellationToken cancellationToken = default)
    {
        var aliases = RequireRegisteredAliases();
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolCodec.CreateStateRequest(requestId);
        return await ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolCodec.DeserializeStateResponse(json, requestId, aliases),
            cancellationToken).ConfigureAwait(false);
    }

    /// <summary>
    /// Sends one press with a new press ID and returns the Agent's answer. A thrown exception or a timeout
    /// leaves the outcome unknown; it is not sent again. The caller reads <c>state</c>.
    /// </summary>
    public async Task<WpdCameraAgentReply<WpdPressResult>> PressAsync(
        WpdPress press,
        CancellationToken cancellationToken = default)
    {
        if (IsDistrusted && press != WpdPress.StopLive)
        {
            throw DistrustedException();
        }

        var requestId = _requestIdFactory();
        var pressId = _pressIdFactory();
        lock (_gate)
        {
            // A press ID is used once, whatever happens to the answer.
            if (!WpdCameraAgentProtocolCodec.IsValidPressId(pressId) || !_usedPressIds.Add(pressId))
            {
                throw new HardwareProtocolViolationException(
                    WpdCameraAgentProtocol.RefusalCodes.InvalidPressId,
                    "A press ID must be new, 32 lower-case hex digits and not all zero.");
            }
        }

        var request = WpdCameraAgentProtocolCodec.CreatePressRequest(requestId, press, pressId);
        return await ExchangeAsync(
            request,
            _pressTimeout,
            json => WpdCameraAgentProtocolCodec.DeserializePressResponse(json, requestId, press, pressId),
            cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdCameraAgentReply<WpdFrameResult>> GetFrameAsync(
        string cameraAlias,
        CancellationToken cancellationToken = default)
    {
        if (IsDistrusted)
        {
            throw DistrustedException();
        }

        var aliases = RequireRegisteredAliases();
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolCodec.CreateFrameRequest(requestId, cameraAlias, aliases);
        return await ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolCodec.DeserializeFrameResponse(json, requestId, cameraAlias),
            cancellationToken).ConfigureAwait(false);
    }

    private async Task<WpdCameraAgentReply<T>> ExchangeAsync<T>(
        string requestJson,
        TimeSpan timeout,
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
        catch (HardwareProtocolViolationException)
        {
            lock (_gate)
            {
                _distrusted = true;
            }

            throw;
        }
    }

    private IReadOnlyList<string> RequireRegisteredAliases()
    {
        var aliases = RegisteredAliases;
        return aliases.Count > 0
            ? aliases
            : throw new InvalidOperationException("The Agent's hello has not been answered yet.");
    }

    private static InvalidOperationException DistrustedException() =>
        new("The Agent broke the agreement; only a stop is sent to it.");

    private static TimeSpan ValidateTimeout(TimeSpan value, string parameterName) =>
        value > TimeSpan.Zero && value <= TimeSpan.FromMinutes(10)
            ? value
            : throw new ArgumentOutOfRangeException(parameterName, "The timeout is outside the allowed range.");
}
