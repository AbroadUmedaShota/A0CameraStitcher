#pragma once

// What the level area of a camera says about its tilt against the mat (#440): the state, the direction word, the two lines of
// text, the figure, and the record of the last measurement. The numbers come only from a measurement of the grid sheet
// component (grid_sheet_tilt.hpp) that was not refused; a refused measurement never makes a number, and it never removes the
// last value that was measured.
//
// "Tilt" here is the camera and lens not being parallel to the table: the mat lies on the table, and a camera that is not
// parallel to it does not take the drawing as a true rectangle. It is not a tilt against gravity, and the body's own level
// values play no part in it.
//
// Pure: no window, no file and no camera, and no clock of its own. The caller gives the moment a picture was taken and the moment
// the words are made (both of one steady clock) and the pictures. The words say how long ago a picture was taken and never a time
// of day. The texts are UTF-8.
//
// Nothing here feeds a composite, a registration, a confirmed position, a capture, a setting or a calibration, and none of
// them may read MatTiltLines: the two lines decide what the screen says, not what is allowed.

#include "a0/m2/experimental/grid_sheet_tilt.hpp"
#include "a0/m2/experimental/quarter_turn.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace a0::m2::experimental::grid_sheet_tilt_display {

namespace gst = grid_sheet_tilt;

// The owner's display lines, held in this one place. They are not optical pass or fail lines: a tilt within them is not
// called good, and no composite, calibration, registration or capture uses them.
//   parallel_deg  a measured tilt at or below it is shown as parallel to the mat
//   range_deg     a measured tilt above it is shown as beyond the range that can be corrected, in the warning colour
struct MatTiltLines {
    double parallel_deg{0.5};
    double range_deg{3.5};
};
inline constexpr MatTiltLines kMatTiltLines{};

enum class MatTiltState {not_measured, parallel, tilted, beyond_range};
// Why there is no value. The three groups of the component's refusals, a picture that could not be read, and no settings.
enum class MatTiltReason {none, mat_too_small, lines_unreadable, picture_settings_mismatch, picture_unreadable, no_settings};
// The side the lens leans to, in the picture's own axes (the camera's video): clockwise from up, 45 degrees each.
enum class MatTiltDirection {up, up_right, right, down_right, down, down_left, left, up_left};

struct MatTiltResult {
    MatTiltState state{MatTiltState::not_measured};
    MatTiltReason reason{MatTiltReason::none};           // set exactly when state is not_measured
    double tilt_deg{std::numeric_limits<double>::quiet_NaN()};
    render::Point lean_screen_deg{std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN()};
    std::optional<MatTiltDirection> direction;           // tilted and beyond_range only
};

[[nodiscard]] inline MatTiltReason MatTiltReasonOf(gst::GridSheetRefusal refusal) {
    using R = gst::GridSheetRefusal;
    switch (refusal) {
    case R::none: return MatTiltReason::none;
    case R::too_few_ridge_points:
    case R::no_grid_found:
    case R::too_few_lines:
    case R::span_too_small:
    case R::view_too_small: return MatTiltReason::mat_too_small;
    case R::picture_not_profile_size: return MatTiltReason::picture_settings_mismatch;
    case R::fit_failed:
    case R::grid_not_square:
    case R::residual_too_large:
    case R::flatness_not_judged:
    case R::sheet_not_flat:
    case R::methods_disagree: return MatTiltReason::lines_unreadable;
    }
    return MatTiltReason::lines_unreadable;
}

// A finite, non-negative tilt against the lines. Anything else is not a value.
[[nodiscard]] inline MatTiltState MatTiltStateOf(double tilt_deg, const MatTiltLines& lines = kMatTiltLines) {
    if (!std::isfinite(tilt_deg) || tilt_deg < 0) return MatTiltState::not_measured;
    if (tilt_deg <= lines.parallel_deg) return MatTiltState::parallel;
    if (tilt_deg <= lines.range_deg) return MatTiltState::tilted;
    return MatTiltState::beyond_range;
}

