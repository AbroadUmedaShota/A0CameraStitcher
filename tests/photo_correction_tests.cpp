// The decision of the photo correction (#437, docs/DECISIONS.md ADR-0046): the twelve rows of the table, their order, the edges of every
// comparison, the inputs that are not usable, the rule that a position changes in one row only, and the written codes. Pure arithmetic:
// camera, window, clock and file free, and it links no library of the project. Every line and every measured number here is made up for the
// test (none is a value of the product or of a measurement); the product reads its lines from the condition.
#include "a0/m2/experimental/photo_correction.hpp"
#include "a0/m2/experimental/seam_gate_line.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace ex=a0::m2::experimental;
namespace pc=a0::m2::experimental::photo_correction;

// The result of the first stage is a variant of a verdict and "a remake is needed", and it is not a bool: the form `if(!early)` that would
// read "no answer yet" as "go on and replace the position" cannot be written. "A remake is needed" holds no outcome and has no
// ChangesPosition, so nothing can read a correction out of it.
static_assert(std::is_same_v<pc::BeforeRemake,std::variant<pc::Verdict,pc::NeedsRemake>>);
static_assert(!std::is_constructible_v<bool,pc::BeforeRemake>);
static_assert(!std::is_convertible_v<pc::BeforeRemake,bool>);
static_assert(std::is_empty_v<pc::NeedsRemake>);
namespace {
template<class T,class=void>struct HasChangesPosition:std::false_type{};
template<class T>struct HasChangesPosition<T,std::void_t<decltype(std::declval<const T&>().ChangesPosition())>>:std::true_type{};
}
static_assert(HasChangesPosition<pc::Verdict>::value);          // the detector itself sees a member when there is one
static_assert(!HasChangesPosition<pc::NeedsRemake>::value);
static_assert(!HasChangesPosition<pc::BeforeRemake>::value);
// The seam gate's line is a constant expression and reads its operands in the order maximum, guard band, limit.
static_assert(!ex::SeamLineExceeded(1.5,0.5,2.0) && ex::SeamLineExceeded(1.75,0.5,2.0) && !ex::SeamLineExceeded(0.5,1.5,2.0));
// Row 11 is a constant expression too and reads its operands in the order remade maximum, guard band, given maximum.
static_assert(pc::RemadeIsBetter(1.0,0.5,2.0) && !pc::RemadeIsBetter(1.5,0.5,2.0) && !pc::RemadeIsBetter(0.5,1.0,1.25));

