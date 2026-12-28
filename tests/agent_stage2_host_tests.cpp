// The lanes of the stage 2 Camera Agent, driven without a camera through the real stage 2 dispatcher (wpd_camera_agent_v2_dispatcher.hpp) and
// the real stage 2 session (wpd_camera_agent_v2_session.hpp), which keeps the real stage 1 session underneath it. Only the outside is replaced:
// the cameras (fake workers that publish 640 x 424 frames), the backend of the registered bodies, the settings folder (a temporary folder with a
// condition v3 made by the development tool from the shared rig profile fixture), the JPEG encoder (a stand-in that writes the SHA-256 of the
// pixels between SOI and EOI) and, for the synthetic S, the maps of the live view. Every answer is read back with the strict reader of the
// client (wpd_camera_agent_v2_response_reader.hpp).
//
// Fixed here:
//  - hello and state before Live: stage 2, the size table, the composite unavailable with its rows, no position, no step allowed;
//  - an accepted StartLive reads the condition and draws C only with the plan baked for P; the picture is the one the development preview's
//    functions draw from the same frames, with the nominal S and with a synthetic S, in both mount orientations; the JPEG has C's size;
//  - P and its serial go on across sessions (the same condition keeps them; another condition puts P back to the condition and adds one);
//  - a condition that is absent, damaged or of another kind is said with a fixed sentence; the text of an exception and the folder never reach
//    the pipe or the log, and a log line carries no whole SHA-256;
//  - the press id ledger: a full table of control presses refuses a StartLive and still judges a StopLive;
//  - where the settings folder and the condition file are named (the expressions, counted per file, in the Agent's lanes and in the window);
//    the dispatcher judges a press through WpdAgentV2JudgePress only; the Agent's main serves the stage 2 session with the folder, the encoder, the
//    entrance of the estimate and the priority of its worker only;
//  - the Agent's own encoder on the picture of the lane, and presses that send nothing to a body;
//  - the estimate of the live C (#437), with an entrance of this test standing in for the estimate (this test links none): with no entrance nothing
//    is estimated, as before; with one, an estimate runs once at the first Live session, once after the condition changed, once per press of
//    "自動調整" (also over a hand position), never in a second session of the same condition; a press while one runs adds nothing; a pair capture
//    that begins while one runs is given the position before it and the estimate's result is dropped, the request staying for the next session;
//    Live that stops while one runs continues it once in the next session; a stale picture is refused; and the button's entrance of the hand header
//    refuses while a position corrected from the photos waits to be drawn;
//  - StartLive while the session before has not ended (#457): the check of a hand step still runs or waits, or the loop of C and the bake have not
//    ended. The press is refused at once with the check still held (nothing waits for it inside the host lock), the state is read meanwhile and its
//    StartLive row says the sentence of a session that ends, a refused press starts nothing (no search for the bodies, no camera) and sends nothing
//    again by itself, and after the release exactly one start is taken with the position that the check accepted; the check's result is the same
//    as without the refused presses; the close of a capture and the start that follows it are not refused.
//    The wait is not "the cameras are open": while it holds, stage 1 has closed its session, and LiveSessionsClosed (what v3 reads as "closed") is
//    true with no camera work under way, equal to the row of StartLive when nothing waits, and never true while a worker, starter or close is on.
//  - the capture that borrows the open sessions (#426, ADR-0044), on a session of cameras that carry the hand-over word and run the
//    product's hold step in their workers: the hold is answered only when every worker parked with Live View on, and then no frame is
//    asked for; each parked session is lent once and given back; the end of the loan is the close of before, with one end for each
//    worker and no frame in between; a worker is never ended while its session is lent; a worker that does not park within three
//    seconds, or Live View found off at the frame boundary, takes the close of before in the same press; a hold can be withdrawn or
//    aborted, and the next start is taken; Live that ends by itself during the hold is waited for and nothing is closed by the capture;
//    and a session of cameras without the word never holds.
// Argument 1 is the repository root, argument 2 the shared rig profile v2 fixture folder.
//
// The host (the fake world, the stand-in encoder, the settings folders, the exchanges) is tests/agent_stage2_harness.hpp, shared with the
// agreement tests.
#include "agent_stage2_harness.hpp"

#include "a0/phase0/experimental/agent_stage2_jpeg.hpp"
#include "a0/phase0/experimental/wpd_agent_log_line.hpp"
#include "a0/phase0/experimental/wpd_product_live_loan.hpp"
#include "a0/phase0/experimental/wpd_window_rig_read.hpp"

namespace {
// ---------------------------------------------------------------------------------------------------------------------
// The scenes.
// ---------------------------------------------------------------------------------------------------------------------
void BeforeLive(const fs::path& folder) {
    Agent agent(Boundaries(folder));
    const auto hello = Hello(agent);
    CHECK(hello.has_value());
    if (hello) {
        CHECK(hello->stage == 2);
        CHECK(hello->cameras == kAliases);
        CHECK(hello->movable_cameras == std::vector<std::string>{"CAM-B"});
        CHECK(hello->sizes.size() == 3 && hello->sizes[0].text == "細かい（4 px・0.05°）" && hello->sizes[1].text == "粗い（12 px・0.20°）" &&
            hello->sizes[2].text == "最小（1 px・0.05°）");
    }
    const auto state = State(agent);
    CHECK(state.composite.status == WpdAgentV2CompositeStatus::Unavailable && state.composite.frame_number == 0);
    CHECK(state.composite.rows.size() == 2 && state.composite.rows[0].kind == "unconfirmed" && RowText(state, "status") == kAgentCompositeLiveStoppedText);
    CHECK(state.placement.source == WpdAgentV2PlacementSource::None && state.placement.serial == 0);
    CHECK(!StepAllowed(state) && StepReason(state) == kAgentStepReasonNotLive);
    CHECK(state.level.size() == 2 && state.level[0].mark == WpdAgentV2LevelMark::None && state.level[0].text == kLevelNoneText);
    // Before a condition is read the words say the place, not the side.
    CHECK(state.level[0].position == "1 台目のカメラ" && state.step_cameras.size() == 1 && state.step_cameras[0].text == "2 台目の映像");
    std::string code;
    CHECK(!CompositeFrame(agent, &code) && code == "CompositeFrameUnavailable");
}


// The bodies take a while to be found: the ticks that come meanwhile do not stop the lanes of the session that is starting.
void StartWhileTheBodiesAreLookedFor(const fs::path& folder) {
    world.discover_ms = 600;
    {
        Agent agent(Boundaries(folder));
        CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
        // While the bodies are looked for, the band says that C is waited for, not that Live is stopped.
        const auto state = State(agent);
        CHECK(state.cameras.size() == 2 && state.cameras[0].state == WpdAgentCameraState::Starting && state.cameras[0].frame_count == 0);
        CHECK(RowText(state, "status") == AgentCompositeWaitingText());
        CHECK(agent.session.LanesRunning());
        std::optional<WpdAgentV2CompositeFramePayload> picture;
        CHECK(PumpUntil(agent, [&] {
            picture = CompositeFrame(agent);
            return picture && picture->placement_serial == State(agent).placement.serial;
        }));
    }
    world.discover_ms = 0;
}

// The other way: the lanes stop when the start ends in a session of one camera (one body found, #460), and when StopLive comes while the
// bodies are looked for.
void LanesStopWhenTheStartEnds(const fs::path& folder) {
    Agent agent(Boundaries(folder));
    world.discover_one = true;
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    // The body that was found runs; the one that was not found is stopped, with no frame and no failure sentence.
    CHECK(PumpUntil(agent, [&] { return State(agent).cameras[0].state == WpdAgentCameraState::Live; }, 10000));
    CHECK(PumpUntil(agent, [&] { return !agent.session.LanesRunning(); }, 5000));
    {
        const auto state = State(agent);
        CHECK(state.cameras.size() == 2 && state.cameras[1].state == WpdAgentCameraState::Stopped &&
            state.cameras[1].frame_count == 0 && !state.cameras[1].frame_age_ms && state.cameras[1].failure_text.empty());
    }
    world.discover_one = false;
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");   // the end of the session of one camera
    CHECK(PumpUntil(agent, [&] { return State(agent).presses[0].allowed; }, 5000));
    world.discover_ms = 600;
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(agent.session.LanesRunning());
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { return !agent.session.LanesRunning(); }, 5000));
    CHECK(PumpUntil(agent, [&] { return State(agent).presses[0].allowed; }, 10000));
    world.discover_ms = 0;
}

void FreezesTheDrawnPairBeforeStill(const fs::path& folder) {
    Agent agent(Boundaries(folder));
    const auto drawn = StartAndDraw(agent);
    CHECK(drawn.has_value());
    if (!drawn) return;
    const auto serial = drawn->placement_serial;
    CHECK(agent.session.CanFreezeStillView());
    CHECK(agent.session.CanFreezeStillViewOneCamera());   // a drawn composite on fresh bodies: the one-camera view can be frozen too
    CHECK(!agent.session.FreezeStillView(serial+1));
    auto view = agent.session.FreezeStillView(serial);
    CHECK(view && view->grant && view->grant->serial==serial && view->ids[0]!=view->ids[1]);
    if (!view) return;
    CHECK(agent.session.BeginStillClose());
    auto closed = Session::StillCloseProgress::waiting;
    for (const auto end = Clock::now()+std::chrono::seconds{3}; closed == Session::StillCloseProgress::waiting && Clock::now()<end;) {
        agent.dispatcher.Tick();
        closed = agent.session.PollStillClose();
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    CHECK(closed == Session::StillCloseProgress::closed);
    CHECK(!agent.session.CanFreezeStillView());
    CHECK(!agent.session.CanFreezeStillViewOneCamera());   // Live is closed: no one-camera view either
    agent.session.EndStillClose();
    if (view->runtime) view->runtime->EndCapture();
}

// The condition is read and C is decided not to be drawn at the size of the frames (the two cameras' frames are of different sizes, so the plan is
// refused): the pair can still be frozen, as in the development window. The view carries the condition and the size and overlap that the window's
// own function (TakeLivePairPass) gives the same pair; it has no drawn plan, no grant and no runtime, so the capture begins nothing on the position
// machine and ends nothing on it. When the frames are of one size again C is drawn and the freeze is the one of a drawn picture.
void FreezesThePairWhenTheConditionDrawsNoPicture(const fs::path& folder) {
    ClearLog();
    constexpr UINT kOtherWidth = kFrameWidth / 2, kOtherHeight = kFrameHeight / 2;
    {
        std::lock_guard lock(world.mutex);
        world.b = TexturedPixels(2);
        world.b.width = kOtherWidth;
        world.b.height = kOtherHeight;
        world.b.bytes.resize(static_cast<std::size_t>(kOtherWidth) * kOtherHeight * 4);
    }
    Agent agent(Boundaries(folder));
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { return agent.session.CompositeUndrawableByCondition(); }, 20000));
    CHECK(!CompositeFrame(agent).has_value());
    CHECK(PumpUntil(agent, [&] { return agent.session.CanFreezeStillView(); }, 20000));
    // The geometry that the window's merge loop gives a pair capture of the same frames and condition.
    const auto source = LoadFixedPreviewSource(AgentConditionFile(folder), kHash);
    CHECK(source.loaded_v3.has_value());
    m2::MountOrientation mount = m2::MountOrientation::normal;
    if (const auto read = LoadMountOrientationSettings(folder / kMountOrientationSettingsName)) mount = *read;
    const auto drawing = WindowDrawingOf(source, ReadWindowRig(folder, kHash, {}), mount);
    LiveFramePixels frame_a{kFrameWidth, kFrameHeight, {}}, frame_b{kOtherWidth, kOtherHeight, {}};
    {
        std::lock_guard lock(world.mutex);
        frame_a.bytes.assign(world.a.bytes.begin(), world.a.bytes.end());
        frame_b.bytes.assign(world.b.bytes.begin(), world.b.bytes.end());
    }
    LiveCompositeChoice selection;
    const auto pass = TakeLivePairPass(selection, source, drawing.arrangement, frame_a, frame_b, nullptr);
    CHECK(pass.mode == PreviewCMode::unavailable);
    const auto serial = State(agent).placement.serial;
    auto view = agent.session.FreezeStillView(serial);
    CHECK(view.has_value());
    if (view) {
        CHECK(view->condition.Read() && view->present[0] && view->present[1] && view->ids[0] != view->ids[1]);
        CHECK(!view->drawn && !view->grant && !view->runtime && view->unentered_presses == 0);
        CHECK(view->no_picture.has_value());
        if (view->no_picture) {
            CHECK(view->no_picture->capture_width == pass.capture_width && view->no_picture->capture_height == pass.capture_height &&
                view->no_picture->overlap == pass.OverlapFor(0));
        }
    }
    // Nothing of the position machine was begun: the same freeze is given again, and the position is where it was.
    const auto again = agent.session.FreezeStillView(serial);
    CHECK(again.has_value() && again->no_picture.has_value() && !again->grant);
    CHECK(State(agent).placement.serial == serial);
    // The frames are of one size again: C is drawn, and the freeze is the one of a drawn picture (a grant, the drawn plan, the runtime).
    {
        std::lock_guard lock(world.mutex);
        world.b = TexturedPixels(2);
    }
    std::optional<WpdAgentV2CompositeFramePayload> picture;
    CHECK(PumpUntil(agent, [&] {
        picture = CompositeFrame(agent);
        return picture && !agent.session.CompositeUndrawableByCondition() && picture->placement_serial == State(agent).placement.serial;
    }, 20000));
    CHECK(PumpUntil(agent, [&] { return agent.session.CanFreezeStillView(); }, 20000));
    if (picture) {
        auto drawn = agent.session.FreezeStillView(picture->placement_serial);
        CHECK(drawn && drawn->grant && drawn->drawn && drawn->runtime && !drawn->no_picture);
        if (drawn && drawn->runtime) drawn->runtime->EndCapture();
    }
    StopAndWait(agent);
}

void DrawsWithP(const fs::path& folder, const fs::path& rotated_folder) {
    for (const bool rotated : {false, true}) {
        for (const bool synthetic : {false, true}) {
            ClearLog();
            const auto& root = rotated ? rotated_folder : folder;
            const auto mount = rotated ? m2::MountOrientation::rotated_180 : m2::MountOrientation::normal;
            const std::optional<LiveViewMaps> maps = synthetic ? std::optional<LiveViewMaps>(synthetic_live_view_maps::SyntheticD810Maps(kFrameWidth, kFrameHeight))
                                                               : std::nullopt;
            const std::string label = std::string(rotated ? "rotated" : "normal") + (synthetic ? " synthetic S" : " nominal S");
            Agent agent(Boundaries(root, maps));
            const auto picture = StartAndDraw(agent);
            Expect(picture.has_value(), "picture: " + label);
            if (!picture) continue;
            const auto state = State(agent);
            Expect(state.composite.status == WpdAgentV2CompositeStatus::Drawn && state.composite.frame_number >= picture->frame_number, "drawn: " + label);
            Expect(state.placement.source == WpdAgentV2PlacementSource::FixedCondition && state.placement.serial == 1, "the condition's P, serial 1: " + label);
            Expect(picture->placement_serial == 1, "the picture says the P it was drawn with: " + label);
            // The picture is the development preview's picture of the same frames.
            const auto reference = ReferenceSha(root, mount, maps ? &*maps : nullptr);
            Expect(ShaOfFakeJpeg(picture->jpeg) == reference, "the pixels are the preview's: " + label);
            const auto last = agent.session.LastPicture();
            Expect(last && last->width == picture->width && last->height == picture->height && last->pixels.width == picture->width, "the JPEG has C's size: " + label);
            Expect(RowText(state, "position") == "位置: 校正の時のまま", "position row: " + label);
            Expect(RowText(state, "seamVideo") == AgentSeamVideoRowText(), "seamVideo row: " + label);
            const auto still = RowText(state, "seamStill");
            Expect(still == AgentSeamStillRowText(1.0, 1016) && still.find(" mm（1 px）: まだ撮影していません") != std::string::npos, "seamStill row: " + still);
            Expect(RowText(state, "viewMap") == AgentViewMapRowText(synthetic), "viewMap row: " + label);
            Expect(Row(state, "status") == nullptr, "no status row while a picture of P is out: " + label);
            Expect(state.level[0].position == "左側のカメラ" && state.level[1].position == "右側のカメラ" && state.step_cameras[0].text == "右側の映像",
                "position words from the condition: " + label);
            Expect(LogHas(synthetic ? "live_view_map_given=1" : "live_view_map=nominal"), "the log line of S: " + label);
            Expect(LogHas("C agent_condition result=read condition_tag="), "the condition read line: " + label);
        }
    }
}

// The cameras named in the line of the live position, through the session (#463 L1): the session gives the runtime the placement of the
// condition it read (LiveRuntimeSetup::rig_placement), and with today's placement, normal or turned by 180 degrees, the line names CAM-A as the
// reference and CAM-B as the target, as it always has. (Camera B on the left needs a provisional condition, which this host does not make: the
// line of that placement is fixed by the runtime's tests.)
void PlacementLineNamesTheCameras(const fs::path& folder, const fs::path& rotated_folder) {
    for (const bool rotated : {false, true}) {
        ClearLog();
        const std::string label = rotated ? "rotated" : "normal";
        Agent agent(Boundaries(rotated ? rotated_folder : folder));
        Expect(StartAndDraw(agent).has_value(), "picture: " + label);
        const auto condition = agent.session.ConditionInForce();
        Expect(condition && condition->Read() && m2::AliasAt(condition->rig.placement, m2::RigSide::left) == "CAM-A", "today's placement is read: " + label);
        const std::string head = "C live_placement serial=";
        Expect(PumpUntil(agent, [&] { return LogHas(head); }, 10000), "the line of the live position is written: " + label);
        std::string line;
        for (const auto& logged : LogCopy()) {
            if (logged.find(head) != std::string::npos) {
                line = logged;
                break;
            }
        }
        Expect(line.find(" drawn=1 reference_camera=CAM-A target_camera=CAM-B ") != std::string::npos, "CAM-A is the reference: " + line);
        Expect(line.find(" drawn=1 " + LivePlacementCameraFields() + " ") != std::string::npos, "the names of before: " + label);
        StopAndWait(agent);
    }
}

// The words of the level and of the hand step on a placement that no condition covers (#463 L2): no composite is drawn, and the words still
// say the sides of the placement in force and not the registered place (1 台目 / 2 台目). With camera B on the left, CAM-A is the right one and
// the picture that a step moves is the right side's. The condition's own placement again says the words of the condition.
void PositionWordsOfAnUncoveredPlacement(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    const auto today = agent.session.RigView();
    CHECK(today.calibrated && !today.uncovered);
    auto state = State(agent);
    CHECK(state.level.size() == 2 && state.level[0].position == "左側のカメラ" && state.level[1].position == "右側のカメラ" &&
        state.step_cameras.size() == 1 && state.step_cameras[0].text == "右側の映像");
    // This host makes no provisional condition: camera B on the left is a placement that no condition covers.
    (void)agent.session.ChangeRigLayout(m2::SwapSides(today.placement));
    const auto uncovered = agent.session.ConditionInForce();
    CHECK(uncovered && uncovered->code == AgentConditionCode::layout_uncovered && agent.session.RigView().uncovered);
    state = State(agent);
    CHECK(state.level.size() == 2 && state.level[0].alias == "CAM-A" && state.level[0].position == "右側のカメラ" &&
        state.level[1].alias == "CAM-B" && state.level[1].position == "左側のカメラ");
    CHECK(state.step_cameras.size() == 1 && state.step_cameras[0].alias == "CAM-B" && state.step_cameras[0].text == "右側の映像");
    for (const auto& entry : state.level) CHECK(entry.position.find("台目") == std::string::npos && entry.position.find("CAM-") == std::string::npos);
    // The cameras run on: nothing of the change was sent to them.
    CHECK(state.cameras.size() == 2 && state.cameras[0].state != WpdAgentCameraState::Failed && state.cameras[1].state != WpdAgentCameraState::Failed);
    // Back to the condition's own placement: the words of the condition.
    (void)agent.session.ChangeRigLayout(today.placement);
    const auto back = agent.session.ConditionInForce();
    CHECK(back && back->Read());
    state = State(agent);
    CHECK(state.level.size() == 2 && state.level[0].position == "左側のカメラ" && state.level[1].position == "右側のカメラ" &&
        state.step_cameras.size() == 1 && state.step_cameras[0].text == "右側の映像");
    StopAndWait(agent);
    // After Live stops, a placement changed again says its sides without a session (the order of the placement now, as before #463 L2).
    (void)agent.session.ChangeRigLayout(m2::SwapSides(today.placement));
    state = State(agent);
    CHECK(state.level.size() == 2 && state.level[0].position == "右側のカメラ" && state.level[1].position == "左側のカメラ" &&
        state.step_cameras.size() == 1 && state.step_cameras[0].text == "右側の映像");
}

void PlacementGoesOn(const fs::path& folder) {
    // A folder of its own, whose condition is replaced below.
    const auto root = NewFolder("carry");
    for (const auto& entry : fs::directory_iterator(folder)) fs::copy(entry.path(), root / entry.path().filename(), fs::copy_options::recursive);
    Agent agent(Boundaries(root));
    CHECK(StartAndDraw(agent).has_value());
    CHECK(State(agent).placement.serial == 1);
    StopAndWait(agent);
    auto state = State(agent);
    CHECK(state.composite.status == WpdAgentV2CompositeStatus::Unavailable && RowText(state, "status") == kAgentCompositeLiveStoppedText);
    CHECK(state.placement.source == WpdAgentV2PlacementSource::FixedCondition && state.placement.serial == 1);
    std::string code;
    CHECK(!CompositeFrame(agent, &code) && code == "CompositeFrameUnavailable");
    // The same condition: P and its serial stay.
    const auto again = StartAndDraw(agent);
    CHECK(again && again->placement_serial == 1 && State(agent).placement.serial == 1);
    StopAndWait(agent);
    // Another condition: P is the new condition's, and the serial goes on from where it was.
    const auto other = MakeSettings("other", false, kOtherRegion);
    std::error_code ignored;
    fs::remove_all(root, ignored);
    fs::create_directories(root);
    for (const auto& entry : fs::directory_iterator(other)) fs::copy(entry.path(), root / entry.path().filename(), fs::copy_options::recursive);
    const auto changed = StartAndDraw(agent);
    CHECK(changed && changed->placement_serial == 2 && State(agent).placement.serial == 2);
    CHECK(changed && ShaOfFakeJpeg(changed->jpeg) == ReferenceSha(root, m2::MountOrientation::normal, nullptr));
    fs::remove_all(other, ignored);
    fs::remove_all(root, ignored);
}

