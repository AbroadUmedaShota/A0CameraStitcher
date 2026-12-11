namespace A0CameraStitcher.M3.Foundation.Hardware;

// The types of the preview of the seam crops of the result screen of a0.camera-agent.wpd-dual.v3 (#446): what a view model holds of the
// answer to `resultPreview` (the result the answer belongs to, the number of the preview it speaks of, what the Agent is doing, the
// sentences, and, when the preview is shown and a crop was asked for, the crop as a picture). They carry what the Agent said, in the order
// and with the sentences of the Agent, and nothing else: no crop of their own and no sentence of their own. The checks that the answer
// decides alone are made by WpdCameraAgentProtocolV3Codec when the answer is read (the file WpdCameraAgentProtocolV3ResultPreview.cs).

/// <summary>
/// What the Agent is doing for the preview. <c>None</c>: nothing to show (the position is the one of the saved version, or the adjustment
/// is not offered). <c>Loading</c>: the saved photos are being read. <c>Drawing</c>: the crops are being drawn. <c>Shown</c>: the crops of
/// the number of the answer are there. <c>Failed</c>: they could not be drawn. The enum keeps the order of the wire words.
/// </summary>
public enum WpdV3ResultPreviewStatus
{
    None,
    Loading,
    Drawing,
    Shown,
    Failed,
}

/// <summary>
/// One drawn crop: where it is in the saved picture (the place of the crop of the seam view of the same version, in the same type) and
/// its JPEG. The width and the height of <paramref name="Place"/> are the size of the JPEG, and the JPEG is shown at that size.
/// </summary>
public sealed record WpdV3ResultPreviewCrop(WpdV3SeamViewCrop Place, byte[] Jpeg);

/// <summary>
/// The answer to <c>resultPreview</c> (#446). The app shows it as it is: it draws no crop and makes no sentence. A crop is there only for a
/// shown preview, only when its slot was asked for, and only for the number that was asked for.
/// </summary>
/// <param name="RunId">The run of the result on the screen; null when the state has no ended result.</param>
/// <param name="Revision">The version on the screen, 1 being the capture's own composite; null exactly when <paramref name="RunId"/> is null.</param>
/// <param name="PreviewSerial">The number of the preview that the status and the crop speak of.</param>
/// <param name="Status">What the Agent is doing.</param>
/// <param name="Rows">The sentences to show, in the order of the Agent.</param>
/// <param name="Crop">The crop that was asked for; null when no slot was asked for or no preview of that number is shown.</param>
public sealed record WpdV3ResultPreview(
    string? RunId,
    int? Revision,
    int PreviewSerial,
    WpdV3ResultPreviewStatus Status,
    IReadOnlyList<string> Rows,
    WpdV3ResultPreviewCrop? Crop);
