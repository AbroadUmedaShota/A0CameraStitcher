#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace a0::phase0::experimental::seam_view_text {
// The sentences of the seam window: the saved JPEG looked at in whole, at native size, with its seam, and its top, middle and bottom crops
// (#418, #351). UTF-8, no window and no Win32, so that the inspector (which widens them to UTF-16), the camera agent and the tests say the
// same words. The window's own sentences (those that name a tool that is off, the pair id) stay where they are used.

// ---- The buttons of the seven viewing commands ----
inline constexpr std::string_view kButtonFit="全体表示";
inline constexpr std::string_view kButtonActual="100%（等倍）";
inline constexpr std::string_view kButtonDouble="200%";
inline constexpr std::string_view kButtonToSeam="継ぎ目へ";
inline constexpr std::string_view kButtonSeamShow="継ぎ目を表示";
inline constexpr std::string_view kButtonSeamHide="継ぎ目を隠す";
inline constexpr std::string_view kButtonCrops="継ぎ目の上・中・下";
inline constexpr std::string_view kButtonCropsBack="全体表示に戻る";
// The label of the entrance that opens the window from the operator app.
inline constexpr std::string_view kButtonOpen="詳細確認（継ぎ目・原寸）";

// ---- The notices under the picture ----
// The part of the first notice that holds for every window; the inspector's own window goes on with the sentence about its re-Merge.
inline constexpr std::string_view kNoticeInitial="画像をドラッグして移動できます。";
inline constexpr std::string_view kNoticeSeamShown="保存JPEGの継ぎ目を桃色の線で表示しています（確認用）。";
inline constexpr std::string_view kNoticeSeamHidden="継ぎ目の線を隠しました。";
inline constexpr std::string_view kNoticeCropsShown="継ぎ目の上・中・下を原寸（保存JPEGの1画素＝画面の1画素）で並べています。左から上・中・下。「継ぎ目を表示」で桃色の線を重ねます。";
inline constexpr std::string_view kNoticeCropsBack="全体表示に戻しました。";
// The report has no seam column (a linear feather composite): neither the crops nor the seam line can be shown.
inline constexpr std::string_view kNoticeCropsUnavailable="この保存結果には継ぎ目の列の記録がない（線形 feather の合成）ため、継ぎ目の上・中・下を並べられません。";
// The seam column is there but the crops cannot be cut (no rows, or the column is outside the picture), or the window is too small to draw them.
inline constexpr std::string_view kNoticeCropsNoRoom="継ぎ目の列が記録されていない、または窓が小さいため、継ぎ目の上・中・下を並べられません。";

// ---- The title and the two lines under it ----
inline constexpr std::string_view kWindowTitle="A0 保存JPEGの確認（継ぎ目・原寸）";
inline constexpr std::string_view kHandPositionNotUsedPhrase="この JPEG は手で直した位置を使っていません";
inline constexpr std::string_view kHelpLine="保存JPEGの確認用です。「継ぎ目の上・中・下」で継ぎ目を原寸で見られます。位置は変えられません。";
inline constexpr std::string_view kSecondHelpLine="継ぎ目の線は「継ぎ目を表示」で桃色に重ねられます。";

// The title without the pair id. When a position that a person set by hand was given for this condition and the JPEG was made at the
// condition's own position all the same, it says so, so that a narrow window shows it.
[[nodiscard]] inline std::string WindowTitle(bool hand_position_not_used){
    std::string title(kWindowTitle);
    if(hand_position_not_used){title+=" / ";title+=kHandPositionNotUsedPhrase;}
    return title;
}

// ---- The label over a crop: "上 行 a〜b / 中央の列 c" ----
// `slot`: 0 top, 1 middle, 2 bottom. `first_row`, `row_count`: the rows of the crop. `seam_column`: the composite column at its centre.
[[nodiscard]] inline std::string CropLabel(std::size_t slot,std::uint32_t first_row,std::uint32_t row_count,std::uint32_t seam_column){
    static constexpr std::string_view names[3]={"上","中","下"};
    const auto name=slot<3?names[slot]:std::string_view{};
    std::string label(name);
    label+=" 行 "+std::to_string(first_row)+"〜"+std::to_string(first_row+row_count-1)+" / 中央の列 "+std::to_string(seam_column);
    return label;
}

// ---- Lines of the numbers panel ----
inline constexpr std::string_view kBrightnessRatioHead="明るさの比 A/B: ";
inline constexpr std::string_view kColorRatioHead="色の比 A/B（B・G・R。B 全体に掛ける）: ";
inline constexpr std::string_view kColorRatioNotMeasured="測れませんでした（紙の画素が足りない、または白飛び）。色は合わせず、明るさの比だけで合わせています";
}
