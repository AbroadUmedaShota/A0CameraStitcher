// The rows at the head of the answer to `calibration` (#351, #439), on the desk of the one-button recalibration behind its boundary
// (wpd_agent_recalibration_over.hpp), with boundaries of the test's own: no camera, no pipe, and no file is read or written (no shot
// succeeds, so no job, commit or composite starts).
//
//  - The refusal row: a refused Recalibration press puts one `refusal` row at the head of `rows`, with the calibration's sentence, and the
//    flow's word in the log. It goes when the next press is taken or when flowSerial moves. The limit of 16 rows drops the rows at the end,
//    never the head.
//  - A failed calibration shot: a `warning` row with the calibration's sentence, then the reasons of the failed result as `warning` rows,
//    until the next press is taken.
//  - The presses of the rest of the program in their three kinds while the flow is in its guide.
//  - Idle answers its entry rows and the choice `open`.
//
// This file is the second source of a0_agent_stage4_recalibration_tests: the first source holds the main function, which calls
// RunRecalibrationRowsScenes. It throws std::runtime_error on the first rule that is broken.
#include "a0/phase0/experimental/recalibration_flow.hpp"
#include "a0/phase0/experimental/recalibration_text.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration_over.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_calibration.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace a0::phase0::experimental;
namespace records = a0::phase0::record_store;
using Action = WpdAgentV3RecalibrationAction;
using Code = WpdAgentV3PressCode;
using Kind = WpdAgentRecalibrationPressKind;
using Phase = WpdAgentV3CalibrationPhase;

const std::string kCondition(64, 'c');
const std::string kRegistration(64, 'a');

