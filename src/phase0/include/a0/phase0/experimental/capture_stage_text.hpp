#pragma once

#include "a0/phase0/experimental/wpd_camera_agent_v2_text.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_text.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental::capture_stage_text {

struct Row {
    std::string_view kind;
    std::string text;
};

struct Confirmation {
    std::string text;
    std::string_view accept;
    std::string_view cancel;
};

enum class HoldKind { PowerCycle, CardCheck, RecordsMissing, RegistrationChanged, UnknownRecord };
enum class HoldCause {
    InFlight, ImportIncomplete, ShutterUncertain, ObjectAfterFailure, ObjectAtPreflight, CardImage, RecordUnreadable
};
enum class HoldRecovery { Standard, PowerCycleAndCardCheck };

struct HoldText {
    std::array<Row, 2> rows;
    std::array<Row, 2> result_rows;
    std::string action;
    Confirmation confirm;
};

namespace detail {

[[nodiscard]] inline HoldText Hold(std::string reason, std::string preparation, std::string result,
    std::string action, Confirmation confirmation) {
    return {{{{"holdReason", reason}, {"holdAction", std::move(preparation)}}},
        {{{"holdReason", std::move(reason)}, {"holdAction", std::move(result)}}},
        std::move(action), std::move(confirmation)};
}

[[nodiscard]] inline HoldText HoldWithCombinedRecovery(
    std::string reason, std::string_view alias, std::string_view confirmation_effect) {
    const bool group = alias.empty();
    const auto power = group ? std::string("対象のカメラすべての電源") : std::string(alias) + " の電源";
    const auto card = group ? std::string("各カメラ本体でカードの中") : std::string(alias) + " の本体でカードの中";
    const auto action = power + "を入れ直し、カードの中を確かめました";
    const auto steps = (group ? "前の登録で保留が残ったカメラも含め、" : "") + power +
        "を切って入れ直し、" + card + "を確かめ";
    constexpr auto still_held = "両方を済ませるまで撮影できません。";
    return Hold(std::move(reason),
        steps + "てから、下のボタンを押してください。" + still_held,
        steps + "てから、準備の画面の『" + action + "』を押してください。" + still_held,
        action,
        {steps + "ましたか。" + std::string(confirmation_effect) + "このアプリはカードの写真を消しません。",
            "両方済ませた", "まだ"});
}

[[nodiscard]] constexpr std::string_view PowerCycleReason(HoldCause cause) {
    switch (cause) {
    case HoldCause::InFlight: return "前の撮影が終わったか確かめられません。カメラの中に写真が残っているかもしれません。";
    case HoldCause::ImportIncomplete: return "前の撮影で写真を取り込みきれませんでした。カメラの中に写真が残っているかもしれません。";
    case HoldCause::ShutterUncertain: return "シャッターを送った後、結果が分かりませんでした。カメラの中に写真が残っているかもしれません。";
    case HoldCause::ObjectAfterFailure: return "撮影の後に写真が残っている知らせがありました。カメラの中に写真が残っているかもしれません。";
    case HoldCause::ObjectAtPreflight: return "カメラに前の写真の知らせが残っていました。カメラの中に写真が残っているかもしれません。";
    case HoldCause::RecordUnreadable: return "撮影を止める記録の中身が読めません。止まっている物として扱います。";
    case HoldCause::CardImage: return {};
    }
    return {};
}

} // namespace detail

// Camera holds carry a registered alias and a cause. Group holds carry neither.
// The current hold record supplies the recovery required by the release check.
[[nodiscard]] inline std::optional<HoldText> DescribeHold(
    HoldKind kind, std::optional<HoldCause> cause = std::nullopt, std::string_view alias = {},
    HoldRecovery recovery = HoldRecovery::Standard) {
    if (kind == HoldKind::PowerCycle || kind == HoldKind::CardCheck) {
        if (!cause || !IsWpdAgentCameraAlias(alias)) return std::nullopt;
        const std::string camera(alias);
        if (kind == HoldKind::PowerCycle) {
            const auto reason = detail::PowerCycleReason(*cause);
            if (reason.empty()) return std::nullopt;
            if (recovery == HoldRecovery::PowerCycleAndCardCheck) {
                return detail::HoldWithCombinedRecovery(camera + ": " + std::string(reason), alias,
                    "押すと、このカメラの止めを解きます。");
            }
            const auto action = camera + " の電源を入れ直しました";
            const auto instruction = camera + " の電源を切って入れ直してから、";
            return detail::Hold(camera + ": " + std::string(reason),
                instruction + "下のボタンを押してください。押すまで撮影はできません。",
                instruction + "準備の画面の『" + action + "』を押してください。押すまで撮影はできません。",
                action,
                {camera + " の電源を切って入れ直しましたか。押すと、この止めを解いて撮影できるようにします。",
                    "入れ直した", "まだ"});
        }
        if (*cause != HoldCause::CardImage && *cause != HoldCause::RecordUnreadable) return std::nullopt;
        const auto action = camera + " のカードを確かめました";
        const auto reason = *cause == HoldCause::CardImage
            ? "カードに記録したと知らせてきました。カードに写真が残っています。"
            : detail::PowerCycleReason(*cause);
        if (recovery == HoldRecovery::PowerCycleAndCardCheck) {
            return detail::HoldWithCombinedRecovery(camera + ": " + std::string(reason), alias,
                "押すと、このカメラの止めを解きます。");
        }
        return detail::Hold(camera + ": " + std::string(reason),
            "本体で記録先の設定とカードの中を確かめてから、下のボタンを押してください。このアプリはカードの写真を消しません。",
            "本体で記録先の設定とカードの中を確かめてから、準備の画面の『" + action +
                "』を押してください。このアプリはカードの写真を消しません。",
            action,
            {"本体で記録先の設定とカードの中を確かめましたか。このアプリはカードの写真を消しません。",
                "確かめた", "まだ"});
    }

    if (cause || !alias.empty()) return std::nullopt;
    constexpr auto action = "両方の電源を入れ直しました";
    constexpr auto suggested_action = "両方のカメラの電源を入れ直してから、下のボタンを押してください。";
    constexpr auto result_action = "両方のカメラの電源を入れ直してから、準備の画面の『両方の電源を入れ直しました』を押してください。";
    const auto describe_group = [&](std::string reason, std::string preparation, std::string result,
                                    std::string_view confirmation_effect) {
        if (recovery == HoldRecovery::PowerCycleAndCardCheck) {
            return detail::HoldWithCombinedRecovery(std::move(reason), {}, confirmation_effect);
        }
        return detail::Hold(std::move(reason), std::move(preparation), std::move(result), action,
            {"両方のカメラの電源を切って入れ直しましたか。" + std::string(confirmation_effect), "入れ直した", "まだ"});
    };
    switch (kind) {
    case HoldKind::RecordsMissing:
        return describe_group("撮影を止める記録の置き場が見つかりません。", suggested_action, result_action,
            "押すと、撮影を止める記録を作り直します。");
    case HoldKind::RegistrationChanged:
        return describe_group("カメラを登録し直した後に、前の撮影の止めが残っています。",
            std::string(suggested_action) + "押すまで撮影はできません。", result_action,
            "押すと、止めを解いて今の登録で新しく作ります。");
    case HoldKind::UnknownRecord:
        return describe_group("撮影を止める記録の置き場に、このアプリが知らない物があります。",
            std::string(suggested_action) + "押すと、知らない物を脇へ移します（消しません）。",
            std::string(result_action) + "押すと、知らない物を脇へ移します（消しません）。",
            "押すと、知らない記録を脇へ移します。消しません。");
    default: return std::nullopt;
    }
}

