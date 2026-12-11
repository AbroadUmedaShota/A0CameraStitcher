using System.Text.Json;

namespace A0CameraStitcher.M3.Foundation.Hardware;

// The preview of the seam crops of the result screen of a0.camera-agent.wpd-dual.v3 (#446): the operation `resultPreview` that asks for the
// state of the preview the Agent draws for the hand amount entered on the result screen and, once it is shown, for one crop of it as a
// picture. The names of the operation and of its answer are with the other names of the agreement in WpdCameraAgentProtocolV3.cs; the
// writer of the request and the reader of the answer are here.
//
// The reader makes the checks that the answer decides alone: the types, the ranges, the sentences, the picture of the crop, and the rules
// that tie one field of the answer to another (the result there or not, the crop only for a shown preview). A reader that is told which
// crop and which number were asked for also holds the crop to them: the Agent never returns a picture of another number.

public static partial class WpdCameraAgentProtocolV3Codec
{
    private static readonly string[] ResultPreviewStatusWords = ["none", "loading", "drawing", "shown", "failed"];

    // ---- the request ---------------------------------------------------------------------------------

    /// <summary>
    /// The state of the preview of an Agent built with it (#446), and one crop of it when <paramref name="slot"/> is given. It carries the crop
    /// that is asked for (null: none) and the number of the preview the screen waits for; there is no field for a position or a picture.
    /// </summary>
    public static string CreateResultPreviewRequest(string requestId, WpdV3SeamCropSlot? slot, int previewSerial)
    {
        ValidateResultPreviewRequest(slot, previewSerial);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.ResultPreview, writer =>
        {
            if (slot is null)
            {
                writer.WriteNull("slot");
            }
            else
            {
                writer.WriteString("slot", WpdCameraAgentProtocolV3.SeamCropSlots[(int)slot.Value]);
            }

            writer.WriteNumber("previewSerial", previewSerial);
        });
    }

    /// <summary>
    /// The checks of a request before anything is written: the slot is one of the three of the seam view, the number is not negative. A
    /// violation is thrown with the code the Agent would refuse with.
    /// </summary>
    public static void ValidateResultPreviewRequest(WpdV3SeamCropSlot? slot, int previewSerial)
    {
        if (slot is not null && !Enum.IsDefined(slot.Value))
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, "The slot of a preview request is top, middle, bottom or none.");
        }

        if (previewSerial < 0)
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, "The preview serial is a whole number from 0 to 2,147,483,647.");
        }
    }

    // ---- the answer ----------------------------------------------------------------------------------

    /// <summary>
    /// Reads the answer to <c>resultPreview</c> (#446). An Agent built without it refuses with <c>UnsupportedOperation</c>, which is
    /// returned as a refusal: the app then shows the saved crops only. An answer that breaks one rule is a violation, and no part of it is
    /// handed on.
    /// </summary>
    public static WpdV3Reply<WpdV3ResultPreview> DeserializeResultPreviewResponse(string json, string requestId)
    {
        using var envelope = ParseEnvelope(json, requestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3ResultPreview>.Refused(ReadRefusal(envelope, ResultPreviewRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.ResultPreview);
        return WpdV3Reply<WpdV3ResultPreview>.Accepted(ReadResultPreview(envelope.Payload));
    }

    /// <summary>
    /// The same, for the request that asked for <paramref name="askedSlot"/> and <paramref name="askedSerial"/>: a crop is there only when a
    /// slot was asked for, is the crop of that slot, and belongs to the number that was asked for. A crop of another slot or of another
    /// number is a violation.
    /// </summary>
    public static WpdV3Reply<WpdV3ResultPreview> DeserializeResultPreviewResponse(
        string json,
        string requestId,
        WpdV3SeamCropSlot? askedSlot,
        int askedSerial)
    {
        ValidateResultPreviewRequest(askedSlot, askedSerial);
        var reply = DeserializeResultPreviewResponse(json, requestId);
        if (reply.Value?.Crop is { } crop &&
            (askedSlot is null || crop.Place.Slot != askedSlot.Value || reply.Value.PreviewSerial != askedSerial))
        {
            throw Violation("InvalidPayload", "The preview crop is not the crop and the preview that were asked for.");
        }

        return reply;
    }

    private static WpdV3ResultPreview ReadResultPreview(JsonElement element)
    {
        var fields = ReadExactObject(element, "runId", "revision", "previewSerial", "status", "rows", "crop");

        // The run and the version are there together or not at all.
        var hasRun = fields["runId"].ValueKind != JsonValueKind.Null;
        if (hasRun != (fields["revision"].ValueKind != JsonValueKind.Null))
        {
            throw Violation("InvalidPayload", "The run and the version of the preview answer are there together or not at all.");
        }

        string? runId = null;
        int? revision = null;
        if (hasRun)
        {
            runId = ReadString(fields["runId"], "runId");
            if (!IsValidRunId(runId))
            {
                throw Violation("InvalidPayload", "The run ID is not run-<digits>-<digits>.");
            }

            revision = ReadInt(fields["revision"], "revision");
            if (revision is < 1 or > WpdCameraAgentProtocolV3.MaximumResultRevision)
            {
                throw Violation("InvalidPayload", "The version of the preview answer is not a whole number from 1 to 999.");
            }
        }

        var previewSerial = ReadInt(fields["previewSerial"], "previewSerial");
        if (previewSerial < 0)
        {
            throw Violation("InvalidPayload", "The preview serial is negative.");
        }

        var status = (WpdV3ResultPreviewStatus)ReadChoice(fields["status"], "status", ResultPreviewStatusWords);
        var rowElements = ReadArray(fields["rows"], "rows");
        if (rowElements.Count > WpdCameraAgentProtocolV3.MaximumCompositeRows)
        {
            throw Violation("InvalidPayload", "The preview answer has more rows than the limit.");
        }

        var rows = new List<string>(rowElements.Count);
        foreach (var rowElement in rowElements)
        {
            rows.Add(ReadDisplayText(rowElement, "rows", allowEmpty: false));
        }

        var crop = fields["crop"].ValueKind == JsonValueKind.Null ? null : ReadResultPreviewCrop(fields["crop"]);

        // The rules that tie one field to another, the ones of CheckWpdAgentV3ResultPreview of the Agent's own codec.
        if (!hasRun && (status != WpdV3ResultPreviewStatus.None || rows.Count > 0 || crop is not null))
        {
            throw Violation("InvalidPayload", "A preview answer without a result shows nothing and says nothing.");
        }

        if (crop is not null && status != WpdV3ResultPreviewStatus.Shown)
        {
            throw Violation("InvalidPayload", "A crop is there while no preview is shown.");
        }

        return new WpdV3ResultPreview(runId, revision, previewSerial, status, Array.AsReadOnly(rows.ToArray()), crop);
    }

    // The crop and its picture. Everything cheap is checked first, so that a picture that breaks the agreement is not decoded and never
    // reaches an image decoder.
    private static WpdV3ResultPreviewCrop ReadResultPreviewCrop(JsonElement element)
    {
        var fields = ReadExactObject(
            element, "slot", "left", "top", "width", "height", "seamIndex", "label", "frameBytes", "frameBase64");
        const int limit = WpdCameraAgentProtocolV3.MaximumSeamViewDimension;
        var slot = ReadChoice(fields["slot"], "slot", WpdCameraAgentProtocolV3.SeamCropSlots);
        var left = ReadSeamNumber(fields["left"], "left", 0, limit);
        var top = ReadSeamNumber(fields["top"], "top", 0, limit);
        var width = ReadSeamNumber(fields["width"], "width", 1, WpdCameraAgentProtocolV3.MaximumFrameDimension);
        var height = ReadSeamNumber(fields["height"], "height", 1, WpdCameraAgentProtocolV3.MaximumFrameDimension);
        if ((long)left + width > limit || (long)top + height > limit)
        {
            throw Violation("InvalidPayload", "The place of a preview crop is out of range.");
        }

        var seamIndex = ReadSeamNumber(fields["seamIndex"], "seamIndex", 0, limit);
        if (seamIndex >= width)
        {
            throw Violation("InvalidPayload", "The seam column of a preview crop is outside the crop.");
        }

        var label = ReadDisplayText(fields["label"], "label", allowEmpty: false);
        var frameBytes = ReadSeamNumber(fields["frameBytes"], "frameBytes", 4, WpdCameraAgentProtocolV3.MaximumFrameBytes);
        var base64 = ReadString(fields["frameBase64"], "frameBase64");
        if (base64.Length != EncodedLength(frameBytes) || !IsStandardBase64(base64))
        {
            throw Violation("InvalidPayload", "The picture of a preview crop is not standard base64 of the declared length.");
        }

        byte[] jpeg;
        try
        {
            jpeg = Convert.FromBase64String(base64);
        }
        catch (FormatException exception)
        {
            throw Violation("InvalidPayload", "The picture of a preview crop is not valid base64.", exception);
        }

        if (jpeg.Length != frameBytes ||
            jpeg[0] != 0xFF || jpeg[1] != 0xD8 ||
            jpeg[^2] != 0xFF || jpeg[^1] != 0xD9)
        {
            throw Violation("InvalidPayload", "The picture of a preview crop is not a JPEG of the declared length (SOI and EOI).");
        }

        var place = new WpdV3SeamViewCrop
        {
            Slot = (WpdV3SeamCropSlot)slot,
            Left = left,
            Top = top,
            Width = width,
            Height = height,
            SeamIndex = seamIndex,
            Label = label,
        };
        return new WpdV3ResultPreviewCrop(place, jpeg);
    }
}