void RowsCheck(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// Every boundary the desk needs is there (WpdAgentRecalibrationConnected), and none of them is reached: the sinks, the condition and the
// hash and the compose are for a job, a commit or a composite, which no scene here starts (the compose is a stand-in that throws, so that
// the desk is connected without the capture header).
WpdAgentRecalibrationBoundaries RowsBoundaries(std::vector<std::string>& log) {
    WpdAgentRecalibrationBoundaries boundaries;
    boundaries.job_sink = [](const records::RecordRun&) -> std::unique_ptr<RecalibrationRecordSink> {
        throw std::logic_error("no job starts in these scenes");
    };
    boundaries.confirm_sink = [](const records::RecordRun&, const std::string&) -> std::unique_ptr<RecalibrationConfirmSink> {
        throw std::logic_error("no confirmation starts in these scenes");
    };
    boundaries.read_mark = [] { return RecalibrationMarkState::not_calibrated; };
    boundaries.read_condition = [] { return std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3>{}; };
    boundaries.compose_pair = [](const WpdAgentCalibrationShot&, const std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3>&,
                                  WpdAgentStillClock::time_point, std::optional<WpdAgentV3SeamView>&,
                                  std::optional<WpdAgentRemakeBasis>&) -> WpdAgentV3Result {
        throw std::logic_error("no composite is made in these scenes");
    };
    boundaries.settings_read_folder = std::filesystem::path("unread-settings-folder");
    boundaries.hash = [](const std::vector<unsigned char>&) -> std::string { throw std::logic_error("nothing is hashed in these scenes"); };
    boundaries.lifetime_permits = [] { return true; };
    boundaries.utc_now = [] { return std::string("2026-01-01T00:00:00Z"); };
    boundaries.seed = [] { return std::uint64_t{41}; };
    boundaries.log = [&log](std::string_view line) { log.emplace_back(line); };
    return boundaries;
}

// The facts of a session whose Live runs under a condition, with nothing in the way.
WpdAgentRecalibrationSessionFacts OpenableFacts() {
    WpdAgentRecalibrationSessionFacts facts;
    facts.stage3.live_running = true;
    facts.stage3.composite_ready = true;
    facts.stage3.registration_sha256 = kRegistration;
    facts.condition_sha256 = kCondition;
    return facts;
}

WpdAgentV3Request Recalibration(Action action, std::uint32_t seen_flow_serial) {
    WpdAgentV3Request request;
    request.operation = WpdAgentV3Operation::Press;
    request.press = WpdAgentV3Press::Recalibration;
    request.recalibration_action = action;
    request.seen_flow_serial = seen_flow_serial;
    return request;
}

bool IsRefusalRow(const WpdAgentV3Row& row) { return row.kind == "refusal"; }
bool IsShotFailedRow(const WpdAgentV3Row& row) { return row.text == RecalibrationShotFailedText(); }

// The answer, checked by the rules the client applies.
WpdAgentV3Calibration StateOf(const WpdAgentRecalibrationBoundary& boundary, const WpdAgentRecalibrationSessionFacts& facts) {
    auto calibration = boundary.state(facts);
    RowsCheck(CheckWpdAgentV3Calibration(calibration) == nullptr, "the answer to calibration keeps the rules of the answer");
    return calibration;
}

std::size_t LogCount(const std::vector<std::string>& log, RecalibrationRefusal refusal) {
    const auto line = "recalibration_press_refused=" + std::string(RecalibrationRefusalCode(refusal));
    return static_cast<std::size_t>(std::ranges::count(log, line));
}

void RowsScenes() {
    std::vector<std::string> log;
    const auto boundary = MakeWpdAgentRecalibrationOver(RowsBoundaries(log));
    RowsCheck(boundary.supported(), "the boundary over a desk has every function");
    const auto facts = OpenableFacts();
    const WpdAgentRecalibrationBeginShot no_shot = [](WpdAgentCapturePurpose) -> std::optional<Code> {
        throw std::logic_error("no shot is asked for by this press");
    };

    // Idle: the entry rows and the choice open (the screen of the dedicated build shows the button from idle).
    const auto idle = StateOf(boundary, facts);
    RowsCheck(idle.phase == Phase::Idle && !idle.entry_rows.empty() && idle.choices.size() == 1U &&
        idle.choices.front().action == Action::Open && idle.choices.front().enabled, "idle answers its entry rows and the choice open");
    for (const auto kind : {Kind::stop_live, Kind::holds_cameras, Kind::other})
        RowsCheck(!boundary.other_press(kind), "an idle flow refuses no press of the rest of the program");

    // A press that does not fit idle: refused (seenSerialChanged), one refusal row at the head, the flow's word in the log.
    const auto refused = boundary.press(Recalibration(Action::Leave, idle.flow_serial), facts, no_shot);
    RowsCheck(refused.refusal == Code::SeenSerialChanged && !refused.resume_live, "leave in idle is refused as a flow that changed");
    const auto with_refusal = StateOf(boundary, facts);
    RowsCheck(with_refusal.flow_serial == idle.flow_serial && !with_refusal.rows.empty() && IsRefusalRow(with_refusal.rows.front()) &&
        !with_refusal.rows.front().text.empty() && std::ranges::count_if(with_refusal.rows, IsRefusalRow) == 1,
        "one refusal row with its sentence stands at the head of the rows");
    RowsCheck(LogCount(log, RecalibrationRefusal::flow_changed) == 1U, "the log keeps the flow's word of the refusal once");

    // The next press taken clears it.
    RowsCheck(!boundary.press(Recalibration(Action::Open, 0), facts, no_shot).refusal, "open is taken");
    const auto guide = StateOf(boundary, facts);
    RowsCheck(guide.phase == Phase::Guide && guide.flow_serial != idle.flow_serial && std::ranges::none_of(guide.rows, IsRefusalRow),
        "the refusal row goes when the next press is taken");

    // The three kinds in the guide: Live runs and the person arranges the board. Only a press that holds the cameras is refused.
    RowsCheck(!boundary.other_press(Kind::stop_live), "stopping Live is never the calibration's to refuse");
    RowsCheck(!boundary.other_press(Kind::other), "in the guide a press of its own rules is left to them");
    const auto holds = boundary.other_press(Kind::holds_cameras);
    RowsCheck(holds && holds->code == Code::CaptureRunning && !holds->sentence.empty(),
        "in the guide a press that holds the cameras is refused with the calibration's sentence");

    // A shot that the capture path refuses: its own code, the refusal row, and the flow stays in the guide.
    const WpdAgentRecalibrationBeginShot held = [](WpdAgentCapturePurpose purpose) -> std::optional<Code> {
        RowsCheck(purpose == WpdAgentCapturePurpose::calibration_mat, "the guide's shot is the mat's");
        return Code::CameraHold;
    };
    RowsCheck(boundary.press(Recalibration(Action::ShootMat, guide.flow_serial), facts, held).refusal == Code::CameraHold,
        "a shot that the capture path refuses is refused with the capture path's code");
    const auto still_guide = StateOf(boundary, facts);
    RowsCheck(still_guide.phase == Phase::Guide && still_guide.flow_serial == guide.flow_serial && IsRefusalRow(still_guide.rows.front()) &&
        LogCount(log, RecalibrationRefusal::camera_hold) == 1U, "the refused shot leaves the guide as it was, with its refusal row");

    // #469: a refusal that brings its own sentence (the PC has no room; the code is the one of a composite that is not ready) shows that
    // sentence in the refusal row, and the flow stays in the guide as well.
    const std::string full_disk = capture_stage_text::DescribeStorageFullCalibrationShot();
    const WpdAgentRecalibrationBeginShot full = [&full_disk](WpdAgentCapturePurpose) -> WpdAgentRecalibrationShotBegin {
        return {Code::CompositeNotReady, full_disk};
    };
    RowsCheck(boundary.press(Recalibration(Action::ShootMat, guide.flow_serial), facts, full).refusal == Code::CompositeNotReady,
        "a shot that the disk has no room for is refused with the capture path's code");
    const auto no_room = StateOf(boundary, facts);
    RowsCheck(no_room.phase == Phase::Guide && no_room.flow_serial == guide.flow_serial && IsRefusalRow(no_room.rows.front()) &&
        no_room.rows.front().text == full_disk && std::ranges::count_if(no_room.rows, IsRefusalRow) == 1,
        "its refusal row says the sentence that came with the code, once");
    // The same code without a sentence keeps the calibration's own words for it.
    const WpdAgentRecalibrationBeginShot not_ready = [](WpdAgentCapturePurpose) -> WpdAgentRecalibrationShotBegin { return Code::CompositeNotReady; };
    RowsCheck(boundary.press(Recalibration(Action::ShootMat, guide.flow_serial), facts, not_ready).refusal == Code::CompositeNotReady &&
        IsRefusalRow(StateOf(boundary, facts).rows.front()) && !StateOf(boundary, facts).rows.front().text.empty() &&
        StateOf(boundary, facts).rows.front().text != full_disk, "the next refusal does not keep the sentence of the one before");

    // The shot begun: the refusal row goes.
    unsigned begun = 0;
    const WpdAgentRecalibrationBeginShot begin = [&begun](WpdAgentCapturePurpose purpose) -> std::optional<Code> {
        RowsCheck(purpose == WpdAgentCapturePurpose::calibration_mat, "the guide's shot is the mat's");
        ++begun;
        return std::nullopt;
    };
    RowsCheck(!boundary.press(Recalibration(Action::ShootMat, guide.flow_serial), facts, begin).refusal && begun == 1U,
        "the shot of the mat is begun once");
    const auto capturing = StateOf(boundary, facts);
    RowsCheck(capturing.phase == Phase::CapturingMat && std::ranges::none_of(capturing.rows, IsRefusalRow),
        "the refusal row goes when the shot is taken");

    // A press while the shot runs: refused, with its row at the head, at the serial of the shot.
    RowsCheck(boundary.press(Recalibration(Action::ShootMat, capturing.flow_serial), facts, begin).refusal == Code::CaptureRunning &&
        begun == 1U, "a press while the shot runs is refused and begins nothing");
    RowsCheck(IsRefusalRow(StateOf(boundary, facts).rows.front()), "its refusal row stands at the head");

    // The shot fails: flowSerial moves, the refusal row made before is not shown, and the rows of the failed shot are.
    WpdAgentCalibrationShot shot;
    shot.purpose = WpdAgentCapturePurpose::calibration_mat;
    shot.end = WpdAgentCalibrationShotEnd::failed;
    shot.registration_digest = kRegistration;
    shot.condition_sha256 = kCondition;
    std::vector<WpdAgentV3Row> reasons;
    for (int index = 1; index <= 20; ++index) reasons.push_back({"result", "reason " + std::to_string(index)});
    RowsCheck(!boundary.shot_ended(shot, reasons, facts), "a failed shot of the mat does not start Live by itself");
    const auto failed = StateOf(boundary, facts);
    RowsCheck(failed.phase == Phase::Idle && failed.flow_serial != capturing.flow_serial && std::ranges::none_of(failed.rows, IsRefusalRow),
        "the refusal row made before flowSerial moved is not shown");
    RowsCheck(failed.rows.size() >= 3U && failed.rows[0].kind == "warning" && IsShotFailedRow(failed.rows[0]) &&
        failed.rows[1].kind == "warning" && failed.rows[1].text == "reason 1" && failed.rows[2].kind == "warning" &&
        failed.rows[2].text == "reason 2", "the failed shot is said in a warning row, then its reasons as warning rows");
    RowsCheck(failed.choices.size() == 1U && failed.choices.front().action == Action::Open, "the flow is back in idle with the choice open");

    // A refusal on top of the rows of the failed shot: the refusal row first, the failed shot's rows after it, and the limit drops the end.
    RowsCheck(boundary.press(Recalibration(Action::Leave, failed.flow_serial), facts, no_shot).refusal == Code::SeenSerialChanged,
        "leave in idle is refused again");
    const auto capped = StateOf(boundary, facts);
    RowsCheck(capped.rows.size() == kWpdAgentV3MaxCalibrationRows && IsRefusalRow(capped.rows[0]) && IsShotFailedRow(capped.rows[1]) &&
        capped.rows[2].text == "reason 1" && capped.rows.back().text == "reason " + std::to_string(kWpdAgentV3MaxCalibrationRows - 2U),
        "the limit of the rows keeps the head and drops the rows at the end");

    // The next press taken clears both.
    RowsCheck(!boundary.press(Recalibration(Action::Open, 0), facts, no_shot).refusal, "open is taken again");
    const auto reopened = StateOf(boundary, facts);
    RowsCheck(reopened.phase == Phase::Guide && std::ranges::none_of(reopened.rows, IsRefusalRow) &&
        std::ranges::none_of(reopened.rows, IsShotFailedRow), "the rows at the head go when the next press is taken");
    RowsCheck(!reopened.rows.empty() && reopened.rows.size() <= kWpdAgentV3MaxCalibrationRows, "the guide has its own rows");
}

} // namespace

// Called from main of the first source of a0_agent_stage4_recalibration_tests.
void RunRecalibrationRowsScenes() { RowsScenes(); }
