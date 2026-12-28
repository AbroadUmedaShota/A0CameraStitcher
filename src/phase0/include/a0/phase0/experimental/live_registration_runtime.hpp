#pragma once
#include "a0/m2/document_render.hpp"
#include "a0/m2/experimental/mount_orientation.hpp"
#include "a0/m2/experimental/registration_mapping.hpp"
#include "a0/m2/render.hpp"
#include "a0/phase0/experimental/fixed_composite_preview.hpp"
#include "a0/phase0/experimental/live_placement.hpp"
#include "a0/phase0/experimental/live_registration_display.hpp"
#include "a0/phase0/experimental/live_registration_tracker.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <functional>
#include <locale>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {
// The part of the live C's registration that runs beside the window (#417 LC; docs/design/fixed-composite-registration.md 4 "the live
// C", 11.9, addendum 11.21; #437 stage 1). The machine (LivePlacementMachine, live_placement.hpp) holds the one confirmed position P that
// C is drawn with and says what to run: one estimate when the first session begins, one when the button is pressed. This file runs it on
// one worker thread of its own, bakes camera B's table again whenever P is to be replaced, and keeps the plan that the 80 ms loop of C draws
// with and the sentences that the window shows. No estimate runs unless one was asked for: there is no follow-up, no change detection, no
// holding time and no retry.
//
// Who calls what:
//  - the loop of C (merge worker): PublishBase when it has chosen the plan for a frame size, CurrentPlan on every pass. It never
//    estimates and never bakes; it only reads a shared_ptr under a mutex;
//  - the worker (Work / RunPass): the only caller of the machine's BeginJob / Accept, of the estimator and of RebakePreviewB. A new plan
//    is swapped in under the mutex when the bake is done, so a frame being drawn keeps the plan it started with (the two faces of B's
//    table). P is replaced only after the bake that draws it has passed;
//  - the window (UI thread): Status once per paint, RequestEstimate when the button is pressed, ApplyCapture when a shot ended with a JPEG,
//    ReturnToAutomatic when the button that goes back to the position before the hand steps is pressed;
//  - the loop of C again: DropWaitingCorrection when the worker of its session could not be started (nothing would draw a position corrected
//    from the photos in this session).
// Every member is safe to call from any of those threads. The estimator and the bake run with no lock held.

// ---- Design constants of the live view: a DRAFT -------------------------------------------------------------------------------
//
// The values that decided how the live C followed the paper (#417). They are one proposal, NOT decided by measurement and NOT part of the
// condition (the condition v3 carries none of them). Since #437 stage 1 the runtime reads none of the lines of the follow-up, of holding and
// of the replacement of an estimate, nor the lattice of difference_samples_per_axis (LiveRegistrationTracker, which still reads them, is not
// used by the runtime; the struct is kept so that the estimator's connection and the tracker's own tests keep their shape). Units: seconds;
// C pixels (the pixels of C's grid); a fraction; the brightness unit of A's band.
struct LiveTrackerDesign {
    LiveTrackerSettings tracker;
    unsigned difference_samples_per_axis{};   // the lattice that LiveMappingDifferencePx measures on (samples per axis)
};
inline constexpr LiveTrackerDesign kLiveTrackerDesignDraft{
    {0.5,    // follow_interval_seconds: from the end of one job to the start of the next follow-up
     3.0,    // hold_seconds: how long the last verified estimate is kept when no estimate can be made
     1.0,    // full_retry_seconds: the pause before a full estimate is tried again after it failed
     0.5,    // follow_change_limit_px: the follow-up's change of the seam column's displacement that counts as a change
     0.6,    // inlier_fraction_floor: matches kept by the follow-up
     20.0,   // brightness_change_limit: change of A's band brightness from the last full estimate (the paper was replaced)
     0.5,    // bake_threshold_px (tau_bake): B's table is baked again only when the wanted mapping is further than this from the baked one
     0.5,    // adopt_threshold_px: an estimate replaces the one in force only when it is further than this from it along the seam. Two
             //   estimates of a still scene differ by a fraction of a pixel at the seam (with a rare tail past the follow-up's limit) and by
             //   several pixels at the ends of C, where the directions that the seam does not constrain count. The line is the follow-up's
             //   own limit: a follow-up never replaces the estimate in force (it confirms it or asks for a full estimate), and a full estimate
             //   does when it is as far as the limit says a change is. Chosen on synthetic scenes (tests/live_registration_estimator_tests.cpp)
     1.0},   // adopt_sigma_factor: ... or further than its own uncertainty, when that is larger (the condition's line for the uncertainty is the cap)
    9};      // difference_samples_per_axis: 9 x 9 lattice

// ---- The entrance of the estimate: the one place to connect it -----------------------------------------------------------------
//
// What the estimator of the live C is given. The caller prepares every member from the plan and the job, so the function that
// connects the estimate (below) only has to read them. The members are, in the order of the entrance that S2 is to provide:
//  1. the two oriented, reduced live frames (the size of the plan's view);
//  2. C's grid: the frame in document mm (left, top, pitch) and the width and height in C pixels;
//  3. the mappings on that grid: A's (the plan's table) and a maker of B's mapping for a pose and a surface;
//  4. the condition's raster and seam column (they place the surface's origin) and the limits in C pixels (registration.live);
//  5. the design constants;
//  6. the job: the flag (follow or full), the pose and surface to start from (the estimate in force for a follow-up, the base pose
//     for a full estimate) and the base pose p_b.
//
// The estimate also needs what the condition says about the registration besides the limits of the live view: the ranges
// (registration.envelope, surfaceEnvelope), the geometry in the capture's pixels and applyBeyondEnvelope. The plan does not carry
// them, so whoever makes the estimator passes them (MakeLiveEstimator). Without them the estimate is not connected.
struct LiveRegistrationRanges {
    a0::m2::experimental::content_registration::RegistrationEnvelope envelope;
    std::optional<a0::m2::experimental::SurfaceEnvelope> surface_envelope;   // absent: the pose only (six components)
    std::uint32_t omega_margin_px{},guard_px{},band_half_width_px{};         // the capture's pixels (registration.geometry)
    bool apply_beyond_envelope{false};
};
[[nodiscard]] inline LiveRegistrationRanges LiveRegistrationRangesOf(const a0::m2::experimental::FixedCompositeConditionV3::Registration& registration){
    return {registration.envelope,registration.surface_envelope,registration.geometry.omega_margin_px,registration.geometry.guard_px,
        registration.geometry.band_half_width_px,registration.apply_beyond_envelope.value_or(false)};
}
struct LiveEstimatorInputs {
    const a0::m2::render::BgrImage* camera_a{};
    const a0::m2::render::BgrImage* camera_b{};
    FixedPreviewGrid grid;
    a0::m2::render::OutputToCamera camera_a_on_grid;
    std::function<a0::m2::render::OutputToCamera(const a0::m2::experimental::RegisteredMapping&)> camera_b_on_grid;
    a0::m2::render::OutputRaster raster{a0::m2::render::DocumentRegionUm{0,0,0,0},0,0,0};
    std::uint32_t seam_column{};
    std::optional<a0::m2::experimental::content_registration::RegistrationLimits> limits;
    LiveTrackerDesign design;
    const LiveJob* job{};
    // On C's own grid: the seam column in use and the blend width (the plan's), and the model behind camera_b_on_grid (B's
    // calibrated projection, A's calibrated centre and the surface's origin; they live as long as the plan the call was made from).
    std::uint32_t grid_seam_column{};
    std::uint32_t grid_mixing_width_px{};
    const a0::m2::experimental::content_registration::PoseModel* model_b{};
    a0::m2::experimental::content_registration::CameraCentre centre_a{};
    a0::m2::render::Point surface_origin_mm{};
    std::optional<LiveRegistrationRanges> ranges;
    // The worker's stop (the job's): asked between the estimate's steps; true ends the job early. May be empty.
    std::function<bool()> stop;
};
using LiveEstimatorEntrance=std::function<LiveEstimateOutcome(const LiveEstimatorInputs&)>;

