#pragma once
#include "a0/m2/experimental/confirmed_position.hpp"
#include "a0/m2/experimental/registration_mapping.hpp"
#include "a0/m2/experimental/rig_placement.hpp"
#include "a0/phase0/experimental/live_registration_tracker.hpp"
#include <cmath>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {
// The position of camera B that the live C is drawn with (#437 stages 1 and 2; ADR-0046, docs/WPD_DUAL_PREVIEW.md, docs/design/fixed-composite-registration.md 11.21). It replaces
// the tracker (live_registration_tracker.hpp) as the thing that decides what C is drawn with: C is drawn with ONE confirmed position P,
// and P changes only when
//  - an estimate that was asked for ends with a position that can be drawn (an estimate is asked for twice: when a session begins with a
//    condition the window has not seen, and when the button is pressed),
//  - a person presses a hand step (#437 stage 2: along or across the seam, or about the optical axis, by whole counts of the smallest step),
//  - a person returns to the automatic position (ReturnToAutomatic: the hand sum goes back to 0, so P goes back to the position before
//    the first hand press, bit for bit),
//  - the condition changes (P goes back to the condition's position and one estimate is asked for), or
//  - a capture's JPEG was remade with a position corrected from the photos (the geometry level photo-corrected): that position, layer 2
//    left out, waits to be drawn, and P becomes it with the source after-capture once the live C has drawn it, not before. A hand-set P is
//    never replaced. Until it is drawn, no pair capture and no hand step is taken; when it cannot be drawn, P stays and the view says that
//    the JPEG of that capture was made with a position the live C does not draw. The position waits across the one session of the same
//    condition that begins after the shot (the window starts Live again before it draws), and is dropped as not drawn when another one
//    begins.
// A capture whose JPEG was made with P (the level confirmed) or with the condition's own position (G4) does not move P.
// Time and the content of the frames change nothing: no follow-up, no change detection, no holding time, no retry. An estimate that
// cannot decide a position leaves P as it is and says why.
//
// A hand step is the position before the first hand press (hand_base) plus the sum of the counts entered since, solved once by a function
// that the caller gives (confirmed_position.hpp's SolveHandStep behind the checks of confirmed_position_check.hpp; this header stays free
// of the condition's libraries). A press withdraws the estimate that was asked for or running, and its result. A pair capture freezes P:
// from BeginCapture until the result is in, nothing changes P, and what the capture is given is the P that is drawn, not the one that waits.
//
// No thread, clock, window, file or random choice is in here. A caller that shares the machine between threads guards it (the runtime does).
// The machine is a value: copying it carries P across the sessions of the window.

// Where P comes from. manual: a hand step on top of a position that was not manual (base_source says which).
enum class LivePlacementSource {fixed_condition,auto_start,auto_button,after_capture,manual};
[[nodiscard]] inline std::string_view LivePlacementSourceCode(LivePlacementSource source){
    switch(source){
    case LivePlacementSource::fixed_condition:return "fixed-condition";
    case LivePlacementSource::auto_start:return "auto-start";
    case LivePlacementSource::auto_button:return "auto-button";
    case LivePlacementSource::after_capture:return "after-capture";
    case LivePlacementSource::manual:return "manual";
    }
    return {};
}
// The log line of an estimate that the machine did not take (#445, design 7 S1): the codes it was refused for and the source of P then.
// No value of a position and no path. An empty list of codes is said as "none". The machine itself writes no log: its caller writes this.
[[nodiscard]] inline std::string LiveEstimateRefusedLine(const std::vector<std::string>& reasons,LivePlacementSource source){
    std::string line="live_estimate_refused reasons=";
    if(reasons.empty())line+="none";
    for(std::size_t i=0;i<reasons.size();++i){
        if(i!=0)line+=',';
        line+=reasons[i];
    }
    line+=" source=";
    line+=LivePlacementSourceCode(source);
    return line;
}

// Why an estimate is asked for.
enum class LiveEstimateAsk {start,condition_changed,button};
[[nodiscard]] inline std::string_view LiveEstimateAskCode(LiveEstimateAsk ask){
    switch(ask){
    case LiveEstimateAsk::start:return "start";
    case LiveEstimateAsk::condition_changed:return "condition-changed";
    case LiveEstimateAsk::button:return "button";
    }
    return {};
}

// idle: nothing is asked for. requested: an estimate is asked for and has not begun (it waits for a pair of frames). estimating: a job
// is running, or its position waits to be drawn.
enum class LivePlacementActivity {idle,requested,estimating};

// The answer to RequestEstimate.
enum class LiveAskResult {accepted,busy,disabled,capturing};
[[nodiscard]] inline std::string_view LiveAskResultCode(LiveAskResult result){
    switch(result){
    case LiveAskResult::accepted:return "accepted";
    case LiveAskResult::busy:return "busy";
    case LiveAskResult::disabled:return "disabled";
    case LiveAskResult::capturing:return "capturing";
    }
    return {};
}
// The diagnostic lines of the estimate (#467): words only, no value of a position and no path. The machine writes no log: its caller does.
// A position that an estimate put in place: why it was asked for, and the source of P (auto-start or auto-button).
[[nodiscard]] inline std::string LiveEstimatePlacedLine(LiveEstimateAsk ask,LivePlacementSource source){
    std::string line="live_estimate_placed ask=";
    line+=LiveEstimateAskCode(ask);
    line+=" source=";
    line+=LivePlacementSourceCode(source);
    return line;
}
// What the press of the estimate button came to at the machine.
[[nodiscard]] inline std::string LiveEstimatePressLine(LiveAskResult result){
    std::string line="live_estimate_press result=";
    line+=LiveAskResultCode(result);
    return line;
}
// A shot that began while an estimate was running (or its result waited) dropped that estimate.
[[nodiscard]] inline std::string LiveEstimateDroppedLine(){return "live_estimate_dropped reason=capture";}

// What the last estimate that was asked for came to. none: no estimate was asked for since the session began (or P was replaced since).
enum class LivePlacementOutcomeKind {none,placed,not_decided};

// What is known about the last shot (#437: the shot does not move P, unless its JPEG was remade with a position corrected from the photos).
// `level` is the geometry level of the JPEG ("confirmed", "G4", or "photo-corrected"; a note read from an older session can have "G1" to "G3");
// `before` is P as the live C drew it when the shutter was pressed (it stays P, except that a photo-corrected position replaces it once drawn);
// `made_with_placement`: the JPEG was made with P (the level confirmed, or G4 for the condition's own position), else the cheap check refused P
// and the JPEG has the condition's own position, or the JPEG was remade with the position corrected from the photos. `difference_px` is the
// record's difference at the seam between the estimate on the originals and P, in pixels of the JPEG's raster (confirmedPositionCheck.seamDifferencePx; empty when the estimate was not usable). Layer 2 is never in
// a JPEG made with P; `layer_two_max_px` is its largest shift in output pixels when a mapping had one (the record's
// ParallaxSummary::max_shift_px), empty when layer 2 is absent or the record gave no usable number.
struct LivePlacementCaptureNote {
    std::string level;
    a0::m2::experimental::RegisteredMapping before;
    LivePlacementSource before_source{LivePlacementSource::fixed_condition};
    bool made_with_placement{false};
    bool layer_two_dropped{false};       // the JPEG was made with layer 2, which the live C does not draw
    std::optional<double> layer_two_max_px;
    std::optional<double> difference_px;
    double difference_pitch_mm{0};         // the pitch of the JPEG's pixels, to give the difference in mm too (0: unknown)
    bool difference_beyond_range{false};   // the estimate on the originals was outside the condition's ranges
    // The estimate just before the shot decided nothing (#467): said after the shot, as the outcome itself is cleared by ApplyCapture. The
    // reasons are the codes the estimate was refused for (LiveEstimateReasonText says them); they may be empty.
    bool estimate_not_decided{false};
    std::vector<std::string> estimate_not_decided_reasons;
};

