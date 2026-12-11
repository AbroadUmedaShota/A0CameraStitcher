// The flow of the one-button recalibration (src/phase0/include/a0/phase0/experimental/recalibration_flow.hpp), called directly: no window, no
// camera, no file but the document's index and the header's own text. What is held here is the calibration of
// docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md (its optional parts calibration and Recalibration):
//   - the spellings of the stages, the actions and the decisions are the ones of the `calibration` section of the v3 index; the refusals that go
//     on the line are its seven codes of PressNotAllowed, and the other words of the flow are the Agent's log words only;
//   - the order in which a press is refused is the order of the flow's words (kept from the closed v4 index of commit 29cbd9d9: the V3 document
//     names the codes but not the order, which the log keeps);
//   - the kinds of a row are the ones the V3 document decides (section 校正, the rows);
//   - the choices of every stage, with their reasons and the busy flag;
//   - the table of the other presses during a calibration;
//   - every move from stage to stage, with the serials and the effects; a refused press changes nothing, but for the one the document names;
//   - a shot of the drawing that ends on a deadline or a stop alone does not start Live again;
//   - the header holds no window, camera, file or clock (read from its text, with a check that is shown to see what it looks for);
//   - every refusal, every action and every kind of a row has its sentence, the sentences are the ones of the document's fixtures (read from
//     them), and the development window's file reads its sentences from the text header and keeps the words on its buttons (read from it).
// Usage: a0_recalibration_flow_tests <folder of the v3 fixtures> <the repository root>
#include "a0/phase0/experimental/recalibration_flow.hpp"
#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/common/protocol_json.hpp"
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace a0::phase0::experimental;
namespace pj = a0::common::protocol_json;

