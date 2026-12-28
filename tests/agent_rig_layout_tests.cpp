// The placement of the two cameras (#463: exchanging the two sides, and from stage 2 turning each camera by quarter turns) in the stage 2
// Camera Agent, on fake cameras and temporary settings
// folders only (no real settings folder is read or written; the writer of the record is a function of this test).
//
// Fixed here:
//  - the judgement of the press that exchanges the sides (wpd_agent_rig_layout_press.hpp): every refusal in its order, the serial, and that a press
//    that is refused changes nothing;
//  - the reader of the layout record (ReadAgentRigRecord): a record that can be read gives its placement, and every kind of a record that cannot
//    (a damaged text, a key that is not known, a number that does not match the file, a placement the stage does not support, a folder the store
//    could not read) is `unreadable`, never an exception;
//  - the reading of the condition (ReadAgentCondition): N's SHA-256 stays the SHA-256 of the file, the condition drawn is the provisional one when
//    the placement is not N's (its identity is not N's), a placement that cannot be drawn is layout_uncovered with its sentence and no condition,
//    a record that cannot be read gives the placement of the condition and says so, and the mount orientation file is read only when there is
//    neither a condition nor a record;
//  - the session with a record: Live starts and draws with the frames in the order of the placement, the log says the placement only when it is
//    not today's, an unreadable record does not stop the cameras, and nothing is written at the start;
//  - the start of Live with the condition's own placement, today's (P0) and both turned 180 degrees (P2): the lines of the start and the cameras
//    made (alias and body, in order) are stage 1's bytes;
//  - a change of the placement (ChangeRigLayout): the record is written once with the next number, the serial moves by one, the lanes begin again
//    with the placement, the picture's serial of P goes on from a larger number, a failed write keeps the placement in memory and is not repeated,
//    and a record that could not be read is not written over;
//  - S of the two frames in the order of the picture (the S of the camera that took each frame);
//  - a swapped placement is the same for the development window's reader (ReadWindowRig) and the Agent's (ReadAgentCondition): the same
//    placement, the same drawn condition and the same plan, and without a record both give today's placement and the condition file itself;
//  - what is drawn (#464 H-2): the window's call (no placement, the frames with CAM-A at the left) refuses a condition that puts CAM-B at the
//    left and draws nothing, the Agent's call (with the placement) draws it as before, and today's condition gives both the same picture;
//  - a partial file that a write of the record left does not stop the next press from writing the record (#464 M-2);
//  - after ForgetRigCondition the view reads the condition again, so a condition written for the placement now is said calibrated without a
//    start of Live (#465 Q2).
// The maker of the provisional condition is the product's: MakeProvisionalConditionForView with the raster and the seam of the calibration.
// Argument 1 is the repository root, argument 2 the shared rig profile v2 fixture folder.
#include "agent_stage2_harness.hpp"

#include "a0/phase0/experimental/recalibration_job_core.hpp"
#include "a0/phase0/experimental/wpd_agent_rig_layout_press.hpp"
#include "a0/phase0/experimental/wpd_window_rig_read.hpp"
#include "rig_turn_cases.hpp"

