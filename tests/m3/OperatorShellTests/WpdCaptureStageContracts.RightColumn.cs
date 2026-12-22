using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using System.Xml.Linq;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The position controls in the right column (#452). The level indicator stays beside the live picture; the position card (the AutoAdjust
// button, the two choices, the cross of arrow buttons and the AF sentences) is in the right column, where the setup judgement was.
// The arrows are drawn as symbols alone: the words stay in the tooltip and in the name that a screen reader reads.
internal static partial class WpdCaptureStageContracts
{
    // The group that opens no window (--wpd-right-column): the markup read as text and the stage's own properties.
    public static Task RunRightColumnAsync() => RightColumnWindowlessAsync();

    // The whole group, called from RunWindowAsync with one line. The windows are offscreen.
    private static async Task RightColumnAllAsync()
    {
        await RightColumnWindowlessAsync();
        await RightColumnWindowAsync();
        await RightColumnOrdinaryMaterialsWindowAsync();
        await RightColumnOtherRouteWindowAsync();
        await RightColumnSingleCameraRouteWindowAsync();
    }

    private static async Task RightColumnWindowlessAsync()
    {
        RightColumnSources();
        await RightColumnModelAsync();
    }

    private static readonly XNamespace RightColumnXamlNamespace = "http://schemas.microsoft.com/winfx/2006/xaml";

    // One hand-step button of the cross: the symbol, the words that stay in the tooltip and the name, the command parameter, the cell.
    private sealed record RightColumnArrow(string Symbol, string Words, string Parameter, string Id, string Row, string Column);

    // The reading order of the cross, which is also the Tab order (the children are written in this order).
    private static readonly RightColumnArrow[] RightColumnArrows =
    [
        new("↺", "左に回す", "RotateCcw", "RotateCcw", "0", "0"),
        new("↑", "上へ", "Up", "Up", "0", "1"),
        new("↻", "右に回す", "RotateCw", "RotateCw", "0", "2"),
        new("←", "左へ", "Left", "Left", "1", "0"),
        new("→", "右へ", "Right", "Right", "1", "2"),
        new("↓", "下へ", "Down", "Down", "2", "1"),
    ];

    private static XDocument RightColumnMarkup() =>
        XDocument.Parse(File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "MainWindow.xaml")));

    private static string RightColumnAttribute(XElement element, string name) => (string?)element.Attribute(name) ?? string.Empty;

    private static string RightColumnNameOf(XElement element) => (string?)element.Attribute(RightColumnXamlNamespace + "Name") ?? string.Empty;

    private static XElement RightColumnNamed(XDocument markup, string name)
    {
        var found = markup.Descendants().Where(element => RightColumnNameOf(element) == name).ToArray();
        Check.True(found.Length == 1, $"{name} is in the markup once (found {found.Length}).");
        return found[0];
    }

    private static IEnumerable<XElement> RightColumnChildren(XElement element, string localName) =>
        element.Elements().Where(child => child.Name.LocalName == localName);

    // True when the element's property element (for example StackPanel.Style) has a trigger that collapses it while the two-camera capture
    // screen is the one shown.
    private static bool RightColumnCollapsesOnTheCaptureScreen(XElement element, string propertyElement)
    {
        var trigger = element.Elements().Single(child => child.Name.LocalName == propertyElement).Descendants()
            .Single(descendant => descendant.Name.LocalName == "DataTrigger");
        return RightColumnAttribute(trigger, "Binding") == "{Binding IsWpdCaptureStageVisible}" &&
            RightColumnAttribute(trigger, "Value") == "True" &&
            RightColumnChildren(trigger, "Setter").Any(setter =>
                RightColumnAttribute(setter, "Property") == "Visibility" && RightColumnAttribute(setter, "Value") == "Collapsed");
    }

    // A cross of six buttons: the symbols alone as content, the words in the tooltip and the name, in the cells and the order of the table.
    // With withAf (the position card of the two-camera route) the middle cell of the middle row holds the two AF buttons, one for each camera,
    // and the up and the down arrow are as wide as the middle column; the other cross keeps its middle cell empty.
    private static void RightColumnRequireCross(XElement cross, string command, bool withIds, bool withHelp, string what, bool withAf = false)
    {
        var buttons = RightColumnChildren(cross, "Button").ToArray();
        var cells = cross.Elements().Where(child => child.Name.LocalName != "Grid.ColumnDefinitions" &&
            child.Name.LocalName != "Grid.RowDefinitions").ToArray();
        Check.True(buttons.Length == RightColumnArrows.Length && cells.Length == RightColumnArrows.Length + (withAf ? 1 : 0),
            $"{what}: the cross holds the six step buttons and {(withAf ? "the cell of the two AF buttons" : "nothing else")}.");
        Check.True(RightColumnChildren(cross, "Grid.ColumnDefinitions").Single().Elements().Count() == 3 &&
                RightColumnChildren(cross, "Grid.RowDefinitions").Single().Elements().Count() == 3,
            $"{what}: the cross is three columns by three rows.");
        if (withAf)
            RightColumnRequireAfCell(cells, buttons, what);
        else
            Check.True(cells.All(cell => RightColumnAttribute(cell, "Grid.Row") != "1" || RightColumnAttribute(cell, "Grid.Column") != "1"),
                $"{what}: the middle cell is empty.");
        for (var at = 0; at < buttons.Length; at++)
        {
            var arrow = RightColumnArrows[at];
            var button = buttons[at];
            Check.Equal(arrow.Symbol, RightColumnAttribute(button, "Content"));
            Check.Equal("{Binding " + command + "}", RightColumnAttribute(button, "Command"));
            Check.Equal(arrow.Parameter, RightColumnAttribute(button, "CommandParameter"));
            Check.True(RightColumnAttribute(button, "Grid.Row") == arrow.Row && RightColumnAttribute(button, "Grid.Column") == arrow.Column,
                $"{what}: {arrow.Symbol} is in the cell {arrow.Row},{arrow.Column}.");
            Check.True(RightColumnAttribute(button, "ToolTip") == arrow.Words && RightColumnAttribute(button, "AutomationProperties.Name") == arrow.Words,
                $"{what}: the words {arrow.Words} stay in the tooltip and in the name of {arrow.Symbol}.");
            Check.Equal("True", RightColumnAttribute(button, "ToolTipService.ShowOnDisabled"));
            var wide = withAf && arrow.Symbol is "↑" or "↓";
            Check.True(RightColumnAttribute(button, "Width") == (wide ? "168" : "48") && RightColumnAttribute(button, "Height") == "34",
                $"{what}: {arrow.Symbol} is the size of the other arrows{(wide ? ", as wide as the three AF buttons with the gaps between them" : string.Empty)}.");
            Check.True(RightColumnAttribute(button, "Content").All(letter => letter is '↺' or '↻' or '↑' or '↓' or '←' or '→'),
                $"{what}: the content of {arrow.Words} is the symbol alone.");
            if (withIds)
                Check.Equal("WpdAdjust" + arrow.Id, RightColumnAttribute(button, "AutomationProperties.AutomationId"));
            if (withHelp)
                Check.Equal("{Binding StepReason}", RightColumnAttribute(button, "AutomationProperties.HelpText"));
        }
    }

    // The three AF buttons in the middle of the cross (#455, #456): left, both, right, in the order of the keyboard between the left arrow and the
    // right arrow, 4 apart. The left and the right one are the size of an arrow and bound to one command with the side as the parameter; the
    // one of both cameras is wider and bound to the command of Ctrl+F. The words are the stage's.
    private static void RightColumnRequireAfCell(XElement[] cells, XElement[] buttons, string what)
    {
        var at = Array.FindIndex(cells, cell => cell.Name.LocalName == "StackPanel");
        Check.True(at >= 0 && cells.Count(cell => cell.Name.LocalName == "StackPanel") == 1, $"{what}: the three AF buttons are in one cell.");
        var cell = cells[at];
        Check.True(RightColumnAttribute(cell, "Grid.Row") == "1" && RightColumnAttribute(cell, "Grid.Column") == "1" &&
                RightColumnAttribute(cell, "Orientation") == "Horizontal",
            $"{what}: the AF buttons are side by side in the middle cell.");
        string[] order = ["↺", "↑", "↻", "←", "AF", "→", "↓"];
        Check.True(cells.Select(child => child.Name.LocalName == "StackPanel" ? "AF" : RightColumnAttribute(child, "Content")).SequenceEqual(order),
            $"{what}: the keyboard order is the reading order, with the three AF buttons between the left and the right arrow.");
        var af = RightColumnChildren(cell, "Button").ToArray();
        Check.True(af.Length == 3 && cell.Elements().Count() == 3, $"{what}: the middle cell holds three buttons and nothing else.");
        (string Content, string Command, string Side, string Id, string Tip, string Name, string Help, string Width)[] expected =
        [
            ("左AF", "AfOneCommand", "Left", "WpdAfLeft", "AfLeftToolTip", "AfLeftName", "AfLeftHelp", "48"),
            ("両方AF", "AfBothCommand", string.Empty, "WpdAfBoth", "AfBothToolTip", "AfBothName", "AfBothHelp", "64"),
            ("右AF", "AfOneCommand", "Right", "WpdAfRight", "AfRightToolTip", "AfRightName", "AfRightHelp", "48"),
        ];
        for (var index = 0; index < 3; index++)
        {
            var button = af[index];
            var (content, command, side, id, tip, name, help, width) = expected[index];
            Check.Equal(content, RightColumnAttribute(button, "Content"));
            Check.Equal("{Binding " + command + "}", RightColumnAttribute(button, "Command"));
            Check.Equal(side, RightColumnAttribute(button, "CommandParameter"));
            Check.Equal(id, RightColumnAttribute(button, "AutomationProperties.AutomationId"));
            Check.Equal("{Binding " + tip + "}", RightColumnAttribute(button, "ToolTip"));
            Check.Equal("{Binding " + name + "}", RightColumnAttribute(button, "AutomationProperties.Name"));
            Check.Equal("{Binding " + help + "}", RightColumnAttribute(button, "AutomationProperties.HelpText"));
            Check.Equal("True", RightColumnAttribute(button, "ToolTipService.ShowOnDisabled"));
            Check.True(RightColumnAttribute(button, "Width") == width && RightColumnAttribute(button, "Height") == "34" &&
                    RightColumnAttribute(button, "Margin") == "0,0,4,4",
                $"{what}: {content} has its width and is 4 from the next one.");
        }
    }

    // The markup: where each thing is, in the order of the keyboard, and what collapses on the two-camera capture screen.
    private static void RightColumnSources()
    {
        var markup = RightColumnMarkup();
        foreach (var name in new[]
        {
            "WpdCaptureStage_LevelColumn", "WpdCaptureStage_PositionHost", "WpdCaptureStage_PositionCard", "WpdCaptureStage_AutoAdjust",
            "WpdCaptureStage_AutoAdjustReason", "WpdCaptureStage_PositionPressNotice", "WpdCaptureStage_PositionChoices",
            "WpdCaptureStage_PositionCross", "WpdCaptureStage_StepReason",
            "WpdCaptureStage_AfBlock", "WpdCaptureStage_FocusGuide", "WpdCaptureStage_FocusLines", "WpdCaptureStage_MergedAfHint",
            "WpdCaptureStage_SavedFilesScroll", "WpdCaptureStage_ResultAdjustCross",
        })
        {
            RightColumnNamed(markup, name);
        }

        // Three layers: the outer one is shown by the shell's flag, the inner one gives the stage as the data context, and the card is shown
        // by the stage's flag. The visibility and the data context are never on the same element, or a route without the stage would show it.
        var host = RightColumnNamed(markup, "WpdCaptureStage_PositionHost");
        Check.True(RightColumnAttribute(host, "Visibility").Contains("IsWpdCaptureStageVisible") && host.Attribute("DataContext") is null,
            "The host of the position card is shown by the flag of the two-camera capture screen, and carries no data context.");
        var inner = host.Elements().Single();
        Check.True(RightColumnAttribute(inner, "DataContext") == "{Binding WpdCaptureStage}" && inner.Attribute("Visibility") is null,
            "The layer inside the host gives the stage as the data context and carries no visibility.");
        var card = RightColumnNamed(markup, "WpdCaptureStage_PositionCard");
        Check.True(ReferenceEquals(card.Parent, inner) && RightColumnAttribute(card, "Visibility").Contains("IsPreparationVisible") &&
                card.Attribute("DataContext") is null,
            "The card is shown by the stage's preparation flag, and carries no data context.");
        Check.Equal("1", RightColumnAttribute(host, "Grid.Row"));

        // The order of the card is the order of the keyboard: the title, AutoAdjust, its reason, the sentence of a refused press of the card,
        // the two choices, the cross, why the steps cannot be pressed, and the AF sentences. (This check read seven parts before the sentence
        // of a refused press was added under the reason of AutoAdjust; that part is the only change to what it expects.)
        var section = card.Elements().Single();
        var parts = section.Elements().ToArray();
        Check.True(parts.Length == 8, $"The position card holds eight parts (found {parts.Length}).");
        Check.True(RightColumnAttribute(parts[0], "Text") == "位置合わせ", "The title of the card is first.");
        Check.True(RightColumnNameOf(parts[1]) == "WpdCaptureStage_AutoAdjust", "AutoAdjust is directly under the title.");
        Check.True(RightColumnNameOf(parts[2]) == "WpdCaptureStage_AutoAdjustReason", "The reason of AutoAdjust is under its button.");
        Check.True(RightColumnNameOf(parts[3]) == "WpdCaptureStage_PositionPressNotice", "The sentence of a refused press follows the reason of AutoAdjust.");
        Check.True(RightColumnNameOf(parts[4]) == "WpdCaptureStage_PositionChoices", "The two choices follow.");
        var cross = RightColumnNamed(markup, "WpdCaptureStage_PositionCross");
        Check.True(ReferenceEquals(cross.Parent, parts[5]), "The cross follows the choices.");
        Check.True(RightColumnNameOf(parts[6]) == "WpdCaptureStage_StepReason", "The reason the steps cannot be pressed follows the cross.");
        Check.True(RightColumnNameOf(parts[7]) == "WpdCaptureStage_AfBlock", "The AF sentences are last.");

        var autoAdjust = parts[1];
        Check.Equal("自動調整", RightColumnAttribute(autoAdjust, "Content"));
        Check.Equal("{Binding AutoAdjustCommand}", RightColumnAttribute(autoAdjust, "Command"));
        Check.Equal("WpdAutoAdjust", RightColumnAttribute(autoAdjust, "AutomationProperties.AutomationId"));
        Check.True(RightColumnAttribute(autoAdjust, "ToolTip") == "{Binding AutoAdjustReason}" &&
                RightColumnAttribute(autoAdjust, "AutomationProperties.HelpText") == "{Binding AutoAdjustReason}",
            "The reason of a disabled AutoAdjust stays in its tooltip and its help text.");
        Check.True(RightColumnAttribute(parts[2], "Visibility") == "{Binding HasAutoAdjustReason, Converter={StaticResource BoolToVisibilityConverter}}",
            "The line under AutoAdjust takes no room while there is nothing to say.");
        // The sentence of a refused press of the card is the stage's own sentence as it came, takes no room while there is none, and is read
        // out when it appears, as the notice at the bottom is.
        Check.True(RightColumnAttribute(parts[3], "Text") == "{Binding PositionPressNotice}" &&
                RightColumnAttribute(parts[3], "Visibility") == "{Binding HasPositionPressNotice, Converter={StaticResource BoolToVisibilityConverter}}",
            "The line of a refused press takes no room while there is nothing to say.");
        var controlsNamespace = markup.Root!.GetNamespaceOfPrefix("controls");
        Check.True(controlsNamespace is not null, "The markup declares the prefix of the live region.");
        Check.True(RightColumnAttribute(parts[3], "AutomationProperties.LiveSetting") == "Polite" &&
                (string?)parts[3].Attribute(controlsNamespace! + "LiveRegion.Announce") == "True",
            "The line of a refused press is a live region, so it is read out when it appears.");
        Check.True(RightColumnAttribute(parts[6], "Visibility") == "{Binding HasStepReason, Converter={StaticResource BoolToVisibilityConverter}}",
            "The line under the cross takes no room while the steps can be pressed.");
        Check.True(RightColumnAttribute(parts[7], "Visibility") == "{Binding HasAfSection, Converter={StaticResource BoolToVisibilityConverter}}",
            "The AF block, and its line, take no room while there is no AF sentence.");

        // The two choices have no heading; their names are in the tooltip and in the name that is read.
        var choices = RightColumnChildren(parts[4], "ComboBox").ToArray();
        Check.True(choices.Length == 2 && choices.All(choice => RightColumnAttribute(choice, "ToolTip") != string.Empty &&
                RightColumnAttribute(choice, "ToolTip") == RightColumnAttribute(choice, "AutomationProperties.Name")) &&
                choices.Select(choice => RightColumnAttribute(choice, "ToolTip")).SequenceEqual(new[] { "動かす映像", "刻み" }),
            "The camera choice and the step size are two combo boxes, each named by its tooltip and its automation name.");

        RightColumnRequireCross(cross, "StepCommand", withIds: false, withHelp: true, "position card", withAf: true);

        // The AF block keeps what the screen showed before, in the same elements.
        var afBlock = RightColumnNamed(markup, "WpdCaptureStage_AfBlock");
        var afNames = afBlock.Elements().Select(RightColumnNameOf).Where(name => name != string.Empty).ToArray();
        Check.True(afNames.SequenceEqual(new[] { "WpdCaptureStage_FocusGuide", "WpdCaptureStage_FocusLines", "WpdCaptureStage_MergedAfHint" }),
            "The AF block holds the guide, the Agent's lines and the hint for the joined picture, in that order.");
        Check.True(afBlock.Descendants().Any(element => RightColumnAttribute(element, "ItemsSource") == "{Binding JoinedAfLines}") &&
                afBlock.Descendants().Any(element => RightColumnAttribute(element, "ItemsSource") == "{Binding JoinedAfCameraRows}"),
            "The AF block shows the sentences of the joined picture.");

        // The result screen: the same cross, the same size, the ids that the screens already use, no new sentence.
        var resultCross = RightColumnNamed(markup, "WpdCaptureStage_ResultAdjustCross");
        RightColumnRequireCross(resultCross, "AdjustStepCommand", withIds: true, withHelp: false, "result screen");
        var resultChoice = RightColumnChildren(resultCross.Parent!, "ComboBox").Single();
        Check.True(RightColumnAttribute(resultChoice, "ToolTip") == "刻み" && RightColumnAttribute(resultChoice, "AutomationProperties.Name") == "刻み",
            "The step size of the result screen is named by its tooltip and its automation name.");

        // Beside the live picture there is the level indicator and nothing else of the position: no button, no choice.
        var level = RightColumnNamed(markup, "WpdCaptureStage_LevelColumn");
        var grid = level.Parent!;
        var widths = RightColumnChildren(RightColumnChildren(grid, "Grid.ColumnDefinitions").Single(), "ColumnDefinition")
            .Select(column => RightColumnAttribute(column, "Width")).ToArray();
        Check.True(widths.SequenceEqual(new[] { "*", "176" }) && RightColumnAttribute(level, "Grid.Column") == "1" && RightColumnAttribute(level, "Grid.Row") == "1",
            "The column beside the live picture is 176 wide, and the level indicator is in it.");
        Check.True(level.Descendants().All(element => element.Name.LocalName is not ("Button" or "ComboBox" or "ListBox" or "ToggleButton")),
            "Nothing to press or choose is left beside the live picture.");
        Check.True(level.Descendants().Any(element => RightColumnAttribute(element, "Text") == "水平") &&
                level.Descendants().Any(element => element.Name.LocalName == "PhotoTiltFigureView"),
            "The level indicator and the tilt figure stay beside the live picture.");
        var under = level.ElementsAfterSelf().First(element => RightColumnAttribute(element, "Grid.Row") == "2");
        // The Agent's rows of the composite (the progress and the result of AutoAdjust) come first, and the sentences of the placement (#463) stand
        // after them: on a low window the bottom of this area is cut first, and the rows must not be what is cut. A third sentence (#304) holds
        // the Agent's reason for a swap or a turn that was not taken while another notice is shown; it is the Agent's sentence as it came, so it
        // stands with the other two. (This check read the two sentences of the placement and then the rows before the rows were put first;
        // the order is the only change to what it expects.)
        var underParts = under.Elements().ToArray();
        Check.True(underParts.Length == 4 && RightColumnAttribute(underParts[0], "ItemsSource") == "{Binding CompositeRows}" &&
                RightColumnAttribute(underParts[1], "Text") == "{Binding RigLayoutLine}" &&
                RightColumnAttribute(underParts[2], "Text") == "{Binding RigLayoutRecordNote}" &&
                RightColumnAttribute(underParts[3], "Text") == "{Binding PlacementAsideReason}" &&
                under.Descendants().All(element => element.Name.LocalName != "Button"),
            "Under the live picture there are only the Agent's rows of the composite and then its sentences of the placement.");

        // On the two-camera capture screen the setup judgement, the camera choice and the sentence of the operating mode take no room; the
        // other routes keep them.
        var setupText = markup.Descendants().Single(element => RightColumnAttribute(element, "Text") == "設置判定");
        var setupCard = setupText.Ancestors().First(element => element.Name.LocalName == "Border");
        Check.True(RightColumnCollapsesOnTheCaptureScreen(setupCard, "Border.Style"),
            "The setup judgement card is collapsed on the two-camera capture screen.");
        var modeText = markup.Descendants().Single(element => RightColumnAttribute(element, "Text") == "{Binding OperatingModeDescription}");
        var modeWrap = modeText.Parent!;
        Check.True(modeWrap.Name.LocalName == "StackPanel" && RightColumnCollapsesOnTheCaptureScreen(modeWrap, "StackPanel.Style") &&
                modeWrap.Descendants().Any(element => RightColumnAttribute(element, "Text") == "{Binding CameraSelectionLabel}"),
            "The camera choice and the sentence of the operating mode are collapsed together on the two-camera capture screen.");

        // The list of saved files is capped on the two-camera capture screen, so that the capture button stays on the screen.
        var saved = RightColumnNamed(markup, "WpdCaptureStage_SavedFilesScroll");
        var cap = saved.Elements().Single(element => element.Name.LocalName == "ScrollViewer.Style").Descendants()
            .Single(element => element.Name.LocalName == "DataTrigger");
        Check.True(RightColumnAttribute(cap, "Binding") == "{Binding IsWpdCaptureStageVisible}" &&
                RightColumnChildren(cap, "Setter").Any(setter => RightColumnAttribute(setter, "Property") == "MaxHeight" && RightColumnAttribute(setter, "Value") == "78") &&
                saved.Descendants().Any(element => RightColumnAttribute(element, "ItemsSource") == "{Binding SavedFiles}"),
            "The saved files scroll inside a fixed height on the two-camera capture screen.");
        var savedItems = saved.Descendants().Single(element => RightColumnAttribute(element, "ItemsSource") == "{Binding SavedFiles}");
        Check.True(RightColumnAttribute(saved, "Margin") == "0,5,0,0" && savedItems.Attribute("Margin") is null,
            "The space above the saved files is given once, by the scrolling area.");
        Check.Equal("False", RightColumnAttribute(saved, "Focusable"));

        // The host takes no room of its own (the card carries the space above it), so that a route or a screen without the card has none.
        Check.True(host.Attribute("Margin") is null && RightColumnAttribute(card, "Margin") == "0,8,0,0",
            "The space above the position card is the card's, not the host's.");
        var returnToAutomatic = card.Descendants().Single(element => RightColumnAttribute(element, "Command") == "{Binding AutomaticCommand}");
        Check.True(RightColumnAttribute(returnToAutomatic, "HorizontalAlignment") == "Left" &&
                RightColumnAttribute(returnToAutomatic, "VerticalAlignment") == "Center",
            "The button that returns to the automatic position keeps its own width, at the left of its cell.");

        // The band of the Agent that ended (#451) is the first thing of the scrolled content of the action column, so that it is in view
        // without scrolling whatever the column holds above the action zone. It is not inside the preparation layer, so it also stays while a
        // result is on the screen. Its parts are the ones #451 gave it.
        var band = RightColumnNamed(markup, "WpdCaptureStage_AgentEndedBand");
        var bandRoot = band.Parent!;
        Check.True(bandRoot.Name.LocalName == "StackPanel" && ReferenceEquals(bandRoot.Elements().First(), band) &&
                bandRoot.Parent!.Name.LocalName == "DataTemplate",
            "The band is the first child of the root of the template of the stage's content.");
        var stageContent = band.Ancestors().First(element => element.Name.LocalName == "ContentControl");
        Check.True(RightColumnAttribute(stageContent, "Content") == "{Binding WpdCaptureStage}" &&
                ReferenceEquals(stageContent.Parent!.Elements().First(), stageContent),
            "The content of the stage is the first thing in the content of the action column.");
        Check.True(stageContent.Ancestors().TakeWhile(element => element.Name.LocalName != "ScrollViewer").Select(element => element.Name.LocalName)
                .SequenceEqual(new[] { "StackPanel", "Border" }) &&
                RightColumnAttribute(stageContent.Ancestors().First(element => element.Name.LocalName == "ScrollViewer"), "Grid.Row") == "3",
            "Nothing but the card and its panel is between the content of the stage and the scrolling area of the action column.");
        Check.True(RightColumnAttribute(band, "Visibility") == "{Binding ShowAgentEnded, Converter={StaticResource BoolToVisibilityConverter}}" &&
                RightColumnAttribute(RightColumnNamed(markup, "WpdCaptureStage_AgentEndedText"), "Text") == "{Binding AgentEndedText}",
            "The band is shown by the stage's flag and says the lifecycle's sentence.");
        var restart = RightColumnNamed(markup, "WpdCaptureStage_RestartAgent");
        Check.True(ReferenceEquals(restart.Ancestors().First(element => element.Name.LocalName == "Border"), band) &&
                RightColumnAttribute(restart, "Command") == "{Binding RestartAgentCommand}" &&
                RightColumnAttribute(restart, "AutomationProperties.AutomationId") == "WpdRestartAgent" &&
                RightColumnAttribute(restart, "Visibility") == "{Binding ShowRestartAgent, Converter={StaticResource BoolToVisibilityConverter}}",
            "The button that starts the Agent again is in the band, with its command, its id and its flag.");

        // The arrow buttons of the other two screens (the composite stage and the integration slot) keep the label of each arrow as it was:
        // the symbol is in the label, on the side that the arrow points to.
        foreach (var prefix in new[] { "WpdCompositeStage_", "IntegrationSlot_" })
        {
            foreach (var (suffix, label) in new[]
            {
                ("StepLeft", "← 左へ"), ("StepRight", "右へ →"), ("StepUp", "↑ 上へ"), ("StepDown", "下へ ↓"),
                ("RotateLeft", "↺ 左に回す"), ("RotateRight", "右に回す ↻"),
            })
            {
                var arrow = RightColumnNamed(markup, prefix + suffix);
                Check.True(arrow.Name.LocalName == "Button" && RightColumnAttribute(arrow, "Content") == label,
                    $"{prefix}{suffix} keeps its label {label}.");
            }
        }

        Console.WriteLine("  wpd-right-column the markup puts the position card in the right column and leaves the level beside the picture");
    }

    private static WpdV3CompositeFrameResult RightColumnFrame(WpdV3StateResult state) => new()
    {
        FrameNumber = state.Composite.FrameNumber,
        PlacementSerial = state.Placement.Serial,
        Width = JoinedWidth,
        Height = JoinedHeight,
        SeamColumn = 100,
        Jpeg = AfJpeg(JoinedWidth, JoinedHeight),
    };

    // The stage's flags that the card reads. Each one says only whether there is a sentence to show; it never decides whether anything may
    // be pressed or what the sentence is.
    private static async Task RightColumnModelAsync()
    {
        var seen = new Dictionary<string, HashSet<bool>>
        {
            ["reason"] = new HashSet<bool>(),
            ["step"] = new HashSet<bool>(),
            ["af"] = new HashSet<bool>(),
        };

        void Judge(WpdCaptureStageViewModel stage, string where)
        {
            var reason = stage.AutoAdjustReason.Length > 0;
            var step = !stage.StepCommand.CanExecute("Left") && stage.StepReason.Length > 0;
            var af = stage.IsFocusGuideVisible || stage.IsMergedAfHintVisible || stage.FocusLines.Count > 0 ||
                stage.JoinedAfLines.Count > 0 || stage.JoinedAfCameraRows.Count > 0;
            Check.True(stage.HasAutoAdjustReason == reason, $"{where}: the AutoAdjust line is shown exactly when it has a sentence.");
            Check.True(stage.HasStepReason == step, $"{where}: the line under the arrows is shown exactly when they cannot be pressed and it has a sentence.");
            Check.True(stage.HasAfSection == af, $"{where}: the AF block is shown exactly when it has a sentence.");
            seen["reason"].Add(reason);
            seen["step"].Add(step);
            seen["af"].Add(af);
        }

        var ctx = await FocusStageAsync(null);
        try
        {
            var stage = ctx.Stage;
            Judge(stage, "no state yet");
            Check.False(stage.HasStepReason, "Before the first state there is no sentence under the arrows.");

            await stage.ApplyStateAsync(State("state-initial"));
            Judge(stage, "live view stopped");

            var ready = State("state-live-ready");
            await stage.ApplyStateAsync(ready);
            Judge(stage, "ready, picture not shown yet");
            Check.True(stage.HasAfSection, "A state with the cameras' focus rows has the AF guide.");

            await stage.ApplyStateAsync(ready, RightColumnFrame(ready));
            Judge(stage, "ready, picture shown");
            Check.False(stage.HasAutoAdjustReason, "AutoAdjust has nothing to explain when it can be pressed.");

            await stage.ApplyStateAsync(FocusState(textA: "af line of the first camera"));
            Judge(stage, "an AF sentence of a camera");
            Check.True(stage.HasAfSection && stage.FocusLines.Count > 0, "The AF sentence of a camera is in the AF block.");

            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            Judge(stage, "individual cameras");
            Check.True(stage.HasStepReason && stage.HasAutoAdjustReason,
                "In the individual cameras both lines say why the position cannot move.");
            Check.Equal(WpdCompositeStageText.StepOffPerCameraView, stage.StepReason);
        }
        finally
        {
            FocusDone(ctx);
        }

        Check.True(seen.Values.All(values => values.Count == 2), "The states above reach both values of each flag.");
        Console.WriteLine("  wpd-right-column the flags of the card follow the sentences the stage has");
    }

    private static bool RightColumnInsideCanvas(Grid canvas, FrameworkElement element)
    {
        var bounds = element.TransformToAncestor(canvas).TransformBounds(new Rect(0, 0, element.ActualWidth, element.ActualHeight));
        return element.IsVisible && element.ActualWidth > 0 && bounds.Left >= -0.5 && bounds.Top >= -0.5 &&
            bounds.Right <= canvas.ActualWidth + 0.5 && bounds.Bottom <= canvas.ActualHeight + 0.5;
    }

    // True when the element is inside the canvas and inside the visible part of every scrolling area above it, at the offset the area has
    // now, so that a person sees it without scrolling. The canvas alone is not enough: the area that scrolls ends above the bottom of the
    // canvas (the margin under the right column and the status bar), and its content is cut at that edge.
    private static bool RightColumnShownWithoutScrolling(Grid canvas, FrameworkElement element)
    {
        if (!RightColumnInsideCanvas(canvas, element))
            return false;
        for (var node = VisualTreeHelper.GetParent(element); node is not null; node = VisualTreeHelper.GetParent(node))
        {
            if (node is not ScrollViewer scroll)
                continue;
            var viewport = scroll.Template?.FindName("PART_ScrollContentPresenter", scroll) as FrameworkElement ?? scroll;
            var bounds = element.TransformToAncestor(viewport).TransformBounds(new Rect(0, 0, element.ActualWidth, element.ActualHeight));
            if (bounds.Left < -0.5 || bounds.Top < -0.5 || bounds.Right > viewport.ActualWidth + 0.5 || bounds.Bottom > viewport.ActualHeight + 0.5)
                return false;
        }

        return true;
    }

    private static string RightColumnWhereIs(Grid canvas, FrameworkElement element)
    {
        var inCanvas = element.TransformToAncestor(canvas).TransformBounds(new Rect(0, 0, element.ActualWidth, element.ActualHeight));
        var text = $"{element.GetType().Name} at {inCanvas} of a canvas {canvas.ActualWidth}x{canvas.ActualHeight}";
        for (var node = VisualTreeHelper.GetParent(element); node is not null; node = VisualTreeHelper.GetParent(node))
            if (node is ScrollViewer scroll)
                return $"{text}; a scrolling area above it shows {scroll.ViewportHeight} of {scroll.ExtentHeight} from {scroll.VerticalOffset}";

        return text;
    }

    // The window on the two-camera capture screen: the card is in the right column and the controls are in it, the setup judgement is
    // gone, the arrows are symbols with the words in the tooltip and the name, and the level column is the narrow one.
    private static async Task RightColumnWindowAsync()
    {
        var client = new FakeClient();
        var (window, stage, _, root) = await FocusWindowAsync(client);
        try
        {
            var canvas = (Grid)window.FindName("RootCanvas");
            var host = (Grid)window.FindName("WpdCaptureStage_PositionHost");
            var card = (Border)window.FindName("WpdCaptureStage_PositionCard");
            var stageArea = (Grid)window.FindName("StageDisplayArea");
            var level = (ScrollViewer)window.FindName("WpdCaptureStage_LevelColumn");
            var afBlock = (StackPanel)window.FindName("WpdCaptureStage_AfBlock");
            var stepReason = (TextBlock)window.FindName("WpdCaptureStage_StepReason");
            var autoAdjustReason = (TextBlock)window.FindName("WpdCaptureStage_AutoAdjustReason");
            var saved = (ScrollViewer)window.FindName("WpdCaptureStage_SavedFilesScroll");

            var ready = State("state-live-ready");
            await stage.ApplyStateAsync(ready, RightColumnFrame(ready));
            window.UpdateLayout();
            Check.True(host.IsVisible && card.IsVisible, "The position card is shown on the preparation screen of the two-camera capture route.");

            // Where it is: right of the picture's area, in the right column, and the controls of the position are inside it.
            var cardBounds = card.TransformToAncestor(canvas).TransformBounds(new Rect(0, 0, card.ActualWidth, card.ActualHeight));
            var areaBounds = stageArea.TransformToAncestor(canvas).TransformBounds(new Rect(0, 0, stageArea.ActualWidth, stageArea.ActualHeight));
            Check.True(cardBounds.Left >= areaBounds.Right - 0.5, $"The card ({cardBounds}) is right of the area of the picture ({areaBounds}).");
            var autoAdjust = (Button)window.FindName("WpdCaptureStage_AutoAdjust");
            Check.True(ReferenceEquals(AncestorOf<Border>(autoAdjust), card), "AutoAdjust is in the position card.");
            var arrows = VisualDescendants<Button>(window).Where(button => ReferenceEquals(button.Command, stage.StepCommand)).ToArray();
            Check.True(arrows.Length == RightColumnArrows.Length && arrows.All(arrow => ReferenceEquals(AncestorOf<Border>(arrow), card)),
                "The six step buttons are in the position card.");
            Check.True(VisualDescendants<Button>(stageArea).All(button => !ReferenceEquals(button.Command, stage.StepCommand) &&
                    !ReferenceEquals(button.Command, stage.AutoAdjustCommand)),
                "Beside the picture there is no step button and no AutoAdjust.");
            Check.True(VisualDescendants<ComboBox>(card).Count() == 2 && !VisualDescendants<ComboBox>(level).Any(),
                "The two choices are in the card, and none is beside the picture.");

            // The arrows: the symbols alone, the words in the tooltip and in the name, in the order of the table.
            var ordered = arrows.OrderBy(arrow => Grid.GetRow(arrow)).ThenBy(arrow => Grid.GetColumn(arrow)).ToArray();
            for (var at = 0; at < ordered.Length; at++)
            {
                var expected = RightColumnArrows[at];
                var arrow = ordered[at];
                Check.Equal(expected.Symbol, arrow.Content?.ToString() ?? string.Empty);
                Check.Equal(expected.Words, arrow.ToolTip as string ?? string.Empty);
                Check.Equal(expected.Words, AutomationProperties.GetName(arrow));
                Check.True(arrow.Command.CanExecute(arrow.CommandParameter) == arrow.IsEnabled, $"{expected.Symbol} is enabled as the step command allows.");
                Check.True(RightColumnShownWithoutScrolling(canvas, arrow),
                    $"{expected.Symbol} is in view without scrolling ({RightColumnWhereIs(canvas, arrow)}).");
            }

            Check.True(RightColumnShownWithoutScrolling(canvas, autoAdjust),
                $"AutoAdjust is in view without scrolling ({RightColumnWhereIs(canvas, autoAdjust)}).");
            var capture = VisualDescendants<Button>(window).SingleOrDefault(button =>
                AutomationProperties.GetAutomationId(button) == "WpdCapturePair" && button.IsVisible);
            Check.True(capture is not null && RightColumnShownWithoutScrolling(canvas, capture),
                "The capture button is in view without scrolling, below the position card" +
                (capture is null ? "." : $" ({RightColumnWhereIs(canvas, capture)})."));

            // The lines of the card follow the stage's flags.
            Check.True(afBlock.IsVisible == stage.HasAfSection && afBlock.IsVisible, "The AF block is shown while there is an AF sentence.");
            Check.True(stepReason.IsVisible == stage.HasStepReason && autoAdjustReason.IsVisible == stage.HasAutoAdjustReason,
                "The two reason lines follow the stage's flags.");
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            window.UpdateLayout();
            Check.True(stepReason.IsVisible && stepReason.Text == WpdCompositeStageText.StepOffPerCameraView,
                "In the individual cameras the line under the arrows says why they cannot be pressed.");
            Check.True(autoAdjustReason.IsVisible && autoAdjustReason.Text == stage.AutoAdjustReason,
                "In the individual cameras the line under AutoAdjust says why it cannot be pressed.");
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            await stage.ApplyStateAsync(ready, RightColumnFrame(ready));
            window.UpdateLayout();
            Check.True(!autoAdjustReason.IsVisible && stepReason.IsVisible == stage.HasStepReason,
                "The line under AutoAdjust takes no room when it can be pressed, and the line under the arrows follows the stage's flag.");

            // The setup judgement is gone on this screen, and the level column is the narrow one.
            Check.True(VisualDescendants<TextBlock>(window).Where(text => text.Text == "設置判定").All(text => !text.IsVisible),
                "The setup judgement is not shown on the two-camera capture screen.");
            var columns = ((Grid)level.Parent).ColumnDefinitions;
            Check.True(Math.Abs(columns[1].ActualWidth - 176) < 0.5 && Math.Abs(columns[0].ActualWidth - (((Grid)level.Parent).ActualWidth - 176)) < 0.5,
                $"The column beside the picture is 176 wide (it is {columns[1].ActualWidth}).");
            Check.True(level.IsVisible && VisualDescendants<Button>(level).Count() == 0,
                "The level column is shown and has no button.");
            Check.Equal(78.0, saved.MaxHeight);

            // The result screen: the card is gone, and the hand adjustment is the one of the result.
            await stage.ApplyStateAsync(State("state-capture-no-condition"));
            window.UpdateLayout();
            Check.True(stage.HasHeldResult && host.IsVisible && !card.IsVisible, "The result screen does not show the position card.");
            Check.True(arrows.All(arrow => !arrow.IsVisible), "The result screen shows none of the preparation arrows.");
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine("  wpd-right-column the window has the position card in the right column and the words in the tooltip");
    }

    // The right column with what an ordinary session puts in it: the Agent's sentence for each camera's AF, the AF sentences of the joined
    // picture and of each camera, the reason the capture is not offered, and five saved files. The capture button, with the reason under it,
    // and the position controls are in view without scrolling the area of the action column. The band of the Agent that ended is in the
    // markup test above (the first thing of that area), because a window on the real lifecycle starts its own Agent.
    private static async Task RightColumnOrdinaryMaterialsWindowAsync()
    {
        var client = new JoinedFake();
        client.CameraAnswer = AfAnswer("af-area-ready");
        var (window, stage, _, root) = await FocusWindowAsync(client);
        try
        {
            var shell = (OperatorShellViewModel)window.DataContext;
            var canvas = (Grid)window.FindName("RootCanvas");
            var autoAdjust = (Button)window.FindName("WpdCaptureStage_AutoAdjust");

            async Task ShowAsync(WpdV3StateResult state)
            {
                client.Answer = JoinedAnswer(state);
                await stage.ApplyStateAsync(state, RightColumnFrame(state));
                client.States.Enqueue(state);
                await stage.PollOnceAsync();
                await System.Windows.Threading.Dispatcher.Yield();
                window.UpdateLayout();
            }

            var ready = FocusState(textA: "focus sentence of the first camera, a little longer than the others",
                textB: "focus sentence of the second camera, a little longer than the others");
            await ShowAsync(ready);
            for (var index = 0; index < 5; index++)
                stage.FileSaved?.Invoke(Path.Combine(root.FullName, $"saved-file-{index}.jpg"));
            window.UpdateLayout();

            Check.True(stage.FocusLines.Count == 2 && stage.JoinedAfLines.Count > 0 && stage.JoinedAfCameraRows.Count == 2,
                "The Agent's AF sentences are on the screen: two for the cameras, the joined picture's and the ones of each camera.");
            Check.Equal(5, shell.SavedFiles.Count);

            const string reason = "the pair capture is not offered yet while the joined picture is drawn again, wait for it to be shown";
            var refused = ready with
            {
                Capture = ready.Capture with
                {
                    Allowed = new WpdV3CaptureAllowed { Allowed = false, Code = "compositeNotReady", Reason = reason },
                },
            };

            foreach (var (name, state, expectedReason) in new[] { ("a capture that is offered", ready, string.Empty), ("a capture with a reason", refused, reason) })
            {
                await ShowAsync(state);
                if (expectedReason.Length > 0)
                    Check.Equal(expectedReason, stage.CaptureReason);
                Check.True(stage.FocusLines.Count == 2 && stage.JoinedAfCameraRows.Count == 2 && shell.SavedFiles.Count == 5,
                    $"{name}: the materials are still all there.");

                var capture = VisualDescendants<Button>(window).SingleOrDefault(button =>
                    AutomationProperties.GetAutomationId(button) == "WpdCapturePair" && button.IsVisible);
                Check.True(capture is not null, $"{name}: the capture button is shown.");
                Check.True(RightColumnShownWithoutScrolling(canvas, capture!),
                    $"{name}: the capture button is in view without scrolling ({RightColumnWhereIs(canvas, capture!)}).");
                if (expectedReason.Length > 0)
                {
                    var reasonText = VisualDescendants<TextBlock>(AncestorOf<StackPanel>(capture!)).SingleOrDefault(text => text.Text == expectedReason);
                    Check.True(reasonText is not null && reasonText.IsVisible && RightColumnShownWithoutScrolling(canvas, reasonText),
                        $"{name}: the reason under the capture button is in view without scrolling" +
                        (reasonText is null ? "." : $" ({RightColumnWhereIs(canvas, reasonText)})."));
                }

                Check.True(RightColumnShownWithoutScrolling(canvas, autoAdjust),
                    $"{name}: AutoAdjust is in view without scrolling ({RightColumnWhereIs(canvas, autoAdjust)}).");
                foreach (var arrow in VisualDescendants<Button>(window).Where(button => ReferenceEquals(button.Command, stage.StepCommand)))
                {
                    Check.True(RightColumnShownWithoutScrolling(canvas, arrow),
                        $"{name}: {arrow.Content} is in view without scrolling ({RightColumnWhereIs(canvas, arrow)}).");
                }
            }
        }
        finally
        {
            await FocusWindowDoneAsync(window, stage, root);
        }

        Console.WriteLine("  wpd-right-column the capture button and the position controls are in view with the ordinary sentences and files");
    }

    // A route that is not the two-camera capture screen keeps the setup judgement and has no position card.
    private static async Task RightColumnOtherRouteWindowAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-right-column-other-");
        var window = new MainWindow(root.FullName)
        {
            Left = -10000,
            Top = -10000,
            ShowActivated = false,
            ShowInTaskbar = false,
        };
        try
        {
            window.Show();
            await System.Windows.Threading.Dispatcher.Yield();
            var shell = (OperatorShellViewModel)window.DataContext;
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            window.UpdateLayout();
            Check.False(shell.IsWpdCaptureStageVisible, "The ordinary composition is not the two-camera capture screen.");
            var host = (Grid)window.FindName("WpdCaptureStage_PositionHost");
            Check.True(!host.IsVisible && host.Visibility == Visibility.Collapsed, "The position card is not on another route.");
            var setupTexts = VisualDescendants<TextBlock>(window).Where(text => text.Text == "設置判定").ToArray();
            Check.True(setupTexts.Length == 1 && AncestorOf<Border>(setupTexts[0]).Visibility == Visibility.Visible,
                "The setup judgement card is kept on another route.");
        }
        finally
        {
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-right-column another route keeps the setup judgement and shows no position card");
    }

    // The ordinary route (one camera at a time, which is the window without the two-camera capture screen) keeps the camera choice and the
    // sentence of the operating mode that the capture screen collapses: the list is shown, its label is shown, and the sentence is not empty.
    private static async Task RightColumnSingleCameraRouteWindowAsync()
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-right-column-single-");
        var window = new MainWindow(root.FullName)
        {
            Left = -10000,
            Top = -10000,
            ShowActivated = false,
            ShowInTaskbar = false,
        };
        try
        {
            window.Show();
            await System.Windows.Threading.Dispatcher.Yield();
            var shell = (OperatorShellViewModel)window.DataContext;
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            window.UpdateLayout();
            Check.False(shell.IsWpdCaptureStageVisible, "The ordinary composition is not the two-camera capture screen.");

            var choice = VisualDescendants<ListBox>(window).Single(list => AutomationProperties.GetName(list) == "運用対象カメラの選択");
            Check.True(choice.IsVisible, "The camera choice is shown on the route of one camera.");
            Check.True(shell.CameraSelectionLabel.Length > 0 &&
                    VisualDescendants<TextBlock>(window).Any(text => text.IsVisible && text.Text == shell.CameraSelectionLabel),
                "The label of the camera choice is shown.");
            Check.True(shell.OperatingModeDescription.Length > 0, "The sentence of the operating mode is not empty.");
            Check.True(VisualDescendants<TextBlock>(window).Count(text => text.IsVisible && text.Text == shell.OperatingModeDescription) == 1,
                "The sentence of the operating mode is shown once.");
        }
        finally
        {
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-right-column the route of one camera keeps the camera choice and the sentence of the operating mode");
    }
}
