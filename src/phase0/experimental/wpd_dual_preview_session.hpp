// What the buttons of the development preview's session do, and when each may be pressed, without a window. Included by
// wpd_dual_preview_ui.hpp at file scope of the same unit, after the state these functions read (the cameras, the merged view, the stop
// flags) and after the checks that depend on a build option (CanFocus, CanRestartPreview, CanReadSettings, ...), which stay where they are.
//
// A host that has a window reads the state of its buttons from the Current* functions and calls the Press* functions from its window
// procedure. The host keeps what belongs to a window: which button was clicked (the identifier, the notification and the handle are
// matched there), the check mark of the seam box, drawing, and every replacement the smokes make. The restart of the Live sessions is
// the host's: PressLiveSession is given it as an argument, because how the identities are read again and how the sessions start is the
// host's business, and so is the choice between the real restart and a replacement.
//
// Nothing here sends a command to a camera. The press of a button changes the state that the workers read, or starts a stop; the
// workers do the rest.
//
// This file names no window, no drawing call and no environment variable, and none of the host's test replacements.

// The words on the buttons that depend on the state.
inline constexpr const wchar_t* kSessionButtonRestartLabel=L"ライブ再開";
inline constexpr const wchar_t* kSessionButtonStoppingLabel=L"停止・切断中…";
inline constexpr const wchar_t* kSessionButtonStopLabel=L"ライブ停止";
inline constexpr const wchar_t* kReviewButtonLiveLabel=L"ライブCに戻す";
inline constexpr const wchar_t* kReviewButtonResultLabel=L"撮影結果を見る";

// The button of the session (stop Live, or start it again): a stop when both Live sessions run, a restart when both are stopped and closed.
// `restart` is the host's way to read the registered identities again and start both Live sessions (the lease stays); it is called after the
// settings table was discarded, and what it throws is answered here.
void PressLiveSession(const std::function<void()>& restart){
    if(SettingsReadBusy()){Log("ui_live_restart_refused=1 settings_read_in_progress=1");return;}
    if(CanRestartPreview()){
        try{
            // Re-resolve registered identities only after old workers
            // and both sessions have closed; keep the same lease.
            DiscardSettingsView(); // The table describes the stopped state; it does not survive a restart.
            restart();
            ++manual_preview_restarts;manual_restart_waiting=true;
            capture_status=L"ライブビューを再開しています。撮影・AFの自動実行はありません。";
            Log("manual_preview_restart=1 fresh_channels=1 previous_sessions_closed=1");
        }catch(const std::exception& error){
            all_sessions_passed=false;capture_status=L"ライブビューを再開できませんでした。本体・接続状態を確認してください。";
            Log(std::string("manual_preview_restart_failed: ")+error.what());
            // Thread-start exceptions can drop a shutdown barrier.
            // Never reuse that barrier after a host startup failure.
            if(!preview_joined){
                closing=true;stopping=true;
                if(!camera_workers[0].joinable() && !camera_workers[1].joinable() && !merge_worker.joinable())preview_joined=true;
            }
        }
    }else if(!preview_joined && CanFocus(*cameras[0]) && CanFocus(*cameras[1])){
        stopping=true;++manual_preview_stops;capture_status=L"両台のライブビューを停止・切断しています…";
        Log("manual_preview_stop=1 capture_requests=0");
    }
}
// A button of the position of C: 300 and 301 (overlap), 302 and 303 (vertical), 304 (the estimate). Done under the lock of the merged view,
// which the estimate (AskLiveEstimate) is asked under too.
void PressMergeButton(int id){
    std::lock_guard lock(merged.mutex);
    if(stopping || !merged.source_width)return;
    review_visible=false;
    // A fixed composite condition decides C's position (#401): no request moves it, and nothing is estimated.
    if(FixedConditionPresent()){
        if(id==304 && AskLiveEstimate(merged.drawn_plan)){merged.position_refusal.clear();Log("C ui_auto_alignment=1 live_registered=1");return;} // #437: one estimate for the registered C
        merged.position_refusal=FixedPreviewPositionRefusal();
        Log("C ui_position_request_ignored=1 id="+std::to_string(id)+" fixed_composite_condition=1");return;
    }
    if(id==304){
        if(!merged.auto_busy){merged.auto_requested=true;merged.auto_busy=true;merged.alignment_status=L"自動位置の候補を計算中…";++merged.revision;}
        Log("C ui_auto_alignment=1");return;
    }
    if(merged.auto_requested){merged.auto_requested=false;merged.auto_busy=false;}
    if(id==300)merged.overlap_pixels=std::max((merged.source_width+9)/10,merged.overlap_pixels-1);
    if(id==301)merged.overlap_pixels=std::min(merged.source_width*9/10,merged.overlap_pixels+1);
    if(id==302)merged.vertical_pixels=std::max(-100,merged.vertical_pixels-1);
    if(id==303)merged.vertical_pixels=std::min(100,merged.vertical_pixels+1);
    merged.alignment_status=L"手動調整（要目視確認）";++merged.revision;merged.pixels={};
    Log("C ui_manual_adjustment="+std::to_string(id-300)+" overlap_px="+std::to_string(merged.overlap_pixels)+" vertical_px="+std::to_string(merged.vertical_pixels));
}
// The button that shows the saved result in place of the live C, and back. False (nothing changed) when there is no result to show.
bool PressReviewToggle(){
    if(review_pixels.bytes.empty())return false;
    review_visible=!review_visible;return true;
}
// The seam line over C: display only, nothing about the composite changes. `shown` is the state of the check mark, which the host reads.
void SetSeamLineShown(bool shown){
    {std::lock_guard lock(merged.mutex);merged.show_seam=shown;}
    Log(std::string("C ui_seam_line=")+(shown?"1":"0"));
}

