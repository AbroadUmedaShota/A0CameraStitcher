using System.Diagnostics.CodeAnalysis;
using System.Windows;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>What the seam review window shows: the whole picture at one of three scales, or the three crops at native size.</summary>
public enum WpdSeamReviewMode
{
    Fit,
    Actual,
    Twice,
    Crops,
}

/// <summary>
/// The arithmetic of putting pixels of the saved picture on the screen: pixels to device-independent units for a given DPI scale, the
/// factor that fits the picture in a viewport, where to scroll to centre a point, and how far a drag moves the view. Nothing here
/// decides what is shown or where the seam is; every number it takes comes from the Agent's answer or from the window.
/// </summary>
internal static class WpdSeamReviewScale
{
    /// <summary>The margin the fitted picture keeps inside the viewport, in device-independent units.</summary>
    internal const double FitMargin = 24;

    /// <summary>One pixel of the saved picture is one device pixel when it is drawn this many units wide.</summary>
    internal static double ToUnits(double pixels, double dpiScale) => pixels / dpiScale;

    /// <summary>The factor that shows the whole picture in the viewport. It never enlarges the picture.</summary>
    internal static double FitFactor(int pixelWidth, int pixelHeight, double dpiScaleX, double dpiScaleY,
        double viewportWidth, double viewportHeight)
    {
        var width = ToUnits(pixelWidth, dpiScaleX);
        var height = ToUnits(pixelHeight, dpiScaleY);
        return Math.Min(1, Math.Min(
            Math.Max(1, viewportWidth - FitMargin) / width,
            Math.Max(1, viewportHeight - FitMargin) / height));
    }

    /// <summary>
    /// Where the seam line is drawn across a picture of the saved composite, in the units of that picture before any scale: the middle of
    /// the seam column's pixel, as the development review window draws it ((column + 0.5) times the scale, still_review_main.cpp, PaintSeam).
    /// </summary>
    internal static double SeamLineCenter(int column, double dpiScale) => ToUnits(column + 0.5, dpiScale);

    /// <summary>
    /// The stroke thickness, in the units of the picture before the zoom, that is one device pixel on the screen: the development window's
    /// seam line is a pen of one device pixel at every zoom. The zoom is the factor the picture is drawn at (1 for 100%).
    /// </summary>
    internal static double LineThickness(double dpiScale, double zoom) => 1.0 / (dpiScale * zoom);

    /// <summary>The scroll offset that puts a point of the picture, given in picture pixels, in the middle of the viewport.</summary>
    internal static double CenteredOffset(double pointPixels, double dpiScale, double zoom, double viewport, double scrollable) =>
        Math.Clamp(ToUnits(pointPixels, dpiScale) * zoom - viewport / 2, 0, Math.Max(0, scrollable));

    /// <summary>The scroll offset after a drag from <paramref name="start"/> to <paramref name="current"/>.</summary>
    internal static double DraggedOffset(double startOffset, double start, double current, double scrollable) =>
        Math.Clamp(startOffset - (current - start), 0, Math.Max(0, scrollable));
}

/// <summary>
/// One crop of the seam: cut from the picture the result screen already holds, or a picture of the crop that the Agent drew as it is
/// (the preview of the result screen, #446). Its label is the Agent's.
/// </summary>
public sealed class WpdSeamReviewCropViewModel : ObservableObject
{
    private readonly WpdV3SeamViewCrop _crop;
    private readonly int _gapPixels;
    private readonly int _cellWidthPixels;
    private readonly int _index;
    private double _dpiX = 1;
    private double _dpiY = 1;
    private bool _seamLineVisible;

    internal WpdSeamReviewCropViewModel(WpdV3SeamViewCrop crop, WpdV3SeamViewCell cell, int index, BitmapSource source)
        : this(crop, cell, index, Cut(crop, source))
    {
    }

    /// <summary>
    /// A crop whose picture is already the crop: nothing is cut and nothing is drawn at another scale. The picture is the size the
    /// crop names, pixel for pixel; one of another size is refused, so that a picture is never shown in the place of another one.
    /// </summary>
    internal WpdSeamReviewCropViewModel(WpdV3SeamViewCrop crop, WpdV3SeamViewCell cell, int index, BitmapSource readyCrop, bool ready)
        : this(crop, cell, index, Ready(crop, readyCrop, ready))
    {
    }

