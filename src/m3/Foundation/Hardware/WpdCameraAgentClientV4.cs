namespace A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// What a view model needs from the WPD dual Camera Agent at stage 4 (Issues #351 and #434). A fake of this is what
/// display tests use. It is not used by the app yet.
/// </summary>
public interface IWpdCameraAgentClientV4
{
    /// <summary>The aliases the Agent listed in its accepted <c>hello</c>. Empty until that answer arrived.</summary>
    IReadOnlyList<string> RegisteredAliases { get; }

    /// <summary>The accepted <c>hello</c>: the stage (4), the press table, the movable cameras, the size texts and the refusal sentences. Null until then.</summary>
    WpdV4HelloResult? AcceptedHello { get; }

    /// <summary>
    /// True once an answer broke the agreement. From then on only a hello, a state and a stop are sent: the Agent
    /// is not trusted, the live view is stopped and closed, and nothing is retried.
    /// </summary>
    bool IsDistrusted { get; }

    /// <summary>
    /// True when the first <c>hello</c> showed that the Agent does not speak this agreement: its answer is the
    /// refusal of the previous version's own codec to this request, or a hello in this version's envelope that reports
    /// a stage other than 4 (the only two answers the document reads that way). The Agent is not distrusted (it said
    /// nothing wrong); it is not an Agent of this agreement. From then on nothing at all is sent to it, and nothing
    /// falls back to an earlier agreement.
    /// </summary>
    bool IsVersionMismatch { get; }

    Task<WpdV4Reply<WpdV4HelloResult>> HelloAsync(CancellationToken cancellationToken = default);

    Task<WpdV4Reply<WpdV4StateResult>> GetStateAsync(CancellationToken cancellationToken = default);

    /// <summary>StartLive or StopLive. The other presses are sent by the call of their own name.</summary>
    Task<WpdV4Reply<WpdV4PressResult>> PressAsync(WpdV4Press press, CancellationToken cancellationToken = default);

    /// <summary>
    /// One hand step of one movable camera. <paramref name="seenSerial"/> is the placement serial of the composite
    /// picture that was on the screen when the person pressed.
    /// </summary>
    Task<WpdV4Reply<WpdV4PressResult>> StepPositionAsync(
        string cameraAlias,
        WpdV4StepDirection direction,
        WpdV4StepSize size,
        int seenSerial,
        CancellationToken cancellationToken = default);

    /// <summary>
    /// A pair capture. <paramref name="seenSerial"/> is the placement serial of the composite picture on the screen.
    /// The answer comes when the Agent has taken the press; the progress and the result are read from <c>state</c>.
    /// </summary>
    Task<WpdV4Reply<WpdV4PressResult>> CapturePairAsync(int seenSerial, CancellationToken cancellationToken = default);

    /// <summary>The return to the position before the first hand step. <paramref name="seenSerial"/> is read as a hand step reads it.</summary>
    Task<WpdV4Reply<WpdV4PressResult>> ReturnToAutomaticAsync(int seenSerial, CancellationToken cancellationToken = default);

    /// <summary>The release of the hold whose row had <paramref name="seenHoldSerial"/>. Sent only when a person pressed that row's button.</summary>
    Task<WpdV4Reply<WpdV4PressResult>> ReleaseCameraHoldAsync(int seenHoldSerial, CancellationToken cancellationToken = default);

    /// <summary>The approval of the settings that had <paramref name="seenSettingsSerial"/>. Sent only when a person pressed the button.</summary>
    Task<WpdV4Reply<WpdV4PressResult>> ApproveCaptureSettingsAsync(int seenSettingsSerial, CancellationToken cancellationToken = default);

    /// <summary>
    /// The start of the calibration flow. Sent only when a person pressed the button of the flow, and only to an
    /// Agent whose accepted <c>hello</c> reports stage 4.
    /// </summary>
    Task<WpdV4Reply<WpdV4PressResult>> RecalibrationOpenAsync(CancellationToken cancellationToken = default);

