using System.IO;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.Hardware;

// The shutdown of the capture route when the Agent says it will send nothing more (#451). The live start may never be offered again (a hold
// the Agent keeps until the app is closed), and the shutdown then used to wait for a process that does not end. Now the Agent's own answer
// to the read `readSendsEnded` lets it end, with a capture that is none or ended and every camera stopped or failed. The Agent is never ended
// by force, a distrusted Agent and an Agent without the part are not asked, and a shutdown that the three conditions of before end stays as it was.
internal static partial class WpdCaptureStageContracts
{
    public static async Task RunCloseWhenSendsEndedAsync()
    {
        await SendsEndedLetsTheShutdownEndAsync();
        await SendsEndedFalseKeepsTheShutdownWaitingAsync();
        await SendsEndedIsNotAskedWhileAnythingIsOpenAsync();
        await AnAgentWithoutTheReadKeepsTheShutdownAsItWasAsync();
        await TheReadIsNotAPressAsync();
        await ShutdownWaitsWhileStartLiveIsRefusedForTheSessionBeforeAsync();
    }

    private sealed class SendsEndedFakeClient : FakeClient, IWpdSendsEndedClient
    {
        // The answer for the read of that number (0 is the first). Nothing set: the Agent refuses the read as unsupported.
        public Func<int, WpdV3Reply<WpdV3SendsEnded>>? Answer { get; set; }
        public int SendsEndedReads { get; private set; }

        public Task<WpdV3Reply<WpdV3SendsEnded>> ReadSendsEndedAsync(CancellationToken cancellationToken = default)
        {
            var number = SendsEndedReads++;
            return Task.FromResult(Answer is { } answer ? answer(number) : UnsupportedSendsEnded());
        }
    }

    private static WpdV3Reply<WpdV3SendsEnded> SendsEndedAnswer(bool ended) =>
        WpdV3Reply<WpdV3SendsEnded>.Accepted(new WpdV3SendsEnded { Ended = ended });

    private static WpdV3Reply<WpdV3SendsEnded> UnsupportedSendsEnded() =>
        WpdV3Reply<WpdV3SendsEnded>.Refused(new WpdV3Refusal
        {
            ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
            Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
        });

    // The state with no press offered, as an Agent that keeps its hold shows it: the live start is not offered and nothing else is either.
    private static WpdV3StateResult WithNothingOffered(WpdV3StateResult state) =>
        state with
        {
            Presses = state.Presses.Select(press => press with { Allowed = false, Reason = "この操作は受け付けられません" }).ToArray(),
        };

    private static WpdV3StateResult WithCamerasFailed(WpdV3StateResult state) =>
        state with
        {
            Cameras = state.Cameras.Select(camera => camera with
                { State = WpdCameraState.Failed, FailureText = "停止を確かめられませんでした" }).ToArray(),
        };