// An estimate that cannot be used because the estimate is not connected (the window words it "not connected"). The machine then keeps
// the position it has (the condition's position until another one is decided) and records the reason.
[[nodiscard]] inline LiveEstimateOutcome LiveEstimatorNotConnected(const LiveEstimatorInputs&){
    LiveEstimateOutcome outcome;
    outcome.usable=false;
    outcome.reasons.emplace_back(kLiveEstimatorUnavailableReason);
    outcome.detail="the entrance of the live estimate is not connected";
    return outcome;
}

// The surface that the live mapping applies for an estimated plane: the plane turned about the seam line until it is level across the
// width, made with camera A's calibrated centre and the plane origin of the inputs (the ones behind camera_b_on_grid). The capture's
// mapping applies the same rule (report v10). This is the one call of content_registration::SurfaceAppliedAcrossWidth on the live path.
// Throws std::invalid_argument as that function does (a plane that turns away from camera A across the seam, a value that is not finite).
[[nodiscard]] inline a0::m2::experimental::SurfacePlane LiveAppliedSurfaceOf(const LiveEstimatorInputs& in,const a0::m2::experimental::SurfacePlane& estimated){
    return a0::m2::experimental::content_registration::SurfaceAppliedAcrossWidth(estimated,in.centre_a,in.surface_origin_mm);
}

// ---- The estimate of the live C --------------------------------------------------------------------------------------------------
//
// content_registration's estimate on a grid (EstimateRegistrationOnGrid), on C's grid with C's own mappings. A full job runs every
// stage; a follow-up runs the fine stage and the fit once from the estimate in force. The design constants are a DRAFT chosen on
// synthetic frames of the live view's coarseness (kRegistrationDesignLiveDraft).
//
// Two threads at most: the two sides of the band are measured side by side, each on one thread. The window's loop of C (every
// 80 ms) and the two camera threads run at the same time, and the estimate must not starve them on a four-core machine.
struct LiveEstimatorDesign {
    a0::m2::experimental::content_registration::GridRegistrationDesign grid;
    unsigned thread_count{};
};
inline constexpr LiveEstimatorDesign kLiveEstimatorDesignDraft{a0::m2::experimental::content_registration::kRegistrationDesignLiveDraft,2};

// Reasons that the estimate of the live C adds to the estimator's own: the job was stopped by the worker; the estimate is trusted
// but outside a range that the condition does not apply; the settings made from the condition were refused (a band that does not
// reach past the guard at this size, a mapping that cannot be evaluated).
inline constexpr std::string_view kLiveEstimateStoppedReason="stopped";
inline constexpr std::string_view kLiveEstimateBeyondEnvelopeReason="out-of-envelope";
inline constexpr std::string_view kLiveEstimateRefusedReason="estimate-refused";

// A message for a log line: kept when it cannot hold a path (a file system error carries the full path, with the user's name),
// replaced by a note otherwise.
[[nodiscard]] inline std::string LiveLogSafeText(std::string_view text){
    if(text.find('\\')!=std::string_view::npos || text.find('/')!=std::string_view::npos || text.size()>200)return "(message withheld: it may hold a path)";
    // One line of the log is one line: a control character (a line break above all) becomes a space.
    std::string safe(text);
    for(auto& c:safe)if(static_cast<unsigned char>(c)<0x20 || static_cast<unsigned char>(c)==0x7f)c=' ';
    // The same for what UTF-8 writes in several bytes: the C1 control characters (U+0080 to U+009F: C2 80 to C2 9F, the next line U+0085
    // among them) and the line and paragraph separators (U+2028 and U+2029: E2 80 A8 and E2 80 A9). Every byte of such a character becomes
    // a space, so the length stays.
    const auto at=[&safe](std::size_t index){return static_cast<unsigned char>(safe[index]);};
    for(std::size_t i=0;i+1<safe.size();++i){
        if(at(i)==0xc2 && at(i+1)>=0x80 && at(i+1)<=0x9f){safe[i]=' ';safe[i+1]=' ';++i;}
        else if(i+2<safe.size() && at(i)==0xe2 && at(i+1)==0x80 && (at(i+2)==0xa8 || at(i+2)==0xa9)){safe[i]=' ';safe[i+1]=' ';safe[i+2]=' ';i+=2;}
    }
    return safe;
}

// The estimate that the live C runs (LiveEstimateDetail, EstimateLiveRegistration, ConnectedLiveEstimatorEntrance) is in
// live_registration_estimate.hpp; this header only takes the entrance as a function (LiveEstimatorEntrance).

// The cheap check that an estimate's position passes before it is drawn (the one a hand step's result passes too: CheckRegisteredMappingCover
// with the condition's profile, seam column and the design's blend width). It returns the reasons that the position fails
// (kLivePositionSeamOutsideOverlapReason, kLivePositionOutputUncoveredReason); empty: it passes. It runs with no lock held and may throw (the
// estimate is then not decided, with kLivePositionCheckFailedReason). Empty function: no check.
using LiveMappingChecker=std::function<std::vector<std::string>(const a0::m2::experimental::RegisteredMapping&)>;

using LivePlanSource=std::function<std::shared_ptr<const FixedPreviewPlan>()>;
// The estimator that runs a job of the machine: it prepares the inputs from the plan in force and calls the entrance. A plan without a
// registered context gives an estimate that cannot be used (reason "no-registered-plan"). `ranges` is what the condition says
// about the registration (LiveRegistrationRangesOf); without it the connected entrance answers "not connected".
[[nodiscard]] inline LiveEstimator MakeLiveEstimator(LivePlanSource plan_source,const LiveTrackerDesign& design,LiveEstimatorEntrance entrance,
    std::optional<LiveRegistrationRanges> ranges=std::nullopt){
    if(!plan_source || !entrance)throw std::invalid_argument("live estimator: no plan source or entrance");
    return [plan_source=std::move(plan_source),design,entrance=std::move(entrance),ranges=std::move(ranges)](const LiveJob& job,
        const a0::m2::render::BgrImage& a,const a0::m2::render::BgrImage& b){
        const auto plan=plan_source();
        if(!plan || !plan->live || !plan->mapped){
            LiveEstimateOutcome outcome;
            outcome.reasons.emplace_back("no-registered-plan");
            return outcome;
        }
        LiveEstimatorInputs inputs;
        inputs.camera_a=&a;inputs.camera_b=&b;
        inputs.grid=plan->grid;
        inputs.camera_a_on_grid=plan->mapped->camera_a;
        const std::shared_ptr<const LiveRegistrationContext> context=plan->live;
        inputs.camera_b_on_grid=[context](const a0::m2::experimental::RegisteredMapping& mapping){return LiveViewRegisteredOutputToCamera(*context,mapping);};
        inputs.raster=context->raster;inputs.seam_column=context->seam_column;inputs.limits=context->live_limits;
        inputs.design=design;inputs.job=&job;
        inputs.grid_seam_column=plan->view.seam_column;inputs.grid_mixing_width_px=plan->settings.width_pixels;
        inputs.model_b=&context->model_b;inputs.centre_a=context->centre_a;inputs.surface_origin_mm=context->origin_mm;
        inputs.ranges=ranges;
        inputs.stop=job.stop;
        return entrance(inputs);
    };
}