namespace {
const m2::RigPlacement kToday{};
const m2::RigPlacement kBLeft = m2::SwapSides(kToday);

// The maker that the product's boundaries give (wpd_agent_product_recalibration.hpp, RigLayoutPartsOf).
AgentProvisionalConditionMaker Maker() {
    return [](const m2::LoadedFixedCompositeConditionV3& in_force, std::string_view profile_bytes, const m2::RigPlacement& placement) {
        return m2::MakeProvisionalConditionForView(in_force, profile_bytes, placement, kRecalibrationRasterPlacement, kRecalibrationSeamPlacement, kHash);
    };
}

AgentRigLayoutFolder FolderRead(std::uint32_t number, const m2::RigPlacement& placement) {
    AgentRigLayoutFolder folder;
    folder.state = m2::RigLayoutRecordState::read;
    folder.newest_number = number;
    const auto text = m2::FormatRigLayoutRecord(m2::RigLayoutRecord{number, placement});
    folder.bytes.assign(text.begin(), text.end());
    return folder;
}
AgentRigLayoutFolder FolderWithText(std::uint32_t number, const std::string& text) {
    AgentRigLayoutFolder folder;
    folder.state = m2::RigLayoutRecordState::read;
    folder.newest_number = number;
    folder.bytes.assign(text.begin(), text.end());
    return folder;
}
AgentRigLayoutFolder FolderUnreadable(std::uint32_t number) {
    AgentRigLayoutFolder folder;
    folder.state = m2::RigLayoutRecordState::unreadable;
    folder.newest_number = number;
    return folder;
}
AgentRigLayoutReader ReaderOf(AgentRigLayoutFolder folder) {
    return [folder = std::move(folder)] { return folder; };
}

// The writer of this test: counts its calls, keeps what it was given, and says `result`.
struct WriterLog {
    std::mutex mutex;
    std::vector<std::pair<std::uint32_t, std::string>> calls;
    bool result{true};
    AgentRigLayoutWriter Writer() {
        return [this](std::uint32_t number, const std::string& text) {
            std::lock_guard lock(mutex);
            calls.emplace_back(number, text);
            return result;
        };
    }
    std::size_t Count() {
        std::lock_guard lock(mutex);
        return calls.size();
    }
};

std::unique_ptr<Agent> MakeAgent(const fs::path& folder, AgentRigLayoutReader reader = {}, AgentRigLayoutWriter writer = {},
    std::optional<LiveViewMaps> maps = std::nullopt) {
    auto boundaries = Boundaries(folder, std::move(maps));
    boundaries.rig_layout_reader = std::move(reader);
    boundaries.rig_layout_writer = std::move(writer);
    boundaries.provisional_condition = Maker();
    return std::make_unique<Agent>(std::move(boundaries));
}

// A line of the agent's log that carries `part` (the log may put its own head before the text of the line).
bool LogHasLine(const std::string& part) { return LogHas(part); }

// ---------------------------------------------------------------------------------------------------------------------
// The judgement of the press.
// ---------------------------------------------------------------------------------------------------------------------
void PressJudgement() {
    using Decision = WpdAgentRigPressDecision;
    WpdAgentRigPressFacts quiet;
    quiet.serial = 4;
    quiet.seen_serial = 4;
    CHECK(DecideRigLayoutPress(quiet) == Decision::Accept && RigLayoutChangeAllowed(quiet));
    // Every fact that blocks the cameras refuses with captureRunning, the serial being right.
    const std::vector<std::pair<const char*, bool WpdAgentRigPressFacts::*>> blocking{{"preparing", &WpdAgentRigPressFacts::preparing},
        {"capturing", &WpdAgentRigPressFacts::capturing}, {"remake", &WpdAgentRigPressFacts::remake_running},
        {"calibration", &WpdAgentRigPressFacts::calibration_open}, {"estimate", &WpdAgentRigPressFacts::estimate_busy},
        {"live changing", &WpdAgentRigPressFacts::live_changing}, {"focus", &WpdAgentRigPressFacts::focus_busy},
        {"close unconfirmed", &WpdAgentRigPressFacts::close_unconfirmed},
        {"result", &WpdAgentRigPressFacts::result_open}, {"parts missing", &WpdAgentRigPressFacts::parts_missing}};
    for (const auto& [name, member] : blocking) {
        auto facts = quiet;
        facts.*member = true;
        Expect(DecideRigLayoutPress(facts) == Decision::CaptureRunning && !RigLayoutChangeAllowed(facts), std::string("refused as running: ") + name);
        // The serial of the press does not change the code: the running part comes first.
        facts.seen_serial = 1;
        Expect(DecideRigLayoutPress(facts) == Decision::CaptureRunning, std::string("running before the serial: ") + name);
    }
    auto settings = quiet;
    settings.settings_busy = true;
    CHECK(DecideRigLayoutPress(settings) == Decision::SettingsWriteHold && !RigLayoutChangeAllowed(settings));
    auto both = settings;
    both.capturing = true;
    CHECK(DecideRigLayoutPress(both) == Decision::CaptureRunning);
    auto stale = quiet;
    stale.seen_serial = 3;
    CHECK(DecideRigLayoutPress(stale) == Decision::SeenSerialChanged);
    // `allowed` of the answer does not depend on the serial.
    CHECK(RigLayoutChangeAllowed(stale));
    // #464 M-5: a build without the parts of the calibration refuses every press, before the settings screen and before a stale serial, and
    // says so by a scene of its own that comes before every other scene (no scene ends it). The quiet facts have the parts: the default is
    // the build of the product, which is not changed.
    CHECK(!quiet.parts_missing && RigLayoutPressScene(quiet) == WpdAgentRigPressScene::none);
    auto no_parts = quiet;
    no_parts.parts_missing = true;
    CHECK(RigLayoutPressScene(no_parts) == WpdAgentRigPressScene::build_without_parts);
    no_parts.settings_busy = true;
    no_parts.seen_serial = 1;
    CHECK(DecideRigLayoutPress(no_parts) == Decision::CaptureRunning && !RigLayoutChangeAllowed(no_parts));
    no_parts.capturing = true;
    no_parts.result_open = true;
    CHECK(RigLayoutPressScene(no_parts) == WpdAgentRigPressScene::build_without_parts);
    // #304: a close that was not confirmed ends only with the camera agent, so it has a scene of its own that comes before the scenes that end
    // (a capture, a result, Live, an estimate, a focus press) and after the build without the parts. The press is refused as before.
    auto latched = quiet;
    latched.close_unconfirmed = true;
    CHECK(RigLayoutPressScene(latched) == WpdAgentRigPressScene::close_unconfirmed);
    CHECK(DecideRigLayoutPress(latched) == Decision::CaptureRunning && !RigLayoutChangeAllowed(latched));
    for (const auto member : {&WpdAgentRigPressFacts::preparing, &WpdAgentRigPressFacts::capturing, &WpdAgentRigPressFacts::remake_running,
             &WpdAgentRigPressFacts::calibration_open, &WpdAgentRigPressFacts::settings_busy, &WpdAgentRigPressFacts::result_open,
             &WpdAgentRigPressFacts::live_changing, &WpdAgentRigPressFacts::estimate_busy, &WpdAgentRigPressFacts::focus_busy}) {
        auto with_other = latched;
        with_other.*member = true;
        CHECK(RigLayoutPressScene(with_other) == WpdAgentRigPressScene::close_unconfirmed);
    }
    latched.parts_missing = true;
    CHECK(RigLayoutPressScene(latched) == WpdAgentRigPressScene::build_without_parts);
    auto capture_only = quiet;
    capture_only.capturing = true;
    CHECK(RigLayoutPressScene(capture_only) == WpdAgentRigPressScene::capture_calibration_settings);
    CHECK(IsRigLayoutPress(WpdAgentV3Press::SwapSides) && IsRigLayoutPress(WpdAgentV3Press::TurnCamera) && IsRigLayoutPress(WpdAgentV3Press::TurnBoth));
    CHECK(!IsRigLayoutPress(WpdAgentV3Press::CapturePair) && !IsRigLayoutPress(WpdAgentV3Press::StepPosition));
}

// ---------------------------------------------------------------------------------------------------------------------
// The reader of the record.
// ---------------------------------------------------------------------------------------------------------------------
void RecordReader() {
    using State = m2::RigLayoutRecordState;
    CHECK(ReadAgentRigRecord({}).state == State::none);
    CHECK(ReadAgentRigRecord(ReaderOf(AgentRigLayoutFolder{})).state == State::none);
    const auto read = ReadAgentRigRecord(ReaderOf(FolderRead(3, kBLeft)));
    CHECK(read.state == State::read && read.number == 3 && read.placement && *read.placement == kBLeft);
    // The records that cannot be used: the placement is not used, the number that was seen is kept.
    const std::string valid = m2::FormatRigLayoutRecord(m2::RigLayoutRecord{1, kBLeft});
    const std::vector<std::pair<const char*, AgentRigLayoutFolder>> unreadable{
        {"damaged text", FolderWithText(1, "{\"schema\":")},
        {"a key that is not known", FolderWithText(1, "{\"schema\":\"a0.rig-layout.v1\",\"sequence\":1,\"extra\":1}")},
        {"a number that is not the file's", FolderWithText(2, valid)},
        {"a gap in the numbers (the store's word)", FolderUnreadable(3)},
        {"a record that is not a plain file (the store's word)", FolderUnreadable(2)},
        {"a file that is not a record (the store's word)", FolderUnreadable(0)},
        {"empty bytes", FolderWithText(1, {})}};
    for (const auto& [name, folder] : unreadable) {
        const auto record = ReadAgentRigRecord(ReaderOf(folder));
        Expect(record.state == State::unreadable && !record.placement, std::string("unreadable: ") + name);
    }
    const auto threw = ReadAgentRigRecord([]() -> AgentRigLayoutFolder { throw std::runtime_error("a path that is not to be said"); });
    CHECK(threw.state == State::unreadable && !threw.placement);
    // Of the 32 placements (the side of A, the turns of the left and the right) every one is used from stage 2 on (stage 1 used only the four
    // that turn both cameras alike).
    int used = 0, refused = 0;
    for (const bool a_left : {true, false})
        for (std::uint8_t left_turns = 0; left_turns < 4; ++left_turns)
            for (std::uint8_t right_turns = 0; right_turns < 4; ++right_turns) {
                m2::RigPlacement placement;
                placement.left = {a_left ? m2::RigBody::cam_a : m2::RigBody::cam_b, m2::QuarterTurns::Check(left_turns)};
                placement.right = {a_left ? m2::RigBody::cam_b : m2::RigBody::cam_a, m2::QuarterTurns::Check(right_turns)};
                const auto record = ReadAgentRigRecord(ReaderOf(FolderRead(1, placement)));
                if (record.state == State::read) {
                    ++used;
                    CHECK(record.placement && *record.placement == placement && m2::IsSupportedPlacement(placement));
                } else {
                    ++refused;
                    CHECK(!m2::IsSupportedPlacement(placement));
                }
            }
    CHECK(used == 32 && refused == 0);
}

// ---------------------------------------------------------------------------------------------------------------------
// The reading of the condition.
// ---------------------------------------------------------------------------------------------------------------------
void ConditionFollowsThePlacement(const fs::path& folder) {
    const auto base = ReadAgentCondition(folder, kHash);
    CHECK(base.Read() && !base.rig.provisional && base.rig.placement == kToday && base.rig.refusal.empty());
    CHECK(base.rig.drawing_sha256 == base.sha256 && base.source.loaded_v3 && base.source.loaded_v3->file_sha256 == base.sha256);
    CHECK(base.mount == m2::MountOrientation::normal && base.camera_order && *base.camera_order == kAliases);
    CHECK(base.rig.record_state == m2::RigLayoutRecordState::none && !base.rig.RecordUnreadable());

    // The placement of a change (the host's own memory).
    const auto swapped = ReadAgentCondition(folder, kHash, {}, kBLeft, Maker());
    CHECK(swapped.sha256 == base.sha256);   // N's own SHA-256, whatever is drawn
    CHECK(swapped.rig.placement == kBLeft);
    if (swapped.code == AgentConditionCode::read) {
        CHECK(swapped.rig.provisional && swapped.source.loaded_v3 && swapped.rig.refusal.empty());
        CHECK(swapped.rig.drawing_sha256 != swapped.sha256 && swapped.source.loaded_v3->file_sha256 == swapped.rig.drawing_sha256);
        CHECK(swapped.camera_order && *swapped.camera_order == (std::vector<std::string>{"CAM-B", "CAM-A"}));
    } else {
        // No composite can be made for the placement: said with its sentence, nothing is drawn, and the cameras are not touched by that.
        CHECK(swapped.code == AgentConditionCode::layout_uncovered && !swapped.Read() && !swapped.source.loaded_v3 && !swapped.rig.refusal.empty());
        CHECK(AgentConditionText(swapped.code) == std::string(rig_layout_text::kCannotDrawLine));
        CHECK(AgentConditionLogCode(swapped.code) == "layout-uncovered");
        // The profile of N puts the cameras side by side, so the sides are still said for this placement.
        CHECK(!swapped.profile_without_sides);
    }
    // The same placement from a record, and the host's memory before the record.
    const auto record = ReadAgentRigRecord(ReaderOf(FolderRead(1, kBLeft)));
    const auto from_record = ReadAgentCondition(folder, kHash, record, std::nullopt, Maker());
    CHECK(from_record.code == swapped.code && from_record.rig.placement == kBLeft && from_record.rig.record_number == 1);
    CHECK(from_record.rig.provisional == swapped.rig.provisional && from_record.rig.drawing_sha256 == swapped.rig.drawing_sha256);
    // Without a maker (the standard Agent build) a placement that is not N's cannot be drawn: layout_uncovered, the cameras untouched.
    const auto no_maker = ReadAgentCondition(folder, kHash, record);
    CHECK(no_maker.code == AgentConditionCode::layout_uncovered && !no_maker.source.loaded_v3 && no_maker.rig.placement == kBLeft);
    CHECK(no_maker.sha256 == base.sha256 && !no_maker.profile_without_sides);
    const auto memory_wins = ReadAgentCondition(folder, kHash, record, kToday, Maker());
    CHECK(memory_wins.Read() && !memory_wins.rig.provisional && memory_wins.rig.placement == kToday && memory_wins.rig.drawing_sha256 == base.sha256);
    // A record that cannot be read: the condition's placement, and it is said.
    const auto bad = ReadAgentRigRecord(ReaderOf(FolderUnreadable(2)));
    const auto from_bad = ReadAgentCondition(folder, kHash, bad);
    CHECK(from_bad.Read() && from_bad.rig.placement == kToday && from_bad.rig.RecordUnreadable() && !from_bad.rig.provisional);
    CHECK(from_bad.rig.drawing_sha256 == from_bad.sha256);
    // The record that equals the condition's own placement draws N itself.
    const auto same = ReadAgentCondition(folder, kHash, ReadAgentRigRecord(ReaderOf(FolderRead(1, kToday))));
    CHECK(same.Read() && !same.rig.provisional && same.rig.drawing_sha256 == base.sha256);
}

void MountFileIsReadOnlyWithoutCondition() {
    // A condition and a mount file that cannot be read: the condition says what is drawn; the file is not looked at.
    const auto with_condition = MakeSettings("rig-mount-with-condition", false, kRegion);
    WriteAll(with_condition / kMountOrientationSettingsName, "{\"schema\":1}");
    const auto read = ReadAgentCondition(with_condition, kHash);
    CHECK(read.code == AgentConditionCode::read && read.Read() && read.mount == m2::MountOrientation::normal);
    // Neither a condition nor a record: the file is read, and a file that cannot be read is said.
    const auto neither = NewFolder("rig-mount-neither");
    WriteAll(neither / kMountOrientationSettingsName, "{\"schema\":1}");
    CHECK(ReadAgentCondition(neither, kHash).code == AgentConditionCode::mount_unreadable);
    // The placement the host pressed is still said when nothing can be drawn (no condition, no readable record, a broken mount file).
    const auto pressed = ReadAgentCondition(neither, kHash, {}, kBLeft);
    CHECK(pressed.code == AgentConditionCode::mount_unreadable && !pressed.Read() && pressed.rig.placement == kBLeft);
    const auto pressed_with_bad_record = ReadAgentCondition(neither, kHash, ReadAgentRigRecord(ReaderOf(FolderUnreadable(2))), kBLeft);
    CHECK(pressed_with_bad_record.code == AgentConditionCode::mount_unreadable && pressed_with_bad_record.rig.placement == kBLeft &&
        pressed_with_bad_record.rig.RecordUnreadable());
    // Without a pressed placement the placement stays the default (nothing is made up).
    CHECK(ReadAgentCondition(neither, kHash).rig.placement == AgentCondition{}.rig.placement);
    // A record (readable) and no condition: the condition is what is missing.
    CHECK(ReadAgentCondition(neither, kHash, ReadAgentRigRecord(ReaderOf(FolderRead(1, kBLeft)))).code == AgentConditionCode::absent);
    RemoveAll(with_condition);
    RemoveAll(neither);
}

// ---------------------------------------------------------------------------------------------------------------------
// S in the order of the picture.
// ---------------------------------------------------------------------------------------------------------------------
void ViewMapsInSlots() {
    using synthetic_live_view_maps::SameMap;
    const auto synthetic = synthetic_live_view_maps::SyntheticD810Maps(kFrameWidth, kFrameHeight);
    // The two cameras' S differ, so a mix-up cannot pass.
    CHECK(!SameMap(synthetic.camera_a, synthetic.camera_b));
    const auto today = LiveViewMapsInSlots(kToday, kFrameWidth, kFrameHeight, &synthetic);
    CHECK(SameMap(today.camera_a, synthetic.camera_a) && SameMap(today.camera_b, synthetic.camera_b));
    // S of each body goes to the slot of the side where that body stands: B left puts B's S in the first slot.
    const auto swapped = LiveViewMapsInSlots(kBLeft, kFrameWidth, kFrameHeight, &synthetic);
    CHECK(SameMap(swapped.camera_a, synthetic.camera_b) && SameMap(swapped.camera_b, synthetic.camera_a));
    // A turn of both cameras by two does not move S between the slots (the sides decide it, not the turns).
    const auto turned = m2::PlacementOfMountOrientation(m2::MountOrientation::rotated_180);
    const auto turned_slots = LiveViewMapsInSlots(turned, kFrameWidth, kFrameHeight, &synthetic);
    CHECK(SameMap(turned_slots.camera_a, synthetic.camera_a) && SameMap(turned_slots.camera_b, synthetic.camera_b));
    const auto turned_swapped = LiveViewMapsInSlots(m2::SwapSides(turned), kFrameWidth, kFrameHeight, &synthetic);
    CHECK(SameMap(turned_swapped.camera_a, synthetic.camera_b) && SameMap(turned_swapped.camera_b, synthetic.camera_a));
    CHECK(swapped.source == synthetic.source);
}

// ---------------------------------------------------------------------------------------------------------------------
// The session.
// ---------------------------------------------------------------------------------------------------------------------
void TodaysPlacementSaysNothing(const fs::path& folder) {
    ClearLog();
    WriterLog writes;
    auto agent = MakeAgent(folder, {}, writes.Writer());
    const auto picture = StartAndDraw(*agent);
    CHECK(picture.has_value());
    const auto view = agent->session.RigView();
    CHECK(view.placement == kToday && view.calibrated && !view.uncovered && !view.record_unreadable && view.serial == 1);
    CHECK(!LogHasLine("C rig_layout"));          // no new line at the start with today's placement
    CHECK(writes.Count() == 0);                    // nothing is written at the start
    StopAndWait(*agent);
    CHECK(writes.Count() == 0 && !LogHasLine("C rig_layout"));
}

// The start of Live with the condition's own placement, today's (P0) and both cameras turned 180 degrees (P2), is the start of stage 1 of #463:
// the lines of the start and what is sent to the bodies are the same bytes. The expected lines are written with stage 1's expressions: the tag of
// the condition file, the frames reduced and turned by the one mount orientation, and the plan of the form that takes one MountOrientation. The
// estimate line and the line of the cameras are the stage 2 host tests' own expectations. Nothing random, no time and no number of a stop record
// is compared (none of them is in these lines).
void StartOfP0AndP2IsStageOne(const fs::path& normal, const fs::path& turned) {
    for (const bool rotated : {false, true}) {
        const auto& folder = rotated ? turned : normal;
        const auto mount = rotated ? m2::MountOrientation::rotated_180 : m2::MountOrientation::normal;
        const std::string said = rotated ? "P2" : "P0";
        ClearLog();
        {
            std::lock_guard lock(world.made_mutex);
            world.made.clear();
        }
        const int discovered = world.discover_calls.load(), made = world.cameras_made.load();
        WriterLog writes;
        auto agent = MakeAgent(folder, {}, writes.Writer());
        const auto picture = StartAndDraw(*agent);
        Expect(picture.has_value(), said + ": a picture is drawn");
        const auto lines = LogCopy();
        const auto count = [&](const std::string& expected) {
            return std::count(lines.begin(), lines.end(), expected);
        };
        const auto index_of = [&](const std::string& expected) {
            return std::find(lines.begin(), lines.end(), expected) - lines.begin();
        };

        // The condition line: the tag is the first eight hex digits of the SHA-256 of the condition file in force. The development tool of
        // MakeSettings writes the condition as revision r000001 in the revisions folder (fixed_composite_tool_v3.hpp), and the reader of the
        // settings takes the newest revision of that chain; no file is written under the name of AgentConditionFile itself.
        const auto revisions = folder / std::string(m2::kFixedCompositeRevisionFolderName);
        std::size_t revision_count = 0;
        for (const auto& entry : fs::directory_iterator(revisions)) revision_count += entry.is_regular_file() ? 1U : 0U;
        Expect(revision_count == 1U, said + ": the settings folder holds one revision of the condition");
        Expect(!fs::exists(AgentConditionFile(folder)), said + ": no condition file stands beside the revisions");
        const auto file = ReadAll(revisions / m2::FixedCompositeRevisionFileName(1));
        Expect(!file.empty(), said + ": the revision in force is read");
        const std::string condition_line = "C agent_condition result=read condition_tag=" +
            AgentConditionTag(kHash(std::vector<unsigned char>(file.begin(), file.end()))) + " quality_accepted=0";
        const std::string estimate_line = "C agent_live_estimate live_enabled=0 estimate_asked=0 placement_serial=1 quality_accepted=0";
        const std::string cameras_line = "live_session_started cameras=2";
        // The plan line as stage 1 wrote it: the size of the reduced frame after the one mount orientation, and the plan of that orientation.
        LiveFramePixels a{kFrameWidth, kFrameHeight, {}}, b{kFrameWidth, kFrameHeight, {}};
        {
            std::lock_guard lock(world.mutex);
            a.bytes.assign(world.a.bytes.begin(), world.a.bytes.end());
            b.bytes.assign(world.b.bytes.begin(), world.b.bytes.end());
        }
        const auto reduced = ReduceLivePair(a, b, mount);
        const auto source = LoadFixedPreviewSource(AgentConditionFile(folder), kHash);
        const auto choice = ChooseLiveComposite(source, mount, reduced.view_width, reduced.view_height, nullptr);
        std::string plan_line = "C agent_composite_plan width=" + std::to_string(reduced.view_width) + " height=" + std::to_string(reduced.view_height) +
            " mode=" + (choice.mode == PreviewCMode::fixed_composite ? "fixed-composite" : "unavailable");
        if (choice.mode == PreviewCMode::fixed_composite) plan_line += " " + LiveViewMapLogFields(choice.plan.view_maps);
        plan_line = AgentShortHashes(plan_line + " quality_accepted=0");

        Expect(count(condition_line) == 1, said + ": the condition line of stage 1: " + condition_line);
        Expect(count(estimate_line) == 1, said + ": the estimate line of stage 1");
        Expect(index_of(condition_line) < index_of(estimate_line), said + ": the condition line comes before the estimate line");
        Expect(count(cameras_line) == 1, said + ": the line of the cameras of stage 1");
        Expect(choice.mode == PreviewCMode::fixed_composite && count(plan_line) == 1, said + ": the plan line of stage 1: " + plan_line);
        // With the condition's own placement the start says nothing of the placement or of the turns, and every plan line is stage 1's.
        for (const auto& line : lines) {
            Expect(line.find("C rig_layout") == std::string::npos && line.find("rig_left_turns") == std::string::npos &&
                       line.find("provisional") == std::string::npos,
                said + ": no line of the placement at the start: " + line);
            if (line.rfind("C agent_composite_plan", 0) == 0 && line != plan_line) Expect(false, said + ": a plan line that is not stage 1's: " + line);
        }

        // What was sent to the bodies: one look for the bodies, then camera A and camera B opened on their own bodies, in that order; nothing
        // is written.
        Expect(world.discover_calls.load() - discovered == 1, said + ": the bodies are looked for once");
        Expect(world.cameras_made.load() - made == 2, said + ": two cameras are made");
        {
            std::lock_guard lock(world.made_mutex);
            const std::vector<std::pair<std::string, std::wstring>> expected{{"CAM-A", world.body_a}, {"CAM-B", world.body_b}};
            Expect(world.made == expected, said + ": camera A on body A, then camera B on body B");
        }
        const auto state = State(*agent);
        Expect(state.cameras.size() == 2 && state.cameras[0].alias == "CAM-A" && state.cameras[1].alias == "CAM-B", said + ": the cameras of the state");
        Expect(writes.Count() == 0, said + ": nothing is written at the start");
        const auto view = agent->session.RigView();
        Expect(view.calibrated && !view.uncovered && !view.record_unreadable, said + ": the condition's own placement is calibrated");
        StopAndWait(*agent);
    }
}

void RecordedPlacementDrawsInItsOrder(const fs::path& folder) {
    ClearLog();
    const auto record = ReadAgentRigRecord(ReaderOf(FolderRead(1, kBLeft)));
    const auto expected = ReadAgentCondition(folder, kHash, record, std::nullopt, Maker());
    WriterLog writes;
    auto agent = MakeAgent(folder, ReaderOf(FolderRead(1, kBLeft)), writes.Writer());
    CHECK(Press(*agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    const auto view = agent->session.RigView();
    CHECK(view.placement == kBLeft && view.serial == 1 && !view.record_unreadable);
    CHECK(PumpUntil(*agent, [&] { return LogHas("C agent_condition result="); }, 20000));
    CHECK(LogHasLine("C rig_layout rig_left=CAM-B"));
    CHECK(writes.Count() == 0);
    if (expected.Read()) {
        CHECK(!view.calibrated);
        const auto picture = [&] {
            std::optional<WpdAgentV2CompositeFramePayload> out;
            PumpUntil(*agent, [&] {
                out = CompositeFrame(*agent);
                return out && out->placement_serial == State(*agent).placement.serial;
            }, 30000);
            return out;
        }();
        CHECK(picture.has_value());
        if (picture) {
            // The picture the preview's functions draw from the two frames in the order of the placement (the frame of B first), with S in that order.
            LiveFramePixels left{kFrameWidth, kFrameHeight, {}}, right{kFrameWidth, kFrameHeight, {}};
            {
                std::lock_guard lock(world.mutex);
                left.bytes.assign(world.b.bytes.begin(), world.b.bytes.end());
                right.bytes.assign(world.a.bytes.begin(), world.a.bytes.end());
            }
            const auto reduced = ReduceLivePair(left, right, expected.mount);
            const auto maps = LiveViewMapsInSlots(expected.rig.placement, reduced.view_width, reduced.view_height, nullptr);
            const auto choice = ChooseLiveComposite(expected.source, expected.mount, reduced.view_width, reduced.view_height, &maps);
            if (choice.mode == PreviewCMode::fixed_composite) {
                const auto frame = DrawLiveComposite(choice, reduced.a, reduced.b);
                CHECK(frame.outcome == LiveCompositeOutcome::drawn && ShaOfFakeJpeg(picture->jpeg) == PixelsSha(frame.pixels));
            }
        }
    } else {
        // No composite for the placement: the cameras run, the composite says why, and nothing was drawn.
        CHECK(expected.code == AgentConditionCode::layout_uncovered);
        const auto state = State(*agent);
        CHECK(state.cameras.size() == 2 && state.cameras[0].state != WpdAgentCameraState::Failed && state.cameras[1].state != WpdAgentCameraState::Failed);
        CHECK(LogHas("C agent_condition result=layout-uncovered"));
    }
    StopAndWait(*agent);
    CHECK(writes.Count() == 0);
}

void UnreadableRecordDoesNotStopTheCameras(const fs::path& folder) {
    ClearLog();
    WriterLog writes;
    auto agent = MakeAgent(folder, ReaderOf(FolderUnreadable(2)), writes.Writer());
    const auto picture = StartAndDraw(*agent);
    CHECK(picture.has_value());   // the condition's own placement is drawn
    const auto view = agent->session.RigView();
    CHECK(view.placement == kToday && view.record_unreadable && view.calibrated);
    CHECK(LogHas("record=unreadable"));
    CHECK(writes.Count() == 0);
    // A record that could not be read is not written over: the change is kept in memory only.
    const auto change = agent->session.ChangeRigLayout(m2::SwapSides(view.placement));
    CHECK(!change.saved && writes.Count() == 0 && agent->session.RigView().placement == kBLeft);
    StopAndWait(*agent);
}

void ChangeOfThePlacement(const fs::path& folder) {
    ClearLog();
    WriterLog writes;
    auto agent = MakeAgent(folder, {}, writes.Writer());
    const auto first = StartAndDraw(*agent);
    CHECK(first.has_value());
    const auto serial_before = State(*agent).placement.serial;
    const int discovered = world.discover_calls.load(), made = world.cameras_made.load();
    const auto view = agent->session.RigView();
    CHECK(view.serial == 1 && view.placement == kToday);
    CHECK(!LogHas("reference_camera=CAM-B"));   // today's placement: the position line names CAM-A as the reference

    const auto change = agent->session.ChangeRigLayout(m2::SwapSides(view.placement));
    CHECK(change.saved && change.number == 1 && change.serial == 2);
    CHECK(writes.Count() == 1);
    if (writes.Count() == 1) {
        std::lock_guard lock(writes.mutex);
        CHECK(writes.calls[0].first == 1);
        const auto parsed = m2::ParseRigLayoutRecord(writes.calls[0].second);
        CHECK(parsed.sequence == 1 && parsed.placement == kBLeft);
    }
    CHECK(agent->session.RigView().placement == kBLeft && agent->session.RigView().serial == 2);
    CHECK(LogHas("C rig_layout_changed rig_left=CAM-B rig_left_turns=0 rig_right=CAM-A rig_right_turns=0 number=1 serial=2"));
    // The lanes began again with the new placement; the serial of P goes on from a larger number (a press made against the picture before is stale).
    const auto expected = ReadAgentCondition(folder, kHash, {}, kBLeft, Maker());
    CHECK(PumpUntil(*agent, [&] { return LogHasLine("C rig_layout ") || expected.code == AgentConditionCode::read; }, 20000));
    if (expected.Read()) {
        const auto after = [&] {
            std::optional<WpdAgentV2CompositeFramePayload> out;
            PumpUntil(*agent, [&] {
                out = CompositeFrame(*agent);
                return out && out->placement_serial > serial_before;
            }, 30000);
            return out;
        }();
        CHECK(after.has_value() && after->placement_serial > serial_before);
        // The live log's position line names the cameras of the placement that is drawn: the left one (CAM-B) is the reference, as the
        // capture report says it. This goes through the session's own setup of the runtime (LiveRuntimeSetup::rig_placement).
        CHECK(PumpUntil(*agent, [&] { return LogHas(" drawn=1 reference_camera=CAM-B target_camera=CAM-A"); }, 10000));
    }
    // The swap back: the second record is the next number, and N itself is drawn again.
    const auto back = agent->session.ChangeRigLayout(m2::SwapSides(agent->session.RigView().placement));
    CHECK(back.saved && back.number == 2 && back.serial == 3 && writes.Count() == 2);
    CHECK(agent->session.RigView().placement == kToday && agent->session.RigView().calibrated);
    // The changes sent nothing to a body: no body was looked for and no camera was made after the first draw.
    CHECK(world.discover_calls.load() == discovered && world.cameras_made.load() == made);
    StopAndWait(*agent);
}

// A placement that could not be drawn leaves no lane. The change back reads the condition again as a start of Live does, so N is drawn again
// without stopping Live (#463).
void ChangeBackFromAPlacementThatCannotBeDrawn(const fs::path& folder) {
    ClearLog();
    // No maker (the standard Agent build): a placement that is not N's cannot be drawn.
    auto agent = std::make_unique<Agent>(Boundaries(folder));
    const auto first = StartAndDraw(*agent);
    CHECK(first.has_value());
    if (!first) return;
    (void)agent->session.ChangeRigLayout(kBLeft);
    const auto uncovered = agent->session.ConditionInForce();
    CHECK(uncovered && uncovered->code == AgentConditionCode::layout_uncovered);
    // A placement that cannot be drawn is said only after the condition of the settings folder was read (its SHA-256 is kept), so a calibration
    // for another placement stands behind it: that is what lets the line of rigLayout say that putting the placement back brings the picture back.
    CHECK(uncovered && uncovered->sha256.size() == 64U && !uncovered->rig.refusal.empty());
    CHECK(agent->session.RigView().uncovered && !agent->session.LanesRunning());
    (void)agent->session.ChangeRigLayout(kToday);
    const auto back = agent->session.ConditionInForce();
    CHECK(back && back->Read() && back->rig.placement == kToday && !back->rig.provisional);
    const auto view = agent->session.RigView();
    CHECK(view.placement == kToday && view.calibrated && !view.uncovered);
    CHECK(agent->session.LanesRunning());
    CHECK(PumpUntil(*agent, [&] { return CompositeFrame(*agent).has_value(); }, 30000));
    StopAndWait(*agent);
}

// Stage 2 of #463: each of the twelve placements, changed to as a press of the placement changes it, is remembered with the counts of each
// side, turns the pictures by those counts, and is not calibrated unless it is the condition's own: the condition in force is the provisional
// one, or none can be drawn and the placement says so. The change back to the condition's placement reads N again. A change looks for no
// body and makes no camera.
void TwelvePlacementsByChange(const fs::path& folder) {
    ClearLog();
    WriterLog writes;
    auto agent = MakeAgent(folder, {}, writes.Writer());
    const auto first = StartAndDraw(*agent);
    CHECK(first.has_value());
    if (!first) return;
    const int discovered = world.discover_calls.load(), made = world.cameras_made.load();
    std::uint64_t serial = agent->session.RigView().serial;
    for (std::size_t index = 0; index < kTwelvePlacements.size(); ++index) {
        const auto& target = kTwelvePlacements[index];
        const std::string said = "placement [" + std::to_string(index) + "]";
        const auto change = agent->session.ChangeRigLayout(target);
        Expect(change.saved && change.number == index + 1 && change.serial == serial + 1,
            said + ": the record is written with the next number and the serial moves by one");
        serial = change.serial;
        {
            std::lock_guard lock(writes.mutex);
            Expect(writes.calls.size() == index + 1, said + ": one record per change");
            if (!writes.calls.empty()) {
                const auto parsed = m2::ParseRigLayoutRecord(writes.calls.back().second);
                Expect(parsed.placement == target, said + ": the record holds the sides and the count of each");
            }
        }
        Expect(LogHas(m2::RigLayoutLogFields(target) + " number=" + std::to_string(index + 1)), said + ": the change is logged with each side's count");
        const auto view = agent->session.RigView();
        Expect(view.placement == target && view.serial == serial, said + ": the view says the placement and its serial");
        const auto condition = agent->session.ConditionInForce();
        Expect(condition.has_value(), said + ": a condition is in force");
        if (!condition) continue;
        Expect(condition->turns == m2::SideTurnsOf(target), said + ": the pictures are turned by the count of each side");
        if (target == kToday) {
            Expect(view.calibrated && condition->Read() && !condition->rig.provisional, said + ": the condition's own placement is calibrated");
        } else {
            Expect(!view.calibrated, said + ": a placement that is not the condition's own is not calibrated");
            Expect((condition->Read() && condition->rig.provisional && !view.uncovered) ||
                       (condition->code == AgentConditionCode::layout_uncovered && view.uncovered),
                said + ": the provisional condition is drawn, or none can be drawn and the placement says so");
            // A placement that cannot be drawn always has the condition of the settings folder behind it (read, so its SHA-256 is kept).
            if (view.uncovered) Expect(condition->sha256.size() == 64U, said + ": a placement that cannot be drawn has a calibration behind it");
        }
    }
    Expect(LogHas("rig_left=CAM-B rig_left_turns=1 rig_right=CAM-A rig_right_turns=3"), "the log of placement [10] says each side's own count");
    (void)agent->session.ChangeRigLayout(kToday);
    const auto back = agent->session.ConditionInForce();
    CHECK(back && back->Read() && !back->rig.provisional && back->turns == m2::SideTurns{});
    CHECK(agent->session.RigView().calibrated && !agent->session.RigView().uncovered);
    CHECK(world.discover_calls.load() == discovered && world.cameras_made.load() == made);
    StopAndWait(*agent);
}

void FailedWriteKeepsThePlacementInMemory(const fs::path& folder) {
    WriterLog writes;
    writes.result = false;
    auto agent = MakeAgent(folder, {}, writes.Writer());
    const auto change = agent->session.ChangeRigLayout(kBLeft);
    CHECK(!change.saved && change.number == 0 && change.serial == 2 && writes.Count() == 1);
    CHECK(agent->session.RigView().placement == kBLeft && agent->session.RigView().serial == 2);
    // Nothing writes it again by itself (a read of the view, a start of Live).
    (void)agent->session.RigView();
    CHECK(Press(*agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(PumpUntil(*agent, [&] { return LogHas("C agent_condition result="); }, 20000));
    CHECK(writes.Count() == 1);
    StopAndWait(*agent);
    // A writer that throws is a failure too.
    auto throwing = MakeAgent(folder, {}, [](std::uint32_t, const std::string&) -> bool { throw std::runtime_error("a path"); });
    const auto thrown = throwing->session.ChangeRigLayout(kBLeft);
    CHECK(!thrown.saved && throwing->session.RigView().placement == kBLeft);
    // No writer: the same, and the log has the change.
    auto none = MakeAgent(folder);
    CHECK(!none->session.ChangeRigLayout(kBLeft).saved && none->session.RigView().placement == kBLeft);
}

// #464 M-2: a write of record 2 that stopped part way left l000002.json.<tag>.partial beside l000001.json. The store skips the leftover and
// reads record 1 (rig_layout_store_tests.cpp, TestLeftoverPartialDoesNotStopTheNextWrite), so the reader of the Agent answers `read` with
// number 1, as it is given here. The record is not unreadable, so a press still writes: the next record is number 2, and the one after is 3.
// This program does not link the store; the store's own answer for that folder is fixed by the store's test.
void LeftoverPartialStillLetsAPressWrite(const fs::path& folder) {
    ClearLog();
    WriterLog writes;
    auto agent = MakeAgent(folder, ReaderOf(FolderRead(1, kToday)), writes.Writer());
    const auto view = agent->session.RigView();
    CHECK(view.placement == kToday && !view.record_unreadable);
    const auto change = agent->session.ChangeRigLayout(kBLeft);
    CHECK(change.saved && change.number == 2 && writes.Count() == 1);
    if (writes.Count() == 1) {
        std::lock_guard lock(writes.mutex);
        CHECK(writes.calls[0].first == 2);
        const auto parsed = m2::ParseRigLayoutRecord(writes.calls[0].second);
        CHECK(parsed.sequence == 2 && parsed.placement == kBLeft);
    }
    CHECK(!agent->session.RigView().record_unreadable && agent->session.RigView().placement == kBLeft);
    const auto back = agent->session.ChangeRigLayout(kToday);
    CHECK(back.saved && back.number == 3 && writes.Count() == 2);
}

void ReadingTheViewChangesNothing(const fs::path& folder) {
    // A read of the placement sends and writes nothing: the view is the same before and after a state read.
    auto agent = MakeAgent(folder);
    const auto before = agent->session.RigView();
    (void)State(*agent);
    const auto after = agent->session.RigView();
    CHECK(before.placement == after.placement && before.serial == after.serial);
}

// What a capture froze keeps the placement it froze, and a press made against the picture before a change is stale afterwards (#463, M4 and the
// serial of the press). The frozen view carries its own copy of the condition, so a later change of the placement does not reach a capture that is
// already running; the capture reports the placement of the press.
void FrozenViewKeepsThePlacementAndTheOldSerialIsStale(const fs::path& folder) {
    ClearLog();
    WriterLog writes;
    auto agent = MakeAgent(folder, {}, writes.Writer());
    const auto picture = StartAndDraw(*agent);
    CHECK(picture.has_value());
    if (!picture) return;
    const auto seen = picture->placement_serial;
    CHECK(PumpUntil(*agent, [&] { return agent->session.CanFreezeStillView(); }, 30000));
    auto frozen = agent->session.FreezeStillView(seen);
    CHECK(frozen.has_value());
    if (frozen) {
        CHECK(frozen->condition.rig.placement == kToday);
        if (frozen->runtime) frozen->runtime->EndCapture();
        const auto frozen_placement = frozen->condition.rig.placement;
        const auto change = agent->session.ChangeRigLayout(m2::SwapSides(agent->session.RigView().placement));
        CHECK(change.saved && writes.Count() == 1);
        // The copy of the condition that the capture holds is not the live one: it still says the placement of the press.
        CHECK(frozen->condition.rig.placement == frozen_placement && frozen->condition.rig.placement == kToday);
        CHECK(agent->session.RigView().placement == kBLeft);
        // A press that was made against the picture before the change is stale after it, whatever the new picture is.
        CHECK(!agent->session.FreezeStillView(seen).has_value());
    }
    StopAndWait(*agent);
}

// ---------------------------------------------------------------------------------------------------------------------
// A swapped placement is the same for the window and the Agent. The window reads the placement through its one call of the boundary reader
// (ReadWindowRig); the Agent reads it with the reader it is built on (ReadAgentRigRecord, ReadAgentCondition). From the same condition, the same
// record and the same maker they give the same placement, the same drawn condition and the same plan, and without a record both give today's
// placement, the condition file itself.
// ---------------------------------------------------------------------------------------------------------------------
void SwappedLayoutIsTheSameForTheWindowAndTheAgent() {
    const auto folder = MakeSettings("rig-swapped", false, kRegion);
    const auto with_record = ReaderOf(FolderRead(1, kBLeft));

    const auto window = ReadWindowRig(folder, kHash, with_record, Maker());
    const auto agent = ReadAgentCondition(folder, kHash, ReadAgentRigRecord(with_record), std::nullopt, Maker());
    CHECK(window.condition.code == agent.code);
    CHECK(window.condition.rig.placement == kBLeft && agent.rig.placement == kBLeft && window.placement == kBLeft);
    CHECK(window.condition.sha256 == agent.sha256 && window.condition.rig.drawing_sha256 == agent.rig.drawing_sha256);
    CHECK(window.condition.camera_order == agent.camera_order);
    if (window.condition.Read() && agent.Read()) {
        CHECK(window.Provisional() && agent.rig.provisional);
        CHECK(window.condition.rig.drawing_sha256 != window.condition.sha256);
        CHECK(window.condition.camera_order.has_value() && *window.condition.camera_order == std::vector<std::string>({"CAM-B", "CAM-A"}));
        const auto of_window = PlanFixedPreviewV3(*window.condition.source.loaded_v3, window.condition.mount, 400, 267);
        const auto of_agent = PlanFixedPreviewV3(*agent.source.loaded_v3, agent.mount, 400, 267);
        CHECK(!of_window.skip && !of_agent.skip);
        CHECK(of_window.view_width == of_agent.view_width && of_window.view_height == of_agent.view_height);
        CHECK(of_window.view.seam_column == of_agent.view.seam_column && of_window.capture_seam_column == of_agent.capture_seam_column);
        CHECK(of_window.output_width == of_agent.output_width && of_window.output_height == of_agent.output_height);
    } else {
        // No composite for the placement on either side: both say layout_uncovered and draw nothing.
        CHECK(window.condition.code == AgentConditionCode::layout_uncovered && !window.condition.source.loaded_v3 && !agent.source.loaded_v3);
    }

    // #464 H-2: what a caller that gives no placement and the Agent draw, not only the plans. Such a caller gives the frames with CAM-A at the
    // left (LiveCompositeChoice::Refresh without a placement; the development window gives its placement since the arrangement of
    // wpd_window_rig_read.hpp, and is held to the Agent in live_composite_frame_tests.cpp); the Agent gives the frames in the order of its
    // placement and the placement with them. The world's two frames stand for CAM-A's and CAM-B's.
    LiveFramePixels frame_a{kFrameWidth, kFrameHeight, {}}, frame_b{kFrameWidth, kFrameHeight, {}};
    {
        std::lock_guard lock(world.mutex);
        frame_a.bytes.assign(world.a.bytes.begin(), world.a.bytes.end());
        frame_b.bytes.assign(world.b.bytes.begin(), world.b.bytes.end());
    }
    const auto a_left = ReduceLivePair(frame_a, frame_b, m2::MountOrientation::normal);
    const auto b_left = ReduceLivePair(frame_b, frame_a, m2::SideTurnsOf(kBLeft));
    {
        // The condition file of the folder as a record v4 that puts CAM-B at the left with both cameras at 0 (the refusal reads the placement of the
        // record only, so the cameras of the profile do not matter here).
        auto source = LoadFixedPreviewSource(AgentConditionFile(folder), kHash);
        CHECK(source.loaded_v3.has_value());
        if (source.loaded_v3) {
            source.loaded_v3->condition.orientation = m2::MountOrientation::normal;
            source.loaded_v3->condition.placement = kBLeft;
            CHECK(LiveConditionPutsCameraBLeft(source));
            // The window's call: refused before any plan is made, the reason is orientation_differs and the detail names the placement.
            LiveCompositeChoice window_way;
            CHECK(window_way.Refresh(source, m2::MountOrientation::normal, a_left.view_width, a_left.view_height));
            CHECK(window_way.choice && IsLiveCompositePlacementRefusal(*window_way.choice));
            if (window_way.choice) {
                CHECK(window_way.choice->mode == PreviewCMode::unavailable && window_way.choice->plan.skip == m2::FixedCompositeSkip::orientation_differs);
                CHECK(!window_way.choice->plan.live && !window_way.choice->plan.mapped);   // nothing to bake and nothing to estimate on
                const auto drawn = DrawLiveComposite(*window_way.choice, a_left.a, a_left.b);
                CHECK(drawn.outcome == LiveCompositeOutcome::unavailable && drawn.pixels.bytes.empty());
                CHECK(drawn.skip == m2::FixedCompositeSkip::orientation_differs);
                CHECK(drawn.text == LiveCompositeUtf8Of(FixedPreviewUnavailableText(m2::FixedCompositeSkip::orientation_differs)));
            }
            CHECK(!window_way.Refresh(source, m2::MountOrientation::normal, a_left.view_width, a_left.view_height));   // kept for the same size
            // The same through the form with the counts by side, and through ChooseLiveComposite without S.
            LiveCompositeChoice window_turns;
            CHECK(window_turns.Refresh(source, m2::SideTurns{}, a_left.view_width, a_left.view_height));
            CHECK(window_turns.choice && IsLiveCompositePlacementRefusal(*window_turns.choice));
            CHECK(IsLiveCompositePlacementRefusal(ChooseLiveComposite(source, m2::MountOrientation::normal, a_left.view_width, a_left.view_height, nullptr)));
            CHECK(IsLiveCompositePlacementRefusal(ChooseLiveComposite(source, m2::SideTurns{}, a_left.view_width, a_left.view_height, nullptr)));
            // Given S but no placement (a test's or a host's own S): still refused by the choice.
            const auto nominal = LiveViewMapsFor(a_left.view_width, a_left.view_height);
            LiveCompositeChoice given_maps;
            CHECK(given_maps.Refresh(source, m2::SideTurns{}, a_left.view_width, a_left.view_height, &nominal));
            CHECK(given_maps.choice && IsLiveCompositePlacementRefusal(*given_maps.choice));
            // The Agent's call with the placement is not refused by it.
            LiveCompositeChoice agent_way;
            CHECK(agent_way.Refresh(source, m2::SideTurnsOf(kBLeft), b_left.view_width, b_left.view_height, nullptr, &kBLeft));
            CHECK(agent_way.choice && !IsLiveCompositePlacementRefusal(*agent_way.choice));
        }
    }
    if (agent.Read()) {
        // The condition that the Agent draws for CAM-B at the left (the provisional one): the Agent's way draws as it did, the window's way is refused.
        CHECK(LiveConditionPutsCameraBLeft(agent.source));
        const auto in_slots = LiveViewMapsInSlots(kBLeft, b_left.view_width, b_left.view_height, nullptr);
        const auto direct = ChooseLiveComposite(agent.source, m2::SideTurnsOf(kBLeft), b_left.view_width, b_left.view_height, &in_slots);
        LiveCompositeChoice agent_way;
        CHECK(agent_way.Refresh(agent.source, m2::SideTurnsOf(kBLeft), b_left.view_width, b_left.view_height, nullptr, &kBLeft));
        CHECK(agent_way.choice && !IsLiveCompositePlacementRefusal(*agent_way.choice) && agent_way.choice->mode == direct.mode);
        if (agent_way.choice && direct.mode == PreviewCMode::fixed_composite) {
            const auto by_agent = DrawLiveComposite(*agent_way.choice, b_left.a, b_left.b);
            const auto by_direct = DrawLiveComposite(direct, b_left.a, b_left.b);
            CHECK(by_agent.outcome == LiveCompositeOutcome::drawn && by_agent.pixels.bytes == by_direct.pixels.bytes);
        }
        LiveCompositeChoice window_way;
        CHECK(window_way.Refresh(agent.source, m2::MountOrientation::normal, a_left.view_width, a_left.view_height));
        CHECK(window_way.choice && IsLiveCompositePlacementRefusal(*window_way.choice));
    }
    {
        // Today's condition: the window's call and the Agent's call give the same choice and the same picture, and neither is the refusal.
        const auto today = LoadFixedPreviewSource(AgentConditionFile(folder), kHash);
        CHECK(!LiveConditionPutsCameraBLeft(today));
        LiveCompositeChoice window_way, agent_way;
        CHECK(window_way.Refresh(today, m2::MountOrientation::normal, a_left.view_width, a_left.view_height));
        CHECK(agent_way.Refresh(today, m2::SideTurns{}, a_left.view_width, a_left.view_height, nullptr, &kToday));
        CHECK(window_way.choice && agent_way.choice);
        if (window_way.choice && agent_way.choice) {
            CHECK(!IsLiveCompositePlacementRefusal(*window_way.choice) && !IsLiveCompositePlacementRefusal(*agent_way.choice));
            CHECK(window_way.choice->mode == PreviewCMode::fixed_composite && agent_way.choice->mode == PreviewCMode::fixed_composite);
            const auto by_window = DrawLiveComposite(*window_way.choice, a_left.a, a_left.b);
            const auto by_agent = DrawLiveComposite(*agent_way.choice, a_left.a, a_left.b);
            CHECK(by_window.outcome == LiveCompositeOutcome::drawn && by_agent.outcome == LiveCompositeOutcome::drawn);
            CHECK(by_window.pixels.bytes == by_agent.pixels.bytes && by_window.seam_column == by_agent.seam_column);
        }
    }

    // The words of the window follow the placement; for today's they are the words it has always had.
    CHECK(WindowCameraHeading(kBLeft, 0) == "CAM-A（右）" && WindowCameraHeading(kBLeft, 1) == "CAM-B（左）");
    CHECK(WindowCameraHeading(kToday, 0) == "CAM-A（左）" && WindowCameraHeading(kToday, 1) == "CAM-B（右）");

    // No record, or no reader: today's placement, the condition file itself, and the same for both sides.
    for (const auto& reader : {AgentRigLayoutReader{}, ReaderOf(AgentRigLayoutFolder{})}) {
        const auto window_none = ReadWindowRig(folder, kHash, reader, Maker());
        const auto agent_none = ReadAgentCondition(folder, kHash, ReadAgentRigRecord(reader), std::nullopt, Maker());
        CHECK(window_none.condition.Read() && agent_none.Read());
        CHECK(window_none.placement == kToday && agent_none.rig.placement == kToday);
        CHECK(!window_none.Provisional() && !agent_none.rig.provisional);
        CHECK(window_none.condition.rig.drawing_sha256 == window_none.condition.sha256 && agent_none.rig.drawing_sha256 == agent_none.sha256);
    }
    RemoveAll(folder);
}

// #465 Q2 (L-3): a change to a placement that the condition was not calibrated for is said not calibrated. A calibration then writes the
// condition for that placement while Live is stopped: the view keeps the condition it read until it is told to forget it
// (ForgetRigCondition), and then says the placement calibrated, with no start of Live, no body looked for, no camera made and nothing
// written. The serial of the placement does not move.
void ViewFollowsANewConditionWithoutAStartOfLive(const fs::path& normal, const fs::path& turned) {
    ClearLog();
    const auto own = ReadAgentCondition(turned, kHash);
    CHECK(own.Read() && !own.rig.provisional && !(own.rig.placement == kToday));
    if (!own.Read() || own.rig.placement == kToday) return;
    const auto target = own.rig.placement;
    const auto folder = NewFolder("rig-new-condition");
    CopyFolder(normal, folder);
    WriterLog writes;
    auto agent = MakeAgent(folder, {}, writes.Writer());
    const auto first = StartAndDraw(*agent);
    CHECK(first.has_value());
    if (!first) {
        StopAndWait(*agent);
        RemoveAll(folder);
        return;
    }
    const auto change = agent->session.ChangeRigLayout(target);
    CHECK(change.saved && writes.Count() == 1);
    StopAndWait(*agent);
    const auto before = agent->session.RigView();
    CHECK(before.placement == target && !before.calibrated);
    const int discovered = world.discover_calls.load(), made = world.cameras_made.load();

    // The calibration writes the condition for the placement now (here: the files of the folder whose own placement it is).
    CopyFolder(turned, folder);
    CHECK(!agent->session.RigView().calibrated);   // the condition the session read is still said until it is forgotten
    agent->session.ForgetRigCondition();
    const auto after = agent->session.RigView();
    CHECK(after.placement == target && after.calibrated && !after.uncovered && after.serial == before.serial);
    CHECK(agent->session.RigView().calibrated);    // a second read says the same, from the condition read once
    // Nothing was started, looked for, made or written.
    CHECK(world.discover_calls.load() == discovered && world.cameras_made.load() == made);
    CHECK(writes.Count() == 1 && !agent->session.LanesRunning());
    const auto state = State(*agent);
    CHECK(std::ranges::none_of(state.cameras, [](const auto& camera) { return camera.state == WpdAgentCameraState::Live; }));
    RemoveAll(folder);
}
}  // namespace

int main(int argc, char* argv[]) {
    try {
        if (argc != 3) throw std::invalid_argument("expected the repository root and the shared rig profile v2 fixture folder");
        const fs::path fixtures = argv[2];
        profile_path = fixtures / "calibrated-draft.json";
        if (ReadAll(profile_path).empty()) throw std::runtime_error("fixture profile is missing");
        const auto step = [](const char* name) { std::cerr << "[" << name << "]" << std::endl; };
        const auto normal = MakeSettings("rig-normal", false, kRegion);
        const auto turned = MakeSettings("rig-turned", true, kRegion);
        step("the judgement of the press");
        PressJudgement();
        step("the reader of the record");
        RecordReader();
        step("S in the order of the picture");
        ViewMapsInSlots();
        step("the condition follows the placement");
        ConditionFollowsThePlacement(normal);
        step("the mount file is read only without a condition");
        MountFileIsReadOnlyWithoutCondition();
        step("today's placement says nothing");
        TodaysPlacementSaysNothing(normal);
        step("the start of P0 and P2 is stage 1's");
        StartOfP0AndP2IsStageOne(normal, turned);
        step("a recorded placement draws in its order");
        RecordedPlacementDrawsInItsOrder(normal);
        step("an unreadable record does not stop the cameras");
        UnreadableRecordDoesNotStopTheCameras(normal);
        step("a change of the placement");
        ChangeOfThePlacement(normal);
        step("the change back from a placement that cannot be drawn");
        ChangeBackFromAPlacementThatCannotBeDrawn(normal);
        step("the twelve placements by a change");
        TwelvePlacementsByChange(normal);
        step("a failed write keeps the placement in memory");
        FailedWriteKeepsThePlacementInMemory(normal);
        step("a leftover partial still lets a press write");
        LeftoverPartialStillLetsAPressWrite(normal);
        step("a read of the placement sends nothing");
        ReadingTheViewChangesNothing(normal);
        step("a frozen view keeps the placement and the old serial is stale");
        FrozenViewKeepsThePlacementAndTheOldSerialIsStale(normal);
        step("a swapped placement is the same for the window and the Agent");
        SwappedLayoutIsTheSameForTheWindowAndTheAgent();
        step("the view follows a new condition without a start of Live");
        ViewFollowsANewConditionWithoutAStartOfLive(normal, turned);
        RemoveAll(normal);
        RemoveAll(turned);
    } catch (const std::exception& e) {
        ++failures;
        std::cerr << "unexpected exception: " << e.what() << '\n';
    }
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
