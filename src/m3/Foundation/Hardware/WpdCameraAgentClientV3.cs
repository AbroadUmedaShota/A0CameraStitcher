namespace A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// What a view model needs from the WPD dual Camera Agent at stage 3 (Issue #351). A fake of this is what display
/// tests use. It is not used by the app yet.
/// </summary>
public interface IWpdCameraAgentClientV3
{
    /// <summary>The aliases the Agent listed in its accepted <c>hello</c>. Empty until that answer arrived.</summary>
    IReadOnlyList<string> RegisteredAliases { get; }

    /// <summary>The accepted <c>hello</c>: the stage, the press table, the movable cameras, the size texts and the refusal sentences. Null until then.</summary>
    WpdV3HelloResult? AcceptedHello { get; }

    /// <summary>
    /// True once an answer broke the agreement. From then on only a hello, a state and a stop are sent: the Agent
    /// is not trusted, the live view is stopped and closed, and nothing is retried.
    /// </summary>
    bool IsDistrusted { get; }

    /// <summary>
    /// True when the first <c>hello</c> showed that the Agent does not speak this agreement: its answer is in the
    /// envelope of another version (an Agent of an earlier version refusing a v3 request with its own refusal) or
    /// reports a stage other than 3. The Agent is not distrusted (it said nothing wrong); it is not an Agent of this
    /// agreement. From then on nothing at all is sent to it, and nothing falls back to an earlier agreement.
    /// </summary>
    bool IsVersionMismatch { get; }

    Task<WpdV3Reply<WpdV3HelloResult>> HelloAsync(CancellationToken cancellationToken = default);

    Task<WpdV3Reply<WpdV3StateResult>> GetStateAsync(CancellationToken cancellationToken = default);

    /// <summary>StartLive or StopLive. The other presses are sent by the call of their own name.</summary>
    Task<WpdV3Reply<WpdV3PressResult>> PressAsync(WpdV3Press press, CancellationToken cancellationToken = default);

    /// <summary>
    /// One hand step of one movable camera. <paramref name="seenSerial"/> is the placement serial of the composite
    /// picture that was on the screen when the person pressed.
    /// </summary>
    Task<WpdV3Reply<WpdV3PressResult>> StepPositionAsync(
        string cameraAlias,
        WpdV3StepDirection direction,
        WpdV3StepSize size,
        int seenSerial,
        CancellationToken cancellationToken = default);

    /// <summary>
    /// A pair capture. <paramref name="seenSerial"/> is the placement serial of the composite picture on the screen.
    /// The answer comes when the Agent has taken the press; the progress and the result are read from <c>state</c>.
    /// </summary>
    Task<WpdV3Reply<WpdV3PressResult>> CapturePairAsync(int seenSerial, CancellationToken cancellationToken = default);

    /// <summary>Send one focus press for the registered camera selected by the operator.</summary>
    Task<WpdV3Reply<WpdV3PressResult>> FocusAsync(WpdV3Press action, string alias, CancellationToken cancellationToken = default);

    /// <summary>The return to the position before the first hand step. <paramref name="seenSerial"/> is read as a hand step reads it.</summary>
    Task<WpdV3Reply<WpdV3PressResult>> ReturnToAutomaticAsync(int seenSerial, CancellationToken cancellationToken = default);

    /// <summary>
    /// The estimate button (AutoAdjust): the Agent estimates the position from the Live View once. <paramref name="seenSerial"/>
    /// is the placement serial of the composite picture on the screen, read as a hand step reads it. The acceptance does not
    /// mean the position moved: the progress and the result are the composite rows of <c>state</c>.
    /// </summary>
    Task<WpdV3Reply<WpdV3PressResult>> AutoAdjustAsync(int seenSerial, CancellationToken cancellationToken = default);

    /// <summary>The release of the hold whose row had <paramref name="seenHoldSerial"/>. Sent only when a person pressed that row's button.</summary>
    Task<WpdV3Reply<WpdV3PressResult>> ReleaseCameraHoldAsync(int seenHoldSerial, CancellationToken cancellationToken = default);

    /// <summary>The approval of the settings that had <paramref name="seenSettingsSerial"/>. Sent only when a person pressed the button.</summary>
    Task<WpdV3Reply<WpdV3PressResult>> ApproveCaptureSettingsAsync(int seenSettingsSerial, CancellationToken cancellationToken = default);

    Task<WpdV3Reply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default);

    Task<WpdV3Reply<WpdV3CompositeFrameResult>> GetCompositeFrameAsync(CancellationToken cancellationToken = default);
}

/// <summary>Optional preparation of the fixed recording destination in a stage 3 internal candidate.</summary>
public interface IWpdRecordingDestinationPreparationClient
{
    Task<WpdV3Reply<WpdV3RecordingDestinationPreparation>> ReadRecordingDestinationPreparationAsync(
        CancellationToken cancellationToken = default);

    Task<WpdV3Reply<WpdV3PressResult>> PrepareRecordingDestinationAsync(CancellationToken cancellationToken = default);
}

/// <summary>
/// The settings screen of an Agent built with the settings write (#416, optional). The first read tells whether the Agent has
/// it: a refusal with <c>UnsupportedOperation</c> means this Agent has no settings screen, and the app shows none. A press names
/// a control of the screen (and for a pick the camera, the item and the place of the entry); it never carries a value.
/// </summary>
public interface IWpdCameraSettingsClient
{
    Task<WpdV3Reply<WpdV3CameraSettings>> ReadCameraSettingsAsync(CancellationToken cancellationToken = default);

