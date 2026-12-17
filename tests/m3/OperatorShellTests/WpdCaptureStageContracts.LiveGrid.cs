using System.IO;
using System.Reflection;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Controls;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;
using WpdDisplayPreferences = A0CameraStitcher.M3.Foundation.WpdDisplayPreferences;
using WpdDisplayPreferencesStore = A0CameraStitcher.M3.Foundation.WpdDisplayPreferencesStore;
using WpdGridLineColor = A0CameraStitcher.M3.Foundation.WpdGridLineColor;

// The grid over the live pictures of the two-camera capture screen (#459). It is a display aid for seeing whether a drawing lies straight:
// it is off at every first launch, drawn over the joined picture and over each camera's picture (one set of settings for all of them), takes
// no click, never reaches the magnifier, and sends and saves nothing but its own small preferences file. The line positions and the thickness
// are numbers that need no window; the window tests check what the screen does with them.
internal static partial class WpdCaptureStageContracts
{
    // The groups that open no window (--wpd-live-grid): they can run while an operator app is open.
    public static async Task RunLiveGridAsync()
    {
        LiveGridLinePositions();
        LiveGridLayoutAtFirstValues();
        LiveGridThicknessIsExactOnTheScreen();
        LiveGridLinesSitOnPixels();
        LiveGridScreenMaps();
        LiveGridFitRect();
        LiveGridDefaultsAndRanges();
        LiveGridChangesAreWritten();
        LiveGridResetKeepsTheSwitch();
        LiveGridSaveFailureStopsNothing();
        LiveGridStageKeepsItsValues();
        await LiveGridSendsNothingAsync();
        LiveGridFitsPictureNeedsAPicture();
        LiveGridSources();
    }

    private static bool LiveGridNear(double left, double right, double tolerance = 1e-6) => Math.Abs(left - right) <= tolerance;

    // N lines make N + 1 equal parts, from one line to ninety-nine, and a length or a number of parts that cannot be cut has no line.
    private static void LiveGridLinePositions()
    {
        var single = GridLineLayout.LinePositions(100, 2);
        Check.True(single.Count == 1 && single[0] == 50, "One line cuts the length into two equal parts.");

        var many = GridLineLayout.LinePositions(1000, 100);
        Check.Equal(99, many.Count);
        for (var index = 0; index < many.Count; index++)
            Check.True(LiveGridNear(many[index], 10.0 * (index + 1)), $"Line {index + 1} of 99 is at {10 * (index + 1)}.");

        for (var count = 1; count <= 99; count++)
        {
            var positions = GridLineLayout.LinePositions(1920, count + 1);
            Check.Equal(count, positions.Count);
            var gap = 1920.0 / (count + 1);
            var previous = 0.0;
            foreach (var position in positions)
            {
                Check.True(LiveGridNear(position - previous, gap, 1e-9), $"{count} lines: the parts are equal.");
                previous = position;
            }

            Check.True(LiveGridNear(1920 - previous, gap, 1e-9), $"{count} lines: the last part is as wide as the others.");
        }

        foreach (var divisions in new[] { 1, 0, -3 })
            Check.Equal(0, GridLineLayout.LinePositions(100, divisions).Count);
        foreach (var length in new[] { 0.0, -1.0, double.NaN, double.PositiveInfinity })
            Check.Equal(0, GridLineLayout.LinePositions(length, 5).Count);

        Console.WriteLine("  wpd-live-grid N lines make N + 1 equal parts, from 1 to 99 lines");
    }

    // With no map of the screen and thickness 1 the lines are where the composition grid always put them (Round(position) + 0.5), vertical
    // lines first, then the horizontal ones, then the two diagonals.
    private static void LiveGridLayoutAtFirstValues()
    {
        var area = new Size(1920, 1080);
        var set = GridLineLayout.Layout(area, 12, 8, false, 1, GridScreenMap.Identity);
        Check.Equal(18, set.Lines.Count);
        Check.True(set.DrawnThickness == 1, "Thickness 1 without an enlargement is drawn 1 wide.");
        for (var index = 1; index < 12; index++)
        {
            var line = set.Lines[index - 1];
            var x = Math.Round(1920.0 * index / 12) + 0.5;
            Check.True(line.From == new Point(x, 0) && line.To == new Point(x, 1080), $"Vertical line {index} is the full height at Round + 0.5.");
        }

        for (var index = 1; index < 8; index++)
        {
            var line = set.Lines[11 + index - 1];
            var y = Math.Round(1080.0 * index / 8) + 0.5;
            Check.True(line.From == new Point(0, y) && line.To == new Point(1920, y), $"Horizontal line {index} is the full width at Round + 0.5.");
        }

        // 99 lines each way: 198 lines, and the two diagonals make 200.
        var most = GridLineLayout.Layout(area, 100, 100, false, 1, GridScreenMap.Identity);
        Check.Equal(198, most.Lines.Count);
        var mostWithDiagonals = GridLineLayout.Layout(area, 100, 100, true, 1, GridScreenMap.Identity);
        Check.Equal(200, mostWithDiagonals.Lines.Count);

        // One line each way: one vertical, one horizontal, and with the diagonals four.
        var least = GridLineLayout.Layout(area, 2, 2, false, 1, GridScreenMap.Identity);
        Check.Equal(2, least.Lines.Count);
        Check.True(least.Lines[0].From == new Point(960.5, 0) && least.Lines[1].From == new Point(0, 540.5), "The one line each way is in the middle.");
        var leastWithDiagonals = GridLineLayout.Layout(area, 2, 2, true, 1, GridScreenMap.Identity);
        Check.Equal(4, leastWithDiagonals.Lines.Count);

        // The diagonals run corner to corner, and are not moved.
        var diagonals = leastWithDiagonals.Lines.Skip(2).ToArray();
        Check.True(diagonals[0].From == new Point(0, 0) && diagonals[0].To == new Point(1920, 1080), "The first diagonal runs from the top left to the bottom right.");
        Check.True(diagonals[1].From == new Point(1920, 0) && diagonals[1].To == new Point(0, 1080), "The second diagonal runs from the top right to the bottom left.");

        // No division of the picture has no line, and only the diagonals when they are asked for.
        Check.Equal(0, GridLineLayout.Layout(area, 1, 1, false, 1, GridScreenMap.Identity).Lines.Count);
        Check.Equal(2, GridLineLayout.Layout(area, 1, 1, true, 1, GridScreenMap.Identity).Lines.Count);

        // Nothing is drawn on an area or with a thickness that is not a size.
        Check.Equal(0, GridLineLayout.Layout(new Size(0, 100), 12, 8, true, 1, GridScreenMap.Identity).Lines.Count);
        Check.Equal(0, GridLineLayout.Layout(area, 12, 8, true, 0, GridScreenMap.Identity).Lines.Count);
        Check.Equal(0, GridLineLayout.Layout(area, 12, 8, true, double.NaN, GridScreenMap.Identity).Lines.Count);

        Console.WriteLine("  wpd-live-grid the lines are where the composition grid put them: 1 and 99 lines, with and without the diagonals");
    }

    // A line is exactly as thick on the screen as it was asked to be, however much the picture is enlarged.
    private static void LiveGridThicknessIsExactOnTheScreen()
    {
        foreach (var scale in new[] { 0.35, 0.5, 1.0, 1.25, 2.0, 2.6666667, 3.5, 7.0 })
        {
            var map = new GridScreenMap(scale, scale, 0, 0, true);
            for (var thickness = 1; thickness <= 10; thickness++)
            {
                var set = GridLineLayout.Layout(new Size(640, 424), 12, 8, true, thickness, map);
                Check.True(LiveGridNear(set.DrawnThickness * scale, thickness, 1e-9),
                    $"Thickness {thickness} at an enlargement of {scale} is {thickness} pixels on the screen.");
            }
        }

        foreach (var scale in new[] { 0.0, -1.0, double.NaN, double.PositiveInfinity })
            Check.True(GridLineLayout.DrawnThickness(3, scale) == 3, $"An enlargement of {scale} counts as none.");
        Check.True(GridLineLayout.DrawnThickness(4, 2) == 2 && GridLineLayout.DrawnThickness(4, 0.5) == 8, "A picture shown larger gets a thinner line, a smaller one a thicker line.");

        Console.WriteLine("  wpd-live-grid the thickness on the screen is the thickness asked for, at every enlargement");
    }

    // With a map that only scales and moves, each line is put on the pixel boundary of the screen: the middle of a pixel for an odd
    // thickness, a boundary for an even one. A map that is not snapped leaves the positions where they are.
    private static void LiveGridLinesSitOnPixels()
    {
        var map = new GridScreenMap(2.0, 3.0, 10.3, 5.7, true);
        foreach (var thickness in new[] { 1, 2, 3, 4, 5, 10 })
        {
            var odd = thickness % 2 == 1;
            var set = GridLineLayout.Layout(new Size(640, 424), 12, 8, false, thickness, map);
            Check.Equal(18, set.Lines.Count);
            for (var index = 0; index < set.Lines.Count; index++)
            {
                var line = set.Lines[index];
                var device = index < 11 ? (line.From.X * map.ScaleX) + map.OriginX : (line.From.Y * map.ScaleY) + map.OriginY;
                var fraction = device - Math.Floor(device);
                var onPixel = odd ? LiveGridNear(fraction, 0.5, 1e-9) : fraction < 1e-9 || fraction > 1 - 1e-9;
                Check.True(onPixel, $"Thickness {thickness}: line {index + 1} sits on the {(odd ? "middle of a pixel" : "pixel boundary")} of the screen.");
            }
        }

        var loose = GridLineLayout.Layout(new Size(640, 424), 12, 8, false, 1, new GridScreenMap(2, 2, 0.3, 0.3, false));
        for (var index = 1; index < 12; index++)
            Check.True(loose.Lines[index - 1].From.X == 640.0 * index / 12, "A map that cannot be snapped leaves the lines at their positions.");

        Console.WriteLine("  wpd-live-grid the lines sit on the pixels of the screen at an odd or an even thickness");
    }