enum class SettingsStatus { Unread, NotApproved, Approved, Mismatch };
enum class SettingDifference { ExposureMode, IsoAuto, Iso, ShutterSpeed, Aperture, WhiteBalance, Metering };

struct SettingsSummary {
    std::uint32_t iso{};
    std::uint32_t shutter_seconds_numerator{};
    std::uint32_t shutter_seconds_denominator{};
    std::uint32_t aperture_hundredths{};
    std::string white_balance{};
    std::string metering{};

    [[nodiscard]] bool Valid() const noexcept {
        return iso != 0 && shutter_seconds_numerator != 0 && shutter_seconds_denominator != 0 && aperture_hundredths != 0;
    }
};

struct SettingsPairSummary {
    SettingsSummary left;
    SettingsSummary right;
    std::vector<SettingDifference> differences;
};

struct SettingsText {
    std::vector<Row> rows;
    std::string_view action;
    Confirmation confirm;
};

namespace detail {

[[nodiscard]] constexpr std::string_view DifferenceName(SettingDifference difference) {
    switch (difference) {
    case SettingDifference::ExposureMode: return "露出のモード";
    case SettingDifference::IsoAuto: return "ISO の自動設定";
    case SettingDifference::Iso: return "ISO";
    case SettingDifference::ShutterSpeed: return "シャッター";
    case SettingDifference::Aperture: return "絞り";
    case SettingDifference::WhiteBalance: return "ホワイトバランス";
    case SettingDifference::Metering: return "測光";
    }
    return {};
}

[[nodiscard]] inline std::string ApertureText(std::uint32_t hundredths) {
    auto text = std::to_string(hundredths / 100);
    const auto decimal = hundredths % 100;
    if (decimal == 0) return text;
    text += '.';
    text += static_cast<char>('0' + decimal / 10);
    if (decimal % 10 != 0) text += static_cast<char>('0' + decimal % 10);
    return text;
}

[[nodiscard]] inline std::string ExposureSummaryText(const SettingsSummary& summary) {
    auto shutter = std::to_string(summary.shutter_seconds_numerator);
    if (summary.shutter_seconds_denominator != 1) {
        shutter += '/';
        shutter += std::to_string(summary.shutter_seconds_denominator);
    }
    return "ISO " + std::to_string(summary.iso) + "・シャッター " + shutter +
        "・絞り f/" + ApertureText(summary.aperture_hundredths);
}

[[nodiscard]] inline std::string CameraSettingsText(std::string_view side, const SettingsSummary& summary) {
    return std::string(side) + "（" + ExposureSummaryText(summary) + "・ホワイトバランス " +
        summary.white_balance + "・測光 " + summary.metering + "）";
}

} // namespace detail

[[nodiscard]] inline std::optional<Row> DescribeSettingsWarning(const SettingsPairSummary& pair) {
    std::string names;
    for (const auto item : pair.differences) {
        const auto name = detail::DifferenceName(item);
        if (name.empty()) return std::nullopt;
        if (!names.empty()) names += "・";
        names += name;
    }
    if (names.empty()) return std::nullopt;
    return Row{"settingsWarning", "警告　左右で " + names + " が違います。色や明るさが異なる場合があります。"};
}

[[nodiscard]] inline std::optional<SettingsText> DescribeSettings(SettingsStatus status,
    std::optional<SettingsSummary> summary = std::nullopt,
    std::optional<SettingDifference> difference = std::nullopt,
    const SettingsPairSummary* pair = nullptr,
    // The words before the settings of `pair->left` and of `pair->right`. The defaults are today's; for another placement the caller gives
    // the word of the side where that body sits (rig_layout_text.hpp BodyCameraWords).
    std::string_view left_word = "左", std::string_view right_word = "右") {
    SettingsText result{{}, "この設定で承認",
        {"読んだ撮影の設定を承認しますか。承認した後に設定が変わった時は、撮影の結果に警告が出ます。",
            "承認する", "やめる"}};
    switch (status) {
    case SettingsStatus::Unread:
        result.rows.push_back({"settingsUnread", "撮影の設定は、撮影を押した時に読みます"});
        return result;
    case SettingsStatus::Mismatch:
        if (difference) {
            const auto name = detail::DifferenceName(*difference);
            if (name.empty()) return std::nullopt;
            result.rows.push_back({"settingsRead", "撮影の設定: 2 台で違います（" + std::string(name) + " が違います）"});
        } else {
            result.rows.push_back({"settingsRead", "撮影の設定: 2 台で違います"});
        }
        result.rows.push_back({"settingsNotice", "2 台を同じ設定にしてから、もう一度撮影してください。"});
        return result;
    case SettingsStatus::NotApproved:
    case SettingsStatus::Approved: break;
    default: return std::nullopt;
    }
    if (pair) {
        if (!pair->left.Valid() || !pair->right.Valid() ||
            pair->left.white_balance.empty() || pair->left.metering.empty() ||
            pair->right.white_balance.empty() || pair->right.metering.empty()) return std::nullopt;
        auto warning = DescribeSettingsWarning(*pair);
        if (!warning) return std::nullopt;
        const auto left = detail::CameraSettingsText(left_word, pair->left);
        const auto right = detail::CameraSettingsText(right_word, pair->right);
        result.rows.push_back({"settingsRead", left});
        result.rows.push_back({"settingsRead", right});
        result.rows.push_back(std::move(*warning));
        result.confirm.text = left + "　" + right + "。左右の設定が違います。この組み合わせを承認しますか。";
    } else {
        if (!summary || !summary->Valid()) return std::nullopt;
        result.rows.push_back({"settingsRead", "撮影の設定: 両方のカメラで同じです（" + detail::ExposureSummaryText(*summary) + "）"});
    }
    result.rows.push_back({"settingsNotice", status == SettingsStatus::Approved ? "この設定で承認済みです。" :
        "この設定はまだ承認されていません。撮影はできますが、結果に警告が出ます。よければ『この設定で承認』を押してください。"});
    return result;
}

