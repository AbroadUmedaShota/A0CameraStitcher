using System.Text.Json;

namespace A0CameraStitcher.M3.Foundation.Hardware;

// The put-away of the result screen of a0.camera-agent.wpd-dual.v3 (#449): the optional press `DismissResult`, sent once when a person
// puts the result on the screen away with the retake button. It tells the Agent that the press happened and nothing else: whether Live
// View starts after it is decided by the Agent alone. The names of the press and the codes of the press are with the other names of the
// agreement in WpdCameraAgentProtocolV3.cs; the writer of the press and the reader of the acceptance are here.

public static partial class WpdCameraAgentProtocolV3Codec
{
    /// <summary>
    /// The press of the put-away. Written only for a person's press. It carries the run of the result that was on the screen and no other
    /// field: the Agent takes everything else from its own state.
    /// </summary>
    public static string CreateDismissResultPressRequest(string requestId, string pressId, WpdV3DismissResultPress press)
    {
        ValidateDismissResultPress(press);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV3.PressNames.DismissResult);
            writer.WriteString("pressId", pressId);
            writer.WriteString("runId", press.RunId);
        });
    }

    /// <summary>
    /// The checks of a DismissResult press before anything is written: the run has its form. A violation is thrown with the code the Agent
    /// would refuse with.
    /// </summary>
    public static void ValidateDismissResultPress(WpdV3DismissResultPress press)
    {
        ArgumentNullException.ThrowIfNull(press);
        RequireDismissResultShape(press);
    }

    private static void RequireDismissResultShape(WpdV3DismissResultPress press)
    {
        if (!IsValidRunId(press.RunId))
        {
            throw Violation(
                WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType,
                "A DismissResult press has a run of the form run-<digits>-<digits>.");
        }
    }

    private static bool DismissResultShapeIsValid(WpdV3DismissResultPress press)
    {
        try
        {
            RequireDismissResultShape(press);
            return true;
        }
        catch (HardwareProtocolViolationException)
        {
            return false;
        }
    }

    // The fields of the payload of a DismissResult press, in the order they are written. The acceptance repeats them.
    private static string[] DismissResultFieldNames() => ["press", "pressId", "runId"];

    // The acceptance of a DismissResult press repeats the press: the run.
    private static bool DismissResultAnswerDiffers(Dictionary<string, JsonElement> fields, WpdV3DismissResultPress sent) =>
        !string.Equals(ReadString(fields["runId"], "runId"), sent.RunId, StringComparison.Ordinal);
}
