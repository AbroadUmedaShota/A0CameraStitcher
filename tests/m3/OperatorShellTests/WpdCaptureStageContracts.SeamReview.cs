using System.IO;
using System.Security.Cryptography;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Xml.Linq;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.Hardware;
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
        Check.True(Near(0, WpdSeamReviewScale.DraggedOffset(10, 0, 90, 500)) && Near(500, WpdSeamReviewScale.DraggedOffset(400, 90, -30, 500)),
            "A drag cannot go past an end.");

        // The window owns no sentence: its sources carry no Japanese text, nor does the crop template it shares with the result screen.
        foreach (var source in new[]
        {
            RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdSeamReviewViewModel.cs"),
            RepositoryFile("src", "m3", "OperatorShell", "WpdSeamReviewWindow.xaml"),
            RepositoryFile("src", "m3", "OperatorShell", "WpdSeamReviewWindow.xaml.cs"),
            RepositoryFile("src", "m3", "OperatorShell", "Themes", "SeamCrops.xaml"),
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
        // The results below are not output when the retake puts them away, so the screen asks once (#451); the person answers yes.
        stage.Confirm = _ => true;
        try
        {
            client.AcceptHello();
            // An Agent that says it has no seam view: asked once, never again, and there is no entrance.
            await stage.ApplyStateAsync(EndedWithRun(root.FullName, "run-111-1", out _));
            Check.True(stage.ResultImage is not null && stage.HasHeldResult, "The checked composite is shown.");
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
        stage.Confirm = _ => true;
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

    // ---- What the window puts on the screen, at every DPI scale ----

    // 100% is one device pixel per picture pixel and 200% is two by two, whatever the DPI scale of the screen, on each axis alone. Basis: design
    // chapter 10 (the picture at its own size) and the development window's zoom commands 100-102 in still_review_main.cpp, which set the zoom
    // to 1, 2 and the fit.
    private static void SeamReviewScaleIsPhysicalPixels()
    {
        var scales = new[] { (1.0, 1.0), (1.25, 1.25), (1.5, 1.5), (1.75, 1.75), (2.0, 2.0), (1.25, 1.5), (1.5, 1.25) };
        foreach (var (dpiX, dpiY) in scales)
        {
            var at = $"at {dpiX} x {dpiY}";
            foreach (var pixels in new[] { 1, 8, 481, 640, 2400, 7360 })
            {
                Check.True(Near(pixels, WpdSeamReviewScale.ToUnits(pixels, dpiX) * dpiX) && Near(pixels, WpdSeamReviewScale.ToUnits(pixels, dpiY) * dpiY),
                    $"{pixels} picture pixels are {pixels} device pixels {at}.");
                // 200% draws twice as many units, so twice as many device pixels, in both directions.
                Check.True(Near(2.0 * pixels, WpdSeamReviewScale.ToUnits(pixels, dpiX) * 2 * dpiX), $"At 200%, {pixels} picture pixels are {2 * pixels} device pixels {at}.");
            }

            // The whole-picture view fits the viewport and never enlarges the picture.
            var fit = WpdSeamReviewScale.FitFactor(2400, 1800, dpiX, dpiY, 1000, 700);
            var fittedWidth = WpdSeamReviewScale.ToUnits(2400, dpiX) * fit;
            var fittedHeight = WpdSeamReviewScale.ToUnits(1800, dpiY) * fit;
            Check.True(fit > 0 && fit < 1 && fittedWidth <= 1000 - WpdSeamReviewScale.FitMargin + 1e-9 &&
                       fittedHeight <= 700 - WpdSeamReviewScale.FitMargin + 1e-9, $"The fitted picture is inside the viewport {at}.");
            Check.True(Near(1000 - WpdSeamReviewScale.FitMargin, fittedWidth) || Near(700 - WpdSeamReviewScale.FitMargin, fittedHeight),
                $"The fitted picture fills the viewport in one direction {at}.");
            Check.True(Near(1, WpdSeamReviewScale.FitFactor(100, 80, dpiX, dpiY, 5000, 4000)), $"A small picture is not enlarged {at}.");
            Check.True(WpdSeamReviewScale.FitFactor(2400, 1800, dpiX, dpiY, 10, 10) > 0, $"A viewport that is smaller than the margin still gives a scale {at}.");

            // The seam point goes to the middle of the viewport, and the view stays inside the picture.
            var middle = WpdSeamReviewScale.CenteredOffset(1200, dpiX, 2, 800, 5000);
            Check.True(Near(WpdSeamReviewScale.ToUnits(1200, dpiX) * 2 - 400, middle) && middle > 0 && middle < 5000,
                $"The point is put in the middle of the viewport {at}.");
            Check.True(Near(0, WpdSeamReviewScale.CenteredOffset(0, dpiX, 1, 800, 5000)) && Near(5000, WpdSeamReviewScale.CenteredOffset(1e6, dpiX, 1, 800, 5000)),
                $"The view does not go past either end {at}.");
            Check.True(Near(0, WpdSeamReviewScale.CenteredOffset(1200, dpiX, 1, 800, 0)), $"A picture that fits has nothing to scroll {at}.");
        }
    }

    // The model refuses what it cannot show, as its own comment says: crops that cannot be cut from the picture on the screen, a number of
    // crops that is not three, an available seam with no point. The entrance stays hidden; no other picture is shown in its place.
    private static void SeamReviewShowsNothingThatCannotBeCut()
    {
        var available = SeamAnswer("seam-view-available");
        var picture = SeamPicture(available.Width, available.Height);
        WpdSeamReviewViewModel? Make(WpdV3SeamView answer) =>
            WpdSeamReviewViewModel.TryCreate(answer, available.RunId, available.JpegSha256, picture);
        WpdV3SeamView WithCrops(IReadOnlyList<WpdV3SeamViewCrop> crops) => available with { Seam = available.Seam with { Crops = crops } };

        Check.True(Make(available) is not null, "The sample is a view that can be shown.");
        var changes = new (string Name, Func<WpdV3SeamViewCrop, WpdV3SeamViewCrop> Change)[]
        {
            ("sticks out on the right", crop => crop with { Left = available.Width - crop.Width + 1 }),
            ("sticks out at the bottom", crop => crop with { Top = available.Height - crop.Height + 1 }),
            ("starts left of the picture", crop => crop with { Left = -1 }),
            ("starts above the picture", crop => crop with { Top = -1 }),
        };
        foreach (var (name, change) in changes)
        {
            for (var index = 0; index < available.Seam.Crops.Count; index++)
            {
                var broken = available.Seam.Crops.ToArray();
                broken[index] = change(broken[index]);
                Check.True(Make(WithCrops(broken)) is null, $"A crop that {name} shows nothing (crop {index}).");
            }
        }

        // The edges themselves are inside the picture: a crop that touches the right and the bottom edge is cut.
        var touching = available.Seam.Crops.ToArray();
        touching[0] = touching[0] with { Left = available.Width - touching[0].Width };
        touching[2] = touching[2] with { Top = available.Height - touching[2].Height };
        Check.True(Make(WithCrops(touching)) is not null, "A crop that ends at the last column and a crop that ends at the last row are cut.");

        Check.True(Make(WithCrops(available.Seam.Crops.Take(2).ToArray())) is null, "Two crops show nothing.");
        Check.True(Make(WithCrops(available.Seam.Crops.Concat(available.Seam.Crops.Take(1)).ToArray())) is null, "Four crops show nothing.");
        Check.True(Make(available with { Seam = available.Seam with { Point = null } }) is null, "An available seam with no point shows nothing.");
    }

    // ---- The seam line over the picture (#351, #418; ADR-0050, the owner's requirements and decisions, item 12) ----

    // The line is the window's own and goes on the screen only. Basis for each rule below: the development review window,
    // still_review_main.cpp, Command (id 130 switches show_seam and nothing else; only ids 130, 131 and the crops button keep the crops),
    // PaintSeam (a pen of one device pixel through (column + 0.5) times the scale) and PaintSeamCrops (the crop's own column, one pixel).
    private static void SeamReviewLineSwitch()
    {
        var available = SeamAnswer("seam-view-available");
        var picture = SeamPicture(available.Width, available.Height);
        var model = WpdSeamReviewViewModel.TryCreate(available, available.RunId, available.JpegSha256, picture)!;
        var labels = available.Labels!;
        var notices = available.Notices!;
        var seen = new List<string?>();
        model.PropertyChanged += (_, e) => seen.Add(e.PropertyName);

        // A window opens without the line, with the Agent's word for showing it.
        model.Reset();
        Check.True(!model.IsSeamLineVisible && model.SeamLineLabel == labels.SeamShow && model.Notice == notices.Initial,
            "The line is not drawn when the window opens.");
        Check.True(model.Crops.All(crop => !crop.IsSeamLineVisible), "No crop carries the line when the window opens.");
        Check.True(model.ToggleSeamLineCommand.CanExecute(null), "The line can be switched when the Agent gives a seam column.");

        // One press shows it, with the Agent's words for the button and the notice; the second hides it.
        model.ToggleSeamLineCommand.Execute(null);
        Check.True(model.IsSeamLineVisible && model.SeamLineLabel == labels.SeamHide && model.Notice == notices.SeamShown,
            "A press shows the line, and the button and the notice say so in the Agent's words.");
        Check.True(model.Crops.All(crop => crop.IsSeamLineVisible), "The line is on every crop as well.");
        Check.True(seen.Contains(nameof(WpdSeamReviewViewModel.IsSeamLineVisible)) || seen.Contains(string.Empty) || seen.Contains(null),
            "The change is announced to the window.");
        model.ToggleSeamLineCommand.Execute(null);
        Check.True(!model.IsSeamLineVisible && model.SeamLineLabel == labels.SeamShow && model.Notice == notices.SeamHidden,
            "A second press hides the line, and the button and the notice say so in the Agent's words.");
        Check.True(model.Crops.All(crop => !crop.IsSeamLineVisible), "No crop keeps the line after it is hidden.");

        // The line is only a line: the scale and the view are kept while it is switched, and it stays while they change.
        model.SetViewport(1000, 700);
        model.TwiceCommand.Execute(null);
        model.ToggleSeamLineCommand.Execute(null);
        Check.True(model.Mode == WpdSeamReviewMode.Twice && model.IsSeamLineVisible, "Switching the line keeps the scale.");
        model.FitCommand.Execute(null);
        model.ActualCommand.Execute(null);
        model.ToSeamCommand.Execute(null);
        Check.True(model.IsSeamLineVisible && model.Mode == WpdSeamReviewMode.Actual, "The line stays on while the scale changes and when going to the seam.");

        // As in the development window, the crops stay when the line is switched, and the line stays when the crops come and go.
        model.ToggleCropsCommand.Execute(null);
        Check.True(model.IsCropsShown && model.IsSeamLineVisible && model.Crops.All(crop => crop.IsSeamLineVisible),
            "The crops open with the line that was on.");
        model.ToggleSeamLineCommand.Execute(null);
        Check.True(model.IsCropsShown && model.Mode == WpdSeamReviewMode.Crops && !model.IsSeamLineVisible && model.Notice == notices.SeamHidden,
            "Hiding the line over the crops keeps the crops.");
        model.ToggleSeamLineCommand.Execute(null);
        Check.True(model.IsCropsShown && model.Mode == WpdSeamReviewMode.Crops && model.IsSeamLineVisible && model.Notice == notices.SeamShown &&
                   model.SeamLineLabel == labels.SeamHide, "Showing the line over the crops keeps the crops.");
        model.ToggleCropsCommand.Execute(null);
        Check.True(!model.IsCropsShown && model.IsSeamLineVisible, "Leaving the crops keeps the line.");

        // A window that is opened again, or a result that changes (the model is made again), starts without the line.
        model.Reset();
        Check.True(!model.IsSeamLineVisible && model.SeamLineLabel == labels.SeamShow && model.Notice == notices.Initial &&
                   model.Crops.All(crop => !crop.IsSeamLineVisible), "Reset puts the line away.");
        var fresh = WpdSeamReviewViewModel.TryCreate(available, available.RunId, available.JpegSha256, picture)!;
        Check.True(!fresh.IsSeamLineVisible, "A model made again has no line.");

        // A seam that cannot be looked at has no line to switch: the command is off, does nothing, and the words stay.
        var unavailable = SeamAnswer("seam-view-unavailable");
        var plain = WpdSeamReviewViewModel.TryCreate(unavailable, unavailable.RunId, unavailable.JpegSha256, picture)!;
        Check.False(plain.ToggleSeamLineCommand.CanExecute(null), "The line command is off without a seam column.");
        plain.ToggleSeamLineCommand.Execute(null);
        Check.True(!plain.IsSeamLineVisible && plain.SeamLineLabel == unavailable.Labels!.SeamShow && plain.Notice == unavailable.Notices!.Initial,
            "An off command shows no line and says nothing.");

        // The button's own words are the Agent's, and the window carries the line only on the screen. The crop's cell is the template the
        // window shares with the result screen (#446): the picture's line is in the window and the crop's line in the template, one each.
        var windowXaml = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "WpdSeamReviewWindow.xaml"));
        var cropXaml = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "Themes", "SeamCrops.xaml"));
        Check.True(windowXaml.Contains("Content=\"{Binding SeamLineLabel}\"", StringComparison.Ordinal) &&
                   windowXaml.Contains("Command=\"{Binding ToggleSeamLineCommand}\"", StringComparison.Ordinal) &&
                   windowXaml.Contains("AutomationProperties.AutomationId=\"SeamReviewSeamLine\"", StringComparison.Ordinal),
            "The button takes its word and its command from the model and has an automation id like the other buttons.");
        Check.True(windowXaml.Contains("ItemTemplate=\"{StaticResource SeamCropCellTemplate}\"", StringComparison.Ordinal) &&
                   windowXaml.Contains("Source=\"Themes/SeamCrops.xaml\"", StringComparison.Ordinal),
            "The window shows the crops through the shared template.");
        foreach (var (literal, inWindow, inCrop) in new[]
        {
            ("Visibility=\"{Binding IsSeamLineVisible, Converter={StaticResource BoolToVisibility}}\"", 1, 1),
            ("Stroke=\"#FF00FF\"", 1, 1),
            ("IsHitTestVisible=\"False\"", 1, 1),
        })
        {
            Check.Equal(inWindow, CountOf(windowXaml, literal));
            Check.Equal(inCrop, CountOf(cropXaml, literal));
        }
        Check.True(windowXaml.Contains("<Grid.LayoutTransform>", StringComparison.Ordinal) &&
                   !windowXaml.Contains("<Image.LayoutTransform>", StringComparison.Ordinal) &&
                   !cropXaml.Contains("LayoutTransform", StringComparison.Ordinal) && !cropXaml.Contains("RenderTransform", StringComparison.Ordinal),
            "The scale is on the layer that holds the picture and the line, so they scale together; a crop has no scale of its own.");
        foreach (var source in new[]
        {
            RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdSeamReviewViewModel.cs"),
            RepositoryFile("src", "m3", "OperatorShell", "WpdSeamReviewWindow.xaml"),
            RepositoryFile("src", "m3", "OperatorShell", "WpdSeamReviewWindow.xaml.cs"),
            RepositoryFile("src", "m3", "OperatorShell", "Themes", "SeamCrops.xaml"),
        })
        {
            var text = File.ReadAllText(source);
            Check.False(text.Contains("RenderTargetBitmap", StringComparison.Ordinal) || text.Contains("BitmapEncoder", StringComparison.Ordinal) ||
                        text.Contains("DrawingVisual", StringComparison.Ordinal),
                $"{Path.GetFileName(source)} makes no picture: the line is drawn on the screen, never into an image.");
        }
    }

    private static int CountOf(string text, string literal)
    {
        var count = 0;
        for (var at = text.IndexOf(literal, StringComparison.Ordinal); at >= 0; at = text.IndexOf(literal, at + literal.Length, StringComparison.Ordinal))
            count++;
        return count;
    }

    // Where the line is: the middle of the Agent's seam column (a crop: the crop's own column), one device pixel wide, at every DPI scale and
    // zoom. The numbers are the Agent's; only the arithmetic of the screen is here.
    private static void SeamReviewLineIsAtThePixelCentre()
    {
        var available = SeamAnswer("seam-view-available");
        var picture = SeamPicture(available.Width, available.Height);
        var model = WpdSeamReviewViewModel.TryCreate(available, available.RunId, available.JpegSha256, picture)!;
        var column = available.Seam.Column;

        // The pure functions, over columns near both edges and the middle and every scale of the screen.
        foreach (var (dpiX, dpiY) in new[] { (1.0, 1.0), (1.25, 1.25), (1.5, 1.5), (1.75, 1.75), (2.0, 2.0), (1.25, 1.5) })
        {
            foreach (var pixelColumn in new[] { 0, 1, 240, column, available.Width - 1 })
            {
                Check.True(Near(pixelColumn + 0.5, WpdSeamReviewScale.SeamLineCenter(pixelColumn, dpiX) * dpiX),
                    $"Column {pixelColumn} is crossed in the middle of its pixel at {dpiX}.");
            }

            foreach (var zoom in new[] { 0.25, 0.4, 1.0, 2.0 })
            {
                Check.True(Near(1, WpdSeamReviewScale.LineThickness(dpiX, zoom) * dpiX * zoom),
                    $"The line is one device pixel wide at {dpiX}, zoom {zoom}.");
            }
        }

        // The model, at 100%, 200% and the fit, on each DPI scale.
        foreach (var dpi in new[] { 1.0, 1.25, 1.5 })
        {
            model.SetDpi(dpi, dpi);
            model.SetViewport(1000, 700);
            foreach (var command in new[] { model.ActualCommand, model.TwiceCommand, model.FitCommand })
            {
                command.Execute(null);
                var at = $"at {dpi}, {model.Mode}";
                // The line's device x in the picture's own pixels is the Agent's column plus a half: the zoom takes both sides to the screen.
                Check.True(Near(column + 0.5, model.SeamLineX * dpi), $"The line crosses the middle of the Agent's seam column {at}.");
                Check.True(Near((column + 0.5) * model.Zoom, model.SeamLineX * dpi * model.Zoom),
                    $"On the screen the line is at the zoomed middle of that pixel {at}.");
                Check.True(Near(1, model.SeamLineThickness * dpi * model.Zoom), $"The line is one device pixel wide {at}.");
                Check.True(model.SeamLineX > 0 && model.SeamLineX < model.ImageWidth, $"The line is inside the picture {at}.");
            }

            for (var index = 0; index < model.Crops.Count; index++)
            {
                var crop = model.Crops[index];
                Check.True(Near(available.Seam.Crops[index].SeamIndex + 0.5, crop.SeamLineX * dpi),
                    $"The line of crop {index} crosses the middle of the crop's own seam column at {dpi}.");
                Check.True(Near(1, crop.SeamLineThickness * dpi), $"The line of crop {index} is one device pixel wide at {dpi}.");
                Check.True(crop.SeamLineX > 0 && crop.SeamLineX < crop.WidthUnits, $"The line of crop {index} is inside the crop at {dpi}.");
            }
        }

        // The thickness follows the fit factor when the viewport changes, so the window is told.
        model.SetDpi(1, 1);
        model.FitCommand.Execute(null);
        var told = new List<string?>();
        model.PropertyChanged += (_, e) => told.Add(e.PropertyName);
        model.SetViewport(800, 500);
        Check.True(told.Contains(nameof(WpdSeamReviewViewModel.SeamLineThickness)), "A new viewport tells the window the line's thickness.");
        Check.True(Near(1, model.SeamLineThickness * model.Zoom), "The fitted line is still one device pixel wide.");

        // The window never works the column out: it is read from the answer.
        var moved = available with { Seam = available.Seam with { Column = column + 7 } };
        var movedModel = WpdSeamReviewViewModel.TryCreate(moved, available.RunId, available.JpegSha256, picture)!;
        Check.True(Near(column + 7.5, movedModel.SeamLineX), "A column the Agent moved moves the line by the same amount.");
    }

    // Where the line is on the picture, stated against the picture and not against the model's own formula. The line crosses the picture at
    // the fraction of its width that is the middle of the Agent's column, so the pixel under it is that column at every DPI scale (also when
    // the two axes differ, where an x taken from the wrong axis shows at once), at 100%, 200% and the fit. A crop is the same: the crop's own
    // column of the crop's own width, and that column is the same column of the picture. The development window's line is not asked here:
    // it is a pen placed with a rounding of its own, and docs/OPERATOR_UI_SPEC.md says where the two differ.
    private static void SeamReviewLineIsAtTheColumnOfThePicture()
    {
        var available = SeamAnswer("seam-view-available");
        var picture = SeamPicture(available.Width, available.Height);
        var scales = new[] { (1.0, 1.0), (1.25, 1.25), (1.5, 1.5), (2.0, 2.0), (1.25, 1.5), (1.5, 1.25) };
        foreach (var column in new[] { 0, 1, available.Seam.Column, available.Width - 1 })
        {
            var answer = available with { Seam = available.Seam with { Column = column } };
            var model = WpdSeamReviewViewModel.TryCreate(answer, answer.RunId, answer.JpegSha256, picture)!;
            foreach (var (dpiX, dpiY) in scales)
            {
                model.SetDpi(dpiX, dpiY);
                model.SetViewport(1000, 700);
                foreach (var command in new[] { model.ActualCommand, model.TwiceCommand, model.FitCommand })
                {
                    command.Execute(null);
                    var at = $"column {column}, scale {dpiX} x {dpiY}, {model.Mode}";
                    Check.True(Near((column + 0.5) / answer.Width, model.SeamLineX / model.ImageWidth),
                        $"The line crosses the picture at the middle of the Agent's column, as a fraction of its width, {at}.");
                    // The device pixels of the picture's own pixel row: pixel c lies from c times the zoom to (c + 1) times the zoom.
                    var deviceX = model.SeamLineX * dpiX * model.Zoom;
                    Check.True((int)Math.Floor(deviceX / model.Zoom) == column, $"The pixel under the line is the Agent's column {at}.");
                }
            }
        }

        // The crops: the crop's own column of the crop's own width, and the column of the picture it cuts out is the Agent's column.
        var cropModel = WpdSeamReviewViewModel.TryCreate(available, available.RunId, available.JpegSha256, picture)!;
        foreach (var (dpiX, dpiY) in scales)
        {
            cropModel.SetDpi(dpiX, dpiY);
            for (var index = 0; index < cropModel.Crops.Count; index++)
            {
                var crop = cropModel.Crops[index];
                var cut = available.Seam.Crops[index];
                var at = $"crop {index}, scale {dpiX} x {dpiY}";
                Check.True(Near((cut.SeamIndex + 0.5) / cut.Width, crop.SeamLineX / crop.WidthUnits),
                    $"The line crosses the crop at the middle of the crop's own column, as a fraction of its width, {at}.");
                Check.True((int)Math.Floor(crop.SeamLineX * dpiX) == cut.SeamIndex, $"The pixel under the line is the crop's own column {at}.");
                Check.Equal(available.Seam.Column, cut.Left + cut.SeamIndex);
            }
        }

        // The structure that carries it: the line is a child of the layer that holds the picture and takes the scale, so a scale moves the
        // picture and the line together, and nothing else scales either of them.
        var window = XDocument.Load(RepositoryFile("src", "m3", "OperatorShell", "WpdSeamReviewWindow.xaml"));
        XNamespace presentation = "http://schemas.microsoft.com/winfx/2006/xaml/presentation";
        XNamespace xaml = "http://schemas.microsoft.com/winfx/2006/xaml";
        var layer = window.Descendants(presentation + "Grid").Single(element => (string?)element.Attribute(xaml + "Name") == "SeamReview_PictureLayer");
        var line = window.Descendants(presentation + "Line").Single(element => (string?)element.Attribute(xaml + "Name") == "SeamReview_Line");
        var layerPicture = window.Descendants(presentation + "Image").Single(element => (string?)element.Attribute(xaml + "Name") == "SeamReview_Picture");
        Check.True(ReferenceEquals(line.Parent, layer) && ReferenceEquals(layerPicture.Parent, layer),
            "The line and the picture are both children of the picture layer.");
        Check.True((string?)layer.Attribute("Width") == "{Binding ImageWidth}" && (string?)layer.Attribute("Height") == "{Binding ImageHeight}",
            "The layer is the size of the picture at 100%.");
        Check.True(layer.Element(presentation + "Grid.LayoutTransform")?.Element(presentation + "ScaleTransform") is { } scale &&
                   (string?)scale.Attribute("ScaleX") == "{Binding Zoom}" && (string?)scale.Attribute("ScaleY") == "{Binding Zoom}",
            "The layer takes the zoom.");
        Check.False(window.Descendants().Any(element => element.Name.LocalName is "Image.LayoutTransform" or "Image.RenderTransform" or
                        "Line.LayoutTransform" or "Line.RenderTransform"),
            "Neither the picture nor the line has a scale of its own.");
        Check.True((string?)line.Attribute("X1") == "{Binding SeamLineX}" && (string?)line.Attribute("X2") == "{Binding SeamLineX}",
            "The line's x is the model's.");
        Check.True(window.Descendants(presentation + "Line").All(element => ReferenceEquals(element, line)),
            "The window's only line of its own is the picture's; the crop's line is in the shared template.");
        var crops = XDocument.Load(RepositoryFile("src", "m3", "OperatorShell", "Themes", "SeamCrops.xaml"));
        var cropTemplate = crops.Descendants(presentation + "DataTemplate")
            .Single(element => (string?)element.Attribute(xaml + "Key") == "SeamCropCellTemplate");
        var cropLine = cropTemplate.Descendants(presentation + "Line").Single();
        Check.True(cropLine.Parent is { } cell && cell.Name == presentation + "Grid" && (string?)cell.Attribute("Width") == "{Binding WidthUnits}" &&
                   cell.Element(presentation + "Grid.LayoutTransform") is null && (string?)cropLine.Attribute("X1") == "{Binding SeamLineX}",
            "The line of a crop is in the grid of the crop's own width, at native size.");
    }

    // The line is on the screen only. A result whose line is shown is exported as the bytes the Agent's record names: the stage hands the
    // model the picture it already holds and exports the verified file, so nothing the window draws can reach either.
    private static async Task SeamReviewLineStaysOffTheExportAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-seam-line-export-");
        var client = new FakeClient();
        var template = SeamAnswer("seam-view-available");
        var picture = SeamPicture(template.Width, template.Height);
        var stage = new WpdCaptureStageViewModel(client, root.FullName, _ => picture);
        try
        {
            client.AcceptHello();
            var shown = new List<WpdSeamReviewViewModel>();
            stage.ShowSeamReview = shown.Add;
            var ended = EndedWithRun(root.FullName, "run-111-5", out var result);
            client.SeamViewAnswer = SeamAnswerFor(template, result);
            await stage.ApplyStateAsync(ended);
            stage.OpenSeamReviewCommand.Execute(null);
            var model = shown.Single();

            // The test never calls Reset itself: what puts the line away when a window is opened again is the stage's own opening.
            Check.True(!model.IsSeamLineVisible, "A window opens without the line.");
            model.ToggleSeamLineCommand.Execute(null);
            Check.True(model.IsSeamLineVisible, "A press shows the line.");
            stage.OpenSeamReviewCommand.Execute(null);
            Check.True(shown.Count == 2 && ReferenceEquals(shown[1], model) && !model.IsSeamLineVisible && model.Mode == WpdSeamReviewMode.Fit,
                "A window opened again for the same result starts without the line.");

            // Line on, then the crops and a scale: the crops are left by the scale and the line stays (the scale never touches it).
            model.ToggleSeamLineCommand.Execute(null);
            model.ToggleCropsCommand.Execute(null);
            model.TwiceCommand.Execute(null);
            Check.True(model.IsSeamLineVisible && model.Mode == WpdSeamReviewMode.Twice, "The line is shown, at 200%, while the result is output and exported.");
            Check.True(ReferenceEquals(model.Image, stage.ResultImage) && ReferenceEquals(model.Image, picture),
                "The line did not replace the picture: the window still holds the one the screen holds.");

            Check.True(model.IsSeamLineVisible, "The line is shown when the result is output.");
            await ((AsyncRelayCommand)stage.OutputCommand).ExecuteAsync(null);
            var destination = Path.Combine(root.FullName, "line-shown-copy.jpg");
            stage.ChooseExportFile = () => destination;
            Check.True(model.IsSeamLineVisible, "The line is shown when the result is exported.");
            await ((AsyncRelayCommand)stage.ExportCommand).ExecuteAsync(null);
            Check.True(File.Exists(destination), "The result is exported while the line is shown.");
            var composite = result.Images.Single(image => image.Role == WpdV3ImageRole.Composite);
            Check.True(string.Equals(Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(destination))), composite.Sha256, StringComparison.OrdinalIgnoreCase),
                "The exported bytes are the verified composite's: the digest the record names, with the line shown.");
            Check.True(model.IsSeamLineVisible, "Exporting does not touch the line.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }
    }

    // ---- The eight shapes of the client the Agent talks through ----

    // A client with none of the three optional parts, and the three parts as default interface members, so that eight small classes make the
    // eight combinations. Every press it takes is counted, and a read of the seam view is counted apart.
    private abstract class ShapeClient : IWpdCameraAgentClientV3
    {
        public WpdV3SeamView? Answer { get; set; }
        public int SeamReads { get; private set; }
        public int PressesTaken { get; private set; }

        public Task<WpdV3Reply<WpdV3SeamView>> ReadSeam()
        {
            SeamReads++;
            return Task.FromResult(Answer is { } answer
                ? WpdV3Reply<WpdV3SeamView>.Accepted(answer)
                : WpdV3Reply<WpdV3SeamView>.Refused(Unsupported()));
        }

        public Task<WpdV3Reply<WpdV3PressResult>> Take(WpdV3Press press)
        {
            PressesTaken++;
            return Task.FromResult(WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult { Press = press, PressId = "test-press" }));
        }

        public static WpdV3Refusal Unsupported() => new()
        {
            ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
            Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
        };

        public IReadOnlyList<string> RegisteredAliases => [];
        public WpdV3HelloResult? AcceptedHello => null;
        public bool IsDistrusted => false;
        public bool IsVersionMismatch => false;
        public Task<WpdV3Reply<WpdV3HelloResult>> HelloAsync(CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3StateResult>> GetStateAsync(CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3PressResult>> PressAsync(WpdV3Press press, CancellationToken cancellationToken = default) => Take(press);
        public Task<WpdV3Reply<WpdV3PressResult>> StepPositionAsync(string cameraAlias, WpdV3StepDirection direction, WpdV3StepSize size,
            int seenSerial, CancellationToken cancellationToken = default) => Take(WpdV3Press.StepPosition);
        public Task<WpdV3Reply<WpdV3PressResult>> CapturePairAsync(int seenSerial, CancellationToken cancellationToken = default) => Take(WpdV3Press.CapturePair);
        public Task<WpdV3Reply<WpdV3PressResult>> FocusAsync(WpdV3Press action, string alias, CancellationToken cancellationToken = default) => Take(action);
        public Task<WpdV3Reply<WpdV3PressResult>> ReturnToAutomaticAsync(int seenSerial, CancellationToken cancellationToken = default) =>
            Take(WpdV3Press.ReturnToAutomatic);
        public Task<WpdV3Reply<WpdV3PressResult>> AutoAdjustAsync(int seenSerial, CancellationToken cancellationToken = default) => Take(WpdV3Press.AutoAdjust);
        public Task<WpdV3Reply<WpdV3PressResult>> ReleaseCameraHoldAsync(int seenHoldSerial, CancellationToken cancellationToken = default) =>
            Take(WpdV3Press.ReleaseCameraHold);
        public Task<WpdV3Reply<WpdV3PressResult>> ApproveCaptureSettingsAsync(int seenSettingsSerial, CancellationToken cancellationToken = default) =>
            Take(WpdV3Press.ApproveCaptureSettings);
        public Task<WpdV3Reply<WpdFrameResult>> GetFrameAsync(string cameraAlias, CancellationToken cancellationToken = default) => throw new NotSupportedException();
        public Task<WpdV3Reply<WpdV3CompositeFrameResult>> GetCompositeFrameAsync(CancellationToken cancellationToken = default) => throw new NotSupportedException();
    }

    private interface IPreparationPart : IWpdRecordingDestinationPreparationClient
    {
        Task<WpdV3Reply<WpdV3RecordingDestinationPreparation>> IWpdRecordingDestinationPreparationClient.ReadRecordingDestinationPreparationAsync(
            CancellationToken cancellationToken) =>
            Task.FromResult(WpdV3Reply<WpdV3RecordingDestinationPreparation>.Refused(ShapeClient.Unsupported()));

        Task<WpdV3Reply<WpdV3PressResult>> IWpdRecordingDestinationPreparationClient.PrepareRecordingDestinationAsync(
            CancellationToken cancellationToken) =>
            ((ShapeClient)this).Take(WpdV3Press.PrepareRecordingDestination);
    }

    private interface ISettingsPart : IWpdCameraSettingsClient
    {
        Task<WpdV3Reply<WpdV3CameraSettings>> IWpdCameraSettingsClient.ReadCameraSettingsAsync(CancellationToken cancellationToken) =>
            Task.FromResult(WpdV3Reply<WpdV3CameraSettings>.Refused(ShapeClient.Unsupported()));

        Task<WpdV3Reply<WpdV3PressResult>> IWpdCameraSettingsClient.CameraSettingsAsync(WpdV3CameraSettingsPress press,
            CancellationToken cancellationToken) =>
            ((ShapeClient)this).Take(WpdV3Press.CameraSettings);
    }

    private interface ISeamPart : IWpdSeamViewClient
    {
        Task<WpdV3Reply<WpdV3SeamView>> IWpdSeamViewClient.ReadSeamViewAsync(CancellationToken cancellationToken) => ((ShapeClient)this).ReadSeam();
    }

    private sealed class ShapeNone : ShapeClient;
    private sealed class ShapeSeam : ShapeClient, ISeamPart;
    private sealed class ShapeSettings : ShapeClient, ISettingsPart;
    private sealed class ShapeSettingsSeam : ShapeClient, ISettingsPart, ISeamPart;
    private sealed class ShapePreparation : ShapeClient, IPreparationPart;
    private sealed class ShapePreparationSeam : ShapeClient, IPreparationPart, ISeamPart;
    private sealed class ShapePreparationSettings : ShapeClient, IPreparationPart, ISettingsPart;
    private sealed class ShapeAll : ShapeClient, IPreparationPart, ISettingsPart, ISeamPart;

    // Whatever optional parts the Agent's client has, the client the lifecycle hands on has the same parts and no others, a read of the seam view
    // reaches the client it wraps as it is and is not a press, and a press is still counted. The seam view in the three shapes that carry it
    // besides other parts is the one that was missed first.
    private static async Task SeamViewClientShapesAsync()
    {
        var answer = SeamAnswer("seam-view-available");
        var shapes = new (bool Preparation, bool Settings, bool SeamView, Func<ShapeClient> Make)[]
        {
            (false, false, false, () => new ShapeNone()),
            (false, false, true, () => new ShapeSeam()),
            (false, true, false, () => new ShapeSettings()),
            (false, true, true, () => new ShapeSettingsSeam()),
            (true, false, false, () => new ShapePreparation()),
            (true, false, true, () => new ShapePreparationSeam()),
            (true, true, false, () => new ShapePreparationSettings()),
            (true, true, true, () => new ShapeAll()),
        };
        Check.Equal(8, shapes.Select(shape => (shape.Preparation, shape.Settings, shape.SeamView)).Distinct().Count());
        foreach (var shape in shapes)
        {
            var named = $"(preparation {shape.Preparation}, settings {shape.Settings}, seam view {shape.SeamView})";
            var inner = shape.Make();
            inner.Answer = answer;
            Check.True((inner is IWpdRecordingDestinationPreparationClient) == shape.Preparation &&
                       (inner is IWpdCameraSettingsClient) == shape.Settings && (inner is IWpdSeamViewClient) == shape.SeamView,
                $"The test client has the parts it is named for {named}.");
            using var process = new FakeProcess();
            var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
            var talk = new WpdAgentTalkV3(_ => inner, new WpdAgentLifecycleOptions(), (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
            var client = talk.CreateClient(run, new UnusedTransport());
            run.Attach(client);

            Check.True((client is IWpdRecordingDestinationPreparationClient) == shape.Preparation, $"The preparation part is kept exactly when it is there {named}.");
            Check.True((client is IWpdCameraSettingsClient) == shape.Settings, $"The settings part is kept exactly when it is there {named}.");
            Check.True((client is IWpdSeamViewClient) == shape.SeamView, $"The seam view part is kept exactly when it is there {named}.");

            if (shape.SeamView)
            {
                var reply = await ((IWpdSeamViewClient)client).ReadSeamViewAsync();
                Check.True(inner.SeamReads == 1 && reply.Succeeded && ReferenceEquals(reply.Value, answer),
                    $"The read reaches the client it wraps once and its answer comes back as it is {named}.");
                Check.True(!run.PressAttempted && inner.PressesTaken == 0, $"Reading the seam view is not a press {named}.");
                inner.Answer = null;
                var refused = await ((IWpdSeamViewClient)client).ReadSeamViewAsync();
                Check.True(inner.SeamReads == 2 && !refused.Succeeded && refused.Value is null &&
                           refused.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                    $"A refusal of the read comes back as it is {named}.");
                Check.True(!run.PressAttempted, $"A refused read is not a press either {named}.");
            }

            var press = await client.CapturePairAsync(1);
            Check.True(press.Succeeded && inner.PressesTaken == 1 && run.PressAttempted && !run.TryBeginEnding(),
                $"A press is still a press, and an Agent that may have taken one is not ended by force {named}.");
            if (shape.SeamView)
            {
                _ = await ((IWpdSeamViewClient)client).ReadSeamViewAsync();
                Check.True(inner.SeamReads == 3 && inner.PressesTaken == 1, $"The seam view can be read after a press and still adds no press {named}.");
            }
        }
    }
}
