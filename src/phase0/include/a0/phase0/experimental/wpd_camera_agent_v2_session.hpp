// The session of the stage 2 Camera Agent (`a0.camera-agent.wpd-dual.v2`): the two-camera Live View of stage 1 (WpdCameraAgentSession, which
// keeps starting, stopping and the workers exactly as they are), and the lanes of stage 2 beside it:
//   - the reading of the condition, once per accepted StartLive, from the settings folder (agent_stage2_condition.hpp);
//   - the position lane: one LiveRegistrationRuntime per Live session, configured as the development preview configures it (LiveRuntimeConfigFor)
//     and made with the machine of the session before, so that P, its source and its serial go on across sessions. The estimate of P from the
//     frames runs only when the host gave the entrance of the estimate (WpdAgentStage2Boundaries::live_estimate) and the condition has
//     registration.live: once when the first Live session starts, once after the condition changed, once per press of "自動調整"
//     (AskEstimate), and once more in the next session when Live stopped while one ran. The stage 2 build gives none and estimates nothing;
//   - the composite lane: C every 80 ms, drawn only with the plan baked for P, kept as a JPEG for the pipe (agent_stage2_composite.hpp);
//   - the hand lane (live_hand_lane.hpp, through agent_stage2_hand.hpp): a StepPosition is taken in with the serial of the picture the
//     person saw, waits and is added up as in the development preview, is checked by CheckHandStep on the condition's profile, and what it
//     came to is said in the band's handNotice row;
//   - the level rows: the body's level of each camera from the header of its frames, in the words of d810_level_text.hpp, renewed at most
//     once a second, with the mark spelled by the pipe agreement (agent_stage2_level.hpp);
//   - the rows of the band and the answer of compositeFrame.
// A Live session that runs on one camera (#460: the search at the start found one of the registered pair, AbsentAliases of stage 1 says which
// is missing) draws no joined picture and moves no position: the loop of C is stopped at once, the band says the one sentence of a session on
// one camera, the position steps are refused, the level row of the missing camera says it was not found, and the one-camera freeze gives the
// body that was found alone. P, its source, its serial and the amounts entered by hand are not touched; the estimate that the start asked for
// stays asked for, and runs once in the next session that has both cameras. A session with both cameras is unchanged in every answer.
// The v3 product session uses this live session, and the camera-free stage 2 host test drives it with the v2 dispatcher.
//
// Included inside the anonymous namespace of the host's main file, after wpd_camera_agent_session.hpp, with the host having included at file
// scope: agent_stage2_condition.hpp, agent_stage2_composite.hpp, agent_stage2_hand.hpp, agent_stage2_level.hpp and
// the v2 protocol types.
//
// Threads. The dispatcher calls every member except StopAndClose with its host lock held (the pipe thread and the tick). The composite lane
// has two threads of its own (the loop of C and the runtime's worker); they read the cameras through the stage 1 session's mutex, the runtime
// through its own, and nothing of this class besides the lane's configuration. The check of a hand step runs on a thread of its own and reads
// only what it took by value; its result is taken by the tick. The ending stops the lanes (C, the bake and the check of a hand step) before
// the workers of the cameras, and presses that waited are dropped with the development preview's sentence.

// The places where the stage 2 session meets the outside. The product passes AgentSettingsFolder(), the JPEG encoder of the Agent, the entrance of
// the estimate and the priority of the worker; a camera-free test passes a folder of its own, an encoder of its own, an entrance of its own when it
// estimates and, to draw with an S that the build does not have, a synthetic S.
struct WpdAgentStage2Boundaries {
    std::filesystem::path settings_folder;
    AgentCompositeJpegEncoder encoder;
    std::optional<LiveViewMaps> view_maps;
    a0::m2::experimental::FixedCompositeSha256 hash{a0::m2::experimental::FixedCompositeBytesSha256};
    std::chrono::milliseconds composite_period{kAgentCompositePeriod};
    // A camera-free test only: called by each check of a hand step inside the gate, before the check runs (it may hold the check there). The
    // product leaves it empty.
    std::function<void()> check_hold;
    // A camera-free test only: finds the overlap rows of a plan in place of LiveCompositeOverlapOf, so that a test can make the search fail or
    // count it. The product leaves it empty.
    std::function<std::shared_ptr<const LiveCompositeOverlapRows>(const FixedPreviewPlan&)> overlap_of;
    // The entrance of the estimate of the live C. Only the Agent's main gives the real one; this header never names it. Empty: nothing is ever
    // estimated and the Agent has no button "自動調整" (its sentences do not name it), as the stage 2 build.
    LiveEstimatorEntrance live_estimate;
    // Runs the worker of the live registration at the host's priority (AgentWorkerRun). Empty: as started.
    AgentWorkerRun live_worker_run;
    // The record of the placement of the two cameras (the reader and the writer of the record store behind a trusted root). The product's main
    // gives them; empty: there is never a record, and a placement that was changed is not kept for the next start.
    AgentRigLayoutReader rig_layout_reader;
    AgentRigLayoutWriter rig_layout_writer;
    // The maker of the condition of a placement that is not the condition's own (the calibration's library). Empty: such a placement is not
    // drawn (layout_uncovered); the cameras go on.
    AgentProvisionalConditionMaker provisional_condition;
};

// The placement of the two cameras as the session says it, for the answer to `rigLayout` and for the judgement of the press that changes it.
struct AgentRigView {
    a0::m2::experimental::RigPlacement placement;
    // The placement is the one the condition in force was calibrated for (a provisional condition, or none that can be made, says no).
    bool calibrated{true};
    // No composite can be made for the placement (the condition for it cannot be made).
    bool uncovered{false};
    // The record of the placement could not be read when it was read (the placement of the condition is used).
    bool record_unreadable{false};
    // The serial of the placement (1 at the start; one more for every change that was taken).
    std::uint64_t serial{1};
};

// What a change of the placement came to.
struct AgentRigChange {
    bool saved{false};
    std::uint32_t number{0};
    std::uint64_t serial{0};
};

// What the stage 2 session reads of a camera besides stage 1: the newest decoded pixels and the level of the newest frame with its history.
template<class Camera>
concept WpdAgentStage2Camera=WpdAgentLiveCamera<Camera> && requires(Camera& camera){
    camera.pixels.width;
    camera.pixels.height;
    camera.pixels.bytes;
    camera.level;
    camera.level_history;
};

// The sentences of the stage 2 session (fixed).
constexpr const char* kAgentStepReasonNotLive="ライブが動いている時だけ、位置を動かせます";
constexpr const char* kAgentStepReasonNoCondition="固定の合成条件を読めていないので、位置を動かせません";
constexpr const char* kAgentCompositeLiveStoppedText="ライブが止まっているので、つないだ映像は出ていません";
// The reason of a position step in a Live session that runs on one camera (#460): the shared sentence of a press that needs both cameras. The
// step's row and the press return it as a C string, so the view must end with a terminator.
constexpr const char* kAgentStepReasonOneCamera=capture_stage_text::kOneCameraPressReasonText.data();
static_assert(capture_stage_text::kOneCameraPressReasonText.data()[capture_stage_text::kOneCameraPressReasonText.size()]=='\0');

template<WpdAgentStage2Camera Camera,WpdAgentBackend Backend>
class WpdCameraAgentV2Session final {
public:
    explicit WpdCameraAgentV2Session(WpdAgentStage2Boundaries boundaries,Backend backend=Backend{},
        std::chrono::milliseconds close_budget=kAgentCloseBudget):
        boundaries_(std::move(boundaries)),base_(std::move(backend),close_budget){
        cover_gate_.hold=boundaries_.check_hold;
        LiveHandHost host;
        // The lane calls these from the host lock only (its check's thread takes copies of `log` and `redact`, which point at nothing of this
        // object).
        host.runtime=[this]{return runtime_;};
        host.drawn_plan=[this]{return lane_?lane_->DrawnPlan():nullptr;};
        host.stopping=[this]{return !lane_ || !lane_->Running() || !base_.LiveRunning();};
        host.closing=[this]{return closing_;};
        host.log=&WpdCameraAgentV2Session::LaneLog;
        host.redact=[](std::string_view text){return LiveLogSafeText(text);};
        host.live_stop_lost=[](unsigned presses){LaneLog("C agent_hand_lost_by_stop presses="+std::to_string(presses)+" quality_accepted=0");};
        // The Agent has the button "自動調整" only when an estimate is connected; without it the lane's refusals do not name it.
        host.estimate_button=static_cast<bool>(boundaries_.live_estimate);
        hand_=std::make_unique<LiveHandLane>(std::move(host));
    }
    WpdCameraAgentV2Session(const WpdCameraAgentV2Session&)=delete;
    WpdCameraAgentV2Session& operator=(const WpdCameraAgentV2Session&)=delete;
    ~WpdCameraAgentV2Session(){
        if(lane_)lane_->Join();
        hand_.reset();   // waits for a check that runs
    }

    // ---- what the dispatcher calls ----

