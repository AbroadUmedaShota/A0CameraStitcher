// The hand buttons of the live C and what the window does with them (#437 stage 2). Included by wpd_dual_preview_ui.hpp after the state it
// reads (merged, live_runtime, fixed_source), at file scope of the same unit; the pure parts (the counts of a press, the sentences) are in
// live_registration_display.hpp, the machine behind them is live_placement.hpp, and how a press is taken (the wait, the sum of the presses that come
// while a check runs, the check again, what is dropped and what it says) is live_hand_lane.hpp, which holds no window. This file keeps the buttons,
// the layout, the capture's own rows, and the names under which the window's smokes read the lane's state.
//
// Buttons: along the seam (left, right), across it (up, down), about the optical axis (counter-clockwise, clockwise) and a switch between the
// coarse step (12 px, 0.2 degrees) and the fine one (4 px, 0.05 degrees). They exist only for a condition v3 (a live runtime); then the four
// position buttons of the uncalibrated C stand aside and the button of the automatic estimate is "自動調整".
//
// The button of the automatic estimate is not accepted while a check runs, presses wait, or the position that a check of the window was given is not on the
// screen yet (AskLiveEstimate says so, and the sentence stays until the hand has stopped moving): what was pressed goes in first.
// A capture that is requested while a check runs does not wait for it: it takes the position that is drawn, and what waited is not in it (the machine
// refuses the check's result); the rows of the capture say how many presses that was. One camera's capture does not hold P: what waited is dropped and
// said in its rows the same way, and the check that runs goes on. What waited is also dropped, with a sentence and a log line
// (C ui_live_hand_presses_dropped), when Live stops, a session begins, or the position is not drawn in time.
inline constexpr int kHandButtonFirstId=320;   // 320 left, 321 right, 322 up, 323 down, 324 counter-clockwise, 325 clockwise, 326 the step switch,
                                               // 327 back to automatic
inline constexpr int kHandStepButtonId=kHandButtonFirstId+kPreviewHandStep;
inline constexpr int kHandReturnButtonId=kHandButtonFirstId+kPreviewHandReturnToAutomatic;
static_assert(kHandStepButtonId==326 && kHandReturnButtonId==327);
std::array<HWND,kPreviewHandButtonCount> hand_buttons{};
// The picture that the screen was drawn with.
std::shared_ptr<const FixedPreviewPlan> DrawnPlanSnapshot(){std::lock_guard lock(merged.mutex);return merged.drawn_plan;}
void NoteLiveStopLostPresses(unsigned presses);
// The hand steps (live_hand_lane.hpp) and the gate and the counters of the checks that they run. The names after them are the ones that the capture's
// rows and the smokes use for the lane's state.
LiveCoverGate cover_gate;
LiveHandCheckCounters hand_check_counters;
LiveHandHost MakeWindowHandHost(){
    LiveHandHost host;
    host.runtime=[]{return live_runtime;};
    host.drawn_plan=[]{return DrawnPlanSnapshot();};
    host.stopping=[]{return stopping.load();};
    host.closing=[]{return closing;};
    host.log=[](const std::string& line){Log(line);};
    host.redact=[](std::string_view text){return RedactPaths(text);};
    host.live_stop_lost=[](unsigned presses){NoteLiveStopLostPresses(presses);};
    return host;
}
LiveHandLane live_hand{MakeWindowHandHost()};
bool& hand_fine=live_hand.fine;                                             // the step switch: false is the coarse step
std::string& live_notice=live_hand.notice;                                  // what the last press or capture said that the state row keeps saying (UTF-8)
std::string& live_notice_after_hand=live_hand.notice_after_hand;
std::future<LiveHandResult>& hand_future=live_hand.future;                 // a check in flight
a0::m2::experimental::HandCounts& hand_queued=live_hand.queued;            // the sum of the presses that came while a check ran
unsigned& hand_queued_presses=live_hand.queued_presses;
bool& hand_run_waits=live_hand.run_waits;
bool& hand_undrawn=live_hand.undrawn;
bool& hand_capture_dropped=live_hand.capture_dropped;                       // a capture was requested while a check ran: its result is not reported
unsigned& capture_unentered_presses=live_hand.capture_unentered_presses;
bool& capture_unentered_one_camera=live_hand.capture_unentered_one_camera;
unsigned& live_stop_lost_presses=live_hand.stop_lost_presses;
std::vector<std::string>*& live_hand_log_tap=live_hand.log_tap;            // smokes only: the lines of the hand buttons are copied here as well
void LiveHandLog(const std::string& line){live_hand.Log(line);}
std::atomic<int>& hand_checks_running=hand_check_counters.running;
std::atomic<int>& hand_checks_peak=hand_check_counters.peak;
std::atomic<int>& hand_checks_total=hand_check_counters.total;
std::atomic<int>& cover_gate_inside=cover_gate.inside;
std::atomic<int>& cover_gate_peak=cover_gate.peak;
std::atomic<int>& cover_gate_entered=cover_gate.entered;
std::atomic<int>& cover_gate_waiting=cover_gate.waiting;
std::function<void()>& cover_gate_hold=cover_gate.hold;                    // smokes only: a check held inside the gate
// True from the request of a pair capture that the machine admitted until its result is in (the window ends it with the result, or with
// EndCapture when there is none).
bool live_capture_held=false;
std::optional<a0::m2::experimental::ConfirmedPosition> pending_confirmed;   // what the capture that waits for the Lives to stop is given
// Smokes only: a check of a hand step and a check of an estimate's position of their own (empty: the real ones), and the counters of the check that runs (how many at a time, at most, and how many in all).
LiveHandChecker live_hand_check_override;
LiveMappingChecker live_mapping_check_override;
// ---- The checks that the runtime is given (the same ones that a capture makes) ----------------------------------------------------------
// The checks are made by live_hand_lane.hpp and go through the window's one gate.
LiveHandChecker MakeWindowHandChecker(const a0::m2::experimental::LoadedFixedCompositeConditionV3& loaded,unsigned scan_threads=kLiveHandScanThreads){
    return MakeLiveHandChecker(loaded,cover_gate,scan_threads);
}
LiveMappingChecker MakeWindowMappingChecker(const a0::m2::experimental::LoadedFixedCompositeConditionV3& loaded,unsigned scan_threads=kLiveHandScanThreads){
    return MakeLiveMappingChecker(loaded,cover_gate,scan_threads);
}
// Counts how many checks run at once (the window never runs two) around whichever check the runtime was given.
LiveHandChecker CountedHandChecker(LiveHandChecker inner){return CountedLiveHandChecker(std::move(inner),hand_check_counters);}

