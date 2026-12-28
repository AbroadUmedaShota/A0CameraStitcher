using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>A pixel of the JPEG of a frame: 0 to width - 1, 0 to height - 1.</summary>
internal readonly record struct WpdAfPixel(int X, int Y);

/// <summary>
/// A person's click on the picture of one camera: the camera's alias and the position in the picture, in pixels of the JPEG it shows
/// (the position the window reads from the picture's grid). Nothing else is known when the click is made.
/// </summary>
internal sealed record WpdAfClick(string Alias, double X, double Y);

/// <summary>
/// A person's first click on the joined picture (#442): the position in the picture, in pixels of the JPEG it shows (the position the window
/// reads from the picture's grid). It names no camera: the Agent decides where each camera's frame goes.
/// </summary>
internal sealed record WpdJoinedAfClick(double X, double Y);

/// <summary>The line and the reason the Agent gave for one camera of the joined picture, with the camera's name. Both are the Agent's sentences as they came.</summary>
public sealed record WpdJoinedAfCameraRow(string Alias, string Line, string Reason);

/// <summary>A rectangle of the picture, in pixels of its JPEG, as the overlay of a pane places it.</summary>
public readonly record struct WpdAfRectView(double Left, double Top, double Width, double Height);

/// <summary>
/// How the frame of a camera, on the joined picture and on a camera's own picture, looks and is named (#442). The colour copies the three
/// values of the focus mark that the Agent gives with the frame (the mark of the body's own focus report, never a measure of optical focus):
/// true is green, false is red and null is grey. Nothing here decides whether a camera is in focus, and no sentence says so; the names say
/// what the body reported, and the colour is never the only carrier of that (ADR-0050 decision (f): the judgement is the Agent's, the
/// window copies it). A name says the side of the camera, never its alias.
/// </summary>
internal static class WpdJoinedAfFrameLook
{
    /// <summary>The body marked the frame as in focus.</summary>
    public const string MarkedStroke = "#00E600";

    /// <summary>The body did not mark the frame as in focus.</summary>
    public const string UnmarkedStroke = "#FF3C3C";

    /// <summary>The mark could not be read.</summary>
    public const string UnknownStroke = "#A0A0A0";

    /// <summary>The place that was asked for: a white dotted frame, whatever the mark says.</summary>
    public const string RequestedStroke = "#FFFFFF";

    public static string StrokeOf(bool? focusMark) => focusMark switch
    {
        true => MarkedStroke,
        false => UnmarkedStroke,
        _ => UnknownStroke,
    };

    /// <summary>
    /// The side a camera is drawn at, in words. <paramref name="cameraIndex"/> is the camera's place in the Agent's answer, which lists the
    /// cameras in the order of <c>hello</c>. The index 0 is the left camera and every other index is the right one. ※Assumption, the same as
    /// the Agent's own sentences for the joined picture (<c>LiveAfJoinedEdgeText</c>: <c>second = index != 0</c>); to be confirmed on the rig
    /// (H1).
    /// </summary>
    public static string SideOf(int cameraIndex) => cameraIndex == 0 ? "左" : "右";

    /// <summary>The name of a camera's frame for a screen reader, with the focus mark in words. A screen gives it only to a frame that is drawn.</summary>
    public static string NameOf(int cameraIndex, bool? focusMark) => NameOf(SideOf(cameraIndex), focusMark);

    /// <summary>
    /// The same name for a side word that is already known (#463): the side of the camera in the layout the Agent answered, which is not
    /// its place in the Agent's list once the two are swapped. The wording is the same, so a layout of the old order gives the same names.
    /// </summary>
    public static string NameOf(string sideWord, bool? focusMark) => focusMark switch
    {
        true => $"{sideWord}のカメラの AF 枠（本体の合焦の印: あり）",
        false => $"{sideWord}のカメラの AF 枠（本体の合焦の印: なし）",
        _ => $"{sideWord}のカメラの AF 枠（本体の合焦の印: 読み取れません）",
    };

    /// <summary>What the colour of the frame means, in words. A screen gives it only to a frame that is drawn.</summary>
    public static string HelpOf(bool? focusMark) => focusMark switch
    {
        true => "緑の枠: 本体が合焦の印を出しています。",
        false => "赤の枠: 本体は合焦の印を出していません。",
        _ => "灰色の枠: 本体の合焦の印を読み取れませんでした。",
    };