// The word for an angle clockwise from up, in degrees. The borders lie 22.5 degrees either side of each word's middle; an
// angle on a border belongs to the word on its clockwise side.
[[nodiscard]] inline MatTiltDirection MatTiltDirectionOfAngle(double clockwise_from_up_deg) {
    double a = std::fmod(clockwise_from_up_deg + 22.5, 360.0);
    if (a < 0) a += 360.0;
    const int sector = static_cast<int>(std::floor(a / 45.0)) % 8;
    return static_cast<MatTiltDirection>(sector);
}
// The word for a lean in the picture's axes (x to the right, y down). Empty for a lean of zero or one that is not finite.
[[nodiscard]] inline std::optional<MatTiltDirection> MatTiltDirectionOf(render::Point lean_screen_deg) {
    if (!std::isfinite(lean_screen_deg.x) || !std::isfinite(lean_screen_deg.y)) return std::nullopt;
    if (lean_screen_deg.x == 0 && lean_screen_deg.y == 0) return std::nullopt;
    const double angle = std::atan2(lean_screen_deg.x, -lean_screen_deg.y) * 180.0 / std::numbers::pi;
    return MatTiltDirectionOfAngle(angle);
}

[[nodiscard]] inline MatTiltResult MatTiltRefused(MatTiltReason reason) {
    MatTiltResult r;
    r.reason = reason == MatTiltReason::none ? MatTiltReason::lines_unreadable : reason;
    return r;
}

// The display value of one measurement. Only a measurement that was not refused gives a value, and its tilt and lean are
// copied as they are.
[[nodiscard]] inline MatTiltResult MatTiltResultOf(const gst::GridSheetTiltOutcome& outcome, const MatTiltLines& lines = kMatTiltLines) {
    if (outcome.refusal != gst::GridSheetRefusal::none) return MatTiltRefused(MatTiltReasonOf(outcome.refusal));
    if (!outcome.tilt) return MatTiltRefused(MatTiltReason::lines_unreadable);
    const auto& t = *outcome.tilt;
    const auto state = MatTiltStateOf(t.tilt_deg, lines);
    if (state == MatTiltState::not_measured) return MatTiltRefused(MatTiltReason::lines_unreadable);
    MatTiltResult r;
    r.state = state;
    r.tilt_deg = t.tilt_deg;
    r.lean_screen_deg = t.lean_screen_deg;
    if (state != MatTiltState::parallel) {
        r.direction = MatTiltDirectionOf(t.lean_screen_deg);
        if (!r.direction) return MatTiltRefused(MatTiltReason::lines_unreadable);
    }
    return r;
}

// The component's working settings, with two worker threads (the preview measures behind the live view).
[[nodiscard]] inline gst::GridSheetTiltSettings MatTiltSettings() {
    auto settings = gst::WorkingDraftSettings();
    settings.detection.worker_threads = 2;
    return settings;
}
struct MatTiltMeasurement {
    std::optional<gst::GridSheetTiltOutcome> outcome;   // empty when the component was not run or threw
    MatTiltResult result;
    // The component's code of its refusal (gst::RefusalCode), set where the component ran. For the log line, which a host that does not
    // link the component's library can make as well; empty where the component was not run.
    std::string refusal_code;
};
// The one entrance the preview measures through: one original picture in stored pixel order and the profile of its camera.
// No profile: nothing is measured. A profile the component refuses as an argument (its principal point, its size) is a
// picture that does not match the settings.
[[nodiscard]] inline MatTiltMeasurement MeasureMatTilt(std::string_view camera, const gst::ImageView& picture,
    const std::optional<gst::GridSheetProfile>& profile, const MatTiltLines& lines = kMatTiltLines) {
    MatTiltMeasurement m;
    if (!profile) { m.result = MatTiltRefused(MatTiltReason::no_settings); return m; }
    if (!picture.pixels || !picture.width || !picture.height) { m.result = MatTiltRefused(MatTiltReason::picture_unreadable); return m; }
    try {
        m.outcome = gst::MeasureGridSheetTilt(camera, picture, *profile, MatTiltSettings());
    } catch (const std::invalid_argument&) {
        m.result = MatTiltRefused(MatTiltReason::picture_settings_mismatch);
        return m;
    }
    m.refusal_code = std::string(gst::RefusalCode(m.outcome->refusal));
    m.result = MatTiltResultOf(*m.outcome, lines);
    return m;
}