    /// <summary>
    /// One press of a control of the settings screen, made by a person. The answer comes when the Agent has taken the press;
    /// what it did is read from the next <see cref="ReadCameraSettingsAsync"/>.
    /// </summary>
    Task<WpdV3Reply<WpdV3PressResult>> CameraSettingsAsync(WpdV3CameraSettingsPress press, CancellationToken cancellationToken = default);
}

/// <summary>
/// The seam window's picture and words of an Agent built with the seam view (#351, #418, optional). The first read tells whether the
/// Agent has it: a refusal with <c>UnsupportedOperation</c> means this Agent has no seam view, and the app shows no entrance. The
/// operation takes no field and has no press; it changes nothing in the Agent.
/// </summary>
public interface IWpdSeamViewClient
{
    Task<WpdV3Reply<WpdV3SeamView>> ReadSeamViewAsync(CancellationToken cancellationToken = default);
}

/// <summary>
/// The one-button recalibration of an Agent built with it (#351, #439, optional). The first read tells whether the Agent has it: a
/// refusal with <c>UnsupportedOperation</c> means this Agent has no recalibration, and the app shows none. A press names an action
/// of a choice the Agent sent and the serials of the answer that was on the screen; it never carries a value.
/// </summary>
public interface IWpdCalibrationClient
{
    /// <summary>The state of the flow. It changes nothing in the Agent.</summary>
    Task<WpdV3Reply<WpdV3Calibration>> ReadCalibrationAsync(CancellationToken cancellationToken = default);

    /// <summary>
    /// One press of a choice of the flow, made by a person. The answer comes when the Agent has taken the press (or refused it);
    /// what it did is read from the next <see cref="ReadCalibrationAsync"/>.
    /// </summary>
    Task<WpdV3Reply<WpdV3PressResult>> RecalibrationAsync(WpdV3RecalibrationPress press, CancellationToken cancellationToken = default);
}

/// <summary>
/// The AF area move of an Agent built with it (#351, #426, optional). The first read tells whether the Agent has it: a refusal with
/// <c>UnsupportedOperation</c> means this Agent has no AF area move, and the app shows none. A press names the camera, the frame that
/// was clicked, its size and the clicked pixel; it never carries a position, which the Agent computes.
/// </summary>
public interface IWpdAfAreaClient
{
    /// <summary>Where a click may be sent and the rectangles of each camera. It changes nothing in the Agent.</summary>
    Task<WpdV3Reply<WpdV3AfArea>> ReadAfAreaAsync(CancellationToken cancellationToken = default);

    /// <summary>
    /// One click on the picture of a camera, made by a person. The answer comes when the Agent has taken the press (or refused it);
    /// what it did is read from the next <see cref="ReadAfAreaAsync"/>.
    /// </summary>
    Task<WpdV3Reply<WpdV3PressResult>> MoveAfAreaAsync(WpdV3AfAreaPress press, CancellationToken cancellationToken = default);
}

/// <summary>
/// The AF frame move of both cameras from the joined picture of an Agent built with it (#442, optional). The first read tells whether the
/// Agent has it: a refusal with <c>UnsupportedOperation</c> means this Agent has no such move, and the app shows none. The first press
/// names the joined picture that was clicked (its number, its placement serial and its size) and the clicked pixel; it never carries a
/// camera or a position, which the Agent computes. The second click of a double click has no press.
/// </summary>
public interface IWpdAfAreaJoinedClient
{
    /// <summary>Where a click on the joined picture may be sent and the places of the answer. It changes nothing in the Agent.</summary>
    Task<WpdV3Reply<WpdV3AfAreaJoined>> ReadAfAreaJoinedAsync(CancellationToken cancellationToken = default);

    /// <summary>
    /// The first click on the joined picture, made by a person. The answer comes when the Agent has taken the press (or refused it);
    /// what it did is read from the next <see cref="ReadAfAreaJoinedAsync"/>.
    /// </summary>
    Task<WpdV3Reply<WpdV3PressResult>> MoveJoinedAfAreaAsync(WpdV3AfAreaJoinedPress press, CancellationToken cancellationToken = default);

}

/// <summary>
/// The focus marks of the AF frames of an Agent built with them (#442, optional). It is a separate interface so that a client that
/// reads <c>afArea</c> only does not have to implement it. The read tells whether the Agent has it: a refusal with
/// <c>UnsupportedOperation</c> means this Agent has no marks, and the app draws the frame of each camera without one. The read has no
/// press and changes nothing in the Agent, and the Agent sends nothing to a camera to answer it.
/// </summary>
public interface IWpdAfAreaMarksClient
{
    /// <summary>
    /// The focus mark of the Live View header of each camera, with the number of the frame it was read from. A screen applies the mark to
    /// the frame of <see cref="IWpdAfAreaClient.ReadAfAreaAsync"/> only when the frame numbers are the same.
    /// </summary>
    Task<WpdV3Reply<WpdV3AfAreaMarks>> ReadAfAreaMarksAsync(CancellationToken cancellationToken = default);
}

/// <summary>
/// The overlap of the joined live picture of an Agent built with it (#454, optional): the columns of each row that both cameras cover,
/// for the band that a screen paints over that picture. It is a separate interface so that a client that does not read it does not have to
/// implement it. A refusal with <c>UnsupportedOperation</c> means this Agent has no overlap, and the screen paints no band. The read has
/// no press and changes nothing in the Agent, and the Agent sends nothing to a camera to answer it.
/// </summary>
public interface IWpdCompositeOverlapClient
{
    /// <summary>
    /// The overlap of the picture the Agent shows, with the numbers that name that picture. A screen paints it only over a picture that
    /// has the same placement serial, size and seam column, and uses it for nothing else.
    /// </summary>
    Task<WpdV3Reply<WpdV3CompositeOverlap>> ReadCompositeOverlapAsync(CancellationToken cancellationToken = default);
}

