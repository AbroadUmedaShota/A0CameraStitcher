// The stage 2 Camera Agent says what the development preview says: the same picture of the same frames, the same position after the same presses,
// the same sentences. The Agent is driven through the real stage 2 dispatcher and session (tests/agent_stage2_harness.hpp, no camera, no pipe, no
// window); the other side of every comparison is the development preview's own code, or the text it is specified to say:
//  - the composite C: the BGRA pixels and the size of the Agent's picture are the ones of the preview's functions on the same frames, for both mount
//    orientations and for the nominal S and a made-up S; the pictures differ between the two S, so the test sees S; and after hand steps the picture
//    is the drawing of the plan that the window baked for the same position, and of the plan the picture carries, never of the condition's;
//  - the position P: the preview's hand code as it was before it moved into the lane (live_hand_lane_reference.hpp) on a runtime made the way the
//    window makes it is pressed with the same presses; the nine numbers of P, its source, its serial, the amounts entered and the sentences are the
//    same after every press, up to the edge of the range;
//  - what a capture is given: the P that was drawn, bit for bit, with the serial of the picture; not a P that was not drawn; frozen until it ends;
//  - a condition that puts CAM-B at the left: the window's path (WindowDrawingOf) and the Agent's give the same arrangement, picture, P after a
//    step and P given to the capture; a mount file that says another orientation than the condition does not stop the window (#464 M-12);
//  - a condition that turns the cameras by counts that one mount orientation cannot say (both a quarter, both 270 degrees, a quarter and 270
//    degrees, no turn and a half turn; each with CAM-A and with CAM-B at the left): the same, and the window, whose mount file says normal and
//    cannot say such counts, writes its one line that the file differs and does not stop;
//  - the size and the overlap that a pair capture is given with the picture: the window's merge loop makes them in one function (TakeLivePairPass)
//    that this program calls, and for each of the twelve placements the values are the ones the Agent's capture takes from the plan it froze
//    (the stored size of the frames and 30% of its width), which for no turn and a half turn are the values the window always gave;
//  - the level rows, the band's rows and the step sizes, byte for byte, from the functions or the sentences of the design;
//  - a new session: another condition puts P back to the condition's with the serial one higher and drops the hand's amounts; the same condition keeps
//    P and its serial; a press made on a picture from before the change is refused with the preview's sentence and moves nothing;
//  - S that is the build's own or a made-up one does not take the "unconfirmed" row off the band;
//  - the table of the step presses is long past 1,024 and the Agent still stops and closes; a condition that cannot be read says a fixed sentence and
//    nothing of the folder or of an exception; the settings folder and the files are the preview's names;
//  - a press sends nothing to a body, the stage 1 Agent refuses every stage 2 request and the stage 2 Agent every stage 1 request, and neither starts
//    Live for the other.
// Argument 1 is the repository root, argument 2 the shared rig profile v2 fixture folder.
#include "agent_stage2_harness.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_response_reader.hpp"
#include "a0/phase0/experimental/wpd_window_rig_read.hpp"
#include "live_hand_lane_reference.hpp"
#include "rig_turn_cases.hpp"

#include <map>
#include <set>

namespace render = a0::m2::render;

namespace {
// ---------------------------------------------------------------------------------------------------------------------
// The window's side: a runtime made as the window makes it (PrepareLiveRuntime), the window's own hand code of before it moved into the lane, and a
// deterministic bake and draw (RunPass; the picture on the screen is the plan the runtime has in force).
// ---------------------------------------------------------------------------------------------------------------------
struct WindowSide {
    reference::Screen screen;
    reference::OldWindowHand hand{screen};
    LiveCoverGate gate;
    LivePlacementMachine carry;
    std::optional<m2::LoadedFixedCompositeConditionV3> loaded;
    LiveFrameSource no_frames{[] { return false; }, nullptr};
    LiveEstimator never{[](const LiveJob&, const render::BgrImage&, const render::BgrImage&) { return LiveEstimateOutcome{}; }};
    std::vector<std::string> runtime_lines;

    ~WindowSide() {
        screen.stopping = true;
        (void)hand.DrainLiveHand();
    }
    // How the window draws C for the session (WindowDrawingOf, as its PrepareLiveRuntime and MergeLoop take it), and the picture its merge loop
    // drew of the frames of the world at the start (DrawLiveComposite of its own choice).
    WindowDrawing drawing;
    LiveFramePixels first_picture;
    // The pass of the window's merge loop over the frames of the world at the start (TakeLivePairPass): the reduced pair, the choice and the
    // size and overlap that its pair capture is given (WindowGivesThePairCaptureTheAgentsGeometry).
    LivePairPass pass;
    // The S that the window's choice is given (null: the build's own, as the window gives none).
    const LiveViewMaps* maps{nullptr};

