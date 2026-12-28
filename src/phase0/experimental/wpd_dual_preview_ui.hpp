// Private Win32 host for the development preview. Included after Camera.
std::array<std::unique_ptr<Camera>,2> cameras;
std::array<std::jthread,2> camera_workers;
std::jthread merge_worker;
std::array<std::wstring,2> registered_ids;
Clock::time_point run_start;
int run_seconds=60;
bool closing=false,preview_joined=false,all_sessions_passed=true;
std::array<std::array<HWND,3>,2> focus_buttons{};
std::array<HWND,2> capture_buttons{};
std::array<HWND,5> merge_buttons{};
HWND pair_button{},review_button{},inspect_button{},session_button{},seam_button{},settings_button{};
// Read-only camera settings (#416 stage A). The table is touched on the UI thread only. The read runs in
// settings_future (A is read and closed, then B). settings_stop belongs to one read: it is only ever set,
// never cleared, and nothing else uses it. settings_close_failed: a body could not be closed after a read,
// so neither another read nor a Live restart is offered. The backend and the restart override are replaced
// only by --settings-ui-smoke, which runs without a camera.
struct SettingsView {std::vector<D810ComparisonRow> rows;std::wstring status;};
std::optional<SettingsView> settings_view;
std::future<SettingsReadOutcome> settings_future;
std::shared_ptr<std::atomic<bool>> settings_stop;
bool settings_close_failed=false;
unsigned settings_reads_started{};
SettingsBackend settings_backend=RealSettingsBackend;
std::function<void()> preview_restart_override;
bool focus_smoke=false,capture_smoke=false,merge_smoke=false,pair_smoke=false,level_smoke=false;
bool restart_smoke=false,capture_restart_blocked=false;
bool manual_restart_waiting=false;
unsigned restart_smoke_next{},manual_preview_stops{},manual_preview_restarts{};
bool pair_cycle_smoke=false;
bool camera_end_restart_smoke=false;
PreviewEndRestartProbe camera_end_probe;
bool af_prepare_smoke=false;unsigned af_prepare_next{};
PairCycleProbe pair_cycle_probe;
std::vector<std::filesystem::path> pair_cycle_reports;
size_t smoke_next{},capture_smoke_next{},merge_smoke_next{};
unsigned pair_smoke_next{},pair_reviews{},review_painted{};
unsigned captures_saved{},preview_sessions{};
std::optional<int> capture_once_alias,capture_pending;
// MatTiltSource (mat_tilt_board.hpp): one original of a pair capture whose tilt against the mat is measured after the shot (#440).
// composite_skip: the originals were saved but no composite was made (#400); the text is shown on screen and in the evidence record.
// preflight_status: when the preflight stopped the pair, what each body answered and what to do (#430); late_object_status: a body
// read an image notice it did not import before it closed. Both empty keep the screen's earlier text.
struct CaptureUiOutcome {StillCaptureOutcome capture;std::optional<a0::m2::experimental::StillReviewResult> review;bool preflight_refused{};
    std::wstring preflight_status,late_object_status;
    std::optional<a0::m2::experimental::FixedCompositeSkip> composite_skip;std::string composite_detail;std::array<std::filesystem::path,2> originals;
    // Both originals are saved and the composite step threw. composite_cleanup is what became of a JPEG without a report.
    std::optional<CompositeFailureReason> composite_failure;ReportlessCleanup composite_cleanup{};
    // The composite and its report are both saved and the 180-second window closed before the writer returned. The composite is kept;
    // the row says the window was passed.
    bool deadline_passed{};
    // The composite and its report are both saved, and the report could not be read back (it is there but does not read, or holds no
    // registration record). The composite is shown as made and not confirmed: its record is not used (review->fixed_composite_registration
    // is empty), so the live C is not given its position.
    bool report_unverified{};
    // Set once both originals are saved (#440): what the tilt against the mat is measured from, after the composite step.
    std::vector<MatTiltSource> mat_tilt_sources;
    // Both camera files passed canonical publication and reread. The camera transaction itself may still have failed or ended late.
    bool pair_originals_published{},camera_deadline_passed{};
    // The composite was made while the calibration in force was unchecked (unchecked, line not met, or no record found): the shared sentence
    // (recalibration_text.hpp, UTF-8), which the status row shows under the composite. Empty: the calibration was checked, had no mark, or
    // the build does not read the mark.
    std::string composed_on_unchecked;
    // The row of the calibration's flow under a composite that the flow made without calibrating (a drawing pair that only the deadline or a hold
    // stopped): the shared sentence (recalibration_text.hpp, UTF-8), as the camera program's row `calibration`. Empty for every other capture.
    std::string calibration_note;
    std::wstring hold_status;};
// The state of the mark of the calibration in force, fixed on the UI thread when a composite is about to be made and handed to the worker that
// makes it. `row` is the shared sentence for a composite on an unchecked calibration, or none; `state_code` is the spelling of the state that the
// camera program's answers use. A call that is given none (every smoke before the mark, and a build that does not read it) adds nothing.
struct ComposeMark {std::string state_code;std::optional<std::string> row;};
std::future<CaptureUiOutcome> capture_future;
using ReviewGeometry=a0::m2::experimental::PreviewReviewGeometry;
ReviewGeometry pending_geometry;
// The condition (the file's SHA-256) that C was drawn with when the pair capture was asked for (RequestCapture, UI thread): the condition that the
// window had loaded, which is the selection of the shot (empty when no condition v3 was in force). A calibration's pair keeps it for the composite
// that a decision makes of it; it does not depend on whether a position was drawn.
std::string pending_condition_sha256;
#if defined(A0_ENABLE_WPD_LIVE_FRAME_RECORD)
// #309 stage 1a: the last Live View frame of each body, taken when the pair capture was pressed (RequestCapture) and handed to the capture's
// worker (StartCaptureWorker), which writes it after the originals are saved. Measurement data only; nothing in the window reads it back.
// Touched on the UI thread only; absent when no frame pair could be taken.
std::optional<LiveFramePairSnapshot> pending_live_frames;
#endif
// Fixed before any worker starts; C and the saved Merge use the same frame.
a0::m2::experimental::MountOrientation mount_orientation{};
// Read once at startup (#365). Absent: values are recorded, nothing is corrected.
std::optional<a0::m2::experimental::StillMergePolicy> merge_policy;
Clock::time_point capture_deadline;
Pixels review_pixels;bool review_visible=false,review_calibrated=false;
std::filesystem::path review_path;
std::wstring capture_status=L"撮影すると両Liveを停止 → 選択カメラを撮影・PC保存 → 両Liveを再開";
struct MergeView {
    std::mutex mutex;
    Pixels pixels;
    Clock::time_point source_a{},source_b{};
    std::uint64_t frames{},painted{},paint_sequence{},revision{},rendered_revision{};
    unsigned overlap_pixels{},source_width{},source_height{};int vertical_pixels{};
    bool auto_requested{},auto_busy{};
    // How C is drawn (#401). decided: the merge worker has chosen for the current frame size.
    // fixed_plan is the plan in use (fixed_composite) or the reason C is not drawn (unavailable).
    bool decided{};PreviewCMode mode{PreviewCMode::uncalibrated};FixedPreviewPlan fixed_plan;
    // The plan that the picture in `pixels` was drawn with (set with them): what a pair capture and a hand step test the position against (#437).
    // fixed_plan is the plan chosen for the next picture and can be ahead of it by a pass.
    std::shared_ptr<const FixedPreviewPlan> drawn_plan;
    bool show_seam=true;std::uint32_t seam_column{}; // seam_column: in the pixels of `pixels`, set with them
    double ratio_minimum{1},ratio_maximum{1};
    std::wstring position_refusal;
    std::wstring error,alignment_status=L"自動位置合わせで候補を作成 → 手動で微調整（要目視確認）";
} merged;
// The fixed composite condition beside the settings (#401). Written only by LoadFixedSource, on the UI
// thread while no merge worker exists; the merge worker and the UI only read it.
FixedPreviewSource fixed_source;
bool FixedConditionPresent(){return fixed_source.Present();}
// The placement of the two cameras (#463), read at every session start beside the condition and only read: the window writes no record of it and sends no
// press of it. Written only by LoadFixedSource on the UI thread; Paint and the heading words only read it. Empty: the placement is today's (CAM-A left).
std::optional<a0::phase0::experimental::WindowRigRead> window_rig;
// The name of a camera in a heading: the alias and the side it is shown at (registered_index 0 is CAM-A, 1 is CAM-B).
std::wstring CameraHeadingText(std::size_t registered_index){
    return a0::phase0::experimental::WidenUtf8(a0::phase0::experimental::WindowCameraHeading(window_rig?window_rig->placement:a0::m2::experimental::RigPlacement{},registered_index));
}
// How C is drawn for the condition of the session (#464 M-12, wpd_window_rig_read.hpp): the placement and the counts the Agent takes for a
// condition v3 that the reader drew, the counts of mount_orientation otherwise. Read on the UI thread while no merge worker exists (the merge
// loop takes its own copy at its start), and in Paint and the capture's request, which only read what LoadFixedSource left.
// Never throws (Paint calls it): a drawing that cannot be made is the mount orientation's with camera A at the left, as the window had it before.
a0::phase0::experimental::WindowDrawing WindowDrawingNow(){
    try{
        return a0::phase0::experimental::WindowDrawingOf(fixed_source,window_rig,mount_orientation);
    }catch(...){
        a0::phase0::experimental::WindowDrawing drawing;
        drawing.arrangement.turns=a0::m2::experimental::SideTurnsOfMount(mount_orientation);
        drawing.mount=mount_orientation;
        return drawing;
    }
}
// The SHA-256 of the condition file that was read (the condition of the settings folder, not the one made in memory for a placement); empty without one.
std::string ConditionFileSha256(){
    if(window_rig && window_rig->condition.Read())return window_rig->condition.sha256;
    return fixed_source.loaded_v3?fixed_source.loaded_v3->file_sha256:std::string{};
}
// The one place the window calls the boundary reader of the placement. The window gives no reader of the record and no maker of a provisional
// condition yet: the root of the settings folder that the record is read under is made by the Agent's calibration alone (the store's one maker,
// whose callers are not increased here), so the placement read is the one that the condition itself says. The headings follow it. The merge loop
// draws C as the Agent's lane does (#464 H-2, M-12): the frames in the order of the placement of the condition read for the session, turned by
// that condition's counts (AgentCondition::turns), and that placement given to LiveCompositeChoice::Refresh (WindowDrawingOf,
// wpd_window_rig_read.hpp); the estimate reads the same pair (SnapshotLivePair). A condition that puts CAM-B at the left is drawn with CAM-B's
// frame at the left, and a camera turned by 90 or 270 degrees is drawn turned so. A mount orientation that says other counts does not stop
// C: the condition is drawn and LoadFixedSource says so in one line. A line is logged here only when the placement is not the condition's own,
// no composite can be made for it, or the record could not be read; today's placement logs nothing new.
void ReadWindowPlacement(const std::filesystem::path& folder){
    window_rig.reset();
    window_rig=a0::phase0::experimental::ReadWindowRig(folder,[](const std::vector<unsigned char>& bytes){return a0::phase0::Sha256Hex(bytes);},{});
    const auto& agent=window_rig->condition;
    if(!window_rig->Provisional() && agent.rig.refusal.empty() && !agent.rig.RecordUnreadable())return;
    std::ostringstream line;line.imbue(std::locale::classic());
    line<<"C rig_layout code="<<a0::phase0::experimental::AgentConditionLogCode(agent.code)<<" provisional="<<(window_rig->Provisional()?1:0)
        <<" record_state="<<static_cast<int>(agent.rig.record_state)<<" record_number="<<agent.rig.record_number;
    if(!agent.rig.refusal.empty())line<<" refusal="<<agent.rig.refusal;
    Log(line.str());
}
#if defined(A0_ENABLE_WPD_RECALIBRATION)
// The recalibration button (#434, wpd_recalibration_ui.hpp, included below). Only --recalibration-ui-smoke replaces the settings folder
// (a temporary one); every other run reads the folder beside the identity map.
std::optional<std::filesystem::path> recalibration_settings_override;
bool RecalibrationHoldsLive();                 // a calibration holds the place of Live: CanFocus, CanRestartPreview, CanReadSettings
void RecalibrationRefreshUncheckedMark();        // the mark of the calibration in force, read where the condition is read (recalibration_mark_reader.hpp)
std::wstring RecalibrationTitleNote();           // the words of the mark for the title (the shared chip), or none
std::wstring RecalibrationMarkStatusPrefix();    // the words of the mark for the state row (the shared chip and row), or none
bool RecalibrationUncheckedInForce();
bool DrawRecalibrationScreen(HDC dc,const RECT& client);
void LayoutRecalibrationButtons(const RECT& rect);
#endif
// The caption of the window and the label of the pair button say what the Live view read (#432), not what the first build of the window
// knew. preview_window is set by the window that shows them; the camera-free smokes have none (or a window of their own).
HWND preview_window{};
void ApplyCalibrationTexts(){
    std::wstring note;
#if defined(A0_ENABLE_WPD_RECALIBRATION)
    RecalibrationRefreshUncheckedMark();
    note=RecalibrationTitleNote();
#endif
    if(preview_window && !closing)SetWindowTextW(preview_window,PreviewWindowTitle(fixed_source,note).c_str());
    if(pair_button)SetWindowTextW(pair_button,PairButtonLabel(fixed_source));
    // The button of the estimate is "自動調整" with a condition v3 (the live C is placed by it and by the hand buttons); the uncalibrated C keeps its name.
    if(merge_buttons[4])SetWindowTextW(merge_buttons[4],fixed_source.loaded_v3?L"自動調整":L"自動位置合わせ");
}
// The live registration of C for a condition v3 (#417 LC). live_runtime is replaced only by PrepareLiveRuntime (or the smoke), on the
// UI thread while no merge worker exists; the merge worker, its helper thread and Paint only call the runtime's own thread-safe members.
// live_estimator_override and live_design_override are replaced only by --live-c-ui-smoke, which runs without a camera.
std::shared_ptr<LiveRegistrationRuntime> live_runtime;
LiveEstimator live_estimator_override;
std::optional<LiveTrackerDesign> live_design_override;
// The position that the live C is drawn with (#437), carried from one session to the next: the runtime of a session starts from it and the
// next session takes it back (PrepareLiveRuntime). Only the UI thread, while no merge worker exists, touches it.
LivePlacementMachine live_placement_carry;
#include "live_placement_controls_ui.hpp" // #437 stage 2: the hand buttons, the checks that the runtime is given, the capture's position
// Read again at every preview session start, so a condition made between sessions is used.
void LoadFixedSource(){
    try{
        auto file=WpdPhase0Folder()/a0::m2::experimental::kFixedCompositeConditionName;
#if defined(A0_ENABLE_WPD_RECALIBRATION)
        if(recalibration_settings_override)file=*recalibration_settings_override/a0::m2::experimental::kFixedCompositeConditionName;
#endif
        fixed_source=LoadFixedPreviewSource(file,[](const std::vector<unsigned char>& bytes){return a0::phase0::Sha256Hex(bytes);});
        // #463: the placement of the two cameras is read once here, with the same reader as the Agent. When it is not the condition's own, the live view
        // is drawn with the condition made in memory for it (never written); a placement that no composite can be made for leaves the condition as read.
        // The capture below still composes with the condition file, so what it saves is the file's.
        ReadWindowPlacement(file.parent_path());
        if(window_rig && window_rig->Provisional() && fixed_source.loaded_v3)fixed_source.loaded_v3=window_rig->condition.source.loaded_v3;
    }catch(const std::exception& error){
        fixed_source={};fixed_source.reason=a0::m2::experimental::FixedCompositeSkip::condition_invalid;fixed_source.detail=error.what();
        window_rig.reset();
    }
    std::ostringstream line;line.imbue(std::locale::classic());
    line<<"C fixed_composite_condition="<<(fixed_source.loaded || fixed_source.loaded_v2 || fixed_source.loaded_v3?"present":fixed_source.reason==a0::m2::experimental::FixedCompositeSkip::condition_absent?"absent":"invalid");
    if(fixed_source.loaded){const auto& c=fixed_source.loaded->condition;
        line<<" version=1 sha256="<<fixed_source.loaded->file_sha256<<" seam_column="<<c.seam.column<<" seam_origin="<<a0::m2::experimental::FixedSeamOriginName(c.seam.origin)
            <<" orientation="<<a0::m2::experimental::MountOrientationName(c.orientation)<<" approval=unapproved";}
    if(fixed_source.loaded_v2){const auto& c=fixed_source.loaded_v2->condition;const auto& p=fixed_source.loaded_v2->profile;
        line<<" version=2 sha256="<<fixed_source.loaded_v2->file_sha256<<" profile_sha256="<<p.profile_file_sha256<<" profile_fingerprint_sha256="<<p.profile_fingerprint_sha256
            <<" raster="<<c.raster.width_pixels<<"x"<<c.raster.height_pixels<<"@"<<c.raster.dpi<<"dpi seam_column="<<c.seam.column<<" seam_origin="<<a0::m2::experimental::FixedSeamOriginName(c.seam.origin)
            <<" orientation="<<a0::m2::experimental::MountOrientationName(c.orientation)<<" approval=unapproved";}
    else if(fixed_source.loaded_v3){const auto& c=fixed_source.loaded_v3->condition;const auto& p=fixed_source.loaded_v3->profile;
        line<<" version=3 sha256="<<fixed_source.loaded_v3->file_sha256<<" profile_sha256="<<p.profile_file_sha256<<" profile_fingerprint_sha256="<<p.profile_fingerprint_sha256
            <<" raster="<<c.raster.width_pixels<<"x"<<c.raster.height_pixels<<"@"<<c.raster.dpi<<"dpi seam_column="<<c.seam.column<<" seam_origin="<<a0::m2::experimental::FixedSeamOriginName(c.seam.origin)
            <<" orientation="<<a0::m2::experimental::MountOrientationName(c.orientation)<<" revision="<<c.revision.sequence<<" registration_live="<<(c.registration.live?1:0)<<" approval=unapproved";}
    else if(!fixed_source.loaded && fixed_source.reason!=a0::m2::experimental::FixedCompositeSkip::condition_absent)line<<" reason="<<a0::m2::experimental::FixedCompositeSkipCode(fixed_source.reason);
    Log(line.str());
    // #464 M-12: the mount orientation says counts other than the condition's. C is drawn with the condition's (the operator app's), and the
    // one line says so; nothing is refused for it. With a mount orientation that agrees nothing more is logged.
    try{
        const auto drawing=WindowDrawingNow();
        if(drawing.mount_differs)Log(a0::phase0::experimental::WindowMountDiffersLine(drawing,mount_orientation));
    }catch(...){}
    ApplyCalibrationTexts(); // every session start reads the condition again; so does the caption
}
// The live registration of C (#417 LC, #437): a runtime for a condition v3, made at every preview session start (the condition is read
// again there). The position that C is drawn with is carried over from the session before. The first session of the window asks for one
// estimate, and so does a session whose condition file differs from the one before; every other session (a restart of Live by hand, the
// one after a shot) asks for nothing and draws with the position it was left with, except that the session right after a shot whose JPEG
// was remade with a position corrected from the photos draws that position first (the machine carries it into this one session; P, its
// source and its serial change once it is drawn, and no pair capture is admitted before). Without a v3 condition there is no runtime, and
// C is drawn as before. A setup failure leaves no runtime: C is drawn with the fixed mapping and says so.
void PrepareLiveRuntime(){
    // A check of a hand step that is still running commits to the machine that the next session carries over, so it is waited for. What a press or a
    // capture of the session before said is not about this one (the capture's result is on its own row), but presses that were dropped here are said.
    const unsigned dropped_at_begin=DrainLiveHand();
    SetLiveNotice(dropped_at_begin?LiveHandQueueLostText(dropped_at_begin):std::string());
    if(live_runtime)live_placement_carry=live_runtime->PlacementMachine();
    live_runtime.reset();
    struct LayoutRefresh {~LayoutRefresh(){RefreshHandLayout();}} layout_refresh; // the hand buttons come and go with the runtime
    if(!fixed_source.loaded_v3)return;
    // #464 H-2, M-12: a condition that puts CAM-B at the left, or turns a camera by 90 or 270 degrees, is drawn by this window as by the Agent
    // (the frames in the order of its placement, the estimate on the same pair), so its runtime is made like every other. The mount orientation,
    // the counts and the placement given are the ones C is drawn with (WindowDrawingOf), as the Agent's session gives its own: with today's
    // placement and a mount orientation that agrees they are the mount orientation, both its counts and camera A at the left, so the
    // runtime's lines are the ones it always wrote.
    const auto& loaded=*fixed_source.loaded_v3;
    try{
        const auto drawing=WindowDrawingNow();
        // The configuration is made by live_hand_lane.hpp (LiveRuntimeConfigFor), the one place that the operator app's camera agent makes it as well: a
        // condition that has a live estimate is never given an estimate that goes unchecked (a missing check throws there).
        LiveRuntimeSetup setup;
        setup.design=live_design_override;
        setup.mount=drawing.mount;
        setup.turns=drawing.arrangement.turns;
        setup.rig_placement=drawing.arrangement.placement;
        // A condition made in memory for a placement that is not the condition's own is nobody's kept position (#471), as in the Agent's session.
        setup.provisional=window_rig && window_rig->Provisional();
        setup.placement=live_placement_carry;
        setup.hand_check=CountedHandChecker(live_hand_check_override?live_hand_check_override:MakeWindowHandChecker(loaded));
        setup.mapping_check=live_mapping_check_override?live_mapping_check_override:MakeWindowMappingChecker(loaded);
        setup.log=[](const std::string& line){Log(line);};
        const auto config=LiveRuntimeConfigFor(loaded,std::move(setup));
        const char* reason=!live_placement_carry.Configured()?"start":live_placement_carry.ConditionSha256()!=loaded.file_sha256?"condition-changed":"resumed";
        auto runtime=std::make_shared<LiveRegistrationRuntime>(config,loaded.profile.parameters);
        live_placement_carry=runtime->PlacementMachine();
        live_runtime=std::move(runtime);
        const auto view=live_placement_carry.View();
        std::ostringstream line;line.imbue(std::locale::classic());
        line<<"C live_registration_session reason="<<reason<<" live_enabled="<<(config.live_enabled?1:0)<<" estimate_asked="<<(view.activity==LivePlacementActivity::idle?0:1)
            <<" placement_serial="<<view.serial<<" placement_source="<<LivePlacementSourceCode(view.source)<<" follow_up=0 quality_accepted=0";
        Log(line.str());
    }catch(const std::exception& error){
        live_runtime.reset();
        Log(std::string("C live_registration_session setup_failed=1 detail=")+error.what());
    }
}
// The button "自動調整" (the estimate button, named so with a condition v3; #437): one estimate is asked for, and the state row says so. False when there is no live
// estimate to ask for (no runtime, or the condition has no registration.live): the request is ignored like any other position request.
// What the press does, when it is not pressed through and what it says is live_hand_lane.hpp (LiveHandLane::PressEstimate), the one place that the operator
// app's button goes through as well.
// `drawn`: the plan that the picture on the screen was drawn with. The window procedure calls this under merged.mutex and gives merged.drawn_plan, so nothing
// here may take that lock (DrawnPlanSnapshot, UpdateHandUndrawnMark): the lane reads its mark as it is, with the plan that is given.
bool AskLiveEstimate(const std::shared_ptr<const FixedPreviewPlan>& drawn){
    return live_hand.PressEstimate(drawn).Taken();
}
// A shot that ended with a JPEG made with the registered composite (#437): the JPEG was made with the position the live C drew (or, when the
// cheap check refused it, with the condition's own), and the live C keeps that position, its source and its serial. A JPEG remade with a position
// corrected from the photos gives that position to the live C, which draws it in the session that the window starts right after this (the
// runtime says when it is taken, drawn or dropped). The record's difference
// at the seam between the estimate on the originals and the position is given to the live view as the record has it, for its sentence and
// its log. The capture's log line writes the JPEG's mapping and the source of the position it was given, with the same functions as the
// live log.
void ApplyCaptureToLivePlacement(const a0::m2::experimental::StillReviewResult& review){
    if(!review.fixed_composite_registration)return;
    const auto& record=*review.fixed_composite_registration;
    const auto& level=record.registration.level;
    // The record goes to the live view through the one function that the operator app's capture calls too (live_capture_handoff.hpp): the
    // level, the serial of the position the capture was given, layer 2 and the seam difference are made there. A capture that was given a
    // position says which one; P (and its source and serial) stays as it is.
    const auto handoff=ApplyCaptureRecordToLive(live_runtime.get(),record);
    const std::string& code=handoff.level;
    const auto& layer_two_max=handoff.layer_two_max_px;
    const bool applied=handoff.applied;
    const auto& given=record.registration.confirmed_position;
    live_capture_held=false;pending_confirmed.reset(); // the result ends the hold of the position, whatever the answer
    // What the window did with the result. The capture's own lines (pair_review_*) are written from the report that was read back, not from here.
    const std::string source=given?std::string(a0::m2::experimental::ConfirmedPositionSourceCode(given->source)):std::string("none");
    Log("C ui_apply_capture source="+source+" level="+code+" "+LivePlacementFields(level.mapping)+" condition_sha256="+record.condition_sha256+" "+
        LivePlacementLayerTwoFields(LivePlacementHasLayerTwo(level.mapping),layer_two_max)+" applied_to_live="+(applied?"1":"0")+" quality_accepted=0");
}
void LogPreviewChoice(const FixedPreviewChoice& choice){
    std::ostringstream line;line.imbue(std::locale::classic());
    const auto& plan=choice.plan;
    line<<"C composite mode="<<(choice.mode==PreviewCMode::fixed_composite?"fixed-composite":choice.mode==PreviewCMode::unavailable?"unavailable":"uncalibrated")
        <<" view="<<plan.view_width<<"x"<<plan.view_height;
    if(choice.mode==PreviewCMode::fixed_composite){
        line<<(plan.lens_aware?" version=2 grid="+std::to_string(plan.output_width)+"x"+std::to_string(plan.output_height)+" grid_pitch_mm="+std::to_string(plan.grid.pitch_mm)+" coordinate_table=1":" version=1")
            <<" capture_seam_column="<<plan.capture_seam_column<<" scaled_seam_column="<<plan.scaled_seam_column<<" seam_column="<<plan.view.seam_column<<" seam_shift="<<plan.seam_shift
            <<" blend_width="<<plan.settings.width_pixels<<" window_half_width="<<plan.settings.brightness_half_width_pixels<<" smoothing_rows="<<plan.settings.brightness_smoothing_rows
            <<" scale_correction=0 correspondence_verified=0 uncalibrated="<<(plan.lens_aware?0:1)<<" quality_accepted=0";
        // Where S of the live view came from (nominal or measured), never its values (live_view_frame_map.hpp).
        if(plan.lens_aware)line<<' '<<LiveViewMapLogFields(plan.view_maps);
    }
    else if(choice.mode==PreviewCMode::unavailable){
        line<<" reason="<<a0::m2::experimental::FixedCompositeSkipCode(*plan.skip);
        // #464 H-2: the condition puts CAM-B at the left and the frames are given with CAM-A at the left. The merge loop gives the frames in
        // the placement of the condition (WindowDrawingOf), so it is seen only for a placement that is not taken. Only this refusal
        // adds the field.
        if(IsLiveCompositePlacementRefusal(choice))line<<" detail=placement";
    }
    Log(line.str());
}
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
bool SettingsWriteBusy(); // #416 stage B (wpd_settings_write_ui.hpp)
bool SettingsPanelOpen(); // the settings panel is in the place of the Live area (#416 stage 3)
int SettingsButtonRowReserve(); // the row of buttons takes room from the bottom of the settings table (defined below)
int SettingsTableBottom(std::size_t count,int client_bottom,int reserved_bottom,int lower_shift); // bottom edge of the last row the table draws
int PreviewLowerShift(int client_width); // how far the rows of buttons push the lower half down (defined below)
int PreviewTopShift(int client_width); // the same for the two Live panes (defined below)
#endif
#if defined(A0_ENABLE_WPD_RECALIBRATION)
HWND recal_enter_button{};   // the calibration entrance (#434): wpd_recalibration_ui.hpp makes it, LayoutRecalibrationButtons places it
inline constexpr int kRecalEnterWidth=200,kRecalEntranceRoom=kRecalEnterWidth+kLayoutGap+kLayoutMargin;   // the entrance and the room the status text leaves for it
#endif
void CheckButtonLayouts(const std::function<void(bool)>& check); // the button layout checks of the window smokes (defined before them)
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
#include "wpd_dual_preview_live_probe_ui.hpp" // #426 stage 4: the window side of the Live-open capture probe
#endif
bool CanFocus(Camera& camera){
    std::lock_guard lock(camera.mutex);
#if defined(A0_ENABLE_WPD_RECALIBRATION)
    if(RecalibrationHoldsLive())return false; // a calibration holds the place of Live (the shot, the computation, the result): no AF, no capture
#endif
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    if(SettingsWriteBusy() || SettingsPanelOpen())return false; // a settings write or reread holds the cameras, and the panel takes the place of the Live area: no AF, no capture
#endif
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
    if(LiveProbeBusy() || !camera.owner.AdmitsFocus())return false; // a probe in progress, or a session that is not the Live worker's: no AF, no capture
#endif
    return !stopping && !closing && !capture_pending && !capture_future.valid() && !settings_future.valid() && !camera.done && !camera.failed && camera.frames>=20 &&
        Clock::now()-camera.last<std::chrono::seconds(2) && camera.focus_mailbox.Available();
}
// Both Live sessions are joined and closed, nothing is pending: the state in which a Live restart or a
// settings read may start. Each of them also checks that no settings read is running.
bool LiveStoppedAndClosed(){
    // The cameras are not read before the workers are joined (all following non-atomic state is joined).
    return LiveCamerasStoppedAndClosed(cameras,preview_joined,closing,cleanup_only,
        capture_pending.has_value() || capture_future.valid() || capture_restart_blocked);
}
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
bool SettingsWriteBusy(); // #416 stage B (wpd_settings_write_ui.hpp): a settings write or reread also holds the cameras
bool SettingsReadBusy(){return settings_future.valid() || SettingsWriteBusy();}
// The settings panel stands where the Live area was: Live is not restarted by hand while it is open (closing it is the way out).
bool PanelHoldsLive(){return SettingsPanelOpen();}
#else
bool SettingsReadBusy(){return settings_future.valid();}
bool PanelHoldsLive(){return false;}
#endif
bool CanRestartPreview(){
#if defined(A0_ENABLE_WPD_RECALIBRATION)
    if(RecalibrationHoldsLive())return false; // the calibration restarts Live itself, after the person has decided
#endif
    return !SettingsReadBusy() && !settings_close_failed && !PanelHoldsLive() && !LiveHandBusy() && LiveStoppedAndClosed();
}
// Re-checked inside the handler, not only through the button state.
bool CanReadSettings(){
#if defined(A0_ENABLE_WPD_RECALIBRATION)
    if(RecalibrationHoldsLive())return false;
#endif
    return !SettingsReadBusy() && !settings_close_failed && LiveStoppedAndClosed() && settings_backend;
}
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
void DiscardSettingsWriteView();
void DiscardSettingsView(){settings_view.reset();DiscardSettingsWriteView();}
#include "wpd_settings_write_ui.hpp"
#else
void DiscardSettingsView(){settings_view.reset();}
#endif
#include "wpd_dual_preview_session.hpp" // the presses of the session's buttons and when each may be pressed (no window)
PairCycleObservation ObservePairCycle(){
    PairCycleObservation view{!all_sessions_passed || capture_restart_blocked,
        !capture_pending && !capture_future.valid() && !closing && !stopping,
        CanFocus(*cameras[0]) && CanFocus(*cameras[1]),false,preview_sessions,pair_reviews,captures_saved,review_painted,0};
    std::array<Clock::time_point,2> first,last;
    for(size_t i=0;i<2;++i){auto& c=*cameras[i];std::lock_guard lock(c.mutex);
        view.failed=view.failed || c.failed;view.live_ready=view.live_ready && c.frames>=20 && c.painted>=10;
        first[i]=c.first;last[i]=c.last;
    }
    view.live_ready=view.live_ready && std::min(last[0],last[1])-std::max(first[0],first[1])>=std::chrono::milliseconds(2500);
    std::lock_guard lock(merged.mutex);view.merge_paints=merged.painted;
    view.merge_ready=!merged.pixels.bytes.empty() && merged.rendered_revision==merged.revision && PreviewPairFresh(Clock::now(),merged.source_a,merged.source_b);
    return view;
}
PreviewEndRestartObservation ObserveCameraEndRestart(){
    PreviewEndRestartObservation view;view.sessions=preview_sessions;view.joined=preview_joined;
    view.restart_allowed=CanRestartPreview();view.live_fresh=!stopping && CanFocus(*cameras[0]) && CanFocus(*cameras[1]);
    for(const auto& camera:cameras){
        std::lock_guard lock(camera->mutex);
        // camera_ended is written before done; only read it after worker join.
        if(preview_joined){view.camera_ended=view.camera_ended || camera->camera_ended;
            view.unexpected_failure=view.unexpected_failure || (camera->failed && !camera->camera_ended) ||
                !camera->closed || (camera->start_attempted && !camera->stopped);}
        view.live_fresh=view.live_fresh && camera->frames>=20 && camera->painted>=10;
    }
    std::lock_guard lock(merged.mutex);view.merge_paints=merged.painted;
    view.merge_fresh=!stopping && merged.rendered_revision==merged.revision && !merged.pixels.bytes.empty() && PreviewPairFresh(Clock::now(),merged.source_a,merged.source_b);
    return view;
}
void ClearMerge(){std::lock_guard lock(merged.mutex);merged.pixels={};merged.source_a={};merged.source_b={};merged.auto_requested=false;merged.auto_busy=false;merged.decided=false;merged.position_refusal.clear();merged.drawn_plan.reset();}
// The pictures of C are made by live_composite_frame.hpp (no window); these only change the form of a frame for the window.
Pixels PixelsOf(LiveFramePixels&& frame){return Pixels{frame.width,frame.height,std::move(frame.bytes)};}
Pixels ToPixels(const a0::m2::render::BgrImage& image){return PixelsOf(LiveFramePixelsOf(image));}
a0::m2::render::BgrImage SmallBgr(const Pixels& p){return ReduceLiveFrame(p);}
// One frame pair of C when a fixed composite condition exists (#401). Display only. fixed_composite draws
// the pair with the scaled condition and measures the brightness ratio from these two frames; unavailable
// draws nothing and leaves the reason in merged.error. The pair still counts as seen (sources and revision
// are published), so the pair capture, which does not depend on C's picture, stays available.
void PublishFixedC(const FixedPreviewChoice& choice,const a0::m2::render::BgrImage& a,const a0::m2::render::BgrImage& b,
    Clock::time_point time_a,Clock::time_point time_b,std::uint64_t revision,const std::stop_token& stop){
    const auto current=[&]{return !stopping && !stop.stop_requested() && merged.revision==revision && PreviewPairFresh(Clock::now(),time_a,time_b);};
    const auto not_drawn=[&](const std::string& text){std::lock_guard lock(merged.mutex);merged.pixels={};merged.drawn_plan.reset();merged.error=WidenUtf8(text);};
    auto drawn=DrawLiveComposite(choice,a,b);
    if(drawn.outcome==LiveCompositeOutcome::unavailable){
        std::lock_guard lock(merged.mutex);
        if(current()){merged.pixels={};merged.drawn_plan.reset();merged.source_a=time_a;merged.source_b=time_b;merged.rendered_revision=revision;merged.error=WidenUtf8(drawn.text);}
        return;
    }
    if(drawn.outcome!=LiveCompositeOutcome::drawn){not_drawn(drawn.text);return;}
    try{
        auto next=PixelsOf(std::move(drawn.pixels));
        std::lock_guard lock(merged.mutex);
        if(current()){
            merged.pixels=std::move(next);merged.source_a=time_a;merged.source_b=time_b;merged.rendered_revision=revision;++merged.frames;merged.error.clear();
            merged.drawn_plan=std::make_shared<const FixedPreviewPlan>(choice.plan);
            merged.ratio_minimum=drawn.ratio_minimum;merged.ratio_maximum=drawn.ratio_maximum;merged.seam_column=drawn.seam_column;
        }
    }catch(const std::exception&){not_drawn(LiveCompositeDrawFailedText());}
}
// The frames that the worker of the live registration estimates from (#417 LC): the same reduced and oriented pair that C is drawn
// from. LivePairReady is cheap (timestamps only); SnapshotLivePair copies and reduces. Neither holds a camera lock longer than a copy. When a pair is
// fresh and how it is reduced is live_composite_frame.hpp (LiveEstimatePairReady, SnapshotReducedLivePairInSlots), which the operator app's camera agent calls too.
// The pair is in the order of the arrangement that the merge loop draws with (`small_left` the frame of the camera at the left, #464 H-2).
bool LivePairReady(){
    std::array<Clock::time_point,2> time{};std::array<bool,2> present{};
    for(int i=0;i<2;++i){auto& c=*cameras[i];std::lock_guard lock(c.mutex);time[i]=c.last;present[i]=!c.pixels.bytes.empty();}
    return !stopping && LiveEstimatePairReady(present[0],present[1],time[0],time[1],Clock::now());
}
bool SnapshotLivePair(const LiveCompositeArrangement& arrangement,a0::m2::render::BgrImage& small_left,a0::m2::render::BgrImage& small_right){
    Pixels a,b;Clock::time_point time_a{},time_b{};
    for(int i=0;i<2;++i){auto& c=*cameras[i];std::lock_guard lock(c.mutex);
        if(i==0){a=c.pixels;time_a=c.last;}else{b=c.pixels;time_b=c.last;}}
    return SnapshotReducedLivePairInSlots(a,b,time_a,time_b,Clock::now(),arrangement,small_left,small_right);
}
// The loop of C. With a live registration (condition v3) a second thread runs for as long as this loop does: the worker that
// estimates, bakes camera B's table again and swaps the plan. This loop only reads the plan in force (a shared_ptr under a mutex), so
// the 80 ms pass never estimates and never bakes.
void MergeLoop(std::stop_token stop){
    std::uint64_t last_a{},last_b{},last_revision=~std::uint64_t{};
    LiveCompositeChoice selection;const auto& choice=selection.choice;
    const auto runtime=live_runtime;
    // The order and the counts of the frames of C for this session (#464 H-2, M-12): the placement and the counts of the condition read for it,
    // as the Agent takes them, or the counts of the window's mount orientation without a condition v3 (WindowDrawingOf, wpd_window_rig_read.hpp).
    // fixed_source, window_rig and mount_orientation do not change while this loop runs. With CAM-A at the left and a mount orientation that
    // agrees with the condition it is the order and the counts the loop always had.
    const LiveCompositeArrangement arrangement=WindowDrawingNow().arrangement;
    std::jthread live_worker;
    if(runtime){
        try{
            // The estimator is made here, before the worker exists: what making it throws is logged below and C stays on the fixed
            // mapping. Inside the worker's own function nothing would catch it. The condition's ranges go with it (the plan does not
            // carry them); fixed_source is only read while this loop runs. How the estimator is connected (the base plan, the entrance, the
            // ranges) is live_registration_runtime.hpp (MakeRuntimeLiveEstimator), the one place that the operator app's camera agent connects it.
            const LiveEstimator estimator=live_estimator_override?live_estimator_override:
                MakeRuntimeLiveEstimator(runtime,ConnectedLiveEstimatorEntrance(),LiveRegistrationRangesOfSource(fixed_source));
            live_worker=std::jthread([runtime,estimator,arrangement](std::stop_token live_stop){
                // The worker's priority is the one place of every host (kLiveRegistrationWorkerPriority): as it was started, unless it says one step lower.
                std::optional<ScopedThreadPriority> lowered;
                if constexpr(kLiveRegistrationWorkerPriority==LiveWorkerPriority::below_normal)lowered.emplace(THREAD_PRIORITY_BELOW_NORMAL);
                LiveFrameSource frames;
                frames.ready=[]{return LivePairReady();};
                frames.snapshot=[arrangement](a0::m2::render::BgrImage& a,a0::m2::render::BgrImage& b){return SnapshotLivePair(arrangement,a,b);};
                runtime->Work(live_stop,[]{return stopping.load();},frames,estimator,std::chrono::milliseconds(50));
            });
        // No worker draws in this session: a position corrected from the photos that waits to be drawn is dropped now, and said (#437).
        }catch(const std::exception& error){Log("C live_registration worker_start_failed=1 detail="+LiveLogSafeText(error.what()));runtime->DropWaitingCorrection("worker-start-failed");}
        catch(...){Log("C live_registration worker_start_failed=1 detail=an exception of an unknown kind");runtime->DropWaitingCorrection("worker-start-failed");}
    }
    while(!stop.stop_requested() && !stopping){
        Pixels a,b;Clock::time_point time_a{},time_b{};std::uint64_t sequence_a{},sequence_b{},revision{};unsigned overlap{};int vertical{};
        {std::lock_guard lock(merged.mutex);overlap=merged.overlap_pixels;vertical=merged.vertical_pixels;revision=merged.revision;}
        // Both snapshots have their own timestamps. Never hold camera locks
        // during rendering or retain a raw pointer across a session restart.
        for(int i=0;i<2;++i){auto& c=*cameras[i];std::lock_guard lock(c.mutex);
            if(i==0){a=c.pixels;time_a=c.last;sequence_a=c.frames;}else{b=c.pixels;time_b=c.last;sequence_b=c.frames;}}
        if(PreviewPairFresh(Clock::now(),time_a,time_b) && !a.bytes.empty() && !b.bytes.empty() &&
            (sequence_a!=last_a || sequence_b!=last_b || revision!=last_revision)){
            try{
                // Proposal, manual shifts and render all share the oriented frame. small_a is the frame of the camera at the left (CAM-A's for
                // today's placement), small_b the one at the right (#464 H-2: the order of the arrangement, as the Agent's session gives its lane).
                // The pair, the choice and the geometry of a capture are made by one function (live_composite_frame.hpp, TakeLivePairPass) that the
                // tests hold to the Agent's. #401: how C is drawn depends on the condition file and the frame size, not on the frame content. The
                // placement goes with the frames, as the Agent's lane gives it (#464 H-2). The size is the stored size of the reduced frames, which
                // the plan is made for and the Agent's lane gives: a frame turned a quarter has its sides exchanged, so its own size is not that one
                // (#464 M-12); the capture is given the same size when C is drawn with a condition (#304).
                auto pass=TakeLivePairPass(selection,fixed_source,arrangement,a,b);
                auto& reduced=pass.reduced;auto& small_a=reduced.a;auto& small_b=reduced.b;
                if(pass.chosen_now){
                    LogPreviewChoice(*choice);
                    // #417: the plan chosen for this size is the fixed mapping; the worker bakes B's table from it.
                    if(runtime){if(choice->mode==PreviewCMode::fixed_composite && choice->plan.live)runtime->PublishBase(choice->plan);else runtime->ClearBase();}
                }
                // The plan in force: the base plan until the worker has baked one for the mapping that it estimated.
                const auto baked_choice=BakedChoiceInForce(*choice,runtime);
                const FixedPreviewChoice* shown=baked_choice?&*baked_choice:&*choice;
                bool align=false;
                {std::lock_guard lock(merged.mutex);
                    // The size and the overlap that a pair capture is validated with are the pass's (LivePairPass::OverlapFor says which overlap that
                    // was held is not kept: the capture would be refused for it).
                    merged.source_width=pass.capture_width;merged.source_height=pass.capture_height;
                    merged.overlap_pixels=pass.OverlapFor(merged.overlap_pixels);
                    overlap=merged.overlap_pixels;
                    merged.decided=true;merged.mode=choice->mode;merged.fixed_plan=shown->plan;
                    // With a fixed condition no alignment request moves C (#401): nothing is estimated or applied.
                    if(choice->mode!=PreviewCMode::uncalibrated){merged.auto_requested=false;merged.auto_busy=false;}
                    else if(merged.auto_requested && merged.revision==revision){merged.auto_requested=false;align=true;}
                }
                if(choice->mode!=PreviewCMode::uncalibrated){
                    PublishFixedC(*shown,small_a,small_b,time_a,time_b,revision,stop);
                    last_a=sequence_a;last_b=sequence_b;last_revision=revision;
                    std::this_thread::sleep_for(std::chrono::milliseconds(80));
                    continue;
                }
                if(align){
                    using namespace a0::m2::experimental;
                    const auto estimate=EstimateOverlapTranslation(small_a,small_b);
                    std::lock_guard lock(merged.mutex);merged.auto_busy=false;
                    if(merged.revision==revision && !stopping && PreviewPairFresh(Clock::now(),time_a,time_b)){
                        // One diagnostic line per estimate; an undetermined result never moves C.
                        std::ostringstream s;s<<"C auto_overlap_v2 status="<<OverlapEstimateStatusCode(estimate.status)<<" reason="<<OverlapUndeterminedReasonCode(estimate.reason)
                            <<" orientation="<<a0::m2::experimental::MountOrientationName(mount_orientation)<<" levels="<<estimate.levels<<" candidates="<<estimate.candidates.size();
                        if(!estimate.candidates.empty()){const auto& c=estimate.candidates[0];
                            s<<" best_overlap_px="<<c.overlap_pixels<<" best_vertical_px="<<c.vertical_pixels<<" best_correlation="<<c.correlation<<" best_evidence="<<c.evidence<<" best_samples="<<c.samples;}
                        if(const auto* runner_up=estimate.RunnerUp()){const auto& c=*runner_up;
                            s<<" second_overlap_px="<<c.overlap_pixels<<" second_vertical_px="<<c.vertical_pixels<<" second_evidence="<<c.evidence<<" evidence_gap="<<estimate.candidates[0].evidence-c.evidence;}
                        if(estimate.reverse)s<<" reverse_overlap_px="<<estimate.reverse->overlap_pixels<<" reverse_vertical_px="<<estimate.reverse->vertical_pixels;
                        s<<" applied="<<(estimate.Applicable()?1:0)<<" quality_accepted=0";Log(s.str());
                        if(const auto* candidate=estimate.Applicable()){
                            merged.overlap_pixels=candidate->overlap_pixels;merged.vertical_pixels=candidate->vertical_pixels;++merged.revision;
                            overlap=merged.overlap_pixels;vertical=merged.vertical_pixels;revision=merged.revision;
                            merged.alignment_status=L"自動位置を適用（基準による判定なし・要目視確認） / 相関 "+std::to_wstring(candidate->correlation);
                            Log("C auto_translation_proposal=1 overlap_px="+std::to_string(overlap)+" vertical_px="+std::to_string(vertical)+" correlation="+std::to_string(candidate->correlation)+" quality_accepted=0");
                        }else merged.alignment_status=std::wstring(L"自動位置を決められません（")+OverlapUndeterminedLabel(estimate.reason)+L"）。Cの位置は変えていません。模様・重なり・取付の向きを確認し手動調整してください";
                    }else if(merged.revision==revision){
                        // A manual change already replaced the status; a stale or
                        // stopping pair must not leave "computing" on screen.
                        Log(std::string("C auto_overlap_v2 discarded=")+(stopping?"stopping":"stale"));
                        merged.alignment_status=stopping?L"停止したため適用していません":L"映像が古くなったため適用していません。もう一度押してください";
                    }
                }
                auto result=RenderPreviewMerge(small_a,small_b,overlap,vertical);
                auto next=ToPixels(result.image);
                std::lock_guard lock(merged.mutex);
                if(!stopping && !stop.stop_requested() && merged.revision==revision && PreviewPairFresh(Clock::now(),time_a,time_b)){
                    merged.pixels=std::move(next);merged.source_a=time_a;merged.source_b=time_b;merged.rendered_revision=revision;++merged.frames;merged.error.clear();
                }
            }catch(const std::exception&){std::lock_guard lock(merged.mutex);merged.pixels={};merged.auto_busy=false;merged.error=L"Cの合成条件が合いません。A/Bの画角・上下位置を確認してください";}
            last_a=sequence_a;last_b=sequence_b;last_revision=revision;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
    }
}
void StartPreview(){
    if(capture_future.valid() || settings_future.valid() || camera_workers[0].joinable() || camera_workers[1].joinable() || merge_worker.joinable())throw std::runtime_error("preview workers must be closed before restart");
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
    if(LiveProbeHoldsWindow())throw std::runtime_error("the live-open capture probe is running");
#endif
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    if(SettingsWriteBusy())throw std::runtime_error("a settings write or reread holds the cameras");
#endif
    stopping=false;camera_end_observed=false;ready_count=0;preview_joined=false;ClearMerge();DiscardSettingsView();
    if(!cleanup_only){LoadFixedSource();PrepareLiveRuntime();} // before the merge worker exists (#401, #417)
    const std::array<std::string,2> aliases{"CAM-A","CAM-B"};
    StartLiveCameras(cameras,camera_workers,registered_ids,aliases,stopping,shutdown_stages,[]{return std::make_unique<Camera>();});
    if(!cleanup_only){
        try{merge_worker=std::jthread(MergeLoop);}
        catch(...){stopping=true;JoinLiveCameras(camera_workers);throw;}
    }
    ++preview_sessions;Log("preview_session="+std::to_string(preview_sessions)+" fresh_channels=1");
}
// The restart that the session button asks for: the identities are read again, then both Live sessions start (the lease stays).
void DefaultLiveRestart(){registered_ids=Discover();review_visible=false;StartPreview();}
bool FinishPreview(){
    JoinLiveCameras(camera_workers);
    if(merge_worker.joinable()){merge_worker.request_stop();merge_worker.join();}ClearMerge();preview_joined=true;
    // The line of each camera and what makes one pass are the window's (they name the window's own counts); the loop, the overlap and the verdict are the pair's.
    const bool passed=LiveCamerasSummary(cameras,!cleanup_only,
        [](const Camera& c){std::ostringstream s;
            s<<c.alias<<" frames="<<c.frames<<" painted="<<c.painted<<" changed="<<c.changed<<" started="<<c.started<<" stopped="<<c.stopped<<" closed="<<c.closed<<" failed="<<c.failed;
            if(c.frames>1)s<<" fps="<<(c.frames-1)/std::chrono::duration<double>(c.last-c.first).count();
            s<<" focus_requests="<<c.focus_requests<<" af_ok="<<c.focus_success[0]<<" near_ok="<<c.focus_success[1]<<" far_ok="<<c.focus_success[2]<<" live_off_confirmed="<<c.live_off_confirmed
             <<" level_frames="<<c.level_frames<<" level_missing="<<c.level_missing<<" level_painted="<<c.level_painted;return s.str();},
        [](const Camera& c){
            bool passes=cleanup_only?(!c.failed && c.closed && c.live_off_confirmed):(!c.failed && c.frames>=20 && c.painted>=10 && c.started && c.stopped && c.closed);
            if(focus_smoke)passes=passes && c.focus_success[0]>=1 && c.focus_success[1]>=1 && c.focus_success[2]>=1;
            if(level_smoke)passes=passes && c.level_frames>=20 && c.level_painted>=10;
            return passes;},
        [](const std::string& line){Log(line);});
    all_sessions_passed=all_sessions_passed && passed;return passed;
}
// How far the wrapped rows of buttons push the content under them (preview_button_layout.hpp): the Live panes, and the lower half.
int PreviewTopShift(int client_width){return PlanPreviewButtons(client_width,HandControlsInLayout()).top_shift;}
int PreviewLowerShift(int client_width){return PlanPreviewButtons(client_width,HandControlsInLayout()).lower_shift;}
void MoveBox(HWND button,const LayoutBox& box,int y_offset=0){if(button)MoveWindow(button,box.x,box.y+y_offset,box.width,box.height,TRUE);}
void LayoutButtons(HWND hwnd){
    RECT rect{};GetClientRect(hwnd,&rect);const bool hand=HandControlsInLayout();const auto plan=PlanPreviewButtons(rect.right,hand);const int middle=rect.bottom/2;
    for(int i=0;i<2;++i){
        const auto& boxes=plan.pane[static_cast<std::size_t>(i)];
        for(int j=0;j<3;++j)MoveBox(focus_buttons[i][j],boxes[static_cast<std::size_t>(j)]);
        MoveBox(capture_buttons[i],boxes[3]);
    }
    for(int j=0;j<5;++j){
        if(hand && j<4){if(merge_buttons[j]){ShowWindow(merge_buttons[j],SW_HIDE);merge_buttons_hidden_for_hand=true;}continue;}   // the position buttons of the uncalibrated C stand aside
        if(merge_buttons_hidden_for_hand && merge_buttons[j])ShowWindow(merge_buttons[j],SW_SHOWNA);
        MoveBox(merge_buttons[j],plan.lower[kLowerMerge0+j],middle);
    }
    if(!hand)merge_buttons_hidden_for_hand=false;
    for(int k=0;k<kPreviewHandButtonCount;++k)if(hand_buttons[k]){
        if(hand){MoveBox(hand_buttons[k],plan.lower[static_cast<std::size_t>(kLowerHandFirst+k)],middle);ShowWindow(hand_buttons[k],SW_SHOWNA);}
        else ShowWindow(hand_buttons[k],SW_HIDE);
    }
    MoveBox(pair_button,plan.lower[kLowerPair],middle);
    MoveBox(review_button,plan.lower[kLowerReview],middle);
    MoveBox(seam_button,plan.lower[kLowerSeam],middle);
    MoveBox(inspect_button,plan.lower[kLowerInspect],middle);
    MoveBox(session_button,plan.lower[kLowerSession],middle);
    MoveBox(settings_button,plan.lower[kLowerSettings],middle);
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
    LayoutLiveProbeButton(rect);
#endif
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    LayoutSettingsWriteButtons(rect);
#endif
#if defined(A0_ENABLE_WPD_RECALIBRATION)
    LayoutRecalibrationButtons(rect);
#endif
}
void RefreshHandLayout(){
    if(preview_window && !closing){LayoutButtons(preview_window);InvalidateRect(preview_window,nullptr,FALSE);}
}
void OpenSavedInspector(){
    if(review_path.empty())return;
    auto report=review_path;report.replace_extension(L".json");
    std::wstring module(32768,L'\0');const auto length=GetModuleFileNameW(nullptr,module.data(),static_cast<DWORD>(module.size()));
    if(!length || length>=module.size())throw std::runtime_error("inspector executable path unavailable");module.resize(length);
    const auto executable=std::filesystem::path(module).parent_path()/L"A0CameraStitcher.StillReview.exe";
    // Direct CreateProcess, never a shell. Both arguments end in fixed file
    // names, so no trailing-backslash argument quoting ambiguity is possible.
    std::wstring command=L"\""+executable.wstring()+L"\" --report \""+report.wstring()+L"\"";
    STARTUPINFOW startup{};startup.cb=sizeof(startup);startup.dwFlags=STARTF_USESHOWWINDOW;startup.wShowWindow=SW_HIDE;
    PROCESS_INFORMATION process{};
    if(!CreateProcessW(executable.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&process))throw std::runtime_error("saved inspector launch failed");
    CloseHandle(process.hThread);CloseHandle(process.hProcess);Log("saved_review_inspector_launched=1 camera_operations=0");
}
// Where DrawPixels puts a picture of p inside the given area: centred across, top aligned, keeping its proportions.
struct PixelRect {int left{},top{},width{},height{};};
PixelRect FitPixels(const Pixels& p,int left,int top,int available_width,int available_height){
    if(!p.width || !p.height || available_width<=0 || available_height<=0)return {};
    const double scale=std::min(double(available_width)/p.width,double(available_height)/p.height);
    const int width=static_cast<int>(p.width*scale),height=static_cast<int>(p.height*scale);
    return {left+(available_width-width)/2,top,width,height};
}
bool DrawPixels(HDC dc,const Pixels& p,int left,int top,int available_width,int available_height){
    if(!p.width || !p.height || available_width<=0 || available_height<=0)return false;
    const auto rect=FitPixels(p,left,top,available_width,available_height);
    const int width=rect.width,height=rect.height;
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=p.width;info.bmiHeader.biHeight=-static_cast<LONG>(p.height);info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
    return StretchDIBits(dc,left+(available_width-width)/2,top,width,height,0,0,p.width,p.height,p.bytes.data(),&info,DIB_RGB_COLORS,SRCCOPY)>0;
}
// The seam of C: one vertical line over the picture drawn into `rect`, at the middle of output column
// `column` of p, in the pink of the saved result's seam line (#400). Over the display only; the pixels of
// C stay as rendered. Returns whether a line was drawn.
inline constexpr COLORREF kSeamLineColor=RGB(255,0,255);
bool DrawSeamLine(HDC dc,const PixelRect& rect,const Pixels& p,unsigned column){
    if(!p.width || column>=p.width || rect.width<=0 || rect.height<=0)return false;
    const int x=rect.left+static_cast<int>(std::lround((column+0.5)*rect.width/p.width));
    const auto saved=SaveDC(dc);if(!saved)return false;
    SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,kSeamLineColor);
    const bool drawn=MoveToEx(dc,x,rect.top,nullptr)!=FALSE && LineTo(dc,x,rect.top+rect.height)!=FALSE;
    RestoreDC(dc,saved);return drawn;
}
// ---- The tilt against the mat (#440) ----------------------------------------------------------------------------------------
// Measured from the originals of a pair capture, after its composite step, by one thread of low priority; never from the live
// view, never again for the same pair and never on a timer. The part that keeps the record of each camera, the pair that waits and the
// one that runs is mat_tilt_board.hpp, the same part the camera agent uses; what stays here is the reading of the file (WIC), the
// moments the measurement may start at, and the drawing. The record of each camera is kept across Live sessions (a Camera is made
// again at every start) and in memory only: closing the window forgets it. mat_tilt_mutex guards the board; Paint reads it (after the
// camera's own lock), the measuring thread and the camera workers change it.
namespace mtd=a0::m2::experimental::grid_sheet_tilt_display;
namespace mgst=a0::m2::experimental::grid_sheet_tilt;
MatTiltBoard mat_tilt{[](const std::string& line){Log(line);}};
std::mutex& mat_tilt_mutex=mat_tilt.mutex;
std::vector<MatTiltCamera>& mat_tilt_board=mat_tilt.board;
std::uint64_t& mat_tilt_pairs=mat_tilt.pairs; // how many pairs were queued; guarded by mat_tilt_mutex
std::optional<MatTiltJob>& mat_tilt_waiting=mat_tilt.waiting;
std::future<void>& mat_tilt_future=mat_tilt.future;
// The moment the words of the tilt are made at. Only the smokes replace it, so that the age in minutes they expect is a made-up one.
std::optional<mtd::MatTiltClock::time_point> mat_tilt_now_override;
mtd::MatTiltClock::time_point MatTiltNow(){return mat_tilt_now_override?*mat_tilt_now_override:mtd::MatTiltClock::now();}
// The entry of `alias`, made when it is not there yet. mat_tilt_mutex is held by the caller.
MatTiltCamera& MatTiltCameraLocked(const std::string& alias){return mat_tilt.CameraLocked(alias);}
mtd::MatTiltRecord& MatTiltRecordLocked(const std::string& alias){return mat_tilt.RecordLocked(alias);}
mtd::MatTiltRecord MatTiltSnapshot(const std::string& alias){return mat_tilt.Snapshot(alias);}
void MatTiltBodyMoved(const std::string& alias){mat_tilt.BodyMoved(alias);}
// Called by a Live worker for each frame with the level header of that frame: a body that says near horizontal (the camera was taken
// off the rig or turned a lot) marks a tilt measured before as old. Makes no number, and the body's values are not shown by it.
void MatTiltNoteBodyLevel(const std::string& alias,const std::optional<D810LevelSample>& level){mat_tilt.NoteBodyLevel(alias,level);}
// The original as BGR in the stored pixel order: nothing is rotated by its EXIF orientation. Empty on any failure.
a0::m2::render::BgrImage DecodeMatTiltOriginal(const std::filesystem::path& file){
    std::error_code error;const auto size=std::filesystem::file_size(file,error);
    if(error || !size || size>WpdStillImageMaxPayloadBytes)return {};
    std::ifstream in(file,std::ios::binary);if(!in)return {};
    std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
    in.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    if(static_cast<std::size_t>(in.gcount())!=bytes.size())return {};
    ComPtr<IWICImagingFactory> factory;ComPtr<IWICStream> stream;ComPtr<IWICBitmapDecoder> decoder;ComPtr<IWICBitmapFrameDecode> frame;ComPtr<IWICFormatConverter> converter;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))))return {};
    if(FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromMemory(bytes.data(),static_cast<DWORD>(bytes.size()))))return {};
    if(FAILED(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnDemand,&decoder)))return {};
    GUID container{};UINT frames=0,width=0,height=0;
    if(FAILED(decoder->GetContainerFormat(&container)) || container!=GUID_ContainerFormatJpeg)return {};
    if(FAILED(decoder->GetFrameCount(&frames)) || frames!=1 || FAILED(decoder->GetFrame(0,&frame)))return {};
    if(FAILED(frame->GetSize(&width,&height)) || !width || !height)return {};
    if(width>a0::m2::render::kMaximumImageDimension || height>a0::m2::render::kMaximumImageDimension ||
        static_cast<std::uint64_t>(width)*height>a0::m2::render::kMaximumDecodedPixels)return {};
    if(FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(),GUID_WICPixelFormat24bppBGR,WICBitmapDitherTypeNone,nullptr,0.0,WICBitmapPaletteTypeCustom)))return {};
    a0::m2::render::BgrImage image;image.width=width;image.height=height;image.bgr.resize(static_cast<std::size_t>(width)*height*3);
    if(FAILED(converter->CopyPixels(nullptr,width*3,static_cast<UINT>(image.bgr.size()),image.bgr.data())))return {};
    return image;
}
// Settles the record of `camera` with a result of pair `pair` while that pair is still the newest one queued for the camera, and says
// whether it did; a result of an earlier pair leaves the record to the later one. `measuring_only`: and only while the record measures.
bool SettleMatTiltOfPair(const std::string& camera,std::uint64_t pair,const mtd::MatTiltResult& result,mtd::MatTiltClock::time_point taken,std::uint64_t token,
    bool measuring_only=false){return mat_tilt.SettleOfPair(camera,pair,result,taken,token,measuring_only);}
// One measurement of pair `pair` ends: the camera's record takes the result with the moment the picture was taken (unless a later pair
// was queued for the camera meanwhile), and the log gets its line.
void SettleMatTiltSource(const MatTiltSource& source,const mtd::MatTiltMeasurement& m,std::uint64_t token,std::uint64_t pair){mat_tilt.SettleSource(source,m,token,pair);}
// One original with a profile, read from its file as stored and measured by the grid sheet tilt component; a file that cannot be read
// is refused as such.
mtd::MatTiltMeasurement MeasureMatTiltOriginal(const MatTiltSource& source){
    const auto image=DecodeMatTiltOriginal(source.original);
    if(image.bgr.empty()){mtd::MatTiltMeasurement m;m.result=mtd::MatTiltRefused(mtd::MatTiltReason::picture_unreadable);return m;}
    return mtd::MeasureMatTilt(source.camera,mgst::ViewOf(image),source.profile);
}
// Measures the job's originals one after the other and settles each camera's record with the token taken when the pair was queued, so
// a body seen near horizontal since then marks the new value old. `measure_one` is replaced only by --level-ui-smoke.
void MeasureMatTiltSources(const MatTiltJob& job,const MatTiltMeasureOne& measure_one=MeasureMatTiltOriginal){mat_tilt.MeasureSources(job,measure_one);}
bool MatTiltBusy(){return mat_tilt.Busy();}
// The measuring thread's priority and the apartment of its COM: the lowest priority, and the COM start inside it (the WIC reading needs
// it). A COM start that fails ends the measurement as a failure the board settles.
void MatTiltLowPriorityOf(const std::function<void()>& measure){
    const ScopedThreadPriority low(THREAD_PRIORITY_LOWEST);
    ComScope com;measure();
}
// What the measuring thread does with a job: see MatTiltBoard::RunJob. The window measures at the lowest priority.
void RunMatTiltJob(const MatTiltJob& job,const std::function<void()>& measure){
    mat_tilt.RunJob(job,measure,[](const std::function<void()>& run){const ScopedThreadPriority low(THREAD_PRIORITY_LOWEST);run();});
}
// Whether the waiting job may start now: it is there, none runs, the window is not closing, no capture waits for its turn or runs
// (a measurement behind the live view must not take time from a shot and its saving), and both Live views run again (or will not:
// they failed or were stopped).
bool MatTiltMayStart(){
    if(!mat_tilt_waiting || MatTiltBusy() || closing || capture_pending || capture_future.valid())return false;
    for(const auto& camera:cameras){if(!camera)return false;std::lock_guard lock(camera->mutex);
        if(!camera->frames && !camera->done && !camera->failed && !stopping)return false;}
    return true;
}
// A pair capture saved its originals: its cameras say "measuring" at once (a camera without a profile says why at once), and
// the job waits for AdvanceMatTilt. The pair gets the next number and becomes the newest pair of its cameras. A pair that was waiting
// and not started is replaced, also by a pair with nothing to measure (its cameras belong to the new pair, which has said why).
void QueueMatTilt(std::vector<MatTiltSource> sources){mat_tilt.Queue(std::move(sources));}
// The closing window is destroyed only when nothing that works for it is left: no capture, no settings read, no hand check, and no
// measurement of the tilt against the mat (it reads the originals).
bool MayDestroyWindow(){return closing && preview_joined && !capture_future.valid() && !settings_future.valid() && !LiveHandBusy() && !MatTiltBusy();}
// Called with the capture's other steps: starts the waiting job once no measurement runs and both Live views run again (or will
// not: they failed or were stopped). Never while the window closes, and never while a capture waits or runs. What the measuring thread
// could not catch itself (a log line or a settle after `measure` that throws) is logged by the board, never thrown into the timer.
void AdvanceMatTilt(){mat_tilt.Advance(MatTiltMayStart(),MeasureMatTiltOriginal,MatTiltLowPriorityOf);}
// The colours of the level area lens down. The warning colour is for a value beyond the range only; no pass colour is used.
inline constexpr COLORREF kMatTiltTextColor=RGB(240,240,240),kMatTiltGreyColor=RGB(168,168,168),kMatTiltRingColor=RGB(110,110,110),
    kMatTiltWarningColor=RGB(255,200,90);
inline constexpr int kMatTiltOuterRing=28,kMatTiltInnerRing=9;
// The figure at (x, y): the two rings, and a dot or an arrow from the same value as the text (MatTiltFigureOf).
bool DrawMatTiltFigure(HDC dc,int x,int y,const mtd::MatTiltFigure& f){
    const auto saved=SaveDC(dc);if(!saved)return false;
    HPEN ring_pen=CreatePen(f.dotted?PS_DOT:PS_SOLID,1,kMatTiltRingColor);
    if(!ring_pen){RestoreDC(dc,saved);return false;}
    SelectObject(dc,ring_pen);SelectObject(dc,GetStockObject(NULL_BRUSH));SetBkMode(dc,TRANSPARENT);
    constexpr int R=kMatTiltOuterRing,r=kMatTiltInnerRing;
    bool drawn=Ellipse(dc,x-R,y-R,x+R+1,y+R+1)!=FALSE;
    drawn=Ellipse(dc,x-r,y-r,x+r+1,y+r+1)!=FALSE && drawn;
    const COLORREF mark=f.warning?kMatTiltWarningColor:f.grey?kMatTiltGreyColor:kMatTiltTextColor;
    SelectObject(dc,GetStockObject(DC_PEN));SelectObject(dc,GetStockObject(DC_BRUSH));SetDCPenColor(dc,mark);SetDCBrushColor(dc,mark);
    if(f.mark==mtd::MatTiltMark::dot)drawn=Ellipse(dc,x-3,y-3,x+4,y+4)!=FALSE && drawn;
    else if(f.mark==mtd::MatTiltMark::arrow){
        const double length=r+f.tip_fraction*(R-r);
        const double tip_x=x+f.unit.x*length,tip_y=y+f.unit.y*length;
        const POINT tip{static_cast<LONG>(std::lround(tip_x)),static_cast<LONG>(std::lround(tip_y))};
        drawn=MoveToEx(dc,x,y,nullptr)!=FALSE && LineTo(dc,tip.x,tip.y)!=FALSE && drawn;
        const double back_x=tip_x-f.unit.x*7,back_y=tip_y-f.unit.y*7,side_x=-f.unit.y*4,side_y=f.unit.x*4;
        POINT head[3]{tip,{static_cast<LONG>(std::lround(back_x+side_x)),static_cast<LONG>(std::lround(back_y+side_y))},
            {static_cast<LONG>(std::lround(back_x-side_x)),static_cast<LONG>(std::lround(back_y-side_y))}};
        if(f.filled_head)drawn=Polygon(dc,head,3)!=FALSE && drawn;
        else drawn=MoveToEx(dc,head[1].x,head[1].y,nullptr)!=FALSE && LineTo(dc,tip.x,tip.y)!=FALSE && LineTo(dc,head[2].x,head[2].y)!=FALSE && drawn;
    }
    RestoreDC(dc,saved);DeleteObject(ring_pen);return drawn;
}
// The two lines of the lens-down level area as drawn: the words of MatTiltTextOf, widened.
struct MatTiltLevelTexts {std::wstring first,second;};
MatTiltLevelTexts MatTiltLevelTextsOf(const mtd::MatTiltText& t){return {WidenUtf8(t.first),WidenUtf8(t.second)};}
// An angle with one decimal, rounded half away from zero; never "-0.0" (LevelTenthsText of d810_level_text.hpp, widened).
std::wstring LevelTenths(double degrees){return WidenUtf8(LevelTenthsText(degrees));}
// The level area of one camera (#440): the first line (one line), up to two lines under it, and the
// dial's line in signed degrees (empty: no dial). Only when the body says near horizontal are the values the one-second circular
// means of the body's values. In every other state of the body (the lens down, no value, the video stopped or late, no data yet)
// nothing of the body's values is shown (no amount, no direction, no word about parallel, no word about the state; the values stay
// in the log): the area shows the tilt against the mat measured from the last pair capture (DrawMatTiltLevel, `lens_down` of the
// presentation), the same whatever the body does, so that a value measured from a picture is not hidden by the body's state.
// Nothing here says the camera is level, straight down or aligned, and no pass colour is used. The shown text is renewed once per
// kLevelRefresh (LevelHoldStep), so a number does not change at every frame.
inline constexpr const wchar_t* kLevelCheckHint=L"図面に対する傾きは映像で確認を。";
inline constexpr int kLevelDialRoom=100; // the right end of the area the dial or the rings take when they are drawn
using LevelPresentation=D810LevelPresentation;
// Replaced only by --level-ui-smoke: the clock Paint reads for the level text of a camera.
std::function<Clock::time_point()> level_paint_clock;
std::array<std::uint64_t,6> Paint(HDC dc,RECT client);
// The width of the text rows: the dial takes the right end of the area only when it is drawn.
constexpr int LevelTextWidthOf(int width,bool dial){return dial?width-kLevelDialRoom:width;}
// The words of the area are made by D810LevelTextOf (d810_level_text.hpp, no window), the same function that any other host that shows the
// body's level calls. Here they are widened, and the window's own hint is put under the note. A row whose mark is `none` (the body's values
// are not shown: lens down, no value, video stopped or late, no data yet) has no words of the body: the area shows the mat's words as it
// does lens down (DrawMatTiltLevel), and `lens_down` says so.
LevelPresentation LevelPresentationFrom(const D810LevelText& row){
    LevelPresentation p;
    p.lens_down=row.mark==LevelTextMark::none;
    p.line_degrees=row.line_degrees;p.reading_shown=row.reading_shown;p.kind=row.kind;
    if(!p.lens_down){p.label=WidenUtf8(row.label);p.note=WidenUtf8(row.note)+kLevelCheckHint;}
    return p;
}
// `visible`: the body's values are there and fresh (D810LevelVisible); when they are not (video stopped or late, no data yet), or
// the body gives no pose, the area shows the mat's words as it does lens down. The body's words stay for near horizontal only.
LevelPresentation LevelPresentationOf(bool visible,const D810LevelReading& reading){return LevelPresentationFrom(D810LevelTextOf(visible,reading));}
// The text of the camera as its values are now, before the once-per-second hold.
LevelPresentation LevelFreshPresentationOf(const Camera& c,Clock::time_point now){
    const bool active=!stopping && !c.done && !c.failed;
    return LevelPresentationFrom(D810LevelTextAt(c.level,active,c.last,now,c.level_history));
}
// The text to show at `now`: the fresh text, held for kLevelRefresh while it keeps showing the same kind of value.
const LevelPresentation& LevelPresentationOf(Camera& c,Clock::time_point now){
    const auto fresh=LevelFreshPresentationOf(c,now);
    return LevelHoldStep(c.level_held,fresh.kind,fresh,now);
}
// True when a ready reading of the body was shown (and, near horizontal with a roll, its dial drawn). `now` is the time of
// this paint; nothing here reads the clock.
// Whether the rings are drawn beside the lines: only when the first line fits in what the rings leave. A narrower area (a window of
// about 1000 pixels) gives the lines the whole width and draws no rings, as the dial is not drawn in a narrow area.
bool MatTiltRingsFit(HDC dc,int width,const std::wstring& first){
    if(width<300)return false;
    SIZE extent{};
    return GetTextExtentPoint32W(dc,first.c_str(),static_cast<int>(first.size()),&extent)!=FALSE && extent.cx<=LevelTextWidthOf(width,true);
}
// Whether the second line of the tilt text may break between two characters. The word break of the system splits "（3.5°）" before the
// unit or the closing bracket, so a number, its unit, a time and the brackets around them are kept in one piece; a closing mark does
// not start a line and an opening bracket does not end one, nor do a small kana, the long vowel mark or a middle dot start one.
// Between other Japanese characters, and after a space, a break is allowed.
bool MatTiltNoteMayBreakBetween(wchar_t before,wchar_t after){
    const auto word_part=[](wchar_t ch){return (ch>=L'0' && ch<=L'9') || (ch>=L'A' && ch<=L'Z') || (ch>=L'a' && ch<=L'z') || ch==L'.' || ch==L':';};
    if(after==L' ')return false;
    if(before==L' ')return true;
    if(before==L'（' || before==L'(' || before==L'「')return false;
    for(const wchar_t closing:{L'°',L'）',L')',L'」',L'。',L'、',L'…',L'%',L'・',L'ー',L'ッ',L'ャ',L'ュ',L'ョ',L'ァ',L'ィ',L'ゥ',L'ェ',L'ォ',
        L'っ',L'ゃ',L'ゅ',L'ょ',L'ぁ',L'ぃ',L'ぅ',L'ぇ',L'ぉ'})if(after==closing)return false;
    return !(word_part(before) && word_part(after));
}
// Whether the second line may break before text[at]: the rule above, and "約 " stays with the number after it.
bool MatTiltNoteMayBreakAt(const std::wstring& text,std::size_t at){
    if(at==0 || at>=text.size())return false;
    if(at>=2 && text[at-1]==L' ' && text[at-2]==L'約')return false;
    return MatTiltNoteMayBreakBetween(text[at-1],text[at]);
}
// The second line broken into rows that fit `width`, at the places MatTiltNoteMayBreakAt allows (greedy, the break written as
// a line feed, a space at the end of a row dropped). A piece wider than the row stays whole and the system breaks it as a last resort.
std::wstring MatTiltNoteBroken(HDC dc,const std::wstring& text,int width){
    const auto width_of=[&](const std::wstring& part){
        auto end=part.size();while(end>0 && part[end-1]==L' ')--end;
        SIZE extent{};return GetTextExtentPoint32W(dc,part.c_str(),static_cast<int>(end),&extent)!=FALSE?static_cast<int>(extent.cx):0;};
    std::wstring broken,row;
    for(std::size_t begin=0;begin<text.size();){
        std::size_t end=begin+1;
        while(end<text.size() && !MatTiltNoteMayBreakAt(text,end))++end;
        const auto piece=text.substr(begin,end-begin);
        if(!row.empty() && width_of(row+piece)>width){
            while(!row.empty() && row.back()==L' ')row.pop_back();
            broken+=row;broken+=L'\n';row.clear();
        }
        row+=piece;begin=end;
    }
    return broken+row;
}
// Lens down: the tilt against the mat of this camera, its two lines and, when the area is wide enough, the rings. Returns whether
// the first line was drawn.
bool DrawMatTiltLevel(HDC dc,int left,int width,const Camera& c,int y_offset){
    const auto record=MatTiltSnapshot(c.alias);
    const auto text=mtd::MatTiltTextOf(record,MatTiltNow());
    const auto words=MatTiltLevelTextsOf(text);
    const bool rings=MatTiltRingsFit(dc,width,words.first);
    const int text_width=LevelTextWidthOf(width,rings);
    const auto colour_of=[&](bool grey){return text.warning?kMatTiltWarningColor:grey?kMatTiltGreyColor:kMatTiltTextColor;};
    const auto old_colour=GetTextColor(dc);
    SetTextColor(dc,colour_of(text.first_grey));
    RECT label{left,104+y_offset,left+text_width,126+y_offset};
    const bool drawn=DrawTextW(dc,words.first.c_str(),-1,&label,DT_LEFT|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS)>0;
    SetTextColor(dc,colour_of(text.second_grey));
    RECT note{left,128+y_offset,left+text_width,170+y_offset};
    if(!words.second.empty()){const auto broken=MatTiltNoteBroken(dc,words.second,text_width);DrawTextW(dc,broken.c_str(),-1,&note,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);}
    SetTextColor(dc,old_colour);
    if(rings)DrawMatTiltFigure(dc,left+width-48,134+y_offset,mtd::MatTiltFigureOf(record));
    return drawn;
}
bool DrawLevel(HDC dc,int left,int width,Camera& c,int y_offset,Clock::time_point now){
    const auto& p=LevelPresentationOf(c,now);
    if(p.lens_down){const bool drawn=DrawMatTiltLevel(dc,left,width,c,y_offset);return p.reading_shown && drawn;}
    const bool dial=p.line_degrees.has_value() && width>=300;
    const int text_width=LevelTextWidthOf(width,dial);
    RECT label{left,104+y_offset,left+text_width,126+y_offset};
    const bool text_drawn=DrawTextW(dc,p.label.c_str(),-1,&label,DT_LEFT|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS)>0;
    RECT note{left,128+y_offset,left+text_width,170+y_offset};
    DrawTextW(dc,p.note.c_str(),-1,&note,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
    if(!dial)return p.reading_shown && text_drawn;
    // Positive roll rotates clockwise in screen coordinates, matching the
    // public driver's RotateTransform. Amber is a reference, never a pass.
    const auto saved=SaveDC(dc);if(!saved)return false;
    SelectObject(dc,GetStockObject(DC_PEN));SelectObject(dc,GetStockObject(NULL_BRUSH));
    SetDCPenColor(dc,RGB(110,110,110));
    const int x=left+width-48,y=134+y_offset;
    bool drawn=Ellipse(dc,x-38,y-28,x+39,y+29)!=FALSE;
    drawn=(MoveToEx(dc,x-35,y,nullptr)!=FALSE) && drawn;
    drawn=(LineTo(dc,x+36,y)!=FALSE) && drawn;
    const double radians=*p.line_degrees*std::numbers::pi/180.;
    const int dx=static_cast<int>(std::lround(32*std::cos(radians))),dy=static_cast<int>(std::lround(32*std::sin(radians)));
    SetDCPenColor(dc,RGB(255,200,90));
    drawn=(MoveToEx(dc,x-dx,y-dy,nullptr)!=FALSE) && drawn;
    drawn=(LineTo(dc,x+dx,y+dy)!=FALSE) && drawn;
    RestoreDC(dc,saved);return drawn && text_drawn;
}
#include "wpd_dual_preview_af_ui.hpp"
// Camera-free rendering contract. Inspect only our own memory bitmap; never
// read the desktop or attach to a camera. Real-frame presentation is separate.
// Made-up level values only (#440): the scenes near horizontal, lens down and no value.
int RunLevelUiSmoke(){
    HDC dc=CreateCompatibleDC(nullptr);if(!dc)return 2;
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=680;info.bmiHeader.biHeight=-180;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;void* bits{};
    auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!bitmap){DeleteDC(dc);return 2;}auto old=SelectObject(dc,bitmap);
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(240,240,240));
    constexpr std::uint32_t kNone=0xffffffffu;
    const auto word=[](double degrees){return static_cast<std::uint32_t>(std::llround(degrees*65536.));};
    const auto sample=[](std::uint32_t roll,std::uint32_t pitch){return D810LevelSample{D810LevelAngleOf(roll),D810LevelAngleOf(pitch),D810LevelAngleOf(0xffffffffu)};};
    const auto ms=[](int count){return std::chrono::milliseconds(count);};
    // The only clock read of this smoke: every scene below is made at, and drawn at, a time derived from it, so a
    // busy machine cannot make a value too old.
    const auto base=Clock::now();
    Camera c;c.frames=1;
    // Frames 40 ms apart ending at t, alternating between the two given samples. The 20 frames span 760 ms (a mean needs
    // 400), so all of them stay inside the one-second window while a scene is checked. Leaves the held text as it is.
    const auto set_history=[&](D810LevelSample first,D810LevelSample second,Clock::time_point t,int count=20){
        c.level_history.Clear();
        for(int i=0;i<count;++i)c.level_history.Add(t-ms(40*(count-1-i)),i%2?second:first);
        c.level=count%2?first:second;c.last=t;
    };
    // A new scene: 5 s later than the last one, with nothing held from it.
    Clock::time_point at=base;
    const auto fill=[&](D810LevelSample first,D810LevelSample second,int count=20){
        at+=std::chrono::seconds(5);c.level_held=LevelHeld<LevelPresentation>{};set_history(first,second,at,count);
    };
    fill(sample(0,word(353.)),sample(0,word(353.)));
    // Realize the Japanese fallback font before checking repeated-draw leaks.
    DrawLevel(dc,12,656,c,0,at);GdiFlush();
    const auto resources=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    unsigned checks{},failures{};auto check=[&](bool ok){++checks;if(!ok){++failures;Log("level_ui_failed_check="+std::to_string(checks));}};
    const auto check_as=[&](bool ok,const char* what){check(ok);if(!ok)Log(std::string("level_ui_failed_what=")+what);};
    const auto clear=[&]{RECT area{0,0,680,180};FillRect(dc,&area,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));};
    const auto amber=[&]{unsigned count{};for(int y=100;y<170;++y)for(int x=580;x<680;++x)if(GetPixel(dc,x,y)==RGB(255,200,90))++count;return count;};
    const auto green=[&]{unsigned count{};for(int y=100;y<170;++y)for(int x=0;x<680;++x){const auto p=GetPixel(dc,x,y);if(GetGValue(p)>GetRValue(p)+40 && GetGValue(p)>GetBValue(p)+40)++count;}return count;};
    const auto draw=[&]{return DrawLevel(dc,12,656,c,0,at);};
    const auto presentation=[&]{return LevelPresentation(LevelPresentationOf(c,at));};
    std::vector<std::wstring> shown;
    const auto keep=[&](const LevelPresentation& p){shown.push_back(p.label);shown.push_back(p.note);};
    const auto no_angle=[](const LevelPresentation& p){ // no degree sign and no digit anywhere: no number was given
        for(const auto& text:{p.label,p.note})for(const wchar_t ch:text)if(ch==L'°' || (ch>=L'0' && ch<=L'9'))return false;
        return true;};
    const std::wstring hint=L"図面に対する傾きは映像で確認を。";
    const std::wstring near_note=L"本体の値の1秒の平均です。精度は未検証。"+hint;
    // Lens down the presentation carries no words of the body's values: the area draws the mat's words (DrawMatTiltLevel). With
    // nothing measured from the mat those are the same whatever the body's values do, and hold no degree sign, digit, direction
    // word or word about parallel.
    const auto mat_words=[&]{const auto t=MatTiltLevelTextsOf(mtd::MatTiltTextOf(MatTiltSnapshot(c.alias),MatTiltNow()));return std::vector<std::wstring>{t.first,t.second};};
    const std::vector<std::wstring> unmeasured_words{L"傾き: まだ測っていません",L"図面を外してマットだけを撮ると、ここに出ます。"};
    const auto body_free=[&](const std::vector<std::wstring>& words){
        for(const auto& text:words){
            for(const wchar_t ch:text)if(ch==L'°' || (ch>=L'0' && ch<=L'9'))return false;
            for(const wchar_t* w:{L"上",L"下",L"左",L"右",L"平行"})if(text.find(w)!=std::wstring::npos)return false;
        }
        return true;};
    const auto down_shown=[&](const LevelPresentation& p){
        const auto words=mat_words();shown.insert(shown.end(),words.begin(),words.end());
        return p.lens_down && p.label.empty() && p.note.empty() && !p.line_degrees && no_angle(p) && words==unmeasured_words && body_free(words);};
    // Near horizontal: the one-second mean with one decimal, and the dial's line from it.
    clear();check(draw());check(GetPixel(dc,600,134)==RGB(255,200,90));check(amber()>=60);check(green()==0);
    {auto p=presentation();keep(p);check(p.label==L"水準器: 左右 0.0° / 前後 -7.0°" && p.note==near_note && p.line_degrees && *p.line_degrees==0. && p.reading_shown);}
    clear();fill(sample(word(89.),0),sample(word(91.),0));check(draw());check(GetPixel(dc,620,110)==RGB(255,200,90));check(GetPixel(dc,600,134)!=RGB(255,200,90));
    {auto p=presentation();keep(p);check(p.label==L"水準器: 左右 90.0° / 前後 0.0°" && p.line_degrees && std::fabs(*p.line_degrees-90.)<1e-6);}
    // The mean, not the newest value: the frames swing 10 degrees either way, the line stays at the middle.
    clear();fill(sample(word(350.),word(359.75)),sample(word(10.),word(0.25)));check(draw());check(GetPixel(dc,600,134)==RGB(255,200,90));
    {auto p=presentation();keep(p);check(p.label==L"水準器: 左右 0.0° / 前後 0.0°" && p.line_degrees && std::fabs(*p.line_degrees)<1e-6);}
    // Roll never measured near horizontal: no number for it and no line.
    clear();fill(sample(kNone,word(358.5)),sample(kNone,word(358.5)));check(draw());check(amber()==0);
    {auto p=presentation();keep(p);check(p.label==L"水準器: 左右 測れません / 前後 -1.5°" && !p.line_degrees);}
    // Roll measured but only in the newest two frames: the same words as for too few values, not "測れません".
    at+=std::chrono::seconds(5);c.level_held=LevelHeld<LevelPresentation>{};c.level_history.Clear();
    for(int i=0;i<20;++i)c.level_history.Add(at-ms(40*(19-i)),i>=18?sample(word(1.),word(0.)):sample(kNone,word(0.)));
    c.level=sample(word(1.),word(0.));c.last=at;
    clear();check(!draw());check(amber()==0);
    {auto p=presentation();keep(p);check(p.label==L"水準器: 値を集めています（1秒の平均）" && p.note==near_note && !p.line_degrees && !p.reading_shown && p.kind==LevelHoldKind::none);}
    // Too few values yet: no number and no line.
    clear();fill(sample(0,0),sample(0,0),5);check(!draw());check(amber()==0);
    {auto p=presentation();keep(p);check(p.label==L"水準器: 値を集めています（1秒の平均）" && p.note==near_note && !p.line_degrees && !p.reading_shown);}
    // Lens pointing down: no pitch number, no line, and no direction number or scatter word either. The text is the same
    // whatever the values do, and the values (ready) are what stands behind it.
    clear();fill(sample(word(44.),kNone),sample(word(46.),kNone));check(draw());check(amber()==0);check(green()==0);
    {auto p=presentation();keep(p);check(down_shown(p) && p.reading_shown && p.kind==LevelHoldKind::downward);}
    // Small scatter, medium scatter, across 0 and 360, values that cancel out, a mean whose scatter is over the old limit.
    const std::vector<std::pair<double,double>> swings{{80.,120.},{350.,10.},{359.5,0.5},{10.,190.},{10.,100.}};
    for(const auto& pair:swings){
        clear();fill(sample(word(pair.first),kNone),sample(word(pair.second),kNone));check(draw());check(amber()==0);
        auto p=presentation();keep(p);check(down_shown(p) && p.reading_shown && p.kind==LevelHoldKind::downward);
    }
    // The last of those: the values are ready and unsettled (a mean exists), yet nothing of them is on the screen.
    {const auto reading=D810LevelReadingOf(c.level_history.Records(),at);
     check(reading.ready && reading.roll && reading.roll->mean_degrees && LevelSteadinessOf(*reading.roll)==LevelSteadiness::unsettled);}
    // Too few values: the same text, but no reading stands behind it.
    clear();fill(sample(word(44.),kNone),sample(word(46.),kNone),5);check(!draw());check(amber()==0);
    {auto p=presentation();keep(p);check(down_shown(p) && !p.reading_shown && p.kind==LevelHoldKind::none);}
    // No value: nothing measured.
    clear();fill(sample(kNone,kNone),sample(kNone,kNone));check(!draw());check(amber()==0);
    {auto p=presentation();keep(p);check(down_shown(p) && !p.reading_shown && p.kind==LevelHoldKind::none);}
    // Stale, stopped and no data show the mat's words too (the same as lens down) and hide every value of the body.
    fill(sample(0,0),sample(0,0));
    clear();c.last=at-std::chrono::seconds(3);check(!draw());check(amber()==0);
    {auto p=presentation();keep(p);check(down_shown(p) && !p.reading_shown);}
    set_history(sample(0,0),sample(0,0),at);
    clear();stopping=true;check(!draw());check(amber()==0);
    {auto p=presentation();keep(p);check(down_shown(p) && !p.reading_shown);}stopping=false;
    clear();c.level.reset();check(!draw());check(amber()==0);
    {auto p=presentation();keep(p);check(down_shown(p) && !p.reading_shown);}

    // The text is renewed once per second. Lens down the text does not depend on the values, so what is checked here is that a
    // change of pose, too few values, a stopped video, a stopped live and missing data each show at once.
    fill(sample(word(44.),kNone),sample(word(46.),kNone));
    const auto t=at;
    check(down_shown(presentation()) && c.level_held.kind==LevelHoldKind::downward);
    const auto at_offset=[&](int after_ms,D810LevelSample first,D810LevelSample second,int count=20){
        at=t+ms(after_ms);set_history(first,second,at,count);return presentation();};
    {auto p=at_offset(400,sample(word(54.),kNone),sample(word(56.),kNone));keep(p);check(down_shown(p));
     p=at_offset(1000,sample(word(80.),kNone),sample(word(120.),kNone));keep(p);check(down_shown(p));
     // The pose changed: shown at once, without waiting out the second.
     p=at_offset(2100,sample(0,word(353.)),sample(0,word(353.)));keep(p);check(p.label==L"水準器: 左右 0.0° / 前後 -7.0°" && p.line_degrees);
     p=at_offset(2200,sample(word(44.),kNone),sample(word(46.),kNone));keep(p);check(down_shown(p) && p.reading_shown && !p.line_degrees);
     // Too few values again: at once.
     p=at_offset(2300,sample(word(44.),kNone),sample(word(46.),kNone),5);keep(p);check(down_shown(p) && !p.reading_shown);
     // The video stopped, the live was stopped, the data went: at once, inside the second of a shown value.
     p=at_offset(2400,sample(word(44.),kNone),sample(word(46.),kNone));keep(p);check(p.reading_shown);
     c.last=at-std::chrono::seconds(3);p=presentation();keep(p);check(down_shown(p) && !p.reading_shown);
     set_history(sample(word(44.),kNone),sample(word(46.),kNone),at);p=presentation();keep(p);check(p.reading_shown);
     stopping=true;p=presentation();keep(p);check(down_shown(p) && !p.reading_shown);stopping=false;
     p=presentation();keep(p);check(p.reading_shown);
     c.level.reset();p=presentation();keep(p);check(down_shown(p) && !p.reading_shown);}
    // Near horizontal: the numbers and the line are held the same way.
    fill(sample(0,word(353.)),sample(0,word(353.)));
    {const auto h=presentation();const auto th=at;
     check(h.label==L"水準器: 左右 0.0° / 前後 -7.0°");
     const auto moved=[&](int after_ms,double roll,double pitch){at=th+ms(after_ms);set_history(sample(word(roll),word(pitch)),sample(word(roll),word(pitch)),at);return presentation();};
     auto p=moved(500,10.,354.);keep(p);check(p.label==h.label && p.line_degrees && *p.line_degrees==0.);
     p=moved(999,10.,354.);keep(p);check(p.label==h.label);
     p=moved(1000,10.,354.);keep(p);check(p.label==L"水準器: 左右 10.0° / 前後 -6.0°" && p.line_degrees && std::fabs(*p.line_degrees-10.)<1e-6);}
    // No text says level, straight down, matching or passed, and none names a direction, a scatter or a value that is unchecked.
    for(const auto& text:shown)for(const wchar_t* word_not_said:{L"真下",L"水平です",L"合っています",L"合格",L"OK",L"ばらつき",L"未確認",L"定まっ",L"揺れ"})check(text.find(word_not_said)==std::wstring::npos);
    // Rounding.
    check(LevelTenths(1.25)==L"1.3" && LevelTenths(-1.25)==L"-1.3" && LevelTenths(-0.04)==L"0.0" && LevelTenths(0.)==L"0.0" && LevelTenths(-179.94)==L"-179.9");
    for(int i=0;i<100;++i){fill(sample(0,0),sample(0,0));check(draw());}
    GdiFlush();check(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS)==resources);
    // Layout at two window widths (default 1400 and 1000, less the frame) with the same actual GDI font as Paint: every first line
    // fits its row, every second part fits two rows, and the dial takes the right end only when it is drawn.
    const auto summary_of=[&](double mean,double spread){CircularSummary s;s.count=20;s.mean_degrees=mean;s.spread_degrees=spread;s.resultant=1.;s.newest=base;return s;};
    const auto reading_of=[&](D810LevelPose pose,bool ready,std::optional<CircularSummary> roll,std::optional<CircularSummary> pitch,bool collecting=false){
        D810LevelReading r;r.pose=pose;r.ready=ready;r.roll=roll;r.pitch=pitch;r.roll_collecting=collecting;return r;};
    using Pose=D810LevelPose;
    const std::vector<LevelPresentation> scenes{
        LevelPresentationOf(true,reading_of(Pose::near_horizontal,true,summary_of(180.1,1.),summary_of(180.1,1.))),
        LevelPresentationOf(true,reading_of(Pose::near_horizontal,true,std::nullopt,summary_of(180.1,1.))),
        LevelPresentationOf(true,reading_of(Pose::near_horizontal,true,std::nullopt,summary_of(180.1,1.),true)),
        LevelPresentationOf(true,reading_of(Pose::near_horizontal,false,std::nullopt,std::nullopt)),
        LevelPresentationOf(true,reading_of(Pose::downward,false,std::nullopt,std::nullopt)),
        LevelPresentationOf(true,reading_of(Pose::downward,true,summary_of(358.6,5.),std::nullopt)),
        LevelPresentationOf(true,reading_of(Pose::downward,true,CircularSummary{20,std::nullopt,0.,std::numeric_limits<double>::infinity(),base},std::nullopt)),
        LevelPresentationOf(true,reading_of(Pose::none,false,std::nullopt,std::nullopt)),
        LevelPresentationOf(false,D810LevelReading{}),LevelPresentationOf(false,D810LevelReading{}),LevelPresentationOf(false,D810LevelReading{})};
    check(scenes[0].line_degrees && !scenes[1].line_degrees && !scenes[2].line_degrees && scenes[2].label==L"水準器: 値を集めています（1秒の平均）");
    for(int i=4;i<=6;++i)check(down_shown(scenes[i]));
    for(int i=7;i<=10;++i)check(down_shown(scenes[i]) && !scenes[i].reading_shown);
    for(const int width:{668,468}){
        LONG widest=0,tallest=0,note_tallest=0;
        for(const auto& scene:scenes){
            const int text_width=LevelTextWidthOf(width,scene.line_degrees.has_value() && width>=300);
            SIZE extent{};check(GetTextExtentPoint32W(dc,scene.label.c_str(),static_cast<int>(scene.label.size()),&extent)!=FALSE && extent.cx<=text_width && extent.cy<=22);
            widest=std::max(widest,extent.cx);tallest=std::max(tallest,extent.cy);
            RECT note{0,0,text_width,0};DrawTextW(dc,scene.note.c_str(),-1,&note,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);check(note.bottom<=42);note_tallest=std::max(note_tallest,note.bottom);
        }
        Log("level_ui_width="+std::to_string(width)+" label_width="+std::to_string(widest)+" height="+std::to_string(tallest)+" note_height="+std::to_string(note_tallest));
    }
    // The tilt against the mat lens down (#440). Made-up values are put into this camera's record the way the measuring thread does.
    // The words drawn are MatTiltTextOf's; the figure is drawn from the same value: a parallel dot inside the inner ring, an arrow to
    // the side of the lean whose tip lies between the rings, the warning colour beyond the range only, grey when old or while a new
    // picture is measured. Every text fits at both widths, and the body's values move none of it.
    {
        namespace mr=a0::m2::render;
        c.alias="CAM-T";
        // The words are made at a made-up moment, 12 minutes after the made-up pictures were taken. The smoke gives the clock back at its end.
        const auto smoke_now=mtd::MatTiltClock::time_point{std::chrono::hours{10}};
        const auto smoke_taken=smoke_now-std::chrono::minutes{12};
        mat_tilt_now_override=smoke_now;
        const auto put=[&](std::optional<mtd::MatTiltResult> value,bool stale=false,bool measuring=false,std::optional<mtd::MatTiltReason> refused=std::nullopt){
            std::lock_guard lock(mat_tilt_mutex);auto& r=MatTiltRecordLocked(c.alias);r=mtd::MatTiltRecord{};
            if(value){const auto token=mtd::BeginMatTilt(r);mtd::SettleMatTilt(r,*value,smoke_taken,token);}
            if(refused){const auto token=mtd::BeginMatTilt(r);mtd::SettleMatTilt(r,mtd::MatTiltRefused(*refused),smoke_now,token);}
            if(stale)mtd::MarkMatTiltMoved(r);
            if(measuring)(void)mtd::BeginMatTilt(r);
        };
        const auto measured=[](double tilt,double x,double y){
            mgst::GridSheetTiltOutcome o;o.refusal=mgst::GridSheetRefusal::none;mgst::GridSheetTilt t;t.tilt_deg=tilt;t.lean_screen_deg={x,y};o.tilt=t;
            return mtd::MatTiltResultOf(o);};
        const int cx=12+656-48,cy=134;
        const auto count=[&](COLORREF colour,auto&& where){unsigned n{};
            for(int y=cy-31;y<=cy+31;++y)for(int x=cx-31;x<=cx+31;++x)if(GetPixel(dc,x,y)==colour && where(x-cx,y-cy))++n;return n;};
        const auto anywhere=[](int,int){return true;};
        const auto text_warning=[&]{unsigned n{};for(int y=100;y<170;++y)for(int x=12;x<cx-40;++x)if(GetPixel(dc,x,y)==kMatTiltWarningColor)++n;return n;};
        const auto drawn_words=[&]{return MatTiltLevelTextsOf(mtd::MatTiltTextOf(MatTiltSnapshot(c.alias),MatTiltNow()));};
        const auto lens_down_draw=[&]{fill(sample(word(44.),kNone),sample(word(46.),kNone));clear();return draw();};
        std::vector<MatTiltLevelTexts> mat_texts;
        const auto words_are=[&](const std::wstring& first,const std::wstring& second){
            const auto w=drawn_words();mat_texts.push_back(w);return w.first==first && w.second==second;};
        // Parallel: a dot, nothing outside the inner ring.
        put(measured(0.25,0.25,0.));check(lens_down_draw());
        check(words_are(L"傾き: テーブルと平行です（0.5° 以内）",L"12 分前の写真で測りました"));
        check(count(kMatTiltTextColor,anywhere)>0);
        check(count(kMatTiltTextColor,[](int dx,int dy){return dx*dx+dy*dy>(kMatTiltInnerRing-1)*(kMatTiltInnerRing-1);})==0);
        check(count(kMatTiltWarningColor,anywhere)==0 && text_warning()==0 && green()==0);
        // Tilted down: the arrow goes below the middle and not above it.
        put(measured(2.0,0.,2.0));check(lens_down_draw());
        check(words_are(L"傾き: 映像の下の方へ 約 2.0°",L"補正できる範囲（3.5°）の内です。12 分前の写真で測りました"));
        check(count(kMatTiltTextColor,[](int,int dy){return dy>kMatTiltInnerRing;})>0);
        check(count(kMatTiltTextColor,[](int,int dy){return dy<-1;})==0);
        check(count(kMatTiltWarningColor,anywhere)==0 && text_warning()==0 && green()==0);
        // Tilted up and to the left: the arrow is in that quarter.
        put(measured(1.5,-1.0,-1.0));check(lens_down_draw());
        check(words_are(L"傾き: 映像の左上の方へ 約 1.5°",L"補正できる範囲（3.5°）の内です。12 分前の写真で測りました"));
        check(count(kMatTiltTextColor,[](int dx,int dy){return dx<-3 && dy<-3;})>0 && count(kMatTiltTextColor,[](int dx,int dy){return dx>1 || dy>1;})==0);
        // Beyond the range, to the right: the warning colour, the head at the outer ring and nothing past it.
        put(measured(4.5,4.5,0.));check(lens_down_draw());
        check(words_are(L"傾き: 映像の右の方へ 約 4.5°",L"補正できる 3.5° を超えています。12 分前の写真で測りました"));
        check(count(kMatTiltWarningColor,[](int dx,int){return dx>=kMatTiltOuterRing-2;})>0);
        check(count(kMatTiltWarningColor,[](int dx,int){return dx>kMatTiltOuterRing+1 || dx<-1;})==0);
        check(text_warning()>0 && count(kMatTiltTextColor,anywhere)==0 && green()==0);
        // Old: grey and dotted, no warning colour even beyond the range.
        put(measured(4.5,4.5,0.),true);check(lens_down_draw());
        check(words_are(L"傾き（古い）: 映像の右の方へ 約 4.5°",L"12 分前の写真を撮った後に、カメラが動いたかもしれません。マットだけを撮り直すと更新します。"));
        check(count(kMatTiltWarningColor,anywhere)==0 && count(kMatTiltTextColor,anywhere)==0 && text_warning()==0 && count(kMatTiltGreyColor,anywhere)>0);
        // A new picture is being measured: the value before it stays, grey.
        put(measured(2.0,0.,2.0),false,true);check(lens_down_draw());
        check(words_are(L"傾き: 写真から測っています…",L"傾き: 映像の下の方へ 約 2.0°（12 分前の写真）"));
        check(count(kMatTiltTextColor,anywhere)==0 && count(kMatTiltGreyColor,anywhere)>0);
        // The last picture was refused: the value before it stays.
        put(measured(2.0,0.,2.0),false,false,mtd::MatTiltReason::mat_too_small);check(lens_down_draw());
        check(words_are(L"傾き: 映像の下の方へ 約 2.0°",L"最後の写真はマットが隠れていたので、前の値（12 分前の写真）のままです。"));
        // Nothing measured, for each reason: the rings only, and no number.
        for(const auto reason:{mtd::MatTiltReason::mat_too_small,mtd::MatTiltReason::lines_unreadable,mtd::MatTiltReason::picture_settings_mismatch,
            mtd::MatTiltReason::picture_unreadable,mtd::MatTiltReason::no_settings}){
            put(std::nullopt,false,false,reason);check(lens_down_draw());
            const auto w=drawn_words();mat_texts.push_back(w);
            check(w.first==(reason==mtd::MatTiltReason::no_settings?L"傾き: 校正の設定が無いので測れません":L"傾き: この写真では測れませんでした") && w.second==WidenUtf8(mtd::MatTiltReasonText(reason)));
            check(count(kMatTiltTextColor,anywhere)==0 && count(kMatTiltWarningColor,anywhere)==0 && count(kMatTiltRingColor,anywhere)>0 && body_free({w.first,w.second}));
        }
        // The body's values move none of it: the same record, the values swinging.
        put(measured(2.0,0.,2.0));
        for(const auto& pair:swings){
            fill(sample(word(pair.first),kNone),sample(word(pair.second),kNone));clear();check(draw());
            const auto w=drawn_words();check(w.first==L"傾き: 映像の下の方へ 約 2.0°" && w.second==L"補正できる範囲（3.5°）の内です。12 分前の写真で測りました");
            check(count(kMatTiltTextColor,[](int,int dy){return dy<-1;})==0);
        }
        // The longest lines there can be: each of the eight directions, fresh and old, with a tilt of one digit, of two digits and at
        // the two lines (where the second line carries the words about the line), while measuring, and with a value kept after a refusal.
        const std::vector<std::pair<double,double>> leans{{0,-1},{1,-1},{1,0},{1,1},{0,1},{-1,1},{-1,0},{-1,-1}};
        for(const auto& lean:leans)for(const double tilt:{0.53,2.0,3.54,12.3}){
            const auto value=measured(tilt,lean.first*tilt,lean.second*tilt);
            for(const int kind:{0,1,2,3}){
                mtd::MatTiltRecord record;const auto token=mtd::BeginMatTilt(record);mtd::SettleMatTilt(record,value,smoke_taken,token);
                if(kind==1)mtd::MarkMatTiltMoved(record);
                if(kind==2){const auto next=mtd::BeginMatTilt(record);mtd::SettleMatTilt(record,mtd::MatTiltRefused(mtd::MatTiltReason::mat_too_small),smoke_now,next);}
                if(kind==3)(void)mtd::BeginMatTilt(record);
                mat_texts.push_back(MatTiltLevelTextsOf(mtd::MatTiltTextOf(record,MatTiltNow())));
            }
        }
        // Widths 1400 and 1000 (less the frame): the rings are drawn at both, every first line fits beside them with 20 pixels to
        // spare (a larger text size or another font must not cut the number and the direction off with an ellipsis), every second
        // line two rows.
        constexpr int kMatTiltFirstLineSpare=20;
        for(const int width:{668,468}){
            LONG widest=0,note_tallest=0;
            for(const auto& w:mat_texts){
                const bool rings=MatTiltRingsFit(dc,width,w.first);check_as(rings,"rings at both widths");
                const int text_width=LevelTextWidthOf(width,rings);
                SIZE extent{};check_as(GetTextExtentPoint32W(dc,w.first.c_str(),static_cast<int>(w.first.size()),&extent)!=FALSE && extent.cx+kMatTiltFirstLineSpare<=text_width && extent.cy<=22,"first line has 20 pixels to spare beside the rings");
                widest=std::max(widest,extent.cx);
                const auto broken=MatTiltNoteBroken(dc,w.second,text_width);
                RECT note{0,0,text_width,0};DrawTextW(dc,broken.c_str(),-1,&note,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);check_as(note.bottom<=42,"second line in two rows");note_tallest=std::max(note_tallest,note.bottom);
                check_as(std::count(broken.begin(),broken.end(),L'\n')<=1,"second line in at most two rows of its own");
            }
            Log("level_ui_mat_width="+std::to_string(width)+" label_width="+std::to_string(widest)+" spare="+std::to_string(LevelTextWidthOf(width,true)-widest)+" note_height="+std::to_string(note_tallest)+" texts="+std::to_string(mat_texts.size()));
        }
        // A number, its unit and its brackets are never torn apart by the break of the second line, at any width: each break the text
        // gets is at a place the rule allows (a row never starts with the unit or a closing mark, never ends with an opening bracket,
        // never ends inside a number or a time), nothing but the spaces at a break is lost, and every row fits unless one piece is wider.
        {
            const auto rows_of=[](const std::wstring& broken){std::vector<std::wstring> rows{L""};for(const wchar_t ch:broken){if(ch==L'\n')rows.emplace_back();else rows.back()+=ch;}return rows;};
            const auto sound=[&](const std::wstring& text,int width){
                if(text.empty())return MatTiltNoteBroken(dc,text,width).empty();
                const auto rows=rows_of(MatTiltNoteBroken(dc,text,width));
                std::size_t pos=0;
                for(std::size_t i=0;i<rows.size();++i){
                    while(pos<text.size() && text[pos]==L' ' && i>0)++pos;
                    if(rows[i].empty() || text.compare(pos,rows[i].size(),rows[i])!=0)return false;
                    pos+=rows[i].size();
                    if(i+1<rows.size() && pos<text.size() && text[pos]!=L' ' && !MatTiltNoteMayBreakAt(text,pos))return false;
                }
                while(pos<text.size() && text[pos]==L' ')++pos;
                return pos==text.size();};
            std::vector<std::wstring> distinct;for(const auto& w:mat_texts)distinct.push_back(w.second);std::sort(distinct.begin(),distinct.end());distinct.erase(std::unique(distinct.begin(),distinct.end()),distinct.end());
            for(int width=120;width<=668;width+=11)for(const auto& t:distinct)check_as(sound(t,width),"second line broken only where allowed");
            check_as(MatTiltNoteMayBreakBetween(L'5',L'°')==false && MatTiltNoteMayBreakBetween(L'°',L'）')==false && MatTiltNoteMayBreakBetween(L'（',L'3')==false &&
                MatTiltNoteMayBreakBetween(L'3',L'.')==false && MatTiltNoteMayBreakBetween(L'1',L':')==false && MatTiltNoteMayBreakBetween(L'の',L'写')==true &&
                MatTiltNoteMayBreakBetween(L'。',L'1')==true && MatTiltNoteMayBreakBetween(L' ',L'を')==true && MatTiltNoteMayBreakBetween(L'°',L' ')==false,"break rule");
            check_as(MatTiltNoteMayBreakBetween(L'マ',L'ッ')==false && MatTiltNoteMayBreakBetween(L'わ',L'・')==false && MatTiltNoteMayBreakBetween(L'ム',L'ー')==false &&
                MatTiltNoteMayBreakBetween(L'し',L'ょ')==false && MatTiltNoteMayBreakAt(L"方へ 約 2.0°",5)==false && MatTiltNoteMayBreakAt(L"方へ 約 2.0°",3)==true &&
                MatTiltNoteMayBreakAt(L"範囲 3.5°",3)==true,"break rule: small kana, marks and the word before a number");
            {const std::wstring kept=L"…映像の下の方へ 約 2.0°（12 分前の写真）";
             bool torn=false;for(int width=60;width<=320;width+=4){const auto broken=MatTiltNoteBroken(dc,kept,width);
                 if(broken.find(L"約\n")!=std::wstring::npos || broken.find(L"約 \n")!=std::wstring::npos)torn=true;}
             check_as(!torn,"the word before a number is not left at the end of a row");}
            // What is drawn is what the rule gives: the second line of the drawing equals the same text broken by the rule and drawn
            // straight, at widths where the rule changes the drawing (and at plain ones).
            put(measured(0.53,0.53,0.));
            const auto texts_here=drawn_words();
            check_as(texts_here.second.find(L"0.5° を少し超えています")!=std::wstring::npos,"the line with the words about the boundary");
            // The areas where the second line drawn by the system's own break (the plain text) differs from the broken text: there the
            // plain text is torn or moved. Some of them are drawn through the real call and compared with the broken text, with two
            // areas where they do not differ.
            const auto text_width_of=[&](int width){return LevelTextWidthOf(width,MatTiltRingsFit(dc,width,texts_here.first));};
            const auto render_note=[&](const std::wstring& text,int text_width){
                clear();RECT note{12,128,12+text_width,170};const auto old_colour=GetTextColor(dc);SetTextColor(dc,kMatTiltTextColor);
                DrawTextW(dc,text.c_str(),-1,&note,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);SetTextColor(dc,old_colour);
                GdiFlush();const auto* px=static_cast<const std::uint32_t*>(bits);std::vector<std::uint32_t> pixels;
                for(int y=128;y<170;++y)for(int x=12;x<12+text_width;++x)pixels.push_back(px[y*680+x]);return pixels;};
            std::vector<int> differing;
            for(int width=220;width<=668;width+=2){
                const int text_width=text_width_of(width);
                if(render_note(texts_here.second,text_width)!=render_note(MatTiltNoteBroken(dc,texts_here.second,text_width),text_width))differing.push_back(width);
            }
            Log("level_ui_mat_widths_the_rule_changes="+std::to_string(differing.size()));
            check_as(!differing.empty(),"some width where the rule changes the drawing");
            std::vector<int> parity_widths;
            {const std::size_t shown=std::min<std::size_t>(differing.size(),6);
             for(std::size_t i=0;i<shown;++i)parity_widths.push_back(differing[i*(differing.size()-1)/std::max<std::size_t>(shown-1,1)]);}
            for(const int plain:{668,468})parity_widths.push_back(plain);
            for(const int width:parity_widths){
                const int text_width=text_width_of(width);
                clear();(void)DrawMatTiltLevel(dc,12,width,c,0);
                GdiFlush();const auto* px=static_cast<const std::uint32_t*>(bits);std::vector<std::uint32_t> drawn;
                for(int y=128;y<170;++y)for(int x=12;x<12+text_width;++x)drawn.push_back(px[y*680+x]);
                check_as(drawn==render_note(MatTiltNoteBroken(dc,texts_here.second,text_width),text_width),"drawn second line equals the broken text");
            }
        }
        // Drawn at the narrower width: the rings are there.
        put(measured(2.0,0.,2.0));fill(sample(word(44.),kNone),sample(word(46.),kNone));clear();
        {const bool fit=MatTiltRingsFit(dc,468,drawn_words().first);check(fit && DrawMatTiltLevel(dc,12,468,c,0));
         unsigned ring{};for(int y=100;y<170;++y)for(int x=0;x<680;++x)if(GetPixel(dc,x,y)==kMatTiltRingColor)++ring;
         check(ring>0);Log(std::string("level_ui_mat_narrow_rings=")+(fit?"1":"0"));}
        for(const auto& w:mat_texts)for(const auto& text:{w.first,w.second})
            for(const wchar_t* word_not_said:{L"真下",L"水平",L"合っています",L"合格",L"OK",L"本体"})check(text.find(word_not_said)==std::wstring::npos);
        // The body's state does not hide a value measured from a picture: the video stopped, the update late, no data yet and no pose
        // show the mat's words and its rings the same as lens down; only the body saying near horizontal shows the body's words.
        put(measured(2.0,0.,2.0));
        const auto mat_area_shown=[&]{
            const auto w=drawn_words();const auto p=presentation();
            return p.lens_down && p.label.empty() && p.note.empty() && !p.line_degrees && !p.reading_shown && w.first==L"傾き: 映像の下の方へ 約 2.0°" &&
                w.second==L"補正できる範囲（3.5°）の内です。12 分前の写真で測りました" && count(kMatTiltTextColor,[](int,int dy){return dy>kMatTiltInnerRing;})>0 && green()==0;};
        fill(sample(0,word(353.)),sample(0,word(353.)));stopping=true;clear();(void)draw();check_as(mat_area_shown(),"video stopped keeps the mat words");stopping=false;
        fill(sample(0,word(353.)),sample(0,word(353.)));c.last=at-std::chrono::seconds(3);clear();(void)draw();check_as(mat_area_shown(),"update late keeps the mat words");
        fill(sample(kNone,kNone),sample(kNone,kNone));clear();(void)draw();check_as(mat_area_shown(),"no pose keeps the mat words");
        fill(sample(0,word(353.)),sample(0,word(353.)));c.level.reset();clear();(void)draw();check_as(mat_area_shown(),"no data keeps the mat words");
        // The body says near horizontal: its words, not the mat's.
        fill(sample(0,word(353.)),sample(0,word(353.)));clear();check(draw());
        {const auto p=presentation();check_as(!p.lens_down && p.label==L"水準器: 左右 0.0° / 前後 -7.0°" && p.reading_shown,"near horizontal shows the body's words");}
        // The age shown is the age of the moment the pair was taken, not of the moment the measuring ended.
        {
            put(std::nullopt);
            MatTiltSource shot{c.alias,{},std::nullopt,smoke_now-std::chrono::minutes{3}};
            mtd::MatTiltMeasurement done;done.result=measured(2.0,0.,2.0);
            std::uint64_t token{},pair{};{std::lock_guard lock(mat_tilt_mutex);auto& entry=MatTiltCameraLocked(c.alias);token=mtd::BeginMatTilt(entry.record);pair=entry.pair;}
            SettleMatTiltSource(shot,done,token,pair);
            const auto r=MatTiltSnapshot(c.alias);
            check_as(r.last && r.last->taken==shot.taken && !r.measuring && drawn_words().second==L"補正できる範囲（3.5°）の内です。3 分前の写真で測りました","age of the shot");
        }
        // The measuring thread gives back the priority it had (a thread of std::async is used again for other work), also when the
        // measuring throws, and it measures at the lowest one.
        {
            MatTiltJob job;
            struct Seen {int before{},inside{},after{};};
            const auto run=[&](bool throws,int own){
                return std::async(std::launch::async,[&job,throws,own]{
                    Seen seen;const HANDLE thread=GetCurrentThread();
                    SetThreadPriority(thread,own);seen.before=GetThreadPriority(thread);
                    RunMatTiltJob(job,[&]{seen.inside=GetThreadPriority(thread);if(throws)throw std::runtime_error("measuring failed");});
                    seen.after=GetThreadPriority(thread);SetThreadPriority(thread,THREAD_PRIORITY_NORMAL);return seen;}).get();};
            for(const int own:{THREAD_PRIORITY_NORMAL,THREAD_PRIORITY_ABOVE_NORMAL})for(const bool throws:{false,true}){
                const auto seen=run(throws,own);
                check_as(seen.before==own && seen.inside==THREAD_PRIORITY_LOWEST,"measuring runs at the lowest priority");
                check_as(seen.after==own,"priority given back");
            }
        }
        // A measuring that fails leaves no camera "measuring": the camera it did not reach says its picture could not be read, and
        // the value before it stays; the one it had settled keeps its result.
        {
            const mgst::GridSheetProfile profile{mr::CameraProjection(mr::CameraIntrinsics(10000,10000,3680,2456),mr::LensDistortion(0,0,0,0,0),
                mr::Matrix3{1,0,0,0,1,0,0,0,1}),7360,4912};
            for(const bool settle_first:{false,true}){
                put(measured(2.0,0.,2.0));
                {std::lock_guard lock(mat_tilt_mutex);auto& other=MatTiltRecordLocked("CAM-U");other=mtd::MatTiltRecord{};}
                QueueMatTilt({MatTiltSource{c.alias,{},profile,smoke_taken},MatTiltSource{"CAM-U",{},profile,smoke_taken}});
                check(mat_tilt_waiting && mat_tilt_waiting->sources.size()==2 && MatTiltSnapshot(c.alias).measuring && MatTiltSnapshot("CAM-U").measuring);
                const auto job=std::move(*mat_tilt_waiting);mat_tilt_waiting.reset();
                RunMatTiltJob(job,[&]{
                    if(settle_first){mtd::MatTiltMeasurement done;done.result=measured(1.0,1.0,0.);SettleMatTiltSource(job.sources[0],done,job.tokens[0],job.pair);}
                    throw std::runtime_error("measuring failed");});
                const auto first_record=MatTiltSnapshot(c.alias),second_record=MatTiltSnapshot("CAM-U");
                check_as(!first_record.measuring && !second_record.measuring && second_record.refused==mtd::MatTiltReason::picture_unreadable && !second_record.last,"failed measuring leaves nothing measuring");
                check_as(settle_first?(first_record.last && first_record.last->result.tilt_deg==1.0 && !first_record.refused)
                                   :(first_record.last && first_record.last->result.tilt_deg==2.0 && first_record.refused==mtd::MatTiltReason::picture_unreadable),"failed measuring keeps the value before");
            }
            // The next pair is queued while the measurement of a pair runs. When that measurement ends, whether it settled both cameras
            // or failed after the first, the cameras keep saying "measuring" (no refusal, nothing said about a picture) until the next
            // pair is measured; the next pair's measurement then settles both.
            for(const bool fails:{false,true}){
                put(measured(2.0,0.,2.0));
                {std::lock_guard lock(mat_tilt_mutex);auto& other=MatTiltRecordLocked("CAM-U");other=mtd::MatTiltRecord{};}
                QueueMatTilt({MatTiltSource{c.alias,{},profile,smoke_taken},MatTiltSource{"CAM-U",{},profile,smoke_taken}});
                const auto first=std::move(*mat_tilt_waiting);mat_tilt_waiting.reset();
                RunMatTiltJob(first,[&]{
                    mtd::MatTiltMeasurement done;done.result=measured(1.0,1.0,0.);
                    SettleMatTiltSource(first.sources[0],done,first.tokens[0],first.pair);
                    QueueMatTilt({MatTiltSource{c.alias,{},profile,smoke_now},MatTiltSource{"CAM-U",{},profile,smoke_now}});
                    if(fails)throw std::runtime_error("measuring failed");
                    SettleMatTiltSource(first.sources[1],done,first.tokens[1],first.pair);});
                {const auto a=MatTiltSnapshot(c.alias),b=MatTiltSnapshot("CAM-U");
                 check_as(a.measuring && b.measuring && !a.refused && !b.refused && drawn_words().first==L"傾き: 写真から測っています…",
                     "the next pair keeps measuring when the pair before it ends");
                 check_as(mat_tilt_waiting && mat_tilt_waiting->sources.size()==2 && mat_tilt_waiting->pair!=first.pair,"the next pair waits");}
                if(!mat_tilt_waiting)continue;
                const auto second=std::move(*mat_tilt_waiting);mat_tilt_waiting.reset();
                RunMatTiltJob(second,[&]{
                    mtd::MatTiltMeasurement done;done.result=measured(3.0,0.,3.0);
                    for(std::size_t i=0;i<second.sources.size();++i)SettleMatTiltSource(second.sources[i],done,second.tokens[i],second.pair);});
                {const auto a=MatTiltSnapshot(c.alias),b=MatTiltSnapshot("CAM-U");
                 check_as(!a.measuring && !b.measuring && !a.refused && !b.refused && a.last && a.last->result.tilt_deg==3.0 && a.last->taken==smoke_now &&
                     b.last && b.last->result.tilt_deg==3.0,"the next pair's measurement settles both cameras");}
            }
        }
        // The body's level header: only near horizontal marks a value old, and no frame of another pose does.
        {
            put(measured(2.0,0.,2.0));
            MatTiltNoteBodyLevel(c.alias,std::nullopt);MatTiltNoteBodyLevel(c.alias,sample(word(44.),kNone));
            check_as(!MatTiltSnapshot(c.alias).stale && MatTiltSnapshot(c.alias).moves==0,"a body not near horizontal does not mark old");
            MatTiltNoteBodyLevel(c.alias,sample(0,word(353.)));
            check_as(MatTiltSnapshot(c.alias).stale && MatTiltSnapshot(c.alias).moves==1 && drawn_words().first==L"傾き（古い）: 映像の下の方へ 約 2.0°","a body near horizontal marks old");
        }
        // A measurement does not start while a capture waits or runs, while the window closes, or while a Live view is still to run
        // again; and the closing window waits for a measurement that runs.
        {
            const bool joined=preview_joined;
            for(int i=0;i<2;++i){cameras[i]=std::make_unique<Camera>();cameras[i]->frames=1;}
            mat_tilt_waiting=MatTiltJob{};
            check_as(MatTiltMayStart(),"a measurement may start when nothing holds it");
            capture_pending=2;check_as(!MatTiltMayStart(),"no measurement while a capture waits");capture_pending.reset();
            {std::promise<CaptureUiOutcome> pending;capture_future=pending.get_future();
             check_as(!MatTiltMayStart(),"no measurement while a capture runs");pending.set_value(CaptureUiOutcome{});check_as(!MatTiltMayStart(),"no measurement before a capture's result is taken");capture_future.get();}
            check(MatTiltMayStart());
            closing=true;check_as(!MatTiltMayStart(),"no measurement while the window closes");closing=false;
            cameras[0]->frames=0;check_as(!MatTiltMayStart(),"no measurement before a Live view runs again");cameras[0]->done=true;check(MatTiltMayStart());cameras[0]->done=false;cameras[0]->frames=1;
            mat_tilt_waiting.reset();check(!MatTiltMayStart());
            mat_tilt_waiting=MatTiltJob{};
            {std::promise<void> running;mat_tilt_future=running.get_future();
             check(!MatTiltMayStart());
             closing=true;preview_joined=true;check_as(!MayDestroyWindow(),"the closing window waits for a measurement");
             running.set_value();check(MayDestroyWindow());mat_tilt_future.get();check(MayDestroyWindow());
             closing=false;check(!MayDestroyWindow());}
            // AdvanceMatTilt, the step the capture's timer calls, with a pair waiting: it starts nothing while a capture waits or runs or
            // the window closes, and starts the pair at once when nothing holds it (the original here cannot be read).
            {
                const mgst::GridSheetProfile profile{mr::CameraProjection(mr::CameraIntrinsics(10000,10000,3680,2456),mr::LensDistortion(0,0,0,0,0),
                    mr::Matrix3{1,0,0,0,1,0,0,0,1}),7360,4912};
                put(measured(2.0,0.,2.0));
                QueueMatTilt({MatTiltSource{c.alias,{},profile,smoke_taken}});
                const auto held=[&]{AdvanceMatTilt();return mat_tilt_waiting.has_value() && !mat_tilt_future.valid() && MatTiltSnapshot(c.alias).measuring;};
                capture_pending=2;check_as(held(),"AdvanceMatTilt starts nothing while a capture waits");capture_pending.reset();
                {std::promise<CaptureUiOutcome> pending;capture_future=pending.get_future();
                 check_as(held(),"AdvanceMatTilt starts nothing while a capture runs");pending.set_value(CaptureUiOutcome{});capture_future.get();}
                closing=true;check_as(held(),"AdvanceMatTilt starts nothing while the window closes");closing=false;
                AdvanceMatTilt();
                check_as(!mat_tilt_waiting && mat_tilt_future.valid(),"AdvanceMatTilt starts the waiting pair");
                if(mat_tilt_future.valid()){mat_tilt_future.wait();AdvanceMatTilt();}
                const auto r=MatTiltSnapshot(c.alias);
                check_as(!mat_tilt_future.valid() && !r.measuring && r.refused==mtd::MatTiltReason::picture_unreadable && r.last && r.last->result.tilt_deg==2.0,
                    "the started pair is measured and its end taken");
                // An exception the measuring thread let out is taken without throwing into the timer.
                std::promise<void> failed;mat_tilt_future=failed.get_future();failed.set_exception(std::make_exception_ptr(std::runtime_error("log failed")));
                bool thrown=false;try{AdvanceMatTilt();}catch(...){thrown=true;}
                check_as(!thrown && !mat_tilt_future.valid(),"an exception of the measuring thread is not thrown into the timer");
            }
            preview_joined=joined;mat_tilt_waiting.reset();
            for(int i=0;i<2;++i)cameras[i].reset();
        }
        // The figure's pen is given back at every draw.
        GdiFlush();const auto mat_resources=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
        for(int i=0;i<60;++i){put(measured(4.5,4.5,0.),i%2==0);check(lens_down_draw());}
        GdiFlush();check(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS)==mat_resources);
        // The measuring thread's own steps, without a picture to measure: a camera without a profile says why at once and is not
        // queued; one with a profile says "measuring" and waits; an original that cannot be read is said so, and the value before it stays.
        {
            const mgst::GridSheetProfile profile{mr::CameraProjection(mr::CameraIntrinsics(10000,10000,3680,2456),mr::LensDistortion(0,0,0,0,0),
                mr::Matrix3{1,0,0,0,1,0,0,0,1}),7360,4912};
            put(measured(2.0,0.,2.0));
            QueueMatTilt({MatTiltSource{c.alias,{},std::nullopt}});
            {const auto r=MatTiltSnapshot(c.alias);check(!mat_tilt_waiting && !r.measuring && r.refused==mtd::MatTiltReason::no_settings && r.last && r.last->result.tilt_deg==2.0);}
            QueueMatTilt({MatTiltSource{c.alias,{},profile}});
            check(mat_tilt_waiting && mat_tilt_waiting->sources.size()==1 && MatTiltSnapshot(c.alias).measuring);
            const auto job=std::move(*mat_tilt_waiting);mat_tilt_waiting.reset();
            MeasureMatTiltSources(job);
            {const auto r=MatTiltSnapshot(c.alias);check(!r.measuring && r.refused==mtd::MatTiltReason::picture_unreadable && r.last && r.last->result.tilt_deg==2.0);}
            // A later pair without settings replaces a pair that waits: the camera says why at once and nothing older is measured.
            QueueMatTilt({MatTiltSource{c.alias,{},profile}});
            check(mat_tilt_waiting.has_value());
            QueueMatTilt({MatTiltSource{c.alias,{},std::nullopt}});
            {const auto r=MatTiltSnapshot(c.alias);
             check_as(!mat_tilt_waiting && !r.measuring && r.refused==mtd::MatTiltReason::no_settings,"a pair without settings replaces the pair that waits");}
            // The body says near horizontal after the pair was queued and before its value comes: the new value is shown old. A pair
            // with no such word from the body gives a value that is not old.
            const auto value_of=[](double tilt){return [tilt](const MatTiltSource&){
                mgst::GridSheetTiltOutcome o;o.refusal=mgst::GridSheetRefusal::none;mgst::GridSheetTilt t;t.tilt_deg=tilt;t.lean_screen_deg={0.,tilt};o.tilt=t;
                mtd::MatTiltMeasurement m;m.outcome=o;m.result=mtd::MatTiltResultOf(o);return m;};};
            for(const bool moved:{true,false}){
                put(measured(2.0,0.,2.0));
                QueueMatTilt({MatTiltSource{c.alias,{},profile,smoke_taken}});
                if(moved)MatTiltBodyMoved(c.alias);
                const auto queued=std::move(*mat_tilt_waiting);mat_tilt_waiting.reset();
                MeasureMatTiltSources(queued,value_of(1.0));
                const auto r=MatTiltSnapshot(c.alias);
                check_as(!r.measuring && r.last && r.last->result.tilt_deg==1.0 && r.stale==moved &&
                    drawn_words().first==(moved?L"傾き（古い）: 映像の下の方へ 約 1.0°":L"傾き: 映像の下の方へ 約 1.0°"),
                    moved?"a body moved while its pair waited marks the new value old":"a value with no move since its pair was queued is not old");
            }
        }
        {std::lock_guard lock(mat_tilt_mutex);mat_tilt_board.clear();}
        mat_tilt_now_override.reset();
        c.alias.clear();
    }
    // Paint reads the clock for a camera's level text after it has taken that camera's lock. A frame that the other camera's worker
    // delivers while this one's pane is being drawn is then never newer than the time the text is made for. The clock below moves
    // 100 ms at each read; the second camera's last frame is 50 ms after the first read.
    {
        const auto paint_base=at+std::chrono::seconds(10);
        for(int i=0;i<2;++i){
            cameras[i]=std::make_unique<Camera>();auto& cam=*cameras[i];
            const auto last=paint_base+(i==0?-ms(50):ms(50));
            for(int k=0;k<20;++k)cam.level_history.Add(last-ms(40*(19-k)),sample(0,word(353.)));
            cam.level=sample(0,word(353.));cam.last=last;cam.frames=1;
        }
        int reads=0;
        level_paint_clock=[&]{return paint_base+ms(100)*reads++;};
        const auto drawn=Paint(dc,RECT{0,0,1400,960});GdiFlush();
        level_paint_clock=nullptr;
        for(int i=0;i<2;++i)check(cameras[i]->level_held.value.label==L"水準器: 左右 0.0° / 前後 -7.0°" && cameras[i]->level_held.kind==LevelHoldKind::horizontal);
        check(drawn[4]==1 && drawn[5]==1 && reads==2);
        for(int i=0;i<2;++i)cameras[i].reset();
    }
    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
    Log("level_ui_checks="+std::to_string(checks)+" failures="+std::to_string(failures)+" camera_operations=0");return failures?1:0;
}
const wchar_t* SettingLabel(D810SettingId id){
    switch(id){
    case D810SettingId::ExposureMode:return L"露出モード";
    case D810SettingId::ShutterSpeed:return L"シャッター速度";
    case D810SettingId::Aperture:return L"絞り";
    case D810SettingId::Iso:return L"ISO感度";
    case D810SettingId::IsoAuto:return L"ISO感度自動制御";
    case D810SettingId::WhiteBalance:return L"ホワイトバランス";
    case D810SettingId::Metering:return L"測光";
    case D810SettingId::ExposureCompensation:return L"露出補正";
    case D810SettingId::PictureControl:return L"ピクチャーコントロール";
    case D810SettingId::ActiveDLighting:return L"アクティブD-ライティング";
    case D810SettingId::ColorSpace:return L"色空間";
    case D810SettingId::VignetteControl:return L"ヴィネットコントロール";
    case D810SettingId::AutoDistortionControl:return L"自動ゆがみ補正";
    case D810SettingId::HighIsoNr:return L"高感度ノイズ低減";
    case D810SettingId::LongExposureNr:return L"長秒時ノイズ低減";
    case D810SettingId::HdrMode:return L"HDR";
    default:return L"";
    }
}
// How the rows of the settings table are laid out below the header. One column of rows at the normal
// height when they fit; otherwise the compact height; otherwise two blocks side by side at the compact
// height. Rows that still do not fit are not drawn (`shown` says how many are).
struct SettingsTableLayout {int row_height{22};int blocks{1};int rows_per_block{0};std::size_t shown{0};};
inline constexpr int kSettingsRowHeight=22,kSettingsCompactRowHeight=20;
SettingsTableLayout LayoutSettingsTable(std::size_t count,int available_height){
    SettingsTableLayout layout;
    const int available=std::max(0,available_height);
    const auto fits=[&](int height){return static_cast<long long>(count)*height<=available;};
    if(fits(kSettingsRowHeight)){layout.rows_per_block=static_cast<int>(count);layout.shown=count;return layout;}
    layout.row_height=kSettingsCompactRowHeight;
    if(fits(kSettingsCompactRowHeight)){layout.rows_per_block=static_cast<int>(count);layout.shown=count;return layout;}
    layout.blocks=2;
    layout.rows_per_block=std::min(static_cast<int>((count+1)/2),available/kSettingsCompactRowHeight);
    layout.shown=std::min<std::size_t>(count,static_cast<std::size_t>(layout.rows_per_block)*2);
    return layout;
}
// The room the row of buttons takes from the bottom of the table: the buttons of a build with the settings write path
// start kD810ButtonRowGap above the bottom of the client area. 0 in a build without that path and while none of the
// buttons that stand in that row is shown.
int SettingsButtonRowReserve(){
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    if(SettingsWriteButtonShown(settings_copy_button) || SettingsWriteButtonShown(settings_reread_button) || SettingsWriteButtonShown(settings_panel_open_button))return kD810ButtonRowGap;
#endif
    return 0;
}
// Top of the first table row, and the layout of the table for a client area whose bottom reserved_bottom is kept free.
int SettingsTableFirstRowY(int client_bottom,int lower_shift){return client_bottom/2+88+lower_shift+34+24;}
SettingsTableLayout LayoutSettingsTableIn(std::size_t count,int client_bottom,int reserved_bottom,int lower_shift){
    return LayoutSettingsTable(count,client_bottom-SettingsTableFirstRowY(client_bottom,lower_shift)-4-reserved_bottom);
}
// Bottom edge of the last row the table draws.
int SettingsTableBottom(std::size_t count,int client_bottom,int reserved_bottom,int lower_shift){
    const auto layout=LayoutSettingsTableIn(count,client_bottom,reserved_bottom,lower_shift);
    return SettingsTableFirstRowY(client_bottom,lower_shift)+layout.rows_per_block*layout.row_height;
}
// The side-by-side table of the two bodies' settings (#416, #427). Display only: nothing here sends a command.
bool DrawSettingsView(HDC dc,RECT client){
    if(!settings_view)return false;
    const int shift=PreviewLowerShift(client.right),top=client.bottom/2+88+shift,left=12;
    const wchar_t* title=L"両台のカメラ設定（読み取り専用・カメラの設定は変えていません）";
    TextOutW(dc,left,top,title,lstrlenW(title));
    const int head_y=top+34,first_y=SettingsTableFirstRowY(client.bottom,shift);
    const auto layout=LayoutSettingsTableIn(settings_view->rows.size(),client.bottom,SettingsButtonRowReserve(),shift);
    const int block_width=(client.right-2*left)/layout.blocks;
    const int label_width=layout.blocks==1?236:std::min(200,block_width/3);
    const int column=std::max<int>(layout.blocks==1?100:60,(block_width-label_width-12)/3);
    const int height=layout.row_height;
    const auto cell=[&](int x,int y,const std::wstring& text,int width){
        RECT area{x,y,x+width-6,y+height};DrawTextW(dc,text.c_str(),-1,&area,DT_LEFT|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
    };
    for(int block=0;block<layout.blocks;++block){
        const int x0=left+block*block_width;
        cell(x0,head_y,L"項目",label_width);cell(x0+label_width,head_y,CameraHeadingText(0),column);cell(x0+label_width+column,head_y,CameraHeadingText(1),column);cell(x0+label_width+2*column,head_y,L"差",column);
    }
    for(std::size_t i=0;i<layout.shown;++i){
        const auto& row=settings_view->rows[i];
        const int block=static_cast<int>(i)/layout.rows_per_block,x0=left+block*block_width;
        const int y=first_y+(static_cast<int>(i)%layout.rows_per_block)*height;
        const bool differs=row.difference==D810Difference::Different;
        SetTextColor(dc,differs?RGB(255,200,90):RGB(240,240,240));
        cell(x0,y,SettingLabel(row.id),label_width);
        cell(x0+label_width,y,WidenUtf8(row.a_text),column);cell(x0+label_width+column,y,WidenUtf8(row.b_text),column);
        cell(x0+label_width+2*column,y,differs?L"差あり":row.difference==D810Difference::Same?L"同じ":L"比較不可",column);
    }
    SetTextColor(dc,RGB(240,240,240));
    return true;
}
// "一致 N／違う M／読めない K". A row that could not be read on either side is counted as not readable,
// never as a match.
std::wstring SettingsCountsText(const D810ComparisonSummary& summary){
    return L"一致 "+std::to_wstring(summary.same)+L"／違う "+std::to_wstring(summary.different)+L"／読めない "+std::to_wstring(summary.unknown);
}
// Folds a finished read into the table and the status line. UI thread only.
void ApplySettingsOutcome(const SettingsReadOutcome& outcome){
    LogSettingsOutcome(outcome);
    settings_close_failed=!outcome.CleanClose();
    SettingsView view;
    view.rows=CompareD810Settings(outcome.cameras[0].read.readings,outcome.cameras[1].read.readings);
    if(settings_close_failed)view.status=L"設定を読んだあとにカメラとの接続を閉じられませんでした。ライブは再開できません。この画面を閉じて、本体・USB接続を確認してください。";
    else if(outcome.Complete()){
        const auto summary=SummarizeD810Comparison(view.rows);
        view.status=L"両台の設定を読みました（読み取りのみ）。"+SettingsCountsText(summary);
        // Said only when no row is different or unreadable. Only the rows of the table were compared.
        if(outcome.EverythingMatches(summary))view.status+=L"。左右が全部一致（表の項目だけ。色温度（K）の値・ピクチャーコントロールの調整値・プリセットWBの中身・WBの微調整は読めず、比べていません）";
        view.status+=L" / 「ライブ再開」を押すと表は消えます。";
    }else{
        view.status=L"設定の読み取りを途中で止めました。読めた項目だけ表示しています。"+SettingsCountsText(SummarizeD810Comparison(view.rows))+L"。";
        for(const auto& camera:outcome.cameras)if(!camera.read.Complete())
            view.status+=L" "+WidenUtf8(camera.read.alias)+L": "+WidenUtf8(camera.read.stop_reason);
    }
    capture_status=view.status;settings_view=std::move(view);
}
void RequestSettingsRead(){
    // The button state is not trusted: every condition is checked again here.
    if(!CanReadSettings() || PanelHoldsLive()){Log("ui_settings_read_refused=1 setting_writes=0");return;}
    review_visible=false;DiscardSettingsView();
    auto stop=std::make_shared<std::atomic<bool>>(false);settings_stop=stop;
    const auto deadline=Clock::now()+std::chrono::seconds(30);
    capture_status=L"両台の設定を読んでいます（読み取りのみ。A を閉じてから B を開きます）…";
    ++settings_reads_started;Log("ui_settings_read_requested=1 setting_writes=0 shutter_commands=0");
    settings_future=std::async(std::launch::async,[ids=registered_ids,stop,deadline,backend=settings_backend]{
        try{ComScope com;return ReadBothSettings(ids,deadline,*stop,backend);}
        catch(const std::exception& error){
            Log(std::string("settings_read_failure: ")+error.what());
            SettingsReadOutcome failed;
            for(int i=0;i<2;++i){failed.cameras[i].read.alias=i==0?"CAM-A":"CAM-B";MarkSettingsUnread(failed.cameras[i],"exception");}
            return failed;
        }
    });
}
// The two rows above the picture of a registered C (#417 LC): what C is drawn with, and the direction of the two cameras so that they
// can be adjusted before the shot (B is the value against A now; A is the value at calibration). Both sentences come from
// live_registration_display.hpp. Without a runtime (its setup failed) C is the fixed mapping and the rows say so. The state row wraps (a
// hand step's sentence, or a refusal in front of it, is longer than one line of a narrow window) and the rows under it move down by what it
// needs (preview_button_layout.hpp, PlanLowerRows).
inline constexpr int kLiveRowsHeight=kLowerOrientationHeight+kLowerStateMinHeight+2*kLowerRowGap;   // what the two rows took from the picture when they did not wrap
struct LiveRowsTexts {std::wstring state,orientation;};
// The state row: what the machine says of the position, and in front of it what the last press or capture said (a refusal, a dropped press), or
// while a check of a hand press runs, that it runs. A hand-set position also says how big one live pixel is in the JPEG's pixels.
// `drawn`: the plan that the picture on the screen was drawn with (merged.drawn_plan; the caller holds merged.mutex).
LiveRowsTexts CurrentLiveRowsTexts(const std::shared_ptr<const FixedPreviewPlan>& drawn){
    std::string state,orientation;
    if(live_runtime){
        const auto status=live_runtime->Status();orientation=status.orientation_line;
        if(LiveHandBusy())state=hand_future.valid()?LiveHandBusyText(hand_queued_presses):LiveHandWaitingText(hand_queued_presses);
        else{
            state=status.state_text;
            // After a restart (or a shot) the screen is drawn with the condition's table until the table of P is baked: say so, so that the row does not
            // describe a position that is not on the screen yet. A pending hand position, an estimate and a failed bake have their own words.
            if(drawn && !live_runtime->DrawnWithPlacement(drawn) && !status.placement.hand_wanted && !status.bake_failed && status.placement.activity==LivePlacementActivity::idle)
                state=LiveNotDrawnYetText()+"\n"+state;
            if(status.placement.source==LivePlacementSource::manual){const auto scale=LiveHandScaleText(LivePixelInOutputPx(drawn));if(!scale.empty())state+="。"+scale;}
        }
    }else{state=LiveRegistrationStartFailedText();orientation=LiveOrientationRowText(LiveOrientationTextsOf(std::nullopt,std::nullopt));}
    if(!live_notice.empty())state=live_notice+"\n"+state;
    return {WidenUtf8(state),WidenUtf8(orientation)};
}
// The height that `text` needs when it wraps at `width` with the font of `dc` (0 for no text).
int WrappedTextHeight(HDC dc,const std::wstring& text,int width){
    if(text.empty() || width<=0)return 0;
    RECT calc{0,0,width,0};
    DrawTextW(dc,text.c_str(),-1,&calc,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX|DT_CALCRECT);
    return static_cast<int>(calc.bottom-calc.top);
}
// Where the note, the state row, the direction row and the picture of C stand for these texts at the width of `client` (from the middle of
// the client area, lower_shift not included). Paint and the layout checks both call this.
LowerRowsPlan LowerRowsOf(HDC dc,const RECT& client,const std::wstring& note,const std::wstring& state,bool registered_rows){
    const int width=static_cast<int>(client.right)-24;
    return PlanLowerRows(WrappedTextHeight(dc,note,width),registered_rows?WrappedTextHeight(dc,state,width):0,registered_rows);
}
// The rows of the last paint (the UI thread paints and reads it): the smokes find the picture of C by it.
LowerRowsPlan last_lower_rows;
int LastPictureTop(const RECT& client){return static_cast<int>(client.bottom)/2+PreviewLowerShift(static_cast<int>(client.right))+last_lower_rows.picture_top;}
void DrawLiveRows(HDC dc,const RECT& client,const LowerRowsPlan& rows,const LiveRowsTexts& texts){
    const int shift=PreviewLowerShift(client.right),middle=client.bottom/2+shift;
    RECT state_rect{12,middle+rows.state_top,client.right-12,middle+rows.state_top+rows.state_height};
    RECT orientation_rect{12,middle+rows.orientation_top,client.right-12,middle+rows.orientation_top+rows.orientation_height};
    DrawTextW(dc,texts.state.c_str(),-1,&state_rect,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
    // The direction is what the person adjusts by: a warmer colour than the notes.
    SetTextColor(dc,RGB(255,224,160));
    DrawTextW(dc,texts.orientation.c_str(),-1,&orientation_rect,DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
    SetTextColor(dc,RGB(240,240,240));
}
// The status text above the row of buttons in the lower half. It ends above the first row of buttons (kLowerStatusBottom <= kLowerButtonsTop).
RECT PreviewStatusRect(const RECT& client){
    RECT rect{12,client.bottom/2+kLowerStatusTop,client.right-12,client.bottom/2+kLowerStatusBottom};
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
    rect.right=std::max<LONG>(rect.left+100,rect.right-300); // leave room for the probe button
#endif
#if defined(A0_ENABLE_WPD_RECALIBRATION)
    rect.right=std::max<LONG>(rect.left+100,rect.right-kRecalEntranceRoom); // leave room for the calibration entrance (#434)
#endif
    return rect;
}
std::array<std::uint64_t,6> Paint(HDC dc,RECT client){
    std::array<std::uint64_t,6> drawn{};
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    settings_write_paint_serial=0; // only a paint that draws a whole confirmation raises it again
#endif
    FillRect(dc,&client,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(240,240,240));
    if(client.right<200 || client.bottom<240)return drawn;
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    const bool panel_over_live=preview_joined && SettingsPanelOpen();
#else
    const bool panel_over_live=false;
#endif
    for(int i=0;i<2;++i){auto& c=*cameras[i];std::lock_guard lock(c.mutex);
        // The clock is read after this camera's lock: the worker sets c.last under the same lock, so a frame that arrives while the
        // other pane is drawn can never be newer than this time. The level text of this camera is renewed against it.
        const auto paint_time=level_paint_clock?level_paint_clock():Clock::now();
        const int pane=client.right/2,left=i*pane+12,top_shift=PreviewTopShift(client.right),top=174+top_shift;
        std::wstring title=CameraHeadingText(static_cast<std::size_t>(i));title+=L"   frames: "+std::to_wstring(c.frames);
        if(c.failed)title+=L"   FAILED";else if(stopping)title+=L"   STOPPED / STOPPING";else if(c.frames)title+=L"   LIVE";else title+=L"   STARTING";
        TextOutW(dc,left,16,title.c_str(),static_cast<int>(title.size()));TextOutW(dc,left,82+top_shift,c.focus_status.c_str(),static_cast<int>(c.focus_status.size()));
        if(!panel_over_live && DrawLevel(dc,left,pane-24,c,top_shift,paint_time))drawn[4+i]=c.frames;
        if(!panel_over_live && !c.pixels.bytes.empty() && Clock::now()-c.last<std::chrono::seconds(2) && !stopping &&
            DrawPixels(dc,c.pixels,left,top,pane-24,client.bottom/2-top-8))drawn[i]=c.frames;
        if(!panel_over_live && drawn[i]==c.frames && !c.pixels.bytes.empty())DrawAfOverlay(dc,c,client,i); // #426: the body's AF frame over the picture
    }
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    if(panel_over_live)DrawSettingsPanel(dc,client); // the settings panel takes the place of both Live areas
#endif
    RECT status_rect=PreviewStatusRect(client);
    DrawTextW(dc,capture_status.c_str(),-1,&status_rect,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    if(preview_joined && settings_write && settings_write->screen->View() && DrawSettingsWrite(dc,client))return drawn; // a confirmation or a result is never under the review
#endif
#if defined(A0_ENABLE_WPD_RECALIBRATION)
    if(DrawRecalibrationScreen(dc,client))return drawn; // the guide, the progress or the result of the calibration takes the place of C (#434)
#endif
    if(review_visible && !review_pixels.bytes.empty()){
        const wchar_t* title=PreviewReviewHeading(review_calibrated);
        const int shift=PreviewLowerShift(client.right);
        TextOutW(dc,12,client.bottom/2+88+shift,title,lstrlenW(title));
        const wchar_t* text=L"現在のライブ映像とは別の撮影結果です。「ライブCに戻す」で切り替えられます";
        TextOutW(dc,12,client.bottom/2+110+shift,text,lstrlenW(text));
        if(DrawPixels(dc,review_pixels,12,client.bottom/2+140+shift,client.right-24,client.bottom/2-155-shift))drawn[3]=1;
        return drawn;
    }
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    if(preview_joined && DrawSettingsWrite(dc,client))return drawn;
#endif
    // Both Live sessions are closed and a read finished: the settings table takes the place of C until Live restarts.
    if(settings_view && preview_joined){DrawSettingsView(dc,client);return drawn;}
    std::lock_guard lock(merged.mutex);
    // The title and the standing note name the kind of C (#401): drawn with the fixed composite condition,
    // not drawn although a condition exists, or the uncalibrated C when there is none.
    std::wstring title,status;
    bool live_rows=false; // #417: two more rows (the state of the registration, the direction of the cameras) for a condition v3
    if(merged.decided && merged.mode==PreviewCMode::fixed_composite){
        title=FixedPreviewTitle(WindowDrawingNow().mount,merged.fixed_plan);   // the orientation C is drawn with (#464 M-12)
        status=merged.position_refusal.empty()?FixedPreviewNote(merged.fixed_plan):merged.position_refusal;
#if defined(A0_ENABLE_WPD_RECALIBRATION)
        // A calibration that was used although its seam could not be checked, or that was not recorded, says so for as long as it is in force
        // (#434). The words are the shared ones of recalibration_text.hpp, the camera program's as well.
        status=RecalibrationMarkStatusPrefix()+status;
#endif
        live_rows=merged.fixed_plan.live!=nullptr;
    }else if(FixedConditionPresent()){
        title=FixedPreviewUnavailableTitle(fixed_source);
        status=merged.decided?merged.position_refusal:L"固定の合成条件を確認しています…";
    }else{
        title=PreviewMergeTitle(mount_orientation,merged.overlap_pixels,merged.vertical_pixels);
        status=std::wstring(kUncalibratedPreviewNotice)+L" / "+merged.alignment_status;
    }
    const int shift=PreviewLowerShift(client.right);
    // The room of the note and of the state row is what their text needs at this width, so that neither is cut and neither covers the row under it.
    const bool show_rows=live_rows && !stopping;
    LiveRowsTexts rows_texts;
    if(show_rows)rows_texts=CurrentLiveRowsTexts(merged.drawn_plan);
    const auto rows=LowerRowsOf(dc,client,status,rows_texts.state,show_rows);
    last_lower_rows=rows;
    TextOutW(dc,12,client.bottom/2+88+shift,title.c_str(),static_cast<int>(title.size()));
    RECT status_line{12,client.bottom/2+shift+rows.note_top,client.right-12,client.bottom/2+shift+rows.note_top+rows.note_height};
    DrawTextW(dc,status.c_str(),-1,&status_line,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
    // The picture of C starts lower by the rows that are drawn above it; every other C keeps its place.
    const int picture_top=client.bottom/2+shift+rows.picture_top,picture_height=client.bottom-kLowerPictureBottomMargin-picture_top;
    if(show_rows)DrawLiveRows(dc,client,rows,rows_texts);
    if(!stopping && merged.rendered_revision==merged.revision && !merged.pixels.bytes.empty() && PreviewPairFresh(Clock::now(),merged.source_a,merged.source_b)){
        if(DrawPixels(dc,merged.pixels,12,picture_top,client.right-24,picture_height)){
            drawn[2]=merged.frames;
            if(merged.decided && merged.mode==PreviewCMode::fixed_composite && merged.show_seam)
                DrawSeamLine(dc,FitPixels(merged.pixels,12,picture_top,client.right-24,picture_height),merged.pixels,merged.seam_column);
        }
    }else{const auto text=stopping?L"C: ライブビュー停止中です":merged.error.empty()?L"C: 両方の新しいフレームを待っています":merged.error.c_str();TextOutW(dc,12,picture_top+5,text,lstrlenW(text));}
    return drawn;
}
// A row of a capture that is asked for or running, with the presses that it does not take in (said on the line after it).
std::wstring WithCaptureUnenteredAsk(std::wstring row){
    if(capture_unentered_presses)row+=L"\n"+WidenUtf8(LiveCaptureUnenteredAskText(capture_unentered_presses));
    return row;
}
#if defined(A0_ENABLE_WPD_LIVE_FRAME_RECORD)
// #309 stage 1a: the last Live View frame that each body's worker has published, in stored order (not turned, not reduced), with the
// frame count, the age of the frame and the body's header words. Each body's own mutex is taken alone, as SnapshotLivePair does (never inside
// merged.mutex), and the pixels are copied out before they are converted. Sends nothing to a body. Absent when either body has no frame.
std::optional<LiveFramePairSnapshot> TakeLiveFramePair(){
    LiveFramePairSnapshot snapshot;snapshot.pressed=Clock::now();
    for(size_t i=0;i<2;++i){
        auto& c=*cameras[i];auto& out=snapshot.cameras[i];Pixels pixels;
        {std::lock_guard lock(c.mutex);
            if(c.pixels.bytes.empty())return std::nullopt;
            pixels=c.pixels;out.alias=c.alias;out.frame_count=c.frames;out.header=c.af.frame;
            out.age_ms=std::max<std::int64_t>(0,std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-c.last).count());}
        if(!pixels.width || !pixels.height || pixels.bytes.size()!=static_cast<size_t>(pixels.width)*pixels.height*4)return std::nullopt;
        out.frame.width=pixels.width;out.frame.height=pixels.height;out.frame.bgr.resize(static_cast<size_t>(pixels.width)*pixels.height*3);
        for(size_t from=0,to=0;from<pixels.bytes.size();from+=4,to+=3)std::copy_n(pixels.bytes.data()+from,3,out.frame.bgr.data()+to);
    }
    return snapshot;
}
#endif
// Enabled only together with the product Agent's operator confirmation in S3-E.
inline constexpr bool window_uses_camera_hold_records=true;
// The real window alone has a lease. Its camera-free smoke modes must not read local hold or registration records.
const HardwareProcessLease* window_capture_lease=nullptr;

std::wstring WindowCaptureHoldText(const CameraHolds& holds){
    namespace text=capture_stage_text;
    if(!holds.holds_readable)
        return WidenUtf8(text::DescribeStateReason(text::StateReason::HoldRecordUnreadable))+
            L"。撮影用アプリの準備の画面を確認してください。";
    std::wstring lines;
    for(const auto& hold:holds.holds){
        const auto cause=hold.cause?std::optional{static_cast<text::HoldCause>(*hold.cause)}:std::nullopt;
        const auto recovery=hold.recovery==CameraHoldRecovery::power_cycle_and_card_check?
            text::HoldRecovery::PowerCycleAndCardCheck:text::HoldRecovery::Standard;
        const auto rendered=text::DescribeHold(static_cast<text::HoldKind>(hold.kind),cause,
            hold.alias?std::string_view(*hold.alias):std::string_view{},recovery);
        if(!rendered)continue;
        if(!lines.empty())lines+=L"\n";
        lines+=WidenUtf8(rendered->result_rows[0].text)+L"\n"+WidenUtf8(rendered->result_rows[1].text);
    }
    if(!holds.holds.empty())
        lines+=std::wstring(lines.empty()?L"":L"\n")+L"撮影用アプリの準備の画面で止めを確認してください。";
    return lines;
}

std::wstring WindowCaptureHoldRefusal(){
    if constexpr(window_uses_camera_hold_records){
        if(!window_capture_lease)return {};
        try{
            const auto digest=ReadCaptureRegistrationDigest();
            if(digest){
                CameraHoldSession session;
                const auto location=record_store::HoldsLocation::From(record_store::TrustedRecordRoot::ForKnownFolder());
                return WindowCaptureHoldText(ReadPreviewCaptureHolds(session,location,*digest));
            }
        }catch(...){}
        return WindowCaptureHoldText({});
    }
    return {};
}

void RequestCapture(int index,std::wstring* hold_refusal=nullptr){
    if(camera_end_restart_smoke)return; // This explicit lifecycle test never exposes.
    if(settings_future.valid())return; // No exposure while the settings are being read.
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    if(!SettingsWriteAdmitsCapture())return; // a settings write not confirmed holds every capture (ADR-0038 decision 8)
#endif
    if(index<0 || index>2 || !CanFocus(*cameras[0]) || !CanFocus(*cameras[1]))return;
    if(const auto hold=WindowCaptureHoldRefusal();!hold.empty()){
        capture_status=hold;
        if(hold_refusal)*hold_refusal=hold;
        return;
    }
    if(index==2){std::lock_guard lock(merged.mutex);
        // C without a picture because the fixed condition cannot be applied (#401) does not stop the pair capture:
        // the saved pair needs no picture of C, and its own composite step reports the same reasons (#400).
        const bool no_picture_by_condition=merged.decided && merged.mode==PreviewCMode::unavailable;
        if((merged.pixels.bytes.empty() && !no_picture_by_condition) || merged.rendered_revision!=merged.revision || !PreviewPairFresh(Clock::now(),merged.source_a,merged.source_b))return;
        // The orientation that C is drawn with (#464 M-12): the condition's for a condition v3, so that the capture's composite takes the pictures
        // as the condition says (CheckRegisteredFrames) when the mount orientation says otherwise; the mount orientation without one.
        pending_geometry={merged.source_width,merged.source_height,merged.overlap_pixels,merged.vertical_pixels,merged.revision,WindowDrawingNow().mount};
        pending_condition_sha256=ConditionFileSha256();   // the capture composes with the condition file, whatever the live view is drawn with (#463)
        // The position that C is drawn with goes to the capture (#437): it is taken here, under the same lock that the picture's plan is read under, and
        // only when the screen is drawn with it. A screen that is not drawn with it yet starts nothing and says what to do. A condition that C cannot be
        // drawn with (no picture) has no position to give.
        pending_confirmed.reset();
        capture_unentered_presses=0;capture_unentered_one_camera=false;   // nothing of a capture before is carried (a pair with no picture of C has none of its own)
        if(!no_picture_by_condition && !BeginLiveCapture(merged.drawn_plan))return;
    }
#if defined(A0_ENABLE_WPD_LIVE_FRAME_RECORD)
    // The pair capture is admitted and merged.mutex is released: the frames the bodies hold now, before the Lives stop (#309 stage 1a).
    pending_live_frames.reset();
    if(index==2)pending_live_frames=TakeLiveFramePair();
#endif
    capture_stop_requested=false;review_visible=false;capture_deadline=Clock::now()+std::chrono::seconds(180);
    if(index!=2)DropWaitingHandPressesForOneCamera();
    capture_pending=index;
    capture_status=WithCaptureUnenteredAsk(index==0?L"Aを撮影する準備中：両Liveを停止しています…":index==1?L"Bを撮影する準備中：両Liveを停止しています…":L"両台撮影・確認用JPEG Mergeの準備中：両Liveを停止しています…");
    stopping=true;ClearMerge();Log("ui_capture_requested="+std::to_string(index)+" both_live_stop_required=1");
}
// A camera-free smoke supplies its synthetic pair. The real capture is selected separately and goes through its own admission.
std::function<VerifiedStillPair(const std::array<std::wstring,2>&,Clock::time_point)> pair_capture_backend;
std::optional<std::filesystem::path> pair_settings_folder_override,pair_review_root_override;
// Only --pair-v3-ui-smoke sets this: it changes the report that was just written (it takes the path of the report), to see what a report that cannot be read back does.
std::function<void(const std::filesystem::path&)> pair_report_tamper_override;
template<class Capture,class Facts>
auto CaptureWithWindowHolds(Capture&& capture,Facts&& facts,const HoldClearedCallback& cleared={}){
    using Result=std::invoke_result_t<Capture&>;
    if(!window_capture_lease)return PreviewHeldCapture<Result>{};
    if constexpr(window_uses_camera_hold_records){
        try{
            const auto digest=ReadCaptureRegistrationDigest();
            if(digest){
                CameraHoldSession session;
                const auto location=record_store::HoldsLocation::From(record_store::TrustedRecordRoot::ForKnownFolder());
                return RunPreviewHeldCapture(session,location,*digest,std::forward<Capture>(capture),std::forward<Facts>(facts),cleared);
            }
        }catch(...){}
        return PreviewHeldCapture<Result>{};
    }else{
        return PreviewHeldCapture<Result>{HeldPairCaptureResult::completed,capture(),{true,{}}};
    }
}

template<class Result>
void SetWindowCaptureHoldStatus(CaptureUiOutcome& outcome,const PreviewHeldCapture<Result>& capture){
    outcome.hold_status=WindowCaptureHoldText(capture.holds);
    if(outcome.hold_status.empty() && (capture.status==HeldPairCaptureResult::record_unwritable ||
        capture.status==HeldPairCaptureResult::hold_finalization_failed))
        outcome.hold_status=L"撮影を止める記録を確かめられません。撮影用アプリの準備の画面を確認してください。";
}

auto CaptureWindowPair(const std::array<std::wstring,2>& ids,Clock::time_point deadline,EvidenceWriter& evidence){
    if(!window_capture_lease && pair_capture_backend)
        return PreviewHeldCapture<VerifiedStillPair>{HeldPairCaptureResult::completed,pair_capture_backend(ids,deadline),{true,{}}};
    return CaptureWithWindowHolds([&]{return CaptureStillPairShutterFirst(ids,deadline);},
        [](const VerifiedStillPair& pair){return PreviewHoldFacts(pair);},
        [&](const HoldClearedEvent& event){evidence.RecordState("pair","HoldCleared",event.alias);});
}

CaptureUiOutcome CaptureWindowSingle(const std::wstring& id,std::size_t index,Clock::time_point deadline){
    if(!window_capture_lease)return {};
    const auto& alias=kPreviewCaptureHoldAliases.at(index);
    if constexpr(window_uses_camera_hold_records){
        std::optional<StillLane> lane;
        const auto capture=CaptureWithWindowHolds([&]{return RunStillOnce(id,alias,true,deadline,false,nullptr,&lane);},
            [&](const VerifiedStillOriginal& original){return PreviewHoldFacts(original,index);},
            [&](const HoldClearedEvent& event){if(lane)lane->RecordCaptureHoldCleared(event.alias);});
        CaptureUiOutcome outcome;
        SetWindowCaptureHoldStatus(outcome,capture);
        if(capture.capture)outcome.capture=*capture.capture;
        return outcome;
    }else{
        return {SaveStillOnce(id,alias,true,deadline),{}};
    }
}

// How a pair that did not complete is put into the outcome (#430): out of focus, whether the preflight stopped it before either shutter,
// what each body answered, and the image notices a body left. The pair capture and the calibration's pair capture both call this, so the
// status row (AdvanceCapture) says the same thing for the same failure. The caller then throws pair.error.
void RecordIncompletePair(CaptureUiOutcome& result,const VerifiedStillPair& pair){
    result.capture.out_of_focus=pair.out_of_focus;result.preflight_refused=!pair.shutter_dispatched[0] && !pair.shutter_dispatched[1];
    result.preflight_status=DescribeStillPairPreflightRefusal(pair);result.late_object_status=DescribeStillPairLateObjects(pair);
}
#if defined(A0_ENABLE_WPD_LIVE_FRAME_RECORD)
// #309 stage 1a: writes the frames taken when the pair capture was pressed into the capture's run folder, after both originals are saved,
// and says so in one log line (no path, no identifier). Never throws and never changes the capture's result: a failure is the line
// "live_frame_record saved=0 reason=<tag>" and the capture goes on. Not retried.
void RecordLiveFrames(const std::optional<LiveFramePairSnapshot>& frames,const std::filesystem::path& run_root,const std::array<std::string,2>& original_sha256,
    const std::optional<std::string>& condition_sha256,a0::m2::experimental::MountOrientation orientation){
    try{
        if(!frames){Log(LiveFrameRecordLogLine({false,"no_frame"},nullptr,0));return;}
        const auto elapsed=std::max<std::int64_t>(0,std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-frames->pressed).count());
        const auto result=WriteLiveFramePair(run_root,*frames,original_sha256,condition_sha256,a0::m2::experimental::MountOrientationName(orientation),elapsed);
        Log(LiveFrameRecordLogLine(result,&*frames,elapsed));
    }catch(...){try{Log("live_frame_record saved=0 reason=error");}catch(...){}}
}
#endif
// #437: the pair capture of this window declares that its live view takes a position corrected from the photos. The live position machine accepts
// a capture at the level photo-corrected, the session that the window starts after the shot draws it, and no pair capture is admitted until it is
// drawn (or dropped and said). The agreement of the live table and the next capture for such a position is m2_live_capture_agreement_contracts.
// A constant of the code: never read from a file, an environment variable or the screen. No other caller declares it (the calibration does not).
inline constexpr bool window_live_takes_photo_correction=true;
// The composite of a pair of this window, from the selected condition and a request: the one call that gives the window's declaration of the
// photo correction (above). The pair capture (SavePairReview) and the decided pair of a calibration (wpd_recalibration_ui.hpp) both make their
// composite here, so that both are made the same way.
PairCompositeOutcome ComposeWindowPair(const a0::m2::experimental::FixedCompositeSelection& selection,const a0::m2::experimental::StillReviewRequest& request,
    std::optional<a0::m2::experimental::ConfirmedPosition> confirmed_position,bool composite_survives_deadline){
    auto composed=ComposePairWithSelection(selection,request,merge_policy,std::move(confirmed_position),composite_survives_deadline,window_live_takes_photo_correction);
    return composed;
}
CaptureUiOutcome SavePairReview(const std::array<std::wstring,2>& ids,ReviewGeometry geometry,Clock::time_point deadline,
    std::optional<a0::m2::experimental::ConfirmedPosition> confirmed_position=std::nullopt
#if defined(A0_ENABLE_WPD_LIVE_FRAME_RECORD)
    ,const std::optional<LiveFramePairSnapshot>& live_frames=std::nullopt
#endif
    ,const std::optional<ComposeMark>& compose_mark=std::nullopt
    ){
    CaptureUiOutcome result;
    const auto root=pair_review_root_override?*pair_review_root_override:WpdAppDataFolder()/"wpd-pair-reviews";
    EvidenceWriter evidence(root,NewRunId(),"wpd-uncalibrated-pair-review");
    const auto review_directory=evidence.RunRoot()/"review";
    // True from the moment both originals are on disk. A throw after that is a composite that was not made, never a lost capture.
    bool originals_saved=false;
    // True when the condition in force is a registered one (v3): its composite is not stopped by the deadline once the originals are saved, so the
    // deadline is never the reason of a failure of that composite.
    bool composite_survives_deadline=false;
    try{
        evidence.RecordState("pair","BothLiveViewsClosed");
        // Read first and on every capture, so a condition made between captures is used. The v1 (similarity) and
        // v2 (lens-aware, with its profile) records share the file name; the schema decides (#405 W4). A v3 record is the
        // revision in force in the revisions folder beside it (#417); a v1 or v2 file together with a revision is condition-invalid.
        auto condition_file=WpdPhase0Folder()/a0::m2::experimental::kFixedCompositeConditionName;
        if(pair_settings_folder_override)condition_file=*pair_settings_folder_override/a0::m2::experimental::kFixedCompositeConditionName;
        const auto selection=a0::m2::experimental::SelectFixedComposite(condition_file,[](const std::vector<unsigned char>& bytes){return a0::phase0::Sha256Hex(bytes);});
        if(!selection.loaded && selection.reason!=a0::m2::experimental::FixedCompositeSkip::condition_absent)Log("pair_fixed_composite_condition_unusable reason="+std::string(a0::m2::experimental::FixedCompositeSkipCode(selection.reason))+" detail="+RedactPaths(selection.detail));
        composite_survives_deadline=selection.loaded && std::get_if<a0::m2::experimental::LoadedFixedCompositeConditionV3>(&*selection.loaded)!=nullptr;
        // #389: both shutters precede either import, all under this one deadline.
        const auto held=CaptureWindowPair(ids,deadline,evidence);
        SetWindowCaptureHoldStatus(result,held);
        if(!held.capture)return result;
        const auto& pair=*held.capture;
        if(!pair.published){RecordIncompletePair(result,pair);throw std::runtime_error(pair.error);}
        const auto& a=pair.originals[0];const auto& b=pair.originals[1];
        result.pair_originals_published=true;
        result.camera_deadline_passed=!pair.complete && Clock::now()>=deadline;
        result.capture={pair.complete,a.closed && b.closed,a.path,a.bytes,a.sha256,{}};
        result.originals={a.path,b.path};originals_saved=true;
        result.mat_tilt_sources=MatTiltSourcesOf(selection,result.originals,Clock::now()); // measured after the composite step (#440)
#if defined(A0_ENABLE_WPD_LIVE_FRAME_RECORD)
        // Before the composite, so that a composite that fails or is skipped leaves the record as it is. The condition's hash is the one of
        // the file in force (any version); absent when no condition was loaded.
        RecordLiveFrames(live_frames,evidence.RunRoot(),{a.sha256,b.sha256},
            selection.loaded?std::optional<std::string>(std::visit([](const auto& loaded){return loaded.file_sha256;},*selection.loaded)):std::nullopt,geometry.orientation);
#endif
        // A late camera cleanup never stops an otherwise supported composite. The registered
        // writer keeps the original deadline to drop costly correction and inspection stages.
        const auto review_deadline=result.camera_deadline_passed && !composite_survives_deadline?Clock::time_point::max():deadline;
        a0::m2::experimental::StillReviewRequest request{a.path,b.path,review_directory,a.sha256,b.sha256,evidence.RunId(),geometry,review_deadline};
        // #400: geometry and seam come from the fixed composite condition beside the
        // merge policy. Its absence or damage never stops the capture: the originals
        // are kept and only the composite is skipped, with the reason on screen.
        // v1, v2 or v3 by the selected record (pair_review_registration.hpp). The v3 composite takes the deadline of this capture as
        // the time left for its stages: the 180-second window is the one RequestCapture set and is not extended here.
        namespace m2e=a0::m2::experimental;
        auto composed=ComposeWindowPair(selection,request,std::move(confirmed_position),composite_survives_deadline);
        result.review=std::move(composed.review);result.composite_detail=composed.detail;
        const auto skip=composed.skip;
        if(!result.review){
            result.composite_skip=skip;
            evidence.RecordState("pair","OriginalsSavedCompositeSkipped",{},m2e::FixedCompositeSkipCode(*skip));
            Log("pair_composite_skipped=1 reason="+std::string(m2e::FixedCompositeSkipCode(*skip))+" originals_saved=2 calibrated=0");
            return result;
        }
        // The report is read back from the file, and from here on the composite is described by what was read: the status row, the log and the
        // position that the live C takes after the shot. A report that is not there leaves a JPEG without one: that ends as every failure after
        // the originals were saved does (the JPEG is removed, the originals stay), and no position is applied. A report that is there and cannot
        // be read back (or has no registration record) leaves a composite that was made and is not confirmed: it is kept and said so, its record
        // is not used, and no position is applied.
        // The placement the report records (v14 only): the names of the cameras in the position's line follow it.
        std::optional<a0::m2::experimental::CompositePlacement> saved_placement;
        if(result.review->fixed_composite_registration){
            if(pair_report_tamper_override)pair_report_tamper_override(result.review->report);
            std::error_code report_error;
            const auto report_status=std::filesystem::status(result.review->report,report_error);
            if(report_status.type()==std::filesystem::file_type::not_found || report_error==std::errc::no_such_file_or_directory)
                throw std::runtime_error("the saved report is not there");
            try{
                const auto saved=a0::m2::experimental::LoadSavedStillReview(result.review->report);
                if(!saved.fixed_composite_registration)throw std::runtime_error("the saved report holds no registration record");
                result.review->fixed_composite_registration=saved.fixed_composite_registration;
                saved_placement=saved.placement;
            }catch(const std::exception& error){
                result.report_unverified=true;result.review->fixed_composite_registration.reset();
                Log("pair_review_report_unverified=1 files_retained=1 position_given_to_live=0 reason="+ErrorSummary(error));
            }
        }
        // The composite and its report are both written and verified: a window that closed meanwhile does not undo them (owner's
        // decision). The row says the window was passed; the gate is not_run when it had no time.
        if(result.review->deadline_passed || Clock::now()>=deadline){result.deadline_passed=true;Log("pair_review_after_deadline=1 files_retained=1");}
        const auto review_bytes=std::filesystem::file_size(result.review->jpeg);
        result.capture.path=result.review->jpeg;
        result.capture.bytes=review_bytes;
        result.capture.sha256=result.review->sha256;
        evidence.RecordState("pair","UncalibratedReviewReady");
        Log("pair_review_saved=1 width="+std::to_string(result.review->width)+" height="+std::to_string(result.review->height)+" mount_orientation="+a0::m2::experimental::MountOrientationName(geometry.orientation)+" originals_rotated=0 calibrated=0");
        // A composite made on an unchecked calibration says so: on the row of its result (SavedCaptureStatus), in the capture's record and in the log.
        // The state was fixed when the capture began; only the registered composite (a condition v3) has one.
        if(composite_survives_deadline && compose_mark && compose_mark->row){
            result.composed_on_unchecked=*compose_mark->row;
            try{evidence.RecordState("pair","ComposedOnUncheckedCalibration",{},compose_mark->state_code);}catch(const std::exception&){}
            Log("pair_composed_on_unchecked=1 mark_state="+compose_mark->state_code);
        }
        if(const auto& fixed=result.review->fixed_composite){std::ostringstream line;line.imbue(std::locale::classic());
            line<<"pair_review_fixed_composite seam_column="<<fixed->seam_column<<" seam_origin="<<fixed->seam_origin<<" scale_status="<<a0::m2::experimental::FixedScaleStatusCode(fixed->scale.status)
                <<" scale_reason="<<a0::m2::experimental::FixedScaleReasonCode(fixed->scale.reason)<<" applied_scale="<<fixed->scale.applied_scale<<" limit_percent="<<fixed->scale.limit_percent
                <<" policy_check="<<a0::m2::experimental::FixedPolicyCheckCode(fixed->policy_limit.check)<<" estimate_ms="<<result.review->alignment_milliseconds<<" quality_accepted=0";Log(line.str());}
        if(const auto& lens=result.review->fixed_composite_lens){std::ostringstream line;line.imbue(std::locale::classic());
            line<<"pair_review_fixed_composite_lens seam_column="<<lens->seam_column<<" seam_origin="<<lens->seam_origin<<" scale_status="<<a0::m2::experimental::FixedScaleStatusCode(lens->scale.status)
                <<" scale_reason="<<a0::m2::experimental::FixedScaleReasonCode(lens->scale.reason)<<" applied_scale="<<lens->scale.applied_scale<<" limit_percent="<<lens->scale.limit_percent
                <<" used_tiles="<<lens->scale.used_tiles<<" policy_check="<<a0::m2::experimental::FixedPolicyCheckCode(lens->policy_limit.check)<<" estimate_ms="<<result.review->alignment_milliseconds<<" quality_accepted=0";Log(line.str());}
        if(const auto& seam=result.review->blend;seam && !result.report_unverified){std::ostringstream line;line.imbue(std::locale::classic());
            line<<"pair_review_blend method="<<(result.review->fixed_composite || result.review->fixed_composite_lens || result.review->fixed_composite_registration?"fixed-seam":"seam-cut")<<" seam_x="<<seam->summary.x_minimum<<".."<<seam->summary.x_maximum<<" ratio="<<seam->ratio_minimum<<".."<<seam->ratio_maximum
                <<" saturation_limited="<<seam->saturation_limited_pixels<<" ms="<<result.review->blend_milliseconds<<" quality_accepted=0";Log(line.str());}
        // v8 (#417): the level, the pose of B and the paper surface, the gate, every warning and the time of each stage. No path and
        // no camera identifier is in these lines.
        // The lines of the capture are written from the report as it is on disk (it was read back above): what the log says is what a later reader of
        // the report finds, and the position's line can be compared with the live log's as text.
        if(result.review->fixed_composite_registration)for(const auto& line:DescribeRegistrationReview(*result.review,saved_placement).log)Log(line);
        std::wcout<<L"saved_review="<<result.review->jpeg.wstring()<<std::endl;
    }catch(const std::exception& error){
        // The screen and the log get a summary with no path in it (a filesystem_error carries full paths); the evidence record keeps the text.
        const auto summary=ErrorSummary(error);
        if(originals_saved){
            // Both originals were written before the composite began. Keep the camera and original results when the composite fails.
            // A composite JPEG that has no report is removed so that it cannot pass for a finished one.
            // The registered composite is not stopped by the deadline, so for it the clock says nothing about why it failed.
            const auto reason=ClassifyCompositeFailure(error,Clock::now()>=deadline && !composite_survives_deadline && !result.camera_deadline_passed);
            result.review.reset();result.composite_skip.reset();
            result.composite_failure=reason;result.composite_cleanup=RemoveReportlessComposite(review_directory);
            const std::string code(CompositeFailureCode(reason));
            try{evidence.RecordState("pair","OriginalsSavedCompositeFailed",{},code);}catch(const std::exception&){}
            Log("pair_composite_failed=1 reason="+code+" originals_saved=2 calibrated=0 report_less_jpeg="+std::string(ReportlessCleanupCode(result.composite_cleanup)));
            Log("pair_composite_failure: "+summary);
        }else{
            result.capture.success=false;result.capture.error=summary;
            try{evidence.RecordState("pair","FailedPartial",{},error.what());}catch(const std::exception&){}
            Log("pair_review_failure: "+summary);
        }
    }
    return result;
}
// A review made with a fixed composite condition (v1, v2 or v3) is a calibrated composite (the heading over it says so, #432).
bool ReviewIsCalibrated(const a0::m2::experimental::StillReviewResult& review){
    return review.fixed_composite || review.fixed_composite_lens || review.fixed_composite_registration;
}
// Whether the composite that the capture left is a calibrated one, for the heading over it. A composite whose report could not be read back
// has no record to say so (it was made with condition v3 and is not confirmed), so the outcome says it.
bool CompositeIsCalibrated(const CaptureUiOutcome& result){
    return result.review && (ReviewIsCalibrated(*result.review) || result.report_unverified);
}
// The status row of a saved capture. A v8 review adds one sentence per line under the path (#417): the level, the pose of B and
// the paper surface, the gate, the warnings, the stages the time budget dropped. Every other review has the one line it always had.
std::wstring SavedCaptureStatus(const CaptureUiOutcome& result){
    std::wstring status=L"保存済み: "+result.capture.path.wstring();
    if(result.review && result.deadline_passed && !result.camera_deadline_passed)status+=L"（制限時間の180秒を過ぎましたが、合成は作れています）";
    if(result.review && result.report_unverified)status+=L" "+WidenUtf8(UnverifiedCompositeText());
    if(result.composite_skip)status=L"原画像2枚を保存しました（A: "+result.originals[0].wstring()+L"）。合成はしていません: "+WidenUtf8(a0::m2::experimental::FixedCompositeSkipText(*result.composite_skip));
    if(result.composite_failure){
        // The composite step threw after both originals were saved: not a failed capture. The reason is a few words, never the exception's text.
        status=L"合成は作れませんでした。原画像2枚は保存済みです（A: "+result.originals[0].wstring()+L"）。理由: "+WidenUtf8(CompositeFailureText(*result.composite_failure))+L"。";
        if(result.composite_cleanup==ReportlessCleanup::not_removed)status+=L" 報告のない合成画像が残っているかもしれません。その画像は使わないでください。";
        else if(result.composite_cleanup==ReportlessCleanup::complete_kept)status+=L" 合成画像と報告が保存先に残っていますが、完了を確認できていません。";
    }
    if(result.review && result.review->fixed_composite)status+=L" / "+FixedCompositeLine(*result.review->fixed_composite);
    if(result.review && result.review->fixed_composite_lens)status+=L" / "+FixedCompositeLensLine(*result.review->fixed_composite_lens);
    if(result.review && result.review->fixed_composite_registration)
        for(const auto& line:DescribeRegistrationReview(*result.review).status)status+=std::wstring(L"\n")+WidenUtf8(line);
    if(result.review && result.review->automatic)status+=L" / "+StillAlignmentLine(*result.review->automatic);
    if(!result.calibration_note.empty())status+=L"\n"+WidenUtf8(result.calibration_note);
    if(result.review && !result.composed_on_unchecked.empty())status+=L"\n"+WidenUtf8(result.composed_on_unchecked);
    if(result.camera_deadline_passed)status+=L"\n"+WidenUtf8(std::string(capture_stage_text::kDeadlineWarning.text));
    else if((result.pair_originals_published || result.capture.published) && !result.capture.success && result.capture.closed)
        status+=L"\nカメラ側の処理は完了しませんでした。ライブは自動で再開しません。";
    if((result.pair_originals_published || result.capture.published) && !result.capture.closed)
        status+=L"\nカメラの接続を閉じたことを確かめられません。ライブは再開できません。";
    if(!result.hold_status.empty())status+=L"\n"+result.hold_status;
    return status;
}
// The shot is over. A composite whose report was read back gives its position to the live C; anything else (no composite, a report that could not be
// read back, a failed shot) frees the position. The next session begins free in any case.
void ApplyOrEndCapture(const CaptureUiOutcome& result){
    if(result.review && result.review->fixed_composite_registration)ApplyCaptureToLivePlacement(*result.review);
    else EndLiveCaptureHold();
}
#if defined(A0_ENABLE_WPD_RECALIBRATION)
#include "wpd_recalibration_ui.hpp" // #434: the calibration button (after SavePairReview, whose seams it uses)
#endif
// The start of the capture's worker (#437): what a capture of camera `index` (2: the pair) is given and the thread that captures and saves it. The
// pair is given the position that C was drawn with when it was asked for (pending_confirmed, taken by BeginLiveCapture); one camera's capture and a
// calibration's pair are given none, and the hold of the position ends for them here. The result is taken by AdvanceCapture (ApplyOrEndCapture).
void StartCaptureWorker(int index){
    capture_status=WithCaptureUnenteredAsk(index==2?L"AとBのシャッターを続けて1回ずつ切り、原画像と確認用Merge JPEGを保存しています…":index==0?L"Aを1回撮影してPCへ保存しています…":L"Bを1回撮影してPCへ保存しています…");
#if defined(A0_ENABLE_WPD_RECALIBRATION)
    const auto calibration_record=RecalibrationCaptureFor(index); // non-null: this pair is a calibration's (the originals only)
#endif
    // Only a pair capture is given the position that C was drawn with (a calibration's pair is not: it is a sample for the condition).
    std::optional<a0::m2::experimental::ConfirmedPosition> confirmed=index==2?pending_confirmed:std::nullopt;
#if defined(A0_ENABLE_WPD_RECALIBRATION)
    if(calibration_record){
        // The pair of a calibration is given no position, but the pair of its drawing is composed after the decision as any pair capture is, with
        // the geometry and the position that C was drawn with when this shot was asked for: both are kept with the pair (ComposeDecidedRecalibrationPair).
        calibration_record->geometry=pending_geometry;
        calibration_record->position=confirmed;
        // The condition of the shot is the one that C was drawn with when the shot was asked for (the selection), whether or not a position was
        // given: the revision that the decided pair is expected to be made with does not depend on the position.
        calibration_record->condition_sha256=pending_condition_sha256;
    }
    if(calibration_record)confirmed.reset();
    if(calibration_record || index!=2)EndLiveCaptureHold();
#else
    if(index!=2)EndLiveCaptureHold();
#endif
#if defined(A0_ENABLE_WPD_LIVE_FRAME_RECORD)
    // The frames taken when the pair capture was pressed go to a pair capture only: one camera's capture and a calibration's pair drop them (#309 stage 1a).
    std::optional<LiveFramePairSnapshot> live_frames;
    live_frames.swap(pending_live_frames);pending_live_frames.reset();
    if(index!=2)live_frames.reset();
#if defined(A0_ENABLE_WPD_RECALIBRATION)
    if(calibration_record)live_frames.reset();
#endif
#endif
    // The mark of the calibration in force, fixed here on the UI thread for the composite of a pair capture (a calibration's own pair makes none).
    std::optional<ComposeMark> compose_mark;
#if defined(A0_ENABLE_WPD_RECALIBRATION)
    if(index==2 && !calibration_record)compose_mark=RecalibrationComposeMarkOfWindow();
#endif
    capture_future=std::async(std::launch::async,[ids=registered_ids,index,geometry=pending_geometry,deadline=capture_deadline,confirmed
#if defined(A0_ENABLE_WPD_RECALIBRATION)
        ,calibration_record
#endif
#if defined(A0_ENABLE_WPD_LIVE_FRAME_RECORD)
        ,live_frames=std::move(live_frames)
#endif
        ,compose_mark
        ]{
        try{ComScope com;
#if defined(A0_ENABLE_WPD_RECALIBRATION)
            if(calibration_record)return SaveRecalibrationPair(ids,deadline,calibration_record);
#endif
            if(index==2)return SavePairReview(ids,geometry,deadline,confirmed
#if defined(A0_ENABLE_WPD_LIVE_FRAME_RECORD)
                ,live_frames
#endif
                ,compose_mark
                );return CaptureWindowSingle(ids[index],static_cast<std::size_t>(index),deadline);}
        catch(const std::exception& error){CaptureUiOutcome result;result.capture.error=ErrorSummary(error);return result;}
    });
}
// The presses that the capture did not take in (they were not in the position yet when it was asked for, or Live's stop dropped them meanwhile) go in front
// of the row of its result, so that a long result cannot cut them off. The state row is not drawn while Live is stopped, and this row is.
void PutCaptureUnenteredFirst(){
    capture_unentered_presses+=live_stop_lost_presses;live_stop_lost_presses=0;
    if(capture_unentered_presses)capture_status=WidenUtf8(LiveCaptureUnenteredResultText(capture_unentered_presses,!capture_unentered_one_camera))+L"\n"+capture_status;
    capture_unentered_presses=0;capture_unentered_one_camera=false;
}
// The Lives did not stop safely: no shot, and the row says so.
void EndCaptureNotSafelyStopped(){
    capture_status=L"Liveの安全な終了を確認できません。撮影せず停止しました。";PutCaptureUnenteredFirst();EndLiveCaptureHold();
}
void AdvanceCapture(HWND hwnd){
    AdvanceLiveHand(); // the result of the check of a hand press, when it is in
    if(settings_future.valid() && settings_future.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        auto outcome=settings_future.get();settings_stop.reset();ApplySettingsOutcome(outcome);
    }
    if(!preview_joined && LiveCamerasDone(cameras)){
        const bool safe=FinishPreview();
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
        // The start of the capture worker looks at the write again: a write or reread, or a held capture, drops it.
        if(capture_pending && !closing && !SettingsWriteAdmitsCapture()){capture_pending.reset();capture_unentered_presses=0;capture_unentered_one_camera=false;EndLiveCaptureHold();}
        else
#endif
        if(capture_pending && !closing){
            const int index=*capture_pending;capture_pending.reset();
            if(safe)StartCaptureWorker(index);
            else EndCaptureNotSafelyStopped();
        }else if(!closing){
            manual_restart_waiting=false;
            capture_status=WidenUtf8(LiveCamerasFailureText(cameras));
            capture_status+=CanRestartPreview()?L" 両台の切断を確認済み。「ライブ再開」で再開できます。":L" 安全な切断を確認できないため再開を無効にしています。";
            AppendStopLostPresses(live_stop_lost_presses);live_stop_lost_presses=0;   // presses that the stop dropped before this row was written
        }
    }
    if(capture_future.valid() && capture_future.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        auto result=capture_future.get();
#if defined(A0_ENABLE_WPD_RECALIBRATION)
        if(RecalibrationTakeCapture(result)){} // the pair of a calibration: Live stays stopped and the job runs; a failed capture falls through to the failure below
        else
#endif
        if((result.capture.success && result.capture.closed) || result.pair_originals_published || result.capture.published){
            const bool camera_complete=result.capture.success && result.capture.closed && result.hold_status.empty();
            if(!result.capture.closed){capture_restart_blocked=true;all_sessions_passed=false;}
            captures_saved+=result.pair_originals_published?2:1;capture_status=SavedCaptureStatus(result);
#if defined(A0_ENABLE_WPD_RECALIBRATION)
            capture_status+=RecalibrationNudgeLine(result); // the cameras seem to have moved a lot: say which button to press (#434)
#endif
            PutCaptureUnenteredFirst();
            if(result.review){
                ++pair_reviews;review_path=result.review->jpeg;const auto& thumbnail=result.review->thumbnail;
                if(pair_cycle_smoke){pair_cycle_reports.push_back(result.review->report);std::wcout<<L"pair_cycle_report="<<result.review->report.wstring()<<std::endl;}
                review_pixels={thumbnail.width,thumbnail.height,{}};review_pixels.bytes.resize(static_cast<size_t>(thumbnail.width)*thumbnail.height*4);
                for(size_t i=0,j=0;i<thumbnail.bgr.size();i+=3,j+=4)std::copy_n(thumbnail.bgr.data()+i,3,review_pixels.bytes.data()+j);
                // The seam is one vertical column (#400): drawn on this display copy only, never in the saved JPEG.
                const auto seam_column=result.review->fixed_composite?std::optional<std::uint32_t>(result.review->fixed_composite->seam_column):
                    result.review->fixed_composite_lens?std::optional<std::uint32_t>(result.review->fixed_composite_lens->seam_column):
                    result.review->fixed_composite_registration?std::optional<std::uint32_t>(result.review->fixed_composite_registration->seam_column):std::nullopt;
                if(seam_column){
                    const auto divisor=std::max(1u,(std::max(result.review->width,result.review->height)+1199)/1200);const auto column=*seam_column/divisor;
                    if(column<thumbnail.width)for(unsigned y=0;y<thumbnail.height;++y){auto* pixel=review_pixels.bytes.data()+(static_cast<size_t>(y)*thumbnail.width+column)*4;pixel[0]=255;pixel[1]=0;pixel[2]=255;}
                }
                review_visible=true;review_calibrated=CompositeIsCalibrated(result);
            }
            // #437: the live C is drawn from now on with the position that this JPEG was made with; no estimate is asked for. A position corrected
            // from the photos is drawn by the session started here. A smoke replaces the start of the session as the calibration's does.
            if(result.capture.closed)ApplyOrEndCapture(result);else EndLiveCaptureHold();
            if(camera_complete && !closing){if(preview_restart_override)preview_restart_override();else StartPreview();}
            // The pair's tilt against the mat: once, from its two originals, when the Live views run again (#440).
            if(camera_complete && !closing)QueueMatTilt(std::move(result.mat_tilt_sources));
        }else{
            capture_restart_blocked=true;EndLiveCaptureHold();
            all_sessions_passed=false;capture_status=L"撮影・保存に失敗しました。再撮影せず停止中です。";
            if(result.preflight_refused)capture_status=L"撮影前の確認で停止しました。A/Bどちらにもシャッターを送っていません。カメラ・接続状態を確認してください。";
            if(result.capture.out_of_focus)capture_status=result.preflight_refused?
                L"合焦を確認できず撮影前に停止しました。A/Bの撮影は0です。この画面を閉じてライブを再起動し、AFで確認してください。":
                L"合焦できず撮影を完了できませんでした（OutOfFocus）。この画面を閉じてライブを再起動し、AFで確認してください。自動再撮影はしません。";
            if(!result.preflight_status.empty())capture_status=result.preflight_status;
            // A single-camera capture reports the leftover image on its own outcome; the pair path has already described it per body.
            if(result.late_object_status.empty() && result.capture.late_object_event)result.late_object_status=DescribeStillSingleLateObject();
            // With a leftover image the one step is to tell the person in charge, so the focus or general sentence above is replaced, not stacked.
            if(!result.late_object_status.empty())capture_status=result.preflight_status.empty()?result.late_object_status:capture_status+L"\n"+result.late_object_status;
            if(!result.hold_status.empty())capture_status=result.hold_status;
            PutCaptureUnenteredFirst();
            Log("ui_capture_failed no_retry=1");
        }
    }
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    if(closing && SettingsWriteHoldsWindow(hwnd))return; // a write or reread is waited for the same way
#endif
#if defined(A0_ENABLE_WPD_RECALIBRATION)
    if(closing && RecalibrationHoldsWindow())return; // a calibration's job in progress is asked to stop and waited for the same way
#endif
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
    AdvanceLiveProbe();
    if(closing && LiveProbeHoldsWindow())return; // the probe thread and a held session are waited for like a save in progress
#endif
    AdvanceMatTilt();
    // A settings read in progress is waited for: its Close must finish before the window (and the lease) goes. So is a measurement
    // of the tilt against the mat (#440), which reads the originals.
    if(MayDestroyWindow())DestroyWindow(hwnd);
}
// A picture written as a JPEG of quality 0.95 for --mat-tilt-jpeg-smoke, with an EXIF orientation when `orientation` is not 0. COM must be
// initialised on the calling thread.
bool WriteMatTiltSmokeJpeg(const a0::m2::render::BgrImage& image,const std::filesystem::path& file,USHORT orientation){
    ComPtr<IWICImagingFactory> factory;ComPtr<IWICStream> stream;ComPtr<IWICBitmapEncoder> encoder;ComPtr<IWICBitmapFrameEncode> frame;ComPtr<IPropertyBag2> props;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))))return false;
    if(FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(file.c_str(),GENERIC_WRITE)))return false;
    if(FAILED(factory->CreateEncoder(GUID_ContainerFormatJpeg,nullptr,&encoder)) || FAILED(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache)))return false;
    if(FAILED(encoder->CreateNewFrame(&frame,&props)))return false;
    PROPBAG2 option{};option.pstrName=const_cast<LPOLESTR>(L"ImageQuality");
    VARIANT quality;VariantInit(&quality);quality.vt=VT_R4;quality.fltVal=0.95f;
    if(FAILED(props->Write(1,&option,&quality)) || FAILED(frame->Initialize(props.Get())) || FAILED(frame->SetSize(image.width,image.height)))return false;
    WICPixelFormatGUID format=GUID_WICPixelFormat24bppBGR;
    if(FAILED(frame->SetPixelFormat(&format)) || format!=GUID_WICPixelFormat24bppBGR)return false;
    if(orientation){
        ComPtr<IWICMetadataQueryWriter> writer;PROPVARIANT value;PropVariantInit(&value);value.vt=VT_UI2;value.uiVal=orientation;
        if(FAILED(frame->GetMetadataQueryWriter(&writer)) || FAILED(writer->SetMetadataByName(L"/app1/ifd/{ushort=274}",&value)))return false;
    }
    auto pixels=image.bgr;
    if(FAILED(frame->WritePixels(image.height,image.width*3,static_cast<UINT>(pixels.size()),pixels.data())))return false;
    return SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}
// The EXIF orientation a JPEG file carries, 0 when it has none or cannot be read.
USHORT MatTiltSmokeOrientationOf(const std::filesystem::path& file){
    ComPtr<IWICImagingFactory> factory;ComPtr<IWICBitmapDecoder> decoder;ComPtr<IWICBitmapFrameDecode> frame;ComPtr<IWICMetadataQueryReader> reader;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))))return 0;
    if(FAILED(factory->CreateDecoderFromFilename(file.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder)) ||
        FAILED(decoder->GetFrame(0,&frame)) || FAILED(frame->GetMetadataQueryReader(&reader)))return 0;
    PROPVARIANT value;PropVariantInit(&value);
    if(FAILED(reader->GetMetadataByName(L"/app1/ifd/{ushort=274}",&value)))return 0;
    const USHORT orientation=value.vt==VT_UI2?value.uiVal:0;PropVariantClear(&value);return orientation;
}
// --mat-tilt-jpeg-smoke (#440, slow): the tilt against the mat from a saved original, through the reading of the file
// (DecodeMatTiltOriginal) and MeasureMatTiltSources to the camera's record. Full-size pictures of a grid sheet drawn by the test
// generator from known poses are written as JPEG files in a temporary folder. The value read from the file agrees with the truth of the
// drawn pose and has the state of the picture measured before it was written; a file with an EXIF orientation is read in its stored order
// and measured the same way; a picture that does not fit the profile, a missing file and a file that is not a JPEG give their reasons
// and leave nothing measuring. No camera, no window, nothing of the machine is read or written.
int RunMatTiltJpegSmoke(){
    Log("mat_tilt_jpeg_synthetic=1 camera_operations=0");
    namespace gs=grid_scene;
    unsigned checks{},failures{};
    const auto smoke_taken=mtd::MatTiltClock::time_point{std::chrono::hours{9}};
    const auto check=[&](bool ok,const std::string& what){++checks;if(!ok){++failures;Log("mat_tilt_jpeg_failed_check="+what);}};
    const auto work=std::filesystem::temp_directory_path()/("a0-mat-tilt-jpeg-smoke-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    try{
        ComScope com;
        std::filesystem::create_directories(work);
        const gs::Rig rig=gs::MakeRig(1.0);
        const mgst::GridSheetProfile profile{gs::ProjectionOf(rig,gs::MakePose(0,0,1200,180,0.4,-0.3)),rig.width,rig.height};
        const auto measured_from=[&](const std::filesystem::path& file){
            {std::lock_guard lock(mat_tilt_mutex);mat_tilt_board.clear();}
            QueueMatTilt({MatTiltSource{"CAM-T",file,profile,smoke_taken}});
            if(!mat_tilt_waiting)return mtd::MatTiltRecord{};
            const auto job=std::move(*mat_tilt_waiting);mat_tilt_waiting.reset();
            MeasureMatTiltSources(job);
            return MatTiltSnapshot("CAM-T");};
        struct Case {std::string name;double rx,ry;USHORT orientation;};
        const std::vector<Case> cases{{"parallel",0.0,0.3,0},{"tilted_with_orientation",1.5,0.0,6},{"beyond_range",0.0,-4.0,0}};
        for(const auto& c:cases){
            gs::Scene scene;scene.rig=rig;scene.pose=gs::MakePose(0,0,1200,180,c.rx,c.ry);scene.mat_deg=20;
            const auto image=gs::Renderer(scene).Render();
            const auto file=work/(c.name+".jpg");
            check(WriteMatTiltSmokeJpeg(image,file,c.orientation),c.name+": the JPEG is written");
            check(MatTiltSmokeOrientationOf(file)==c.orientation,c.name+": the file carries the orientation of the case");
            const auto decoded=DecodeMatTiltOriginal(file);
            check(decoded.width==rig.width && decoded.height==rig.height && decoded.bgr.size()==static_cast<std::size_t>(rig.width)*rig.height*3,
                c.name+": read at the stored size, not turned by the orientation");
            const auto direct=mtd::MeasureMatTilt("CAM-T",mgst::ViewOf(image),profile);
            const auto record=measured_from(file);
            const auto truth=gs::TruthOf(scene.pose);
            check(!record.measuring && !record.refused && record.last.has_value(),c.name+": a value, nothing left measuring");
            if(!record.last)continue;
            const auto& shown=record.last->result;
            check(shown.state==direct.result.state && direct.result.state!=mtd::MatTiltState::not_measured,c.name+": the state of the picture before it was written");
            check(std::abs(shown.tilt_deg-truth.tilt_deg)<0.15,c.name+": the tilt from the file is near the drawn tilt");
            if(shown.state!=mtd::MatTiltState::parallel)check(shown.direction==mtd::MatTiltDirectionOf(truth.lean_screen_deg),c.name+": the word of the drawn lean");
            check(record.last->taken==smoke_taken,c.name+": the moment of the pair is kept");
            std::ostringstream line;line.imbue(std::locale::classic());
            line<<"mat_tilt_jpeg_case="<<c.name<<" state="<<mtd::MatTiltStateCode(shown.state)<<" tilt_deg="<<shown.tilt_deg<<" truth_deg="<<truth.tilt_deg<<" direct_deg="<<direct.result.tilt_deg;
            Log(line.str());
        }
        // A small picture (the profile is for the full size), a file that is not there, a file that is not a JPEG.
        {
            gs::Scene little;little.rig=gs::MakeRig(0.1);little.pose=gs::MakePose(0,0,1200,180,0,0);
            const auto file=work/"small.jpg";
            check(WriteMatTiltSmokeJpeg(gs::Renderer(little).Render(),file,0),"small: the JPEG is written");
            {std::ofstream out(work/"not_a_jpeg.jpg",std::ios::binary);out<<"not a picture";}
            const std::vector<std::pair<std::filesystem::path,mtd::MatTiltReason>> refused{{file,mtd::MatTiltReason::picture_settings_mismatch},
                {work/"missing.jpg",mtd::MatTiltReason::picture_unreadable},{work/"not_a_jpeg.jpg",mtd::MatTiltReason::picture_unreadable}};
            for(const auto& [path,reason]:refused){
                const auto record=measured_from(path);
                check(!record.measuring && !record.last && record.refused==reason,path.filename().string()+": the reason is given and nothing is left measuring");
            }
        }
    }catch(const std::exception& error){++failures;Log(std::string("mat_tilt_jpeg_exception=")+error.what());}
    {std::lock_guard lock(mat_tilt_mutex);mat_tilt_board.clear();}
    std::error_code removed;std::filesystem::remove_all(work,removed);
    Log("mat_tilt_jpeg_checks="+std::to_string(checks)+" failures="+std::to_string(failures));
    return failures?1:0;
}
// --pair-v3-ui-smoke <rig profile v2 fixture folder> (#417 J8w): the pair capture's saving path with the conditions of a setup, through the
// real SavePairReview and the status row, on a synthetic pair. No camera and no window; the settings folder and the review root are
// temporary folders, so nothing of the machine is read or written. The frames are flat, so the estimate of B's pose is not trusted
// and the level is G4 (the textured pair, G1 and the dropped stages are in pair_review_registration_contracts).
int RunPairV3UiSmoke(const std::filesystem::path& fixtures){
    Log("pair_v3_ui_synthetic=1 camera_operations=0");
    namespace ps=a0::phase0::experimental::pair_synthetic;
    namespace m2e=a0::m2::experimental;
    unsigned checks{},failures{};
    const auto check=[&](bool ok,const char* what){++checks;if(!ok){++failures;Log(std::string("pair_v3_ui_failed_check=")+what);}};
    const auto work=std::filesystem::temp_directory_path()/("a0-pair-v3-ui-smoke-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    std::ostringstream captured;
    auto* const original_buffer=std::cout.rdbuf(captured.rdbuf());
    try{
        ComScope com;
        std::filesystem::create_directories(work);
        const auto base_profile=ps::ReadText(fixtures/"calibrated-draft.json");
        if(base_profile.empty())throw std::runtime_error("the rig profile fixture is missing");
        const auto profile=ps::ProfileText(base_profile,false);
        const auto raster=ps::TallRaster();
        // One flat pair for every case: the originals are read, never changed.
        const auto frames=ps::WriteFrames(work/"pair",ps::Flat(128),ps::Flat(128));
        pair_review_root_override=work/"reviews";
        pair_capture_backend=[&](const std::array<std::wstring,2>&,Clock::time_point){
            VerifiedStillPair pair;pair.complete=true;pair.published=true;pair.preflight_complete=true;pair.shutter_dispatched={true,true};
            const std::array<std::filesystem::path,2> paths{frames.a,frames.b};
            for(size_t i=0;i<2;++i){auto& o=pair.originals[i];o.success=true;o.closed=true;o.path=paths[i];o.bytes=std::filesystem::file_size(paths[i]);o.sha256=ps::Sha(paths[i]);}
            return pair;
        };
        const std::array<std::wstring,2> ids{L"synthetic-a",L"synthetic-b"};
        const auto good_backend=pair_capture_backend;
        const auto capture=[&](const std::filesystem::path& settings,m2e::MountOrientation orientation=m2e::MountOrientation::normal,std::optional<Clock::time_point> deadline=std::nullopt,
            std::optional<m2e::ConfirmedPosition> position=std::nullopt){
            pair_settings_folder_override=settings;
            // A case that waits for its window to close passes the time of the close itself, so that the wait and the writer share one deadline.
            return SavePairReview(ids,ReviewGeometry{460,307,229,3,11,orientation},deadline?*deadline:Clock::now()+std::chrono::seconds(900),std::move(position));
        };
        const auto kept=[&](const CaptureUiOutcome& r){return r.capture.success && r.capture.closed && !r.review && r.composite_skip && std::filesystem::exists(r.originals[0]) && std::filesystem::exists(r.originals[1]);};

        // 1. A condition v3: the registered composite and the report v8, the sentences on the status row, the lines in the log.
        const auto v3=ps::MakeSettings(work/"settings-v3",profile,m2e::MountOrientation::normal,raster);
        const auto first_started=Clock::now();
        const auto first=capture(v3.folder);
        const auto first_took=Clock::now()-first_started;
        check(first.capture.success && first.capture.closed && first.review && !first.composite_skip,"v3: a composite is made");
        // The tilt against the mat is measured from A's original with A's camera and from B's original with B's camera (#440).
        {
            const auto selection=m2e::SelectFixedComposite(v3.folder/m2e::kFixedCompositeConditionName,[](const std::vector<unsigned char>& bytes){return a0::phase0::Sha256Hex(bytes);});
            const auto* loaded=selection.loaded?std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded):nullptr;
            const auto& sources=first.mat_tilt_sources;
            check(loaded!=nullptr && sources.size()==2,"v3: two sources to measure the tilt against the mat from");
            if(loaded && sources.size()==2){
                const auto& camera_a=loaded->profile.parameters.camera_a;const auto& camera_b=loaded->profile.parameters.camera_b;
                check(sources[0].camera=="CAM-A" && sources[1].camera=="CAM-B" && sources[0].original==first.originals[0] && sources[1].original==first.originals[1] &&
                    sources[0].original!=sources[1].original,"v3: the tilt sources are A then B, each with its own original");
                check(sources[0].profile && sources[1].profile && camera_a.document_to_image!=camera_b.document_to_image &&
                    sources[0].profile->projection.document_to_image==camera_a.document_to_image && sources[1].profile->projection.document_to_image==camera_b.document_to_image &&
                    sources[0].profile->picture_width==7360 && sources[0].profile->picture_height==4912,"v3: each camera is measured with its own profile");
            }
            // The age shown under the tilt counts from the moment the pair was taken: a moment of the steady clock between just before the
            // capture and just after it.
            for(const auto& source:sources)
                check(source.taken>=first_started && source.taken<=first_started+first_took,"v3: the tilt sources carry the moment of the capture");
        }
        if(first.review){
            check(first.review->fixed_composite_registration && !first.review->fixed_composite_lens && !first.review->fixed_composite,"v3: the review is a registered one");
            check(ReviewIsCalibrated(*first.review) && std::wstring(PreviewReviewHeading(ReviewIsCalibrated(*first.review))).find(L"未校正")==std::wstring::npos &&
                std::wstring(PreviewReviewHeading(false)).find(L"未校正")!=std::wstring::npos,"v3: the heading over the saved composite does not say uncalibrated");
            if(first.review->fixed_composite_registration){
                const auto& record=*first.review->fixed_composite_registration;
                check(record.registration.level.level==m2e::GeometryLevel::g4,"v3: flat frames give G4");
                check(record.condition_sha256==v3.loaded.file_sha256 && record.condition_sequence==1,"v3: the revision in force is the one recorded");
                const auto saved=m2e::LoadSavedStillReview(first.review->report);
                check(saved.fixed_composite_registration.has_value() && ps::ReadText(first.review->report).find("a0.uncalibrated-still-review.v13")!=std::string::npos,"v3: the report is v13 and reads back");
                const auto lines=DescribeRegistrationReview(*first.review);
                check(lines.status.size()>=4 && lines.log.size()>=4,"v3: the status and the log have their lines");
                const auto status=SavedCaptureStatus(first);
                check(status.find(L"保存済み: ")==0 && status.find(L"G4")!=std::wstring::npos && status.find(L"警告")!=std::wstring::npos && status.find(L'\n')!=std::wstring::npos,"v3: the status row names the level and the warnings");
                check(lines.warnings.size()==record.warnings.size(),"v3: every warning has its sentence");
            }
        }
        const auto log_after_first=captured.str();
        check(log_after_first.find("pair_review_registration level=G4 ")!=std::string::npos && log_after_first.find("pair_review_registration_pose ")!=std::string::npos &&
            log_after_first.find("pair_review_registration_gate ")!=std::string::npos && log_after_first.find("pair_review_registration_ms estimate_ms=")!=std::string::npos &&
            log_after_first.find("pair_review_blend method=fixed-seam")!=std::string::npos,"v3: the log names the level, the pose, the gate and the time of each stage");
        check(log_after_first.find("quality_accepted=0")!=std::string::npos && log_after_first.find(work.string())==std::string::npos &&
            log_after_first.find("synthetic-a")==std::string::npos && log_after_first.find("CAM-A")==std::string::npos,"v3: the log has no path and no camera identifier");
#if defined(A0_ENABLE_WPD_RECALIBRATION)
        // 1b. The mark of the calibration in force (ADR-0048, using it in the camera app, 4), through the real SavePairReview: a composite made while the
        //     calibration is unchecked (unchecked, line not met, no record found) says so on the status row, in the capture's record and in the log, with
        //     the shared sentence; a checked calibration, one with no mark, and a capture that was given no mark say nothing.
        {
            namespace rtext=a0::phase0::experimental;
            using MarkState=rtext::RecalibrationMarkState;
            const auto sentence=[](MarkState state){const auto row=rtext::RecalibrationComposedOnUncheckedRow(state);return row?WidenUtf8(*row):std::wstring{};};
            const auto marked=[&](const std::optional<ComposeMark>& mark){
                pair_settings_folder_override=v3.folder;
                const ReviewGeometry geometry{460,307,229,3,11,m2e::MountOrientation::normal};
                const auto deadline=Clock::now()+std::chrono::seconds(900);
#if defined(A0_ENABLE_WPD_LIVE_FRAME_RECORD)
                return SavePairReview(ids,geometry,deadline,std::nullopt,std::nullopt,mark);
#else
                return SavePairReview(ids,geometry,deadline,std::nullopt,mark);
#endif
            };
            const auto events_of=[&](const CaptureUiOutcome& r){return r.review?ps::ReadText(r.review->report.parent_path().parent_path()/"events.jsonl"):std::string{};};
            for(const auto state:{MarkState::checked,MarkState::not_calibrated,MarkState::unchecked,MarkState::line_not_met,MarkState::unknown}){
                const auto made=RecalibrationComposeMarkOf(state);
                check(made.row.has_value()==rtext::RecalibrationMarkIsUnchecked(state) && made.state_code==std::string(rtext::RecalibrationMarkStateCode(state)),
                    "mark: the sentence is there for the three unchecked states, with the camera program's spelling of the state");
            }
            check(first.composed_on_unchecked.empty() && SavedCaptureStatus(first).find(sentence(MarkState::unchecked))==std::wstring::npos,"mark: a capture given no mark says nothing");
            for(const auto state:{MarkState::unchecked,MarkState::line_not_met,MarkState::unknown}){
                const std::string code(rtext::RecalibrationMarkStateCode(state));
                const auto log_size=captured.str().size();
                const auto r=marked(RecalibrationComposeMarkOf(state));
                const auto added=captured.str().substr(log_size);
                const auto status=SavedCaptureStatus(r);
                const auto words=sentence(state);
                check(r.review && !words.empty() && WidenUtf8(r.composed_on_unchecked)==words,"mark: the outcome carries the shared sentence of an unchecked calibration");
                check(!words.empty() && status.rfind(std::wstring(L"\n")+words)==status.size()-words.size()-1,"mark: the status row ends with the shared sentence on a line of its own");
                const auto events=events_of(r);
                check(events.find("\"state\":\"ComposedOnUncheckedCalibration\"")!=std::string::npos && events.find("\"errorDetail\":\""+code+"\"")!=std::string::npos,
                    "mark: the capture's record says it was composed on an unchecked calibration, with the state");
                check(added.find("pair_composed_on_unchecked=1 mark_state="+code)!=std::string::npos,"mark: the log says it");
            }
            const auto unchecked_words=sentence(MarkState::unchecked);
            const auto quiet=[&](const std::optional<ComposeMark>& mark){
                const auto log_size=captured.str().size();
                const auto r=marked(mark);
                return r.review && r.composed_on_unchecked.empty() && SavedCaptureStatus(r).find(unchecked_words)==std::wstring::npos &&
                    events_of(r).find("ComposedOnUncheckedCalibration")==std::string::npos && captured.str().substr(log_size).find("pair_composed_on_unchecked")==std::string::npos;
            };
            check(quiet(RecalibrationComposeMarkOf(MarkState::checked)),"mark: a checked calibration says nothing");
            check(quiet(RecalibrationComposeMarkOf(MarkState::not_calibrated)),"mark: a calibration with no mark says nothing");
            check(quiet(std::nullopt),"mark: a capture that was given no mark says nothing");
        }
#endif
#if defined(A0_ENABLE_WPD_LIVE_FRAME_RECORD)
        // 1a. The Live View frame record (#309 stage 1a), through the real SavePairReview: the frames taken at the press are written into the run
        //     folder after both originals are saved, with no condition (the composite is skipped, and the record does not wait for it); a pair
        //     that was handed no frames writes none and says so. Both captures still succeed.
        {
            const auto records_under=[&](const std::filesystem::path& root){
                std::vector<std::filesystem::path> found;std::error_code error;
                for(std::filesystem::recursive_directory_iterator it(root,error),end;!error && it!=end;it.increment(error))
                    if(it->path().filename()==LiveFramesRecordName())found.push_back(it->path());
                return found;
            };
            LiveFramePairSnapshot frames_taken;frames_taken.pressed=Clock::now();
            for(size_t i=0;i<2;++i){
                auto& c=frames_taken.cameras[i];c.alias=i?"CAM-B":"CAM-A";c.frame_count=7+i;c.age_ms=30+static_cast<std::int64_t>(i);
                c.frame={64,48,{}};c.frame.bgr.assign(static_cast<size_t>(64)*48*3,static_cast<std::uint8_t>(40+i));
            }
            std::filesystem::create_directories(work/"settings-none");
            pair_settings_folder_override=work/"settings-none";
            const auto geometry=ReviewGeometry{460,307,229,3,11,m2e::MountOrientation::rotated_180};
            const auto records_before=records_under(work/"reviews").size();
            const auto before=captured.str().size();
            const auto with_frames=SavePairReview(ids,geometry,Clock::now()+std::chrono::seconds(900),std::nullopt,frames_taken);
            const auto frames_log=captured.str().substr(before);
            check(kept(with_frames),"live frame record: the capture is complete with its composite skipped");
            const auto records=records_under(work/"reviews");
            check(records.size()==records_before+1,"live frame record: one record is written");
            check(frames_log.find("live_frame_record saved=2 frames=A:7,B:8 age_ms=A:30,B:31 ")!=std::string::npos && frames_log.find("not_original=1 stitch_input=0")!=std::string::npos &&
                frames_log.find(work.string())==std::string::npos && frames_log.find("CAM-A")==std::string::npos,"live frame record: the log line, with no path and no camera name");
            if(!records.empty()){
                const auto record_path=records.back();
                const auto run_folder=record_path.parent_path().parent_path();
                const auto text=ps::ReadText(record_path);
                check(text.find("\"conditionSha256\":null")!=std::string::npos && text.find("\"mountOrientation\":\"rotated-180\"")!=std::string::npos &&
                    text.find("\"originalSha256\":\""+ps::Sha(frames.a)+"\"")!=std::string::npos && text.find("\"originalSha256\":\""+ps::Sha(frames.b)+"\"")!=std::string::npos,
                    "live frame record: the record names the orientation, no condition and the originals' hashes");
                check(std::filesystem::exists(record_path.parent_path()/"CAM-A.png") && std::filesystem::exists(record_path.parent_path()/"CAM-B.png"),"live frame record: both frames are written");
                check(record_path.parent_path().filename()==LiveFramesFolderName() && run_folder.parent_path()==work/"reviews","live frame record: the folder is directly in the capture's own run folder");
            }
            const auto before_none=captured.str().size();
            const auto without_frames=SavePairReview(ids,geometry,Clock::now()+std::chrono::seconds(900));
            const auto none_log=captured.str().substr(before_none);
            check(kept(without_frames) && records_under(work/"reviews").size()==records.size() && none_log.find("live_frame_record saved=0 reason=no_frame")!=std::string::npos,
                "live frame record: a pair handed no frames writes none and says so");
        }
#endif

        // 1b. The live C after a shot (#437): a real review of the shot handed to the window's function, with the condition read as the window
        //     reads it. The JPEG was made with the position that C is drawn with, and the shot does not move it: P, its source and its serial stay,
        //     and B's table is the one that the JPEG's maker gives (RegisteredDocumentOutputToCamera, the function that makes B's side of the JPEG,
        //     times the view's scale), at the samples of C's grid. The flat frames give G4, whose mapping is the condition's own and is zero here; so
        //     the same review is also handed over at the level confirmed with a P that moves B (pose and paper plane, set by an estimate of the live
        //     view), which is the case that tells a table made from the nine numbers from one made from the calibration. A review at a level whose
        //     mapping the live C did not draw (G1) is refused and changes nothing.
        const auto live_after_shot=[&](const m2e::StillReviewResult& review,const std::string& what,bool moved_mapping){
            const auto say=[&](bool ok,const char* text){check(ok,(what+": "+text).c_str());};
            const auto& record=*review.fixed_composite_registration;
            fixed_source={};fixed_source.loaded_v3=v3.loaded;
            mount_orientation=m2e::MountOrientation::normal;
            live_placement_carry={};live_runtime.reset();
            const auto& jpeg_mapping=record.registration.level.mapping;
            if(moved_mapping){
                // P was set by an estimate of the live view before the shot (the session is carried into the window's runtime).
                LivePlacementMachine carried;
                carried.BeginSession(v3.loaded.file_sha256,v3.loaded.condition.base_pose,true);
                const auto job=carried.BeginJob();
                LiveEstimateOutcome outcome;outcome.usable=true;outcome.pose=jpeg_mapping.pose;outcome.surface=jpeg_mapping.surface;outcome.estimated_surface=jpeg_mapping.surface;
                say(job.has_value() && carried.Accept(*job,outcome)==LivePlacementMachine::AcceptKind::pending_draw,"the live view's estimate is taken");
                carried.Committed();
                live_placement_carry=carried;
            }
            PrepareLiveRuntime();
            say(live_runtime!=nullptr && record.condition_sha256==v3.loaded.file_sha256,"a runtime for the condition of the shot");
            if(live_runtime){
                const auto plan=PlanFixedPreviewV3(v3.loaded,mount_orientation,400,267);
                say(!plan.skip && plan.live,"a registered plan for the real profile");
                live_runtime->PublishBase(plan);
                const auto before=live_runtime->Status().placement;
                say(LivePlacementSameMapping(before.mapping,jpeg_mapping),"the JPEG's mapping is the position the live C draws");
                // A result at a level whose mapping the live C did not draw is refused.
                {
                    auto other=review;
                    auto& level=other.fixed_composite_registration->registration.level;
                    level.level=m2e::GeometryLevel::g1;level.mapping.pose.tx_mm+=0.5;
                    ApplyCaptureToLivePlacement(other);
                    const auto refused=live_runtime->Status().placement;
                    say(refused.serial==before.serial && refused.source==before.source && LivePlacementSameMapping(refused.mapping,before.mapping) && !refused.capture,
                        "a result with a position the live C did not draw changes nothing");
                }
                ApplyCaptureToLivePlacement(review);
                const auto status=live_runtime->Status();
                say(status.placement.source==before.source && status.placement.serial==before.serial && LivePlacementSameMapping(status.placement.mapping,jpeg_mapping) &&
                    !status.placement.mapping.parallax,"P stays the position the JPEG was made with (the real condition sha matched)");
                say(status.placement.capture && status.placement.capture->made_with_placement && status.state_text.find("ライブの位置は変えていません")!=std::string::npos,
                    "the sentence says the live C keeps its position");
                say(status.state_text.find("局所の補正")==std::string::npos,"a JPEG made with P has no layer 2");
                const LiveFrameSource no_frames{[]{return false;},nullptr};
                const LiveEstimator never=[&](const LiveJob&,const a0::m2::render::BgrImage&,const a0::m2::render::BgrImage&){check(false,"no estimate is asked for after a shot");return LiveEstimateOutcome{};};
                (void)live_runtime->RunPass(no_frames,never);
                const auto drawn=live_runtime->CurrentPlan()?live_runtime->CurrentPlan():live_runtime->BasePlan();
                say(drawn && drawn->live && LivePlacementSameMapping(drawn->live->baked,jpeg_mapping),"C is baked with the JPEG's mapping");
                if(drawn && drawn->mapped){
                    const auto& rig=v3.loaded.profile.parameters;
                    const a0::m2::experimental::content_registration::PoseModel model(rig.camera_b);
                    auto mapping=jpeg_mapping;mapping.parallax.reset();
                    const auto jpeg=m2e::RegisteredDocumentOutputToCamera(rig.raster,rig.camera_a,rig.camera_b,model,mapping,v3.loaded.condition.seam.column);
                    const double pitch=25.4/rig.raster.dpi,left=rig.raster.region_um.left/1000.0,top=rig.raster.region_um.top/1000.0;
                    double worst=0,from_calibration=0;size_t samples=0,disagree=0;
                    for(std::uint32_t y=0;y<drawn->grid.height;y+=2)for(std::uint32_t x=0;x<drawn->grid.width;x+=2){
                        a0::m2::render::Point in_c{};
                        const bool c_has=drawn->mapped->camera_b({double(x),double(y)},in_c);
                        const double dx=drawn->grid.left_mm+(x+.5)*drawn->grid.pitch_mm,dy=drawn->grid.top_mm+(y+.5)*drawn->grid.pitch_mm;
                        a0::m2::render::Point raw{};bool j_has=false;
                        try{j_has=jpeg({(dx-left)/pitch-0.5,(dy-top)/pitch-0.5},raw);}catch(const std::exception&){}
                        if(c_has!=j_has){++disagree;continue;}
                        if(!c_has)continue;
                        const auto want=LiveViewOfRaw(drawn->view_maps.camera_b,raw,0,0,false); // the normal mount: no turn
                        ++samples;worst=std::max(worst,std::hypot(in_c.x-want.x,in_c.y-want.y));
                        a0::m2::render::Point base_b{};
                        if(plan.mapped && plan.mapped->camera_b({double(x),double(y)},base_b))from_calibration=std::max(from_calibration,std::hypot(in_c.x-base_b.x,in_c.y-base_b.y));
                    }
                    say(samples>300 && disagree==0 && worst<1e-6,"B's table of C is the JPEG maker's table (the scale of the view only)");
                    if(moved_mapping)say(from_calibration>0.5,"the table moved from the condition's own table (the control)");
                }
            }
            live_placement_carry={};live_runtime.reset();fixed_source={};
        };
        if(first.review && first.review->fixed_composite_registration){
            live_after_shot(*first.review,"live after the real shot (G4)",false);
            auto moved=*first.review;
            auto& level=moved.fixed_composite_registration->registration.level;
            level.level=m2e::GeometryLevel::confirmed;
            level.mapping=m2e::RegisteredMapping{m2e::content_registration::PoseParameters{0.2,0.05,0.4,3.0,0.5,0.0},m2e::SurfacePlane{2.0,0.001,-0.001},std::nullopt};
            live_after_shot(moved,"live after the real review with a P that moves B (confirmed)",true);
        }
        // What a review folder holds: the composite JPEG, the report, and anything else (a partial file, a second JPEG).
        struct ReviewFiles {unsigned jpegs{},reports{},others{};};
        const auto files_of_review=[](const std::filesystem::path& folder){
            ReviewFiles files;std::error_code ec;
            for(const auto& entry:std::filesystem::directory_iterator(folder,ec)){
                const auto name=entry.path().filename();
                if(name==L"uncalibrated-review.jpg")++files.jpegs;else if(name==L"uncalibrated-review.json")++files.reports;else ++files.others;
            }
            return files;
        };
        // Every stage of the time plan is in the record as dropped, for the time.
        const auto all_dropped_for_time=[](const m2e::TimeBudgetRecord& plan){
            bool all=plan.planned.empty() && plan.skipped.size()==plan.cost_model.stage_ms.size();
            for(const auto& skipped:plan.skipped)all=all && skipped.reason=="time-budget";
            return all;
        };
        // 1c. A shot with a hand-set position (#437 stage 2): a hand step through the real runtime and the real check of this condition, a pair capture
        //     that is given the position, the report that the writer wrote (read back from the file), and the two log lines: the live line that was
        //     written when the position was drawn, and the capture's line that is written from the report. Their serial, source, cameras and nine
        //     numbers (and the amounts entered by hand) are compared as text. After the shot the live C keeps the hand-set position and says so.
        {
            fixed_source={};fixed_source.loaded_v3=v3.loaded;
            mount_orientation=m2e::MountOrientation::normal;
            live_placement_carry={};live_runtime.reset();
            PrepareLiveRuntime();
            check(live_runtime!=nullptr,"hand: a runtime for the condition");
            // The pair through the window's own start of the capture's worker (StartCaptureWorker), as AdvanceCapture starts it once the Lives stopped,
            // with what RequestCapture left for it; the result is what AdvanceCapture takes.
            const auto through_worker=[&]{
                pair_settings_folder_override=v3.folder;
                registered_ids=ids;pending_geometry=ReviewGeometry{460,307,229,3,11,m2e::MountOrientation::normal};capture_deadline=Clock::now()+std::chrono::seconds(900);
                StartCaptureWorker(2);
                CaptureUiOutcome result;
                if(capture_future.valid())result=capture_future.get();
                else check(false,"hand: the worker started");
                return result;
            };
            if(live_runtime){
                const auto plan=PlanFixedPreviewV3(v3.loaded,mount_orientation,400,267);
                live_runtime->PublishBase(plan);
                const LiveFrameSource no_frames{[]{return false;},nullptr};
                const LiveEstimator never=[&](const LiveJob&,const a0::m2::render::BgrImage&,const a0::m2::render::BgrImage&){check(false,"hand: no estimate is asked for");return LiveEstimateOutcome{};};
                (void)live_runtime->RunPass(no_frames,never);
                auto drawn=live_runtime->CurrentPlan()?live_runtime->CurrentPlan():live_runtime->BasePlan();
                const auto counts=m2e::AddHandCounts(LiveHandCountsOf(LiveHandButton::right,false),LiveHandCountsOf(LiveHandButton::turn_clockwise,true));
                const auto step=live_runtime->HandStep(LiveHandCountsOf(LiveHandButton::right,false),drawn,true);
                check(step.outcome==LiveHandOutcome::accepted,"hand: the first press is accepted by the real check");
                (void)live_runtime->RunPass(no_frames,never);          // draws the position that waits
                drawn=live_runtime->CurrentPlan();
                const auto step_two=live_runtime->HandStep(LiveHandCountsOf(LiveHandButton::turn_clockwise,true),drawn,true);
                check(step_two.outcome==LiveHandOutcome::accepted,"hand: the second press is accepted");
                (void)live_runtime->RunPass(no_frames,never);
                drawn=live_runtime->CurrentPlan();
                const auto status=live_runtime->Status();
                check(status.placement.source==LivePlacementSource::manual && status.placement.hand_entered && *status.placement.hand_entered==counts &&
                    drawn && drawn->live && LivePlacementSameMapping(drawn->live->baked,status.placement.mapping),"hand: the live C is drawn with the hand-set position");
                // the pair capture is given the position that is drawn
                capture_pending.reset();capture_status.clear();
                const bool began=BeginLiveCapture(drawn);
                check(began && live_capture_held && pending_confirmed && pending_confirmed->source==m2e::ConfirmedPositionSource::manual &&
                    pending_confirmed->serial==status.placement.serial && pending_confirmed->manual_entered && *pending_confirmed->manual_entered==counts &&
                    pending_confirmed->base_source==m2e::ConfirmedPositionSource::fixed_condition && LivePlacementSameMapping(pending_confirmed->mapping,status.placement.mapping),
                    "hand: the capture takes the position that is drawn, with its amounts");
                const auto given=pending_confirmed;
                const auto before=captured.str().size();
                const auto shot_with_hand=through_worker();
                const auto log=captured.str().substr(before);
                check(shot_with_hand.review && shot_with_hand.review->fixed_composite_registration,"hand: a composite is made");
                if(shot_with_hand.review && shot_with_hand.review->fixed_composite_registration && given){
                    const auto& record=*shot_with_hand.review->fixed_composite_registration;
                    check(record.registration.level.level==m2e::GeometryLevel::confirmed && record.registration.confirmed_position && record.registration.confirmed_check &&
                        record.registration.confirmed_check->used,"hand: the JPEG is made with the position (level confirmed)");
                    // the report that is on disk gives the position back, nine numbers included, bit for bit
                    const auto saved=m2e::LoadSavedStillReview(shot_with_hand.review->report);
                    check(saved.fixed_composite_registration && saved.fixed_composite_registration->registration.confirmed_position,"hand: the report on disk has the position");
                    if(saved.fixed_composite_registration && saved.fixed_composite_registration->registration.confirmed_position){
                        const auto& read=*saved.fixed_composite_registration->registration.confirmed_position;
                        check(read.source==m2e::ConfirmedPositionSource::manual && read.serial==given->serial && read.manual_entered && *read.manual_entered==counts &&
                            LivePlacementSameMapping(read.mapping,given->mapping) && !read.mapping.parallax,"hand: the report's position is the one that was given");
                        // and the one that was drawn when the pair was asked for, to the bit: serial, source, the nine numbers and the amounts entered
                        check(read.serial==status.placement.serial && read.source==m2e::ConfirmedPositionSource::manual && read.base_source==m2e::ConfirmedPositionSource::fixed_condition &&
                            status.placement.hand_entered && read.manual_entered && *read.manual_entered==*status.placement.hand_entered &&
                            LivePlacementSameMapping(read.mapping,status.placement.mapping) && read.condition_sha256==status.placement.condition_sha256,
                            "hand: through the worker, the report's position is the one drawn when the pair was asked for");
                        check(saved.fixed_composite_registration->registration.level.level==m2e::GeometryLevel::confirmed &&
                            LivePlacementSameMapping(saved.fixed_composite_registration->registration.level.mapping,given->mapping),"hand: the JPEG's mapping is the position");
                    }
                    // the two lines, as text
                    const auto line_of=[&](const std::string& text,const std::string& prefix)->std::string{
                        const auto at=text.rfind(prefix);if(at==std::string::npos)return {};
                        const auto end=text.find('\n',at);return text.substr(at,end==std::string::npos?std::string::npos:end-at);
                    };
                    const auto field=[](const std::string& line,const std::string& key)->std::string{
                        const auto at=line.find(" "+key+"=");if(at==std::string::npos)return "<missing "+key+">";
                        const auto begin=at+key.size()+2,end=line.find(' ',begin);return line.substr(begin,end==std::string::npos?std::string::npos:end-begin);
                    };
                    const auto live_line=line_of(captured.str(),"C live_placement serial="+std::to_string(given->serial)+" source=manual "),capture_line=line_of(log,"pair_review_confirmed_position given=1 ");
                    check(!live_line.empty() && !capture_line.empty(),"hand: both lines exist");
                    for(const char* key:{"serial","source","base_source","reference_camera","target_camera","rx_deg","ry_deg","rz_deg","tx_mm","ty_mm","tz_percent","h0_mm","slope_x","slope_y",
                        "manual_seam_dx_px","manual_seam_dy_px","manual_rotation_deg","condition_sha256"})
                        check(field(live_line,key)==field(capture_line,key) && field(live_line,key).find("<missing")==std::string::npos,(std::string("hand: the live line and the capture's line agree on ")+key).c_str());
                    check(field(capture_line,"used")=="1" && field(capture_line,"level")=="confirmed" && field(capture_line,"reference_camera")=="CAM-A" && field(capture_line,"target_camera")=="CAM-B","hand: used, level and cameras");
                    check(log.find("C ui_apply_capture")==std::string::npos && log.find("pair_review_placement")==std::string::npos,"hand: no line of the capture is written from the window's own copy of the record");
                    // the status row: the JPEG was made with the position that was set by hand
                    check(SavedCaptureStatus(shot_with_hand).find(L"手で直した位置で JPEG を作りました（")!=std::wstring::npos,"hand: the status row says the JPEG has the hand-set position");
                    // after the shot the live C keeps the position, and says so (it does not say that it moved to the JPEG's position)
                    ApplyOrEndCapture(shot_with_hand);
                    check(!live_capture_held && !pending_confirmed,"hand: the result ends the hold of the position");
                    const auto after=live_runtime->Status();
                    check(after.placement.source==LivePlacementSource::manual && after.placement.serial==given->serial && after.placement.hand_entered && *after.placement.hand_entered==counts &&
                        LivePlacementSameMapping(after.placement.mapping,given->mapping),"hand: after the shot P is still the hand-set position");
                    check(after.state_text.find("手で直した位置で JPEG を作りました（")!=std::string::npos && after.state_text.find("）。ライブは手で直した位置のままです")!=std::string::npos &&
                        after.state_text.find("移しました")==std::string::npos,
                        "hand: the state row says the live C stays at the hand-set position");
                }
                // a shot that was not given a position (a calibration's sample, a caller without a window): the report has none
                const auto without=capture(v3.folder);
                check(without.review && without.review->fixed_composite_registration && !without.review->fixed_composite_registration->registration.confirmed_position,"hand: no position given, none recorded");
                // A report that is not there any more (it is taken away after it was written): the shot is a failed composite, the JPEG of a report that is not
                // there is removed, no position is applied and the position is free again.
                const auto position_before=live_runtime->Status().placement;
                const bool began_again=BeginLiveCapture(live_runtime->CurrentPlan());
                check(began_again && live_capture_held && pending_confirmed,"hand: a second capture holds the position");
                pair_report_tamper_override=[](const std::filesystem::path& report){std::error_code removed;std::filesystem::remove(report,removed);};
                const auto before_tamper=captured.str().size();
                const auto lost=capture(v3.folder,m2e::MountOrientation::normal,std::nullopt,pending_confirmed);
                pair_report_tamper_override=nullptr;
                check(!lost.review && lost.composite_failure && lost.composite_cleanup==ReportlessCleanup::removed && std::filesystem::exists(lost.originals[0]) && std::filesystem::exists(lost.originals[1]),
                    "hand: a report that is not there is a failed composite, its JPEG is removed and the originals stay");
                const auto lost_log=captured.str().substr(before_tamper);
                check(lost_log.find("pair_composite_failed=1")!=std::string::npos && lost_log.find("pair_review_confirmed_position")==std::string::npos,"hand: the failure is logged and no line of the position is written from the writer's copy");
                ApplyOrEndCapture(lost);
                {const auto now=live_runtime->Status().placement;
                    check(!live_capture_held && !pending_confirmed && !now.capturing && now.source==LivePlacementSource::manual && now.serial==position_before.serial &&
                        LivePlacementSameMapping(now.mapping,position_before.mapping),"hand: nothing is applied and the position is free again");}
                // A report that is there and cannot be read back: the composite was made and is not confirmed. The JPEG and the report stay, the row says
                // the composite was made and could not be checked (not that it was not made), its record is not used, and no position is applied.
                {
                    const bool began_unread=BeginLiveCapture(live_runtime->CurrentPlan());
                    check(began_unread && live_capture_held && pending_confirmed,"unread report: a capture holds the position");
                    pair_report_tamper_override=[](const std::filesystem::path& report){std::ofstream broken(report,std::ios::binary|std::ios::trunc);broken<<"{\"schema\":";};
                    const auto before_unread=captured.str().size();
                    const auto unread=capture(v3.folder,m2e::MountOrientation::normal,std::nullopt,pending_confirmed);
                    pair_report_tamper_override=nullptr;
                    check(unread.capture.success && unread.capture.closed && unread.review && !unread.composite_failure && !unread.composite_skip && unread.report_unverified &&
                        !unread.review->fixed_composite_registration && std::filesystem::exists(unread.review->jpeg) && std::filesystem::exists(unread.review->report),
                        "unread report: the composite is kept and marked as not confirmed, its record is not used");
                    if(unread.review){const auto files=files_of_review(unread.review->jpeg.parent_path());check(files.jpegs==1 && files.reports==1 && files.others==0,"unread report: one JPEG and one report");}
                    // The record is not used, but the composite was made with a calibration: the heading over it does not call it uncalibrated.
                    check(CompositeIsCalibrated(unread) && std::wstring(PreviewReviewHeading(CompositeIsCalibrated(unread))).find(L"未校正")==std::wstring::npos,
                        "unread report: the heading does not call a composite made with a calibration uncalibrated");
                    const auto unread_status=SavedCaptureStatus(unread);
                    check(unread_status.find(L"保存済み: ")==0 && unread_status.find(L"合成画像は作りましたが")!=std::wstring::npos && unread_status.find(L"確かめられませんでした")!=std::wstring::npos &&
                        unread_status.find(L"位置はライブに渡していません")!=std::wstring::npos && unread_status.find(L"合成は作れませんでした")==std::wstring::npos && unread_status.find(L"G4")==std::wstring::npos,
                        "unread report: the row says the composite was made, was not confirmed and gave no position to the live C");
                    const auto unread_log=captured.str().substr(before_unread);
                    check(unread_log.find("pair_review_report_unverified=1 files_retained=1 position_given_to_live=0")!=std::string::npos && unread_log.find("pair_composite_failed")==std::string::npos &&
                        unread_log.find("pair_review_confirmed_position")==std::string::npos && unread_log.find("pair_review_registration")==std::string::npos && unread_log.find(work.string())==std::string::npos,
                        "unread report: logged as not confirmed, no line of the record, no path");
                    ApplyOrEndCapture(unread);
                    const auto now=live_runtime->Status().placement;
                    check(!live_capture_held && !pending_confirmed && !now.capturing && now.source==LivePlacementSource::manual && now.serial==position_before.serial &&
                        LivePlacementSameMapping(now.mapping,position_before.mapping),"unread report: nothing is applied and the position is free again");
                }
                // The window is over before the composite begins and the capture was given a position: the JPEG is drawn with that position, with no
                // stage run (every stage is dropped for the time), and the JPEG and the report are written.
                {
                    const bool began_late=BeginLiveCapture(live_runtime->CurrentPlan());
                    check(began_late && live_capture_held && pending_confirmed,"late with a position: a capture holds the position");
                    const auto given_late=pending_confirmed;
                    a0::m2::detail::SetReviewDeadlineExpiresAtCheckTestHook(1);
                    const auto late=capture(v3.folder,m2e::MountOrientation::normal,std::nullopt,pending_confirmed);
                    a0::m2::detail::SetReviewDeadlineExpiresAtCheckTestHook(0);
                    check(late.capture.success && late.capture.closed && late.review && !late.composite_failure && !late.composite_skip && late.deadline_passed && late.review->deadline_passed,
                        "late with a position: the composite is made and the window is said to be passed");
                    if(late.review && late.review->fixed_composite_registration && given_late){
                        const auto& record=*late.review->fixed_composite_registration;
                        check(record.registration.level.level==m2e::GeometryLevel::confirmed && record.registration.confirmed_check && record.registration.confirmed_check->used &&
                            record.registration.confirmed_position && record.registration.confirmed_position->serial==given_late->serial &&
                            LivePlacementSameMapping(record.registration.level.mapping,given_late->mapping),"late with a position: drawn with the position that was given");
                        check(all_dropped_for_time(record.registration.time_budget),"late with a position: every stage was dropped for the time");
                        check(record.registration.gate.state==m2e::registration_gate::GateState::not_run,"late with a position: the gate was not run, so nothing is said to have passed");
                    }else check(false,"late with a position: the record is there");
                    if(late.review){const auto files=files_of_review(late.review->jpeg.parent_path());check(files.jpegs==1 && files.reports==1 && files.others==0,"late with a position: one JPEG and one report");}
                    EndLiveCaptureHold();
                }
                // A pair asked for while the check of a hand press runs (the check is held until the capture's result is in): through the worker, the
                // report has the position that was drawn when the pair was asked for, and the press that was checked meanwhile moves nothing.
                {
                    std::atomic<bool> open{false};
                    const auto real=MakeWindowHandChecker(v3.loaded);
                    live_hand_check_override=[real,&open](const m2e::RegisteredMapping& base,const m2e::HandCounts& total){
                        while(!open.load())std::this_thread::sleep_for(std::chrono::milliseconds(2));
                        return real(base,total);};
                    PrepareLiveRuntime();   // the same condition: the position is carried
                    check(live_runtime!=nullptr,"in flight: a runtime");
                    const bool was_stopping=stopping;
                    if(live_runtime){
                        live_runtime->PublishBase(plan);
                        (void)live_runtime->RunPass(no_frames,never);
                        const auto table=live_runtime->CurrentPlan();
                        {std::lock_guard lock(merged.mutex);merged.drawn_plan=table;}
                        stopping=false;
                        hand_checks_running=0;
                        PressLiveHand(LiveHandButton::up);
                        for(int i=0;i<1000 && hand_checks_running==0;++i)std::this_thread::sleep_for(std::chrono::milliseconds(2));
                        const auto asked=live_runtime->Status().placement;
                        const bool began_in_flight=BeginLiveCapture(table);
                        check(began_in_flight && hand_checks_running==1 && LiveHandBusy() && pending_confirmed && pending_confirmed->serial==asked.serial,
                            "in flight: the pair is taken while the check of a press runs");
                        const auto in_flight=through_worker();
                        check(capture_status==std::wstring(L"AとBのシャッターを続けて1回ずつ切り、原画像と確認用Merge JPEGを保存しています…\n")+WidenUtf8(LiveCaptureUnenteredAskText(1)),
                            "in flight: the row of the running capture says the press that it does not take in");
                        capture_unentered_presses=0;
                        open=true;
                        DrainLiveHand();
                        check(in_flight.review && in_flight.review->fixed_composite_registration,"in flight: a composite is made");
                        if(in_flight.review && in_flight.review->fixed_composite_registration){
                            const auto saved=m2e::LoadSavedStillReview(in_flight.review->report);
                            const auto& position=saved.fixed_composite_registration?saved.fixed_composite_registration->registration.confirmed_position:std::optional<m2e::ConfirmedPosition>{};
                            check(position && position->serial==asked.serial && position->source==m2e::ConfirmedPositionSource::manual && asked.hand_entered && position->manual_entered &&
                                *position->manual_entered==*asked.hand_entered && LivePlacementSameMapping(position->mapping,asked.mapping),
                                "in flight: the report's position is the one drawn when the pair was asked for");
                        }
                        ApplyOrEndCapture(in_flight);
                        const auto after=live_runtime->Status().placement;
                        check(!live_capture_held && !LiveHandBusy() && after.serial==asked.serial && LivePlacementSameMapping(after.mapping,asked.mapping) && after.hand_entered==asked.hand_entered,
                            "in flight: the press checked during the capture did not move the position");
                    }
                    stopping=was_stopping;
                    live_hand_check_override=nullptr;
                    {std::lock_guard lock(merged.mutex);merged.drawn_plan.reset();}
                    registered_ids={};
                }
            }
            EndLiveCaptureHold();
            live_placement_carry={};live_runtime.reset();fixed_source={};
        }
        // 2. A revision chain with a gap is a damaged condition: no composite, the originals are kept, the reason is on the row.
        {
            const auto gap=ps::MakeSettings(work/"settings-gap",profile,m2e::MountOrientation::normal,raster);
            const auto revisions=gap.folder/std::string(m2e::kFixedCompositeRevisionFolderName);
            const auto second=ps::SampleCondition(gap.folder,profile,m2e::MountOrientation::normal,raster,2,ps::Sha(revisions/"r000001.json"),m2e::FixedCompositeRevisionKind::values);
            m2e::WriteFixedCompositeConditionV3(revisions,second);
            std::filesystem::remove(revisions/"r000001.json");
            const auto r=capture(gap.folder);
            check(kept(r) && *r.composite_skip==m2e::FixedCompositeSkip::condition_invalid,"gap: condition-invalid, originals kept");
            check(SavedCaptureStatus(r).find(L"合成はしていません")!=std::wstring::npos,"gap: the row says the composite was not made");
        }
        // 2b. A hand adjustment beyond the pose range is a condition that is intact: the composite is not made, the originals are kept,
        // and the row says the adjustment is beyond the range (not that the condition must be made again).
        {
            const auto beyond=ps::MakeSettings(work/"settings-beyond",profile,m2e::MountOrientation::normal,raster);
            const auto revisions=beyond.folder/std::string(m2e::kFixedCompositeRevisionFolderName);
            auto second=ps::SampleCondition(beyond.folder,profile,m2e::MountOrientation::normal,raster,2,ps::Sha(revisions/"r000001.json"),m2e::FixedCompositeRevisionKind::values);
            second.revision.change={};second.revision.change.kind=m2e::FixedCompositeRevisionKind::manual_adjustment;
            second.revision.change.entered=m2e::FixedCompositeRevisionChangeV3::Entered{1,0,0};second.revision.change.maximum_seam_displacement_px=1;
            second.base_pose.tx_mm=second.registration.envelope.position_mm*8;
            m2e::WriteFixedCompositeConditionV3(revisions,second);
            const auto r=capture(beyond.folder);
            check(kept(r) && *r.composite_skip==m2e::FixedCompositeSkip::pose_outside_envelope,"beyond the range: pose-outside-envelope, originals kept");
            const auto row=SavedCaptureStatus(r);
            check(row.find(L"手直しが、範囲の外です")!=std::wstring::npos && row.find(L"校正をやり直してください")!=std::wstring::npos && row.find(L"rollback")==std::wstring::npos && row.find(L"作り直してください")==std::wstring::npos,
                "beyond the range: the row says the adjustment is beyond the range, not that the condition is broken");
        }
        // 3. A v2 file together with a revision is two sources.
        {
            const auto both=ps::MakeSettings(work/"settings-both",profile,m2e::MountOrientation::normal,raster);
            m2e::FixedCompositeV2Request request;
            request.profile_file=m2e::CopyFixedCompositeProfile(both.folder,profile,ps::Hash());request.profile_bytes=profile;request.orientation=m2e::MountOrientation::normal;
            request.raster=raster;request.scale_auto_correction_max_percent=1;request.seam_column=ps::kSeam;request.seam_origin=m2e::FixedSeamOrigin::operator_set;
            const auto v2=m2e::MakeFixedCompositeConditionV2(request,std::chrono::system_clock::now(),ps::Hash(),m2e::FixedCompositeCreationCheck([](const m2e::FixedCompositeConditionV2&,const m2e::FixedCompositeProfileBinding&){}));
            m2e::WriteFixedCompositeConditionV2(both.folder/m2e::kFixedCompositeConditionName,v2);
            const auto r=capture(both.folder);
            check(kept(r) && *r.composite_skip==m2e::FixedCompositeSkip::condition_invalid,"v2 with a revision: condition-invalid, originals kept");
            check(captured.str().find("two sources")!=std::string::npos,"v2 with a revision: the log says why");
            // 4. The v2 file alone is the composite it always was (report v7, no v8 lines on the row).
            std::filesystem::remove_all(both.folder/std::string(m2e::kFixedCompositeRevisionFolderName));
            const auto before=captured.str().size();
            const auto only=capture(both.folder);
            check(only.review && only.review->fixed_composite_lens && !only.review->fixed_composite_registration && !only.composite_skip,"v2 alone: the v7 composite");
            check(captured.str().find("pair_review_fixed_composite_lens ",before)!=std::string::npos && captured.str().find("pair_review_registration",before)==std::string::npos,"v2 alone: its own log lines, none of v8");
            if(only.review)check(SavedCaptureStatus(only).find(L"位置合わせを")==std::wstring::npos && SavedCaptureStatus(only).find(L'\n')==std::wstring::npos,"v2 alone: one line on the row");
        }
        // 5. No condition at all: the originals are kept, the reason is condition-absent, nothing is logged as unusable.
        {
            std::filesystem::create_directories(work/"settings-none");
            const auto before=captured.str().size();
            const auto r=capture(work/"settings-none");
            check(kept(r) && *r.composite_skip==m2e::FixedCompositeSkip::condition_absent,"none: condition-absent");
            check(captured.str().find("pair_fixed_composite_condition_unusable",before)==std::string::npos,"none: not logged as unusable");
        }
        // 6. A condition v3 for the other mounting: the writer refuses before it creates anything, the originals are kept.
        {
            const auto r=capture(v3.folder,m2e::MountOrientation::rotated_180);
            check(kept(r) && *r.composite_skip==m2e::FixedCompositeSkip::orientation_differs,"v3: orientation-differs, originals kept");
        }
        // 7. The composite step throws after both originals are saved (#417 M2). The capture is complete: the originals stay, the row says
        // so and why, no composite is left behind, and the next shot is allowed (success and closed, as after a skip).
        const auto composites_under_reviews=[&]{
            unsigned count=0;std::error_code ec;
            for(const auto& entry:std::filesystem::recursive_directory_iterator(work/"reviews",ec))if(entry.path().filename()==L"uncalibrated-review.jpg")++count;
            return count;
        };
        const auto failed_but_kept=[&](const CaptureUiOutcome& r){
            return r.capture.success && r.capture.closed && !r.review && !r.composite_skip && r.composite_failure && std::filesystem::exists(r.originals[0]) && std::filesystem::exists(r.originals[1]);
        };
        // What a composite made after the window closed looks like: kept, with its JPEG and its report (one of each, nothing else in the folder),
        // the window said to be passed, and the row saying the composite was made. `every_stage_dropped`: no stage ran. `gate_measured`: the
        // window was found closed only after the gate (the gate is measured before the JPEG is written, with the photo correction), so the gate
        // ran in time and its result stays; otherwise the gate was not run and the time budget names it as dropped.
        const auto made_after_the_window=[&](const CaptureUiOutcome& r,const std::string& log,const char* label,bool every_stage_dropped,bool gate_measured){
            const std::string name(label);
            check(r.capture.success && r.capture.closed && r.review && !r.composite_failure && !r.composite_skip && !r.report_unverified,(name+": the composite is kept").c_str());
            check(r.deadline_passed && r.review && r.review->deadline_passed,(name+": the outcome says the window was passed").c_str());
            if(!r.review)return;
            const auto files=files_of_review(r.review->jpeg.parent_path());
            check(files.jpegs==1 && files.reports==1 && files.others==0 && std::filesystem::exists(r.review->jpeg) && std::filesystem::exists(r.review->report),(name+": one JPEG and one report, nothing else").c_str());
            bool loads=false;m2e::SavedStillReview saved;
            try{saved=m2e::LoadSavedStillReview(r.review->report);loads=true;}catch(const std::exception&){}
            check(loads && saved.fixed_composite_registration,(name+": the report reads back").c_str());
            if(loads && saved.fixed_composite_registration){
                const auto& record=saved.fixed_composite_registration->registration;
                bool gate_dropped=false,gate_skipped=false;
                for(const auto& skipped:record.time_budget.skipped){
                    gate_dropped=gate_dropped || (skipped.stage==m2e::ReviewStage::gate && skipped.reason=="time-budget");
                    gate_skipped=gate_skipped || skipped.stage==m2e::ReviewStage::gate;
                }
                if(gate_measured){
                    check(record.gate.state!=m2e::registration_gate::GateState::not_run,(name+": the gate measured before the JPEG keeps its result").c_str());
                    check(!gate_skipped,(name+": the time budget in the report does not name the gate as dropped").c_str());
                }else{
                    check(record.gate.state==m2e::registration_gate::GateState::not_run,(name+": the gate was not run").c_str());
                    check(gate_dropped,(name+": the time budget in the report names the gate as dropped").c_str());
                }
                if(every_stage_dropped)check(all_dropped_for_time(record.time_budget),(name+": every stage was dropped for the time").c_str());
            }
            const auto status=SavedCaptureStatus(r);
            check(status.find(L"保存済み: ")==0 && status.find(L"制限時間")!=std::wstring::npos && status.find(L"合成は作れています")!=std::wstring::npos &&
                status.find(L"合成は作れませんでした")==std::wstring::npos,(name+": the row says the window was passed and the composite was made").c_str());
            check(log.find("pair_review_after_deadline=1 files_retained=1")!=std::string::npos && log.find("pair_composite_failed")==std::string::npos &&
                log.find("pair_review_failure")==std::string::npos && log.find(work.string())==std::string::npos,(name+": logged as kept, not as a failure, no path").c_str());
        };
        {   // 7a. The 180-second window is over before the composite begins: the composite is made all the same (every stage dropped, the condition's
            // own position), with its JPEG and its report; the window is said to be passed and nothing is said to have passed the gate.
            const auto before=captured.str().size();const auto composites=composites_under_reviews();
            const auto r=capture(v3.folder,m2e::MountOrientation::normal,Clock::now()+std::chrono::milliseconds(1));
            made_after_the_window(r,captured.str().substr(before),"expired window",true,false);
            check(composites_under_reviews()==composites+1,"expired window: exactly one composite was added");
            if(r.review && r.review->fixed_composite_registration)check(r.review->fixed_composite_registration->registration.level.level==m2e::GeometryLevel::g4,"expired window: no position given, drawn with the condition's own (G4)");
        }
        // 7a'. The window is over at each of the seven places where the writer asks whether it is. The n-th check and every later one find the
        // deadline passed; the composite, its JPEG and its report are there every time, one of each. An 8th check does not exist (the last case below
        // is an ordinary capture), so the seven are all of them.
        for(unsigned site=1;site<=7;++site){
            const auto before=captured.str().size();const auto composites=composites_under_reviews();
            a0::m2::detail::SetReviewDeadlineExpiresAtCheckTestHook(site);
            const auto r=capture(v3.folder);
            a0::m2::detail::SetReviewDeadlineExpiresAtCheckTestHook(0);
            // The first two checks come before the stages are planned: nothing runs. The third finds the stages done before the gate, and drops
            // the gate. The four after it (the JPEG and its file) come after the gate was measured in time: its result stays.
            made_after_the_window(r,captured.str().substr(before),("deadline found passed at check "+std::to_string(site)).c_str(),site<=2,site>=4);
            check(composites_under_reviews()==composites+1,("deadline found passed at check "+std::to_string(site)+": exactly one composite was added").c_str());
        }
        {
            const auto composites=composites_under_reviews();
            a0::m2::detail::SetReviewDeadlineExpiresAtCheckTestHook(8);
            const auto r=capture(v3.folder);
            a0::m2::detail::SetReviewDeadlineExpiresAtCheckTestHook(0);
            check(r.capture.success && r.capture.closed && r.review && !r.composite_failure && !r.deadline_passed && r.review && !r.review->deadline_passed && composites_under_reviews()==composites+1,
                "an 8th check does not exist: the capture is an ordinary one, so the writer asks seven times");
        }
        {   // 7b. Another failure after the JPEG is renamed and before its report exists: the JPEG would pass for a finished composite.
            static std::filesystem::path reviews_root;reviews_root=work/"reviews";
            a0::m2::detail::SetBeforePartialFlushTestHook([]{
                // Takes the report's partial name, so that writing the report fails after the JPEG is in place.
                std::error_code ec;
                for(const auto& entry:std::filesystem::recursive_directory_iterator(reviews_root,ec))
                    if(entry.path().filename()==L"uncalibrated-review.jpg.partial"){std::ofstream blocker(entry.path().parent_path()/L"uncalibrated-review.json.partial",std::ios::binary);blocker<<"x";}
            });
            const auto before=captured.str().size();const auto composites=composites_under_reviews();
            const auto r=capture(v3.folder);
            a0::m2::detail::SetBeforePartialFlushTestHook(nullptr);
            check(failed_but_kept(r) && *r.composite_failure==CompositeFailureReason::other,"report blocked: originals kept, reason error");
            check(r.composite_cleanup==ReportlessCleanup::removed && composites_under_reviews()==composites,"report blocked: the JPEG without a report is removed");
            const auto status=SavedCaptureStatus(r);
            check(status.find(L"合成は作れませんでした")!=std::wstring::npos && status.find(L"原画像2枚は保存済みです")!=std::wstring::npos && status.find(L"詳細はログ")!=std::wstring::npos,"report blocked: the row says why in a few words");
            const auto log=captured.str().substr(before);
            check(log.find("pair_composite_failed=1 reason=error originals_saved=2 calibrated=0 report_less_jpeg=removed")!=std::string::npos && log.find(work.string())==std::string::npos,"report blocked: logged, no path in the log");
        }
        {   // 7b'. The window is over and another failure follows (the report cannot be written): the deadline is not the reason, because the
            // registered composite is not stopped by it. The reason is the error, and the row does not say that the 180 seconds were not enough.
            static std::filesystem::path reviews_root;reviews_root=work/"reviews";
            a0::m2::detail::SetBeforePartialFlushTestHook([]{
                std::error_code ec;
                for(const auto& entry:std::filesystem::recursive_directory_iterator(reviews_root,ec))
                    if(entry.path().filename()==L"uncalibrated-review.jpg.partial"){std::ofstream blocker(entry.path().parent_path()/L"uncalibrated-review.json.partial",std::ios::binary);blocker<<"x";}
            });
            const auto before=captured.str().size();
            const auto r=capture(v3.folder,m2e::MountOrientation::normal,Clock::now()+std::chrono::milliseconds(1));
            a0::m2::detail::SetBeforePartialFlushTestHook(nullptr);
            check(failed_but_kept(r) && *r.composite_failure==CompositeFailureReason::other,"expired window and a report that cannot be written: the reason is the error, not the time");
            const auto status=SavedCaptureStatus(r);
            check(status.find(L"合成は作れませんでした")!=std::wstring::npos && status.find(L"180")==std::wstring::npos,"expired window and a report that cannot be written: the row does not blame the 180 seconds");
            check(captured.str().substr(before).find("reason=error")!=std::string::npos && captured.str().substr(before).find("reason=time_limit")==std::string::npos,"expired window and a report that cannot be written: logged as an error");
        }
        {   // 7c. The shot after a failed composite is an ordinary one.
            const auto composites=composites_under_reviews();
            const auto r=capture(v3.folder);
            check(r.capture.success && r.capture.closed && r.review && !r.composite_failure && composites_under_reviews()==composites+1,"after a failed composite: the next shot makes its composite");
        }
        // The window of the next two cases. 7d needs every stage planned (the plan keeps all of them from a little over 90 s: the stage
        // costs and the tail reserve of the design), so that the gate is measured before the JPEG and not dropped by the first plan. 7e needs
        // only that the composite and its report are written inside it: four times what the first shot took.
        const Clock::duration window_all_stages=std::chrono::seconds(100);
        const auto closing_window=std::max<Clock::duration>(std::chrono::seconds(15),first_took*4);
        static Clock::time_point window_closes;
        const auto sleep_until_window_closes=[]{std::this_thread::sleep_until(window_closes+std::chrono::milliseconds(50));};
        {   // 7d. The window closes after the composite JPEG is saved and verified, before the report (the owner's decision): the composite is
            // kept, the report is written and the row says the window was passed. The gate is measured before the JPEG is written (with the
            // photo correction), so it ran in time and the closed window does not take its result away.
            window_closes=Clock::now()+window_all_stages;
            a0::m2::detail::SetAfterReviewJpegTestHook(+sleep_until_window_closes);
            const auto before=captured.str().size();const auto composites=composites_under_reviews();
            const auto r=capture(v3.folder,m2e::MountOrientation::normal,window_closes);
            a0::m2::detail::SetAfterReviewJpegTestHook(nullptr);
            check(r.capture.success && r.capture.closed && r.review && !r.composite_failure && !r.composite_skip,"window closed after the JPEG: the composite is kept");
            check(r.deadline_passed && r.review && r.review->deadline_passed && Clock::now()>window_closes,"window closed after the JPEG: the outcome says the window was passed");
            check(composites_under_reviews()==composites+1 && r.review && std::filesystem::exists(r.review->jpeg) && std::filesystem::exists(r.review->report),"window closed after the JPEG: the JPEG and its report are both there");
            if(r.review){
                bool loads=false;m2e::SavedStillReview saved;
                try{saved=m2e::LoadSavedStillReview(r.review->report);loads=true;}catch(const std::exception&){}
                check(loads && saved.fixed_composite_registration && saved.fixed_composite_registration->registration.gate.state!=m2e::registration_gate::GateState::not_run,
                    "window closed after the JPEG: the report reads back with the gate measured before the JPEG");
                bool gate_skipped=false;
                if(loads && saved.fixed_composite_registration)for(const auto& skipped:saved.fixed_composite_registration->registration.time_budget.skipped)gate_skipped=gate_skipped || skipped.stage==m2e::ReviewStage::gate;
                check(loads && saved.fixed_composite_registration && !gate_skipped,"window closed after the JPEG: the time budget in the report does not name the gate as dropped");
                check(r.review->fixed_composite_registration && r.review->fixed_composite_registration->registration.gate.state!=m2e::registration_gate::GateState::not_run &&
                    loads && saved.fixed_composite_registration && r.review->fixed_composite_registration->registration.gate.state==saved.fixed_composite_registration->registration.gate.state,
                    "window closed after the JPEG: the result has the gate measured, as the report says");
            }
            const auto status=SavedCaptureStatus(r);
            check(status.find(L"保存済み: ")==0 && status.find(L"制限時間")!=std::wstring::npos && status.find(L"合成は作れています")!=std::wstring::npos &&
                status.find(L"合成は作れませんでした")==std::wstring::npos,"window closed after the JPEG: the row says the window was passed and the composite was made");
            const auto log=captured.str().substr(before);
            check(log.find("pair_review_after_deadline=1 files_retained=1")!=std::string::npos && log.find("pair_composite_failed")==std::string::npos && log.find("pair_review_failure")==std::string::npos,
                "window closed after the JPEG: logged as kept, not as a failure");
        }
        {   // 7e. The window closes after the report is saved and before the writer returns: both files stay and the row says the composite was made
            // (this used to be a failure that left the JPEG and the report in place and told the operator that nothing was made).
            window_closes=Clock::now()+closing_window;
            a0::m2::detail::SetBeforeReviewReturnTestHook(+sleep_until_window_closes);
            const auto before=captured.str().size();const auto composites=composites_under_reviews();
            const auto r=capture(v3.folder,m2e::MountOrientation::normal,window_closes);
            a0::m2::detail::SetBeforeReviewReturnTestHook(nullptr);
            check(r.capture.success && r.capture.closed && r.review && !r.composite_failure && !r.composite_skip && r.deadline_passed,"window closed after the report: the composite is kept and the window was passed");
            check(composites_under_reviews()==composites+1 && r.review && std::filesystem::exists(r.review->jpeg) && std::filesystem::exists(r.review->report),"window closed after the report: the JPEG and its report are both there");
            if(r.review){
                bool loads=false;m2e::SavedStillReview saved;
                try{saved=m2e::LoadSavedStillReview(r.review->report);loads=true;}catch(const std::exception&){}
                check(loads && saved.fixed_composite_registration,"window closed after the report: the report reads back");
            }
            const auto status=SavedCaptureStatus(r);
            check(status.find(L"制限時間")!=std::wstring::npos && status.find(L"合成は作れています")!=std::wstring::npos && status.find(L"合成は作れませんでした")==std::wstring::npos,
                "window closed after the report: the row says the window was passed and the composite was made");
            check(captured.str().substr(before).find("pair_composite_failed")==std::string::npos,"window closed after the report: not logged as a failure");
        }
        // Both verified originals had already been published when the camera deadline passed.
        {
            pair_capture_backend=[&](const std::array<std::wstring,2>& wanted,Clock::time_point deadline){
                auto pair=good_backend(wanted,deadline);
                pair.complete=false;pair.error="synthetic camera cleanup deadline";
                return pair;
            };
            const auto r=capture(v3.folder,m2e::MountOrientation::normal,Clock::now()-std::chrono::milliseconds(1));
            pair_capture_backend=good_backend;
            check(r.pair_originals_published && !r.capture.success && r.capture.closed && r.camera_deadline_passed &&
                r.review && std::filesystem::exists(r.review->jpeg) && std::filesystem::exists(r.review->report),
                "camera cleanup past the deadline: the verified pair still produces its composite and report");
            check(SavedCaptureStatus(r).find(WidenUtf8(capture_stage_text::kDeadlineWarning.text))!=std::wstring::npos,
                "camera cleanup past the deadline: the status keeps the camera failure visible beside the composite");
        }
        // 8. The originals themselves are not saved: the failure it always was (no composite step, no 'originals saved').
        {
            const auto before=captured.str().size();
            pair_capture_backend=[](const std::array<std::wstring,2>&,Clock::time_point){VerifiedStillPair pair;pair.complete=false;pair.error="synthetic save failure";pair.shutter_dispatched={true,true};return pair;};
            const auto r=capture(v3.folder);
            pair_capture_backend=good_backend;
            check(!r.capture.success && !r.composite_failure && !r.review && !r.composite_skip && r.originals[0].empty(),"original save failure: still a failure, nothing claimed as saved");
            check(captured.str().substr(before).find("pair_review_failure: synthetic save failure")!=std::string::npos && captured.str().substr(before).find("pair_composite_failed")==std::string::npos,"original save failure: logged as before");
        }
        // 9. An exception that carries a path (a filesystem_error) is summarised: no path on the screen's error text or in the log.
        {
            const auto before=captured.str().size();
            pair_capture_backend=[&](const std::array<std::wstring,2>&,Clock::time_point)->VerifiedStillPair{
                throw std::filesystem::filesystem_error("create",work/"private-folder"/"pair.jpg",std::make_error_code(std::errc::permission_denied));
            };
            const auto r=capture(v3.folder);
            pair_capture_backend=good_backend;
            const auto log=captured.str().substr(before);
            check(!r.capture.success && r.capture.error.find("private-folder")==std::string::npos && r.capture.error.find(work.string())==std::string::npos && !r.capture.error.empty(),"filesystem_error: the error text has no path");
            check(log.find("pair_review_failure: filesystem error:")!=std::string::npos && log.find("private-folder")==std::string::npos && log.find(work.string())==std::string::npos,"filesystem_error: the log has no path");
        }
        // 10. The pair stopped in the preflight (#430): the per-body sentences reach the outcome, nothing is claimed as saved, and the text
        // carries the notice codes but no path and no identifier. A pair that stopped after a shutter keeps its earlier text.
        {
            pair_capture_backend=[](const std::array<std::wstring,2>&,Clock::time_point){
                VerifiedStillPair pair;pair.complete=false;pair.error="CAM-A preflight: pending capture completion code=0xc102 phase=before_shutter; CAM-B preflight: pending capture completion code=0xc102 phase=before_shutter";
                for(int i=0;i<2;++i){pair.preflight_checked[i]=true;pair.preflight[i].closed=true;pair.preflight[i].kind=StillPreflightKind::Event;pair.preflight[i].event_code=0xc102;}
                return pair;
            };
            const auto r=capture(v3.folder);
            check(!r.capture.success && r.preflight_refused && r.originals[0].empty(),"preflight stop: a failure, nothing claimed as saved");
            check(r.preflight_status.find(L"A：前の撮影の『撮影終了』の知らせが本体に残っていました（0xC102）")!=std::wstring::npos &&
                r.preflight_status.find(L"B：前の撮影の『撮影終了』の知らせが本体に残っていました（0xC102）")!=std::wstring::npos &&
                r.preflight_status.find(L"どちらもシャッターは切っていません")!=std::wstring::npos && r.preflight_status.find(work.wstring())==std::wstring::npos,"preflight stop: both bodies are named with their code");
            pair_capture_backend=[](const std::array<std::wstring,2>&,Clock::time_point){VerifiedStillPair pair;pair.complete=false;pair.error="after shutter";pair.shutter_dispatched={true,false};return pair;};
            const auto after=capture(v3.folder);
            pair_capture_backend=good_backend;
            check(!after.preflight_refused && after.preflight_status.empty() && after.late_object_status.empty(),"stop after a shutter: no preflight text");
        }
    }catch(const std::exception& error){
        ++failures;captured<<"pair_v3_ui_exception: "<<error.what()<<'\n';
    }
    std::cout.rdbuf(original_buffer);
    std::cout<<captured.str();
    pair_capture_backend=nullptr;
    pair_settings_folder_override.reset();pair_review_root_override.reset();
    std::error_code ignored;std::filesystem::remove_all(work,ignored);
    CheckButtonLayouts([&](bool ok){check(ok,"button layout");}); // #437
    Log(std::string("pair_v3_ui_result=")+(failures?"FAIL":"PASS")+" checks="+std::to_string(checks)+" failures="+std::to_string(failures));
    return failures?1:0;
}
LRESULT CALLBACK WindowProc(HWND hwnd,UINT message,WPARAM w,LPARAM l){
    switch(message){
    case WM_SIZE:
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
        settings_write_drawn_serial=0; // the width of the lines is judged at paint time: a resized window has drawn nothing yet
#endif
        LayoutButtons(hwnd);return 0;
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    case WM_GETMINMAXINFO:if(SettingsWriteMinTrack(reinterpret_cast<MINMAXINFO*>(l)))return 0;break;
#endif
    case WM_COMMAND:{
        const int id=LOWORD(w),camera_index=(id-100)/10,action=(id-100)%10;
        if(id>=100 && id<=112 && camera_index<2 && action<3 && HIWORD(w)==BN_CLICKED && reinterpret_cast<HWND>(l)==focus_buttons[camera_index][action]){
            if(camera_end_restart_smoke)return 0;
            auto& camera=*cameras[camera_index];const bool queued=camera.focus_mailbox.TryQueue(static_cast<PreviewFocusAction>(action),CanFocus(camera));
            Log(camera.alias+" ui_focus="+std::to_string(action)+" queued="+std::to_string(queued));if(queued)camera.FocusStatus(L"操作を受け付けました…");return 0;
        }
        if((id==200 || id==201) && HIWORD(w)==BN_CLICKED && reinterpret_cast<HWND>(l)==capture_buttons[id-200]){RequestCapture(id-200);return 0;}
        if(id==400 && HIWORD(w)==BN_CLICKED && reinterpret_cast<HWND>(l)==pair_button){RequestCapture(2);return 0;}
        if(id==401 && HIWORD(w)==BN_CLICKED && reinterpret_cast<HWND>(l)==review_button && PressReviewToggle())return 0;
        if(id==404 && HIWORD(w)==BN_CLICKED && reinterpret_cast<HWND>(l)==seam_button){
            // Display only: the seam line over C. Nothing about the composite changes.
            SetSeamLineShown(SendMessageW(seam_button,BM_GETCHECK,0,0)==BST_CHECKED);return 0;
        }
        if(id==402 && HIWORD(w)==BN_CLICKED && reinterpret_cast<HWND>(l)==inspect_button){
            try{OpenSavedInspector();}catch(const std::exception&){capture_status=L"拡大確認画面を開けませんでした。撮影結果は保存されています。";}return 0;
        }
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
        if(HandleSettingsWriteCommand(id,HIWORD(w),reinterpret_cast<HWND>(l)))return 0;
#endif
#if defined(A0_ENABLE_WPD_RECALIBRATION)
        if(HandleRecalibrationCommand(id,HIWORD(w),reinterpret_cast<HWND>(l)))return 0;
#endif
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
        if(id==kLiveProbeButtonId && HIWORD(w)==BN_CLICKED && reinterpret_cast<HWND>(l)==live_probe_button){RequestLiveProbe();return 0;}
#endif
        if(id==405 && HIWORD(w)==BN_CLICKED && reinterpret_cast<HWND>(l)==settings_button){RequestSettingsRead();return 0;}
        if(id==403 && HIWORD(w)==BN_CLICKED && reinterpret_cast<HWND>(l)==session_button){PressLiveSession([]{if(preview_restart_override)preview_restart_override();else DefaultLiveRestart();});return 0;} // the replacement (the smokes') is chosen here, when the press runs
        if(HandleLiveHandCommand(id,HIWORD(w),reinterpret_cast<HWND>(l)))return 0; // the hand buttons of the live C (#437 stage 2)
        if(id>=300 && id<=304 && HIWORD(w)==BN_CLICKED && reinterpret_cast<HWND>(l)==merge_buttons[id-300]){PressMergeButton(id);return 0;}break;}
    case WM_MOUSEACTIVATE:if(const auto eaten=AfMouseActivateOf(hwnd,l))return eaten;break; // #426: the click that raises the window is not a click on a picture
    case WM_LBUTTONDOWN:HandleAfPointClick(hwnd,static_cast<short>(LOWORD(l)),static_cast<short>(HIWORD(l)));return 0; // #426
    case WM_PAINT:{
        PAINTSTRUCT ps{};auto dc=BeginPaint(hwnd,&ps);RECT r;GetClientRect(hwnd,&r);PreviewBackBuffer frame(dc,r.right,r.bottom);
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
        settings_write_drawn_serial=0; // no confirmation counts as drawn unless this paint presents it whole
#endif
        if(auto offscreen=frame.DrawingContext()){
            const auto drawn=Paint(offscreen,r);
            if(frame.Present(dc)){
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
                settings_write_drawn_serial=settings_write_paint_serial;
#endif
                for(size_t i=0;i<2;++i){auto& c=*cameras[i];std::lock_guard lock(c.mutex);if(drawn[i]>c.paint_sequence){++c.painted;c.paint_sequence=drawn[i];}
                    if(drawn[4+i]>c.level_paint_sequence){++c.level_painted;c.level_paint_sequence=drawn[4+i];}}
                std::lock_guard lock(merged.mutex);if(drawn[2]>merged.paint_sequence){++merged.painted;merged.paint_sequence=drawn[2];}
                if(drawn[3])++review_painted;
            }
        }EndPaint(hwnd,&ps);return 0;}
    case WM_ERASEBKGND:return 1;
    case WM_KEYDOWN:if(w==VK_ESCAPE)SendMessageW(hwnd,WM_CLOSE,0,0);return 0;
    case WM_CLOSE:closing=true;stopping=true;capture_stop_requested=true;capture_pending.reset();
        if(settings_stop)settings_stop->store(true); // Only set. The read ends, closes its body, then the window goes.
#if defined(A0_ENABLE_WPD_RECALIBRATION)
        RecalibrationOnClose(); // a job in progress is asked to stop; the window goes when it has ended
#endif
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
        if(SettingsWriteBusy())return 0; // the wait notice (SettingsWriteHoldsWindow) owns the title; a repeated request must not bring the first wording back
#endif
        SetWindowTextW(hwnd,L"A0 - stopping both cameras / finishing current save...");return 0;
    case WM_TIMER:
        // Every path that sets `closing` (finite runs, failures) also stops a running settings read.
        if(closing && settings_stop)settings_stop->store(true);
        if(manual_restart_waiting && CanFocus(*cameras[0]) && CanFocus(*cameras[1])){
            manual_restart_waiting=false;capture_status=L"ライブビューを再開しました。撮影ボタンで両Liveを停止して撮影・PC保存できます。";
            Log("manual_preview_restart_live=1 both_fresh=1");
        }
        {const auto cameras_state=CurrentCameraButtons();
            for(int i=0;i<2;++i)for(auto button:focus_buttons[i])if(button)EnableWindow(button,cameras_state.focus[i]);
            for(auto button:capture_buttons)if(button)EnableWindow(button,cameras_state.shot);
            if(pair_button)EnableWindow(pair_button,cameras_state.shot);}
        UpdateHandControls();
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
        if(live_probe_button)EnableWindow(live_probe_button,LiveProbeCanPress());
#endif
        {const auto result_state=CurrentResultButtons();
            if(review_button){EnableWindow(review_button,result_state.review);SetWindowTextW(review_button,result_state.review_label);}
            if(inspect_button)EnableWindow(inspect_button,result_state.inspect);
            if(settings_button)EnableWindow(settings_button,result_state.settings);}
#if defined(A0_ENABLE_WPD_RECALIBRATION)
        UpdateRecalibrationControls(hwnd);
#endif
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
        SettingsWriteTimer();
#endif
        if(session_button){
            const auto session_state=CurrentSessionButton();
            EnableWindow(session_button,session_state.enabled);
            SetWindowTextW(session_button,session_state.label);
        }
        {const auto merge_state=CurrentMergeButtons();
            for(int i=0;i<5;++i)if(merge_buttons[i])EnableWindow(merge_buttons[i],merge_state.position[i]);
            if(seam_button)EnableWindow(seam_button,merge_state.seam);}
        if(focus_smoke && smoke_next<6 && !stopping && Clock::now()-run_start>std::chrono::seconds(5+static_cast<int>(smoke_next)*3)){
            constexpr std::array<std::array<int,2>,6> plan{{{0,0},{1,0},{0,1},{0,2},{1,1},{1,2}}};const auto item=plan[smoke_next];
            if(CanFocus(*cameras[item[0]])){SendMessageW(hwnd,WM_COMMAND,MAKEWPARAM(100+item[0]*10+item[1],BN_CLICKED),reinterpret_cast<LPARAM>(focus_buttons[item[0]][item[1]]));++smoke_next;}
        }
        if(af_prepare_smoke && !stopping){
            if(af_prepare_next<2 && Clock::now()-run_start>std::chrono::seconds(3+2*af_prepare_next) && CanFocus(*cameras[af_prepare_next])){
                const auto i=af_prepare_next++;SendMessageW(hwnd,WM_COMMAND,MAKEWPARAM(100+i*10,BN_CLICKED),reinterpret_cast<LPARAM>(focus_buttons[i][0]));
            }
            if(af_prepare_next==2 && CanFocus(*cameras[0]) && CanFocus(*cameras[1])){
                bool complete=true,ok=true;
                for(auto& camera:cameras){std::lock_guard lock(camera->mutex);complete=complete && camera->focus_requests==1;ok=ok && camera->focus_success[0]==1;}
                if(complete){all_sessions_passed=all_sessions_passed && ok;closing=true;stopping=true;Log("af_preparation_complete="+std::to_string(ok)+" shutter_commands=0");}
            }
        }
        // Explicit test uses the very same UI command; never enabled by normal launch.
        if(pair_smoke && pair_smoke_next<2 && !stopping && Clock::now()-run_start>std::chrono::seconds(pair_smoke_next==0?3:7) && CanFocus(*cameras[0]) && CanFocus(*cameras[1])){
            const int id=pair_smoke_next==0?304:400;const auto button=pair_smoke_next==0?merge_buttons[4]:pair_button;++pair_smoke_next;
            SendMessageW(hwnd,WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),reinterpret_cast<LPARAM>(button));
        }
        if(merge_smoke && merge_smoke_next<5 && !stopping && Clock::now()-run_start>std::chrono::seconds(3+static_cast<int>(merge_smoke_next)*2) && CanFocus(*cameras[0]) && CanFocus(*cameras[1])){
            constexpr std::array<int,5> plan{304,300,301,302,303};const int id=plan[merge_smoke_next++];
            SendMessageW(hwnd,WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),reinterpret_cast<LPARAM>(merge_buttons[id-300]));
        }
        if(capture_smoke && capture_smoke_next<2 && !stopping && Clock::now()-run_start>std::chrono::seconds(8+static_cast<int>(capture_smoke_next)*18) && CanFocus(*cameras[0]) && CanFocus(*cameras[1])){
            const int index=static_cast<int>(capture_smoke_next++);SendMessageW(hwnd,WM_COMMAND,MAKEWPARAM(200+index,BN_CLICKED),reinterpret_cast<LPARAM>(capture_buttons[index]));
        }
        if(restart_smoke && restart_smoke_next<4){
            const bool stop_step=restart_smoke_next%2==0;
            const auto elapsed=Clock::now()-run_start;
            if((stop_step && elapsed>std::chrono::seconds(restart_smoke_next==0?5:14) && CanFocus(*cameras[0]) && CanFocus(*cameras[1])) ||
                (!stop_step && CanRestartPreview())){
                ++restart_smoke_next;SendMessageW(hwnd,WM_COMMAND,MAKEWPARAM(403,BN_CLICKED),reinterpret_cast<LPARAM>(session_button));
            }
        }
        if(pair_cycle_smoke && !closing){
            const auto action=pair_cycle_probe.Next(ObservePairCycle());
            if(action==PairCycleAction::Capture){
                Log("pair_cycle_capture_request="+std::to_string(pair_cycle_probe.Completed()+1));
                SendMessageW(hwnd,WM_COMMAND,MAKEWPARAM(400,BN_CLICKED),reinterpret_cast<LPARAM>(pair_button));
            }else if(action==PairCycleAction::ShowLive){
                Log("pair_cycle_static_review_confirmed="+std::to_string(pair_cycle_probe.Completed()+1));
                SendMessageW(hwnd,WM_COMMAND,MAKEWPARAM(401,BN_CLICKED),reinterpret_cast<LPARAM>(review_button));
            }else if(action==PairCycleAction::Complete || action==PairCycleAction::Fail){
                if(action==PairCycleAction::Fail)all_sessions_passed=false;
                Log("pair_cycle_completed="+std::to_string(pair_cycle_probe.Completed())+" no_retry=1");
                closing=true;stopping=true;capture_pending.reset();
            }
        }
        {static auto next_report=Clock::now()+std::chrono::seconds(2);
        if(Clock::now()>=next_report){
            for(const auto& camera:cameras){auto& c=*camera;std::lock_guard lock(c.mutex);
                std::string state=c.alias+" live_frames="+std::to_string(c.frames)+" painted="+std::to_string(c.painted)+" level_frames="+std::to_string(c.level_frames)+" level_painted="+std::to_string(c.level_painted);
                if(D810LevelVisible(c.level,!stopping && !c.done && !c.failed,c.last,Clock::now()))state+=D810LevelLogFields(*c.level)+D810LevelReadingLogFields(D810LevelReadingOf(c.level_history.Records(),Clock::now()))+" level_reference_only=1";
                Log(state);}
            {std::lock_guard lock(merged.mutex);std::ostringstream line;line.imbue(std::locale::classic());
                line<<"C merged_frames="<<merged.frames<<" painted="<<merged.painted;
                if(merged.decided && merged.mode==PreviewCMode::fixed_composite)line<<" fixed_composite=1 seam_column="<<merged.seam_column<<" brightness_ratio="<<merged.ratio_minimum<<".."<<merged.ratio_maximum<<" scale_correction=0";
                else if(merged.decided && merged.mode==PreviewCMode::unavailable)line<<" fixed_composite=unavailable";
                Log(line.str());}next_report=Clock::now()+std::chrono::seconds(2);
        }}
        if(run_seconds>0 && Clock::now()-run_start>=std::chrono::seconds(run_seconds)){closing=true;stopping=true;capture_stop_requested=true;capture_pending.reset();}
        for(const auto& c:cameras)c->CancelStalled();
        // Interactive failures stay visible after Stop/Close. Finite test
        // runs still terminate and retain a failing result; no auto restart.
        if(run_seconds>0 && !camera_end_restart_smoke && (cameras[0]->failed || cameras[1]->failed))closing=true;
        try{
            AdvanceCapture(hwnd);
#if defined(A0_ENABLE_WPD_RECALIBRATION)
            AdvanceRecalibration(); // the end of the job, the person's decision, the start of Live again
#endif
        }
        catch(const std::exception& error){
            all_sessions_passed=false;closing=true;stopping=true;capture_pending.reset();
            Log(std::string("preview host failure: ")+error.what());
            // StartPreview joins workers on failed startup. Never let an
            // exception escape the Win32 callback or release the lease early.
            if(!camera_workers[0].joinable() && !camera_workers[1].joinable() && !merge_worker.joinable())preview_joined=true;
            capture_status=L"処理を終了しています。画像・ログは保持します。";
        }
        if(camera_end_restart_smoke && !closing){
            const auto action=camera_end_probe.Next(ObserveCameraEndRestart());
            if(action==PreviewEndRestartAction::Restart){
                Log("explicit_camera_end_test_restart=1 expected_end_retained=1");
                SendMessageW(hwnd,WM_COMMAND,MAKEWPARAM(403,BN_CLICKED),reinterpret_cast<LPARAM>(session_button));
            }else if(action==PreviewEndRestartAction::Complete || action==PreviewEndRestartAction::Fail){
                Log("camera_end_restart_probe_complete="+std::to_string(action==PreviewEndRestartAction::Complete));closing=true;stopping=true;
            }
        }
        InvalidateRect(hwnd,nullptr,FALSE);return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    }return DefWindowProcW(hwnd,message,w,l);
}
// #437: a window of the given client size gets the real set of buttons (also the ones of an option that is built in), laid out by the
// real window procedure, and the rules that keep it usable are checked against the places the buttons ended up in: every button is
// inside the client area, no two overlap, a click at the middle of a button reaches that button, no button touches a picture or the
// text under its row, the status text of the lower half stays clear of every button, and the content under a wrapped row has moved
// down. Returns false when the window could not be made.
// A folder in A0_LAYOUT_SHOT_DIR (set by a person, never by the program) gets a picture of the window as <width>.bmp.
bool CheckButtonLayoutAt(int width,int height,const std::function<void(bool)>& check,bool hand_controls=false){
    static bool registered=false;
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{};wc.lpfnWndProc=WindowProc;wc.hInstance=instance;wc.lpszClassName=L"A0ButtonLayoutUiSmoke";
    if(!registered)registered=RegisterClassW(&wc)!=0;
    if(!registered)return false;
    std::vector<HWND*> slots;
    for(auto& row:focus_buttons)for(auto& h:row)slots.push_back(&h);
    for(auto& h:capture_buttons)slots.push_back(&h);
    for(auto& h:merge_buttons)slots.push_back(&h);
    for(HWND* h:{&pair_button,&review_button,&inspect_button,&session_button,&seam_button,&settings_button})slots.push_back(h);
    for(auto& h:hand_buttons)slots.push_back(&h);
#if defined(A0_ENABLE_WPD_RECALIBRATION)
    slots.push_back(&recal_enter_button);
#endif
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
    slots.push_back(&live_probe_button);
#endif
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    for(HWND* h:{&settings_copy_button,&settings_reread_button,&settings_confirm_button,&settings_discard_button})slots.push_back(h);
#endif
    std::vector<HWND> saved;for(auto* slot:slots)saved.push_back(*slot);
    const bool was_hidden_for_hand=merge_buttons_hidden_for_hand;
    layout_force_hand=hand_controls;merge_buttons_hidden_for_hand=false;   // the layout of a condition v3 (with the hand buttons) or not
    HWND window=CreateWindowExW(0,wc.lpszClassName,L"button layout",WS_POPUP,0,0,width,height,nullptr,nullptr,instance,nullptr);
    if(!window){layout_force_hand.reset();return false;}
    const wchar_t* labels[]{L"AF",L"近くへ微調整",L"遠くへ微調整"};
    const wchar_t* merge_labels[]{L"重なり −1px",L"重なり ＋1px",L"Bを上へ 1px",L"Bを下へ 1px",L"自動位置合わせ"};
    const auto make=[&](HWND& slot,const wchar_t* text,DWORD style=BS_PUSHBUTTON){
        slot=CreateWindowExW(0,L"BUTTON",text,WS_CHILD|WS_VISIBLE|style,0,0,10,10,window,nullptr,instance,nullptr);return slot!=nullptr;
    };
    bool made=true;
    for(int i=0;i<2;++i){for(int j=0;j<3;++j)made=make(focus_buttons[i][j],labels[j]) && made;made=make(capture_buttons[i],i==0?L"Aを撮影・保存":L"Bを撮影・保存") && made;}
    for(int j=0;j<5;++j)made=make(merge_buttons[j],merge_labels[j]) && made;
    for(int i=0;i<kPreviewHandButtonCount;++i)made=make(hand_buttons[i],i==kPreviewHandStep?HandStepLabel(LiveHandStepSize::coarse):HandButtonLabel(i)) && made;
    made=make(pair_button,L"両台撮影 → 仮Merge保存") && make(review_button,L"撮影結果を見る") && make(inspect_button,L"拡大確認・再Merge") &&
        make(session_button,L"ライブ停止") && make(seam_button,L"継ぎ目の線を表示",BS_AUTOCHECKBOX) && make(settings_button,L"両台の設定を読む") && made;
#if defined(A0_ENABLE_WPD_RECALIBRATION)
    made=make(recal_enter_button,kRecalEnterLabel) && made;
#endif
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
    made=make(live_probe_button,LiveProbeButtonLabel()) && made;
#endif
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    made=make(settings_copy_button,L"A の設定を B に写す") && make(settings_reread_button,L"設定を読み直す") && make(settings_confirm_button,L"書き込む（1回だけ）") &&
        make(settings_discard_button,L"やめる") && made;
#endif
    RECT client{};GetClientRect(window,&client);
    check(made && client.right==width && client.bottom==height);
    SendMessageW(window,WM_SIZE,SIZE_RESTORED,MAKELPARAM(client.right,client.bottom)); // the real window procedure lays the buttons out
    std::vector<std::pair<HWND,RECT>> boxes;
    // A button that stands aside in this layout is hidden by the layout (the four position buttons, or the hand buttons): it has no place to check.
    for(HWND* slot:slots)if(*slot && (GetWindowLongPtrW(*slot,GWL_STYLE)&WS_VISIBLE)){RECT r{};GetWindowRect(*slot,&r);MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&r),2);boxes.push_back({*slot,r});}
    const auto overlaps=[](const RECT& a,const RECT& b){return a.left<b.right && b.left<a.right && a.top<b.bottom && b.top<a.bottom;};
    const int middle=client.bottom/2,top_shift=PreviewTopShift(client.right),lower_shift=PreviewLowerShift(client.right);
    // The pictures of the two panes and of C, as Paint and the AF click conversion place them.
    Pixels sample;sample.width=640;sample.height=424;sample.bytes.assign(static_cast<std::size_t>(sample.width)*sample.height*4,0x60);
    std::vector<RECT> pictures;
    for(int i=0;i<2;++i){const auto r=PanePictureRect(client,i,sample);pictures.push_back({r.left,r.top,r.left+r.width,r.top+r.height});}
    {const auto r=FitPixels(sample,12,middle+140+lower_shift,client.right-24,middle-155-lower_shift);pictures.push_back({r.left,r.top,r.left+r.width,r.top+r.height});}
    const RECT status=PreviewStatusRect(client);
    unsigned bad_inside{},bad_overlap{},bad_click{},bad_picture{},bad_text{},bad_status{};
    for(std::size_t a=0;a<boxes.size();++a){
        const RECT& r=boxes[a].second;
        if(r.left<0 || r.top<0 || r.right>client.right || r.bottom>client.bottom)++bad_inside;
        for(std::size_t b=a+1;b<boxes.size();++b)if(overlaps(r,boxes[b].second))++bad_overlap;
        const POINT centre{(r.left+r.right)/2,(r.top+r.bottom)/2};
        if(ChildWindowFromPointEx(window,centre,CWP_SKIPINVISIBLE)!=boxes[a].first)++bad_click;
        // The row of the settings write buttons stands at the bottom of the window, over the area of C: it is shown only while the settings
        // table or a confirmation takes the place of C, so it is not held clear of C's picture.
        bool in_place_of_c=false;
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
        in_place_of_c=boxes[a].first==settings_copy_button || boxes[a].first==settings_reread_button || boxes[a].first==settings_confirm_button || boxes[a].first==settings_discard_button;
#endif
        if(!in_place_of_c)for(const auto& picture:pictures)if(overlaps(r,picture))++bad_picture;
        if(overlaps(r,status))++bad_status;
        // Upper half: the status text of a pane starts at 82 + the shift. Lower half: the title, the notes and C start at 88 + the shift
        // from the middle, so a button of a row that is not the shared one must end above that.
        if(r.top<middle){if(r.bottom>82+top_shift && r.top>=kPaneButtonsTop && r.top<82+top_shift)++bad_text;}
        else if(r.top>=middle+kLowerButtonsTop && r.top<middle+kLowerTitleRow+lower_shift && r.bottom>middle+kLowerTitleRow+lower_shift)++bad_text;
    }
    check(boxes.size()==slots.size()-(hand_controls?4:static_cast<std::size_t>(kPreviewHandButtonCount)));   // the four position buttons, or the eight hand buttons, stand aside
    check(bad_inside==0);check(bad_overlap==0);check(bad_click==0);check(bad_picture==0);check(bad_text==0);check(bad_status==0);
    // The rows under the title of C keep clear of each other whatever their text needs at this width (#437): the note of a registered C with a
    // long profile name, and a state row of three sentences, are measured with the font that Paint draws with.
    unsigned bad_rows{};
    {
        HDC measure=CreateCompatibleDC(nullptr);
        FixedPreviewPlan note_plan;note_plan.lens_aware=true;note_plan.profile_id="example-profile-with-a-long-name-for-wrapping";note_plan.seam_shift=3;
        // the note of a registered C is this one with the sentences of the registered C added (the plan of a registered C needs a whole profile to make)
        const std::wstring note=FixedPreviewNote(note_plan)+L" / 固定の合成条件 v3 の写像（基準の姿勢を含む、未承認） / Cは目安です / 映像からの合わせ込みは条件で無効です";
        std::wstring state;for(int i=0;i<3;++i)state+=L"位置を決められませんでした（理由: 模様が足りません）。前の位置のままです。模様のある所で押してください。";
        const int text_width=client.right-24;
        const int note_need=WrappedTextHeight(measure,note,text_width),state_need=WrappedTextHeight(measure,state,text_width);
        for(const bool registered:{false,true}){
            const auto rows=LowerRowsOf(measure,client,note,state,registered);
            // nothing is cut: each box has the room its text needs, and the next one starts below it
            if(rows.note_height<note_need || (registered && rows.state_height<state_need))++bad_rows;
            if(registered){
                if(rows.note_top+rows.note_height>rows.state_top || rows.state_top+rows.state_height>rows.orientation_top ||
                    rows.orientation_top+rows.orientation_height>rows.picture_top)++bad_rows;
            }else if(rows.note_top+rows.note_height>rows.picture_top)++bad_rows;
            // the picture stays inside the window, below every row
            if(middle+lower_shift+rows.picture_top>=client.bottom-kLowerPictureBottomMargin)++bad_rows;
        }
        // a short text keeps the places the rows always had
        const auto short_registered=LowerRowsOf(measure,client,L"短い",L"短い",true),short_plain=LowerRowsOf(measure,client,L"短い",L"",false);
        if(short_registered.state_top!=kLowerPictureTop || short_registered.orientation_top!=kLowerPictureTop+kLowerStateMinHeight+kLowerRowGap ||
            short_registered.picture_top!=kLowerPictureTop+kLiveRowsHeight || short_plain.picture_top!=kLowerPictureTop)++bad_rows;
        // the sample is long enough to need more than the old box in a narrow window: the check would fail if the box did not grow
        if(client.right<=1056 && (note_need<=kLowerNoteMinHeight || LowerRowsOf(measure,client,note,state,true).note_height!=note_need))++bad_rows;
        if(measure)DeleteDC(measure);else ++bad_rows;
    }
    check(bad_rows==0);
    Log("button_layout_ui hand_controls="+std::string(hand_controls?"1":"0")+" width="+std::to_string(width)+" height="+std::to_string(height)+" client="+std::to_string(client.right)+"x"+std::to_string(client.bottom)+" buttons="+std::to_string(boxes.size())+" top_shift="+std::to_string(top_shift)+" lower_shift="+std::to_string(lower_shift)+
        " outside="+std::to_string(bad_inside)+" overlapping="+std::to_string(bad_overlap)+" unreachable="+std::to_string(bad_click)+" on_picture="+std::to_string(bad_picture)+" on_text="+std::to_string(bad_text)+" on_status="+std::to_string(bad_status)+" rows="+std::to_string(bad_rows));
    wchar_t shot_folder[MAX_PATH]{};const DWORD shot_length=GetEnvironmentVariableW(L"A0_LAYOUT_SHOT_DIR",shot_folder,MAX_PATH);
    if(const wchar_t* folder=shot_folder; shot_length>0 && shot_length<MAX_PATH){
        // Paint on synthetic gradient frames and print the real buttons on top of it.
        auto saved_cameras=std::move(cameras);
        for(int i=0;i<2;++i){cameras[i]=std::make_unique<Camera>();auto& c=*cameras[i];c.alias=i==0?"CAM-A":"CAM-B";c.frames=25;c.last=Clock::now();
            c.pixels.width=640;c.pixels.height=424;c.pixels.bytes.resize(640*424*4);
            for(unsigned y=0;y<424;++y)for(unsigned x=0;x<640;++x){auto* p=&c.pixels.bytes[(static_cast<std::size_t>(y)*640+x)*4];p[0]=static_cast<BYTE>(60+x/4);p[1]=static_cast<BYTE>(80+y/4);p[2]=static_cast<BYTE>(i?160:90);p[3]=255;}}
        {std::lock_guard lock(merged.mutex);merged.pixels=cameras[0]->pixels;merged.source_a=merged.source_b=Clock::now();merged.rendered_revision=merged.revision;merged.decided=false;}
        const bool was_stopping=stopping;stopping=false;
        BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=client.right;info.bmiHeader.biHeight=-client.bottom;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
        void* bits{};HDC dc=CreateCompatibleDC(nullptr);HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(dc && bitmap){
            auto old=SelectObject(dc,bitmap);Paint(dc,client);
            for(const auto& box:boxes){
                const int w=box.second.right-box.second.left,h=box.second.bottom-box.second.top;
                HDC part=CreateCompatibleDC(dc);HBITMAP image=CreateCompatibleBitmap(dc,w,h);auto old_part=SelectObject(part,image);
                SendMessageW(box.first,WM_PRINT,reinterpret_cast<WPARAM>(part),PRF_CLIENT|PRF_NONCLIENT|PRF_ERASEBKGND);
                BitBlt(dc,box.second.left,box.second.top,w,h,part,0,0,SRCCOPY);
                SelectObject(part,old_part);DeleteObject(image);DeleteDC(part);
            }
            GdiFlush();
            std::filesystem::create_directories(folder);
            std::ofstream out(std::filesystem::path(folder)/(std::to_string(width)+".bmp"),std::ios::binary);
            BITMAPFILEHEADER file{};file.bfType=0x4d42;file.bfOffBits=sizeof(file)+sizeof(info.bmiHeader);
            const std::size_t bytes=static_cast<std::size_t>(client.right)*static_cast<std::size_t>(client.bottom)*4;
            file.bfSize=static_cast<DWORD>(file.bfOffBits+bytes);
            out.write(reinterpret_cast<const char*>(&file),sizeof(file));out.write(reinterpret_cast<const char*>(&info.bmiHeader),sizeof(info.bmiHeader));
            out.write(static_cast<const char*>(bits),static_cast<std::streamsize>(bytes));
            SelectObject(dc,old);
        }
        if(bitmap)DeleteObject(bitmap);
        if(dc)DeleteDC(dc);
        stopping=was_stopping;ClearMerge();cameras=std::move(saved_cameras);
    }
    DestroyWindow(window);
    for(std::size_t i=0;i<slots.size();++i)*slots[i]=saved[i];
    layout_force_hand.reset();merge_buttons_hidden_for_hand=was_hidden_for_hand;
    return true;
}
// Called at the end of a window smoke: the width a window can really have on a narrow screen (about 1000 in the client area) and a wide one.
void CheckButtonLayouts(const std::function<void(bool)>& check){
    for(const bool hand:{false,true}){
        for(const int width:{1000,1024,1056,1400,1920})if(!CheckButtonLayoutAt(width,1800,check,hand))check(false);
        if(!CheckButtonLayoutAt(1280,1440,check,hand))check(false);   // a tall window of another width, between the narrow and the wide ones
    }
}
#include "wpd_dual_preview_af_smoke.hpp"
#if defined(A0_ENABLE_WPD_RECALIBRATION)
#include "wpd_recalibration_smoke.hpp" // #434: --recalibration-ui-smoke
#endif
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
#include "wpd_dual_preview_live_probe_smoke.hpp" // camera-free contract of the probe's window side
#endif
int RunLifecycleUiSmoke(){
    // Synthetic failed workers only. No Discover/Open/Run or hardware lease.
    Log("lifecycle_ui_synthetic=1 camera_operations=0");
    for(int i=0;i<2;++i){cameras[i]=std::make_unique<Camera>();auto& c=*cameras[i];
        c.alias=i==0?"CAM-A":"CAM-B";c.done=true;c.opened=true;c.start_attempted=true;c.stopped=true;c.closed=true;
        c.frames=25;c.painted=15;c.first=Clock::now()-std::chrono::seconds(3);c.last=Clock::now();}
    cameras[0]->failed=true;cameras[0]->failure_status=L"カメラ側でライブビューが終了しました";
    stopping=true;run_seconds=0;run_start=Clock::now();
    auto instance=GetModuleHandleW(nullptr);WNDCLASSW wc{};wc.lpfnWndProc=WindowProc;wc.hInstance=instance;wc.lpszClassName=L"A0LifecycleUiSmoke";
    if(!RegisterClassW(&wc))return 2;
    HWND window=CreateWindowExW(0,wc.lpszClassName,L"synthetic lifecycle test",WS_OVERLAPPEDWINDOW,0,0,1400,960,nullptr,nullptr,instance,nullptr);
    if(!window)return 2;
    session_button=CreateWindowExW(0,L"BUTTON",L"ライブ停止",WS_CHILD,0,0,200,28,window,reinterpret_cast<HMENU>(403),instance,nullptr);
    if(!session_button){DestroyWindow(window);return 2;}
    unsigned checks{},failures{};const auto check=[&](bool ok){++checks;if(!ok){++failures;Log("lifecycle_ui_failed_check="+std::to_string(checks));}};
    SendMessageW(window,WM_TIMER,1,0);
    check(IsWindow(window) && !closing && preview_joined);check(CanRestartPreview());
    check(capture_status.find(L"カメラ側でライブビューが終了")!=std::wstring::npos);
    SendMessageW(window,WM_TIMER,1,0);check(IsWindowEnabled(session_button)!=FALSE);
    wchar_t caption[64]{};GetWindowTextW(session_button,caption,64);check(std::wstring(caption)==L"ライブ再開");
    cameras[1]->closed=false;SendMessageW(window,WM_TIMER,1,0);check(!IsWindowEnabled(session_button));cameras[1]->closed=true;
    cameras[0]->stopped=false;SendMessageW(window,WM_TIMER,1,0);check(!IsWindowEnabled(session_button));cameras[0]->stopped=true;
    capture_restart_blocked=true;SendMessageW(window,WM_TIMER,1,0);check(!IsWindowEnabled(session_button));capture_restart_blocked=false;
    check(preview_sessions==0 && manual_preview_restarts==0 && captures_saved==0 && !capture_future.valid());
    {std::promise<CaptureUiOutcome> pending;capture_future=pending.get_future();CaptureUiOutcome refused;refused.preflight_refused=true;pending.set_value(std::move(refused));}
    SendMessageW(window,WM_TIMER,1,0);
    check(capture_status.find(L"どちらにもシャッターを送っていません")!=std::wstring::npos);
    check(captures_saved==0 && pair_reviews==0 && !capture_future.valid());check(!CanRestartPreview());
    {std::promise<CaptureUiOutcome> pending;capture_future=pending.get_future();CaptureUiOutcome refused;refused.preflight_refused=true;refused.capture.out_of_focus=true;pending.set_value(std::move(refused));}
    SendMessageW(window,WM_TIMER,1,0);check(capture_status.find(L"A/Bの撮影は0")!=std::wstring::npos);
    // #430: the per-body preflight text replaces the general sentence, and a late-image line is appended; the restart stays blocked.
    {std::promise<CaptureUiOutcome> pending;capture_future=pending.get_future();CaptureUiOutcome refused;refused.preflight_refused=true;refused.capture.out_of_focus=true;
        refused.preflight_status=L"per-body text";refused.late_object_status=L"late image text";pending.set_value(std::move(refused));}
    SendMessageW(window,WM_TIMER,1,0);check(capture_status==L"per-body text\nlate image text");check(capture_restart_blocked && !CanRestartPreview());
    // #430: a single-camera capture that failed with an image notice left on the body says so, and the focus sentence is replaced, not stacked.
    {std::promise<CaptureUiOutcome> pending;capture_future=pending.get_future();CaptureUiOutcome failed;failed.capture.out_of_focus=true;failed.capture.late_object_event=true;pending.set_value(std::move(failed));}
    SendMessageW(window,WM_TIMER,1,0);check(capture_status==DescribeStillSingleLateObject() && capture_restart_blocked && !CanRestartPreview());
    {   // #430: every sentence a stopped pair can show stays within the four lines of the status row, at the default and at a narrow width.
        HDC dc=CreateCompatibleDC(nullptr);
        if(!dc)check(false);
        else{
            TEXTMETRICW metrics{};GetTextMetricsW(dc,&metrics);
            struct Body{StillPreflightKind kind;std::uint16_t code;};
            const std::vector<Body> bodies{{StillPreflightKind::None,0},{StillPreflightKind::Event,0xc102},{StillPreflightKind::Event,0xc101},{StillPreflightKind::Event,0x4005},
                {StillPreflightKind::Event,0x400d},{StillPreflightKind::Event,0x4fff},{StillPreflightKind::NotSettled,0},{StillPreflightKind::Quality,0},{StillPreflightKind::Size,0},
                {StillPreflightKind::LiveViewOn,0},{StillPreflightKind::NotReady,0},{StillPreflightKind::OutOfFocus,0},{StillPreflightKind::Identity,0},{StillPreflightKind::Transport,0},
                {StillPreflightKind::Close,0},{StillPreflightKind::DeadlineStop,0}};
            std::vector<std::wstring> texts;
            for(const auto& a:bodies)for(const auto& b:bodies)for(int b_checked=0;b_checked<2;++b_checked){
                VerifiedStillPair pair;
                const Body* both[2]{&a,&b};
                for(int i=0;i<2;++i){
                    pair.preflight_checked[i]=i==0 || b_checked;pair.preflight[i].closed=true;pair.preflight[i].kind=both[i]->kind;
                    pair.preflight[i].ready=both[i]->kind==StillPreflightKind::None;if(both[i]->code)pair.preflight[i].event_code=both[i]->code;
                }
                const auto text=DescribeStillPairPreflightRefusal(pair);if(!text.empty())texts.push_back(text);
            }
            VerifiedStillPair late;late.originals[0].late_object_event=late.originals[1].late_object_event=true;
            texts.push_back(DescribeStillPairLateObjects(late));texts.push_back(DescribeStillSingleLateObject());
            check(texts.size()>100);
            for(const int width:{1400,1064,1000}){
                LONG worst=0;
                for(const auto& text:texts){
                    RECT need{0,0,width-24,0};DrawTextW(dc,text.c_str(),-1,&need,DT_CALCRECT|DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
                    worst=(std::max)(worst,need.bottom);
                }
                check(worst<=kLowerStatusBottom-kLowerStatusTop && worst<=4*(metrics.tmHeight+metrics.tmExternalLeading));
                Log("pair_status_width="+std::to_string(width)+" texts="+std::to_string(texts.size())+" worst_height="+std::to_string(worst)+" line_height="+std::to_string(metrics.tmHeight+metrics.tmExternalLeading));
            }
            DeleteDC(dc);
        }
    }
    // The same failure still ends a finite test, so it cannot hang CI.
    run_seconds=20;SendMessageW(window,WM_TIMER,1,0);check(!IsWindow(window) && closing);
    CheckButtonLayouts([&](bool ok){check(ok);}); // #437: the buttons at the width of a narrow screen and at a wide one
    Log("lifecycle_ui_checks="+std::to_string(checks)+" failures="+std::to_string(failures)+" camera_operations=0");return failures?1:0;
}
// Camera-free contract of the read-only settings table (#416 stage A). The real window procedure, timer,
// buttons, future and close path run; only the backend that opens a body is replaced by a synthetic one,
// and a Live restart is replaced by a counter. No Discover/Open/Run and no hardware lease.
int RunSettingsUiSmoke(){
    Log("settings_ui_synthetic=1 camera_operations=0");
    unsigned checks{},failures{};const auto check=[&](bool ok){++checks;if(!ok){++failures;Log("settings_ui_failed_check="+std::to_string(checks));}};
    for(int i=0;i<2;++i){cameras[i]=std::make_unique<Camera>();auto& c=*cameras[i];
        c.alias=i==0?"CAM-A":"CAM-B";c.opened=true;c.start_attempted=true;c.started=true;
        c.frames=25;c.painted=15;c.first=Clock::now()-std::chrono::seconds(3);c.last=Clock::now();}
    stopping=false;run_seconds=0;run_start=Clock::now();preview_joined=false;
    auto instance=GetModuleHandleW(nullptr);WNDCLASSW wc{};wc.lpfnWndProc=WindowProc;wc.hInstance=instance;wc.lpszClassName=L"A0SettingsUiSmoke";
    if(!RegisterClassW(&wc))return 2;
    HWND window=CreateWindowExW(0,wc.lpszClassName,L"synthetic settings test",WS_OVERLAPPEDWINDOW,0,0,1400,960,nullptr,nullptr,instance,nullptr);
    if(!window)return 2;
    session_button=CreateWindowExW(0,L"BUTTON",L"x",WS_CHILD,0,0,200,28,window,reinterpret_cast<HMENU>(403),instance,nullptr);
    settings_button=CreateWindowExW(0,L"BUTTON",L"x",WS_CHILD,0,0,200,28,window,reinterpret_cast<HMENU>(405),instance,nullptr);
    capture_buttons[0]=CreateWindowExW(0,L"BUTTON",L"x",WS_CHILD,0,0,200,28,window,reinterpret_cast<HMENU>(200),instance,nullptr);
    if(!session_button || !settings_button || !capture_buttons[0]){DestroyWindow(window);return 2;}
    struct Fake {
        std::mutex mutex;std::condition_variable wake;
        bool release=false,saw_stop=false,fail_close=false;
        std::vector<int> started;int closed=0,active=0,max_active=0;
    } fake;
    const auto reading=[](const D810SettingSpec& spec,int index){
        D810SettingReading r;r.id=spec.id;r.available=true;r.mtp_response=0x2001;r.desc.code=spec.code;r.desc.data_type=static_cast<std::uint16_t>(spec.type);r.desc.get_set=1;
        r.desc.current_value=spec.id==D810SettingId::ShutterSpeed?(index?5000:1667):spec.id==D810SettingId::Iso?(index?125:64):spec.id==D810SettingId::WhiteBalance?(index?2:1):1;
        return r;
    };
    settings_backend=[&](int index,const std::wstring&,Clock::time_point,const std::atomic<bool>& stop){
        SettingsCameraResult result;result.read.alias=index==0?"CAM-A":"CAM-B";
        if(stop.load()){MarkSettingsUnread(result,"not_started");return result;}
        {std::unique_lock lock(fake.mutex);fake.started.push_back(index);++fake.active;fake.max_active=std::max(fake.max_active,fake.active);
            fake.wake.wait(lock,[&]{return fake.release;}); // the read, then the Close, take their time
            if(stop.load())fake.saw_stop=true;
            --fake.active;++fake.closed;}
        result.clean_close=!(fake.fail_close && index==1);
        if(stop.load()){MarkSettingsUnread(result,"interrupted");return result;}
        for(const auto& spec:kD810SettingSpecs)result.read.readings.push_back(reading(spec,index));
        return result;
    };
    unsigned restarts{};preview_restart_override=[&]{++restarts;};
    const auto tick=[&]{SendMessageW(window,WM_TIMER,1,0);};
    const auto click=[&](int id,HWND button){SendMessageW(window,WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),reinterpret_cast<LPARAM>(button));};
    const auto wait_until=[&](auto ready){for(int i=0;i<400;++i){if(ready())return true;std::this_thread::sleep_for(std::chrono::milliseconds(5));}return false;};
    const auto started_count=[&]{std::lock_guard lock(fake.mutex);return fake.started.size();};
    const auto release=[&]{{std::lock_guard lock(fake.mutex);fake.release=true;}fake.wake.notify_all();};
    const auto rearm=[&]{std::lock_guard lock(fake.mutex);fake.release=false;fake.started.clear();};
    const auto finished=[&]{return settings_future.valid() && settings_future.wait_for(std::chrono::seconds(0))==std::future_status::ready;};
    const auto stop_live=[&]{for(auto& camera:cameras){camera->done=true;camera->stopped=true;camera->closed=true;}preview_joined=true;stopping=true;};

    // 1. While Live runs: the button is off and a direct command does nothing.
    tick();check(!IsWindowEnabled(settings_button));
    click(405,settings_button);
    check(!settings_future.valid() && settings_reads_started==0 && started_count()==0);

    // 2. Live stopped and both sessions closed: the read is offered.
    stop_live();tick();
    check(IsWindowEnabled(settings_button)!=FALSE && IsWindowEnabled(session_button)!=FALSE && CanReadSettings());

    // 3. A read starts; A is open and nothing else is.
    click(405,settings_button);
    check(settings_future.valid() && settings_reads_started==1 && settings_stop && !settings_stop->load());
    check(wait_until([&]{return started_count()==1;}));
    check(capture_status.find(L"読んでいます")!=std::wstring::npos);

    // 4. While it runs: no second read, no Live restart, no capture, even if the cameras looked live.
    tick();
    check(!IsWindowEnabled(settings_button) && !IsWindowEnabled(session_button));
    click(405,settings_button);click(403,session_button);
    check(settings_reads_started==1 && restarts==0 && manual_preview_restarts==0 && started_count()==1);
    check(!CanRestartPreview() && !CanReadSettings());
    stopping=false;for(auto& camera:cameras){camera->done=false;camera->last=Clock::now();}
    check(!CanFocus(*cameras[0]) && !CanFocus(*cameras[1]));
    RequestCapture(0);RequestCapture(1);RequestCapture(2);click(200,capture_buttons[0]);
    check(!capture_pending.has_value());
    stop_live();
    release();
    check(wait_until(finished));
    {std::lock_guard lock(fake.mutex);check(fake.max_active==1 && fake.started.size()==2 && fake.started[0]==0 && fake.started[1]==1 && fake.closed==2);}

    // 5. The result: the table with the differences, in place of C.
    tick();
    check(!settings_future.valid() && !settings_close_failed && settings_view.has_value());
    if(settings_view){
        const auto summary=SummarizeD810Comparison(settings_view->rows);
        check(settings_view->rows.size()==16 && CountD810Differences(settings_view->rows)==3);
        check(summary.same==13 && summary.different==3 && summary.unknown==0 && !summary.AllSame());
        for(const auto& row:settings_view->rows)
            if(row.id==D810SettingId::ShutterSpeed)check(row.a_text=="1/6 s" && row.b_text=="1/2 s" && row.difference==D810Difference::Different);
            else if(row.id==D810SettingId::Aperture)check(row.difference==D810Difference::Same);
    }
    check(capture_status.find(L"一致 13／違う 3／読めない 0")!=std::wstring::npos && capture_status.find(L"全部一致")==std::wstring::npos);
    tick(); // the buttons follow the state of the previous tick's end
    check(IsWindowEnabled(settings_button)!=FALSE && IsWindowEnabled(session_button)!=FALSE);
    {
        HDC dc=CreateCompatibleDC(nullptr);BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=1400;info.bmiHeader.biHeight=-960;
        info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;void* bits{};auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(!dc || !bitmap)check(false);
        else{
            auto old=SelectObject(dc,bitmap);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(240,240,240));
            const RECT client{0,0,1400,960};
            unsigned lit{};for(int y=client.bottom/2+100;y<client.bottom/2+400;++y)for(int x=12;x<1000;++x)if(GetPixel(dc,x,y)!=RGB(0,0,0))++lit;
            check(lit==0);
            Paint(dc,client);GdiFlush();
            unsigned drawn{};for(int y=client.bottom/2+100;y<client.bottom/2+400;++y)for(int x=12;x<1000;++x)if(GetPixel(dc,x,y)!=RGB(0,0,0))++drawn;
            check(drawn>200);
            SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
        }
    }

    // 5b. The counts and the claim that everything matches, from synthetic outcomes (no camera). The claim needs
    // no different row, no unreadable row, both reads complete and both bodies closed.
    {
        const auto outcome_of=[&](bool same){
            SettingsReadOutcome o;
            for(int i=0;i<2;++i){
                o.cameras[i].read.alias=i==0?"CAM-A":"CAM-B";
                for(const auto& spec:kD810SettingSpecs)o.cameras[i].read.readings.push_back(reading(spec,same?0:i));
            }
            return o;
        };
        const auto status_has=[&](const wchar_t* text){return capture_status.find(text)!=std::wstring::npos;};
        auto all_same=outcome_of(true);
        ApplySettingsOutcome(all_same);
        check(status_has(L"一致 16／違う 0／読めない 0") && status_has(L"左右が全部一致") && status_has(L"色温度") && status_has(L"比べていません"));
        auto one_unreadable=outcome_of(true); // an extended row that B could not read
        for(auto& r:one_unreadable.cameras[1].read.readings)if(r.id==D810SettingId::HdrMode)r=UnavailableD810Setting(D810SettingId::HdrMode,"type_mismatch");
        ApplySettingsOutcome(one_unreadable);
        check(status_has(L"一致 15／違う 0／読めない 1") && !status_has(L"全部一致") && CountD810Differences(settings_view->rows)==0);
        auto unread_both=outcome_of(true); // the same row unreadable on both sides is still not a match
        for(auto& camera:unread_both.cameras)for(auto& r:camera.read.readings)if(r.id==D810SettingId::PictureControl)r=UnavailableD810Setting(D810SettingId::PictureControl,"type_mismatch");
        ApplySettingsOutcome(unread_both);
        check(status_has(L"一致 15／違う 0／読めない 1") && !status_has(L"全部一致"));
        auto stopped=outcome_of(true); // every row read, but the read did not end cleanly
        stopped.cameras[1].read.stop_reason="interrupted";
        ApplySettingsOutcome(stopped);
        check(status_has(L"途中で止めました") && status_has(L"一致 16／違う 0／読めない 0") && !status_has(L"全部一致"));
        auto not_closed=outcome_of(true);
        not_closed.cameras[1].clean_close=false;
        ApplySettingsOutcome(not_closed);
        check(settings_close_failed && !status_has(L"全部一致"));
        settings_close_failed=false;
        auto empty_read=outcome_of(true); // nothing read at all: no claim
        for(auto& camera:empty_read.cameras)MarkSettingsUnread(camera,"not_started");
        ApplySettingsOutcome(empty_read);
        check(status_has(L"一致 0／違う 0／読めない 16") && !status_has(L"全部一致"));
        ApplySettingsOutcome(all_same);
        check(settings_view.has_value() && !settings_close_failed);
        {   // The longest status text (it names what was not compared) stays within the two lines of the status area, at the default and at the smallest write-build width.
            HDC dc=CreateCompatibleDC(nullptr);
            if(!dc)check(false);
            else{
                for(const int width:{1400,1240}){
                    RECT need{0,0,width-24,0};DrawTextW(dc,capture_status.c_str(),-1,&need,DT_CALCRECT|DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
                    check(need.bottom<=44);Log("settings_status_width="+std::to_string(width)+" height="+std::to_string(need.bottom));
                }
                DeleteDC(dc);
            }
        }
        // Layout: the table starts one row of buttons lower than before the status text had its own rows, so the sixteen rows of the test
        // window (1400 x 960) are shown in two blocks; a window 80 px taller keeps them in one column. More rows than fit share two blocks.
        const auto fit=LayoutSettingsTable(settings_view->rows.size(),960-(960/2+88+PreviewLowerShift(1400)+58)-4);
        check(fit.blocks==2 && fit.shown==16 && fit.row_height==kSettingsCompactRowHeight);
        const auto taller=LayoutSettingsTableIn(16,1040,0,PreviewLowerShift(1400));
        check(taller.blocks==1 && taller.shown==16 && taller.row_height==kSettingsCompactRowHeight);
        {   // With no reserve the table keeps its place: the last row ends above the bottom edge, whatever the height.
            bool inside=true;
            for(int bottom=600;bottom<=1400;++bottom){
                const auto layout=LayoutSettingsTableIn(16,bottom,0,PreviewLowerShift(1400));
                if(layout.shown==16 && SettingsTableFirstRowY(bottom,PreviewLowerShift(1400))+layout.rows_per_block*layout.row_height>bottom-4)inside=false;
            }
            check(inside && SettingsButtonRowReserve()==0);
            const auto same=LayoutSettingsTableIn(16,960,0,PreviewLowerShift(1400));
            check(same.blocks==fit.blocks && same.shown==fit.shown && same.row_height==fit.row_height);
        }
        const auto roomy=LayoutSettingsTable(16,16*kSettingsRowHeight);
        check(roomy.blocks==1 && roomy.shown==16 && roomy.row_height==kSettingsRowHeight);
        const auto crowded=LayoutSettingsTable(30,330);
        check(crowded.blocks==2 && crowded.shown==30 && crowded.rows_per_block==15 && crowded.row_height==kSettingsCompactRowHeight);
        const auto clipped=LayoutSettingsTable(30,100);
        check(clipped.blocks==2 && clipped.shown==10 && clipped.rows_per_block==5);
        const auto none=LayoutSettingsTable(0,0);
        check(none.shown==0 && LayoutSettingsTable(5,0).shown==0);
    }

    // 6. Live restart: the table goes away.
    click(403,session_button);
    check(restarts==1 && manual_preview_restarts==1 && !settings_view.has_value());
    manual_restart_waiting=false;

    // 7. A body that cannot be closed after a read: no further read, no Live restart.
    rearm();fake.fail_close=true;
    click(405,settings_button);
    check(wait_until([&]{return started_count()==1;}));
    release();check(wait_until(finished));tick();tick();
    check(settings_close_failed && settings_view.has_value());
    check(!CanReadSettings() && !CanRestartPreview() && !IsWindowEnabled(settings_button) && !IsWindowEnabled(session_button));
    click(405,settings_button);click(403,session_button);
    check(settings_reads_started==2 && restarts==1);
    settings_close_failed=false;fake.fail_close=false;DiscardSettingsView();tick();
    check(CanReadSettings());

    // 8. WM_CLOSE during a read: the window and the lease wait for the body to be closed.
    rearm();
    click(405,settings_button);
    check(wait_until([&]{return started_count()==1;}));
    SendMessageW(window,WM_CLOSE,0,0);
    check(settings_stop && settings_stop->load());
    for(int i=0;i<3;++i){tick();std::this_thread::sleep_for(std::chrono::milliseconds(20));}
    check(IsWindow(window)!=FALSE && settings_future.valid());
    {std::lock_guard lock(fake.mutex);check(fake.closed==4);} // A is still being read and closed
    release();check(wait_until(finished));tick();
    check(!IsWindow(window) && !settings_future.valid());
    {std::lock_guard lock(fake.mutex);check(fake.saw_stop && fake.closed==5 && fake.started.size()==1);} // B was never opened

    if(IsWindow(window))DestroyWindow(window);
    settings_backend=RealSettingsBackend;preview_restart_override=nullptr;stopping=true;
    CheckButtonLayouts([&](bool ok){check(ok);}); // #437: the buttons at the width of a narrow screen and at a wide one
    Log("settings_ui_checks="+std::to_string(checks)+" failures="+std::to_string(failures)+" camera_operations=0");return failures?1:0;
}
// Camera-free contract of C with a fixed composite condition (#401), on synthetic frames. The real merge
// worker, Paint, the position buttons, the seam checkbox and the pair-capture admission run; the condition
// comes from memory, so no settings file is read or written, and no Discover/Open/Run or hardware lease exists.
int RunFixedCUiSmoke(){
    Log("fixed_c_ui_synthetic=1 camera_operations=0");
    namespace m2=a0::m2::experimental;
    unsigned checks{},failures{};const auto check=[&](bool ok){++checks;if(!ok){++failures;Log("fixed_c_ui_failed_check="+std::to_string(checks));}};
    const auto condition=[](m2::MountOrientation orientation){
        m2::FixedCompositeCondition c;
        c.created_utc="2026-11-04T12:00:00Z";c.source.review_report_sha256=std::string(64,'a');c.source.pair_id="pair-1";
        c.source.method=m2::FixedCompositeMethod::manual_still_pixels;c.orientation=orientation;
        c.source_width=1840;c.source_height=1228;c.mapping.translation_x=930;c.mapping.translation_y=9;c.mapping.rotation_degrees=0;c.mapping.scale=1;
        const auto p=m2::SimilarityReviewGeometry(930,9,0,1,1840,1228);
        c.mapping.crop=p.crop;
        const auto plan=a0::m2::render::PlanPairCanvas(1840,1228,1840,1228,p);
        c.output_width=plan.output_width;c.output_height=plan.output_height;c.scale_auto_correction_max_percent=1;
        c.seam={m2::ProvisionalSeamColumn(p,1840,1228),m2::FixedSeamOrigin::band_center_provisional};
        m2::ValidateFixedCompositeCondition(c);
        return c;
    };
    const auto frame=[](BYTE b,BYTE g,BYTE r){Pixels p{400,267,{}};p.bytes.assign(static_cast<size_t>(p.width)*p.height*4,0);
        for(size_t i=0;i<p.bytes.size();i+=4){p.bytes[i]=b;p.bytes[i+1]=g;p.bytes[i+2]=r;}return p;};
    for(int i=0;i<2;++i){cameras[i]=std::make_unique<Camera>();auto& c=*cameras[i];
        c.alias=i==0?"CAM-A":"CAM-B";c.pixels=i==0?frame(100,100,100):frame(200,200,200);
        c.frames=25;c.first=Clock::now()-std::chrono::seconds(3);c.last=Clock::now();}
    stopping=false;run_seconds=0;run_start=Clock::now();
    const auto refresh=[&]{for(const auto& camera:cameras){std::lock_guard lock(camera->mutex);camera->last=Clock::now();++camera->frames;}};
    auto instance=GetModuleHandleW(nullptr);WNDCLASSW wc{};wc.lpfnWndProc=WindowProc;wc.hInstance=instance;wc.lpszClassName=L"A0FixedCUiSmoke";
    if(!RegisterClassW(&wc))return 2;
    HWND window=CreateWindowExW(0,wc.lpszClassName,L"synthetic fixed C test",WS_OVERLAPPEDWINDOW,0,0,1400,960,nullptr,nullptr,instance,nullptr);
    if(!window)return 2;
    for(int j=0;j<5;++j)merge_buttons[j]=CreateWindowExW(0,L"BUTTON",L"x",WS_CHILD,0,0,10,10,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(300+j)),instance,nullptr);
    seam_button=CreateWindowExW(0,L"BUTTON",L"x",WS_CHILD|BS_AUTOCHECKBOX,0,0,10,10,window,reinterpret_cast<HMENU>(404),instance,nullptr);
    pair_button=CreateWindowExW(0,L"BUTTON",L"x",WS_CHILD,0,0,10,10,window,reinterpret_cast<HMENU>(400),instance,nullptr);
    bool controls=seam_button!=nullptr && pair_button!=nullptr;for(const auto button:merge_buttons)controls=controls && button!=nullptr;
    if(!controls){DestroyWindow(window);return 2;}
    preview_window=window;
    SendMessageW(seam_button,BM_SETCHECK,BST_CHECKED,0);
    // The caption and the pair button's label as the window shows them (#432): read back from the window itself.
    const auto caption=[&]{ApplyCalibrationTexts();wchar_t text[256]{};GetWindowTextW(window,text,256);return std::wstring(text);};
    const auto pair_label=[&]{wchar_t text[64]{};GetWindowTextW(pair_button,text,64);return std::wstring(text);};
    HDC dc=CreateCompatibleDC(nullptr);BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=1400;info.bmiHeader.biHeight=-960;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;void* bits{};auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!dc || !bitmap){DestroyWindow(window);return 2;}
    auto old=SelectObject(dc,bitmap);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(240,240,240));
    const RECT client{0,0,1400,960};
    // Pink pixels over the picture of C in the lower half; a picture has none of its own here. Counted in the memory of the
    // DIB section (top-down, 32 bit) after GdiFlush, not one GetPixel call per pixel: a scan that slow outlasts the two
    // seconds a frame stays fresh, and C is then not drawn and the pair capture is refused.
    const auto pink=[&](const PixelRect& rect){unsigned count{};
        const auto* pixels=static_cast<const std::uint32_t*>(bits);
        const std::uint32_t target=((kSeamLineColor&0xFFu)<<16)|(kSeamLineColor&0xFF00u)|((kSeamLineColor>>16)&0xFFu); // COLORREF 0x00BBGGRR to 0x00RRGGBB
        for(int y=std::max(rect.top,0);y<std::min(rect.top+rect.height,960);++y)for(int x=std::max(rect.left,0);x<std::min(rect.left+rect.width,1400);++x)
            if((pixels[static_cast<size_t>(y)*1400+x]&0x00FFFFFFu)==target)++count;
        return count;};
    // The merge worker publishes the pair it last saw. Refresh until the pair it holds is under one second old, so that "the
    // last frame is under two seconds old" still holds for what is read next if the machine stalls for a while. When the
    // worker does not publish in time the next check fails, as it should.
    const auto publish_fresh=[&]{
        for(int i=0;i<100;++i){
            refresh();std::this_thread::sleep_for(std::chrono::milliseconds(50));
            std::lock_guard lock(merged.mutex);const auto now=Clock::now();
            if(merged.source_a.time_since_epoch().count()>0 && merged.source_b.time_since_epoch().count()>0 && now-merged.source_a<std::chrono::seconds(1) && now-merged.source_b<std::chrono::seconds(1))return true;
        }
        return false;
    };
    const auto paint=[&]{publish_fresh();refresh();Paint(dc,client);GdiFlush();};
    const auto start_worker_wait=[&](auto ready){
        for(int i=0;i<100;++i){refresh();std::this_thread::sleep_for(std::chrono::milliseconds(50));{std::lock_guard lock(merged.mutex);if(ready())return true;}}
        return false;
    };
    const auto start_worker=[&](auto ready){merge_worker=std::jthread(MergeLoop);return start_worker_wait(ready);};
    const auto stop_worker=[&]{merge_worker.request_stop();merge_worker.join();};
    const auto press=[&](int id){SendMessageW(window,WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),reinterpret_cast<LPARAM>(id==404?seam_button:merge_buttons[id-300]));};
    // The pair capture must stay admitted whenever C was decided: the saved pair needs no picture of C.
    const auto capture_admitted=[&]{
        publish_fresh();refresh();capture_pending.reset();RequestCapture(2);const bool admitted=capture_pending.has_value() && *capture_pending==2;
        capture_pending.reset();return admitted;
    };
    const auto rearm=[&]{stopping=false;capture_stop_requested=false;capture_pending.reset();};
    const auto picture_rect=[&]{std::lock_guard lock(merged.mutex);return FitPixels(merged.pixels,12,LastPictureTop(client),client.right-24,client.bottom-kLowerPictureBottomMargin-LastPictureTop(client));};

    // 1. A condition that applies: C is drawn with it, the seam line is over the picture, and no position request moves C.
    fixed_source={};fixed_source.loaded=m2::LoadedFixedCompositeCondition{condition(mount_orientation),std::string(64,'b')};
    check(FixedConditionPresent());
    check(caption()==PreviewTitleFrame(L"校正あり・v1") && PreviewTitleMarksMatch(caption()) && pair_label()==L"両台撮影 → 合成を保存");
    check(start_worker([]{return merged.decided && merged.mode==PreviewCMode::fixed_composite && merged.frames>=3 && !merged.pixels.bytes.empty();}));
    {
        std::lock_guard lock(merged.mutex);
        check(merged.mode==PreviewCMode::fixed_composite && merged.error.empty());
        check(merged.pixels.width==merged.fixed_plan.output_width && merged.pixels.height==merged.fixed_plan.output_height && !merged.pixels.bytes.empty());
        check(merged.seam_column==merged.fixed_plan.view.seam_column && merged.fixed_plan.view_width==400 && merged.fixed_plan.view_height==267);
        check(merged.ratio_minimum>0.4 && merged.ratio_maximum<0.6); // A 100 against B 200: B is brought down to A beside the seam
    }
    paint();
    {
        const auto rect=picture_rect();
        check(rect.width>0 && rect.height>0);
        const auto lit=pink(rect);
        check(lit+2>=static_cast<unsigned>(rect.height) && lit<=static_cast<unsigned>(rect.height));
        unsigned expected_column{},picture_width{};{std::lock_guard lock(merged.mutex);expected_column=merged.seam_column;picture_width=merged.pixels.width;}
        const int x=rect.left+static_cast<int>(std::lround((expected_column+0.5)*rect.width/picture_width));
        check(GetPixel(dc,x,rect.top+rect.height/2)==kSeamLineColor);
        // Off: the same picture without the line. On again: the line comes back.
        SendMessageW(seam_button,BM_SETCHECK,BST_UNCHECKED,0);press(404);
        {std::lock_guard lock(merged.mutex);check(!merged.show_seam);}
        paint();check(pink(rect)==0);
        SendMessageW(seam_button,BM_SETCHECK,BST_CHECKED,0);press(404);
        {std::lock_guard lock(merged.mutex);check(merged.show_seam);}
        paint();check(pink(rect)==lit);
    }
    {
        unsigned overlap{};int vertical{};std::uint64_t revision{};
        {std::lock_guard lock(merged.mutex);overlap=merged.overlap_pixels;vertical=merged.vertical_pixels;revision=merged.revision;}
        for(int id=300;id<=304;++id)press(id);
        std::lock_guard lock(merged.mutex);
        check(merged.overlap_pixels==overlap && merged.vertical_pixels==vertical && merged.revision==revision && !merged.auto_requested && !merged.auto_busy);
        check(!merged.position_refusal.empty() && !merged.pixels.bytes.empty());
    }
    paint();check(pink(picture_rect())>0);
    check(capture_admitted());
    stop_worker();rearm();ClearMerge();

    // 1b. A lens-aware condition (v2, #405 W5): the same real worker, Paint, buttons and admission. The profile is two
    // affine synthetic cameras built here (a sheet position per pixel, no file and no hash), the condition is in memory.
    const auto lens_condition=[](m2::MountOrientation orientation){
        namespace render=a0::m2::render;
        const render::OutputRaster raster{render::DocumentRegionUm{540000,100000,620000,140000},254,800,400};
        const render::CameraIntrinsics intrinsics{10000,10000,3679.5,2455.5};const render::LensDistortion no_lens{0,0,0,0,0};
        const render::DocumentRenderParameters parameters{raster,render::CameraProjection{intrinsics,no_lens,{0,8,100,-8,0,4800,0,0,1}},
            render::CameraProjection{intrinsics,no_lens,{0,8,100,-8,0,9400,0,0,1}},a0::m2::StitchLayout::camera_a_left_camera_b_right,render::Resampling::bilinear};
        m2::FixedCompositeConditionV2 c;
        c.created_utc="2026-11-04T12:00:00Z";c.orientation=orientation;c.raster=raster;c.scale_auto_correction_max_percent=1;
        c.seam={400,m2::FixedSeamOrigin::operator_set}; // inside the overlap of 561 to 600 mm
        return m2::LoadedFixedCompositeConditionV2{c,std::string(64,'c'),m2::FixedCompositeProfileBinding{parameters,std::string("smoke-profile"),std::string(64,'d'),std::string(64,'e')}};
    };
    fixed_source={};fixed_source.loaded_v2=lens_condition(mount_orientation);
    check(FixedConditionPresent());
    check(caption()==PreviewTitleFrame(L"校正あり・v2") && PreviewTitleMarksMatch(caption()) && pair_label()==L"両台撮影 → 合成を保存");
    check(start_worker([]{return merged.decided && merged.mode==PreviewCMode::fixed_composite && merged.frames>=3 && !merged.pixels.bytes.empty();}));
    {
        std::lock_guard lock(merged.mutex);
        check(merged.mode==PreviewCMode::fixed_composite && merged.error.empty() && merged.fixed_plan.lens_aware);
        check(merged.pixels.width==merged.fixed_plan.output_width && merged.pixels.height==merged.fixed_plan.output_height && merged.pixels.width>0);
        check(merged.seam_column==merged.fixed_plan.view.seam_column && merged.fixed_plan.view_width==400 && merged.fixed_plan.view_height==267);
        check(merged.ratio_minimum>0.4 && merged.ratio_maximum<0.6);
    }
    paint();
    {
        const auto rect=picture_rect();
        check(rect.width>0 && rect.height>0);
        const auto lit=pink(rect);
        check(lit+2>=static_cast<unsigned>(rect.height) && lit<=static_cast<unsigned>(rect.height));
        std::uint64_t revision{};unsigned overlap{};int vertical{};
        {std::lock_guard lock(merged.mutex);revision=merged.revision;overlap=merged.overlap_pixels;vertical=merged.vertical_pixels;}
        for(int id=300;id<=304;++id)press(id);
        std::lock_guard lock(merged.mutex);
        check(merged.revision==revision && merged.overlap_pixels==overlap && merged.vertical_pixels==vertical && !merged.auto_requested && !merged.auto_busy && !merged.position_refusal.empty());
    }
    check(capture_admitted());
    stop_worker();rearm();ClearMerge();

    // 1c. The same lens-aware condition made for the other mounting is not drawn, with its reason.
    fixed_source={};fixed_source.loaded_v2=lens_condition(m2::MountOrientation::rotated_180);
    check(start_worker([]{return merged.decided && merged.mode==PreviewCMode::unavailable && merged.rendered_revision==merged.revision && merged.source_a.time_since_epoch().count()>0;}));
    {
        std::lock_guard lock(merged.mutex);
        check(merged.pixels.bytes.empty() && merged.error==FixedPreviewUnavailableText(m2::FixedCompositeSkip::orientation_differs));
        check(FixedPreviewUnavailableTitle(fixed_source).find(L"v2")!=std::wstring::npos);
    }
    check(capture_admitted());
    stop_worker();rearm();ClearMerge();

    // 2. A condition for the other mounting: C is not drawn, the reason is shown, requests still change nothing, the pair capture stays admitted.
    fixed_source={};fixed_source.loaded=m2::LoadedFixedCompositeCondition{condition(m2::MountOrientation::rotated_180),std::string(64,'b')};
    check(start_worker([]{return merged.decided && merged.mode==PreviewCMode::unavailable && merged.rendered_revision==merged.revision && merged.source_a.time_since_epoch().count()>0;}));
    {
        std::lock_guard lock(merged.mutex);
        check(merged.pixels.bytes.empty() && merged.error==FixedPreviewUnavailableText(m2::FixedCompositeSkip::orientation_differs));
        check(merged.fixed_plan.skip && *merged.fixed_plan.skip==m2::FixedCompositeSkip::orientation_differs);
    }
    paint();
    {
        PixelRect lower{12,LastPictureTop(client),client.right-24,client.bottom-kLowerPictureBottomMargin-LastPictureTop(client)};
        check(pink(lower)==0);
        std::uint64_t revision{};{std::lock_guard lock(merged.mutex);revision=merged.revision;}
        press(300);press(304);
        std::lock_guard lock(merged.mutex);
        check(merged.revision==revision && !merged.position_refusal.empty());
    }
    check(capture_admitted());
    stop_worker();rearm();ClearMerge();

    // 3. A damaged file, a version 2 condition without its profile, and one whose profile differs: the same,
    // each with its own reason, and the profile reasons worded as the pair capture words them.
    for(const auto reason:{m2::FixedCompositeSkip::condition_invalid,m2::FixedCompositeSkip::profile_absent,m2::FixedCompositeSkip::profile_differs,m2::FixedCompositeSkip::pose_outside_envelope}){
        fixed_source={};fixed_source.reason=reason;
        check(FixedConditionPresent());
        check(caption()==PreviewTitleFrame(L"校正を読めません") && PreviewTitleMarksMatch(caption()) && pair_label()==L"両台撮影 → 仮Merge保存");
        check(start_worker([]{return merged.decided && merged.mode==PreviewCMode::unavailable && merged.rendered_revision==merged.revision && merged.source_a.time_since_epoch().count()>0;}));
        {
            std::lock_guard lock(merged.mutex);
            check(merged.pixels.bytes.empty() && merged.error==FixedPreviewUnavailableText(reason));
            check(merged.fixed_plan.skip && *merged.fixed_plan.skip==reason);
        }
        if(reason!=m2::FixedCompositeSkip::condition_invalid){
            const auto capture_text=WidenUtf8(m2::FixedCompositeSkipText(reason));
            check(!capture_text.empty() && FixedPreviewUnavailableText(reason).rfind(capture_text,0)==0);
        }
        check(capture_admitted());
        stop_worker();rearm();ClearMerge();
    }

    // 4. No condition: the uncalibrated C stays, its position requests work, and no seam line is drawn.
    fixed_source={};
    check(!FixedConditionPresent());
    check(caption()==PreviewTitleFrame(L"校正なし・仮Merge") && PreviewTitleMarksMatch(caption()) && pair_label()==L"両台撮影 → 仮Merge保存");
    check(start_worker([]{return merged.decided && merged.mode==PreviewCMode::uncalibrated && !merged.pixels.bytes.empty();}));
    paint();check(pink(picture_rect())==0);
    {
        unsigned overlap{};std::uint64_t revision{};
        {std::lock_guard lock(merged.mutex);check(merged.mode==PreviewCMode::uncalibrated && !merged.pixels.bytes.empty());overlap=merged.overlap_pixels;revision=merged.revision;}
        press(300);
        std::lock_guard lock(merged.mutex);
        check(merged.overlap_pixels+1==overlap && merged.revision>revision && merged.position_refusal.empty());
    }
    // The press cleared C's picture; once drawn again it is admitted for the pair capture as before.
    check(start_worker_wait([]{return !merged.pixels.bytes.empty() && merged.rendered_revision==merged.revision;}));
    check(capture_admitted());
    stop_worker();rearm();ClearMerge();

    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);DestroyWindow(window);
    preview_window=nullptr;pair_button=nullptr;
    fixed_source={};stopping=true;
    CheckButtonLayouts([&](bool ok){check(ok);}); // #437: the buttons at the width of a narrow screen and at a wide one
    Log("fixed_c_ui_checks="+std::to_string(checks)+" failures="+std::to_string(failures)+" camera_operations=0");return failures?1:0;
}
// 6h. Hand presses across the drawing of the position before them (#437), through the window's own functions (PressLiveHand, AdvanceLiveHand, AskLiveEstimate,
//     BeginLiveCapture, PrepareLiveRuntime) with the real check of a condition and no worker: the plans are set by hand, so that the answers do not depend on
//     a worker's timing. In a section of its own so that other work on this file does not meet it.
//     - A press that comes while the position that a check of the window was given is not on the screen yet waits, and the presses of a burst (in every
//       phase: P drawn / a position waits to be drawn / P replaced and not drawn yet / a check runs) end at the position of their sum, to the bit.
//     - A picture that is not drawn with P for another reason (a session that carries a position not drawn yet) is not waited for: the press is refused with
//       its sentence and never applied later. A shot's result keeps P, so a press after it is checked at once.
//     - The button of the estimate is not accepted while a check runs, presses wait, or an accepted position is not on the screen yet (it waits to be drawn,
//       or it is P and the picture was not drawn with it), also through the window's own button; nothing is dropped, and the sentence that says so stays
//       until the hand has stopped moving.
//     - What waits is dropped, with a sentence and a log line, and never applied later, when Live stops, a pair or one camera is taken, a session begins or
//       the condition changes; a capture says how many presses it did not take in, in the rows of the capture, and Live's stop in the row of the stop.
void RunLiveCHandPressSmoke(const std::function<void(bool)>& check,
    const std::function<a0::m2::experimental::LoadedFixedCompositeConditionV3(bool,const std::string&)>& condition,
    const std::function<void()>& refresh,
    const std::function<a0::m2::experimental::StillReviewResult(a0::m2::experimental::RegisteredMapping,a0::m2::experimental::GeometryLevel,const std::string&,bool)>& shot,
    const a0::m2::experimental::RegisteredMapping& jpeg_mapping,
    const std::function<void(int)>& press_button){   // a press of a button of the window (WM_COMMAND)
    namespace m2=a0::m2::experimental;
    namespace render=a0::m2::render;
    using namespace std::chrono_literals;
    live_hand_check_override=nullptr;   // the real check of the condition
    const std::string sha(64,'1');
    const auto real=MakeWindowHandChecker(condition(true,sha));
    const LiveFrameSource no_frames{[]{return false;},nullptr};
    const LiveEstimator never=[&](const LiveJob&,const render::BgrImage&,const render::BgrImage&){check(false);return LiveEstimateOutcome{};};
    std::vector<std::string> lines;   // the lines of the hand buttons since the last begin()
    live_hand_log_tap=&lines;
    const auto logged=[&](const std::string& part){for(const auto& line:lines)if(line.find(part)!=std::string::npos)return true;return false;};
    const auto begin=[&]{
        live_placement_carry={};live_runtime.reset();
        fixed_source={};fixed_source.loaded_v3=condition(true,sha);
        PrepareLiveRuntime();
        const auto plan0=PlanFixedPreviewV3(*fixed_source.loaded_v3,mount_orientation,400,267);
        check(live_runtime && !plan0.skip && plan0.live);
        live_runtime->PublishBase(plan0);
        (void)live_runtime->RunPass(no_frames,never);
        {std::lock_guard lock(merged.mutex);
            merged.decided=true;merged.mode=PreviewCMode::fixed_composite;merged.fixed_plan=plan0;merged.drawn_plan=std::make_shared<const FixedPreviewPlan>(plan0);
            merged.pixels=Pixels{4,4,std::vector<unsigned char>(64,90)};merged.source_a=merged.source_b=Clock::now();merged.rendered_revision=merged.revision;}
        stopping=false;hand_step=LiveHandStepSize::coarse;
        hand_checks_running=0;hand_checks_total=0;hand_checks_peak=0;
        lines.clear();
        check(live_runtime->DrawnWithPlacement(DrawnPlanSnapshot()));
    };
    const auto bake=[&]{(void)live_runtime->RunPass(no_frames,never);};   // the worker: the position that waits is baked and P is replaced by it
    const auto draw=[&]{   // the window draws with the plan in force
        const auto plan=live_runtime->CurrentPlan();
        if(plan){std::lock_guard lock(merged.mutex);merged.fixed_plan=*plan;merged.drawn_plan=plan;}
    };
    const auto in_flight=[&]{for(int i=0;i<3000 && hand_future.valid();++i){std::this_thread::sleep_for(2ms);AdvanceLiveHand();}return !hand_future.valid();};
    // Settled: nothing runs or waits, P is drawn, and the window has seen it (its mark of a position on its way to the screen comes down at its tick, which may
    // be the one after the tick that took the check's result: the worker may bake and draw before the window takes the result).
    const auto settled=[&]{
        for(int i=0;i<3000;++i){
            AdvanceLiveHand();
            if(!LiveHandBusy() && !live_runtime->Status().placement.hand_wanted && live_runtime->DrawnWithPlacement(DrawnPlanSnapshot()) && !hand_undrawn)return true;
            bake();draw();std::this_thread::sleep_for(2ms);
        }
        return false;
    };
    const auto quiet=[&](int ticks){for(int i=0;i<ticks;++i){AdvanceLiveHand();bake();draw();}};   // time passes: nothing may start
    const auto hand_entered=[&]{return live_runtime->Status().placement.hand_entered;};
    const auto count_of=[](LiveHandButton button,bool fine){return LiveHandCountsOf(button,fine);};
    const auto sum_of=[&](std::initializer_list<LiveHandButton> buttons){m2::HandCounts sum{};for(const auto button:buttons)sum=m2::AddHandCounts(sum,count_of(button,false));return sum;};
    // A check that is held until the test lets it go (`open`): what the window does while a check runs is seen in its state, not in a time.
    std::atomic<bool> open{false};
    const auto hold_checks=[&]{open=false;live_hand_check_override=[real,&open](const m2::RegisteredMapping& base,const m2::HandCounts& total){
        while(!open.load())std::this_thread::sleep_for(2ms);return real(base,total);};};
    const auto wait_running=[&]{for(int i=0;i<1000 && hand_checks_running==0;++i)std::this_thread::sleep_for(2ms);return hand_checks_running==1;};
    LiveHandResult not_drawn;not_drawn.outcome=LiveHandOutcome::refused_not_drawn;
    const std::string not_drawn_text=LiveHandRefusalText(not_drawn);

    // A burst of fourteen presses (a press after P was replaced and before the picture is drawn with it, and the rest): p press, k wait for the check that runs,
    // b the worker bakes, w the window draws, a the window's tick.
    {
        struct Press {LiveHandButton button;bool fine;};
        const std::vector<Press> presses{{LiveHandButton::right,false},{LiveHandButton::right,false},{LiveHandButton::up,false},{LiveHandButton::left,false},
            {LiveHandButton::turn_clockwise,false},{LiveHandButton::down,true},{LiveHandButton::right,true},{LiveHandButton::turn_counter_clockwise,true},
            {LiveHandButton::up,true},{LiveHandButton::up,false},{LiveHandButton::left,true},{LiveHandButton::right,false},{LiveHandButton::down,false},
            {LiveHandButton::turn_counter_clockwise,false}};
        m2::HandCounts total{};
        for(const auto& press:presses)total=m2::AddHandCounts(total,count_of(press.button,press.fine));
        begin();
        size_t next=0;bool never_said_not_drawn=true,order_seen=false;
        const std::string script="p k p b p p a w a p p k p b p w a k p p b a w a k p b p w a k p p";
        for(const char step:script){
            switch(step){
            case 'p':
                if(next<presses.size()){hand_step=presses[next].fine?LiveHandStepSize::fine:LiveHandStepSize::coarse;PressLiveHand(presses[next].button);++next;}
                break;
            case 'k':check(in_flight());break;
            case 'b':bake();break;
            case 'w':draw();break;
            case 'a':AdvanceLiveHand();break;
            }
            if(live_notice.find("描いている途中")!=std::string::npos)never_said_not_drawn=false;
            if(step=='p' && hand_queued_presses>0)order_seen=true;
        }
        check(next==presses.size());
        check(settled());
        const auto status=live_runtime->Status();
        check(order_seen && never_said_not_drawn && live_notice.find("反映していません")==std::string::npos);
        check(status.placement.counters.hand_refused==0 && hand_checks_peak==1 && hand_checks_total>=2 && hand_checks_total<14);   // the sums were checked together
        check(!LiveHandBusy() && hand_queued_presses==0 && hand_queued.IsZero() && !hand_run_waits && !hand_undrawn);
        check(status.placement.source==LivePlacementSource::manual && status.placement.hand_entered && *status.placement.hand_entered==total);
        if(status.placement.hand_base){
            const auto direct=real(*status.placement.hand_base,total);
            check(direct.status==LiveHandCheck::Status::accepted && LivePlacementSameMapping(direct.mapping,status.placement.mapping));   // the sum solved once, to the bit
        }else check(false);
        check(live_runtime->DrawnWithPlacement(DrawnPlanSnapshot()));
        // the lines that say how the presses were taken: a press that waited, the run that checked their sum
        check(logged("route=queue") && logged("awaiting_draw=1") && logged("route=start") && logged("C ui_live_hand_queue_run presses=") && !logged("ui_live_hand_presses_dropped"));
    }

    // The state that a press was made in, a check that was accepted, and then the worker bakes it and nothing waits: a press that comes now is the one that used
    // to be refused as "not drawn" and lost. It waits, and is entered with the first one once the screen is drawn.
    begin();
    PressLiveHand(LiveHandButton::right);
    check(in_flight());
    check(hand_undrawn && live_runtime->Status().placement.hand_wanted.has_value());
    bake();   // P is replaced by the press; the picture is not drawn with it yet; no check runs and nothing waits
    check(!live_runtime->DrawnWithPlacement(DrawnPlanSnapshot()) && !live_runtime->Status().placement.hand_wanted && !LiveHandBusy() && hand_undrawn);
    PressLiveHand(LiveHandButton::up);
    check(hand_queued_presses==1 && hand_run_waits && !hand_future.valid() && logged("route=queue") && logged("awaiting_draw=1"));
    check(live_notice.find("描いている途中")==std::string::npos);
    {std::lock_guard lock(merged.mutex);
        const auto texts=CurrentLiveRowsTexts(merged.drawn_plan);
        check(texts.state.find(L"押したことを受け付けました。前の位置を描き終えてから、まとめて入れます（1 回分）")!=std::wstring::npos &&
            texts.state.find(L"位置を確かめています")==std::wstring::npos);}   // no check runs: the row does not say that one does
    draw();
    check(settled());
    check(!hand_undrawn && hand_entered() && *hand_entered()==sum_of({LiveHandButton::right,LiveHandButton::up}) && live_runtime->Status().placement.counters.hand_refused==0);

    // A press that began against a picture that was not drawn with P (the route would have made it wait) is refused with its sentence, and is not entered again.
    begin();
    PressLiveHand(LiveHandButton::right);
    check(in_flight());
    bake();
    check(!live_runtime->DrawnWithPlacement(DrawnPlanSnapshot()));
    StartLiveHand(count_of(LiveHandButton::up,false));
    check(in_flight());
    check(hand_queued_presses==0 && !hand_run_waits && live_notice==not_drawn_text && live_runtime->Status().placement.counters.hand_refused==1 && !logged("ui_live_hand_overtaken"));
    check(settled());
    check(hand_entered() && *hand_entered()==count_of(LiveHandButton::right,false));   // the refused press was not entered
    // the rule that decides it, with the one case that is entered again: the same P, with a picture that was drawn with it
    {
        LiveHandRetryContext retry;retry.outcome=LiveHandOutcome::refused_not_drawn;retry.began_drawn=true;retry.serial_at_begin=4;retry.serial_now=4;
        check(LiveHandCheckIsEnteredAgain(retry));
    }

    // A check that was overtaken while it ran (the machine moved) is entered again with what waits, once the screen is drawn.
    hold_checks();
    begin();
    PressLiveHand(LiveHandButton::right);
    check(wait_running() && hand_future.valid());
    (void)live_runtime->BeginCapture(DrawnPlanSnapshot());live_runtime->EndCapture();   // moves the machine's revision while the check runs
    open=true;
    check(in_flight());
    check(logged("C ui_live_hand_overtaken result=stale presses=1 retry=1") && hand_run_waits && hand_queued_presses==1);
    check(settled());
    check(hand_entered() && *hand_entered()==count_of(LiveHandButton::right,false) && hand_checks_total==2 && logged("C ui_live_hand_queue_run presses=1"));
    live_hand_check_override=nullptr;

    // A session begins while a check runs and the check comes back overtaken: its amount is put back among the ones that wait, and it is dropped with them (said,
    // and logged), not carried into the session that begins. The check is waited for first, and what waits is dropped after it.
    hold_checks();
    begin();
    PressLiveHand(LiveHandButton::right);
    check(wait_running());
    (void)live_runtime->BeginCapture(DrawnPlanSnapshot());live_runtime->EndCapture();
    open=true;
    PrepareLiveRuntime();
    check(hand_queued_presses==0 && hand_queued.IsZero() && !hand_run_waits && !hand_future.valid() && live_notice==LiveHandQueueLostText(1));
    check(logged("C ui_live_hand_overtaken result=stale presses=1 retry=1") && logged("C ui_live_hand_presses_dropped reason=session-begin presses=1"));
    quiet(10);
    check(hand_checks_total==1 && !hand_entered() && !LiveHandBusy());
    live_hand_check_override=nullptr;

    // A pair's result is applied (#437: the capture does not move P): the picture is still drawn with P, so a press right after it is checked at once from P and
    // goes in; a result with a position that the live C did not draw is refused and changes nothing.
    begin();
    check(BeginLiveCapture(DrawnPlanSnapshot()));
    {
        const auto before=live_runtime->Status().placement;
        ApplyCaptureToLivePlacement(shot(jpeg_mapping,m2::GeometryLevel::g2,sha,false));
        check(!live_runtime->Status().placement.capturing && live_runtime->Status().placement.serial==before.serial && !live_runtime->Status().placement.capture);
        check(BeginLiveCapture(DrawnPlanSnapshot()));
        ApplyCaptureToLivePlacement(shot(before.mapping,m2::GeometryLevel::g4,sha,false));
        const auto after=live_runtime->Status().placement;
        check(after.serial==before.serial && after.source==before.source && LivePlacementSameMapping(after.mapping,before.mapping) && after.capture && after.capture->level=="G4");
    }
    check(live_runtime->DrawnWithPlacement(DrawnPlanSnapshot()) && !hand_undrawn && !live_runtime->Status().placement.hand_wanted);
    PressLiveHand(LiveHandButton::right);
    check(in_flight());
    check(hand_queued_presses==0 && !hand_run_waits && live_notice!=not_drawn_text && logged("route=start") && !logged("route=queue") && !logged("ui_live_hand_overtaken"));
    check(live_runtime->Status().placement.counters.hand_refused==0);
    check(settled());
    check(hand_entered() && *hand_entered()==count_of(LiveHandButton::right,false) && hand_checks_total==1 && hand_queued_presses==0 && live_notice.empty() &&
        live_runtime->Status().placement.source==LivePlacementSource::manual);

    // The button of the estimate while a check runs: it is not accepted and says why; the presses wait on and all of them go in; no estimate was asked for.
    hold_checks();
    begin();
    PressLiveHand(LiveHandButton::right);
    check(wait_running());
    PressLiveHand(LiveHandButton::up);PressLiveHand(LiveHandButton::turn_clockwise);
    check(hand_future.valid() && hand_queued_presses==2);
    {
        const auto asked=live_runtime->Status().placement.counters.asked;
        check(AskLiveEstimate(DrawnPlanSnapshot()));
        check(live_notice==LiveEstimateRefusedByHandText() && live_notice=="手で動かしている途中です。動き終わってから押してください");
        check(hand_future.valid() && hand_queued_presses==2 && hand_run_waits==false && live_runtime->Status().placement.counters.asked==asked);
        check(logged("C ui_live_estimate_requested=1 result=hand-busy presses_waiting=2"));
    }
    open=true;
    check(settled());
    check(hand_entered() && *hand_entered()==sum_of({LiveHandButton::right,LiveHandButton::up,LiveHandButton::turn_clockwise}) && hand_checks_total==2 && !logged("ui_live_hand_presses_dropped"));
    live_hand_check_override=nullptr;
    // ... and with no check running, only the run that waits for the screen
    begin();
    PressLiveHand(LiveHandButton::right);
    check(in_flight());
    bake();
    PressLiveHand(LiveHandButton::up);PressLiveHand(LiveHandButton::turn_clockwise);
    check(hand_queued_presses==2 && hand_run_waits && !hand_future.valid() && hand_checks_total==1 && live_notice==LiveHandWithdrewEstimateText());
    {
        const auto asked=live_runtime->Status().placement.counters.asked;
        check(AskLiveEstimate(DrawnPlanSnapshot()));
        check(live_notice==LiveEstimateRefusedByHandText() && hand_queued_presses==2 && hand_run_waits && live_runtime->Status().placement.counters.asked==asked);
    }
    draw();
    check(settled());
    check(hand_checks_total==2 && hand_entered() && *hand_entered()==sum_of({LiveHandButton::right,LiveHandButton::up,LiveHandButton::turn_clockwise}));
    check(live_runtime->Status().placement.activity==LivePlacementActivity::idle);
    // once the position has stopped moving the button is accepted, and a press after it wins over the estimate, as before
    check(AskLiveEstimate(DrawnPlanSnapshot()) && live_notice.empty() && live_runtime->Status().placement.activity==LivePlacementActivity::requested && !hand_undrawn);
    PressLiveHand(LiveHandButton::down);
    check(settled() && hand_checks_total==3 && live_runtime->Status().placement.activity==LivePlacementActivity::idle);
    check(hand_entered() && *hand_entered()==sum_of({LiveHandButton::right,LiveHandButton::up,LiveHandButton::turn_clockwise,LiveHandButton::down}));

    // The refusal of the button stays until the hand has stopped moving: the result of the check that ran is taken, its position waits to be drawn, it is baked,
    // and only once the screen is drawn with it does the sentence go. Then the button is accepted.
    hold_checks();
    begin();
    open=true;PressLiveHand(LiveHandButton::right);check(settled());open=false;   // this press withdraws the estimate of the session's start: nothing is asked for now
    check(live_runtime->Status().placement.activity==LivePlacementActivity::idle);
    {
        const auto asked=live_runtime->Status().placement.counters.asked;
        PressLiveHand(LiveHandButton::up);
        check(wait_running() && hand_queued_presses==0);
        check(AskLiveEstimate(DrawnPlanSnapshot()) && live_notice==LiveEstimateRefusedByHandText());
        open=true;
        for(int i=0;i<3000 && hand_future.wait_for(0ms)!=std::future_status::ready;++i)std::this_thread::sleep_for(1ms);
        AdvanceLiveHand();   // the result is taken: the position waits to be drawn
        check(!hand_future.valid() && live_runtime->Status().placement.hand_wanted.has_value() && live_notice==LiveEstimateRefusedByHandText());
        AdvanceLiveHand();   // a tick before the worker bakes: the position still waits to be drawn, so the hand has not stopped
        check(live_notice==LiveEstimateRefusedByHandText() && live_runtime->Status().placement.hand_wanted.has_value());
        bake();AdvanceLiveHand();   // P is the hand's position, and the picture is not drawn with it yet
        check(!live_runtime->DrawnWithPlacement(DrawnPlanSnapshot()) && live_notice==LiveEstimateRefusedByHandText());
        draw();
        check(settled());
        check(live_notice.empty() && live_runtime->Status().placement.counters.asked==asked);
        check(hand_entered() && *hand_entered()==sum_of({LiveHandButton::right,LiveHandButton::up}));
        check(AskLiveEstimate(DrawnPlanSnapshot()) && live_notice.empty() && live_runtime->Status().placement.activity==LivePlacementActivity::requested);
    }
    live_hand_check_override=nullptr;
    // The same while the estimate of the session's start is asked for: the press withdraws it, and that is said once the hand has stopped moving, not in place
    // of the refusal.
    hold_checks();
    begin();
    check(live_runtime->Status().placement.activity==LivePlacementActivity::requested);
    PressLiveHand(LiveHandButton::right);
    check(wait_running());
    check(AskLiveEstimate(DrawnPlanSnapshot()) && live_notice==LiveEstimateRefusedByHandText());
    open=true;
    check(in_flight());
    check(live_notice==LiveEstimateRefusedByHandText() && live_runtime->Status().placement.activity==LivePlacementActivity::idle);
    check(settled());
    check(live_notice==LiveHandWithdrewEstimateText());
    live_hand_check_override=nullptr;
    // The button pressed again while its refusal is shown: refused again and only logged, so what the check meanwhile would have said is still said once the
    // hand has stopped moving.
    hold_checks();
    begin();
    check(live_runtime->Status().placement.activity==LivePlacementActivity::requested);
    PressLiveHand(LiveHandButton::right);
    check(wait_running());
    check(AskLiveEstimate(DrawnPlanSnapshot()) && live_notice==LiveEstimateRefusedByHandText());
    open=true;
    check(in_flight());
    check(live_notice==LiveEstimateRefusedByHandText() && live_notice_after_hand==LiveHandWithdrewEstimateText());
    lines.clear();
    check(AskLiveEstimate(DrawnPlanSnapshot()) && live_notice==LiveEstimateRefusedByHandText() && logged("C ui_live_estimate_requested=1 result=hand-busy presses_waiting=0 awaiting_draw=1"));
    check(settled());
    check(live_notice==LiveHandWithdrewEstimateText());
    live_hand_check_override=nullptr;

    // The button while the position of an accepted press waits to be drawn (no check runs, nothing waits) is not accepted either: no estimate is asked for, so a
    // press after it is not added on top of an estimate. The worker is given frames and an estimator that would move P, and the estimator never runs.
    {
        const auto old_mapping=live_mapping_check_override;
        live_mapping_check_override=LiveMappingChecker([](const m2::RegisteredMapping&){return std::vector<std::string>{};});
        begin();
        const LiveFrameSource frames{[]{return true;},[](render::BgrImage& a,render::BgrImage& b){
            a=render::BgrImage{400,267,std::vector<std::uint8_t>(400u*267u*3u,120)};b=render::BgrImage{400,267,std::vector<std::uint8_t>(400u*267u*3u,130)};return true;}};
        const auto base=[&]{std::lock_guard lock(merged.mutex);return std::make_shared<const FixedPreviewPlan>(merged.fixed_plan);}();
        auto estimated=base->live->baked.pose;estimated.tx_mm+=2.0;
        int estimator_runs=0;
        const LiveEstimator usable=[&](const LiveJob&,const render::BgrImage&,const render::BgrImage&){
            ++estimator_runs;LiveEstimateOutcome o;o.usable=true;o.pose=estimated;o.surface=base->live->baked.surface;o.band_brightness=100;return o;};
        PressLiveHand(LiveHandButton::right);
        check(in_flight() && live_runtime->Status().placement.hand_wanted.has_value() && live_runtime->Status().placement.activity==LivePlacementActivity::idle);
        const auto asked=live_runtime->Status().placement.counters.asked;
        check(AskLiveEstimate(DrawnPlanSnapshot()) && live_notice==LiveEstimateRefusedByHandText() && logged("C ui_live_estimate_requested=1 result=hand-busy presses_waiting=0 awaiting_draw=1"));
        check(live_runtime->Status().placement.counters.asked==asked && live_runtime->Status().placement.activity==LivePlacementActivity::idle);
        PressLiveHand(LiveHandButton::up);
        check(hand_queued_presses==1 && logged("route=queue"));
        bool done=false;
        for(int i=0;i<3000 && !done;++i){
            AdvanceLiveHand();(void)live_runtime->RunPass(frames,usable);draw();
            done=!LiveHandBusy() && hand_queued_presses==0 && !live_runtime->Status().placement.hand_wanted && live_runtime->DrawnWithPlacement(DrawnPlanSnapshot());
            if(!done)std::this_thread::sleep_for(2ms);
        }
        AdvanceLiveHand();
        const auto end=live_runtime->Status().placement;
        check(done && estimator_runs==0 && end.counters.asked==asked && end.activity==LivePlacementActivity::idle && end.source==LivePlacementSource::manual);
        check(end.hand_entered && *end.hand_entered==sum_of({LiveHandButton::right,LiveHandButton::up}) && end.counters.hand_refused==0 && live_notice.empty());
        check(!LivePlacementSameMapping(end.mapping,m2::RegisteredMapping{estimated,base->live->baked.surface,std::nullopt}));
        live_mapping_check_override=old_mapping;
    }

    // The hand's position is P and the screen is not drawn with it yet (no hand position waits to be drawn, the window's mark is up): the hand has not stopped
    // moving, so the button is not accepted either. A press after it waits for the picture, and both go in; no estimate is asked for.
    begin();
    PressLiveHand(LiveHandButton::right);
    check(in_flight());
    bake();
    check(!live_runtime->DrawnWithPlacement(DrawnPlanSnapshot()) && !live_runtime->Status().placement.hand_wanted && !LiveHandBusy() && hand_undrawn);
    {
        const auto asked=live_runtime->Status().placement.counters.asked;
        lines.clear();
        check(AskLiveEstimate(DrawnPlanSnapshot()) && live_notice==LiveEstimateRefusedByHandText() && hand_undrawn);
        check(live_runtime->Status().placement.counters.asked==asked && live_runtime->Status().placement.activity==LivePlacementActivity::idle);
        check(logged("C ui_live_estimate_requested=1 result=hand-busy presses_waiting=0 awaiting_draw=1"));
        lines.clear();
        PressLiveHand(LiveHandButton::up);
        check(hand_queued_presses==1 && hand_run_waits && !hand_future.valid() && logged("route=queue") && !logged("route=start"));
        draw();
        check(settled());
        check(hand_entered() && *hand_entered()==sum_of({LiveHandButton::right,LiveHandButton::up}) && hand_checks_total==2 && live_runtime->Status().placement.counters.hand_refused==0);
        check(live_notice.empty() && live_runtime->Status().placement.counters.asked==asked && live_runtime->Status().placement.activity==LivePlacementActivity::idle);
    }
    // The same through the window's button (WM_COMMAND, under merged.mutex): the window gives the plan that it holds, so nothing takes the lock twice, the
    // press returns, and the refusal is said.
    begin();
    {std::lock_guard lock(merged.mutex);merged.source_width=400;merged.source_height=267;merged.position_refusal.clear();}
    PressLiveHand(LiveHandButton::right);
    check(in_flight());
    bake();
    check(!live_runtime->DrawnWithPlacement(DrawnPlanSnapshot()) && !live_runtime->Status().placement.hand_wanted && !LiveHandBusy() && hand_undrawn);
    {
        const auto asked=live_runtime->Status().placement.counters.asked;
        lines.clear();
        press_button(304);
        check(live_notice==LiveEstimateRefusedByHandText() && hand_undrawn && logged("C ui_live_estimate_requested=1 result=hand-busy presses_waiting=0 awaiting_draw=1"));
        check(live_runtime->Status().placement.counters.asked==asked && live_runtime->Status().placement.activity==LivePlacementActivity::idle);
        {std::lock_guard lock(merged.mutex);check(merged.position_refusal.empty());}
        draw();
        check(settled() && live_notice.empty() && hand_entered() && *hand_entered()==count_of(LiveHandButton::right,false));
    }

    // A pair asked for while the position of an accepted press waits to be drawn: the mark comes down with it and the position that waited is dropped (the
    // capture is given P, which the picture is drawn with). The shot's result keeps P (#437), so a press after it is checked at once from P and goes in, and
    // nothing of the dropped press is added later.
    begin();
    PressLiveHand(LiveHandButton::right);
    check(in_flight() && hand_undrawn && live_runtime->Status().placement.hand_wanted.has_value());
    check(BeginLiveCapture(DrawnPlanSnapshot()) && capture_unentered_presses==1 && !hand_undrawn);
    const auto given=live_runtime->Status().placement;
    ApplyCaptureToLivePlacement(shot(given.mapping,m2::GeometryLevel::g4,sha,false));
    check(live_runtime->DrawnWithPlacement(DrawnPlanSnapshot()) && !live_runtime->Status().placement.hand_wanted && live_runtime->Status().placement.serial==given.serial);
    lines.clear();
    PressLiveHand(LiveHandButton::up);
    check(in_flight());
    check(hand_queued_presses==0 && !hand_run_waits && live_notice!=not_drawn_text && logged("route=start") && !logged("route=queue"));
    check(settled());
    check(hand_entered() && *hand_entered()==count_of(LiveHandButton::up,false) && hand_checks_total==2 && live_notice.empty() &&
        live_runtime->Status().placement.source==LivePlacementSource::manual);
    capture_unentered_presses=0;

    // The result of a check that is taken after its position was already baked and drawn (the worker was quicker than the window's tick): the window's mark
    // comes down at the next tick, and a press then is checked at once.
    hold_checks();
    begin();
    PressLiveHand(LiveHandButton::right);
    check(wait_running());
    open=true;hand_future.wait();
    bake();draw();
    AdvanceLiveHand();   // the result is taken now
    check(!hand_future.valid() && !live_runtime->Status().placement.hand_wanted && live_runtime->DrawnWithPlacement(DrawnPlanSnapshot()));
    AdvanceLiveHand();
    check(!hand_undrawn);
    lines.clear();
    PressLiveHand(LiveHandButton::up);
    check(logged("route=start") && hand_future.valid());
    check(settled() && !hand_undrawn && hand_entered() && *hand_entered()==sum_of({LiveHandButton::right,LiveHandButton::up}));
    live_hand_check_override=nullptr;

    // What waits is not applied later. The setup: one press is in, P is replaced by it and the picture is not drawn with it, and two presses wait.
    const auto stage=[&]{
        begin();
        PressLiveHand(LiveHandButton::right);
        check(in_flight());
        bake();
        PressLiveHand(LiveHandButton::up);PressLiveHand(LiveHandButton::turn_clockwise);
        check(hand_queued_presses==2 && hand_run_waits && !hand_future.valid() && hand_checks_total==1 && live_notice==LiveHandWithdrewEstimateText());
    };
    const auto first_only=count_of(LiveHandButton::right,false);
    // Live stops: the sentence says what to do next, and the row of the stop (drawn while Live is stopped) says how many presses it dropped
    preview_joined=false;
    stage();
    stopping=true;AdvanceLiveHand();
    check(hand_queued_presses==0 && !hand_run_waits && live_notice==LiveHandQueueLostText(2,true) && hand_checks_total==1 && logged("C ui_live_hand_presses_dropped reason=live-stopped presses=2"));
    check(live_stop_lost_presses==2);   // the stop is not complete yet: the number waits for its row
    capture_status=L"ライブビューを停止しました。";AppendStopLostPresses(live_stop_lost_presses);live_stop_lost_presses=0;
    check(capture_status==std::wstring(L"ライブビューを停止しました。\n")+WidenUtf8("押した 2 回分は反映していません。この分では位置を変えていません。「ライブ再開」を押してから、もう一度押してください"));
    stopping=false;draw();quiet(30);
    check(hand_checks_total==1 && hand_entered() && *hand_entered()==first_only);
    stage();   // the stop is complete when the drop happens: the row is written at once
    preview_joined=true;capture_status=L"ライブビューを停止しました。";stopping=true;AdvanceLiveHand();preview_joined=false;
    check(live_stop_lost_presses==0 && capture_status.find(L"押した 2 回分は反映していません")!=std::wstring::npos && capture_status.find(L"「ライブ再開」を押してから")!=std::wstring::npos);
    stopping=false;draw();quiet(30);
    check(hand_checks_total==1 && hand_entered() && *hand_entered()==first_only);
    // a pair is asked for: it is refused while the screen is not drawn with P (what waits stays), and once drawn it is given P and does not take in what waits
    stage();
    check(!BeginLiveCapture(DrawnPlanSnapshot()) && live_notice==LiveCaptureRefusalText(LiveCaptureAdmission::not_drawn,false) && hand_queued_presses==2 && hand_run_waits);
    draw();
    check(BeginLiveCapture(DrawnPlanSnapshot()) && live_capture_held && pending_confirmed && live_notice==LiveHandDroppedByCaptureText() && hand_queued_presses==0 && !hand_run_waits);
    check(capture_unentered_presses==2 && logged("C ui_live_hand_presses_dropped reason=capture presses=2"));
    if(pending_confirmed)check(LivePlacementSameMapping(pending_confirmed->mapping,live_runtime->Status().placement.mapping) && pending_confirmed->manual_entered && *pending_confirmed->manual_entered==first_only);
    EndLiveCaptureHold();
    capture_unentered_presses=0;
    quiet(30);
    check(hand_checks_total==1 && hand_entered() && *hand_entered()==first_only);
    // a pair is asked for while a position was accepted and waits to be drawn: that press is not taken in either, and is counted
    begin();
    PressLiveHand(LiveHandButton::right);
    check(in_flight() && live_runtime->Status().placement.hand_wanted.has_value());
    check(BeginLiveCapture(DrawnPlanSnapshot()) && capture_unentered_presses==1 && logged("C ui_live_hand_presses_dropped reason=capture presses=1"));
    check(pending_confirmed && pending_confirmed->source==m2::ConfirmedPositionSource::fixed_condition && !pending_confirmed->manual_entered);
    EndLiveCaptureHold();
    capture_unentered_presses=0;
    // a session begins with the same condition: the position is carried, what waited is not, and the sentence says so
    stage();
    PrepareLiveRuntime();
    check(hand_queued_presses==0 && !hand_run_waits && live_notice==LiveHandQueueLostText(2) && live_runtime && hand_entered() && *hand_entered()==first_only);
    check(logged("C ui_live_hand_presses_dropped reason=session-begin presses=2"));
    quiet(10);
    check(hand_checks_total==1 && hand_entered() && *hand_entered()==first_only);
    // the condition changes: the hand position goes with it, and what waited is not applied to the new one
    stage();
    fixed_source.loaded_v3=condition(true,std::string(64,'2'));
    PrepareLiveRuntime();
    check(hand_queued_presses==0 && !hand_run_waits && live_notice==LiveHandQueueLostText(2) && live_runtime && !hand_entered() && live_runtime->Status().placement.source!=LivePlacementSource::manual);
    quiet(10);
    check(hand_checks_total==1 && !hand_entered());
    // a sum that leaves the range of the counts is refused with its sentence (it used to be only in the log)
    stage();
    hand_queued.seam_dx=std::numeric_limits<std::int32_t>::max();
    PressLiveHand(LiveHandButton::left);
    {
        LiveHandResult refused;refused.outcome=LiveHandOutcome::refused_range;
        check(live_notice==LiveHandRefusalText(refused) && hand_queued_presses==2 && hand_queued.seam_dx==std::numeric_limits<std::int32_t>::max());
    }
    hand_queued={};hand_queued_presses=0;hand_run_waits=false;SetLiveNotice({});
    // presses that add up to nothing: no check runs for them, the log says so in the same shape as for a sum that is checked, and the position is the first press's
    hold_checks();
    begin();
    PressLiveHand(LiveHandButton::right);
    check(wait_running());
    PressLiveHand(LiveHandButton::left);PressLiveHand(LiveHandButton::right);
    open=true;
    check(settled());
    check(logged("C ui_live_hand_queue_run presses=2 delta_seam_dx_counts=0 delta_seam_dy_counts=0 delta_rotation_counts=0 sum_is_zero=1 quality_accepted=0"));
    check(hand_checks_total==1 && hand_entered() && *hand_entered()==first_only);
    live_hand_check_override=nullptr;
    begin();
    PressLiveHand(LiveHandButton::right);
    check(in_flight());
    bake();
    PressLiveHand(LiveHandButton::left);PressLiveHand(LiveHandButton::right);
    draw();
    check(settled());
    check(logged("C ui_live_hand_queue_run presses=2 delta_seam_dx_counts=0 delta_seam_dy_counts=0 delta_rotation_counts=0 sum_is_zero=1 quality_accepted=0"));
    check(hand_checks_total==1 && hand_entered() && *hand_entered()==first_only && live_notice.empty());
    // a press while a pair holds P and a check still runs is refused now with its sentence, not queued (it would only be dropped later), and the pair says
    // that it did not take the press in
    hold_checks();
    begin();
    PressLiveHand(LiveHandButton::right);
    check(wait_running() && hand_future.valid());
    check(BeginLiveCapture(DrawnPlanSnapshot()) && live_capture_held && hand_capture_dropped && capture_unentered_presses==1);
    PressLiveHand(LiveHandButton::up);
    {
        LiveHandResult refused;refused.outcome=LiveHandOutcome::refused_capturing;
        check(live_notice==LiveHandRefusalText(refused) && hand_queued_presses==0 && hand_queued.IsZero() && logged("route=refuse-capturing"));
    }
    open=true;
    check(in_flight());
    EndLiveCaptureHold();
    capture_unentered_presses=0;
    check(!LiveHandBusy() && hand_queued_presses==0 && !live_runtime->Status().placement.hand_entered && !live_runtime->Status().placement.hand_wanted);   // the check's press was not applied
    live_hand_check_override=nullptr;

    // The rows of a pair that did not take presses in, through the window's own request: Live is stopped for the capture, and the state row is not drawn then,
    // so the row under the picture of C (capture_status, drawn whether or not Live is stopped) says it when the pair is asked for and in front of its result.
    hold_checks();
    begin();
    PressLiveHand(LiveHandButton::right);
    check(wait_running());
    PressLiveHand(LiveHandButton::up);
    check(hand_future.valid() && hand_queued_presses==1);
    for(int i=0;i<40;++i){
        refresh();{std::lock_guard lock(merged.mutex);merged.source_a=merged.source_b=Clock::now();merged.rendered_revision=merged.revision;}
        capture_pending.reset();capture_status.clear();RequestCapture(2);
        if(capture_pending || !capture_status.empty())break;
        std::this_thread::sleep_for(50ms);
    }
    check(capture_pending && *capture_pending==2 && stopping && live_capture_held && capture_unentered_presses==2);
    check(LiveCaptureUnenteredAskText(2)=="（撮影の直前に押した手の押下 2 回分は、入れずに撮ります）");
    check(capture_status==std::wstring(L"両台撮影・確認用JPEG Mergeの準備中：両Liveを停止しています…\n")+WidenUtf8("（撮影の直前に押した手の押下 2 回分は、入れずに撮ります）"));
    capture_status=L"撮影を保存しました。";   // what the result row says; the presses go in front of it
    PutCaptureUnenteredFirst();
    check(LiveCaptureUnenteredResultText(2)=="撮影の直前に押した手の押下 2 回分は入っていません。JPEG とライブは、撮影の前の位置のままです");
    check(capture_status==WidenUtf8("撮影の直前に押した手の押下 2 回分は入っていません。JPEG とライブは、撮影の前の位置のままです")+L"\n撮影を保存しました。" && capture_unentered_presses==0);
    open=true;
    check(in_flight());
    EndLiveCaptureHold();
    capture_pending.reset();stopping=false;
    live_hand_check_override=nullptr;
    // One camera's capture while presses wait: they are not taken in either, and the rows of the capture say how many, as for a pair. The press whose check
    // runs is not dropped: one camera's capture does not hold P, and the check goes on.
    hold_checks();
    begin();
    PressLiveHand(LiveHandButton::right);
    check(wait_running());
    PressLiveHand(LiveHandButton::up);PressLiveHand(LiveHandButton::turn_clockwise);
    check(hand_future.valid() && hand_queued_presses==2);
    lines.clear();
    for(int i=0;i<40;++i){
        refresh();{std::lock_guard lock(merged.mutex);merged.source_a=merged.source_b=Clock::now();merged.rendered_revision=merged.revision;}
        capture_pending.reset();capture_status.clear();RequestCapture(0);
        if(capture_pending || !capture_status.empty())break;
        std::this_thread::sleep_for(50ms);
    }
    check(capture_pending && *capture_pending==0 && stopping && !live_capture_held && capture_unentered_presses==2 && hand_queued_presses==0 && !hand_run_waits);
    check(capture_status==std::wstring(L"Aを撮影する準備中：両Liveを停止しています…\n")+WidenUtf8(LiveCaptureUnenteredAskText(2)) && logged("C ui_live_hand_presses_dropped reason=capture presses=2"));
    open=true;
    check(in_flight());
    AdvanceLiveHand();
    check(capture_unentered_presses==2 && live_stop_lost_presses==0 && !logged("reason=live-stopped"));
    check(live_runtime->Status().placement.hand_wanted && *live_runtime->Status().placement.hand_wanted==count_of(LiveHandButton::right,false));   // the check's press is in
    capture_status=L"保存済み";
    PutCaptureUnenteredFirst();
    check(LiveCaptureUnenteredResultText(2,false)=="撮影の直前に押した手の押下 2 回分は入っていません");
    check(capture_status==WidenUtf8(LiveCaptureUnenteredResultText(2,false))+L"\n保存済み" && capture_unentered_presses==0 && !capture_unentered_one_camera);
    capture_unentered_presses=0;live_stop_lost_presses=0;
    capture_pending.reset();stopping=false;
    live_hand_check_override=nullptr;
    // a pair that was asked for with nothing pending says nothing of presses
    begin();
    check(BeginLiveCapture(DrawnPlanSnapshot()) && capture_unentered_presses==0 && live_notice.empty());
    EndLiveCaptureHold();

    // The result rows of a capture that did not take presses in, through the window's own steps (AdvanceCapture takes the result of the capture's worker; no
    // camera is touched): a saved capture, a failed one, and Lives that did not stop safely. The presses are said first, and the result follows.
    {
        const bool joined_before=preview_joined,closing_before=closing,blocked_before=capture_restart_blocked,passed_before=all_sessions_passed;
        const auto saved_before=captures_saved;
        const auto take=[&](CaptureUiOutcome outcome){
            std::promise<CaptureUiOutcome> done;capture_future=done.get_future();done.set_value(std::move(outcome));
            preview_joined=true;   // the Lives are stopped and joined (the stop's own step of AdvanceCapture is not taken)
            AdvanceCapture(nullptr);
        };
        const std::wstring unentered=WidenUtf8(LiveCaptureUnenteredResultText(2))+L"\n";
        // saved (the window is closing, so that no Live is started again: the row is written before that)
        capture_unentered_presses=2;capture_unentered_one_camera=false;capture_status.clear();
        CaptureUiOutcome saved;saved.capture.success=true;saved.capture.closed=true;saved.capture.path=L"saved.jpg";
        closing=true;take(saved);closing=closing_before;
        check(capture_status==unentered+L"保存済み: saved.jpg" && capture_unentered_presses==0 && !capture_future.valid());
        // A late camera result still displays its verified files and never starts another session automatically.
        CaptureUiOutcome late;
        late.pair_originals_published=true;late.camera_deadline_passed=true;late.capture.closed=true;late.capture.path=L"saved.jpg";
        const auto restart_before=preview_restart_override;
        unsigned unintended_restarts=0;preview_restart_override=[&]{++unintended_restarts;};
        take(late);preview_restart_override=restart_before;
        check(unintended_restarts==0 && capture_status.find(L"保存済み: saved.jpg")==0 &&
            capture_status.find(WidenUtf8(capture_stage_text::kDeadlineWarning.text))!=std::wstring::npos);
        // failed: Live stays stopped and the row says so
        capture_unentered_presses=2;capture_status.clear();
        CaptureUiOutcome failed;failed.capture.success=false;
        take(failed);
        check(capture_status==unentered+L"撮影・保存に失敗しました。再撮影せず停止中です。" && capture_unentered_presses==0);
        // the Lives did not stop safely: no shot
        capture_unentered_presses=2;capture_status.clear();
        EndCaptureNotSafelyStopped();
        check(capture_status==unentered+L"Liveの安全な終了を確認できません。撮影せず停止しました。" && capture_unentered_presses==0);
        // presses that Live's stop drops while a capture is asked for or running are kept for the capture's result row (the running row is replaced by it),
        // and counted there with the ones that it did not take in
        capture_pending=0;stopping=true;capture_status=L"Aを1回撮影してPCへ保存しています…";
        hand_queued=LiveHandCountsOf(LiveHandButton::right,false);hand_queued_presses=2;hand_run_waits=true;
        AdvanceLiveHand();
        check(capture_status==L"Aを1回撮影してPCへ保存しています…" && live_stop_lost_presses==2 && hand_queued_presses==0 && !hand_run_waits);
        capture_pending.reset();stopping=false;
        capture_unentered_presses=1;capture_status=L"保存済み";
        PutCaptureUnenteredFirst();
        check(capture_status==WidenUtf8(LiveCaptureUnenteredResultText(3))+L"\n保存済み" && live_stop_lost_presses==0);
        preview_joined=joined_before;capture_restart_blocked=blocked_before;all_sessions_passed=passed_before;captures_saved=saved_before;
        capture_status.clear();
    }

    ClearMerge();stopping=true;
    live_hand_log_tap=nullptr;
    live_placement_carry={};live_runtime.reset();fixed_source={};
    SetLiveNotice({});
}

// Camera-free contract of the registered live C (condition v3, #417 LC), on synthetic frames. The real merge worker with its helper
// thread (the worker of the live registration), Paint with its two rows, the position buttons and the pair-capture admission run;
// the condition comes from memory (two pinhole cameras built here), the estimator is a scripted function (live_estimator_override,
// as preview_restart_override is for the settings smoke), and the design constants ask for a follow-up every 0.15 s and a holding time of
// 0.8 s (#437: the runtime reads none of them, so a run that sees the estimator asked once for the start and once for each press shows that
// nothing follows). No settings file is read or written, and no Discover/Open/Run or hardware lease exists.
int RunLiveCUiSmoke(){
    Log("live_c_ui_synthetic=1 camera_operations=0");
    namespace m2=a0::m2::experimental;
    namespace render=a0::m2::render;
    namespace cr=a0::m2::experimental::content_registration;
    using namespace std::chrono_literals;
    unsigned checks{},failures{};const auto check=[&](bool ok){++checks;if(!ok){++failures;Log("live_c_ui_failed_check="+std::to_string(checks));}};

    // ---- the rig: A level, B turned by 1 degree and tilted by 0.5, both seeing the whole raster of the condition ----
    using Mat=std::array<double,9>;
    const auto mul=[](const Mat& a,const Mat& b){Mat r{};for(int i=0;i<3;++i)for(int j=0;j<3;++j)for(int k=0;k<3;++k)r[i*3+j]+=a[i*3+k]*b[k*3+j];return r;};
    const auto rot_x=[](double degrees){const double c=std::cos(degrees*std::numbers::pi/180),s=std::sin(degrees*std::numbers::pi/180);return Mat{1,0,0,0,c,-s,0,s,c};};
    const auto rot_z=[](double degrees){const double c=std::cos(degrees*std::numbers::pi/180),s=std::sin(degrees*std::numbers::pi/180);return Mat{c,-s,0,s,c,0,0,0,1};};
    const auto pinhole=[&](const Mat& r,double x0,double y0,double height){
        constexpr double focal=6000,cx=3680,cy=2456;
        const std::array<double,3> t{-(r[0]*x0+r[1]*y0+r[2]*(-height)),-(r[3]*x0+r[4]*y0+r[5]*(-height)),-(r[6]*x0+r[7]*y0+r[8]*(-height))};
        Mat h=mul(Mat{focal,0,cx,0,focal,cy,0,0,1},Mat{r[0],r[1],t[0],r[3],r[4],t[1],r[6],r[7],t[2]});
        if(mount_orientation==m2::MountOrientation::rotated_180)h=mul(Mat{-1,0,2*cx,0,-1,2*cy,0,0,1},h);   // mounted turned by 180 degrees: the frame is turned
        for(auto& v:h)v/=h[8];
        return render::CameraProjection(render::CameraIntrinsics(focal,focal,cx,cy),render::LensDistortion(0,0,0,0,0),h);
    };
    const render::OutputRaster raster{render::DocumentRegionUm{450000,60000,650000,160000},254,2000,1000};
    const auto profile=[&](){
        return m2::FixedCompositeProfileBinding{render::DocumentRenderParameters{raster,pinhole(rot_x(0),520,110,1100),pinhole(mul(rot_z(1.0),rot_x(0.5)),580,110,1100),
            a0::m2::StitchLayout::camera_a_left_camera_b_right,render::Resampling::bilinear},std::string("smoke-profile"),std::string(64,'d'),std::string(64,'e')};
    };
    const auto condition=[&](bool live,const std::string& sha){
        m2::FixedCompositeConditionV3 c;
        c.created_utc="2026-01-01T00:00:00Z";c.revision.sequence=1;
        c.source.profile_file="profile.json";c.source.profile_file_sha256=std::string(64,'a');c.source.profile_fingerprint_sha256=std::string(64,'b');c.source.policy_sha256=std::string(64,'c');
        c.orientation=mount_orientation;c.raster=raster;c.seam.column=1000;c.seam.origin=m2::FixedSeamOrigin::operator_set;
        c.registration.envelope.position_mm=10;c.registration.envelope.rotation_deg=2;c.registration.envelope.tilt_deg=1;c.registration.envelope.height_percent=5;
        c.registration.geometry={8,16,256};c.registration.surface_envelope=m2::SurfaceEnvelope{20,4};c.registration.apply_beyond_envelope=true;
        c.registration.parallax=m2::FixedCompositeConditionV3::Registration::Parallax{1};
        if(live){m2::FixedCompositeConditionV3::Registration::Live l;l.limits.brown_lowe_alpha=8;l.limits.brown_lowe_beta=0.3;l.limits.minimum_unique_blocks=3;
            l.limits.maximum_prediction_sigma_px=0.25;l.limits.maximum_residual_rms_px=0.3;l.limits.maximum_residual_p95_px=0.6;l.limits.maximum_bin_bias_px=0.25;
            l.limits.convergence_px=0.05;l.limits.start_agreement_px=0.25;c.registration.live=l;}
        c.seam_gate.limit_px=1;c.seam_gate.guard_band_px=0.2;
        return m2::LoadedFixedCompositeConditionV3{c,sha,profile()};
    };
    const auto lens_condition=[&](){
        m2::FixedCompositeConditionV2 c;
        c.created_utc="2026-11-04T12:00:00Z";c.orientation=mount_orientation;c.raster=raster;c.scale_auto_correction_max_percent=1;
        c.seam={1000,m2::FixedSeamOrigin::operator_set};
        return m2::LoadedFixedCompositeConditionV2{c,std::string(64,'c'),profile()};
    };

    // ---- the scripted estimator: what it is asked on which thread, and what it answers ----
    struct Script {
        std::atomic<int> mode{0};         // 0: pose A, 1: not usable, 2: a pose that cannot be drawn, 3: pose B
        std::atomic<int> calls{0};
        std::atomic<int> wrong_frames{0};
        std::mutex mutex;
        std::vector<std::thread::id> threads;
        std::vector<LiveJobKind> kinds;
    };
    const auto script=std::make_shared<Script>();
    const cr::PoseParameters pose_a{0.3,-0.2,0.5,1.5,-1.0,0.0},pose_b{0.1,0.1,0.2,5.0,2.0,0.0};
    const auto install_estimator=[&]{
        live_estimator_override=[script,pose_a,pose_b](const LiveJob& job,const render::BgrImage& a,const render::BgrImage& b){
            ++script->calls;
            if(a.width!=400 || a.height!=267 || b.width!=400 || b.height!=267)++script->wrong_frames;
            {std::lock_guard lock(script->mutex);script->threads.push_back(std::this_thread::get_id());script->kinds.push_back(job.kind);}
            LiveEstimateOutcome outcome;
            const int mode=script->mode;
            if(mode==1){outcome.reasons.emplace_back("too-few-points");return outcome;}
            outcome.usable=true;
            outcome.pose=mode==2?cr::PoseParameters{0,0,0.4,3000.0,0,0}:mode==3?pose_b:pose_a;
            outcome.band_brightness=100;
            if(job.kind==LiveJobKind::follow){outcome.change_px=0.1;outcome.inlier_fraction=0.9;}
            return outcome;
        };
    };
    // The old lines of the follow-up, of holding and of the retry, shortened so that they would act within the run if anything still read them
    // (#437 stage 1: nothing does); the other values are the draft design's.
    LiveTrackerDesign shortened=kLiveTrackerDesignDraft;
    shortened.tracker.follow_interval_seconds=0.15;shortened.tracker.hold_seconds=0.8;shortened.tracker.full_retry_seconds=0.3;
    shortened.tracker.adopt_threshold_px=0;shortened.tracker.adopt_sigma_factor=0;

    const auto frame=[](BYTE b,BYTE g,BYTE r){Pixels p{400,267,{}};p.bytes.assign(static_cast<size_t>(p.width)*p.height*4,0);
        for(size_t i=0;i<p.bytes.size();i+=4){p.bytes[i]=b;p.bytes[i+1]=g;p.bytes[i+2]=r;}return p;};
    for(int i=0;i<2;++i){cameras[i]=std::make_unique<Camera>();auto& c=*cameras[i];
        c.alias=i==0?"CAM-A":"CAM-B";c.pixels=i==0?frame(100,100,100):frame(200,200,200);
        c.frames=25;c.first=Clock::now()-std::chrono::seconds(3);c.last=Clock::now();}
    stopping=false;run_seconds=0;run_start=Clock::now();
    const auto refresh=[&]{for(const auto& camera:cameras){std::lock_guard lock(camera->mutex);camera->last=Clock::now();++camera->frames;}};
    auto instance=GetModuleHandleW(nullptr);WNDCLASSW wc{};wc.lpfnWndProc=WindowProc;wc.hInstance=instance;wc.lpszClassName=L"A0LiveCUiSmoke";
    if(!RegisterClassW(&wc))return 2;
    HWND window=CreateWindowExW(0,wc.lpszClassName,L"synthetic live C test",WS_OVERLAPPEDWINDOW,0,0,1400,960,nullptr,nullptr,instance,nullptr);
    if(!window)return 2;
    for(int j=0;j<5;++j)merge_buttons[j]=CreateWindowExW(0,L"BUTTON",L"x",WS_CHILD,0,0,10,10,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(300+j)),instance,nullptr);
    seam_button=CreateWindowExW(0,L"BUTTON",L"x",WS_CHILD|BS_AUTOCHECKBOX,0,0,10,10,window,reinterpret_cast<HMENU>(404),instance,nullptr);
    bool controls=seam_button!=nullptr;for(const auto button:merge_buttons)controls=controls && button!=nullptr;
    try{CreateHandButtons(window,instance);}catch(const std::exception&){controls=false;}
    if(!controls){DestroyWindow(window);return 2;}
    SendMessageW(seam_button,BM_SETCHECK,BST_CHECKED,0);
    HDC dc=CreateCompatibleDC(nullptr);BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=1400;info.bmiHeader.biHeight=-960;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;void* bits{};auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!dc || !bitmap){DestroyWindow(window);return 2;}
    auto old=SelectObject(dc,bitmap);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(240,240,240));
    const RECT client{0,0,1400,960};
    const auto paint=[&]{refresh();Paint(dc,client);GdiFlush();};
    const auto wait_for=[&](auto ready,int milliseconds=10000){
        for(int i=0;i<milliseconds/50;++i){refresh();std::this_thread::sleep_for(50ms);if(ready())return true;}
        return false;
    };
    const auto press=[&](int id){SendMessageW(window,WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),reinterpret_cast<LPARAM>(id==404?seam_button:merge_buttons[id-300]));};
    const auto capture_admitted=[&]{
        capture_pending.reset();RequestCapture(2);const bool admitted=capture_pending.has_value() && *capture_pending==2;
        capture_pending.reset();
        EndLiveCaptureHold();   // the request held the position (the machine's capture, the mark); no shot follows, so it ends here
        return admitted;
    };
    // The pair must be fresh when the capture is asked for, and a busy machine can make a check or a paint take longer than that:
    // ask again with fresh frames a few times; a refusal is still a failure after that.
    const auto capture_admitted_soon=[&]{
        for(int i=0;i<40;++i){refresh();std::this_thread::sleep_for(60ms);if(capture_admitted())return true;}
        return false;
    };
    const auto rearm=[&]{stopping=false;capture_stop_requested=false;capture_pending.reset();};
    const auto drawn_plan=[&]{std::lock_guard lock(merged.mutex);return merged.fixed_plan;};
    const auto drawn_frames=[&]{std::lock_guard lock(merged.mutex);return merged.frames;};
    const auto picture_ready=[&]{std::lock_guard lock(merged.mutex);return merged.decided && merged.mode==PreviewCMode::fixed_composite && merged.frames>=3 && !merged.pixels.bytes.empty();};
    // The picture of a registered C starts below the two rows.
    const auto picture_rect=[&]{std::lock_guard lock(merged.mutex);
        return FitPixels(merged.pixels,12,LastPictureTop(client),client.right-24,client.bottom-kLowerPictureBottomMargin-LastPictureTop(client));};
    const auto pink=[&](const PixelRect& rect){unsigned count{};
        for(int y=rect.top;y<rect.top+rect.height;++y)for(int x=rect.left;x<rect.left+rect.width;++x)if(GetPixel(dc,x,y)==kSeamLineColor)++count;return count;};
    const auto lit=[&](int top,int bottom){unsigned count{};for(int y=top;y<bottom;++y)for(int x=12;x<900;++x)if(GetPixel(dc,x,y)!=RGB(0,0,0))++count;return count;};
    // The state row and the direction row of the last paint both have text.
    const auto lit_rows=[&]{const int middle=client.bottom/2+PreviewLowerShift(client.right);
        return lit(middle+last_lower_rows.state_top,middle+last_lower_rows.state_top+last_lower_rows.state_height)>100 &&
            lit(middle+last_lower_rows.orientation_top,middle+last_lower_rows.orientation_top+last_lower_rows.orientation_height)>100;};
    // fresh: a window that was just opened (nothing is carried from a session before); otherwise the runtime of the session before is
    // still there, as it is when StartPreview begins the next session.
    bool real_mapping_check=false;
    const auto start=[&](bool live,bool scripted,bool fresh=true,const std::string& sha=std::string(64,'1')){
        fixed_source={};fixed_source.loaded_v3=condition(live,sha);
        if(fresh){live_placement_carry={};live_runtime.reset();}
        live_design_override=shortened;
        if(scripted)install_estimator();else live_estimator_override=nullptr;
        script->mode=0;script->calls=0;script->wrong_frames=0;{std::lock_guard lock(script->mutex);script->threads.clear();script->kinds.clear();}
        // The scripted positions (a position that cannot be drawn, a long move) are not meant to pass the cover check: it is switched off for them, and
        // the block that holds the real check connected (6e) switches it on.
        live_mapping_check_override=real_mapping_check?LiveMappingChecker{}:LiveMappingChecker([](const m2::RegisteredMapping&){return std::vector<std::string>{};});
        PrepareLiveRuntime();
        merge_worker=std::jthread(MergeLoop);
    };
    const auto finish=[&]{
        merge_worker.request_stop();merge_worker.join();rearm();ClearMerge();
    };
    const auto state_text=[&]{return live_runtime?live_runtime->Status().state_text:std::string();};
    const auto contains=[](const std::string& text,const std::string& part){return text.find(part)!=std::string::npos;};

    // 1. The connected estimate (the real connection, with the condition's ranges) on frames that are plain grey: there is nothing
    //    to estimate from, and it says so. C is drawn with the condition's position, the rows say that no position could be decided (not
    //    that C is registered, and not that the estimate is unconnected), A's direction is shown and B's is not measured; nothing is
    //    estimated again by itself, the position buttons change nothing, the automatic button asks for one more estimate, and the pair
    //    capture stays admitted.
    check(captures_saved==0);
    start(true,false);
    check(live_runtime!=nullptr && live_runtime->Enabled());
    check(wait_for(picture_ready));
    check(wait_for([&]{return contains(state_text(),"映像からは位置を合わせ直せませんでした");}));
    {
        const auto plan=drawn_plan();
        check(plan.live!=nullptr && plan.live->baked.pose.IsZero() && plan.lens_aware);
        const auto status=live_runtime->Status();
        check(status.placement.source==LivePlacementSource::fixed_condition && status.placement.outcome==LivePlacementOutcomeKind::not_decided &&
            status.placement.counters.jobs==1 && status.rebakes==0);
        check(contains(status.state_text,"条件の位置") && !contains(status.state_text,"未接続") && !contains(status.state_text,"位置を確定しました"));
        check(!status.placement.last_failure.empty() &&
            std::find(status.placement.last_failure.begin(),status.placement.last_failure.end(),std::string(kLiveEstimatorUnavailableReason))==status.placement.last_failure.end());
        check(contains(status.orientation_line,"B: 向きを測れていません") && contains(status.orientation_line,"A（校正時）: ") && !contains(status.orientation.a_short,"測れていません"));
    }
    paint();
    {
        const auto rect=picture_rect();
        check(rect.width>0 && rect.height>0);
        const auto pink_count=pink(rect);
        check(pink_count+2>=static_cast<unsigned>(rect.height) && pink_count<=static_cast<unsigned>(rect.height));
        check(rect.top>=client.bottom/2+kLowerPictureTop+PreviewLowerShift(client.right)+kLiveRowsHeight);
        check(lit_rows()); // both rows have text
    }
    {
        // Nothing is estimated again by itself: the one estimate of the start was the only job.
        wait_for([&]{return false;},800);
        check(live_runtime->Status().placement.counters.jobs==1);
        std::uint64_t revision{};{std::lock_guard lock(merged.mutex);revision=merged.revision;}
        for(int id=300;id<=303;++id)press(id);
        {
            std::lock_guard lock(merged.mutex);
            check(merged.revision==revision && !merged.auto_requested && !merged.position_refusal.empty());   // the position buttons are refused as before
        }
        press(304);
        {
            std::lock_guard lock(merged.mutex);
            check(merged.revision==revision && !merged.auto_requested && merged.position_refusal.empty());    // the automatic button is taken: one estimate
        }
        check(wait_for([&]{const auto status=live_runtime->Status();return status.placement.counters.jobs==2 && status.placement.activity==LivePlacementActivity::idle;}));
        check(live_runtime->Status().placement.counters.asked==1 && contains(state_text(),"映像からは位置を合わせ直せませんでした"));
        wait_for([&]{return false;},500);
        check(live_runtime->Status().placement.counters.jobs==2);
    }
    check(capture_admitted_soon());
    finish();
    check(live_runtime->WorkersRunning()==0);
    live_runtime.reset();

    // 2. A scripted estimate: the worker (not the loop of C, not this thread) estimates once at the start and bakes, the loop draws with the
    //    new plan, the picture goes on, and nothing follows it; each press of the automatic button is one more estimate; a position that
    //    cannot be drawn and an estimate that decides nothing leave the position as it was, with no retry and no fall back; a shot sets the
    //    position that the live C is drawn with, and nothing is estimated after it.
    start(true,true);
    check(wait_for(picture_ready));
    check(wait_for([&]{const auto plan=drawn_plan();return plan.live && plan.live->baked.pose.tx_mm==pose_a.tx_mm;}));
    {
        const auto plan=drawn_plan();
        check(plan.live && plan.live->baked.pose.rx_deg==pose_a.rx_deg && plan.live->baked.surface.IsZero());
        const auto status=live_runtime->Status();
        check(status.placement.source==LivePlacementSource::auto_start && status.placement.outcome==LivePlacementOutcomeKind::placed &&
            contains(status.state_text,"位置を確定しました（自動・開始時）") && status.rebakes>=1 && !status.bake_failed);
        check(LivePlacementSameMapping(plan.live->baked,status.placement.mapping));   // what C draws is P
        check(!contains(status.orientation.b_short,"測れていません") && contains(status.orientation.b_short,"B: "));
        check(plan.output_width>0 && plan.output_width==plan.mapped->width);
        std::lock_guard lock(script->mutex);
        check(!script->threads.empty());
        bool separate=true;
        for(const auto id:script->threads)separate=separate && id!=std::this_thread::get_id() && id!=merge_worker.get_id();
        check(separate);                      // neither this thread nor the loop of C estimates
        check(script->kinds.front()==LiveJobKind::full);
    }
    {
        // The loop of C keeps drawing, and no follow-up runs: the number of drawn frames grows and the estimator is not asked again.
        const auto before=drawn_frames();
        check(wait_for([&]{return drawn_frames()>before+2;}));
        wait_for([&]{return false;},800);
        check(script->calls==1 && script->wrong_frames==0);
    }
    paint();
    {
        const auto rect=picture_rect();
        const auto pink_count=pink(rect);
        check(rect.width>0 && pink_count+2>=static_cast<unsigned>(rect.height));
        std::lock_guard lock(merged.mutex);
        check(merged.error.empty() && merged.pixels.width==merged.fixed_plan.output_width && merged.pixels.height==merged.fixed_plan.output_height);
    }
    // The button asks for one more estimate; the position moves a long way and is baked (whatever the size of the move).
    script->mode=3;
    press(304);
    check(wait_for([&]{const auto plan=drawn_plan();return plan.live && plan.live->baked.pose.tx_mm==pose_b.tx_mm;}));
    check(script->calls==2 && live_runtime->Status().rebakes>=2 && live_runtime->Status().placement.source==LivePlacementSource::auto_button);
    check(contains(state_text(),"位置を確定しました（自動・ボタン）") && script->kinds.back()==LiveJobKind::full);
    // A position that cannot be drawn: the sentence says so, the position and the plan in force are kept, and the picture goes on.
    script->mode=2;
    press(304);
    check(wait_for([&]{return live_runtime->Status().rebake_failures>=1 && live_runtime->Status().placement.activity==LivePlacementActivity::idle;}));
    {
        const auto status=live_runtime->Status();
        check(contains(status.state_text,"映像からは位置を合わせ直せませんでした") && contains(status.state_text,"描けませんでした") && contains(status.state_text,"いまの位置のまま"));
        check(status.placement.mapping.pose.tx_mm==pose_b.tx_mm && status.placement.source==LivePlacementSource::auto_button);
        const auto plan=drawn_plan();
        check(plan.live && plan.live->baked.pose.tx_mm==pose_b.tx_mm);
        const auto before=drawn_frames();
        check(wait_for([&]{return drawn_frames()>before+2;}));
        paint();
        check(pink(picture_rect())>0);
    }
    // A position that can be drawn again clears the sentence.
    script->mode=0;
    press(304);
    check(wait_for([&]{const auto plan=drawn_plan();return plan.live && plan.live->baked.pose.tx_mm==pose_a.tx_mm && contains(state_text(),"位置を確定しました（自動・ボタン）");}));
    // No estimate can be made: the position stays (there is no holding time and no fall back to the condition's position), the sentence says
    // why, B's direction is still the one of the position, and nothing is asked for again.
    script->mode=1;
    press(304);
    check(wait_for([&]{return contains(state_text(),"映像からは位置を合わせ直せませんでした");}));
    check(contains(state_text(),"いまの位置のまま撮影できます（出どころ: ボタンの自動）"));
    {
        const int calls=script->calls;
        wait_for([&]{return false;},1500);   // longer than the holding time that the shortened design used to have
        check(script->calls==calls);
        const auto plan=drawn_plan();
        check(plan.live && plan.live->baked.pose.tx_mm==pose_a.tx_mm && live_runtime->Status().placement.source==LivePlacementSource::auto_button);
        check(!contains(live_runtime->Status().orientation.b_short,"測れていません"));
    }
    check(capture_admitted_soon());

    // A shot that ended with a JPEG (what AdvanceCapture does, without a camera): the loop is stopped, and the JPEG was made with the position the live
    // C drew, which the shot does not move (#437): P, its source and its serial stay. A result with a position the live C did not draw is refused.
    const m2::RegisteredMapping jpeg_mapping{cr::PoseParameters{0.2,0.05,0.4,3.0,0.5,0.0},m2::SurfacePlane{2.0,0.001,-0.001},std::nullopt};
    const auto shot=[&](m2::RegisteredMapping mapping,m2::GeometryLevel level,const std::string& sha,bool layer_two){
        if(layer_two){m2::ParallaxProfile profile;profile.q_px={0.0,0.4,0.0};profile.row_spacing_px=100;profile.a_px=8;profile.l_px=16;profile.seam_column=1000;mapping.parallax=profile;}
        m2::StillReviewResult review;
        m2::SavedFixedCompositeRegistration record;
        record.condition_sha256=sha;record.registration.level.level=level;record.registration.level.mapping=std::move(mapping);
        if(layer_two)record.registration.parallax.summary.max_shift_px=0.4;   // the largest shift of that layer 2 (the q samples' largest)
        review.fixed_composite_registration=std::move(record);
        return review;
    };
    finish();
    m2::RegisteredMapping kept_mapping;
    {
        const auto status=live_runtime->Status();
        const auto serial=status.placement.serial;
        kept_mapping=status.placement.mapping;
        // A shot of another condition's position is refused, and the live C is as it was.
        ApplyCaptureToLivePlacement(shot(jpeg_mapping,m2::GeometryLevel::g1,std::string(64,'9'),true));
        check(live_runtime->Status().placement.serial==serial && live_runtime->Status().placement.source==LivePlacementSource::auto_button);
        // A shot of this condition at a level whose mapping the live C did not draw (G1) is refused too.
        ApplyCaptureToLivePlacement(shot(jpeg_mapping,m2::GeometryLevel::g1,std::string(64,'1'),true));
        check(live_runtime->Status().placement.serial==serial && LivePlacementSameMapping(live_runtime->Status().placement.mapping,kept_mapping) &&
            !live_runtime->Status().placement.capture);
        // The shot whose estimate on the originals was measured but is beyond the condition's ranges, so that the record has no difference to give: the
        // window hands the flag to the live view through the runtime, and the live row says the same as the record's own sentence (not "自動では測れませんでした").
        {
            auto beyond=shot(kept_mapping,m2::GeometryLevel::confirmed,std::string(64,'1'),false);
            auto& record=*beyond.fixed_composite_registration;
            m2::ConfirmedPosition given;given.mapping=kept_mapping;given.source=m2::ConfirmedPositionSource::auto_button;given.serial=serial;given.condition_sha256=std::string(64,'1');
            record.registration.confirmed_position=given;
            record.registration.confirmed_check=m2::ConfirmedPositionCheck{true,std::nullopt};
            record.registration.registration.has_estimate=true;
            record.registration.registration.state=cr::RegistrationState::out_of_envelope;
            record.registration.registration.exceeded={cr::EnvelopeComponent::position};
            record.raster=a0::m2::render::OutputRaster{a0::m2::render::DocumentRegionUm{0,0,0,0},127,0,0};
            ApplyCaptureToLivePlacement(beyond);
            const auto status_beyond=live_runtime->Status();
            const std::string said_beyond="撮った写真から測った位置は条件の範囲の外で、継ぎ目の差は出していません";
            check(status_beyond.placement.capture && status_beyond.placement.capture->difference_beyond_range && !status_beyond.placement.capture->difference_px &&
                contains(status_beyond.state_text,"ライブで決めていた位置で JPEG を作りました（"+said_beyond+"）。ライブの位置は変えていません") &&
                contains(ConfirmedPositionText(record),said_beyond) && !contains(status_beyond.state_text,"自動では測れませんでした"));
        }
        // The shot of this condition made with P (the level confirmed), with the record's difference at the seam to the estimate on the originals. The two
        // lines that it writes carry the nine numbers in the one form, the source of the position it was given and the record's difference.
        auto made=shot(kept_mapping,m2::GeometryLevel::confirmed,std::string(64,'1'),false);
        {
            auto& record=*made.fixed_composite_registration;
            m2::ConfirmedPosition given;given.mapping=kept_mapping;given.source=m2::ConfirmedPositionSource::auto_button;given.serial=serial;given.condition_sha256=std::string(64,'1');
            record.registration.confirmed_position=given;
            record.registration.confirmed_check=m2::ConfirmedPositionCheck{true,2.75};
            record.raster=a0::m2::render::OutputRaster{a0::m2::render::DocumentRegionUm{0,0,0,0},127,0,0};   // 0.2 mm for a pixel
        }
        std::ostringstream captured;
        auto* const original_buffer=std::cout.rdbuf(captured.rdbuf());
        ApplyCaptureToLivePlacement(made);
        std::cout.rdbuf(original_buffer);
        const auto text=captured.str();
        const std::string layer_two_fields=LivePlacementLayerTwoFields(false,std::nullopt);
        check(contains(text,"C ui_apply_capture source=auto-button level=confirmed "+LivePlacementFields(kept_mapping)+" condition_sha256="+std::string(64,'1')+" "+layer_two_fields+" applied_to_live=1"));
        check(contains(text,"C live_placement_after_capture serial="+std::to_string(serial)+" level=confirmed before_source=auto-button ") &&
            contains(text,layer_two_fields+" seam_difference_px="+LivePlacementNumber(2.75)+" "));
        const auto after=live_runtime->Status();
        check(after.placement.source==LivePlacementSource::auto_button && after.placement.serial==serial && LivePlacementSameMapping(after.placement.mapping,kept_mapping));
        // The number on the screen is the record's, written as the record's own sentence writes it.
        const auto& made_record=*made.fixed_composite_registration;
        const auto seam=ConfirmedSeamDifferenceOf(made_record);
        const auto said=SeamDifferencePhrase(seam.px,seam.pitch_mm,seam.beyond_range,SeamDifferenceSubject::used);
        check(after.placement.capture && after.placement.capture->difference_px==2.75 && contains(said,"最大 2.75 px、約 0.55 mm 違います") &&
            contains(after.state_text,"ライブで決めていた位置で JPEG を作りました（"+said+"）。ライブの位置は変えていません") &&
            contains(ConfirmedPositionText(made_record),said) && !contains(after.state_text,"局所の補正"));
    }
    // The session that follows the shot (what StartPreview does): the position is carried, drawn into the new plan, and no estimate is asked
    // for; the pair stays admitted and the picture goes on.
    start(true,true,false);
    check(live_runtime->Status().placement.source==LivePlacementSource::auto_button && live_runtime->Status().placement.activity==LivePlacementActivity::idle);
    check(wait_for(picture_ready));
    check(wait_for([&]{const auto plan=drawn_plan();return plan.live && LivePlacementSameMapping(plan.live->baked,kept_mapping);}));
    wait_for([&]{return false;},800);
    const auto jobs_after_shot=live_runtime->Status().placement.counters.jobs;   // the counters are carried with the machine: they only grow when a job begins
    check(script->calls==0 && contains(state_text(),"ライブで決めていた位置で JPEG を作りました"));
    paint();
    check(pink(picture_rect())>0);
    // The button after a shot is one estimate, and it replaces the position that the shot kept.
    script->mode=3;
    press(304);
    check(wait_for([&]{const auto plan=drawn_plan();return plan.live && plan.live->baked.pose.tx_mm==pose_b.tx_mm;}));
    check(script->calls==1 && live_runtime->Status().placement.source==LivePlacementSource::auto_button && !live_runtime->Status().placement.capture &&
        live_runtime->Status().placement.counters.jobs==jobs_after_shot+1);
    check(capture_admitted_soon());   // (it stops the loop: finish() below brings it back)
    // Live restarted by hand (the same condition, no shot): the position stays, and nothing is estimated.
    finish();
    start(true,true,false);
    check(live_runtime->Status().placement.source==LivePlacementSource::auto_button && live_runtime->Status().placement.activity==LivePlacementActivity::idle);
    check(wait_for(picture_ready));
    check(wait_for([&]{const auto plan=drawn_plan();return plan.live && plan.live->baked.pose.tx_mm==pose_b.tx_mm;}));
    wait_for([&]{return false;},800);
    check(script->calls==0);
    // A condition that is not the one before: the condition's position, and one estimate.
    finish();
    start(true,true,false,std::string(64,'2'));
    check(live_runtime->Status().placement.source==LivePlacementSource::fixed_condition && live_runtime->Status().placement.activity==LivePlacementActivity::requested);
    check(wait_for(picture_ready));
    check(wait_for([&]{const auto plan=drawn_plan();return plan.live && plan.live->baked.pose.tx_mm==pose_a.tx_mm;}));
    check(script->calls==1 && script->kinds.front()==LiveJobKind::full && live_runtime->Status().placement.source==LivePlacementSource::auto_start);
    finish();
    check(live_runtime->WorkersRunning()==0);
    {
        // After the loop has ended nobody estimates any more.
        const int calls=script->calls;
        std::this_thread::sleep_for(300ms);
        check(script->calls==calls);
    }
    live_runtime.reset();

    // 2b. A position corrected from the photos, through the window's own order after a shot (#437): the result goes to AdvanceCapture, which gives it to
    //     the runtime of the session of the shot (ApplyOrEndCapture) and starts the next session at once (here the start is the smoke's: PrepareLiveRuntime
    //     and the loop of C, as StartPreview does). Not a runtime that is handed the result and run by hand: the order of the window is what is held.
    //     The frames are stale while the session is started, so that nothing is baked before the checks of "before the bake" (the loop of C publishes no
    //     base plan for a stale pair, and the worker bakes nothing without one); the frames are made fresh after them.
    //     (a) the session after the shot draws it: P is the corrected mapping to the bit, after-capture, the next serial; no estimate; one line of P;
    //     (b) a second session of the same condition begins before it is drawn: it is dropped and said, and a pair capture is admitted with P;
    //     (c) the window is closing: nothing is started again and nothing is baked.
    {
        const std::string corrected_sha(64,'1');
        const m2::RegisteredMapping corrected{cr::PoseParameters{0.25,-0.15,0.45,2.5,-0.5,0.0},{},std::nullopt};   // not P, no layer 2, can be drawn
        const auto same_bits=[](const m2::RegisteredMapping& a,const m2::RegisteredMapping& b){
            const double x[9]{a.pose.rx_deg,a.pose.ry_deg,a.pose.rz_deg,a.pose.tx_mm,a.pose.ty_mm,a.pose.tz_percent,a.surface.h0_mm,a.surface.slope_x,a.surface.slope_y};
            const double y[9]{b.pose.rx_deg,b.pose.ry_deg,b.pose.rz_deg,b.pose.tx_mm,b.pose.ty_mm,b.pose.tz_percent,b.surface.h0_mm,b.surface.slope_x,b.surface.slope_y};
            return std::memcmp(x,y,sizeof x)==0;
        };
        // The log, read from std::cout: every line goes through Log under output_mutex, so the buffer is swapped under the same lock. The buffer is
        // put back, and what it took (the lines of a failed check among them) written to the real output, when the capture ends, also when an
        // exception leaves this block.
        struct LogCapture {
            std::ostringstream buffer;std::streambuf* original=nullptr;
            void Begin(){std::lock_guard lock(output_mutex);if(original)return;buffer.str(std::string());original=std::cout.rdbuf(buffer.rdbuf());}
            void End(){std::lock_guard lock(output_mutex);if(!original)return;std::cout.rdbuf(original);original=nullptr;std::cout<<buffer.str();std::cout.flush();}
            std::string Text(){std::lock_guard lock(output_mutex);return buffer.str();}
            LogCapture()=default;
            LogCapture(const LogCapture&)=delete;
            LogCapture& operator=(const LogCapture&)=delete;
            ~LogCapture(){End();}
        };
        LogCapture log_capture;
        const auto log_begin=[&]{log_capture.Begin();};
        const auto log_end=[&]{log_capture.End();};
        const auto log_text=[&]{return log_capture.Text();};
        const auto log_count=[&](const std::string& part){const auto text=log_text();std::size_t n=0;for(auto at=text.find(part);at!=std::string::npos;at=text.find(part,at+1))++n;return n;};
        const auto stale=[&]{for(const auto& camera:cameras){std::lock_guard lock(camera->mutex);camera->last=Clock::now()-std::chrono::seconds(30);}};
        const bool joined_before=preview_joined;const auto saved_before=captures_saved;const auto reviews_before=pair_reviews;
        const auto review_path_before=review_path;const bool review_visible_before=review_visible,review_calibrated_before=review_calibrated;
        // P placed by the start estimate and drawn, a pair capture admitted with it, and Live stopped: what the window has when the shot is taken.
        struct Shot {LivePlacementView placed;std::shared_ptr<const FixedPreviewPlan> drawn;std::optional<m2::ConfirmedPosition> given;};
        const auto shoot=[&]{
            Shot s;
            start(true,true);
            check(wait_for(picture_ready));
            check(wait_for([&]{return live_runtime->Status().placement.source==LivePlacementSource::auto_start && live_runtime->DrawnWithPlacement(DrawnPlanSnapshot());}));
            s.placed=live_runtime->Status().placement;s.drawn=DrawnPlanSnapshot();
            check(BeginLiveCapture(s.drawn) && live_capture_held && pending_confirmed && pending_confirmed->serial==s.placed.serial);
            s.given=pending_confirmed;
            finish();
            return s;
        };
        // What AdvanceCapture is given: the pair was saved and its JPEG was remade with `corrected` (the level photo-corrected), from the position given.
        const auto result_of=[&](const Shot& s){
            CaptureUiOutcome outcome;outcome.capture.success=true;outcome.capture.closed=true;outcome.capture.path=L"corrected.jpg";
            outcome.pair_originals_published=true;
            m2::StillReviewResult review;review.jpeg=L"corrected.jpg";
            m2::SavedFixedCompositeRegistration record;
            record.condition_sha256=corrected_sha;record.registration.level.level=m2::GeometryLevel::photo_corrected;record.registration.level.mapping=corrected;
            record.registration.confirmed_position=s.given;record.registration.confirmed_check=m2::ConfirmedPositionCheck{true,std::nullopt};
            record.raster=a0::m2::render::OutputRaster{a0::m2::render::DocumentRegionUm{0,0,0,0},127,0,0};
            review.fixed_composite_registration=std::move(record);
            outcome.review=std::move(review);
            return outcome;
        };
        const auto take=[&](CaptureUiOutcome outcome){
            std::promise<CaptureUiOutcome> done;capture_future=done.get_future();done.set_value(std::move(outcome));
            preview_joined=true;   // the Lives are stopped and joined (the stop's own step of AdvanceCapture is not taken)
            AdvanceCapture(nullptr);
        };
        struct BeforeRestart {bool seen{false},waits{false},same_bits{false},kept{false};};
        BeforeRestart before_restart;
        unsigned restarts{};
        Shot shot_now;
        // The start of the next session: what the runtime of the shot holds right after ApplyOrEndCapture, then the session (with stale frames).
        preview_restart_override=[&]{
            ++restarts;
            if(live_runtime){
                const auto now=live_runtime->Status().placement;
                before_restart.seen=true;
                before_restart.waits=now.photo_corrected_wanted.has_value();
                before_restart.same_bits=now.photo_corrected_wanted && same_bits(*now.photo_corrected_wanted,corrected);
                before_restart.kept=now.serial==shot_now.placed.serial && same_bits(now.mapping,shot_now.placed.mapping) && now.source==LivePlacementSource::auto_start;
            }
            stale();
            start(true,true,false);
        };

        // (a)
        shot_now=shoot();
        log_begin();
        take(result_of(shot_now));
        const auto s=shot_now.placed.serial;
        // 1. before the restart: the corrected position waits, P and its serial are as they were, and the window's line says it was applied.
        check(restarts==1 && before_restart.seen && before_restart.waits && before_restart.same_bits && before_restart.kept);
        check(log_count("C ui_apply_capture source=auto-start level=photo-corrected "+LivePlacementFields(corrected)+" condition_sha256="+corrected_sha+" "+
            LivePlacementLayerTwoFields(false,std::nullopt)+" applied_to_live=1 quality_accepted=0")==1 && !live_capture_held && !pending_confirmed);
        // 2. after the restart, before the bake: the new session holds it waiting, and a pair capture against the picture drawn with P is refused, with its sentence.
        {
            const auto waiting=live_runtime->Status().placement;
            check(waiting.photo_corrected_wanted && same_bits(*waiting.photo_corrected_wanted,corrected) && waiting.serial==s && !live_runtime->CurrentPlan());
            check(live_runtime->DrawnWithPlacement(shot_now.drawn));   // the picture before the shot is drawn with P: the refusal is the corrected position's
            check(!BeginLiveCapture(shot_now.drawn) && capture_status==WidenUtf8(LiveCaptureRefusalText(LiveCaptureAdmission::not_drawn,false)) && !pending_confirmed && !live_capture_held);
            check(log_count("C live_capture_request admission=not-drawn")==1);
            // The button "自動調整" while it waits, through the window's own function: refused with its sentence (which goes once the screen is drawn
            // with the position in force), one line, and what waits is not changed (no estimate is asked for).
            const auto wanted_serial=live_runtime->PlacementMachine().WantedSerial();
            const auto asked_before=waiting.counters.asked;
            check(AskLiveEstimate(DrawnPlanSnapshot()) && live_notice==LiveEstimateRefusedByPhotoCorrectionText() && live_hand.notice_until_drawn);
            check(log_count("C ui_live_estimate_requested=1 result=photo-correction-drawing quality_accepted=0")==1);
            {
                const auto still=live_runtime->Status().placement;
                check(still.photo_corrected_wanted && same_bits(*still.photo_corrected_wanted,corrected) && live_runtime->PlacementMachine().WantedSerial()==wanted_serial);
                check(still.activity==LivePlacementActivity::idle && still.counters.asked==asked_before && still.serial==s && script->calls==0);
            }
            check(contains(state_text(),LivePhotoCorrectionWaitingText()) && !contains(state_text(),"ライブの位置は変えていません"));
        }
        // 3. and 4. the bake: the table drawn is the corrected mapping to the bit, and so is P, after-capture, with the next serial.
        check(wait_for([&]{const auto drawn=DrawnPlanSnapshot();return drawn && drawn->live && same_bits(drawn->live->baked,corrected);}));
        {
            const auto drawn=DrawnPlanSnapshot();
            check(drawn && drawn->live && same_bits(drawn->live->baked,corrected));
            const auto now=live_runtime->Status().placement;
            check(same_bits(now.mapping,corrected) && now.source==LivePlacementSource::after_capture && now.serial==s+1 && !now.photo_corrected_not_drawn && !now.photo_corrected_wanted);
            // 5. the next pair capture is given it
            check(BeginLiveCapture(drawn) && pending_confirmed && same_bits(pending_confirmed->mapping,corrected) && pending_confirmed->serial==s+1 &&
                pending_confirmed->source==m2::ConfirmedPositionSource::after_capture);
            EndLiveCaptureHold();
        }
        // 6. no estimate (the session asked for none), and 7. one line of P, whose position fields are the record's in the same form.
        check(script->calls==0 && log_count("C live_registration_session reason=resumed live_enabled=1 estimate_asked=0 ")==1);
        check(log_count("C live_placement serial="+std::to_string(s+1)+" source=after-capture "+LivePlacementFields(corrected)+" condition_sha256="+corrected_sha+" drawn=1")==1 &&
            log_count("C live_placement serial=")==1 && log_count("C live_photo_correction_dropped")==0);
        check(log_count("C live_photo_correction taken=1 answer=accepted given_serial="+std::to_string(s)+" "+LivePlacementFields(corrected)+" ")==1);
        log_end();
        finish();
        live_runtime.reset();

        // (b) 8. a second session of the same condition before the bake: dropped and said; the next pair capture is admitted with P.
        before_restart={};restarts=0;
        shot_now=shoot();
        log_begin();
        take(result_of(shot_now));
        check(restarts==1 && before_restart.waits && live_runtime->Status().placement.photo_corrected_wanted.has_value());
        finish();
        preview_restart_override();   // Live started again (the session button, a settings write) before anything was drawn
        {
            const auto now=live_runtime->Status().placement;
            check(restarts==2 && !now.photo_corrected_wanted && now.photo_corrected_not_drawn && now.serial==shot_now.placed.serial && same_bits(now.mapping,shot_now.placed.mapping));
            check(log_count("C live_photo_correction_dropped reason=session-again ")==1 && contains(state_text(),LivePhotoCorrectionNotDrawnText()));
        }
        check(wait_for([&]{return live_runtime->DrawnWithPlacement(DrawnPlanSnapshot());}));
        check(BeginLiveCapture(DrawnPlanSnapshot()) && pending_confirmed && same_bits(pending_confirmed->mapping,shot_now.placed.mapping) && pending_confirmed->serial==shot_now.placed.serial);
        EndLiveCaptureHold();
        log_end();
        finish();
        live_runtime.reset();

        // (c) 9. the window is closing: AdvanceCapture returns without waiting for it; nothing is started again and nothing is baked.
        before_restart={};restarts=0;
        shot_now=shoot();
        const auto runtime_of_shot=live_runtime;
        closing=true;
        take(result_of(shot_now));
        closing=false;
        check(restarts==0 && live_runtime==runtime_of_shot && live_runtime->Status().placement.photo_corrected_wanted.has_value() && live_runtime->WorkersRunning()==0);
        check(live_runtime->Status().placement.serial==shot_now.placed.serial && !live_capture_held);

        preview_restart_override=nullptr;
        live_runtime.reset();live_placement_carry={};
        preview_joined=joined_before;captures_saved=saved_before;pair_reviews=reviews_before;
        review_path=review_path_before;review_visible=review_visible_before;review_calibrated=review_calibrated_before;capture_status.clear();
        refresh();
    }

    // 3. The estimate of a session: the first session asks for one, a session after it with nothing run asks for the same one, a condition that
    //    was read again asks for another, and a condition without registration.live asks for none.
    live_placement_carry={};
    fixed_source={};fixed_source.loaded_v3=condition(true,std::string(64,'1'));
    // The caption of a condition v3 names its revision (#432); the smoke's revision is 1.
    check(PreviewWindowTitle(fixed_source)==PreviewTitleFrame(L"校正あり・改訂 1") && PreviewTitleMarksMatch(PreviewWindowTitle(fixed_source)) && std::wstring(PairButtonLabel(fixed_source))==L"両台撮影 → 合成を保存");
    const auto asked=[&]{return live_runtime?live_runtime->PlacementMachine().View().ask:std::optional<LiveEstimateAsk>{};};
    PrepareLiveRuntime();
    check(live_runtime && asked()==LiveEstimateAsk::start);
    PrepareLiveRuntime();
    check(live_runtime && asked()==LiveEstimateAsk::start);
    fixed_source.loaded_v3=condition(true,std::string(64,'2'));
    PrepareLiveRuntime();
    check(live_runtime && asked()==LiveEstimateAsk::condition_changed);
    PrepareLiveRuntime();
    check(live_runtime && asked()==LiveEstimateAsk::condition_changed);
    fixed_source.loaded_v3=condition(false,std::string(64,'3'));
    PrepareLiveRuntime();
    check(live_runtime && !asked() && live_runtime->PlacementMachine().View().activity==LivePlacementActivity::idle);
    live_placement_carry={};live_runtime.reset();

    // 4. A condition without registration.live: nothing is estimated, the rows say so, the button is refused like every position request, the
    //    pair capture stays admitted; a shot keeps the position that C is drawn with.
    start(false,true);
    check(live_runtime!=nullptr && !live_runtime->Enabled());
    check(wait_for(picture_ready));
    std::this_thread::sleep_for(300ms);
    paint();
    {
        const auto status=live_runtime->Status();
        check(!status.live_enabled && contains(status.state_text,"無効") && contains(status.orientation.b_short,"測れていません") && contains(status.orientation.a_short,"A（校正時）: "));
        check(script->calls==0 && live_runtime->CurrentPlan()==nullptr);
        check(lit_rows());
        check(pink(picture_rect())>0);
    }
    {
        std::uint64_t revision{};{std::lock_guard lock(merged.mutex);revision=merged.revision;}
        press(304);
        {std::lock_guard lock(merged.mutex);check(merged.revision==revision && !merged.auto_requested && !merged.position_refusal.empty());}
        check(live_runtime->Status().placement.counters.jobs==0 && script->calls==0);
    }
    {
        // A shot keeps the condition's position that C is drawn with (#437): a result at another level is refused, the one made with it is said.
        const auto before=live_runtime->Status().placement;
        ApplyCaptureToLivePlacement(shot(jpeg_mapping,m2::GeometryLevel::g2,std::string(64,'1'),false));
        check(live_runtime->Status().placement.serial==before.serial && !live_runtime->Status().placement.capture);
        ApplyCaptureToLivePlacement(shot(before.mapping,m2::GeometryLevel::g4,std::string(64,'1'),false));
        const auto after=live_runtime->Status();
        check(after.placement.serial==before.serial && after.placement.source==LivePlacementSource::fixed_condition && LivePlacementSameMapping(after.placement.mapping,before.mapping));
        check(script->calls==0 && contains(after.state_text,"ライブで見ていた条件の位置で JPEG を作りました（自動では測れませんでした）。ライブの位置は変えていません") &&
            !contains(after.state_text,"局所の補正"));
    }
    check(capture_admitted_soon());
    finish();
    live_runtime.reset();

    // 6. Hand steps (#437 stage 2), through the real window procedure and the real checks of a condition (the cover check of a capture).
    //    6a. The direction of each arrow, on a drawing: a frame of B with a bar (or a blob to the right of the axis) is drawn by the plan before and
    //        after the presses, and the bar moves the way the button says, by about the size of the step (the arrows' signs are held to this).
    //    6b. The step switch changes the counts of the next press. The state row says what was entered and how to go back.
    //    6c. One check at a time on a thread of its own: a burst of presses costs the window nothing, its sum is checked once more, and every step
    //        that was pressed is in the sum. A refused check takes the waiting presses with it. A capture that is asked for while a check runs
    //        does not wait for it and drops what waits. A Live stop and restart in the middle of a check waits for it (and checks never overlap).
    //    6d. A pair capture while the screen is not drawn with P is refused with its sentence and starts nothing; once drawn, it is given P.
    const auto click_hand=[&](int index){SendMessageW(window,WM_COMMAND,MAKEWPARAM(kHandButtonFirstId+index,BN_CLICKED),reinterpret_cast<LPARAM>(hand_buttons[index]));};
    const auto hand_settled=[&]{
        AdvanceLiveHand();
        if(LiveHandBusy() || !live_runtime)return false;
        const auto status=live_runtime->Status();const auto drawn=DrawnPlanSnapshot();
        return !status.placement.hand_wanted && drawn && drawn->live && LivePlacementSameMapping(drawn->live->baked,status.placement.mapping);
    };
    const auto marked_frame=[&](int kind){
        Pixels p=frame(100,100,100);
        // A rig mounted turned by 180 degrees sees the same spot of the paper at the turned place of its frame.
        const bool turned=mount_orientation==m2::MountOrientation::rotated_180;
        const auto put=[&](int x0,int x1,int y0,int y1){
            if(turned){const int ax=x0,ay=y0;x0=400-x1;x1=400-ax;y0=267-y1;y1=267-ay;}
            for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x){auto* px=&p.bytes[(static_cast<size_t>(y)*p.width+x)*4];px[0]=px[1]=px[2]=255;}};
        // C shows only a small part of B's frame (about columns 190 to 221 right of the seam, rows 118 to 148 for this rig), so the marks stand there.
        if(kind==0)put(203,209,0,267);          // a vertical bar: along the seam's baseline
        else if(kind==1)put(0,400,125,137);     // a horizontal bar: across it
        else put(212,220,129,137);              // a blob to the right of the optical axis (B's centre is (200, 133))
        return p;
    };
    // The weighted centre of what is brighter than the grey of the frames, in the pixels of the drawn picture of C.
    const auto light_centre=[](const render::BgrImage& image){
        double sx=0,sy=0,sw=0;
        for(unsigned y=0;y<image.height;++y)for(unsigned x=0;x<image.width;++x){
            const auto* px=&image.bgr[(static_cast<size_t>(y)*image.width+x)*3];
            const double w=std::max(0.0,(px[0]+px[1]+px[2])/3.0-110.0);sx+=w*x;sy+=w*y;sw+=w;}
        return std::array<double,3>{sw>0?sx/sw:0,sw>0?sy/sw:0,sw};
    };
    struct Seen {bool ok{false};double dx{},dy{},live_pixel_in_output{};};
    // `presses` presses of the button of `index` on a drawing made with the frame `kind`; the picture is drawn from the plans in force.
    const auto drawn_shift=[&](int kind,int index,int presses){
        Seen seen;
        cameras[1]->pixels=marked_frame(kind);
        start(false,true);
        bool ok=live_runtime!=nullptr && wait_for(picture_ready) && wait_for(hand_settled);
        if(ok){
            const auto before=DrawnPlanSnapshot();
            auto a=SmallBgr(cameras[0]->pixels),b=SmallBgr(cameras[1]->pixels);
            m2::OrientRenderInput(a,mount_orientation);m2::OrientRenderInput(b,mount_orientation);   // as the loop of C turns them
            const auto c0=light_centre(RenderFixedPreview(*before,a,b).image);
            for(int i=0;i<presses && ok;++i){click_hand(index);ok=wait_for(hand_settled);}
            const auto after=DrawnPlanSnapshot();
            ok=ok && after && after->live && c0[2]>0;
            if(ok){
                const auto c1=light_centre(RenderFixedPreview(*after,a,b).image);
                seen.dx=c1[0]-c0[0];seen.dy=c1[1]-c0[1];seen.live_pixel_in_output=LivePixelInOutputPx(before);
            }
        }
        seen.ok=ok;
        finish();live_runtime.reset();
        cameras[1]->pixels=frame(200,200,200);
        return seen;
    };
    // The same six on a rig mounted turned by 180 degrees (the condition and the cameras are made for that mounting): the arrows say where B's picture
    // moves on the screen, whatever the mounting.
    for(const auto mount:{m2::MountOrientation::normal,m2::MountOrientation::rotated_180}){
        mount_orientation=mount;
        constexpr int presses=4;   // 4 x 12 px = 48 px of the JPEG; the turns are 9 x 0.2 degrees (the envelope allows 2 degrees)
        const auto along=drawn_shift(0,kPreviewHandRight,presses);
        const auto left=drawn_shift(0,kPreviewHandLeft,presses);
        const auto down=drawn_shift(1,kPreviewHandDown,presses);
        const auto up=drawn_shift(1,kPreviewHandUp,presses);
        const auto clockwise=drawn_shift(2,kPreviewHandClockwise,9);
        const auto counter=drawn_shift(2,kPreviewHandCounterClockwise,9);
        check(along.ok && left.ok && down.ok && up.ok && clockwise.ok && counter.ok);
        const double expected=along.live_pixel_in_output>0?presses*12.0/along.live_pixel_in_output:0;
        std::ostringstream shifts;shifts.imbue(std::locale::classic());
        shifts<<"C hand_arrows_drawn mount="<<m2::MountOrientationName(mount)<<" expected_px="<<expected<<" right="<<along.dx<<","<<along.dy<<" left="<<left.dx<<","<<left.dy<<" down="<<down.dx<<","<<down.dy
            <<" up="<<up.dx<<","<<up.dy<<" clockwise="<<clockwise.dx<<","<<clockwise.dy<<" counter_clockwise="<<counter.dx<<","<<counter.dy;
        Log(shifts.str());
        // B's picture moves the way the arrow points: right and left along the seam's baseline, down and up across it (in the picture of C)
        check(expected>0.3 && along.dx>0.5*expected && along.dx<1.6*expected && std::abs(along.dy)<0.3*along.dx);
        check(left.dx<-0.5*expected && left.dx>-1.6*expected && std::abs(left.dy)<0.3*std::abs(left.dx));
        check(down.dy>0.5*expected && down.dy<1.6*expected && std::abs(down.dx)<0.3*down.dy);
        check(up.dy<-0.5*expected && up.dy>-1.6*expected && std::abs(up.dx)<0.3*std::abs(up.dy));
        // about the axis: a blob to the right of it goes down for clockwise and up for counter-clockwise (1.8 degrees at about 18 px from the axis is about 0.6 px of the frame)
        check(clockwise.dy>0.25 && clockwise.dy<4 && counter.dy<-0.25 && counter.dy>-4 && std::abs(clockwise.dy+counter.dy)<0.35*clockwise.dy);
    }
    mount_orientation=m2::MountOrientation::normal;
    // 6b. The window with a registered C: the step switch, the sentence of what was entered, the way back, the checks that it makes.
    cameras[1]->pixels=frame(200,200,200);
    start(false,true);
    check(wait_for(picture_ready) && wait_for(hand_settled));
    {
        check(HandControlsInLayout() && live_runtime->Status().placement.source==LivePlacementSource::fixed_condition);
        check(hand_step==LiveHandStepSize::coarse && std::wstring(HandStepLabel(hand_step))==L"刻み: 粗い（12 px・0.2°）");
        click_hand(kPreviewHandStep);
        check(hand_step==LiveHandStepSize::fine && GetWindowTextLength(hand_buttons[kPreviewHandStep])>0);
        std::wstring label(64,L'\0');label.resize(GetWindowTextW(hand_buttons[kPreviewHandStep],label.data(),64));
        check(label==HandStepLabel(LiveHandStepSize::fine));
        const auto serial=live_runtime->Status().placement.serial;
        const auto single_began=Clock::now();
        click_hand(kPreviewHandRight);
        check(wait_for(hand_settled));
        Log("C hand_press_to_drawn_ms="+std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-single_began).count())+" check=real size=smoke-raster");
        auto status=live_runtime->Status();
        check(status.placement.source==LivePlacementSource::manual && status.placement.hand_entered && *status.placement.hand_entered==LiveHandCountsOf(LiveHandButton::right,true) &&
            status.placement.serial==serial+1 && status.placement.base_source==LivePlacementSource::fixed_condition);
        check(contains(status.state_text,"手で直しました（Bの絵の動きの合計: 左右 右へ 4 px・上下 0 px・回り 0°。px は撮影の JPEG の画素です）。この位置で撮影します"));
        paint();
        check(lit_rows());
        {std::lock_guard lock(merged.mutex);
            const auto texts=CurrentLiveRowsTexts(merged.drawn_plan);
            check(texts.state.find(L"ライブの 1 画素は撮影の約")!=std::wstring::npos && texts.state.find(L"拡大確認・再Merge")!=std::wstring::npos);}
        // the same amount the other way comes back to exactly 0: the position is what it was before, the hand mark is gone, and it says so
        click_hand(kPreviewHandLeft);
        check(wait_for(hand_settled));
        status=live_runtime->Status();
        check(status.placement.source==LivePlacementSource::fixed_condition && !status.placement.hand_entered && !status.placement.base_source && status.placement.hand_returned &&
            contains(status.state_text,"手で動かした量が 0 に戻ったので、手で直す前の位置に戻しました") && !contains(status.state_text,"撮影の後の自動調整"));
        // the switch goes on to the smallest step: one press is 1 px, and the press back comes to exactly 0 as well
        click_hand(kPreviewHandStep);
        label.assign(64,L'\0');label.resize(GetWindowTextW(hand_buttons[kPreviewHandStep],label.data(),64));
        check(hand_step==LiveHandStepSize::pixel && label==L"刻み: 最小（1 px・0.05°）");
        click_hand(kPreviewHandRight);
        check(wait_for(hand_settled));
        status=live_runtime->Status();
        check(status.placement.hand_entered && *status.placement.hand_entered==LiveHandCountsOf(LiveHandButton::right,LiveHandStepSize::pixel) &&
            contains(status.state_text,"左右 右へ 1 px・上下 0 px・回り 0°"));
        click_hand(kPreviewHandLeft);
        check(wait_for(hand_settled));
        status=live_runtime->Status();
        check(status.placement.source==LivePlacementSource::fixed_condition && !status.placement.hand_entered && status.placement.hand_returned);
        // a step that the cover check refuses (a very long way) is refused with its sentence and the position stays: the amount is added until the real check says no
        click_hand(kPreviewHandStep);   // the switch comes round to the coarse step
        check(hand_step==LiveHandStepSize::coarse);
        int accepted_presses=0;
        for(int i=0;i<40;++i){
            const auto before=live_runtime->Status().placement.serial;
            click_hand(kPreviewHandRight);
            if(!wait_for(hand_settled))break;
            if(live_runtime->Status().placement.serial==before)break;
            ++accepted_presses;
        }
        // the sentence is what the check said (the envelope or the cover), the position was not rounded to an edge, and nothing is still checked
        check(!LiveHandBusy() && accepted_presses>0 && accepted_presses<40 && !live_notice.empty() && live_notice.find("位置は変えていません")!=std::string::npos &&
            (live_notice.find("範囲の端です")!=std::string::npos || live_notice.find("継ぎ目が重なりの外")!=std::string::npos || live_notice.find("合成の端に、どちらのカメラにも写っていない所が出る")!=std::string::npos));
        Log("C hand_steps_until_refused accepted_presses="+std::to_string(accepted_presses)+" notice="+live_notice);
        check(live_runtime->Status().placement.hand_entered && live_runtime->Status().placement.hand_entered->seam_dx==accepted_presses*LiveHandCountsOf(LiveHandButton::right,false).seam_dx);
        // "自動に戻す" (#437): the position goes back to the one before the hand steps, to the bit, with its source and no hand mark; the answer is said. Pressed
        // again with nothing entered by hand, it is refused and says so.
        {
            const auto nine_numbers=[](const m2::RegisteredMapping& m){return std::array<double,9>{m.pose.rx_deg,m.pose.ry_deg,m.pose.rz_deg,m.pose.tx_mm,m.pose.ty_mm,m.pose.tz_percent,
                m.surface.h0_mm,m.surface.slope_x,m.surface.slope_y};};
            const auto before_hand=status.placement;   // the position before these hand steps (the sum came back to 0 above)
            const auto manual_serial=live_runtime->Status().placement.serial;
            std::wstring return_label(64,L'\0');return_label.resize(GetWindowTextW(hand_buttons[kPreviewHandReturnToAutomatic],return_label.data(),64));
            check(return_label==HandReturnLabel() && reinterpret_cast<INT_PTR>(GetMenu(hand_buttons[kPreviewHandReturnToAutomatic]))==kHandReturnButtonId);
            LiveHandResult accepted;accepted.outcome=LiveHandOutcome::accepted;
            click_hand(kPreviewHandReturnToAutomatic);
            check(live_notice==LiveReturnToAutomaticText(accepted));
            check(wait_for(hand_settled));
            const auto back=live_runtime->Status().placement;
            const auto a=nine_numbers(back.mapping),b=nine_numbers(before_hand.mapping);
            check(std::memcmp(a.data(),b.data(),sizeof(double)*9)==0 && back.source==before_hand.source && !back.hand_entered && back.hand_returned && back.serial==manual_serial+1);
            check(contains(live_runtime->Status().state_text,"手で動かした量が 0 に戻ったので、手で直す前の位置に戻しました"));
            LiveHandResult zero;zero.outcome=LiveHandOutcome::refused_zero;
            click_hand(kPreviewHandReturnToAutomatic);
            check(live_notice==LiveReturnToAutomaticText(zero) && live_runtime->Status().placement.serial==back.serial);
        }
        SetLiveNotice({});
    }
    check(hand_checks_peak==1);
    finish();
    live_runtime.reset();

    // 6c. One check at a time. The check is slowed (a full-size position takes a moment) around the real one.
    {
        const auto real=MakeWindowHandChecker(condition(false,std::string(64,'1')));
        const auto slow=[real](int milliseconds){return LiveHandChecker([real,milliseconds](const m2::RegisteredMapping& base,const m2::HandCounts& total){
            std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));return real(base,total);});};
        const auto reset_counters=[&]{hand_checks_running=0;hand_checks_peak=0;hand_checks_total=0;};
        // A check held until the test lets it go (`open`): what the window does while a check runs is seen in its state, not in a time.
        std::atomic<bool> open{false};
        const auto held=[real,&open]{return LiveHandChecker([real,&open](const m2::RegisteredMapping& base,const m2::HandCounts& total){
            while(!open.load())std::this_thread::sleep_for(2ms);return real(base,total);});};
        // A burst: five presses while the first is checked. The window thread is not held, the state row says what is going on, and in the end the
        // position is the sum of all five presses, from one more check.
        open=false;live_hand_check_override=held();
        start(false,true);
        check(wait_for(picture_ready) && wait_for(hand_settled));
        reset_counters();
        const auto serial=live_runtime->Status().placement.serial;
        const auto began=Clock::now();
        for(int i=0;i<5;++i)click_hand(kPreviewHandRight);
        // the window thread did not wait for the check: the first check is held, and the four other presses wait for it
        for(int i=0;i<1000 && hand_checks_running==0;++i)std::this_thread::sleep_for(2ms);
        check(hand_checks_running==1 && hand_checks_total==1);
        check(LiveHandBusy() && hand_queued_presses==4);
        {std::lock_guard lock(merged.mutex);
            const auto texts=CurrentLiveRowsTexts(merged.drawn_plan);
            check(texts.state.find(L"押したことを受け付けました。位置を確かめています…（続けて押した 4 回分は、確かめが終わってからまとめて入れます）")!=std::wstring::npos);}
        paint();
        check(lit_rows());
        open=true;
        check(wait_for(hand_settled,20000));
        Log("C hand_burst_to_drawn_ms="+std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-began).count())+" presses=5 check=held checks="+std::to_string(hand_checks_total.load()));
        {
            const auto status=live_runtime->Status();
            m2::HandCounts sum{};for(int i=0;i<5;++i)sum=m2::AddHandCounts(sum,LiveHandCountsOf(LiveHandButton::right,false));
            check(hand_checks_peak==1 && hand_checks_total==2);   // the first press, and the other four together
            check(status.placement.source==LivePlacementSource::manual && status.placement.hand_entered && *status.placement.hand_entered==sum);
            check(status.placement.serial==serial+2 && hand_queued_presses==0 && hand_queued.IsZero() && live_notice.empty());
            // the position is the one that the sum gives from the position before (solved once: the same as one press of the sum)
            const auto direct=real(status.placement.hand_base?*status.placement.hand_base:status.placement.mapping,sum);
            check(direct.status==LiveHandCheck::Status::accepted && LivePlacementSameMapping(direct.mapping,status.placement.mapping));
        }
        finish();live_runtime.reset();

        // A check that refuses takes the presses that waited with it, and says so; the position stays.
        live_hand_check_override=[](const m2::RegisteredMapping&,const m2::HandCounts&){
            std::this_thread::sleep_for(300ms);LiveHandCheck check;check.status=LiveHandCheck::Status::refused_cover;check.seam_covered=false;return check;};
        start(false,true);
        check(wait_for(picture_ready) && wait_for(hand_settled));
        reset_counters();
        {
            const auto before=live_runtime->Status().placement;
            for(int i=0;i<3;++i)click_hand(kPreviewHandDown);
            check(wait_for(hand_settled,20000));
            const auto after=live_runtime->Status().placement;
            check(hand_checks_total==1 && hand_checks_peak==1);
            check(after.source==LivePlacementSource::fixed_condition && !after.hand_entered && after.serial==before.serial && LivePlacementSameMapping(after.mapping,before.mapping));
            check(live_notice.find("この位置では継ぎ目が重なりの外に出るため、動かせません。位置は変えていません。続けて押した 2 回分も反映していません")!=std::string::npos);
            check(hand_queued_presses==0 && hand_queued.IsZero());
        }
        finish();live_runtime.reset();

        // A capture asked for in the middle of a check does not wait for it: the position that is drawn is taken, what waits is dropped, and the
        // result of the check does not change the position (the machine refuses it).
        open=false;live_hand_check_override=held();
        start(false,true);
        check(wait_for(picture_ready) && wait_for(hand_settled));
        reset_counters();
        {
            const auto before=live_runtime->Status().placement;
            click_hand(kPreviewHandRight);
            for(int i=0;i<200 && hand_checks_running==0;++i)std::this_thread::sleep_for(10ms);   // the check has begun (it is the one that the capture must not wait for)
            click_hand(kPreviewHandRight);
            check(hand_checks_running==1 && LiveHandBusy() && hand_queued_presses==1);
            capture_pending.reset();
            for(int i=0;i<40 && !capture_pending;++i){refresh();RequestCapture(2);if(!capture_pending)std::this_thread::sleep_for(50ms);}
            check(capture_pending && *capture_pending==2 && live_capture_held && pending_confirmed);
            check(hand_checks_running==1 && hand_capture_dropped);   // the check (held until the test lets it go) was not waited for
            check(live_notice==LiveHandDroppedByCaptureText() && hand_queued_presses==0 && hand_queued.IsZero());
            check(live_runtime->Status().placement.capturing);
            if(pending_confirmed)check(pending_confirmed->serial==before.serial && pending_confirmed->source==m2::ConfirmedPositionSource::fixed_condition && !pending_confirmed->manual_entered &&
                LivePlacementSameMapping(pending_confirmed->mapping,before.mapping));
            // the check ends: its press is not applied, and nothing is said over the sentence about the capture
            open=true;
            for(int i=0;i<200 && LiveHandBusy();++i){std::this_thread::sleep_for(50ms);AdvanceLiveHand();}
            check(!LiveHandBusy() && hand_checks_total==1 && hand_checks_peak==1);
            const auto after=live_runtime->Status().placement;
            check(after.source==LivePlacementSource::fixed_condition && !after.hand_entered && after.serial==before.serial && !live_runtime->PlacementMachine().HasPending());
            check(live_notice==LiveHandDroppedByCaptureText());
            // buttons and the automatic one are refused while the capture holds the position
            click_hand(kPreviewHandRight);
            for(int i=0;i<100 && LiveHandBusy();++i){std::this_thread::sleep_for(20ms);AdvanceLiveHand();}
            check(live_runtime->Status().placement.source==LivePlacementSource::fixed_condition && live_runtime->Status().placement.serial==before.serial);
            check(contains(live_runtime->Status().state_text,"撮影中は位置を動かせません"));
            EndLiveCaptureHold();
            check(!live_runtime->Status().placement.capturing);
            SetLiveNotice({});
        }
        capture_pending.reset();
        finish();live_runtime.reset();

        // The Live is stopped and started again in the middle of a check: the restart waits for the check (the machine that the next session
        // carries is the one the check commits to), checks never overlap, and what is drawn in the end is the position that the machine has.
        live_hand_check_override=slow(500);
        start(false,true);
        check(wait_for(picture_ready) && wait_for(hand_settled));
        reset_counters();
        click_hand(kPreviewHandRight);click_hand(kPreviewHandRight);
        check(LiveHandBusy());
        stopping=true;
        check(CanRestartPreview()==false);   // the restart waits for the check
        finish();
        start(false,true,false);
        check(!LiveHandBusy() && hand_queued_presses==0 && hand_checks_total==1 && hand_checks_peak==1 && hand_checks_running==0);
        check(wait_for(picture_ready) && wait_for(hand_settled));
        {
            const auto status=live_runtime->Status();
            const bool by_hand=status.placement.source==LivePlacementSource::manual;
            // either the press was applied (and is drawn now) or it was not; never half of it
            check(by_hand?(status.placement.hand_entered && *status.placement.hand_entered==LiveHandCountsOf(LiveHandButton::right,false)):!status.placement.hand_entered);
            Log(std::string("C hand_check_across_restart applied=")+(by_hand?"1":"0"));
        }
        finish();live_runtime.reset();
        live_hand_check_override=nullptr;
    }

    // 6d. A pair capture while the screen is not drawn with P. Nothing is run: the plans are set by hand, so that the answer does not depend on a
    //     worker's timing. P is a position that no table was baked for yet (what a session begins with when it carries an estimate's position).
    {
        live_hand_check_override=nullptr;
        // The machine of an earlier session of the same condition, whose estimate placed P at `mapping` (the session that follows keeps it).
        const auto carry_estimate=[&](const m2::RegisteredMapping& mapping){
            LivePlacementMachine carried;
            carried.BeginSession(fixed_source.loaded_v3->file_sha256,fixed_source.loaded_v3->condition.base_pose,true);
            const auto job=carried.BeginJob();
            LiveEstimateOutcome outcome;outcome.usable=true;outcome.pose=mapping.pose;outcome.surface=mapping.surface;outcome.estimated_surface=mapping.surface;
            check(job.has_value() && carried.Accept(*job,outcome)==LivePlacementMachine::AcceptKind::pending_draw);
            carried.Committed();
            live_placement_carry=carried;
        };
        live_placement_carry={};live_runtime.reset();
        fixed_source={};fixed_source.loaded_v3=condition(false,std::string(64,'1'));
        carry_estimate(jpeg_mapping);
        PrepareLiveRuntime();
        const auto plan0=PlanFixedPreviewV3(*fixed_source.loaded_v3,mount_orientation,400,267);
        check(live_runtime && !plan0.skip && plan0.live);
        live_runtime->PublishBase(plan0);
        {
            const auto status=live_runtime->Status();
            check(status.placement.source==LivePlacementSource::auto_start && LivePlacementSameMapping(status.placement.mapping,jpeg_mapping) &&
                !LivePlacementSameMapping(plan0.live->baked,status.placement.mapping));
        }
        {std::lock_guard lock(merged.mutex);
            merged.decided=true;merged.mode=PreviewCMode::fixed_composite;merged.fixed_plan=plan0;merged.drawn_plan=std::make_shared<const FixedPreviewPlan>(plan0);
            merged.pixels=Pixels{4,4,std::vector<unsigned char>(64,90)};merged.source_a=merged.source_b=Clock::now();merged.rendered_revision=merged.revision;}
        stopping=false;
        const auto before=live_runtime->Status().placement;
        const auto asked_for_pair=[&]{
            for(int i=0;i<40;++i){
                refresh();{std::lock_guard lock(merged.mutex);merged.source_a=merged.source_b=Clock::now();merged.rendered_revision=merged.revision;}
                capture_pending.reset();capture_status.clear();RequestCapture(2);
                if(capture_pending || !capture_status.empty())return;
                std::this_thread::sleep_for(50ms);
            }
        };
        asked_for_pair();
        check(!capture_pending && !stopping && !live_capture_held && !pending_confirmed);
        check(capture_status==L"ライブの合成がまだ確定した位置で描けていないので、撮影できません。少し待ってからもう一度押してください");
        check(live_notice==LiveCaptureRefusalText(LiveCaptureAdmission::not_drawn,false));
        {const auto after=live_runtime->Status();
            check(after.placement.serial==before.serial && !after.placement.capturing && LivePlacementSameMapping(after.placement.mapping,before.mapping) && after.placement.counters.captures_begun==before.counters.captures_begun);}
        // P is drawn (the table was baked for it): the pair is taken with P, and given it
        const LiveFrameSource no_frames{[]{return false;},nullptr};
        const LiveEstimator never=[&](const LiveJob&,const render::BgrImage&,const render::BgrImage&){check(false);return LiveEstimateOutcome{};};
        (void)live_runtime->RunPass(no_frames,never);
        {std::lock_guard lock(merged.mutex);merged.fixed_plan=*live_runtime->CurrentPlan();merged.drawn_plan=live_runtime->CurrentPlan();}
        asked_for_pair();
        check(capture_pending && *capture_pending==2 && stopping && live_capture_held && pending_confirmed);
        if(pending_confirmed){
            const auto status=live_runtime->Status();
            check(pending_confirmed->serial==status.placement.serial && pending_confirmed->source==m2::ConfirmedPositionSource::auto_start &&
                LivePlacementSameMapping(pending_confirmed->mapping,status.placement.mapping) && pending_confirmed->condition_sha256==std::string(64,'1'));
            check(status.placement.capturing && live_notice.empty());
        }
        // no result with a JPEG: the position is free again
        EndLiveCaptureHold();
        check(!live_capture_held && !pending_confirmed && !live_runtime->Status().placement.capturing);
        capture_pending.reset();stopping=false;
        // P drawn from a table that fails to bake: the sentence says what to do
        live_placement_carry={};live_runtime.reset();
        {std::lock_guard lock(merged.mutex);
            merged.decided=true;merged.mode=PreviewCMode::fixed_composite;
            merged.pixels=Pixels{4,4,std::vector<unsigned char>(64,90)};merged.source_a=merged.source_b=Clock::now();merged.rendered_revision=merged.revision;}
        carry_estimate(m2::RegisteredMapping{cr::PoseParameters{0,0,0.4,3000.0,0,0},m2::SurfacePlane{},std::nullopt});
        PrepareLiveRuntime();
        live_runtime->PublishBase(plan0);
        (void)live_runtime->RunPass(no_frames,never);
        {std::lock_guard lock(merged.mutex);merged.fixed_plan=plan0;merged.drawn_plan=std::make_shared<const FixedPreviewPlan>(plan0);}
        check(live_runtime->Status().bake_failed);
        asked_for_pair();
        check(!capture_pending && capture_status==L"ライブの合成がまだ確定した位置で描けていないので、撮影できません。［自動調整］を押すか、ライブを止めて再開してください");
        SetLiveNotice({});
        ClearMerge();stopping=true;
        live_placement_carry={};live_runtime.reset();fixed_source={};
    }
    rearm();

    // 6f. A press that was accepted and waits to be drawn when a pair is asked for: the press is dropped and said so, and nothing of it is kept for
    //     the presses after the capture (the next refusal is said). The notices: the button pressed while an estimate is asked for adds none, a
    //     notice that the screen is not drawn yet goes once it is, and a session that begins starts with none. No worker runs: the plans are set
    //     by hand, so that the answers do not depend on a worker's timing.
    {
        std::atomic<bool> open{false},refuse{false};
        live_hand_check_override=[&open,&refuse](const m2::RegisteredMapping& base,const m2::HandCounts& total){
            while(!open.load())std::this_thread::sleep_for(2ms);
            LiveHandCheck c;
            if(refuse){c.status=LiveHandCheck::Status::refused_cover;c.seam_covered=false;return c;}
            c.status=LiveHandCheck::Status::accepted;c.mapping=base;c.mapping.pose.tx_mm+=m2::HandValuesOf(total).seam_dx_px/16.0;return c;};
        live_placement_carry={};live_runtime.reset();
        fixed_source={};fixed_source.loaded_v3=condition(true,std::string(64,'1'));   // a live estimate: one is asked for when the session begins
        PrepareLiveRuntime();
        const auto plan0=PlanFixedPreviewV3(*fixed_source.loaded_v3,mount_orientation,400,267);
        check(live_runtime && !plan0.skip && plan0.live);
        live_runtime->PublishBase(plan0);
        const LiveFrameSource no_frames{[]{return false;},nullptr};   // the estimate that is asked for waits for frames that never come
        const LiveEstimator never=[&](const LiveJob&,const render::BgrImage&,const render::BgrImage&){check(false);return LiveEstimateOutcome{};};
        (void)live_runtime->RunPass(no_frames,never);
        {std::lock_guard lock(merged.mutex);
            merged.decided=true;merged.mode=PreviewCMode::fixed_composite;merged.fixed_plan=plan0;merged.drawn_plan=std::make_shared<const FixedPreviewPlan>(plan0);
            merged.pixels=Pixels{4,4,std::vector<unsigned char>(64,90)};merged.source_a=merged.source_b=Clock::now();merged.rendered_revision=merged.revision;}
        stopping=false;
        check(live_runtime->DrawnWithPlacement(DrawnPlanSnapshot()) && live_runtime->Status().placement.activity==LivePlacementActivity::requested);
        // the button while the estimate is asked for: refused as busy, and no notice is added (the row says it already)
        SetLiveNotice({});
        check(AskLiveEstimate(DrawnPlanSnapshot()) && live_notice.empty());
        // a press, and one more while it is checked; the first is accepted and waits to be drawn, the second waits for that
        hand_checks_running=0;hand_checks_total=0;hand_checks_peak=0;
        PressLiveHand(LiveHandButton::right);
        for(int i=0;i<1000 && hand_checks_running==0;++i)std::this_thread::sleep_for(2ms);
        PressLiveHand(LiveHandButton::right);
        check(hand_checks_running==1 && hand_queued_presses==1);
        open=true;
        for(int i=0;i<1000 && hand_future.valid();++i){std::this_thread::sleep_for(2ms);AdvanceLiveHand();}
        check(!hand_future.valid() && hand_run_waits && live_runtime->Status().placement.hand_wanted.has_value());
        // the pair is asked for before the position is drawn: the press is dropped and said so; no check runs, so nothing is marked to be kept quiet
        check(BeginLiveCapture(DrawnPlanSnapshot()));
        check(live_capture_held && pending_confirmed && !hand_capture_dropped && !hand_run_waits && hand_queued_presses==0 && live_notice==LiveHandDroppedByCaptureText());
        check(!live_runtime->Status().placement.hand_wanted && pending_confirmed && pending_confirmed->source==m2::ConfirmedPositionSource::fixed_condition);
        EndLiveCaptureHold();
        // the next press after the capture is refused by its check, and the refusal is said
        refuse=true;
        PressLiveHand(LiveHandButton::right);
        for(int i=0;i<1000 && LiveHandBusy();++i){std::this_thread::sleep_for(2ms);AdvanceLiveHand();}
        check(!LiveHandBusy() && live_notice.find("この位置では継ぎ目が重なりの外に出るため、動かせません")!=std::string::npos);
        // a pair asked for while the screen is not drawn with P (a session that carries an estimate's position that no table was baked for yet): the notice
        // stays until P is drawn, then it goes
        {
            LivePlacementMachine carried;
            carried.BeginSession(fixed_source.loaded_v3->file_sha256,fixed_source.loaded_v3->condition.base_pose,true);
            const auto job=carried.BeginJob();
            LiveEstimateOutcome outcome;outcome.usable=true;outcome.pose=jpeg_mapping.pose;outcome.surface=jpeg_mapping.surface;outcome.estimated_surface=jpeg_mapping.surface;
            check(job.has_value() && carried.Accept(*job,outcome)==LivePlacementMachine::AcceptKind::pending_draw);
            carried.Committed();
            live_runtime.reset();live_placement_carry=carried;
            PrepareLiveRuntime();
            check(live_runtime!=nullptr);
            if(live_runtime)live_runtime->PublishBase(plan0);
            {std::lock_guard lock(merged.mutex);merged.fixed_plan=plan0;merged.drawn_plan=std::make_shared<const FixedPreviewPlan>(plan0);}
        }
        check(!BeginLiveCapture(DrawnPlanSnapshot()) && live_notice==LiveCaptureRefusalText(LiveCaptureAdmission::not_drawn,false));
        AdvanceLiveHand();
        check(live_notice==LiveCaptureRefusalText(LiveCaptureAdmission::not_drawn,false));
        (void)live_runtime->RunPass(no_frames,never);
        {std::lock_guard lock(merged.mutex);merged.fixed_plan=*live_runtime->CurrentPlan();merged.drawn_plan=live_runtime->CurrentPlan();}
        AdvanceLiveHand();
        check(live_notice.empty() && live_runtime->DrawnWithPlacement(DrawnPlanSnapshot()));
        // a notice of a capture is not carried into the next session
        check(BeginLiveCapture(DrawnPlanSnapshot()));
        SetLiveNotice(LiveHandDroppedByCaptureText());
        EndLiveCaptureHold();
        PrepareLiveRuntime();
        check(live_notice.empty() && live_runtime);
        live_hand_check_override=nullptr;
        ClearMerge();stopping=true;
        live_placement_carry={};live_runtime.reset();fixed_source={};
    }
    rearm();

    // 6h. Hand presses across the drawing of the position before them (the section is RunLiveCHandPressSmoke, before this function).
    RunLiveCHandPressSmoke(check,condition,refresh,shot,jpeg_mapping,press);
    rearm();

    // 6g. The check of a hand press and the check of an estimate's position go through one gate: with the real checks, the check of the button's estimate
    //     is held inside the gate, a hand press comes meanwhile (the button is not accepted while a press runs, but a press is accepted while the estimate
    //     runs) and its check waits at the gate, and at no time are two inside.
    {
        real_mapping_check=true;live_hand_check_override=nullptr;
        start(true,true);
        check(wait_for(picture_ready) && wait_for([&]{return live_runtime->Status().placement.source==LivePlacementSource::auto_start;}) && wait_for(hand_settled));
        std::atomic<bool> open{false};
        cover_gate_peak=0;cover_gate_entered=0;
        cover_gate_hold=[&open]{while(!open.load())std::this_thread::sleep_for(2ms);};
        press(304);   // the button: the worker estimates, and the check of its position comes to the gate and is held there
        check(wait_for([&]{return cover_gate_inside.load()==1;},5000));
        click_hand(kPreviewHandRight);   // the check of this press comes to the gate and waits
        check(wait_for([&]{return cover_gate_waiting.load()==1;},5000));
        check(cover_gate_inside==1 && cover_gate_peak==1);
        open=true;
        check(wait_for(hand_settled,20000) && wait_for([&]{return live_runtime->Status().placement.activity==LivePlacementActivity::idle && cover_gate_waiting==0 && cover_gate_inside==0;}));
        check(cover_gate_peak==1 && cover_gate_entered>=2);
        check(live_runtime->Status().placement.source==LivePlacementSource::manual);   // the press that came after the button is the position
        cover_gate_hold=nullptr;
        finish();live_runtime.reset();
        real_mapping_check=false;
    }

    // 6e. The position of an estimate is checked before it is drawn, with the check that a capture makes on its position (the condition's profile, seam
    //     column and the design's blend width), and the check is connected: a position that fails it is not drawn, the position and the table stay, and the
    //     row says why. (Nothing is checked when the check is not connected, so this holds the connection.)
    {
        real_mapping_check=true;
        start(true,true);
        check(wait_for(picture_ready));
        check(wait_for([&]{const auto plan=drawn_plan();return plan.live && plan.live->baked.pose.tx_mm==pose_a.tx_mm;}));   // a position that passes is drawn
        const auto before=live_runtime->Status();
        check(before.placement.source==LivePlacementSource::auto_start && !before.bake_failed);
        script->mode=2;   // B 3000 mm away: the seam is not inside the overlap
        press(304);
        check(wait_for([&]{const auto status=live_runtime->Status();return status.placement.activity==LivePlacementActivity::idle && status.placement.counters.not_decided>before.placement.counters.not_decided;}));
        const auto after=live_runtime->Status();
        check(after.placement.outcome==LivePlacementOutcomeKind::not_decided && after.placement.serial==before.placement.serial && LivePlacementSameMapping(after.placement.mapping,before.placement.mapping));
        check(after.rebakes==before.rebakes && after.rebake_failures==before.rebake_failures && !after.bake_failed);
        check(contains(after.state_text,"映像からは位置を合わせ直せませんでした（理由: 継ぎ目が重なりの外に出ます）") || contains(after.state_text,"映像からは位置を合わせ直せませんでした（理由: 合成の端に、どちらのカメラにも写っていない所が出ます）"));
        const auto plan=drawn_plan();
        check(plan.live && plan.live->baked.pose.tx_mm==pose_a.tx_mm);
        finish();live_runtime.reset();
        real_mapping_check=false;
    }

    // 5. A condition v2: no runtime, no rows; the picture starts where it always did.
    fixed_source={};fixed_source.loaded_v2=lens_condition();
    live_estimator_override=nullptr;
    PrepareLiveRuntime();
    check(live_runtime==nullptr);
    merge_worker=std::jthread(MergeLoop);
    check(wait_for(picture_ready));
    paint();
    {
        const auto plan=drawn_plan();
        check(plan.live==nullptr && plan.lens_aware);
        const PixelRect rect = [&]{std::lock_guard lock(merged.mutex);return FitPixels(merged.pixels,12,LastPictureTop(client),client.right-24,client.bottom-kLowerPictureBottomMargin-LastPictureTop(client));}();
        const auto pink_count=pink(rect);
        check(rect.width>0 && pink_count+2>=static_cast<unsigned>(rect.height) && pink_count<=static_cast<unsigned>(rect.height));
    }
    check(capture_admitted_soon());
    finish();

    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);DestroyWindow(window);
    hand_buttons={};hand_step=LiveHandStepSize::coarse;live_hand_check_override=nullptr;SetLiveNotice({});
    fixed_source={};live_runtime.reset();live_estimator_override=nullptr;live_design_override.reset();stopping=true;
    CheckButtonLayouts([&](bool ok){check(ok);}); // #437: the buttons at the width of a narrow screen and at a wide one
    Log("live_c_ui_checks="+std::to_string(checks)+" failures="+std::to_string(failures)+" camera_operations=0");return failures?1:0;
}
int RunPreviewWindow(const std::array<std::wstring,2>& ids,const HardwareProcessLease& lease){
    window_capture_lease=&lease;
    registered_ids=ids;
    // Allocate before CreateWindow sends initial WM_PAINT/WM_SIZE.
    for(int i=0;i<2;++i){cameras[i]=std::make_unique<Camera>();cameras[i]->alias=i==0?"CAM-A":"CAM-B";}
    auto instance=GetModuleHandleW(nullptr);WNDCLASSW wc{};wc.lpfnWndProc=WindowProc;wc.hInstance=instance;wc.lpszClassName=L"A0WpdDualPreview";wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
    if(!RegisterClassW(&wc))throw std::runtime_error("register window failed");
    HWND window=CreateWindowExW(0,wc.lpszClassName,PreviewWindowTitle(fixed_source).c_str(),WS_OVERLAPPEDWINDOW|WS_VISIBLE|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,1400,960,nullptr,nullptr,instance,nullptr);
    if(!window)throw std::runtime_error("create window failed");
    preview_window=window; // the caption follows the condition that StartPreview reads (#432)
    constexpr std::array<const wchar_t*,3> labels{L"AF",L"近くへ微調整",L"遠くへ微調整"};
    for(int i=0;i<2;++i){
        for(int j=0;j<3;++j){focus_buttons[i][j]=CreateWindowExW(0,L"BUTTON",labels[j],WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,0,0,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(100+i*10+j)),instance,nullptr);if(!focus_buttons[i][j])throw std::runtime_error("create focus button failed");EnableWindow(focus_buttons[i][j],FALSE);}
        capture_buttons[i]=CreateWindowExW(0,L"BUTTON",i==0?L"Aを撮影・保存":L"Bを撮影・保存",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,0,0,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(200+i)),instance,nullptr);if(!capture_buttons[i])throw std::runtime_error("create capture button failed");EnableWindow(capture_buttons[i],FALSE);
    }
    constexpr std::array<const wchar_t*,5> merge_labels{L"重なり −1px",L"重なり ＋1px",L"Bを上へ 1px",L"Bを下へ 1px",L"自動位置合わせ"};
    for(int j=0;j<5;++j){merge_buttons[j]=CreateWindowExW(0,L"BUTTON",merge_labels[j],WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,0,0,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(300+j)),instance,nullptr);if(!merge_buttons[j])throw std::runtime_error("create merge button failed");EnableWindow(merge_buttons[j],FALSE);}
    CreateHandButtons(window,instance); // #437 stage 2: shown only with a condition v3
    pair_button=CreateWindowExW(0,L"BUTTON",L"両台撮影 → 仮Merge保存",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,0,0,window,reinterpret_cast<HMENU>(400),instance,nullptr);
    review_button=CreateWindowExW(0,L"BUTTON",L"撮影結果を見る",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,0,0,window,reinterpret_cast<HMENU>(401),instance,nullptr);
    inspect_button=CreateWindowExW(0,L"BUTTON",L"拡大確認・再Merge",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,0,0,window,reinterpret_cast<HMENU>(402),instance,nullptr);
    session_button=CreateWindowExW(0,L"BUTTON",L"ライブ停止",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,0,0,window,reinterpret_cast<HMENU>(403),instance,nullptr);
    // The seam line of the fixed composite C (#401): display only, on by default, enabled once C is drawn with a condition.
    seam_button=CreateWindowExW(0,L"BUTTON",L"継ぎ目の線を表示",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX,0,0,0,0,window,reinterpret_cast<HMENU>(404),instance,nullptr);
    // Read-only settings of both bodies (#416 stage A): enabled only while both Live sessions are stopped and closed.
    settings_button=CreateWindowExW(0,L"BUTTON",L"両台の設定を読む",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,0,0,window,reinterpret_cast<HMENU>(405),instance,nullptr);
    if(!pair_button || !review_button || !inspect_button || !session_button || !seam_button || !settings_button)throw std::runtime_error("create pair review buttons failed");EnableWindow(pair_button,FALSE);EnableWindow(review_button,FALSE);EnableWindow(inspect_button,FALSE);EnableWindow(session_button,FALSE);EnableWindow(settings_button,FALSE);
    SendMessageW(seam_button,BM_SETCHECK,BST_CHECKED,0);EnableWindow(seam_button,FALSE);
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
    // The one entry of the Live-open capture probe (ADR-0044): disabled until every condition holds, pressed by a person.
    live_probe_button=CreateWindowExW(0,L"BUTTON",LiveProbeButtonLabel(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,0,0,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(kLiveProbeButtonId)),instance,nullptr);
    if(!live_probe_button)throw std::runtime_error("create live-open capture probe button failed");
    EnableWindow(live_probe_button,FALSE);
#endif
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    CreateSettingsWriteControls(window,instance);InitProductSettingsWrite(); // before any session: a block left by an earlier run holds capture
#endif
#if defined(A0_ENABLE_WPD_RECALIBRATION)
    CreateRecalibrationControls(window,instance);
#endif
    LayoutButtons(window);run_start=Clock::now();StartPreview();SetTimer(window,1,50,nullptr);
    // A hidden console launch can supply STARTF_USESHOWWINDOW/SW_HIDE. This
    // application is an explicitly requested interactive preview: show its
    // own window even when the launcher keeps the helper console hidden.
    ShowWindow(window,SW_SHOWNORMAL);
    if(!IsWindowVisible(window))ShowWindow(window,SW_SHOW);
    UpdateWindow(window);Log("ui_window_visible="+std::to_string(IsWindowVisible(window)!=FALSE));
    MSG message{};BOOL state{};
    while((state=GetMessageW(&message,nullptr,0,0))>0){if(message.message==WM_KEYDOWN && message.wParam==VK_ESCAPE){SendMessageW(window,WM_CLOSE,0,0);continue;}if(!IsDialogMessageW(window,&message)){TranslateMessage(&message);DispatchMessageW(&message);}}
    stopping=true;
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
    LiveProbeShutdown(); // nothing may stay held or lent when the workers are joined
#endif
    if(!preview_joined)FinishPreview();
    // The lease is released only after a running settings read has ended and closed its body.
    if(settings_stop)settings_stop->store(true);
    if(settings_future.valid()){auto outcome=settings_future.get();all_sessions_passed=all_sessions_passed && outcome.CleanClose();LogSettingsOutcome(outcome);}
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    FinishSettingsWrite(); // the stop flag, then the write or reread ends and closes its camera, before the lease goes
#endif
    if(settings_close_failed)all_sessions_passed=false;
    if(capture_future.valid()){auto result=capture_future.get();all_sessions_passed=all_sessions_passed && result.capture.success && result.capture.closed;}
    if(state<0)all_sessions_passed=false;
#if defined(A0_ENABLE_WPD_SETTINGS_WRITE)
    // Both the settings journal and any shared camera holds must admit the shot.
    if(capture_once_alias && all_sessions_passed){const auto index=static_cast<std::size_t>(*capture_once_alias);return RunCaptureOnce([&]{const auto result=CaptureWindowSingle(cameras[index]->id,index,Clock::time_point::max());return result.capture.success && result.capture.closed?0:1;});}
#else
    if(capture_once_alias && all_sessions_passed){
        const auto index=static_cast<std::size_t>(*capture_once_alias);
        const auto result=CaptureWindowSingle(cameras[index]->id,index,Clock::time_point::max());
        return result.capture.success && result.capture.closed?0:1;
    }
#endif
    if(!cleanup_only){std::lock_guard lock(merged.mutex);
        // A C that is not drawn because the fixed condition cannot be applied is the shown behaviour, not a missing picture (#401).
        all_sessions_passed=all_sessions_passed && (merged.painted>=5 || merged.mode==PreviewCMode::unavailable);
        Log("C final_merged_frames="+std::to_string(merged.frames)+" painted="+std::to_string(merged.painted)+" uncalibrated=1");}
    if(capture_smoke)all_sessions_passed=all_sessions_passed && captures_saved==2 && preview_sessions==3;
    if(merge_smoke)all_sessions_passed=all_sessions_passed && merge_smoke_next==5;
    if(pair_smoke)all_sessions_passed=all_sessions_passed && pair_reviews==1 && captures_saved==2 && preview_sessions==2 && review_painted>0;
    if(restart_smoke)all_sessions_passed=all_sessions_passed && restart_smoke_next==4 && manual_preview_stops==2 && manual_preview_restarts==2 && preview_sessions==3 && captures_saved==0;
    if(pair_cycle_smoke)all_sessions_passed=all_sessions_passed && pair_cycle_probe.Completed()==2 && pair_reviews==2 && captures_saved==4 && preview_sessions==3 && pair_cycle_reports.size()==2 && pair_cycle_reports[0]!=pair_cycle_reports[1];
    if(af_prepare_smoke)for(const auto& c:cameras)all_sessions_passed=all_sessions_passed && c->focus_requests==1 && c->focus_success[0]==1 && c->focus_success[1]==0 && c->focus_success[2]==0 && captures_saved==0;
    Log("manual_preview_stops="+std::to_string(manual_preview_stops)+" manual_preview_restarts="+std::to_string(manual_preview_restarts));
    Log("pair_reviews="+std::to_string(pair_reviews)+" static_review_painted="+std::to_string(review_painted));
    Log("saved_captures="+std::to_string(captures_saved)+" preview_sessions="+std::to_string(preview_sessions)+" final_result="+(all_sessions_passed?"PASS":"FAIL"));
    if(camera_end_restart_smoke){
        bool safe=true;for(const auto& camera:cameras)safe=safe && !camera->failed && camera->stopped && camera->closed;
        const bool pass=camera_end_probe.Completed() && manual_preview_restarts==1 && preview_sessions==2 && captures_saved==0 && safe;
        Log(std::string("camera_end_restart_test_result=")+(pass?"PASS":"FAIL")+" acquisition_history_passed="+std::to_string(all_sessions_passed)+" shutter_commands=0");
        return pass?0:1; // Expected-ended acquisition remains failed above.
    }
    return all_sessions_passed?0:1;
}