// #471: a condition placed in the folder while Live View runs, or while a start still looks for the bodies, is read by ReloadCondition and
// drawn without a stop and a start by hand (a position that a person kept as the calibration on the result screen). The cameras run on. With
// Live View stopped nothing begins.
void ConditionIsReloadedWhileLiveRuns(const fs::path& folder) {
    const auto place = [](const fs::path& from, const fs::path& to) {
        std::error_code ignored;
        fs::remove_all(to, ignored);
        fs::create_directories(to);
        for (const auto& entry : fs::directory_iterator(from)) fs::copy(entry.path(), to / entry.path().filename(), fs::copy_options::recursive);
    };
    const auto drawn_with = [](Agent& agent, const fs::path& root) {
        const auto reference = ReferenceSha(root, m2::MountOrientation::normal, nullptr);
        return PumpUntil(agent, [&] {
            const auto picture = CompositeFrame(agent);
            return picture && picture->placement_serial == State(agent).placement.serial && ShaOfFakeJpeg(picture->jpeg) == reference;
        }, 20000);
    };
    const auto other = MakeSettings("reload-other", false, kOtherRegion);
    std::error_code ignored;
    // While Live View runs.
    {
        const auto root = NewFolder("reload-running");
        place(folder, root);
        Agent agent(Boundaries(root));
        CHECK(StartAndDraw(agent).has_value());
        const auto before = agent.session.ConditionInForce();
        CHECK(before && before->Read());
        place(other, root);
        agent.session.ReloadCondition();
        const auto after = agent.session.ConditionInForce();
        CHECK(before && after && after->Read() && after->sha256 != before->sha256);
        CHECK(drawn_with(agent, root));
        const auto state = State(agent);
        CHECK(state.cameras.size() == 2 && state.cameras[0].state == WpdAgentCameraState::Live && state.cameras[1].state == WpdAgentCameraState::Live);
        StopAndWait(agent);
        // Stopped: the next start reads the condition; the reload begins no session and draws nothing.
        place(folder, root);
        agent.session.ReloadCondition();
        CHECK(!agent.session.LanesRunning());
        std::string code;
        CHECK(!CompositeFrame(agent, &code) && code == "CompositeFrameUnavailable");
        const auto again = StartAndDraw(agent);
        CHECK(again && ShaOfFakeJpeg(again->jpeg) == ReferenceSha(root, m2::MountOrientation::normal, nullptr));
        StopAndWait(agent);
        fs::remove_all(root, ignored);
    }
    // While a start still looks for the bodies: the lanes that the press began had read the condition of before.
    {
        const auto root = NewFolder("reload-looking");
        place(folder, root);
        Agent agent(Boundaries(root));
        world.discover_ms = 3000;
        CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
        const auto before = agent.session.ConditionInForce();
        place(other, root);
        agent.session.ReloadCondition();
        const auto looking = State(agent);
        world.discover_ms = 0;
        CHECK(looking.cameras.size() == 2 && looking.cameras[0].state == WpdAgentCameraState::Starting && looking.cameras[0].frame_count == 0);
        const auto after = agent.session.ConditionInForce();
        CHECK(before && before->Read() && after && after->Read() && after->sha256 != before->sha256);
        CHECK(agent.session.LanesRunning());
        CHECK(drawn_with(agent, root));
        StopAndWait(agent);
        fs::remove_all(root, ignored);
    }
    world.discover_ms = 0;
    fs::remove_all(other, ignored);
}

// A condition that the Agent cannot use is said with a fixed sentence; nothing of the folder or of an exception leaves the Agent.
void ConditionRefused() {
    const std::string needle = "zq7needleuser";
    struct Case {
        std::string name;
        std::function<void(const fs::path&)> write;
        AgentConditionCode code;
    };
    const std::vector<Case> cases{
        {"absent", [](const fs::path&) {}, AgentConditionCode::absent},
        {"damaged", [](const fs::path& root) { WriteAll(AgentConditionFile(root), "{\"schema\":\"a0.wpd-fixed-composite-condition.v3\",\"x\":"); },
            AgentConditionCode::invalid},
        {"mount", [](const fs::path& root) { WriteAll(root / kMountOrientationSettingsName, "{\"schema\":1}"); }, AgentConditionCode::mount_unreadable},
        {"v2",
            [](const fs::path& root) {
                WriteAll(root / kMergePolicySettingsName,
                    "{\"schema\":\"a0.wpd-merge-policy.v1\",\"rotationAutoCorrectionMaxDegrees\":2,\"scaleAutoCorrectionMaxPercent\":1}");
                FixedConditionV2Request request;
                request.profile = profile_path;
                request.settings_folder = root;
                request.region_um = kRegion;
                request.dpi = 1016;
                const auto made = MakeToolCondition(request);
                Expect(made.made, "the tool made a condition v2: " + made.message);
            },
            AgentConditionCode::not_v3},
        {"profile-absent",
            [](const fs::path& root) {
                MakeConditionV3In(root, false, kRegion);
                const auto copy = ProfileCopyOf(root);
                Expect(!copy.empty(), "the profile copy is found");
                std::error_code ignored;
                fs::remove(copy, ignored);
            },
            AgentConditionCode::profile_absent},
        {"profile-differs",
            [](const fs::path& root) {
                MakeConditionV3In(root, false, kRegion);
                const auto copy = ProfileCopyOf(root);
                Expect(!copy.empty(), "the profile copy is found");
                WriteAll(copy, ReadAll(copy) + " ");
            },
            AgentConditionCode::profile_differs},
    };
    for (const auto& c : cases) {
        ClearLog();
        answers_seen.clear();
        const auto root = NewFolder(needle + "-" + c.name);
        c.write(root);
        const auto read = ReadAgentCondition(root, kHash);
        Expect(read.code == c.code, "the code of the reading: " + c.name);
        Agent agent(Boundaries(root));
        Expect(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted", "StartLive is accepted without a condition: " + c.name);
        Expect(PumpUntil(agent, [&] { const auto s = State(agent); return s.cameras.size() == 2 && s.cameras[0].state == WpdAgentCameraState::Live; }, 5000),
            "the session runs: " + c.name);
        const auto state = State(agent);
        Expect(state.composite.status == WpdAgentV2CompositeStatus::Unavailable, "no picture: " + c.name);
        Expect(RowText(state, "status") == AgentConditionText(c.code), "the fixed sentence: " + c.name);
        Expect(Row(state, "seamStill") == nullptr && Row(state, "position") == nullptr, "no row of a condition: " + c.name);
        Expect(!StepAllowed(state) && StepReason(state) == kAgentStepReasonNoCondition, "no step without a condition: " + c.name);
        Expect(state.placement.source == WpdAgentV2PlacementSource::None, "no position: " + c.name);
        Expect(LogHas("C agent_condition result=" + std::string(AgentConditionLogCode(c.code))), "the log code: " + c.name);
        StopAndWait(agent);
        for (const auto& answer : answers_seen) Expect(answer.find(needle) == std::string::npos, "the folder is not in an answer: " + c.name);
        for (const auto& line : LogCopy()) Expect(line.find(needle) == std::string::npos, "the folder is not in the log: " + c.name);
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }
    // A condition of the right file but not v3 is its own code (a record of v1 is refused before it is used).
    CHECK(AgentConditionText(AgentConditionCode::not_v3).find("v3") != std::string::npos);
    // Every sentence of the table is allowed text of the pipe and is fixed (not empty except for `read`).
    for (const auto& entry : kAgentConditionCodes) {
        const auto text = AgentConditionText(entry.code);
        Expect(entry.code == AgentConditionCode::read ? text.empty() : IsWpdAgentV2NonEmptyText(text), "allowed sentence: " + std::string(entry.log_code));
    }
}

// A condition v3 decides the mount (#463): the mount file of the settings folder is read only when there is no condition, so a mount file that
// cannot be read does not stop a condition that can be read, and the condition's own count is what is drawn.
void ConditionDoesNotNeedTheMountFile() {
    const auto root = MakeSettings("mount-file-with-condition", false, kRegion);
    WriteAll(root / kMountOrientationSettingsName, "{\"schema\":1}");
    const auto read = ReadAgentCondition(root, kHash);
    CHECK(read.code == AgentConditionCode::read && read.Read() && read.mount == m2::MountOrientation::normal);
    CHECK(read.rig.placement == m2::RigPlacement{} && !read.rig.provisional && read.rig.drawing_sha256 == read.sha256);
    RemoveAll(root);
}

// The log line form: no SHA-256 in full, the tag of eight digits.
void LogLines() {
    const std::string sha(64, 'a');
    CHECK(AgentShortHashes("C live_placement condition_sha256=" + sha + " x=1") == "C live_placement condition_sha256=aaaaaaaa x=1");
    CHECK(AgentShortHashes("short=" + std::string(63, 'b')) == "short=" + std::string(63, 'b'));
    CHECK(AgentConditionTag(sha) == "aaaaaaaa" && AgentConditionTag("xyz") == "none");
    std::vector<std::string> every;
    {
        std::lock_guard lock(log_mutex);
        every = all_log_lines;
    }
    std::size_t whole = 0;
    std::string first;
    for (const auto& line : every) {
        std::size_t run = 0, longest = 0;
        for (const char c : line) {
            run = std::isxdigit(static_cast<unsigned char>(c)) ? run + 1 : 0;
            longest = std::max(longest, run);
        }
        if (longest >= 64 && whole++ == 0) first = line.substr(0, 80);
    }
    Expect(whole == 0, "no whole SHA-256 in any log line of the run (" + std::to_string(every.size()) + " lines): " + first);
    // The sweep is not empty: the lines of the condition's reading, which carry the tag of the hash, are among them.
    bool tagged = false;
    for (const auto& line : every) tagged = tagged || line.find("C agent_condition result=read condition_tag=") != std::string::npos;
    Expect(every.empty() || tagged, "the sweep holds the lines of the sessions");
}

// The press id ledger behind the real session: a full table of the control presses refuses a StartLive and still judges a StopLive.
void ControlLedger(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    // 1,023 more control presses: StartLive while Live runs is not allowed, and its id is remembered.
    int refused = 0;
    for (std::size_t index = 1; index < kWpdAgentV2ControlLedgerCapacity; ++index) {
        if (Press(agent, WpdAgentV2Press::StartLive) == "PressNotAllowed") ++refused;
    }
    CHECK(refused == static_cast<int>(kWpdAgentV2ControlLedgerCapacity) - 1);
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressIdTableFull");
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");
    CHECK(LogHas("agent_press_ledger=control-full press=StopLive remembered=0"));
    CHECK(PumpUntil(agent, [&] { return State(agent).composite.status == WpdAgentV2CompositeStatus::Unavailable; }, 10000));
    // A repeated id is refused whatever it carried.
    const auto id = NextPressId();
    CHECK(Press(agent, WpdAgentV2Press::StepPosition, "CAM-A", WpdAgentV2Direction::Left, WpdAgentV2StepSize::Fine, 0, id) == "CameraNotMovable");
    CHECK(Press(agent, WpdAgentV2Press::StepPosition, "CAM-B", WpdAgentV2Direction::Left, WpdAgentV2StepSize::Fine, 0, id) == "PressAlreadySeen");
    // The ending stops the lanes and the workers.
    CHECK(agent.dispatcher.Shutdown());
    CHECK(LogHas("agent_shutdown=closed"));
}

// Waits until P's serial is `serial` and the picture on the pipe was drawn with it (the hand lane may still be busy).
bool DrawnAt(Agent& agent, std::uint32_t serial) {
    return PumpUntil(agent, [&] {
        const auto state = State(agent);
        const auto picture = CompositeFrame(agent);
        return state.placement.serial == serial && picture && picture->placement_serial == serial;
    });
}

void HandSteps(const fs::path& folder) {
    ClearLog();
    const auto root = NewFolder("hand");
    for (const auto& entry : fs::directory_iterator(folder)) fs::copy(entry.path(), root / entry.path().filename(), fs::copy_options::recursive);
    Agent agent(Boundaries(root));
    // Before Live: not allowed (the press is judged by the session's rule, after the ledger and the reference camera).
    CHECK(Step(agent, WpdAgentV2Direction::Right, 0) == "PressNotAllowed");
    CHECK(Press(agent, WpdAgentV2Press::StepPosition, "CAM-A", WpdAgentV2Direction::Right, WpdAgentV2StepSize::Coarse, 0) == "CameraNotMovable");
    CHECK(StartAndDraw(agent).has_value());
    auto state = State(agent);
    CHECK(StepAllowed(state) && state.placement.serial == 1);
    // One press, against the picture on the screen: P moves by hand, the picture follows, and the row says the amounts.
    CHECK(Step(agent, WpdAgentV2Direction::Right, 1) == "PressAccepted");
    CHECK(DrawnAt(agent, 2));
    state = State(agent);
    CHECK(state.placement.source == WpdAgentV2PlacementSource::Manual);
    const auto one = LiveHandCountsOf(LiveHandButton::right, false);
    CHECK(RowText(state, "position") == "位置: 手で直した位置（" + LiveHandMovesText(one) + "。手で直す前の位置から）");
    // The picture is drawn with the plan baked for the new P (the runtime's), not with the condition's.
    const auto runtime = agent.session.PositionRuntime();
    CHECK(runtime && runtime->Status().placement.hand_entered && runtime->Status().placement.hand_entered->seam_dx == one.seam_dx);
    // A picture older than the last change that no hand step made: accepted on the pipe, nothing added, and the band says it.
    CHECK(Step(agent, WpdAgentV2Direction::Right, 0) == "PressAccepted");
    state = State(agent);
    CHECK(state.placement.serial == 2 && HandNotice(state) == LiveHandSeenSerialStaleText());
    CHECK(LogHas("refused=seen-serial-stale"));
    // A serial that P has not reached: the same sentence, another code in the log.
    CHECK(Step(agent, WpdAgentV2Direction::Right, 99) == "PressAccepted");
    CHECK(State(agent).placement.serial == 2 && LogHas("refused=seen-serial-ahead"));
    // A burst against the same picture: the presses wait and are added up (as in the window), P ends at the sum.
    for (int i = 0; i < 3; ++i) CHECK(Step(agent, WpdAgentV2Direction::Up, 2, WpdAgentV2StepSize::Fine) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] {
        const auto r = agent.session.PositionRuntime();
        const auto entered = r ? r->Status().placement.hand_entered : std::nullopt;
        const auto picture = CompositeFrame(agent);
        return entered && entered->seam_dy == 3 * LiveHandCountsOf(LiveHandButton::up, true).seam_dy && picture &&
            picture->placement_serial == State(agent).placement.serial;
    }));
    // The smallest step adds one pixel to what was entered.
    CHECK(Step(agent, WpdAgentV2Direction::Up, State(agent).placement.serial, WpdAgentV2StepSize::Pixel) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] {
        const auto r = agent.session.PositionRuntime();
        const auto entered = r ? r->Status().placement.hand_entered : std::nullopt;
        const auto picture = CompositeFrame(agent);
        return entered && entered->seam_dy == 3 * LiveHandCountsOf(LiveHandButton::up, true).seam_dy + LiveHandCountsOf(LiveHandButton::up, LiveHandStepSize::pixel).seam_dy &&
            picture && picture->placement_serial == State(agent).placement.serial;
    }));
    CHECK(LogHas("button=up step=pixel"));
    const auto after_burst = State(agent).placement.serial;
    CHECK(after_burst > 2);
    // The edge: pressing on to one side ends at the edge of the range (or where the seam would leave the overlap), which is said in the
    // development preview's words and does not move P.
    const auto refused = [](const std::string& text) { return text.rfind("範囲の端です", 0) == 0 || text.rfind("この位置では", 0) == 0; };
    std::string notice;
    std::uint32_t before_refusal = 0;
    for (int i = 0; i < 60 && !refused(notice); ++i) {
        before_refusal = State(agent).placement.serial;
        CHECK(Step(agent, WpdAgentV2Direction::Left, before_refusal) == "PressAccepted");
        PumpUntil(agent, [&] {
            const auto picture = CompositeFrame(agent);
            return !agent.session.HandBusy() && picture && picture->placement_serial == State(agent).placement.serial;
        }, 30000);
        notice = HandNotice(State(agent));
    }
    Expect(refused(notice), "the edge is said: " + notice);
    const auto after_refusal = State(agent).placement.serial;
    Expect(after_refusal == before_refusal, "a refused step does not move P: " + std::to_string(before_refusal) + " -> " + std::to_string(after_refusal));
    // Live stopped and started again with the same condition: the hand-set P stays, with its serial.
    const auto manual_serial = State(agent).placement.serial;
    StopAndWait(agent);
    CHECK(Step(agent, WpdAgentV2Direction::Left, manual_serial) == "PressNotAllowed");
    const auto again = StartAndDraw(agent);
    CHECK(again && again->placement_serial == manual_serial && State(agent).placement.source == WpdAgentV2PlacementSource::Manual);
    // What the hand lane said in the session before is not said in this one (nothing was dropped when it began).
    CHECK(HandNotice(State(agent)) == "<none>");
    StopAndWait(agent);
    // Another condition: P is the condition's again (serial + 1), and a press made against a picture from before is refused as stale.
    const auto other = MakeSettings("hand-other", false, kOtherRegion);
    std::error_code ignored;
    fs::remove_all(root, ignored);
    fs::create_directories(root);
    for (const auto& entry : fs::directory_iterator(other)) fs::copy(entry.path(), root / entry.path().filename(), fs::copy_options::recursive);
    const auto changed = StartAndDraw(agent);
    CHECK(changed && changed->placement_serial == manual_serial + 1);
    CHECK(State(agent).placement.source == WpdAgentV2PlacementSource::FixedCondition);
    CHECK(HandNotice(State(agent)) == "<none>");
    ClearLog();
    CHECK(Step(agent, WpdAgentV2Direction::Right, manual_serial) == "PressAccepted");
    state = State(agent);
    CHECK(state.placement.serial == manual_serial + 1 && HandNotice(state) == LiveHandSeenSerialStaleText() && LogHas("refused=seen-serial-stale"));
    // A press, then the ending at once: the lanes stop before the workers and nothing is left running.
    CHECK(Step(agent, WpdAgentV2Direction::Right, manual_serial + 1) == "PressAccepted");
    CHECK(agent.dispatcher.Shutdown());
    CHECK(LogHas("agent_shutdown=closed"));
    fs::remove_all(other, ignored);
    fs::remove_all(root, ignored);
}

// ---- Presses that wait while a check is held (the session's test boundary holds the check inside the gate) ----
// With P drawn: one press starts a check, which is held; two more wait behind it. Returns P's serial.
std::uint32_t HoldACheckWithTwoWaiting(Agent& agent) {
    const auto serial = State(agent).placement.serial;
    const int entered = world.checks_entered;
    world.check_held = true;
    CHECK(Step(agent, WpdAgentV2Direction::Right, serial) == "PressAccepted");
    const auto limit = Clock::now() + std::chrono::seconds(10);
    while (world.checks_entered == entered && Clock::now() < limit) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(world.checks_entered == entered + 1);
    for (int i = 0; i < 2; ++i) CHECK(Step(agent, WpdAgentV2Direction::Up, serial) == "PressAccepted");
    CHECK(LogHas("route=") && LogHas(" queued=2 "));
    CHECK(agent.session.HandBusy());
    return serial;
}

// StopLive while a check runs and two presses wait: the two are dropped with the development preview's sentence of a stop, in the lane's
// log line and in the Agent's own; P does not move. The next session begins with no sentence.
void PressesDroppedByTheStop(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    const auto serial = HoldACheckWithTwoWaiting(agent);
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");
    world.check_held = false;
    const auto lost = LiveHandQueueLostText(2, true);
    CHECK(PumpUntil(agent, [&] { return HandNotice(State(agent)) == lost; }, 30000));
    CHECK(LogHas("C ui_live_hand_presses_dropped reason=live-stopped presses=2 "));
    CHECK(LogHas("C agent_hand_lost_by_stop presses=2 "));
    CHECK(!LogHas("reason=session-begin"));
    CHECK(State(agent).placement.serial == serial);
    CHECK(PumpUntil(agent, [&] { return State(agent).presses[0].allowed; }));
    // The step that the check accepted before the stop goes with P into the next session (it is drawn there); the sentence goes.
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(HandNotice(State(agent)) == "<none>");
    CHECK(DrawnAt(agent, serial + 1));
    CHECK(State(agent).placement.source == WpdAgentV2PlacementSource::Manual);
}

// ---- StartLive while the session before has not ended (#457) ----
// StartLive is refused at once while the check of a hand step of the session before still runs or waits, or while the loop of C and the bake have not
// ended: nothing is started, and nothing waits inside the host lock for the check. Stage 1's own rule comes first (a press that stage 1 refuses is
// refused with stage 1's sentence and says nothing in the log); the line of the refusal is the sign that stage 1 would have allowed the start.
constexpr const char* kStartRefusedLine = "C agent_live_start_refused reason=previous-session-ending";

std::size_t LogCount(const std::string& part) {
    std::size_t count = 0;
    for (const auto& line : LogCopy()) if (line.find(part) != std::string::npos) ++count;
    return count;
}

bool BothCamerasStopped(Agent& agent) {
    const auto state = State(agent);
    return state.cameras.size() == 2 && state.cameras[0].state == WpdAgentCameraState::Stopped && state.cameras[1].state == WpdAgentCameraState::Stopped;
}

// Presses StartLive (every press is refused) until the log says that stage 1 would have allowed it, so that the refusal that remains is the wait for
// the session before. False when a press is taken, or at the limit.
bool WaitUntilOnlyTheWaitRefuses(Agent& agent) {
    const auto limit = Clock::now() + std::chrono::seconds(20);
    while (Clock::now() < limit) {
        agent.dispatcher.Tick();
        const auto before = LogCount(kStartRefusedLine);
        if (Press(agent, WpdAgentV2Press::StartLive) != "PressNotAllowed") return false;
        if (LogCount(kStartRefusedLine) > before) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

// Live runs and P is drawn; a check is held with two presses waiting; StopLive is taken and both cameras stop. Returns P's serial. The check is
// still held when this returns.
std::uint32_t HeldCheckAndLiveStopped(Agent& agent) {
    CHECK(StartAndDraw(agent).has_value());
    const auto serial = HoldACheckWithTwoWaiting(agent);
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { return BothCamerasStopped(agent); }));
    CHECK(world.check_held && agent.session.HandBusy() && agent.session.LiveStartWaitsForSessionEnd());
    return serial;
}