struct Refusal {
    std::string_view code;
    std::string_view text;
};

// The sentence of autoAdjustUnavailable is the development preview's sentence for an estimate button that its condition turns off
// (LiveEstimateRefusedText(LiveAskResult::disabled) of live_registration_display.hpp), byte for byte; the test of this table compares
// the two.
inline constexpr std::array<Refusal, 17> kPressRefusals{{
    {"liveNotRunning", "ライブは動いていません"},
    {"liveRunning", "ライブを止めてから押してください"},
    {"captureRunning", "撮影中は押せません"},
    {"seenSerialChanged", "画面の絵が今の位置より古くなりました。画面を見直してから撮影してください"},
    {"compositeNotReady", "つないだ映像がまだ今の位置で描けていません。描けてから撮影してください"},
    {"cameraHold", "撮影を止めているカメラがあります"},
    {"holdRecordUnreadable", "撮影を止める記録が読めません"},
    {"settingsWriteHold", "設定の書き込みの確かめが済んでいません。済むまで撮影できません"},
    {"settingsMismatch", "2 台の撮影の設定が違います。同じ設定にしてから撮影してください"},
    {"settingsSerialChanged", "撮影の設定が読み直されました。画面を見直してから承認してください"},
    {"noSettingsToApprove", "承認する撮影の設定はありません"},
    {"holdChanged", "止めの記録が変わりました。もう一度画面を見てから押してください"},
    {"holdNotFound", "解く止めがありません"},
    {"holdMoveFailed", "記録を動かせませんでした。止めたままにします"},
    {"noManualPosition", "手で直した位置はありません"},
    {"focusUnavailable", "今はピントを合わせられません。フォーカス欄の理由を確認してください"},
    {"autoAdjustUnavailable", "この固定の合成条件では、映像からの自動調整は無効です"},
}};

enum class StateReason {
    LiveRequiredForCapture, LiveRunning, LiveStopped, CaptureRunning, CameraHeld, HoldRecordUnreadable,
    HoldNotFound, SettingsMismatch, SettingsApproved, SettingsUnread, LiveRequiredForStep, NoManualPosition
};

[[nodiscard]] constexpr std::string_view DescribeStateReason(StateReason reason) {
    switch (reason) {
    case StateReason::LiveRequiredForCapture: return "ライブを始めてから撮影できます";
    case StateReason::LiveRunning: return "ライブは動いています";
    case StateReason::LiveStopped: return "ライブは動いていません";
    case StateReason::CaptureRunning: return "撮影の途中です";
    case StateReason::CameraHeld: return "撮影を止めているカメラがあります";
    case StateReason::HoldRecordUnreadable: return "撮影を止める記録が読めません";
    case StateReason::HoldNotFound: return "止めはありません";
    case StateReason::SettingsMismatch: return "2 台の撮影の設定が違います";
    case StateReason::SettingsApproved: return "撮影の設定は承認済みです";
    case StateReason::SettingsUnread: return "撮影の設定をまだ読んでいません";
    case StateReason::LiveRequiredForStep: return "映像を止めている間は動かせません";
    case StateReason::NoManualPosition: return "手で直した位置はありません";
    }
    return {};
}

// The reason of the three actions of a camera's focus row when the stage 3 session refuses them before the focus entrance is asked
// (WpdCameraAgentV3Session::FocusRow), in the order the session asks: a capture runs, the pair is not live, a settings write is not
// confirmed, the camera's newest frame is old, the Agent was built without the focus entrance, an estimate of the position from the Live
// View is asked for or runs (#437). The last says the sentence of a camera whose own focus press runs (kProductLiveFocusBusy of the focus
// entrance, the same bytes): the development preview has no sentence of its own for it.
enum class FocusReason { CaptureRunning, LiveStopped, SettingsWriteUnconfirmed, WaitingForFrame, NotInThisBuild, EstimateRunning };

[[nodiscard]] constexpr std::string_view DescribeFocusReason(FocusReason reason) {
    switch (reason) {
    case FocusReason::CaptureRunning: return "撮影中です";
    case FocusReason::LiveStopped: return "ライブが停止しています";
    case FocusReason::SettingsWriteUnconfirmed: return "設定の書き込みの確認を待っています";
    case FocusReason::WaitingForFrame: return "映像を待っています";
    case FocusReason::NotInThisBuild: return "この版ではピント合わせを使えません";
    case FocusReason::EstimateRunning: return "前の操作が終わるまで待ってください";
    }
    return {};
}

// The reason of every refused control while the recording destination is prepared, and after the close of its connection was not
// confirmed: the rows of the press table other than CapturePair, and the three actions of every focus row.
enum class PreparationBlock { Running, CloseUnconfirmed };

[[nodiscard]] constexpr std::string_view DescribePreparationBlock(PreparationBlock block) {
    switch (block) {
    case PreparationBlock::Running: return "2台の記録先を準備しています。";
    case PreparationBlock::CloseUnconfirmed: return "カメラとの接続が閉じたことを確認できませんでした。";
    }
    return {};
}

