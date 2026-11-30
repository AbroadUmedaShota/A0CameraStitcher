// The session of the stage 2 Camera Agent (`a0.camera-agent.wpd-dual.v2`): the two-camera Live View of stage 1 (WpdCameraAgentSession, which
// keeps starting, stopping and the workers exactly as they are), and the lanes of stage 2 beside it:
//   - the reading of the condition, once per accepted StartLive, from the settings folder (agent_stage2_condition.hpp);
//   - the position lane: one LiveRegistrationRuntime per Live session, made with the machine of the session before, so that P, its source
//     and its serial go on across sessions. No estimate runs;
//   - the composite lane: C every 80 ms, drawn only with the plan baked for P, kept as a JPEG for the pipe (agent_stage2_composite.hpp);
//   - the rows of the band and the answer of compositeFrame.
// It is not read by the Agent's main yet: the change that turns stage 2 on includes it. Until then a camera-free host test drives it with the
// stage 2 dispatcher (wpd_camera_agent_v2_dispatcher.hpp).
//
// Included inside the anonymous namespace of the host's main file, after wpd_camera_agent_session.hpp, with the host having included at file
// scope: agent_stage2_condition.hpp, agent_stage2_composite.hpp, d810_level_text.hpp and wpd_camera_agent_v2_dispatcher.hpp.
//
// Threads. The dispatcher calls every member except StopAndClose with its host lock held (the pipe thread and the tick). The composite lane
// has two threads of its own (the loop of C and the runtime's worker); they read the cameras through the stage 1 session's mutex, the runtime
// through its own, and nothing of this class besides the lane's configuration. The ending stops the lanes before the workers of the cameras.

// The places where the stage 2 session meets the outside. The product passes AgentSettingsFolder() and the JPEG encoder of the Agent; a
// camera-free test passes a folder of its own, an encoder of its own and, to draw with an S that the build does not have, a synthetic S.
struct WpdAgentStage2Boundaries {
    std::filesystem::path settings_folder;
    AgentCompositeJpegEncoder encoder;
    std::optional<LiveViewMaps> view_maps;
    a0::m2::experimental::FixedCompositeSha256 hash{a0::m2::experimental::FixedCompositeBytesSha256};
    std::chrono::milliseconds composite_period{kAgentCompositePeriod};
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

template<WpdAgentStage2Camera Camera,WpdAgentBackend Backend>
class WpdCameraAgentV2Session final {
public:
    explicit WpdCameraAgentV2Session(WpdAgentStage2Boundaries boundaries,Backend backend=Backend{},
        std::chrono::milliseconds close_budget=kAgentCloseBudget):
        boundaries_(std::move(boundaries)),base_(std::move(backend),close_budget){}
    WpdCameraAgentV2Session(const WpdCameraAgentV2Session&)=delete;
    WpdCameraAgentV2Session& operator=(const WpdCameraAgentV2Session&)=delete;
    ~WpdCameraAgentV2Session(){if(lane_)lane_->Join();}

    // ---- what the dispatcher calls ----

    std::vector<std::string> RegisteredAliases(){return base_.RegisteredAliases();}
    std::vector<WpdAgentV2StepSizeText> StepSizes(){
        return {{WpdAgentV2StepSize::Fine,AgentStepSizeText(true)},{WpdAgentV2StepSize::Coarse,AgentStepSizeText(false)}};
    }