// A StartLive while the check is held: the answer comes back while the check is still held (so it did not wait for it, whatever the clock says), the
// state rows are read meanwhile, a refused press makes no starter, no search for the bodies and no camera, and after the release exactly one start
// is taken, with the position that the check accepted.
void StartLiveRefusedWhileACheckIsHeld(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    const auto serial = HeldCheckAndLiveStopped(agent);
    const int entered = world.checks_entered;
    CHECK(WaitUntilOnlyTheWaitRefuses(agent));

    // The answer of a press: at once, with the check still held.
    const auto began = Clock::now();
    const auto answer = Press(agent, WpdAgentV2Press::StartLive);
    const auto took = Clock::now() - began;
    CHECK(answer == "PressNotAllowed");
    CHECK(world.check_held && !world.check_hold_expired);
    CHECK(took < std::chrono::seconds(1));

    // The row of StartLive says the same sentence as stage 1's sentence of a session that ends.
    auto state = State(agent);
    CHECK(world.check_held);
    CHECK(state.presses.size() == 3 && !state.presses[0].allowed && state.presses[0].reason == kAgentReasonStopping);
    CHECK(state.presses[1].press == WpdAgentV2Press::StopLive && !state.presses[1].allowed);

    // The state is read while presses are made on another thread: all of them are answered, and every read, with the check held.
    constexpr int kRounds = 10;
    std::vector<std::string> wires;
    for (int round = 0; round < kRounds; ++round) {
        WpdAgentV2Request request;
        request.request_id = NextId();
        request.operation = WpdAgentV2Operation::Press;
        request.press = WpdAgentV2Press::StartLive;
        request.press_id = NextPressId();
        wires.push_back(BuildWpdAgentV2Request(request));
    }
    std::atomic<int> refused{0};
    std::thread presser([&] {
        for (const auto& wire : wires)
            if (agent.dispatcher.Handle(wire).find("\"resultCode\":\"PressNotAllowed\"") != std::string::npos) ++refused;
    });
    int reads = 0;
    for (int round = 0; round < kRounds; ++round) {
        const auto read = State(agent);
        if (read.presses.size() == 3 && !read.presses[0].allowed && world.check_held) ++reads;
    }
    presser.join();
    CHECK(refused == kRounds && reads == kRounds);
    CHECK(world.check_held && !world.check_hold_expired);

    // A refused press sends nothing: no search for the bodies, no camera, no new reading of the condition, and the cameras stay stopped. The line of
    // the refusal is there once for every press.
    const int discovered = world.discover_calls, made = world.cameras_made;
    const auto conditions = LogCount("C agent_condition");
    const auto refusals = LogCount(kStartRefusedLine);
    constexpr int kPresses = 3;
    for (int press = 0; press < kPresses; ++press) CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressNotAllowed");
    CHECK(world.discover_calls == discovered && world.cameras_made == made);
    CHECK(LogCount("C agent_condition") == conditions);
    CHECK(LogCount(kStartRefusedLine) == refusals + kPresses);
    CHECK(LogHas(" hand_busy=1 ") && !LogHas(" hand_busy=0 "));
    CHECK(BothCamerasStopped(agent) && !agent.session.LanesRunning());
    CHECK(world.check_held && !world.check_hold_expired);

    // After the release: the check ends, what waited is dropped, and one start is taken. The check is not made again, and its position is P.
    world.check_held = false;
    CHECK(PumpUntil(agent, [&] { return State(agent).presses[0].allowed; }));
    CHECK(!agent.session.LiveStartWaitsForSessionEnd());
    const int total_entered = world.checks_entered;
    CHECK(total_entered == entered);
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { return world.cameras_made == made + 2; }, 10000));
    CHECK(world.discover_calls == discovered + 1 && world.cameras_made == made + 2);
    CHECK(DrawnAt(agent, serial + 1));
    CHECK(State(agent).placement.source == WpdAgentV2PlacementSource::Manual);
    CHECK(world.checks_entered == total_entered);
    CHECK(LogCount("C live_hand_step result=accepted ") == 1);
    CHECK(world.discover_calls == discovered + 1 && world.cameras_made == made + 2);
}

// The loop of C is in the middle of a picture when StopLive comes: stage 1 stops, the loop does not end yet, and StartLive is refused (the row says so
// too) until it has ended; then one start is taken. (The encoder is held inside its call by the test, so that the order does not depend on the clock.)
void StartLiveRefusedWhileTheLanesEnd(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    const int blocked = world.encoder_blocked;
    world.encoder_held = true;
    CHECK(PumpUntil(agent, [&] { return world.encoder_blocked > blocked; }, 10000));
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { return BothCamerasStopped(agent); }));
    CHECK(!agent.session.HandBusy() && agent.session.LiveStartWaitsForSessionEnd() && !agent.session.LanesRunning());
    CHECK(WaitUntilOnlyTheWaitRefuses(agent));
    CHECK(LogHas(" hand_busy=0 lanes_ended=0 quality_accepted=0"));
    const auto state = State(agent);
    CHECK(world.encoder_held && state.presses.size() == 3 && !state.presses[0].allowed && state.presses[0].reason == kAgentReasonStopping);
    const int discovered = world.discover_calls, made = world.cameras_made;
    for (int press = 0; press < 3; ++press) CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressNotAllowed");
    CHECK(world.discover_calls == discovered && world.cameras_made == made);
    world.encoder_held = false;
    CHECK(PumpUntil(agent, [&] { return State(agent).presses[0].allowed; }));
    CHECK(!agent.session.LiveStartWaitsForSessionEnd());
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { return world.cameras_made == made + 2; }, 10000));
    CHECK(world.discover_calls == discovered + 1 && world.cameras_made == made + 2);
    CHECK(DrawnAt(agent, State(agent).placement.serial));
    CHECK(!world.encoder_hold_expired);
}

// What the check found does not depend on the StartLive that was refused meanwhile: the same check is held in a flow with refused presses and in a
// flow without them (the control), and the position of the next session (P, its serial, its source, the amounts that were entered) is the same.
struct NextSession {
    std::uint64_t serial{};
    LivePlacementSource source{};
    std::optional<m2::HandCounts> entered;
    m2::RegisteredMapping mapping;
};
std::optional<NextSession> HeldCheckThenAStart(const fs::path& folder, bool press_while_held) {
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    const auto serial = HoldACheckWithTwoWaiting(agent);
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { return BothCamerasStopped(agent); }));
    if (press_while_held) {
        CHECK(WaitUntilOnlyTheWaitRefuses(agent));
        for (int press = 0; press < 3; ++press) CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressNotAllowed");
    }
    world.check_held = false;
    CHECK(PumpUntil(agent, [&] { return State(agent).presses[0].allowed; }));
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(DrawnAt(agent, serial + 1));
    const auto runtime = agent.session.PositionRuntime();
    if (!runtime) return std::nullopt;
    const auto view = runtime->Status().placement;
    return NextSession{view.serial, view.source, view.hand_entered, view.mapping};
}
void RefusedStartLeavesTheCheckResultAlone(const fs::path& folder) {
    ClearLog();
    const auto refused = HeldCheckThenAStart(folder, true);
    const auto control = HeldCheckThenAStart(folder, false);
    CHECK(refused.has_value() && control.has_value());
    if (!refused || !control) return;
    CHECK(refused->serial == control->serial && refused->source == control->source && refused->source == LivePlacementSource::manual);
    CHECK(refused->entered.has_value() && control->entered.has_value());
    if (refused->entered && control->entered)
        CHECK(refused->entered->seam_dx == control->entered->seam_dx && refused->entered->seam_dy == control->entered->seam_dy &&
            refused->entered->rotation == control->entered->rotation);
    CHECK(SameMappingBits(refused->mapping, control->mapping));
}

// A pair capture takes Live View down while a check is held, and the Live View that follows is not refused by the wait: the close waits for the check
// outside the lock (PollStillClose says "waiting"), then closes, and once the hand lane and the lanes have ended a StartLive is taken.
void CaptureCloseThenStartLive(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    const auto serial = HoldACheckWithTwoWaiting(agent);
    CHECK(agent.session.BeginStillClose());
    for (int poll = 0; poll < 5; ++poll) {
        agent.dispatcher.Tick();
        CHECK(agent.session.PollStillClose() == Session::StillCloseProgress::waiting);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(world.check_held && !world.check_hold_expired);
    world.check_held = false;
    auto progress = Session::StillCloseProgress::waiting;
    CHECK(PumpUntil(agent, [&] { progress = agent.session.PollStillClose(); return progress != Session::StillCloseProgress::waiting; }, 30000));
    CHECK(progress == Session::StillCloseProgress::closed);
    agent.session.EndStillClose();
    // The restart of the capture's Live View is judged by the same decision: nothing waits for it any more.
    CHECK(!agent.session.LiveStartWaitsForSessionEnd());
    const int discovered = world.discover_calls;
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(world.discover_calls == discovered + 1 || PumpUntil(agent, [&] { return world.discover_calls == discovered + 1; }, 10000));
    CHECK(DrawnAt(agent, serial + 1));
    CHECK(!LogHas(kStartRefusedLine));
}

// "Closed" and "may start" are two facts (#457): while the check of a hand step is held after StopLive, stage 1 has closed its session (no run, no starter,
// no close under way), so the camera sessions are closed, yet StartLive's row refuses because of the wait. The work that opens a camera, writes into the
// settings folder or releases a hold reads the first (LiveSessionsClosed); the path that sends StartLive and the rows that recommend it read the second.
void SessionsAreClosedWhileTheWaitHolds(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    (void)HeldCheckAndLiveStopped(agent);
    CHECK(WaitUntilOnlyTheWaitRefuses(agent));
    // The check is held: closed is true, the wait is true, StartLive's row refuses with the sentence of a session that ends, and no worker is under way.
    CHECK(world.check_held && !world.check_hold_expired);
    CHECK(agent.session.LiveSessionsClosed());
    CHECK(agent.session.LiveStartWaitsForSessionEnd());
    CHECK(agent.session.LiveWorkersIdle() && !agent.session.LiveBlocked());
    const auto state = State(agent);
    CHECK(state.presses.size() == 3 && !state.presses[0].allowed && state.presses[0].reason == kAgentReasonStopping);
    CHECK(BothCamerasStopped(agent));
    // The release: the wait ends by itself; closed stays true on every round, and the row follows once the wait is over.
    world.check_held = false;
    CHECK(PumpUntil(agent, [&] {
        CHECK(agent.session.LiveSessionsClosed() && agent.session.LiveWorkersIdle());
        return !agent.session.LiveStartWaitsForSessionEnd();
    }, 30000));
    CHECK(agent.session.LiveSessionsClosed() && agent.session.LiveWorkersIdle());
    CHECK(State(agent).presses[0].allowed);
}

// LiveSessionsClosed is stage 1's own judgment: while nothing waits it equals the row of StartLive, whatever stage 1 is doing (never started, starting,
// running, stopping, closed).
void LiveSessionsClosedIsStageOnesJudgment(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    const auto agrees = [&](const char* when) {
        // Equal only when stage 2 has no wait of its own; with a wait the row also refuses (see SessionsAreClosedWhileTheWaitHolds).
        if (agent.session.LiveStartWaitsForSessionEnd()) return;
        const bool closed = agent.session.LiveSessionsClosed();
        const bool row = State(agent).presses[0].allowed;
        Expect(closed == row, std::string("LiveSessionsClosed equals the row of StartLive when nothing waits: ") + when);
    };
    agrees("never started");
    CHECK(agent.session.LiveSessionsClosed());
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] {
        agrees("starting");
        CHECK(!agent.session.LiveSessionsClosed());
        return CompositeFrame(agent).has_value();
    }));
    agrees("running");
    CHECK(!agent.session.LiveSessionsClosed());
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] {
        agrees("stopping");
        return agent.session.LiveSessionsClosed();
    }));
    agrees("closed");
    CHECK(PumpUntil(agent, [&] { return !agent.session.LiveStartWaitsForSessionEnd(); }));
    CHECK(agent.session.LiveSessionsClosed() && State(agent).presses[0].allowed);
}

// What the camera sessions' safety rests on (v3 reads "closed" as every camera Stopped and LiveSessionsClosed): whenever both hold, no starter, worker or
// close of stage 1 is under way (LiveWorkersIdle). Followed through a start, a stop with a check held, and the release of the check.
void ClosedMeansNoCameraWorkIsUnderWay(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    const auto round = [&] {
        const bool closed = BothCamerasStopped(agent) && agent.session.LiveSessionsClosed();
        if (closed) CHECK(agent.session.LiveWorkersIdle() && !agent.session.LiveBlocked());
        return closed;
    };
    CHECK(round());   // nothing was started yet: closed, and idle
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] {
        CHECK(!round());
        const auto picture = CompositeFrame(agent);
        return picture && picture->placement_serial == State(agent).placement.serial;
    }));
    (void)HoldACheckWithTwoWaiting(agent);
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");
    // Stopping while the check is held: never closed before the workers are idle; once closed, closed stays while the check is held.
    CHECK(PumpUntil(agent, [&] { return round(); }));
    CHECK(world.check_held && agent.session.LiveStartWaitsForSessionEnd());
    for (int again = 0; again < 5; ++again) {
        agent.dispatcher.Tick();
        CHECK(round());
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    world.check_held = false;
    CHECK(PumpUntil(agent, [&] {
        CHECK(round());
        return !agent.session.LiveStartWaitsForSessionEnd();
    }, 30000));
    // A new start leaves the closed state at once and the workers are under way again.
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(!round());
}

// StartLive comes while the check of the session before still runs and two presses wait (#457: the start used to wait for the check inside the host
// lock, and was taken afterwards): it is refused at once and the check is not waited for. The two presses are dropped when the session ends, with the
// development preview's sentence of a stop (not the one of a session start: no session begins while the check runs), and the position that the check
// accepted goes with P into the session that a person starts afterwards. The drop of a session start (Drain) is kept by
// HandLaneDropsWhatWaitsWhenASessionBegins, on the lane alone.
void StartLiveRefusedWhilePressesWait(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    const auto serial = HoldACheckWithTwoWaiting(agent);
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { return BothCamerasStopped(agent); }));
    CHECK(agent.session.HandBusy());
    CHECK(WaitUntilOnlyTheWaitRefuses(agent));
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressNotAllowed");
    // The press did not wait for the check, and nothing of the two presses that wait was dropped by it.
    CHECK(world.check_held && !world.check_hold_expired);
    CHECK(!LogHas("reason=session-begin") && !LogHas("agent_hand_lost_by_stop") && agent.session.HandBusy());
    world.check_held = false;
    const auto lost = LiveHandQueueLostText(2, true);
    CHECK(PumpUntil(agent, [&] { return HandNotice(State(agent)) == lost; }, 30000));
    CHECK(LogHas("C ui_live_hand_presses_dropped reason=live-stopped presses=2 "));
    CHECK(LogHas("C agent_hand_lost_by_stop presses=2 "));
    CHECK(!LogHas("reason=session-begin"));
    CHECK(PumpUntil(agent, [&] { return State(agent).presses[0].allowed; }));
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(HandNotice(State(agent)) == "<none>");
    CHECK(!LogHas("reason=session-begin"));
    CHECK(DrawnAt(agent, serial + 1));
    CHECK(State(agent).placement.source == WpdAgentV2PlacementSource::Manual);
}

// The lane alone, as a session start meets it: a check runs, two presses wait, and the session begins (AgentHandSessionEnds). The start waits for the
// check, takes its result, drops the two presses with the sentence of a session start, and the line says so. No Agent session reaches this any more
// (a StartLive is refused while a check runs, #457), so the lane is driven as in LaneWaitsForItsCheck.
void HandLaneDropsWhatWaitsWhenASessionBegins(const fs::path& folder) {
    const auto source = LoadFixedPreviewSource(AgentConditionFile(folder), kHash);
    CHECK(source.loaded_v3.has_value());
    if (!source.loaded_v3) return;
    const auto& loaded = *source.loaded_v3;
    std::atomic<bool> hold{true};
    std::atomic<int> entered{0};
    LiveRegistrationRuntime::Config config;
    config.base_pose = loaded.condition.base_pose;
    config.live_enabled = false;
    config.condition_sha256 = loaded.file_sha256;
    config.hand_check = [&](const m2::RegisteredMapping& base, const m2::HandCounts&) {
        ++entered;
        while (hold) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        LiveHandCheck check;
        check.status = LiveHandCheck::Status::accepted;
        check.mapping = base;
        check.mapping.pose.tx_mm += 0.05;
        return check;
    };
    auto runtime = std::make_shared<LiveRegistrationRuntime>(std::move(config), loaded.profile.parameters);
    const auto choice = ChoosePreviewC(source, m2::MountOrientation::normal, kFrameWidth, kFrameHeight);
    CHECK(choice.mode == PreviewCMode::fixed_composite);
    runtime->PublishBase(choice.plan);
    std::vector<std::string> lines;
    std::mutex lines_mutex;
    LiveHandHost host;
    host.runtime = [runtime] { return runtime; };
    host.drawn_plan = [runtime] { return runtime->BasePlan(); };
    host.stopping = [] { return false; };
    host.closing = [] { return false; };
    host.log = [&](const std::string& line) {
        std::lock_guard lock(lines_mutex);
        lines.push_back(line);
    };
    host.redact = [](std::string_view) { return std::string("redacted"); };
    auto lane = std::make_unique<LiveHandLane>(std::move(host));
    const auto serial = runtime->Status().placement.serial;
    CHECK(AgentHandPress(*lane, LiveHandButton::right, LiveHandStepSize::coarse, serial) == LiveHandPressResult::started);
    const auto limit = Clock::now() + std::chrono::seconds(10);
    while (entered == 0 && Clock::now() < limit) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(entered == 1);
    for (int press = 0; press < 2; ++press) CHECK(AgentHandPress(*lane, LiveHandButton::up, LiveHandStepSize::coarse, serial) == LiveHandPressResult::queued);
    CHECK(lane->Busy() && lane->queued_presses == 2);
    std::atomic<bool> ended{false};
    unsigned dropped = 0;
    std::thread session_ends([&] {
        dropped = AgentHandSessionEnds(*lane);
        ended = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    CHECK(!ended);   // the start waits for the check that runs
    hold = false;
    session_ends.join();
    CHECK(ended && dropped == 2);
    CHECK(lane->notice == LiveHandQueueLostText(2));
    CHECK(!lane->Busy() && lane->queued_presses == 0);
    {
        std::lock_guard lock(lines_mutex);
        bool line = false;
        for (const auto& text : lines) line = line || text == "C ui_live_hand_presses_dropped reason=session-begin presses=2 quality_accepted=0";
        CHECK(line);
    }
    // The position that the check accepted is in the machine that the next session carries over.
    CHECK(runtime->Status().placement.hand_wanted.has_value() || runtime->Status().placement.source == LivePlacementSource::manual);
}

// "自動に戻す" from the pipe (#437). The stage 3 product's boundary hands the press to ReturnToAutomatic of this session, so these are the cases of the
// button on the real session and the real lanes:
//  - Live is not running: not allowed, nothing is said or changed;
//  - the picture the person saw is judged as a hand step's is (older than the last change that no hand step made, or ahead of P): taken, said, nothing changed;
//  - nothing was entered by hand: taken and said, P is not changed;
//  - after hand steps: P goes back to the condition's position to the bit, with its source and no hand mark, the picture follows, the frozen view of the
//    next pair capture is given that position (what the JPEG is made with), and the band says where P went (the placementNote row);
//  - P is not moved by anything but a press (a hand step, a way back): it stays where a hand put it until the button is pressed.
void ReturnToAutomaticFromThePipe(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    CHECK(!agent.session.ReturnToAutomatic(0));
    CHECK(StartAndDraw(agent).has_value());
    const auto runtime = agent.session.PositionRuntime();
    CHECK(runtime != nullptr);
    if (!runtime) return;
    // None of the presses below, the way back included, sends anything to a body (see BodyWatch).
    BodyWatch watch(agent);
    const auto automatic = runtime->Status().placement;
    CHECK(automatic.source == LivePlacementSource::fixed_condition && automatic.serial == 1 && !automatic.hand_entered);
    CHECK(Row(State(agent), "placementNote") == nullptr);
    LiveHandResult zero, accepted;
    zero.outcome = LiveHandOutcome::refused_zero;
    accepted.outcome = LiveHandOutcome::accepted;
    // Nothing was entered by hand: the press is taken, the band says so, P stays.
    CHECK(agent.session.ReturnToAutomatic(1));
    CHECK(HandNotice(State(agent)) == LiveReturnToAutomaticText(zero, false, false, false, false) && State(agent).placement.serial == 1);
    CHECK(LogHas("C ui_live_return_to_automatic result=zero quality_accepted=0"));
    // A hand step: P is by hand, and the pair capture that begins now would be given that position.
    CHECK(Step(agent, WpdAgentV2Direction::Right, 1) == "PressAccepted");
    CHECK(DrawnAt(agent, 2));
    const auto by_hand = runtime->Status().placement;
    CHECK(by_hand.source == LivePlacementSource::manual && by_hand.hand_entered && !SameMappingBits(by_hand.mapping, automatic.mapping));
    CHECK(State(agent).placement.source == WpdAgentV2PlacementSource::Manual);
    CHECK(Row(State(agent), "placementNote") == nullptr);   // a settled hand position says nothing more than the position row
    {
        // A position set by hand has the row that says what one live pixel is in the JPEG's pixels: the first sentence of the development
        // preview's text only (the second names a button that the operator app has not), after the position row and before the seam rows.
        const auto scale_state = State(agent);
        const auto scale = RowText(scale_state, "livePixelScale");
        CHECK(scale.starts_with("ライブの 1 画素は撮影の約 ") && scale.ends_with(" 画素に当たります。") && scale.find("拡大確認") == std::string::npos);
        CHECK(!scale.empty() && scale.find('\n') == std::string::npos && scale.size() <= 512U);
        std::vector<std::string> kinds;
        for (const auto& row : scale_state.composite.rows) kinds.push_back(row.kind);
        // The viewMap row, last, is the one that says where S came from (nominal here: no S is given to this Agent); the five before it are the sample's.
        CHECK(kinds == std::vector<std::string>({"unconfirmed", "position", "livePixelScale", "seamVideo", "seamStill", "viewMap"}));
    }
    CHECK(PumpUntil(agent, [&] { return agent.session.CanFreezeStillView(); }));
    {
        auto view = agent.session.FreezeStillView(2);
        CHECK(view && view->grant && view->grant->source == LivePlacementSource::manual && SameMappingBits(view->grant->mapping, by_hand.mapping));
        if (view && view->runtime) view->runtime->EndCapture();
    }
    // Nothing moves P by itself: it is where the hand put it until the button is pressed.
    CHECK(!PumpUntil(agent, [&] {
        const auto now = runtime->Status().placement;
        return now.serial != 2 || now.source != LivePlacementSource::manual || !SameMappingBits(now.mapping, by_hand.mapping);
    }, 800));
    // The picture the person saw: older than the last change that no hand step made, or ahead of P: taken, said, nothing changed.
    CHECK(agent.session.ReturnToAutomatic(0));
    CHECK(HandNotice(State(agent)) == LiveHandSeenSerialStaleText() && LogHas("C ui_live_return_to_automatic refused=seen-serial-stale seen_serial=0 "));
    CHECK(runtime->Status().placement.serial == 2 && runtime->Status().placement.source == LivePlacementSource::manual);
    CHECK(agent.session.ReturnToAutomatic(99));
    CHECK(HandNotice(State(agent)) == LiveHandSeenSerialStaleText() && LogHas("C ui_live_return_to_automatic refused=seen-serial-ahead seen_serial=99 "));
    CHECK(runtime->Status().placement.serial == 2 && SameMappingBits(runtime->Status().placement.mapping, by_hand.mapping));
    // The press that is taken: the way back is said at once, P is the condition's position again to the bit once it is drawn, and so is the picture.
    CHECK(agent.session.ReturnToAutomatic(2));
    CHECK(HandNotice(State(agent)) == LiveReturnToAutomaticText(accepted, false, false, false, false));
    CHECK(LogHas("C ui_live_return_to_automatic result=accepted quality_accepted=0"));
    CHECK(DrawnAt(agent, 3));
    const auto back = runtime->Status().placement;
    CHECK(SameMappingBits(back.mapping, automatic.mapping) && back.source == LivePlacementSource::fixed_condition && !back.hand_entered && back.hand_returned &&
        back.serial == 3);
    const auto state = State(agent);
    CHECK(state.placement.source == WpdAgentV2PlacementSource::FixedCondition && state.placement.serial == 3);
    CHECK(RowText(state, "position") == "位置: 校正の時のまま");
    CHECK(Row(state, "livePixelScale") == nullptr);   // the condition's position is not counted in hand steps: no row
    const auto picture = CompositeFrame(agent);
    CHECK(picture && picture->placement_serial == 3 && ShaOfFakeJpeg(picture->jpeg) == ReferenceSha(folder, m2::MountOrientation::normal, nullptr));
    // The band says where P went, in the development preview's words (the row is the state sentence of the event, and no other sentence).
    const auto note = RowText(state, "placementNote");
    const auto status_now = runtime->Status();
    CHECK(note == LivePlacementEventText(status_now.placement, status_now.bake_failed) && note.find("手で直す前の位置に戻しました") != std::string::npos);
    CHECK(note.find("自動調整") == std::string::npos);
    // The next pair capture is given that position, not the hand's (a frozen view is what the capture's JPEG is made with).
    CHECK(PumpUntil(agent, [&] { return agent.session.CanFreezeStillView(); }));
    {
        auto view = agent.session.FreezeStillView(3);
        CHECK(view && view->grant && view->grant->serial == 3 && view->grant->source == LivePlacementSource::fixed_condition && !view->grant->hand_entered &&
            SameMappingBits(view->grant->mapping, automatic.mapping) && !SameMappingBits(view->grant->mapping, by_hand.mapping));
        if (view && view->runtime) view->runtime->EndCapture();
    }
    // Pressed again, with nothing entered by hand any more: taken, said, and P stays.
    CHECK(agent.session.ReturnToAutomatic(3));
    CHECK(HandNotice(State(agent)) == LiveReturnToAutomaticText(zero, false, false, false, false) && State(agent).placement.serial == 3);
    watch.Verify(agent, "the way back");
    // Live stopped: not allowed.
    StopAndWait(agent);
    CHECK(!agent.session.ReturnToAutomatic(3));
}

// While a check of a hand press runs and presses wait, the button is not pressed through: it is taken, says why, and changes nothing; once the presses
// went in, it takes them off again.
void ReturnToAutomaticWhileAHandCheckRuns(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    const auto runtime = agent.session.PositionRuntime();
    CHECK(runtime != nullptr);
    if (!runtime) return;
    const auto automatic = runtime->Status().placement;
    const auto serial = HoldACheckWithTwoWaiting(agent);
    CHECK(agent.session.ReturnToAutomatic(serial));
    CHECK(HandNotice(State(agent)) == LiveEstimateRefusedByHandText());
    CHECK(LogHas("C ui_live_return_to_automatic result=hand-busy presses_waiting=2 quality_accepted=0"));
    CHECK(State(agent).placement.serial == serial && runtime->Status().placement.serial == serial);
    world.check_held = false;
    CHECK(PumpUntil(agent, [&] {
        const auto picture = CompositeFrame(agent);
        return !agent.session.HandBusy() && runtime->Status().placement.source == LivePlacementSource::manual && picture &&
            picture->placement_serial == State(agent).placement.serial && State(agent).placement.serial > serial;
    }, 30000));
    const auto settled = State(agent).placement.serial;
    CHECK(agent.session.ReturnToAutomatic(settled));
    CHECK(DrawnAt(agent, settled + 1));
    const auto back = runtime->Status().placement;
    CHECK(SameMappingBits(back.mapping, automatic.mapping) && back.source == LivePlacementSource::fixed_condition && !back.hand_entered);
}

// The ending while a check is held and a picture of C is being made: the ending waits for the check; the loop of C and the check end before
// the workers of the cameras are joined and the cameras go (nothing of the lanes runs after a camera went), and the ending closes.
void EndingWaitsForTheLanes(const fs::path& folder) {
    ClearLog();
    world.encoder_delay_ms = 60;
    {
        Agent agent(Boundaries(folder));
        CHECK(StartAndDraw(agent).has_value());
        world.cameras_gone = false;
        world.encoder_after_gone = 0;
        world.checks_after_gone = 0;
        (void)HoldACheckWithTwoWaiting(agent);
        std::atomic<bool> returned{false}, closed{false};
        std::thread ending([&] {
            closed = agent.dispatcher.Shutdown();
            returned = true;
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        CHECK(!returned);   // the ending waits for the check that runs
        CHECK(!world.cameras_gone);
        world.check_held = false;
        ending.join();
        CHECK(returned && closed);
        CHECK(LogHas("agent_shutdown=closed"));
        CHECK(world.cameras_gone);
        CHECK(world.encoder_after_gone == 0 && world.checks_after_gone == 0);
    }
    world.encoder_delay_ms = 0;
    world.check_held = false;
}

// A session whose condition cannot be read, after one that could: no position and no sentence of the hand lane are carried into it, and P
// with its serial is there again for the next session that reads the same condition.
void UnreadableAfterRead(const fs::path& folder) {
    ClearLog();
    const auto root = NewFolder("unreadable-after");
    for (const auto& entry : fs::directory_iterator(folder)) fs::copy(entry.path(), root / entry.path().filename(), fs::copy_options::recursive);
    Agent agent(Boundaries(root));
    CHECK(StartAndDraw(agent).has_value());
    // A sentence of the hand lane (a picture older than P's last change that no hand step made).
    CHECK(Step(agent, WpdAgentV2Direction::Right, 0) == "PressAccepted");
    CHECK(HandNotice(State(agent)) == LiveHandSeenSerialStaleText());
    StopAndWait(agent);
    // A damaged file where the reader looks first (a folder of the v3 tool may have none there: it is removed again afterwards).
    const bool had_file = fs::exists(AgentConditionFile(root));
    const auto bytes = ReadAll(AgentConditionFile(root));
    WriteAll(AgentConditionFile(root), "{\"schema\":\"a0.wpd-fixed-composite-condition.v3\",\"x\":");
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { const auto s = State(agent); return s.cameras.size() == 2 && s.cameras[0].state == WpdAgentCameraState::Live; }, 5000));
    auto state = State(agent);
    CHECK(state.placement.source == WpdAgentV2PlacementSource::None && state.placement.serial == 0);
    CHECK(HandNotice(state) == "<none>");
    CHECK(RowText(state, "status") == AgentConditionText(AgentConditionCode::invalid) && Row(state, "position") == nullptr);
    CHECK(!StepAllowed(state) && StepReason(state) == kAgentStepReasonNoCondition);
    StopAndWait(agent);
    if (had_file) WriteAll(AgentConditionFile(root), bytes);
    else fs::remove(AgentConditionFile(root));
    CHECK(ReadAgentCondition(root, kHash).Read());
    const auto back = StartAndDraw(agent);
    CHECK(back && back->placement_serial == 1);
    state = State(agent);
    CHECK(state.placement.source == WpdAgentV2PlacementSource::FixedCondition && state.placement.serial == 1);
    StopAndWait(agent);
    std::error_code ignored;
    fs::remove_all(root, ignored);
}

// The table of StepPosition ids is full after 65,536 of them: a StepPosition is refused, a StopLive is still taken.
void StepLedger(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    int not_movable = 0;
    for (std::size_t index = 0; index < kWpdAgentV2StepLedgerCapacity; ++index) {
        WpdAgentV2Request request;
        request.request_id = NextId();
        request.operation = WpdAgentV2Operation::Press;
        request.press = WpdAgentV2Press::StepPosition;
        request.press_id = NextPressId();
        request.camera_alias = "CAM-A";
        const auto answer = agent.dispatcher.Handle(BuildWpdAgentV2Request(request));
        if (answer.find("\"resultCode\":\"CameraNotMovable\"") != std::string::npos) ++not_movable;
    }
    CHECK(not_movable == static_cast<int>(kWpdAgentV2StepLedgerCapacity));
    CHECK(Step(agent, WpdAgentV2Direction::Right, State(agent).placement.serial) == "PressIdTableFull");
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { return State(agent).presses[0].allowed; }));
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
}

