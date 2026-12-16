using System.IO;
using System.Security.Cryptography;
using A0CameraStitcher.M3.Foundation.Hardware;
using A0CameraStitcher.M3.OperatorShell;
using A0CameraStitcher.M3.OperatorShell.ViewModels;

// The output of the saved originals of a result that has no composite (#458, S4b and S5). The button and the sentence under it are the
// Agent's own words, shown only for an answer that names the result on the screen; one press copies the saved originals into the folder of
// the naming rule card, each under its own name, through the same check and the same read-back as the output of a composite. The screen
// sends the Agent nothing for it but the read. Every file these tests touch is under a folder of their own below the system temporary
// folder.
internal static partial class WpdCaptureStageContracts
{
    // The group alone (--wpd-result-originals): it opens no window, so it can run while an operator app is open.
    public static Task RunResultOriginalsAsync() => ResultOriginalsAllAsync();

    private static async Task ResultOriginalsAllAsync()
    {
        await ResultOriginalsButtonNeedsAnAnswerThatNamesTheResultAsync();
        await ResultOriginalsAreReadAtMostThreeTimesAndAnUnsupportedAgentOnceAsync();
        await ResultOriginalsAnswerStaysWithTheResultAsync();
        await ResultOriginalsPressWritesTheOriginalsAsync();
        await ResultOriginalsNamesThatCannotBeUsedWriteNothingAsync();
        await ResultOriginalsAnOriginalThatDoesNotCheckOutAsync();
        await ResultOriginalsAreOffWhileACaptureIsUnderWayAsync();
        await ResultOriginalsNothingIsSentButTheReadAsync();
        await ResultOriginalsTechnicalInformationNamesNoPathRunOrDigestAsync();
    }

    private const string OriginalsLabel = "label of the Agent";
    private const string OriginalsNote = "note of the Agent";

    // A client that has the read of the saved originals. Nothing set: the Agent has none and refuses the read as unsupported.
    private sealed class OriginalsFake : FakeClient, IWpdResultOriginalsClient
    {
        public WpdV3ResultOriginals? Answer { get; set; }
        public Func<int, WpdV3ResultOriginals?>? AnswerByRead { get; set; }
        public int OriginalsReads { get; private set; }

        public Task<WpdV3Reply<WpdV3ResultOriginals>> ReadResultOriginalsAsync(CancellationToken cancellationToken = default)
        {
            var current = AnswerByRead is { } byRead ? byRead(OriginalsReads) : Answer;
            OriginalsReads++;
            return Task.FromResult(current is { } answer
                ? WpdV3Reply<WpdV3ResultOriginals>.Accepted(answer)
                : WpdV3Reply<WpdV3ResultOriginals>.Refused(AfUnsupported()));
        }
    }

    private sealed class OriginalsRig : IDisposable
    {
        public required WpdCaptureStageViewModel Stage { get; init; }
        public required DirectoryInfo Root { get; init; }
        public required DirectoryInfo Folder { get; init; }
        public required OriginalsFake Client { get; init; }
        public required WpdV3StateResult Ended { get; init; }
        public List<string> Saved { get; } = [];
        public WpdV3CaptureResult Result => Ended.Capture.Result!;
        public WpdExportNamingViewModel Naming => Stage.ExportNaming;

        public string OriginalFile(string alias) =>
            Path.Combine(Root.FullName, "A0CameraStitcher", "operator-wpd", "pairs", Result.RunId, "capture", alias, "original.jpg");

        public List<string> FileNames() => Directory.GetFiles(Folder.FullName).Select(path => Path.GetFileName(path)!).Order().ToList();

        public Task PollAsync() => OnePollAsync(Client, Stage, Ended);

        public Task PressAsync() => ((AsyncRelayCommand)Stage.ResultOriginalsCommand).ExecuteAsync(null);

        public void ChooseFolder()
        {
            Naming.ChooseFolder = _ => Folder.FullName;
            Naming.ChangeFolderCommand.Execute(null);
        }

        public void Dispose()
        {
            Stage.Close();
            Root.Delete(recursive: true);
            if (Folder.Exists)
                Folder.Delete(recursive: true);
        }
    }