    std::vector<std::string> RegisteredAliases(){return base_.RegisteredAliases();}
    // The registered cameras that the search at the start of the Live session did not find (#460), in the registered order: the stage 1
    // session's own answer, passed on as it is. Empty while no session runs and when both cameras were found. The stage 3 session reads the
    // judgements of its presses and its sentences from it; nothing here opens or sends anything.
    [[nodiscard]] std::vector<std::string> AbsentAliases(){return base_.AbsentAliases();}
    std::vector<WpdAgentV2StepSizeText> StepSizes(){
        std::vector<WpdAgentV2StepSizeText> sizes;
        for(const auto size:kWpdAgentV2StepSizes)sizes.push_back({size,AgentStepSizeText(HandStepSizeOf(size))});
        return sizes;
    }

    WpdAgentV2Answer<WpdAgentV2StatePayload> State(){
        const auto aliases=base_.RegisteredAliases();
        const auto absent=base_.AbsentAliases();
        auto first=base_.State();
        const auto* live=std::get_if<WpdAgentStatePayload>(&first);
        if(!live)return WpdAgentV2Rejection::AgentFailure;
        WpdAgentV2StatePayload state;
        state.cameras=live->cameras;
        // The row of StartLive says what Press does: stage 1's rule first, then the one rule of this session (LiveStartWaitReason).
        const char* start_wait=LiveStartWaitReason();
        for(const auto& press:live->presses){
            const bool start=press.press==WpdAgentPress::StartLive;
            if(start && press.allowed && start_wait)state.presses.push_back({WpdAgentV2Press::StartLive,false,start_wait});
            else state.presses.push_back({start?WpdAgentV2Press::StartLive:WpdAgentV2Press::StopLive,press.allowed,press.reason});
        }
        const char* step=StepRefusal();
        state.presses.push_back({WpdAgentV2Press::StepPosition,step==nullptr,step?step:""});
        state.composite=Composite();
        state.placement=Placement();
        const auto order=ConditionOrder();
        const auto inputs=LevelInputs(aliases.size());
        const auto now=LevelClock::now();
        if(level_rows_.size()!=aliases.size())level_rows_.assign(aliases.size(),AgentLevelRow{});
        for(std::size_t index=0;index<aliases.size();++index){
            const auto& row=level_rows_[index].At(inputs[index],now);
            WpdAgentV2LevelEntry entry;
            entry.alias=aliases[index];
            entry.position=WpdAgentV2PositionWord(aliases[index],aliases,order?&*order:nullptr,WpdAgentV2PositionWordKind::Camera);
            entry.mark=WpdAgentV2LevelMarkOf(row.mark);
            entry.text=row.text;
            // A camera that the search did not find has no frame to read a level from: its row says so (the shared sentence), whatever the
            // row's own state machine says.
            if(std::ranges::find(absent,aliases[index])!=absent.end()){
                entry.mark=WpdAgentV2LevelMark::None;
                entry.text=std::string(capture_stage_text::kCameraNotFoundText);
            }
            state.level.push_back(std::move(entry));
        }
        for(std::size_t index=1;index<aliases.size();++index){
            // The hand step moves the picture of the target, the right side of the placement, whichever body stands there (#463); the
            // pipe keeps the movable alias of hello, and the word names the picture that moves. With today's placement the body on the
            // right is this alias, so the word is the one of always.
            const bool sides=order && order->size()==2U && aliases.size()==2U && std::ranges::find(aliases,(*order)[1])!=aliases.end();
            const std::string& moved=sides?(*order)[1]:aliases[index];
            state.step_cameras.push_back({aliases[index],WpdAgentV2PositionWord(moved,aliases,order?&*order:nullptr,
                WpdAgentV2PositionWordKind::Video)});
        }
        return state;
    }

    // Called only by the judgement of a press (WpdAgentV2JudgePress), after the press id ledger and the rule of the reference camera. True: the
    // press is allowed now and was taken in. False: not allowed now; nothing changed.
    bool Press(const WpdAgentV2Request& request){
        switch(request.press){
        case WpdAgentV2Press::StartLive:
            // The session before has not ended completely: refused here, before stage 1 is asked, so that nothing is started (no starter, no
            // search for the bodies, no camera) and nothing waits inside the host lock for the check of a hand step (#457). The Agent does not
            // send the start again by itself; a person's next press is judged anew.
            if(LiveStartWaitReason()!=nullptr){
                if(LiveSessionsClosed())LaneLog(std::string("C agent_live_start_refused reason=previous-session-ending hand_busy=")+(hand_->Busy()?"1":"0")+
                    " lanes_ended="+(!lane_ || lane_->Quiescent()?"1":"0")+" quality_accepted=0");
                return false;
            }
            if(base_.Press(WpdAgentPress::StartLive))return false;
            BeginLanes();
            return true;
        case WpdAgentV2Press::StopLive:
            if(!RequestLiveStop())return false;
            if(lane_)lane_->RequestStop();
            return true;
        case WpdAgentV2Press::StepPosition:
            if(StepRefusal()!=nullptr)return false;
            NoteEstimatedPlacement();
            // What the lane does with it (waits, adds up, checks, refuses with a sentence) is said in the band; the press is taken in.
            (void)AgentHandPress(*hand_,HandButtonOf(request.direction),HandStepSizeOf(request.size),request.seen_serial);
            return true;
        }
        return false;
    }

    WpdAgentV2Answer<WpdAgentFramePayload> Frame(const std::string& alias){
        auto frame=base_.Frame(alias);
        if(const auto* refusal=std::get_if<WpdAgentRejection>(&frame)){
            if(*refusal==WpdAgentRejection::LiveViewFrameTooLarge)return WpdAgentV2Rejection::LiveViewFrameTooLarge;
            if(*refusal==WpdAgentRejection::LiveViewFrameUnavailable)return WpdAgentV2Rejection::LiveViewFrameUnavailable;
            return WpdAgentV2Rejection::AgentFailure;
        }
        return std::get<WpdAgentFramePayload>(frame);
    }

    // The newest picture of C, while Live runs and C is shown (both frames new). The same picture is answered until a new one is drawn.
    WpdAgentV2Answer<WpdAgentV2CompositeFramePayload> CompositeFrame(){
        if(!lane_ || !base_.LiveRunning())return WpdAgentV2Rejection::CompositeFrameUnavailable;
        const auto picture=lane_->ShownPicture();
        if(!picture)return WpdAgentV2Rejection::CompositeFrameUnavailable;
        WpdAgentV2CompositeFramePayload payload;
        payload.frame_number=picture->frame_number;
        payload.placement_serial=picture->placement_serial;
        payload.width=picture->width;
        payload.height=picture->height;
        payload.seam_column=picture->seam_column;
        payload.jpeg=picture->jpeg;
        return payload;
    }

    // The geometry of the picture of C that is shown now (its number, the serial of P, its size and the plan it was drawn with), while Live
    // runs. A point of that picture is read with it (#442). Empty: nothing is shown.
    [[nodiscard]] std::optional<AgentShownGeometry> ShownCompositeGeometry(){
        if(!lane_ || !base_.LiveRunning())return std::nullopt;
        return lane_->ShownGeometry();
    }

    // The overlap of the picture of C that is shown now (its number, the serial of P, its size, its seam column and the columns that both
    // cameras cover on each row), while Live runs (#454). The rows were found when the picture's plan was drawn; this copies them and measures
    // nothing. Empty: nothing is shown, or the picture shown has no overlap.
    [[nodiscard]] std::optional<AgentShownOverlap> ShownCompositeOverlap(){
        if(!lane_ || !base_.LiveRunning())return std::nullopt;
        return lane_->ShownOverlap();
    }

    void Tick(){
        base_.Tick();
        // The lanes stop when the session stops (a press, a failure, the end of the workers), not while the bodies are still being looked for.
        // The two are read under two locks, in this order: the state only goes from looking for the bodies to running and from running to
        // stopped, so a look that ends between the two reads is seen as running, never as stopped.
        // A session that runs on one camera (the search did not find the other) has no pair to join: the lane of C stops at once and draws
        // nothing, and the estimate that the start asked for stays asked for the next session that has both cameras (#460).
        if(lane_ && lane_->Running() && !BodiesBeingLookedFor() && (!base_.LiveRunning() || OneCameraSession()))lane_->RequestStop();
        NoteEstimatedPlacement();
        hand_->Advance();
    }

    // The ending: the lanes are asked to stop before the workers of the cameras.
    void RequestStop(){
        closing_=true;
        if(lane_)lane_->RequestStop();
        base_.RequestStop();
    }
    // Outside the host lock, once: no other call reaches the session any more. The loop of C and the bake end, the check of a hand step that
    // runs is waited for and what waited is dropped with its sentence, then the workers of the cameras stop.
    void StopAndClose(){
        if(lane_)lane_->Join();
        if(hand_->future.valid())hand_->future.wait();
        hand_->Advance();
        hand_->Advance();
        base_.StopAndClose();
    }

