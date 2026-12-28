using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.Foundation;

/// <summary>
/// The one place that maps what the stage 2 codec reads (<c>a0.camera-agent.wpd-dual.v2</c>) to the types the screen
/// reads (<see cref="LiveCompositeStatus"/>, <see cref="LiveHandStepTable"/>, <see cref="LiveCompositePicture"/>,
/// <see cref="LiveHandStepRequest"/>). The display types do not depend on a version of the wire, so a later version
/// adds a mapping of its own and the screen does not change.
/// </summary>
/// <remarks>
/// <para>
/// Every value of every enum is written out in its own arm, so a value added to either side stops the build here
/// instead of being passed on. A value that is not one of the named ones is refused with an
/// <see cref="ArgumentOutOfRangeException"/>. No sentence is changed on the way: the words are the Agent's and are
/// copied as they are.
/// </para>
/// <para>
/// Nothing in the operator screen or the Agent client calls this yet.
/// </para>
/// </remarks>
public static class LiveCompositeStatusFromWpdV2
{
    /// <summary>The arguments of one hand step as the stage 2 client and codec take them.</summary>
    public readonly record struct StepArguments(
        string CameraAlias,
        WpdV2StepDirection Direction,
        WpdV2StepSize Size,
        int SeenSerial);

    /// <summary>
    /// What <c>hello</c> fixes for the whole run: the directions (one fixed table of the agreement, in its order) and the
    /// step sizes with the Agent's sentence for each amount.
    /// </summary>
    public static LiveHandStepTable ToHandStepTable(WpdV2HelloResult hello)
    {
        ArgumentNullException.ThrowIfNull(hello);
        return LiveHandStepTable.Create(
            Enum.GetValues<WpdV2StepDirection>().Select(direction => ToDisplay(direction)).ToArray(),
            hello.Sizes.Select(entry => new LiveHandStepOption(ToDisplay(entry.Size), entry.Text)).ToArray());
    }

    /// <summary>
    /// What <c>state</c> says now. The stage is the one <c>hello</c> reported, and the aliases of the movable cameras are
    /// the ones <c>hello</c> listed; the Agent's words for them come from the state, because they follow the condition.
    /// A state that does not belong to the hello it is read with is refused: its level lines must be the hello's cameras
    /// in the same order, and its movable cameras the hello's movable ones.
    /// </summary>
    public static LiveCompositeStatus ToStatus(WpdV2HelloResult hello, WpdV2StateResult state)
    {
        ArgumentNullException.ThrowIfNull(hello);
        ArgumentNullException.ThrowIfNull(state);
        if (!state.Level.Select(entry => entry.Alias).SequenceEqual(hello.Cameras, StringComparer.Ordinal))
        {
            throw new ArgumentException("The state's level lines are not for the cameras hello listed.", nameof(state));
        }

        if (!state.StepCameras.Select(camera => camera.Alias).SequenceEqual(hello.MovableCameras, StringComparer.Ordinal))
        {
            throw new ArgumentException("The state's movable cameras are not the ones hello listed.", nameof(state));
        }

        var stepPress = state.Presses.Where(press => press.Press == WpdV2Press.StepPosition).ToArray();
        if (stepPress.Length != 1)
        {
            throw new ArgumentException("The state must carry the permission of the hand step exactly once.", nameof(state));
        }

        if (!state.Composite.Unconfirmed)
        {
            throw new ArgumentException("The joined video must be marked as not verified.", nameof(state));
        }

        return LiveCompositeStatus.Create(
            hello.Stage,
            ToDisplay(state.Composite.Status),
            state.Composite.FrameNumber,
            state.Composite.Rows.Select(row => new LiveCompositeRow(row.Kind, row.Text)).ToArray(),
            new LiveCompositePlacement(ToDisplay(state.Placement.Source), state.Placement.Serial),
            state.Level
                .Select(entry => new LiveCompositeLevel(entry.Alias, entry.Position, ToDisplay(entry.Mark), entry.Text))
                .ToArray(),
            state.StepCameras.Select(camera => new LiveHandStepCamera(camera.Alias, camera.Text)).ToArray(),
            stepPress[0].Allowed ? LiveCompositePressPermission.Allow() : LiveCompositePressPermission.Deny(stepPress[0].Reason));
    }

    /// <summary>
    /// <see cref="ToStatus"/> for a screen that must not stop on a state it cannot read: false when <see cref="ToStatus"/>
    /// throws an <see cref="ArgumentException"/> or one of its subclasses (such as <see cref="ArgumentOutOfRangeException"/>):
    /// the state breaks the agreement, so it is not read at all, there is no status and no hand step is pressable, and the
    /// screen shows <see cref="NotTrustedDecision"/>. An argument that is null is the caller's mistake and is thrown.
    /// </summary>
    public static bool TryToStatus(WpdV2HelloResult hello, WpdV2StateResult state, out LiveCompositeStatus? status)
    {
        ArgumentNullException.ThrowIfNull(hello);
        ArgumentNullException.ThrowIfNull(state);
        try
        {
            status = ToStatus(hello, state);
            return true;
        }
        catch (ArgumentException)
        {
            status = null;
            return false;
        }
    }

