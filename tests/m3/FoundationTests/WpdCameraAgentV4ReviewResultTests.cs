using System.Security.Cryptography;
using A0CameraStitcher.M3.Foundation;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The copy of a version four capture result into the version three result that the pair review takes. The samples
/// are read from the sample set of the agreement, every one that carries a result, so a sample added later is
/// covered without a name here.
/// </summary>
static class WpdCameraAgentV4ReviewResultTests
{
    internal static IEnumerable<(string Name, WpdV4StateResult State)> AllStates()
    {
        var directory = Path.Combine(AppContext.BaseDirectory, "fixtures", "wpd-camera-agent-v4");
        var requestId = WpdCameraAgentProtocolV4Tests.RequestIdOf("state.request.json");
        foreach (var file in Directory.GetFiles(directory, "state*.response.json").Order(StringComparer.Ordinal))
        {
            var name = Path.GetFileName(file);
            var reply = WpdCameraAgentProtocolV4Codec.DeserializeStateResponse(
                WpdCameraAgentProtocolV4Tests.Read(name), requestId, WpdCameraAgentProtocolV4Tests.Registered);
            Check.True(reply.Succeeded, $"{name}: the state sample is read.");
            yield return (name, reply.Value!);
        }
    }

    public static Task EveryFieldOfEveryResultIsCopiedAsync()
    {
        var read = 0;
        foreach (var (name, state) in AllStates())
        {
            if (state.Capture.Result is not { } result)
            {
                continue;
            }

            var copy = WpdCameraAgentV4ReviewResult.ToReviewResult(result);
            Check.Equal(result.RunId, copy.RunId);
            Check.Equal(result.Kind.ToString(), copy.Kind.ToString());
            Check.Equal(result.CameraSide.ToString(), copy.CameraSide.ToString());
            Check.SequenceEqual(result.Rows.Select(row => (row.Kind, row.Text)), copy.Rows.Select(row => (row.Kind, row.Text)));
            Check.SequenceEqual(result.Choices.Select(choice => choice.ToString()), copy.Choices.Select(choice => choice.ToString()));
            Check.SequenceEqual(result.Warnings.Select(warning => (warning.Code, warning.Text)),
                copy.Warnings.Select(warning => (warning.Code, warning.Text)));
            Check.Equal(result.Record.Decision, copy.Record.Decision);
            Check.Equal(result.Record.LastResort, copy.Record.LastResort);
            Check.Equal(result.Record.PhotoCorrection, copy.Record.PhotoCorrection);
            Check.Equal(result.Record.PastDeadline, copy.Record.PastDeadline);
            Check.Equal(result.Record.OverLine, copy.Record.OverLine);
            Check.Equal(result.Record.Gate is null, copy.Record.Gate is null);
            if (result.Record.Gate is { } gate)
            {
                Check.Equal((double)gate.LinePx, copy.Record.Gate!.LinePx);
                Check.Equal(gate.MaxPx is null, copy.Record.Gate.MaxPx is null);
                if (gate.MaxPx is { } max)
                {
                    Check.Equal((double)max, copy.Record.Gate.MaxPx!.Value);
                }
            }

            Check.Equal(result.Record.Tolerance is null, copy.Record.Tolerance is null);
            if (result.Record.Tolerance is { } tolerance)
            {
                Check.Equal((double)tolerance.Px, copy.Record.Tolerance!.Px);
                Check.Equal(tolerance.Source, copy.Record.Tolerance.Source);
            }

            Check.SequenceEqual(
                result.Images.Select(image => (image.Role.ToString(), image.CameraAlias, image.Sha256, image.Bytes)),
                copy.Images.Select(image => (image.Role.ToString(), image.CameraAlias, image.Sha256, image.Bytes)));
            Check.Equal(result.SeamColumn, copy.SeamColumn);
            read++;
            Console.WriteLine($"  wpd-v4-review-result {name}: copied");
        }

        Check.True(read >= 3, "The samples carry results of more than one kind.");
        return Task.CompletedTask;
    }

    // A field added to the version four result, or to the version three result, that the copy does not carry would be lost
    // in the review record without a sound.
    public static Task TheTwoResultTypesHaveTheSameFieldsAsync()
    {
        Check.SequenceEqual(Names(typeof(WpdV4CaptureResult)), Names(typeof(WpdV3CaptureResult)));
        Check.SequenceEqual(Names(typeof(WpdV4Record)), Names(typeof(WpdV3Record)));
        Check.SequenceEqual(Names(typeof(WpdV4Image)), Names(typeof(WpdV3Image)));
        Check.SequenceEqual(Names(typeof(WpdV4Warning)), Names(typeof(WpdV3Warning)));
        Check.SequenceEqual(Names(typeof(WpdV4Gate)), Names(typeof(WpdV3Gate)));
        Check.SequenceEqual(Names(typeof(WpdV4Tolerance)), Names(typeof(WpdV3Tolerance)));
        Check.SequenceEqual(Names(typeof(WpdV4Row)), Names(typeof(WpdV3Row)));
        foreach (var (v3, v4) in new[]
        {
            (typeof(WpdV3ResultKind), typeof(WpdV4ResultKind)), (typeof(WpdV3CameraSide), typeof(WpdV4CameraSide)),
            (typeof(WpdV3Choice), typeof(WpdV4Choice)), (typeof(WpdV3ImageRole), typeof(WpdV4ImageRole)),
        })
        {
            Check.SequenceEqual(Enum.GetNames(v4), Enum.GetNames(v3));
        }

        return Task.CompletedTask;
    }