    struct StillView {
        std::array<std::wstring,2> ids;
        // Whether each registered camera was in the Live session when the view was frozen (#460): false for a camera that the search at the
        // start did not find, whose id is then empty. Always true for a pair capture, whose view is frozen only with both. The capture
        // carries it to the shutter steps, which open and send to no camera whose entry is false.
        std::array<bool,kAgentLiveCameraCount> present{true,true};
        AgentCondition condition;
        std::shared_ptr<const FixedPreviewPlan> drawn;
        std::optional<LivePlacementGrant> grant;
        std::shared_ptr<LiveRegistrationRuntime> runtime;
        unsigned unentered_presses{};
        // The estimate just before the shot decided no position (#467): the codes it was refused for, read when the view froze (the shot holds P,
        // so it is also what ApplyCapture keeps in the note). The result says it with the reason (LiveEstimateNotDecidedBeforeCaptureText).
        bool estimate_not_decided{false};
        std::vector<std::string> estimate_not_decided_reasons;
        // Set instead of drawn, grant and runtime when the condition is read and C is decided not to be drawn at the size of the frames: the
        // size and overlap that the capture is given (the development window's case "no picture by condition"). No position was frozen, so
        // the view has no runtime and the capture ends nothing on the position machine.
        std::optional<AgentUndrawableGeometry> no_picture;
    };
    enum class StillCloseProgress { waiting, closed, failed };
    // #426 (ADR-0044): a still capture may borrow the open sessions of the cameras instead of closing them and opening its own. The
    // workers of the cameras park at a frame boundary (the hold), the capture borrows the parked sessions (the loan) and gives them
    // back, and the sessions are then stopped and closed as a capture of today closes them. All of it is there only when the cameras
    // of this session carry the hand-over word (camera.Loan()): with any other camera every function below answers "not possible" and
    // touches nothing, so the capture closes the sessions first, as before. Host thread, under the host lock.
    static constexpr bool kStillLoan=requires(Camera& camera){camera.Loan();};
    //   waiting      the workers have not all parked, or the lanes and the check of a hand step have not ended
    //   held         every worker is parked with Live View on, and the lanes are ended: the sessions may be lent (TakeStillLoan)
    //   closed_path  the hold is over without a loan (a worker did not park in time, or Live View was off at the frame boundary) and
    //                the close of today has begun in its place: the caller goes on with PollStillClose, and the capture is taken
    //                with closed sessions
    //   live_ending  Live ends by itself (a failure, or a stop): nothing is closed by the capture; the caller polls PollLiveEnd
    enum class StillHoldProgress { waiting, held, closed_path, live_ending };
    enum class LiveEndProgress { waiting, closed, blocked };
    // How long the workers get to park. The lanes and the check of a hand step keep the wait of a close of today (the caller's).
    static constexpr std::chrono::seconds kStillHoldAckLimit{3};

    // Stage 3's future host calls these under its host lock. The displayed
    // plan and frame times are read from one composite publication.
    // With the condition read, a pair capture is taken when C is drawn (the plan in force is drawn with the position) and also when C is
    // decided not to be drawn at the size of the frames (UndrawableGeometry): the capture then composes at the geometry level that needs no
    // position, as in the development window. Not yet drawn, a position waiting to be baked and stale frames still wait.
    [[nodiscard]] bool CanFreezeStillView(){
        if(!StillTargets())return false;
        if(!condition_ || !condition_->Read())return true;
        const auto picture=lane_?lane_->CapturePicture(Clock::now()):std::nullopt;
        if(!picture)return CompositeUndrawableByCondition();
        return runtime_ && runtime_->DrawnWithPlacement(picture->plan);
    }

    // The condition is read and the lane has decided that C is not drawn at the size of the frames in the pass it last made (never true
    // before a pass, while C waits or is drawn, or when the frames are stale).
    [[nodiscard]] bool CompositeUndrawableByCondition() const {
        return condition_ && condition_->Read() && lane_ && lane_->UndrawableGeometry().has_value();
    }

    // Whether FreezeStillViewOneCamera can give its view now: the bodies that Live shows (both, or the one that the search found, #460) have a
    // fresh frame each. The drawn composite is not asked about (a one-camera capture composes nothing), unlike CanFreezeStillView.
    [[nodiscard]] bool CanFreezeStillViewOneCamera(){
        return StillTargetsOneCamera().has_value();
    }

    [[nodiscard]] std::optional<StillView> FreezeStillView(std::uint32_t seen_serial){
        auto ids=StillTargets();
        if(!ids)return std::nullopt;
        StillView view;
        view.ids=std::move(*ids);
        if(condition_)view.condition=*condition_;
        if(!view.condition.Read())return seen_serial==0?std::optional{std::move(view)}:std::nullopt;
        const auto picture=lane_?lane_->CapturePicture(Clock::now()):std::nullopt;
        if(!picture){
            // C is decided not to be drawn at the size of the frames: the view carries the condition and the geometry only. As in the
            // development window nothing of the position machine is begun (no grant, no runtime), the hand presses that wait are left as
            // they are and no press is counted as dropped. The v3 session has judged the serial that the person saw before this is called.
            const auto geometry=lane_?lane_->UndrawableGeometry():std::nullopt;
            if(!geometry)return std::nullopt;
            view.no_picture=geometry;
            return view;
        }
        if(!runtime_ || picture->serial!=seen_serial)return std::nullopt;
        const auto placement_before=runtime_->Status().placement;
        const auto hand_waited=placement_before.hand_wanted.has_value();
        auto begin=runtime_->BeginCapture(picture->plan,seen_serial);
        if(!begin.grant)return std::nullopt;
        try{
            if(placement_before.outcome==LivePlacementOutcomeKind::not_decided){
                view.estimate_not_decided=true;
                view.estimate_not_decided_reasons=placement_before.last_failure;
            }
            view.drawn=picture->plan;
            view.grant=std::move(begin.grant);
            view.runtime=runtime_;
            hand_->OnPairCaptureTaken(begin.dropped_pending,hand_waited);
            view.unentered_presses=hand_->capture_unentered_presses;
            return view;
        }catch(...){
            runtime_->EndCapture();
            throw;
        }
    }

    // The freeze of a one-camera capture: the bodies that Live shows (the same targets as FreezeStillView when both were found; only the one
    // that the search found otherwise, with `present` false and an empty id for the other, #460) and nothing of the position machine. It does
    // not stop P and reads neither the drawn plan nor a grant, so the view has no runtime (the capture ends nothing on it); the hand presses
    // that wait are dropped and counted, as the development window does for a one-camera capture. A check of a hand press that already runs
    // goes on.
    [[nodiscard]] std::optional<StillView> FreezeStillViewOneCamera(){
        auto targets=StillTargetsOneCamera();
        if(!targets)return std::nullopt;
        StillView view;
        view.ids=std::move(targets->ids);
        view.present=targets->present;
        hand_->DropWaitingForOneCamera();
        view.unentered_presses=hand_->capture_unentered_presses;
        return view;
    }

    // Not while a hold of the workers is open (#426): a hold ends by EndStillLoan or AbortStillLoan, which begin the close or the stop.
    [[nodiscard]] bool BeginStillClose(){
        if(still_closing_ || still_holding_ || !base_.LiveRunning())return false;
        still_closing_=true;
        still_stop_sent_=false;
        still_live_ending_=false;
        if(lane_)lane_->RequestStop();
        return true;
    }

    [[nodiscard]] StillCloseProgress PollStillClose(){
        if(!still_closing_)return StillCloseProgress::failed;
        if(!still_stop_sent_){
            if(lane_ && !lane_->Quiescent())return StillCloseProgress::waiting;
            if(hand_->future.valid() &&
                hand_->future.wait_for(std::chrono::seconds{0})!=std::future_status::ready)
                return StillCloseProgress::waiting;
            if(lane_)lane_->Join();
            hand_->Advance();
            if(!RequestLiveStop())return StillCloseProgress::failed;
            still_stop_sent_=true;
        }
        const auto reply=base_.State();
        const auto* state=std::get_if<WpdAgentStatePayload>(&reply);
        if(!state || std::ranges::any_of(state->cameras,[](const auto& camera){return camera.state==WpdAgentCameraState::Failed;}))
            return StillCloseProgress::failed;
        const bool stopped=state->cameras.size()==2 &&
            std::ranges::all_of(state->cameras,[](const auto& camera){return camera.state==WpdAgentCameraState::Stopped;});
        const bool closed=stopped && std::ranges::any_of(state->presses,[](const auto& press){
            return press.press==WpdAgentPress::StartLive && press.allowed;
        });
        return closed?StillCloseProgress::closed:StillCloseProgress::waiting;
    }

    // The end of a capture's still. A hold or a loan that is still open here (the capture ended on a way that did not end it) is ended
    // by the stop of Live, so that no worker stays parked after the capture.
    void EndStillClose() noexcept {AbortStillLoan();still_closing_=false;still_stop_sent_=false;still_live_ending_=false;}

    // Asks the worker of every camera of the running session to park at its next frame boundary, and the lanes to stop as a close does.
    // False: nothing is asked (the cameras carry no hand-over word, a close or a hold is under way, Live does not run, or a camera did not
    // take the request); what was asked is withdrawn and the caller takes the close of today.
    [[nodiscard]] bool BeginStillHold(){
        if constexpr(kStillLoan){
            if(still_closing_ || still_holding_ || !base_.LiveRunning())return false;
            bool asked=true;
            const bool running=base_.VisitRunningCameras([&](std::size_t,Camera& camera){
                if(asked && !camera.Loan().RequestHold())asked=false;
            });
            if(!running || !asked){
                ReleaseStillHold();
                return false;
            }
            still_holding_=true;
            still_held_=false;
            still_lent_=false;
            still_live_ending_=false;
            still_hold_limit_=Clock::now()+kStillHoldAckLimit;
            if(lane_)lane_->RequestStop();
            return true;
        }else return false;
    }