// The largest distance, in pixels of the JPEG's raster (the condition's), between where `a` and `b` put the same pixel of the seam in the
// document, as SeamDifferencePx (confirmed_position.hpp) measures it: the one measure that the report's seamDifferencePx uses, which the
// screen's sentence after a shot and the log's seam_difference_px give as the report has it. Neither mapping may carry layer 2. LiveMappingDifferencePx measures the same
// thing over all of C, and there the directions that the seam does not constrain count as much as the ones it does.
// Throws std::invalid_argument without a registered plan, for a mapping with layer 2, and where a mapping cannot place a sample.
[[nodiscard]] inline double LiveSeamMappingDifferenceOutputPx(const FixedPreviewPlan& plan,const a0::m2::experimental::RegisteredMapping& a,
    const a0::m2::experimental::RegisteredMapping& b){
    if(!plan.live || !plan.live->raster.dpi)throw std::invalid_argument("no registered plan");
    const auto& context=*plan.live;
    return a0::m2::experimental::SeamDifferencePx(context.model_b,context.centre_a,context.origin_mm,a0::m2::experimental::content_registration::FrameOfRaster(context.raster),
        a,b,context.seam_column,context.raster.height_pixels);
}

// ---- What the window shows ------------------------------------------------------------------------------------------------------
struct LiveStatus {
    bool live_enabled{false};              // the condition has registration.live
    LivePlacementView placement;           // P, where it came from, what the last estimate came to
    bool bake_failed{false};               // P could not be drawn; C keeps the last mapping that could
    std::string state_text;                // LivePlacementStateText (UTF-8, one line)
    LiveOrientationTexts orientation;
    std::string orientation_line;          // LiveOrientationRowText (UTF-8, one line)
    std::uint64_t rebakes{},rebake_failures{};
    std::uint64_t rebakes_dropped{};       // tables that were baked and not taken (what was wanted changed while the bake ran)
};

// What the worker reads of the frames.
struct LiveFrameSource {
    std::function<bool()> ready;           // cheap: a fresh pair of frames exists
    std::function<bool(a0::m2::render::BgrImage&,a0::m2::render::BgrImage&)> snapshot;   // the oriented, reduced frames (the size of C's view)
};

struct LivePassResult {
    bool job_ran{false};                   // the estimator was called
    std::optional<LiveJobKind> kind;
    LiveAcceptKind accept{LiveAcceptKind::discarded_stale};   // applied: a position waits to be drawn; kept_previous: nothing was decided
    bool rebaked{false};
    bool rebake_failed{false};
};

[[nodiscard]] inline std::string_view LiveAcceptKindCode(LiveAcceptKind kind){
    switch(kind){
    case LiveAcceptKind::applied:return "applied";
    case LiveAcceptKind::kept_previous:return "kept-previous";
    case LiveAcceptKind::discarded_stale:return "discarded-stale";
    }
    return {};
}

class LiveRegistrationRuntime {
public:
    struct Config {
        LiveTrackerDesign design{kLiveTrackerDesignDraft};   // the estimator's connection reads it; the lines of the follow-up and of holding are not used
        a0::m2::experimental::content_registration::PoseParameters base_pose;   // p_b of the condition
        bool live_enabled{false};                                               // the condition has registration.live
        // #471: the condition's own position was kept by a person as the calibration (LivePlacementMachine::BeginSession's kept_by_hand).
        bool position_kept_by_hand{false};
        bool photo_correction_offered{false};                                   // the condition has registration.photo_correction (said by the sentence of an undecided position)
        a0::m2::experimental::MountOrientation mount{a0::m2::experimental::MountOrientation::normal};
        std::string condition_sha256;                                           // the file that this session was read from (not empty)
        std::optional<LivePlacementMachine> placement;                          // the machine of the sessions before: P is carried across them
        LiveHandChecker hand_check;                                             // the check of a hand step (see LiveHandChecker); empty: every step is refused
        LiveMappingChecker mapping_check;                                       // the check of an estimate's position before it is drawn; empty: none
        std::function<void(const std::string&)> log;                            // one line per event; may be empty
        // The quarter turns of the two placed cameras by side. Not set: both are `mount`. The counts in effect are SideTurnsOr(turns, mount);
        // the left side's (camera A of the profile) is removed from A's calibrated turn.
        std::optional<a0::m2::experimental::SideTurns> turns;
        // Which camera stands on each side. Not set: camera A on the left, the order of today. It names the reference (left) and the target (right)
        // cameras in the line of the live position; with camera A on the left the line is the same, byte for byte, as when it is not set.
        std::optional<a0::m2::experimental::RigPlacement> rig_placement;
    };
    // `profile` is the condition's verified profile: A's calibrated direction and B's moved direction come from it.
    // A position corrected from the photos that the session before left waiting is carried into a session of the same condition once; when
    // the machine drops it instead (a second session of the same condition, or another condition), one line says so.
    LiveRegistrationRuntime(Config config,a0::m2::render::DocumentRenderParameters profile)
        :config_(std::move(config)),profile_(std::move(profile)){
        if(config_.placement)machine_=*config_.placement;
        config_.placement.reset();
        const bool correction_waited=machine_.PendingIsPhotoCorrection();
        const std::uint64_t waited_serial=machine_.WantedSerial();
        const bool same_condition=machine_.Configured() && machine_.ConditionSha256()==config_.condition_sha256;
        machine_.BeginSession(config_.condition_sha256,config_.base_pose,config_.live_enabled,config_.position_kept_by_hand);
        orientation_a_=CameraOrientationOfCalibratedA(profile_.camera_a,a0::m2::experimental::SideTurnsOr(config_.turns,config_.mount).left);
        std::optional<std::string> dropped;
        {
            std::lock_guard lock(mutex_);
            if(correction_waited && !machine_.PendingIsPhotoCorrection())
                dropped=CorrectionDroppedLineLocked(same_condition?"session-again":"condition-changed",waited_serial);
            PublishStatusLocked();
        }
        if(dropped)Log(*dropped);
    }
    LiveRegistrationRuntime(const LiveRegistrationRuntime&)=delete;
    LiveRegistrationRuntime& operator=(const LiveRegistrationRuntime&)=delete;

