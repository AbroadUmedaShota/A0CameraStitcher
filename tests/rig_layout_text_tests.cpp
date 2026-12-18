// Contracts of the words and the sentences of the placement of the two bodies (rig_layout_text.hpp) and of the text functions that take a
// word for a side (recalibration_text.hpp, still_preflight_text.hpp, capture_stage_text.hpp). Two things are held here:
//   - the six sentences that the owner approved are written once, character for character, and the three drafts are marked as drafts;
//   - today's placement (CAM-A on the left, CAM-B on the right) gives today's words, byte for byte, in every one of those functions.
// No camera, no file.

#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/phase0/experimental/recalibration_text.hpp"
#include "a0/phase0/experimental/rig_layout_text.hpp"
#include "a0/phase0/experimental/still_preflight_text.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <optional>
#include <set>
#include <string>
#include <string_view>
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
    // From stage 2 the reason of a refused turn (rigLayout.turn.reason) is this same sentence: it names the exchange and the turn alike, and
    // no other sentence is added for the turns.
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
    for (const std::string_view sentence : {words::kNotCalibratedLine, words::kCannotDrawLine, words::kResultNotCalibratedRow,
             words::kChangeRefusedReason, words::kRecordUnreadableNote, words::kRecordWriteFailedDraft, words::kPlacementChangedDraft,
             words::kRemakeRefusedDraft}) {
        Check(sentence.find("CAM") == std::string_view::npos, "a sentence of the pipe names no camera alias");
        Check(!sentence.empty() && sentence.size() <= 512U, "and is a text of the pipe's size");
    }
}

void TestDraftsAreDrafts() {
    // The three sentences that the owner has not approved are the only ones that are not in the list above; they must stay distinct from the approved ones.
    const std::set<std::string_view> approved{words::kNotCalibratedLine, words::kCannotDrawLine, words::kResultNotCalibratedRow,
        words::kChangeRefusedReason, words::kRecordUnreadableNote};
    const std::vector<std::string_view> drafts{words::kRecordWriteFailedDraft, words::kPlacementChangedDraft, words::kRemakeRefusedDraft};
    for (const std::string_view draft : drafts) {
        Check(approved.count(draft) == 0U, "a draft is not an approved sentence");
        Check(!draft.empty(), "a draft is a sentence");
    }
    Check(std::set<std::string_view>(drafts.begin(), drafts.end()).size() == 3U, "the three drafts differ from each other");
    Check(words::kRecordWriteFailedDraft == "並びを覚えられませんでした", "draft: the record could not be written");
    Check(words::kPlacementChangedDraft == "並びが変わったため、校正できません。「設置・校正」を最初からやり直してください", "draft: the placement changed");
    Check(words::kRemakeRefusedDraft == "撮った時と並びが違うため、作り直せません。元の画像は出力できます", "draft: the composite cannot be made again");
    Check(words::kAliasOpen == "（" && words::kAliasClose == "）", "draft: the alias in brackets after the word of a side");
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
    Check(words::BodyColumnWord(Swapped(), RigBody::cam_a) == "右" && words::BodyColumnWord(Swapped(), RigBody::cam_b) == "左・基準",
        "swapped: the left body is the reference");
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
    Check(today.size() == 2U && today[0].text == "左のカメラ：画質が JPEG Fine になっていません。" &&
              today[1].text == "右のカメラ：画像サイズが L になっていません。",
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
    Check(rows.size() == 2U && rows[0].kind == "refusalRight" && rows[0].text == "右のカメラ：画質が JPEG Fine になっていません。" &&
              rows[1].kind == "refusalLeft" && rows[1].text == "左のカメラ：画像サイズが L になっていません。",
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
    TestSideWords();
    TestSideNotesAndKinds();
    TestPreparationSentences();
    TestRecalibrationWords();
    TestRefusalRows();
    TestSettingsRows();
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
