#pragma once
// The hand steps of the development preview as they were in its window code before they moved into live_hand_lane.hpp: the same statements, the
// same order, the same state, with the window's globals (the runtime, the plan that is drawn, the flags of stopping and closing, the log and the clock)
// read from a `Screen` that the test owns. This is the reference that the lane is compared with; nothing here is called by a product.
#include "a0/phase0/experimental/live_hand_lane.hpp"
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <vector>

namespace a0::phase0::experimental::reference {

// What the window's globals were: the screen of one run.
struct Screen {
    std::shared_ptr<LiveRegistrationRuntime> runtime;
    std::shared_ptr<const FixedPreviewPlan> drawn;
    bool stopping=false,closing=false;
    std::vector<std::string> lines;
    unsigned stop_lost_total=0;
    std::chrono::steady_clock::time_point time{std::chrono::steady_clock::time_point{}+std::chrono::hours(1)};
    std::chrono::steady_clock::time_point Now() const {return time;}
    void Log(const std::string& line){lines.push_back(line);}
    void StopLost(unsigned presses){stop_lost_total+=presses;}
    std::string Redact(std::string_view text) const {return std::string(text);}
};

struct OldWindowHand {
    using Clock=std::chrono::steady_clock;
    explicit OldWindowHand(Screen& screen_):screen(screen_){}
    Screen& screen;
    bool hand_fine=false;
    std::string live_notice;
    bool live_notice_until_drawn=false;
    std::string live_notice_after_hand;
    std::future<LiveHandResult> hand_future;
    std::shared_ptr<LiveRegistrationRuntime> hand_runtime;
    a0::m2::experimental::HandCounts hand_queued;
    unsigned hand_queued_presses{};
    a0::m2::experimental::HandCounts hand_last_delta;
    unsigned hand_last_presses{};
    bool hand_run_waits=false;
    Clock::time_point hand_run_waits_since{};
    bool hand_undrawn=false;
    bool hand_began_drawn=false;
    std::uint64_t hand_began_serial=0;
    unsigned capture_unentered_presses=0;
    bool capture_unentered_one_camera=false;
    unsigned live_stop_lost_presses=0;
    unsigned hand_stale_retries{};
    bool hand_capture_dropped=false;
    static constexpr std::chrono::seconds kHandRunWaitLimit{5};
    static constexpr unsigned kHandStaleRetries=3;
    void LiveHandLog(const std::string& line){screen.Log(line);}

