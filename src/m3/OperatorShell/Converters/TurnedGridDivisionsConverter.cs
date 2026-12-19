using System.Globalization;
using System.Windows;
using System.Windows.Data;

namespace A0CameraStitcher.M3.OperatorShell.Converters;

/// <summary>
/// Gives the number of divisions a live-grid overlay draws in the picture's own coordinates, so that the number of lines a person sees on
/// the screen is the number that was set whatever the picture is turned by. The overlay lies in the grid that is turned with the picture,
/// so at 90 and 270 degrees its columns are seen as rows and its rows as columns; for such a turn the two counts are exchanged here.
/// The values are (column divisions, row divisions, picture angle in degrees). The parameter is "columns" or "rows": which count the
/// bound property takes. A value that is not a number gives back <see cref="DependencyProperty.UnsetValue"/>, so that the property falls
/// back to the style's own binding.
/// </summary>
public sealed class TurnedGridDivisionsConverter : IMultiValueConverter
{
    public object Convert(object[] values, Type targetType, object parameter, CultureInfo culture)
    {
        if (values is not [int columnDivisions, int rowDivisions, double angle] || double.IsNaN(angle) || double.IsInfinity(angle))
            return DependencyProperty.UnsetValue;

        var quarterTurns = (int)Math.Round(angle / 90.0, MidpointRounding.AwayFromZero);
        var sideways = Math.Abs(quarterTurns % 2) == 1;
        var wantsColumns = string.Equals(parameter as string, "columns", StringComparison.Ordinal);
        return wantsColumns == sideways ? rowDivisions : columnDivisions;
    }

    public object[] ConvertBack(object value, Type[] targetTypes, object parameter, CultureInfo culture) =>
        throw new NotSupportedException("The number of divisions is one-way (view model -> view) only.");
}
