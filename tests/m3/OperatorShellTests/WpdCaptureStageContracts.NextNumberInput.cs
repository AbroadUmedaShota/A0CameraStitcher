using System.Globalization;
using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Input;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The next number of the naming rule card can be typed (#447): a click selects the whole number, what is typed replaces it, a number from
// 1 to the maximum becomes the next number at once (the preview and the kept rule follow), and anything else changes nothing and leaves
// the box showing the next number in use once the box is left or Enter is pressed. The buttons and the move after a written file drop what
// was being typed. Nothing changes while the stage is at work. Enter in the box presses nothing of the stage.
internal static partial class WpdCaptureStageContracts
{
    private const int NextNumberMaximum = 999_999_999;

    private static async Task NextNumberInputAllAsync()
    {
        NextNumberInputReadsOnlyNumbersInRange();
        NextNumberInputPasteFitsTheBox();
        await NextNumberInputTypesTheNumberAsync();
        await NextNumberInputFollowsTheButtonsAndTheOutputAsync();
        await NextNumberInputIsStillWhileTheStageWorksAsync();
        await NextNumberInputWindowAsync();
        NextNumberInputSources();
        Console.WriteLine("  wpd-next-number-input: typed numbers, refused text, the buttons, the output, the box and its Enter");
    }

    private static int NextNumberReadBack(OneStepRig rig)
    {
        var again = new WpdCaptureStageViewModel(new FakeClient(), rig.Root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        try
        {
            return again.ExportNaming.NextNumber;
        }
        finally
        {
            again.Close();
        }
    }

    private static void NextNumberInputReadsOnlyNumbersInRange()
    {
        foreach (var (text, number) in new (string, int)[]
                 {
                     ("1", 1), ("42", 42), ("007", 7), ("999999999", NextNumberMaximum),
                     ("１２", 12), ("1２3", 123), ("０００５", 5),
                 })
        {
            Check.True(WpdExportNamingViewModel.ParseNextNumber(text) == number, $"'{text}' is the next number {number}.");
        }

        foreach (var text in new string?[]
                 {
                     null, "", "0", "000", "０", "1000000000", "99999999999999999999999999", "-3", "+3", " 5", "5 ", "1.5", "1,000",
                     "abc", "1a", "٣", "５　", "1\t",
                 })
        {
            Check.True(WpdExportNamingViewModel.ParseNextNumber(text) is null, $"'{text}' is not a next number.");
        }
    }

    // A paste that the box would cut is refused whole, so that no other number than the pasted one is made.
    private static void NextNumberInputPasteFitsTheBox()
    {
        Check.True(WpdExportNamingViewModel.PasteFitsNextNumberBox("1", 0, 1, "123456789"), "Nine digits over the selected number fit.");
        Check.False(WpdExportNamingViewModel.PasteFitsNextNumberBox("1", 0, 1, "1234567890"), "Ten digits do not fit.");
        Check.True(WpdExportNamingViewModel.PasteFitsNextNumberBox("12", 2, 0, "3456789"), "A paste at the end that makes nine fits.");
        Check.False(WpdExportNamingViewModel.PasteFitsNextNumberBox("12", 2, 0, "34567890"), "A paste at the end that makes ten does not.");
        Check.True(WpdExportNamingViewModel.PasteFitsNextNumberBox("1", 0, 1, "123\r\n"), "Only the first line of a paste counts.");
        Check.True(WpdExportNamingViewModel.PasteFitsNextNumberBox("1", 0, 1, "１２３"), "Full-width digits count one each.");
    }

    private static async Task NextNumberInputTypesTheNumberAsync()
    {
        using var rig = await OneStepRigAsync("run-447-1");
        var naming = rig.Naming;
        var raised = new List<string?>();
        naming.PropertyChanged += (_, args) => raised.Add(args.PropertyName);
        Check.True(naming.NextNumberText == "1" && naming.NextNumberMaxLength == 9, "The box shows the next number and takes nine characters.");

        // A typed number is the next number at once: the preview follows and the rule is kept.
        naming.NextNumberText = "12";
        Check.True(naming.NextNumber == 12 && naming.Preview == "A0_0012.jpg" && naming.NextNumberText == "12",
            "A typed number becomes the next number and the preview follows.");
        Check.Equal(12, NextNumberReadBack(rig));

        // Leading zeros are the same number; the text stays as typed until the typing ends.
        naming.NextNumberText = "007";
        Check.True(naming.NextNumber == 7 && naming.Preview == "A0_0007.jpg" && naming.NextNumberText == "007",
            "Leading zeros make the same number, and the box keeps what was typed.");
        raised.Clear();
        naming.EndNextNumberEdit();
        Check.Equal("7", naming.NextNumberText);
        Check.True(raised.Contains(nameof(WpdExportNamingViewModel.NextNumberText)), "The end of the typing tells the box to show the number.");

        // Empty, 0, past the maximum and anything that is not a digit change nothing; the box shows them until the typing ends.
        foreach (var text in new[] { "", "0", "000", "1000000000", "abc", "1a", "-3", "+3", " 5", "1.5" })
        {
            naming.NextNumberText = text;
            Check.True(naming.NextNumber == 7 && naming.Preview == "A0_0007.jpg" && naming.NextNumberText == text,
                $"'{text}' changes nothing and stays in the box while it is typed.");
            naming.EndNextNumberEdit();
            Check.Equal("7", naming.NextNumberText);
        }

        Check.Equal(7, NextNumberReadBack(rig));

        // Full-width digits are read as the same digits; the box shows the half-width number once the typing ends.
        naming.NextNumberText = "１２３";
        Check.True(naming.NextNumber == 123 && naming.Preview == "A0_0123.jpg" && naming.NextNumberText == "１２３",
            "Full-width digits make the same number.");
        naming.EndNextNumberEdit();
        Check.Equal("123", naming.NextNumberText);

        // The maximum is taken. A number past it is not taken and is not made the maximum.
        naming.NextNumberText = "5";
        naming.NextNumberText = "1000000000";
        Check.True(naming.NextNumber == 5, "A number past the maximum is not rounded to the maximum.");
        naming.NextNumberText = NextNumberMaximum.ToString(CultureInfo.InvariantCulture);
        Check.True(naming.NextNumber == NextNumberMaximum && !naming.NextNumberUpCommand.CanExecute(null) && naming.NextNumberDownCommand.CanExecute(null),
            "The maximum can be typed, and the plus button stops there.");
        naming.EndNextNumberEdit();
        Check.Equal(NextNumberMaximum, NextNumberReadBack(rig));
    }

    // The buttons and the move after a written file drop what was being typed, and the box shows the number they made.
    private static async Task NextNumberInputFollowsTheButtonsAndTheOutputAsync()
    {
        using var rig = await OneStepRigAsync("run-447-2");
        var naming = rig.Naming;
        naming.NextNumberText = "20";
        naming.NextNumberText = "2x";
        naming.NextNumberUpCommand.Execute(null);
        Check.True(naming.NextNumber == 21 && naming.NextNumberText == "21", "The plus button moves from the number in use and the box shows it.");
        naming.NextNumberText = string.Empty;
        naming.NextNumberDownCommand.Execute(null);
        Check.True(naming.NextNumber == 20 && naming.NextNumberText == "20", "The minus button too.");

        // A number typed is the one written, and the box follows the move after the file.
        naming.NextNumberText = "12";
        naming.NextNumberText = "abc";
        rig.ChooseFolder();
        await rig.PressOutputAsync();
        Check.Equal("書き出しました: A0_0012.jpg", rig.Stage.Notice);
        Check.True(rig.WasWrittenFromTheComposite("A0_0012.jpg"), "The file is written under the typed number.");
        Check.True(naming.NextNumber == 13 && naming.NextNumberText == "13", "The box shows the number after the written file.");
        Check.Equal(13, NextNumberReadBack(rig));
    }

    private static async Task NextNumberInputIsStillWhileTheStageWorksAsync()
    {
        using var rig = await OneStepRigAsync("run-447-3");
        var naming = rig.Naming;
        var raised = new List<string?>();
        naming.PropertyChanged += (_, args) => raised.Add(args.PropertyName);
        naming.NextNumberText = "4";
        naming.NextNumberText = "ab";
        raised.Clear();
        naming.SetEditable(false);
        Check.True(naming.NextNumberText == "4" && raised.Contains(nameof(WpdExportNamingViewModel.NextNumberText)),
            "What was being typed is dropped when the stage starts its work.");

        naming.NextNumberText = "50";
        Check.True(naming.NextNumber == 4 && naming.NextNumberText == "4" && naming.Preview == "A0_0004.jpg",
            "Nothing can be typed while the stage is at work.");
        Check.Equal(4, NextNumberReadBack(rig));

        naming.SetEditable(true);
        naming.NextNumberText = "50";
        Check.Equal(50, naming.NextNumber);
    }

    // A synthetic key: the window's handler first (from the root down to the box, as every key of the window), then the box's own key down
    // when the window left it.
    private static KeyEventArgs RaiseNextNumberBoxKey(MainWindow window, TextBox box, Key key)
    {
        var preview = RaiseKey(window, key, ModifierKeys.None, target: box);
        if (preview.Handled)
            return preview;
        var args = new KeyEventArgs(new SyntheticKeyboard(ModifierKeys.None), PresentationSource.FromVisual(window)!, Environment.TickCount, key)
        {
            RoutedEvent = Keyboard.KeyDownEvent,
        };
        args.Source = box;
        box.RaiseEvent(args);
        return args;
    }

    private static void RaiseNextNumberBoxFocus(TextBox box, RoutedEvent routedEvent, IInputElement oldFocus, IInputElement newFocus) =>
        box.RaiseEvent(new KeyboardFocusChangedEventArgs(Keyboard.PrimaryDevice, Environment.TickCount, oldFocus, newFocus) { RoutedEvent = routedEvent });

    private static async Task NextNumberInputWindowAsync()
    {
        var (window, stage, client, root, _, _) = await CaptureKeyWindowAsync();
        var folder = Directory.CreateTempSubdirectory("a0-wpd-next-number-folder-");
        try
        {
            var naming = stage.ExportNaming;
            var found = window.FindName("WpdCaptureStage_NextNumber");
            Check.True(found is TextBox, "The next number of the naming card is a text box.");
            var box = (TextBox)found;
            var text = BindingOperations.GetBinding(box, TextBox.TextProperty);
            Check.True(text is { Mode: BindingMode.TwoWay, UpdateSourceTrigger: UpdateSourceTrigger.PropertyChanged } &&
                       text.Path.Path == nameof(WpdExportNamingViewModel.NextNumberText),
                "The box is bound both ways to the card's text of the next number, at every character.");
            Check.True(BindingOperations.GetBinding(box, UIElement.IsEnabledProperty)?.Path.Path == nameof(WpdExportNamingViewModel.IsEditable),
                "The box is off while the stage is at work.");
            Check.True(ReferenceEquals(box.DataContext, naming), "The box is on the card's view model.");
            Check.False(InputMethod.GetIsInputMethodEnabled(box), "The IME is off in the box.");
            Check.Equal(9, box.MaxLength);
            Check.Equal("次番", AutomationProperties.GetName(box));
            Check.Equal("1", box.Text);

            // What is typed in the box reaches the card; a text that is no number goes back when the box is left.
            box.Text = "25";
            Check.True(naming.NextNumber == 25 && naming.Preview == "A0_0025.jpg", "A number typed in the box is the next number.");
            box.Text = string.Empty;
            Check.True(naming.NextNumber == 25 && box.Text.Length == 0, "An empty box changes nothing and stays empty while it is typed.");
            RaiseNextNumberBoxFocus(box, Keyboard.LostKeyboardFocusEvent, box, window);
            Check.Equal("25", box.Text);

            // The focus gained selects the whole number, so that what is typed replaces it.
            box.Select(box.Text.Length, 0);
            RaiseNextNumberBoxFocus(box, Keyboard.GotKeyboardFocusEvent, window, box);
            Check.True(box.SelectionStart == 0 && box.SelectionLength == box.Text.Length, "The whole number is selected.");

            // The plain Enter in the box ends the typing and presses nothing, though a capture could be pressed now.
            FocusWithoutActivating(window, box);
            Check.True(stage.CanCapture, "The capture button can be pressed in the joined view.");
            box.Text = "abc";
            var enter = RaiseNextNumberBoxKey(window, box, Key.Enter);
            await FocusDrainAsync(window);
            Check.True(enter.Handled && box.Text == "25" && naming.NextNumber == 25, "Enter ends the typing and the box shows the number in use.");
            Check.True(CapturePresses(client) == 0 && client.Calls.Count == 0, "Enter in the box sends nothing.");

            // The window's key handler leaves the keys of typing alone.
            foreach (var key in new[] { Key.D1, Key.NumPad1, Key.Back, Key.Delete, Key.Left, Key.Right, Key.Home, Key.End, Key.Enter })
            {
                var args = RaiseKey(window, key, ModifierKeys.None);
                Check.False(args.Handled, $"The window does not take {key}.");
            }

            await FocusDrainAsync(window);
            Check.True(client.Calls.Count == 0, "None of the keys of typing sent anything.");

            // On a result that can be output, Enter in the box writes nothing and adopts nothing.
            naming.ChooseFolder = _ => folder.FullName;
            naming.ChangeFolderCommand.Execute(null);
            var ended = EndedWithRun(root.FullName, "run-447-4", out _);
            await stage.ApplyStateAsync(ended);
            window.UpdateLayout();
            Check.True(stage.OutputCommand.CanExecute(null), "The result offers the output.");
            box.Text = "7";
            Check.Equal(7, naming.NextNumber);
            box.Text = "7x";
            var onResult = RaiseNextNumberBoxKey(window, box, Key.Enter);
            await FocusDrainAsync(window);
            Check.True(onResult.Handled && box.Text == "7", "Enter ends the typing on the result screen too.");
            Check.True(Directory.GetFiles(folder.FullName).Length == 0 && !stage.HasAcceptedReview && CapturePresses(client) == 0,
                "Enter in the box writes no file, adopts nothing and captures nothing.");
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
            folder.Delete(recursive: true);
        }
    }

    // The markup has the box in the place of the number, and the box's handlers press nothing of the stage.
    private static void NextNumberInputSources()
    {
        var markup = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml"));
        Check.False(markup.Contains("Text=\"{Binding NextNumber}\"", StringComparison.Ordinal), "The number is no longer a text block.");
        Check.Equal(1, CountOf(markup, "{Binding NextNumberText"));

        var handlers = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.NextNumberBox.cs"));
        foreach (var word in new[] { "CaptureCommand", "OutputCommand", "NextNumberUpCommand", "NextNumberDownCommand", ".Execute(", "NextNumberText =", "Apply(" })
            Check.False(handlers.Contains(word, StringComparison.Ordinal), $"The box's handlers hold no '{word}': they only forward.");
        Check.True(handlers.Contains("EndNextNumberEdit()", StringComparison.Ordinal) &&
                   handlers.Contains("PasteFitsNextNumberBox(", StringComparison.Ordinal),
            "The box's handlers forward to the card's view model.");
    }
}
