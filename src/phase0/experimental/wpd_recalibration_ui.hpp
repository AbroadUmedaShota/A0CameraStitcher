// Recalibration of camera B from one pair: the entrance, the guide, the progress, the result and the decision of the development preview
// (#434; docs/design/recalibration-from-pair.md 2.2, 2.3 and 2.9). Included by wpd_dual_preview_ui.hpp, inside the anonymous namespace, only in
// a build with A0_BUILD_WPD_RECALIBRATION (A0_ENABLE_WPD_RECALIBRATION). The computation, the sample and the writing are
// recalibration_job.hpp; this file is the window around them. What is offered in each stage, what a press may do and which stage follows are
// decided by recalibration_flow.hpp (no window, no camera, shared with the camera program); this file shows the flow what its own fields say,
// does what the flow's effects say (the pair capture, the job, the writing, the restart of Live) and tells the flow when something ended.
//
// The flow (phases):
//   idle       the entrance button "校正をやり直す" (offered while Live runs and the pair capture is offered).
//   guide      Live keeps running; the C area holds the guide (when to use it, how to move the cameras, which paper) and two buttons.
//   capturing  the pair capture of the preview (RequestCapture(2): the same admission, the same 180 seconds, the same failure handling);
//              the originals are saved and no composite is made. How the shot ended is RecalibrationCaptureEndOf (shared with the camera
//              program): a drawing pair whose two originals are verified and that only the deadline or a hold stopped is not calculated; it is
//              composed as the decided pair is, with the warnings, and the flow is back at rest (ADR-0050 (d)).
//   computing  Live stays stopped (no session is opened). The job runs on its own thread; the screen names the stage and the seconds.
//   result     the verdict, the reasons, the numbers, the sample; the buttons depend on the verdict:
//                usable             "この校正を使う" / "撮り直す" / "やめる（前の校正のまま）"
//                usable_unverified  the warning first; "未確認のまま使う" / "撮り直す" / "やめる（前の校正のまま）"
//                unusable           nothing can be saved; "撮り直す" / "やめる（前の校正のまま）"
// Every decision ends with Live started again (a new session reads the condition again) or, for "撮り直す", with the guide.
//
// The calibration on the mat (both cameras, from the grid of the mat) is a second entrance from the guide, in two shots:
//   guide        "マットで校正（1/2）": the pair on the mat alone is shot (the same capture as above), kept as a record, Live starts again.
//   guide (mat)  the guide asks for the drawing to be laid on the mat; "図面を置いて撮る（2/2）" shoots the second pair and starts the job
//                with the first pair as request.mat_pair. "やめる" drops the first pair (the files stay in its run folder; nothing is used).
// From there the flow is the one above (computing, result, the decision). The shot above ("撮影して校正する", one pair) is unchanged.
//
// What this file never does: touch a camera, the shutter or the autofocus (the pair capture is the preview's own), open a Live session while
// the job runs, write into the settings folder (only ConfirmRecalibration does, from here, when the person has decided), or offer a way back
// to the earlier calibration (a revision with another profile cannot be rolled back to; the screen says so before the decision).
//
// Threads: every state below is read and written on the UI thread, except the stage (a mutex) and the capture record (written by the capture
// worker before its future is read).
// The headers it needs (recalibration_job.hpp, recalibration_flow.hpp, protocol_json.hpp, <ctime>, <stop_token>) are included by wpd_dual_preview_main.cpp.

inline constexpr int kRecalEnterId=460;
inline constexpr int kRecalFlowFirstId=461;
inline constexpr int kRecalFlowCount=9;
// The flow buttons by index (id = kRecalFlowFirstId + index).
inline constexpr int kRecalStart=0,kRecalGuideQuit=1,kRecalAbort=2,kRecalUse=3,kRecalUseUnchecked=4,kRecalRetake=5,kRecalQuit=6,kRecalMatFirst=7,kRecalMatSecond=8;
inline constexpr std::array<int,kRecalFlowCount> kRecalFlowWidths{190,110,110,150,190,110,260,150,190};
inline constexpr int kRecalRowTop=124,kRecalRowPitch=34,kRecalButtonHeight=28;
inline constexpr const wchar_t* kRecalEnterLabel=L"校正をやり直す";
inline constexpr std::array<const wchar_t*,kRecalFlowCount> kRecalFlowLabels{
    L"撮影して校正する",L"やめる",L"中止",L"この校正を使う",L"未確認のまま使う",L"撮り直す",L"やめる（前の校正のまま）",
    L"マットで校正（1/2）",L"図面を置いて撮る（2/2）"};

enum class RecalPhase {idle,guide,capturing,computing,result};
enum class RecalAction {none,use,use_unchecked,retake,quit,abort};

// Written by the capture worker, read after its future.
struct RecalibrationCaptureRecord {
    std::filesystem::path run_root;
    std::array<std::filesystem::path,2> originals;
    std::array<std::string,2> sha;
    std::string measured_at_utc;
    std::string pair_id;                  // the run id of the capture, as the pair review records it
    // What the pair capture was asked for with, kept for the composite that a decision makes of this pair (StartCaptureWorker fills them on the
    // UI thread, before the worker starts): the geometry that every pair capture is given (pending_geometry) and the position that C was drawn
    // with when the shot was asked for (pending_confirmed; none when no position is drawn).
    std::optional<ReviewGeometry> geometry;
    std::optional<a0::m2::experimental::ConfirmedPosition> position;
    // The condition (its file's SHA-256) that C was drawn with when the shot was asked for: the selection of the shot, the same as the camera
    // program's shot.condition_sha256; empty only when no condition v3 was in force. It is taken from the selection and not from the position, so a
    // pair shot with no position drawn has it too. The revision that the decided pair is expected to be made with, unless the decision wrote one (a
    // pair made with another revision says which).
    std::string condition_sha256;
    // How the shot ended, for the judgement that the two screens share (RecalibrationCaptureEndOf): `drawing` is set on the UI thread when the
    // shot is asked for (RecalibrationCaptureFor), the facts of the capture by the worker (SaveRecalibrationPair), `stopped` by the UI thread
    // when the outcome is taken (RecalibrationTakeCapture).
    a0::phase0::experimental::RecalibrationShotEndFacts shot_end;
    // The words of a capture hold that stood after the shot (empty: none), for the composite of a drawing pair that a hold stopped.
    std::wstring hold_status;
    // The drawing pair is composed because only the deadline or a hold stopped it (ADR-0050 (d)): no calibration, the composite says so.
    bool stopped_after_originals{};
};

struct RecalibrationUi {
    RecalPhase phase{RecalPhase::idle};
    RecalAction action{RecalAction::none};
    std::shared_ptr<RecalibrationCaptureRecord> capture;
    std::shared_ptr<RecalibrationCaptureRecord> mat;   // the pair on the mat alone, kept from the first shot until the second pair is shot (or the person leaves)
    bool capturing_mat{};                              // the capture in progress is the first shot of the mat's calibration
    bool abort_requested{};
    std::mutex stage_mutex;
    std::optional<a0::phase0::experimental::RecalibrationStage> stage;
    double stage_at{};
    Clock::time_point job_began{};
    std::optional<a0::phase0::experimental::RecalibrationJobOutcome> outcome;
    Pixels thumbnail,crops;               // the display copies of the sample, with the seam marks drawn in
    std::wstring note;                    // one line under the buttons: why a button did nothing
    int button_rows{1};
    std::string shown_signature;
    // What the mark of the calibration in force says (recalibration_mark_reader.hpp), and the revision it was read for. Until it is read the
    // answer is `unknown` (the side of "unchecked"), as the camera program's own is.
    a0::phase0::experimental::RecalibrationMarkState mark_state{a0::phase0::experimental::RecalibrationMarkState::unknown};
    std::string mark_sha;
    // The pair of the drawing (or of the single shot) of the result that is on the screen: the pair that a decision composes (compose_pair).
    std::shared_ptr<RecalibrationCaptureRecord> drawing;
    // The decided pair being composed (no camera). Replaced only by --recalibration-ui-smoke: a composer that returns at once.
    std::function<CaptureUiOutcome(const RecalibrationCaptureRecord&)> decided_composer;
    std::future<CaptureUiOutcome> composing;
    unsigned decided_composites{};
    // The mark that the last decided pair was begun with (fixed on the UI thread when the composing started). Read by --recalibration-ui-smoke.
    std::optional<ComposeMark> decided_mark;
    // The real computation, with the grid reading as the mat grid measurement. Replaced only by --recalibration-ui-smoke: a computation that returns at once,
    // and a runner of the job.
    a0::phase0::experimental::RecalibrationComputation computation=[]{
        a0::phase0::experimental::RecalibrationComputation real;
        real.measure_grid=a0::m2::experimental::recalibration::ReadMatGrid;
        return real;
    }();
    std::function<a0::phase0::experimental::RecalibrationJobOutcome(const a0::phase0::experimental::RecalibrationJobRequest&)> runner;
    unsigned jobs_started{},confirmations_written{};
    // Last, so that it is destroyed first: a job that is still running never outlives the members it reads.
    std::stop_source stop;
    std::future<a0::phase0::experimental::RecalibrationJobOutcome> job;
};
RecalibrationUi recal_ui;
std::array<HWND,kRecalFlowCount> recal_flow_buttons{};

