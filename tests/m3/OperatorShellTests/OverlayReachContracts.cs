using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>
/// What a press at a point of the window reaches. WPF reports a control as visible and enabled while an overlay
/// sits on top of it, so those two flags say nothing about whether a person can press it. These contracts hit-test
/// the real window: the point at the centre of a control is mapped to the canvas and the topmost visual there is
/// walked up to the control (or not). The window controls must be reachable under every overlay of the window.
/// </summary>
internal static class OverlayReach
{
    /// <summary>True when the control is visible, enabled and the topmost thing at its centre is the control itself.</summary>
    internal static bool IsReachable(Grid canvas, FrameworkElement element)
    {
        if (!element.IsVisible || !element.IsEnabled || element.ActualWidth <= 0 || element.ActualHeight <= 0)
        {
            return false;
        }

        return ReferenceEquals(ControlAtCenter(canvas, element), element);
    }

    /// <summary>Names what a press at the centre of the control lands on: the topmost visual there and the chain of
    /// elements around it up to the canvas. Used in failure messages to say what covers a control.</summary>
    internal static string Describe(Grid canvas, FrameworkElement element)
    {
        var hit = TopmostVisualAtCenter(canvas, element);
        if (hit is null)
        {
            return "nothing";
        }

        var chain = new List<string>();
        for (var node = hit; node is not null && !ReferenceEquals(node, canvas) && chain.Count < 12; node = Parent(node))
        {
            var label = node.GetType().Name;
            if (node is FrameworkElement { Name.Length: > 0 } named)
            {
                label += $" '{named.Name}'";
            }

            if (node is UIElement ui && ReferenceEquals(VisualTreeHelper.GetParent(node), canvas))
            {
                label += $" (child of the canvas, ZIndex {Panel.GetZIndex(ui)})";
            }

            chain.Add(label);
        }

        return string.Join(" < ", chain);
    }

    internal static void Require(Grid canvas, FrameworkElement element, string what)
    {
        Check.True(
            IsReachable(canvas, element),
            $"{what}: a press at its centre must land on it, but it lands on {Describe(canvas, element)} " +
            $"(visible {element.IsVisible}, enabled {element.IsEnabled}).");
    }

    /// <summary>The window controls sit above every other direct child of the canvas, so no overlay can cover them.</summary>
    internal static void RequireTitleBarAboveEveryOverlay(Grid canvas)
    {
        var titleBar = canvas.Children.OfType<FrameworkElement>().Single(child => child.Name == "TitleBar");
        var titleZ = Panel.GetZIndex(titleBar);
        foreach (var child in canvas.Children.OfType<UIElement>().Where(child => !ReferenceEquals(child, titleBar)))
        {
            Check.True(
                Panel.GetZIndex(child) < titleZ,
                $"A direct child of the canvas ({child.GetType().Name}, ZIndex {Panel.GetZIndex(child)}) " +
                $"must stay below the title bar (ZIndex {titleZ}).");
        }
    }

    /// <summary>The overlays of the window (direct children of the canvas above the stages) that are showing.</summary>
    internal static IReadOnlyList<string> ShowingOverlays(Grid canvas) =>
        canvas.Children.OfType<FrameworkElement>()
            .Where(child => child.Name != "TitleBar" && Panel.GetZIndex(child) >= 9 && child.IsVisible)
            .Select(child => string.IsNullOrEmpty(child.Name)
                ? $"overlay with ZIndex {Panel.GetZIndex(child)}"
                : child.Name)
            .ToArray();

    internal static IEnumerable<T> LogicalDescendants<T>(DependencyObject root) where T : DependencyObject
    {
        foreach (var child in LogicalTreeHelper.GetChildren(root).OfType<DependencyObject>())
        {
            if (child is T match)
            {
                yield return match;
            }

            foreach (var inner in LogicalDescendants<T>(child))
            {
                yield return inner;
            }
        }
    }

