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
    /// <summary>The Agent answered with a refusal. The refusal carries the Agent's own sentence.</summary>
    Refused,

    /// <summary>No answer came, or the answer could not be read; the next state settles what happened. Nothing is sent again.</summary>
    Unconfirmed,

    /// <summary>The Agent broke the agreement. The screen stops trusting it.</summary>
    AgreementBroken,
}

/// <summary>A picture of an outcome as the screen shows it: the image, and the width in pixels of the file it was made from.</summary>
internal sealed record WpdCalibrationPicture(ImageSource Image, int FilePixelWidth);

/// <summary>One button of the calibration as the Agent offers it. Its words, its reason and its safe mark are the Agent's.</summary>
public sealed class WpdCalibrationChoiceViewModel
{
    internal WpdCalibrationChoiceViewModel(WpdV4CalibrationChoice choice, ICommand command, object? parameter)
    {
        Action = choice.Action;
        Label = choice.Label;
        Enabled = choice.Enabled;
        Reason = choice.Reason;
        IsSafe = choice.Safe;
        Command = command;
        CommandParameter = parameter;
    }

    public WpdV4CalibrationAction Action { get; }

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

    public object? CommandParameter { get; }
}

/// <summary>
/// The one-button calibration on the screen. It copies the rows, the choices and the outcome that the Agent put in its
/// state and decides nothing: it does not read a verdict, a mark or a number, it has no sentence of its own, and it
/// gives the Agent's words as they came. A press is sent only when a person presses a button, once, and never again.
/// </summary>
/// <remarks>
/// The five commands are the only senders of the five presses of the calibration. A press is sent only when the
/// stage of the Agent whose hello was accepted is 4, the screen allows it, and the Agent offers and enables that
/// choice in the state that is on the screen (<see cref="WpdStage4CalibrationControls"/>). The pictures of an outcome are
/// opened only after the file's digest and length match what the Agent named, and are decoded off the UI thread at a
/// bounded size.
/// </remarks>
public sealed class WpdCalibrationViewModel : ObservableObject
{
    /// <summary>The widest a picture is decoded for the screen. A wider file is decoded at this width, never at full size.</summary>
    internal const int MaximumDecodedWidth = 1920;

    private readonly Func<IWpdCameraAgentClientV4?> _client;
    private readonly SemaphoreSlim _agentIo;
    private readonly Func<bool> _screenAllowsAction;
    private readonly WpdCalibrationImageFiles _images;
    private readonly Func<byte[], WpdCalibrationPicture?> _decode;
    private readonly CancellationTokenSource _lifetime = new();
    private readonly AsyncRelayCommand _open;
    private readonly AsyncRelayCommand<WpdV4Shot> _shoot;
    private readonly AsyncRelayCommand _abort;
    private readonly AsyncRelayCommand<WpdV4Decision> _decide;
    private readonly AsyncRelayCommand _leave;
    private int? _stage;
    private WpdV4StateResult? _state;
    private WpdV4StateResult? _sentAgainst;
    private bool _pressing;
    private bool _closed;
    private IReadOnlyList<WpdCalibrationChoiceViewModel> _choices = [];
    private (int FlowSerial, int? OutcomeId, IReadOnlyList<WpdV4CalibrationChoice> Choices)? _choicesOf;
    private (string RunId, int OutcomeId, string Digests)? _imagesOf;
    private CancellationTokenSource? _imageLoad;
    private WpdCalibrationPicture? _sample;
    private WpdCalibrationPicture? _seamCrops;

    // `agentIo` is the capture stage's own lock: one press or read at a time on the one client.
    internal WpdCalibrationViewModel(Func<IWpdCameraAgentClientV4?> client, SemaphoreSlim agentIo, Func<bool> screenAllowsAction,
        WpdCalibrationImageFiles images, Func<byte[], WpdCalibrationPicture?>? decoder = null)
    {
        _client = client;
        _agentIo = agentIo;
        _screenAllowsAction = screenAllowsAction;
        _images = images;
        _decode = decoder ?? DecodeBounded;
        _open = new AsyncRelayCommand(OpenAsync, () => CanSend(WpdV4CalibrationAction.Open));
        _shoot = new AsyncRelayCommand<WpdV4Shot>(ShootAsync, shot => CanSend(ActionOf(shot)));
        _abort = new AsyncRelayCommand(AbortAsync, () => CanSend(WpdV4CalibrationAction.Abort));
        _decide = new AsyncRelayCommand<WpdV4Decision>(DecideAsync, decision => CanSend(ActionOf(decision)));
        _leave = new AsyncRelayCommand(LeaveAsync, () => CanSend(WpdV4CalibrationAction.Leave));
    }