namespace {
int checks = 0, failures = 0;
void Check(bool value, const char* what, int line) {
    ++checks;
    if (!value) { ++failures; std::cerr << "FAILED (line " << line << "): " << what << '\n'; }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

struct IndexFailure {
    [[noreturn]] static void Fail(std::string_view code, std::string_view message) {
        throw std::runtime_error(std::string(code) + ": " + std::string(message));
    }
};
pj::JsonValue ReadIndex(const std::filesystem::path& root) {
    std::ifstream input(root / "index.json", std::ios::binary);
    if (!input) throw std::runtime_error("the index of the fixtures could not be opened");
    const std::string bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    return pj::BasicJsonParser<IndexFailure>(bytes).Parse();
}
std::vector<std::string> Strings(const pj::JsonValue& value) {
    std::vector<std::string> out;
    for (const auto& item : value.array) out.push_back(item.string);
    return out;
}
std::string Code(RecalibrationRefusal refusal) { return std::string(RecalibrationRefusalCode(refusal)); }

constexpr std::array<RecalibrationPhase, 9> kPhases{RecalibrationPhase::idle, RecalibrationPhase::guide, RecalibrationPhase::capturing_mat,
    RecalibrationPhase::awaiting_drawing, RecalibrationPhase::capturing_drawing, RecalibrationPhase::computing, RecalibrationPhase::result,
    RecalibrationPhase::committing, RecalibrationPhase::composing};

// Everything the host can say is fine.
RecalibrationHostFacts Ready() {
    RecalibrationHostFacts facts;
    facts.live_running = true;
    facts.composite_ready = true;
    facts.condition_available = true;
    facts.condition_sha256 = "condition-1";
    facts.registration_sha256 = "registration-1";
    return facts;
}

// A machine with a host that is ready, driven by the events that a real run has.
struct Run {
    RecalibrationFlow flow{RecalibrationFlowStart(7, 9)};
    RecalibrationHostFacts facts{Ready()};
    [[nodiscard]] const RecalibrationFlowState& S() const { return flow.State(); }
    RecalibrationFlowStep Do(const RecalibrationFlowEvent& event) { return flow.Apply(event, facts); }
    RecalibrationFlowStep Open() { return Do(RecalibrationFlowEvent::Open()); }
    RecalibrationFlowStep Shoot(RecalibrationShot shot) { return Do(RecalibrationFlowEvent::Shoot(shot, S().flow_serial)); }
    RecalibrationFlowStep Ended(RecalibrationCaptureEnd end) { return Do(RecalibrationFlowEvent::CaptureFinished(end)); }
    RecalibrationFlowStep Finished(RecalibrationVerdict verdict, RecalibrationUnverifiedKind kind = RecalibrationUnverifiedKind::none) {
        return Do(RecalibrationFlowEvent::JobFinished(verdict, kind));
    }
    RecalibrationFlowStep Abort() { return Do(RecalibrationFlowEvent::Abort(S().flow_serial)); }
    RecalibrationFlowStep Decide(RecalibrationDecision decision) {
        return Do(RecalibrationFlowEvent::Decide(decision, S().flow_serial, S().outcome_id));
    }
    RecalibrationFlowStep Leave() { return Do(RecalibrationFlowEvent::Leave(S().flow_serial)); }
    void ToGuide() { CHECK(Open().accepted); }
    void ToAwaiting() { ToGuide(); CHECK(Shoot(RecalibrationShot::mat).accepted); CHECK(Ended(RecalibrationCaptureEnd::complete).accepted); }
    void ToComputing() { ToAwaiting(); CHECK(Shoot(RecalibrationShot::drawing).accepted); CHECK(Ended(RecalibrationCaptureEnd::complete).accepted); }
    void ToResult(RecalibrationVerdict verdict, RecalibrationUnverifiedKind kind = RecalibrationUnverifiedKind::none) {
        ToComputing();
        CHECK(Finished(verdict, kind).accepted);
    }
};

std::vector<std::pair<RecalibrationAction, bool>> Shown(const std::vector<RecalibrationFlowChoice>& choices) {
    std::vector<std::pair<RecalibrationAction, bool>> out;
    for (const auto& c : choices) out.emplace_back(c.action, c.enabled);
    return out;
}
using A = RecalibrationAction;
using R = RecalibrationRefusal;
using P = RecalibrationPhase;

// ---- Spellings, and the order of refusals, against the document's index ----
// The `calibration` section of the v3 index.
const pj::JsonValue& CalibrationSection(const pj::JsonValue& index) { return index.object.at("calibration"); }

void Spellings(const pj::JsonValue& index) {
    const auto& section = CalibrationSection(index);
    std::vector<std::string> phases;
    for (const auto phase : kPhases) phases.emplace_back(RecalibrationPhaseCode(phase));
    CHECK(phases == Strings(section.object.at("phases")));
    CHECK(kPhases.size() == kRecalibrationPhaseCount);

    // The development window's own choice is not in the document; every other one is an action of the Recalibration press, in the
    // document's order.
    std::vector<std::string> actions;
    for (const auto action : {A::open, A::shoot_mat, A::shoot_drawing, A::abort, A::use, A::use_unchecked, A::retake, A::quit, A::leave})
        actions.emplace_back(RecalibrationActionCode(action));
    const auto document_actions = Strings(section.object.at("actions"));
    CHECK(actions == document_actions);
    CHECK(RecalibrationActionCode(A::shoot_single) == "shootSingle");
    for (const auto& name : actions) CHECK(name != "shootSingle");

    // v3 says the shot by the action (shootMat, shootDrawing); the shot's own word stays the flow's log word.
    CHECK(RecalibrationShotCode(RecalibrationShot::mat) == "mat" && RecalibrationShotCode(RecalibrationShot::drawing) == "drawing");
    CHECK(RecalibrationShotCode(RecalibrationShot::single) == "single");
    // A decision is an action of the press in v3, with the same spelling and in the document's order (use, useUnchecked, retake, quit).
    std::vector<std::string> decisions;
    for (const auto decision : {RecalibrationDecision::use, RecalibrationDecision::use_unchecked, RecalibrationDecision::retake, RecalibrationDecision::quit})
        decisions.emplace_back(RecalibrationDecisionCode(decision));
    const auto use_at = std::find(document_actions.begin(), document_actions.end(), std::string("use"));
    CHECK(use_at != document_actions.end() && static_cast<std::size_t>(std::distance(use_at, document_actions.end())) >= decisions.size() &&
        std::equal(decisions.begin(), decisions.end(), use_at));

    // Only the seven codes of CapturePair go on the line. Six of them are words of the flow too, with the same spelling; seenSerialChanged is
    // not a word of the flow (the desk says it for the refusals that mean an old screen). The eleven other words of the flow (calibrating,
    // busy, flowChanged and the rest) are log words, and none of them is a code of the line.
    const auto allowed = Strings(section.object.at("pressNotAllowedCodes"));
    const std::set<std::string> allowed_set(allowed.begin(), allowed.end());
    CHECK(allowed.size() == 7 && allowed_set.size() == 7);
    const std::set<std::string> shared{"captureRunning", "liveNotRunning", "compositeNotReady", "cameraHold", "holdRecordUnreadable", "settingsWriteHold"};
    std::set<std::string> flow_codes, on_the_line;
    for (const auto refusal : {R::capture_running, R::calibrating, R::busy, R::flow_changed, R::shot_not_offered, R::outcome_changed, R::decision_not_offered,
             R::not_computing, R::no_condition, R::condition_changed, R::registration_changed, R::lifetime_short, R::live_not_running, R::composite_not_ready,
             R::camera_hold, R::hold_record_unreadable, R::settings_write_hold}) {
        const auto code = Code(refusal);
        CHECK(!code.empty() && flow_codes.insert(code).second);
        if (allowed_set.count(code) == 1) on_the_line.insert(code);
    }
    CHECK(on_the_line == shared);
    CHECK(allowed_set.count("seenSerialChanged") == 1 && flow_codes.count("seenSerialChanged") == 0);
    for (const auto& words : kRecalibrationPressRefusals) CHECK(allowed_set.count(std::string(words.code)) == 0);
    CHECK(Code(R::none).empty());
}

// The order in which the flow refuses each press, in its own words. The V3 document gives the codes of the line but not this order (the log
// keeps the word); the order is the one of the closed v4 index (commit 29cbd9d9, pressCodes of RecalibrationOpen, -Shoot, -Abort, -Decide and
// -Leave), which the flow keeps.
std::vector<std::string> FlowOrderOf(std::string_view press) {
    if (press == "RecalibrationOpen") return {"captureRunning", "busy", "liveNotRunning", "compositeNotReady", "lifetimeShort"};
    if (press == "RecalibrationShoot")
        return {"captureRunning", "flowChanged", "shotNotOffered", "holdRecordUnreadable", "cameraHold", "liveNotRunning", "noCondition", "compositeNotReady",
            "settingsWriteHold", "lifetimeShort", "conditionChanged", "registrationChanged"};
    if (press == "RecalibrationAbort") return {"captureRunning", "flowChanged", "notComputing"};
    if (press == "RecalibrationDecide") return {"captureRunning", "flowChanged", "outcomeChanged", "decisionNotOffered"};
    if (press == "RecalibrationLeave") return {"captureRunning", "flowChanged"};
    return {"(no such press)"};
}

void OrderOfRefusals() {
    const auto doc = [](const char* press) { return FlowOrderOf(press); };

    {   // RecalibrationOpen: the conditions are cleared one by one, in the order that the document lists them.
        std::vector<std::string> seen;
        RecalibrationHostFacts f;                       // nothing is ready
        f.capture_running = true;f.lifetime_short = true;
        RecalibrationFlowState idle;
        seen.push_back(Code(RecalibrationFlowApply(idle, RecalibrationFlowEvent::Open(), f).refusal));          // a capture is running
        f.capture_running = false;
        RecalibrationFlowState busy = idle;busy.phase = P::guide;
        seen.push_back(Code(RecalibrationFlowApply(busy, RecalibrationFlowEvent::Open(), f).refusal));          // the flow is open already
        seen.push_back(Code(RecalibrationFlowApply(idle, RecalibrationFlowEvent::Open(), f).refusal));          // Live is not running
        f.live_running = true;
        seen.push_back(Code(RecalibrationFlowApply(idle, RecalibrationFlowEvent::Open(), f).refusal));          // the composite is not ready
        f.composite_ready = true;
        seen.push_back(Code(RecalibrationFlowApply(idle, RecalibrationFlowEvent::Open(), f).refusal));          // the lifetime is short
        f.lifetime_short = false;
        CHECK(RecalibrationFlowApply(idle, RecalibrationFlowEvent::Open(), f).accepted);
        CHECK(seen == doc("RecalibrationOpen"));
    }
    {   // RecalibrationShoot (the drawing).
        Run run;
        run.ToAwaiting();
        const auto state = run.S();
        RecalibrationHostFacts f;                        // nothing is ready; the mat pair was taken under condition-1 and registration-1
        f.capture_running = true;f.hold_record_unreadable = true;f.camera_hold = true;f.settings_write_hold = true;f.lifetime_short = true;
        f.condition_sha256 = "condition-2";f.registration_sha256 = "registration-2";
        const auto wrong = state.flow_serial + 1;
        std::vector<std::string> seen;
        const auto refused = [&](const RecalibrationFlowEvent& event) { return Code(RecalibrationFlowApply(state, event, f).refusal); };
        seen.push_back(refused(RecalibrationFlowEvent::Shoot(RecalibrationShot::mat, wrong)));                    // captureRunning
        f.capture_running = false;
        seen.push_back(refused(RecalibrationFlowEvent::Shoot(RecalibrationShot::drawing, wrong)));                // flowChanged
        seen.push_back(refused(RecalibrationFlowEvent::Shoot(RecalibrationShot::mat, state.flow_serial)));        // shotNotOffered
        const auto drawing = RecalibrationFlowEvent::Shoot(RecalibrationShot::drawing, state.flow_serial);
        seen.push_back(refused(drawing));                                                                           // holdRecordUnreadable
        f.hold_record_unreadable = false;seen.push_back(refused(drawing));                                          // cameraHold
        f.camera_hold = false;seen.push_back(refused(drawing));                                                     // liveNotRunning
        f.live_running = true;seen.push_back(refused(drawing));                                                     // noCondition
        f.condition_available = true;seen.push_back(refused(drawing));                                              // compositeNotReady
        f.composite_ready = true;seen.push_back(refused(drawing));                                                  // settingsWriteHold
        f.settings_write_hold = false;seen.push_back(refused(drawing));                                             // lifetimeShort
        f.lifetime_short = false;seen.push_back(refused(drawing));                                                  // conditionChanged
        f.condition_sha256 = "condition-1";seen.push_back(refused(drawing));                                        // registrationChanged
        f.registration_sha256 = "registration-1";
        CHECK(RecalibrationFlowApply(state, drawing, f).accepted);
        CHECK(seen == doc("RecalibrationShoot"));
    }
    {   // RecalibrationAbort.
        Run run;
        run.ToComputing();
        const auto state = run.S();
        RecalibrationHostFacts f;
        f.capture_running = true;
        std::vector<std::string> seen;
        seen.push_back(Code(RecalibrationFlowApply(state, RecalibrationFlowEvent::Abort(state.flow_serial + 1), f).refusal));
        f.capture_running = false;
        seen.push_back(Code(RecalibrationFlowApply(state, RecalibrationFlowEvent::Abort(state.flow_serial + 1), f).refusal));
        auto asked = state;asked.abort_requested = true;
        seen.push_back(Code(RecalibrationFlowApply(asked, RecalibrationFlowEvent::Abort(asked.flow_serial), f).refusal));
        CHECK(RecalibrationFlowApply(state, RecalibrationFlowEvent::Abort(state.flow_serial), f).accepted);
        CHECK(seen == doc("RecalibrationAbort"));
    }
    {   // RecalibrationDecide.
        Run run;
        run.ToResult(RecalibrationVerdict::usable);
        const auto state = run.S();
        RecalibrationHostFacts f;
        f.capture_running = true;
        std::vector<std::string> seen;
        seen.push_back(Code(RecalibrationFlowApply(state, RecalibrationFlowEvent::Decide(RecalibrationDecision::use, state.flow_serial + 1, state.outcome_id + 1), f).refusal));
        f.capture_running = false;
        seen.push_back(Code(RecalibrationFlowApply(state, RecalibrationFlowEvent::Decide(RecalibrationDecision::use, state.flow_serial + 1, state.outcome_id + 1), f).refusal));
        seen.push_back(Code(RecalibrationFlowApply(state, RecalibrationFlowEvent::Decide(RecalibrationDecision::use, state.flow_serial, state.outcome_id + 1), f).refusal));
        seen.push_back(Code(RecalibrationFlowApply(state, RecalibrationFlowEvent::Decide(RecalibrationDecision::use_unchecked, state.flow_serial, state.outcome_id), f).refusal));
        CHECK(RecalibrationFlowApply(state, RecalibrationFlowEvent::Decide(RecalibrationDecision::use, state.flow_serial, state.outcome_id), f).accepted);
        CHECK(seen == doc("RecalibrationDecide"));
    }
    {   // RecalibrationLeave.
        Run run;
        run.ToAwaiting();
        const auto state = run.S();
        RecalibrationHostFacts f;
        f.capture_running = true;
        std::vector<std::string> seen;
        seen.push_back(Code(RecalibrationFlowApply(state, RecalibrationFlowEvent::Leave(state.flow_serial + 1), f).refusal));
        f.capture_running = false;
        seen.push_back(Code(RecalibrationFlowApply(state, RecalibrationFlowEvent::Leave(state.flow_serial + 1), f).refusal));
        CHECK(RecalibrationFlowApply(state, RecalibrationFlowEvent::Leave(state.flow_serial), f).accepted);
        CHECK(seen == doc("RecalibrationLeave"));
    }
}

// ---- What each stage offers ----
void Choices() {
    const auto ready = Ready();
    const auto at = [](P phase) { RecalibrationFlowState s;s.phase = phase;return s; };
    using Pairs = std::vector<std::pair<A, bool>>;

    CHECK(Shown(RecalibrationChoicesOf(at(P::idle), ready)) == (Pairs{{A::open, true}}));
    CHECK(Shown(RecalibrationChoicesOf(at(P::guide), ready)) == (Pairs{{A::shoot_mat, true}, {A::leave, true}}));
    {   // The development window offers its own shot first.
        auto facts = ready;facts.single_shot_offered = true;
        CHECK(Shown(RecalibrationChoicesOf(at(P::guide), facts)) == (Pairs{{A::shoot_single, true}, {A::shoot_mat, true}, {A::leave, true}}));
    }
    for (const auto phase : {P::capturing_mat, P::capturing_drawing, P::committing, P::composing})
        CHECK(RecalibrationChoicesOf(at(phase), ready).empty());
    CHECK(Shown(RecalibrationChoicesOf(at(P::computing), ready)) == (Pairs{{A::abort, true}}));
    {
        auto asked = at(P::computing);asked.abort_requested = true;
        const auto choices = RecalibrationChoicesOf(asked, ready);
        CHECK(choices.size() == 1 && choices[0].action == A::abort && !choices[0].enabled && choices[0].refusal == R::not_computing);
    }
    {   // The drawing: offered while the conditions of the mat pair hold, and said to be refused with the reason when they do not.
        Run run;
        run.ToAwaiting();
        CHECK(Shown(RecalibrationChoicesOf(run.S(), run.facts)) == (Pairs{{A::shoot_drawing, true}, {A::leave, true}}));
        auto changed = run.facts;changed.registration_sha256 = "registration-2";
        const auto choices = RecalibrationChoicesOf(run.S(), changed);
        CHECK(choices.size() == 2 && !choices[0].enabled && choices[0].refusal == R::registration_changed && choices[1].enabled && choices[1].refusal == R::none);
        changed = run.facts;changed.camera_hold = true;
        CHECK(RecalibrationChoicesOf(run.S(), changed)[0].refusal == R::camera_hold);
        changed = run.facts;changed.condition_available = false;
        CHECK(RecalibrationChoicesOf(run.S(), changed)[0].refusal == R::no_condition);
    }
    {   // The entrance and the first shot say why they cannot be used.
        auto not_live = ready;not_live.live_running = false;
        const auto open = RecalibrationChoicesOf(at(P::idle), not_live);
        CHECK(open.size() == 1 && !open[0].enabled && open[0].refusal == R::live_not_running);
        const auto guide = RecalibrationChoicesOf(at(P::guide), not_live);
        CHECK(guide.size() == 2 && !guide[0].enabled && guide[0].refusal == R::live_not_running && guide[1].action == A::leave && guide[1].enabled);
        auto held = ready;held.hold_record_unreadable = true;
        CHECK(RecalibrationChoicesOf(at(P::guide), held)[0].refusal == R::hold_record_unreadable);
    }
    {   // The result, by verdict. A result that is not there offers nothing. Only `quit` is the safe choice.
        const auto result = [](RecalibrationVerdict verdict) {
            RecalibrationFlowState s;s.phase = P::result;s.has_outcome = true;s.verdict = verdict;return s;
        };
        CHECK(Shown(RecalibrationChoicesOf(result(RecalibrationVerdict::usable), ready)) == (Pairs{{A::use, true}, {A::retake, true}, {A::quit, true}}));
        CHECK(Shown(RecalibrationChoicesOf(result(RecalibrationVerdict::usable_unverified), ready)) == (Pairs{{A::use_unchecked, true}, {A::retake, true}, {A::quit, true}}));
        CHECK(Shown(RecalibrationChoicesOf(result(RecalibrationVerdict::unusable), ready)) == (Pairs{{A::retake, true}, {A::quit, true}}));
        RecalibrationFlowState none = at(P::result);
        CHECK(RecalibrationChoicesOf(none, ready).empty());
        for (const auto verdict : {RecalibrationVerdict::usable, RecalibrationVerdict::usable_unverified, RecalibrationVerdict::unusable})
            for (const auto& choice : RecalibrationChoicesOf(result(verdict), ready)) CHECK(choice.safe == (choice.action == A::quit) && choice.refusal == R::none);
    }
    // `safe` is only ever `quit`, in every stage.
    for (const auto phase : kPhases)
        for (const auto& choice : RecalibrationChoicesOf(at(phase), ready)) CHECK(!choice.safe);

    // The progress band is shown while something is being done.
    CHECK(!RecalibrationBusy(P::idle) && !RecalibrationBusy(P::guide) && RecalibrationBusy(P::capturing_mat) && !RecalibrationBusy(P::awaiting_drawing) &&
        RecalibrationBusy(P::capturing_drawing) && RecalibrationBusy(P::computing) && !RecalibrationBusy(P::result) && RecalibrationBusy(P::committing) &&
        RecalibrationBusy(P::composing));
}

// ---- The other presses, during a calibration (the V3 document's table 校正の間のほかの押下) ----
// Three kinds: StopLive; the presses that hold both cameras (CameraSettings, PrepareRecordingDestination); every other press (the fixed
// eleven but StopLive, MoveAfArea, CaptureOne). While the flow waits for the guide's shot or for the drawing, only a press that holds the
// cameras is the flow's to refuse; the others follow their own v3 rules. A failing cell is named by its phase and its kind.
void OtherPresses() {
    using O = RecalibrationOtherPress;
    struct Row {
        P phase;
        const char* name;
        R stop_live, holds_cameras, other;
    };
    const std::array<Row, 9> table{{
        {P::idle, "idle", R::none, R::none, R::none},
        {P::guide, "guide", R::none, R::calibrating, R::none},
        {P::capturing_mat, "capturingMat", R::none, R::capture_running, R::capture_running},
        {P::awaiting_drawing, "awaitingDrawing", R::none, R::calibrating, R::none},
        {P::capturing_drawing, "capturingDrawing", R::none, R::capture_running, R::capture_running},
        {P::computing, "computing", R::none, R::calibrating, R::calibrating},
        {P::result, "result", R::none, R::calibrating, R::calibrating},
        {P::committing, "committing", R::none, R::calibrating, R::calibrating},
        {P::composing, "composing", R::none, R::capture_running, R::capture_running},
    }};
    for (std::size_t i = 0; i < table.size(); ++i) CHECK(table[i].phase == kPhases[i]);   // every phase once, in its order
    for (const auto& row : table) {
        const auto cell = [&](O press, R expected, const char* kind) {
            const auto got = RecalibrationJudgeOtherPress(row.phase, press);
            ++checks;
            if (got != expected) {
                ++failures;
                std::cerr << "FAILED: the other press " << kind << " in " << row.name << ": expected '" << Code(expected) << "', got '" << Code(got) << "'\n";
            }
        };
        cell(O::stop_live, row.stop_live, "stopLive");
        cell(O::holds_cameras, row.holds_cameras, "holdsCameras");
        cell(O::other, row.other, "other");
    }
}

// ---- A whole run, stage by stage, with the serials and the effects ----
void WholeRun() {
    Run run;
    CHECK(run.S().phase == P::idle && run.S().flow_serial == 8 && run.S().outcome_id == 10);   // the seeds 7 and 9, made into serials

    auto step = run.Open();
    CHECK(step.accepted && step.refusal == R::none && step.next == run.S() && run.S().phase == P::guide && run.S().flow_serial == 9 && step.effects == RecalibrationFlowEffects{});

    step = run.Shoot(RecalibrationShot::mat);
    CHECK(step.accepted && run.S().phase == P::capturing_mat && run.S().flow_serial == 10);
    CHECK(step.effects.request_capture && step.effects.capture_shot == RecalibrationShot::mat && !step.effects.start_job && !step.effects.resume_live);

    // The first shot ended whole: the pair is kept with the conditions it was taken under, and Live is started once.
    step = run.Ended(RecalibrationCaptureEnd::complete);
    CHECK(step.accepted && run.S().phase == P::awaiting_drawing && run.S().flow_serial == 11);
    CHECK(run.S().mat_held && run.S().mat_condition_sha256 == "condition-1" && run.S().mat_registration_sha256 == "registration-1");
    CHECK(step.effects.keep_mat_pair && step.effects.resume_live && !step.effects.drop_mat_pair && !step.effects.start_job);

    step = run.Shoot(RecalibrationShot::drawing);
    CHECK(step.accepted && run.S().phase == P::capturing_drawing && run.S().flow_serial == 12 && run.S().mat_held);
    CHECK(step.effects.request_capture && step.effects.capture_shot == RecalibrationShot::drawing);

    // The second shot ended whole: the job starts with the mat pair, the flow lets go of it, and Live is not started.
    step = run.Ended(RecalibrationCaptureEnd::complete);
    CHECK(step.accepted && run.S().phase == P::computing && run.S().flow_serial == 13 && !run.S().mat_held && run.S().mat_condition_sha256.empty());
    CHECK(step.effects.start_job && step.effects.job_uses_mat_pair && !step.effects.resume_live && !step.effects.keep_mat_pair);

    step = run.Finished(RecalibrationVerdict::usable);
    CHECK(step.accepted && run.S().phase == P::result && run.S().flow_serial == 14 && run.S().outcome_id == 11);
    CHECK(run.S().has_outcome && run.S().verdict == RecalibrationVerdict::usable && step.effects == RecalibrationFlowEffects{});

    // `use`: a revision is written (without the acknowledgement of an unchecked calibration), then the decided pair is composed, then Live starts.
    step = run.Decide(RecalibrationDecision::use);
    CHECK(step.accepted && run.S().phase == P::committing && run.S().flow_serial == 15 && run.S().has_outcome);
    CHECK(step.effects.commit && !step.effects.acknowledge_unverified && !step.effects.compose_pair && !step.effects.resume_live);
    step = run.Do(RecalibrationFlowEvent::Committed(true));
    CHECK(step.accepted && run.S().phase == P::composing && run.S().flow_serial == 16 && !run.S().has_outcome);
    CHECK(run.S().commit_attempted && run.S().commit_written && step.effects.compose_pair && !step.effects.resume_live);
    step = run.Do(RecalibrationFlowEvent::Composed());
    CHECK(step.accepted && run.S().phase == P::idle && run.S().flow_serial == 17 && step.effects.resume_live && !run.S().resume_live_after_compose);
}

void Decisions() {
    {   // An unchecked calibration is used only by `use_unchecked`, which carries the acknowledgement; the writing that failed is carried on.
        Run run;
        run.ToResult(RecalibrationVerdict::usable_unverified, RecalibrationUnverifiedKind::unchecked);
        CHECK(run.S().unverified_kind == RecalibrationUnverifiedKind::unchecked);
        const auto before = run.S();
        auto refused = run.Decide(RecalibrationDecision::use);
        CHECK(!refused.accepted && refused.refusal == R::decision_not_offered && refused.next == before && run.S() == before);
        auto step = run.Decide(RecalibrationDecision::use_unchecked);
        CHECK(step.accepted && run.S().phase == P::committing && step.effects.commit && step.effects.acknowledge_unverified);
        step = run.Do(RecalibrationFlowEvent::Committed(false));   // the writing did not happen: the flow goes on to the composing
        CHECK(step.accepted && run.S().phase == P::composing && run.S().commit_attempted && !run.S().commit_written && step.effects.compose_pair);
        step = run.Do(RecalibrationFlowEvent::Composed());
        CHECK(run.S().phase == P::idle && step.effects.resume_live);
    }
    {   // A result that cannot be used offers neither; both are refused.
        Run run;
        run.ToResult(RecalibrationVerdict::unusable);
        CHECK(run.Decide(RecalibrationDecision::use).refusal == R::decision_not_offered);
        CHECK(run.Decide(RecalibrationDecision::use_unchecked).refusal == R::decision_not_offered);
        CHECK(run.S().phase == P::result);
    }
    {   // `quit`: nothing is written; the decided pair is composed, then Live starts.
        Run run;
        run.ToResult(RecalibrationVerdict::usable);
        auto step = run.Decide(RecalibrationDecision::quit);
        CHECK(step.accepted && run.S().phase == P::composing && !run.S().has_outcome && step.effects.compose_pair && !step.effects.commit && !step.effects.resume_live);
        step = run.Do(RecalibrationFlowEvent::Composed());
        CHECK(step.accepted && run.S().phase == P::idle && step.effects.resume_live);
        CHECK(!run.S().commit_attempted);
    }
    {   // `retake`: back to the guide, the result and the mat pair are dropped, Live starts at once, the drawing is not composed.
        Run run;
        run.ToResult(RecalibrationVerdict::usable);
        const auto serial = run.S().flow_serial;
        auto step = run.Decide(RecalibrationDecision::retake);
        CHECK(step.accepted && run.S().phase == P::guide && run.S().flow_serial == serial + 1 && !run.S().has_outcome && !run.S().mat_held);
        CHECK(step.effects.resume_live && step.effects.drop_mat_pair && !step.effects.compose_pair && !step.effects.commit);
        CHECK(Shown(RecalibrationChoicesOf(run.S(), run.facts)) == (std::vector<std::pair<A, bool>>{{A::shoot_mat, true}, {A::leave, true}}));   // the first shot again
    }
    {   // A decision under an old serial or an old outcome is refused and changes nothing, and so is one made when there is no result.
        Run run;
        run.ToResult(RecalibrationVerdict::usable);
        const auto before = run.S();
        CHECK(run.Do(RecalibrationFlowEvent::Decide(RecalibrationDecision::quit, before.flow_serial - 1, before.outcome_id)).refusal == R::flow_changed);
        CHECK(run.Do(RecalibrationFlowEvent::Decide(RecalibrationDecision::quit, before.flow_serial, before.outcome_id + 1)).refusal == R::outcome_changed);
        CHECK(run.S() == before);
        Run idle;
        const auto idle_before = idle.S();
        CHECK(idle.Do(RecalibrationFlowEvent::Decide(RecalibrationDecision::quit, idle_before.flow_serial, idle_before.outcome_id)).refusal == R::outcome_changed);
        CHECK(idle.S() == idle_before);
    }
}

void Abort() {
    Run run;
    run.ToComputing();
    const auto serial = run.S().flow_serial;
    auto step = run.Abort();
    CHECK(step.accepted && step.effects.request_stop && run.S().abort_requested && run.S().phase == P::computing && run.S().flow_serial == serial);   // the stage has not changed
    step = run.Abort();
    CHECK(!step.accepted && step.refusal == R::not_computing);   // asked for once
    CHECK(run.Do(RecalibrationFlowEvent::Leave(run.S().flow_serial)).refusal == R::flow_changed);   // there is no way out of the computation but the stop
    // The job ends: whatever it came to is not shown; Live starts once; the flow is idle.
    step = run.Finished(RecalibrationVerdict::usable);
    CHECK(step.accepted && run.S().phase == P::idle && step.effects.discard_outcome && step.effects.resume_live && !run.S().has_outcome && !run.S().abort_requested);
    CHECK(run.S().outcome_id == 10);   // no result was reached, so the outcome id did not move
    CHECK(run.S().flow_serial == serial + 1);
}

void Leaving() {
    {   // In the guide: the way out, nothing kept.
        Run run;
        run.ToGuide();
        auto step = run.Leave();
        CHECK(step.accepted && run.S().phase == P::idle && step.effects.drop_mat_pair && !step.effects.resume_live);
    }
    {   // While the drawing is awaited: the mat pair is dropped; Live was started after the first shot and stays as it is.
        Run run;
        run.ToAwaiting();
        auto step = run.Leave();
        CHECK(step.accepted && run.S().phase == P::idle && !run.S().mat_held && run.S().mat_condition_sha256.empty() && step.effects.drop_mat_pair && !step.effects.resume_live);
    }
    {   // In no other stage: the press is one made under another stage's serial.
        Run run;
        const auto idle = run.Leave();
        CHECK(!idle.accepted && idle.refusal == R::flow_changed);
        run.ToResult(RecalibrationVerdict::usable);
        const auto before = run.S();
        CHECK(run.Leave().refusal == R::flow_changed && run.S() == before);
    }
}

void ShotsThatDoNotEndWhole() {
    {   // The first shot: nothing to calibrate from and nothing to compose, whatever stopped it. The mat pair is not kept; Live is not started.
        for (const auto end : {RecalibrationCaptureEnd::failed, RecalibrationCaptureEnd::stopped_after_originals}) {
            Run run;
            run.ToGuide();
            CHECK(run.Shoot(RecalibrationShot::mat).accepted);
            const auto step = run.Ended(end);
            CHECK(step.accepted && run.S().phase == P::idle && !run.S().mat_held && step.effects.drop_mat_pair && !step.effects.resume_live && !step.effects.keep_mat_pair);
        }
    }
    {   // The second shot failed: the calibration ends, the mat pair goes, Live is not started again by the flow.
        Run run;
        run.ToAwaiting();
        CHECK(run.Shoot(RecalibrationShot::drawing).accepted);
        const auto step = run.Ended(RecalibrationCaptureEnd::failed);
        CHECK(step.accepted && run.S().phase == P::idle && !run.S().mat_held && step.effects.drop_mat_pair && !step.effects.start_job && !step.effects.resume_live);
    }
    {   // The second shot ended on a deadline or a stop alone, both originals verified: the pair is composed with the condition in force, nothing
        // is calibrated, and Live is NOT started again by itself (a person starts it).
        Run run;
        run.ToAwaiting();
        CHECK(run.Shoot(RecalibrationShot::drawing).accepted);
        auto step = run.Ended(RecalibrationCaptureEnd::stopped_after_originals);
        CHECK(step.accepted && run.S().phase == P::composing && !run.S().mat_held && !run.S().resume_live_after_compose);
        CHECK(step.effects.compose_pair && step.effects.drop_mat_pair && !step.effects.start_job && !step.effects.resume_live && !step.effects.commit);
        step = run.Do(RecalibrationFlowEvent::Composed());
        CHECK(step.accepted && run.S().phase == P::idle && !step.effects.resume_live);
    }
}

void StaleAndRefusedPresses() {
    {   // A press refused for any reason changes nothing (the state that comes back is the state that went in).
        Run run;
        run.ToAwaiting();
        const auto before = run.S();
        run.facts.live_running = false;
        auto step = run.Shoot(RecalibrationShot::drawing);
        CHECK(!step.accepted && step.refusal == R::live_not_running && step.next == before && run.S() == before && step.effects == RecalibrationFlowEffects{});
        run.facts.live_running = true;
        step = run.Do(RecalibrationFlowEvent::Shoot(RecalibrationShot::drawing, before.flow_serial - 1));
        CHECK(!step.accepted && step.refusal == R::flow_changed && run.S() == before);
        step = run.Shoot(RecalibrationShot::mat);
        CHECK(!step.accepted && step.refusal == R::shot_not_offered && run.S() == before);
        run.facts.capture_running = true;
        step = run.Abort();
        CHECK(!step.accepted && step.refusal == R::capture_running && run.S() == before);
        run.facts.capture_running = false;
        step = run.Open();
        CHECK(!step.accepted && step.refusal == R::busy && run.S() == before);
    }
    {   // While a shot is going on the flow itself says that a capture is running, whatever the host says.
        Run run;
        run.ToGuide();
        CHECK(run.Shoot(RecalibrationShot::mat).accepted);
        const auto before = run.S();
        CHECK(!run.facts.capture_running);
        CHECK(run.Open().refusal == R::capture_running && run.Abort().refusal == R::capture_running && run.Leave().refusal == R::capture_running);
        CHECK(run.Decide(RecalibrationDecision::quit).refusal == R::capture_running && run.Shoot(RecalibrationShot::mat).refusal == R::capture_running);
        CHECK(run.S() == before);
    }
    {   // The mat pair was taken under another condition (or registration): the shot is refused, and in the same step the pair is dropped and the
        // flow is back at the guide; the serial moved on.
        for (const bool condition : {true, false}) {
            Run run;
            run.ToAwaiting();
            const auto before = run.S();
            if (condition) run.facts.condition_sha256 = "condition-2";else run.facts.registration_sha256 = "registration-2";
            const auto step = run.Shoot(RecalibrationShot::drawing);
            CHECK(!step.accepted && step.refusal == (condition ? R::condition_changed : R::registration_changed));
            CHECK(run.S().phase == P::guide && !run.S().mat_held && run.S().mat_condition_sha256.empty() && run.S().mat_registration_sha256.empty());
            CHECK(run.S().flow_serial == before.flow_serial + 1 && step.effects.drop_mat_pair && !step.effects.request_capture && !step.effects.resume_live);
            CHECK(step.next == run.S());
        }
    }
    {   // The host notices the same change by itself.
        Run run;
        run.ToAwaiting();
        const auto serial = run.S().flow_serial;
        const auto step = run.Do(RecalibrationFlowEvent::MatPairOutdated());
        CHECK(step.accepted && run.S().phase == P::guide && !run.S().mat_held && run.S().flow_serial == serial + 1 && step.effects.drop_mat_pair);
    }
    {   // An event that does not fit the stage is ignored: not accepted, no reason, nothing changes.
        Run run;
        const auto idle = run.S();
        for (const auto& event : {RecalibrationFlowEvent::CaptureFinished(RecalibrationCaptureEnd::complete), RecalibrationFlowEvent::JobFinished(RecalibrationVerdict::usable, RecalibrationUnverifiedKind::none),
                 RecalibrationFlowEvent::Committed(true), RecalibrationFlowEvent::Composed(), RecalibrationFlowEvent::MatPairOutdated()}) {
            const auto step = run.Do(event);
            CHECK(!step.accepted && step.refusal == R::none && step.next == idle && run.S() == idle && step.effects == RecalibrationFlowEffects{});
        }
        run.ToGuide();
        const auto guide = run.S();
        CHECK(!run.Ended(RecalibrationCaptureEnd::complete).accepted && !run.Do(RecalibrationFlowEvent::MatPairOutdated()).accepted && run.S() == guide);
    }
}

void Serials() {
    CHECK(RecalibrationSerialFrom(0) == 1 && RecalibrationSerialFrom(1) == 2 && RecalibrationSerialFrom(2147483646u) == kRecalibrationSerialMax);
    CHECK(RecalibrationSerialFrom(2147483647u) == 1 && RecalibrationSerialFrom(0xFFFFFFFFFFFFFFFFull) >= 1 && RecalibrationSerialFrom(0xFFFFFFFFFFFFFFFFull) <= kRecalibrationSerialMax);
    CHECK(RecalibrationNextSerial(1) == 2 && RecalibrationNextSerial(kRecalibrationSerialMax - 1) == kRecalibrationSerialMax && RecalibrationNextSerial(kRecalibrationSerialMax) == 1);
    CHECK(RecalibrationFlowStart().flow_serial == 1 && RecalibrationFlowStart().outcome_id == 1);
    {   // The flow serial wraps at its largest value, and so does the outcome id.
        RecalibrationFlowState state;
        state.flow_serial = kRecalibrationSerialMax;
        CHECK(RecalibrationFlowApply(state, RecalibrationFlowEvent::Open(), Ready()).next.flow_serial == 1);
        RecalibrationFlowState computing;
        computing.phase = P::computing;computing.outcome_id = kRecalibrationSerialMax;
        CHECK(RecalibrationFlowApply(computing, RecalibrationFlowEvent::JobFinished(RecalibrationVerdict::usable, RecalibrationUnverifiedKind::none), Ready()).next.outcome_id == 1);
    }
    {   // The serial moves when the stage moves and at no other time: not on a refusal, not on the request to stop.
        Run run;
        run.ToGuide();
        const auto serial = run.S().flow_serial;
        run.facts.live_running = false;
        CHECK(!run.Shoot(RecalibrationShot::mat).accepted && run.S().flow_serial == serial);
        run.facts.live_running = true;
        CHECK(run.Shoot(RecalibrationShot::mat).accepted && run.S().flow_serial == serial + 1);
    }
}

void OnePairShot() {
    {   // A host that does not offer the one-pair shot refuses it (the camera program), one that does offers it (the development window).
        Run run;
        run.ToGuide();
        auto step = run.Shoot(RecalibrationShot::single);
        CHECK(!step.accepted && step.refusal == R::shot_not_offered);
        run.facts.single_shot_offered = true;
        step = run.Shoot(RecalibrationShot::single);
        CHECK(step.accepted && run.S().phase == P::capturing_drawing && !run.S().mat_held && step.effects.request_capture && step.effects.capture_shot == RecalibrationShot::single);
        step = run.Ended(RecalibrationCaptureEnd::complete);
        CHECK(step.accepted && run.S().phase == P::computing && step.effects.start_job && !step.effects.job_uses_mat_pair && !step.effects.resume_live);
    }
    {   // It is offered only at the guide that has no mat pair.
        Run run;
        run.facts.single_shot_offered = true;
        run.ToAwaiting();
        CHECK(run.Shoot(RecalibrationShot::single).refusal == R::shot_not_offered);
        CHECK(run.Shoot(RecalibrationShot::mat).refusal == R::shot_not_offered);
    }
}

void Plans() {
    {
        const auto plan = RecalibrationPlanOfDecision(RecalibrationDecision::use);
        CHECK(plan.first_phase == P::committing && plan.ends_in == P::idle && plan.commit && !plan.acknowledge_unverified && plan.compose_pair && plan.resume_live && !plan.drop_mat_pair);
    }
    {
        const auto plan = RecalibrationPlanOfDecision(RecalibrationDecision::use_unchecked);
        CHECK(plan.first_phase == P::committing && plan.ends_in == P::idle && plan.commit && plan.acknowledge_unverified && plan.compose_pair && plan.resume_live && !plan.drop_mat_pair);
    }
    {
        const auto plan = RecalibrationPlanOfDecision(RecalibrationDecision::quit);
        CHECK(plan.first_phase == P::composing && plan.ends_in == P::idle && !plan.commit && !plan.acknowledge_unverified && plan.compose_pair && plan.resume_live && !plan.drop_mat_pair);
    }
    {
        const auto plan = RecalibrationPlanOfDecision(RecalibrationDecision::retake);
        CHECK(plan.first_phase == P::guide && plan.ends_in == P::guide && !plan.commit && !plan.compose_pair && plan.resume_live && plan.drop_mat_pair);
    }
    using V = RecalibrationVerdict;
    using D = RecalibrationDecision;
    CHECK(RecalibrationDecisionOffered(V::usable, D::use) && !RecalibrationDecisionOffered(V::usable, D::use_unchecked));
    CHECK(!RecalibrationDecisionOffered(V::usable_unverified, D::use) && RecalibrationDecisionOffered(V::usable_unverified, D::use_unchecked));
    CHECK(!RecalibrationDecisionOffered(V::unusable, D::use) && !RecalibrationDecisionOffered(V::unusable, D::use_unchecked));
    for (const auto verdict : {V::usable, V::usable_unverified, V::unusable}) CHECK(RecalibrationDecisionOffered(verdict, D::retake) && RecalibrationDecisionOffered(verdict, D::quit));
}

void Sentences() {
    const auto held = RecalibrationDrawingShotHeldSentence();
    for (const auto refusal : {R::camera_hold, R::hold_record_unreadable}) {
        const auto sentence = RecalibrationRefusalSentence(refusal, RecalibrationShot::drawing);
        CHECK(sentence && sentence->reason == held.reason && sentence->remedy == held.remedy);
        CHECK(!RecalibrationRefusalSentence(refusal, RecalibrationShot::mat) && !RecalibrationRefusalSentence(refusal, RecalibrationShot::single));
    }
    // The eleven refusals that the flow adds have the sentence of the text header, whatever the shot.
    for (const auto refusal : {R::calibrating, R::busy, R::flow_changed, R::shot_not_offered, R::outcome_changed, R::decision_not_offered, R::not_computing, R::no_condition,
             R::condition_changed, R::registration_changed, R::lifetime_short}) {
        const auto expected = RecalibrationPressRefusalSentence(RecalibrationRefusalCode(refusal));
        CHECK(expected.has_value());
        for (const auto shot : {RecalibrationShot::mat, RecalibrationShot::drawing, RecalibrationShot::single}) {
            const auto sentence = RecalibrationRefusalSentence(refusal, shot);
            CHECK(sentence && expected && sentence->reason == expected->reason && sentence->remedy == expected->remedy);
        }
    }
    // The other refusals have no sentence in recalibration_text.hpp (the sentence of the earlier presses is capture_stage_text.hpp's); the flow does not make one up.
    for (const auto refusal : {R::none, R::capture_running, R::live_not_running, R::composite_not_ready, R::settings_write_hold})
        CHECK(!RecalibrationRefusalSentence(refusal, RecalibrationShot::drawing));
}

// ---- The header holds no window, no camera, no file and no clock ----
std::string CodeOf(const std::string& text) {   // the text without its // comments
    std::string out;
    for (std::size_t i = 0; i < text.size();) {
        if (text.compare(i, 2, "//") == 0) { while (i < text.size() && text[i] != '\n') ++i; continue; }
        out.push_back(text[i++]);
    }
    return out;
}
// What the text must not hold: the words of a window, of a clock, of a file, a preprocessor conditional, an include other than the text header's.
std::string Problem(const std::string& text) {
    const auto code = CodeOf(text);
    for (const char* word : {"HWND", "HDC", "SendMessage", "InvalidateRect", "CreateWindow", "windows.h", "std::chrono", "<chrono>", "<ctime>", "std::time",
             "GetTickCount", "QueryPerformance", "std::filesystem", "<filesystem>", "fstream", "fopen", "CreateFile", "WriteFile", "ReadFile", "getenv",
             "std::thread", "std::mutex", "std::async"})
        if (code.find(word) != std::string::npos) return std::string("the word ") + word;
    for (const char* directive : {"#if", "#ifdef", "#ifndef", "#elif", "#define", "#undef"})
        if (code.find(directive) != std::string::npos) return std::string("the directive ") + directive;
    std::size_t at = 0, quoted = 0;
    while ((at = code.find("#include \"", at)) != std::string::npos) {
        const auto end = code.find('"', at + 10);
        if (code.substr(at + 10, end - (at + 10)) != "a0/phase0/experimental/recalibration_text.hpp") return "an include that is not the text header";
        ++quoted;at = end;
    }
    return quoted == 1 ? std::string{} : std::string("the text header is not included exactly once");
}
std::string ReadAll(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("the header could not be opened");
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
void HeaderHoldsNothingOfTheWorld(const std::filesystem::path& root) {
    const auto text = ReadAll(root / "src/phase0/include/a0/phase0/experimental/recalibration_flow.hpp");
    CHECK(text.find("RecalibrationFlowApply") != std::string::npos);   // the right file was read
    CHECK(Problem(text).empty());
    // The check is not blind: a change of one word or one line makes it say so, and a comment that names a word is not a use of it.
    for (const char* word : {"HWND", "HDC", "SendMessage", "InvalidateRect", "CreateWindow", "std::chrono", "<ctime>", "std::filesystem", "ofstream", "CreateFileW", "getenv"}) {
        CHECK(!Problem(text + "\nvoid Injected(){" + word + "(0);}\n").empty());
    }
    CHECK(!Problem(text + "\n#if defined(X)\n#endif\n").empty());
    CHECK(!Problem(text + "\n#include \"a0/phase0/experimental/recalibration_job.hpp\"\n").empty());
    CHECK(!Problem(text + "\n#include \"a0/phase0/experimental/recalibration_text.hpp\"\n").empty());
    CHECK(Problem(text + "\n// HWND, std::chrono and #if are only named here\n").empty());
}

// ---- The words: every code, action and kind has a sentence, and the sentences are the document's fixtures and the window's ----
std::vector<R> AllRefusals() {   // from the enumeration itself: the spelling of a value that is not one is empty
    std::vector<R> out;
    for (int i = 1;; ++i) {
        const auto refusal = static_cast<R>(i);
        if (RecalibrationRefusalCode(refusal).empty()) break;
        out.push_back(refusal);
    }
    return out;
}
std::vector<A> AllActions() {
    std::vector<A> out;
    for (int i = 0;; ++i) {
        const auto action = static_cast<A>(i);
        if (RecalibrationActionCode(action).empty()) break;
        out.push_back(action);
    }
    return out;
}
pj::JsonValue ReadJsonFile(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) throw std::runtime_error("a fixture could not be opened: " + file.filename().string());
    const std::string bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    return pj::BasicJsonParser<IndexFailure>(bytes).Parse();
}
std::vector<std::filesystem::path> CalibrationStateFixtures(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        const auto name = entry.path().filename().string();
        if (name.rfind("calibration-state-", 0) == 0 && entry.path().extension() == ".json") files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

void RefusalWords(const std::filesystem::path& fixtures, const pj::JsonValue& index) {
    namespace cst = a0::phase0::experimental::capture_stage_text;
    // The table of v3's hello is the earlier presses' table, sentence for sentence, and the seven codes of the Recalibration press are in it.
    // The eleven sentences of the flow are not in it: the refusal row of `calibration` says them, not the table.
    const auto hello = ReadJsonFile(fixtures / "hello.response.json");
    const auto& table = hello.object.at("payload").object.at("pressRefusals").array;
    const auto allowed = Strings(CalibrationSection(index).object.at("pressNotAllowedCodes"));
    std::map<std::string, std::string> ours;
    for (const auto& words : cst::kPressRefusals) ours[std::string(words.code)] = std::string(words.text);
    CHECK(table.size() == cst::kPressRefusals.size());
    std::set<std::string> hello_codes;
    for (std::size_t i = 0; i < table.size() && i < cst::kPressRefusals.size(); ++i) {
        const auto code = table[i].object.at("code").string;
        hello_codes.insert(code);
        CHECK(code == cst::kPressRefusals[i].code);
        CHECK(ours.count(code) == 1 && ours[code] == table[i].object.at("text").string);   // the fixtures hold the same sentences
    }
    for (const auto& code : allowed) CHECK(hello_codes.count(code) == 1);
    for (const auto& words : kRecalibrationPressRefusals) {
        const auto text = RecalibrationPressRefusalText(words.code);
        CHECK(text.has_value());
        CHECK(hello_codes.count(std::string(words.code)) == 0);
        CHECK(ours.emplace(std::string(words.code), text.value_or(std::string{})).second);   // no code has two sentences
    }

    // Every refusal that the flow gives has a sentence in one of the two tables, and the flow hands out the ones that are its own.
    const auto refusals = AllRefusals();
    CHECK(refusals.size() == 17);
    std::size_t own = 0;
    for (const auto refusal : refusals) {
        const auto code = Code(refusal);
        const bool in_flow_table = RecalibrationPressRefusalSentence(code).has_value();
        bool in_earlier_table = false;
        for (const auto& words : cst::kPressRefusals) in_earlier_table = in_earlier_table || words.code == code;
        CHECK(in_flow_table != in_earlier_table);   // exactly one table has it
        own += in_flow_table ? 1u : 0u;
        for (const auto shot : {RecalibrationShot::mat, RecalibrationShot::drawing, RecalibrationShot::single}) {
            const auto sentence = RecalibrationRefusalSentence(refusal, shot);
            const bool held = shot == RecalibrationShot::drawing && (refusal == R::camera_hold || refusal == R::hold_record_unreadable);
            CHECK(sentence.has_value() == (in_flow_table || held));
            if (sentence && in_flow_table) CHECK(RecalibrationSentenceText(*sentence) == ours[code]);
        }
    }
    CHECK(own == 11 && own == kRecalibrationPressRefusals.size());
    CHECK(!RecalibrationRefusalSentence(R::none, RecalibrationShot::drawing));
}

void ChoiceAndRowWords(const std::filesystem::path& fixtures) {
    // One label for each action of the flow, taken from the enumeration.
    const auto actions = AllActions();
    CHECK(actions.size() == 10);
    std::map<std::string, std::string> label_of;
    for (const auto action : actions) {
        const auto label = RecalibrationActionLabel(action);
        CHECK(label && !label->empty() && label == RecalibrationChoiceLabel(RecalibrationActionCode(action)));
        if (label) label_of[std::string(RecalibrationActionCode(action))] = std::string(*label);
    }
    CHECK(label_of.size() == 10 && !RecalibrationActionLabel(static_cast<A>(99)));

    // The kinds of a row are the ones the V3 document decides, in its order. The v3 index has no list of them: a kind is not an enumeration on
    // the line (an unknown kind is shown as text).
    const std::vector<std::string> kind_codes{"head", "text", "warning", "refusal", "number", "progress", "handReset", "notice", "mark"};
    std::vector<std::string> ours_kinds;
    for (std::size_t i = 0; i < kRecalibrationRowKindCount; ++i) ours_kinds.emplace_back(RecalibrationRowKindCode(static_cast<RecalibrationRowKind>(i)));
    CHECK(ours_kinds == kind_codes);

    // The fixtures of the stages of the flow: a row that has our sentence has our kind, a choice has our label (the entrance has the window's own
    // words, "校正をやり直す", where the fixtures say "校正を始める"), and the mark in force has our chip and our row.
    std::map<std::string, std::string> kind_of_text;
    for (const auto& row : RecalibrationFixedRows()) kind_of_text[row.text] = std::string(RecalibrationRowKindCode(row.kind));
    using S = RecalibrationMarkState;
    const std::map<std::string, S> states{{"notCalibrated", S::not_calibrated}, {"checked", S::checked}, {"unchecked", S::unchecked},
        {"lineNotMet", S::line_not_met}, {"unknown", S::unknown}};
    std::size_t files = 0, matched_rows = 0, choices = 0;
    for (const auto& file : CalibrationStateFixtures(fixtures)) {
        ++files;
        const auto document = ReadJsonFile(file);
        const auto& calibration = document.object.at("payload").object;   // the answer of `calibration` is the calibration itself
        const auto check_rows = [&](const pj::JsonValue& rows) {
            for (const auto& row : rows.array) {
                const auto kind = row.object.at("kind").string;
                CHECK(std::find(kind_codes.begin(), kind_codes.end(), kind) != kind_codes.end());
                const auto at = kind_of_text.find(row.object.at("text").string);
                if (at == kind_of_text.end()) continue;
                ++matched_rows;
                CHECK(at->second == kind);
            }
        };
        check_rows(calibration.at("entryRows"));
        check_rows(calibration.at("rows"));
        if (calibration.at("suggest").kind == pj::JsonKind::object) check_rows(calibration.at("suggest").object.at("rows"));
        for (const auto& choice : calibration.at("choices").array) {
            const auto action = choice.object.at("action").string;
            ++choices;
            CHECK(label_of.count(action) == 1);
            if (action == "open") CHECK(label_of[action] == "校正をやり直す");   // the fixtures say "校正を始める": the window's words are kept
            else CHECK(label_of[action] == choice.object.at("label").string);
        }
        const auto& in_force = calibration.at("inForce").object;
        const auto state = states.at(in_force.at("mark").string);
        CHECK(RecalibrationMarkChip(state).value_or(std::string{}) == in_force.at("chip").string);
        const auto mark_row = RecalibrationMarkRow(state);
        const auto& mark_rows = in_force.at("rows").array;
        CHECK(mark_rows.size() == (mark_row ? 1u : 0u));
        if (mark_row && mark_rows.size() == 1) CHECK(mark_rows[0].object.at("text").string == *mark_row && mark_rows[0].object.at("kind").string == "mark");
    }
    CHECK(files >= 20 && choices >= 20 && matched_rows >= 20);
}

// ---- The window's own file: the words on its buttons are ours, and it holds no second copy of a sentence that is ours ----
std::vector<std::string> WideLiterals(const std::string& text) {
    std::vector<std::string> out;
    for (std::size_t at = text.find("L\""); at != std::string::npos; at = text.find("L\"", at + 2)) {
        const auto end = text.find('"', at + 2);
        if (end == std::string::npos) break;
        out.push_back(text.substr(at + 2, end - (at + 2)));
    }
    return out;
}
void WindowWords(const std::filesystem::path& root) {
    const auto window = ReadAll(root / "src/phase0/experimental/wpd_recalibration_ui.hpp");
    CHECK(window.find("RecalibrationFlowStateOfWindow") != std::string::npos);   // the right file was read
    // The words on the buttons stay in the window (they are constants of its controls); they are the flow's words, in the window's numbering.
    CHECK(window.find("kRecalStart=0,kRecalGuideQuit=1,kRecalAbort=2,kRecalUse=3,kRecalUseUnchecked=4,kRecalRetake=5,kRecalQuit=6,kRecalMatFirst=7,kRecalMatSecond=8")
        != std::string::npos);
    const std::vector<A> by_index{A::shoot_single, A::leave, A::abort, A::use, A::use_unchecked, A::retake, A::quit, A::shoot_mat, A::shoot_drawing};
    const auto begin = window.find("kRecalFlowLabels{");
    CHECK(begin != std::string::npos);
    const auto labels = begin == std::string::npos ? std::vector<std::string>{} : WideLiterals(window.substr(begin, window.find("};", begin) - begin));
    CHECK(labels.size() == by_index.size());
    for (std::size_t i = 0; i < labels.size() && i < by_index.size(); ++i) CHECK(RecalibrationActionLabel(by_index[i]) && labels[i] == std::string(*RecalibrationActionLabel(by_index[i])));
    const auto enter = window.find("kRecalEnterLabel=");
    CHECK(enter != std::string::npos);
    const auto enter_labels = enter == std::string::npos ? std::vector<std::string>{} : WideLiterals(window.substr(enter, 60));
    CHECK(!enter_labels.empty() && RecalibrationActionLabel(A::open) && enter_labels[0] == std::string(*RecalibrationActionLabel(A::open)));

    // The window reads its sentences from the text header: each call is there, and the literal that was there before is not.
    for (const char* call : {"RecalibrationMatSecondGuideTitle()", "RecalibrationMatSecondGuideLines()", "RecalibrationGuideTitle()", "RecalibrationSingleShotGuideLine()",
             "RecalibrationMatFirstGuideLine()", "RecalibrationCapturingTitle()", "RecalibrationCapturingText()", "RecalibrationComputingTitle()",
             "RecalibrationComputingLiveStoppedText()", "RecalibrationStageNowText(", "RecalibrationTotalTimeText(", "RecalibrationAbortLineText(",
             "RecalibrationUnusableNoteText()", "RecalibrationNoUndoText()", "RecalibrationNotStartedText()", "RecalibrationCaptureRunningStatus()",
             "RecalibrationComputingStatus()", "RecalibrationInsideSettingsText()", "RecalibrationMatSavedStatus()", "RecalibrationResultReadyStatus()",
             "RecalibrationGuideOpenedStatus()", "RecalibrationNoConditionNote()", "RecalibrationLiveNotRunningNote()", "RecalibrationOtherCaptureNote()",
             "RecalibrationCapturePreparingStatus()", "RecalibrationLeftText(", "RecalibrationWriteFailedText()", "RecalibrationLiveResumedText()",
             "RecalibrationInForceSequenceText(", "RecalibrationInForceUnreadableText()", "RecalibrationRetakeStatus(", "RecalibrationAbortedText()",
             "RecalibrationQuitText()"})
        CHECK(window.find(call) != std::string::npos);
    std::vector<std::string> gone{RecalibrationMatSecondGuideTitle(), RecalibrationSingleShotGuideLine(), RecalibrationMatFirstGuideLine(), RecalibrationCapturingTitle(),
        RecalibrationCapturingText(), RecalibrationComputingTitle(), RecalibrationComputingLiveStoppedText(), RecalibrationAbortLineText(true), RecalibrationAbortLineText(false),
        RecalibrationUnusableNoteText(), RecalibrationNoUndoText(), RecalibrationNotStartedText(), RecalibrationCaptureRunningStatus(), RecalibrationComputingStatus(),
        RecalibrationInsideSettingsText(), RecalibrationMatSavedStatus(), RecalibrationResultReadyStatus(), RecalibrationGuideOpenedStatus(), RecalibrationNoConditionNote(),
        RecalibrationLiveNotRunningNote(), RecalibrationOtherCaptureNote(), RecalibrationCapturePreparingStatus(), RecalibrationLeftText(true), RecalibrationLeftText(false),
        RecalibrationWriteFailedText(), RecalibrationInForceUnreadableText(), RecalibrationRetakeStatus(true), RecalibrationRetakeStatus(false),
        RecalibrationAbortedText() + RecalibrationLiveResumedText(), RecalibrationQuitText() + RecalibrationLiveResumedText(), "いま: ", "ここまでの時間: ", "いま有効な校正は改訂 "};
    for (const auto& line : RecalibrationMatSecondGuideLines()) gone.push_back(line);
    for (const auto& text : gone) CHECK(window.find("\"" + text + "\"") == std::string::npos);
    CHECK(window.find("RecalibrationMinutesSeconds") == std::string::npos);

    // The one sentence that names a part of the window (its title and its C area) stays in the window; the operator app's is the same without them.
    const std::string head = "「未確認のまま使う」を押すと、";
    CHECK(window.find("L\"" + head + "画面の題と C の欄に「\"") != std::string::npos);
    CHECK(RecalibrationUncheckedChoiceWarningText() == head + "画面に「" + RecalibrationUncheckedChipText() + "」と出し続けます。");
}
}

int main(int argc, char** argv) {
    try {
        if (argc != 3) throw std::runtime_error("usage: a0_recalibration_flow_tests <fixtures folder> <repository root>");
        const auto index = ReadIndex(argv[1]);
        Spellings(index);
        OrderOfRefusals();
        Choices();
        OtherPresses();
        WholeRun();
        Decisions();
        Abort();
        Leaving();
        ShotsThatDoNotEndWhole();
        StaleAndRefusedPresses();
        Serials();
        OnePairShot();
        Plans();
        Sentences();
        RefusalWords(argv[1], index);
        ChoiceAndRowWords(argv[1]);
        WindowWords(argv[2]);
        HeaderHoldsNothingOfTheWorld(argv[2]);
    } catch (const std::exception& e) {
        std::cerr << "FAILED: an exception: " << e.what() << '\n';
        return 1;
    }
    std::cout << "recalibration flow: " << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
