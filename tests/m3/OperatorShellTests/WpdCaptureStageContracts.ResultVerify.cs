using System.IO;
using System.Security.Cryptography;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The check of the result's composite (#453). A composite that cannot be checked (its record is locked, for one) is checked again at the
// next state reads, three times in all for one version, and the reason stays on the screen for as long as it is not checked. The composite
// is opened off the screen's thread and never smaller than the file. The folded part of the hand adjustment stays folded once a person folded
// it, and the notice and the place of the picture follow the screen. Reading files sends nothing to the Agent, and nothing here is a press.
internal static partial class WpdCaptureStageContracts
{
    // The group alone (--wpd-result-verify): it opens no window, so it can run while an operator app is open.
    public static Task RunResultVerifyAsync() => ResultVerifyAllAsync();

    // The whole group, called from RunWindowAsync with one line. No test of it opens a window.
    private static async Task ResultVerifyAllAsync()
    {
        await ResultVerifyRetriesAfterALockedRecordAsync();
        await ResultVerifyKeepsAnotherPressNoticeAsync();
        await ResultVerifyStopsAfterThreeAsync();
        await ResultVerifyNewVersionIsTriedThreeTimesAsync();
        await ResultVerifyDecodesOffThreadAtNativeSizeAsync();
        await ResultVerifyStageOpensARealCompositeAsync();
        await ResultVerifyAdjustFoldStaysFoldedAsync();
        await ResultVerifyNoticeAndPlaceholderAsync();
    }

