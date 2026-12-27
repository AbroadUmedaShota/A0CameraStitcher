#pragma once
// The words of the recalibration of camera B from one pair (#434; docs/design/recalibration-from-pair.md): the guide before the shot,
// the names of the stages, the lines of the result screen, the sentence for each reason a calibration is not made or is not checked,
// and what is said after the person decides. Header only, no window and no camera. The sentences are made here and nowhere else.
//
// Rules the sentences keep (the same as fixed_composite_registration_text.hpp):
//  - UTF-8 Japanese, plain words; no code names, no paths, no camera identifiers;
//  - numbers are read with the one rounding of registration_text_detail (degrees 1 digit, mm 1, px 2, percent 2);
//  - directions are the drawing's as seen on the screen (right, left, above, below), taken from OutputFrameDisplay, so the same
//    physical movement gives the same sentence for either mount orientation;
//  - the sentences do not say that B moved: the cameras may both have been moved. They speak of the interval between the cameras and
//    of the place of B against A;
//  - a seam that is over the gate's line while both estimates held is said as "not reaching the line", with the number (kGateLineNotMetCode);
//    the words never say that the calibration passed or is guaranteed, and the number stays in the sentence after the person has decided;
//  - "checked" and "not checked" are told apart. A calibration that was checked and found not to fit is never offered; one that could
//    not be checked is offered with a warning, and the screen calls it "未確認の校正" (an unchecked calibration).
#include "a0/m2/experimental/fixed_composite_recalibration.hpp"
#include "a0/m2/experimental/registration_gate.hpp"
#include "a0/phase0/experimental/fixed_composite_registration_text.hpp"
#include "a0/phase0/experimental/rig_layout_text.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

// ---- The stages of one run ----
enum class RecalibrationStage {read_condition,decode,wide_search,fine_fit,bake,check,verify,sample,crops,mat_grid,mat_stage,paper_shift};
[[nodiscard]] inline std::string_view RecalibrationStageCode(RecalibrationStage stage){
    switch(stage){
    case RecalibrationStage::read_condition: return "read-condition";
    case RecalibrationStage::decode: return "decode";
    case RecalibrationStage::wide_search: return "wide-search";
    case RecalibrationStage::fine_fit: return "fine-fit";
    case RecalibrationStage::bake: return "bake";
    case RecalibrationStage::check: return "check";
    case RecalibrationStage::verify: return "verify";
    case RecalibrationStage::sample: return "sample";
    case RecalibrationStage::crops: return "crops";
    case RecalibrationStage::mat_grid: return "mat-grid";
    case RecalibrationStage::mat_stage: return "mat-stage";
    case RecalibrationStage::paper_shift: return "paper-shift";
    }
    return "unknown";
}
[[nodiscard]] inline std::string RecalibrationStageName(RecalibrationStage stage){
    switch(stage){
    case RecalibrationStage::read_condition: return "今の校正を読んでいます";
    case RecalibrationStage::decode: return "撮影した画像を読んでいます";
    case RecalibrationStage::wide_search: return "大まかな探索";
    case RecalibrationStage::fine_fit: return "細かい合わせ";
    case RecalibrationStage::bake: return "新しい校正の組み立て";
    case RecalibrationStage::check: return "範囲の検査";
    case RecalibrationStage::verify: return "新しい校正での確かめ";
    case RecalibrationStage::sample: return "見本の合成";
    case RecalibrationStage::crops: return "継ぎ目の切り出し";
    case RecalibrationStage::mat_grid: return "マットの方眼を読んでいます";
    case RecalibrationStage::mat_stage: return "マットの方眼から校正を組み立てています";
    case RecalibrationStage::paper_shift: return "図面の位置のずれを測っています";
    }
    return "処理中";
}
[[nodiscard]] inline RecalibrationStage RecalibrationStageOf(a0::m2::experimental::recalibration::Stage stage){
    namespace rc=a0::m2::experimental::recalibration;
    switch(stage){
    case rc::Stage::wide_search: return RecalibrationStage::wide_search;
    case rc::Stage::fine_fit: return RecalibrationStage::fine_fit;
    case rc::Stage::bake: return RecalibrationStage::bake;
    case rc::Stage::check: return RecalibrationStage::check;
    case rc::Stage::verify: return RecalibrationStage::verify;
    }
    return RecalibrationStage::wide_search;
}

// ---- What was found, and how it counts ----
//  no_candidate  nothing could be proposed (no overlap, a raster that the target camera does not cover, no position that holds, a stop,
//                a file that cannot be read)
//  rejected      a calibration was made and then checked, and the check says it does not fit (or the check itself refused it)
//  unverified    a calibration was made and the check could not be made (the marks were too few to measure). Only this class can be
//                confirmed, with a warning, and only when the policy allows it.
enum class FindingClass {no_candidate,rejected,unverified};
[[nodiscard]] inline std::string_view FindingClassCode(FindingClass klass){
    return klass==FindingClass::no_candidate?"no-candidate":klass==FindingClass::rejected?"rejected":"unverified";
}
struct RecalibrationFinding {
    FindingClass klass{FindingClass::no_candidate};
    std::string code;     // the refusal code of the computation, or one of the codes of this lane (ASCII)
    std::string reason;   // an estimator reason code that sharpens the sentence (unique-blocks, residual-shape, ...); may be empty
};

// What the screen is told about the whole run.
//  usable             checked everywhere it was checked: it may be used
//  usable_unverified  not checked somewhere, nothing found wrong: it may be used after the person has seen the warning ("未確認の校正")
//  unusable           not made, or checked and found not to fit: it is not offered
enum class RecalibrationVerdict {usable,usable_unverified,unusable};
[[nodiscard]] inline std::string_view RecalibrationVerdictCode(RecalibrationVerdict verdict){
    return verdict==RecalibrationVerdict::usable?"usable":verdict==RecalibrationVerdict::usable_unverified?"usable-unverified":"unusable";
}

// ---- The guide before the shot ----
// When to use the button, how to move the cameras, what not to touch, and the four conditions of the paper. The cameras may have been
// moved one at a time or both together, so the words speak of the interval between them.
[[nodiscard]] inline std::vector<std::string> RecalibrationGuideLines(){
    return {
        "この校正は、カメラの間隔を変えた時だけ行います。撮影のたびには要りません",
        "カメラを動かす時は、平行に動かしてください。レンズの高さ、ピントリング、ズームは触らないでください",
        "校正の時は、いつも図面を置く面に、線や模様の多い薄い紙を 1 枚、平らに置きます。紙を置いた面が、新しい基準の面になります。次の 4 点を守ってください",
        "1. 平らに置いた薄い紙を使います。冊子・厚紙・板に貼った物は使えません（紙の高さが B の位置として焼き込まれます）",
        "2. 左右のカメラの両方に写る帯（継ぎ目のあたり）に、上から下まで文字・線・図形がある紙にします",
        "3. 罫線や格子だけの紙は使えません（繰り返す模様は位置が一つに決まりません）",
        "4. 撮る前に、両方のカメラでピントを合わせます（ピントが合っていないと継ぎ目のずれを測れません）",
    };
}

// What the gate measured in the sample, for the lines of the result screen and for the sentence of a seam that does not reach its line.
struct RecalibrationGateFacts {
    bool known{};
    a0::m2::experimental::registration_gate::GateState state{a0::m2::experimental::registration_gate::GateState::not_run};
    a0::m2::experimental::registration_gate::GateCause cause{a0::m2::experimental::registration_gate::GateCause::none};
    std::optional<double> maximum_px;
    double limit_px{std::numeric_limits<double>::quiet_NaN()};
    double measured_share{std::numeric_limits<double>::quiet_NaN()};   // measured rows / rows with content, 0..1
    double pitch_mm{std::numeric_limits<double>::quiet_NaN()};         // the output pixel pitch (25.4 / dpi); not finite: the numbers are said in px
};

// The code of the finding for a seam over the gate's line when both estimates were verified. Its class is `unverified` (a person may decide).
inline constexpr const char* kGateLineNotMetCode="gate-line-not-met";
// The code of the finding for a seam that could not be measured because a point near or over the line was not confirmed by a second measurement, when
// both estimates were verified. Its class is `unverified`; the sentence carries the line and the largest measured value, like the one above.
inline constexpr const char* kGateLineUnconfirmedCode="gate-line-unconfirmed";
[[nodiscard]] inline bool HasLineNotMet(const std::vector<RecalibrationFinding>& findings){
    return std::any_of(findings.begin(),findings.end(),[](const RecalibrationFinding& f){return f.code==kGateLineNotMetCode;});
}

// What kind of unchecked calibration a result is. The one function that decides it; the first line, the confirmation's words and the
// confirmation record all read it.
//   none          the verdict is not `usable_unverified`
//   line_not_met  the seam is over the gate's line while both estimates held, and that is the only finding (a person decides on the number)
//   unchecked     anything else a person may decide on: the check could not be made for want of marks
enum class RecalibrationUnverifiedKind {none,line_not_met,unchecked};
[[nodiscard]] inline RecalibrationUnverifiedKind RecalibrationUnverifiedKindOf(RecalibrationVerdict verdict,const std::vector<RecalibrationFinding>& findings){
    if(verdict!=RecalibrationVerdict::usable_unverified)return RecalibrationUnverifiedKind::none;
    const bool only_line_not_met=!findings.empty() && std::all_of(findings.begin(),findings.end(),[](const RecalibrationFinding& f){return f.code==kGateLineNotMetCode;});
    return only_line_not_met?RecalibrationUnverifiedKind::line_not_met:RecalibrationUnverifiedKind::unchecked;
}
[[nodiscard]] inline std::string_view RecalibrationUnverifiedKindCode(RecalibrationUnverifiedKind kind){
    return kind==RecalibrationUnverifiedKind::line_not_met?"line-not-met":kind==RecalibrationUnverifiedKind::unchecked?"unchecked":"none";
}

// What a confirmation record says about the calibration that was confirmed (the record is written by ConfirmRecalibration). A record
// without a kind (an earlier one) or with a kind that is not known here, and a record of the kind `line-not-met` without its numbers, is
// read as `unchecked` (it says less). Only the first 4096 bytes are read; a record that is not ours is not a record.
struct RecalibrationConfirmationRecord {
    std::string revision_sha256;
    bool unverified{};
    RecalibrationUnverifiedKind kind{RecalibrationUnverifiedKind::none};
    std::optional<double> seam_maximum_px,seam_limit_px,pitch_mm;   // only for `line_not_met`
};
namespace recalibration_text_detail {
// The raw value after `"key":` of a flat object that this code wrote: a string without its quotes, or the token up to the next comma or brace.
[[nodiscard]] inline std::optional<std::string> RecordValue(std::string_view text,std::string_view key){
    const std::string needle="\""+std::string(key)+"\":";
    const auto at=text.find(needle);
    if(at==std::string_view::npos)return std::nullopt;
    auto i=at+needle.size();
    if(i>=text.size())return std::nullopt;
    if(text[i]=='"'){
        std::string out;
        for(++i;i<text.size();++i){
            if(text[i]=='\\' && i+1<text.size()){out.push_back(text[++i]);continue;}
            if(text[i]=='"')return out;
            out.push_back(text[i]);
        }
        return std::nullopt;
    }
    const auto end=text.find_first_of(",}",i);
    if(end==std::string_view::npos)return std::nullopt;
    return std::string(text.substr(i,end-i));
}
[[nodiscard]] inline std::optional<double> RecordNumber(std::string_view text,std::string_view key){
    const auto raw=RecordValue(text,key);
    if(!raw || raw->empty())return std::nullopt;
    char* end=nullptr;
    const double v=std::strtod(raw->c_str(),&end);
    if(end!=raw->c_str()+raw->size() || !std::isfinite(v))return std::nullopt;
    return v;
}
}
[[nodiscard]] inline std::optional<RecalibrationConfirmationRecord> ParseRecalibrationConfirmation(std::string_view text){
    namespace d=recalibration_text_detail;
    if(text.empty() || text.size()>4096)return std::nullopt;
    const auto schema=d::RecordValue(text,"schema"),revision=d::RecordValue(text,"revisionSha256"),unverified=d::RecordValue(text,"unverified");
    if(!schema || *schema!="a0.pair-recalibration-confirmation.v1" || !revision || !unverified || (*unverified!="true" && *unverified!="false"))return std::nullopt;
    RecalibrationConfirmationRecord out;
    out.revision_sha256=*revision;
    out.unverified=*unverified=="true";
    if(!out.unverified)return out;
    out.kind=RecalibrationUnverifiedKind::unchecked;
    const auto kind=d::RecordValue(text,"unverifiedKind");
    const auto maximum=d::RecordNumber(text,"seamMaximumPx"),limit=d::RecordNumber(text,"seamLimitPx");
    if(kind && *kind==RecalibrationUnverifiedKindCode(RecalibrationUnverifiedKind::line_not_met) && maximum && limit){
        out.kind=RecalibrationUnverifiedKind::line_not_met;
        out.seam_maximum_px=maximum;out.seam_limit_px=limit;
        out.pitch_mm=d::RecordNumber(text,"pitchMm");
    }
    return out;
}

