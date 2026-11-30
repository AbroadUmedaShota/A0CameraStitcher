namespace A0CameraStitcher.M3.Foundation;

/// <summary>Whether the Camera Agent has a joined video picture for the position it holds.</summary>
public enum LiveCompositeDrawState
{
    /// <summary>No picture can be shown (live is not running, a condition is missing, and so on).</summary>
    Unavailable,

    /// <summary>A picture exists for the position the Agent holds (or is being redrawn for a new one).</summary>
    Drawn,

    /// <summary>The position could not be drawn; the newest picture that could be drawn is still the one served.</summary>
    NotBuilt,
}

/// <summary>Where the position the Agent holds came from.</summary>
public enum LiveCompositePlacementSource
{
    /// <summary>The condition has not been read yet.</summary>
    None,

    /// <summary>The position written in the condition.</summary>
    FixedCondition,

    /// <summary>A position moved by hand steps.</summary>
    Manual,
}

/// <summary>What the Agent says about the body level indicator of one camera.</summary>
public enum LiveCompositeLevelMark
{
    /// <summary>No value is shown; the text is one fixed sentence that does not mention an amount or a direction.</summary>
    None,

    /// <summary>The body value is being averaged.</summary>
    Collecting,

    /// <summary>A body value the Agent marks as not verified.</summary>
    BodyUnverified,
}

public enum LiveHandStepDirection
{
    Left,
    Right,
    Up,
    Down,
    RotateCcw,
    RotateCw,
}

public enum LiveHandStepSize
{
    Fine,
    Coarse,
}

/// <summary>One line of the band under the joined video. The text is the Agent's, byte for byte.</summary>
public sealed record LiveCompositeRow(string Kind, string Text);

/// <summary>The position report. <paramref name="Serial"/> is the Agent's counter; the screen only compares it.</summary>
public sealed record LiveCompositePlacement(LiveCompositePlacementSource Source, long Serial);

/// <summary>One camera's line of the level indicator. The text is the Agent's, byte for byte.</summary>
public sealed record LiveCompositeLevel(string Alias, LiveCompositeLevelMark Mark, string Text);

/// <summary>The Agent's answer to "can this press be taken now". The reason is the Agent's, byte for byte.</summary>
public sealed record LiveCompositePressPermission(bool Allowed, string Reason);

/// <summary>The joined video picture that is on the screen: the Agent's frame number and the position serial it was drawn at.</summary>
public sealed record LiveCompositePicture(long FrameNumber, long PlacementSerial);

/// <summary>One step size the Agent offers, with its own sentence for the amount.</summary>
public sealed record LiveHandStepOption(LiveHandStepSize Size, string Text);

/// <summary>One camera the Agent lets the operator move, with its own words for naming it on the screen.</summary>
public sealed record LiveHandStepCamera(string Alias, string Text);

/// <summary>
/// A hand step the operator asks for. The screen sends these four values and nothing else: it never says how far
/// a step moves, and it does not look at the range the position may take. Only <see cref="LiveHandStepTable.CreateRequest"/>
/// makes one.
/// </summary>
public sealed record LiveHandStepRequest
{
    internal LiveHandStepRequest(string cameraAlias, LiveHandStepDirection direction, LiveHandStepSize size, long seenSerial)
    {
        CameraAlias = cameraAlias;
        Direction = direction;
        Size = size;
        SeenSerial = seenSerial;
    }

    public string CameraAlias { get; }

    public LiveHandStepDirection Direction { get; }

    public LiveHandStepSize Size { get; }

    /// <summary>The position serial of the picture that was on the screen when the operator pressed.</summary>
    public long SeenSerial { get; }
}

/// <summary>
/// What the Agent offers for hand steps (its answer to the first question): the cameras that may be moved with the
/// Agent's own words for each, the six directions and the step sizes with the Agent's own sentence for each amount.
/// </summary>
public sealed class LiveHandStepTable
{
    private LiveHandStepTable(
        IReadOnlyList<LiveHandStepCamera> movableCameras,
        IReadOnlyList<LiveHandStepDirection> directions,
        IReadOnlyList<LiveHandStepOption> sizes)
    {
        MovableCameras = movableCameras;
        Directions = directions;
        Sizes = sizes;
    }