    [[nodiscard]] const LiveTrackerDesign& Design() const {return config_.design;}
    [[nodiscard]] bool Enabled() const {return config_.live_enabled;}

    // The button: one estimate is asked for (refused while one is asked for or running, and when the condition has no live estimate).
    // One diagnostic line says what the press came to at the machine (#467: words only).
    LiveAskResult RequestEstimate(LiveEstimateAsk ask){
        LiveAskResult result{};
        {
            std::lock_guard lock(mutex_);
            result=machine_.RequestEstimate(ask);
            PublishStatusLocked();
        }
        Log(LiveEstimatePressLine(result));
        return result;
    }
    // A capture ended with a JPEG made with `mapping` (the mapping of the geometry level it chose) from the condition of `condition_sha256`.
    // The capture does not move P at once (#437): P, its source and its serial stay (LivePlacementMachine::ApplyCapture has the levels it takes).
    // At the level photo-corrected the JPEG was remade with a position corrected from the photos: when the machine takes it, it waits to be
    // drawn, the worker bakes it (in this session, or in the one of the same condition that the window starts right after the shot), and P
    // becomes it with the source after-capture and the next serial once it is drawn; when it cannot be drawn, P stays. One line says whether
    // it was taken and why not (LivePhotoCorrectionAnswer), with the corrected position in the one form of LivePlacementFields; the line of P
    // (C live_placement) says when it is drawn, and C live_photo_correction_dropped when it is dropped. False (nothing changed) when the
    // condition is not the session's or the level is not one that the machine takes.
    // `layer_two_max_px`: the largest shift of a layer 2 in `mapping` (LivePlacementLayerTwoMaxPx), for the sentence and the log.
    // The capture is over whatever the answer: a hold of P by BeginCapture ends. `given_serial`: the serial of the position that the capture
    // recorded it was given; it must be P's. `seam_difference_px`: the record's difference at the seam between the estimate on the
    // originals and P (confirmedPositionCheck.seamDifferencePx), said and logged as the record has it. `difference_pitch_mm`: the pitch of the
    // JPEG's pixels (for the mm in the sentence); `difference_beyond_range`: the estimate on the originals was outside the condition's ranges.
    bool ApplyCapture(const a0::m2::experimental::RegisteredMapping& mapping,const std::string& level,const std::string& condition_sha256,
        std::optional<double> layer_two_max_px=std::nullopt,std::optional<std::uint64_t> given_serial=std::nullopt,
        std::optional<double> seam_difference_px=std::nullopt,double difference_pitch_mm=0,bool difference_beyond_range=false){
        std::optional<std::string> line,correction;
        bool applied=false;
        {
            std::lock_guard lock(mutex_);
            const bool corrected=level==kLiveCapturePhotoCorrectedLevel;
            // What the machine says of the corrected position, asked before it is given (afterwards it waits, and the answer would be "already waiting").
            const auto answer=corrected?machine_.CheckPhotoCorrection(mapping,condition_sha256,given_serial):LivePhotoCorrectionAnswer::accepted;
            applied=machine_.ApplyCapture(mapping,level,condition_sha256,layer_two_max_px,given_serial,seam_difference_px,difference_pitch_mm,difference_beyond_range);
            if(applied){
                bake_failed_=false;failed_wanted_serial_.reset();
                line=CaptureLineLocked();
            }
            if(corrected)correction=CorrectionTakenLine(applied,answer,mapping,condition_sha256,given_serial);
            PublishStatusLocked();
        }
        if(line)Log(*line);
        if(correction)Log(*correction);
        return applied;
    }
    // The worker of this session could not be started (the window's loop of C says so): a position corrected from the photos that waits to be
    // drawn would wait for nothing, so it is dropped as when it could not be drawn (LivePlacementMachine::DrawFailed: P, its source and its
    // serial stay, and the view says that the JPEG of that capture was made with a position the live C does not draw), with one line that
    // gives `reason`. A position of an estimate, of a hand step or of a return to the position before the hand steps that waits is left as it
    // is, and nothing happens when nothing waits.
    void DropWaitingCorrection(const char* reason){
        const std::string why=reason?reason:"";
        std::optional<std::string> line;
        {
            std::lock_guard lock(mutex_);
            if(!machine_.PendingIsPhotoCorrection())return;
            const auto wanted_serial=machine_.WantedSerial();
            machine_.DrawFailed(why);
            line=CorrectionDroppedLineLocked(why,wanted_serial);
            PublishStatusLocked();
        }
        Log(*line);
    }

