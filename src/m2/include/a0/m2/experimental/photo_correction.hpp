#pragma once
#include "a0/m2/experimental/seam_gate_line.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <string_view>
#include <variant>

namespace a0::m2::experimental::photo_correction {
// The decision of the photo correction (#437, docs/DECISIONS.md ADR-0046): after a pair capture that was given the confirmed position,
// whether the position is replaced by the mapping that the estimate on the two originals found. Pure: the decision reads one structure
// and returns a code; it holds no clock, file, window or estimator, and it never measures anything. Header only, free of every other
// library of the project: it includes only seam_gate_line.hpp, which reads the standard library only and holds the seam gate's line
// (SeamLineExceeded) that the decision shares with the warning of a pair capture.
//
// The table is read from the top and the first row that holds decides. A position changes in one row only (`corrected`), and that row is
// reached only when every row above it has been passed, so a hand-set position, an estimate that is not trusted, an estimate beyond the
// range, a missing mapping, a difference not above the lower limit, a seam gate that does not call for a correction (its maximum within the
// line and its placement not contradicted) and a remade composite that is not better never change the position, whatever the other inputs
// are.
//
// Row 4 is read in two places. An estimate that is missing or not trusted stops at row 4 before the range is looked at; a trusted estimate
// beyond the range stops at row 5 whether or not it gave a mapping and a difference (the estimator's out-of-envelope is a matter of range,
// not of trust, and a condition that does not apply beyond its range makes no mapping there); a trusted estimate within the range without a
// mapping or a usable difference stops at row 4 again.
//
// Every line is an argument of the decision, never a constant of this file: the lower limit of the seam difference, the seam gate's
// limit and its guard band are read from the condition by the caller.
//
// Inputs that are not usable (not finite, below 0, or a line that is not a positive limit above a guard band) are never read as a
// number. They are read as "not measured" at the row that needs them, so that they can only keep the position.

// The outcome of the decision, in the order of the table. The code of each is its kebab-case name (OutcomeCode).
enum class Outcome {
    not_given,                    // row 1: the capture was not given a position of the same condition
    kept_not_enabled,             // row 2: the condition carries no usable lower limit of the seam difference
    kept_by_hand,                 // row 3: the position was set by hand
    kept_estimate_not_verified,   // row 4: no trusted estimate, or (within the range) no mapping of it or a difference that could not be measured
    kept_beyond_range,            // row 5: the estimate or its mapping is beyond the condition's range
    kept_difference_within_band,  // row 6: the seam difference is not above the lower limit
    kept_gate_unmeasured,         // row 7: the seam gate on the given position has no maximum (or the lines are not usable)
    kept_gate_within_line,        // row 8: that maximum does not reach the seam gate's line and the gate did not find its placement contradicted
    kept_time_budget,             // row 9: the time plan has no stage for a remake
    kept_remade_unmeasured,       // row 10: the seam gate on the remade composite has no maximum
    kept_no_improvement,          // row 11: the remade composite's placement was contradicted, or (when the first composite's was not) it is
                                  // not better by more than the guard band
    corrected,                    // row 12: the position becomes the estimate's mapping
};
inline constexpr std::size_t kOutcomeCount=12;
inline constexpr std::array<Outcome,kOutcomeCount> kAllOutcomes{
    Outcome::not_given,Outcome::kept_not_enabled,Outcome::kept_by_hand,Outcome::kept_estimate_not_verified,Outcome::kept_beyond_range,
    Outcome::kept_difference_within_band,Outcome::kept_gate_unmeasured,Outcome::kept_gate_within_line,Outcome::kept_time_budget,
    Outcome::kept_remade_unmeasured,Outcome::kept_no_improvement,Outcome::corrected};

// The code written in a record and in a log. An enumerator out of range gives an empty view.
[[nodiscard]] constexpr std::string_view OutcomeCode(Outcome outcome){
    switch(outcome){
    case Outcome::not_given:return "not-given";
    case Outcome::kept_not_enabled:return "kept-not-enabled";
    case Outcome::kept_by_hand:return "kept-by-hand";
    case Outcome::kept_estimate_not_verified:return "kept-estimate-not-verified";
    case Outcome::kept_beyond_range:return "kept-beyond-range";
    case Outcome::kept_difference_within_band:return "kept-difference-within-band";
    case Outcome::kept_gate_unmeasured:return "kept-gate-unmeasured";
    case Outcome::kept_gate_within_line:return "kept-gate-within-line";
    case Outcome::kept_time_budget:return "kept-time-budget";
    case Outcome::kept_remade_unmeasured:return "kept-remade-unmeasured";
    case Outcome::kept_no_improvement:return "kept-no-improvement";
    case Outcome::corrected:return "corrected";
    }
    return {};
}
// The outcome of a code, exactly as OutcomeCode writes it (no case folding, no trimming). Any other text is refused with an empty value.
[[nodiscard]] constexpr std::optional<Outcome> ParseOutcome(std::string_view text){
    for(const auto outcome:kAllOutcomes)if(OutcomeCode(outcome)==text)return outcome;
    return std::nullopt;
}
// The row of the table (1 to 12) of an outcome, 0 for an enumerator out of range.
[[nodiscard]] constexpr int OutcomeRow(Outcome outcome){
    for(std::size_t i=0;i<kAllOutcomes.size();++i)if(kAllOutcomes[i]==outcome)return static_cast<int>(i)+1;
    return 0;
}
// Whether the outcome is one that is decided after the composite was remade (rows 10 to 12). Only these need the seam gate's maximum on the
// remade composite; a caller that reads a recorded code can tell from this whether a remake was measured.
[[nodiscard]] constexpr bool IsDecidedByRemake(Outcome outcome){return OutcomeRow(outcome)>=10;}

// What the decision reads.
struct Input {
    // Row 1: the capture was given the confirmed position of the same condition.
    bool position_given=false;
    // Row 2: the condition's lower limit of the seam difference (output px), when the condition has the field.
    std::optional<double> minimum_difference_px;
    // Row 3: the given position was set by hand (its source is manual).
    bool position_set_by_hand=false;
    // Row 4, read first: the estimate on the originals ran and it is trusted (verified or out-of-envelope: it passed the estimator's checks).
    bool estimate_present=false;
    bool estimate_trusted=false;
    // Row 4, read after row 5: the estimate gave a candidate mapping (G1 or G2, without layer 2) that passed the cheap cover check.
    bool candidate_present=false;
    // Row 5: every component of the estimate, its paper surface and the candidate are within the condition's range.
    bool within_range=false;
    // Rows 4 (after row 5) and 6: the seam difference D between the candidate and the given position (output px). Not finite or below 0 means
    // it could not be measured.
    double difference_px=std::numeric_limits<double>::quiet_NaN();
    // Rows 7, 8 and 11: the maximum of the seam gate on the composite made with the given position (output px), when the gate measured one.
    // Row 11 compares with it only when that composite's placement was not contradicted.
    std::optional<double> gate_given_maximum_px;
    // Rows 8 and 11: the seam gate on the composite made with the given position found its placement contradicted (the seam gate's
    // finding global-placement-mismatch, which the warning placement-mismatch reads). Its maximum was then measured at a placement the
    // wide search contradicts and does not say how far that composite is off.
    bool gate_given_placement_mismatch=false;
    // Rows 7, 8 and 11: the seam gate's line and guard band (output px), read from the condition.
    double gate_limit_px=std::numeric_limits<double>::quiet_NaN();
    double gate_guard_band_px=std::numeric_limits<double>::quiet_NaN();
    // Row 9: the time plan has a stage for the remake.
    bool time_budget_allows_remake=false;
    // Rows 10 and 11: the maximum of the seam gate on the composite remade with the candidate (output px), when it was measured.
    std::optional<double> gate_remade_maximum_px;
    // Row 11: the same for the composite remade with the candidate. True until the caller has read the remade gate, so that an input
    // that does not say so can never correct.
    bool gate_remade_placement_mismatch=true;
};

// The result: the code, and whether the position becomes the candidate mapping. The position changes in `corrected` only.
struct Verdict {
    Outcome outcome=Outcome::not_given;
    [[nodiscard]] bool ChangesPosition() const {return outcome==Outcome::corrected;}
    [[nodiscard]] friend bool operator==(const Verdict& a,const Verdict& b){return a.outcome==b.outcome;}
};

// The answer of the first stage when none of the rows 1 to 9 holds: the composite has to be remade before the table can go on. It holds no
// outcome and has no ChangesPosition, so that "no answer yet" can never be read as a correction.
struct NeedsRemake {};
// The result of the first stage: a Verdict (the decision is made, no remake is wanted) or NeedsRemake. A variant does not convert to bool,
// so a caller has to name the case it handles.
using BeforeRemake=std::variant<Verdict,NeedsRemake>;

// ---- Which numbers are usable ----
// A maximum of the seam gate or a seam difference: finite and not below 0.
[[nodiscard]] inline bool IsUsableMaximum(double value){return std::isfinite(value) && value>=0;}
// The lower limit of the seam difference: finite and not below 0 (0 is allowed: only a difference of exactly 0 is then left alone).
[[nodiscard]] inline bool IsUsableMinimumDifference(double value){return std::isfinite(value) && value>=0;}
// The seam gate's lines, as the gate itself takes them: a positive finite limit and a finite guard band that is not below 0 and below the limit.
[[nodiscard]] inline bool AreUsableLines(double limit_px,double guard_band_px){
    return std::isfinite(limit_px) && limit_px>0 && std::isfinite(guard_band_px) && guard_band_px>=0 && guard_band_px<limit_px;
}

// ---- Row 11 ----
// Whether the composite remade with the candidate is better than the one made with the given position: its maximum plus the guard band is
// below the given maximum. The one expression of row 11, which the decision and a reader of a recorded outcome both call. A comparison with a
// number that is not a number is false, so such a remake is not better.
[[nodiscard]] constexpr bool RemadeIsBetter(double remade_maximum_px,double guard_band_px,double given_maximum_px){
    return remade_maximum_px+guard_band_px<given_maximum_px;
}
// Rows 8 and 9: whether the seam gate on a composite calls for a remake: its maximum reaches the line (the warning seam-displacement)
// or its placement was contradicted (the warning placement-mismatch). Row 8 is its negation.
[[nodiscard]] constexpr bool GateCallsForRemake(double maximum_px,double guard_band_px,double limit_px,bool placement_mismatch){
    return placement_mismatch || SeamLineExceeded(maximum_px,guard_band_px,limit_px);
}
// Rows 11 and 12: whether the composite remade with the candidate is taken. Never when its own placement was contradicted or its
// maximum is not usable. When the first composite's placement was contradicted its maximum says nothing and is not compared; otherwise
// row 11's comparison.
[[nodiscard]] inline bool RemadeIsTaken(double remade_maximum_px,bool remade_placement_mismatch,double given_maximum_px,
    bool given_placement_mismatch,double guard_band_px){
    if(remade_placement_mismatch || !IsUsableMaximum(remade_maximum_px))return false;
    if(given_placement_mismatch)return true;
    return RemadeIsBetter(remade_maximum_px,guard_band_px,given_maximum_px);
}

namespace detail {
[[nodiscard]] inline bool Measured(const std::optional<double>& value){return value.has_value() && IsUsableMaximum(*value);}
}

// ---- The decision ----
// Rows 1 to 9: everything that is known before the composite is remade. A Verdict means the decision is already made and no remake is wanted.
// NeedsRemake means none of the rows 1 to 9 holds: the caller remakes the composite with the candidate mapping, measures the seam gate on it,
// puts the maximum in `gate_remade_maximum_px` and whether that gate found its placement contradicted in `gate_remade_placement_mismatch`
// (left at its default, true, the remake is never taken), and calls Decide. The remake is needed exactly when this returns NeedsRemake.
[[nodiscard]] inline BeforeRemake DecideBeforeRemake(const Input& in){
    if(!in.position_given)return Verdict{Outcome::not_given};                                                                // row 1
    if(!in.minimum_difference_px || !IsUsableMinimumDifference(*in.minimum_difference_px))return Verdict{Outcome::kept_not_enabled};   // row 2
    if(in.position_set_by_hand)return Verdict{Outcome::kept_by_hand};                                                        // row 3
    if(!in.estimate_present || !in.estimate_trusted)return Verdict{Outcome::kept_estimate_not_verified};                      // row 4
    if(!in.within_range)return Verdict{Outcome::kept_beyond_range};                                                          // row 5
    if(!in.candidate_present || !IsUsableMaximum(in.difference_px))return Verdict{Outcome::kept_estimate_not_verified};       // row 4
    if(in.difference_px<=*in.minimum_difference_px)return Verdict{Outcome::kept_difference_within_band};                      // row 6
    if(!detail::Measured(in.gate_given_maximum_px) || !AreUsableLines(in.gate_limit_px,in.gate_guard_band_px))                // row 7
        return Verdict{Outcome::kept_gate_unmeasured};
    if(!GateCallsForRemake(*in.gate_given_maximum_px,in.gate_guard_band_px,in.gate_limit_px,in.gate_given_placement_mismatch))return Verdict{Outcome::kept_gate_within_line};   // row 8
    if(!in.time_budget_allows_remake)return Verdict{Outcome::kept_time_budget};                                              // row 9
    return NeedsRemake{};
}
// The whole table. Rows 1 to 9 are decided as in DecideBeforeRemake whatever `gate_remade_maximum_px` holds; rows 10 to 12 read it.
// A caller that has not measured the remade composite gets `kept_remade_unmeasured` here, and never a correction; one that has measured it
// but not set `gate_remade_placement_mismatch` from that gate gets `kept_no_improvement`, and never a correction either.
[[nodiscard]] inline Verdict Decide(const Input& in){
    const auto early=DecideBeforeRemake(in);
    if(const auto* decided=std::get_if<Verdict>(&early))return *decided;
    if(!detail::Measured(in.gate_remade_maximum_px))return Verdict{Outcome::kept_remade_unmeasured};                          // row 10
    if(!RemadeIsTaken(*in.gate_remade_maximum_px,in.gate_remade_placement_mismatch,*in.gate_given_maximum_px,in.gate_given_placement_mismatch,in.gate_guard_band_px))   // row 11
        return Verdict{Outcome::kept_no_improvement};
    return Verdict{Outcome::corrected};                                                                                      // row 12
}
}