// The hand lane waits for a check that runs when it goes (the Agent destroys a session's lane while a check may run). The check is held; the
// lane is destroyed on another thread, which must wait; when the check is let go, the line that the check's thread writes through the host's
// log (which lives outside the lane) is there.
void LaneWaitsForItsCheck(const fs::path& folder) {
    const auto source = LoadFixedPreviewSource(AgentConditionFile(folder), kHash);
    CHECK(source.loaded_v3.has_value());
    if (!source.loaded_v3) return;
    const auto& loaded = *source.loaded_v3;
    std::atomic<bool> hold{true};
    std::atomic<int> entered{0};
    auto outside = std::make_shared<std::vector<std::string>>();
    auto outside_mutex = std::make_shared<std::mutex>();
    LiveRegistrationRuntime::Config config;
    config.base_pose = loaded.condition.base_pose;
    config.live_enabled = false;
    config.condition_sha256 = loaded.file_sha256;
    config.hand_check = [&](const m2::RegisteredMapping& base, const m2::HandCounts&) {
        ++entered;
        while (hold) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        LiveHandCheck check;
        check.status = LiveHandCheck::Status::accepted;
        check.mapping = base;
        return check;
    };
    // The runtime's own line of the step throws: the step's exception reaches the check's thread, which writes through the host's log.
    config.log = [](const std::string& line) {
        if (line.find("C live_hand_step") != std::string::npos) throw std::runtime_error("the log could not be written");
    };
    auto runtime = std::make_shared<LiveRegistrationRuntime>(std::move(config), loaded.profile.parameters);
    const auto choice = ChoosePreviewC(source, m2::MountOrientation::normal, kFrameWidth, kFrameHeight);
    CHECK(choice.mode == PreviewCMode::fixed_composite);
    runtime->PublishBase(choice.plan);
    LiveHandHost host;
    host.runtime = [runtime] { return runtime; };
    host.drawn_plan = [runtime] { return runtime->BasePlan(); };
    host.stopping = [] { return false; };
    host.closing = [] { return false; };
    host.log = [outside, outside_mutex](const std::string& line) {
        std::lock_guard lock(*outside_mutex);
        outside->push_back(line);
    };
    host.redact = [](std::string_view) { return std::string("redacted"); };
    auto lane = std::make_unique<LiveHandLane>(std::move(host));
    CHECK(AgentHandPress(*lane, LiveHandButton::right, LiveHandStepSize::coarse, runtime->Status().placement.serial) == LiveHandPressResult::started);
    const auto limit = Clock::now() + std::chrono::seconds(10);
    while (entered == 0 && Clock::now() < limit) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(entered == 1);
    std::atomic<bool> gone{false};
    std::thread destroyer([&] {
        lane.reset();
        gone = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    CHECK(!gone);   // the lane waits for the check that runs
    hold = false;
    destroyer.join();
    CHECK(gone);
    std::lock_guard lock(*outside_mutex);
    bool line = false;
    for (const auto& text : *outside) line = line || text == "C live_hand_step result=error detail=redacted quality_accepted=0";
    CHECK(line);
}

// ---- The estimate of the live C (#437) ----
// The scripted entrance of the estimate (ScriptedEstimate, ScriptedEntrance, ScriptedMapping, BasePoseOf, EstimateBoundaries) is in
// agent_stage2_harness.hpp, which the capture agreement of stage 3 shares.
// Waits until P came from `source` with `serial`, no estimate is asked for or runs, the hand lane is quiet, and the picture on the pipe was drawn with
// that P. (The v2 placement of the state says nothing of an estimate's position, so P is read from the machine.)
bool EstimateSettledAt(Agent& agent, LivePlacementSource source, std::uint64_t serial) {
    const bool settled = PumpUntil(agent, [&] {
        const auto view = agent.session.PlacementView();
        const auto picture = CompositeFrame(agent);
        return view && view->source == source && view->serial == serial && view->activity == LivePlacementActivity::idle && picture &&
            picture->placement_serial == serial && !agent.session.HandBusy();
    }, 30000);
    if (!settled) {
        const auto view = agent.session.PlacementView();
        Expect(false, "P settles: wanted " + std::string(LivePlacementSourceCode(source)) + " " + std::to_string(serial) + ", have " +
            (view ? std::string(LivePlacementSourceCode(view->source)) + " " + std::to_string(view->serial) + " activity=" +
                        std::to_string(static_cast<int>(view->activity)) : std::string("none")));
    }
    return settled;
}
bool CalledTimes(Agent& agent, ScriptedEstimate& script, int calls) {
    return PumpUntil(agent, [&] { return script.calls.load() >= calls; }, 30000);
}
// Nothing more is asked of the entrance for a while.
bool StaysAt(Agent& agent, ScriptedEstimate& script, int calls) {
    return script.calls.load() == calls && !PumpUntil(agent, [&] { return script.calls.load() != calls; }, 800);
}
bool StartLive(Agent& agent) { return Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted"; }

// A host that gives no entrance (the stage 2 build) estimates nothing, whatever the condition says: no estimate at the start of Live, no button, and
// the band says no state sentence of an estimate.
void EstimateNotConnected(const fs::path& live_folder) {
    ClearLog();
    Agent agent(Boundaries(live_folder));
    CHECK(!agent.session.EstimateConnected() && !agent.session.EstimateAvailable() && !agent.session.AskEstimate(0));
    const auto drawn = StartAndDraw(agent);
    CHECK(drawn && drawn->placement_serial == 1);
    const auto runtime = agent.session.PositionRuntime();
    CHECK(runtime && !runtime->Enabled());
    CHECK(LogHas("C agent_live_estimate live_enabled=0 estimate_asked=0 placement_serial=1 quality_accepted=0"));
    CHECK(!agent.session.EstimateAvailable() && !agent.session.AskEstimate(1));
    CHECK(!PumpUntil(agent, [&] {
        const auto view = agent.session.PlacementView();
        return !view || view->serial != 1 || view->source != LivePlacementSource::fixed_condition || view->activity != LivePlacementActivity::idle;
    }, 800));
    CHECK(Row(State(agent), "placementNote") == nullptr);
    CHECK(!LogHas("C ui_live_estimate_requested") && !LogHas("C live_registration job="));
}

// With an entrance and a condition that has registration.live: one estimate at the start of the first Live session, drawn, said in the development
// preview's words; none in the next session of the same condition; one per press of "自動調整", and a stale picture refused, nothing sent to a body.
void EstimateAtTheStartAndByTheButton(const fs::path& live_folder) {
    ClearLog();
    const auto base = BasePoseOf(live_folder);
    auto script = std::make_shared<ScriptedEstimate>();
    Agent agent(EstimateBoundaries(live_folder, script));
    CHECK(agent.session.EstimateConnected() && !agent.session.EstimateAvailable());
    CHECK(!agent.session.AskEstimate(0));
    CHECK(script->calls == 0);
    // The first Live session: one estimate at its start.
    CHECK(StartLive(agent));
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_start, 2));
    CHECK(script->calls == 1 && script->Reason(1) == LiveFullReason::session_start);
    CHECK(LogHas("C agent_live_estimate live_enabled=1 estimate_asked=1 placement_serial=1 quality_accepted=0"));
    CHECK(LogHas("C live_registration job=full reason=session-start accept=applied "));
    CHECK(agent.session.EstimateAvailable());
    auto view = agent.session.PlacementView();
    CHECK(view && SameMappingBits(view->mapping, ScriptedMapping(base, 1)) && view->outcome == LivePlacementOutcomeKind::placed);
    // The picture on the pipe is the shared drawing of the plan baked for that P.
    const auto last = agent.session.LastPicture();
    CHECK(last && last->plan && last->plan->live && LivePlacementSameMapping(last->plan->live->baked, ScriptedMapping(base, 1)) &&
        ShaOfFakeJpeg(last->jpeg) == PixelsSha(PictureOfPlan(*last->plan, m2::MountOrientation::normal)));
    // The band: the development preview's state row as it is, and the position row says where P came from.
    auto state = State(agent);
    const auto runtime = agent.session.PositionRuntime();
    CHECK(runtime != nullptr);
    if (!runtime) return;
    const auto status_now = runtime->Status();
    CHECK(RowText(state, "placementNote") == status_now.state_text && status_now.state_text.find("位置を確定しました（自動・開始時）") != std::string::npos);
    CHECK(RowText(state, "position") == std::string("位置: ") + LivePlacementSourceText(LivePlacementSource::auto_start));
    // The v2 placement has no word for an estimate's position: none is said, and it is not logged as unexpected.
    CHECK(state.placement.source == WpdAgentV2PlacementSource::None && state.placement.serial == 0 && !LogHas("agent_placement_source_unexpected"));
    // The next session of the same condition asks for nothing: P stays.
    StopAndWait(agent);
    CHECK(StartLive(agent));
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_start, 2));
    CHECK(StaysAt(agent, *script, 1));
    CHECK(LogHas("C agent_live_estimate live_enabled=1 estimate_asked=0 placement_serial=2 quality_accepted=0"));
    {
        BodyWatch watch(agent);
        // The button: one estimate, drawn, said.
        CHECK(agent.session.AskEstimate(2));
        CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_button, 3));
        CHECK(script->calls == 2 && script->Reason(2) == LiveFullReason::button);
        CHECK(LogHas("C ui_live_estimate_requested=1 result=accepted quality_accepted=0"));
        view = agent.session.PlacementView();
        CHECK(view && SameMappingBits(view->mapping, ScriptedMapping(base, 2)));
        state = State(agent);
        CHECK(RowText(state, "placementNote").find("位置を確定しました（自動・ボタン）") != std::string::npos);
        // A picture older than the estimate's P, or a serial that P has not reached: taken, said, nothing asked for.
        CHECK(agent.session.AskEstimate(2));
        CHECK(HandNotice(State(agent)) == LiveHandSeenSerialStaleText() && LogHas("C ui_live_estimate_requested=1 refused=seen-serial-stale seen_serial=2 "));
        CHECK(agent.session.AskEstimate(99));
        CHECK(LogHas("C ui_live_estimate_requested=1 refused=seen-serial-ahead seen_serial=99 "));
        CHECK(StaysAt(agent, *script, 2));
        // A hand step made against the picture before the estimate is refused as stale too: the estimate was no hand step.
        CHECK(Step(agent, WpdAgentV2Direction::Right, 2) == "PressAccepted");
        CHECK(HandNotice(State(agent)) == LiveHandSeenSerialStaleText());
        view = agent.session.PlacementView();
        CHECK(view && view->serial == 3 && view->source == LivePlacementSource::auto_button);
        watch.Verify(agent, "the button of the estimate");
    }
    StopAndWait(agent);
    CHECK(!agent.session.AskEstimate(3));
    CHECK(!script->hold_expired);
}

// Another condition (with registration.live): the first session of it asks for one estimate (condition changed), and the next session of it none.
void EstimateWhenTheConditionChanges(const fs::path& live_folder) {
    ClearLog();
    const auto root = NewFolder("estimate-condition");
    CopyFolder(live_folder, root);
    auto script = std::make_shared<ScriptedEstimate>();
    Agent agent(EstimateBoundaries(root, script));
    CHECK(StartLive(agent));
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_start, 2));
    StopAndWait(agent);
    const auto other = MakeSettings("estimate-other", false, kOtherRegion, true);
    RemoveAll(root);
    CopyFolder(other, root);
    const auto other_base = BasePoseOf(root);
    CHECK(StartLive(agent));
    CHECK(CalledTimes(agent, *script, 2));
    CHECK(script->Reason(2) == LiveFullReason::condition_reloaded);
    std::uint64_t serial = 0;
    CHECK(PumpUntil(agent, [&] {
        const auto view = agent.session.PlacementView();
        const auto picture = CompositeFrame(agent);
        if (!view || view->source != LivePlacementSource::auto_start || view->serial <= 2 || view->activity != LivePlacementActivity::idle || !picture ||
            picture->placement_serial != view->serial) return false;
        serial = view->serial;
        return true;
    }, 30000));
    const auto view = agent.session.PlacementView();
    CHECK(view && SameMappingBits(view->mapping, ScriptedMapping(other_base, 2)));
    CHECK(LogHas("C live_registration job=full reason=condition-reloaded accept=applied "));
    StopAndWait(agent);
    CHECK(StartLive(agent));
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_start, serial));
    CHECK(StaysAt(agent, *script, 2));
    StopAndWait(agent);
    RemoveAll(other);
    RemoveAll(root);
}

// A press while an estimate runs is taken and adds nothing; the band says "自動合成中です…" meanwhile.
void EstimatePressedAgainWhileItRuns(const fs::path& live_folder) {
    ClearLog();
    auto script = std::make_shared<ScriptedEstimate>();
    Agent agent(EstimateBoundaries(live_folder, script));
    CHECK(StartLive(agent));
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_start, 2));
    script->held = true;
    CHECK(agent.session.AskEstimate(2));
    CHECK(CalledTimes(agent, *script, 2));
    CHECK(PumpUntil(agent, [&] { return RowText(State(agent), "placementNote") == "自動合成中です…"; }, 5000));
    CHECK(agent.session.AskEstimate(2));
    CHECK(LogHas("C ui_live_estimate_requested=1 result=busy quality_accepted=0"));
    // #467: a press made while the estimate runs is told (it was swallowed before), with the sentence of the busy answer.
    CHECK(HandNotice(State(agent)) == LiveEstimateRefusedText(LiveAskResult::busy));
    script->held = false;
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_button, 3));
    CHECK(StaysAt(agent, *script, 2));
    CHECK(!script->hold_expired);
}

// While the stage 3 session holds the frames of the estimate (a focus press owns a camera, HoldEstimateFrames), a press of "自動調整" is taken and its
// estimate waits: the entrance is not called, P stays, C goes on being drawn. Once the frames are given back, the estimate runs once.
void EstimateWaitsWhileTheFramesAreHeld(const fs::path& live_folder) {
    ClearLog();
    const auto base = BasePoseOf(live_folder);
    auto script = std::make_shared<ScriptedEstimate>();
    Agent agent(EstimateBoundaries(live_folder, script));
    CHECK(StartLive(agent));
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_start, 2));
    agent.session.HoldEstimateFrames(true);
    CHECK(agent.session.AskEstimate(2));
    CHECK(StaysAt(agent, *script, 1));
    auto view = agent.session.PlacementView();
    CHECK(view && view->source == LivePlacementSource::auto_start && view->serial == 2 && view->activity == LivePlacementActivity::requested);
    const auto before = CompositeFrame(agent);
    CHECK(before.has_value());
    CHECK(PumpUntil(agent, [&] {
        const auto picture = CompositeFrame(agent);
        return picture && before && picture->frame_number != before->frame_number && picture->placement_serial == 2;
    }, 5000));
    agent.session.HoldEstimateFrames(false);
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_button, 3));
    CHECK(script->calls == 2 && script->Reason(2) == LiveFullReason::button);
    view = agent.session.PlacementView();
    CHECK(view && SameMappingBits(view->mapping, ScriptedMapping(base, 2)));
    CHECK(StaysAt(agent, *script, 2));
    StopAndWait(agent);
    CHECK(!script->hold_expired);
}