namespace recalibration_text_detail {
// A length along the seam, in mm when the pitch is known (two digits: the line is a tenth of a millimetre), in px otherwise.
inline std::string SeamLength(double px,const RecalibrationGateFacts& g){
    using registration_text_detail::Q;
    using registration_text_detail::Unit;
    if(std::isfinite(g.pitch_mm) && g.pitch_mm>0.0)return Q(px*g.pitch_mm,Unit::mm,1);
    return Q(px,Unit::px);
}
// "（約 0.11 mm）" for the line of the gate; empty when it is not known.
inline std::string LineInBrackets(const RecalibrationGateFacts* gate){
    if(!gate || !gate->known || !std::isfinite(gate->limit_px) || gate->limit_px<=0.0)return {};
    return "（約 "+SeamLength(gate->limit_px,*gate)+"）";
}
}

// What the screen is told about the whole run, besides the findings.
struct RecalibrationResultFacts {
    a0::m2::experimental::recalibration::Display display;
    RecalibrationGateFacts gate;
    bool creation_checked{};
    // The share of the registration's ranges that the range and the creation check were made over, in whole percent (100: the ranges whole).
    int alignment_range_percent{100};
    // The run took the path of the mat (a pair on the mat alone, and a pair with the drawing). The sentences of the range then do not name
    // one camera as the cause. `mat_grid_refused` says which camera's grid was not read (0 = left, 1 = right).
    bool mat_path{};
    std::array<bool,2> mat_grid_refused{};
    // The notes after the word of each side (0 = left, 1 = right) in the sentences that name a side: the alias of the body on that side in
    // brackets when it is not the body that is there in today's placement (rig_layout_text.hpp SideAliasNotes). Empty gives today's sentences,
    // byte for byte. The job leaves them empty: its lines go through the pipe, which refuses a displayed text that names a camera alias. Only a
    // screen that shows the lines itself fills them (RecalibrationDisplayLines with RigWordForm::with_alias_when_moved).
    std::array<std::string,2> side_notes{};
    // The start was made again from the pair with the drawing (MakeProvisionalConditionFromDrawing) and the left edge of the range was pulled in
    // by this many millimetres so that the left camera sees it. Empty: the range keeps its left edge, and the result lines are today's.
    std::optional<double> drawing_start_left_trim_mm;
};

// ---- The sentence for each finding ----
struct RecalibrationSentence {std::string reason,remedy;};

// A sentence of the placement (rig_layout_text.hpp, spelled there once) as the reason and the remedy of a finding: cut at its first "。", so that
// the line of the finding (reason + "。" + remedy) is the sentence itself, byte for byte.
[[nodiscard]] inline RecalibrationSentence RecalibrationSentenceOfLine(std::string_view line){
    constexpr std::string_view stop="。";
    const auto at=line.find(stop);
    if(at==std::string_view::npos)return {std::string(line),{}};
    return {std::string(line.substr(0,at)),std::string(line.substr(at+stop.size()))};
}

// What an estimator's reason code says, for the estimate of the pair, of the check on the new profile and of the sample alike (the reason
// codes of content_registration.hpp). The "too few marks" ones are told by this table, and so are the doubtful ones (the placement may be
// wrong), except `unique-blocks` and `too-few-points` in a doubtful finding: RecalibrationDoubtfulReasonSentence tells those two.
[[nodiscard]] inline RecalibrationSentence RecalibrationEstimateReasonSentence(const std::string& r){
    if(r=="unique-blocks")return {"模様が足りません","文字や図形が上から下まである紙で撮り直してください"};
    if(r=="prediction-uncertain")return {"精度が出ません","模様の多い紙で撮り直してください"};
    if(r=="residual-shape")return {"左右の写真の位置が、一つの平面として合いませんでした","撮り直してください。続く時は技術担当へ知らせてください"};
    if(r=="not-converged" || r=="starts-disagree")return {"位置が一つに決まりません","撮り直してください"};
    if(r=="repeating-only")return {"繰り返す模様だけで、位置が一つに決まりません","文字や図形がある紙で撮り直してください"};
    // The coarse stage found no block whose place is single: too few marks, or a pattern that repeats (a grid, a ruled sheet).
    if(r=="coarse-no-unique-blocks")return {"位置が一つに決まる模様がありません（模様が足りないか、同じ模様の繰り返しです）","文字や図形が上から下まである紙で撮り直してください。罫線や格子だけの紙は使えません"};
    if(r=="coarse-inconsistent" || r=="coarse-ambiguous")return {"大まかな位置が一つに決まりません","模様の多い紙で撮り直してください"};
    if(r=="too-few-points")return {"位置を測れる点が足りません","文字や図形が多い紙で撮り直してください"};
    if(r=="no-overlap")return {"左右の重なりに、位置を測る中身がありません","継ぎ目のあたりに文字や線がある紙を置いて撮り直してください"};
    // brown-lowe in this table is the shortage side only (points*(1-beta) <= alpha: even with every point right, the count is too small);
    // the side where many points were off is told by RecalibrationDoubtfulReasonSentence.
    if(r=="brown-lowe")return {"位置を測れた点が少なく、確かな値になりません","文字や図形が多い紙で撮り直してください"};
    if(r=="fit-failed")return {"位置の当てはめが成り立ちませんでした","紙を替えて撮り直してください"};
    // The computation itself did not finish, or stopped half way (the time budget; an estimator that could not be set up).
    if(r=="time-budget")return {"位置の計算が時間内に終わりませんでした","もう一度撮ってください。続く時は技術担当へ知らせてください"};
    if(r=="estimate-failed")return {"位置の計算が途中で失敗しました","もう一度撮ってください。続く時は技術担当へ知らせてください"};
    return {"位置を確かに決められませんでした","模様の多い紙で撮り直してください"};
}

// The sentence of a reason in a "doubtful" finding (the estimate found a sign that the placement does not fit). `unique-blocks` and
// `too-few-points` are the codes that the estimator also gives for a lack of marks; here they come when AssessEvidenceShortage did not
// put them under a shortage (the blocks in disagreement, counts that were not carried, an anchor that lost to a rival, a stop in a later
// outer iteration). A shortage never reaches a doubtful finding, so the sentence of "too few marks" would say the opposite of what was
// found.
[[nodiscard]] inline RecalibrationSentence RecalibrationDoubtfulReasonSentence(const std::string& r){
    if(r=="unique-blocks" || r=="too-few-points")return {"位置を決める模様どうしが、互いに合いませんでした","撮り直してください。続く時は技術担当へ知らせてください"};
    // Many of the points were off (the shortage side, "too few points", never reaches a doubtful finding): the sentence stays.
    if(r=="brown-lowe")return {"位置を測った点の多くが外れていて、確かな値になりません","紙を替えて撮り直してください"};
    return RecalibrationEstimateReasonSentence(r);
}

namespace recalibration_text_detail {
// `camera` is the side (0 left, 1 right). `note` is put right after the word (for a placement that is not today's: the alias of the body on
// that side in brackets, from rig_layout_text.hpp SideAliasNotes); empty gives today's word, byte for byte.
inline std::string CameraWord(int camera,std::string_view note={}){return std::string(camera==0?"左のカメラ":camera==1?"右のカメラ":"左右どちらかのカメラ")+std::string(note);}
// The cameras whose tilt is in the given state, as "左のカメラは 3.9°、右のカメラは 4.1°"; empty when the screen has no numbers for it.
// `notes` are the notes after the words of the two sides (see CameraWord); the default gives today's sentence.
inline std::string TiltParts(const a0::m2::experimental::recalibration::Display& d,a0::m2::experimental::recalibration::MatLineShown wanted,
    const std::array<std::string_view,2>& notes={}){
    using registration_text_detail::Q;
    using registration_text_detail::Unit;
    std::string text;
    if(!d.has_mat)return text;
    for(int c=0;c<2;++c){
        const auto i=static_cast<std::size_t>(c);
        if(d.mat_lines.tilt_state[i]!=wanted || !std::isfinite(d.mat_lines.tilt_deg[i]))continue;
        text+=(text.empty()?"":"、")+CameraWord(c,notes[i])+"は "+Q(d.mat_lines.tilt_deg[i],Unit::deg);
    }
    return text;
}
inline double TiltLine(const a0::m2::experimental::recalibration::Display* d){
    return d && d->has_mat && d->mat_lines.lines.tilt_deg>0.0?d->mat_lines.lines.tilt_deg:a0::m2::experimental::recalibration::mat::kRecalibrationStopLines.tilt_deg;
}
// What the grid part said when it did not read a grid (the refusal codes of the grid measurement). Only what happened; no cause is named.
inline std::string GridPartReason(const std::string& r){
    if(r=="picture-not-profile-size")return "写真の大きさが、校正の想定と違いました";
    if(r=="too-few-ridge-points")return "方眼の線の点が足りませんでした";
    if(r=="no-grid-found")return "方眼が見つかりませんでした";
    if(r=="fit-failed")return "方眼の線の当てはめが成り立ちませんでした";
    if(r=="too-few-lines")return "方眼の線の本数が足りませんでした";
    if(r=="span-too-small")return "方眼の線が写る範囲が狭すぎました";
    if(r=="view-too-small")return "方眼が写る範囲が小さすぎました";
    if(r=="grid-not-square")return "方眼のマスを正方形として読めませんでした";
    if(r=="residual-too-large")return "方眼の線の読みに、大きなずれが残りました";
    if(r=="flatness-not-judged")return "方眼が平面かどうかを、判断できませんでした";
    if(r=="sheet-not-flat")return "方眼が平面として読めませんでした";
    if(r=="methods-disagree")return "傾きを測る 3 通りの方法で、値が食い違いました";
    return "部品の理由は記録にあります";
}
inline const char* GridNextStep(){return "前の校正のまま使えます。続く時は技術担当へ知らせてください";}
inline const char* RestartFromMat(){return "図面を外して、マットだけの撮影（1/2）からやり直してください。続く時は技術担当へ知らせてください";}
}