// ---- the record of one camera ------------------------------------------------------------------------------------------
using MatTiltClock = std::chrono::steady_clock;
struct MatTiltShown {MatTiltResult result; MatTiltClock::time_point taken;};   // `taken`: when the picture of the value was taken
struct MatTiltRecord {
    std::optional<MatTiltShown> last;        // the newest measurement that gave a value
    bool stale{};                            // the body was seen near horizontal after `last` was taken
    std::optional<MatTiltReason> refused;    // the newest measurement gave no value (kept beside `last`, never instead of it)
    bool measuring{};
    std::uint64_t moves{};                   // how often the body was seen near horizontal
    std::uint64_t captures_since{};          // pair captures queued after `last` was taken; 0 when a value settles
};
// A measurement starts. The token says whether the body moved while it ran.
[[nodiscard]] inline std::uint64_t BeginMatTilt(MatTiltRecord& record) {
    record.measuring = true;
    return record.moves;
}
// A measurement ends. A value replaces the last one and clears the stale mark, unless the body was seen near horizontal while it
// ran; no value leaves the last one and its mark as they are.
inline void SettleMatTilt(MatTiltRecord& record, const MatTiltResult& result, MatTiltClock::time_point taken, std::uint64_t token) {
    record.measuring = false;
    if (result.state == MatTiltState::not_measured) {
        record.refused = result.reason;
        return;
    }
    record.last = MatTiltShown{result, taken};
    record.refused.reset();
    record.stale = record.moves != token;
    record.captures_since = 0;
}
// A pair capture was queued for this camera after its last value (said as "（その後 <M> 回撮影しました）"). Makes no number.
inline void NoteMatTiltCapture(MatTiltRecord& record) { ++record.captures_since; }
// The body said near horizontal (the camera was taken off the rig or turned a lot). Only marks; makes no number.
inline void MarkMatTiltMoved(MatTiltRecord& record) {
    ++record.moves;
    if (record.last) record.stale = true;
}
// The record as seen with the picture turned by `turns` (#463: the camera's picture is shown upright on the screen): lean_screen_deg
// turned by TurnVector, direction made again with MatTiltDirectionOf; nothing else changes. turns = 0 returns the record as it is
// (words, figure, times and stale alike). The measured tilt, the state, the time the picture was taken, the stale mark and the counts
// are the measurement's and stay; only where the lean points on the screen follows the turn. A direction that was not set (parallel)
// stays unset.
[[nodiscard]] inline MatTiltRecord TurnedMatTiltRecord(const MatTiltRecord& record, QuarterTurns turns) {
    if (turns.Count() == 0 || !record.last) return record;
    MatTiltRecord turned = record;
    MatTiltResult& r = turned.last->result;
    r.lean_screen_deg = TurnVector(r.lean_screen_deg, turns);
    if (r.direction) r.direction = MatTiltDirectionOf(r.lean_screen_deg);
    return turned;
}

// ---- the words -----------------------------------------------------------------------------------------------------------
[[nodiscard]] inline std::string_view MatTiltDirectionWord(MatTiltDirection d) {
    switch (d) {
    case MatTiltDirection::up: return "上";
    case MatTiltDirection::up_right: return "右上";
    case MatTiltDirection::right: return "右";
    case MatTiltDirection::down_right: return "右下";
    case MatTiltDirection::down: return "下";
    case MatTiltDirection::down_left: return "左下";
    case MatTiltDirection::left: return "左";
    case MatTiltDirection::up_left: return "左上";
    }
    return "";
}
// For the log.
[[nodiscard]] inline std::string_view MatTiltDirectionCode(MatTiltDirection d) {
    switch (d) {
    case MatTiltDirection::up: return "up";
    case MatTiltDirection::up_right: return "up_right";
    case MatTiltDirection::right: return "right";
    case MatTiltDirection::down_right: return "down_right";
    case MatTiltDirection::down: return "down";
    case MatTiltDirection::down_left: return "down_left";
    case MatTiltDirection::left: return "left";
    case MatTiltDirection::up_left: return "up_left";
    }
    return "none";
}
[[nodiscard]] inline std::string_view MatTiltStateCode(MatTiltState s) {
    switch (s) {
    case MatTiltState::not_measured: return "not_measured";
    case MatTiltState::parallel: return "parallel";
    case MatTiltState::tilted: return "tilted";
    case MatTiltState::beyond_range: return "beyond_range";
    }
    return "not_measured";
}
[[nodiscard]] inline std::string_view MatTiltReasonCode(MatTiltReason r) {
    switch (r) {
    case MatTiltReason::none: return "none";
    case MatTiltReason::mat_too_small: return "mat_too_small";
    case MatTiltReason::lines_unreadable: return "lines_unreadable";
    case MatTiltReason::picture_settings_mismatch: return "picture_settings_mismatch";
    case MatTiltReason::picture_unreadable: return "picture_unreadable";
    case MatTiltReason::no_settings: return "no_settings";
    }
    return "none";
}
// One decimal, rounded half away from zero; never "-0.0".
[[nodiscard]] inline std::string MatTiltTenths(double degrees) {
    const long long tenths = std::llround(degrees * 10.0);
    const long long magnitude = tenths < 0 ? -tenths : tenths;
    return std::string(tenths < 0 ? "-" : "") + std::to_string(magnitude / 10) + "." + std::to_string(magnitude % 10);
}
// How long ago a picture was taken, in the words of the pipe agreement (HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md, level[].photoTilt):
// "1 分以内の写真", "<N> 分前の写真" (N from 1 to 59) and "1 時間より前の写真". No time of day. A picture that is said to be taken after
// `now` counts as just taken.
[[nodiscard]] inline std::string MatTiltAgeText(MatTiltClock::time_point taken, MatTiltClock::time_point now) {
    const auto elapsed = now - taken;
    const long long minutes = elapsed < MatTiltClock::duration::zero() ? 0 : std::chrono::duration_cast<std::chrono::minutes>(elapsed).count();
    if (minutes < 1) return "1 分以内の写真";
    if (minutes < 60) return std::to_string(minutes) + " 分前の写真";
    return "1 時間より前の写真";
}
// What follows the age of a value when pair captures were queued after it; empty for none.
[[nodiscard]] inline std::string MatTiltSinceText(const MatTiltRecord& record) {
    return record.captures_since == 0 ? std::string() : "（その後 " + std::to_string(record.captures_since) + " 回撮影しました）";
}
[[nodiscard]] inline std::string MatTiltReasonText(MatTiltReason r) {
    switch (r) {
    case MatTiltReason::mat_too_small: return "マットの見える所が少ない写真です。図面を外して撮ると測れます。";
    case MatTiltReason::lines_unreadable: return "マットの線がうまく読めませんでした（しわ・影・ピントを確かめてください）。";
    case MatTiltReason::picture_settings_mismatch: return "写真と校正の設定が合いません。";
    case MatTiltReason::picture_unreadable: return "写真を読み込めませんでした。もう一度撮ると測り直します。";
    case MatTiltReason::no_settings:
    case MatTiltReason::none: return "";
    }
    return "";
}

