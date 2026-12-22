#pragma once
// What the seam window shows of a saved registered review (report v8, v9): the seam column, the point that "継ぎ目へ" goes to, the three crops, the
// sentences of the buttons, notices, title and numbers panel (#351, #418). Made once, here, from the saved record; the inspector (StillReview)
// and the camera agent call the same function, so that the two windows say the same and cut the same crops. Header only, no window, no Win32,
// no camera, no file: the record is read and nothing is changed.
//
// The unconfirmed sentence (ADR-0050 (b)): a window that shows a composite drawn from the conditions of the calibration says that it is
// unconfirmed. MakeSeamView, which the camera agent calls, puts the sentence of the live composite band and of the capture result
// (capture_stage_text::AgentUnconfirmedRowText) first in `summary`. The functions the inspector calls (SeamViewSummaryLine, SeamViewPanelLines,
// the title, the buttons and the notices) are not changed by it.
#include "a0/m2/experimental/seam_crops.hpp"
#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/phase0/experimental/live_registration_display.hpp"
#include "a0/phase0/experimental/pair_review_registration.hpp"
#include "a0/phase0/experimental/seam_view_text.hpp"
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

// v9: the amounts of a position that was set by hand, when the JPEG was made with it (the sentence the live state row says). Empty for
// every other report: no position given, a position of another condition, or one the JPEG did not use.
[[nodiscard]] inline std::string HandSumSentence(const a0::m2::experimental::SavedFixedCompositeRegistration& record){
    namespace ex=a0::m2::experimental;
    const auto& capture=record.registration;
    if(!capture.confirmed_position || !capture.confirmed_check || !capture.confirmed_check->used)return {};
    const auto& position=*capture.confirmed_position;
    if(position.source!=ex::ConfirmedPositionSource::manual || position.condition_sha256!=record.condition_sha256 || !position.manual_entered)return {};
    return LiveHandSumText(position.manual_entered);
}
// v9: a position was set by hand for this condition and the JPEG was made at the condition's own position all the same (the cheap check
// refused the hand's position: level G4). The live view kept the hand's position, the JPEG does not have it.
[[nodiscard]] inline bool HandPositionNotUsed(const a0::m2::experimental::SavedFixedCompositeRegistration& record){
    namespace ex=a0::m2::experimental;
    const auto& capture=record.registration;
    if(!capture.confirmed_position || !capture.confirmed_check || capture.confirmed_check->used)return false;
    const auto& position=*capture.confirmed_position;
    return position.source==ex::ConfirmedPositionSource::manual && position.condition_sha256==record.condition_sha256 && !ex::IsConditionPosition(position,record.base_pose);
}

namespace seam_view_detail {
// A number as the inspector's panel writes it: fixed notation with `digits` decimals.
[[nodiscard]] inline std::string Fixed(double value,int digits){
    char buffer[64]{};
    const auto result=std::to_chars(buffer,buffer+sizeof(buffer),value,std::chars_format::fixed,digits);
    if(result.ec!=std::errc{})throw std::invalid_argument("number formatting failed");
    return std::string(buffer,result.ptr);
}
}

// The line of the brightness ratio A/B of the saved blend.
[[nodiscard]] inline std::string SeamViewBrightnessLine(const a0::m2::experimental::SeamBlendRecord& blend){
    return std::string(seam_view_text::kBrightnessRatioHead)+seam_view_detail::Fixed(blend.ratio_minimum,3)+"〜"+seam_view_detail::Fixed(blend.ratio_maximum,3);
}
// #415: the gain that matches B to A per channel (B, G, R), when the saved composite recorded it. Empty when it did not.
[[nodiscard]] inline std::string SeamViewColorLine(const a0::m2::experimental::SeamBlendRecord& blend){
    using seam_view_detail::Fixed;
    const auto& color=blend.color;
    if(color.mode!=a0::m2::experimental::ColorMatchMode::rgb_paper)return {};
    std::string text(seam_view_text::kColorRatioHead);
    if(color.global_measured)
        text+=Fixed(color.global_gain[0],3)+" / "+Fixed(color.global_gain[1],3)+" / "+Fixed(color.global_gain[2],3)+"（紙の画素 "+std::to_string(color.paper_cells)+"）";
    else text+=seam_view_text::kColorRatioNotMeasured;
    return text;
}