// The sentence of a refusal of the stage of the mat (the lower-level code that `mat-refused` carries as its reason). `display` carries the numbers.
// `notes` follow the words of the two sides in the sentences of the tilt (see recalibration_text_detail::CameraWord); the default gives today's.
[[nodiscard]] inline RecalibrationSentence RecalibrationMatStageSentence(const std::string& r,const a0::m2::experimental::recalibration::Display* display=nullptr,
    const std::array<std::string_view,2>& notes={}){
    namespace d=recalibration_text_detail;
    using registration_text_detail::Q;
    using registration_text_detail::Unit;
    using Shown=a0::m2::experimental::recalibration::MatLineShown;
    const bool numbers=display && display->has_mat;
    if(r=="mat-invalid-input")return {"マットの方眼の読みを、校正に使える形にできませんでした",d::RestartFromMat()};
    if(r=="mat-not-positively-oriented")return {"マットの方眼の向きを決められませんでした",d::RestartFromMat()};
    if(r=="mat-alignment-spread-over-line")return {"左右のカメラで読んだ方眼のマスの位置にばらつきが大きく、マスの番号を決められませんでした",d::RestartFromMat()};
    if(r=="mat-alignment-fraction-over-line")return {"左右のカメラで読んだ方眼のマスの位置が、マスの途中でずれていて、マスの番号を決められませんでした",d::RestartFromMat()};
    if(r=="mat-alignment-second-close")return {"左右のカメラで読んだ方眼のマスの番号に、近い候補が 2 つあり、1 つに決められませんでした",d::RestartFromMat()};
    if(r=="mat-shape-degenerate")return {"マットの方眼のマスの形が、つぶれて読めました",d::RestartFromMat()};
    if(r=="mat-frame-degenerate")return {"マットの方眼と図面の向きの対応を決められませんでした",d::RestartFromMat()};
    if(r=="mat-tilt-exceeded"){
        const auto parts=numbers?d::TiltParts(*display,Shown::exceeded,notes):std::string{};
        const auto line=Q(d::TiltLine(display),Unit::deg);
        return {parts.empty()?"カメラの傾きが、マットに対して止める線の "+line+" を超えています":
            "マットに対する傾きが、"+parts+" で、止める線の "+line+" を超えています",
            "カメラの向きを直してから、図面を外して、マットだけの撮影（1/2）からやり直してください。前の校正のままです"};
    }
    if(r=="mat-tilt-boundary"){
        const auto parts=numbers?d::TiltParts(*display,Shown::boundary,notes):std::string{};
        const auto line=Q(d::TiltLine(display),Unit::deg);
        return {parts.empty()?"カメラの傾きが、"+line+" の境目で、内とは言えません":
            "マットに対する傾きが、"+parts+" で、"+line+" の境目で、内とは言えません",
            "カメラの向きを直してから、図面を外して、マットだけの撮影（1/2）からやり直してください。前の校正のままです"};
    }
    if(r=="mat-bottom-cut-exceeded"){
        std::string number;
        if(numbers && display->mat_lines.bottom_cut_state!=Shown::not_looked && std::isfinite(display->mat_lines.bottom_cut_mm))
            number="（"+Q(display->mat_lines.bottom_cut_mm/10.0,Unit::cm)+"。止める線は "+Q(display->mat_lines.lines.bottom_cut_mm/10.0,Unit::cm)+"）";
        return {"合成の範囲の下の端を、最初の校正から大きく削る事になります"+number,"2 台のカメラが図面の下の端まで写すように位置と向きを直してから、図面を外して、マットだけの撮影（1/2）からやり直してください。前の校正のままです"};
    }
    if(r=="mat-right-edge-unmeasurable")return {"合成の範囲の右の端を、マットの方眼から測れませんでした",d::RestartFromMat()};
    if(r=="mat-right-edge-too-few-nodes")return {"合成の範囲の右の端を測るための、方眼の交点が足りませんでした",d::RestartFromMat()};
    if(r=="mat-right-edge-exceeded"){
        std::string number;
        if(numbers && display->mat_lines.right_edge_state!=Shown::not_looked && std::isfinite(display->mat_lines.right_edge_mm))
            number="（"+Q(std::abs(display->mat_lines.right_edge_mm),Unit::mm)+"。止める線は "+Q(display->mat_lines.lines.right_edge_mm,Unit::mm)+"）";
        return {"合成の範囲の右の端が、マットの方眼のマスと合いません"+number,"前の校正のまま使えます。続く時は技術担当へ知らせてください"};
    }
    if(r=="mat-turn-undecided")return {"図面の向きを、写真の中身から 1 つに決められませんでした",d::RestartFromMat()};
    if(r=="mat-turn-differs")return {"図面の写真から読んだ向きと、前の校正から読んだ向きが違いました",d::RestartFromMat()};
    if(r=="mat-paper-shift-over-line")return {"図面を置いて撮った写真から読んだ右のカメラの位置が、マットだけで撮った時から、許せる量を超えてずれていました","カメラとマットに触らずに、図面を外して、マットだけの撮影（1/2）からやり直してください。続く時は技術担当へ知らせてください"};
    if(r=="mat-paper-shift-not-measured")return {"図面を置いて撮った写真から右のカメラの位置のずれを測れず、新しい校正の確かめも、目印が足りずにできませんでした。マスの番号が合っているか確かめられないので、この校正は使えません","図面を外して、マットだけの撮影（1/2）からやり直してください。文字や図形の多い図面に替えると確かめられます。前の校正のままです"};
    if(r=="mat-paper-shift-doubtful")return {"図面を置いて撮った写真から、右のカメラの位置のずれを確かに決められませんでした（合っていない疑いがあります）",d::RestartFromMat()};
    return {"マットの方眼からの校正が成り立ちませんでした",d::RestartFromMat()};
}
// A code of the stage of the mat itself (not the job's own codes for the mat).
[[nodiscard]] inline bool IsMatStageCode(const std::string& c){
    return c.rfind("mat-",0)==0 && c!="mat-refused" && c!="mat-grid-unavailable" && c!="mat-grid-not-measured" && c.rfind("mat-pair-",0)!=0;
}

// The sentences of the range and of the creation check on the path of the mat. The cameras are not told apart: either may have moved, and
// the words never say that the right one is the cause (the sentences of the path of one camera do).
[[nodiscard]] inline std::optional<RecalibrationSentence> RecalibrationMatRangeSentence(const RecalibrationFinding& finding){
    const auto& c=finding.code;
    const auto& r=finding.reason;
    // The sentences say what the two cameras see now and what to do about it. They do not say that a camera moved from where it was: a
    // calibration is what a person runs after moving one (the owner, 2026-12-25).
    const std::string back="2 台のカメラに写る範囲の重なりが広がるように、カメラの位置と向きを直してから、図面を外して、マットだけの撮影（1/2）からやり直してください";
    if(c=="band-uncovered"){
        const std::string vertical="2 台のカメラの上下の位置をそろえてから、図面を外して、マットだけの撮影（1/2）からやり直してください";
        if(r=="bottom")return RecalibrationSentence{"合成の範囲の下の端が、片方のカメラに写っていません",vertical};
        if(r=="top")return RecalibrationSentence{"合成の範囲の上の端が、片方のカメラに写っていません",vertical};
        if(r=="top-and-bottom")return RecalibrationSentence{"合成の範囲の上と下の端が、片方のカメラに写っていません",vertical};
        if(r=="all-rows")return RecalibrationSentence{"合成の範囲のどの行にも、片方のカメラが写っていません",back};
        if(r=="no-common-column")return RecalibrationSentence{"2 台のカメラの回りが違っていて、上から下まで両方のカメラに写る縦の帯が取れません","2 台のカメラの回りをそろえてから、図面を外して、マットだけの撮影（1/2）からやり直してください"};
        return RecalibrationSentence{"合成の範囲の一部が、片方のカメラに写っていません",back};
    }
    if(c=="range-collapsed")return RecalibrationSentence{"2 台のカメラに写る範囲が重なっておらず、合成の範囲の幅が取れません",back+"。続く時は技術担当へ知らせてください"};
    if(c=="creation-check-failed"){
        if(r=="left-edge-uncovered")return RecalibrationSentence{"左のカメラが、合成の範囲の左の端を写していません",back};
        return RecalibrationSentence{"2 台のカメラに写る範囲の重なりが足りず、継ぎ目を作れません",back};
    }
    return std::nullopt;
}

// The sentences that only the path of the mat gives: its own codes, and the findings of the grid and of the pair on the mat alone.
// `camera` is the camera that a `mat-grid-not-measured` finding is about (0 left, 1 right, -1 not known). `notes` follow the words of the two
// sides (see recalibration_text_detail::CameraWord); the default gives today's sentences.
[[nodiscard]] inline std::optional<RecalibrationSentence> RecalibrationMatSentence(const RecalibrationFinding& finding,
    const a0::m2::experimental::recalibration::Display* display,int camera,const std::array<std::string_view,2>& notes={}){
    namespace d=recalibration_text_detail;
    const auto& c=finding.code;
    if(c=="mat-grid-unavailable")return RecalibrationSentence{"この画面では、マットの方眼を読めません","前の校正のまま使えます。技術担当へ知らせてください"};
    if(c=="mat-grid-not-measured"){
        const std::string_view note=camera==0 || camera==1?notes[static_cast<std::size_t>(camera)]:std::string_view{};
        return RecalibrationSentence{d::CameraWord(camera,note)+"で撮ったマットの方眼を、読めませんでした（"+d::GridPartReason(finding.reason)+"）",d::GridNextStep()};
    }
    if(c=="mat-pair-decode-failed")return RecalibrationSentence{"マットだけで撮った写真を読めませんでした","図面を外して、マットだけの撮影（1/2）からやり直してください。前の校正のままです"};
    if(c=="mat-pair-hash-mismatch")return RecalibrationSentence{"マットだけで撮った写真が、撮影の記録と一致しません","図面を外して、マットだけの撮影（1/2）からやり直してください。前の校正のままです"};
    if(c=="mat-pair-size-mismatch")return RecalibrationSentence{"マットだけで撮った写真の大きさが、校正が想定する大きさと違います","図面を外して、マットだけの撮影（1/2）からやり直してください。前の校正のままです"};
    // The two warnings of the grid's reading begin with "mat-" as the stage's codes do: they are answered before those (a candidate is offered with them).
    if(c=="mat-grid-methods-differ")
        return RecalibrationSentence{"マットの方眼の傾きを測る 3 通りの方法の差が、ふだんより大きめでした（約 "+finding.reason+"°）",
            "見本を見て、使うかどうかを決めてください"};
    if(c=="mat-grid-fit-loose")
        return RecalibrationSentence{"マットの方眼の線の読み取りが、ふだんより粗めでした（線からの離れ 約 "+finding.reason+" 画素）",
            "見本を見て、使うかどうかを決めてください。マットが浮いていたり波打っていたりしたら、平らに置き直して、マットだけの撮影（1/2）からやり直してください"};
    if(c=="mat-refused")return RecalibrationMatStageSentence(finding.reason,display,notes);
    if(IsMatStageCode(c))return RecalibrationMatStageSentence(c,display,notes);
    if(c=="paper-shift-not-measured")return RecalibrationSentence{"図面を置いて撮った写真から、右のカメラの位置のずれを測れませんでした。この点は確かめていません","見本を見て、使うかどうかを決めてください"};
    if(c=="paper-shift-left-out"){
        // The paper's shift was past its line or doubtful: it was left out, and the calibration is the one of the mat alone. `reason` is the mat stage's code.
        const std::string next="見本の継ぎ目を見て、使うかどうかを決めてください。厚い原稿を置いた時や、2 回の撮影の間にカメラかマットが動いた時に起きます。確かめるには、カメラとマットに触らずに、図面を外して、マットだけの撮影（1/2）からやり直してください";
        if(finding.reason=="mat-paper-shift-doubtful")
            return RecalibrationSentence{"図面を置いて撮った写真から、右のカメラの位置のずれを確かに決められませんでした。この分は校正に入れていません",next};
        return RecalibrationSentence{"図面を置いて撮った写真では、右のカメラの位置が、マットだけで撮った時と合いませんでした（ずれが大きめです）。この分は校正に入れていません",next};
    }
    if(c=="numbering-not-confirmed"){
        const std::string next="見本の継ぎ目を見て、使うかどうかを決めてください。確かめるには、線や文字の多い図面を 2 台の重なりにかかるように置いて、マットだけの撮影（1/2）からやり直してください";
        // Not a want of marks: the paper's shift confirms nothing and the check of the new profile did not come out verified.
        if(finding.reason=="not-agreed")
            return RecalibrationSentence{"図面の写真では、2 台の位置合わせが合っていることを確かめられませんでした。継ぎ目が、マットの方眼の 1 マス分かそれ以上ずれているかもしれません",next};
        return RecalibrationSentence{"図面の写真に目印が足りず、2 台の位置合わせを図面で確かめられませんでした。継ぎ目が、マットの方眼の 1 マス分かそれ以上ずれているかもしれません",next};
    }
    if(c=="numbering-moved")
        // The numbering of the grid was moved by whole cells on the word of the paper's content. `reason` is the larger move, in cells.
        return RecalibrationSentence{"図面を置いて撮った写真に合わせて、2 台の位置合わせを、マットの方眼のマス目の単位で動かしました（約 "+finding.reason+" マス分）",
            "見本の継ぎ目を見て、使うかどうかを決めてください。合っていない時は、線や文字の多い図面を 2 台の重なりにかかるように置いて、マットだけの撮影（1/2）からやり直してください"};
    if(c=="alignment-range-narrowed"){
        // The covers of the two cameras overlap by little: the calibration is offered with the registration's ranges held to a share (the reason, in percent).
        return RecalibrationSentence{"2 台のカメラの重なりが狭いので、撮るたびの自動の合わせ込みは、ずれが小さい時にだけ効きます（ふだんの幅の約 "+finding.reason+" %）",
            "見本を見て、使うかどうかを決めてください。カメラの間隔を詰めて重なりを広げ、マットだけの撮影（1/2）からやり直すと、ふだんの幅に戻ります"};
    }
    // Past one of the three lines of the mat path and offered all the same (the job's kTiltOverLineCode, kBottomCutOverLineCode, kRightEdgeOverLineCode).
    // The line is called a guide ("目安") here: nothing was stopped. The next step says what to look at on the sample, then what cures it.
    if(c=="tilt-over-line"){
        using registration_text_detail::Q;
        using registration_text_detail::Unit;
        using Shown=a0::m2::experimental::recalibration::MatLineShown;
        // "-stopped": no candidate was made (for the reason said before this one), so there is no sample to look at.
        const bool boundary=finding.reason=="boundary" || finding.reason=="boundary-stopped";
        const bool stopped=finding.reason=="exceeded-stopped" || finding.reason=="boundary-stopped";
        const auto parts=display && display->has_mat?d::TiltParts(*display,boundary?Shown::boundary:Shown::exceeded,notes):std::string{};
        const auto line=Q(d::TiltLine(display),Unit::deg);
        const std::string what=parts.empty()?"カメラの傾きが、マットに対して、":"マットに対する傾きが、"+parts+" で、";
        return RecalibrationSentence{boundary?what+"目安の "+line+" の境目です（測り方の幅を入れると、内とは言えません）":what+"目安の "+line+" を超えています",
            stopped?"やり直す前に、カメラの向きも直してください"
                :"見本の四隅と継ぎ目を見て、使うかどうかを決めてください。気になる時は、カメラの向きを直してから、図面を外して、マットだけの撮影（1/2）からやり直してください"};
    }
    if(c=="bottom-cut-over-line"){
        using registration_text_detail::Q;
        using registration_text_detail::Unit;
        using Shown=a0::m2::experimental::recalibration::MatLineShown;
        std::string what="合成の範囲の下の端が、最初の校正より上で終わります";
        if(display && display->has_mat && display->mat_lines.bottom_cut_state!=Shown::not_looked && std::isfinite(display->mat_lines.bottom_cut_mm))
            what="合成の範囲の下の端が、最初の校正より "+Q(display->mat_lines.bottom_cut_mm/10.0,Unit::cm)+" 上で終わります（目安は "+
                Q(display->mat_lines.lines.bottom_cut_mm/10.0,Unit::cm)+" まで）";
        return RecalibrationSentence{what,
            "見本の下の端に図面が入っているかを見て、使うかどうかを決めてください。下まで入れたい時は、2 台のカメラが図面の下の端まで写すように位置と向きを直してから、図面を外して、マットだけの撮影（1/2）からやり直してください"};
    }
    if(c=="right-edge-over-line"){
        using registration_text_detail::Q;
        using registration_text_detail::Unit;
        using Shown=a0::m2::experimental::recalibration::MatLineShown;
        std::string number;
        if(display && display->has_mat && display->mat_lines.right_edge_state!=Shown::not_looked && std::isfinite(display->mat_lines.right_edge_mm))
            number="（"+Q(std::abs(display->mat_lines.right_edge_mm),Unit::mm)+"。目安は "+Q(display->mat_lines.lines.right_edge_mm,Unit::mm)+" まで）";
        return RecalibrationSentence{"合成の範囲の右の端が、マットの方眼のマスと合いません"+number,
            "見本の右の端を見て、使うかどうかを決めてください。気になる時は、マットを平らに置き直してから、図面を外して、マットだけの撮影（1/2）からやり直してください。続く時は技術担当へ知らせてください"};
    }
    if(c=="right-edge-not-confirmed"){
        // The right edge of the range could not be measured on the grid of the mat; the calibration is offered and says so (#468). `reason` is the mat stage's code.
        const std::string decide="見本の右の端を見て、使うかどうかを決めてください";
        if(finding.reason=="mat-right-edge-too-few-nodes")
            return RecalibrationSentence{"合成の範囲の右の端は、マットの方眼がそこまで写っていなかったので、確かめていません",
                decide+"。確かめるには、マットの方眼が右のカメラに写る範囲の右の端まで届くように置いて、マットだけの撮影（1/2）からやり直してください"};
        return RecalibrationSentence{"合成の範囲の右の端を、マットの方眼から測れませんでした。この点は確かめていません",decide};
    }
    return std::nullopt;
}

