using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Threading;

namespace A0CameraStitcher.M3.OperatorShell.Controls;

/// <summary>
/// Counts which part of a block has been inside the viewport of the scroll viewer around it. The settings confirmation is
/// pressed only after every line of it was in view at some time, so a person cannot confirm a write whose lines were never shown.
/// Positions are in the block's own coordinates (0 is its top, <c>blockHeight</c> its bottom).
/// </summary>
internal sealed class ViewportCoverageTracker
{
    private const double Tolerance = 1.0;
    private double _height = double.NaN;
    private double _top;
    private double _bottom;
    private bool _any;

    /// <summary>True once the whole height was in view. It stays true until the block changes height or <see cref="Reset"/> is called.</summary>
    public bool Seen { get; private set; }

    public void Reset()
    {
        _height = double.NaN;
        _any = false;
        Seen = false;
    }

    /// <summary>Notes the part of the block that is in view now: <paramref name="visibleTop"/> to <paramref name="visibleBottom"/>.</summary>
    public void Observe(double blockHeight, double visibleTop, double visibleBottom)
    {
        if (!(blockHeight > 0))
        {
            Reset();
            return;
        }

        if (double.IsNaN(_height) || Math.Abs(_height - blockHeight) > Tolerance)
        {
            Reset();
            _height = blockHeight;
        }

        var top = Math.Max(0, visibleTop);
        var bottom = Math.Min(blockHeight, visibleBottom);
        if (!(bottom > top))
            return;

        // A jump of the scroll position that leaves a gap does not join the part seen before: what lies between was not seen.
        if (!_any || top > _bottom + Tolerance || bottom < _top - Tolerance)
        {
            _top = top;
            _bottom = bottom;
            _any = true;
        }
        else
        {
            _top = Math.Min(_top, top);
            _bottom = Math.Max(_bottom, bottom);
        }

        if (_top <= Tolerance && _bottom >= blockHeight - Tolerance)
            Seen = true;
    }
}

/// <summary>
/// Reports, from an element inside a <see cref="ScrollViewer"/>, whether the whole element has been in view (<see cref="SeenProperty"/>).
/// The key restarts the count when it changes (a new confirmation), and so does a change of the element's height or of its visibility.
/// It only observes; it moves nothing.
/// </summary>
public static class ViewportCoverage
{
    public static readonly DependencyProperty WatchProperty = DependencyProperty.RegisterAttached(
        "Watch", typeof(bool), typeof(ViewportCoverage), new PropertyMetadata(false, OnWatchChanged));

    public static readonly DependencyProperty KeyProperty = DependencyProperty.RegisterAttached(
        "Key", typeof(object), typeof(ViewportCoverage), new PropertyMetadata(null, OnKeyChanged));

    public static readonly DependencyProperty SeenProperty = DependencyProperty.RegisterAttached(
        "Seen", typeof(bool), typeof(ViewportCoverage),
        new FrameworkPropertyMetadata(false, FrameworkPropertyMetadataOptions.BindsTwoWayByDefault));

    private static readonly DependencyProperty WatcherProperty = DependencyProperty.RegisterAttached(
        "Watcher", typeof(Watcher), typeof(ViewportCoverage), new PropertyMetadata(null));

    public static bool GetWatch(DependencyObject element) => (bool)element.GetValue(WatchProperty);

    public static void SetWatch(DependencyObject element, bool value) => element.SetValue(WatchProperty, value);

    public static object? GetKey(DependencyObject element) => element.GetValue(KeyProperty);

    public static void SetKey(DependencyObject element, object? value) => element.SetValue(KeyProperty, value);

    public static bool GetSeen(DependencyObject element) => (bool)element.GetValue(SeenProperty);

    public static void SetSeen(DependencyObject element, bool value) => element.SetValue(SeenProperty, value);

    private static void OnWatchChanged(DependencyObject sender, DependencyPropertyChangedEventArgs e)
    {
        if (sender is not FrameworkElement element)
            return;
        if (element.GetValue(WatcherProperty) is Watcher previous)
        {
            previous.Dispose();
            element.ClearValue(WatcherProperty);
        }

        if ((bool)e.NewValue)
            element.SetValue(WatcherProperty, new Watcher(element));
    }

    private static void OnKeyChanged(DependencyObject sender, DependencyPropertyChangedEventArgs e)
    {
        if (sender.GetValue(WatcherProperty) is Watcher watcher)
            watcher.Restart();
    }

    private sealed class Watcher : IDisposable
    {
        private readonly FrameworkElement _element;
        private readonly ViewportCoverageTracker _tracker = new();
        private ScrollViewer? _scroll;

        public Watcher(FrameworkElement element)
        {
            _element = element;
            element.Loaded += OnLoaded;
            element.Unloaded += OnUnloaded;
            element.SizeChanged += OnLayoutChanged;
            element.IsVisibleChanged += OnVisibleChanged;
            if (element.IsLoaded)
                Attach();
        }

        public void Dispose()
        {
            _element.Loaded -= OnLoaded;
            _element.Unloaded -= OnUnloaded;
            _element.SizeChanged -= OnLayoutChanged;
            _element.IsVisibleChanged -= OnVisibleChanged;
            Detach();
        }

        public void Restart()
        {
            _tracker.Reset();
            Publish();
            Schedule();
        }

        private void OnLoaded(object sender, RoutedEventArgs e) => Attach();

        private void OnUnloaded(object sender, RoutedEventArgs e)
        {
            Detach();
            _tracker.Reset();
            Publish();
        }

        private void OnLayoutChanged(object sender, SizeChangedEventArgs e) => Schedule();

        private void OnVisibleChanged(object sender, DependencyPropertyChangedEventArgs e) => Schedule();

        private void OnScrollChanged(object sender, ScrollChangedEventArgs e) => Evaluate();

        private void Attach()
        {
            Detach();
            EnsureScroll();
            Schedule();
        }

        private void EnsureScroll()
        {
            if (_scroll is not null)
                return;
            for (DependencyObject? parent = VisualTreeHelper.GetParent(_element); parent is not null; parent = VisualTreeHelper.GetParent(parent))
            {
                if (parent is ScrollViewer scroll)
                {
                    _scroll = scroll;
                    scroll.ScrollChanged += OnScrollChanged;
                    break;
                }
            }
        }

        private void Detach()
        {
            if (_scroll is not null)
                _scroll.ScrollChanged -= OnScrollChanged;
            _scroll = null;
        }

        // The layout of the new content is done by the time a Loaded-priority callback runs.
        private void Schedule() => _element.Dispatcher.InvokeAsync(Evaluate, DispatcherPriority.Loaded);

        private void Evaluate()
        {
            EnsureScroll();
            if (_scroll is null || !_element.IsVisible || _element.ActualHeight <= 0)
            {
                _tracker.Reset();
                Publish();
                return;
            }

            try
            {
                var top = _element.TransformToAncestor(_scroll).Transform(new Point(0, 0)).Y;
                _tracker.Observe(_element.ActualHeight, -top, _scroll.ViewportHeight - top);
            }
            catch (InvalidOperationException)
            {
                // The element left the visual tree between the event and now: nothing was seen.
                _tracker.Reset();
            }

            Publish();
        }

        private void Publish() => _element.SetValue(SeenProperty, _tracker.Seen);
    }
}