// The two lines of the level area. A grey line is a value that may no longer hold (shown while a measurement runs, or old);
// warning: a value beyond the range, shown as it is, in the warning colour.
struct MatTiltText {std::string first, second; bool first_grey{}, second_grey{}, warning{};};

// The first line of a value: what it says. How long ago the picture was taken is on the second line, so that the first line stays
// short enough to stand beside the rings in a narrow window. A value that may no longer hold says so in the head.
[[nodiscard]] inline std::string MatTiltValueLine(const MatTiltShown& shown, bool stale, const MatTiltLines& lines = kMatTiltLines) {
    const std::string head = std::string("傾き") + (stale ? "（古い）" : "") + ": ";
    const auto& r = shown.result;
    if (r.state == MatTiltState::parallel) return head + "テーブルと平行です（" + MatTiltTenths(lines.parallel_deg) + "° 以内）";
    const std::string word = r.direction ? std::string(MatTiltDirectionWord(*r.direction)) : std::string();
    return head + "映像の" + word + "の方へ 約 " + MatTiltTenths(r.tilt_deg) + "°";
}
// The state is decided by the measured tilt against the two lines; the number is that tilt rounded to one decimal. When the
// rounded number is the same as the line the tilt has passed, the words would contradict each other ("about 0.5" beside "more
// than 0.5"), so this says it has passed the line by a little. Empty otherwise. The lines themselves are never compared by the
// rounded number.
[[nodiscard]] inline std::string MatTiltBoundaryNote(const MatTiltResult& r, const MatTiltLines& lines = kMatTiltLines) {
    if (r.state == MatTiltState::tilted && MatTiltTenths(r.tilt_deg) == MatTiltTenths(lines.parallel_deg))
        return "（" + MatTiltTenths(lines.parallel_deg) + "° を少し超えています）";
    if (r.state == MatTiltState::beyond_range && MatTiltTenths(r.tilt_deg) == MatTiltTenths(lines.range_deg))
        return "（" + MatTiltTenths(lines.range_deg) + "° を少し超えています）";
    return {};
}
[[nodiscard]] inline MatTiltText MatTiltTextOf(const MatTiltRecord& record, MatTiltClock::time_point now, const MatTiltLines& lines = kMatTiltLines) {
    MatTiltText t;
    if (record.measuring) {
        t.first = "傾き: 写真から測っています…";
        if (record.last) t.second = MatTiltValueLine(*record.last, record.stale, lines) + "（" + MatTiltAgeText(record.last->taken, now) + "）";
        t.second_grey = true;
        return t;
    }
    if (!record.last) {
        if (!record.refused) {
            t.first = "傾き: まだ測っていません";
            t.second = "図面を外してマットだけを撮ると、ここに出ます。";
        } else if (*record.refused == MatTiltReason::no_settings) {
            t.first = "傾き: 校正の設定が無いので測れません";
        } else {
            t.first = "傾き: この写真では測れませんでした";
            t.second = MatTiltReasonText(*record.refused);
        }
        return t;
    }
    const auto& shown = *record.last;
    t.first = MatTiltValueLine(shown, record.stale, lines);
    if (record.stale) {
        t.second = MatTiltAgeText(shown.taken, now) + "を撮った後に、カメラが動いたかもしれません。マットだけを撮り直すと更新します。";
        t.first_grey = t.second_grey = true;
        return t;
    }
    t.warning = shown.result.state == MatTiltState::beyond_range;
    if (record.refused) {
        t.second = std::string(*record.refused == MatTiltReason::mat_too_small ? "最後の写真はマットが隠れていたので、" : "最後の写真では測れなかったので、") +
            "前の値（" + MatTiltAgeText(shown.taken, now) + "）のままです" + MatTiltSinceText(record) + "。";
        return t;
    }
    switch (shown.result.state) {
    case MatTiltState::parallel: t.second = MatTiltAgeText(shown.taken, now) + "で測りました" + MatTiltSinceText(record); break;
    case MatTiltState::tilted:
        t.second = MatTiltBoundaryNote(shown.result, lines) + "補正できる範囲（" + MatTiltTenths(lines.range_deg) + "°）の内です。" +
            MatTiltAgeText(shown.taken, now) + "で測りました" + MatTiltSinceText(record);
        break;
    case MatTiltState::beyond_range:
        t.second = MatTiltBoundaryNote(shown.result, lines) + "補正できる " + MatTiltTenths(lines.range_deg) + "° を超えています。" +
            MatTiltAgeText(shown.taken, now) + "で測りました" + MatTiltSinceText(record);
        break;
    case MatTiltState::not_measured: break;
    }
    return t;
}