    // The wait for the hold. Sends nothing to a camera. A worker that parked has read the Live View state of its body at the frame
    // boundary; only "on" for every camera lets the sessions be lent. A hold that ends here without a loan begins the close of today.
    [[nodiscard]] StillHoldProgress PollStillHold(){
        if constexpr(kStillLoan){
            if(!still_holding_)return still_live_ending_?StillHoldProgress::live_ending:StillHoldProgress::closed_path;
            if(still_held_)return StillHoldProgress::held;
            bool ended=false,parked=true,live_on=true;
            const bool running=base_.VisitRunningCameras([&](std::size_t,Camera& camera){
                using Word=decltype(camera.Loan().State());
                using Before=decltype(camera.LoanBefore());
                if(camera.done.load() || camera.failed.load())ended=true;
                if(camera.Loan().State()!=Word::Held)parked=false;
                else if(camera.LoanBefore()!=Before::On)live_on=false;
            });
            if(!running || ended){
                // Live ends by itself. Nothing is given back: a worker that is asked or parked ends by the stop of its pair.
                still_holding_=false;
                still_live_ending_=true;
                LaneLog("C agent_still_hold result=live_ending quality_accepted=0");
                return StillHoldProgress::live_ending;
            }
            if(!parked){
                if(Clock::now()<still_hold_limit_)return StillHoldProgress::waiting;
                ReleaseStillHold();
                LaneLog("C agent_still_hold result=closed_path part=workers quality_accepted=0");
                return StillHoldToClose();
            }
            if(!live_on){
                // The workers stay parked: the stop of the close that follows ends them, and no frame is asked for in between.
                LaneLog("C agent_still_hold result=closed_path part=live_off quality_accepted=0");
                return StillHoldToClose();
            }
            if(lane_ && !lane_->Quiescent())return StillHoldProgress::waiting;
            if(hand_->future.valid() &&
                hand_->future.wait_for(std::chrono::seconds{0})!=std::future_status::ready)
                return StillHoldProgress::waiting;
            if(lane_)lane_->Join();
            hand_->Advance();
            still_held_=true;
            return StillHoldProgress::held;
        }else return StillHoldProgress::closed_path;
    }

    // Lends every parked session of the running session, after PollStillHold answered held. `visit(index, camera, token)` is called for
    // each camera with the token of its lend, with the mutex of the Live session held: true says that the visitor keeps the token and
    // gives the session back with it (camera.Loan().Return(token)); false, or an exception, gives that session back here at once. False:
    // not every session was lent and kept; the hold stays, the caller gives back what its visitor kept and ends the hold (EndStillLoan).
    template<class Visit>
    [[nodiscard]] bool TakeStillLoan(Visit&& visit){
        if constexpr(kStillLoan){
            if(!still_holding_ || !still_held_ || still_lent_)return false;
            bool lent=true;
            const bool running=base_.VisitRunningCameras([&](std::size_t index,Camera& camera){
                if(!lent)return;
                const auto token=camera.Loan().Lend();
                if(!token){lent=false;return;}
                bool kept=false;
                try{kept=visit(index,camera,*token);}catch(...){}
                if(!kept){
                    (void)camera.Loan().Return(*token);
                    lent=false;
                }
            });
            if(!running || !lent)return false;
            still_lent_=true;
            return true;
        }else{
            (void)visit;
            return false;
        }
    }

    // The end of a hold or of a loan by the close of today: the lanes are ended (or ending), the stop of Live is sent by PollStillClose
    // and the workers stop and close their sessions. It also withdraws a hold that was not answered yet. A session that is still lent
    // is not stopped under its borrower: its worker waits for the return. True: the close has begun (PollStillClose, EndStillClose).
    // False: there was no hold, or Live is ending by itself (PollLiveEnd).
    bool EndStillLoan() noexcept {
        if constexpr(kStillLoan){
            if(!still_holding_)return false;
            still_holding_=false;
            still_held_=false;
            still_lent_=false;
            try{
                if(BeginStillClose())return true;
            }catch(...){}
            still_live_ending_=true;
            return false;
        }else return false;
    }

    // The end of a hold or of a loan when the capture cannot go on (a failure of the host, the ending of the process): the stop of Live
    // is asked at once, as a press of the stop does, and no close of a still is under way afterwards. Nothing when no hold is open.
    void AbortStillLoan() noexcept {
        if constexpr(kStillLoan){
            if(!still_holding_)return;
            still_holding_=false;
            still_held_=false;
            still_lent_=false;
            bool stop_taken=false;
            try{stop_taken=RequestLiveStop();}catch(...){}
            try{if(lane_)lane_->RequestStop();}catch(...){}
            if(stop_taken)return;
            // The stop was not taken. When Live ends by itself the workers end with it; when it still runs they are given their sessions
            // back, so that none stays parked.
            bool running=false;
            try{running=base_.LiveRunning();}catch(...){}
            if(running)ReleaseStillHold();
        }
    }

    // Whether Live has ended by itself: no stop is sent by this call.
    [[nodiscard]] LiveEndProgress PollLiveEnd(){
        if constexpr(kStillLoan){
            if(base_.LiveBlocked())return LiveEndProgress::blocked;
            return base_.LiveWorkersIdle()?LiveEndProgress::closed:LiveEndProgress::waiting;
        }else return LiveEndProgress::closed;
    }

    // A hold was asked and is neither ended nor found over (PollStillHold decides).
    [[nodiscard]] bool StillHoldActive() const noexcept {return still_holding_;}
    // The hold found Live ending by itself, or the close of a hold could not begin because Live no longer runs (PollLiveEnd decides).
    [[nodiscard]] bool StillLiveEnding() const noexcept {return still_live_ending_;}

    // "自動に戻す" from the pipe (stage 3). False: not allowed now (no runtime or no lanes, or Live is not running); nothing was changed. True: taken, and what it
    // came to is said in the handNotice row (AgentHandReturnPress: the development preview's sentences, a stale picture judged as a hand step's is).
    [[nodiscard]] bool ReturnToAutomatic(std::uint32_t seen_serial){
        if(!base_.LiveRunning() || !runtime_ || !lane_ || OneCameraSession())return false;
        NoteEstimatedPlacement();
        AgentHandReturnPress(*hand_,seen_serial,runtime_->Status().placement.serial,EstimateConnected());
        return true;
    }

    // "自動調整" (the estimate button, #437) for the pipe of stage 3. False: not allowed now (Live is not running, no runtime or no lanes, or no estimate
    // can be asked for: EstimateAvailable); nothing was changed. True: taken, and what it came to is said in the handNotice row and in the state rows
    // (AgentHandEstimatePress: a stale picture judged as a hand step's is, then the development preview's button with the plan of the picture on the
    // pipe). A press while an estimate is asked for or runs is taken and adds nothing. Nothing is sent to a body: the estimate reads the frames that
    // the cameras already hold.
    [[nodiscard]] bool AskEstimate(std::uint32_t seen_serial){
        if(!base_.LiveRunning() || !lane_ || !EstimateAvailable() || OneCameraSession())return false;
        NoteEstimatedPlacement();
        (void)AgentHandEstimatePress(*hand_,seen_serial,runtime_->Status().placement.serial,lane_->DrawnPlan());
        return true;
    }
    // The host gave the entrance of the estimate (the Agent has the button "自動調整").
    [[nodiscard]] bool EstimateConnected() const {return static_cast<bool>(boundaries_.live_estimate);}
    // An estimate can be asked for in this session: the entrance was given, and the condition that was read has registration.live.
    [[nodiscard]] bool EstimateAvailable() const {return EstimateConnected() && runtime_ && runtime_->Enabled();}
    // The stage 3 session holds the frames of the estimate while one of its focus presses is reserved or runs (the host lock's thread): the
    // worker then finds no pair, so an estimate that is asked for waits and is kept. Nothing else changes: C is drawn, and a hand step and a
    // capture are judged as before. Never called in the standard build, which has no focus press.
    void HoldEstimateFrames(bool held) noexcept {estimate_frames_held_.store(held);}

