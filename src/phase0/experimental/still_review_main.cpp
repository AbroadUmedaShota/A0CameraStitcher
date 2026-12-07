// Camera-free saved JPEG inspector. No discovery, device open or shutter API.
#include "a0/m2/experimental/still_review.hpp"
#include "a0/m2/experimental/review_viewport.hpp"
#include "a0/m2/experimental/review_correspondence.hpp"
#include "a0/m2/experimental/review_session.hpp"
#include "a0/phase0/experimental/preview_back_buffer.hpp"
#include "a0/phase0/experimental/still_alignment_text.hpp"
#include "a0/phase0/experimental/fixed_composite_text.hpp"
#include "a0/phase0/experimental/fixed_composite_lens_text.hpp"
#include "a0/phase0/experimental/pair_review_registration.hpp"
#include "a0/phase0/experimental/live_registration_display.hpp"
#include "a0/phase0/experimental/fixed_composite_tool.hpp"
#include "a0/phase0/experimental/fixed_composite_tool_v2.hpp"
#include "a0/phase0/experimental/fixed_composite_cli_v3.hpp"
#if defined(A0_ENABLE_WPD_RECALIBRATION)
#include "a0/phase0/experimental/recalibration_cli.hpp"
#include "a0/m2/experimental/recalibration_grid_reading.hpp"
#endif
#include "a0/phase0/experimental/seam_crops_export.hpp"
#include "a0/phase0/experimental/still_review_launch.hpp"
#include "a0/m2/experimental/seam_crops.hpp"
#include "a0/m2/stitch_job_manifest.hpp"
#include <windowsx.h>
#include <commdlg.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <future>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <charconv>