    /// <summary>The name of the frame of the place that was asked for.</summary>
    public const string RequestedName = "クリックした位置の枠（白の点線）";
}

/// <summary>
/// The click that brings the window to the front (<c>WM_MOUSEACTIVATE</c> for a left button press on the client area) is not a click on a
/// picture: over a picture of the AF area move it is eaten, as the development window does (<c>AfMouseActivate</c> in
/// <c>wpd_dual_preview_af_ui.hpp</c>). The message carries the hit-test code in its low word and the mouse message in its high word.
/// </summary>
internal static class WpdAfActivationClick
{
    public const int MessageMouseActivate = 0x0021;
    public const int ActivateAndEat = 2;
    private const int HitTestClient = 1;
    private const int MessageLeftButtonDown = 0x0201;

    public static bool IsEaten(bool windowIsActive, long mouseActivateParam, bool overPicture) =>
        !windowIsActive && overPicture &&
        (mouseActivateParam & 0xFFFF) == HitTestClient && ((mouseActivateParam >> 16) & 0xFFFF) == MessageLeftButtonDown;
}

/// <summary>
/// Which pixel of a frame's JPEG a click on its picture hits (#351, #426). The rounding is the one of
/// <c>LiveAfJpegPixelFromDisplay</c> in <c>src/phase0/include/a0/phase0/experimental/live_af_area.hpp</c>: the pixel that holds the middle of
/// the clicked display pixel, computed in whole numbers. The table <c>tests/fixtures/live-af-area/jpeg-pixel-from-display.json</c> holds the
/// same inputs and answers for that function and for this one, so the expression is fixed on both sides. The table does not say which path
/// a click takes in the development window.
/// </summary>
internal static class WpdAfClickPixel
{
    /// <summary>
    /// The click (<paramref name="clickX"/>, <paramref name="clickY"/>) on a picture drawn into the rectangle of the given left, top, width and
    /// height (display pixels), as a pixel of a JPEG of <paramref name="jpegWidth"/> by <paramref name="jpegHeight"/>. Null for a click outside
    /// the picture and for a size that is not positive.
    /// </summary>
    public static WpdAfPixel? FromDisplay(
        int pictureLeft, int pictureTop, int pictureWidth, int pictureHeight,
        int clickX, int clickY, int jpegWidth, int jpegHeight)
    {
        if (pictureWidth <= 0 || pictureHeight <= 0 || jpegWidth <= 0 || jpegHeight <= 0)
        {
            return null;
        }

        var offsetX = (long)clickX - pictureLeft;
        var offsetY = (long)clickY - pictureTop;
        if (offsetX < 0 || offsetX >= pictureWidth || offsetY < 0 || offsetY >= pictureHeight)
        {
            return null;
        }

        return new WpdAfPixel(ToPixel(offsetX, pictureWidth, jpegWidth), ToPixel(offsetY, pictureHeight, jpegHeight));
    }

    /// <summary>
    /// A click at a position of a picture that is laid out in the pixels of its own JPEG (the pane of the capture screen: a grid of the
    /// JPEG's size holds the image, and a viewbox scales both, so the position the screen reports is in JPEG pixels whatever the window
    /// size, the DPI or the scale). That is the display of <see cref="FromDisplay"/> at the JPEG's own size, where the clicked display pixel
    /// is the whole part of the position. Null for a position outside the picture or one that is not a number.
    /// </summary>
    public static WpdAfPixel? FromJpegPosition(double x, double y, int jpegWidth, int jpegHeight)
    {
        if (!double.IsFinite(x) || !double.IsFinite(y) || x < 0 || y < 0 || x >= jpegWidth || y >= jpegHeight)
        {
            return null;
        }

        return FromDisplay(0, 0, jpegWidth, jpegHeight, (int)Math.Floor(x), (int)Math.Floor(y), jpegWidth, jpegHeight);
    }

    // The middle of the display pixel, in the units of the JPEG, cut to a whole number: ((2 * offset + 1) * space) / (2 * display). Both
    // factors are below 2^32 and 2^31, so the product stays inside a 64-bit number.
    private static int ToPixel(long offset, long display, long space) => (int)((2 * offset + 1) * space / (2 * display));
}
