// The level area's words and figure for the tilt against the mat (#440): the lines, the direction words, the texts, the record
// of the last value, and (with "agreement", slow) that the value the screen shows is the grid sheet component's value, bit for
// bit, on pictures drawn from known poses. Camera, file and clock free: the moments are made-up points of a steady clock. Every
// number here is made up.

#include "a0/m2/experimental/grid_sheet_tilt.hpp"
#include "a0/m2/experimental/grid_sheet_tilt_display.hpp"
#include "grid_sheet_scene.hpp"

#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace gst = a0::m2::experimental::grid_sheet_tilt;
namespace td = a0::m2::experimental::grid_sheet_tilt_display;
namespace render = a0::m2::render;
namespace gs = grid_scene;

namespace {
int checks = 0, failures = 0;
void Check(bool value, const std::string& what) {
    ++checks;
    if (!value) { ++failures; std::cerr << "FAIL " << what << '\n'; }
}
bool SameBits(double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }

gst::GridSheetTiltOutcome Measured(double tilt, render::Point lean) {
    gst::GridSheetTiltOutcome o;
    o.refusal = gst::GridSheetRefusal::none;
    gst::GridSheetTilt t;
    t.camera = "CAM-T";
    t.tilt_deg = tilt;
    t.lean_screen_deg = lean;
    o.tilt = t;
    return o;
}
gst::GridSheetTiltOutcome Refused(gst::GridSheetRefusal why) {
    gst::GridSheetTiltOutcome o;
    o.refusal = why;
    return o;
}
using Clock = td::MatTiltClock;
// The moment the made-up pictures were taken, and the moment the words are made: 12 minutes after.
const Clock::time_point kTaken{std::chrono::hours{10}};
const Clock::time_point kNow = kTaken + std::chrono::minutes{12};
td::MatTiltRecord RecordOf(const td::MatTiltResult& r, Clock::time_point taken = kTaken) {
    td::MatTiltRecord record;
    const auto token = td::BeginMatTilt(record);
    td::SettleMatTilt(record, r, taken, token);
    return record;
}
// A time of day of the form 7:03 or 07:03 anywhere in the text.
bool HasTimeOfDay(const std::string& text) {
    for (std::size_t i = 1; i + 2 < text.size(); ++i) {
        const auto digit = [&](std::size_t at) { return text[at] >= '0' && text[at] <= '9'; };
        if (text[i] == ':' && digit(i - 1) && digit(i + 1) && digit(i + 2)) return true;
    }
    return false;
}

void Lines() {
    using S = td::MatTiltState;
    const double above_parallel = std::nextafter(0.5, 1.0), above_range = std::nextafter(3.5, 4.0);
    Check(td::MatTiltStateOf(0.0) == S::parallel, "0 is parallel");
    Check(td::MatTiltStateOf(0.5) == S::parallel, "the parallel line itself is parallel");
    Check(td::MatTiltStateOf(above_parallel) == S::tilted, "just above the parallel line is tilted");
    Check(td::MatTiltStateOf(3.5) == S::tilted, "the range line itself is inside the range");
    Check(td::MatTiltStateOf(above_range) == S::beyond_range, "just above the range line is beyond the range");
    for (const double bad : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), -0.1})
        Check(td::MatTiltStateOf(bad) == S::not_measured, "a tilt that is not a finite non-negative number is not a value");
    // The lines are one place: another value there moves the states, and the defaults are the owner's numbers.
    Check(td::kMatTiltLines.parallel_deg == 0.5 && td::kMatTiltLines.range_deg == 3.5, "the owner's display lines");
    const td::MatTiltLines other{1.0, 2.0};
    Check(td::MatTiltStateOf(0.9, other) == S::parallel && td::MatTiltStateOf(1.5, other) == S::tilted && td::MatTiltStateOf(2.5, other) == S::beyond_range,
        "the states follow the lines they are given");
}