    private static void LiveGridScreenMaps()
    {
        var moved = GridScreenMap.FromAxes(new Point(10, 20), new Point(12, 20), new Point(10, 21.5));
        Check.True(moved.Snaps && moved.ScaleX == 2 && moved.ScaleY == 1.5 && moved.OriginX == 10 && moved.OriginY == 20,
            "A map that only scales and moves keeps its scale and origin, and snaps.");
        Check.True(LiveGridNear(moved.Scale, Math.Sqrt(3)), "The scale for a thickness is the geometric mean of the two scales.");

        var angle = Math.PI / 6;
        var (cos, sin) = (Math.Cos(angle), Math.Sin(angle));
        var turned = GridScreenMap.FromAxes(new Point(5, 5), new Point(5 + (2 * cos), 5 + (2 * sin)), new Point(5 - (2 * sin), 5 + (2 * cos)));
        Check.True(!turned.Snaps && LiveGridNear(turned.Scale, 2, 1e-9), "A turned map keeps its scale and does not snap.");

        var broken = new[]
        {
            GridScreenMap.FromAxes(new Point(double.NaN, 0), new Point(1, 0), new Point(0, 1)),
            GridScreenMap.FromAxes(new Point(0, 0), new Point(double.PositiveInfinity, 0), new Point(0, 1)),
            GridScreenMap.FromAxes(new Point(1, 1), new Point(1, 1), new Point(1, 1)),
        };
        Check.True(broken.All(map => map == GridScreenMap.Identity), "A map that is not a finite, flat-free map is the identity.");

        var shifted = new GridScreenMap(2, 3, 10, 20, true).Shifted(5, 7);
        Check.True(shifted.OriginX == 20 && shifted.OriginY == 41 && shifted.ScaleX == 2 && shifted.ScaleY == 3 && shifted.Snaps,
            "A part of the element that starts at (5, 7) has its origin moved by that much, enlarged.");

        var same = new GridScreenMap(2, 2, 10, 10, true);
        Check.True(GridScreenMap.IsSame(same, same with { OriginX = 10.0001, ScaleX = 2.0001 }), "A difference of a ten-thousandth is not a change.");
        Check.False(GridScreenMap.IsSame(same, same with { ScaleX = 2.01 }), "A change of the scale is a change.");
        Check.False(GridScreenMap.IsSame(same, same with { OriginY = 11 }), "A change of the origin is a change.");
        Check.False(GridScreenMap.IsSame(same, same with { Snaps = false }), "A change of snapping is a change.");

        Console.WriteLine("  wpd-live-grid the map from the element to the screen");
    }

    // A picture that is shown with Stretch=Uniform fills the largest centred rectangle that fits; the grid of a plain picture covers just that.
    private static void LiveGridFitRect()
    {
        var wide = GridLineLayout.FitRect(new Size(1000, 500), new Size(4, 3));
        Check.True(LiveGridNear(wide.Height, 500) && LiveGridNear(wide.Width / wide.Height, 4.0 / 3, 1e-9) &&
                   LiveGridNear(wide.Y, 0) && LiveGridNear(wide.X, (1000 - wide.Width) / 2),
            "A 4:3 picture in a wide area is as tall as the area and centred across.");
        var tall = GridLineLayout.FitRect(new Size(300, 900), new Size(4, 3));
        Check.True(LiveGridNear(tall.Width, 300) && LiveGridNear(tall.Width / tall.Height, 4.0 / 3, 1e-9) &&
                   LiveGridNear(tall.X, 0) && LiveGridNear(tall.Y, (900 - tall.Height) / 2),
            "A 4:3 picture in a tall area is as wide as the area and centred down.");
        var exact = GridLineLayout.FitRect(new Size(640, 424), new Size(320, 212));
        Check.True(LiveGridNear(exact.X, 0) && LiveGridNear(exact.Y, 0) && LiveGridNear(exact.Width, 640) && LiveGridNear(exact.Height, 424),
            "A picture with the shape of the area fills it.");

        Check.True(GridLineLayout.FitRect(new Size(0, 100), new Size(4, 3)).IsEmpty, "An area with no width has no fit.");
        Check.True(GridLineLayout.FitRect(new Size(100, 100), new Size(0, 3)).IsEmpty, "A picture with no width has no fit.");
        Check.True(GridLineLayout.FitRect(new Size(100, 100), new Size(double.PositiveInfinity, 3)).IsEmpty, "A picture of infinite size has no fit.");
        Check.True(GridLineLayout.FitRect(new Size(double.PositiveInfinity, 100), new Size(4, 3)).IsEmpty, "An area of infinite size has no fit.");

        Console.WriteLine("  wpd-live-grid the part of an area that a plain picture shows");
    }

    private static (DirectoryInfo Root, WpdDisplayPreferencesStore Store, string StorePath) LiveGridStoreIn(string prefix)
    {
        var root = Directory.CreateTempSubdirectory(prefix);
        var path = System.IO.Path.Combine(root.FullName, "A0CameraStitcher", "operator-wpd-preferences", WpdDisplayPreferencesStore.FileName);
        return (root, new WpdDisplayPreferencesStore(path), path);
    }