    private WpdSeamReviewCropViewModel(WpdV3SeamViewCrop crop, WpdV3SeamViewCell cell, int index, ImageSource image)
    {
        _crop = crop;
        _gapPixels = cell.Gap;
        _cellWidthPixels = Math.Max(cell.Width, crop.Width);
        _index = index;
        Image = image;
    }

    // A view of the same picture: no pixel is copied, and none is drawn at another scale.
    private static ImageSource Cut(WpdV3SeamViewCrop crop, BitmapSource source)
    {
        var cut = new CroppedBitmap(source, new Int32Rect(crop.Left, crop.Top, crop.Width, crop.Height));
        if (cut.CanFreeze)
            cut.Freeze();
        return cut;
    }

    private static ImageSource Ready(WpdV3SeamViewCrop crop, BitmapSource readyCrop, bool ready)
    {
        if (!ready)
            throw new ArgumentException("The picture is not a finished crop.", nameof(ready));
        if (readyCrop.PixelWidth != crop.Width || readyCrop.PixelHeight != crop.Height)
            throw new ArgumentException("The picture is not the size of the crop it is given for.", nameof(readyCrop));
        if (readyCrop.CanFreeze && !readyCrop.IsFrozen)
            readyCrop.Freeze();
        return readyCrop;
    }

    public string Label => _crop.Label;
    public ImageSource Image { get; }

    /// <summary>The seam column inside the crop. Kept for the seam line that is drawn over a crop.</summary>
    public int SeamIndex => _crop.SeamIndex;

    /// <summary>Whether the seam line is drawn over this crop; it follows the window's seam line.</summary>
    public bool IsSeamLineVisible => _seamLineVisible;

    /// <summary>Where the line crosses the crop: the middle of the seam column's pixel, in the crop's units.</summary>
    public double SeamLineX => WpdSeamReviewScale.SeamLineCenter(_crop.SeamIndex, _dpiX);

    /// <summary>One device pixel. A crop is always drawn at native size, so the zoom is 1.</summary>
    public double SeamLineThickness => WpdSeamReviewScale.LineThickness(_dpiX, 1);

    public double WidthUnits => WpdSeamReviewScale.ToUnits(_crop.Width, _dpiX);
    public double HeightUnits => WpdSeamReviewScale.ToUnits(_crop.Height, _dpiY);
    public double CellWidthUnits => WpdSeamReviewScale.ToUnits(_cellWidthPixels, _dpiX);

    /// <summary>The gap to the cell on the left: the Agent's gap in picture pixels, none before the first cell.</summary>
    public Thickness CellMargin => new(_index == 0 ? 0 : WpdSeamReviewScale.ToUnits(_gapPixels, _dpiX), 0, 0, 0);

    internal void SetDpi(double dpiScaleX, double dpiScaleY)
    {
        _dpiX = dpiScaleX;
        _dpiY = dpiScaleY;
        OnPropertyChanged(string.Empty);
    }

    internal void SetSeamLineVisible(bool visible)
    {
        _seamLineVisible = visible;
        OnPropertyChanged(nameof(IsSeamLineVisible));
    }
}

/// <summary>
/// The window that looks at the saved composite of a capture result at native size (#351, #418). It shows the answer of the Agent's
/// seam view and the picture the result screen already holds; it reads no file, sends nothing, and changes neither the position nor
/// the composite. Every sentence is the Agent's. Where the seam is, which rows and columns the three crops are cut from, and what
/// the numbers say are in the answer; this class only puts those pixels on the screen at the scale the person chose.
/// </summary>
public sealed class WpdSeamReviewViewModel : ObservableObject
{
    private readonly WpdV3SeamView _view;
    private readonly WpdV3SeamViewLabels _labels;
    private readonly WpdV3SeamViewNotices _notices;
    private readonly BitmapSource _image;
    private readonly IReadOnlyList<WpdSeamReviewCropViewModel> _crops;
    private readonly RelayCommand _fit;
    private readonly RelayCommand _actual;
    private readonly RelayCommand _twice;
    private readonly RelayCommand _toSeam;
    private readonly RelayCommand _toggleCrops;
    private readonly RelayCommand _toggleSeamLine;
    private WpdSeamReviewMode _zoomMode = WpdSeamReviewMode.Fit;
    private bool _cropsShown;
    private bool _seamLineShown;
    private string _notice;
    private double _dpiX = 1;
    private double _dpiY = 1;
    private double _viewportWidth;
    private double _viewportHeight;

