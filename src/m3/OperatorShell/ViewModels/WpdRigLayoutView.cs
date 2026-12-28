using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.OperatorShell.ViewModels;

/// <summary>The side of the joined picture a camera is shown at.</summary>
internal enum WpdRigSide
{
    Left,
    Right,
}

/// <summary>
/// What the screen takes from the Agent's <c>rigLayout</c> answer (#463). Every field is the Agent's: the screen shows the sentences
/// and the order, and decides nothing about them. This is the only place that reads the fields of the answer.
/// The turn (stage 2): the quarter turns of each side as the Agent answered them, and whether the Agent offers the turn at all
/// (<see cref="TurnOffered"/>; an Agent that answers <c>turn</c> as null offers none, and its counts are not used to turn anything).
/// <see cref="Calibrated"/> is the Agent's own flag of whether the placement is the one of the calibration in force; the screen only shows a
/// mark for it and never reads the sentence to decide anything.
/// </summary>
internal sealed record WpdRigLayoutView(
    int RigLayoutSerial,
    string LeftCamera,
    string LeftHeading,
    string RightCamera,
    string RightHeading,
    string Line,
    string RecordNote,
    bool SwapAllowed,
    string SwapReason,
    int LeftQuarterTurns = 0,
    int RightQuarterTurns = 0,
    bool TurnOffered = false,
    bool TurnAllowed = false,
    string TurnReason = "",
    bool Calibrated = true)
{
    public static WpdRigLayoutView From(WpdV3RigLayout answer) => new(
        answer.RigLayoutSerial,
        answer.Left.Camera,
        answer.Left.Heading,
        answer.Right.Camera,
        answer.Right.Heading,
        answer.Line ?? string.Empty,
        answer.RecordNote ?? string.Empty,
        answer.SwapSides.Allowed,
        answer.SwapSides.Reason ?? string.Empty,
        answer.Left.QuarterTurns,
        answer.Right.QuarterTurns,
        answer.Turn is not null,
        answer.Turn?.Allowed ?? false,
        answer.Turn?.Reason ?? string.Empty,
        answer.Calibrated);

    /// <summary>The quarter turns the Agent answered for a camera's side; 0 for an alias that is neither of the two cameras of the layout.</summary>
    public int QuarterTurnsOf(string? alias) => SideOf(alias) switch
    {
        WpdRigSide.Left => LeftQuarterTurns,
        WpdRigSide.Right => RightQuarterTurns,
        _ => 0,
    };

    /// <summary>
    /// The clockwise angle a camera's own picture is drawn at: 90 degrees for each quarter turn the Agent answered for its side. 0 when the
    /// Agent offers no turn (an older Agent keeps the picture as it always was) and for an alias that is not in the layout.
    /// </summary>
    public double PictureAngleOf(string? alias) => TurnOffered ? 90.0 * QuarterTurnsOf(alias) : 0.0;

    /// <summary>The side of a camera, or null for an alias that is neither of the two cameras of the layout.</summary>
    public WpdRigSide? SideOf(string? alias)
    {
        if (string.Equals(alias, LeftCamera, StringComparison.Ordinal))
        {
            return WpdRigSide.Left;
        }

        return string.Equals(alias, RightCamera, StringComparison.Ordinal) ? WpdRigSide.Right : null;
    }

    /// <summary>The heading of a camera's pane, as the Agent words it.</summary>
    public string HeadingOf(string? alias) => SideOf(alias) switch
    {
        WpdRigSide.Left => LeftHeading,
        WpdRigSide.Right => RightHeading,
        _ => string.Empty,
    };

    /// <summary>The alias of the camera at a side.</summary>
    public string CameraAt(WpdRigSide side) => side == WpdRigSide.Left ? LeftCamera : RightCamera;
}

/// <summary>
/// The order the cameras are drawn in. The Agent's lists (<c>state</c>, <c>level</c>, <c>focus</c>) keep their own order; only what is
/// drawn is arranged, and a row is always found by its alias.
/// </summary>
internal static class WpdRigPlacement
{
    /// <summary>
    /// The items from left to right: the camera at the left side first, the camera at the right side next, any other item after them in its
    /// own order. Without a layout the same list instance is returned, so an old Agent keeps its order and its list.
    /// </summary>
    public static IReadOnlyList<T> InPlacedOrder<T>(IReadOnlyList<T> items, Func<T, string?> aliasOf, WpdRigLayoutView? layout)
    {
        if (layout is null)
        {
            return items;
        }

        var ordered = new List<T>(items.Count);
        foreach (var side in new[] { WpdRigSide.Left, WpdRigSide.Right })
        {
            foreach (var item in items)
            {
                if (layout.SideOf(aliasOf(item)) == side)
                {
                    ordered.Add(item);
                }
            }
        }

        foreach (var item in items)
        {
            if (layout.SideOf(aliasOf(item)) is null)
            {
                ordered.Add(item);
            }
        }

        return ordered;
    }

    /// <summary>
    /// The item of the camera at a side. With a layout the item is found by the alias of that camera only, and there is none when no item
    /// carries it: a press is never sent to the other camera. Without a layout the item at the position of the side in the list (left
    /// first) is used, as an old Agent has it. Null when there is none.
    /// </summary>
    public static T? ItemAt<T>(IReadOnlyList<T> items, Func<T, string?> aliasOf, WpdRigLayoutView? layout, WpdRigSide side)
        where T : class
    {
        if (layout is not null)
        {
            var alias = layout.CameraAt(side);
            foreach (var item in items)
            {
                if (string.Equals(aliasOf(item), alias, StringComparison.Ordinal))
                {
                    return item;
                }
            }

            return null;
        }

        var index = side == WpdRigSide.Left ? 0 : 1;
        return index < items.Count ? items[index] : null;
    }

    /// <summary>The side word of the camera <paramref name="alias"/> for a screen reader; the old position rule when there is no layout.</summary>
    public static string SideWordOf(string? alias, int fallbackIndex, WpdRigLayoutView? layout) =>
        layout?.SideOf(alias) switch
        {
            WpdRigSide.Left => "左",
            WpdRigSide.Right => "右",
            _ => WpdJoinedAfFrameLook.SideOf(fallbackIndex),
        };
}

/// <summary>A heading band dropped on another heading band: the camera whose band was grabbed and the camera whose band it was dropped on.</summary>
internal sealed record WpdBandDrop(string FromAlias, string OnAlias);

/// <summary>
/// The state of one drag of a heading band, without a window: it begins on the band of a camera and ends on a band or not. A drop is made
/// only when the end is on the band of the other camera. A drag that is cancelled (the capture is lost, the window is deactivated) makes
/// no drop. One <see cref="End"/> gives at most one drop.
/// </summary>
internal sealed class WpdBandDrag
{
    private string? _fromAlias;

    public bool IsActive => _fromAlias is not null;

    public string? FromAlias => _fromAlias;

    public void Begin(string alias) => _fromAlias = string.IsNullOrEmpty(alias) ? null : alias;

    public void Cancel() => _fromAlias = null;

    /// <summary>Ends the drag. <paramref name="droppedOnAlias"/> is the camera whose band is under the pointer, or null for any other place.</summary>
    public WpdBandDrop? End(string? droppedOnAlias)
    {
        var from = _fromAlias;
        _fromAlias = null;
        if (from is null || string.IsNullOrEmpty(droppedOnAlias) || string.Equals(from, droppedOnAlias, StringComparison.Ordinal))
        {
            return null;
        }

        return new WpdBandDrop(from, droppedOnAlias);
    }
}
