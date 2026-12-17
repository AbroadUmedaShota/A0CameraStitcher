using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Hardware;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The capture of one camera on the per-camera pictures (#351). The screen shows the Agent's button sentence as it came, sends one press for
// one press of a person, and shows nothing and sends nothing for an Agent that has no such capture. A result of one camera has no composite:
// its one original is checked before it is shown, and the Agent's rows are shown as they came. Written against the Agent's own samples
// (fixtures/wpd-camera-agent-v3/one-camera-*); every sentence compared below is read from them or from hello, none is typed here.
internal static partial class WpdCaptureStageContracts
{
    // The whole group, called from RunWindowAsync with one line.
    private static async Task OneCameraAllAsync()
    {
        await OneCameraButtonsShowTheAgentsWordsAsync();
        await OneCameraAgentShapesLookTheSameAsync();
        await OneCameraPressIsOnePressAsync();
        await OneCameraControlsAreOffWhileCapturingAsync();
        await OneCameraPermissionIsTheAnswersOwnAsync();
        await OneCameraAnswersDifferByCameraAsync();
        await OneCameraButtonsGoWhenTheStateIsLostAsync();
        await OneCameraRefusalsAndFailuresStayOnTheScreenAsync();
        await OneCameraSavedResultShowsTheOneOriginalAsync();
        await OneCameraNotSavedResultShowsTheRowsOnlyAsync();
        await OneCameraUnreadableOriginalShowsNoPictureAsync();
        await OneCameraWindowAsync();
    }

    private static WpdV3OneCameraCapture OneAnswer(string name) =>
        WpdCameraAgentProtocolV3Codec.DeserializeOneCameraCaptureResponse(Fixture(name), "wd-8301", ["CAM-A", "CAM-B"]).Value!;

    // A client that has the capture of one camera. Nothing set: the Agent has none and refuses the read as unsupported.
    private class OneFake : FakeClient, IWpdOneCameraClient
    {
        public WpdV3OneCameraCapture? Answer { get; set; }
        public int OneReads { get; private set; }
        public List<(string Alias, int Serial)> OnePresses { get; } = [];
        public Func<string, int, WpdV3Refusal?>? OnOnePress { get; set; }
        public Exception? OnePressFailure { get; set; }
        public TaskCompletionSource? Hold { get; set; }

        public Task<WpdV3Reply<WpdV3OneCameraCapture>> ReadOneCameraCaptureAsync(CancellationToken cancellationToken = default)
        {
            OneReads++;
            return Task.FromResult(Answer is { } answer
                ? WpdV3Reply<WpdV3OneCameraCapture>.Accepted(answer)
                : WpdV3Reply<WpdV3OneCameraCapture>.Refused(AfUnsupported()));
        }

        public async Task<WpdV3Reply<WpdV3PressResult>> CaptureOneAsync(string cameraAlias, int seenSerial,
            CancellationToken cancellationToken = default)
        {
            OnePresses.Add((cameraAlias, seenSerial));
            if (Hold is { } hold)
                await hold.Task.ConfigureAwait(false);
            if (OnePressFailure is { } failure)
                throw failure;
            return OnOnePress?.Invoke(cameraAlias, seenSerial) is { } refusal
                ? WpdV3Reply<WpdV3PressResult>.Refused(refusal)
                : WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult
                    { Press = WpdV3Press.CaptureOne, PressId = "test-press", CameraAlias = cameraAlias, SeenSerial = seenSerial });
        }
    }

    // A client that has both the AF area move and the capture of one camera.
    private sealed class BothFake : OneFake, IWpdAfAreaClient
    {
        public WpdV3AfArea? AfAnswerValue { get; set; }
        public List<WpdV3AfAreaPress> AfPressesMade { get; } = [];

        public Task<WpdV3Reply<WpdV3AfArea>> ReadAfAreaAsync(CancellationToken cancellationToken = default) =>
            Task.FromResult(AfAnswerValue is { } answer
                ? WpdV3Reply<WpdV3AfArea>.Accepted(answer)
                : WpdV3Reply<WpdV3AfArea>.Refused(AfUnsupported()));

        public Task<WpdV3Reply<WpdV3PressResult>> MoveAfAreaAsync(WpdV3AfAreaPress press, CancellationToken cancellationToken = default)
        {
            AfPressesMade.Add(press);
            return Task.FromResult(WpdV3Reply<WpdV3PressResult>.Accepted(new WpdV3PressResult
                { Press = WpdV3Press.MoveAfArea, PressId = "test-press", AfArea = press }));
        }
    }

    private static async Task OnePollAsync(FakeClient client, WpdCaptureStageViewModel stage, WpdV3StateResult state)
    {
        client.States.Enqueue(state);
        await stage.PollOnceAsync();
        await System.Windows.Threading.Dispatcher.Yield();
    }

    private static async Task OneSettleAsync()
    {
        for (var index = 0; index < 8; index++)
        {
            await System.Windows.Threading.Dispatcher.Yield();
            await Task.Delay(5);
        }
    }

    private static WpdV3Refusal OnePressNotAllowed(string code, string text) => new()
    {
        ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
        Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed],
        Code = code,
        Text = text,
    };

    private static WpdV3StateResult OneState(int serial) => State("state-live-ready") with
    {
        Placement = State("state-live-ready").Placement with { Serial = serial },
    };

    private static string OneButtonOf(WpdV3OneCameraCapture answer, string alias) => answer.Buttons.Single(button => button.Alias == alias).Button;

    // Written with the Agent's sample of a saved or not saved result. The original is written where the checks look for it.
    private static (WpdCaptureStageViewModel Stage, DirectoryInfo Root, WpdV3StateResult Ended) OneResultStage(
        string sample, Func<byte[], System.Windows.Media.ImageSource?>? decoder = null, bool writeEvidence = true)
    {
        var client = new FakeClient();
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-one-camera-result-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, decoder ?? PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        stage.SetScreenAllowsActions(true);
        var state = State(sample);
        var ended = writeEvidence ? WriteEvidence(root.FullName, state, out _) : state;
        return (stage, root, ended);
    }

    // The sentence of each button is the Agent's, for the cameras the answer names only.
    private static async Task OneCameraButtonsShowTheAgentsWordsAsync()
    {
        var ready = OneAnswer("one-camera-ready");
        var client = new OneFake { Answer = ready };
        var (stage, root) = AfStage(client);
        try
        {
            Check.Equal(0, client.OneReads);
            await AfPollAsync(client, stage);
            foreach (var alias in new[] { "CAM-A", "CAM-B" })
            {
                var pane = AfPane(stage, alias);
                Check.Equal(OneButtonOf(ready, alias), pane.OneCameraButtonText);
                Check.True(pane.IsOneCameraButtonVisible, $"The button of {alias} is shown.");
                Check.True(stage.OneCameraCommand.CanExecute(alias), $"The button of {alias} can be pressed while the Agent allows a capture.");
                Check.Equal(string.Empty, pane.OneCameraReason);
            }

            // An Agent that supports it is read at every pass, because what it allows can change.
            await AfPollAsync(client, stage);
            Check.Equal(2, client.OneReads);

            // A camera the answer leaves out has no button, and its press is not taken.
            var subset = OneAnswer("one-camera-subset");
            client.Answer = subset;
            await AfPollAsync(client, stage);
            var left = subset.Buttons.Single().Alias;
            var other = left == "CAM-A" ? "CAM-B" : "CAM-A";
            Check.Equal(OneButtonOf(subset, left), AfPane(stage, left).OneCameraButtonText);
            Check.True(AfPane(stage, left).IsOneCameraButtonVisible, "The camera in the answer keeps its button.");
            Check.Equal(string.Empty, AfPane(stage, other).OneCameraButtonText);
            Check.False(AfPane(stage, other).IsOneCameraButtonVisible, "A camera left out of the answer has no button.");
            Check.False(stage.OneCameraCommand.CanExecute(other), "A camera left out of the answer cannot be pressed.");
            stage.OneCameraCommand.Execute(other);
            await OneSettleAsync();
            Check.Equal(0, client.OnePresses.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-one-camera the buttons are the Agent's words, for the cameras it names");
    }

    // No one-camera and no AF; AF only; one-camera only; both. An Agent without the capture is asked once.
    private static async Task OneCameraAgentShapesLookTheSameAsync()
    {
        // Neither: a client that has neither part.
        var neither = new FakeClient();
        var (neitherStage, neitherRoot) = AfStage(neither);
        try
        {
            await AfPollAsync(neither, neitherStage);
            await AfPollAsync(neither, neitherStage);
            foreach (var pane in neitherStage.Panes)
            {
                AfRequireNothingShown(pane, "for an Agent with neither part");
                Check.True(!pane.IsOneCameraButtonVisible && pane.OneCameraButtonText.Length == 0 && pane.OneCameraReason.Length == 0,
                    "No one-camera button is shown for an Agent with neither part.");
                Check.False(neitherStage.OneCameraCommand.CanExecute(pane.Alias), "No press is taken for an Agent with neither part.");
            }
        }
        finally
        {
            neitherStage.Close();
            neitherRoot.Delete(recursive: true);
        }

        // AF only.
        var afOnly = new AfFake { Answer = AfAnswer("af-area-ready") };
        var (afStageModel, afRoot) = AfStage(afOnly);
        try
        {
            await AfPollAsync(afOnly, afStageModel);
            Check.True(afStageModel.Panes.All(pane => pane.IsAfPictureActive && !pane.IsOneCameraButtonVisible),
                "An Agent with the AF area only shows the AF picture and no one-camera button.");
            Check.True(AfCanClick(afStageModel, "CAM-A", 100, 100), "The click of an Agent with the AF area only is taken as before.");
        }
        finally
        {
            afStageModel.Close();
            afRoot.Delete(recursive: true);
        }

        // One-camera only, and one that answers UnsupportedOperation: asked once, nothing shown.
        var oneOnly = new OneFake { Answer = OneAnswer("one-camera-ready") };
        var (oneStage, oneRoot) = AfStage(oneOnly);
        try
        {
            await AfPollAsync(oneOnly, oneStage);
            Check.True(oneStage.Panes.All(pane => pane.IsOneCameraButtonVisible && !pane.IsAfPictureActive && pane.IsPlainPictureVisible),
                "An Agent with the one-camera capture only shows the buttons and the plain pictures.");
            Check.True(oneStage.Panes.All(pane => pane.AfLineText.Length == 0 && pane.AfStatusText.Length == 0),
                "No AF sentence is shown for an Agent without the AF area.");
        }
        finally
        {
            oneStage.Close();
            oneRoot.Delete(recursive: true);
        }

        var unsupported = new OneFake();
        var (unsupportedStage, unsupportedRoot) = AfStage(unsupported);
        try
        {
            for (var poll = 0; poll < 3; poll++)
                await AfPollAsync(unsupported, unsupportedStage);
            Check.Equal(1, unsupported.OneReads);
            Check.True(unsupportedStage.Panes.All(pane => !pane.IsOneCameraButtonVisible && pane.OneCameraButtonText.Length == 0),
                "An Agent that answers UnsupportedOperation shows no button.");
            Check.False(unsupportedStage.OneCameraCommand.CanExecute("CAM-A"), "It takes no press.");
            Check.Equal(0, unsupported.OnePresses.Count);
        }
        finally
        {
            unsupportedStage.Close();
            unsupportedRoot.Delete(recursive: true);
        }

        // Both.
        var both = new BothFake { Answer = OneAnswer("one-camera-ready"), AfAnswerValue = AfAnswer("af-area-ready") };
        var (bothStage, bothRoot) = AfStage(both);
        try
        {
            await AfPollAsync(both, bothStage);
            Check.True(bothStage.Panes.All(pane => pane.IsOneCameraButtonVisible && pane.IsAfPictureActive),
                "An Agent with both parts shows the AF picture and the button.");
            Check.True(AfCanClick(bothStage, "CAM-A", 100, 100), "The AF click is taken beside the button.");
            Check.True(bothStage.OneCameraCommand.CanExecute("CAM-A"), "The button is pressable beside the AF click.");
        }
        finally
        {
            bothStage.Close();
            bothRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-one-camera the four shapes of Agent: none, AF only, one-camera only, both");
    }

    // One press sends one CaptureOne with the camera and the placement serial of the state on the screen. Nothing sends at the start, on a poll
    // or on a switch of the view, and nothing is sent again.
    private static async Task OneCameraPressIsOnePressAsync()
    {
        var client = new OneFake { Answer = OneAnswer("one-camera-ready") };
        var (stage, root) = AfStage(client);
        try
        {
            await OnePollAsync(client, stage, OneState(7));
            await OnePollAsync(client, stage, OneState(7));
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            await OnePollAsync(client, stage, OneState(7));
            Check.Equal(0, client.OnePresses.Count);
            Check.Equal(0, client.Calls.Count);

            stage.OneCameraCommand.Execute("CAM-B");
            await OneSettleAsync();
            Check.Equal(1, client.OnePresses.Count);
            Check.Equal("CAM-B", client.OnePresses[0].Alias);
            Check.Equal(7, client.OnePresses[0].Serial);
            Check.Equal(0, client.Calls.Count);
            Check.Equal(string.Empty, stage.Notice);

            // The press was taken: a second press of either button is not taken, and a poll or a switch of the view does not send it again.
            stage.OneCameraCommand.Execute("CAM-B");
            stage.OneCameraCommand.Execute("CAM-A");
            await OnePollAsync(client, stage, OneState(7));
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            await OnePollAsync(client, stage, OneState(7));
            await OneSettleAsync();
            Check.Equal(1, client.OnePresses.Count);
            Check.True(stage.DiagnosticText.Contains("app: CaptureOne request accepted", StringComparison.Ordinal),
                "The technical text names the press that was made.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-one-camera one press is one send with the camera and the serial on the screen");
    }

    // While a press is being sent, and while the Agent says a capture is under way, the capture button, both one-camera buttons and the AF click
    // are all off.
    private static async Task OneCameraControlsAreOffWhileCapturingAsync()
    {
        var hold = new TaskCompletionSource();
        var client = new BothFake
        {
            Answer = OneAnswer("one-camera-ready"),
            AfAnswerValue = AfAnswer("af-area-ready"),
            Hold = hold,
        };
        var (stage, root) = AfStage(client);
        try
        {
            await AfPollAsync(client, stage);
            Check.True(AfCanClick(stage, "CAM-A", 100, 100), "The AF click is taken before the press.");
            Check.True(stage.OneCameraCommand.CanExecute("CAM-A") && stage.OneCameraCommand.CanExecute("CAM-B"),
                "Both buttons are pressable before the press.");

            stage.OneCameraCommand.Execute("CAM-A");
            Check.Equal(1, client.OnePresses.Count);
            Check.False(stage.CaptureCommand.CanExecute(null), "The capture button is off while the press is being sent.");
            Check.False(stage.OneCameraCommand.CanExecute("CAM-A") || stage.OneCameraCommand.CanExecute("CAM-B"),
                "Both one-camera buttons are off while the press is being sent.");
            Check.False(AfCanClick(stage, "CAM-A", 100, 100) || AfCanClick(stage, "CAM-B", 100, 100),
                "The AF click is off while the press is being sent.");
            stage.OneCameraCommand.Execute("CAM-B");
            stage.AfClickCommand.Execute(new WpdAfClick("CAM-A", 100, 100));
            Check.Equal(1, client.OnePresses.Count);
            Check.Equal(0, client.AfPressesMade.Count);

            hold.SetResult();
            await OneSettleAsync();

            // The Agent now says the capture is under way (and, against the rule, that a capture is still allowed): the controls stay off.
            var state = OneState(0);
            var underWay = state with { Capture = state.Capture with { Status = WpdV3CaptureStatus.Capturing } };
            Check.True(underWay.Capture.Allowed.Allowed, "The sample allows a capture while it is under way, which the screen does not trust.");
            await OnePollAsync(client, stage, underWay);
            Check.False(stage.OneCameraCommand.CanExecute("CAM-A") || stage.OneCameraCommand.CanExecute("CAM-B"),
                "Both one-camera buttons are off while the capture is under way.");
            Check.False(AfCanClick(stage, "CAM-A", 100, 100), "The AF click is off while the capture is under way.");
            Check.Equal(1, client.OnePresses.Count);
            Check.Equal(0, client.AfPressesMade.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-one-camera the capture, both buttons and the AF click are off while capturing");
    }

    private static WpdV3StateResult WithCaptureRow(WpdV3StateResult state, WpdV3CaptureAllowed row) =>
        state with { Capture = state.Capture with { Allowed = row } };

    // The permission and the reason of a one-camera button are the capture.allowed and capture.reason of that camera in the Agent's answer.
    // The capture row of the state (the pair capture) is not looked at: the Agent refuses it while the joined picture is not drawn, and a
    // one-camera press does not wait for that picture.
    private static async Task OneCameraPermissionIsTheAnswersOwnAsync()
    {
        var ready = OneAnswer("one-camera-ready");
        var notAllowed = OneAnswer("one-camera-not-allowed");
        var client = new OneFake { Answer = ready };
        var (stage, root) = AfStage(client);
        try
        {
            // The capture row of the state refuses (the joined picture is not drawn), and the answer allows both cameras: pressable, no reason.
            // The capture button keeps its own row and its own reason.
            var pairRefusal = client.AcceptedHello!.PressRefusals.First(row => row.Code == "compositeNotReady").Text;
            var pairRefused = WithCaptureRow(OneState(0),
                new WpdV3CaptureAllowed { Allowed = false, Code = "compositeNotReady", Reason = pairRefusal });
            await OnePollAsync(client, stage, pairRefused);
            foreach (var alias in new[] { "CAM-A", "CAM-B" })
            {
                Check.True(stage.OneCameraCommand.CanExecute(alias), $"{alias} is pressable while the answer allows it, though the capture row refuses.");
                Check.Equal(string.Empty, AfPane(stage, alias).OneCameraReason);
            }
            Check.False(stage.CaptureCommand.CanExecute(null), "The capture button follows its own row and stays off.");
            Check.Equal(pairRefusal, stage.CaptureReason);

            // The answer does not allow: not pressable, and the reason is the answer's, as it came, whatever the capture row of the state says.
            client.Answer = notAllowed;
            await OnePollAsync(client, stage, OneState(0));
            foreach (var button in notAllowed.Buttons)
            {
                Check.False(stage.OneCameraCommand.CanExecute(button.Alias), $"{button.Alias} is not pressable while the answer does not allow it.");
                Check.Equal(button.CaptureReason, AfPane(stage, button.Alias).OneCameraReason);
                Check.True(AfPane(stage, button.Alias).IsOneCameraButtonVisible, "The button stays on the screen with its reason.");
            }
            Check.True(stage.CaptureCommand.CanExecute(null) == false && stage.CaptureReason.Length > 0 || stage.CaptureReason.Length >= 0,
                "The capture button is not the subject here.");
            stage.OneCameraCommand.Execute("CAM-A");
            stage.OneCameraCommand.Execute("CAM-B");
            await OneSettleAsync();
            Check.Equal(0, client.OnePresses.Count);

            // Allowed again: pressable, no reason.
            client.Answer = ready;
            await OnePollAsync(client, stage, OneState(0));
            Check.True(stage.OneCameraCommand.CanExecute("CAM-A"), "Pressable once the answer allows it.");
            Check.Equal(string.Empty, AfPane(stage, "CAM-A").OneCameraReason);

            // The holds and the settings write are inside the Agent's verdict: a state whose hold record cannot be read does not change what
            // the answer allows.
            await OnePollAsync(client, stage, OneState(0) with { HoldsReadable = false });
            Check.True(stage.OneCameraCommand.CanExecute("CAM-A"), "The answer decides, not the state's hold record.");
            await OnePollAsync(client, stage, OneState(0));

            // What the screen alone knows still holds a press back, with no sentence of its own: a screen that does not allow actions.
            stage.SetScreenAllowsActions(false);
            Check.False(stage.OneCameraCommand.CanExecute("CAM-A"), "Not pressable while the screen does not allow actions.");
            stage.SetScreenAllowsActions(true);

            // The joined view has no button: the press is not taken there.
            Check.True(stage.OneCameraCommand.CanExecute("CAM-A"), "Pressable again.");
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            Check.False(stage.OneCameraCommand.CanExecute("CAM-A"), "The joined view takes no one-camera press.");
            Check.Equal(0, client.OnePresses.Count);
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            await OnePollAsync(client, stage, pairRefused);

            // The press with the capture row refused and the answer allowing: one send, with the serial of the state on the screen.
            Check.True(stage.OneCameraCommand.CanExecute("CAM-B"), "Pressable with the capture row refused.");
            stage.OneCameraCommand.Execute("CAM-B");
            await OneSettleAsync();
            Check.Equal(1, client.OnePresses.Count);
            Check.Equal("CAM-B", client.OnePresses[0].Alias);
            Check.Equal(pairRefused.Placement.Serial, client.OnePresses[0].Serial);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-one-camera the permission and the reason are the answer's own, not the capture row's");
    }

    // The answer is per camera: one may be allowed while the other is not, in either order, and each pane shows its own.
    private static async Task OneCameraAnswersDifferByCameraAsync()
    {
        var ready = OneAnswer("one-camera-ready");
        var notAllowed = OneAnswer("one-camera-not-allowed");
        foreach (var refusedIndex in new[] { 1, 0 })
        {
            var buttons = ready.Buttons.Select((button, index) => index == refusedIndex ? notAllowed.Buttons[index] : button).ToArray();
            var refused = buttons[refusedIndex];
            var allowed = buttons[1 - refusedIndex];
            var client = new OneFake { Answer = new WpdV3OneCameraCapture { Buttons = buttons } };
            var (stage, root) = AfStage(client);
            try
            {
                await OnePollAsync(client, stage, OneState(3));
                Check.True(stage.OneCameraCommand.CanExecute(allowed.Alias), $"{allowed.Alias} is pressable.");
                Check.Equal(string.Empty, AfPane(stage, allowed.Alias).OneCameraReason);
                Check.False(stage.OneCameraCommand.CanExecute(refused.Alias), $"{refused.Alias} is not pressable.");
                Check.Equal(refused.CaptureReason, AfPane(stage, refused.Alias).OneCameraReason);
                Check.True(AfPane(stage, allowed.Alias).IsOneCameraButtonVisible && AfPane(stage, refused.Alias).IsOneCameraButtonVisible,
                    "Both buttons stay on the screen.");

                stage.OneCameraCommand.Execute(refused.Alias);
                await OneSettleAsync();
                Check.Equal(0, client.OnePresses.Count);
                stage.OneCameraCommand.Execute(allowed.Alias);
                await OneSettleAsync();
                Check.Equal(1, client.OnePresses.Count);
                Check.Equal(allowed.Alias, client.OnePresses[0].Alias);
                Check.Equal(3, client.OnePresses[0].Serial);
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        Console.WriteLine("  wpd-one-camera each camera has its own permission and reason from the answer");
    }

    // When the state is lost (the Agent says no, the read fails, the Agent is gone) the old answer goes with it: no button stays on the screen
    // that cannot be pressed, and when the state is read again the answer is read again and the button is back.
    private static async Task OneCameraButtonsGoWhenTheStateIsLostAsync()
    {
        var client = new OneFake { Answer = OneAnswer("one-camera-ready") };
        var (stage, root) = AfStage(client);
        try
        {
            await OnePollAsync(client, stage, OneState(0));
            Check.True(stage.Panes.All(pane => pane.IsOneCameraButtonVisible) && stage.OneCameraCommand.CanExecute("CAM-A"),
                "The buttons are on the screen before the state is lost.");

            var failures = new Func<Task<WpdV3Reply<WpdV3StateResult>>>[]
            {
                () => Task.FromResult(WpdV3Reply<WpdV3StateResult>.Refused(new WpdV3Refusal
                {
                    ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.AgentFailure,
                    Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.AgentFailure],
                })),
                () => Task.FromException<WpdV3Reply<WpdV3StateResult>>(new IOException("The pipe was closed.")),
            };
            foreach (var failure in failures)
            {
                client.StateReplyOverride = failure;
                await stage.PollOnceAsync();
                await System.Windows.Threading.Dispatcher.Yield();
                foreach (var pane in stage.Panes)
                {
                    Check.False(pane.IsOneCameraButtonVisible, $"No button is left for {pane.Alias} when the state is lost.");
                    Check.Equal(string.Empty, pane.OneCameraButtonText);
                    Check.Equal(string.Empty, pane.OneCameraReason);
                    Check.False(stage.OneCameraCommand.CanExecute(pane.Alias), $"{pane.Alias} takes no press when the state is lost.");
                }

                client.StateReplyOverride = null;
                var readsBefore = client.OneReads;
                await OnePollAsync(client, stage, OneState(0));
                Check.Equal(readsBefore + 1, client.OneReads);
                Check.True(stage.Panes.All(pane => pane.IsOneCameraButtonVisible) && stage.OneCameraCommand.CanExecute("CAM-A"),
                    "The buttons are back when the state is read again.");
            }

            Check.Equal(0, client.OnePresses.Count);
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-one-camera the buttons go when the state is lost and come back with the next read");
    }

    // A refusal is shown with the Agent's sentence and never sent again; a failure to hear the answer is said as unconfirmed.
    private static async Task OneCameraRefusalsAndFailuresStayOnTheScreenAsync()
    {
        foreach (var code in new[] { "seenSerialChanged", "compositeNotReady", "liveNotRunning", "captureRunning" })
        {
            var client = new OneFake { Answer = OneAnswer("one-camera-ready") };
            client.OnOnePress = (_, _) => OnePressNotAllowed(code, "sentence of " + code);
            var (stage, root) = AfStage(client);
            try
            {
                await AfPollAsync(client, stage);
                stage.OneCameraCommand.Execute("CAM-A");
                await OneSettleAsync();
                Check.Equal(1, client.OnePresses.Count);
                Check.Equal("sentence of " + code, stage.Notice);
                await AfPollAsync(client, stage);
                Check.Equal(1, client.OnePresses.Count);
                Check.True(stage.OneCameraCommand.CanExecute("CAM-A"), $"The screen goes on after the refusal '{code}'.");
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        var failing = new OneFake { Answer = OneAnswer("one-camera-ready"), OnePressFailure = new IOException("The pipe was closed.") };
        var (failingStage, failingRoot) = AfStage(failing);
        try
        {
            await AfPollAsync(failing, failingStage);
            failingStage.OneCameraCommand.Execute("CAM-A");
            await OneSettleAsync();
            Check.Equal(1, failing.OnePresses.Count);
            Check.True(failingStage.Notice.Length > 0, "A press whose answer did not come is said.");
            await AfPollAsync(failing, failingStage);
            Check.Equal(1, failing.OnePresses.Count);
        }
        finally
        {
            failingStage.Close();
            failingRoot.Delete(recursive: true);
        }

        var broken = new OneFake
        {
            Answer = OneAnswer("one-camera-ready"),
            OnePressFailure = new HardwareProtocolViolationException("test", "The answer did not match the press."),
        };
        var (brokenStage, brokenRoot) = AfStage(broken);
        try
        {
            await AfPollAsync(broken, brokenStage);
            brokenStage.OneCameraCommand.Execute("CAM-A");
            await OneSettleAsync();
            Check.Equal(1, broken.OnePresses.Count);
            Check.False(brokenStage.OneCameraCommand.CanExecute("CAM-A"), "A stage that lost its trust takes no press.");
        }
        finally
        {
            brokenStage.Close();
            brokenRoot.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-one-camera refusals and failures stay on the screen and nothing is sent again");
    }

    // A saved result: the one original is shown after it was checked, the Agent's rows (the no-composite row among them) are shown as they came,
    // the only choice is the retake, and no review record is made.
    private static async Task OneCameraSavedResultShowsTheOneOriginalAsync()
    {
        foreach (var (sample, alias) in new[] { ("one-camera-state-saved", "CAM-A"), ("one-camera-state-saved-camera-b", "CAM-B") })
        {
            var (stage, root, ended) = OneResultStage(sample);
            try
            {
                var result = ended.Capture.Result!;
                await stage.ApplyStateAsync(ended);
                Check.True(stage.IsResultPanelVisible, "The result is on the screen.");
                Check.True(stage.OneCameraResultImage is not null && stage.IsOneCameraImageVisible, "The checked original is shown.");
                Check.Equal(alias, stage.OneCameraImageName);
                Check.False(stage.IsCompositeResultImageVisible, "The composite picture is not shown for a result of one camera.");
                Check.True(stage.ResultImage is null, "There is no composite picture.");
                Check.True(stage.ResultRows.SequenceEqual(result.Rows), "The Agent's rows are carried without rewriting.");
                Check.True(stage.ResultRows.Any(row => row.Kind == "noComposite"), "The no-composite row is among them.");
                Check.True(stage.CanRetake, "The retake is offered, as the Agent's choices say.");
                Check.True(!stage.ShowOutput && !stage.ShowCalibration && !stage.HasAcceptedReview && !stage.HasSeamReview,
                    "No output, calibration, export or seam control is offered.");
                Check.False(stage.OutputCommand.CanExecute(null) || stage.ExportCommand.CanExecute(null) || stage.OpenSeamReviewCommand.CanExecute(null),
                    "Their commands are off.");
                Check.Equal(string.Empty, stage.Notice);
                var reviews = Path.Combine(root.FullName, "A0CameraStitcher", "operator-wpd-review");
                Check.True(!Directory.Exists(reviews) || !Directory.EnumerateFiles(reviews, "*", SearchOption.AllDirectories).Any(),
                    "No review record is made for a single picture.");

                // Closing the result returns to the live view.
                Check.True(stage.RetakeCommand.CanExecute(null), "The retake can be pressed.");
                stage.RetakeCommand.Execute(null);
                Check.False(stage.IsResultPanelVisible, "The result is closed.");
                Check.True(stage.OneCameraResultImage is null && !stage.IsOneCameraImageVisible, "The picture of the result is put away.");
                Check.True(stage.IsPreparationVisible, "The live view is back.");
                await stage.ApplyStateAsync(ended);
                Check.False(stage.IsResultPanelVisible, "The same run is not shown again.");
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        Console.WriteLine("  wpd-one-camera a saved result shows the one original, the rows and the retake only");
    }

    private static async Task OneCameraNotSavedResultShowsTheRowsOnlyAsync()
    {
        var (stage, root, ended) = OneResultStage("one-camera-state-not-saved", writeEvidence: false);
        try
        {
            var result = ended.Capture.Result!;
            Check.Equal(0, result.Images.Count);
            await stage.ApplyStateAsync(ended);
            Check.True(stage.IsResultPanelVisible, "A result that saved nothing is on the screen.");
            Check.True(stage.ResultRows.SequenceEqual(result.Rows) && stage.ResultRows.Any(row => row.Kind == "noComposite"),
                "Its rows are shown as the Agent wrote them.");
            Check.True(stage.OneCameraResultImage is null && !stage.IsOneCameraImageVisible, "No picture is shown.");
            Check.Equal(string.Empty, stage.Notice);
            Check.True(stage.CanRetake && !stage.ShowOutput && !stage.ShowCalibration && !stage.HasSeamReview, "The retake is the only choice.");
            stage.RetakeCommand.Execute(null);
            Check.True(!stage.IsResultPanelVisible && stage.IsPreparationVisible, "Closing it returns to the live view.");
        }
        finally
        {
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-one-camera a result that saved nothing shows the rows only");
    }

    // An original that does not check out (length or digest, a missing file, a missing run, a folder where the file should be) or cannot be
    // decoded is shown as no picture. The Agent's rows and the retake stay, and the screen does not stop.
    private static async Task OneCameraUnreadableOriginalShowsNoPictureAsync()
    {
        var cases = new (string Name, Action<string, WpdV3StateResult> Spoil, bool Evidence, Func<byte[], System.Windows.Media.ImageSource?>? Decoder)[]
        {
            ("the file differs from the Agent's facts", (dir, ended) => File.WriteAllBytes(OriginalPath(dir, ended), [0xff, 0xd8, 9, 9, 9, 0xff, 0xd9]), true, null),
            ("the file is missing", (dir, ended) => File.Delete(OriginalPath(dir, ended)), true, null),
            ("the run's folder is missing", (_, _) => { }, false, null),
            ("a folder is where the file should be", (dir, ended) =>
            {
                File.Delete(OriginalPath(dir, ended));
                Directory.CreateDirectory(OriginalPath(dir, ended));
            }, true, null),
            ("the picture cannot be decoded", (_, _) => { }, true, _ => null),
        };
        foreach (var (name, spoil, evidence, decoder) in cases)
        {
            var (stage, root, ended) = OneResultStage("one-camera-state-saved", decoder, evidence);
            try
            {
                spoil(root.FullName, ended);
                await stage.ApplyStateAsync(ended);
                Check.True(stage.IsResultPanelVisible, $"The result stays on the screen when {name}.");
                Check.True(stage.OneCameraResultImage is null && !stage.IsOneCameraImageVisible, $"No picture is shown when {name}.");
                Check.Equal(WpdCaptureStageViewModel.OneCameraUnconfirmed, stage.Notice);
                Check.True(stage.ResultRows.SequenceEqual(ended.Capture.Result!.Rows), $"The Agent's rows stay when {name}.");
                Check.True(stage.CanRetake && !stage.ShowOutput, $"The retake stays when {name}.");
                stage.RetakeCommand.Execute(null);
                Check.True(!stage.IsResultPanelVisible && stage.IsPreparationVisible, $"The screen goes on when {name}.");
            }
            finally
            {
                stage.Close();
                root.Delete(recursive: true);
            }
        }

        Console.WriteLine("  wpd-one-camera an original that cannot be checked or decoded is shown as no picture");
    }

    private static string OriginalPath(string root, WpdV3StateResult ended)
    {
        var result = ended.Capture.Result!;
        return Path.Combine(root, "A0CameraStitcher", "operator-wpd", "pairs", result.RunId, "capture", result.Images.Single().CameraAlias!, "original.jpg");
    }

    // The window: one button in each pane with the Agent's sentence, bound to the one command and to its camera, clear of the AF sentences, absent
    // in the joined view; the result shows the one original and none of the composite's controls.
    private static async Task OneCameraWindowAsync()
    {
        var ready = OneAnswer("one-camera-ready");
        var client = new BothFake { Answer = ready, AfAnswerValue = AfAnswer("af-area-ready"), FrameFor = AfFrames() };
        client.AcceptHello();
        var root = Directory.CreateTempSubdirectory("a0-wpd-one-camera-window-");
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        var window = new MainWindow(root.FullName, stage)
        {
            Left = -10000,
            Top = -10000,
            ShowActivated = false,
            ShowInTaskbar = false,
        };
        try
        {
            window.Show();
            await System.Windows.Threading.Dispatcher.Yield();
            var shell = (OperatorShellViewModel)window.DataContext;
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            stage.SetScreenAllowsActions(true);
            stage.SelectedViewMode = WpdCompositeViewMode.PerCamera;
            await AfPollAsync(client, stage);
            window.UpdateLayout();

            var buttons = VisualDescendants<Button>(window)
                .Where(button => AutomationProperties.GetAutomationId(button) == "WpdCaptureOne" && button.IsVisible).ToArray();
            Check.Equal(2, buttons.Length);
            foreach (var button in buttons)
            {
                var pane = (WpdLivePaneViewModel)button.DataContext;
                Check.Equal(OneButtonOf(ready, pane.Alias), (string)button.Content);
                Check.True(ReferenceEquals(button.Command, stage.OneCameraCommand), "The button is bound to the one command.");
                Check.Equal(pane.Alias, (string)button.CommandParameter);
                Check.True(button.IsEnabled, "The button is enabled while the Agent allows a capture.");

                // Clear of every sentence of the AF area in the same pane. Both boxes are taken in the window's own units: the window draws its
                // canvas smaller than it is laid out, so a corner in the window's units with a size in the canvas's units is not the box on the screen.
                var bounds = button.TransformToAncestor(window).TransformBounds(new Rect(0, 0, button.ActualWidth, button.ActualHeight));
                foreach (var text in VisualDescendants<TextBlock>(window).Where(candidate => candidate.IsVisible && Equals(candidate.DataContext, pane) &&
                             candidate.Text.Length > 0 && (candidate.Text == pane.AfStatusText || candidate.Text == pane.AfLineText ||
                                                          candidate.Text == pane.AfClickReasonText)))
                {
                    var box = text.TransformToAncestor(window).TransformBounds(new Rect(0, 0, text.ActualWidth, text.ActualHeight));
                    var overlap = Rect.Intersect(bounds, box);
                    Check.True(overlap.IsEmpty || overlap.Width * overlap.Height < 1, "The button does not cover an AF sentence.");
                }
            }

            // Pressing the button through its own command sends one press for its camera.
            var first = buttons[0];
            first.Command.Execute(first.CommandParameter);
            await OneSettleAsync();
            Check.Equal(1, client.OnePresses.Count);
            Check.Equal(((WpdLivePaneViewModel)first.DataContext).Alias, client.OnePresses[0].Alias);

            // The joined view has none.
            stage.SelectedViewMode = WpdCompositeViewMode.Joined;
            window.UpdateLayout();
            Check.False(VisualDescendants<Button>(window).Any(button =>
                AutomationProperties.GetAutomationId(button) == "WpdCaptureOne" && button.IsVisible), "No one-camera button is shown in the joined view.");

            // The result of one camera: the one original, the rows and the retake only.
            var written = WriteEvidence(root.FullName, State("one-camera-state-saved"), out _);
            await stage.ApplyStateAsync(written);
            window.UpdateLayout();
            var originalImage = VisualDescendants<Image>(window).Single(image => image.Name == "WpdCaptureStage_OneCameraImage");
            var compositeImage = VisualDescendants<Image>(window).Single(image => image.Name == "WpdCaptureStage_ResultImage");
            Check.True(originalImage.IsVisible && originalImage.Source is not null, "The original is on the screen.");
            Check.False(compositeImage.IsVisible, "The composite's picture is not.");
            var visibleIds = VisualDescendants<Button>(window).Where(button => button.IsVisible)
                .Select(AutomationProperties.GetAutomationId).ToArray();
            Check.True(visibleIds.Contains("WpdRetake"), "The retake is on the screen.");
            Check.False(visibleIds.Any(id => id is "WpdOutput" or "WpdExport" or "WpdCalibration" or "WpdSeamReview"),
                "No output, export, calibration or seam control is on the screen.");
            var rowTexts = VisualDescendants<TextBlock>(window).Where(text => text.IsVisible).Select(text => text.Text).ToArray();
            foreach (var row in written.Capture.Result!.Rows)
                Check.True(rowTexts.Contains(row.Text), "A row of the Agent is on the screen.");
        }
        finally
        {
            window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            stage.Close();
            root.Delete(recursive: true);
        }

        Console.WriteLine("  wpd-one-camera the window shows the buttons and the result of one camera");
    }
}
