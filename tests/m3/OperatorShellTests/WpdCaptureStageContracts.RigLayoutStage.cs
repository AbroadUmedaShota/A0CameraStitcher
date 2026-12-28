using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The screen on the connection that the product makes (#465). The tests of the placement hand the screen a fake client directly, and the tests
// of the lifecycle's wrapper do not reach the screen, so nothing showed that the real client, the wrapper that counts the presses and the screen
// work together. Here the connection is made the way the product makes it: WpdAgentTalkV3.CreateClient over WpdCameraAgentClientV3, and the only
// thing that is scripted is the transport, which answers each request with the sample of the agreement.
internal static partial class WpdCaptureStageContracts
{
    // Run alone (--wpd-rig-layout-stage); no window is opened.
    public static async Task RunRigLayoutStageAsync()
    {
        await RigStageReadsTheLayoutAndSendsOneSwapAsync();
        await RigStageSendsOneTurnPressAsync();
        await RigStageSetsAsideABrokenReadAndGoesOnAsync();
        await RigStageStillDistrustsABrokenEnvelopeAsync();
        await RigStageHoldsTheSideAfUntilTheLayoutIsReadAsync();
        await RigStageKeepsTheSideAfHeldWhenTheReadAfterAPressThrowsAsync();
        RigStagePressFlagsAreKeptPerCall();
    }

    // The transport of an Agent that has the placement: it answers the requests the screen sends with the samples of the agreement, rewritten
    // for the request ID that was sent. It holds which camera is at the left; a SwapSides press changes it, as the Agent changes its own.
    private sealed class RigStageAgent : IHardwareCameraAgentTransport
    {
        private readonly List<(string Operation, JsonObject Payload)> _requests = [];
        private readonly object _sync = new();

        public string LeftAlias { get; set; } = "CAM-B";
        public int Serial { get; set; } = 3;

        // Edits the payload of the next answers to rigLayout before they are sent: an answer that breaks one rule of the agreement.
        public Action<JsonObject>? Breakage { get; set; }

        // The id that the answers to rigLayout carry instead of the request's own: an answer that is not for the request.
        public string? RigLayoutRequestIdOverride { get; set; }

        // True: the state is the agreement's own state of two cameras running live, in which the AF of each camera may be pressed. (The
        // agreement refuses a state that allows AF while a camera is not live, so the stopped state cannot be rewritten to allow it.)
        public bool FocusAllowed { get; set; }

        // True: the read of the layout does not get its answer (the transport fails), as a pipe that breaks in the middle of a pass does.
        public bool ThrowOnRigLayout { get; set; }

        // True: the Agent offers the turn (the layout of the agreement's turned sample, with the turn allowed) and holds the quarter turns of
        // each camera; a TurnCamera or TurnBoth press changes them, as the Agent changes its own.
        public bool OffersTurns { get; set; }
        public Dictionary<string, int> Turns { get; } = new() { ["CAM-A"] = 0, ["CAM-B"] = 0 };

        public IReadOnlyList<(string Operation, JsonObject Payload)> Requests
        {
            get
            {
                lock (_sync)
                {
                    return [.. _requests];
                }
            }
        }

        public int CountOf(string operation) => Requests.Count(request => request.Operation == operation);

        public Task<string> SendAsync(string requestJson, CancellationToken cancellationToken = default)
        {
            var request = JsonNode.Parse(requestJson)!.AsObject();
            var requestId = request["requestId"]!.GetValue<string>();
            var operation = request["operation"]!.GetValue<string>();
            var payload = request["payload"]!.AsObject();
            lock (_sync)
            {
                _requests.Add((operation, (JsonObject)payload.DeepClone()));
            }

            if (ThrowOnRigLayout && operation == "rigLayout")
                return Task.FromException<string>(new IOException("The answer to the read of the layout did not come."));
            return Task.FromResult(Answer(operation, requestId, payload));
        }

        private string Answer(string operation, string requestId, JsonObject payload)
        {
            switch (operation)
            {
                case "hello":
                    return Rewritten("hello", requestId, _ => { });
                case "state":
                    return Rewritten(FocusAllowed ? "state-live-ready" : "state-initial", requestId, _ => { });
                case "frame":
                    // The frame of the agreement, for the camera that was asked for.
                    return Rewritten("frame", requestId, root => root["payload"]!["cameraAlias"] = payload["cameraAlias"]!.GetValue<string>());
                case "rigLayout":
                    return Rewritten(OffersTurns ? "rig-layout-turned" : "rig-layout", RigLayoutRequestIdOverride ?? requestId, root =>
                    {
                        var layout = root["payload"]!.AsObject();
                        var rightAlias = LeftAlias == "CAM-B" ? "CAM-A" : "CAM-B";
                        layout["rigLayoutSerial"] = Serial;
                        layout["left"] = new JsonObject { ["camera"] = LeftAlias, ["quarterTurns"] = Turns[LeftAlias], ["heading"] = $"左: {LeftAlias}" };
                        layout["right"] = new JsonObject { ["camera"] = rightAlias, ["quarterTurns"] = Turns[rightAlias], ["heading"] = $"右: {rightAlias}" };
                        Breakage?.Invoke(layout);
                    });
                case "press":
                    if (payload["press"]!.GetValue<string>() == "SwapSides")
                    {
                        LeftAlias = LeftAlias == "CAM-B" ? "CAM-A" : "CAM-B";
                        Serial++;
                    }
                    else if (payload["press"]!.GetValue<string>() is "TurnCamera" or "TurnBoth")
                    {
                        var step = payload["direction"]!.GetValue<string>() == "clockwise" ? 1 : 3;
                        foreach (var alias in Turns.Keys.ToArray())
                        {
                            if (payload["press"]!.GetValue<string>() == "TurnBoth" || payload["cameraAlias"]!.GetValue<string>() == alias)
                                Turns[alias] = (Turns[alias] + step) % 4;
                        }

                        Serial++;
                    }

                    // The acceptance of a press repeats the request's fields.
                    return Rewritten("press-start", requestId, root => root["payload"] = payload.DeepClone());
                default:
                    // Every other read is one that this Agent does not have.
                    return Rewritten("rig-layout-unsupported", requestId, _ => { });
            }
        }

        private static string Rewritten(string fixture, string requestId, Action<JsonObject> edit)
        {
            var root = JsonNode.Parse(Fixture(fixture))!.AsObject();
            root["requestId"] = requestId;
            edit(root);
            return root.ToJsonString();
        }
    }

    private sealed class RigStage : IDisposable
    {
        public required RigStageAgent Agent { get; init; }
        public required IWpdCameraAgentClientV3 Client { get; init; }
        public required WpdAgentRun<IWpdCameraAgentClientV3> Run { get; init; }
        public required FakeProcess Process { get; init; }
        public required WpdCaptureStageViewModel Stage { get; init; }
        public required DirectoryInfo Root { get; init; }

        public void Dispose()
        {
            Stage.Close();
            Process.Dispose();
            Root.Delete(recursive: true);
        }
    }

    // The screen on the client the lifecycle makes, with the hello accepted, showing the per-camera view.
    private static async Task<RigStage> RigStageAsync(RigStageAgent agent)
    {
        var process = new FakeProcess();
        var run = new WpdAgentRun<IWpdCameraAgentClientV3>(process);
        var talk = new WpdAgentTalkV3(
            static transport => new WpdCameraAgentClientV3(transport), new WpdAgentLifecycleOptions(), (_, _) => Task.CompletedTask,
            new WpdAgentAnswerTimes());
        var client = talk.CreateClient(run, agent);
        run.Attach(client);
        Check.True((await client.HelloAsync()).Succeeded, "The hello of the test Agent is accepted by the client of the product.");
        var root = Directory.CreateTempSubdirectory("a0-wpd-rig-stage-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        stage.SetScreenAllowsActions(true);
        stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
        return new RigStage { Agent = agent, Client = client, Run = run, Process = process, Stage = stage, Root = root };
    }

    private static async Task RigStagePollAsync(RigStage rig)
    {
        await rig.Stage.PollOnceAsync();
        await System.Windows.Threading.Dispatcher.Yield();
    }

    // The line of the diagnostic text that tells the last communication issue; empty when there is none.
    private static string RigStageIssueLine(WpdCaptureStageViewModel stage) =>
        stage.DiagnosticText.Split('\n').FirstOrDefault(line => line.Contains("State last communication issue=", StringComparison.Ordinal))
            ?.TrimEnd('\r') ?? string.Empty;

    // The layout is read through the client of the product and its wrapper, the headings and the buttons are shown from it, and one press of
    // the swap button reaches the Agent exactly once, with the serial that was on the screen, and counts as a press.
    private static async Task RigStageReadsTheLayoutAndSendsOneSwapAsync()
    {
        var agent = new RigStageAgent();
        using var rig = await RigStageAsync(agent);
        var stage = rig.Stage;

        Check.True(rig.Client is IWpdRigLayoutClient, "The client that the lifecycle makes carries the placement part.");
        await RigStagePollAsync(rig);
        Check.Equal(1, agent.CountOf("rigLayout"));
        Check.True(stage.IsRigLayoutAvailable, "The layout the Agent answered is shown.");
        Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(stage)));
        Check.Equal("左: CAM-B", AfPane(stage, "CAM-B").HeadingText);
        Check.Equal("右: CAM-A", AfPane(stage, "CAM-A").HeadingText);
        Check.True(stage.RigLayoutLine.Length > 0, "The sentence of the Agent about the layout is shown.");
        Check.True(stage.SwapSidesCommand.CanExecute(null), "The swap button can be pressed while the Agent allows the swap.");
        Check.False(rig.Run.PressAttempted, "Reading the layout is not a press.");
        Check.Equal(0, agent.CountOf("press"));

        stage.SwapSidesCommand.Execute(null);
        await OneSettleAsync();
        var presses = agent.Requests.Where(request => request.Operation == "press").ToList();
        Check.Equal(1, presses.Count);
        Check.Equal("SwapSides", presses[0].Payload["press"]!.GetValue<string>());
        Check.Equal(3, presses[0].Payload["rigLayoutSerial"]!.GetValue<int>());
        Check.True(rig.Run.PressAttempted && !rig.Run.TryBeginEnding(),
            "The swap is a press: an Agent that may have taken it is not ended by force.");
        Check.Equal(2, agent.CountOf("rigLayout"));
        Check.Equal("CAM-A,CAM-B", string.Join(",", RigPaneAliases(stage)));
        Check.Equal("左: CAM-A", AfPane(stage, "CAM-A").HeadingText);
        Check.False(rig.Client.IsDistrusted, "A swap that was accepted does not distrust the Agent.");

        // Nothing is sent again by itself.
        await RigStagePollAsync(rig);
        Check.Equal(1, agent.CountOf("press"));

        Console.WriteLine("  wpd-rig-layout-stage the layout is read through the client of the product and one swap press reaches the Agent once");
    }

    // #304: the two turn presses made through the same product client and wrapper as the swap above (screen -> WpdAgentTalkV3.CreateClient ->
    // WpdCameraAgentClientV3 over the transport). One press of a pane's button reaches the Agent once with the camera and the direction of that
    // button and the serial that was on the screen; one press of the button for both cameras reaches it once with no camera; each counts as a
    // press for the lifecycle, the layout is read again in the same hold, and the picture is drawn at the angle the Agent holds now.
    private static async Task RigStageSendsOneTurnPressAsync()
    {
        var agent = new RigStageAgent { OffersTurns = true };
        using var rig = await RigStageAsync(agent);
        var stage = rig.Stage;

        await RigStagePollAsync(rig);
        Check.True(stage.IsRigLayoutTurnOffered, "The turn that the Agent offers is shown.");
        Check.Equal(0.0, AfPane(stage, "CAM-B").PictureAngle);
        Check.Equal(0.0, AfPane(stage, "CAM-A").PictureAngle);
        Check.True(stage.TurnCameraClockwiseCommand.CanExecute("CAM-B") && stage.TurnBothCounterclockwiseCommand.CanExecute(null),
            "The turn buttons can be pressed while the Agent allows the turn.");
        Check.False(rig.Run.PressAttempted, "Reading the layout is not a press.");
        Check.Equal(0, agent.CountOf("press"));

        stage.TurnCameraClockwiseCommand.Execute("CAM-B");
        await OneSettleAsync();
        var presses = agent.Requests.Where(request => request.Operation == "press").ToList();
        Check.Equal(1, presses.Count);
        Check.Equal("TurnCamera", presses[0].Payload["press"]!.GetValue<string>());
        Check.Equal("CAM-B", presses[0].Payload["cameraAlias"]!.GetValue<string>());
        Check.Equal("clockwise", presses[0].Payload["direction"]!.GetValue<string>());
        Check.Equal(3, presses[0].Payload["rigLayoutSerial"]!.GetValue<int>());
        Check.True(rig.Run.PressAttempted && !rig.Run.TryBeginEnding(),
            "The turn is a press: an Agent that may have taken it is not ended by force.");
        Check.Equal(2, agent.CountOf("rigLayout"));
        Check.Equal(90.0, AfPane(stage, "CAM-B").PictureAngle);
        Check.Equal(0.0, AfPane(stage, "CAM-A").PictureAngle);
        Check.False(rig.Client.IsDistrusted, "A turn that was accepted does not distrust the Agent.");
        Check.Equal(string.Empty, stage.Notice);

        // Both cameras together: one press, no camera named, against the serial the turn above left.
        stage.TurnBothCounterclockwiseCommand.Execute(null);
        await OneSettleAsync();
        presses = agent.Requests.Where(request => request.Operation == "press").ToList();
        Check.Equal(2, presses.Count);
        Check.Equal("TurnBoth", presses[1].Payload["press"]!.GetValue<string>());
        Check.Equal("counterclockwise", presses[1].Payload["direction"]!.GetValue<string>());
        Check.Equal(4, presses[1].Payload["rigLayoutSerial"]!.GetValue<int>());
        Check.False(presses[1].Payload.ContainsKey("cameraAlias"), "The press of both cameras names no camera.");
        Check.Equal(3, agent.CountOf("rigLayout"));
        Check.Equal(0.0, AfPane(stage, "CAM-B").PictureAngle);
        Check.Equal(270.0, AfPane(stage, "CAM-A").PictureAngle);
        Check.False(rig.Client.IsDistrusted, "A turn of both cameras that was accepted does not distrust the Agent.");
        Check.Equal(string.Empty, stage.Notice);

        // Nothing is sent again by itself.
        await RigStagePollAsync(rig);
        Check.Equal(2, agent.CountOf("press"));

        Console.WriteLine("  wpd-rig-layout-stage one turn press of a camera and one of both cameras each reach the Agent once through the client of the product");
    }

    // An answer of rigLayout whose content breaks one rule of the agreement is a read that is dropped: the layout that was shown stays, the Agent
    // is still trusted, the poll goes on to the state and the screen keeps its buttons. The line that is kept names the rule and no value.
    private static async Task RigStageSetsAsideABrokenReadAndGoesOnAsync()
    {
        var agent = new RigStageAgent();
        using var rig = await RigStageAsync(agent);
        var stage = rig.Stage;

        await RigStagePollAsync(rig);
        Check.True(stage.IsRigLayoutAvailable, "The first answer is taken.");
        Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(stage)));

        // The same camera on both sides, as the answer of an Agent that is wrong about its own placement.
        agent.Breakage = layout => layout["right"] = new JsonObject { ["camera"] = "CAM-B", ["quarterTurns"] = 0, ["heading"] = "右: CAM-B" };
        var statesBefore = agent.CountOf("state");
        var readsBefore = agent.CountOf("rigLayout");
        await RigStagePollAsync(rig);
        Check.Equal(readsBefore + 1, agent.CountOf("rigLayout"));
        Check.Equal(statesBefore + 1, agent.CountOf("state"));
        Check.False(rig.Client.IsDistrusted, "An answer whose content is broken does not distrust the Agent.");
        Check.True(stage.Notice != WpdLiveStageText.AlertDistrustedAgreement, "The screen does not say that the agreement is broken.");
        Check.True(stage.IsRigLayoutAvailable, "The layout that was shown is kept.");
        Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(stage)));
        Check.Equal("左: CAM-B", AfPane(stage, "CAM-B").HeadingText);
        Check.True(stage.SwapSidesCommand.CanExecute(null), "The screen is still trusted and offers the swap.");
        var line = RigStageIssueLine(stage);
        Check.True(line.Contains("read rig layout answer not used", StringComparison.Ordinal), "The dropped read is told in one line.");
        Check.False(line.Contains("CAM-", StringComparison.Ordinal), "The line holds no value of the answer.");

        // Reads go on at every pass and a good answer is taken again.
        await RigStagePollAsync(rig);
        Check.Equal(readsBefore + 2, agent.CountOf("rigLayout"));
        agent.Breakage = null;
        agent.Serial = 4;
        await RigStagePollAsync(rig);
        Check.True(stage.IsRigLayoutAvailable && !rig.Client.IsDistrusted, "A good answer after the broken ones is taken.");

        // A first answer that is broken leaves no layout, and the screen is the one of an Agent without it; the next good answer shows it.
        var firstAgent = new RigStageAgent
        {
            Breakage = layout => layout["left"] = new JsonObject { ["camera"] = "CAM-C", ["quarterTurns"] = 0, ["heading"] = "左: CAM-C" },
        };
        using var first = await RigStageAsync(firstAgent);
        await RigStagePollAsync(first);
        Check.False(first.Client.IsDistrusted, "A broken first answer does not distrust the Agent.");
        Check.False(first.Stage.IsRigLayoutAvailable, "No layout is shown from an answer that was not used.");
        Check.Equal("CAM-A,CAM-B", string.Join(",", RigPaneAliases(first.Stage)));
        Check.False(first.Stage.SwapSidesCommand.CanExecute(null), "No swap is offered without a layout.");
        Check.True(firstAgent.CountOf("state") >= 1 && first.Stage.Notice.Length == 0, "The poll went on and says nothing is wrong.");
        firstAgent.Breakage = null;
        await RigStagePollAsync(first);
        Check.True(first.Stage.IsRigLayoutAvailable, "The next good answer shows the layout.");
        Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(first.Stage)));

        Console.WriteLine("  wpd-rig-layout-stage a read whose content is broken is dropped and the Agent stays trusted");
    }

    // Only the content of the answer is set aside. An answer that is not for the request that was sent means that the pipe is out of step, and
    // it distrusts the Agent as before.
    private static async Task RigStageStillDistrustsABrokenEnvelopeAsync()
    {
        var agent = new RigStageAgent();
        using var rig = await RigStageAsync(agent);
        await RigStagePollAsync(rig);
        Check.True(rig.Stage.IsRigLayoutAvailable && !rig.Client.IsDistrusted, "The Agent is trusted before the faulty answer.");

        agent.RigLayoutRequestIdOverride = "wd-9999";
        await RigStagePollAsync(rig);
        Check.True(rig.Client.IsDistrusted, "An answer for another request distrusts the Agent.");
        Check.Equal(WpdLiveStageText.AlertDistrustedAgreement, rig.Stage.Notice);
        Check.False(rig.Stage.SwapSidesCommand.CanExecute(null), "A distrusted Agent is not offered the swap.");

        Console.WriteLine("  wpd-rig-layout-stage an answer that is not for the request still distrusts the Agent");
    }

    // #464 U1: the answer to a swap only repeats the press and carries no layout. When the read after a swap that was taken is set aside, the
    // screen still shows the order from before the press, so the AF button of one camera would go to the body of the old order. Those two
    // buttons are held until a read gives the layout, and then find the camera of the new order; the AF of both cameras is not held. Made on
    // the client of the product, with the answers of the agreement.
    private static async Task RigStageHoldsTheSideAfUntilTheLayoutIsReadAsync()
    {
        var agent = new RigStageAgent { FocusAllowed = true };
        using var rig = await RigStageAsync(agent);
        var stage = rig.Stage;

        await RigStagePollAsync(rig);
        Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(stage)));
        Check.True(stage.AfOneCommand.CanExecute(WpdCaptureStageViewModel.AfSideLeft) &&
                stage.AfOneCommand.CanExecute(WpdCaptureStageViewModel.AfSideRight),
            "Both AF buttons of one camera can be pressed before the swap.");
        Check.True(stage.AfLeftName.Contains("CAM-B", StringComparison.Ordinal), "The left button names the camera at the left.");

        // The swap is taken; every read after it breaks one rule, so the order from before the press stays on the screen.
        // (A camera that hello does not name: the same broken content as the scene of the dropped read above.)
        agent.Breakage = layout => layout["left"] = new JsonObject { ["camera"] = "CAM-C", ["quarterTurns"] = 0, ["heading"] = "左: CAM-C" };
        stage.SwapSidesCommand.Execute(null);
        await OneSettleAsync();
        Check.Equal(1, agent.CountOf("press"));
        Check.Equal("CAM-A", agent.LeftAlias);
        Check.False(rig.Client.IsDistrusted, "The Agent stays trusted.");
        Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(stage)));
        Check.False(stage.AfOneCommand.CanExecute(WpdCaptureStageViewModel.AfSideLeft) ||
                stage.AfOneCommand.CanExecute(WpdCaptureStageViewModel.AfSideRight),
            "The AF buttons of one camera are held while the layout after the swap is not read.");
        Check.Equal(WpdCaptureStageViewModel.AfWaitForPreviousText, stage.AfLeftHelp);
        Check.Equal(WpdCaptureStageViewModel.AfWaitForPreviousText, stage.AfRightHelp);
        Check.True(stage.AfBothCommand.CanExecute(null), "The AF of both cameras is not held.");
        stage.AfOneCommand.Execute(WpdCaptureStageViewModel.AfSideLeft);
        await OneSettleAsync();
        Check.Equal(1, agent.CountOf("press"));

        // A pass whose read is set aside again keeps them held.
        await RigStagePollAsync(rig);
        Check.False(stage.AfOneCommand.CanExecute(WpdCaptureStageViewModel.AfSideLeft), "A read set aside again keeps the button held.");

        // The next read that gives the layout lets them go, and the left button goes to the camera now at the left.
        agent.Breakage = null;
        await RigStagePollAsync(rig);
        Check.Equal("CAM-A,CAM-B", string.Join(",", RigPaneAliases(stage)));
        Check.True(stage.AfOneCommand.CanExecute(WpdCaptureStageViewModel.AfSideLeft) &&
                stage.AfOneCommand.CanExecute(WpdCaptureStageViewModel.AfSideRight),
            "The AF buttons of one camera can be pressed once the layout is read.");
        Check.Equal(string.Empty, stage.AfLeftHelp);
        Check.True(stage.AfLeftName.Contains("CAM-A", StringComparison.Ordinal), "The left button names the camera now at the left.");
        stage.AfOneCommand.Execute(WpdCaptureStageViewModel.AfSideLeft);
        await OneSettleAsync();
        var presses = agent.Requests.Where(request => request.Operation == "press").ToList();
        Check.Equal(2, presses.Count);
        Check.Equal("AutoFocus", presses[1].Payload["press"]!.GetValue<string>());
        Check.Equal("CAM-A", presses[1].Payload["cameraAlias"]!.GetValue<string>());

        Console.WriteLine("  wpd-rig-layout-stage the AF buttons of one camera wait for the layout after a swap that was taken");
    }

    // #464 S5: a press of the placement whose read of the layout leaves by an exception (the pipe broke after the Agent took the press) does not
    // let the AF buttons of one camera go on the exception: they are held until a read gives the layout, which is made at every pass, so the
    // hold ends at the next read that is answered and not before (letting them go on the exception would send an AF to the camera of the
    // order from before the press). While the reads fail the screen has no state either, so nothing can be sent in any case; what is pinned
    // here is the way out: the first read that is answered lets the buttons go, and the left button then goes to the camera that the Agent
    // now has at the left, not to the one from before the press.
    private static async Task RigStageKeepsTheSideAfHeldWhenTheReadAfterAPressThrowsAsync()
    {
        var agent = new RigStageAgent { FocusAllowed = true };
        using var rig = await RigStageAsync(agent);
        var stage = rig.Stage;

        await RigStagePollAsync(rig);
        Check.Equal("CAM-B,CAM-A", string.Join(",", RigPaneAliases(stage)));
        Check.True(stage.AfOneCommand.CanExecute(WpdCaptureStageViewModel.AfSideLeft), "The AF button of one camera can be pressed before the swap.");

        // The swap reaches the Agent and is taken; the read of the layout in the same hold does not get its answer.
        agent.ThrowOnRigLayout = true;
        stage.SwapSidesCommand.Execute(null);
        await OneSettleAsync();
        Check.Equal(1, agent.CountOf("press"));
        Check.Equal("CAM-A", agent.LeftAlias);
        Check.False(rig.Client.IsDistrusted, "A read that does not get its answer does not distrust the Agent.");
        Check.Equal(WpdCaptureStageViewModel.UnconfirmedOperation, stage.Notice);

        // While the reads still fail, the AF buttons of one camera send nothing to a camera.
        await RigStagePollAsync(rig);
        stage.AfOneCommand.Execute(WpdCaptureStageViewModel.AfSideLeft);
        stage.AfOneCommand.Execute(WpdCaptureStageViewModel.AfSideRight);
        await OneSettleAsync();
        Check.Equal(0, agent.Requests.Count(request => request.Operation == "press" && request.Payload["press"]!.GetValue<string>() == "AutoFocus"));

        // The next pass that is answered gives the layout: the buttons go to the order the Agent has now.
        agent.ThrowOnRigLayout = false;
        await RigStagePollAsync(rig);
        Check.Equal("CAM-A,CAM-B", string.Join(",", RigPaneAliases(stage)));
        Check.True(stage.AfOneCommand.CanExecute(WpdCaptureStageViewModel.AfSideLeft) &&
                stage.AfOneCommand.CanExecute(WpdCaptureStageViewModel.AfSideRight),
            "The AF buttons of one camera can be pressed once the layout is read.");
        stage.AfOneCommand.Execute(WpdCaptureStageViewModel.AfSideLeft);
        await OneSettleAsync();
        var focus = agent.Requests.Where(request => request.Operation == "press" && request.Payload["press"]!.GetValue<string>() == "AutoFocus").ToList();
        Check.Equal(1, focus.Count);
        Check.Equal("CAM-A", focus[0].Payload["cameraAlias"]!.GetValue<string>());

        Console.WriteLine("  wpd-rig-layout-stage the AF buttons of one camera stay held when the read after a press does not get its answer");
    }

    // A press of the swap or of a turn keeps whether it was refused in its own call. A flag of the screen that every press shares can be read
    // or cleared by another press that is waiting for the Agent's lock; the check is of the source, as the interleaving cannot be made twice.
    private static void RigStagePressFlagsAreKeptPerCall()
    {
        var code = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdCaptureStageViewModel.cs"));
        Check.False(code.Contains("_swapRefused", StringComparison.Ordinal), "No field of the screen holds whether the swap was refused.");
        Check.False(code.Contains("_turnRefused", StringComparison.Ordinal), "No field of the screen holds whether a turn was refused.");
        Check.Equal(3, code.Split("var refused = false;").Length - 1);
        Check.Equal(3, code.Split("refused = reply.Refusal is not null;").Length - 1);

        Console.WriteLine("  wpd-rig-layout-stage the swap and the two turns keep whether they were refused in their own call");
    }
}