void Results() {
    using R = gst::GridSheetRefusal;
    using W = td::MatTiltReason;
    const std::vector<std::pair<R, W>> groups{
        {R::too_few_ridge_points, W::mat_too_small}, {R::no_grid_found, W::mat_too_small}, {R::too_few_lines, W::mat_too_small},
        {R::span_too_small, W::mat_too_small}, {R::view_too_small, W::mat_too_small},
        {R::fit_failed, W::lines_unreadable}, {R::grid_not_square, W::lines_unreadable}, {R::residual_too_large, W::lines_unreadable},
        {R::flatness_not_judged, W::lines_unreadable}, {R::sheet_not_flat, W::lines_unreadable}, {R::methods_disagree, W::lines_unreadable},
        {R::picture_not_profile_size, W::picture_settings_mismatch}};
    for (const auto& [refusal, reason] : groups) {
        auto o = Refused(refusal);
        const auto r = td::MatTiltResultOf(o);
        Check(r.state == td::MatTiltState::not_measured && r.reason == reason && !r.direction && std::isnan(r.tilt_deg),
            "a refusal gives no number: " + std::string(gst::RefusalCode(refusal)));
        // A refused outcome that still carries a tilt (it never should) gives no number either.
        o.tilt = Measured(1.0, {0, 1}).tilt;
        Check(td::MatTiltResultOf(o).state == td::MatTiltState::not_measured, "a refused outcome's tilt is never shown");
    }
    {
        auto o = Measured(std::numeric_limits<double>::quiet_NaN(), {0, 1});
        Check(td::MatTiltResultOf(o).state == td::MatTiltState::not_measured, "a tilt that is not a number is not a value");
        o = Measured(1.0, {std::numeric_limits<double>::quiet_NaN(), 1});
        Check(td::MatTiltResultOf(o).state == td::MatTiltState::not_measured, "a lean that is not a number gives no direction and no value");
        o.tilt.reset();
        Check(td::MatTiltResultOf(o).state == td::MatTiltState::not_measured, "no tilt is not a value");
    }
    {
        const auto r = td::MatTiltResultOf(Measured(0.25, {0.0, 0.25}));
        Check(r.state == td::MatTiltState::parallel && !r.direction, "parallel names no direction");
    }
    {
        const auto o = Measured(1.25, {0.0, 1.25});
        const auto r = td::MatTiltResultOf(o);
        Check(r.state == td::MatTiltState::tilted && r.direction == td::MatTiltDirection::down, "a lean down is the word down");
        Check(SameBits(r.tilt_deg, o.tilt->tilt_deg) && SameBits(r.lean_screen_deg.x, o.tilt->lean_screen_deg.x) &&
            SameBits(r.lean_screen_deg.y, o.tilt->lean_screen_deg.y), "the shown value is the component's value as it is");
    }
}

void Directions() {
    using D = td::MatTiltDirection;
    const std::vector<std::pair<double, D>> angles{
        {0, D::up}, {22.4, D::up}, {22.5, D::up_right}, {67.4, D::up_right}, {67.5, D::right}, {112.5, D::down_right}, {157.4, D::down_right},
        {157.5, D::down}, {202.5, D::down_left}, {247.5, D::left}, {292.5, D::up_left}, {337.4, D::up_left}, {337.5, D::up}, {360, D::up},
        {-22.5, D::up}, {-22.6, D::up_left}, {720 + 90, D::right}};
    for (const auto& [angle, word] : angles)
        Check(td::MatTiltDirectionOfAngle(angle) == word, "direction at " + std::to_string(angle) + " degrees clockwise from up");
    const std::vector<std::pair<render::Point, D>> leans{
        {{0, -1}, D::up}, {{1, -1}, D::up_right}, {{1, 0}, D::right}, {{1, 1}, D::down_right}, {{0, 1}, D::down},
        {{-1, 1}, D::down_left}, {{-1, 0}, D::left}, {{-1, -1}, D::up_left}, {{0.2, 3}, D::down}, {{3, -0.2}, D::right}};
    for (const auto& [lean, word] : leans)
        Check(td::MatTiltDirectionOf(lean) == word, "direction of the lean (" + std::to_string(lean.x) + ", " + std::to_string(lean.y) + ")");
    Check(!td::MatTiltDirectionOf({0, 0}) && !td::MatTiltDirectionOf({std::numeric_limits<double>::infinity(), 0}), "no lean, no word");
    const std::vector<std::string> words{"上", "右上", "右", "右下", "下", "左下", "左", "左上"};
    for (int i = 0; i < 8; ++i) Check(std::string(td::MatTiltDirectionWord(static_cast<D>(i))) == words[i], "the word " + words[i]);
}

