#pragma once
#include "a0/m2/experimental/content_registration.hpp"
#include "a0/phase0/experimental/live_registration_runtime.hpp"
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {
// The estimate of the live C: what the estimate was made with (LiveEstimateDetail), one job on the inputs (EstimateLiveRegistration)
// and the connection that the window and the tests give to MakeLiveEstimator (ConnectedLiveEstimatorEntrance). They were in
// live_registration_runtime.hpp, which keeps the types of the entrance (LiveEstimatorInputs, LiveEstimatorEntrance,
// LiveEstimatorNotConnected) and nothing that calls the estimator of content_registration.

// What the estimate was made with and what it measured, for one log line (numbers and codes only).
[[nodiscard]] inline std::string LiveEstimateDetail(const a0::m2::experimental::content_registration::GridRegistrationResult& result,
    const a0::m2::experimental::content_registration::RegistrationGeometry& geometry){
    const auto& r=result.registration;const auto& d=r.diagnostics;
    // The residual that V5 judges: across the baseline when a surface is estimated, the whole residual otherwise.
    const bool surface=r.surface.state!=a0::m2::experimental::SurfaceState::disabled;
    const auto& residual=surface?d.residual_across:d.residual;
    std::ostringstream s;s.imbue(std::locale::classic());
    s<<"estimate_state="<<a0::m2::experimental::content_registration::RegistrationStateCode(r.state)<<" seam="<<geometry.seam_column
        <<" omega_half="<<geometry.omega_half_width_px()<<" guard="<<geometry.guard_px<<" band_half="<<geometry.band_half_width_px
        <<" brightness_a="<<result.band_brightness_a<<" brightness_b="<<result.band_brightness_b<<" anchors="<<d.coarse_vote.unique_supporters
        <<" blocks="<<d.consistent_blocks<<" points="<<d.points<<" inliers="<<d.inliers<<" sigma_px="<<d.maximum_prediction_sigma_px
        <<" rms_px="<<residual.rms<<" p95_px="<<residual.p95<<" bias_px="<<(surface?d.maximum_bin_bias_across_px:d.maximum_bin_bias_px)
        <<" outer="<<d.outer_iterations<<" change_px="<<d.last_change_px<<" second_start="
        <<a0::m2::experimental::content_registration::SecondStartCode(d.second_start)<<" second_start_px="<<d.second_start_difference_px;
    // The estimate itself and the components that are outside the condition's range (value / limit, in mm, degrees or percent).
    if(r.has_estimate){
        s<<" est_rx_deg="<<r.pose.rx_deg<<" est_ry_deg="<<r.pose.ry_deg<<" est_rz_deg="<<r.pose.rz_deg<<" est_tx_mm="<<r.pose.tx_mm
            <<" est_ty_mm="<<r.pose.ty_mm<<" est_tz_percent="<<r.pose.tz_percent;
        if(r.surface.state==a0::m2::experimental::SurfaceState::estimated)
            s<<" est_h0_mm="<<r.surface.plane.h0_mm<<" est_slope_x="<<r.surface.plane.slope_x<<" est_slope_y="<<r.surface.plane.slope_y;
    }
    s<<" exceeded=";
    bool any=false;
    const auto list=[&](const std::vector<a0::m2::experimental::content_registration::ComponentCheck>& checks){
        for(const auto& c:checks)if(c.exceeded){
            s<<(any?",":"")<<LiveLogSafeText(a0::m2::experimental::content_registration::EnvelopeComponentCode(c.component))<<':'<<c.value<<'/'<<c.limit;
            any=true;
        }
    };
    list(r.components);list(r.surface_components);
    if(!any)s<<"none";
    return s.str();
}

// One job on the inputs. Never throws for what the frames show: an estimate that cannot be trusted is an outcome that is not
// usable, with the estimator's reasons; the machine then keeps the position it has and records them. A full estimate is usable when it is
// verified, or trusted but outside a range that the condition applies anyway (applyBeyondEnvelope); a follow-up when V1 and V3 pass (the
// runtime asks for full estimates only; the follow-up stays for the estimator's own tests).
[[nodiscard]] inline LiveEstimateOutcome EstimateLiveRegistration(const LiveEstimatorInputs& in,const LiveEstimatorDesign& design){
    namespace cr=a0::m2::experimental::content_registration;
    LiveEstimateOutcome outcome;
    const auto refuse=[&](std::string_view reason,std::string detail){
        outcome=LiveEstimateOutcome{};
        outcome.reasons.emplace_back(reason);outcome.detail=std::move(detail);
        return outcome;
    };
    if(!in.ranges)return refuse(kLiveEstimatorUnavailableReason,"the ranges of the condition did not reach the live estimate");
    if(!in.limits)return refuse(kLiveRegistrationDisabledReason,"the condition has no limits of the live view");
    if(!in.camera_a || !in.camera_b || !in.job || !in.camera_a_on_grid || !in.camera_b_on_grid || !in.model_b || !in.raster.dpi || !(in.grid.pitch_mm>0))
        return refuse(kLiveEstimateRefusedReason,"an input of the live estimate is missing");
    if(in.stop && in.stop())return refuse(kLiveEstimateStoppedReason,{});
    const auto& job=*in.job;
    try{
        cr::RegistrationGrid grid;
        grid.width=in.grid.width;grid.height=in.grid.height;
        grid.frame={in.grid.left_mm,in.grid.top_mm,in.grid.pitch_mm};
        grid.camera_a=in.camera_a_on_grid;
        grid.camera_b=[&in](const cr::PoseParameters& pose,const a0::m2::experimental::SurfacePlane& surface){
            return in.camera_b_on_grid(a0::m2::experimental::RegisteredMapping{pose,surface,std::nullopt});
        };
        grid.model_b=in.model_b;grid.centre_a=in.centre_a;grid.surface_origin_mm=in.surface_origin_mm;

        cr::GridRegistrationSettings settings;
        // One pixel of C is 1/s pixels of the capture's raster.
        const double scale=25.4/static_cast<double>(in.raster.dpi)/in.grid.pitch_mm;
        settings.estimator.geometry=cr::ScaleRegistrationGeometry(in.grid_seam_column,in.grid_mixing_width_px,in.ranges->omega_margin_px,
            in.ranges->guard_px,in.ranges->band_half_width_px,scale,design.grid.measurer.patch_px);
        settings.estimator.envelope=in.ranges->envelope;
        settings.estimator.surface_envelope=in.ranges->surface_envelope;
        settings.estimator.limits=*in.limits;
        settings.estimator.design=design.grid.estimator;
        settings.estimator.base_pose=job.base_pose;
        settings.measurer=design.grid.measurer;
        settings.minimum_band_brightness=design.grid.minimum_band_brightness;

        cr::GridRegistrationRequest request;
        if(job.kind==LiveJobKind::follow){request.job=cr::GridJob::follow;request.start_pose=job.start_pose;request.start_surface=job.start_surface;}
        cr::RegistrationControl control;
        control.stop=in.stop;
        const auto result=cr::EstimateRegistrationOnGrid(*in.camera_a,*in.camera_b,grid,settings,request,design.thread_count,control);
        const auto& r=result.registration;
        outcome.band_brightness=result.band_brightness_a;
        outcome.detail=LiveEstimateDetail(result,settings.estimator.geometry);
        if(result.stopped){outcome.reasons.emplace_back(kLiveEstimateStoppedReason);return outcome;}
        // Q21: the same function as the capture's estimate; the row of the live view says "the patterns disagreed" only from this code.
        outcome.reasons=cr::ReasonsWithPatternsNote(r,settings.estimator.limits);
        outcome.beyond_envelope=r.state==cr::RegistrationState::out_of_envelope;
        outcome.prediction_sigma_px=r.diagnostics.maximum_prediction_sigma_px;
        if(outcome.beyond_envelope)
            for(const auto& check:r.components)if(check.exceeded)outcome.exceeded.emplace_back(cr::EnvelopeComponentCode(check.component));
        if(outcome.beyond_envelope)
            for(const auto& check:r.surface_components)if(check.exceeded)outcome.exceeded.emplace_back(cr::EnvelopeComponentCode(check.component));
        const bool applied=r.state==cr::RegistrationState::verified || (outcome.beyond_envelope && in.ranges->apply_beyond_envelope);
        if(outcome.beyond_envelope && !applied)outcome.reasons.emplace_back(kLiveEstimateBeyondEnvelopeReason);
        if(r.has_estimate){
            outcome.pose=r.pose;
            // The estimated plane is kept as it is; the mapping applies it turned about the seam line. A plane that cannot be turned
            // throws here, inside the try: the estimate is refused.
            if(r.surface.state==a0::m2::experimental::SurfaceState::estimated){
                outcome.estimated_surface=r.surface.plane;
                outcome.surface=LiveAppliedSurfaceOf(in,r.surface.plane);
            }
        }
        if(job.kind==LiveJobKind::follow){outcome.change_px=result.change_px;outcome.inlier_fraction=result.inlier_fraction;}
        outcome.usable=applied && r.has_estimate;
        return outcome;
    }catch(const std::invalid_argument& error){
        return refuse(kLiveEstimateRefusedReason,LiveLogSafeText(error.what()));
    }
}

// The connection: the estimate of the live C with the draft design.
[[nodiscard]] inline LiveEstimatorEntrance ConnectedLiveEstimatorEntrance(){
    return [](const LiveEstimatorInputs& inputs){return EstimateLiveRegistration(inputs,kLiveEstimatorDesignDraft);};
}
}
