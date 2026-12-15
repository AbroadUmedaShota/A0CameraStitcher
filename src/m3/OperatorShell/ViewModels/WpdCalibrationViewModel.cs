using System.IO;
using System.Windows;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>How a press of the calibration ended when it did not simply go through. The owner of the screen words it.</summary>
internal enum WpdCalibrationPressProblem
{
    /// <summary>The Agent answered with a refusal. The reasons of the calibration are in the rows that the Agent gives after it.</summary>
    Refused,

    /// <summary>No answer came, or the answer could not be read; a later read settles what happened. Nothing is sent again.</summary>
    Unconfirmed,

    /// <summary>The Agent broke the agreement. The screen stops trusting it.</summary>
    AgreementBroken,
}

/// <summary>A picture of an outcome as the screen shows it: the image, and the width in pixels of the file it was made from.</summary>
internal sealed record WpdCalibrationPicture(ImageSource Image, int FilePixelWidth);

/// <summary>One button of the calibration as the Agent offers it. Its words, its reason and its safe mark are the Agent's.</summary>
public sealed class WpdCalibrationChoiceViewModel
{
    internal WpdCalibrationChoiceViewModel(WpdV3CalibrationChoice choice, ICommand command)
    {
        Action = choice.Action;
        Label = choice.Label;
        Enabled = choice.Enabled;
        Reason = choice.Reason;
        IsSafe = choice.Safe;
        Command = command;
        CommandParameter = choice.Action;
    }

    public WpdV3RecalibrationAction Action { get; }

    /// <summary>The Agent's words for the button.</summary>
    public string Label { get; }

    /// <summary>What the Agent said. The button also needs the screen and the stage to allow it, which is the command's answer.</summary>
    public bool Enabled { get; }

    /// <summary>Why the Agent does not offer the press now; empty when it does.</summary>
    public string Reason { get; }

    public bool HasReason => Reason.Length > 0;

    /// <summary>The choice that leaves the calibration as it was. The first focus is put on it.</summary>
    public bool IsSafe { get; }

    public ICommand Command { get; }

    /// <summary>The action of the choice. The command presses exactly this action.</summary>
    public object? CommandParameter { get; }
}

/// <summary>
/// The one-button calibration on the screen. It copies the rows, the choices and the outcome that the Agent gave in its
/// answer to <c>calibration</c> and decides nothing: it does not read a verdict, a mark or a number, it has no sentence of its
/// own, and it gives the Agent's words as they came. A press is sent only when a person presses a button, once, and never again.
/// </summary>
/// <remarks>
/// <para>
/// The one command is the only sender of the press of the calibration. A press is sent only when the stage of the Agent whose
/// hello was accepted is 3, the screen allows it, and the Agent offers and enables that choice in the answer that is on the
/// screen (<see cref="WpdCalibrationControls"/>). The press is the action of the choice, with the serials of that answer.
/// The pictures of an outcome are opened only after the file's digest and length match what the Agent named, and are decoded
/// off the UI thread at a bounded size.
/// </para>
/// <para>
/// When the screen reads the calibration: once after the Agent was connected (which also tells whether this Agent has the
/// calibration at all), once after the Agent's answer to a press, and after every read of the state while the page of the
/// calibration is open (the flow is not idle, or the setup page that holds its entrance is shown). Otherwise it does not read.
/// </para>
/// </remarks>
public sealed class WpdCalibrationViewModel : ObservableObject
{
    /// <summary>The widest a picture is decoded for the screen. A wider file is decoded at this width, never at full size.</summary>
    internal const int MaximumDecodedWidth = 1920;

    // The first question of an Agent that answers nothing is asked this many times; then the Agent is taken as having no calibration.
    private const int MaximumFirstReadFailures = 3;