// After a hand step, "自動調整" replaces the hand position with the estimate's (as in the development preview), and the next pair capture is given it.
void EstimateReplacesAHandPosition(const fs::path& live_folder) {
    ClearLog();
    const auto base = BasePoseOf(live_folder);
    auto script = std::make_shared<ScriptedEstimate>();
    Agent agent(EstimateBoundaries(live_folder, script));
    CHECK(StartLive(agent));
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_start, 2));
    CHECK(Step(agent, WpdAgentV2Direction::Right, 2) == "PressAccepted");
    CHECK(EstimateSettledAt(agent, LivePlacementSource::manual, 3));
    auto view = agent.session.PlacementView();
    CHECK(view && view->hand_entered && !SameMappingBits(view->mapping, ScriptedMapping(base, 1)));
    CHECK(RowText(State(agent), "placementNote").find("［自動調整］を押してください（手で直した位置は置き換わります）") != std::string::npos);
    CHECK(agent.session.AskEstimate(3));
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_button, 4));
    view = agent.session.PlacementView();
    CHECK(view && !view->hand_entered && !view->hand_base && SameMappingBits(view->mapping, ScriptedMapping(base, 2)) && script->calls == 2);
    CHECK(PumpUntil(agent, [&] { return agent.session.CanFreezeStillView(); }));
    auto still = agent.session.FreezeStillView(4);
    CHECK(still && still->grant && still->grant->serial == 4 && still->grant->source == LivePlacementSource::auto_button && !still->grant->hand_entered &&
        SameMappingBits(still->grant->mapping, ScriptedMapping(base, 2)));
    if (still && still->runtime) still->runtime->EndCapture();
}

// A pair capture that begins while an estimate runs is given the position before it; the estimate's result is dropped and the request stays, so
// the next Live session (after the capture) runs it once.
void EstimateDuringAPairCapture(const fs::path& live_folder) {
    ClearLog();
    const auto base = BasePoseOf(live_folder);
    auto script = std::make_shared<ScriptedEstimate>();
    Agent agent(EstimateBoundaries(live_folder, script));
    CHECK(StartLive(agent));
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_start, 2));
    script->held = true;
    CHECK(agent.session.AskEstimate(2));
    CHECK(CalledTimes(agent, *script, 2));
    CHECK(PumpUntil(agent, [&] { return agent.session.CanFreezeStillView(); }, 10000));
    auto still = agent.session.FreezeStillView(2);
    CHECK(still && still->grant && still->grant->serial == 2 && still->grant->source == LivePlacementSource::auto_start &&
        SameMappingBits(still->grant->mapping, ScriptedMapping(base, 1)));
    CHECK(LogHas(" serial=2 source=auto-start dropped_pending=0 dropped_estimate=1 quality_accepted=0"));
    // #467: the diagnostic lines of the press and of the estimate that the shot dropped (words only).
    CHECK(LogHas("live_estimate_press result=accepted") && LogHas("live_estimate_dropped reason=capture"));
    script->held = false;
    CHECK(PumpUntil(agent, [&] { return LogHas("C live_registration job=full reason=button accept=discarded-stale"); }, 10000));
    auto view = agent.session.PlacementView();
    CHECK(view && view->serial == 2 && view->source == LivePlacementSource::auto_start && SameMappingBits(view->mapping, ScriptedMapping(base, 1)) &&
        view->activity == LivePlacementActivity::requested);
    if (!still) return;
    // The capture closes Live, as the capture of stage 3 does, and ends with no JPEG that applies.
    CHECK(agent.session.BeginStillClose());
    auto closed = Session::StillCloseProgress::waiting;
    for (const auto end = Clock::now() + std::chrono::seconds{10}; closed == Session::StillCloseProgress::waiting && Clock::now() < end;) {
        agent.dispatcher.Tick();
        closed = agent.session.PollStillClose();
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    CHECK(closed == Session::StillCloseProgress::closed);
    agent.session.EndStillClose();
    if (still->runtime) still->runtime->EndCapture();
    CHECK(StaysAt(agent, *script, 2));
    // The next Live session continues the estimate that was asked for, once.
    CHECK(StartLive(agent));
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_button, 3));
    CHECK(script->calls == 3 && script->Reason(3) == LiveFullReason::button);
    view = agent.session.PlacementView();
    CHECK(view && SameMappingBits(view->mapping, ScriptedMapping(base, 3)));
    StopAndWait(agent);
    CHECK(StartLive(agent));
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_button, 3));
    CHECK(StaysAt(agent, *script, 3));
    CHECK(!script->hold_expired);
}

// Live that stops while an estimate runs: nothing is decided, the request stays, and the next Live session runs it once (and no more).
void EstimateContinuesAfterAStop(const fs::path& live_folder) {
    ClearLog();
    const auto base = BasePoseOf(live_folder);
    auto script = std::make_shared<ScriptedEstimate>();
    Agent agent(EstimateBoundaries(live_folder, script));
    CHECK(StartLive(agent));
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_start, 2));
    script->held = true;
    CHECK(agent.session.AskEstimate(2));
    CHECK(CalledTimes(agent, *script, 2));
    StopAndWait(agent);
    CHECK(PumpUntil(agent, [&] {
        const auto view = agent.session.PlacementView();
        return view && view->activity == LivePlacementActivity::requested && !agent.session.LanesRunning();
    }, 10000));
    script->held = false;
    auto view = agent.session.PlacementView();
    CHECK(view && view->serial == 2 && view->source == LivePlacementSource::auto_start && SameMappingBits(view->mapping, ScriptedMapping(base, 1)));
    CHECK(!LogHas("reason=button accept="));
    CHECK(StaysAt(agent, *script, 2));
    CHECK(StartLive(agent));
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_button, 3));
    CHECK(script->calls == 3 && script->Reason(3) == LiveFullReason::button);
    view = agent.session.PlacementView();
    CHECK(view && SameMappingBits(view->mapping, ScriptedMapping(base, 3)));
    StopAndWait(agent);
    CHECK(StartLive(agent));
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_button, 3));
    CHECK(StaysAt(agent, *script, 3));
    CHECK(!script->hold_expired);
}

// A session of one camera (#460): the search finds one body of the two registered. The body that was found shows its picture; the other says
// that it was not found; nothing that needs both is taken (the hand steps, the estimate, the joined picture, the freeze of the pair); P, its
// source and its serial do not move; and the estimate that was asked for before is kept and runs exactly once in the next session of two cameras.
void OneCameraSessionKeepsThePosition(const fs::path& live_folder) {
    namespace text = capture_stage_text;
    ClearLog();
    auto script = std::make_shared<ScriptedEstimate>();
    Agent agent(EstimateBoundaries(live_folder, script));
    // The first session of this condition asks for one estimate at its start. It is a session of one camera, so nothing is estimated.
    world.discover_one = true;
    CHECK(StartLive(agent));
    CHECK(PumpUntil(agent, [&] { return State(agent).cameras[0].state == WpdAgentCameraState::Live; }, 10000));
    CHECK(PumpUntil(agent, [&] { return !agent.session.LanesRunning(); }, 5000));
    world.discover_one = false;
    {
        const auto state = State(agent);
        CHECK(state.cameras[1].state == WpdAgentCameraState::Stopped && state.cameras[1].frame_count == 0 && state.cameras[1].failure_text.empty());
        // The band says why there is no joined picture; its rows are the two of a stopped composite and nothing of an estimate.
        CHECK(state.composite.status == WpdAgentV2CompositeStatus::Unavailable && state.composite.frame_number == 0);
        CHECK(state.composite.rows.size() == 2 && state.composite.rows[0].kind == "unconfirmed" &&
            RowText(state, "status") == std::string(text::kOneCameraCompositeStatusText));
        // The level row of the camera that was not found says so; the one that was found says what it says in a session of two.
        CHECK(state.level.size() == 2 && state.level[1].mark == WpdAgentV2LevelMark::None && state.level[1].text == std::string(text::kCameraNotFoundText));
        CHECK(state.level[0].text != std::string(text::kCameraNotFoundText));
        // The hand steps are refused, with the sentence of one camera, and nothing is sent to a body.
        CHECK(!StepAllowed(state) && StepReason(state) == std::string(text::kOneCameraPressReasonText));
        CHECK(!WpdAgentV2TextMentionsCameraAlias(std::string(text::kOneCameraPressReasonText)) &&
            !WpdAgentV2TextMentionsCameraAlias(std::string(text::kOneCameraCompositeStatusText)) &&
            !WpdAgentV2TextMentionsCameraAlias(std::string(text::kCameraNotFoundText)) &&
            !WpdAgentV2TextMentionsCameraAlias(std::string(text::kCameraMissingRowText)));
    }
    std::string code;
    CHECK(!CompositeFrame(agent, &code) && code == "CompositeFrameUnavailable");
    CHECK(Step(agent, WpdAgentV2Direction::Right, 0) != "PressAccepted");
    // No estimate: not asked for by the button, not run by the lane, and the position is not the estimate's. The entrance itself is the
    // one of this Agent and of the condition, as in a session of two (the row of the button says why it cannot be pressed).
    CHECK(agent.session.EstimateAvailable() && !agent.session.AskEstimate(0));
    CHECK(StaysAt(agent, *script, 0));
    {
        const auto view = agent.session.PlacementView();
        CHECK(!view || (view->source != LivePlacementSource::auto_start && view->source != LivePlacementSource::auto_button &&
            view->source != LivePlacementSource::manual));
    }
    // The freeze of one camera gives the camera that was found, and the pair cannot be frozen.
    CHECK(PumpUntil(agent, [&] { return agent.session.CanFreezeStillViewOneCamera(); }, 10000));
    CHECK(!agent.session.CanFreezeStillView() && !agent.session.FreezeStillView(0));
    {
        const auto frozen = agent.session.FreezeStillViewOneCamera();
        CHECK(frozen && frozen->present[0] && !frozen->present[1] && !frozen->ids[0].empty() && frozen->ids[1].empty());
        CHECK(!frozen || (!frozen->grant && !frozen->runtime));
    }
    // The end of the session of one camera leaves the estimate that was asked for.
    StopAndWait(agent);
    CHECK(StaysAt(agent, *script, 0));
    // The next session of two cameras runs it once, and the one after that none.
    CHECK(StartLive(agent));
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_start, 2));
    CHECK(script->calls == 1 && script->Reason(1) == LiveFullReason::session_start);
    StopAndWait(agent);
    CHECK(StartLive(agent));
    CHECK(EstimateSettledAt(agent, LivePlacementSource::auto_start, 2));
    CHECK(StaysAt(agent, *script, 1));
    CHECK(!script->hold_expired);
    StopAndWait(agent);
}

// The button's entrance of the hand header, on a runtime of its own with no worker: the seen serial first (ahead, then stale after a change that no
// hand step made), then the development preview's button as it is (asked for at the start: busy; a capture holds P: capturing; a position corrected
// from the photos waits to be drawn: refused with its sentence; then accepted, and busy again); a runtime without an estimate: disabled; none: no
// session. And which changes of P the lane is told of as made by no hand step.
void EstimateButtonOfTheHandHeader(const fs::path& live_folder) {
    const auto source = LoadFixedPreviewSource(AgentConditionFile(live_folder), kHash);
    CHECK(source.loaded_v3.has_value() && source.loaded_v3->condition.registration.live.has_value());
    if (!source.loaded_v3) return;
    const auto& loaded = *source.loaded_v3;
    LiveCoverGate gate;
    std::vector<std::string> lines;
    const auto make = [&](bool connected) {
        LiveRuntimeSetup setup;
        setup.hand_check = MakeLiveHandChecker(loaded, gate);
        setup.mapping_check = MakeLiveMappingChecker(loaded, gate);
        setup.estimate_connected = connected;
        auto made = std::make_shared<LiveRegistrationRuntime>(LiveRuntimeConfigFor(loaded, std::move(setup)), loaded.profile.parameters);
        const auto choice = ChoosePreviewC(source, m2::MountOrientation::normal, kFrameWidth, kFrameHeight);
        made->PublishBase(choice.plan);
        return made;
    };
    std::shared_ptr<LiveRegistrationRuntime> runtime = make(true);
    LiveHandHost host;
    host.runtime = [&runtime] { return runtime; };
    host.drawn_plan = [&runtime] { return runtime ? runtime->BasePlan() : nullptr; };
    host.stopping = [] { return false; };
    host.closing = [] { return false; };
    host.log = [&lines](const std::string& line) { lines.push_back(line); };
    LiveHandLane lane(std::move(host));
    const auto logged = [&](const std::string& part) {
        return std::ranges::any_of(lines, [&](const std::string& line) { return line.find(part) != std::string::npos; });
    };
    const auto drawn = runtime->BasePlan();
    CHECK(runtime->Enabled() && runtime->Status().placement.activity == LivePlacementActivity::requested);
    const auto serial = runtime->Status().placement.serial;
    CHECK(serial >= 1);
    auto press = AgentHandEstimatePress(lane, serial, serial, drawn);
    CHECK(press && press->kind == LiveEstimatePressResult::answered && press->answer == LiveAskResult::busy &&
        lane.notice == LiveEstimateRefusedText(LiveAskResult::busy));
    CHECK(!AgentHandEstimatePress(lane, serial + 1, serial, drawn) && lane.notice == LiveHandSeenSerialStaleText() &&
        logged("C ui_live_estimate_requested=1 refused=seen-serial-ahead seen_serial=" + std::to_string(serial + 1) + " "));
    lane.NoteNonHandPlacementChange(serial);
    CHECK(!AgentHandEstimatePress(lane, serial - 1, serial, drawn) && logged("C ui_live_estimate_requested=1 refused=seen-serial-stale "));
    // A pair capture holds P.
    const auto begin = runtime->BeginCapture(drawn, serial);
    CHECK(begin.grant.has_value());
    press = AgentHandEstimatePress(lane, serial, serial, drawn);
    CHECK(press && press->kind == LiveEstimatePressResult::answered && press->answer == LiveAskResult::capturing &&
        lane.notice == LiveEstimateRefusedText(LiveAskResult::capturing));
    // The capture's JPEG was remade with a position corrected from the photos: while it waits to be drawn, the button is refused and changes nothing.
    auto corrected = runtime->Status().placement.mapping;
    corrected.pose.tx_mm += 0.1;
    CHECK(runtime->ApplyCapture(corrected, std::string(kLiveCapturePhotoCorrectedLevel), loaded.file_sha256, std::nullopt, serial));
    press = AgentHandEstimatePress(lane, serial, serial, drawn);
    CHECK(press && press->kind == LiveEstimatePressResult::photo_correction_drawing && lane.notice == LiveEstimateRefusedByPhotoCorrectionText() &&
        logged("C ui_live_estimate_requested=1 result=photo-correction-drawing quality_accepted=0"));
    CHECK(runtime->Status().placement.photo_corrected_wanted.has_value() && runtime->Status().placement.activity == LivePlacementActivity::idle);
    // Once it is gone, the button asks for one estimate; pressed again while that is asked for, it adds nothing.
    runtime->DropWaitingCorrection("test");
    press = AgentHandEstimatePress(lane, serial, serial, drawn);
    CHECK(press && press->kind == LiveEstimatePressResult::answered && press->answer == LiveAskResult::accepted && press->Taken() &&
        runtime->Status().placement.activity == LivePlacementActivity::requested);
    press = AgentHandEstimatePress(lane, serial, serial, drawn);
    CHECK(press && press->answer == LiveAskResult::busy);
    // No estimate connected: disabled, nothing said. No runtime: no session.
    runtime = make(false);
    const auto other_serial = runtime->Status().placement.serial;
    press = AgentHandEstimatePress(lane, other_serial, other_serial, runtime->BasePlan());
    CHECK(press && press->kind == LiveEstimatePressResult::disabled && !press->Taken());
    runtime.reset();
    press = AgentHandEstimatePress(lane, serial, serial, nullptr);
    CHECK(press && press->kind == LiveEstimatePressResult::no_session);
    // The changes of P that the lane is told of: an estimate's or the correction from the photographs of a capture (not the way back of a press,
    // not an older serial), never a hand step's.
    LiveHandLane marks{LiveHandHost{}};
    LivePlacementView placed;
    placed.source = LivePlacementSource::auto_button;
    placed.serial = 5;
    AgentHandNotePlacement(marks, placed);
    CHECK(marks.last_non_hand_serial == 5);
    auto returned = placed;
    returned.serial = 7;
    returned.hand_returned = true;
    AgentHandNotePlacement(marks, returned);
    auto by_hand = placed;
    by_hand.serial = 8;
    by_hand.source = LivePlacementSource::manual;
    AgentHandNotePlacement(marks, by_hand);
    auto shot = placed;
    shot.serial = 9;
    shot.source = LivePlacementSource::after_capture;
    AgentHandNotePlacement(marks, shot);
    CHECK(marks.last_non_hand_serial == 9);
    auto shot_returned = shot;
    shot_returned.serial = 11;
    shot_returned.hand_returned = true;
    AgentHandNotePlacement(marks, shot_returned);
    auto older = placed;
    older.serial = 4;
    older.source = LivePlacementSource::auto_start;
    AgentHandNotePlacement(marks, older);
    CHECK(marks.last_non_hand_serial == 9);
    auto start = placed;
    start.serial = 10;
    start.source = LivePlacementSource::auto_start;
    AgentHandNotePlacement(marks, start);
    CHECK(marks.last_non_hand_serial == 10);
}


// ---- The level rows ----
// The spelling of a mark is the pipe agreement's: the three marks of the part are written as the three of the pipe, one to one.
void LevelMarks() {
    const std::array<std::pair<LevelTextMark, std::string>, 3> marks{{{LevelTextMark::none, "none"}, {LevelTextMark::collecting, "collecting"},
        {LevelTextMark::body_unverified, "bodyUnverified"}}};
    for (const auto& [mark, spelling] : marks) {
        Expect(std::string(WpdAgentV2LevelMarkName(WpdAgentV2LevelMarkOf(mark))) == spelling, "the spelling of " + spelling);
        Expect(WpdAgentV2LevelMarkFromName(spelling) == WpdAgentV2LevelMarkOf(mark), "back from " + spelling);
    }
    CHECK(WpdAgentV2LevelMarkOf(LevelTextMark::none) != WpdAgentV2LevelMarkOf(LevelTextMark::collecting) &&
        WpdAgentV2LevelMarkOf(LevelTextMark::collecting) != WpdAgentV2LevelMarkOf(LevelTextMark::body_unverified) &&
        WpdAgentV2LevelMarkOf(LevelTextMark::none) != WpdAgentV2LevelMarkOf(LevelTextMark::body_unverified));
}

// Camera A near horizontal (roll 1.0, pitch -2.0), camera B with the lens down (no pitch): A's row gives the one-second mean in the part's words,
// B's row the one fixed sentence; with Live stopped both say the fixed sentence.
void LevelRows(const fs::path& folder) {
    {
        std::lock_guard lock(world.mutex);
        world.level_a = D810LevelSample{D810LevelAngleOf(65536U), D810LevelAngleOf(358U * 65536U), D810LevelAngleOf(0xffffffffU)};
        world.level_b = D810LevelSample{D810LevelAngleOf(5U * 65536U), D810LevelAngleOf(0xffffffffU), D810LevelAngleOf(0xffffffffU)};
    }
    Agent agent(Boundaries(folder));
    auto state = State(agent);
    CHECK(state.level.size() == 2 && state.level[0].mark == WpdAgentV2LevelMark::None && state.level[1].text == kLevelNoneText);
    CHECK(StartAndDraw(agent).has_value());
    bool collecting_seen = false;
    const bool shown = PumpUntil(agent, [&] {
        state = State(agent);
        if (state.level[0].mark == WpdAgentV2LevelMark::Collecting) {
            collecting_seen = true;
            Expect(state.level[0].text == kLevelCollectingText, "the collecting sentence");
        }
        return state.level[0].mark == WpdAgentV2LevelMark::BodyUnverified;
    }, 10000);
    CHECK(shown);
    CHECK(state.level[0].text == std::string("水準器: 左右 1.0° / 前後 -2.0°") + kLevelTextSeparator + kLevelAverageNoteText);
    CHECK(state.level[0].position == "左側のカメラ" && state.level[1].position == "右側のカメラ");
    CHECK(state.level[1].mark == WpdAgentV2LevelMark::None && state.level[1].text == kLevelNoneText);
    std::cerr << "  collecting seen before the mean: " << (collecting_seen ? 1 : 0) << std::endl;
    // The words are renewed at most once a second while the kind of value stays: a new mean within the second does not change them.
    {
        std::lock_guard lock(world.mutex);
        world.level_a = D810LevelSample{D810LevelAngleOf(3U * 65536U), D810LevelAngleOf(358U * 65536U), D810LevelAngleOf(0xffffffffU)};
    }
    const auto held = State(agent).level[0].text;
    CHECK(held == state.level[0].text);
    CHECK(PumpUntil(agent, [&] { return State(agent).level[0].text.find("左右 3.0°") != std::string::npos; }, 10000));
    StopAndWait(agent);
    state = State(agent);
    CHECK(state.level[0].mark == WpdAgentV2LevelMark::None && state.level[0].text == kLevelNoneText && state.level[1].mark == WpdAgentV2LevelMark::None);
    std::lock_guard lock(world.mutex);
    world.level_a.reset();
    world.level_b.reset();
}


