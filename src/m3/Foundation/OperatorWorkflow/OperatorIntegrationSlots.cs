namespace A0CameraStitcher.M3.Foundation;

/// <summary>
/// The words of the placeholders that the operator screen shows for the joined-video work
/// (auto adjust, hand adjust, level indicator, left/right setting difference, calibration)
/// until each part is wired in. Every reason a placeholder gives lives here and nowhere else:
/// when a part is wired in, the entry is removed in the same change that makes it work.
/// Nothing in this table enables anything; it only explains why a control is off.
/// </summary>
public static class OperatorIntegrationSlots
{
    public const string AutoAdjustDisabledReason =
        "自動で位置を合わせる機能は、まだ入っていません。今は押せません";

    public const string PositionStepDisabledReason =
        "位置を手で直す機能は、まだ入っていません。今は動かせません";

    public const string RecalibrateDisabledReason =
        "校正の機能は、まだ入っていません。今は押せません";

    public const string UnverifiedBandLabel = "合成は未確認";

    public const string UnverifiedBandReason =
        "ライブで合成を見る機能は、まだ入っていません。入ると、確認済みかどうかとずれの大きさがここに出ます";

    public const string LevelIndicatorReason =
        "水準器は、まだ入っていません。入ると、カメラごとの傾きの向きがここに出ます";

    public const string LevelRowPlaceholder = "まだ入っていません";

    public const string SettingsDifferenceReason =
        "左右のカメラの設定の違いを調べる機能は、まだ入っていません。入ると、違いがあればここに出ます";

    public const string SeamLineDisabledReason =
        "つないだ映像を表示している時だけ、継ぎ目の線を出せます";

    public const string SeamLineLiveStopped = "ライブが止まっているので、継ぎ目の線は出せません";
    public const string SeamLineWaitingForPicture = "つないだ映像がまだ出ていないので、継ぎ目の線は出せません";

    public const string OverlapBandDisabledReason =
        "つないだ映像を表示している時だけ、重なりの範囲を出せます";

    public const string OverlapBandLiveStopped = "ライブが止まっているので、重なりの範囲は出せません";
    public const string OverlapBandWaitingForPicture = "つないだ映像がまだ出ていないので、重なりの範囲は出せません";
    public const string OverlapBandUnsupported = "このカメラ用プログラムでは、重なりの範囲は出せません";

    public const string UnknownActionDisabledReason = "この操作はまだ使えません";

    public const string StepFineLabel = "細かい";

    public const string StepCoarseLabel = "粗い";

    public const string StepPixelLabel = "最小";

    /// <summary>
    /// Each placeholder decision is always a block with its reason. No path permits one yet.
    /// </summary>
    public static OperatorActionDecision AutoAdjust() => OperatorActionDecision.Block(AutoAdjustDisabledReason);

    public static OperatorActionDecision PositionStep() => OperatorActionDecision.Block(PositionStepDisabledReason);

    public static OperatorActionDecision Recalibrate() => OperatorActionDecision.Block(RecalibrateDisabledReason);
}