namespace {
namespace review=a0::m2::experimental;
namespace fs=std::filesystem;
using Clock=std::chrono::steady_clock;
std::wstring Number(double value){
    char buffer[64]{};const auto parsed=std::to_chars(buffer,buffer+sizeof(buffer),value);
    if(parsed.ec!=std::errc{})throw std::invalid_argument("number formatting failed");return std::wstring(buffer,parsed.ptr);
}
struct Loaded {review::SavedStillReview record;a0::m2::render::BgrImage image;};
Loaded Load(const fs::path& path){auto record=review::LoadSavedStillReview(path);auto image=review::LoadStillReviewImage(record);return {std::move(record),std::move(image)};}
// A report whose mapping is fixed: the profile's (v7), or the profile's with that capture's registration (v8, v9). Its picture is
// the saved JPEG alone. There is nothing to place by hand, so the manual tools are off and the two originals are not decoded.
// This is the one place that decides it; anything specific to one version asks the record for that version itself.
bool UsesFixedMapping(const review::SavedStillReview& record){return record.fixed_composite_lens.has_value() || record.fixed_composite_registration.has_value();}
// The originals the manual tools place; a fixed-mapping report has none to decode. `decoded` counts the originals decoded (smoke output).
std::array<a0::m2::render::BgrImage,2> DecodeSources(const review::SavedStillReview& record,unsigned& decoded){
    if(UsesFixedMapping(record))return {};
    auto sources=review::LoadStillReviewSources(record);decoded=2;return sources;
}
// UTF-8 sentences with LF breaks, as the edit control wants them (CRLF).
std::wstring ControlText(std::string_view utf8){
    std::wstring text;for(const auto c:a0::phase0::experimental::WidenUtf8(utf8)){if(c==L'\n')text+=L'\r';text+=c;}return text;
}
// The sentences of a v8 or v9 report: the ones the development preview shows after the shot, made by the same function from the
// report's values (level, pose, gate, assessment, warnings). Nothing is worded here.
a0::phase0::experimental::RegistrationReviewLines RegistrationLines(const review::SavedFixedCompositeRegistration& record){
    review::StillReviewResult result;result.fixed_composite_registration=record;
    return a0::phase0::experimental::DescribeRegistrationReview(result);
}
std::string RegistrationGateSentence(const review::SavedFixedCompositeRegistration& record){return a0::phase0::experimental::RegistrationGateStateText(record.registration.gate);}
// v9: the amounts of a position that was set by hand, when the JPEG was made with it (the sentence the live state row says). Empty for
// every other report: no position given, a position of another condition, or one the JPEG did not use.
std::string HandSumSentence(const review::SavedFixedCompositeRegistration& record){
    const auto& capture=record.registration;
    if(!capture.confirmed_position || !capture.confirmed_check || !capture.confirmed_check->used)return {};
    const auto& position=*capture.confirmed_position;
    if(position.source!=review::ConfirmedPositionSource::manual || position.condition_sha256!=record.condition_sha256 || !position.manual_entered)return {};
    return a0::phase0::experimental::LiveHandSumText(position.manual_entered);
}
// v9: a position was set by hand for this condition and the JPEG was made at the condition's own position all the same (the cheap check
// refused the hand's position: level G4). The live view kept the hand's position, the JPEG does not have it.
bool HandPositionNotUsed(const review::SavedFixedCompositeRegistration& record){
    const auto& capture=record.registration;
    if(!capture.confirmed_position || !capture.confirmed_check || capture.confirmed_check->used)return false;
    const auto& position=*capture.confirmed_position;
    return position.source==review::ConfirmedPositionSource::manual && position.condition_sha256==record.condition_sha256 && !review::IsConditionPosition(position,record.base_pose);
}
// UTF-8 of a panel text, with the control's CRLF breaks as LF.
std::string PanelUtf8(const std::wstring& text){
    std::wstring lf;for(size_t i=0;i<text.size();++i){if(text[i]==L'\r' && i+1<text.size() && text[i+1]==L'\n')continue;lf+=text[i];}
    if(lf.empty())return {};
    const int length=WideCharToMultiByte(CP_UTF8,0,lf.data(),static_cast<int>(lf.size()),nullptr,0,nullptr,nullptr);
    if(length<=0)return {};
    std::string utf8(static_cast<size_t>(length),'\0');
    WideCharToMultiByte(CP_UTF8,0,lf.data(),static_cast<int>(lf.size()),utf8.data(),length,nullptr,nullptr);return utf8;
}
// The pixels of a rectangle of a device context as the display holds them (BGR, rows from the top, no padding): copied into a bitmap of the
// display's own format and read back with GetDIBits. Empty when any step fails.
std::vector<unsigned char> ReadBackBgr(HDC source,int x,int y,unsigned width,unsigned height){
    std::vector<unsigned char> bgr;
    if(!width || !height)return bgr;
    const HDC copy=CreateCompatibleDC(source);if(!copy)return bgr;
    const HBITMAP bitmap=CreateCompatibleBitmap(source,static_cast<int>(width),static_cast<int>(height));
    if(bitmap){
        const auto previous=SelectObject(copy,bitmap);
        const bool selected=previous && previous!=HGDI_ERROR;
        const bool copied=selected && BitBlt(copy,0,0,static_cast<int>(width),static_cast<int>(height),source,x,y,SRCCOPY)!=FALSE;
        if(selected)SelectObject(copy,previous);
        if(copied){
            BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=static_cast<LONG>(width);
            info.bmiHeader.biHeight=-static_cast<LONG>(height);info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
            std::vector<unsigned char> bgra(static_cast<size_t>(width)*height*4);
            if(GetDIBits(copy,bitmap,0,height,bgra.data(),&info,DIB_RGB_COLORS)==static_cast<int>(height)){
                bgr.resize(static_cast<size_t>(width)*height*3);
                for(size_t p=0;p<static_cast<size_t>(width)*height;++p)std::copy_n(bgra.data()+p*4,3,bgr.data()+p*3);
            }
        }
        DeleteObject(bitmap);
    }
    DeleteDC(copy);return bgr;
}
// The inspector's buttons in command order: button i is created with command id kFirstButtonId+i. To add a
// button, append its label here, place it in Inspector::Layout and handle its id in Inspector::Command; the
// button array, the WM_COMMAND range, the control-fit check and EnableChanges follow this list's size.
constexpr int kFirstButtonId=100;
constexpr std::array kButtonLabels{L"全体表示",L"100%（等倍）",L"200%",L"継ぎ目へ",L"Bを左へ 1px",L"Bを右へ 1px",L"Bを上へ 1px",L"Bを下へ 1px",L"調整値を戻す",L"再Merge・条件保存",L"保存JPEG",L"半透明 50%",L"差分",L"Aのみ",L"Bのみ",L"回転 −0.05°",L"回転 ＋0.05°",L"倍率 −0.01%",L"倍率 ＋0.01%",L"保存条件を読込",L"入力値をプレビュー反映",L"対応点を追加",L"直前の点を取消",L"点を全消去",L"候補を計算",L"候補を適用",L"次の点: 調整用",L"直前の点の用途変更",L"作業を保存",L"作業を読込",L"継ぎ目を表示",L"合成: 線形",L"推定値を入力欄へ",L"継ぎ目の上・中・下"};
// #418 stage 0: the button that shows the seam's top, middle and bottom (display only).
constexpr int kSeamCropsButton=33;
static_assert(kSeamCropsButton+1==static_cast<int>(kButtonLabels.size()),"the seam crops button is the last label");
constexpr const wchar_t* kSeamCropsOn=L"全体表示に戻る";
constexpr const wchar_t* kSeamCropsOff=L"継ぎ目の上・中・下";
constexpr const wchar_t* kSeamCropsOnStatus=L"継ぎ目の上・中・下を原寸（保存JPEGの1画素＝画面の1画素）で並べています。左から上・中・下。「継ぎ目を表示」で桃色の線を重ねます。";
constexpr const wchar_t* kSeamCropsNoColumnStatus=L"この保存結果には継ぎ目の列の記録がない（線形 feather の合成）ため、継ぎ目の上・中・下を並べられません。";
// The smallest outer size of the window of a registered report (v8, v9): its few buttons and its panel fit a narrow, tall screen.
constexpr int kRegisteredMinWidth=960,kRegisteredMinHeight=720;
struct Inspector {
    Loaded current;
    unsigned original_decodes{}; // the originals decoded for the manual tools (0 for a fixed-mapping report)
    // The decoded A/B of the manual tools. A fixed-mapping report (v7, v8, v9) has no manual tools, so none are decoded (#405 W4, #418).
    std::array<a0::m2::render::BgrImage,2> sources;
    // lens: v7 only. registration: v8 and v9. fixed_mapping: any of them (UsesFixedMapping). Wording and values of one version are read
    // only behind its own flag; a fixed_mapping branch holds what v7, v8 and v9 share.
    bool lens{},registration{},fixed_mapping{};unsigned lens_stage{};
    review::ReviewViewport viewport;
    std::array<HWND,kButtonLabels.size()> buttons{};
    std::array<HWND,4> edits{};
    HWND residual_text{};
    std::future<Loaded> save;
    std::future<review::SavedReviewSession> work_save;
    fs::path last_session_path;
    std::optional<review::ReviewSessionState> last_work_state;
    unsigned sessions_saved{},sessions_loaded{};
    bool resume_smoke{},resume_verified{};
    std::optional<review::ReviewSessionState> resume_expected;
    std::wstring status=L"画像をドラッグして移動できます。調整値は「再Merge・別保存」で反映します。";
    bool smoke{},closing{},failed{},dragging{};
    POINT drag{};
    unsigned smoke_stage{},saved{},pan_events{},verified_paints{};
    std::array<unsigned,3> zoom_paints{};
    std::array<unsigned,5> mode_paints{};
    unsigned conditions_loaded{},expected_rejections{};int mode{};bool expect_rejection{};
    Clock::time_point started=Clock::now();
    int displayed_x{},displayed_y{},draft_x{},draft_y{};
    double draft_degrees{},draft_scale{1};
    a0::m2::render::PairRenderParameters preview_parameters{};
    // Top of each line of text above the image area (Paint draws them, VerifyControlLayout checks them against the buttons) and of the
    // image area itself. A registered report has no manual tool, so its lines start right under its few buttons.
    int summary_top=218,help_top=242,point_help_top=266,image_top=294;
    std::vector<review::ReviewCorrespondence> points;
    std::optional<a0::m2::render::Point> pending_a;
    int pick_stage{};
    review::ReviewPointRole next_point_role{review::ReviewPointRole::fitting};
    std::optional<review::ReviewSimilarityProposal> proposal;
    std::array<double,4> proposal_basis{};
    unsigned point_picks{},point_proposals{},point_applications{},point_undos{},point_rejections{},marker_pixels{};
    unsigned point_role_changes{},unverified_displays{},layout_verified{};
    // #368: seam line over the saved JPEG (display only, off by default) and
    // the blend used by the next re-Merge (starts as the loaded report's).
    bool show_seam{};review::BlendMethod blend{review::BlendMethod::linear_feather};unsigned seam_pixels{};
    // #418 stage 0: the seam's top, middle and bottom at native size, side by side. Display only; it
    // cuts the saved JPEG (never the comparison preview) and changes no file.
    static constexpr unsigned crop_gap=8,crop_label=24;
    // open_seam_crops: the window was started to open on the crops (the first view only). opened_with_seam_crops: it did (a report without a seam
    // column cannot). first_paint: the view that was drawn first ("crops" or "whole").
    bool open_seam_crops{},opened_with_seam_crops{};std::string first_paint;
    std::wstring title; // the window's caption (WindowTitle)
    bool seam_crops{},crops_smoke{};std::optional<review::SeamCrops> crops;std::string crops_for;unsigned crops_cell_w{},crops_cell_h{};
    unsigned crop_stage{},crop_paints{},crop_pixel_failures{},crop_seam_pixels{};
    // #418 review: commands that act on the whole-image view return to it first; counted by the smoke.
    unsigned crop_returns{},crop_guarded{};
    // #418: what the smoke saw of a fixed-mapping report's window. The manual tools are every button but the views (0..3), the seam
    // line (30) and the crops (33), and the four fields: none enabled, each refused by the command, nothing started by the refusal.
    // `layout_failed` is a layout check that did not hold (a screen narrower than the buttons need). It fails the run exactly as
    // before, but the crops smoke goes on, so that its output tells "the report did not open" from "the window is too narrow".
    bool fixed_tools_checked{},layout_failed{},v7_text_shown{},registration_text_shown{};
    // The status lines of a registered report that the right-hand panel shows, the sentence of its confirmed position (v9) and that of the hand amounts.
    unsigned status_lines{},status_lines_shown{};bool confirmed_text_expected{},confirmed_text_shown{},hand_sum_expected{},hand_sum_shown{};
    unsigned manual_tool_count{},manual_tools_enabled{},manual_refusals{},manual_tools_visible{},buttons_visible{};
    // What the window shows of the manual tools, read from the controls themselves (any report): the manual buttons and the input fields that are
    // shown, the right edge of the shown buttons, and how many of the four input-field captions the last paint drew (none in a registered window).
    unsigned manual_buttons_shown{},edits_shown{},edit_labels_drawn{};int button_right_edge{};
    // What the smoke saw of the picture and the panel, for the test to judge against its own decode of the saved JPEG (#418): the SHA-256 of the
    // picture the window holds, the panel's text as the control shows it, and, per crop, where it was cut and the SHA-256 of the pixels read back
    // from the drawing surface after the crop was drawn (GetDIBits, every pixel) and of the crop itself.
    std::string picture_sha256,panel_utf8;
    struct CropReadback{unsigned left{},top{},width{},height{},seam_column{};std::string drawn_sha256,crop_sha256;};
    std::array<std::optional<CropReadback>,3> crop_readback;
    // A registered report's window measured at several outer widths (smoke of the seam crops): what the window did at each, for the test to
    // judge against the screen's work area and its own geometry.
    struct WidthStep{int outer_width{};RECT client{},window{},work{},panel{},crops{};unsigned crop_width{};bool controls_fit{},in_work_area{};std::array<std::optional<CropReadback>,3> readback;};
    std::vector<WidthStep> width_steps;
    // #382 smoke: checked before the stages below, whose counters restart after it.
    unsigned draft_stage{},draft_saved{},draft_rejections{};bool draft_verified{};fs::path draft_parent;
    review::StillAlignmentGeometry draft_parent_geometry{};std::optional<review::StillAlignmentGeometry> draft_estimate;
    // `launch` is what the window was started with (a0::phase0::experimental::StillReviewArgsOf): whether it is a test run, and which, is
    // what it says and never how many arguments there were.
    explicit Inspector(Loaded loaded,const a0::phase0::experimental::StillReviewArgs& launch):current(std::move(loaded)),
        sources(DecodeSources(current.record,original_decodes)),
        lens(current.record.fixed_composite_lens.has_value()),registration(current.record.fixed_composite_registration.has_value()),
        fixed_mapping(UsesFixedMapping(current.record)),smoke(launch.smoke!=a0::phase0::experimental::StillReviewSmoke::none){
        crops_smoke=launch.smoke==a0::phase0::experimental::StillReviewSmoke::crops;resume_smoke=launch.smoke==a0::phase0::experimental::StillReviewSmoke::resume;
        open_seam_crops=launch.open_seam_crops;
        viewport={current.image.width,current.image.height,1,1,0,current.image.width/2.0,current.image.height/2.0};
        displayed_x=current.record.translation_x;displayed_y=current.record.translation_y;
        blend=current.record.blend?review::BlendMethod::seam_cut:review::BlendMethod::linear_feather;
        if(registration){summary_top=56;help_top=80;point_help_top=104;image_top=136;}
        title=WindowTitle();
    }
    // A registered report's window says what it is (a saved JPEG that is looked at) and, when the JPEG did not use the hand's position, that
    // it did not; every other window keeps its title.
    std::wstring WindowTitle() const {
        if(!registration)return L"A0 保存画像の比較・位置/回転/倍率・再Merge（未校正）";
        return a0::phase0::experimental::RegisteredWindowTitle(current.record.pair_id,HandPositionNotUsed(*current.record.fixed_composite_registration));
    }
    void BlendLabels(){
        SetWindowTextW(buttons[30],show_seam?L"継ぎ目を隠す":L"継ぎ目を表示");
        SetWindowTextW(buttons[31],blend==review::BlendMethod::seam_cut?L"合成: 継ぎ目":L"合成: 線形");
    }
    // #415: the gain that matches B to A per channel (B, G, R), when the saved composite recorded it.
    std::wstring ColorText() const {
        const auto& b=current.record.blend;
        if(!b || b->color.mode!=review::ColorMatchMode::rgb_paper)return {};
        const auto& c=b->color;const auto fixed=[](double v){return a0::phase0::experimental::StillFixed(v,3);};
        std::wstring text=L"色の比 A/B（B・G・R。B 全体に掛ける）: ";
        if(c.global_measured)text+=fixed(c.global_gain[0])+L" / "+fixed(c.global_gain[1])+L" / "+fixed(c.global_gain[2])+L"（紙の画素 "+std::to_wstring(c.paper_cells)+L"）";
        else text+=L"測れませんでした（紙の画素が足りない、または白飛び）。色は合わせず、明るさの比だけで合わせています";
        return text+L"\r\n";
    }
    std::wstring BlendText() const {
        const auto& b=current.record.blend;
        if(registration){
            // The preview's sentences of a v8 or v9 report, then the saved blend's brightness ratio as v6 and v7 show it.
            const auto lines=RegistrationLines(*current.record.fixed_composite_registration);
            std::string text;for(const auto& line:lines.status)text+=line+"\n";
            if(const auto hand=HandSumSentence(*current.record.fixed_composite_registration);!hand.empty())text+=hand+"\n";
            text+="\n";for(const auto& line:lines.warnings)text+=line+"\n";
            return ControlText(text)+L"\r\n明るさの比 A/B: "+a0::phase0::experimental::StillFixed(b->ratio_minimum,3)+L"〜"+a0::phase0::experimental::StillFixed(b->ratio_maximum,3)+L"\r\n"+ColorText()+
                a0::phase0::experimental::kFixedMappingNoManualTools+L"\r\n\r\n";
        }
        if(lens)return a0::phase0::experimental::FixedCompositeLensDetails(current.record)+L"明るさの比 A/B: "+a0::phase0::experimental::StillFixed(b->ratio_minimum,3)+L"〜"+a0::phase0::experimental::StillFixed(b->ratio_maximum,3)+L"\r\n"+ColorText();const std::wstring next=std::wstring(L"次の再Merge: ")+(blend==review::BlendMethod::seam_cut?L"継ぎ目":L"線形")+L"\r\n\r\n";
        if(current.record.fixed_composite)return a0::phase0::experimental::FixedCompositeDetails(current.record)+L"明るさの比 A/B: "+a0::phase0::experimental::StillFixed(b->ratio_minimum,3)+L"〜"+a0::phase0::experimental::StillFixed(b->ratio_maximum,3)+L"\r\n"+ColorText()+next;
        if(!b)return L"合成（保存JPEG）: 線形 feather\r\n"+next;
        return L"合成（保存JPEG）: 継ぎ目で切替\r\n継ぎ目 x: "+std::to_wstring(b->summary.x_minimum)+L"〜"+std::to_wstring(b->summary.x_maximum)+L" px\r\n混ぜる幅: "+std::to_wstring(b->settings.width_pixels)+
            L" px\r\n明るさの比 A/B: "+a0::phase0::experimental::StillFixed(b->ratio_minimum,3)+L"〜"+a0::phase0::experimental::StillFixed(b->ratio_maximum,3)+L"\r\n"+next;
    }
    bool Busy() const {return save.valid() || work_save.valid();}
    // The first view of a window started to open on the crops: the same state the crops button gives, and nothing else turned on. A report
    // without a seam column opens on the whole image and says why.
    void OpenWithSeamCrops(){
        if(!review::SeamColumnAtRow(current.record,current.record.height/2)){status=kSeamCropsNoColumnStatus;return;}
        seam_crops=true;opened_with_seam_crops=true;SetWindowTextW(buttons[kSeamCropsButton],kSeamCropsOn);status=kSeamCropsOnStatus;
    }
    // The crops are a display of the saved JPEG only. Every other command works on the whole-image view
    // (zoom, comparison, point picking, re-Merge), so it first returns to that view; the crops never
    // stay on screen while the view under them is the one that takes the clicks.
    void LeaveSeamCrops(){
        if(!seam_crops)return;
        seam_crops=false;dragging=false;SetWindowTextW(buttons[kSeamCropsButton],kSeamCropsOff);
        status=L"全体表示に戻しました。";++crop_returns;
    }
    // What each smoke run must have seen by the time its window closes (one function per run).
    // The crops' own stages hold apart from the window layout, so that the output can say which of the two failed.
    bool CropsStagesPassed() const {return crop_stage==4 && crop_paints>=2 && !crop_pixel_failures && crop_seam_pixels && crop_returns==4 && crop_guarded==1 && FixedToolsPassed();}
    bool CropsSmokePassed() const {return CropsStagesPassed() && layout_verified;}
    // Every status line of the report is in the panel; the confirmed position's sentence and the hand amounts are there exactly when the report has them.
    bool RegistrationSentencesShown() const {return status_lines && status_lines_shown==status_lines && confirmed_text_shown==confirmed_text_expected && hand_sum_shown==hand_sum_expected;}
    // A fixed-mapping report: every manual tool off and refused, no original decoded, its own sentences shown and not another version's.
    bool FixedToolsPassed() const {
        if(!fixed_mapping)return true;
        return fixed_tools_checked && !original_decodes && manual_tool_count==manual_refusals && !manual_tools_enabled && !(registration && (v7_text_shown || !registration_text_shown || !RegistrationSentencesShown()));
    }
    bool LensSmokePassed() const {return lens_stage==2 && seam_pixels && layout_verified && FixedToolsPassed();}
    bool ResumeSmokePassed() const {return resume_verified && layout_verified;}
    bool ManualSmokePassed() const {
        return draft_verified && smoke_stage==11 && seam_pixels && current.record.blend && saved==1 && conditions_loaded==1 && zoom_paints[0]>=2 && zoom_paints[1]>=2 && zoom_paints[2]>=1 && pan_events && mode_paints[1] && mode_paints[2] && mode_paints[3] && mode_paints[4] && point_picks==4 && points.size()==3 && point_proposals==4 && point_applications==1 && point_undos==1 && point_rejections==1 && marker_pixels && point_role_changes==2 && unverified_displays==2 && layout_verified && sessions_saved==1 && sessions_loaded==1;
    }
    bool SmokePassed() const {
        if(failed)return false;
        if(!smoke)return true;
        return crops_smoke?CropsSmokePassed():fixed_mapping?LensSmokePassed():resume_smoke?ResumeSmokePassed():ManualSmokePassed();
    }
    void EnableChanges(bool enabled){
        if(fixed_mapping){ // only the seam line is a tool of a fixed-mapping report (v7, v8, v9)
            for(size_t i=4;i<buttons.size();++i)EnableWindow(buttons[i],FALSE);for(auto edit:edits)EnableWindow(edit,FALSE);
            EnableWindow(buttons[30],enabled);EnableWindow(buttons[kSeamCropsButton],TRUE);return;
        }
        for(size_t i=4;i<buttons.size();++i)EnableWindow(buttons[i],enabled);for(auto edit:edits)EnableWindow(edit,enabled);
        EnableWindow(buttons[32],enabled && review::EstimatedStillReviewGeometry(current.record));
        EnableWindow(buttons[kSeamCropsButton],TRUE); // display only: usable while a save runs
    }
    // The cells are the display area split in three; a crop is at most one cell, at native size.
    bool EnsureCrops(){
        const unsigned cell_w=viewport.view_width>2*crop_gap?(viewport.view_width-2*crop_gap)/3:0,cell_h=viewport.view_height>crop_label?viewport.view_height-crop_label:0;
        if(crops && crops_for==current.record.report_sha256 && crops_cell_w==cell_w && crops_cell_h==cell_h)return true;
        crops.reset();crops_for=current.record.report_sha256;crops_cell_w=cell_w;crops_cell_h=cell_h;
        if(!cell_w || !cell_h)return false;
        crops=review::ExtractSeamCrops(current.record,current.image,cell_w,cell_h);return crops.has_value();
    }
    // Every pixel of every crop is the saved JPEG's pixel at the crop's offset, and the centre is the recorded seam column.
    bool CropsMatchComposite(){
        if(!EnsureCrops())return false;
        for(const auto& c:crops->crop){
            if(c.left+c.center_index!=c.seam_column || c.left+c.image.width>current.image.width || c.top+c.image.height>current.image.height)return false;
            for(unsigned y=0;y<c.image.height;++y)
                if(!std::equal(c.image.bgr.begin()+static_cast<std::ptrdiff_t>(y)*c.image.width*3,c.image.bgr.begin()+static_cast<std::ptrdiff_t>(y+1)*c.image.width*3,
                    current.image.bgr.begin()+(static_cast<std::ptrdiff_t>(c.top+y)*current.image.width+c.left)*3))return false;
        }
        return true;
    }
    review::ReviewSessionState WorkState() const {
        return {current.record.report,current.record.report_sha256,draft_x,draft_y,draft_degrees,draft_scale,points,next_point_role};
    }
    bool MatchesWork(const review::ReviewSessionState& state) const {
        if(current.record.report!=state.review_report || current.record.report_sha256!=state.review_report_sha256 || draft_x!=state.x || draft_y!=state.y ||
            draft_degrees!=state.degrees || draft_scale!=state.scale || next_point_role!=state.next_point_role || points.size()!=state.points.size() || proposal)return false;
        for(size_t i=0;i<points.size();++i){const auto& a=points[i];const auto& b=state.points[i];
            if(a.camera_a.x!=b.camera_a.x || a.camera_a.y!=b.camera_a.y || a.camera_b.x!=b.camera_b.x || a.camera_b.y!=b.camera_b.y || a.role!=b.role)return false;
        }return true;
    }
    void StartWorkSave(HWND window){
        if(Busy() || closing)return;if(pick_stage)throw std::invalid_argument("finish or cancel the pending point before saving work");ReadDraft();
        const auto state=WorkState();const auto id=std::to_wstring(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count())+L"-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(sessions_saved);
        const auto destination=current.record.report.parent_path().parent_path()/(L"session-"+id);
        const auto deadline=Clock::now()+std::chrono::seconds(180);
        work_save=std::async(std::launch::async,[state,destination,deadline]{return review::WriteReviewSession(state,destination,deadline);});
        EnableChanges(false);status=L"対応点・用途・調整値を別の作業ファイルへ保存しています…";InvalidateRect(window,nullptr,FALSE);
    }
    void RestoreWork(HWND window,const review::SavedReviewSession& session){
        if(fixed_mapping)throw std::invalid_argument("a fixed-mapping report has no manual work to restore");
        const auto& b=session.review;
        if(!review::ReviewSessionBelongsToPair(session,current.record))throw std::invalid_argument("work belongs to another original pair");
        auto baseline=Load(b.report);if(baseline.record.report_sha256!=session.state.review_report_sha256)throw std::invalid_argument("work baseline changed");
        const auto& state=session.state;
        (void)review::SimilarityReviewGeometry(state.x,state.y,state.degrees,state.scale,b.source_width,b.source_height);
        review::ValidateReviewCorrespondences(state.points,b.source_width,b.source_height);
        current=std::move(baseline);displayed_x=current.record.translation_x;displayed_y=current.record.translation_y;
        EnableWindow(buttons[32],review::EstimatedStillReviewGeometry(current.record).has_value());
        points=state.points;next_point_role=state.next_point_role;proposal.reset();pending_a.reset();pick_stage=0;
        SetWindowTextW(edits[0],std::to_wstring(state.x).c_str());SetWindowTextW(edits[1],std::to_wstring(state.y).c_str());
        SetWindowTextW(edits[2],Number(state.degrees).c_str());SetWindowTextW(edits[3],Number(state.scale).c_str());
        const auto label=std::wstring(L"次の点: ")+RoleName(next_point_role)+L"用";SetWindowTextW(buttons[26],label.c_str());
        mode=1;ApplyView(window);last_session_path=session.file;++sessions_loaded;
        status=L"作業を復元しました。対応点の残差は再計算しています。未適用候補は「候補を計算」で作り直してください。";
    }
    void LoadWork(HWND window){
        fs::path path;
        if(smoke)path=last_session_path;
        else{
            std::wstring selected(32768,L'\0');const auto initial=current.record.report.parent_path().parent_path().wstring();OPENFILENAMEW dialog{};
            dialog.lStructSize=sizeof(dialog);dialog.hwndOwner=window;dialog.lpstrFilter=L"保存作業 (review-session.json)\0review-session.json\0\0";
            dialog.lpstrFile=selected.data();dialog.nMaxFile=static_cast<DWORD>(selected.size());dialog.lpstrInitialDir=initial.c_str();dialog.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
            if(!GetOpenFileNameW(&dialog)){if(CommDlgExtendedError())throw std::runtime_error("work selection failed");return;}path=selected.c_str();
        }
        RestoreWork(window,review::LoadReviewSession(path));
    }
    void ShowDraft(const review::StillAlignmentGeometry& g){
        SetWindowTextW(edits[0],std::to_wstring(g.x).c_str());SetWindowTextW(edits[1],std::to_wstring(g.y).c_str());
        SetWindowTextW(edits[2],Number(g.rotation_degrees).c_str());SetWindowTextW(edits[3],Number(g.scale).c_str());
    }
    void SetDraft(){
        const auto g=review::SavedStillReviewGeometry(current.record);ShowDraft(g);
        draft_x=g.x;draft_y=g.y;draft_degrees=g.rotation_degrees;draft_scale=g.scale;
        preview_parameters=review::SimilarityReviewGeometry(draft_x,draft_y,draft_degrees,draft_scale,current.record.source_width,current.record.source_height);
        proposal.reset();
    }
    static bool SameGeometry(const review::StillAlignmentGeometry& a,const review::StillAlignmentGeometry& b){
        return a.x==b.x && a.y==b.y && a.rotation_degrees==b.rotation_degrees && a.scale==b.scale;
    }
    // The fields start at the saved geometry (#382). An estimate the policy did
    // not apply enters them only through 「推定値を入力欄へ」, never on opening,
    // so a re-Merge that changes only the blend keeps the parent geometry.
    void InitialDraft(){
        if(registration){
            // The level and the gate, as the preview's status row says them (report values only).
            const auto& f=*current.record.fixed_composite_registration;
            status=a0::phase0::experimental::WidenUtf8(a0::phase0::experimental::GeometryLevelText(f.registration.level,a0::phase0::experimental::GeometryLevelSituationOf(f)))+L" / "+a0::phase0::experimental::WidenUtf8(RegistrationGateSentence(f));
            EnableChanges(true);return;
        }
        if(lens){status=a0::phase0::experimental::FixedCompositeLensLine(*current.record.fixed_composite_lens);EnableChanges(true);return;}
        SetDraft();const auto estimate=review::EstimatedStillReviewGeometry(current.record);EnableWindow(buttons[32],estimate.has_value());
        if(current.record.fixed_composite){status=a0::phase0::experimental::FixedCompositeLine(*current.record.fixed_composite);
            if(current.record.fixed_composite->scale.applied_scale!=1)status+=L" / "+a0::phase0::experimental::FixedScaleInputNote(current.record.fixed_composite->scale);return;}
        const auto& automatic=current.record.automatic;if(!automatic)return;
        status=a0::phase0::experimental::StillAlignmentLine(*automatic);
        if(estimate && !SameGeometry(*estimate,review::SavedStillReviewGeometry(current.record)))status+=L" 入力欄は保存JPEGの値です。推定値は「推定値を入力欄へ」で入れます。";
    }
    int Integer(HWND edit){
        wchar_t buffer[32]{};const int length=GetWindowTextLengthW(edit);
        if(length<=0 || length>=31)throw std::invalid_argument("invalid translation text");
        GetWindowTextW(edit,buffer,32);wchar_t* end{};const long value=wcstol(buffer,&end,10);
        if(end==buffer || *end || value<-32767 || value>32767)throw std::invalid_argument("invalid translation integer");return static_cast<int>(value);
    }
    double Decimal(HWND edit){
        wchar_t buffer[64]{};const int length=GetWindowTextLengthW(edit);if(length<=0 || length>=63)throw std::invalid_argument("invalid adjustment number");
        GetWindowTextW(edit,buffer,64);wchar_t* end{};const auto n=wcstod(buffer,&end);
        if(end==buffer || *end || !std::isfinite(n))throw std::invalid_argument("invalid adjustment number");return n;
    }
    void ReadDraft(){
        const int x=Integer(edits[0]),y=Integer(edits[1]);const auto degrees=Decimal(edits[2]),scale=Decimal(edits[3]);
        auto parameters=review::SimilarityReviewGeometry(x,y,degrees,scale,current.record.source_width,current.record.source_height);
        if(draft_x!=x || draft_y!=y || draft_degrees!=degrees || draft_scale!=scale)proposal.reset();
        draft_x=x;draft_y=y;draft_degrees=degrees;draft_scale=scale;preview_parameters=parameters;
        // Direct edit reads also occur while rejecting a stale proposal or
        // starting a save. Keep its displayed canvas in step with the matrix.
        if(mode){const auto plan=a0::m2::render::PlanPairCanvas(sources[0].width,sources[0].height,sources[1].width,sources[1].height,parameters);
            viewport.image_width=plan.output_width;viewport.image_height=plan.output_height;viewport.Constrain();}
        UpdateMeasurements();
    }
    std::array<double,4> DraftBasis() const {return {double(draft_x),double(draft_y),draft_degrees,draft_scale};}
    static const wchar_t* RoleName(review::ReviewPointRole role){return role==review::ReviewPointRole::fitting?L"調整":L"検証";}
    static std::wstring GroupMetrics(review::ReviewPointRole role,const review::ReviewResiduals& measured){
        std::wstring text=std::wstring(RoleName(role))+L"点: "+std::to_wstring(measured.points.size())+L"\r\n";
        if(measured.points.empty())return text+(role==review::ReviewPointRole::validation?L"未検証（検証点なし）\r\n":L"未指定\r\n");
        return text+L"RMS: "+Number(measured.rms)+L"\r\n最大: "+Number(measured.maximum)+L"\r\n";
    }
    void UpdateMeasurements(){
        if(!residual_text)return;
        if(fixed_mapping){SetWindowTextW(residual_text,BlendText().c_str());return;}
        const auto measured=review::MeasureReviewCorrespondences(points,preview_parameters,sources[0].width,sources[0].height);
        auto groups=[&](const auto& parameters){
            return GroupMetrics(review::ReviewPointRole::fitting,review::MeasureReviewCorrespondences(points,parameters,sources[0].width,sources[0].height,review::ReviewPointRole::fitting))+L"\r\n"+
                GroupMetrics(review::ReviewPointRole::validation,review::MeasureReviewCorrespondences(points,parameters,sources[0].width,sources[0].height,review::ReviewPointRole::validation));
        };
        std::wstring text=BlendText()+(current.record.automatic?a0::phase0::experimental::StillAlignmentDetails(*current.record.automatic)+L"\r\n":std::wstring())+L"調整値での残差（A原画像px）\r\n全点: "+std::to_wstring(points.size())+L" / 32\r\n\r\n"+groups(preview_parameters);
        if(proposal)text+=L"\r\n候補での残差（未適用）\r\n"+groups(proposal->parameters);
        text+=L"\r\n各点（現在の調整値）\r\n";
        for(size_t i=0;i<measured.points.size();++i){const auto& p=measured.points[i];text+=std::to_wstring(i+1)+L" ["+RoleName(points[i].role)+L"] dx="+Number(p.dx)+L"\r\n   dy="+Number(p.dy)+L"\r\n   距離="+Number(p.distance)+L"\r\n";}
        text+=L"\r\nBの変換位置 − Aの指定位置。\r\n緑がA、橙がBです。\r\nF=調整、V=検証。\r\n検証点は候補計算に使いません。\r\n図面全体の精度保証ではありません。\r\n点はこの画面内だけで保持します。";
        SetWindowTextW(residual_text,text.c_str());
    }
    void PickPoint(HWND window,int x,int y){
        // The pixel under the pointer is a whole-image pixel; while the crops are on screen it is not the pixel shown there.
        if(Busy() || closing || !pick_stage || seam_crops){if(seam_crops && pick_stage)++crop_guarded;return;}
        if(x<12 || y<image_top){++point_rejections;return;}
        const auto pixel=viewport.Pixel(static_cast<unsigned>(x-12),static_cast<unsigned>(y-image_top));
        const auto point=pixel?review::PickReviewSourcePoint({double((*pixel)[0]),double((*pixel)[1])},preview_parameters,sources[0].width,sources[0].height,pick_stage==2):std::nullopt;
        if(!point){++point_rejections;status=L"画像のある範囲を選んでください。黒い余白や格子部分は指定できません。";InvalidateRect(window,nullptr,FALSE);return;}
        if(pick_stage==1){
            pending_a=*point;pick_stage=2;mode=4;ApplyView(window);status=L"次にB画像で同じ箇所をクリックしてください。拡大や移動もできます。";
        }else{
            auto next=points;next.push_back({*pending_a,*point,next_point_role});
            review::ValidateReviewCorrespondences(next,sources[0].width,sources[0].height);
            points=std::move(next);pending_a.reset();pick_stage=0;proposal.reset();++point_picks;mode=1;ApplyView(window);
            for(auto edit:edits)EnableWindow(edit,TRUE);
            status=std::wstring(RoleName(next_point_role))+L"点を追加しました。調整点と、候補計算に使わない検証点を離れた箇所に指定してください。";
        }
        InvalidateRect(window,nullptr,FALSE);
    }
    void PointCommand(HWND window,int id){
        if(id==121){
            if(points.size()>=32)throw std::invalid_argument("point limit reached");
            ReadDraft();proposal.reset();pending_a.reset();pick_stage=1;mode=3;ApplyView(window);
            for(auto edit:edits)EnableWindow(edit,FALSE);
            status=std::wstring(RoleName(next_point_role))+L"点: A画像で目印をクリック → B画像で同じ目印をクリック。選択中の移動は右ドラッグです。";
        }else if(id==122 || id==123){
            proposal.reset();if(pick_stage){pending_a.reset();pick_stage=0;}
            else if(id==122 && !points.empty()){points.pop_back();++point_undos;}
            if(id==123)points.clear();status=L"対応点を取り消しました。画像と調整値は変更していません。";
            for(auto edit:edits)EnableWindow(edit,TRUE);UpdateMeasurements();
        }else if(id==124){
            if(pick_stage)throw std::invalid_argument("finish or cancel the pending point first");
            ReadDraft();auto next=review::ProposeReviewSimilarity(points,sources[0].width,sources[0].height);
            const auto before=review::MeasureReviewCorrespondences(points,preview_parameters,sources[0].width,sources[0].height,review::ReviewPointRole::fitting);
            const auto after=review::MeasureReviewCorrespondences(points,next.parameters,sources[0].width,sources[0].height,review::ReviewPointRole::fitting);
            const auto validation=review::MeasureReviewCorrespondences(points,next.parameters,sources[0].width,sources[0].height,review::ReviewPointRole::validation);
            proposal=next;proposal_basis=DraftBasis();++point_proposals;
            std::cout<<"point_proposal=1 fit_count="<<after.points.size()<<" before_fit_rms="<<before.rms<<" after_fit_rms="<<after.rms<<" after_fit_max="<<after.maximum<<" validation_count="<<validation.points.size();
            if(validation.points.empty())std::cout<<" validation_status=unverified";else std::cout<<" validation_rms="<<validation.rms<<" validation_max="<<validation.maximum;
            std::cout<<" automatically_applied=0\n"<<std::flush;
            status=L"候補: X="+std::to_wstring(next.x)+L" Y="+std::to_wstring(next.y)+L" 回転="+Number(next.degrees)+L"° 倍率="+Number(next.scale)+
                L"。右欄に調整点と検証点の残差を分けて比較しています。確認後「候補を適用」。精度の合格判定ではありません。";
        }else if(id==125){
            ReadDraft();if(!proposal || proposal_basis!=DraftBasis())throw std::invalid_argument("no current point proposal");
            const auto next=*proposal;
            SetWindowTextW(edits[0],std::to_wstring(next.x).c_str());SetWindowTextW(edits[1],std::to_wstring(next.y).c_str());
            SetWindowTextW(edits[2],Number(next.degrees).c_str());SetWindowTextW(edits[3],Number(next.scale).c_str());
            mode=1;ApplyView(window);proposal.reset();++point_applications;
            status=L"対応点の候補をプレビューへ適用しました。画像で確認し、必要なら手動調整してから「再Merge・条件保存」。点の記録はこの画面内のみです。";
        }else if(id==126 || id==127){
            if(pick_stage)throw std::invalid_argument("cancel or finish the pending point before changing its role");
            if(id==126){
                next_point_role=next_point_role==review::ReviewPointRole::fitting?review::ReviewPointRole::validation:review::ReviewPointRole::fitting;
                const auto label=std::wstring(L"次の点: ")+RoleName(next_point_role)+L"用";SetWindowTextW(buttons[26],label.c_str());
                status=std::wstring(L"次に追加する点は")+RoleName(next_point_role)+L"用です。検証用の点は候補の計算から除外します。";
            }else{
                if(points.empty())throw std::invalid_argument("no completed point to change");
                auto& role=points.back().role;role=role==review::ReviewPointRole::fitting?review::ReviewPointRole::validation:review::ReviewPointRole::fitting;
                proposal.reset();++point_role_changes;status=std::wstring(L"直前の点を")+RoleName(role)+L"用に変更しました。候補は再計算してください。";
            }
        }
        UpdateMeasurements();
        InvalidateRect(window,nullptr,FALSE);
    }
    void ApplyView(HWND window){
        if(mode){ReadDraft();const auto plan=a0::m2::render::PlanPairCanvas(sources[0].width,sources[0].height,sources[1].width,sources[1].height,preview_parameters);
            viewport.image_width=plan.output_width;viewport.image_height=plan.output_height;
        }else{viewport.image_width=current.image.width;viewport.image_height=current.image.height;}
        viewport.Constrain();InvalidateRect(window,nullptr,FALSE);
        UpdateMeasurements();
    }
    void LoadConditions(HWND window){
        fs::path path;
        if(smoke)path=current.record.report;
        else{
            std::wstring selected(32768,L'\0');OPENFILENAMEW dialog{};dialog.lStructSize=sizeof(dialog);dialog.hwndOwner=window;
            dialog.lpstrFilter=L"確認用レポート (uncalibrated-review.json)\0uncalibrated-review.json\0\0";
            dialog.lpstrFile=selected.data();dialog.nMaxFile=static_cast<DWORD>(selected.size());dialog.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
            if(!GetOpenFileNameW(&dialog)){if(CommDlgExtendedError())throw std::runtime_error("condition file selection failed");return;}
            path=selected.c_str();
        }
        const auto condition=review::LoadSavedStillReview(path);const auto& r=current.record;
        if(condition.pair_id!=r.pair_id || condition.camera_a_original!=r.camera_a_original || condition.camera_b_original!=r.camera_b_original ||
            condition.camera_a_sha256!=r.camera_a_sha256 || condition.camera_b_sha256!=r.camera_b_sha256 || condition.source_width!=r.source_width || condition.source_height!=r.source_height ||
            condition.geometry.orientation!=r.geometry.orientation)
            throw std::invalid_argument("conditions belong to another original pair or mounting");
        // The condition's saved geometry, never its estimate (#382).
        ShowDraft(review::SavedStillReviewGeometry(condition));
        blend=condition.blend?review::BlendMethod::seam_cut:review::BlendMethod::linear_feather;BlendLabels();
        mode=1;ApplyView(window);++conditions_loaded;status=L"同じ原画像組の保存条件を読み込みました。調整プレビューに反映しています。";
    }
    // A registered report (v8, v9) has no manual tool: only the views, the seam line and the crops are shown, in one row, with the
    // text lines under them. The display area takes the width of the window and the panel sits under it, so that nothing is placed
    // by a fixed x beyond the window's own width.
    static constexpr int kRegisteredPanelHeight=240,kRegisteredStatusHeight=95;
    bool IsManualToolButton(size_t i) const {return i>=4 && i!=30 && i!=static_cast<size_t>(kSeamCropsButton);}
    void HideManualTools(){
        for(size_t i=0;i<buttons.size();++i)if(IsManualToolButton(i))ShowWindow(buttons[i],SW_HIDE);
        for(const auto edit:edits)ShowWindow(edit,SW_HIDE);
    }
    void LayoutRegistered(const RECT& r){
        for(int i=0;i<4;++i)MoveWindow(buttons[static_cast<size_t>(i)],12+i*130,12,120,30,TRUE);
        MoveWindow(buttons[30],535,12,130,30,TRUE);
        MoveWindow(buttons[kSeamCropsButton],675,12,170,30,TRUE);
        viewport.view_width=static_cast<unsigned>(std::max(1L,r.right-24));
        viewport.view_height=static_cast<unsigned>(std::max(1L,r.bottom-kRegisteredStatusHeight-kRegisteredPanelHeight-8-image_top));viewport.Constrain();
        if(residual_text)MoveWindow(residual_text,12,image_top+static_cast<int>(viewport.view_height)+8,std::max(1,static_cast<int>(r.right)-24),kRegisteredPanelHeight,TRUE);
    }
    void Layout(HWND window){
        RECT r{};GetClientRect(window,&r);
        if(registration){LayoutRegistered(r);return;}
        for(int i=0;i<4;++i)if(buttons[i])MoveWindow(buttons[i],12+i*130,12,120,30,TRUE);
        for(int i=4;i<8;++i)if(buttons[i])MoveWindow(buttons[i],12+(i-4)*130,52,120,30,TRUE);
        for(int i=0;i<2;++i)if(edits[i])MoveWindow(edits[i],620+i*170,92,100,28,TRUE);
        for(int i=2;i<4;++i)if(edits[i])MoveWindow(edits[i],620+(i-2)*170,132,100,28,TRUE);
        for(int i=4;i<8;++i)if(buttons[i])MoveWindow(buttons[i],12+(i-4)*130,92,120,30,TRUE);
        for(int i=10;i<15;++i)if(buttons[i])MoveWindow(buttons[i],12+(i-10)*140,52,130,30,TRUE);
        for(int i=15;i<19;++i)if(buttons[i])MoveWindow(buttons[i],12+(i-15)*130,132,120,30,TRUE);
        if(buttons[19])MoveWindow(buttons[19],1030,12,150,30,TRUE);
        if(buttons[20])MoveWindow(buttons[20],920,132,255,30,TRUE);
        if(buttons[28])MoveWindow(buttons[28],730,52,210,30,TRUE);
        if(buttons[29])MoveWindow(buttons[29],965,52,210,30,TRUE);
        for(int i=21;i<28;++i)if(buttons[i])MoveWindow(buttons[i],12+(i-21)*168,172,160,30,TRUE);
        if(buttons[30])MoveWindow(buttons[30],905,92,130,30,TRUE);
        if(buttons[31])MoveWindow(buttons[31],1045,92,135,30,TRUE);
        if(buttons[8])MoveWindow(buttons[8],535,12,125,30,TRUE);
        if(buttons[32])MoveWindow(buttons[32],670,12,155,30,TRUE);
        if(buttons[9])MoveWindow(buttons[9],835,12,185,30,TRUE);
        // Below the summary and the help line (which run long), right of the point help line; the control-fit check measures all three.
        if(buttons[kSeamCropsButton])MoveWindow(buttons[kSeamCropsButton],1010,point_help_top-6,170,30,TRUE);
        viewport.view_width=static_cast<unsigned>(std::max(1L,r.right-350));
        viewport.view_height=static_cast<unsigned>(std::max(1L,r.bottom-(image_top+95)));viewport.Constrain();
        if(residual_text)MoveWindow(residual_text,r.right-326,image_top,314,viewport.view_height,TRUE);
    }
    // Whether every shown button holds its text and lies in the window, no text line runs under a button or out of the window, and (a
    // registered report) the panel lies in the window and clear of the display area. A hidden control (WS_VISIBLE off) is not checked.
    bool ControlsFit(HWND window){
        RECT client{};GetClientRect(window,&client);bool valid=true;
        std::array<RECT,kButtonLabels.size()> placed{};
        for(size_t i=0;i<buttons.size();++i){
            if(!(GetWindowLongPtrW(buttons[i],GWL_STYLE)&WS_VISIBLE))continue;
            RECT bounds{},inner{};GetWindowRect(buttons[i],&bounds);MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&bounds),2);GetClientRect(buttons[i],&inner);placed[i]=bounds;
            wchar_t text[256]{};const int length=GetWindowTextW(buttons[i],text,static_cast<int>(std::size(text)));
            const auto dc=GetDC(buttons[i]);const auto font=reinterpret_cast<HFONT>(SendMessageW(buttons[i],WM_GETFONT,0,0));
            const auto previous=SelectObject(dc,font?font:GetStockObject(SYSTEM_FONT));SIZE extent{};
            const bool measured=GetTextExtentPoint32W(dc,text,length,&extent)!=FALSE;SelectObject(dc,previous);ReleaseDC(buttons[i],dc);
            if(!measured || extent.cx+12>inner.right || bounds.left<0 || bounds.top<0 || bounds.right>client.right || bounds.bottom>client.bottom){
                valid=false;std::cout<<"button_layout_failure="<<i<<" text_width="<<extent.cx<<" button_width="<<inner.right<<'\n';
            }
        }
        // The text lines above the image are drawn at the window's default font; none of their longest forms may run under a button.
        // The summary is measured both as the saved JPEG and as the adjustment preview (the longer prefix).
        const auto dc=GetDC(window);
        const std::array<std::pair<std::wstring,int>,6> lines{{{SummaryText(0),summary_top},{SummaryText(1),summary_top},{HelpText(),help_top},
            {PointHelpText(0),point_help_top},{PointHelpText(1),point_help_top},{PointHelpText(2),point_help_top}}};
        for(const auto& [text,top]:lines){
            SIZE extent{};
            if(!GetTextExtentPoint32W(dc,text.c_str(),static_cast<int>(text.size()),&extent)){valid=false;continue;}
            const RECT drawn{12,top,12+extent.cx,top+extent.cy};
            if(drawn.right>client.right)valid=false;
            for(size_t i=0;i<placed.size();++i){
                RECT overlap{};
                if(IntersectRect(&overlap,&drawn,&placed[i])){valid=false;std::cout<<"text_overlap_failure=button"<<i<<" line_top="<<top<<" text_right="<<drawn.right<<" button_left="<<placed[i].left<<'\n';}
            }
        }
        ReleaseDC(window,dc);
        if(registration && residual_text){
            RECT panel{};GetWindowRect(residual_text,&panel);MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&panel),2);
            const RECT area{12,image_top,12+static_cast<LONG>(viewport.view_width),image_top+static_cast<LONG>(viewport.view_height)};
            RECT overlap{};
            if(panel.left<0 || panel.top<0 || panel.right>client.right || panel.bottom>client.bottom || IntersectRect(&overlap,&panel,&area)){
                valid=false;std::cout<<"panel_layout_failure=1\n";
            }
        }
        return valid;
    }
    void ObserveTools(HWND window){
        const auto shown=[](HWND control){return (GetWindowLongPtrW(control,GWL_STYLE)&WS_VISIBLE)!=0;};
        manual_buttons_shown=edits_shown=0;button_right_edge=0;
        for(size_t i=0;i<buttons.size();++i){
            if(!shown(buttons[i]))continue;
            if(IsManualToolButton(i))++manual_buttons_shown;
            RECT bounds{};GetWindowRect(buttons[i],&bounds);MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&bounds),2);
            button_right_edge=std::max<int>(button_right_edge,bounds.right);
        }
        for(const auto edit:edits)if(shown(edit))++edits_shown;
    }
    void VerifyControlLayout(HWND window){
        ObserveTools(window);
        if(ControlsFit(window))++layout_verified;else if(crops_smoke)layout_failed=true;else failed=true;
    }
    // The window at its smallest width, at one more, and at the width it was made with, the crops on screen: each time the controls are
    // checked, the three crops are drawn and read back, and the rectangles are kept (smoke only).
    void MeasureWidthSteps(HWND window){
        RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
        RECT made{};GetWindowRect(window,&made);const int made_width=made.right-made.left,height=made.bottom-made.top;
        for(const int width:{kRegisteredMinWidth,1000,made_width}){
            SetWindowPos(window,nullptr,work.left,work.top,width,height,SWP_NOZORDER|SWP_NOACTIVATE);
            crop_readback={};InvalidateRect(window,nullptr,FALSE);UpdateWindow(window);
            WidthStep step;step.outer_width=width;step.work=work;GetWindowRect(window,&step.window);GetClientRect(window,&step.client);
            GetWindowRect(residual_text,&step.panel);MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&step.panel),2);
            step.controls_fit=ControlsFit(window);
            step.in_work_area=step.window.left>=work.left && step.window.top>=work.top && step.window.right<=work.right && step.window.bottom<=work.bottom;
            step.crop_width=crops_cell_w;
            // The area the three crops take, from the crops as they were cut (a crop is the odd width nearest its cell, so it can be a column wider).
            step.crops={12,image_top,12,image_top};
            if(crops)for(size_t i=0;i<3;++i){
                const auto& c=crops->crop[i];
                step.crops.right=std::max<LONG>(step.crops.right,12+static_cast<LONG>(i*(crops_cell_w+crop_gap)+c.image.width));
                step.crops.bottom=std::max<LONG>(step.crops.bottom,image_top+static_cast<LONG>(crop_label+c.image.height));
            }
            step.readback=crop_readback;width_steps.push_back(step);
        }
    }
    void StartSave(HWND window){
        if(Busy() || closing)return;ReadDraft();
        if(pick_stage)throw std::invalid_argument("finish or cancel the pending point first");
        const auto& r=current.record;
        const auto id=std::to_wstring(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count())+L"-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(saved);
        const auto destination=r.report.parent_path().parent_path()/(L"revision-"+id);
        review::StillReviewRequest request{r.camera_a_original,r.camera_b_original,destination,r.camera_a_sha256,r.camera_b_sha256,r.pair_id,r.geometry,Clock::now()+std::chrono::seconds(180),review::StillReviewRequest::ManualRevision{draft_x,draft_y,r.report,r.report_sha256,draft_degrees,draft_scale}};
        request.blend=blend;
        save=std::async(std::launch::async,[request]{auto result=review::WriteUncalibratedStillReview(request);return Load(result.report);});
        EnableChanges(false);
        status=L"保存済みのA/B原画像から再Mergeしています。以前の結果は保持します…";
        std::cout<<"ui_restitch_requested=1 x="<<draft_x<<" y="<<draft_y<<" rotation="<<draft_degrees<<" scale="<<draft_scale<<" blend="<<review::BlendMethodCode(blend)<<" shutter_operations=0\n"<<std::flush;
        InvalidateRect(window,nullptr,FALSE);
    }
    void Advance(HWND window){
        if(save.valid() && save.wait_for(std::chrono::seconds(0))==std::future_status::ready){
            try{
                auto next=save.get();current=std::move(next);++saved;
                displayed_x=current.record.translation_x;displayed_y=current.record.translation_y;
                mode=0;viewport.image_width=current.image.width;viewport.image_height=current.image.height;viewport.Constrain();SetDraft();
                UpdateMeasurements();
                status=L"別保存しました。表示中: "+current.record.jpeg.wstring();
                std::wcout<<L"saved_review_report="<<current.record.report.wstring()<<std::endl;
                std::cout<<"revision_saved=1 width="<<current.record.width<<" height="<<current.record.height<<" product_quality_accepted=0\n"<<std::flush;
            }catch(const std::exception&){status=L"再Mergeに失敗しました。表示中の結果と元画像は保持しています。自動再実行はしません。";if(smoke)failed=true;}
            EnableChanges(!closing);
            InvalidateRect(window,nullptr,FALSE);
        }
        if(work_save.valid() && work_save.wait_for(std::chrono::seconds(0))==std::future_status::ready){
            try{
                auto session=work_save.get();last_session_path=session.file;last_work_state=std::move(session.state);++sessions_saved;
                status=L"作業を別保存しました。再開用ファイル: "+last_session_path.wstring();
                std::wcout<<L"saved_work_session="<<last_session_path.wstring()<<std::endl;
                std::cout<<"work_session_saved=1 point_count="<<last_work_state->points.size()<<" jpeg_writes=0 camera_operations=0\n"<<std::flush;
            }catch(const std::exception&){status=L"作業を保存できませんでした。現在の画面と以前のファイルは保持しています。";if(smoke)failed=true;}
            EnableChanges(!closing);InvalidateRect(window,nullptr,FALSE);
        }
        if(closing && !Busy()){DestroyWindow(window);return;}
        if(!smoke)return;
        auto click=[&](int index){SendMessageW(window,WM_COMMAND,MAKEWPARAM(kFirstButtonId+index,BN_CLICKED),reinterpret_cast<LPARAM>(buttons[static_cast<size_t>(index)]));};
        if(Clock::now()-started>std::chrono::seconds(210) || failed){failed=true;SendMessageW(window,WM_CLOSE,0,0);return;}
        if(fixed_mapping && !fixed_tools_checked){
            // #418: the window of a fixed-mapping report. The manual tools are off and each is refused by its command; the
            // sentences are the report's own (v8, v9) and not another version's. Nothing is started by the refusals.
            if(opened_with_seam_crops?!crop_paints:!zoom_paints[0])return;
            fixed_tools_checked=true;
            if(open_seam_crops)std::cout<<"opened_with_seam_crops="<<opened_with_seam_crops<<" first_paint="<<first_paint<<'\n'<<std::flush;
            const auto is_manual=[](size_t i){return i>=4 && i!=30 && i!=static_cast<size_t>(kSeamCropsButton);};
            const auto shown=[](HWND control){return (GetWindowLongPtrW(control,GWL_STYLE)&WS_VISIBLE)!=0;};
            for(size_t i=0;i<buttons.size();++i){
                if(shown(buttons[i]))++buttons_visible;
                if(is_manual(i)){++manual_tool_count;if(IsWindowEnabled(buttons[i]))++manual_tools_enabled;if(shown(buttons[i]))++manual_tools_visible;}
            }
            for(const auto edit:edits){if(IsWindowEnabled(edit))++manual_tools_enabled;if(shown(edit))++manual_tools_visible;}
            for(size_t i=0;i<buttons.size();++i)if(is_manual(i)){
                const auto count=expected_rejections;expect_rejection=true;click(static_cast<int>(i));expect_rejection=false;
                if(expected_rejections==count+1)++manual_refusals;
            }
            // A window that opened on the crops was taken back to the whole image by the first refusal (every command but the crops' own
            // returns first); that is not one of the returns the crops stages count.
            if(opened_with_seam_crops)crop_returns=0;
            if(mode || pick_stage || pending_a || proposal || !points.empty() || saved || sessions_saved || Busy() || seam_crops)failed=true;
            picture_sha256=a0::m2::experimental::FixedCompositeBytesSha256(current.image.bgr);
            if(registration){
                wchar_t metrics[16384]{};GetWindowTextW(residual_text,metrics,static_cast<int>(std::size(metrics)));
                const std::wstring panel=metrics,summary=SummaryText(0);
                panel_utf8=PanelUtf8(panel);
                // The sentences of the v7 report are about its scale correction and its turned originals; v8 and v9 have neither.
                v7_text_shown=panel.find(L"倍率の補正")!=std::wstring::npos || summary.find(L"倍率の補正")!=std::wstring::npos || summary.find(L"A/Bを回して")!=std::wstring::npos;
                const auto& f=*current.record.fixed_composite_registration;
                registration_text_shown=panel.find(a0::phase0::experimental::WidenUtf8(RegistrationGateSentence(f)))!=std::wstring::npos;
                const auto in_panel=[&](const std::string& sentence){return panel.find(a0::phase0::experimental::WidenUtf8(sentence))!=std::wstring::npos;};
                for(const auto& line:RegistrationLines(f).status){++status_lines;if(in_panel(line))++status_lines_shown;}
                const auto confirmed=a0::phase0::experimental::ConfirmedPositionText(f),hand=HandSumSentence(f);
                confirmed_text_expected=!confirmed.empty();confirmed_text_shown=confirmed_text_expected && in_panel(confirmed);
                hand_sum_expected=!hand.empty();hand_sum_shown=hand_sum_expected && in_panel(hand);
            }
            std::cout<<"fixed_mapping_window=1 registration="<<registration<<" original_decodes="<<original_decodes<<" manual_tools="<<manual_tool_count<<" manual_tools_enabled="<<manual_tools_enabled
                <<" manual_tools_refused="<<manual_refusals<<" v7_text_shown="<<v7_text_shown<<" registration_text_shown="<<registration_text_shown
                <<" status_lines="<<status_lines<<" status_lines_shown="<<status_lines_shown<<" confirmed_position_text_expected="<<confirmed_text_expected<<" confirmed_position_text_shown="<<confirmed_text_shown
                <<" hand_sum_expected="<<hand_sum_expected<<" hand_sum_shown="<<hand_sum_shown
                <<" manual_tools_visible="<<manual_tools_visible<<" buttons_visible="<<buttons_visible
                <<" image_width="<<current.image.width<<" image_height="<<current.image.height<<" image_sha256="<<picture_sha256<<'\n';
            // The panel as the control holds it, one output line per line of the panel, UTF-8, so that a test can compare the sentences themselves.
            if(registration){
                for(size_t at=0;at<=panel_utf8.size();){
                    const auto end=panel_utf8.find('\n',at);
                    std::cout<<"panel_line="<<panel_utf8.substr(at,end==std::string::npos?std::string::npos:end-at)<<'\n';
                    if(end==std::string::npos)break;at=end+1;
                }
            }
            std::cout<<std::flush;
            if(!FixedToolsPassed())failed=true;
            return;
        }
        if(crops_smoke){
            // #418 stage 0: off at the start; on shows the three crops (their pixels are compared in Paint and in full here);
            // the seam line is drawn over them; off returns to the whole image.
            if(crop_stage==0 && (seam_crops?crop_paints:zoom_paints[0])){
                if(seam_crops && !opened_with_seam_crops)failed=true;
                ++crop_stage;if(!seam_crops)click(kSeamCropsButton);if(!seam_crops)failed=true;
            }else if(crop_stage==1 && crop_paints){
                if(!CropsMatchComposite())failed=true;
                if(registration)MeasureWidthSteps(window);
                ++crop_stage;if(!show_seam)click(30);
            }else if(crop_stage==2 && crop_seam_pixels){
                ++crop_stage;
                // Review H1: a command on the whole-image view (picking a point, zoom, a comparison, the jump to the seam)
                // returns to that view first, so the next click is a click on the view that is shown.
                const auto label_is=[&](const wchar_t* expected){wchar_t text[64]{};GetWindowTextW(buttons[kSeamCropsButton],text,static_cast<int>(std::size(text)));return std::wstring(text)==expected;};
                // A fixed-mapping report has no point picking or comparison to start from the crops; its commands on the whole-image
                // view are the four views (whole, 100%, 200%, the seam).
                const std::vector<int> ids=fixed_mapping?std::vector<int>{1,2,3,0}:std::vector<int>{21,1,12,3};
                for(const int id:ids){
                    if(!seam_crops)click(kSeamCropsButton);
                    if(!seam_crops || !label_is(kSeamCropsOn))failed=true;
                    const auto returns=crop_returns;click(id);
                    if(seam_crops || !label_is(kSeamCropsOff) || crop_returns!=returns+1)failed=true;
                    if(id==21){
                        const auto rejections=point_rejections;
                        SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(12+viewport.view_width/2,image_top+viewport.view_height/2));
                        // The click reached the whole-image view's picking: it started the pair, or was refused for lying off the image.
                        if(pick_stage!=2 && point_rejections!=rejections+1)failed=true;
                        click(22);if(pick_stage || pending_a)failed=true;
                    }
                }
                if(!fixed_mapping)click(10);
                click(0);
                // The guard behind it: with the crops on and a point pending (not reachable by the commands), a click records nothing.
                {const auto guarded=crop_guarded;const auto count=points.size();
                    seam_crops=true;pick_stage=1;
                    SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(12+viewport.view_width/2,image_top+viewport.view_height/2));
                    if(crop_guarded!=guarded+1 || pick_stage!=1 || pending_a || points.size()!=count)failed=true;
                    seam_crops=false;pick_stage=0;}
                click(kSeamCropsButton);if(!seam_crops)failed=true;
                click(kSeamCropsButton);if(seam_crops)failed=true;zoom_paints={};
            }else if(crop_stage==3 && zoom_paints[0]){++crop_stage;SendMessageW(window,WM_CLOSE,0,0);}
            return;
        }
        if(fixed_mapping){
            // A fixed-mapping report shows its saved JPEG and the seam line (v7 also the scale notes); nothing else is a tool.
            if(lens_stage==0 && zoom_paints[0]){
                wchar_t metrics[16384]{};GetWindowTextW(residual_text,metrics,static_cast<int>(std::size(metrics)));
                if(lens && std::wstring(metrics).find(L"倍率の補正")==std::wstring::npos)failed=true;
                ++lens_stage;click(30);
            }else if(lens_stage==1 && seam_pixels){++lens_stage;SendMessageW(window,WM_CLOSE,0,0);}
            return;
        }
        if(resume_smoke){
            if(mode_paints[1] && (points.empty() || marker_pixels) && verified_paints){
                const auto fitting=review::MeasureReviewCorrespondences(points,preview_parameters,sources[0].width,sources[0].height,review::ReviewPointRole::fitting);
                const auto validation=review::MeasureReviewCorrespondences(points,preview_parameters,sources[0].width,sources[0].height,review::ReviewPointRole::validation);
                // Check the explicitly selected file, not coordinates from a
                // historical fixture. Empty and validation-only work is valid.
                if(resume_expected){
                    const auto& expected=*resume_expected;
                    const auto parameters=review::SimilarityReviewGeometry(expected.x,expected.y,expected.degrees,expected.scale,sources[0].width,sources[0].height);
                    const auto expected_fitting=review::MeasureReviewCorrespondences(expected.points,parameters,sources[0].width,sources[0].height,review::ReviewPointRole::fitting);
                    const auto expected_validation=review::MeasureReviewCorrespondences(expected.points,parameters,sources[0].width,sources[0].height,review::ReviewPointRole::validation);
                    const auto same=[](const auto& actual,const auto& wanted){return actual.points.size()==wanted.points.size() &&
                        std::abs(actual.rms-wanted.rms)<1e-8 && std::abs(actual.maximum-wanted.maximum)<1e-8;};
                    resume_verified=MatchesWork(expected) && same(fitting,expected_fitting) && same(validation,expected_validation) &&
                        !pending_a && pick_stage==0 && sessions_loaded==1 && !saved && !sessions_saved;
                }
                if(!resume_verified)failed=true;std::cout<<"resume_verified="<<resume_verified<<" fitting_count="<<fitting.points.size()<<" validation_count="<<validation.points.size()<<" validation_rms="<<validation.rms<<" automatically_fitted=0\n"<<std::flush;
                SendMessageW(window,WM_CLOSE,0,0);
            }return;
        }
        // #382: the fields open at the saved geometry, a blend-only re-Merge keeps
        // the parent geometry, and only the explicit button enters the estimate.
        // The saved work returns to the opened parent between the re-Merges.
        if(draft_stage<4){
            const auto draft_is=[&](const review::StillAlignmentGeometry& g){ReadDraft();return SameGeometry({draft_x,draft_y,draft_degrees,draft_scale},g);};
            const auto button_matches=[&]{return (IsWindowEnabled(buttons[32])!=FALSE)==review::EstimatedStillReviewGeometry(current.record).has_value();};
            const auto child_is=[&](const review::StillAlignmentGeometry& g){const auto& c=current.record;
                return c.manual_revision && c.manual_revision->parent_report==draft_parent && SameGeometry(review::SavedStillReviewGeometry(c),g) && draft_is(g);};
            if(draft_stage==0 && zoom_paints[0]){
                ++draft_stage;draft_parent=current.record.report;draft_parent_geometry=review::SavedStillReviewGeometry(current.record);
                draft_estimate=review::EstimatedStillReviewGeometry(current.record);
                if(!draft_is(draft_parent_geometry) || !button_matches() || mode)failed=true;
                click(28);
            }else if(draft_stage==1 && sessions_saved){
                ++draft_stage;const auto before=blend;click(31);if(blend==before)failed=true;click(9); // blend only
            }else if(draft_stage==2 && saved==1){
                ++draft_stage;
                if(!child_is(draft_parent_geometry) || IsWindowEnabled(buttons[32]))failed=true;
                std::cout<<"blend_only_child_kept_parent_geometry="<<!failed<<" x="<<draft_parent_geometry.x<<" y="<<draft_parent_geometry.y<<" rotation="<<draft_parent_geometry.rotation_degrees<<" scale="<<draft_parent_geometry.scale<<'\n'<<std::flush;
                click(29);
                if(current.record.report!=draft_parent || !draft_is(draft_parent_geometry) || !button_matches())failed=true;
                if(draft_estimate){
                    click(32);if(!draft_is(*draft_estimate) || status.rfind(L"推定値を入れました（未保存）",0)!=0 || mode!=1)failed=true;click(9);
                }else{
                    const auto count=expected_rejections;expect_rejection=true;click(32);expect_rejection=false;if(expected_rejections!=count+1)failed=true;
                }
            }else if(draft_stage==3 && (!draft_estimate || saved==2)){
                ++draft_stage;
                if(draft_estimate && !child_is(*draft_estimate))failed=true;
                draft_verified=!failed;draft_saved=saved;draft_rejections=expected_rejections;
                std::cout<<"estimate_available="<<draft_estimate.has_value()<<" estimate_child_manual="<<(draft_estimate && draft_verified)<<" draft_verified="<<draft_verified<<'\n'<<std::flush;
                click(29);click(10);if(current.record.report!=draft_parent || mode || !draft_is(draft_parent_geometry))failed=true;
                // The stages below start from the opened parent with fresh counts.
                saved=0;sessions_saved=0;sessions_loaded=0;expected_rejections=0;zoom_paints={};mode_paints={};verified_paints=0;
            }
            return;
        }
        if(smoke_stage==0 && zoom_paints[0]){
            wchar_t initial_metrics[16384]{};GetWindowTextW(residual_text,initial_metrics,static_cast<int>(std::size(initial_metrics)));
            if(std::wstring(initial_metrics).find(L"検証点: 0\r\n未検証")==std::wstring::npos)failed=true;else ++unverified_displays;
            SetWindowTextW(edits[2],L"nan");expect_rejection=true;click(20);expect_rejection=false;
            if(mode!=0 || expected_rejections!=1)failed=true;
            SetDraft();++smoke_stage;click(1);
        }
        else if(smoke_stage==1 && zoom_paints[1]){
            ++smoke_stage;SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(300,300));
            SendMessageW(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(340,325));SendMessageW(window,WM_LBUTTONUP,0,MAKELPARAM(340,325));
        }else if(smoke_stage==2 && pan_events && zoom_paints[1]>=2){++smoke_stage;click(2);}
        else if(smoke_stage==3 && zoom_paints[2]){++smoke_stage;click(3);click(11);click(5);click(6);click(16);click(18);}
        else if(smoke_stage==4 && mode_paints[1]){++smoke_stage;click(12);}
        else if(smoke_stage==5 && mode_paints[2]){++smoke_stage;click(13);}
        else if(smoke_stage==6 && mode_paints[3]){++smoke_stage;click(14);}
        else if(smoke_stage==7 && mode_paints[4]){
            auto rejected=[&](int button){const auto count=expected_rejections;expect_rejection=true;click(button);expect_rejection=false;if(expected_rejections!=count+1)failed=true;};
            click(23);rejected(24); // no points cannot produce a candidate
            click(21);SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(2,image_top+10));
            if(pick_stage!=1 || point_rejections!=1)failed=true;rejected(26);
            if(next_point_role!=review::ReviewPointRole::fitting || pick_stage!=1)failed=true;click(22);
            // The explicit smoke uses known displaced display coordinates to
            // exercise picking and fitting. They are not optical observations.
            viewport.zoom=1;viewport.center_x=(sources[0].width+draft_x)/2.0;viewport.center_y=viewport.image_height/2.0;viewport.Constrain();
            auto pair=[&](int dx,int dy,int shift_x=2,int shift_y=-1){
                click(21);const auto ox=viewport.view_width/2+dx,oy=viewport.view_height/2+dy;
                SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(12+ox,image_top+oy));
                if(pick_stage!=2)failed=true;
                SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(12+ox+shift_x,image_top+oy+shift_y));
                if(pick_stage)failed=true;
            };
            pair(-80,-100);rejected(24);pair(80,0);const auto first_basis=DraftBasis();click(24);
            if(!proposal || DraftBasis()!=first_basis)failed=true;
            wchar_t no_check_metrics[16384]{};GetWindowTextW(residual_text,no_check_metrics,static_cast<int>(std::size(no_check_metrics)));
            const std::wstring no_check=no_check_metrics;const auto first=no_check.find(L"検証点: 0\r\n未検証");
            if(first==std::wstring::npos || no_check.find(L"検証点: 0\r\n未検証",first+1)==std::wstring::npos)failed=true;else ++unverified_displays;
            click(26);pair(-80,100,5,3);click(22);pair(-80,100,5,3);rejected(25); // adding a validation point invalidates the old candidate
            const auto basis=DraftBasis();click(24);
            if(!proposal || DraftBasis()!=basis)failed=true; // calculating is read-only
            click(27);rejected(25);click(27);click(24); // changing an existing role also invalidates its candidate
            SetWindowTextW(edits[0],std::to_wstring(static_cast<int>(basis[0])+1).c_str());
            rejected(25);UpdateWindow(window); // direct input must leave a renderable viewport
            wchar_t measurement[16384]{};GetWindowTextW(residual_text,measurement,static_cast<int>(std::size(measurement)));
            if(std::wstring(measurement).find(L"RMS: 3.162")==std::wstring::npos)failed=true; // known sqrt(3^2+1^2), not the old sqrt(2^2+1^2)
            click(24);const auto expected=*proposal;click(25);
            if(draft_x!=expected.x || draft_y!=expected.y || draft_degrees!=expected.degrees || draft_scale!=expected.scale || proposal)failed=true;
            if(expected.x!=static_cast<int>(basis[0])-2 || expected.y!=static_cast<int>(basis[1])+1 || std::abs(expected.degrees-basis[2])>1e-9 || std::abs(expected.scale-basis[3])>1e-12)failed=true;
            const auto fitted=review::MeasureReviewCorrespondences(points,preview_parameters,sources[0].width,sources[0].height,review::ReviewPointRole::fitting);
            const auto checked=review::MeasureReviewCorrespondences(points,preview_parameters,sources[0].width,sources[0].height,review::ReviewPointRole::validation);
            if(fitted.points.size()!=2 || fitted.rms>1e-8 || checked.points.size()!=1 || std::abs(checked.rms-5)>1e-8 || std::abs(checked.maximum-5)>1e-8)failed=true;
            GetWindowTextW(residual_text,measurement,static_cast<int>(std::size(measurement)));
            if(std::wstring(measurement).find(L"検証点: 1")==std::wstring::npos || std::wstring(measurement).find(L"3 [検証]")==std::wstring::npos)failed=true;
            std::cout<<"validation_excluded_from_fit=1 fitting_rms="<<fitted.rms<<" validation_rms="<<checked.rms<<" validation_max="<<checked.maximum<<'\n'<<std::flush;
            ++smoke_stage;click(28);click(28); // work save does not create another JPEG
        }
        else if(smoke_stage==8 && sessions_saved){
            ++smoke_stage;
            const auto changed=WorkState();const auto valid_path=last_session_path;last_session_path=current.record.report;
            const auto rejects=expected_rejections;expect_rejection=true;click(29);expect_rejection=false;
            if(expected_rejections!=rejects+1 || !MatchesWork(changed))failed=true; // failed load preserves all current work
            last_session_path=valid_path;click(23);click(26);click(15);click(29);
            if(!last_work_state || !MatchesWork(*last_work_state) || sessions_loaded!=1)failed=true;
            if(blend!=review::BlendMethod::seam_cut)click(31);
            click(9);click(9);
        }
        else if(smoke_stage==9 && saved){++smoke_stage;if(!current.record.blend)failed=true;click(30);click(15);click(19);
            if(draft_x!=current.record.translation_x || draft_y!=current.record.translation_y || draft_degrees!=current.record.rotation_degrees || draft_scale!=current.record.scale)failed=true;
            click(10);click(0);
        }
        else if(smoke_stage==10 && zoom_paints[0]>=2 && mode_paints[0]>=2 && verified_paints>=9 && seam_pixels){++smoke_stage;SendMessageW(window,WM_CLOSE,0,0);}
    }
    // The three lines of text above the image area. `view_mode` is the comparison mode (0 = the saved JPEG).
    std::wstring SummaryText(int view_mode) const {
        const auto degrees=view_mode?draft_degrees:current.record.rotation_degrees,scale=view_mode?draft_scale:current.record.scale;
        const auto size=std::to_wstring(viewport.image_width)+L" × "+std::to_wstring(viewport.image_height)+L" px";
        std::wstring summary;
        if(registration)summary=L"保存JPEG（校正の写像） / "+size+L"  / "+a0::phase0::experimental::WidenUtf8(a0::phase0::experimental::GeometryLevelName(current.record.fixed_composite_registration->registration.level.level));
        else if(lens)summary=L"保存JPEG（校正の写像） / "+size+L"  / 倍率の補正 ×"+a0::phase0::experimental::StillFixed(current.record.fixed_composite_lens->scale.applied_scale,5);
        else summary=std::wstring(view_mode?L"調整プレビュー（未保存） / ":L"保存JPEG / ")+size+L"  / B位置="+std::to_wstring(view_mode?draft_x:displayed_x)+L", "+std::to_wstring(view_mode?draft_y:displayed_y)+L"  回転="+std::to_wstring(degrees)+L"° 倍率="+std::to_wstring(scale*100)+L"%";
        // v8 and v9 keep the originals in their saved orientation (the profile's mapping turns them); v1 to v7 turn them before drawing.
        if(current.record.geometry.orientation==review::MountOrientation::rotated_180)summary+=registration?L"  取付: 180°回転":L"  取付: 180°回転（A/Bを回して表示・合成）";
        else summary+=L"  取付: 通常";
        return summary;
    }
    std::wstring HelpText() const {
        if(registration)return a0::phase0::experimental::kRegisteredHelpLine;
        return L"未校正・操作検証用 / 回転・倍率で周辺を切り取ります。差分は重なり部分のみ。比較不可の範囲は格子表示。";
    }
    std::wstring PointHelpText(int stage) const {
        if(registration)return a0::phase0::experimental::kRegisteredSecondHelpLine;
        return stage==1?std::wstring(RoleName(next_point_role))+L"点: Aの目印を左クリック。移動は右ドラッグ。":stage==2?std::wstring(RoleName(next_point_role))+L"点: Bで同じ目印を左クリック。移動は右ドラッグ。":L"F=調整点、V=検証点（候補計算から除外）。2組以上の調整点に加え、離れた場所に検証点を指定してください。";
    }
    void Paint(HWND window,HDC target){
        RECT r{};GetClientRect(window,&r);a0::phase0::experimental::PreviewBackBuffer frame(target,r.right,r.bottom);
        const auto dc=frame.DrawingContext();if(!dc)return;
        FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(240,240,240));
        // The captions of the input fields. A registered window has no input field and its three crops use this row, so it draws none.
        edit_labels_drawn=0;
        if(!registration){
            const auto caption=[&](int x,int y,const wchar_t* text){if(TextOutW(dc,x,y,text,6))++edit_labels_drawn;};
            caption(550,98,L"X (px)");caption(735,98,L"Y (px)");caption(550,138,L"回転 (度)");caption(735,138,L"倍率 (倍)");
        }
        const auto summary=SummaryText(mode),help=HelpText(),point_help=PointHelpText(pick_stage);
        TextOutW(dc,12,summary_top,summary.c_str(),static_cast<int>(summary.size()));
        TextOutW(dc,12,help_top,help.c_str(),static_cast<int>(help.size()));
        TextOutW(dc,12,point_help_top,point_help.c_str(),static_cast<int>(point_help.size()));
        if(first_paint.empty() && r.right>350 && r.bottom>image_top+95)first_paint=seam_crops?"crops":"whole";
        if(r.right>350 && r.bottom>image_top+95 && seam_crops)PaintSeamCrops(dc);
        else if(r.right>350 && r.bottom>image_top+95){
            auto pixels=mode?review::CompareReviewBgra(sources[0],sources[1],preview_parameters,viewport,static_cast<review::ReviewComparison>(mode-1)):review::ReviewViewportBgra(current.image,viewport);
            BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=viewport.view_width;
            info.bmiHeader.biHeight=-static_cast<LONG>(viewport.view_height);info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
            const int drawn=StretchDIBits(dc,12,image_top,viewport.view_width,viewport.view_height,0,0,viewport.view_width,viewport.view_height,pixels.data(),&info,DIB_RGB_COLORS,SRCCOPY);
            // Compare a real GDI pixel with the source projection, including in
            // smoke mode. This checks the display path, not merely WM_PAINT.
            const auto x=viewport.view_width/2,y=viewport.view_height/2;const auto index=(static_cast<size_t>(y)*viewport.view_width+x)*4;
            const bool pixel_ok=GetPixel(dc,12+x,image_top+y)==RGB(pixels[index+2],pixels[index+1],pixels[index]);
            if(!mode && show_seam && current.record.blend)PaintSeam(dc);
            if(drawn>0 && pixel_ok && frame.Present(target)){++zoom_paints[viewport.zoom==0?0:viewport.zoom==1?1:2];++mode_paints[mode];++verified_paints;}
            if(mode){
                const auto plan=a0::m2::render::PlanPairCanvas(sources[0].width,sources[0].height,sources[1].width,sources[1].height,preview_parameters);
                const auto origin=viewport.Origin();const auto display_scale=viewport.Scale();const int state=SaveDC(dc);
                IntersectClipRect(dc,12,image_top,12+viewport.view_width,image_top+viewport.view_height);SelectObject(dc,GetStockObject(DC_PEN));
                auto marker=[&](a0::m2::render::Point p,bool b,size_t index){
                    if(b)p=a0::m2::render::Transform(preview_parameters.camera_b_to_camera_a,p);
                    const auto px=p.x-plan.origin_x-preview_parameters.crop.left,py=p.y-plan.origin_y-preview_parameters.crop.top;
                    if(px<0 || py<0 || px>=viewport.image_width || py>=viewport.image_height)return;
                    const auto sx=12+origin.x+(px+.5)*display_scale,sy=image_top+origin.y+(py+.5)*display_scale;
                    if(sx<6 || sx>24+viewport.view_width || sy<image_top-6 || sy>image_top+viewport.view_height+12)return;
                    const int mx=static_cast<int>(std::lround(sx)),my=static_cast<int>(std::lround(sy));
                    const auto color=b?RGB(255,165,0):RGB(0,255,96);SetDCPenColor(dc,color);SetTextColor(dc,color);
                    MoveToEx(dc,mx-6,my,nullptr);LineTo(dc,mx+7,my);MoveToEx(dc,mx,my-6,nullptr);LineTo(dc,mx,my+7);
                    if(mx>=12 && mx<12+static_cast<int>(viewport.view_width) && my>=image_top && my<image_top+static_cast<int>(viewport.view_height) && GetPixel(dc,mx,my)==color)++marker_pixels;
                    const auto role=index<points.size()?points[index].role:next_point_role;
                    const auto label=std::wstring(role==review::ReviewPointRole::fitting?L"F":L"V")+std::to_wstring(index+1)+(b?L"B":L"A");TextOutW(dc,mx+7,my+3,label.c_str(),static_cast<int>(label.size()));
                };
                for(size_t i=0;i<points.size();++i){if(mode!=4)marker(points[i].camera_a,false,i);if(mode!=3)marker(points[i].camera_b,true,i);}
                if(pending_a)marker(*pending_a,false,points.size());RestoreDC(dc,state);SetTextColor(dc,RGB(240,240,240));
            }
        }
        RECT status_rect{12,r.bottom-80,r.right-12,r.bottom-8};DrawTextW(dc,status.c_str(),-1,&status_rect,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
        (void)frame.Present(target);
    }
    // #418 stage 0. Left to right: top, middle, bottom. Each crop is drawn pixel for pixel
    // (one saved-JPEG pixel = one display pixel) in its cell, below a label with its rows and
    // the seam column at its centre. The corner and centre pixels are read back from the DC.
    void PaintSeamCrops(HDC dc){
        const int left=12,top=image_top;
        if(!EnsureCrops()){
            const std::wstring text=L"継ぎ目の列が記録されていない、または窓が小さいため、継ぎ目の上・中・下を並べられません。";
            TextOutW(dc,left,top,text.c_str(),static_cast<int>(text.size()));return;
        }
        static const wchar_t* const names[3]={L"上",L"中",L"下"};
        for(size_t i=0;i<3;++i){
            const auto& c=crops->crop[i];const int x=left+static_cast<int>(i*(crops_cell_w+crop_gap)),y=top+static_cast<int>(crop_label);
            const auto label=std::wstring(names[i])+L" 行 "+std::to_wstring(c.top)+L"〜"+std::to_wstring(c.top+c.image.height-1)+L" / 中央の列 "+std::to_wstring(c.seam_column);
            TextOutW(dc,x,top+2,label.c_str(),static_cast<int>(label.size()));
            std::vector<std::uint8_t> bgra(static_cast<size_t>(c.image.width)*c.image.height*4,255);
            for(size_t p=0;p<static_cast<size_t>(c.image.width)*c.image.height;++p)std::copy_n(c.image.bgr.data()+p*3,3,bgra.data()+p*4);
            BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=c.image.width;
            info.bmiHeader.biHeight=-static_cast<LONG>(c.image.height);info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
            const int drawn=StretchDIBits(dc,x,y,c.image.width,c.image.height,0,0,c.image.width,c.image.height,bgra.data(),&info,DIB_RGB_COLORS,SRCCOPY);
            bool pixels_ok=drawn>0;
            for(const auto& at:{std::array<unsigned,2>{0,0},std::array<unsigned,2>{c.image.width-1,c.image.height-1},std::array<unsigned,2>{c.center_index,c.image.height/2}}){
                const auto* bgr=c.image.bgr.data()+(static_cast<size_t>(at[1])*c.image.width+at[0])*3;
                pixels_ok=pixels_ok && GetPixel(dc,x+static_cast<int>(at[0]),y+static_cast<int>(at[1]))==RGB(bgr[2],bgr[1],bgr[0]);
            }
            if(pixels_ok)++crop_paints;else ++crop_pixel_failures;
            if(smoke && drawn>0){
                // Every pixel of the crop's rectangle, read back before the seam line is drawn over it.
                const auto drawn_pixels=ReadBackBgr(dc,x,y,c.image.width,c.image.height);
                crop_readback[i]=CropReadback{c.left,c.top,c.image.width,c.image.height,c.seam_column,
                    drawn_pixels.empty()?std::string():a0::m2::experimental::FixedCompositeBytesSha256(drawn_pixels),a0::m2::experimental::FixedCompositeBytesSha256(c.image.bgr)};
            }
            if(!show_seam)continue;
            // The recorded seam of each row, relative to the crop (one column for a fixed composite).
            std::vector<POINT> line;
            for(unsigned row=0;row<c.image.height;++row){
                const auto seam=review::SeamColumnAtRow(current.record,c.top+row);if(!seam)continue;
                const auto at=static_cast<long long>(*seam)-static_cast<long long>(c.left);if(at<0 || at>=c.image.width)continue;
                line.push_back({static_cast<LONG>(x+at),static_cast<LONG>(y+row)});
            }
            if(line.empty())continue;
            if(line.size()==1)line.push_back({line[0].x,line[0].y+1});
            const auto color=RGB(255,0,255);const int state=SaveDC(dc);
            IntersectClipRect(dc,x,y,x+static_cast<int>(c.image.width),y+static_cast<int>(c.image.height));SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,color);
            Polyline(dc,line.data(),static_cast<int>(line.size()));
            const auto probe=line[line.size()/2];if(GetPixel(dc,probe.x,probe.y)==color)++crop_seam_pixels;
            RestoreDC(dc,state);
        }
    }
    // Saved JPEG pixel (x,y) center at 12+origin+(x+0.5)*scale, as the markers.
    void PaintSeam(HDC dc){
        const auto& seam=current.record.blend->seam_x;const auto origin=viewport.Origin();const auto scale=viewport.Scale();
        const auto first=static_cast<long long>(std::max(0.0,std::floor(-origin.y/scale))),last=std::min<long long>(static_cast<long long>(seam.size()),static_cast<long long>(std::ceil((viewport.view_height-origin.y)/scale))+1);
        if(first>=last)return;const auto step=std::max<long long>(1,static_cast<long long>(1/scale));
        std::vector<POINT> line;
        for(auto y=first;y<last;y+=step)line.push_back({static_cast<LONG>(std::lround(12+origin.x+(seam[static_cast<size_t>(y)]+.5)*scale)),static_cast<LONG>(std::lround(image_top+origin.y+(y+.5)*scale))});
        if(line.size()==1)line.push_back({line[0].x,line[0].y+1});
        const auto color=RGB(255,0,255);const int state=SaveDC(dc);
        IntersectClipRect(dc,12,image_top,12+viewport.view_width,image_top+viewport.view_height);SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,color);
        Polyline(dc,line.data(),static_cast<int>(line.size()));
        const auto probe=line[line.size()/2];
        if(probe.x>=12 && probe.x<12+static_cast<LONG>(viewport.view_width) && probe.y>=image_top && probe.y<image_top+static_cast<LONG>(viewport.view_height) && GetPixel(dc,probe.x,probe.y)==color)++seam_pixels;
        RestoreDC(dc,state);
    }
    void Command(HWND window,int id){
        // Only the seam line, the next re-Merge's blend and the crops button itself are meaningful over the crops.
        if(id!=130 && id!=131 && id!=kFirstButtonId+kSeamCropsButton)LeaveSeamCrops();
        if(id>=100 && id<=103){
            if(id<103)viewport.zoom=id==100?0:id==101?1:2;
            else if(current.record.blend && !mode){
                // A seam-cut result: its seam at the middle row.
                const auto& seam=current.record.blend->seam_x;viewport.center_x=seam[seam.size()/2]+0.5;viewport.center_y=current.record.height/2.0;
            }else{
                // Center on the midpoint of the saved overlap for seam review.
                viewport.center_x=(current.record.source_width+current.record.translation_x)/2.0;
                viewport.center_y=current.record.height/2.0;
            }
            viewport.Constrain();InvalidateRect(window,nullptr,FALSE);return;
        }
        if(id==130){
            show_seam=!show_seam;BlendLabels();
            status=!show_seam?L"継ぎ目の線を隠しました。":!current.record.blend?L"この保存結果は線形 feather の合成で、継ぎ目の線はありません。":mode?L"継ぎ目の線は「保存JPEG」の表示に重ねます。":L"保存JPEGの継ぎ目を桃色の線で表示しています（確認用）。";
            InvalidateRect(window,nullptr,FALSE);return;
        }
        if(id==kFirstButtonId+kSeamCropsButton){
            // Display only (#418 stage 0), so it needs neither a free inspector nor a loaded condition.
            if(pick_stage){status=L"対応点の指定中は切り替えられません。指定を終えるか取り消してください。";InvalidateRect(window,nullptr,FALSE);return;}
            if(!seam_crops && !review::SeamColumnAtRow(current.record,current.record.height/2)){
                status=kSeamCropsNoColumnStatus;InvalidateRect(window,nullptr,FALSE);return;
            }
            seam_crops=!seam_crops;dragging=false;SetWindowTextW(buttons[kSeamCropsButton],seam_crops?kSeamCropsOn:kSeamCropsOff);
            status=seam_crops?kSeamCropsOnStatus:L"全体表示に戻しました。";
            InvalidateRect(window,nullptr,FALSE);return;
        }
        // A fixed-mapping report has nothing to place by hand: every other command is refused, whoever sends it.
        if(fixed_mapping)throw std::invalid_argument("a fixed-mapping report has no manual tool");
        if(Busy() || closing)return;
        if(id==128 || id==129){if(pick_stage)throw std::invalid_argument("finish or cancel the pending point");if(id==128)StartWorkSave(window);else LoadWork(window);return;}
        if(id>=121 && id<=127){PointCommand(window,id);return;}
        if(pick_stage)throw std::invalid_argument("finish or cancel the pending correspondence");
        if(id>=110 && id<=114){const int previous=mode;mode=id-110;try{ApplyView(window);}catch(...){mode=previous;throw;}return;}
        if(id==119){LoadConditions(window);return;}
        if(id==131){
            blend=blend==review::BlendMethod::seam_cut?review::BlendMethod::linear_feather:review::BlendMethod::seam_cut;BlendLabels();UpdateMeasurements();
            status=blend==review::BlendMethod::seam_cut?L"次の再Mergeは継ぎ目で切り替えて合成し、継ぎ目に沿って明るさを合わせます。":L"次の再Mergeは従来の線形 feather で合成します。";
            InvalidateRect(window,nullptr,FALSE);return;
        }
        if(id==120){const auto previous=mode;mode=1;try{ApplyView(window);}catch(...){mode=previous;throw;}status=L"入力した条件を半透明プレビューに反映しました。保存は別操作です。";return;}
        if(id>=115 && id<=118){ReadDraft();double degrees=draft_degrees,scale=draft_scale;
            if(id==115)degrees-=0.05;if(id==116)degrees+=0.05;if(id==117)scale-=0.0001;if(id==118)scale+=0.0001;
            (void)review::SimilarityReviewGeometry(draft_x,draft_y,degrees,scale,current.record.source_width,current.record.source_height);
            SetWindowTextW(edits[2],Number(degrees).c_str());SetWindowTextW(edits[3],Number(scale).c_str());
            if(!mode)mode=1;ApplyView(window);status=L"回転・倍率を調整しました。再Merge・別保存で記録します。";return;
        }
        if(id>=104 && id<=107){
            ReadDraft();int x=draft_x,y=draft_y;
            if(id==104)--x;if(id==105)++x;if(id==106)--y;if(id==107)++y;
            (void)review::SimilarityReviewGeometry(x,y,draft_degrees,draft_scale,current.record.source_width,current.record.source_height);
            SetWindowTextW(edits[0],std::to_wstring(x).c_str());SetWindowTextW(edits[1],std::to_wstring(y).c_str());
            status=L"調整値を変更しました。「再Merge・別保存」で画像に反映します。";InvalidateRect(window,nullptr,FALSE);
            if(mode)ApplyView(window);
        }else if(id==108){SetDraft();ApplyView(window);status=L"調整値を表示中の画像に戻しました。";InvalidateRect(window,nullptr,FALSE);}
        else if(id==132){
            const auto estimate=review::EstimatedStillReviewGeometry(current.record);if(!estimate)throw std::invalid_argument("report has no usable estimate");
            ShowDraft(*estimate);const auto previous=mode;if(!mode)mode=1;try{ApplyView(window);}catch(...){mode=previous;throw;}
            status=L"推定値を入れました（未保存）。調整プレビューで確かめ、記録するなら「再Merge・条件保存」。";InvalidateRect(window,nullptr,FALSE);
        }
        else if(id==109)StartSave(window);
    }
};
LRESULT CALLBACK WindowProc(HWND window,UINT message,WPARAM w,LPARAM l){
    auto* app=reinterpret_cast<Inspector*>(GetWindowLongPtrW(window,GWLP_USERDATA));
    if(message==WM_NCCREATE){app=static_cast<Inspector*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(app));}
    if(!app)return DefWindowProcW(window,message,w,l);
    try{switch(message){
    case WM_GETMINMAXINFO:reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize=app->registration?POINT{kRegisteredMinWidth,kRegisteredMinHeight}:POINT{1240,720};return 0;
    case WM_SIZE:app->Layout(window);InvalidateRect(window,nullptr,FALSE);return 0;
    case WM_DPICHANGED:{const auto* suggested=reinterpret_cast<RECT*>(l);SetWindowPos(window,nullptr,suggested->left,suggested->top,suggested->right-suggested->left,suggested->bottom-suggested->top,SWP_NOZORDER|SWP_NOACTIVATE);return 0;}
    case WM_COMMAND:
        {const int index=static_cast<int>(LOWORD(w))-kFirstButtonId;
        if(index>=0 && index<static_cast<int>(app->buttons.size()) && HIWORD(w)==BN_CLICKED && reinterpret_cast<HWND>(l)==app->buttons[static_cast<size_t>(index)])app->Command(window,LOWORD(w));return 0;}
    case WM_TIMER:app->Advance(window);return 0;
    case WM_LBUTTONDOWN:
        if(app->pick_stage){app->PickPoint(window,GET_X_LPARAM(l),GET_Y_LPARAM(l));return 0;}
        [[fallthrough]];
    case WM_RBUTTONDOWN:
        if(!app->seam_crops && GET_X_LPARAM(l)>=12 && GET_X_LPARAM(l)<12+static_cast<int>(app->viewport.view_width) && GET_Y_LPARAM(l)>=app->image_top && GET_Y_LPARAM(l)<app->image_top+static_cast<int>(app->viewport.view_height)){app->dragging=true;app->drag={GET_X_LPARAM(l),GET_Y_LPARAM(l)};SetCapture(window);}return 0;
    case WM_MOUSEMOVE:
        if(app->dragging){const POINT point{GET_X_LPARAM(l),GET_Y_LPARAM(l)};app->viewport.Pan(point.x-app->drag.x,point.y-app->drag.y);app->drag=point;++app->pan_events;InvalidateRect(window,nullptr,FALSE);}return 0;
    case WM_LBUTTONUP:case WM_RBUTTONUP:app->dragging=false;ReleaseCapture();return 0;
    case WM_CAPTURECHANGED:app->dragging=false;return 0;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{PAINTSTRUCT paint{};auto dc=BeginPaint(window,&paint);try{app->Paint(window,dc);}catch(...){EndPaint(window,&paint);throw;}EndPaint(window,&paint);return 0;}
    case WM_CLOSE:app->closing=true;app->status=L"実行中のファイル保存が終わるまで待っています…";if(!app->Busy())DestroyWindow(window);return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    }}catch(const std::exception&){
        app->status=L"処理できません。作業の読込には同じ画像組と有効な参照先が必要です。未完了の点は取消し、調整値・画像範囲を確認してください。候補は調整点が2組以上必要です。";
        if(app->expect_rejection)++app->expected_rejections;else if(app->smoke)app->failed=true;InvalidateRect(window,nullptr,FALSE);
    }
    return DefWindowProcW(window,message,w,l);
}
}
int wmain(int argc,wchar_t** argv){
    const bool evaluation_inputs=std::any_of(argv+1,argv+argc,[](const wchar_t* value){return std::wstring_view(value)==L"--evaluation-inputs";});
    try{
        if(evaluation_inputs){
            if(argc!=4 || std::wstring_view(argv[1])!=L"--report" || std::wstring_view(argv[3])!=L"--evaluation-inputs")
                throw std::invalid_argument("explicit report required");
            std::cout<<review::DescribeSavedReviewEvaluationInputs(fs::path(argv[2]))<<std::endl;return 0;
        }
        if(argc>=2 && std::wstring_view(argv[1])==L"--make-fixed-composite-condition-v2"){
            // Development entry (#405 W6): a person names the draft rig profile, the settings folder,
            // the output region (micrometres of the document plane) and the DPI. File-only, no window,
            // never overwrites, never automatic. Without every one of them nothing is made.
            SetConsoleOutputCP(CP_UTF8);
            const auto usage=[]{
                std::cout<<"fixed_composite_condition_v2_made=0 camera_operations=0\n"
                    "usage: StillReview --make-fixed-composite-condition-v2 <draft rig profile> --settings-folder <folder> --region-um <left,top,right,bottom> --dpi <integer> [--dry-run]\n"<<std::flush;
                return 2;
            };
            a0::phase0::experimental::FixedConditionV2Request request;
            bool have_folder=false,have_region=false,have_dpi=false;
            if(argc<3)return usage();
            request.profile=fs::path(argv[2]);
            for(int i=3;i<argc;++i){
                const std::wstring_view flag(argv[i]);
                if(flag==L"--dry-run" && !request.dry_run){request.dry_run=true;continue;}
                if(i+1>=argc)return usage();
                const std::wstring value(argv[++i]);
                if(flag==L"--settings-folder" && !have_folder){request.settings_folder=fs::path(value);have_folder=true;}
                else if(flag==L"--region-um" && !have_region){
                    size_t at=0;
                    for(int k=0;k<4;++k){
                        const auto end=k<3?value.find(L',',at):value.size();
                        if(end==std::wstring::npos || end==at || end-at>12)return usage();
                        long long n{};
                        for(auto j=at;j<end;++j){if(value[j]<L'0' || value[j]>L'9')return usage();n=n*10+(value[j]-L'0');}
                        request.region_um[static_cast<size_t>(k)]=n;at=end+1;
                    }
                    have_region=true;
                }else if(flag==L"--dpi" && !have_dpi){
                    if(value.empty() || value.size()>5 || value.find_first_not_of(L"0123456789")!=std::wstring::npos)return usage();
                    request.dpi=static_cast<std::uint32_t>(std::stoul(value));have_dpi=true;
                }else return usage();
            }
            if(!have_folder || !have_region || !have_dpi)return usage();
            const auto made=a0::phase0::experimental::MakeFixedCompositeConditionV2File(request,
                [](const std::vector<unsigned char>& bytes){return a0::m2::experimental::FixedCompositeBytesSha256(bytes);},std::chrono::system_clock::now());
            std::cout<<"fixed_composite_condition_v2_made="<<made.made<<" checked="<<made.checked<<" dry_run="<<request.dry_run<<" camera_operations=0\n"<<made.message<<'\n';
            for(const auto& line:made.details)std::cout<<line<<'\n';
            std::cout<<std::flush;
            return (made.made || (made.checked && request.dry_run))?0:1;
        }
        if(argc>=2 && std::wstring_view(argv[1])==a0::phase0::experimental::kFixedConditionV3CommandName){
            // Development entry (#417): makes and revises the fixed composite condition v3 (r000001 from a draft profile or from a moved v2
            // condition, then values, manual-adjustment and rollback revisions). File-only, no window, never overwrites, never automatic.
            SetConsoleOutputCP(CP_UTF8);
            return a0::phase0::experimental::RunFixedConditionV3Command(std::vector<std::wstring>(argv+2,argv+argc),std::cout,
                [](const std::vector<unsigned char>& bytes){return a0::m2::experimental::FixedCompositeBytesSha256(bytes);},std::chrono::system_clock::now());
        }
#if defined(A0_ENABLE_WPD_RECALIBRATION)
        if(argc>=2 && std::wstring_view(argv[1])==a0::phase0::experimental::kRecalibrationCommandName){
            // Development entry (#434): recalibrates camera B from one saved pair and reports what it found. Reads the settings folder,
            // writes only into a new staging folder, never confirms, never touches a camera. Present only in a build with
            // A0_BUILD_WPD_RECALIBRATION.
            SetConsoleOutputCP(CP_UTF8);
            a0::phase0::experimental::RecalibrationComputation computation;
            computation.measure_grid=a0::m2::experimental::recalibration::ReadMatGrid;   // the mat grid measurement of the job
            return a0::phase0::experimental::RunRecalibrationCommand(std::vector<std::wstring>(argv+2,argv+argc),std::cout,
                [](const std::vector<unsigned char>& bytes){return a0::m2::experimental::FixedCompositeBytesSha256(bytes);},std::chrono::system_clock::now(),computation);
        }
#endif
        if(argc==4 && std::wstring_view(argv[1])==L"--export-seam-crops"){
            // #418 stage 0: the seam's top, middle and bottom at native size in one PNG, without a window.
            // File-only; the saved review is not changed and an existing file is never overwritten.
            SetConsoleOutputCP(CP_UTF8);
            try{
                const auto done=a0::phase0::experimental::ExportSeamCrops(fs::path(argv[2]),fs::path(argv[3]));
                std::cout<<"seam_crops_exported=1 camera_operations=0 sheet="<<done.sheet.width<<"x"<<done.sheet.height<<" crop_height="<<done.height;
                for(size_t i=0;i<3;++i)std::cout<<(i==0?" top":i==1?" middle":" bottom")<<"_rows_from="<<done.top[i]<<" "<<(i==0?"top":i==1?"middle":"bottom")<<"_seam_column="<<done.seam_column[i];
                std::cout<<'\n'<<std::flush;return 0;
            }catch(const std::exception& error){
                std::cerr<<"seam_crops_exported=0 camera_operations=0 reason="<<error.what()<<'\n';return 1;
            }
        }
        if(argc==5 && std::wstring_view(argv[1])==L"--make-fixed-composite-condition" &&std::wstring_view(argv[3])==L"--settings-folder"){
            // Development entry (#400): a person names the saved review and the settings
            // folder. File-only, no window, never overwrites, never automatic.
            const fs::path settings(argv[4]);
            const auto policy=settings/a0::phase0::experimental::kMergePolicySettingsName;
            const auto made=a0::phase0::experimental::MakeFixedCompositeConditionFile(fs::path(argv[2]),settings,
                [&](const std::vector<unsigned char>&){return a0::m2::ComputeFileSha256Hex(policy);},std::chrono::system_clock::now());
            SetConsoleOutputCP(CP_UTF8);
            std::cout<<"fixed_composite_condition_made="<<made.made<<" camera_operations=0\n"<<made.message<<'\n'<<std::flush;
            return made.made?0:1;
        }
        if(argc==5 && std::wstring_view(argv[1])==L"--report" && std::wstring_view(argv[3])==L"--blend-compare"){
            // Development comparison (#368): file-only, new files, no window.
            const auto record=review::LoadSavedStillReview(fs::path(argv[2]));
            const auto c=review::CompareStillReviewBlends(record,fs::path(argv[4]),1600,1000);
            std::vector<double> distance;int max_dx=0,max_dy=0;
            for(const auto& p:c.probes)if(p.valid){distance.push_back(std::hypot(p.dx,p.dy));if(std::abs(p.dx)>std::abs(max_dx))max_dx=p.dx;if(std::abs(p.dy)>std::abs(max_dy))max_dy=p.dy;}
            std::sort(distance.begin(),distance.end());
            std::cout<<"blend_compare=1 width="<<record.width<<" height="<<record.height<<" seam_x_min="<<c.seam.summary.x_minimum<<" seam_x_max="<<c.seam.summary.x_maximum<<" seam_x_mean="<<c.seam.summary.x_mean
                <<" ratio_min="<<c.seam.ratio_minimum<<" ratio_max="<<c.seam.ratio_maximum<<" difference_mean="<<c.seam.difference_mean<<" difference_max="<<c.seam.difference_maximum
                <<" saturation_limited="<<c.seam.saturation_limited_pixels<<" probes="<<c.probes.size()<<" probes_valid="<<distance.size()
                <<" displacement_median="<<(distance.empty()?0:distance[distance.size()/2])<<" displacement_max="<<(distance.empty()?0:distance.back())<<" max_dx="<<max_dx<<" max_dy="<<max_dy
                <<" feather_ms="<<c.feather_milliseconds<<" seam_ms="<<c.seam_milliseconds<<" feather_matches_saved="<<c.feather_matches_saved
                <<" crop="<<c.crop_left<<","<<c.crop_top<<","<<c.crop_width<<"x"<<c.crop_height<<" quality_accepted=0\n";
            for(const auto& p:c.probes)std::cout<<"seam_probe y="<<p.y<<" valid="<<p.valid<<" dx="<<p.dx<<" dy="<<p.dy<<" r="<<p.correlation<<"\n";
            return 0;
        }
        // The window's arguments are read in one place (still_review_launch.hpp); whether this is a test run comes from what they say.
        a0::phase0::experimental::StillReviewArgs launch;
        try{launch=a0::phase0::experimental::StillReviewArgsOf(std::vector<std::wstring>(argv+1,argv+argc));}
        catch(const std::invalid_argument&){
            throw std::invalid_argument("usage: StillReview --report <explicit report> [--open-seam-crops] [--smoke | --seam-crops-smoke | --blend-compare <new output prefix>] | --session <explicit work file> [--resume-smoke] | --make-fixed-composite-condition <explicit report> --settings-folder <folder> | --make-fixed-composite-condition-v2 <draft rig profile> --settings-folder <folder> --region-um <left,top,right,bottom> --dpi <integer> [--dry-run] | --make-fixed-composite-condition-v3 <kind> --settings-folder <folder> [kind arguments] [--dry-run] (see docs/WPD_STILL_REVIEW.md) | --export-seam-crops <result folder> <new .png file>");
        }
        const bool from_session=launch.source==a0::phase0::experimental::StillReviewSource::session;
        // Opt out of Windows bitmap scaling so 100% is one physical display
        // pixel per saved image pixel, including on a scaled desktop.
        if(!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))throw std::runtime_error("per-monitor pixel display awareness unavailable");
        std::optional<review::SavedReviewSession> resumed;if(from_session)resumed=review::LoadReviewSession(launch.path);
        auto initial=Load(from_session?resumed->review.report:launch.path);
        if(resumed && initial.record.report_sha256!=resumed->state.review_report_sha256)throw std::invalid_argument("work baseline changed during open");
        auto app=std::make_unique<Inspector>(std::move(initial),launch);
        if(launch.smoke==a0::phase0::experimental::StillReviewSmoke::resume && resumed)app->resume_expected=resumed->state;
        const auto instance=GetModuleHandleW(nullptr);WNDCLASSW wc{};wc.lpfnWndProc=WindowProc;wc.hInstance=instance;wc.lpszClassName=L"A0SavedStillReview";wc.hCursor=LoadCursor(nullptr,IDC_HAND);
        if(!RegisterClassW(&wc))throw std::runtime_error("register inspector failed");
        // The window of a registered report is made no larger than the screen's work area and placed at its corner; the others as before.
        int made_x=CW_USEDEFAULT,made_y=CW_USEDEFAULT,made_width=1440,made_height=1000;
        if(app->registration){
            RECT work{};if(!SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0))throw std::runtime_error("work area unavailable");
            made_x=work.left;made_y=work.top;made_width=std::min<int>(made_width,work.right-work.left);made_height=std::min<int>(made_height,work.bottom-work.top);
        }
        auto window=CreateWindowExW(0,wc.lpszClassName,L"A0 保存画像の比較・位置/回転/倍率・再Merge（未校正）",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,made_x,made_y,made_width,made_height,nullptr,nullptr,instance,app.get());
        if(window)SetWindowTextW(window,app->title.c_str());
        if(!window)throw std::runtime_error("create inspector failed");
        for(int i=0;i<static_cast<int>(kButtonLabels.size());++i){
            app->buttons[static_cast<size_t>(i)]=CreateWindowExW(0,L"BUTTON",kButtonLabels[static_cast<size_t>(i)],WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,0,0,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(kFirstButtonId+i)),instance,nullptr);
            if(!app->buttons[static_cast<size_t>(i)])throw std::runtime_error("create inspector button failed");
        }
        for(int i=0;i<4;++i){app->edits[i]=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,0,0,0,0,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(200+i)),instance,nullptr);if(!app->edits[i])throw std::runtime_error("create translation edit failed");}
        app->residual_text=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_VSCROLL|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,0,0,0,0,window,reinterpret_cast<HMENU>(300),instance,nullptr);
        if(!app->residual_text)throw std::runtime_error("create residual display failed");
        if(app->registration)app->HideManualTools();
        app->BlendLabels();app->InitialDraft();app->UpdateMeasurements();app->Layout(window);SetTimer(window,1,100,nullptr);
        if(app->open_seam_crops)app->OpenWithSeamCrops();
        if(resumed)app->RestoreWork(window,*resumed);
        if(app->smoke)app->VerifyControlLayout(window);
        ShowWindow(window,SW_SHOWNORMAL);if(!IsWindowVisible(window))ShowWindow(window,SW_SHOW);UpdateWindow(window);
        std::cout<<"review_loaded=1 ui_window_visible="<<(IsWindowVisible(window)!=FALSE)<<" camera_operations=0\n"<<std::flush;
        std::cout<<"window_mode smoke="<<app->smoke<<" open_seam_crops="<<app->open_seam_crops<<'\n'<<std::flush;
        MSG message{};BOOL result{};while((result=GetMessageW(&message,nullptr,0,0))>0){if(!IsDialogMessageW(window,&message)){TranslateMessage(&message);DispatchMessageW(&message);}}
        if(result<0)throw std::runtime_error("inspector message loop failed");
        const bool pass=app->SmokePassed();
        std::cout<<"sessions_saved="<<app->sessions_saved<<" sessions_loaded="<<app->sessions_loaded<<" resume_verified="<<app->resume_verified<<'\n';
        std::cout<<"point_pairs="<<app->points.size()<<" point_picks="<<app->point_picks<<" point_proposals="<<app->point_proposals<<" point_applications="<<app->point_applications<<" point_undos="<<app->point_undos<<" outside_point_rejections="<<app->point_rejections<<" verified_marker_pixels="<<app->marker_pixels<<" point_role_changes="<<app->point_role_changes<<" unverified_displays="<<app->unverified_displays<<'\n';
        std::cout<<"overlay_paints="<<app->mode_paints[1]<<" difference_paints="<<app->mode_paints[2]<<" a_paints="<<app->mode_paints[3]<<" b_paints="<<app->mode_paints[4]<<" conditions_loaded="<<app->conditions_loaded<<" invalid_input_rejections="<<app->expected_rejections<<'\n';
        std::cout<<"ui_controls_fit="<<app->layout_verified<<" seam_line_paints="<<app->seam_pixels<<'\n';
        std::cout<<"window_tools manual_buttons_shown="<<app->manual_buttons_shown<<" edits_shown="<<app->edits_shown<<" button_right_edge="<<app->button_right_edge<<" edit_labels_drawn="<<app->edit_labels_drawn<<'\n';
        std::cout<<"window_title="<<PanelUtf8(app->title)<<'\n'<<"help_line="<<PanelUtf8(app->HelpText())<<'\n';
        // The seam crops' own stages and the window layout are reported apart (a narrow screen fails the layout, not the report).
        std::cout<<"fixed_mapping="<<app->fixed_mapping<<" original_decodes="<<app->original_decodes<<" crops_stages_passed="<<app->CropsStagesPassed()<<" crop_stage="<<app->crop_stage<<" crop_paints="<<app->crop_paints
            <<" crop_pixel_failures="<<app->crop_pixel_failures<<" crop_seam_pixels="<<app->crop_seam_pixels<<" crop_returns="<<app->crop_returns<<" crop_guarded="<<app->crop_guarded
            <<" layout_failed="<<app->layout_failed<<" stage_failed="<<app->failed<<'\n';
        for(size_t i=0;i<app->crop_readback.size();++i)if(const auto& r=app->crop_readback[i])
            std::cout<<"seam_crop index="<<i<<" left="<<r->left<<" top="<<r->top<<" width="<<r->width<<" height="<<r->height<<" seam_column="<<r->seam_column
                <<" drawn_sha256="<<r->drawn_sha256<<" crop_sha256="<<r->crop_sha256<<'\n';
        // A registered report's window measured at each width (see MeasureWidthSteps); rectangles are left, top, right, bottom.
        const auto rect_text=[](const RECT& r){return std::to_string(r.left)+","+std::to_string(r.top)+","+std::to_string(r.right)+","+std::to_string(r.bottom);};
        for(const auto& step:app->width_steps){
            std::cout<<"layout_step outer_width="<<step.outer_width<<" client_width="<<step.client.right<<" client_height="<<step.client.bottom<<" crop_width="<<step.crop_width
                <<" ui_controls_fit="<<step.controls_fit<<" window_fits_work_area="<<step.in_work_area<<" window_rect="<<rect_text(step.window)<<" work_area="<<rect_text(step.work)
                <<" panel_rect="<<rect_text(step.panel)<<" crops_area="<<rect_text(step.crops)<<'\n';
            for(size_t i=0;i<step.readback.size();++i)if(const auto& r=step.readback[i])
                std::cout<<"layout_step_crop outer_width="<<step.outer_width<<" index="<<i<<" left="<<r->left<<" top="<<r->top<<" width="<<r->width<<" height="<<r->height<<" seam_column="<<r->seam_column
                    <<" drawn_sha256="<<r->drawn_sha256<<" crop_sha256="<<r->crop_sha256<<'\n';
        }
        std::cout<<"draft_verified="<<app->draft_verified<<" draft_revisions="<<app->draft_saved<<" draft_rejections="<<app->draft_rejections<<'\n';
        std::cout<<"fit_paints="<<app->zoom_paints[0]<<" native_paints="<<app->zoom_paints[1]<<" double_paints="<<app->zoom_paints[2]<<" verified_gdi_paints="<<app->verified_paints<<" pan_events="<<app->pan_events<<" revisions="<<app->saved<<" shutter_operations=0 result="<<(pass?"PASS":"FAIL")<<std::endl;
        return pass?0:1;
    }catch(const std::exception& error){
        if(evaluation_inputs){std::cerr<<"error=review-inputs-failed\n";return 1;}
        std::cerr<<"still review failed: "<<error.what()<<'\n';
        if(a0::phase0::experimental::SmokeKindOf(std::vector<std::wstring>(argv+1,argv+argc))==a0::phase0::experimental::StillReviewSmoke::none)MessageBoxW(nullptr,L"確認用レポート・作業ファイルと画像を開けませんでした。参照先が揃い、内容が変更されていないか確認してください。",L"A0 撮影JPEGの確認",MB_OK|MB_ICONERROR);
        return 1;
    }
}