// The frame of one camera in stage 2 (the screen's per-camera display): the stage 1 session's answer, byte for byte, through the v2 codec;
// refused while Live does not run; and asked for in turn with compositeFrame it changes no serial and sends nothing to a camera (no body is
// looked for and no camera is made: the frame is read from memory).
std::optional<WpdAgentFramePayload> FrameOf(Agent& agent, const std::string& alias, std::string* code = nullptr, std::string* raw_out = nullptr) {
    WpdAgentV2Request request;
    request.request_id = NextId();
    request.operation = WpdAgentV2Operation::Frame;
    request.camera_alias = alias;
    const auto raw = agent.dispatcher.Handle(BuildWpdAgentV2Request(request));
    if (raw_out) *raw_out = raw;
    auto parse = ParseWpdAgentV2Response(raw, WpdAgentV2ResponseExpectation::ForFrame(request.request_id, alias, kAliases));
    if (!parse.ok) parse = ParseWpdAgentV2Response(raw, WpdAgentV2ResponseExpectation::ForRefusal(request.request_id));
    Expect(parse.ok, "a frame answer is read by the client's reader");
    if (code) *code = parse.response.result_code;
    if (const auto* frame = std::get_if<WpdAgentFramePayload>(&parse.response.payload)) return *frame;
    return std::nullopt;
}
void FramesInStageTwo(const fs::path& folder) {
    Agent agent(Boundaries(folder));
    std::string code;
    for (const auto& alias : kAliases) {
        Expect(!FrameOf(agent, alias, &code) && code == "LiveViewFrameUnavailable", "no frame before Live: " + alias);
    }
    CHECK(StartAndDraw(agent).has_value());
    world.frames_held = true;
    // The frames are held once both cameras' numbers stay the same over six reads in a row (each read is a tick and 20 ms apart: longer than
    // one period of the loop of C, which has drawn the last pair by then).
    {
        std::array<std::uint32_t, 2> before{}, now{};
        int same = 0;
        CHECK(PumpUntil(agent, [&] {
            for (std::size_t index = 0; index < kAliases.size(); ++index) {
                const auto frame = agent.session.StageOneFrame(kAliases[index]);
                const auto* payload = std::get_if<WpdAgentFramePayload>(&frame);
                now[index] = payload ? payload->frame_number : 0;
            }
            same = (now == before && now[0] != 0 && now[1] != 0) ? same + 1 : 0;
            before = now;
            return same >= 6;
        }, 5000));
    }
    // The pair does not change: C is not drawn again (its number stays) while it is still shown.
    const auto held_picture = CompositeFrame(agent);
    CHECK(held_picture.has_value());
    for (const auto& alias : kAliases) {
        std::string raw;
        const auto v2 = FrameOf(agent, alias, &code, &raw);
        const auto v1 = agent.session.StageOneFrame(alias);
        const auto* first = std::get_if<WpdAgentFramePayload>(&v1);
        Expect(v2.has_value() && first != nullptr, "a frame from both stages: " + alias);
        if (!v2 || !first) continue;
        Expect(v2->camera_alias == first->camera_alias && v2->frame_number == first->frame_number && v2->width == first->width &&
            v2->height == first->height && v2->jpeg == first->jpeg, "the stage 1 session's frame, unchanged: " + alias);
        Expect(raw.find("\"frameBase64\":\"" + EncodeWpdAgentBase64(first->jpeg) + "\"") != std::string::npos, "the same bytes on the pipe: " + alias);
        Expect(first->jpeg.size() == 6 && first->jpeg[2] == (alias == "CAM-A" ? 0xA1 : 0xB2), "the camera's own frame: " + alias);
    }
    // In turn with compositeFrame: nothing moves P, nothing is looked for, no camera is made; every frame is one read from memory.
    const auto serial = State(agent).placement.serial;
    const int discovered = world.discover_calls, made = world.cameras_made, reads = world.jpeg_reads;
    int frames = 0;
    for (int round = 0; round < 10; ++round) {
        for (const auto& alias : kAliases) {
            if (FrameOf(agent, alias)) ++frames;
            const auto picture = CompositeFrame(agent);
            CHECK(picture.has_value() && held_picture && picture->frame_number == held_picture->frame_number);
        }
    }
    CHECK(frames == 20);
    CHECK(State(agent).placement.serial == serial);
    CHECK(world.discover_calls == discovered && world.cameras_made == made);
    CHECK(world.jpeg_reads - reads == 20);
    world.frames_held = false;
    StopAndWait(agent);
    for (const auto& alias : kAliases) {
        Expect(!FrameOf(agent, alias, &code) && code == "LiveViewFrameUnavailable", "no frame after Live: " + alias);
    }
}

// The words of where a camera is come from the profile's camera order: A on the left for a profile that puts A on the left; for a profile
// that puts the cameras one above the other, no sides (the place in the registered order). Every condition v3 that the tool makes has the
// left/right order (the fixed composite needs it), so the other order is checked on the function that reads it.
void PositionWordsFromTheProfile(const fs::path& folder) {
    const auto read = ReadAgentCondition(folder, kHash);
    CHECK(read.Read() && read.source.loaded_v3->profile.parameters.layout == a0::m2::StitchLayout::camera_a_left_camera_b_right);
    CHECK(read.camera_order && *read.camera_order == kAliases);
    CHECK(AgentCameraOrderOf(a0::m2::StitchLayout::camera_a_left_camera_b_right) == std::optional<std::vector<std::string>>(kAliases));
    const auto top_bottom = AgentCameraOrderOf(a0::m2::StitchLayout::camera_a_top_camera_b_bottom);
    CHECK(!top_bottom.has_value());
    CHECK(WpdAgentV2PositionWord("CAM-A", kAliases, top_bottom ? &*top_bottom : nullptr, WpdAgentV2PositionWordKind::Camera) == "1 台目のカメラ");
    CHECK(WpdAgentV2PositionWord("CAM-B", kAliases, top_bottom ? &*top_bottom : nullptr, WpdAgentV2PositionWordKind::Video) == "2 台目の映像");
    // #304 LOW: AgentCondition::profile_without_sides (layout_uncovered under a profile with no sides) is set only for a condition whose profile was
    // read, and a condition is read only with a profile that puts the cameras side by side: the binding refuses every other order
    // (BindParsed in fixed_composite_condition_v3.cpp), as the tool's writer does. So today the flag is never true and the words for the
    // placement of such a rig (ConditionOrder in the stage 2 session) cannot be reached. This check holds that fact: it fails when a profile
    // with the cameras one above the other is accepted, and the words and the flag must then be written and tested for it.
    {
        std::string vertical_profile = ReadAll(profile_path);
        const std::string left_right = "CAM-A-left-CAM-B-right";
        const auto at = vertical_profile.find(left_right);
        CHECK(at != std::string::npos);
        if (at != std::string::npos && read.source.loaded_v3) {
            vertical_profile.replace(at, left_right.size(), "CAM-A-top-CAM-B-bottom");
            auto vertical = read.source.loaded_v3->condition;
            vertical.source.profile_file_sha256 = kHash(std::vector<unsigned char>(vertical_profile.begin(), vertical_profile.end()));
            vertical.source.profile_fingerprint_sha256 = a0::m2::RigProfileV2::Parse(vertical_profile).FingerprintSha256();
            bool refused = false;
            try {
                (void)a0::m2::experimental::BindFixedCompositeProfileV3(vertical, vertical_profile, kHash);
            } catch (const std::exception&) {
                refused = true;
            }
            CHECK(refused);
            CHECK(!read.profile_without_sides && read.camera_order.has_value());
        }
    }
    // A condition that is not read has no order.
    const auto empty = NewFolder("no-order");
    CHECK(!ReadAgentCondition(empty, kHash).camera_order.has_value());
    std::error_code ignored;
    fs::remove_all(empty, ignored);
}

// The settings folder must be given and absolute: an empty or relative one is not read (it would be read from the current folder), even when
// the current folder holds a condition that could be read.
void FolderMustBeAbsolute(const fs::path& folder) {
    CHECK(ReadAgentCondition(fs::path{}, kHash).code == AgentConditionCode::unreadable);
    CHECK(ReadAgentCondition(fs::path("relative"), kHash).code == AgentConditionCode::unreadable);
    // The working folder is put back when the scene ends, also when it ends with an exception.
    struct WorkingFolderBack {
        fs::path before = fs::current_path();
        ~WorkingFolderBack() {
            std::error_code ignored;
            fs::current_path(before, ignored);
        }
    } back;
    fs::current_path(folder);
    CHECK(ReadAgentCondition(folder, kHash).Read());   // the folder itself is read
    CHECK(ReadAgentCondition(fs::path{}, kHash).code == AgentConditionCode::unreadable);
    CHECK(ReadAgentCondition(fs::path("."), kHash).code == AgentConditionCode::unreadable);
    {
        Agent agent(Boundaries(fs::path{}));
        CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
        CHECK(PumpUntil(agent, [&] { const auto s = State(agent); return s.cameras.size() == 2 && s.cameras[0].state == WpdAgentCameraState::Live; }, 5000));
        const auto state = State(agent);
        CHECK(RowText(state, "status") == AgentConditionText(AgentConditionCode::unreadable));
        CHECK(state.placement.source == WpdAgentV2PlacementSource::None && !CompositeFrame(agent).has_value());
        StopAndWait(agent);
    }
}

// The JPEG segments of a stream up to the start of the scan: the markers in order, and the size of the frame header.
struct JpegLayout {
    bool well_formed{};
    std::vector<int> markers;
    std::uint32_t width{}, height{};
};
JpegLayout ReadJpegLayout(const std::vector<std::uint8_t>& j) {
    JpegLayout layout;
    if (j.size() < 4 || j[0] != 0xFF || j[1] != 0xD8) return layout;
    std::size_t at = 2;
    while (at + 4 <= j.size()) {
        if (j[at] != 0xFF) return layout;
        const int marker = j[at + 1];
        const std::size_t length = (static_cast<std::size_t>(j[at + 2]) << 8) | j[at + 3];
        if (length < 2 || at + 2 + length > j.size()) return layout;
        layout.markers.push_back(marker);
        if (marker >= 0xC0 && marker <= 0xC2 && length >= 7) {
            layout.height = (static_cast<std::uint32_t>(j[at + 5]) << 8) | j[at + 6];
            layout.width = (static_cast<std::uint32_t>(j[at + 7]) << 8) | j[at + 8];
        }
        if (marker == 0xDA) {
            layout.well_formed = j[j.size() - 2] == 0xFF && j[j.size() - 1] == 0xD9;
            return layout;
        }
        at += 2 + length;
    }
    return layout;
}

// The Agent's own encoder (the one the main gives the lane of C) on the picture the lane draws: C of two 640 x 424 frames with the condition v3.
// The JPEG is inside the limit of the pipe, has the size of C, holds no application segment but the JFIF one and no comment; and COM of the lane's
// thread is started once and kept (one more start of the same model on that thread is S_FALSE).
void RealEncoder(const fs::path& folder) {
    std::atomic<int> com_kept{0}, com_not_kept{0};
    auto boundaries = Boundaries(folder);
    boundaries.encoder = [&](const LiveFramePixels& pixels) {
        auto bytes = AgentCompositeJpegOnLaneThread(pixels);
        const HRESULT again = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (again == S_FALSE) ++com_kept;
        else ++com_not_kept;
        if (SUCCEEDED(again)) CoUninitialize();
        return bytes;
    };
    Agent agent(std::move(boundaries));
    const auto picture = StartAndDraw(agent);
    CHECK(picture.has_value());
    if (picture) {
        const auto reference = ReferencePicture(folder, m2::MountOrientation::normal, nullptr);
        CHECK(!reference.bytes.empty() && picture->width == reference.width && picture->height == reference.height);
        CHECK(!picture->jpeg.empty() && picture->jpeg.size() <= kAgentCompositeJpegMaxBytes);
        std::cerr << "  real encoder: " << picture->jpeg.size() << " bytes for " << picture->width << " x " << picture->height << std::endl;
        const auto layout = ReadJpegLayout(picture->jpeg);
        CHECK(layout.well_formed);
        int app0 = 0, other_app = 0, comments = 0;
        for (const int marker : layout.markers) {
            if (marker == 0xE0) ++app0;
            else if (marker > 0xE0 && marker <= 0xEF) ++other_app;
            else if (marker == 0xFE) ++comments;
        }
        CHECK(app0 == 1 && other_app == 0 && comments == 0);
        CHECK(layout.width == picture->width && layout.height == picture->height);
    }
    StopAndWait(agent);
    CHECK(com_kept.load() > 0 && com_not_kept.load() == 0);
}

// Pressing on and on sends nothing to a body, from any thread, and the live view goes on.
//  - The way to a body is the fake camera's CancelStalled, a look for the bodies and the making of a camera. CancelStalled is called by the
//    watchdog of the run, on a timer and from a thread of its own, so a count of the calls cannot tell a press from the watchdog: BodyWatch
//    learns the watchdog's thread before the first press and fails on a call from any other thread (the one that presses and ticks, the lanes', the
//    check's) and on a look for the bodies or a camera made; it also fails when the watchdog stopped calling (the check would be blind).
//  - Presses of every kind are made: hand steps, a step of a camera that cannot be moved, a StartLive that is not allowed, and the way back to the
//    condition's position (taken after hand steps, and taken again with nothing entered by hand).
//  - Stage 2 draws C from the pixels of the cameras and never reads the JPEG of the stage 1 frame operation, so that the live view goes on is
//    seen in C: with P unchanged, the number of the picture of C advances (a pair of the same frames is not drawn again).
// No Agent log names a cause of a body's control (the causes of codes 18 to 22).
void PressesSendNothingToABody(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    BodyWatch watch(agent);
    for (int round = 0; round < 24; ++round) {
        const auto serial = State(agent).placement.serial;
        const auto direction = round % 2 == 0 ? WpdAgentV2Direction::Right : WpdAgentV2Direction::Left;
        CHECK(Step(agent, direction, serial, round % 3 == 0 ? WpdAgentV2StepSize::Fine : WpdAgentV2StepSize::Coarse) == "PressAccepted");
        Expect(SettledNow(agent).has_value(), "the hand lane settles after a press");
    }
    CHECK(Press(agent, WpdAgentV2Press::StepPosition, "CAM-A", WpdAgentV2Direction::Right, WpdAgentV2StepSize::Coarse, State(agent).placement.serial) == "CameraNotMovable");
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressNotAllowed");
    const auto by_hand = SettledNow(agent);
    Expect(by_hand.has_value(), "the hand lane settles after the refused presses");
    if (by_hand) {
        CHECK(agent.session.ReturnToAutomatic(*by_hand));
        const auto back = SettledNow(agent);
        Expect(back.has_value(), "the hand lane settles after the way back");
        if (back) CHECK(agent.session.ReturnToAutomatic(*back));
    }
    const auto last = SettledNow(agent);
    Expect(last.has_value(), "the hand lane settles after the last press");
    if (last) {
        const auto picture = CompositeFrame(agent);
        Expect(picture && picture->placement_serial == *last, "C is drawn with the P that is now");
        const std::uint32_t number = picture ? picture->frame_number : 0;
        Expect(PumpUntil(agent, [&] {
            const auto next = CompositeFrame(agent);
            return next && next->placement_serial == *last && next->frame_number > number;
        }, 10000), "after the presses C is drawn again from new frames with P unchanged (the live view goes on)");
        Expect(State(agent).placement.serial == *last, "P did not change while C was drawn again");
    }
    CHECK(State(agent).presses[1].allowed);  // StopLive is still allowed after the presses
    watch.Verify(agent, "the presses");
    StopAndWait(agent);
    for (const auto& line : LogCopy()) {
        const auto written = AgentLogLine(line);
        for (int code = 18; code <= 22; ++code) {
            const std::string word = "code=" + std::to_string(code);
            const auto at = written.find(word);
            const bool hit = at != std::string::npos && (at + word.size() == written.size() || written[at + word.size()] == ' ');
            Expect(!hit, "no written line names the cause " + std::to_string(code) + ": " + written);
        }
    }
}

// The loop of C never takes a period below its floor (a host that gives 0 would make it spin).
void CompositePeriodFloor(const fs::path& folder) {
    const auto read = ReadAgentCondition(folder, kHash);
    CHECK(read.Read());
    if (!read.Read()) return;
    const auto& loaded = *read.source.loaded_v3;
    LiveRegistrationRuntime::Config config;
    config.base_pose = loaded.condition.base_pose;
    config.condition_sha256 = loaded.file_sha256;
    AgentCompositeLane::Config lane;
    lane.source = read.source;
    lane.runtime = std::make_shared<LiveRegistrationRuntime>(std::move(config), loaded.profile.parameters);
    for (const auto period : {std::chrono::milliseconds(0), std::chrono::milliseconds(-5), std::chrono::milliseconds(19)}) {
        lane.period = period;
        const AgentCompositeLane made(lane);
        CHECK(made.Period() == kAgentCompositeMinimumPeriod);
    }
    lane.period = std::chrono::milliseconds(20);
    CHECK(AgentCompositeLane(lane).Period() == std::chrono::milliseconds(20));
    lane.period = kAgentCompositePeriod;
    CHECK(AgentCompositeLane(lane).Period() == kAgentCompositePeriod);
}

// The v2 dispatcher talks with its parent only: the parent's process id is allowed, another is not, and a dispatcher with no parent id allows
// none.
void PeerOfTheDispatcher(const fs::path& folder) {
    Agent agent(Boundaries(folder));
    CHECK(agent.dispatcher.PeerAllowed(4242));
    CHECK(!agent.dispatcher.PeerAllowed(4243));
    const Dispatcher orphan(agent.session, 0, [] { return true; }, [](std::string_view) {});
    CHECK(!orphan.PeerAllowed(0) && !orphan.PeerAllowed(4242));
}

// One camera stops sending (B holds its frame, A goes on): as in the development preview, C is drawn only while both frames are new
// (PreviewPairFresh, two seconds), so C stops, compositeFrame is refused and the band says that C waits; it comes back when B sends again.
void OneCameraStops(const fs::path& folder) {
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    world.hold_b = true;
    CHECK(PumpUntil(agent, [&] { return !CompositeFrame(agent).has_value(); }, 10000));
    auto state = State(agent);
    CHECK(state.composite.status != WpdAgentV2CompositeStatus::Drawn);
    CHECK(RowText(state, "status") == AgentCompositeWaitingText());
    const auto encoded = encoder_calls.load();
    PumpUntil(agent, [] { return false; }, 300);
    CHECK(encoder_calls == encoded);   // nothing is drawn from the old frame of B
    CHECK(!CompositeFrame(agent).has_value());
    // The same two seconds guard the freeze of a still view, whole or of one camera: a frame of B that is too old refuses both.
    CHECK(PumpUntil(agent, [&] { return !agent.session.CanFreezeStillViewOneCamera(); }, 10000));
    CHECK(!agent.session.CanFreezeStillView() && !agent.session.FreezeStillViewOneCamera());
    world.hold_b = false;
    CHECK(PumpUntil(agent, [&] { return CompositeFrame(agent).has_value(); }, 10000));
    CHECK(PumpUntil(agent, [&] { return agent.session.CanFreezeStillViewOneCamera(); }, 10000));
    state = State(agent);
    CHECK(state.composite.status == WpdAgentV2CompositeStatus::Drawn && Row(state, "status") == nullptr);
    StopAndWait(agent);
}

// The rows of the band that the screen paints over the joined picture (#454) are found once for each plan that a picture is drawn with, and
// kept with the picture: the picture and its band belong to one plan; the same plan is not searched again for the next picture; a hand step
// (another plan) gives another band; and what the pipe reads back is what was kept.
bool SameOverlapRows(const LiveCompositeOverlapRows& a, const LiveCompositeOverlapRows& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t y = 0; y < a.size(); ++y) {
        if (a[y].first != b[y].first || a[y].end != b[y].end) return false;
    }
    return true;
}
void OverlapOfThePicture(const fs::path& folder) {
    std::atomic<unsigned> calls{0};
    auto boundaries = Boundaries(folder);
    boundaries.overlap_of = [&calls](const FixedPreviewPlan& plan) {
        ++calls;
        return LiveCompositeOverlapOf(plan);
    };
    ClearLog();
    Agent agent(std::move(boundaries));
    CHECK(StartAndDraw(agent).has_value());
    CHECK(SettledNow(agent).has_value());

    // The picture, its plan and its band: the band is the one of that plan, one entry for each row, the seam inside every run.
    const auto first = agent.session.LastPicture();
    Expect(first && first->plan && first->overlap, "the picture of P has a band");
    if (!first || !first->plan || !first->overlap) return;
    const auto direct = LiveCompositeOverlapOf(*first->plan);
    Expect(direct && SameOverlapRows(*first->overlap, *direct), "the band of the picture is the search of the plan it was drawn with");
    Expect(first->overlap->size() == first->height && first->height == first->plan->output_height && first->width == first->plan->output_width,
        "one entry for each row of the picture");
    bool inside = true;
    for (const auto& row : *first->overlap) inside = inside && row.first <= first->seam_column && first->seam_column < row.end && row.end <= first->width;
    Expect(inside, "the seam column is inside the run of every row");

    // What the pipe reads back is what was kept: the same rows (the same object), and the numbers of the picture.
    const auto shown = agent.session.ShownCompositeOverlap();
    Expect(shown && shown->rows && shown->width == first->width && shown->height == first->height && shown->seam_column == first->seam_column &&
        SameOverlapRows(*shown->rows, *first->overlap), "the band that is read is the band that was kept");

    // The same plan is searched once, however many pictures are drawn with it.
    const auto searched = calls.load();
    const auto frame_before = CompositeFrame(agent);
    Expect(frame_before.has_value(), "a picture is out");
    Expect(PumpUntil(agent, [&] {
        const auto now = CompositeFrame(agent);
        return now && frame_before && now->frame_number >= frame_before->frame_number + 3U;
    }, 20000), "more pictures are drawn with the same P");
    const auto again = agent.session.LastPicture();
    Expect(again && again->plan == first->plan && again->overlap == first->overlap, "a picture of the same plan keeps the same band");
    Expect(calls.load() == searched, "the band of a plan that was searched is not searched again");

    // A hand step is another plan, so another search: the picture of the new P carries the search of its own plan, not the rows that were kept
    // for the plan before. (One step of this condition is a fraction of a column of the picture, so the rows themselves need not differ; that
    // they move with B's tables is checked on the function, in preview_live_composite_point_contracts.)
    const auto serial = State(agent).placement.serial;
    Expect(Step(agent, WpdAgentV2Direction::Right, serial, WpdAgentV2StepSize::Coarse) == "PressAccepted", "a hand step is accepted");
    Expect(SettledNow(agent).has_value(), "the step settles");
    const auto after = agent.session.LastPicture();
    Expect(after && after->plan && after->overlap && after->plan != first->plan, "the picture of the new P has another plan and a band");
    if (after && after->plan && after->overlap) {
        const auto direct_after = LiveCompositeOverlapOf(*after->plan);
        Expect(direct_after && SameOverlapRows(*after->overlap, *direct_after), "the band of the new picture is the search of its own plan");
        Expect(after->overlap != first->overlap, "the band of the new plan is its own, not the one kept for the plan before");
        Expect(calls.load() > searched, "the plan of the step was searched");
    }

    // A band that was found is not a failure: the line of a failed band is not in the log.
    for (const auto& line : LogCopy()) {
        Expect(line.find("agent_composite_overlap") == std::string::npos, "the log holds no line of a failed band when it was found: " + line);
    }
    StopAndWait(agent);
}