// `gate` carries the numbers that one sentence needs (gate-line-not-met); the other sentences do not read it. `facts` says whether the run took the
// path of the mat (its own codes have their own sentences whatever it says; the range and the creation check name no camera on that path) and carries
// the numbers of its lines. `grid_camera` is the camera that a `mat-grid-not-measured` finding is about. Without `facts` the sentences are those of the
// path of one camera, as they were.
[[nodiscard]] inline RecalibrationSentence RecalibrationFindingSentence(const RecalibrationFinding& finding,const RecalibrationGateFacts* gate=nullptr,
    const RecalibrationResultFacts* facts=nullptr,int grid_camera=-1){
    const auto& c=finding.code;
    const auto& r=finding.reason;
    // A finding that says "checked and it looked wrong" on a candidate that is offered all the same (the job turned its class to unverified, #470):
    // what the person does next is to decide on the sample, and what cures the finding comes after that.
    const bool offered=finding.klass==FindingClass::unverified;
    const auto next=[&](std::string remedy){return offered?"見本の継ぎ目を見て、使うかどうかを決めてください。気になる時は、"+remedy:remedy;};
    const std::array<std::string_view,2> notes=facts?std::array<std::string_view,2>{facts->side_notes[0],facts->side_notes[1]}:
        std::array<std::string_view,2>{};
    if(const auto mat=RecalibrationMatSentence(finding,facts?&facts->display:nullptr,grid_camera,notes))return *mat;
    if(facts && (facts->mat_path || facts->display.has_mat))
        if(const auto range=RecalibrationMatRangeSentence(finding))return *range;
    // Lane-level codes (before or after the computation).
    if(c=="no-v3-condition")return {"校正の元になる条件（v3）がありません","技術担当の作業が要ります"};
    if(c=="staging-exists")return {"校正用のフォルダが既にあります","新しいフォルダを指定してください（何も書いていません）"};
    if(c=="staging-in-settings")return {"校正用のフォルダが、設定のフォルダの中にあります","設定のフォルダの外に新しいフォルダを指定してください（何も書いていません）"};
    if(c=="live-not-stopped")return {"ライブが止まっていません","ライブを止めてからやり直してください"};
    if(c=="decode-failed")return {"撮影した画像を読めませんでした","撮り直してください"};
    if(c=="hash-mismatch")return {"画像が撮影の記録と一致しません","撮り直してください"};
    if(c=="size-mismatch")return {"画像の大きさが、校正が想定する大きさと違います","撮り直してください"};
    if(c=="profile-unreadable")return {"今の校正が指すファイルを読めません","技術担当の作業が要ります"};
    if(c=="out-of-memory")return {"メモリが足りませんでした","他のアプリを閉じてから、撮り直してください。前の校正のままです"};
    if(c=="job-failed")return {"校正の計算が途中で失敗しました","撮り直してください。続く時は技術担当へ知らせてください。前の校正のままです"};
    // The placement of the two cameras (#463): the placement changed between the two pairs or is not one that the path of one pair serves, and
    // the condition of the placement in force could not be made. The sentences are the placement's own.
    if(c=="placement-changed")return RecalibrationSentenceOfLine(rig_layout_text::kPlacementChangedDraft);
    if(c=="placement-unusable")return RecalibrationSentenceOfLine(rig_layout_text::kPlacementUnusableDraft);
    // The computation's refusals.
    // `no-overlap` is the wide search's alone: it did not find the overlap of the two photographs. The reason is the wide search's.
    if(c=="no-overlap"){
        if(r=="tied-starts")return {"重なりの位置の候補が 2 つあり、1 つに決まりません","繰り返しの少ない、文字や図形の多い紙で撮り直してください"};
        if(r=="fit-failed")return {"重なりは見つかりましたが、位置の当てはめが成り立ちませんでした","紙を替えて撮り直してください。続く時は技術担当へ知らせてください"};
        if(r=="prior-rejected")return {"今の校正から、重なりの見当を作れませんでした","技術担当へ知らせてください"};
        return {"2 台の写真に、重なっている所が見つかりません","継ぎ目のあたりに文字や線がある紙を置いて撮り直してください。カメラの間隔を広げすぎた時にも起きます"};
    }
    // The overlap was found, but the raster that is made from it has rows that the target camera does not see. The numbers are in the lines
    // of the result (the place of B against A, and the rows that are missing).
    if(c=="band-uncovered"){
        const std::string remedy="カメラの上下の位置を元に近づけて撮り直してください（ずれた向きと量は「位置の変化」の行にあります）";
        if(r=="bottom")return {"A に対する B の位置が上下にずれて、合成の範囲の下の端を B が写していません",remedy};
        if(r=="top")return {"A に対する B の位置が上下にずれて、合成の範囲の上の端を B が写していません",remedy};
        if(r=="top-and-bottom")return {"A に対する B の位置が上下にずれて、合成の範囲の上と下の端を B が写していません",remedy};
        if(r=="all-rows")return {"A に対する B の位置が大きく変わり、合成の範囲のどの行にも B が写っていません","カメラの位置を元に近づけて撮り直してください"};
        if(r=="no-common-column")return {"B が回っていて、上から下まで両方のカメラに写る縦の帯が取れません","カメラの回りを元に近づけて撮り直してください"};
        return {"合成の範囲の一部を B が写していません","カメラの位置を元に近づけて撮り直してください"};
    }
    if(c=="range-collapsed")return {"A に対する B の位置が大きく変わり、合成の範囲の幅が無くなります","カメラの位置を元に近づけて撮り直してください。続く時は技術担当へ知らせてください"};
    if(c=="estimate-failed")return {"位置の計算が成り立ちませんでした","紙を替えて撮り直してください"};
    if(c=="estimate-not-verified")return RecalibrationEstimateReasonSentence(r);
    // The estimate of the pair was undetermined for a reason that is not "too few marks" (AssessEvidenceShortage found a disagreement, an
    // estimate that cannot be trusted, or a computation that did not finish): the sentence of the doubtful table, without a wrapper.
    // too-few-points is not told as patterns that disagreed here: it keeps the sentence the estimate had before estimate-doubtful (a stop for want of
    // points). The checks on the new profile and the sample (reestimate-doubtful, sample-estimate-doubtful) keep the sentence they had.
    if(c=="estimate-doubtful")return r=="too-few-points"?RecalibrationEstimateReasonSentence(r):RecalibrationDoubtfulReasonSentence(r);
    if(c=="tilt-exceeded")return {"カメラの向きが変わったようです（傾きが許容を超えています）","チャートでの校正が要ります。技術担当へ知らせてください"};
    if(c=="height-exceeded")return {"カメラの高さ、ピント、ズームのどれかが変わったようです","チャートでの校正が要ります。高さとピントリングとズームは触らないでください"};
    if(c=="creation-check-failed")return {"カメラの位置の変化が大きく、撮るたびの自動の合わせ込みの範囲では継ぎ目を保てません","カメラの間隔や上下の位置を元に近づけてください（向きと量は「位置の変化」の行にあります）"};
    if(c=="raster-too-large")return {"合成の画像が大きすぎます","間隔を少し狭めてください"};
    if(c=="raster-outside-sheet")return {"合成の範囲が、校正が想定する用紙の外に出ます","間隔を少し狭めてください"};
    if(c=="profile-invalid")return {"新しい校正を組み立てられませんでした","撮り直してください。続く時は技術担当へ知らせてください"};
    if(c=="reestimate-displacement"){
        // Offered with the number (class unverified, the path of the mat; `reason` is the displacement in pixels): the person decides on the sample (#468).
        if(finding.klass==FindingClass::unverified){
            std::string measured;
            char* end=nullptr;
            const double px=r.empty()?std::numeric_limits<double>::quiet_NaN():std::strtod(r.c_str(),&end);
            if(std::isfinite(px) && end && *end=='\0')
                measured="約 "+(gate?recalibration_text_detail::SeamLength(px,*gate):registration_text_detail::Q(px,registration_text_detail::Unit::px))+" の";
            return {"新しい校正を図面の写真で確かめたところ、継ぎ目に"+measured+"ずれが残っています",
                "見本の継ぎ目を見て、使うかどうかを決めてください。撮影のたびに、写真から位置を合わせ直します"};
        }
        return {"新しい校正で確かめたところ、継ぎ目のずれが基準を超えました","紙を替えて撮り直してください"};
    }
    if(c=="reestimate-not-verified"){
        if(finding.klass==FindingClass::unverified)return {"新しい校正での確かめが、確かな値になりませんでした","紙を替えて撮り直すと確かめられます"};
        return {"新しい校正で確かめたところ、位置が範囲の外になりました","撮り直してください"};
    }
    // The check on the new profile found the place of the right camera outside the range of the automatic alignment, on a candidate that the path of
    // the mat kept: what was measured, not a check that could not be made.
    if(c=="reestimate-out-of-range")
        return {"新しい校正を図面の写真で確かめたところ、右のカメラの位置が、自動の合わせ込みの範囲の外に大きく外れていました",
            next("カメラとマットに触らずに、図面を外して、マットだけの撮影（1/2）からやり直してください")};
    // The check on the new profile found a sign that the placement does not fit (not only too few marks).
    if(c=="reestimate-doubtful"){
        const auto s=RecalibrationDoubtfulReasonSentence(r);
        return {"新しい校正で確かめたところ、合っていない疑いが見つかりました（"+s.reason+"）",next(s.remedy)};
    }
    if(c=="stopped")return {"中止しました","何も書いていません。前の校正のままです"};
    // The sample and its gate. The first group is "too little to measure": nothing was found wrong. The second is a sign that it does not fit.
    // The setting that measures the seam is inconsistent: a fault of the check, not of the paper. With a candidate it is offered with a warning
    // (FoundWrongPolicy::offer_with_warning; `next` then says to decide on the sample), and refused under FoundWrongPolicy::reject.
    if(c=="gate-undetermined")return {"継ぎ目のずれを測る設定に食い違いがありました",next("技術担当へ知らせてください")};
    if(c=="gate-nothing-measured")return {"継ぎ目の上に測れる所が無く、継ぎ目のずれを確かめられませんでした","継ぎ目の線の上に文字や線が多い紙で撮り直すと確かめられます"};
    if(c=="gate-content-unmeasured")return {"継ぎ目の上の文字や線の多くを測れず、継ぎ目のずれを確かめきれませんでした","継ぎ目の線の上に文字や線が多い紙で撮り直すと確かめられます"};
    if(c=="gate-dx-unmeasured")return {"継ぎ目の左右のずれを測れる線（縦線）が無く、確かめきれませんでした","縦線や文字がある紙で撮り直すと確かめられます"};
    if(c=="gate-placement-unverified")return {"左右の写真の位置が合っているかを、模様では確かめきれませんでした","模様の多い紙で撮り直すと確かめられます"};
    // The check did not work (the reason is the time budget's or the stage's): it is offered with a warning or refused, as the policy says. A time-out is cured by taking the pictures again
    // (the "撮り直す" button of the result screen); when it keeps happening, the cause is on the machine's side.
    if(c=="gate-not-run"){
        if(r=="time-budget")return {"継ぎ目のずれの確かめが時間内に終わりませんでした",next("「撮り直す」を押して、もう一度撮ってください。続けて起きる時は技術担当へ知らせてください")};
        return {"継ぎ目のずれの確かめの処理が止まりました",next("技術担当へ知らせてください")};
    }
    if(c=="gate-fail")return {"継ぎ目のずれが基準を超えました",next("紙を替えて撮り直してください")};
    // The seam is over the line of the gate, and the estimates that decide where the cameras are held (both were verified). Nothing is claimed
    // about the line being met: the sentence gives the line and the largest value that was measured, and leaves the decision to the person.
    if(c==kGateLineNotMetCode){
        std::string measured;
        if(gate && gate->known && gate->maximum_px)measured="（見本の継ぎ目で測れた最大は "+recalibration_text_detail::SeamLength(*gate->maximum_px,*gate)+"）";
        return {"継ぎ目のずれが、細かいずれの線"+recalibration_text_detail::LineInBrackets(gate)+"に届いていません"+measured,
            "位置の確かめは取れています。この数と見本を見て、使うかどうかを決めてください。使っても、継ぎ目のずれはこの数のままです"};
    }
    // A point near or over the line was seen, and a second measurement did not give the same value, so the seam could not be measured there. Both
    // estimates that decide where the cameras are held were verified, so the person may decide on the sample; nothing is said about the line being met.
    if(c==kGateLineUnconfirmedCode){
        std::string measured;
        if(gate && gate->known && gate->maximum_px)measured="（測れた所の最大は "+recalibration_text_detail::SeamLength(*gate->maximum_px,*gate)+"）";
        return {"継ぎ目の上に、ずれが細かいずれの線"+recalibration_text_detail::LineInBrackets(gate)+"の近くか上に見えた所がありました。測り直しても値がそろわず、確かめきれていません"+measured,
            "位置の確かめは取れています。見本の継ぎ目を見て、使うかどうかを決めてください"};
    }
    // The same finding when the position's checks do not both hold: offered with a warning or refused, as the policy says.
    if(c=="gate-unconfirmed-content")return {"継ぎ目の上に、ずれが細かいずれの線の近くか上に見えた所があり、測り直しても確かめられませんでした",next("撮り直してください")};
    if(c=="gate-one-sided-content")return {"片方のカメラにだけ写っている所があります（位置が合っていない疑いがあります）",next("撮り直してください")};
    if(c=="gate-transition-outside-band")return {"継ぎ目の混ぜ合わせの幅が、想定の範囲の外です",next("技術担当へ知らせてください")};
    if(c=="gate-unknown")return {"継ぎ目の確かめで、想定していない結果が出ました",next("技術担当へ知らせてください")};
    if(c=="sample-estimate-undetermined")return {"見本の合成で、位置の推定が確かになりませんでした","紙を替えて撮り直すと確かめられます"};
    if(c=="sample-estimate-doubtful"){
        const auto s=RecalibrationDoubtfulReasonSentence(r);
        // The gate may have passed: the line of the seam says "within the line" beside this sentence, so it says that this does not save it.
        if(offered)return {"見本の合成で、位置の推定に食い違いの印が見つかりました（"+s.reason+"）。継ぎ目のずれが基準内でも、位置が合っていないかもしれません",next(s.remedy)};
        return {"見本の合成で、位置の推定に食い違いの印が見つかりました（"+s.reason+"）。継ぎ目のずれが基準内でも、この校正は使えません",s.remedy};
    }
    if(c=="sample-estimate-out-of-envelope")return {"見本の合成で、位置が範囲の外になりました",next("撮り直してください")};
    if(c=="sample-skipped")return {"見本を合成できませんでした（今の条件に合いません）","撮り直してください。続く時は技術担当へ知らせてください"};
    if(c=="sample-failed")return {"見本の合成に失敗しました（時間かメモリが足りなかった可能性があります）","撮り直してください"};
    return {"理由を特定できませんでした","撮り直してください"};
}