    /// <summary>One of the two shots of the flow. <paramref name="seenFlowSerial"/> is the <c>flowSerial</c> that was on the screen.</summary>
    Task<WpdV4Reply<WpdV4PressResult>> RecalibrationShootAsync(WpdV4Shot shot, int seenFlowSerial, CancellationToken cancellationToken = default);

    /// <summary>The request to stop the computation. <paramref name="seenFlowSerial"/> is the <c>flowSerial</c> that was on the screen.</summary>
    Task<WpdV4Reply<WpdV4PressResult>> RecalibrationAbortAsync(int seenFlowSerial, CancellationToken cancellationToken = default);

    /// <summary>
    /// The decision of a person about the outcome that was on the screen. <paramref name="seenFlowSerial"/> and
    /// <paramref name="seenOutcomeId"/> are the serial of the flow and the id of the outcome that were on the screen.
    /// </summary>
    Task<WpdV4Reply<WpdV4PressResult>> RecalibrationDecideAsync(
        WpdV4Decision decision,
        int seenFlowSerial,
        int seenOutcomeId,
        CancellationToken cancellationToken = default);

    /// <summary>The leaving of the flow. <paramref name="seenFlowSerial"/> is the <c>flowSerial</c> that was on the screen.</summary>
    Task<WpdV4Reply<WpdV4PressResult>> RecalibrationLeaveAsync(int seenFlowSerial, CancellationToken cancellationToken = default);

    Task<WpdV4Reply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default);

    Task<WpdV4Reply<WpdV4CompositeFrameResult>> GetCompositeFrameAsync(CancellationToken cancellationToken = default);
}

/// <summary>
/// Typed client for <c>a0.camera-agent.wpd-dual.v4</c> (Issues #351 and #434, stage 4). One call sends exactly one request.
/// Nothing here retries and nothing sends a press again: a press whose answer did not come is read from
/// <c>state</c> and, if the person wants it, done again by the person with a new press ID. This class never makes
/// a press ID for a press the person did not make.
/// </summary>
/// <remarks>
/// <para>
/// The first request is always <c>hello</c>, and nothing else is written until the Agent's answer was accepted:
/// the stage is read from that answer only. If the answer is one of the two that the codec reads as a version
/// mismatch (it throws them with <c>WpdDualProtocolRequired</c>), the client stops: it sends nothing more to that
/// Agent and does not speak an earlier agreement to it. The one v4 request an Agent of an earlier version ever sees
/// is the <c>hello</c>. Every other answer that is not valid is an invalid answer and marks the Agent distrusted.
/// </para>
/// <para>
/// Every answer is checked by <see cref="WpdCameraAgentProtocolV4Codec"/> before this class hands it on. A
/// violation is rethrown and marks the Agent distrusted (except a version mismatch before a hello was accepted);
/// the caller then stops and closes the live view by sending <see cref="WpdV4Press.StopLive"/>, which stays possible
/// once the Agent's hello was accepted. A transport failure (connect, identity check, timeout, a pipe that closes
/// early) is thrown as it is and does not mark the Agent distrusted, because the Agent said nothing wrong.
/// </para>
/// <para>
/// The Agent answers a capture, a release, an approval and each press of the calibration when it has taken the
/// press, not when the work is done, so those waits are as short as a hand step's. The calibration presses are
/// sent only when a person pressed the button of that press, and only to an Agent whose accepted hello reports
/// stage 4. The sentence of a refused press is the one of the Agent's own
/// table in <c>hello</c>; this class does not write a sentence of its own.
/// </para>
/// <para>
/// It does not replace <see cref="WpdCameraAgentClient"/>, <see cref="WpdCameraAgentClientV2"/> or
/// <see cref="WpdCameraAgentClientV3"/>, which speak the earlier versions and are not changed.
/// </para>
/// </remarks>
public sealed class WpdCameraAgentClientV4 : IWpdCameraAgentClientV4
{
    /// <summary>Longest wait for hello, state, a frame, a hand step and a return to the automatic position. A frame is already in the Agent's memory.</summary>
    public static readonly TimeSpan DefaultRequestTimeout = TimeSpan.FromSeconds(5);

