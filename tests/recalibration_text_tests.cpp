// The words of the recalibration of camera B from one pair (#434 lane B; src/phase0/include/a0/phase0/experimental/recalibration_text.hpp):
// the guide, the names of the stages, the sentence for every reason (the fourteen refusals of the computation and the codes of the job), the lines
// of the result screen with their numbers and directions, the verdict lines (checked, unchecked, not usable) and what is said after the decision.
// The words of the flow follow (the refusals that the flow adds, the words on the choices, the rows of the screen by kind, the notes and the status lines).
// No camera, no file, no window. Every number below is a value of this test.
#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/phase0/experimental/recalibration_text.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_text.hpp"
#include <iostream>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace a0::phase0::experimental;
namespace rc = a0::m2::experimental::recalibration;
namespace gate = a0::m2::experimental::registration_gate;

namespace {
int checks = 0, failures = 0;
void Check(bool value, const char* what, int line) {
    ++checks;
    if (!value) { ++failures; std::cerr << "FAILED (line " << line << "): " << what << '\n'; }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)
bool Has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
bool HasLine(const std::vector<std::string>& lines, const std::string& part) {
    for (const auto& l : lines) if (Has(l, part)) return true;
    return false;
}
// Nothing the person reads names a path, a drive, a camera alias or a user.
bool Plain(const std::string& text) {
    for (const char* bad : {":\\", ":/", "\\\\", "/Users", "CAM-A", "CAM-B", "original.jpg", "仮Merge"}) if (Has(text, bad)) return false;
    return true;
}

// ---- Fixtures ----
rc::Display SampleDisplay() {
    rc::Display d;
    d.has_motion = true;
    d.motion.camera_motion_mm = {42.0, 0.3};
    d.motion.rotation_clockwise_deg = 0.3;
    d.pose.position_mm = 42.0;
    d.pose.tx_mm = 42.0;
    d.pose.tilt_deg = 0.1;
    d.pose.height_percent = 0.2;
    d.has_overlap = true;
    d.narrowest_overlap_mm = 118.0;
    d.seam_x_previous_mm = 650.0;
    d.seam_x_new_mm = 671.0;
    d.width_previous_px = 1800;
    d.width_new_px = 2220;
    d.height_previous_px = d.height_new_px = 1600;
    d.right_previous_mm = 740.0;
    d.right_new_mm = 782.0;
    d.has_new = true;
    d.has_edge_distance = true;
    d.edge_share_a = 0.12;
    d.edge_share_b = 0.09;
    return d;
}
RecalibrationGateFacts Gate(gate::GateState state) {
    RecalibrationGateFacts g;
    g.known = true;
    g.state = state;
    g.maximum_px = 0.4;
    g.limit_px = 1.0;
    g.measured_share = 0.86;
    return g;
}

void Guide() {
    const auto lines = RecalibrationGuideLines();
    CHECK(lines.size() == 7);
    CHECK(HasLine(lines, "カメラの間隔を変えた時だけ") && HasLine(lines, "撮影のたびには要りません"));   // when, and not every shot
    CHECK(HasLine(lines, "平行に動かして"));              // how to move the cameras
    CHECK(HasLine(lines, "いつも図面を置く面") && HasLine(lines, "線や模様の多い薄い紙を 1 枚") && HasLine(lines, "新しい基準の面"));   // what to put down, and where (the surface is not named)
    CHECK(HasLine(lines, "ピントを合わせ"));            // the fourth condition of the paper
    CHECK(HasLine(lines, "冊子") && HasLine(lines, "罫線"));
    CHECK(HasLine(lines, "高さ") && HasLine(lines, "ズーム"));   // what not to touch
    for (const auto& l : lines) CHECK(Plain(l) && !Has(l, "B を動かした"));
}

void Stages() {
    std::set<std::string> names, codes;
    for (const auto s : {RecalibrationStage::read_condition, RecalibrationStage::decode, RecalibrationStage::wide_search, RecalibrationStage::fine_fit, RecalibrationStage::bake,
        RecalibrationStage::check, RecalibrationStage::verify, RecalibrationStage::sample, RecalibrationStage::crops}) {
        CHECK(!RecalibrationStageName(s).empty() && Plain(RecalibrationStageName(s)));
        names.insert(RecalibrationStageName(s));
        codes.insert(std::string(RecalibrationStageCode(s)));
    }
    CHECK(names.size() == 9 && codes.size() == 9);
    // The computation's own stages keep their codes and map to the job's.
    for (const auto s : {rc::Stage::wide_search, rc::Stage::fine_fit, rc::Stage::bake, rc::Stage::check, rc::Stage::verify})
        CHECK(RecalibrationStageCode(RecalibrationStageOf(s)) == rc::StageCode(s));
    CHECK(RecalibrationStageName(RecalibrationStage::wide_search) == "大まかな探索" && RecalibrationStageName(RecalibrationStage::fine_fit) == "細かい合わせ");
}

// Every one of the fourteen refusals of the computation and every code of the job has its own sentence and a way to put it right.
void Sentences() {
    const rc::Refusal all[] = {rc::Refusal::no_overlap, rc::Refusal::band_uncovered, rc::Refusal::range_collapsed, rc::Refusal::estimate_failed, rc::Refusal::estimate_not_verified, rc::Refusal::tilt_exceeded,
        rc::Refusal::height_exceeded, rc::Refusal::profile_invalid, rc::Refusal::raster_too_large, rc::Refusal::raster_outside_sheet,
        rc::Refusal::creation_check_failed, rc::Refusal::reestimate_not_verified, rc::Refusal::reestimate_displacement, rc::Refusal::stopped};
    std::set<std::string> distinct;
    for (const auto r : all) {
        for (const auto klass : {FindingClass::no_candidate, FindingClass::rejected, FindingClass::unverified}) {
            const RecalibrationFinding f{klass, std::string(rc::RefusalCode(r)), {}};
            const auto s = RecalibrationFindingSentence(f);
            CHECK(!s.reason.empty() && !s.remedy.empty() && !Has(s.reason, "理由を特定できません") && Plain(s.reason) && Plain(s.remedy));
        }
        distinct.insert(RecalibrationFindingSentence({FindingClass::rejected, std::string(rc::RefusalCode(r)), {}}).reason);
    }
    CHECK(distinct.size() == 14);   // fourteen codes, fourteen different sentences (the unchecked variant of reestimate-not-verified is a fifteenth)
    const char* lane[] = {"no-v3-condition", "staging-exists", "staging-in-settings", "live-not-stopped", "decode-failed", "hash-mismatch", "size-mismatch", "profile-unreadable", "out-of-memory", "job-failed",
        "gate-undetermined", "gate-nothing-measured", "gate-content-unmeasured", "gate-dx-unmeasured", "gate-placement-unverified", "gate-not-run", "gate-fail",
        "gate-unconfirmed-content", "gate-one-sided-content", "gate-transition-outside-band", "gate-unknown", "reestimate-doubtful", "estimate-doubtful", "gate-line-not-met", "gate-line-unconfirmed",
        "sample-estimate-undetermined", "sample-estimate-doubtful", "sample-estimate-out-of-envelope", "sample-skipped", "sample-failed"};
    for (const auto* code : lane) {
        const auto s = RecalibrationFindingSentence({FindingClass::rejected, code, {}});
        CHECK(!s.reason.empty() && !s.remedy.empty() && !Has(s.reason, "理由を特定できません") && Plain(s.reason) && Plain(s.remedy));
    }
    // The reasons of an estimate that did not hold sharpen the sentence (the table of the design, 2.6).
    const auto reason = [](const char* r) { return RecalibrationFindingSentence({FindingClass::no_candidate, "estimate-not-verified", r}); };
    CHECK(Has(reason("unique-blocks").reason, "模様が足りません"));
    CHECK(Has(reason("prediction-uncertain").reason, "精度が出ません"));
    CHECK(Has(reason("residual-shape").reason, "一つの平面として合いませんでした") && Has(reason("residual-shape").remedy, "撮り直してください") && !Has(reason("residual-shape").reason, "浮いて") && !Has(reason("residual-shape").remedy, "平らに"));
    CHECK(Has(reason("not-converged").reason, "一つに決まりません") && Has(reason("starts-disagree").reason, "一つに決まりません"));
    CHECK(Has(reason("repeating-only").reason, "繰り返す模様"));
    CHECK(Has(reason("coarse-no-unique-blocks").reason, "同じ模様の繰り返し") && Has(reason("coarse-no-unique-blocks").remedy, "格子"));
    CHECK(Has(reason("coarse-inconsistent").reason, "大まかな位置") && Has(reason("coarse-ambiguous").reason, "大まかな位置"));
    CHECK(Has(reason("too-few-points").reason, "点が足りません") && Has(reason("no-overlap").reason, "重なり"));
    CHECK(reason("coarse-no-unique-blocks").reason != reason("unique-blocks").reason);
    CHECK(reason("unique-blocks").reason != reason("residual-shape").reason && reason("anything-else").reason != reason("unique-blocks").reason);
    // #456 Q27: the four rows of the table of "the position could not be decided". Each is the sentence the owner approved, word for word.
    {
        const auto doubt = [](const char* r) { return RecalibrationFindingSentence({FindingClass::no_candidate, "estimate-doubtful", r}); };
        const auto retry = std::string("もう一度撮ってください。続く時は技術担当へ知らせてください");
        // Row 1 and row 2: the computation did not finish, or failed half way. The same words wherever the reason comes from.
        for (const auto& s : {reason("time-budget"), doubt("time-budget"), RecalibrationDoubtfulReasonSentence("time-budget")}) {
            CHECK(s.reason == "位置の計算が時間内に終わりませんでした" && s.remedy == retry);
        }
        for (const auto& s : {reason("estimate-failed"), doubt("estimate-failed"), RecalibrationDoubtfulReasonSentence("estimate-failed")}) {
            CHECK(s.reason == "位置の計算が途中で失敗しました" && s.remedy == retry);
        }
        CHECK(!Has(reason("time-budget").remedy, "模様の多い紙") && !Has(reason("estimate-failed").remedy, "模様の多い紙"));
        // Row 3: the points were too few (the shortage side) is the new sentence; many points off (the doubtful side) is the sentence it was.
        CHECK(reason("brown-lowe").reason == "位置を測れた点が少なく、確かな値になりません" && reason("brown-lowe").remedy == "文字や図形が多い紙で撮り直してください");
        CHECK(doubt("brown-lowe").reason == "位置を測った点の多くが外れていて、確かな値になりません" && doubt("brown-lowe").remedy == "紙を替えて撮り直してください");
        CHECK(RecalibrationDoubtfulReasonSentence("brown-lowe").reason == doubt("brown-lowe").reason);
        CHECK(RecalibrationFindingSentence({FindingClass::rejected, "reestimate-doubtful", "brown-lowe"}).reason ==
            "新しい校正で確かめたところ、合っていない疑いが見つかりました（位置を測った点の多くが外れていて、確かな値になりません）");
        // Row 4: the patterns disagreed. The estimate-doubtful finding says it without a wrapper, as the sentence that was already in the table.
        for (const char* r : {"unique-blocks"}) {
            CHECK(doubt(r).reason == "位置を決める模様どうしが、互いに合いませんでした" && doubt(r).remedy == "撮り直してください。続く時は技術担当へ知らせてください");
            CHECK(!Has(doubt(r).reason, "足りません"));
        }
        // too-few-points in an estimate-doubtful finding (a stop on a later measurement) is not told as patterns that disagreed: it has the sentence it
        // had as estimate-not-verified. The other doubtful findings (the check on the new profile, the sample) keep the sentence they had.
        CHECK(doubt("too-few-points").reason == reason("too-few-points").reason && doubt("too-few-points").remedy == reason("too-few-points").remedy);
        CHECK(doubt("too-few-points").reason == "位置を測れる点が足りません" && !Has(doubt("too-few-points").reason, "互いに合いません"));
        CHECK(RecalibrationDoubtfulReasonSentence("too-few-points").reason == "位置を決める模様どうしが、互いに合いませんでした");
        CHECK(RecalibrationFindingSentence({FindingClass::rejected, "reestimate-doubtful", "too-few-points"}).reason ==
            "新しい校正で確かめたところ、合っていない疑いが見つかりました（位置を決める模様どうしが、互いに合いませんでした）");
        // A shortage keeps its sentence under the code that says so.
        CHECK(reason("unique-blocks").reason == "模様が足りません" && reason("unique-blocks").remedy == "文字や図形が上から下まである紙で撮り直してください");
        // Every sentence of the four rows is plain: no digit ratio, no backslash, no camera alias, and it fits a row of the agent's table.
        for (const char* r : {"time-budget", "estimate-failed", "brown-lowe", "unique-blocks"}) {
            for (const auto& s : {reason(r), doubt(r)}) {
                CHECK(Plain(s.reason) && Plain(s.remedy) && !Has(s.reason, "CAM-") && !Has(s.remedy, "CAM-") && !Has(s.reason, "\\") && !Has(s.remedy, "\\"));
                CHECK((s.reason + "。" + s.remedy).size() <= 512);
            }
        }
        // The pose over the line replaces the sentence of both codes of the estimate of the pair.
        const auto lines = RecalibrationFindingLines({{FindingClass::rejected, "tilt-exceeded", {}}, {FindingClass::no_candidate, "estimate-doubtful", "unique-blocks"}}, nullptr, nullptr);
        CHECK(lines.size() == 2 && Has(lines[1], "細かい合わせも確かな値になりませんでした") && !Has(lines[1], "互いに合いませんでした"));
    }
    // `no-overlap` of the computation is the wide search's alone; its reasons give different sentences where the person's next move differs, and
    // it is not the sentence of the estimator's reason of the same name.
    {
        const auto sentence = [](const char* r) { return RecalibrationFindingSentence({FindingClass::no_candidate, "no-overlap", r}); };
        const auto plain_overlap = sentence("");
        CHECK(Has(plain_overlap.reason, "重なっている所が見つかりません") && Has(plain_overlap.remedy, "文字や線がある紙") && Has(plain_overlap.remedy, "広げすぎた時"));
        for (const char* r : {"no-tiles", "insufficient-tiles", "outside-image", "no-correspondence", "a-reason-nobody-knows"}) CHECK(sentence(r).reason == plain_overlap.reason && sentence(r).remedy == plain_overlap.remedy);
        CHECK(Has(sentence("tied-starts").reason, "1 つに決まりません") && Has(sentence("tied-starts").remedy, "繰り返しの少ない"));
        CHECK(Has(sentence("fit-failed").reason, "当てはめが成り立ちませんでした") && Has(sentence("fit-failed").remedy, "技術担当"));
        CHECK(Has(sentence("prior-rejected").reason, "見当を作れませんでした") && Has(sentence("prior-rejected").remedy, "技術担当"));
        std::set<std::string> reasons;
        for (const char* r : {"", "tied-starts", "fit-failed", "prior-rejected"}) reasons.insert(sentence(r).reason);
        CHECK(reasons.size() == 4);
        // The words of the old sentence ("the interval is too wide") are not said for what is not the wide search's: its own code is not borrowed.
        CHECK(!Has(plain_overlap.reason, "左右の重なり") && sentence("a-reason-nobody-knows").reason == plain_overlap.reason);
        CHECK(RecalibrationFindingSentence({FindingClass::no_candidate, "no-overlap", "tied-starts"}).reason !=
            RecalibrationFindingSentence({FindingClass::no_candidate, "estimate-not-verified", "no-overlap"}).reason);
        for (const char* r : {"", "tied-starts", "fit-failed", "prior-rejected"}) CHECK(Plain(sentence(r).reason) && Plain(sentence(r).remedy) && !Has(sentence(r).reason, "no-overlap") && !Has(sentence(r).reason, r[0] ? r : "-"));
    }
    // The target camera does not see the rows of the raster: which edge, or all of them, or no common column. Each is its own sentence and
    // says what to do; none is the sentence of an overlap that was not found.
    {
        const auto sentence = [](const char* r) { return RecalibrationFindingSentence({FindingClass::no_candidate, "band-uncovered", r}); };
        const char* all_reasons[] = {"bottom", "top", "top-and-bottom", "all-rows", "no-common-column"};
        std::set<std::string> reasons;
        for (const char* r : all_reasons) {
            CHECK(!sentence(r).reason.empty() && !sentence(r).remedy.empty() && Plain(sentence(r).reason) && Plain(sentence(r).remedy));
            CHECK(!Has(sentence(r).reason, "band-uncovered") && !Has(sentence(r).reason, r) && !Has(sentence(r).reason, "重なっている所が見つかりません") && !Has(sentence(r).reason, "左右の重なり"));
            reasons.insert(sentence(r).reason);
        }
        CHECK(reasons.size() == 5);
        CHECK(Has(sentence("bottom").reason, "上下にずれて") && Has(sentence("bottom").reason, "下の端を B が写していません"));
        CHECK(Has(sentence("top").reason, "上下にずれて") && Has(sentence("top").reason, "上の端を B が写していません"));
        CHECK(Has(sentence("top-and-bottom").reason, "上と下の端を B が写していません"));
        for (const char* r : {"bottom", "top", "top-and-bottom"}) CHECK(Has(sentence(r).remedy, "上下の位置を元に近づけて") && Has(sentence(r).remedy, "「位置の変化」の行"));
        CHECK(Has(sentence("all-rows").reason, "どの行にも B が写っていません") && Has(sentence("all-rows").remedy, "位置を元に近づけて"));
        CHECK(Has(sentence("no-common-column").reason, "回っていて") && Has(sentence("no-common-column").remedy, "回りを元に近づけて"));
        // A reason that this table does not know is still a sentence about the rows, with a way to put it right.
        const auto other = sentence("a-reason-nobody-knows");
        CHECK(!other.reason.empty() && !other.remedy.empty() && !Has(other.reason, "nobody") && !reasons.count(other.reason));
        // The raster that has no width.
        const auto collapsed = RecalibrationFindingSentence({FindingClass::no_candidate, "range-collapsed", "no-width"});
        CHECK(Has(collapsed.reason, "幅が無くなります") && Has(collapsed.remedy, "位置を元に近づけて") && Has(collapsed.remedy, "技術担当") && Plain(collapsed.reason) && Plain(collapsed.remedy));
        CHECK(RecalibrationFindingSentence({FindingClass::no_candidate, "range-collapsed", {}}).reason == collapsed.reason);
        // The sentence of a check that refused is not about the interval alone (a move up or down gives it too) and does not say which.
        const auto check = RecalibrationFindingSentence({FindingClass::rejected, "creation-check-failed", {}});
        CHECK(Has(check.reason, "位置の変化が大きく") && Has(check.remedy, "間隔や上下の位置") && Has(check.remedy, "「位置の変化」の行") && !Has(check.reason, "間隔が広すぎ") && !Has(check.remedy, "間隔を少し狭めて"));
    }
    // Checked and wrong, and could not be checked, are told apart.
    const auto wrong = RecalibrationFindingSentence({FindingClass::rejected, "reestimate-not-verified", {}});
    const auto unchecked = RecalibrationFindingSentence({FindingClass::unverified, "reestimate-not-verified", {}});
    CHECK(wrong.reason != unchecked.reason && Has(wrong.reason, "範囲の外") && Has(unchecked.reason, "確かな値になりませんでした"));
    // A gate whose own setting is inconsistent, or that did not run, is a check that did not work: the sentence says so and sends the person on.
    {
        const auto undetermined = RecalibrationFindingSentence({FindingClass::rejected, "gate-undetermined", {}});
        CHECK(Has(undetermined.reason, "食い違い") && Has(undetermined.remedy, "技術担当") && !Has(undetermined.reason, "確かめられませんでした"));
        const auto timed_out = RecalibrationFindingSentence({FindingClass::rejected, "gate-not-run", "time-budget"});
        CHECK(Has(timed_out.reason, "時間内に終わりませんでした") && Has(timed_out.remedy, "撮り直す") && Has(timed_out.remedy, "技術担当"));
        for (const char* why : {"stage-failed", ""}) {
            const auto stopped = RecalibrationFindingSentence({FindingClass::rejected, "gate-not-run", why});
            CHECK(Has(stopped.reason, "処理が止まりました") && Has(stopped.remedy, "技術担当"));
        }
    }
    CHECK(Has(RecalibrationFindingSentence({FindingClass::rejected, "gate-fail", {}}).reason, "基準を超えました"));
    // The codes of the gate's findings each have their own sentence, and the ones that are not "too little to measure" are told apart from them.
    {
        const char* too_little[] = {"gate-nothing-measured", "gate-content-unmeasured", "gate-dx-unmeasured", "gate-placement-unverified"};
        std::set<std::string> reasons;
        for (const auto* code : too_little) {
            const auto s = RecalibrationFindingSentence({FindingClass::unverified, code, {}});
            CHECK(Has(s.reason, "確かめ") && Has(s.remedy, "確かめられます"));
            reasons.insert(s.reason);
        }
        CHECK(reasons.size() == 4);
        const auto unconfirmed = RecalibrationFindingSentence({FindingClass::rejected, "gate-unconfirmed-content", {}});
        CHECK(unconfirmed.reason == "継ぎ目の上に、ずれが細かいずれの線の近くか上に見えた所があり、測り直しても確かめられませんでした" && unconfirmed.remedy == "撮り直してください");
        // It does not say that the line was passed (a second measurement is asked for from a fraction of a pixel), and it does not send the person to the paper.
        for (const char* bad : {"基準を超え", "平らに", "置き直", "押さえ", "合格", "保証"}) CHECK(!Has(unconfirmed.reason, bad) && !Has(unconfirmed.remedy, bad));
        const auto one_sided = RecalibrationFindingSentence({FindingClass::rejected, "gate-one-sided-content", {}});
        CHECK(Has(one_sided.reason, "片方のカメラにだけ写っている所があります") && Has(one_sided.reason, "位置が合っていない疑いがあります") && one_sided.remedy == "撮り直してください");
        for (const char* bad : {"紙が浮", "平らに", "置き直", "押さえ"}) CHECK(!Has(one_sided.reason, bad) && !Has(one_sided.remedy, bad));
        // The sentence of a code does not change with the answer to Q1 (the class says whether it can be confirmed; the words say what was found).
        for (const char* code : {"gate-unconfirmed-content", "gate-one-sided-content"})
            CHECK(RecalibrationFindingSentence({FindingClass::rejected, code, {}}).reason == RecalibrationFindingSentence({FindingClass::unverified, code, {}}).reason);
        CHECK(Has(RecalibrationFindingSentence({FindingClass::rejected, "gate-transition-outside-band", {}}).remedy, "技術担当"));
        CHECK(Has(RecalibrationFindingSentence({FindingClass::rejected, "gate-unknown", "a-code-nobody-knows"}).remedy, "技術担当"));
        CHECK(!Has(RecalibrationFindingSentence({FindingClass::rejected, "gate-unknown", "a-code-nobody-knows"}).reason, "a-code-nobody-knows"));   // a code is never put on the screen
    }
    // A check or a sample that is undetermined for a reason beyond "too few marks" says "a sign that it does not fit", with the reason's own words;
    // the same table as the estimate of the pair (one place for the words of a reason), except unique-blocks and too-few-points, whose words
    // for a disagreement of the blocks differ from their words for a lack of marks (below).
    for (const char* code : {"reestimate-doubtful", "sample-estimate-doubtful"}) {
        const std::string head = std::string(code) == "reestimate-doubtful" ? "合っていない疑い" : "食い違いの印";
        const auto sentence = [&](const char* r) { return RecalibrationFindingSentence({FindingClass::rejected, code, r}); };
        CHECK(Has(sentence("residual-shape").reason, head) && Has(sentence("residual-shape").reason, "一つの平面として合いませんでした") && Has(sentence("residual-shape").remedy, "撮り直してください") && !Has(sentence("residual-shape").reason, "浮いて") && !Has(sentence("residual-shape").remedy, "平らに"));
        CHECK(Has(sentence("starts-disagree").reason, "一つに決まりません") && Has(sentence("coarse-ambiguous").reason, "大まかな位置"));
        CHECK(Has(sentence("brown-lowe").reason, "外れていて") && Has(sentence("fit-failed").reason, "当てはめ"));
        CHECK(Has(sentence("").reason, head) && Has(sentence("a-code-nobody-knows").reason, head) && !Has(sentence("a-code-nobody-knows").reason, "nobody"));
        CHECK(sentence("residual-shape").reason != RecalibrationFindingSentence({FindingClass::unverified, "reestimate-not-verified", "residual-shape"}).reason);
        // unique-blocks reaches a doubtful finding only when the blocks disagreed (a lack of marks never does): the sentence must not say
        // that the marks are too few, and says that the patterns that fix the place did not agree with each other.
        const auto blocks = sentence("unique-blocks");
        CHECK(Has(blocks.reason, head) && Has(blocks.reason, "互いに合いませんでした") && !Has(blocks.reason, "模様が足りません"));
        CHECK(blocks.remedy == "撮り直してください。続く時は技術担当へ知らせてください" && !Has(blocks.remedy, "置き直") && !Has(blocks.remedy, "紙を") && !Has(blocks.remedy, "文字や図形が上から下まである紙"));
        // too-few-points reaches a doubtful finding the same way (the fine stage stopped for want of points, and the coarse stage's blocks
        // disagreed): the sentence is the one of unique-blocks, not "too few points".
        const auto points = sentence("too-few-points");
        CHECK(Has(points.reason, head) && Has(points.reason, "互いに合いませんでした") && !Has(points.reason, "点が足りません") && !Has(points.reason, "模様が足りません"));
        CHECK(!Has(points.remedy, "置き直") && !Has(points.remedy, "紙を") && !Has(points.remedy, "文字や図形が多い紙") && points.reason == blocks.reason && points.remedy == blocks.remedy);
        CHECK(Plain(points.reason) && Plain(points.remedy));
        // The sentence of a lack of marks (estimate-not-verified) is the one that stays.
        CHECK(Has(RecalibrationFindingSentence({FindingClass::no_candidate, "estimate-not-verified", "unique-blocks"}).reason, "模様が足りません"));
        // and so is that of too-few-points, which stays what it was.
        CHECK(Has(RecalibrationFindingSentence({FindingClass::no_candidate, "estimate-not-verified", "too-few-points"}).reason, "位置を測れる点が足りません"));
    }
    // The sample's estimate shows a sign of misfit while the gate may have passed: the sentence itself says that "within the line" does not save it.
    CHECK(Has(RecalibrationFindingSentence({FindingClass::rejected, "sample-estimate-doubtful", "residual-shape"}).reason, "継ぎ目のずれが基準内でも、この校正は使えません"));
    CHECK(Has(RecalibrationFindingSentence({FindingClass::rejected, "reestimate-doubtful", "residual-shape"}).reason, "新しい校正で確かめたところ"));
    CHECK(Has(RecalibrationFindingSentence({FindingClass::rejected, "sample-estimate-doubtful", "residual-shape"}).reason, "見本の合成で"));
    // The tilt and the height send the person to the chart, not to a retake.
    CHECK(Has(RecalibrationFindingSentence({FindingClass::rejected, "tilt-exceeded", {}}).remedy, "チャート"));
    CHECK(Has(RecalibrationFindingSentence({FindingClass::rejected, "height-exceeded", {}}).remedy, "チャート"));
    // A code nobody knows gets a general sentence, never its own text.
    const auto unknown = RecalibrationFindingSentence({FindingClass::rejected, "no-such-code-xyz", {}});
    CHECK(Has(unknown.reason, "理由を特定できません") && !Has(unknown.reason, "xyz") && !Has(unknown.remedy, "xyz"));
    // The sentences speak of the cameras and the interval, not of one camera that was moved.
    for (const auto* code : lane) CHECK(!Has(RecalibrationFindingSentence({FindingClass::rejected, code, {}}).reason, "B を動かし"));
}

void PreviousOutsideEnvelope() {
    RecalibrationResultFacts facts;
    facts.display = SampleDisplay();
    facts.gate = Gate(gate::GateState::pass);
    const auto usual = RecalibrationResultLines(facts);
    CHECK(!HasLine(usual, "前の手直しは範囲の外だった"));
    facts.display.previous_outside_envelope = true;
    const auto lines = RecalibrationResultLines(facts);
    CHECK(lines.size() == usual.size() + 1 && lines.front() == "前の手直しは範囲の外だったため、校正の位置からの変化を出します" && Plain(lines.front()));
    CHECK(HasLine(lines, "A に対する B の位置の変化"));
}

// #468: when the start was made again from the pair with the drawing and the left edge of the range moved in, one line says by how much, right after the
// line of the range's size; without the field every line is today's.
void DrawingStartLeftTrim() {
    RecalibrationResultFacts facts;
    facts.display = SampleDisplay();
    facts.gate = Gate(gate::GateState::pass);
    facts.creation_checked = true;
    const auto usual = RecalibrationResultLines(facts);
    auto trimmed = facts;
    trimmed.drawing_start_left_trim_mm = 59.4;
    const auto lines = RecalibrationResultLines(trimmed);
    CHECK(lines.size() == usual.size() + 1);
    std::size_t range_line = lines.size();
    for (std::size_t i = 0; i < lines.size(); ++i)
        if (Has(lines[i], "合成の画像の大きさ:")) range_line = i;
    CHECK(range_line + 1 < lines.size());
    if (range_line + 1 < lines.size()) {
        const std::string want = "回したカメラに合わせて、合成の範囲の左の端が約 59.4 mm 内側になりました。図面の左の端が欠けていないか、見本で確かめてください";
        CHECK(lines[range_line + 1] == want && Plain(lines[range_line + 1]));
    }
    // Every other line is today's, in today's order.
    std::vector<std::string> without;
    for (std::size_t i = 0; i < lines.size(); ++i)
        if (!Has(lines[i], "回したカメラに合わせて")) without.push_back(lines[i]);
    CHECK(without == usual);
    // A trim that is not given leaves the lines as they were, and so does none of the other facts.
    CHECK(RecalibrationResultLines(facts) == usual);
}

void ResultLines() {
    RecalibrationResultFacts facts;
    facts.display = SampleDisplay();
    facts.gate = Gate(gate::GateState::pass);
    facts.creation_checked = true;
    const auto lines = RecalibrationResultLines(facts);
    CHECK(lines.size() == 7);
    CHECK(HasLine(lines, "A に対する B の位置の変化: 図面の右へ約 42 mm、上下は下へ約 0.3 mm"));
    CHECK(HasLine(lines, "回り 約 0.3°（画面で見て時計回り）") && HasLine(lines, "傾き 約 0.1°") && HasLine(lines, "高さ +0.2 %"));
    CHECK(HasLine(lines, "重なりの幅: いちばん狭い行で約 118 mm"));
    CHECK(HasLine(lines, "継ぎ目の位置が変わります: 図面の上で右へ約 21 mm（検品の時に見る場所が変わります）"));
    CHECK(HasLine(lines, "合成の画像の大きさ: 幅 1800 → 2220 画素（右の端が約 42 mm 広がります）、高さは同じ"));
    CHECK(HasLine(lines, "継ぎ目から写真の端まで: A は幅の 12 %、B は幅の 9 %"));
    CHECK(HasLine(lines, "継ぎ目のずれ: 基準内（最大 0.4 px、基準 1 px）。測れた行 86 %"));
    CHECK(HasLine(lines, "範囲の検査: 通りました"));
    for (const auto& l : lines) CHECK(Plain(l) && !Has(l, "B を動かした"));
    // The line of B's place says up and down on its own (a vertical slip must be seen), and left and up for the other signs.
    {
        auto f = facts;
        f.display.motion.camera_motion_mm = {-12.0, -0.4};
        f.display.motion.rotation_clockwise_deg = -0.2;
        const auto l = RecalibrationResultLines(f);
        CHECK(HasLine(l, "図面の左へ約 12 mm、上下は上へ約 0.4 mm") && HasLine(l, "反時計回り"));
        auto none = facts;
        none.display.motion.camera_motion_mm = {0.0, 0.0};
        none.display.pose.position_mm = 0.0;
        none.display.motion.rotation_clockwise_deg = 0.0;
        none.display.pose.tilt_deg = 0.0;
        none.display.pose.height_percent = 0.0;
        CHECK(HasLine(RecalibrationResultLines(none), "位置はほとんど変わっていません"));
        auto only_vertical = facts;
        only_vertical.display.motion.camera_motion_mm = {0.0, 3.0};
        CHECK(HasLine(RecalibrationResultLines(only_vertical), "左右はほぼ同じ、上下は下へ約 3 mm"));
    }
    // The direction is the drawing's, from `motion`: the camera's own coordinates (pose.tx), which are reversed by a half-turn mounting, change nothing.
    {
        auto reversed = facts;
        reversed.display.pose.tx_mm = -42.0;
        reversed.display.pose.rx_deg = 0.05;
        CHECK(RecalibrationResultLines(reversed).front() == lines.front());
    }
    // The seam: unchanged, moved left; the raster: unchanged, narrower, taller.
    {
        auto f = facts;
        f.display.seam_x_new_mm = f.display.seam_x_previous_mm;
        CHECK(HasLine(RecalibrationResultLines(f), "継ぎ目の位置は変わりません"));
        f.display.seam_x_new_mm = 630.0;
        CHECK(HasLine(RecalibrationResultLines(f), "図面の上で左へ約 20 mm"));
        f.display.right_new_mm = f.display.right_previous_mm;
        f.display.width_new_px = f.display.width_previous_px;
        const auto l = RecalibrationResultLines(f);
        CHECK(HasLine(l, "幅 1800 → 1800 画素") && !HasLine(l, "広がります") && !HasLine(l, "狭まります"));
        f.display.right_new_mm = 700.0;
        f.display.height_new_px = 1700;
        const auto l2 = RecalibrationResultLines(f);
        CHECK(HasLine(l2, "狭まります") && HasLine(l2, "高さ 1600 → 1700 画素"));
    }
    // A refusal before the plan was whole (the raster went outside the sheet) leaves the "after" side half filled: the width and the right
    // edge are known, the seam and the height are zero. No line may speak of the new seam or of a height that became 0.
    {
        auto f = facts;
        f.display.has_new = false;
        f.display.seam_x_new_mm = 0.0;
        f.display.height_new_px = 0;
        const auto l = RecalibrationResultLines(f);
        CHECK(l.size() == lines.size() - 2);
        CHECK(!HasLine(l, "継ぎ目の位置") && !HasLine(l, "合成の画像の大きさ") && !HasLine(l, "画素") && !HasLine(l, "650"));
        CHECK(HasLine(l, "A に対する B の位置の変化") && HasLine(l, "継ぎ目のずれ: 基準内"));   // what is known is still shown
        const auto screen = RecalibrationScreenLines(RecalibrationVerdict::unusable, {{FindingClass::rejected, "raster-outside-sheet", {}}}, f);
        CHECK(HasLine(screen, "用紙の外に出ます") && !HasLine(screen, "継ぎ目の位置") && !HasLine(screen, "合成の画像の大きさ"));
    }
    // A refusal after the wide search: its pose is a guide, said as one, in the place of the line that the fine stage's pose would have. When
    // the fine stage has its own pose the line is the usual one and the guide is not repeated.
    {
        auto f = facts;
        f.display.has_motion = false;
        f.display.has_new = false;
        f.display.has_start_motion = true;
        f.display.start_motion.camera_motion_mm = {-25.0, -17.0};
        f.display.start_motion.rotation_clockwise_deg = -1.2;
        const auto l = RecalibrationResultLines(f);
        CHECK(HasLine(l, "大まかな探索で見た、A に対する B の位置の変化（目安。傾きと高さは測っていません）: 図面の左へ約 25 mm、上下は上へ約 17 mm、回り 約 1.2°（画面で見て反時計回り）"));
        CHECK(!HasLine(l, "求められませんでした") && !HasLine(l, "傾き 約") && !HasLine(l, "高さ +"));
        for (const auto& line : l) CHECK(Plain(line));
        auto with_pose = f;
        with_pose.display.has_motion = true;
        const auto m = RecalibrationResultLines(with_pose);
        CHECK(HasLine(m, "A に対する B の位置の変化: 図面の右へ約 42 mm") && !HasLine(m, "大まかな探索で見た"));
        // Not moved at all, and a turn that is too small to say.
        f.display.start_motion.camera_motion_mm = {0.0, 0.0};
        f.display.start_motion.rotation_clockwise_deg = 0.0;
        CHECK(HasLine(RecalibrationResultLines(f), "（目安。傾きと高さは測っていません）: 位置はほとんど変わっていません") && !HasLine(RecalibrationResultLines(f), "回り"));
        // No guide, no motion: the old line, as before.
        f.display.has_start_motion = false;
        CHECK(HasLine(RecalibrationResultLines(f), "A に対する B の位置: 求められませんでした"));
    }
    // The rows that B does not see: the edge and the amount, in the raster's own pixel pitch; no line when nothing is missing.
    {
        auto f = facts;
        CHECK(!HasLine(RecalibrationResultLines(f), "B が写っていない所"));
        auto& s = f.display.target_cover_shortfall;
        s.present = true; s.rows_bottom = 26; s.bottom_mm = 2.6;
        CHECK(HasLine(RecalibrationResultLines(f), "B が写っていない所: 合成の範囲の下の端から約 2.6 mm"));
        s.rows_top = 37; s.top_mm = 3.7;
        CHECK(HasLine(RecalibrationResultLines(f), "B が写っていない所: 合成の範囲の上の端から約 3.7 mm、下の端から約 2.6 mm"));
        s.rows_bottom = 0; s.bottom_mm = 0;
        CHECK(HasLine(RecalibrationResultLines(f), "B が写っていない所: 合成の範囲の上の端から約 3.7 mm") && !HasLine(RecalibrationResultLines(f), "下の端から"));
        s.all_rows = true; s.rows_top = s.rows_bottom = 1600; s.top_mm = s.bottom_mm = 160;
        CHECK(HasLine(RecalibrationResultLines(f), "B が写っていない所: 合成の範囲のすべての行"));
        s.all_rows = false; s.rows_top = s.rows_bottom = 0; s.top_mm = s.bottom_mm = 0;   // no column in common: no rows to count
        CHECK(!HasLine(RecalibrationResultLines(f), "B が写っていない所"));
        s.present = false;
        for (const auto& line : RecalibrationResultLines(f)) CHECK(Plain(line));
    }
    // The raster's height and edges, when the raster follows the cover up or down: the amount that is not in the composite any more is said.
    {
        auto f = facts;
        f.display.top_previous_mm = 100.0; f.display.bottom_previous_mm = 260.0; f.display.top_new_mm = 100.0; f.display.bottom_new_mm = 260.0;
        CHECK(HasLine(RecalibrationResultLines(f), "合成の画像の大きさ: 幅 1800 → 2220 画素（右の端が約 42 mm 広がります）、高さは同じ") && !HasLine(RecalibrationResultLines(f), "合成に入りません"));
        f.display.height_new_px = 1473; f.display.bottom_new_mm = 242.0;
        CHECK(HasLine(RecalibrationResultLines(f), "高さ 1600 → 1473 画素（下の端が約 18 mm 上へ移り、図面の下の約 18 mm は合成に入りません）"));
        f.display.top_new_mm = 106.0;
        CHECK(HasLine(RecalibrationResultLines(f), "高さ 1600 → 1473 画素（上の端が約 6 mm 下へ移り、図面の上の約 6 mm は合成に入りません、下の端が約 18 mm 上へ移り、図面の下の約 18 mm は合成に入りません）"));
        f.display.height_new_px = 1700; f.display.top_new_mm = 90.0; f.display.bottom_new_mm = 265.0;
        const auto grown = RecalibrationResultLines(f);
        CHECK(HasLine(grown, "高さ 1600 → 1700 画素（上の端が約 10 mm 上へ広がります、下の端が約 5 mm 下へ広がります）") && !HasLine(grown, "合成に入りません"));
        for (const auto& line : grown) CHECK(Plain(line));
        // A refusal before the plan was whole shows no raster line, edges or not.
        f.display.has_new = false;
        CHECK(!HasLine(RecalibrationResultLines(f), "高さ 1600") && !HasLine(RecalibrationResultLines(f), "合成の画像の大きさ"));
    }
    // The tilt or the height over its line, beside an estimate that did not hold: the estimate's reason (a sheet that is not flat) is a symptom, and the
    // line says what comes first. Without the tilt the estimate's own sentence stays.
    {
        const RecalibrationFinding estimate{FindingClass::no_candidate, "estimate-not-verified", "residual-shape"};
        for (const char* over : {"tilt-exceeded", "height-exceeded"}) {
            const RecalibrationFinding pose{FindingClass::rejected, over, {}};
            for (const auto& findings : {std::vector<RecalibrationFinding>{pose, estimate}, std::vector<RecalibrationFinding>{estimate, pose}}) {
                const auto screen = RecalibrationFindingLines(findings);
                CHECK(screen.size() == 2);
                const auto& said = screen[findings.front().code == "estimate-not-verified" ? 0 : 1];
                CHECK(Has(said, "カメラの向きか高さの変化が許容を超えているため、細かい合わせも確かな値になりませんでした") && Has(said, "チャートでの校正") && !Has(said, "浮いている") && !Has(said, "机に直に"));
                CHECK(Has(screen[findings.front().code == "estimate-not-verified" ? 1 : 0], "チャートでの校正が要ります"));   // the tilt's own line is untouched
                CHECK(Plain(screen[0]) && Plain(screen[1]));
            }
        }
        const auto alone = RecalibrationFindingLines({estimate});
        CHECK(alone.size() == 1 && Has(alone.front(), "一つの平面として合いませんでした") && Has(alone.front(), "撮り直してください。続く時は技術担当へ知らせてください"));
        for (const char* bad : {"紙が浮", "平らでない", "平らに", "置き直"}) CHECK(!Has(alone.front(), bad));
        // The estimate of another kind of refusal is not changed either.
        CHECK(RecalibrationFindingLines({{FindingClass::rejected, "tilt-exceeded", {}}, {FindingClass::rejected, "creation-check-failed", {}}}).size() == 2);
        // The sentence of the finding itself does not depend on its neighbours (the screen's lines do).
        CHECK(Has(RecalibrationFindingSentence(estimate).reason, "一つの平面として合いませんでした"));
    }
    // The gate in each of its states: what it measured is always beside the verdict.
    {
        auto f = facts;
        f.gate = Gate(gate::GateState::undetermined);
        CHECK(HasLine(RecalibrationResultLines(f), "継ぎ目のずれ: 測れた所の最大 0.4 px（基準 1 px）。測れた行 86 %"));
        f.gate = Gate(gate::GateState::fail);
        CHECK(HasLine(RecalibrationResultLines(f), "継ぎ目のずれ: 基準を超えました（最大 0.4 px、基準 1 px）"));
        f.gate = Gate(gate::GateState::fail);
        f.gate.cause = gate::GateCause::unmeasurable;
        CHECK(HasLine(RecalibrationResultLines(f), "継ぎ目のずれ: 測れた所の最大 0.4 px（基準 1 px）。測れた行 86 %") && !HasLine(RecalibrationResultLines(f), "基準を超えました"));
        // The line is a fact and not a verdict: it never says that the seam was or was not checked (the finding says that).
        f.gate.maximum_px.reset();
        CHECK(HasLine(RecalibrationResultLines(f), "継ぎ目のずれ: 測れた値はありません。測れた行 86 %"));
        for (const auto& l : RecalibrationResultLines(f)) CHECK(!Has(l, "確かめられませんでした"));
        f.gate = Gate(gate::GateState::not_run);
        CHECK(HasLine(RecalibrationResultLines(f), "継ぎ目のずれ: 測っていません"));
        f.gate = RecalibrationGateFacts{};
        CHECK(HasLine(RecalibrationResultLines(f), "確かめていません"));
        f.gate = Gate(gate::GateState::pass);
        f.gate.maximum_px.reset();
        f.gate.measured_share = std::numeric_limits<double>::quiet_NaN();
        CHECK(HasLine(RecalibrationResultLines(f), "継ぎ目のずれ: 基準内（基準 1 px）"));
    }
    // A screen that could not compute anything still has no line that invents a number.
    {
        RecalibrationResultFacts empty;
        const auto l = RecalibrationResultLines(empty);
        CHECK(l.size() == 2 && HasLine(l, "求められませんでした") && HasLine(l, "確かめていません"));
    }
}

// A seam that does not reach the gate's line while both estimates held: the number and the line are said, in mm when the pitch is known,
// and nothing says that the calibration passed or is guaranteed. The sentence is made here and nowhere else.
void LineNotMet() {
    const RecalibrationFinding finding{FindingClass::unverified, kGateLineNotMetCode, {}};
    CHECK(std::string(kGateLineNotMetCode) == "gate-line-not-met" && HasLineNotMet({finding}) && !HasLineNotMet({}) &&
        !HasLineNotMet({RecalibrationFinding{FindingClass::rejected, "gate-fail", {}}}));
    RecalibrationGateFacts g;
    g.known = true; g.state = gate::GateState::fail; g.cause = gate::GateCause::displacement;
    g.maximum_px = 2.5; g.limit_px = 1.1; g.pitch_mm = 0.1; g.measured_share = 0.9;
    // In mm: the line and the largest value that was measured, two digits each.
    const auto s = RecalibrationFindingSentence(finding, &g);
    CHECK(s.reason == "継ぎ目のずれが、細かいずれの線（約 0.11 mm）に届いていません（見本の継ぎ目で測れた最大は 0.25 mm）");
    CHECK(Has(s.remedy, "見本を見て、使うかどうかを決めてください") && Has(s.remedy, "この数のまま"));
    CHECK(Plain(s.reason) && Plain(s.remedy));
    // The line is the condition's own value turned into mm: another pitch gives another number (nothing is fixed in the sentence).
    auto g2 = g; g2.pitch_mm = 0.2;
    CHECK(Has(RecalibrationFindingSentence(finding, &g2).reason, "約 0.22 mm") && Has(RecalibrationFindingSentence(finding, &g2).reason, "最大は 0.5 mm"));
    // Without a pitch the numbers are in output pixels; without the facts there is no number and no empty bracket.
    auto g3 = g; g3.pitch_mm = std::numeric_limits<double>::quiet_NaN();
    CHECK(Has(RecalibrationFindingSentence(finding, &g3).reason, "（約 1.1 px）") && Has(RecalibrationFindingSentence(finding, &g3).reason, "最大は 2.5 px"));
    auto g4 = g; g4.maximum_px.reset();
    CHECK(RecalibrationFindingSentence(finding, &g4).reason == "継ぎ目のずれが、細かいずれの線（約 0.11 mm）に届いていません");
    const auto bare = RecalibrationFindingSentence(finding);
    CHECK(bare.reason == "継ぎ目のずれが、細かいずれの線に届いていません" && !Has(bare.reason, "（") && !Has(bare.reason, "mm"));
    // It is not the sentence of an excess that was rejected, and it never claims that the line was met.
    CHECK(s.reason != RecalibrationFindingSentence({FindingClass::rejected, "gate-fail", {}}).reason);
    for (const auto* text : {&s.reason, &s.remedy}) CHECK(!Has(*text, "合格") && !Has(*text, "保証") && !Has(*text, "基準内") && !Has(*text, "届きました"));
    // The screen: the first line and the reason line carry the number; the verdict line of an unchecked calibration is not used.
    RecalibrationResultFacts facts;
    facts.display = SampleDisplay();
    facts.gate = g;
    facts.creation_checked = true;
    const auto lines = RecalibrationScreenLines(RecalibrationVerdict::usable_unverified, {finding}, facts);
    CHECK(lines.size() >= 4);
    CHECK(lines.front() == "継ぎ目のずれが、細かいずれの線（約 0.11 mm）に届いていない校正です。数と見本を見て、使うかどうかを決めてください");
    CHECK(lines[1] == s.reason + "。" + s.remedy);
    CHECK(HasLine(lines, "継ぎ目のずれ: 基準を超えました（最大 2.5 px、基準 1.1 px）"));   // the row of numbers is the one it always was
    for (const auto& l : lines) CHECK(Plain(l) && !Has(l, "合格") && !Has(l, "保証") && !Has(l, "未確認"));
    // Only a calibration that is offered says it: the same finding under another verdict keeps that verdict's line.
    CHECK(RecalibrationScreenLines(RecalibrationVerdict::unusable, {finding}, facts).front() == "この校正は使えません");
    CHECK(RecalibrationScreenLines(RecalibrationVerdict::usable, {}, facts).front() == "この校正は使えます");
    // Beside another finding of the unchecked kind the calibration is an unchecked one (the two kinds do not stand together), and each reason keeps its own line.
    const RecalibrationFinding other{FindingClass::unverified, "reestimate-not-verified", "too-few-points"};
    const auto both = RecalibrationScreenLines(RecalibrationVerdict::usable_unverified, {other, finding}, facts);
    CHECK(Has(both.front(), "未確認の校正") && !Has(both.front(), "届いていない") && HasLine(both, "新しい校正での確かめが、確かな値になりませんでした") && HasLine(both, "見本の継ぎ目で測れた最大は 0.25 mm"));
    // The lines of findings carry the numbers only when they are given them.
    CHECK(Has(RecalibrationFindingLines({finding}, &g).front(), "0.25 mm") && !Has(RecalibrationFindingLines({finding}).front(), "mm"));
    // After the decision: what was confirmed is said in the same words, without "unchecked" and without a pass.
    const auto confirmed = RecalibrationConfirmedText(4, true, true);
    CHECK(Has(confirmed, "細かいずれの線に届いていない校正として更新しました（改訂 4）") && !Has(confirmed, "未確認") && !Has(confirmed, "合格") && !Has(confirmed, "保証"));
    CHECK(RecalibrationConfirmedText(4, true) == RecalibrationConfirmedText(4, true, false) && Has(RecalibrationConfirmedText(4, true), "未確認の校正として更新しました"));
    // The kind of an unchecked calibration: one function decides it.
    {
        using K = RecalibrationUnverifiedKind;
        const RecalibrationFinding unchecked_finding{FindingClass::unverified, "gate-nothing-measured", {}};
        CHECK(RecalibrationUnverifiedKindOf(RecalibrationVerdict::usable_unverified, {finding}) == K::line_not_met);
        CHECK(RecalibrationUnverifiedKindOf(RecalibrationVerdict::usable_unverified, {unchecked_finding}) == K::unchecked);
        CHECK(RecalibrationUnverifiedKindOf(RecalibrationVerdict::usable_unverified, {other}) == K::unchecked);
        CHECK(RecalibrationUnverifiedKindOf(RecalibrationVerdict::usable_unverified, {finding, other}) == K::unchecked);
        CHECK(RecalibrationUnverifiedKindOf(RecalibrationVerdict::usable_unverified, {}) == K::unchecked);
        CHECK(RecalibrationUnverifiedKindOf(RecalibrationVerdict::usable, {}) == K::none);
        CHECK(RecalibrationUnverifiedKindOf(RecalibrationVerdict::unusable, {finding}) == K::none);
        CHECK(RecalibrationUnverifiedKindCode(K::line_not_met) == "line-not-met" && RecalibrationUnverifiedKindCode(K::unchecked) == "unchecked" && RecalibrationUnverifiedKindCode(K::none) == "none");
        // The first line, the words after the decision and the kind agree: the words of one kind are never the other's.
        const auto first_of = [&](K kind) {
            const std::vector<RecalibrationFinding> f = kind == K::line_not_met ? std::vector<RecalibrationFinding>{finding} : std::vector<RecalibrationFinding>{unchecked_finding};
            return RecalibrationScreenLines(RecalibrationVerdict::usable_unverified, f, facts).front();
        };
        CHECK(Has(first_of(K::line_not_met), "届いていない") && !Has(first_of(K::line_not_met), "未確認") && !Has(first_of(K::line_not_met), "確かめられ"));
        CHECK(Has(first_of(K::unchecked), "未確認") && !Has(first_of(K::unchecked), "届いていない"));
        CHECK(Has(RecalibrationConfirmedText(5, K::line_not_met), "届いていない") && !Has(RecalibrationConfirmedText(5, K::line_not_met), "未確認"));
        CHECK(Has(RecalibrationConfirmedText(5, K::unchecked), "未確認") && !Has(RecalibrationConfirmedText(5, K::unchecked), "届いていない"));
        CHECK(Has(RecalibrationConfirmedText(5, K::none), "校正を更新しました") && RecalibrationConfirmedText(5, K::none) == RecalibrationConfirmedText(5, false));
    }
    // The record of a confirmation, read back: the kind and the numbers; a record without a kind, with an unknown kind, or without its numbers says less.
    {
        using K = RecalibrationUnverifiedKind;
        const std::string sha(64, 'a');
        const auto record = [&](const std::string& tail) {
            return "{\"schema\":\"a0.pair-recalibration-confirmation.v1\",\"pairId\":\"pair-1\",\"sequence\":2,\"revisionSha256\":\"" + sha + "\",\"verdict\":\"usable-unverified\"," + tail + "}\n";
        };
        const auto numbers = ",\"seamMaximumPx\":2.5,\"seamLimitPx\":1.1,\"pitchMm\":0.1";
        const auto a = ParseRecalibrationConfirmation(record(std::string("\"unverified\":true,\"unverifiedKind\":\"line-not-met\"") + numbers + ",\"acknowledged\":true"));
        CHECK(a && a->unverified && a->kind == K::line_not_met && a->revision_sha256 == sha && a->seam_maximum_px && *a->seam_maximum_px == 2.5 && *a->seam_limit_px == 1.1 && a->pitch_mm && *a->pitch_mm == 0.1);
        const auto b = ParseRecalibrationConfirmation(record("\"unverified\":true,\"unverifiedKind\":\"unchecked\",\"acknowledged\":true"));
        CHECK(b && b->unverified && b->kind == K::unchecked && !b->seam_maximum_px);
        const auto older = ParseRecalibrationConfirmation(record("\"unverified\":true,\"acknowledged\":true"));   // a record without a kind
        CHECK(older && older->unverified && older->kind == K::unchecked);
        const auto unknown = ParseRecalibrationConfirmation(record(std::string("\"unverified\":true,\"unverifiedKind\":\"something-new\"") + numbers));
        CHECK(unknown && unknown->kind == K::unchecked);
        const auto no_numbers = ParseRecalibrationConfirmation(record("\"unverified\":true,\"unverifiedKind\":\"line-not-met\",\"seamMaximumPx\":2.5"));
        CHECK(no_numbers && no_numbers->kind == K::unchecked);
        const auto bad_number = ParseRecalibrationConfirmation(record("\"unverified\":true,\"unverifiedKind\":\"line-not-met\",\"seamMaximumPx\":nan,\"seamLimitPx\":1.1"));
        CHECK(bad_number && bad_number->kind == K::unchecked);
        const auto plain = ParseRecalibrationConfirmation(record("\"unverified\":false,\"unverifiedKind\":\"line-not-met\"" + std::string(numbers)));
        CHECK(plain && !plain->unverified && plain->kind == K::none);   // the flag decides: the kind is read only for an unchecked calibration
        CHECK(!ParseRecalibrationConfirmation("") && !ParseRecalibrationConfirmation("{}") && !ParseRecalibrationConfirmation("not json"));
        CHECK(!ParseRecalibrationConfirmation(std::string("{\"schema\":\"other\",\"revisionSha256\":\"x\",\"unverified\":true}")));
        CHECK(!ParseRecalibrationConfirmation(std::string(5000, ' ')));
        CHECK(!ParseRecalibrationConfirmation(record("\"unverified\":maybe")));
    }
}

void Verdicts() {
    CHECK(RecalibrationVerdictLine(RecalibrationVerdict::usable) == "この校正は使えます");
    CHECK(Has(RecalibrationVerdictLine(RecalibrationVerdict::usable_unverified), "未確認の校正"));
    CHECK(!Has(RecalibrationVerdictLine(RecalibrationVerdict::usable_unverified), "確かめられませんでした"));   // what was not checked is for the reason lines
    CHECK(RecalibrationVerdictLine(RecalibrationVerdict::unusable) == "この校正は使えません");
    CHECK(RecalibrationVerdictCode(RecalibrationVerdict::usable_unverified) == "usable-unverified");
    // The screen: the verdict first, then why, then the numbers.
    RecalibrationResultFacts facts;
    facts.display = SampleDisplay();
    facts.gate = Gate(gate::GateState::fail);
    facts.gate.cause = gate::GateCause::unmeasurable;
    facts.creation_checked = true;
    const std::vector<RecalibrationFinding> findings{{FindingClass::unverified, "gate-nothing-measured", {}}};
    const auto lines = RecalibrationScreenLines(RecalibrationVerdict::usable_unverified, findings, facts);
    CHECK(lines.size() >= 4 && Has(lines.front(), "未確認の校正"));
    CHECK(Has(lines[1], "継ぎ目のずれを確かめられませんでした。"));
    CHECK(Has(lines[2], "A に対する B の位置の変化"));
    // The check of the estimate on the new profile was not trusted but the gate passed: the screen must not say "the seam was not checked" and
    // "the seam is within the line" together. The verdict line says only that the calibration is unchecked; the reasons say what.
    {
        RecalibrationResultFacts passed;
        passed.display = SampleDisplay();
        passed.gate = Gate(gate::GateState::pass);
        passed.creation_checked = true;
        const std::vector<RecalibrationFinding> estimate_only{{FindingClass::unverified, "reestimate-not-verified", "too-few-points"}};
        const auto both = RecalibrationScreenLines(RecalibrationVerdict::usable_unverified, estimate_only, passed);
        CHECK(Has(both.front(), "未確認の校正") && HasLine(both, "新しい校正での確かめが、確かな値になりませんでした") && HasLine(both, "継ぎ目のずれ: 基準内"));
        CHECK(!HasLine(both, "継ぎ目のずれを確かめられませんでした"));
        for (const auto& l : both) CHECK(!(Has(l, "確かめられませんでした") && Has(l, "基準内")));
        // When the gate could not measure the seam, the reason line (not the verdict line, and not the numbers) says so, once.
        passed.gate = Gate(gate::GateState::fail);
        passed.gate.cause = gate::GateCause::unmeasurable;
        const std::vector<RecalibrationFinding> gate_only{{FindingClass::unverified, "gate-nothing-measured", {}}};
        const auto gate_lines = RecalibrationScreenLines(RecalibrationVerdict::usable_unverified, gate_only, passed);
        CHECK(!Has(gate_lines.front(), "確かめられませんでした") && Has(gate_lines[1], "継ぎ目のずれを確かめられませんでした"));
        std::size_t said = 0;
        for (const auto& l : gate_lines) said += Has(l, "確かめられませんでした") ? 1 : 0;
        CHECK(said == 1);
        // A gate that did not work and a calibration that is not offered: "can not be used" and "could not be checked" are not on one screen.
        passed.gate = Gate(gate::GateState::undetermined);
        const std::vector<RecalibrationFinding> broken{{FindingClass::rejected, "gate-undetermined", {}}};
        const auto broken_lines = RecalibrationScreenLines(RecalibrationVerdict::unusable, broken, passed);
        CHECK(broken_lines.front() == "この校正は使えません" && HasLine(broken_lines, "技術担当へ知らせてください"));
        for (const auto& l : broken_lines) CHECK(!Has(l, "確かめられませんでした"));
        // The estimate of the sample shows a misfit while the seam is within the line: the sentence says so, and the numbers stay facts.
        passed.gate = Gate(gate::GateState::pass);
        const std::vector<RecalibrationFinding> misfit{{FindingClass::rejected, "sample-estimate-doubtful", "starts-disagree"}};
        const auto misfit_lines = RecalibrationScreenLines(RecalibrationVerdict::unusable, misfit, passed);
        CHECK(HasLine(misfit_lines, "継ぎ目のずれが基準内でも、この校正は使えません") && HasLine(misfit_lines, "継ぎ目のずれ: 基準内"));
    }
    // A calibration that cannot be used says why in a way the person can act on.
    const auto refused = RecalibrationScreenLines(RecalibrationVerdict::unusable, {{FindingClass::rejected, "tilt-exceeded", {}}}, RecalibrationResultFacts{});
    CHECK(refused.front() == "この校正は使えません" && HasLine(refused, "チャートでの校正が要ります"));
    for (const auto& l : lines) CHECK(Plain(l));
    for (const auto& l : refused) CHECK(Plain(l));
}

void AfterTheDecision() {
    CHECK(Has(RecalibrationConfirmedText(3, false), "校正を更新しました（改訂 3）") && !Has(RecalibrationConfirmedText(3, false), "未確認"));
    CHECK(Has(RecalibrationConfirmedText(3, true), "未確認の校正として更新しました（改訂 3）"));
    for (const char* reason : {"condition-changed", "not-usable", "not-acknowledged", "write-failed", "readback-failed"}) {
        const auto text = RecalibrationNotConfirmedText(reason);
        CHECK(!text.empty() && Plain(text));
    }
    CHECK(Has(RecalibrationNotConfirmedText("condition-changed"), "撮り直してください"));
    CHECK(Has(RecalibrationNotConfirmedText("not-acknowledged"), "警告を見たうえで"));
    CHECK(Has(RecalibrationNotConfirmedText("write-failed"), "前の校正のまま"));
    // #456 Q25: the sentence for a result that could not be written, word for word. A reason that is not named gets the same sentence.
    CHECK(RecalibrationNotConfirmedText("write-failed") == "書けませんでした。前の校正のまま使います。続く時は技術担当へ知らせてください");
    CHECK(RecalibrationNotConfirmedText("a-reason-nobody-knows") == RecalibrationNotConfirmedText("write-failed"));
    CHECK(RecalibrationNotConfirmedText("write-failed") != RecalibrationNotConfirmedText("readback-failed"));
}

// A seam that could not be measured because a point near or over the line was not confirmed, with both estimates verified: the person decides.
void LineUnconfirmed() {
    CHECK(std::string(kGateLineUnconfirmedCode) == "gate-line-unconfirmed");
    const RecalibrationFinding finding{FindingClass::unverified, kGateLineUnconfirmedCode, {}};
    auto g = Gate(gate::GateState::fail);
    g.cause = gate::GateCause::unmeasurable;
    g.limit_px = 1.0;
    g.pitch_mm = 0.14;
    g.maximum_px = 0.36;
    const auto s = RecalibrationFindingSentence(finding, &g);
    CHECK(s.reason == "継ぎ目の上に、ずれが細かいずれの線（約 0.14 mm）の近くか上に見えた所がありました。測り直しても値がそろわず、確かめきれていません（測れた所の最大は 0.05 mm）");
    CHECK(s.remedy == "位置の確かめは取れています。見本の継ぎ目を見て、使うかどうかを決めてください");
    // The numbers come from the facts: another pitch gives other numbers, no pitch gives pixels, no facts give no number and no empty bracket.
    auto g2 = g; g2.pitch_mm = 0.2;
    CHECK(Has(RecalibrationFindingSentence(finding, &g2).reason, "約 0.2 mm") && Has(RecalibrationFindingSentence(finding, &g2).reason, "最大は 0.07 mm"));
    auto g3 = g; g3.pitch_mm = std::numeric_limits<double>::quiet_NaN();
    CHECK(Has(RecalibrationFindingSentence(finding, &g3).reason, "（約 1 px）") && Has(RecalibrationFindingSentence(finding, &g3).reason, "最大は 0.36 px"));
    auto g4 = g; g4.maximum_px.reset();
    CHECK(RecalibrationFindingSentence(finding, &g4).reason == "継ぎ目の上に、ずれが細かいずれの線（約 0.14 mm）の近くか上に見えた所がありました。測り直しても値がそろわず、確かめきれていません");
    const auto bare = RecalibrationFindingSentence(finding);
    CHECK(!Has(bare.reason, "（") && !Has(bare.reason, "mm") && Has(bare.reason, "細かいずれの線の近くか上に"));
    // It is not the sentence of the same finding when it is not offered, nor of an excess that was measured, and it claims nothing about the line.
    CHECK(s.reason != RecalibrationFindingSentence({FindingClass::rejected, "gate-unconfirmed-content", {}}, &g).reason);
    CHECK(s.reason != RecalibrationFindingSentence({FindingClass::unverified, kGateLineNotMetCode, {}}, &g).reason);
    for (const auto* text : {&s.reason, &s.remedy}) {
        CHECK(Plain(*text) && !Has(*text, "理由を特定できません"));
        for (const char* bad : {"合格", "保証", "基準内", "この校正は使えます", "平らに", "置き直", "押さえ", "基準を超え", "届きました"}) CHECK(!Has(*text, bad));
    }
    // The screen: an unchecked calibration; the first line is the general one (the number is in the reason line), and the kind is `unchecked`.
    RecalibrationResultFacts facts;
    facts.display = SampleDisplay();
    facts.gate = g;
    facts.creation_checked = true;
    CHECK(RecalibrationUnverifiedKindOf(RecalibrationVerdict::usable_unverified, {finding}) == RecalibrationUnverifiedKind::unchecked);
    const std::vector<RecalibrationFinding> findings{{FindingClass::unverified, "gate-content-unmeasured", {}}, finding};
    const auto lines = RecalibrationScreenLines(RecalibrationVerdict::usable_unverified, findings, facts);
    CHECK(Has(lines.front(), "未確認の校正です") && HasLine(lines, "（測れた所の最大は 0.05 mm）") && HasLine(lines, "継ぎ目の上の文字や線の多くを測れず"));
    for (const auto& l : lines) CHECK(Plain(l) && !Has(l, "合格") && !Has(l, "保証"));
    CHECK(RecalibrationScreenLines(RecalibrationVerdict::unusable, {{FindingClass::rejected, "gate-unconfirmed-content", {}}}, facts).front() == "この校正は使えません");
}

// The path of the mat: every code it gives has its own sentence and a next step; the range does not name one camera; the numbers are the screen's.
bool MatFree(const std::string& text) {
    for (const char* bad : {"A に対する B", "B が写していません", "B を動かし", "チャートでの校正が要ります", "合格", "保証", "原因は紙", "平らな紙なら直る", "紙を押さえれば直る",
             "折り目のせいで段が出る", "折り目の無い図面なら通る", "置き方を変えれば直る", "害はありません", "mat-", "mat_", "paper-shift"})
        if (Has(text, bad)) return false;
    return Plain(text);
}
rc::Display MatDisplay() {
    rc::Display d;
    d.has_mat = true;
    d.mat_lines.lines = rc::mat::kRecalibrationStopLines;
    d.mat_lines.tilt_deg = {3.9, 1.2};
    d.mat_lines.tilt_state = {rc::MatLineShown::exceeded, rc::MatLineShown::inside};
    d.mat_lines.bottom_cut_mm = 39.0;
    d.mat_lines.bottom_cut_state = rc::MatLineShown::exceeded;
    d.mat_lines.right_edge_mm = -3.3;
    d.mat_lines.right_edge_state = rc::MatLineShown::exceeded;
    return d;
}
void MatPath() {
    // The names of its stages.
    std::set<std::string> names, codes;
    for (const auto s : {RecalibrationStage::read_condition, RecalibrationStage::decode, RecalibrationStage::wide_search, RecalibrationStage::fine_fit, RecalibrationStage::bake,
        RecalibrationStage::check, RecalibrationStage::verify, RecalibrationStage::sample, RecalibrationStage::crops,
        RecalibrationStage::mat_grid, RecalibrationStage::mat_stage, RecalibrationStage::paper_shift}) {
        CHECK(!RecalibrationStageName(s).empty() && MatFree(RecalibrationStageName(s)));
        names.insert(RecalibrationStageName(s));
        codes.insert(std::string(RecalibrationStageCode(s)));
    }
    CHECK(names.size() == 12 && codes.size() == 12);

    RecalibrationResultFacts facts;
    facts.mat_path = true;
    facts.display = MatDisplay();
    const auto unknown = RecalibrationFindingSentence({FindingClass::rejected, "no-such-code-xyz", {}});
    // The codes of the stage of the mat, as the reason of `mat-refused` and as a code of their own: each has a sentence of its own and a next step.
    const char* stage_codes[] = {"mat-invalid-input", "mat-not-positively-oriented", "mat-alignment-spread-over-line", "mat-alignment-fraction-over-line", "mat-alignment-second-close",
        "mat-shape-degenerate", "mat-frame-degenerate", "mat-tilt-exceeded", "mat-tilt-boundary", "mat-bottom-cut-exceeded", "mat-right-edge-unmeasurable", "mat-right-edge-exceeded",
        "mat-right-edge-too-few-nodes", "mat-turn-undecided", "mat-turn-differs", "mat-paper-shift-over-line", "mat-paper-shift-doubtful", "mat-paper-shift-not-measured"};
    std::set<std::string> distinct;
    for (const auto* code : stage_codes) {
        const auto as_reason = RecalibrationFindingSentence({FindingClass::rejected, "mat-refused", code}, nullptr, &facts);
        const auto as_code = RecalibrationFindingSentence({FindingClass::rejected, code, {}}, nullptr, &facts);
        CHECK(!as_reason.reason.empty() && !as_reason.remedy.empty() && as_reason.reason != unknown.reason && MatFree(as_reason.reason) && MatFree(as_reason.remedy));
        CHECK(as_reason.reason == as_code.reason && as_reason.remedy == as_code.remedy);
        CHECK(!Has(as_reason.reason, "理由を特定できません"));
        // "撮り直す" on the path of the mat goes back to the first shot of the mat alone: the next step says to take the drawing off and start from there.
        if (std::string(code) != "mat-right-edge-exceeded")
            CHECK(Has(as_reason.remedy, "図面を外して、マットだけの撮影（1/2）からやり直してください") && !Has(as_reason.remedy, "図面を置いて撮る"));
        distinct.insert(as_reason.reason);
        // Without the screen's facts the same words come (the sentence does not need them), and without a number.
        const auto bare = RecalibrationFindingSentence({FindingClass::rejected, "mat-refused", code});
        CHECK(!bare.reason.empty() && MatFree(bare.reason) && MatFree(bare.remedy));
    }
    CHECK(distinct.size() == 18);
    CHECK(RecalibrationFindingSentence({FindingClass::rejected, "mat-refused", "a-reason-nobody-knows"}).reason != unknown.reason);
    CHECK(RecalibrationFindingSentence({FindingClass::rejected, "mat-refused", {}}).reason != unknown.reason);
    // The codes of the job's own for the mat.
    const char* job_codes[] = {"mat-grid-unavailable", "mat-grid-not-measured", "mat-pair-decode-failed", "mat-pair-hash-mismatch", "mat-pair-size-mismatch", "paper-shift-not-measured"};
    std::set<std::string> job_reasons;
    for (const auto* code : job_codes) {
        for (const auto klass : {FindingClass::no_candidate, FindingClass::rejected, FindingClass::unverified}) {
            const auto s = RecalibrationFindingSentence({klass, code, "methods-disagree"}, nullptr, &facts);
            CHECK(!s.reason.empty() && !s.remedy.empty() && s.reason != unknown.reason && MatFree(s.reason) && MatFree(s.remedy));
        }
        job_reasons.insert(RecalibrationFindingSentence({FindingClass::rejected, code, {}}).reason);
    }
    CHECK(job_reasons.size() == 6);
    // A sentence of the path of the mat is not the sentence of the path of one camera.
    CHECK(!Has(RecalibrationFindingSentence({FindingClass::unverified, "paper-shift-not-measured", {}}).reason, "理由を特定できません"));
    CHECK(Has(RecalibrationFindingSentence({FindingClass::unverified, "paper-shift-not-measured", {}}).remedy, "見本を見て、使うかどうかを決めてください"));

    // The numbers of the lines come from the screen's facts, with the line beside them.
    {
        const auto tilt = RecalibrationFindingSentence({FindingClass::rejected, "mat-refused", "mat-tilt-exceeded"}, nullptr, &facts);
        CHECK(Has(tilt.reason, "左のカメラは 3.9°") && Has(tilt.reason, "3.5°") && !Has(tilt.reason, "右のカメラは") && !Has(tilt.reason, "1.2°"));
        auto both = facts;
        both.display.mat_lines.tilt_deg = {3.9, 4.2};
        both.display.mat_lines.tilt_state = {rc::MatLineShown::exceeded, rc::MatLineShown::exceeded};
        const auto both_tilt = RecalibrationFindingSentence({FindingClass::rejected, "mat-refused", "mat-tilt-exceeded"}, nullptr, &both);
        CHECK(Has(both_tilt.reason, "左のカメラは 3.9°、右のカメラは 4.2°"));
        // The boundary is said as a boundary, never as inside and never as over.
        auto edge = facts;
        edge.display.mat_lines.tilt_deg = {3.4, 1.0};
        edge.display.mat_lines.tilt_state = {rc::MatLineShown::boundary, rc::MatLineShown::inside};
        const auto boundary = RecalibrationFindingSentence({FindingClass::rejected, "mat-refused", "mat-tilt-boundary"}, nullptr, &edge);
        CHECK(Has(boundary.reason, "左のカメラは 3.4°") && Has(boundary.reason, "3.5° の境目で、内とは言えません") && !Has(boundary.reason, "超えて") && MatFree(boundary.reason));
        CHECK(boundary.reason != tilt.reason);
        const auto bottom = RecalibrationFindingSentence({FindingClass::rejected, "mat-refused", "mat-bottom-cut-exceeded"}, nullptr, &facts);
        CHECK(Has(bottom.reason, "3.9 cm") && Has(bottom.reason, "3.5 cm"));
        const auto edge_line = RecalibrationFindingSentence({FindingClass::rejected, "mat-refused", "mat-right-edge-exceeded"}, nullptr, &facts);
        CHECK(Has(edge_line.reason, "3.3 mm") && Has(edge_line.reason, "止める線は 3 mm"));
        // A right edge that the mat could not measure is offered with the candidate (#468): the sentences say what was not confirmed and leave the decision
        // to the person; neither says that the calibration cannot be used or that the calibration before is kept. A right edge over its line stops, as above.
        const auto edge_short = RecalibrationFindingSentence({FindingClass::unverified, "right-edge-not-confirmed", "mat-right-edge-too-few-nodes"}, nullptr, &facts);
        CHECK(Has(edge_short.reason, "確かめていません") && Has(edge_short.remedy, "使うかどうかを決めてください") && Has(edge_short.remedy, "右の端まで届くように"));
        const auto edge_unmeasured = RecalibrationFindingSentence({FindingClass::unverified, "right-edge-not-confirmed", "mat-right-edge-unmeasurable"}, nullptr, &facts);
        CHECK(Has(edge_unmeasured.reason, "測れませんでした") && Has(edge_unmeasured.remedy, "使うかどうかを決めてください"));
        for (const auto& s : {edge_short, edge_unmeasured}) CHECK(!Has(s.reason + s.remedy, "使えません") && !Has(s.reason + s.remedy, "前の校正のまま"));
        // The three lines offered (the owner, 2026-12-27): a calibration past a line is offered with a warning. Each warning has its own sentence with the
        // screen's number and the line beside it, called a guide and never a line that stops; the next step says what to look at on the sample first.
        {
            const auto unknown_mat = RecalibrationFindingSentence({FindingClass::rejected, "mat-refused", "a-reason-nobody-knows"}).reason;
            const auto over_tilt = RecalibrationFindingSentence({FindingClass::unverified, "tilt-over-line", "exceeded"}, nullptr, &facts);
            CHECK(Has(over_tilt.reason, "左のカメラは 3.9°") && Has(over_tilt.reason, "目安の 3.5° を超えています") && !Has(over_tilt.reason, "右のカメラは") && !Has(over_tilt.reason, "1.2°"));
            const auto over_both = RecalibrationFindingSentence({FindingClass::unverified, "tilt-over-line", "exceeded"}, nullptr, &both);
            CHECK(Has(over_both.reason, "左のカメラは 3.9°、右のカメラは 4.2°"));
            const auto over_boundary = RecalibrationFindingSentence({FindingClass::unverified, "tilt-over-line", "boundary"}, nullptr, &edge);
            CHECK(Has(over_boundary.reason, "左のカメラは 3.4°") && Has(over_boundary.reason, "目安の 3.5° の境目です") && !Has(over_boundary.reason, "超えて") && over_boundary.reason != over_tilt.reason);
            // The state in the reason picks the cameras: with one camera over the line, the sentence of the boundary names none and gives no number.
            const auto no_boundary = RecalibrationFindingSentence({FindingClass::unverified, "tilt-over-line", "boundary"}, nullptr, &facts);
            CHECK(!Has(no_boundary.reason, "3.9°") && Has(no_boundary.reason, "境目です"));
            const auto over_bottom = RecalibrationFindingSentence({FindingClass::unverified, "bottom-cut-over-line", "3.9"}, nullptr, &facts);
            CHECK(Has(over_bottom.reason, "3.9 cm 上で終わります") && Has(over_bottom.reason, "目安は 3.5 cm まで") && Has(over_bottom.remedy, "見本の下の端"));
            const auto over_right = RecalibrationFindingSentence({FindingClass::unverified, "right-edge-over-line", "3.3"}, nullptr, &facts);
            CHECK(Has(over_right.reason, "3.3 mm") && Has(over_right.reason, "目安は 3 mm まで") && Has(over_right.remedy, "見本の右の端"));
            std::set<std::string> over_reasons;
            for (const auto& s : {over_tilt, over_both, over_boundary, no_boundary, over_bottom, over_right}) {
                CHECK(MatFree(s.reason) && MatFree(s.remedy) && s.reason != unknown.reason && s.reason != unknown_mat);
                CHECK(!Has(s.reason + s.remedy, "止める線") && !Has(s.reason + s.remedy, "使えません") && !Has(s.reason + s.remedy, "前の校正のまま"));
                CHECK(Has(s.remedy, "使うかどうかを決めてください"));
                over_reasons.insert(s.reason);
            }
            CHECK(over_reasons.size() == 6);
            for (const auto& s : {over_tilt, over_boundary, over_bottom, over_right}) CHECK(Has(s.remedy, "図面を外して、マットだけの撮影（1/2）からやり直してください"));
            CHECK(Has(over_bottom.remedy, "2 台のカメラが図面の下の端まで写すように") && Has(over_right.remedy, "マットを平らに置き直してから") && Has(over_right.remedy, "続く時は技術担当へ知らせてください"));
            // No candidate was made for another reason: the tilt is said with the same words, and the next step does not send to a sample that is not there.
            for (const char* state : {"exceeded", "boundary"}) {
                const auto& f = std::string(state) == "exceeded" ? facts : edge;
                const auto offered = RecalibrationFindingSentence({FindingClass::unverified, "tilt-over-line", state}, nullptr, &f);
                const auto stopped = RecalibrationFindingSentence({FindingClass::unverified, "tilt-over-line", std::string(state) + "-stopped"}, nullptr, &f);
                CHECK(stopped.reason == offered.reason && stopped.remedy == "やり直す前に、カメラの向きも直してください");
                CHECK(!Has(stopped.remedy, "見本") && !Has(stopped.remedy, "使うかどうか") && !Has(stopped.reason + stopped.remedy, "止める線"));
            }
            // Without the screen's facts the same words come, without a number.
            for (const auto& bare : {RecalibrationFindingSentence({FindingClass::unverified, "tilt-over-line", "exceeded"}), RecalibrationFindingSentence({FindingClass::unverified, "tilt-over-line", "boundary"}),
                     RecalibrationFindingSentence({FindingClass::unverified, "bottom-cut-over-line", "4.2"}), RecalibrationFindingSentence({FindingClass::unverified, "right-edge-over-line", "3.2"})})
                CHECK(!bare.reason.empty() && !bare.remedy.empty() && bare.reason != unknown.reason && bare.reason != unknown_mat && MatFree(bare.reason) && MatFree(bare.remedy) && !Has(bare.reason, "カメラは") && !Has(bare.reason, " cm") && !Has(bare.reason, " mm"));
            // The alias of the body on a side follows the word of the side, as in the sentences of a tilt that stops.
            auto noted = facts;
            noted.side_notes = {"（CAM-B）", "（CAM-A）"};
            CHECK(Has(RecalibrationFindingSentence({FindingClass::unverified, "tilt-over-line", "exceeded"}, nullptr, &noted).reason, "左のカメラ（CAM-B）は 3.9°"));
        }
        // #470: what a calibration is offered with instead of being stopped. Each sentence says what was not confirmed and leaves the decision to the
        // person on the sample; none says that the calibration cannot be used, and the number that the finding carries is in the sentence.
        {
            const auto numbering = RecalibrationFindingSentence({FindingClass::unverified, "numbering-not-confirmed", {}}, nullptr, &facts);
            const auto spread = RecalibrationFindingSentence({FindingClass::unverified, "mat-grid-methods-differ", "0.42"}, nullptr, &facts);
            const auto loose = RecalibrationFindingSentence({FindingClass::unverified, "mat-grid-fit-loose", "0.95"}, nullptr, &facts);
            const auto narrowed = RecalibrationFindingSentence({FindingClass::unverified, "alignment-range-narrowed", "35"}, nullptr, &facts);
            const auto over = RecalibrationFindingSentence({FindingClass::unverified, "paper-shift-left-out", "mat-paper-shift-over-line"}, nullptr, &facts);
            const auto doubtful = RecalibrationFindingSentence({FindingClass::unverified, "paper-shift-left-out", "mat-paper-shift-doubtful"}, nullptr, &facts);
            // The numbering that nothing confirms: for a want of marks, and when the check was made and did not hold (it does not blame the marks then).
            const auto not_agreed = RecalibrationFindingSentence({FindingClass::unverified, "numbering-not-confirmed", "not-agreed"}, nullptr, &facts);
            // The numbering moved by whole cells on the paper's word, with the number of cells.
            const auto moved_cells = RecalibrationFindingSentence({FindingClass::unverified, "numbering-moved", "5"}, nullptr, &facts);
            // The check that found the place of the right camera out of range, on a candidate that is offered: what was measured, not "could not be checked".
            const auto out_of_range = RecalibrationFindingSentence({FindingClass::unverified, "reestimate-out-of-range", "pose-out-of-range"}, nullptr, &facts);
            CHECK(Has(numbering.reason, "1 マス分かそれ以上ずれているかもしれません") && Has(numbering.reason, "目印が足りず") && Has(spread.reason, "0.42°") && Has(loose.reason, "0.95 画素") &&
                Has(narrowed.reason, "35 %"));
            CHECK(Has(not_agreed.reason, "1 マス分かそれ以上ずれているかもしれません") && !Has(not_agreed.reason, "目印が足りず") && not_agreed.reason != numbering.reason);
            CHECK(Has(moved_cells.reason, "約 5 マス分") && Has(moved_cells.reason, "動かしました"));
            CHECK(Has(out_of_range.reason, "外れていました") && !Has(out_of_range.reason, "確かな値になりませんでした") && !Has(out_of_range.remedy, "紙を替えて"));
            CHECK(Has(over.reason, "校正に入れていません") && Has(doubtful.reason, "校正に入れていません") && over.reason != doubtful.reason);
            std::set<std::string> said;
            for (const auto& s : {numbering, not_agreed, moved_cells, out_of_range, spread, loose, narrowed, over, doubtful}) {
                CHECK(!s.reason.empty() && Has(s.remedy, "使うかどうかを決めてください") && MatFree(s.reason) && MatFree(s.remedy));
                CHECK(!Has(s.reason + s.remedy, "使えません") && !Has(s.reason + s.remedy, "前の校正のまま") && !Has(s.reason + s.remedy, "前回"));
                said.insert(s.reason);
            }
            CHECK(said.size() == 9);
            // The same finding on a candidate that is not offered (the earlier policy) says what to do without the decision on the sample.
            const auto out_refused = RecalibrationFindingSentence({FindingClass::rejected, "reestimate-out-of-range", "pose-out-of-range"}, nullptr, &facts);
            CHECK(out_refused.reason == out_of_range.reason && !Has(out_refused.remedy, "使うかどうかを決めてください"));
        }
        // #470: a finding that says "checked and it looked wrong" on a candidate that is offered all the same (its class is unverified): the reason is the
        // one it always had, what to do next is to decide on the sample, and no sentence says that the calibration cannot be used. With its own class
        // (the earlier policy) every sentence is as it was.
        for (const auto& code : {std::pair<const char*, const char*>{"reestimate-doubtful", "residual-shape"}, {"sample-estimate-doubtful", "residual-shape"},
                 {"sample-estimate-out-of-envelope", ""}, {"gate-not-run", "time-budget"}, {"gate-not-run", ""}, {"gate-fail", ""}, {"gate-undetermined", ""},
                 {"gate-unconfirmed-content", ""}, {"gate-one-sided-content", ""}, {"gate-transition-outside-band", ""}, {"gate-unknown", ""}}) {
            const auto offered = RecalibrationFindingSentence({FindingClass::unverified, code.first, code.second}, nullptr, &facts);
            const auto refused = RecalibrationFindingSentence({FindingClass::rejected, code.first, code.second}, nullptr, &facts);
            if (!Has(offered.remedy, "使うかどうかを決めてください")) std::cerr << "offered sentence: " << code.first << std::endl;
            CHECK(Has(offered.remedy, "使うかどうかを決めてください") && Has(offered.remedy, refused.remedy) && !Has(refused.remedy, "使うかどうかを決めてください"));
            CHECK(!Has(offered.reason + offered.remedy, "使えません") && !Has(offered.reason + offered.remedy, "前の校正のまま"));
            if (std::string(code.first) != "sample-estimate-doubtful") CHECK(offered.reason == refused.reason);
            else CHECK(Has(refused.reason, "この校正は使えません") && Has(offered.reason, "位置が合っていないかもしれません"));
        }
        // The line of the range check says the share when the ranges were held to one, and is as it was when they were whole.
        {
            auto checked = facts;
            checked.creation_checked = true;
            const auto has = [](const std::vector<std::string>& lines, const char* part) {
                return std::any_of(lines.begin(), lines.end(), [&](const std::string& line) { return line.find(part) != std::string::npos; });
            };
            CHECK(has(RecalibrationResultLines(checked), "範囲の検査: 通りました（撮るたびの自動の合わせ込みが、今の範囲で効きます）"));
            checked.alignment_range_percent = 35;
            CHECK(has(RecalibrationResultLines(checked), "範囲の検査: 幅を狭めて通りました") && has(RecalibrationResultLines(checked), "約 35 %") &&
                !has(RecalibrationResultLines(checked), "今の範囲で効きます"));
        }
        // A verified check that left a displacement at the seam: offered with the number on the path of the mat, refused without one on the path of one pair.
        const auto moved_kept = RecalibrationFindingSentence({FindingClass::unverified, "reestimate-displacement", "4.7"}, nullptr, &facts);
        CHECK(Has(moved_kept.reason, "4.7 px") && Has(moved_kept.reason, "ずれが残っています") && Has(moved_kept.remedy, "使うかどうかを決めてください"));
        const auto moved_refused = RecalibrationFindingSentence({FindingClass::rejected, "reestimate-displacement", {}}, nullptr, &facts);
        CHECK(Has(moved_refused.reason, "基準を超えました") && moved_refused.reason != moved_kept.reason);
        // What the range lost to stay inside the sheet is said in the result lines, and only when something was lost.
        auto cut = facts;
        cut.display.has_new = true;
        cut.display.sheet_cut_right_mm = 22.4;
        const auto has_line = [](const std::vector<std::string>& lines, const char* part) {
            return std::any_of(lines.begin(), lines.end(), [&](const std::string& line) { return line.find(part) != std::string::npos; });
        };
        CHECK(has_line(RecalibrationResultLines(cut), "用紙の端までにしました") && has_line(RecalibrationResultLines(cut), "22.4 mm"));
        cut.display.sheet_cut_right_mm = 0;
        CHECK(!has_line(RecalibrationResultLines(cut), "用紙の端までにしました"));
        // A line that was not looked at gives no number.
        auto none = facts;
        none.display.mat_lines.bottom_cut_state = rc::MatLineShown::not_looked;
        CHECK(!Has(RecalibrationFindingSentence({FindingClass::rejected, "mat-refused", "mat-bottom-cut-exceeded"}, nullptr, &none).reason, "cm"));
    }

    // The range does not name the right camera: either may have moved. The path of one camera keeps its own words.
    {
        std::set<std::string> reasons;
        for (const char* r : {"bottom", "top", "top-and-bottom", "all-rows", "no-common-column", "something-else"}) {
            const auto mat = RecalibrationFindingSentence({FindingClass::no_candidate, "band-uncovered", r}, nullptr, &facts);
            const auto one = RecalibrationFindingSentence({FindingClass::no_candidate, "band-uncovered", r});
            CHECK(!mat.reason.empty() && !mat.remedy.empty() && MatFree(mat.reason) && MatFree(mat.remedy) && mat.reason != one.reason);
            CHECK(Has(one.reason, "B が") || Has(one.reason, "B の位置"));   // the sentence of the path of one camera is as it was
            reasons.insert(mat.reason);
        }
        CHECK(reasons.size() == 6);
        // #470: the sentences of the path of the mat say what the two cameras see and what to do. They do not say that a camera moved from where
        // it was at the last calibration: a calibration is what a person runs after moving one.
        for (const char* code : {"band-uncovered", "range-collapsed", "creation-check-failed"})
            for (const char* r : {"bottom", "top", "top-and-bottom", "all-rows", "no-common-column", "left-edge-uncovered", ""}) {
                const auto s = RecalibrationFindingSentence({FindingClass::no_candidate, code, r}, nullptr, &facts);
                for (const char* blame : {"前回", "元に近づけ", "位置が大きく変わり", "位置が上下に変わり", "位置の変化が大きく"}) CHECK(!Has(s.reason + s.remedy, blame));
            }
        CHECK(RecalibrationFindingSentence({FindingClass::no_candidate, "band-uncovered", "bottom"}).reason == "A に対する B の位置が上下にずれて、合成の範囲の下の端を B が写していません");
        const auto collapsed = RecalibrationFindingSentence({FindingClass::no_candidate, "range-collapsed", "no-width"}, nullptr, &facts);
        CHECK(MatFree(collapsed.reason) && MatFree(collapsed.remedy) && !Has(collapsed.reason, "A に対する B"));
        const auto left = RecalibrationFindingSentence({FindingClass::rejected, "creation-check-failed", "left-edge-uncovered"}, nullptr, &facts);
        const auto other = RecalibrationFindingSentence({FindingClass::rejected, "creation-check-failed", {}}, nullptr, &facts);
        CHECK(Has(left.reason, "左のカメラが、合成の範囲の左の端を写していません") && MatFree(left.remedy) && left.reason != other.reason && MatFree(other.reason) && MatFree(other.remedy));
        // The path of one camera does not change with the reason `left-edge-uncovered`.
        CHECK(RecalibrationFindingSentence({FindingClass::rejected, "creation-check-failed", "left-edge-uncovered"}).reason == RecalibrationFindingSentence({FindingClass::rejected, "creation-check-failed", {}}).reason);
        for (const char* code : {"raster-too-large", "raster-outside-sheet"}) {
            const auto s = RecalibrationFindingSentence({FindingClass::rejected, code, {}}, nullptr, &facts);
            CHECK(!s.reason.empty() && MatFree(s.reason) && MatFree(s.remedy));
        }
        // The run is the mat's when the display says so, even without the mark.
        RecalibrationResultFacts by_display;
        by_display.display = MatDisplay();
        CHECK(RecalibrationFindingSentence({FindingClass::no_candidate, "band-uncovered", "bottom"}, nullptr, &by_display).reason == RecalibrationFindingSentence({FindingClass::no_candidate, "band-uncovered", "bottom"}, nullptr, &facts).reason);
        // A facts that is not the mat's gives the sentences of the path of one camera, as they were.
        RecalibrationResultFacts one_camera;
        CHECK(RecalibrationFindingSentence({FindingClass::no_candidate, "band-uncovered", "bottom"}, nullptr, &one_camera).reason == RecalibrationFindingSentence({FindingClass::no_candidate, "band-uncovered", "bottom"}).reason);
    }

    // A grid that was not read: the camera, the part's reason, and one fixed next step that names no cause.
    {
        const std::string step = "前の校正のまま使えます。続く時は技術担当へ知らせてください";
        const char* part_reasons[] = {"picture-not-profile-size", "too-few-ridge-points", "no-grid-found", "fit-failed", "too-few-lines", "span-too-small", "view-too-small", "grid-not-square",
            "residual-too-large", "flatness-not-judged", "sheet-not-flat", "methods-disagree", "a-reason-nobody-knows"};
        std::set<std::string> reasons;
        for (const auto* r : part_reasons) {
            const auto s = RecalibrationFindingSentence({FindingClass::rejected, "mat-grid-not-measured", r}, nullptr, &facts, 0);
            CHECK(s.remedy == step && MatFree(s.reason) && Has(s.reason, "左のカメラ") && Has(s.reason, "マットの方眼") && !Has(s.reason, "nobody"));
            for (const char* bad : {"ピント", "紙を替え", "平らに", "押さえ", "置き方", "置き直"}) CHECK(!Has(s.remedy, bad) && !Has(s.reason, bad));
            reasons.insert(s.reason);
        }
        CHECK(reasons.size() == 13);
        CHECK(Has(RecalibrationFindingSentence({FindingClass::rejected, "mat-grid-not-measured", "methods-disagree"}, nullptr, &facts, 1).reason, "右のカメラ"));
        CHECK(Has(RecalibrationFindingSentence({FindingClass::rejected, "mat-grid-not-measured", "methods-disagree"}).reason, "左右どちらかのカメラ"));
        // The screen: one line for each camera, in the order left and right, and no number of a tilt of a camera that was not read.
        RecalibrationResultFacts refused;
        refused.mat_path = true;
        refused.mat_grid_refused = {true, true};
        const std::vector<RecalibrationFinding> findings{{FindingClass::rejected, "mat-grid-not-measured", "methods-disagree"}, {FindingClass::rejected, "mat-grid-not-measured", "no-grid-found"}};
        const auto lines = RecalibrationScreenLines(RecalibrationVerdict::unusable, findings, refused);
        CHECK(lines.size() >= 3 && lines.front() == "この校正は使えません");
        CHECK(Has(lines[1], "左のカメラ") && Has(lines[1], "食い違いました") && Has(lines[2], "右のカメラ") && Has(lines[2], "見つかりませんでした"));
        for (const auto& l : lines) CHECK(MatFree(l) && !Has(l, "°"));
        refused.mat_grid_refused = {false, true};
        const auto right_only = RecalibrationScreenLines(RecalibrationVerdict::unusable, {findings[0]}, refused);
        CHECK(Has(right_only[1], "右のカメラ") && !Has(right_only[1], "左のカメラ"));
        // The line of the place of B against A is left out when the path of the mat measured none (the path of one camera still says it).
        CHECK(!HasLine(lines, "A に対する B"));
        const auto one = RecalibrationScreenLines(RecalibrationVerdict::unusable, {{FindingClass::rejected, "tilt-exceeded", {}}}, RecalibrationResultFacts{});
        CHECK(HasLine(one, "A に対する B の位置: 求められませんでした"));
    }
}

// The sentences that the Camera Agent also sends: they pass the rule for a sentence of a display (valid UTF-8, within the size, no path, no
// time or date, no run id, no camera alias) and carry none of the judgements that the screens never make.
bool Sendable(const std::string& text) {
    if (!a0::phase0::experimental::IsWpdAgentV3DisplayText(text)) return false;
    for (const char* word : {"合格", "通った", "成功", "良い"}) if (Has(text, word)) return false;
    return Plain(text);
}

// The mark of the calibration in force and the words around it: when each sentence is said, and that it is said only then.
void MarkWords() {
    using S = RecalibrationMarkState;
    const S all[] = {S::not_calibrated, S::checked, S::unchecked, S::line_not_met, S::unknown};
    // Which states count as an unchecked calibration: `unknown` is on the side of unchecked.
    CHECK(!RecalibrationMarkIsUnchecked(S::not_calibrated) && !RecalibrationMarkIsUnchecked(S::checked));
    CHECK(RecalibrationMarkIsUnchecked(S::unchecked) && RecalibrationMarkIsUnchecked(S::line_not_met) && RecalibrationMarkIsUnchecked(S::unknown));

    // The record of the check is not found: only `unknown` says so, and it says that the calibration is treated as unchecked.
    for (const S state : all) CHECK(RecalibrationRecordMissingRow(state).has_value() == (state == S::unknown));
    const auto missing = RecalibrationRecordMissingRow(S::unknown);
    CHECK(missing && *missing == "この校正の確かめの記録が見つかりません。未確認として扱います");
    CHECK(missing && Sendable(*missing) && Has(*missing, "見つかりません") && Has(*missing, "未確認として扱います") && !Has(*missing, "B を動かした"));

    // A composite made on an unchecked calibration says so: the same sentence for the three states, nothing for the other two.
    for (const S state : all) CHECK(RecalibrationComposedOnUncheckedRow(state).has_value() == RecalibrationMarkIsUnchecked(state));
    for (const S state : {S::unchecked, S::line_not_met, S::unknown}) {
        const auto row = RecalibrationComposedOnUncheckedRow(state);
        CHECK(row && *row == "未確認の校正で合成しました" && Sendable(*row));
    }
    CHECK(!RecalibrationComposedOnUncheckedRow(S::checked) && !RecalibrationComposedOnUncheckedRow(S::not_calibrated));

    // The shot of the drawing refused for a stop: "leave" comes first in the way out, then the stop, then the start again from the mat.
    {
        const auto s = RecalibrationDrawingShotHeldSentence();
        CHECK(s.reason == "撮影の止めが残っているため、図面を置いて撮る（2/2）ことはできません");
        CHECK(s.remedy == "先に「やめる」を押して、校正を終えてください（前の校正のままです）。そのあと準備の画面で止めを解き、マットだけの撮影（1/2）からやり直してください");
        const auto leave = s.remedy.find("「やめる」"), release = s.remedy.find("止めを解き"), again = s.remedy.find("（1/2）からやり直");
        CHECK(leave != std::string::npos && release != std::string::npos && again != std::string::npos && leave < release && release < again);
        CHECK(!Has(s.reason, "やめる") && !Has(s.reason, "撮り直") && !Has(s.remedy, "撮り直す"));   // the choice that is named first is the one to leave
        CHECK(Has(s.remedy, "前の校正のまま") && Sendable(s.reason) && Sendable(s.remedy) && Sendable(s.reason + "。" + s.remedy));
    }

    // The level right after a calibration: said with the confirmation, and only when the calibration was written.
    CHECK(RecalibrationLevelStaleText() == "校正の直後の水準器は前の値のままです。新しくするには、図面を外してマットだけで 1 回撮ってください");
    CHECK(Sendable(RecalibrationLevelStaleText()) && Has(RecalibrationLevelStaleText(), "前の値のまま") && Has(RecalibrationLevelStaleText(), "マットだけで 1 回"));
    for (const auto kind : {RecalibrationUnverifiedKind::none, RecalibrationUnverifiedKind::unchecked, RecalibrationUnverifiedKind::line_not_met}) {
        const auto lines = RecalibrationConfirmedLines(7, kind);
        CHECK(lines.size() == 2 && lines[0] == RecalibrationConfirmedText(7, kind) && lines[1] == RecalibrationLevelStaleText());
        CHECK(!Has(lines[0], "水準器"));   // the confirmation's own sentence is unchanged
        for (const auto& l : lines) CHECK(Sendable(l));
    }
    // Nothing is said about the level when nothing was written, and not on the screen before the person decides.
    for (const char* reason : {"condition-changed", "not-usable", "not-acknowledged", "write-failed", "readback-failed", "a-reason-nobody-knows"})
        CHECK(!Has(RecalibrationNotConfirmedText(reason), "水準器"));
    for (const auto verdict : {RecalibrationVerdict::usable, RecalibrationVerdict::usable_unverified, RecalibrationVerdict::unusable}) {
        RecalibrationResultFacts facts;
        facts.display = SampleDisplay();
        facts.gate = Gate(gate::GateState::pass);
        CHECK(!HasLine(RecalibrationScreenLines(verdict, {}, facts), "水準器") && !Has(RecalibrationVerdictLine(verdict), "水準器"));
    }
}

// The words of the flow (recalibration_flow.hpp, the camera program and the development window). The sentences that the window had first are
// held here as the bytes it had (the flow test reads the window's own file to see that it no longer holds a copy, and that the words on its
// buttons are these); the sentences that are proposals in the document of the pipe are held as the document's fixtures have them (the flow
// test reads them from the fixtures).
bool Short(const std::string& text) { return !text.empty() && text.size() <= 512; }

void FlowRefusals() {
    // The eleven sentences that the flow adds, in the order of the pipe's table, as one line (reason。remedy).
    const std::vector<std::pair<std::string, std::string>> expected{
        {"calibrating", "校正の途中です。校正を終えるか、「やめる」を押してから押してください"},
        {"busy", "校正はもう始まっています"},
        {"flowChanged", "校正の画面が変わりました。画面を見直してから押してください"},
        {"shotNotOffered", "今は、その撮影はできません。画面に出ているボタンを押してください"},
        {"outcomeChanged", "校正の結果が変わりました。画面を見直してから押してください"},
        {"decisionNotOffered", "今の結果では、その選び方はできません"},
        {"notComputing", "止められる計算はありません"},
        {"noCondition", "校正の元になる条件がありません。技術担当の作業が要ります"},
        {"conditionChanged", "校正の元の条件が変わりました。マットだけの撮影からやり直してください"},
        {"registrationChanged", "カメラの登録が変わりました。マットだけの撮影からやり直してください"},
        {"lifetimeShort", "カメラ用のプログラムを動かせる時間が残り少なくなっています。撮影用のアプリを開き直してから、校正してください"},
    };
    CHECK(kRecalibrationPressRefusals.size() == expected.size());
    std::set<std::string> codes, texts;
    for (std::size_t i = 0; i < expected.size() && i < kRecalibrationPressRefusals.size(); ++i) {
        const auto& words = kRecalibrationPressRefusals[i];
        CHECK(std::string(words.code) == expected[i].first);
        const auto text = RecalibrationPressRefusalText(words.code);
        CHECK(text && *text == expected[i].second && Sendable(*text) && Short(*text));
        const auto sentence = RecalibrationPressRefusalSentence(words.code);
        CHECK(sentence && !sentence->reason.empty() && sentence->reason.find("。") == std::string::npos && RecalibrationSentenceText(*sentence) == expected[i].second);
        CHECK(sentence && sentence->remedy.find("。") == std::string::npos);
        CHECK(codes.insert(std::string(words.code)).second && texts.insert(expected[i].second).second);
    }
    // A sentence without a remedy is its reason alone; one with a remedy has the reason, "。" and the remedy.
    CHECK(RecalibrationSentenceText({"a", ""}) == "a" && RecalibrationSentenceText({"a", "b"}) == "a。b");
    // Any other code has no sentence here: the earlier fifteen are capture_stage_text.hpp's, and a made-up one is not a refusal.
    for (const char* code : {"", "captureRunning", "liveNotRunning", "cameraHold", "settingsWriteHold", "unknown", "Calibrating", "lifetimeshort"}) {
        CHECK(!RecalibrationPressRefusalSentence(code) && !RecalibrationPressRefusalText(code));
    }
    // The refusal to start with no condition is told in words that name no code and no version.
    CHECK(!Has(*RecalibrationPressRefusalText("noCondition"), "v3") && Has(*RecalibrationPressRefusalText("noCondition"), "技術担当"));
    // A refusal that sends the person away names the choice that is on the screen ("やめる" or the shots), and none names a window or a code.
    for (const auto& words : kRecalibrationPressRefusals)
        for (const char* bad : {"キー", "コード", "HWND", "ウィンドウ", "C の欄", "題"}) CHECK(!Has(std::string(words.reason) + std::string(words.remedy), bad));
}

void FlowChoices() {
    const std::vector<std::pair<std::string, std::string>> expected{
        {"open", "校正をやり直す"},
        {"shootSingle", "撮影して校正する"},
        {"shootMat", "マットで校正（1/2）"},
        {"shootDrawing", "図面を置いて撮る（2/2）"},
        {"abort", "中止"},
        {"use", "この校正を使う"},
        {"useUnchecked", "未確認のまま使う"},
        {"retake", "撮り直す"},
        {"quit", "やめる（前の校正のまま）"},
        {"leave", "やめる"},
    };
    CHECK(kRecalibrationChoiceLabels.size() == expected.size());
    std::set<std::string> labels;
    for (std::size_t i = 0; i < expected.size() && i < kRecalibrationChoiceLabels.size(); ++i) {
        const auto label = RecalibrationChoiceLabel(expected[i].first);
        CHECK(std::string(kRecalibrationChoiceLabels[i].action) == expected[i].first);
        CHECK(label && std::string(*label) == expected[i].second && Sendable(std::string(*label)) && Short(std::string(*label)));
        CHECK(labels.insert(expected[i].second).second);
    }
    for (const char* action : {"", "Open", "shootsingle", "start", "none"}) CHECK(!RecalibrationChoiceLabel(action));
    // The label of the choice that is safe to take by reflex says that the calibration stays as it was.
    CHECK(Has(std::string(*RecalibrationChoiceLabel("quit")), "前の校正のまま") && !Has(std::string(*RecalibrationChoiceLabel("leave")), "前の校正のまま"));
}

void FlowRows() {
    // The kinds of a row: nine, in the order of the pipe's list, each with a spelling of its own.
    const std::vector<std::string> kinds{"head", "text", "warning", "refusal", "number", "progress", "handReset", "notice", "mark"};
    CHECK(kRecalibrationRowKindCount == kinds.size());
    std::set<std::string> seen;
    for (std::size_t i = 0; i < kRecalibrationRowKindCount; ++i) {
        const auto code = std::string(RecalibrationRowKindCode(static_cast<RecalibrationRowKind>(i)));
        CHECK(!code.empty() && code == kinds[i] && seen.insert(code).second);
    }
    CHECK(RecalibrationRowKindCode(static_cast<RecalibrationRowKind>(kRecalibrationRowKindCount)).empty());

    // Every kind that has a fixed sentence has one. `refusal` and `number` rows are made from the findings and the numbers of a result (their sentences are tested above).
    const auto rows = RecalibrationFixedRows();
    std::set<RecalibrationRowKind> found;
    std::set<std::string> texts;
    for (const auto& row : rows) {
        found.insert(row.kind);
        CHECK(Sendable(row.text) && Short(row.text) && texts.insert(row.text).second);
        CHECK(!Has(row.text, "合格") && !Has(row.text, "保証"));
    }
    for (std::size_t i = 0; i < kRecalibrationRowKindCount; ++i) {
        const auto kind = static_cast<RecalibrationRowKind>(i);
        const bool made_from_result = kind == RecalibrationRowKind::refusal || kind == RecalibrationRowKind::number;
        CHECK((found.count(kind) == 1) == !made_from_result);
    }

    // The entrance: when, what not to touch, what the level says (the level's sentence is the one of the confirmation, with its stop).
    CHECK(RecalibrationEntryWhenText() == "校正は、カメラを設置した後、カメラを動かした後、アプリが勧めた時に行います。図面を替えるたびには要りません。");
    CHECK(RecalibrationEntryHandsOffText() == "校正の間は、カメラの高さ・ピントリング・ズームに触らないでください。");
    CHECK(RecalibrationEntryLevelText() == "校正の直後の水準器は前の値のままです。新しくするには、図面を外してマットだけで 1 回撮ってください。");
    CHECK(RecalibrationEntryLevelText() == RecalibrationLevelStaleText() + "。");
    CHECK(RecalibrationHandResetText() == "手で直した位置は、この校正を使うと消え、校正の位置からになります。");
    CHECK(RecalibrationNoConditionWarningText() == "校正の元になる条件がありません。技術担当の作業が要ります。");
    CHECK(RecalibrationNoConditionWarningText() == *RecalibrationPressRefusalText("noCondition") + "。");

    // The first two stages and the shots of the operator app.
    CHECK(RecalibrationMatShotGuideText() == "校正（1/2）図面を外して、マットだけにしてから押してください。カメラには触らないでください。");
    CHECK(RecalibrationDrawingShotGuideText() == "校正（2/2）マットだけの写真を残しました。図面を真ん中に置いてから押してください。カメラには触らないでください。");
    CHECK(RecalibrationDrawingLiveStoppedText() == "ライブが止まっています。「ライブを始める」を押してから、図面を撮ってください。");
    CHECK(RecalibrationMatShotTitle() == "校正（1/2）" && RecalibrationDrawingShotTitle() == "校正（2/2）");
    CHECK(RecalibrationCommittingText() == "校正を書き込んでいます。" && RecalibrationComposingText() == "図面の写真を合成しています。");

    // The first row of the guide and of a shot says which of the two shots it is, and the head rows of the shots are told apart.
    CHECK(Has(RecalibrationMatShotGuideText(), "（1/2）") && !Has(RecalibrationMatShotGuideText(), "（2/2）"));
    CHECK(Has(RecalibrationDrawingShotGuideText(), "（2/2）") && !Has(RecalibrationDrawingShotGuideText(), "（1/2）"));
    CHECK(RecalibrationMatShotTitle() != RecalibrationDrawingShotTitle());

    // After the flow ended. The notice of a calibration that was not made says whether the picture is still being made.
    CHECK(RecalibrationNotCalibratedText(false) == "校正はしませんでした。図面の写真は、いまの校正で合成しました。");
    CHECK(RecalibrationNotCalibratedText(true) == "校正はしませんでした。図面の写真は、いまの校正で合成しています。");
    CHECK(RecalibrationShotFailedText() == "校正用の撮影ができませんでした。前の校正のままです。");
    CHECK(RecalibrationUpdatedNotice(4) == "校正を更新しました（改訂 4）。" && Has(RecalibrationUpdatedNotice(12), "改訂 12") && !Has(RecalibrationUpdatedNotice(4), "ライブを開始し直す"));
    CHECK(RecalibrationInForceSequenceText(3) == "いま有効な校正は改訂 3 です。");
    CHECK(RecalibrationInForceUnreadableText() == "いま有効な校正を読めませんでした。技術担当へ知らせてください。");
    CHECK(RecalibrationWriteFailedText() == "校正の更新の途中で失敗しました。技術担当へ知らせてください。");
    CHECK(RecalibrationInterruptedText(5) == "前の起動で、校正を使う途中で止まりました。校正は改訂 5 として使われています。図面はもう一度撮ってください。");
    CHECK(RecalibrationAbortedText() == "校正を中止しました。何も書き換えていません。前の校正のままです。");
    CHECK(RecalibrationQuitText() == "校正をやめました。何も書き換えていません。前の校正のままです。");
    CHECK(RecalibrationLiveResumedText() == "ライブを再開しました。");
    CHECK(RecalibrationLeftText(true) == "校正をやめました。マットだけの撮影は使いません。前の校正のままです。");
    CHECK(RecalibrationLeftText(false) == "校正をやめました。前の校正のままです。");
    CHECK(RecalibrationInsideSettingsText() == "校正を計算できませんでした。前の校正のままです。");
    // Everything that was not written or not used says that the earlier calibration stays.
    for (const auto& text : {RecalibrationAbortedText(), RecalibrationQuitText(), RecalibrationLeftText(true), RecalibrationLeftText(false), RecalibrationInsideSettingsText(),
             RecalibrationShotFailedText(), RecalibrationUnusableNoteText()})
        CHECK(Has(text, "前の校正のまま"));

    // The result's notes. The unchecked warning of the operator app names no part of the window.
    CHECK(RecalibrationUnusableNoteText() == "この校正は保存できません。前の校正のままです。");
    CHECK(RecalibrationNoUndoText() == "確定すると、前の校正へは今はボタンで戻せません（もう一度校正が要ります）。");
    CHECK(RecalibrationUncheckedChoiceWarningText() == "「未確認のまま使う」を押すと、画面に「未確認の校正」と出し続けます。");
    CHECK(!Has(RecalibrationUncheckedChoiceWarningText(), "題") && !Has(RecalibrationUncheckedChoiceWarningText(), "欄") && !Has(RecalibrationUncheckedChoiceWarningText(), "C の"));
    CHECK(Has(RecalibrationUncheckedChoiceWarningText(), "「" + RecalibrationUncheckedChipText() + "」") && Has(RecalibrationUncheckedChoiceWarningText(), std::string(*RecalibrationChoiceLabel("useUnchecked"))));
    CHECK(RecalibrationNotStartedText() == "校正を始められませんでした。技術担当へ知らせてください。前の校正のままです。");
}

void FlowMarkRows() {
    using S = RecalibrationMarkState;
    const S all[] = {S::not_calibrated, S::checked, S::unchecked, S::line_not_met, S::unknown};
    // A chip and a row for the three states that are treated as unchecked, and none for the other two.
    for (const S state : all) {
        CHECK(RecalibrationMarkChip(state).has_value() == RecalibrationMarkIsUnchecked(state));
        CHECK(RecalibrationMarkRow(state).has_value() == RecalibrationMarkIsUnchecked(state));
    }
    for (const S state : {S::unchecked, S::line_not_met, S::unknown}) CHECK(RecalibrationMarkChip(state) == std::optional<std::string>("未確認の校正"));
    CHECK(RecalibrationMarkRow(S::unchecked) == std::optional<std::string>("いまの校正は、確かめられないまま使っています"));
    CHECK(RecalibrationMarkRow(S::line_not_met) == std::optional<std::string>("いまの校正は、細かいずれの線に届かないまま使っています"));
    CHECK(RecalibrationMarkRow(S::unknown) == RecalibrationRecordMissingRow(S::unknown));
    // The chip is the name that the confirmation sentences use for it.
    CHECK(Has(RecalibrationVerdictLine(RecalibrationVerdict::usable_unverified), RecalibrationUncheckedChipText()) && Has(*RecalibrationComposedOnUncheckedRow(S::unchecked), RecalibrationUncheckedChipText()));
    CHECK(Has(RecalibrationConfirmedText(4, RecalibrationUnverifiedKind::unchecked), RecalibrationUncheckedChipText()));
    for (const S state : {S::unchecked, S::line_not_met, S::unknown}) {
        CHECK(Sendable(*RecalibrationMarkChip(state)) && Sendable(*RecalibrationMarkRow(state)));
        CHECK(!Has(*RecalibrationMarkRow(state), "合格") && !Has(*RecalibrationMarkRow(state), "保証"));
    }
    // The row for the seam that does not reach the line does not say that the seam passed or that a figure is guaranteed.
    CHECK(!Has(*RecalibrationMarkRow(S::line_not_met), "基準内") && Has(*RecalibrationMarkRow(S::line_not_met), "届かない"));
}

// The words of the window that the flow carries and the operator app does not: the notes, the status lines and the first guide.
void FlowWindowWords() {
    CHECK(RecalibrationGuideTitle() == "校正をやり直す" && RecalibrationGuideTitle() == std::string(*RecalibrationChoiceLabel("open")));
    CHECK(RecalibrationMatSecondGuideTitle() == "校正をやり直す（マット 2/2）");
    const auto second = RecalibrationMatSecondGuideLines();
    CHECK(second.size() == 2);
    CHECK(second.size() == 2 && second[0] == "マットだけの撮影は保存しました。図面をマットの真ん中に置いて、「図面を置いて撮る（2/2）」を押してください。カメラには触らないでください。");
    CHECK(second.size() == 2 && second[1] == "撮影の後、計算に数分かかります。その間、ライブは止まります。やめる時は「やめる」を押してください（マットだけの撮影は使いません）。");
    CHECK(RecalibrationSingleShotGuideLine() == "撮影の後、計算に数分かかります。その間、ライブは止まります。「撮影して校正する」を押すと、両台のシャッターを 1 回ずつ切ります（「両台撮影」と同じ手順です）。");
    CHECK(RecalibrationMatFirstGuideLine() == "マットの方眼で左右 2 台を校正する時は、図面を外してマットだけにして「マットで校正（1/2）」を押してください。次に、図面を置く案内が出ます。");
    CHECK(RecalibrationCapturingTitle() == "校正用の撮影中");
    CHECK(RecalibrationCapturingText() == "両台のシャッターを 1 回ずつ切って、原画像を保存しています（最長 180 秒）。終わるまで、カメラやアプリに触らないでください。");
    CHECK(RecalibrationComputingTitle() == "校正を計算しています");
    CHECK(RecalibrationComputingLiveStoppedText() == "ライブは止めています。終わるまで数分かかります。");
    CHECK(RecalibrationAbortLineText(true) == "中止しています。今の段が終わるまで待ちます（何も書き換えません）。");
    CHECK(RecalibrationAbortLineText(false) == "途中で止める時は「中止」を押してください。何も書き換えません。");
    CHECK(RecalibrationNoConditionNote() == "校正の元になる条件（v3）がありません。");
    CHECK(RecalibrationLiveNotRunningNote() == "いまは撮影できません。両方のライブの映像が出てから、もう一度押してください。");
    CHECK(RecalibrationOtherCaptureNote() == "いまは撮影できません（ほかの撮影が終わってから、もう一度押してください）。");
    CHECK(RecalibrationGuideOpenedStatus() == "校正をやり直す: 案内を読んで、紙を置いてから「撮影して校正する」を押してください。");
    CHECK(RecalibrationCapturePreparingStatus() == "校正用の撮影の準備中：両Liveを停止しています…");
    CHECK(RecalibrationCaptureRunningStatus() == "校正用に、AとBのシャッターを続けて1回ずつ切り、原画像を保存しています…");
    CHECK(RecalibrationMatSavedStatus() == "マットだけの撮影を保存しました。図面を真ん中に置いて、「図面を置いて撮る（2/2）」を押してください。カメラには触らないでください。");
    CHECK(RecalibrationComputingStatus() == "校正を計算しています…（ライブは止めています）");
    CHECK(RecalibrationResultReadyStatus() == "校正の結果です。内容を見て、使うか、撮り直すか、やめるかを決めてください。");
    CHECK(RecalibrationRetakeStatus(true) == "校正をやり直す: 図面を外して、「マットで校正（1/2）」を押し、マットだけの撮影からやり直してください。");
    CHECK(RecalibrationRetakeStatus(false) == "校正をやり直す: もう一度「撮影して校正する」を押してください。");
    // What the window puts on its status line after a decision is a sentence of this file and the resumed Live, in that order.
    CHECK(RecalibrationAbortedText() + RecalibrationLiveResumedText() == "校正を中止しました。何も書き換えていません。前の校正のままです。ライブを再開しました。");
    CHECK(RecalibrationQuitText() + RecalibrationLiveResumedText() == "校正をやめました。何も書き換えていません。前の校正のままです。ライブを再開しました。");
}

void FlowTime() {
    CHECK(RecalibrationElapsedText(0) == "0 秒" && RecalibrationElapsedText(12) == "12 秒" && RecalibrationElapsedText(59.9) == "59 秒");
    CHECK(RecalibrationElapsedText(60) == "1 分 0 秒" && RecalibrationElapsedText(65) == "1 分 5 秒" && RecalibrationElapsedText(3725.4) == "62 分 5 秒");
    CHECK(RecalibrationElapsedText(-5) == "0 秒" && RecalibrationElapsedText(std::numeric_limits<double>::quiet_NaN()) == "0 秒");
    CHECK(Sendable(RecalibrationElapsedText(std::numeric_limits<double>::infinity())) && !Has(RecalibrationElapsedText(std::numeric_limits<double>::infinity()), "-"));
    // The capture screen says the time of the start of Live View in the same words (#453): its own function, compared here value by value.
    for (const double seconds : {-5.0, 0.0, 0.9, 7.9, 12.0, 59.0, 59.9, 60.0, 65.0, 125.0, 3725.4, 1.0e9, 2.0e9,
             std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
        CHECK(capture_stage_text::LiveElapsedText(seconds) == RecalibrationElapsedText(seconds));
    }
    CHECK(RecalibrationStageNowText(RecalibrationStageName(RecalibrationStage::mat_grid), 12) == "いま: マットの方眼を読んでいます（この段は 12 秒 目）");
    CHECK(RecalibrationStageNowText("大まかな探索", 65) == "いま: 大まかな探索（この段は 1 分 5 秒 目）");
    CHECK(RecalibrationTotalTimeText(65) == "ここまでの時間: 1 分 5 秒");
    for (const auto stage : {RecalibrationStage::read_condition, RecalibrationStage::decode, RecalibrationStage::wide_search, RecalibrationStage::fine_fit, RecalibrationStage::bake,
             RecalibrationStage::check, RecalibrationStage::verify, RecalibrationStage::sample, RecalibrationStage::crops, RecalibrationStage::mat_grid,
             RecalibrationStage::mat_stage, RecalibrationStage::paper_shift})
        CHECK(Sendable(RecalibrationStageNowText(RecalibrationStageName(stage), 61)) && Sendable(RecalibrationTotalTimeText(3600)));
}

// Every sentence of the flow passes the rule for a sentence of a display, and none says that a calibration passed or is guaranteed.
void FlowSendable() {
    std::vector<std::string> all{RecalibrationGuideTitle(), RecalibrationMatSecondGuideTitle(), RecalibrationSingleShotGuideLine(), RecalibrationMatFirstGuideLine(),
        RecalibrationCapturingTitle(), RecalibrationCapturingText(), RecalibrationComputingTitle(), RecalibrationComputingLiveStoppedText(), RecalibrationAbortLineText(true),
        RecalibrationAbortLineText(false), RecalibrationCommittingText(), RecalibrationComposingText(), RecalibrationEntryWhenText(), RecalibrationEntryHandsOffText(),
        RecalibrationEntryLevelText(), RecalibrationHandResetText(), RecalibrationNoConditionWarningText(),
        RecalibrationMatShotGuideText(), RecalibrationDrawingShotGuideText(),
        RecalibrationDrawingLiveStoppedText(), RecalibrationMatShotTitle(), RecalibrationDrawingShotTitle(), RecalibrationUnusableNoteText(), RecalibrationNoUndoText(),
        RecalibrationUncheckedChoiceWarningText(), RecalibrationNotStartedText(), RecalibrationUncheckedChipText(), RecalibrationLiveResumedText(), RecalibrationAbortedText(),
        RecalibrationQuitText(), RecalibrationLeftText(true), RecalibrationLeftText(false), RecalibrationInsideSettingsText(), RecalibrationShotFailedText(),
        RecalibrationNotCalibratedText(true), RecalibrationNotCalibratedText(false), RecalibrationUpdatedNotice(1), RecalibrationUpdatedNotice(2147483647u),
        RecalibrationInForceSequenceText(1), RecalibrationInForceSequenceText(4294967295u), RecalibrationInForceUnreadableText(), RecalibrationWriteFailedText(),
        RecalibrationInterruptedText(1), RecalibrationNoConditionNote(), RecalibrationLiveNotRunningNote(), RecalibrationOtherCaptureNote(), RecalibrationGuideOpenedStatus(),
        RecalibrationCapturePreparingStatus(), RecalibrationCaptureRunningStatus(), RecalibrationMatSavedStatus(), RecalibrationComputingStatus(), RecalibrationResultReadyStatus(),
        RecalibrationRetakeStatus(true), RecalibrationRetakeStatus(false)};
    for (const auto& line : RecalibrationMatSecondGuideLines()) all.push_back(line);
    CHECK(all.size() >= 50);
    for (const auto& text : all) CHECK(Sendable(text) && Short(text));
    // The sentences of the flow never use the words of a verdict that the screens do not make, nor the words of the code.
    for (const auto& text : all)
        for (const char* bad : {"合格", "通った", "成功", "良い", "保証", "CAM-", "HWND", "run-"}) CHECK(!Has(text, bad));
}

// #464 M-16: the notes after the word of a side (RecalibrationResultFacts::side_notes) reach the sentences of the tilt and of the grid, by side.
// Empty notes give today's lines, byte for byte; the job leaves them empty, so its lines name no camera alias.
void SideNotes() {
    RecalibrationResultFacts plain;
    plain.mat_path = true;
    plain.display = MatDisplay();
    plain.display.mat_lines.tilt_deg = {3.9, 4.2};
    plain.display.mat_lines.tilt_state = {rc::MatLineShown::exceeded, rc::MatLineShown::exceeded};
    auto swapped = plain;
    swapped.side_notes = {"（CAM-B）", "（CAM-A）"};
    const RecalibrationFinding tilt{FindingClass::rejected, "mat-refused", "mat-tilt-exceeded"};
    const auto plain_tilt = RecalibrationFindingSentence(tilt, nullptr, &plain);
    const auto named_tilt = RecalibrationFindingSentence(tilt, nullptr, &swapped);
    CHECK(Has(plain_tilt.reason, "左のカメラは 3.9°、右のカメラは 4.2°") && !Has(plain_tilt.reason, "CAM-"));
    CHECK(Has(named_tilt.reason, "左のカメラ（CAM-B）は 3.9°、右のカメラ（CAM-A）は 4.2°") && named_tilt.remedy == plain_tilt.remedy);
    // The same for the code of the stage on its own and for the boundary.
    CHECK(Has(RecalibrationFindingSentence({FindingClass::rejected, "mat-tilt-exceeded", {}}, nullptr, &swapped).reason, "左のカメラ（CAM-B）は 3.9°"));
    auto edge = swapped;
    edge.display.mat_lines.tilt_state = {rc::MatLineShown::inside, rc::MatLineShown::boundary};
    const auto boundary = RecalibrationFindingSentence({FindingClass::rejected, "mat-refused", "mat-tilt-boundary"}, nullptr, &edge);
    CHECK(Has(boundary.reason, "右のカメラ（CAM-A）は 4.2°") && !Has(boundary.reason, "左のカメラ"));
    // A note on one side only (one body moved is not a placement, but the text takes each note as it is).
    auto one = plain;
    one.side_notes = {"", "（CAM-A）"};
    CHECK(Has(RecalibrationFindingSentence(tilt, nullptr, &one).reason, "左のカメラは 3.9°、右のカメラ（CAM-A）は 4.2°"));
    // Empty notes are today's sentences, byte for byte.
    auto empty = plain;
    empty.side_notes = {"", ""};
    CHECK(RecalibrationFindingSentence(tilt, nullptr, &empty).reason == plain_tilt.reason);

    // The grid that was not read: the note of the side the finding is about.
    swapped.mat_grid_refused = {false, true};
    plain.mat_grid_refused = {false, true};
    const std::vector<RecalibrationFinding> grid{{FindingClass::rejected, "mat-grid-not-measured", "no-grid-found"}};
    const auto plain_lines = RecalibrationScreenLines(RecalibrationVerdict::unusable, grid, plain);
    const auto named_lines = RecalibrationScreenLines(RecalibrationVerdict::unusable, grid, swapped);
    CHECK(plain_lines.size() >= 2 && named_lines.size() == plain_lines.size());
    CHECK(Has(plain_lines[1], "右のカメラで撮ったマットの方眼") && !Has(plain_lines[1], "CAM-"));
    CHECK(Has(named_lines[1], "右のカメラ（CAM-A）で撮ったマットの方眼") && !Has(named_lines[1], "CAM-B"));
    // A camera that is not known takes no note.
    CHECK(!Has(RecalibrationFindingSentence(grid[0], nullptr, &swapped, -1).reason, "CAM-"));
    // Only the lines of the side words change: every other line is the same.
    auto empty_lines = plain;
    empty_lines.side_notes = {"", ""};
    CHECK(RecalibrationScreenLines(RecalibrationVerdict::unusable, grid, empty_lines) == plain_lines);
}

// #464 H-3: turns that differ in shape are no longer refused, so there is no sentence for them: neither the entrance has a row of its own nor
// does a finding say it. A finding that is still said by `no-overlap` keeps its sentence, and a reason that is not one of the known ones is not
// given the words of the removed refusal.
void TurnsThatDifferHaveNoSentence() {
    for (const auto& row : RecalibrationFixedRows()) CHECK(!Has(row.text, "向きがそろっていない"));
    for (const auto& finding : {RecalibrationFinding{FindingClass::no_candidate, "placement-unusable", "sides-differ-in-shape"},
             RecalibrationFinding{FindingClass::no_candidate, "no-overlap", "sides-differ-in-shape"}}) {
        const auto sentence = RecalibrationFindingSentence(finding);
        CHECK(!Has(sentence.reason, "向きがそろっていない") && !Has(sentence.remedy, "向きがそろっていない"));
        CHECK(!Has(sentence.reason, "2 台とも同じ向き") && !Has(sentence.remedy, "2 台とも同じ向き"));
    }
    // The reasons that `no-overlap` still has are said as before.
    const auto prior = RecalibrationFindingSentence({FindingClass::no_candidate, "no-overlap", "prior-rejected"});
    CHECK(!prior.reason.empty() && !prior.remedy.empty() && Sendable(prior.reason) && Sendable(prior.remedy));
}

void Nudge() {
    CHECK(Has(RecalibrationNudgeText(), "カメラの間隔を変えた時") && Has(RecalibrationNudgeText(), "校正をやり直す") && !Has(RecalibrationNudgeText(), "B を動かした"));
    CHECK(!RecalibrationNudgeApplies({}));
    CHECK(RecalibrationNudgeApplies({true, false, false, false}) && RecalibrationNudgeApplies({false, true, false, false}) &&
        RecalibrationNudgeApplies({false, false, true, false}) && RecalibrationNudgeApplies({false, false, false, true}));
}
}

int main() {
    try {
        Guide();
        Stages();
        Sentences();
        ResultLines();
        DrawingStartLeftTrim();
        PreviousOutsideEnvelope();
        Verdicts();
        LineNotMet();
        AfterTheDecision();
        LineUnconfirmed();
        MatPath();
        MarkWords();
        FlowRefusals();
        FlowChoices();
        FlowRows();
        FlowMarkRows();
        FlowWindowWords();
        FlowTime();
        FlowSendable();
        SideNotes();
        TurnsThatDifferHaveNoSentence();
        Nudge();
    } catch (const std::exception& e) {
        std::cerr << "FAILED: an exception: " << e.what() << '\n';
        return 1;
    }
    std::cout << "recalibration text: " << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