    // The cameras of a running Live session that was not asked to stop, with the stage 1 session's lock held (the stage 1 session's
    // VisitRunningCameras). Opens nothing and sends nothing. The focus entrance of the stage 3 session reads and reserves a camera's
    // turn through it; the camera's own worker sends.
    template<class Visit>
    bool VisitRunningCameras(Visit&& visit){return base_.VisitRunningCameras(std::forward<Visit>(visit));}
    // The cameras of the present session, running, stopping or ended until the end is acknowledged (the stage 1 session's
    // VisitPresentCameras). Read only: the focus row reads the result of a press that stopped both cameras through it.
    template<class Visit>
    bool VisitPresentCameras(Visit&& visit){return base_.VisitPresentCameras(std::forward<Visit>(visit));}
    // The stage 1 session's LiveBlocked: the Live session was not confirmed closed, so no StartLive press is allowed again. Read only.
    [[nodiscard]] bool LiveBlocked() const {return base_.LiveBlocked();}
    // The stage 1 session's LiveWorkersIdle: no Live start, worker or close is under way. Read only; sends nothing.
    [[nodiscard]] bool LiveWorkersIdle() const {return base_.LiveWorkersIdle();}
    // Whether the camera sessions of the Live before are closed: stage 1's own judgment, whether it would allow a StartLive (its row of StartLive).
    // Stage 1 allows it only once every worker of the Live session was joined and every camera was confirmed closed (its Finish), with no close under
    // way, no mark of a stop or of a failed start and no start under way. It says nothing of the check of a hand step and of the lanes of C: they
    // hold no camera session (they read copies of frames through stage 1 and find none once the run is gone). The counterpart of the development
    // preview's LiveStoppedAndClosed(); "may start" is the different fact (StartLive's row, LiveStartWaitReason() as well). Read only; it takes
    // stage 1's mutex for a moment and sends nothing. For the refusal's log it is also the test whether stage 1 would have taken the press.
    [[nodiscard]] bool LiveSessionsClosed(){
        const auto reply=base_.State();
        const auto* state=std::get_if<WpdAgentStatePayload>(&reply);
        if(!state)return false;
        return std::ranges::any_of(state->presses,[](const auto& press){return press.press==WpdAgentPress::StartLive && press.allowed;});
    }
    // The session before has not ended completely, so StartLive is refused for now (the same decision as the state row and the press): the check of
    // a hand step still runs or waits, or the loop of C and the bake have not ended. Read only; it ends by itself and leaves no mark.
    [[nodiscard]] bool LiveStartWaitsForSessionEnd() const {return LiveStartWaitReason()!=nullptr;}

    // ---- read by a camera-free test ----
    [[nodiscard]] std::shared_ptr<LiveRegistrationRuntime> PositionRuntime() const {return runtime_;}
    // P as the machine of this session says it (source, serial, what waits). Empty: no runtime. The stage 3 session says the source
    // after-capture from here, which the v2 placement cannot.
    [[nodiscard]] std::optional<LivePlacementView> PlacementView() const {
        if(!runtime_)return std::nullopt;
        return runtime_->Status().placement;
    }
    // A result of a pair capture was put away (#453): the mark of the position machine that says so (LivePlacementMachine::MarkResultClosed), on
    // the machine of the runtime, or on the machine that the next session starts from when no runtime is left. Only a mark: nothing is asked
    // for, no position moves and nothing is sent. ClearPlacementResultClosed takes it off.
    void MarkPlacementResultClosed(){
        if(runtime_)runtime_->MarkResultClosed();
        else if(placement_carry_)placement_carry_->MarkResultClosed();
    }
    void ClearPlacementResultClosed(){
        if(runtime_)runtime_->ClearResultClosed();
        else if(placement_carry_)placement_carry_->ClearResultClosed();
    }
    // The stage 1 session's own answer for a frame (what Frame passes on).
    [[nodiscard]] WpdAgentAnswer<WpdAgentFramePayload> StageOneFrame(const std::string& alias){return base_.Frame(alias);}
    // A check runs, presses wait, or a position that a check accepted is not drawn yet.
    [[nodiscard]] bool HandBusy() const {return hand_->Busy() || hand_->queued_presses>0 || hand_->undrawn;}
    [[nodiscard]] std::optional<AgentCompositePicture> LastPicture() const {return lane_?lane_->Picture():std::nullopt;}

    // ---- the placement of the two cameras (#463) ----
    // The placement now, whether the condition in force was calibrated for it, and its serial. Reads the record once and, while no session has
    // read the condition after the last change, the condition once more (no log line, no lane); sends nothing and writes nothing.
    // After ForgetRigCondition the condition is read once more, so a revision that a calibration wrote is said without a start of Live.
    [[nodiscard]] AgentRigView RigView(){
        EnsureRigRecord();
        const AgentCondition& condition=(condition_ && condition_rig_serial_==rig_serial_ && !rig_condition_forgotten_)?*condition_:RigProbe();
        AgentRigView view;
        view.placement=condition.rig.placement;
        view.uncovered=condition.code==AgentConditionCode::layout_uncovered;
        view.calibrated=!condition.rig.provisional && !view.uncovered;
        view.record_unreadable=rig_record_.state==a0::m2::experimental::RigLayoutRecordState::unreadable;
        view.serial=rig_serial_;
        return view;
    }
    // The condition files may have changed on disk (a calibration wrote a new revision): RigView reads the condition again at its next call
    // instead of the copy it holds. Only the view of the placement is concerned: the condition in force of a running session, its lanes and its
    // log are left as they are, no session is begun or ended and nothing is sent. The next BeginLanesOrThrow reads the condition anyway.
    void ForgetRigCondition(){
        rig_probe_.reset();
        rig_condition_forgotten_=true;
    }
    // A revision of the condition was placed while Live View may run (#471: a position that a person kept as the calibration on the result
    // screen). The view of the placement reads the condition again, and when Live View runs the lanes of the session begin again, as at a
    // change of the placement (ChangeRig), so that the picture is drawn with the new revision without a stop and a start by hand. A start
    // that still looks for the bodies has read the condition already (StartLive begins the lanes at the press), so it begins them again
    // too: the two states are read in Tick's order. Nothing is sent to a camera and stage 1's session is left as it is. With Live View
    // stopped the next start reads the condition anyway.
    void ReloadCondition(){
        ForgetRigCondition();
        if((BodiesBeingLookedFor() || base_.LiveRunning()) && !OneCameraSession())BeginLanes();
    }
    // The state of each registered camera as stage 1 says it (the cameras of State(), without the rows, the composite and the level that
    // State() builds). Read only; it takes stage 1's mutex for a moment and sends nothing. Empty when stage 1 gives no state.
    [[nodiscard]] std::vector<WpdAgentCameraState> LiveCameraStates(){
        std::vector<WpdAgentCameraState> states;
        const auto reply=base_.State();
        const auto* live=std::get_if<WpdAgentStatePayload>(&reply);
        if(!live)return states;
        states.reserve(live->cameras.size());
        for(const auto& camera:live->cameras)states.push_back(camera.state);
        return states;
    }
    // The press of the host that changes the placement is taken: the record is written first (once; a failure leaves the placement as it is
    // here and the change is said as not kept), the serial moves, and when both cameras run the lanes are begun again for the new placement
    // exactly as StartLive begins them (the lane is waited for, the hand stage is closed, the runtime of the session goes, the condition is
    // read again with the placement given). The position machine is not carried by hand: the condition it draws with changed, so the machine
    // puts P back to the condition's position and its serial goes on from the number it had (a press made against the picture before is stale).
    // Nothing is sent to a camera. The caller has judged the press (wpd_agent_rig_layout_press.hpp). A swap and a turn of one camera or of both
    // come here alike: the record holds the counts with the sides, and the condition read again gives the counts the pictures are turned by.
    AgentRigChange ChangeRigLayout(const a0::m2::experimental::RigPlacement& next){
        namespace m2=a0::m2::experimental;
        EnsureRigRecord();
        AgentRigChange change;
        const std::uint32_t number=rig_record_.number+1;
        if(boundaries_.rig_layout_writer && rig_record_.state!=m2::RigLayoutRecordState::unreadable && number<=m2::kMaximumRigLayoutRecordNumber){
            try{
                change.saved=boundaries_.rig_layout_writer(number,m2::FormatRigLayoutRecord(m2::RigLayoutRecord{number,next}));
            }catch(...){
                change.saved=false;
            }
        }
        if(change.saved){
            rig_record_.state=m2::RigLayoutRecordState::read;
            rig_record_.number=number;
            rig_record_.placement=next;
        }
        rig_specified_=next;
        ++rig_serial_;
        rig_forget_condition_=true;
        rig_probe_.reset();
        change.number=rig_record_.number;
        change.serial=rig_serial_;
        // Whether a lane runs now does not decide it: a placement that could not be drawn left none, and the change back must read the condition again.
        if(base_.LiveRunning() && !OneCameraSession())BeginLanes();
        LaneLog("C rig_layout_changed "+m2::RigLayoutLogFields(next)+" number="+std::to_string(change.number)+" serial="+std::to_string(change.serial));
        return change;
    }
    // The loop of C and the bake run and were not asked to stop.
    [[nodiscard]] bool LanesRunning() const {return lane_ && lane_->Running();}
    // The newest level sample of each registered camera with its alias, in the order of the aliases (the host lock's thread). Empty for
    // a camera of no running session. The stage 3 session marks a tilt against the mat old by it; it makes no number.
    [[nodiscard]] std::vector<std::pair<std::string,std::optional<D810LevelSample>>> NewestLevelSamples(){
        std::vector<std::pair<std::string,std::optional<D810LevelSample>>> samples;
        for(const auto& alias:base_.RegisteredAliases())samples.emplace_back(alias,std::nullopt);
        (void)base_.VisitRunningCameras([&](std::size_t index,Camera& camera){
            if(index>=samples.size())return;
            std::lock_guard lock(camera.mutex);
            samples[index].second=camera.level;
        });
        return samples;
    }
    // The condition this session read when Live last started (empty before the first start). The stage 4 session reads its SHA-256 and revision.
    [[nodiscard]] std::optional<AgentCondition> ConditionInForce() const {return condition_;}

private:
    bool RequestLiveStop(){return !base_.Press(WpdAgentPress::StopLive);}