void Texts() {
    const auto text = [](const td::MatTiltRecord& r) { return td::MatTiltTextOf(r, kNow); };
    {
        const td::MatTiltRecord none;
        const auto t = text(none);
        Check(t.first == "傾き: まだ測っていません" && t.second == "図面を外してマットだけを撮ると、ここに出ます。" && !t.first_grey && !t.second_grey && !t.warning, "not measured yet");
        Check(td::MatTiltFigureOf(none).mark == td::MatTiltMark::rings_only, "not measured yet: rings only");
    }
    {
        const auto r = RecordOf(td::MatTiltResultOf(Measured(0.25, {0.25, 0})));
        const auto t = text(r);
        Check(t.first == "傾き: テーブルと平行です（0.5° 以内）" && t.second == "12 分前の写真で測りました" && !t.first_grey && !t.warning, "parallel");
        const auto f = td::MatTiltFigureOf(r);
        Check(f.mark == td::MatTiltMark::dot && !f.warning && !f.grey, "parallel: a dot, no warning");
    }
    {
        const auto r = RecordOf(td::MatTiltResultOf(Measured(1.25, {0.0, 1.25})));
        const auto t = text(r);
        Check(t.first == "傾き: 映像の下の方へ 約 1.3°" && t.second == "補正できる範囲（3.5°）の内です。12 分前の写真で測りました" && !t.first_grey && !t.second_grey && !t.warning, "tilted down");
        const auto f = td::MatTiltFigureOf(r);
        Check(f.mark == td::MatTiltMark::arrow && std::abs(f.tip_fraction - (1.25 - 0.5) / 3.0) < 1e-12 && f.unit.y == 1 && f.unit.x == 0 &&
            !f.filled_head && !f.warning, "tilted: an arrow between the rings in proportion");
    }
    {
        const auto r = RecordOf(td::MatTiltResultOf(Measured(4.0, {-4.0, 0.0})));
        const auto t = text(r);
        Check(t.first == "傾き: 映像の左の方へ 約 4.0°" && t.second == "補正できる 3.5° を超えています。12 分前の写真で測りました" && t.warning && !t.first_grey, "beyond the range");
        const auto f = td::MatTiltFigureOf(r);
        Check(f.mark == td::MatTiltMark::arrow && f.tip_fraction == 1 && f.filled_head && f.warning && !f.grey, "beyond: stops at the outer ring, warning");
    }
    {
        td::MatTiltRecord r;
        td::SettleMatTilt(r, td::MatTiltRefused(td::MatTiltReason::no_settings), kTaken, 0);
        const auto t = text(r);
        Check(t.first == "傾き: 校正の設定が無いので測れません" && t.second.empty(), "no settings");
    }
    const std::vector<std::pair<td::MatTiltReason, std::string>> reasons{
        {td::MatTiltReason::mat_too_small, "マットの見える所が少ない写真です。図面を外して撮ると測れます。"},
        {td::MatTiltReason::lines_unreadable, "マットの線がうまく読めませんでした（しわ・影・ピントを確かめてください）。"},
        {td::MatTiltReason::picture_settings_mismatch, "写真と校正の設定が合いません。"},
        {td::MatTiltReason::picture_unreadable, "写真を読み込めませんでした。もう一度撮ると測り直します。"}};
    for (const auto& [reason, words] : reasons) {
        td::MatTiltRecord r;
        td::SettleMatTilt(r, td::MatTiltRefused(reason), kTaken, 0);
        const auto t = text(r);
        Check(t.first == "傾き: この写真では測れませんでした" && t.second == words, "not measured: " + std::string(td::MatTiltReasonCode(reason)));
        Check(td::MatTiltFigureOf(r).mark == td::MatTiltMark::rings_only, "not measured: rings only");
    }
    // Rounding: one decimal, half away from zero.
    Check(td::MatTiltTenths(1.25) == "1.3" && td::MatTiltTenths(1.249) == "1.2" && td::MatTiltTenths(0.0) == "0.0" && td::MatTiltTenths(-0.04) == "0.0",
        "one decimal");
}

