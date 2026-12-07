using System.IO;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The seam review of the capture result (#351, #418). The entrance is shown for the one answer that names the result on the screen,
// and the window shows the answer and the picture the screen already holds. Written against the Agent's own samples
// (fixtures/wpd-camera-agent-v3/seam-view-*); every sentence compared below is read from them, none is typed here.
internal static partial class WpdCaptureStageContracts
{
    private static WpdV3SeamView SeamAnswer(string name) =>
        WpdCameraAgentProtocolV3Codec.DeserializeSeamViewResponse(Fixture(name), "wd-0901").Value!;

    private static BitmapSource SeamPicture(int width, int height)
    {
        var picture = BitmapSource.Create(width, height, 96, 96, PixelFormats.Gray8, null, new byte[width * height], width);
        picture.Freeze();
        return picture;
    }

    private static bool Near(double expected, double actual) => Math.Abs(expected - actual) < 1e-9;

    // The answer made for the composite of a result: its run and digest are the result's own.
    private static WpdV3SeamView SeamAnswerFor(WpdV3SeamView answer, WpdV3CaptureResult result) => answer with
    {
        RunId = result.RunId,
        JpegSha256 = result.Images.Single(image => image.Role == WpdV3ImageRole.Composite).Sha256,
    };

    private static WpdV3StateResult EndedWithRun(string root, string runId, out WpdV3CaptureResult result)
    {
        var state = State("state-capture-composite-warning");
        var ended = WriteEvidence(root, state with
        {
            Capture = state.Capture with { Result = state.Capture.Result! with { RunId = runId } },
        }, out _);
        result = ended.Capture.Result!;
        return ended;
    }

    // The model alone: which answers make it, the scales it puts the picture at, and what each command does.
    private static void SeamReviewModel()
    {
        var available = SeamAnswer("seam-view-available");
        var picture = SeamPicture(available.Width, available.Height);
        var run = available.RunId;
        var digest = available.JpegSha256;

        // The identity check: the run, the digest (in either case) and the size of the picture on the screen.
        Check.True(WpdSeamReviewViewModel.TryCreate(available, run, digest, picture) is not null, "The answer for this result makes the model.");
        Check.True(WpdSeamReviewViewModel.TryCreate(available, run, digest.ToUpperInvariant(), picture) is not null, "The digest has no case.");
        Check.True(WpdSeamReviewViewModel.TryCreate(available, "run-111-9", digest, picture) is null, "Another run's answer shows nothing.");
        Check.True(WpdSeamReviewViewModel.TryCreate(available, run, new string('a', 64), picture) is null, "Another composite's answer shows nothing.");
        Check.True(WpdSeamReviewViewModel.TryCreate(available, run, digest, SeamPicture(available.Width, available.Height - 1)) is null,
            "A picture of another size shows nothing.");
        Check.True(WpdSeamReviewViewModel.TryCreate(SeamAnswer("seam-view-absent"), run, digest, picture) is null, "An absent answer shows nothing.");
        Check.True(WpdSeamReviewViewModel.TryCreate(null, run, digest, picture) is null, "No answer shows nothing.");
        Check.True(WpdSeamReviewViewModel.TryCreate(available with { Labels = null }, run, digest, picture) is null, "An answer without words shows nothing.");

        var model = WpdSeamReviewViewModel.TryCreate(available, run, digest, picture)!;
        Check.Equal(available.Labels!.Open, model.OpenLabel);
        Check.Equal(available.Title, model.Title);
        Check.True(model.Help.SequenceEqual(available.Help) && model.Summary.SequenceEqual(available.Summary) &&
            model.Lines.SequenceEqual(available.Lines), "The words and the numbers are the Agent's, as they came.");
        Check.Equal(available.Notices!.Initial, model.Notice);

        // The line above the picture that comes first is the unconfirmed sentence (ADR-0050 (b)): the same text as the "unconfirmed" row of a
        // capture result that holds a composite. Both are read from the Agent's samples; no sentence is typed here.
        var resultRows = State("state-capture-composite").Capture.Result!.Rows;
        var unconfirmedText = resultRows.Single(row => row.Kind == "unconfirmed").Text;
        Check.True(unconfirmedText.Length > 0 && model.Summary.Count >= 2 && model.Summary[0] == unconfirmedText,
            "The first line above the picture is the sentence the result's unconfirmed row says.");
        Check.True(model.Summary.Skip(1).All(line => line != unconfirmedText), "The sentence is said once.");
        Check.True(File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "WpdSeamReviewWindow.xaml")).Contains("ItemsSource=\"{Binding Summary}\"", StringComparison.Ordinal),
            "The window lists every line of the summary above the picture, in the order the Agent sent them.");
        Check.True(model.SeamAvailable && !model.HasReason && model.Reason.Length == 0, "A seam that can be looked at has no reason.");
        Check.True(ReferenceEquals(picture, model.Image), "The picture is the one the screen holds: it is not decoded or copied again.");
        Check.Equal(3, model.Crops.Count);
        for (var index = 0; index < 3; index++)
        {
            var sent = available.Seam.Crops[index];
            var cut = (BitmapSource)model.Crops[index].Image;
            Check.True(cut.PixelWidth == sent.Width && cut.PixelHeight == sent.Height, "A crop is cut by the rectangle it was given.");
            Check.Equal(sent.Label, model.Crops[index].Label);
            Check.Equal(sent.SeamIndex, model.Crops[index].SeamIndex);
        }

        // Scale: one picture pixel is one device pixel at 100% whatever the DPI scale, and exactly two at 200%.
        foreach (var dpi in new[] { 1.0, 1.25, 1.5 })
        {
            model.SetDpi(dpi, dpi);
            model.ActualCommand.Execute(null);
            Check.True(Near(available.Width, model.ImageWidth * dpi * model.Zoom) && Near(available.Height, model.ImageHeight * dpi * model.Zoom),
                $"100% draws one device pixel per picture pixel at {dpi}.");
            Check.Equal(BitmapScalingMode.NearestNeighbor, model.ScalingMode);
            model.TwiceCommand.Execute(null);
            Check.True(Near(2.0 * available.Width, model.ImageWidth * dpi * model.Zoom), $"200% draws two device pixels per picture pixel at {dpi}.");
            Check.Equal(BitmapScalingMode.NearestNeighbor, model.ScalingMode);
            Check.True(Near(available.Seam.Crops[0].Width, model.Crops[0].WidthUnits * dpi), $"A crop is drawn at native size at {dpi}.");
            Check.True(Near(available.Cell.Gap, model.Crops[1].CellMargin.Left * dpi) && model.Crops[0].CellMargin.Left == 0,
                $"The gap between cells is the Agent's, in picture pixels, at {dpi}.");
        }

        model.SetDpi(1, 1);
        model.SetDpi(double.NaN, 0);
        Check.True(Near(available.Width, model.ImageWidth), "A DPI scale that is not a positive number is ignored.");
        model.SetViewport(1000, 700);
        model.FitCommand.Execute(null);
        var fit = Math.Min((1000 - WpdSeamReviewScale.FitMargin) / available.Width, (700 - WpdSeamReviewScale.FitMargin) / available.Height);
        Check.True(Near(fit, model.Zoom) && fit < 1, "The whole picture is shrunk to fit and never enlarged.");
        Check.Equal(BitmapScalingMode.HighQuality, model.ScalingMode);

        // "To the seam" centres on the Agent's point at the scale in use and never changes the scale; the crops are left.
        // Basis: still_review_main.cpp, Command, lines 1069-1077 (id 103 calls LeaveSeamCrops, then sets the centre and constrains;
        // only ids 100-102 set the zoom).
        var centred = 0;
        model.CenterRequested += (_, _) => centred++;
        var fitZoom = model.Zoom;
        model.ToSeamCommand.Execute(null);
        Check.True(model.Mode == WpdSeamReviewMode.Fit && Near(fitZoom, model.Zoom), "To the seam keeps the whole-picture view as it is.");
        Check.Equal(1, centred);
        Check.True(Near(0, model.CenteredOffsets(1000, 700, 0, 0)!.Value.Horizontal) &&
                   Near(0, model.CenteredOffsets(1000, 700, 0, 0)!.Value.Vertical),
            "A picture that fits has nothing to scroll.");

        model.ActualCommand.Execute(null);
        model.ToSeamCommand.Execute(null);
        Check.True(model.Mode == WpdSeamReviewMode.Actual && Near(1, model.Zoom), "To the seam keeps 100%.");
        Check.Equal(2, centred);
        var offsets = model.CenteredOffsets(1000, 700, 1400, 1100)!.Value;
        Check.True(Near(available.Seam.Point!.X - 500, offsets.Horizontal) && Near(available.Seam.Point.Y - 350, offsets.Vertical),
            "The seam point is put in the middle of the viewport.");

        model.TwiceCommand.Execute(null);
        model.ToSeamCommand.Execute(null);
        Check.True(model.Mode == WpdSeamReviewMode.Twice && Near(2, model.Zoom), "To the seam keeps 200%.");
        offsets = model.CenteredOffsets(1000, 700, 3000, 2500)!.Value;
        Check.True(Near(available.Seam.Point.X * 2 - 500, offsets.Horizontal) && Near(available.Seam.Point.Y * 2 - 350, offsets.Vertical),
            "At 200% the point is centred at the doubled scale.");

        model.ActualCommand.Execute(null);
        model.ToggleCropsCommand.Execute(null);
        model.ToSeamCommand.Execute(null);
        Check.True(!model.IsCropsShown && model.Mode == WpdSeamReviewMode.Actual && model.Notice == available.Notices!.CropsBack,
            "To the seam leaves the crops for the scale left and keeps that scale.");

        model.ToggleCropsCommand.Execute(null);
        Check.True(model.IsCropsShown && model.Mode == WpdSeamReviewMode.Crops && !model.IsPictureShown, "The crops replace the picture.");
        Check.Equal(available.Labels!.CropsBack, model.CropsLabel);
        Check.Equal(available.Notices!.CropsShown, model.Notice);
        model.TwiceCommand.Execute(null);
        Check.True(!model.IsCropsShown && model.Mode == WpdSeamReviewMode.Twice, "Another scale leaves the crops.");
        Check.Equal(available.Notices!.CropsBack, model.Notice);
        model.ToggleCropsCommand.Execute(null);
        model.ToggleCropsCommand.Execute(null);
        Check.True(model.Mode == WpdSeamReviewMode.Twice && model.CropsLabel == available.Labels!.Crops, "The way back returns to the scale left.");
        model.Reset();
        Check.True(model.Mode == WpdSeamReviewMode.Fit && model.Notice == available.Notices!.Initial, "A window opens whole, with the first notice.");

        // A seam that cannot be looked at: the window opens, the scales work, and the seam commands are off with the Agent's reason.
        var unavailable = SeamAnswer("seam-view-unavailable");
        var plain = WpdSeamReviewViewModel.TryCreate(unavailable, unavailable.RunId, unavailable.JpegSha256, picture)!;
        Check.True(!plain.SeamAvailable && plain.HasReason && plain.Reason == unavailable.Seam.Reason && plain.Crops.Count == 0,
            "The reason is the Agent's and there are no crops.");
        Check.True(plain.Summary.Count >= 2 && plain.Summary[0] == unconfirmedText,
            "A window that cannot show the seam says the unconfirmed sentence first as well.");
        Check.False(plain.ToSeamCommand.CanExecute(null) || plain.ToggleCropsCommand.CanExecute(null), "The seam commands are off.");
        Check.True(plain.FitCommand.CanExecute(null) && plain.ActualCommand.CanExecute(null) && plain.TwiceCommand.CanExecute(null),
            "The scales are on.");
        plain.ToSeamCommand.Execute(null);
        plain.ToggleCropsCommand.Execute(null);
        Check.True(plain.Mode == WpdSeamReviewMode.Fit && plain.CenteredOffsets(1000, 700, 1400, 1100) is null, "An off command does nothing.");

        // The drag keeps the view inside the picture.
        Check.True(Near(70, WpdSeamReviewScale.DraggedOffset(100, 50, 80, 500)), "Dragging the picture right moves the view left.");
        Check.True(Near(0, WpdSeamReviewScale.DraggedOffset(10, 0, 90, 500)) && Near(500, WpdSeamReviewScale.DraggedOffset(400, 90, 0, 500)),
            "A drag cannot go past an end.");

        // The window owns no sentence: its sources carry no Japanese text.
        foreach (var source in new[]
        {
            RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdSeamReviewViewModel.cs"),
            RepositoryFile("src", "m3", "OperatorShell", "WpdSeamReviewWindow.xaml"),
            RepositoryFile("src", "m3", "OperatorShell", "WpdSeamReviewWindow.xaml.cs"),
        })
        {
            Check.False(File.ReadAllText(source).Any(character => character >= '　'), $"{Path.GetFileName(source)} carries no sentence of its own.");
        }
    }

    // The stage: the answer is asked for once for a result, and the entrance is shown for the answer that names it.
    private static async Task SeamReviewEntranceAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-seam-review-");
        var client = new FakeClient();
        var template = SeamAnswer("seam-view-available");
        var picture = SeamPicture(template.Width, template.Height);
        var stage = new WpdCaptureStageViewModel(client, root.FullName, _ => picture);
        try
        {
            client.AcceptHello();
            // An Agent that says it has no seam view: asked once, never again, and there is no entrance.
            await stage.ApplyStateAsync(EndedWithRun(root.FullName, "run-111-1", out _));
            Check.True(stage.ResultImage is not null && stage.IsResultVisible, "The checked composite is shown.");
            Check.Equal(1, client.SeamViewReads);
            Check.False(stage.HasSeamReview, "An Agent without the operation has no entrance.");
            stage.RetakeCommand.Execute(null);
            await stage.ApplyStateAsync(EndedWithRun(root.FullName, "run-111-2", out _));
            Check.Equal(1, client.SeamViewReads);
            Check.False(stage.HasSeamReview, "An Agent that said it has none is not asked again.");
            stage.RetakeCommand.Execute(null);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        // An Agent that has it.
        root = Directory.CreateTempSubdirectory("a0-wpd-seam-review-");
        client = new FakeClient();
        stage = new WpdCaptureStageViewModel(client, root.FullName, _ => picture);
        try
        {
            client.AcceptHello();
            var shown = new List<WpdSeamReviewViewModel>();

            // The answer that names the result: the entrance is shown, with the Agent's words.
            var ended = EndedWithRun(root.FullName, "run-111-3", out var result);
            client.SeamViewAnswer = SeamAnswerFor(template, result);
            await stage.ApplyStateAsync(ended);
            Check.Equal(1, client.SeamViewReads);
            Check.True(stage.HasSeamReview && stage.SeamReviewLabel == template.Labels!.Open, "The entrance is shown, in the Agent's words.");
            Check.False(stage.OpenSeamReviewCommand.CanExecute(null), "Without a window to open it, nothing opens.");
            stage.ShowSeamReview = shown.Add;
            Check.True(stage.OpenSeamReviewCommand.CanExecute(null), "The entrance can be pressed.");
            stage.OpenSeamReviewCommand.Execute(null);
            Check.True(shown.Count == 1 && shown[0].Title == template.Title && ReferenceEquals(shown[0].Image, stage.ResultImage),
                "The window gets the answer and the picture of the result screen.");
            await stage.ApplyStateAsync(ended);
            Check.Equal(1, client.SeamViewReads);

            // A retake clears the answer.
            stage.RetakeCommand.Execute(null);
            Check.False(stage.HasSeamReview || stage.OpenSeamReviewCommand.CanExecute(null), "A retake clears the entrance.");

            // The next result is asked about again, and an answer that names the old one shows nothing.
            await stage.ApplyStateAsync(EndedWithRun(root.FullName, "run-111-4", out _));
            Check.Equal(2, client.SeamViewReads);
            Check.False(stage.HasSeamReview, "The answer of an earlier result is not shown for this one.");
            stage.RetakeCommand.Execute(null);

            // Not present, another digest or another size: no entrance.
            var wrong = new (Func<WpdV3CaptureResult, WpdV3SeamView> Make, string Why)[]
            {
                (_ => SeamAnswer("seam-view-absent"), "present is false"),
                (own => SeamAnswerFor(template, own) with { JpegSha256 = new string('b', 64) }, "the digest is another"),
                (own => SeamAnswerFor(template, own) with { Height = template.Height - 1 }, "the size is another"),
            };
            for (var index = 0; index < wrong.Length; index++)
            {
                var wrongEnded = EndedWithRun(root.FullName, $"run-111-1{index}", out var own);
                client.SeamViewAnswer = wrong[index].Make(own);
                await stage.ApplyStateAsync(wrongEnded);
                Check.False(stage.HasSeamReview, $"No entrance when {wrong[index].Why}.");
                stage.RetakeCommand.Execute(null);
            }

            // An answer that could not be read leaves the entrance hidden and is not asked again for the same result.
            var reads = client.SeamViewReads;
            client.SeamViewReplyOverride = () => Task.FromException<WpdV3Reply<WpdV3SeamView>>(new IOException("a message that must not be shown"));
            await stage.ApplyStateAsync(EndedWithRun(root.FullName, "run-111-20", out _));
            Check.True(!stage.HasSeamReview && client.SeamViewReads == reads + 1, "A read that failed is not an entrance and is not repeated.");
            stage.RetakeCommand.Execute(null);
            client.SeamViewReplyOverride = null;

            // The next result with a matching answer shows it again.
            var last = EndedWithRun(root.FullName, "run-111-21", out var lastResult);
            client.SeamViewAnswer = SeamAnswerFor(template, lastResult);
            await stage.ApplyStateAsync(last);
            Check.True(stage.HasSeamReview, "A matching answer shows the entrance.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }
    }
}