    // The shutdown of the capture route against a fake Agent. One stop is sent (as the shutdown always sends it); each wait reads one state.
    private static async Task<(bool Ended, WpdAgentRun<IWpdCameraAgentClientV3> Run)> ShutDownAgainstAsync(
        FakeClient client, IReadOnlyList<WpdV3StateResult> states, Func<WpdAgentRun<IWpdCameraAgentClientV3>, Task>? beforeShutdown = null)
    {
        client.AcceptHello();
        foreach (var state in states)
            client.States.Enqueue(state);
        var process = new FakeProcess();
        var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
        var options = new WpdAgentLifecycleOptions { StopPollAttempts = states.Count, MaxStopPresses = 1 };
        var talk = new WpdAgentTalkV3(_ => client, options, (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
        run.Attach(talk.CreateClient(run, new UnusedTransport()));
        if (beforeShutdown is not null)
            await beforeShutdown(run);
        return (await talk.StopAndWaitAsync(run, CancellationToken.None), run);
    }

    // The same scene as ShutdownWaitsForCaptureAsync, with the live start never offered: the Agent's answer true lets the shutdown end, with
    // the cameras stopped or failed and the capture none or ended. The only press that reached the Agent is the one stop of the shutdown.
    private static async Task SendsEndedLetsTheShutdownEndAsync()
    {
        foreach (var (name, state) in new (string, WpdV3StateResult)[]
        {
            ("stopped, no capture", WithNothingOffered(State("state-initial"))),
            ("failed cameras, capture ended", WithCamerasFailed(WithNothingOffered(State("state-capture-failed")))),
        })
        {
            var client = new SendsEndedFakeClient { Answer = _ => SendsEndedAnswer(ended: true) };
            var (ended, run) = await ShutDownAgainstAsync(client, [state]);
            Check.True(ended, $"{name}: the Agent says it sends nothing more, so the shutdown ends.");
            Check.Equal(1, client.SendsEndedReads);
            Check.Equal(1, client.Calls.Count);
            Check.Equal((WpdV3Press.StopLive, -1), client.Calls[0]);
            Check.True(run.PressAttempted, $"{name}: the one stop was sent, so the process is not ended by force.");
        }

        // Without the answer the same state keeps the shutdown waiting, as it did before the read existed.
        var waiting = new SendsEndedFakeClient();
        var (stillWaiting, _) = await ShutDownAgainstAsync(waiting, [WithNothingOffered(State("state-initial"))]);
        Check.False(stillWaiting, "An Agent that refuses the read as unsupported keeps the shutdown waiting.");
    }

    // An answer of false is not an end, and it is asked again at the next wait (the Agent may still be working); an answer of true ends it.
    private static async Task SendsEndedFalseKeepsTheShutdownWaitingAsync()
    {
        var quiet = WithNothingOffered(State("state-initial"));

        var running = new SendsEndedFakeClient { Answer = _ => SendsEndedAnswer(ended: false) };
        var (endedWhileRunning, _) = await ShutDownAgainstAsync(running, [quiet, quiet, quiet]);
        Check.False(endedWhileRunning, "An Agent that is still working keeps the shutdown waiting.");
        Check.Equal(3, running.SendsEndedReads);
        Check.Equal(1, running.Calls.Count);

        // The answer that comes at the third wait ends it, and the read is not repeated after it.
        var finishing = new SendsEndedFakeClient { Answer = number => SendsEndedAnswer(ended: number >= 2) };
        var (endedAtLast, _) = await ShutDownAgainstAsync(finishing, [quiet, quiet, quiet, quiet]);
        Check.True(endedAtLast, "The Agent that has finished lets the shutdown end.");
        Check.Equal(3, finishing.SendsEndedReads);
        Check.Equal(1, finishing.Calls.Count);

        // A read that does not answer is not an answer: the shutdown goes on as it did before.
        var failing = new SendsEndedFakeClient { Answer = _ => throw new IOException("The pipe is cut.") };
        var (endedAfterFailure, _) = await ShutDownAgainstAsync(failing, [quiet, quiet]);
        Check.False(endedAfterFailure, "A read that fails does not end the shutdown.");
        Check.Equal(2, failing.SendsEndedReads);

        // A distrusted Agent is not asked, and nothing it says ends the shutdown.
        var distrusted = new SendsEndedFakeClient { Answer = _ => SendsEndedAnswer(ended: true), IsDistrusted = true };
        var (endedByDistrusted, _) = await ShutDownAgainstAsync(distrusted, [quiet]);
        Check.False(endedByDistrusted, "The answer of a distrusted Agent does not end the shutdown.");
        Check.Equal(0, distrusted.SendsEndedReads);
    }

    // The Agent is asked only when no capture is open and every camera is stopped or failed: whatever its answer would be, a capture that is
    // still going on or a camera that is still live keeps the shutdown waiting (and the existing scenes of ShutdownWaitsForCaptureAsync and
    // ShutdownWaitsForRecordingDestinationPreparationAsync are not changed).
    private static async Task SendsEndedIsNotAskedWhileAnythingIsOpenAsync()
    {
        var composing = State("state-capture-composing");
        Check.False(composing.Capture.Status is WpdV3CaptureStatus.None or WpdV3CaptureStatus.Ended, "The sample has a capture that is still open.");
        var live = State("state-live-ready");
        Check.True(live.Cameras.Any(camera => camera.State is WpdCameraState.Live or WpdCameraState.Starting or WpdCameraState.Stopping),
            "The sample has a camera that is not stopped.");

        foreach (var (name, state) in new (string, WpdV3StateResult)[]
        {
            ("a capture that is still open", WithNothingOffered(composing)),
            ("a camera that is still live", WithNothingOffered(live)),
        })
        {
            var client = new SendsEndedFakeClient { Answer = _ => SendsEndedAnswer(ended: true) };
            var (ended, _) = await ShutDownAgainstAsync(client, [state]);
            Check.False(ended, $"{name}: the shutdown does not end, whatever the Agent would answer.");
            Check.Equal(0, client.SendsEndedReads);
        }
    }

    // An Agent that has no such part, and an Agent that refused the read while it was connected, are not asked in the shutdown: their wire
    // stays as it was before the read existed. The shutdown asks an Agent that refuses the read at most once.
    private static async Task AnAgentWithoutTheReadKeepsTheShutdownAsItWasAsync()
    {
        var quiet = WithNothingOffered(State("state-initial"));

        // The fake has no such part at all, as an older build of the app's tests or an Agent of an earlier build.
        var plain = new FakeClient();
        var (plainEnded, plainRun) = await ShutDownAgainstAsync(plain, [quiet, quiet, quiet]);
        Check.False(plainEnded, "An Agent without the read keeps the shutdown waiting.");
        Check.Equal(1, plain.Calls.Count);
        Check.True(plainRun.PressAttempted, "The one stop of the shutdown was sent.");

        // The Agent refuses the read as unsupported: it is asked once in a shutdown that waits three times, and not again.
        var refusing = new SendsEndedFakeClient();
        var (refusingEnded, _) = await ShutDownAgainstAsync(refusing, [quiet, quiet, quiet]);
        Check.False(refusingEnded, "An Agent that refuses the read keeps the shutdown waiting.");
        Check.Equal(1, refusing.SendsEndedReads);

        // One that refused the read while it was connected is not asked at all in the shutdown.
        var askedBefore = new SendsEndedFakeClient();
        var (askedBeforeEnded, _) = await ShutDownAgainstAsync(askedBefore, [quiet, quiet, quiet], async run =>
        {
            var first = await ((IWpdSendsEndedClient)run.Client!).ReadSendsEndedAsync();
            Check.True(first.Refusal?.ResultCode == WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
                "The Agent refuses the read as unsupported while connected.");
        });
        Check.False(askedBeforeEnded, "An Agent that refused the read while connected keeps the shutdown waiting.");
        Check.Equal(1, askedBefore.SendsEndedReads);
    }

    // #457: while the Agent still ends the hand check or the lanes of the session before, it refuses StartLive although every camera is stopped (the
    // pipe is unchanged and says it in the row of StartLive only). The shutdown keeps waiting on that row: it sends no second stop, ends at the read
    // that offers StartLive, and does not end when the reads run out before. This pins the behaviour as it is; the shutdown is not changed.
    private static async Task ShutdownWaitsWhileStartLiveIsRefusedForTheSessionBeforeAsync()
    {
        var offered = State("state-initial");
        var refused = WithNothingOffered(offered);
        Check.True(offered.Cameras.All(camera => camera.State == WpdCameraState.Stopped) &&
            offered.Presses.Any(press => press.Press == WpdV3Press.StartLive && press.Allowed),
            "The sample has every camera stopped and StartLive offered.");

        var client = new FakeClient();
        var (ended, run) = await ShutDownAgainstAsync(client, [refused, refused, refused, offered]);
        Check.True(ended, "The shutdown ends at the read that offers StartLive again.");
        Check.Equal(1, client.Calls.Count);
        Check.Equal((WpdV3Press.StopLive, -1), client.Calls[0]);
        Check.True(run.PressAttempted, "The one stop of the shutdown was sent.");

        var short_ = new FakeClient();
        var (endedShort, _) = await ShutDownAgainstAsync(short_, [refused, refused, refused]);
        Check.False(endedShort, "A refusal that lasts longer than the reads keeps the shutdown from ending.");
        Check.Equal(1, short_.Calls.Count);
    }

    // The read is passed through the counting client as a read: it is not a press, so it neither marks that a press may have reached the
    // Agent nor reaches the fake's press list.
    private static async Task TheReadIsNotAPressAsync()
    {
        var client = new SendsEndedFakeClient { Answer = _ => SendsEndedAnswer(ended: true) };
        client.AcceptHello();
        using var process = new FakeProcess();
        var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
        var talk = new WpdAgentTalkV3(_ => client, new WpdAgentLifecycleOptions(), (_, _) => Task.CompletedTask, new WpdAgentAnswerTimes());
        run.Attach(talk.CreateClient(run, new UnusedTransport()));

        var reply = await ((IWpdSendsEndedClient)run.Client!).ReadSendsEndedAsync();
        Check.True(reply.Succeeded && reply.Value!.Ended, "The answer is passed through as it came.");
        Check.False(run.PressAttempted, "A read is not a press.");
        Check.Equal(0, client.Calls.Count);
        Check.Equal(1, client.SendsEndedReads);
    }
}
