using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The window side of the review fixes of the capture screen (#453): the close button asks at the window and not only at the stage, the stage's
// notice is shown under the buttons of the result while a result is on the screen (and in its old place otherwise, never in both), the Agent's
// progress row takes the place of the joined picture while a capture runs, and the buttons that decide a calibration are in view without
// scrolling, the settings area has its own way to the calibration page, the parts of the simulated setup page are hidden where the capture
// screen is the screen, and the save window of the export does not ask whether to replace a file. Every window is off screen and runs on a
// fake Agent; nothing here presses a real camera.
internal static partial class WpdCaptureStageContracts
{
    // The whole group, called from RunWindowAsync with one line.
    private static async Task ReviewWindowAllAsync()
    {
        await ReviewWindowCloseAsksOnceAtTheWindowAsync();
        await ReviewWindowNoticeSitsUnderTheOutputAsync();
        await ReviewWindowLivePlaceholderAsync();
        await ReviewWindowCalibrationChoicesNeedNoScrollAsync();
        await ReviewWindowSettingsCalibrationAsync();
        await ReviewWindowHidesTheSimulatedPartsAsync();
        ReviewWindowExportDoesNotAskToOverwrite();
        await ReviewTextsAllAsync();
    }

    // The window's close button goes through the window's own closing handler, which asks once for each try while a result that was not
    // output is on the screen. Going back keeps the window open, enabled and visible, and sends nothing; a yes lets the close go on.
    private static async Task ReviewWindowCloseAsksOnceAtTheWindowAsync()
    {
        var client = new FakeClient();
        var (window, stage, _, root) = await FocusWindowAsync(client);
        var closed = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        window.Closed += (_, _) => closed.TrySetResult();
        var asked = new List<WpdV3Confirm>();
        var answer = false;
        // Replaces the answer that the window helper put before the window was made. The window only sets its own when none is set.
        stage.Confirm = confirm =>
        {
            asked.Add(confirm);
            return answer;
        };
        try
        {
            await stage.ApplyStateAsync(EndedWithRun(root.FullName, "run-111-5", out _));
            window.UpdateLayout();
            Check.True(stage.IsResultPanelVisible && stage.HasUnoutputResult, "A result that was not output is on the screen.");
            Check.Equal(0, asked.Count);

            window.Close();
            await OneSettleAsync();
            Check.Equal(1, asked.Count);
            Check.True(asked[0] == WpdCaptureStageViewModel.CloseConfirmation, "The close of the window asks with its own sentence.");
            Check.True(!closed.Task.IsCompleted && window.IsVisible && window.IsEnabled,
                "Going back keeps the window open, shown and enabled.");
            Check.True(stage.IsResultPanelVisible && client.Calls.Count == 0, "Going back leaves the result on the screen and sends nothing.");

            // Each try asks again: a no is not remembered.
            window.Close();
            await OneSettleAsync();
            Check.Equal(2, asked.Count);
            Check.True(!closed.Task.IsCompleted && window.IsVisible && window.IsEnabled, "Going back a second time keeps the window open as well.");

            // A yes lets the close go on to the shutdown, and the window ends by itself. It asked once more for this try, and not again after.
            answer = true;
            window.Close();
            await FocusWithinAsync(closed.Task, "A yes closes the window.");
            Check.Equal(3, asked.Count);
        }
        finally
        {
            if (!closed.Task.IsCompleted)
            {
                answer = true;
                window.Close();
                await OneSettleAsync();
            }

            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-capture-screen the close button asks at the window, once for each try, and going back keeps the window");
    }

    // A sentence that sits in a visible text block, counted over the whole window.
    private static int ReviewWindowVisibleCopies(MainWindow window, string sentence) =>
        VisualDescendants<TextBlock>(window).Count(text => text.IsVisible && text.Text == sentence);

    // The notice (the sentence of an output, an export or a refused press) is in one place at a time: under the buttons of the result while a
    // result is on the screen, and at the bottom of the controls when there is none.
    private static async Task ReviewWindowNoticeSitsUnderTheOutputAsync()
    {
        var client = new FakeClient();
        var (window, stage, _, root) = await FocusWindowAsync(client);
        try
        {
            var canvas = (Grid)window.FindName("RootCanvas");
            var inResult = Named<TextBlock>(window, "WpdCaptureStage_ResultNotice");
            var below = Named<TextBlock>(window, "WpdCaptureStage_Notice");

            // A result without a notice: neither line takes room.
            stage.ExportNaming.Clock = () => OutputClock;
            await stage.ApplyStateAsync(EndedWithRun(root.FullName, "run-111-5", out _));
            window.UpdateLayout();
            Check.True(stage.IsResultPanelVisible && stage.Notice.Length == 0, "A result is on the screen and there is nothing to say.");
            Check.True(!inResult.IsVisible && !below.IsVisible, "Without a notice neither of the two lines is shown.");

            // The output button without a folder says why nothing was written. The folder is not chosen in a stage on a temporary root, so
            // nothing is written; the check is here so that a stage that has a folder never writes a file from this test.
            Check.True(stage.ExportNaming.Folder is null, "No folder is chosen, so the output press writes nothing.");
            Check.True(stage.OutputCommand.CanExecute(null), "The result is offered for output.");
            await ((AsyncRelayCommand)stage.OutputCommand).ExecuteAsync(null);
            window.UpdateLayout();
            var notice = stage.Notice;
            Check.True(notice.Length > 0 && stage.IsResultPanelVisible && stage.ShowNoticeInResult && !stage.ShowNoticeBelow,
                "The press leaves a notice while the result is still on the screen.");
            Check.True(inResult.IsVisible && inResult.Text == notice, "The notice is shown under the buttons of the result.");
            Check.True(!below.IsVisible, "The line at the bottom of the controls is not shown at the same time.");
            Check.Equal(1, ReviewWindowVisibleCopies(window, notice));

            var output = VisualDescendants<Button>(window).First(button =>
                button.IsVisible && ReferenceEquals(button.Command, stage.OutputCommand) && Equals(button.Content, "出力する"));
            var outputBox = output.TransformToAncestor(canvas).TransformBounds(new Rect(0, 0, output.ActualWidth, output.ActualHeight));
            var noticeBox = inResult.TransformToAncestor(canvas).TransformBounds(new Rect(0, 0, inResult.ActualWidth, inResult.ActualHeight));
            Check.True(ReferenceEquals(AncestorOf<StackPanel>(output), AncestorOf<StackPanel>(inResult)) && noticeBox.Top >= outputBox.Bottom - 0.5,
                $"The notice is in the panel of the output button and under it ({noticeBox} under {outputBox}).");
            Check.True(RightColumnShownWithoutScrolling(canvas, inResult),
                $"The notice is in view without scrolling ({RightColumnWhereIs(canvas, inResult)}).");

            // With no result on the screen the notice is in its old place, at the bottom of the controls.
            stage.RetakeCommand.Execute(null);
            await OneSettleAsync();
            Check.False(stage.IsResultPanelVisible, "The result was put away.");
            var ready = State("state-live-ready");
            await stage.ApplyStateAsync(ready);
            client.StopLiveRefused = true;
            Check.True(stage.LiveCommand.CanExecute(null), "The live button is offered while the cameras are live.");
            await ((AsyncRelayCommand)stage.LiveCommand).ExecuteAsync(null);
            window.UpdateLayout();
            var refused = stage.Notice;
            Check.True(refused.Length > 0 && !stage.IsResultPanelVisible && stage.ShowNoticeBelow && !stage.ShowNoticeInResult,
                "A refused press leaves a notice while no result is on the screen.");
            Check.True(below.IsVisible && below.Text == refused, "The notice is shown at the bottom of the controls.");
            Check.True(!inResult.IsVisible, "The line of the result is not shown at the same time.");
            Check.Equal(1, ReviewWindowVisibleCopies(window, refused));
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine("  wpd-capture-screen the notice is under the output buttons while a result is shown and at the bottom otherwise, never twice");
    }

    // While a capture runs the joined picture is gone and its place says what the Agent says it is doing. The cell of the picture keeps its
    // width, and the line is not drawn over the right column.
    private static async Task ReviewWindowLivePlaceholderAsync()
    {
        var client = new FakeClient();
        var (window, stage, _, root) = await FocusWindowAsync(client);
        try
        {
            var canvas = (Grid)window.FindName("RootCanvas");
            var level = (ScrollViewer)window.FindName("WpdCaptureStage_LevelColumn");
            var pictureGrid = (Grid)level.Parent;
            var placeholder = Named<TextBlock>(window, "WpdCaptureStage_LivePlaceholder");

            var ready = State("state-live-ready");
            await stage.ApplyStateAsync(ready);
            window.UpdateLayout();
            Check.True(!stage.HasLivePlaceholder && !placeholder.IsVisible, "While no capture runs there is nothing in the place of the picture.");
            var cellBefore = pictureGrid.ColumnDefinitions[0].ActualWidth;
            var sideBefore = pictureGrid.ColumnDefinitions[1].ActualWidth;
            Check.True(cellBefore > 0 && sideBefore > 0, "The cell of the picture and the column beside it have a width to compare.");

            // The Agent's progress row of a capture that is composing is the sentence.
            var composing = State("state-capture-composing");
            var progress = composing.Capture.Rows.First(row => row.Kind == "progress").Text;
            Check.True(progress.Length > 0, "The state of a capture in progress has a progress row.");
            await stage.ApplyStateAsync(composing);
            window.UpdateLayout();
            Check.True(stage.HasLivePlaceholder && placeholder.IsVisible, "While a capture runs the progress line is shown.");
            Check.Equal(progress, placeholder.Text);
            Check.Equal(progress, stage.LivePlaceholderText);
            var box = placeholder.TransformToAncestor(canvas).TransformBounds(new Rect(0, 0, placeholder.ActualWidth, placeholder.ActualHeight));
            var sideBox = level.TransformToAncestor(canvas).TransformBounds(new Rect(0, 0, level.ActualWidth, level.ActualHeight));
            Check.True(box.Width > 0 && box.Right <= sideBox.Left + 0.5, $"The line is in the cell of the picture, left of the column beside it ({box} and {sideBox}).");
            Check.True(Math.Abs(pictureGrid.ColumnDefinitions[0].ActualWidth - cellBefore) < 0.5 &&
                    Math.Abs(pictureGrid.ColumnDefinitions[1].ActualWidth - sideBefore) < 0.5,
                $"The cell of the picture and the column beside it keep their widths (cell {pictureGrid.ColumnDefinitions[0].ActualWidth} and {cellBefore}).");

            // An Agent that gives no progress row: the sentence is the screen's own for the state, and it is still shown.
            var withoutRow = composing with { Capture = composing.Capture with { Rows = [] } };
            await stage.ApplyStateAsync(withoutRow);
            window.UpdateLayout();
            Check.True(stage.LivePlaceholderText.Length > 0 && placeholder.IsVisible && placeholder.Text == stage.LivePlaceholderText,
                "Without a progress row the screen's own sentence for the state is shown.");

            // The individual cameras have their own pictures: no line there.
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            window.UpdateLayout();
            Check.True(!stage.HasLivePlaceholder && !placeholder.IsVisible, "The individual cameras show no line in the place of the joined picture.");
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;

            // The capture has ended and the cameras are live again: the place is empty.
            await stage.ApplyStateAsync(ready);
            window.UpdateLayout();
            Check.True(!stage.HasLivePlaceholder && !placeholder.IsVisible, "After the capture the line is gone.");
            Check.True(Math.Abs(pictureGrid.ColumnDefinitions[0].ActualWidth - cellBefore) < 0.5, "The cell of the picture is as wide as it was.");
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine("  wpd-capture-screen the progress row takes the place of the joined picture during a capture and changes no width");
    }

    // The buttons that decide a calibration (use it, shoot again, leave) are in view in the action column as soon as the flow shows its
    // result, without scrolling it. The check does not use Reach, which brings the button into view by scrolling and so cannot tell.
    // The answer has no pictures of the outcome (they need files that match the Agent's digests), so the height of the real sample and crops
    // is not in this window: the check is that nothing above the buttons already pushes them out of the view.
    private static async Task ReviewWindowCalibrationChoicesNeedNoScrollAsync()
    {
        var client = new CalibratingFake();
        var (window, stage, _, root) = await FocusWindowAsync(client);
        try
        {
            var canvas = (Grid)window.FindName("RootCanvas");
            var idle = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Idle, 1, chip: "chip-text",
                choices: [WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.Open)]);
            var decide = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Result, 2, outcome: WpdCalibrationContracts.Outcome(),
                choices:
                [
                    WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.Use),
                    WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.Retake),
                    WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.Quit, safe: true),
                ]);
            client.Current = idle;
            client.States.Enqueue(State("state-initial"));
            await stage.PollOnceAsync();
            window.UpdateLayout();
            Check.True(stage.Calibration.IsSupported, "The Agent has the calibration.");

            client.AfterRecalibration = _ => client.Current = decide;
            stage.Calibration.PressCommand.Execute(WpdV3RecalibrationAction.Open);
            await OneSettleAsync();
            window.UpdateLayout();
            Check.True(stage.Calibration.IsActive, "The flow is open and shows the Agent's choices.");

            foreach (var action in new[] { WpdV3RecalibrationAction.Use, WpdV3RecalibrationAction.Retake, WpdV3RecalibrationAction.Quit })
            {
                var id = "WpdCalibration" + action;
                var button = VisualDescendants<Button>(window).Single(candidate =>
                    AutomationProperties.GetAutomationId(candidate) == id && candidate.IsVisible);
                var scroll = NearestScroll(button);
                var offset = scroll.VerticalOffset;
                Check.True(RightColumnShownWithoutScrolling(canvas, button),
                    $"{id} is in view without scrolling ({RightColumnWhereIs(canvas, button)}).");
                Check.True(scroll.VerticalOffset == offset, $"{id} was checked without moving the area that scrolls.");
            }
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine("  wpd-capture-screen the buttons that decide a calibration are in view without scrolling");
    }

    // The settings area has its own button to the setup and calibration page, with the label of the button of the result. It opens the page
    // and sends nothing. An Agent without the calibration has no such button.
    private static async Task ReviewWindowSettingsCalibrationAsync()
    {
        var client = new CalibratingFake();
        var (window, stage, _, root) = await FocusWindowAsync(client);
        try
        {
            var shell = (OperatorShellViewModel)window.DataContext;
            client.Current = WpdCalibrationContracts.Make(WpdV3CalibrationPhase.Idle, 1, chip: "chip-text",
                choices: [WpdCalibrationContracts.Choice(WpdV3RecalibrationAction.Open)]);
            await stage.ApplyStateAsync(State("state-initial"));
            client.States.Enqueue(State("state-initial"));
            await stage.PollOnceAsync();
            Check.True(stage.Calibration.IsSupported, "The Agent has the calibration.");

            window.UpdateLayout();
            Check.False(VisualDescendants<Button>(window).Any(button => button.IsVisible &&
                    AutomationProperties.GetAutomationId(button) == "WpdCalibrationFromSettings"),
                "While the settings area is closed there is no way to the calibration from it.");

            stage.OpenSettingsCommand.Execute(null);
            window.UpdateLayout();
            Check.True(stage.IsSettingsVisible, "The settings area is open.");
            var entry = Named<Button>(window, "WpdCaptureStage_SettingsCalibration");
            Check.True(entry.IsVisible && Equals(entry.Content, "校正") && AutomationProperties.GetAutomationId(entry) == "WpdCalibrationFromSettings",
                "The settings area shows the button with the label of the result's calibration button.");
            Check.True(ReferenceEquals(entry.Command, stage.OpenCalibrationPageCommand) && entry.Command.CanExecute(null),
                "The button can be pressed.");
            Check.Equal("Dashboard", shell.SelectedPage);

            var calls = client.Calls.Count;
            entry.Command.Execute(null);
            window.UpdateLayout();
            Check.Equal("Setup", shell.SelectedPage);
            Check.True(client.Calls.Count == calls && client.Recalibrations.Count == 0 && client.SettingsPresses.Count == 0,
                "Opening the page presses nothing at the Agent.");
            Check.True(stage.IsSettingsVisible, "The settings area stays as it was behind the page.");
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        var plainClient = new FakeClient();
        (window, stage, _, root) = await FocusWindowAsync(plainClient);
        try
        {
            await stage.ApplyStateAsync(State("state-initial"));
            plainClient.States.Enqueue(State("state-initial"));
            await stage.PollOnceAsync();
            Check.False(stage.Calibration.IsSupported, "This Agent has no calibration.");
            stage.OpenSettingsCommand.Execute(null);
            window.UpdateLayout();
            var entry = Named<Button>(window, "WpdCaptureStage_SettingsCalibration");
            Check.True(stage.IsSettingsVisible && !entry.IsVisible && !stage.ShowCalibrationPageButton && !stage.OpenCalibrationPageCommand.CanExecute(null),
                "An Agent without the calibration has no button to it in the settings area.");
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine("  wpd-capture-screen the settings area has a button to the calibration page that presses nothing");
    }

    // Where the two-camera capture screen is the screen, the parts of the setup page that stand for the simulated screen (the title's words
    // in brackets, the sentence under it, the scenario choice and the judgement box), the line of the title bar about the setup conditions
    // and the camera menu's item to the read-only page are hidden. Another route keeps all of them.
    private static async Task ReviewWindowHidesTheSimulatedPartsAsync()
    {
        var client = new FakeClient();
        var (window, stage, _, root) = await FocusWindowAsync(client);
        try
        {
            var shell = (OperatorShellViewModel)window.DataContext;
            window.UpdateLayout();
            Check.True(shell.IsWpdCaptureStageVisible, "The window is the two-camera capture screen.");
            var profile = (TextBlock)window.FindName("TitleBar_ProfileText");
            var menu = (MenuItem)window.FindName("Menu_CameraSettings");
            var simulated = (StackPanel)window.FindName("SetupPage_Simulated");
            var title = (TextBlock)window.FindName("SetupPage_Title");
            Check.True(profile.Visibility == Visibility.Collapsed && !profile.IsVisible, "The title bar's line about the setup conditions is hidden.");
            Check.True(menu.Visibility == Visibility.Collapsed && !menu.IsVisible, "The camera menu's item to the read-only page is hidden.");
            Check.True(simulated.Visibility == Visibility.Collapsed, "The simulated part of the setup page is hidden.");
            Check.Equal("設置・校正", title.Text);
            Check.True(title.Visibility == Visibility.Visible, "The title itself stays.");

            // What the page keeps for this screen is not inside the hidden part.
            var hiddenTexts = LogicalDescendants<TextBlock>(simulated).Select(text => text.Text).ToArray();
            Check.False(hiddenTexts.Any(text => text.Contains("傾きの許容値", StringComparison.Ordinal)), "The tilt tolerance is outside the hidden part.");
            Check.True(hiddenTexts.Contains("表示シナリオ"), "The scenario choice is inside the hidden part.");
            Check.True(LogicalDescendants<TextBlock>(simulated).Any(text => text.Text.StartsWith("承認済みプロファイルの閾値を使い", StringComparison.Ordinal)),
                "The sentence under the title is inside the hidden part.");
            Check.True(LogicalDescendants<ComboBox>(simulated).Any(), "The scenario list is inside the hidden part.");
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        var other = Directory.CreateTempSubdirectory("a0-wpd-hides-simulated-other-");
        var otherWindow = new MainWindow(other.FullName)
        {
            Left = -10000,
            Top = -10000,
            ShowActivated = false,
            ShowInTaskbar = false,
        };
        try
        {
            otherWindow.Show();
            await System.Windows.Threading.Dispatcher.Yield();
            var shell = (OperatorShellViewModel)otherWindow.DataContext;
            otherWindow.UpdateLayout();
            Check.False(shell.IsWpdCaptureStageVisible, "The ordinary composition is not the two-camera capture screen.");
            var profile = (TextBlock)otherWindow.FindName("TitleBar_ProfileText");
            var menu = (MenuItem)otherWindow.FindName("Menu_CameraSettings");
            var simulated = (StackPanel)otherWindow.FindName("SetupPage_Simulated");
            var title = (TextBlock)otherWindow.FindName("SetupPage_Title");
            Check.True(profile.Visibility == Visibility.Visible && profile.IsVisible, "Another route keeps the title bar's line.");
            Check.True(menu.Visibility == Visibility.Visible, "Another route keeps the camera menu's item.");
            Check.True(simulated.Visibility == Visibility.Visible, "Another route keeps the simulated part of the setup page.");
            Check.Equal("設置・校正（模擬動作）", title.Text);
        }
        finally
        {
            otherWindow.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            other.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-capture-screen the capture screen hides the simulated parts of the setup page, the title bar line and the menu item");
    }

    // The save window of the export has no question about replacing a file: the export never replaces one, so the question would promise
    // what does not happen. The check reads the window's own source for the dialog's setting.
    private static void ReviewWindowExportDoesNotAskToOverwrite()
    {
        var source = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml.cs"));
        var start = source.IndexOf("private string? ChooseWpdExportFile()", StringComparison.Ordinal);
        Check.True(start >= 0, "The window has the method that makes the save window of the export.");
        var end = source.IndexOf("    private ", start + 10, StringComparison.Ordinal);
        var body = source[start..(end > start ? end : source.Length)];
        Check.True(body.Contains("new SaveFileDialog", StringComparison.Ordinal), "The method makes the save window.");
        Check.True(body.Contains("OverwritePrompt = false", StringComparison.Ordinal), "The save window of the export does not ask whether to replace a file.");
        Check.False(body.Contains("OverwritePrompt = true", StringComparison.Ordinal), "It is not turned on again.");

        Console.WriteLine("  wpd-capture-screen the save window of the export does not ask whether to replace a file");
    }

    // The elements below a logical parent, found in the logical tree: a page that is not shown has no visual tree yet.
    private static IEnumerable<T> LogicalDescendants<T>(DependencyObject root) where T : DependencyObject
    {
        foreach (var child in LogicalTreeHelper.GetChildren(root))
        {
            if (child is not DependencyObject element)
                continue;
            if (element is T match)
                yield return match;
            foreach (var descendant in LogicalDescendants<T>(element))
                yield return descendant;
        }
    }
}