    /// <summary>The cameras that may be moved, in the Agent's order. The reference camera is not among them.</summary>
    public IReadOnlyList<LiveHandStepCamera> MovableCameras { get; }

    public IReadOnlyList<LiveHandStepDirection> Directions { get; }

    public IReadOnlyList<LiveHandStepOption> Sizes { get; }

    public static LiveHandStepTable Create(
        IReadOnlyList<LiveHandStepCamera> movableCameras,
        IReadOnlyList<LiveHandStepDirection> directions,
        IReadOnlyList<LiveHandStepOption> sizes)
    {
        ArgumentNullException.ThrowIfNull(movableCameras);
        ArgumentNullException.ThrowIfNull(directions);
        ArgumentNullException.ThrowIfNull(sizes);
        if (movableCameras.Any(camera => camera is null || camera.Alias is null || camera.Text is null) ||
            movableCameras.Select(camera => camera.Alias).Distinct(StringComparer.Ordinal).Count() != movableCameras.Count)
        {
            throw new ArgumentException("The movable cameras must carry a name and words, and not be repeated.", nameof(movableCameras));
        }

        if (directions.Any(direction => !Enum.IsDefined(direction)) || directions.Distinct().Count() != directions.Count)
        {
            throw new ArgumentException("The directions must be known and not repeated.", nameof(directions));
        }

        if (sizes.Any(option => option is null || option.Text is null || !Enum.IsDefined(option.Size)) ||
            sizes.Select(option => option.Size).Distinct().Count() != sizes.Count)
        {
            throw new ArgumentException("The step sizes must be known, carry a sentence and not be repeated.", nameof(sizes));
        }

        return new LiveHandStepTable(
            Array.AsReadOnly(movableCameras.ToArray()),
            Array.AsReadOnly(directions.ToArray()),
            Array.AsReadOnly(sizes.ToArray()));
    }

    /// <summary>
    /// Builds the request for one press. A camera the table does not list (the reference camera, a name in another
    /// letter case, an unknown name), a direction or size the table does not offer, and a picture that is not on the
    /// screen are refused here, so a request that the Agent would refuse by its own table is not written.
    /// </summary>
    public LiveHandStepRequest CreateRequest(
        string cameraAlias,
        LiveHandStepDirection direction,
        LiveHandStepSize size,
        LiveCompositePicture seenPicture)
    {
        ArgumentNullException.ThrowIfNull(cameraAlias);
        ArgumentNullException.ThrowIfNull(seenPicture);
        if (!MovableCameras.Any(camera => string.Equals(camera.Alias, cameraAlias, StringComparison.Ordinal)))
        {
            throw new ArgumentException("The camera is not one the Agent lets the operator move.", nameof(cameraAlias));
        }

        if (!Directions.Contains(direction))
        {
            throw new ArgumentException("The direction is not in the Agent's table.", nameof(direction));
        }

        if (!Sizes.Any(option => option.Size == size))
        {
            throw new ArgumentException("The step size is not in the Agent's table.", nameof(size));
        }

        if (seenPicture.PlacementSerial < 0)
        {
            throw new ArgumentException("The picture's position serial cannot be negative.", nameof(seenPicture));
        }

        return new LiveHandStepRequest(cameraAlias, direction, size, seenPicture.PlacementSerial);
    }
}

/// <summary>
/// What the Camera Agent says about the joined video, kept as the Agent said it. Every sentence (the band rows, the
/// level lines, the reason a press is not allowed) is held without being rewritten, shortened or trimmed, and no
/// number is worked out here: this type only holds and compares. The "not verified" row cannot be dropped.
/// </summary>
/// <remarks>
/// Nothing in the operator screen or the Agent client builds this type yet; it is the shape the screen will read once
/// the stage that carries the joined video is switched on. The wire checks (field set, sizes, ordering across the answers
/// of one Agent) belong to the codec; this type refuses only what would let a screen show a joined video without the
/// "not verified" row or a counter that is not a count.
/// </remarks>
public sealed class LiveCompositeStatus
{
    /// <summary>The Agent stage that carries the joined video and the hand steps.</summary>
    public const int CompositeStage = 2;