    WpdAgentV2Answer<WpdAgentV2StatePayload> State(){
        const auto aliases=base_.RegisteredAliases();
        auto first=base_.State();
        const auto* live=std::get_if<WpdAgentStatePayload>(&first);
        if(!live)return WpdAgentV2Rejection::AgentFailure;
        WpdAgentV2StatePayload state;
        state.cameras=live->cameras;
        for(const auto& press:live->presses){
            state.presses.push_back({press.press==WpdAgentPress::StartLive?WpdAgentV2Press::StartLive:WpdAgentV2Press::StopLive,press.allowed,press.reason});
        }
        const char* step=StepRefusal();
        state.presses.push_back({WpdAgentV2Press::StepPosition,step==nullptr,step?step:""});
        state.composite=Composite();
        state.placement=Placement();
        const auto order=ConditionOrder(aliases);
        for(const auto& alias:aliases){
            WpdAgentV2LevelEntry entry;
            entry.alias=alias;
            entry.position=WpdAgentV2PositionWord(alias,aliases,order?&*order:nullptr,WpdAgentV2PositionWordKind::Camera);
            entry.mark=WpdAgentV2LevelMark::None;
            entry.text=kLevelNoneText;
            state.level.push_back(std::move(entry));
        }
        for(std::size_t index=1;index<aliases.size();++index){
            state.step_cameras.push_back({aliases[index],WpdAgentV2PositionWord(aliases[index],aliases,order?&*order:nullptr,
                WpdAgentV2PositionWordKind::Video)});
        }
        return state;
    }

    // Called only by the judgement of a press (WpdAgentV2JudgePress), after the press id ledger and the rule of the reference camera. True: the
    // press is allowed now and was taken in. False: not allowed now; nothing changed.
    bool Press(const WpdAgentV2Request& request){
        switch(request.press){
        case WpdAgentV2Press::StartLive:
            if(base_.Press(WpdAgentPress::StartLive))return false;
            BeginLanes();
            return true;
        case WpdAgentV2Press::StopLive:
            if(base_.Press(WpdAgentPress::StopLive))return false;
            if(lane_)lane_->RequestStop();
            return true;
        case WpdAgentV2Press::StepPosition:
            return false;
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

    // The newest picture of C, while Live runs. The same picture is answered until a new one is drawn.
    WpdAgentV2Answer<WpdAgentV2CompositeFramePayload> CompositeFrame(){
        if(!lane_ || !base_.LiveRunning())return WpdAgentV2Rejection::CompositeFrameUnavailable;
        const auto picture=lane_->Picture();
        if(!picture)return WpdAgentV2Rejection::CompositeFrameUnavailable;
        WpdAgentV2CompositeFramePayload payload;
        payload.frame_number=picture->frame_number;
        payload.placement_serial=picture->placement_serial;
        payload.width=picture->width;
        payload.height=picture->height;
        payload.jpeg=picture->jpeg;
        return payload;
    }

    void Tick(){
        base_.Tick();
        if(lane_ && lane_->Running() && !base_.LiveRunning())lane_->RequestStop();
    }

    // The ending: the lanes are asked to stop before the workers of the cameras.
    void RequestStop(){
        if(lane_)lane_->RequestStop();
        base_.RequestStop();
    }
    void StopAndClose(){
        if(lane_)lane_->Join();
        base_.StopAndClose();
    }

    // ---- read by a camera-free test ----
    [[nodiscard]] std::shared_ptr<LiveRegistrationRuntime> PositionRuntime() const {return runtime_;}
    [[nodiscard]] std::optional<AgentCompositePicture> LastPicture() const {return lane_?lane_->Picture():std::nullopt;}

private:
    static void LaneLog(const std::string& line){Log(AgentLogLine(line));}

    // An allowed StartLive: the lanes of the session before are joined, the condition is read, and the lanes of this session begin.
    void BeginLanes(){
        if(lane_){lane_->Join();lane_.reset();}
        condition_=ReadAgentCondition(boundaries_.settings_folder,boundaries_.hash);
        std::string line="C agent_condition result="+std::string(AgentConditionLogCode(condition_->code));
        if(condition_->Read())line+=" condition_tag="+AgentConditionTag(condition_->sha256);
        LaneLog(line+" quality_accepted=0");
        if(!condition_->Read())return;
        const auto& loaded=*condition_->source.loaded_v3;
        LiveRegistrationRuntime::Config config;
        config.base_pose=loaded.condition.base_pose;
        // The operator app estimates nothing: no estimate is ever asked for.
        config.live_enabled=false;
        config.mount=condition_->mount;
        config.condition_sha256=loaded.file_sha256;
        if(runtime_)config.placement=runtime_->PlacementMachine();
        config.log=&WpdCameraAgentV2Session::LaneLog;
        try{
            runtime_=std::make_shared<LiveRegistrationRuntime>(std::move(config),loaded.profile.parameters);
        }catch(...){
            condition_->code=AgentConditionCode::unreadable;
            LaneLog("C agent_condition result=unreadable stage=runtime quality_accepted=0");
            return;
        }
        AgentCompositeLane::Config lane;
        lane.source=condition_->source;
        lane.mount=condition_->mount;
        lane.runtime=runtime_;
        lane.frames=[this]{return ReadFrames();};
        lane.encoder=boundaries_.encoder;
        lane.view_maps=boundaries_.view_maps;
        lane.log=&WpdCameraAgentV2Session::LaneLog;
        lane.period=boundaries_.composite_period;
        lane_=std::make_unique<AgentCompositeLane>(std::move(lane));
        lane_->Start();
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
            (index==0?a:b)=true;
        });
        if(!running || !a || !b)return std::nullopt;
        return pair;
    }