    // The hold is over without a loan: the close of today begins in the same press. When Live stopped running in between there is
    // nothing to close, and its own end is polled.
    StillHoldProgress StillHoldToClose(){
        still_holding_=false;
        if(BeginStillClose())return StillHoldProgress::closed_path;
        still_live_ending_=true;
        return StillHoldProgress::live_ending;
    }

    // Gives every session of the present Live session back to its worker: a parked worker goes on with its next frame, and a request
    // that was not answered is withdrawn. A session that is lent is left as it is.
    void ReleaseStillHold() noexcept {
        if constexpr(kStillLoan){
            try{
                (void)base_.VisitPresentCameras([](std::size_t,Camera& camera){(void)camera.Loan().Release();});
            }catch(...){}
        }
    }

    std::optional<std::array<std::wstring,2>> StillTargets(){
        std::array<std::wstring,2> ids;
        std::array<Clock::time_point,2> frames;
        const bool live=base_.VisitRunningCameras([&](std::size_t index,Camera& camera){
            if(index>=ids.size())return;
            std::lock_guard lock(camera.mutex);
            const auto alias=index==0?"CAM-A":"CAM-B";
            if(camera.alias!=alias || camera.frames==0 || camera.pixels.bytes.empty() ||
                !camera.opened || camera.done.load() || camera.failed.load())return;
            ids[index]=camera.id;
            frames[index]=camera.last;
        });
        if(!live || ids[0].empty() || ids[1].empty() || ids[0]==ids[1] ||
            !PreviewPairFresh(Clock::now(),frames[0],frames[1]))return std::nullopt;
        return ids;
    }

    // The search at the start of the running Live session did not find a registered camera (#460): the session runs on the cameras that were
    // found. False when both were found and when no session runs.
    bool OneCameraSession(){return !base_.AbsentAliases().empty();}

    struct OneCameraTargets {
        std::array<std::wstring,2> ids;
        std::array<bool,kAgentLiveCameraCount> present{true,true};
    };
    // The bodies of a one-camera capture, frozen under the host lock. Both found: the same targets as StillTargets, both present. One found
    // (#460): that body only, when Live runs and it holds a fresh frame (the one frame is judged by the pair's rule on itself); the body that
    // the search did not find has an empty id and `present` false, and is never visited, opened or asked. A session whose present bodies are
    // not all running with a fresh frame gives none.
    std::optional<OneCameraTargets> StillTargetsOneCamera(){
        const auto absent=base_.AbsentAliases();
        if(absent.empty()){
            auto ids=StillTargets();
            if(!ids)return std::nullopt;
            return OneCameraTargets{std::move(*ids),{true,true}};
        }
        OneCameraTargets targets;
        for(std::size_t index=0;index<targets.present.size();++index){
            const auto* alias=index==0?"CAM-A":"CAM-B";
            targets.present[index]=std::ranges::find(absent,std::string(alias))==absent.end();
        }
        std::array<Clock::time_point,2> frames;
        std::array<bool,2> seen{false,false};
        const bool live=base_.VisitRunningCameras([&](std::size_t index,Camera& camera){
            if(index>=targets.ids.size())return;
            std::lock_guard lock(camera.mutex);
            const auto alias=index==0?"CAM-A":"CAM-B";
            if(!targets.present[index] || camera.alias!=alias || camera.frames==0 || camera.pixels.bytes.empty() ||
                !camera.opened || camera.done.load() || camera.failed.load())return;
            targets.ids[index]=camera.id;
            frames[index]=camera.last;
            seen[index]=true;
        });
        if(!live)return std::nullopt;
        bool any=false;
        for(std::size_t index=0;index<targets.present.size();++index){
            if(!targets.present[index]){
                if(!targets.ids[index].empty())return std::nullopt;
                continue;
            }
            // The one frame of a camera is as new as a pair of it with itself: the pair's own rule, with one time given twice.
            if(!seen[index] || targets.ids[index].empty() || !PreviewPairFresh(Clock::now(),frames[index],frames[index]))return std::nullopt;
            any=true;
        }
        if(!any)return std::nullopt;
        return targets;
    }

    static void LaneLog(const std::string& line){Log(AgentShortHashes(line));}

    // An allowed StartLive (stage 1 has taken it): the lanes of the session before are ended and the lanes of this session begin. Whatever
    // goes wrong here leaves stage 1's session running with no lanes and the condition said as unreadable: the press was taken, and the answer
    // says so.
    void BeginLanes(){
        try{
            BeginLanesOrThrow();
        }catch(...){
            // Nothing will draw a position corrected from the photos that waits in this session: it is dropped as when it could not be
            // drawn (the window does the same when the worker of its session cannot start), and the machine is kept for the next session.
            if(runtime_){
                try{
                    runtime_->DropWaitingCorrection("worker-start-failed");
                    placement_carry_=runtime_->PlacementMachine();
                }catch(...){}
            }
            lane_.reset();
            runtime_.reset();
            try{
                if(!condition_)condition_.emplace();
                condition_->code=AgentConditionCode::unreadable;
                LaneLog("C agent_condition result=unreadable stage=lanes quality_accepted=0");
            }catch(...){
                condition_.reset();
            }
        }
    }
    // In the order of the development preview's session start: the check that runs is waited for and what waited is dropped, the sentence is
    // said again, then the machine is copied (a position that the check accepted goes with it), and the runtime of the session before goes.
    // Only then is the condition read: a session whose condition cannot be read has no runtime and no position of the session before.
    void BeginLanesOrThrow(){
        if(lane_){lane_->Join();lane_.reset();}
        (void)AgentHandSessionEnds(*hand_);
        if(runtime_)placement_carry_=runtime_->PlacementMachine();
        runtime_.reset();
        // The placement changed since the session before (#463): the machine begins this session as one of another condition, so its serial
        // moves even when the condition file read below is the same one (a change and the change back, or a change that could not be drawn).
        if(rig_forget_condition_ && placement_carry_)placement_carry_->ForgetCondition();
        rig_forget_condition_=false;
        EnsureRigRecord();
        rig_probe_.reset();
        condition_=ReadAgentCondition(boundaries_.settings_folder,boundaries_.hash,rig_record_,rig_specified_,boundaries_.provisional_condition);
        condition_rig_serial_=rig_serial_;
        rig_condition_forgotten_=false;
        std::string line="C agent_condition result="+std::string(AgentConditionLogCode(condition_->code));
        if(condition_->Read())line+=" condition_tag="+AgentConditionTag(condition_->sha256);
        LaneLog(line+" quality_accepted=0");
        // A line only when the placement is not the condition's own or the record could not be read: with today's placement the start says nothing more.
        if(condition_->rig.provisional || !condition_->rig.refusal.empty() || condition_->rig.RecordUnreadable())
            LaneLog("C rig_layout "+a0::m2::experimental::RigLayoutLogFields(condition_->rig.placement)+" provisional="+(condition_->rig.provisional?"1":"0")+
                " refusal="+(condition_->rig.refusal.empty()?std::string("none"):condition_->rig.refusal)+" record="+
                (condition_->rig.RecordUnreadable()?"unreadable":"ok")+" quality_accepted=0");
        if(!condition_->Read())return;
        const auto& loaded=*condition_->source.loaded_v3;
        // The configuration of the runtime is the development preview's (live_hand_lane.hpp, LiveRuntimeConfigFor): the condition's base pose and
        // file, the position of the sessions before, the checks, and a live estimate when the condition has registration.live and an entrance was
        // given. A condition that has a live estimate is never given an estimate that goes unchecked (a missing check throws there).
        LiveRuntimeSetup setup;
        setup.mount=condition_->mount;
        setup.turns=condition_->turns;
        // The cameras on each side, for the names in the line of the live position (camera A on the left writes the line of today).
        setup.rig_placement=condition_->rig.placement;
        // A condition made in memory for a placement that is not the condition's own is nobody's kept position (#471).
        setup.provisional=condition_->rig.provisional;
        std::optional<std::uint64_t> serial_before;
        if(placement_carry_){
            setup.placement=placement_carry_;
            serial_before=placement_carry_->Serial();
        }
        setup.log=&WpdCameraAgentV2Session::LaneLog;
        // The check of a hand step and of an estimate's position: the checks of a capture on the condition's profile (CheckHandStep, the cover
        // check), one at a time through the gate.
        setup.hand_check=MakeLiveHandChecker(loaded,cover_gate_);
        setup.mapping_check=MakeLiveMappingChecker(loaded,cover_gate_);
        setup.estimate_connected=EstimateConnected();
        try{
            runtime_=std::make_shared<LiveRegistrationRuntime>(LiveRuntimeConfigFor(loaded,std::move(setup)),loaded.profile.parameters);
        }catch(...){
            condition_->code=AgentConditionCode::unreadable;
            LaneLog("C agent_condition result=unreadable stage=runtime quality_accepted=0");
            return;
        }
        placement_carry_=runtime_->PlacementMachine();
        // A P that the new session put back to the condition was not a hand step.
        AgentHandSessionBegins(*hand_,serial_before,runtime_->Status().placement.serial);
        {
            // Whether this session estimates, and whether an estimate is asked for at its start (the first session, a changed condition, or one
            // that the session before left), as the development preview's session line says it.
            const auto view=runtime_->Status().placement;
            LaneLog(std::string("C agent_live_estimate live_enabled=")+(runtime_->Enabled()?"1":"0")+" estimate_asked="+
                (view.activity==LivePlacementActivity::idle?"0":"1")+" placement_serial="+std::to_string(view.serial)+" quality_accepted=0");
        }
        AgentCompositeLane::Config lane;
        lane.source=condition_->source;
        lane.mount=condition_->mount;
        lane.turns=condition_->turns;
        lane.placement=condition_->rig.placement;
        lane.runtime=runtime_;
        lane.frames=[this,placement=condition_->rig.placement]{return ReadFramesInSlots(placement);};
        lane.encoder=boundaries_.encoder;
        lane.view_maps=boundaries_.view_maps;
        lane.log=&WpdCameraAgentV2Session::LaneLog;
        lane.period=boundaries_.composite_period;
        // The estimate reaches the worker only in a session that can ask for one; otherwise the lane is the stage 2 lane as it was.
        if(runtime_->Enabled())lane.live_estimate=boundaries_.live_estimate;
        lane.frame_times=[this,placement=condition_->rig.placement]{return ReadFrameTimesInSlots(placement);};
        lane.worker_run=boundaries_.live_worker_run;
        lane.overlap_of=boundaries_.overlap_of;
        lane_=std::make_unique<AgentCompositeLane>(std::move(lane));
        lane_->Start();
    }

