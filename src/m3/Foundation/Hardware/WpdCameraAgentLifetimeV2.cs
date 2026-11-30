namespace A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>How the first <c>hello</c> of a stage 2 Agent ended.</summary>
public enum WpdAgentHandshakeResultV2
{
    /// <summary>The Agent answered a stage 2 hello and the client accepted it.</summary>
    Ready,

    /// <summary>The Agent process ended before it answered.</summary>
    ExitedDuringStart,

    /// <summary>No answer came in all the tries.</summary>
    NoAnswer,

    /// <summary>The pipe's server is not the process that was started.</summary>
    PeerNotVerified,

    /// <summary>The Agent answered the hello with a refusal.</summary>
    HelloRefused,

    /// <summary>
    /// The Agent does not speak the stage 2 agreement (a stage 1 Agent, or another stage). Nothing more was sent
    /// to it and the stage 1 agreement is not used.
    /// </summary>
    VersionMismatch,

    /// <summary>The Agent's answer broke the agreement in some other way.</summary>
    AgreementBroken,
}

/// <summary>
/// The parts of the Agent's life that talk to it, for stage 2: the first hello and the stop. They are the same
/// shape as the ones the stage 1 lifecycle has, with the stage 2 client, and with a mismatch of versions told
/// apart from other broken agreements. Starting and ending the process belong to the lifecycle that owns the
/// process and are not here.
/// </summary>
public static class WpdCameraAgentLifetimeV2
{
    /// <summary>
    /// The most stops one closing sends. The press IDs of these stops are the only ones this class makes: they are
    /// not a person's presses, so their number is held here and not left to the caller.
    /// </summary>
    public const int MaximumStopPressesPerShutdown = 3;

    /// <summary>
    /// The first <c>hello</c>. It is a read that opens nothing, so it is tried again while the Agent is still
    /// building its pipe. A wrong server, an answer that breaks the agreement, a version that does not match and a
    /// refusal end it at once. Nothing is sent to an Agent whose version does not match, except that one hello.
    /// </summary>
    public static async Task<WpdAgentHandshakeResultV2> HandshakeAsync(
        IWpdCameraAgentClientV2 client,
        Func<bool> processHasExited,
        int attempts,
        TimeSpan retryDelay,
        Func<TimeSpan, CancellationToken, Task> delay,
        CancellationToken cancellationToken = default)
    {
        ArgumentNullException.ThrowIfNull(client);
        ArgumentNullException.ThrowIfNull(processHasExited);
        ArgumentNullException.ThrowIfNull(delay);
        ArgumentOutOfRangeException.ThrowIfLessThan(attempts, 1);

        for (var attempt = 1; attempt <= attempts; attempt++)
        {
            if (processHasExited())
            {
                return WpdAgentHandshakeResultV2.ExitedDuringStart;
            }

            try
            {
                var reply = await client.HelloAsync(cancellationToken).ConfigureAwait(false);
                return reply.Succeeded ? WpdAgentHandshakeResultV2.Ready : WpdAgentHandshakeResultV2.HelloRefused;
            }
            catch (HardwareCameraAgentServerIdentityException)
            {
                return WpdAgentHandshakeResultV2.PeerNotVerified;
            }
            catch (HardwareProtocolViolationException)
            {
                return client.IsVersionMismatch
                    ? WpdAgentHandshakeResultV2.VersionMismatch
                    : WpdAgentHandshakeResultV2.AgreementBroken;
            }
            catch (Exception exception) when (
                exception is HardwareCameraAgentConnectException or TimeoutException or IOException)
            {
                // The pipe is not there yet, or the answer did not come. Wait and ask again.
            }

            if (attempt < attempts)
            {
                await delay(retryDelay, cancellationToken).ConfigureAwait(false);
            }
        }

        return processHasExited() ? WpdAgentHandshakeResultV2.ExitedDuringStart : WpdAgentHandshakeResultV2.NoAnswer;
    }

