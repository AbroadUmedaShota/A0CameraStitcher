using System.IO;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The sentences and the question that the owner approved on 2026-12-15 (#456, the second batch of the answers): the question when the window
// is closed while a capture is under way, the two sentences of a close that could not be confirmed, and the sentence of a one-camera result
// whose photo could not be checked. The other items of the batch are pinned where their sentences were pinned before (the second bundle's
// sentence table, the review texts, the AF buttons, the live wait rows, the result verify and the recording destination groups).
// No test here opens a window, so the group can run while an operator app is open (--wpd-owner-answers). Nothing here presses a real camera.
internal static partial class WpdCaptureStageContracts
{
    private const string CloseDuringCaptureText =
        "撮影の途中です。今閉じると、まだ押していないシャッターは押さず、この撮影の結果は表示できません。終わるまで待つ時は［戻る］を押してください。";
    private const string CloseDuringComposeText =
        "つないだ画像を作っている途中です。撮った写真は保存してあります。今閉じると、この撮影の結果は表示できません。終わるまで待つ時は［戻る］を押してください。";
    private const string CloseNotConfirmedSentence =
        "カメラ用のプログラムが止まったことを確かめられませんでした。アプリはまだ閉じていません。この画面では、もう撮影できません。しばらく待ってから、もう一度 × で閉じてください。続く時は技術担当へ知らせてください";
    private const string CloseUnderWaySentence = "アプリを閉じる途中です。もう一度 × で閉じてください";

    public static Task RunOwnerAnswersAsync() => OwnerAnswersAllAsync();

    private static async Task OwnerAnswersAllAsync()
    {
        OwnerAnswersTheCloseSentencesAreTheApprovedOnes();
        await OwnerAnswersCloseDuringACaptureAsksFirstAsync();
        await OwnerAnswersCloseOutsideACaptureAsksNothingAsync();
        await OwnerAnswersAFailedCloseSaysItsSentencesAsync();
        await OwnerAnswersAClosedWindowKeepsTheWaitingSentenceAsync();
    }

    private static void OwnerAnswersTheCloseSentencesAreTheApprovedOnes()
    {
        Check.Equal(CloseDuringCaptureText, WpdCaptureStageViewModel.CloseDuringCaptureConfirmation.Text);
        Check.Equal(CloseDuringComposeText, WpdCaptureStageViewModel.CloseDuringComposeConfirmation.Text);
        foreach (var confirm in new[] { WpdCaptureStageViewModel.CloseDuringCaptureConfirmation, WpdCaptureStageViewModel.CloseDuringComposeConfirmation })
        {
            Check.Equal("閉じる", confirm.Accept);
            Check.Equal("戻る", confirm.Cancel);
        }

        Check.Equal(CloseNotConfirmedSentence, WpdCaptureStageViewModel.CloseNotConfirmedText);
        Check.Equal(CloseUnderWaySentence, WpdCaptureStageViewModel.CloseUnderWayReason);
        Console.WriteLine("  wpd-owner-answers the sentences of the close are the approved ones, with the buttons 閉じる and 戻る");
    }

    // The close is asked about before anything else while the shutters are sent and the photos are taken in, and while the composite is
    // made. Going back keeps everything as it was; going on is the close that always was, and it is not asked about again once it is under
    // way. Nothing is sent to the Agent by the question.
    private static async Task OwnerAnswersCloseDuringACaptureAsksFirstAsync()
    {
        var cases = new (string Fixture, WpdV3Confirm Expected)[]
        {
            ("state-capture-stopping-live", WpdCaptureStageViewModel.CloseDuringCaptureConfirmation),
            ("state-capture-capturing", WpdCaptureStageViewModel.CloseDuringCaptureConfirmation),
            ("state-capture-composing", WpdCaptureStageViewModel.CloseDuringComposeConfirmation),
        };
        foreach (var (fixture, expected) in cases)
        {
            var ctx = await FocusStageAsync(State(fixture));
            try
            {
                var stage = ctx.Stage;
                var asked = new List<WpdV3Confirm>();
                var answer = false;
                stage.Confirm = confirm =>
                {
                    asked.Add(confirm);
                    return answer;
                };

                Check.False(stage.ConfirmCloseWithResult(), $"{fixture}: going back keeps the window open.");
                Check.Equal(1, asked.Count);
                Check.True(ReferenceEquals(expected, asked[0]), $"{fixture}: the question is the one for this part of the capture.");

                answer = true;
                Check.True(stage.ConfirmCloseWithResult(), $"{fixture}: going on lets the window close.");
                Check.Equal(2, asked.Count);
                Check.Equal(0, ctx.Client.Calls.Count);

                // The close is under way: it is not asked about a second time when the window is closed again.
                await stage.ShutdownAsync();
                Check.True(stage.ConfirmCloseWithResult(), $"{fixture}: a close that is under way goes on.");
                Check.Equal(2, asked.Count);
                Check.Equal(0, ctx.Client.Calls.Count);

                // A screen that cannot ask does not close over a capture.
                var silent = await FocusStageAsync(State(fixture));
                try
                {
                    silent.Stage.Confirm = null;
                    Check.False(silent.Stage.ConfirmCloseWithResult(), $"{fixture}: a close that cannot ask does not close.");
                }
                finally
                {
                    FocusDone(silent);
                }
            }
            finally
            {
                FocusDone(ctx);
            }
        }

        Console.WriteLine("  wpd-owner-answers the close during a capture asks first, goes back or goes on, and sends nothing");
    }

    // Outside a capture the close asks nothing of this kind: a stopped screen, a live view, a capture that ended or failed.
    private static async Task OwnerAnswersCloseOutsideACaptureAsksNothingAsync()
    {
        foreach (var fixture in new[] { "state-initial", "state-live-ready", "state-capture-failed" })
        {
            var ctx = await FocusStageAsync(State(fixture));
            try
            {
                var asked = 0;
                ctx.Stage.Confirm = _ =>
                {
                    asked++;
                    return false;
                };
                Check.True(ctx.Stage.ConfirmCloseWithResult(), $"{fixture}: nothing to ask, the window closes.");
                Check.Equal(0, asked);
            }
            finally
            {
                FocusDone(ctx);
            }
        }

        Console.WriteLine("  wpd-owner-answers the close outside a capture asks nothing of this kind");
    }

    // A close that could not be confirmed gives the message window the screen's sentence, and marks the screen: the reason field says
    // that the close is under way. The marks of a close that went well are the old ones. The lifecycle of the close is not changed.
    private static async Task OwnerAnswersAFailedCloseSaysItsSentencesAsync()
    {
        using var rig = await RestartRigAsync();
        var stage = rig.Stage;
        Check.True(stage.CaptureReason != WpdCaptureStageViewModel.CloseUnderWayReason, "Before a close the reason is not the one of a close.");

        // The process of the Agent cannot be ended, so the close is not confirmed.
        rig.Process.TerminateWorks = false;
        var result = await stage.ShutdownAsync();
        Check.False(result.Completed, "The close was not confirmed.");
        Check.Equal(WpdCaptureStageViewModel.CloseNotConfirmedText, result.Message);
        Check.Equal(WpdCaptureStageViewModel.CloseUnderWayReason, stage.CaptureReason);
        Check.Equal(0, rig.Clients.Sum(client => client.Dismiss.Presses.Count));

        // The same sentence is given when the wait for the close is cancelled (the window asks the stage for it).
        var cancelled = stage.CloseNotConfirmed();
        Check.False(cancelled.Completed, "A close that was not confirmed is not completed.");
        Check.Equal(WpdCaptureStageViewModel.CloseNotConfirmedText, cancelled.Message);

        Console.WriteLine("  wpd-owner-answers a close that could not be confirmed gives its sentence to the window and to the reason field");
    }

    // The reason field says that the close is under way only after a close that was not confirmed. A close that goes well, or a stage that
    // is reading again, keeps the sentence it had.
    private static async Task OwnerAnswersAClosedWindowKeepsTheWaitingSentenceAsync()
    {
        using var rig = await RestartRigAsync();
        var stage = rig.Stage;
        var result = await stage.ShutdownAsync();
        Check.True(result.Completed, "The close was confirmed.");
        Check.True(stage.CaptureReason.Length > 0 && stage.CaptureReason != WpdCaptureStageViewModel.CloseUnderWayReason,
            "A normal close does not say that the close is to be tried again.");

        Console.WriteLine("  wpd-owner-answers a close that went well does not show the sentence of a failed close");
    }
}