void Records() {
    const auto tilted = td::MatTiltResultOf(Measured(2.0, {0.0, 2.0}));
    const auto other = td::MatTiltResultOf(Measured(3.0, {3.0, 0.0}));
    // A refusal keeps the last value and says why it stays.
    auto r = RecordOf(tilted);
    {
        const auto token = td::BeginMatTilt(r);
        auto t = td::MatTiltTextOf(r, kNow);
        Check(t.first == "傾き: 写真から測っています…" && t.second == "傾き: 映像の下の方へ 約 2.0°（12 分前の写真）" && !t.first_grey && t.second_grey && !t.warning, "measuring keeps the last line, grey");
        Check(td::MatTiltFigureOf(r).grey && td::MatTiltFigureOf(r).mark == td::MatTiltMark::arrow, "measuring: the last figure, grey");
        td::SettleMatTilt(r, td::MatTiltRefused(td::MatTiltReason::mat_too_small), kNow, token);
        t = td::MatTiltTextOf(r, kNow);
        Check(r.last && SameBits(r.last->result.tilt_deg, 2.0) && r.last->taken == kTaken, "a refused measurement does not remove the last value");
        Check(t.first == "傾き: 映像の下の方へ 約 2.0°" && t.second == "最後の写真はマットが隠れていたので、前の値（12 分前の写真）のままです。" && !t.first_grey && !t.second_grey,
            "refused with a last value: the last line, and why it stays");
    }
    {
        const auto token = td::BeginMatTilt(r);
        td::SettleMatTilt(r, td::MatTiltRefused(td::MatTiltReason::lines_unreadable), kNow, token);
        Check(td::MatTiltTextOf(r, kNow).second == "最後の写真では測れなかったので、前の値（12 分前の写真）のままです。", "refused for another reason: no word about a hidden mat");
    }
    // The body near horizontal marks the value old; a new value clears the mark.
    td::MarkMatTiltMoved(r);
    {
        const auto t = td::MatTiltTextOf(r, kNow);
        Check(r.stale && t.first == "傾き（古い）: 映像の下の方へ 約 2.0°" &&
            t.second == "12 分前の写真を撮った後に、カメラが動いたかもしれません。マットだけを撮り直すと更新します。" && t.first_grey && t.second_grey && !t.warning, "old");
        const auto f = td::MatTiltFigureOf(r);
        Check(f.grey && f.dotted && !f.warning, "old: grey and dotted");
    }
    {
        const auto token = td::BeginMatTilt(r);
        td::SettleMatTilt(r, td::MatTiltRefused(td::MatTiltReason::mat_too_small), kNow, token);
        Check(r.stale && r.last && SameBits(r.last->result.tilt_deg, 2.0), "a refusal leaves an old value old");
    }
    {
        const auto token = td::BeginMatTilt(r);
        td::SettleMatTilt(r, other, kNow - std::chrono::minutes{3}, token);
        Check(!r.stale && !r.refused && SameBits(r.last->result.tilt_deg, 3.0) && td::MatTiltTextOf(r, kNow).first == "傾き: 映像の右の方へ 約 3.0°" &&
            td::MatTiltTextOf(r, kNow).second.find("3 分前の写真で測りました") != std::string::npos,
            "a new value replaces the last one and is not old");
    }
    {
        // The body was seen near horizontal while the picture was being measured: the new value is old at once.
        const auto token = td::BeginMatTilt(r);
        td::MarkMatTiltMoved(r);
        td::SettleMatTilt(r, tilted, kNow, token);
        Check(r.stale && td::MatTiltTextOf(r, kNow).first.find("（古い）") != std::string::npos, "moved while measuring: the new value is old");
    }
    {
        td::MatTiltRecord empty;
        td::MarkMatTiltMoved(empty);
        Check(!empty.stale && td::MatTiltTextOf(empty, kNow).first == "傾き: まだ測っていません", "nothing measured: nothing to mark old");
    }
    // Beyond the range and old: grey, not the warning colour.
    {
        auto b = RecordOf(td::MatTiltResultOf(Measured(5.0, {5.0, 0.0})));
        td::MarkMatTiltMoved(b);
        Check(!td::MatTiltFigureOf(b).warning && td::MatTiltFigureOf(b).grey && !td::MatTiltTextOf(b, kNow).warning, "old beyond the range is grey");
    }
}

// The number shown is the measured tilt rounded to one decimal; the state is decided by the measured tilt itself. Where the rounded
// number is the number of a line the tilt has passed, the second line says it passed it by a little. The lines are not compared by
// the rounded number.
void Boundaries() {
    using S = td::MatTiltState;
    const auto of = [](double tilt) { return RecordOf(td::MatTiltResultOf(Measured(tilt, {tilt, 0.0}))); };
    // Just above the parallel line: still tilted (the state is of the measured value), shown as about 0.5, with the words.
    for (const double tilt : {0.501, 0.53, 0.54, 0.549}) {
        const auto r = of(tilt);
        const auto t = td::MatTiltTextOf(r, kNow);
        Check(td::MatTiltStateOf(tilt) == S::tilted && r.last->result.state == S::tilted, "above the parallel line is tilted: " + std::to_string(tilt));
        Check(t.first == "傾き: 映像の右の方へ 約 0.5°", "the number is rounded: " + std::to_string(tilt));
        Check(t.second == "（0.5° を少し超えています）補正できる範囲（3.5°）の内です。12 分前の写真で測りました", "the words about the parallel line: " + std::to_string(tilt));
        Check(!t.warning, "no warning colour at the parallel line: " + std::to_string(tilt));
    }
    // The next rounded number is not the line: no words.
    for (const double tilt : {0.56, 0.6, 1.0}) {
        const auto t = td::MatTiltTextOf(of(tilt), kNow);
        Check(t.second.find("少し超えています") == std::string::npos, "no words once the rounded number has left the line: " + std::to_string(tilt));
    }
    // The line itself, and below it, is parallel: no number and no words.
    for (const double tilt : {0.5, 0.45, 0.0}) {
        const auto r = of(tilt);
        Check(r.last->result.state == S::parallel && td::MatTiltBoundaryNote(r.last->result).empty() &&
            td::MatTiltTextOf(r, kNow).second == "12 分前の写真で測りました", "at or below the parallel line: parallel, no words: " + std::to_string(tilt));
    }
    // The range line: the line itself is inside the range and shows 3.5 without words; just above it is beyond, shown as about 3.5.
    {
        const auto t = td::MatTiltTextOf(of(3.5), kNow);
        Check(t.first == "傾き: 映像の右の方へ 約 3.5°" && t.second == "補正できる範囲（3.5°）の内です。12 分前の写真で測りました" && !t.warning, "the range line itself is inside the range");
    }
    for (const double tilt : {std::nextafter(3.5, 4.0), 3.501, 3.54, 3.549}) {
        const auto r = of(tilt);
        const auto t = td::MatTiltTextOf(r, kNow);
        Check(td::MatTiltStateOf(tilt) == S::beyond_range && r.last->result.state == S::beyond_range, "above the range line is beyond the range: " + std::to_string(tilt));
        Check(t.first == "傾き: 映像の右の方へ 約 3.5°", "the number is rounded at the range line: " + std::to_string(tilt));
        Check(t.second == "（3.5° を少し超えています）補正できる 3.5° を超えています。12 分前の写真で測りました" && t.warning, "the words about the range line: " + std::to_string(tilt));
    }
    for (const double tilt : {3.56, 3.6, 5.0}) {
        const auto t = td::MatTiltTextOf(of(tilt), kNow);
        Check(t.second.find("少し超えています") == std::string::npos && t.second.find("を超えています。") != std::string::npos,
            "no words once the rounded number has left the range line: " + std::to_string(tilt));
    }
    // Other lines give other words: the words follow the lines they are given.
    {
        const td::MatTiltLines other{1.0, 2.0};
        const auto r = RecordOf(td::MatTiltResultOf(Measured(1.04, {1.04, 0.0}), other));
        Check(td::MatTiltTextOf(r, kNow, other).second == "（1.0° を少し超えています）補正できる範囲（2.0°）の内です。12 分前の写真で測りました", "the words follow the lines");
    }
}