    // The review store's lock, held the way a writer holds it. While it is held the record cannot be read or made, so the check fails.
    private static FileStream ResultVerifyHoldLock(DirectoryInfo root)
    {
        var folder = Path.Combine(root.FullName, "A0CameraStitcher", "operator-wpd-review");
        Directory.CreateDirectory(folder);
        return new FileStream(Path.Combine(folder, ".review.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
    }

    // A check that fails at the first state is made again at the next one, and the composite is offered once it is checked. Until then the
    // output is not offered and the screen says why. No press goes to the camera.
    private static async Task ResultVerifyRetriesAfterALockedRecordAsync()
    {
        var client = new AdjustFake();
        var decoded = new List<byte[]>();
        var (stage, root, _, first) = AdjustStage(client, bytes =>
        {
            decoded.Add(bytes);
            return PictureOf(bytes);
        });
        FileStream? held = null;
        try
        {
            held = ResultVerifyHoldLock(root);
            await stage.ApplyStateAsync(first);

            Check.True(stage.IsResultPanelVisible && stage.ShowOutput, "The result is on the screen and offers the output.");
            Check.False(stage.OutputCommand.CanExecute(null), "A composite that is not checked cannot be output.");
            Check.Equal(WpdCaptureStageViewModel.ReviewUnavailable, stage.Notice);
            Check.True(stage.ShowNoticeInResult && !stage.ShowNoticeBelow, "The reason is shown with the result.");
            Check.Equal(0, decoded.Count);

            held.Dispose();
            held = null;
            await OnePollAsync(client, stage, first);

            Check.True(stage.OutputCommand.CanExecute(null), "The next state read checked the composite, and the output is offered.");
            Check.Equal(string.Empty, stage.Notice);
            Check.False(stage.ShowNoticeInResult || stage.ShowNoticeBelow, "Nothing is said once the composite is checked.");
            Check.Equal(1, decoded.Count);
            Check.Equal(0, client.Calls.Count);
            Check.Equal(0, client.AdjustPresses.Count);
        }
        finally
        {
            held?.Dispose();
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-verify a composite that could not be checked is checked again at the next state read");
    }

    // A press that the Agent refused while the composite was not checked leaves its own sentence. The check that passes at the next state
    // read takes away only the sentence about the check: the refusal stays on the screen until the next press.
    private static async Task ResultVerifyKeepsAnotherPressNoticeAsync()
    {
        var client = new AdjustFake();
        var (stage, root, _, first) = AdjustStage(client);
        client.Answer = AdjustAnswerFor(first.Capture.Result!);
        FileStream? held = null;
        try
        {
            held = ResultVerifyHoldLock(root);
            await stage.ApplyStateAsync(first);
            await OnePollAsync(client, stage, first);
            Check.Equal(WpdCaptureStageViewModel.ReviewUnavailable, stage.Notice);
            Check.False(stage.OutputCommand.CanExecute(null), "The composite is not checked while its record is locked.");

            client.OnAdjustPress = _ => OnePressNotAllowed("seenSerialChanged", "refusal-text");
            Check.True(stage.AdjustResetCommand.CanExecute(null), "The Agent allows the reset, so there is a press to make.");
            await ((AsyncRelayCommand)stage.AdjustResetCommand).ExecuteAsync(null);
            Check.Equal(1, client.AdjustPresses.Count);
            Check.Equal("refusal-text", stage.Notice);

            held.Dispose();
            held = null;
            await OnePollAsync(client, stage, first);

            Check.True(stage.OutputCommand.CanExecute(null), "The next state read checked the composite, and the output is offered.");
            Check.Equal("refusal-text", stage.Notice);
            Check.True(stage.ShowNoticeInResult, "The refusal is still shown with the result.");

            // The next press clears it, as a press clears any notice, and nothing about the check comes back.
            client.OnAdjustPress = null;
            await ((AsyncRelayCommand)stage.AdjustResetCommand).ExecuteAsync(null);
            Check.Equal(2, client.AdjustPresses.Count);
            Check.Equal(string.Empty, stage.Notice);
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            held?.Dispose();
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-verify a check that passes keeps the sentence another press left");
    }

    // Three checks in all for one version. After the third the composite is left unchecked: it is not tried at every read for good, and the
    // reason stays, also after a press has cleared the notice that presses clear.
    private static async Task ResultVerifyStopsAfterThreeAsync()
    {
        var client = new AdjustFake();
        var decoded = new List<byte[]>();
        var (stage, root, clock, first) = AdjustStage(client, bytes =>
        {
            decoded.Add(bytes);
            return PictureOf(bytes);
        });
        client.Answer = AdjustAnswerFor(first.Capture.Result!);
        FileStream? held = null;
        try
        {
            held = ResultVerifyHoldLock(root);
            await stage.ApplyStateAsync(first);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.Equal(WpdCaptureStageViewModel.ReviewUnavailable, stage.Notice);
            Check.False(stage.OutputCommand.CanExecute(null), "Three failed checks leave the composite unchecked.");

            // The record can be read now, but the version was tried three times: it is not checked again.
            held.Dispose();
            held = null;
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.Equal(0, decoded.Count);
            Check.False(stage.OutputCommand.CanExecute(null), "A version that was tried three times is not tried again.");
            Check.Equal(WpdCaptureStageViewModel.ReviewUnavailable, stage.Notice);
            var folder = Path.Combine(root.FullName, "A0CameraStitcher", "operator-wpd-review");
            Check.Equal(0, Directory.GetFiles(folder, "*.json").Length);

            // A press clears the notice that presses clear. The reason is not that notice: it holds while the composite is unchecked.
            Check.True(stage.AdjustResetCommand.CanExecute(null), "The Agent allows the reset, so there is a press to make.");
            await ((AsyncRelayCommand)stage.AdjustResetCommand).ExecuteAsync(null);
            Check.Equal(1, client.AdjustPresses.Count);
            Check.Equal(WpdCaptureStageViewModel.ReviewUnavailable, stage.Notice);
            Check.True(stage.ShowNoticeInResult, "The reason is still shown with the result.");
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            held?.Dispose();
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-verify a composite is checked three times for a version, and the reason stays after a press");
    }

    // A new version that cannot be checked is tried at the next state reads too. Until the third failure the version on the screen is kept
    // whole and nothing that writes or puts away the result can be pressed; after it the version on the screen can be written again.
    private static async Task ResultVerifyNewVersionIsTriedThreeTimesAsync()
    {
        var client = new AdjustFake();
        var decoded = new List<byte[]>();
        var (stage, root, _, first) = AdjustStage(client, bytes =>
        {
            decoded.Add(bytes);
            return PictureOf(bytes);
        });
        FileStream? held = null;
        try
        {
            await stage.ApplyStateAsync(first);
            Check.Equal(1, decoded.Count);
            var picture = stage.ResultImage;
            Check.True(stage.OutputCommand.CanExecute(null), "The first version is checked.");

            byte[] two = [0xff, 0xd8, 7, 0xff, 0xd9];
            var second = AdjustRemade(root.FullName, first, 2, two);
            held = ResultVerifyHoldLock(root);

            for (var attempt = 1; attempt <= 2; attempt++)
            {
                await OnePollAsync(client, stage, second);
                Check.False(stage.OutputCommand.CanExecute(null), $"Attempt {attempt}: the output waits for the new version.");
                Check.False(stage.RetakeCommand.CanExecute(null), $"Attempt {attempt}: the retake waits for the new version.");
                Check.Equal(string.Empty, stage.Notice);
                Check.True(ReferenceEquals(picture, stage.ResultImage), $"Attempt {attempt}: the version on the screen stays whole.");
            }

            await OnePollAsync(client, stage, second);
            // The check of a new version that was refused says its own sentence (#456): the version on the screen can still be output.
            Check.Equal(WpdCaptureStageViewModel.ReviewNewVersionUnavailable, stage.Notice);
            Check.True(stage.OutputCommand.CanExecute(null), "After the third failure the version on the screen can be written.");
            Check.True(stage.RetakeCommand.CanExecute(null), "After the third failure the version on the screen can be put away.");
            Check.True(ReferenceEquals(picture, stage.ResultImage), "The version on the screen is the first one.");
            Check.Equal(1, decoded.Count);

            // The version that was refused is not tried again, whatever the lock does.
            held.Dispose();
            held = null;
            await OnePollAsync(client, stage, second);
            await OnePollAsync(client, stage, second);
            Check.Equal(1, decoded.Count);
            Check.True(ReferenceEquals(picture, stage.ResultImage), "A refused version is not tried again at every pass.");

            // The next version the Agent makes is checked on its own.
            byte[] three = [0xff, 0xd8, 8, 0xff, 0xd9];
            await OnePollAsync(client, stage, AdjustRemade(root.FullName, first, 3, three));
            Check.True(decoded.Count == 2 && decoded[^1].SequenceEqual(three), "The next version is checked and shown.");
            Check.Equal(string.Empty, stage.Notice);
            Check.False(ReferenceEquals(picture, stage.ResultImage), "The screen took the next version.");
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            held?.Dispose();
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-verify a new version that cannot be checked is tried three times and then left");
    }

    private static byte[] ResultVerifyJpeg(int width, int height)
    {
        var picture = BitmapSource.Create(width, height, 96, 96, PixelFormats.Gray8, null, new byte[width * height], width);
        var encoder = new JpegBitmapEncoder();
        encoder.Frames.Add(BitmapFrame.Create(picture));
        using var stream = new MemoryStream();
        encoder.Save(stream);
        return stream.ToArray();
    }

    // The text of one member of the view model, from its signature to the next member.
    private static string ResultVerifyMemberOf(string source, string signature)
    {
        var start = source.IndexOf(signature, StringComparison.Ordinal);
        Check.True(start >= 0, $"{signature} is in the source.");
        var end = source.Length;
        foreach (var next in new[] { "\n    private ", "\n    internal ", "\n    public " })
        {
            var at = source.IndexOf(next, start + signature.Length, StringComparison.Ordinal);
            if (at >= 0 && at < end)
                end = at;
        }

        return source[start..end];
    }

    // A composite is opened off the screen's thread, frozen so that the screen may use it at once, and at the size of the file. The checks of
    // the result's pictures all go through that one way.
    private static async Task ResultVerifyDecodesOffThreadAtNativeSizeAsync()
    {
        var jpeg = ResultVerifyJpeg(3000, 2000);
        var screenThread = Environment.CurrentManagedThreadId;
        var decodeThread = 0;

        var image = await WpdCaptureStageViewModel.DecodeOffThreadAsync(jpeg, bytes =>
        {
            decodeThread = Environment.CurrentManagedThreadId;
            return WpdCaptureStageViewModel.DecodeJpeg(bytes);
        });

        Check.True(decodeThread != 0 && decodeThread != screenThread, "The picture is opened on another thread than the screen's.");
        var bitmap = image as BitmapSource;
        Check.True(bitmap is not null, "The picture is a bitmap.");
        Check.True(bitmap!.IsFrozen, "The picture is frozen, so that the screen's thread may use it.");
        Check.Equal(3000, bitmap.PixelWidth);
        Check.Equal(2000, bitmap.PixelHeight);
        var shown = new System.Windows.Controls.Image { Source = image };
        Check.True(ReferenceEquals(shown.Source, image), "The screen's thread can show it.");

        var failed = await WpdCaptureStageViewModel.DecodeOffThreadAsync(jpeg, _ => throw new InvalidDataException("not a picture"));
        Check.True(failed is null, "A picture that cannot be opened is no picture.");

        var source = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdCaptureStageViewModel.cs"));
        foreach (var (signature, decoder) in new[]
        {
            ("private async Task VerifyResultAsync(", "await DecodeResultAsync("),
            ("private async Task TakeNewVersionAsync(", "await DecodeResultAsync("),
            ("private async Task VerifyOneCameraResultAsync(", "await DecodeOriginalAsync("),
        })
        {
            var body = ResultVerifyMemberOf(source, signature);
            Check.True(body.Contains(decoder, StringComparison.Ordinal), $"{signature} opens its picture with {decoder}.");
            Check.False(body.Contains("TryDecode(", StringComparison.Ordinal) || body.Contains("_decode(", StringComparison.Ordinal) ||
                body.Contains("_decodeOriginal(", StringComparison.Ordinal), $"{signature} does not open a picture on the screen's thread.");
        }

        var composite = ResultVerifyMemberOf(source, "private Task<ImageSource?> DecodeResultAsync(");
        Check.True(composite.Contains("DecodeJpeg", StringComparison.Ordinal) && !composite.Contains("Bounded", StringComparison.Ordinal),
            "The composite is opened at the size of the file, never smaller.");

        Console.WriteLine("  wpd-result-verify the composite is opened off the screen's thread, frozen, at the size of the file");
    }

    // The evidence of a capture whose composite is the given JPEG, where the checks look for it. The state declares that file's length
    // and digest.
    private static WpdV3StateResult ResultVerifyEvidenceWith(string root, WpdV3StateResult state, byte[] compositeJpeg)
    {
        var written = WriteEvidence(root, state, out _);
        var result = written.Capture.Result!;
        File.WriteAllBytes(
            Path.Combine(root, "A0CameraStitcher", "operator-wpd", "pairs", result.RunId, "review", "uncalibrated-review.jpg"), compositeJpeg);
        var images = result.Images.Select(image => image.Role == WpdV3ImageRole.Composite
            ? image with { Bytes = compositeJpeg.Length, Sha256 = Convert.ToHexString(SHA256.HashData(compositeJpeg)) }
            : image).ToArray();
        return written with { Capture = written.Capture with { Result = result with { Images = images } } };
    }

    // A stage that is given no decoder opens the composite as the product does: off the screen's thread, at the size of the file. The
    // composite is a real JPEG, checked like any other, and the output is offered once its picture is on the screen.
    private static async Task ResultVerifyStageOpensARealCompositeAsync()
    {
        var client = new FakeClient();
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-result-verify-real-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, options: new WpdLiveStageOptions { RunPollLoop = false });
        stage.SetScreenAllowsActions(true);
        stage.Confirm = _ => true;
        try
        {
            var first = ResultVerifyEvidenceWith(root.FullName, State("state-capture-composite-warning"), ResultVerifyJpeg(300, 200));
            await stage.ApplyStateAsync(first);

            Check.True(stage.IsResultPanelVisible && stage.ShowOutput, "The result is on the screen and offers the output.");
            var bitmap = stage.ResultImage as BitmapSource;
            Check.True(bitmap is not null, "The composite is opened without a decoder of the test.");
            Check.True(bitmap!.IsFrozen, "The picture is frozen, so that the screen's thread may use it.");
            Check.Equal(300, bitmap.PixelWidth);
            Check.Equal(200, bitmap.PixelHeight);
            Check.True(stage.OutputCommand.CanExecute(null), "The composite is checked, and the output is offered.");
            Check.Equal(string.Empty, stage.Notice);
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-verify a stage without a test decoder opens a real composite at the size of the file");
    }

    // The folded part of the hand adjustment is opened when the Agent's state changes to one that is not idle, and not at every read of the
    // same state: a part that a person folded stays folded. An idle answer lets the next change open it again.
    private static async Task ResultVerifyAdjustFoldStaysFoldedAsync()
    {
        var client = new AdjustFake();
        var (stage, root, clock, first) = AdjustStage(client);
        try
        {
            var shown = first.Capture.Result!;
            await stage.ApplyStateAsync(first);
            client.Answer = AdjustAnswerFor(shown);
            await OnePollAsync(client, stage, first);
            Check.True(stage.IsAdjustOffered && !stage.IsAdjustExpanded, "The part is folded while nothing is under way.");

            var failed = AdjustAnswerFor(shown, serial: 2, status: WpdV3ResultAdjustStatus.Failed, rows: new[] { "row-heading", "row-scope", "row-failed" });
            client.Answer = failed;
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.True(stage.IsAdjustExpanded, "A failure opens the part.");

            stage.IsAdjustExpanded = false;
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.False(stage.IsAdjustExpanded, "The same failure read again does not open what a person folded.");
            client.Answer = failed with { AdjustSerial = 3 };
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.False(stage.IsAdjustExpanded, "Another answer of the same state does not open it either.");

            client.Answer = AdjustAnswerFor(shown, serial: 4, status: WpdV3ResultAdjustStatus.Remaking, step: false, reset: false, remake: false);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.True(stage.IsAdjustExpanded, "A change to another state that is not idle opens it.");

            stage.IsAdjustExpanded = false;
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.False(stage.IsAdjustExpanded, "The remake read again does not open what a person folded.");

            client.Answer = AdjustAnswerFor(shown, serial: 5);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.False(stage.IsAdjustExpanded, "An idle answer opens nothing.");
            client.Answer = failed with { AdjustSerial = 6 };
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.True(stage.IsAdjustExpanded, "A failure after an idle answer is a change and opens the part again.");
            Check.Equal(0, client.Calls.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-verify a part that a person folded stays folded while the Agent's state stays the same");
    }

    // The notice has two places that exclude each other: with the result's buttons while a result is on the screen, and in its own place
    // while none is. The place of the joined picture says the Agent's progress row while a capture runs, and nothing at other times.
    private static async Task ResultVerifyNoticeAndPlaceholderAsync()
    {
        // With a result on the screen.
        var client = new AdjustFake();
        var (stage, root, _, first) = AdjustStage(client);
        FileStream? held = null;
        try
        {
            Check.False(stage.ShowNoticeInResult || stage.ShowNoticeBelow, "Nothing is said before anything happened.");
            held = ResultVerifyHoldLock(root);
            await stage.ApplyStateAsync(first);
            Check.True(stage.Notice.Length > 0, "The reason is the notice.");
            Check.True(stage.ShowNoticeInResult && !stage.ShowNoticeBelow, "With a result on the screen the notice is shown with it.");
        }
        finally
        {
            held?.Dispose();
            stage.Close();
            root.Delete(recursive: true);
        }

        // Without a result on the screen.
        var live = new FakeClient();
        live.AcceptHello();
        var liveRoot = Directory.CreateTempSubdirectory("a0-wpd-result-verify-notice-");
        var liveStage = new WpdCaptureStageViewModel(live, liveRoot.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        liveStage.SetScreenAllowsActions(true);
        try
        {
            Check.Equal(string.Empty, liveStage.LivePlaceholderText);
            Check.False(liveStage.HasLivePlaceholder, "No picture is missing while nothing runs.");

            await OnePollAsync(live, liveStage, State("state-live"));
            Check.Equal(string.Empty, liveStage.LivePlaceholderText);
            live.StopLiveRefused = true;
            Check.True(liveStage.LiveCommand.CanExecute(null), "The Agent allows the live stop.");
            await ((AsyncRelayCommand)liveStage.LiveCommand).ExecuteAsync(null);
            Check.True(liveStage.Notice.Length > 0, "A refused press leaves a notice.");
            Check.True(liveStage.ShowNoticeBelow && !liveStage.ShowNoticeInResult && !liveStage.IsResultPanelVisible,
                "Without a result the notice is shown in its own place.");

            // The picture's place while a capture runs: the Agent's progress row, or the screen's sentence for the state when it gives none.
            foreach (var name in new[] { "state-capture-stopping-live", "state-capture-capturing", "state-capture-composing" })
            {
                var state = State(name);
                var progress = state.Capture.Rows.First(row => row.Kind == "progress").Text;
                await OnePollAsync(live, liveStage, state);
                Check.Equal(progress, liveStage.LivePlaceholderText);
                Check.True(liveStage.HasLivePlaceholder, $"{name}: the place of the picture says something.");

                var withoutRow = state with
                {
                    Capture = state.Capture with { Rows = [.. state.Capture.Rows.Where(row => row.Kind != "progress")] },
                };
                await OnePollAsync(live, liveStage, withoutRow);
                Check.Equal(liveStage.OverallStateText, liveStage.LivePlaceholderText);
                Check.True(liveStage.LivePlaceholderText.Length > 0, $"{name}: the screen's own sentence stands in for the row.");
            }

            await OnePollAsync(live, liveStage, State("state-live"));
            Check.Equal(string.Empty, liveStage.LivePlaceholderText);
            Check.False(liveStage.HasLivePlaceholder, "Nothing is said once the capture is over.");
        }
        finally
        {
            liveStage.Close();
            liveRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-verify the notice follows the screen and the picture's place says the progress while a capture runs");
    }
}
