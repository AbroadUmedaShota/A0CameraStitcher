// The sentences about the registration (#417: docs/design/fixed-composite-registration.md 11.6, 11.7, 11.17, 11.24 and the
// owner's requests in the issue): the examples of the design as exact text, every code of a warning, of how to put it right, of
// a level and of the gate's state and cause, the words that are never used, the direction words, and that the same physical
// movement gives the same sentence for either mount orientation. Camera, file and clock free.
#include "a0/phase0/experimental/fixed_composite_registration_text.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <vector>

using namespace a0::phase0::experimental;
namespace ex = a0::m2::experimental;
namespace cr = a0::m2::experimental::content_registration;
namespace rg = a0::m2::experimental::registration_gate;
namespace render = a0::m2::render;

namespace {
int checks = 0, failures = 0;
void Check(bool value, const std::string& what) {
    ++checks;
    if (!value) {
        ++failures;
        std::cerr << "FAILED: " << what << '\n';
    }
}
#define CHECK(expr) Check((expr), #expr)
void CheckText(const std::string& actual, const std::string& expected, const std::string& what) {
    ++checks;
    if (actual != expected) {
        ++failures;
        std::cerr << "FAILED: " << what << "\n  actual:   " << actual << "\n  expected: " << expected << '\n';
    }
}
bool Contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// Words that no sentence uses: the word for "passed", sentences that say the composite cannot be written or saved, and
// anything that tells to press or flatten the paper (decision D-d), or to use a weight, tape or a board.
const std::array<const char*, 9> kForbidden{"押さえ", "平ら", "合格", "書き出せません", "保存できません", "重し", "テープ", "透明な板", "押し付け"};
// A code name (kebab-case), a file path, or a camera identifier must not appear in a sentence.
bool LooksLikeInternalCode(const std::string& text) {
    for (std::size_t i = 1; i + 1 < text.size(); ++i)
        if (text[i] == '-' && std::islower(static_cast<unsigned char>(text[i - 1])) && std::islower(static_cast<unsigned char>(text[i + 1]))) return true;
    for (const char* part : {"\\", "/", "CAM-", ".json", ".jpg", "rotated", "_", "nan", "inf"})
        if (Contains(text, part)) return true;
    return false;
}
void CheckSentence(const std::string& text, const std::string& what) {
    Check(!text.empty(), "not empty: " + what);
    for (const char* word : kForbidden) Check(!Contains(text, word), std::string("no '") + word + "': " + what + " -> " + text);
    Check(!LooksLikeInternalCode(text), "no internal code: " + what + " -> " + text);
}

constexpr double kHalfRoot2 = 0.70710678118654752440;

ex::RegistrationWarning W(ex::WarningCode code, ex::WarningClass cls, double value, std::optional<double> limit, ex::WarningUnit unit,
    ex::Remedy remedy = ex::Remedy::none) {
    ex::RegistrationWarning w;
    w.code = code;
    w.warning_class = cls;
    w.value = value;
    w.limit = limit;
    w.unit = unit;
    w.remedy = remedy;
    return w;
}
using Code = ex::WarningCode;
using Cls = ex::WarningClass;
using Unit = ex::WarningUnit;
using Rem = ex::Remedy;

RegistrationTextContext RichContext() {
    RegistrationTextContext c;
    c.output_frame.camera_motion_mm = {0, -3};
    c.output_frame.lens_direction = {kHalfRoot2, -kHalfRoot2};
    c.output_frame.lens_tilt_deg = 1.2;
    c.output_frame.rotation_clockwise_deg = 2.5;
    c.output_frame.surface_high_side = {1, 0};
    c.output_frame.baseline_equivalent_motion_mm = {6, 0};
    c.surface.state = ex::SurfaceState::estimated;
    c.surface.plane.h0_mm = 4;
    c.surface.baseline_equivalent_mm = 6;
    c.pitch_mm = 0.5;
    cr::PoseDisplay display;
    display.height_percent = 1.5;
    display.height_mm = 15;
    c.pose_display = display;
    c.pivot_depth_mm = 1000;
    ex::parallax_correction::ParallaxSummary summary;
    summary.max_shift_mm = 0.8;
    c.parallax_summary = summary;
    return c;
}

// The pose in the drawing's frame for a camera whose own x and y axes point the way `mount` says: the raw vectors are
// those the camera sees, the display is what the estimator would give for them. A 180-degree mount turns every vector over
// (the camera's right is the drawing's left); a turn about the axis seen on the screen keeps its sense.
ex::OutputFrameDisplay DisplayFor(bool rotated_180, render::Point raw_motion, double raw_rotation_clockwise, render::Point raw_lens_direction, double tilt) {
    const double s = rotated_180 ? -1.0 : 1.0;
    ex::OutputFrameDisplay d;
    d.camera_motion_mm = {s * raw_motion.x, s * raw_motion.y};
    d.rotation_clockwise_deg = raw_rotation_clockwise;
    d.lens_direction = {s * raw_lens_direction.x, s * raw_lens_direction.y};
    d.lens_tilt_deg = tilt;
    return d;
}

// The level reason of report v10: G1 and G2 were passed over because the estimated plane could not be turned about the seam line.
void SurfaceRuleFailedText() {
    const std::string why = "推定した紙面の傾きが大きく、継ぎ目の線で水平にした紙面を作れなかったため";
    ex::GeometryLevelDecision level;
    level.level = ex::GeometryLevel::g4;
    level.reasons = {"surface-rule-failed"};
    CheckText(GeometryLevelText(level), "位置合わせを G4（固定の合成条件のまま）で行いました。理由: " + why, "surface rule failed, G4");
    level.level = ex::GeometryLevel::confirmed;
    CheckText(GeometryLevelText(level), "位置合わせを 確定した位置（ライブの位置。紙の浮きは補正しない）で行いました。理由: " + why, "surface rule failed, the position");
    level.level = ex::GeometryLevel::g4;
    level.reasons = {"surface-rule-failed", "seam-outside-overlap-at-level"};
    CheckText(GeometryLevelText(level), "位置合わせを G4（固定の合成条件のまま）で行いました。理由: " + why + "、継ぎ目が重なりの外に出るため", "surface rule failed, then the position's seam");
    CheckSentence(GeometryLevelText(level), "surface rule failed sentence");
}

// The photo correction of report v11: one sentence for every outcome that has something to say, the numbers of the record, the words of the other
// sentences (nothing that says passed, nothing about a choice or a button that the screen does not have), the sentences of the composite's last
// resorts and of the warning tolerance, and the name of the level photo-corrected.
// The placement contradiction revision of ADR-0046 (its 4), the scene where the remade composite's ruling could not confirm its placement: the first
// composite's placement was contradicted, the remade one's gate found no contradiction and could not decide (the finding placement-unverified). The
// position was corrected; the sentence says so with the contradiction of the first, never that it passed or is within the line, and the gate's
// sentence says that the placement could not be confirmed. (The record, its warning placement-unverified and its assessment are held by
// ReportV11RemadeUnverified of m2_capture_registration_contracts.)
void RemadePlacementUnverifiedTexts() {
    namespace rg = a0::m2::experimental::registration_gate;
    ex::SavedFixedCompositeRegistration record;
    record.limits.seam_limit_px = 1;
    record.limits.seam_guard_band_px = 0.25;
    ex::PhotoCorrectionRecord p;
    p.outcome = "corrected";
    p.minimum_difference_px = 2.25;
    p.seam_difference_px = 2.75;
    p.given_gate.state = rg::GateState::fail;
    p.given_gate.cause = rg::GateCause::displacement;
    p.given_gate.maximum_px = 0.5;
    p.given_gate.placement_mismatch = true;
    ex::PhotoCorrectionGate remade;
    remade.state = rg::GateState::undetermined;
    remade.cause = rg::GateCause::none;
    remade.maximum_px = 0.5;
    p.remade_gate = remade;
    record.registration.photo_correction = p;
    auto& gate = record.registration.gate;
    gate.state = rg::GateState::undetermined;
    gate.cause = rg::GateCause::none;
    gate.after.maximum_px = 0.5;
    gate.gate_findings = {{"placement-unverified", "review-visually"}};
    const auto text = PhotoCorrectionText(record);
    Check(text.rfind("写真に合わせて位置を直しました", 0) == 0 && Contains(text, "直す前の合成は、図面の配置が、周りの模様から見た位置と食い違っていました"),
        "remade placement unverified: the correction and the first composite's contradiction are said");
    for (const char* never : {"以内", "合格", "通りました", "基準内"}) Check(!Contains(text, never), std::string("remade placement unverified: never ") + never);
    Check(Contains(RegistrationGateStateText(gate), "図面の配置を確かめられませんでした"), "remade placement unverified: the gate says the placement could not be confirmed");
}

void PhotoCorrectionTexts() {
    const auto outcome = [](const std::string& code, std::optional<double> lower, std::optional<double> difference, std::optional<double> given,
                            std::optional<double> remade) {
        ex::SavedFixedCompositeRegistration record;
        record.limits.seam_limit_px = 1;
        record.limits.seam_guard_band_px = 0.25;
        ex::PhotoCorrectionRecord p;
        p.outcome = code;
        p.minimum_difference_px = lower;
        p.seam_difference_px = difference;
        p.given_gate.maximum_px = given;
        p.given_gate.state = ex::registration_gate::GateState::pass;
        if (remade) {
            ex::PhotoCorrectionGate g;
            g.maximum_px = remade;
            p.remade_gate = g;
        }
        record.registration.photo_correction = p;
        return record;
    };
    // A record that is not a report v11's has no sentence.
    CheckText(PhotoCorrectionText(ex::SavedFixedCompositeRegistration{}), "", "no photo correction in the record");
    CheckText(CompositeFallbackText(ex::SavedFixedCompositeRegistration{}), "", "no fallback in the record");
    CheckText(WarningToleranceText(ex::SavedFixedCompositeRegistration{}), "", "no tolerance in the record");
    // The twelve outcomes: one says nothing (the capture was not given a position of its own), eleven say what was done, each with its own words.
    std::vector<std::string> said;
    for (const auto each : ex::photo_correction::kAllOutcomes) {
        const auto code = ex::photo_correction::OutcomeCode(each);
        const auto text = PhotoCorrectionText(outcome(std::string(code), 2.25, 1.75, 2.5, 2.4));
        if (code == "not-given") {
            CheckText(text, "", std::string("nothing to say: ") + std::string(code));
            continue;
        }
        CheckSentence(text, std::string("photo correction: ") + std::string(code));
        Check(std::find(said.begin(), said.end(), text) == said.end(), "each outcome has its own sentence: " + std::string(code));
        said.push_back(text);
        // What the screen offers is the screen's to say: no choice, no button, no word for passed, and nothing about the live view that is not done here.
        for (const char* word : {"出力する", "撮り直", "自動に戻す", "ライブ", "通りました", "合格"}) Check(!Contains(text, word), std::string("no '") + word + "': " + text);
    }
    Check(said.size() == 11, "eleven outcomes have a sentence");
    CheckText(PhotoCorrectionText(outcome("kept-not-enabled", std::nullopt, std::nullopt, 2.5, std::nullopt)),
              "写真で位置を直す設定が条件に無いか、この画面ではまだ使えないため、写真に合わせた直しはしていません", "kept, the condition has no setting or the caller cannot take the correction yet");
    // The earlier sentence said the condition had no setting; a capture kept for the other reason (the caller does not take a corrected position)
    // had a setting, so it must not be said.
    Check(!Contains(PhotoCorrectionText(outcome("kept-not-enabled", std::nullopt, std::nullopt, 2.5, std::nullopt)), "この条件には写真で位置を直す設定が無い"),
          "kept-not-enabled does not say the condition has no setting");
    CheckText(PhotoCorrectionText(outcome("not-a-code", 2.25, 1.75, 2.5, 2.4)), "", "a code that is not known is not printed");
    // The sentences with numbers: the record's, in px with the digits the other sentences give.
    CheckText(PhotoCorrectionText(outcome("corrected", 2.25, 2.75, 2.5, 1.25)),
              "写真に合わせて位置を直しました。この JPEG は直した位置で作りました（継ぎ目のずれ 2.5 px → 1.25 px、基準 1 px）。直した後も継ぎ目のずれが基準を超えています",
              "corrected, still past the line");
    CheckText(PhotoCorrectionText(outcome("corrected", 2.25, 2.75, 2.5, 0.5)),
              "写真に合わせて位置を直しました。この JPEG は直した位置で作りました（継ぎ目のずれ 2.5 px → 0.5 px、基準 1 px）", "corrected, inside the line");
    // The guard band counts: a maximum of 0.75 plus 0.25 is the line itself (inside), a hair more is past it.
    Check(!Contains(PhotoCorrectionText(outcome("corrected", 2.25, 2.75, 2.5, 0.75)), "超えています"), "the maximum plus the guard band at the line is inside");
    Check(Contains(PhotoCorrectionText(outcome("corrected", 2.25, 2.75, 2.5, 0.76)), "超えています"), "the maximum plus the guard band past the line is past it");
    CheckText(PhotoCorrectionText(outcome("kept-gate-within-line", 2.25, 2.75, 0.5, std::nullopt)), "位置はそのままです（継ぎ目のずれ 0.5 px、基準 1 px 以内）",
              "kept, inside the line");
    {   // A gate that did not pass, with the maximum inside the line: the gate's own words for its state and cause, with the pairs the gate makes
        // (registration_gate.cpp). "Within the line" only for a pass and for places not measured without any of the three findings that turn a
        // pass into "could not decide" (and without a last resort, whose report gate is another composite's). Another cause is said to be
        // outside the criteria, with no line and no other reason. A gate that could not decide gives no line. None says passed.
        using GS = ex::registration_gate::GateState;
        using GC = ex::registration_gate::GateCause;
        const auto kept = [&](GS state, GC cause, std::vector<std::string> findings, std::optional<std::string> fallback) {
            auto record = outcome("kept-gate-within-line", 2.25, 2.75, 0.5, std::nullopt);
            record.registration.photo_correction->given_gate.state = state;
            record.registration.photo_correction->given_gate.cause = cause;
            for (const auto& reason : findings) record.registration.gate.gate_findings.push_back({reason, "review-visually"});
            record.registration.composite_fallback = fallback;
            const auto text = PhotoCorrectionText(record);
            for (const char* word : {"基準内", "通りました", "合格", "別の理由", "超えています"}) Check(!Contains(text, word), std::string("no '") + word + "': " + text);
            return text;
        };
        const auto no_line = [&](const std::string& text) {
            for (const char* word : {"以内", "基準 "}) Check(!Contains(text, word), std::string("no '") + word + "': " + text);
        };
        // Places not measured, none of the three findings: within the line (as before). A finding that is not one of the three changes nothing.
        CheckText(kept(GS::fail, GC::unmeasurable, {}, std::nullopt), "位置はそのままです（測れた所の継ぎ目のずれ 0.5 px、基準 1 px 以内）。継ぎ目のズレを測れない所があります",
                  "kept, inside the line, the gate could not measure places");
        CheckText(kept(GS::fail, GC::unmeasurable, {"unconfirmed-content"}, std::nullopt),
                  "位置はそのままです（測れた所の継ぎ目のずれ 0.5 px、基準 1 px 以内）。継ぎ目のズレを測れない所があります", "kept, places not measured, another finding");
        // Places not measured with one of the three findings: no line, and the first of them is said.
        {
            const auto unverified = kept(GS::fail, GC::unmeasurable, {"unconfirmed-content", "placement-unverified"}, std::nullopt);
            CheckText(unverified, "位置はそのままです（測れた所の継ぎ目のずれ 0.5 px）。継ぎ目のズレを測れない所があります。図面の配置を確かめられませんでした",
                      "kept, places not measured, placement unverified");
            no_line(unverified);
            const auto dx = kept(GS::fail, GC::unmeasurable, {"dx-unmeasured", "placement-unverified"}, std::nullopt);
            CheckText(dx, "位置はそのままです（測れた所の継ぎ目のずれ 0.5 px）。継ぎ目のズレを測れない所があります。左右のずれを測れた行がありません（横の線しかありません）",
                      "kept, places not measured, the baseline component not measured");
            no_line(dx);
            const auto transition = kept(GS::fail, GC::unmeasurable, {"transition-outside-band"}, std::nullopt);
            CheckText(transition, "位置はそのままです（測れた所の継ぎ目のずれ 0.5 px）。継ぎ目のズレを測れない所があります。継ぎ目の確認の設定に問題があります",
                      "kept, places not measured, mixing outside the measured band");
            no_line(transition);
        }
        // A last resort: the report's gate is another composite's, so its findings are not read and the line is not said.
        for (const std::vector<std::string> findings : {std::vector<std::string>{}, std::vector<std::string>{"placement-unverified"}}) {
            const auto text = kept(GS::fail, GC::unmeasurable, findings, std::string("redrawn"));
            CheckText(text, "位置はそのままです（測れた所の継ぎ目のずれ 0.5 px）。継ぎ目のズレを測れない所があります", "kept, places not measured, a last resort");
            no_line(text);
        }
        // Another cause: outside the criteria, with no line.
        for (const auto cause : {GC::displacement, GC::lift}) {
            const auto text = kept(GS::fail, cause, {}, std::nullopt);
            CheckText(text, "位置はそのままです（測れた所の継ぎ目のずれ 0.5 px）。継ぎ目の確かめは基準を外れています", "kept, inside the line, the gate failed for another cause");
            Check(!Contains(text, "測れない") && !Contains(text, "以内"), "no 'measure' and no 'within': " + text);
        }
        const auto undetermined = kept(GS::undetermined, GC::none, {}, std::nullopt);
        CheckText(undetermined, "位置はそのままです（測れた所の継ぎ目のずれ 0.5 px）。継ぎ目のズレを判定できませんでした", "kept, inside the line, the gate could not decide");
        for (const char* word : {"測れない", "以内", "基準"}) Check(!Contains(undetermined, word), std::string("no '") + word + "': " + undetermined);
        // A gate that could not decide because the settings of its check conflict with the composite names that reason; a last resort does not read it.
        CheckText(kept(GS::undetermined, GC::none, {"transition-outside-band"}, std::nullopt),
                  "位置はそのままです（測れた所の継ぎ目のずれ 0.5 px）。継ぎ目のズレを判定できませんでした（理由: 継ぎ目の確認の設定に問題があります）",
                  "kept, the gate could not decide, its settings conflict");
        CheckText(kept(GS::undetermined, GC::none, {"transition-outside-band"}, std::string("redrawn")),
                  "位置はそのままです（測れた所の継ぎ目のずれ 0.5 px）。継ぎ目のズレを判定できませんでした", "kept, could not decide, a last resort");
        CheckText(kept(GS::undetermined, GC::none, {"placement-unverified"}, std::nullopt),
                  "位置はそのままです（測れた所の継ぎ目のずれ 0.5 px）。継ぎ目のズレを判定できませんでした", "kept, could not decide, another finding");
    }
    {   // A composite whose placement was contradicted: its maximum is the measured places', never shown as within the line, and the same sentence
        // says that the placement is contradicted (rows 6, 8, 11 and 12).
        const auto contradicted = [&](std::string code, std::optional<double> given, std::optional<double> remade, bool first, bool second) {
            auto record = outcome(code, 2.25, code == "kept-difference-within-band" ? 1.75 : 2.75, given, remade);
            auto& p = *record.registration.photo_correction;
            if (code == "kept-gate-within-line") {
                p.given_gate.state = ex::registration_gate::GateState::fail;
                p.given_gate.cause = ex::registration_gate::GateCause::displacement;
            }
            p.given_gate.placement_mismatch = first;
            if (p.remade_gate) p.remade_gate->placement_mismatch = second;
            const auto text = PhotoCorrectionText(record);
            for (const char* word : {"以内", "基準内", "通りました", "合格", "別の理由"}) Check(!Contains(text, word), std::string("no '") + word + "': " + text);
            return text;
        };
        CheckText(contradicted("kept-difference-within-band", 0.5, std::nullopt, true, false),
                  "位置はそのままです。撮った写真から測った位置との差は、継ぎ目で最大 1.75 px で、直す下限（2.25 px）以下です（測れた所の継ぎ目のずれ 0.5 px。図面の配置が、周りの模様から見た位置と食い違っています）",
                  "row 6, the first composite contradicted");
        {   // A hand-made record whose first composite was contradicted under a pass, or under places not measured without the three findings,
            // never says "within the line" (a capture does not make these pairs).
            auto record = outcome("kept-gate-within-line", 2.25, 2.75, 0.5, std::nullopt);
            record.registration.photo_correction->given_gate.placement_mismatch = true;
            CheckText(PhotoCorrectionText(record), "位置はそのままです（測れた所の継ぎ目のずれ 0.5 px）。図面の配置が、周りの模様から見た位置と食い違っています",
                      "row 8, a pass with a contradicted placement");
            record.registration.photo_correction->given_gate.state = ex::registration_gate::GateState::fail;
            record.registration.photo_correction->given_gate.cause = ex::registration_gate::GateCause::unmeasurable;
            CheckText(PhotoCorrectionText(record),
                      "位置はそのままです（測れた所の継ぎ目のずれ 0.5 px）。継ぎ目のズレを測れない所があります。図面の配置が、周りの模様から見た位置と食い違っています",
                      "row 8, places not measured with a contradicted placement");
        }
        CheckText(contradicted("kept-gate-within-line", 0.5, std::nullopt, true, false),
                  "位置はそのままです（測れた所の継ぎ目のずれ 0.5 px）。継ぎ目の確かめは基準を外れています。図面の配置が、周りの模様から見た位置と食い違っています",
                  "row 8, the first composite contradicted");
        {
            const auto remade_only = contradicted("kept-no-improvement", 2.5, 0.5, false, true);
            CheckText(remade_only, "撮った写真から測った位置で作り直した合成も、図面の配置が、周りの模様から見た位置と食い違っていたため、位置はそのままです（直す前の継ぎ目のずれ 2.5 px、作り直した合成の測れた所の継ぎ目のずれ 0.5 px）",
                      "row 11, the remade composite contradicted");
            Check(!Contains(remade_only, "小さくならない"), "a contradicted remake is not said not to be smaller: " + remade_only);
            const auto both = contradicted("kept-no-improvement", 2.5, 0.5, true, true);
            CheckText(both, "撮った写真から測った位置で作り直した合成も、図面の配置が、周りの模様から見た位置と食い違っていたため、位置はそのままです（直す前の合成の測れた所の継ぎ目のずれ 2.5 px、作り直した合成の測れた所の継ぎ目のずれ 0.5 px）",
                      "row 11, both composites contradicted");
            Check(!Contains(both, "小さくならない"), "a contradicted remake is not said not to be smaller: " + both);
        }
        CheckText(contradicted("kept-no-improvement", 2.5, 2.4, true, false),
                  "撮った写真から測った位置で作り直しても継ぎ目のずれが小さくならないため、位置はそのままです（直す前の合成は、図面の配置が、周りの模様から見た位置と食い違っています。作り直した合成の継ぎ目のずれ 2.4 px）。小さくならない状態が続く時は、ワンボタン校正をやり直してください",
                  "row 11, the first composite contradicted");
        CheckText(contradicted("corrected", 2.5, 0.5, true, false),
                  "写真に合わせて位置を直しました。この JPEG は直した位置で作りました（直す前の合成は、図面の配置が、周りの模様から見た位置と食い違っていました。直した後の継ぎ目のずれ 0.5 px、基準 1 px）",
                  "row 12, the first composite contradicted");
        CheckText(contradicted("corrected", 2.5, 1.25, true, false),
                  "写真に合わせて位置を直しました。この JPEG は直した位置で作りました（直す前の合成は、図面の配置が、周りの模様から見た位置と食い違っていました。直した後の継ぎ目のずれ 1.25 px、基準 1 px）。直した後も継ぎ目のずれが基準を超えています",
                  "row 12, the first composite contradicted, still past the line");
        CheckText(contradicted("corrected", 2.5, 0.5, false, true),
                  "写真に合わせて位置を直しました。この JPEG は直した位置で作りました（継ぎ目のずれ 2.5 px → 0.5 px、基準 1 px）。直した後の合成も、図面の配置が、周りの模様から見た位置と食い違っています",
                  "row 12, the remade composite contradicted");
    }
    CheckText(PhotoCorrectionText(outcome("kept-difference-within-band", 2.25, 1.75, 2.5, std::nullopt)),
              "位置はそのままです。撮った写真から測った位置との差は、継ぎ目で最大 1.75 px で、直す下限（2.25 px）以下です（継ぎ目のずれ 2.5 px）", "kept, the difference within the band");
    CheckText(PhotoCorrectionText(outcome("kept-difference-within-band", 2.25, 1.75, std::nullopt, std::nullopt)),
              "位置はそのままです。撮った写真から測った位置との差は、継ぎ目で最大 1.75 px で、直す下限（2.25 px）以下です", "kept, the difference within the band, no gate");
    CheckText(PhotoCorrectionText(outcome("kept-by-hand", 2.25, 1.5, 2.5, std::nullopt)),
              "手で直した位置のままです（自動では直しません）。撮った写真から測った位置とは、継ぎ目で最大 1.5 px 違います", "kept, by hand");
    CheckText(PhotoCorrectionText(outcome("kept-by-hand", 2.25, std::nullopt, 2.5, std::nullopt)), "手で直した位置のままです（自動では直しません）", "kept, by hand, no difference");
    CheckText(PhotoCorrectionText(outcome("kept-no-improvement", 2.25, 2.75, 2.5, 2.4)),
              "撮った写真から測った位置で作り直しても継ぎ目のずれが小さくならないため、位置はそのままです（2.5 px → 2.4 px）。小さくならない状態が続く時は、ワンボタン校正をやり直してください",
              "kept, no improvement");
    CheckText(PhotoCorrectionText(outcome("kept-estimate-not-verified", 2.25, std::nullopt, 2.5, std::nullopt)),
              "撮った写真からずれを測れませんでした。位置は前のままです。続く時はワンボタン校正をやり直してください", "kept, the estimate is not verified");
    CheckText(PhotoCorrectionText(outcome("kept-beyond-range", 2.25, 2.75, 2.5, std::nullopt)),
              "撮った写真から測った位置か紙の面が、許される範囲より大きく動いています。設置が動いたかもしれません。位置は前のままです。ワンボタン校正をやり直してください",
              "kept, beyond the range");
    CheckText(PhotoCorrectionText(outcome("kept-gate-unmeasured", 2.25, 2.75, std::nullopt, std::nullopt)),
              "継ぎ目のずれを確かめられませんでした。位置は前のままです。仕上がりを見て確かめてください", "kept, the gate measured nothing");
    CheckText(PhotoCorrectionText(outcome("kept-remade-unmeasured", 2.25, 2.75, 2.5, std::nullopt)),
              "撮った写真から測った位置で作り直した合成の継ぎ目のずれを確かめられませんでした。位置は前のままです。仕上がりを見て確かめてください", "kept, the remade gate measured nothing");
    CheckText(PhotoCorrectionText(outcome("kept-time-budget", 2.25, 2.75, 2.5, std::nullopt)), "時間が足りず、写真に合わせて直す処理を省きました。位置は前のままです",
              "kept, no time");
    // A number that is missing reads "不明", never a number.
    Check(Contains(PhotoCorrectionText(outcome("corrected", 2.25, 2.75, std::nullopt, 0.5)), "不明 → 0.5 px"), "a gate without a maximum is not a number");

    // The last resorts of a composite.
    std::vector<std::string> fallbacks;
    for (const auto code : ex::kCompositeFallbackCodes) {
        const auto text = CompositeFallbackText(code);
        CheckSentence(text, std::string("composite fallback: ") + std::string(code));
        Check(std::find(fallbacks.begin(), fallbacks.end(), text) == fallbacks.end(), "each fallback has its own sentence: " + std::string(code));
        fallbacks.push_back(text);
        for (const char* word : {"通りました", "合格", "出力する", "撮り直"}) Check(!Contains(text, word), std::string("no '") + word + "': " + text);
    }
    CheckText(CompositeFallbackText("position-refused"), "渡された位置を使えなかったため、条件の位置で作りました", "fallback: the position was refused");
    CheckText(CompositeFallbackText("base-pose-beyond-range"), "条件の位置が許される範囲の外です。校正をやり直してください", "fallback: the condition's position is beyond the range");
    CheckText(CompositeFallbackText("mystery"), "", "a fallback that is not known is not printed");
    CheckText(CompositeFallbackText(""), "", "no code, no sentence");
    {
        ex::SavedFixedCompositeRegistration record;
        CheckText(CompositeFallbackText(record), "", "made the usual way");
        record.registration.composite_fallback = "redrawn";
        CheckText(CompositeFallbackText(record), CompositeFallbackText("redrawn"), "the record's own fallback");
    }
    // The tolerance and where it came from.
    {
        ex::SavedFixedCompositeRegistration record;
        record.registration.warning_tolerance = ex::WarningToleranceRecord{1.0, "seam-line"};
        CheckText(WarningToleranceText(record), "ずれの警告を出す許容: 継ぎ目の基準と同じ（1 px）", "tolerance: the seam gate's line");
        record.registration.warning_tolerance = ex::WarningToleranceRecord{2.5, "condition"};
        CheckText(WarningToleranceText(record), "ずれの警告を出す許容: 条件で選んだ値（2.5 px）", "tolerance: the condition's");
        CheckSentence(WarningToleranceText(record), "tolerance sentence");
        record.registration.warning_tolerance = ex::WarningToleranceRecord{2.5, "mystery"};
        CheckText(WarningToleranceText(record), "", "a source that is not known is not printed");
    }
    // The level photo-corrected: its name, and no reason of being below another level (it is chosen because the estimate was good).
    ex::GeometryLevelDecision level;
    level.level = ex::GeometryLevel::photo_corrected;
    CheckText(GeometryLevelText(level), "位置合わせを 写真に合わせて直した位置（紙の浮きは補正しない）で行いました", "geometry level photo-corrected");
    CheckSentence(GeometryLevelName(ex::GeometryLevel::photo_corrected), "the name of the level photo-corrected");
    level.beyond_envelope_applied = true;
    CheckText(GeometryLevelText(level), "位置合わせを 写真に合わせて直した位置（紙の浮きは補正しない）で行いました。許容の範囲を超えた量も、推定が確かなので当てています",
              "geometry level photo-corrected beyond");
}
}   // namespace

