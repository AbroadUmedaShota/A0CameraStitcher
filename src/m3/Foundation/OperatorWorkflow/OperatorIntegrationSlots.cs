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
        "つないだ映像がまだ出ていないため押せません。映像を出す作業の後に使えます";

    public const string PositionStepDisabledReason =
        "つないだ映像がまだ出ていないため動かせません。映像を出す作業の後に使えます";

    public const string RecalibrateDisabledReason =
        "校正はまだ動きません。校正を組み込む作業の後に使えます";

    public const string UnverifiedBandLabel = "未確認";

    public const string UnverifiedBandReason =
        "合成の確かめ状態と数は、つないだ映像を出す作業の後にここへ出ます";

    public const string LevelIndicatorReason =
        "水準器は準備中です。部品を入れる作業の後に、カメラごとの傾きの向きが出ます";

    public const string LevelRowPlaceholder = "準備中";

    public const string SettingsDifferenceReason =
        "ライブを始める前に両台の設定を読む作業の後に、違いがあればここに出ます";

    public const string SeamLineDisabledReason =
        "つないだ映像が出ると選べます（今は準備中）";

    public const string UnknownActionDisabledReason = "この操作はまだ使えません";

    public const string StepFineLabel = "細かい";

    public const string StepCoarseLabel = "粗い";

    /// <summary>
    /// Each placeholder decision is always a block with its reason. W-1 has no path that permits one.
    /// </summary>
    public static OperatorActionDecision AutoAdjust() => OperatorActionDecision.Block(AutoAdjustDisabledReason);

    public static OperatorActionDecision PositionStep() => OperatorActionDecision.Block(PositionStepDisabledReason);

    public static OperatorActionDecision Recalibrate() => OperatorActionDecision.Block(RecalibrateDisabledReason);
}