    private readonly Func<IWpdCameraAgentClientV3?> _client;
    private readonly SemaphoreSlim _agentIo;
    private readonly Func<bool> _screenAllowsAction;
    private readonly WpdCalibrationImageFiles _images;
    private readonly Func<byte[], WpdCalibrationPicture?> _decode;
    private readonly CancellationTokenSource _lifetime = new();
    private readonly AsyncRelayCommand<WpdV3RecalibrationAction> _press;
    private int? _stage;
    private bool? _supported;
    private int _firstReadFailures;
    private bool _readOwed;
    private bool _lastReadActive;
    private bool _entranceShown;
    private WpdV3Calibration? _calibration;
    private WpdV3Calibration? _sentAgainst;
    private bool _pressing;
    private bool _closed;
    private IReadOnlyList<WpdCalibrationChoiceViewModel> _choices = [];
    private (int FlowSerial, int? OutcomeId, IReadOnlyList<WpdV3CalibrationChoice> Choices)? _choicesOf;
    private (string RunId, int OutcomeId, string Digests)? _imagesOf;
    private CancellationTokenSource? _imageLoad;
    private WpdCalibrationPicture? _sample;
    private WpdCalibrationPicture? _seamCrops;

    // `agentIo` is the capture stage's own lock: one press or read at a time on the one client.
    internal WpdCalibrationViewModel(Func<IWpdCameraAgentClientV3?> client, SemaphoreSlim agentIo, Func<bool> screenAllowsAction,
        WpdCalibrationImageFiles images, Func<byte[], WpdCalibrationPicture?>? decoder = null)
    {
        _client = client;
        _agentIo = agentIo;
        _screenAllowsAction = screenAllowsAction;
        _images = images;
        _decode = decoder ?? DecodeBounded;
        _press = new AsyncRelayCommand<WpdV3RecalibrationAction>(PressAsync, CanSend);
    }

    /// <summary>Told when a press did not simply go through. The stage that owns the screen words it and stops trusting the Agent.</summary>
    internal Func<WpdCalibrationPressProblem, WpdV3Refusal?, Task>? ProblemReported { get; set; }

    /// <summary>
    /// Raised once when a read answers a flow that is not idle after the last answer that was read was idle: the flow has started. A lost
    /// state and a read that came back do not raise it again, because the last answer that was read is kept through both.
    /// </summary>
    internal event Action? FlowStarted;

    // The calibration as the Agent said it, for the stage of an Agent that speaks this agreement and has the calibration only.
    private WpdV3Calibration? Flow => _supported == true && _stage == WpdCameraAgentProtocolV3.Stage ? _calibration : null;

    /// <summary>True when this Agent answered the question about the calibration. An Agent that did not has no calibration on the screen.</summary>
    public bool IsSupported => _supported == true;

    /// <summary>True when the Agent offers the entrance (an <c>open</c> choice is there).</summary>
    public bool IsOffered => Flow?.Choices.Any(choice => choice.Action == WpdV3RecalibrationAction.Open) == true;

    /// <summary>True when the flow is not idle: the action zone shows the calibration in place of the capture buttons.</summary>
    public bool IsActive => Flow is { Phase: not WpdV3CalibrationPhase.Idle };

    /// <summary>
    /// True when this Agent has the calibration and there is no answer of it on the screen now (the state was lost, or the read that follows
    /// its return did not answer yet). The capture buttons are not shown then either, because the flow may be open.
    /// </summary>
    public bool IsAnswerPending => _supported == true && Flow is null;

    /// <summary>
    /// True while the flow is open: it is not idle, or no answer is on the screen and the last answer that was read was not idle. The result
    /// that was held stays hidden through it, also while the state is lost and comes back.
    /// </summary>
    public bool IsFlowOpen => IsActive || (IsAnswerPending && _lastReadActive);

    /// <summary>True while a press of this screen is under way: no other press of the stage is sent beside it.</summary>
    internal bool IsPressing => _pressing;

    /// <summary>The Agent's own flag for the phases in which it works (shooting, computing, committing, composing).</summary>
    public bool Busy => Flow?.Busy == true;

    public IReadOnlyList<WpdV3Row> EntryRows => Flow?.EntryRows ?? [];

    /// <summary>The rows of the action zone while the flow is not idle.</summary>
    public IReadOnlyList<WpdV3Row> Rows => IsActive ? Flow?.Rows ?? [] : [];

    /// <summary>
    /// The rows that the Agent leaves when the flow is idle: what the last flow came to, a refusal of a press, a shot that failed.
    /// They stay until the next flow begins, and are shown as they are.
    /// </summary>
    public IReadOnlyList<WpdV3Row> IdleRows => Flow is { Phase: WpdV3CalibrationPhase.Idle } idle ? idle.Rows : [];

    public bool HasIdleRows => IdleRows.Count > 0;