    // ---- Hand steps and the freeze of a pair capture (#437 stage 2) ----
    // Whether the picture on the screen was drawn with a table baked for P: `drawn` is the plan that the last picture was drawn with (not
    // CurrentPlan() as it is now: a table that was swapped in a moment ago has not been drawn yet). The one test that a pair capture and a hand
    // press are both admitted by.
    [[nodiscard]] bool DrawnWithPlacement(const std::shared_ptr<const FixedPreviewPlan>& drawn) const {
        std::lock_guard lock(mutex_);
        return DrawnWithPlacementLocked(drawn);
    }
    // A hand press (LivePlacementMachine::PrepareHandStep has the rules). `live_running`: the window's Live runs and is not stopping. The
    // check runs with no lock held. Accepted: a position waits to be drawn, the worker bakes it, and P becomes it once drawn.
    // While the press is checked, an estimate's position is neither baked nor drawn (Rebake), so that a press that is accepted withdraws it
    // whichever of the two checks ran first (ADR-0046 decision 3); a press that is refused leaves it to the next pass.
    LiveHandResult HandStep(const a0::m2::experimental::HandCounts& delta,const std::shared_ptr<const FixedPreviewPlan>& drawn,bool live_running){
        LiveHandPrepared prepared;
        {
            std::lock_guard lock(mutex_);
            prepared=machine_.PrepareHandStep(delta,LiveHandContext{live_running,DrawnWithPlacementLocked(drawn)});
            if(prepared.outcome!=LiveHandOutcome::accepted)PublishStatusLocked();
            else ++hand_checks_running_;
        }
        LiveHandResult result;
        if(prepared.outcome!=LiveHandOutcome::accepted){
            result.outcome=prepared.outcome;
        }else{
            LiveHandCheck check;
            try{check=EvaluateLiveHandCheck(config_.hand_check,prepared.proposal);}
            catch(...){std::lock_guard lock(mutex_);--hand_checks_running_;PublishStatusLocked();throw;}
            std::lock_guard lock(mutex_);
            --hand_checks_running_;
            result=machine_.CommitHandStep(prepared.proposal,check);
            PublishStatusLocked();
        }
        Log(HandStepLine(delta,result));
        return result;
    }
    // "Back to automatic" (LivePlacementMachine::ReturnToAutomatic): the press that takes off the whole sum entered by hand, so that P goes
    // back to the position before the first hand press, bit for bit, once it is drawn. Nothing is checked, so it runs with the lock held.
    // `drawn` and `live_running` are what a hand press is given. One line in the shape of a hand press's, whose delta is the step that takes
    // the sum off.
    LiveHandResult ReturnToAutomatic(const std::shared_ptr<const FixedPreviewPlan>& drawn,bool live_running){
        LiveHandResult result;
        a0::m2::experimental::HandCounts back;
        {
            std::lock_guard lock(mutex_);
            const auto view=machine_.View();
            back=NegatedForLog(view.hand_wanted?*view.hand_wanted:view.hand_entered?*view.hand_entered:a0::m2::experimental::HandCounts{});
            result=machine_.ReturnToAutomatic(LiveHandContext{live_running,DrawnWithPlacementLocked(drawn)});
            PublishStatusLocked();
        }
        Log(HandStepLine(back,result,"live_return_to_automatic"));
        return result;
    }
    // The request of a pair capture: P is frozen (nothing changes it, and no estimate begins) until ApplyCapture or EndCapture. What it is given
    // is P as it is drawn. Refused (nothing changes) unless the screen was drawn with P.
    LiveCaptureBegin BeginCapture(const std::shared_ptr<const FixedPreviewPlan>& drawn,
        std::optional<std::uint64_t> expected_serial=std::nullopt){
        LiveCaptureBegin begin;
        {
            std::lock_guard lock(mutex_);
            begin=machine_.BeginCapture((!expected_serial || machine_.Serial()==*expected_serial) &&
                DrawnWithPlacementLocked(drawn));
            PublishStatusLocked();
        }
        std::ostringstream line;line.imbue(std::locale::classic());
        line<<"C live_capture_request admission="<<LiveCaptureAdmissionCode(begin.admission);
        if(begin.grant)line<<" serial="<<begin.grant->serial<<" source="<<LivePlacementSourceCode(begin.grant->source)<<" dropped_pending="<<(begin.dropped_pending?1:0)
            <<" dropped_estimate="<<(begin.dropped_estimate?1:0);
        line<<" quality_accepted=0";
        Log(line.str());
        // #467: the estimate that was running (or whose position waited to be drawn) is dropped by the shot; one word line says so.
        if(begin.grant && begin.dropped_estimate)Log(LiveEstimateDroppedLine());
        return begin;
    }
    // The pair capture ended with no JPEG that applies: P is free again.
    void EndCapture(){
        std::lock_guard lock(mutex_);
        machine_.EndCapture();
        PublishStatusLocked();
    }
    // A result of a pair capture was put away (#453): only a mark on the machine (LivePlacementMachine::MarkResultClosed). Nothing is asked
    // for, no position moves and nothing is logged or sent. ClearResultClosed takes it off (a capture of one camera begins).
    void MarkResultClosed(){
        std::lock_guard lock(mutex_);
        machine_.MarkResultClosed();
        PublishStatusLocked();
    }
    void ClearResultClosed(){
        std::lock_guard lock(mutex_);
        machine_.ClearResultClosed();
        PublishStatusLocked();
    }

    // The machine as it is now: the window keeps it across the sessions (the runtime of the next session starts from it).
    [[nodiscard]] LivePlacementMachine PlacementMachine() const {std::lock_guard lock(mutex_);return machine_;}

    // The loop of C has chosen the plan (the fixed mapping of the condition) for the frame size. A plan chosen again for another
    // size drops the plan baked for the old one; P is baked into the new one by the worker.
    void PublishBase(const FixedPreviewPlan& plan){
        std::lock_guard lock(mutex_);
        base_=std::make_shared<const FixedPreviewPlan>(plan);
        ++base_serial_;current_.reset();
        bake_failed_=false;failed_wanted_serial_.reset();
        PublishStatusLocked();
    }
    // C is not drawn with a registered plan (no condition v3 plan for this size).
    void ClearBase(){
        std::lock_guard lock(mutex_);
        base_.reset();current_.reset();++base_serial_;
        bake_failed_=false;failed_wanted_serial_.reset();
        PublishStatusLocked();
    }
    [[nodiscard]] std::shared_ptr<const FixedPreviewPlan> BasePlan() const {std::lock_guard lock(mutex_);return base_;}
    // The plan with B's table baked for P; null until the first bake (draw with the base plan).
    [[nodiscard]] std::shared_ptr<const FixedPreviewPlan> CurrentPlan() const {std::lock_guard lock(mutex_);return current_;}
    [[nodiscard]] LiveStatus Status() const {std::lock_guard lock(mutex_);return status_;}
    [[nodiscard]] int WorkersRunning() const {return workers_running_.load();}

    // One pass of the worker: the estimate when one is asked for, then the bake when P is to be replaced or has not been drawn, then the
    // status. `stop` is the worker's stop: the job carries it to the estimator, and after it answers true nothing is checked or baked. A job
    // that was stopped (by the estimator's word, or by a stop that came while it ran), or that had no frames, did not estimate anything: it is
    // asked for again (not counted as an estimate that decided nothing).
    LivePassResult RunPass(const LiveFrameSource& frames,const LiveEstimator& estimator,const std::function<bool()>& stop={}){
        if(!estimator)throw std::invalid_argument("live runtime: no estimator");
        LivePassResult result;
        std::shared_ptr<const FixedPreviewPlan> base;
        bool asked=false;
        {
            std::lock_guard lock(mutex_);
            base=base_;
            asked=machine_.Activity()==LivePlacementActivity::requested;
            if(!base || !base->live){PublishStatusLocked();return result;}
        }
        // A position that waits, or P itself when its table was not baked (the session began, or a shot ended), is drawn before the estimate that
        // was asked for runs: a hand press after the session began then comes after P is on the screen, and the estimate that is asked for
        // again is overtaken by it (a press withdraws it). A bake that fails does not stop the estimate.
        if(asked && !(stop && stop())){
            bool unbaked=false;
            {
                std::lock_guard lock(mutex_);
                const auto from=current_?current_:base_;
                unbaked=from && from->live && !LivePlacementSameMapping(from->live->baked,machine_.Wanted());
            }
            if(unbaked)Rebake(result,stop);
        }
        std::optional<LiveJob> job;
        if(asked && frames.ready && frames.ready()){
            std::lock_guard lock(mutex_);
            job=machine_.BeginJob();
        }
        if(job){
            job->stop=stop;
            a0::m2::render::BgrImage a,b;
            bool got=false;
            try{
                // Each frame is the size of its side after the side's quarter turns (the plan's view is the stored order).
                const auto size_a=a0::m2::experimental::TurnedSize(base->view_width,base->view_height,base->turns.left);
                const auto size_b=a0::m2::experimental::TurnedSize(base->view_width,base->view_height,base->turns.right);
                got=frames.snapshot && frames.snapshot(a,b) && a.width==size_a.width && a.height==size_a.height &&
                    b.width==size_b.width && b.height==size_b.height;
            }catch(...){got=false;}
            if(!got){
                std::lock_guard lock(mutex_);
                machine_.Release(*job);   // nothing was estimated
            }else{
                result.job_ran=true;result.kind=job->kind;
                LiveEstimateOutcome outcome;
                // Whatever the estimator throws is an outcome that is not usable: the machine must get an answer for the job.
                try{outcome=estimator(*job,a,b);}
                catch(const std::exception& error){
                    outcome=LiveEstimateOutcome{};
                    outcome.reasons.emplace_back("estimator-exception");
                    outcome.detail=LiveLogSafeText(error.what());
                }catch(...){
                    outcome=LiveEstimateOutcome{};
                    outcome.reasons.emplace_back("estimator-exception");
                    outcome.detail="an exception of an unknown kind";
                }
                // A job that the estimator says was stopped, or that ends after the worker was stopped, did not estimate anything for this session: it is
                // asked for again (ADR-0046 decision 2: a stop keeps the request, and the next start continues it once), and its position is not checked.
                const bool interrupted=std::find(outcome.reasons.begin(),outcome.reasons.end(),std::string(kLiveEstimateStoppedReason))!=outcome.reasons.end() ||
                    (stop && stop());
                // The position of an estimate that decided one passes the same cheap check as a hand step before it is drawn; one that fails it is
                // not decided (P stays), as a position that the JPEG could not be made with would show on the screen what the JPEG cannot have.
                if(!interrupted && outcome.usable && config_.mapping_check)CheckEstimatedPosition(outcome);
                std::optional<std::string> line;
                std::optional<std::string> refused;
                {
                    std::lock_guard lock(mutex_);
                    if(interrupted){machine_.Release(*job);result.accept=LiveAcceptKind::discarded_stale;}
                    else{
                        const auto accepted=machine_.Accept(*job,outcome);
                        result.accept=accepted==LivePlacementMachine::AcceptKind::pending_draw?LiveAcceptKind::applied:
                            accepted==LivePlacementMachine::AcceptKind::not_decided?LiveAcceptKind::kept_previous:LiveAcceptKind::discarded_stale;
                        line=JobLineLocked(*job,result.accept,outcome);
                        // #445 (design 7, S1): an estimate the machine did not take says its codes and the source of the position that stays.
                        if(accepted==LivePlacementMachine::AcceptKind::not_decided)refused=LiveEstimateRefusedLine(outcome.reasons,machine_.Source());
                    }
                }
                if(line)Log(*line);   // with no lock held: a log that blocks must not stop Status() or CurrentPlan()
                if(refused)Log(*refused);
            }
        }
        if(!(stop && stop()))Rebake(result,stop);
        std::lock_guard lock(mutex_);
        PublishStatusLocked();
        return result;
    }