// The line above the picture: what it is, its size, the level of the registration and the mount.
[[nodiscard]] inline std::string SeamViewSummaryLine(const a0::m2::experimental::SavedStillReview& saved){
    std::string text="保存JPEG（校正の写像） / "+std::to_string(saved.width)+" × "+std::to_string(saved.height)+" px  / ";
    if(saved.fixed_composite_registration)text+=GeometryLevelName(saved.fixed_composite_registration->registration.level.level);
    text+=saved.geometry.orientation==a0::m2::experimental::MountOrientation::rotated_180?"  取付: 180°回転":"  取付: 通常";
    return text;
}

// The numbers panel of a registered review: every line in the order the panel shows them, and which run of them is the report's warnings.
// A caller that has to drop lines (the camera agent's pipe has a limit) drops from that run only, so the status, the hand amounts, the
// brightness ratio and the colour ratio stay.
struct SeamViewPanel {
    std::vector<std::string> lines;
    std::size_t warnings_first{},warnings_count{};   // lines[warnings_first, warnings_first + warnings_count) are the warnings
};
// The lines of the numbers panel of a registered review, one string per line; an empty string is an empty line. In order: the status
// lines (the level, the position given, the pose and surface, the gate, the warnings and the assessment: the lines the capture's result
// says), the amounts of a hand position the JPEG used, the report's warnings in full, then the brightness ratio and the colour ratio.
// `estimate_button`, `estimate_on_result`: see ConfirmedPositionText. Empty for a report that is not v8 or v9.
[[nodiscard]] inline SeamViewPanel MakeSeamViewPanel(const a0::m2::experimental::SavedStillReview& saved,bool estimate_button,bool estimate_on_result=true){
    SeamViewPanel panel;
    auto& lines=panel.lines;
    if(!saved.fixed_composite_registration)return panel;
    const auto& registration=*saved.fixed_composite_registration;
    lines=RegistrationStatusLines(registration,estimate_button,estimate_on_result);
    if(auto hand=HandSumSentence(registration);!hand.empty())lines.push_back(std::move(hand));
    lines.emplace_back();
    a0::m2::experimental::StillReviewResult shown;shown.fixed_composite_registration=registration;
    auto described=DescribeRegistrationReview(shown);
    panel.warnings_first=lines.size();panel.warnings_count=described.warnings.size();
    for(auto& warning:described.warnings)lines.push_back(std::move(warning));
    lines.emplace_back();
    if(saved.blend){
        lines.push_back(SeamViewBrightnessLine(*saved.blend));
        if(auto color=SeamViewColorLine(*saved.blend);!color.empty())lines.push_back(std::move(color));
    }
    return panel;
}
// Every line, warnings included: what a window that shows all of them (StillReview) uses.
[[nodiscard]] inline std::vector<std::string> SeamViewPanelLines(const a0::m2::experimental::SavedStillReview& saved,bool estimate_button,bool estimate_on_result=true){
    return MakeSeamViewPanel(saved,estimate_button,estimate_on_result).lines;
}