    /// <summary>The rows of a recommendation to calibrate. Only the idle flow can carry one.</summary>
    public IReadOnlyList<WpdV3Row> SuggestRows => Flow?.Suggest?.Rows ?? [];

    /// <summary>The mark for the title bar: the Agent's words, set only when it gave some.</summary>
    public string? Chip => WpdCalibrationControls.ChipText(Flow);

    public IReadOnlyList<WpdV3Row> InForceRows => Flow?.InForce.Rows ?? [];

    public IReadOnlyList<WpdCalibrationChoiceViewModel> Choices => _choices;

    /// <summary>The entrance of the flow (the <c>open</c> choice), for the page and the recommendation that show only it.</summary>
    public WpdCalibrationChoiceViewModel? OpenChoice =>
        _choices.FirstOrDefault(choice => choice.Action == WpdV3RecalibrationAction.Open);

    /// <summary>True when the Agent carries a recommendation to calibrate.</summary>
    public bool HasSuggest => SuggestRows.Count > 0;

    /// <summary>The one command. Its parameter is the action of a choice, and it presses exactly that action.</summary>
    public ICommand PressCommand => _press;

    /// <summary>The sample composite, once the file is opened after its digest and length matched. Null before, and when it did not match.</summary>
    public ImageSource? SampleImage => _sample?.Image;

    public ImageSource? SeamCropsImage => _seamCrops?.Image;

    public bool HasSampleImage => _sample is not null;

    public bool HasSeamCropsImage => _seamCrops is not null;

    /// <summary>True when there is a column to draw a line at and a picture to draw it over.</summary>
    public bool HasNewSeam => NewSeamFraction is not null;

    public bool HasPreviousSeam => PreviousSeamFraction is not null;

    /// <summary>The columns of the sample where the Agent says the seam lies, in the pixels of the file. The screen draws a line there.</summary>
    public double? NewSeamX => Flow?.Outcome?.SeamColumns is { } columns ? columns.NewPx : null;

    public double? PreviousSeamX => Flow?.Outcome?.SeamColumns?.PreviousPx;

    // The same columns as shares of the picture's width, for a line drawn over a picture that was decoded smaller.
    public double? NewSeamFraction => FractionOf(NewSeamX);

    public double? PreviousSeamFraction => FractionOf(PreviousSeamX);

    public GridLength NewSeamBefore => Before(NewSeamFraction);

    public GridLength NewSeamAfter => After(NewSeamFraction);

    public GridLength PreviousSeamBefore => Before(PreviousSeamFraction);

    public GridLength PreviousSeamAfter => After(PreviousSeamFraction);

    private double? FractionOf(double? column) =>
        column is { } value && _sample is { FilePixelWidth: > 0 } sample
            ? Math.Clamp(value / sample.FilePixelWidth, 0, 1)
            : null;

    private static GridLength Before(double? fraction) => new(fraction ?? 0, GridUnitType.Star);

    private static GridLength After(double? fraction) => new(1 - (fraction ?? 0), GridUnitType.Star);

    // ---- when the calibration is read ---------------------------------------------------------------------------

    /// <summary>
    /// True when the stage should read the calibration now (it holds the Agent's lock while it does): the very first question has not
    /// been answered, a read is owed after a press or after the state was lost, the setup page that holds the entrance is shown, or the
    /// flow is not idle. An Agent that has no calibration is never asked again.
    /// </summary>
    internal bool WantsRead =>
        !_closed && _supported != false &&
        (_supported is null || _readOwed || _entranceShown || _calibration is { Phase: not WpdV3CalibrationPhase.Idle });

    /// <summary>The setup page that holds the entrance of the calibration is shown, or is not.</summary>
    internal void SetEntranceShown(bool shown)
    {
        if (_entranceShown == shown)
        {
            return;
        }

        _entranceShown = shown;
        Notify();
    }

    /// <summary>The capture stage read a state of the Agent: the calibration is of the stage of its accepted hello.</summary>
    internal void SetStage(int? agentStage)
    {
        if (_closed || _stage == agentStage)
        {
            return;
        }

        var shown = Flow;
        _stage = agentStage;
        if (ReferenceEquals(shown, Flow))
        {
            // The stage decides nothing that is shown (an Agent without the calibration has no flow in either case).
            return;
        }

        RebuildChoices();
        LoadImagesOfTheOutcome();
        Notify();
    }