// CapturingOne is the progress row of a capture of one camera (the one-camera capture of a registered pair): it follows StoppingLive and
// never Composing, because nothing is composed.
// HoldingLive (#426) is the progress row of a capture that borrows the Live View sessions that stay open: it stands in the place of
// StoppingLive while the Live View workers are asked to pause between two frames, when nothing is stopped or closed. The status of the
// capture on the pipe is the same for both rows.
enum class Progress { StoppingLive, Capturing, Composing, HoldRecordUnreadable, CapturingOne, HoldingLive };

[[nodiscard]] inline Row DescribeProgress(Progress progress) {
    switch (progress) {
    case Progress::StoppingLive: return {"progress", "ライブを止めています"};
    case Progress::Capturing: return {"progress", "2 台に撮影を送っています"};
    case Progress::Composing: return {"progress", "つないだ画像を作っています"};
    case Progress::HoldRecordUnreadable: return {"holdUnreadable", "撮影を止める記録が読めません。このアプリでは止めを解けません"};
    case Progress::CapturingOne: return {"progress", "1 台に撮影を送っています"};
    case Progress::HoldingLive: return {"progress", "映像を一時止めて、撮影の準備をしています"};
    }
    return {};
}

// RegistrationOrWriteHold: the registration changed, or a settings write was not yet confirmed, between the press and the shutter. The
// approval of the settings is not a reason to stop (#458): a capture whose settings were not approved is taken and says so with the row
// of the kind "settingsUnapproved" (DescribeSettingsUnapproved).
enum class ResultReason {
    NoPhotograph, SaveUnavailable, CoverageShort, NoCondition, StoppedBeforeCapture, SettingsMismatch,
    RegistrationOrWriteHold, RecordingDestination, CaptureUncertain, Composite, CorrectedComposite, HoldNotice, Deadline
};

// The row of the kind "settingsUnapproved" (#458): a pair capture sent its shutters while the approval record did not match the settings
// that it read. It is a warning only; the capture, the composite and its output go on as for an approved capture.
inline constexpr std::string_view kSettingsUnapprovedRowKind = "settingsUnapproved";
inline constexpr std::string_view kSettingsUnapprovedRowText =
    "警告　承認していない撮影の設定で撮りました。設置・校正の画面で設定を確かめ、よければ『この設定で承認』を押してください";
[[nodiscard]] inline Row DescribeSettingsUnapproved() {
    return {kSettingsUnapprovedRowKind, std::string(kSettingsUnapprovedRowText)};
}

inline constexpr Refusal kDeadlineWarning{"capture-deadline",
    "撮影の時間の枠を過ぎました。カメラの後片付けが間に合いませんでした"};

// The row of the kind "unconfirmed" that a composite is shown with: the live composite band says it first (the stage 2 Agent), and the
// result of a capture that holds a composite says it too (the stage 3 Agent). The composite is drawn from the conditions of the calibration,
// which no approved rig profile has confirmed.
[[nodiscard]] inline std::string AgentUnconfirmedRowText() {
    return "未確認　正式の校正がまだ無いため、品質の保証には使えません";
}

// The row of the kind "revision" of a composite remade from the saved photos (#445): right after the row "unconfirmed". It says the version
// only; the position of the version is said by the row of the registration.
[[nodiscard]] inline std::string AgentRevisionRowText(std::uint32_t revision) {
    return "保存した 2 枚の写真から作り直した合成です（版 " + std::to_string(revision) + "）";
}

// #466 drafts. Every sentence of a failed capture says what happened and what the person does next. The wording is a draft that the owner
// has not approved; a sentence that replaces an approved one says so beside it. The buttons are named as the screen names them: ［撮影］,
// ［左AF］ / ［右AF］ / ［両方AF］, ［設置・校正］.
//
// What a capture whose cause is not known says (NoPhotograph, replacing 「撮影できませんでした。もう一度撮影してください」): the checks in the
// order in which they are most likely to be the cause, at most three.
inline constexpr std::string_view kNoPhotographUnknownDraft =
    "撮影できませんでした。原因は分かっていません。次の順に確かめてから、もう一度［撮影］を押してください。①カメラの電源と USB ②［両方AF］でピントを合わせる";

// The side initial in a camera word ("左のカメラ" gives "左", "右のカメラ" gives "右"); empty when the word names no side.
[[nodiscard]] inline std::string_view SideInitialOfCameraWord(std::string_view camera_word) {
    constexpr std::string_view left = "左";
    constexpr std::string_view right = "右";
    if (camera_word.substr(0, left.size()) == left) return left;
    if (camera_word.substr(0, right.size()) == right) return right;
    return {};
}

// The button that focuses the camera of this word: ［左AF］ or ［右AF］; when the word names no side, both are named.
[[nodiscard]] inline std::string AfButtonDraft(std::string_view camera_word) {
    const auto side = SideInitialOfCameraWord(camera_word);
    if (side.empty()) return "［左AF］または［右AF］";
    return "［" + std::string(side) + "AF］";
}

// The sentences of a failed capture end with the press of ［撮影］, the button of the capture screen. Two other captures are started with
// other buttons, so their rows say the same step without naming a button that is not there:
//  - a calibration shot is taken with the buttons of the calibration screen;
//  - a capture of one camera is started with the button of that camera (DescribeOneCameraButton), and ［撮影］ cannot be pressed while only
//    one camera shows (kOneCameraPressReasonText). A displayed sentence never names an alias, so the sentence names the second half of
//    the label of that button.
// Each adapter replaces every place of kPressCaptureDraft in the rows it is given, so a sentence that holds the step twice says the same
// thing twice, and a row that does not hold it is left as it is.
inline constexpr std::string_view kPressCaptureDraft = "もう一度［撮影］を押してください";
inline constexpr std::string_view kPressCaptureInCalibrationDraft = "校正の画面に戻って、もう一度撮影してください";
inline constexpr std::string_view kPressCaptureOneCameraDraft = "もう一度、同じカメラの［だけ撮影・保存］のボタンを押してください";
// #426: two sentences of a capture on the Live View sessions that stay open say how the picture is brought back with ［撮り直す］, the
// button of the result on the capture screen (kLiveViewOffActionDraft and kLiveClosedCaptureRowText hold one of the two phrases each).
// A calibration shot shows no result and its screen has no such button: the picture is brought back with the button that starts
// Live View, named as the calibration's own sentences name it (recalibration_text.hpp). The capture of one camera keeps the phrases:
// its result has the button.
inline constexpr std::string_view kRetakeBackToLiveDraft = "［撮り直す］で映像に戻してから";
inline constexpr std::string_view kRetakeBackToLiveInCalibrationDraft = "「ライブを始める」で映像に戻してから";
inline constexpr std::string_view kRetakeThenLiveDraft = "［撮り直す］を押し、映像が戻ってから";
inline constexpr std::string_view kRetakeThenLiveInCalibrationDraft = "、「ライブを始める」で映像を出してから";
template <class Rows>
inline void ReplaceInRowsDraft(Rows& rows, std::string_view phrase, std::string_view replacement) {
    for (auto& row : rows) {
        for (auto at = row.text.find(phrase); at != std::string::npos; at = row.text.find(phrase, at)) {
            row.text.replace(at, phrase.size(), replacement);
            at += replacement.size();
        }
    }
}
template <class Rows>
inline void ReplacePressInRowsDraft(Rows& rows, std::string_view replacement) {
    ReplaceInRowsDraft(rows, kPressCaptureDraft, replacement);
}
template <class Rows>
inline void AdaptRowsToCalibrationShotDraft(Rows& rows) {
    ReplacePressInRowsDraft(rows, kPressCaptureInCalibrationDraft);
    ReplaceInRowsDraft(rows, kRetakeBackToLiveDraft, kRetakeBackToLiveInCalibrationDraft);
    ReplaceInRowsDraft(rows, kRetakeThenLiveDraft, kRetakeThenLiveInCalibrationDraft);
}
template <class Rows>
inline void AdaptRowsToOneCameraShotDraft(Rows& rows) {
    ReplacePressInRowsDraft(rows, kPressCaptureOneCameraDraft);
}

