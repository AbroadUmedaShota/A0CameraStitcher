using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.Controls;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The camera settings panel of the setup screen (#416). The panel shows the Agent's answer and turns a person's press into a
// press that names a camera, an item, a place in the Agent's list and a serial. Written against the Agent's own samples
// (fixtures/wpd-camera-agent-v3/camera-settings-*); every sentence compared below is read from them, none is typed here.
internal static partial class WpdCaptureStageContracts
{
    private static WpdV3CameraSettings Settings(string name) => WpdCameraAgentProtocolV3Codec
        .DeserializeCameraSettingsResponse(Fixture(name), "wd-0901", ["CAM-A", "CAM-B"]).Value!;

    private static WpdV3CameraSettings WithCell(WpdV3CameraSettings state, WpdV3CameraSettingsRowItem item, string alias,
        Func<WpdV3CameraSettingsCell, WpdV3CameraSettingsCell> change) =>
        state with
        {
            Panel = state.Panel! with
            {
                Rows = state.Panel.Rows.Select(row => row.Item != item ? row : row with
                {
                    Cameras = row.Cameras.Select(cell => cell.Alias == alias ? change(cell) : cell).ToArray(),
                }).ToArray(),
            },
        };

    // The Agent after the panel was closed: no panel, and only the open button offered.
    private static WpdV3CameraSettings PanelClosed(WpdV3CameraSettings opened) => opened with
    {
        Panel = null,
        View = null,
        Controls = opened.Controls.Select(button => button with
        {
            State = new WpdV3ControlState
            {
                Shown = button.Control == WpdV3CameraSettingsControl.OpenPanel,
                Enabled = button.Control == WpdV3CameraSettingsControl.OpenPanel,
            },
        }).ToArray(),
    };

    private static WpdV3Refusal SettingsRefusal(string code, string text) => new()
    {
        ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
        Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed],
        Code = code,
        Text = text,
    };

    private sealed class FakeSettingsHost : IWpdCameraSettingsPanelHost
    {
        public bool CanPress { get; set; } = true;
        public List<Func<WpdV3CameraSettingsPress?>> Pending { get; } = [];

        public Task PressAsync(Func<WpdV3CameraSettingsPress?> make)
        {
            Pending.Add(make);
            return Task.CompletedTask;
        }
    }

    // Which part of the confirmation has been in view: all of it has to be, and a jump that leaves a gap does not count.
    private static void CameraSettingsViewportTracker()
    {
        var tracker = new ViewportCoverageTracker();
        tracker.Observe(100, 0, 40);
        tracker.Observe(100, 30, 70);
        Check.False(tracker.Seen, "Two thirds of the block in view is not all of it.");
        tracker.Observe(100, 60, 100);
        Check.True(tracker.Seen, "The block was in view from its top to its bottom.");
        tracker.Observe(100, 0, 10);
        Check.True(tracker.Seen, "Once seen, scrolling back does not take it away.");
        tracker.Observe(120, 0, 30);
        Check.False(tracker.Seen, "A block of another height starts the count again.");

        tracker.Reset();
        tracker.Observe(100, 0, 30);
        tracker.Observe(100, 70, 100);
        Check.False(tracker.Seen, "Having seen the top and the bottom is not having seen what lies between.");
        tracker.Observe(100, 30, 70);
        tracker.Observe(100, 0, 30);
        Check.True(tracker.Seen, "Scrolling back through the gap completes the count.");

        tracker.Reset();
        tracker.Observe(100, 0.5, 99.5);
        Check.True(tracker.Seen, "A block that fits the viewport is seen at once, within a pixel.");
        tracker.Observe(0, 0, 10);
        Check.False(tracker.Seen, "An empty block is never seen.");
        tracker.Reset();
        tracker.Observe(100, -50, 0);
        tracker.Observe(100, 100, 150);
        Check.False(tracker.Seen, "A block that is outside the viewport is not seen.");
    }

    private static async Task CameraSettingsPanelModelAsync()
    {
        var host = new FakeSettingsHost();
        var panel = new WpdCameraSettingsPanelViewModel(host);
        Check.False(panel.IsAvailable, "Nothing is shown before the Agent answered.");
        Check.True(panel.WantsRead, "The first read is still to be made.");
        Check.True(panel.Buttons.All(button => !button.IsShown), "No button is shown before the Agent answered.");

        var refusalReply = WpdV3Reply<WpdV3CameraSettings>.Refused(new WpdV3Refusal
        {
            ResultCode = WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
            Detail = WpdCameraAgentProtocolV3.RefusalDetails[WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation],
        });
        panel.ApplyRead(refusalReply);
        Check.False(panel.IsAvailable || panel.WantsRead, "An Agent without the settings screen shows nothing and is not asked again.");

        panel = new WpdCameraSettingsPanelViewModel(host);
        var opened = Settings("camera-settings-panel-opened");
        panel.ApplyRead(WpdV3Reply<WpdV3CameraSettings>.Accepted(opened));
        Check.True(panel.IsAvailable && panel.IsPanelOpen, "An answer with a panel shows it.");
        Check.Equal(opened.Panel!.Headers.Count, panel.Headers.Count);
        Check.True(panel.Headers.SequenceEqual(opened.Panel.Headers), "The column heads are the Agent's.");
        Check.Equal(opened.Panel.Title, panel.PanelTitle);
        Check.Equal(opened.Panel.Summary, panel.Summary);
        Check.Equal(opened.Offer, panel.Offer);
        Check.Equal(opened.Notice, panel.Notice);
        Check.Equal(opened.StopNotice, panel.StopNotice);
        Check.False(panel.HasStopNotice, "A line without a stop sentence shows none.");
        Check.Equal(7, panel.Rows.Count);
        foreach (var (row, agentRow) in panel.Rows.Zip(opened.Panel.Rows))
        {
            Check.Equal(agentRow.Label, row.Label);
            Check.Equal(agentRow.Difference, row.Difference);
            Check.Equal(agentRow.SameAsA is not null, row.HasSameAsA);
            Check.Equal(agentRow.SameAsA?.Label ?? string.Empty, row.SameAsALabel);
            foreach (var (cell, agentCell) in row.Cells.Zip(agentRow.Cameras))
            {
                Check.Equal(agentCell.Alias, cell.Alias);
                Check.Equal(agentCell.Value, cell.Value);
                Check.Equal(agentCell.Note, cell.Note);
                Check.Equal(agentCell.Pick is null, cell.IsReadOnly);
                Check.True(cell.Entries.SequenceEqual(agentCell.Entries), "The drop-down's list is the Agent's.");
                Check.Equal(agentCell.Selected ?? -1, cell.SelectedIndex);
            }
        }

        foreach (var agentButton in opened.Controls)
        {
            var button = panel.Buttons[(int)agentButton.Control];
            Check.Equal(agentButton.Control, button.Control);
            Check.Equal(agentButton.Label, button.Label);
            Check.Equal(agentButton.State.Shown, button.IsShown);
            Check.Equal(agentButton.State.Shown && agentButton.State.Enabled, button.Command.CanExecute(null));
        }

        // The panel opened while the capture is held: the line and the stop sentence are the Agent's two fields, both shown.
        var held = Settings("camera-settings-panel-opened-held");
        panel.ApplyRead(WpdV3Reply<WpdV3CameraSettings>.Accepted(held));
        Check.Equal(held.Notice, panel.Notice);
        Check.Equal(held.StopNotice, panel.StopNotice);
        Check.True(panel.HasStopNotice && panel.CaptureHeld, "A stop sentence is shown when the Agent gives one.");
        panel.ApplyRead(WpdV3Reply<WpdV3CameraSettings>.Accepted(opened));
        Check.False(panel.HasStopNotice, "The stop sentence goes with the line that had it.");

        host.CanPress = false;
        panel.NotifyHostChanged();
        Check.True(panel.Buttons.All(button => !button.Command.CanExecute(null)), "While the stage cannot take a press, no button can be pressed.");
        host.CanPress = true;
        panel.NotifyHostChanged();

        // A press carries what the Agent needs to find the screen again and nothing else: no value of a setting.
        await panel.CommandOf(WpdV3CameraSettingsControl.Reread).ExecuteAsync(null);
        Check.Equal(1, host.Pending.Count);
        var reread = host.Pending[0]()!;
        Check.Equal(WpdV3CameraSettingsAction.Reread, reread.Action);
        Check.True(reread.CameraAlias is null && reread.Item is null && reread.Entry is null &&
            reread.SeenPanelSerial is null && reread.SeenViewSerial is null, "A reread names nothing.");

        var cellB = panel.Rows[2].RightCell!;
        cellB.SelectedIndex = 3;
        await cellB.PendingPick;
        Check.Equal(2, host.Pending.Count);
        var pick = host.Pending[1]()!;
        Check.Equal(WpdV3CameraSettingsAction.Pick, pick.Action);
        Check.Equal("CAM-B", pick.CameraAlias!);
        Check.Equal(WpdV3CameraSettingsItem.Iso, pick.Item!.Value);
        Check.Equal(3, pick.Entry!.Value);
        Check.Equal(opened.Panel.Serial, pick.SeenPanelSerial!.Value);
        Check.True(pick.SeenViewSerial is null, "A pick names the panel, not a confirmation.");

        await ((AsyncRelayCommand)panel.Rows[3].SameAsACommand).ExecuteAsync(null);
        Check.Equal(3, host.Pending.Count);
        var same = host.Pending[2]()!;
        Check.Equal(WpdV3CameraSettingsAction.PickSameAsA, same.Action);
        Check.Equal(WpdV3CameraSettingsItem.ShutterSpeed, same.Item!.Value);
        Check.Equal(opened.Panel.Serial, same.SeenPanelSerial!.Value);
        Check.True(same.CameraAlias is null && same.Entry is null, "Same as A names the item only.");

        // A press made against the panel on the screen is not sent once the panel was read again with another serial.
        panel.ApplyRead(WpdV3Reply<WpdV3CameraSettings>.Accepted(Settings("camera-settings-written-match")));
        Check.True(host.Pending[1]() is null, "A pick of an old panel is dropped.");
        Check.True(host.Pending[2]() is null, "A same-as-A of an old panel is dropped.");

        // The same list read again is the same list: a drop-down that is given a new list forgets its selection.
        panel.ApplyRead(WpdV3Reply<WpdV3CameraSettings>.Accepted(Settings("camera-settings-picked")));
        var kept = panel.Rows[2].RightCell!.Entries;
        panel.ApplyRead(WpdV3Reply<WpdV3CameraSettings>.Accepted(Settings("camera-settings-picked")));
        Check.True(ReferenceEquals(kept, panel.Rows[2].RightCell!.Entries), "An unchanged list is not replaced.");

        // A value that cannot be chosen again is not sent, and the drop-down returns to the Agent's number.
        var unreadable = WithCell(Settings("camera-settings-panel-opened"), WpdV3CameraSettingsRowItem.WhiteBalance, "CAM-A",
            cell => cell with
            {
                Selected = 1,
                Entries = cell.Entries.Select((entry, index) => index == 0 ? entry with { Pickable = false } : entry).ToArray(),
            });
        panel.ApplyRead(WpdV3Reply<WpdV3CameraSettings>.Accepted(unreadable));
        var whiteBalance = panel.Rows[5].LeftCell!;
        var before = host.Pending.Count;
        whiteBalance.SelectedIndex = 0;
        await whiteBalance.PendingPick;
        Check.Equal(before, host.Pending.Count);
        Check.Equal(1, whiteBalance.SelectedIndex);

        // The confirmation is pressed only after all of it was in view, and only for the confirmation that was on the screen.
        var confirming = Settings("camera-settings-confirming");
        panel.ApplyRead(WpdV3Reply<WpdV3CameraSettings>.Accepted(confirming));
        var confirm = panel.CommandOf(WpdV3CameraSettingsControl.ConfirmWrite);
        var discard = panel.CommandOf(WpdV3CameraSettingsControl.DiscardPlan);
        Check.True(panel.HasView && panel.ViewSerial == confirming.View!.Serial, "The confirmation is on the screen.");
        Check.True(panel.ViewLines.SequenceEqual(confirming.View!.Lines), "The lines of the confirmation are the Agent's.");
        Check.False(confirm.CanExecute(null), "The confirmation was not in view yet.");
        Check.True(discard.CanExecute(null), "Dropping the plan needs no more than the Agent's flag.");
        panel.ConfirmationSeen = true;
        Check.True(confirm.CanExecute(null), "The whole confirmation was in view.");
        await confirm.ExecuteAsync(null);
        var confirmPress = host.Pending[^1]()!;
        Check.Equal(WpdV3CameraSettingsAction.ConfirmWrite, confirmPress.Action);
        Check.Equal(confirming.View.Serial, confirmPress.SeenViewSerial!.Value);
        Check.True(confirmPress.SeenPanelSerial is null && confirmPress.Item is null && confirmPress.Entry is null &&
            confirmPress.CameraAlias is null, "The confirmation press names the view only.");

        var newer = confirming with { View = confirming.View with { Serial = confirming.View.Serial + 2 } };
        panel.ApplyRead(WpdV3Reply<WpdV3CameraSettings>.Accepted(newer));
        Check.True(host.Pending[^1]() is null, "A confirmation press of a view that was replaced is dropped.");
        Check.False(panel.ConfirmationSeen, "A new confirmation has to be seen again.");
        Check.False(confirm.CanExecute(null), "A new confirmation cannot be confirmed before it was in view.");
        Check.False(panel.CommandOf(WpdV3CameraSettingsControl.PlanPicks).CanExecute(null),
            "The Agent's flag decides: the plan button is off while the confirmation stands.");

        // The screen cannot be left while the panel is open or the Agent works; the reason is the Agent's own line.
        Check.True(panel.HoldsScreen && panel.HoldReason == confirming.Offer, "An open panel holds the screen, and says why in the Agent's words.");
        var closed = PanelClosed(opened);
        panel.ApplyRead(WpdV3Reply<WpdV3CameraSettings>.Accepted(closed));
        Check.False(panel.HoldsScreen, "With the panel closed and the Agent idle, the screen is free.");
        Check.Equal(string.Empty, panel.HoldReason);
        Check.True(panel.IsAvailable && !panel.IsPanelOpen && panel.Rows.Count == 0, "A closed panel still offers the open button.");
        Check.True(panel.Buttons[(int)WpdV3CameraSettingsControl.OpenPanel].IsShown, "The open button is the Agent's.");
        var busy = closed with { Step = WpdV3CameraSettingsStep.Writing, Busy = true };
        panel.ApplyRead(WpdV3Reply<WpdV3CameraSettings>.Accepted(busy));
        Check.True(panel.Busy && panel.HoldsScreen && panel.HoldReason == busy.Offer, "A read or a write in progress holds the screen.");

        panel.Reset();
        Check.False(panel.IsAvailable || panel.HoldsScreen, "After a read that failed nothing is shown and nothing is held.");
        Check.True(panel.WantsRead, "A failed read is not an Agent without the screen.");

        // The panel owns no sentence: the source of the view model has no Japanese text.
        var source = File.ReadAllText(RepositoryFile("src", "m3", "OperatorShell", "ViewModels", "WpdCameraSettingsPanelViewModel.cs"));
        Check.False(source.Any(character => character >= '　'), "The panel view model carries no sentence of its own.");
    }

    private static T Named<T>(DependencyObject root, string name) where T : FrameworkElement =>
        VisualDescendants<T>(root).Single(element => element.Name == name);

    private static ScrollViewer NearestScroll(DependencyObject element)
    {
        for (var parent = VisualTreeHelper.GetParent(element); parent is not null; parent = VisualTreeHelper.GetParent(parent))
        {
            if (parent is ScrollViewer scroll)
                return scroll;
        }

        throw new InvalidOperationException("The element is not inside a scroll viewer.");
    }

    private static string RepositoryFile(params string[] parts)
    {
        for (var directory = new DirectoryInfo(AppContext.BaseDirectory); directory is not null; directory = directory.Parent)
        {
            var candidate = Path.Combine([directory.FullName, .. parts]);
            if (File.Exists(candidate))
                return candidate;
        }

        throw new FileNotFoundException(Path.Combine(parts));
    }

    private static async Task CameraSettingsWindowAsync()
    {
        // An Agent without the settings screen: the section and the buttons are not drawn, and the old screen works as before.
        var plain = await SettingsRig.StartAsync(settings: null);
        try
        {
            await plain.OpenSettingsAsync();
            Check.False(plain.Stage.SettingsPanel.IsAvailable, "An Agent that refuses the read has no panel.");
            plain.Window.UpdateLayout();
            Check.True(VisualDescendants<Button>(plain.Window).All(button =>
                !AutomationProperties.GetAutomationId(button).StartsWith("WpdSettings", StringComparison.Ordinal) || !button.IsVisible),
                "No settings button is shown for an Agent without the screen.");
            Check.True(plain.Stage.CloseSettingsCommand.CanExecute(null), "The setup screen can be left as before.");
            Check.Equal(string.Empty, plain.Stage.ReturnToPreparationReason);
        }
        finally
        {
            await plain.DisposeAsync();
        }

        var opened = Settings("camera-settings-panel-opened");
        var rig = await SettingsRig.StartAsync(opened);
        try
        {
            var window = rig.Window;
            var stage = rig.Stage;
            var client = rig.Client;
            var panel = stage.SettingsPanel;
            await rig.OpenSettingsAsync();
            Check.True(panel.IsAvailable && panel.IsPanelOpen, "The Agent's panel is shown.");
            window.UpdateLayout();

            // The buttons: the Agent's names, shown when the Agent shows them, pressable when it also enables them.
            foreach (var agentButton in opened.Controls)
            {
                var id = "WpdSettings" + agentButton.Control;
                var button = Shown(window, id);
                Check.Equal(agentButton.State.Shown, button is not null);
                if (button is null)
                    continue;
                Check.Equal(agentButton.Label, button.Content?.ToString() ?? string.Empty);
                Check.Equal(agentButton.State.Enabled, button.IsEnabled);
            }

            // The setup screen cannot be left while the panel is open, and the reason is the Agent's line.
            Check.False(stage.CloseSettingsCommand.CanExecute(null), "The panel holds the screen.");
            Check.Equal(opened.Offer, stage.ReturnToPreparationReason);
            var reason = Named<TextBlock>(window, "WpdCaptureStage_ReturnReason");
            Check.True(reason.IsVisible && reason.Text == opened.Offer, "The reason is shown under the button.");
            var offer = VisualDescendants<TextBlock>(window).Where(text => text.IsVisible && text.Text == opened.Offer).ToArray();
            Check.True(offer.Length >= 1, "The Agent's line above the buttons is shown.");

            // The table: ten drop-downs with the Agent's lists and numbers, and the names the Agent's words make.
            var combos = VisualDescendants<ComboBox>(window).Where(combo => combo.IsVisible &&
                combo.DataContext is WpdCameraSettingsCellViewModel).ToArray();
            Check.Equal(10, combos.Length);
            foreach (var dropDown in combos)
            {
                var cell = (WpdCameraSettingsCellViewModel)dropDown.DataContext;
                Check.Equal(cell.Entries.Count, dropDown.Items.Count);
                Check.Equal(cell.SelectedIndex, dropDown.SelectedIndex);
                Check.True(AutomationProperties.GetName(dropDown).EndsWith(cell.Alias, StringComparison.Ordinal),
                    "A drop-down is read out with the Agent's row label and camera name.");
            }

            // The stop sentence has a place of its own right under the line, and shows only when the Agent gives one.
            var noticeBlock = Named<TextBlock>(window, "WpdCaptureStage_CameraSettingsNotice");
            var stopBlock = Named<TextBlock>(window, "WpdCaptureStage_CameraSettingsStopNotice");
            Check.False(stopBlock.IsVisible, "No stop sentence is shown when the Agent gives none.");
            var held = Settings("camera-settings-panel-opened-held");
            client.CurrentSettings = held;
            await rig.PollAsync();
            window.UpdateLayout();
            Check.True(noticeBlock.IsVisible && noticeBlock.Text == held.Notice, "The line is shown as the Agent said it.");
            Check.True(stopBlock.IsVisible && stopBlock.Text == held.StopNotice, "The stop sentence is shown as the Agent said it, under the line.");
            Check.True(stopBlock.TranslatePoint(new Point(0, 0), window).Y > noticeBlock.TranslatePoint(new Point(0, 0), window).Y,
                "The stop sentence is under the line.");
            client.CurrentSettings = opened;
            await rig.PollAsync();
            window.UpdateLayout();
            Check.False(stopBlock.IsVisible, "The stop sentence goes when the line that had it is replaced.");

            // A button press names only the control: one press, read again afterwards.
            var reads = client.SettingsReads;
            var reread = Shown(window, "WpdSettingsReread")!;
            await ((AsyncRelayCommand)reread.Command).ExecuteAsync(null);
            Check.Equal(WpdV3CameraSettingsAction.Reread, client.SettingsPresses.Single().Action);
            Check.True(client.SettingsReads > reads, "The screen is drawn again from what the Agent holds after a press.");

            // A choice names the camera, the item, the place in the list and the panel; the Agent's number comes back when it did not take it.
            var combo = combos.Single(candidate => candidate.DataContext is WpdCameraSettingsCellViewModel cell &&
                cell.Alias == "CAM-B" && AutomationProperties.GetName(candidate).StartsWith(opened.Panel!.Rows[2].Label, StringComparison.Ordinal));
            combo.SelectedIndex = 3;
            await ((WpdCameraSettingsCellViewModel)combo.DataContext).PendingPick;
            var pick = client.SettingsPresses[^1];
            Check.Equal(WpdV3CameraSettingsAction.Pick, pick.Action);
            Check.Equal("CAM-B", pick.CameraAlias!);
            Check.Equal(WpdV3CameraSettingsItem.Iso, pick.Item!.Value);
            Check.Equal(3, pick.Entry!.Value);
            Check.Equal(opened.Panel!.Serial, pick.SeenPanelSerial!.Value);
            Check.Equal(opened.Panel.Rows[2].Cameras[1].Selected!.Value, combo.SelectedIndex);

            // When the Agent takes it, the next read carries its number.
            client.OnSettingsPress = press =>
            {
                if (press.Action == WpdV3CameraSettingsAction.Pick)
                    client.CurrentSettings = Settings("camera-settings-picked");
                return null;
            };
            combo.SelectedIndex = 2;
            await ((WpdCameraSettingsCellViewModel)combo.DataContext).PendingPick;
            Check.Equal(2, combo.SelectedIndex);
            Check.True(Shown(window, "WpdSettingsPlanPicks")!.IsEnabled, "The Agent enabled the plan button after a pick.");

            // Same as A.
            var sameAsA = VisualDescendants<Button>(window).First(button => button.IsVisible &&
                button.DataContext is WpdCameraSettingsRowViewModel { Item: WpdV3CameraSettingsRowItem.Aperture });
            Check.Equal(opened.Panel.Rows[4].SameAsA!.Label, sameAsA.Content?.ToString() ?? string.Empty);
            await ((AsyncRelayCommand)sameAsA.Command).ExecuteAsync(null);
            var sameAsAPress = client.SettingsPresses[^1];
            Check.Equal(WpdV3CameraSettingsAction.PickSameAsA, sameAsAPress.Action);
            Check.Equal(WpdV3CameraSettingsItem.Aperture, sameAsAPress.Item!.Value);

            // The plan, then the confirmation. The confirm button waits until every line was in view.
            client.OnSettingsPress = press =>
            {
                if (press.Action == WpdV3CameraSettingsAction.PlanPicks)
                    client.CurrentSettings = Settings("camera-settings-confirming");
                return null;
            };
            await ((AsyncRelayCommand)Shown(window, "WpdSettingsPlanPicks")!.Command).ExecuteAsync(null);
            Check.Equal(WpdV3CameraSettingsAction.PlanPicks, client.SettingsPresses[^1].Action);
            Check.Equal(opened.Panel.Serial, client.SettingsPresses[^1].SeenPanelSerial!.Value);
            var confirming = Settings("camera-settings-confirming");
            Check.True(panel.HasView, "The Agent's confirmation is shown.");
            var viewBlock = Named<FrameworkElement>(window, "WpdCaptureStage_CameraSettingsView");
            var scroll = NearestScroll(viewBlock);
            scroll.ScrollToBottom();
            await rig.SettleAsync();
            Check.Equal(panel.ConfirmationSeen, ViewportCoverage.GetSeen(viewBlock));
            Check.True(panel.ConfirmationSeen, "A confirmation scrolled into view is seen in full.");
            var confirmButton = Shown(window, "WpdSettingsConfirmWrite")!;
            Check.True(confirmButton.IsEnabled, "With the whole confirmation in view the Agent's confirm button can be pressed.");
            Check.False(Shown(window, "WpdSettingsPlanPicks") is { IsEnabled: true }, "The Agent turned the plan button off.");
            var sentBefore = client.SettingsPresses.Count;
            await ((AsyncRelayCommand)confirmButton.Command).ExecuteAsync(null);
            Check.Equal(sentBefore + 1, client.SettingsPresses.Count);
            Check.Equal(WpdV3CameraSettingsAction.ConfirmWrite, client.SettingsPresses[^1].Action);
            Check.Equal(confirming.View!.Serial, client.SettingsPresses[^1].SeenViewSerial!.Value);
            Check.True(client.SettingsPresses[^1].SeenPanelSerial is null, "The confirmation press names the view only.");

            // The confirmation is gone (the Agent was read again with the panel as it was): a press that named an old panel
            // is answered with the old-picture sentence of the table, which is not shown; the screen is read again.
            client.OnSettingsPress = null;
            client.CurrentSettings = opened;
            await rig.PollAsync();
            Check.False(panel.ConfirmationSeen, "With no confirmation on the screen nothing has been seen.");
            client.OnSettingsPress = _ => SettingsRefusal("seenSerialChanged", "sentence of the old picture");
            reads = client.SettingsReads;
            await ((AsyncRelayCommand)Shown(window, "WpdSettingsReread")!.Command).ExecuteAsync(null);
            Check.Equal(string.Empty, stage.Notice);
            Check.True(client.SettingsReads > reads, "A stale press is answered by drawing the screen again.");

            // Any other refusal says what the Agent's table says.
            client.OnSettingsPress = _ => SettingsRefusal("liveRunning", "sentence of the table");
            await ((AsyncRelayCommand)Shown(window, "WpdSettingsReread")!.Command).ExecuteAsync(null);
            Check.Equal("sentence of the table", stage.Notice);
            client.OnSettingsPress = null;

            // Reading again does not need another state: the settings press leaves the state-bound gate alone.
            Check.True(stage.SettingsPanel.Buttons.Any(button => button.Command.CanExecute(null)),
                "A settings press does not wait for the next state read.");

            // With the panel closed and the Agent idle, the screen can be left.
            client.CurrentSettings = PanelClosed(opened);
            await rig.PollAsync();
            Check.False(panel.HoldsScreen, "The panel is closed.");
            Check.True(stage.CloseSettingsCommand.CanExecute(null), "The setup screen can be left.");
            Check.Equal(string.Empty, stage.ReturnToPreparationReason);
            Check.False(Named<TextBlock>(window, "WpdCaptureStage_ReturnReason").IsVisible, "No reason is shown when nothing holds the screen.");

            // A write in progress holds the screen again.
            client.CurrentSettings = PanelClosed(opened) with { Step = WpdV3CameraSettingsStep.Writing, Busy = true };
            await rig.PollAsync();
            Check.False(stage.CloseSettingsCommand.CanExecute(null), "A write in progress holds the screen.");
            stage.CloseSettingsCommand.Execute(null);
            Check.True(stage.IsSettingsVisible, "The screen is not left while the Agent works.");
        }
        finally
        {
            // The window waits for a write in progress when it is closed; this Agent's write never ends, so it ends here.
            rig.Client.CurrentSettings = null;
            rig.Stage.SettingsPanel.Reset();
            await rig.DisposeAsync();
        }
    }

    // The window is closed during a write: it waits for the Agent's work to end, up to the longest it can take, and no longer.
    private static async Task CameraSettingsShutdownAsync()
    {
        var opened = Settings("camera-settings-panel-opened");
        var busy = PanelClosed(opened) with { Step = WpdV3CameraSettingsStep.Writing, Busy = true };
        var idle = PanelClosed(opened);
        var clock = DateTimeOffset.UnixEpoch;
        var options = new WpdLiveStageOptions
        {
            RunPollLoop = false,
            UtcNow = () => clock,
            Delay = (interval, _) =>
            {
                clock += interval;
                return Task.CompletedTask;
            },
        };
        var rig = await SettingsRig.StartAsync(busy, options);
        try
        {
            await rig.OpenSettingsAsync();
            Check.True(rig.Stage.SettingsPanel.Busy, "The Agent is writing.");
            rig.Client.SettingsByRead = read => read < 4 ? busy : idle;
            var reads = rig.Client.SettingsReads;
            var result = await rig.Stage.ShutdownAsync();
            Check.True(result.Completed, "The stage without an Agent process of its own ends.");
            Check.Equal(4, rig.Client.SettingsReads - reads);
        }
        finally
        {
            await rig.DisposeAsync();
        }

        clock = DateTimeOffset.UnixEpoch;
        var stuck = await SettingsRig.StartAsync(busy, options);
        try
        {
            await stuck.OpenSettingsAsync();
            var reads = stuck.Client.SettingsReads;
            var started = clock;
            var result = await stuck.Stage.ShutdownAsync();
            Check.True(result.Completed, "A write that does not end does not keep the window open for ever.");
            Check.True(clock - started >= WpdCaptureStageViewModel.CameraSettingsCloseWait, "The wait lasts as long as the longest write.");
            Check.True(clock - started <= WpdCaptureStageViewModel.CameraSettingsCloseWait + options.ActivePollInterval, "It does not last longer.");
            Check.True(stuck.Client.SettingsReads > reads, "The Agent was asked while waiting.");
        }
        finally
        {
            await stuck.DisposeAsync();
        }
    }

    private sealed class SettingsRig : IAsyncDisposable
    {
        private readonly DirectoryInfo _root;

        private SettingsRig(DirectoryInfo root, FakeClient client, WpdCaptureStageViewModel stage, MainWindow window)
        {
            _root = root;
            Client = client;
            Stage = stage;
            Window = window;
        }

        public FakeClient Client { get; }
        public WpdCaptureStageViewModel Stage { get; }
        public MainWindow Window { get; }

        public static async Task<SettingsRig> StartAsync(WpdV3CameraSettings? settings, WpdLiveStageOptions? options = null)
        {
            var root = Directory.CreateTempSubdirectory("a0-wpd-camera-settings-screen-");
            var client = new FakeClient { CurrentSettings = settings };
            var stage = new WpdCaptureStageViewModel(client, root.FullName, options: options);
            var window = new MainWindow(root.FullName, stage)
            {
                Left = -10000,
                Top = -10000,
                ShowActivated = false,
                ShowInTaskbar = false,
            };
            window.Show();
            await System.Windows.Threading.Dispatcher.Yield();
            var shell = (OperatorShellViewModel)window.DataContext;
            client.AcceptHello();
            shell.IsPhysicalShutterAckAccepted = true;
            shell.IsExclusiveUseAckAccepted = true;
            shell.AcceptSafetyCommand.Execute(null);
            return new SettingsRig(root, client, stage, window);
        }

        public async Task OpenSettingsAsync()
        {
            await Stage.ApplyStateAsync(State("state-initial"));
            Stage.OpenSettingsCommand.Execute(null);
            await PollAsync();
        }

        public async Task PollAsync()
        {
            Client.States.Enqueue(State("state-initial"));
            await Stage.PollOnceAsync();
            await SettleAsync();
        }

        // Layout and the callbacks that wait for it have run.
        public async Task SettleAsync()
        {
            Window.UpdateLayout();
            await System.Windows.Threading.Dispatcher.Yield(System.Windows.Threading.DispatcherPriority.ApplicationIdle);
            Window.UpdateLayout();
        }

        public async ValueTask DisposeAsync()
        {
            Window.Close();
            await System.Windows.Threading.Dispatcher.Yield();
            Stage.Close();
            _root.Delete(recursive: true);
        }
    }
}
