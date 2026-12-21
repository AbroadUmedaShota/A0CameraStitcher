using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Shapes;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The sign that the placement is not the calibrated one (#463). While the Agent answers a layout whose calibrated is false, the screen
// shows two things and nothing else: a small dot on the button [並び・向き], and, only while the joined view has no picture, the Agent's line
// in the place of the picture. A joined picture, even one that is a draft, gets nothing above it; the one line below it stays as it was.
// The screen reads three inputs for this: calibrated, whether the line is empty, and whether a picture is shown. It reads no word of any
// sentence, adds no sentence of its own and takes no button away. The sentences below are test data, not the Agent's wording.
internal static partial class WpdCaptureStageContracts
{
    // A line of two sentences, as the Agent may write it: one string, the two sentences apart by a newline or by a space.
    private const string RigMarkFirst = "first-sentence-of-the-placement-line-that-is-written-long-enough-to-wrap-in-the-cell-of-the-joined-picture";
    private const string RigMarkSecond = "second-sentence-of-the-placement-line-that-says-what-was-restored-and-is-also-written-long-enough-to-wrap";

    // The group alone (--wpd-rig-placement-mark). The windows are not resized, so it runs on a screen of any width.
    public static async Task RunRigPlacementMarkAsync() => await RigPlacementMarkAllAsync();

    // The whole group, also called from RunWindowAsync with one line.
    private static async Task RigPlacementMarkAllAsync()
    {
        await RigPlacementMarkStateAsync();
        await RigPlacementMarkWindowAsync();
        RigPlacementMarkSources();
    }

    // A calibrated answer of the Agent: calibrated is true and the line is empty, as the codec requires.
    private static WpdV3RigLayout RigMarkCalibrated(int serial) =>
        RigLayoutOf(serial, "CAM-A", "CAM-B") with { Calibrated = true, Line = string.Empty };

    // The joined picture of the ready state, JoinedWidth by JoinedHeight, put on the stage the way the screen puts it.
    private static async Task RigMarkPutPictureAsync(FakeClient client, WpdCaptureStageViewModel stage)
    {
        var ready = State("state-live-ready");
        var frame = new WpdV3CompositeFrameResult
        {
            FrameNumber = ready.Composite.FrameNumber,
            PlacementSerial = ready.Placement.Serial,
            Width = JoinedWidth,
            Height = JoinedHeight,
            SeamColumn = 100,
            Jpeg = AfJpeg(JoinedWidth, JoinedHeight),
        };
        await stage.ApplyStateAsync(ready, frame);
        await AfPollAsync(client, stage);
    }

    // What the stage says of the mark and of the line in the place of the picture, for one state of the Agent's answer.
    private static void RigMarkExpect(WpdCaptureStageViewModel stage, bool mark, bool placeLine, string line, string named)
    {
        Check.True(stage.IsRigLayoutNotCalibrated == mark, $"The mark is {(mark ? "shown" : "not shown")} {named}.");
        Check.Equal(mark ? line : string.Empty, stage.RigLayoutMarkHelpText);
        Check.True(stage.IsJoinedPlacementLineVisible == placeLine, $"The line in the place of the picture is {(placeLine ? "shown" : "not shown")} {named}.");
        Check.Equal(placeLine ? line : string.Empty, stage.JoinedPlacementLineText);
    }

    // The stage alone: the four cases of the request, and the views and the answers that move them.
    private static async Task RigPlacementMarkStateAsync()
    {
        // Not calibrated, no joined picture: the line is in the place of the picture and the mark shows.
        var draft = RigFixture("rig-layout", "wd-9101");
        Check.False(draft.Calibrated, "The fixture of a layout that is not the calibrated one is not calibrated.");
        Check.True(draft.Line.Length > 0, "It has a line.");
        var client = new RigFake { Layout = draft };
        var (stage, root) = AfStage(client, perCamera: false);
        try
        {
            await AfPollAsync(client, stage);
            Check.True(stage.IsJoinedView && stage.LiveImage is null, "The joined view has no picture.");
            RigMarkExpect(stage, mark: true, placeLine: true, draft.Line, "while the placement is not the calibrated one and there is no joined picture");
            Check.Equal(draft.Line, stage.RigLayoutLine);
            Check.True(stage.IsRigLayoutLineVisible, "The one line below the picture is as it was.");

            // The individual cameras show their own pictures: no line in the place of the joined picture, and the mark stays.
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            RigMarkExpect(stage, mark: true, placeLine: false, draft.Line, "in the view of the individual cameras");
            Check.Equal(draft.Line, stage.RigLayoutLine);
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            RigMarkExpect(stage, mark: true, placeLine: true, draft.Line, "when the joined view is back without a picture");

            // A joined picture, even a draft one: nothing above it. The mark and the one line below stay.
            await RigMarkPutPictureAsync(client, stage);
            Check.True(stage.LiveImage is not null, "The joined picture is on the stage.");
            RigMarkExpect(stage, mark: true, placeLine: false, draft.Line, "while a joined picture is shown");
            Check.Equal(draft.Line, stage.RigLayoutLine);
            Check.True(stage.IsRigLayoutLineVisible, "The one line below the picture stays while a picture is shown.");

            // The Agent calibrates the placement: neither shows, with the picture.
            client.Layout = RigMarkCalibrated(2);
            await AfPollAsync(client, stage);
            RigMarkExpect(stage, mark: false, placeLine: false, string.Empty, "when the Agent says the placement is calibrated (picture shown)");
            Check.False(stage.IsRigLayoutLineVisible, "A calibrated placement has no line below the picture.");

            // The Agent no longer answers the layout (an old Agent, or a read that is refused): neither shows.
            client.Layout = null;
            await AfPollAsync(client, stage);
            Check.False(stage.IsRigLayoutAvailable, "No layout is offered.");
            RigMarkExpect(stage, mark: false, placeLine: false, string.Empty, "without an answer of the layout");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        // The same answers read with no picture on the stage, and how they move with the next answer in both directions.
        var bare = new RigFake { Layout = RigMarkCalibrated(3) };
        var (bareStage, bareRoot) = AfStage(bare, perCamera: false);
        try
        {
            await AfPollAsync(bare, bareStage);
            Check.True(bareStage.IsRigLayoutAvailable && bareStage.LiveImage is null, "The calibrated answer is read and there is no picture.");
            RigMarkExpect(bareStage, mark: false, placeLine: false, string.Empty, "for a calibrated placement without a joined picture");
            bare.Layout = RigLayoutOf(4, "CAM-A", "CAM-B");
            await AfPollAsync(bare, bareStage);
            RigMarkExpect(bareStage, mark: true, placeLine: true, "line-4", "when the next answer is not the calibrated placement");
            bare.Layout = RigMarkCalibrated(5);
            await AfPollAsync(bare, bareStage);
            RigMarkExpect(bareStage, mark: false, placeLine: false, string.Empty, "when the next answer is the calibrated placement again");
        }
        finally
        {
            bareStage.Close();
            bareRoot.Delete(recursive: true);
        }

        // The fixture of a calibrated placement of the Agent reads the same way.
        var fixture = RigFixture("rig-layout-calibrated", "wd-9102");
        Check.True(fixture.Calibrated && fixture.Line.Length == 0, "The fixture of the calibrated placement is calibrated and has no line.");
        var fromFixture = new RigFake { Layout = fixture };
        var (fixtureStage, fixtureRoot) = AfStage(fromFixture, perCamera: false);
        try
        {
            await AfPollAsync(fromFixture, fixtureStage);
            RigMarkExpect(fixtureStage, mark: false, placeLine: false, string.Empty, "for the fixture of the calibrated placement");
        }
        finally
        {
            fixtureStage.Close();
            fixtureRoot.Delete(recursive: true);
        }

        // An Agent that has no layout part at all: the old screen, no mark and no line.
        var old = new FakeClient();
        var (oldStage, oldRoot) = AfStage(old, perCamera: false);
        try
        {
            await AfPollAsync(old, oldStage);
            Check.False(oldStage.IsRigLayoutAvailable, "An Agent without the part offers no layout.");
            RigMarkExpect(oldStage, mark: false, placeLine: false, string.Empty, "for an Agent without the layout part");
        }
        finally
        {
            oldStage.Close();
            oldRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-rig-placement-mark the mark and the line in the place of the picture follow calibrated, the line and the picture, and nothing else");
    }

    // The window: the dot on the button, the line in the place of the picture and how it lies there.
    private static async Task RigPlacementMarkWindowAsync()
    {
        var draft = RigLayoutOf(1, "CAM-A", "CAM-B");
        var client = new RigFake { Layout = draft };
        var (window, stage, _, root) = await FocusWindowAsync(client);
        try
        {
            var canvas = (Grid)window.FindName("RootCanvas");
            var level = (ScrollViewer)window.FindName("WpdCaptureStage_LevelColumn");
            var toggle = LiveGridNamed<ToggleButton>(window, "WpdCaptureStage_RigLayoutPanelToggle");
            var mark = LiveGridNamed<Ellipse>(window, "WpdCaptureStage_RigLayoutNotCalibratedMark");
            var placeLine = Named<TextBlock>(window, "WpdCaptureStage_JoinedPlacementLine");
            var placeholder = Named<TextBlock>(window, "WpdCaptureStage_LivePlaceholder");
            var below = VisualDescendants<TextBlock>(window).Single(text => AutomationProperties.GetAutomationId(text) == "WpdRigLayoutLine");

            Rect BoxOf(FrameworkElement element) =>
                element.TransformToAncestor(canvas).TransformBounds(new Rect(0, 0, element.ActualWidth, element.ActualHeight));

            await AfPollAsync(client, stage);
            window.UpdateLayout();
            Check.True(stage.IsJoinedView && stage.LiveImage is null, "The window shows the joined view without a picture.");

            // The line is in the place of the picture, as the Agent wrote it, named for the screen reader, and left of the column beside it.
            Check.True(placeLine.IsVisible && placeLine.Text == draft.Line, "The Agent's line is in the place of the picture.");
            Check.Equal("WpdJoinedPlacementLine", AutomationProperties.GetAutomationId(placeLine));
            Check.True(placeLine.TextWrapping == TextWrapping.Wrap && placeLine.TextAlignment == TextAlignment.Center, "The line wraps and is centred.");
            Check.True(placeLine.ActualWidth > 0 && placeLine.ActualWidth <= 560.5, "The line does not pass its widest width.");
            var sideBox = BoxOf(level);
            var lineBox = BoxOf(placeLine);
            Check.True(lineBox.Width > 0 && lineBox.Right <= sideBox.Left + 0.5, $"The line is in the cell of the picture, left of the column beside it ({lineBox} and {sideBox}).");
            Check.True(below.IsVisible && below.Text == draft.Line, "The one line below the picture is as it was.");
            Check.True(BoxOf(below).Top >= lineBox.Bottom - 0.5, "The line in the place of the picture is above the line below it.");

            // The dot: shown on the button while the placement is not the calibrated one; the button and its words are as they were.
            Check.True(toggle.IsVisible && mark.IsVisible, "The button and the dot are shown.");
            Check.True(mark.ActualWidth > 0 && mark.ActualHeight > 0, "The dot is a shape that is drawn, so that it does not rely on a colour.");
            Check.True(!mark.IsHitTestVisible, "The dot takes no press from the button.");
            var toggleBox = BoxOf(toggle);
            var markBox = BoxOf(mark);
            Check.True(markBox.Right <= toggleBox.Right + 4 && markBox.Top >= toggleBox.Top - 4 && markBox.Left >= toggleBox.Left, "The dot is at the corner of the button.");
            Check.Equal(draft.Line, AutomationProperties.GetHelpText(toggle));
            Check.True(Equals(toggle.Content, "並び・向き") && Equals(toggle.ToolTip, "左右の入れ替えと、映像の回転を開く") &&
                       AutomationProperties.GetAutomationId(toggle) == "WpdRigLayoutPanelToggle", "The button keeps its words, its tooltip and its name.");

            // The line wraps in the cell whether the two sentences are apart by a newline or by a space, and takes more height than one line.
            var oneLineHeight = placeLine.ActualHeight;
            foreach (var separator in new[] { "\n", " " })
            {
                var two = draft with { Line = RigMarkFirst + separator + RigMarkSecond };
                client.Layout = two;
                await AfPollAsync(client, stage);
                window.UpdateLayout();
                Check.True(placeLine.IsVisible && placeLine.Text == two.Line, "The two sentences are shown as the Agent wrote them.");
                Check.True(placeLine.ActualWidth <= 560.5, "The two sentences do not pass the widest width.");
                Check.True(placeLine.ActualHeight > oneLineHeight, "The two sentences wrap into more lines.");
                lineBox = BoxOf(placeLine);
                Check.True(lineBox.Right <= sideBox.Left + 0.5 && lineBox.Left >= 0, $"The two sentences stay in the cell of the picture ({lineBox}).");
                Check.True(below.IsVisible && below.Text == two.Line && BoxOf(below).Top >= lineBox.Bottom - 0.5,
                    "The line below the picture is the same sentences and is under the one in the place of the picture.");
            }

            client.Layout = draft;
            await AfPollAsync(client, stage);
            window.UpdateLayout();

            // An Agent row in the place of the picture (the wait or the progress): the line is under it, not over it.
            await OnePollAsync(client, stage, State("state-live-starting"));
            window.UpdateLayout();
            Check.True(placeLine.IsVisible, "The line stays while there is no picture and the Agent has a row for the place.");
            if (placeholder.IsVisible)
                Check.True(BoxOf(placeLine).Top >= BoxOf(placeholder).Bottom - 0.5, "The line is under the Agent's row and does not lie over it.");
            Check.Equal(draft.Line, placeLine.Text);

            // The individual cameras: no line in the place of the joined picture; the dot stays.
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            window.UpdateLayout();
            Check.True(!placeLine.IsVisible && mark.IsVisible, "The individual cameras have no line in the place of the joined picture and the dot stays.");
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            await AfPollAsync(client, stage);
            window.UpdateLayout();
            Check.True(placeLine.IsVisible, "The line is back with the joined view.");

            // A joined picture: nothing above it, the dot stays, the line below stays.
            await RigMarkPutPictureAsync(client, stage);
            window.UpdateLayout();
            Check.True(stage.LiveImage is not null, "The joined picture is on the stage.");
            Check.False(placeLine.IsVisible, "Nothing is added above a joined picture.");
            Check.True(mark.IsVisible && below.IsVisible && below.Text == draft.Line, "The dot and the one line below the picture stay.");

            // A calibrated placement: neither the dot nor the line.
            client.Layout = RigMarkCalibrated(2);
            await AfPollAsync(client, stage);
            window.UpdateLayout();
            Check.True(!placeLine.IsVisible && !mark.IsVisible && toggle.IsVisible, "A calibrated placement shows no dot and no line in the place of the picture.");
            Check.Equal(string.Empty, AutomationProperties.GetHelpText(toggle));
            Check.False(below.IsVisible, "A calibrated placement has no line below the picture.");

            // No answer of the layout: neither shows, and the button is gone as it was.
            client.Layout = null;
            await AfPollAsync(client, stage);
            window.UpdateLayout();
            Check.True(!placeLine.IsVisible && !mark.IsVisible && !toggle.IsVisible, "Without an answer of the layout neither the dot nor the line is shown.");
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        // A calibrated placement from the start, with no picture: the place of the picture is empty as it was.
        var calibratedClient = new RigFake { Layout = RigMarkCalibrated(7) };
        var (calibratedWindow, calibratedStage, _, calibratedRoot) = await FocusWindowAsync(calibratedClient);
        try
        {
            await AfPollAsync(calibratedClient, calibratedStage);
            calibratedWindow.UpdateLayout();
            Check.True(calibratedStage.IsJoinedView && calibratedStage.LiveImage is null, "The window shows the joined view without a picture.");
            Check.False(Named<TextBlock>(calibratedWindow, "WpdCaptureStage_JoinedPlacementLine").IsVisible,
                "A calibrated placement has nothing in the place of the picture.");
            Check.False(LiveGridNamed<Ellipse>(calibratedWindow, "WpdCaptureStage_RigLayoutNotCalibratedMark").IsVisible, "A calibrated placement has no dot.");
            Check.True(LiveGridNamed<ToggleButton>(calibratedWindow, "WpdCaptureStage_RigLayoutPanelToggle").IsVisible, "The button is shown as it was.");
        }
        finally
        {
            await FocusWindowDoneAsync(calibratedWindow, calibratedStage, calibratedRoot);
        }

        // An old Agent: neither shows.
        var oldClient = new FakeClient();
        var (oldWindow, oldStage, _, oldRoot) = await FocusWindowAsync(oldClient);
        try
        {
            await AfPollAsync(oldClient, oldStage);
            oldWindow.UpdateLayout();
            Check.False(Named<TextBlock>(oldWindow, "WpdCaptureStage_JoinedPlacementLine").IsVisible, "An Agent without the layout has nothing in the place of the picture.");
            Check.False(LiveGridNamed<Ellipse>(oldWindow, "WpdCaptureStage_RigLayoutNotCalibratedMark").IsVisible, "An Agent without the layout has no dot.");
        }
        finally
        {
            await FocusWindowDoneAsync(oldWindow, oldStage, oldRoot);
        }

        Console.WriteLine("  wpd-rig-placement-mark the dot sits on the button [並び・向き] and the line lies under the Agent's row in the place of the picture, wrapped and inside the cell");
    }

    // The sources: the new elements are bound to the new properties, the old ones keep their markup, and the new code reads no word.
    private static void RigPlacementMarkSources()
    {
        var markup = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"));
        var code = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdCaptureStageViewModel.cs"));
        var view = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdRigLayoutView.cs"));

        Check.True(markup.Contains("Text=\"{Binding JoinedPlacementLineText}\"", StringComparison.Ordinal) &&
                   markup.Contains("Binding IsJoinedPlacementLineVisible", StringComparison.Ordinal),
            "The line in the place of the picture is bound to the stage.");
        Check.True(markup.Contains("Binding IsRigLayoutNotCalibrated", StringComparison.Ordinal) &&
                   markup.Contains("AutomationProperties.HelpText=\"{Binding RigLayoutMarkHelpText}\"", StringComparison.Ordinal),
            "The dot and the help text of the button are bound to the stage.");
        Check.Equal(1, markup.Split("Content=\"並び・向き\"").Length - 1);
        Check.Equal(1, markup.Split("ToolTip=\"左右の入れ替えと、映像の回転を開く\"").Length - 1);
        Check.True(markup.Contains("<TextBlock x:Name=\"WpdCaptureStage_LivePlaceholder\" Text=\"{Binding LivePlaceholderText}\"", StringComparison.Ordinal),
            "The Agent's row in the place of the picture keeps its binding.");

        // The properties that decide it read the three inputs only: calibrated, the line's length, and the picture. No word of a sentence.
        var start = code.IndexOf("public bool IsRigLayoutNotCalibrated", StringComparison.Ordinal);
        var end = code.IndexOf("public string JoinedPlacementLineText", StringComparison.Ordinal);
        Check.True(start >= 0 && end > start, "The properties of the mark are in the stage.");
        end = code.IndexOf('\n', end);
        var region = string.Join('\n', code[start..end].Split('\n').Where(row => !row.TrimStart().StartsWith("///", StringComparison.Ordinal)));
        Check.True(region.All(letter => letter < 128), "The properties of the mark hold no literal sentence.");
        Check.False(new[] { ".Contains(", ".StartsWith(", ".EndsWith(", "Regex", "IndexOf(", "== \"" }.Any(word => region.Contains(word, StringComparison.Ordinal)),
            "The properties of the mark do not read the content of a sentence.");
        Check.True(view.Contains("answer.Calibrated", StringComparison.Ordinal), "The view of the layout carries calibrated from the answer.");
    }
}