    /// <summary>The decision for the hand steps when <see cref="TryToStatus"/> said no: not pressable, with the fixed words.</summary>
    public static OperatorActionDecision NotTrustedDecision() => OperatorActionDecision.Block(LiveCompositeStatus.AgentNotTrusted);

    /// <summary>
    /// The picture that is on the screen, from the Agent's answer to the request for a picture. This is the only place
    /// a picture is made: the position serial comes from the answer (the position the picture was drawn at) and is never
    /// taken from a state.
    /// </summary>
    public static LiveCompositePicture ToPicture(WpdV2CompositeFrameResult frame)
    {
        ArgumentNullException.ThrowIfNull(frame);
        return LiveCompositePicture.Create(frame.FrameNumber, frame.PlacementSerial);
    }

    /// <summary>The arguments the stage 2 client and <c>CreateStepPositionRequest</c> take for one request of the screen.</summary>
    public static StepArguments ToStepArguments(LiveHandStepRequest request)
    {
        ArgumentNullException.ThrowIfNull(request);
        return new StepArguments(request.CameraAlias, ToCodec(request.Direction), ToCodec(request.Size), request.SeenSerial);
    }

#pragma warning disable CS8524 // A value with no name is refused by RequireDefined before each switch; a named value left out is still CS8509.

    public static LiveHandStepDirection ToDisplay(WpdV2StepDirection value)
    {
        RequireDefined(value);
        return value switch
        {
            WpdV2StepDirection.Left => LiveHandStepDirection.Left,
            WpdV2StepDirection.Right => LiveHandStepDirection.Right,
            WpdV2StepDirection.Up => LiveHandStepDirection.Up,
            WpdV2StepDirection.Down => LiveHandStepDirection.Down,
            WpdV2StepDirection.RotateCcw => LiveHandStepDirection.RotateCcw,
            WpdV2StepDirection.RotateCw => LiveHandStepDirection.RotateCw,
        };
    }

    public static LiveHandStepSize ToDisplay(WpdV2StepSize value)
    {
        RequireDefined(value);
        return value switch
        {
            WpdV2StepSize.Fine => LiveHandStepSize.Fine,
            WpdV2StepSize.Coarse => LiveHandStepSize.Coarse,
            WpdV2StepSize.Pixel => LiveHandStepSize.Pixel,
        };
    }

    public static LiveCompositeDrawState ToDisplay(WpdV2CompositeStatus value)
    {
        RequireDefined(value);
        return value switch
        {
            WpdV2CompositeStatus.Unavailable => LiveCompositeDrawState.Unavailable,
            WpdV2CompositeStatus.Drawn => LiveCompositeDrawState.Drawn,
            WpdV2CompositeStatus.NotBuilt => LiveCompositeDrawState.NotBuilt,
        };
    }

    public static LiveCompositePlacementSource ToDisplay(WpdV2PlacementSource value)
    {
        RequireDefined(value);
        return value switch
        {
            WpdV2PlacementSource.None => LiveCompositePlacementSource.None,
            WpdV2PlacementSource.FixedCondition => LiveCompositePlacementSource.FixedCondition,
            WpdV2PlacementSource.Manual => LiveCompositePlacementSource.Manual,
        };
    }

    public static LiveCompositeLevelMark ToDisplay(WpdV2LevelMark value)
    {
        RequireDefined(value);
        return value switch
        {
            WpdV2LevelMark.None => LiveCompositeLevelMark.None,
            WpdV2LevelMark.Collecting => LiveCompositeLevelMark.Collecting,
            WpdV2LevelMark.BodyUnverified => LiveCompositeLevelMark.BodyUnverified,
        };
    }

    public static WpdV2StepDirection ToCodec(LiveHandStepDirection value)
    {
        RequireDefined(value);
        return value switch
        {
            LiveHandStepDirection.Left => WpdV2StepDirection.Left,
            LiveHandStepDirection.Right => WpdV2StepDirection.Right,
            LiveHandStepDirection.Up => WpdV2StepDirection.Up,
            LiveHandStepDirection.Down => WpdV2StepDirection.Down,
            LiveHandStepDirection.RotateCcw => WpdV2StepDirection.RotateCcw,
            LiveHandStepDirection.RotateCw => WpdV2StepDirection.RotateCw,
        };
    }

    public static WpdV2StepSize ToCodec(LiveHandStepSize value)
    {
        RequireDefined(value);
        return value switch
        {
            LiveHandStepSize.Fine => WpdV2StepSize.Fine,
            LiveHandStepSize.Coarse => WpdV2StepSize.Coarse,
            LiveHandStepSize.Pixel => WpdV2StepSize.Pixel,
        };
    }

#pragma warning restore CS8524

    private static void RequireDefined<TEnum>(TEnum value)
        where TEnum : struct, Enum
    {
        if (!Enum.IsDefined(value))
        {
            throw new ArgumentOutOfRangeException(nameof(value), value, "The value is not one the agreement or the screen knows.");
        }
    }
}