    private WpdSeamReviewViewModel(WpdV3SeamView view, WpdV3SeamViewLabels labels, WpdV3SeamViewNotices notices,
        BitmapSource image, IReadOnlyList<WpdSeamReviewCropViewModel> crops)
    {
        _view = view;
        _labels = labels;
        _notices = notices;
        _image = image;
        _crops = crops;
        _notice = notices.Initial;
        _fit = new RelayCommand(() => ChooseZoom(WpdSeamReviewMode.Fit));
        _actual = new RelayCommand(() => ChooseZoom(WpdSeamReviewMode.Actual));
        _twice = new RelayCommand(() => ChooseZoom(WpdSeamReviewMode.Twice));
        _toSeam = new RelayCommand(GoToSeam, () => SeamAvailable);
        _toggleCrops = new RelayCommand(ToggleCrops, () => SeamAvailable);
        _toggleSeamLine = new RelayCommand(ToggleSeamLine, () => SeamAvailable);
    }

    /// <summary>
    /// Makes the window's model when the answer is the one for this result: it is present, it names this run and this composite
    /// (its digest) and the size of the picture the screen holds, and the crops it names can be cut from that picture. Anything
    /// else returns null, and the entrance stays hidden: another picture is never shown in its place.
    /// </summary>
    internal static WpdSeamReviewViewModel? TryCreate(WpdV3SeamView? answer, string runId, string jpegSha256, BitmapSource image)
    {
        if (!Matches(answer, runId, jpegSha256, image.PixelWidth, image.PixelHeight))
            return null;
        var crops = new List<WpdSeamReviewCropViewModel>();
        if (answer.Seam.Available)
        {
            if (answer.Seam.Crops.Count != WpdCameraAgentProtocolV3.SeamViewCropCount || answer.Seam.Point is null)
                return null;
            try
            {
                for (var index = 0; index < answer.Seam.Crops.Count; index++)
                    crops.Add(new WpdSeamReviewCropViewModel(answer.Seam.Crops[index], answer.Cell, index, image));
            }
            catch (Exception exception) when (exception is ArgumentException or InvalidOperationException or NotSupportedException)
            {
                return null;
            }
        }

        return new WpdSeamReviewViewModel(answer, answer.Labels!, answer.Notices!, image, crops);
    }

    /// <summary>The identity check: run, composite digest and size are the result's own. Nothing else of the answer is judged here.</summary>
    internal static bool Matches([NotNullWhen(true)] WpdV3SeamView? answer, string runId, string jpegSha256, int pixelWidth, int pixelHeight) =>
        answer is { Present: true, Labels: not null, Notices: not null } &&
        string.Equals(answer.RunId, runId, StringComparison.Ordinal) &&
        string.Equals(answer.JpegSha256, jpegSha256, StringComparison.OrdinalIgnoreCase) &&
        answer.Width == pixelWidth && answer.Height == pixelHeight;

    /// <summary>Raised when the view is asked to centre on <see cref="SeamPoint"/>; the window scrolls once its layout is current.</summary>
    public event EventHandler? CenterRequested;

    public string OpenLabel => _labels.Open;
    public string Title => _view.Title;
    public IReadOnlyList<string> Help => _view.Help;
    public IReadOnlyList<string> Summary => _view.Summary;
    public IReadOnlyList<string> Lines => _view.Lines;
    public bool HasLines => _view.Lines.Count > 0;
    public WpdV3SeamViewLabels Labels => _labels;

    /// <summary>The Agent's sentence that says why the seam cannot be looked at; empty when it can.</summary>
    public string Reason => _view.Seam.Available ? string.Empty : _view.Seam.Reason;