    /// <summary>
    /// The state of the Agent was lost. What the screen holds of the calibration is dropped, and a read is owed once the state is back.
    /// Whether this Agent has the calibration is a fact of the Agent and is kept.
    /// </summary>
    internal void Reset()
    {
        if (_closed)
        {
            return;
        }

        // The read owed after the state came back is the read of the time the Agent is connected (the first of the times that the remarks of
        // this class name): the answer that was on the screen is gone, and the next one is read once without waiting for a press or a page.
        var shown = Flow;
        var waitedForAnswer = _sentAgainst is not null;
        _stage = null;
        _calibration = null;
        _sentAgainst = null;
        _readOwed = _supported == true;
        if (shown is null && !waitedForAnswer)
        {
            // Nothing that is shown or pressed depends on what was dropped, so nothing is told.
            return;
        }

        RebuildChoices();
        LoadImagesOfTheOutcome();
        Notify();
    }

    /// <summary>
    /// The Agent that was connected has ended and another one is connected: what the screen holds of the calibration is dropped as in
    /// <see cref="Reset"/>, and so is whether the Agent had the calibration, because that was a fact of the Agent that ended. The new Agent is
    /// asked once, as an Agent is when it is first connected.
    /// </summary>
    internal void ForgetAgent()
    {
        if (_closed)
        {
            return;
        }

        // Dropped first, while the flow that was shown is still known, so that the choices and the pictures of it are let go too.
        Reset();
        _supported = null;
        _firstReadFailures = 0;
        _readOwed = false;
        Notify();
    }

    /// <summary>
    /// The Agent is gone and nothing will be read from it again, so a flow that was open when its state was lost can no longer be taken as
    /// open. What the screen holds of the calibration was already dropped by <see cref="Reset"/>; this only forgets that the last answer was
    /// not idle. A state that is merely missed while the Agent runs is not this.
    /// </summary>
    internal void OnAgentGone()
    {
        if (_closed || !_lastReadActive)
        {
            return;
        }

        _lastReadActive = false;
        Notify();
    }

    /// <summary>
    /// Reads the calibration once. The caller holds the lock of the Agent. A read is not a press. A read that gets no answer changes
    /// nothing on the screen and is asked again by the next read of the state; a violation of the agreement is the caller's to handle.
    /// </summary>
    internal async Task ReadAsync(CancellationToken token)
    {
        if (_closed || _client() is not { } client)
        {
            return;
        }

        if (client is not IWpdCalibrationClient reader)
        {
            // An Agent without the part is never asked: there is nothing to ask it.
            MarkUnsupported();
            return;
        }

        if (client is not { IsDistrusted: false, IsVersionMismatch: false, AcceptedHello.Stage: WpdCameraAgentProtocolV3.Stage })
        {
            return;
        }

        WpdV3Reply<WpdV3Calibration> reply;
        try
        {
            reply = await reader.ReadCalibrationAsync(token).ConfigureAwait(true);
        }
        catch (HardwareCameraAgentServerIdentityException)
        {
            // A peer that is not the Agent is an I/O failure by type, but it is the caller's to handle as a break of the agreement.
            throw;
        }
        catch (Exception exception) when (exception is IOException or TimeoutException or OperationCanceledException or InvalidOperationException)
        {
            NoAnswer();
            return;
        }

        if (reply.Value is not { } answer)
        {
            if (_supported != true && reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation)
            {
                MarkUnsupported();
            }
            else
            {
                NoAnswer();
            }

            return;
        }

        _supported = true;
        _firstReadFailures = 0;
        _readOwed = false;
        _calibration = answer;
        var started = answer.Phase != WpdV3CalibrationPhase.Idle && !_lastReadActive;
        _lastReadActive = answer.Phase != WpdV3CalibrationPhase.Idle;
        if (!ReferenceEquals(answer, _sentAgainst))
        {
            _sentAgainst = null;
        }

        RebuildChoices();
        LoadImagesOfTheOutcome();
        Notify();
        if (started)
        {
            FlowStarted?.Invoke();
        }
    }

    private void MarkUnsupported()
    {
        _supported = false;
        _readOwed = false;
        _lastReadActive = false;
        _calibration = null;
        _sentAgainst = null;
        RebuildChoices();
        LoadImagesOfTheOutcome();
        Notify();
    }

