using System.Text.Json.Nodes;
using A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The Live View that runs with one body of the registered two (#460), read by the client's codec as it is. The Agent says the body that
/// was not found when the Live View started is stopped (no frame, no failure text) while the other is live, and says why in sentences that
/// name no camera. Nothing of the reader changes for it: the counts of the cameras, the presses and the codes are the fixed ones, and
/// the checks that tie the fields together stay. These tests read the samples <c>state-live-one-camera-a</c> and <c>-b</c> (the section
/// <c>liveRows</c> of the index) and the answers of the capture of one camera for them, and pin that the reader still refuses what it refused.
/// The sentences compared are the ones of the Agent's document; the screen holds none of them.
/// </summary>
static partial class WpdCameraAgentProtocolV3Tests
{
    private const string OneBodyStateRequestId = "wd-0002";

    private const string OneBodyMissingRowText =
        "登録した 2 台のうち 1 台が見つからなかったので、見つかったカメラだけでライブを映しています。2 台で撮る時は、もう 1 台をつないでから、ライブを止めて、もう一度始めてください";

    private const string OneBodyJoinedStatusText = "カメラが 1 台だけなので、つないだ映像は作れません。カメラごとの表示で確かめてください";
    private const string OneBodyAbsentText = "このカメラは、ライブを始めた時に見つかりませんでした";
    private const string OneBodyTwoOnlyReason = "カメラが 1 台だけなので押せません。1 台で撮る時は、カメラごとの表示のボタンを使ってください";

    // The two shapes: the first body only, and the second body only. The fixture, the camera that is there and the one that is not.
    private static readonly (string Sample, string Present, string Absent)[] OneBodyShapes =
    [
        ("state-live-one-camera-a.response.json", "CAM-A", "CAM-B"),
        ("state-live-one-camera-b.response.json", "CAM-B", "CAM-A"),
    ];

    private static WpdV3StateResult OneBodyState(string sample) =>
        WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(Read(sample), OneBodyStateRequestId, Registered).Value!;

    private static string OneBodyMutated(string sample, Action<JsonObject> edit) => Mutate(sample, root => edit(root["payload"]!.AsObject()));

    // The state of each shape is accepted: one camera live and the other stopped with no frame and no failure text, the fixed tables as they were,
    // the four presses that only two bodies can take refused with one sentence, and the sentences where the design puts them.
    public static Task OneBodyLiveStatesAreReadAsync()
    {
        foreach (var (sample, present, absent) in OneBodyShapes)
        {
            var state = OneBodyState(sample);
            Check.Equal(2, state.Cameras.Count);
            Check.Equal(11, state.Presses.Count);
            Check.Equal(2, state.Focus.Count);
            Check.Equal(2, state.Level.Count);

            var live = state.Cameras.Single(camera => camera.Alias == present);
            var stopped = state.Cameras.Single(camera => camera.Alias == absent);
            Check.Equal(WpdCameraState.Live, live.State);
            Check.True(live.FrameCount > 0 && live.FrameAgeMs is not null, $"{sample}: the body that is there has frames.");
            Check.Equal(WpdCameraState.Stopped, stopped.State);
            Check.Equal(0, stopped.FrameCount);
            Check.True(stopped.FrameAgeMs is null, $"{sample}: the body that was not found has no frame age.");
            Check.Equal(string.Empty, stopped.FailureText);

            // The Live View runs, so it can be stopped and cannot be started again.
            Check.True(state.Presses[(int)WpdV3Press.StopLive].Allowed, $"{sample}: StopLive is allowed.");
            Check.False(state.Presses[(int)WpdV3Press.StartLive].Allowed, $"{sample}: StartLive is refused.");

            // What only two bodies can do is refused with the one sentence, and the capture permission is the CapturePair row.
            foreach (var press in new[] { WpdV3Press.StepPosition, WpdV3Press.CapturePair, WpdV3Press.ReturnToAutomatic, WpdV3Press.AutoAdjust })
            {
                var row = state.Presses[(int)press];
                Check.False(row.Allowed, $"{sample}: {press} is refused.");
                Check.Equal(OneBodyTwoOnlyReason, row.Reason);
            }

            Check.False(state.Capture.Allowed.Allowed, $"{sample}: the capture is refused.");
            Check.Equal("compositeNotReady", state.Capture.Allowed.Code);
            Check.Equal(OneBodyTwoOnlyReason, state.Capture.Allowed.Reason);

            // The focus presses are the live body's own: the press table offers them, the row of the body that was not found says why not.
            foreach (var press in new[] { WpdV3Press.AutoFocus, WpdV3Press.FocusNear, WpdV3Press.FocusFar })
            {
                Check.True(state.Presses[(int)press].Allowed, $"{sample}: {press} is allowed for the body that is there.");
            }

            var presentFocus = state.Focus.Single(row => row.Alias == present);
            var absentFocus = state.Focus.Single(row => row.Alias == absent);
            Check.True(presentFocus.AutoFocus.Allowed && presentFocus.Near.Allowed && presentFocus.Far.Allowed, $"{sample}: the focus row of the live body is allowed.");
            foreach (var action in new[] { absentFocus.AutoFocus, absentFocus.Near, absentFocus.Far })
            {
                Check.False(action.Allowed, $"{sample}: the focus row of the body that was not found is refused.");
                Check.Equal(OneBodyAbsentText, action.Reason);
            }

            Check.Equal(WpdV3FocusStatus.Idle, absentFocus.Status);
            Check.Equal(string.Empty, absentFocus.Text);

            // The level line of the body that was not found says so; the other one is not changed by it.
            Check.Equal(OneBodyAbsentText, state.Level.Single(entry => entry.Alias == absent).Text);
            Check.False(state.Level.Single(entry => entry.Alias == present).Text == OneBodyAbsentText, $"{sample}: the live body's level line is its own.");

            // No joined picture is made: the composite is unavailable, with the unconfirmed row and one status row.
            Check.Equal(WpdV3CompositeStatus.Unavailable, state.Composite.Status);
            Check.Equal(0, state.Composite.FrameNumber);
            Check.SequenceEqual(new[] { "unconfirmed", "status" }, state.Composite.Rows.Select(row => row.Kind));
            Check.Equal(OneBodyJoinedStatusText, state.Composite.Rows[1].Text);

            // The one row that says why the Live View shows one body only.
            Check.Equal(1, state.Capture.Rows.Count);
            Check.Equal("cameraMissing", state.Capture.Rows[0].Kind);
            Check.Equal(OneBodyMissingRowText, state.Capture.Rows[0].Text);
            Check.Equal(WpdV3CaptureStatus.None, state.Capture.Status);

            // The sentences name no camera, and no hold or settings row is changed by the missing body.
            foreach (var sentence in new[] { OneBodyMissingRowText, OneBodyJoinedStatusText, OneBodyAbsentText, OneBodyTwoOnlyReason })
            {
                Check.False(WpdCameraAgentProtocolV3Codec.TextMentionsCameraAlias(sentence), $"{sample}: a sentence names a camera.");
                Check.False(WpdCameraAgentProtocolV3Codec.TextCarriesForbiddenContent(sentence), $"{sample}: a sentence carries a forbidden form.");
            }

            Check.True(state.HoldsReadable && state.Holds.Count == 0, $"{sample}: no hold is listed.");
        }

        return Task.CompletedTask;
    }

    // The reader still refuses what it refused: the missing body changes what the Agent says, not what the reader accepts.
    public static Task OneBodyLiveStatesKeepTheReadersChecksAsync()
    {
        foreach (var (sample, present, absent) in OneBodyShapes)
        {
            var presentIndex = Array.IndexOf(Registered, present);
            var absentIndex = Array.IndexOf(Registered, absent);

            void Refused(string why, Action<JsonObject> edit)
            {
                try
                {
                    Check.Throws<HardwareProtocolViolationException>(() => WpdCameraAgentProtocolV3Codec.DeserializeStateResponse(
                        OneBodyMutated(sample, edit), OneBodyStateRequestId, Registered));
                }
                catch (InvalidOperationException exception)
                {
                    throw new InvalidOperationException($"{sample}: {why}. {exception.Message}", exception);
                }
            }

            // A reason with a camera name in it.
            Refused("a press reason that names a camera is refused", payload => payload["presses"]![(int)WpdV3Press.StepPosition]!["reason"] = $"{absent} は押せません");
            Refused("a focus reason that names a camera is refused", payload => payload["focus"]![absentIndex]!["autoFocus"]!["reason"] = $"{absent} は見つかりませんでした");
            Refused("a row that names a camera is refused", payload => payload["capture"]!["rows"]![0]!["text"] = $"{absent} が見つかりませんでした");
            Refused("a level line that names a camera is refused", payload => payload["level"]![absentIndex]!["text"] = $"{absent} は見つかりませんでした");

            // The estimate button is for a Live View of every camera.
            Refused("AutoAdjust allowed with one body stopped is refused", payload =>
            {
                payload["presses"]![(int)WpdV3Press.AutoAdjust]!["allowed"] = true;
                payload["presses"]![(int)WpdV3Press.AutoAdjust]!["reason"] = string.Empty;
            });

            // The focus presses are for a camera that is live.
            Refused("a focus press allowed for the stopped body is refused", payload =>
            {
                payload["focus"]![absentIndex]!["autoFocus"]!["allowed"] = true;
                payload["focus"]![absentIndex]!["autoFocus"]!["reason"] = string.Empty;
            });

            // The cameras are exactly the registered ones, and the capture permission is the CapturePair row.
            Refused("a state that lists one camera is refused", payload => payload["cameras"]!.AsArray().RemoveAt(absentIndex));
            Refused("a capture permission that is not the CapturePair row is refused", payload => payload["capture"]!["allowed"]!["reason"] = "別の文です");
            Refused("a code that is not one of the capture codes is refused", payload => payload["capture"]!["allowed"]!["code"] = "cameraMissing");
            Refused("a frame age on a stopped body with no frame is refused", payload => payload["cameras"]![absentIndex]!["frameAgeMs"] = 10);
            Refused("a failure text on a stopped body is refused", payload => payload["cameras"]![absentIndex]!["failureText"] = "止まりました");

            // The body that is there is read as it was: its frames are not touched by any of this.
            Check.True(OneBodyState(sample).Cameras[presentIndex].FrameCount > 0, $"{sample}: the live body keeps its frames.");
        }

        return Task.CompletedTask;
    }

    // The capture of one camera lists the body that is there only, and the press for the body that was not found is refused with compositeNotReady.
    public static Task OneBodyLiveCaptureOneIsReadAsync()
    {
        var hello = Hello();
        foreach (var (answerFile, present) in new[] { ("one-camera-subset-camera-a.response.json", "CAM-A"), ("one-camera-subset.response.json", "CAM-B") })
        {
            var reply = WpdCameraAgentProtocolV3Codec.DeserializeOneCameraCaptureResponse(Read(answerFile), OneCameraRequestId, Registered);
            Check.True(reply.Succeeded, $"{answerFile}: the answer is accepted.");
            var button = reply.Value!.Buttons.Single();
            Check.Equal(present, button.Alias);
            Check.True(button.CaptureAllowed && button.CaptureReason.Length == 0, $"{answerFile}: the body that is there can be captured.");
        }

        foreach (var (name, absent) in new[] { ("one-camera-refuse-camera-missing-b", "CAM-B"), ("one-camera-refuse-camera-missing-a", "CAM-A") })
        {
            var request = Node(name + ".request.json");
            var payload = request["payload"]!.AsObject();
            Check.Equal("CaptureOne", payload["press"]!.GetValue<string>());
            Check.Equal(absent, payload["cameraAlias"]!.GetValue<string>());
            var requestId = request["requestId"]!.GetValue<string>();
            var pressId = payload["pressId"]!.GetValue<string>();
            var serial = payload["seenSerial"]!.GetValue<int>();

            // The client writes the press for the camera that was not found as it writes it for any camera: nothing of the state is in it.
            Check.Equal(
                Compact(Read(name + ".request.json")),
                WpdCameraAgentProtocolV3Codec.CreateCaptureOnePressRequest(requestId, pressId, absent, serial, Registered));

            var sent = new WpdV3PressResult { Press = WpdV3Press.CaptureOne, PressId = pressId, CameraAlias = absent, SeenSerial = serial };
            var refused = WpdCameraAgentProtocolV3Codec.DeserializePressResponse(Read(name + ".response.json"), requestId, sent, hello);
            Check.False(refused.Succeeded, $"{name}: the press is refused.");
            Check.Equal("PressNotAllowed", refused.Refusal!.ResultCode);
            Check.Equal("compositeNotReady", refused.Refusal.Code!);
            Check.Equal(hello.PressRefusals.Single(row => row.Code == "compositeNotReady").Text, refused.Refusal.Text!);
        }

        return Task.CompletedTask;
    }
}