    /// <summary>The <c>kind</c> of the band row that says the joined video is not verified. It is always the first row.</summary>
    public const string UnconfirmedRowKind = "unconfirmed";

    /// <summary>
    /// Shown when the Agent does not allow a press and gives no reason. The Agent's own reason is always used when there is one.
    /// </summary>
    public const string AgentGaveNoReason = "カメラ用のプログラムが今は受け付けません";

    private LiveCompositeStatus(
        int agentStage,
        LiveCompositeDrawState drawState,
        long frameNumber,
        IReadOnlyList<LiveCompositeRow> rows,
        LiveCompositePlacement placement,
        IReadOnlyList<LiveCompositeLevel> levels,
        LiveCompositePressPermission stepPosition)
    {
        AgentStage = agentStage;
        DrawState = drawState;
        FrameNumber = frameNumber;
        Rows = rows;
        Placement = placement;
        Levels = levels;
        StepPosition = stepPosition;
    }

    /// <summary>The stage the Agent reported when it was asked who it is.</summary>
    public int AgentStage { get; }

    public LiveCompositeDrawState DrawState { get; }

    /// <summary>The Agent's number of the newest picture; 0 when there is none.</summary>
    public long FrameNumber { get; }

    /// <summary>The band rows in the order the Agent sent them. The first row is the "not verified" row.</summary>
    public IReadOnlyList<LiveCompositeRow> Rows { get; }

    public LiveCompositePlacement Placement { get; }

    /// <summary>One line per camera, in the Agent's camera order.</summary>
    public IReadOnlyList<LiveCompositeLevel> Levels { get; }

    /// <summary>Whether the Agent takes a hand step now, and the Agent's reason when it does not.</summary>
    public LiveCompositePressPermission StepPosition { get; }

    public static LiveCompositeStatus Create(
        int agentStage,
        LiveCompositeDrawState drawState,
        long frameNumber,
        IReadOnlyList<LiveCompositeRow> rows,
        LiveCompositePlacement placement,
        IReadOnlyList<LiveCompositeLevel> levels,
        LiveCompositePressPermission stepPosition)
    {
        ArgumentNullException.ThrowIfNull(rows);
        ArgumentNullException.ThrowIfNull(placement);
        ArgumentNullException.ThrowIfNull(levels);
        ArgumentNullException.ThrowIfNull(stepPosition);
        if (!Enum.IsDefined(drawState))
        {
            throw new ArgumentException("The draw state is not one the Agent reports.", nameof(drawState));
        }

        if (frameNumber < 0 || placement.Serial < 0)
        {
            throw new ArgumentException("A picture number and a position serial cannot be negative.");
        }

        if (!Enum.IsDefined(placement.Source))
        {
            throw new ArgumentException("The position source is not one the Agent reports.", nameof(placement));
        }

        if (rows.Count == 0 || rows.Any(row => row is null || row.Kind is null || row.Text is null))
        {
            throw new ArgumentException("The band needs rows, and each row needs a kind and a sentence.", nameof(rows));
        }

        if (!string.Equals(rows[0].Kind, UnconfirmedRowKind, StringComparison.Ordinal))
        {
            throw new ArgumentException("The first band row must be the \"not verified\" row.", nameof(rows));
        }

        if (levels.Any(level => level is null || level.Alias is null || level.Text is null || !Enum.IsDefined(level.Mark)))
        {
            throw new ArgumentException("Each level line needs a camera, a known mark and a sentence.", nameof(levels));
        }

        if (stepPosition.Reason is null)
        {
            throw new ArgumentException("The permission needs a reason text (empty when there is none).", nameof(stepPosition));
        }

        return new LiveCompositeStatus(
            agentStage,
            drawState,
            frameNumber,
            Array.AsReadOnly(rows.ToArray()),
            placement,
            Array.AsReadOnly(levels.ToArray()),
            stepPosition);
    }

    /// <summary>
    /// True when the picture was drawn for an older position than the one the Agent holds now. Only the two counters are
    /// compared; the screen does not decide what an older picture means beyond saying that it is not the current position.
    /// </summary>
    public bool PictureIsBehind(LiveCompositePicture picture)
    {
        ArgumentNullException.ThrowIfNull(picture);
        return picture.PlacementSerial < Placement.Serial;
    }
}
