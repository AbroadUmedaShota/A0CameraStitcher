using System.IO;
using System.Windows.Input;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

// The output of the saved originals of a result that has no composite (#458, optional). The Agent decides whether the originals of the
// result on the screen may be taken out and makes the name of the button and the sentence under it; the screen shows both as they came,
// uses the answer only for the result it names, and copies the saved originals into the folder of the naming rule card when a person
// presses the button. The screen sends the Agent nothing for it but the read, and the originals are used for this output and nothing else.
public sealed partial class WpdCaptureStageViewModel
{
    // The only two sentences the screen makes for this output. The folder and the name are said with the sentences the output already has;
    // neither of these says anything about a picture or a shot.
    internal const string OriginalsNotWrittenText = "元の画像を書き出せませんでした。";
    internal const string OriginalsDoneText = "元の画像は出力済みです";

    /// <summary>The most times the answer is read for one result while it does not name that result's originals.</summary>
    internal const int MaxResultOriginalsReads = 3;

    private WpdV3ResultOriginals? _originalsAnswer;
    private bool? _supportsResultOriginals;
    private string? _originalsReadsOf;
    private int _originalsReads;
    private bool _originalsOutputDone;
    private string _originalsStage = string.Empty;
    private AsyncRelayCommand? _outputOriginals;

    /// <summary>Copies the saved originals of the result on the screen into the output folder of the naming rule card.</summary>
    public ICommand ResultOriginalsCommand =>
        _outputOriginals ??= new AsyncRelayCommand(OutputOriginalsAsync, () => CanOutputOriginals);

    // The answer, only while it names the result on the screen: the same run, and each original the same camera, length and SHA-256 as the
    // result's own image. Anything else is no answer for this result.
    private WpdV3ResultOriginals? OriginalsOfShown =>
        ResultOnScreen && _result is { Kind: WpdV3ResultKind.OriginalsOnly } shown && _originalsAnswer is { } answer &&
        ResultOriginalsMatch(answer, shown) ? answer : null;

    /// <summary>The Agent offers the originals of this result for output: the button and its sentence are shown.</summary>
    public bool IsResultOriginalsVisible => OriginalsOfShown is not null;

    /// <summary>The name of the button, as the Agent made it.</summary>
    public string ResultOriginalsLabel => OriginalsOfShown?.Label ?? string.Empty;

    /// <summary>The sentence under the button, as the Agent made it.</summary>
    public string ResultOriginalsNote => OriginalsOfShown?.Note ?? string.Empty;

    /// <summary>Why the button cannot be pressed once the originals were output; empty otherwise.</summary>
    public string ResultOriginalsDoneReason => OriginalsOfShown is not null && _originalsOutputDone ? OriginalsDoneText : string.Empty;

    public bool HasResultOriginalsDoneReason => ResultOriginalsDoneReason.Length > 0;

    // The same conditions as the output button of a composite (no capture, no remake, no press under way), plus: not after it was output.
    private bool CanOutputOriginals =>
        !_closed && !_closing && !_busy && !_stepPump && !_originalsOutputDone && !IsAdjustRemaking && !ShownVersionBehind &&
        !CaptureUnderWay && OriginalsOfShown is not null;

    /// <summary>The step of the last output of originals that stopped, or empty. It names a step only: no path, no run and no digest.</summary>
    internal string ResultOriginalsDiagnosticLine => _originalsStage.Length == 0 ? string.Empty : "\napp: result originals output " + _originalsStage;

    private static bool ResultOriginalsMatch(WpdV3ResultOriginals answer, WpdV3CaptureResult result)
    {
        if (answer is not { Offered: true, RunId: { } runId } || runId != result.RunId || answer.Label.Length == 0 ||
            result.Kind != WpdV3ResultKind.OriginalsOnly || answer.Originals.Count == 0 || answer.Originals.Count != result.Images.Count)
            return false;
        for (var index = 0; index < result.Images.Count; index++)
        {
            var own = result.Images[index];
            var named = answer.Originals[index];
            if (own.Role != WpdV3ImageRole.Original || named.Role != WpdV3ImageRole.Original || own.CameraAlias is null ||
                own.CameraAlias != named.CameraAlias || own.Bytes != named.Bytes ||
                !string.Equals(own.Sha256, named.Sha256, StringComparison.OrdinalIgnoreCase))
                return false;
        }
        return true;
    }

    // The answer is read for the result that the Agent holds and that has only originals, while it does not yet name that result's originals,
    // at most MaxResultOriginalsReads times for the result. An Agent without it is asked once and not again on this connection.
    private bool WantsResultOriginalsRead(WpdV3StateResult state) =>
        _supportsResultOriginals != false && !_closing && !_trustLost && _client is IWpdResultOriginalsClient &&
        !_calibrationPage.IsFlowOpen &&
        state.Capture.Result is { Kind: WpdV3ResultKind.OriginalsOnly } held && held.RunId != _dismissedRunId &&
        (_originalsAnswer is null || !ResultOriginalsMatch(_originalsAnswer, held)) &&
        (_originalsReadsOf != held.RunId || _originalsReads < MaxResultOriginalsReads);