struct LivePlacementCounters {
    // jobs: the jobs that BeginJob began; a job that was asked for again when a session began with the same condition counts again.
    std::uint64_t asked{},refused{},jobs{},placed{},not_decided{},released{},discarded_stale{};
    std::uint64_t hand_accepted{},hand_refused{},hand_withdrawn_estimates{},hand_draw_failed{},captures_begun{};
    // Positions corrected from the photos: taken to be drawn (ApplyCapture), drawn (P became one), and dropped without being drawn.
    std::uint64_t photo_corrections_taken{},photo_corrections_drawn{},photo_corrections_not_drawn{};
};

// ---- Hand steps and the freeze of a capture (#437 stage 2) ----
// What a hand press came to. Everything but `accepted` changed nothing.
enum class LiveHandOutcome {
    accepted,
    refused_not_configured,   // no session has begun
    refused_capturing,        // a pair capture was requested and its result is not in
    refused_stopped,          // Live is stopped or stopping: nothing is baked, so a new position could not be drawn
    refused_not_drawn,        // the picture on the screen was not drawn with P (the bake of P is not done, or it failed)
    refused_zero,             // the press adds nothing
    refused_range,            // the sum leaves the range of the counts
    refused_envelope,         // the result's pose is outside the pose envelope
    refused_cover,            // the result's mapping fails the cheap cover check
    refused_unsolvable,       // the sum could not be turned into a pose
    refused_error,            // the check itself failed (detail has what it said)
    refused_stale,            // P, or the hand position that waits, changed while the check ran; press again
};
[[nodiscard]] inline std::string_view LiveHandOutcomeCode(LiveHandOutcome outcome){
    switch(outcome){
    case LiveHandOutcome::accepted:return "accepted";
    case LiveHandOutcome::refused_not_configured:return "not-configured";
    case LiveHandOutcome::refused_capturing:return "capturing";
    case LiveHandOutcome::refused_stopped:return "stopped";
    case LiveHandOutcome::refused_not_drawn:return "not-drawn";
    case LiveHandOutcome::refused_zero:return "zero";
    case LiveHandOutcome::refused_range:return "range";
    case LiveHandOutcome::refused_envelope:return "envelope";
    case LiveHandOutcome::refused_cover:return "cover";
    case LiveHandOutcome::refused_unsolvable:return "unsolvable";
    case LiveHandOutcome::refused_error:return "error";
    case LiveHandOutcome::refused_stale:return "stale";
    }
    return {};
}
// What the caller's check says of a hand step (the answer of CheckHandStep, in this header's own words).
struct LiveHandCheck {
    enum class Status {accepted,refused_envelope,refused_cover,refused_unsolvable,error};
    Status status{Status::error};
    a0::m2::experimental::RegisteredMapping mapping;     // the position the step gives (used when accepted)
    std::vector<std::string> exceeded;                   // refused_envelope: the components outside the envelope
    bool seam_covered{true},output_covered{true};        // refused_cover: which of the two failed
    std::string detail;                                  // error: what the check threw
};
// The check: the position before the first hand press (no layer 2) and the sum of the counts entered since (never 0: a sum of 0 is not
// checked, it goes back to hand_base). It solves the sum, measures the pose against the envelope and covers the result. It is called with
// no lock held (a cover check scans the full-size output), and it may throw.
using LiveHandChecker=std::function<LiveHandCheck(const a0::m2::experimental::RegisteredMapping& hand_base,const a0::m2::experimental::HandCounts& total)>;

// What the machine cannot know and the caller says: the window's Live is running, and the picture on the screen was drawn with a table
// baked for P (the caller compares the drawn plan's baked mapping with Placement()).
struct LiveHandContext {
    bool live_running{false};
    bool drawn_with_placement{false};
};
// What a hand press is made against; the commit refuses it when anything has changed since.
struct LiveHandProposal {
    a0::m2::experimental::RegisteredMapping base;        // the position before the first hand press
    LivePlacementSource base_source{LivePlacementSource::fixed_condition};
    a0::m2::experimental::HandCounts total;              // the sum of the counts, with this press
    bool zero{false};                                    // the sum is 0: the position goes back to `base`, nothing to check
    bool base_beyond_envelope{false};                    // what was said of `base` (an estimate that was applied beyond a range), kept to say it again when the position goes back
    std::vector<std::string> base_exceeded;
    // What the press was made against: the machine's revision, the counter of the hand position that waits (hand_serial) and P's serial.
    // An estimate's result that comes while the check runs is none of these: the press withdraws it.
    std::uint64_t revision{},hand_serial{},serial{};
};
struct LiveHandPrepared {
    LiveHandOutcome outcome{LiveHandOutcome::refused_not_configured};
    LiveHandProposal proposal;
};
struct LiveHandResult {
    LiveHandOutcome outcome{LiveHandOutcome::refused_not_configured};
    a0::m2::experimental::HandCounts total;              // the sum that was tried (accepted: the sum in force once it is drawn)
    a0::m2::experimental::RegisteredMapping mapping;     // accepted: the position that waits to be drawn (or P itself when nothing waits)
    bool returned_to_base{false};                        // accepted: the sum came back to 0, so the position goes back to what it was before the hand steps
    bool became_condition_position{false};               // accepted: the result is the condition's own position, so the hand mark is dropped
    bool withdrew_estimate{false};                       // accepted: an estimate that was asked for, running or waiting to be drawn was withdrawn
    std::vector<std::string> exceeded;                   // refused_envelope
    bool seam_covered{true},output_covered{true};        // refused_cover
    std::string detail;                                  // refused_error
};

// What a pair capture is given: P as it is drawn. Never the position that waits to be drawn.
struct LivePlacementGrant {
    a0::m2::experimental::RegisteredMapping mapping;
    std::uint64_t serial{};
    LivePlacementSource source{LivePlacementSource::fixed_condition};
    std::optional<LivePlacementSource> base_source;                      // manual only
    std::optional<a0::m2::experimental::HandCounts> hand_entered;        // manual only
    std::optional<a0::m2::experimental::RegisteredMapping> hand_base;    // manual only
    std::string condition_sha256;
};
enum class LiveCaptureAdmission {accepted,not_configured,already_capturing,not_drawn};
struct LiveCaptureBegin {
    LiveCaptureAdmission admission{LiveCaptureAdmission::not_configured};
    std::optional<LivePlacementGrant> grant;
    bool dropped_pending{false};     // a position that waited to be drawn (an estimate's or a hand step's) was dropped
    bool dropped_estimate{false};    // an estimate was running or its result waited: the result is dropped and the ask stays
};

// What the screen and the log read.
struct LivePlacementView {
    LivePlacementActivity activity{LivePlacementActivity::idle};
    std::optional<LiveEstimateAsk> ask;                  // requested or estimating
    a0::m2::experimental::RegisteredMapping mapping;     // P: pose and surface; never layer 2
    LivePlacementSource source{LivePlacementSource::fixed_condition};
    std::uint64_t serial{};                              // changes whenever P is replaced
    std::string condition_sha256;
    bool beyond_envelope{false};                         // the estimate that made P is outside the envelope
    std::vector<std::string> exceeded_components;        // which components of it
    LivePlacementOutcomeKind outcome{LivePlacementOutcomeKind::none};
    std::optional<LiveEstimateAsk> outcome_ask;          // what the last outcome answered
    std::vector<std::string> last_failure;               // outcome not_decided: the reasons
    std::optional<LivePlacementCaptureNote> capture;
    bool live_enabled{false};
    LivePlacementCounters counters;
    // Hand steps (#437 stage 2). base_source, hand_base and hand_entered are set while P is manual.
    std::optional<LivePlacementSource> base_source;
    std::optional<a0::m2::experimental::RegisteredMapping> hand_base;
    std::optional<a0::m2::experimental::HandCounts> hand_entered;       // the sum in P
    std::optional<a0::m2::experimental::HandCounts> hand_wanted;        // a hand position waits to be drawn: its sum (0: P goes back to hand_base)
    bool hand_returned{false};                // the last change of P went back to what it was before the hand steps
    bool hand_discarded_by_condition{false};  // the session began with another condition and a hand-set P was dropped
    bool capturing{false};                    // a pair capture was requested and its result is not in
    // A position corrected from the photos (#437). photo_corrected_wanted: it waits to be drawn (no pair capture and no hand step is taken
    // meanwhile). photo_corrected_not_drawn: it could not be drawn, or a second session of the same condition began before it was, so P
    // stayed and the JPEG of the last capture was made with a position the live C does not draw (until P changes, or another capture's
    // result is applied).
    std::optional<a0::m2::experimental::RegisteredMapping> photo_corrected_wanted;
    bool photo_corrected_not_drawn{false};
    // A result of a pair capture was put away (MarkResultClosed) and since then no estimate was asked for, no hand step was taken, no pair
    // capture was taken and the condition did not change (#453). It says nothing about where P came from: the reader that advises a new
    // estimate also asks for source != manual.
    bool result_closed{false};
    // The condition's own position was kept by a person as the calibration (#471, BeginSession): no estimate is asked for when a session
    // begins or the condition changes, and the sentence of the condition's position says so.
    bool condition_kept_by_hand{false};
};