// ---- The result screen ----
namespace recalibration_text_detail {
using registration_text_detail::Q;
using registration_text_detail::Approx;
using registration_text_detail::Unit;
inline bool Present(double mm){return std::isfinite(mm) && std::abs(mm)>=0.05;}
// "+0.2 %" / "-0.2 %"
inline std::string Signed(double value,Unit unit){
    const auto text=Q(std::abs(value),unit);
    if(text=="不明")return text;
    return std::string(value<0?"-":"+")+text;
}

// Left-right and up-down are told apart: the person compares each with the way the cameras were moved.
inline std::string DirectionText(double right_mm,double down_mm){
    std::string text=Present(right_mm)?"図面の"+std::string(right_mm>0?"右":"左")+"へ"+Approx(right_mm,Unit::mm):std::string("左右はほぼ同じ");
    text+="、";
    text+=Present(down_mm)?"上下は"+std::string(down_mm>0?"下":"上")+"へ"+Approx(down_mm,Unit::mm):std::string("上下はほぼ同じ");
    return text;
}
// B's place against A, as the drawing shows it.
inline std::string MotionLine(const a0::m2::experimental::recalibration::Display& d){
    if(!d.has_motion)return "A に対する B の位置: 求められませんでした";
    const auto& m=d.motion.camera_motion_mm;
    std::string text="A に対する B の位置の変化: ";
    if(!Present(d.pose.position_mm) && !Present(m.x) && !Present(m.y)){
        text+="位置はほとんど変わっていません";
    }else text+=DirectionText(m.x,m.y);
    const double turn=d.motion.rotation_clockwise_deg;
    if(std::isfinite(turn) && std::abs(turn)>=0.05)text+="、回り "+Approx(turn,Unit::deg)+"（画面で見て"+registration_text_detail::ClockwiseWord(turn)+"）";
    if(std::isfinite(d.pose.tilt_deg) && d.pose.tilt_deg>=0.05)text+="、傾き "+Approx(d.pose.tilt_deg,Unit::deg);
    if(std::isfinite(d.pose.height_percent) && std::abs(d.pose.height_percent)>=0.005)text+="、高さ "+Signed(d.pose.height_percent,Unit::percent);
    return text;
}
// Where the wide search saw B against A. The fine stage did not give a pose (it did not run, or it was not sure), so this is what there
// is to show; the wide search does not measure the tilt or the height, and the line says so.
inline std::string StartMotionLine(const a0::m2::experimental::recalibration::Display& d){
    if(!d.has_start_motion)return {};
    const auto& m=d.start_motion.camera_motion_mm;
    std::string text="大まかな探索で見た、A に対する B の位置の変化（目安。傾きと高さは測っていません）: ";
    text+=Present(m.x) || Present(m.y)?DirectionText(m.x,m.y):std::string("位置はほとんど変わっていません");
    const double turn=d.start_motion.rotation_clockwise_deg;
    if(std::isfinite(turn) && std::abs(turn)>=0.05)text+="、回り "+Approx(turn,Unit::deg)+"（画面で見て"+registration_text_detail::ClockwiseWord(turn)+"）";
    return text;
}
// The rows of the raster in which B is not seen (the screen's sentence names the edge; this gives the amount).
inline std::string ShortfallLine(const a0::m2::experimental::recalibration::Display& d){
    const auto& f=d.target_cover_shortfall;
    if(!f.present)return {};
    if(f.all_rows)return "B が写っていない所: 合成の範囲のすべての行";
    std::string parts;
    if(f.rows_top>0)parts+="上の端から"+Approx(f.top_mm,Unit::mm);
    if(f.rows_bottom>0)parts+=std::string(parts.empty()?"":"、")+"下の端から"+Approx(f.bottom_mm,Unit::mm);
    return parts.empty()?std::string{}:"B が写っていない所: 合成の範囲の"+parts;
}
inline std::string SeamLine(const a0::m2::experimental::recalibration::Display& d){
    if(!d.has_new)return {};   // the new side is not whole (a refusal before the plan was made): there is no new seam to speak of
    const double delta=d.seam_x_new_mm-d.seam_x_previous_mm;
    if(!std::isfinite(delta))return {};
    if(!Present(delta))return "継ぎ目の位置は変わりません";
    return "継ぎ目の位置が変わります: 図面の上で"+std::string(delta>0?"右":"左")+"へ"+Approx(delta,Unit::mm)+"（検品の時に見る場所が変わります）";
}
inline std::string RasterLine(const a0::m2::experimental::recalibration::Display& d){
    if(!d.has_new)return {};
    const double grown=d.right_new_mm-d.right_previous_mm;
    std::string text="合成の画像の大きさ: 幅 "+std::to_string(d.width_previous_px)+" → "+std::to_string(d.width_new_px)+" 画素";
    if(Present(grown))text+="（右の端が"+Approx(grown,Unit::mm)+(grown>0?" 広がります":" 狭まります")+"）";
    // The top and the bottom of the raster move when it follows the cover of the target camera up or down: what is left of the drawing
    // outside the raster is said in mm, because it is not in the composite any more.
    const double top=d.top_new_mm-d.top_previous_mm,bottom=d.bottom_new_mm-d.bottom_previous_mm;
    if(d.height_previous_px==d.height_new_px && !Present(top) && !Present(bottom))return text+"、高さは同じ";
    text+="、高さ "+std::to_string(d.height_previous_px)+" → "+std::to_string(d.height_new_px)+" 画素";
    std::string moved;
    const auto say=[&](const std::string& part){moved+=(moved.empty()?"":"、")+part;};
    if(Present(top))say(top>0?"上の端が"+Approx(top,Unit::mm)+" 下へ移り、図面の上の"+Approx(top,Unit::mm)+" は合成に入りません":"上の端が"+Approx(top,Unit::mm)+" 上へ広がります");
    if(Present(bottom))say(bottom<0?"下の端が"+Approx(bottom,Unit::mm)+" 上へ移り、図面の下の"+Approx(bottom,Unit::mm)+" は合成に入りません":"下の端が"+Approx(bottom,Unit::mm)+" 下へ広がります");
    if(!moved.empty())text+="（"+moved+"）";
    return text;
}
// What the range that follows the cameras lost to stay inside the sheet of the calibration (#468): said in mm, because that part is not in the composite.
inline std::string SheetCutLine(const a0::m2::experimental::recalibration::Display& d){
    if(!d.has_new)return {};
    std::string parts;
    if(Present(d.sheet_cut_right_mm))parts+="右の"+Approx(d.sheet_cut_right_mm,Unit::mm);
    if(Present(d.sheet_cut_bottom_mm))parts+=std::string(parts.empty()?"":"、")+"下の"+Approx(d.sheet_cut_bottom_mm,Unit::mm);
    if(parts.empty())return {};
    return "合成の範囲は、校正が持っている用紙の端までにしました（カメラはその外も写していますが、"+parts+" は合成に入りません）";
}
inline std::string GateLine(const RecalibrationGateFacts& g){
    using S=a0::m2::experimental::registration_gate::GateState;
    if(!g.known)return "継ぎ目のずれ: 見本を合成できなかったため、確かめていません";
    const std::string rows=std::isfinite(g.measured_share)?"。測れた行 "+Q(g.measured_share*100.0,Unit::percent):std::string{};
    const std::string maximum=g.maximum_px?"最大 "+Q(*g.maximum_px,Unit::px):std::string{};
    const std::string line=std::isfinite(g.limit_px)?"基準 "+Q(g.limit_px,Unit::px):std::string{};
    std::string inside=maximum;
    if(!maximum.empty() && !line.empty())inside+="、";
    inside+=line;
    // Only what was measured is said here. Whether the seam was checked, and whether the calibration can be used, is the finding's sentence
    // (the class comes from the findings, and this line is not a second copy of it).
    const std::string measured=maximum.empty()?std::string("測れた値はありません"):"測れた所の"+maximum+(line.empty()?std::string{}:"（"+line+"）");
    switch(g.state){
    case S::pass: return "継ぎ目のずれ: 基準内"+(inside.empty()?std::string{}:"（"+inside+"）")+rows;
    case S::fail:
        // The gate calls a seam that it could not measure a failure too: only a seam over the line is said to be over it.
        if(g.cause==a0::m2::experimental::registration_gate::GateCause::unmeasurable)return "継ぎ目のずれ: "+measured+rows;
        return "継ぎ目のずれ: 基準を超えました"+(inside.empty()?std::string{}:"（"+inside+"）")+rows;
    case S::undetermined: return "継ぎ目のずれ: "+measured+rows;
    case S::not_run: return "継ぎ目のずれ: 測っていません";
    }
    return {};
}
}

