namespace A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// Turns the composite result of a version four state into the version three result that the pair review takes
/// (the pair review service and the review record keep the version three types). Every field is copied and
/// nothing is judged or rewritten: the rows, the choices and the warning sentences stay the Agent's own words, and a
/// code or a name that version three does not know is refused rather than mapped to another.
/// </summary>
/// <remarks>
/// The purpose of the capture is not part of a result (it belongs to the capture), so it is not carried over: the
/// review record does not keep it. The numbers of the gate and the tolerance are decimal in version four and double in
/// the review record; they are converted as they stand, with no comparison and no rounding by this class.
/// </remarks>
public static class WpdCameraAgentV4ReviewResult
{
    public static WpdV3CaptureResult ToReviewResult(WpdV4CaptureResult result)
    {
        ArgumentNullException.ThrowIfNull(result);
        return new WpdV3CaptureResult
        {
            RunId = result.RunId,
            Kind = result.Kind switch
            {
                WpdV4ResultKind.Composite => WpdV3ResultKind.Composite,
                WpdV4ResultKind.OriginalsOnly => WpdV3ResultKind.OriginalsOnly,
                WpdV4ResultKind.None => WpdV3ResultKind.None,
                _ => throw Unknown(nameof(result.Kind)),
            },
            CameraSide = result.CameraSide switch
            {
                WpdV4CameraSide.NotSent => WpdV3CameraSide.NotSent,
                WpdV4CameraSide.Complete => WpdV3CameraSide.Complete,
                WpdV4CameraSide.Deadline => WpdV3CameraSide.Deadline,
                WpdV4CameraSide.Failed => WpdV3CameraSide.Failed,
                WpdV4CameraSide.Uncertain => WpdV3CameraSide.Uncertain,
                _ => throw Unknown(nameof(result.CameraSide)),
            },
            Rows = Array.AsReadOnly(result.Rows.Select(row => new WpdV3Row { Kind = row.Kind, Text = row.Text }).ToArray()),
            Choices = Array.AsReadOnly(result.Choices.Select(choice => choice switch
            {
                WpdV4Choice.Retake => WpdV3Choice.Retake,
                WpdV4Choice.Output => WpdV3Choice.Output,
                WpdV4Choice.Calibrate => WpdV3Choice.Calibrate,
                _ => throw Unknown(nameof(result.Choices)),
            }).ToArray()),
            Warnings = Array.AsReadOnly(result.Warnings.Select(warning => new WpdV3Warning
            {
                Code = warning.Code,
                Text = warning.Text,
            }).ToArray()),
            Record = new WpdV3Record
            {
                Decision = result.Record.Decision,
                Gate = result.Record.Gate is { } gate
                    ? new WpdV3Gate { MaxPx = gate.MaxPx is { } max ? (double)max : null, LinePx = (double)gate.LinePx }
                    : null,
                Tolerance = result.Record.Tolerance is { } tolerance
                    ? new WpdV3Tolerance { Px = (double)tolerance.Px, Source = tolerance.Source }
                    : null,
                LastResort = result.Record.LastResort,
                PhotoCorrection = result.Record.PhotoCorrection,
                PastDeadline = result.Record.PastDeadline,
                OverLine = result.Record.OverLine,
            },
            Images = Array.AsReadOnly(result.Images.Select(image => new WpdV3Image
            {
                Role = image.Role switch
                {
                    WpdV4ImageRole.Composite => WpdV3ImageRole.Composite,
                    WpdV4ImageRole.Original => WpdV3ImageRole.Original,
                    _ => throw Unknown(nameof(image.Role)),
                },
                CameraAlias = image.CameraAlias,
                Sha256 = image.Sha256,
                Bytes = image.Bytes,
            }).ToArray()),
            SeamColumn = result.SeamColumn,
        };
    }

    private static InvalidDataException Unknown(string field) =>
        new($"The result has a value of '{field}' that the review does not know.");
}