    // No answer is not an answer: nothing on the screen moves. The first question is asked again a few times; a later read settles the rest.
    private void NoAnswer()
    {
        _readOwed = true;
        if (_supported is null && ++_firstReadFailures >= MaximumFirstReadFailures)
        {
            _supported = false;
            _readOwed = false;
        }

        Notify();
    }

    /// <summary>The screen's consent changed.</summary>
    internal void NotifyScreenChanged() => NotifyCommands();

    internal void Close()
    {
        if (_closed)
        {
            return;
        }

        _closed = true;
        _imageLoad?.Cancel();
        _lifetime.Cancel();
        NotifyCommands();
    }

    // ---- the press ---------------------------------------------------------------------------------------------

    // The one gate of every press: the stage, the screen and the Agent's own choice (WpdCalibrationControls), an Agent that is still
    // trusted, no press of this screen under way, and no press waiting for a newer answer.
    private bool CanSend(WpdV3RecalibrationAction action) => !_pressing && Allows(action);

    private bool Allows(WpdV3RecalibrationAction action) =>
        !_closed && _sentAgainst is null && Flow is { } flow && UsableClient() is not null &&
        (!IsDecision(action) || flow.Outcome is not null) &&
        WpdCalibrationControls.CanPress(_stage, flow, action, _screenAllowsAction());

    private IWpdCalibrationClient? UsableClient() =>
        _client() is { IsDistrusted: false, IsVersionMismatch: false } client ? client as IWpdCalibrationClient : null;

    // A decision names the outcome that was on the screen; an answer without one has nothing to name.
    private static bool IsDecision(WpdV3RecalibrationAction action) =>
        action is WpdV3RecalibrationAction.Use or WpdV3RecalibrationAction.UseUnchecked or
            WpdV3RecalibrationAction.Retake or WpdV3RecalibrationAction.Quit;

    // The press is made against the answer that was on the screen when the person pressed. After the wait for the one line to the Agent,
    // it is sent only if the screen still shows that flow (and, for a decision, that outcome) and the Agent still offers the choice. A press
    // whose answer does not come is not sent again: a later read says what happened. The press is the action of the choice with the serials
    // of the answer that was read last, and after the Agent's answer (taken or refused) the calibration is read once.
    private async Task PressAsync(WpdV3RecalibrationAction action)
    {
        if (!CanSend(action) || Flow is not { } shown)
        {
            return;
        }

        _pressing = true;
        Notify();
        try
        {
            await _agentIo.WaitAsync(_lifetime.Token).ConfigureAwait(true);
            try
            {
                if (!Allows(action) || Flow is not { } current ||
                    current.FlowSerial != shown.FlowSerial || current.Outcome?.OutcomeId != shown.Outcome?.OutcomeId ||
                    UsableClient() is not { } client)
                {
                    return;
                }

                _sentAgainst = current;
                _readOwed = true;
                var reply = await client.RecalibrationAsync(WpdRecalibrationPresses.Of(action, current), _lifetime.Token)
                    .ConfigureAwait(true);
                await ReadAsync(_lifetime.Token).ConfigureAwait(true);
                if (reply.Refusal is { } refusal)
                {
                    await ReportAsync(WpdCalibrationPressProblem.Refused, refusal).ConfigureAwait(true);
                }
            }
            catch (Exception exception) when (exception is HardwareProtocolViolationException or HardwareCameraAgentServerIdentityException)
            {
                await ReportAsync(WpdCalibrationPressProblem.AgreementBroken, null).ConfigureAwait(true);
            }
            finally
            {
                _agentIo.Release();
            }
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            // A later read settles a press that was not answered. This is never sent again.
            if (!_closed)
            {
                await ReportAsync(WpdCalibrationPressProblem.Unconfirmed, null).ConfigureAwait(true);
            }
        }
        finally
        {
            _pressing = false;
            Notify();
        }
    }

    private Task ReportAsync(WpdCalibrationPressProblem problem, WpdV3Refusal? refusal) =>
        ProblemReported?.Invoke(problem, refusal) ?? Task.CompletedTask;

    // ---- choices -------------------------------------------------------------------------------------------