// The pose and the surface of a mapping as `key=value` fields for a log line (ASCII, the classic locale, 17 significant digits, no negative
// zero). The one function that writes P: the live log and the capture's log both call it, so the two lines can be compared as text.
// `prefix` goes in front of every key (a line that carries two positions).
[[nodiscard]] inline std::string LivePlacementNumber(double value){
    if(!std::isfinite(value))return std::string("nan");
    return a0::m2::experimental::FormatRecordNumber(value);
}
[[nodiscard]] inline std::string LivePlacementFields(const a0::m2::experimental::RegisteredMapping& mapping,std::string_view prefix={}){
    const auto number=[](double value){return LivePlacementNumber(value);};
    const auto& p=mapping.pose;const auto& s=mapping.surface;
    const std::string k(prefix);
    return k+"rx_deg="+number(p.rx_deg)+" "+k+"ry_deg="+number(p.ry_deg)+" "+k+"rz_deg="+number(p.rz_deg)+" "+k+"tx_mm="+number(p.tx_mm)+" "+k+"ty_mm="+number(p.ty_mm)+
        " "+k+"tz_percent="+number(p.tz_percent)+" "+k+"h0_mm="+number(s.h0_mm)+" "+k+"slope_x="+number(s.slope_x)+" "+k+"slope_y="+number(s.slope_y);
}

// The two cameras of every position the logs write, as `key=value` fields (ADR-0045's reference and target camera, the names the report's
// confirmedPosition carries). The live log's position line and the capture's confirmed-position line both call this one function, so the
// cameras read the same in both; the nine numbers stay in LivePlacementFields (which a `before_` line also uses, and which therefore
// does not carry the cameras).
[[nodiscard]] inline std::string LivePlacementCameraFields(){
    return "reference_camera="+std::string(a0::m2::experimental::kConfirmedReferenceCamera)+" target_camera="+std::string(a0::m2::experimental::kConfirmedTargetCamera);
}

// The same fields for a placement of the two cameras: the reference camera is the one at the left of the picture and the target the one at the
// right (the roles of the registration follow the sides). With the camera A at the left it is the text above, byte for byte.
[[nodiscard]] inline std::string LivePlacementCameraFields(const a0::m2::experimental::RigPlacement& placement){
    return "reference_camera="+std::string(a0::m2::experimental::AliasAt(placement,a0::m2::experimental::RigSide::left))+
        " target_camera="+std::string(a0::m2::experimental::AliasAt(placement,a0::m2::experimental::RigSide::right));
}

// The sum of the hand counts of a position that is by hand, as `key=value` fields for a log line: the displacement at the seam column's middle row
// (output px) and the rotation (degrees), written like the position. The live log and the capture's log both call it.
[[nodiscard]] inline std::string LivePlacementManualFields(const a0::m2::experimental::HandCounts& counts){
    const auto values=a0::m2::experimental::HandValuesOf(counts);
    return "manual_seam_dx_px="+LivePlacementNumber(values.seam_dx_px)+" manual_seam_dy_px="+LivePlacementNumber(values.seam_dy_px)+
        " manual_rotation_deg="+LivePlacementNumber(values.rotation_deg);
}

// Whether a mapping carries a layer 2 that moves something (a profile with a q sample that is not 0).
[[nodiscard]] inline bool LivePlacementHasLayerTwo(const a0::m2::experimental::RegisteredMapping& mapping){
    return mapping.parallax.has_value() && !mapping.parallax->IsZero();
}
// Layer 2's largest shift (output px) as the record of the shot has it, for the mapping that the JPEG was made with. Empty when the mapping has no
// layer 2 that moves something, or the number is not usable (not finite or not positive): nothing is estimated here.
[[nodiscard]] inline std::optional<double> LivePlacementLayerTwoMaxPx(const a0::m2::experimental::RegisteredMapping& mapping,double summary_max_shift_px){
    if(!LivePlacementHasLayerTwo(mapping) || !std::isfinite(summary_max_shift_px) || !(summary_max_shift_px>0))return std::nullopt;
    return summary_max_shift_px;
}
// Layer 2 of a mapping as `key=value` fields for a log line: `layer_two_dropped=0|1 layer_two_max_px=<number>|unknown` (0 when there is none).
// The live log and the capture's log both call it.
[[nodiscard]] inline std::string LivePlacementLayerTwoFields(bool layer_two,const std::optional<double>& max_shift_px){
    if(!layer_two)return "layer_two_dropped=0 layer_two_max_px=0";
    return "layer_two_dropped=1 layer_two_max_px="+(max_shift_px?LivePlacementNumber(*max_shift_px):std::string("unknown"));
}

// Equal to the bit (-0 and +0 count as equal; NaN is never equal): P and the mapping that C was baked with are compared by this.
[[nodiscard]] inline bool LivePlacementSameMapping(const a0::m2::experimental::RegisteredMapping& a,const a0::m2::experimental::RegisteredMapping& b){
    return a.pose.rx_deg==b.pose.rx_deg && a.pose.ry_deg==b.pose.ry_deg && a.pose.rz_deg==b.pose.rz_deg &&
        a.pose.tx_mm==b.pose.tx_mm && a.pose.ty_mm==b.pose.ty_mm && a.pose.tz_percent==b.pose.tz_percent &&
        a.surface.h0_mm==b.surface.h0_mm && a.surface.slope_x==b.surface.slope_x && a.surface.slope_y==b.surface.slope_y;
}

// The reasons the cover check gives to an estimate's position or a hand step's (codes for a log line and a state row).
inline constexpr std::string_view kLivePositionSeamOutsideOverlapReason="seam-outside-overlap";
inline constexpr std::string_view kLivePositionOutputUncoveredReason="output-uncovered";
inline constexpr std::string_view kLivePositionCheckFailedReason="position-check-failed";

// The level code of a capture that was made with P itself (the geometry level `confirmed`, a0::m2::experimental::GeometryLevelCode).
inline constexpr std::string_view kLiveCaptureConfirmedLevel="confirmed";
// The level code of a capture whose JPEG was remade with a position corrected from the photos (the geometry level `photo-corrected`).
inline constexpr std::string_view kLiveCapturePhotoCorrectedLevel="photo-corrected";

// Whether a position corrected from the photos is taken (LivePlacementMachine::CheckPhotoCorrection). Everything but `accepted` changes nothing.
enum class LivePhotoCorrectionAnswer {
    accepted,
    not_configured,     // no session has begun
    other_condition,    // the JPEG was made from another condition than the session's
    not_finite,         // the corrected mapping has a number that is not finite
    layer_two,          // the corrected mapping carries a layer 2 that moves something (P never has one)
    no_serial,          // the capture did not record the serial of the position it was given
    other_serial,       // the serial it was given is not P's (P changed since, or the same record came again)
    manual,             // P was set by hand: it is not replaced from the photos
    hand_waiting,       // a hand step's position waits to be drawn: the press is not overridden
    already_waiting,    // a position corrected from the photos waits to be drawn already
};
[[nodiscard]] inline std::string_view LivePhotoCorrectionAnswerCode(LivePhotoCorrectionAnswer answer){
    switch(answer){
    case LivePhotoCorrectionAnswer::accepted:return "accepted";
    case LivePhotoCorrectionAnswer::not_configured:return "not-configured";
    case LivePhotoCorrectionAnswer::other_condition:return "other-condition";
    case LivePhotoCorrectionAnswer::not_finite:return "not-finite";
    case LivePhotoCorrectionAnswer::layer_two:return "layer-two";
    case LivePhotoCorrectionAnswer::no_serial:return "no-serial";
    case LivePhotoCorrectionAnswer::other_serial:return "other-serial";
    case LivePhotoCorrectionAnswer::manual:return "manual";
    case LivePhotoCorrectionAnswer::hand_waiting:return "hand-waiting";
    case LivePhotoCorrectionAnswer::already_waiting:return "already-waiting";
    }
    return {};
}