    // The state of a result that has the saved originals and no composite: two originals of a pair (the composite could not be made), or the
    // one original of a capture of one camera. Written where the checks look for the files.
    private static WpdV3StateResult OriginalsOnlyState(string root, string runId, bool oneCamera)
    {
        var source = State("state-capture-composite-warning");
        var withRun = WriteEvidence(root, source with
        {
            Capture = source.Capture with { Result = source.Capture.Result! with { RunId = runId } },
        }, out _);
        var result = withRun.Capture.Result!;
        var originals = result.Images.Where(image => image.Role == WpdV3ImageRole.Original).ToArray();
        var only = result with
        {
            Kind = WpdV3ResultKind.OriginalsOnly,
            Choices = [WpdV3Choice.Retake],
            Warnings = [],
            SeamColumn = null,
            Images = oneCamera ? [originals[0]] : originals,
            OneCamera = oneCamera ? originals[0].CameraAlias : null,
        };
        return withRun with { Capture = withRun.Capture with { Result = only } };
    }

    // The Agent's answer for a result: its run and its originals as the result has them, and sentences that are the test's own.
    private static WpdV3ResultOriginals OriginalsAnswerFor(WpdV3CaptureResult result) => new()
    {
        Offered = true,
        RunId = result.RunId,
        Originals = result.Images.ToArray(),
        Label = OriginalsLabel,
        Note = OriginalsNote,
    };

    // The stage shows the result and has read the answer once, unless told otherwise. The marker puts a word into the names of the
    // temporary folders, so that a test can look for it in what the screen says.
    private static async Task<OriginalsRig> OriginalsRigAsync(bool oneCamera = false, string runId = "run-111-5", bool answered = true,
        bool poll = true, bool composite = false, string marker = "")
    {
        var root = Directory.CreateTempSubdirectory("a0-wpd-result-originals-" + marker);
        var folder = Directory.CreateTempSubdirectory("a0-wpd-result-originals-folder-" + marker);
        var client = new OriginalsFake();
        client.AcceptHello();
        var stage = new WpdCaptureStageViewModel(client, root.FullName, PictureOf, new WpdLiveStageOptions { RunPollLoop = false });
        stage.SetScreenAllowsActions(true);
        stage.ExportNaming.Clock = () => OutputClock;
        var ended = composite ? EndedWithRun(root.FullName, runId, out _) : OriginalsOnlyState(root.FullName, runId, oneCamera);
        if (answered)
            client.Answer = OriginalsAnswerFor(ended.Capture.Result!);
        var rig = new OriginalsRig { Stage = stage, Root = root, Folder = folder, Client = client, Ended = ended };
        stage.FileSaved = rig.Saved.Add;
        if (poll)
            await rig.PollAsync();
        return rig;
    }