// Which buttons may be pressed now. The host asks once per tick, in the groups below and in this order, between the checks that only a build
// option has (the order of the evaluation is the one the window always had: a group may read what the check before it changed).
// The focus buttons of each camera, and the shot buttons (A, B and the pair): a shot needs both cameras ready.
struct CameraButtonStates {std::array<bool,2> focus{};bool shot{};};
CameraButtonStates CurrentCameraButtons(){
    CameraButtonStates state;
    for(int i=0;i<2;++i)state.focus[i]=CanFocus(*cameras[i]);
    state.shot=CanFocus(*cameras[0]) && CanFocus(*cameras[1]);
    return state;
}
// The button of the result (and its label), the button that opens the saved result, and the button that reads the settings.
struct ResultButtonStates {bool review{};const wchar_t* review_label{};bool inspect{};bool settings{};};
ResultButtonStates CurrentResultButtons(){
    ResultButtonStates state;
    state.review=!review_pixels.bytes.empty();
    state.review_label=review_visible?kReviewButtonLiveLabel:kReviewButtonResultLabel;
    state.inspect=!review_path.empty();
    state.settings=CanReadSettings() && !PanelHoldsLive();
    return state;
}
// The button of the session and its label.
struct SessionButtonState {bool enabled{};const wchar_t* label{};};
SessionButtonState CurrentSessionButton(){
    SessionButtonState state;
    state.enabled=CanRestartPreview() || (!preview_joined && CanFocus(*cameras[0]) && CanFocus(*cameras[1]));
    state.label=preview_joined?kSessionButtonRestartLabel:stopping?kSessionButtonStoppingLabel:kSessionButtonStopLabel;
    return state;
}
// The five buttons of the position of C and the seam box, read under the lock of the merged view.
struct MergeButtonStates {std::array<bool,5> position{};bool seam{};};
MergeButtonStates CurrentMergeButtons(){
    MergeButtonStates state;
    std::lock_guard lock(merged.mutex);
    for(int i=0;i<5;++i)state.position[i]=!stopping && merged.source_width>0 && (i!=4 || !merged.auto_busy);
    state.seam=!stopping && merged.decided && merged.mode==PreviewCMode::fixed_composite;
    return state;
}