/// <summary>
/// The hand adjustment of the result screen (#445, optional). A refusal with UnsupportedOperation means the Agent has no such part, and
/// the screen shows no hand adjustment. Reading changes nothing in the Agent; the Agent sends nothing to a camera for it.
/// </summary>
public interface IWpdResultAdjustClient
{
    /// <summary>
    /// Whether the adjustment is offered for the result on the screen, what the Agent is doing, the amount entered, the sentences and
    /// which buttons may be pressed. It changes nothing in the Agent.
    /// </summary>
    Task<WpdV3Reply<WpdV3ResultAdjust>> ReadResultAdjustAsync(CancellationToken cancellationToken = default);

    /// <summary>
    /// A step, back to no hand amount, make the composite again from the saved photos, or keep the position as the calibration (#471),
    /// made by a person. The answer comes when the Agent has taken the press (or refused it); the remake and the keep are not waited for,
    /// and their progress and result are read from <see cref="ReadResultAdjustAsync"/> and from <c>state</c>.
    /// </summary>
    Task<WpdV3Reply<WpdV3PressResult>> AdjustResultAsync(WpdV3AdjustResultPress press, CancellationToken cancellationToken = default);
}

/// <summary>
/// The put-away of the result screen (#449, optional). The press is sent once, only when a person puts the result away with the retake
/// button; it is never sent by a timer, a change of the screen or a read of the state. Whether Live View starts after it is decided by
/// the Agent alone, and the answer says only that the press was taken. A refusal with UnknownPress means the Agent has no such part.
/// </summary>
public interface IWpdResultDismissClient
{
    /// <summary>One call sends one request and is never sent again; what the Agent did is read from <c>state</c>.</summary>
    Task<WpdV3Reply<WpdV3PressResult>> DismissResultAsync(WpdV3DismissResultPress press, CancellationToken cancellationToken = default);
}

/// <summary>
/// Whether the Agent will send nothing more to any camera (#451, optional). The read has no press and changes nothing in the Agent; the
/// app asks it only while it is closing. A refusal with UnsupportedOperation means the Agent has no such part, and the app closes only as
/// it did before the operation existed.
/// </summary>
public interface IWpdSendsEndedClient
{
    Task<WpdV3Reply<WpdV3SendsEnded>> ReadSendsEndedAsync(CancellationToken cancellationToken = default);
}

/// <summary>
/// The preview of the seam crops of the result screen (#446, optional). A refusal with UnsupportedOperation means the Agent has no such
/// part, and the screen keeps the saved crops. Reading changes nothing in the Agent: the Agent draws the preview by itself when the hand
/// amount changes, and the screen only reads what is drawn. The composite is saved by the remake of <see cref="IWpdResultAdjustClient"/>
/// alone.
/// </summary>
public interface IWpdResultPreviewClient
{
    /// <summary>
    /// The state of the preview and, when it is shown, the crop <paramref name="slot"/> of it as a JPEG. <paramref name="previewSerial"/>
    /// is the number of the preview the screen waits for: a crop of any other number is not returned, so a picture of an older amount is
    /// never shown as the current one. With no slot, only the state is read. It changes nothing in the Agent.
    /// </summary>
    Task<WpdV3Reply<WpdV3ResultPreview>> ReadResultPreviewAsync(
        WpdV3SeamCropSlot? slot,
        int previewSerial,
        CancellationToken cancellationToken = default);
}

/// <summary>
/// The capture of one camera of an Agent built with it (#351, optional). The first read tells whether the Agent has it: a refusal with
/// <c>UnsupportedOperation</c> means this Agent has no capture of one camera, and the app shows none. The read lists the cameras and
/// the sentence of each button; it does not say whether a button may be pressed now, which is the capture permission of
/// <c>state</c>. A press names the camera and the serial of the picture that was on the screen, as a pair capture names the serial.
/// </summary>
public interface IWpdOneCameraClient
{
    /// <summary>The cameras a capture of one camera may be asked for and the button of each. It changes nothing in the Agent.</summary>
    Task<WpdV3Reply<WpdV3OneCameraCapture>> ReadOneCameraCaptureAsync(CancellationToken cancellationToken = default);

    /// <summary>
    /// A capture of the camera <paramref name="cameraAlias"/>, made by a person. <paramref name="seenSerial"/> is the placement
    /// serial of the picture that was on the screen. The answer comes when the Agent has taken the press (or refused it); the
    /// progress and the result are read from <c>state</c>.
    /// </summary>
    Task<WpdV3Reply<WpdV3PressResult>> CaptureOneAsync(string cameraAlias, int seenSerial, CancellationToken cancellationToken = default);
}