    // The worker: passes at a fixed period until stopped. `halted` is the window's own stop (checked every period, and by the
    // estimator between its steps). An exception of a pass, of any kind, is logged once per message and does not end the worker.
    void Work(const std::stop_token& stop,const std::function<bool()>& halted,const LiveFrameSource& frames,const LiveEstimator& estimator,
        std::chrono::milliseconds period){
        struct Running {
            std::atomic<int>& count;
            explicit Running(std::atomic<int>& value):count(value){++count;}
            ~Running(){--count;}
        } running(workers_running_);
        const std::function<bool()> stopped=[&stop,&halted]{return stop.stop_requested() || (halted && halted());};
        std::string last_error;
        const auto failed=[&](std::string message){
            if(last_error==message)return;
            last_error=std::move(message);
            Log("C live_registration pass_failure="+last_error);
        };
        while(!stopped()){
            try{(void)RunPass(frames,estimator,stopped);}
            catch(const std::exception& error){failed(LiveLogSafeText(error.what()));}
            catch(...){failed("an exception of an unknown kind");}
            std::this_thread::sleep_for(period);
        }
    }

private:
    using Plan=FixedPreviewPlan;
    // Never called with mutex_ held.
    void Log(const std::string& line) const {if(config_.log)config_.log(line);}

    [[nodiscard]] bool DrawnWithPlacementLocked(const std::shared_ptr<const Plan>& drawn) const {
        return drawn && drawn->live && LivePlacementSameMapping(drawn->live->baked,machine_.Placement());
    }
    // An estimate's position waits to be drawn while a hand press is checked: it is not baked or drawn until the press is answered.
    [[nodiscard]] bool EstimateHeldLocked() const {return hand_checks_running_>0 && machine_.PendingIsEstimate();}
    // Runs the caller's cheap check on an estimate that decided a position, with no lock held; what it finds (or what it throws) makes the
    // outcome not usable, with its reasons in front of the estimator's.
    void CheckEstimatedPosition(LiveEstimateOutcome& outcome) const {
        std::vector<std::string> failed;
        std::string thrown;
        try{failed=config_.mapping_check(a0::m2::experimental::RegisteredMapping{outcome.pose,outcome.surface,std::nullopt});}
        catch(const std::exception& error){failed={std::string(kLivePositionCheckFailedReason)};thrown=LiveLogSafeText(error.what());}
        catch(...){failed={std::string(kLivePositionCheckFailedReason)};thrown="an exception of an unknown kind";}
        if(failed.empty())return;
        outcome.usable=false;
        std::string joined;
        for(size_t i=0;i<failed.size();++i)joined+=(i?",":"")+failed[i];
        outcome.detail+=(outcome.detail.empty()?"":" ")+std::string("position_check=")+joined+(thrown.empty()?"":" position_check_detail="+thrown);
        outcome.reasons.insert(outcome.reasons.begin(),failed.begin(),failed.end());
    }
    // The line of a hand press: what it was, what it came to and, when it was refused, why (numbers and codes only). `event`: the name of the
    // line (a return to automatic writes the same fields under its own name).
    [[nodiscard]] static std::string HandStepLine(const a0::m2::experimental::HandCounts& delta,const LiveHandResult& result,std::string_view event="live_hand_step"){
        std::ostringstream line;line.imbue(std::locale::classic());
        line<<"C "<<event<<" result="<<LiveHandOutcomeCode(result.outcome)<<" delta_seam_dx_counts="<<delta.seam_dx<<" delta_seam_dy_counts="<<delta.seam_dy
            <<" delta_rotation_counts="<<delta.rotation<<" total_seam_dx_counts="<<result.total.seam_dx<<" total_seam_dy_counts="<<result.total.seam_dy
            <<" total_rotation_counts="<<result.total.rotation;
        if(result.outcome==LiveHandOutcome::accepted)
            line<<" returned_to_base="<<(result.returned_to_base?1:0)<<" condition_position="<<(result.became_condition_position?1:0)
                <<" withdrew_estimate="<<(result.withdrew_estimate?1:0);
        if(result.outcome==LiveHandOutcome::refused_envelope){
            line<<" exceeded=";
            for(size_t i=0;i<result.exceeded.size();++i)line<<(i?",":"")<<LiveLogSafeText(result.exceeded[i]);
        }
        if(result.outcome==LiveHandOutcome::refused_cover)line<<" seam_covered="<<(result.seam_covered?1:0)<<" output_covered="<<(result.output_covered?1:0);
        if(result.outcome==LiveHandOutcome::refused_error)line<<" detail="<<LiveLogSafeText(result.detail);
        line<<" quality_accepted=0";
        return line.str();
    }
    // The counts that take `entered` off, for the line of a return to automatic only (the machine refuses a sum it cannot negate; the line then
    // carries 0 for that count).
    [[nodiscard]] static a0::m2::experimental::HandCounts NegatedForLog(const a0::m2::experimental::HandCounts& entered){
        const auto negate=[](std::int32_t v){return v==std::numeric_limits<std::int32_t>::min()?std::int32_t{0}:static_cast<std::int32_t>(-v);};
        return a0::m2::experimental::HandCounts{negate(entered.seam_dx),negate(entered.seam_dy),negate(entered.rotation)};
    }
    // Whether a position corrected from the photos was taken (`answer`: the machine's word for it, asked before it was given), the serial of the
    // position the capture recorded it was given, the corrected position in the one form of LivePlacementFields (layer 2 is never in it) and the
    // condition the JPEG was made from.
    [[nodiscard]] static std::string CorrectionTakenLine(bool taken,LivePhotoCorrectionAnswer answer,const a0::m2::experimental::RegisteredMapping& mapping,
        const std::string& condition_sha256,const std::optional<std::uint64_t>& given_serial){
        std::ostringstream line;line.imbue(std::locale::classic());
        line<<"C live_photo_correction taken="<<(taken?1:0)<<" answer="<<LivePhotoCorrectionAnswerCode(answer)<<" given_serial=";
        if(given_serial)line<<*given_serial;else line<<"none";
        line<<' '<<LivePlacementFields(mapping)<<" condition_sha256="<<LiveLogSafeText(condition_sha256)<<" quality_accepted=0";
        return line.str();
    }
    // A position corrected from the photos that waited was dropped without being drawn: why (bake-failed, session-again, worker-start-failed,
    // condition-changed), the serial of what was wanted when it waited, and P's serial now (it stayed, unless the condition changed).
    [[nodiscard]] std::string CorrectionDroppedLineLocked(std::string_view reason,std::uint64_t wanted_serial) const {
        std::ostringstream line;line.imbue(std::locale::classic());
        line<<"C live_photo_correction_dropped reason="<<LiveLogSafeText(reason)<<" wanted_serial="<<wanted_serial<<" serial="<<machine_.Serial()
            <<" source="<<LivePlacementSourceCode(machine_.Source())<<" quality_accepted=0";
        return line.str();
    }
    [[nodiscard]] static std::string_view LiveCaptureAdmissionCode(LiveCaptureAdmission admission){
        switch(admission){
        case LiveCaptureAdmission::accepted:return "accepted";
        case LiveCaptureAdmission::not_configured:return "not-configured";
        case LiveCaptureAdmission::already_capturing:return "already-capturing";
        case LiveCaptureAdmission::not_drawn:return "not-drawn";
        }
        return {};
    }