// The answer of the caller's check for a proposal, with whatever the check throws made into an answer (never swallowed: it is the reason of the
// refusal). A proposal whose sum is 0 is not checked: it goes back to its base.
[[nodiscard]] inline LiveHandCheck EvaluateLiveHandCheck(const LiveHandChecker& checker,const LiveHandProposal& proposal){
    LiveHandCheck out;
    if(proposal.zero){out.status=LiveHandCheck::Status::accepted;out.mapping=proposal.base;return out;}
    out.status=LiveHandCheck::Status::error;
    if(!checker){out.detail="no check of hand steps is connected";return out;}
    try{return checker(proposal.base,proposal.total);}
    catch(const std::exception& error){out.detail=error.what();}
    catch(...){out.detail="an exception of an unknown kind";}
    return out;
}

class LivePlacementMachine {
public:
    LivePlacementMachine()=default;

    // A session begins with the condition of `condition_sha256` (the sha of the file that was read) and its base pose p_b.
    //  - the first session, or a condition that differs from the one P belongs to: P is the condition's position (a hand-set P is dropped
    //    with it) and one estimate is asked for (start for the first session, condition-changed otherwise). A request that was waiting is replaced;
    //  - the same condition: P stays as it is, whatever it came from (a hand-set P too), and nothing is asked for (a restart of Live by hand,
    //    or after a shot). A request that was left (an estimate that was running when the last session ended, or one that a capture kept)
    //    is asked for again, once. A position corrected from the photos that waits to be drawn is carried into this session once: the window
    //    starts Live again right after it applies the capture's result, and the new session draws it (nothing else changes: P, its source,
    //    its serial, what is wanted and the counters stay). When a session of the same condition begins again and it is still not drawn, it is
    //    dropped as when it could not be drawn (DrawFailed): P stays, and the view says that the JPEG of that capture was made with a position
    //    the live C does not draw.
    // `live_enabled` is false when the condition has no registration.live: nothing is ever estimated, and P can still be set by a shot or by hand.
    // `kept_by_hand` (#471): the condition's own position is one that a person kept as the calibration (the revision in force is of kind
    // manual-adjustment). P is the condition's position as for any condition, but no estimate is asked for by the start of a session or by the
    // change of the condition: the position that a person kept is not moved until a person asks (the button, which works as before, or a hand
    // step). The same holds for a hand-set P of the condition before: it is dropped with its condition as before.
    // Throws std::invalid_argument for an empty sha or a base pose that is not finite.
    void BeginSession(const std::string& condition_sha256,const a0::m2::experimental::content_registration::PoseParameters& base_pose,bool live_enabled,
        bool kept_by_hand=false){
        if(condition_sha256.empty())throw std::invalid_argument("live placement: no condition");
        RequireFinite(base_pose);
        live_enabled_=live_enabled;
        kept_by_hand_=kept_by_hand;
        capturing_=false;   // a session begins after the capture it follows (or after one that did not end with a JPEG)
        if(!configured_ || sha_!=condition_sha256){
            const bool first=!configured_;
            const bool hand_dropped=configured_ && source_==LivePlacementSource::manual;
            configured_=true;sha_=condition_sha256;base_=base_pose;
            ResetPlacement();
            hand_discarded_by_condition_=hand_dropped;
            if(live_enabled_ && !kept_by_hand_)Ask(first?LiveEstimateAsk::start:LiveEstimateAsk::condition_changed);
            return;
        }
        // The same condition: the worker of the session before is gone, so a job that was running did not finish and is asked for again.
        // A position corrected from the photos crosses one session (the one that begins after the shot), not two.
        if(PhotoCorrectionWaits()){
            if(!pending_->carried)pending_->carried=true;
            else DropPhotoCorrection();
        }
        base_=base_pose;
        in_flight_=false;
        if(activity_==LivePlacementActivity::estimating && !pending_)activity_=LivePlacementActivity::requested;
        if(!live_enabled_){
            activity_=LivePlacementActivity::idle;ask_.reset();
            if(pending_ && pending_->kind==PendingKind::estimate)pending_.reset();
        }
    }
    [[nodiscard]] bool Configured() const {return configured_;}
    [[nodiscard]] const std::string& ConditionSha256() const {return sha_;}
    // The placement of the two cameras changed (#463): the next session begins as a session of another condition even when it reads the same
    // condition file again (a change and the change back, or a change that no composite could be drawn for in between). P is put back to the
    // condition's position and the serial moves, so that a press made against a picture from before the change is stale. Nothing else changes.
    void ForgetCondition(){sha_.clear();}

    // The button: one estimate is asked for. Refused while one is asked for or running, when the condition has no live estimate, and
    // from a pair capture's request until its result is in. Refused as busy while a position corrected from the photos waits to be drawn:
    // an estimate never replaces it before it is drawn.
    LiveAskResult RequestEstimate(LiveEstimateAsk ask){
        ++counters_.asked;
        if(!configured_ || !live_enabled_){++counters_.refused;return LiveAskResult::disabled;}
        if(capturing_){++counters_.refused;return LiveAskResult::capturing;}
        if(PhotoCorrectionWaits()){++counters_.refused;return LiveAskResult::busy;}
        if(activity_!=LivePlacementActivity::idle){++counters_.refused;return LiveAskResult::busy;}
        Ask(ask);
        return LiveAskResult::accepted;
    }

    // The next job, or nullopt when nothing is asked for or one is running (or a pair capture holds P). Always a full estimate from the
    // condition's base pose.
    [[nodiscard]] std::optional<LiveJob> BeginJob(){
        if(!configured_ || capturing_ || activity_!=LivePlacementActivity::requested || in_flight_ || PhotoCorrectionWaits())return std::nullopt;
        LiveJob job;
        job.kind=LiveJobKind::full;
        job.full_reason=ask_==LiveEstimateAsk::button?LiveFullReason::button:ask_==LiveEstimateAsk::condition_changed?LiveFullReason::condition_reloaded:LiveFullReason::session_start;
        job.base_pose=base_;job.start_pose=base_;job.start_surface={};
        job.id=++job_counter_;job.revision=revision_;
        in_flight_=true;in_flight_id_=job.id;
        activity_=LivePlacementActivity::estimating;
        ++counters_.jobs;
        return job;
    }

    enum class AcceptKind {pending_draw,not_decided,discarded_stale};
    // The outcome of a job. A usable one becomes the position that is wanted: P is replaced when it has been drawn (Committed), not before.
    // Anything else leaves P as it is, records the reasons, and asks for nothing more. The result of a job that a hand press, a pair
    // capture or a new condition overtook is dropped, and so is one that comes while a position corrected from the photos waits to be drawn.
    AcceptKind Accept(const LiveJob& job,const LiveEstimateOutcome& outcome){
        const bool mine=in_flight_ && job.id==in_flight_id_;
        if(mine)in_flight_=false;
        if(!mine || job.revision!=revision_ || capturing_ || PhotoCorrectionWaits()){
            ++counters_.discarded_stale;
            if(mine && activity_==LivePlacementActivity::estimating){activity_=LivePlacementActivity::idle;ask_.reset();}
            return AcceptKind::discarded_stale;
        }
        if(outcome.usable && Finite(outcome.pose) && Finite(outcome.surface)){
            Pending pending;
            pending.kind=PendingKind::estimate;
            pending.mapping=a0::m2::experimental::RegisteredMapping{outcome.pose,outcome.surface,std::nullopt};
            pending.beyond_envelope=outcome.beyond_envelope;pending.exceeded=outcome.exceeded;
            pending.source=ask_==LiveEstimateAsk::button?LivePlacementSource::auto_button:LivePlacementSource::auto_start;
            pending_=std::move(pending);
            ++wanted_serial_;
            return AcceptKind::pending_draw;   // activity stays estimating until the position is drawn
        }
        Fail(outcome.reasons);
        return AcceptKind::not_decided;
    }
    // A job that did not estimate anything (no frames, the worker was stopped): it is asked for again, and nothing is recorded.
    void Release(const LiveJob& job){
        if(!in_flight_ || job.id!=in_flight_id_)return;
        in_flight_=false;
        if(job.revision==revision_){activity_=LivePlacementActivity::requested;++counters_.released;}
        else if(activity_==LivePlacementActivity::estimating){activity_=LivePlacementActivity::idle;ask_.reset();}
    }

