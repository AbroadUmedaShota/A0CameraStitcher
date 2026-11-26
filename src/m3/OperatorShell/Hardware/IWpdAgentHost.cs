namespace A0CameraStitcher.M3.OperatorShell.Hardware;

/// <summary>
/// What the WPD live stage needs from the Agent's life: the current state, a start that returns the client,
/// and the end. <see cref="WpdCameraAgentLifecycle"/> is the real one; the stage's tests give a fake.
/// </summary>
public interface IWpdAgentHost
{
    WpdAgentLifecycleSnapshot Snapshot { get; }

    Task<WpdAgentStartResult> EnsureStartedAsync(CancellationToken cancellationToken = default);

    Task<WpdAgentShutdownResult> ShutdownAsync(CancellationToken cancellationToken = default);
}