// The search for the band fails (it finds nothing for one plan and throws for the next): the pictures go on being drawn and served, the band is
// none for those pictures, the Agent says so once for each plan in one fixed line without a number or a text of the failure, and nothing but the
// band is lost.
void OverlapFailureKeepsTheVideo(const fs::path& folder) {
    std::atomic<unsigned> calls{0};
    auto boundaries = Boundaries(folder);
    boundaries.overlap_of = [&calls](const FixedPreviewPlan&) -> std::shared_ptr<const LiveCompositeOverlapRows> {
        if (++calls % 2U == 0U) throw std::runtime_error("C:/needle-path/needle-text 4242.5");
        return nullptr;
    };
    ClearLog();
    Agent agent(std::move(boundaries));
    const auto picture = StartAndDraw(agent);
    Expect(picture.has_value(), "pictures are drawn when the search finds nothing");
    CHECK(SettledNow(agent).has_value());
    const auto numbered = [&](const std::string& where) {
        const auto before = CompositeFrame(agent);
        Expect(before.has_value(), where + ": a picture is served");
        Expect(PumpUntil(agent, [&] {
            const auto now = CompositeFrame(agent);
            return now && before && now->frame_number >= before->frame_number + 3U;
        }, 20000), where + ": the pictures go on");
        const auto state = State(agent);
        Expect(state.composite.status == WpdAgentV2CompositeStatus::Drawn, where + ": the band says the picture is drawn");
        const auto last = agent.session.LastPicture();
        Expect(last && last->plan && !last->jpeg.empty() && last->overlap == nullptr, where + ": the picture has its JPEG, its plan and no band");
        Expect(!agent.session.ShownCompositeOverlap().has_value(), where + ": no band is read for a picture without one");
    };
    numbered("the search finds nothing");
    const auto searched_first = calls.load();
    Expect(searched_first >= 1U, "the search was called");
    const auto serial = State(agent).placement.serial;
    Expect(Step(agent, WpdAgentV2Direction::Right, serial, WpdAgentV2StepSize::Coarse) == "PressAccepted", "a hand step is accepted");
    Expect(SettledNow(agent).has_value(), "the step settles without a band");
    numbered("the search throws");
    Expect(calls.load() > searched_first, "the plan of the step was searched");

    // Once for each plan: one line for each search, the same words every time, and nothing of the failure in it.
    std::size_t lines = 0;
    for (const auto& line : LogCopy()) {
        if (line.find("agent_composite_overlap_not_built") == std::string::npos) continue;
        ++lines;
        Expect(std::none_of(line.begin(), line.end(), [](char c) { return c >= '0' && c <= '9'; }), "the line of a failed band holds no number: " + line);
        Expect(line.find("needle") == std::string::npos && line.find('/') == std::string::npos, "the line of a failed band holds no text of the failure: " + line);
    }
    Expect(lines == calls.load(), "one line for each plan that was searched: " + std::to_string(lines) + " lines, " + std::to_string(calls.load()) + " searches");
    for (const auto& line : LogCopy()) Expect(line.find("needle") == std::string::npos, "no line holds the text of the failure: " + line);
    StopAndWait(agent);
}

// ---------------------------------------------------------------------------------------------------------------------
// The sources.
// ---------------------------------------------------------------------------------------------------------------------
void Sources(const fs::path& root) {
    const std::string inc = "src/phase0/include/a0/phase0/experimental/";
    const std::vector<std::string> lanes{inc + "agent_stage2_condition.hpp", inc + "agent_stage2_composite.hpp",
        inc + "wpd_camera_agent_v2_dispatcher.hpp", inc + "wpd_camera_agent_v2_session.hpp", inc + "agent_stage2_hand.hpp",
        inc + "agent_stage2_level.hpp"};
    // The settings folder and the condition file are named once each, in the condition header, by the same expressions as the window's.
    const auto condition = Source(root, lanes[0]);
    CHECK(Count(condition, "return WpdPhase0Folder();") == 1 && Count(condition, "WpdPhase0Folder()") == 1);
    CHECK(Count(condition, "return folder / a0::m2::experimental::kFixedCompositeConditionName;") == 1 &&
        Count(condition, "kFixedCompositeConditionName") == 1);
    CHECK(Count(condition, "WpdAppDataFolder") == 0 && Count(condition, "AgentIdentityMapPath") == 0);
    for (std::size_t index = 1; index < lanes.size(); ++index) {
        const auto text = Source(root, lanes[index]);
        Expect(Count(text, "WpdPhase0Folder") == 0 && Count(text, "WpdAppDataFolder") == 0 && Count(text, "kFixedCompositeConditionName") == 0,
            "no other place names a folder: " + lanes[index]);
    }
    // The places of the window, by their own expressions, counted per file (a change to one of them changes a count).
    const auto window_ui = Source(root, "src/phase0/experimental/wpd_dual_preview_ui.hpp");
    CHECK(Count(window_ui, "WpdPhase0Folder()/a0::m2::experimental::kFixedCompositeConditionName") == 2);
    CHECK(Count(window_ui, "WpdPhase0Folder()") == 2);
    CHECK(Count(window_ui, "WpdAppDataFolder()/\"wpd-pair-reviews\"") == 1 && Count(window_ui, "WpdAppDataFolder()") == 1);
    const auto recalibration = Source(root, "src/phase0/experimental/wpd_recalibration_ui.hpp");
    CHECK(Count(recalibration, ":WpdPhase0Folder();") == 1 && Count(recalibration, "WpdPhase0Folder()") == 1);
    CHECK(Count(recalibration, "WpdAppDataFolder()/\"wpd-pair-reviews\"") == 1 && Count(recalibration, "WpdAppDataFolder()") == 1);
    const auto window_main = Source(root, "src/phase0/experimental/wpd_dual_preview_main.cpp");
    CHECK(Count(window_main, "WpdPhase0Folder()/kMountOrientationSettingsName") == 1);
    // The same folders as paths (nothing is opened).
    CHECK(AgentSettingsFolder() == WpdPhase0Folder());
    CHECK(AgentConditionFile(AgentSettingsFolder()) == WpdPhase0Folder() / m2::kFixedCompositeConditionName);
    // The dispatcher judges a press by WpdAgentV2JudgePress only, and the session's rule is asked from inside it.
    const auto dispatcher = Source(root, lanes[2]);
    CHECK(Count(dispatcher, "WpdAgentV2JudgePress(") == 1);
    CHECK(Count(dispatcher, ".Remember(") == 0 && Count(dispatcher, "WpdAgentV2StepTargetRejection") == 0);
    CHECK(Count(dispatcher, "session_.Press(") == 1);
    const auto judge_at = dispatcher.find("WpdAgentV2JudgePress(");
    const auto press_at = dispatcher.find("session_.Press(");
    CHECK(judge_at != std::string::npos && press_at != std::string::npos && press_at > judge_at && press_at - judge_at < 200);
    // The Agent's one entrance into the hand lane carries the serial of the picture, always.
    const auto hand = Source(root, inc + "agent_stage2_hand.hpp");
    CHECK(Count(hand, "lane.Press(") == 1 && Count(hand, "std::uint64_t seen_serial)") == 1 && Count(hand, "std::optional<std::uint64_t> seen_serial") == 0);
    const auto session_source = Source(root, inc + "wpd_camera_agent_v2_session.hpp");
    CHECK(Count(session_source, "AgentHandPress(") == 1 && Count(session_source, "->Press(") == 0 && Count(session_source, ".Press(") == 2);
    // The hand lane of the Agent is told that the Agent has the button "自動調整" exactly when an entrance of the estimate was given (so that its
    // refusals name it only then), from the boundary and nowhere else; no fixed value is written.
    CHECK(Count(session_source, "host.estimate_button=static_cast<bool>(boundaries_.live_estimate);") == 1 &&
        Count(session_source, "estimate_button=") == 1 && Count(session_source, "estimate_button=true") == 0 && Count(session_source, "estimate_button=false") == 0);
    CHECK(Count(session_source, "AgentHandSessionBegins(") == 1 && Count(session_source, "NoteNonHandPlacementChange") == 0);
    // The button "自動調整" of the Agent: the session hands it to the hand header's one entrance (the seen serial first, then the development
    // preview's button), and judges nothing of the button itself; an estimate that replaced P reaches the lane through the hand header too.
    CHECK(Count(session_source, "AgentHandEstimatePress(") == 1 && Count(session_source, "PressEstimate(") == 0 &&
        Count(session_source, "RequestEstimate(") == 0);
    // (The lane is told of a change that no hand step made in two places: a session that began, and an estimate that replaced P.)
    CHECK(Count(hand, "return lane.PressEstimate(drawn);") == 1 && Count(hand, "PressEstimate(") == 1 && Count(hand, "lane.NoteNonHandPlacementChange(") == 2);
    CHECK(Count(session_source, "AgentHandNotePlacement(") == 1 && Count(session_source, "NoteEstimatedPlacement();") == 4);
    CHECK(Count(session_source, "AgentHandReturnPress(*hand_,seen_serial,runtime_->Status().placement.serial,EstimateConnected());") == 1);
    // The runtime of a session is configured by the shared function (the development preview's), with both checks and the entrance's presence; the
    // session writes no part of the configuration by hand (no live_enabled of its own).
    CHECK(Count(session_source, "LiveRuntimeConfigFor(loaded,std::move(setup))") == 1 && Count(session_source, "LiveRegistrationRuntime::Config") == 0 &&
        Count(session_source, ".live_enabled") == 0);
    CHECK(Count(session_source, "setup.hand_check=MakeLiveHandChecker(loaded,cover_gate_);") == 1 &&
        Count(session_source, "setup.mapping_check=MakeLiveMappingChecker(loaded,cover_gate_);") == 1 &&
        Count(session_source, "setup.estimate_connected=EstimateConnected();") == 1);
    // The names of the cameras in the line of the live position come from the placement of the condition read (#463 L1), set once and nowhere else.
    CHECK(Count(session_source, "setup.rig_placement=condition_->rig.placement;") == 1 && Count(session_source, "rig_placement=") == 1);
    // The composite lane connects the estimate the way every host does (live_registration_runtime.hpp, live_composite_frame.hpp), and only with an
    // entrance; the session gives it the entrance only in a session that can ask for one.
    const auto composite_source = Source(root, lanes[1]);
    CHECK(Count(composite_source, "MakeRuntimeLiveEstimator(config_.runtime, config_.live_estimate, LiveRegistrationRangesOfSource(config_.source))") == 1 &&
        Count(composite_source, "SnapshotReducedLivePair(") == 1 && Count(composite_source, "LiveEstimatePairReady(") == 1 &&
        Count(composite_source, "if (config_.live_estimate) {") == 1);
    CHECK(Count(session_source, "if(runtime_->Enabled())lane.live_estimate=boundaries_.live_estimate;") == 1 &&
        Count(session_source, "boundaries_.live_estimate") == 3);
    // The frames of the estimate are held only where the worker asks whether a pair is ready (ReadFrameTimes); C's frames (ReadFrames) never are.
    CHECK(Count(session_source, "if(estimate_frames_held_.load())return times;") == 1 && Count(session_source, "estimate_frames_held_") == 3 &&
        Count(session_source, "void HoldEstimateFrames(bool held) noexcept {estimate_frames_held_.store(held);}") == 1);
    CHECK(Count(session_source, "AgentHandSessionEnds(") == 1 && Count(session_source, ".Drain(") == 0 && Count(session_source, "SetNotice(") == 0);
    // The order of the development preview's session start: the hand lane ends the session before (the check that runs is waited for, what
    // waited is dropped and the sentence is said again) before the machine is copied, and both before the condition is read; the new
    // session is noted after its runtime is made. The machine is kept apart from the runtime. It is copied at three places and nowhere else, each
    // named by the function it stands in: twice in the start of the lanes (before the runtime of the session before goes, and after the new runtime
    // is made), and once when the lanes cannot start (after a position corrected from the photos that waits is dropped, so the machine goes on to
    // the next session as the development window does it).
    const std::string carry_copy = "placement_carry_=runtime_->PlacementMachine();";
    CHECK(Count(session_source, carry_copy) == 3 && Count(session_source, "setup.placement=placement_carry_;") == 1);
    {
        const auto lanes_begin = session_source.find("void BeginLanes(){");
        const auto lanes_throw = session_source.find("void BeginLanesOrThrow(){");
        CHECK(Count(session_source, "void BeginLanes(){") == 1 && Count(session_source, "void BeginLanesOrThrow(){") == 1);
        CHECK(lanes_begin != std::string::npos && lanes_throw != std::string::npos && lanes_begin < lanes_throw);
        // The failure path: one copy, after the waiting correction is dropped and inside the catch that stands before the start itself.
        const auto catch_at = session_source.find("}catch(...){", lanes_begin);
        const auto dropped = session_source.find("DropWaitingCorrection(\"worker-start-failed\");", lanes_begin);
        const auto kept = session_source.find(carry_copy, lanes_begin);
        CHECK(Count(session_source.substr(lanes_begin, lanes_throw - lanes_begin), carry_copy) == 1);
        CHECK(catch_at != std::string::npos && catch_at < dropped && dropped < kept && kept < lanes_throw);
        // The start itself: the two copies, in this order.
        CHECK(Count(session_source.substr(lanes_throw), carry_copy) == 2);
        const auto ends = session_source.find("AgentHandSessionEnds(");
        const auto copy = session_source.find(carry_copy, lanes_throw);
        const auto read = session_source.find("ReadAgentCondition(");
        const auto made = session_source.find("std::make_shared<LiveRegistrationRuntime>(");
        const auto copy_after = session_source.find(carry_copy, made);
        const auto begins = session_source.find("AgentHandSessionBegins(");
        CHECK(ends != std::string::npos && ends < copy && copy < read && read < made && made < copy_after && copy_after < begins && begins != std::string::npos);
    }
    // An allowed StartLive is answered as taken whatever the lanes do: the beginning of the lanes is called inside one try, once. The other
    // callers are the change of the placement (#463) and the reload of the condition after a keep (#471), which begin the lanes again as a start
    // does.
    CHECK(Count(session_source, "BeginLanesOrThrow();") == 1 && Count(session_source, "BeginLanes();") == 3);
    CHECK(Count(session_source, "if((BodiesBeingLookedFor() || base_.LiveRunning()) && !OneCameraSession())BeginLanes();") == 1);
    {
        const auto call = session_source.find("BeginLanesOrThrow();");
        const auto opened = session_source.rfind("try{", call);
        CHECK(call != std::string::npos && opened != std::string::npos && call - opened < 40);
    }
    // The test boundary that holds a check reaches the gate in one place, from the boundaries only.
    CHECK(Count(session_source, ".hold") == 1 && Count(session_source, "cover_gate_.hold=boundaries_.check_hold;") == 1);
    CHECK(Count(hand, "lane.Drain()") == 1 && Count(hand, "lane.SetNotice(dropped ? LiveHandQueueLostText(dropped) : std::string());") == 1);
    // The spelling of a level mark is written in the pipe agreement only, not in the part.
    CHECK(Count(Source(root, inc + "d810_level_text.hpp"), "\"bodyUnverified\"") == 0);
    CHECK(Count(Source(root, inc + "agent_stage2_level.hpp"), "\"bodyUnverified\"") == 0);
    // The words the Agent must not carry, and no #if, in the lanes.
    for (const auto& lane : lanes) {
        const auto text = Source(root, lane);
        for (const char* word : {"#if", "GetEnvironmentVariable", "getenv", "dupenv", "LoadLibrary", "GetProcAddress", "WpdSettings",
                 "DefaultIdentityMapPath", "wpd_dual_preview_", "live_placement_controls_ui", "live_registration_estimate", "EstimateLiveRegistration",
                 "ConnectedLiveEstimatorEntrance", "RegOpenKey", "SendCommand", "ProductLiveCamera", "WpdProductLiveGate", "IPortableDevice",
                 "CoInitialize"}) {
            Expect(text.find(word) == std::string::npos, lane + " does not hold " + word);
        }
    }
    // The Agent's filter of a log line is defined once under src/ (the stage 2 lanes shorten their hashes with a function of another name),
    // and a line of the lanes is shortened first and then given to the host's Log.
    {
        std::size_t filters = 0, shorteners = 0;
        for (const auto& entry : fs::recursive_directory_iterator(root / "src")) {
            if (!entry.is_regular_file()) continue;
            const auto extension = entry.path().extension().string();
            if (extension != ".hpp" && extension != ".h" && extension != ".cpp") continue;
            const auto text = ReadAll(entry.path());
            filters += Count(text, "inline std::string AgentLogLine(");
            shorteners += Count(text, "inline std::string AgentShortHashes(");
        }
        CHECK(filters == 1 && shorteners == 1);
        CHECK(Count(session_source, "Log(AgentShortHashes(line));") == 1 && Count(session_source, "AgentLogLine(") == 0);
    }
    // On: the Agent's main serves the stage 3 session and dispatcher, over the stage 2 session, and gives the stage 2 session the folder, the
    // encoder, the entrance of the estimate and the priority of its worker only. The entrance is named once, there.
    const auto agent_main = Source(root, "src/phase0/wpd_camera_agent_main.cpp");
    CHECK(Count(agent_main, "boundaries.live_estimate = ConnectedLiveEstimatorEntrance();") == 1 && Count(agent_main, "ConnectedLiveEstimatorEntrance") == 1);
    CHECK(Count(agent_main, "boundaries.live_worker_run = MakeWpdAgentLiveWorkerRun();") == 1 && Count(agent_main, "EstimateLiveRegistration") == 0);
    CHECK(Count(agent_main, "WpdCameraAgentV2Session<ProductLiveCamera, ProductAgentBackend>") == 1);
    CHECK(Count(agent_main, "using ProductSession = WpdCameraAgentV3Session<ProductLiveSession>;") == 1);
    CHECK(Count(agent_main, "WpdCameraAgentV3Dispatcher<ProductSession>") == 1);
    CHECK(Count(agent_main, "WpdCameraAgentV2Dispatcher<") == 0 && Count(agent_main, "WpdCameraAgentDispatcher<") == 0);
    CHECK(Count(agent_main, "boundaries.settings_folder = AgentSettingsFolder();") == 1);
    // The encoder is named twice and nowhere else: for the lane of C, and for the crops of the result preview (#446), each on its own thread.
    CHECK(Count(agent_main, "AgentCompositeJpegOnLaneThread(") == 2);
    CHECK(Count(agent_main, "boundaries.encoder = [](const LiveFramePixels& frame) { return AgentCompositeJpegOnLaneThread(frame); };") == 1);
    CHECK(Count(agent_main,
              "boundaries.result_preview_encoder = [](const WpdAgentPreviewCropPixels& frame) { return AgentCompositeJpegOnLaneThread(frame); };") == 1);
    // The encoder of the crops is given once: no later line of the main puts another one in its place.
    CHECK(Count(agent_main, "result_preview_encoder =") == 1);
    for (const char* word : {"check_hold", "overlap_of", "view_maps", "composite_period", ".hash", "live_hand_lane"}) {
        Expect(agent_main.find(word) == std::string::npos, std::string("the Agent's main does not name ") + word);
    }
    // The stage 2 tests are built in the Agent's own build folder too: none of them includes a part of the development window.
    {
        const std::regex window_include(R"(#\s*include\s*[<"][^>"]*(wpd_dual_preview_|live_placement_controls_ui\.hpp))");
        for (const char* file : {"tests/agent_stage2_harness.hpp", "tests/agent_stage2_host_tests.cpp", "tests/agent_stage2_agreement_tests.cpp",
                 "tests/agent_stage2_live_capture_agreement_tests.cpp"}) {
            const auto text = ReadAll(root / file);
            Expect(!text.empty(), std::string("the test source is read: ") + file);
            Expect(!std::regex_search(text, window_include), std::string(file) + " includes no part of the development window");
        }
        Expect(std::regex_search(std::string("#include \"a0/phase0/experimental/wpd_dual_preview_ui.hpp\""), window_include),
            "the search of a window include is not blind");
    }
}


// ---------------------------------------------------------------------------------------------------------------------
// #426 (ADR-0044): the hold and the loan of the open sessions, on the real stage 2 session. The cameras of these scenes carry the
// hand-over word as the focus cameras of the product do, and their workers run the same hold step (ProductLiveLoanHold) at each
// frame boundary. What a worker reads as the Live View state there is the scene's.
// ---------------------------------------------------------------------------------------------------------------------
struct LoanWorld {
    // What a worker reads as the Live View state at its frame boundary, and how often the workers read it.
    std::atomic<unsigned long> live_status{1};
    std::atomic<int> status_reads{0};
    // The frames published, the workers that went on with a frame after a hold, the workers that ended, and the ends that found the
    // worker's session lent (never one: a worker waits for the return).
    std::atomic<int> frames{0}, released{0}, ended{0}, ended_while_lent{0};
    void Reset() {
        live_status = 1;
        status_reads = 0;
        frames = 0;
        released = 0;
        ended = 0;
        ended_while_lent = 0;
    }
};
LoanWorld loan_world;

