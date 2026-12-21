// Contracts of the words and the sentences of the placement of the two bodies (rig_layout_text.hpp) and of the text functions that take a
// word for a side (recalibration_text.hpp, still_preflight_text.hpp, capture_stage_text.hpp). Two things are held here:
//   - the six sentences that the owner approved are written once, character for character, and the drafts are marked as drafts;
//   - today's placement (CAM-A on the left, CAM-B on the right) gives today's words, byte for byte, in every one of those functions.
// No camera, no file.

#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/phase0/experimental/recalibration_text.hpp"
#include "a0/phase0/experimental/rig_layout_text.hpp"
#include "a0/phase0/experimental/still_preflight_text.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_text.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace a0::m2::experimental;
namespace words = a0::phase0::experimental::rig_layout_text;
namespace pre = a0::phase0::experimental::still_preflight_text;
namespace stage = a0::phase0::experimental::capture_stage_text;
namespace recal = a0::phase0::experimental::recalibration_text_detail;

int checks = 0;
int failures = 0;

void Check(bool passed, std::string_view name) {
    ++checks;
    if (passed) return;
    ++failures;
    std::cerr << "FAIL " << name << '\n';
}

RigPlacement Swapped() { return SwapSides(RigPlacement{}); }
RigPlacement Placement(RigBody left, int left_turns, RigBody right, int right_turns) {
    return RigPlacement{PlacedCamera{left, QuarterTurns::Check(left_turns)}, PlacedCamera{right, QuarterTurns::Check(right_turns)}};
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The approved sentences (the owner, 2026-12-17), written here again as the test's own copy.

void TestApprovedSentences() {
    Check(words::kNotCalibratedLine == "この並び・向きではまだ校正していません。ずれているかもしれません。「設置・校正」で 1 回校正してください",
        "sentence 1: the line while the placement is not calibrated");
    Check(words::kCannotDrawLine == "この並び・向きでは、つないだ映像を作れません。カメラごとの表示で確かめ、「設置・校正」で校正してください",
        "sentence 2: the joined picture cannot be drawn");
    Check(words::kResultNotCalibratedRow == "校正していない並び・向きで撮りました。ずれているかもしれません",
        "sentence 3: the row of a result taken with a placement that was not calibrated");
    Check(words::kChangeRefusedReason == "撮影・校正・カメラの設定の途中は、入れ替えと回転はできません", "sentence 4: the reason a change is refused");
    // From stage 2 the reason of a refused turn (rigLayout.turn.reason) is the reason of the refused exchange: this sentence for a capture, a
    // calibration and the settings, and a draft of the scene otherwise (#464 M-7). Every one of them names the exchange and the turn alike.
    Check(words::kChangeRefusedReason.find("入れ替え") != std::string_view::npos && words::kChangeRefusedReason.find("回転") != std::string_view::npos,
        "sentence 4 says both the exchange and the turn");
    Check(words::kRecordUnreadableNote == "前の並びの記録が読めなかったので、校正の時の並びで始めました", "sentence 5: the note of an unreadable record");
    Check(words::kSwapSidesButton == "左右を入れ替える" && words::kTurnRightButton == "右に 90° 回す" && words::kTurnLeftButton == "左に 90° 回す",
        "sentence 6: the three buttons");
    Check(words::kLeftHeadingPrefix == "左: " && words::kRightHeadingPrefix == "右: ", "the words before the alias of a heading");
    Check(words::HeadingOf(RigSide::left, "CAM-B") == "左: CAM-B" && words::HeadingOf(RigSide::right, "CAM-A") == "右: CAM-A", "a heading");
    // The words that the pipe carries are the words of the same text.
    Check(words::kLeftHeadingPrefix == "\xE5\xB7\xA6: " && words::kRightHeadingPrefix == "\xE5\x8F\xB3: ", "and the bytes of the two prefixes");
}

// The sentences that go through the pipe never name a camera (the pipe's rule for a displayed sentence); the alias form is for the screen.
void TestPipeSentencesNameNoCamera() {
    const std::string note_after_press = words::RecordUnreadableNoteAfterPress();
    const std::string cannot_draw_with_restore = words::CannotDrawLineWithRestore();
    for (const std::string_view sentence : {words::kNotCalibratedLine, words::kCannotDrawLine, words::kResultNotCalibratedRow,
             words::kChangeRefusedReason, words::kRecordUnreadableNote, words::kRecordWriteFailedDraft, words::kPlacementChangedDraft,
             words::kRemakeRefusedDraft, words::kPlacementUnusableDraft, words::kChangeRefusedAlignmentDraft, words::kChangeRefusedLiveDraft,
             words::kChangeRefusedFocusDraft, words::kChangeRefusedResultDraft, words::kRecordNotKeptDraft,
             words::kChangeRefusedNoPartsDraft, words::kResultOriginalsAsShotDraft,
             words::kChangeRefusedCloseUnconfirmedDraft, words::kChangeRefusedAlignmentUntilLiveDraft, words::kFirstNewFormatRevisionDraft,
             words::kEntryPlacementUncoveredDraft, words::kDrawingStartLeftTrimHeadDraft, words::kDrawingStartLeftTrimTailDraft,
             words::kRestoreCalibratedPlacementDraft, std::string_view(note_after_press), std::string_view(cannot_draw_with_restore)}) {
        Check(sentence.find("CAM") == std::string_view::npos, "a sentence of the pipe names no camera alias");
        Check(!sentence.empty() && sentence.size() <= 512U, "and is a text of the pipe's size");
    }
    // Every reason of a refused exchange names the exchange and the turn, since the turn carries the same reason (#464 M-7).
    for (const std::string_view reason : {words::kChangeRefusedReason, words::kChangeRefusedAlignmentDraft, words::kChangeRefusedLiveDraft,
             words::kChangeRefusedFocusDraft, words::kChangeRefusedResultDraft, words::kChangeRefusedNoPartsDraft,
             words::kChangeRefusedCloseUnconfirmedDraft, words::kChangeRefusedAlignmentUntilLiveDraft}) {
        Check(reason.find("入れ替え") != std::string_view::npos && reason.find("回転") != std::string_view::npos,
            "a reason of a refused change says both the exchange and the turn");
    }
}

void TestDraftsAreDrafts() {
    // The sentences that the owner has not approved are the only ones that are not in the list above; they must stay distinct from the approved ones.
    const std::set<std::string_view> approved{words::kNotCalibratedLine, words::kCannotDrawLine, words::kResultNotCalibratedRow,
        words::kChangeRefusedReason, words::kRecordUnreadableNote, words::kSwapSidesButton, words::kTurnRightButton, words::kTurnLeftButton};
    const std::vector<std::string_view> drafts{words::kRecordWriteFailedDraft, words::kPlacementChangedDraft, words::kRemakeRefusedDraft,
        words::kPlacementUnusableDraft, words::kChangeRefusedAlignmentDraft, words::kChangeRefusedLiveDraft, words::kChangeRefusedFocusDraft,
        words::kChangeRefusedResultDraft, words::kRecordNotKeptDraft, words::kTurnBothRightButtonDraft,
        words::kTurnBothLeftButtonDraft, words::kResultPlacementUncoveredDraft, words::kResultPlacementUncoveredNextDraft,
        words::kResultOriginalsAsShotDraft, words::kChangeRefusedNoPartsDraft,
        words::kChangeRefusedCloseUnconfirmedDraft, words::kChangeRefusedAlignmentUntilLiveDraft, words::kFirstNewFormatRevisionDraft,
        words::kEntryPlacementUncoveredDraft, words::kDrawingStartLeftTrimHeadDraft, words::kDrawingStartLeftTrimTailDraft,
        words::kRestoreCalibratedPlacementDraft};
    for (const std::string_view draft : drafts) {
        Check(approved.count(draft) == 0U, "a draft is not an approved sentence");
        Check(!draft.empty(), "a draft is a sentence");
    }
    Check(std::set<std::string_view>(drafts.begin(), drafts.end()).size() == drafts.size(), "the drafts differ from each other");
    Check(words::kRecordWriteFailedDraft == "並びを覚えられませんでした", "draft: the record could not be written");
    Check(words::kPlacementChangedDraft == "並びが変わったため、校正できません。「設置・校正」を最初からやり直してください", "draft: the placement changed");
    Check(words::kRemakeRefusedDraft == "撮った時と並びが違うため、作り直せません。元の画像は出力できます", "draft: the composite cannot be made again");
    // #468: a placement that the condition cannot draw lets the calibration start from the drawing; the left edge of the range may move in.
    Check(words::kEntryPlacementUncoveredDraft == "今の並び・向きの、つないだ映像の条件はまだありません。マットだけの写真と、図面を置いた写真から作ります",
        "draft: the way in of a placement that the condition cannot draw");
    Check(words::kDrawingStartLeftTrimHeadDraft == "回したカメラに合わせて、合成の範囲の左の端が" &&
              words::kDrawingStartLeftTrimTailDraft == " 内側になりました。図面の左の端が欠けていないか、見本で確かめてください",
        "draft: the left edge of the range moved in, before and after the number");
    // #463: the way back that is said after sentence 2 when a calibration for another placement stands behind a placement that cannot be drawn.
    Check(words::kRestoreCalibratedPlacementDraft == "校正した時の並び・向きに戻すと、つないだ映像が出ます。［並び・向き］から戻せます",
        "draft: putting the placement back to the calibrated one brings the joined picture back");
    {
        const std::string restore_line = words::CannotDrawLineWithRestore();
        // Sentence 2 is the start of the line, character for character; a full stop and the draft follow it, and nothing else.
        Check(restore_line.rfind(words::kCannotDrawLine, 0) == 0U, "the line with the way back starts with sentence 2, unchanged");
        Check(restore_line == std::string(words::kCannotDrawLine) + "。" + std::string(words::kRestoreCalibratedPlacementDraft),
            "the line with the way back is sentence 2, a full stop and the draft");
        Check(words::kCannotDrawLine == "この並び・向きでは、つないだ映像を作れません。カメラごとの表示で確かめ、「設置・校正」で校正してください",
            "and sentence 2 is the approved text");
        // The name in the brackets is the label of the button that opens the bubble of the placement (the same constant).
        Check(restore_line.find("［" + std::string(words::kRigLayoutPanelButtonDraft) + "］") != std::string::npos,
            "the line names the button of the placement by the label of the button");
        // The pipe's rules for a displayed text: no control character (so no line break), no camera alias, at most 512 bytes.
        Check(restore_line.find('\n') == std::string::npos && restore_line.find('\r') == std::string::npos, "the line holds no line break");
        Check(a0::phase0::experimental::IsWpdAgentV3DisplayText(restore_line), "the line is a displayed text of the pipe");
        Check(restore_line.size() <= 512U, "and it is no longer than a text of the pipe");
        // The drafts that go before and after it are not the same text as an approved sentence.
        Check(restore_line != std::string(words::kCannotDrawLine) && restore_line != std::string(words::kNotCalibratedLine),
            "the line with the way back is neither of the two approved lines");
    }
    Check(words::kAliasOpen == "（" && words::kAliasClose == "）", "draft: the alias in brackets after the word of a side");
    // #464 M-7: the reasons of a refused change by scene.
    Check(words::kChangeRefusedAlignmentDraft == "位置合わせの途中です。終わると、入れ替えと回転ができます", "draft: refused during an alignment");
    Check(words::kChangeRefusedLiveDraft == "ライブの開始・停止の途中です。終わると、入れ替えと回転ができます", "draft: refused while Live starts or stops");
    Check(words::kChangeRefusedFocusDraft == "AF の途中です。終わると、入れ替えと回転ができます", "draft: refused during a focus press");
    Check(words::kChangeRefusedResultDraft == "結果の画面を閉じると、入れ替えと回転ができます", "draft: refused while a result is on the screen");
    // #464 M-2: the note when the record cannot be read and a press since could not be written. Sentence 5 stays as it is, at the start.
    Check(words::kRecordNotKeptDraft == "入れ替えと回転は、次に開く時まで覚えられません", "draft: the presses are not kept");
    const std::string note = words::RecordUnreadableNoteAfterPress();
    Check(note == "前の並びの記録が読めなかったので、校正の時の並びで始めました。入れ替えと回転は、次に開く時まで覚えられません",
        "the note after a press that was not written: sentence 5, a full stop and the draft");
    Check(note.rfind(words::kRecordUnreadableNote, 0) == 0U, "and sentence 5 is the start of it, unchanged");
    // #464 M-14: the buttons that turn both bodies; the button text of the screen is to be the same text.
    Check(words::kTurnBothRightButtonDraft == "2 台とも右に 90° 回す" && words::kTurnBothLeftButtonDraft == "2 台とも左に 90° 回す",
        "draft: the two buttons that turn both bodies");
    Check(words::kTurnBothRightButtonDraft.find(words::kTurnRightButton) != std::string_view::npos &&
              words::kTurnBothLeftButtonDraft.find(words::kTurnLeftButton) != std::string_view::npos,
        "and they end with the words of the approved buttons of one body");
    // #463: the button that opens the bubble of the placement, and its tooltip; the button text and the tooltip of the screen are to be the same text.
    Check(words::kRigLayoutPanelButtonDraft == "並び・向き" && words::kRigLayoutPanelToolTipDraft == "左右の入れ替えと、映像の回転を開く",
        "draft: the button that opens the bubble of the placement, and its tooltip");
    for (const std::string_view panel : {words::kRigLayoutPanelButtonDraft, words::kRigLayoutPanelToolTipDraft}) {
        Check(approved.count(panel) == 0U && !panel.empty() && panel.find("CAM") == std::string_view::npos,
            "a word of the bubble's button is a draft, is not empty and names no camera alias");
        Check(std::find(drafts.begin(), drafts.end(), panel) == drafts.end(), "and it differs from every other draft");
    }
    // #464 M-9: the rows of a capture at a placement for which no condition can be made.
    Check(words::kResultPlacementUncoveredDraft == "原画像は保存しました。この並び・向きでは、つないだ画像を作れませんでした",
        "draft: the result of a capture at a placement without a condition");
    Check(words::kResultPlacementUncoveredNextDraft == "並び・向きを戻すか、「設置・校正」で校正してください",
        "draft: what to do after such a capture");
    // #464 M-15: the originals of a turned body are saved as the body took them.
    Check(words::kResultOriginalsAsShotDraft == "元の画像は、カメラで撮ったままの向きで保存しています", "draft: the originals stand as shot");
    // #464 M-5: a build without the parts of the calibration refuses every swap and turn.
    Check(words::kChangeRefusedNoPartsDraft == "この組み方では、入れ替えと回転はできません", "draft: refused in a build without the parts");
    // #304: a close of a camera that was not confirmed is refused until the application is opened again, so the sentence does not say that the
    // change is possible when something ends (the drafts of the scenes that end by themselves do).
    Check(words::kChangeRefusedCloseUnconfirmedDraft ==
              "カメラとの接続を閉じた事を確かめられませんでした。アプリを閉じて開き直すと、入れ替えと回転ができます",
        "draft: refused after a close of a camera was not confirmed");
    Check(words::kChangeRefusedCloseUnconfirmedDraft.find("終わる") == std::string_view::npos &&
              words::kChangeRefusedCloseUnconfirmedDraft.find("開き直") != std::string_view::npos,
        "and it says to open the application again, not that it ends");
    // #304: hand steps that wait while Live is stopped end only with a new start of Live, so the sentence says to start Live and not that the
    // alignment ends by itself (the alignment sentence of the scenes that do end by themselves stays as it was).
    Check(words::kChangeRefusedAlignmentUntilLiveDraft == "位置合わせが残っています。ライブを始めて位置合わせが終わると、入れ替えと回転ができます",
        "draft: refused while an alignment waits for the next start of Live");
    Check(words::kChangeRefusedAlignmentUntilLiveDraft.find("ライブを始めて") != std::string_view::npos &&
              words::kChangeRefusedAlignmentUntilLiveDraft != words::kChangeRefusedAlignmentDraft,
        "and it says to start Live, unlike the sentence of the alignment that ends by itself");
    // #464 H-4: the warning on the result of a calibration that writes the first revision of the new format.
    Check(words::kFirstNewFormatRevisionDraft ==
              "この並び・向きの校正を使うと、前の版のアプリでは、この設定でつないだ画像を作れなくなります。撮影と元の画像の保存は続きます",
        "draft: the first revision of the new format makes the older application unable to make the composite");
    Check(words::kFirstNewFormatRevisionDraft.find("続きます") != std::string_view::npos &&
              words::kFirstNewFormatRevisionDraft.find("止まり") == std::string_view::npos,
        "and it says that the capture and the saving of the originals go on, and does not say that anything stops");
}

// #464 M-15: which placements say that the originals stand as shot. Today's placements (A on the left, both 0 or both two quarter turns) and
// the placements with no turn say nothing; a turned body at any other placement says it.
void TestOriginalsStandAsShot() {
    Check(!words::OriginalsStandAsShot(RigPlacement{}), "today, no turn: no row");
    Check(!words::OriginalsStandAsShot(Placement(RigBody::cam_a, 2, RigBody::cam_b, 2)), "today, both turned by two: no row");
    Check(!words::OriginalsStandAsShot(Swapped()), "swapped, no turn: no row");
    Check(words::OriginalsStandAsShot(Placement(RigBody::cam_a, 1, RigBody::cam_b, 1)), "A on the left, both turned by one: the row");
    Check(words::OriginalsStandAsShot(Placement(RigBody::cam_a, 0, RigBody::cam_b, 2)), "A on the left, one body turned by two: the row");
    Check(words::OriginalsStandAsShot(Placement(RigBody::cam_b, 2, RigBody::cam_a, 2)), "swapped, both turned by two: the row");
    Check(words::OriginalsStandAsShot(Placement(RigBody::cam_b, 3, RigBody::cam_a, 0)), "swapped, one body turned by three: the row");
    Check(words::kResultOriginalsAsShotDraft.find("CAM") == std::string_view::npos, "the row names no camera alias");

    // #304: the result of one body says it when that body is turned at a placement that is not today's; today's placements say nothing for
    // either body, and a body that stands upright says nothing even when the other one is turned.
    for (const std::size_t index : {std::size_t{0}, std::size_t{1}}) {
        Check(!words::OriginalStandsAsShot(RigPlacement{}, index), "one body, today, no turn: no row");
        Check(!words::OriginalStandsAsShot(Placement(RigBody::cam_a, 2, RigBody::cam_b, 2), index), "one body, today, both turned by two: no row");
        Check(!words::OriginalStandsAsShot(Swapped(), index), "one body, swapped, no turn: no row");
        Check(words::OriginalStandsAsShot(Placement(RigBody::cam_a, 1, RigBody::cam_b, 1), index), "one body, both turned by one: the row");
        Check(words::OriginalStandsAsShot(Placement(RigBody::cam_b, 2, RigBody::cam_a, 2), index), "one body, swapped, both turned by two: the row");
    }
    // A on the left turned by 0, B on the right turned by 2: B's original stands as shot, A's is upright.
    Check(!words::OriginalStandsAsShot(Placement(RigBody::cam_a, 0, RigBody::cam_b, 2), 0), "one body: the upright body says nothing");
    Check(words::OriginalStandsAsShot(Placement(RigBody::cam_a, 0, RigBody::cam_b, 2), 1), "one body: the turned body says it");
    // Swapped, B on the left turned by 3, A on the right turned by 0: the body is found by its registered index, not by its side.
    Check(words::OriginalStandsAsShot(Placement(RigBody::cam_b, 3, RigBody::cam_a, 0), 1), "one body, swapped: B turned by three says it");
    Check(!words::OriginalStandsAsShot(Placement(RigBody::cam_b, 3, RigBody::cam_a, 0), 0), "one body, swapped: A upright says nothing");
    // An index other than 0 or 1 says nothing (and throws nothing).
    Check(!words::OriginalStandsAsShot(Placement(RigBody::cam_a, 1, RigBody::cam_b, 1), 2), "one body: an index outside 0..1 says nothing");
}

// #464 H-3: the bodies turned one odd and one even are calibrated like any other placement, so there is no sentence of their own: a finding that
// names the removed reason is said as the code says it without that reason, and the sentences of the codes keep their words.
void TestTurnsDifferFinding() {
    namespace text = a0::phase0::experimental;
    const auto sentence_of = [](std::string code, std::string reason) {
        text::RecalibrationFinding finding;
        finding.code = std::move(code);
        finding.reason = std::move(reason);
        const auto sentence = text::RecalibrationFindingSentence(finding);
        return sentence.remedy.empty() ? sentence.reason : sentence.reason + "。" + sentence.remedy;
    };
    Check(sentence_of("placement-unusable", "") == words::kPlacementUnusableDraft, "placement-unusable without the reason: as before");
    Check(sentence_of("placement-unusable", "sides-differ-in-shape") == words::kPlacementUnusableDraft,
        "placement-unusable with the removed reason: the sentence of the code, not a draft of turns that differ");
    const auto no_overlap = sentence_of("no-overlap", "no-overlap");
    Check(no_overlap.find("向きがそろっていない") == std::string::npos && sentence_of("no-overlap", "sides-differ-in-shape").find("向きがそろっていない") == std::string::npos,
        "no-overlap: no sentence says that the turns of the two bodies differ");
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The words of a side

void TestSideWords() {
    const RigPlacement today;
    for (const auto form : {words::RigWordForm::plain, words::RigWordForm::with_alias_when_moved}) {
        Check(words::SideCameraWord(today, RigSide::left, form) == "左のカメラ", "today: the left camera, in every form");
        Check(words::SideCameraWord(today, RigSide::right, form) == "右のカメラ", "today: the right camera, in every form");
    }
    Check(words::BodyCameraWords(today, words::RigWordForm::plain) == std::array<std::string, 2>({"左のカメラ", "右のカメラ"}),
        "today: the words of the bodies in registered order are today's");
    Check(words::BodyCameraWords(today, words::RigWordForm::with_alias_when_moved) == std::array<std::string, 2>({"左のカメラ", "右のカメラ"}),
        "today: and have no alias");

    const RigPlacement swapped = Swapped();
    Check(words::SideCameraWord(swapped, RigSide::left, words::RigWordForm::plain) == "左のカメラ", "swapped: the left camera, plain");
    Check(words::SideCameraWord(swapped, RigSide::left, words::RigWordForm::with_alias_when_moved) == "左のカメラ（CAM-B）",
        "swapped: the left camera now is CAM-B, with its alias");
    Check(words::SideCameraWord(swapped, RigSide::right, words::RigWordForm::with_alias_when_moved) == "右のカメラ（CAM-A）",
        "swapped: the right camera now is CAM-A, with its alias");
    // The word of a body is the word of the side where the body sits now.
    Check(words::BodyCameraWord(swapped, 0, words::RigWordForm::plain) == "右のカメラ", "swapped: CAM-A is the right camera");
    Check(words::BodyCameraWord(swapped, 1, words::RigWordForm::plain) == "左のカメラ", "swapped: CAM-B is the left camera");
    Check(words::BodyCameraWord(swapped, 0, words::RigWordForm::with_alias_when_moved) == "右のカメラ（CAM-A）", "swapped: with the alias of CAM-A");
    Check(words::BodyCameraWord(swapped, 1, words::RigWordForm::with_alias_when_moved) == "左のカメラ（CAM-B）", "swapped: with the alias of CAM-B");
    // The turns do not change a word.
    const RigPlacement turned = Placement(RigBody::cam_a, 2, RigBody::cam_b, 2);
    Check(words::BodyCameraWords(turned, words::RigWordForm::with_alias_when_moved) == words::BodyCameraWords(RigPlacement{}, words::RigWordForm::plain),
        "both bodies turned by two: A is still on the left, so the words are today's");
    // The plain form has no alias in any placement.
    for (const RigPlacement& placement : {RigPlacement{}, swapped, turned, Placement(RigBody::cam_b, 1, RigBody::cam_a, 3)}) {
        for (const RigSide side : {RigSide::left, RigSide::right}) {
            const std::string plain = words::SideCameraWord(placement, side, words::RigWordForm::plain);
            Check(plain.find("CAM") == std::string::npos && plain.find("（") == std::string::npos, "the plain form has no alias");
        }
    }
}

void TestSideNotesAndKinds() {
    const RigPlacement today;
    Check(words::SideAliasNotes(today) == std::array<std::string, 2>({"", ""}), "today: no note after a word");
    Check(words::SideAliasNotes(Swapped()) == std::array<std::string, 2>({"（CAM-B）", "（CAM-A）"}), "swapped: the alias of the body on each side");
    Check(words::SideAliasNotes(Placement(RigBody::cam_a, 2, RigBody::cam_b, 2)) == std::array<std::string, 2>({"", ""}), "turned by two: no note");
    Check(words::RefusalRowKindOf(today, 0) == "refusalLeft" && words::RefusalRowKindOf(today, 1) == "refusalRight", "today: the kinds of the rows");
    Check(words::RefusalRowKindOf(Swapped(), 0) == "refusalRight" && words::RefusalRowKindOf(Swapped(), 1) == "refusalLeft",
        "swapped: the row of CAM-A is the right one");
    Check(words::BodyColumnWord(today, RigBody::cam_a) == "左・基準" && words::BodyColumnWord(today, RigBody::cam_b) == "右", "today: the heads of the columns");
    // #464 M-6: "基準" (the reference) belongs to CAM-A on the left only. With CAM-B on the left the column says the side alone, so that the
    // heading does not call CAM-B the reference beside the press that aligns B to A. (Before #464 this expected "左・基準" for CAM-B.)
    Check(words::BodyColumnWord(Swapped(), RigBody::cam_a) == "右" && words::BodyColumnWord(Swapped(), RigBody::cam_b) == "左",
        "swapped: the left body is CAM-B, and the column says the side alone");
    Check(words::BodyColumnWord(Placement(RigBody::cam_a, 2, RigBody::cam_b, 2), RigBody::cam_a) == "左・基準" &&
              words::BodyColumnWord(Placement(RigBody::cam_a, 2, RigBody::cam_b, 2), RigBody::cam_b) == "右",
        "A on the left, both turned by two: the heads of today");
    Check(words::BodyColumnWord(Placement(RigBody::cam_a, 1, RigBody::cam_b, 0), RigBody::cam_a) == "左・基準",
        "A on the left with turns that differ: A is still the reference");
    Check(words::BodyColumnWord(Placement(RigBody::cam_b, 1, RigBody::cam_a, 1), RigBody::cam_b) == "左" &&
              words::BodyColumnWord(Placement(RigBody::cam_b, 1, RigBody::cam_a, 1), RigBody::cam_a) == "右",
        "B on the left, turned: the side alone on both columns");
    Check(words::SideInitial(RigSide::left) == "左" && words::SideInitial(RigSide::right) == "右", "the side alone");
    Check(words::IsTodaysBodyAt(today, RigSide::left) && words::IsTodaysBodyAt(today, RigSide::right) && !words::IsTodaysBodyAt(Swapped(), RigSide::left),
        "which body is today's");
}

void TestPreparationSentences() {
    // The sentences that the recording destination preparation says (wpd_camera_agent_v3_session.hpp): today's bytes for today's placement.
    Check(words::PreparationWaitSentence(RigPlacement{}) == "右のカメラが閉じたことを確認してから準備します。", "today: the wait sentence");
    Check(words::PreparationOrderSentence(RigPlacement{}) == "右から順に準備しています。", "today: the order sentence");
    Check(words::PreparationWaitSentence(Swapped()) == "左のカメラが閉じたことを確認してから準備します。", "swapped: CAM-B is on the left");
    Check(words::PreparationOrderSentence(Swapped()) == "左から順に準備しています。", "swapped: and is prepared first");
    Check(words::PreparationWaitSentence(Swapped()).find("CAM") == std::string::npos, "and no sentence names an alias");
}

// ---------------------------------------------------------------------------------------------------------------------------------
// Today's bytes in the text functions that take a word

void TestRecalibrationWords() {
    Check(recal::CameraWord(0) == "左のカメラ" && recal::CameraWord(1) == "右のカメラ" && recal::CameraWord(2) == "左右どちらかのカメラ",
        "the words of the recalibration: today's");
    Check(recal::CameraWord(0, "") == "左のカメラ" && recal::CameraWord(1, "") == "右のカメラ", "an empty note changes nothing");
    Check(recal::CameraWord(0, "（CAM-B）") == "左のカメラ（CAM-B）", "a note stands after the word");

    a0::m2::experimental::recalibration::Display display{};
    display.has_mat = true;
    display.mat_lines.tilt_state = {a0::m2::experimental::recalibration::MatLineShown::inside, a0::m2::experimental::recalibration::MatLineShown::inside};
    display.mat_lines.tilt_deg = {3.9, 4.1};
    const auto wanted = a0::m2::experimental::recalibration::MatLineShown::inside;
    const std::string today_text = recal::TiltParts(display, wanted);
    Check(!today_text.empty() && today_text.find("左のカメラは ") == 0U && today_text.find("、右のカメラは ") != std::string::npos, "the tilt sentence of today");
    Check(recal::TiltParts(display, wanted, {std::string_view{}, std::string_view{}}) == today_text, "empty notes give today's sentence, byte for byte");
    const std::string swapped_text = recal::TiltParts(display, wanted, {std::string_view("（CAM-B）"), std::string_view("（CAM-A）")});
    Check(swapped_text.find("左のカメラ（CAM-B）は ") == 0U && swapped_text.find("、右のカメラ（CAM-A）は ") != std::string::npos,
        "the notes follow the words of the sides");
    const auto notes = words::SideAliasNotes(Swapped());
    Check(recal::TiltParts(display, wanted, {std::string_view(notes[0]), std::string_view(notes[1])}) == swapped_text, "and are the notes of the placement");
}

void TestRefusalRows() {
    using a0::phase0::experimental::StillPreflightKind;
    using a0::phase0::experimental::VerifiedStillPreflight;
    VerifiedStillPreflight quality;
    quality.kind = StillPreflightKind::Quality;
    VerifiedStillPreflight size;
    size.kind = StillPreflightKind::Size;
    VerifiedStillPreflight media;
    media.kind = StillPreflightKind::RecordingMedia;
    const std::array<const VerifiedStillPreflight*, 2> refused{&quality, &size};

    const auto today = pre::AgentRefusalRows(refused);
    Check(today.size() == 2U && today[0].kind == "refusalLeft" && today[1].kind == "refusalRight", "today: the kinds of the two rows");
    Check(today.size() == 2U && today[0].text == "左のカメラ：画質が JPEG Fine になっていません。カメラ本体で画質を JPEG Fine にしてから、もう一度［撮影］を押してください。このアプリはカメラの設定を変えません" &&
              today[1].text == "右のカメラ：画像サイズが L になっていません。カメラ本体で画像サイズを L にしてから、もう一度［撮影］を押してください。このアプリはカメラの設定を変えません",
        "today: the rows' sentences");

    // The overload with names, given today's names, gives the same rows byte for byte.
    const pre::BodyRowNames todays{{std::string(pre::kBodyWords[0]), std::string(pre::kBodyWords[1])},
        {std::string(pre::kRowKinds[0]), std::string(pre::kRowKinds[1])}};
    const auto again = pre::AgentRefusalRows(refused, todays);
    bool same = again.size() == today.size();
    for (std::size_t index = 0; same && index < today.size(); ++index) same = again[index].kind == today[index].kind && again[index].text == today[index].text;
    Check(same, "today's names give today's rows");
    const RigPlacement placement;
    const pre::BodyRowNames from_text{words::BodyCameraWords(placement, words::RigWordForm::plain),
        {std::string(words::RefusalRowKindOf(placement, 0)), std::string(words::RefusalRowKindOf(placement, 1))}};
    Check(from_text.words[0] == todays.words[0] && from_text.words[1] == todays.words[1] && from_text.kinds[0] == todays.kinds[0] &&
              from_text.kinds[1] == todays.kinds[1],
        "and the names that rig_layout_text makes for today's placement are today's names");

    // Swapped: CAM-A (body 0) is on the right, so its row is the right one.
    const RigPlacement swapped = Swapped();
    const pre::BodyRowNames moved{words::BodyCameraWords(swapped, words::RigWordForm::plain),
        {std::string(words::RefusalRowKindOf(swapped, 0)), std::string(words::RefusalRowKindOf(swapped, 1))}};
    const auto rows = pre::AgentRefusalRows(refused, moved);
    Check(rows.size() == 2U && rows[0].kind == "refusalRight" && rows[0].text == "右のカメラ：画質が JPEG Fine になっていません。カメラ本体で画質を JPEG Fine にしてから、もう一度［撮影］を押してください。このアプリはカメラの設定を変えません" &&
              rows[1].kind == "refusalLeft" && rows[1].text == "左のカメラ：画像サイズが L になっていません。カメラ本体で画像サイズを L にしてから、もう一度［撮影］を押してください。このアプリはカメラの設定を変えません",
        "swapped: the row of each body names the side where it sits now");
    Check(rows.size() == 2U && rows[0].text.find("CAM") == std::string::npos && rows[1].text.find("CAM") == std::string::npos, "and names no alias");

    // A body whose refusal has no row of its own (the recording destination) and a body that did not refuse make no row.
    const std::array<const VerifiedStillPreflight*, 2> one_row{&media, &size};
    const auto only = pre::AgentRefusalRows(one_row, moved);
    Check(only.size() == 1U && only[0].kind == "refusalLeft", "a refusal with no row of its own makes none");
    const std::array<const VerifiedStillPreflight*, 2> none{nullptr, nullptr};
    Check(pre::AgentRefusalRows(none, moved).empty() && pre::AgentRefusalRows(none).empty(), "nothing refused, no row");
}

void TestSettingsRows() {
    stage::SettingsPairSummary pair;
    pair.left = {100, 1, 125, 800, "自動", "分割"};
    pair.right = {200, 1, 125, 800, "自動", "分割"};
    pair.differences = {stage::SettingDifference::Iso};
    const auto today = stage::DescribeSettings(stage::SettingsStatus::NotApproved, std::nullopt, std::nullopt, &pair);
    const auto explicit_today = stage::DescribeSettings(stage::SettingsStatus::NotApproved, std::nullopt, std::nullopt, &pair, "左", "右");
    Check(today.has_value() && explicit_today.has_value(), "the settings of a pair with a difference have a text");
    if (!today || !explicit_today) return;
    Check(today->rows.size() == explicit_today->rows.size() && today->confirm.text == explicit_today->confirm.text, "today: the words are '左' and '右'");
    bool same = today->rows.size() == explicit_today->rows.size();
    for (std::size_t index = 0; same && index < today->rows.size(); ++index) {
        same = today->rows[index].kind == explicit_today->rows[index].kind && today->rows[index].text == explicit_today->rows[index].text;
    }
    Check(same, "today: the rows are the same");
    Check(today->rows.size() >= 2U && today->rows[0].text.rfind("左（ISO 100", 0) == 0U && today->rows[1].text.rfind("右（ISO 200", 0) == 0U,
        "today: the first row is the left body, the second the right one");

    // Swapped: the settings of CAM-A are read under the word of the side where it sits.
    const auto swapped = stage::DescribeSettings(stage::SettingsStatus::NotApproved, std::nullopt, std::nullopt, &pair, "右", "左");
    Check(swapped.has_value() && swapped->rows.size() >= 2U && swapped->rows[0].text.rfind("右（ISO 100", 0) == 0U &&
              swapped->rows[1].text.rfind("左（ISO 200", 0) == 0U,
        "swapped: CAM-A's settings are under the word of the right side");
    // The statuses that carry no pair are not changed by the words.
    const auto unread = stage::DescribeSettings(stage::SettingsStatus::Unread);
    Check(unread.has_value() && unread->rows.size() == 1U && unread->rows[0].text == "撮影の設定は、撮影を押した時に読みます", "the unread text is not changed");
}

} // namespace

int main() {
    TestApprovedSentences();
    TestPipeSentencesNameNoCamera();
    TestDraftsAreDrafts();
    TestOriginalsStandAsShot();
    TestTurnsDifferFinding();
    TestSideWords();
    TestSideNotesAndKinds();
    TestPreparationSentences();
    TestRecalibrationWords();
    TestRefusalRows();
    TestSettingsRows();
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