// ---- Where things are ----
std::filesystem::path RecalibrationSettingsFolder(){
    return recalibration_settings_override?*recalibration_settings_override:WpdPhase0Folder();
}
std::filesystem::path RecalibrationReviewRoot(){
    return pair_review_root_override?*pair_review_root_override:WpdAppDataFolder()/"wpd-pair-reviews";
}
// Live is stopped and the screen holds the cameras' place: no AF, no capture, no settings read, no restart by hand.
bool RecalibrationHoldsLive(){
    return recal_ui.phase==RecalPhase::capturing || recal_ui.phase==RecalPhase::computing || recal_ui.phase==RecalPhase::result;
}
// A job that is running (or finished and not yet taken) keeps the window open until it ends.
bool RecalibrationHoldsWindow(){return recal_ui.job.valid() || recal_ui.composing.valid();}

// ---- The flow (recalibration_flow.hpp) ----
// The fields above are this window's own state. The flow is shown what they say (a projection, made again for every question), and its
// answer is taken back into the fields. The window is the only one that presses, so a press is made under the serials that the projection
// carries; the window does not keep serials, the capture conditions of the mat pair, or the stages that only the camera program rests in
// (committing and composing: this window decides and writes in one step).
a0::phase0::experimental::RecalibrationFlowState RecalibrationFlowStateOfWindow(){
    namespace rflow=a0::phase0::experimental;
    const auto& r=recal_ui;
    rflow::RecalibrationFlowState state;
    switch(r.phase){
    case RecalPhase::idle:state.phase=rflow::RecalibrationPhase::idle;break;
    case RecalPhase::guide:state.phase=r.mat?rflow::RecalibrationPhase::awaiting_drawing:rflow::RecalibrationPhase::guide;break;
    case RecalPhase::capturing:state.phase=r.capturing_mat?rflow::RecalibrationPhase::capturing_mat:rflow::RecalibrationPhase::capturing_drawing;break;
    case RecalPhase::computing:state.phase=rflow::RecalibrationPhase::computing;break;
    case RecalPhase::result:state.phase=rflow::RecalibrationPhase::result;break;
    }
    state.mat_held=static_cast<bool>(r.mat);
    state.abort_requested=r.abort_requested;
    if(r.outcome){
        state.has_outcome=true;state.verdict=r.outcome->verdict;
        state.unverified_kind=rflow::RecalibrationUnverifiedKindOf(r.outcome->verdict,r.outcome->findings);
    }
    return state;
}
// Live is running: both cameras take a focus press (the test of the window's focus buttons).
bool RecalibrationLiveRunning(){return CanFocus(*cameras[0]) && CanFocus(*cameras[1]);}
// What the window tells the flow about the moment. Only the stage that offers a shot reads the cameras; the other stages read no fact of the host.
// `counts_pending_capture` is true when a shot is pressed (a capture that is pending is then a capture running) and false when the buttons
// are drawn, which never switched a shot off for it.
a0::phase0::experimental::RecalibrationHostFacts RecalibrationFlowFacts(bool counts_pending_capture){
    a0::phase0::experimental::RecalibrationHostFacts facts;
    if(recal_ui.phase!=RecalPhase::guide)return facts;
    facts.live_running=RecalibrationLiveRunning();
    facts.composite_ready=true;
    facts.condition_available=fixed_source.loaded_v3.has_value();
    facts.single_shot_offered=true;
    facts.capture_running=counts_pending_capture && capture_pending.has_value();
    return facts;
}
// The window's fields after a step of the flow: the stage, the stop that was asked for, and the pair on the mat (kept only while the flow holds it).
void RecalibrationAdoptFlowState(const a0::phase0::experimental::RecalibrationFlowState& next){
    namespace rflow=a0::phase0::experimental;
    auto& r=recal_ui;
    switch(next.phase){
    case rflow::RecalibrationPhase::idle:r.phase=RecalPhase::idle;r.capturing_mat=false;break;
    case rflow::RecalibrationPhase::guide:
    case rflow::RecalibrationPhase::awaiting_drawing:r.phase=RecalPhase::guide;r.capturing_mat=false;break;
    case rflow::RecalibrationPhase::capturing_mat:r.phase=RecalPhase::capturing;r.capturing_mat=true;break;
    case rflow::RecalibrationPhase::capturing_drawing:r.phase=RecalPhase::capturing;r.capturing_mat=false;break;
    case rflow::RecalibrationPhase::computing:r.phase=RecalPhase::computing;r.capturing_mat=false;break;
    case rflow::RecalibrationPhase::result:r.phase=RecalPhase::result;r.capturing_mat=false;break;
    case rflow::RecalibrationPhase::committing:
    case rflow::RecalibrationPhase::composing:break;
    }
    r.abort_requested=next.abort_requested;
    if(!next.mat_held)r.mat.reset();
}

// ---- Words of this window (every sentence, but the ones that name a part of this window, is recalibration_text.hpp) ----
std::string RecalibrationUtcNow(){
    const auto now=std::time(nullptr);std::tm parts{};gmtime_s(&parts,&now);
    char text[32]{};std::strftime(text,sizeof text,"%Y-%m-%dT%H:%M:%SZ",&parts);return text;
}

// ---- The mark of the calibration in force ----
// The condition's format has no place for it. What it says is read by the reader that the camera program reads with
// (ReadRecalibrationMarkFromFolders, recalibration_mark_reader.hpp): the mark record beside the revisions (written by the confirmation, for the
// profile of the calibration), and, for a calibration that was confirmed before marks were kept, the earlier records of this window (the newest
// 200 runs, files of up to 4 KiB, links not followed). An answer that cannot be found or read is `unknown`, which is shown as an unchecked
// calibration: it is never taken for a checked one. This window decides nothing about it and remembers nothing from a press.
// The one place where this window reads the mark: the answer for the revision in force in the settings folder, now.
a0::phase0::experimental::RecalibrationMarkState RecalibrationReadMarkNow(){
    return a0::phase0::experimental::ReadRecalibrationMarkFromFolders(RecalibrationSettingsFolder(),RecalibrationReviewRoot(),
        [](const std::vector<unsigned char>& bytes){return a0::phase0::Sha256Hex(bytes);});
}
// Called where the condition is read (every session start): asks once per revision in force.
void RecalibrationRefreshUncheckedMark(){
    using namespace a0::phase0::experimental;
    auto& r=recal_ui;
    if(!fixed_source.loaded_v3){r.mark_sha.clear();r.mark_state=RecalibrationMarkState::not_calibrated;return;}
    const auto& sha=fixed_source.loaded_v3->file_sha256;
    if(sha==r.mark_sha)return;
    r.mark_sha=sha;
    r.mark_state=RecalibrationReadMarkNow();
    Log(std::string("recalibration_unchecked_mark state=")+std::string(RecalibrationMarkStateCode(r.mark_state))+" unchecked="+(RecalibrationMarkIsUnchecked(r.mark_state)?"1":"0"));
}
bool RecalibrationUncheckedInForce(){
    return fixed_source.loaded_v3 && recal_ui.mark_sha==fixed_source.loaded_v3->file_sha256 && a0::phase0::experimental::RecalibrationMarkIsUnchecked(recal_ui.mark_state);
}
// ---- The mark of a composite that is about to be made (ADR-0048, using it in the camera app, 4) ----
// A composite that is made while the calibration in force is unchecked (unchecked, line not met, or no record found) says so on the screen and in the
// capture's record. The state is fixed here, on the UI thread, when the composing begins, and handed to the worker that makes it, as the camera
// program's desk fixes its own (compose_mark_). The sentence is the shared one (RecalibrationComposedOnUncheckedRow), the same for the three states.
ComposeMark RecalibrationComposeMarkOf(a0::phase0::experimental::RecalibrationMarkState state){
    ComposeMark mark;
    mark.state_code=std::string(a0::phase0::experimental::RecalibrationMarkStateCode(state));
    mark.row=a0::phase0::experimental::RecalibrationComposedOnUncheckedRow(state);
    return mark;
}
// For a pair capture: the state that the title and the state row go by. None when no condition v3 is in force (no registered composite is made);
// a revision whose mark has not been read yet counts as `unknown`.
std::optional<ComposeMark> RecalibrationComposeMarkOfWindow(){
    if(!fixed_source.loaded_v3)return std::nullopt;
    return RecalibrationComposeMarkOf(recal_ui.mark_sha==fixed_source.loaded_v3->file_sha256?recal_ui.mark_state:a0::phase0::experimental::RecalibrationMarkState::unknown);
}
// For the decided pair: read again now, because the revision in force may have been written a moment ago (a confirmation) or may be the earlier one.
std::optional<ComposeMark> RecalibrationComposeMarkRead(){
    return RecalibrationComposeMarkOf(RecalibrationReadMarkNow());
}
// The title's words and the state row's words are the shared ones (recalibration_text.hpp): the chip, and the sentence of the state.
std::wstring RecalibrationTitleNote(){
    if(!RecalibrationUncheckedInForce())return {};
    const auto chip=a0::phase0::experimental::RecalibrationMarkChip(recal_ui.mark_state);
    return chip?std::wstring(L"・")+WidenUtf8(*chip):std::wstring{};
}
std::wstring RecalibrationMarkStatusPrefix(){
    if(!RecalibrationUncheckedInForce())return {};
    const auto chip=a0::phase0::experimental::RecalibrationMarkChip(recal_ui.mark_state);
    const auto row=a0::phase0::experimental::RecalibrationMarkRow(recal_ui.mark_state);
    if(!chip)return {};
    return WidenUtf8(*chip)+(row?L"。"+WidenUtf8(*row):std::wstring{})+L" / ";
}