    // The start of a Live session of the window: what waited is dropped, the machine is carried over, a runtime is made for the condition that is
    // read again, and the plan of C is published and baked. The mount orientation, the counts and the placement given to the runtime and to the
    // choice are the window's drawing (#464 M-12): the condition's, read with the Agent's reader (ReadWindowRig); with today's placement and a
    // mount file that agrees they are the mount orientation, its counts and camera A at the left, as the window has always given them.
    void BeginSession(const fs::path& folder, const LiveViewMaps* given_maps = nullptr) {
        maps = given_maps;
        const unsigned dropped = hand.DrainLiveHand();
        hand.SetLiveNotice(dropped ? LiveHandQueueLostText(dropped) : std::string());
        if (screen.runtime) carry = screen.runtime->PlacementMachine();
        screen.runtime.reset();
        const auto source = LoadFixedPreviewSource(AgentConditionFile(folder), kHash);
        Expect(source.loaded_v3.has_value(), "the window side reads a condition v3");
        if (!source.loaded_v3) return;
        loaded = *source.loaded_v3;
        m2::MountOrientation mount = m2::MountOrientation::normal;
        if (const auto read = LoadMountOrientationSettings(folder / kMountOrientationSettingsName)) mount = *read;
        const std::optional<WindowRigRead> window_rig = ReadWindowRig(folder, kHash, {});
        drawing = WindowDrawingOf(source, window_rig, mount);
        LiveRegistrationRuntime::Config config;
        config.base_pose = loaded->condition.base_pose;
        config.live_enabled = loaded->condition.registration.live.has_value();
        config.mount = drawing.mount;
        config.turns = drawing.arrangement.turns;
        config.rig_placement = drawing.arrangement.placement;
        config.condition_sha256 = loaded->file_sha256;
        config.placement = carry;
        config.hand_check = MakeLiveHandChecker(*loaded, gate);
        config.log = [this](const std::string& line) { runtime_lines.push_back(line); };
        screen.runtime = std::make_shared<LiveRegistrationRuntime>(config, loaded->profile.parameters);
        LiveFramePixels a{kFrameWidth, kFrameHeight, {}}, b{kFrameWidth, kFrameHeight, {}};
        {
            std::lock_guard lock(world.mutex);
            a.bytes.assign(world.a.bytes.begin(), world.a.bytes.end());
            b.bytes.assign(world.b.bytes.begin(), world.b.bytes.end());
        }
        // The merge loop's call (TakeLivePairPass, the one function that the window calls): the frames in registered order put in the slots of the
        // arrangement, the stored size of the reduced frames, the placement, and the geometry that a pair capture is given with the picture.
        LiveCompositeChoice selection;
        pass = TakeLivePairPass(selection, source, drawing.arrangement, a, b, maps);
        const auto& reduced = pass.reduced;
        Expect(pass.chosen_now && selection.choice.has_value(), "the window side chooses");
        if (!selection.choice) return;
        const auto& choice = *selection.choice;
        Expect(choice.mode == PreviewCMode::fixed_composite && choice.plan.live, "the window side draws C");
        if (choice.mode != PreviewCMode::fixed_composite) return;
        const auto frame = DrawLiveComposite(choice, reduced.a, reduced.b);
        first_picture = frame.outcome == LiveCompositeOutcome::drawn ? frame.pixels : LiveFramePixels{};
        screen.runtime->PublishBase(choice.plan);
        base_plan = std::make_shared<const FixedPreviewPlan>(choice.plan);
        Bake();
        Draw();
    }
    // The picture that the window's drawing function makes of the frames of the world with a given plan, the frames in the slots of the window's
    // arrangement (with camera A at the left and no turn it is PictureOfPlan(plan, normal)).
    LiveFramePixels PictureOf(const FixedPreviewPlan& plan) const {
        LiveFramePixels a{kFrameWidth, kFrameHeight, {}}, b{kFrameWidth, kFrameHeight, {}};
        {
            std::lock_guard lock(world.mutex);
            a.bytes.assign(world.a.bytes.begin(), world.a.bytes.end());
            b.bytes.assign(world.b.bytes.begin(), world.b.bytes.end());
        }
        const auto reduced = ReduceLivePairInSlots(a, b, drawing.arrangement);
        FixedPreviewChoice choice;
        choice.mode = PreviewCMode::fixed_composite;
        choice.plan = plan;
        const auto frame = DrawLiveComposite(choice, reduced.a, reduced.b);
        return frame.outcome == LiveCompositeOutcome::drawn ? frame.pixels : LiveFramePixels{};
    }
    std::shared_ptr<const FixedPreviewPlan> base_plan;
    void Bake() { (void)screen.runtime->RunPass(no_frames, never); }
    void Draw() {
        const auto current = screen.runtime->CurrentPlan();
        screen.drawn = current ? current : base_plan;
    }
    LivePlacementView View() const { return screen.runtime->Status().placement; }
    void Press(LiveHandButton button, bool fine) {
        hand.hand_fine = fine;
        hand.PressLiveHand(button);
    }
    // Rounds of: the result of the check is taken, the worker bakes, the screen draws; until nothing waits and the screen is drawn with P.
    bool Settle() {
        for (int round = 0; round < 6000; ++round) {
            hand.AdvanceLiveHand();
            Bake();
            Draw();
            hand.AdvanceLiveHand();
            const auto status = screen.runtime->Status();
            if (!hand.LiveHandBusy() && !hand.hand_queued_presses && !hand.hand_run_waits && !status.placement.hand_wanted &&
                screen.runtime->DrawnWithPlacement(screen.drawn) && !hand.hand_undrawn) {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    }
};

// What the two sides are compared by: P as the log writes it (nine numbers at 17 digits), P's bits, where it came from, its serial, the amounts
// entered, and the sentence of the last press.
struct Placed {
    std::string fields;
    m2::RegisteredMapping mapping;
    LivePlacementSource source{};
    std::uint64_t serial{};
    std::optional<m2::HandCounts> entered;
    std::string notice;
};
Placed OfAgent(Agent& agent) {
    Placed placed;
    const auto runtime = agent.session.PositionRuntime();
    Expect(runtime != nullptr, "the Agent has a position runtime");
    if (!runtime) return placed;
    const auto view = runtime->Status().placement;
    placed.fields = LivePlacementFields(view.mapping);
    placed.mapping = view.mapping;
    placed.source = view.source;
    placed.serial = view.serial;
    placed.entered = view.hand_entered;
    placed.notice = HandNotice(State(agent));
    if (placed.notice == "<none>") placed.notice.clear();
    return placed;
}
Placed OfWindow(WindowSide& window) {
    Placed placed;
    const auto view = window.View();
    placed.fields = LivePlacementFields(view.mapping);
    placed.mapping = view.mapping;
    placed.source = view.source;
    placed.serial = view.serial;
    placed.entered = view.hand_entered;
    placed.notice = window.hand.live_notice;
    return placed;
}
void SameP(const std::string& where, const Placed& agent, const Placed& window, bool with_serial = true) {
    Expect(agent.fields == window.fields, where + ": the nine numbers of P: " + agent.fields + " | " + window.fields);
    Expect(SameMappingBits(agent.mapping, window.mapping), where + ": P bit for bit");
    Expect(agent.source == window.source, where + ": the source of P");
    if (with_serial) Expect(agent.serial == window.serial, where + ": the serial of P: " + std::to_string(agent.serial) + " | " + std::to_string(window.serial));
    Expect(agent.entered == window.entered, where + ": the amounts entered");
}
void SameNotice(const std::string& where, const Placed& agent, const Placed& window) {
    Expect(agent.notice == window.notice, where + ": the sentence of the press: [" + agent.notice + "] | [" + window.notice + "]");
}
// The picture on the Agent (its pixels) against the shared drawing function given the plan that the window baked for the same P, and against the
// drawing of the plan that the picture itself carries: the contents of a picture and the plan it is labelled with are the same one. The frames are
// in the slots of the window's arrangement (WindowSide::PictureOf), as both sides give them.
void SamePicture(const std::string& where, Agent& agent, WindowSide& window, std::string* sha_out = nullptr) {
    const auto picture = agent.session.LastPicture();
    Expect(picture.has_value() && picture->plan != nullptr && window.screen.drawn != nullptr, where + ": a picture and a plan on both sides");
    if (!picture || !picture->plan || !window.screen.drawn) return;
    const auto from_window = window.PictureOf(*window.screen.drawn);
    const auto from_own_plan = window.PictureOf(*picture->plan);
    Expect(!from_window.bytes.empty() && picture->pixels.bytes == from_window.bytes, where + ": the picture is the window's plan drawn from the same frames");
    Expect(!from_own_plan.bytes.empty() && picture->pixels.bytes == from_own_plan.bytes, where + ": the picture is the drawing of the plan it carries");
    if (sha_out) *sha_out = PixelsSha(picture->pixels);
}
std::string FolderCopy(const fs::path& folder, const std::string& name) {
    const auto root = NewFolder(name);
    CopyFolder(folder, root);
    return root.string();
}

// ---------------------------------------------------------------------------------------------------------------------
// The composite C: the pixels, the size.
// ---------------------------------------------------------------------------------------------------------------------
void CheckCompositeSeam(Agent& agent, std::uint32_t reference_column, const FixedPreviewPlan& plan) {
    const auto answer = agent.session.CompositeFrame();
    const auto* frame = std::get_if<WpdAgentV2CompositeFramePayload>(&answer);
    CHECK(frame != nullptr);
    if (!frame) return;
    CHECK(frame->seam_column == plan.view.seam_column && frame->seam_column == reference_column);
    const auto packet = BuildWpdAgentV3CompositeFrameResponse("wd-0007", frame->frame_number, frame->placement_serial,
        frame->width, frame->height, frame->seam_column, frame->jpeg);
    const auto parsed = ParseWpdAgentV3Response(packet, WpdAgentV3ResponseExpectation::ForCompositeFrame("wd-0007"));
    const auto* received = std::get_if<WpdAgentV2CompositeFramePayload>(&parsed.response.payload);
    CHECK(parsed.ok && received && received->seam_column == reference_column && received->jpeg == frame->jpeg);
}

void CompositePixelsAgree(const fs::path& normal, const fs::path& rotated) {
    const LiveViewMaps synthetic = synthetic_live_view_maps::SyntheticD810Maps(kFrameWidth, kFrameHeight);
    std::map<std::string, std::string> shas;   // what each of the four scenes drew
    for (const bool turned : {false, true}) {
        for (const bool given : {false, true}) {
            const auto& root = turned ? rotated : normal;
            const auto mount = turned ? m2::MountOrientation::rotated_180 : m2::MountOrientation::normal;
            const std::string label = std::string(turned ? "rotated" : "normal") + (given ? " with a made-up S" : " with the nominal S");
            Agent agent(Boundaries(root, given ? std::optional<LiveViewMaps>(synthetic) : std::nullopt));
            const auto picture = StartAndDraw(agent);
            Expect(picture.has_value(), "a picture: " + label);
            if (!picture) continue;
            const auto last = agent.session.LastPicture();
            Expect(last.has_value(), "the lane keeps its picture: " + label);
            if (!last) continue;
            // The window's functions on the same two frames.
            const auto preview = ReferenceFrame(root, mount, given ? &synthetic : nullptr);
            const auto& reference = preview.pixels;
            CHECK(preview.outcome == LiveCompositeOutcome::drawn && last->plan != nullptr);
            if (last->plan) CheckCompositeSeam(agent, preview.seam_column, *last->plan);
            Expect(!reference.bytes.empty(), "the preview draws C: " + label);
            Expect(last->pixels.bytes == reference.bytes, "the BGRA bytes of C are the preview's: " + label);
            Expect(PixelsSha(last->pixels) == PixelsSha(reference), "the SHA-256 of C's pixels is the preview's: " + label);
            Expect(last->pixels.width == reference.width && last->pixels.height == reference.height, "C's size is the preview's: " + label);
            // The JPEG's size is C's size, and the JPEG is the one made of exactly these pixels (the encoder is handed C, nothing else).
            Expect(picture->width == reference.width && picture->height == reference.height, "the picture on the pipe has C's size: " + label);
            Expect(ShaOfFakeJpeg(picture->jpeg) == PixelsSha(reference), "the JPEG on the pipe was made of the preview's pixels: " + label);
            // The picture is not empty: it holds more than one value.
            std::set<unsigned> values;
            for (std::size_t index = 0; index < reference.bytes.size(); index += 1) values.insert(reference.bytes[index]);
            Expect(values.size() > 8, "C is not a flat picture: " + label);
            shas[label] = PixelsSha(reference);
            // S and "unconfirmed" are two things: a made-up S does not take the first row off the band.
            const auto state = State(agent);
            Expect(!state.composite.rows.empty() && state.composite.rows[0].kind == "unconfirmed" && state.composite.rows[0].text == AgentUnconfirmedRowText(),
                "the first row is the unconfirmed row: " + label);
        }
    }
    // The test sees S: the picture with the made-up S is not the picture with the nominal one, in both orientations.
    for (const char* mount : {"normal", "rotated"}) {
        const auto made_up = shas.find(std::string(mount) + " with a made-up S"), nominal = shas.find(std::string(mount) + " with the nominal S");
        Expect(made_up != shas.end() && nominal != shas.end() && made_up->second != nominal->second, std::string("the made-up S draws another picture than the nominal S: ") + mount);
    }
    // Written out for the report: whether the two orientations draw different pictures from these frames.
    std::cerr << "  normal and rotated pictures with the nominal S are " << (shas["normal with the nominal S"] == shas["rotated with the nominal S"] ? "the same" : "different") << std::endl;
}

// #464 H-2: the development window's merge loop draws C with the same functions and the same arguments as the Agent's lane. The window reads the
// condition and its mount orientation as its main does (the condition file by the preview's reader, the mount orientation file of the folder), holds
// the two frames in registered order (CAM-A, CAM-B), and calls ReduceLivePairInSlots and LiveCompositeChoice::Refresh with its arrangement
// (WindowDrawingOf: the placement and the counts of the condition that the Agent's reader drew, #464 M-12) and the stored size of the reduced frames. For both
// mount orientations and both S, its arrangement is the Agent's (the placement of the Agent's rig, the Agent's counts), the mount orientation it gives
// the runtime and the capture is the Agent's, nothing differs from the mount file, and its picture is the Agent's picture of the same frames, byte for
// byte. A condition that puts CAM-B at the left is held in WindowAndAgentAgreeWithCamBAtTheLeft below, and conditions that turn both cameras a
// quarter in WindowAndAgentAgreeWithQuarterTurns.
void WindowArrangementAgreesWithTheAgent(const fs::path& normal, const fs::path& rotated) {
    const LiveViewMaps synthetic = synthetic_live_view_maps::SyntheticD810Maps(kFrameWidth, kFrameHeight);
    for (const bool turned : {false, true}) {
        for (const bool given : {false, true}) {
            const auto& root = turned ? rotated : normal;
            const std::string label = std::string(turned ? "rotated" : "normal") + (given ? " with a made-up S" : " with the nominal S");
            const LiveViewMaps* maps = given ? &synthetic : nullptr;
            Agent agent(Boundaries(root, given ? std::optional<LiveViewMaps>(synthetic) : std::nullopt));
            const auto picture = StartAndDraw(agent);
            Expect(picture.has_value(), "a picture: " + label);
            if (!picture) continue;
            const auto last = agent.session.LastPicture();
            Expect(last.has_value(), "the lane keeps its picture: " + label);
            if (!last) continue;
            // The window's reading of the folder.
            const auto source = LoadFixedPreviewSource(AgentConditionFile(root), kHash);
            m2::MountOrientation mount = m2::MountOrientation::normal;
            if (const auto read = LoadMountOrientationSettings(root / kMountOrientationSettingsName)) mount = *read;
            Expect(mount == (turned ? m2::MountOrientation::rotated_180 : m2::MountOrientation::normal), "the window's mount orientation: " + label);
            // The window's reading of the placement (ReadWindowRig, as its ReadWindowPlacement calls it) and its drawing.
            const std::optional<WindowRigRead> window_rig = ReadWindowRig(root, kHash, {});
            const auto drawing = WindowDrawingOf(source, window_rig, mount);
            const auto& arrangement = drawing.arrangement;
            // The Agent's arrangement of the same condition: the placement of its rig and its counts.
            const auto condition = ReadAgentCondition(root, kHash);
            Expect(condition.Read() && arrangement.placement == condition.rig.placement && arrangement.turns == condition.turns,
                "the window's arrangement is the Agent's placement and counts: " + label);
            Expect(drawing.from_condition && !drawing.mount_differs && drawing.mount == condition.mount && drawing.mount == mount,
                "the window draws with the condition, its mount orientation agrees and is the one it always gave: " + label);
            Expect(arrangement.turns == m2::SideTurnsOfMount(mount), "the counts are the mount orientation's, as the window always turned: " + label);
            Expect(LiveCompositeArrangementOf(condition.source, condition.turns).placement == arrangement.placement,
                "the Agent's condition gives the same placement: " + label);
            // The merge loop's calls on the frames of the world, in registered order.
            LiveFramePixels camera_a{kFrameWidth, kFrameHeight, {}}, camera_b{kFrameWidth, kFrameHeight, {}};
            {
                std::lock_guard lock(world.mutex);
                camera_a.bytes.assign(world.a.bytes.begin(), world.a.bytes.end());
                camera_b.bytes.assign(world.b.bytes.begin(), world.b.bytes.end());
            }
            LiveCompositeChoice selection;
            const auto pass = TakeLivePairPass(selection, source, arrangement, camera_a, camera_b, maps);
            const auto& reduced = pass.reduced;
            Expect(pass.chosen_now && selection.choice.has_value(), "the window chooses: " + label);
            if (!selection.choice) continue;
            Expect(selection.choice->mode == PreviewCMode::fixed_composite, "the window draws with the condition: " + label);
            const auto window_frame = DrawLiveComposite(*selection.choice, reduced.a, reduced.b);
            Expect(window_frame.outcome == LiveCompositeOutcome::drawn && window_frame.pixels.bytes == last->pixels.bytes &&
                window_frame.pixels.width == last->pixels.width && window_frame.pixels.height == last->pixels.height,
                "the window's picture is the Agent's, byte for byte: " + label);
            // And the window's calls of before (ReferenceFrame: ReduceLivePair and the choice with one MountOrientation) give the same bytes.
            const auto before = ReferenceFrame(root, mount, maps);
            Expect(before.pixels.bytes == window_frame.pixels.bytes && before.seam_column == window_frame.seam_column,
                "the window's picture is the one it drew before: " + label);
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// #464 M-12, #304: a condition that puts CAM-B at the left, through the window's path and the Agent's.
// ---------------------------------------------------------------------------------------------------------------------
const m2::RigPlacement kCamBLeft = m2::SwapSides(m2::RigPlacement{});

// `text` with the one occurrence of `from` replaced; a token that is absent or there twice fails the test, so that no edit edits nothing.
std::string ReplacedOnce(std::string text, const std::string& from, const std::string& to) {
    const auto at = text.find(from);
    Expect(at != std::string::npos && text.find(from, at + 1) == std::string::npos, "a token of the shared profile is there once: " + from);
    if (at != std::string::npos) text.replace(at, from.size(), to);
    return text;
}

// The shared profile with the rig of two cameras side by side that look at the raster near their principal points (the camera at the left at
// X = 620 mm, the one at the right at X = 680 mm, both at Y = 240 mm; 10 pixels per mm; the fixture's lens), CAM-B at the left and CAM-A at the
// right, no turn: profile 2.1.0 with the camera order of that placement. The rig of agent_stage3_capture_tests.cpp (QuarterTurnRigProfile) for
// this placement. Every value is a value of this test.
std::string CamBLeftProfile(const std::string& base) {
    std::string text = base;
    text = pair_synthetic::detail::WithMatrix(text, 0, {10, 0, -3120.5, 0, 10, 55.5});   // CAM-A, at the right
    text = pair_synthetic::detail::WithMatrix(text, 1, {10, 0, -2520.5, 0, 10, 55.5});   // CAM-B, at the left
    text = ReplacedOnce(text, "\"schemaVersion\": \"2.0.0\"", "\"schemaVersion\": \"2.1.0\"");
    text = ReplacedOnce(text, "\"cameraOrder\": \"CAM-A-left-CAM-B-right\"", "\"cameraOrder\": \"CAM-B-left-CAM-A-right\"");
    return text;
}

// A settings folder whose condition (a record v4 with the placement) was calibrated with CAM-B at the left: the condition's own placement, so
// that the Agent and the window both read it from the condition, with no record of the placement and nothing made in memory. Written with the
// condition writer, as the calibration writes its revisions; the Agent reads conditions and writes none.
fs::path MakeCamBLeftSettings(const std::string& name) {
    const auto root = NewFolder(name);
    const auto profile = CamBLeftProfile(ReadAll(profile_path));
    auto condition = pair_synthetic::SampleCondition(root, profile, m2::MountOrientation::normal, pair_synthetic::TallRaster());
    condition.placement = kCamBLeft;
    m2::ValidateFixedCompositeConditionV3(condition);
    const auto revisions = root / std::string(m2::kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    m2::WriteFixedCompositeConditionV3(revisions, condition);
    return root;
}

// The development window's path and the operator app's camera agent's path, for a condition that puts CAM-B at the left (#304 MEDIUM, #464
// M-12): the window reads the folder as its main does (the condition by the preview's reader, the placement by ReadWindowRig, its mount file:
// none, so normal) and draws through WindowDrawingOf, ReduceLivePairInSlots and LiveCompositeChoice::Refresh, with a runtime given the drawing's
// mount orientation, counts and placement (PrepareLiveRuntime). The Agent is the real stage 2 session. Both are given the S of the test.
//  - the arrangement is the Agent's (the condition's placement, CAM-B at the left, and its counts), and nothing differs from the mount file;
//  - the window's merge loop draws the Agent's picture of the same frames, byte for byte, and the plan of P is the same;
//  - after a hand step P is the same, bit for bit, in both, the picture is the drawing of P with CAM-B's frame at the left, and it moved;
//  - what a capture is given is the drawn P, the same in both (the grant), and the orientation the window gives the capture's geometry is the
//    condition's own, the one the composite of the photographs accepts (CheckRegisteredFrames).
// The composite of the photographs from that P (the JPEG) is not made here: this program may not link the still review (the allow-list of
// a0_m2_still_review). That a P given to the capture moves the JPEG by the same amount with CAM-B at the left is held by the scene with CAM-B
// at the left in agent_stage3_capture_agreement_tests.
void WindowAndAgentAgreeWithCamBAtTheLeft() {
    ClearLog();
    const LiveViewMaps synthetic = synthetic_live_view_maps::SyntheticD810Maps(kFrameWidth, kFrameHeight);
    const auto root = MakeCamBLeftSettings("cam-b-left");
    const auto condition = ReadAgentCondition(root, kHash);
    Expect(condition.Read() && condition.rig.placement == kCamBLeft && !condition.rig.provisional && condition.turns == m2::SideTurns{} &&
        condition.mount == m2::MountOrientation::normal, "the Agent reads the condition with CAM-B at the left as its own placement");
    if (!condition.Read()) {
        RemoveAll(root);
        return;
    }
    Agent agent(Boundaries(root, synthetic));
    WindowSide window;
    window.BeginSession(root, &synthetic);
    const auto lane = LiveCompositeArrangementOf(condition.source, condition.turns);
    Expect(window.drawing.from_condition && !window.drawing.mount_differs, "the window draws with the condition and its mount file does not differ");
    Expect(window.drawing.arrangement.placement == kCamBLeft && window.drawing.arrangement.placement == lane.placement &&
        window.drawing.arrangement.turns == lane.turns && window.drawing.mount == condition.mount, "the window's arrangement is the Agent's");
    CHECK(StartAndDraw(agent).has_value());
    const auto first = agent.session.LastPicture();
    Expect(first.has_value() && !window.first_picture.bytes.empty() && first->pixels.bytes == window.first_picture.bytes &&
        first->pixels.width == window.first_picture.width && first->pixels.height == window.first_picture.height,
        "the window's merge loop draws the Agent's picture with CAM-B at the left, byte for byte");
    SameP("CAM-B at the left, at the start", OfAgent(agent), OfWindow(window));
    std::string start_sha;
    SamePicture("CAM-B at the left, at the start", agent, window, &start_sha);
    // The frames are in the order of the placement: the picture is not the one of the frames with CAM-A at the left.
    if (first && first->plan) {
        LiveFramePixels camera_a{kFrameWidth, kFrameHeight, {}}, camera_b{kFrameWidth, kFrameHeight, {}};
        {
            std::lock_guard lock(world.mutex);
            camera_a.bytes.assign(world.a.bytes.begin(), world.a.bytes.end());
            camera_b.bytes.assign(world.b.bytes.begin(), world.b.bytes.end());
        }
        const auto registered_order = ReduceLivePair(camera_a, camera_b, m2::SideTurns{});
        FixedPreviewChoice choice;
        choice.mode = PreviewCMode::fixed_composite;
        choice.plan = *first->plan;
        const auto wrong_order = DrawLiveComposite(choice, registered_order.a, registered_order.b);
        Expect(wrong_order.pixels.bytes != first->pixels.bytes, "the picture is drawn with CAM-B's frame at the left");
    }
    // A hand step: the same P in both, and the picture of P.
    Expect(Step(agent, WpdAgentV2Direction::Right, 1) == "PressAccepted", "CAM-B at the left: the step is accepted");
    window.Press(LiveHandButton::right, false);
    Expect(SettledAt(agent, 2) && window.Settle(), "CAM-B at the left: both settle after the step");
    SameP("CAM-B at the left, after a step", OfAgent(agent), OfWindow(window));
    SameNotice("CAM-B at the left, after a step", OfAgent(agent), OfWindow(window));
    std::string step_sha;
    SamePicture("CAM-B at the left, after a step", agent, window, &step_sha);
    Expect(!step_sha.empty() && step_sha != start_sha, "CAM-B at the left: the picture moved with the step");
    // What a capture is given: the P that was drawn, the same in both.
    const auto runtime = agent.session.PositionRuntime();
    const auto drawn = agent.session.LastPicture();
    Expect(runtime != nullptr && drawn.has_value() && drawn->plan != nullptr && window.screen.runtime && window.screen.drawn,
        "CAM-B at the left: a runtime and a drawn plan on both sides");
    if (runtime && drawn && drawn->plan && window.screen.runtime && window.screen.drawn) {
        const auto agent_begin = runtime->BeginCapture(drawn->plan);
        const auto window_begin = window.screen.runtime->BeginCapture(window.screen.drawn);
        Expect(agent_begin.admission == LiveCaptureAdmission::accepted && agent_begin.grant && window_begin.admission == LiveCaptureAdmission::accepted &&
            window_begin.grant, "CAM-B at the left: the capture is admitted on both sides");
        if (agent_begin.grant && window_begin.grant) {
            Expect(SameMappingBits(agent_begin.grant->mapping, window_begin.grant->mapping) &&
                LivePlacementFields(agent_begin.grant->mapping) == LivePlacementFields(window_begin.grant->mapping),
                "CAM-B at the left: the capture is given the same P, bit for bit");
            Expect(agent_begin.grant->serial == 2 && window_begin.grant->serial == agent_begin.grant->serial &&
                agent_begin.grant->source == LivePlacementSource::manual && window_begin.grant->source == agent_begin.grant->source,
                "CAM-B at the left: the serial and the source of the P given");
            Expect(SameMappingBits(agent_begin.grant->mapping, drawn->plan->live->baked), "CAM-B at the left: the P given is the P drawn");
            const auto base = runtime->BasePlan();
            Expect(base && base->live && !SameMappingBits(agent_begin.grant->mapping, base->live->baked),
                "CAM-B at the left: the P given is the moved P, not the condition's");
        }
        runtime->EndCapture();
        window.screen.runtime->EndCapture();
    }
    // The orientation that the window gives the capture's geometry (RequestCapture: WindowDrawingNow().mount) is the condition's own: the
    // composite of the photographs refuses any other (CheckRegisteredFrames), and the Agent's capture takes the same one.
    Expect(window.drawing.mount == condition.source.loaded_v3->condition.orientation && window.drawing.mount == condition.mount,
        "CAM-B at the left: the capture's orientation is the condition's");
    StopAndWait(agent);
    RemoveAll(root);
}

// ---------------------------------------------------------------------------------------------------------------------
// #463, #464 M-12: a condition that turns both cameras a quarter, through the window's path and the Agent's.
// ---------------------------------------------------------------------------------------------------------------------
// The rig of CamBLeftProfile (and of agent_stage3_capture_tests.cpp, QuarterTurnRigProfile) by side in today's placement: the camera at the left
// at X = 620 mm, the one at the right at X = 680 mm, both at Y = 240 mm, 10 pixels per mm. Every value is a value of this test.
const std::array<render::Matrix3, 2> kQuarterTurnRigBySide{render::Matrix3{10, 0, -2520.5, 0, 10, 55.5, 0, 0, 1},
    render::Matrix3{10, 0, -3120.5, 0, 10, 55.5, 0, 0, 1}};

// The matrix of `body` in `placement`: the matrix of its side, turned about the principal point of the fixture's lens (no distortion) by the
// body's count, so that a camera turned a quarter still sees the whole raster.
render::Matrix3 QuarterTurnMatrixOf(const m2::RigPlacement& placement, m2::RigBody body) {
    const m2::RigSide side = m2::SideOf(placement, body);
    const render::CameraProjection upright(render::CameraIntrinsics{10000, 10000, 3679.5, 2455.5}, render::LensDistortion{0, 0, 0, 0, 0},
        kQuarterTurnRigBySide[m2::SlotOf(side)]);
    return m2::TurnCameraAboutPrincipalPoint(upright, m2::TurnsAt(placement, side)).document_to_image;
}

// The shared profile with the matrices of that rig in `placement` (profile 2.1.0 with the camera order of the placement when CAM-B is at the
// left).
std::string QuarterTurnProfile(const std::string& base, const m2::RigPlacement& placement) {
    std::string text = base;
    for (const auto body : {m2::RigBody::cam_a, m2::RigBody::cam_b}) {
        const auto m = QuarterTurnMatrixOf(placement, body);
        text = pair_synthetic::detail::WithMatrix(text, static_cast<int>(m2::RegisteredIndexOf(body)), {m[0], m[1], m[2], m[3], m[4], m[5]});
    }
    if (m2::BodyAt(placement, m2::RigSide::left) == m2::RigBody::cam_b) {
        text = ReplacedOnce(text, "\"schemaVersion\": \"2.0.0\"", "\"schemaVersion\": \"2.1.0\"");
        text = ReplacedOnce(text, "\"cameraOrder\": \"CAM-A-left-CAM-B-right\"", "\"cameraOrder\": \"CAM-B-left-CAM-A-right\"");
    }
    return text;
}

// The mount orientation file of the window, saying normal.
constexpr const char* kNormalMount = "{\"schema\":\"a0.wpd-mount-orientation.v1\",\"mountOrientation\":\"normal\"}";

// A settings folder whose condition (a record v4 with the placement) was calibrated in `placement`, a placement that one mount orientation
// cannot say: the condition's own placement, read by the Agent and the window from the condition, with no record of the placement and nothing
// made in memory. The mount orientation file of the folder says normal, as a window that was never told of the turn has it. Written with the
// condition writer, as the calibration writes its revisions; the Agent reads conditions and writes none.
fs::path MakeQuarterTurnSettings(const std::string& name, const m2::RigPlacement& placement) {
    Expect(!m2::IsMountOrientationPlacement(placement), name + ": the placement is one that a mount orientation cannot say");
    const auto root = NewFolder(name);
    const auto profile = QuarterTurnProfile(ReadAll(profile_path), placement);
    auto condition = pair_synthetic::SampleCondition(root, profile, m2::UniformMountOrientation(placement).value_or(m2::MountOrientation::normal),
        pair_synthetic::TallRaster());
    condition.placement = placement;
    m2::ValidateFixedCompositeConditionV3(condition);
    const auto revisions = root / std::string(m2::kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    m2::WriteFixedCompositeConditionV3(revisions, condition);
    WriteAll(root / kMountOrientationSettingsName, kNormalMount);
    return root;
}

// The development window's path and the operator app's camera agent's path, for a condition whose counts one mount orientation cannot say (#463;
// 90 and 270 degree conditions are drawn by the window since #464 M-12; the placements are the ones where the counts are not a uniform 0 or 180
// degrees, so that the mount file's normal differs from them and the condition's own orientation is normal): the window reads the folder as its
// main does (the condition by the preview's reader, the placement by ReadWindowRig, its mount file: normal) and draws through WindowDrawingOf,
// ReduceLivePairInSlots and LiveCompositeChoice::Refresh, with a runtime given the drawing's mount orientation, counts and placement
// (PrepareLiveRuntime). The Agent is the real stage 2 session. Both are given the S of the test. What is held is what
// WindowAndAgentAgreeWithCamBAtTheLeft holds:
//  - the arrangement is the Agent's (the condition's placement and its counts, whatever they are on each side);
//  - the window's merge loop draws the Agent's picture of the same frames, byte for byte, and the plan of P is the same;
//  - after a hand step P is the same, bit for bit, in both, the picture is the drawing of P with the frames turned, and it moved;
//  - what a capture is given is the drawn P, the same in both (the grant), and the orientation the window gives the capture's geometry is the
//    condition's own (normal, as the condition writes it for counts that one orientation cannot say);
// and, as the mount file says normal and no mount orientation can say a quarter, the window sets mount_differs, its one line
// (WindowMountDiffersLine) is `differs_line`, and it draws and admits the capture all the same.
// The JPEG is not made here either (the allow-list of a0_m2_still_review). That a P given to the capture moves the JPEG by the same amount with
// the cameras turned a quarter is not held by this program.
void WindowAndAgentAgreeWithQuarterTurns(const m2::RigPlacement& placement, const std::string& label, const std::string& differs_line) {
    ClearLog();
    const auto said = [&label](const std::string& what) { return label + ": " + what; };
    const LiveViewMaps synthetic = synthetic_live_view_maps::SyntheticD810Maps(kFrameWidth, kFrameHeight);
    const auto root = MakeQuarterTurnSettings("quarter-turn", placement);
    const auto condition = ReadAgentCondition(root, kHash);
    Expect(condition.Read() && condition.rig.placement == placement && !condition.rig.provisional && condition.turns == m2::SideTurnsOf(placement) &&
        condition.mount == m2::MountOrientation::normal, said("the Agent reads the condition with the cameras turned as its own placement"));
    if (!condition.Read()) {
        RemoveAll(root);
        return;
    }
    // The window's mount file says normal, and normal is not the counts of the condition.
    const auto file = LoadMountOrientationSettings(root / kMountOrientationSettingsName);
    Expect(file.has_value() && *file == m2::MountOrientation::normal, said("the window's mount orientation file says normal"));
    Expect(!(condition.turns == m2::SideTurnsOfMount(m2::MountOrientation::normal)), said("the counts of the condition are not the mount file's"));
    Agent agent(Boundaries(root, synthetic));
    WindowSide window;
    window.BeginSession(root, &synthetic);
    const auto lane = LiveCompositeArrangementOf(condition.source, condition.turns);
    Expect(window.drawing.from_condition, said("the window draws with the condition"));
    Expect(window.drawing.arrangement.placement == placement && window.drawing.arrangement.placement == lane.placement &&
        window.drawing.arrangement.turns == lane.turns && window.drawing.arrangement.turns == m2::SideTurnsOf(placement) &&
        window.drawing.mount == condition.mount, said("the window's arrangement is the Agent's"));
    // The mount file differs: the window says so in its one line, with the placement and the counts drawn, and nothing is refused for it.
    Expect(window.drawing.mount_differs, said("the window sees that its mount file differs from the condition"));
    const auto line = WindowMountDiffersLine(window.drawing, m2::MountOrientation::normal);
    Expect(line == differs_line, said("the window's line: " + line));
    CHECK(StartAndDraw(agent).has_value());
    const auto first = agent.session.LastPicture();
    Expect(first.has_value() && !window.first_picture.bytes.empty() && first->pixels.bytes == window.first_picture.bytes &&
        first->pixels.width == window.first_picture.width && first->pixels.height == window.first_picture.height,
        said("the window's merge loop draws the Agent's picture, byte for byte"));
    SameP(said("at the start"), OfAgent(agent), OfWindow(window));
    std::string start_sha;
    SamePicture(said("at the start"), agent, window, &start_sha);
    // The frames are turned by the counts of the placement: the picture is not the one of the frames upright in registered order.
    if (first && first->plan) {
        LiveFramePixels camera_a{kFrameWidth, kFrameHeight, {}}, camera_b{kFrameWidth, kFrameHeight, {}};
        {
            std::lock_guard lock(world.mutex);
            camera_a.bytes.assign(world.a.bytes.begin(), world.a.bytes.end());
            camera_b.bytes.assign(world.b.bytes.begin(), world.b.bytes.end());
        }
        const auto upright = ReduceLivePair(camera_a, camera_b, m2::SideTurns{});
        FixedPreviewChoice choice;
        choice.mode = PreviewCMode::fixed_composite;
        choice.plan = *first->plan;
        const auto not_turned = DrawLiveComposite(choice, upright.a, upright.b);
        Expect(not_turned.outcome != LiveCompositeOutcome::drawn || not_turned.pixels.bytes != first->pixels.bytes,
            said("the picture is drawn with the frames turned"));
    }
    // A hand step: the same P in both, and the picture of P.
    Expect(Step(agent, WpdAgentV2Direction::Right, 1) == "PressAccepted", said("the step is accepted"));
    window.Press(LiveHandButton::right, false);
    Expect(SettledAt(agent, 2) && window.Settle(), said("both settle after the step"));
    SameP(said("after a step"), OfAgent(agent), OfWindow(window));
    SameNotice(said("after a step"), OfAgent(agent), OfWindow(window));
    std::string step_sha;
    SamePicture(said("after a step"), agent, window, &step_sha);
    Expect(!step_sha.empty() && step_sha != start_sha, said("the picture moved with the step"));
    // What a capture is given: the P that was drawn, the same in both; the window admits the capture although its mount file differs.
    const auto runtime = agent.session.PositionRuntime();
    const auto drawn = agent.session.LastPicture();
    Expect(runtime != nullptr && drawn.has_value() && drawn->plan != nullptr && window.screen.runtime && window.screen.drawn,
        said("a runtime and a drawn plan on both sides"));
    if (runtime && drawn && drawn->plan && window.screen.runtime && window.screen.drawn) {
        const auto agent_begin = runtime->BeginCapture(drawn->plan);
        const auto window_begin = window.screen.runtime->BeginCapture(window.screen.drawn);
        Expect(agent_begin.admission == LiveCaptureAdmission::accepted && agent_begin.grant && window_begin.admission == LiveCaptureAdmission::accepted &&
            window_begin.grant, said("the capture is admitted on both sides"));
        if (agent_begin.grant && window_begin.grant) {
            Expect(SameMappingBits(agent_begin.grant->mapping, window_begin.grant->mapping) &&
                LivePlacementFields(agent_begin.grant->mapping) == LivePlacementFields(window_begin.grant->mapping),
                said("the capture is given the same P, bit for bit"));
            Expect(agent_begin.grant->serial == 2 && window_begin.grant->serial == agent_begin.grant->serial &&
                agent_begin.grant->source == LivePlacementSource::manual && window_begin.grant->source == agent_begin.grant->source,
                said("the serial and the source of the P given"));
            Expect(SameMappingBits(agent_begin.grant->mapping, drawn->plan->live->baked), said("the P given is the P drawn"));
            const auto base = runtime->BasePlan();
            Expect(base && base->live && !SameMappingBits(agent_begin.grant->mapping, base->live->baked),
                said("the P given is the moved P, not the condition's"));
        }
        runtime->EndCapture();
        window.screen.runtime->EndCapture();
    }
    // The orientation that the window gives the capture's geometry is the condition's own (normal here, which the mount file also says, so this
    // does not tell the two apart; the counts above do).
    Expect(window.drawing.mount == condition.source.loaded_v3->condition.orientation && window.drawing.mount == condition.mount,
        said("the capture's orientation is the condition's"));
    StopAndWait(agent);
    RemoveAll(root);
}

// ---------------------------------------------------------------------------------------------------------------------
// #304 MEDIUM (V1, V2): the size and the overlap that a pair capture is given with the picture of C.
// ---------------------------------------------------------------------------------------------------------------------
// The window's merge loop makes them with the choice of how C is drawn, in one function (TakeLivePairPass, live_composite_frame.hpp) that the
// window and this test both call. The Agent's capture takes them from the plan that it froze (CaptureSetupFromFrozenView in
// wpd_agent_product_still.hpp: the plan's view_width x view_height, and 30% of that width). With C drawn from a condition the two are the same
// values for every placement: the stored size of the reduced frames, whatever the counts of the cameras (a frame turned a quarter has its sides
// exchanged, so the size of the frame at the left is not that one), and, for the counts of today's placement (no turn or a half turn), the
// values that the window always gave (the size of the frame at the left, 30% of its width).
void WindowGivesThePairCaptureTheAgentsGeometry(const m2::RigPlacement& placement, const std::string& label) {
    ClearLog();
    const auto said = [&label](const std::string& what) { return label + ": " + what; };
    const LiveViewMaps synthetic = synthetic_live_view_maps::SyntheticD810Maps(kFrameWidth, kFrameHeight);
    const auto uniform = m2::UniformMountOrientation(placement);
    const bool mount_placement = m2::IsMountOrientationPlacement(placement) && uniform.has_value();
    const auto root = mount_placement ? MakeSettings("pair-geometry", *uniform == m2::MountOrientation::rotated_180, kRegion)
                                      : MakeQuarterTurnSettings("pair-geometry", placement);
    const auto condition = ReadAgentCondition(root, kHash);
    Expect(condition.Read() && condition.turns == m2::SideTurnsOf(placement), said("the Agent reads the condition of the placement"));
    if (!condition.Read()) {
        RemoveAll(root);
        return;
    }
    Agent agent(Boundaries(root, synthetic));
    WindowSide window;
    window.BeginSession(root, &synthetic);
    const auto picture = StartAndDraw(agent);
    Expect(picture.has_value(), said("the Agent draws a picture"));
    if (picture) {
        Expect(PumpUntil(agent, [&] { return agent.session.CanFreezeStillView(); }, 30000), said("the Agent can freeze the view of its picture"));
        auto frozen = agent.session.FreezeStillView(picture->placement_serial);
        Expect(frozen.has_value() && frozen->drawn != nullptr, said("the Agent freezes the plan that its picture was drawn with"));
        if (frozen && frozen->drawn) {
            const unsigned agent_width = frozen->drawn->view_width, agent_height = frozen->drawn->view_height;
            // What CaptureSetupFromFrozenView gives the capture from that plan (its line is pinned in TheWindowCallsThePass).
            const unsigned agent_overlap = agent_width * 30U / 100U;
            Expect(window.pass.mode == PreviewCMode::fixed_composite, said("the window draws with the condition"));
            Expect(window.pass.capture_width == agent_width && window.pass.capture_height == agent_height,
                said("the window's capture size is the Agent's: " + std::to_string(window.pass.capture_width) + "x" + std::to_string(window.pass.capture_height) +
                    " | " + std::to_string(agent_width) + "x" + std::to_string(agent_height)));
            Expect(window.pass.OverlapFor(0) == agent_overlap,
                said("the window's overlap is the Agent's: " + std::to_string(window.pass.OverlapFor(0)) + " | " + std::to_string(agent_overlap)));
            // The stored size, whatever the counts; the frame at the left is turned by its own count.
            Expect(agent_width == kFrameWidth && agent_height == kFrameHeight, said("the size is the stored size of the frames"));
            const bool left_quarter = placement.left.turns.Count() % 2 == 1;
            Expect(window.pass.reduced.a.width == (left_quarter ? kFrameHeight : kFrameWidth) && window.pass.reduced.a.height == (left_quarter ? kFrameWidth : kFrameHeight),
                said("the frame at the left is turned by its count"));
            if (!left_quarter) {
                // No turn or a half turn: the values that the window gave before (the size of the frame at the left, 30% of its width).
                Expect(window.pass.capture_width == window.pass.reduced.a.width && window.pass.capture_height == window.pass.reduced.a.height &&
                    window.pass.OverlapFor(0) == window.pass.reduced.a.width * 30 / 100, said("the values are the ones that the window always gave"));
            }
        }
        if (frozen && frozen->runtime) frozen->runtime->EndCapture();
    }
    StopAndWait(agent);
    RemoveAll(root);
}

// The sources: the window's merge loop makes the pass and the geometry with the shared function and with nothing else (so that a line of the
// window that goes back to the size of the frame at the left is found), and the Agent's capture takes the geometry in the form that
// WindowGivesThePairCaptureTheAgentsGeometry reads it in.
void TheWindowCallsThePass(const fs::path& root_of_repository) {
    const auto window = Source(root_of_repository, "src/phase0/experimental/wpd_dual_preview_ui.hpp");
    Expect(Count(window, "auto pass=TakeLivePairPass(selection,fixed_source,arrangement,a,b);") == 1, "the window takes the pass of the merge loop from the shared function");
    Expect(Count(window, "ReduceLivePairInSlots(") == 0 && Count(window, "selection.Refresh(") == 0 && Count(window, "ReduceLivePair(") == 0,
        "the window does not reduce the pair or choose by itself");
    Expect(Count(window, "merged.source_width=pass.capture_width;merged.source_height=pass.capture_height;") == 1 &&
        Count(window, "merged.overlap_pixels=pass.OverlapFor(merged.overlap_pixels);") == 1 && Count(window, "small_a.width*30/100") == 0,
        "the window gives the pair capture the size and the overlap of the pass");
    const auto product = Source(root_of_repository, "src/phase0/include/a0/phase0/experimental/wpd_agent_product_still.hpp");
    Expect(Count(product, "setup.geometry = {drawn->view_width, drawn->view_height, drawn->view_width * 30U / 100U,") == 1,
        "the Agent's capture takes the size and the overlap from the plan it froze");
}

// ---------------------------------------------------------------------------------------------------------------------
// P: the same presses, the window's code and the Agent.
// ---------------------------------------------------------------------------------------------------------------------
struct Press1 {
    WpdAgentV2Direction direction;
    LiveHandButton button;
    bool fine;
};
void PositionAgreesWithWindow(const fs::path& folder) {
    ClearLog();
    const auto root = FolderCopy(folder, "pos");
    Agent agent(Boundaries(root));
    WindowSide window;
    window.BeginSession(root);
    CHECK(StartAndDraw(agent).has_value());
    SameP("at the start", OfAgent(agent), OfWindow(window));
    std::string condition_picture;
    SamePicture("at the start", agent, window, &condition_picture);
    Expect(OfAgent(agent).source == LivePlacementSource::fixed_condition && OfAgent(agent).serial == 1, "P is the condition's, serial 1");
    // One press at a time, each against the picture that is on the screen: the numbers, the source, the serial, the amounts and the sentence.
    const std::vector<Press1> script{
        {WpdAgentV2Direction::Right, LiveHandButton::right, false},
        {WpdAgentV2Direction::Up, LiveHandButton::up, true},
        {WpdAgentV2Direction::RotateCw, LiveHandButton::turn_clockwise, false},
        {WpdAgentV2Direction::Down, LiveHandButton::down, true},
        {WpdAgentV2Direction::Left, LiveHandButton::left, true},
        {WpdAgentV2Direction::RotateCcw, LiveHandButton::turn_counter_clockwise, true},
    };
    int index = 0;
    for (const auto& item : script) {
        const std::string where = "press " + std::to_string(++index);
        const auto seen = static_cast<std::uint32_t>(OfAgent(agent).serial);
        Expect(Step(agent, item.direction, seen, item.fine ? WpdAgentV2StepSize::Fine : WpdAgentV2StepSize::Coarse) == "PressAccepted", where + ": accepted");
        window.Press(item.button, item.fine);
        Expect(SettledNow(agent).has_value(), where + ": the Agent settles");
        Expect(window.Settle(), where + ": the window settles");
        SameP(where, OfAgent(agent), OfWindow(window));
        SameNotice(where, OfAgent(agent), OfWindow(window));
        Expect(OfAgent(agent).source == LivePlacementSource::manual, where + ": P is a hand position");
        std::string sha;
        SamePicture(where, agent, window, &sha);
        // The comparison has an effect: the picture of the first position that was set by hand is not the picture of the condition's position.
        if (index == 1) Expect(sha != condition_picture, where + ": the picture moved with the first press (it is not the condition's picture)");
    }
    // Pressing on to one side, up to the edge of the range (or where the seam would leave the overlap): the same refusal at the same press, in the
    // same words, and a refused press moves nothing.
    std::string refusal;
    int pressed = 0;
    for (; pressed < 80; ++pressed) {
        const auto before = OfAgent(agent);
        const auto seen = static_cast<std::uint32_t>(before.serial);
        Expect(Step(agent, WpdAgentV2Direction::Right, seen) == "PressAccepted", "edge walk: accepted");
        window.Press(LiveHandButton::right, false);
        Expect(SettledNow(agent).has_value() && window.Settle(), "edge walk: both settle");
        const auto a = OfAgent(agent), w = OfWindow(window);
        SameP("edge walk " + std::to_string(pressed), a, w);
        SameNotice("edge walk " + std::to_string(pressed), a, w);
        SamePicture("edge walk " + std::to_string(pressed), agent, window);
        if (!a.notice.empty() && a.fields == before.fields) {
            refusal = a.notice;
            Expect(a.serial == before.serial, "a refused press does not change the serial");
            break;
        }
    }
    Expect(!refusal.empty(), "the edge of the range was reached and said");
    // A burst against one picture: the presses wait and are added up, in both. The serials are not compared (how a burst is cut into checks depends
    // on how fast the first check returns), the position is.
    const auto seen = static_cast<std::uint32_t>(OfAgent(agent).serial);
    for (int count = 0; count < 3; ++count) {
        Expect(Step(agent, WpdAgentV2Direction::Up, seen, WpdAgentV2StepSize::Fine) == "PressAccepted", "burst: accepted");
        window.Press(LiveHandButton::up, true);
    }
    Expect(SettledNow(agent).has_value() && window.Settle(), "the burst settles in both");
    SameP("after a burst", OfAgent(agent), OfWindow(window), false);
    SamePicture("after a burst", agent, window);
    // The window's log line of a session says the same condition and the first serial; the Agent logged its own, with a tag of eight digits.
    Expect(LogHas("C agent_condition result=read condition_tag="), "the Agent's condition line");
    StopAndWait(agent);
    RemoveAll(root);
}

// ---------------------------------------------------------------------------------------------------------------------
// What a capture is given.
// ---------------------------------------------------------------------------------------------------------------------
void CaptureIsGivenTheDrawnP(const fs::path& folder) {
    ClearLog();
    const auto root = FolderCopy(folder, "capture");
    Agent agent(Boundaries(root));
    CHECK(StartAndDraw(agent).has_value());
    const auto runtime = agent.session.PositionRuntime();
    CHECK(runtime != nullptr);
    if (!runtime) return;
    // Before any hand step: the condition's own position.
    {
        const auto picture = agent.session.LastPicture();
        CHECK(picture.has_value() && picture->plan != nullptr);
        if (picture && picture->plan) {
            const auto begin = runtime->BeginCapture(picture->plan);
            CHECK(begin.admission == LiveCaptureAdmission::accepted && begin.grant.has_value());
            if (begin.grant) {
                CHECK(begin.grant->source == LivePlacementSource::fixed_condition);
                CHECK(begin.grant->serial == picture->placement_serial && begin.grant->serial == State(agent).placement.serial);
                CHECK(SameMappingBits(begin.grant->mapping, picture->plan->live->baked));
                CHECK(SameMappingBits(begin.grant->mapping, runtime->Status().placement.mapping));
                CHECK(LivePlacementFields(begin.grant->mapping) == LivePlacementFields(runtime->Status().placement.mapping));
            }
            runtime->EndCapture();
        }
    }
    // After a hand step: the P that was drawn, with the serial of the picture on the pipe.
    CHECK(Step(agent, WpdAgentV2Direction::Right, 1) == "PressAccepted");
    CHECK(SettledAt(agent, 2));
    const auto drawn = agent.session.LastPicture();
    CHECK(drawn.has_value() && drawn->placement_serial == 2);
    if (!drawn || !drawn->plan) return;
    // A picture that was drawn with the condition's position is not the picture of P any more: the capture is not admitted with it.
    const auto old_plan = runtime->BasePlan();
    CHECK(old_plan != nullptr && !runtime->DrawnWithPlacement(old_plan));
    {
        const auto refused = runtime->BeginCapture(old_plan);
        CHECK(refused.admission == LiveCaptureAdmission::not_drawn && !refused.grant.has_value());
        CHECK(runtime->Status().placement.serial == 2 && !runtime->Status().placement.capturing);
    }
    const auto begin = runtime->BeginCapture(drawn->plan);
    CHECK(begin.admission == LiveCaptureAdmission::accepted && begin.grant.has_value());
    if (!begin.grant) return;
    CHECK(begin.grant->source == LivePlacementSource::manual);
    CHECK(begin.grant->serial == 2 && begin.grant->serial == drawn->placement_serial);
    CHECK(SameMappingBits(begin.grant->mapping, drawn->plan->live->baked));
    CHECK(begin.grant->hand_entered.has_value() && *begin.grant->hand_entered == LiveHandCountsOf(LiveHandButton::right, false));
    // The pixels of the picture are the shared drawing function's drawing of the plan the picture carries (the plan that P was baked into), and
    // not of the condition's plan that was in force before the step; and the JPEG on the pipe was made of exactly these pixels.
    const auto of_plan = PictureOfPlan(*drawn->plan, m2::MountOrientation::normal);
    CheckCompositeSeam(agent, drawn->seam_column, *drawn->plan);
    const auto of_old_plan = PictureOfPlan(*old_plan, m2::MountOrientation::normal);
    CHECK(!of_plan.bytes.empty() && !of_old_plan.bytes.empty());
    CHECK(PixelsSha(drawn->pixels) == PixelsSha(of_plan) && drawn->pixels.bytes == of_plan.bytes);
    CHECK(PixelsSha(drawn->pixels) != PixelsSha(of_old_plan));
    const auto on_the_pipe = CompositeFrame(agent);
    CHECK(on_the_pipe.has_value());
    if (on_the_pipe) CHECK(ShaOfFakeJpeg(on_the_pipe->jpeg) == PixelsSha(of_plan));
    // Frozen: a second request is refused and a press moves nothing; the sentence is the preview's.
    CHECK(runtime->BeginCapture(drawn->plan).admission == LiveCaptureAdmission::already_capturing);
    const auto before = LivePlacementFields(runtime->Status().placement.mapping);
    CHECK(Step(agent, WpdAgentV2Direction::Right, 2) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { return !agent.session.HandBusy(); }, 10000));
    LiveHandResult capturing;
    capturing.outcome = LiveHandOutcome::refused_capturing;
    CHECK(HandNotice(State(agent)) == LiveHandRefusalText(capturing));
    CHECK(runtime->Status().placement.serial == 2 && LivePlacementFields(runtime->Status().placement.mapping) == before);
    // The capture ends with no JPEG: P is free, unchanged, and a step moves it again.
    runtime->EndCapture();
    CHECK(!runtime->Status().placement.capturing && runtime->Status().placement.serial == 2 && LivePlacementFields(runtime->Status().placement.mapping) == before);
    CHECK(Step(agent, WpdAgentV2Direction::Right, 2) == "PressAccepted");
    CHECK(SettledAt(agent, 3));
    StopAndWait(agent);
    RemoveAll(root);
}

// ---------------------------------------------------------------------------------------------------------------------
// The level rows.
// ---------------------------------------------------------------------------------------------------------------------
bool HasAny(const std::string& text, std::initializer_list<const char*> parts) {
    for (const char* part : parts) if (text.find(part) != std::string::npos) return true;
    return false;
}
bool HasDigit(const std::string& text) {
    for (const char c : text) if (c >= '0' && c <= '9') return true;
    return false;
}
void LevelAgrees(const fs::path& folder) {
    // The two cameras: A near horizontal (roll 1.0, pitch -2.0), B with its lens down (no pitch) and a roll that must not be shown.
    {
        std::lock_guard lock(world.mutex);
        world.level_a = D810LevelSample{D810LevelAngleOf(65536U), D810LevelAngleOf(358U * 65536U), D810LevelAngleOf(0xffffffffU)};
        world.level_b = D810LevelSample{D810LevelAngleOf(5U * 65536U), D810LevelAngleOf(0xffffffffU), D810LevelAngleOf(0xffffffffU)};
    }
    Agent agent(Boundaries(folder));
    // The fixed sentence of "no value" is the design's, character for character.
    const std::string none = "本体の水準器: 値は出ていません（本体の値は、カメラが水平に近い時だけ出します）";
    CHECK(std::string(kLevelNoneText) == none);
    auto state = State(agent);
    Expect(state.level.size() == 2 && state.level[0].text == none && state.level[1].text == none, "before Live both rows say the fixed sentence");
    CHECK(StartAndDraw(agent).has_value());
    // The part's own answer for the same input: the history of the fake camera, the same time (the Agent reads its history at the time of the
    // state; the part is asked at that moment from the same history and the same newest sample).
    const bool shown = PumpUntil(agent, [&] {
        state = State(agent);
        return state.level.size() == 2 && state.level[0].mark == WpdAgentV2LevelMark::BodyUnverified;
    }, 10000);
    Expect(shown, "A's row reaches the mean of one second");
    if (shown) {
        const std::string first = "水準器: 左右 1.0° / 前後 -2.0°";
        Expect(state.level[0].text == first + kLevelTextSeparator + kLevelAverageNoteText, "A's row: " + state.level[0].text);
        Expect(std::string(WpdAgentV2LevelMarkName(state.level[0].mark)) == "bodyUnverified", "the mark of the pipe");
        // The part, asked directly with the same input, says the same words as the row of the state.
        AgentLevelInput input;
        input.newest = D810LevelSample{D810LevelAngleOf(65536U), D810LevelAngleOf(358U * 65536U), D810LevelAngleOf(0xffffffffU)};
        input.active = true;
        input.received = LevelClock::now();
        for (int index = 0; index < 60; ++index) input.history.Add(input.received - std::chrono::milliseconds(20 * (60 - index)), *input.newest);
        AgentLevelRow row;
        const auto& said = row.At(input, input.received);
        Expect(said.mark == LevelTextMark::body_unverified && said.text == state.level[0].text, "the part says the same words: " + said.text);
    }
    // The lens down: the one fixed sentence, with no digit, no arrow and no word of "parallel"; the mark is none.
    Expect(state.level[1].mark == WpdAgentV2LevelMark::None && state.level[1].text == none, "B's row is the fixed sentence");
    Expect(!HasDigit(state.level[1].text) && !HasAny(state.level[1].text, {"←", "→", "↑", "↓", "平行"}), "no number, no arrow and no word of parallel in B's row");
    // The position words come from the condition: A on the left, B on the right.
    Expect(state.level[0].position == "左側のカメラ" && state.level[1].position == "右側のカメラ", "the words of the place");
    // A stopped Live says the fixed sentence in both rows.
    StopAndWait(agent);
    state = State(agent);
    Expect(state.level[0].text == none && state.level[1].text == none && state.level[0].mark == WpdAgentV2LevelMark::None, "a stopped Live says the fixed sentence");
    // An invalid value of the near-horizontal camera is the same fixed sentence too (no digit).
    {
        std::lock_guard lock(world.mutex);
        world.level_a = D810LevelSample{D810LevelAngleOf(0xffffffffU), D810LevelAngleOf(0xffffffffU), D810LevelAngleOf(0xffffffffU)};
    }
    CHECK(StartAndDraw(agent).has_value());
    const bool fixed = PumpUntil(agent, [&] { state = State(agent); return state.level[0].text == none && state.level[1].text == none; }, 5000);
    Expect(fixed, "values that are not valid are the fixed sentence");
    StopAndWait(agent);
    std::lock_guard lock(world.mutex);
    world.level_a.reset();
    world.level_b.reset();
}

// ---------------------------------------------------------------------------------------------------------------------
// The band: the rows are the functions' output, in the design's order, and every one of them is a text the pipe may carry.
// ---------------------------------------------------------------------------------------------------------------------
bool CarriesNoPathOrLongHex(const std::string& text) {
    if (text.find('\\') != std::string::npos || text.find('/') != std::string::npos || text.find(':') == 0) return false;
    std::size_t run = 0;
    for (const char c : text) {
        run = std::isxdigit(static_cast<unsigned char>(c)) ? run + 1 : 0;
        if (run >= 16) return false;
    }
    return true;
}
void BandTexts(const fs::path& folder) {
    const auto independent = LoadFixedPreviewSource(AgentConditionFile(folder), kHash);
    CHECK(independent.loaded_v3.has_value());
    if (!independent.loaded_v3) return;
    const auto& condition = independent.loaded_v3->condition;
    const LiveViewMaps synthetic = synthetic_live_view_maps::SyntheticD810Maps(kFrameWidth, kFrameHeight);
    for (const bool given : {false, true}) {
        const std::string label = given ? "a made-up S" : "the nominal S";
        Agent agent(Boundaries(folder, given ? std::optional<LiveViewMaps>(synthetic) : std::nullopt));
        // Before Live: the unconfirmed row and the sentence of a stopped Live, nothing else.
        auto state = State(agent);
        Expect(state.composite.rows.size() == 2 && state.composite.rows[0].kind == "unconfirmed" && state.composite.rows[0].text == AgentUnconfirmedRowText() &&
            state.composite.rows[1].kind == "status" && state.composite.rows[1].text == kAgentCompositeLiveStoppedText, "rows before Live: " + label);
        CHECK(StartAndDraw(agent).has_value());
        state = State(agent);
        const auto runtime = agent.session.PositionRuntime();
        std::vector<std::string> kinds;
        for (const auto& row : state.composite.rows) kinds.push_back(row.kind);
        Expect(kinds == std::vector<std::string>({"unconfirmed", "position", "seamVideo", "seamStill", "viewMap"}), "the rows come in the designed order: " + label);
        Expect(RowText(state, "unconfirmed") == AgentUnconfirmedRowText(), "unconfirmed: " + label);
        if (runtime) Expect(RowText(state, "position") == AgentPositionRowText(runtime->Status().placement) && RowText(state, "position") == "位置: 校正の時のまま", "position: " + label);
        Expect(RowText(state, "seamVideo") == AgentSeamVideoRowText(), "seamVideo: " + label);
        Expect(RowText(state, "seamStill") == AgentSeamStillRowText(condition.seam_gate.limit_px, condition.raster.dpi), "seamStill from the condition: " + label);
        Expect(RowText(state, "viewMap") == AgentViewMapRowText(given), "viewMap: " + label);
        Expect(RowText(state, "viewMap").find(given ? "試験の値" : "名目の値") != std::string::npos, "viewMap says which S: " + label);
        // Every row is a text the pipe carries, alone and in the state of the pipe's own reader (which parsed it), without a path or a long run of
        // hexadecimal digits.
        for (const auto& row : state.composite.rows) {
            Expect(IsWpdAgentV2NonEmptyText(row.text) && CarriesNoPathOrLongHex(row.text), "a row that the pipe may carry: " + row.kind + ": " + label);
        }
        // After a press: the position row names the amounts in the preview's words, and the sentence of a stale press is the preview's.
        CHECK(Step(agent, WpdAgentV2Direction::Right, 1) == "PressAccepted");
        CHECK(SettledAt(agent, 2));
        state = State(agent);
        const auto view = agent.session.PositionRuntime()->Status().placement;
        Expect(RowText(state, "position") == AgentPositionRowText(view) &&
            RowText(state, "position") == "位置: 手で直した位置（" + LiveHandMovesText(LiveHandCountsOf(LiveHandButton::right, false)) + "。手で直す前の位置から）",
            "position after a step: " + label);
        CHECK(Step(agent, WpdAgentV2Direction::Right, 0) == "PressAccepted");
        Expect(HandNotice(State(agent)) == LiveHandSeenSerialStaleText(), "the stale sentence: " + label);
        // The three sizes of a step are said by the functions of the buttons.
        std::string raw;
        const auto hello = Hello(agent, &raw);
        Expect(hello.has_value() && hello->sizes.size() == 3 && hello->sizes[0].text == AgentStepSizeText(LiveHandStepSize::fine) &&
            hello->sizes[1].text == AgentStepSizeText(LiveHandStepSize::coarse) && hello->sizes[2].text == AgentStepSizeText(LiveHandStepSize::pixel) &&
            hello->sizes[0].text == "細かい（4 px・0.05°）" && hello->sizes[1].text == "粗い（12 px・0.20°）" && hello->sizes[2].text == "最小（1 px・0.05°）", "the sizes of a step: " + label);
        StopAndWait(agent);
        state = State(agent);
        Expect(RowText(state, "status") == kAgentCompositeLiveStoppedText, "a stopped Live: " + label);
    }
    // A condition that cannot be used: the row is the sentence of its code, and no row of a condition is there.
    const auto empty = NewFolder("band-empty");
    Agent agent(Boundaries(empty));
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { const auto s = State(agent); return s.cameras.size() == 2 && s.cameras[0].state == WpdAgentCameraState::Live; }, 10000));
    const auto state = State(agent);
    Expect(RowText(state, "status") == AgentConditionText(AgentConditionCode::absent) && Row(state, "seamStill") == nullptr && Row(state, "position") == nullptr &&
        Row(state, "viewMap") == nullptr, "an absent condition says its sentence");
    Expect(state.level[0].position == "1 台目のカメラ" && state.step_cameras.size() == 1 && state.step_cameras[0].text == "2 台目の映像", "the place is said without a side before a condition is read");
    StopAndWait(agent);
    RemoveAll(empty);
}

// ---------------------------------------------------------------------------------------------------------------------
// A new session: the same condition, another condition, and the serial of the picture a press was made on.
// ---------------------------------------------------------------------------------------------------------------------
void SessionsAndTheSerialOfThePicture(const fs::path& folder) {
    ClearLog();
    const auto root = FolderCopy(folder, "sessions");
    Agent agent(Boundaries(root));
    WindowSide window;
    window.BeginSession(root);
    CHECK(StartAndDraw(agent).has_value());
    CHECK(Step(agent, WpdAgentV2Direction::Right, 1) == "PressAccepted");
    window.Press(LiveHandButton::right, false);
    CHECK(SettledAt(agent, 2) && window.Settle());
    const auto before_stop = OfAgent(agent);
    SameP("before the stop", before_stop, OfWindow(window));
    // A sentence is on the band when the session ends (a press on an old picture). The window clears its sentence when a session begins; so must
    // the Agent, or the sentence of the session before stays under the next one.
    Expect(Step(agent, WpdAgentV2Direction::Right, 0) == "PressAccepted", "an old-picture press before the stop");
    Expect(PumpUntil(agent, [&] { return !agent.session.HandBusy(); }, 10000) && HandNotice(State(agent)) == LiveHandSeenSerialStaleText(), "a sentence is on the band before the stop");
    // The same condition: Live is stopped and started again. P, its source, its serial and the amounts go on, as they do in the window.
    StopAndWait(agent);
    window.BeginSession(root);
    CHECK(StartAndDraw(agent).has_value());
    CHECK(SettledNow(agent).has_value() && window.Settle());
    const auto resumed = OfAgent(agent);
    SameP("the same condition", resumed, OfWindow(window));
    Expect(resumed.source == LivePlacementSource::manual && resumed.serial == before_stop.serial && resumed.fields == before_stop.fields && resumed.entered == before_stop.entered,
        "the same condition keeps P, its serial and its amounts");
    Expect(resumed.notice.empty() && OfWindow(window).notice.empty(), "no sentence of the session before");
    // A press on the picture that was on the screen before the stop is not old: the change since was a hand step. It moves P in both.
    const auto old_serial = static_cast<std::uint32_t>(before_stop.serial);
    Expect(Step(agent, WpdAgentV2Direction::Up, old_serial, WpdAgentV2StepSize::Fine) == "PressAccepted", "a press on the picture before the stop");
    window.Press(LiveHandButton::up, true);
    Expect(SettledNow(agent).has_value() && window.Settle(), "both settle");
    SameP("after a press on the picture of the session before", OfAgent(agent), OfWindow(window));
    Expect(OfAgent(agent).serial == before_stop.serial + 1 && OfAgent(agent).notice.empty(), "the press moved P by one step");
    const auto last_hand_serial = static_cast<std::uint32_t>(OfAgent(agent).serial);
    // Another condition: P goes back to the condition's and the serial goes one up; the amounts of the hand are gone, and no sentence is left.
    Expect(Step(agent, WpdAgentV2Direction::Right, 0) == "PressAccepted", "an old-picture press before the second stop");
    Expect(PumpUntil(agent, [&] { return !agent.session.HandBusy(); }, 10000) && HandNotice(State(agent)) == LiveHandSeenSerialStaleText(), "a sentence is on the band before the second stop");
    StopAndWait(agent);
    const auto other = MakeSettings("sessions-other", false, kOtherRegion);
    RemoveAll(root);
    CopyFolder(other, root);
    window.BeginSession(root);
    CHECK(StartAndDraw(agent).has_value());
    CHECK(SettledNow(agent).has_value() && window.Settle());
    const auto changed = OfAgent(agent);
    SameP("another condition", changed, OfWindow(window));
    Expect(changed.source == LivePlacementSource::fixed_condition && changed.serial == last_hand_serial + 1 && !changed.entered.has_value(),
        "another condition puts P back to the condition's, one serial up, without the amounts");
    Expect(changed.notice.empty() && OfWindow(window).notice.empty(), "no sentence after another condition");
    Expect(RowText(State(agent), "position") == "位置: 校正の時のまま", "the band says the condition's position");
    // A press made on a picture from before the change (the serial it saw is older than the change that no hand step made) moves nothing and says
    // so in the preview's words; it is accepted on the pipe (a press that was sent is answered, not refused).
    const auto picture_before = last_hand_serial;
    Expect(Step(agent, WpdAgentV2Direction::Right, picture_before) == "PressAccepted", "the press on an old picture is accepted on the pipe");
    Expect(PumpUntil(agent, [&] { return !agent.session.HandBusy(); }, 10000), "the lane is quiet");
    const auto stale = OfAgent(agent);
    Expect(stale.fields == changed.fields && stale.serial == changed.serial && stale.entered == changed.entered && stale.source == changed.source, "nothing moved");
    Expect(stale.notice == LiveHandSeenSerialStaleText(), "the sentence of a press on an old picture: " + stale.notice);
    Expect(LogHas("refused=seen-serial-stale"), "the log says why");
    // A press on a serial that P has not reached: the same sentence, another code in the log, nothing moved.
    ClearLog();
    Expect(Step(agent, WpdAgentV2Direction::Right, static_cast<std::uint32_t>(changed.serial) + 50) == "PressAccepted", "the press on a picture that never was");
    Expect(OfAgent(agent).fields == changed.fields && OfAgent(agent).notice == LiveHandSeenSerialStaleText() && LogHas("refused=seen-serial-ahead"),
        "a serial P has not reached moves nothing and is told apart in the log");
    // A press on the picture that is on the screen now is taken, in both.
    Expect(Step(agent, WpdAgentV2Direction::Right, static_cast<std::uint32_t>(changed.serial)) == "PressAccepted", "a press on the picture now");
    window.Press(LiveHandButton::right, false);
    Expect(SettledNow(agent).has_value() && window.Settle(), "both settle again");
    SameP("a press on the picture now", OfAgent(agent), OfWindow(window));
    Expect(OfAgent(agent).serial == changed.serial + 1, "the press moved P");
    StopAndWait(agent);
    RemoveAll(other);
    RemoveAll(root);
}

// ---------------------------------------------------------------------------------------------------------------------
// The table of the step presses: far more than 1,024 of them, and the Agent still stops and closes.
// ---------------------------------------------------------------------------------------------------------------------
void StepPressesPastTheControlTable(const fs::path& folder) {
    ClearLog();
    const auto root = FolderCopy(folder, "long-run");
    Agent agent(Boundaries(root));
    CHECK(StartAndDraw(agent).has_value());
    const std::size_t count = kWpdAgentV2ControlLedgerCapacity + 300;
    const std::string first_id = NextPressId();
    int accepted = 0;
    for (std::size_t index = 0; index < count; ++index) {
        // Left and right alternate: the sum of the presses that wait stays in the range, and they are all taken in.
        const auto serial = static_cast<std::uint32_t>(agent.session.PositionRuntime()->Status().placement.serial);
        const auto answer = Press(agent, WpdAgentV2Press::StepPosition, "CAM-B", index % 2 == 0 ? WpdAgentV2Direction::Right : WpdAgentV2Direction::Left,
            WpdAgentV2StepSize::Fine, serial, index == 0 ? first_id : std::string());
        if (answer == "PressAccepted") ++accepted;
    }
    Expect(accepted == static_cast<int>(count), "all the step presses were taken: " + std::to_string(accepted));
    // The first of them is still remembered: sending its id again is refused, so a step cannot count twice.
    Expect(Press(agent, WpdAgentV2Press::StepPosition, "CAM-B", WpdAgentV2Direction::Right, WpdAgentV2StepSize::Fine, 1, first_id) == "PressAlreadySeen",
        "the id of the first press is still remembered");
    // A StopLive is judged and taken, Live stops, and the ending closes.
    Expect(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted", "StopLive is accepted after the long run");
    Expect(PumpUntil(agent, [&] { return State(agent).presses[0].allowed; }, 60000), "Live stops after the long run");
    Expect(agent.dispatcher.Shutdown(), "the ending closes");
    Expect(LogHas("agent_shutdown=closed") && !LogHas("agent_shutdown=failed"), "the log says that it closed");
    Expect(!LogHas("agent_press_ledger=control-full"), "the control table was never full");
    RemoveAll(root);
}

// ---------------------------------------------------------------------------------------------------------------------
// A condition that cannot be read: a fixed sentence, and nothing of the folder or of an exception.
// ---------------------------------------------------------------------------------------------------------------------
void NothingOfTheFolderLeaves() {
    const std::string needle = "zq7needleuser";
    struct Case {
        std::string name;
        std::function<void(const fs::path&)> make;
    };
    // The profile copy of a settings folder: the one regular file that is neither the condition, nor the policy, nor the mount orientation.
    const auto profile_file = [](const fs::path& root) {
        for (const auto& entry : fs::directory_iterator(root)) {
            const auto name = entry.path().filename();
            if (entry.is_regular_file() && name != fs::path(m2::kFixedCompositeConditionName) && name != fs::path("wpd-registration-policy.json") &&
                name != fs::path(kMountOrientationSettingsName)) {
                return entry.path();
            }
        }
        return fs::path();
    };
    const auto seeded = [&](const fs::path& root, const std::string& name) {
        const auto made = MakeSettings(needle + "-" + name, false, kRegion);
        CopyFolder(made, root);
        RemoveAll(made);
    };
    const std::vector<Case> cases{
        {"profile-removed", [&](const fs::path& root) {
             seeded(root, "seed");
             const auto profile = profile_file(root);
             Expect(!profile.empty(), "the profile copy is found");
             if (!profile.empty()) fs::remove(profile);
         }},
        {"profile-damaged", [&](const fs::path& root) {
             seeded(root, "seed2");
             const auto profile = profile_file(root);
             Expect(!profile.empty(), "the profile copy is found");
             if (!profile.empty()) WriteAll(profile, "{\"schema\":");
         }},
        {"condition-is-a-folder", [](const fs::path& root) { fs::create_directories(AgentConditionFile(root)); }},
        {"mount-is-a-folder", [](const fs::path& root) { fs::create_directories(root / kMountOrientationSettingsName); }},
        {"condition-is-text", [](const fs::path& root) { WriteAll(AgentConditionFile(root), "not json at all"); }},
    };
    for (const auto& c : cases) {
        ClearLog();
        answers_seen.clear();
        const auto root = NewFolder(needle + "-" + c.name);
        c.make(root);
        const auto read = ReadAgentCondition(root, kHash);
        Expect(read.code != AgentConditionCode::read, "the condition is not usable: " + c.name);
        Expect(!read.Read() && read.sha256.empty() && !read.source.loaded_v3, "nothing of a failed reading is kept: " + c.name);
        Expect(read.source.detail.empty(), "the reader's detail is not kept: " + c.name);
        Agent agent(Boundaries(root));
        Expect(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted", "StartLive is accepted: " + c.name);
        Expect(PumpUntil(agent, [&] { const auto s = State(agent); return s.cameras.size() == 2 && s.cameras[0].state == WpdAgentCameraState::Live; }, 10000), "the session runs: " + c.name);
        const auto state = State(agent);
        // The sentence is the one of a code of the fixed table, and only that.
        bool from_table = false;
        for (const auto& entry : kAgentConditionCodes) from_table = from_table || (entry.code != AgentConditionCode::read && RowText(state, "status") == AgentConditionText(entry.code));
        Expect(from_table, "the status row is a sentence of the fixed table: " + c.name + ": " + RowText(state, "status"));
        Expect(LogHas("C agent_condition result="), "the log has a code: " + c.name);
        StopAndWait(agent);
        for (const auto& answer : answers_seen) Expect(answer.find(needle) == std::string::npos, "the folder is not in an answer: " + c.name);
        for (const auto& line : LogCopy()) {
            Expect(line.find(needle) == std::string::npos, "the folder is not in the log: " + c.name);
            Expect(line.find("what()") == std::string::npos && line.find("exception") == std::string::npos, "no exception text in the log: " + c.name);
        }
        for (const auto& row : state.composite.rows) Expect(row.text.find(needle) == std::string::npos, "the folder is not in a row: " + c.name);
        RemoveAll(root);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The names: the folder and the files are the preview's.
// ---------------------------------------------------------------------------------------------------------------------
void NamesAreThePreviewsNames(const fs::path& root_of_repository, const fs::path& folder) {
    CHECK(AgentSettingsFolder() == WpdPhase0Folder());
    CHECK(AgentConditionFile(AgentSettingsFolder()) == WpdPhase0Folder() / m2::kFixedCompositeConditionName);
    CHECK(AgentConditionFile(folder).filename() == fs::path(m2::kFixedCompositeConditionName));
    // The mount orientation: the preview's main reads the mount orientation file of the folder by the constant. Since #464 M-12 the window turns its
    // frames by that file only without a condition v3: with one, it turns them by the condition's counts, as the Agent does (AgentCondition::turns,
    // through WindowDrawingOf), and the file only says whether the window logs that the two differ. The Agent does not read that file with a
    // condition v3. Below, the file and the condition say the same orientation (the development tool makes the condition from the file); a file
    // that says another orientation than the condition is in MountFileAndConditionDisagree.
    const auto window_main = Source(root_of_repository, "src/phase0/experimental/wpd_dual_preview_main.cpp");
    CHECK(Count(window_main, "WpdPhase0Folder()/kMountOrientationSettingsName") == 1);
    const auto rotated = MakeSettings("names-rotated", true, kRegion);
    CHECK(fs::exists(rotated / kMountOrientationSettingsName) && ReadAgentCondition(rotated, kHash).mount == m2::MountOrientation::rotated_180);
    CHECK(ReadAgentCondition(folder, kHash).mount == m2::MountOrientation::normal);
    // The preview's reader on the Agent's file gives the Agent's answer: one reader (the same hash of the same bytes).
    const auto preview = LoadFixedPreviewSource(AgentConditionFile(folder), kHash);
    const auto agent = ReadAgentCondition(folder, kHash);
    CHECK(preview.loaded_v3.has_value() && agent.Read() && preview.loaded_v3->file_sha256 == agent.sha256);
    RemoveAll(rotated);
    // The preview's window hands its checks to the lane's maker, and the Agent's session does the same.
    const auto controls = Source(root_of_repository, "src/phase0/experimental/live_placement_controls_ui.hpp");
    CHECK(Count(controls, "return MakeLiveHandChecker(loaded,cover_gate,scan_threads);") == 1);
    const auto session = Source(root_of_repository, "src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_session.hpp");
    CHECK(Count(session, "setup.hand_check=MakeLiveHandChecker(loaded,cover_gate_);") == 1);
}

// #464 M-12: a mount orientation file that says another orientation than the condition v3. The Agent turns by the condition (its `mount` and
// `turns` are the condition's), and so does the window now (WindowDrawingOf: the condition is taken as right): it draws the joined picture with
// the condition's counts, the same bytes as the Agent's, gives the runtime and the capture the condition's orientation, and says in one log line
// that the file differs. Nothing is refused for it. Before, the window turned by the file and drew nothing (orientation_differs).
void MountFileAndConditionDisagree(const fs::path& folder) {
    const fs::path root = FolderCopy(folder, "mount-disagrees");
    WriteAll(root / kMountOrientationSettingsName, kRotated);
    const auto agent_condition = ReadAgentCondition(root, kHash);
    CHECK(agent_condition.Read() && agent_condition.mount == m2::MountOrientation::normal && agent_condition.turns == m2::SideTurns{});
    const auto file = LoadMountOrientationSettings(root / kMountOrientationSettingsName);
    CHECK(file.has_value() && *file == m2::MountOrientation::rotated_180);
    const auto mount = file.value_or(m2::MountOrientation::normal);
    const auto source = LoadFixedPreviewSource(AgentConditionFile(root), kHash);
    const std::optional<WindowRigRead> window_rig = ReadWindowRig(root, kHash, {});
    const auto drawing = WindowDrawingOf(source, window_rig, mount);
    CHECK(drawing.from_condition && drawing.mount_differs);
    CHECK(drawing.arrangement.placement == agent_condition.rig.placement && drawing.arrangement.turns == agent_condition.turns);
    CHECK(drawing.mount == agent_condition.mount && source.loaded_v3 && drawing.mount == source.loaded_v3->condition.orientation);
    // The one line of the log: the file's orientation, the placement drawn (aliases and counts), and that the condition was drawn.
    CHECK(WindowMountDiffersLine(drawing, mount) ==
        "C mount_orientation_differs mount_orientation=rotated-180 rig_left=CAM-A rig_left_turns=0 rig_right=CAM-B rig_right_turns=0 "
        "drawn_with=condition quality_accepted=0");
    // The window draws: the merge loop's calls give the Agent's picture of the same frames, byte for byte.
    Agent agent(Boundaries(root));
    const auto agent_picture = StartAndDraw(agent);
    CHECK(agent_picture.has_value());
    const auto last = agent.session.LastPicture();
    LiveFramePixels camera_a{kFrameWidth, kFrameHeight, {}}, camera_b{kFrameWidth, kFrameHeight, {}};
    {
        std::lock_guard lock(world.mutex);
        camera_a.bytes.assign(world.a.bytes.begin(), world.a.bytes.end());
        camera_b.bytes.assign(world.b.bytes.begin(), world.b.bytes.end());
    }
    LiveCompositeChoice selection;
    const auto pass = TakeLivePairPass(selection, source, drawing.arrangement, camera_a, camera_b);
    const auto& reduced = pass.reduced;
    CHECK(pass.chosen_now);
    CHECK(selection.choice && selection.choice->mode == PreviewCMode::fixed_composite && !IsLiveCompositePlacementRefusal(*selection.choice));
    if (selection.choice && last) {
        const auto window_frame = DrawLiveComposite(*selection.choice, reduced.a, reduced.b);
        CHECK(window_frame.outcome == LiveCompositeOutcome::drawn && window_frame.pixels.bytes == last->pixels.bytes &&
            window_frame.pixels.width == last->pixels.width && window_frame.pixels.height == last->pixels.height);
    }
    StopAndWait(agent);
    // A mount file that agrees says nothing: the same folder without the file is today's, with nothing that differs.
    fs::remove(root / kMountOrientationSettingsName);
    const auto agreeing = WindowDrawingOf(source, ReadWindowRig(root, kHash, {}), m2::MountOrientation::normal);
    CHECK(agreeing.from_condition && !agreeing.mount_differs && agreeing.arrangement.turns == drawing.arrangement.turns);
    // Without the reading of the condition (or with the reading of another condition) the window turns by the file, as it always did.
    const auto unread = WindowDrawingOf(source, std::nullopt, mount);
    CHECK(!unread.from_condition && !unread.mount_differs && unread.mount == mount && unread.arrangement.turns == m2::SideTurnsOfMount(mount));
    std::optional<WindowRigRead> other = window_rig;
    if (other) other->condition.rig.drawing_sha256 = std::string(64, '0');
    const auto of_other = WindowDrawingOf(source, other, mount);
    CHECK(!of_other.from_condition && of_other.arrangement.turns == m2::SideTurnsOfMount(mount));
    RemoveAll(root);
}

// ---------------------------------------------------------------------------------------------------------------------
// S is not the "unconfirmed" row: the first row stays whatever S is given.
// ---------------------------------------------------------------------------------------------------------------------
void SDoesNotTakeUnconfirmedOff(const fs::path& folder) {
    const LiveViewMaps synthetic = synthetic_live_view_maps::SyntheticD810Maps(kFrameWidth, kFrameHeight);
    // The made-up S has the source "measured" (as a body's would), and the build's own may be a made-up one: neither takes the row off.
    CHECK(synthetic.source == LiveViewMapSource::measured);
    for (const bool given : {false, true}) {
        Agent agent(Boundaries(folder, given ? std::optional<LiveViewMaps>(synthetic) : std::nullopt));
        CHECK(StartAndDraw(agent).has_value());
        const auto state = State(agent);
        const auto drawn = agent.session.LastPicture();
        Expect(drawn && drawn->plan && (drawn->plan->view_maps.source == LiveViewMapSource::measured) == given, "the plan has the S that was given");
        Expect(!state.composite.rows.empty() && state.composite.rows.front().kind == "unconfirmed" && state.composite.rows.front().text == AgentUnconfirmedRowText(),
            "the unconfirmed row is first");
        Expect(Count(AgentUnconfirmedRowText(), "未確認") == 1 && AgentUnconfirmedRowText().find("正式の校正がまだ無い") != std::string::npos,
            "it says what is unconfirmed");
        // No row says that the picture was confirmed, with an S or without.
        for (const auto& row : state.composite.rows) {
            Expect(row.text.find("確認済み") == std::string::npos && row.text.find("合格") == std::string::npos && row.text.find("確かめました") == std::string::npos,
                "no row says confirmed: " + row.kind);
        }
        // Even after a step.
        CHECK(Step(agent, WpdAgentV2Direction::Left, 1) == "PressAccepted");
        CHECK(SettledAt(agent, 2));
        Expect(RowText(State(agent), "unconfirmed") == AgentUnconfirmedRowText(), "still unconfirmed after a step");
        StopAndWait(agent);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// A press sends nothing to a body; the two stages refuse each other's requests.
// ---------------------------------------------------------------------------------------------------------------------
void PressesSendNothingToABody(const fs::path& root_of_repository, const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    const int made = world.cameras_made, discovered = world.discover_calls;
    BodyWatch watch(agent);
    // A run of steps, of a camera that cannot be moved, and of presses that are not allowed: none of them reaches a camera.
    for (int index = 0; index < 40; ++index) {
        const auto serial = static_cast<std::uint32_t>(OfAgent(agent).serial);
        CHECK(Step(agent, index % 2 == 0 ? WpdAgentV2Direction::Right : WpdAgentV2Direction::Left, serial, WpdAgentV2StepSize::Fine) == "PressAccepted");
    }
    CHECK(Press(agent, WpdAgentV2Press::StepPosition, "CAM-A", WpdAgentV2Direction::Right, WpdAgentV2StepSize::Coarse, 1) == "CameraNotMovable");
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressNotAllowed");
    CHECK(SettledNow(agent).has_value());
    // (The watchdog of the stage 1 session calls CancelStalled on a timer, from a thread of its own; that is not a press and sends nothing. A call
    // from any other thread is told from it by the thread.)
    watch.Verify(agent, "the presses");
    Expect(world.cameras_made == made && world.discover_calls == discovered, "no camera was made and no body was looked for by the presses");
    for (const auto& line : LogCopy()) {
        for (int code = 18; code <= 22; ++code) Expect(line.find(" code=" + std::to_string(code)) == std::string::npos, "no refusal of the live gate in the log: " + line);
    }
    // The headers of the lanes hold no way to a camera.
    const std::string inc = "src/phase0/include/a0/phase0/experimental/";
    for (const char* name : {"agent_stage2_hand.hpp", "agent_stage2_composite.hpp", "agent_stage2_level.hpp", "agent_stage2_condition.hpp", "live_hand_lane.hpp"}) {
        const auto text = Source(root_of_repository, inc + name);
        for (const char* word : {"SendCommand", "IPortableDevice", "WpdProductLive", "ProductLiveGate", "LiveViewStart", "ExecuteCommand", "StartLiveView", "CreateFileW", "CreateFileA", "ofstream"}) {
            Expect(text.find(word) == std::string::npos, std::string(name) + " does not hold " + word);
        }
    }
    StopAndWait(agent);
}

std::string V1Request(const std::string& id, const std::string& operation, const std::string& payload) {
    return std::string("{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":false,\"marker\":\"WpdDual\",\"requestId\":\"") + id +
        "\",\"operation\":\"" + operation + "\",\"payload\":" + payload + "}";
}
std::string CodeOf(const std::string& answer) {
    const std::string key = "\"resultCode\":\"";
    const auto at = answer.find(key);
    if (at == std::string::npos) return "<none>";
    const auto start = at + key.size();
    return answer.substr(start, answer.find('"', start) - start);
}
bool Refused(const std::string& answer) { return answer.find("\"success\":false") != std::string::npos; }

using StageOneSession = WpdCameraAgentSession<FakeCamera, FakeBackend>;
using StageOneDispatcher = WpdCameraAgentDispatcher<StageOneSession>;

void TheTwoStagesRefuseEachOther(const fs::path& folder) {
    // The stage 1 Agent: the real stage 1 dispatcher in front of the real stage 1 session (what the Agent's main holds before stage 2 is turned on).
    StageOneSession one(FakeBackend{});
    StageOneDispatcher before(one, 4242, [] { return true; }, [](std::string_view line) { Log(std::string(line)); });
    const auto state_request = V1Request("req-s1", "state", "{}");
    const std::string state_before = before.Handle(state_request);
    CHECK(!Refused(state_before));
    const int made = world.cameras_made, discovered = world.discover_calls;
    // Every stage 2 request, written by the stage 2 builder: refused whole by the stage 1 codec and dispatcher.
    std::vector<std::pair<std::string, WpdAgentV2Request>> v2;
    const auto add = [&](const std::string& name, WpdAgentV2Operation operation, auto fill) {
        WpdAgentV2Request request;
        request.request_id = NextId();
        request.operation = operation;
        fill(request);
        v2.emplace_back(name, request);
    };
    add("hello", WpdAgentV2Operation::Hello, [](WpdAgentV2Request&) {});
    add("state", WpdAgentV2Operation::State, [](WpdAgentV2Request&) {});
    add("StartLive", WpdAgentV2Operation::Press, [](WpdAgentV2Request& r) { r.press = WpdAgentV2Press::StartLive; r.press_id = NextPressId(); });
    add("StopLive", WpdAgentV2Operation::Press, [](WpdAgentV2Request& r) { r.press = WpdAgentV2Press::StopLive; r.press_id = NextPressId(); });
    add("StepPosition", WpdAgentV2Operation::Press, [](WpdAgentV2Request& r) {
        r.press = WpdAgentV2Press::StepPosition; r.press_id = NextPressId(); r.camera_alias = "CAM-B"; r.direction = WpdAgentV2Direction::Right;
        r.size = WpdAgentV2StepSize::Coarse; r.seen_serial = 1; });
    add("frame", WpdAgentV2Operation::Frame, [](WpdAgentV2Request& r) { r.camera_alias = "CAM-A"; });
    add("compositeFrame", WpdAgentV2Operation::CompositeFrame, [](WpdAgentV2Request&) {});
    for (const auto& [name, request] : v2) {
        const auto text = BuildWpdAgentV2Request(request);
        const auto answer = before.Handle(text);
        Expect(Refused(answer) && CodeOf(answer) == "WpdDualProtocolRequired", "the stage 1 Agent refuses a stage 2 " + name + ": " + CodeOf(answer));
    }
    // Nothing was started by any of them, and the state is the same bytes as before (the request id is the one thing that is not).
    const std::string state_after = before.Handle(state_request);
    Expect(state_before == state_after, "the stage 1 state is unchanged, byte for byte");
    Expect(world.cameras_made == made && world.discover_calls == discovered, "no body was looked for and no camera was made");
    // A stage 1 envelope with a stage 2 name: the press is unknown, the operation is not supported.
    const auto step = before.Handle(V1Request("req-s2", "press", "{\"press\":\"StepPosition\",\"pressId\":\"" + NextPressId() + "\"}"));
    Expect(Refused(step) && CodeOf(step) == "UnknownPress", "a stage 1 StepPosition is an unknown press: " + CodeOf(step));
    const auto composite = before.Handle(V1Request("req-s3", "compositeFrame", "{}"));
    Expect(Refused(composite) && CodeOf(composite) == "UnsupportedOperation", "a stage 1 compositeFrame is not supported: " + CodeOf(composite));
    Expect(before.Handle(state_request) == state_before, "the stage 1 state is still unchanged");
    CHECK(before.Shutdown());

    // The stage 2 Agent: every stage 1 request is refused whole, and none of them starts Live.
    Agent two(Boundaries(folder));
    const int made2 = world.cameras_made, discovered2 = world.discover_calls;
    const std::vector<std::pair<std::string, std::string>> v1{
        {"hello", V1Request("req-v1a", "hello", "{}")},
        {"state", V1Request("req-v1b", "state", "{}")},
        {"StartLive", V1Request("req-v1c", "press", "{\"press\":\"StartLive\",\"pressId\":\"" + NextPressId() + "\"}")},
        {"StopLive", V1Request("req-v1d", "press", "{\"press\":\"StopLive\",\"pressId\":\"" + NextPressId() + "\"}")},
        {"frame", V1Request("req-v1e", "frame", "{\"cameraAlias\":\"CAM-A\"}")},
        {"StepPosition", V1Request("req-v1f", "press", "{\"press\":\"StepPosition\",\"pressId\":\"" + NextPressId() + "\"}")},
        {"compositeFrame", V1Request("req-v1g", "compositeFrame", "{}")},
    };
    for (const auto& [name, text] : v1) {
        const auto answer = two.dispatcher.Handle(text);
        Expect(Refused(answer) && CodeOf(answer) == "WpdDualProtocolRequired", "the stage 2 Agent refuses a stage 1 " + name + ": " + CodeOf(answer));
    }
    const auto state = State(two);
    Expect(state.presses[0].allowed && state.cameras.size() == 2 && state.cameras[0].state == WpdAgentCameraState::Stopped, "no stage 1 request started Live in the stage 2 Agent");
    Expect(world.cameras_made == made2 && world.discover_calls == discovered2, "no body was looked for by a stage 1 request");
}

// ---------------------------------------------------------------------------------------------------------------------
// A camera that stopped: the preview draws C only from a fresh pair and does not draw a pair of the same frame numbers again. The Agent must
// not go on drawing, and must not count frames, from frames that are old.
// ---------------------------------------------------------------------------------------------------------------------
// Waits until the picture (whether there is one, its number) and the count of the encoder's calls have not changed for four periods of the loop
// of C, timed on the steady clock from the look that last saw them change. `period` is the period that the session was given; the loop takes no
// less than kAgentCompositeMinimumPeriod. A pair that the loop has not drawn yet when the frames are held is drawn within about one period, later
// when its thread is kept waiting; four periods leave room for that. The count of the encoder's calls only goes up, so a picture drawn between
// two looks is seen however long a round takes. `limit` rounds (a tick, a look and a sleep of 20 ms each, so at least five seconds) is the
// deadline. Returns false when they did not settle in time.
bool Steady(Agent& agent, std::chrono::milliseconds period, int limit = 250) {
    struct Signature {
        bool has{};
        std::uint32_t number{};
        int encoded{};
        bool operator==(const Signature&) const = default;
    };
    const auto quiet = 4 * (std::max)(period, kAgentCompositeMinimumPeriod);
    std::optional<Signature> last;
    Clock::time_point changed{};
    for (int round = 0; round < limit; ++round) {
        agent.dispatcher.Tick();
        const auto picture = CompositeFrame(agent);
        const Signature now{picture.has_value(), picture ? picture->frame_number : 0U, encoder_calls.load()};
        const auto seen = Clock::now();
        if (!last || !(now == *last)) {
            last = now;
            changed = seen;
        } else if (seen - changed >= quiet) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}
void Rounds(Agent& agent, int count) {
    for (int round = 0; round < count; ++round) {
        agent.dispatcher.Tick();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}
void ACameraThatStoppedStopsC(const fs::path& folder) {
    ClearLog();
    const auto boundaries = Boundaries(folder);
    // The period of the loop of C is the one that the session is given with its boundaries.
    const auto period = boundaries.composite_period;
    Agent agent(boundaries);
    CHECK(StartAndDraw(agent).has_value());
    // Both cameras alive: the pictures keep coming (the numbers go up).
    const auto first = CompositeFrame(agent);
    Expect(first.has_value(), "a picture is out");
    bool going_up = false;
    for (int round = 0; round < 100 && !going_up; ++round) {
        agent.dispatcher.Tick();
        const auto now = CompositeFrame(agent);
        going_up = first && now && now->frame_number > first->frame_number;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    Expect(going_up, "pictures keep coming while both cameras run");
    // Both cameras publish nothing new (the pair has the same frame numbers): nothing is drawn again. The picture may stay (its number does not
    // change) or be refused once the frames are old; it never counts on.
    const auto number = [](const std::optional<WpdAgentV2CompositeFramePayload>& picture) { return picture ? picture->frame_number : 0U; };
    world.frames_held = true;
    Expect(Steady(agent, period), "the picture and the encoder settle once the frames are held");
    const auto held = CompositeFrame(agent);
    const int encoded = encoder_calls.load();
    Rounds(agent, 60);
    const auto later = CompositeFrame(agent);
    Expect(number(later) == number(held) || !later.has_value(), "a pair of the same frame numbers is not drawn again: " + std::to_string(number(held)) + " -> " + std::to_string(number(later)));
    Expect(encoder_calls.load() == encoded, "no picture was made of frames that did not change");
    world.frames_held = false;
    // Camera B stops while camera A runs: after the time that the preview allows a pair to be old, C is not drawn from the old frame of B: the
    // composite is refused, the band says that C is waited for, and nothing is made.
    world.hold_b = true;
    // The composite is refused once the old frame of B is too old for the preview (two seconds); the wait is by rounds, up to ten seconds.
    std::string code;
    std::optional<WpdAgentV2CompositeFramePayload> stopped;
    for (int round = 0; round < 500; ++round) {
        agent.dispatcher.Tick();
        stopped = CompositeFrame(agent, &code);
        if (!stopped.has_value()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    Expect(Steady(agent, period), "the picture and the encoder settle while one camera is stopped");
    stopped = CompositeFrame(agent, &code);
    const int encoded_b = encoder_calls.load();
    Expect(!stopped.has_value() && code == "CompositeFrameUnavailable", "the composite is refused while one camera is stopped: " + code);
    const auto waiting = State(agent);
    Expect(RowText(waiting, "status") == AgentCompositeWaitingText(), "the band says that C is waited for: " + RowText(waiting, "status"));
    Rounds(agent, 60);
    Expect(!CompositeFrame(agent).has_value() && encoder_calls.load() == encoded_b, "nothing is made while one camera is stopped");
    // It goes on when the camera does.
    world.hold_b = false;
    bool resumed = false;
    for (int round = 0; round < 200 && !resumed; ++round) {
        agent.dispatcher.Tick();
        resumed = CompositeFrame(agent).has_value();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    Expect(resumed, "pictures come again when the camera does");
    StopAndWait(agent);
}

// ---------------------------------------------------------------------------------------------------------------------
// The words of the place come from the order that the rig profile gives the cameras, not from a fixed table.
// ---------------------------------------------------------------------------------------------------------------------
void PositionWordsFollowTheProfileOrder() {
    // The words of the place are made from the order that the profile gives the cameras. The development tool makes a condition v3 only for a rig
    // with camera A on the left and camera B on the right, so a rig with one camera above the other cannot reach the Agent yet: the tool's refusal
    // is what is fixed here. When it stops refusing, this test fails, and the words for that order must be written (and tested) with it.
    std::string text = ReadAll(profile_path);
    const std::string left_right = "CAM-A-left-CAM-B-right", top_bottom = "CAM-A-top-CAM-B-bottom";
    const auto at = text.find(left_right);
    Expect(at != std::string::npos, "the shared profile names its camera order");
    if (at == std::string::npos) return;
    text.replace(at, left_right.size(), top_bottom);
    const auto folder_for_profile = NewFolder("order-profile");
    const auto changed = folder_for_profile / "top-bottom-profile.json";
    WriteAll(changed, text);
    const auto root = NewFolder("order");
    WriteAll(root / "wpd-registration-policy.json", Policy());
    FixedConditionV3Request request;
    request.settings_folder = root;
    request.kind = m2::FixedCompositeRevisionKind::created;
    request.profile = changed;
    request.region_um = kRegion;
    request.dpi = 1016;
    request.layer_two = m2::LayerTwoStrainDesignV3{64.0, 0.5};
    const auto made = MakeToolCondition(request);
    Expect(!made.made, "the tool does not make a condition for cameras one above the other (the words of such a rig are not reachable yet)");
    Expect(!fs::exists(AgentConditionFile(root)), "no condition file was written for it");
    RemoveAll(root);
    RemoveAll(folder_for_profile);
}
}  // namespace

int main(int argc, char* argv[]) {
    try {
        if (argc != 3) throw std::invalid_argument("expected the repository root and the shared rig profile v2 fixture folder");
        const fs::path root = argv[1], fixtures = argv[2];
        profile_path = fixtures / "calibrated-draft.json";
        if (ReadAll(profile_path).empty()) throw std::runtime_error("fixture profile is missing");
        const auto step = [](const char* name) { std::cerr << "[" << name << "]" << std::endl; };
        const auto normal = MakeSettings("normal", false, kRegion);
        const auto rotated = MakeSettings("rotated", true, kRegion);
        step("composite pixels");
        CompositePixelsAgree(normal, rotated);
        step("the window's arrangement and picture are the Agent's");
        WindowArrangementAgreesWithTheAgent(normal, rotated);
        step("CAM-B at the left: the window's path and the Agent's");
        WindowAndAgentAgreeWithCamBAtTheLeft();
        step("both cameras turned a quarter: the window's path and the Agent's");
        WindowAndAgentAgreeWithQuarterTurns(kTwelvePlacements[2], "CAM-A at the left, both turned a quarter",
            "C mount_orientation_differs mount_orientation=normal rig_left=CAM-A rig_left_turns=1 rig_right=CAM-B rig_right_turns=1 "
            "drawn_with=condition quality_accepted=0");
        WindowAndAgentAgreeWithQuarterTurns(kTwelvePlacements[3], "CAM-B at the left, both turned a quarter",
            "C mount_orientation_differs mount_orientation=normal rig_left=CAM-B rig_left_turns=1 rig_right=CAM-A rig_right_turns=1 "
            "drawn_with=condition quality_accepted=0");
        // The same for the other placements that one mount orientation cannot say (the line is built from the placement; the two literals above
        // pin its format): both turned 270 degrees, the two sides a half turn apart (a quarter and three quarters, no turn and a half turn),
        // each with camera A and with camera B at the left.
        const auto camera_name = [](m2::RigBody body) { return std::string(body == m2::RigBody::cam_a ? "CAM-A" : "CAM-B"); };
        const auto run_quarter_turns = [&camera_name](const m2::RigPlacement& placement, const std::string& label) {
            WindowAndAgentAgreeWithQuarterTurns(placement, label,
                "C mount_orientation_differs mount_orientation=normal rig_left=" + camera_name(placement.left.body) +
                    " rig_left_turns=" + std::to_string(placement.left.turns.Count()) + " rig_right=" + camera_name(placement.right.body) +
                    " rig_right_turns=" + std::to_string(placement.right.turns.Count()) + " drawn_with=condition quality_accepted=0");
        };
        run_quarter_turns(kTwelvePlacements[6], "CAM-A at the left, both turned 270 degrees");
        run_quarter_turns(kTwelvePlacements[7], "CAM-B at the left, both turned 270 degrees");
        run_quarter_turns(kTwelvePlacements[8], "CAM-A at the left, 90 and 270 degrees");
        run_quarter_turns(kTwelvePlacements[9], "CAM-A at the left, 270 and 90 degrees");
        run_quarter_turns(kTwelvePlacements[10], "CAM-B at the left, 90 and 270 degrees");
        run_quarter_turns(kTwelvePlacements[11], "CAM-B at the left, 270 and 90 degrees");
        {
            using rig_turn_cases_detail::A;
            using rig_turn_cases_detail::B;
            using rig_turn_cases_detail::Placed;
            run_quarter_turns(Placed(A, 0, B, 2), "CAM-A at the left, no turn and a half turn");
            run_quarter_turns(Placed(A, 2, B, 0), "CAM-A at the left, a half turn and no turn");
            run_quarter_turns(Placed(B, 0, A, 2), "CAM-B at the left, no turn and a half turn");
            run_quarter_turns(Placed(B, 2, A, 0), "CAM-B at the left, a half turn and no turn");
        }
        step("the pair capture is given the size and the overlap that the Agent's capture takes");
        TheWindowCallsThePass(root);
        for (std::size_t index = 0; index < kTwelvePlacements.size(); ++index) {
            WindowGivesThePairCaptureTheAgentsGeometry(kTwelvePlacements[index], "placement #" + std::to_string(index));
        }
        step("position against the window");
        PositionAgreesWithWindow(normal);
        step("what a capture is given");
        CaptureIsGivenTheDrawnP(normal);
        step("level rows");
        LevelAgrees(normal);
        step("band texts");
        BandTexts(normal);
        step("sessions and the serial of the picture");
        SessionsAndTheSerialOfThePicture(normal);
        step("S and the unconfirmed row");
        SDoesNotTakeUnconfirmedOff(normal);
        step("step presses past the control table");
        StepPressesPastTheControlTable(normal);
        step("a camera that stopped");
        ACameraThatStoppedStopsC(normal);
        step("the words of the place follow the profile");
        PositionWordsFollowTheProfileOrder();
        step("nothing of the folder leaves");
        NothingOfTheFolderLeaves();
        step("names");
        NamesAreThePreviewsNames(root, normal);
        step("a mount orientation file that says another orientation than the condition");
        MountFileAndConditionDisagree(normal);
        step("presses send nothing to a body");
        PressesSendNothingToABody(root, normal);
        step("the two stages refuse each other");
        TheTwoStagesRefuseEachOther(normal);
        for (const auto& folder : {normal, rotated}) RemoveAll(folder);
    } catch (const std::exception& e) {
        ++failures;
        std::cerr << "unexpected exception: " << e.what() << std::endl;
    }
    std::cout << checks << " checks, " << failures << " failures" << std::endl;
    return failures ? 1 : 0;
}