namespace {
long long checks=0;int failures=0;
void Check(bool value,const char* what,int line){++checks;if(!value){++failures;std::cerr<<"FAILED line "<<line<<": "<<what<<'\n';}}
#define CHECK(expr) Check((expr),#expr,__LINE__)

constexpr double kInf=std::numeric_limits<double>::infinity();
constexpr double kNaN=std::numeric_limits<double>::quiet_NaN();

// Made-up lines and measurements. The input below passes every row, with room on both sides of every comparison.
constexpr double kLimit=2.0,kGuard=0.5;      // the seam gate's line and guard band
constexpr double kMinimumDifference=6.0;     // the lower limit of the seam difference
constexpr double kDifference=9.0;
constexpr double kGivenMaximum=11.0;
constexpr double kRemadeMaximum=4.0;

pc::Input Passing(){
    pc::Input in;
    in.position_given=true;
    in.minimum_difference_px=kMinimumDifference;
    in.position_set_by_hand=false;
    in.estimate_present=true;in.estimate_trusted=true;in.candidate_present=true;
    in.within_range=true;
    in.difference_px=kDifference;
    in.gate_given_maximum_px=kGivenMaximum;
    in.gate_limit_px=kLimit;in.gate_guard_band_px=kGuard;
    in.time_budget_allows_remake=true;
    in.gate_remade_maximum_px=kRemadeMaximum;
    in.gate_remade_placement_mismatch=false;
    return in;
}
pc::Outcome OutcomeOf(const pc::Input& in){return pc::Decide(in).outcome;}
bool Is(const pc::Input& in,pc::Outcome expected){return OutcomeOf(in)==expected;}
bool NeedsRemakeOf(const pc::Input& in){return std::holds_alternative<pc::NeedsRemake>(pc::DecideBeforeRemake(in));}

// ---- Each row on its own ----
// `row` is the row (1 to 11) that the input is made to stop at, `variant` picks one of the several ways row 4 can hold: 0 and 1 are read before
// row 5 (an estimate that is not trusted, or none), 2 is read after it (no candidate mapping). The input is the passing one with the one thing
// changed that stops it at that row.
void BreakRow(pc::Input& in,int row,int variant=0){
    switch(row){
    case 1:in.position_given=false;break;
    case 2:in.minimum_difference_px.reset();break;
    case 3:in.position_set_by_hand=true;break;
    case 4:if(variant==0)in.estimate_trusted=false;else if(variant==1)in.estimate_present=false;else in.candidate_present=false;break;
    case 5:in.within_range=false;break;
    case 6:in.difference_px=*in.minimum_difference_px;break;
    case 7:in.gate_given_maximum_px.reset();break;
    case 8:in.gate_given_maximum_px=in.gate_limit_px-in.gate_guard_band_px;break;
    case 9:in.time_budget_allows_remake=false;break;
    case 10:in.gate_remade_maximum_px.reset();break;
    case 11:in.gate_remade_maximum_px=*in.gate_given_maximum_px-in.gate_guard_band_px;break;
    }
}

void EveryRowOnItsOwn(){
    CHECK(Is(Passing(),pc::Outcome::corrected));
    CHECK(pc::Decide(Passing()).ChangesPosition());
    struct Case {int row;int variant;pc::Outcome expected;};
    const std::vector<Case> cases{
        {1,0,pc::Outcome::not_given},{2,0,pc::Outcome::kept_not_enabled},{3,0,pc::Outcome::kept_by_hand},
        {4,0,pc::Outcome::kept_estimate_not_verified},{4,1,pc::Outcome::kept_estimate_not_verified},{4,2,pc::Outcome::kept_estimate_not_verified},
        {5,0,pc::Outcome::kept_beyond_range},{6,0,pc::Outcome::kept_difference_within_band},{7,0,pc::Outcome::kept_gate_unmeasured},
        {8,0,pc::Outcome::kept_gate_within_line},{9,0,pc::Outcome::kept_time_budget},{10,0,pc::Outcome::kept_remade_unmeasured},
        {11,0,pc::Outcome::kept_no_improvement}};
    for(const auto& c:cases){
        auto in=Passing();BreakRow(in,c.row,c.variant);
        const auto v=pc::Decide(in);
        CHECK(v.outcome==c.expected);
        CHECK(!v.ChangesPosition());
        CHECK(pc::OutcomeRow(v.outcome)==c.row);
    }
}

// The same cases through the first stage: rows 1 to 9 are decided before any remake, rows 10 and 11 are not.
void TheTwoStages(){
    for(int row=1;row<=11;++row){
        auto in=Passing();BreakRow(in,row);
        const auto early=pc::DecideBeforeRemake(in);
        const auto* decided=std::get_if<pc::Verdict>(&early);
        if(row<=9){
            CHECK(decided!=nullptr && !std::holds_alternative<pc::NeedsRemake>(early));
            if(decided)CHECK(*decided==pc::Decide(in));
        }else CHECK(decided==nullptr && std::holds_alternative<pc::NeedsRemake>(early));
    }
    // A caller that has not measured the remade composite yet: the remake is wanted, nothing is decided, and the whole table never corrects.
    auto in=Passing();in.gate_remade_maximum_px.reset();
    CHECK(NeedsRemakeOf(in));
    CHECK(Is(in,pc::Outcome::kept_remade_unmeasured));
    // The first stage does not read the remade composite: any value there, and either value of its placement mismatch, gives the same answer for
    // rows 1 to 9.
    for(int row=1;row<=9;++row){
        for(const std::optional<double> remade:{std::optional<double>{}, std::optional<double>{0.0}, std::optional<double>{kRemadeMaximum},
            std::optional<double>{kNaN}, std::optional<double>{kInf}}){
            for(const bool remade_mismatch:{false,true}){
                auto a=Passing();BreakRow(a,row);
                auto b=a;b.gate_remade_maximum_px=remade;b.gate_remade_placement_mismatch=remade_mismatch;
                CHECK(OutcomeOf(a)==OutcomeOf(b));
                CHECK(!NeedsRemakeOf(a) && !NeedsRemakeOf(b));
                const auto ea=pc::DecideBeforeRemake(a),eb=pc::DecideBeforeRemake(b);
                CHECK(std::get_if<pc::Verdict>(&ea) && std::get_if<pc::Verdict>(&eb) && *std::get_if<pc::Verdict>(&ea)==*std::get_if<pc::Verdict>(&eb));
            }
        }
    }
    // The outcomes that need the remade composite are exactly rows 10 to 12.
    for(const auto outcome:pc::kAllOutcomes)CHECK(pc::IsDecidedByRemake(outcome)==(pc::OutcomeRow(outcome)>=10));
    CHECK(!pc::IsDecidedByRemake(pc::Outcome::kept_time_budget));
    CHECK(pc::IsDecidedByRemake(pc::Outcome::kept_remade_unmeasured));
    CHECK(pc::IsDecidedByRemake(pc::Outcome::kept_no_improvement));
    CHECK(pc::IsDecidedByRemake(pc::Outcome::corrected));
}

// ---- The order of the rows ----
// Every set of rows that hold at once: the topmost of them decides. The changes are applied from row 11 up to row 1, because some of them touch
// the same field or read another one (rows 7 and 8 both change the maximum on the given position, rows 10 and 11 both change the remade one,
// and row 6 reads the lower limit that row 2 removes): applied in this order the higher row is the one that is seen. The rows are read in the
// order of the table, except that the part of row 4 that variant 2 breaks (no candidate mapping) is read after row 5. The grid runs for the
// four values of the two placement mismatches: when the first composite's placement was contradicted, the breaks of rows 8 and 11 stop nothing
// (its maximum is not read against the line or compared); when the remade composite's was, row 11 holds whenever rows 1 to 10 do not.
void TheTopRowDecides(){
    for(int mismatches=0;mismatches<4;++mismatches){
        const bool given_mismatch=(mismatches&1)!=0,remade_mismatch=(mismatches&2)!=0;
        for(int variant=0;variant<3;++variant){
            const std::array<int,11> order=variant==2 ? std::array<int,11>{1,2,3,5,4,6,7,8,9,10,11} : std::array<int,11>{1,2,3,4,5,6,7,8,9,10,11};
            for(unsigned mask=0;mask<(1u<<11);++mask){
                auto in=Passing();
                in.gate_given_placement_mismatch=given_mismatch;in.gate_remade_placement_mismatch=remade_mismatch;
                for(int row=11;row>=1;--row)if(mask&(1u<<(row-1)))BreakRow(in,row,variant);
                int top=12;
                for(const int row:order){
                    if(given_mismatch && (row==8 || row==11))continue;
                    if(mask&(1u<<(row-1))){top=row;break;}
                }
                if(remade_mismatch && top>11)top=11;
                const auto outcome=OutcomeOf(in);
                if(pc::OutcomeRow(outcome)!=top)std::cerr<<"mask "<<mask<<" variant "<<variant<<" mismatches "<<mismatches<<": row "<<pc::OutcomeRow(outcome)<<" expected "<<top<<'\n';
                CHECK(pc::OutcomeRow(outcome)==top);
                CHECK(pc::Decide(in).ChangesPosition()==(top==12));
                CHECK(NeedsRemakeOf(in)==(top>=10));
            }
        }
    }
    // Named pairs (a hand-set position that is also not verified, and so on): the upper row wins.
    {auto in=Passing();BreakRow(in,3);BreakRow(in,4);CHECK(Is(in,pc::Outcome::kept_by_hand));}
    {auto in=Passing();BreakRow(in,2);BreakRow(in,3);CHECK(Is(in,pc::Outcome::kept_not_enabled));}
    {auto in=Passing();BreakRow(in,1);BreakRow(in,3);CHECK(Is(in,pc::Outcome::not_given));}
    {auto in=Passing();BreakRow(in,4);BreakRow(in,5);CHECK(Is(in,pc::Outcome::kept_estimate_not_verified));}
    {auto in=Passing();BreakRow(in,4,2);BreakRow(in,5);CHECK(Is(in,pc::Outcome::kept_beyond_range));}
    {auto in=Passing();BreakRow(in,5);BreakRow(in,6);CHECK(Is(in,pc::Outcome::kept_beyond_range));}
    {auto in=Passing();BreakRow(in,6);BreakRow(in,9);CHECK(Is(in,pc::Outcome::kept_difference_within_band));}
}

// ---- The edges of every comparison ----
void TheEdges(){
    // The seam difference against the lower limit: equal is left alone, the next number above corrects, the next number below is left alone.
    {
        auto in=Passing();
        in.difference_px=kMinimumDifference;CHECK(Is(in,pc::Outcome::kept_difference_within_band));
        in.difference_px=std::nextafter(kMinimumDifference,kInf);CHECK(Is(in,pc::Outcome::corrected));
        in.difference_px=kMinimumDifference+1e-9;CHECK(Is(in,pc::Outcome::corrected));
        in.difference_px=std::nextafter(kMinimumDifference,0.0);CHECK(Is(in,pc::Outcome::kept_difference_within_band));
        in.difference_px=0.0;CHECK(Is(in,pc::Outcome::kept_difference_within_band));
    }
    // A lower limit of 0 is allowed: only a difference of 0 is left alone.
    {
        auto in=Passing();in.minimum_difference_px=0.0;
        in.difference_px=0.0;CHECK(Is(in,pc::Outcome::kept_difference_within_band));
        in.difference_px=-0.0;CHECK(Is(in,pc::Outcome::kept_difference_within_band));
        in.difference_px=std::numeric_limits<double>::denorm_min();CHECK(Is(in,pc::Outcome::corrected));
    }
    // The maximum on the given position against the line: maximum + guard band = limit is inside the line.
    {
        auto in=Passing();
        const double edge=kLimit-kGuard;
        in.gate_remade_maximum_px=0.0;
        in.gate_given_maximum_px=edge;CHECK(Is(in,pc::Outcome::kept_gate_within_line));
        in.gate_given_maximum_px=edge-1e-9;CHECK(Is(in,pc::Outcome::kept_gate_within_line));
        in.gate_given_maximum_px=edge+1e-9;CHECK(Is(in,pc::Outcome::corrected));
        in.gate_given_maximum_px=0.0;CHECK(Is(in,pc::Outcome::kept_gate_within_line));
    }
    // The same with a guard band of 0: the maximum on the limit is inside the line.
    {
        auto in=Passing();in.gate_guard_band_px=0.0;in.gate_remade_maximum_px=0.0;
        in.gate_given_maximum_px=kLimit;CHECK(Is(in,pc::Outcome::kept_gate_within_line));
        in.gate_given_maximum_px=kLimit+1e-9;CHECK(Is(in,pc::Outcome::corrected));
    }
    // The remade maximum against the given one: remade + guard band = given is not better, a little less is.
    {
        auto in=Passing();
        const double edge=kGivenMaximum-kGuard;
        in.gate_remade_maximum_px=edge;CHECK(Is(in,pc::Outcome::kept_no_improvement));
        in.gate_remade_maximum_px=std::nextafter(edge,0.0);CHECK(Is(in,pc::Outcome::corrected));
        in.gate_remade_maximum_px=edge-1e-9;CHECK(Is(in,pc::Outcome::corrected));
        in.gate_remade_maximum_px=edge+1e-9;CHECK(Is(in,pc::Outcome::kept_no_improvement));
        in.gate_remade_maximum_px=kGivenMaximum;CHECK(Is(in,pc::Outcome::kept_no_improvement));
        in.gate_remade_maximum_px=kGivenMaximum+3.0;CHECK(Is(in,pc::Outcome::kept_no_improvement));
        in.gate_remade_maximum_px=0.0;CHECK(Is(in,pc::Outcome::corrected));
    }
    // With a guard band of 0 the remade maximum has to be strictly below the given one.
    {
        auto in=Passing();in.gate_guard_band_px=0.0;
        in.gate_remade_maximum_px=kGivenMaximum;CHECK(Is(in,pc::Outcome::kept_no_improvement));
        in.gate_remade_maximum_px=std::nextafter(kGivenMaximum,0.0);CHECK(Is(in,pc::Outcome::corrected));
    }
    // A remade maximum that is itself beyond the line is still a correction when it is better (the decision does not loosen the line, and the
    // assessment of the remade composite is not this decision's).
    {
        auto in=Passing();in.gate_remade_maximum_px=kLimit+3.0;
        CHECK(kLimit+3.0+kGuard<kGivenMaximum);
        CHECK(Is(in,pc::Outcome::corrected));
    }
}

// ---- The border of rows 4 and 5 ----
// A trusted estimate beyond the range stops at row 5 even when it gave no mapping (a condition that does not apply beyond its range makes
// none, so the difference is not a number); an estimate that is not trusted stops at row 4 even beyond the range; a trusted estimate within the
// range that gave no mapping stops at row 4.
void TheBorderOfRowsFourAndFive(){
    {   // trusted, beyond the range, no candidate: row 5
        auto in=Passing();in.within_range=false;in.candidate_present=false;in.difference_px=kNaN;
        CHECK(Is(in,pc::Outcome::kept_beyond_range));
        const auto early=pc::DecideBeforeRemake(in);
        const auto* decided=std::get_if<pc::Verdict>(&early);
        CHECK(decided!=nullptr && decided->outcome==pc::Outcome::kept_beyond_range);
    }
    {   // not trusted, beyond the range: row 4
        auto in=Passing();in.estimate_trusted=false;in.within_range=false;
        CHECK(Is(in,pc::Outcome::kept_estimate_not_verified));
        in.candidate_present=false;in.difference_px=kNaN;
        CHECK(Is(in,pc::Outcome::kept_estimate_not_verified));
    }
    {   // trusted, within the range, no candidate: row 4
        auto in=Passing();in.candidate_present=false;in.difference_px=kNaN;
        CHECK(Is(in,pc::Outcome::kept_estimate_not_verified));
        auto with_difference=Passing();with_difference.candidate_present=false;
        CHECK(Is(with_difference,pc::Outcome::kept_estimate_not_verified));
    }
    // A trusted estimate beyond the range that did give a mapping and a difference: row 5 as well.
    {auto in=Passing();in.within_range=false;CHECK(Is(in,pc::Outcome::kept_beyond_range));}
    // No estimate at all, beyond the range: row 4.
    {auto in=Passing();in.estimate_present=false;in.within_range=false;CHECK(Is(in,pc::Outcome::kept_estimate_not_verified));}
}

// ---- Row 11 ----
// The one expression: the remade maximum plus the guard band is below the given maximum. It is compared with the expression written out here, on
// a grid, at its edges and with numbers that are not usable, so that a change of the operands or of the comparison is seen.
void TheRemadeComparison(){
    for(const double given:{0.75,2.0,3.25})
        for(const double guard:{0.0,0.25,0.5})
            for(int i=-8;i<=60;++i){
                const double remade=0.125*i;
                CHECK(pc::RemadeIsBetter(remade,guard,given)==(remade+guard<given));
            }
    {
        const std::array<double,7> specials{kNaN,kInf,-kInf,-1.0,0.0,0.5,2.0};
        for(const double given:specials)for(const double guard:specials)for(const double remade:specials)
            CHECK(pc::RemadeIsBetter(remade,guard,given)==(remade+guard<given));
        for(const double given:{0.75,2.0,3.25})
            for(const double guard:{0.0,0.25,0.5}){
                const double edge=given-guard;
                CHECK(!pc::RemadeIsBetter(edge,guard,given));
                for(const double remade:{edge,std::nextafter(edge,kInf),std::nextafter(edge,-kInf),edge+1e-9,edge-1e-9})
                    CHECK(pc::RemadeIsBetter(remade,guard,given)==(remade+guard<given));
            }
        CHECK(!pc::RemadeIsBetter(kNaN,0.5,2.0));
        CHECK(!pc::RemadeIsBetter(1.0,kNaN,2.0));
        CHECK(!pc::RemadeIsBetter(1.0,0.5,kNaN));
    }
    // The decision uses it: on either side of the edge it gives the two outcomes.
    {auto in=Passing();in.gate_remade_maximum_px=kGivenMaximum-kGuard;CHECK(Is(in,pc::Outcome::kept_no_improvement));}
    {auto in=Passing();in.gate_remade_maximum_px=kGivenMaximum-kGuard-0.25;CHECK(Is(in,pc::Outcome::corrected));}
}

// ---- A contradicted placement ----
// The seam gate found the placement contradicted by its wide search. On the first composite its maximum says nothing, so row 8 does not keep
// the position and row 11 does not compare; on the remade composite the remake is never taken.
void TheContradictedPlacement(){
    const double inside=kLimit-kGuard;   // a maximum inside the line
    {   // first inside the line and contradicted: a remake is needed; a remake that is not contradicted is taken even with a larger maximum
        auto in=Passing();in.gate_given_maximum_px=inside;in.gate_given_placement_mismatch=true;
        CHECK(NeedsRemakeOf(in));
        CHECK(kRemadeMaximum>inside);
        CHECK(Is(in,pc::Outcome::corrected));
        CHECK(pc::Decide(in).ChangesPosition());
        in.gate_remade_placement_mismatch=true;   // the remake is contradicted as well: not taken
        CHECK(Is(in,pc::Outcome::kept_no_improvement));
        CHECK(!pc::Decide(in).ChangesPosition());
    }
    {   // first beyond the line and not contradicted; the remake contradicted with a maximum of 0: not taken
        auto in=Passing();in.gate_remade_maximum_px=0.0;in.gate_remade_placement_mismatch=true;
        CHECK(Is(in,pc::Outcome::kept_no_improvement));
    }
    {   // first contradicted: no time plan for the remake, or a remake that was not measured
        auto in=Passing();in.gate_given_maximum_px=inside;in.gate_given_placement_mismatch=true;
        auto no_time=in;no_time.time_budget_allows_remake=false;CHECK(Is(no_time,pc::Outcome::kept_time_budget));
        auto unmeasured=in;unmeasured.gate_remade_maximum_px.reset();CHECK(Is(unmeasured,pc::Outcome::kept_remade_unmeasured));
        for(const double value:{kNaN,-1.0,kInf}){auto bad=in;bad.gate_remade_maximum_px=value;CHECK(Is(bad,pc::Outcome::kept_remade_unmeasured));}
    }
    // First contradicted and one of the rows 1 to 7 holds: that row (the mismatch does not skip a row above row 8).
    for(int row=1;row<=7;++row){
        for(int variant=0;variant<(row==4?3:1);++variant){
            auto in=Passing();in.gate_given_placement_mismatch=true;BreakRow(in,row,variant);
            CHECK(pc::OutcomeRow(OutcomeOf(in))==row);
        }
    }
    {   // first beyond the line and contradicted; the remake not contradicted with a larger maximum than the first: taken
        auto in=Passing();in.gate_given_placement_mismatch=true;in.gate_remade_maximum_px=kGivenMaximum+2.0;
        CHECK(Is(in,pc::Outcome::corrected));
        in.gate_remade_maximum_px=kGivenMaximum;CHECK(Is(in,pc::Outcome::corrected));
    }
    {   // an input that passes every row but leaves the remade composite's mismatch as the default: never corrects
        CHECK(pc::Input{}.gate_remade_placement_mismatch);
        CHECK(!pc::Input{}.gate_given_placement_mismatch);
        auto in=Passing();in.gate_remade_placement_mismatch=pc::Input{}.gate_remade_placement_mismatch;
        CHECK(Is(in,pc::Outcome::kept_no_improvement));
        CHECK(!pc::Decide(in).ChangesPosition());
    }
    // Without any mismatch the rows are as before: the first inside the line keeps the position.
    {auto in=Passing();in.gate_given_maximum_px=inside;CHECK(Is(in,pc::Outcome::kept_gate_within_line));}
}

// ---- Rows 8, 9, 11 and 12 ----
// The two functions against expressions written out here, on a grid, at their edges and with numbers that are not usable.
void TheRemakeFunctions(){
    const auto calls=[](double maximum,double guard,double limit,bool mismatch){return mismatch || maximum+guard>limit;};
    const auto taken=[](double remade,bool remade_mismatch,double given,bool given_mismatch,double guard){
        if(remade_mismatch)return false;
        if(!(std::isfinite(remade) && remade>=0))return false;
        return given_mismatch || remade+guard<given;
    };
    for(const bool mismatch:{false,true})
        for(const double limit:{0.75,2.0,3.25})
            for(const double guard:{0.0,0.25,0.5})
                for(int i=-8;i<=60;++i){
                    const double maximum=0.125*i;
                    CHECK(pc::GateCallsForRemake(maximum,guard,limit,mismatch)==calls(maximum,guard,limit,mismatch));
                }
    for(const bool rm:{false,true})for(const bool gm:{false,true})
        for(const double given:{0.75,2.0,3.25})
            for(const double guard:{0.0,0.25,0.5})
                for(int i=-8;i<=60;++i){
                    const double remade=0.125*i;
                    CHECK(pc::RemadeIsTaken(remade,rm,given,gm,guard)==taken(remade,rm,given,gm,guard));
                }
    {
        const std::array<double,7> specials{kNaN,kInf,-kInf,-1.0,0.0,0.5,2.0};
        for(const bool m:{false,true})
            for(const double a:specials)for(const double b:specials)for(const double c:specials){
                CHECK(pc::GateCallsForRemake(a,b,c,m)==calls(a,b,c,m));
                for(const bool m2:{false,true})CHECK(pc::RemadeIsTaken(a,m,b,m2,c)==taken(a,m,b,m2,c));
            }
        for(const double limit:{0.75,2.0,3.25})
            for(const double guard:{0.0,0.25,0.5}){
                const double edge=limit-guard;
                CHECK(!pc::GateCallsForRemake(edge,guard,limit,false));
                CHECK(pc::GateCallsForRemake(edge,guard,limit,true));
                // One step above the edge may round back onto the line when the guard band is added: compare with the expression.
                CHECK(pc::GateCallsForRemake(std::nextafter(edge,kInf),guard,limit,false)==(std::nextafter(edge,kInf)+guard>limit));
                CHECK(pc::GateCallsForRemake(edge+1e-9,guard,limit,false));
                CHECK(!pc::RemadeIsTaken(edge,false,limit,false,guard));
                CHECK(pc::RemadeIsTaken(edge,false,limit,true,guard));
                CHECK(pc::RemadeIsTaken(std::nextafter(edge,-kInf),false,limit,false,guard)==(std::nextafter(edge,-kInf)+guard<limit));
                CHECK(!pc::RemadeIsTaken(0.0,true,limit,true,guard));
            }
        // A placement mismatch calls for a remake whatever the numbers, and a contradicted remake is never taken.
        CHECK(pc::GateCallsForRemake(kNaN,kNaN,kNaN,true));
        CHECK(!pc::GateCallsForRemake(kNaN,0.5,2.0,false));
        CHECK(pc::GateCallsForRemake(kInf,0.5,2.0,false));
        CHECK(!pc::RemadeIsTaken(0.0,true,kInf,false,0.0));
        CHECK(!pc::RemadeIsTaken(kNaN,false,2.0,true,0.5));
        CHECK(!pc::RemadeIsTaken(kInf,false,2.0,true,0.5));
        CHECK(!pc::RemadeIsTaken(-1.0,false,2.0,true,0.5));
        CHECK(pc::RemadeIsTaken(0.0,false,kNaN,true,0.5));
        CHECK(!pc::RemadeIsTaken(0.0,false,kNaN,false,0.5));
    }
}

// ---- Inputs that are not usable ----
// None of them reads as a number. Each one is read as "not measured" at the row that needs it (or as "not enabled" for the lower limit), and
// none of them ever corrects.
void UnusableInputs(){
    const std::array<double,4> bad{kNaN,-1.0,-kInf,kInf};
    // The lower limit: not a usable number is the same as no field.
    for(const double value:bad){auto in=Passing();in.minimum_difference_px=value;CHECK(Is(in,pc::Outcome::kept_not_enabled));}
    // The seam difference: it could not be measured, so there is no difference to correct with (row 4 within the range, row 5 beyond it).
    for(const double value:bad){auto in=Passing();in.difference_px=value;CHECK(Is(in,pc::Outcome::kept_estimate_not_verified));}
    for(const double value:bad){auto in=Passing();in.difference_px=value;in.within_range=false;CHECK(Is(in,pc::Outcome::kept_beyond_range));}
    // The maximum on the given position: not measured.
    for(const double value:bad){auto in=Passing();in.gate_given_maximum_px=value;CHECK(Is(in,pc::Outcome::kept_gate_unmeasured));}
    // The remade maximum: not measured.
    for(const double value:bad){auto in=Passing();in.gate_remade_maximum_px=value;CHECK(Is(in,pc::Outcome::kept_remade_unmeasured));}
    // The lines: a gate that was measured against lines that cannot be used is not a measurement.
    {
        const std::array<std::array<double,2>,9> lines{{
            {kNaN,kGuard},{kLimit,kNaN},{0.0,kGuard},{-kLimit,kGuard},{kLimit,-kGuard},{kInf,kGuard},{kLimit,kInf},
            {kLimit,kLimit},{kLimit,kLimit+1.0}}};
        for(const auto& l:lines){auto in=Passing();in.gate_limit_px=l[0];in.gate_guard_band_px=l[1];CHECK(Is(in,pc::Outcome::kept_gate_unmeasured));}
        auto in=Passing();in.gate_limit_px=kNaN;in.gate_guard_band_px=kNaN;CHECK(Is(in,pc::Outcome::kept_gate_unmeasured));
    }
    // The default input (nothing given, nothing known) keeps the position.
    {
        const pc::Input in;
        CHECK(Is(in,pc::Outcome::not_given));
        CHECK(!pc::Decide(in).ChangesPosition());
        auto given=in;given.position_given=true;CHECK(Is(given,pc::Outcome::kept_not_enabled));
    }
    // An input that is only partly filled in never corrects: leave each field out of the passing input in turn.
    {
        auto a=Passing();a.minimum_difference_px.reset();CHECK(!pc::Decide(a).ChangesPosition());
        auto b=Passing();b.difference_px=kNaN;CHECK(!pc::Decide(b).ChangesPosition());
        auto c=Passing();c.gate_given_maximum_px.reset();CHECK(!pc::Decide(c).ChangesPosition());
        auto d=Passing();d.gate_limit_px=kNaN;CHECK(!pc::Decide(d).ChangesPosition());
        auto e=Passing();e.gate_guard_band_px=kNaN;CHECK(!pc::Decide(e).ChangesPosition());
        auto f=Passing();f.gate_remade_maximum_px.reset();CHECK(!pc::Decide(f).ChangesPosition());
    }
    // The number checks themselves.
    CHECK(pc::IsUsableMaximum(0.0));CHECK(pc::IsUsableMaximum(3.25));CHECK(!pc::IsUsableMaximum(-0.001));CHECK(!pc::IsUsableMaximum(kNaN));
    CHECK(!pc::IsUsableMaximum(kInf));CHECK(!pc::IsUsableMaximum(-kInf));
    CHECK(pc::IsUsableMinimumDifference(0.0));CHECK(!pc::IsUsableMinimumDifference(-1.0));CHECK(!pc::IsUsableMinimumDifference(kNaN));
    CHECK(!pc::IsUsableMinimumDifference(kInf));
    CHECK(pc::AreUsableLines(2.0,0.5));CHECK(pc::AreUsableLines(2.0,0.0));CHECK(!pc::AreUsableLines(2.0,2.0));CHECK(!pc::AreUsableLines(0.0,0.0));
}

// ---- The seam gate's line ----
// The one expression: the maximum plus the guard band is above the limit. It is compared with the expression written out here, on a grid and at
// its edges, so that a change of the operands or of the comparison is seen.
void TheSeamLine(){
    for(const double limit:{0.75,2.0,3.25})
        for(const double guard:{0.0,0.25,0.5})
            for(int i=-8;i<=60;++i){
                const double maximum=0.125*i;
                const bool expected=maximum+guard>limit;
                CHECK(ex::SeamLineExceeded(maximum,guard,limit)==expected);
            }
    // The same on the edge of every grid line, one step either side, and with numbers that are not usable in every place (a comparison with
    // a number that is not a number is false, so it is "not beyond"; an infinite maximum is beyond any finite line).
    {
        const std::array<double,7> specials{kNaN,kInf,-kInf,-1.0,0.0,0.5,2.0};
        for(const double limit:specials)for(const double guard:specials)for(const double maximum:specials)
            CHECK(ex::SeamLineExceeded(maximum,guard,limit)==(maximum+guard>limit));
        for(const double limit:{0.75,2.0,3.25})
            for(const double guard:{0.0,0.25,0.5}){
                const double edge=limit-guard;
                for(const double maximum:{edge,std::nextafter(edge,kInf),std::nextafter(edge,-kInf),edge+1e-9,edge-1e-9})
                    CHECK(ex::SeamLineExceeded(maximum,guard,limit)==(maximum+guard>limit));
                CHECK(!ex::SeamLineExceeded(edge,guard,limit));
                CHECK(ex::SeamLineExceeded(std::nextafter(edge,kInf),guard,limit)==(std::nextafter(edge,kInf)+guard>limit));
            }
        CHECK(!ex::SeamLineExceeded(kNaN,0.5,2.0));
        CHECK(ex::SeamLineExceeded(kInf,0.5,2.0));
        CHECK(!ex::SeamLineExceeded(1.0,kNaN,2.0));
        CHECK(!ex::SeamLineExceeded(1.0,0.5,kNaN));
    }
    CHECK(!ex::SeamLineExceeded(1.5,0.5,2.0));
    CHECK(ex::SeamLineExceeded(1.5+1e-9,0.5,2.0));
    CHECK(!ex::SeamLineExceeded(2.0,0.0,2.0));
    CHECK(ex::SeamLineExceeded(std::nextafter(2.0,kInf),0.0,2.0));
    CHECK(!ex::SeamLineExceeded(0.0,0.5,2.0));
    // The decision uses it: a maximum on either side of the line gives the two outcomes.
    {auto in=Passing();in.gate_given_maximum_px=1.5;CHECK(Is(in,pc::Outcome::kept_gate_within_line));}
    {auto in=Passing();in.gate_given_maximum_px=1.6;CHECK(!Is(in,pc::Outcome::kept_gate_within_line));}
}

// ---- A position changes in one row only ----
// Over a wide set of inputs (every flag, and the numbers on and around every edge, usable or not): the position changes exactly when every
// condition of the table holds, and a failing condition always stops at its own row or one above it. The conditions are written here from the table,
// with plain standard-library checks and not with the functions of the header.
bool Usable(double v){return std::isfinite(v) && v>=0;}
void NeverChangesUnlessEveryConditionHolds(){
    const std::array<std::optional<double>,6> lower{std::nullopt,6.0,0.0,kNaN,-1.0,kInf};
    const std::array<double,8> difference{kNaN,-1.0,0.0,5.9999,6.0,6.0001,9.0,kInf};
    const std::array<std::optional<double>,8> given{std::nullopt,kNaN,-1.0,0.0,1.5,1.5001,11.0,kInf};
    const std::array<std::optional<double>,9> remade{std::nullopt,kNaN,-1.0,0.0,4.0,10.4999,10.5,11.0,kInf};
    const std::array<std::array<double,2>,8> lines{{{2.0,0.5},{kNaN,0.5},{2.0,kNaN},{0.0,0.5},{2.0,-1.0},{2.0,2.0},{kInf,0.5},{2.0,kInf}}};
    long long total=0,corrected=0;
    for(unsigned flags=0;flags<512;++flags){
        for(const auto& f:lower)for(const double d:difference)for(const auto& g:given)for(const auto& r:remade)for(const auto& l:lines){
            pc::Input in;
            in.position_given=(flags&1u)!=0;in.position_set_by_hand=(flags&2u)!=0;
            in.estimate_present=(flags&4u)!=0;in.estimate_trusted=(flags&8u)!=0;in.candidate_present=(flags&16u)!=0;
            in.within_range=(flags&32u)!=0;in.time_budget_allows_remake=(flags&64u)!=0;
            in.gate_given_placement_mismatch=(flags&128u)!=0;in.gate_remade_placement_mismatch=(flags&256u)!=0;
            in.minimum_difference_px=f;in.difference_px=d;in.gate_given_maximum_px=g;in.gate_remade_maximum_px=r;
            in.gate_limit_px=l[0];in.gate_guard_band_px=l[1];

            const bool given_ok=in.position_given;
            const bool enabled=f.has_value() && std::isfinite(*f) && *f>=0;
            const bool by_hand=in.position_set_by_hand;
            const bool trusted=in.estimate_present && in.estimate_trusted;
            const bool inside=in.within_range;
            const bool mapped=in.candidate_present && Usable(d);
            const bool above_band=enabled && d>*f;
            const bool lines_ok=std::isfinite(l[0]) && l[0]>0 && std::isfinite(l[1]) && l[1]>=0 && l[1]<l[0];
            const bool given_measured=g.has_value() && Usable(*g) && lines_ok;
            const bool given_mismatch=in.gate_given_placement_mismatch,remade_mismatch=in.gate_remade_placement_mismatch;
            // Row 8 passes when the maximum is past the line or the first composite's placement was contradicted.
            const bool beyond_line=given_measured && (given_mismatch || *g+l[1]>l[0]);
            const bool time_ok=in.time_budget_allows_remake;
            const bool remade_measured=r.has_value() && Usable(*r);
            // Row 11 passes when the remake's placement was not contradicted and, unless the first one's was, its maximum is better.
            const bool better=given_measured && remade_measured && !remade_mismatch && (given_mismatch || *r+l[1]<*g);
            const bool all=given_ok && enabled && !by_hand && trusted && inside && mapped && above_band && given_measured && beyond_line && time_ok && remade_measured && better;

            const auto verdict=pc::Decide(in);
            ++total;if(verdict.ChangesPosition())++corrected;
            if(verdict.ChangesPosition()!=all){CHECK(verdict.ChangesPosition()==all);return;}
            if(verdict.ChangesPosition()!=(verdict.outcome==pc::Outcome::corrected)){CHECK(false);return;}
            const int row=pc::OutcomeRow(verdict.outcome);
            // The decision stops at the first row, from the top, whose condition fails, and at the last row when none fails. That row is found
            // here from the conditions alone and has to be the row of the outcome itself, so that the order of the rows and the row of every
            // outcome are fixed over the whole sweep. Row 4 has two conditions: the estimate is trusted (before row 5), and it gave a mapping
            // and a usable difference (after row 5).
            const std::array<std::pair<bool,int>,12> conditions{{{given_ok,1},{enabled,2},{!by_hand,3},{trusted,4},{inside,5},{mapped,4},
                {above_band,6},{given_measured,7},{beyond_line,8},{time_ok,9},{remade_measured,10},{better,11}}};
            int first_failing=12;
            for(const auto& condition:conditions)if(!condition.first){first_failing=condition.second;break;}
            if(row!=first_failing){
                std::cerr<<"row "<<row<<" expected "<<first_failing<<" (flags "<<flags<<")\n";
                CHECK(row==first_failing);return;
            }
            // The named cases of the invariant, one by one.
            if(by_hand)CHECK(row<=3);
            if(in.estimate_present && !in.estimate_trusted)CHECK(row<=4);
            if(!inside)CHECK(row<=5);
            if(trusted && !inside)CHECK(row<=3 || row==5);   // a trusted estimate beyond the range is never row 4
            if(enabled && !(d>*f))CHECK(row<=6);
            if(given_measured && remade_measured && !better)CHECK(row<=11);
            if(remade_mismatch)CHECK(!verdict.ChangesPosition());   // a contradicted remake is never taken
            if(given_measured && given_mismatch)CHECK(row!=8);       // a contradicted first composite is never kept at row 8
            // The first stage agrees with the whole table on rows 1 to 9.
            const auto early=pc::DecideBeforeRemake(in);
            if(const auto* decided=std::get_if<pc::Verdict>(&early)){CHECK(decided->outcome==verdict.outcome);CHECK(row<=9);}
            else{CHECK(std::holds_alternative<pc::NeedsRemake>(early));CHECK(row>=10);}
        }
    }
    CHECK(total==512LL*6*8*8*9*8);
    CHECK(corrected>0);             // the sweep reaches the correcting row
    CHECK(corrected<total);
}

// ---- The written codes ----
void TheCodes(){
    const std::array<std::string_view,12> expected{"not-given","kept-not-enabled","kept-by-hand","kept-estimate-not-verified","kept-beyond-range",
        "kept-difference-within-band","kept-gate-unmeasured","kept-gate-within-line","kept-time-budget","kept-remade-unmeasured","kept-no-improvement","corrected"};
    CHECK(pc::kAllOutcomes.size()==expected.size());
    CHECK(pc::kOutcomeCount==expected.size());
    for(std::size_t i=0;i<expected.size();++i){
        const auto outcome=pc::kAllOutcomes[i];
        CHECK(pc::OutcomeCode(outcome)==expected[i]);
        CHECK(pc::OutcomeRow(outcome)==static_cast<int>(i)+1);
        const auto back=pc::ParseOutcome(expected[i]);
        CHECK(back.has_value() && *back==outcome);
        const auto round=pc::ParseOutcome(pc::OutcomeCode(outcome));
        CHECK(round.has_value() && *round==outcome);
        // Kebab case: lower-case letters and single hyphens between words.
        const std::string_view code=expected[i];
        bool kebab=!code.empty() && code.front()!='-' && code.back()!='-';
        for(std::size_t k=0;k<code.size();++k){
            const char c=code[k];
            if(!((c>='a'&&c<='z')||c=='-'))kebab=false;
            if(c=='-' && k+1<code.size() && code[k+1]=='-')kebab=false;
        }
        CHECK(kebab);
        for(std::size_t j=i+1;j<expected.size();++j)CHECK(expected[i]!=expected[j]);
    }
    // Text that is not exactly a code is refused.
    for(const std::string_view text:{std::string_view{},std::string_view{" "},std::string_view{"unknown"},std::string_view{"Corrected"},std::string_view{"CORRECTED"},
        std::string_view{"corrected "},std::string_view{" corrected"},std::string_view{"corrected\n"},std::string_view{"kept_by_hand"},std::string_view{"kept-by-hand-"},
        std::string_view{"kept-by"},std::string_view{"kept"},std::string_view{"not-given\0x",11},std::string_view{"correct"},std::string_view{"corrected-"},
        std::string_view{"kept-no-improvements"},std::string_view{"0"},std::string_view{"12"}})
        CHECK(!pc::ParseOutcome(text).has_value());
    // An enumerator out of range has no code and no row.
    const auto outside=static_cast<pc::Outcome>(99);
    CHECK(pc::OutcomeCode(outside).empty());
    CHECK(pc::OutcomeRow(outside)==0);
    CHECK(!pc::IsDecidedByRemake(outside));
    CHECK(!pc::ParseOutcome(pc::OutcomeCode(outside)).has_value());
}
}

int main(){
    try{
        const auto step=[](const char* name){std::cerr<<"["<<name<<"]"<<std::endl;};
        step("every row on its own");EveryRowOnItsOwn();
        step("the two stages");TheTwoStages();
        step("the top row decides");TheTopRowDecides();
        step("the edges");TheEdges();
        step("the border of rows 4 and 5");TheBorderOfRowsFourAndFive();
        step("row 11");TheRemadeComparison();
        step("a contradicted placement");TheContradictedPlacement();
        step("rows 8, 9, 11 and 12");TheRemakeFunctions();
        step("unusable inputs");UnusableInputs();
        step("the seam line");TheSeamLine();
        step("never changes unless every condition holds");NeverChangesUnlessEveryConditionHolds();
        step("the codes");TheCodes();
    }catch(const std::exception& e){++failures;std::cerr<<"unexpected exception: "<<e.what()<<'\n';}
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