// #426: the refusal `live_view_off`. A capture that is taken on the Live session that stays open requires the body's Live View to be on;
// the check found it off, so no shutter was sent. The two parts are what happened and what to do next; the row of the camera agent is the
// word of the body, then the two parts (still_preflight_text.hpp RefusalSentence and RefusalActionDraft). The second part holds
// kPressCaptureDraft, so a calibration shot and a capture of one camera turn it like every other refusal row.
inline constexpr std::string_view kLiveViewOffSentenceDraft = "カメラのライブビューが止まっていたため、撮影しませんでした。";
inline constexpr std::string_view kLiveViewOffActionDraft = "［撮り直す］で映像に戻してから、もう一度［撮影］を押してください。";

// #469: the PC has no room for one more pair (wpd_camera_agent_v3_capture_room.hpp), so no shutter is sent. Two sentences say it, and the
// code of the press stays compositeNotReady with both.
// The reason of the capture buttons in the state (the row of the press and `capture.allowed`, for the pair and for each camera). The screen
// shows it whether or not a press was just refused, so it says what is and what to do, and names no press.
inline constexpr std::string_view kStorageFullReasonText = "PC の保存先の空きが足りないため、撮影できません。PC の空きを増やしてください。";
// The refusal row of a calibration shot that was pressed: what happened and what to do next. It holds kPressCaptureDraft, which the adapter
// of a calibration shot turns as in every other refusal row.
inline constexpr std::string_view kStorageFullRefusalDraft =
    "PC の保存先の空きが足りないため、撮影しませんでした。シャッターは送っていません。PC の空きを増やしてから、もう一度［撮影］を押してください。";
[[nodiscard]] inline std::string DescribeStorageFullCalibrationShot() {
    std::vector<Row> rows{{"refusal", std::string(kStorageFullRefusalDraft)}};
    AdaptRowsToCalibrationShotDraft(rows);
    return std::move(rows.front().text);
}

// The row of the kind "captureRoomLow" (#469): the PC has little room left for photographs. It is a warning only; the capture, its composite
// and its output go on. `pairs_left` is about how many more pairs can be saved; 0 says that the next one cannot (the capture that was just
// saved took the last room). The screen shows the row as it is.
inline constexpr std::string_view kCaptureRoomLowRowKind = "captureRoomLow";
inline constexpr std::string_view kCaptureRoomGoneRowText =
    "PC の保存先の空きが足りなくなりました。このままでは次の撮影はできません。PC の空きを増やしてください。";
[[nodiscard]] inline Row DescribeCaptureRoomLow(std::uint32_t pairs_left) {
    if (pairs_left == 0) return {kCaptureRoomLowRowKind, std::string(kCaptureRoomGoneRowText)};
    return {kCaptureRoomLowRowKind, "PC の保存先の空きが少なくなっています。あと約 " + std::to_string(pairs_left) +
        " 組で保存できなくなります。PC の空きを増やしてください。"};
}

// Why a body whose shutter was acknowledged made no photograph, as the capture core states it (CaptureNoPhotograph).
enum class NoPhotographReason { OutOfFocus, NoPhotographNotice };

// The headline of a pair capture whose bodies each have a reason of their own (DescribeNoPhotographBodyDraft follows, one row for each).
// It says what reached the Agent ("a photograph did not arrive"), never that none was made: the body may still have made one (#466).
inline constexpr std::string_view kNoPhotographKnownDraft = "シャッターは送りましたが、写真が届きませんでした";

// One body: what the camera answered and the checks to make, in order, before the next press. `camera_word` is the word of the screen for the
// camera ("左のカメラ"); a sentence of a result never names an alias.
[[nodiscard]] inline std::string DescribeNoPhotographBodyDraft(NoPhotographReason reason, std::string_view camera_word) {
    const std::string camera(camera_word);
    if (reason == NoPhotographReason::OutOfFocus) {
        return camera + "はピントが合わず、シャッターが切れませんでした。" + AfButtonDraft(camera_word) +
            "でピントを合わせてから、もう一度［撮影］を押してください";
    }
    return camera + "から写真が届きませんでした。①" + AfButtonDraft(camera_word) + "でピントを合わせる ②" + camera +
        "の電源と USB を確かめる の順に確かめてから、もう一度［撮影］を押してください";
}

// #466 (drafts): a body whose capture the facts confirmed as an outcome that needs no hold, but whose mark the Agent keeps because of what it
// remembers of that body (camera_hold.hpp QuietKeep). The mark stays, so every sentence ends in the steps of the hold, for that body:
// power the camera off and on, release the hold on the preparation screen, press ［撮影］ again. No sentence says that no photograph was made.
enum class QuietHoldReason { RepeatedSilentFailure, LateNotice };