    // The mapping that C has to be drawn with: the position that waits to be drawn (an estimate's, a hand step's or one corrected from the
    // photos), else P.
    [[nodiscard]] const a0::m2::experimental::RegisteredMapping& Wanted() const {return pending_?pending_->mapping:placement_;}
    [[nodiscard]] bool HasPending() const {return pending_.has_value();}
    // The position that waits to be drawn is an estimate's (not a hand step's, nor one corrected from the photos).
    [[nodiscard]] bool PendingIsEstimate() const {return pending_ && pending_->kind==PendingKind::estimate;}
    // The position that waits to be drawn is one corrected from the photos (ApplyCapture at the level photo-corrected).
    [[nodiscard]] bool PendingIsPhotoCorrection() const {return PhotoCorrectionWaits();}
    // Changes whenever Wanted() does (a position waits, a position that waited is dropped, a shot, a new condition), not when a pending
    // position becomes P.
    [[nodiscard]] std::uint64_t WantedSerial() const {return wanted_serial_;}
    // The wanted mapping was drawn: a pending position becomes P.
    void Committed(){
        if(!pending_)return;
        Pending pending=std::move(*pending_);
        pending_.reset();
        placement_=pending.mapping;
        hand_discarded_by_condition_=false;
        photo_not_drawn_=false;
        if(pending.kind==PendingKind::estimate){
            source_=pending.source;
            ClearHand();hand_returned_=false;
            beyond_envelope_=pending.beyond_envelope;exceeded_=pending.exceeded;
            outcome_=LivePlacementOutcomeKind::placed;outcome_ask_=ask_;failure_.clear();
            activity_=LivePlacementActivity::idle;ask_.reset();
            ++counters_.placed;
        }else if(pending.kind==PendingKind::photo_corrected){
            // A position corrected from the photos: P is the mapping the capture's JPEG was remade with, after-capture, with no hand mark and
            // nothing said of a range (the photo correction takes no position beyond a range). What an estimate came to before is not
            // what made P.
            source_=LivePlacementSource::after_capture;
            ClearHand();hand_returned_=false;
            beyond_envelope_=false;exceeded_.clear();
            outcome_=LivePlacementOutcomeKind::none;outcome_ask_.reset();failure_.clear();
            ++counters_.photo_corrections_drawn;
        }else{
            // A hand step: the position is by hand, or it is what it was before the hand steps (the sum came back to 0, or the result is
            // the condition's own position), and then no hand mark stays.
            beyond_envelope_=false;exceeded_.clear();
            if(pending.kind==PendingKind::hand_manual){
                source_=LivePlacementSource::manual;
                base_source_=pending.base_source;hand_base_=pending.hand_base;hand_total_=pending.total;
                base_beyond_=pending.base_beyond_envelope;base_exceeded_=pending.base_exceeded;
                hand_returned_=false;
            }else{
                source_=pending.source;
                ClearHand();
                hand_returned_=pending.returned_to_base;
                // Back to what it was before the hand steps: what was said of that position (an estimate applied beyond a range) is said again.
                if(pending.returned_to_base){beyond_envelope_=pending.base_beyond_envelope;exceeded_=pending.base_exceeded;}
            }
        }
        ++serial_;capture_.reset();
    }
    // The wanted mapping could not be drawn: a pending position is dropped and P stays (and the sum of a hand step that waited is P's again).
    // A position corrected from the photos that could not be drawn leaves P, its source and its serial, and the view says that the JPEG of
    // that capture was made with a position the live C does not draw; the next pair capture is taken with P.
    void DrawFailed(std::string reason){
        if(!pending_)return;
        if(pending_->kind==PendingKind::photo_corrected){DropPhotoCorrection();return;}
        const bool estimate=pending_->kind==PendingKind::estimate;
        pending_.reset();
        ++wanted_serial_;
        if(estimate)Fail({std::move(reason)});
        else{++counters_.hand_draw_failed;++hand_serial_;}   // a press that was made against the hand position that waited is stale
    }