// The first line holds no time: it stays as short as it can, so that it stands beside the rings in a narrow window. How long ago
// the picture was taken is on the second line in every state that has a value.
void FirstLineHoldsNoTime() {
    const std::vector<double> tilts{0.3, 0.53, 2.0, 3.54, 4.5, 12.3};
    const auto holds_age = [](const std::string& text) { return text.find("の写真") != std::string::npos; };
    for (const double tilt : tilts) {
        auto r = RecordOf(td::MatTiltResultOf(Measured(tilt, {-tilt, -tilt})));
        const auto fresh = td::MatTiltTextOf(r, kNow);
        Check(!holds_age(fresh.first) && fresh.second.find("12 分前の写真") != std::string::npos,
            "the age is on the second line: " + std::to_string(tilt));
        {
            auto m = r;
            (void)td::BeginMatTilt(m);
            Check(td::MatTiltTextOf(m, kNow).second.find("12 分前の写真") != std::string::npos, "measuring: the age of the value before: " + std::to_string(tilt));
        }
        {
            auto refused = r;
            const auto token = td::BeginMatTilt(refused);
            td::SettleMatTilt(refused, td::MatTiltRefused(td::MatTiltReason::lines_unreadable), kNow, token);
            const auto t = td::MatTiltTextOf(refused, kNow);
            Check(!holds_age(t.first) && t.second.find("12 分前の写真") != std::string::npos, "refused with a value: the age of the value: " + std::to_string(tilt));
        }
        td::MarkMatTiltMoved(r);
        const auto old = td::MatTiltTextOf(r, kNow);
        Check(!holds_age(old.first) && old.first.rfind("傾き（古い）: ", 0) == 0 && old.second.find("12 分前の写真") == 0,
            "old: the age on the second line: " + std::to_string(tilt));
    }
}