    // P as the machine says it, before every press and on every tick: an estimate that replaced P is told to the hand lane (AgentHandNotePlacement).
    void NoteEstimatedPlacement(){
        if(runtime_)AgentHandNotePlacement(*hand_,runtime_->Status().placement);
    }

    // The newest decoded pixels of the two cameras (the loop of C's thread). Empty unless both have a frame.
    std::optional<AgentFramePair> ReadFrames(){
        AgentFramePair pair;
        bool a=false,b=false;
        const bool running=base_.VisitRunningCameras([&](std::size_t index,Camera& camera){
            std::lock_guard lock(camera.mutex);
            if(camera.frames==0 || camera.pixels.bytes.empty())return;
            LiveFramePixels& target=index==0?pair.a:pair.b;
            target.width=static_cast<std::uint32_t>(camera.pixels.width);
            target.height=static_cast<std::uint32_t>(camera.pixels.height);
            target.bytes.assign(camera.pixels.bytes.begin(),camera.pixels.bytes.end());
            (index==0?pair.number_a:pair.number_b)=camera.frames;
            (index==0?pair.time_a:pair.time_b)=camera.last;
            (index==0?a:b)=true;
        });
        if(!running || !a || !b)return std::nullopt;
        return pair;
    }
    // Whether each camera holds a frame and when its newest one came (the worker's thread), without copying a pixel: the worker asks this on every
    // pass while an estimate is asked for, and copies the frames (ReadFrames) only once the estimate begins. While the frames are held
    // (HoldEstimateFrames) no camera holds a frame for it.
    std::optional<AgentFrameTimes> ReadFrameTimes(){
        AgentFrameTimes times;
        if(estimate_frames_held_.load())return times;
        const bool running=base_.VisitRunningCameras([&](std::size_t index,Camera& camera){
            if(index>1)return;
            std::lock_guard lock(camera.mutex);
            (index==0?times.present_a:times.present_b)=camera.frames>0 && !camera.pixels.bytes.empty();
            (index==0?times.time_a:times.time_b)=camera.last;
        });
        if(!running)return std::nullopt;
        return times;
    }

    // The frames of ReadFrames in the order of the picture (the first the camera at the left): the one place that turns the order of the cameras
    // into the order of the sides for C. With the camera A at the left it is ReadFrames itself.
    std::optional<AgentFramePair> ReadFramesInSlots(const a0::m2::experimental::RigPlacement& placement){
        auto pair=ReadFrames();
        if(!pair || a0::m2::experimental::RegisteredIndexAt(placement,a0::m2::experimental::RigSide::left)==0)return pair;
        std::swap(pair->a,pair->b);
        std::swap(pair->number_a,pair->number_b);
        std::swap(pair->time_a,pair->time_b);
        return pair;
    }
    std::optional<AgentFrameTimes> ReadFrameTimesInSlots(const a0::m2::experimental::RigPlacement& placement){
        auto times=ReadFrameTimes();
        if(!times || a0::m2::experimental::RegisteredIndexAt(placement,a0::m2::experimental::RigSide::left)==0)return times;
        std::swap(times->present_a,times->present_b);
        std::swap(times->time_a,times->time_b);
        return times;
    }

    // What each camera holds of the body's level now (the host lock's thread): the newest sample, when its frame arrived, whether that
    // camera's Live View runs, and its history. A camera of no running session gives nothing (the row then says the one fixed sentence).
    std::vector<AgentLevelInput> LevelInputs(std::size_t count){
        std::vector<AgentLevelInput> inputs(count);
        (void)base_.VisitRunningCameras([&](std::size_t index,Camera& camera){
            if(index>=inputs.size())return;
            std::lock_guard lock(camera.mutex);
            auto& input=inputs[index];
            input.active=camera.frames>0 && !camera.done && !camera.failed;
            input.newest=camera.level;
            input.received=camera.last;
            input.history=camera.level_history;
        });
        return inputs;
    }

    // An allowed StartLive was taken and its starter is still looking for the bodies: the stage 1 state says every camera is starting and no
    // session runs yet.
    bool BodiesBeingLookedFor(){
        auto first=base_.State();
        const auto* live=std::get_if<WpdAgentStatePayload>(&first);
        if(!live || live->cameras.empty())return false;
        for(const auto& camera:live->cameras)if(camera.state!=WpdAgentCameraState::Starting || camera.frame_count!=0)return false;
        return true;
    }

    // The reason a StartLive is not allowed now although stage 1 allows it, or nullptr. The one place that decides it: the state row and the press
    // both ask. The same decision as the development preview's CanRestartPreview (!LiveHandBusy()): the start of a session waits for the check of
    // a hand step of the session before (Drain) and for the lanes (Join), and that must not happen inside the host lock. Stage 1's own sentence
    // for a session that is ending. Reads only; it asks nothing to stop (StopLive and Tick do).
    const char* LiveStartWaitReason() const {
        if(hand_->Busy() || (lane_ && !lane_->Quiescent()))return kAgentReasonStopping;
        return nullptr;
    }

    // The reason a StepPosition is not allowed now, or nullptr.
    const char* StepRefusal(){
        if(!base_.LiveRunning())return kAgentStepReasonNotLive;
        // A session that runs on one camera has no pair to move: the step is refused with the shared sentence of a press that needs both (#460).
        if(OneCameraSession())return kAgentStepReasonOneCamera;
        if(!condition_ || !condition_->Read() || !runtime_ || !lane_)return kAgentStepReasonNoCondition;
        return nullptr;
    }

    // The button of the hand lane for a direction of the pipe: what the picture of the moved camera does on the composite.
    static LiveHandButton HandButtonOf(WpdAgentV2Direction direction){
        switch(direction){
        case WpdAgentV2Direction::Left:return LiveHandButton::left;
        case WpdAgentV2Direction::Right:return LiveHandButton::right;
        case WpdAgentV2Direction::Up:return LiveHandButton::up;
        case WpdAgentV2Direction::Down:return LiveHandButton::down;
        case WpdAgentV2Direction::RotateCcw:return LiveHandButton::turn_counter_clockwise;
        case WpdAgentV2Direction::RotateCw:return LiveHandButton::turn_clockwise;
        }
        throw std::invalid_argument("unknown direction");
    }
    static LiveHandStepSize HandStepSizeOf(WpdAgentV2StepSize size){
        switch(size){
        case WpdAgentV2StepSize::Fine:return LiveHandStepSize::fine;
        case WpdAgentV2StepSize::Coarse:return LiveHandStepSize::coarse;
        case WpdAgentV2StepSize::Pixel:return LiveHandStepSize::pixel;
        }
        throw std::invalid_argument("unknown step size");
    }

    void EnsureRigRecord(){
        if(rig_record_loaded_)return;
        rig_record_loaded_=true;
        rig_record_=ReadAgentRigRecord(boundaries_.rig_layout_reader);
    }
    const AgentCondition& RigProbe(){
        if(!rig_probe_)rig_probe_=ReadAgentCondition(boundaries_.settings_folder,boundaries_.hash,rig_record_,rig_specified_,
            boundaries_.provisional_condition);
        return *rig_probe_;
    }