    // The first values, the ranges, and the colours the picker offers.
    private static void LiveGridDefaultsAndRanges()
    {
        var (root, store, path) = LiveGridStoreIn("a0-wpd-live-grid-defaults-");
        try
        {
            var grid = new LiveGridViewModel(store);
            Check.False(grid.IsShown, "The grid is off at the first launch.");
            Check.True(grid.HorizontalLineCount == 7 && grid.VerticalLineCount == 11 && grid.Thickness == 1 && !grid.ShowDiagonals &&
                       grid.ColorName == nameof(WpdGridLineColor.YellowGreen), "The first values are 7 horizontal lines, 11 vertical lines, thickness 1, no diagonals, yellow green.");
            Check.True(grid.ColumnDivisions == 12 && grid.RowDivisions == 8, "N lines make N + 1 parts.");
            Check.False(grid.IsSettingsOpen, "The settings are closed.");
            Check.True(grid.LastSaveSucceeded, "Nothing failed to be saved.");
            Check.False(File.Exists(path), "Reading the preferences writes nothing.");
            Check.True(LiveGridViewModel.MinimumLines == 1 && LiveGridViewModel.MaximumLines == 99 &&
                       LiveGridViewModel.MinimumThickness == 1 && LiveGridViewModel.MaximumThickness == 10, "The ranges are 1 to 99 lines and 1 to 10 thickness.");

            var options = grid.ColorOptions;
            Check.True(options.Select(option => option.Name).SequenceEqual(["White", "Black", "Red", "LightBlue", "YellowGreen"]) &&
                       options.Select(option => option.Text).SequenceEqual(["白", "黒", "赤", "水色", "黄緑"]),
                "The picker offers white, black, red, light blue and yellow green, in that order.");

            Check.True(grid.OpenSettingsCommand.CanExecute(null), "The settings can be opened.");
            grid.OpenSettingsCommand.Execute(null);
            Check.True(grid.IsSettingsOpen, "The settings command opens them.");
            Check.False(File.Exists(path), "Opening the settings writes nothing.");

            Check.Throws<ArgumentNullException>(() => _ = new LiveGridViewModel(null!));

            // A number outside the range is brought into it, and the box that shows the typed number is told the kept one.
            var raised = new List<string>();
            grid.PropertyChanged += (_, arguments) => raised.Add(arguments.PropertyName ?? string.Empty);
            grid.HorizontalLineCount = 0;
            Check.True(grid.HorizontalLineCount == 1 && grid.RowDivisions == 2, "0 horizontal lines is 1.");
            grid.HorizontalLineCount = 100;
            Check.True(grid.HorizontalLineCount == 99 && grid.RowDivisions == 100, "100 horizontal lines is 99.");
            grid.HorizontalLineCount = -5;
            Check.True(grid.HorizontalLineCount == 1, "-5 horizontal lines is 1.");
            grid.VerticalLineCount = 1000;
            Check.True(grid.VerticalLineCount == 99 && grid.ColumnDivisions == 100, "1000 vertical lines is 99.");
            grid.VerticalLineCount = 0;
            Check.True(grid.VerticalLineCount == 1 && grid.ColumnDivisions == 2, "0 vertical lines is 1.");
            grid.Thickness = 0;
            Check.True(grid.Thickness == 1, "Thickness 0 is 1.");
            grid.Thickness = 11;
            Check.True(grid.Thickness == 10, "Thickness 11 is 10.");
            grid.Thickness = -1;
            Check.True(grid.Thickness == 1, "Thickness -1 is 1.");
            Check.True(raised.Contains(nameof(LiveGridViewModel.RowDivisions)) && raised.Contains(nameof(LiveGridViewModel.ColumnDivisions)),
                "A change of the lines tells the parts changed.");

            raised.Clear();
            grid.Thickness = 10;
            grid.Thickness = 50;
            Check.True(grid.Thickness == 10 && raised.Count(name => name == nameof(LiveGridViewModel.Thickness)) == 2,
                "A number that is brought back to the value it already had still tells the box what to show.");
            raised.Clear();
            grid.HorizontalLineCount = 99;
            grid.HorizontalLineCount = 500;
            Check.True(grid.HorizontalLineCount == 99 && raised.Count(name => name == nameof(LiveGridViewModel.HorizontalLineCount)) == 2,
                "The same holds for the count of lines.");

            // A colour is chosen by its name; a name that is not a colour is ignored and the picker is told what it should show.
            grid.ColorName = "Red";
            Check.Equal("Red", grid.ColorName);
            foreach (var wrong in new[] { "Purple", "3", "red", "", "  " })
            {
                grid.ColorName = wrong;
                Check.Equal("Red", grid.ColorName);
            }

            grid.ColorName = null!;
            Check.Equal("Red", grid.ColorName);
        }
        finally
        {
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-live-grid the first values, the ranges and the colours");
    }

    // Every change is written; a rebuilt view model starts with what was written.
    private static void LiveGridChangesAreWritten()
    {
        var (root, store, path) = LiveGridStoreIn("a0-wpd-live-grid-written-");
        try
        {
            var grid = new LiveGridViewModel(store);
            void Expect(string after, WpdDisplayPreferences expected)
            {
                Check.True(File.Exists(path), $"After {after} the file is written.");
                Check.Equal(expected, store.Load());
                Check.Equal(expected, grid.Preferences);
            }

            var current = WpdDisplayPreferences.Default;
            grid.IsShown = true;
            current = current with { GridShown = true };
            Expect("the switch", current);
            grid.HorizontalLineCount = 20;
            current = current with { HorizontalLines = 20 };
            Expect("the horizontal lines", current);
            grid.VerticalLineCount = 30;
            current = current with { VerticalLines = 30 };
            Expect("the vertical lines", current);
            grid.Thickness = 4;
            current = current with { Thickness = 4 };
            Expect("the thickness", current);
            grid.ShowDiagonals = true;
            current = current with { Diagonals = true };
            Expect("the diagonals", current);
            grid.ColorName = "LightBlue";
            current = current with { Color = WpdGridLineColor.LightBlue };
            Expect("the colour", current);

            // A number out of range is written as the number that is kept.
            grid.HorizontalLineCount = 1000;
            Expect("a number out of range", current with { HorizontalLines = 99 });
            grid.HorizontalLineCount = 20;

            var rebuilt = new LiveGridViewModel(new WpdDisplayPreferencesStore(path));
            Check.True(rebuilt.IsShown && rebuilt.HorizontalLineCount == 20 && rebuilt.VerticalLineCount == 30 && rebuilt.Thickness == 4 &&
                       rebuilt.ShowDiagonals && rebuilt.ColorName == "LightBlue", "A rebuilt view model starts with the values that were written.");
            Check.False(rebuilt.IsSettingsOpen, "The open settings are not remembered.");

            // A file that is not exactly what was written reads as the first values.
            File.WriteAllText(path, "not a preferences file");
            var damaged = new LiveGridViewModel(new WpdDisplayPreferencesStore(path));
            Check.Equal(WpdDisplayPreferences.Default, damaged.Preferences);
        }
        finally
        {
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-live-grid every change is written and a rebuilt view model starts with it");
    }

    // The reset puts the numbers, the thickness, the diagonals and the colour back to the first values and leaves the switch where it is.
    private static void LiveGridResetKeepsTheSwitch()
    {
        var (root, store, _) = LiveGridStoreIn("a0-wpd-live-grid-reset-");
        try
        {
            foreach (var shown in new[] { true, false })
            {
                var grid = new LiveGridViewModel(store);
                grid.IsShown = shown;
                grid.HorizontalLineCount = 20;
                grid.VerticalLineCount = 30;
                grid.Thickness = 5;
                grid.ShowDiagonals = true;
                grid.ColorName = "Red";
                Check.True(grid.ResetCommand.CanExecute(null), "The reset can be pressed.");
                grid.ResetCommand.Execute(null);
                Check.Equal(WpdDisplayPreferences.Default with { GridShown = shown }, grid.Preferences);
                Check.Equal(WpdDisplayPreferences.Default with { GridShown = shown }, store.Load());
                Check.True(grid.IsShown == shown, $"The reset leaves the switch {(shown ? "on" : "off")}.");
            }
        }
        finally
        {
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-live-grid the reset puts the settings back and leaves the switch alone");
    }

    // A file that cannot be written (a folder that cannot be made, a path that is nothing) never stops the screen or throws.
    private static void LiveGridSaveFailureStopsNothing()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-live-grid-blocked-");
        try
        {
            var blocker = System.IO.Path.Combine(root.FullName, "blocker");
            File.WriteAllText(blocker, "a file where a folder should be");
            foreach (var path in new[] { System.IO.Path.Combine(blocker, "A0CameraStitcher", WpdDisplayPreferencesStore.FileName), string.Empty })
            {
                var grid = new LiveGridViewModel(new WpdDisplayPreferencesStore(path));
                Check.Equal(WpdDisplayPreferences.Default, grid.Preferences);
                grid.IsShown = true;
                grid.Thickness = 6;
                grid.ResetCommand.Execute(null);
                grid.ColorName = "Black";
                Check.True(grid.IsShown && grid.ColorName == "Black" && grid.Thickness == 1, "The screen follows the settings although they cannot be written.");
                Check.False(grid.LastSaveSucceeded, "The failed write is remembered, not raised.");
            }
        }
        finally
        {
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-live-grid a file that cannot be written stops nothing");
    }

    // The stage owns one grid; a stage built again on the same folder starts with what the last one wrote.
    private static void LiveGridStageKeepsItsValues()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-live-grid-stage-");
        try
        {
            var first = new WpdCaptureStageViewModel(new FakeClient(), root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
            Check.False(first.LiveGrid.IsShown, "The stage has a grid, and it is off.");
            first.LiveGrid.IsShown = true;
            first.LiveGrid.HorizontalLineCount = 30;
            first.LiveGrid.VerticalLineCount = 20;
            first.LiveGrid.Thickness = 4;
            first.LiveGrid.ShowDiagonals = true;
            first.LiveGrid.ColorName = "Red";
            first.Close();

            var second = new WpdCaptureStageViewModel(new FakeClient(), root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
            var expected = new WpdDisplayPreferences(true, 30, 20, 4, true, WpdGridLineColor.Red);
            Check.Equal(expected, second.LiveGrid.Preferences);
            second.Close();
            Check.Equal(expected, WpdCaptureStageViewModel.SyntheticDisplayPreferences(root.FullName).Load());
        }
        finally
        {
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-live-grid a stage built again starts with the settings of the last one");
    }

    // Nothing of the grid reaches an Agent: not the switch, not the settings, not the reset. A click on the joined picture sends the same
    // move with the grid on and set otherwise as with it off.
    private static async Task LiveGridSendsNothingAsync()
    {
        var on = new JoinedFake();
        var off = new JoinedFake();
        var (stageOn, rootOn, _) = await JoinedStageAsync(on);
        var (stageOff, rootOff, _) = await JoinedStageAsync(off);
        try
        {
            (int, int, int, int, int) Counts(JoinedFake client) =>
                (client.Calls.Count, client.Moves.Count, client.AfPresses.Count, client.SettingsPresses.Count, client.FocusAliases.Count);

            var before = Counts(on);
            var grid = stageOn.LiveGrid;
            grid.IsShown = true;
            grid.HorizontalLineCount = 20;
            grid.VerticalLineCount = 30;
            grid.Thickness = 5;
            grid.ShowDiagonals = true;
            grid.ColorName = "White";
            grid.OpenSettingsCommand.Execute(null);
            grid.IsSettingsOpen = false;
            grid.ResetCommand.Execute(null);
            grid.IsShown = false;
            grid.IsShown = true;
            Check.True(before == Counts(on), "Changing the grid sends nothing to the Agent.");
            await AfPollAsync(on, stageOn);
            Check.True(before == Counts(on), "A poll with the grid on sends nothing either.");

            Check.True(JoinedCanClick(stageOn, 320.5, 106.7) && JoinedCanClick(stageOff, 320.5, 106.7), "The click is taken with the grid on and off alike.");
            JoinedClick(stageOn, 320.5, 106.7);
            JoinedClick(stageOff, 320.5, 106.7);
            await System.Windows.Threading.Dispatcher.Yield();
            Check.True(on.Moves.Count == 1 && off.Moves.Count == 1, "One click is one move with the grid on and with it off.");
            Check.True(on.Moves[0] == off.Moves[0], "The move is the same with the grid on as with it off.");
            Check.True(on.AfPresses.Count == 0 && on.Calls.Count == 0, "The click sends the move and nothing else.");
        }
        finally
        {
            stageOn.Close();
            stageOff.Close();
            rootOn.Delete(recursive: true);
            rootOff.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-live-grid nothing of the grid is sent to an Agent and a click is the same with it");
    }

    // What the sources say: the grid is read by the screen alone (no capture, output, camera or judgement code), takes no click, sits between
    // the overlap range and the seam line, and carries the sentences of the screen.
    private static void LiveGridSources()
    {
        var xamlPath = RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml");
        var xaml = File.ReadAllText(xamlPath);
        var m3 = System.IO.Path.GetDirectoryName(System.IO.Path.GetDirectoryName(xamlPath))!;
        var separator = System.IO.Path.DirectorySeparatorChar;

        // Only these files hold the grid's settings: its own view model, the stage that owns it, the window, and the file of the preferences.
        var holders = new Dictionary<string, string[]>
        {
            ["LiveGrid"] = ["LiveGridViewModel.cs", "WpdCaptureStageViewModel.cs", "MainWindow.xaml.cs", "WpdDisplayPreferencesStore.cs"],
            ["WpdDisplayPreferences"] = ["WpdDisplayPreferencesStore.cs", "LiveGridViewModel.cs", "WpdCaptureStageViewModel.cs"],
        };
        foreach (var file in Directory.EnumerateFiles(m3, "*.cs", SearchOption.AllDirectories))
        {
            if (file.Contains($"{separator}obj{separator}", StringComparison.Ordinal) || file.Contains($"{separator}bin{separator}", StringComparison.Ordinal))
                continue;
            var text = File.ReadAllText(file);
            foreach (var (word, allowed) in holders)
            {
                if (text.Contains(word, StringComparison.Ordinal))
                    Check.True(allowed.Contains(System.IO.Path.GetFileName(file)), $"{System.IO.Path.GetFileName(file)} does not read the live grid ('{word}'): the grid is never an input of a capture, an output or a judgement.");
            }
        }

        // The overlay elements over the live pictures: three of them (joined, each camera's AF picture, each camera's plain picture), none
        // takes a click. The composition grid of the older screen is the same part with no style of the live grid; it is not counted here.
        var elements = Regex.Matches(xaml, @"<controls:GridLinesOverlay\b[^>]*>").Select(match => match.Value)
            .Where(element => element.Contains("LiveGridOverlayStyle", StringComparison.Ordinal)).ToArray();
        Check.Equal(3, elements.Length);
        foreach (var element in elements)
        {
            Check.True(element.Contains("IsHitTestVisible=\"False\"", StringComparison.Ordinal), "The grid takes no click.");
            Check.True(element.Contains("Style=\"{StaticResource LiveGridOverlayStyle}\"", StringComparison.Ordinal), "The grid has the one style.");
            Check.True(element.Contains("DataContext=", StringComparison.Ordinal), "The grid is given its settings.");
            Check.False(element.Contains("Mouse", StringComparison.Ordinal) || element.Contains("Click", StringComparison.Ordinal) ||
                        element.Contains("Command", StringComparison.Ordinal), "The grid has no handler of the mouse.");
            Check.True(element.Contains("マス目（まっすぐ置けているかの目安）", StringComparison.Ordinal), "The grid says what it is to a screen reader.");
        }

        // Only the grid that is fitted to a picture (the plain picture of each camera) draws nothing while there is no picture; the other two
        // are in a grid of the picture's own pixels and need no picture to be fitted to.
        var fitted = elements.Where(element => element.Contains("FitsPicture=\"True\"", StringComparison.Ordinal)).ToArray();
        Check.True(fitted.Length == 1 && fitted[0].Contains("PictureSource=", StringComparison.Ordinal) &&
                   elements.Count(element => element.Contains("PictureSource=", StringComparison.Ordinal)) == 1,
            "The grid of a plain picture is the one that is told its picture, and the only one that is fitted to it.");

        var style = Regex.Match(xaml, "<Style x:Key=\"LiveGridOverlayStyle\".*?</Style>", RegexOptions.Singleline).Value;
        Check.True(style.Contains("Property=\"IsHitTestVisible\" Value=\"False\"", StringComparison.Ordinal) &&
                   style.Contains("Property=\"IsThicknessInScreenPixels\" Value=\"True\"", StringComparison.Ordinal),
            "The style takes no click and counts the thickness in screen pixels.");
        foreach (var colour in new[] { "White", "Black", "Red", "LightBlue", "YellowGreen" })
            Check.True(style.Contains($"Value=\"{colour}\"", StringComparison.Ordinal) && style.Contains($"StaticResource LiveGrid{colour}Brush", StringComparison.Ordinal),
                $"The style has the colour {colour}.");

        // Nothing is added to what takes a click.
        Check.Equal(1, CountOf(xaml, "MouseLeftButtonDown=\"OnWpdJoinedPictureMouseLeftButtonDown\""));
        Check.Equal(1, CountOf(xaml, "MouseLeftButtonDown=\"OnWpdAfPictureMouseLeftButtonDown\""));
        Check.Equal(3, CountOf(xaml, "controls:WpdPictureMagnifier.IsEnabled=\"True\""));

        // The order of the layers of the joined picture, and the place of the grid in each camera's picture.
        var rightEdge = xaml.IndexOf("x:Name=\"WpdCaptureStage_OverlapBandRightEdge\"", StringComparison.Ordinal);
        var overlay = xaml.IndexOf("x:Name=\"WpdCaptureStage_LiveGrid\"", StringComparison.Ordinal);
        var seam = xaml.IndexOf("x:Name=\"WpdCaptureStage_SeamLine\"", StringComparison.Ordinal);
        Check.True(rightEdge >= 0 && rightEdge < overlay && overlay < seam, "In the joined picture the grid is after the overlap range and before the seam line.");

        // The sentences of the screen.
        foreach (var text in new[]
                 {
                     "Content=\"マス目\"", "Content=\"設定\"", "ToolTip=\"マス目を出す・消す（G キー）\"", "ToolTip=\"マス目の設定を開く\"",
                     "Header=\"マス目\"", "Header=\"マス目の設定…\"", "Text=\"マス目の設定\"", "Text=\"横の線の数\"", "Text=\"縦の線の数\"", "Text=\"線の太さ\"",
                     "Content=\"対角線を表示\"", "Text=\"線の色\"", "Content=\"初めの値に戻す\"", "Text=\"(1〜99)\"", "Text=\"(1〜10)\"",
                     "AutomationProperties.Name=\"マス目の表示切替\"",
                 })
            Check.True(xaml.Contains(text, StringComparison.Ordinal), $"The window has {text}.");

        var tokens = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "Themes", "Tokens.xaml"));
        foreach (var colour in new[] { "White", "Black", "Red", "LightBlue", "YellowGreen" })
            Check.True(tokens.Contains($"x:Key=\"LiveGrid{colour}Brush\"", StringComparison.Ordinal), $"The tokens have the colour {colour}.");

        // The key: G is taken only without a modifier, never while a text box has the keyboard, and only on the two-camera capture screen.
        var code = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml.cs"));
        var from = code.IndexOf("private void Window_PreviewKeyDown", StringComparison.Ordinal);
        var to = code.IndexOf("private void ToggleTechnicalDetail_Click", StringComparison.Ordinal);
        Check.True(from >= 0 && to > from, "The key handler is found.");
        var handler = code[from..to];
        var guard = handler.IndexOf("Keyboard.FocusedElement is TextBoxBase", StringComparison.Ordinal);
        var key = handler.IndexOf("case Key.G:", StringComparison.Ordinal);
        Check.True(guard >= 0 && key > guard, "The G key is read after the guard that leaves out a modifier and a text box.");
        Check.True(handler[key..].Contains("IsWpdCaptureStageVisible", StringComparison.Ordinal) && handler[key..].Contains("IsRepeat", StringComparison.Ordinal),
            "The G key works on the two-camera capture screen only, and a held key switches once.");

        Console.WriteLine("  wpd-live-grid the sources: the grid is read by the screen alone, takes no click and has the sentences of the screen");
    }

    // ---- The window --------------------------------------------------------------------------------------------------------------------

    private static T LiveGridNamed<T>(MainWindow window, string name) where T : class
    {
        var found = window.FindName(name) as T;
        Check.True(found is not null, $"The window has {name}.");
        return found!;
    }

    private static bool LiveGridBrushIs(MainWindow window, Brush? brush, string resourceKey) =>
        brush is SolidColorBrush actual && window.FindResource(resourceKey) is SolidColorBrush expected && actual.Color == expected.Color;

    // How many device pixels one unit of the element covers, worked out from the transform to the window and the window's DPI.
    private static double LiveGridScreenScale(MainWindow window, FrameworkElement element)
    {
        var toWindow = element.TransformToAncestor(window);
        var origin = toWindow.Transform(new Point(0, 0));
        var one = toWindow.Transform(new Point(1, 0));
        var dpi = PresentationSource.FromVisual(window)!.CompositionTarget!.TransformToDevice.M11;
        return (one - origin).Length * dpi;
    }

    private static GridScreenMap LiveGridRenderedMap(GridLinesOverlay overlay) =>
        (GridScreenMap)typeof(GridLinesOverlay).GetField("_renderedMap", BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(overlay)!;

    // No window: the element is measured and arranged by hand. A grid that is fitted to a picture has no line while it has no picture; a grid
    // that is not fitted covers the whole element, as it always did; a picture limits either of them to the part it shows. Working the lines
    // out (LayoutNow) only reads: it does not touch the map that the last render recorded.
    private static void LiveGridFitsPictureNeedsAPicture()
    {
        var overlay = new GridLinesOverlay { Columns = 4, Rows = 2, Width = 200, Height = 100 };
        overlay.Measure(new Size(200, 100));
        overlay.Arrange(new Rect(0, 0, 200, 100));
        Check.True(overlay.ActualWidth == 200 && overlay.ActualHeight == 100, "The element has the size it was arranged with.");
        Check.False(overlay.FitsPicture, "A grid is not fitted to a picture unless it is told so.");

        var whole = overlay.LayoutNow() ?? throw new InvalidOperationException("A grid that is not fitted covers the element.");
        Check.Equal(4, whole.Set.Lines.Count);
        Check.True(whole.Origin == new Point(0, 0), "A grid that is not fitted starts at the element's corner.");

        overlay.FitsPicture = true;
        Check.True(overlay.LayoutNow() is null, "A grid that is fitted to a picture has no line while it has no picture.");

        var square = BitmapSource.Create(100, 100, 96, 96, PixelFormats.Gray8, null, new byte[100 * 100], 100);
        overlay.PictureSource = square;
        var fitted = overlay.LayoutNow() ?? throw new InvalidOperationException("A fitted grid covers its picture.");
        Check.Equal(4, fitted.Set.Lines.Count);
        Check.True(LiveGridNear(fitted.Origin.X, 50) && LiveGridNear(fitted.Origin.Y, 0), "The grid starts at the corner of the picture in the middle of the element.");

        overlay.FitsPicture = false;
        var limited = overlay.LayoutNow() ?? throw new InvalidOperationException("A picture limits a grid that is not fitted too.");
        Check.True(LiveGridNear(limited.Origin.X, 50) && LiveGridNear(limited.Origin.Y, 0), "A picture still limits the grid when it is not fitted.");

        overlay.PictureSource = null;
        Check.True(overlay.LayoutNow() is not null, "Taking the picture away from a grid that is not fitted leaves it covering the element.");

        // LayoutNow records nothing: a map set as if a render had recorded it is the same after it.
        var recorded = new GridScreenMap(2, 2, 5, 7, Snaps: true);
        typeof(GridLinesOverlay).GetField("_renderedMap", BindingFlags.Instance | BindingFlags.NonPublic)!.SetValue(overlay, recorded);
        overlay.IsThicknessInScreenPixels = true;
        _ = overlay.LayoutNow();
        overlay.FitsPicture = true;
        _ = overlay.LayoutNow();
        Check.True(LiveGridRenderedMap(overlay) == recorded, "Working the lines out does not change the map that the last render recorded.");

        Console.WriteLine("  wpd-live-grid a fitted grid has no line without a picture, and working the lines out records nothing");
    }

    // Waits until the dispatcher has run what is queued at the Background priority (the layout and render passes run above it). It does not
    // wait for ever: a drawing that asks to be drawn again without end would keep the queue busy, and that is a failure of the check.
    private static async Task LiveGridBackgroundAsync(MainWindow window)
    {
        var drained = window.Dispatcher.InvokeAsync(static () => { }, System.Windows.Threading.DispatcherPriority.Background).Task;
        var finished = await Task.WhenAny(drained, Task.Delay(TimeSpan.FromSeconds(10)));
        Check.True(ReferenceEquals(finished, drained), "The dispatcher reaches the background priority: the grid is not drawn again without end.");
    }

    // Changes the window's size so that the enlargement of the element has to change: smaller when it can be (down to the window's minimum),
    // larger when it is at its minimum already, and the other way when the first one left the enlargement as it was. Returns the enlargement
    // before and after. The check fails when no size changed it: a comparison of two equal numbers would pass without testing the redraw.
    private static async Task<(double Before, double After)> LiveGridResizeAsync(MainWindow window, FrameworkElement element)
    {
        var before = LiveGridScreenScale(window, element);
        var width = window.ActualWidth;
        var height = window.ActualHeight;
        var smallerWidth = Math.Max(width * 0.7, window.MinWidth);
        var smallerHeight = Math.Max(height * 0.7, window.MinHeight);
        var canShrink = smallerWidth < width - 1 || smallerHeight < height - 1;

        async Task<double> TryAsync(bool smaller)
        {
            window.Width = smaller ? smallerWidth : width * 1.3;
            window.Height = smaller ? smallerHeight : height * 1.3;
            window.UpdateLayout();
            await FocusDrainAsync(window);
            await FocusDrainAsync(window);
            return LiveGridScreenScale(window, element);
        }

        var after = await TryAsync(canShrink);
        if (LiveGridNear(before, after, 1e-3))
            after = await TryAsync(!canShrink);
        Check.False(LiveGridNear(before, after, 1e-3), $"A size of the window that changes the enlargement was found (it stayed {before}).");
        return (before, after);
    }

    // Whether anything is drawn on the element: it is painted on a bitmap through a brush (the element's own offset in its parent does not
    // move what is painted) and a pixel that is not transparent is looked for.
    private static bool LiveGridHasInk(FrameworkElement element)
    {
        var width = (int)Math.Ceiling(element.ActualWidth);
        var height = (int)Math.Ceiling(element.ActualHeight);
        Check.True(width > 0 && height > 0, "The element that is checked for drawing has a size.");
        var visual = new DrawingVisual();
        using (var context = visual.RenderOpen())
            context.DrawRectangle(new VisualBrush(element), null, new Rect(0, 0, width, height));
        var bitmap = new RenderTargetBitmap(width, height, 96, 96, PixelFormats.Pbgra32);
        bitmap.Render(visual);
        var pixels = new byte[width * height * 4];
        bitmap.CopyPixels(pixels, width * 4, 0);
        for (var index = 3; index < pixels.Length; index += 4)
        {
            if (pixels[index] != 0)
                return true;
        }

        return false;
    }

    private static (int, int, int, int, int) LiveGridTraffic(FakeClient client, int moves, int afPresses) =>
        (client.Calls.Count, client.SettingsPresses.Count, client.FocusAliases.Count, moves, afPresses);

    // The window groups: the joined picture, and the picture of each camera with and without the AF area.
    private static async Task LiveGridWindowAsync()
    {
        await LiveGridJoinedWindowAsync();
        await LiveGridPerCameraWindowAsync();
    }

    private static async Task LiveGridJoinedWindowAsync()
    {
        var client = new JoinedFake { FrameFor = AfFrames() };
        client.CameraAnswer = AfAnswer("af-area-ready");
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-live-grid-window-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        await using var rig = await MagnifierShowAsync(stage, root, async () =>
        {
            var ready = State("state-live-ready");
            client.Answer = JoinedAnswer(ready);
            await stage.ApplyStateAsync(ready, new WpdV3CompositeFrameResult
            {
                FrameNumber = ready.Composite.FrameNumber,
                PlacementSerial = ready.Placement.Serial,
                Width = JoinedWidth,
                Height = JoinedHeight,
                SeamColumn = 100,
                Jpeg = AfJpeg(JoinedWidth, JoinedHeight),
            });
            await AfPollAsync(client, stage);
        });
        var window = rig.Window;
        var grid = stage.LiveGrid;
        var traffic = LiveGridTraffic(client, client.Moves.Count, client.AfPresses.Count);

        var overlay = LiveGridNamed<GridLinesOverlay>(window, "WpdCaptureStage_LiveGrid");
        var toggle = LiveGridNamed<ToggleButton>(window, "WpdCaptureStage_LiveGridToggle");
        var settingsToggle = LiveGridNamed<ToggleButton>(window, "WpdCaptureStage_LiveGridSettingsToggle");
        var menu = LiveGridNamed<MenuItem>(window, "WpdCaptureStage_LiveGridMenu");
        var settingsMenu = LiveGridNamed<MenuItem>(window, "WpdCaptureStage_LiveGridSettingsMenu");
        var overlapMenu = LiveGridNamed<MenuItem>(window, "WpdCaptureStage_OverlapMenu");
        var image = LiveGridNamed<Image>(window, "WpdCaptureStage_LiveImage");
        var picture = VisualDescendants<Grid>(window)
            .Single(candidate => AutomationProperties.GetAutomationId(candidate) == "WpdJoinedPicture" && candidate.IsVisible);

        // Off at the first launch, and the three ways to the switch say the same.
        Check.False(grid.IsShown, "The grid is off at the first launch.");
        Check.True(toggle.IsChecked == false && !menu.IsChecked && overlay.Visibility == Visibility.Collapsed, "Nothing is drawn, and the button and the menu item are unchecked.");

        // The layers: the picture, the overlap range, its two edges, the grid, the seam line, the AF frames. The grid takes no click.
        var order = picture.Children.Cast<UIElement>().ToList();
        var band = LiveGridNamed<UIElement>(window, "WpdCaptureStage_OverlapBand");
        var leftEdge = LiveGridNamed<UIElement>(window, "WpdCaptureStage_OverlapBandLeftEdge");
        var rightEdge = LiveGridNamed<UIElement>(window, "WpdCaptureStage_OverlapBandRightEdge");
        var seamLine = LiveGridNamed<UIElement>(window, "WpdCaptureStage_SeamLine");
        var canvas = picture.Children.OfType<Canvas>().Single();
        Check.Equal(7, order.Count);
        Check.True(order.IndexOf(image) < order.IndexOf(band) && order.IndexOf(band) < order.IndexOf(leftEdge) &&
                   order.IndexOf(leftEdge) < order.IndexOf(rightEdge) && order.IndexOf(rightEdge) < order.IndexOf(overlay) &&
                   order.IndexOf(overlay) < order.IndexOf(seamLine) && order.IndexOf(seamLine) < order.IndexOf(canvas),
            "The layers are the picture, the overlap range, its edges, the grid, the seam line and the AF frames, in that order.");
        Check.True(!overlay.IsHitTestVisible && overlay.IsThicknessInScreenPixels && ReferenceEquals(overlay.DataContext, grid),
            "The grid takes no click, counts its thickness in screen pixels and is bound to the stage's grid.");
        Check.True(overlay.Columns == 12 && overlay.Rows == 8 && overlay.LineThickness == 1 && !overlay.ShowDiagonals &&
                   LiveGridBrushIs(window, overlay.LineBrush, "LiveGridYellowGreenBrush"), "The grid starts with the first values.");
        Check.Equal("マス目（まっすぐ置けているかの目安）", AutomationProperties.GetName(overlay));

        // The sentences of the buttons and the menu, and where the items are.
        Check.True((string)toggle.Content == "マス目" && (string)toggle.ToolTip == "マス目を出す・消す（G キー）" &&
                   AutomationProperties.GetName(toggle) == "マス目の表示切替", "The button of the switch has its text, tooltip and name.");
        Check.True((string)settingsToggle.Content == "設定" && (string)settingsToggle.ToolTip == "マス目の設定を開く" &&
                   AutomationProperties.GetName(settingsToggle).Length > 0, "The button of the settings has its text, tooltip and name.");
        Check.True((string)menu.Header == "マス目" && menu.IsCheckable && (string)menu.ToolTip == "マス目を出す・消す（G キー）" &&
                   AutomationProperties.GetName(menu) == "表示 マス目の表示切替", "The menu item of the switch has its header, tooltip and name.");
        Check.True((string)settingsMenu.Header == "マス目の設定…" && (string)settingsMenu.ToolTip == "マス目の設定を開く" &&
                   AutomationProperties.GetName(settingsMenu) == "表示 マス目の設定を開く" && settingsMenu.IsEnabled,
            "The menu item of the settings has its header, tooltip and name, and can be chosen on this screen.");
        var items = ((MenuItem)overlapMenu.Parent).Items;
        Check.True(ReferenceEquals(menu.Parent, overlapMenu.Parent) && items.IndexOf(menu) == items.IndexOf(overlapMenu) + 1 &&
                   items.IndexOf(settingsMenu) == items.IndexOf(menu) + 1, "The two items are right after the overlap range item.");
        Check.True(VisualDescendants<TextBlock>(overlay).Count() == 0 && !VisualDescendants<TextBlock>(picture).Any(text => text.Text.Contains("マス目", StringComparison.Ordinal)),
            "No text is drawn on the picture.");

        // One switch: the button, the G key and the menu item all move it, and all three show the same state.
        void ExpectShown(bool shown, string by)
        {
            window.UpdateLayout();
            Check.True(grid.IsShown == shown && toggle.IsChecked == shown && menu.IsChecked == shown &&
                       overlay.IsVisible == shown && (overlay.Visibility == Visibility.Visible) == shown,
                $"After {by} the grid is {(shown ? "shown" : "hidden")} and the button, the menu item and the picture agree.");
        }

        toggle.IsChecked = true;
        ExpectShown(true, "the button");
        Check.True(RaiseKey(window, Key.G, ModifierKeys.None).Handled, "The G key is taken.");
        ExpectShown(false, "the G key");
        menu.IsChecked = true;
        ExpectShown(true, "the menu item");
        RaiseKey(window, Key.G, ModifierKeys.None);
        ExpectShown(false, "the G key again");
        toggle.IsChecked = true;
        menu.IsChecked = false;
        ExpectShown(false, "the menu item (off)");
        Check.True(WpdCaptureStageViewModel.SyntheticDisplayPreferences(rig.Root.FullName).Load().GridShown == grid.IsShown, "The switch is written.");

        // A modifier or a held key does not switch it; typing in a text box does not either.
        foreach (var held in new[] { ModifierKeys.Control, ModifierKeys.Shift, ModifierKeys.Alt })
        {
            var arguments = RaiseKey(window, Key.G, held);
            Check.True(!grid.IsShown && !arguments.Handled, $"{held}+G does not switch the grid and is not taken.");
        }

        var repeated = RaiseKey(window, Key.G, ModifierKeys.None, repeat: true);
        Check.True(!grid.IsShown && repeated.Handled, "A held G key is taken and does not switch the grid on.");
        grid.IsShown = true;
        RaiseKey(window, Key.G, ModifierKeys.None, repeat: true);
        Check.True(grid.IsShown, "A held G key does not switch the grid off either.");
        grid.IsShown = false;
        var typing = VisualDescendants<TextBox>(window).FirstOrDefault(box => box.IsVisible && box.IsEnabled && box.Focusable);
        var typingChecked = false;
        if (typing is not null)
        {
            Keyboard.Focus(typing);
            if (Keyboard.FocusedElement is TextBoxBase)
            {
                var typed = RaiseKey(window, Key.G, ModifierKeys.None);
                Check.True(!grid.IsShown && !typed.Handled, "G typed in a text box does not switch the grid and is left to the text box.");
                typingChecked = true;
            }

            Keyboard.ClearFocus();
        }

        // The settings show on the lines at once, whether the settings window is open or not.
        grid.IsShown = true;
        window.UpdateLayout();
        Check.True(LiveGridNear(overlay.ActualWidth, JoinedWidth) && LiveGridNear(overlay.ActualHeight, JoinedHeight), "The grid is as large as the joined picture, in its pixels.");

        void ExpectLines(int horizontal, int vertical, bool diagonals, int thickness)
        {
            window.UpdateLayout();
            Check.True(overlay.Rows == horizontal + 1 && overlay.Columns == vertical + 1 && overlay.ShowDiagonals == diagonals && overlay.LineThickness == thickness,
                $"The grid follows the settings ({horizontal} horizontal, {vertical} vertical, diagonals {diagonals}, thickness {thickness}).");
            var now = overlay.LayoutNow() ?? throw new InvalidOperationException("The grid has a size.");
            Check.Equal(horizontal + vertical + (diagonals ? 2 : 0), now.Set.Lines.Count);
            Check.True(now.Origin == new Point(0, 0), "The grid of the joined picture starts at the picture's corner.");
            Check.True(LiveGridNear(now.Set.DrawnThickness * LiveGridScreenScale(window, overlay), thickness, 1e-6),
                $"A line is {thickness} pixels thick on the screen.");
        }

        ExpectLines(7, 11, false, 1);
        grid.HorizontalLineCount = 20;
        ExpectLines(20, 11, false, 1);
        grid.VerticalLineCount = 30;
        ExpectLines(20, 30, false, 1);
        grid.ShowDiagonals = true;
        ExpectLines(20, 30, true, 1);
        grid.Thickness = 4;
        ExpectLines(20, 30, true, 4);
        grid.HorizontalLineCount = 99;
        grid.VerticalLineCount = 99;
        grid.Thickness = 10;
        ExpectLines(99, 99, true, 10);
        grid.HorizontalLineCount = 1;
        grid.VerticalLineCount = 1;
        grid.Thickness = 1;
        grid.ShowDiagonals = false;
        ExpectLines(1, 1, false, 1);
        grid.ColorName = "Red";
        Check.True(LiveGridBrushIs(window, overlay.LineBrush, "LiveGridRedBrush"), "The colour of the lines follows the choice at once.");
        foreach (var colour in new[] { "White", "Black", "LightBlue", "YellowGreen" })
        {
            grid.ColorName = colour;
            Check.True(LiveGridBrushIs(window, overlay.LineBrush, $"LiveGrid{colour}Brush"), $"The colour {colour} is drawn.");
        }

        grid.ResetCommand.Execute(null);
        ExpectLines(7, 11, false, 1);
        Check.True(grid.IsShown, "The reset leaves the grid shown.");

        // The thickness is the same on the screen when the window's size changes the enlargement, and the grid is drawn again for it. The size
        // is chosen so that the enlargement has to change; when it does not, the check fails instead of passing without comparing anything.
        Check.True(window.WindowState == WindowState.Normal, "The window is in its normal state, so that its size can be changed for this check.");
        {
            grid.Thickness = 3;
            await FocusDrainAsync(window);
            var (before, after) = await LiveGridResizeAsync(window, overlay);
            var rendered = LiveGridRenderedMap(overlay);
            Check.True(LiveGridNear(rendered.ScaleX, after, 1e-3 * after),
                $"A change of the window's size draws the grid again for the new enlargement ({before} to {after}, drawn for {rendered.ScaleX}).");
            ExpectLines(7, 11, false, 3);
            grid.Thickness = 1;
        }

        // A click goes through the grid to the picture, and the callout shows the picture alone.
        var hit = picture.InputHitTest(new Point(100, 100));
        Check.True(hit is not null && hit is not GridLinesOverlay, "A point of the picture is not taken by the grid.");
        MagnifierRequireShowsAndGoes(rig, picture, new Point(200, 100), "joined picture with the grid");
        Check.True(WpdPictureMagnifier.Update(picture, new Point(100, 100)), "The callout is shown over the grid.");
        Check.True(rig.Surface.Fill is VisualBrush shown && ReferenceEquals(shown.Visual, image), "The callout is painted from the picture's element alone, so the grid is not in it.");
        WpdPictureMagnifier.Release(picture);

        // The settings window: its sentences, its controls and what they do.
        var popup = LiveGridNamed<Popup>(window, "WpdCaptureStage_LiveGridPopup");
        var texts = OverlayReach.LogicalDescendants<TextBlock>(popup).Select(text => text.Text).ToArray();
        foreach (var expected in new[] { "マス目の設定", "横の線の数", "縦の線の数", "線の太さ", "線の色" })
            Check.True(texts.Contains(expected), $"The settings window says '{expected}'.");
        Check.True(texts.Count(text => text == "(1〜99)") == 2 && texts.Count(text => text == "(1〜10)") == 1, "The ranges are said beside the boxes.");
        var horizontalBox = LiveGridNamed<TextBox>(window, "WpdCaptureStage_LiveGridHorizontalLines");
        var verticalBox = LiveGridNamed<TextBox>(window, "WpdCaptureStage_LiveGridVerticalLines");
        var thicknessBox = LiveGridNamed<TextBox>(window, "WpdCaptureStage_LiveGridThickness");
        var diagonalsBox = LiveGridNamed<CheckBox>(window, "WpdCaptureStage_LiveGridDiagonals");
        var colours = LiveGridNamed<ComboBox>(window, "WpdCaptureStage_LiveGridColor");
        var reset = LiveGridNamed<Button>(window, "WpdCaptureStage_LiveGridReset");
        Check.True(horizontalBox.Text == "7" && verticalBox.Text == "11" && thicknessBox.Text == "1" && diagonalsBox.IsChecked == false &&
                   (string)diagonalsBox.Content == "対角線を表示" && (string)reset.Content == "初めの値に戻す", "The controls show the first values.");
        Check.True(colours.Items.Cast<LiveGridColorOption>().Select(option => option.Text).SequenceEqual(["白", "黒", "赤", "水色", "黄緑"]) &&
                   (string?)colours.SelectedValue == "YellowGreen", "The picker offers the five colours and shows yellow green.");
        Check.True(ReferenceEquals(reset.Command, grid.ResetCommand), "The reset button is the reset command.");

        horizontalBox.Text = "20";
        verticalBox.Text = "30";
        thicknessBox.Text = "5";
        diagonalsBox.IsChecked = true;
        colours.SelectedValue = "Red";
        ExpectLines(20, 30, true, 5);
        Check.True(LiveGridBrushIs(window, overlay.LineBrush, "LiveGridRedBrush"), "The picker changes the colour at once.");
        horizontalBox.Text = "100";
        Check.True(grid.HorizontalLineCount == 99, "100 typed in the box is 99.");
        horizontalBox.Text = "abc";
        Check.True(grid.HorizontalLineCount == 99, "Text that is not a number changes nothing.");
        horizontalBox.Text = "0";
        Check.True(grid.HorizontalLineCount == 1, "0 typed in the box is 1.");
        thicknessBox.Text = "11";
        Check.True(grid.Thickness == 10, "11 typed in the thickness box is 10.");
        Check.True(WpdCaptureStageViewModel.SyntheticDisplayPreferences(rig.Root.FullName).Load() == grid.Preferences, "What the controls changed is written.");
        reset.Command!.Execute(null);
        ExpectLines(7, 11, false, 1);
        Check.True(colours.SelectedValue is "YellowGreen" && grid.IsShown, "The reset button puts the settings back and leaves the grid shown.");

        // Opening the settings: the button opens them; the menu item opens them after the menu has closed.
        var opened = 0;
        grid.PropertyChanged += (_, arguments) =>
        {
            if (arguments.PropertyName == nameof(LiveGridViewModel.IsSettingsOpen) && grid.IsSettingsOpen)
                opened++;
        };
        settingsToggle.IsChecked = true;
        Check.True(opened == 1, "The button opens the settings.");
        grid.IsSettingsOpen = false;
        opened = 0;
        settingsMenu.RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent, settingsMenu));
        Check.Equal(0, opened);
        await FocusDrainAsync(window);
        Check.True(opened >= 1, "The menu item opens the settings once the menu has closed.");
        grid.IsSettingsOpen = false;

        Check.True(traffic == LiveGridTraffic(client, client.Moves.Count, client.AfPresses.Count),
            "Switching the grid, changing its settings and opening them send nothing to the Agent.");

        // The joined picture goes away (a capture is under way, Live stopped, no composite can be drawn) and comes back. While it is away the
        // grid has nothing to lay over and draws nothing, and it does not ask to be drawn again and again; when the picture is back the grid
        // is on it again, and a change of the window's size is still followed. Nothing below calls a function that changes the grid's state
        // before the render counts are read.
        window.UpdateLayout();
        await LiveGridBackgroundAsync(window);
        await LiveGridBackgroundAsync(window);
        var mapWithPicture = LiveGridRenderedMap(overlay);
        Check.False(GridScreenMap.IsSame(mapWithPicture, GridScreenMap.Identity),
            "With the picture on screen the map of the grid is not the identity map, so a grid that forgot its map would be seen.");
        Check.True(overlay.IsVisible && LiveGridNear(overlay.ActualWidth, JoinedWidth) && LiveGridNear(overlay.ActualHeight, JoinedHeight) && LiveGridHasInk(overlay),
            "The grid is drawn on the joined picture before it goes away.");

        await stage.ApplyStateAsync(State("state-capture-capturing"));
        Check.True(stage.LivePictureWidth == 0 && stage.LivePictureHeight == 0, "No joined picture is held while a capture is under way.");
        window.UpdateLayout();
        await LiveGridBackgroundAsync(window);
        await LiveGridBackgroundAsync(window);
        Check.True(overlay.IsVisible && overlay.ActualWidth <= 0 && overlay.ActualHeight <= 0,
            "The grid is still shown, over a picture that has no size.");
        var settledRenders = overlay.RenderCount;
        for (var round = 0; round < 3; round++)
        {
            window.UpdateLayout();
            await LiveGridBackgroundAsync(window);
        }

        Check.Equal(settledRenders, overlay.RenderCount);
        Check.True(overlay.LayoutNow() is null, "A grid with no picture has no line to draw.");

        var back = State("state-live-ready");
        await stage.ApplyStateAsync(back, new WpdV3CompositeFrameResult
        {
            FrameNumber = back.Composite.FrameNumber,
            PlacementSerial = back.Placement.Serial,
            Width = JoinedWidth,
            Height = JoinedHeight,
            SeamColumn = 100,
            Jpeg = AfJpeg(JoinedWidth, JoinedHeight),
        });
        window.UpdateLayout();
        await LiveGridBackgroundAsync(window);
        await LiveGridBackgroundAsync(window);
        Check.True(stage.LivePictureWidth == JoinedWidth && stage.LivePictureHeight == JoinedHeight, "The joined picture is back.");
        Check.True(LiveGridNear(overlay.ActualWidth, JoinedWidth) && LiveGridNear(overlay.ActualHeight, JoinedHeight),
            "The grid is as large as the joined picture again.");
        var returned = overlay.LayoutNow() ?? throw new InvalidOperationException("The grid has a size again.");
        Check.Equal((overlay.Columns - 1) + (overlay.Rows - 1), returned.Set.Lines.Count);
        Check.True(returned.Origin == new Point(0, 0), "The grid starts at the picture's corner again.");
        Check.True(LiveGridHasInk(overlay), "The grid is drawn on the picture again.");
        var mapBack = LiveGridRenderedMap(overlay);
        Check.True(GridScreenMap.IsSame(mapBack, mapWithPicture) && overlay.RenderCount > settledRenders,
            "The grid was drawn again for the picture that came back, with the map it had before.");

        // The change of the window's size is still followed after the picture came back.
        var (scaleBefore, scaleAfter) = await LiveGridResizeAsync(window, overlay);
        var mapResized = LiveGridRenderedMap(overlay);
        Check.True(LiveGridNear(mapResized.ScaleX, scaleAfter, 1e-3 * scaleAfter),
            $"A change of the window's size after the picture came back draws the grid for the new enlargement ({scaleBefore} to {scaleAfter}, drawn for {mapResized.ScaleX}).");
        var rendersAfterResize = overlay.RenderCount;
        for (var round = 0; round < 3; round++)
        {
            window.UpdateLayout();
            await LiveGridBackgroundAsync(window);
        }

        Check.Equal(rendersAfterResize, overlay.RenderCount);

        Console.WriteLine(typingChecked
            ? "  wpd-live-grid the window (joined picture): the layer, the three ways to the switch, the G key, the settings at once, the thickness on the screen, the picture going away and back"
            : "  wpd-live-grid the window (joined picture): the layer, the three ways to the switch, the G key, the settings at once, the thickness on the screen, the picture going away and back (G in a text box: source check only, the keyboard focus could not be reached)");
    }

    private static async Task LiveGridPerCameraWindowAsync()
    {
        var client = new AfFake { Answer = AfAnswer("af-area-ready"), FrameFor = AfFrames() };
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-live-grid-percamera-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        await using var rig = await MagnifierShowAsync(stage, root, async () =>
        {
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            await AfPollAsync(client, stage);
        });
        var window = rig.Window;
        var grid = stage.LiveGrid;
        window.UpdateLayout();
        var traffic = LiveGridTraffic(client, 0, client.AfPresses.Count);

        // With the AF area: the grid is right after the picture and before the AF frames, in the picture's own pixels, and the one grid of the stage.
        var pictures = VisualDescendants<Grid>(window)
            .Where(candidate => AutomationProperties.GetAutomationId(candidate) == "WpdAfPicture" && candidate.IsVisible).ToArray();
        Check.Equal(2, pictures.Length);
        foreach (var pictureGrid in pictures)
        {
            var kinds = pictureGrid.Children.Cast<UIElement>().Select(child => child.GetType()).ToArray();
            Check.True(Enumerable.SequenceEqual(kinds, new[] { typeof(Image), typeof(GridLinesOverlay), typeof(Canvas) }),
                "The layers of a camera's picture are the picture, the grid and the AF frames, in that order.");
            var overlay = (GridLinesOverlay)pictureGrid.Children[1];
            Check.True(ReferenceEquals(overlay.DataContext, grid) && !overlay.IsHitTestVisible && overlay.IsThicknessInScreenPixels,
                "The grid of a camera's picture is the stage's grid, takes no click and counts its thickness in screen pixels.");
            Check.True(overlay.PictureSource is null, "A picture in a grid of its own pixels needs no fit.");
            Check.Equal("マス目（まっすぐ置けているかの目安）", AutomationProperties.GetName(overlay));
            Check.True(overlay.Visibility == Visibility.Collapsed, "The grid is off at the first launch.");
        }

        Check.True(VisualDescendants<GridLinesOverlay>(window).Where(overlay => overlay.IsThicknessInScreenPixels)
            .All(overlay => ReferenceEquals(overlay.DataContext, grid)),
            "Every grid over a live picture shows the one set of settings (the composition grid of the older screen is not one of them).");

        RaiseKey(window, Key.G, ModifierKeys.None);
        grid.HorizontalLineCount = 20;
        grid.VerticalLineCount = 30;
        grid.ShowDiagonals = true;
        grid.Thickness = 3;
        grid.ColorName = "White";
        window.UpdateLayout();
        Check.True(grid.IsShown, "The G key switches the grid in the view of each camera too.");
        var shownOverlays = VisualDescendants<GridLinesOverlay>(window).Where(overlay => overlay.IsVisible).ToArray();
        Check.Equal(2, shownOverlays.Length);
        foreach (var overlay in shownOverlays)
        {
            Check.True(overlay.Rows == 21 && overlay.Columns == 31 && overlay.ShowDiagonals && overlay.LineThickness == 3 &&
                       LiveGridBrushIs(window, overlay.LineBrush, "LiveGridWhiteBrush"), "Each camera's grid follows the same settings.");
            Check.True(LiveGridNear(overlay.ActualWidth, 640) && LiveGridNear(overlay.ActualHeight, 424), "The grid is as large as the camera's picture, in its pixels.");
            var now = overlay.LayoutNow() ?? throw new InvalidOperationException("The grid has a size.");
            Check.Equal(52, now.Set.Lines.Count);
            Check.True(LiveGridNear(now.Set.DrawnThickness * LiveGridScreenScale(window, overlay), 3, 1e-6), "A line is 3 pixels thick on the screen.");
        }

        var first = pictures[0];
        var hit = first.InputHitTest(new Point(100, 100));
        Check.True(hit is not null && hit is not GridLinesOverlay, "A point of a camera's picture is not taken by the grid.");
        MagnifierRequireShowsAndGoes(rig, first, new Point(200, 100), "per-camera AF picture with the grid");
        Check.True(WpdPictureMagnifier.Update(first, new Point(100, 100)), "The callout is shown over the grid of a camera's picture.");
        Check.True(rig.Surface.Fill is VisualBrush shown && ReferenceEquals(shown.Visual, VisualDescendants<Image>(first).Single()),
            "The callout of a camera's picture is painted from the picture's element alone.");
        WpdPictureMagnifier.Release(first);

        // Without the AF area: the plain picture is shown with Stretch=Uniform, and the grid covers just the part the picture fills.
        client.Answer = null;
        stage.SelectedViewMode = WpdCompositeViewMode.Joined;
        stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
        await AfPollAsync(client, stage);
        window.UpdateLayout();
        Check.True(stage.Panes.All(pane => pane.IsPlainPictureVisible && pane.IsImageVisible), "The plain pictures are on screen.");
        var plain = VisualDescendants<GridLinesOverlay>(window).Where(overlay => overlay.IsVisible).ToArray();
        Check.Equal(2, plain.Length);
        foreach (var overlay in plain)
        {
            var source = overlay.PictureSource;
            Check.True(source is not null && stage.Panes.Any(pane => ReferenceEquals(pane.Image, source)), "The grid of a plain picture is told which picture it covers.");
            Check.True(ReferenceEquals(overlay.DataContext, grid) && !overlay.IsHitTestVisible, "The grid of a plain picture is the stage's grid and takes no click.");
            var wrapper = (Grid)overlay.Parent;
            Check.True(!wrapper.IsHitTestVisible, "What holds the grid of a plain picture takes no click.");
            var cell = (Grid)wrapper.Parent;
            var plainImage = cell.Children.OfType<Image>().Single();
            Check.True(plainImage.Stretch == Stretch.Uniform, "The plain picture is the Uniform one.");
            var fit = GridLineLayout.FitRect(new Size(overlay.ActualWidth, overlay.ActualHeight), new Size(source!.Width, source.Height));
            // Both are put in the coordinates of the cell that holds the picture and the grid.
            var corner = overlay.TransformToAncestor(cell).Transform(new Point(0, 0));
            var fitInCell = new Rect(corner.X + fit.X, corner.Y + fit.Y, fit.Width, fit.Height);
            var drawn = plainImage.TransformToAncestor(cell).TransformBounds(new Rect(new Point(0, 0), plainImage.RenderSize));
            Check.True(LiveGridNear(drawn.X, fitInCell.X, 1.5) && LiveGridNear(drawn.Y, fitInCell.Y, 1.5) &&
                       LiveGridNear(drawn.Width, fitInCell.Width, 1.5) && LiveGridNear(drawn.Height, fitInCell.Height, 1.5),
                $"The grid covers the picture exactly: the picture is at {drawn}, the grid at {fitInCell}.");
            var now = overlay.LayoutNow() ?? throw new InvalidOperationException("The grid has a size.");
            Check.True(LiveGridNear(now.Origin.X, fit.X, 1e-9) && LiveGridNear(now.Origin.Y, fit.Y, 1e-9), "The lines start at the picture's corner.");
            Check.Equal(52, now.Set.Lines.Count);
            Check.True(now.Set.Lines.All(line => line.From.X >= -1 && line.To.X <= fit.Width + 1 && line.From.Y >= -1 && line.To.Y <= fit.Height + 1),
                "No line leaves the picture.");
        }

        // With both pictures on screen both grids have lines, and are drawn.
        Check.True(VisualDescendants<GridLinesOverlay>(window).Count(overlay => overlay.IsVisible) == 2, "Only the grids over pictures are on screen.");
        Check.True(plain.All(overlay => overlay.LayoutNow() is not null && LiveGridHasInk(overlay)), "Each grid over a picture is drawn.");

        // A camera whose picture is gone (its Agent did not answer) shows no grid: the grid is fitted to a picture, and with none there is
        // nothing to lay it over, though the place where the picture was is still on screen with the sentence that says why. The other
        // camera's grid is not touched.
        var goneCamera = stage.Panes.First();
        var goneOverlay = plain.Single(overlay => ReferenceEquals(overlay.PictureSource, goneCamera.Image));
        var keptOverlay = plain.Single(overlay => !ReferenceEquals(overlay, goneOverlay));
        Check.True(goneOverlay.FitsPicture && keptOverlay.FitsPicture, "The grids of the plain pictures are fitted to their pictures.");
        goneCamera.MarkUnconfirmed();
        window.UpdateLayout();
        await LiveGridBackgroundAsync(window);
        await LiveGridBackgroundAsync(window);
        Check.True(!goneCamera.IsImageVisible && goneOverlay.PictureSource is null, "The camera has no picture, and its grid is told so.");
        Check.True(goneOverlay.IsVisible && goneOverlay.ActualWidth > 0 && goneOverlay.ActualHeight > 0,
            "The grid still has the whole place of the picture to lay over, so only the missing picture keeps it from drawing.");
        Check.True(goneOverlay.LayoutNow() is null, "A grid with no picture to fit has no line.");
        Check.False(LiveGridHasInk(goneOverlay), "Nothing is drawn over the place of a missing picture.");
        Check.True(keptOverlay.LayoutNow() is { } keptNow && keptNow.Set.Lines.Count == 52 && LiveGridHasInk(keptOverlay),
            "The other camera's grid is drawn as before.");
        var settledPlain = goneOverlay.RenderCount;
        var settledKept = keptOverlay.RenderCount;
        for (var round = 0; round < 3; round++)
        {
            window.UpdateLayout();
            await LiveGridBackgroundAsync(window);
        }

        Check.True(goneOverlay.RenderCount == settledPlain && keptOverlay.RenderCount == settledKept, "Neither grid is drawn again and again.");

        // The picture comes back at the next read: the grid is on it again.
        await AfPollAsync(client, stage);
        window.UpdateLayout();
        await LiveGridBackgroundAsync(window);
        Check.True(goneCamera.IsImageVisible && ReferenceEquals(goneOverlay.PictureSource, goneCamera.Image), "The camera's picture is back, and its grid is told.");
        Check.True(goneOverlay.LayoutNow() is { } backNow && backNow.Set.Lines.Count == 52 && LiveGridHasInk(goneOverlay),
            "The grid is drawn on the picture that came back.");

        Check.True(traffic == LiveGridTraffic(client, 0, client.AfPresses.Count) && client.Calls.Count == 0,
            "Switching and setting the grid in the view of each camera sends nothing to the Agent.");

        Console.WriteLine("  wpd-live-grid the window (each camera): the layer after the picture, one set of settings, the fit of a plain picture");
    }
}
