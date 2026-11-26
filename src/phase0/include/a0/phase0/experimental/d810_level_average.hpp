#pragma once
// The body's level values over about one second (#440). Angles are averaged as directions (the
// circular mean), never as plain numbers: 359 and 1 degrees average to 0, not 180. Everything here
// takes the time stamps it is given and never reads a clock, so it is tested without a camera.
// The values are shown and logged only; nothing here feeds the composite, the registration, the
// capture or a setting.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <numbers>
#include <optional>
#include <span>
#include <vector>
#include "a0/phase0/experimental/d810_live_frame.hpp"

namespace a0::phase0::experimental {
using LevelClock=std::chrono::steady_clock;
// The window of the mean, and what the values in it must be for a mean to be given: at least
// kLevelMinimumValues of them, covering at least kLevelMinimumSpan of time, with no two neighbours
// further apart than kLevelMaximumGap, and the newest no older than kLevelNewestAge. Judged by time
// rather than by a fixed count so that a lower frame rate still gives a mean (the rate of the
// preview varies), while a burst of frames, or values on both sides of a stop, do not make a "one
// second" mean. These are working numbers, not accuracy limits.
inline constexpr auto kLevelWindow=std::chrono::seconds(1);
inline constexpr std::size_t kLevelMinimumValues=3;
inline constexpr auto kLevelMinimumSpan=std::chrono::milliseconds(400);
inline constexpr auto kLevelMaximumGap=std::chrono::milliseconds(500);
inline constexpr auto kLevelNewestAge=std::chrono::milliseconds(500);
// The words for how settled the direction is, by its circular spread in degrees. Working numbers,
// not accuracy limits.
inline constexpr double kLevelSteadySpreadDegrees=15.;
inline constexpr double kLevelWaveringSpreadDegrees=26.;
// How often the shown text may change while it keeps showing the same kind of value.
inline constexpr auto kLevelRefresh=std::chrono::seconds(1);

struct LevelObservation {LevelClock::time_point at{};double degrees{};};
struct CircularSummary {
    std::size_t count{};
    std::optional<double> mean_degrees; // 0 <= mean < 360; empty when the values cancel out
    double resultant{};                  // length of the mean direction, 0..1 (1: all the same)
    double spread_degrees{};             // circular spread sqrt(-2 ln R); infinite when R is 0
    LevelClock::time_point newest{};
};
// The circular mean of the values with now - window < at <= now. Empty when there is none.
inline std::optional<CircularSummary> CircularSummaryOf(std::span<const LevelObservation> values,
    LevelClock::time_point now,LevelClock::duration window=kLevelWindow){
    double c=0.,s=0.;CircularSummary summary;
    for(const auto& v:values){
        if(v.at>now || now-v.at>=window || !std::isfinite(v.degrees))continue;
        const double radians=v.degrees*std::numbers::pi/180.;
        c+=std::cos(radians);s+=std::sin(radians);
        if(!summary.count || v.at>summary.newest)summary.newest=v.at;
        ++summary.count;
    }
    if(!summary.count)return std::nullopt;
    const double length=std::sqrt(c*c+s*s);
    summary.resultant=(std::min)(1.,length/static_cast<double>(summary.count));
    if(summary.resultant>1e-9){
        double mean=std::atan2(s,c)*180./std::numbers::pi;
        if(mean<0)mean+=360.;
        if(mean>=360.)mean-=360.;
        summary.mean_degrees=mean;
        summary.spread_degrees=std::sqrt((std::max)(0.,-2.*std::log(summary.resultant)))*180./std::numbers::pi;
    }else summary.spread_degrees=std::numeric_limits<double>::infinity();
    return summary;
}
enum class LevelSteadiness {steady,wavering,unsettled};
inline LevelSteadiness LevelSteadinessOf(const CircularSummary& summary){
    if(!summary.mean_degrees)return LevelSteadiness::unsettled;
    if(summary.spread_degrees<=kLevelSteadySpreadDegrees)return LevelSteadiness::steady;
    if(summary.spread_degrees<=kLevelWaveringSpreadDegrees)return LevelSteadiness::wavering;
    return LevelSteadiness::unsettled;
}
// The values of the window that belong to the present run of frames: the newest one and, going back,
// each one whose newer neighbour is at most `gap` after it. Values from before a longer stop are left out,
// so a mean never bridges a stop.
inline std::vector<LevelObservation> LevelRecentRun(std::span<const LevelObservation> values,LevelClock::time_point now,
    LevelClock::duration window=kLevelWindow,LevelClock::duration gap=kLevelMaximumGap){
    std::vector<LevelObservation> inside;
    for(const auto& v:values)if(v.at<=now && now-v.at<window && std::isfinite(v.degrees))inside.push_back(v);
    if(inside.empty())return inside;
    std::stable_sort(inside.begin(),inside.end(),[](const LevelObservation& a,const LevelObservation& b){return a.at<b.at;});
    std::size_t first=inside.size()-1;
    while(first>0 && inside[first].at-inside[first-1].at<=gap)--first;
    inside.erase(inside.begin(),inside.begin()+static_cast<std::ptrdiff_t>(first));
    return inside;
}
// The one-second mean of a series of values: that of the present run, only when it has at least
// kLevelMinimumValues values covering at least kLevelMinimumSpan and its newest is no older than kLevelNewestAge.
inline std::optional<CircularSummary> LevelMeanOf(std::span<const LevelObservation> values,LevelClock::time_point now){
    const auto run=LevelRecentRun(values,now);
    if(run.size()<kLevelMinimumValues || run.back().at-run.front().at<kLevelMinimumSpan || now-run.back().at>kLevelNewestAge)return std::nullopt;
    return CircularSummaryOf(run,now);
}
inline const char* LevelSteadinessName(LevelSteadiness steadiness){
    return steadiness==LevelSteadiness::steady?"steady":steadiness==LevelSteadiness::wavering?"wavering":"unsettled";
}

// One received level sample with the time its frame arrived.
struct D810LevelRecord {LevelClock::time_point at{};D810LevelSample sample{};};
// The samples of about the last two seconds, oldest first. Bounded in time and in count.
class D810LevelHistory {
public:
    static constexpr auto kKeep=std::chrono::seconds(2);
    static constexpr std::size_t kMaximum=256;
    void Add(LevelClock::time_point at,const D810LevelSample& sample){
        records_.push_back({at,sample});
        std::size_t drop=0;
        while(drop<records_.size() && (at-records_[drop].at>kKeep || records_.size()-drop>kMaximum))++drop;
        if(drop)records_.erase(records_.begin(),records_.begin()+static_cast<std::ptrdiff_t>(drop));
    }
    void Clear(){records_.clear();}
    std::span<const D810LevelRecord> Records() const{return records_;}
private:
    std::vector<D810LevelRecord> records_;
};

// What the screen and the log show: the pose of the newest sample, and the circular means over the
// window of the samples in that same pose. `ready` is false while they do not make a mean (too few, too
// short a time, or the newest too old); nothing is then shown as a value.
struct D810LevelReading {
    D810LevelPose pose{D810LevelPose::none};
    bool ready{};
    std::optional<CircularSummary> roll,pitch; // measured values only; each a LevelMeanOf, so with enough values over enough time
    bool roll_collecting{};                    // some roll values are measured in the window, but they do not make a mean yet
};
inline D810LevelReading D810LevelReadingOf(std::span<const D810LevelRecord> records,LevelClock::time_point now){
    D810LevelReading reading;
    const D810LevelRecord* newest=nullptr;
    for(const auto& r:records)if(r.at<=now && (!newest || r.at>=newest->at))newest=&r;
    if(!newest)return reading;
    reading.pose=D810LevelPoseOf(newest->sample);
    if(reading.pose==D810LevelPose::none || now-newest->at>kLevelNewestAge)return reading;
    std::vector<LevelObservation> roll,pitch;
    for(const auto& r:records){
        if(D810LevelPoseOf(r.sample)!=reading.pose)continue;
        if(r.sample.roll.measured)roll.push_back({r.at,r.sample.roll.degrees});
        if(r.sample.pitch.measured)pitch.push_back({r.at,r.sample.pitch.degrees});
    }
    reading.roll=LevelMeanOf(roll,now);reading.pitch=LevelMeanOf(pitch,now);
    if(!reading.roll){const auto some=CircularSummaryOf(roll,now);reading.roll_collecting=some && some->count>0;}
    // Near horizontal is decided by the pitch, the lens pointing down by the roll.
    reading.ready=reading.pose==D810LevelPose::near_horizontal?reading.pitch.has_value():reading.roll.has_value();
    return reading;
}
// The text of the level area of one camera and what kind of value it shows. `reading_shown` is true
// when a ready reading stands behind the text: near horizontal, its numbers; lens down, the pose (no
// number of that reading is shown). `line_degrees` is the dial's line in signed degrees (empty: no dial).
enum class LevelHoldKind {none,horizontal,downward};
struct D810LevelPresentation {
    std::wstring label,note;
    std::optional<double> line_degrees;
    bool reading_shown{};
    LevelHoldKind kind{LevelHoldKind::none};
    bool lens_down{};   // the body does not say near horizontal (lens down, no value, video stopped or late, no data): the area shows the tilt against the mat, not these words (#440)
};
// The text is renewed at most once per interval while it keeps showing the same kind of value, so the
// last digit does not flicker from frame to frame. A text that shows no value (gathering, no value,
// stopped, stale, no data) is never kept, and neither is one of another kind (the pose changed): those
// switch at once. Takes the time it is given and never reads a clock.
template<class T> struct LevelHeld {LevelHoldKind kind{LevelHoldKind::none};LevelClock::time_point at{};T value{};};
template<class T> const T& LevelHoldStep(LevelHeld<T>& held,LevelHoldKind kind,const T& fresh,LevelClock::time_point now,
    LevelClock::duration interval=kLevelRefresh){
    const bool keep=kind!=LevelHoldKind::none && held.kind==kind && now>=held.at && now-held.at<interval;
    if(!keep){held.kind=kind;held.at=now;held.value=fresh;}
    return held.value;
}
// The one-second fields for the periodic log. A mean that is not there is written "none".
inline std::string D810LevelReadingLogFields(const D810LevelReading& reading){
    std::ostringstream s;s.imbue(std::locale::classic());s<<std::fixed;
    s<<" level_mean_ready="<<(reading.ready?1:0);
    const auto fields=[&](const char* name,const std::optional<CircularSummary>& summary){
        const bool mean=summary && summary->mean_degrees;
        s<<' '<<name<<"_mean_1s=";if(mean)s<<std::setprecision(3)<<*summary->mean_degrees;else s<<"none";
        s<<' '<<name<<"_spread_1s=";if(mean)s<<std::setprecision(2)<<summary->spread_degrees;else s<<"none";
        s<<' '<<name<<"_count_1s="<<(summary?summary->count:0u);
        s<<' '<<name<<"_steadiness="<<(summary?LevelSteadinessName(LevelSteadinessOf(*summary)):"none");
    };
    fields("roll",reading.roll);fields("pitch",reading.pitch);
    return s.str();
}
}