    private static string Sha(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes));

    private static void OriginalsRequireNoButton(OriginalsRig rig, string named)
    {
        var stage = rig.Stage;
        Check.False(stage.IsResultOriginalsVisible, $"No button is shown {named}.");
        Check.Equal(string.Empty, stage.ResultOriginalsLabel);
        Check.Equal(string.Empty, stage.ResultOriginalsNote);
        Check.False(stage.ResultOriginalsCommand.CanExecute(null), $"The button cannot be pressed {named}.");
    }

    // The button is the Agent's words, and it is shown only for an answer that names the result on the screen.
    private static async Task ResultOriginalsButtonNeedsAnAnswerThatNamesTheResultAsync()
    {
        using (var rig = await OriginalsRigAsync())
        {
            var stage = rig.Stage;
            Check.True(stage.IsResultPanelVisible && !stage.ShowOutput && stage.CanRetake, "A result with originals only is on the screen, with the retake.");
            Check.True(stage.IsResultOriginalsVisible, "The answer names the result: the button is shown.");
            Check.Equal(OriginalsLabel, stage.ResultOriginalsLabel);
            Check.Equal(OriginalsNote, stage.ResultOriginalsNote);
            Check.True(stage.ResultOriginalsCommand.CanExecute(null), "It can be pressed.");
            Check.Equal(1, rig.Client.OriginalsReads);
            Check.Equal(string.Empty, stage.ResultOriginalsDoneReason);
        }

        var wrong = new (string Name, Func<WpdV3ResultOriginals, WpdV3ResultOriginals> Change)[]
        {
            ("another run", answer => answer with { RunId = "run-111-9" }),
            ("a digest that differs", answer => answer with
            {
                Originals = [answer.Originals[0], answer.Originals[1] with { Sha256 = new string('a', 64) }],
            }),
            ("a length that differs", answer => answer with
            {
                Originals = [answer.Originals[0] with { Bytes = answer.Originals[0].Bytes + 1 }, answer.Originals[1]],
            }),
            ("another camera", answer => answer with
            {
                Originals = [answer.Originals[0] with { CameraAlias = "CAM-C" }, answer.Originals[1]],
            }),
            ("one original missing", answer => answer with { Originals = [answer.Originals[0]] }),
            ("the not-offered answer", _ => new WpdV3ResultOriginals
                { Offered = false, RunId = null, Originals = [], Label = string.Empty, Note = string.Empty }),
        };
        foreach (var (name, change) in wrong)
        {
            using var rig = await OriginalsRigAsync(poll: false);
            rig.Client.Answer = change(OriginalsAnswerFor(rig.Result));
            await rig.PollAsync();
            Check.Equal(1, rig.Client.OriginalsReads);
            OriginalsRequireNoButton(rig, $"for an answer with {name}");
            Check.True(rig.Stage.IsResultPanelVisible && rig.Stage.CanRetake, $"The result and its retake stay with {name}.");
        }

        // An Agent without the read: asked once, and no button.
        using (var rig = await OriginalsRigAsync(answered: false))
        {
            Check.Equal(1, rig.Client.OriginalsReads);
            OriginalsRequireNoButton(rig, "for an Agent without the part");
        }

        // A composite result is not read for, and its answer is not used.
        using (var rig = await OriginalsRigAsync(composite: true))
        {
            Check.Equal(0, rig.Client.OriginalsReads);
            OriginalsRequireNoButton(rig, "for a composite result");
            Check.True(rig.Stage.ShowOutput, "The composite keeps its own output.");
        }

        Console.WriteLine("  wpd-result-originals the button is the Agent's words and is shown only for an answer that names the result");
    }

    private static async Task ResultOriginalsAreReadAtMostThreeTimesAndAnUnsupportedAgentOnceAsync()
    {
        // An answer that never names the result is read three times for the result and then not again.
        using (var rig = await OriginalsRigAsync(poll: false))
        {
            rig.Client.AnswerByRead = _ => OriginalsAnswerFor(rig.Result) with { RunId = "run-111-9" };
            for (var index = 0; index < 5; index++)
                await rig.PollAsync();
            Check.Equal(WpdCaptureStageViewModel.MaxResultOriginalsReads, rig.Client.OriginalsReads);
            OriginalsRequireNoButton(rig, "for an answer that never names the result");
        }

        // An answer that names the result at the second read is taken, and is not read again.
        using (var rig = await OriginalsRigAsync(poll: false))
        {
            rig.Client.AnswerByRead = read => read == 0 ? OriginalsAnswerFor(rig.Result) with { RunId = "run-111-9" } : OriginalsAnswerFor(rig.Result);
            await rig.PollAsync();
            OriginalsRequireNoButton(rig, "after the first read");
            await rig.PollAsync();
            Check.True(rig.Stage.IsResultOriginalsVisible, "The second read names the result.");
            await rig.PollAsync();
            await rig.PollAsync();
            Check.Equal(2, rig.Client.OriginalsReads);
        }

        // An Agent without the read is asked once, however many states are read.
        using (var rig = await OriginalsRigAsync(answered: false))
        {
            for (var index = 0; index < 4; index++)
                await rig.PollAsync();
            Check.Equal(1, rig.Client.OriginalsReads);
        }

        Console.WriteLine("  wpd-result-originals the answer is read at most three times for a result, and an Agent without it once");
    }

    // The answer goes with the result: it stays when the Agent ends, it is not taken from an answer that came too late, and it goes when
    // the result is put away.
    private static async Task ResultOriginalsAnswerStaysWithTheResultAsync()
    {
        using (var rig = await OriginalsRigAsync())
        {
            var stage = rig.Stage;
            Check.True(stage.IsResultOriginalsVisible, "The answer was received.");
            await stage.ApplyStateAsync(null);
            Check.True(stage.IsResultPanelVisible && stage.IsResultOriginalsVisible, "The Agent is gone: the result and the button stay.");
            Check.True(stage.ResultOriginalsCommand.CanExecute(null), "The button can still be pressed.");
            Check.Equal(OriginalsLabel, stage.ResultOriginalsLabel);

            stage.RetakeCommand.Execute(null);
            await OneSettleAsync();
            Check.False(stage.IsResultPanelVisible, "The result is put away.");
            OriginalsRequireNoButton(rig, "after the result was put away");
            await stage.ApplyStateAsync(rig.Ended);
            OriginalsRequireNoButton(rig, "when the same run is not shown again");

            // The next result has its own answer: the one of the run that was put away is not taken for it.
            var next = OriginalsOnlyState(rig.Root.FullName, "run-111-6", oneCamera: false);
            rig.Client.Answer = OriginalsAnswerFor(rig.Result);
            await OnePollAsync(rig.Client, stage, next);
            Check.True(stage.IsResultPanelVisible, "The next result is on the screen.");
            OriginalsRequireNoButton(rig, "for an answer of the earlier run");
            rig.Client.Answer = OriginalsAnswerFor(next.Capture.Result!);
            await OnePollAsync(rig.Client, stage, next);
            Check.True(stage.IsResultOriginalsVisible, "The answer of its own run is taken at the next read.");
        }

        // An Agent that ended before the answer was received leaves no button.
        using (var rig = await OriginalsRigAsync(poll: false))
        {
            await rig.Stage.ApplyStateAsync(rig.Ended);
            Check.True(rig.Stage.IsResultPanelVisible, "The result is on the screen.");
            OriginalsRequireNoButton(rig, "when the answer was never received");
            await rig.Stage.ApplyStateAsync(null);
            OriginalsRequireNoButton(rig, "when the Agent ended before the answer");
        }

        Console.WriteLine("  wpd-result-originals the answer stays with the result, and goes when the result is put away");
    }

    // One press writes both originals under the name of the card with _A and _B, byte for byte, and moves the number once.
    private static async Task ResultOriginalsPressWritesTheOriginalsAsync()
    {
        using (var rig = await OriginalsRigAsync())
        {
            var stage = rig.Stage;
            rig.ChooseFolder();
            Check.Equal("A0_0001.jpg", rig.Naming.Preview);

            await rig.PressAsync();

            Check.True(rig.FileNames().SequenceEqual(["A0_0001_A.jpg", "A0_0001_B.jpg"]), "Both originals are written under the name and the camera's letter.");
            var images = rig.Result.Images;
            foreach (var image in images)
            {
                var name = $"A0_0001_{image.CameraAlias![^1]}.jpg";
                var written = File.ReadAllBytes(Path.Combine(rig.Folder.FullName, name));
                Check.Equal(image.Sha256.ToUpperInvariant(), Sha(written));
                Check.True(written.SequenceEqual(File.ReadAllBytes(rig.OriginalFile(image.CameraAlias!))), "The file is the original, byte for byte.");
            }
            Check.Equal(WpdCaptureStageViewModel.OutputDoneNotice("A0_0001_A.jpg、A0_0001_B.jpg"), stage.Notice);
            Check.Equal(2, rig.Naming.NextNumber);
            Check.True(rig.Saved.Count == 2 && rig.Saved.All(path => path.StartsWith(rig.Folder.FullName, StringComparison.OrdinalIgnoreCase)),
                "Both files are told to the shell's list.");
            Check.Equal(WpdCaptureStageViewModel.OriginalsDoneText, stage.ResultOriginalsDoneReason);
            Check.True(stage.IsResultOriginalsVisible, "The button stays, with its words.");
            Check.False(stage.ResultOriginalsCommand.CanExecute(null), "The button cannot be pressed after the output.");

            await rig.PressAsync();
            Check.True(rig.FileNames().Count == 2 && rig.Saved.Count == 2 && rig.Naming.NextNumber == 2, "A second press changes nothing.");
        }

        // One original of a capture of one camera is written alone, and the prefix of the card is used.
        using (var rig = await OriginalsRigAsync(oneCamera: true))
        {
            rig.ChooseFolder();
            rig.Naming.Prefix = "P-";
            await rig.PressAsync();
            var alias = rig.Result.Images.Single().CameraAlias!;
            Check.True(rig.FileNames().SequenceEqual([$"P-0001_{alias[^1]}.jpg"]), "The one original is written alone.");
            Check.Equal(WpdCaptureStageViewModel.OutputDoneNotice($"P-0001_{alias[^1]}.jpg"), rig.Stage.Notice);
            Check.Equal(2, rig.Naming.NextNumber);
        }

        // The name of a date and time core does not move a number.
        using (var rig = await OriginalsRigAsync())
        {
            rig.ChooseFolder();
            rig.Naming.SelectedCore = WpdExportNamingViewModel.DateTimeLabel;
            await rig.PressAsync();
            Check.True(rig.FileNames().SequenceEqual(["A0_20261210-090807_A.jpg", "A0_20261210-090807_B.jpg"]), "The clock's name carries the letters too.");
            Check.Equal(1, rig.Naming.NextNumber);
        }

        Console.WriteLine("  wpd-result-originals one press writes the originals byte for byte under their own names and moves the number once");
    }

    // A name that cannot be used, a folder that was not chosen and a name that is taken write nothing at all, move no number and leave
    // the button to press again. A file that is there is never replaced.
    private static async Task ResultOriginalsNamesThatCannotBeUsedWriteNothingAsync()
    {
        using (var rig = await OriginalsRigAsync())
        {
            await rig.PressAsync();
            Check.Equal(WpdCaptureStageViewModel.OriginalsNotWrittenText + WpdExportNamingViewModel.FolderNotChosenText, rig.Stage.Notice);
            Check.True(rig.Naming.NextNumber == 1 && rig.Stage.ResultOriginalsCommand.CanExecute(null), "Nothing was moved and the button stays.");

            rig.ChooseFolder();
            rig.Naming.Prefix = "bad*";
            await rig.PressAsync();
            Check.Equal(WpdCaptureStageViewModel.OriginalsNotWrittenText + WpdExportNamingViewModel.InvalidCharacterText, rig.Stage.Notice);
            Check.Equal(0, rig.FileNames().Count);

            rig.Naming.Prefix = new string('a', 300);
            await rig.PressAsync();
            Check.True(rig.Stage.Notice.StartsWith(WpdCaptureStageViewModel.OriginalsNotWrittenText, StringComparison.Ordinal), "A name that is too long is refused.");
            Check.Equal(0, rig.FileNames().Count);
            Check.Equal(1, rig.Naming.NextNumber);
        }

        using (var rig = await OriginalsRigAsync())
        {
            rig.ChooseFolder();
            byte[] other = [9, 9, 9];
            var taken = Path.Combine(rig.Folder.FullName, "A0_0001_B.jpg");
            File.WriteAllBytes(taken, other);

            await rig.PressAsync();

            Check.Equal(WpdCaptureStageViewModel.OriginalsNotWrittenText + WpdExportNamingViewModel.NameTakenText, rig.Stage.Notice);
            Check.True(rig.FileNames().SequenceEqual(["A0_0001_B.jpg"]), "Not even the other original is written.");
            Check.True(File.ReadAllBytes(taken).SequenceEqual(other), "The file that was there is not replaced.");
            Check.Equal(1, rig.Naming.NextNumber);
            Check.True(rig.Stage.ResultOriginalsCommand.CanExecute(null), "The button stays.");

            // After another number the same button writes.
            rig.Naming.NextNumberText = "2";
            await rig.PressAsync();
            Check.True(rig.FileNames().SequenceEqual(["A0_0001_B.jpg", "A0_0002_A.jpg", "A0_0002_B.jpg"]), "The next number is free.");
            Check.Equal(3, rig.Naming.NextNumber);
        }

        // The app's own folders are not an output folder.
        using (var rig = await OriginalsRigAsync())
        {
            var evidence = Path.Combine(rig.Root.FullName, "A0CameraStitcher", "operator-wpd");
            rig.Naming.ChooseFolder = _ => rig.Folder.FullName;
            rig.Naming.ChangeFolderCommand.Execute(null);
            Check.True(rig.Naming.FolderProblem(evidence) is not null, "The card refuses the app's own folder.");
        }

        Console.WriteLine("  wpd-result-originals a name or folder problem or a taken name writes nothing and replaces nothing");
    }

    // An original that is not what the Agent said is not output: one byte changed, a file that is missing, or a .partial alone.
    private static async Task ResultOriginalsAnOriginalThatDoesNotCheckOutAsync()
    {
        // One of two: the other is output, and the sentence says which was written and that the rest was not.
        using (var rig = await OriginalsRigAsync())
        {
            rig.ChooseFolder();
            var bytes = File.ReadAllBytes(rig.OriginalFile("CAM-B"));
            bytes[2] ^= 1;
            File.WriteAllBytes(rig.OriginalFile("CAM-B"), bytes);

            await rig.PressAsync();

            Check.True(rig.FileNames().SequenceEqual(["A0_0001_A.jpg"]), "The original that checked out is written; the other is not.");
            Check.Equal(WpdCaptureStageViewModel.OutputDoneNotice("A0_0001_A.jpg") + "\n" +
                WpdCaptureStageViewModel.OriginalsNotWrittenText + WpdCaptureStageViewModel.SaveUnavailable, rig.Stage.Notice);
            Check.Equal(2, rig.Naming.NextNumber);
            Check.Equal(string.Empty, rig.Stage.ResultOriginalsDoneReason);
            Check.True(rig.Stage.ResultOriginalsCommand.CanExecute(null), "The button stays: not everything was written.");
            Check.True(rig.Stage.DiagnosticText.Contains("app: result originals output verify", StringComparison.Ordinal),
                "The technical information names the step that failed.");
        }

        // The only original of a capture of one camera, changed by one byte: nothing is written.
        using (var rig = await OriginalsRigAsync(oneCamera: true))
        {
            rig.ChooseFolder();
            var alias = rig.Result.Images.Single().CameraAlias!;
            var bytes = File.ReadAllBytes(rig.OriginalFile(alias));
            bytes[2] ^= 1;
            File.WriteAllBytes(rig.OriginalFile(alias), bytes);
            await rig.PressAsync();
            Check.Equal(0, rig.FileNames().Count);
            Check.Equal(WpdCaptureStageViewModel.OriginalsNotWrittenText + WpdCaptureStageViewModel.SaveUnavailable, rig.Stage.Notice);
            Check.Equal(1, rig.Naming.NextNumber);
        }

        // A .partial beside no original.jpg is never a source.
        using (var rig = await OriginalsRigAsync(oneCamera: true))
        {
            rig.ChooseFolder();
            var alias = rig.Result.Images.Single().CameraAlias!;
            var bytes = File.ReadAllBytes(rig.OriginalFile(alias));
            File.Delete(rig.OriginalFile(alias));
            File.WriteAllBytes(rig.OriginalFile(alias) + ".partial", bytes);
            await rig.PressAsync();
            Check.Equal(0, rig.FileNames().Count);
            Check.Equal(WpdCaptureStageViewModel.OriginalsNotWrittenText + WpdCaptureStageViewModel.SaveUnavailable, rig.Stage.Notice);
            Check.Equal(1, rig.Naming.NextNumber);
        }

        Console.WriteLine("  wpd-result-originals an original that does not check out is not output, and the other one still is");
    }

    // The output is off where the output of a composite is off: while a capture is under way.
    private static async Task ResultOriginalsAreOffWhileACaptureIsUnderWayAsync()
    {
        using var rig = await OriginalsRigAsync();
        var stage = rig.Stage;
        Check.True(stage.ResultOriginalsCommand.CanExecute(null), "The button can be pressed before.");
        await OnePollAsync(rig.Client, stage, State("state-capture-capturing"));
        Check.False(stage.ResultOriginalsCommand.CanExecute(null), "The button is off while a capture is under way.");
        await OnePollAsync(rig.Client, stage, rig.Ended);
        Check.True(stage.ResultOriginalsCommand.CanExecute(null), "It is back when the state shows the result again.");
        Check.Equal(1, rig.Client.OriginalsReads);

        Console.WriteLine("  wpd-result-originals the button is off while a capture is under way");
    }

    // The screen sends the Agent nothing for this output but the read: no press, no setting, no focus, and no hold released.
    private static async Task ResultOriginalsNothingIsSentButTheReadAsync()
    {
        using var rig = await OriginalsRigAsync();
        rig.ChooseFolder();
        await rig.PressAsync();
        Check.Equal(2, rig.FileNames().Count);
        Check.Equal(0, rig.Client.Calls.Count);
        Check.Equal(0, rig.Client.FocusAliases.Count);
        Check.Equal(0, rig.Client.SettingsPresses.Count);
        Check.Equal(1, rig.Client.OriginalsReads);
        Check.False(rig.Stage.ResultOriginalsCommand.CanExecute(null), "Nothing is pressed again by itself.");
        rig.Stage.RetakeCommand.Execute(null);
        await OneSettleAsync();
        Check.Equal(0, rig.Client.Calls.Count);

        Console.WriteLine("  wpd-result-originals nothing is sent to the Agent but the read");
    }

    // A failure says the step, never a path, a run identity or a digest, in the technical information or in the sentence.
    private static async Task ResultOriginalsTechnicalInformationNamesNoPathRunOrDigestAsync()
    {
        const string Marker = "qzx9marker";
        var failures = new (string Name, Func<OriginalsRig, Task> Make)[]
        {
            ("no folder", _ => Task.CompletedTask),
            ("a taken name", rig =>
            {
                rig.ChooseFolder();
                File.WriteAllBytes(Path.Combine(rig.Folder.FullName, "A0_0001_A.jpg"), [1]);
                return Task.CompletedTask;
            }),
            ("a changed original", rig =>
            {
                rig.ChooseFolder();
                var bytes = File.ReadAllBytes(rig.OriginalFile("CAM-A"));
                bytes[2] ^= 1;
                File.WriteAllBytes(rig.OriginalFile("CAM-A"), bytes);
                return Task.CompletedTask;
            }),
            ("a missing original", rig =>
            {
                rig.ChooseFolder();
                File.Delete(rig.OriginalFile("CAM-A"));
                File.Delete(rig.OriginalFile("CAM-B"));
                return Task.CompletedTask;
            }),
        };
        foreach (var (name, make) in failures)
        {
            using var rig = await OriginalsRigAsync(marker: Marker);
            var digests = rig.Result.Images.Select(image => image.Sha256).ToArray();
            await make(rig);
            await rig.PressAsync();
            var said = rig.Stage.DiagnosticText + "\n" + rig.Stage.Notice;
            Check.True(said.Contains(WpdCaptureStageViewModel.OriginalsNotWrittenText, StringComparison.Ordinal) ||
                       rig.Stage.Notice.Contains(WpdCaptureStageViewModel.OriginalsNotWrittenText, StringComparison.Ordinal),
                $"The failure is said ({name}).");
            Check.False(said.Contains(Marker, StringComparison.OrdinalIgnoreCase), $"No path is said ({name}).");
            Check.False(said.Contains(rig.Result.RunId, StringComparison.OrdinalIgnoreCase), $"No run is said ({name}).");
            foreach (var digest in digests)
                Check.False(said.Contains(digest, StringComparison.OrdinalIgnoreCase), $"No digest is said ({name}).");
        }

        Console.WriteLine("  wpd-result-originals a failure names the step only: no path, run or digest");
    }
}
