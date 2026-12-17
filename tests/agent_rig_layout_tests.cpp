// The placement of the two cameras (#463, stage 1: exchanging the two sides) in the stage 2 Camera Agent, on fake cameras and temporary settings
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
//  - a change of the placement (ChangeRigLayout): the record is written once with the next number, the serial moves by one, the lanes begin again
//    with the placement, the picture's serial of P goes on from a larger number, a failed write keeps the placement in memory and is not repeated,
//    and a record that could not be read is not written over;
//  - S of the two frames in the order of the picture (the S of the camera that took each frame).
// Argument 1 is the repository root, argument 2 the shared rig profile v2 fixture folder.
#include "agent_stage2_harness.hpp"

#include "a0/phase0/experimental/wpd_agent_rig_layout_press.hpp"

namespace records = a0::phase0::record_store;

namespace {
const m2::RigPlacement kToday{};
const m2::RigPlacement kBLeft = m2::SwapSides(kToday);

records::RigLayoutFolder FolderRead(std::uint32_t number, const m2::RigPlacement& placement) {
    records::RigLayoutFolder folder;
    folder.state = records::RigLayoutFolderState::read;
    folder.newest_number = number;
    const auto text = m2::FormatRigLayoutRecord(m2::RigLayoutRecord{number, placement});
    folder.bytes.assign(text.begin(), text.end());
    return folder;
}
records::RigLayoutFolder FolderWithText(std::uint32_t number, const std::string& text) {
    records::RigLayoutFolder folder;
    folder.state = records::RigLayoutFolderState::read;
    folder.newest_number = number;
    folder.bytes.assign(text.begin(), text.end());
    return folder;
}
records::RigLayoutFolder FolderUnreadable(std::uint32_t number) {
    records::RigLayoutFolder folder;
    folder.state = records::RigLayoutFolderState::unreadable;
    folder.newest_number = number;
    return folder;
}
AgentRigLayoutReader ReaderOf(records::RigLayoutFolder folder) {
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
        {"result", &WpdAgentRigPressFacts::result_open}};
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
    CHECK(IsRigLayoutPress(WpdAgentV3Press::SwapSides) && IsRigLayoutPress(WpdAgentV3Press::TurnCamera) && IsRigLayoutPress(WpdAgentV3Press::TurnBoth));
    CHECK(!IsRigLayoutPress(WpdAgentV3Press::CapturePair) && !IsRigLayoutPress(WpdAgentV3Press::StepPosition));
}

// ---------------------------------------------------------------------------------------------------------------------
// The reader of the record.
// ---------------------------------------------------------------------------------------------------------------------
void RecordReader() {
    using State = m2::RigLayoutRecordState;
    CHECK(ReadAgentRigRecord({}).state == State::none);
    CHECK(ReadAgentRigRecord(ReaderOf(records::RigLayoutFolder{})).state == State::none);
    const auto read = ReadAgentRigRecord(ReaderOf(FolderRead(3, kBLeft)));
    CHECK(read.state == State::read && read.number == 3 && read.placement && *read.placement == kBLeft);
    // The records that cannot be used: the placement is not used, the number that was seen is kept.
    const std::string valid = m2::FormatRigLayoutRecord(m2::RigLayoutRecord{1, kBLeft});
    const std::vector<std::pair<const char*, records::RigLayoutFolder>> unreadable{
        {"damaged text", FolderWithText(1, "{\"schema\":")},
        {"a key that is not known", FolderWithText(1, "{\"schema\":\"a0.rig-layout.v1\",\"sequence\":1,\"extra\":1}")},
        {"a number that is not the file's", FolderWithText(2, valid)},
        {"a gap in the numbers (the store's word)", FolderUnreadable(3)},
        {"a partial above the newest (the store's word)", FolderUnreadable(2)},
        {"a file that is not a record (the store's word)", FolderUnreadable(0)},
        {"empty bytes", FolderWithText(1, {})}};
    for (const auto& [name, folder] : unreadable) {
        const auto record = ReadAgentRigRecord(ReaderOf(folder));
        Expect(record.state == State::unreadable && !record.placement, std::string("unreadable: ") + name);
    }
    const auto threw = ReadAgentRigRecord([]() -> records::RigLayoutFolder { throw std::runtime_error("a path that is not to be said"); });
    CHECK(threw.state == State::unreadable && !threw.placement);
    // Of the 32 placements (the side of A, the turns of the left and the right) only the four that turn both cameras alike are used in stage 1.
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
    CHECK(used == 4 && refused == 28);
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
    const auto swapped = ReadAgentCondition(folder, kHash, {}, kBLeft);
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
    }
    // The same placement from a record, and the host's memory before the record.
    const auto record = ReadAgentRigRecord(ReaderOf(FolderRead(1, kBLeft)));
    const auto from_record = ReadAgentCondition(folder, kHash, record);
    CHECK(from_record.code == swapped.code && from_record.rig.placement == kBLeft && from_record.rig.record_number == 1);
    CHECK(from_record.rig.provisional == swapped.rig.provisional && from_record.rig.drawing_sha256 == swapped.rig.drawing_sha256);
    const auto memory_wins = ReadAgentCondition(folder, kHash, record, kToday);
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

void RecordedPlacementDrawsInItsOrder(const fs::path& folder) {
    ClearLog();
    const auto record = ReadAgentRigRecord(ReaderOf(FolderRead(1, kBLeft)));
    const auto expected = ReadAgentCondition(folder, kHash, record);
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
            const auto maps = LiveViewMapsInSlots(expected.rig.placement, reduced.a.width, reduced.a.height, nullptr);
            const auto choice = ChooseLiveComposite(expected.source, expected.mount, reduced.a.width, reduced.a.height, &maps);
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
    const auto expected = ReadAgentCondition(folder, kHash, {}, kBLeft);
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
    }
    // The swap back: the second record is the next number, and N itself is drawn again.
    const auto back = agent->session.ChangeRigLayout(m2::SwapSides(agent->session.RigView().placement));
    CHECK(back.saved && back.number == 2 && back.serial == 3 && writes.Count() == 2);
    CHECK(agent->session.RigView().placement == kToday && agent->session.RigView().calibrated);
    // The changes sent nothing to a body: no body was looked for and no camera was made after the first draw.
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

void ReadingTheViewChangesNothing(const fs::path& folder) {
    // A read of the placement sends and writes nothing: the view is the same before and after a state read.
    auto agent = MakeAgent(folder);
    const auto before = agent->session.RigView();
    (void)State(*agent);
    const auto after = agent->session.RigView();
    CHECK(before.placement == after.placement && before.serial == after.serial);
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
        step("a recorded placement draws in its order");
        RecordedPlacementDrawsInItsOrder(normal);
        step("an unreadable record does not stop the cameras");
        UnreadableRecordDoesNotStopTheCameras(normal);
        step("a change of the placement");
        ChangeOfThePlacement(normal);
        step("a failed write keeps the placement in memory");
        FailedWriteKeepsThePlacementInMemory(normal);
        step("a read of the placement sends nothing");
        ReadingTheViewChangesNothing(normal);
        RemoveAll(normal);
    } catch (const std::exception& e) {
        ++failures;
        std::cerr << "unexpected exception: " << e.what() << '\n';
    }
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
