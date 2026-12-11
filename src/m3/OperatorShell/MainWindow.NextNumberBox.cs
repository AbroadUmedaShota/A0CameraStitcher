using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

namespace A0CameraStitcher.M3.OperatorShell;

// The next number box of the naming rule card (#447). A click puts the caret in the box with the whole number selected, so that what is
// typed replaces it. Leaving the box, or Enter, ends the typing, and the box shows the next number in use again. What was typed is judged
// by the card's view model; this only forwards. The plain Enter of the box is taken here and goes nowhere else; Ctrl+Enter and Ctrl+F are
// taken before it by the window's key handler, as from any other text box.
public partial class MainWindow
{
    private void NextNumberBox_PreviewMouseLeftButtonDown(object sender, MouseButtonEventArgs eventArgs)
    {
        // The first click only gives the box the focus; the box would otherwise put the caret where it was clicked and drop the selection.
        if (sender is TextBox box && !box.IsKeyboardFocusWithin)
        {
            box.Focus();
            eventArgs.Handled = true;
        }
    }

    private void NextNumberBox_GotKeyboardFocus(object sender, KeyboardFocusChangedEventArgs eventArgs)
    {
        if (sender is TextBox box)
            box.SelectAll();
    }

    private void NextNumberBox_LostKeyboardFocus(object sender, KeyboardFocusChangedEventArgs eventArgs) => EndNextNumberEdit(sender);

    private void NextNumberBox_KeyDown(object sender, KeyEventArgs eventArgs)
    {
        if (eventArgs.Key != Key.Enter || eventArgs.KeyboardDevice.Modifiers != ModifierKeys.None)
            return;
        EndNextNumberEdit(sender);
        if (sender is TextBox box)
            box.SelectAll();
        eventArgs.Handled = true;
    }

    private void NextNumberBox_Pasting(object sender, DataObjectPastingEventArgs eventArgs)
    {
        if (sender is not TextBox box || !eventArgs.SourceDataObject.GetDataPresent(DataFormats.UnicodeText, true) ||
            eventArgs.SourceDataObject.GetData(DataFormats.UnicodeText, true) is not string pasted)
            return;
        if (!WpdExportNamingViewModel.PasteFitsNextNumberBox(box.Text, box.SelectionStart, box.SelectionLength, pasted))
            eventArgs.CancelCommand();
    }

    private static void EndNextNumberEdit(object sender)
    {
        if (sender is FrameworkElement { DataContext: WpdExportNamingViewModel naming })
            naming.EndNextNumberEdit();
    }
}