    // ---- Hand steps (#437 stage 2) ----
    // A press of a hand button: `delta` is the counts of its step (12 px is 12 counts, 4 px is 4, 1 px is 1, 0.2 degrees is 4, 0.05 is 1; the sign is the
    // direction). The sum of the counts entered since the position before the first press (hand_base) is solved once from that position by the
    // caller's check; a press never builds on the position that the press before it gave. The result is a position that waits to be drawn
    // (Wanted()), and P becomes it when it has been drawn (Committed), as for an estimate.
    //  - It is accepted only while Live is running, the screen was drawn with P (the caller says both), no pair capture holds P, and the
    //    check accepts: the result's pose is inside the pose envelope, its mapping passes the cover check, and it can be solved. A
    //    refused press changes nothing and rounds nothing.
    //  - A press that comes before the one before it was drawn is accepted and replaces the position that waits: the sum is the sum of both.
    //  - An accepted press withdraws the estimate that was asked for (not begun, running, or waiting to be drawn): its result is dropped,
    //    and nothing runs until the button is pressed again. This holds for an estimate whose result came while the press was checked:
    //    the press still wins, and the result that waits to be drawn is dropped (only a change of P or of the hand position that waits
    //    makes the press stale).
    //  - A sum that comes back to exactly 0 is not a step: P goes back to what it was before the first press, source included, and no hand
    //    mark stays, whatever that position was (an estimate that was outside the envelope included). A result that is the condition's own
    //    position (bit for bit) is also not by hand: the source is fixed-condition and no hand mark stays.
    // The three calls are one: HandStep. They are apart so that a caller that guards the machine with a lock does not hold it while the check
    // runs (the check scans the full-size output). CommitHandStep refuses (refused_stale) a proposal whose P or hand position that waits changed.
    [[nodiscard]] LiveHandPrepared PrepareHandStep(const a0::m2::experimental::HandCounts& delta,const LiveHandContext& context){
        LiveHandPrepared prepared;
        const auto refuse=[&](LiveHandOutcome outcome){++counters_.hand_refused;prepared.outcome=outcome;return prepared;};
        if(!configured_)return refuse(LiveHandOutcome::refused_not_configured);
        if(capturing_)return refuse(LiveHandOutcome::refused_capturing);
        if(!context.live_running)return refuse(LiveHandOutcome::refused_stopped);
        if(!context.drawn_with_placement)return refuse(LiveHandOutcome::refused_not_drawn);
        // A position corrected from the photos waits to be drawn: the screen is not drawn with the position in force yet.
        if(PhotoCorrectionWaits())return refuse(LiveHandOutcome::refused_not_drawn);
        if(delta.IsZero())return refuse(LiveHandOutcome::refused_zero);
        // What the press builds on: the position that waits when it is a hand step, else P (or P's own base when P is by hand).
        a0::m2::experimental::HandCounts before;
        auto& proposal=prepared.proposal;
        if(HandWaits()){
            proposal.base=*pending_->hand_base;proposal.base_source=*pending_->base_source;before=pending_->total;
            proposal.base_beyond_envelope=pending_->base_beyond_envelope;proposal.base_exceeded=pending_->base_exceeded;
        }else if(source_==LivePlacementSource::manual){
            proposal.base=*hand_base_;proposal.base_source=*base_source_;before=hand_total_;
            proposal.base_beyond_envelope=base_beyond_;proposal.base_exceeded=base_exceeded_;
        }else{
            proposal.base=a0::m2::experimental::RegisteredMapping{placement_.pose,placement_.surface,std::nullopt};proposal.base_source=source_;
            proposal.base_beyond_envelope=beyond_envelope_;proposal.base_exceeded=exceeded_;
        }
        try{proposal.total=a0::m2::experimental::AddHandCounts(before,delta);}
        catch(const std::out_of_range&){return refuse(LiveHandOutcome::refused_range);}
        proposal.zero=proposal.total.IsZero();
        proposal.revision=revision_;proposal.hand_serial=hand_serial_;proposal.serial=serial_;
        prepared.outcome=LiveHandOutcome::accepted;
        return prepared;
    }
    // "Live is running" is judged once, at the press (PrepareHandStep, context.live_running), and it means only that Live was not being stopped
    // or closed then. It does not cover a camera that fell away so that the pictures stopped, and CommitHandStep does not ask again whether
    // Live stopped while the check ran: a position that is accepted then waits, and is baked and drawn by the next session of Live.
    LiveHandResult CommitHandStep(const LiveHandProposal& proposal,const LiveHandCheck& check){
        LiveHandResult result;result.total=proposal.total;
        const auto refuse=[&](LiveHandOutcome outcome){++counters_.hand_refused;result.outcome=outcome;return result;};
        if(!configured_)return refuse(LiveHandOutcome::refused_not_configured);
        if(capturing_)return refuse(LiveHandOutcome::refused_capturing);
        if(PhotoCorrectionWaits())return refuse(LiveHandOutcome::refused_not_drawn);
        // Stale when what the press built on changed: P (serial), the hand position that waits (hand_serial), or anything that moved the revision
        // (another press, a capture, a new condition). An estimate's result that came meanwhile and waits to be drawn is not: it is withdrawn below.
        if(proposal.revision!=revision_ || proposal.hand_serial!=hand_serial_ || proposal.serial!=serial_)return refuse(LiveHandOutcome::refused_stale);
        a0::m2::experimental::RegisteredMapping mapping{proposal.base.pose,proposal.base.surface,std::nullopt};
        if(!proposal.zero){
            switch(check.status){
            case LiveHandCheck::Status::accepted:break;
            case LiveHandCheck::Status::refused_envelope:result.exceeded=check.exceeded;return refuse(LiveHandOutcome::refused_envelope);
            case LiveHandCheck::Status::refused_cover:result.seam_covered=check.seam_covered;result.output_covered=check.output_covered;return refuse(LiveHandOutcome::refused_cover);
            case LiveHandCheck::Status::refused_unsolvable:return refuse(LiveHandOutcome::refused_unsolvable);
            case LiveHandCheck::Status::error:result.detail=check.detail;return refuse(LiveHandOutcome::refused_error);
            }
            // A status that the switch does not name (one that is added later and forgotten here) is never taken as accepted.
            if(check.status!=LiveHandCheck::Status::accepted)return refuse(LiveHandOutcome::refused_error);
            if(!Finite(check.mapping.pose) || !Finite(check.mapping.surface))return refuse(LiveHandOutcome::refused_unsolvable);
            mapping=a0::m2::experimental::RegisteredMapping{check.mapping.pose,check.mapping.surface,std::nullopt};
        }
        // Accepted from here.
        result.outcome=LiveHandOutcome::accepted;result.mapping=mapping;
        result.withdrew_estimate=in_flight_ || activity_!=LivePlacementActivity::idle || (pending_ && pending_->kind==PendingKind::estimate);
        if(result.withdrew_estimate)++counters_.hand_withdrawn_estimates;
        ++counters_.hand_accepted;
        ++revision_;++wanted_serial_;++hand_serial_;       // a running estimate's result is stale; a position that waited is replaced
        activity_=LivePlacementActivity::idle;ask_.reset();
        outcome_=LivePlacementOutcomeKind::none;outcome_ask_.reset();failure_.clear();
        const bool from_hand=source_==LivePlacementSource::manual;
        Pending pending;
        pending.mapping=mapping;pending.hand_base=proposal.base;pending.base_source=proposal.base_source;pending.total=proposal.total;
        pending.base_beyond_envelope=proposal.base_beyond_envelope;pending.base_exceeded=proposal.base_exceeded;
        if(proposal.zero){
            result.returned_to_base=true;
            if(!from_hand){pending_.reset();return result;}   // P is what it was before the hand steps already: nothing waits
            pending.kind=PendingKind::hand_restore;pending.source=proposal.base_source;pending.returned_to_base=true;
        }else if(a0::m2::experimental::IsConditionPosition(mapping,base_)){   // the one test that the capture's entrance uses too
            result.became_condition_position=true;
            pending.kind=PendingKind::hand_restore;pending.source=LivePlacementSource::fixed_condition;
        }else{
            pending.kind=PendingKind::hand_manual;pending.source=LivePlacementSource::manual;
        }
        pending_=std::move(pending);
        return result;
    }
    // The three calls in one, for a caller that has no lock to spare.
    LiveHandResult HandStep(const a0::m2::experimental::HandCounts& delta,const LiveHandContext& context,const LiveHandChecker& checker){
        const auto prepared=PrepareHandStep(delta,context);
        if(prepared.outcome!=LiveHandOutcome::accepted){
            LiveHandResult refused;refused.outcome=prepared.outcome;refused.total=prepared.proposal.total;
            return refused;
        }
        return CommitHandStep(prepared.proposal,EvaluateLiveHandCheck(checker,prepared.proposal));
    }
    // "Back to automatic": the press that takes off the whole sum entered by hand (the sum of the hand position that waits, else P's), so
    // the answer is the one of a hand press whose sum comes back to 0: P goes back to the position before the first hand press, bit for bit,
    // with the source it had, and no hand mark stays; P becomes it once drawn (Committed, serial +1), or at once when the hand position had
    // not been drawn yet. Nothing is checked. It is refused as a hand press is (a pair capture holds P, Live is stopped, the screen is not
    // drawn with P, a position corrected from the photos waits to be drawn), and with refused_zero when nothing was entered by hand (P is
    // not by hand and no hand position waits); a refusal changes nothing.
    LiveHandResult ReturnToAutomatic(const LiveHandContext& context){
        a0::m2::experimental::HandCounts entered;
        if(HandWaits())entered=pending_->total;
        else if(source_==LivePlacementSource::manual)entered=hand_total_;
        const auto negate=[](std::int32_t v,bool& ok){
            if(v==std::numeric_limits<std::int32_t>::min()){ok=false;return std::int32_t{0};}
            return static_cast<std::int32_t>(-v);
        };
        bool ok=true;
        const a0::m2::experimental::HandCounts back{negate(entered.seam_dx,ok),negate(entered.seam_dy,ok),negate(entered.rotation,ok)};
        if(!ok){++counters_.hand_refused;LiveHandResult refused;refused.outcome=LiveHandOutcome::refused_range;refused.total=entered;return refused;}
        return HandStep(back,context,LiveHandChecker{});
    }

    // ---- A pair capture (#437 stage 2) ----
    // The request of a pair capture: P is frozen until the capture's result is in (ApplyCapture, or EndCapture when there is none). What the
    // capture is given is P as it is drawn: Placement() and Serial(), never Wanted(). A position that waited to be drawn is dropped (and
    // WantedSerial() moves, so that a bake that is in progress for it is dropped too), the result of an estimate that is running is
    // dropped, and the estimate that was asked for stays asked for: it is gone when the JPEG's result is applied, and it runs once when Live
    // starts again if there is no JPEG. While frozen, a hand press and the button are refused, and no job begins.
    // `drawn_with_placement`: the picture on the screen was drawn with a table baked for P (the caller compares); without it the capture is
    // not admitted and nothing changes. While a position corrected from the photos waits to be drawn, the capture is not admitted either
    // (not_drawn) and the position keeps waiting: no pair capture is admitted until it is drawn. A capture of one camera is not a pair
    // capture and does not call this.
    LiveCaptureBegin BeginCapture(bool drawn_with_placement){
        LiveCaptureBegin begin;
        if(!configured_){begin.admission=LiveCaptureAdmission::not_configured;return begin;}
        if(capturing_){begin.admission=LiveCaptureAdmission::already_capturing;return begin;}
        if(!drawn_with_placement || PhotoCorrectionWaits()){begin.admission=LiveCaptureAdmission::not_drawn;return begin;}
        begin.admission=LiveCaptureAdmission::accepted;
        begin.dropped_pending=pending_.has_value();
        begin.dropped_estimate=in_flight_ || activity_==LivePlacementActivity::estimating;
        if(pending_){pending_.reset();++wanted_serial_;}
        ++revision_;
        if(activity_==LivePlacementActivity::estimating)activity_=LivePlacementActivity::requested;
        capturing_=true;++counters_.captures_begun;
        LivePlacementGrant grant;
        grant.mapping=placement_;grant.serial=serial_;grant.source=source_;grant.condition_sha256=sha_;
        if(source_==LivePlacementSource::manual){grant.base_source=base_source_;grant.hand_entered=hand_total_;grant.hand_base=hand_base_;}
        begin.grant=std::move(grant);
        return begin;
    }
    // The capture ended with no JPEG that applies: P is free again.
    void EndCapture(){capturing_=false;}
    [[nodiscard]] bool Capturing() const {return capturing_;}