// The numbers of the result screen, one line each (2.3 of the design), in the order the person reads them. A line that has nothing
// to say is left out.
[[nodiscard]] inline std::vector<std::string> RecalibrationResultLines(const RecalibrationResultFacts& facts){
    using namespace recalibration_text_detail;
    const auto& d=facts.display;
    std::vector<std::string> lines;
    const auto add=[&](std::string line){if(!line.empty())lines.push_back(std::move(line));};
    // The hand adjustment in force was beyond the range (the reader says "roll back, or calibrate again"; this is the second): the changes
    // below are counted from the profile's own placement, not from that adjustment.
    if(d.previous_outside_envelope)add("前の手直しは範囲の外だったため、校正の位置からの変化を出します");
    // The path of the mat does not measure the place of B against A in this form: when nothing was measured, the line is left out, not said as a failure.
    if(!((facts.mat_path || d.has_mat) && !d.has_motion && !d.has_start_motion))add(d.has_motion || !d.has_start_motion?MotionLine(d):StartMotionLine(d));
    add(ShortfallLine(d));
    if(d.has_overlap)add("重なりの幅: いちばん狭い行で"+Approx(d.narrowest_overlap_mm,Unit::mm));
    add(SeamLine(d));
    add(RasterLine(d));
    add(SheetCutLine(d));
    if(facts.drawing_start_left_trim_mm)
        add(std::string(rig_layout_text::kDrawingStartLeftTrimHeadDraft)+Approx(*facts.drawing_start_left_trim_mm,Unit::mm)+
            std::string(rig_layout_text::kDrawingStartLeftTrimTailDraft));
    if(d.has_edge_distance)
        add("継ぎ目から写真の端まで: A は幅の "+Q(d.edge_share_a*100.0,Unit::percent)+"、B は幅の "+Q(d.edge_share_b*100.0,Unit::percent)+
            "（端に近いほど、レンズの校正が確かでない所です）");
    add(GateLine(facts.gate));
    if(facts.creation_checked){
        if(facts.alignment_range_percent<100)
            add("範囲の検査: 幅を狭めて通りました（撮るたびの自動の合わせ込みは、ふだんの幅の約 "+std::to_string(facts.alignment_range_percent)+" % の中で効きます）");
        else add("範囲の検査: 通りました（撮るたびの自動の合わせ込みが、今の範囲で効きます）");
    }
    return lines;
}

// The first line of the screen and the lines of reasons under it.
[[nodiscard]] inline std::string RecalibrationVerdictLine(RecalibrationVerdict verdict){
    switch(verdict){
    case RecalibrationVerdict::usable: return "この校正は使えます";
    case RecalibrationVerdict::usable_unverified:
        // What could not be checked is told by the lines of reasons below; this line must not name it (the gate may have passed).
        return "未確認の校正です。数と見本を見て、使うかどうかを決めてください";
    case RecalibrationVerdict::unusable: return "この校正は使えません";
    }
    return {};
}
[[nodiscard]] inline std::vector<std::string> RecalibrationFindingLines(const std::vector<RecalibrationFinding>& findings,const RecalibrationGateFacts* gate=nullptr,
    const RecalibrationResultFacts* facts=nullptr){
    // When the tilt or the height is over its line, the estimator's own reason (a sheet that is not flat, say) is a symptom of that, and
    // a better sheet would not help: the line says what comes first instead of sending the person to the paper.
    const bool pose_over_line=std::any_of(findings.begin(),findings.end(),[](const RecalibrationFinding& f){return f.code=="tilt-exceeded" || f.code=="height-exceeded";});
    std::vector<std::string> lines;
    // The findings of the grid come one for each camera that was not read, in the order left, right.
    std::size_t grid_seen=0;
    const auto grid_camera=[&]{
        if(!facts)return -1;
        std::size_t seen=0;
        for(int c=0;c<2;++c)if(facts->mat_grid_refused[static_cast<std::size_t>(c)] && seen++==grid_seen)return c;
        return -1;
    };
    for(const auto& finding:findings){
        int camera=-1;
        if(finding.code=="mat-grid-not-measured"){camera=grid_camera();++grid_seen;}
        auto sentence=RecalibrationFindingSentence(finding,gate,facts,camera);
        if(pose_over_line && (finding.code=="estimate-not-verified" || finding.code=="estimate-doubtful"))
            sentence={"カメラの向きか高さの変化が許容を超えているため、細かい合わせも確かな値になりませんでした","この変化への対処（チャートでの校正）を先にしてください"};
        lines.push_back(sentence.reason+"。"+sentence.remedy);
    }
    return lines;
}
// Everything the screen shows as text, top to bottom: the verdict, why, then the numbers.
[[nodiscard]] inline std::vector<std::string> RecalibrationScreenLines(RecalibrationVerdict verdict,const std::vector<RecalibrationFinding>& findings,
    const RecalibrationResultFacts& facts){
    // A calibration that is offered only because the seam's line is not reached says so in its first line (the number is in the reason line).
    const bool line_not_met=RecalibrationUnverifiedKindOf(verdict,findings)==RecalibrationUnverifiedKind::line_not_met;
    std::vector<std::string> lines{line_not_met?
        "継ぎ目のずれが、細かいずれの線"+recalibration_text_detail::LineInBrackets(&facts.gate)+"に届いていない校正です。数と見本を見て、使うかどうかを決めてください":
        RecalibrationVerdictLine(verdict)};
    for(auto& line:RecalibrationFindingLines(findings,&facts.gate,&facts))lines.push_back(std::move(line));
    for(auto& line:RecalibrationResultLines(facts))lines.push_back(std::move(line));
    return lines;
}

// ---- After the person decides ----
[[nodiscard]] inline std::string RecalibrationConfirmedText(std::uint32_t sequence,RecalibrationUnverifiedKind kind){
    const char* head=kind==RecalibrationUnverifiedKind::line_not_met?"細かいずれの線に届いていない校正として更新しました":
        kind==RecalibrationUnverifiedKind::unchecked?"未確認の校正として更新しました":"校正を更新しました";
    return std::string(head)+"（改訂 "+std::to_string(sequence)+"）。ライブを開始し直すと、新しい校正を読みます";
}
[[nodiscard]] inline std::string RecalibrationConfirmedText(std::uint32_t sequence,bool unverified,bool line_not_met=false){
    return RecalibrationConfirmedText(sequence,line_not_met?RecalibrationUnverifiedKind::line_not_met:unverified?RecalibrationUnverifiedKind::unchecked:RecalibrationUnverifiedKind::none);
}
// `reason` is the code of what stopped the confirmation (ASCII).
[[nodiscard]] inline std::string RecalibrationNotConfirmedText(std::string_view reason){
    if(reason=="condition-changed")return "条件が変わっています。撮り直してください（前の校正のままです）";
    if(reason=="not-usable")return "この校正は使えない結果です。前の校正のままです";
    if(reason=="not-acknowledged")return "確かめられていない校正です。警告を見たうえで使うと決めた時だけ更新できます。前の校正のままです";
    if(reason=="readback-failed")return "書いた後の確認で、新しい校正が有効になっていませんでした。技術担当へ知らせてください";
    // The placement of the two cameras is not the one that the candidate was made for (#463).
    if(reason=="placement-changed")return std::string(rig_layout_text::kPlacementChangedDraft);
    return "書けませんでした。前の校正のまま使います。続く時は技術担当へ知らせてください";
}

// ---- The mark of the calibration in force, and the words around it ----
// What the record of the calibration in force says about its check (the sentences below are made here and nowhere else; a screen or an
// answer that carries them copies the bytes and does not write its own).
//  not_calibrated  no calibration of this lane is in force (a technician made it): nothing is said
//  checked         the calibration was checked: nothing is said
//  unchecked       confirmed although its check could not be made
//  line_not_met    confirmed while the seam was not reaching the gate's line
//  unknown         no record of the check was found or could be read: it is treated as unchecked
enum class RecalibrationMarkState {not_calibrated,checked,unchecked,line_not_met,unknown};
// True for the three states that are treated as an unchecked calibration (`unknown` is on the side of "unchecked", never of "checked").
[[nodiscard]] inline bool RecalibrationMarkIsUnchecked(RecalibrationMarkState state){
    return state==RecalibrationMarkState::unchecked || state==RecalibrationMarkState::line_not_met || state==RecalibrationMarkState::unknown;
}
// The row for a calibration whose record of the check is not found. Only `unknown` has it; the other four states say nothing here.
[[nodiscard]] inline std::optional<std::string> RecalibrationRecordMissingRow(RecalibrationMarkState state){
    if(state!=RecalibrationMarkState::unknown)return std::nullopt;
    return std::string("この校正の確かめの記録が見つかりません。未確認として扱います");
}
// The row of a result that was composed while the calibration in force was unchecked, with the same sentence for the three states
// (`unknown` included). A checked calibration and one without a mark say nothing.
[[nodiscard]] inline std::optional<std::string> RecalibrationComposedOnUncheckedRow(RecalibrationMarkState state){
    if(!RecalibrationMarkIsUnchecked(state))return std::nullopt;
    return std::string("未確認の校正で合成しました");
}
// The sentence for the shot of the drawing (2/2) that is refused because a stop of the capture stands. "Leave" is named first: it is the
// one thing that can be done at once; the stop is released on the preparation screen, and the shots start again from the mat (1/2).
[[nodiscard]] inline RecalibrationSentence RecalibrationDrawingShotHeldSentence(){
    return {"撮影の止めが残っているため、図面を置いて撮る（2/2）ことはできません",
        "先に「やめる」を押して、校正を終えてください（前の校正のままです）。そのあと準備の画面で止めを解き、マットだけの撮影（1/2）からやり直してください"};
}
// What is said about the level right after a calibration was written: the pair of a calibration does not measure the tilt of the photographs.
[[nodiscard]] inline std::string RecalibrationLevelStaleText(){
    return "校正の直後の水準器は前の値のままです。新しくするには、図面を外してマットだけで 1 回撮ってください";
}
// What the screen says after the person decided and the calibration was written: the confirmation, then the line about the level. Nothing is
// said about the level when nothing was written (leave, stop, not usable, not written): the level did not change then and no word is needed.
[[nodiscard]] inline std::vector<std::string> RecalibrationConfirmedLines(std::uint32_t sequence,RecalibrationUnverifiedKind kind){
    return {RecalibrationConfirmedText(sequence,kind),RecalibrationLevelStaleText()};
}