    /// <summary>
    /// The old route: a window built in the ordinary composition, with the camera assignment required. The close
    /// control must be reachable while the assignment overlay shows, while it shows the "cannot close yet"
    /// guidance, and while the consent overlay shows over it.
    /// </summary>
    internal static async Task RunSdkRouteAsync()
    {
        var root = Path.Combine(Path.GetTempPath(), "A0-OverlayReach-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        var window = new MainWindow(root)
        {
            Left = -10000,
            Top = -10000,
            ShowActivated = false,
            ShowInTaskbar = false,
        };
        try
        {
            window.Show();
            var shell = (OperatorShellViewModel)window.DataContext;
            var canvas = (Grid)window.FindName("RootCanvas");
            var close = (Button)window.FindName("TitleBar_CloseButton");
            var bindingOverlay = (FrameworkElement)window.FindName("DualBindingOverlay");
            shell.DualBinding.IsRequired = true;
            window.UpdateLayout();

            RequireTitleBarAboveEveryOverlay(canvas);
            Check.False(shell.IsWpdRoute, "the ordinary composition is not the WPD route");
            Check.True(shell.IsDualBindingOverlayVisible, "the ordinary route shows the assignment overlay while it is required");
            Check.True(bindingOverlay.IsVisible, "the assignment overlay is on screen");
            Check.True(shell.IsConsentOverlayVisible, "the consent overlay is on screen too, above the assignment overlay");
            Require(canvas, close, "close, with the consent and assignment overlays showing");

            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            window.UpdateLayout();
            Check.False(shell.IsConsentOverlayVisible, "the consent overlay is gone");
            Check.True(bindingOverlay.IsVisible, "the assignment overlay is still on screen");
            Require(canvas, close, "close, with the assignment overlay showing");

            shell.DualBinding.ReportShutdownBlocked(
                "HardwareCameraAgentLaunchException", "Activated capture host did not exit within the bounded wait.",
                TimeSpan.FromMinutes(8), new DateTimeOffset(2026, 10, 6, 3, 0, 0, TimeSpan.Zero));
            window.UpdateLayout();
            Check.True(bindingOverlay.IsVisible, "the overlay that carries the 'cannot close yet' guidance is on screen");
            Check.True(shell.DualBinding.IsShutdownBlocked, "the close attempt was reported as blocked");
            Require(canvas, close, "close, with the 'cannot close yet' guidance showing");
        }
        finally
        {
            window.Close();
            await Task.Yield();
            Directory.Delete(root, recursive: true);
        }
    }

    private static DependencyObject? TopmostVisualAtCenter(Grid canvas, FrameworkElement element)
    {
        var center = element.TransformToAncestor(canvas).Transform(new Point(element.ActualWidth / 2, element.ActualHeight / 2));
        DependencyObject? hit = null;
        VisualTreeHelper.HitTest(
            canvas,
            // The same filter WPF input applies: a hidden or collapsed element, or one that ignores the pointer,
            // takes no press and neither do its children.
            candidate => candidate is UIElement { IsVisible: false } or UIElement { IsHitTestVisible: false }
                ? HitTestFilterBehavior.ContinueSkipSelfAndChildren
                : HitTestFilterBehavior.Continue,
            result =>
            {
                hit = result.VisualHit;
                return HitTestResultBehavior.Stop;
            },
            new PointHitTestParameters(center));
        return hit;
    }

    private static DependencyObject? ControlAtCenter(Grid canvas, FrameworkElement element)
    {
        for (var node = TopmostVisualAtCenter(canvas, element); node is not null; node = Parent(node))
        {
            if (ReferenceEquals(node, element))
            {
                return node;
            }
        }

        return null;
    }

    private static DependencyObject? Parent(DependencyObject node) =>
        node is Visual or System.Windows.Media.Media3D.Visual3D
            ? VisualTreeHelper.GetParent(node)
            : LogicalTreeHelper.GetParent(node);
}
