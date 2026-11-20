// #440: the circular mean of the body's level values over about one second, how settled it is, and
// the reading the screen shows. Made-up values and time stamps only; no camera, no clock.
#include "a0/phase0/experimental/d810_level_average.hpp"
#include <cmath>
#include <iostream>
#include <vector>
using namespace a0::phase0::experimental;
namespace {
using namespace std::chrono_literals;
const LevelClock::time_point t0=LevelClock::time_point{}+100s;
double Gap(double a,double b){const double d=std::fmod(std::fabs(a-b),360.);return d>180.?360.-d:d;}
D810LevelSample Sample(std::uint32_t roll,std::uint32_t pitch){return {D810LevelAngleOf(roll),D810LevelAngleOf(pitch),D810LevelAngleOf(0xffffffffu)};}
std::uint32_t Word(double degrees){return static_cast<std::uint32_t>(std::llround(degrees*65536.));}
constexpr std::uint32_t kUnmeasured=0xffffffffu;
}
int main(){
    int failures=0,checks=0;
    auto check=[&](bool value){++checks;if(!value)++failures;};
    const auto close_to=[](double a,double b,double tolerance=1e-9){return std::fabs(a-b)<=tolerance;};
    const auto summary_of=[&](std::vector<double> degrees,LevelClock::duration step=50ms){
        std::vector<LevelObservation> values;
        for(std::size_t i=0;i<degrees.size();++i)values.push_back({t0-step*static_cast<int>(degrees.size()-1-i),degrees[i]});
        return CircularSummaryOf(values,t0);
    };
    // Empty: no summary.
    check(!CircularSummaryOf({},t0));
    // One value: that value, fully settled.
    {auto s=summary_of({123.25});check(s && s->count==1 && s->mean_degrees && close_to(*s->mean_degrees,123.25) && close_to(s->resultant,1.) && close_to(s->spread_degrees,0.,1e-4));
     check(s && LevelSteadinessOf(*s)==LevelSteadiness::steady && s->newest==t0);}
    // All the same: that value, spread 0.
    {auto s=summary_of(std::vector<double>(20,77.5));check(s && s->count==20 && close_to(*s->mean_degrees,77.5,1e-9) && s->spread_degrees<1e-4);}
    // Across 0 and 360: the mean is near 0, never 180.
    {auto s=summary_of({358.,359.,1.,2.});check(s && s->mean_degrees && Gap(*s->mean_degrees,0.)<1e-9 && *s->mean_degrees>=0. && *s->mean_degrees<360.);
     check(s && s->spread_degrees<2.);}
    {auto s=summary_of({350.,10.});check(s && s->mean_degrees && Gap(*s->mean_degrees,0.)<1e-9 && close_to(s->resultant,std::cos(10.*std::numbers::pi/180.),1e-12));}
    {auto s=summary_of({359.5,0.5,359.5,0.5});check(s && s->mean_degrees && Gap(*s->mean_degrees,0.)<1e-9);}
    {auto s=summary_of({170.,190.});check(s && s->mean_degrees && close_to(*s->mean_degrees,180.,1e-9));}
    {auto s=summary_of({10.,20.});check(s && s->mean_degrees && close_to(*s->mean_degrees,15.,1e-9));}
    {auto s=summary_of({300.,320.});check(s && s->mean_degrees && close_to(*s->mean_degrees,310.,1e-9));}
    // Spread of two values d apart from their middle: R = cos d, spread = sqrt(-2 ln cos d).
    for(double d:{5.,20.,40.}){
        auto s=summary_of({100.-d,100.+d});const double r=std::cos(d*std::numbers::pi/180.);
        check(s && close_to(s->resultant,r,1e-12) && close_to(s->spread_degrees,std::sqrt(-2.*std::log(r))*180./std::numbers::pi,1e-9));
        check(s && LevelSteadinessOf(*s)==(d==5.?LevelSteadiness::steady:d==20.?LevelSteadiness::wavering:LevelSteadiness::unsettled));
    }
    // Scattered over the whole circle: no direction, unsettled.
    {auto s=summary_of({0.,90.,180.,270.});check(s && !s->mean_degrees && std::isinf(s->spread_degrees) && LevelSteadinessOf(*s)==LevelSteadiness::unsettled);}
    {auto s=summary_of({0.,180.});check(s && !s->mean_degrees && LevelSteadinessOf(*s)==LevelSteadiness::unsettled);}
    {std::vector<double> all;for(int i=0;i<36;++i)all.push_back(i*10.);auto s=summary_of(all,20ms);check(s && s->count==36 && s->resultant<1e-9 && !s->mean_degrees);}
    {auto s=summary_of({0.,120.,240.,10.,130.,250.});check(s && s->spread_degrees>kLevelWaveringSpreadDegrees && LevelSteadinessOf(*s)==LevelSteadiness::unsettled);}
    // The spread words at their limits.
    {CircularSummary s;s.count=10;s.mean_degrees=1.;s.spread_degrees=kLevelSteadySpreadDegrees;check(LevelSteadinessOf(s)==LevelSteadiness::steady);
     s.spread_degrees=std::nextafter(kLevelSteadySpreadDegrees,100.);check(LevelSteadinessOf(s)==LevelSteadiness::wavering);
     s.spread_degrees=kLevelWaveringSpreadDegrees;check(LevelSteadinessOf(s)==LevelSteadiness::wavering);
     s.spread_degrees=std::nextafter(kLevelWaveringSpreadDegrees,100.);check(LevelSteadinessOf(s)==LevelSteadiness::unsettled);
     s.mean_degrees.reset();s.spread_degrees=0.;check(LevelSteadinessOf(s)==LevelSteadiness::unsettled);}
    // A number is given only for a direction that does not scatter too much: not with a mean that scatters over the limit, not without a mean.
    {auto s=summary_of({100.-5.,100.+5.});check(LevelDirectionToShow(*s) && close_to(*LevelDirectionToShow(*s),100.,1e-9));
     s=summary_of({100.-20.,100.+20.});check(LevelDirectionToShow(*s) && close_to(*LevelDirectionToShow(*s),100.,1e-9));
     s=summary_of({10.,100.,10.,100.});check(s && s->mean_degrees && close_to(*s->mean_degrees,55.,1e-9) && !LevelDirectionToShow(*s));
     s=summary_of({0.,180.});check(s && !LevelDirectionToShow(*s));}
    check(std::string(LevelSteadinessName(LevelSteadiness::steady))=="steady" && std::string(LevelSteadinessName(LevelSteadiness::wavering))=="wavering" &&
        std::string(LevelSteadinessName(LevelSteadiness::unsettled))=="unsettled");
    // Old values are dropped: exactly one second old and older are out, 999 ms is in, a value after now is out.
    {std::vector<LevelObservation> v{{t0-2s,180.},{t0-1s,180.},{t0-999ms,10.},{t0,20.},{t0+1ms,180.}};
     auto s=CircularSummaryOf(v,t0);check(s && s->count==2 && close_to(*s->mean_degrees,15.,1e-9) && s->newest==t0);
     check(!CircularSummaryOf(std::span<const LevelObservation>(v.data(),2),t0));
     s=CircularSummaryOf(v,t0,2001ms);check(s && s->count==4);}
    // A value that is not a number is skipped.
    {std::vector<LevelObservation> v{{t0,std::nan("")},{t0,30.}};auto s=CircularSummaryOf(v,t0);check(s && s->count==1 && close_to(*s->mean_degrees,30.,1e-9));}

    // The reading: the newest sample decides the pose, the means use that pose's samples in the window.
    const auto records_of=[&](std::vector<D810LevelSample> samples,LevelClock::duration step=50ms){
        std::vector<D810LevelRecord> records;
        for(std::size_t i=0;i<samples.size();++i)records.push_back({t0-step*static_cast<int>(samples.size()-1-i),samples[i]});
        return records;
    };
    check(!D810LevelReadingOf({},t0).ready && D810LevelReadingOf({},t0).pose==D810LevelPose::none);
    {// Lens down, 20 values: the roll direction, no pitch.
     std::vector<D810LevelSample> down;for(int i=0;i<20;++i)down.push_back(Sample(Word(i%2?44.:46.),kUnmeasured));
     auto r=D810LevelReadingOf(records_of(down),t0);
     check(r.pose==D810LevelPose::downward && r.ready && r.roll && r.roll->count==20 && close_to(*r.roll->mean_degrees,45.,1e-6) && !r.pitch);
     check(r.roll && LevelSteadinessOf(*r.roll)==LevelSteadiness::steady);
     // Nine values in the window are too few.
     auto nine=records_of(std::vector<D810LevelSample>(down.begin(),down.begin()+9));check(D810LevelReadingOf(nine,t0).pose==D810LevelPose::downward && !D810LevelReadingOf(nine,t0).ready);
     auto ten=records_of(std::vector<D810LevelSample>(down.begin(),down.begin()+10));check(D810LevelReadingOf(ten,t0).ready);
     // Spread over two seconds: only those inside one second count (20 at 100 ms: 10 inside; at 120 ms: 9).
     auto slow=records_of(down,100ms);auto rs=D810LevelReadingOf(slow,t0);check(rs.ready && rs.roll->count==10);
     auto slower=records_of(down,120ms);check(!D810LevelReadingOf(slower,t0).ready);
     // The newest value is more than half a second old: nothing ready.
     check(D810LevelReadingOf(records_of(down),t0+500ms).ready && !D810LevelReadingOf(records_of(down),t0+501ms).ready);
     // Values after now are not used.
     auto future=records_of(down);future.push_back({t0+10ms,Sample(Word(200.),0)});
     auto rf=D810LevelReadingOf(future,t0);check(rf.pose==D810LevelPose::downward && rf.ready && rf.roll->count==20);}
    {// Lens down, the direction swinging far (10 and 100 degrees alternating): a mean exists, the scatter is over the limit.
     std::vector<D810LevelSample> down;for(int i=0;i<20;++i)down.push_back(Sample(Word(i%2?100.:10.),kUnmeasured));
     auto r=D810LevelReadingOf(records_of(down),t0);
     check(r.pose==D810LevelPose::downward && r.ready && r.roll && r.roll->mean_degrees && close_to(*r.roll->mean_degrees,55.,1e-6));
     check(r.roll && r.roll->spread_degrees>kLevelWaveringSpreadDegrees && LevelSteadinessOf(*r.roll)==LevelSteadiness::unsettled);}
    {// Roll measured in some frames but fewer than the least needed: collecting, not "unmeasured". Near horizontal the pitch is ready.
     std::vector<D810LevelSample> some;for(int i=0;i<20;++i)some.push_back(i<9?Sample(Word(2.),Word(1.)):Sample(kUnmeasured,Word(1.)));
     auto r=D810LevelReadingOf(records_of(some),t0);check(r.pose==D810LevelPose::near_horizontal && r.ready && r.pitch && !r.roll && r.roll_collecting);
     some[9]=Sample(Word(2.),Word(1.));r=D810LevelReadingOf(records_of(some),t0);check(r.roll && r.roll->count==10 && !r.roll_collecting);
     std::vector<D810LevelSample> none;for(int i=0;i<20;++i)none.push_back(Sample(kUnmeasured,Word(1.)));
     r=D810LevelReadingOf(records_of(none),t0);check(r.ready && !r.roll && !r.roll_collecting);
     // A roll value older than the window does not count as collecting.
     std::vector<D810LevelSample> old_roll(25,Sample(kUnmeasured,Word(1.)));old_roll[0]=Sample(Word(2.),Word(1.));
     r=D810LevelReadingOf(records_of(old_roll,100ms),t0);check(r.ready && !r.roll && !r.roll_collecting);}
    {// Lens down across 0 and 360.
     std::vector<D810LevelSample> down;for(int i=0;i<12;++i)down.push_back(Sample(Word(i%2?359.75:0.25),kUnmeasured));
     auto r=D810LevelReadingOf(records_of(down),t0);check(r.ready && r.roll && Gap(*r.roll->mean_degrees,0.)<1e-6);}
    {// Lens down and the direction scattered: ready, but unsettled.
     std::vector<D810LevelSample> down;for(int i=0;i<20;++i)down.push_back(Sample(Word(std::fmod(i*97.,360.)),kUnmeasured));
     auto r=D810LevelReadingOf(records_of(down),t0);check(r.ready && r.roll && LevelSteadinessOf(*r.roll)==LevelSteadiness::unsettled);}
    {// Near horizontal: both means, from the samples of that pose.
     std::vector<D810LevelSample> level;for(int i=0;i<20;++i)level.push_back(Sample(Word(i%2?1.5:2.5),Word(i%2?359.5:0.5)));
     auto r=D810LevelReadingOf(records_of(level),t0);
     check(r.pose==D810LevelPose::near_horizontal && r.ready && r.roll && r.pitch && close_to(*r.roll->mean_degrees,2.,1e-6) && Gap(*r.pitch->mean_degrees,0.)<1e-6);
     // Roll unmeasured: still ready (the pitch decides), without a roll.
     std::vector<D810LevelSample> no_roll;for(int i=0;i<20;++i)no_roll.push_back(Sample(kUnmeasured,Word(1.)));
     r=D810LevelReadingOf(records_of(no_roll),t0);check(r.pose==D810LevelPose::near_horizontal && r.ready && !r.roll && r.pitch);}
    {// The pose just changed: only the samples of the newest pose count.
     std::vector<D810LevelSample> mixed;for(int i=0;i<15;++i)mixed.push_back(Sample(Word(10.),Word(1.)));
     for(int i=0;i<3;++i)mixed.push_back(Sample(Word(200.),kUnmeasured));
     auto r=D810LevelReadingOf(records_of(mixed),t0);check(r.pose==D810LevelPose::downward && !r.ready);
     for(int i=0;i<10;++i)mixed.push_back(Sample(Word(200.),kUnmeasured));
     r=D810LevelReadingOf(records_of(mixed),t0);check(r.pose==D810LevelPose::downward && r.ready && r.roll->count==13 && close_to(*r.roll->mean_degrees,200.,1e-6));}
    {// Nothing measured in the newest sample: no value.
     std::vector<D810LevelSample> none(20,Sample(kUnmeasured,kUnmeasured));
     auto r=D810LevelReadingOf(records_of(none),t0);check(r.pose==D810LevelPose::none && !r.ready && !r.roll && !r.pitch);}
    // The log fields of the one-second reading.
    {std::vector<D810LevelSample> down;for(int i=0;i<20;++i)down.push_back(Sample(Word(45.),kUnmeasured));
     auto r=D810LevelReadingOf(records_of(down),t0);
     check(D810LevelReadingLogFields(r)==" level_mean_ready=1 roll_mean_1s=45.000 roll_spread_1s=0.00 roll_count_1s=20 roll_steadiness=steady"
        " pitch_mean_1s=none pitch_spread_1s=none pitch_count_1s=0 pitch_steadiness=none");
     check(D810LevelReadingLogFields(D810LevelReading{})==" level_mean_ready=0 roll_mean_1s=none roll_spread_1s=none roll_count_1s=0 roll_steadiness=none"
        " pitch_mean_1s=none pitch_spread_1s=none pitch_count_1s=0 pitch_steadiness=none");
     D810LevelReading cancelled;cancelled.pose=D810LevelPose::downward;cancelled.ready=true;cancelled.roll=CircularSummary{10,std::nullopt,0.,std::numeric_limits<double>::infinity(),t0};
     check(D810LevelReadingLogFields(cancelled)==" level_mean_ready=1 roll_mean_1s=none roll_spread_1s=none roll_count_1s=10 roll_steadiness=unsettled"
        " pitch_mean_1s=none pitch_spread_1s=none pitch_count_1s=0 pitch_steadiness=none");}
    // The history keeps about two seconds and at most its bound.
    {D810LevelHistory history;for(int i=0;i<100;++i)history.Add(t0+i*50ms,Sample(Word(1.),kUnmeasured));
     const auto kept=history.Records();check(kept.size()==41 && kept.front().at==t0+59*50ms && kept.back().at==t0+99*50ms);
     D810LevelHistory dense;for(int i=0;i<1000;++i)dense.Add(t0+i*1ms,Sample(Word(1.),kUnmeasured));
     check(dense.Records().size()==D810LevelHistory::kMaximum && dense.Records().back().at==t0+999ms);
     dense.Clear();check(dense.Records().empty());}
    // The working numbers of the scatter words and of the renewal.
    check(kLevelSteadySpreadDegrees==15. && kLevelWaveringSpreadDegrees==26. && kLevelRefresh==1s);
    // The shown text is renewed at most once per second while it shows the same kind of value.
    {LevelHeld<int> held;
     check(LevelHoldStep(held,LevelHoldKind::downward,45,t0)==45);          // the first value is shown at once
     check(LevelHoldStep(held,LevelHoldKind::downward,47,t0+1ms)==45);      // a small change inside the second is not shown
     check(LevelHoldStep(held,LevelHoldKind::downward,52,t0+999ms)==45);
     check(LevelHoldStep(held,LevelHoldKind::downward,52,t0+1000ms)==52);   // the second is up: renewed
     check(LevelHoldStep(held,LevelHoldKind::downward,53,t0+1999ms)==52);   // the second runs from the renewal
     check(LevelHoldStep(held,LevelHoldKind::downward,53,t0+2000ms)==53);
     // Another kind of value (the pose changed) is shown at once, and then held on its own.
     check(LevelHoldStep(held,LevelHoldKind::horizontal,7,t0+2100ms)==7);
     check(LevelHoldStep(held,LevelHoldKind::horizontal,8,t0+2200ms)==7);
     check(LevelHoldStep(held,LevelHoldKind::downward,60,t0+2300ms)==60);
     // Text that shows no value is never kept, and what follows it is shown at once.
     check(LevelHoldStep(held,LevelHoldKind::none,-1,t0+2400ms)==-1);
     check(LevelHoldStep(held,LevelHoldKind::none,-2,t0+2401ms)==-2);
     check(LevelHoldStep(held,LevelHoldKind::downward,61,t0+2402ms)==61);
     check(LevelHoldStep(held,LevelHoldKind::none,-3,t0+2403ms)==-3);
     check(LevelHoldStep(held,LevelHoldKind::downward,62,t0+2404ms)==62);
     // A clock that goes back renews rather than holding for an unknown time.
     check(LevelHoldStep(held,LevelHoldKind::downward,63,t0+2000ms)==63);
     // The interval can be given.
     LevelHeld<int> quick;LevelHoldStep(quick,LevelHoldKind::downward,1,t0,100ms);
     check(LevelHoldStep(quick,LevelHoldKind::downward,2,t0+99ms,100ms)==1 && LevelHoldStep(quick,LevelHoldKind::downward,2,t0+100ms,100ms)==2);}
    {// A text held as a whole: the label, the note and the line stay together.
     LevelHeld<D810LevelPresentation> held;D810LevelPresentation a,b;a.label=L"a";a.note=L"x";a.line_degrees=1.;b.label=L"b";b.note=L"y";b.line_degrees=2.;
     a.kind=b.kind=LevelHoldKind::horizontal;
     check(LevelHoldStep(held,a.kind,a,t0).label==L"a");
     const auto& kept=LevelHoldStep(held,b.kind,b,t0+500ms);check(kept.label==L"a" && kept.note==L"x" && kept.line_degrees && *kept.line_degrees==1.);
     check(LevelHoldStep(held,b.kind,b,t0+1000ms).label==L"b");}
    std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