    void SetLiveNotice(const std::string& text,bool until_drawn=false){live_notice=text;live_notice_until_drawn=until_drawn && !text.empty();live_notice_after_hand.clear();}
    bool LiveHandBusy(){return hand_future.valid() || hand_run_waits;}
    void LogLiveHandPressesDropped(const char* reason,unsigned presses){
        if(!presses)return;
        LiveHandLog(std::string("C ui_live_hand_presses_dropped reason=")+reason+" presses="+std::to_string(presses)+" quality_accepted=0");
    }
    // The mark of a position that a check of the window was given comes down once the screen is drawn with P and nothing waits to be drawn.
    void UpdateHandUndrawnMark(){
        if(!hand_undrawn)return;
        if(!screen.runtime){hand_undrawn=false;return;}
        if(!screen.runtime->Status().placement.hand_wanted && screen.runtime->DrawnWithPlacement(screen.drawn))hand_undrawn=false;
    }
    // The hand has stopped moving: no check runs, nothing waits, no accepted position waits to be drawn, and the screen is drawn with P (or the bake of P failed,
    // and the screen will not be).
    bool LiveHandStill(){
        if(LiveHandBusy() || hand_queued_presses)return false;
        if(!screen.runtime)return true;
        const auto status=screen.runtime->Status();
        if(status.bake_failed)return true;
        return !status.placement.hand_wanted && screen.runtime->DrawnWithPlacement(screen.drawn);
    }
    // The refusal of the estimate button is said until the hand has stopped moving; then what the checks meanwhile would have said is said (often nothing).
    void LiveEstimateRefusalEndsWhenStill(){
        if(live_notice!=LiveEstimateRefusedByHandText() || !LiveHandStill())return;
        const auto after=live_notice_after_hand;
        SetLiveNotice(after);
    }
    // The notice of a press that found an estimate running goes once no estimate is asked for or running (#467).
    void LiveEstimateBusyEndsWhenIdle(){
        if(live_notice!=LiveEstimateRefusedText(LiveAskResult::busy))return;
        if(!screen.runtime || screen.runtime->Status().placement.activity==LivePlacementActivity::idle)SetLiveNotice({});
    }
    // What an accepted check (or a run that adds up to nothing) says: in place of the notice, or, while the refusal of the estimate button is shown, after it.
    void SayAfterHandStep(const std::string& text){
        if(live_notice==LiveEstimateRefusedByHandText())live_notice_after_hand=text;
        else SetLiveNotice(text);
    }
    void StartLiveHand(const a0::m2::experimental::HandCounts& delta,unsigned presses=1){
        hand_runtime=screen.runtime;hand_last_delta=delta;hand_last_presses=presses;
        const auto drawn=screen.drawn;
        hand_began_drawn=hand_runtime->DrawnWithPlacement(drawn);hand_began_serial=hand_runtime->Status().placement.serial;
        const bool running=!screen.stopping && !screen.closing;
        hand_future=std::async(std::launch::async,[this,runtime=hand_runtime,delta,drawn,running]{
            try{return runtime->HandStep(delta,drawn,running);}
            catch(const std::exception& error){
                LiveHandResult failed;failed.outcome=LiveHandOutcome::refused_error;failed.detail=error.what();
                screen.Log(std::string("C live_hand_step result=error detail=")+LiveLogSafeText(screen.Redact(error.what()))+" quality_accepted=0");
                return failed;
            }
        });
    }
    // One press of a hand button (the UI thread). The check is never run here. RouteLiveHandPress says whether it starts a check now or waits with the
    // others: it waits while a check runs or a run waits, and while the position that a check of the window was given is not on the screen yet (a press
    // that came then used to be refused as "not drawn" and was lost).
    void PressLiveHand(LiveHandButton button){
        namespace m2x=a0::m2::experimental;
        if(!screen.runtime){screen.Log("C ui_live_hand refused=no-session");return;}
        const auto delta=LiveHandCountsOf(button,hand_fine);
        UpdateHandUndrawnMark();
        const auto status=screen.runtime->Status();
        LiveHandPressContext context;
        context.busy=LiveHandBusy();
        context.hand_wanted=status.placement.hand_wanted.has_value();
        context.drawn=screen.runtime->DrawnWithPlacement(screen.drawn);
        context.hand_undrawn=hand_undrawn;
        context.bake_failed=status.bake_failed;
        context.capturing=status.placement.capturing;
        context.live_running=!screen.stopping && !screen.closing;
        const auto route=RouteLiveHandPress(context);
        static constexpr const char* names[]{"left","right","up","down","turn-counter-clockwise","turn-clockwise"};
        std::ostringstream line;line.imbue(std::locale::classic());
        line<<"C ui_live_hand button="<<names[static_cast<int>(button)]<<" step="<<(hand_fine?"fine":"coarse")<<" delta_seam_dx_counts="<<delta.seam_dx<<" delta_seam_dy_counts="<<delta.seam_dy
            <<" delta_rotation_counts="<<delta.rotation<<" check_running="<<(context.busy?1:0)<<" awaiting_draw="<<((context.hand_wanted || (!context.drawn && context.hand_undrawn))?1:0)
            <<" route="<<LiveHandPressRouteCode(route);
        if(route==LiveHandPressRoute::refuse_capturing){
            // A capture holds P while a check still runs: the press cannot start and would only be dropped later, so it is refused now, with its sentence.
            LiveHandResult refused;refused.outcome=LiveHandOutcome::refused_capturing;
            SetLiveNotice(LiveHandRefusalText(refused));
            line<<" queued=refused-capturing quality_accepted=0";LiveHandLog(line.str());
            return;
        }
        if(route==LiveHandPressRoute::queue){
            // The press waits with the others (their sum is checked once: when this check ends, or when the screen is drawn with P).
            try{
                hand_queued=m2x::AddHandCounts(hand_queued,delta);++hand_queued_presses;line<<" queued="<<hand_queued_presses;
                if(!hand_future.valid() && !hand_run_waits){hand_run_waits=true;hand_run_waits_since=screen.Now();}   // started by AdvanceLiveHand, once drawn
            }catch(const std::out_of_range&){
                line<<" queued=refused-range";
                LiveHandResult refused;refused.outcome=LiveHandOutcome::refused_range;
                SetLiveNotice(LiveHandRefusalText(refused));
            }
            line<<" quality_accepted=0";LiveHandLog(line.str());
            return;
        }
        line<<" queued=0 quality_accepted=0";LiveHandLog(line.str());
        SetLiveNotice({});
        StartLiveHand(delta);
    }
    // The sum of the presses that waited is checked as one run (or, when it is 0, not checked): one line for both, in the same shape.
    void LogLiveHandQueueRun(unsigned presses,const a0::m2::experimental::HandCounts& sum){
        std::ostringstream run;run.imbue(std::locale::classic());
        run<<"C ui_live_hand_queue_run presses="<<presses<<" delta_seam_dx_counts="<<sum.seam_dx<<" delta_seam_dy_counts="<<sum.seam_dy<<" delta_rotation_counts="<<sum.rotation
            <<" sum_is_zero="<<(sum.IsZero()?1:0)<<" quality_accepted=0";
        LiveHandLog(run.str());
    }
    // The result of the check that ran (the UI thread, from the timer and before the capture's own steps). An accepted press with a sum that waited
    // starts the next check; a refused one takes the waiting sum with it.
    void AdvanceLiveHand(){
        // A notice that the screen was not drawn with the position goes once it is.
        if(live_notice_until_drawn && screen.runtime && screen.runtime->DrawnWithPlacement(screen.drawn))SetLiveNotice({});
        UpdateHandUndrawnMark();
        LiveEstimateRefusalEndsWhenStill();
        LiveEstimateBusyEndsWhenIdle();
        // A run that waits starts when the position that the run before it accepted has been drawn (nothing waits to be drawn any more).
        if(!hand_future.valid() && hand_run_waits){
            if(!screen.runtime || screen.closing || screen.stopping || screen.runtime->Status().placement.capturing){
                // the position of the run before will not be drawn now (Live stopped, a capture holds it): what waited is not checked
                if(hand_queued_presses){
                    const bool live_stopped=!screen.runtime || screen.closing || screen.stopping;
                    SetLiveNotice(LiveHandQueueLostText(hand_queued_presses,live_stopped));
                    LogLiveHandPressesDropped(live_stopped?"live-stopped":"capture",hand_queued_presses);
                    if(live_stopped)screen.StopLost(hand_queued_presses);
                }
                hand_run_waits=false;hand_queued={};hand_queued_presses=0;hand_capture_dropped=false;hand_stale_retries=0;return;
            }
            // Drawn: the machine has taken the position (nothing waits) and the picture on the screen was drawn with its table (the check of the next run is
            // made against that picture).
            const auto status=screen.runtime->Status();
            if(!status.placement.hand_wanted && screen.runtime->DrawnWithPlacement(screen.drawn)){
                const auto next=hand_queued;const unsigned presses=hand_queued_presses;
                hand_queued={};hand_queued_presses=0;hand_run_waits=false;
                if(presses)LogLiveHandQueueRun(presses,next);
                if(!next.IsZero())StartLiveHand(next,presses);
                else if(presses)SayAfterHandStep({});   // the presses add up to nothing (left and right): no check runs, and what said that they waited goes
            }else if(screen.Now()-hand_run_waits_since>kHandRunWaitLimit){
                // the position is not drawn in time (a bake that fails): what waited is not checked, and the sentence says what to do
                LiveHandResult not_drawn;not_drawn.outcome=LiveHandOutcome::refused_not_drawn;
                auto text=LiveHandRefusalText(not_drawn,false,status.bake_failed);
                if(hand_queued_presses)text+="。"+LiveHandQueueLostText(hand_queued_presses);
                SetLiveNotice(text,!status.bake_failed);
                LogLiveHandPressesDropped("not-drawn-in-time",hand_queued_presses);
                hand_run_waits=false;hand_queued={};hand_queued_presses=0;hand_stale_retries=0;
            }
            return;
        }
        if(!hand_future.valid() || hand_future.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
        LiveHandResult result;
        try{result=hand_future.get();}
        catch(const std::exception& error){result.outcome=LiveHandOutcome::refused_error;result.detail=error.what();}
        const auto runtime=std::move(hand_runtime);hand_runtime.reset();
        bool beyond=false,bake_failed=false;
        if(runtime){const auto status=runtime->Status();beyond=status.placement.beyond_envelope;bake_failed=status.bake_failed;}
        const unsigned waiting=hand_queued_presses;
        const bool dropped_by_capture=hand_capture_dropped;hand_capture_dropped=false;
        if(result.outcome==LiveHandOutcome::accepted){
            if(!dropped_by_capture)SayAfterHandStep(result.withdrew_estimate?LiveHandWithdrewEstimateText():result.became_condition_position?LiveHandBecameConditionText():std::string());
            hand_stale_retries=0;
            if(!dropped_by_capture)hand_undrawn=true;   // the position of this check is on its way to the screen: a press that comes before it is drawn waits
            if(waiting && !hand_queued.IsZero() && runtime==screen.runtime && !screen.closing && !dropped_by_capture){hand_run_waits=true;hand_run_waits_since=screen.Now();}   // started by the next call, once drawn
            else{
                if(waiting && hand_queued.IsZero() && !dropped_by_capture)LogLiveHandQueueRun(waiting,hand_queued);   // what waited adds up to nothing: no check for it
                hand_queued={};hand_queued_presses=0;
            }
            return;
        }
        // Overtaken while it was checked (P or the hand position that waits changed meanwhile, or the table was laid again under the picture that the check
        // began with): its amount is not lost, it is checked again with what waits, once the screen is drawn with P. A check that began against a picture that was
        // not drawn with P, or with another P than now, is refused with its sentence instead (LiveHandCheckIsEnteredAgain).
        LiveHandRetryContext retry;
        retry.outcome=result.outcome;retry.bake_failed=bake_failed;retry.began_drawn=hand_began_drawn;retry.serial_at_begin=hand_began_serial;
        retry.serial_now=runtime?runtime->Status().placement.serial:0;
        const bool overtaken=LiveHandCheckIsEnteredAgain(retry);
        if(overtaken && !dropped_by_capture && runtime==screen.runtime && !screen.closing && hand_stale_retries<kHandStaleRetries){
            try{
                hand_queued=a0::m2::experimental::AddHandCounts(hand_queued,hand_last_delta);hand_queued_presses+=hand_last_presses;
                ++hand_stale_retries;hand_run_waits=true;hand_run_waits_since=screen.Now();
                LiveHandLog(std::string("C ui_live_hand_overtaken result=")+std::string(LiveHandOutcomeCode(result.outcome))+" presses="+std::to_string(hand_queued_presses)+" retry="+std::to_string(hand_stale_retries)+" quality_accepted=0");
                return;
            }
            catch(const std::out_of_range&){}
        }
        hand_stale_retries=0;
        // The presses that this check held beyond the first, and the ones that waited behind it, go with it.
        const unsigned run_extra=hand_last_presses>1?hand_last_presses-1:0;
        if(!dropped_by_capture){
            const auto text=LiveHandRefusalWithQueueText(LiveHandRefusalText(result,beyond,bake_failed),waiting+run_extra);
            SetLiveNotice(text,result.outcome==LiveHandOutcome::refused_not_drawn && !bake_failed);
            if(run_extra || waiting)LogLiveHandPressesDropped(std::string(LiveHandOutcomeCode(result.outcome)).c_str(),hand_last_presses+waiting);
        }
        hand_queued={};hand_queued_presses=0;
    }
    // A session begins or the window closes: the check that is running is waited for (it holds no lock, and the runtime that it ran on is the one
    // whose machine the next session carries over), and then what waited is dropped. The result of the check is taken first: a check that comes back
    // stale or not drawn puts its amount back among the ones that wait, and that must be dropped with the others, not carried into the next session.
    // Returns how many presses were dropped without a check refusing them.
    unsigned DrainLiveHand(){
        if(hand_future.valid()){hand_future.wait();AdvanceLiveHand();}
        const unsigned dropped=hand_queued_presses;
        LogLiveHandPressesDropped("session-begin",dropped);
        hand_queued={};hand_queued_presses=0;hand_run_waits=false;
        hand_capture_dropped=false;hand_stale_retries=0;   // nothing of a press is carried into the next session
        hand_undrawn=false;live_stop_lost_presses=0;
        return dropped;
    }
    // The hand part of BeginLiveCapture, after the machine admitted the capture.
    void OnPairCaptureTaken(bool dropped_pending,bool hand_waited){
        hand_undrawn=false;live_stop_lost_presses=0;capture_unentered_presses=0;capture_unentered_one_camera=false;
        if(LiveHandBusy() || hand_queued_presses || (dropped_pending && hand_waited)){
            // Only a check that still runs has a result to come; a run that waited to be drawn, or a press that waited, is simply dropped. The capture is taken
            // with the position that is drawn, and these presses are not in it: how many, is said in the rows of the capture (they outlive the state row, which
            // is not drawn while Live is stopped).
            hand_capture_dropped=hand_future.valid();
            // the check that runs holds hand_last_presses presses; so does a position that was accepted and waits to be drawn (at least the one press)
            const unsigned held=(hand_future.valid() || hand_waited)?std::max(hand_last_presses,1u):0;
            capture_unentered_presses=hand_queued_presses+held;
            LogLiveHandPressesDropped("capture",capture_unentered_presses);
            hand_queued={};hand_queued_presses=0;hand_run_waits=false;hand_stale_retries=0;
            SetLiveNotice(LiveHandDroppedByCaptureText());
        }else SetLiveNotice({});
    }
    void DropWaitingHandPressesForOneCamera(){
        capture_unentered_presses=hand_queued_presses;capture_unentered_one_camera=true;live_stop_lost_presses=0;
        if(!hand_queued_presses)return;
        LogLiveHandPressesDropped("capture",hand_queued_presses);
        hand_queued={};hand_queued_presses=0;hand_run_waits=false;hand_stale_retries=0;
    }
    // The button "back to automatic" as the window had it before it called the lane: the same statements over the screen of the test.
    void PressReturnToAutomatic(){
        if(!screen.runtime){screen.Log("C ui_live_return_to_automatic result=no-session quality_accepted=0");return;}
        if(LiveHandBusy() || hand_queued_presses){
            LiveHandLog("C ui_live_return_to_automatic result=hand-busy presses_waiting="+std::to_string(hand_queued_presses)+" quality_accepted=0");
            if(live_notice!=LiveEstimateRefusedByHandText())SetLiveNotice(LiveEstimateRefusedByHandText());
            return;
        }
        const auto before=screen.runtime->Status();
        const auto result=screen.runtime->ReturnToAutomatic(screen.drawn,!screen.stopping && !screen.closing);
        LiveHandLog(std::string("C ui_live_return_to_automatic result=")+std::string(LiveHandOutcomeCode(result.outcome))+" quality_accepted=0");
        const bool returning=before.placement.hand_wanted && before.placement.hand_wanted->IsZero();
        const bool photo_waiting=before.placement.photo_corrected_wanted.has_value();
        SetLiveNotice(LiveReturnToAutomaticText(result,photo_waiting,returning,before.bake_failed),
            result.outcome==LiveHandOutcome::accepted || (result.outcome==LiveHandOutcome::refused_not_drawn && !before.bake_failed));
    }
    // The button "自動調整" as the window had it before it called the lane (AskLiveEstimate at 4475cefd): the same statements over the screen of the test.
    bool AskLiveEstimate(const std::shared_ptr<const FixedPreviewPlan>& drawn){
        if(!screen.runtime || !screen.runtime->Enabled())return false;
        {
            const auto status=screen.runtime->Status();
            if(status.placement.photo_corrected_wanted){
                LiveHandLog("C ui_live_estimate_requested=1 result=photo-correction-drawing quality_accepted=0");
                SetLiveNotice(LiveEstimateRefusedByPhotoCorrectionText(),true);
                return true;
            }
            const bool awaiting_draw=(status.placement.hand_wanted.has_value() || (hand_undrawn && !screen.runtime->DrawnWithPlacement(drawn))) && !status.bake_failed;
            if((LiveHandBusy() || hand_queued_presses || awaiting_draw) && !status.placement.capturing){
                LiveHandLog("C ui_live_estimate_requested=1 result=hand-busy presses_waiting="+std::to_string(hand_queued_presses)+" awaiting_draw="+(awaiting_draw?"1":"0")+" quality_accepted=0");
                if(live_notice!=LiveEstimateRefusedByHandText())SetLiveNotice(LiveEstimateRefusedByHandText());
                return true;
            }
        }
        const auto result=screen.runtime->RequestEstimate(LiveEstimateAsk::button);
        LiveHandLog(std::string("C ui_live_estimate_requested=1 result=")+(result==LiveAskResult::accepted?"accepted":result==LiveAskResult::capturing?"capturing":"busy")+" quality_accepted=0");
        SetLiveNotice(LiveEstimateRefusedText(result));   // #467: a press that finds an estimate running says so (the notice goes once the estimate is over)
        if(result==LiveAskResult::accepted)hand_undrawn=false;
        return true;
    }
};

}