    // Bakes camera B's table again whenever the mapping that is wanted (a position that waits to be drawn, else P) is not the one the plan in
    // use was baked for; there is no distance below which a bake is skipped, so what C draws is P itself. The bake runs with no lock held; the
    // result is taken only if the base plan is still the one it was made for and the wanted mapping is still the one that was baked (a shot or
    // a new condition may have changed it meanwhile). A position that waits becomes P when it has been drawn, and is dropped when it could not be.
    // An estimate's position is not baked, nor taken when its bake ends, while a hand press is checked (HandStep).
    void Rebake(LivePassResult& result,const std::function<bool()>& stop){
        std::shared_ptr<const Plan> from;
        std::uint64_t serial{},wanted_serial{};
        a0::m2::experimental::RegisteredMapping wanted;
        std::optional<std::string> line,placed;
        {
            std::lock_guard lock(mutex_);
            if(!base_ || !base_->live)return;
            serial=base_serial_;from=current_?current_:base_;
            wanted_serial=machine_.WantedSerial();wanted=machine_.Wanted();
            if(failed_wanted_serial_==wanted_serial)return;   // the same mapping failed already; wait for another
            if(EstimateHeldLocked())return;   // a hand press is checked: the estimate's position waits for its answer
            if(LivePlacementSameMapping(from->live->baked,wanted)){
                // Already drawn (P itself, or a position that came out the same as P).
                placed=CommitPendingLocked();
                bake_failed_=false;failed_wanted_serial_.reset();
                line=PlacementLineLocked(*from);
                if(!line && !placed)return;
            }
        }
        if(line || placed){
            if(placed)Log(*placed);
            if(line)Log(*line);
            return;
        }
        if(stop && stop())return;
        const auto started=std::chrono::steady_clock::now();
        auto baked=RebakePreviewB(*from,wanted);
        const auto milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
        std::ostringstream text;text.imbue(std::locale::classic());
        std::optional<std::string> placement_line,dropped_line,placed_line;
        {
            std::lock_guard lock(mutex_);
            // A table that was baked and is not taken is counted (rebakes_dropped).
            if(base_serial_!=serial){++rebakes_dropped_;return;}   // another base plan was published meanwhile; P is baked into it by the next pass
            if(machine_.WantedSerial()!=wanted_serial){++rebakes_dropped_;return;}   // the wanted mapping changed meanwhile; the next pass bakes it
            if(EstimateHeldLocked()){++rebakes_dropped_;return;}   // a hand press began to be checked meanwhile; the next pass bakes again if it is refused
            text<<"C live_rebake wanted_serial="<<wanted_serial<<" ms="<<milliseconds;
            if(baked.ok){
                current_=std::make_shared<const Plan>(std::move(baked.plan));
                placed_line=CommitPendingLocked();
                bake_failed_=false;failed_wanted_serial_.reset();
                ++rebakes_;result.rebaked=true;
                text<<" ok=1";
                placement_line=PlacementLineLocked(*current_);
            }else{
                ++rebake_failures_;result.rebake_failed=true;
                if(machine_.HasPending()){
                    const bool correction=machine_.PendingIsPhotoCorrection();
                    machine_.DrawFailed("bake-failed");
                    if(correction)dropped_line=CorrectionDroppedLineLocked("bake-failed",wanted_serial);
                }
                else{bake_failed_=true;failed_wanted_serial_=wanted_serial;}
                text<<" ok=0 detail="<<LiveLogSafeText(baked.detail);
            }
        }
        Log(text.str());
        if(placed_line)Log(*placed_line);
        if(placement_line)Log(*placement_line);
        if(dropped_line)Log(*dropped_line);
    }
    // The position that waits to be drawn became P (the machine's Committed). When it was an estimate's, the line that says why that estimate was
    // asked for and where P comes from (#467); nothing for a hand step's or a photo-corrected position. Called with the lock held; the caller logs.
    [[nodiscard]] std::optional<std::string> CommitPendingLocked(){
        if(!machine_.HasPending())return std::nullopt;
        const bool estimate=machine_.PendingIsEstimate();
        machine_.Committed();
        if(!estimate)return std::nullopt;
        const auto view=machine_.View();
        if(!view.outcome_ask)return std::nullopt;
        return LiveEstimatePlacedLine(*view.outcome_ask,view.source);
    }