// The headline of a result with such a body. `shutter_sent`: whether any shutter was handed to a camera in this capture.
inline constexpr std::string_view kQuietHoldSentDraft =
    "シャッターは送りましたが、写真の知らせが届かない撮影が続きました。写真が出来ているか確かめられないので、続けては撮影できません";
inline constexpr std::string_view kQuietHoldNotSentDraft =
    "撮影が始まる前に止まりました。シャッターは送っていません。前の撮影の写真があとからカメラに出来たかもしれないので、撮影を止めています";
[[nodiscard]] inline std::string_view DescribeQuietHoldHeadlineDraft(bool shutter_sent) {
    return shutter_sent ? kQuietHoldSentDraft : kQuietHoldNotSentDraft;
}

// One body: what happened and what to do, in order. `camera_word` is the word of the screen for the camera ("左のカメラ").
[[nodiscard]] inline std::string DescribeQuietHoldBodyDraft(QuietHoldReason reason, std::string_view camera_word) {
    const std::string camera(camera_word);
    const std::string steps = camera + "の電源を切って入れ直し、準備の画面で止めを解いてから、もう一度［撮影］を押してください";
    if (reason == QuietHoldReason::LateNotice) {
        return camera + "に、前の撮影の写真の知らせがあとから届きました。写真がカメラに残っているかもしれないので、" + steps;
    }
    return camera + "から写真が届かない撮影が続きました。写真が出来ているか確かめられないので、" + steps;
}

// #466 (drafts): a body whose shutter was acknowledged, whose photograph did not arrive, and for which no fact of the capture names why (the
// hold decision's reason `no_original_unexplained`). The sentences say what reached the Agent ("did not arrive"), never that no photograph
// exists: the body may hold one, so the steps of the hold follow, in one direction. They replace the sentence of an unknown cause and the
// notice of a hold that speaks of notices that could not be read, which does not hold here (the notices were read to their end).
// `focus_answered`: the body answered "out of focus" to the readiness query right after the shutter. `camera_word` is the word of the screen
// for the camera ("左のカメラ").
inline constexpr std::string_view kBothAfButtonDraft = "［両方AF］";
[[nodiscard]] inline std::string DescribeNoOriginalBodyDraft(bool focus_answered, std::string_view camera_word) {
    return std::string(camera_word) + "：" +
        (focus_answered ? "ピントが合っていないとカメラが答え、写真が届きませんでした。" : "シャッターは受け付けましたが、写真が届きませんでした。");
}
// The steps, once, for the cameras named by `cameras` ("左のカメラ", or "左のカメラと右のカメラ" for both); `af_button` is the button that
// focuses them (AfButtonDraft of one camera, kBothAfButtonDraft for both). Ends with kPressCaptureDraft so that the adapters change it.
[[nodiscard]] inline std::string DescribeNoOriginalStepsDraft(std::string_view cameras, std::string_view af_button) {
    return "カメラの中に写真が残っているかもしれないので、このまま撮影はできません。" + std::string(cameras) +
        "の電源を切って入れ直し、準備の画面で止めを解いてから、" + std::string(af_button) + "でピントを合わせて、" + std::string(kPressCaptureDraft);
}

[[nodiscard]] inline std::vector<Row> DescribeResult(ResultReason reason) {
    switch (reason) {
    case ResultReason::NoPhotograph:
        return {{"result", std::string(kNoPhotographUnknownDraft)}};
    case ResultReason::SaveUnavailable:
        return {{"result", "保存先に書けなかったため、つないだ画像を作れませんでした"}};
    case ResultReason::CoverageShort:
        return {{"result", "原画像は保存しました。つないだ画像は作れませんでした"},
            {"reason", "写っている範囲が継ぎ目に届いていません。撮り直してください"}};
    case ResultReason::NoCondition:
        return {{"result", "原画像は保存しました。合成の条件が読めなかったので、つないだ画像は作れませんでした"},
            {"calibrate", "校正は、開発用の画面で行ってください"}};
    case ResultReason::StoppedBeforeCapture:
        return {{"result", "撮影が始まる前に止まりました。シャッターは送っていません。もう一度［撮影］を押してください。続く時は、カメラの USB と電源を確かめてください"}};
    case ResultReason::SettingsMismatch:
        return {{"result", "撮影の設定を確かめるところで止めました。シャッターは送っていません"},
            {"settings", "2 台の撮影の設定が違います。［設置・校正］のカメラの設定で、左右を同じ設定にしてから、もう一度［撮影］を押してください"}};
    case ResultReason::RegistrationOrWriteHold:
        return {{"result", "撮影の設定を確かめるところで止めました。シャッターは送っていません"},
            {"settings", "設定の書き込みの確かめが済んでいません。［設置・校正］を開いて設定の確かめを済ませてから、もう一度［撮影］を押してください"}};
    case ResultReason::RecordingDestination:
        return {{"result", "撮影の設定を確かめるところで止めました。シャッターは送っていません"},
            {"settings", "カメラ本体の記録先の設定を確かめてください。このアプリはカメラの設定を変えません。本体で直してから、もう一度［撮影］を押してください"}};
    case ResultReason::CaptureUncertain:
        return {{"result", "撮影が終わったか確かめられませんでした。カメラの電源を切って入れ直してから、もう一度［撮影］を押してください。止めの表示が出ている時は、その手順を先に行ってください"}};
    case ResultReason::Composite:
        return {{"result", "両方のカメラの写真を撮り、つないだ画像を作りました"}};
    case ResultReason::CorrectedComposite:
        return {{"result", "両方のカメラの写真を撮り、写真から位置を直して、つないだ画像を作りました"}};
    case ResultReason::HoldNotice:
        return {{"holdNotice", "撮影の後、カメラの知らせを最後まで読めませんでした。このまま撮影はできません。カメラの電源を切って入れ直し、準備の画面で止めを解いてから、もう一度［撮影］を押してください"}};
    case ResultReason::Deadline:
        return {{"result", std::string(kDeadlineWarning.text)}};
    }
    return {};
}