// ---- A hint on the status row when the cameras seem to have moved a lot (2.9) ----
// Only a build that has the button says it, and only after a pair capture whose composite or whose gate points at the placement.
std::wstring RecalibrationNudgeLine(const CaptureUiOutcome& result){
    namespace m2e=a0::m2::experimental;
    a0::phase0::experimental::RecalibrationNudgeFacts facts;
    facts.seam_outside_overlap=result.composite_skip && *result.composite_skip==m2e::FixedCompositeSkip::seam_outside_overlap;
    if(result.review && result.review->fixed_composite_registration){
        const auto& record=*result.review->fixed_composite_registration;
        for(const auto& warning:record.warnings)
            if(warning.code==m2e::WarningCode::camera_position && warning.warning_class==m2e::WarningClass::exceeded)facts.position_exceeded=true;
        const auto& capture=record.registration;
        facts.undetermined_at_level_g4=capture.level.level==m2e::GeometryLevel::g4 && capture.registration.state==m2e::content_registration::RegistrationState::undetermined;
        facts.gate_cause_pose=capture.gate.state==m2e::registration_gate::GateState::fail && capture.gate.cause==m2e::registration_gate::GateCause::pose;
    }
    if(!a0::phase0::experimental::RecalibrationNudgeApplies(facts))return {};
    Log("recalibration_ui nudge=1 camera_operations=0");
    return L"\n"+WidenUtf8(a0::phase0::experimental::RecalibrationNudgeText());
}

// ---- The buttons ----
bool RecalibrationButtonShown(HWND button){return button && (GetWindowLongW(button,GWL_STYLE)&WS_VISIBLE)!=0;}
void ShowRecalibrationButton(HWND button,bool shown,bool enabled){
    if(!button)return;
    if(RecalibrationButtonShown(button)!=shown)ShowWindow(button,shown?SW_SHOW:SW_HIDE);
    EnableWindow(button,shown && enabled);
}
// The entrance is offered under the conditions of the pair capture (Live is up and fresh, nothing is pending, no settings read or write) and
// when the flow can be opened. The window's own conditions come first, so that the cameras are not read while it is closing.
a0::phase0::experimental::RecalibrationFlowStep RecalibrationOpenStep(){
    namespace rflow=a0::phase0::experimental;
    if(recal_ui.phase!=RecalPhase::idle || closing || stopping || SettingsReadBusy() || settings_close_failed)return {};
    rflow::RecalibrationHostFacts facts;
    facts.live_running=RecalibrationLiveRunning();
    facts.composite_ready=true;
    return rflow::RecalibrationFlowApply(RecalibrationFlowStateOfWindow(),rflow::RecalibrationFlowEvent::Open(),facts);
}
bool RecalibrationCanOpenGuide(){return RecalibrationOpenStep().accepted;}
struct RecalibrationFlowButton {int index;bool enabled;};
// The flow buttons that the stage shows, in the order they stand: what the flow offers, as the buttons of this window. The entrance (the flow's
// `open`) stands apart from these. A decision that was pressed switches every button off until the tick has carried it out; the stop of the
// computation stays until it was asked for.
std::vector<RecalibrationFlowButton> RecalibrationFlowButtons(){
    namespace rflow=a0::phase0::experimental;
    const bool idle_action=recal_ui.action==RecalAction::none;
    std::vector<RecalibrationFlowButton> shown;
    for(const auto& choice:rflow::RecalibrationChoicesOf(RecalibrationFlowStateOfWindow(),RecalibrationFlowFacts(false))){
        int index=-1;
        switch(choice.action){
        case rflow::RecalibrationAction::shoot_single:index=kRecalStart;break;
        case rflow::RecalibrationAction::shoot_mat:index=kRecalMatFirst;break;
        case rflow::RecalibrationAction::shoot_drawing:index=kRecalMatSecond;break;
        case rflow::RecalibrationAction::abort:index=kRecalAbort;break;
        case rflow::RecalibrationAction::use:index=kRecalUse;break;
        case rflow::RecalibrationAction::use_unchecked:index=kRecalUseUnchecked;break;
        case rflow::RecalibrationAction::retake:index=kRecalRetake;break;
        case rflow::RecalibrationAction::quit:index=kRecalQuit;break;
        case rflow::RecalibrationAction::leave:index=kRecalGuideQuit;break;
        case rflow::RecalibrationAction::open:break;
        }
        if(index<0)continue;
        shown.push_back({index,choice.enabled && (choice.action==rflow::RecalibrationAction::abort || idle_action)});
    }
    return shown;
}
// The entrance stands at the right end of the status band of the lower half (the same place as the probe's button, placed by the same
// part, FlowButtons), so that it takes no row from the buttons of the lower half. The flow buttons stand in the area that the lower half
// keeps for C (under the rows of buttons, PreviewLowerShift), in one row, and go to the next row when the window is narrow.
void LayoutRecalibrationButtons(const RECT& rect){
    if(recal_enter_button){
        const auto place=FlowButtons({{kRecalEnterWidth,kLayoutGap,true}},kLayoutMargin,rect.right-kLayoutMargin,kLowerStatusTop,kLowerRowPitch).boxes[0];
        MoveWindow(recal_enter_button,place.x,rect.bottom/2+place.y,place.width,place.height,TRUE);
    }
    const int top=rect.bottom/2+kRecalRowTop+PreviewLowerShift(rect.right);
    int x=12,row=0;
    for(const auto& flow:RecalibrationFlowButtons()){
        const int width=kRecalFlowWidths[flow.index];
        if(x>12 && x+width>rect.right-12){x=12;++row;}
        if(recal_flow_buttons[flow.index])MoveWindow(recal_flow_buttons[flow.index],x,top+row*kRecalRowPitch,width,kRecalButtonHeight,TRUE);
        x+=width+10;
    }
    recal_ui.button_rows=row+1;
}
void CreateRecalibrationControls(HWND window,HINSTANCE instance){
    // No button is the default button (BS_PUSHBUTTON), and the one that uses a calibration that was not checked is not on the tab order: the
    // Enter key reaches only a button that has the focus, and that one gets it only by a click.
    const auto make=[&](const wchar_t* label,int id,bool visible,bool tab_stop){
        HWND button=CreateWindowExW(0,L"BUTTON",label,WS_CHILD|BS_PUSHBUTTON|(tab_stop?WS_TABSTOP:0)|(visible?WS_VISIBLE:0),0,0,0,0,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),instance,nullptr);
        if(!button)throw std::runtime_error("create recalibration button failed");
        return button;
    };
    recal_enter_button=make(kRecalEnterLabel,kRecalEnterId,true,true);EnableWindow(recal_enter_button,FALSE);
    for(int i=0;i<kRecalFlowCount;++i)recal_flow_buttons[i]=make(kRecalFlowLabels[i],kRecalFlowFirstId+i,false,i!=kRecalUseUnchecked);
}
// Every tick: the entrance, and the flow buttons of the phase (shown, enabled); the row is laid out again when the set changes.
void UpdateRecalibrationControls(HWND hwnd){
    ShowRecalibrationButton(recal_enter_button,true,RecalibrationCanOpenGuide());
    const auto wanted=RecalibrationFlowButtons();
    std::string signature;
    for(const auto& flow:wanted)signature+=std::to_string(flow.index)+",";
    const bool changed=signature!=recal_ui.shown_signature;
    for(int i=0;i<kRecalFlowCount;++i){
        bool shown=false,enabled=false;
        for(const auto& flow:wanted)if(flow.index==i){shown=true;enabled=flow.enabled;}
        ShowRecalibrationButton(recal_flow_buttons[i],shown,enabled);
    }
    if(changed){
        recal_ui.shown_signature=signature;
        RECT rect{};GetClientRect(hwnd,&rect);LayoutRecalibrationButtons(rect);
        // The safe button has the focus when a result comes up, so that a key press cannot use a calibration that was not checked.
        if(recal_ui.phase==RecalPhase::result && RecalibrationButtonShown(recal_flow_buttons[kRecalQuit]) && IsChild(hwnd,GetFocus()))
            SetFocus(recal_flow_buttons[kRecalQuit]);
    }
}