// ---- What the window says of the position --------------------------------------------------------------------------------------------
// Whether the hand buttons are in the layout: a registered C (a runtime) has them. A layout check forces either way.
std::optional<bool> layout_force_hand;
bool HandControlsInLayout(){return layout_force_hand?*layout_force_hand:live_runtime!=nullptr;}
void RefreshHandLayout();   // lays the buttons out again after the runtime came or went (defined with the layout)
bool merge_buttons_hidden_for_hand=false;
void SetLiveNotice(const std::string& text,bool until_drawn=false){live_hand.SetNotice(text,until_drawn);}
bool LiveHandBusy(){return live_hand.Busy();}
// The live pixel in the JPEG's pixels (the grid's pitch over the raster's pitch), from the plan that C is drawn with; 0 when there is none.
double LivePixelInOutputPx(const std::shared_ptr<const FixedPreviewPlan>& plan){
    if(!plan || !plan->live || !plan->live->raster.dpi)return 0;
    return plan->grid.pitch_mm/(25.4/plan->live->raster.dpi);
}
// ---- The press ------------------------------------------------------------------------------------------------------------------------
// Presses that Live's stop dropped are said in the row of the stop (the state row is not drawn while Live is stopped): at once when the stop is complete,
// otherwise when the row of the stop is written (AdvanceCapture). During a capture they are said in the result row of the capture (PutCaptureUnenteredFirst).
void AppendStopLostPresses(unsigned presses){
    if(presses)capture_status+=L"\n"+WidenUtf8(LiveHandQueueLostText(presses,true));
}
void NoteLiveStopLostPresses(unsigned presses){
    if(!presses)return;
    if(preview_joined && !capture_future.valid() && !capture_pending)AppendStopLostPresses(presses);
    else live_stop_lost_presses+=presses;
}
// The mark of a position that a check of the window was given comes down once the screen is drawn with P and nothing waits to be drawn.
void UpdateHandUndrawnMark(){live_hand.UpdateUndrawnMark();}
// The refusal of the estimate button is said until the hand has stopped moving; then what the checks meanwhile would have said is said (often nothing).
void LiveEstimateRefusalEndsWhenStill(){live_hand.EstimateRefusalEndsWhenStill();}
void StartLiveHand(const a0::m2::experimental::HandCounts& delta,unsigned presses=1){live_hand.Start(live_runtime,delta,presses);}
// One press of a hand button (the UI thread). The check is never run here (LiveHandLane::Press).
void PressLiveHand(LiveHandButton button){(void)live_hand.Press(button);}
// The button "自動に戻す" (#437): P goes back to the position before the first hand press, bit for bit, once drawn (the runtime's ReturnToAutomatic; nothing
// is checked). It does not go through the hand lane: while a check of a hand press runs or presses wait, it is not pressed through and the sentence of
// the estimate button says why (what was pressed goes in first). One line says what it came to; the state row says the answer when it was refused.
void PressReturnToAutomatic(){
    if(!live_runtime){Log("C ui_live_return_to_automatic result=no-session quality_accepted=0");return;}
    if(LiveHandBusy() || hand_queued_presses){
        LiveHandLog("C ui_live_return_to_automatic result=hand-busy presses_waiting="+std::to_string(hand_queued_presses)+" quality_accepted=0");
        if(live_notice!=LiveEstimateRefusedByHandText())SetLiveNotice(LiveEstimateRefusedByHandText());
        return;
    }
    const auto before=live_runtime->Status();
    const auto result=live_runtime->ReturnToAutomatic(DrawnPlanSnapshot(),!stopping && !closing);
    LiveHandLog(std::string("C ui_live_return_to_automatic result=")+std::string(LiveHandOutcomeCode(result.outcome))+" quality_accepted=0");
    const bool returning=before.placement.hand_wanted && before.placement.hand_wanted->IsZero();
    const bool photo_waiting=before.placement.photo_corrected_wanted.has_value();
    SetLiveNotice(LiveReturnToAutomaticText(result,photo_waiting,returning,before.bake_failed),
        result.outcome==LiveHandOutcome::accepted || (result.outcome==LiveHandOutcome::refused_not_drawn && !before.bake_failed));
}
// The result of the check that ran (the UI thread, from the timer and before the capture's own steps).
void AdvanceLiveHand(){live_hand.Advance();}
// A session begins or the window closes: the check that is running is waited for, and then what waited is dropped. Returns how many presses were
// dropped without a check refusing them.
unsigned DrainLiveHand(){return live_hand.Drain();}

