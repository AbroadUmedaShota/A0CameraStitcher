namespace A0CameraStitcher.M3.OperatorShell.Hardware;

/// <summary>
/// What the WPD live stage needs from the Agent's life: the current state, a start that returns the client,
/// and the end. <see cref="WpdCameraAgentLifecycle"/> is the real one; the stage's tests give a fake.
/// </summary>
public interface IWpdAgentHost
{
    WpdAgentLifecycleSnapshot Snapshot { get; }

    /// <summary>
    /// What the Agent wrote to its standard error, sanitized and bounded. For the technical information dialog
    /// only: it is never part of a sentence the live stage shows.
    /// </summary>
    string DiagnosticText => string.Empty;

    Task<WpdAgentStartResult> EnsureStartedAsync(CancellationToken cancellationToken = default);

    Task<WpdAgentShutdownResult> ShutdownAsync(CancellationToken cancellationToken = default);
}