    // A capture ended with a JPEG made at geometry level `level` with `mapping` (the mapping of that level). The capture is over, whatever the
    // answer. A request that waited, a job that ran and a position that waited are dropped. The capture does not move P at once (#437): P,
    // its source, its serial and what was entered by hand stay as they are, whatever the level.
    //  - level "confirmed" (the JPEG was made with P): `mapping` must be P;
    //  - level "G4" (the JPEG was made with the condition's own position: P is the condition's own, or the cheap check refused P): `mapping`
    //    must be the condition's own;
    //  - level "photo-corrected" (the JPEG was remade with a position corrected from the photos): taken only as CheckPhotoCorrection says
    //    (the same condition, a finite mapping with no layer 2, `given_serial` recorded and equal to P's serial, P not by hand, no hand
    //    position and no other corrected position waiting). `mapping`, layer 2 left out, then waits to be drawn (Wanted(), source
    //    after-capture), and P becomes it when it has been drawn (Committed: P, the source after-capture and the serial +1), not before.
    //    Until then no pair capture is admitted, a hand press is refused (not drawn) and an estimate is not asked for (busy). When it cannot
    //    be drawn (DrawFailed), P stays;
    //  - any other level (G1 to G3: a JPEG made with a position that the live view did not draw) is refused and changes nothing.
    // While a position corrected from the photos waits to be drawn, a capture's result of any level is refused and changes nothing.
    // `condition_sha256` is the sha of the condition the JPEG was made with: another one than the session's is refused (false) and
    // changes nothing. `given_serial`, when the capture recorded the position it was given, must be P's serial. `layer_two_max_px`: the
    // largest shift of a layer 2 in `mapping` (LivePlacementLayerTwoMaxPx), kept in the note. `seam_difference_px`: the record's difference
    // at the seam between the estimate on the originals and P (confirmedPositionCheck.seamDifferencePx), kept in the note for the sentence
    // and the log; empty when the record has none. `difference_pitch_mm` and `difference_beyond_range` go with it into the note (the sentence's mm,
    // and why a difference is not given when the estimate was beyond the ranges).
    bool ApplyCapture(const a0::m2::experimental::RegisteredMapping& mapping,const std::string& level,const std::string& condition_sha256,
        std::optional<double> layer_two_max_px=std::nullopt,std::optional<std::uint64_t> given_serial=std::nullopt,
        std::optional<double> seam_difference_px=std::nullopt,double difference_pitch_mm=0,bool difference_beyond_range=false){
        capturing_=false;
        if(PhotoCorrectionWaits())return false;
        if(!configured_ || condition_sha256!=sha_ || !Finite(mapping.pose) || !Finite(mapping.surface))return false;
        if(given_serial && *given_serial!=serial_)return false;
        const a0::m2::experimental::RegisteredMapping condition{base_,{},std::nullopt};
        const bool corrected=level==kLiveCapturePhotoCorrectedLevel;
        if(level==kLiveCaptureConfirmedLevel){if(!LivePlacementSameMapping(mapping,placement_))return false;}
        else if(level=="G4"){if(!LivePlacementSameMapping(mapping,condition))return false;}
        else if(corrected){if(CheckPhotoCorrection(mapping,condition_sha256,given_serial)!=LivePhotoCorrectionAnswer::accepted)return false;}
        else return false;
        LivePlacementCaptureNote note;
        note.level=level;note.before=placement_;note.before_source=source_;
        note.made_with_placement=LivePlacementSameMapping(mapping,placement_);
        note.layer_two_dropped=LivePlacementHasLayerTwo(mapping);
        if(note.layer_two_dropped && layer_two_max_px && std::isfinite(*layer_two_max_px) && *layer_two_max_px>0)note.layer_two_max_px=layer_two_max_px;
        if(seam_difference_px && std::isfinite(*seam_difference_px) && *seam_difference_px>=0)note.difference_px=seam_difference_px;
        if(std::isfinite(difference_pitch_mm) && difference_pitch_mm>0)note.difference_pitch_mm=difference_pitch_mm;
        note.difference_beyond_range=difference_beyond_range;
        if(outcome_==LivePlacementOutcomeKind::not_decided){note.estimate_not_decided=true;note.estimate_not_decided_reasons=failure_;}
        pending_.reset();in_flight_=false;
        ++revision_;++wanted_serial_;
        activity_=LivePlacementActivity::idle;ask_.reset();
        // An estimate that decided nothing before the shot is not what the row says after it: the shot is (a later estimate is said again).
        if(outcome_==LivePlacementOutcomeKind::not_decided){outcome_=LivePlacementOutcomeKind::none;outcome_ask_.reset();failure_.clear();}
        capture_=std::move(note);
        photo_not_drawn_=false;
        if(corrected){
            Pending pending;
            pending.kind=PendingKind::photo_corrected;
            pending.mapping=a0::m2::experimental::RegisteredMapping{mapping.pose,mapping.surface,std::nullopt};
            pending.source=LivePlacementSource::after_capture;
            pending_=std::move(pending);
            ++counters_.photo_corrections_taken;
        }
        return true;
    }
    // Whether a capture's position corrected from the photos (the level photo-corrected) would be taken now, and why not. Changes nothing.
    // The capture must have recorded the serial of the position it was given, and it must be P's: the same record that comes again after
    // its position was drawn is refused (the serial moved).
    [[nodiscard]] LivePhotoCorrectionAnswer CheckPhotoCorrection(const a0::m2::experimental::RegisteredMapping& mapping,const std::string& condition_sha256,
        std::optional<std::uint64_t> given_serial) const {
        if(!configured_)return LivePhotoCorrectionAnswer::not_configured;
        if(condition_sha256!=sha_)return LivePhotoCorrectionAnswer::other_condition;
        if(!Finite(mapping.pose) || !Finite(mapping.surface))return LivePhotoCorrectionAnswer::not_finite;
        if(LivePlacementHasLayerTwo(mapping))return LivePhotoCorrectionAnswer::layer_two;
        if(!given_serial)return LivePhotoCorrectionAnswer::no_serial;
        if(*given_serial!=serial_)return LivePhotoCorrectionAnswer::other_serial;
        if(source_==LivePlacementSource::manual)return LivePhotoCorrectionAnswer::manual;
        if(HandWaits())return LivePhotoCorrectionAnswer::hand_waiting;
        if(PhotoCorrectionWaits())return LivePhotoCorrectionAnswer::already_waiting;
        return LivePhotoCorrectionAnswer::accepted;
    }
    [[nodiscard]] const std::optional<LivePlacementCaptureNote>& Capture() const {return capture_;}

    // ---- A result put away (#453) ----
    // The result of a pair capture was put away by a person. Only a mark: nothing is asked for, no position moves and nothing is sent. The
    // mark remembers the point it stands on and is read back by ResultClosed, which is true only while none of these happened since: an
    // estimate was asked for (the button; RequestEstimate counts every press, accepted or not), a hand step was accepted (the return to
    // automatic too), a pair capture was admitted, a capture's result was applied, or the condition changed (each of the last three moves
    // revision_). No other path of the machine reads or writes the mark, so none of them changes.
    void MarkResultClosed(){result_closed_=true;closed_revision_=revision_;closed_asked_=counters_.asked;}
    // The mark is taken off by a capture that the machine does not see (a capture of one camera).
    void ClearResultClosed(){result_closed_=false;}
    [[nodiscard]] bool ResultClosed() const {return result_closed_ && closed_revision_==revision_ && closed_asked_==counters_.asked;}