/// <summary>
/// Typed client for <c>a0.camera-agent.wpd-dual.v3</c> (Issue #351, stage 3). One call sends exactly one request.
/// Nothing here retries and nothing sends a press again: a press whose answer did not come is read from
/// <c>state</c> and, if the person wants it, done again by the person with a new press ID. This class never makes
/// a press ID for a press the person did not make.
/// </summary>
/// <remarks>
/// <para>
/// The first request is always <c>hello</c>, and nothing else is written until the Agent's answer was accepted:
/// the stage is read from that answer only. If the answer is in another version's envelope or reports a stage other
/// than 3 (the codec throws both with <c>WpdDualProtocolRequired</c>), the client stops: it sends nothing more to
/// that Agent and does not speak an earlier agreement to it. The one v3 request an Agent of an earlier version ever
/// sees is the <c>hello</c>.
/// </para>
/// <para>
/// Every answer is checked by <see cref="WpdCameraAgentProtocolV3Codec"/> before this class hands it on. A
/// violation is rethrown and marks the Agent distrusted (except a version mismatch before a hello was accepted);
/// the caller then stops and closes the live view by sending <see cref="WpdV3Press.StopLive"/>, which stays possible
/// once the Agent's hello was accepted. A transport failure (connect, identity check, timeout, a pipe that closes
/// early) is thrown as it is and does not mark the Agent distrusted, because the Agent said nothing wrong.
/// </para>
/// <para>
/// The Agent answers a capture, a release and an approval when it has taken the press, not when the work is done,
/// so those waits are as short as a hand step's. The sentence of a refused press is the one of the Agent's own
/// table in <c>hello</c>; this class does not write a sentence of its own.
/// </para>
/// <para>
/// It does not replace <see cref="WpdCameraAgentClient"/> or <see cref="WpdCameraAgentClientV2"/>, which speak the
/// earlier versions and are not changed.
/// </para>
/// </remarks>
public sealed class WpdCameraAgentClientV3 :
    IWpdCameraAgentClientV3, IWpdRecordingDestinationPreparationClient, IWpdCameraSettingsClient, IWpdSeamViewClient,
    IWpdCalibrationClient, IWpdAfAreaClient, IWpdAfAreaJoinedClient, IWpdAfAreaMarksClient, IWpdCompositeOverlapClient, IWpdOneCameraClient,
    IWpdResultAdjustClient, IWpdResultPreviewClient, IWpdResultDismissClient, IWpdSendsEndedClient, IWpdResultOriginalsClient,
    IWpdRigLayoutClient
{
    /// <summary>Longest wait for hello, state, a frame, a hand step and a return to the automatic position. A frame is already in the Agent's memory.</summary>
    public static readonly TimeSpan DefaultRequestTimeout = TimeSpan.FromSeconds(5);

    /// <summary>
    /// Longest wait for a StartLive or StopLive answer, and for a DismissResult answer. StartLive opens the camera bodies, and the Agent
    /// may start Live View before it answers a DismissResult. Not measured yet.
    /// </summary>
    public static readonly TimeSpan DefaultPressTimeout = TimeSpan.FromSeconds(60);

    /// <summary>
    /// Longest wait for the answer to a pair capture, a hold release or a settings approval. The Agent answers when it
    /// has taken the press; the work itself is shown by <c>state</c>.
    /// </summary>
    public static readonly TimeSpan DefaultStage3PressTimeout = TimeSpan.FromSeconds(5);

    private readonly IHardwareCameraAgentTransport _transport;
    private readonly Func<string> _requestIdFactory;
    private readonly Func<string> _pressIdFactory;
    private readonly TimeSpan _requestTimeout;
    private readonly TimeSpan _pressTimeout;
    private readonly TimeSpan _stage3PressTimeout;
    private readonly object _gate = new();
    private readonly HashSet<string> _usedPressIds = new(StringComparer.Ordinal);
    private WpdV3HelloResult? _acceptedHello;
    private bool _distrusted;
    private bool _versionMismatch;

    public WpdCameraAgentClientV3(
        IHardwareCameraAgentTransport transport,
        Func<string>? requestIdFactory = null,
        Func<string>? pressIdFactory = null,
        TimeSpan? requestTimeout = null,
        TimeSpan? pressTimeout = null,
        TimeSpan? stage3PressTimeout = null)
    {
        _transport = transport ?? throw new ArgumentNullException(nameof(transport));
        _requestIdFactory = requestIdFactory ?? (() => $"wd-{Guid.NewGuid():N}");
        _pressIdFactory = pressIdFactory ?? WpdCameraAgentProtocolV3Codec.NewPressId;
        _requestTimeout = ValidateTimeout(requestTimeout ?? DefaultRequestTimeout, nameof(requestTimeout));
        _pressTimeout = ValidateTimeout(pressTimeout ?? DefaultPressTimeout, nameof(pressTimeout));
        _stage3PressTimeout = ValidateTimeout(stage3PressTimeout ?? DefaultStage3PressTimeout, nameof(stage3PressTimeout));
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

    public WpdV3HelloResult? AcceptedHello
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

    public async Task<WpdV3Reply<WpdV3HelloResult>> HelloAsync(CancellationToken cancellationToken = default)
    {
        ThrowIfVersionMismatch();
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateHelloRequest(requestId);
        var reply = await ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeHelloResponse(json, requestId),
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

    public async Task<WpdV3Reply<WpdV3StateResult>> GetStateAsync(CancellationToken cancellationToken = default)
    {
        var aliases = RequireHello().Cameras;
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateStateRequest(requestId);
        return await ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(json, requestId, aliases),
            cancellationToken).ConfigureAwait(false);
    }

    /// <summary>
    /// Sends one StartLive or StopLive with a new press ID and returns the Agent's answer. A thrown exception, a
    /// timeout or a refusal leaves the press as it is; it is not sent again. The caller reads <c>state</c>.
    /// </summary>
    public async Task<WpdV3Reply<WpdV3PressResult>> PressAsync(
        WpdV3Press press,
        CancellationToken cancellationToken = default)
    {
        if (press is not (WpdV3Press.StartLive or WpdV3Press.StopLive))
        {
            throw new ArgumentException("Only StartLive and StopLive are sent by this call.", nameof(press));
        }

        var hello = RequireHello();
        if (IsDistrusted && press != WpdV3Press.StopLive)
        {
            throw DistrustedException();
        }

        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreatePressRequest(requestId, press, pressId);
        var sent = new WpdV3PressResult { Press = press, PressId = pressId };
        return await ExchangePressAsync(request, _pressTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    /// <summary>
    /// Sends one hand step with a new press ID. Only a camera that <c>hello</c> lists as movable is written; the
    /// reference camera and an alias the Agent did not list are refused here, before anything reaches the wire.
    /// A step whose answer did not come is not sent again: the person presses again if they want it.
    /// </summary>
    public async Task<WpdV3Reply<WpdV3PressResult>> StepPositionAsync(
        string cameraAlias,
        WpdV3StepDirection direction,
        WpdV3StepSize size,
        int seenSerial,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();

        // Checked before a press ID is made: a step that is not sent does not use an ID.
        WpdCameraAgentProtocolV3Codec.ValidateStepPosition(cameraAlias, direction, size, seenSerial, hello);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateStepPositionRequest(
            requestId, pressId, cameraAlias, direction, size, seenSerial, hello);
        var sent = new WpdV3PressResult
        {
            Press = WpdV3Press.StepPosition,
            PressId = pressId,
            CameraAlias = cameraAlias,
            Direction = direction,
            Size = size,
            SeenSerial = seenSerial,
        };
        return await ExchangePressAsync(request, _requestTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdV3Reply<WpdV3PressResult>> CapturePairAsync(
        int seenSerial,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV3Codec.ValidateSeenSerial(seenSerial);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateCapturePairRequest(requestId, pressId, seenSerial);
        var sent = new WpdV3PressResult { Press = WpdV3Press.CapturePair, PressId = pressId, SeenSerial = seenSerial };
        return await ExchangePressAsync(request, _stage3PressTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdV3Reply<WpdV3PressResult>> FocusAsync(WpdV3Press action, string alias, CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV3Codec.ValidateFocus(action, alias, hello);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateFocusRequest(requestId, pressId, action, alias, hello);
        var sent = new WpdV3PressResult { Press = action, CameraAlias = alias, PressId = pressId };
        return await ExchangePressAsync(request, _requestTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    /// <summary>The return to the automatic position is waited on as a hand step is: it is the same kind of press.</summary>
    public async Task<WpdV3Reply<WpdV3PressResult>> ReturnToAutomaticAsync(
        int seenSerial,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV3Codec.ValidateSeenSerial(seenSerial);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateReturnToAutomaticRequest(requestId, pressId, seenSerial);
        var sent = new WpdV3PressResult { Press = WpdV3Press.ReturnToAutomatic, PressId = pressId, SeenSerial = seenSerial };
        return await ExchangePressAsync(request, _requestTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    /// <summary>The estimate button is waited on as a hand step is: the Agent takes the press and estimates afterwards.</summary>
    public async Task<WpdV3Reply<WpdV3PressResult>> AutoAdjustAsync(
        int seenSerial,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV3Codec.ValidateSeenSerial(seenSerial);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateAutoAdjustRequest(requestId, pressId, seenSerial);
        var sent = new WpdV3PressResult { Press = WpdV3Press.AutoAdjust, PressId = pressId, SeenSerial = seenSerial };
        return await ExchangePressAsync(request, _requestTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdV3Reply<WpdV3PressResult>> ReleaseCameraHoldAsync(
        int seenHoldSerial,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV3Codec.ValidateSeenToken(seenHoldSerial, "The serial of the hold on the screen is 1 to 2,147,483,647.");
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateReleaseCameraHoldRequest(requestId, pressId, seenHoldSerial);
        var sent = new WpdV3PressResult { Press = WpdV3Press.ReleaseCameraHold, PressId = pressId, SeenHoldSerial = seenHoldSerial };
        return await ExchangePressAsync(request, _stage3PressTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdV3Reply<WpdV3PressResult>> ApproveCaptureSettingsAsync(
        int seenSettingsSerial,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV3Codec.ValidateSeenToken(seenSettingsSerial, "The serial of the settings on the screen is 1 to 2,147,483,647.");
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateApproveCaptureSettingsRequest(requestId, pressId, seenSettingsSerial);
        var sent = new WpdV3PressResult
        {
            Press = WpdV3Press.ApproveCaptureSettings,
            PressId = pressId,
            SeenSettingsSerial = seenSettingsSerial,
        };
        return await ExchangePressAsync(request, _stage3PressTimeout, requestId, sent, hello, cancellationToken).ConfigureAwait(false);
    }

    public Task<WpdV3Reply<WpdV3RecordingDestinationPreparation>> ReadRecordingDestinationPreparationAsync(
        CancellationToken cancellationToken = default)
    {
        var aliases = RequireTrustedHello().Cameras;
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateRecordingDestinationPreparationRequest(requestId);
        return ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeRecordingDestinationPreparationResponse(json, requestId, aliases),
            cancellationToken);
    }

    /// <summary>The Agent acknowledges the press. Read the preparation status for progress and completion.</summary>
    public Task<WpdV3Reply<WpdV3PressResult>> PrepareRecordingDestinationAsync(CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreatePrepareRecordingDestinationRequest(requestId, pressId);
        var sent = new WpdV3PressResult { Press = WpdV3Press.PrepareRecordingDestination, PressId = pressId };
        return ExchangePressAsync(request, _stage3PressTimeout, requestId, sent, hello, cancellationToken);
    }

    public Task<WpdV3Reply<WpdV3CameraSettings>> ReadCameraSettingsAsync(CancellationToken cancellationToken = default)
    {
        var aliases = RequireTrustedHello().Cameras;
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateCameraSettingsRequest(requestId);
        return ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeCameraSettingsResponse(json, requestId, aliases),
            cancellationToken);
    }

    public Task<WpdV3Reply<WpdV3SeamView>> ReadSeamViewAsync(CancellationToken cancellationToken = default)
    {
        _ = RequireTrustedHello();
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateSeamViewRequest(requestId);
        return ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(json, requestId),
            cancellationToken);
    }

    public Task<WpdV3Reply<WpdV3Calibration>> ReadCalibrationAsync(CancellationToken cancellationToken = default)
    {
        _ = RequireTrustedHello();
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateCalibrationRequest(requestId);
        return ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeCalibrationResponse(json, requestId),
            cancellationToken);
    }

    /// <summary>
    /// The press is checked before a press ID is made. The Agent answers when it has taken the press: a shot, a computation and the
    /// writing of a decision go on afterwards and are read from <see cref="ReadCalibrationAsync"/>, so every action waits as a pair
    /// capture does.
    /// </summary>
    public Task<WpdV3Reply<WpdV3PressResult>> RecalibrationAsync(
        WpdV3RecalibrationPress press,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV3Codec.ValidateRecalibrationPress(press);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateRecalibrationPressRequest(requestId, pressId, press);
        var sent = new WpdV3PressResult { Press = WpdV3Press.Recalibration, PressId = pressId, Recalibration = press };
        return ExchangePressAsync(request, _stage3PressTimeout, requestId, sent, hello, cancellationToken);
    }

    public Task<WpdV3Reply<WpdV3AfArea>> ReadAfAreaAsync(CancellationToken cancellationToken = default)
    {
        var aliases = RequireTrustedHello().Cameras;
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateAfAreaRequest(requestId);
        return ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaResponse(json, requestId, aliases),
            cancellationToken);
    }

    /// <summary>
    /// The press is checked before a press ID is made. The Agent takes the press at once, as it takes a focus press, and the move
    /// goes on afterwards: it is read from <see cref="ReadAfAreaAsync"/>.
    /// </summary>
    public Task<WpdV3Reply<WpdV3PressResult>> MoveAfAreaAsync(
        WpdV3AfAreaPress press,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV3Codec.ValidateMoveAfAreaPress(press, hello.Cameras);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaPressRequest(requestId, pressId, press, hello.Cameras);
        var sent = new WpdV3PressResult { Press = WpdV3Press.MoveAfArea, PressId = pressId, AfArea = press };
        return ExchangePressAsync(request, _requestTimeout, requestId, sent, hello, cancellationToken);
    }

    public Task<WpdV3Reply<WpdV3AfAreaMarks>> ReadAfAreaMarksAsync(CancellationToken cancellationToken = default)
    {
        var aliases = RequireTrustedHello().Cameras;
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateAfAreaMarksRequest(requestId);
        return ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaMarksResponse(json, requestId, aliases),
            cancellationToken);
    }

    public Task<WpdV3Reply<WpdV3CompositeOverlap>> ReadCompositeOverlapAsync(CancellationToken cancellationToken = default)
    {
        RequireTrustedHello();
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateCompositeOverlapRequest(requestId);
        return ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeCompositeOverlapResponse(json, requestId),
            cancellationToken);
    }

    public Task<WpdV3Reply<WpdV3AfAreaJoined>> ReadAfAreaJoinedAsync(CancellationToken cancellationToken = default)
    {
        var aliases = RequireTrustedHello().Cameras;
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateAfAreaJoinedRequest(requestId);
        return ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeAfAreaJoinedResponse(json, requestId, aliases),
            cancellationToken);
    }

    /// <summary>
    /// The press is checked before a press ID is made. The Agent takes the press at once, as it takes a focus press, and the move
    /// goes on afterwards: it is read from <see cref="ReadAfAreaJoinedAsync"/>.
    /// </summary>
    public Task<WpdV3Reply<WpdV3PressResult>> MoveJoinedAfAreaAsync(
        WpdV3AfAreaJoinedPress press,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV3Codec.ValidateMoveAfAreaJoinedPress(press);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateMoveAfAreaJoinedPressRequest(requestId, pressId, press);
        var sent = new WpdV3PressResult { Press = WpdV3Press.MoveAfAreaJoined, PressId = pressId, AfAreaJoined = press };
        return ExchangePressAsync(request, _requestTimeout, requestId, sent, hello, cancellationToken);
    }

    public Task<WpdV3Reply<WpdV3ResultAdjust>> ReadResultAdjustAsync(CancellationToken cancellationToken = default)
    {
        RequireTrustedHello();
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateResultAdjustRequest(requestId);
        return ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeResultAdjustResponse(json, requestId),
            cancellationToken);
    }

    /// <summary>
    /// One request with no field and no press ID: it changes nothing in the Agent, sends nothing to a camera and is not a press. The
    /// answer is read against the cameras of <c>hello</c>; an answer that breaks the agreement is a violation and distrusts the Agent, as
    /// for any other read. An Agent without the part refuses with <c>UnsupportedOperation</c>.
    /// </summary>
    public Task<WpdV3Reply<WpdV3ResultOriginals>> ReadResultOriginalsAsync(CancellationToken cancellationToken = default)
    {
        var aliases = RequireTrustedHello().Cameras;
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateResultOriginalsRequest(requestId);
        return ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeResultOriginalsResponse(json, requestId, aliases),
            cancellationToken);
    }

    /// <summary>
    /// The press is checked before a press ID is made. The Agent answers when it has taken the press, as it does for a hand step: a
    /// remake or a keep goes on afterwards and is read from <see cref="ReadResultAdjustAsync"/> and from <c>state</c>.
    /// </summary>
    public Task<WpdV3Reply<WpdV3PressResult>> AdjustResultAsync(
        WpdV3AdjustResultPress press,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV3Codec.ValidateAdjustResultPress(press);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateAdjustResultPressRequest(requestId, pressId, press);
        var sent = new WpdV3PressResult { Press = WpdV3Press.AdjustResult, PressId = pressId, AdjustResult = press };
        return ExchangePressAsync(request, _requestTimeout, requestId, sent, hello, cancellationToken);
    }

    /// <summary>
    /// The press is checked before a press ID is made. The Agent answers when it has taken the press; whether Live View started is read
    /// from <c>state</c>. One call sends one request: nothing is sent again. The Agent may start Live View before it answers (the start
    /// that was kept for the result), so the press waits as long as a Live press.
    /// </summary>
    public Task<WpdV3Reply<WpdV3PressResult>> DismissResultAsync(
        WpdV3DismissResultPress press,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV3Codec.ValidateDismissResultPress(press);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateDismissResultPressRequest(requestId, pressId, press);
        var sent = new WpdV3PressResult { Press = WpdV3Press.DismissResult, PressId = pressId, DismissResult = press };
        return ExchangePressAsync(request, _pressTimeout, requestId, sent, hello, cancellationToken);
    }

    /// <summary>
    /// One request with no field and no press ID: it changes nothing in the Agent, sends nothing to a camera and is not a press (#463). The
    /// answer is read against the cameras of <c>hello</c>. The placement is only shown, so an answer whose content breaks the agreement is
    /// set aside by itself and does not distrust the Agent (#465): it comes back as a refusal with
    /// <see cref="WpdCameraAgentProtocolV3Codec.RigLayoutNotUsedResultCode"/>, and Live View and capture go on. A fault of the envelope is
    /// still a violation that distrusts the Agent, as for any other read. An Agent without the part refuses with <c>UnsupportedOperation</c>.
    /// </summary>
    public Task<WpdV3Reply<WpdV3RigLayout>> ReadRigLayoutAsync(CancellationToken cancellationToken = default)
    {
        var aliases = RequireTrustedHello().Cameras;
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateRigLayoutRequest(requestId);
        return ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeRigLayoutResponseForDisplay(json, requestId, aliases),
            cancellationToken);
    }

    /// <summary>
    /// The press is checked before a press ID is made. The Agent answers when it has taken the press; the new placement is read from
    /// <see cref="ReadRigLayoutAsync"/>. One call sends one request: nothing is sent again, and the press is sent only for a person's press.
    /// </summary>
    public Task<WpdV3Reply<WpdV3PressResult>> SwapSidesAsync(
        WpdV3SwapSidesPress press,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV3Codec.ValidateSwapSidesPress(press);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateSwapSidesPressRequest(requestId, pressId, press);
        var sent = new WpdV3PressResult { Press = WpdV3Press.SwapSides, PressId = pressId, SwapSides = press };
        // The Agent rebuilds the Live View lanes for the new placement, as it does for a Live View start, so the wait is the one of a start (#464).
        return ExchangePressAsync(request, _pressTimeout, requestId, sent, hello, cancellationToken);
    }

    /// <summary>
    /// As <see cref="SwapSidesAsync"/>. The Agent takes the turns from stage 2 of #463; an older Agent offers no turn and refuses with
    /// <c>UnknownPress</c>, which is returned as a refusal (the turn is "not supported"); nothing is sent again.
    /// </summary>
    public Task<WpdV3Reply<WpdV3PressResult>> TurnCameraAsync(
        WpdV3TurnCameraPress press,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV3Codec.ValidateTurnCameraPress(press);
        if (!hello.Cameras.Contains(press.CameraAlias, StringComparer.Ordinal))
        {
            throw new ArgumentException("The camera of a TurnCamera press is not a camera of hello.", nameof(press));
        }

        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateTurnCameraPressRequest(requestId, pressId, press);
        var sent = new WpdV3PressResult { Press = WpdV3Press.TurnCamera, PressId = pressId, TurnCamera = press };
        // The Agent rebuilds the Live View lanes for the new placement, as it does for a Live View start, so the wait is the one of a start (#464).
        return ExchangePressAsync(request, _pressTimeout, requestId, sent, hello, cancellationToken);
    }

    /// <summary>As <see cref="TurnCameraAsync"/>.</summary>
    public Task<WpdV3Reply<WpdV3PressResult>> TurnBothAsync(
        WpdV3TurnBothPress press,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV3Codec.ValidateTurnBothPress(press);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateTurnBothPressRequest(requestId, pressId, press);
        var sent = new WpdV3PressResult { Press = WpdV3Press.TurnBoth, PressId = pressId, TurnBoth = press };
        // The Agent rebuilds the Live View lanes for the new placement, as it does for a Live View start, so the wait is the one of a start (#464).
        return ExchangePressAsync(request, _pressTimeout, requestId, sent, hello, cancellationToken);
    }

    /// <summary>
    /// One request with no field and no press ID: it changes nothing in the Agent and is not a press. An answer that breaks the agreement
    /// is a violation and distrusts the Agent, as for any other read.
    /// </summary>
    public Task<WpdV3Reply<WpdV3SendsEnded>> ReadSendsEndedAsync(CancellationToken cancellationToken = default)
    {
        RequireTrustedHello();
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateSendsEndedRequest(requestId);
        return ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeSendsEndedResponse(json, requestId),
            cancellationToken);
    }

    /// <summary>
    /// The request is checked before it is written. The answer is held to the slot and the number that were asked for: a crop of another
    /// slot or of another number is a violation, and the Agent is distrusted as for any answer that breaks the agreement.
    /// </summary>
    public Task<WpdV3Reply<WpdV3ResultPreview>> ReadResultPreviewAsync(
        WpdV3SeamCropSlot? slot,
        int previewSerial,
        CancellationToken cancellationToken = default)
    {
        RequireTrustedHello();
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateResultPreviewRequest(requestId, slot, previewSerial);
        return ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeResultPreviewResponse(json, requestId, slot, previewSerial),
            cancellationToken);
    }

    public Task<WpdV3Reply<WpdV3OneCameraCapture>> ReadOneCameraCaptureAsync(CancellationToken cancellationToken = default)
    {
        var aliases = RequireTrustedHello().Cameras;
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateOneCameraCaptureRequest(requestId);
        return ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeOneCameraCaptureResponse(json, requestId, aliases),
            cancellationToken);
    }

    /// <summary>
    /// The press is checked before a press ID is made. The Agent answers when it has taken the press, as it does for a pair capture,
    /// and the shot goes on afterwards: it is read from <c>state</c>.
    /// </summary>
    public Task<WpdV3Reply<WpdV3PressResult>> CaptureOneAsync(
        string cameraAlias,
        int seenSerial,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV3Codec.ValidateCaptureOnePress(cameraAlias, seenSerial, hello.Cameras);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateCaptureOnePressRequest(requestId, pressId, cameraAlias, seenSerial, hello.Cameras);
        var sent = new WpdV3PressResult { Press = WpdV3Press.CaptureOne, PressId = pressId, CameraAlias = cameraAlias, SeenSerial = seenSerial };
        return ExchangePressAsync(request, _stage3PressTimeout, requestId, sent, hello, cancellationToken);
    }

    /// <summary>
    /// The press is checked before a press ID is made. Opening and closing the panel may stop or start Live first (the Agent does
    /// it as the Live buttons do), so they wait as long as a Live press; the other presses are taken at once.
    /// </summary>
    public Task<WpdV3Reply<WpdV3PressResult>> CameraSettingsAsync(
        WpdV3CameraSettingsPress press,
        CancellationToken cancellationToken = default)
    {
        var hello = RequireTrustedHello();
        WpdCameraAgentProtocolV3Codec.ValidateCameraSettingsPress(press, hello.Cameras);
        var requestId = _requestIdFactory();
        var pressId = NewUnusedPressId();
        var request = WpdCameraAgentProtocolV3Codec.CreateCameraSettingsPressRequest(requestId, pressId, press, hello.Cameras);
        var sent = new WpdV3PressResult { Press = WpdV3Press.CameraSettings, PressId = pressId, CameraSettings = press };
        var timeout = press.Action is WpdV3CameraSettingsAction.OpenPanel or WpdV3CameraSettingsAction.ClosePanel ? _pressTimeout : _requestTimeout;
        return ExchangePressAsync(request, timeout, requestId, sent, hello, cancellationToken);
    }

    public async Task<WpdV3Reply<WpdFrameResult>> GetFrameAsync(
        string cameraAlias,
        CancellationToken cancellationToken = default)
    {
        var aliases = RequireTrustedHello().Cameras;
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateFrameRequest(requestId, cameraAlias, aliases);
        return await ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeFrameResponse(json, requestId, cameraAlias, aliases),
            cancellationToken).ConfigureAwait(false);
    }

    public async Task<WpdV3Reply<WpdV3CompositeFrameResult>> GetCompositeFrameAsync(
        CancellationToken cancellationToken = default)
    {
        RequireTrustedHello();
        var requestId = _requestIdFactory();
        var request = WpdCameraAgentProtocolV3Codec.CreateCompositeFrameRequest(requestId);
        return await ExchangeAsync(
            request,
            _requestTimeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializeCompositeFrameResponse(json, requestId),
            cancellationToken).ConfigureAwait(false);
    }

    private Task<WpdV3Reply<WpdV3PressResult>> ExchangePressAsync(
        string requestJson,
        TimeSpan timeout,
        string requestId,
        WpdV3PressResult sent,
        WpdV3HelloResult hello,
        CancellationToken cancellationToken) =>
        ExchangeAsync(
            requestJson,
            timeout,
            json => WpdCameraAgentProtocolV3Codec.DeserializePressResponse(json, requestId, sent, hello),
            cancellationToken);

    private async Task<WpdV3Reply<T>> ExchangeAsync<T>(
        string requestJson,
        TimeSpan timeout,
        Func<string, WpdV3Reply<T>> deserialize,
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
                    string.Equals(exception.ErrorCode, WpdCameraAgentProtocolV3.RefusalCodes.ProtocolRequired, StringComparison.Ordinal))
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
            if (!WpdCameraAgentProtocolV3Codec.IsValidPressId(pressId) || !_usedPressIds.Add(pressId))
            {
                throw new HardwareProtocolViolationException(
                    WpdCameraAgentProtocolV3.RefusalCodes.InvalidPressId,
                    "A press ID must be new, 32 lower-case hex digits and not all zero.");
            }
        }

        return pressId;
    }

    // Nothing but a hello is written before the Agent's hello was accepted, and nothing at all once the versions
    // are known not to match.
    private WpdV3HelloResult RequireHello()
    {
        ThrowIfVersionMismatch();
        return AcceptedHello ?? throw new InvalidOperationException("The Agent's hello has not been answered yet.");
    }

    // A distrusted Agent gets a hello, a state and a stop; any other request is refused here.
    private WpdV3HelloResult RequireTrustedHello()
    {
        var hello = RequireHello();
        if (IsDistrusted)
        {
            throw DistrustedException();
        }

        return hello;
    }

    private void ThrowIfVersionMismatch()
    {
        if (IsVersionMismatch)
        {
            throw new InvalidOperationException(
                "The Agent does not speak the stage 3 agreement; nothing is sent to it and no earlier agreement is used.");
        }
    }

    private static bool SameHello(WpdV3HelloResult first, WpdV3HelloResult second) =>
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