// The result of a capture of one camera: the shutter goes to the one camera a person chose, and nothing is composed. The reasons that a
// pair capture and a one-camera capture share are not here; the capture says them with DescribeResult: Deadline,
// SettingsMismatch, RegistrationOrWriteHold, RecordingDestination, StoppedBeforeCapture and HoldNotice. None of those sentences says that
// the two photographs or the composite are missing or made, so each reads the same for one camera.
enum class OneCameraResult {
    Saved, NoPhotograph, CaptureUncertain, NoPhotographOutOfFocus, NoPhotographNoNotice, NoPhotographRepeated,
    NoOriginalUnexplained, NoOriginalFocusAnswered   // #466: DescribeNoOriginalBodyDraft and DescribeNoOriginalStepsDraft
};

// The row of the kind "noComposite" says that the result has no composite, in the form of the "unconfirmed" row (a label, one full-width
// space, the sentence). A result of one camera has it exactly when it holds the saved photograph.
inline constexpr std::string_view kNoCompositeRowKind = "noComposite";

// The row of the kind "liveHeld" (#449): the camera agent keeps Live View stopped while a result is on the screen, and says so in the state
// as the last row of that result for as long as the one start of Live View that it owes is kept. The screen shows the row as it is and
// draws no sentence of its own for it.
inline constexpr std::string_view kLiveHeldRowKind = "liveHeld";
inline constexpr std::string_view kLiveHeldRowText = "確認の間はカメラを止めています。［撮り直す］で映像に戻ります。";

// The row of the kind "liveStopped" (#453): a result that keeps no start of Live View (a failed, expired, stopped or undecided capture) leaves
// Live View stopped, so [Retake] does not bring the picture back. The camera agent says so in the state as the last row of that result for as
// long as Live View is stopped and the start of Live View is allowed. It never stands in the same result as the "liveHeld" row. The screen shows
// the row as it is and draws no sentence of its own for it.
inline constexpr std::string_view kLiveStoppedRowKind = "liveStopped";
inline constexpr std::string_view kLiveStoppedRowText = "この結果では、［撮り直す］を押しても映像は戻りません。映像に戻すには［ライブを始める］を押してください。";

// The row of the kind "liveClosedCapture" (#426): the camera agent can take a capture on the Live View sessions that stay open, so that
// the press of the capture does not move the focus, and this capture was taken the way of before all the same: Live View was stopped and
// closed first, because the open sessions could not be borrowed this time. It is a warning only; the capture, its composite and its
// output go on as always. The row is made only for a capture that handed a shutter over, and it is a row of the result itself (kept
// with the result, unlike the two rows above, which stand in the state only). The sentence holds kPressCaptureDraft, so a
// calibration shot and a capture of one camera turn it as they turn the rows of a failed capture. The screen shows the row as it is.
inline constexpr std::string_view kLiveClosedCaptureRowKind = "liveClosedCapture";
inline constexpr std::string_view kLiveClosedCaptureRowText =
    "今回はライブを止めてから撮影しました。ピントが動いた可能性があります。写真を確かめ、ぼけていれば［撮り直す］を押し、映像が戻ってから AF を押して、もう一度［撮影］を押してください。";
[[nodiscard]] inline Row DescribeLiveClosedCapture() {
    return {kLiveClosedCaptureRowKind, std::string(kLiveClosedCaptureRowText)};
}

// The row of the kind "liveStarting" (#453, M-18): the camera agent has sent the start of Live View and a camera is still starting. The
// sentence carries the seconds since the start was sent, counted by the clock of the camera agent (the agent knows when it sent the start,
// also for the start that a result kept or that follows a restart of the agent). `elapsed` is the words of the time as the recalibration says
// it ("12 秒", "1 分 5 秒": RecalibrationElapsedText), so that the two screens read the same. The screen shows the row as it is.
// LiveElapsedText makes those words here: the main unit of the camera agent does not read the files of the calibration, so the words are not
// taken from recalibration_text.hpp. The test of the calibration's sentences compares the two (a negative or not-a-number value is 0).
[[nodiscard]] inline std::string LiveElapsedText(double seconds) {
    const long total = static_cast<long>(std::min(std::max(0.0, seconds), 1.0e9));
    return total >= 60 ? std::to_string(total / 60) + " 分 " + std::to_string(total % 60) + " 秒" : std::to_string(total) + " 秒";
}
inline constexpr std::string_view kLiveStartingRowKind = "liveStarting";
inline constexpr std::string_view kLiveStartingRowHead = "ライブを始めています（";
inline constexpr std::string_view kLiveStartingRowTail = "）";
[[nodiscard]] inline std::string LiveStartingRowText(std::string_view elapsed) {
    std::string text(kLiveStartingRowHead);
    text.append(elapsed);
    text.append(kLiveStartingRowTail);
    return text;
}

// The row of the kind "liveIdle" (#453, M-18): both cameras are stopped, no capture runs or is shown, no start of Live View is kept for a
// result, and the press StartLive can be pressed now. When it cannot be pressed the reason of the press is said first and this row is not
// made. The screen shows the row as it is.
inline constexpr std::string_view kLiveIdleRowKind = "liveIdle";
inline constexpr std::string_view kLiveIdleRowText = "ライブは止まっています。［ライブを始める］で始まります";

// The row of the kind "drawingSwap" (#453, M-6): a result of a pair capture was put away and the position was neither estimated again,
// moved by hand nor used for a capture since, and it was not set by hand. The sentence only advises; the position never moves by it. The
// screen shows the row as it is.
inline constexpr std::string_view kDrawingSwapRowKind = "drawingSwap";
inline constexpr std::string_view kDrawingSwapRowText = "図面を入れ替えた時は、手を離してから［自動調整］を押し、それから撮影してください";

// The sentences of a Live session that runs on one camera (#460): the registered pair was looked for when Live started and only one body was
// found. The camera that was not found is said as it is, and every press that needs both cameras says one sentence. None names a camera alias
// (the pipe refuses an alias in a displayed sentence); the screen shows each as it is and draws no sentence of its own for them.
//  - kCameraNotFoundText: the level row, the focus rows and the row of the move of the AF frame of the camera that was not found;
//  - kOneCameraPressReasonText: the reason of a press that needs both cameras (the capture of the pair, the estimate button, the way back to
//    automatic, the steps of the position, the move of both AF frames), also the sentence of `capture.allowed` and of the CapturePair row;
//  - kOneCameraCompositeStatusText: the "status" row of the composite band (no joined picture is made from one camera);
//  - kCameraMissingRowKind and kCameraMissingRowText: the row of capture.rows that says why only one camera shows and how to get both back.
inline constexpr std::string_view kCameraNotFoundText = "このカメラは、ライブを始めた時に見つかりませんでした";
inline constexpr std::string_view kOneCameraPressReasonText =
    "カメラが 1 台だけなので押せません。1 台で撮る時は、カメラごとの表示のボタンを使ってください";