// ---- A hint on the status row (2.9) ----
// For the screen's status row and the C area when the cameras seem to have moved a lot. The words say "the interval between the cameras"
// because either camera may have been moved. The condition (the build has the button) is the caller's.
struct RecalibrationNudgeFacts {
    bool seam_outside_overlap{};          // the composite was not made: FixedCompositeSkip::seam_outside_overlap
    bool position_exceeded{};             // the registration warnings hold a position that exceeded its range
    bool undetermined_at_level_g4{};      // the estimate is undetermined and the level fell to G4
    bool gate_cause_pose{};               // the gate failed with the cause `pose`
};
[[nodiscard]] inline bool RecalibrationNudgeApplies(const RecalibrationNudgeFacts& f){
    return f.seam_outside_overlap || f.position_exceeded || f.undetermined_at_level_g4 || f.gate_cause_pose;
}
[[nodiscard]] inline std::string RecalibrationNudgeText(){
    return "カメラの位置が大きく変わったようです。カメラの間隔を変えた時は「校正をやり直す」を押してください";
}

// ============================================================================
// The words of the flow (recalibration_flow.hpp, the camera program and the development window)
// ============================================================================
// Where the development window had a sentence first, the bytes here are the window's and the window reads them from here. A sentence that
// names a part of the window has a second form for the operator app, and the window keeps its own. Sentences with a number in them are
// functions of the number. Every sentence follows the rules at the top of this file and the rule for a displayed sentence of the camera
// program (UTF-8, at most 512 bytes, no path, time, date, run id or camera alias), and none of them says that a calibration passed.
// The sentences marked "proposal" are not settled by the documents: the optional part `calibration` of docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md gives them as proposals.

// ---- Why a press is refused ----
// The sentence of each refusal of the flow that has a sentence of its own (the other refusals use the sentence of the same refusal of the
// earlier presses, capture_stage_text.hpp). These eleven words are the flow's, not codes of the pipe: the pipe keeps its seventeen codes,
// and a refused Recalibration press answers with one of the seven codes of CapturePair (wpd_agent_recalibration_desk.hpp, PressCodeOf).
// The sentence is said by the refusal row at the head of the answer to `calibration`, and the word stays in the Agent's log. A sentence
// is the reason, then "。" and the remedy; a refusal without a remedy is its reason alone.
struct RecalibrationRefusalWords {
    std::string_view code;
    std::string_view reason;
    std::string_view remedy;   // empty: the sentence is the reason alone
};
inline constexpr std::array<RecalibrationRefusalWords,11> kRecalibrationPressRefusals{{
    {"calibrating","校正の途中です","校正を終えるか、「やめる」を押してから押してください"},
    {"busy","校正はもう始まっています",""},
    {"flowChanged","校正の画面が変わりました","画面を見直してから押してください"},
    {"shotNotOffered","今は、その撮影はできません","画面に出ているボタンを押してください"},
    {"outcomeChanged","校正の結果が変わりました","画面を見直してから押してください"},
    {"decisionNotOffered","今の結果では、その選び方はできません",""},
    {"notComputing","止められる計算はありません",""},
    {"noCondition","校正の元になる条件がありません","技術担当の作業が要ります"},
    {"conditionChanged","校正の元の条件が変わりました","マットだけの撮影からやり直してください"},
    {"registrationChanged","カメラの登録が変わりました","マットだけの撮影からやり直してください"},
    {"lifetimeShort","カメラ用のプログラムを動かせる時間が残り少なくなっています","撮影用のアプリを開き直してから、校正してください"},
}};
// The reason and the remedy of a sentence as one line: "reason。remedy", or the reason alone when there is no remedy.
[[nodiscard]] inline std::string RecalibrationSentenceText(const RecalibrationSentence& sentence){
    return sentence.remedy.empty()?sentence.reason:sentence.reason+"。"+sentence.remedy;
}
// `code` is the spelling of the pipe (RecalibrationRefusalCode). nullopt for a code that is not one of the eleven.
[[nodiscard]] inline std::optional<RecalibrationSentence> RecalibrationPressRefusalSentence(std::string_view code){
    for(const auto& words:kRecalibrationPressRefusals)
        if(words.code==code)return RecalibrationSentence{std::string(words.reason),std::string(words.remedy)};
    return std::nullopt;
}
[[nodiscard]] inline std::optional<std::string> RecalibrationPressRefusalText(std::string_view code){
    const auto sentence=RecalibrationPressRefusalSentence(code);
    if(!sentence)return std::nullopt;
    return RecalibrationSentenceText(*sentence);
}

// ---- The words on the choices ----
// One label for each `action` of the flow (RecalibrationActionCode), as the development window has it on its buttons. `shootSingle` is the
// shot of one pair that only the window offers.
struct RecalibrationChoiceWords {
    std::string_view action;
    std::string_view label;
};
inline constexpr std::array<RecalibrationChoiceWords,10> kRecalibrationChoiceLabels{{
    {"open","校正をやり直す"},
    {"shootSingle","撮影して校正する"},
    {"shootMat","マットで校正（1/2）"},
    {"shootDrawing","図面を置いて撮る（2/2）"},
    {"abort","中止"},
    {"use","この校正を使う"},
    {"useUnchecked","未確認のまま使う"},
    {"retake","撮り直す"},
    {"quit","やめる（前の校正のまま）"},
    {"leave","やめる"},
}};
// nullopt for an action that is not one of the ten.
[[nodiscard]] inline std::optional<std::string_view> RecalibrationChoiceLabel(std::string_view action_code){
    for(const auto& words:kRecalibrationChoiceLabels)
        if(words.action==action_code)return words.label;
    return std::nullopt;
}

// ---- The rows of the screen ----
// The kinds of a row of the pipe (the optional part `calibration` of docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md: `entryRows`, `rows`, `suggest.rows`, `inForce.rows`). A kind is not an enumeration for the reader of the
// pipe (it shows an unknown kind as plain text); these are the kinds that are written.
enum class RecalibrationRowKind {head,text,warning,refusal,number,progress,hand_reset,notice,mark};
inline constexpr std::size_t kRecalibrationRowKindCount=9;
[[nodiscard]] inline std::string_view RecalibrationRowKindCode(RecalibrationRowKind kind){
    switch(kind){
    case RecalibrationRowKind::head: return "head";
    case RecalibrationRowKind::text: return "text";
    case RecalibrationRowKind::warning: return "warning";
    case RecalibrationRowKind::refusal: return "refusal";
    case RecalibrationRowKind::number: return "number";
    case RecalibrationRowKind::progress: return "progress";
    case RecalibrationRowKind::hand_reset: return "handReset";
    case RecalibrationRowKind::notice: return "notice";
    case RecalibrationRowKind::mark: return "mark";
    }
    return "";
}
struct RecalibrationRow {
    RecalibrationRowKind kind{RecalibrationRowKind::text};
    std::string text;
    bool operator==(const RecalibrationRow&) const=default;
};

// ---- Time and the stage, while the job runs ----
// "1 分 5 秒" from 65 seconds, "12 秒" from 12. A negative or not-a-number value is 0.
[[nodiscard]] inline std::string RecalibrationElapsedText(double seconds){
    const long total=static_cast<long>(std::min(std::max(0.0,seconds),1.0e9));
    return total>=60?std::to_string(total/60)+" 分 "+std::to_string(total%60)+" 秒":std::to_string(total)+" 秒";
}
[[nodiscard]] inline std::string RecalibrationStageNowText(const std::string& stage_name,double stage_seconds){
    return "いま: "+stage_name+"（この段は "+RecalibrationElapsedText(stage_seconds)+" 目）";
}
[[nodiscard]] inline std::string RecalibrationTotalTimeText(double total_seconds){
    return "ここまでの時間: "+RecalibrationElapsedText(total_seconds);
}

// ---- The guide, the shots and the computation ----
[[nodiscard]] inline std::string RecalibrationGuideTitle(){return "校正をやり直す";}
[[nodiscard]] inline std::string RecalibrationMatSecondGuideTitle(){return "校正をやり直す（マット 2/2）";}
[[nodiscard]] inline std::vector<std::string> RecalibrationMatSecondGuideLines(){
    return {
        "マットだけの撮影は保存しました。図面をマットの真ん中に置いて、「図面を置いて撮る（2/2）」を押してください。カメラには触らないでください。",
        "撮影の後、計算に数分かかります。その間、ライブは止まります。やめる時は「やめる」を押してください（マットだけの撮影は使いません）。",
    };
}
// The guide of the first shot, in the window. The one-pair line names a button that only the window has.
[[nodiscard]] inline std::string RecalibrationSingleShotGuideLine(){
    return "撮影の後、計算に数分かかります。その間、ライブは止まります。「撮影して校正する」を押すと、両台のシャッターを 1 回ずつ切ります（「両台撮影」と同じ手順です）。";
}
[[nodiscard]] inline std::string RecalibrationMatFirstGuideLine(){
    return "マットの方眼で左右 2 台を校正する時は、図面を外してマットだけにして「マットで校正（1/2）」を押してください。次に、図面を置く案内が出ます。";
}
[[nodiscard]] inline std::string RecalibrationCapturingTitle(){return "校正用の撮影中";}
[[nodiscard]] inline std::string RecalibrationCapturingText(){
    return "両台のシャッターを 1 回ずつ切って、原画像を保存しています（最長 180 秒）。終わるまで、カメラやアプリに触らないでください。";
}
[[nodiscard]] inline std::string RecalibrationComputingTitle(){return "校正を計算しています";}
[[nodiscard]] inline std::string RecalibrationComputingLiveStoppedText(){return "ライブは止めています。終わるまで数分かかります。";}
// `requested`: the stop of the computation was asked for.
[[nodiscard]] inline std::string RecalibrationAbortLineText(bool requested){
    return requested?"中止しています。今の段が終わるまで待ちます（何も書き換えません）。":"途中で止める時は「中止」を押してください。何も書き換えません。";
}
[[nodiscard]] inline std::string RecalibrationCommittingText(){return "校正を書き込んでいます。";}
[[nodiscard]] inline std::string RecalibrationComposingText(){return "図面の写真を合成しています。";}