    // The line of a job: what asked for it, what it came to, what the estimator measured (outcome.detail). Written for every job (there are
    // two a session at the most, so no line is dropped).
    [[nodiscard]] std::optional<std::string> JobLineLocked(const LiveJob& job,LiveAcceptKind accept,const LiveEstimateOutcome& outcome){
        std::ostringstream line;line.imbue(std::locale::classic());
        line<<"C live_registration job="<<LiveJobKindCode(job.kind);
        if(job.full_reason)line<<" reason="<<LiveFullReasonCode(*job.full_reason);
        line<<" accept="<<LiveAcceptKindCode(accept);
        if(accept!=LiveAcceptKind::applied && !outcome.reasons.empty()){
            line<<" failure=";
            for(size_t i=0;i<outcome.reasons.size();++i)line<<(i?",":"")<<outcome.reasons[i];
        }
        if(!outcome.detail.empty())line<<" detail="<<outcome.detail;
        line<<" quality_accepted=0";
        return line.str();
    }

    // P as the live C draws it, in the one form of LivePlacementFields (the capture's log writes the JPEG's position with the same function).
    // Written once for each P, after the plan in use was baked for it. nullopt when it has been written, or when the plan is not baked for P.
    [[nodiscard]] std::optional<std::string> PlacementLineLocked(const Plan& drawn){
        if(!LivePlacementSameMapping(drawn.live->baked,machine_.Placement()))return std::nullopt;
        if(logged_serial_==machine_.Serial())return std::nullopt;
        logged_serial_=machine_.Serial();
        std::ostringstream line;line.imbue(std::locale::classic());
        line<<"C live_placement serial="<<machine_.Serial()<<" source="<<LivePlacementSourceCode(machine_.Source())<<' '<<LivePlacementFields(machine_.Placement())
            <<" condition_sha256="<<machine_.ConditionSha256()<<" drawn=1 "
            <<(config_.rig_placement && a0::m2::experimental::IsValidPlacement(*config_.rig_placement)?LivePlacementCameraFields(*config_.rig_placement):
                LivePlacementCameraFields());
        const auto view=machine_.View();
        if(view.hand_entered && view.base_source)line<<" base_source="<<LivePlacementSourceCode(*view.base_source)<<' '<<LivePlacementManualFields(*view.hand_entered);
        line<<" quality_accepted=0";
        return line.str();
    }
    // What a shot did, once: P (it stays), the level, the record's difference at the seam between the estimate on the originals and P
    // (seam_difference_px, when the record has one) and layer 2 that C does not draw.
    [[nodiscard]] std::optional<std::string> CaptureLineLocked() const {
        const auto& note=machine_.Capture();
        if(!note)return std::nullopt;
        std::ostringstream line;line.imbue(std::locale::classic());
        line<<"C live_placement_after_capture serial="<<machine_.Serial()<<" level="<<note->level<<" before_source="<<LivePlacementSourceCode(note->before_source)
            <<' '<<LivePlacementFields(note->before,"before_")<<' '<<LivePlacementLayerTwoFields(note->layer_two_dropped,note->layer_two_max_px);
        if(note->difference_px)line<<" seam_difference_px="<<LivePlacementNumber(*note->difference_px);
        line<<" quality_accepted=0";
        return line.str();
    }

    void PublishStatusLocked(){
        LiveStatus next;
        next.live_enabled=config_.live_enabled;
        next.placement=machine_.View();
        const auto& view=next.placement;
        // B's direction is shown for a position that was measured or set by a shot; for the condition's position it is not measured.
        if(view.source!=LivePlacementSource::fixed_condition){
            if(orientation_serial_!=view.serial){
                orientation_b_=CameraOrientationOfBFromPose(profile_,view.mapping.pose,a0::m2::experimental::SideTurnsOr(config_.turns,config_.mount));
                orientation_serial_=view.serial;
            }
        }else{orientation_b_.reset();orientation_serial_.reset();}
        next.bake_failed=bake_failed_;
        next.state_text=LivePlacementStateText(view,bake_failed_,config_.photo_correction_offered);
        next.orientation=LiveOrientationTextsOf(orientation_a_,orientation_b_);
        next.orientation_line=LiveOrientationRowText(next.orientation);
        next.rebakes=rebakes_;next.rebake_failures=rebake_failures_;next.rebakes_dropped=rebakes_dropped_;
        status_=std::move(next);
    }

    mutable std::mutex mutex_;
    Config config_;
    a0::m2::render::DocumentRenderParameters profile_;
    LivePlacementMachine machine_;
    std::shared_ptr<const Plan> base_,current_;
    std::uint64_t base_serial_{};
    bool bake_failed_{false};
    std::optional<std::uint64_t> failed_wanted_serial_;
    std::optional<std::uint64_t> logged_serial_;
    std::optional<CameraOrientation> orientation_a_,orientation_b_;
    std::optional<std::uint64_t> orientation_serial_;
    LiveStatus status_;
    std::uint64_t rebakes_{},rebake_failures_{},rebakes_dropped_{};
    unsigned hand_checks_running_{};   // hand presses between PrepareHandStep and CommitHandStep
    std::atomic<int> workers_running_{0};
};

// ---- How a host connects the worker of a session (the same for every host) -------------------------------------------------------------
// The estimator that the worker of `runtime` runs its jobs with: the plan that it estimates on is the runtime's base plan (the fixed mapping of the
// frame size, which the host publishes; never the plan baked for P), `entrance` is the estimate itself (given by the host: this header holds no
// estimate) and `ranges` are what the condition says about the registration (LiveRegistrationRangesOf; without them the estimate answers "not
// connected"). Throws std::invalid_argument without a runtime or an entrance; a host makes it before its worker exists, so that what it throws is
// logged and C stays on the fixed mapping.
[[nodiscard]] inline LiveEstimator MakeRuntimeLiveEstimator(const std::shared_ptr<LiveRegistrationRuntime>& runtime,LiveEstimatorEntrance entrance,
    std::optional<LiveRegistrationRanges> ranges=std::nullopt){
    if(!runtime)throw std::invalid_argument("live estimator: no runtime");
    return MakeLiveEstimator([runtime]{return runtime->BasePlan();},runtime->Design(),std::move(entrance),std::move(ranges));
}
// The ranges of the registration of the condition that was read: the condition v3's, or none (a source without a condition v3).
[[nodiscard]] inline std::optional<LiveRegistrationRanges> LiveRegistrationRangesOfSource(const FixedPreviewSource& source){
    if(!source.loaded_v3)return std::nullopt;
    return LiveRegistrationRangesOf(source.loaded_v3->condition.registration);
}

// The priority that the worker of the live registration (Work: the estimate and the bake) runs at, beside the two camera threads and the loop of C.
// The one place that every host reads; the host sets it on the worker's thread itself (this header holds no thread priority of the system).
// as_started: the priority of the thread that started the worker, as the development preview has always run it. below_normal: one step lower, an
// assumption of the operator app's design for a four-core machine, where the estimate meets the transfers of two cameras; it is decided only after it is
// seen on the rig.
enum class LiveWorkerPriority {as_started,below_normal};
inline constexpr LiveWorkerPriority kLiveRegistrationWorkerPriority=LiveWorkerPriority::as_started;
}