    [[nodiscard]] const a0::m2::experimental::RegisteredMapping& Placement() const {return placement_;}
    [[nodiscard]] LivePlacementSource Source() const {return source_;}
    [[nodiscard]] std::uint64_t Serial() const {return serial_;}
    [[nodiscard]] LivePlacementActivity Activity() const {return activity_;}
    [[nodiscard]] const LivePlacementCounters& Counters() const {return counters_;}
    [[nodiscard]] const a0::m2::experimental::content_registration::PoseParameters& BasePose() const {return base_;}

    [[nodiscard]] LivePlacementView View() const {
        LivePlacementView view;
        view.activity=activity_;view.ask=ask_;view.mapping=placement_;view.source=source_;view.serial=serial_;view.condition_sha256=sha_;
        view.beyond_envelope=beyond_envelope_;view.exceeded_components=exceeded_;
        view.outcome=outcome_;view.outcome_ask=outcome_ask_;view.last_failure=failure_;view.capture=capture_;
        view.live_enabled=live_enabled_;view.counters=counters_;
        view.condition_kept_by_hand=kept_by_hand_;
        view.base_source=base_source_;view.hand_base=hand_base_;
        if(source_==LivePlacementSource::manual)view.hand_entered=hand_total_;
        if(HandWaits())view.hand_wanted=pending_->total;
        view.hand_returned=hand_returned_;view.hand_discarded_by_condition=hand_discarded_by_condition_;view.capturing=capturing_;
        if(PhotoCorrectionWaits())view.photo_corrected_wanted=pending_->mapping;
        view.photo_corrected_not_drawn=photo_not_drawn_;
        view.result_closed=ResultClosed();
        return view;
    }

private:
    using Pose=a0::m2::experimental::content_registration::PoseParameters;
    using Surface=a0::m2::experimental::SurfacePlane;
    // estimate: an estimate's position. hand_manual: a hand step's position. hand_restore: a hand step whose position is not by hand (the
    // sum came back to 0, or the result is the condition's own position): P becomes it with the source `source` and no hand mark.
    // photo_corrected: a capture's position corrected from the photos: P becomes it with the source after-capture and no hand mark. It is
    // carried across one session of the same condition (`carried` says it was), and dropped as not drawn at the next. Only the two hand kinds
    // carry hand_base and base_source: code that reads them asks HandWaits(), never "not an estimate".
    enum class PendingKind {estimate,hand_manual,hand_restore,photo_corrected};
    struct Pending {
        PendingKind kind{PendingKind::estimate};
        a0::m2::experimental::RegisteredMapping mapping;
        LivePlacementSource source{LivePlacementSource::auto_start};
        bool beyond_envelope{false};
        std::vector<std::string> exceeded;
        // hand steps: the position before the first press, where it came from, and the sum that `mapping` was solved for
        std::optional<a0::m2::experimental::RegisteredMapping> hand_base;
        std::optional<LivePlacementSource> base_source;
        a0::m2::experimental::HandCounts total;
        bool returned_to_base{false};
        bool base_beyond_envelope{false};
        std::vector<std::string> base_exceeded;
        // photo_corrected: a session of the same condition began while it waited (it was carried into that session once)
        bool carried{false};
    };
    static bool Finite(const Pose& p){
        for(const double v:{p.rx_deg,p.ry_deg,p.rz_deg,p.tx_mm,p.ty_mm,p.tz_percent})if(!std::isfinite(v))return false;
        return true;
    }
    static bool Finite(const Surface& s){return std::isfinite(s.h0_mm) && std::isfinite(s.slope_x) && std::isfinite(s.slope_y);}
    static void RequireFinite(const Pose& p){if(!Finite(p))throw std::invalid_argument("live placement: the base pose must be finite");}
    void ClearHand(){base_source_.reset();hand_base_.reset();hand_total_={};base_beyond_=false;base_exceeded_.clear();}
    // A hand step's position waits to be drawn (its hand_base and base_source are set).
    [[nodiscard]] bool HandWaits() const {return pending_ && (pending_->kind==PendingKind::hand_manual || pending_->kind==PendingKind::hand_restore);}
    [[nodiscard]] bool PhotoCorrectionWaits() const {return pending_ && pending_->kind==PendingKind::photo_corrected;}
    // A position corrected from the photos that waited is dropped without being drawn: P, its source and its serial stay.
    void DropPhotoCorrection(){
        pending_.reset();
        ++wanted_serial_;
        photo_not_drawn_=true;
        ++counters_.photo_corrections_not_drawn;
    }
    void ResetPlacement(){
        placement_=a0::m2::experimental::RegisteredMapping{base_,{},std::nullopt};
        source_=LivePlacementSource::fixed_condition;
        ClearHand();hand_returned_=false;hand_discarded_by_condition_=false;
        beyond_envelope_=false;exceeded_.clear();
        pending_.reset();in_flight_=false;capture_.reset();photo_not_drawn_=false;
        outcome_=LivePlacementOutcomeKind::none;outcome_ask_.reset();failure_.clear();
        activity_=LivePlacementActivity::idle;ask_.reset();
        ++revision_;++wanted_serial_;++serial_;
    }
    void Ask(LiveEstimateAsk ask){
        ask_=ask;activity_=LivePlacementActivity::requested;
        outcome_=LivePlacementOutcomeKind::none;outcome_ask_.reset();failure_.clear();
    }
    void Fail(std::vector<std::string> reasons){
        outcome_=LivePlacementOutcomeKind::not_decided;outcome_ask_=ask_;failure_=std::move(reasons);
        activity_=LivePlacementActivity::idle;ask_.reset();
        ++counters_.not_decided;
    }

    bool configured_{false},live_enabled_{false},capturing_{false};
    bool kept_by_hand_{false};   // #471: the condition's own position was kept by a person (BeginSession)
    std::string sha_;
    Pose base_;
    a0::m2::experimental::RegisteredMapping placement_;
    LivePlacementSource source_{LivePlacementSource::fixed_condition};
    // P is by hand: the position before the first press, its source, and the sum of the counts entered since. All empty otherwise.
    std::optional<LivePlacementSource> base_source_;
    std::optional<a0::m2::experimental::RegisteredMapping> hand_base_;
    a0::m2::experimental::HandCounts hand_total_;
    bool base_beyond_{false};                // what was said of hand_base: an estimate that was applied beyond a range
    std::vector<std::string> base_exceeded_;
    bool hand_returned_{false},hand_discarded_by_condition_{false};
    // A position corrected from the photos was dropped without being drawn: the JPEG of the last capture was made with a position the live C
    // does not draw. Cleared when P changes, a capture's result is applied, or the condition changes.
    bool photo_not_drawn_{false};
    bool beyond_envelope_{false};
    std::vector<std::string> exceeded_;
    std::optional<Pending> pending_;
    std::optional<LivePlacementCaptureNote> capture_;
    LivePlacementActivity activity_{LivePlacementActivity::idle};
    std::optional<LiveEstimateAsk> ask_;
    LivePlacementOutcomeKind outcome_{LivePlacementOutcomeKind::none};
    std::optional<LiveEstimateAsk> outcome_ask_;
    std::vector<std::string> failure_;
    std::uint64_t revision_{0},serial_{0},wanted_serial_{0},job_counter_{0},in_flight_id_{0};
    // Moves when a hand position starts to wait, is replaced or is dropped without being drawn (a press, a bake that failed). The other ways a
    // hand position that waits goes (a capture, a capture's result, a new condition) move revision_, and its drawing moves serial_.
    // It does not move when an estimate's result takes the place of a hand position that waits (Accept). A press whose check runs then is
    // not stale and still wins (CommitHandStep drops the estimate's result that waits); a press that comes after the estimate's result took
    // the place builds on P, not on the hand position that went. The entrance refuses the estimate button while a hand position waits
    // (LiveHandLane::PressEstimate), so this order is hard to reach from there.
    std::uint64_t hand_serial_{0};
    bool in_flight_{false};
    LivePlacementCounters counters_;
    // MarkResultClosed: the mark and the revision and the count of asks it was made at (see ResultClosed).
    bool result_closed_{false};
    std::uint64_t closed_revision_{0},closed_asked_{0};
};
}