    private static string[] Names(Type type) => [.. type.GetProperties().Select(property => property.Name)];

    // The types that the review keeps are the version three types as they were: the copy adds nothing to them and the
    // saved record keeps its shape.
    public static Task TheSavedTypesOfTheReviewAreNotChangedAsync()
    {
        Check.SequenceEqual(
            new[] { "Decision", "WarningCodes", "Gate", "Tolerance", "LastResort", "PhotoCorrection", "PastDeadline", "OverLine", "Images" },
            Names(typeof(WpdPairReviewMetadata)));
        Check.SequenceEqual(new[] { "Role", "CameraAlias", "Sha256", "Bytes" }, Names(typeof(WpdPairReviewImage)));
        Check.SequenceEqual(
            new[] { "RunId", "Kind", "CameraSide", "Rows", "Choices", "Warnings", "Record", "Images", "SeamColumn" },
            Names(typeof(WpdV3CaptureResult)));
        Check.SequenceEqual(new[] { "MaxPx", "LinePx" }, Names(typeof(WpdV3Gate)));
        Check.Equal(typeof(double?), typeof(WpdV3Gate).GetProperty("MaxPx")!.PropertyType);
        Check.Equal(typeof(double), typeof(WpdV3Tolerance).GetProperty("Px")!.PropertyType);
        return Task.CompletedTask;
    }

    public static async Task TheReviewOpensTheCopyAsync()
    {
        var opened = 0;
        foreach (var (name, state) in AllStates())
        {
            if (state.Capture.Result is not { Kind: WpdV4ResultKind.Composite } result || !result.Choices.Contains(WpdV4Choice.Output))
            {
                continue;
            }

            var copy = WpdCameraAgentV4ReviewResult.ToReviewResult(result);
            var metadata = WpdPairReviewMetadata.FromResult(copy);
            Check.Equal(result.Record.Decision, metadata.Decision);
            Check.SequenceEqual(result.Warnings.Select(warning => warning.Code), metadata.WarningCodes);
            Check.Equal(result.Images.Count, metadata.Images.Count);

            // The evidence is written the way the pair review reads it and the service opens the copy, as it opens a
            // version three result.
            var directory = Directory.CreateTempSubdirectory("a0-v4-review-result-");
            try
            {
                var run = Path.Combine(directory.FullName, "A0CameraStitcher", "operator-wpd", "pairs", result.RunId);
                byte[] composite = [0xff, 0xd8, 1, 0xff, 0xd9];
                var images = result.Images.Select(image =>
                {
                    byte[] bytes = image.Role == WpdV4ImageRole.Composite
                        ? composite
                        : [0xff, 0xd8, (byte)(image.CameraAlias == "CAM-A" ? 2 : 3), 0xff, 0xd9];
                    var path = image.Role == WpdV4ImageRole.Composite
                        ? Path.Combine(run, "review", "uncalibrated-review.jpg")
                        : Path.Combine(run, "capture", image.CameraAlias!, "original.jpg");
                    Directory.CreateDirectory(Path.GetDirectoryName(path)!);
                    File.WriteAllBytes(path, bytes);
                    return image with { Bytes = bytes.Length, Sha256 = Convert.ToHexString(SHA256.HashData(bytes)) };
                }).ToArray();
                var opened3 = WpdCameraAgentV4ReviewResult.ToReviewResult(result with { Images = images });
                var review = await new WpdPairReviewService(directory.FullName).OpenAsync(opened3);
                Check.True(review.CompositeJpeg.SequenceEqual(composite), $"{name}: the review shows the verified composite.");
                Check.Equal("Pending", review.Record.State);
                opened++;
            }
            finally
            {
                directory.Delete(recursive: true);
            }
        }

        Check.True(opened >= 1, "At least one sample carries a composite that can be output.");
    }

    public static Task AValueThatTheReviewDoesNotKnowIsRefusedAsync()
    {
        var result = AllStates().Select(item => item.State.Capture.Result).First(item => item is { Kind: WpdV4ResultKind.Composite })!;
        foreach (var broken in new[]
        {
            result with { Kind = (WpdV4ResultKind)99 },
            result with { CameraSide = (WpdV4CameraSide)99 },
            result with { Choices = [(WpdV4Choice)99] },
            result with { Images = [result.Images[0] with { Role = (WpdV4ImageRole)99 }] },
        })
        {
            try
            {
                WpdCameraAgentV4ReviewResult.ToReviewResult(broken);
            }
            catch (InvalidDataException)
            {
                continue;
            }

            throw new InvalidOperationException("A value that the review does not know was copied.");
        }

        return Task.CompletedTask;
    }
}