    /// <summary>
    /// Asks for a stop and reads <c>state</c> until the live view is over. A stop that the Agent accepted may be
    /// sent again (new press ID, at most <paramref name="maxStopPresses"/> in all, never more than
    /// <see cref="MaximumStopPressesPerShutdown"/>) if the next <c>state</c> still shows a camera starting, live or
    /// stopping and says a stop is allowed. A stop that was refused or got no answer is never sent again: the
    /// <c>state</c> is read and waited on. Returns true when no camera is starting, live or stopping, or the Agent
    /// process has ended.
    /// </summary>
    /// <remarks>
    /// A client that has no accepted hello, or that met an Agent of another version, has sent no press, so no
    /// session is open through it; nothing is sent and the answer is only whether the process has ended.
    /// </remarks>
    public static async Task<bool> StopAndWaitAsync(
        IWpdCameraAgentClientV2 client,
        Func<bool> processHasExited,
        int pollAttempts,
        TimeSpan pollDelay,
        int maxStopPresses,
        Func<TimeSpan, CancellationToken, Task> delay,
        CancellationToken cancellationToken = default)
    {
        ArgumentNullException.ThrowIfNull(client);
        ArgumentNullException.ThrowIfNull(processHasExited);
        ArgumentNullException.ThrowIfNull(delay);
        ArgumentOutOfRangeException.ThrowIfLessThan(pollAttempts, 1);
        ArgumentOutOfRangeException.ThrowIfLessThan(maxStopPresses, 1);
        ArgumentOutOfRangeException.ThrowIfGreaterThan(maxStopPresses, MaximumStopPressesPerShutdown);

        if (client.IsVersionMismatch || client.AcceptedHello is null)
        {
            return processHasExited();
        }

        var stopsSent = 0;
        var lastStopAccepted = true;
        for (var attempt = 0; attempt < pollAttempts; attempt++)
        {
            if (processHasExited())
            {
                return true;
            }

            var stopAllowed = stopsSent == 0;
            if (stopsSent > 0)
            {
                try
                {
                    var state = await client.GetStateAsync(cancellationToken).ConfigureAwait(false);
                    if (state.Value is { } snapshot)
                    {
                        if (!snapshot.Cameras.Any(IsRunning))
                        {
                            return true;
                        }

                        stopAllowed = lastStopAccepted && snapshot.Presses.Any(
                            press => press.Press == WpdV2Press.StopLive && press.Allowed);
                    }
                }
                catch (Exception exception) when (IsTransportOrAgreementFailure(exception))
                {
                    // The Agent may have ended; the next turn checks. The answer is not trusted, so nothing is sent.
                }
            }

            if (stopAllowed && stopsSent < maxStopPresses)
            {
                stopsSent++;
                lastStopAccepted = await SendStopAsync(client, cancellationToken).ConfigureAwait(false);
            }

            await delay(pollDelay, cancellationToken).ConfigureAwait(false);
        }

        return processHasExited();
    }

    private static async Task<bool> SendStopAsync(IWpdCameraAgentClientV2 client, CancellationToken cancellationToken)
    {
        try
        {
            // Only an accepted stop counts. A refusal ("not allowed", because it is already stopped) is the Agent's
            // answer: the same request would get the same answer, so it is not sent again.
            var reply = await client.PressAsync(WpdV2Press.StopLive, cancellationToken).ConfigureAwait(false);
            return reply.Succeeded;
        }
        catch (Exception exception) when (IsTransportOrAgreementFailure(exception))
        {
            return false;
        }
    }

    private static bool IsRunning(WpdCameraStatus camera) =>
        camera.State is WpdCameraState.Starting or WpdCameraState.Live or WpdCameraState.Stopping;

    private static bool IsTransportOrAgreementFailure(Exception exception) =>
        exception is HardwareCameraAgentConnectException or TimeoutException or IOException
            or HardwareProtocolViolationException or InvalidOperationException;
}