struct SeamViewCrop {
    a0::m2::experimental::SeamCropSlot slot{};
    std::uint32_t left{},top{},width{},height{};   // composite pixels
    std::uint32_t seam_index{};                    // the seam column inside the crop
    std::string label;                             // "上 行 a〜b / 中央の列 c"
};
struct SeamViewCell {std::uint32_t width{},height{},gap{};};
struct SeamViewLabels {std::string open,fit,actual,twice,to_seam,seam_show,seam_hide,crops,crops_back;};
struct SeamViewNotices {std::string initial,seam_shown,seam_hidden,crops_shown,crops_back,crops_unavailable;};
struct SeamView {
    // False for a report that is not v8 or v9 (no numbers, no title): the other members hold only the fixed words (labels, notices, cell).
    bool usable{};
    std::uint32_t width{},height{};                // the saved JPEG
    // True when the seam column is recorded and the crops can be cut. When false, `unavailable_reason` says why and the column, point and
    // crops are empty: the picture can still be zoomed and moved.
    bool seam_available{};
    std::string unavailable_reason;
    std::uint32_t column{};                        // the seam column of the middle row
    a0::m2::experimental::SeamFocus point;         // where "継ぎ目へ" centres the view
    std::array<SeamViewCrop,3> crops;              // top, middle, bottom
    SeamViewCell cell;                             // the cell of a crop, in composite pixels, and the gap between cells
    std::string title;                             // no pair id
    std::vector<std::string> help;                 // the two lines under the title
    std::vector<std::string> summary;              // above the picture: the unconfirmed sentence first, then the line of SeamViewSummaryLine
    std::vector<std::string> lines;                // the numbers panel (SeamViewPanelLines)
    std::size_t warnings_first{},warnings_count{}; // the run of `lines` that is the report's warnings (see SeamViewPanel)
    SeamViewLabels labels;
    SeamViewNotices notices;
};

// The seam window of a saved review. `estimate_button` and `estimate_on_result` are the values the capture's result row was made with, so that
// the panel says what the result says. A report whose seam is not one column (a linear feather) has no crops and no seam line: the view says so in
// `unavailable_reason`; the seam that changes from row to row is not handled here.
// A usable view always says that the composite is unconfirmed: the first line of `summary` is the sentence of the live composite band and of the
// capture result, whether or not the seam can be looked at.
[[nodiscard]] inline SeamView MakeSeamView(const a0::m2::experimental::SavedStillReview& saved,bool estimate_button,bool estimate_on_result=true){
    namespace ex=a0::m2::experimental;
    namespace text=seam_view_text;
    SeamView view;
    view.width=saved.width;view.height=saved.height;
    view.cell={ex::kSeamCropCellWidth,ex::kSeamCropCellHeight,ex::kSeamCropCellGap};
    view.labels={std::string(text::kButtonOpen),std::string(text::kButtonFit),std::string(text::kButtonActual),std::string(text::kButtonDouble),
        std::string(text::kButtonToSeam),std::string(text::kButtonSeamShow),std::string(text::kButtonSeamHide),std::string(text::kButtonCrops),
        std::string(text::kButtonCropsBack)};
    view.notices={std::string(text::kNoticeInitial),std::string(text::kNoticeSeamShown),std::string(text::kNoticeSeamHidden),
        std::string(text::kNoticeCropsShown),std::string(text::kNoticeCropsBack),std::string(text::kNoticeCropsUnavailable)};
    if(!saved.fixed_composite_registration)return view;
    view.usable=true;
    view.title=text::WindowTitle(HandPositionNotUsed(*saved.fixed_composite_registration));
    view.help={std::string(text::kHelpLine),std::string(text::kSecondHelpLine)};
    view.summary={capture_stage_text::AgentUnconfirmedRowText(),SeamViewSummaryLine(saved)};
    auto panel=MakeSeamViewPanel(saved,estimate_button,estimate_on_result);
    view.lines=std::move(panel.lines);view.warnings_first=panel.warnings_first;view.warnings_count=panel.warnings_count;
    const auto column=ex::SeamColumnAtRow(saved,saved.height/2);
    if(!column){view.unavailable_reason=std::string(text::kNoticeCropsUnavailable);return view;}
    const auto plan=ex::PlanSeamCrops(saved,saved.width,saved.height,view.cell.width,view.cell.height);
    if(!plan){view.unavailable_reason=std::string(text::kNoticeCropsNoRoom);return view;}
    view.seam_available=true;view.column=*column;view.point=ex::SeamFocusPoint(saved);
    for(std::size_t i=0;i<3;++i){
        const auto& rect=plan->crop[i];
        view.crops[i]={static_cast<ex::SeamCropSlot>(i),rect.left,rect.top,rect.width,rect.height,rect.center_index,text::CropLabel(i,rect.top,rect.height,rect.seam_column)};
    }
    return view;
}
}