// ---- The capture ----------------------------------------------------------------------------------------------------------------------
// The report's word for where a position came from: the same code as the live log's (a code that the report does not know is a mistake of the build).
a0::m2::experimental::ConfirmedPositionSource ConfirmedSourceOf(LivePlacementSource source){
    const auto parsed=a0::m2::experimental::ParseConfirmedPositionSource(LivePlacementSourceCode(source));
    if(!parsed)throw std::logic_error("a position source that the report does not know");
    return *parsed;
}
a0::m2::experimental::ConfirmedPosition ConfirmedPositionOfGrant(const LivePlacementGrant& grant){
    namespace m2x=a0::m2::experimental;
    m2x::ConfirmedPosition position;
    position.mapping=grant.mapping;
    position.source=ConfirmedSourceOf(grant.source);
    position.serial=grant.serial;
    position.condition_sha256=grant.condition_sha256;
    if(grant.base_source)position.base_source=ConfirmedSourceOf(*grant.base_source);
    position.manual_entered=grant.hand_entered;
    return position;
}
// The capture is over (with no JPEG that applies, or the shot never started): the position is free again.
void EndLiveCaptureHold(){
    if(!live_capture_held)return;
    live_capture_held=false;pending_confirmed.reset();
    if(live_runtime)live_runtime->EndCapture();
}
// A pair capture is asked for (RequestCapture(2), under merged.mutex): the position that is drawn is taken, and what waited to be drawn is dropped.
// False when the screen is not drawn with the position yet: nothing was changed and the sentence says what to do.
bool BeginLiveCapture(const std::shared_ptr<const FixedPreviewPlan>& drawn){
    if(!live_runtime)return true;
    const bool hand_waited=live_runtime->Status().placement.hand_wanted.has_value();   // a press was accepted and waits to be drawn
    const auto begin=live_runtime->BeginCapture(drawn);
    if(begin.admission!=LiveCaptureAdmission::accepted){
        const bool bake_failed=live_runtime->Status().bake_failed;
        const auto text=LiveCaptureRefusalText(begin.admission,bake_failed);
        capture_status=WidenUtf8(text);SetLiveNotice(text,begin.admission==LiveCaptureAdmission::not_drawn && !bake_failed);
        return false;
    }
    // The position is made before the mark is set: when it cannot be made, the machine's capture is ended and no mark is left behind.
    std::optional<a0::m2::experimental::ConfirmedPosition> position;
    try{position=ConfirmedPositionOfGrant(*begin.grant);}
    catch(...){live_runtime->EndCapture();throw;}
    live_capture_held=true;
    pending_confirmed=std::move(position);
    live_hand.OnPairCaptureTaken(begin.dropped_pending,hand_waited);   // what waited is dropped and said in the rows of the capture
    return true;
}
// One camera's capture is asked for (RequestCapture(0|1)): it does not hold P, so the check that runs goes on and its press is entered, but the presses that
// wait (and a run that waits to be drawn) are not checked while Live is stopped: they are dropped now and counted for the rows of the capture, as for a pair.
void DropWaitingHandPressesForOneCamera(){live_hand.DropWaitingForOneCamera();}