    /// <summary>Told when a press did not simply go through. The stage that owns the screen words it and stops trusting the Agent.</summary>
    internal Func<WpdCalibrationPressProblem, WpdV4Refusal?, Task>? ProblemReported { get; set; }

    // The calibration as the Agent said it, for the stage of an Agent that speaks this agreement only.
    private WpdV4Calibration? Flow => _stage == WpdCameraAgentProtocolV4.Stage ? _state?.Calibration : null;

    /// <summary>True when the Agent is of stage 4 and offers the entrance (an <c>open</c> choice is there).</summary>
    public bool IsOffered => Flow?.Choices.Any(choice => choice.Action == WpdV4CalibrationAction.Open) == true;

    /// <summary>True when the flow is not idle: the action zone shows the calibration in place of the capture buttons.</summary>
    public bool IsActive => Flow is { Phase: not WpdV4CalibrationPhase.Idle };

    /// <summary>The Agent's own flag for the phases in which it works (shooting, computing, committing, composing).</summary>
    public bool Busy => Flow?.Busy == true;

    public IReadOnlyList<WpdV4Row> EntryRows => Flow?.EntryRows ?? [];

    public IReadOnlyList<WpdV4Row> Rows => Flow?.Rows ?? [];

    /// <summary>The rows of a recommendation to calibrate. Only the idle flow can carry one.</summary>
    public IReadOnlyList<WpdV4Row> SuggestRows => Flow?.Suggest?.Rows ?? [];

    /// <summary>The mark for the title bar: the Agent's words, set only when it gave some.</summary>
    public string? Chip => WpdStage4CalibrationControls.ChipText(_stage == WpdCameraAgentProtocolV4.Stage ? _state : null);

    public IReadOnlyList<WpdV4Row> InForceRows => Flow?.InForce.Rows ?? [];

    public IReadOnlyList<WpdCalibrationChoiceViewModel> Choices => _choices;

    /// <summary>The entrance of the flow (the <c>open</c> choice), for the page and the recommendation that show only it.</summary>
    public WpdCalibrationChoiceViewModel? OpenChoice =>
        _choices.FirstOrDefault(choice => choice.Action == WpdV4CalibrationAction.Open);

    /// <summary>True when the Agent carries a recommendation to calibrate.</summary>
    public bool HasSuggest => SuggestRows.Count > 0;

    public ICommand OpenCommand => _open;

    public ICommand ShootCommand => _shoot;

    public ICommand AbortCommand => _abort;

    public ICommand DecideCommand => _decide;

    public ICommand LeaveCommand => _leave;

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

    /// <summary>After each state the capture stage reads. A new state also ends the wait that follows a press.</summary>
    internal void Update(int? agentStage, WpdV4StateResult? state)
    {
        if (_closed)
        {
            return;
        }

        _stage = agentStage;
        _state = state;
        if (state is null || !ReferenceEquals(state, _sentAgainst))
        {
            _sentAgainst = null;
        }

        RebuildChoices();
        LoadImagesOfTheOutcome();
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

    // The one gate of every press: the stage, the screen and the Agent's own choice (WpdStage4CalibrationControls), an
    // Agent that is still trusted, no press of this screen under way, and no press waiting for a newer state.
    private bool CanSend(WpdV4CalibrationAction action) => !_pressing && Allows(action);

    private bool Allows(WpdV4CalibrationAction action) =>
        !_closed && _sentAgainst is null &&
        _client() is { IsDistrusted: false, IsVersionMismatch: false } &&
        WpdStage4CalibrationControls.CanPress(_stage, _state, action, _screenAllowsAction());

    private static WpdV4CalibrationAction ActionOf(WpdV4Shot shot) =>
        shot == WpdV4Shot.Mat ? WpdV4CalibrationAction.ShootMat : WpdV4CalibrationAction.ShootDrawing;

    private static WpdV4CalibrationAction ActionOf(WpdV4Decision decision) => decision switch
    {
        WpdV4Decision.Use => WpdV4CalibrationAction.Use,
        WpdV4Decision.UseUnchecked => WpdV4CalibrationAction.UseUnchecked,
        WpdV4Decision.Retake => WpdV4CalibrationAction.Retake,
        _ => WpdV4CalibrationAction.Quit,
    };

    // ---- the five presses: each is sent in its own command, once ------------------------------------------

    private Task OpenAsync() =>
        PressAsync(WpdV4CalibrationAction.Open, static (client, _, token) => client.RecalibrationOpenAsync(token));

    private Task ShootAsync(WpdV4Shot shot) =>
        PressAsync(ActionOf(shot), (client, shown, token) => client.RecalibrationShootAsync(shot, shown.FlowSerial, token));

    private Task AbortAsync() =>
        PressAsync(WpdV4CalibrationAction.Abort, static (client, shown, token) => client.RecalibrationAbortAsync(shown.FlowSerial, token));

    private Task DecideAsync(WpdV4Decision decision) => Flow?.Outcome is null
        ? Task.CompletedTask
        : PressAsync(ActionOf(decision), (client, shown, token) =>
            client.RecalibrationDecideAsync(decision, shown.FlowSerial, shown.Outcome!.OutcomeId, token));

    private Task LeaveAsync() =>
        PressAsync(WpdV4CalibrationAction.Leave, static (client, shown, token) => client.RecalibrationLeaveAsync(shown.FlowSerial, token));

    // The press is made against the flow that was on the screen when the person pressed. After the wait for the one
    // line to the Agent, it is sent only if the screen still shows that flow (and, for a decision, that outcome) and
    // the Agent still offers the choice. A press whose answer does not come is not sent again: the next state says
    // what happened.
    private async Task PressAsync(
        WpdV4CalibrationAction action,
        Func<IWpdCameraAgentClientV4, WpdV4Calibration, CancellationToken, Task<WpdV4Reply<WpdV4PressResult>>> send)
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
                    _client() is not { } client)
                {
                    return;
                }

