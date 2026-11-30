#pragma once
// The sentence of the level row of one camera, without a window: from the body's level values (the reading of d810_level_average.hpp) to
// the mark of the row and its text as UTF-8. The development preview draws these words in its level area and any other host that shows
// the body's level calls the same functions, so that the words of the level are made in one place of C++.
//
// What this header does not hold: a window, a device context, a message, a timer, a lock, a clock, a log, a camera, a file or an
// environment variable. It reads no clock (the time is given) and keeps nothing between calls. The only header of this repository that it
// includes is d810_level_average.hpp.
//
// The words of where a camera is ("the camera on the left") are not made here and are in none of the texts: a host that shows several
// rows puts them in front of the row as its own field, so that the sentence of a row is the same for every camera and for every host.
//
// Only a near-horizontal body gives values. In every other state of the body (the lens down, no value, the video stopped or late, no data
// yet) the row says one fixed sentence and nothing made from the body's values: no amount, no direction, no word about parallel, and no
// word about the state. Nothing here says the camera is level, straight down or aligned, and no pass colour or mark is used.
#include "a0/phase0/experimental/d810_level_average.hpp"
#include <cmath>
#include <optional>
#include <string>

// The sentences below are written as UTF-8 in the source. A compiler that reads the source in another code page would make other bytes.
static_assert(sizeof("\xE3\x81\x82")==4 && sizeof("あ")==4,"the compiler must read this source and write narrow literals as UTF-8 (/utf-8)");

namespace a0::phase0::experimental {

// What the row shows. `none` is every state in which the body's values are not shown.
enum class LevelTextMark {none,collecting,body_unverified};

// The name of a mark on the pipe of the Camera Agent and in a report.
inline const char* LevelTextMarkName(LevelTextMark mark){
    return mark==LevelTextMark::collecting?"collecting":mark==LevelTextMark::body_unverified?"bodyUnverified":"none";
}

// The one sentence of a row whose mark is `none`. It is the same in every state that gives `none`, it names no state of the body and
// no value, and its bracket says only the rule of the application.
inline constexpr const char* kLevelNoneText="本体の水準器: 値は出ていません（本体の値は、カメラが水平に近い時だけ出します）";
// The note under the numbers and under the gathering sentence: what the values are.
inline constexpr const char* kLevelAverageNoteText="本体の値の1秒の平均です。精度は未検証。";
// The first line while the one-second mean is not there yet.
inline constexpr const char* kLevelCollectingText="水準器: 値を集めています（1秒の平均）";
// What stands between the first line and the note in the one sentence of a row (an ideographic space, U+3000).
inline constexpr const char* kLevelTextSeparator="\xE3\x80\x80";

// An angle with one decimal, rounded half away from zero; never "-0.0".
inline std::string LevelTenthsText(double degrees){
    const long long tenths=std::llround(degrees*10.);
    std::string text=tenths<0?"-":"";
    const auto magnitude=tenths<0?-tenths:tenths;
    return text+std::to_string(magnitude/10)+"."+std::to_string(magnitude%10);
}

// The words of the level of one camera and what kind of value they show.
//  - mark: what the row shows (see LevelTextMark).
//  - text: the one sentence of the row, the same for every host. `none`: kLevelNoneText. `collecting`: the first line. `body_unverified`: the
//    first line, kLevelTextSeparator and the note.
//  - label, note: the two parts that a window draws on separate lines (the first line, and the note under it). Both are empty for `none`.
//  - line_degrees: the dial's line in signed degrees (empty: no dial).
//  - reading_shown, kind: as in D810LevelPresentation. `reading_shown` is true when a ready reading stands behind the row: near horizontal,
//    its numbers; lens down, the pose (no number of that reading is in the text).
struct D810LevelText {
    LevelTextMark mark{LevelTextMark::none};
    std::string text,label,note;
    std::optional<double> line_degrees;
    bool reading_shown{};
    LevelHoldKind kind{LevelHoldKind::none};
};

// `visible`: the body's values are there and fresh (D810LevelVisible); when they are not (video stopped or late, no data yet), or the body
// gives no pose or says the lens points down, the row is `none`. The body's words stay for near horizontal only.
inline D810LevelText D810LevelTextOf(bool visible,const D810LevelReading& reading){
    D810LevelText row;
    if(!visible || reading.pose==D810LevelPose::none || reading.pose==D810LevelPose::downward){
        row.text=kLevelNoneText;
        if(visible && reading.pose==D810LevelPose::downward && reading.ready && reading.roll){row.reading_shown=true;row.kind=LevelHoldKind::downward;}
        return row;
    }
    row.note=kLevelAverageNoteText;
    if(!reading.ready || !reading.pitch || !reading.pitch->mean_degrees || reading.roll_collecting){
        row.mark=LevelTextMark::collecting;row.label=kLevelCollectingText;row.text=row.label;
        return row;
    }
    const bool roll=reading.roll && reading.roll->mean_degrees;
    row.label=std::string("水準器: 左右 ")+(roll?LevelTenthsText(D810SignedDegrees(*reading.roll->mean_degrees))+"°":std::string("測れません"))+
        " / 前後 "+LevelTenthsText(D810SignedDegrees(*reading.pitch->mean_degrees))+"°";
    if(roll)row.line_degrees=D810SignedDegrees(*reading.roll->mean_degrees);
    row.mark=LevelTextMark::body_unverified;
    row.text=row.label+kLevelTextSeparator+row.note;
    row.reading_shown=true;row.kind=LevelHoldKind::horizontal;
    return row;
}

// The row of one camera at `now` from what a host holds of it: the newest sample (empty: none yet) and the time it arrived, whether the
// camera's live view is running, and the samples of about the last two seconds. The visibility and the means are the ones of the
// development preview, so the same bytes at the same time give the same sentence in every host.
inline D810LevelText D810LevelTextAt(const std::optional<D810LevelSample>& newest,bool active,LevelClock::time_point received,
    LevelClock::time_point now,const D810LevelHistory& history){
    const bool visible=D810LevelVisible(newest,active,received,now);
    return D810LevelTextOf(visible,visible?D810LevelReadingOf(history.Records(),now):D810LevelReading{});
}

}