// The words say how long ago, never the time of day (the pipe agreement refuses a time in any text): the age in minutes, in every
// state that has a value, at every age from just taken to long ago, with and without captures since.
void AgeIsNeverATimeOfDay() {
    const auto minutes = [](int count) { return std::chrono::minutes{count}; };
    const auto seconds = [](int count) { return std::chrono::seconds{count}; };
    Check(td::MatTiltAgeText(kTaken, kTaken) == "1 分以内の写真", "just taken");
    Check(td::MatTiltAgeText(kTaken, kTaken + seconds(59)) == "1 分以内の写真", "59 seconds is within a minute");
    Check(td::MatTiltAgeText(kTaken, kTaken + seconds(60)) == "1 分前の写真", "60 seconds is 1 minute ago");
    Check(td::MatTiltAgeText(kTaken, kTaken + seconds(119)) == "1 分前の写真", "119 seconds is still 1 minute ago");
    Check(td::MatTiltAgeText(kTaken, kTaken + minutes(12)) == "12 分前の写真", "12 minutes ago");
    Check(td::MatTiltAgeText(kTaken, kTaken + minutes(59) + seconds(59)) == "59 分前の写真", "the last minute before the hour");
    Check(td::MatTiltAgeText(kTaken, kTaken + minutes(60)) == "1 時間より前の写真", "an hour ago");
    Check(td::MatTiltAgeText(kTaken, kTaken + minutes(75)) == "1 時間より前の写真", "75 minutes ago");
    Check(td::MatTiltAgeText(kTaken + minutes(5), kTaken) == "1 分以内の写真", "a picture after `now` counts as just taken");
    const std::vector<td::MatTiltResult> values{td::MatTiltResultOf(Measured(0.25, {0.25, 0})), td::MatTiltResultOf(Measured(2.0, {0.0, 2.0})),
        td::MatTiltResultOf(Measured(5.0, {-5.0, 0.0}))};
    for (int age = 0; age <= 200; age += 7) {
        const auto now = kTaken + minutes(age);
        for (const auto& value : values) {
            auto r = RecordOf(value);
            for (int since = 0; since < 3; ++since) {
                const auto fresh = td::MatTiltTextOf(r, now);
                Check(!HasTimeOfDay(fresh.first) && !HasTimeOfDay(fresh.second), "value: no time of day at " + std::to_string(age) + " minutes");
                auto measuring = r;
                (void)td::BeginMatTilt(measuring);
                const auto m = td::MatTiltTextOf(measuring, now);
                Check(!HasTimeOfDay(m.first) && !HasTimeOfDay(m.second), "measuring: no time of day at " + std::to_string(age) + " minutes");
                auto refused = r;
                const auto token = td::BeginMatTilt(refused);
                td::SettleMatTilt(refused, td::MatTiltRefused(td::MatTiltReason::mat_too_small), now, token);
                const auto f = td::MatTiltTextOf(refused, now);
                Check(!HasTimeOfDay(f.first) && !HasTimeOfDay(f.second), "refused: no time of day at " + std::to_string(age) + " minutes");
                auto old = r;
                td::MarkMatTiltMoved(old);
                const auto o = td::MatTiltTextOf(old, now);
                Check(!HasTimeOfDay(o.first) && !HasTimeOfDay(o.second), "old: no time of day at " + std::to_string(age) + " minutes");
                td::NoteMatTiltCapture(r);
            }
        }
    }
    Check(HasTimeOfDay("傾き: 11:42 の写真") && !HasTimeOfDay("傾き: 12 分前の写真") && !HasTimeOfDay("7 回: 撮影"),
        "the check for a time of day is not blind");
}

// The captures queued after the last value are counted by NoteMatTiltCapture and said after the age; a value that settles
// sets the count back to 0, and a refused measurement does not.
void CapturesSince() {
    auto r = RecordOf(td::MatTiltResultOf(Measured(2.0, {0.0, 2.0})));
    Check(r.captures_since == 0 && td::MatTiltTextOf(r, kNow).second == "補正できる範囲（3.5°）の内です。12 分前の写真で測りました", "no capture since: no count");
    td::NoteMatTiltCapture(r);
    Check(r.captures_since == 1 && td::MatTiltTextOf(r, kNow).second == "補正できる範囲（3.5°）の内です。12 分前の写真で測りました（その後 1 回撮影しました）",
        "one capture since");
    td::NoteMatTiltCapture(r);
    Check(td::MatTiltTextOf(r, kNow).second.ends_with("12 分前の写真で測りました（その後 2 回撮影しました）"), "two captures since");
    {
        auto refused = r;
        const auto token = td::BeginMatTilt(refused);
        td::SettleMatTilt(refused, td::MatTiltRefused(td::MatTiltReason::lines_unreadable), kNow, token);
        Check(refused.captures_since == 2 && td::MatTiltTextOf(refused, kNow).second ==
            "最後の写真では測れなかったので、前の値（12 分前の写真）のままです（その後 2 回撮影しました）。", "a refusal keeps the count, and says it");
    }
    const auto token = td::BeginMatTilt(r);
    td::SettleMatTilt(r, td::MatTiltResultOf(Measured(0.25, {0.25, 0})), kNow, token);
    Check(r.captures_since == 0 && td::MatTiltTextOf(r, kNow).second == "1 分以内の写真で測りました", "a value that settles sets the count back to 0");
}

void Entrance() {
    const gs::Rig rig = gs::MakeRig(1.0);
    const gst::GridSheetProfile profile{gs::ProjectionOf(rig, gs::MakePose(0, 0, 1200, 180, 0.4, -0.3)), rig.width, rig.height};
    std::vector<std::uint8_t> pixels(16 * 16 * 3, 40);
    const gst::ImageView small{16, 16, gst::PixelFormat::bgr8, pixels.data(), 0};
    {
        const auto m = td::MeasureMatTilt("CAM-T", small, std::nullopt);
        Check(!m.outcome && m.result.reason == td::MatTiltReason::no_settings && m.refusal_code.empty(), "no profile: nothing is measured");
    }
    {
        const auto m = td::MeasureMatTilt("CAM-T", gst::ImageView{}, profile);
        Check(!m.outcome && m.result.reason == td::MatTiltReason::picture_unreadable, "no picture: nothing is measured");
    }
    {
        const auto m = td::MeasureMatTilt("CAM-T", small, profile);
        Check(m.outcome && m.outcome->refusal == gst::GridSheetRefusal::picture_not_profile_size &&
            m.result.reason == td::MatTiltReason::picture_settings_mismatch, "a picture of another size does not match the settings");
        Check(m.refusal_code == "picture-not-profile-size", "the refusal code of the component is kept for the log");
    }
    {
        auto off = profile;
        off.projection.intrinsics.cx_pixels = 10;
        const auto m = td::MeasureMatTilt("CAM-T", small, off);
        Check(!m.outcome && m.result.reason == td::MatTiltReason::picture_settings_mismatch, "a profile the component refuses does not match the settings");
    }
    Check(td::MatTiltSettings().detection.worker_threads == 2, "two worker threads");
}

