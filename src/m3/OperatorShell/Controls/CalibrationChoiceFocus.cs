using System.Windows;

namespace A0CameraStitcher.M3.OperatorShell.Controls;

/// <summary>
/// Puts the first focus of the calibration on the choice that the Agent marked safe (the one that leaves the
/// calibration as it was), once, when its button is first shown. A choice that is not safe never takes the focus, and
/// is never the default button either, so a single key press does not use an unverified calibration.
/// </summary>
public static class CalibrationChoiceFocus
{
    public static readonly DependencyProperty FocusOnLoadProperty = DependencyProperty.RegisterAttached(
        "FocusOnLoad",
        typeof(bool),
        typeof(CalibrationChoiceFocus),
        new PropertyMetadata(false, OnFocusOnLoadChanged));

    public static bool GetFocusOnLoad(DependencyObject element)
    {
        ArgumentNullException.ThrowIfNull(element);
        return (bool)element.GetValue(FocusOnLoadProperty);
    }

    public static void SetFocusOnLoad(DependencyObject element, bool value)
    {
        ArgumentNullException.ThrowIfNull(element);
        element.SetValue(FocusOnLoadProperty, value);
    }

    private static void OnFocusOnLoadChanged(DependencyObject element, DependencyPropertyChangedEventArgs args)
    {
        if (element is not FrameworkElement target || args.NewValue is not true)
        {
            return;
        }

        if (target.IsLoaded)
        {
            Focus(target);
            return;
        }

        RoutedEventHandler? onLoaded = null;
        onLoaded = (_, _) =>
        {
            target.Loaded -= onLoaded;
            Focus(target);
        };
        target.Loaded += onLoaded;
    }

    private static void Focus(FrameworkElement target) =>
        target.Dispatcher.BeginInvoke(new Action(() =>
        {
            if (target.IsLoaded && target.IsEnabled && target.Focusable && GetFocusOnLoad(target))
            {
                target.Focus();
            }
        }));
}