                _sentAgainst = _state;
                var reply = await send(client, current, _lifetime.Token).ConfigureAwait(true);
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
            // A later state read settles a press that was not answered. This is never sent again.
            await ReportAsync(WpdCalibrationPressProblem.Unconfirmed, null).ConfigureAwait(true);
        }
        finally
        {
            _pressing = false;
            Notify();
        }
    }

    private Task ReportAsync(WpdCalibrationPressProblem problem, WpdV4Refusal? refusal) =>
        ProblemReported?.Invoke(problem, refusal) ?? Task.CompletedTask;

    // ---- choices -------------------------------------------------------------------------------------------

    // The list is made again only when what the Agent offers changed, so the first focus on the safe choice is not
    // taken back by every state that is read.
    private void RebuildChoices()
    {
        if (Flow is not { } flow)
        {
            _choicesOf = null;
            _choices = [];
            return;
        }

        var key = (flow.FlowSerial, flow.Outcome?.OutcomeId, flow.Choices);
        if (_choicesOf is { } kept && kept.FlowSerial == key.FlowSerial && kept.OutcomeId == key.Item2 &&
            kept.Choices.SequenceEqual(flow.Choices))
        {
            return;
        }

        _choicesOf = key;
        _choices = [.. flow.Choices.Select(choice => choice.Action switch
        {
            WpdV4CalibrationAction.Open => new WpdCalibrationChoiceViewModel(choice, _open, null),
            WpdV4CalibrationAction.ShootMat => new WpdCalibrationChoiceViewModel(choice, _shoot, WpdV4Shot.Mat),
            WpdV4CalibrationAction.ShootDrawing => new WpdCalibrationChoiceViewModel(choice, _shoot, WpdV4Shot.Drawing),
            WpdV4CalibrationAction.Abort => new WpdCalibrationChoiceViewModel(choice, _abort, null),
            WpdV4CalibrationAction.Use => new WpdCalibrationChoiceViewModel(choice, _decide, WpdV4Decision.Use),
            WpdV4CalibrationAction.UseUnchecked => new WpdCalibrationChoiceViewModel(choice, _decide, WpdV4Decision.UseUnchecked),
            WpdV4CalibrationAction.Retake => new WpdCalibrationChoiceViewModel(choice, _decide, WpdV4Decision.Retake),
            WpdV4CalibrationAction.Quit => new WpdCalibrationChoiceViewModel(choice, _decide, WpdV4Decision.Quit),
            _ => new WpdCalibrationChoiceViewModel(choice, _leave, null),
        })];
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
    private async Task LoadImagesAsync(WpdV4CalibrationOutcome outcome, CancellationToken token)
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

                if (image.Part == WpdV4OutcomePart.Sample)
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

    private void NotifyCommands()
    {
        _open.NotifyCanExecuteChanged();
        _shoot.NotifyCanExecuteChanged();
        _abort.NotifyCanExecuteChanged();
        _decide.NotifyCanExecuteChanged();
        _leave.NotifyCanExecuteChanged();
    }
}