    private async Task ReadResultOriginalsAsync(IWpdCameraAgentClientV3 client, WpdV3CaptureResult held, CancellationToken token)
    {
        if (_supportsResultOriginals == false || client is not IWpdResultOriginalsClient originals)
            return;

        if (_originalsReadsOf != held.RunId)
        {
            _originalsReadsOf = held.RunId;
            _originalsReads = 0;
            _originalsAnswer = null;
        }
        _originalsReads++;
        var reply = await originals.ReadResultOriginalsAsync(token).ConfigureAwait(true);
        if (reply.Value is not { } answer)
        {
            if (_supportsResultOriginals != true && reply.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation)
                _supportsResultOriginals = false;
            _originalsAnswer = null;
            return;
        }

        _supportsResultOriginals = true;
        _originalsAnswer = answer;
    }

    // The answer belongs to the result: it goes when the result is put away.
    private void ClearResultOriginals()
    {
        _originalsAnswer = null;
        _originalsReadsOf = null;
        _originalsReads = 0;
        _originalsOutputDone = false;
        _originalsStage = string.Empty;
    }

    private void NotifyResultOriginalsControls() => _outputOriginals?.NotifyCanExecuteChanged();

    // The file name of one original: the name the rule gives, with _ and the last letter of the camera's name before the extension.
    internal static string OriginalFileName(WpdExportName name, string cameraAlias) =>
        name.FileName[..^WpdExportNaming.Extension.Length] + "_" + cameraAlias[^1] + WpdExportNaming.Extension;

    // One press writes the saved originals of the result into the folder of the naming rule card, each under its own name. The screen
    // stays at work (busy) until it ends, and the work is done off the screen's thread.
    private async Task OutputOriginalsAsync()
    {
        if (!CanOutputOriginals || _result is not { } shown)
            return;
        _busy = true;
        _originalsStage = string.Empty;
        NotifyControls();
        try
        {
            _notice = await ExportOriginalsAsync(shown).ConfigureAwait(true);
        }
        catch (OperationCanceledException) when (_closed)
        {
            // The window is closing: nothing more is written.
        }
        finally
        {
            _busy = false;
            NotifyControls();
        }
    }

    private async Task<string> ExportOriginalsAsync(WpdV3CaptureResult shown)
    {
        var naming = ExportNaming;
        var reason = OriginalsNotWrittenText;
        if (naming.Folder is not { } folder)
        {
            _originalsStage = "folder";
            return reason + WpdExportNamingViewModel.FolderNotChosenText;
        }

        // Every name is checked before anything is written: one problem stops the whole output.
        var name = WpdExportNaming.NameOf(naming.Rule, naming.Now());
        var outputs = new List<WpdOriginalOutput>();
        foreach (var image in shown.Images)
        {
            if (image.Role != WpdV3ImageRole.Original || image.CameraAlias is not { Length: > 0 } alias)
            {
                _originalsStage = "images";
                return reason + SaveUnavailable;
            }
            var fileName = OriginalFileName(name, alias);
            if (WpdExportNamingViewModel.ProblemOf(new WpdExportName(fileName, WpdExportNaming.ProblemOfFileName(fileName)), folder) is { } problem)
            {
                _originalsStage = "names";
                return reason + problem;
            }
            outputs.Add(new WpdOriginalOutput(new WpdPairReviewImage
            {
                Role = "original",
                CameraAlias = alias,
                Sha256 = image.Sha256,
                Bytes = image.Bytes,
            }, fileName));
        }

        var runId = shown.RunId;
        var token = _lifetime.Token;
        WpdOriginalsOutcome outcome;
        try
        {
            outcome = await Task.Run(() => _reviews.ExportOriginalsToFolderAsync(runId, outputs, folder, token), token).ConfigureAwait(true);
        }
        catch (Exception exception) when (exception is not (OperationCanceledException or OutOfMemoryException))
        {
            // Nothing is said of the exception: its text may carry a path.
            _originalsStage = "write";
            return reason + SaveUnavailable;
        }

        var written = outcome.WrittenPaths.Select(path => Path.GetFileName(path)!).ToArray();
        if (written.Length > 0)
        {
            foreach (var path in outcome.WrittenPaths)
                FileSaved?.Invoke(path);
            // One press moves the next number once, whether one or two files were written.
            naming.AfterExport();
        }

        var complete = outcome.Failure is null && written.Length == outputs.Count;
        _originalsStage = complete ? string.Empty : outcome.FailedStage switch
        {
            WpdOriginalsStage.Names => "names",
            WpdOriginalsStage.Verify => "verify",
            _ => "write",
        };
        if (complete)
        {
            // The mark goes with the result that was written, not with one the screen may have taken since.
            if (_result?.RunId == shown.RunId)
                _originalsOutputDone = true;
            return OutputDoneNotice(string.Join("、", written));
        }

        // A kind the screen has no sentence for gets the general one (FailureText), never an exception.
        var failed = reason + WpdExportNamingViewModel.FailureText(outcome.Failure ?? WpdExportFailure.Other, naming.Rule.Core);
        return written.Length > 0 ? OutputDoneNotice(string.Join("、", written)) + "\n" + failed : failed;
    }
}
