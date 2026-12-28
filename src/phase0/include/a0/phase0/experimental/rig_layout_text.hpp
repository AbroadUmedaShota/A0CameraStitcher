#pragma once

// The sentences and the words of the placement of the two bodies (#463): which body is on the left and which on the right of the screen,
// how it is turned, and what the screen says about a placement that was not calibrated. The sentences 1 to 6 are the ones that the owner
// approved; they are written here once, character for character, and no other place spells them.
//
// The words of a side follow the placement. Today's placement (CAM-A on the left, CAM-B on the right) gives today's words, byte for byte.
// Another placement gives the word of the side where the body sits now; a sentence that is shown on the screen only may name the body as
// well ("left camera (CAM-B)", RigWordForm::with_alias_when_moved). A sentence that goes through the pipe never names a camera alias (the
// pipe's rule for a displayed sentence, IsWpdAgentV3DisplayText), so it takes RigWordForm::plain.
//
// This header only builds sentences: it opens nothing, sends nothing and keeps nothing.

#include "a0/m2/experimental/rig_placement.hpp"

#include <array>
#include <string>
#include <string_view>

namespace a0::phase0::experimental::rig_layout_text {

// ---------------------------------------------------------------------------------------------------------------------------------
// The sentences that the owner approved (2026-12-17)

// 1. The band under the joined picture while the placement was not calibrated.
inline constexpr std::string_view kNotCalibratedLine =
    "この並び・向きではまだ校正していません。ずれているかもしれません。「設置・校正」で 1 回校正してください";
// 2. The joined picture cannot be drawn for the placement.
inline constexpr std::string_view kCannotDrawLine =
    "この並び・向きでは、つないだ映像を作れません。カメラごとの表示で確かめ、「設置・校正」で校正してください";
// 3. The row of a result that was taken with a placement that was not calibrated.
inline constexpr std::string_view kResultNotCalibratedRow = "校正していない並び・向きで撮りました。ずれているかもしれません";
// 4. The reason when a swap or a turn is refused while a capture (its preparation included), a remake, a calibration or a camera setting is
//    in progress. The estimate, the AF, the start and the stop of Live and the result screen have their own sentences (the drafts below,
//    #464 M-7); when one of these and one of the scenes of this sentence hold together, this sentence is said.
inline constexpr std::string_view kChangeRefusedReason = "撮影・校正・カメラの設定の途中は、入れ替えと回転はできません";
// 5. The note when the record of the earlier placement could not be read.
inline constexpr std::string_view kRecordUnreadableNote = "前の並びの記録が読めなかったので、校正の時の並びで始めました";
// 6. The buttons (the label of each, without the brackets of the document) and the headings.
inline constexpr std::string_view kSwapSidesButton = "左右を入れ替える";
inline constexpr std::string_view kTurnRightButton = "右に 90° 回す";
inline constexpr std::string_view kTurnLeftButton = "左に 90° 回す";
inline constexpr std::string_view kLeftHeadingPrefix = "左: ";
inline constexpr std::string_view kRightHeadingPrefix = "右: ";

// "left: CAM-B" and "right: CAM-A" (in Japanese): the heading of the column of a body.
[[nodiscard]] inline std::string HeadingOf(a0::m2::experimental::RigSide side, std::string_view alias) {
    return std::string(side == a0::m2::experimental::RigSide::left ? kLeftHeadingPrefix : kRightHeadingPrefix) + std::string(alias);
}

// ---------------------------------------------------------------------------------------------------------------------------------
// Draft wording; to be confirmed by the owner.
// (Not approved yet: the sentences below are proposals and may change before the owner has seen them.)

// Draft wording; to be confirmed by the owner. Shown when a press of the placement was taken and the record of it could not be written.
inline constexpr std::string_view kRecordWriteFailedDraft = "並びを覚えられませんでした";
// Draft wording; to be confirmed by the owner. Shown when the calibration of one pair is refused because the placement is not the one of
// the condition (the finding `placement-changed`).
inline constexpr std::string_view kPlacementChangedDraft = "並びが変わったため、校正できません。「設置・校正」を最初からやり直してください";
// Draft wording; to be confirmed by the owner. Shown when the calibration cannot make the condition of the placement in force from the
// condition in use (the finding `placement-unusable`: the two pictures would not overlap, or the condition made does not pass its checks;
// before stage 2 of #463 also a turn that was not supported). Nothing is written; the condition in use stays.
inline constexpr std::string_view kPlacementUnusableDraft =
    "この並び・向きでは、校正できませんでした。カメラの並びと向きを確かめてください。続く時は技術担当へ知らせてください";
// Draft wording; to be confirmed by the owner. Shown when the composite of a result cannot be made again because the placement of the
// result is not the placement now (the originals can still be output).
inline constexpr std::string_view kRemakeRefusedDraft = "撮った時と並びが違うため、作り直せません。元の画像は出力できます";
// Draft wording; to be confirmed by the owner. The form that names the body after the word of its side.
inline constexpr std::string_view kAliasOpen = "（";
inline constexpr std::string_view kAliasClose = "）";
// Draft wording; to be confirmed by the owner. The reasons of a refused swap or turn by scene (#464 M-7), for the scenes that end by
// themselves or by one action of a person: an estimate or the check of a hand step, the start or the stop of Live, a focus press, and a
// result on the screen. The scenes of a capture, a remake, a calibration and the camera settings keep the approved sentence 4.
inline constexpr std::string_view kChangeRefusedAlignmentDraft = "位置合わせの途中です。終わると、入れ替えと回転ができます";
inline constexpr std::string_view kChangeRefusedLiveDraft = "ライブの開始・停止の途中です。終わると、入れ替えと回転ができます";
inline constexpr std::string_view kChangeRefusedFocusDraft = "AF の途中です。終わると、入れ替えと回転ができます";
inline constexpr std::string_view kChangeRefusedResultDraft = "結果の画面を閉じると、入れ替えと回転ができます";
// Draft wording; to be confirmed by the owner. Said after sentence 5 when, while the record of the earlier placement could not be read, a press
// of the placement was taken in this run of the camera agent and could not be written (#464 M-2): the placement now is lost at the next start.
inline constexpr std::string_view kRecordNotKeptDraft = "入れ替えと回転は、次に開く時まで覚えられません";
// Draft wording; to be confirmed by the owner. The labels of the buttons that turn both bodies by one quarter turn (the press TurnBoth),
// placed beside the button of sentence 6 that exchanges the sides (#464 M-14).
inline constexpr std::string_view kTurnBothRightButtonDraft = "2 台とも右に 90° 回す";
inline constexpr std::string_view kTurnBothLeftButtonDraft = "2 台とも左に 90° 回す";
// Draft wording; to be confirmed by the owner. The label and the tooltip of the button that opens the bubble holding the swap button, the
// two buttons that turn both bodies and the two buttons of each body (#463): they are not on the screen all the time, only in that bubble.
inline constexpr std::string_view kRigLayoutPanelButtonDraft = "並び・向き";
inline constexpr std::string_view kRigLayoutPanelToolTipDraft = "左右の入れ替えと、映像の回転を開く";
// Draft wording; to be confirmed by the owner. The two rows of the result of a capture taken at a placement for which no condition can be
// made (the condition's code `layout-uncovered`, #464 M-9): the originals are saved, no composite is made. They take the place of the rows
// that say that the condition could not be read, which send the person to the development screen.
inline constexpr std::string_view kResultPlacementUncoveredDraft = "原画像は保存しました。この並び・向きでは、つないだ画像を作れませんでした";
inline constexpr std::string_view kResultPlacementUncoveredNextDraft = "並び・向きを戻すか、「設置・校正」で校正してください";
// Draft wording; to be confirmed by the owner. The row of a result that offers the originals when a body was turned at a placement that is not
// today's (#464 M-15): the original of each body is saved as the body took it, not turned as the screen shows it.
inline constexpr std::string_view kResultOriginalsAsShotDraft = "元の画像は、カメラで撮ったままの向きで保存しています";
// Draft wording; to be confirmed by the owner. The reason of a refused swap or turn in a build of the camera agent that has no parts of the
// calibration (no reader, writer or maker of the condition of a placement): a press would only lose the joined picture, so it is never taken
// (#464 M-5). The build of the product, which has the parts, never says it.
inline constexpr std::string_view kChangeRefusedNoPartsDraft = "この組み方では、入れ替えと回転はできません";
// Draft wording; to be confirmed by the owner. The reason of a refused swap or turn after the close of a camera session was not confirmed (a
// capture, the preparation of the recording destination or the settings screen, #304): nothing ends it but a new start of the camera agent,
// so it does not say that the change is possible when something ends, as the sentences of the scenes above do.
inline constexpr std::string_view kChangeRefusedCloseUnconfirmedDraft =
    "カメラとの接続を閉じた事を確かめられませんでした。アプリを閉じて開き直すと、入れ替えと回転ができます";
// Draft wording; to be confirmed by the owner. The warning on the result of a calibration, before a person decides to use it, when the revision
// that the decision writes is the first of its chain to be written in the newer format of the condition (v4, #464 H-4): an app of a version
// before #463 cannot make the joined picture and the composite of that setting afterwards, and calibrating again at the earlier placement does
// not bring it back. Capture and the saving of the originals go on. A row only: no press is refused or added.
inline constexpr std::string_view kFirstNewFormatRevisionDraft =
    "この並び・向きの校正を使うと、前の版のアプリでは、この設定でつないだ画像を作れなくなります。撮影と元の画像の保存は続きます";
// Draft wording; to be confirmed by the owner. The reason of a refused swap or turn while Live View is stopped, its sessions are closed and no
// result is on the screen, but the alignment (the automatic adjustment or the hand steps that wait to be drawn) is still held: nothing ends it
// until Live View starts again (#304), so this sentence says to start Live View, where the sentence of the alignment under way says to wait.
inline constexpr std::string_view kChangeRefusedAlignmentUntilLiveDraft =
    "位置合わせが残っています。ライブを始めて位置合わせが終わると、入れ替えと回転ができます";
// Draft wording; to be confirmed by the owner. A row of the calibration's entrance when the placement in force has no condition that can draw it
// (the condition's code `layout-uncovered`, #463): the calibration still starts, from the two photographs it takes. It is said after the rows
// of the entrance that are the same in every placement, and before the row about the position of the hands.
inline constexpr std::string_view kEntryPlacementUncoveredDraft =
    "今の並び・向きの、つないだ映像の条件はまだありません。マットだけの写真と、図面を置いた写真から作ります";
// Draft wording; to be confirmed by the owner. A line of the result of a calibration that started from the photograph of the drawing (#463)
// when the left edge of the range had to be pulled in so that the left camera sees it: the head, the length with its unit, the tail. The
// length is the approximate length of the screen's own words ("約 59.4 mm"); nothing is stopped by it, the person looks at the sample.
inline constexpr std::string_view kDrawingStartLeftTrimHeadDraft = "回したカメラに合わせて、合成の範囲の左の端が";
inline constexpr std::string_view kDrawingStartLeftTrimTailDraft = " 内側になりました。図面の左の端が欠けていないか、見本で確かめてください";
// Draft wording; to be confirmed by the owner. Said after sentence 2 when the joined picture cannot be made for the placement in force and the
// calibration in force was made for another placement (the condition's code `layout-uncovered` always has that calibration behind it: it is
// said only after the condition was read): putting the placement back brings the joined picture back. The buttons of the placement are in the
// bubble that kRigLayoutPanelButtonDraft opens; the name in the brackets is that button's label. It names no camera.
inline constexpr std::string_view kRestoreCalibratedPlacementDraft = "校正した時の並び・向きに戻すと、つないだ映像が出ます。［並び・向き］から戻せます";

// Whether a result taken at `placement` says kResultOriginalsAsShotDraft: a body is turned, and the placement is not today's (CAM-A on the
// left, both 0 or both two quarter turns, the placements that the report v13 already says). Today's placements give no row.
[[nodiscard]] constexpr bool OriginalsStandAsShot(const a0::m2::experimental::RigPlacement& placement) noexcept {
    using namespace a0::m2::experimental;
    return !IsMountOrientationPlacement(placement) && (placement.left.turns.Count() != 0 || placement.right.turns.Count() != 0);
}

// The same for the result of one body (its registered index: 0 CAM-A, 1 CAM-B): the placement is not today's and that body is turned. A
// body that stands upright says nothing, even when the other one is turned (its original is the way the screen shows it). An index other than
// 0 or 1, or a placement that is not valid, says nothing.
[[nodiscard]] constexpr bool OriginalStandsAsShot(const a0::m2::experimental::RigPlacement& placement, std::size_t registered_index) noexcept {
    using namespace a0::m2::experimental;
    if (registered_index > 1 || !IsValidPlacement(placement) || IsMountOrientationPlacement(placement)) return false;
    const RigBody body = registered_index == 0 ? RigBody::cam_a : RigBody::cam_b;
    const PlacedCamera& placed = placement.left.body == body ? placement.left : placement.right;
    return placed.turns.Count() != 0;
}

// Sentence 5 followed by kRecordNotKeptDraft: the note when the record could not be read and a press taken since could not be written either.
// Sentence 5 itself is not changed; the draft follows it after a full stop.
[[nodiscard]] inline std::string RecordUnreadableNoteAfterPress() {
    return std::string(kRecordUnreadableNote) + "。" + std::string(kRecordNotKeptDraft);
}

// Sentence 2 followed by kRestoreCalibratedPlacementDraft: the line under the pictures when the joined picture cannot be made for the
// placement in force and the calibration in force is for another placement. Sentence 2 itself is not changed; the draft follows it after a full
// stop (a text of the pipe holds no line break). One text of about 280 bytes, under the 512 bytes of a text of the pipe.
[[nodiscard]] inline std::string CannotDrawLineWithRestore() {
    return std::string(kCannotDrawLine) + "。" + std::string(kRestoreCalibratedPlacementDraft);
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The words of a side

enum class RigWordForm {
    // "left camera", "right camera": no alias; for a sentence that goes through the pipe, and for today's placement in any form.
    plain,
    // "left camera (CAM-B)" when the body on that side is not the body that is there in today's placement; plain otherwise. For a sentence
    // that is shown on the screen only.
    with_alias_when_moved,
};

inline constexpr std::string_view kLeftCameraWord = "左のカメラ";
inline constexpr std::string_view kRightCameraWord = "右のカメラ";

// "左"/"右": the side alone (the word that stands before "のカメラ", "から順に" and so on).
[[nodiscard]] constexpr std::string_view SideInitial(a0::m2::experimental::RigSide side) {
    return side == a0::m2::experimental::RigSide::left ? std::string_view("左") : std::string_view("右");
}

// Whether the body on `side` is the body that is there in today's placement (CAM-A on the left, CAM-B on the right).
[[nodiscard]] constexpr bool IsTodaysBodyAt(const a0::m2::experimental::RigPlacement& placement, a0::m2::experimental::RigSide side) {
    using namespace a0::m2::experimental;
    return BodyAt(placement, side) == (side == RigSide::left ? RigBody::cam_a : RigBody::cam_b);
}

// The word of the camera on `side`: "左のカメラ" or "右のカメラ"; with_alias_when_moved adds "（CAM-B）" when the body there is not today's.
[[nodiscard]] inline std::string SideCameraWord(
    const a0::m2::experimental::RigPlacement& placement, a0::m2::experimental::RigSide side, RigWordForm form) {
    using namespace a0::m2::experimental;
    std::string word(side == RigSide::left ? kLeftCameraWord : kRightCameraWord);
    if (form == RigWordForm::with_alias_when_moved && !IsTodaysBodyAt(placement, side)) {
        word += std::string(kAliasOpen) + std::string(RigBodyAlias(BodyAt(placement, side))) + std::string(kAliasClose);
    }
    return word;
}

// The word of a body (its registered index: 0 CAM-A, 1 CAM-B): the word of the side where it sits now.
[[nodiscard]] inline std::string BodyCameraWord(
    const a0::m2::experimental::RigPlacement& placement, std::size_t registered_index, RigWordForm form) {
    using namespace a0::m2::experimental;
    return SideCameraWord(placement, SideOf(placement, RigBodyAtRegisteredIndex(registered_index)), form);
}

// The two words of the bodies in registered order, for the sentences that take a word for each body (the settings of the pair, the
// refusals of the checks).
[[nodiscard]] inline std::array<std::string, 2> BodyCameraWords(
    const a0::m2::experimental::RigPlacement& placement, RigWordForm form) {
    return {BodyCameraWord(placement, 0, form), BodyCameraWord(placement, 1, form)};
}

// The kind of the row of a refusal of a body ("refusalLeft"/"refusalRight"): the side where the body sits now.
[[nodiscard]] inline std::string_view RefusalRowKindOf(const a0::m2::experimental::RigPlacement& placement, std::size_t registered_index) {
    using namespace a0::m2::experimental;
    return SideOf(placement, RigBodyAtRegisteredIndex(registered_index)) == RigSide::left ? std::string_view("refusalLeft")
                                                                                         : std::string_view("refusalRight");
}

// The notes that a sentence of the calibration puts after the word of a side ("（CAM-B）" or empty), by side: [0] left, [1] right. Empty for
// today's placement.
[[nodiscard]] inline std::array<std::string, 2> SideAliasNotes(const a0::m2::experimental::RigPlacement& placement) {
    using namespace a0::m2::experimental;
    std::array<std::string, 2> notes;
    for (const RigSide side : {RigSide::left, RigSide::right}) {
        if (!IsTodaysBodyAt(placement, side)) {
            notes[SlotOf(side)] = std::string(kAliasOpen) + std::string(RigBodyAlias(BodyAt(placement, side))) + std::string(kAliasClose);
        }
    }
    return notes;
}

// The head of the columns of the camera settings panel: the word of each body's own column. The panel keeps its columns in alias order
// (CAM-A first); only the words in brackets follow the placement. "基準" stays only on CAM-A on the left, the panel's own head (the copy
// button of the panel is "B を A に揃える" by alias, so CAM-A is the column the other is made like). CAM-B on the left is "左" alone, so that
// the column that the copy writes is never named the reference (#464 M-6).
[[nodiscard]] inline std::string BodyColumnWord(const a0::m2::experimental::RigPlacement& placement, a0::m2::experimental::RigBody body) {
    using namespace a0::m2::experimental;
    if (SideOf(placement, body) != RigSide::left) return "右";
    return body == RigBody::cam_a ? "左・基準" : "左";
}

// The two sentences of the recording destination preparation while it runs (the body that is prepared first is CAM-B, whatever the sides).
// The words are the side where CAM-B sits now; no alias.
[[nodiscard]] inline std::string PreparationWaitSentence(const a0::m2::experimental::RigPlacement& placement) {
    using namespace a0::m2::experimental;
    return std::string(SideInitial(SideOf(placement, RigBody::cam_b))) + "のカメラが閉じたことを確認してから準備します。";
}
[[nodiscard]] inline std::string PreparationOrderSentence(const a0::m2::experimental::RigPlacement& placement) {
    using namespace a0::m2::experimental;
    return std::string(SideInitial(SideOf(placement, RigBody::cam_b))) + "から順に準備しています。";
}

} // namespace a0::phase0::experimental::rig_layout_text
