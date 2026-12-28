using System.IO;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The way back from the setup screen (#465 B-1) and the AF buttons that wait for the layout (#465 B-5). Nothing here opens a window.
//
// B-1: the camera settings panel stops Live View while it is open, and the Agent starts it again when the panel is closed. The setup
// screen draws no picture and offers no Live View button, so a screen that stays there shows nothing and cannot start anything. Once the
// Agent has taken the press that closes the panel while every camera of the last state was stopped, the first state in which a camera is no
// longer stopped, while the setup screen is shown and the panel does not hold it, takes the screen back to the preparation screen the way
// its own button does. The decision is the camera states alone. A camera that stays stopped, a camera that was already failed when the
// panel closed, a setup screen opened without the panel, and a mark that was let go leave the screen alone. Nothing is sent by the move.
//
// B-5: the AF buttons of one camera wait for a read of the layout after a swap or a turn that was taken. After a turn, a read that gives no
// layout, again and again, ends the wait after a fixed number of reads, and the buttons go on with the order the screen holds (a turn moves
// no camera to the other side). After a swap the wait goes on until a layout is read or the connection is let go (#464 U1).
internal static partial class WpdCaptureStageContracts
{
    // The group alone (--wpd-settings-return): it opens no window.
    public static Task RunSettingsReturnAsync() => SettingsReturnAllAsync();

    // The whole group, called from RunWindowAsync with one line.
    private static async Task SettingsReturnAllAsync()
    {
        await SettingsReturnStartsLiveAgainTakesTheScreenBackAsync();
        await SettingsReturnLiveThatDoesNotStartLeavesTheScreenAsync();
        await SettingsReturnSetupScreenWithoutThePanelStaysAsync();
        await SettingsReturnLetGoMarkMovesNothingAsync();
        await SettingsReturnLetGoByANewConnectionMovesNothingAsync();
        await SettingsReturnCameraFailedBeforeTheCloseLeavesTheScreenAsync();
        await SettingsReturnAfButtonsDoNotWaitForEverAsync();
    }

    // The state of the cameras of a fixture, with every camera in the given state. A camera that is live carries its frame count shifted, so
    // that a read of its picture is due again.
    private static WpdV3StateResult SettingsReturnCameras(WpdV3StateResult state, WpdCameraState camera, int frameShift) => state with
    {
        Cameras = state.Cameras.Select(status => status with
        {
            State = camera,
            FrameCount = camera == WpdCameraState.Live ? status.FrameCount + frameShift : 0,
            FrameAgeMs = camera == WpdCameraState.Live ? status.FrameAgeMs : null,
            FailureText = string.Empty,
        }).ToArray(),
    };

    private static WpdV3StateResult SettingsReturnStopped() => State("state-initial");

    private static WpdV3StateResult SettingsReturnStarting() => SettingsReturnCameras(State("state-initial"), WpdCameraState.Starting, 0);

    private static WpdV3StateResult SettingsReturnLive(int frameShift = 0) =>
        SettingsReturnCameras(State("state-live-ready"), WpdCameraState.Live, frameShift);

    // The Agent's side of the panel: the open press opens it and the close press closes it. The press names no value and sends nothing else.
    private static void SettingsReturnAgentTakesBothPresses(FakeClient client, WpdV3CameraSettings opened)
    {
        var closed = PanelClosed(opened);
        client.OnSettingsPress = press =>
        {
            if (press.Action == WpdV3CameraSettingsAction.OpenPanel)
                client.CurrentSettings = opened;
            else if (press.Action == WpdV3CameraSettingsAction.ClosePanel)
                client.CurrentSettings = closed;
            return null;
        };
    }

    private static async Task SettingsReturnPressAsync(WpdCaptureStageViewModel stage, WpdV3CameraSettingsControl control)
    {
        var command = stage.SettingsPanel.CommandOf(control);
        Check.True(command.CanExecute(null), $"The Agent offers {control} and the stage can take the press.");
        await command.ExecuteAsync(null);
    }

    // A stage on the per-camera view that has the Agent's settings screen, and the pictures it asks for, counted.
    private sealed class SettingsReturnRig : IDisposable
    {
        private readonly DirectoryInfo _root;

        public SettingsReturnRig()
        {
            Client = new FakeClient();
            var (stage, root) = AfStage(Client);
            Stage = stage;
            _root = root;
            Client.FrameFor = alias =>
            {
                FrameReads++;
                return AfFrames()(alias);
            };
            Opened = Settings("camera-settings-panel-opened");
            Closed = PanelClosed(Opened);
            SettingsReturnAgentTakesBothPresses(Client, Opened);
        }

        public FakeClient Client { get; }
        public WpdCaptureStageViewModel Stage { get; }
        public WpdV3CameraSettings Opened { get; }
        public WpdV3CameraSettings Closed { get; }
        public int FrameReads { get; private set; }

        public Task PollAsync(WpdV3StateResult state) => OnePollAsync(Client, Stage, state);

        // Live runs on the preparation screen and its pictures are read.
        public async Task StartLiveAsync()
        {
            await PollAsync(SettingsReturnLive());
            Check.True(Stage.IsPreparationVisible && FrameReads > 0, "The preparation screen shows Live View and reads its pictures.");
        }

        // The setup screen is opened with the panel closed, while Live View runs, and the Agent has been read once.
        public async Task OpenSetupScreenAsync()
        {
            Client.CurrentSettings = Closed;
            Check.True(Stage.OpenSettingsCommand.CanExecute(null), "The setup screen can be opened.");
            Stage.OpenSettingsCommand.Execute(null);
            Check.True(Stage.IsSettingsVisible, "The setup screen is shown.");
            await PollAsync(SettingsReturnLive());
            Check.True(Stage.SettingsPanel.IsAvailable && !Stage.SettingsPanel.HoldsScreen, "The panel is closed and holds nothing.");
        }

        // The panel is opened with the Agent's button: the Agent stopped Live View, and the panel holds the screen.
        public async Task OpenPanelAsync()
        {
            await SettingsReturnPressAsync(Stage, WpdV3CameraSettingsControl.OpenPanel);
            await PollAsync(SettingsReturnStopped());
            Check.True(Stage.SettingsPanel.HoldsScreen && Stage.IsSettingsVisible, "The open panel holds the setup screen.");
        }

        // The close press is taken, and the settings are read again in the same hold: the panel holds nothing, and the cameras are still
        // stopped in the last state, so the screen stays where it is.
        public async Task ClosePanelAsync()
        {
            await SettingsReturnPressAsync(Stage, WpdV3CameraSettingsControl.ClosePanel);
            Check.Equal(WpdV3CameraSettingsAction.ClosePanel, Client.SettingsPresses[^1].Action);
            Check.False(Stage.SettingsPanel.HoldsScreen, "The closed panel holds nothing.");
            Check.True(Stage.IsSettingsVisible, "The press alone does not move the screen.");
        }

        public void Dispose()
        {
            Stage.Close();
            _root.Delete(recursive: true);
        }
    }

    // The flow of the owner's report: Live View runs, the setup screen is opened, the panel is opened and closed, the Agent starts Live View
    // again, and the screen comes back to the preparation screen and reads the pictures. The start shows first as Starting.
    private static async Task SettingsReturnStartsLiveAgainTakesTheScreenBackAsync()
    {
        using var rig = new SettingsReturnRig();
        var stage = rig.Stage;
        await rig.StartLiveAsync();
        await rig.OpenSetupScreenAsync();
        var framesBeforePanel = rig.FrameReads;
        await rig.OpenPanelAsync();
        await rig.ClosePanelAsync();

        // The state read right after the close still has the cameras stopped: nothing moves.
        await rig.PollAsync(SettingsReturnStopped());
        Check.True(stage.IsSettingsVisible && !stage.IsPreparationVisible, "A camera that has not started leaves the setup screen where it is.");

        await rig.PollAsync(SettingsReturnStarting());
        Check.True(stage.IsPreparationVisible && !stage.IsSettingsVisible, "A camera that starts again takes the screen back to the preparation screen.");
        Check.True(stage.OpenSettingsCommand.CanExecute(null), "The setup screen can be opened again from there.");

        await rig.PollAsync(SettingsReturnLive(frameShift: 10));
        Check.True(rig.FrameReads > framesBeforePanel, "The pictures are read again once Live View is back.");
        Check.True(stage.IsPreparationVisible, "The preparation screen stays.");

        // The move is the screen's own: the presses that were sent are the two of the panel, and nothing else went to the Agent.
        Check.Equal("OpenPanel,ClosePanel", string.Join(",", rig.Client.SettingsPresses.Select(press => press.Action)));
        Check.Equal(0, rig.Client.Calls.Count);

        // The mark was used up: opening the setup screen again and a state with cameras that are not stopped do not move it.
        rig.Client.CurrentSettings = rig.Closed;
        stage.OpenSettingsCommand.Execute(null);
        await rig.PollAsync(SettingsReturnLive(frameShift: 20));
        await rig.PollAsync(SettingsReturnLive(frameShift: 21));
        Check.True(stage.IsSettingsVisible, "The mark is used once; the setup screen opened again stays.");

        Console.WriteLine("  wpd-settings-return a panel closed and Live View started again takes the screen back to the preparation screen");
    }

    // Live View does not start again: the cameras stay stopped for as many state reads as the test makes. The screen stays, the pictures are
    // not read, and the mark is still there for a start that comes later.
    private static async Task SettingsReturnLiveThatDoesNotStartLeavesTheScreenAsync()
    {
        using var rig = new SettingsReturnRig();
        var stage = rig.Stage;
        await rig.StartLiveAsync();
        await rig.OpenSetupScreenAsync();
        await rig.OpenPanelAsync();
        await rig.ClosePanelAsync();
        var frames = rig.FrameReads;

        for (var pass = 0; pass < 4; pass++)
            await rig.PollAsync(SettingsReturnStopped());
        Check.True(stage.IsSettingsVisible && !stage.IsPreparationVisible, "Cameras that stay stopped leave the setup screen where it is.");
        Check.Equal(frames, rig.FrameReads);
        Check.True(stage.CloseSettingsCommand.CanExecute(null), "The screen's own button still takes it back.");

        // A close that the Agent took, while the Agent's answer still shows the panel (it is still closing), holds the setup screen, whatever
        // the cameras do. It is left once the panel holds nothing.
        await rig.OpenPanelAsync();
        rig.Client.OnSettingsPress = null;
        await SettingsReturnPressAsync(stage, WpdV3CameraSettingsControl.ClosePanel);
        Check.True(stage.SettingsPanel.HoldsScreen, "The Agent's answer still shows the panel.");
        await rig.PollAsync(SettingsReturnStarting());
        Check.True(stage.IsSettingsVisible && !stage.IsPreparationVisible, "A panel that still holds the setup screen is not left.");
        rig.Client.CurrentSettings = rig.Closed;
        await rig.PollAsync(SettingsReturnStarting());
        Check.True(stage.IsPreparationVisible && !stage.IsSettingsVisible, "The setup screen is left once the panel holds nothing.");
        Check.Equal(0, rig.Client.Calls.Count);

        Console.WriteLine("  wpd-settings-return cameras that stay stopped leave the setup screen where it is");
    }

    // The setup screen was opened while Live View runs and the panel was never opened: the cameras are live and not stopped, and nothing was
    // kept for a close, so the screen stays.
    private static async Task SettingsReturnSetupScreenWithoutThePanelStaysAsync()
    {
        using var rig = new SettingsReturnRig();
        var stage = rig.Stage;
        await rig.StartLiveAsync();
        await rig.OpenSetupScreenAsync();
        var frames = rig.FrameReads;

        for (var pass = 0; pass < 3; pass++)
            await rig.PollAsync(SettingsReturnLive(frameShift: 10 + pass));
        await rig.PollAsync(SettingsReturnStarting());
        Check.True(stage.IsSettingsVisible && !stage.IsPreparationVisible, "A setup screen opened without the panel stays while Live View runs.");
        Check.Equal(frames, rig.FrameReads);
        Check.Equal(0, rig.Client.SettingsPresses.Count);
        Check.Equal(0, rig.Client.Calls.Count);

        // A close press that the Agent refused changed nothing and keeps nothing.
        rig.Client.OnSettingsPress = press => press.Action == WpdV3CameraSettingsAction.ClosePanel
            ? SettingsRefusal("liveRunning", "sentence of the table") : null;
        rig.Client.CurrentSettings = rig.Opened;
        await rig.PollAsync(SettingsReturnStopped());
        Check.True(stage.SettingsPanel.HoldsScreen, "The panel is open.");
        await SettingsReturnPressAsync(stage, WpdV3CameraSettingsControl.ClosePanel);
        Check.Equal(WpdV3CameraSettingsAction.ClosePanel, rig.Client.SettingsPresses[^1].Action);
        rig.Client.CurrentSettings = rig.Closed;
        await rig.PollAsync(SettingsReturnLive(frameShift: 30));
        Check.True(stage.IsSettingsVisible, "A close that was refused moves nothing when the panel closes some other way.");

        Console.WriteLine("  wpd-settings-return a setup screen opened without the panel, and a refused close, leave the screen alone");
    }

    // What was kept for the close goes when the panel is opened again, and when the setup screen is left by its own button. Cameras that
    // start afterwards do not move a screen that was opened again.
    private static async Task SettingsReturnLetGoMarkMovesNothingAsync()
    {
        // The panel is opened again.
        using (var rig = new SettingsReturnRig())
        {
            var stage = rig.Stage;
            await rig.StartLiveAsync();
            await rig.OpenSetupScreenAsync();
            await rig.OpenPanelAsync();
            await rig.ClosePanelAsync();
            await rig.PollAsync(SettingsReturnStopped());
            await rig.OpenPanelAsync();
            // The panel goes away without a close press of the screen's (the Agent's own doing), and the cameras start.
            rig.Client.CurrentSettings = rig.Closed;
            await rig.PollAsync(SettingsReturnLive(frameShift: 10));
            await rig.PollAsync(SettingsReturnLive(frameShift: 11));
            Check.True(stage.IsSettingsVisible && !stage.IsPreparationVisible, "A panel opened again let go of what was kept for the first close.");
        }

        // The setup screen is left by its own button, and opened again.
        using (var rig = new SettingsReturnRig())
        {
            var stage = rig.Stage;
            await rig.StartLiveAsync();
            await rig.OpenSetupScreenAsync();
            await rig.OpenPanelAsync();
            await rig.ClosePanelAsync();
            await rig.PollAsync(SettingsReturnStopped());
            stage.CloseSettingsCommand.Execute(null);
            Check.True(stage.IsPreparationVisible, "The screen's own button takes it back.");
            rig.Client.CurrentSettings = rig.Closed;
            stage.OpenSettingsCommand.Execute(null);
            Check.True(stage.IsSettingsVisible, "The setup screen is opened again.");
            await rig.PollAsync(SettingsReturnStarting());
            await rig.PollAsync(SettingsReturnLive(frameShift: 10));
            Check.True(stage.IsSettingsVisible && !stage.IsPreparationVisible, "A setup screen that was left and opened again is not moved.");
            Check.Equal(0, rig.Client.Calls.Count);
        }

        Console.WriteLine("  wpd-settings-return a panel opened again, or a setup screen left and opened again, is not moved by a later start");
    }

    // The connection is let go while the mark is kept (the Agent ended and was started again by the person): the new Agent's setup screen,
    // opened by the person, is not moved by the cameras of the new Agent.
    private static async Task SettingsReturnLetGoByANewConnectionMovesNothingAsync()
    {
        using var rig = new GuardRig(pollLoop: false);
        await rig.StartAsync();
        var stage = rig.Stage;
        var old = rig.Clients[0];
        var opened = Settings("camera-settings-panel-opened");
        var closed = PanelClosed(opened);
        old.CurrentSettings = closed;
        SettingsReturnAgentTakesBothPresses(old, opened);
        stage.OpenSettingsCommand.Execute(null);
        Check.True(stage.IsSettingsVisible, "The setup screen is shown.");
        await stage.PollOnceAsync();
        await SettingsReturnPressAsync(stage, WpdV3CameraSettingsControl.OpenPanel);
        await stage.PollOnceAsync();
        Check.True(stage.SettingsPanel.HoldsScreen, "The panel is open.");
        await SettingsReturnPressAsync(stage, WpdV3CameraSettingsControl.ClosePanel);
        Check.Equal("OpenPanel,ClosePanel", string.Join(",", old.SettingsPresses.Select(press => press.Action)));
        Check.True(stage.IsSettingsVisible && !stage.SettingsPanel.HoldsScreen, "The panel is closed and the cameras have not started.");

        // The Agent ends before Live View starts, and the person starts another one.
        rig.Process.Exit(1);
        await stage.PollOnceAsync();
        Check.True(stage.ShowRestartAgent, "The restart is offered.");
        await rig.PressRestartAsync();
        Check.Equal(2, rig.Clients.Count);
        var next = rig.Clients[1];
        next.CurrentSettings = closed;
        rig.CurrentState = SettingsReturnStarting();
        stage.OpenSettingsCommand.Execute(null);
        Check.True(stage.IsSettingsVisible, "The new Agent's setup screen is opened by the person.");
        await stage.PollOnceAsync();
        await stage.PollOnceAsync();
        Check.True(stage.IsSettingsVisible && !stage.IsPreparationVisible, "A close of the old Agent does not move the new Agent's setup screen.");
        Check.Equal(0, next.Calls.Count);
        Check.Equal(0, next.SettingsPresses.Count);

        Console.WriteLine("  wpd-settings-return what was kept for a close is let go with the connection");
    }

    // B-1: a camera that was already failed when the panel was closed is not a start. The mark is kept only when every camera of the last
    // state was stopped at the close; here one camera is failed, so the screen stays where it is, the panel's own sentence is read there,
    // and later states (the other camera starting, or the failed one) do not take it away.
    private static async Task SettingsReturnCameraFailedBeforeTheCloseLeavesTheScreenAsync()
    {
        using var rig = new SettingsReturnRig();
        var stage = rig.Stage;
        await rig.StartLiveAsync();
        await rig.OpenSetupScreenAsync();
        await rig.OpenPanelAsync();

        // The panel is open and one camera is failed in the state that was read last.
        await rig.PollAsync(SettingsReturnCameras(SettingsReturnStopped(), WpdCameraState.Failed, 0));
        Check.True(stage.SettingsPanel.HoldsScreen && stage.IsSettingsVisible, "The open panel still holds the setup screen.");
        await rig.ClosePanelAsync();

        // The cameras are still failed in the state that follows, and then one of them starts: neither moves the screen.
        await rig.PollAsync(SettingsReturnCameras(SettingsReturnStopped(), WpdCameraState.Failed, 0));
        Check.True(stage.IsSettingsVisible && !stage.IsPreparationVisible, "A camera that was failed before the close leaves the screen where it is.");
        await rig.PollAsync(SettingsReturnStarting());
        await rig.PollAsync(SettingsReturnLive(frameShift: 10));
        Check.True(stage.IsSettingsVisible && !stage.IsPreparationVisible, "No mark was kept for that close, so a later start does not move the screen.");
        Check.True(stage.CloseSettingsCommand.CanExecute(null), "The screen's own button still takes it back.");
        Check.Equal(0, rig.Client.Calls.Count);

        Console.WriteLine("  wpd-settings-return a camera that was already failed when the panel closed leaves the screen where it is");
    }

    private static bool SettingsReturnAfOneHeld(WpdCaptureStageViewModel stage) =>
        !stage.AfOneCommand.CanExecute("Left") && !stage.AfOneCommand.CanExecute("Right");

    // A stage on a layout that the Agent answers as CAM-B at the left and CAM-A at the right, with the turns offered.
    private static (RigFake Client, WpdCaptureStageViewModel Stage, DirectoryInfo Root) SettingsReturnAfRig()
    {
        var client = new RigFake { OffersTurns = true, Layout = RigLayoutOf(1, "CAM-B", "CAM-A", turnAllowed: true) };
        var (stage, root) = AfStage(client);
        return (client, stage, root);
    }

    // B-5: the AF buttons of one camera wait for a read of the layout after a swap or a turn that was taken. After a turn, reads that are set
    // aside again and again do not keep them held for ever: they are let go after MaxLayoutReadsMissedWhileSideAfHeld reads in a row without
    // a layout, because a turn leaves each camera on its side. After a swap they are not let go by count: the Agent draws the pictures in the
    // new order, and the order the screen holds is the old one (#464 U1). A swap in the hold keeps it that way, also when a turn follows.
    private static async Task SettingsReturnAfButtonsDoNotWaitForEverAsync()
    {
        var limit = WpdCaptureStageViewModel.MaxLayoutReadsMissedWhileSideAfHeld;

        // After a turn: let go at the limit, and the left button goes to the camera that is shown at the left (the turn moved no side).
        {
            var (client, stage, root) = SettingsReturnAfRig();
            try
            {
                await AfPollAsync(client, stage);
                Check.True(stage.AfOneCommand.CanExecute("Left") && stage.AfOneCommand.CanExecute("Right"), "Both buttons can be pressed.");

                // The turn is taken, and every read of the layout after it is set aside. The read of the press itself is the first that gives none.
                client.AfterTurnBoth = _ => client.ReadRefusal = RigNotUsed();
                stage.TurnBothClockwiseCommand.Execute(null);
                await OneSettleAsync();
                Check.Equal(1, client.TurnBothPresses.Count);
                Check.True(SettingsReturnAfOneHeld(stage), "The buttons are held after the turn.");
                for (var pass = 1; pass < limit - 1; pass++)
                {
                    await AfPollAsync(client, stage);
                    Check.True(SettingsReturnAfOneHeld(stage), $"The buttons are held while fewer than {limit} reads gave no layout (pass {pass}).");
                }

                // The read that reaches the limit lets them go.
                await AfPollAsync(client, stage);
                Check.True(stage.AfOneCommand.CanExecute("Left") && stage.AfOneCommand.CanExecute("Right"),
                    $"The buttons are let go after {limit} reads in a row that gave no layout, after a turn.");
                stage.AfOneCommand.Execute("Left");
                await OneSettleAsync();
                Check.Equal("CAM-B", string.Join(",", client.FocusAliases));
                Check.Equal(0, client.SwapPresses.Count);

                // A press of a turn starts the wait again, with its own count.
                await AfPollAsync(client, stage);
                stage.TurnBothClockwiseCommand.Execute(null);
                await OneSettleAsync();
                Check.Equal(2, client.TurnBothPresses.Count);
                Check.True(SettingsReturnAfOneHeld(stage), "A turn that is taken holds them again.");
                for (var pass = 1; pass < limit - 1; pass++)
                    await AfPollAsync(client, stage);
                Check.True(SettingsReturnAfOneHeld(stage), "The count started again with the press, so the buttons are still held one read short of the limit.");

                // A read that gives the layout lets them go, as before, and the count is gone with the hold.
                client.ReadRefusal = null;
                client.Layout = RigLayoutOf(2, "CAM-B", "CAM-A", turnAllowed: true);
                await AfPollAsync(client, stage);
                Check.True(stage.AfOneCommand.CanExecute("Left") && stage.AfOneCommand.CanExecute("Right"), "The layout is read: both can be pressed.");
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        // After a swap: not let go by count, however many reads gave no layout. The pictures are drawn in the new order and the screen still
        // holds the old one, so the left button would go to the camera that is shown at the right. The Agent's row of the placement is still
        // told in its sentence, and the AF of both cameras (the button and Ctrl+F) stays pressable.
        {
            var (client, stage, root) = SettingsReturnAfRig();
            try
            {
                await AfPollAsync(client, stage);
                client.AfterSwap = _ => client.ReadRefusal = RigNotUsed();
                stage.SwapSidesCommand.Execute(null);
                await OneSettleAsync();
                Check.Equal(1, client.SwapPresses.Count);
                for (var pass = 0; pass < limit * 3; pass++)
                    await AfPollAsync(client, stage);
                Check.True(SettingsReturnAfOneHeld(stage), $"The buttons are still held after {limit * 3} reads that gave no layout, after a swap.");
                Check.Equal(WpdCaptureStageViewModel.AfWaitForPreviousText, stage.AfLeftHelp);
                Check.True(stage.AfBothCommand.CanExecute(null) && stage.FocusAtFramesCommand.CanExecute(null),
                    "The button of both cameras and Ctrl+F are not held.");
                stage.AfOneCommand.Execute("Left");
                await OneSettleAsync();
                Check.Equal(0, client.FocusAliases.Count);

                // The layout is read: the buttons are let go and the left one goes to the camera that is at the left now.
                client.ReadRefusal = null;
                client.Layout = RigLayoutOf(2, "CAM-A", "CAM-B", turnAllowed: true);
                await AfPollAsync(client, stage);
                Check.True(stage.AfOneCommand.CanExecute("Left") && stage.AfOneCommand.CanExecute("Right"), "The layout is read: both can be pressed.");
                stage.AfOneCommand.Execute("Left");
                await OneSettleAsync();
                Check.Equal("CAM-A", string.Join(",", client.FocusAliases));
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        // A turn pressed after a swap, while the layout has not been read, does not turn the hold into one that ends by count.
        {
            var (client, stage, root) = SettingsReturnAfRig();
            try
            {
                await AfPollAsync(client, stage);
                client.AfterSwap = _ => client.ReadRefusal = RigNotUsed();
                client.AfterTurnBoth = _ => client.ReadRefusal = RigNotUsed();
                stage.SwapSidesCommand.Execute(null);
                await OneSettleAsync();
                for (var pass = 0; pass < limit - 2; pass++)
                    await AfPollAsync(client, stage);
                stage.TurnBothClockwiseCommand.Execute(null);
                await OneSettleAsync();
                Check.Equal(1, client.SwapPresses.Count);
                Check.Equal(1, client.TurnBothPresses.Count);
                for (var pass = 0; pass < limit * 3; pass++)
                    await AfPollAsync(client, stage);
                Check.True(SettingsReturnAfOneHeld(stage), "A swap in the hold keeps it past the limit, although a turn was pressed after it.");

                client.ReadRefusal = null;
                client.Layout = RigLayoutOf(3, "CAM-A", "CAM-B", turnAllowed: true);
                await AfPollAsync(client, stage);
                Check.True(stage.AfOneCommand.CanExecute("Left") && stage.AfOneCommand.CanExecute("Right"), "The layout is read: both can be pressed.");
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        // A swap that the Agent refused changed nothing, so it puts back the hold that was there (a turn's) and leaves no swap in it: the
        // hold is still let go by count.
        {
            var (client, stage, root) = SettingsReturnAfRig();
            try
            {
                await AfPollAsync(client, stage);
                client.AfterTurnBoth = _ => client.ReadRefusal = RigNotUsed();
                stage.TurnBothClockwiseCommand.Execute(null);
                await OneSettleAsync();
                Check.True(SettingsReturnAfOneHeld(stage), "The buttons are held after the turn.");

                client.OnSwap = _ => OnePressNotAllowed("seenSerialChanged", "refusal-sentence");
                stage.SwapSidesCommand.Execute(null);
                await OneSettleAsync();
                Check.Equal(1, client.SwapPresses.Count);
                Check.True(SettingsReturnAfOneHeld(stage), "The buttons stay held: the turn's hold was put back.");

                // The press started the count again and its own read gave none; the reads that are left reach the limit.
                for (var pass = 0; pass < limit - 2; pass++)
                    await AfPollAsync(client, stage);
                Check.True(SettingsReturnAfOneHeld(stage), "One read short of the limit, the buttons are still held.");
                await AfPollAsync(client, stage);
                Check.True(stage.AfOneCommand.CanExecute("Left") && stage.AfOneCommand.CanExecute("Right"),
                    "A swap that was refused leaves no swap in the hold, so the limit lets the buttons go.");
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        Console.WriteLine("  wpd-settings-return the AF buttons that wait for the layout are let go by count after a turn, and not after a swap");
    }
}
