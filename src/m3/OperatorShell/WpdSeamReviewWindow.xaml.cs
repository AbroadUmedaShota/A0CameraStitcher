using System.Windows;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Threading;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

namespace A0CameraStitcher.M3.OperatorShell;

/// <summary>
/// Looks at the saved composite of a capture result at native size. It holds no file and no Agent connection: the model carries the
/// answer and the picture the result screen already has. This code puts the model's pixels on the screen at the window's DPI scale,
/// scrolls to a point the model names and moves the view with the mouse; it decides nothing about the picture.
/// </summary>
public partial class WpdSeamReviewWindow : Window
{
    private readonly WpdSeamReviewViewModel _model;
    private bool _dragging;
    private Point _dragStart;
    private double _dragStartHorizontal;
    private double _dragStartVertical;
    private WpdSeamReviewMode _shownMode;

    internal WpdSeamReviewWindow(WpdSeamReviewViewModel model)
    {
        ArgumentNullException.ThrowIfNull(model);
        _model = model;
        _model.Reset();
        _shownMode = _model.Mode;
        DataContext = _model;
        InitializeComponent();
        _model.CenterRequested += OnCenterRequested;
        _model.PropertyChanged += OnModelChanged;
        Loaded += (_, _) => ApplyDpi(VisualTreeHelper.GetDpi(this));
        DpiChanged += (_, e) => ApplyDpi(e.NewDpi);
        Closed += (_, _) =>
        {
            _model.CenterRequested -= OnCenterRequested;
            _model.PropertyChanged -= OnModelChanged;
        };
    }

    // The scale of the screen the window is on. Whether a change of screen is reported depends on the process' DPI awareness.
    private void ApplyDpi(DpiScale dpi) => _model.SetDpi(dpi.DpiScaleX, dpi.DpiScaleY);

    private void OnViewportChanged(object sender, SizeChangedEventArgs e) =>
        _model.SetViewport(ImageScroll.ActualWidth, ImageScroll.ActualHeight);

    private void OnModelChanged(object? sender, System.ComponentModel.PropertyChangedEventArgs e)
    {
        // Entering or leaving the crops starts from the top left corner; a change of scale keeps the place as far as the new size allows.
        if (_shownMode == _model.Mode)
            return;
        var crossedCrops = (_shownMode == WpdSeamReviewMode.Crops) != (_model.Mode == WpdSeamReviewMode.Crops);
        _shownMode = _model.Mode;
        if (crossedCrops)
            Dispatcher.BeginInvoke(DispatcherPriority.Loaded, new Action(ImageScroll.ScrollToHome));
    }

    private void OnCenterRequested(object? sender, EventArgs e) =>
        Dispatcher.BeginInvoke(DispatcherPriority.Loaded, new Action(() =>
        {
            ImageScroll.UpdateLayout();
            var offsets = _model.CenteredOffsets(ImageScroll.ViewportWidth, ImageScroll.ViewportHeight,
                ImageScroll.ScrollableWidth, ImageScroll.ScrollableHeight);
            if (offsets is null)
                return;
            ImageScroll.ScrollToHorizontalOffset(offsets.Value.Horizontal);
            ImageScroll.ScrollToVerticalOffset(offsets.Value.Vertical);
        }));

    private void OnDragStart(object sender, MouseButtonEventArgs e)
    {
        // A press on a scroll bar belongs to the scroll bar.
        if (IsInsideScrollBar(e.OriginalSource as DependencyObject))
            return;
        _dragging = true;
        _dragStart = e.GetPosition(ImageScroll);
        _dragStartHorizontal = ImageScroll.HorizontalOffset;
        _dragStartVertical = ImageScroll.VerticalOffset;
        ImageScroll.CaptureMouse();
        ImageScroll.Cursor = Cursors.ScrollAll;
        e.Handled = true;
    }

    private void OnDragMove(object sender, MouseEventArgs e)
    {
        if (!_dragging)
            return;
        var position = e.GetPosition(ImageScroll);
        ImageScroll.ScrollToHorizontalOffset(WpdSeamReviewScale.DraggedOffset(
            _dragStartHorizontal, _dragStart.X, position.X, ImageScroll.ScrollableWidth));
        ImageScroll.ScrollToVerticalOffset(WpdSeamReviewScale.DraggedOffset(
            _dragStartVertical, _dragStart.Y, position.Y, ImageScroll.ScrollableHeight));
    }

    private void OnDragEnd(object sender, MouseButtonEventArgs e)
    {
        if (!_dragging)
            return;
        ImageScroll.ReleaseMouseCapture();
        EndDrag();
    }

    private void OnDragLost(object sender, MouseEventArgs e) => EndDrag();

    private void EndDrag()
    {
        _dragging = false;
        ImageScroll.ClearValue(CursorProperty);
    }

    private bool IsInsideScrollBar(DependencyObject? element)
    {
        for (var current = element; current is not null && !ReferenceEquals(current, ImageScroll); current = ParentOf(current))
        {
            if (current is ScrollBar)
                return true;
        }

        return false;
    }

    private static DependencyObject? ParentOf(DependencyObject element) =>
        element is Visual or System.Windows.Media.Media3D.Visual3D
            ? VisualTreeHelper.GetParent(element)
            : LogicalTreeHelper.GetParent(element);
}