struct LoanCamera : FakeCamera {
    using FakeCamera::FakeCamera;
    ProductLiveLoan& Loan() { return loan_; }
    ProductLiveLoanBefore LoanBefore() const { return loan_before_.load(); }
    void Run() {
        opened = true;
        start_attempted = true;
        while (!stopping) {
            // CAM-B can be kept from its frame boundary (world.hold_b), as a worker that is inside a long call.
            if (alias == "CAM-B" && world.hold_b && frames > 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                continue;
            }
            // The frame boundary.
            const auto end = ProductLiveLoanHold(loan_, loan_before_, [this] { return stopping.load(); }, [] {
                ++loan_world.status_reads;
                return loan_world.live_status.load();
            });
            if (end == ProductLiveLoanHoldEnd::Released) ++loan_world.released;
            if (end == ProductLiveLoanHoldEnd::Retired) break;
            {
                std::lock_guard lock(mutex);
                std::lock_guard world_lock(world.mutex);
                const auto now = Clock::now();
                if (!frames) first = now;
                last = now;
                ++frames;
                pixels = alias == "CAM-A" ? world.a : world.b;
                level = alias == "CAM-A" ? world.level_a : world.level_b;
                if (level) level_history.Add(now, *level);
                else level_history.Clear();
                jpeg = DecodedJpeg{{0xff, 0xd8, static_cast<unsigned char>(alias == "CAM-A" ? 0xA1 : 0xB2), static_cast<unsigned char>(frames & 0xFF),
                                       0xff, 0xd9},
                    frames, kFrameWidth, kFrameHeight};
            }
            ++loan_world.frames;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        // The worker's own end (its one stop and one close).
        if (!loan_.RetireUnlessLent()) ++loan_world.ended_while_lent;
        stopped = true;
        closed = true;
        done = true;
        ++loan_world.ended;
    }

private:
    ProductLiveLoan loan_;
    std::atomic<ProductLiveLoanBefore> loan_before_{ProductLiveLoanBefore::Unread};
};

using LoanSession = WpdCameraAgentV2Session<LoanCamera, FakeBackend>;
static_assert(LoanSession::kStillLoan, "a session of cameras that carry the hand-over word can hold them");
static_assert(!Session::kStillLoan, "a session of cameras without the hand-over word cannot");

struct LoanAgent {
    LoanSession session;
    WpdCameraAgentV2Dispatcher<LoanSession> dispatcher;
    explicit LoanAgent(WpdAgentStage2Boundaries boundaries)
        : session(std::move(boundaries)), dispatcher(session, 4242, [] { return true; }, [](std::string_view line) { Log(std::string(line)); }) {}
    ~LoanAgent() { (void)dispatcher.Shutdown(); }
};

// The result code of a StartLive or StopLive press on the lending session, through its dispatcher (as Press of the harness).
std::string LoanPress(LoanAgent& agent, WpdAgentV2Press press) {
    WpdAgentV2Request request;
    request.request_id = NextId();
    request.operation = WpdAgentV2Operation::Press;
    request.press = press;
    request.press_id = NextPressId();
    request.direction = WpdAgentV2Direction::Left;
    request.size = WpdAgentV2StepSize::Coarse;
    request.seen_serial = 0;
    WpdAgentV2PressPayload sent;
    sent.press = press;
    sent.press_id = request.press_id;
    sent.camera_alias = request.camera_alias;
    sent.direction = request.direction;
    sent.size = request.size;
    sent.seen_serial = request.seen_serial;
    const auto raw = agent.dispatcher.Handle(BuildWpdAgentV2Request(request));
    answers_seen.push_back(raw);
    auto parse = ParseWpdAgentV2Response(raw, WpdAgentV2ResponseExpectation::ForPress(request.request_id, sent));
    if (!parse.ok) parse = ParseWpdAgentV2Response(raw, WpdAgentV2ResponseExpectation::ForRefusal(request.request_id));
    Expect(parse.ok, "a press answer of the lending session is read by the client's reader");
    return parse.response.result_code;
}
template <class Predicate>
bool LoanPumpUntil(LoanAgent& agent, Predicate&& predicate, int timeout_ms = 60000) {
    const auto limit = Clock::now() + std::chrono::milliseconds(timeout_ms);
    while (Clock::now() < limit) {
        agent.dispatcher.Tick();
        if (predicate()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}
// Starts Live on the lending cameras and waits until the pair is drawn (a pair capture could freeze its view).
bool StartLoanLive(LoanAgent& agent) {
    Expect(LoanPress(agent, WpdAgentV2Press::StartLive) == "PressAccepted", "StartLive is accepted on the lending cameras");
    const bool drawn = LoanPumpUntil(agent, [&] {
        (void)agent.session.CompositeFrame();
        return agent.session.CanFreezeStillView();
    });
    Expect(drawn, "the pair is drawn on the lending cameras");
    return drawn;
}
LoanSession::StillHoldProgress WaitForHold(LoanAgent& agent, int timeout_ms = 30000) {
    auto hold = LoanSession::StillHoldProgress::waiting;
    (void)LoanPumpUntil(agent, [&] {
        hold = agent.session.PollStillHold();
        return hold != LoanSession::StillHoldProgress::waiting;
    }, timeout_ms);
    return hold;
}
LoanSession::StillCloseProgress WaitForStillClose(LoanAgent& agent, int timeout_ms = 30000) {
    auto close = LoanSession::StillCloseProgress::waiting;
    (void)LoanPumpUntil(agent, [&] {
        close = agent.session.PollStillClose();
        return close != LoanSession::StillCloseProgress::waiting;
    }, timeout_ms);
    return close;
}
// Live is stopped and closed and nothing of the session before is left to wait for: a StartLive would be taken.
bool WaitUntilLiveCanStart(LoanAgent& agent) {
    return LoanPumpUntil(agent, [&] { return agent.session.LiveSessionsClosed() && !agent.session.LiveStartWaitsForSessionEnd(); }, 30000);
}
// The sessions a scene borrowed. They go back at the latest when the scene is left: a worker never ends while its session is lent,
// so a scene that failed half way would otherwise never end. Declared after the agent, so that it goes first.
struct TakenLoans {
    struct One {
        ProductLiveLoan* word{};
        ProductLiveLoan::Token token{};
    };
    std::array<One, 2> taken;
    ~TakenLoans() { (void)ReturnAll(); }
    bool Take(LoanAgent& agent) {
        return agent.session.TakeStillLoan([&](std::size_t index, LoanCamera& camera, ProductLiveLoan::Token token) {
            if (index >= taken.size() || taken[index].word) return false;
            taken[index] = One{&camera.Loan(), token};
            return true;
        });
    }
    bool BothLent() const {
        return taken[0].word && taken[1].word && taken[0].word != taken[1].word && taken[0].word->IsLentTo(taken[0].token) &&
            taken[1].word->IsLentTo(taken[1].token);
    }
    // True when two sessions were lent and both went back with their tokens.
    bool ReturnAll() {
        int returned = 0;
        for (auto& one : taken) {
            if (one.word && one.word->Return(one.token)) ++returned;
            one = One{};
        }
        return returned == 2;
    }
};

// The hold is answered, the sessions are lent and given back, and the loan ends by the close of before.
void StillHoldLendsAndCloses(const fs::path& folder) {
    using Hold = LoanSession::StillHoldProgress;
    using Close = LoanSession::StillCloseProgress;
    ClearLog();
    loan_world.Reset();
    LoanAgent agent(Boundaries(folder));
    TakenLoans loans;
    if (!StartLoanLive(agent)) return;
    // Nothing is held yet: nothing to wait for, to lend or to end.
    CHECK(!agent.session.StillHoldActive() && agent.session.PollStillHold() == Hold::closed_path);
    CHECK(!loans.Take(agent));
    CHECK(!agent.session.EndStillLoan());
    CHECK(agent.session.BeginStillHold());
    CHECK(agent.session.StillHoldActive());
    CHECK(!agent.session.BeginStillHold());    // a hold does not stack
    CHECK(!agent.session.BeginStillClose());   // and the close of before does not begin under it
    CHECK(WaitForHold(agent) == Hold::held);
    CHECK(agent.session.PollStillHold() == Hold::held && agent.session.StillHoldActive());
    // Each worker read the Live View state once, at its frame boundary, and parked: the lanes are ended, the sessions stay open and no
    // frame is asked for.
    CHECK(loan_world.status_reads == 2);
    CHECK(!agent.session.LanesRunning() && !agent.session.LiveSessionsClosed());
    const int frames = loan_world.frames;
    (void)LoanPumpUntil(agent, [] { return false; }, 200);
    CHECK(loan_world.frames == frames);
    // The loan: each parked session is lent once.
    CHECK(loans.Take(agent));
    CHECK(loans.BothLent());
    TakenLoans second;
    CHECK(!second.Take(agent));
    CHECK(loans.BothLent());   // the refused second take changed nothing
    // The camera transaction is over: the borrower gives the sessions back, then the host ends the loan by the close of before.
    CHECK(loans.ReturnAll());
    CHECK(agent.session.EndStillLoan());
    CHECK(!agent.session.StillHoldActive() && !agent.session.StillLiveEnding());
    CHECK(WaitForStillClose(agent) == Close::closed);
    agent.session.EndStillClose();
    // Each worker ended once, by its own end, with no frame after the hold; and Live can be started again.
    CHECK(loan_world.ended == 2 && loan_world.ended_while_lent == 0 && loan_world.released == 0 && loan_world.frames == frames);
    CHECK(WaitUntilLiveCanStart(agent));
    CHECK(!LogHas("C agent_still_hold"));
}

// The close begins while the sessions are still lent: the stop reaches the workers, and none of them ends before its session is back.
void StillLoanIsNotEndedUnderItsBorrower(const fs::path& folder) {
    using Hold = LoanSession::StillHoldProgress;
    using Close = LoanSession::StillCloseProgress;
    ClearLog();
    loan_world.Reset();
    LoanAgent agent(Boundaries(folder));
    TakenLoans loans;
    if (!StartLoanLive(agent)) return;
    CHECK(agent.session.BeginStillHold());
    CHECK(WaitForHold(agent) == Hold::held);
    CHECK(loans.Take(agent) && loans.BothLent());
    CHECK(agent.session.EndStillLoan());
    for (int poll = 0; poll < 15; ++poll) {
        agent.dispatcher.Tick();
        CHECK(agent.session.PollStillClose() == Close::waiting);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    CHECK(loan_world.ended == 0 && loans.BothLent());
    CHECK(loans.ReturnAll());
    CHECK(WaitForStillClose(agent) == Close::closed);
    agent.session.EndStillClose();
    CHECK(loan_world.ended == 2 && loan_world.ended_while_lent == 0 && loan_world.released == 0);
    CHECK(WaitUntilLiveCanStart(agent));
}

// A worker that does not come to its frame boundary within three seconds: the hold is given up, the workers get their sessions back
// and the close of before begins in the same press. The limit is for the workers only.
void StillHoldGivesUpOnAWorker(const fs::path& folder) {
    using Hold = LoanSession::StillHoldProgress;
    using Close = LoanSession::StillCloseProgress;
    ClearLog();
    loan_world.Reset();
    LoanAgent agent(Boundaries(folder));
    TakenLoans loans;
    if (!StartLoanLive(agent)) return;
    world.hold_b = true;
    (void)LoanPumpUntil(agent, [] { return false; }, 200);   // CAM-B has seen the switch: it no longer comes to a frame boundary
    const auto begun = Clock::now();
    CHECK(agent.session.BeginStillHold());
    const auto hold = WaitForHold(agent, 15000);
    const auto waited = Clock::now() - begun;
    world.hold_b = false;
    CHECK(hold == Hold::closed_path);
    CHECK(waited >= std::chrono::seconds{3} && waited < std::chrono::seconds{10});
    CHECK(LogHas("C agent_still_hold result=closed_path part=workers"));
    CHECK(!agent.session.StillHoldActive() && !agent.session.StillLiveEnding());
    CHECK(!loans.Take(agent));   // nothing is lent on this way
    CHECK(WaitForStillClose(agent) == Close::closed);
    agent.session.EndStillClose();
    // Only the worker that came to its frame boundary read the state (it was given its session back, and the stop of the close ended
    // it as it ends any worker).
    CHECK(loan_world.status_reads == 1);
    CHECK(loan_world.ended == 2 && loan_world.ended_while_lent == 0);
    CHECK(WaitUntilLiveCanStart(agent));
}

// Live View found off at the frame boundary: the workers stay parked, nothing is lent and the close of before begins in the same press.
void StillHoldFindsLiveViewOff(const fs::path& folder) {
    using Hold = LoanSession::StillHoldProgress;
    using Close = LoanSession::StillCloseProgress;
    ClearLog();
    loan_world.Reset();
    LoanAgent agent(Boundaries(folder));
    TakenLoans loans;
    if (!StartLoanLive(agent)) return;
    loan_world.live_status = 0;
    const auto begun = Clock::now();
    CHECK(agent.session.BeginStillHold());
    CHECK(WaitForHold(agent) == Hold::closed_path);
    CHECK(Clock::now() - begun < std::chrono::seconds{3});   // decided when both had parked, not by the limit
    CHECK(LogHas("C agent_still_hold result=closed_path part=live_off") && !LogHas("part=workers"));
    CHECK(!agent.session.StillHoldActive() && !loans.Take(agent));
    const int frames = loan_world.frames;
    CHECK(loan_world.status_reads == 2 && loan_world.released == 0);
    CHECK(WaitForStillClose(agent) == Close::closed);
    agent.session.EndStillClose();
    // No worker was let go for a frame between its hold and its end.
    CHECK(loan_world.ended == 2 && loan_world.ended_while_lent == 0 && loan_world.released == 0 && loan_world.frames == frames);
    CHECK(WaitUntilLiveCanStart(agent));
}

// A hold that is withdrawn ends by the close of before; a hold that is aborted ends by the stop of Live with no close of a still
// under way; and a capture that ends with its hold still open ends it by the stop. After each of them the next start is taken.
void StillHoldIsWithdrawnOrAborted(const fs::path& folder) {
    using Hold = LoanSession::StillHoldProgress;
    using Close = LoanSession::StillCloseProgress;
    ClearLog();
    loan_world.Reset();
    {
        LoanAgent agent(Boundaries(folder));
        if (!StartLoanLive(agent)) return;
        CHECK(agent.session.BeginStillHold());
        CHECK(agent.session.EndStillLoan());   // withdrawn at once, whether or not a worker has answered
        CHECK(!agent.session.StillHoldActive());
        CHECK(WaitForStillClose(agent) == Close::closed);
        agent.session.EndStillClose();
        CHECK(loan_world.ended == 2 && loan_world.ended_while_lent == 0);
        CHECK(WaitUntilLiveCanStart(agent));
    }
    loan_world.Reset();
    {
        LoanAgent agent(Boundaries(folder));
        if (!StartLoanLive(agent)) return;
        CHECK(agent.session.BeginStillHold());
        CHECK(WaitForHold(agent) == Hold::held);
        agent.session.AbortStillLoan();
        CHECK(!agent.session.StillHoldActive() && !agent.session.StillLiveEnding());
        CHECK(agent.session.PollStillClose() == Close::failed);   // no close of a still was begun
        CHECK(WaitUntilLiveCanStart(agent));
        CHECK(loan_world.ended == 2 && loan_world.ended_while_lent == 0 && loan_world.released == 0);
        agent.session.AbortStillLoan();   // nothing is open: nothing happens
        CHECK(agent.session.LiveSessionsClosed());
        // The next session holds again, and a capture that ends with the hold still open ends it.
        if (!StartLoanLive(agent)) return;
        CHECK(agent.session.BeginStillHold());
        CHECK(WaitForHold(agent) == Hold::held);
        agent.session.EndStillClose();
        CHECK(!agent.session.StillHoldActive());
        CHECK(WaitUntilLiveCanStart(agent));
        CHECK(loan_world.ended == 4 && loan_world.ended_while_lent == 0 && loan_world.released == 0);
    }
}

// Live is stopped from outside while the hold waits: the capture closes nothing, and the end of Live by itself is what is waited for.
void LiveEndsByItselfDuringTheHold(const fs::path& folder) {
    using Hold = LoanSession::StillHoldProgress;
    using Close = LoanSession::StillCloseProgress;
    using LiveEnd = LoanSession::LiveEndProgress;
    ClearLog();
    loan_world.Reset();
    LoanAgent agent(Boundaries(folder));
    if (!StartLoanLive(agent)) return;
    CHECK(agent.session.BeginStillHold());
    CHECK(LoanPress(agent, WpdAgentV2Press::StopLive) == "PressAccepted");
    CHECK(agent.session.PollStillHold() == Hold::live_ending);
    CHECK(!agent.session.StillHoldActive() && agent.session.StillLiveEnding());
    CHECK(agent.session.PollStillHold() == Hold::live_ending);
    CHECK(LogHas("C agent_still_hold result=live_ending"));
    CHECK(agent.session.PollStillClose() == Close::failed);   // the capture has no close of its own
    auto end = LiveEnd::waiting;
    CHECK(LoanPumpUntil(agent, [&] {
        end = agent.session.PollLiveEnd();
        return end != LiveEnd::waiting;
    }, 30000));
    CHECK(end == LiveEnd::closed);
    CHECK(loan_world.ended == 2 && loan_world.ended_while_lent == 0);
    agent.session.EndStillClose();
    CHECK(!agent.session.StillLiveEnding());
    CHECK(WaitUntilLiveCanStart(agent));
}

// A session whose cameras carry no hand-over word never holds: every function of the hold says "not possible" and touches nothing,
// and the close of before works as it did.
void NoHoldWithoutTheHandOverWord(const fs::path& folder) {
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    CHECK(!agent.session.BeginStillHold() && !agent.session.StillHoldActive() && !agent.session.StillLiveEnding());
    CHECK(agent.session.PollStillHold() == Session::StillHoldProgress::closed_path);
    CHECK(!agent.session.TakeStillLoan([](std::size_t, FakeCamera&, std::uint64_t) { return true; }));
    CHECK(!agent.session.EndStillLoan());
    agent.session.AbortStillLoan();
    CHECK(agent.session.PollLiveEnd() == Session::LiveEndProgress::closed);
    CHECK(agent.session.CanFreezeStillViewOneCamera());   // Live still runs
    CHECK(agent.session.BeginStillClose());
    auto closed = Session::StillCloseProgress::waiting;
    CHECK(PumpUntil(agent, [&] {
        closed = agent.session.PollStillClose();
        return closed != Session::StillCloseProgress::waiting;
    }, 30000));
    CHECK(closed == Session::StillCloseProgress::closed);
    agent.session.EndStillClose();
}

// The map of this executable (the lanes, the dispatcher and the session as the Agent holds them, linked with the Agent's libraries): no entrance
// of an estimate is linked.
void MapOfThisExecutable(const char* argv0) {
    fs::path map = fs::path(argv0);
    map.replace_extension(".map");
    const auto text = ReadAll(map);
    Expect(!text.empty(), "the map of the test executable is read");
    if (text.empty()) return;
    // The control: the same search finds a function that the lanes do link (the check of a hand step, which the Agent always needs), so that
    // an absent name below is absent from the map and not missed by the search.
    Expect(text.find("?CheckHandStep@") != std::string::npos, "the search finds a function that is linked: CheckHandStep");
    for (const char* name : {"EstimateLiveRegistration", "ConnectedLiveEstimatorEntrance", "LiveEstimateDetail"}) {
        // A function's decorated name begins "?<name>@"; a string literal that holds the name (the word lists of this test) does not.
        Expect(text.find(std::string("?") + name + "@") == std::string::npos, std::string("the map has no ") + name);
    }
    // The test links the libraries of the Agent (and the writers of its fixtures), not the estimator: the entrance of the estimate on the grid is
    // not in the map. The control is an object of the Agent's set, found by the same kind of search.
    Expect(text.find("confirmed_position_check") != std::string::npos, "the search finds an object of the Agent's libraries: confirmed_position_check");
    Expect(text.find("?EstimateRegistrationOnGrid@") == std::string::npos, "the map has no EstimateRegistrationOnGrid");
}
}  // namespace

int main(int argc, char* argv[]) {
    try {
        if (argc != 3) throw std::invalid_argument("expected the repository root and the shared rig profile v2 fixture folder");
        const fs::path root = argv[1], fixtures = argv[2];
        profile_path = fixtures / "calibrated-draft.json";
        if (ReadAll(profile_path).empty()) throw std::runtime_error("fixture profile is missing");
        const auto step = [](const char* name) { std::cerr << "[" << name << "]" << std::endl; };
        step("sources");
        Sources(root);
        MapOfThisExecutable(argv[0]);
        const auto normal = MakeSettings("normal", false, kRegion);
        const auto rotated = MakeSettings("rotated", true, kRegion);
        step("before live");
        BeforeLive(normal);
        step("start while the bodies are looked for");
        StartWhileTheBodiesAreLookedFor(normal);
        step("lanes stop when the start ends");
        LanesStopWhenTheStartEnds(normal);
        step("draws with P");
        DrawsWithP(normal, rotated);
        step("the line of the live position names the cameras");
        PlacementLineNamesTheCameras(normal, rotated);
        step("position words of an uncovered placement");
        PositionWordsOfAnUncoveredPlacement(normal);
        step("freezes the drawn pair before still");
        FreezesTheDrawnPairBeforeStill(normal);
        step("freezes the pair when the condition draws no picture");
        FreezesThePairWhenTheConditionDrawsNoPicture(normal);
        step("log lines");
        LogLines();
        step("placement goes on");
        PlacementGoesOn(normal);
        step("condition is reloaded while live runs");
        ConditionIsReloadedWhileLiveRuns(normal);
        step("condition refused");
        ConditionRefused();
        step("condition does not need the mount file");
        ConditionDoesNotNeedTheMountFile();
        step("control ledger");
        ControlLedger(normal);
        step("hand steps");
        HandSteps(normal);
        step("unreadable after read");
        UnreadableAfterRead(normal);
        step("presses dropped by the stop");
        PressesDroppedByTheStop(normal);
        step("StartLive refused while presses wait");
        StartLiveRefusedWhilePressesWait(normal);
        step("hand lane drops what waits when a session begins");
        HandLaneDropsWhatWaitsWhenASessionBegins(normal);
        step("StartLive refused while a check is held");
        StartLiveRefusedWhileACheckIsHeld(normal);
        step("StartLive refused while the lanes end");
        StartLiveRefusedWhileTheLanesEnd(normal);
        step("a refused start leaves the check result alone");
        RefusedStartLeavesTheCheckResultAlone(normal);
        step("capture close then StartLive");
        CaptureCloseThenStartLive(normal);
        step("the sessions are closed while the wait holds");
        SessionsAreClosedWhileTheWaitHolds(normal);
        step("LiveSessionsClosed is stage one's judgment");
        LiveSessionsClosedIsStageOnesJudgment(normal);
        step("closed means no camera work is under way");
        ClosedMeansNoCameraWorkIsUnderWay(normal);
        step("back to automatic from the pipe");
        ReturnToAutomaticFromThePipe(normal);
        step("back to automatic while a hand check runs");
        ReturnToAutomaticWhileAHandCheckRuns(normal);
        // The estimate of the live C (#437): a condition with registration.live, and an entrance of this test.
        const auto live = MakeSettings("live", false, kRegion, true);
        step("no entrance, no estimate");
        EstimateNotConnected(live);
        step("estimate at the start and by the button");
        EstimateAtTheStartAndByTheButton(live);
        step("estimate when the condition changes");
        EstimateWhenTheConditionChanges(live);
        step("estimate pressed again while it runs");
        EstimatePressedAgainWhileItRuns(live);
        step("estimate waits while the frames are held");
        EstimateWaitsWhileTheFramesAreHeld(live);
        step("estimate replaces a hand position");
        EstimateReplacesAHandPosition(live);
        step("estimate during a pair capture");
        EstimateDuringAPairCapture(live);
        step("estimate continues after a stop");
        EstimateContinuesAfterAStop(live);
        step("a session of one camera keeps the position and the estimate");
        OneCameraSessionKeepsThePosition(live);
        step("the estimate button of the hand header");
        EstimateButtonOfTheHandHeader(live);
        RemoveAll(live);
        step("the ending waits for the lanes");
        EndingWaitsForTheLanes(normal);
        step("step ledger");
        StepLedger(normal);
        step("lane waits for its check");
        LaneWaitsForItsCheck(normal);
        step("frames in stage 2");
        FramesInStageTwo(normal);
        step("one camera stops");
        OneCameraStops(normal);
        step("the band of the joined picture");
        OverlapOfThePicture(normal);
        step("a band that cannot be found keeps the video");
        OverlapFailureKeepsTheVideo(normal);
        step("position words from the profile");
        PositionWordsFromTheProfile(normal);
        step("the folder must be absolute");
        FolderMustBeAbsolute(normal);
        step("the period of C has a floor");
        CompositePeriodFloor(normal);
        step("the peer of the dispatcher");
        PeerOfTheDispatcher(normal);
        step("the Agent's own encoder");
        RealEncoder(normal);
        step("presses send nothing to a body");
        PressesSendNothingToABody(normal);
        // The capture that borrows the open sessions (#426).
        step("a hold lends the open sessions and closes them");
        StillHoldLendsAndCloses(normal);
        step("a lent session is not ended under its borrower");
        StillLoanIsNotEndedUnderItsBorrower(normal);
        step("a hold gives up on a worker that does not park");
        StillHoldGivesUpOnAWorker(normal);
        step("a hold finds Live View off");
        StillHoldFindsLiveViewOff(normal);
        step("a hold is withdrawn or aborted");
        StillHoldIsWithdrawnOrAborted(normal);
        step("Live ends by itself during a hold");
        LiveEndsByItselfDuringTheHold(normal);
        step("no hold without the hand-over word");
        NoHoldWithoutTheHandOverWord(normal);
        step("level");
        LevelMarks();
        LevelRows(normal);
        LogLines();
        std::error_code ignored;
        for (const auto& folder : {normal, rotated}) fs::remove_all(folder, ignored);
    } catch (const std::exception& e) {
        ++failures;
        std::cerr << "unexpected exception: " << e.what() << '\n';
    }
    Expect(!world.check_hold_expired, "no held check waited for its limit");
    Expect(!world.encoder_hold_expired, "no held encoder waited for its limit");
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