inline constexpr std::string_view kOneCameraCompositeStatusText =
    "カメラが 1 台だけなので、つないだ映像は作れません。カメラごとの表示で確かめてください";
inline constexpr std::string_view kCameraMissingRowKind = "cameraMissing";
inline constexpr std::string_view kCameraMissingRowText =
    "登録した 2 台のうち 1 台が見つからなかったので、見つかったカメラだけでライブを映しています。"
    "2 台で撮る時は、もう 1 台をつないでから、ライブを止めて、もう一度始めてください";

// `camera_word` names the camera in the language of the screen ("the camera on the left side": WpdAgentV2PositionWord with
// WpdAgentV2PositionWordKind::Camera, the word of the level rows). A sentence of a result never names an alias, so an empty word, a word
// that holds an alias and a word the text rules refuse give nothing. Every row that is made is then held to the rule of a displayed
// sentence of the pipe (IsWpdAgentV3DisplayText: no alias, path, time with one digit before the colon, date or run id, and at most
// 512 bytes), so a word that is fine alone but makes a row the pipe would refuse gives nothing as well. The alias is in the structured
// field of the result only.
// #466: the rows end with the press of the button of that camera (kPressCaptureOneCameraDraft), never with ［撮影］, which cannot be pressed
// while a capture of one camera is the thing to repeat. The sentences of a pair capture that this function shares are written with
// kPressCaptureDraft and changed by AdaptRowsToOneCameraShotDraft before the rules above are applied, so the limit is held for the sentence
// that is shown.
[[nodiscard]] inline std::optional<std::vector<Row>> DescribeOneCameraResult(
    OneCameraResult reason, std::string_view camera_word) {
    if (!IsWpdAgentV2NonEmptyText(camera_word)) return std::nullopt;
    const std::string camera(camera_word);
    std::vector<Row> rows;
    switch (reason) {
    case OneCameraResult::Saved:
        rows = std::vector<Row>{{"result", camera + "だけを撮影して、原画像を保存しました"},
            {kNoCompositeRowKind,
                "合成なし　1 台だけ撮ったので、つないだ画像は作っていません"}};
        break;
    case OneCameraResult::NoPhotograph:
        rows = std::vector<Row>{{"result", camera + "の撮影ができませんでした。原因は分かっていません。次の順に確かめてから、" +
            std::string(kPressCaptureDraft) + "。①" + camera + "の電源と USB ②" + AfButtonDraft(camera_word) + "でピントを合わせる"}};
        break;
    case OneCameraResult::CaptureUncertain:
        rows = std::vector<Row>{{"result", camera + "の撮影が終わったか確かめられませんでした。カメラの電源を切って入れ直してから、" +
            std::string(kPressCaptureDraft) + "。止めの表示が出ている時は、その手順を先に行ってください"}};
        break;
    case OneCameraResult::NoPhotographOutOfFocus:
        rows = std::vector<Row>{{"result", DescribeNoPhotographBodyDraft(NoPhotographReason::OutOfFocus, camera_word)}};
        break;
    case OneCameraResult::NoPhotographNoNotice:
        rows = std::vector<Row>{{"result", DescribeNoPhotographBodyDraft(NoPhotographReason::NoPhotographNotice, camera_word)}};
        break;
    case OneCameraResult::NoPhotographRepeated:
        rows = std::vector<Row>{{"result", DescribeQuietHoldBodyDraft(QuietHoldReason::RepeatedSilentFailure, camera_word)}};
        break;
    case OneCameraResult::NoOriginalUnexplained:
    case OneCameraResult::NoOriginalFocusAnswered:
        rows = std::vector<Row>{{"result", DescribeNoOriginalBodyDraft(reason == OneCameraResult::NoOriginalFocusAnswered, camera_word)},
            {"reason", DescribeNoOriginalStepsDraft(camera_word, AfButtonDraft(camera_word))}};
        break;
    }
    if (rows.empty()) return std::nullopt;
    AdaptRowsToOneCameraShotDraft(rows);
    for (const Row& row : rows) {
        if (!IsWpdAgentV3DisplayText(row.text)) return std::nullopt;
    }
    return rows;
}

// The text of the button of the one-camera capture of a registered camera. It names the alias (the button is the one place where a person
// picks the camera), so it is a sentence that may name an alias (IsWpdAgentV3Text), never a display sentence. An alias that is not a
// camera alias gives an empty text.
[[nodiscard]] inline std::string DescribeOneCameraButton(std::string_view alias) {
    if (!IsWpdAgentCameraAlias(alias)) return {};
    return std::string(alias) + " だけ撮影・保存";
}

enum class LocalNotice { RecordingDestination, ImportIncomplete, ObjectAtPreflight, CameraHeld };

// Local preview notices may name a camera. Pipe rows come from DescribeResult and DescribeHold.
[[nodiscard]] inline std::string DescribeLocalNotice(LocalNotice notice, std::string_view alias) {
    if (!IsWpdAgentCameraAlias(alias)) return {};
    const std::string camera(alias);
    if (notice == LocalNotice::RecordingDestination) {
        return camera + " の本体の設定を確かめてください。このアプリはカメラの設定を変えません。";
    }
    const auto release = "撮影用アプリの準備の画面で『" + camera + " の電源を入れ直しました』を押すまで";
    switch (notice) {
    case LocalNotice::ImportIncomplete:
        return camera + ": 写真を取り込みきれませんでした。カメラの中に写真が残っているかもしれません。" +
            camera + " の電源を切って入れ直し、" + release + "、この画面でも撮影できません。";
    case LocalNotice::ObjectAtPreflight:
        return camera + ": カメラに前の写真の知らせが残っていました。写真が残っているかもしれないので、" +
            camera + " の電源を切って入れ直し、" + release + "撮影できません。";
    case LocalNotice::CameraHeld:
        return camera + " は前の撮影の確かめ待ちです。" + release + "、この画面では撮影できません。";
    default: return {};
    }
}

} // namespace a0::phase0::experimental::capture_stage_text