// ---- Before the shots: the rows of the entrance and of the first two stages (the operator app) ----
// The three rows of the entrance, which say when to calibrate, what not to touch and what the level will say. Proposals.
[[nodiscard]] inline std::string RecalibrationEntryWhenText(){
    return "校正は、カメラを設置した後、カメラを動かした後、アプリが勧めた時に行います。図面を替えるたびには要りません。";
}
[[nodiscard]] inline std::string RecalibrationEntryHandsOffText(){return "校正の間は、カメラの高さ・ピントリング・ズームに触らないでください。";}
[[nodiscard]] inline std::string RecalibrationEntryLevelText(){return RecalibrationLevelStaleText()+"。";}
// The row of the entrance when the placement in force has no condition that can draw it (draft wording, rig_layout_text.hpp).
[[nodiscard]] inline std::string RecalibrationEntryUncoveredText(){return std::string(rig_layout_text::kEntryPlacementUncoveredDraft);}
// The position that was set by hand is dropped when the calibration is used. Proposal.
[[nodiscard]] inline std::string RecalibrationHandResetText(){return "手で直した位置は、この校正を使うと消え、校正の位置からになります。";}
// The condition that the calibration starts from is missing: the sentence of the refusal `noCondition`, as a warning row.
[[nodiscard]] inline std::string RecalibrationNoConditionWarningText(){return RecalibrationPressRefusalText("noCondition").value_or(std::string{})+"。";}
// On the result of a calibration whose revision is the first one of the new record format (#464 H-4): the revision of this placement and
// turns is written as v4 and no v4 is in the chain yet, and an older application cannot read a v4 revision. A warning row only: it asks for
// nothing, stops nothing and adds no press; the choices of the result are as they are without it. The sentence is a draft
// (rig_layout_text.hpp kFirstNewFormatRevisionDraft).
[[nodiscard]] inline std::string RecalibrationFirstNewFormatRevisionWarningText(){return std::string(rig_layout_text::kFirstNewFormatRevisionDraft)+"。";}
// The head rows of the stages of the two shots. Proposals.
[[nodiscard]] inline std::string RecalibrationMatShotGuideText(){
    return "校正（1/2）図面を外して、マットだけにしてから押してください。カメラには触らないでください。";
}
[[nodiscard]] inline std::string RecalibrationDrawingShotGuideText(){
    return "校正（2/2）マットだけの写真を残しました。図面を真ん中に置いてから押してください。カメラには触らないでください。";
}
[[nodiscard]] inline std::string RecalibrationDrawingLiveStoppedText(){
    return "ライブが止まっています。「ライブを始める」を押してから、図面を撮ってください。";
}
[[nodiscard]] inline std::string RecalibrationMatShotTitle(){return "校正（1/2）";}
[[nodiscard]] inline std::string RecalibrationDrawingShotTitle(){return "校正（2/2）";}

// ---- The result ----
[[nodiscard]] inline std::string RecalibrationUnusableNoteText(){return "この校正は保存できません。前の校正のままです。";}
[[nodiscard]] inline std::string RecalibrationNoUndoText(){return "確定すると、前の校正へは今はボタンで戻せません（もう一度校正が要ります）。";}
// The warning above "未確認のまま使う". The window names its own title bar and its C area in this sentence and keeps its own; this is the
// sentence without them. Proposal.
[[nodiscard]] inline std::string RecalibrationUncheckedChoiceWarningText(){
    return "「未確認のまま使う」を押すと、画面に「未確認の校正」と出し続けます。";
}
// A run that could not be made at all (the window's own mistake, not the computation's).
[[nodiscard]] inline std::string RecalibrationNotStartedText(){return "校正を始められませんでした。技術担当へ知らせてください。前の校正のままです。";}

// ---- The mark of the calibration in force, as a chip and a row ----
[[nodiscard]] inline std::string RecalibrationUncheckedChipText(){return "未確認の校正";}
// The chip on the title: for the three unchecked states, and nothing for the other two.
[[nodiscard]] inline std::optional<std::string> RecalibrationMarkChip(RecalibrationMarkState state){
    if(!RecalibrationMarkIsUnchecked(state))return std::nullopt;
    return RecalibrationUncheckedChipText();
}
// The row under the chip. `unknown` has the sentence of RecalibrationRecordMissingRow. Proposals for the other two.
[[nodiscard]] inline std::optional<std::string> RecalibrationMarkRow(RecalibrationMarkState state){
    switch(state){
    case RecalibrationMarkState::unchecked: return std::string("いまの校正は、確かめられないまま使っています");
    case RecalibrationMarkState::line_not_met: return std::string("いまの校正は、細かいずれの線に届かないまま使っています");
    case RecalibrationMarkState::unknown: return RecalibrationRecordMissingRow(state);
    case RecalibrationMarkState::not_calibrated:
    case RecalibrationMarkState::checked: break;
    }
    return std::nullopt;
}

// ---- What is said after the flow ended (the status line of the window, the notices of the operator app) ----
[[nodiscard]] inline std::string RecalibrationLiveResumedText(){return "ライブを再開しました。";}
// The calibration was stopped by the person while it was computed.
[[nodiscard]] inline std::string RecalibrationAbortedText(){return "校正を中止しました。何も書き換えていません。前の校正のままです。";}
// The person left the result with "やめる（前の校正のまま）".
[[nodiscard]] inline std::string RecalibrationQuitText(){return "校正をやめました。何も書き換えていません。前の校正のままです。";}
// The person left the guide. `mat_dropped`: the pair on the mat alone had been taken and is not used.
[[nodiscard]] inline std::string RecalibrationLeftText(bool mat_dropped){
    return mat_dropped?"校正をやめました。マットだけの撮影は使いません。前の校正のままです。":"校正をやめました。前の校正のままです。";
}
[[nodiscard]] inline std::string RecalibrationInsideSettingsText(){return "校正を計算できませんでした。前の校正のままです。";}
// A shot that could not be made (a capture failed or a stop of the capture stands). Proposal.
[[nodiscard]] inline std::string RecalibrationShotFailedText(){return "校正用の撮影ができませんでした。前の校正のままです。";}
// The shot of the drawing ended on a deadline or a stop alone: no calibration was made. `composing`: the picture is still being made. Proposals.
[[nodiscard]] inline std::string RecalibrationNotCalibratedText(bool composing){
    return composing?"校正はしませんでした。図面の写真は、いまの校正で合成しています。":"校正はしませんでした。図面の写真は、いまの校正で合成しました。";
}
// The notice after the calibration was written (the operator app: the chip and the row of the mark say whether it was checked). Proposal.
[[nodiscard]] inline std::string RecalibrationUpdatedNotice(std::uint32_t sequence){
    return "校正を更新しました（改訂 "+std::to_string(sequence)+"）。";
}
// The calibration was written, and the revision could not be read again before the picture of the drawing was made: the picture was made
// with the condition of the shot, not with the revision that was written (the composite after the decision, the camera program).
[[nodiscard]] inline std::string RecalibrationComposedOnEarlierConditionText(std::uint32_t sequence){
    return "校正を更新しました（改訂 "+std::to_string(sequence)+"）。新しい校正を読み直せなかったため、図面の写真は前の校正で合成しました。";
}
// The picture of the drawing was made with the revision that was in force when it was made, and that is not the revision that the flow went
// by (the revision of the shot, or the one that the flow wrote): another tool wrote a revision while the result was on the screen, or the
// read-back of the confirmation failed after its revision was placed. Said by the camera program (the row `calibrationRevision`) and by the
// development window, in these words.
[[nodiscard]] inline std::string RecalibrationComposedOnInForceRevisionText(std::uint32_t sequence){
    return "図面の写真は、いま有効な校正（改訂 "+std::to_string(sequence)+"）で合成しました。";
}
// The sentence above for a picture made with the revision `in_force_sha256` (its number `in_force_sequence`) when the flow went by
// `expected_sha256`; none when the two are the same revision, or when either is not known (nothing to compare).
[[nodiscard]] inline std::optional<std::string> RecalibrationDecidedRevisionRow(std::string_view expected_sha256,std::string_view in_force_sha256,
    std::uint32_t in_force_sequence){
    if(expected_sha256.empty() || in_force_sha256.empty() || expected_sha256==in_force_sha256)return std::nullopt;
    return RecalibrationComposedOnInForceRevisionText(in_force_sequence);
}
// The revision that is in force after a writing that did not happen or whose result is not known.
[[nodiscard]] inline std::string RecalibrationInForceSequenceText(std::uint32_t sequence){
    return "いま有効な校正は改訂 "+std::to_string(sequence)+" です。";
}
[[nodiscard]] inline std::string RecalibrationInForceUnreadableText(){return "いま有効な校正を読めませんでした。技術担当へ知らせてください。";}
[[nodiscard]] inline std::string RecalibrationWriteFailedText(){return "校正の更新の途中で失敗しました。技術担当へ知らせてください。";}
// The program stopped while a calibration was being used: the revision was written and the picture of the drawing was not made. Proposal.
[[nodiscard]] inline std::string RecalibrationInterruptedText(std::uint32_t sequence){
    return "前の起動で、校正を使う途中で止まりました。校正は改訂 "+std::to_string(sequence)+" として使われています。図面はもう一度撮ってください。";
}

// ---- The notes under the buttons of the window when a shot is not made (the window only) ----
// The same three reasons are the refusals `noCondition`, `liveNotRunning` and `captureRunning` of the operator app, which have their own sentences.
[[nodiscard]] inline std::string RecalibrationNoConditionNote(){return "校正の元になる条件（v3）がありません。";}
[[nodiscard]] inline std::string RecalibrationLiveNotRunningNote(){return "いまは撮影できません。両方のライブの映像が出てから、もう一度押してください。";}
[[nodiscard]] inline std::string RecalibrationOtherCaptureNote(){return "いまは撮影できません（ほかの撮影が終わってから、もう一度押してください）。";}

// ---- What the window says on the status line while it shows the flow (the window only) ----
// These name the buttons of the window ("撮影して校正する") or its own words for Live ("両Live").
[[nodiscard]] inline std::string RecalibrationGuideOpenedStatus(){return "校正をやり直す: 案内を読んで、紙を置いてから「撮影して校正する」を押してください。";}
[[nodiscard]] inline std::string RecalibrationCapturePreparingStatus(){return "校正用の撮影の準備中：両Liveを停止しています…";}
[[nodiscard]] inline std::string RecalibrationCaptureRunningStatus(){return "校正用に、AとBのシャッターを続けて1回ずつ切り、原画像を保存しています…";}
[[nodiscard]] inline std::string RecalibrationMatSavedStatus(){
    return "マットだけの撮影を保存しました。図面を真ん中に置いて、「図面を置いて撮る（2/2）」を押してください。カメラには触らないでください。";
}
[[nodiscard]] inline std::string RecalibrationComputingStatus(){return "校正を計算しています…（ライブは止めています）";}
[[nodiscard]] inline std::string RecalibrationResultReadyStatus(){return "校正の結果です。内容を見て、使うか、撮り直すか、やめるかを決めてください。";}
// `mat_path`: the result was one of the path of the mat.
[[nodiscard]] inline std::string RecalibrationRetakeStatus(bool mat_path){
    return mat_path?"校正をやり直す: 図面を外して、「マットで校正（1/2）」を押し、マットだけの撮影からやり直してください。":
        "校正をやり直す: もう一度「撮影して校正する」を押してください。";
}
// The rows of the screen that have no number and no condition in them, with their kinds, in the order of the stages. Every kind that has a
// fixed sentence is here (the rows of `refusal` and `number` are made from the findings and the numbers of a result, and have none).
[[nodiscard]] inline std::vector<RecalibrationRow> RecalibrationFixedRows(){
    using K=RecalibrationRowKind;
    std::vector<RecalibrationRow> rows;
    const auto add=[&rows](K kind,std::string text){rows.push_back(RecalibrationRow{kind,std::move(text)});};
    add(K::text,RecalibrationEntryWhenText());
    add(K::text,RecalibrationEntryHandsOffText());
    add(K::text,RecalibrationEntryLevelText());
    add(K::hand_reset,RecalibrationHandResetText());
    add(K::warning,RecalibrationNoConditionWarningText());
    add(K::head,RecalibrationMatShotGuideText());
    add(K::head,RecalibrationDrawingShotGuideText());
    add(K::warning,RecalibrationDrawingLiveStoppedText());
    add(K::head,RecalibrationMatShotTitle());
    add(K::head,RecalibrationDrawingShotTitle());
    add(K::progress,RecalibrationCapturingText());
    add(K::head,RecalibrationComputingTitle());
    add(K::text,RecalibrationComputingLiveStoppedText());
    add(K::progress,RecalibrationAbortLineText(false));
    add(K::progress,RecalibrationAbortLineText(true));
    add(K::progress,RecalibrationCommittingText());
    add(K::progress,RecalibrationComposingText());
    add(K::text,RecalibrationUnusableNoteText());
    add(K::warning,RecalibrationUncheckedChoiceWarningText());
    add(K::warning,RecalibrationNoUndoText());
    add(K::warning,RecalibrationFirstNewFormatRevisionWarningText());
    add(K::notice,RecalibrationAbortedText());
    add(K::notice,RecalibrationQuitText());
    add(K::warning,RecalibrationShotFailedText());
    add(K::notice,RecalibrationNotCalibratedText(true));
    add(K::notice,RecalibrationNotCalibratedText(false));
    for(const auto state:{RecalibrationMarkState::unchecked,RecalibrationMarkState::line_not_met,RecalibrationMarkState::unknown})
        if(auto row=RecalibrationMarkRow(state))add(K::mark,std::move(*row));
    return rows;
}
}
