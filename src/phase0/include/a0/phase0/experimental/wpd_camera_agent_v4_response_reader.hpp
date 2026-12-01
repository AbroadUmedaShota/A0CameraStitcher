#pragma once

// The strict reader of the answers of the stage 4 Camera Agent
// (`a0.camera-agent.wpd-dual.v4`), and what it expects of the request it is
// answering. The Agent does not read answers; this is the model of the client
// side of the pipe (the checks 1 to 26 of the document), used by the tests of
// the codec and by the later tests that hold the Agent's answers to the rules.
//
// Every answer has one of three verdicts. `Valid`: it passed every check.
// `Invalid`: it broke one (an envelope, a field, a type, a value or a check of the
// document), so the Agent is not trusted. `VersionMismatch`: it comes from the
// neighbouring version of the agreement, which is not the same as an Agent that
// cannot be trusted. That is only the answer to the first `hello`, and only two
// answers: the v3 refusal of the protocol identity (in the v3 envelope, with the
// fixed sentence of v3), and a successful v4 `hello` whose stage is a whole
// number other than 4. Every other answer that is not valid is `Invalid`, the v2
// refusal of the protocol identity included.
//
// What the reader of v3 reads in the same way (the rows, the result of a capture,
// the holds, the settings, the photo tilt) is read by the functions of that
// reader; this header does not write them again.

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v4.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_response_reader.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace a0::phase0::experimental {

enum class WpdAgentV4ReaderVerdict { Valid, Invalid, VersionMismatch };

// The names of the verdicts, as the samples write them (`readerVerdict`).
[[nodiscard]] constexpr std::string_view WpdAgentV4ReaderVerdictName(WpdAgentV4ReaderVerdict verdict) noexcept {
    switch (verdict) {
    case WpdAgentV4ReaderVerdict::Valid: return "valid";
    case WpdAgentV4ReaderVerdict::Invalid: return "invalid";
    case WpdAgentV4ReaderVerdict::VersionMismatch: return "versionMismatch";
    }
    return {};
}

struct WpdAgentV4Response {
    bool success{false};
    std::string request_id;
    std::string result_code;
    std::variant<std::monostate, WpdAgentV4HelloPayload, WpdAgentV4StatePayload, WpdAgentV4PressPayload,
                 WpdAgentFramePayload, WpdAgentV2CompositeFramePayload, WpdAgentV4RefusalPayload>
        payload;
};

// What the reader knows about the request it is answering. As in v3 there is no
// default expectation: each operation has its own function, and what a function
// is not given is not left unchecked.
struct WpdAgentV4ResponseExpectation {
    // The first hello of an Agent: there is no list of registered cameras yet, and
    // the answer may be one of the two of another version.
    [[nodiscard]] static WpdAgentV4ResponseExpectation ForFirstHello(std::string request_id) {
        WpdAgentV4ResponseExpectation expectation(WpdAgentV4Operation::Hello, std::move(request_id));
        expectation.first_hello = true;
        return expectation;
    }

    // A later hello: the cameras it lists are the registered ones. A hello of another stage is
    // not a version mismatch here: it is invalid.
    [[nodiscard]] static WpdAgentV4ResponseExpectation ForHello(
        std::string request_id, std::vector<std::string> registered_aliases) {
        WpdAgentV4ResponseExpectation expectation(WpdAgentV4Operation::Hello, std::move(request_id));
        expectation.registered_aliases = std::move(registered_aliases);
        return expectation;
    }

    // A state lists exactly the registered cameras, in the order of `hello`.
    [[nodiscard]] static WpdAgentV4ResponseExpectation ForState(
        std::string request_id, std::vector<std::string> registered_aliases) {
        WpdAgentV4ResponseExpectation expectation(WpdAgentV4Operation::State, std::move(request_id));
        expectation.registered_aliases = std::move(registered_aliases);
        return expectation;
    }

    // The answer to a press repeats the press that was sent; a PressNotAllowed
    // carries a code of that press.
    [[nodiscard]] static WpdAgentV4ResponseExpectation ForPress(std::string request_id, WpdAgentV4PressPayload sent) {
        WpdAgentV4ResponseExpectation expectation(WpdAgentV4Operation::Press, std::move(request_id));
        expectation.refused_press = sent.press;
        expectation.press = std::move(sent);
        return expectation;
    }

    // The frame is from the camera that was asked for, which is a registered one.
    [[nodiscard]] static WpdAgentV4ResponseExpectation ForFrame(
        std::string request_id, std::string camera_alias, std::vector<std::string> registered_aliases) {
        WpdAgentV4ResponseExpectation expectation(WpdAgentV4Operation::Frame, std::move(request_id));
        expectation.camera_alias = std::move(camera_alias);
        expectation.registered_aliases = std::move(registered_aliases);
        return expectation;
    }

    [[nodiscard]] static WpdAgentV4ResponseExpectation ForCompositeFrame(std::string request_id) {
        return WpdAgentV4ResponseExpectation(WpdAgentV4Operation::CompositeFrame, std::move(request_id));
    }

    // Only a refusal is read. Without the press, a PressNotAllowed cannot be
    // held to the codes of its press, so it is invalid here.
    [[nodiscard]] static WpdAgentV4ResponseExpectation ForRefusal(std::string request_id) {
        WpdAgentV4ResponseExpectation expectation(WpdAgentV4Operation::Hello, std::move(request_id));
        expectation.refusal_only = true;
        return expectation;
    }

    // Only a refusal of this press is read.
    [[nodiscard]] static WpdAgentV4ResponseExpectation ForPressRefusal(std::string request_id, WpdAgentV4Press press) {
        WpdAgentV4ResponseExpectation expectation(WpdAgentV4Operation::Press, std::move(request_id));
        expectation.refused_press = press;
        expectation.refusal_only = true;
        return expectation;
    }

    WpdAgentV4Operation operation;
    std::string request_id;
    std::vector<std::string> registered_aliases;
    std::string camera_alias;
    // For a press: the payload that was sent. The answer must repeat it.
    std::optional<WpdAgentV4PressPayload> press;
    // The press a PressNotAllowed answers.
    std::optional<WpdAgentV4Press> refused_press;
    bool refusal_only{false};
    // Set only by ForFirstHello.
    bool first_hello{false};

private:
    WpdAgentV4ResponseExpectation(WpdAgentV4Operation operation_in, std::string request_id_in)
        : operation(operation_in), request_id(std::move(request_id_in)) {}
};

struct WpdAgentV4ResponseParse {
    // True exactly when the verdict is Valid.
    bool ok{false};
    WpdAgentV4ReaderVerdict verdict{WpdAgentV4ReaderVerdict::Invalid};
    WpdAgentV4Response response;
    // A fixed sentence naming the rule that was broken, or the kind of the other
    // version. Valid when !ok. It does not repeat anything from the response.
    std::string violation;
};

namespace wpd_agent_v4_detail {

using wpd_agent_v3_detail::ReadRows;

[[nodiscard]] inline const char* ReadHelloPayload(const JsonValue& payload, WpdAgentV4HelloPayload& out) {
    if (!HasExactKeys(payload, {"stage", "cameras", "presses", "stepPosition", "pressRefusals"})) {
        return "the hello payload fields are not the documented fields";
    }
    const std::optional<std::uint32_t> stage = ReadCount(payload.object.at("stage"), kWpdAgentV4Stage, kWpdAgentV4Stage);
    if (!stage.has_value()) return "the stage is not the supported stage";
    const JsonValue* cameras = Member(payload, "cameras", JsonKind::array);
    const JsonValue* presses = Member(payload, "presses", JsonKind::array);
    const JsonValue* step = Member(payload, "stepPosition", JsonKind::object);
    const JsonValue* refusals = Member(payload, "pressRefusals", JsonKind::array);
    if (cameras == nullptr || presses == nullptr || step == nullptr || refusals == nullptr) {
        return "a hello field has the wrong type";
    }
    out = WpdAgentV4HelloPayload{};
    out.stage = *stage;
    for (const auto& element : cameras->array) {
        if (element.kind != JsonKind::string) return "a camera alias is not a string";
        out.cameras.push_back(element.string);
    }
    if (!IsValidWpdAgentAliasList(out.cameras)) return "the camera alias list is not allowed";
    if (presses->array.size() != kWpdAgentV4Presses.size()) return "the press table is not the fixed table";
    for (std::size_t index = 0; index < kWpdAgentV4Presses.size(); ++index) {
        if (presses->array[index].kind != JsonKind::string ||
            presses->array[index].string != WpdAgentV4PressName(kWpdAgentV4Presses[index])) {
            return "the press table is not the fixed table";
        }
    }
    if (!HasExactKeys(*step, {"cameras", "directions", "sizes"})) {
        return "the step position fields are not the documented fields";
    }
    const JsonValue* step_cameras = Member(*step, "cameras", JsonKind::array);
    const JsonValue* directions = Member(*step, "directions", JsonKind::array);
    const JsonValue* sizes = Member(*step, "sizes", JsonKind::array);
    if (step_cameras == nullptr || directions == nullptr || sizes == nullptr) {
        return "a step position field has the wrong type";
    }
    for (const auto& element : step_cameras->array) {
        if (element.kind != JsonKind::string) return "a movable camera is not an alias string";
        out.movable_cameras.push_back(element.string);
    }
    if (directions->array.size() != kWpdAgentV2Directions.size()) return "the direction table is not the fixed table";
    for (std::size_t index = 0; index < kWpdAgentV2Directions.size(); ++index) {
        if (directions->array[index].kind != JsonKind::string ||
            directions->array[index].string != WpdAgentV2DirectionName(kWpdAgentV2Directions[index])) {
            return "the direction table is not the fixed table";
        }
    }
    for (const auto& element : sizes->array) {
        if (!HasExactKeys(element, {"size", "text"})) return "a size entry has fields that are not the documented fields";
        const JsonValue* size = Member(element, "size", JsonKind::string);
        const JsonValue* text = Member(element, "text", JsonKind::string);
        if (size == nullptr || text == nullptr) return "a size entry field has the wrong type";
        const auto known = WpdAgentV2StepSizeFromName(size->string);
        if (!known.has_value()) return "a step size is not in the size table";
        out.sizes.push_back(WpdAgentV2StepSizeText{*known, text->string});
    }
    for (const auto& element : refusals->array) {
        if (!HasExactKeys(element, {"code", "text"})) {
            return "a refusal sentence entry has fields that are not the documented fields";
        }
        const JsonValue* code = Member(element, "code", JsonKind::string);
        const JsonValue* text = Member(element, "text", JsonKind::string);
        if (code == nullptr || text == nullptr) return "a refusal sentence entry field has the wrong type";
        const auto known = WpdAgentV4PressCodeFromName(code->string);
        if (!known.has_value()) return "a refusal code is not a known code";
        out.press_refusals.push_back(WpdAgentV4PressRefusalText{*known, text->string});
    }
    return CheckWpdAgentV4Hello(out);
}

[[nodiscard]] inline const char* ReadCalibration(const JsonValue& value, WpdAgentV4Calibration& out) {
    if (!HasExactKeys(value, {"phase", "flowSerial", "entryRows", "rows", "busy", "choices", "outcome", "inForce",
                              "suggest"})) {
        return "the calibration fields are not the documented fields";
    }
    const JsonValue* phase = Member(value, "phase", JsonKind::string);
    const JsonValue* busy = Member(value, "busy", JsonKind::boolean);
    const JsonValue* choices = Member(value, "choices", JsonKind::array);
    const JsonValue* in_force = Member(value, "inForce", JsonKind::object);
    if (phase == nullptr || busy == nullptr || choices == nullptr || in_force == nullptr) {
        return "a calibration field has the wrong type";
    }
    out = WpdAgentV4Calibration{};
    const auto known_phase = WpdAgentV4CalibrationPhaseFromName(phase->string);
    if (!known_phase.has_value()) return "a calibration step is not a known step";
    out.phase = *known_phase;
    const auto flow = ReadCount(value.object.at("flowSerial"), 1U, kWpdAgentV4MaxCounter);
    if (!flow.has_value()) return "the flow serial is out of range";
    out.flow_serial = *flow;
    out.busy = busy->boolean;
    if (const char* reason = ReadRows(value.object.at("entryRows"), out.entry_rows)) return reason;
    if (const char* reason = ReadRows(value.object.at("rows"), out.rows)) return reason;

    for (const auto& element : choices->array) {
        if (!HasExactKeys(element, {"action", "label", "enabled", "reason", "safe"})) {
            return "a choice has fields that are not the documented fields";
        }
        const JsonValue* action = Member(element, "action", JsonKind::string);
        const JsonValue* label = Member(element, "label", JsonKind::string);
        const JsonValue* enabled = Member(element, "enabled", JsonKind::boolean);
        const JsonValue* reason = Member(element, "reason", JsonKind::string);
        const JsonValue* safe = Member(element, "safe", JsonKind::boolean);
        if (action == nullptr || label == nullptr || enabled == nullptr || reason == nullptr || safe == nullptr) {
            return "a choice field has the wrong type";
        }
        const auto known_action = WpdAgentV4CalibrationActionFromName(action->string);
        if (!known_action.has_value()) return "a choice action is not a known action";
        out.choices.push_back(WpdAgentV4CalibrationChoice{*known_action, label->string, enabled->boolean, reason->string, safe->boolean});
    }

    const JsonValue& outcome = value.object.at("outcome");
    if (outcome.kind != JsonKind::null_value) {
        if (!HasExactKeys(outcome, {"outcomeId", "verdict", "unverifiedKind", "runId", "images", "seamColumns"})) {
            return "the outcome fields are not the documented fields";
        }
        const JsonValue* verdict = Member(outcome, "verdict", JsonKind::string);
        const JsonValue* kind = Member(outcome, "unverifiedKind", JsonKind::string);
        const JsonValue* run_id = Member(outcome, "runId", JsonKind::string);
        const JsonValue* images = Member(outcome, "images", JsonKind::array);
        if (verdict == nullptr || kind == nullptr || run_id == nullptr || images == nullptr) {
            return "an outcome field has the wrong type";
        }
        const auto known_verdict = WpdAgentV4VerdictFromName(verdict->string);
        if (!known_verdict.has_value()) return "an outcome verdict is not a known verdict";
        const auto known_kind = WpdAgentV4UnverifiedKindFromName(kind->string);
        if (!known_kind.has_value()) return "an unverified kind is not a known kind";
        const auto outcome_id = ReadCount(outcome.object.at("outcomeId"), 1U, kWpdAgentV4MaxCounter);
        if (!outcome_id.has_value()) return "an outcome id is out of range";
        WpdAgentV4CalibrationOutcome read;
        read.outcome_id = *outcome_id;
        read.verdict = *known_verdict;
        read.unverified_kind = *known_kind;
        read.run_id = run_id->string;
        for (const auto& element : images->array) {
            if (!HasExactKeys(element, {"part", "sha256", "bytes"})) {
                return "an outcome image has fields that are not the documented fields";
            }
            const JsonValue* part = Member(element, "part", JsonKind::string);
            const JsonValue* sha256 = Member(element, "sha256", JsonKind::string);
            if (part == nullptr || sha256 == nullptr) return "an outcome image field has the wrong type";
            const auto known_part = WpdAgentV4ImagePartFromName(part->string);
            if (!known_part.has_value()) return "an outcome image part is not a known part";
            const auto bytes = ReadCount(element.object.at("bytes"), 1U, kWpdAgentV4MaxCounter);
            if (!bytes.has_value()) return "an outcome image size is out of range";
            read.images.push_back(WpdAgentV4CalibrationImage{*known_part, sha256->string, *bytes});
        }
        const JsonValue& columns = outcome.object.at("seamColumns");
        if (columns.kind != JsonKind::null_value) {
            if (!HasExactKeys(columns, {"newPx", "previousPx"})) return "the seam columns are not the documented fields";
            const auto new_px = ReadCount(columns.object.at("newPx"), 0U, kWpdAgentV4MaxCounter);
            if (!new_px.has_value()) return "a seam column is out of range";
            WpdAgentV4SeamColumns read_columns;
            read_columns.new_px = *new_px;
            const JsonValue& previous = columns.object.at("previousPx");
            if (previous.kind != JsonKind::null_value) {
                const auto previous_px = ReadCount(previous, 0U, kWpdAgentV4MaxCounter);
                if (!previous_px.has_value()) return "the previous seam column is not null or a whole number in range";
                read_columns.previous_px = *previous_px;
            }
            read.seam_columns = read_columns;
        }
        out.outcome = std::move(read);
    }

    if (!HasExactKeys(*in_force, {"sequence", "mark", "chip", "rows"})) {
        return "the condition in force has fields that are not the documented fields";
    }
    const JsonValue* mark = Member(*in_force, "mark", JsonKind::string);
    const JsonValue* chip = Member(*in_force, "chip", JsonKind::string);
    if (mark == nullptr || chip == nullptr) return "a field of the condition in force has the wrong type";
    const auto known_mark = WpdAgentV4MarkFromName(mark->string);
    if (!known_mark.has_value()) return "a mark of the condition in force is not a known mark";
    out.in_force.mark = *known_mark;
    out.in_force.chip = chip->string;
    const JsonValue& sequence = in_force->object.at("sequence");
    if (sequence.kind != JsonKind::null_value) {
        const auto read_sequence = ReadCount(sequence, 1U, kWpdAgentV4MaxSequence);
        if (!read_sequence.has_value()) return "the sequence of the condition in force is not null or a number in range";
        out.in_force.sequence = *read_sequence;
    }
    if (const char* reason = ReadRows(in_force->object.at("rows"), out.in_force.rows)) return reason;

    const JsonValue& suggest = value.object.at("suggest");
    if (suggest.kind != JsonKind::null_value) {
        if (!HasExactKeys(suggest, {"rows"})) return "the suggestion fields are not the documented fields";
        std::vector<WpdAgentV4Row> rows;
        if (const char* reason = ReadRows(suggest.object.at("rows"), rows)) return reason;
        out.suggest = std::move(rows);
    }
    return nullptr;
}

[[nodiscard]] inline const char* ReadStatePayload(const JsonValue& payload, WpdAgentV4StatePayload& out) {
    if (!HasExactKeys(payload, {"cameras", "presses", "composite", "placement", "level", "stepPosition", "capture",
                                "holds", "holdsReadable", "settings", "calibration"})) {
        return "the state payload fields are not the documented fields";
    }
    const JsonValue* presses = Member(payload, "presses", JsonKind::array);
    const JsonValue* capture = Member(payload, "capture", JsonKind::object);
    const JsonValue* calibration = Member(payload, "calibration", JsonKind::object);
    if (presses == nullptr || capture == nullptr || calibration == nullptr) return "a state field has the wrong type";
    if (!HasExactKeys(*capture, {"status", "purpose", "rows", "allowed", "result"})) {
        return "the capture fields are not the documented fields";
    }
    const JsonValue* purpose = Member(*capture, "purpose", JsonKind::string);
    const JsonValue* allowed = Member(*capture, "allowed", JsonKind::object);
    if (purpose == nullptr || allowed == nullptr) return "a capture field has the wrong type";
    if (!HasExactKeys(*allowed, {"allowed", "code", "reason"})) {
        return "the fields of capture.allowed are not the documented fields";
    }
    const JsonValue* allowed_code = Member(*allowed, "code", JsonKind::string);
    if (allowed_code == nullptr) return "a field of capture.allowed has the wrong type";

    // The press table: twelve entries.
    if (presses->array.size() != kWpdAgentV4Presses.size()) return "the press table is not the fixed table";
    std::vector<WpdAgentV4PressStatus> read_presses;
    for (const auto& element : presses->array) {
        if (!HasExactKeys(element, {"press", "allowed", "reason"})) {
            return "a press entry has fields that are not the documented fields";
        }
        const JsonValue* press = Member(element, "press", JsonKind::string);
        const JsonValue* press_allowed = Member(element, "allowed", JsonKind::boolean);
        const JsonValue* reason = Member(element, "reason", JsonKind::string);
        if (press == nullptr || press_allowed == nullptr || reason == nullptr) return "a press entry field has the wrong type";
        const auto known_press = WpdAgentV4PressFromName(press->string);
        if (!known_press.has_value()) return "a press is not in the press table";
        read_presses.push_back(WpdAgentV4PressStatus{*known_press, press_allowed->boolean, reason->string});
    }

    const auto known_purpose = WpdAgentV4CapturePurposeFromName(purpose->string);
    if (!known_purpose.has_value()) return "a capture purpose is not a known purpose";
    std::optional<WpdAgentV4PressCode> read_code;
    if (!allowed_code->string.empty()) {
        read_code = WpdAgentV4PressCodeFromName(allowed_code->string);
        if (!read_code.has_value()) return "the code of capture.allowed is not a known code";
    }

    // What v3 reads in the same way is read by the reader of v3 from a copy that has the shape of a v3 state: the
    // first seven presses, a capture without its purpose, and a code of capture.allowed that v3 knows (none; the
    // code was read above), and without the calibration.
    JsonValue base_json = payload;
    base_json.object.erase("calibration");
    base_json.object.at("presses").array.resize(kWpdAgentV3Presses.size());
    JsonValue& base_capture = base_json.object.at("capture");
    base_capture.object.erase("purpose");
    JsonValue& base_code = base_capture.object.at("allowed").object.at("code");
    base_code = JsonValue{};
    base_code.kind = JsonKind::string;
    WpdAgentV3StatePayload base;
    if (const char* reason = wpd_agent_v3_detail::ReadStatePayload(base_json, base)) return reason;

    out = WpdAgentV4StatePayload{};
    out.cameras = std::move(base.cameras);
    out.presses = std::move(read_presses);
    out.composite = std::move(base.composite);
    out.placement = base.placement;
    out.level = std::move(base.level);
    out.step_cameras = std::move(base.step_cameras);
    out.capture.status = base.capture.status;
    out.capture.purpose = *known_purpose;
    out.capture.rows = std::move(base.capture.rows);
    out.capture.allowed.allowed = base.capture.allowed.allowed;
    out.capture.allowed.reason = std::move(base.capture.allowed.reason);
    out.capture.allowed.code = read_code;
    out.capture.result = std::move(base.capture.result);
    out.holds = std::move(base.holds);
    out.holds_readable = base.holds_readable;
    out.settings = std::move(base.settings);
    return ReadCalibration(*calibration, out.calibration);
}

[[nodiscard]] inline const char* ReadPressPayload(const JsonValue& payload, WpdAgentV4PressPayload& out) {
    const JsonValue* press = Member(payload, "press", JsonKind::string);
    if (press == nullptr) {
        return payload.object.contains("press") ? "a press field has the wrong type"
                                                 : "the press payload fields are not the documented fields";
    }
    const auto known_press = WpdAgentV4PressFromName(press->string);
    if (!known_press.has_value()) return "a press is not in the press table";
    if (!PressFieldsMatch(payload, *known_press)) return "the press payload fields are not the documented fields";
    const JsonValue* press_id = Member(payload, "pressId", JsonKind::string);
    if (press_id == nullptr) return "a press field has the wrong type";
    if (!IsWpdAgentPressId(press_id->string)) return "the press id is not a valid press id";
    out = WpdAgentV4PressPayload{};
    out.press = *known_press;
    out.press_id = press_id->string;
    if (*known_press == WpdAgentV4Press::StepPosition) {
        const JsonValue* alias = Member(payload, "cameraAlias", JsonKind::string);
        const JsonValue* direction = Member(payload, "direction", JsonKind::string);
        const JsonValue* size = Member(payload, "size", JsonKind::string);
        if (alias == nullptr || direction == nullptr || size == nullptr) return "a press field has the wrong type";
        if (!IsWpdAgentCameraAlias(alias->string)) return "the camera alias has the wrong shape";
        const auto known_direction = WpdAgentV2DirectionFromName(direction->string);
        if (!known_direction.has_value()) return "a direction is not in the direction table";
        const auto known_size = WpdAgentV2StepSizeFromName(size->string);
        if (!known_size.has_value()) return "a step size is not in the size table";
        out.camera_alias = alias->string;
        out.direction = *known_direction;
        out.size = *known_size;
    }
    if (PressHasSeenSerial(*known_press)) {
        const auto seen = ReadCount(payload.object.at("seenSerial"), 0U, kWpdAgentV4MaxCounter);
        if (!seen.has_value()) return "the seen serial is out of range";
        out.seen_serial = *seen;
    }
    if (*known_press == WpdAgentV4Press::ReleaseCameraHold) {
        const auto seen = ReadCount(payload.object.at("seenHoldSerial"), 1U, kWpdAgentV4MaxCounter);
        if (!seen.has_value()) return "the seen hold serial is out of range";
        out.seen_hold_serial = *seen;
    }
    if (*known_press == WpdAgentV4Press::ApproveCaptureSettings) {
        const auto seen = ReadCount(payload.object.at("seenSettingsSerial"), 1U, kWpdAgentV4MaxCounter);
        if (!seen.has_value()) return "the seen settings serial is out of range";
        out.seen_settings_serial = *seen;
    }
    if (*known_press == WpdAgentV4Press::RecalibrationShoot) {
        const JsonValue* shot = Member(payload, "shot", JsonKind::string);
        if (shot == nullptr) return "a press field has the wrong type";
        const auto known_shot = WpdAgentV4ShotFromName(shot->string);
        if (!known_shot.has_value()) return "a shot is not in the shot table";
        out.shot = *known_shot;
    }
    if (*known_press == WpdAgentV4Press::RecalibrationDecide) {
        const JsonValue* decision = Member(payload, "decision", JsonKind::string);
        if (decision == nullptr) return "a press field has the wrong type";
        const auto known_decision = WpdAgentV4DecisionFromName(decision->string);
        if (!known_decision.has_value()) return "a decision is not in the decision table";
        out.decision = *known_decision;
    }
    if (PressHasSeenFlowSerial(*known_press)) {
        const auto seen = ReadCount(payload.object.at("seenFlowSerial"), 1U, kWpdAgentV4MaxCounter);
        if (!seen.has_value()) return "the seen flow serial is out of range";
        out.seen_flow_serial = *seen;
    }
    if (*known_press == WpdAgentV4Press::RecalibrationDecide) {
        const auto seen = ReadCount(payload.object.at("seenOutcomeId"), 1U, kWpdAgentV4MaxCounter);
        if (!seen.has_value()) return "the seen outcome id is out of range";
        out.seen_outcome_id = *seen;
    }
    return nullptr;
}

[[nodiscard]] inline bool SamePressPayload(const WpdAgentV4PressPayload& left, const WpdAgentV4PressPayload& right) {
    if (left.press != right.press || left.press_id != right.press_id) return false;
    switch (left.press) {
    case WpdAgentV4Press::StartLive:
    case WpdAgentV4Press::StopLive:
    case WpdAgentV4Press::RecalibrationOpen:
        return true;
    case WpdAgentV4Press::StepPosition:
        return left.camera_alias == right.camera_alias && left.direction == right.direction &&
               left.size == right.size && left.seen_serial == right.seen_serial;
    case WpdAgentV4Press::CapturePair:
    case WpdAgentV4Press::ReturnToAutomatic:
        return left.seen_serial == right.seen_serial;
    case WpdAgentV4Press::ReleaseCameraHold:
        return left.seen_hold_serial == right.seen_hold_serial;
    case WpdAgentV4Press::ApproveCaptureSettings:
        return left.seen_settings_serial == right.seen_settings_serial;
    case WpdAgentV4Press::RecalibrationShoot:
        return left.shot == right.shot && left.seen_flow_serial == right.seen_flow_serial;
    case WpdAgentV4Press::RecalibrationAbort:
    case WpdAgentV4Press::RecalibrationLeave:
        return left.seen_flow_serial == right.seen_flow_serial;
    case WpdAgentV4Press::RecalibrationDecide:
        return left.decision == right.decision && left.seen_flow_serial == right.seen_flow_serial &&
               left.seen_outcome_id == right.seen_outcome_id;
    }
    return false;
}

// The refusal of the protocol identity that a v3 Agent answers to any v4 request: the v3 envelope, the id of the
// request, the code WpdDualProtocolRequired and the fixed sentence of v3 as the one member of the payload.
[[nodiscard]] inline bool IsV3ProtocolRefusal(
    const JsonValue& root, const JsonValue& payload, std::string_view expected_request_id) {
    const JsonValue* simulation = Member(root, "simulation", JsonKind::boolean);
    const JsonValue* marker = Member(root, "marker", JsonKind::string);
    const JsonValue* request_id = Member(root, "requestId", JsonKind::string);
    const JsonValue* success = Member(root, "success", JsonKind::boolean);
    const JsonValue* result_code = Member(root, "resultCode", JsonKind::string);
    if (simulation == nullptr || marker == nullptr || request_id == nullptr || success == nullptr ||
        result_code == nullptr) {
        return false;
    }
    if (simulation->boolean || marker->string != kWpdAgentMarker || request_id->string != expected_request_id ||
        success->boolean ||
        result_code->string != WpdAgentV3RejectionCode(WpdAgentV3Rejection::WpdDualProtocolRequired)) {
        return false;
    }
    if (!HasExactKeys(payload, {"detail"})) return false;
    const JsonValue* detail = Member(payload, "detail", JsonKind::string);
    return detail != nullptr && detail->string == kWpdAgentV3ProtocolRequiredDetail;
}

} // namespace wpd_agent_v4_detail

// Reads one response the way the WPF client must. A field the document does not
// name, a field that is missing, a value outside its range, a sentence that
// breaks the text rules or any of the checks 1 to 26 of the document makes the
// whole response invalid. A refusal must carry exactly the fixed sentence of its
// code, and a PressNotAllowed a code of the press it answers.
//
// Only the answer to the first `hello` can be a version mismatch, and only these
// two: the v3 refusal of the protocol identity (what a v3 Agent answers to any v4
// request), and a successful hello in the v4 envelope whose stage is a whole
// number other than 4 (the other members are not read). Everything else that is
// not valid is invalid, whatever the neighbouring version it looks like.
[[nodiscard]] inline WpdAgentV4ResponseParse ParseWpdAgentV4Response(
    std::string_view json, const WpdAgentV4ResponseExpectation& expectation) {
    using namespace wpd_agent_v4_detail;
    WpdAgentV4ResponseParse result;
    const auto invalid = [&result](const char* reason) -> WpdAgentV4ResponseParse {
        result.ok = false;
        result.verdict = WpdAgentV4ReaderVerdict::Invalid;
        result.response = WpdAgentV4Response{};
        result.violation = reason;
        return result;
    };
    const auto mismatch = [&result](const char* reason) -> WpdAgentV4ResponseParse {
        result.ok = false;
        result.verdict = WpdAgentV4ReaderVerdict::VersionMismatch;
        result.response = WpdAgentV4Response{};
        result.violation = reason;
        return result;
    };

    if (!IsWpdAgentRequestId(expectation.request_id)) {
        return invalid("the expectation does not hold the id of the request");
    }
    if (json.size() > kWpdAgentMaxResponseBytes) return invalid("the response is too large");
    JsonValue root;
    try {
        root = Parser<kWpdAgentMaxResponseBytes>(json).Parse();
    } catch (const JsonReadFailure&) {
        return invalid("the response is not strict JSON");
    }
    if (root.kind != JsonKind::object || JsonDepth(root) > kWpdAgentMaxJsonDepth) {
        return invalid("the response is not a JSON object of allowed depth");
    }
    if (!HasExactKeys(root, {"schemaVersion", "simulation", "marker", "requestId", "success", "resultCode", "payload"})) {
        return invalid("the envelope fields are not the documented fields");
    }
    const JsonValue* schema = Member(root, "schemaVersion", JsonKind::string);
    const JsonValue* simulation = Member(root, "simulation", JsonKind::boolean);
    const JsonValue* marker = Member(root, "marker", JsonKind::string);
    const JsonValue* request_id = Member(root, "requestId", JsonKind::string);
    const JsonValue* success = Member(root, "success", JsonKind::boolean);
    const JsonValue* result_code = Member(root, "resultCode", JsonKind::string);
    const JsonValue* payload = Member(root, "payload", JsonKind::object);
    if (schema == nullptr || simulation == nullptr || marker == nullptr || request_id == nullptr ||
        success == nullptr || result_code == nullptr || payload == nullptr) {
        return invalid("an envelope field has the wrong type");
    }
    if (schema->string == kWpdAgentV3SchemaVersion) {
        // The one answer of another version that the first hello may meet.
        if (expectation.first_hello && !expectation.refusal_only && IsV3ProtocolRefusal(root, *payload, expectation.request_id)) {
            return mismatch("the answer is the v3 refusal of the protocol identity");
        }
        return invalid("the envelope is not the WPD dual v4 envelope");
    }
    if (schema->string != kWpdAgentV4SchemaVersion || simulation->boolean || marker->string != kWpdAgentMarker) {
        return invalid("the envelope is not the WPD dual v4 envelope");
    }
    if (!IsWpdAgentRequestId(request_id->string)) return invalid("the request id has the wrong shape");
    if (request_id->string != expectation.request_id &&
        (success->boolean || request_id->string != kWpdAgentRejectedRequestId)) {
        return invalid("the request id is not the id of the request");
    }

    WpdAgentV4Response response;
    response.success = success->boolean;
    response.request_id = request_id->string;
    response.result_code = result_code->string;

    if (!success->boolean) {
        // Check 1.
        const std::optional<WpdAgentV4Rejection> rejection = WpdAgentV4RejectionFromCode(result_code->string);
        if (!rejection.has_value()) return invalid("the refusal code is not a known code");
        const bool not_allowed = *rejection == WpdAgentV4Rejection::PressNotAllowed;
        const bool fields = not_allowed ? HasExactKeys(*payload, {"detail", "code"}) : HasExactKeys(*payload, {"detail"});
        if (!fields) return invalid("the refusal payload fields are not the documented fields");
        const JsonValue* detail = Member(*payload, "detail", JsonKind::string);
        if (detail == nullptr) return invalid("the refusal detail has the wrong type");
        if (detail->string.empty() || !IsValidWpdAgentText(detail->string, kWpdAgentMaxDetailBytes)) {
            return invalid("the refusal detail is not allowed");
        }
        if (detail->string != WpdAgentV4RejectionDetail(*rejection)) {
            return invalid("the refusal detail is not the fixed sentence of the code");
        }
        WpdAgentV4RefusalPayload refusal;
        refusal.detail = detail->string;
        if (not_allowed) {
            const JsonValue* code = Member(*payload, "code", JsonKind::string);
            if (code == nullptr) return invalid("the refusal code field has the wrong type");
            const auto known = WpdAgentV4PressCodeFromName(code->string);
            if (!known.has_value()) return invalid("the code of PressNotAllowed is not a known code");
            if (!expectation.refused_press.has_value()) {
                return invalid("the expectation does not hold the press that was refused");
            }
            // Check 25.
            if (!IsWpdAgentV4PressCodeOf(*expectation.refused_press, *known)) {
                return invalid("the code of PressNotAllowed is not a code of the press");
            }
            refusal.code = *known;
        }
        response.payload = std::move(refusal);
        result.ok = true;
        result.verdict = WpdAgentV4ReaderVerdict::Valid;
        result.response = std::move(response);
        return result;
    }
    if (expectation.refusal_only) return invalid("the expectation is for a refusal and this is a success");

    const std::optional<WpdAgentV4Operation> operation = [&]() -> std::optional<WpdAgentV4Operation> {
        for (const WpdAgentV4Operation candidate :
             {WpdAgentV4Operation::Hello, WpdAgentV4Operation::State, WpdAgentV4Operation::Press,
              WpdAgentV4Operation::Frame, WpdAgentV4Operation::CompositeFrame}) {
            if (WpdAgentV2SuccessCode(candidate) == result_code->string) return candidate;
        }
        return std::nullopt;
    }();
    if (!operation.has_value()) return invalid("the success code is not a known code");
    if (expectation.operation != *operation) return invalid("the success code is not the code of the requested operation");

    switch (*operation) {
    case WpdAgentV4Operation::Hello: {
        // The first hello of another stage is another version, whatever else it holds. The stage has to be a whole
        // number (a text or 3.0 is not one) and not 4. A hello that is not the first is not read that way.
        if (expectation.first_hello) {
            const auto stage = payload->object.find("stage");
            if (stage != payload->object.end()) {
                const auto number = ReadCount(stage->second, 0U, kWpdAgentV4MaxCounter);
                if (number.has_value() && *number != kWpdAgentV4Stage) {
                    return mismatch("the hello is of another stage");
                }
            }
        }
        WpdAgentV4HelloPayload hello;
        if (const char* reason = ReadHelloPayload(*payload, hello)) return invalid(reason);
        if (!expectation.registered_aliases.empty() && hello.cameras != expectation.registered_aliases) {
            return invalid("the camera list is not the expected list");
        }
        response.payload = std::move(hello);
        break;
    }
    case WpdAgentV4Operation::State: {
        WpdAgentV4StatePayload state;
        if (const char* reason = ReadStatePayload(*payload, state)) return invalid(reason);
        if (expectation.registered_aliases.empty()) {
            return invalid("the expectation does not hold the registered cameras");
        }
        if (const char* reason = CheckWpdAgentV4StateRule(state, &expectation.registered_aliases)) {
            return invalid(reason);
        }
        response.payload = std::move(state);
        break;
    }
    case WpdAgentV4Operation::Press: {
        WpdAgentV4PressPayload press;
        if (const char* reason = ReadPressPayload(*payload, press)) return invalid(reason);
        if (!expectation.press.has_value()) return invalid("the expectation does not hold the press that was sent");
        if (!SamePressPayload(press, *expectation.press)) return invalid("the press is not the press that was sent");
        response.payload = std::move(press);
        break;
    }
    case WpdAgentV4Operation::Frame: {
        WpdAgentFramePayload frame;
        if (const char* reason = wpd_agent_v2_detail::ReadFramePayload(*payload, frame)) return invalid(reason);
        if (expectation.camera_alias.empty() || expectation.registered_aliases.empty()) {
            return invalid("the expectation does not hold the camera that was asked for");
        }
        if (frame.camera_alias != expectation.camera_alias) return invalid("the frame is not from the requested camera");
        if (std::find(expectation.registered_aliases.begin(), expectation.registered_aliases.end(),
                      frame.camera_alias) == expectation.registered_aliases.end()) {
            return invalid("the frame is from a camera that is not registered");
        }
        response.payload = std::move(frame);
        break;
    }
    case WpdAgentV4Operation::CompositeFrame: {
        WpdAgentV2CompositeFramePayload composite;
        if (const char* reason = wpd_agent_v2_detail::ReadCompositeFramePayload(*payload, composite)) {
            return invalid(reason);
        }
        response.payload = std::move(composite);
        break;
    }
    }
    result.ok = true;
    result.verdict = WpdAgentV4ReaderVerdict::Valid;
    result.response = std::move(response);
    return result;
}

} // namespace a0::phase0::experimental