    /// <summary>Longest wait for a StartLive or StopLive answer. StartLive opens the camera bodies. Not measured yet.</summary>
    public static readonly TimeSpan DefaultPressTimeout = TimeSpan.FromSeconds(60);

    /// <summary>
    /// Longest wait for the answer to a pair capture, a hold release, a settings approval or a press of the
    /// calibration. The Agent answers when it has taken the press; the work itself is shown by <c>state</c>.
    /// </summary>
    public static readonly TimeSpan DefaultStagePressTimeout = TimeSpan.FromSeconds(5);

    private readonly IHardwareCameraAgentTransport _transport;
    private readonly Func<string> _requestIdFactory;
    private readonly Func<string> _pressIdFactory;
    private readonly TimeSpan _requestTimeout;
    private readonly TimeSpan _pressTimeout;
    private readonly TimeSpan _stagePressTimeout;
    private readonly object _gate = new();
    private readonly HashSet<string> _usedPressIds = new(StringComparer.Ordinal);
    private WpdV4HelloResult? _acceptedHello;
    private bool _distrusted;
    private bool _versionMismatch;

    public WpdCameraAgentClientV4(
        IHardwareCameraAgentTransport transport,
        Func<string>? requestIdFactory = null,
        Func<string>? pressIdFactory = null,
        TimeSpan? requestTimeout = null,
        TimeSpan? pressTimeout = null,
        TimeSpan? stagePressTimeout = null)
    {
        _transport = transport ?? throw new ArgumentNullException(nameof(transport));
        _requestIdFactory = requestIdFactory ?? (() => $"wd-{Guid.NewGuid():N}");
        _pressIdFactory = pressIdFactory ?? WpdCameraAgentProtocolV4Codec.NewPressId;
        _requestTimeout = ValidateTimeout(requestTimeout ?? DefaultRequestTimeout, nameof(requestTimeout));
        _pressTimeout = ValidateTimeout(pressTimeout ?? DefaultPressTimeout, nameof(pressTimeout));
        _stagePressTimeout = ValidateTimeout(stagePressTimeout ?? DefaultStagePressTimeout, nameof(stagePressTimeout));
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

    public WpdV4HelloResult? AcceptedHello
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

    public async Task<WpdV4Reply<WpdV4HelloResult>> HelloAsync(CancellationToken cancellationToken = default)
    {
        ThrowIfVersionMismatch();
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV4Codec.CreateHelloRequest(requestId);

        // Only the answer to the first hello can be read as a version mismatch.
        var firstHello = AcceptedHello is null;
        var reply = await ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV4Codec.DeserializeHelloResponse(json, requestId, firstHello),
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
                    // Nothing in a hello changes while the process runs: a second one that differs is not the same Agent.
                    _distrusted = true;
                    throw new HardwareProtocolViolationException(
                        "InvalidPayload",
                        "The Agent changed its hello after the first one.");
                }
            }
        }

        return reply;
    }

    public async Task<WpdV4Reply<WpdV4StateResult>> GetStateAsync(CancellationToken cancellationToken = default)
    {
        var aliases = RequireHello().Cameras;
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV4Codec.CreateStateRequest(requestId);
        return await ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV4Codec.DeserializeStateResponse(json, requestId, aliases),
            cancellationToken).ConfigureAwait(false);
    }

    /// <summary>
    /// Sends one StartLive or StopLive with a new press ID and returns the Agent's answer. A thrown exception, a
    /// timeout or a refusal leaves the press as it is; it is not sent again. The caller reads <c>state</c>.
    /// </summary>
    public async Task<WpdV4Reply<WpdV4PressResult>> PressAsync(
        WpdV4Press press,
        CancellationToken cancellationToken = default)
    {
        if (press is not (WpdV4Press.StartLive or WpdV4Press.StopLive))
        {
            throw new ArgumentException("Only StartLive and StopLive are sent by this call.", nameof(press));
        }

        var hello = RequireHello();
        if (IsDistrusted && press != WpdV4Press.StopLive)
        {
            throw DistrustedException();
        }

        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV4Codec.CreatePressRequest(requestId, press, pressId);
        var sent = new WpdV4PressResult { Press = press, PressId = pressId };
        return await ExchangePressAsync(request, _pressTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    /// <summary>
    /// Sends one hand step with a new press ID. Only a camera that <c>hello</c> lists as movable is written; the
    /// reference camera and an alias the Agent did not list are refused here, before anything reaches the wire.
    /// A step whose answer did not come is not sent again: the person presses again if they want it.
    /// </summary>
    public async Task<WpdV4Reply<WpdV4PressResult>> StepPositionAsync(
        string cameraAlias,
        WpdV4StepDirection direction,
        WpdV4StepSize size,
        int seenSerial,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();

        // Checked before a press ID is made: a step that is not sent does not use an ID.
        WpdCameraAgentProtocolV4Codec.ValidateStepPosition(cameraAlias, direction, size, seenSerial, hello);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV4Codec.CreateStepPositionRequest(
            requestId, pressId, cameraAlias, direction, size, seenSerial, hello);
        var sent = new WpdV4PressResult
        {
            Press = WpdV4Press.StepPosition,
            PressId = pressId,
            CameraAlias = cameraAlias,
            Direction = direction,
            Size = size,
            SeenSerial = seenSerial,
        };
        return await ExchangePressAsync(request, _requestTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdV4Reply<WpdV4PressResult>> CapturePairAsync(
        int seenSerial,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV4Codec.ValidateSeenSerial(seenSerial);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV4Codec.CreateCapturePairRequest(requestId, pressId, seenSerial);
        var sent = new WpdV4PressResult { Press = WpdV4Press.CapturePair, PressId = pressId, SeenSerial = seenSerial };
        return await ExchangePressAsync(request, _stagePressTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    /// <summary>The return to the automatic position is waited on as a hand step is: it is the same kind of press.</summary>
    public async Task<WpdV4Reply<WpdV4PressResult>> ReturnToAutomaticAsync(
        int seenSerial,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV4Codec.ValidateSeenSerial(seenSerial);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV4Codec.CreateReturnToAutomaticRequest(requestId, pressId, seenSerial);
        var sent = new WpdV4PressResult { Press = WpdV4Press.ReturnToAutomatic, PressId = pressId, SeenSerial = seenSerial };
        return await ExchangePressAsync(request, _requestTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdV4Reply<WpdV4PressResult>> ReleaseCameraHoldAsync(
        int seenHoldSerial,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV4Codec.ValidateSeenToken(seenHoldSerial, "The serial of the hold on the screen is 1 to 2,147,483,647.");
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV4Codec.CreateReleaseCameraHoldRequest(requestId, pressId, seenHoldSerial);
        var sent = new WpdV4PressResult { Press = WpdV4Press.ReleaseCameraHold, PressId = pressId, SeenHoldSerial = seenHoldSerial };
        return await ExchangePressAsync(request, _stagePressTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdV4Reply<WpdV4PressResult>> ApproveCaptureSettingsAsync(
        int seenSettingsSerial,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV4Codec.ValidateSeenToken(seenSettingsSerial, "The serial of the settings on the screen is 1 to 2,147,483,647.");
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV4Codec.CreateApproveCaptureSettingsRequest(requestId, pressId, seenSettingsSerial);
        var sent = new WpdV4PressResult
        {
            Press = WpdV4Press.ApproveCaptureSettings,
            PressId = pressId,
            SeenSettingsSerial = seenSettingsSerial,
        };
        return await ExchangePressAsync(request, _stagePressTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdV4Reply<WpdV4PressResult>> RecalibrationOpenAsync(CancellationToken cancellationToken = default)
    {
        var hello = RequireStageFourHello();
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV4Codec.CreateRecalibrationOpenRequest(requestId, pressId);
        var sent = new WpdV4PressResult { Press = WpdV4Press.RecalibrationOpen, PressId = pressId };
        return await ExchangePressAsync(request, _stagePressTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdV4Reply<WpdV4PressResult>> RecalibrationShootAsync(
        WpdV4Shot shot,
        int seenFlowSerial,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireStageFourHello();

        // Checked before a press ID is made: a press that is not sent does not use an ID.
        WpdCameraAgentProtocolV4Codec.ValidateRecalibrationShoot(shot, seenFlowSerial);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV4Codec.CreateRecalibrationShootRequest(requestId, pressId, shot, seenFlowSerial);
        var sent = new WpdV4PressResult
        {
            Press = WpdV4Press.RecalibrationShoot,
            PressId = pressId,
            Shot = shot,
            SeenFlowSerial = seenFlowSerial,
        };
        return await ExchangePressAsync(request, _stagePressTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdV4Reply<WpdV4PressResult>> RecalibrationAbortAsync(
        int seenFlowSerial,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireStageFourHello();
        WpdCameraAgentProtocolV4Codec.ValidateSeenToken(seenFlowSerial, WpdCameraAgentProtocolV4Codec.FlowSerialMessage);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV4Codec.CreateRecalibrationAbortRequest(requestId, pressId, seenFlowSerial);
        var sent = new WpdV4PressResult
        {
            Press = WpdV4Press.RecalibrationAbort,
            PressId = pressId,
            SeenFlowSerial = seenFlowSerial,
        };
        return await ExchangePressAsync(request, _stagePressTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdV4Reply<WpdV4PressResult>> RecalibrationDecideAsync(
        WpdV4Decision decision,
        int seenFlowSerial,
        int seenOutcomeId,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireStageFourHello();
        WpdCameraAgentProtocolV4Codec.ValidateRecalibrationDecide(decision, seenFlowSerial, seenOutcomeId);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV4Codec.CreateRecalibrationDecideRequest(
            requestId, pressId, decision, seenFlowSerial, seenOutcomeId);
        var sent = new WpdV4PressResult
        {
            Press = WpdV4Press.RecalibrationDecide,
            PressId = pressId,
            Decision = decision,
            SeenFlowSerial = seenFlowSerial,
            SeenOutcomeId = seenOutcomeId,
        };
        return await ExchangePressAsync(request, _stagePressTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdV4Reply<WpdV4PressResult>> RecalibrationLeaveAsync(
        int seenFlowSerial,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireStageFourHello();
        WpdCameraAgentProtocolV4Codec.ValidateSeenToken(seenFlowSerial, WpdCameraAgentProtocolV4Codec.FlowSerialMessage);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV4Codec.CreateRecalibrationLeaveRequest(requestId, pressId, seenFlowSerial);
        var sent = new WpdV4PressResult
        {
            Press = WpdV4Press.RecalibrationLeave,
            PressId = pressId,
            SeenFlowSerial = seenFlowSerial,
        };
        return await ExchangePressAsync(request, _stagePressTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdV4Reply<WpdFrameResult>> GetFrameAsync(
        string cameraAlias,
        CancellationToken cancellationToken = default)
    {
        var aliases = RequireTrustedHello().Cameras;
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV4Codec.CreateFrameRequest(requestId, cameraAlias, aliases);
        return await ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV4Codec.DeserializeFrameResponse(json, requestId, cameraAlias, aliases),
            cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdV4Reply<WpdV4CompositeFrameResult>> GetCompositeFrameAsync(
        CancellationToken cancellationToken = default)
    {
        RequireTrustedHello();
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV4Codec.CreateCompositeFrameRequest(requestId);
        return await ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV4Codec.DeserializeCompositeFrameResponse(json, requestId),
            cancellationToken).ConfigureAwait(false);
    }

    private Task<WpdV4Reply<WpdV4PressResult>> ExchangePressAsync(
        string requestJson,
        TimeSpan timeout,
        string requestId,
        WpdV4PressResult sent,
        WpdV4HelloResult hello,
        CancellationToken cancellationToken) =>
        ExchangeAsync(
            requestJson,
            timeout,
            json => WpdCameraAgentProtocolV4Codec.DeserializePressResponse(json, requestId, sent, hello),
            cancellationToken);

    private async Task<WpdV4Reply<T>> ExchangeAsync<T>(
        string requestJson,
        TimeSpan timeout,
        Func<string, WpdV4Reply<T>> deserialize,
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
                // Before a hello was accepted, an answer of another version (or of another stage) shows a build that
                // pairs this client with an Agent of another version: the Agent did nothing wrong, it is not used.
                // After an accepted hello, an answer in another form breaks the agreement and a stop must still be
                // possible, so the Agent is distrusted.
                if (_acceptedHello is null &&
                    string.Equals(exception.ErrorCode, WpdCameraAgentProtocolV4.RefusalCodes.ProtocolRequired, StringComparison.Ordinal))
                {
                    _versionMismatch = true;
                }
                else
                {
                    _distrusted = true;
                }
            }

            throw;
        }
    }

    // A press ID is used once, whatever happens to the answer. A press ID is made only here, once for each call
    // that sends a press: no call makes a second one to send the same press again.
    private string NewUnusedPressId()
    {
        var pressId = _pressIdFactory();
        lock (_gate)
        {
            if (!WpdCameraAgentProtocolV4Codec.IsValidPressId(pressId) || !_usedPressIds.Add(pressId))
            {
                throw new HardwareProtocolViolationException(
                    WpdCameraAgentProtocolV4.RefusalCodes.InvalidPressId,
                    "A press ID must be new, 32 lower-case hex digits and not all zero.");
            }
        }

        return pressId;
    }

    // Nothing but a hello is written before the Agent's hello was accepted, and nothing at all once the versions
    // are known not to match.
    private WpdV4HelloResult RequireHello()
    {
        ThrowIfVersionMismatch();
        return AcceptedHello ?? throw new InvalidOperationException("The Agent's hello has not been answered yet.");
    }

    // A distrusted Agent gets a hello, a state and a stop; any other request is refused here.
    private WpdV4HelloResult RequireTrustedHello()
    {
        var hello = RequireHello();
        if (IsDistrusted)
        {
            throw DistrustedException();
        }

        return hello;
    }

    // The presses of the calibration are sent only to an Agent whose accepted hello reports stage 4. The codec
    // accepts no other stage, so this is a second lock: no setting, no argument and no file raises the stage.
    private WpdV4HelloResult RequireStageFourHello()
    {
        var hello = RequireTrustedHello();
        if (hello.Stage != WpdCameraAgentProtocolV4.Stage)
        {
            throw new InvalidOperationException("The Agent does not report stage 4; the presses of the calibration are not sent.");
        }

        return hello;
    }

    private void ThrowIfVersionMismatch()
    {
        if (IsVersionMismatch)
        {
            throw new InvalidOperationException(
                "The Agent does not speak the stage 4 agreement; nothing is sent to it and no earlier agreement is used.");
        }
    }

    private static bool SameHello(WpdV4HelloResult first, WpdV4HelloResult second) =>
        first.Stage == second.Stage &&
        first.Cameras.SequenceEqual(second.Cameras, StringComparer.Ordinal) &&
        first.Presses.SequenceEqual(second.Presses, StringComparer.Ordinal) &&
        first.MovableCameras.SequenceEqual(second.MovableCameras, StringComparer.Ordinal) &&
        first.Sizes.SequenceEqual(second.Sizes) &&
        first.PressRefusals.SequenceEqual(second.PressRefusals);

    private static InvalidOperationException DistrustedException() =>
        new("The Agent broke the agreement; only a stop is sent to it.");

    private static TimeSpan ValidateTimeout(TimeSpan value, string parameterName) =>
        value > TimeSpan.Zero && value <= TimeSpan.FromMinutes(10)
            ? value
            : throw new ArgumentOutOfRangeException(parameterName, "The timeout is outside the allowed range.");
}
