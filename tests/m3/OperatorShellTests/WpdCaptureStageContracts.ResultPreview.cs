using System.IO;
using System.Security.Cryptography;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The preview of the result screen (#446, T-P7). While the hand adjustment is open, the place of the result's picture shows the top, middle
// and bottom of the seam: the saved composite's own crops when the Agent has nothing to preview, and the Agent's pictures of the preview,
// changed three at once, when it has. Steps pressed while one is being sent are kept and sent in order. The sentences used below are
// placeholders: what is compared is that the screen shows the Agent's text as it came, not what the text says. Every press below is sent by
// the test through the stage's commands, on a fake Agent; nothing here reaches a camera.
internal static partial class WpdCaptureStageContracts
{
    // The whole group, called from RunWindowAsync with one line.
    private static async Task ResultPreviewAllAsync()
    {
        await ResultPreviewStepsPressedWhileSendingAreKeptAndSentInOrderAsync();
        await ResultPreviewKeptStepsArePutAwayAsync();
        await ResultPreviewRefusedStepPutsAwayTheKeptStepsAsync();
        await ResultPreviewThreeCropsChangeTogetherAsync();
        await ResultPreviewSentencesAndPicturesAreOfOneNumberAsync();
        await ResultPreviewNoneShowsTheSavedCropsAsync();
        await ResultPreviewRowsAreTheAgentsAsync();
        await ResultPreviewReadingFollowsTheWorkAsync();
        await ResultPreviewOutputIsTheSavedVersionAsync();
        await ResultPreviewClientShapesAsync();
        await ResultPreviewWindowAsync();
    }

    // The marker of a preview picture's bytes: the decoder below gives each its own picture, of the size of its slot's crop.
    private const byte PreviewJpegMark = 0x50;

    private static byte[] PreviewJpeg(WpdV3SeamCropSlot slot, int serial) =>
        [0xff, 0xd8, PreviewJpegMark, (byte)slot, (byte)serial, 0xff, 0xd9];

    // A client that has the hand adjustment and its preview. Nothing set: the Agent has no preview and refuses the read as unsupported. A crop
    // is answered only for a shown preview of the number asked for, as the Agent answers.
    private sealed class PreviewFake : AdjustFake, IWpdResultPreviewClient
    {
        public WpdV3ResultPreview? Preview { get; set; }
        public IReadOnlyList<WpdV3SeamViewCrop> Places { get; set; } = [];
        public List<(WpdV3SeamCropSlot? Slot, int Serial)> PreviewReads { get; } = [];

        // Called after a crop was answered, so that a test can move the Agent on between the three reads.
        public Action<WpdV3SeamCropSlot>? AfterCropRead { get; set; }

        // When set, the picture of this slot is not given (an answer without its crop), whatever the number asked for.
        public WpdV3SeamCropSlot? WithholdSlot { get; set; }

        public int StateReadsOfPreview => PreviewReads.Count(read => read.Slot is null);
        public int CropReadsOfPreview => PreviewReads.Count(read => read.Slot is not null);

        public Task<WpdV3Reply<WpdV3ResultPreview>> ReadResultPreviewAsync(WpdV3SeamCropSlot? slot, int previewSerial,
            CancellationToken cancellationToken = default)
        {
            PreviewReads.Add((slot, previewSerial));
            if (Preview is not { } preview)
                return Task.FromResult(WpdV3Reply<WpdV3ResultPreview>.Refused(AfUnsupported()));
            if (slot is not { } asked)
                return Task.FromResult(WpdV3Reply<WpdV3ResultPreview>.Accepted(preview with { Crop = null }));

            var crop = preview.Status == WpdV3ResultPreviewStatus.Shown && preview.PreviewSerial == previewSerial && WithholdSlot != asked
                ? new WpdV3ResultPreviewCrop(Places.Single(place => place.Slot == asked), PreviewJpeg(asked, previewSerial))
                : null;
            var reply = WpdV3Reply<WpdV3ResultPreview>.Accepted(preview with { Crop = crop });
            AfterCropRead?.Invoke(asked);
            return Task.FromResult(reply);
        }
    }

    // The pictures a preview test decodes: the composite is one picture of the seam view's size, and every preview picture is its own, of
    // its crop's size, kept by its slot and number so that a test can tell which one is on the screen.
    private sealed class PreviewPictures
    {
        private readonly IReadOnlyList<WpdV3SeamViewCrop> _places;

        public PreviewPictures(WpdV3SeamView template)
        {
            _places = template.Seam.Crops;
            Composite = SeamPicture(template.Width, template.Height);
        }

        public BitmapSource Composite { get; }
        public Dictionary<(WpdV3SeamCropSlot Slot, int Serial), BitmapSource> Crops { get; } = [];

        public ImageSource? Decode(byte[] bytes)
        {
            if (bytes.Length != 7 || bytes[2] != PreviewJpegMark)
                return Composite;
            var slot = (WpdV3SeamCropSlot)bytes[3];
            var place = _places.Single(crop => crop.Slot == slot);
            var picture = SeamPicture(place.Width, place.Height);
            Crops[(slot, bytes[4])] = picture;
            return picture;
        }

        public bool Shows(IReadOnlyList<WpdSeamReviewCropViewModel> crops, int serial) =>
            crops.Count == WpdCameraAgentProtocolV3.SeamViewCropCount &&
            crops.Select((crop, index) => Crops.TryGetValue(((WpdV3SeamCropSlot)index, serial), out var picture) &&
                ReferenceEquals(picture, crop.Image)).All(same => same);

        // The saved composite's own crops: cut from the picture on the screen by the seam view's rectangles.
        public bool ShowsSaved(IReadOnlyList<WpdSeamReviewCropViewModel> crops) =>
            crops.Count == WpdCameraAgentProtocolV3.SeamViewCropCount &&
            crops.Select((crop, index) => crop.Image is CroppedBitmap cut && ReferenceEquals(cut.Source, Composite) &&
                cut.SourceRect == new Int32Rect(_places[index].Left, _places[index].Top, _places[index].Width, _places[index].Height) &&
                crop.Label == _places[index].Label).All(same => same);
    }

    // A stage on a fake Agent with the preview, a composite on the screen whose seam view the Agent answers, and nothing read yet.
    private static (WpdCaptureStageViewModel Stage, DirectoryInfo Root, AdjustClock Clock, WpdV3StateResult First, PreviewPictures Pictures)
        PreviewStage(PreviewFake client)
    {
        var template = SeamAnswer("seam-view-available");
        var pictures = new PreviewPictures(template);
        var (stage, root, clock, first) = AdjustStage(client, pictures.Decode);
        var seam = SeamAnswerFor(template, first.Capture.Result!);
        client.SeamViewAnswer = seam;
        client.Places = seam.Seam.Crops;
        return (stage, root, clock, first, pictures);
    }

    private static WpdV3ResultPreview PreviewAnswerFor(WpdV3CaptureResult shown, WpdV3ResultPreviewStatus status, int serial,
        IReadOnlyList<string>? rows = null) =>
        new(shown.RunId, shown.Revision ?? 1, serial, status, rows ?? new[] { $"preview-{status}-{serial}" }, null);

    // The result on the screen, the adjustment offered and opened by the person, and the first pass read.
    private static async Task PreviewOpenAsync(PreviewFake client, WpdCaptureStageViewModel stage, WpdV3StateResult first)
    {
        await stage.ApplyStateAsync(first);
        client.Answer = AdjustAnswerFor(first.Capture.Result!, serial: 1);
        stage.IsAdjustExpanded = true;
        await OnePollAsync(client, stage, first);
    }

    // T-P7 1. A step pressed while another is being sent is kept, and the kept steps are sent in order, each after the answer to the one
    // before, against the serial of the answer on the screen when it was pressed (Q11). At most StepClickQueueMax are kept. Nothing that writes, puts away or remakes the result can be
    // pressed while steps are kept or sent.
    private static async Task ResultPreviewStepsPressedWhileSendingAreKeptAndSentInOrderAsync()
    {
        var client = new AdjustFake();
        var (stage, root, _, first) = AdjustStage(client);
        try
        {
            var shown = first.Capture.Result!;
            await stage.ApplyStateAsync(first);
            client.Answer = AdjustAnswerFor(shown, serial: 5);
            await OnePollAsync(client, stage, first);
            client.AfterAdjustPress = _ => client.Answer = client.Answer! with { AdjustSerial = client.Answer.AdjustSerial + 1 };
            stage.StepSize = WpdV3StepSize.Fine;

            var hold = new TaskCompletionSource();
            client.HoldPress = hold;
            stage.AdjustStepCommand.Execute("Left");
            await OneSettleAsync();
            Check.Equal(1, client.AdjustPresses.Count);
            Check.True(stage.AdjustStepCommand.CanExecute("Right"), "A step can be pressed while the one before it is being sent.");
            stage.AdjustStepCommand.Execute("Right");
            stage.AdjustStepCommand.Execute("Up");
            await OneSettleAsync();
            Check.Equal(2, stage.PendingStepClicks);
            Check.Equal(1, client.AdjustPresses.Count);
            Check.False(stage.AdjustRemakeCommand.CanExecute(null), "The remake cannot be pressed while steps are kept or sent.");
            Check.False(stage.OutputCommand.CanExecute(null) || stage.ExportCommand.CanExecute(null) || stage.RetakeCommand.CanExecute(null),
                "Nothing that writes or puts away the result can be pressed while steps are kept or sent.");
            await AdjustPressDirectlyAsync(stage, "AdjustRemakeAsync");
            stage.RetakeCommand.Execute(null);
            Check.Equal(1, client.AdjustPresses.Count);
            Check.True(stage.IsResultPanelVisible, "A retake pressed anyway puts nothing away while steps are kept.");

            hold.SetResult();
            await OneSettleAsync();
            Check.Equal(3, client.AdjustPresses.Count);
            Check.True(client.AdjustPresses.Select(press => press.Direction).SequenceEqual(new WpdV3StepDirection?[]
                { WpdV3StepDirection.Left, WpdV3StepDirection.Right, WpdV3StepDirection.Up }), "The kept steps are sent in the order pressed.");
            Check.True(client.AdjustPresses.All(press => press.Action == WpdV3ResultAdjustAction.Step && press.RunId == shown.RunId &&
                press.Size == WpdV3StepSize.Fine), "Each is a step of the result on the screen, at the size it was pressed with.");
            Check.True(client.AdjustPresses.Select(press => press.SeenAdjustSerial).SequenceEqual(new[] { 5, 5, 5 }),
                "Each names the serial of the answer that was on the screen when it was pressed (Q11), not one read while it waited.");
            Check.Equal(0, stage.PendingStepClicks);
            Check.True(stage.AdjustRemakeCommand.CanExecute(null) && stage.OutputCommand.CanExecute(null) && stage.RetakeCommand.CanExecute(null),
                "Once every kept step is sent, the remake, the output and the retake follow the Agent again.");

            // At most StepClickQueueMax are kept; a press beyond them is not taken.
            hold = new TaskCompletionSource();
            client.HoldPress = hold;
            var before = client.AdjustPresses.Count;
            stage.AdjustStepCommand.Execute("Down");
            await OneSettleAsync();
            for (var press = 0; press < WpdCaptureStageViewModel.StepClickQueueMax + 3; press++)
                stage.AdjustStepCommand.Execute("Right");
            Check.Equal(WpdCaptureStageViewModel.StepClickQueueMax, stage.PendingStepClicks);
            Check.False(stage.AdjustStepCommand.CanExecute("Right"), "No further step can be pressed while the most are kept.");
            hold.SetResult();
            await OneSettleAsync();
            Check.Equal(before + 1 + WpdCaptureStageViewModel.StepClickQueueMax, client.AdjustPresses.Count);
            Check.Equal(0, stage.PendingStepClicks);

            // A step the Agent refuses ends the run: what was kept after it is put away and nothing is sent again.
            hold = new TaskCompletionSource();
            client.HoldPress = hold;
            client.OnAdjustPress = _ => OnePressNotAllowed("seenSerialChanged", "refusal-text");
            before = client.AdjustPresses.Count;
            stage.AdjustStepCommand.Execute("Left");
            await OneSettleAsync();
            stage.AdjustStepCommand.Execute("Right");
            stage.AdjustStepCommand.Execute("Right");
            hold.SetResult();
            await OneSettleAsync();
            Check.Equal(before + 1, client.AdjustPresses.Count);
            Check.Equal(0, stage.PendingStepClicks);
            Check.Equal("refusal-text", stage.Notice);
        }
        finally
        {
            client.HoldPress = null;
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-preview steps pressed while one is sent are kept and sent in order");
    }

    // T-P7 2. The kept steps are put away by a press of the reset and when the result changes (another version, another run). The remake
    // cannot be pressed while steps are kept, so it never sends after them.
    private static async Task ResultPreviewKeptStepsArePutAwayAsync()
    {
        var client = new AdjustFake();
        var (stage, root, clock, first) = AdjustStage(client);
        try
        {
            var shown = first.Capture.Result!;
            await stage.ApplyStateAsync(first);
            client.Answer = AdjustAnswerFor(shown, serial: 1);
            await OnePollAsync(client, stage, first);
            client.AfterAdjustPress = _ => client.Answer = client.Answer! with { AdjustSerial = client.Answer.AdjustSerial + 1 };

            // The reset: the kept steps are put away at the press, and the reset is sent after the step being answered.
            var hold = new TaskCompletionSource();
            client.HoldPress = hold;
            stage.AdjustStepCommand.Execute("Left");
            await OneSettleAsync();
            stage.AdjustStepCommand.Execute("Right");
            stage.AdjustStepCommand.Execute("Up");
            Check.Equal(2, stage.PendingStepClicks);
            Check.True(stage.AdjustResetCommand.CanExecute(null), "The reset can be pressed while steps are kept.");
            stage.AdjustResetCommand.Execute(null);
            Check.Equal(0, stage.PendingStepClicks);
            hold.SetResult();
            await OneSettleAsync();
            Check.True(client.AdjustPresses.Select(press => press.Action).SequenceEqual(new[]
                { WpdV3ResultAdjustAction.Step, WpdV3ResultAdjustAction.Reset }), "Only the step being sent and the reset reach the Agent.");
            Check.Equal(2, client.AdjustPresses[1].SeenAdjustSerial);

            // The remake: it cannot be pressed while steps are kept, and a press made directly sends nothing.
            hold = new TaskCompletionSource();
            client.HoldPress = hold;
            stage.AdjustStepCommand.Execute("Left");
            await OneSettleAsync();
            stage.AdjustStepCommand.Execute("Right");
            Check.False(stage.AdjustRemakeCommand.CanExecute(null), "The remake waits for the kept steps.");
            await AdjustPressDirectlyAsync(stage, "AdjustRemakeAsync");
            hold.SetResult();
            await OneSettleAsync();
            Check.False(client.AdjustPresses.Any(press => press.Action == WpdV3ResultAdjustAction.Remake), "No remake was sent beside the steps.");
            Check.Equal(0, stage.PendingStepClicks);

            // Another version of the result: the kept steps are not sent for it.
            byte[] two = [0xff, 0xd8, 7, 0xff, 0xd9];
            var second = AdjustRemade(root.FullName, first, 2, two);
            hold = new TaskCompletionSource();
            client.HoldPress = hold;
            var before = client.AdjustPresses.Count;
            stage.AdjustStepCommand.Execute("Left");
            await OneSettleAsync();
            stage.AdjustStepCommand.Execute("Right");
            stage.AdjustStepCommand.Execute("Right");
            await stage.ApplyStateAsync(second);
            hold.SetResult();
            await OneSettleAsync();
            Check.Equal(before + 1, client.AdjustPresses.Count);
            Check.Equal(0, stage.PendingStepClicks);
            client.HoldPress = null;
            client.Answer = AdjustAnswerFor(second.Capture.Result!, serial: client.Answer!.AdjustSerial + 1);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, second with { });
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, second with { });
            Check.True(stage.AdjustStepCommand.CanExecute("Left"), "The new version can be stepped as the Agent allows.");

            // Another run: a retake cannot be pressed while steps are kept, and the next result starts with none kept.
            hold = new TaskCompletionSource();
            client.HoldPress = hold;
            stage.AdjustStepCommand.Execute("Left");
            await OneSettleAsync();
            stage.AdjustStepCommand.Execute("Right");
            stage.RetakeCommand.Execute(null);
            Check.True(stage.IsResultPanelVisible, "A retake is not taken while steps are kept.");
            hold.SetResult();
            await OneSettleAsync();
            Check.Equal(0, stage.PendingStepClicks);
            client.HoldPress = null;
            stage.RetakeCommand.Execute(null);
            Check.False(stage.IsResultPanelVisible, "The retake puts the result away once nothing is kept.");
            var next = EndedWithRun(root.FullName, "run-111-2", out var nextResult);
            await stage.ApplyStateAsync(next);
            Check.Equal(0, stage.PendingStepClicks);
            client.Answer = AdjustAnswerFor(nextResult, serial: 1);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, next);
            var sentBefore = client.AdjustPresses.Count;
            stage.AdjustStepCommand.Execute("Left");
            await OneSettleAsync();
            Check.True(client.AdjustPresses.Count == sentBefore + 1 && client.AdjustPresses[^1].RunId == nextResult.RunId,
                "A step on the next result is about the next result only.");
        }
        finally
        {
            client.HoldPress = null;
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-preview the kept steps are put away by the reset and by a change of the result");
    }

    // T-P7 3. The three pictures of the preview change only when the three of one preview serial have come; until then the three on the
    // screen stay. While the Agent draws the next one, the last shown preview stays; a failure gives the saved crops back.
    private static async Task ResultPreviewThreeCropsChangeTogetherAsync()
    {
        var client = new PreviewFake();
        var (stage, root, _, first, pictures) = PreviewStage(client);
        try
        {
            var shown = first.Capture.Result!;
            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.None, 0);
            await PreviewOpenAsync(client, stage, first);
            Check.True(pictures.ShowsSaved(stage.ResultSeamCrops), "With nothing to preview the saved crops are shown.");

            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Shown, 1);
            await OnePollAsync(client, stage, first);
            Check.True(client.PreviewReads.Where(read => read.Slot is not null).Select(read => read.Slot).SequenceEqual(
                new WpdV3SeamCropSlot?[] { WpdV3SeamCropSlot.Top, WpdV3SeamCropSlot.Middle, WpdV3SeamCropSlot.Bottom }),
                "The three are read top, middle and bottom.");
            Check.True(client.PreviewReads.Where(read => read.Slot is not null).All(read => read.Serial == 1), "Each is read for the shown number.");
            Check.True(pictures.Shows(stage.ResultSeamCrops, 1), "The three of number 1 are shown together.");
            Check.False(stage.IsCompositeResultImageVisible, "The whole picture is not shown beside them.");

            // The Agent moves on between the reads: the last picture of number 2 does not come, and the three of number 1 stay.
            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Shown, 2);
            client.AfterCropRead = slot =>
            {
                if (slot == WpdV3SeamCropSlot.Middle)
                    client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Shown, 3);
            };
            await OnePollAsync(client, stage, first);
            client.AfterCropRead = null;
            Check.True(pictures.Crops.ContainsKey((WpdV3SeamCropSlot.Top, 2)) && pictures.Crops.ContainsKey((WpdV3SeamCropSlot.Middle, 2)),
                "Two pictures of number 2 had come.");
            Check.True(pictures.Shows(stage.ResultSeamCrops, 1), "Two of three do not change anything: the three of number 1 stay.");

            // The next pass asks again from the number on the screen and takes the three of number 3 at once.
            var readsBefore = client.PreviewReads.Count;
            await OnePollAsync(client, stage, first);
            Check.True(client.PreviewReads[readsBefore] == (null, 1), "The state is read with the number of the preview on the screen.");
            Check.True(pictures.Shows(stage.ResultSeamCrops, 3), "The three of number 3 are shown together.");

            // The same number again: nothing is read but the state.
            var cropReads = client.CropReadsOfPreview;
            await OnePollAsync(client, stage, first);
            Check.Equal(cropReads, client.CropReadsOfPreview);
            Check.True(pictures.Shows(stage.ResultSeamCrops, 3), "The preview on the screen stays.");

            // Drawing the next: the last shown preview stays.
            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Drawing, 4);
            await OnePollAsync(client, stage, first);
            Check.Equal(cropReads, client.CropReadsOfPreview);
            Check.True(pictures.Shows(stage.ResultSeamCrops, 3), "While the next is drawn, the last shown preview stays.");

            // A failure: the saved crops come back, and the preview is not shown again for a position it was not drawn at.
            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Failed, 4);
            await OnePollAsync(client, stage, first);
            Check.True(pictures.ShowsSaved(stage.ResultSeamCrops), "After a failure the saved crops are shown.");
            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Drawing, 5);
            await OnePollAsync(client, stage, first);
            Check.True(pictures.ShowsSaved(stage.ResultSeamCrops), "An earlier preview does not come back while the next is drawn.");

            // An answer about another run or version is not this screen's.
            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Shown, 6) with { Revision = 2 };
            await OnePollAsync(client, stage, first);
            Check.False(pictures.Crops.ContainsKey((WpdV3SeamCropSlot.Top, 6)), "No picture is read for another version.");
            Check.True(pictures.ShowsSaved(stage.ResultSeamCrops), "The saved crops stay.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-preview the three pictures change only when the three of one number have come");
    }

    // T-P7 3b. A step that the Agent refuses while others are kept behind it ends the run: nothing of what was kept is sent afterwards, so
    // that the Agent's count of the steps it did not enter is the last word on them. A step pressed after that is a new press.
    private static async Task ResultPreviewRefusedStepPutsAwayTheKeptStepsAsync()
    {
        var client = new AdjustFake();
        var (stage, root, _, first) = AdjustStage(client);
        try
        {
            var shown = first.Capture.Result!;
            await stage.ApplyStateAsync(first);
            client.Answer = AdjustAnswerFor(shown, serial: 5);
            await OnePollAsync(client, stage, first);
            client.AfterAdjustPress = _ => client.Answer = client.Answer! with { AdjustSerial = client.Answer.AdjustSerial + 1 };
            // The second step that reaches the Agent is the one it refuses.
            client.OnAdjustPress = _ => client.AdjustPresses.Count == 2 ? OnePressNotAllowed("seenSerialChanged", "refusal-text") : null;
            stage.StepSize = WpdV3StepSize.Fine;

            var hold = new TaskCompletionSource();
            client.HoldPress = hold;
            stage.AdjustStepCommand.Execute("Left");
            await OneSettleAsync();
            foreach (var direction in new[] { "Right", "Up", "Down", "Left" })
                stage.AdjustStepCommand.Execute(direction);
            Check.Equal(4, stage.PendingStepClicks);
            hold.SetResult();
            await OneSettleAsync();
            Check.Equal(2, client.AdjustPresses.Count);
            Check.Equal(0, stage.PendingStepClicks);
            Check.Equal("refusal-text", stage.Notice);

            // Later passes send nothing of what was kept.
            await OnePollAsync(client, stage, first);
            await OnePollAsync(client, stage, first);
            await OneSettleAsync();
            Check.Equal(2, client.AdjustPresses.Count);

            // A step the person presses now is a new press, on the answer read last.
            client.HoldPress = null;
            client.OnAdjustPress = null;
            stage.AdjustStepCommand.Execute("Left");
            await OneSettleAsync();
            Check.Equal(3, client.AdjustPresses.Count);
            Check.Equal(0, stage.PendingStepClicks);
        }
        finally
        {
            client.HoldPress = null;
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-preview a refused step puts away the steps kept behind it");
    }

    // T-P7 3c. The Agent's sentences about a shown preview and the three pictures under them are always of the same number. The sentences of a
    // new number come with its three pictures and not before: while the pictures are being read, when one of them is not given, and when
    // the Agent has moved on to another number, what is on the screen is the sentences and the pictures that were taken together.
    private static async Task ResultPreviewSentencesAndPicturesAreOfOneNumberAsync()
    {
        var client = new PreviewFake();
        var (stage, root, _, first, pictures) = PreviewStage(client);
        try
        {
            var shown = first.Capture.Result!;
            static string[] ShownRows(int serial) => [$"preview-Shown-{serial}"];
            string[] noneRows = ["preview-None-0"];
            string[] drawingRows = ["row-drawing"];

            bool SavedPair() => stage.ResultPreviewRows.SequenceEqual(noneRows) && pictures.ShowsSaved(stage.ResultSeamCrops);
            bool ShownPair(int serial) => stage.ResultPreviewRows.SequenceEqual(ShownRows(serial)) && pictures.Shows(stage.ResultSeamCrops, serial);

            // Every read of a picture is a moment at which the screen may be drawn: the pair on it is one of the pairs taken together.
            var moments = new List<bool>();
            bool OfOneNumber() => SavedPair() || Enumerable.Range(1, 9).Any(ShownPair) ||
                (stage.ResultPreviewRows.SequenceEqual(drawingRows) && Enumerable.Range(1, 9).Any(serial => pictures.Shows(stage.ResultSeamCrops, serial)));
            client.AfterCropRead = _ => moments.Add(OfOneNumber());

            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.None, 0);
            await PreviewOpenAsync(client, stage, first);
            Check.True(SavedPair(), "With nothing to preview, the Agent's sentence is shown with the saved crops.");

            // The first preview, one picture of which is not given: the three are not taken and the sentence of the preview is not shown.
            client.WithholdSlot = WpdV3SeamCropSlot.Bottom;
            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Shown, 1);
            await OnePollAsync(client, stage, first);
            await OnePollAsync(client, stage, first);
            Check.True(client.CropReadsOfPreview > 3, "The three are asked for again at the next pass.");
            Check.True(SavedPair(), "The sentence and the pictures stay as they were: the saved crops, not the sentence of a preview that is not there.");

            // The three come: the sentence and the pictures of number 1 are shown together.
            client.WithholdSlot = null;
            await OnePollAsync(client, stage, first);
            Check.True(ShownPair(1), "The sentence and the three pictures of number 1 come together.");

            // The Agent moves on to number 3 while the pictures of number 2 are read: the pair of number 1 stays whole.
            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Shown, 2);
            client.AfterCropRead = slot =>
            {
                moments.Add(OfOneNumber());
                if (slot == WpdV3SeamCropSlot.Middle)
                    client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Shown, 3);
            };
            await OnePollAsync(client, stage, first);
            client.AfterCropRead = _ => moments.Add(OfOneNumber());
            Check.True(ShownPair(1), "The sentence of number 2 or 3 is not shown over the pictures of number 1.");

            // A picture of number 3 that is not given, for as long as that lasts: the pair of number 1 stays, never a mixed one.
            client.WithholdSlot = WpdV3SeamCropSlot.Top;
            await OnePollAsync(client, stage, first);
            await OnePollAsync(client, stage, first);
            await OnePollAsync(client, stage, first);
            Check.True(ShownPair(1), "While number 3 cannot be taken, the pair of number 1 stays.");
            client.WithholdSlot = null;
            await OnePollAsync(client, stage, first);
            Check.True(ShownPair(3), "The three of number 3 come together with its sentence.");

            // Drawing the next: its sentence says that the pictures are of the last position, and they are. A number that cannot be taken
            // after that does not put its sentence over them.
            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Drawing, 4, drawingRows);
            await OnePollAsync(client, stage, first);
            Check.True(stage.ResultPreviewRows.SequenceEqual(drawingRows) && pictures.Shows(stage.ResultSeamCrops, 3),
                "While the next is drawn, its sentence is shown over the last shown pictures.");
            client.WithholdSlot = WpdV3SeamCropSlot.Middle;
            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Shown, 5);
            await OnePollAsync(client, stage, first);
            Check.True(stage.ResultPreviewRows.SequenceEqual(drawingRows) && pictures.Shows(stage.ResultSeamCrops, 3),
                "The sentence of number 5 is not shown over the pictures of number 3.");
            client.WithholdSlot = null;
            await OnePollAsync(client, stage, first);
            Check.True(ShownPair(5), "The three of number 5 come together with its sentence.");

            Check.True(moments.Count > 0 && moments.All(same => same), "At no read of a picture is the screen a sentence of one number over the pictures of another.");
        }
        finally
        {
            client.AfterCropRead = null;
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-preview the sentences and the pictures on the screen are always of one number");
    }

    // T-P7 4. With nothing to preview (none) the saved composite's own crops are shown, cut from the picture on the screen. Without the
    // preview part (no part, or an Agent that refuses it as unsupported) or without the seam view, the result screen is as it was in #445.
    private static async Task ResultPreviewNoneShowsTheSavedCropsAsync()
    {
        var client = new PreviewFake();
        var (stage, root, _, first, pictures) = PreviewStage(client);
        try
        {
            var shown = first.Capture.Result!;
            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.None, 0);
            await stage.ApplyStateAsync(first);
            client.Answer = AdjustAnswerFor(shown, serial: 1);
            await OnePollAsync(client, stage, first);
            Check.True(stage.ResultSeamCrops.Count == 0 && stage.IsCompositeResultImageVisible, "While the adjustment is folded, the whole picture is shown.");
            Check.Equal(0, client.PreviewReads.Count);

            stage.IsAdjustExpanded = true;
            await OnePollAsync(client, stage, first);
            Check.True(stage.IsResultSeamCropsShown && pictures.ShowsSaved(stage.ResultSeamCrops), "None shows the saved crops, with the Agent's labels.");
            Check.False(stage.IsCompositeResultImageVisible, "The crops take the place of the whole picture.");
            Check.Equal(0, client.CropReadsOfPreview);

            stage.IsAdjustExpanded = false;
            Check.True(stage.ResultSeamCrops.Count == 0 && stage.IsCompositeResultImageVisible, "Folding gives the whole picture back.");
            var reads = client.PreviewReads.Count;
            await OnePollAsync(client, stage, first);
            Check.Equal(reads, client.PreviewReads.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        // An Agent that refuses the preview as unsupported: asked once, and the screen is as it was.
        var refusing = new PreviewFake();
        var (refusingStage, refusingRoot, refusingClock, refusingFirst, _) = PreviewStage(refusing);
        try
        {
            await PreviewOpenAsync(refusing, refusingStage, refusingFirst);
            for (var pass = 0; pass < 3; pass++)
                await AdjustPollAfterAsync(refusingClock, TimeSpan.FromSeconds(1), refusing, refusingStage, refusingFirst);
            Check.Equal(1, refusing.PreviewReads.Count);
            Check.True(refusingStage.ResultSeamCrops.Count == 0 && refusingStage.IsCompositeResultImageVisible,
                "An Agent without the preview keeps the whole picture.");
            Check.True(refusingStage.AdjustStepCommand.CanExecute("Left"), "The adjustment is as it was.");
        }
        finally
        {
            refusingStage.Close();
            refusingRoot.Delete(recursive: true);
        }

        // A client without the part: nothing is read and nothing changes.
        var plain = new AdjustFake();
        var template = SeamAnswer("seam-view-available");
        var plainPictures = new PreviewPictures(template);
        var (plainStage, plainRoot, _, plainFirst) = AdjustStage(plain, plainPictures.Decode);
        try
        {
            plain.SeamViewAnswer = SeamAnswerFor(template, plainFirst.Capture.Result!);
            await plainStage.ApplyStateAsync(plainFirst);
            plain.Answer = AdjustAnswerFor(plainFirst.Capture.Result!, serial: 1);
            plainStage.IsAdjustExpanded = true;
            await OnePollAsync(plain, plainStage, plainFirst);
            Check.True(plainStage.ResultSeamCrops.Count == 0 && plainStage.IsCompositeResultImageVisible,
                "A client without the preview keeps the whole picture.");
        }
        finally
        {
            plainStage.Close();
            plainRoot.Delete(recursive: true);
        }

        // No seam view for the result: there is nothing to cut the crops by, nothing is read and the whole picture stays.
        var unseen = new PreviewFake();
        var (unseenStage, unseenRoot, _, unseenFirst, _) = PreviewStage(unseen);
        try
        {
            unseen.SeamViewAnswer = null;
            unseen.Preview = PreviewAnswerFor(unseenFirst.Capture.Result!, WpdV3ResultPreviewStatus.Shown, 1);
            await PreviewOpenAsync(unseen, unseenStage, unseenFirst);
            Check.Equal(0, unseen.PreviewReads.Count);
            Check.True(unseenStage.ResultSeamCrops.Count == 0 && unseenStage.IsCompositeResultImageVisible,
                "Without the seam view the whole picture stays.");
        }
        finally
        {
            unseenStage.Close();
            unseenRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-preview none shows the saved crops; without the part the screen is as it was");
    }

    // T-P7 5. The Agent's sentences about the preview are shown as they came, with the crops only; the screen makes none.
    private static async Task ResultPreviewRowsAreTheAgentsAsync()
    {
        var client = new PreviewFake();
        var (stage, root, _, first, _) = PreviewStage(client);
        try
        {
            var shown = first.Capture.Result!;
            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Loading, 0, new[] { "row-loading" });
            await PreviewOpenAsync(client, stage, first);
            Check.True(stage.ResultPreviewRows.SequenceEqual(new[] { "row-loading" }), "The Agent's sentence is shown as it came.");

            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Shown, 1, new[] { "row-shown-a", "row-shown-b" });
            await OnePollAsync(client, stage, first);
            var rows = stage.ResultPreviewRows;
            Check.True(rows.SequenceEqual(new[] { "row-shown-a", "row-shown-b" }), "Every sentence, in the Agent's order.");
            await OnePollAsync(client, stage, first);
            Check.True(ReferenceEquals(rows, stage.ResultPreviewRows), "The same sentences keep their list, so the screen does not lay them out again.");

            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Failed, 1, new[] { "row-failed" });
            await OnePollAsync(client, stage, first);
            Check.True(stage.ResultPreviewRows.SequenceEqual(new[] { "row-failed" }), "A failure is the Agent's sentence.");

            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.None, 1, Array.Empty<string>());
            await OnePollAsync(client, stage, first);
            Check.Equal(0, stage.ResultPreviewRows.Count);

            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Drawing, 2, new[] { "row-drawing" });
            await OnePollAsync(client, stage, first);
            stage.IsAdjustExpanded = false;
            Check.Equal(0, stage.ResultPreviewRows.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-preview the sentences are the Agent's, as they came");
    }

    // T-P7 6. While the adjustment is open the preview is read at every pass of the state, its pictures only for a new number. The adjustment
    // is read at every pass while the Agent is loading or drawing, and while its serial is still moving after steps; about once a second
    // otherwise. Folded, the preview is not read.
    private static async Task ResultPreviewReadingFollowsTheWorkAsync()
    {
        var client = new PreviewFake();
        var (stage, root, clock, first, _) = PreviewStage(client);
        try
        {
            var shown = first.Capture.Result!;
            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.None, 0);
            await PreviewOpenAsync(client, stage, first);
            Check.Equal(1, client.StateReadsOfPreview);
            var adjustReads = client.AdjustReads;

            // Idle: the preview at every pass, the adjustment about once a second.
            await OnePollAsync(client, stage, first);
            await OnePollAsync(client, stage, first);
            Check.Equal(3, client.StateReadsOfPreview);
            Check.Equal(adjustReads, client.AdjustReads);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.Equal(adjustReads + 1, client.AdjustReads);
            adjustReads = client.AdjustReads;

            // Loading and drawing: the adjustment at every pass.
            foreach (var status in new[] { WpdV3ResultPreviewStatus.Loading, WpdV3ResultPreviewStatus.Drawing })
            {
                client.Preview = PreviewAnswerFor(shown, status, 1);
                await OnePollAsync(client, stage, first);
                await OnePollAsync(client, stage, first);
                await OnePollAsync(client, stage, first);
                Check.True(client.AdjustReads >= adjustReads + 2, $"While the Agent is {status}, the adjustment is read at every pass.");
                adjustReads = client.AdjustReads;
            }

            // Shown: once a second again, and the pictures once for the number.
            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Shown, 1);
            await OnePollAsync(client, stage, first);
            Check.Equal(3, client.CropReadsOfPreview);
            adjustReads = client.AdjustReads;
            await OnePollAsync(client, stage, first);
            await OnePollAsync(client, stage, first);
            Check.Equal(adjustReads, client.AdjustReads);
            Check.Equal(3, client.CropReadsOfPreview);

            // After a step the serial moves: the next pass reads it again, and once it stays, about once a second.
            client.AfterAdjustPress = _ => client.Answer = client.Answer! with { AdjustSerial = client.Answer.AdjustSerial + 1 };
            stage.AdjustStepCommand.Execute("Left");
            await OneSettleAsync();
            adjustReads = client.AdjustReads;
            await OnePollAsync(client, stage, first);
            Check.Equal(adjustReads + 1, client.AdjustReads);
            await OnePollAsync(client, stage, first);
            await OnePollAsync(client, stage, first);
            Check.Equal(adjustReads + 1, client.AdjustReads);

            // Folded: the preview is not read; the adjustment about once a second.
            stage.IsAdjustExpanded = false;
            var previewReads = client.PreviewReads.Count;
            await OnePollAsync(client, stage, first);
            await AdjustPollAfterAsync(clock, TimeSpan.FromSeconds(1), client, stage, first);
            Check.Equal(previewReads, client.PreviewReads.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-preview the reading follows what the Agent is doing");
    }

    // The preview is for the eyes only: while it is shown, the output and the export write the saved version on the screen, and the records
    // are that version's. No picture of the preview reaches a file or a record.
    private static async Task ResultPreviewOutputIsTheSavedVersionAsync()
    {
        var client = new PreviewFake();
        var (stage, root, _, first, pictures) = PreviewStage(client);
        try
        {
            var shown = first.Capture.Result!;
            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Shown, 1);
            await PreviewOpenAsync(client, stage, first);
            Check.True(pictures.Shows(stage.ResultSeamCrops, 1), "The preview is on the screen.");
            Check.True(ReferenceEquals(pictures.Composite, stage.ResultImage), "The result's picture is still the saved composite.");
            Check.True(stage.OutputCommand.CanExecute(null), "The saved version can be written while the preview is shown.");

            var destination = Path.Combine(root.FullName, "preview-shown-copy.jpg");
            stage.ChooseExportFile = () => destination;
            await ((AsyncRelayCommand)stage.OutputCommand).ExecuteAsync(null);
            await ((AsyncRelayCommand)stage.ExportCommand).ExecuteAsync(null);
            var composite = shown.Images.Single(image => image.Role == WpdV3ImageRole.Composite);
            Check.True(string.Equals(Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(destination))), composite.Sha256,
                StringComparison.OrdinalIgnoreCase), "The file written is the saved composite the record names.");
            var records = AdjustRecordsOf(root.FullName);
            Check.True(records.Count == 1 && records[0].ResultId == shown.RunId && records[0].State == "Accepted" && records[0].Revision is null,
                "The one record is the saved version's.");
            Check.True(pictures.Shows(stage.ResultSeamCrops, 1), "Writing does not touch the preview on the screen.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-preview the output writes the saved version while the preview is shown");
    }

    // The lifecycle's client carries the preview part in every shape: the read is passed through and is not a press, and a client without
    // the part answers as an Agent without it does.
    private static async Task ResultPreviewClientShapesAsync()
    {
        var inner = new PreviewFake();
        var template = SeamAnswer("seam-view-available");
        inner.Places = template.Seam.Crops;
        inner.Preview = new WpdV3ResultPreview("run-111-1", 1, 4, WpdV3ResultPreviewStatus.Shown, new[] { "row-shown" }, null);
        using (var process = new FakeProcess())
        {
            var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
            var talk = new WpdAgentTalkV3(_ => inner, new WpdAgentLifecycleOptions(), (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
            var client = talk.CreateClient(run, new UnusedTransport());
            run.Attach(client);
            Check.True(client is IWpdResultPreviewClient, "The lifecycle's client has the preview part.");
            var preview = (IWpdResultPreviewClient)client;

            var state = await preview.ReadResultPreviewAsync(null, 4);
            var crop = await preview.ReadResultPreviewAsync(WpdV3SeamCropSlot.Middle, 4);
            Check.True(inner.PreviewReads.SequenceEqual(new (WpdV3SeamCropSlot?, int)[] { (null, 4), (WpdV3SeamCropSlot.Middle, 4) }),
                "Each read reaches the client it wraps once, with its slot and number.");
            Check.True(state.Succeeded && state.Value is { Crop: null, PreviewSerial: 4 } &&
                crop.Value?.Crop is { } piece && piece.Place.Slot == WpdV3SeamCropSlot.Middle && piece.Jpeg.SequenceEqual(PreviewJpeg(WpdV3SeamCropSlot.Middle, 4)),
                "The answers come back as they are.");
            Check.False(run.PressAttempted, "Reading the preview is not a press.");
        }

        var without = new FakeClient();
        using (var process = new FakeProcess())
        {
            var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
            var talk = new WpdAgentTalkV3(_ => without, new WpdAgentLifecycleOptions(), (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
            var client = talk.CreateClient(run, new UnusedTransport());
            run.Attach(client);
            var read = await ((IWpdResultPreviewClient)client).ReadResultPreviewAsync(null, 0);
            Check.True(!read.Succeeded && read.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                "A client without the part answers the read as an Agent without it does.");
            Check.True(!run.PressAttempted && without.Calls.Count == 0, "The refused read sends nothing and is not a press.");
        }

        Console.WriteLine("  wpd-result-preview the lifecycle client carries the preview part");
    }

    // The window: while the adjustment is open the three crops take the place of the whole picture, with the Agent's sentences over them;
    // folding gives the whole picture back.
    private static async Task ResultPreviewWindowAsync()
    {
        var client = new PreviewFake();
        var (stage, root, _, first, pictures) = PreviewStage(client);
        var window = new MainWindow(root.FullName, stage)
        {
            Left = -10000,
            Top = -10000,
            ShowActivated = false,
            ShowInTaskbar = false,
        };
        try
        {
            window.Show();
            await System.Windows.Threading.Dispatcher.Yield();
            var shell = (OperatorShellViewModel)window.DataContext;
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            stage.SetScreenAllowsActions(true);

            var shown = first.Capture.Result!;
            client.Preview = PreviewAnswerFor(shown, WpdV3ResultPreviewStatus.Shown, 1, new[] { "row-window-a", "row-window-b" });
            await PreviewOpenAsync(client, stage, first);
            window.UpdateLayout();
            var whole = VisualDescendants<Image>(window).Single(candidate => candidate.Name == "WpdCaptureStage_ResultImage");
            var cropsPanel = VisualDescendants<DockPanel>(window).Single(candidate => candidate.Name == "WpdCaptureStage_ResultSeamCrops");
            Check.True(cropsPanel.IsVisible && !whole.IsVisible, "The crops take the place of the whole picture.");
            var shownImages = VisualDescendants<Image>(cropsPanel).Where(image => image.IsVisible).Select(image => image.Source).ToArray();
            Check.True(shownImages.Length == 3 && shownImages.Select((source, index) =>
                ReferenceEquals(source, pictures.Crops[((WpdV3SeamCropSlot)index, 1)])).All(same => same),
                "The three pictures of the preview are shown, left to right top, middle and bottom.");
            var texts = VisualDescendants<TextBlock>(cropsPanel).Where(text => text.IsVisible).Select(text => text.Text).ToArray();
            Check.True(texts.Contains("row-window-a") && texts.Contains("row-window-b"), "The Agent's sentences are shown as they came.");
            Check.True(client.Places.All(place => texts.Contains(place.Label)), "Each crop has the Agent's label.");

            stage.IsAdjustExpanded = false;
            window.UpdateLayout();
            Check.True(whole.IsVisible && !cropsPanel.IsVisible, "Folding gives the whole picture back.");
        }
        finally
        {
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-result-preview the window shows the three crops in the place of the picture while the adjustment is open");
    }
}