// ---- the figure ----------------------------------------------------------------------------------------------------------
// Two rings: the inner one stands for parallel_deg, the outer one for range_deg. A parallel value is a dot inside the inner
// ring; a tilt is an arrow from the middle whose tip lies between the rings in proportion to the tilt (inner ring at
// parallel_deg, outer ring at range_deg), and beyond the range it stops at the outer ring with a filled head in the warning
// colour. Made from the same value as the text.
enum class MatTiltMark {rings_only, dot, arrow};
struct MatTiltFigure {
    MatTiltMark mark{MatTiltMark::rings_only};
    double tip_fraction{};                 // arrow: 0 at the inner ring, 1 at the outer ring
    render::Point unit{0, 0};              // arrow: the lean's direction in the picture's axes (x right, y down), length 1
    bool filled_head{};                    // arrow beyond the range
    bool warning{};                        // the warning colour: beyond the range, shown as it is (not grey)
    bool grey{};                           // a measurement is running, or the value is old
    bool dotted{};                         // the value is old
};
[[nodiscard]] inline MatTiltFigure MatTiltFigureOf(const MatTiltRecord& record, const MatTiltLines& lines = kMatTiltLines) {
    MatTiltFigure f;
    f.grey = record.measuring || (record.last && record.stale);
    f.dotted = record.last && record.stale && !record.measuring;
    if (!record.last) return f;
    const auto& r = record.last->result;
    if (r.state == MatTiltState::parallel) { f.mark = MatTiltMark::dot; return f; }
    const double length = std::hypot(r.lean_screen_deg.x, r.lean_screen_deg.y);
    if (!(length > 0) || !std::isfinite(length)) return f;
    f.mark = MatTiltMark::arrow;
    f.unit = {r.lean_screen_deg.x / length, r.lean_screen_deg.y / length};
    const double span = lines.range_deg - lines.parallel_deg;
    const double fraction = span > 0 ? (r.tilt_deg - lines.parallel_deg) / span : 1.0;
    f.tip_fraction = fraction < 0 ? 0 : fraction > 1 ? 1 : fraction;
    f.filled_head = r.state == MatTiltState::beyond_range;
    f.warning = f.filled_head && !f.grey;
    return f;
}

}   // namespace a0::m2::experimental::grid_sheet_tilt_display