    public bool HasReason => Reason.Length > 0;
    public bool SeamAvailable => _view.Seam.Available;
    public WpdV3SeamViewPoint? SeamPoint => _view.Seam.Point;
    public string Notice => _notice;

    public ImageSource Image => _image;
    public IReadOnlyList<WpdSeamReviewCropViewModel> Crops => _crops;

    /// <summary>The Agent's cell of a crop and the gap between cells, for crops shown outside this window.</summary>
    internal WpdV3SeamViewCell Cell => _view.Cell;

    /// <summary>
    /// The same three crops again, cut from the same picture, for the result screen (#446): a set of its own, so that what the window does
    /// with its crops (the DPI, the seam line) does not change what the result screen shows. Empty when the seam cannot be looked at.
    /// </summary>
    internal IReadOnlyList<WpdSeamReviewCropViewModel> MakeCrops()
    {
        if (!_view.Seam.Available)
            return [];
        var crops = new WpdSeamReviewCropViewModel[_view.Seam.Crops.Count];
        for (var index = 0; index < crops.Length; index++)
            crops[index] = new WpdSeamReviewCropViewModel(_view.Seam.Crops[index], _view.Cell, index, _image);
        return crops;
    }

    public WpdSeamReviewMode Mode => _cropsShown ? WpdSeamReviewMode.Crops : _zoomMode;
    public bool IsFit => Mode == WpdSeamReviewMode.Fit;
    public bool IsActual => Mode == WpdSeamReviewMode.Actual;
    public bool IsTwice => Mode == WpdSeamReviewMode.Twice;
    public bool IsCropsShown => _cropsShown;
    public bool IsPictureShown => !_cropsShown;

    /// <summary>The toggle's own words: the Agent's crops button, or its way back while the crops are shown.</summary>
    public string CropsLabel => _cropsShown ? _labels.CropsBack : _labels.Crops;

    /// <summary>The picture drawn at its native size in the window's units: one picture pixel is one device pixel at zoom 1.</summary>
    public double ImageWidth => WpdSeamReviewScale.ToUnits(_image.PixelWidth, _dpiX);

    public double ImageHeight => WpdSeamReviewScale.ToUnits(_image.PixelHeight, _dpiY);

    /// <summary>1 for 100%, 2 for 200%, and the fitting factor (never above 1) for the whole picture.</summary>
    public double Zoom => _zoomMode switch
    {
        WpdSeamReviewMode.Actual => 1,
        WpdSeamReviewMode.Twice => 2,
        _ => FitFactor,
    };

    /// <summary>Nothing is interpolated when a pixel is drawn once or twice; only a picture shrunk to fit is smoothed.</summary>
    public BitmapScalingMode ScalingMode => Zoom >= 1 ? BitmapScalingMode.NearestNeighbor : BitmapScalingMode.HighQuality;

    /// <summary>
    /// The seam line is drawn over the picture on the screen only while a person has asked for it and the Agent says there is a seam
    /// column. It is never part of the saved composite or of anything exported (#351, #418; ADR-0050 owner's decision 12).
    /// </summary>
    public bool IsSeamLineVisible => _seamLineShown && SeamAvailable;

    /// <summary>The seam line's button: the Agent's word for showing it, or for hiding it while it is shown.</summary>
    public string SeamLineLabel => _seamLineShown ? _labels.SeamHide : _labels.SeamShow;

    /// <summary>Where the line crosses the whole picture, in the picture's units before the zoom (the Agent's column, never recomputed).</summary>
    public double SeamLineX => WpdSeamReviewScale.SeamLineCenter(_view.Seam.Column, _dpiX);

    /// <summary>One device pixel at the zoom in use, in the picture's units before the zoom.</summary>
    public double SeamLineThickness => WpdSeamReviewScale.LineThickness(_dpiX, Zoom);

    public double CropGapUnits => WpdSeamReviewScale.ToUnits(_view.Cell.Gap, _dpiX);

    public ICommand FitCommand => _fit;
    public ICommand ActualCommand => _actual;
    public ICommand TwiceCommand => _twice;
    public ICommand ToSeamCommand => _toSeam;
    public ICommand ToggleCropsCommand => _toggleCrops;
    public ICommand ToggleSeamLineCommand => _toggleSeamLine;