// Slow: pictures at full size drawn from known poses go through the preview's entrance; what is shown is the component's
// value, bit for bit, and the state and the word are the expected ones.
void Agreement() {
    const gs::Rig rig = gs::MakeRig(1.0);
    const gs::Pose profile_pose = gs::MakePose(0, 0, 1200, 180, 0.4, -0.3);
    const gst::GridSheetProfile profile{gs::ProjectionOf(rig, profile_pose), rig.width, rig.height};
    struct Case {std::string name; double rx, ry; td::MatTiltState state; bool covered;};
    const std::vector<Case> cases{
        {"0.3 degrees", 0.0, 0.3, td::MatTiltState::parallel, false},
        {"1.5 degrees", 1.5, 0.0, td::MatTiltState::tilted, false},
        {"4.0 degrees", 0.0, -4.0, td::MatTiltState::beyond_range, false},
        {"covered by a drawing", 1.5, 0.0, td::MatTiltState::not_measured, true}};
    td::MatTiltRecord record;
    for (const auto& c : cases) {
        gs::Scene scene;
        scene.rig = rig;
        scene.pose = gs::MakePose(0, 0, 1200, 180, c.rx, c.ry);
        scene.mat_deg = 20;
        if (c.covered) { scene.region[0] = 0.45; scene.region[1] = 0.45; scene.region[2] = 0.55; scene.region[3] = 0.55; }
        const render::BgrImage image = gs::Renderer(scene).Render();
        const auto view = gst::ViewOf(image);
        const auto shown = td::MeasureMatTilt("CAM-T", view, profile);
        const auto direct = gst::MeasureGridSheetTilt("CAM-T", view, profile, td::MatTiltSettings());
        Check(shown.outcome.has_value() && shown.outcome->refusal == direct.refusal, c.name + ": the same refusal as the component");
        Check(shown.refusal_code == std::string(gst::RefusalCode(direct.refusal)), c.name + ": the refusal code is the component's");
        Check(shown.result.state == c.state, c.name + ": state " + std::string(td::MatTiltStateCode(shown.result.state)));
        std::cout << c.name << ": refusal=" << gst::RefusalCode(direct.refusal) << " state=" << td::MatTiltStateCode(shown.result.state);
        if (direct.tilt) {
            Check(shown.outcome->tilt.has_value() && SameBits(shown.result.tilt_deg, direct.tilt->tilt_deg) &&
                SameBits(shown.result.lean_screen_deg.x, direct.tilt->lean_screen_deg.x) && SameBits(shown.result.lean_screen_deg.y, direct.tilt->lean_screen_deg.y),
                c.name + ": the shown value is the component's value, bit for bit");
            const auto truth = gs::TruthOf(scene.pose);
            if (c.state != td::MatTiltState::parallel)
                Check(shown.result.direction == td::MatTiltDirectionOf(truth.lean_screen_deg), c.name + ": the word of the drawn lean");
            std::cout << " tilt_deg=" << direct.tilt->tilt_deg << " truth=" << truth.tilt_deg;
            if (shown.result.direction) std::cout << " direction=" << td::MatTiltDirectionCode(*shown.result.direction);
        } else {
            Check(shown.result.reason == td::MatTiltReason::mat_too_small, c.name + ": a covered mat is a mat that shows too little");
        }
        std::cout << '\n';
        const auto token = td::BeginMatTilt(record);
        td::SettleMatTilt(record, shown.result, kTaken, token);
        const auto text = td::MatTiltTextOf(record, kNow);
        if (shown.result.state != td::MatTiltState::not_measured)
            Check(text.first == td::MatTiltValueLine(*record.last, false), c.name + ": the text is made from the shown value");
    }
    Check(record.last && record.last->result.state == td::MatTiltState::beyond_range,
        "after the covered picture the last value is still the one before it");
}
// The record seen with the picture turned (#463 stage 2): 4 counts x 8 directions. No turn is the record itself (record, words and figure); a turn moves
// where the lean points on the screen by TurnVector and makes the direction again, so that one quarter turn makes "up" "right". The measured tilt, the
// state, the time, the stale mark and the counts stay.
void TurnedRecords() {
    using D = td::MatTiltDirection;
    namespace m2e = a0::m2::experimental;
    const std::vector<render::Point> leans{{0, -1.5}, {1.5, -1.5}, {1.5, 0}, {1.5, 1.5}, {0, 1.5}, {-1.5, 1.5}, {-1.5, 0}, {-1.5, -1.5}};
    for (int k = 0; k < 4; ++k) {
        const auto turns = m2e::QuarterTurns::Check(k);
        for (int i = 0; i < 8; ++i) {
            auto record = RecordOf(td::MatTiltResultOf(Measured(2.0, leans[static_cast<std::size_t>(i)])));
            td::NoteMatTiltCapture(record);
            const std::string what = " (k=" + std::to_string(k) + ", direction " + std::to_string(i) + ")";
            Check(record.last && record.last->result.direction == static_cast<D>(i), "the lean of the test is its direction" + what);
            const auto turned = td::TurnedMatTiltRecord(record, turns);
            Check(turned.last.has_value(), "the turned record keeps its value" + what);
            if (!turned.last || !record.last) continue;
            const auto& before = record.last->result;
            const auto& after = turned.last->result;
            // What the measurement says stays as it was.
            Check(SameBits(after.tilt_deg, before.tilt_deg) && after.state == before.state && turned.last->taken == record.last->taken &&
                      turned.stale == record.stale && turned.captures_since == record.captures_since && turned.moves == record.moves,
                "the tilt, the state, the time and the counts stay" + what);
            // Where the lean points is TurnVector of it; the direction is made again from it, k quarter turns clockwise (2 k of the 8 words).
            const auto want = m2e::TurnVector(before.lean_screen_deg, turns);
            Check(SameBits(after.lean_screen_deg.x, want.x) && SameBits(after.lean_screen_deg.y, want.y), "the lean is turned by TurnVector" + what);
            Check(after.direction == static_cast<D>((i + 2 * k) % 8), "the direction turns with the picture" + what);
            // The words and the figure are those of a record measured with the turned lean.
            auto direct = RecordOf(td::MatTiltResultOf(Measured(2.0, want)));
            td::NoteMatTiltCapture(direct);
            const auto t = td::MatTiltTextOf(turned, kNow), d = td::MatTiltTextOf(direct, kNow);
            Check(t.first == d.first && t.second == d.second && t.warning == d.warning, "the words follow the turned lean" + what);
            const auto ft = td::MatTiltFigureOf(turned), fd = td::MatTiltFigureOf(direct);
            Check(SameBits(ft.unit.x, fd.unit.x) && SameBits(ft.unit.y, fd.unit.y) && ft.mark == fd.mark && ft.grey == fd.grey, "the figure follows the turned lean" + what);
            if (k == 0) {
                const auto r = td::MatTiltTextOf(record, kNow);
                const auto fr = td::MatTiltFigureOf(record);
                Check(SameBits(after.lean_screen_deg.x, before.lean_screen_deg.x) && SameBits(after.lean_screen_deg.y, before.lean_screen_deg.y) &&
                          after.direction == before.direction && t.first == r.first && t.second == r.second && SameBits(ft.unit.x, fr.unit.x) &&
                          SameBits(ft.unit.y, fr.unit.y),
                    "no turn: the record, the words and the figure as they were" + what);
            }
        }
    }
    // One quarter turn makes "up" "right" (TurnVector of (0, -1) is (1, 0)).
    {
        const auto up = RecordOf(td::MatTiltResultOf(Measured(2.0, {0, -1.5})));
        const auto turned = td::TurnedMatTiltRecord(up, m2e::QuarterTurns::Check(1));
        Check(turned.last && turned.last->result.direction == D::right && std::string(td::MatTiltDirectionWord(*turned.last->result.direction)) == "右",
            "one quarter turn: up becomes right");
        Check(td::MatTiltTextOf(turned, kNow).first.find("右") != std::string::npos && td::MatTiltTextOf(up, kNow).first.find("上") != std::string::npos,
            "the first line says the turned word");
    }
    // A parallel value names no direction, turned or not; a record with no value comes back as it is.
    {
        const auto parallel = RecordOf(td::MatTiltResultOf(Measured(0.25, {0.0, 0.25})));
        const auto turned = td::TurnedMatTiltRecord(parallel, m2e::QuarterTurns::Check(3));
        Check(turned.last && !turned.last->result.direction && turned.last->result.state == td::MatTiltState::parallel, "parallel stays without a direction");
        td::MatTiltRecord none;
        none.moves = 3;
        const auto same = td::TurnedMatTiltRecord(none, m2e::QuarterTurns::Check(2));
        Check(!same.last && same.moves == 3, "no value: the record as it is");
    }
}
}   // namespace

int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "";
    if (only == "agreement") Agreement();
    else {
        Lines();
        Results();
        Directions();
        Texts();
        Records();
        Boundaries();
        FirstLineHoldsNoTime();
        AgeIsNeverATimeOfDay();
        CapturesSince();
        Entrance();
        TurnedRecords();
    }
    std::cout << checks - failures << '/' << checks << " checks passed\n";
    return failures ? 1 : 0;
}