    // The aliases from left to right when a condition was read, from its profile's camera order (none when the profile has no sides: the
    // words then say the place in the registered order). A placement that no condition covers (no composite is drawn) still says its sides:
    // the order is the placement's own, so that the level and the arrows of the position say left and right and not the registered place.
    std::optional<std::vector<std::string>> ConditionOrder() const {
        if(!condition_)return std::nullopt;
        const bool read=condition_->Read();
        const bool uncovered=condition_->code==AgentConditionCode::layout_uncovered;
        if(!read && !uncovered)return std::nullopt;
        // A placement that no condition covers, under a profile that does not put the cameras side by side (top and bottom): there are no sides
        // to say, so the words keep the place in the registered order, as they did before the sides were said for a placement of that kind.
        if(uncovered && condition_->profile_without_sides)return std::nullopt;
        // The placement was changed after the condition was read (no session has read it again): the order says the placement now.
        if(condition_rig_serial_!=rig_serial_ && rig_specified_ && (uncovered || condition_->camera_order))return OrderOf(*rig_specified_);
        if(read)return condition_->camera_order;
        return OrderOf(condition_->rig.placement);
    }
    // The aliases of a placement from left to right; none for a placement that names one body on both sides (the words then say the place).
    static std::optional<std::vector<std::string>> OrderOf(const a0::m2::experimental::RigPlacement& placement){
        if(!a0::m2::experimental::IsValidPlacement(placement))return std::nullopt;
        return std::vector<std::string>{std::string(a0::m2::experimental::AliasAt(placement,a0::m2::experimental::RigSide::left)),
            std::string(a0::m2::experimental::AliasAt(placement,a0::m2::experimental::RigSide::right))};
    }

    WpdAgentV2Placement Placement(){
        WpdAgentV2Placement placement;
        if(!runtime_)return placement;
        const auto view=runtime_->Status().placement;
        switch(view.source){
        case LivePlacementSource::fixed_condition:placement.source=WpdAgentV2PlacementSource::FixedCondition;break;
        case LivePlacementSource::manual:placement.source=WpdAgentV2PlacementSource::Manual;break;
        default:
            // An estimate's position, when an estimate is connected: the v2 agreement has no word for it, so no position is said here (the stage 3
            // session says it from PlacementView), and it is not unexpected.
            if(EstimateConnected() && (view.source==LivePlacementSource::auto_start || view.source==LivePlacementSource::auto_button))return placement;
            // A source that stage 2 never makes: no position is said (once in the log), rather than a failure of the whole state.
            if(!placement_source_logged_)LaneLog("C agent_placement_source_unexpected=1 quality_accepted=0");
            placement_source_logged_=true;
            return placement;
        }
        placement.serial=static_cast<std::uint32_t>((std::min<std::uint64_t>)(view.serial,kWpdAgentV2MaxCounter));
        return placement;
    }

    WpdAgentV2Composite Composite(){
        WpdAgentV2Composite composite;
        composite.rows.push_back({"unconfirmed",AgentUnconfirmedRowText()});
        // A session that runs on one camera draws no joined picture (its lane is stopped): the band says so with the "unconfirmed" row and
        // the status row only, and stays unavailable. No row of an estimate, a position or a seam is said, as none of them is made (#460).
        if(OneCameraSession()){
            composite.rows.push_back({"status",std::string(capture_stage_text::kOneCameraCompositeStatusText)});
            return composite;
        }
        const bool live=lane_ && base_.LiveRunning();
        const AgentCompositeView view=lane_?lane_->View():AgentCompositeView{};
        const bool out=live && view.has_picture;
        if(out){
            composite.status=view.state==AgentCompositeState::not_built?WpdAgentV2CompositeStatus::NotBuilt:WpdAgentV2CompositeStatus::Drawn;
            composite.frame_number=view.frame_number;
        }
        const bool read=condition_ && condition_->Read();
        if(read && runtime_){
            const auto live_status=runtime_->Status();
            composite.rows.push_back({"position",AgentPositionRowText(live_status.placement)});
            // What happened to P that the person is told, in the development preview's words. With an estimate connected, the development preview's
            // state row as it is (LivePlacementStateText: "自動合成中です…", "位置を確定しました（自動・開始時）" and the rest, which name the button
            // "自動調整"). Without one, only an event: a hand or corrected position that waits, a shot that left its note, the way back to the position
            // before the hand steps; nothing is said while P is simply the condition's or a settled hand position.
            const auto note=EstimateConnected()?live_status.state_text:LivePlacementEventText(live_status.placement,live_status.bake_failed);
            if(!note.empty()){
                if(IsWpdAgentV2NonEmptyText(note))composite.rows.push_back({"placementNote",note});
                else LaneLog("C agent_placement_note_withheld=1 quality_accepted=0");
            }
            // What one live pixel is in the JPEG's pixels, said where a hand step is counted (the development preview says it in the state row
            // of a position set by hand): the first sentence of its text only, as the window that draws the hand buttons has the button the
            // second sentence names and the operator app has not. Only while a picture of C is shown and its plan gives the value.
            if(out && live_status.placement.source==LivePlacementSource::manual){
                if(const auto plan=lane_->DrawnPlan(); plan && plan->live){
                    const auto scale=LiveHandScaleFirstText(LivePixelInOutputPxOf(plan->grid.pitch_mm,static_cast<double>(plan->live->raster.dpi)));
                    if(!scale.empty()){
                        if(IsWpdAgentV2NonEmptyText(scale))composite.rows.push_back({"livePixelScale",scale});
                        else LaneLog("C agent_live_pixel_scale_withheld=1 quality_accepted=0");
                    }
                }
            }
        }
        if(out)composite.rows.push_back({"seamVideo",AgentSeamVideoRowText()});
        if(read){
            const auto& condition=condition_->source.loaded_v3->condition;
            composite.rows.push_back({"seamStill",AgentSeamStillRowText(condition.seam_gate.limit_px,condition.raster.dpi)});
        }
        std::string status;
        if(condition_ && !condition_->Read())status=AgentConditionText(condition_->code);
        else if(!live && lane_ && BodiesBeingLookedFor())status=AgentCompositeWaitingText();
        else if(!live)status=kAgentCompositeLiveStoppedText;
        else status=view.status_text;
        if(!status.empty())composite.rows.push_back({"status",status});
        // What the last hand press came to, in the development preview's words (a sentence the pipe cannot carry is left out and logged).
        if(!hand_->notice.empty()){
            if(IsWpdAgentV2NonEmptyText(hand_->notice))composite.rows.push_back({"handNotice",hand_->notice});
            else LaneLog("C agent_hand_notice_withheld=1 quality_accepted=0");
        }
        // Where S came from, by where the numbers of the build come from: a given S and the made-up values of a test build say so, the
        // nominal S says so, and the values of the bodies say nothing (the row is left out).
        if(live && view.view_maps){
            const bool made_up=view.view_maps_given || std::string_view(kLiveViewMapProvenance)=="synthetic";
            if(made_up)composite.rows.push_back({"viewMap",AgentViewMapRowText(true)});
            else if(view.view_maps->source!=LiveViewMapSource::measured)composite.rows.push_back({"viewMap",AgentViewMapRowText(false)});
        }
        return composite;
    }

    WpdAgentStage2Boundaries boundaries_;
    // First: the checks of every runtime refer to it, and a check that runs is waited for before it goes.
    LiveCoverGate cover_gate_;
    WpdCameraAgentSession<Camera,Backend> base_;
    std::optional<AgentCondition> condition_;
    std::shared_ptr<LiveRegistrationRuntime> runtime_;
    std::unique_ptr<AgentCompositeLane> lane_;
    std::unique_ptr<LiveHandLane> hand_;
    // The machine that the next session's runtime starts from (P, its source and its serial), kept apart from the runtime as the development
    // preview keeps it: a session whose condition cannot be read has no runtime, and P waits here for the next session that has one.
    std::optional<LivePlacementMachine> placement_carry_;
    // The placement of the two cameras. The record is read once, at the first need; the placement that a change took (or none: the record's, else
    // the condition's) is kept here, so a record that could not be written does not undo a change. rig_serial_ is the serial of the placement.
    AgentRigRecord rig_record_;
    bool rig_record_loaded_{false};
    std::optional<a0::m2::experimental::RigPlacement> rig_specified_;
    std::uint64_t rig_serial_{1};
    std::uint64_t condition_rig_serial_{1};
    // A change was taken and no session has begun since: the next BeginLanesOrThrow has the machine begin as one of another condition.
    bool rig_forget_condition_{false};
    // ForgetRigCondition was called and no session has read the condition since: RigView reads it again instead of condition_.
    bool rig_condition_forgotten_{false};
    std::optional<AgentCondition> rig_probe_;
    std::vector<AgentLevelRow> level_rows_;
    bool closing_{false};
    // Written by the host lock's thread, read by the worker of the estimate (ReadFrameTimes).
    std::atomic<bool> estimate_frames_held_{false};
    bool still_closing_{false},still_stop_sent_{false};
    // #426: a hold was asked (still_holding_), it was answered and the lanes are ended (still_held_), the sessions are lent
    // (still_lent_); Live was found ending by itself while a hold was open (still_live_ending_).
    bool still_holding_{false},still_held_{false},still_lent_{false},still_live_ending_{false};
    Clock::time_point still_hold_limit_{};
    bool placement_source_logged_{false};
};