    private double FitFactor => _viewportWidth <= 0 || _viewportHeight <= 0
        ? 1
        : WpdSeamReviewScale.FitFactor(_image.PixelWidth, _image.PixelHeight, _dpiX, _dpiY, _viewportWidth, _viewportHeight);

    /// <summary>The window's DPI scale on the screen it is on (1.0 is 96 dpi). A value that is not a positive number is ignored.</summary>
    internal void SetDpi(double dpiScaleX, double dpiScaleY)
    {
        if (!(dpiScaleX > 0 && dpiScaleY > 0) || double.IsInfinity(dpiScaleX) || double.IsInfinity(dpiScaleY))
            return;
        _dpiX = dpiScaleX;
        _dpiY = dpiScaleY;
        foreach (var crop in _crops)
            crop.SetDpi(dpiScaleX, dpiScaleY);
        OnPropertyChanged(string.Empty);
    }

    internal void SetViewport(double width, double height)
    {
        _viewportWidth = width;
        _viewportHeight = height;
        OnPropertyChanged(nameof(Zoom));
        OnPropertyChanged(nameof(ScalingMode));
        OnPropertyChanged(nameof(SeamLineThickness));
    }

    /// <summary>Back to what the window shows when it opens.</summary>
    internal void Reset()
    {
        _zoomMode = WpdSeamReviewMode.Fit;
        _cropsShown = false;
        _seamLineShown = false;
        _notice = _notices.Initial;
        Changed();
    }

    /// <summary>The scroll offsets that put the seam point in the middle of the viewport at the current scale; null without a point.</summary>
    internal (double Horizontal, double Vertical)? CenteredOffsets(double viewportWidth, double viewportHeight,
        double scrollableWidth, double scrollableHeight)
    {
        if (_view.Seam.Point is not { } point)
            return null;
        return (WpdSeamReviewScale.CenteredOffset(point.X, _dpiX, Zoom, viewportWidth, scrollableWidth),
            WpdSeamReviewScale.CenteredOffset(point.Y, _dpiY, Zoom, viewportHeight, scrollableHeight));
    }

    private void ChooseZoom(WpdSeamReviewMode mode)
    {
        LeaveCrops();
        _zoomMode = mode;
        Changed();
    }

    // The point is where the Agent says the seam is, and the view is centred on it at the scale in use. The scale is never changed,
    // as in the development review window (still_review_main.cpp, Command, id 103): the crops are left, then the view is centred
    // and clamped. When the whole picture is shown there is nothing to scroll, so the request moves nothing.
    private void GoToSeam()
    {
        if (!SeamAvailable)
            return;
        LeaveCrops();
        Changed();
        CenterRequested?.Invoke(this, EventArgs.Empty);
    }

    private void ToggleCrops()
    {
        if (!SeamAvailable)
            return;
        if (_cropsShown)
        {
            LeaveCrops();
        }
        else
        {
            _cropsShown = true;
            _notice = _notices.CropsShown;
        }

        Changed();
    }

    // As the development review window's seam line command (still_review_main.cpp, Command, id 130): the line is switched and nothing
    // else is. The crops stay when they are shown (only ids 130, 131 and the crops button do not leave them), the scale is kept, and the
    // line stays on while the scale or the view changes.
    private void ToggleSeamLine()
    {
        if (!SeamAvailable)
            return;
        _seamLineShown = !_seamLineShown;
        _notice = _seamLineShown ? _notices.SeamShown : _notices.SeamHidden;
        Changed();
    }

    private void LeaveCrops()
    {
        if (!_cropsShown)
            return;
        _cropsShown = false;
        _notice = _notices.CropsBack;
    }

    private void Changed()
    {
        foreach (var crop in _crops)
            crop.SetSeamLineVisible(IsSeamLineVisible);
        OnPropertyChanged(string.Empty);
        _toSeam.NotifyCanExecuteChanged();
        _toggleCrops.NotifyCanExecuteChanged();
        _toggleSeamLine.NotifyCanExecuteChanged();
    }
}
