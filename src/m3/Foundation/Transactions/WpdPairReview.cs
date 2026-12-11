using A0CameraStitcher.M3.Foundation.Hardware;

namespace A0CameraStitcher.M3.Foundation;

public sealed record WpdPairReviewImage
{
    public required string Role { get; init; }
    public required string? CameraAlias { get; init; }
    public required string Sha256 { get; init; }
    public required int Bytes { get; init; }
}

// The values are copied from the Agent. They are retained with the review at acceptance.
public sealed record WpdPairReviewMetadata
{
    public required string Decision { get; init; }
    public required IReadOnlyList<string> WarningCodes { get; init; }
    public required WpdV3Gate Gate { get; init; }
    public required WpdV3Tolerance Tolerance { get; init; }
    public required string LastResort { get; init; }
    public required string PhotoCorrection { get; init; }
    public required bool PastDeadline { get; init; }
    public required bool OverLine { get; init; }
    public required IReadOnlyList<WpdPairReviewImage> Images { get; init; }

    internal static WpdPairReviewMetadata FromResult(WpdV3CaptureResult result)
    {
        if (result.Kind != WpdV3ResultKind.Composite || !result.Choices.Contains(WpdV3Choice.Output) ||
            result.Record.Gate is null || result.Record.Tolerance is null)
            throw new InvalidDataException("The capture has no composite to review.");
        var metadata = new WpdPairReviewMetadata
        {
            Decision = result.Record.Decision,
            WarningCodes = Array.AsReadOnly(result.Warnings.Select(warning => warning.Code).ToArray()),
            Gate = result.Record.Gate,
            Tolerance = result.Record.Tolerance,
            LastResort = result.Record.LastResort,
            PhotoCorrection = result.Record.PhotoCorrection,
            PastDeadline = result.Record.PastDeadline,
            OverLine = result.Record.OverLine,
            Images = Array.AsReadOnly(result.Images.Select(image => new WpdPairReviewImage
            {
                Role = image.Role switch
                {
                    WpdV3ImageRole.Composite => "composite",
                    WpdV3ImageRole.Original => "original",
                    _ => throw new InvalidDataException("The image role is unknown.")
                },
                CameraAlias = image.CameraAlias,
                Sha256 = image.Sha256,
                Bytes = image.Bytes
            }).ToArray())
        };
        metadata.Validate();
        return metadata;
    }

    internal void Validate()
    {
        if (Decision is not ("none" or "accepted" or "acceptedWithWarnings") || Gate is null || Tolerance is null ||
            LastResort is null || !WpdCameraAgentProtocolV3.PhotoCorrectionCodes.Contains(PhotoCorrection, StringComparer.Ordinal) ||
            WarningCodes is null || WarningCodes.Count > WpdCameraAgentProtocolV3.MaximumWarnings ||
            WarningCodes.Distinct(StringComparer.Ordinal).Count() != WarningCodes.Count ||
            WarningCodes.Any(code => !WpdCameraAgentProtocolV3.WarningCodes.Contains(code, StringComparer.Ordinal)) ||
            Images is null || Images.Count > WpdCameraAgentProtocolV3.MaximumImages)
            throw new InvalidDataException("WPD pair review evidence is invalid.");

        var compositeCount = 0;
        var aliases = new HashSet<string>(StringComparer.Ordinal);
        foreach (var image in Images)
        {
            if (image is null || image.Bytes <= 0 || !WpdCameraAgentProtocolV3Codec.IsValidSha256(image.Sha256))
                throw new InvalidDataException("The image facts are incomplete.");
            if (image.Role == "composite" && image.CameraAlias is null)
            {
                ++compositeCount;
            }
            else if (image.Role != "original" || image.CameraAlias is not string alias ||
                !WpdCameraAgentProtocolV3Codec.IsValidAlias(alias) || !aliases.Add(alias))
            {
                throw new InvalidDataException("The image role or camera is invalid.");
            }
        }
        if (compositeCount != 1 || aliases.Count != 2)
            throw new InvalidDataException("A pair review requires both originals and one composite.");
    }

    internal bool SameAs(WpdPairReviewMetadata? other) =>
        other is not null && Decision == other.Decision && Gate == other.Gate && Tolerance == other.Tolerance &&
        LastResort == other.LastResort && PhotoCorrection == other.PhotoCorrection &&
        PastDeadline == other.PastDeadline && OverLine == other.OverLine &&
        WarningCodes.SequenceEqual(other.WarningCodes, StringComparer.Ordinal) && Images.SequenceEqual(other.Images);
}

internal sealed record WpdPairReview(OperatorReviewRecord Record, byte[] CompositeJpeg);

// The versions of one capture's composite (#445). Version 1 is the capture's own composite in review/; a composite remade from the
// saved photos is version 2 to 999 and lives in review-rNNNN/ next to it. The record of version 1 is Version 2 of the store's format
// and has no revision; the record of a later version is Version 3 with its revision.
internal static class WpdPairRevision
{
    internal const int First = 1;
    internal const int Minimum = 2;
    internal const int Maximum = 999;

    internal static bool IsValid(int revision) => revision is >= Minimum and <= Maximum;

    internal static bool IsKnown(int revision) => revision == First || IsValid(revision);

    internal static string ResultIdOf(string runId, int revision) =>
        revision == First ? runId : $"{runId}-r{revision:D4}";

    internal static string FolderOf(int revision) => $"review-r{revision:D4}";
}