    // The list is made again only when what the Agent offers changed, so the first focus on the safe choice is not
    // taken back by every answer that is read.
    private void RebuildChoices()
    {
        if (Flow is not { } flow)
        {
            _choicesOf = null;
            _choices = [];
            return;
        }

        int? outcomeId = flow.Outcome?.OutcomeId;
        if (_choicesOf is { } kept && kept.FlowSerial == flow.FlowSerial && kept.OutcomeId == outcomeId &&
            SameChoices(kept.Choices, flow.Choices))
        {
            return;
        }

        _choicesOf = (flow.FlowSerial, outcomeId, flow.Choices);
        _choices = [.. flow.Choices.Select(choice => new WpdCalibrationChoiceViewModel(choice, _press))];
    }

    private static bool SameChoices(IReadOnlyList<WpdV3CalibrationChoice> left, IReadOnlyList<WpdV3CalibrationChoice> right)
    {
        if (left.Count != right.Count)
        {
            return false;
        }

        for (var index = 0; index < left.Count; index++)
        {
            if (left[index] != right[index])
            {
                return false;
            }
        }

        return true;
    }

    // ---- the pictures of the outcome -----------------------------------------------------------------------

    private void LoadImagesOfTheOutcome()
    {
        var outcome = Flow?.Outcome;
        if (outcome is null || outcome.Images.Count == 0)
        {
            ClearImages();
            return;
        }

        var key = (outcome.RunId, outcome.OutcomeId,
            string.Join(',', outcome.Images.Select(image => $"{image.Part}:{image.Sha256}:{image.Bytes}")));
        if (_imagesOf == key)
        {
            return;
        }

        ClearImages();
        _imagesOf = key;
        _imageLoad = CancellationTokenSource.CreateLinkedTokenSource(_lifetime.Token);
        _ = LoadImagesAsync(outcome, _imageLoad.Token);
    }

    private void ClearImages()
    {
        _imageLoad?.Cancel();
        _imageLoad = null;
        _imagesOf = null;
        _sample = null;
        _seamCrops = null;
    }

    // The file is read and checked off the UI thread and decoded there too, at a bounded size and frozen; only the
    // finished picture is taken in on the UI thread. A picture that does not check out is not shown, and the rows of
    // the Agent say what there is to say.
    private async Task LoadImagesAsync(WpdV3CalibrationOutcome outcome, CancellationToken token)
    {
        try
        {
            foreach (var image in outcome.Images)
            {
                var picture = await Task.Run(async () =>
                {
                    var bytes = await _images.ReadVerifiedAsync(outcome.RunId, image, token).ConfigureAwait(false);
                    return bytes is null ? null : TryDecode(bytes);
                }, token).ConfigureAwait(true);
                if (token.IsCancellationRequested || picture is null)
                {
                    continue;
                }

                if (image.Part == WpdV3OutcomePart.Sample)
                {
                    _sample = picture;
                }
                else
                {
                    _seamCrops = picture;
                }

                Notify();
            }
        }
        catch (OperationCanceledException)
        {
        }
    }

    private WpdCalibrationPicture? TryDecode(byte[] bytes)
    {
        try
        {
            return _decode(bytes);
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            return null;
        }
    }

    // The width of the file is read from its header first; only a file wider than the limit is decoded smaller, so a
    // small picture is never enlarged and a large one is never expanded at full size.
    private static WpdCalibrationPicture DecodeBounded(byte[] bytes)
    {
        int width;
        using (var probe = new MemoryStream(bytes, writable: false))
        {
            width = BitmapDecoder.Create(probe, BitmapCreateOptions.DelayCreation, BitmapCacheOption.None).Frames[0].PixelWidth;
        }

        using var stream = new MemoryStream(bytes, writable: false);
        var image = new BitmapImage();
        image.BeginInit();
        image.CacheOption = BitmapCacheOption.OnLoad;
        image.StreamSource = stream;
        if (width > MaximumDecodedWidth)
        {
            image.DecodePixelWidth = MaximumDecodedWidth;
        }

        image.EndInit();
        image.Freeze();
        return new WpdCalibrationPicture(image, width);
    }

    // ---- notification ---------------------------------------------------------------------------------------

    private void Notify()
    {
        OnPropertyChanged(string.Empty);
        NotifyCommands();
    }

    private void NotifyCommands() => _press.NotifyCanExecuteChanged();
}
