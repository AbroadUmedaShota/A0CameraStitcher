namespace A0CameraStitcher.M3.Foundation.Hardware;

// The types of the optional read `resultOriginals` of a0.camera-agent.wpd-dual.v3 (#458): what a view model holds of the answer (whether
// the saved originals of the result on the screen may be taken out, the result the answer belongs to, those originals, and the name of
// the button and the sentence under it). They carry what the Agent said and nothing else: no path, no sentence of their own and no
// judgement of the picture. The checks that the answer decides alone are made by WpdCameraAgentProtocolV3Codec when the answer is read
// (the file WpdCameraAgentProtocolV3ResultOriginals.cs).

/// <summary>
/// The answer to <c>resultOriginals</c> (#458). The app shows <see cref="Label"/> and <see cref="Note"/> as they are, and uses the answer
/// only for the result that has the same run and the same originals.
/// </summary>
public sealed record WpdV3ResultOriginals
{
    /// <summary>False when the result on the screen has no original to take out; then the run is null, the list is empty and both sentences are empty.</summary>
    public required bool Offered { get; init; }

    /// <summary>The run of the result the answer belongs to; null exactly when <see cref="Offered"/> is false.</summary>
    public required string? RunId { get; init; }

    /// <summary>One or two originals (role Original, with the camera), in the order and with the values of the result's images.</summary>
    public required IReadOnlyList<WpdV3Image> Originals { get; init; }

    /// <summary>The name of the button, made by the Agent.</summary>
    public required string Label { get; init; }

    /// <summary>The sentence under the button, made by the Agent.</summary>
    public required string Note { get; init; }
}

/// <summary>
/// The saved originals of the result on the screen (#458, optional). A refusal with UnsupportedOperation means the Agent has no such part,
/// and the screen offers no output of the originals. Reading changes nothing in the Agent; the Agent sends nothing to a camera for it.
/// </summary>
public interface IWpdResultOriginalsClient
{
    Task<WpdV3Reply<WpdV3ResultOriginals>> ReadResultOriginalsAsync(CancellationToken cancellationToken = default);
}