// Two sentences of the job are for a caller that made a mistake, not for the person: this window cannot make them (the folder is new every
// time, Live is stopped before the job is asked), and if one ever came back the screen would say that nothing was started.
struct RecalibrationLines {std::vector<std::string> lines;size_t reasons_end{};};
RecalibrationLines RecalibrationDisplayLines(const a0::phase0::experimental::RecalibrationJobOutcome& outcome){
    using namespace a0::phase0::experimental;
    RecalibrationLines result;
    for(const auto& finding:outcome.findings)
        if(finding.code=="staging-exists" || finding.code=="live-not-stopped" || finding.code=="staging-in-settings"){
            result.lines={RecalibrationVerdictLine(RecalibrationVerdict::unusable),RecalibrationNotStartedText()};
            result.reasons_end=2;return result;
        }
    result.lines=outcome.screen_lines;
    result.reasons_end=std::min(result.lines.size(),1+outcome.findings.size());
    return result;
}
// ---- The screens ----
// Draws `text` wrapped in the width, returns the y under it. Nothing is drawn below `limit`.
int DrawRecalibrationText(HDC dc,const std::wstring& text,int left,int top,int width,int limit,COLORREF color){
    if(text.empty() || top>=limit || width<=20)return top;
    RECT measure{left,top,left+width,top};
    DrawTextW(dc,text.c_str(),-1,&measure,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
    RECT area{left,top,left+width,std::min<LONG>(measure.bottom,limit)};
    SetTextColor(dc,color);
    DrawTextW(dc,text.c_str(),-1,&area,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
    return static_cast<int>(measure.bottom)+4;
}
inline constexpr COLORREF kRecalTextColor=RGB(240,240,240),kRecalHeadColor=RGB(255,224,160),kRecalOkColor=RGB(120,230,120),
    kRecalWarnColor=RGB(255,200,90),kRecalNgColor=RGB(255,110,110);
// The seam marks on the display copy of the sample: new seam in the pink of the saved results, the earlier one grey and dotted.
void RecalibrationMarkColumn(Pixels& pixels,long column,bool dotted,BYTE blue,BYTE green,BYTE red){
    if(pixels.width==0 || pixels.height==0)return;
    for(long x=column-1;x<=column+1;++x){
        if(x<0 || x>=static_cast<long>(pixels.width))continue;
        for(UINT y=0;y<pixels.height;++y){
            if(dotted && ((y/10)%2)==1)continue;
            auto* pixel=pixels.bytes.data()+(static_cast<size_t>(y)*pixels.width+static_cast<size_t>(x))*4;
            pixel[0]=blue;pixel[1]=green;pixel[2]=red;
        }
    }
}
// The sample and the crops of the outcome as display pictures (done once, when the result arrives).
void PrepareRecalibrationPictures(){
    auto& r=recal_ui;
    r.thumbnail={};r.crops={};
    if(!r.outcome)return;
    const auto& outcome=*r.outcome;
    if(!outcome.thumbnail.bgr.empty()){
        r.thumbnail=ToPixels(outcome.thumbnail);
        const auto& d=outcome.facts.display;
        if(d.has_new && d.width_new_px>0 && outcome.candidate){
            const double to_thumbnail=static_cast<double>(r.thumbnail.width)/static_cast<double>(d.width_new_px);
            const double pitch_mm=25.4/static_cast<double>(outcome.candidate->condition.raster.dpi);
            const double left_mm=d.right_new_mm-static_cast<double>(d.width_new_px)*pitch_mm;
            const double previous_column=(d.seam_x_previous_mm-left_mm)/pitch_mm-0.5;
            const double new_column=static_cast<double>(d.seam_column_new);
            if(std::abs(d.seam_x_new_mm-d.seam_x_previous_mm)>=0.05 && std::isfinite(previous_column) && previous_column>=0 && previous_column<d.width_new_px)
                RecalibrationMarkColumn(r.thumbnail,std::lround(previous_column*to_thumbnail),true,160,160,160);
            RecalibrationMarkColumn(r.thumbnail,std::lround(new_column*to_thumbnail),false,255,0,255);
        }
    }
    if(outcome.seam_crops && !outcome.seam_crops->sheet.bgr.empty())r.crops=ToPixels(outcome.seam_crops->sheet);
}
// Where the picture of the sample and the crops go: the upper half, which Live leaves empty while it is stopped. Side by side when the
// area is low, one above the other when it is tall.
struct RecalibrationPictureLayout {RECT thumbnail{},crops{};int captions_y{};};
RecalibrationPictureLayout LayoutRecalibrationPictures(const RECT& client){
    RecalibrationPictureLayout layout;
    const int top=176+PreviewTopShift(client.right),bottom=client.bottom/2-8,left=12,right=client.right-12;   // under the texts that the stopped panes still draw (the level note ends at y=170, lower by the wrapped rows of buttons)
    layout.captions_y=top;
    const int picture_top=top+24;
    const int height=std::max(0,bottom-picture_top),width=std::max(0,right-left);
    if(height>=560){
        const int thumbnail_height=height*55/100;
        layout.thumbnail={left,picture_top,right,picture_top+thumbnail_height};
        layout.crops={left,picture_top+thumbnail_height+28,right,bottom};
    }else{
        const int split=left+width*40/100;
        layout.thumbnail={left,picture_top,split-8,bottom};
        layout.crops={split+8,picture_top,right,bottom};
    }
    return layout;
}
void DrawRecalibrationPictures(HDC dc,const RECT& client){
    const auto& r=recal_ui;
    const auto layout=LayoutRecalibrationPictures(client);
    if(r.thumbnail.bytes.empty() && r.crops.bytes.empty()){
        // The sample could not be composed (or this result has none): one line, no empty frames.
        const std::wstring none=L"見本は合成できませんでした（この結果には見本の画像がありません）";
        SetTextColor(dc,kRecalHeadColor);TextOutW(dc,12,layout.captions_y,none.c_str(),static_cast<int>(none.size()));SetTextColor(dc,kRecalTextColor);
        return;
    }
    SetTextColor(dc,kRecalHeadColor);
    const std::wstring thumbnail_caption=L"見本（新しい校正で合成した縮小画像。桃色＝新しい継ぎ目、灰色の点線＝前の継ぎ目）";
    const std::wstring crops_caption=L"継ぎ目の切り出し（原寸・左から上／中／下）";
    if(layout.crops.top>layout.thumbnail.top){
        TextOutW(dc,12,layout.captions_y,thumbnail_caption.c_str(),static_cast<int>(thumbnail_caption.size()));
        TextOutW(dc,12,layout.crops.top-24,crops_caption.c_str(),static_cast<int>(crops_caption.size()));
    }else{
        RECT a{layout.thumbnail.left,layout.captions_y,layout.thumbnail.right,layout.captions_y+22};
        DrawTextW(dc,thumbnail_caption.c_str(),-1,&a,DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        RECT b{layout.crops.left,layout.captions_y,layout.crops.right,layout.captions_y+22};
        DrawTextW(dc,crops_caption.c_str(),-1,&b,DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
    }
    SetTextColor(dc,kRecalTextColor);
    if(!r.thumbnail.bytes.empty())DrawPixels(dc,r.thumbnail,layout.thumbnail.left,layout.thumbnail.top,layout.thumbnail.right-layout.thumbnail.left,layout.thumbnail.bottom-layout.thumbnail.top);
    else{const std::wstring none=L"見本は合成できませんでした";TextOutW(dc,layout.thumbnail.left,layout.thumbnail.top+4,none.c_str(),static_cast<int>(none.size()));}
    if(!r.crops.bytes.empty())DrawPixels(dc,r.crops,layout.crops.left,layout.crops.top,layout.crops.right-layout.crops.left,layout.crops.bottom-layout.crops.top);
}
bool DrawRecalibrationScreen(HDC dc,const RECT& client){
    using namespace a0::phase0::experimental;
    const auto& r=recal_ui;
    if(r.phase==RecalPhase::idle)return false;
    const int left=12,width=client.right-24;
    const int limit=client.bottom-6-SettingsButtonRowReserve();
    // The text starts under the row of buttons; while the shot is taken there is no button.
    int y=client.bottom/2+kRecalRowTop+PreviewLowerShift(client.right)+(r.phase==RecalPhase::capturing?0:r.button_rows*kRecalRowPitch)+6;
    const auto line=[&](const std::wstring& text,COLORREF color=kRecalTextColor){y=DrawRecalibrationText(dc,text,left,y,width,limit,color);};
    const auto utf8=[](const std::string& text){return WidenUtf8(text);};
    switch(r.phase){
    case RecalPhase::guide:{
        if(r.mat){
            line(utf8(RecalibrationMatSecondGuideTitle()),kRecalHeadColor);
            for(const auto& text:RecalibrationMatSecondGuideLines())line(utf8(text));
            if(!r.note.empty())line(r.note,kRecalNgColor);
            break;
        }
        line(utf8(RecalibrationGuideTitle()),kRecalHeadColor);
        for(const auto& text:RecalibrationGuideLines())line(utf8(text));
        if(!fixed_source.loaded_v3){
            // A condition that is there and cannot be used (a hand adjustment beyond the range, a damaged chain) is told in the words C uses
            // for it; no condition at all, or an older kind, has the sentence of the job. The shot is not offered in either case.
            if(fixed_source.Present() && !fixed_source.loaded && !fixed_source.loaded_v2)line(FixedPreviewUnavailableText(fixed_source.reason),kRecalNgColor);
            else{
                const auto sentence=RecalibrationFindingSentence({FindingClass::no_candidate,"no-v3-condition",""});
                line(utf8(sentence.reason+"。"+sentence.remedy),kRecalNgColor);
            }
        }
        line(utf8(RecalibrationSingleShotGuideLine()));
        line(utf8(RecalibrationMatFirstGuideLine()));
        if(!r.note.empty())line(r.note,kRecalNgColor);
        break;
    }
    case RecalPhase::capturing:
        line(utf8(RecalibrationCapturingTitle()),kRecalHeadColor);
        line(utf8(RecalibrationCapturingText()));
        break;
    case RecalPhase::computing:{
        line(utf8(RecalibrationComputingTitle()),kRecalHeadColor);
        line(utf8(RecalibrationComputingLiveStoppedText()));
        std::optional<RecalibrationStage> stage;double at=0;
        {std::lock_guard lock(recal_ui.stage_mutex);stage=r.stage;at=r.stage_at;}
        const double total=std::chrono::duration<double>(Clock::now()-r.job_began).count();
        if(stage)line(utf8(RecalibrationStageNowText(RecalibrationStageName(*stage),total-at)));
        line(utf8(RecalibrationTotalTimeText(total)));
        line(utf8(RecalibrationAbortLineText(r.abort_requested)));
        break;
    }
    case RecalPhase::result:{
        if(!r.outcome)break;
        const auto& outcome=*r.outcome;
        DrawRecalibrationPictures(dc,client);
        const auto display=RecalibrationDisplayLines(outcome);
        const auto& lines=display.lines;
        const size_t reasons_end=display.reasons_end;
        const COLORREF verdict_color=outcome.verdict==RecalibrationVerdict::usable?kRecalOkColor:outcome.verdict==RecalibrationVerdict::usable_unverified?kRecalWarnColor:kRecalNgColor;
        if(!lines.empty())line(utf8(lines[0]),verdict_color);
        for(size_t i=1;i<reasons_end;++i)line(utf8(lines[i]),outcome.verdict==RecalibrationVerdict::usable?kRecalTextColor:kRecalWarnColor);
        if(outcome.verdict==RecalibrationVerdict::unusable)line(utf8(RecalibrationUnusableNoteText()),kRecalNgColor);
        else{
            line(utf8(RecalibrationNoUndoText()),kRecalHeadColor);
            if(outcome.unverified())line(std::wstring(L"「未確認のまま使う」を押すと、画面の題と C の欄に「")+WidenUtf8(a0::phase0::experimental::RecalibrationUncheckedChipText())+L"」と出し続けます。",kRecalWarnColor);
        }
        for(size_t i=reasons_end;i<lines.size();++i)line(utf8(lines[i]));
        if(!r.note.empty())line(r.note,kRecalNgColor);
        break;
    }
    case RecalPhase::idle:break;
    }
    SetTextColor(dc,kRecalTextColor);
    return true;
}

// ---- The pair capture for a calibration ----
// Same admission as the pair capture (RequestCapture(2)), same pair_capture_backend and same deadline. After the originals are saved nothing
// is composed here: the originals and the record go to the job, or, for a drawing pair that only the deadline or a hold stopped, to the composite
// of the flow (RecalibrationTakeCapture). A failure is handled by the code of the pair capture (no retry).
// The facts of the end are read from the pair as the camera program reads them (wpd_camera_agent_v3_capture.hpp, the camera side and
// EndCalibrationShot): the originals published and verified, a shutter sent and the deadline passed, a shutter that may have gone without an
// answer, the pair complete, and a hold that stands after the shot.
CaptureUiOutcome SaveRecalibrationPair(const std::array<std::wstring,2>& ids,Clock::time_point deadline,const std::shared_ptr<RecalibrationCaptureRecord>& record){
    CaptureUiOutcome result;
    try{
        EvidenceWriter evidence(RecalibrationReviewRoot(),NewRunId(),"wpd-recalibration-pair");
        evidence.RecordState("pair","BothLiveViewsClosed");
        const auto held=CaptureWindowPair(ids,deadline,evidence);
        SetWindowCaptureHoldStatus(result,held);
        if(!held.capture)return result;
        const auto& pair=*held.capture;
        const auto& a=pair.originals[0];const auto& b=pair.originals[1];
        const auto verified=[](const VerifiedStillOriginal& original){return original.success && original.published && !original.sha256.empty() && original.bytes>0;};
        auto& shot_facts=record->shot_end;
        shot_facts.originals_verified=pair.published && verified(a) && verified(b);
        shot_facts.past_deadline=(pair.shutter_dispatched[0] || pair.shutter_dispatched[1]) && Clock::now()>=deadline;
        shot_facts.camera_complete=!shot_facts.past_deadline && !pair.holds[0].shutter_uncertain && !pair.holds[1].shutter_uncertain && pair.complete;
        shot_facts.hold_up=!result.hold_status.empty();
        record->hold_status=result.hold_status;
        if(!shot_facts.originals_verified){RecordIncompletePair(result,pair);throw std::runtime_error(pair.error);}
        // Both originals are saved and verified: the record is kept whatever the end, so that a drawing pair that only the deadline or a hold
        // stopped can be composed.
        record->run_root=evidence.RunRoot();record->originals={a.path,b.path};record->sha={a.sha256,b.sha256};record->measured_at_utc=RecalibrationUtcNow();
        record->pair_id=evidence.RunId();
        result.originals={a.path,b.path};
        const auto shot_end=a0::phase0::experimental::RecalibrationCaptureEndOf(shot_facts);
        if(shot_end==a0::phase0::experimental::RecalibrationCaptureEnd::stopped_after_originals){
            result.capture.closed=a.closed && b.closed;result.pair_originals_published=true;result.camera_deadline_passed=shot_facts.past_deadline;
            try{evidence.RecordState("pair","OriginalsSavedStoppedAfterOriginals");}catch(const std::exception&){}
            Log(std::string("recalibration_capture_saved=1 originals_saved=2 composite=0 settings_written=0 stopped_after_originals=1 deadline=")+
                (shot_facts.past_deadline?"1":"0")+" hold="+(shot_facts.hold_up?"1":"0"));
            return result;
        }
        if(shot_end!=a0::phase0::experimental::RecalibrationCaptureEnd::complete){
            // Not a pair to calibrate from: a pair that is not complete fails as it always did; a pair on the mat that the deadline or a hold
            // stopped, or a pair whose shutter may have gone without an answer, ends as a capture that is not complete (no job, no composite).
            if(!pair.complete){RecordIncompletePair(result,pair);throw std::runtime_error(pair.error);}
            Log(std::string("recalibration_capture_saved=0 originals_saved=2 composite=0 settings_written=0 deadline=")+(shot_facts.past_deadline?"1":"0")+
                " hold="+(shot_facts.hold_up?"1":"0"));
            return result;
        }
        result.capture={true,true,a.path,a.bytes,a.sha256,{}};
        try{evidence.RecordState("pair","OriginalsSavedForRecalibration");}catch(const std::exception&){}
        Log("recalibration_capture_saved=1 originals_saved=2 composite=0 settings_written=0");
    }catch(const std::exception& error){
        const auto summary=ErrorSummary(error);
        result.capture.success=false;result.capture.error=summary;
        Log("recalibration_capture_failure: "+summary);
    }
    return result;
}
// The capture the next AdvanceCapture starts is a calibration's when the guide's button asked for it.
std::shared_ptr<RecalibrationCaptureRecord> RecalibrationCaptureFor(int index){
    if(index!=2 || recal_ui.phase!=RecalPhase::capturing || !recal_ui.capture)return nullptr;
    capture_status=WidenUtf8(a0::phase0::experimental::RecalibrationCaptureRunningStatus());
    recal_ui.capture->shot_end.drawing=!recal_ui.capturing_mat;   // the one-pair shot is the drawing's (the flow's capturing_drawing)
    return recal_ui.capture;
}

// ---- The job ----
// An outcome for a run that could not be made at all (a failure of this window's, not of the computation). Nothing is offered.
a0::phase0::experimental::RecalibrationJobOutcome RecalibrationFailedOutcome(const char* code){
    using namespace a0::phase0::experimental;
    RecalibrationJobOutcome outcome;
    outcome.verdict=RecalibrationVerdict::unusable;
    outcome.findings.push_back({FindingClass::rejected,code,""});
    outcome.screen_lines=RecalibrationScreenLines(outcome.verdict,outcome.findings,outcome.facts);
    return outcome;
}
a0::phase0::experimental::RecalibrationJobRequest MakeRecalibrationRequest(const RecalibrationCaptureRecord& record,const RecalibrationCaptureRecord* mat=nullptr){
    a0::phase0::experimental::RecalibrationJobRequest request;
    if(mat){
        a0::phase0::experimental::RecalibrationMatPair pair;
        pair.original_a=mat->originals[0];pair.original_b=mat->originals[1];
        pair.sha_a=mat->sha[0];pair.sha_b=mat->sha[1];
        pair.pair_id=mat->pair_id;pair.measured_at_utc=mat->measured_at_utc;
        request.mat_pair=std::move(pair);
    }
    request.original_a=record.originals[0];request.original_b=record.originals[1];
    request.sha_a=record.sha[0];request.sha_b=record.sha[1];   // the capture's own hashes: the job checks the files against them
    request.pair_id=record.pair_id;
    request.measured_at_utc=record.measured_at_utc;
    request.settings_folder=RecalibrationSettingsFolder();
    request.staging_folder=record.run_root/"recalibration";
    request.hash=[](const std::vector<unsigned char>& bytes){return a0::phase0::Sha256Hex(bytes);};
    request.live_view_stopped=LiveStoppedAndClosed(); // the job refuses to run otherwise
    request.now=std::chrono::system_clock::now();
    request.computation=recal_ui.computation;
    request.on_stage=[](a0::phase0::experimental::RecalibrationStage stage,double seconds){
        std::lock_guard lock(recal_ui.stage_mutex);recal_ui.stage=stage;recal_ui.stage_at=seconds;
    };
    return request;
}
void StartRecalibrationJob(const std::shared_ptr<RecalibrationCaptureRecord>& record,const std::shared_ptr<RecalibrationCaptureRecord>& mat=nullptr){
    auto& r=recal_ui;
    auto request=MakeRecalibrationRequest(*record,mat.get());
    r.stop=std::stop_source{};request.stop=r.stop.get_token();
    r.abort_requested=false;r.action=RecalAction::none;r.note.clear();r.outcome.reset();
    {std::lock_guard lock(r.stage_mutex);r.stage.reset();r.stage_at=0;}
    r.job_began=Clock::now();++r.jobs_started;r.phase=RecalPhase::computing;
    capture_status=WidenUtf8(a0::phase0::experimental::RecalibrationComputingStatus());
    Log(std::string("recalibration_ui job_started=1 mat_pair=")+(request.mat_pair?"1":"0")+" live_stopped="+(request.live_view_stopped?"1":"0")+" camera_operations=0 settings_written=0");
    // Everything that can come out of the job is caught on its own thread: the job reports its failures as outcomes, and what it throws for
    // a caller's mistake (no hash provider, a time that is not a time, an empty path) becomes an outcome that offers nothing.
    r.job=std::async(std::launch::async,[request=std::move(request),runner=r.runner]() mutable{
        try{return runner?runner(request):a0::phase0::experimental::RunRecalibrationJob(request);}
        catch(const std::exception& error){
            auto outcome=RecalibrationFailedOutcome("job-failed");
            outcome.log_lines.push_back("recalibration_ui job_exception="+ErrorSummary(error)+" settings_written=0");
            return outcome;
        }
        catch(...){
            auto outcome=RecalibrationFailedOutcome("job-failed");
            outcome.log_lines.push_back("recalibration_ui job_exception=unknown settings_written=0");
            return outcome;
        }
    });
}
void RecalibrationResumeLive();
// `written_revision_sha256`: the revision that the decision wrote (empty: nothing was written), the revision that the composite is expected to be
// made with (otherwise the condition that the drawing's shot was taken under).
void RecalibrationStartDecidedComposite(std::string written_revision_sha256=std::string{});
// Called from AdvanceCapture when a capture ended. Returns true when it was the calibration's capture and the job was started (or, for the first
// shot of the mat's calibration, kept and the guide is back; or, for a drawing pair that only the deadline or a hold stopped, its composite was
// started); false leaves the capture to the code of the pair capture (a failure keeps its handling: no retry, no restart).
// How the shot ended is the judgement that the camera program makes too (RecalibrationCaptureEndOf), on the facts the worker read from the pair.
bool RecalibrationTakeCapture(const CaptureUiOutcome& result){
    namespace rflow=a0::phase0::experimental;
    auto& r=recal_ui;
    if(r.phase!=RecalPhase::capturing || !r.capture)return false;
    const auto record=std::move(r.capture);r.capture.reset();
    const auto state=RecalibrationFlowStateOfWindow();   // before anything changes: the stage says which shot this was
    const rflow::RecalibrationHostFacts no_facts{};
    const auto ended=[&](rflow::RecalibrationCaptureEnd end){
        return rflow::RecalibrationFlowApply(state,rflow::RecalibrationFlowEvent::CaptureFinished(end),no_facts);
    };
    auto facts=record->shot_end;
    facts.stopped=closing;
    const auto shot_end=rflow::RecalibrationCaptureEndOf(facts);
    if(closing){RecalibrationAdoptFlowState(ended(rflow::RecalibrationCaptureEnd::failed).next);return false;}
    if(shot_end==rflow::RecalibrationCaptureEnd::failed ||
        (shot_end==rflow::RecalibrationCaptureEnd::complete && !(result.capture.success && result.capture.closed))){
        RecalibrationAdoptFlowState(ended(rflow::RecalibrationCaptureEnd::failed).next);r.note.clear();
        Log("recalibration_ui capture_failed=1 job_started=0 settings_written=0");
        return false;
    }
    review_visible=false;
    if(a0::phase0::experimental::recalibration_job_detail::IsInsideFolder(record->run_root,RecalibrationSettingsFolder())){
        // The record of a run must not stand among the settings (a reader of the revisions would refuse the whole chain). Nothing is run.
        // This window shows the result screen for it without a job, so it sets the stage itself.
        r.outcome=RecalibrationFailedOutcome("job-failed");r.thumbnail={};r.crops={};r.note.clear();r.action=RecalAction::none;r.mat.reset();
        r.capturing_mat=false;r.phase=RecalPhase::result;
        capture_status=WidenUtf8(rflow::RecalibrationInsideSettingsText());
        Log("recalibration_ui staging_inside_settings=1 job_started=0 settings_written=0");
        return true;
    }
    if(shot_end==rflow::RecalibrationCaptureEnd::stopped_after_originals){
        // ADR-0050 (d), as the camera program does it: both originals of the drawing's pair are verified and only the deadline or a hold stands.
        // Nothing is calculated; the pair is composed with the condition in force (the decided pair's composite) and shown with the warnings of a
        // pair capture. The flow rests in `composing`, which this window does not rest in: it is back at rest while the composite is made, and
        // Live is not started again (the person starts it, as after a pair capture that a deadline or a hold stopped).
        const auto step=ended(rflow::RecalibrationCaptureEnd::stopped_after_originals);
        RecalibrationAdoptFlowState(step.next);   // the pair on the mat is dropped
        r.phase=RecalPhase::idle;r.capturing_mat=false;r.mat.reset();r.note.clear();r.action=RecalAction::none;r.outcome.reset();
        if(!result.capture.closed){capture_restart_blocked=true;all_sessions_passed=false;}
        record->stopped_after_originals=true;
        r.drawing=record;
        capture_status=WidenUtf8(rflow::RecalibrationNotCalibratedText(true));
        Log(std::string("recalibration_ui stopped_after_originals=1 job_started=0 settings_written=0 deadline=")+(facts.past_deadline?"1":"0")+
            " hold="+(facts.hold_up?"1":"0"));
        if(step.effects.compose_pair)RecalibrationStartDecidedComposite();
        if(step.effects.resume_live)RecalibrationResumeLive();
        return true;
    }
    const auto step=ended(rflow::RecalibrationCaptureEnd::complete);
    if(step.effects.keep_mat_pair){
        // The first shot of the mat's calibration: the pair is kept, Live starts again, and the guide asks for the drawing.
        r.mat=record;
        RecalibrationAdoptFlowState(step.next);r.note.clear();r.action=RecalAction::none;
        Log("recalibration_ui mat_shot_saved=1 originals_saved=2 composite=0 job_started=0 settings_written=0");
        if(step.effects.resume_live)RecalibrationResumeLive();
        capture_status=WidenUtf8(rflow::RecalibrationMatSavedStatus());
        return true;
    }
    std::shared_ptr<RecalibrationCaptureRecord> mat;
    if(step.effects.job_uses_mat_pair)mat=r.mat;
    RecalibrationAdoptFlowState(step.next);   // the job takes the pair on the mat: the flow no longer holds it
    r.drawing=record;                          // the pair that a decision composes
    StartRecalibrationJob(record,mat);
    return true;
}
// Called from WM_CLOSE: a job in progress is asked to stop (the window waits for it to end).
void RecalibrationOnClose(){
    if(recal_ui.job.valid())recal_ui.stop.request_stop();
}
void RecalibrationResumeLive(){
    if(closing)return;
    if(preview_restart_override)preview_restart_override();else StartPreview();
}

// ---- The buttons' commands (each checks its conditions again; the button's state is not trusted) ----
void RecalibrationOpenGuide(){
    auto& r=recal_ui;
    const auto step=RecalibrationOpenStep();
    if(!step.accepted){Log("recalibration_ui guide_refused=1");return;}
    review_visible=false;RecalibrationAdoptFlowState(step.next);r.note.clear();r.action=RecalAction::none;
    capture_status=WidenUtf8(a0::phase0::experimental::RecalibrationGuideOpenedStatus());
    Log("recalibration_ui guide_opened=1 camera_operations=0 settings_written=0");
}
enum class RecalShot {plain,mat_first,mat_second};
void RecalibrationStartCapture(RecalShot shot=RecalShot::plain){
    namespace rflow=a0::phase0::experimental;
    auto& r=recal_ui;
    if(r.phase!=RecalPhase::guide || r.action!=RecalAction::none)return;
    // The flow judges the shot: the second shot needs the first, the others need that there is none, and the order of what is refused is its own.
    const auto state=RecalibrationFlowStateOfWindow();
    const auto wanted=shot==RecalShot::plain?rflow::RecalibrationShot::single:shot==RecalShot::mat_first?rflow::RecalibrationShot::mat:rflow::RecalibrationShot::drawing;
    const auto step=rflow::RecalibrationFlowApply(state,rflow::RecalibrationFlowEvent::Shoot(wanted,state.flow_serial),RecalibrationFlowFacts(true));
    if(!step.accepted){
        switch(step.refusal){
        case rflow::RecalibrationRefusal::no_condition:r.note=WidenUtf8(rflow::RecalibrationNoConditionNote());break;
        case rflow::RecalibrationRefusal::live_not_running:r.note=WidenUtf8(rflow::RecalibrationLiveNotRunningNote());break;
        case rflow::RecalibrationRefusal::capture_running:
            r.note=WidenUtf8(rflow::RecalibrationOtherCaptureNote());Log("recalibration_ui capture_refused=1");break;
        default:break;   // a shot that this stage does not offer: nothing happens
        }
        return;
    }
    r.note.clear();
    RequestCapture(2,&r.note);
    if(!capture_pending){
        if(r.note.empty())r.note=L"いまは撮影できません（Cの映像が新しくなるまで待って、もう一度押してください）。";
        Log("recalibration_ui capture_refused=1");return;
    }
    r.capture=std::make_shared<RecalibrationCaptureRecord>();
    RecalibrationAdoptFlowState(step.next);
    capture_status=WidenUtf8(rflow::RecalibrationCapturePreparingStatus());
    Log(std::string("recalibration_ui capture_requested=1 both_live_stop_required=1 mat_shot=")+(shot==RecalShot::plain?"0":shot==RecalShot::mat_first?"1":"2"));
}
bool HandleRecalibrationCommand(int id,WORD code,HWND control){
    if(code!=BN_CLICKED)return false;
    auto& r=recal_ui;
    if(id==kRecalEnterId && control==recal_enter_button){RecalibrationOpenGuide();return true;}
    if(id<kRecalFlowFirstId || id>=kRecalFlowFirstId+kRecalFlowCount)return false;
    const int index=id-kRecalFlowFirstId;
    if(control!=recal_flow_buttons[index])return false;
    namespace rflow=a0::phase0::experimental;
    // A decision is judged by the flow when it is pressed and carried out by the next tick (RecalibrationDecide); until then every button is off.
    const auto decide=[&](rflow::RecalibrationDecision decision,RecalAction action){
        if(r.action!=RecalAction::none)return;
        const auto state=RecalibrationFlowStateOfWindow();
        if(rflow::RecalibrationFlowApply(state,rflow::RecalibrationFlowEvent::Decide(decision,state.flow_serial,state.outcome_id),RecalibrationFlowFacts(false)).accepted)
            r.action=action;
    };
    switch(index){
    case kRecalStart:RecalibrationStartCapture();break;
    case kRecalMatFirst:RecalibrationStartCapture(RecalShot::mat_first);break;
    case kRecalMatSecond:RecalibrationStartCapture(RecalShot::mat_second);break;
    case kRecalGuideQuit:{
        const auto state=RecalibrationFlowStateOfWindow();
        const auto step=rflow::RecalibrationFlowApply(state,rflow::RecalibrationFlowEvent::Leave(state.flow_serial),RecalibrationFlowFacts(false));
        if(step.accepted){
            const bool had_mat=state.mat_held;
            RecalibrationAdoptFlowState(step.next);r.note.clear();
            capture_status=WidenUtf8(rflow::RecalibrationLeftText(had_mat));
            Log(std::string("recalibration_ui guide_closed=1 mat_dropped=")+(had_mat?"1":"0"));
        }
        break;
    }
    case kRecalAbort:{
        const auto state=RecalibrationFlowStateOfWindow();
        const auto step=rflow::RecalibrationFlowApply(state,rflow::RecalibrationFlowEvent::Abort(state.flow_serial),RecalibrationFlowFacts(false));
        if(step.accepted){
            r.abort_requested=step.next.abort_requested;
            if(step.effects.request_stop)r.stop.request_stop();
            Log("recalibration_ui abort_requested=1");
        }
        break;
    }
    case kRecalUse:decide(rflow::RecalibrationDecision::use,RecalAction::use);break;
    case kRecalUseUnchecked:decide(rflow::RecalibrationDecision::use_unchecked,RecalAction::use_unchecked);break;
    case kRecalRetake:decide(rflow::RecalibrationDecision::retake,RecalAction::retake);break;
    case kRecalQuit:decide(rflow::RecalibrationDecision::quit,RecalAction::quit);break;
    default:return false;
    }
    return true;
}

// ---- Every tick: the job's end, and the decision ----
void RecalibrationEndOfJob(){
    using namespace a0::phase0::experimental;
    auto& r=recal_ui;
    RecalibrationJobOutcome outcome;
    try{outcome=r.job.get();}
    catch(const std::exception& error){
        // The job reports its failures as outcomes; an exception here is a programming error. Nothing was written.
        outcome=RecalibrationJobOutcome{};
        outcome.findings.push_back({FindingClass::rejected,"job-failed",""});
        outcome.verdict=RecalibrationVerdict::unusable;
        outcome.screen_lines=RecalibrationScreenLines(outcome.verdict,outcome.findings,outcome.facts);
        Log("recalibration_ui job_exception="+ErrorSummary(error)+" settings_written=0");
    }
    for(const auto& text:outcome.log_lines)Log(text);
    if(closing){r.phase=RecalPhase::idle;return;}
    // A job that has ended is the end of the computation, whatever stage the field says: the flow is told so.
    auto computing=RecalibrationFlowStateOfWindow();
    computing.phase=RecalibrationPhase::computing;
    const auto step=RecalibrationFlowApply(computing,RecalibrationFlowEvent::JobFinished(outcome.verdict,RecalibrationUnverifiedKindOf(outcome.verdict,outcome.findings)),RecalibrationHostFacts{});
    if(step.effects.discard_outcome){
        // The person stopped it: whatever the job came to is not shown and nothing is kept.
        RecalibrationAdoptFlowState(step.next);r.outcome.reset();
        Log("recalibration_ui aborted=1 settings_written=0");
        if(step.effects.resume_live)RecalibrationResumeLive();
        capture_status=WidenUtf8(RecalibrationAbortedText()+RecalibrationLiveResumedText());
        return;
    }
    r.outcome=std::move(outcome);r.note.clear();
    PrepareRecalibrationPictures();
    RecalibrationAdoptFlowState(step.next);
    Log(std::string("recalibration_ui result verdict=")+std::string(RecalibrationVerdictCode(r.outcome->verdict))+" offered="+(r.outcome->ready?"1":"0")+
        " camera_operations=0 settings_written=0");
    capture_status=WidenUtf8(RecalibrationResultReadyStatus());
}
// What the person's press stored, as the flow's decision (none for no decision).
std::optional<a0::phase0::experimental::RecalibrationDecision> RecalibrationDecisionOf(RecalAction action){
    namespace rflow=a0::phase0::experimental;
    switch(action){
    case RecalAction::use:return rflow::RecalibrationDecision::use;
    case RecalAction::use_unchecked:return rflow::RecalibrationDecision::use_unchecked;
    case RecalAction::retake:return rflow::RecalibrationDecision::retake;
    case RecalAction::quit:return rflow::RecalibrationDecision::quit;
    case RecalAction::none:
    case RecalAction::abort:break;
    }
    return std::nullopt;
}
// ---- The decided pair (the flow's compose_pair, ADR-0050 (d)) ----
// The position that the decided pair is given: the one rule that the camera program's decided composite uses (DecidedPairPosition). The position that
// C was drawn with when the pair of the drawing was asked for, as long as the condition in force is the one it was drawn under; a condition that was
// replaced meanwhile, which is a calibration that was used, drops that position, a position set by hand with it, and the pair is made with the new
// condition's own position, as a capture made right after the condition changed is. "Quit", a result that cannot be used and a confirmation that
// wrote nothing leave the condition as it was: the position is given as it was.
std::optional<a0::m2::experimental::ConfirmedPosition> RecalibrationDecidedPosition(const RecalibrationCaptureRecord& record,
    const a0::m2::experimental::FixedCompositeSelection& selection){
    namespace m2e=a0::m2::experimental;
    const auto* condition=selection.loaded?std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded):nullptr;
    return a0::phase0::experimental::DecidedPairPosition(record.condition_sha256,record.position,condition);
}
// After a decision to use the calibration, and after "quit", the pair of the drawing is composed with the condition in force, the way a pair
// capture composes its pair (ComposeWindowPair), and shown as a capture's result. The condition is the one the settings folder holds when the
// composing starts: the new revision after a confirmation that was written, the earlier one otherwise. The geometry is the one the pair was
// asked for with and the position is RecalibrationDecidedPosition's. No camera is asked and nothing is written but the composite and its report
// under the run of the pair.
CaptureUiOutcome ComposeDecidedRecalibrationPair(const RecalibrationCaptureRecord& record,const std::filesystem::path& condition_file,
    const std::optional<ComposeMark>& compose_mark=std::nullopt,const std::string& written_revision_sha256=std::string{}){
    namespace m2e=a0::m2::experimental;
    CaptureUiOutcome result;
    result.originals=record.originals;
    if(record.stopped_after_originals){
        // A drawing pair that only the deadline or a hold stopped: the row of the calibration that was not made, the deadline's warning and the
        // words of the hold, as the camera program's composite of such a pair says them (the rows `calibration`, capture-deadline, the hold notice).
        result.calibration_note=a0::phase0::experimental::RecalibrationNotCalibratedText(false);
        result.camera_deadline_passed=record.shot_end.past_deadline;
        result.hold_status=record.hold_status;
    }
    const auto review_directory=record.run_root/"review";
    try{
        const auto selection=m2e::SelectFixedComposite(condition_file,[](const std::vector<unsigned char>& bytes){return a0::phase0::Sha256Hex(bytes);});
        const bool survives_deadline=selection.loaded && std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded)!=nullptr;
        // The geometry that the pair was asked for with: a pair capture gets it from the same place, and no pair of a calibration is without one.
        if(!record.geometry)throw std::logic_error("a calibration pair without the geometry of its shot");
        // The deadline of this composite is the sample's window (the camera program's decided composite uses the same), and the registered
        // composite is not stopped by it: survives_deadline is the pair capture's own value for a condition v3.
        m2e::StillReviewRequest request{record.originals[0],record.originals[1],review_directory,record.sha[0],record.sha[1],record.pair_id,*record.geometry,
            Clock::now()+a0::phase0::experimental::kRecalibrationSampleWindow};
        auto composed=ComposeWindowPair(selection,request,RecalibrationDecidedPosition(record,selection),survives_deadline);
        result.review=std::move(composed.review);result.composite_detail=composed.detail;
        if(!result.review){
            result.composite_skip=composed.skip;
            Log(std::string("recalibration_decided_composite skipped=1 reason=")+(composed.skip?std::string(m2e::FixedCompositeSkipCode(*composed.skip)):std::string("none"))+" camera_operations=0");
            return result;
        }
        result.pair_originals_published=true;
        // A pair made with a revision other than the one this flow expected (the one the decision wrote, otherwise the one C was drawn with)
        // names the revision it was made with. The Agent's decided composite says the same sentence (RecalibrationDecidedRevisionRow).
        if(const auto* in_force=survives_deadline?std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded):nullptr){
            const std::string& expected_revision=written_revision_sha256.empty()?record.condition_sha256:written_revision_sha256;
            if(const auto revision_line=a0::phase0::experimental::RecalibrationDecidedRevisionRow(expected_revision,in_force->file_sha256,
                in_force->condition.revision.sequence)){
                if(!result.calibration_note.empty())result.calibration_note+="\n";
                result.calibration_note+=*revision_line;
            }
        }
        result.capture={true,true,result.review->jpeg,std::filesystem::file_size(result.review->jpeg),result.review->sha256,{}};
        // A composite made on an unchecked calibration says so: on the row of its result, in the record of its run (the same state as a pair
        // capture's, ComposedOnUncheckedCalibration with the state's code) and in the log.
        if(survives_deadline && compose_mark && compose_mark->row){
            result.composed_on_unchecked=*compose_mark->row;
            if(!record.pair_id.empty() && record.run_root.filename()==std::filesystem::path(record.pair_id))try{
                EvidenceWriter evidence(record.run_root.parent_path(),record.pair_id,"wpd-recalibration-pair");
                evidence.RecordState("pair","ComposedOnUncheckedCalibration",{},compose_mark->state_code);
            }catch(const std::exception&){}
            Log("recalibration_decided_composite composed_on_unchecked=1 mark_state="+compose_mark->state_code+" camera_operations=0");
        }
        Log("recalibration_decided_composite saved=1 camera_operations=0");
    }catch(const std::exception& error){
        const auto reason=ClassifyCompositeFailure(error,false);
        result.review.reset();result.composite_skip.reset();
        result.composite_failure=reason;result.composite_cleanup=RemoveReportlessComposite(review_directory);
        Log("recalibration_decided_composite failed=1 reason="+std::string(CompositeFailureCode(reason))+" camera_operations=0");
        Log("recalibration_decided_composite_failure: "+ErrorSummary(error));
    }
    return result;
}
void RecalibrationStartDecidedComposite(std::string written_revision_sha256){
    auto& r=recal_ui;
    if(!r.drawing)return;
    const auto record=r.drawing;r.drawing.reset();
    const auto condition_file=RecalibrationSettingsFolder()/a0::m2::experimental::kFixedCompositeConditionName;   // read on this thread: the folder may change
    const auto compose_mark=RecalibrationComposeMarkRead();   // fixed here, with the condition's place: the revision in force when the composing begins
    r.decided_mark=compose_mark;
    ++r.decided_composites;
    r.composing=std::async(std::launch::async,[record,condition_file,compose_mark,written_revision_sha256,composer=r.decided_composer]{
        try{
            ComScope com;
            return composer?composer(*record):ComposeDecidedRecalibrationPair(*record,condition_file,compose_mark,written_revision_sha256);
        }catch(const std::exception& error){CaptureUiOutcome result;result.capture.error=ErrorSummary(error);return result;}
    });
}
// The decided pair is ready: its words go under the status of the decision, and its picture is the one that the window shows.
void RecalibrationShowDecidedPair(const CaptureUiOutcome& result){
    capture_status+=L"\n"+SavedCaptureStatus(result);
    if(!result.review)return;
    review_path=result.review->jpeg;
    const auto& thumbnail=result.review->thumbnail;
    review_pixels={thumbnail.width,thumbnail.height,{}};review_pixels.bytes.resize(static_cast<size_t>(thumbnail.width)*thumbnail.height*4);
    for(size_t i=0,j=0;i<thumbnail.bgr.size();i+=3,j+=4)std::copy_n(thumbnail.bgr.data()+i,3,review_pixels.bytes.data()+j);
    const auto seam_column=result.review->fixed_composite?std::optional<std::uint32_t>(result.review->fixed_composite->seam_column):
        result.review->fixed_composite_lens?std::optional<std::uint32_t>(result.review->fixed_composite_lens->seam_column):
        result.review->fixed_composite_registration?std::optional<std::uint32_t>(result.review->fixed_composite_registration->seam_column):std::nullopt;
    if(seam_column){
        const auto divisor=std::max(1u,(std::max(result.review->width,result.review->height)+1199)/1200);const auto column=*seam_column/divisor;
        if(column<thumbnail.width)for(unsigned y=0;y<thumbnail.height;++y){auto* pixel=review_pixels.bytes.data()+(static_cast<size_t>(y)*thumbnail.width+column)*4;pixel[0]=255;pixel[1]=0;pixel[2]=255;}
    }
    review_visible=true;review_calibrated=CompositeIsCalibrated(result);
}
void RecalibrationDecide(){
    using namespace a0::phase0::experimental;
    auto& r=recal_ui;
    const auto action=r.action;r.action=RecalAction::none;
    const auto decision=RecalibrationDecisionOf(action);
    if(!decision)return;
    // What a decision comes to is the flow's table (RecalibrationPlanOfDecision). This window carries out the writing, the composing of the decided
    // pair (the plan's compose_pair), the restart of Live and the words. It decides here whatever the stage says: a decision that was stored is
    // carried out, and the confirmation itself refuses a result that cannot be saved.
    const auto plan=RecalibrationPlanOfDecision(*decision);
    const RecalPhase rest=plan.ends_in==RecalibrationPhase::guide?RecalPhase::guide:RecalPhase::idle;
    if(plan.commit){
        if(!r.outcome){r.phase=RecalPhase::idle;return;}
        // Only the button for an unchecked calibration, pressed after the warning, carries the acknowledgement.
        RecalibrationConfirmOptions options;options.acknowledge_unverified=plan.acknowledge_unverified;
        RecalibrationConfirmResult confirmed;
        bool state_unknown=false;
        // The mark is placed by the confirmation, before the revision, and read back by the same reader as the camera program's: nothing is
        // remembered from the press. A write that ends in a failed read-back or an exception may still have put this candidate in force; the
        // session that starts below reads the condition and the mark again.
        try{
            confirmed=ConfirmRecalibration(*r.outcome,RecalibrationSettingsFolder(),
                [](const std::vector<unsigned char>& bytes){return a0::phase0::Sha256Hex(bytes);},options);
        }catch(const std::exception& error){
            // Something threw (memory, for one) possibly after the revision was written: what is in force is read again, not assumed.
            state_unknown=true;
            Log("recalibration_ui confirm_exception="+ErrorSummary(error)+" state_read_again=1");
        }
        for(const auto& text:confirmed.log_lines)Log(text);
        std::wstring message=state_unknown?WidenUtf8(RecalibrationWriteFailedText()):WidenUtf8(confirmed.message);
        const bool written=confirmed.written && !state_unknown;
        if(written)++r.confirmations_written;
        r.outcome.reset();r.thumbnail={};r.crops={};r.phase=rest;
        if(plan.compose_pair)RecalibrationStartDecidedComposite(written?confirmed.revision_sha256:std::string{});   // the pair of the drawing, with the condition in force now
        if(plan.resume_live)RecalibrationResumeLive();   // a new session reads the condition again: the screen then shows what is really in force
        message+=L" "+WidenUtf8(RecalibrationLiveResumedText());
        if(!written){
            // Not written, or not known to be: say which revision the session read.
            message+=fixed_source.loaded_v3?WidenUtf8(RecalibrationInForceSequenceText(fixed_source.loaded_v3->condition.revision.sequence)):
                WidenUtf8(RecalibrationInForceUnreadableText());
        }
        capture_status=message;
        return;
    }
    if(*decision==RecalibrationDecision::retake){
        // A result of the mat path goes back to the first shot of the mat: the drawing comes off and the mat alone is shot again.
        const bool mat_path=r.outcome && r.outcome->facts.mat_path;
        r.outcome.reset();r.thumbnail={};r.crops={};r.phase=rest;r.note.clear();
        if(plan.drop_mat_pair)r.mat.reset();
        r.drawing.reset();
        if(plan.resume_live)RecalibrationResumeLive();
        capture_status=WidenUtf8(RecalibrationRetakeStatus(mat_path));
        Log("recalibration_ui retake=1");
        return;
    }
    r.outcome.reset();r.thumbnail={};r.crops={};r.phase=rest;
    if(plan.compose_pair)RecalibrationStartDecidedComposite();   // the earlier calibration stays: the pair is composed with it
    if(plan.resume_live)RecalibrationResumeLive();
    capture_status=WidenUtf8(RecalibrationQuitText()+RecalibrationLiveResumedText());
    Log("recalibration_ui quit=1 settings_written=0");
}
void AdvanceRecalibration(){
    auto& r=recal_ui;
    if(r.composing.valid() && r.composing.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        const auto decided=r.composing.get();
        if(!closing)RecalibrationShowDecidedPair(decided);
    }
    if(r.job.valid() && r.job.wait_for(std::chrono::seconds(0))==std::future_status::ready){RecalibrationEndOfJob();return;}
    if(r.phase==RecalPhase::capturing && preview_joined && !capture_pending && !capture_future.valid() && !closing){
        // The capture was not started (a settings write held it, or the window was closing): the calibration did not begin.
        namespace rflow=a0::phase0::experimental;
        RecalibrationAdoptFlowState(rflow::RecalibrationFlowApply(RecalibrationFlowStateOfWindow(),
            rflow::RecalibrationFlowEvent::CaptureFinished(rflow::RecalibrationCaptureEnd::failed),rflow::RecalibrationHostFacts{}).next);
        r.capture.reset();
        Log("recalibration_ui capture_not_started=1 settings_written=0");
        return;
    }
    if(r.phase==RecalPhase::result && r.action!=RecalAction::none && !closing)RecalibrationDecide();
}