int main() {
    // ---- the direction words (11.24 item 8): eight, from the drawing as seen on the screen ----
    {
        struct Case {double x, y; const char* word;};
        const Case cases[] = {{1, 0, "右"}, {1, 1, "右下"}, {0, 1, "下"}, {-1, 1, "左下"}, {-1, 0, "左"}, {-1, -1, "左上"}, {0, -1, "上"}, {1, -1, "右上"},
            {1, 0.3, "右"}, {1, 0.5, "右下"}, {0.3, -1, "上"}, {-0.5, -1, "左上"}};
        for (const auto& c : cases) CheckText(DrawingDirectionWord({c.x, c.y}), c.word, std::string("direction ") + c.word);
        CHECK(DrawingDirectionWord({0, 0}).empty());
        CHECK(DrawingDirectionWord({std::nan(""), 1}).empty());
        // y grows downward in the drawing: a negative y is above.
        CHECK(DrawingDirectionWord({0, -3}) == "上");
        CHECK(DrawingDirectionWord({0, 3}) == "下");
    }

    // ---- the design's examples, exact (11.7, 11.24) ----
    const auto rich = RichContext();
    CheckText(RegistrationWarningText(W(Code::camera_position, Cls::exceeded, 3, 10, Unit::mm, Rem::check_camera_mount), rich),
        "B が図面の上へ約 3 mm ずれています（許容 10 mm）", "camera-position");
    CheckText(RegistrationWarningText(W(Code::camera_rotation, Cls::exceeded, 2.5, 2, Unit::deg, Rem::check_camera_mount), rich),
        "B が画面で見て時計回りに約 2.5° 回っています（許容 2°）", "camera-rotation");
    CheckText(RegistrationWarningText(W(Code::camera_tilt, Cls::exceeded, 1.2, 1, Unit::deg, Rem::check_camera_mount), rich),
        "B のレンズが図面の右上へ約 1.2° 傾いています（許容 1°）", "camera-tilt");
    CheckText(RegistrationWarningText(W(Code::camera_height, Cls::exceeded, 1.5, 1, Unit::percent, Rem::check_camera_mount_or_focus), rich),
        "B が受け入れた設置の時より約 15 mm 高い位置にあります（許容 10 mm）。ピントが合わせ直された可能性もあります", "camera-height");
    {
        auto w = W(Code::surface_height, Cls::exceeded, 4, 3, Unit::mm, Rem::place_drawing_again);
        w.interpretations = {"surface-raised", "camera-moved-along-baseline"};
        CheckText(RegistrationWarningText(w, rich),
            "紙面が台より約 4 mm 高いか、B が図面の右（A から離れる向き）へ約 6 mm ずれています（撮影 1 組からは区別できません）。冊子など厚い物なら前者です",
            "surface-height both readings");
        w.interpretations = {};
        CheckText(RegistrationWarningText(w, rich),
            "紙面が台より約 4 mm 高いか、B が図面の右（A から離れる向き）へ約 6 mm ずれています（撮影 1 組からは区別できません）。冊子など厚い物なら前者です",
            "surface-height: no reading named gives both");
        w.interpretations = {"surface-raised"};
        CheckText(RegistrationWarningText(w, rich), "紙面が台より約 4 mm 高くなっています。冊子など厚い物はこの状態になります", "surface-height raised only");
        w.interpretations = {"camera-moved-along-baseline"};
        CheckText(RegistrationWarningText(w, rich), "B が図面の右（A から離れる向き）へ約 6 mm ずれています", "surface-height moved only");
        auto left = rich;
        left.output_frame.baseline_equivalent_motion_mm = {-6, 0};
        w.interpretations = {"camera-moved-along-baseline"};
        CheckText(RegistrationWarningText(w, left), "B が図面の左（A に近づく向き）へ約 6 mm ずれています", "surface-height moved to the left");
        auto low = rich;
        low.surface.plane.h0_mm = -4;
        w.interpretations = {};
        Check(Contains(RegistrationWarningText(w, low), "紙面が台より約 4 mm 低いか"), "surface-height lower than the table");
        Check(!Contains(RegistrationWarningText(w, low), "冊子"), "no thick-book remark for a lower surface");
    }
    CheckText(RegistrationWarningText(W(Code::surface_tilt, Cls::exceeded, 6, 5, Unit::deg, Rem::place_drawing_again), rich),
        "紙面の右側が高く、約 6° 傾いています。冊子ののどの近くでは寸法も変わります", "surface-tilt");
    {
        auto c = rich;
        c.output_frame.surface_high_side = {-kHalfRoot2, -kHalfRoot2};
        CheckText(RegistrationWarningText(W(Code::surface_tilt, Cls::exceeded, 6, 5, Unit::deg), c),
            "紙面の左上側が高く、約 6° 傾いています。冊子ののどの近くでは寸法も変わります", "surface-tilt, upper left");
    }
    {
        auto w = W(Code::seam_lift, Cls::notice, 1.4, 1, Unit::px);
        w.rows_mm = ex::RowSpan{120, 180};
        w.applied = true;
        CheckText(RegistrationWarningText(w, rich), "継ぎ目の上から約 120〜180 mm の所で、紙が約 0.8 mm 浮いています。補正しました（最大 1.4 px）", "seam-lift");
        w.applied = false;
        Check(Contains(RegistrationWarningText(w, rich), "補正していません"), "seam-lift not applied says so");
    }
    {
        auto w = W(Code::seam_lift_limit, Cls::exceeded, 1.4, 1, Unit::mm, Rem::shift_drawing_horizontal);
        w.rows_mm = ex::RowSpan{200, 200};
        w.remedy_amount_mm = 50;
        CheckText(RegistrationWarningText(w, rich),
            "継ぎ目の上から約 200 mm の所の紙の浮き（約 1.4 mm）が線を超えています。補正しきれない分が残っています。図面を左右に約 5 cm ずらして置き直すと、継ぎ目から離せることがあります",
            "seam-lift-limit shift");
        w.remedy = Rem::place_drawing_again;
        w.remedy_amount_mm.reset();
        CheckText(RegistrationWarningText(w, rich),
            "継ぎ目の上から約 200 mm の所の紙の浮き（約 1.4 mm）が線を超えています。補正しきれない分が残っています。図面を置き直すと、継ぎ目から離せることがあります",
            "seam-lift-limit place again");
    }
    {
        auto w = W(Code::fold_near_seam, Cls::notice, 40, std::nullopt, Unit::mm, Rem::shift_drawing_horizontal);
        w.rows_mm = ex::RowSpan{300, 300};
        w.remedy_amount_mm = 80;
        CheckText(RegistrationWarningText(w, rich), "継ぎ目の近くに折り目があります（上から約 300 mm、継ぎ目から右へ約 40 mm）。図面を左右に約 8 cm ずらして置き直してください",
            "fold-near-seam right");
        w.value = -40;
        CheckText(RegistrationWarningText(w, rich), "継ぎ目の近くに折り目があります（上から約 300 mm、継ぎ目から左へ約 40 mm）。図面を左右に約 8 cm ずらして置き直してください",
            "fold-near-seam left");
    }
    CheckText(RegistrationWarningText(W(Code::gutter_in_band, Cls::notice, 25, std::nullopt, Unit::mm, Rem::shift_drawing_horizontal), rich),
        "綴じ目（のど）が重なりの帯にあります（継ぎ目から右へ約 25 mm）。継ぎ目から離すように置き直してください", "gutter-in-band");
    {
        auto w = W(Code::seam_displacement, Cls::exceeded, 2.5, 1, Unit::px, Rem::retake);
        w.rows_mm = ex::RowSpan{150, 150};
        CheckText(RegistrationWarningText(w, rich), "継ぎ目のずれが最大 2.5 px（上から約 150 mm の所）で、基準の 1 px を超えています", "seam-displacement");
    }
    {
        auto w = W(Code::seam_dx_unmeasured, Cls::unverified, 0.6, std::nullopt, Unit::percent, Rem::review_visually);
        w.rows_mm = ex::RowSpan{100, 140};
        CheckText(RegistrationWarningText(w, rich), "継ぎ目の上から約 100〜140 mm で、左右のずれを測れていません（横の線しかありません）", "seam-dx-unmeasured");
    }
    CheckText(RegistrationWarningText(W(Code::seam_wide_search, Cls::notice, 18, std::nullopt, Unit::px), rich),
        "継ぎ目で左右に約 18 px（約 9 mm）ずれています（広い探索による目安）", "seam-wide-search");
    {
        // #456: the rows the seam gate did not use. value: the largest displacement plus the guard band, px; limit: the line, px (0.5 mm a pixel in `rich`).
        const auto w = W(Code::seam_unused_rows_beyond, Cls::exceeded, 7, 2, Unit::px, Rem::none);
        const std::string tail = "。継ぎ目がずれているかもしれません。合成を見て、撮り直すか出力するかを選んでください";
        const std::string head = "継ぎ目の合否に使わなかった所で、ずれが基準を越えています";
        CheckText(RegistrationWarningText(w, rich), head + "（最大 約 3.5 mm、基準 1 mm）" + tail, "seam-unused-rows-beyond");
        CheckText(RegistrationWarningLine(w, rich), "【基準外】" + head + "（最大 約 3.5 mm、基準 1 mm）" + tail,
            "seam-unused-rows-beyond: the label, the sentence and no line of guidance after it");
        // Without a pixel size the sizes stay in pixels.
        CheckText(RegistrationWarningText(w, RegistrationTextContext{}), head + "（最大 約 7 px、基準 2 px）" + tail, "seam-unused-rows-beyond without a pitch");
        // Without a line only the size is said.
        CheckText(RegistrationWarningText(W(Code::seam_unused_rows_beyond, Cls::exceeded, 7, std::nullopt, Unit::px, Rem::none), RegistrationTextContext{}),
            head + "（最大 約 7 px）" + tail, "seam-unused-rows-beyond without a line");
    }
    CheckText(RegistrationWarningText(W(Code::placement_unverified, Cls::unverified, 0, std::nullopt, Unit::px, Rem::review_visually), rich),
        "図面の配置を確かめられませんでした（目印になる模様が足りません）", "placement-unverified");
    {
        ex::GeometryLevelDecision level;
        level.level = ex::GeometryLevel::g3;
        CheckText(GeometryLevelText(level), "位置合わせを G3（一様なずれだけ）で行いました。理由: 上の段に必要な推定が確かでないか、使えなかったため", "geometry level G3");
        level.reasons = {"seam-outside-overlap-at-level"};
        CheckText(GeometryLevelText(level), "位置合わせを G3（一様なずれだけ）で行いました。理由: 継ぎ目が重なりの外に出るため", "geometry level G3 with a reason");
        level.reasons = {"seam-outside-overlap-at-level", "output-uncovered-at-level", "output-uncovered-at-level", "a-code-nobody-knows"};
        CheckText(GeometryLevelText(level),
            "位置合わせを G3（一様なずれだけ）で行いました。理由: 継ぎ目が重なりの外に出るため、合成の端に、どちらのカメラにも写っていない所が出るため", "reasons joined, repeated and unknown dropped");
        level.reasons = {"a-code-nobody-knows"};
        Check(!Contains(GeometryLevelText(level), "a-code"), "an unknown reason code is not printed");
        level.level = ex::GeometryLevel::g1;
        level.reasons.clear();
        CheckText(GeometryLevelText(level), "位置合わせを G1（姿勢・紙面・紙の浮きを補正）で行いました", "geometry level G1");
        level.beyond_envelope_applied = true;
        CheckText(GeometryLevelText(level), "位置合わせを G1（姿勢・紙面・紙の浮きを補正）で行いました。許容の範囲を超えた量も、推定が確かなので当てています", "geometry level G1 beyond");
        // A capture given a position, made with the condition's own position at G4: the position is why, and the estimate is named only when it was not usable.
        {
            ex::GeometryLevelDecision g4;
            g4.level = ex::GeometryLevel::g4;
            const std::string head = "位置合わせを G4（固定の合成条件のまま）で行いました。理由: ";
            const std::string unusable = "上の段に必要な推定が確かでないか、使えなかったため";
            const std::string by_position = "ライブで見ていた位置（条件の位置）で作る決まりのため";
            CheckText(GeometryLevelText(g4, GeometryLevelSituation{true, true}), head + by_position, "G4, a given position, the estimate was usable");
            CheckText(GeometryLevelText(g4, GeometryLevelSituation{true, false}), head + unusable, "G4, a given position, the estimate was not usable");
            CheckText(GeometryLevelText(g4, GeometryLevelSituation{false, false}), head + unusable, "G4, no given position, no estimate");
            CheckText(GeometryLevelText(g4, GeometryLevelSituation{false, true}), head + unusable, "G4, no given position: the estimate flag alone changes nothing");
            CheckText(GeometryLevelText(g4), GeometryLevelText(g4, GeometryLevelSituation{}), "no situation is a capture without a given position");
            CheckText(GeometryLevelText(g4), head + unusable, "G4 without the situation, as before");
            Check(!Contains(GeometryLevelText(g4, GeometryLevelSituation{true, true}), "確かでない"), "a given position with a usable estimate never says the estimate was not trusted");
            CheckSentence(GeometryLevelText(g4, GeometryLevelSituation{true, true}), "G4, a given position");
            // The reasons of the level come first; the situation only replaces the default reason.
            g4.reasons = {"seam-outside-overlap-at-level"};
            CheckText(GeometryLevelText(g4, GeometryLevelSituation{true, true}), head + "継ぎ目が重なりの外に出るため", "G4 with a reason, a given position");
            g4.reasons.clear();
            // Only G4 takes it: the other levels say what they said.
            for (const auto l : {ex::GeometryLevel::g2, ex::GeometryLevel::g3}) {
                ex::GeometryLevelDecision other;
                other.level = l;
                CheckText(GeometryLevelText(other, GeometryLevelSituation{true, true}), GeometryLevelText(other), "a level above G4 is not changed by the situation");
            }
            // The warning: with the decision, it says the same as the level's sentence; without it, the plainer sentence says the position and not the lack of an estimate.
            auto context = rich;
            context.geometry_level = &g4;
            context.level_situation = GeometryLevelSituation{true, true};
            const auto warning = W(Code::geometry_level, Cls::notice, 3, std::nullopt, Unit::rows);
            CheckText(RegistrationWarningText(warning, context), head + by_position, "geometry-level warning, a given position, the estimate was usable");
            context.level_situation = GeometryLevelSituation{true, false};
            CheckText(RegistrationWarningText(warning, context), head + unusable, "geometry-level warning, a given position, the estimate was not usable");
            context.geometry_level = nullptr;
            CheckText(RegistrationWarningText(warning, context), "位置合わせは、推定が確かでない部分を当てない段で行いました", "geometry-level warning without the decision, the estimate was not usable");
            context.level_situation = GeometryLevelSituation{};
            CheckText(RegistrationWarningText(warning, context), "位置合わせは、推定が確かでない部分を当てない段で行いました", "geometry-level warning without the decision, no given position");
            CheckText(RegistrationWarningText(warning, rich), "位置合わせは、推定が確かでない部分を当てない段で行いました", "geometry-level warning with the default context");
            context.level_situation = GeometryLevelSituation{true, true};
            CheckText(RegistrationWarningText(warning, context), "位置合わせは、ライブで見ていた位置のまま行いました。撮った写真から測った位置は当てていません", "geometry-level warning without the decision, a given position, the estimate was usable");
            CheckSentence(RegistrationWarningText(warning, context), "geometry-level warning without the decision, a given position");
            auto threw = warning;
            threw.interpretations = {"estimate-failed"};
            CheckText(RegistrationWarningText(threw, context), "位置合わせは、ライブで見ていた位置のまま行いました。撮った写真から測った位置は当てていません（B の姿勢の推定が途中で失敗しました）", "the same, the estimate threw");
        }
        auto c = rich;
        level.beyond_envelope_applied = false;
        level.level = ex::GeometryLevel::g3;
        c.geometry_level = &level;
        CheckText(RegistrationWarningText(W(Code::geometry_level, Cls::notice, 3, std::nullopt, Unit::rows), c), GeometryLevelText(level), "geometry-level warning uses the decision");
        // A stage that threw (#417): the level's sentence says which.
        {
            auto failed = W(Code::geometry_level, Cls::notice, 0, std::nullopt, Unit::rows);
            failed.interpretations = {"estimate-failed"};
            CheckText(RegistrationWarningText(failed, c), GeometryLevelText(level) + "（B の姿勢の推定が途中で失敗しました）", "geometry level, the estimate threw");
            failed.interpretations = {"layer-two-failed"};
            CheckText(RegistrationWarningText(failed, c), GeometryLevelText(level) + "（紙の浮きの補正が途中で失敗しました）", "geometry level, layer 2 threw");
            auto gate = W(Code::gate_not_run, Cls::unverified, 0, std::nullopt, Unit::rows);
            CheckText(RegistrationWarningText(gate, c), "時間が足りず、継ぎ目のずれの測定を行っていません", "gate not run for the time");
            gate.interpretations = {"gate-failed"};
            CheckText(RegistrationWarningText(gate, c), "継ぎ目のずれの測定が途中で失敗したため、ずれを判定できませんでした", "gate not run, it threw");
        }
        for (const auto l : {ex::GeometryLevel::g1, ex::GeometryLevel::g2, ex::GeometryLevel::g3, ex::GeometryLevel::g4}) {
            level.level = l;
            for (const auto& reasons : std::vector<std::vector<std::string>>{{}, {"seam-outside-overlap-at-level"}, {"output-uncovered-at-level"}, {"x-y"}}) {
                level.reasons = reasons;
                CheckSentence(GeometryLevelText(level), "level text");
            }
            CheckSentence(GeometryLevelName(l), "level name");
        }
    }

    // ---- the pose as a line (the owner's example in the issue) ----
    {
        cr::RegistrationResult r;
        r.state = cr::RegistrationState::verified;
        r.has_estimate = true;
        r.components = {{cr::EnvelopeComponent::position, 2, 5, false}, {cr::EnvelopeComponent::rotation, 0.8, 2, false},
            {cr::EnvelopeComponent::tilt, 0.4, 1, false}, {cr::EnvelopeComponent::height, 0.3, 1, false}};
        auto c = rich;
        c.pivot_depth_mm = 1000;
        c.pose_display->height_percent = 0.3;
        CheckText(RegistrationPoseSummaryText(r, c), "B の傾き 0.4°（許容 1°）、回転 0.8°（許容 2°）、高さ +3 mm（許容 ±10 mm）、位置 2 mm（許容 5 mm）", "pose summary");
        c.pose_display->height_percent = -0.3;
        Check(Contains(RegistrationPoseSummaryText(r, c), "高さ -3 mm（許容 ±10 mm）"), "pose summary, lower");
        c.pose_display.reset();
        c.pivot_depth_mm.reset();
        CheckText(RegistrationPoseSummaryText(r, c), "B の傾き 0.4°（許容 1°）、回転 0.8°（許容 2°）、高さ 0.3 %（許容 ±1 %）、位置 2 mm（許容 5 mm）", "pose summary without the depth");
        // A value equal to its limit is within it: nothing is named as exceeded. One over is.
        r.components[0] = {cr::EnvelopeComponent::position, 5, 5, false};
        r.components[1] = {cr::EnvelopeComponent::rotation, 2, 2, false};
        Check(!Contains(RegistrationPoseSummaryText(r, c), "超えている"), "pose summary: equal to the limit is not exceeded");
        r.state = cr::RegistrationState::out_of_envelope;
        r.components[1] = {cr::EnvelopeComponent::rotation, 2.5, 2, true};
        r.components[0] = {cr::EnvelopeComponent::position, 5.5, 5, true};
        Check(Contains(RegistrationPoseSummaryText(r, c), "。許容を超えている項目: 回転、位置"), "pose summary names the exceeded");
        // Not estimated: the reason in plain words, for every reason code of the estimator and an unknown one.
        for (const char* reason : {"no-overlap", "coarse-no-unique-blocks", "coarse-inconsistent", "too-few-points", "fit-failed", "brown-lowe", "unique-blocks",
                 "prediction-uncertain", "residual-shape", "not-converged", "starts-disagree", "time-budget", "estimate-failed", "something-new"}) {
            cr::RegistrationResult u;
            u.state = cr::RegistrationState::undetermined;
            u.reasons = {reason};
            CheckSentence(RegistrationPoseSummaryText(u, c), std::string("pose summary, not estimated: ") + reason);
            u.has_estimate = true;
            CheckSentence(RegistrationPoseSummaryText(u, c), std::string("pose summary, untrusted: ") + reason);
        }
        cr::RegistrationResult none;
        CheckSentence(RegistrationPoseSummaryText(none, c), "pose summary, no reason");
        // #456 Q21: patterns that were there and disagreed are told apart from too few patterns by the code that the estimate's caller added
        // (cr::kPatternsDisagreeReason). Without the code the sentence is the one it was (an older report, a list the caller did not count).
        // Only unique-blocks takes it: a stop for want of points (too-few-points) keeps its own sentence, with or without the code (below).
        for (const char* reason : {"unique-blocks"}) {
            cr::RegistrationResult d;
            d.state = cr::RegistrationState::undetermined;
            d.reasons = {reason};
            const auto before = RegistrationPoseSummaryText(d, c);
            Check(!Contains(before, "食い違いました"), std::string("pose summary, no code, ") + reason);
            d.reasons = {reason, cr::kPatternsDisagreeReason};
            CheckText(RegistrationPoseSummaryText(d, c), "B の姿勢を推定できませんでした（理由: 位置を決める手がかりの模様どうしが食い違いました）", std::string("pose summary, patterns disagreed, ") + reason);
            d.has_estimate = true;
            CheckText(RegistrationPoseSummaryText(d, c), "B の姿勢の推定は確かではありません（理由: 位置を決める手がかりの模様どうしが食い違いました）", std::string("pose summary, untrusted, patterns disagreed, ") + reason);
            CheckSentence(RegistrationPoseSummaryText(d, c), std::string("pose summary, patterns disagreed: ") + reason);
        }
        // The code is read only beside unique-blocks; beside any other reason, too-few-points included, the sentence is the one that reason had.
        for (const char* reason : {"too-few-points", "coarse-no-unique-blocks", "repeating-only", "residual-shape", "time-budget", "something-new"}) {
            cr::RegistrationResult d;
            d.state = cr::RegistrationState::undetermined;
            d.reasons = {reason};
            const auto before = RegistrationPoseSummaryText(d, c);
            d.reasons = {reason, cr::kPatternsDisagreeReason};
            CheckText(RegistrationPoseSummaryText(d, c), before, std::string("pose summary, the code beside another reason: ") + reason);
        }
        {
            cr::RegistrationResult d;
            d.state = cr::RegistrationState::undetermined;
            d.reasons = {"coarse-no-unique-blocks"};
            CheckText(RegistrationPoseSummaryText(d, c), "B の姿勢を推定できませんでした（理由: 位置を決める手がかりになる模様が足りません）", "pose summary, coarse-no-unique-blocks stays");
            d.reasons = {"unique-blocks"};
            CheckText(RegistrationPoseSummaryText(d, c), "B の姿勢を推定できませんでした（理由: 位置を決める手がかりになる模様が足りません）", "pose summary, unique-blocks without the code stays");
            d.reasons = {"too-few-points"};
            CheckText(RegistrationPoseSummaryText(d, c), "B の姿勢を推定できませんでした（理由: 測れた点が足りません）", "pose summary, too-few-points without the code stays");
            // With the code beside it (a list written by the earlier change, or a hand-made one) the sentence is the same, trusted or not.
            d.reasons = {"too-few-points", cr::kPatternsDisagreeReason};
            CheckText(RegistrationPoseSummaryText(d, c), "B の姿勢を推定できませんでした（理由: 測れた点が足りません）", "pose summary, too-few-points with the code stays");
            d.has_estimate = true;
            CheckText(RegistrationPoseSummaryText(d, c), "B の姿勢の推定は確かではありません（理由: 測れた点が足りません）", "pose summary, untrusted, too-few-points with the code stays");
        }
    }

    // ---- the camera's direction before the shot (the owner's request) ----
    {
        const CameraOrientation b{0.8, {0, 1}, 0.4};
        CheckText(CameraOrientationShortText(OrientationSubject::camera_b_against_a, b), "B: 右回りに 0.8°、図面の下へ 0.4° 傾き", "B short");
        CheckText(CameraOrientationShortText(OrientationSubject::camera_b_against_a, CameraOrientation{-0.8, {kHalfRoot2, -kHalfRoot2}, 1.2}),
            "B: 左回りに 0.8°、図面の右上へ 1.2° 傾き", "B short, counterclockwise and upper right");
        CheckText(CameraOrientationShortText(OrientationSubject::camera_a_at_calibration, CameraOrientation{0.3, {-1, 0}, 0.2}),
            "A（校正時）: 右回りに 0.3°、図面の左へ 0.2° 傾き", "A short");
        CheckText(CameraOrientationShortText(OrientationSubject::camera_a_at_calibration, CameraOrientation{0.02, {0, 0}, 0.01}),
            "A（校正時）: 回転なし、傾きなし", "A short, nothing");
        CheckText(CameraOrientationShortText(OrientationSubject::camera_b_against_a, std::nullopt), "B: 向きを測れていません", "B short, not measured");
        CheckText(CameraOrientationShortText(OrientationSubject::camera_b_against_a, CameraOrientation{std::nan(""), {0, 1}, 0.4}), "B: 向きを測れていません", "B short, not a number");
        CheckText(CameraOrientationDetailText(OrientationSubject::camera_b_against_a, b),
            "B のカメラの向き（A に対する今の値）\n回転: 画面で見て時計回りに 0.8° 回っています。直すには、画面で見て反時計回りに 0.8° 回してください\n"
            "傾き: レンズが図面の下へ 0.4° 傾いています。直すには、レンズを図面の上へ 0.4° 向け直してください", "B detail");
        CheckText(CameraOrientationDetailText(OrientationSubject::camera_a_at_calibration, CameraOrientation{-0.3, {-1, 0}, 0.2}),
            "A のカメラの向き（校正の時の値）\n回転: 画面で見て反時計回りに 0.3° 回っています。直すには、画面で見て時計回りに 0.3° 回してください\n"
            "傾き: レンズが図面の左へ 0.2° 傾いています。直すには、レンズを図面の右へ 0.2° 向け直してください\n校正の後にカメラが動いた分は、映像からは分かりません", "A detail");
        CheckText(CameraOrientationDetailText(OrientationSubject::camera_b_against_a, CameraOrientation{}), "B のカメラの向き（A に対する今の値）\n回転: ありません\n傾き: ありません", "B detail, nothing");
        CheckSentence(CameraOrientationDetailText(OrientationSubject::camera_b_against_a, std::nullopt), "detail, not measured");
        // The report's display gives the same.
        ex::OutputFrameDisplay d;
        d.rotation_clockwise_deg = 0.8;
        d.lens_direction = {0, 1};
        d.lens_tilt_deg = 0.4;
        CheckText(CameraOrientationShortText(OrientationSubject::camera_b_against_a, CameraOrientationOf(d)), "B: 右回りに 0.8°、図面の下へ 0.4° 傾き", "from the display");
    }

    // ---- directions of the fix are the opposite of how the camera moved ----
    {
        auto c = rich;
        CheckText(RegistrationPoseFixText(W(Code::camera_position, Cls::exceeded, 3, 10, Unit::mm), c), "B のカメラを図面の下へ約 3 mm 動かしてください", "fix position");
        c.output_frame.camera_motion_mm = {0, 3};
        CheckText(RegistrationPoseFixText(W(Code::camera_position, Cls::exceeded, 3, 10, Unit::mm), c), "B のカメラを図面の上へ約 3 mm 動かしてください", "fix position, moved down");
        CheckText(RegistrationWarningText(W(Code::camera_position, Cls::exceeded, 3, 10, Unit::mm), c), "B が図面の下へ約 3 mm ずれています（許容 10 mm）", "position, moved down");
        c.output_frame.camera_motion_mm = {-3, 0};
        CheckText(RegistrationWarningText(W(Code::camera_position, Cls::exceeded, 3, 10, Unit::mm), c), "B が図面の左へ約 3 mm ずれています（許容 10 mm）", "position, moved left");
        c.output_frame.camera_motion_mm = {3, 0};
        CheckText(RegistrationWarningText(W(Code::camera_position, Cls::exceeded, 3, 10, Unit::mm), c), "B が図面の右へ約 3 mm ずれています（許容 10 mm）", "position, moved right");
        // The part along the baseline goes to surface-height: only the part across it is told.
        c.output_frame.camera_motion_mm = {5, -3};
        c.baseline = render::Point{1, 0};
        CheckText(RegistrationWarningText(W(Code::camera_position, Cls::exceeded, 3, 10, Unit::mm), c), "B が図面の上へ約 3 mm ずれています（許容 10 mm）", "position across the baseline");
        c.baseline.reset();
        CheckText(RegistrationWarningText(W(Code::camera_position, Cls::exceeded, 3, 10, Unit::mm), c), "B が図面の右上へ約 3 mm ずれています（許容 10 mm）", "position without a baseline");
        c = rich;
        c.output_frame.rotation_clockwise_deg = -2.5;
        CheckText(RegistrationWarningText(W(Code::camera_rotation, Cls::exceeded, 2.5, 2, Unit::deg), c), "B が画面で見て反時計回りに約 2.5° 回っています（許容 2°）", "rotation counterclockwise");
        CheckText(RegistrationPoseFixText(W(Code::camera_rotation, Cls::exceeded, 2.5, 2, Unit::deg), c), "B のカメラを画面で見て時計回りに約 2.5° 回してください", "fix rotation");
        c.output_frame.lens_direction = {-kHalfRoot2, kHalfRoot2};
        CheckText(RegistrationWarningText(W(Code::camera_tilt, Cls::exceeded, 1.2, 1, Unit::deg), c), "B のレンズが図面の左下へ約 1.2° 傾いています（許容 1°）", "tilt lower left");
        CheckText(RegistrationPoseFixText(W(Code::camera_tilt, Cls::exceeded, 1.2, 1, Unit::deg), c), "B のレンズを図面の右上へ約 1.2° 向け直してください", "fix tilt");
        c = rich;
        c.pose_display->height_percent = -1.5;
        c.pose_display->height_mm = -15;
        CheckText(RegistrationWarningText(W(Code::camera_height, Cls::exceeded, 1.5, 1, Unit::percent), c),
            "B が受け入れた設置の時より約 15 mm 低い位置にあります（許容 10 mm）。ピントが合わせ直された可能性もあります", "height lower");
        CheckText(RegistrationPoseFixText(W(Code::camera_height, Cls::exceeded, 1.5, 1, Unit::percent), c), "B のカメラを約 15 mm 上げてください", "fix height, lower");
        CheckText(RegistrationPoseFixText(W(Code::camera_height, Cls::exceeded, 1.5, 1, Unit::percent), rich), "B のカメラを約 15 mm 下げてください", "fix height, higher");
        // Without the extras the sentences are plainer, not missing.
        const RegistrationTextContext bare;
        CheckText(RegistrationWarningText(W(Code::camera_position, Cls::exceeded, 3, 10, Unit::mm), bare), "B の位置が約 3 mm ずれています（許容 10 mm）", "position without a direction");
        CheckText(RegistrationWarningText(W(Code::camera_height, Cls::exceeded, 1.5, 1, Unit::percent), bare),
            "B の高さが、受け入れた設置の時と約 1.5 % 違います（許容 1 %）。ピントが合わせ直された可能性もあります", "height without mm");
        CHECK(RegistrationPoseFixText(W(Code::camera_position, Cls::exceeded, 3, 10, Unit::mm), bare).empty());
        // A pixel value is turned into mm with the pitch.
        CheckText(RegistrationWarningText(W(Code::camera_position, Cls::exceeded, 6, 20, Unit::px), rich), "B が図面の上へ約 3 mm ずれています（許容 10 mm）", "position in px");
    }

    // ---- the same physical movement gives the same sentence for either mount ----
    {
        // The camera moved up in the drawing by 3 mm, turned clockwise on the screen by 2.5 degrees and tilted its lens to the upper right.
        // Seen by the camera (raw), a 180-degree mount sees every direction turned over.
        const render::Point up{0, -3};
        const render::Point toward_upper_right{kHalfRoot2, -kHalfRoot2};
        auto normal = RichContext();
        auto turned = RichContext();
        normal.output_frame = DisplayFor(false, up, 2.5, toward_upper_right, 1.2);
        turned.output_frame = DisplayFor(true, {0, 3}, 2.5, {-kHalfRoot2, kHalfRoot2}, 1.2);
        for (const auto code : {Code::camera_position, Code::camera_rotation, Code::camera_tilt}) {
            const auto w = W(code, Cls::exceeded, code == Code::camera_position ? 3 : code == Code::camera_rotation ? 2.5 : 1.2, 1, code == Code::camera_position ? Unit::mm : Unit::deg);
            CheckText(RegistrationWarningLine(w, normal), RegistrationWarningLine(w, turned), "same sentence for either mount: " + std::string(ex::WarningCodeText(code)));
            CheckText(RegistrationPoseFixText(w, normal), RegistrationPoseFixText(w, turned), "same fix for either mount: " + std::string(ex::WarningCodeText(code)));
        }
        CheckText(CameraOrientationShortText(OrientationSubject::camera_b_against_a, CameraOrientationOf(normal.output_frame)),
            CameraOrientationShortText(OrientationSubject::camera_b_against_a, CameraOrientationOf(turned.output_frame)), "same orientation line for either mount");
        // And a different movement is a different sentence (the direction is read, not ignored).
        auto other = RichContext();
        other.output_frame = DisplayFor(false, {0, 3}, -2.5, {-kHalfRoot2, kHalfRoot2}, 1.2);
        const auto position = W(Code::camera_position, Cls::exceeded, 3, 10, Unit::mm);
        Check(RegistrationWarningText(position, normal) != RegistrationWarningText(position, other), "another direction gives another sentence (position)");
        const auto tilt = W(Code::camera_tilt, Cls::exceeded, 1.2, 1, Unit::deg);
        Check(RegistrationWarningText(tilt, normal) != RegistrationWarningText(tilt, other), "another direction gives another sentence (tilt)");
        const auto rotation = W(Code::camera_rotation, Cls::exceeded, 2.5, 2, Unit::deg);
        Check(RegistrationWarningText(rotation, normal) != RegistrationWarningText(rotation, other), "another sense gives another sentence (rotation)");
    }

    // ---- a value equal to its limit is within it: no sentence says it exceeds ----
    {
        auto w = W(Code::seam_displacement, Cls::exceeded, 1, 1, Unit::px, Rem::retake);
        auto text = RegistrationWarningText(w, rich);
        CheckText(text, "継ぎ目のずれが最大 1 px で、基準の 1 px 以内です", "seam-displacement at the line");
        Check(!Contains(text, "超えています"), "seam-displacement at the line does not say it exceeds");
        w.value = 0.5;
        Check(!Contains(RegistrationWarningText(w, rich), "超えています"), "seam-displacement under the line");
        w.value = 1.004;
        CheckText(RegistrationWarningText(w, rich), "継ぎ目のずれが最大 1.004 px で、基準の 1 px を超えています", "just over the line reads differently");
        auto lift = W(Code::seam_lift_limit, Cls::exceeded, 1, 1, Unit::mm, Rem::shift_drawing_horizontal);
        lift.remedy_amount_mm = 50;
        text = RegistrationWarningText(lift, rich);
        Check(!Contains(text, "超えています"), "seam-lift-limit at the line does not say it exceeds");
        Check(Contains(text, "線の範囲内です"), "seam-lift-limit at the line says it is within");
        Check(!Contains(RegistrationWarningLine(lift, rich), "【基準外】"), "an exceeded warning at its limit is not labelled as outside the criteria");
        Check(EffectiveWarningClass(lift) == Cls::notice, "effective class at the limit");
        lift.value = 1.1;
        Check(EffectiveWarningClass(lift) == Cls::exceeded, "effective class over the limit");
        Check(Contains(RegistrationWarningLine(lift, rich), "【基準外】"), "label over the limit");
        // The pose components do not claim to exceed either; they only state the amount and the allowance.
        for (const auto code : {Code::camera_position, Code::camera_rotation, Code::camera_tilt, Code::camera_height}) {
            const auto p = W(code, Cls::exceeded, 1, 1, code == Code::camera_position ? Unit::mm : code == Code::camera_height ? Unit::percent : Unit::deg);
            Check(!Contains(RegistrationWarningText(p, rich), "超えて"), "pose component at the limit does not say it exceeds");
        }
    }

    // ---- the gate ----
    {
        rg::RegistrationGateResult g;
        g.state = rg::GateState::pass;
        g.after.maximum_px = 0.8;
        g.rows.dx_measured_share = 1.0;
        g.maxima.two_directional_px = 0.5;
        g.maxima.one_directional_px = 0.8;
        g.maxima.one_directional_normal = render::Point{0, 1};
        CheckText(RegistrationGateStateText(g), "継ぎ目のズレ: 基準内（最大 0.8 px）。二方向の点の最大 0.5 px、一方向の点の最大 0.8 px（上下の成分）", "pass with both kinds of points");
        g.maxima.one_directional_px.reset();
        g.maxima.one_directional_normal.reset();
        CheckText(RegistrationGateStateText(g), "継ぎ目のズレ: 基準内（最大 0.8 px）。二方向の点の最大 0.5 px", "pass with two-directional points only");
        g.maxima.two_directional_px.reset();
        g.maxima.one_directional_px = 0.8;
        g.maxima.one_directional_normal = render::Point{0, 1};
        CheckText(RegistrationGateStateText(g), "継ぎ目のズレ: 基準内（最大 0.8 px）。一方向の点だけ（左右のずれは測れていません）。測れたのは上下の成分です", "pass with one-directional points only");
        g.rows.dx_measured_share = 0.8;
        g.rows.unmeasured = {{100, 200}};
        Check(Contains(RegistrationGateStateText(g), "左右のずれは未測定の行があります（測れた行は 80 %）"), "unmeasured rows are said");
        g.rows.unmeasured.clear();
        g.rows.dx_measured_share = 1.0;
        g.state = rg::GateState::undetermined;
        g.cause = rg::GateCause::none;
        g.maxima = {};
        g.findings = {{"global-placement-unverified", "review-visually"}};
        CheckText(RegistrationGateStateText(g), "継ぎ目のズレを判定できませんでした。図面の配置を確かめられませんでした", "undetermined with a reason");
        g.findings = {{"something-new", "x-y"}};
        CheckText(RegistrationGateStateText(g), "継ぎ目のズレを判定できませんでした", "undetermined with an unknown reason");
        g.state = rg::GateState::not_run;
        CheckText(RegistrationGateStateText(g), "継ぎ目のズレを判定できませんでした（測定を行っていません）", "not run");
        g.state = rg::GateState::fail;
        g.cause = rg::GateCause::unmeasurable;
        CheckText(RegistrationGateStateText(g), "継ぎ目のズレを測れない所があります", "fail, unmeasurable");
        g.cause = rg::GateCause::displacement;
        g.after.maximum_px = 2.5;
        g.seam_gate = a0::m2::seam_gate::SeamGateResult{};
        g.seam_gate->limits.limit_px = 1;
        g.seam_gate->limits.guard_band_px = 0.2;
        g.rows.dx_measured_share = 1.0;
        CheckText(RegistrationGateStateText(g), "継ぎ目のズレが基準を超えています（最大 2.5 px、基準 1 px）", "fail, displacement");
        g.after.maximum_px = 0.9;
        CheckText(RegistrationGateStateText(g), "継ぎ目のズレが基準を超えています（最大 0.9 px。測定の不確かさを含めると基準 1 px を超えます）", "fail by the uncertainty");
        // The three readings of the line follow one expression: over the line itself, over it only with the guard band (the sentence about the
        // uncertainty), and inside. Over a grid of lines and maxima and at the edge of each; a guard band that is not finite is never read.
        {
            const auto saved_limits = g.seam_gate->limits;
            const auto saved_maximum = g.after.maximum_px;
            long long over_count = 0, uncertain_count = 0, inside_count = 0;
            for (const double limit : {0.5, 1.0, 3.25}) {
                for (const double guard : {0.0, 0.25, 0.5, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
                    const double edge = limit - (std::isfinite(guard) ? guard : 0.0);
                    std::vector<double> maxima{edge, std::nextafter(edge, 2.0 * limit), std::nextafter(edge, 0.0), limit, std::nextafter(limit, 2.0 * limit),
                        std::nextafter(limit, 0.0), 0.0};
                    for (int i = 1; i <= 40; ++i) maxima.push_back(0.125 * i);
                    for (const double maximum : maxima) {
                        g.seam_gate->limits.limit_px = limit;
                        g.seam_gate->limits.guard_band_px = guard;
                        g.after.maximum_px = maximum;
                        const std::string text = RegistrationGateStateText(g);
                        const bool over = maximum > limit;
                        const bool uncertain = !over && std::isfinite(guard) && maximum + guard > limit;
                        const std::string what = "line " + std::to_string(limit) + " guard " + std::to_string(guard) + " maximum " + std::to_string(maximum);
                        Check(Contains(text, "測定の不確かさを含めると") == uncertain, "uncertainty sentence: " + what);
                        Check(Contains(text, "、基準 ") == over, "over the line itself: " + what);
                        Check(Contains(text, "基準を超えています") && Contains(text, "最大 "), "a failed gate keeps its sentence: " + what);
                        (over ? over_count : uncertain ? uncertain_count : inside_count)++;
                    }
                }
            }
            Check(over_count > 0 && uncertain_count > 0 && inside_count > 0, "the grid reaches all three readings");
            g.seam_gate->limits = saved_limits;
            g.after.maximum_px = saved_maximum;
        }
        {   // Inside the line: with a contradicted placement the maximum is the measured places' and the finding is said; without it, as before.
            const auto kept_findings = g.findings;
            g.after.maximum_px = 0.5;
            g.findings.clear();
            CheckText(RegistrationGateStateText(g), "継ぎ目のズレが基準を超えています（最大 0.5 px）", "fail inside the line, no contradicted placement");
            g.findings = {{"global-placement-mismatch", "retake"}};
            CheckText(RegistrationGateStateText(g), "継ぎ目のズレが基準を超えています（測れた所の最大 0.5 px。図面の配置が、周りの模様から見た位置と食い違っています）",
                      "fail inside the line, the placement contradicted");
            Check(ex::registration_gate::PlacementContradicted(g), "the finding is read as a contradicted placement");
            g.after.maximum_px = 2.5;   // past the line: as before, whatever the findings
            CheckText(RegistrationGateStateText(g), "継ぎ目のズレが基準を超えています（最大 2.5 px、基準 1 px）", "fail past the line, the placement contradicted");
            g.findings = {{"global-placement-unverified", "review-visually"}};
            Check(!ex::registration_gate::PlacementContradicted(g), "another finding is not a contradicted placement");
            g.findings = kept_findings;
            g.after.maximum_px = 0.9;
        }

        // The guidance by the cause: a paper that stands up never sends the person to calibrate again.
        g.state = rg::GateState::fail;
        g.cause = rg::GateCause::lift;
        Check(!Contains(RegistrationGateGuidanceText(g), "校正"), "lift: no 'calibrate again'");
        Check(Contains(RegistrationGateGuidanceText(g), "置き直"), "lift: put the drawing again");
        g.cause = rg::GateCause::pose;
        Check(Contains(RegistrationGateGuidanceText(g), "校正をやり直してください"), "pose: recalibrate if it does not go");
        g.cause = rg::GateCause::displacement;
        CheckText(RegistrationGateGuidanceText(g), "撮り直してください", "displacement: retake");
        g.cause = rg::GateCause::unmeasurable;
        Check(Contains(RegistrationGateGuidanceText(g), "ずらして"), "unmeasurable: shift the drawing");

        // Every state with every cause, every kind of maxima and rows: a sentence, always, and none of the words.
        const std::array<rg::GateState, 4> states{rg::GateState::pass, rg::GateState::fail, rg::GateState::undetermined, rg::GateState::not_run};
        const std::array<rg::GateCause, 5> causes{rg::GateCause::none, rg::GateCause::lift, rg::GateCause::pose, rg::GateCause::displacement, rg::GateCause::unmeasurable};
        const std::vector<std::string> reasons{"", "seam-misalignment", "predicted-misalignment", "unmeasurable-content", "no-measurable-block", "unpredicted-empty-block",
            "global-placement-mismatch", "global-placement-unverified", "transition-outside-band", "brand-new-reason"};
        std::size_t count = 0;
        for (const auto state : states)
            for (const auto cause : causes)
                for (int kinds = 0; kinds < 4; ++kinds)
                    for (int rows = 0; rows < 3; ++rows)
                        for (int with_gate = 0; with_gate < 2; ++with_gate)
                            for (const auto& reason : reasons) {
                                rg::RegistrationGateResult x;
                                x.state = state;
                                x.cause = cause;
                                if (kinds & 1) x.maxima.two_directional_px = 0.4;
                                if (kinds & 2) {
                                    x.maxima.one_directional_px = 1.6;
                                    x.maxima.one_directional_normal = render::Point{kHalfRoot2, kHalfRoot2};
                                }
                                if (with_gate) {
                                    x.seam_gate = a0::m2::seam_gate::SeamGateResult{};
                                    x.seam_gate->limits.limit_px = 1;
                                    x.seam_gate->limits.guard_band_px = 0.2;
                                    x.seam_gate->maximum_px = 1.6;
                                }
                                x.rows.dx_measured_share = rows == 0 ? 1.0 : rows == 1 ? 0.5 : std::nan("");
                                if (rows == 1) x.rows.unmeasured = {{10, 20}};
                                if (!reason.empty()) x.findings = {{reason, "x-y"}};
                                const auto label = "gate " + std::string(rg::GateStateCode(state)) + "/" + std::string(rg::GateCauseCode(cause)) + "/" + reason;
                                CheckSentence(RegistrationGateStateText(x), label);
                                CheckSentence(RegistrationGateGuidanceText(x), label + " guidance");
                                ++count;
                            }
        Check(count == 4 * 5 * 4 * 3 * 2 * reasons.size(), "the gate sweep ran every combination");
        // "passed" is never the word, on any state.
        for (const auto state : states) {
            rg::RegistrationGateResult x;
            x.state = state;
            Check(!Contains(RegistrationGateStateText(x), "合格"), "no word for passed");
        }
    }

    // ---- the assessment, the stages of the time budget, the nine remedies ----
    {
        CheckText(RegistrationAssessmentText(ex::AssessmentState::within_criteria), "位置合わせの確認: 基準内", "assessment within");
        CheckText(RegistrationAssessmentText(ex::AssessmentState::outside_criteria), "位置合わせの確認: 基準外の項目があります", "assessment outside");
        CheckText(RegistrationAssessmentText(ex::AssessmentState::not_judged), "位置合わせの確認: 判定できなかった項目があります", "assessment not judged");
        for (const auto s : {ex::AssessmentState::within_criteria, ex::AssessmentState::outside_criteria, ex::AssessmentState::not_judged})
            CheckSentence(RegistrationAssessmentText(s), "assessment");
        for (const auto& e : ex::kReviewStageTexts) CheckSentence(ReviewStageName(e.first), std::string("stage ") + std::string(e.second));
        ex::TimeBudgetRecord record;
        CheckText(TimeBudgetText(record), "時間の都合で省いた処理はありません", "time budget, nothing skipped");
        record.skipped = {{ex::ReviewStage::parallax, "time-budget"}, {ex::ReviewStage::gate, "time-budget"}};
        CheckText(TimeBudgetText(record), "時間が足りなかったため、次の処理を省きました: 紙の浮きの補正、継ぎ目のズレの測定", "time budget, skipped");
        // A stage that threw is not a stage dropped for the time (#417).
        record.skipped = {{ex::ReviewStage::parallax, "stage-failed"}, {ex::ReviewStage::gate, "time-budget"}};
        CheckText(TimeBudgetText(record), "時間が足りなかったため、次の処理を省きました: 継ぎ目のズレの測定", "time budget, one stage threw");
        record.skipped = {{ex::ReviewStage::gate, "stage-failed"}};
        CheckText(TimeBudgetText(record), "時間の都合で省いた処理はありません", "time budget, only a stage that threw");
        for (const auto& e : ex::kRemedyTexts) {
            for (const auto amount : {std::optional<double>{}, std::optional<double>{50}, std::optional<double>{0}, std::optional<double>{std::nan("")}}) {
                const auto text = RemedyGuidanceText(e.first, amount);
                CheckSentence(text, std::string("remedy ") + std::string(e.second));
            }
        }
        CheckText(RemedyGuidanceText(Rem::shift_drawing_horizontal, 50), "図面を左右に約 5 cm ずらして置き直してください", "shift with the amount");
        CheckText(RemedyGuidanceText(Rem::shift_drawing_horizontal), "図面を左右にずらして置き直してください", "shift without the amount");
        CheckText(RemedyGuidanceText(Rem::none), "特に対応は要りません", "none");
        // Nothing about pressing, flattening, weights or boards in any of them.
        for (const auto& e : ex::kRemedyTexts) CheckSentence(RemedyGuidanceText(e.first, 80), "remedy words");
    }

    // ---- every code of a warning, every class, every unit, with and without the details ----
    {
        std::vector<RegistrationTextContext> contexts{RegistrationTextContext{}, rich};
        auto level = ex::GeometryLevelDecision{};
        level.level = ex::GeometryLevel::g2;
        contexts.push_back(rich);
        contexts.back().geometry_level = &level;
        std::size_t texts = 0;
        for (const auto& e : ex::kWarningCodeTexts) {
            for (const auto cls : {Cls::exceeded, Cls::unverified, Cls::notice})
                for (const auto& unit_entry : ex::kWarningUnitTexts)
                    for (const auto limit : {std::optional<double>{}, std::optional<double>{1.0}})
                        for (const double value : {0.0, 2.5, std::nan("")})
                            for (const auto& remedy_entry : ex::kRemedyTexts)
                                for (int detail = 0; detail < 3; ++detail) {
                                    auto w = W(e.first, cls, value, limit, unit_entry.first, remedy_entry.first);
                                    if (detail >= 1) {
                                        w.rows_mm = ex::RowSpan{120, 180};
                                        w.rows_px = ex::RowSpan{1000, 1500};
                                        w.applied = true;
                                        w.interpretations = {"surface-raised", "unknown-reading"};
                                    }
                                    if (detail == 2) {
                                        w.remedy_amount_mm = 80;
                                        w.interpretations = {"camera-moved-along-baseline"};
                                        w.rows_mm = ex::RowSpan{180, 120};
                                    }
                                    for (const auto& context : contexts) {
                                        const auto name = std::string(e.second);
                                        const auto line = RegistrationWarningLine(w, context);
                                        ++texts;
                                        if (line.empty()) CheckSentence(line, "warning " + name);
                                        for (const char* word : kForbidden)
                                            if (Contains(line, word)) Check(false, "forbidden word '" + std::string(word) + "' in " + name + ": " + line);
                                        if (LooksLikeInternalCode(line)) Check(false, "internal code in " + name + ": " + line);
                                    }
                                }
        }
        Check(texts > 0, "swept the warnings");
        std::cerr << "warning sentences swept: " << texts << '\n';
        ++checks;
        // Each of the 21 codes has a sentence of its own that is not the generic one.
        std::vector<std::string> seen;
        for (const auto& e : ex::kWarningCodeTexts) {
            const auto text = RegistrationWarningText(W(e.first, Cls::notice, 1.5, std::nullopt, Unit::mm), rich);
            CheckSentence(text, "code " + std::string(e.second));
            Check(text != "確認が必要な項目があります", "a sentence of its own: " + std::string(e.second));
            Check(std::find(seen.begin(), seen.end(), text) == seen.end(), "distinct sentences: " + std::string(e.second));
            seen.push_back(text);
        }
        Check(ex::kWarningCodeTexts.size() == 21, "21 codes");
        // The label by class: exceeded / unverified / notice.
        CheckText(WarningClassLabel(Cls::exceeded), "基準外", "label exceeded");
        CheckText(WarningClassLabel(Cls::unverified), "確かめられていません", "label unverified");
        CheckText(WarningClassLabel(Cls::notice), "お知らせ", "label notice");
        CheckText(RegistrationWarningLine(W(Code::placement_unverified, Cls::unverified, 0, std::nullopt, Unit::px, Rem::review_visually), rich),
            "【確かめられていません】図面の配置を確かめられませんでした（目印になる模様が足りません）。合成画像を目で見て確かめてください", "line, unverified");
        CheckText(RegistrationWarningLine(W(Code::camera_position, Cls::exceeded, 12, 10, Unit::mm, Rem::check_camera_mount), rich),
            "【基準外】B が図面の上へ約 12 mm ずれています（許容 10 mm）。B のカメラを図面の下へ約 12 mm 動かしてください", "line, camera position");
        CheckText(RegistrationWarningLine(W(Code::geometry_level, Cls::notice, 3, std::nullopt, Unit::rows), RegistrationTextContext{}),
            "【お知らせ】位置合わせは、推定が確かでない部分を当てない段で行いました", "line, notice with nothing to do");
        {
            auto fold = W(Code::fold_near_seam, Cls::notice, 40, std::nullopt, Unit::mm, Rem::shift_drawing_horizontal);
            fold.rows_mm = ex::RowSpan{300, 300};
            fold.remedy_amount_mm = 80;
            // The sentence already says how to put it right: it is not said twice.
            CheckText(RegistrationWarningLine(fold, rich), "【お知らせ】" + RegistrationWarningText(fold, rich), "line, fold: the remedy is inside the sentence");
        }
    }

    // ---- the layer-1 notice (a pixel value) and the unmeasured rows ----
    {
        auto w = W(Code::surface_height, Cls::notice, 2.2, 1, Unit::px);
        w.applied = true;
        CheckText(RegistrationWarningText(w, rich), "紙面が台より約 4 mm 高いため、補正しなければ継ぎ目で約 2.2 px ずれていました（基準 1 px）。位置合わせで補正しました", "surface-height notice");
        CheckText(RegistrationWarningText(w, RegistrationTextContext{}), "紙面の高さのため、補正しなければ継ぎ目で約 2.2 px ずれていました（基準 1 px）。位置合わせで補正しました", "surface-height notice without the surface");
    }

    // ---- not a number or infinite: a sentence, never "nan" ----
    {
        const double bad[] = {std::nan(""), std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
        for (const double v : bad)
            for (const auto& e : ex::kWarningCodeTexts) {
                const auto text = RegistrationWarningLine(W(e.first, Cls::exceeded, v, v, Unit::mm), rich);
                CheckSentence(text, "not a number: " + std::string(e.second));
            }
    }

    // ---- the confirmed position (#437, report v9): the sentences of the level confirmed, of its three warnings, and of the record ----
    {
        const RegistrationTextContext none{};
        // The level confirmed is a level of its own; nothing in its sentence is the generic "the estimate was not trusted".
        auto level = ex::GeometryLevelDecision{};
        level.level = ex::GeometryLevel::confirmed;
        CheckText(GeometryLevelText(level), "位置合わせを 確定した位置（ライブの位置。紙の浮きは補正しない）で行いました", "geometry level confirmed");
        level.reasons = {"seam-outside-overlap-at-level", "seam-outside-overlap-at-level"};
        CheckText(GeometryLevelText(level), "位置合わせを 確定した位置（ライブの位置。紙の浮きは補正しない）で行いました。理由: 継ぎ目が重なりの外に出るため", "geometry level confirmed, the upper levels refused");
        level.beyond_envelope_applied = true;
        Check(Contains(GeometryLevelText(level), "許容の範囲を超えた量も"), "geometry level confirmed beyond");
        CheckSentence(GeometryLevelName(ex::GeometryLevel::confirmed), "the name of the level confirmed");
        // The three warnings of v9: a sentence of their own, plain words, no value needed.
        const auto by_hand = RegistrationWarningText(W(Code::position_by_hand, Cls::notice, 0, std::nullopt, Unit::rows), none);
        const auto from_live = RegistrationWarningText(W(Code::position_from_live, Cls::notice, 0, std::nullopt, Unit::rows), none);
        auto beyond_warning = W(Code::estimate_beyond_envelope, Cls::notice, 0, std::nullopt, Unit::rows, Rem::check_camera_mount);
        beyond_warning.interpretations = {"camera-position", "camera-rotation"};
        const auto beyond = RegistrationWarningText(beyond_warning, none);
        CheckText(by_hand, "手で直した位置で作りました", "position-by-hand");
        CheckText(from_live, "ライブで決めた位置で作りました", "position-from-live");
        CheckText(beyond, "撮影した画像から測った B の位置か紙の面が、許される範囲より大きく動いています（位置、回り）。設置が動いたかもしれません。この JPEG はライブの画面で決めていた位置で作り、測った位置は当てていません。校正の取り直しが要るかもしれません", "estimate-beyond-envelope");
        beyond_warning.interpretations = {"camera-height", "surface-height", "surface-tilt"};
        CheckText(RegistrationWarningText(beyond_warning, none), "撮影した画像から測った B の位置か紙の面が、許される範囲より大きく動いています（高さ、紙の高さ、紙の傾き）。設置が動いたかもしれません。この JPEG はライブの画面で決めていた位置で作り、測った位置は当てていません。校正の取り直しが要るかもしれません", "estimate-beyond-envelope with the paper");
        beyond_warning.interpretations = {"camera-position", "camera-rotation"};
        for (const auto& text : {by_hand, from_live, beyond}) CheckSentence(text, "a sentence of v9");
        Check(by_hand != from_live && from_live != beyond && by_hand != beyond, "distinct sentences of v9");
        beyond_warning.interpretations.clear();
        CheckSentence(RegistrationWarningText(beyond_warning, none), "estimate-beyond-envelope without the components");
        Check(!Contains(RegistrationWarningText(beyond_warning, none), "（）"), "no empty brackets");
        CheckText(RegistrationWarningLine(W(Code::position_by_hand, Cls::notice, 0, std::nullopt, Unit::rows), none), "【お知らせ】手で直した位置で作りました", "line of position-by-hand");
        CheckText(RegistrationWarningLine(beyond_warning, none), "【お知らせ】" + RegistrationWarningText(beyond_warning, none) + "。カメラの取り付けを確かめてください", "line of estimate-beyond-envelope");
        {
            auto unverified = beyond_warning;
            unverified.warning_class = Cls::unverified;
            CheckText(RegistrationWarningLine(unverified, none), "【確かめられていません】" + RegistrationWarningText(unverified, none) + "。カメラの取り付けを確かめてください", "line of estimate-beyond-envelope, as the report derives it");
        }
        for (const auto code : {Code::position_by_hand, Code::position_from_live, Code::estimate_beyond_envelope})
            for (const auto cls : {Cls::exceeded, Cls::unverified, Cls::notice})
                for (const double value : {0.0, 2.5, std::nan("")})
                    CheckSentence(RegistrationWarningLine(W(code, cls, value, std::optional<double>(1.0), Unit::mm, Rem::review_visually), RichContext()), "sweep of v9");

        // What the record says about its position.
        const auto sha = std::string(64, '7');
        ex::SavedFixedCompositeRegistration record;
        record.condition_sha256 = sha;
        record.base_pose = {0.05, 0, 0, 0.5, 0, 0};
        const auto set = [&](ex::ConfirmedPositionSource source, ex::GeometryLevel level_code, bool used, std::optional<double> difference, const std::string& position_sha,
                             const std::vector<std::string>& reasons) {
            ex::ConfirmedPosition p;
            p.mapping = ex::RegisteredMapping{{0.25, 0, 0, 1.5, 0, 0}, {}, std::nullopt};
            p.source = source;
            p.condition_sha256 = position_sha;
            if (source == ex::ConfirmedPositionSource::manual) {
                p.base_source = ex::ConfirmedPositionSource::auto_start;
                p.manual_entered = ex::HandCounts{12, 0, 0};
            }
            record.registration.confirmed_position = p;
            record.registration.confirmed_check = ex::ConfirmedPositionCheck{used, difference};
            record.registration.level.level = level_code;
            record.registration.level.reasons = reasons;
        };
        using S = ex::ConfirmedPositionSource;
        using L = ex::GeometryLevel;
        CheckText(ConfirmedPositionText(ex::SavedFixedCompositeRegistration{}), "", "no position, nothing to say");
        set(S::auto_button, L::g1, false, 1.5, sha, {});
        CheckText(ConfirmedPositionText(record), "", "a report made before the capture kept the position: the estimate on the originals was used, nothing to say");
        set(S::auto_button, L::confirmed, true, std::nullopt, sha, {});
        CheckText(ConfirmedPositionText(record), "ライブで決めた位置で作りました（自動では測れませんでした）", "the live position was used, no estimate");
        set(S::auto_start, L::confirmed, true, 1.5, sha, {});
        CheckText(ConfirmedPositionText(record), "ライブで決めた位置で作りました（撮った写真から測った位置とは、継ぎ目で最大 1.5 px 違います）", "the live position was used, the estimate hit");
        Check(!Contains(ConfirmedPositionText(record), "撮影の後の自動調整"), "no adjustment after the shot is named");
        set(S::manual, L::confirmed, true, 2.5, sha, {});
        CheckText(ConfirmedPositionText(record), "手で直した位置で JPEG を作りました（撮った写真から測った位置とは、継ぎ目で最大 2.5 px 違います）", "the hand position was used, the estimate hit");
        set(S::manual, L::confirmed, true, 0.0, sha, {});
        CheckText(ConfirmedPositionText(record), "手で直した位置で JPEG を作りました（撮った写真から測った位置との差は、継ぎ目で 0 px でした）", "the hand position was used, the same as the estimate");
        set(S::manual, L::confirmed, true, std::nullopt, sha, {});
        CheckText(ConfirmedPositionText(record), "手で直した位置で JPEG を作りました（自動では測れませんでした）", "the hand position was used, no estimate");
        // The number says what it is a difference of, and gives mm when the raster's pitch is known (254 dpi: 0.1 mm for a pixel).
        record.raster = render::OutputRaster{render::DocumentRegionUm{0, 0, 0, 0}, 254, 0, 0};
        set(S::auto_button, L::confirmed, true, 2.4567, sha, {});
        CheckText(ConfirmedPositionText(record), "ライブで決めた位置で作りました（撮った写真から測った位置とは、継ぎ目で最大 2.46 px、約 0.25 mm 違います）", "the difference in px and in mm");
        set(S::manual, L::confirmed, true, 3.5, sha, {});
        CheckText(ConfirmedPositionText(record), "手で直した位置で JPEG を作りました（撮った写真から測った位置とは、継ぎ目で最大 3.5 px、約 0.35 mm 違います）", "the hand position, in px and in mm");
        set(S::auto_button, L::confirmed, true, 0.0, sha, {});
        CheckText(ConfirmedPositionText(record), "ライブで決めた位置で作りました（撮った写真から測った位置との差は、継ぎ目で 0 px でした）", "no difference is said as a number of zero, without mm");
        // A difference that reads as zero in px (two digits) is said as zero, not as "最大 0 px" and not with mm; 0.005 px is the first one that reads 0.01.
        for (const double small : {1e-9, 0.004, 0.0049}) {
            set(S::auto_button, L::confirmed, true, small, sha, {});
            CheckText(ConfirmedPositionText(record), "ライブで決めた位置で作りました（撮った写真から測った位置との差は、継ぎ目で 0 px でした）", "a difference that reads as zero in px is said as zero");
        }
        set(S::auto_button, L::confirmed, true, 0.006, sha, {});
        CheckText(ConfirmedPositionText(record), "ライブで決めた位置で作りました（撮った写真から測った位置とは、継ぎ目で最大 0.01 px 違います）", "the first difference that reads above zero in px, with no mm that reads as zero");
        // mm that reads as zero is not given (not "約 0 mm"); the first mm that reads above zero is.
        set(S::auto_button, L::confirmed, true, 0.04, sha, {});
        CheckText(ConfirmedPositionText(record), "ライブで決めた位置で作りました（撮った写真から測った位置とは、継ぎ目で最大 0.04 px 違います）", "mm that reads as zero is left out");
        set(S::auto_button, L::confirmed, true, 0.06, sha, {});
        CheckText(ConfirmedPositionText(record), "ライブで決めた位置で作りました（撮った写真から測った位置とは、継ぎ目で最大 0.06 px、約 0.01 mm 違います）", "mm that reads above zero is given");
        set(S::auto_button, L::confirmed, true, 0.0, sha, {});
        set(S::auto_button, L::confirmed, true, std::nullopt, sha, {});
        CheckText(ConfirmedPositionText(record), "ライブで決めた位置で作りました（自動では測れませんでした）", "no estimate: not measured");
        // An estimate that was measured but is beyond the condition's ranges is not "not measured".
        record.registration.registration.has_estimate = true;
        record.registration.registration.state = cr::RegistrationState::out_of_envelope;
        record.registration.registration.exceeded = {cr::EnvelopeComponent::position};
        CheckText(ConfirmedPositionText(record), "ライブで決めた位置で作りました（撮った写真から測った位置は条件の範囲の外で、継ぎ目の差は出していません）。合わせ直してください（［自動調整］を押す）", "the estimate is beyond the ranges and no difference is given");
        {
            // What the window hands to the live view is made from the record by the same function: no difference, the pitch of 254 dpi, beyond the ranges.
            const auto seam = ConfirmedSeamDifferenceOf(record);
            Check(!seam.px && seam.pitch_mm == 25.4 / 254 && seam.beyond_range, "the record's difference, pitch and range flag for the live view");
            record.registration.confirmed_check->seam_difference_px = 1.5;
            const auto with_number = ConfirmedSeamDifferenceOf(record);
            Check(with_number.px == 1.5 && with_number.pitch_mm == 25.4 / 254 && with_number.beyond_range, "the record's number is the one given");
            record.registration.confirmed_check->seam_difference_px = std::nullopt;
        }
        record.registration = ex::CaptureRegistration{};
        record.raster = render::OutputRaster{render::DocumentRegionUm{0, 0, 0, 0}, 0, 0, 0};
        set(S::manual, L::g4, false, 1.0, sha, {"seam-outside-overlap-at-level"});
        CheckText(ConfirmedPositionText(record), "手で直した位置では継ぎ目が重なりの外に出るため、JPEG は条件の位置で作りました。ライブは手で直した位置のままです。ライブの位置は、撮った写真から測った位置と継ぎ目で最大 1 px 違います",
                  "the hand position was refused, the seam");
        set(S::manual, L::g4, false, std::nullopt, sha, {"output-uncovered-at-level"});
        CheckText(ConfirmedPositionText(record), "手で直した位置では合成の端に、どちらのカメラにも写っていない所が出るため、JPEG は条件の位置で作りました。ライブは手で直した位置のままです", "the hand position was refused, the output edge");
        // The cheap check refused an automatic position: the same sentence as for a hand position, and the live view keeps it too.
        set(S::auto_start, L::g4, false, std::nullopt, sha, {"output-uncovered-at-level"});
        CheckText(ConfirmedPositionText(record), "ライブで決めた位置では合成の端に、どちらのカメラにも写っていない所が出るため、JPEG は条件の位置で作りました。ライブは決めた位置のままです", "the live position was refused");
        set(S::auto_button, L::g4, false, 0.5, sha, {"seam-outside-overlap-at-level"});
        CheckText(ConfirmedPositionText(record), "ライブで決めた位置では継ぎ目が重なりの外に出るため、JPEG は条件の位置で作りました。ライブは決めた位置のままです。ライブの位置は、撮った写真から測った位置と継ぎ目で最大 0.5 px 違います",
                  "the live position was refused, the estimate hit");
        // The JPEG has the condition's position here, so the difference is said to be the live position's and not the JPEG's; mm and zero follow the same rules.
        record.raster = render::OutputRaster{render::DocumentRegionUm{0, 0, 0, 0}, 254, 0, 0};
        set(S::auto_button, L::g4, false, 2.4567, sha, {"seam-outside-overlap-at-level"});
        CheckText(ConfirmedPositionText(record), "ライブで決めた位置では継ぎ目が重なりの外に出るため、JPEG は条件の位置で作りました。ライブは決めた位置のままです。ライブの位置は、撮った写真から測った位置と継ぎ目で最大 2.46 px、約 0.25 mm 違います",
                  "the live position was refused, in px and in mm");
        set(S::manual, L::g4, false, 0.0, sha, {"seam-outside-overlap-at-level"});
        CheckText(ConfirmedPositionText(record), "手で直した位置では継ぎ目が重なりの外に出るため、JPEG は条件の位置で作りました。ライブは手で直した位置のままです。ライブの位置と、撮った写真から測った位置との差は、継ぎ目で 0 px でした",
                  "the hand position was refused, no difference");
        set(S::manual, L::g4, false, 0.004, sha, {"seam-outside-overlap-at-level"});
        CheckText(ConfirmedPositionText(record), "手で直した位置では継ぎ目が重なりの外に出るため、JPEG は条件の位置で作りました。ライブは手で直した位置のままです。ライブの位置と、撮った写真から測った位置との差は、継ぎ目で 0 px でした",
                  "the hand position was refused, a difference that reads as zero");
        record.raster = render::OutputRaster{render::DocumentRegionUm{0, 0, 0, 0}, 0, 0, 0};
        set(S::auto_start, L::g4, false, std::nullopt, sha, {});
        CheckText(ConfirmedPositionText(record), "ライブで決めた位置では安い検査に通らないため、JPEG は条件の位置で作りました。ライブは決めた位置のままです", "refused, no reason recorded");
        set(S::auto_button, L::g3, false, std::nullopt, std::string(64, '8'), {});
        CheckText(ConfirmedPositionText(record), "撮影の前に固定の合成条件が変わったので、ライブの位置を使わずに、新しい条件で JPEG を作りました。ライブは新しい条件の位置に戻し、自動調整を 1 回行います", "another condition");
        set(S::manual, L::g4, false, std::nullopt, std::string(64, '8'), {});
        CheckText(ConfirmedPositionText(record), "撮影の前に固定の合成条件が変わったので、ライブの位置を使わずに、新しい条件で JPEG を作りました。手で直した位置を捨て、ライブは新しい条件の位置に戻し、自動調整を 1 回行います",
                  "another condition, a hand position");
        // The condition's own position (the live view had nothing decided): the JPEG is made with it, at G4, and the sentence says so with the difference.
        for (const auto code : {S::fixed_condition, S::auto_button}) {
            set(code, L::g4, false, std::nullopt, sha, {});
            record.registration.confirmed_position->mapping.pose = record.base_pose;
            CheckText(ConfirmedPositionText(record), "ライブで見ていた条件の位置で作りました（自動では測れませんでした）", "the condition's own position");
            record.registration.confirmed_check->seam_difference_px = 3.25;
            CheckText(ConfirmedPositionText(record), "ライブで見ていた条件の位置で作りました（撮った写真から測った位置とは、継ぎ目で最大 3.25 px 違います）", "the condition's own position, the estimate hit");
            // A report made before the capture kept the position: the condition's own position at G1 says nothing, as it did.
            record.registration.level.level = L::g1;
            CheckText(ConfirmedPositionText(record), "", "the condition's own position in a report made before");
        }
        for (const auto code : {S::auto_button, S::manual}) {
            set(code, L::g4, false, std::nullopt, sha, {"seam-outside-overlap-at-level"});
            for (const auto& text : {ConfirmedPositionText(record)}) CheckSentence(text, "a sentence of the record");
        }
        // What the sentence of the level takes from the record: a position given for the record's condition, and whether the estimate could be put against it.
        {
            const auto same = [](const GeometryLevelSituation& a, bool given, bool usable) { return a.position_given == given && a.estimate_usable == usable; };
            CHECK(same(GeometryLevelSituationOf(ex::SavedFixedCompositeRegistration{}), false, false));
            set(S::fixed_condition, L::g4, false, std::nullopt, sha, {});
            CHECK(same(GeometryLevelSituationOf(record), true, false));
            record.registration.confirmed_check->seam_difference_px = 3.25;
            CHECK(same(GeometryLevelSituationOf(record), true, true));
            record.registration.confirmed_check->seam_difference_px = 0.0;
            CHECK(same(GeometryLevelSituationOf(record), true, true));
            record.registration.confirmed_check->seam_difference_px = std::nullopt;
            record.registration.level.estimate_hit = ex::RegisteredMapping{};
            CHECK(same(GeometryLevelSituationOf(record), true, true));
            record.registration.confirmed_check.reset();
            CHECK(same(GeometryLevelSituationOf(record), true, true));
            // A position of another condition was not used, and a record without the condition's hash has no position that belongs to it.
            set(S::auto_button, L::g4, false, 1.0, std::string(64, '8'), {});
            record.registration.level.estimate_hit = ex::RegisteredMapping{};
            CHECK(same(GeometryLevelSituationOf(record), false, false));
            set(S::auto_button, L::g4, false, 1.0, sha, {});
            record.condition_sha256.clear();
            CHECK(same(GeometryLevelSituationOf(record), false, false));
            record.condition_sha256 = sha;
            // The sentence of the level from the record, in the case that was wrong: a given position, G4, the estimate usable.
            set(S::fixed_condition, L::g4, false, 3.25, sha, {});
            CheckText(GeometryLevelText(record.registration.level, GeometryLevelSituationOf(record)),
                      "位置合わせを G4（固定の合成条件のまま）で行いました。理由: ライブで見ていた位置（条件の位置）で作る決まりのため", "the level's sentence of a record with a given position and a usable estimate");
            set(S::fixed_condition, L::g4, false, std::nullopt, sha, {});
            record.registration.level.estimate_hit.reset();
            CheckText(GeometryLevelText(record.registration.level, GeometryLevelSituationOf(record)),
                      "位置合わせを G4（固定の合成条件のまま）で行いました。理由: 上の段に必要な推定が確かでないか、使えなかったため", "the level's sentence of a record with a given position and no estimate");
            record.registration = ex::CaptureRegistration{};
        }
        // "合わせ直してください" only on the two existing lines: the gate failed, or the estimate (trusted) is beyond the condition's ranges.
        {
            const std::string again = "。合わせ直してください（［自動調整］を押す）";
            set(S::auto_button, L::confirmed, true, 1.5, sha, {});
            const auto plain = ConfirmedPositionText(record);
            Check(!Contains(plain, "合わせ直して"), "nothing to do: no request to adjust again");
            record.registration.gate.state = rg::GateState::fail;
            CheckText(ConfirmedPositionText(record), plain + again, "the gate failed");
            for (const auto state : {rg::GateState::pass, rg::GateState::undetermined, rg::GateState::not_run}) {
                record.registration.gate.state = state;
                Check(ConfirmedPositionText(record) == plain, "a gate that did not fail asks for nothing");
            }
            record.registration.registration.has_estimate = true;
            record.registration.registration.state = cr::RegistrationState::verified;
            record.registration.registration.exceeded = {cr::EnvelopeComponent::position};
            CheckText(ConfirmedPositionText(record), plain + again, "the estimate is beyond a range");
            record.registration.registration.state = cr::RegistrationState::undetermined;
            Check(ConfirmedPositionText(record) == plain, "an estimate that is not trusted asks for nothing");
            record.registration.registration.state = cr::RegistrationState::out_of_envelope;
            record.registration.registration.exceeded.clear();
            record.registration.surface.exceeded.tilt = true;
            CheckText(ConfirmedPositionText(record), plain + again, "the estimated paper is beyond a range");
            set(S::manual, L::g4, false, std::nullopt, sha, {"seam-outside-overlap-at-level"});
            Check(Contains(ConfirmedPositionText(record), "ライブは手で直した位置のままです" + again), "the request follows the sentence of a refused position");
            record.registration = ex::CaptureRegistration{};
        }
        // #467: the estimate is beyond the ranges and the position is still the condition's own: the calibration comes first, and the button only after it.
        // The operator app's result screen has no button 「自動調整」: it is told to go back to the live view with 「撮り直す」 first. The default
        // (the window, and every caller that does not pass the new argument) says what it said.
        {
            set(S::fixed_condition, L::g4, false, std::nullopt, sha, {});
            record.registration.confirmed_position->mapping.pose = record.base_pose;
            record.registration.registration.has_estimate = true;
            record.registration.registration.state = cr::RegistrationState::verified;
            record.registration.registration.exceeded = {cr::EnvelopeComponent::position};
            const std::string lead = "ライブで見ていた条件の位置で作りました（";
            const std::string first_on_result = "。合わせ直してください（先にワンボタン校正をやり直す。［自動調整］は校正のあとに押す）";
            const std::string first_in_live = "。合わせ直してください（先にワンボタン校正をやり直す。そのあと［撮り直す］で映像に戻ってから［自動調整］を押す）";
            const std::string first_no_button = "。合わせ直してください（先にワンボタン校正をやり直す）";
            const auto on_result = ConfirmedPositionText(record);
            Check(on_result == ConfirmedPositionText(record, true, true), "the new argument defaults to the window's wording");
            Check(on_result.rfind(lead, 0) == 0 && on_result.ends_with(first_on_result), "beyond the ranges at the condition's position, the window: calibration first");
            const auto body = on_result.substr(0, on_result.size() - first_on_result.size());
            const auto in_live = ConfirmedPositionText(record, true, false);
            Check(in_live == body + first_in_live, "the screen without the button: calibration, then 「撮り直す」 and the button");
            const auto no_button = ConfirmedPositionText(record, false);
            Check(no_button == body + first_no_button && !Contains(no_button, "自動調整"), "a host without the button: calibration only");
            Check(no_button == ConfirmedPositionText(record, false, false), "a host without the button does not read the argument");
            for (const auto& text : {on_result, in_live, no_button}) {
                CheckSentence(text, "calibration first");
                Check(Contains(text, "ワンボタン校正をやり直す"), "the calibration is said");
                Check(!Contains(text, "［自動調整］") || text.find("ワンボタン校正") < text.find("［自動調整］"), "the calibration is said before the button");
            }
            // The position is not the condition's own: the estimate can decide it, so the button comes first as it did.
            set(S::auto_button, L::confirmed, true, std::nullopt, sha, {});
            record.registration.registration.has_estimate = true;
            record.registration.registration.state = cr::RegistrationState::verified;
            record.registration.registration.exceeded = {cr::EnvelopeComponent::position};
            const std::string press = "。合わせ直してください（［自動調整］を押す）";
            const std::string go_back = "。合わせ直してください（［撮り直す］で映像に戻ってから［自動調整］を押す）";
            const auto elsewhere = ConfirmedPositionText(record);
            Check(elsewhere.ends_with(press) && !Contains(elsewhere, "ワンボタン校正"), "a position of the live view, beyond the ranges: the window's wording as it was");
            const auto elsewhere_body = elsewhere.substr(0, elsewhere.size() - press.size());
            Check(ConfirmedPositionText(record, true, false) == elsewhere_body + go_back, "the screen without the button: back to the live view, then the button");
            Check(!Contains(ConfirmedPositionText(record, false), "自動調整"), "a host without the button does not name it");
            // The gate failed and nothing is beyond a range: the same difference between the two screens.
            record.registration = ex::CaptureRegistration{};
            set(S::auto_button, L::confirmed, true, 1.5, sha, {});
            record.registration.gate.state = rg::GateState::fail;
            const auto failed = ConfirmedPositionText(record);
            const auto failed_body = failed.substr(0, failed.size() - press.size());
            Check(failed.ends_with(press) && ConfirmedPositionText(record, true, false) == failed_body + go_back, "the gate failed: the screen without the button says to go back first");
            record.registration = ex::CaptureRegistration{};
        }
        // A host without the button "自動調整" (the operator app): the request names only what that host can press, and no sentence says that an estimate
        // is made. Every other part of the sentence is the window's.
        {
            const std::string window_request = "。合わせ直してください（［自動調整］を押す）";
            const std::string automatic_request = "。合わせ直してください（位置を手で直すか、撮り直す）";
            const std::string hand_request = "。合わせ直してください（位置を手で直すか、「自動に戻す」を押すか、撮り直す）";
            const auto request = [&](const std::string& what, const std::string& tail) {
                const auto window = ConfirmedPositionText(record);
                const auto cut = window.find(window_request);
                Check(cut != std::string::npos && cut + window_request.size() == window.size(), what + ": the window's request ends its sentence");
                const auto operator_app = ConfirmedPositionText(record, false);
                CheckText(operator_app, window.substr(0, cut) + tail, what);
                Check(!Contains(operator_app, "自動調整"), what + ": the sentence does not name the button");
                CheckSentence(operator_app, what);
            };
            set(S::auto_button, L::confirmed, true, 1.5, sha, {});
            Check(ConfirmedPositionText(record, false) == ConfirmedPositionText(record), "a position that needs nothing: the same sentence for both hosts");
            record.registration.gate.state = rg::GateState::fail;
            request("the gate failed, a position of the live view", automatic_request);
            set(S::manual, L::confirmed, true, 1.5, sha, {});
            request("the gate failed, a hand position", hand_request);
            set(S::manual, L::g4, false, std::nullopt, sha, {"seam-outside-overlap-at-level"});
            request("the gate failed, a hand position that was refused", hand_request);
            set(S::auto_start, L::g4, false, std::nullopt, sha, {"output-uncovered-at-level"});
            request("the gate failed, a position of the live view that was refused", automatic_request);
            record.registration.gate.state = rg::GateState::pass;
            record.registration.registration.has_estimate = true;
            record.registration.registration.state = cr::RegistrationState::verified;
            record.registration.registration.exceeded = {cr::EnvelopeComponent::position};
            set(S::auto_button, L::confirmed, true, 1.5, sha, {});
            request("the estimate is beyond a range", automatic_request);
            record.registration = ex::CaptureRegistration{};
            // The condition changed before the shot: no estimate is made again by the operator app, so the sentence says only where the live view goes.
            const std::string changed = "撮影の前に固定の合成条件が変わったので、ライブの位置を使わずに、新しい条件で JPEG を作りました。";
            set(S::auto_button, L::g3, false, std::nullopt, std::string(64, '8'), {});
            CheckText(ConfirmedPositionText(record, false), changed + "ライブは新しい条件の位置に戻します", "another condition, a position of the live view, no button");
            set(S::manual, L::g4, false, std::nullopt, std::string(64, '8'), {});
            CheckText(ConfirmedPositionText(record, false), changed + "手で直した位置を捨て、ライブは新しい条件の位置に戻します", "another condition, a hand position, no button");
            Check(!Contains(ConfirmedPositionText(record, false), "自動調整") && Contains(ConfirmedPositionText(record), "自動調整を 1 回行います"),
                "the window's sentence of a changed condition still says the estimate");
            CheckSentence(ConfirmedPositionText(record, false), "another condition, no button");
            record.registration = ex::CaptureRegistration{};
        }
    }
    SurfaceRuleFailedText();
    PhotoCorrectionTexts();
    RemadePlacementUnverifiedTexts();

    std::cout << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