// ---- The buttons ----------------------------------------------------------------------------------------------------------------------
const wchar_t* HandReturnLabel(){return L"自動に戻す";}
// The label of a hand button that is not the step switch: the six directions, and "back to automatic".
const wchar_t* HandButtonLabel(int index){
    static const wchar_t* labels[]{L"← Bを左へ",L"Bを右へ →",L"↑ Bを上へ",L"Bを下へ ↓",L"↺ 反時計回り",L"時計回り ↻"};
    if(index==kPreviewHandReturnToAutomatic)return HandReturnLabel();
    return labels[index];
}
const wchar_t* HandStepLabel(bool fine){return fine?L"刻み: 細かい（4 px・0.05°）":L"刻み: 粗い（12 px・0.2°）";}
void CreateHandButtons(HWND window,HINSTANCE instance){
    for(int i=0;i<kPreviewHandButtonCount;++i){
        const wchar_t* text=i==kPreviewHandStep?HandStepLabel(hand_fine):HandButtonLabel(i);
        hand_buttons[i]=CreateWindowExW(0,L"BUTTON",text,WS_CHILD|WS_TABSTOP|BS_PUSHBUTTON,0,0,0,0,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(kHandButtonFirstId+i)),instance,nullptr);
        if(!hand_buttons[i])throw std::runtime_error("create hand button failed");
        EnableWindow(hand_buttons[i],FALSE);
    }
}
// A hand button was clicked. False when the command is not one of theirs.
bool HandleLiveHandCommand(int id,int notify,HWND from){
    if(id<kHandButtonFirstId || id>=kHandButtonFirstId+kPreviewHandButtonCount || notify!=BN_CLICKED || from!=hand_buttons[id-kHandButtonFirstId])return false;
    const int index=id-kHandButtonFirstId;
    if(index==kPreviewHandStep){
        hand_fine=!hand_fine;SetWindowTextW(hand_buttons[index],HandStepLabel(hand_fine));
        Log(std::string("C ui_live_hand_step_size=")+(hand_fine?"fine":"coarse"));
        return true;
    }
    if(index==kPreviewHandReturnToAutomatic){PressReturnToAutomatic();return true;}
    PressLiveHand(static_cast<LiveHandButton>(index));   // the six direction buttons only
    return true;
}
// Whether the hand buttons can be pressed now: a registered C is drawn and Live runs. (A capture or a stop disables them; a press that gets
// through anyway is refused by the machine, with its sentence.)
bool HandControlsUsable(){
    if(!live_runtime || stopping || closing)return false;
#if defined(A0_ENABLE_WPD_RECALIBRATION)
    if(RecalibrationHoldsLive())return false;
#endif
    std::lock_guard lock(merged.mutex);
    return merged.decided && merged.mode==PreviewCMode::fixed_composite && merged.fixed_plan.live!=nullptr;
}
// The timer: which buttons can be pressed, which are shown (a condition v3 has them and the four position buttons of the uncalibrated C stand aside).
void UpdateHandControls(){
    const bool usable=HandControlsUsable();
    for(int i=0;i<kPreviewHandButtonCount;++i)if(hand_buttons[i])EnableWindow(hand_buttons[i],usable);
}