    // The reason a StepPosition is not allowed now, or nullptr.
    const char* StepRefusal(){
        if(!base_.LiveRunning())return kAgentStepReasonNotLive;
        if(!condition_ || !condition_->Read() || !runtime_ || !lane_)return kAgentStepReasonNoCondition;
        // The hand lane comes with the position lane's presses.
        return kAgentStepReasonNoCondition;
    }

    // The aliases from left to right when a condition was read: the profile of a condition v3 has camera A on the left and B on the right.
    std::optional<std::vector<std::string>> ConditionOrder(const std::vector<std::string>& aliases) const {
        if(!condition_ || !condition_->Read() || aliases.size()!=2)return std::nullopt;
        return aliases;
    }

    WpdAgentV2Placement Placement() const {
        WpdAgentV2Placement placement;
        if(!runtime_)return placement;
        const auto view=runtime_->Status().placement;
        switch(view.source){
        case LivePlacementSource::fixed_condition:placement.source=WpdAgentV2PlacementSource::FixedCondition;break;
        case LivePlacementSource::manual:placement.source=WpdAgentV2PlacementSource::Manual;break;
        default:throw std::logic_error("the operator app has no position of this source");
        }
        placement.serial=static_cast<std::uint32_t>((std::min<std::uint64_t>)(view.serial,kWpdAgentV2MaxCounter));
        return placement;
    }

    WpdAgentV2Composite Composite(){
        WpdAgentV2Composite composite;
        composite.rows.push_back({"unconfirmed",AgentUnconfirmedRowText()});
        const bool live=lane_ && base_.LiveRunning();
        const AgentCompositeView view=lane_?lane_->View():AgentCompositeView{};
        const bool out=live && view.has_picture;
        if(out){
            composite.status=view.state==AgentCompositeState::not_built?WpdAgentV2CompositeStatus::NotBuilt:WpdAgentV2CompositeStatus::Drawn;
            composite.frame_number=view.frame_number;
        }
        const bool read=condition_ && condition_->Read();
        if(read && runtime_)composite.rows.push_back({"position",AgentPositionRowText(runtime_->Status().placement)});
        if(out)composite.rows.push_back({"seamVideo",AgentSeamVideoRowText()});
        if(read){
            const auto& condition=condition_->source.loaded_v3->condition;
            composite.rows.push_back({"seamStill",AgentSeamStillRowText(condition.seam_gate.limit_px,condition.raster.dpi)});
        }
        std::string status;
        if(condition_ && !condition_->Read())status=AgentConditionText(condition_->code);
        else if(!live)status=kAgentCompositeLiveStoppedText;
        else status=view.status_text;
        if(!status.empty())composite.rows.push_back({"status",status});
        if(live && view.view_maps && (view.view_maps_given || view.view_maps->source!=LiveViewMapSource::measured)){
            composite.rows.push_back({"viewMap",AgentViewMapRowText(view.view_maps_given)});
        }
        return composite;
    }

    WpdAgentStage2Boundaries boundaries_;
    WpdCameraAgentSession<Camera,Backend> base_;
    std::optional<AgentCondition> condition_;
    std::shared_ptr<LiveRegistrationRuntime> runtime_;
    std::unique_ptr<AgentCompositeLane> lane_;
};
