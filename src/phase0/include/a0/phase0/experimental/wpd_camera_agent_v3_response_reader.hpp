#pragma once

// The strict reader of the answers of the stage 3 Camera Agent
// (`a0.camera-agent.wpd-dual.v3`), and what it expects of the request it is
// answering. The Agent does not read answers; this is the model of the client
// side of the pipe (the checks 1 to 15 of the document), used by the tests of
// the codec and by the later tests that hold the Agent's answers to the rules.
//
// Besides a valid answer and a violation, the reader knows one more outcome: an
// answer that comes from another version of the agreement (the v2 refusal of
// the protocol identity, or a hello whose stage is not 3). That is a version
// mismatch: the Agent is not a v3 Agent, which is not the same as an Agent that
// cannot be trusted.

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v2.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v2_response_reader.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_af_area.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_af_area_joined.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_af_area_marks.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_calibration.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_composite_overlap.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_one_camera.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_result_adjust.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_result_originals.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_result_preview.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace a0::phase0::experimental {

enum class WpdAgentV3ReaderVerdict { Valid, Violation, VersionMismatch };

// The names of the verdicts, as the samples write them (`readerVerdict`).
[[nodiscard]] constexpr std::string_view WpdAgentV3ReaderVerdictName(WpdAgentV3ReaderVerdict verdict) noexcept {
    switch (verdict) {
    case WpdAgentV3ReaderVerdict::Valid: return "valid";
    case WpdAgentV3ReaderVerdict::Violation: return "violation";
    case WpdAgentV3ReaderVerdict::VersionMismatch: return "versionMismatch";
    }
    return {};
}

struct WpdAgentV3Response {
    bool success{false};
    std::string request_id;
    std::string result_code;
    std::variant<std::monostate, WpdAgentV3HelloPayload, WpdAgentV3StatePayload, WpdAgentV3PressPayload,
                 WpdAgentFramePayload, WpdAgentV2CompositeFramePayload, WpdAgentV3RefusalPayload,
                 WpdAgentV3RecordingDestinationPreparation, WpdAgentV3CameraSettings, WpdAgentV3SeamView,
                 WpdAgentV3Calibration, WpdAgentV3AfArea, WpdAgentV3OneCameraCapture, WpdAgentV3AfAreaJoinedAnswer, WpdAgentV3AfAreaMarks,
                 WpdAgentV3ResultAdjust, WpdAgentV3ResultPreview, WpdAgentV3SendsEnded, WpdAgentV3CompositeOverlap,
                 WpdAgentV3ResultOriginals>
        payload;
};

// What the reader knows about the request it is answering. As in v2 there is no
// default expectation: each operation has its own function, and what a function
// is not given is not left unchecked.
struct WpdAgentV3ResponseExpectation {
    // The first hello of an Agent: there is no list of registered cameras yet.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForFirstHello(std::string request_id) {
        return WpdAgentV3ResponseExpectation(WpdAgentV3Operation::Hello, std::move(request_id));
    }

    // A later hello: the cameras it lists are the registered ones.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForHello(
        std::string request_id, std::vector<std::string> registered_aliases) {
        WpdAgentV3ResponseExpectation expectation(WpdAgentV3Operation::Hello, std::move(request_id));
        expectation.registered_aliases = std::move(registered_aliases);
        return expectation;
    }

    // A state lists exactly the registered cameras, in the order of `hello`.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForState(
        std::string request_id, std::vector<std::string> registered_aliases) {
        WpdAgentV3ResponseExpectation expectation(WpdAgentV3Operation::State, std::move(request_id));
        expectation.registered_aliases = std::move(registered_aliases);
        return expectation;
    }

    // The answer to a press repeats the press that was sent; a PressNotAllowed
    // carries a code of that press.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForPress(std::string request_id, WpdAgentV3PressPayload sent) {
        WpdAgentV3ResponseExpectation expectation(WpdAgentV3Operation::Press, std::move(request_id));
        expectation.refused_press = sent.press;
        expectation.press = std::move(sent);
        return expectation;
    }

    // The frame is from the camera that was asked for, which is a registered one.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForFrame(
        std::string request_id, std::string camera_alias, std::vector<std::string> registered_aliases) {
        WpdAgentV3ResponseExpectation expectation(WpdAgentV3Operation::Frame, std::move(request_id));
        expectation.camera_alias = std::move(camera_alias);
        expectation.registered_aliases = std::move(registered_aliases);
        return expectation;
    }

    [[nodiscard]] static WpdAgentV3ResponseExpectation ForCompositeFrame(std::string request_id) {
        return WpdAgentV3ResponseExpectation(WpdAgentV3Operation::CompositeFrame, std::move(request_id));
    }

    [[nodiscard]] static WpdAgentV3ResponseExpectation ForRecordingDestinationPreparation(
        std::string request_id, std::vector<std::string> registered_aliases) {
        WpdAgentV3ResponseExpectation expectation(
            WpdAgentV3Operation::RecordingDestinationPreparation, std::move(request_id));
        expectation.registered_aliases = std::move(registered_aliases);
        return expectation;
    }

    // The settings screen of an Agent that offers it: one cell per registered camera, in the order of `hello`. An Agent that
    // does not offer it answers UnsupportedOperation, which is read as a refusal.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForCameraSettings(
        std::string request_id, std::vector<std::string> registered_aliases) {
        WpdAgentV3ResponseExpectation expectation(WpdAgentV3Operation::CameraSettings, std::move(request_id));
        expectation.registered_aliases = std::move(registered_aliases);
        return expectation;
    }

    // The seam view of an Agent that offers it. It needs nothing of the request: the registered cameras are not in it. An Agent that
    // does not offer it answers UnsupportedOperation, which is read as a refusal.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForSeamView(std::string request_id) {
        return WpdAgentV3ResponseExpectation(WpdAgentV3Operation::SeamView, std::move(request_id));
    }

    // The calibration of an Agent that offers it. It needs nothing of the request: the registered cameras are not in it. An Agent that
    // does not offer it answers UnsupportedOperation, which is read as a refusal.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForCalibration(std::string request_id) {
        return WpdAgentV3ResponseExpectation(WpdAgentV3Operation::Calibration, std::move(request_id));
    }

    // The AF area of an Agent that offers it: one entry for each registered camera, in the order of `hello`. An Agent that does not
    // offer it answers UnsupportedOperation, which is read as a refusal.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForAfArea(
        std::string request_id, std::vector<std::string> registered_aliases) {
        WpdAgentV3ResponseExpectation expectation(WpdAgentV3Operation::AfArea, std::move(request_id));
        expectation.registered_aliases = std::move(registered_aliases);
        return expectation;
    }

    // The joined AF area of an Agent that offers it (#442): one entry for each registered camera, in the order of `hello`. An Agent that
    // does not offer it answers UnsupportedOperation, which is read as a refusal.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForAfAreaJoined(
        std::string request_id, std::vector<std::string> registered_aliases) {
        WpdAgentV3ResponseExpectation expectation(WpdAgentV3Operation::AfAreaJoined, std::move(request_id));
        expectation.registered_aliases = std::move(registered_aliases);
        return expectation;
    }

    // The AF area marks of an Agent that offers it (#442): one entry for each registered camera, in the order of `hello`. An Agent that
    // does not offer it answers UnsupportedOperation, which is read as a refusal.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForAfAreaMarks(
        std::string request_id, std::vector<std::string> registered_aliases) {
        WpdAgentV3ResponseExpectation expectation(WpdAgentV3Operation::AfAreaMarks, std::move(request_id));
        expectation.registered_aliases = std::move(registered_aliases);
        return expectation;
    }

    // The hand adjustment of the result screen of an Agent that offers it (#445). It needs nothing of the request: the registered cameras
    // are not in it. An Agent that does not offer it answers UnsupportedOperation, which is read as a refusal.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForResultAdjust(std::string request_id) {
        return WpdAgentV3ResponseExpectation(WpdAgentV3Operation::ResultAdjust, std::move(request_id));
    }

    // The preview of the seam crops of the result screen of an Agent that offers it (#446). It needs nothing of the request: the registered
    // cameras are not in it, and the crop and the number that were asked for are compared by the caller. An Agent that does not offer it
    // answers UnsupportedOperation, which is read as a refusal.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForResultPreview(std::string request_id) {
        return WpdAgentV3ResponseExpectation(WpdAgentV3Operation::ResultPreview, std::move(request_id));
    }

    // Whether the Agent sends nothing more to any camera, of an Agent that offers it (#451). It needs nothing of the request: the
    // registered cameras are not in it. An Agent that does not offer it answers UnsupportedOperation, which is read as a refusal.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForSendsEnded(std::string request_id) {
        return WpdAgentV3ResponseExpectation(WpdAgentV3Operation::ReadSendsEnded, std::move(request_id));
    }

    // The overlap of the joined live picture of an Agent that offers it (#454). It needs nothing of the request: the registered cameras
    // are not in it, and the picture it belongs to is compared by the caller. An Agent that does not offer it answers UnsupportedOperation,
    // which is read as a refusal.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForCompositeOverlap(std::string request_id) {
        return WpdAgentV3ResponseExpectation(WpdAgentV3Operation::CompositeOverlap, std::move(request_id));
    }

    // The saved originals of the result on the screen of an Agent that offers it (#458): the cameras it names are registered cameras of
    // `hello`, once each. An Agent that does not offer it answers UnsupportedOperation, which is read as a refusal.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForResultOriginals(
        std::string request_id, std::vector<std::string> registered_aliases) {
        WpdAgentV3ResponseExpectation expectation(WpdAgentV3Operation::ResultOriginals, std::move(request_id));
        expectation.registered_aliases = std::move(registered_aliases);
        return expectation;
    }

    // The capture of one camera of an Agent that offers it: the cameras it lists are registered cameras, once each, in the order of
    // `hello` (not all of them need be there). An Agent that does not offer it answers UnsupportedOperation, which is read as a refusal.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForOneCameraCapture(
        std::string request_id, std::vector<std::string> registered_aliases) {
        WpdAgentV3ResponseExpectation expectation(WpdAgentV3Operation::OneCameraCapture, std::move(request_id));
        expectation.registered_aliases = std::move(registered_aliases);
        return expectation;
    }

    // Only a refusal is read. Without the press, a PressNotAllowed cannot be
    // held to the codes of its press, so it is a violation here.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForRefusal(std::string request_id) {
        WpdAgentV3ResponseExpectation expectation(WpdAgentV3Operation::Hello, std::move(request_id));
        expectation.refusal_only = true;
        return expectation;
    }

    // Only a refusal of this press is read.
    [[nodiscard]] static WpdAgentV3ResponseExpectation ForPressRefusal(std::string request_id, WpdAgentV3Press press) {
        WpdAgentV3ResponseExpectation expectation(WpdAgentV3Operation::Press, std::move(request_id));
        expectation.refused_press = press;
        expectation.refusal_only = true;
        return expectation;
    }

    WpdAgentV3Operation operation;
    std::string request_id;
    std::vector<std::string> registered_aliases;
    std::string camera_alias;
    // For a press: the payload that was sent. The answer must repeat it.
    std::optional<WpdAgentV3PressPayload> press;
    // The press a PressNotAllowed answers.
    std::optional<WpdAgentV3Press> refused_press;
    bool refusal_only{false};

private:
    WpdAgentV3ResponseExpectation(WpdAgentV3Operation operation_in, std::string request_id_in)
        : operation(operation_in), request_id(std::move(request_id_in)) {}
};

struct WpdAgentV3ResponseParse {
    // True exactly when the verdict is Valid.
    bool ok{false};
    WpdAgentV3ReaderVerdict verdict{WpdAgentV3ReaderVerdict::Violation};
    WpdAgentV3Response response;
    // A fixed sentence naming the rule that was broken, or the kind of the other
    // version. Valid when !ok. It does not repeat anything from the response.
    std::string violation;
};

namespace wpd_agent_v3_detail {

[[nodiscard]] inline const char* ReadRows(const JsonValue& value, std::vector<WpdAgentV3Row>& out) {
    out.clear();
    if (value.kind != JsonKind::array) return "a list of rows has the wrong type";
    for (const auto& element : value.array) {
        if (!HasExactKeys(element, {"kind", "text"})) return "a row has fields that are not the documented fields";
        const JsonValue* kind = Member(element, "kind", JsonKind::string);
        const JsonValue* text = Member(element, "text", JsonKind::string);
        if (kind == nullptr || text == nullptr) return "a row field has the wrong type";
        out.push_back(WpdAgentV3Row{kind->string, text->string});
    }
    return nullptr;
}

[[nodiscard]] inline const char* ReadConfirm(const JsonValue& value, WpdAgentV3Confirm& out) {
    if (!HasExactKeys(value, {"text", "accept", "cancel"})) {
        return "a confirmation has fields that are not the documented fields";
    }
    const JsonValue* text = Member(value, "text", JsonKind::string);
    const JsonValue* accept = Member(value, "accept", JsonKind::string);
    const JsonValue* cancel = Member(value, "cancel", JsonKind::string);
    if (text == nullptr || accept == nullptr || cancel == nullptr) return "a confirmation field has the wrong type";
    out = WpdAgentV3Confirm{text->string, accept->string, cancel->string};
    return nullptr;
}

[[nodiscard]] inline const char* ReadMeasure(const JsonValue& value, WpdAgentV3Measure& out) {
    if (value.kind != JsonKind::number || !IsWpdAgentV3MeasureLexeme(value.string)) {
        return "a measure is not a number of the allowed form";
    }
    out.lexeme = value.string;
    return nullptr;
}

[[nodiscard]] inline const char* ReadHelloPayload(const JsonValue& payload, WpdAgentV3HelloPayload& out) {
    if (!HasExactKeys(payload, {"stage", "cameras", "presses", "stepPosition", "pressRefusals"})) {
        return "the hello payload fields are not the documented fields";
    }
    const std::optional<std::uint32_t> stage = ReadCount(payload.object.at("stage"), kWpdAgentV3Stage, kWpdAgentV3Stage);
    if (!stage.has_value()) return "the stage is not the supported stage";
    const JsonValue* cameras = Member(payload, "cameras", JsonKind::array);
    const JsonValue* presses = Member(payload, "presses", JsonKind::array);
    const JsonValue* step = Member(payload, "stepPosition", JsonKind::object);
    const JsonValue* refusals = Member(payload, "pressRefusals", JsonKind::array);
    if (cameras == nullptr || presses == nullptr || step == nullptr || refusals == nullptr) {
        return "a hello field has the wrong type";
    }
    out = WpdAgentV3HelloPayload{};
    out.stage = *stage;
    for (const auto& element : cameras->array) {
        if (element.kind != JsonKind::string) return "a camera alias is not a string";
        out.cameras.push_back(element.string);
    }
    if (!IsValidWpdAgentAliasList(out.cameras)) return "the camera alias list is not allowed";
    if (presses->array.size() != kWpdAgentV3Presses.size()) return "the press table is not the fixed table";
    for (std::size_t index = 0; index < kWpdAgentV3Presses.size(); ++index) {
        if (presses->array[index].kind != JsonKind::string ||
            presses->array[index].string != WpdAgentV3PressName(kWpdAgentV3Presses[index])) {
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
        const auto known = WpdAgentV3PressCodeFromName(code->string);
        if (!known.has_value()) return "a refusal code is not a known code";
        out.press_refusals.push_back(WpdAgentV3PressRefusalText{*known, text->string});
    }
    return CheckWpdAgentV3Hello(out);
}

[[nodiscard]] inline const char* ReadPhotoTilt(const JsonValue& value, WpdAgentV3PhotoTilt& out) {
    if (!HasExactKeys(value, {"state", "figure", "old", "text"})) {
        return "a photo tilt has fields that are not the documented fields";
    }
    const JsonValue* state = Member(value, "state", JsonKind::string);
    const JsonValue* figure = Member(value, "figure", JsonKind::string);
    const JsonValue* old = Member(value, "old", JsonKind::boolean);
    const JsonValue* text = Member(value, "text", JsonKind::array);
    if (state == nullptr || figure == nullptr || old == nullptr || text == nullptr) {
        return "a photo tilt field has the wrong type";
    }
    const auto known_state = WpdAgentV3PhotoTiltStateFromName(state->string);
    if (!known_state.has_value()) return "a photo tilt state is not a known state";
    const auto known_figure = WpdAgentV3PhotoTiltFigureFromName(figure->string);
    if (!known_figure.has_value()) return "a photo tilt figure is not a known figure";
    out = WpdAgentV3PhotoTilt{};
    out.state = *known_state;
    out.figure = *known_figure;
    out.old = old->boolean;
    for (const auto& line : text->array) {
        if (line.kind != JsonKind::string) return "a photo tilt line is not a string";
        out.text.push_back(line.string);
    }
    return nullptr;
}

[[nodiscard]] inline const char* ReadResult(const JsonValue& value, WpdAgentV3Result& out) {
    // A result of a capture of one camera has one more field, `oneCamera`, as its last, and a composite made again from the saved photos
    // (#445) has one more field, `revision`, as its last; no result has both. Every other result has the nine it always had.
    const bool one_camera = value.kind == JsonKind::object && value.object.contains("oneCamera");
    const bool revised = value.kind == JsonKind::object && value.object.contains("revision");
    if (one_camera ? !HasExactKeys(value, {"runId", "kind", "cameraSide", "rows", "choices", "warnings", "record", "images",
                                           "seamColumn", "oneCamera"})
                   : revised ? !HasExactKeys(value, {"runId", "kind", "cameraSide", "rows", "choices", "warnings", "record", "images",
                                                     "seamColumn", "revision"})
                             : !HasExactKeys(value, {"runId", "kind", "cameraSide", "rows", "choices", "warnings", "record", "images",
                                                     "seamColumn"})) {
        return "the result fields are not the documented fields";
    }
    const JsonValue* run_id = Member(value, "runId", JsonKind::string);
    const JsonValue* kind = Member(value, "kind", JsonKind::string);
    const JsonValue* side = Member(value, "cameraSide", JsonKind::string);
    const JsonValue* choices = Member(value, "choices", JsonKind::array);
    const JsonValue* warnings = Member(value, "warnings", JsonKind::array);
    const JsonValue* record = Member(value, "record", JsonKind::object);
    const JsonValue* images = Member(value, "images", JsonKind::array);
    if (run_id == nullptr || kind == nullptr || side == nullptr || choices == nullptr || warnings == nullptr ||
        record == nullptr || images == nullptr) {
        return "a result field has the wrong type";
    }
    out = WpdAgentV3Result{};
    out.run_id = run_id->string;
    const auto known_kind = WpdAgentV3ResultKindFromName(kind->string);
    if (!known_kind.has_value()) return "a result kind is not a known kind";
    out.kind = *known_kind;
    const auto known_side = WpdAgentV3CameraSideFromName(side->string);
    if (!known_side.has_value()) return "a camera side is not a known side";
    out.camera_side = *known_side;
    if (const char* reason = ReadRows(value.object.at("rows"), out.rows)) return reason;
    for (const auto& element : choices->array) {
        if (element.kind != JsonKind::string) return "a choice is not a string";
        const auto known = WpdAgentV3ChoiceFromName(element.string);
        if (!known.has_value()) return "a choice is not a known choice";
        out.choices.push_back(*known);
    }
    for (const auto& element : warnings->array) {
        if (!HasExactKeys(element, {"code", "text"})) return "a warning has fields that are not the documented fields";
        const JsonValue* code = Member(element, "code", JsonKind::string);
        const JsonValue* text = Member(element, "text", JsonKind::string);
        if (code == nullptr || text == nullptr) return "a warning field has the wrong type";
        const auto known = WpdAgentV3WarningCodeFromName(code->string);
        if (!known.has_value()) return "a warning code is not in the list of codes";
        out.warnings.push_back(WpdAgentV3Warning{*known, text->string});
    }

    // record
    if (!HasExactKeys(*record, {"decision", "gate", "tolerance", "lastResort", "photoCorrection", "pastDeadline",
                                "overLine"})) {
        return "the record fields are not the documented fields";
    }
    const JsonValue* decision = Member(*record, "decision", JsonKind::string);
    const JsonValue* last_resort = Member(*record, "lastResort", JsonKind::string);
    const JsonValue* correction = Member(*record, "photoCorrection", JsonKind::string);
    const JsonValue* past_deadline = Member(*record, "pastDeadline", JsonKind::boolean);
    const JsonValue* over_line = Member(*record, "overLine", JsonKind::boolean);
    if (decision == nullptr || last_resort == nullptr || correction == nullptr || past_deadline == nullptr ||
        over_line == nullptr) {
        return "a record field has the wrong type";
    }
    const auto known_decision = WpdAgentV3RecordDecisionFromName(decision->string);
    if (!known_decision.has_value()) return "a record decision is not a known value";
    const auto known_correction = WpdAgentV3PhotoCorrectionFromName(correction->string);
    if (!known_correction.has_value()) return "a photo correction code is not in the list of codes";
    out.record.decision = *known_decision;
    out.record.last_resort = last_resort->string;
    out.record.photo_correction = *known_correction;
    out.record.past_deadline = past_deadline->boolean;
    out.record.over_line = over_line->boolean;
    const JsonValue& gate = record->object.at("gate");
    if (gate.kind != JsonKind::null_value) {
        if (!HasExactKeys(gate, {"maxPx", "linePx"})) return "the gate fields are not the documented fields";
        WpdAgentV3Gate read_gate;
        const JsonValue& max_px = gate.object.at("maxPx");
        if (max_px.kind != JsonKind::null_value) {
            WpdAgentV3Measure measure;
            if (const char* reason = ReadMeasure(max_px, measure)) return reason;
            read_gate.max_px = std::move(measure);
        }
        if (const char* reason = ReadMeasure(gate.object.at("linePx"), read_gate.line_px)) return reason;
        out.record.gate = std::move(read_gate);
    }
    const JsonValue& tolerance = record->object.at("tolerance");
    if (tolerance.kind != JsonKind::null_value) {
        if (!HasExactKeys(tolerance, {"px", "source"})) return "the tolerance fields are not the documented fields";
        const JsonValue* source = Member(tolerance, "source", JsonKind::string);
        if (source == nullptr) return "a tolerance field has the wrong type";
        WpdAgentV3Tolerance read_tolerance;
        if (const char* reason = ReadMeasure(tolerance.object.at("px"), read_tolerance.px)) return reason;
        read_tolerance.source = source->string;
        out.record.tolerance = std::move(read_tolerance);
    }

    // images
    for (const auto& element : images->array) {
        if (!HasExactKeys(element, {"role", "cameraAlias", "sha256", "bytes"})) {
            return "an image has fields that are not the documented fields";
        }
        const JsonValue* role = Member(element, "role", JsonKind::string);
        const JsonValue* sha256 = Member(element, "sha256", JsonKind::string);
        if (role == nullptr || sha256 == nullptr) return "an image field has the wrong type";
        const auto known_role = WpdAgentV3ImageRoleFromName(role->string);
        if (!known_role.has_value()) return "an image role is not a known role";
        const auto bytes = ReadCount(element.object.at("bytes"), 1U, kWpdAgentV3MaxCounter);
        if (!bytes.has_value()) return "an image size is out of range";
        WpdAgentV3Image image;
        image.role = *known_role;
        image.sha256 = sha256->string;
        image.bytes = *bytes;
        const JsonValue& alias = element.object.at("cameraAlias");
        if (alias.kind == JsonKind::string) {
            image.camera_alias = alias.string;
        } else if (alias.kind != JsonKind::null_value) {
            return "an image camera is not null or an alias";
        }
        out.images.push_back(std::move(image));
    }
    const JsonValue& seam = value.object.at("seamColumn");
    if (seam.kind != JsonKind::null_value) {
        const auto column = ReadCount(seam, 0U, kWpdAgentV3MaxCounter);
        if (!column.has_value()) return "the seam column is not null or a whole number in range";
        out.seam_column = *column;
    }
    if (one_camera) {
        const JsonValue* camera = Member(value, "oneCamera", JsonKind::string);
        if (camera == nullptr) return "the camera of a one-camera result has the wrong type";
        out.one_camera = camera->string;
    }
    if (revised && !one_camera) {
        const auto revision = ReadCount(value.object.at("revision"), 2U, kWpdAgentV3MaxResultRevision);
        if (!revision.has_value()) return "the version of a result is not a whole number in range";
        out.revision = *revision;
    }
    return nullptr;
}

[[nodiscard]] inline const char* ReadHold(const JsonValue& value, WpdAgentV3Hold& out) {
    if (!HasExactKeys(value, {"alias", "kind", "cause", "holdSerial", "rows", "resultRows", "action", "confirm"})) {
        return "a hold has fields that are not the documented fields";
    }
    const JsonValue* kind = Member(value, "kind", JsonKind::string);
    const JsonValue* action = Member(value, "action", JsonKind::string);
    if (kind == nullptr || action == nullptr) return "a hold field has the wrong type";
    out = WpdAgentV3Hold{};
    const auto known_kind = WpdAgentV3HoldKindFromName(kind->string);
    if (!known_kind.has_value()) return "a hold kind is not a known kind";
    out.kind = *known_kind;
    const JsonValue& alias = value.object.at("alias");
    if (alias.kind == JsonKind::string) {
        out.alias = alias.string;
    } else if (alias.kind != JsonKind::null_value) {
        return "a hold camera is not null or an alias";
    }
    const JsonValue& cause = value.object.at("cause");
    if (cause.kind == JsonKind::string) {
        const auto known_cause = WpdAgentV3HoldCauseFromName(cause.string);
        if (!known_cause.has_value()) return "a hold cause is not a known cause";
        out.cause = *known_cause;
    } else if (cause.kind != JsonKind::null_value) {
        return "a hold cause is not null or a cause";
    }
    const auto serial = ReadCount(value.object.at("holdSerial"), 1U, kWpdAgentV3MaxCounter);
    if (!serial.has_value()) return "a hold serial is out of range";
    out.hold_serial = *serial;
    if (const char* reason = ReadRows(value.object.at("rows"), out.rows)) return reason;
    if (const char* reason = ReadRows(value.object.at("resultRows"), out.result_rows)) return reason;
    out.action = action->string;
    return ReadConfirm(value.object.at("confirm"), out.confirm);
}

[[nodiscard]] inline const char* ReadStatePayload(const JsonValue& payload, WpdAgentV3StatePayload& out) {
    if (!HasExactKeys(payload, {"cameras", "presses", "focus", "composite", "placement", "level", "stepPosition", "capture",
                                "holds", "holdsReadable", "settings"})) {
        return "the state payload fields are not the documented fields";
    }
    const JsonValue* cameras = Member(payload, "cameras", JsonKind::array);
    const JsonValue* presses = Member(payload, "presses", JsonKind::array);
    const JsonValue* composite = Member(payload, "composite", JsonKind::object);
    const JsonValue* placement = Member(payload, "placement", JsonKind::object);
    const JsonValue* level = Member(payload, "level", JsonKind::array);
    const JsonValue* step_position = Member(payload, "stepPosition", JsonKind::object);
    const JsonValue* capture = Member(payload, "capture", JsonKind::object);
    const JsonValue* holds = Member(payload, "holds", JsonKind::array);
    const JsonValue* holds_readable = Member(payload, "holdsReadable", JsonKind::boolean);
    const JsonValue* settings = Member(payload, "settings", JsonKind::object);
    if (cameras == nullptr || presses == nullptr || composite == nullptr || placement == nullptr || level == nullptr ||
        step_position == nullptr || capture == nullptr || holds == nullptr || holds_readable == nullptr ||
        settings == nullptr) {
        return "a state field has the wrong type";
    }
    out = WpdAgentV3StatePayload{};

    // cameras (v2)
    for (const auto& element : cameras->array) {
        if (!HasExactKeys(element, {"alias", "state", "frameCount", "frameAgeMs", "failureText"})) {
            return "a camera entry has fields that are not the documented fields";
        }
        const JsonValue* alias = Member(element, "alias", JsonKind::string);
        const JsonValue* state = Member(element, "state", JsonKind::string);
        const JsonValue* failure = Member(element, "failureText", JsonKind::string);
        if (alias == nullptr || state == nullptr || failure == nullptr) return "a camera entry field has the wrong type";
        const auto known_state = WpdAgentCameraStateFromName(state->string);
        if (!known_state.has_value()) return "a camera state is not a known state";
        const auto count = ReadCount(element.object.at("frameCount"), 0U, kWpdAgentV3MaxCounter);
        if (!count.has_value()) return "a frame count is not a whole number in range";
        WpdAgentCameraStatus camera;
        camera.alias = alias->string;
        camera.state = *known_state;
        camera.frame_count = *count;
        camera.failure_text = failure->string;
        const JsonValue& age = element.object.at("frameAgeMs");
        if (age.kind != JsonKind::null_value) {
            const auto read_age = ReadCount(age, 0U, kWpdAgentV3MaxCounter);
            if (!read_age.has_value()) return "a frame age is not null or a whole number in range";
            camera.frame_age_ms = *read_age;
        }
        out.cameras.push_back(std::move(camera));
    }

    const auto* focus = Member(payload, "focus", JsonKind::array);
    if (!focus || focus->array.size() != out.cameras.size()) return "invalid focus rows";
    for (const auto& element : focus->array) {
        if (!HasExactKeys(element, {"alias", "autoFocus", "near", "far", "status", "text"})) return "invalid focus fields";
        const auto* alias = Member(element, "alias", JsonKind::string);
        const auto* status = Member(element, "status", JsonKind::string);
        const auto* text = Member(element, "text", JsonKind::string);
        if (!alias || !status || !text) return "invalid focus field type";
        const auto parsed = WpdAgentV3FocusStatusFromName(status->string);
        if (!parsed) return "unknown focus status";
        WpdAgentV3FocusRow row;
        row.alias = alias->string;
        row.status = *parsed;
        row.text = text->string;
        auto read_action = [&](const char* key, WpdAgentV3Press expected, WpdAgentV3PressStatus& action) {
            const auto* obj = Member(element, key, JsonKind::object);
            if (!obj || !HasExactKeys(*obj, {"press", "allowed", "reason"})) return false;
            const auto* press = Member(*obj, "press", JsonKind::string);
            const auto* allowed = Member(*obj, "allowed", JsonKind::boolean);
            const auto* reason = Member(*obj, "reason", JsonKind::string);
            if (!press || !allowed || !reason || press->string != WpdAgentV3PressName(expected)) return false;
            action = {expected, allowed->boolean, reason->string};
            return true;
        };
        if (!read_action("autoFocus", WpdAgentV3Press::AutoFocus, row.auto_focus) ||
            !read_action("near", WpdAgentV3Press::FocusNear, row.focus_near) ||
            !read_action("far", WpdAgentV3Press::FocusFar, row.focus_far)) return "invalid focus permission fields";
        out.focus.push_back(std::move(row));
    }

    // presses
    for (const auto& element : presses->array) {
        if (!HasExactKeys(element, {"press", "allowed", "reason"})) {
            return "a press entry has fields that are not the documented fields";
        }
        const JsonValue* press = Member(element, "press", JsonKind::string);
        const JsonValue* allowed = Member(element, "allowed", JsonKind::boolean);
        const JsonValue* reason = Member(element, "reason", JsonKind::string);
        if (press == nullptr || allowed == nullptr || reason == nullptr) return "a press entry field has the wrong type";
        const auto known_press = WpdAgentV3PressFromName(press->string);
        if (!known_press.has_value()) return "a press is not in the press table";
        out.presses.push_back(WpdAgentV3PressStatus{*known_press, allowed->boolean, reason->string});
    }

    // composite (v2)
    if (!HasExactKeys(*composite, {"status", "unconfirmed", "frameNumber", "rows"})) {
        return "the composite fields are not the documented fields";
    }
    const JsonValue* status = Member(*composite, "status", JsonKind::string);
    const JsonValue* unconfirmed = Member(*composite, "unconfirmed", JsonKind::boolean);
    if (status == nullptr || unconfirmed == nullptr) return "a composite field has the wrong type";
    const auto known_status = WpdAgentV2CompositeStatusFromName(status->string);
    if (!known_status.has_value()) return "a composite status is not a known status";
    const auto frame_number = ReadCount(composite->object.at("frameNumber"), 0U, kWpdAgentV3MaxCounter);
    if (!frame_number.has_value()) return "the composite frame number is out of range";
    out.composite.status = *known_status;
    out.composite.unconfirmed = unconfirmed->boolean;
    out.composite.frame_number = *frame_number;
    if (const char* reason = ReadRows(composite->object.at("rows"), out.composite.rows)) return reason;

    // placement
    if (!HasExactKeys(*placement, {"source", "serial"})) return "the placement fields are not the documented fields";
    const JsonValue* source = Member(*placement, "source", JsonKind::string);
    if (source == nullptr) return "a placement field has the wrong type";
    const auto known_source = WpdAgentV3PlacementSourceFromName(source->string);
    if (!known_source.has_value()) return "a placement source is not a known source";
    const auto serial = ReadCount(placement->object.at("serial"), 0U, kWpdAgentV3MaxCounter);
    if (!serial.has_value()) return "the placement serial is out of range";
    out.placement = WpdAgentV3Placement{*known_source, *serial};

    // level
    for (const auto& element : level->array) {
        if (!HasExactKeys(element, {"alias", "position", "mark", "text", "photoTilt"})) {
            return "a level entry has fields that are not the documented fields";
        }
        const JsonValue* alias = Member(element, "alias", JsonKind::string);
        const JsonValue* position = Member(element, "position", JsonKind::string);
        const JsonValue* mark = Member(element, "mark", JsonKind::string);
        const JsonValue* text = Member(element, "text", JsonKind::string);
        if (alias == nullptr || position == nullptr || mark == nullptr || text == nullptr) {
            return "a level entry field has the wrong type";
        }
        const auto known_mark = WpdAgentV2LevelMarkFromName(mark->string);
        if (!known_mark.has_value()) return "a level mark is not a known mark";
        WpdAgentV3LevelEntry entry;
        entry.alias = alias->string;
        entry.position = position->string;
        entry.mark = *known_mark;
        entry.text = text->string;
        if (const char* reason = ReadPhotoTilt(element.object.at("photoTilt"), entry.photo_tilt)) return reason;
        out.level.push_back(std::move(entry));
    }

    // stepPosition (v2)
    if (!HasExactKeys(*step_position, {"cameras"})) return "the step position fields are not the documented fields";
    const JsonValue* step_cameras = Member(*step_position, "cameras", JsonKind::array);
    if (step_cameras == nullptr) return "a step position field has the wrong type";
    for (const auto& element : step_cameras->array) {
        if (!HasExactKeys(element, {"alias", "text"})) {
            return "a movable camera entry has fields that are not the documented fields";
        }
        const JsonValue* alias = Member(element, "alias", JsonKind::string);
        const JsonValue* text = Member(element, "text", JsonKind::string);
        if (alias == nullptr || text == nullptr) return "a movable camera entry field has the wrong type";
        out.step_cameras.push_back(WpdAgentV2StepCamera{alias->string, text->string});
    }

    // capture
    if (!HasExactKeys(*capture, {"status", "rows", "allowed", "result"})) {
        return "the capture fields are not the documented fields";
    }
    const JsonValue* capture_status = Member(*capture, "status", JsonKind::string);
    const JsonValue* allowed = Member(*capture, "allowed", JsonKind::object);
    if (capture_status == nullptr || allowed == nullptr) return "a capture field has the wrong type";
    const auto known_capture_status = WpdAgentV3CaptureStatusFromName(capture_status->string);
    if (!known_capture_status.has_value()) return "a capture status is not a known status";
    out.capture.status = *known_capture_status;
    if (const char* reason = ReadRows(capture->object.at("rows"), out.capture.rows)) return reason;
    if (!HasExactKeys(*allowed, {"allowed", "code", "reason"})) {
        return "the fields of capture.allowed are not the documented fields";
    }
    const JsonValue* allowed_flag = Member(*allowed, "allowed", JsonKind::boolean);
    const JsonValue* allowed_code = Member(*allowed, "code", JsonKind::string);
    const JsonValue* allowed_reason = Member(*allowed, "reason", JsonKind::string);
    if (allowed_flag == nullptr || allowed_code == nullptr || allowed_reason == nullptr) {
        return "a field of capture.allowed has the wrong type";
    }
    out.capture.allowed.allowed = allowed_flag->boolean;
    out.capture.allowed.reason = allowed_reason->string;
    if (!allowed_code->string.empty()) {
        const auto known_code = WpdAgentV3PressCodeFromName(allowed_code->string);
        if (!known_code.has_value()) return "the code of capture.allowed is not a known code";
        out.capture.allowed.code = *known_code;
    }
    const JsonValue& result = capture->object.at("result");
    if (result.kind != JsonKind::null_value) {
        if (result.kind != JsonKind::object) return "the result is not null or an object";
        WpdAgentV3Result read_result;
        if (const char* reason = ReadResult(result, read_result)) return reason;
        out.capture.result = std::move(read_result);
    }

    // holds
    for (const auto& element : holds->array) {
        WpdAgentV3Hold hold;
        if (const char* reason = ReadHold(element, hold)) return reason;
        out.holds.push_back(std::move(hold));
    }
    out.holds_readable = holds_readable->boolean;

    // settings
    if (!HasExactKeys(*settings, {"status", "settingsSerial", "rows", "action", "confirm"})) {
        return "the settings fields are not the documented fields";
    }
    const JsonValue* settings_status = Member(*settings, "status", JsonKind::string);
    const JsonValue* settings_action = Member(*settings, "action", JsonKind::string);
    if (settings_status == nullptr || settings_action == nullptr) return "a settings field has the wrong type";
    const auto known_settings_status = WpdAgentV3SettingsStatusFromName(settings_status->string);
    if (!known_settings_status.has_value()) return "a settings status is not a known status";
    const auto settings_serial = ReadCount(settings->object.at("settingsSerial"), 0U, kWpdAgentV3MaxCounter);
    if (!settings_serial.has_value()) return "the settings serial is out of range";
    out.settings.status = *known_settings_status;
    out.settings.settings_serial = *settings_serial;
    if (const char* reason = ReadRows(settings->object.at("rows"), out.settings.rows)) return reason;
    out.settings.action = settings_action->string;
    return ReadConfirm(settings->object.at("confirm"), out.settings.confirm);
}

[[nodiscard]] inline const char* ReadPressPayload(const JsonValue& payload, WpdAgentV3PressPayload& out) {
    const JsonValue* press = Member(payload, "press", JsonKind::string);
    if (press == nullptr) {
        return payload.object.contains("press") ? "a press field has the wrong type"
                                                 : "the press payload fields are not the documented fields";
    }
    const auto known_press = WpdAgentV3PressFromName(press->string);
    if (!known_press.has_value()) return "a press is not in the press table";
    if (*known_press == WpdAgentV3Press::CameraSettings) {
        const JsonValue* action = Member(payload, "action", JsonKind::string);
        if (action == nullptr) return "the camera settings press has no action";
        const auto known_action = WpdAgentV3CameraSettingsActionFromName(action->string);
        if (!known_action.has_value()) return "the camera settings action is not a known action";
        if (!CameraSettingsFieldsMatch(payload, *known_action)) return "the press payload fields are not the documented fields";
        const JsonValue* settings_press_id = Member(payload, "pressId", JsonKind::string);
        if (settings_press_id == nullptr || !IsWpdAgentPressId(settings_press_id->string)) {
            return "the press id is not a valid press id";
        }
        out = WpdAgentV3PressPayload{};
        out.press = *known_press;
        out.press_id = settings_press_id->string;
        out.settings_action = *known_action;
        if (WpdAgentV3CameraSettingsActionNamesCamera(*known_action)) {
            const JsonValue* alias = Member(payload, "cameraAlias", JsonKind::string);
            if (alias == nullptr || !IsWpdAgentCameraAlias(alias->string)) return "the camera alias has the wrong shape";
            out.camera_alias = alias->string;
        }
        if (WpdAgentV3CameraSettingsActionNamesItem(*known_action)) {
            const JsonValue* item = Member(payload, "item", JsonKind::string);
            std::optional<WpdAgentV3CameraSettingsItem> known_item;
            if (item != nullptr) known_item = WpdAgentV3CameraSettingsItemFromName(item->string);
            if (!known_item.has_value()) return "the camera settings item is not one of the five";
            out.settings_item = *known_item;
        }
        if (WpdAgentV3CameraSettingsActionNamesEntry(*known_action)) {
            const auto entry = ReadCount(payload.object.at("entry"), 0U, kWpdAgentV3CameraSettingsMaxEntry);
            if (!entry.has_value()) return "the entry is out of range";
            out.settings_entry = *entry;
        }
        if (WpdAgentV3CameraSettingsActionNamesPanel(*known_action)) {
            const auto seen = ReadCount(payload.object.at("seenPanelSerial"), 1U, kWpdAgentV3MaxCounter);
            if (!seen.has_value()) return "the seen panel serial is out of range";
            out.seen_panel_serial = *seen;
        }
        if (WpdAgentV3CameraSettingsActionNamesView(*known_action)) {
            const auto seen = ReadCount(payload.object.at("seenViewSerial"), 1U, kWpdAgentV3MaxCounter);
            if (!seen.has_value()) return "the seen view serial is out of range";
            out.seen_view_serial = *seen;
        }
        return nullptr;
    }
    if (*known_press == WpdAgentV3Press::Recalibration) {
        const JsonValue* action = Member(payload, "action", JsonKind::string);
        if (action == nullptr) return "the recalibration press has no action";
        const auto known_action = WpdAgentV3RecalibrationActionFromName(action->string);
        if (!known_action.has_value()) return "the recalibration action is not a known action";
        if (!RecalibrationFieldsMatch(payload, *known_action)) return "the press payload fields are not the documented fields";
        const JsonValue* recalibration_press_id = Member(payload, "pressId", JsonKind::string);
        if (recalibration_press_id == nullptr || !IsWpdAgentPressId(recalibration_press_id->string)) {
            return "the press id is not a valid press id";
        }
        out = WpdAgentV3PressPayload{};
        out.press = *known_press;
        out.press_id = recalibration_press_id->string;
        out.recalibration_action = *known_action;
        if (WpdAgentV3RecalibrationActionNamesFlow(*known_action)) {
            const auto seen = ReadCount(payload.object.at("seenFlowSerial"), 1U, kWpdAgentV3MaxCounter);
            if (!seen.has_value()) return "the seen flow serial is out of range";
            out.seen_flow_serial = *seen;
        }
        if (WpdAgentV3RecalibrationActionNamesOutcome(*known_action)) {
            const auto seen = ReadCount(payload.object.at("seenOutcomeId"), 1U, kWpdAgentV3MaxCounter);
            if (!seen.has_value()) return "the seen outcome id is out of range";
            out.seen_outcome_id = *seen;
        }
        return nullptr;
    }
    if (*known_press == WpdAgentV3Press::AdjustResult) {
        const JsonValue* action = Member(payload, "action", JsonKind::string);
        if (action == nullptr) return "the adjust result press has no action";
        const auto known_action = WpdAgentV3ResultAdjustActionFromName(action->string);
        if (!known_action.has_value()) return "the adjust result action is not a known action";
        if (!AdjustResultFieldsMatch(payload, *known_action)) return "the press payload fields are not the documented fields";
        const JsonValue* adjust_press_id = Member(payload, "pressId", JsonKind::string);
        if (adjust_press_id == nullptr || !IsWpdAgentPressId(adjust_press_id->string)) return "the press id is not a valid press id";
        const JsonValue* run_id = Member(payload, "runId", JsonKind::string);
        if (run_id == nullptr || !IsWpdAgentV3RunId(run_id->string)) return "the run id of the adjust result press has the wrong shape";
        const auto seen = ReadCount(payload.object.at("seenAdjustSerial"), 0U, kWpdAgentV3MaxCounter);
        if (!seen.has_value()) return "the seen adjust serial is out of range";
        out = WpdAgentV3PressPayload{};
        out.press = *known_press;
        out.press_id = adjust_press_id->string;
        out.adjust_action = *known_action;
        out.adjust_run_id = run_id->string;
        out.seen_adjust_serial = *seen;
        if (*known_action == WpdAgentV3ResultAdjustAction::Step) {
            const JsonValue* direction = Member(payload, "direction", JsonKind::string);
            const JsonValue* size = Member(payload, "size", JsonKind::string);
            if (direction == nullptr || size == nullptr) return "a press field has the wrong type";
            const auto known_direction = WpdAgentV2DirectionFromName(direction->string);
            if (!known_direction.has_value()) return "a direction is not in the direction table";
            const auto known_size = WpdAgentV2StepSizeFromName(size->string);
            if (!known_size.has_value()) return "a step size is not in the size table";
            out.direction = *known_direction;
            out.size = *known_size;
        }
        return nullptr;
    }
    if (!PressFieldsMatch(payload, *known_press)) return "the press payload fields are not the documented fields";
    const JsonValue* press_id = Member(payload, "pressId", JsonKind::string);
    if (press_id == nullptr) return "a press field has the wrong type";
    if (!IsWpdAgentPressId(press_id->string)) return "the press id is not a valid press id";
    out = WpdAgentV3PressPayload{};
    out.press = *known_press;
    out.press_id = press_id->string;
    if (IsFocusPress(*known_press)) {
        const auto* alias = Member(payload, "cameraAlias", JsonKind::string);
        if (!alias || !IsWpdAgentCameraAlias(alias->string)) return "invalid focus camera";
        out.camera_alias = alias->string;
    }
    if (*known_press == WpdAgentV3Press::StepPosition) {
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
    if (*known_press == WpdAgentV3Press::CaptureOne) {
        const JsonValue* alias = Member(payload, "cameraAlias", JsonKind::string);
        if (alias == nullptr || !IsWpdAgentCameraAlias(alias->string)) return "the camera alias has the wrong shape";
        out.camera_alias = alias->string;
    }
    if (PressHasSeenSerial(*known_press)) {
        const auto seen = ReadCount(payload.object.at("seenSerial"), 0U, kWpdAgentV3MaxCounter);
        if (!seen.has_value()) return "the seen serial is out of range";
        out.seen_serial = *seen;
    }
    if (*known_press == WpdAgentV3Press::ReleaseCameraHold) {
        const auto seen = ReadCount(payload.object.at("seenHoldSerial"), 1U, kWpdAgentV3MaxCounter);
        if (!seen.has_value()) return "the seen hold serial is out of range";
        out.seen_hold_serial = *seen;
    }
    if (*known_press == WpdAgentV3Press::ApproveCaptureSettings) {
        const auto seen = ReadCount(payload.object.at("seenSettingsSerial"), 1U, kWpdAgentV3MaxCounter);
        if (!seen.has_value()) return "the seen settings serial is out of range";
        out.seen_settings_serial = *seen;
    }
    if (*known_press == WpdAgentV3Press::MoveAfArea) {
        const JsonValue* alias = Member(payload, "cameraAlias", JsonKind::string);
        if (alias == nullptr || !IsWpdAgentCameraAlias(alias->string)) return "the camera alias has the wrong shape";
        const auto seen_frame = ReadCount(payload.object.at("seenFrame"), 1U, kWpdAgentV3MaxCounter);
        const auto frame_width = ReadCount(payload.object.at("frameWidth"), 1U, kWpdAgentMaxFrameDimension);
        const auto frame_height = ReadCount(payload.object.at("frameHeight"), 1U, kWpdAgentMaxFrameDimension);
        if (!seen_frame.has_value() || !frame_width.has_value() || !frame_height.has_value()) {
            return "the frame of the AF area press is out of range";
        }
        const auto pixel_x = ReadCount(payload.object.at("x"), 0U, *frame_width - 1U);
        const auto pixel_y = ReadCount(payload.object.at("y"), 0U, *frame_height - 1U);
        if (!pixel_x.has_value() || !pixel_y.has_value()) return "the pixel of the AF area press is not inside its frame";
        out.camera_alias = alias->string;
        out.af_seen_frame = *seen_frame;
        out.af_frame_width = *frame_width;
        out.af_frame_height = *frame_height;
        out.af_x = *pixel_x;
        out.af_y = *pixel_y;
    }
    if (*known_press == WpdAgentV3Press::DismissResult) {
        const JsonValue* run_id = Member(payload, "runId", JsonKind::string);
        if (run_id == nullptr || !IsWpdAgentV3RunId(run_id->string)) return "the run id of the dismiss result press has the wrong shape";
        out.dismiss_run_id = run_id->string;
    }
    if (*known_press == WpdAgentV3Press::MoveAfAreaJoined) {
        const auto seen_frame = ReadCount(payload.object.at("seenFrame"), 1U, kWpdAgentV3MaxCounter);
        const auto seen_serial = ReadCount64(payload.object.at("seenSerial"), 0U, kWpdAgentV3MaxJoinedSerial);
        const auto frame_width = ReadCount(payload.object.at("frameWidth"), 1U, kWpdAgentV3MaxJoinedFrameDimension);
        const auto frame_height = ReadCount(payload.object.at("frameHeight"), 1U, kWpdAgentV3MaxJoinedFrameDimension);
        if (!seen_frame.has_value() || !seen_serial.has_value() || !frame_width.has_value() || !frame_height.has_value()) {
            return "the picture of the joined AF area press is out of range";
        }
        const auto pixel_x = ReadCount(payload.object.at("x"), 0U, *frame_width - 1U);
        const auto pixel_y = ReadCount(payload.object.at("y"), 0U, *frame_height - 1U);
        if (!pixel_x.has_value() || !pixel_y.has_value()) return "the pixel of the joined AF area press is not inside its picture";
        out.af_seen_frame = *seen_frame;
        out.af_joined_seen_serial = *seen_serial;
        out.af_frame_width = *frame_width;
        out.af_frame_height = *frame_height;
        out.af_x = *pixel_x;
        out.af_y = *pixel_y;
    }
    if (PressHasRigLayoutSerial(*known_press)) {
        // SwapSides, TurnCamera and TurnBoth (#463): the serial of the rigLayout answer the operator saw, the body of a TurnCamera and the
        // direction of a turn.
        const auto seen = ReadCount(payload.object.at("rigLayoutSerial"), 1U, kWpdAgentV3MaxCounter);
        if (!seen.has_value()) return "the seen rig layout serial is out of range";
        out.seen_rig_layout_serial = *seen;
        if (*known_press == WpdAgentV3Press::TurnCamera) {
            const JsonValue* alias = Member(payload, "cameraAlias", JsonKind::string);
            if (alias == nullptr || !IsWpdAgentCameraAlias(alias->string)) return "the camera alias has the wrong shape";
            out.camera_alias = alias->string;
        }
        if (*known_press != WpdAgentV3Press::SwapSides) {
            const JsonValue* direction = Member(payload, "direction", JsonKind::string);
            if (direction == nullptr) return "a press field has the wrong type";
            const auto known_direction = WpdAgentV3TurnDirectionFromName(direction->string);
            if (!known_direction.has_value()) return "a turn direction is not in the direction table";
            out.turn_direction = *known_direction;
        }
    }
    return nullptr;
}

[[nodiscard]] inline bool SamePressPayload(const WpdAgentV3PressPayload& left, const WpdAgentV3PressPayload& right) {
    if (left.press != right.press || left.press_id != right.press_id) return false;
    switch (left.press) {
    case WpdAgentV3Press::StartLive:
    case WpdAgentV3Press::StopLive:
    case WpdAgentV3Press::PrepareRecordingDestination:
        return true;
    case WpdAgentV3Press::AutoFocus:
    case WpdAgentV3Press::FocusNear:
    case WpdAgentV3Press::FocusFar:
        return left.camera_alias == right.camera_alias;
    case WpdAgentV3Press::StepPosition:
        return left.camera_alias == right.camera_alias && left.direction == right.direction &&
               left.size == right.size && left.seen_serial == right.seen_serial;
    case WpdAgentV3Press::CapturePair:
    case WpdAgentV3Press::ReturnToAutomatic:
    case WpdAgentV3Press::AutoAdjust:
        return left.seen_serial == right.seen_serial;
    case WpdAgentV3Press::ReleaseCameraHold:
        return left.seen_hold_serial == right.seen_hold_serial;
    case WpdAgentV3Press::ApproveCaptureSettings:
        return left.seen_settings_serial == right.seen_settings_serial;
    case WpdAgentV3Press::CameraSettings: {
        const auto action = left.settings_action;
        if (action != right.settings_action) return false;
        return (!WpdAgentV3CameraSettingsActionNamesCamera(action) || left.camera_alias == right.camera_alias) &&
               (!WpdAgentV3CameraSettingsActionNamesItem(action) || left.settings_item == right.settings_item) &&
               (!WpdAgentV3CameraSettingsActionNamesEntry(action) || left.settings_entry == right.settings_entry) &&
               (!WpdAgentV3CameraSettingsActionNamesPanel(action) || left.seen_panel_serial == right.seen_panel_serial) &&
               (!WpdAgentV3CameraSettingsActionNamesView(action) || left.seen_view_serial == right.seen_view_serial);
    }
    case WpdAgentV3Press::Recalibration: {
        const auto action = left.recalibration_action;
        if (action != right.recalibration_action) return false;
        return (!WpdAgentV3RecalibrationActionNamesFlow(action) || left.seen_flow_serial == right.seen_flow_serial) &&
               (!WpdAgentV3RecalibrationActionNamesOutcome(action) || left.seen_outcome_id == right.seen_outcome_id);
    }
    case WpdAgentV3Press::MoveAfArea:
        return left.camera_alias == right.camera_alias && left.af_seen_frame == right.af_seen_frame &&
               left.af_frame_width == right.af_frame_width && left.af_frame_height == right.af_frame_height &&
               left.af_x == right.af_x && left.af_y == right.af_y;
    case WpdAgentV3Press::CaptureOne:
        return left.camera_alias == right.camera_alias && left.seen_serial == right.seen_serial;
    case WpdAgentV3Press::MoveAfAreaJoined:
        return left.af_seen_frame == right.af_seen_frame && left.af_joined_seen_serial == right.af_joined_seen_serial &&
               left.af_frame_width == right.af_frame_width && left.af_frame_height == right.af_frame_height &&
               left.af_x == right.af_x && left.af_y == right.af_y;
    case WpdAgentV3Press::AdjustResult:
        return left.adjust_action == right.adjust_action && left.adjust_run_id == right.adjust_run_id &&
               left.seen_adjust_serial == right.seen_adjust_serial &&
               (left.adjust_action != WpdAgentV3ResultAdjustAction::Step ||
                (left.direction == right.direction && left.size == right.size));
    case WpdAgentV3Press::DismissResult:
        return left.dismiss_run_id == right.dismiss_run_id;
    case WpdAgentV3Press::SwapSides:
        return left.seen_rig_layout_serial == right.seen_rig_layout_serial;
    case WpdAgentV3Press::TurnCamera:
        return left.seen_rig_layout_serial == right.seen_rig_layout_serial && left.camera_alias == right.camera_alias &&
               left.turn_direction == right.turn_direction;
    case WpdAgentV3Press::TurnBoth:
        return left.seen_rig_layout_serial == right.seen_rig_layout_serial && left.turn_direction == right.turn_direction;
    }
    return false;
}

// The reader of the answer to cameraSettings: the documented fields only, each of its type. The rules that tie one field to
// another are CheckWpdAgentV3CameraSettings, which the caller applies after this.
[[nodiscard]] inline const char* ReadCameraSettingsState(
    const JsonValue& payload, WpdAgentV3CameraSettings& out) {
    const auto state_of = [](const JsonValue& value, WpdAgentV3CameraSettingsControlState& state) -> const char* {
        if (!HasExactKeys(value, {"shown", "enabled"}) && !HasExactKeys(value, {"label", "shown", "enabled"}) &&
            !HasExactKeys(value, {"control", "label", "shown", "enabled"})) {
            return "a control state has fields that are not the documented fields";
        }
        const JsonValue* shown = Member(value, "shown", JsonKind::boolean);
        const JsonValue* enabled = Member(value, "enabled", JsonKind::boolean);
        if (shown == nullptr || enabled == nullptr) return "a control state has the wrong type";
        state = WpdAgentV3CameraSettingsControlState{shown->boolean, enabled->boolean};
        return nullptr;
    };
    const auto strings_of = [](const JsonValue& value, std::vector<std::string>& strings) -> const char* {
        if (value.kind != JsonKind::array) return "a list of sentences has the wrong type";
        strings.clear();
        for (const auto& element : value.array) {
            if (element.kind != JsonKind::string) return "a sentence of a list is not a string";
            strings.push_back(element.string);
        }
        return nullptr;
    };
    if (!HasExactKeys(payload, {"step", "busy", "captureHeld", "offer", "notice", "stopNotice", "controls", "panel", "view"})) {
        return "the camera settings fields are not the documented fields";
    }
    const JsonValue* step = Member(payload, "step", JsonKind::string);
    const JsonValue* busy = Member(payload, "busy", JsonKind::boolean);
    const JsonValue* held = Member(payload, "captureHeld", JsonKind::boolean);
    const JsonValue* offer = Member(payload, "offer", JsonKind::string);
    const JsonValue* notice = Member(payload, "notice", JsonKind::string);
    const JsonValue* stop_notice = Member(payload, "stopNotice", JsonKind::string);
    const JsonValue* controls = Member(payload, "controls", JsonKind::array);
    if (!step || !busy || !held || !offer || !notice || !stop_notice || !controls) return "a camera settings field has the wrong type";
    const auto known_step = WpdAgentV3CameraSettingsStepFromName(step->string);
    if (!known_step.has_value()) return "the camera settings step is unknown";
    out = WpdAgentV3CameraSettings{};
    out.step = *known_step;
    out.busy = busy->boolean;
    out.capture_held = held->boolean;
    out.offer = offer->string;
    out.notice = notice->string;
    out.stop_notice = stop_notice->string;
    for (const auto& element : controls->array) {
        if (!HasExactKeys(element, {"control", "label", "shown", "enabled"})) {
            return "a camera settings control has fields that are not the documented fields";
        }
        const JsonValue* control = Member(element, "control", JsonKind::string);
        const JsonValue* label = Member(element, "label", JsonKind::string);
        if (!control || !label) return "a camera settings control has the wrong type";
        const auto known_control = WpdAgentV3CameraSettingsControlFromName(control->string);
        if (!known_control.has_value()) return "a camera settings control is not a known control";
        WpdAgentV3CameraSettingsButton button;
        button.control = *known_control;
        button.label = label->string;
        if (const char* reason = state_of(element, button.state)) return reason;
        out.controls.push_back(std::move(button));
    }
    const JsonValue& panel = payload.object.at("panel");
    if (panel.kind == JsonKind::object) {
        if (!HasExactKeys(panel, {"serial", "stale", "title", "headers", "rows", "summary"})) {
            return "the panel fields are not the documented fields";
        }
        const auto serial = ReadCount(panel.object.at("serial"), 1U, kWpdAgentV3MaxCounter);
        const JsonValue* stale = Member(panel, "stale", JsonKind::boolean);
        const JsonValue* title = Member(panel, "title", JsonKind::string);
        const JsonValue* rows = Member(panel, "rows", JsonKind::array);
        const JsonValue* summary = Member(panel, "summary", JsonKind::string);
        if (!serial || !stale || !title || !rows || !summary) return "a panel field has the wrong type or range";
        WpdAgentV3CameraSettingsPanel read;
        read.serial = *serial;
        read.stale = stale->boolean;
        read.title = title->string;
        read.summary = summary->string;
        if (const char* reason = strings_of(panel.object.at("headers"), read.headers)) return reason;
        for (const auto& row_value : rows->array) {
            if (!HasExactKeys(row_value, {"item", "label", "difference", "cameras", "sameAsA"})) {
                return "a panel row has fields that are not the documented fields";
            }
            const JsonValue* item = Member(row_value, "item", JsonKind::string);
            const JsonValue* label = Member(row_value, "label", JsonKind::string);
            const JsonValue* difference = Member(row_value, "difference", JsonKind::string);
            const JsonValue* cameras = Member(row_value, "cameras", JsonKind::array);
            if (!item || !label || !difference || !cameras) return "a panel row field has the wrong type";
            const auto known_item = WpdAgentV3CameraSettingsRowItemFromName(item->string);
            if (!known_item.has_value()) return "a panel row is not a known row";
            WpdAgentV3CameraSettingsRow row;
            row.item = *known_item;
            row.label = label->string;
            row.difference = difference->string;
            for (const auto& cell_value : cameras->array) {
                if (!HasExactKeys(cell_value, {"alias", "value", "note", "entries", "selected", "pick"})) {
                    return "a panel cell has fields that are not the documented fields";
                }
                const JsonValue* alias = Member(cell_value, "alias", JsonKind::string);
                const JsonValue* value = Member(cell_value, "value", JsonKind::string);
                const JsonValue* note = Member(cell_value, "note", JsonKind::string);
                const JsonValue* entries = Member(cell_value, "entries", JsonKind::array);
                if (!alias || !value || !note || !entries) return "a panel cell field has the wrong type";
                WpdAgentV3CameraSettingsCell cell;
                cell.alias = alias->string;
                cell.value = value->string;
                cell.note = note->string;
                for (const auto& entry_value : entries->array) {
                    if (!HasExactKeys(entry_value, {"label", "pickable"})) return "a drop-down entry has fields that are not the documented fields";
                    const JsonValue* entry_label = Member(entry_value, "label", JsonKind::string);
                    const JsonValue* pickable = Member(entry_value, "pickable", JsonKind::boolean);
                    if (!entry_label || !pickable) return "a drop-down entry has the wrong type";
                    cell.entries.push_back(WpdAgentV3CameraSettingsEntry{entry_label->string, pickable->boolean});
                }
                const JsonValue& selected = cell_value.object.at("selected");
                if (selected.kind != JsonKind::null_value) {
                    const auto index = ReadCount(selected, 0U, kWpdAgentV3CameraSettingsMaxEntry);
                    if (!index.has_value()) return "the shown entry is out of range";
                    cell.selected = *index;
                }
                const JsonValue& pick = cell_value.object.at("pick");
                if (pick.kind != JsonKind::null_value) {
                    if (!HasExactKeys(pick, {"shown", "enabled"})) return "a drop-down state has fields that are not the documented fields";
                    WpdAgentV3CameraSettingsControlState state;
                    if (const char* reason = state_of(pick, state)) return reason;
                    cell.pick = state;
                }
                row.cameras.push_back(std::move(cell));
            }
            const JsonValue& same = row_value.object.at("sameAsA");
            if (same.kind != JsonKind::null_value) {
                if (!HasExactKeys(same, {"label", "shown", "enabled"})) return "the same-as-A control has fields that are not the documented fields";
                const JsonValue* same_label = Member(same, "label", JsonKind::string);
                if (!same_label) return "the same-as-A label has the wrong type";
                WpdAgentV3CameraSettingsSameAsA same_as_a;
                same_as_a.label = same_label->string;
                if (const char* reason = state_of(same, same_as_a.state)) return reason;
                row.same_as_a = std::move(same_as_a);
            }
            read.rows.push_back(std::move(row));
        }
        out.panel = std::move(read);
    } else if (panel.kind != JsonKind::null_value) {
        return "the panel is neither an object nor null";
    }
    const JsonValue& view = payload.object.at("view");
    if (view.kind == JsonKind::object) {
        if (!HasExactKeys(view, {"serial", "title", "lines", "confirmation"})) return "the view fields are not the documented fields";
        const auto serial = ReadCount(view.object.at("serial"), 1U, kWpdAgentV3MaxCounter);
        const JsonValue* title = Member(view, "title", JsonKind::string);
        const JsonValue* confirmation = Member(view, "confirmation", JsonKind::boolean);
        if (!serial || !title || !confirmation) return "a view field has the wrong type or range";
        WpdAgentV3CameraSettingsView read;
        read.serial = *serial;
        read.title = title->string;
        read.confirmation = confirmation->boolean;
        if (const char* reason = strings_of(view.object.at("lines"), read.lines)) return reason;
        out.view = std::move(read);
    } else if (view.kind != JsonKind::null_value) {
        return "the view is neither an object nor null";
    }
    return nullptr;
}

// The refusals an answer to cameraSettings or to a CameraSettings press may carry: those of the request's form, the press id,
// the camera of a pick and PressNotAllowed with a code of the press; and UnsupportedOperation and UnknownPress, which an Agent
// built without the settings answers.
[[nodiscard]] constexpr bool IsCameraSettingsRefusal(WpdAgentV3Rejection refusal, bool is_press) noexcept {
    switch (refusal) {
    case WpdAgentV3Rejection::RequestTooLarge:
    case WpdAgentV3Rejection::MalformedEnvelope:
    case WpdAgentV3Rejection::UnexpectedField:
    case WpdAgentV3Rejection::InvalidFieldType:
    case WpdAgentV3Rejection::WpdDualProtocolRequired:
    case WpdAgentV3Rejection::InvalidRequestId:
    case WpdAgentV3Rejection::UnsupportedOperation:
    case WpdAgentV3Rejection::AgentFailure:
        return true;
    case WpdAgentV3Rejection::UnknownPress:
    case WpdAgentV3Rejection::InvalidPressId:
    case WpdAgentV3Rejection::UnknownCameraAlias:
    case WpdAgentV3Rejection::PressAlreadySeen:
    case WpdAgentV3Rejection::PressIdTableFull:
    case WpdAgentV3Rejection::PressNotAllowed:
        return is_press;
    default:
        return false;
    }
}

// The reader of the answer to seamView: the documented fields only, each of its type and range. The rules that tie one field to
// another (the crops inside the picture, the order of the slots, the sentences) are CheckWpdAgentV3SeamView, which the caller applies
// after this. `{"present":false}` is the whole of an answer without a picture.
[[nodiscard]] inline const char* ReadSeamViewState(const JsonValue& payload, WpdAgentV3SeamView& out) {
    out = WpdAgentV3SeamView{};
    constexpr auto limit = kWpdAgentV3SeamViewMaxDimension;
    const auto string_of = [](const JsonValue& object, std::string_view name, std::string& text) {
        const JsonValue* value = Member(object, name, JsonKind::string);
        if (value == nullptr) return false;
        text = value->string;
        return true;
    };
    const auto strings_of = [](const JsonValue& object, std::string_view name, std::vector<std::string>& strings) -> const char* {
        const JsonValue* list = Member(object, name, JsonKind::array);
        if (list == nullptr) return "a list of sentences has the wrong type";
        if (list->array.size() > kWpdAgentV3MaxRows) return "a list of sentences is longer than the limit";
        strings.clear();
        for (const auto& element : list->array) {
            if (element.kind != JsonKind::string) return "a sentence of a list is not a string";
            strings.push_back(element.string);
        }
        return nullptr;
    };
    const JsonValue* present = Member(payload, "present", JsonKind::boolean);
    if (present == nullptr) return "the seam view present field has the wrong type";
    if (!present->boolean) {
        if (!HasExactKeys(payload, {"present"})) return "an answer without a picture has more than its one field";
        return nullptr;
    }
    if (!HasExactKeys(payload, {"present", "runId", "jpegSha256", "width", "height", "seam", "cell", "title", "help", "summary",
                                "lines", "labels", "notices"})) {
        return "the seam view fields are not the documented fields";
    }
    out.present = true;
    if (!string_of(payload, "runId", out.run_id) || !string_of(payload, "jpegSha256", out.jpeg_sha256)) {
        return "a seam view picture identity field has the wrong type";
    }
    const auto width = ReadCount(payload.object.at("width"), 1U, limit);
    const auto height = ReadCount(payload.object.at("height"), 1U, limit);
    if (!width || !height) return "the seam view picture size has the wrong type or range";
    out.width = *width;
    out.height = *height;

    const JsonValue* seam = Member(payload, "seam", JsonKind::object);
    if (seam == nullptr) return "the seam has the wrong type";
    const JsonValue* available = Member(*seam, "available", JsonKind::boolean);
    if (available == nullptr) return "the seam availability has the wrong type";
    out.seam.available = available->boolean;
    if (available->boolean) {
        if (!HasExactKeys(*seam, {"available", "column", "point", "crops"})) return "the seam fields are not the documented fields";
        const auto column = ReadCount(seam->object.at("column"), 0U, limit);
        if (!column) return "the seam column has the wrong type or range";
        out.seam.column = *column;
        const JsonValue* point = Member(*seam, "point", JsonKind::object);
        if (point == nullptr || !HasExactKeys(*point, {"x", "y"})) return "the seam point is not the documented object";
        if (const char* reason = ReadMeasure(point->object.at("x"), out.seam.point.x)) return reason;
        if (const char* reason = ReadMeasure(point->object.at("y"), out.seam.point.y)) return reason;
        const JsonValue* crops = Member(*seam, "crops", JsonKind::array);
        if (crops == nullptr) return "the seam crops have the wrong type";
        if (crops->array.size() > kWpdAgentV3SeamViewCropCount) return "the seam has more crops than the agreed three";
        for (const auto& element : crops->array) {
            if (!HasExactKeys(element, {"slot", "left", "top", "width", "height", "seamIndex", "label"})) {
                return "a seam crop has fields that are not the documented fields";
            }
            const JsonValue* slot = Member(element, "slot", JsonKind::string);
            const JsonValue* label = Member(element, "label", JsonKind::string);
            if (slot == nullptr || label == nullptr) return "a seam crop field has the wrong type";
            const auto known_slot = WpdAgentV3SeamCropSlotFromName(slot->string);
            if (!known_slot.has_value()) return "a seam crop slot is unknown";
            const auto left = ReadCount(element.object.at("left"), 0U, limit);
            const auto top = ReadCount(element.object.at("top"), 0U, limit);
            const auto crop_width = ReadCount(element.object.at("width"), 1U, limit);
            const auto crop_height = ReadCount(element.object.at("height"), 1U, limit);
            const auto seam_index = ReadCount(element.object.at("seamIndex"), 0U, limit);
            if (!left || !top || !crop_width || !crop_height || !seam_index) {
                return "a seam crop number has the wrong type or range";
            }
            out.seam.crops.push_back(WpdAgentV3SeamViewCrop{
                *known_slot, *left, *top, *crop_width, *crop_height, *seam_index, label->string});
        }
    } else {
        if (!HasExactKeys(*seam, {"available", "reason"})) return "the seam fields are not the documented fields";
        if (!string_of(*seam, "reason", out.seam.reason)) return "the seam reason has the wrong type";
    }

    const JsonValue* cell = Member(payload, "cell", JsonKind::object);
    if (cell == nullptr || !HasExactKeys(*cell, {"width", "height", "gap"})) return "the cell is not the documented object";
    const auto cell_width = ReadCount(cell->object.at("width"), 1U, limit);
    const auto cell_height = ReadCount(cell->object.at("height"), 1U, limit);
    const auto cell_gap = ReadCount(cell->object.at("gap"), 0U, limit);
    if (!cell_width || !cell_height || !cell_gap) return "a cell number has the wrong type or range";
    out.cell = WpdAgentV3SeamViewCell{*cell_width, *cell_height, *cell_gap};

    if (!string_of(payload, "title", out.title)) return "the seam view title has the wrong type";
    if (const char* reason = strings_of(payload, "help", out.help)) return reason;
    if (const char* reason = strings_of(payload, "summary", out.summary)) return reason;
    if (const char* reason = strings_of(payload, "lines", out.lines)) return reason;

    const JsonValue* labels = Member(payload, "labels", JsonKind::object);
    if (labels == nullptr ||
        !HasExactKeys(*labels, {"open", "fit", "actual", "twice", "toSeam", "seamShow", "seamHide", "crops", "cropsBack"})) {
        return "the labels are not the documented object";
    }
    auto& words = out.labels;
    if (!string_of(*labels, "open", words.open) || !string_of(*labels, "fit", words.fit) ||
        !string_of(*labels, "actual", words.actual) || !string_of(*labels, "twice", words.twice) ||
        !string_of(*labels, "toSeam", words.to_seam) || !string_of(*labels, "seamShow", words.seam_show) ||
        !string_of(*labels, "seamHide", words.seam_hide) || !string_of(*labels, "crops", words.crops) ||
        !string_of(*labels, "cropsBack", words.crops_back)) {
        return "a seam view button word has the wrong type";
    }
    const JsonValue* notices = Member(payload, "notices", JsonKind::object);
    if (notices == nullptr ||
        !HasExactKeys(*notices, {"initial", "seamShown", "seamHidden", "cropsShown", "cropsBack", "cropsUnavailable"})) {
        return "the notices are not the documented object";
    }
    auto& sentences = out.notices;
    if (!string_of(*notices, "initial", sentences.initial) || !string_of(*notices, "seamShown", sentences.seam_shown) ||
        !string_of(*notices, "seamHidden", sentences.seam_hidden) || !string_of(*notices, "cropsShown", sentences.crops_shown) ||
        !string_of(*notices, "cropsBack", sentences.crops_back) ||
        !string_of(*notices, "cropsUnavailable", sentences.crops_unavailable)) {
        return "a seam view notice has the wrong type";
    }
    return nullptr;
}

// The refusals an answer to seamView may carry: those of the request's form, and UnsupportedOperation, which an Agent built without
// the seam view answers. The operation has no payload, no press and no camera, so no other refusal can be its own.
[[nodiscard]] constexpr bool IsSeamViewRefusal(WpdAgentV3Rejection refusal) noexcept {
    switch (refusal) {
    case WpdAgentV3Rejection::RequestTooLarge:
    case WpdAgentV3Rejection::MalformedEnvelope:
    case WpdAgentV3Rejection::UnexpectedField:
    case WpdAgentV3Rejection::InvalidFieldType:
    case WpdAgentV3Rejection::WpdDualProtocolRequired:
    case WpdAgentV3Rejection::InvalidRequestId:
    case WpdAgentV3Rejection::UnsupportedOperation:
    case WpdAgentV3Rejection::AgentFailure:
        return true;
    default:
        return false;
    }
}

// The refusals an answer to calibration or to a Recalibration press may carry: those of the request's form, the press id and
// PressNotAllowed with a code of the press; and UnsupportedOperation and UnknownPress, which an Agent built without the
// recalibration answers. Neither has a camera, so UnknownCameraAlias cannot be its own.
[[nodiscard]] constexpr bool IsCalibrationRefusal(WpdAgentV3Rejection refusal, bool is_press) noexcept {
    switch (refusal) {
    case WpdAgentV3Rejection::RequestTooLarge:
    case WpdAgentV3Rejection::MalformedEnvelope:
    case WpdAgentV3Rejection::UnexpectedField:
    case WpdAgentV3Rejection::InvalidFieldType:
    case WpdAgentV3Rejection::WpdDualProtocolRequired:
    case WpdAgentV3Rejection::InvalidRequestId:
    case WpdAgentV3Rejection::UnsupportedOperation:
    case WpdAgentV3Rejection::AgentFailure:
        return true;
    case WpdAgentV3Rejection::UnknownPress:
    case WpdAgentV3Rejection::InvalidPressId:
    case WpdAgentV3Rejection::PressAlreadySeen:
    case WpdAgentV3Rejection::PressIdTableFull:
    case WpdAgentV3Rejection::PressNotAllowed:
        return is_press;
    default:
        return false;
    }
}

// The refusals an answer to afArea or to a MoveAfArea press may carry: those of the request's form, the press id, the camera and
// PressNotAllowed with a code of the press; and UnsupportedOperation and UnknownPress, which an Agent built without the AF area
// answers. The operation has no camera, so UnknownCameraAlias can only be the press's own.
[[nodiscard]] constexpr bool IsAfAreaRefusal(WpdAgentV3Rejection refusal, bool is_press) noexcept {
    switch (refusal) {
    case WpdAgentV3Rejection::RequestTooLarge:
    case WpdAgentV3Rejection::MalformedEnvelope:
    case WpdAgentV3Rejection::UnexpectedField:
    case WpdAgentV3Rejection::InvalidFieldType:
    case WpdAgentV3Rejection::WpdDualProtocolRequired:
    case WpdAgentV3Rejection::InvalidRequestId:
    case WpdAgentV3Rejection::UnsupportedOperation:
    case WpdAgentV3Rejection::AgentFailure:
        return true;
    case WpdAgentV3Rejection::UnknownPress:
    case WpdAgentV3Rejection::InvalidPressId:
    case WpdAgentV3Rejection::UnknownCameraAlias:
    case WpdAgentV3Rejection::PressAlreadySeen:
    case WpdAgentV3Rejection::PressIdTableFull:
    case WpdAgentV3Rejection::PressNotAllowed:
        return is_press;
    default:
        return false;
    }
}

// The refusals an answer to afAreaJoined or to a MoveAfAreaJoined press may carry (#442): the set of the AF
// area without UnknownCameraAlias, since neither the operation nor this press names a camera.
[[nodiscard]] constexpr bool IsAfAreaJoinedRefusal(WpdAgentV3Rejection refusal, bool is_press) noexcept {
    return refusal != WpdAgentV3Rejection::UnknownCameraAlias && IsAfAreaRefusal(refusal, is_press);
}

// The refusals an answer to afAreaMarks may carry (#442): the common ones. The operation names no camera and has no press.
[[nodiscard]] constexpr bool IsAfAreaMarksRefusal(WpdAgentV3Rejection refusal) noexcept {
    return IsAfAreaJoinedRefusal(refusal, false);
}

// The refusals an answer to resultAdjust or to an AdjustResult press may carry (#445): the set of the joined AF area (neither the
// operation nor the press names a camera), and for the press the two refusals of a step's direction and size.
[[nodiscard]] constexpr bool IsResultAdjustRefusal(WpdAgentV3Rejection refusal, bool is_press) noexcept {
    if (is_press && (refusal == WpdAgentV3Rejection::UnknownDirection || refusal == WpdAgentV3Rejection::UnknownStepSize)) return true;
    return IsAfAreaJoinedRefusal(refusal, is_press);
}

// The refusals an answer to a DismissResult press may carry (#449): the set of the joined AF area (the press names no camera) without
// PressNotAllowed, which the Agent never answers it with (it takes the press and does nothing when it has no use for it).
[[nodiscard]] constexpr bool IsResultDismissRefusal(WpdAgentV3Rejection refusal) noexcept {
    return refusal != WpdAgentV3Rejection::PressNotAllowed && IsAfAreaJoinedRefusal(refusal, true);
}

// The refusals an answer to resultPreview may carry (#446): the common ones. The operation names no camera and has no press; it has two
// fields, so a field that is added, missing or of the wrong type is among them.
[[nodiscard]] constexpr bool IsResultPreviewRefusal(WpdAgentV3Rejection refusal) noexcept {
    return IsAfAreaJoinedRefusal(refusal, false);
}

// The refusals an answer to readSendsEnded may carry (#451): the common ones. The operation names no camera and has no press, and it has no
// field, so a field that is added is among them.
[[nodiscard]] constexpr bool IsSendsEndedRefusal(WpdAgentV3Rejection refusal) noexcept {
    return IsAfAreaJoinedRefusal(refusal, false);
}

// The refusals an answer to compositeOverlap may carry (#454): the common ones, and CompositeFrameUnavailable and CompositeFrameTooLarge, the
// two codes of compositeFrame. The operation names no camera and has no press, and it has no field, so a field that is added is among them.
[[nodiscard]] constexpr bool IsCompositeOverlapRefusal(WpdAgentV3Rejection refusal) noexcept {
    return refusal == WpdAgentV3Rejection::CompositeFrameUnavailable || refusal == WpdAgentV3Rejection::CompositeFrameTooLarge ||
           IsAfAreaJoinedRefusal(refusal, false);
}

// The reader of the answer to compositeOverlap (#454): the documented fields only, each of its type and range. The length of each list is
// held to `height` before an element is read. The rules that tie one field to another (the seam inside the run of every row) are
// CheckWpdAgentV3CompositeOverlap, which the caller applies after this. The sentences name no value.
[[nodiscard]] inline const char* ReadCompositeOverlapState(const JsonValue& payload, WpdAgentV3CompositeOverlap& out) {
    out = WpdAgentV3CompositeOverlap{};
    if (!HasExactKeys(payload, {"frameNumber", "placementSerial", "width", "height", "seamColumn", "first", "end"})) {
        return "the composite overlap fields are not the documented fields";
    }
    const auto frame_number = ReadCount(payload.object.at("frameNumber"), 1U, kWpdAgentV3MaxCounter);
    const auto placement_serial = ReadCount(payload.object.at("placementSerial"), 0U, kWpdAgentV3MaxCounter);
    const auto width = ReadCount(payload.object.at("width"), 1U, kWpdAgentV2MaxCompositeFrameDimension);
    const auto height = ReadCount(payload.object.at("height"), 1U, kWpdAgentV2MaxCompositeFrameDimension);
    if (!frame_number || !placement_serial) return "the frame number or the placement serial of the composite overlap is out of range";
    if (!width || !height) return "the size of the composite overlap is out of range";
    const auto seam_column = ReadCount(payload.object.at("seamColumn"), 0U, *width - 1U);
    if (!seam_column) return "the seam column of the composite overlap is outside the picture";
    const JsonValue* first = Member(payload, "first", JsonKind::array);
    const JsonValue* end = Member(payload, "end", JsonKind::array);
    if (first == nullptr || end == nullptr) return "a list of the composite overlap has the wrong type";
    if (first->array.size() != *height || end->array.size() != *height) {
        return "a list of the composite overlap does not have one entry for each row";
    }
    out.frame_number = *frame_number;
    out.placement_serial = *placement_serial;
    out.width = *width;
    out.height = *height;
    out.seam_column = *seam_column;
    out.first.reserve(first->array.size());
    out.end.reserve(end->array.size());
    for (const JsonValue& element : first->array) {
        const auto value = ReadCount(element, 0U, *width);
        if (!value) return "a row of the composite overlap starts outside the picture";
        out.first.push_back(*value);
    }
    for (const JsonValue& element : end->array) {
        const auto value = ReadCount(element, 0U, *width);
        if (!value) return "a row of the composite overlap ends outside the picture";
        out.end.push_back(*value);
    }
    return nullptr;
}

// The refusals an answer to resultOriginals may carry (#458): the common ones. The operation names no camera and has no press, and it has no
// field, so a field that is added is among them.
[[nodiscard]] constexpr bool IsResultOriginalsRefusal(WpdAgentV3Rejection refusal) noexcept {
    return IsAfAreaJoinedRefusal(refusal, false);
}

// The reader of the answer to resultOriginals (#458): the five documented items only, each of its type, the list of originals with the four
// fields of an image and the role of an original. The rules that tie one item to another (not offered means nothing else, the sizes, the
// digests, the cameras) are CheckWpdAgentV3ResultOriginals, which the caller applies after this. The sentences name no value.
[[nodiscard]] inline const char* ReadResultOriginalsState(const JsonValue& payload, WpdAgentV3ResultOriginals& out) {
    out = WpdAgentV3ResultOriginals{};
    if (!HasExactKeys(payload, {"offered", "runId", "originals", "label", "note"})) {
        return "the result originals fields are not the documented fields";
    }
    const JsonValue* offered = Member(payload, "offered", JsonKind::boolean);
    const JsonValue* originals = Member(payload, "originals", JsonKind::array);
    const JsonValue* label = Member(payload, "label", JsonKind::string);
    const JsonValue* note = Member(payload, "note", JsonKind::string);
    if (offered == nullptr || originals == nullptr || label == nullptr || note == nullptr) return "a result originals field has the wrong type";
    const JsonValue& run_id = payload.object.at("runId");
    if (run_id.kind == JsonKind::string) {
        out.run_id = run_id.string;
    } else if (run_id.kind != JsonKind::null_value) {
        return "the run of the result originals is not null or a string";
    }
    if (originals->array.size() > kWpdAgentV3ResultOriginalsMaxImages) return "the result originals list more originals than the limit";
    out.offered = offered->boolean;
    out.label = label->string;
    out.note = note->string;
    for (const JsonValue& element : originals->array) {
        if (!HasExactKeys(element, {"cameraAlias", "sha256", "bytes"})) return "an original has fields that are not the documented fields";
        const JsonValue* alias = Member(element, "cameraAlias", JsonKind::string);
        const JsonValue* sha256 = Member(element, "sha256", JsonKind::string);
        if (alias == nullptr || sha256 == nullptr) return "an original field has the wrong type";
        const auto bytes = ReadCount(element.object.at("bytes"), 1U, kWpdAgentV3MaxCounter);
        if (!bytes.has_value()) return "an original size is out of range";
        WpdAgentV3Image image;
        image.role = WpdAgentV3ImageRole::Original;
        image.camera_alias = alias->string;
        image.sha256 = sha256->string;
        image.bytes = *bytes;
        out.originals.push_back(std::move(image));
    }
    return nullptr;
}

// The reader of the answer to readSendsEnded: the one documented field, of its type.
[[nodiscard]] inline const char* ReadSendsEndedState(const JsonValue& payload, WpdAgentV3SendsEnded& out) {
    out = WpdAgentV3SendsEnded{};
    if (!HasExactKeys(payload, {"ended"})) return "the sends-ended fields are not the documented fields";
    const JsonValue* ended = Member(payload, "ended", JsonKind::boolean);
    if (ended == nullptr) return "the ended field has the wrong type";
    out.ended = ended->boolean;
    return nullptr;
}

// The refusals an answer to oneCameraCapture or to a CaptureOne press may carry: the same set as the AF area has, for the same
// reasons. The operation has no camera, so UnknownCameraAlias can only be the press's own.
[[nodiscard]] constexpr bool IsOneCameraRefusal(WpdAgentV3Rejection refusal, bool is_press) noexcept {
    switch (refusal) {
    case WpdAgentV3Rejection::RequestTooLarge:
    case WpdAgentV3Rejection::MalformedEnvelope:
    case WpdAgentV3Rejection::UnexpectedField:
    case WpdAgentV3Rejection::InvalidFieldType:
    case WpdAgentV3Rejection::WpdDualProtocolRequired:
    case WpdAgentV3Rejection::InvalidRequestId:
    case WpdAgentV3Rejection::UnsupportedOperation:
    case WpdAgentV3Rejection::AgentFailure:
        return true;
    case WpdAgentV3Rejection::UnknownPress:
    case WpdAgentV3Rejection::InvalidPressId:
    case WpdAgentV3Rejection::UnknownCameraAlias:
    case WpdAgentV3Rejection::PressAlreadySeen:
    case WpdAgentV3Rejection::PressIdTableFull:
    case WpdAgentV3Rejection::PressNotAllowed:
        return is_press;
    default:
        return false;
    }
}

// The reader of the answer to oneCameraCapture: the documented fields only, each of its type. The rules that tie one field to another
// (the cameras, the reason of a capture that is not allowed, the sentence of each button) are CheckWpdAgentV3OneCameraCapture, which the
// caller applies after this. That the cameras
// are cameras of hello is the caller's too: it has hello.
[[nodiscard]] inline const char* ReadOneCameraCaptureState(const JsonValue& payload, WpdAgentV3OneCameraCapture& out) {
    out = WpdAgentV3OneCameraCapture{};
    if (!HasExactKeys(payload, {"cameras"})) return "the one-camera fields are not the documented fields";
    const JsonValue* cameras = Member(payload, "cameras", JsonKind::array);
    if (cameras == nullptr) return "a one-camera field has the wrong type";
    if (cameras->array.size() > kWpdAgentMaxCameras) return "there are more cameras than the limit";
    for (const auto& element : cameras->array) {
        if (!HasExactKeys(element, {"alias", "button", "capture"})) {
            return "a camera of the one-camera answer has fields that are not the documented fields";
        }
        const JsonValue* alias = Member(element, "alias", JsonKind::string);
        const JsonValue* button = Member(element, "button", JsonKind::string);
        const JsonValue* capture = Member(element, "capture", JsonKind::object);
        if (alias == nullptr || button == nullptr || capture == nullptr) return "a camera field of the one-camera answer has the wrong type";
        if (!HasExactKeys(*capture, {"allowed", "reason"})) return "the capture has fields that are not the documented fields";
        const JsonValue* allowed = Member(*capture, "allowed", JsonKind::boolean);
        const JsonValue* reason = Member(*capture, "reason", JsonKind::string);
        if (allowed == nullptr || reason == nullptr) return "a capture field has the wrong type";
        out.cameras.push_back(WpdAgentV3OneCameraButton{alias->string, button->string, allowed->boolean, reason->string});
    }
    return nullptr;
}

// The reader of the answer to afArea: the documented fields only, each of its type and range. The rules that tie one field to
// another (the reason of a click that is not allowed, the rectangles inside their frame, the sentences) are CheckWpdAgentV3AfArea,
// which the caller applies after this. That the cameras are the cameras of hello is the caller's too: it has hello.
[[nodiscard]] inline const char* ReadAfRect(const JsonValue& value, std::optional<WpdAgentV3AfRect>& out) {
    out.reset();
    if (value.kind == JsonKind::null_value) return nullptr;
    if (!HasExactKeys(value, {"x", "y", "width", "height"})) return "a rectangle has fields that are not the documented fields";
    // A rectangle is in the pixels of a frame, so it is within the largest frame; that it is inside its own frame is the check's.
    const auto x = ReadCount(value.object.at("x"), 0U, kWpdAgentMaxFrameDimension - 1U);
    const auto y = ReadCount(value.object.at("y"), 0U, kWpdAgentMaxFrameDimension - 1U);
    const auto width = ReadCount(value.object.at("width"), 1U, kWpdAgentMaxFrameDimension);
    const auto height = ReadCount(value.object.at("height"), 1U, kWpdAgentMaxFrameDimension);
    if (!x.has_value() || !y.has_value() || !width.has_value() || !height.has_value()) return "a rectangle number is out of range";
    out = WpdAgentV3AfRect{*x, *y, *width, *height};
    return nullptr;
}

[[nodiscard]] inline const char* ReadAfAreaState(const JsonValue& payload, WpdAgentV3AfArea& out) {
    out = WpdAgentV3AfArea{};
    if (!HasExactKeys(payload, {"mergedHint", "cameras"})) return "the AF area fields are not the documented fields";
    const JsonValue* hint = Member(payload, "mergedHint", JsonKind::string);
    const JsonValue* cameras = Member(payload, "cameras", JsonKind::array);
    if (hint == nullptr || cameras == nullptr) return "an AF area field has the wrong type";
    out.merged_hint = hint->string;
    if (cameras->array.size() > kWpdAgentMaxCameras) return "there are more cameras than the limit";
    for (const auto& element : cameras->array) {
        if (!HasExactKeys(element, {"alias", "frameNumber", "frameWidth", "frameHeight", "click", "line", "status", "reported",
                                    "requested"})) {
            return "a camera of the AF area has fields that are not the documented fields";
        }
        const JsonValue* alias = Member(element, "alias", JsonKind::string);
        const JsonValue* line = Member(element, "line", JsonKind::string);
        const JsonValue* status = Member(element, "status", JsonKind::string);
        const JsonValue* click = Member(element, "click", JsonKind::object);
        if (alias == nullptr || line == nullptr || status == nullptr || click == nullptr) {
            return "a camera field of the AF area has the wrong type";
        }
        if (!HasExactKeys(*click, {"allowed", "reason"})) return "the click has fields that are not the documented fields";
        const JsonValue* allowed = Member(*click, "allowed", JsonKind::boolean);
        const JsonValue* reason = Member(*click, "reason", JsonKind::string);
        if (allowed == nullptr || reason == nullptr) return "a click field has the wrong type";
        const auto frame_number = ReadCount(element.object.at("frameNumber"), 0U, kWpdAgentV3MaxCounter);
        const auto frame_width = ReadCount(element.object.at("frameWidth"), 0U, kWpdAgentMaxFrameDimension);
        const auto frame_height = ReadCount(element.object.at("frameHeight"), 0U, kWpdAgentMaxFrameDimension);
        if (!frame_number.has_value() || !frame_width.has_value() || !frame_height.has_value()) {
            return "the frame of a camera of the AF area is out of range";
        }
        WpdAgentV3AfAreaCamera camera;
        camera.alias = alias->string;
        camera.frame_number = *frame_number;
        camera.frame_width = *frame_width;
        camera.frame_height = *frame_height;
        camera.click_allowed = allowed->boolean;
        camera.click_reason = reason->string;
        camera.line = line->string;
        camera.status = status->string;
        if (const char* problem = ReadAfRect(element.object.at("reported"), camera.reported)) return problem;
        if (const char* problem = ReadAfRect(element.object.at("requested"), camera.requested)) return problem;
        out.cameras.push_back(std::move(camera));
    }
    return nullptr;
}

// The reader of the answer to afAreaJoined (#442): the documented fields only, each of its type and range. The rules that tie one
// field to another (the reason of a press that is not allowed, the rectangles inside the picture, the sentences) are
// CheckWpdAgentV3AfAreaJoined, which the caller applies after this. That the cameras are the cameras of hello is the caller's too.
[[nodiscard]] inline const char* ReadAfAreaJoinedPress(const JsonValue& value, WpdAgentV3AfClick& out) {
    if (!HasExactKeys(value, {"allowed", "reason"})) return "a press of the joined AF area has fields that are not the documented fields";
    const JsonValue* allowed = Member(value, "allowed", JsonKind::boolean);
    const JsonValue* reason = Member(value, "reason", JsonKind::string);
    if (allowed == nullptr || reason == nullptr) return "a press field of the joined AF area has the wrong type";
    out.allowed = allowed->boolean;
    out.reason = reason->string;
    return nullptr;
}

[[nodiscard]] inline const char* ReadAfAreaJoinedState(const JsonValue& payload, WpdAgentV3AfAreaJoinedAnswer& out) {
    out = WpdAgentV3AfAreaJoinedAnswer{};
    if (!HasExactKeys(payload, {"frameNumber", "placementSerial", "frameWidth", "frameHeight", "click", "focus", "line", "requested",
                                "cameras"})) {
        return "the joined AF area fields are not the documented fields";
    }
    const JsonValue* click = Member(payload, "click", JsonKind::object);
    const JsonValue* focus = Member(payload, "focus", JsonKind::object);
    const JsonValue* line = Member(payload, "line", JsonKind::string);
    const JsonValue* cameras = Member(payload, "cameras", JsonKind::array);
    if (click == nullptr || focus == nullptr || line == nullptr || cameras == nullptr) {
        return "a joined AF area field has the wrong type";
    }
    const auto frame_number = ReadCount(payload.object.at("frameNumber"), 0U, kWpdAgentV3MaxCounter);
    const auto placement_serial = ReadCount64(payload.object.at("placementSerial"), 0U, kWpdAgentV3MaxJoinedSerial);
    const auto frame_width = ReadCount(payload.object.at("frameWidth"), 0U, kWpdAgentV3MaxJoinedFrameDimension);
    const auto frame_height = ReadCount(payload.object.at("frameHeight"), 0U, kWpdAgentV3MaxJoinedFrameDimension);
    if (!frame_number.has_value() || !placement_serial.has_value() || !frame_width.has_value() || !frame_height.has_value()) {
        return "the picture of the joined AF area is out of range";
    }
    out.frame_number = *frame_number;
    out.placement_serial = *placement_serial;
    out.frame_width = *frame_width;
    out.frame_height = *frame_height;
    out.line = line->string;
    if (const char* problem = ReadAfAreaJoinedPress(*click, out.click)) return problem;
    if (const char* problem = ReadAfAreaJoinedPress(*focus, out.focus)) return problem;
    if (const char* problem = ReadAfRect(payload.object.at("requested"), out.requested)) return problem;
    if (cameras->array.size() > kWpdAgentMaxCameras) return "there are more cameras than the limit";
    for (const auto& element : cameras->array) {
        if (!HasExactKeys(element, {"alias", "reported", "focusMark", "line", "reason"})) {
            return "a camera of the joined AF area has fields that are not the documented fields";
        }
        const JsonValue* alias = Member(element, "alias", JsonKind::string);
        const JsonValue* camera_line = Member(element, "line", JsonKind::string);
        const JsonValue* reason = Member(element, "reason", JsonKind::string);
        if (alias == nullptr || camera_line == nullptr || reason == nullptr) {
            return "a camera field of the joined AF area has the wrong type";
        }
        WpdAgentV3AfAreaJoinedCamera camera;
        camera.alias = alias->string;
        camera.line = camera_line->string;
        camera.reason = reason->string;
        if (const char* problem = ReadAfRect(element.object.at("reported"), camera.reported)) return problem;
        const JsonValue& mark = element.object.at("focusMark");
        if (mark.kind == JsonKind::boolean) {
            camera.focus_mark = mark.boolean;
        } else if (mark.kind != JsonKind::null_value) {
            return "a focus mark of the joined AF area is neither a boolean nor null";
        }
        out.cameras.push_back(std::move(camera));
    }
    return nullptr;
}

// The reader of the answer to afAreaMarks (#442): the documented fields only, each of its type and range. The rules that tie one field to
// another (a mark only with a frame, each camera once) are CheckWpdAgentV3AfAreaMarks, which the caller applies after this. That the cameras
// are the cameras of hello is the caller's too.
[[nodiscard]] inline const char* ReadAfAreaMarksState(const JsonValue& payload, WpdAgentV3AfAreaMarks& out) {
    out = WpdAgentV3AfAreaMarks{};
    if (!HasExactKeys(payload, {"cameras"})) return "the AF area marks fields are not the documented fields";
    const JsonValue* cameras = Member(payload, "cameras", JsonKind::array);
    if (cameras == nullptr) return "an AF area marks field has the wrong type";
    if (cameras->array.size() > kWpdAgentMaxCameras) return "there are more cameras than the limit";
    for (const auto& element : cameras->array) {
        if (!HasExactKeys(element, {"alias", "frameNumber", "focusMark"})) {
            return "a camera of the AF area marks has fields that are not the documented fields";
        }
        const JsonValue* alias = Member(element, "alias", JsonKind::string);
        if (alias == nullptr) return "a camera field of the AF area marks has the wrong type";
        const auto frame_number = ReadCount(element.object.at("frameNumber"), 0U, kWpdAgentV3MaxCounter);
        if (!frame_number.has_value()) return "the frame number of a camera of the AF area marks is out of range";
        WpdAgentV3AfAreaMarksCamera camera;
        camera.alias = alias->string;
        camera.frame_number = *frame_number;
        const JsonValue& mark = element.object.at("focusMark");
        if (mark.kind == JsonKind::boolean) {
            camera.focus_mark = mark.boolean;
        } else if (mark.kind != JsonKind::null_value) {
            return "a focus mark of the AF area marks is neither a boolean nor null";
        }
        out.cameras.push_back(std::move(camera));
    }
    return nullptr;
}

// The reader of the answer to resultAdjust (#445): the eight documented fields only, each of its type and range. The rules that tie one
// field to another (the result there or not, the buttons that follow the status, the sentences) are CheckWpdAgentV3ResultAdjust, which
// the caller applies after this.
[[nodiscard]] inline const char* ReadResultAdjustState(const JsonValue& payload, WpdAgentV3ResultAdjust& out) {
    out = WpdAgentV3ResultAdjust{};
    if (!HasExactKeys(payload, {"runId", "revision", "available", "status", "adjustSerial", "entered", "rows", "allowed"})) {
        return "the result adjust fields are not the documented fields";
    }
    const JsonValue* available = Member(payload, "available", JsonKind::boolean);
    const JsonValue* status = Member(payload, "status", JsonKind::string);
    const JsonValue* entered = Member(payload, "entered", JsonKind::string);
    const JsonValue* rows = Member(payload, "rows", JsonKind::array);
    const JsonValue* allowed = Member(payload, "allowed", JsonKind::object);
    if (available == nullptr || status == nullptr || entered == nullptr || rows == nullptr || allowed == nullptr) {
        return "a result adjust field has the wrong type";
    }
    const JsonValue& run_id = payload.object.at("runId");
    if (run_id.kind == JsonKind::string) {
        out.run_id = run_id.string;
    } else if (run_id.kind != JsonKind::null_value) {
        return "the run of the result adjust is neither null nor a string";
    }
    const JsonValue& revision = payload.object.at("revision");
    if (revision.kind != JsonKind::null_value) {
        const auto version = ReadCount(revision, 1U, kWpdAgentV3MaxResultRevision);
        if (!version.has_value()) return "the version of the result adjust is neither null nor a whole number in range";
        out.revision = *version;
    }
    const auto known_status = WpdAgentV3ResultAdjustStatusFromName(status->string);
    if (!known_status.has_value()) return "the status of the result adjust is not a known status";
    const auto serial = ReadCount(payload.object.at("adjustSerial"), 0U, kWpdAgentV3MaxCounter);
    if (!serial.has_value()) return "the adjust serial is out of range";
    out.available = available->boolean;
    out.status = *known_status;
    out.adjust_serial = *serial;
    out.entered = entered->string;
    if (rows->array.size() > kWpdAgentV3MaxRows) return "there are more rows than the limit";
    for (const auto& element : rows->array) {
        if (element.kind != JsonKind::string) return "a row of the result adjust is not a string";
        out.rows.push_back(element.string);
    }
    if (!HasExactKeys(*allowed, {"step", "reset", "remake", "keep"})) return "the buttons of the result adjust are not the documented fields";
    const JsonValue* step = Member(*allowed, "step", JsonKind::boolean);
    const JsonValue* reset = Member(*allowed, "reset", JsonKind::boolean);
    const JsonValue* remake = Member(*allowed, "remake", JsonKind::boolean);
    const JsonValue* keep = Member(*allowed, "keep", JsonKind::boolean);
    if (step == nullptr || reset == nullptr || remake == nullptr || keep == nullptr) return "a button of the result adjust has the wrong type";
    out.allowed = WpdAgentV3ResultAdjustAllowed{step->boolean, reset->boolean, remake->boolean, keep->boolean};
    return nullptr;
}

// The reader of the crop of the answer to resultPreview (#446): the nine documented fields, each of its type and range, the picture as
// canonical base64 whose length is the declared one, SOI first and EOI last. The rules that tie the crop to the answer and the rules of
// the place and the label are CheckWpdAgentV3ResultPreview, which the caller applies after this.
[[nodiscard]] inline const char* ReadResultPreviewCrop(const JsonValue& element, WpdAgentV3ResultPreviewCrop& out) {
    out = WpdAgentV3ResultPreviewCrop{};
    if (!HasExactKeys(element, {"slot", "left", "top", "width", "height", "seamIndex", "label", "frameBytes", "frameBase64"})) {
        return "the preview crop fields are not the documented fields";
    }
    const JsonValue* slot = Member(element, "slot", JsonKind::string);
    const JsonValue* label = Member(element, "label", JsonKind::string);
    const JsonValue* data = Member(element, "frameBase64", JsonKind::string);
    if (slot == nullptr || label == nullptr || data == nullptr) return "a preview crop field has the wrong type";
    const auto known_slot = WpdAgentV3SeamCropSlotFromName(slot->string);
    if (!known_slot.has_value()) return "the preview crop slot is unknown";
    constexpr auto limit = kWpdAgentV3SeamViewMaxDimension;
    const auto left = ReadCount(element.object.at("left"), 0U, limit);
    const auto top = ReadCount(element.object.at("top"), 0U, limit);
    const auto width = ReadCount(element.object.at("width"), 1U, kWpdAgentMaxFrameDimension);
    const auto height = ReadCount(element.object.at("height"), 1U, kWpdAgentMaxFrameDimension);
    const auto seam_index = ReadCount(element.object.at("seamIndex"), 0U, limit);
    const auto bytes = ReadCount(element.object.at("frameBytes"), 1U, static_cast<std::uint32_t>(kWpdAgentMaxFrameBytes));
    if (!left || !top || !width || !height || !seam_index) return "a preview crop number has the wrong type or range";
    if (!bytes) return "the preview picture byte count is out of range";
    std::optional<std::vector<std::uint8_t>> decoded = DecodeWpdAgentBase64(data->string, kWpdAgentMaxFrameBytes);
    if (!decoded.has_value()) return "the preview picture data is not canonical base64";
    if (decoded->size() != *bytes) return "the preview picture byte count does not match the data";
    out.place = WpdAgentV3SeamViewCrop{*known_slot, *left, *top, *width, *height, *seam_index, label->string};
    out.jpeg.assign(decoded->begin(), decoded->end());
    return nullptr;
}

// The reader of the answer to resultPreview (#446): the six documented fields only, each of its type and range. The rules that tie one
// field to another (the result there or not, the crop only for a shown preview, the sentences, the picture) are
// CheckWpdAgentV3ResultPreview, which the caller applies after this.
[[nodiscard]] inline const char* ReadResultPreviewState(const JsonValue& payload, WpdAgentV3ResultPreview& out) {
    out = WpdAgentV3ResultPreview{};
    if (!HasExactKeys(payload, {"runId", "revision", "previewSerial", "status", "rows", "crop"})) {
        return "the result preview fields are not the documented fields";
    }
    const JsonValue* status = Member(payload, "status", JsonKind::string);
    const JsonValue* rows = Member(payload, "rows", JsonKind::array);
    if (status == nullptr || rows == nullptr) return "a result preview field has the wrong type";
    const JsonValue& run_id = payload.object.at("runId");
    if (run_id.kind == JsonKind::string) {
        out.run_id = run_id.string;
    } else if (run_id.kind != JsonKind::null_value) {
        return "the run of the result preview is neither null nor a string";
    }
    const JsonValue& revision = payload.object.at("revision");
    if (revision.kind != JsonKind::null_value) {
        const auto version = ReadCount(revision, 1U, kWpdAgentV3MaxResultRevision);
        if (!version.has_value()) return "the version of the result preview is neither null nor a whole number in range";
        out.revision = *version;
    }
    const auto known_status = WpdAgentV3ResultPreviewStatusFromName(status->string);
    if (!known_status.has_value()) return "the status of the result preview is not a known status";
    const auto serial = ReadCount(payload.object.at("previewSerial"), 0U, kWpdAgentV3MaxCounter);
    if (!serial.has_value()) return "the preview serial is out of range";
    out.status = *known_status;
    out.preview_serial = *serial;
    if (rows->array.size() > kWpdAgentV3MaxRows) return "there are more rows than the limit";
    for (const auto& element : rows->array) {
        if (element.kind != JsonKind::string) return "a row of the result preview is not a string";
        out.rows.push_back(element.string);
    }
    const JsonValue& crop = payload.object.at("crop");
    if (crop.kind != JsonKind::null_value) {
        WpdAgentV3ResultPreviewCrop read;
        if (crop.kind != JsonKind::object) return "the crop of the result preview is neither null nor an object";
        if (const char* reason = ReadResultPreviewCrop(crop, read)) return reason;
        out.crop = std::move(read);
    }
    return nullptr;
}

// The reader of the answer to calibration: the documented fields only, each of its type and range. The rules that tie one field to
// another (the choices of each step, the outcome and its steps, the condition in force, the suggestion, the sentences) are
// CheckWpdAgentV3Calibration, which the caller applies after this. The rules that tie it to the state are not the reader's: the
// two are read apart.
[[nodiscard]] inline const char* ReadCalibrationState(const JsonValue& payload, WpdAgentV3Calibration& out) {
    out = WpdAgentV3Calibration{};
    if (!HasExactKeys(payload, {"phase", "flowSerial", "entryRows", "rows", "busy", "choices", "outcome", "inForce", "suggest"})) {
        return "the calibration fields are not the documented fields";
    }
    const JsonValue* phase = Member(payload, "phase", JsonKind::string);
    const JsonValue* busy = Member(payload, "busy", JsonKind::boolean);
    const JsonValue* choices = Member(payload, "choices", JsonKind::array);
    if (phase == nullptr || busy == nullptr || choices == nullptr) return "a calibration field has the wrong type";
    const auto known_phase = WpdAgentV3CalibrationPhaseFromName(phase->string);
    if (!known_phase.has_value()) return "the calibration step is not a known step";
    const auto flow_serial = ReadCount(payload.object.at("flowSerial"), 1U, kWpdAgentV3MaxCounter);
    if (!flow_serial.has_value()) return "the flow serial is out of range";
    out.phase = *known_phase;
    out.flow_serial = *flow_serial;
    out.busy = busy->boolean;
    if (const char* reason = ReadRows(payload.object.at("entryRows"), out.entry_rows)) return reason;
    if (const char* reason = ReadRows(payload.object.at("rows"), out.rows)) return reason;

    if (choices->array.size() > kWpdAgentV3MaxCalibrationChoices) return "there are more choices than the limit";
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
        const auto known_action = WpdAgentV3RecalibrationActionFromName(action->string);
        if (!known_action.has_value()) return "a choice action is not a known action";
        out.choices.push_back(
            WpdAgentV3CalibrationChoice{*known_action, label->string, enabled->boolean, reason->string, safe->boolean});
    }

    const JsonValue& outcome = payload.object.at("outcome");
    if (outcome.kind == JsonKind::object) {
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
        const auto known_verdict = WpdAgentV3VerdictFromName(verdict->string);
        if (!known_verdict.has_value()) return "the verdict of the outcome is not a known verdict";
        const auto known_kind = WpdAgentV3UnverifiedKindFromName(kind->string);
        if (!known_kind.has_value()) return "the unverified kind of the outcome is not a known kind";
        const auto outcome_id = ReadCount(outcome.object.at("outcomeId"), 1U, kWpdAgentV3MaxCounter);
        if (!outcome_id.has_value()) return "an outcome id is out of range";
        WpdAgentV3CalibrationOutcome read;
        read.outcome_id = *outcome_id;
        read.verdict = *known_verdict;
        read.unverified_kind = *known_kind;
        read.run_id = run_id->string;
        if (images->array.size() > kWpdAgentV3MaxOutcomeImages) return "there are more outcome images than the limit";
        for (const auto& element : images->array) {
            if (!HasExactKeys(element, {"part", "sha256", "bytes"})) return "an outcome image has fields that are not the documented fields";
            const JsonValue* part = Member(element, "part", JsonKind::string);
            const JsonValue* sha256 = Member(element, "sha256", JsonKind::string);
            if (part == nullptr || sha256 == nullptr) return "an outcome image field has the wrong type";
            const auto known_part = WpdAgentV3ImagePartFromName(part->string);
            if (!known_part.has_value()) return "an outcome image part is not a known part";
            const auto bytes = ReadCount(element.object.at("bytes"), 1U, kWpdAgentV3MaxCounter);
            if (!bytes.has_value()) return "an outcome image size is out of range";
            read.images.push_back(WpdAgentV3CalibrationImage{*known_part, sha256->string, *bytes});
        }
        const JsonValue& columns = outcome.object.at("seamColumns");
        if (columns.kind == JsonKind::object) {
            if (!HasExactKeys(columns, {"newPx", "previousPx"})) return "the seam columns have fields that are not the documented fields";
            const auto new_px = ReadCount(columns.object.at("newPx"), 0U, kWpdAgentV3MaxCounter);
            if (!new_px.has_value()) return "a seam column of the outcome is out of range";
            WpdAgentV3SeamColumns seam_columns;
            seam_columns.new_px = *new_px;
            const JsonValue& previous = columns.object.at("previousPx");
            if (previous.kind != JsonKind::null_value) {
                const auto previous_px = ReadCount(previous, 0U, kWpdAgentV3MaxCounter);
                if (!previous_px.has_value()) return "a seam column of the outcome is out of range";
                seam_columns.previous_px = *previous_px;
            }
            read.seam_columns = seam_columns;
        } else if (columns.kind != JsonKind::null_value) {
            return "the seam columns are neither an object nor null";
        }
        out.outcome = std::move(read);
    } else if (outcome.kind != JsonKind::null_value) {
        return "the outcome is neither an object nor null";
    }

    const JsonValue& in_force = payload.object.at("inForce");
    if (!HasExactKeys(in_force, {"sequence", "mark", "chip", "rows"})) {
        return "the condition in force has fields that are not the documented fields";
    }
    const JsonValue* mark = Member(in_force, "mark", JsonKind::string);
    const JsonValue* chip = Member(in_force, "chip", JsonKind::string);
    if (mark == nullptr || chip == nullptr) return "a condition in force field has the wrong type";
    const auto known_mark = WpdAgentV3MarkFromName(mark->string);
    if (!known_mark.has_value()) return "the mark of the condition in force is not a known mark";
    const JsonValue& sequence = in_force.object.at("sequence");
    if (sequence.kind != JsonKind::null_value) {
        const auto read_sequence = ReadCount(sequence, 1U, kWpdAgentV3MaxSequence);
        if (!read_sequence.has_value()) return "the sequence of the condition in force is out of range";
        out.in_force.sequence = *read_sequence;
    }
    out.in_force.mark = *known_mark;
    out.in_force.chip = chip->string;
    if (const char* reason = ReadRows(in_force.object.at("rows"), out.in_force.rows)) return reason;

    const JsonValue& suggest = payload.object.at("suggest");
    if (suggest.kind == JsonKind::object) {
        if (!HasExactKeys(suggest, {"rows"})) return "the suggestion has fields that are not the documented fields";
        std::vector<WpdAgentV3Row> rows;
        if (const char* reason = ReadRows(suggest.object.at("rows"), rows)) return reason;
        out.suggest = std::move(rows);
    } else if (suggest.kind != JsonKind::null_value) {
        return "the suggestion is neither an object nor null";
    }
    return nullptr;
}

[[nodiscard]] inline const char* ReadRecordingDestinationPreparation(
    const JsonValue& payload, WpdAgentV3RecordingDestinationPreparation& out) {
    if (!HasExactKeys(payload, {"status", "allowed", "reason", "rows"})) {
        return "the preparation fields are not the documented fields";
    }
    const JsonValue* status = Member(payload, "status", JsonKind::string);
    const JsonValue* allowed = Member(payload, "allowed", JsonKind::boolean);
    const JsonValue* reason = Member(payload, "reason", JsonKind::string);
    const JsonValue* rows = Member(payload, "rows", JsonKind::array);
    if (!status || !allowed || !reason || !rows) return "a preparation field has the wrong type";
    const auto known_status = WpdAgentV3RecordingDestinationPreparationStatusFromName(status->string);
    if (!known_status) return "the preparation status is unknown";
    if (rows->array.size() != 2U) return "the preparation must report two rows";
    out.status = *known_status;
    out.allowed = allowed->boolean;
    out.reason = reason->string;
    for (const auto& value : rows->array) {
        if (!HasExactKeys(value, {"alias", "text"})) return "the preparation row fields are not the documented fields";
        const JsonValue* alias = Member(value, "alias", JsonKind::string);
        const JsonValue* text = Member(value, "text", JsonKind::string);
        if (!alias || !text) return "a preparation row has the wrong type";
        out.rows.push_back({alias->string, text->string});
    }
    return nullptr;
}

[[nodiscard]] constexpr bool IsRecordingDestinationPreparationRefusal(
    WpdAgentV3Rejection refusal, bool is_press) noexcept {
    switch (refusal) {
    case WpdAgentV3Rejection::RequestTooLarge:
    case WpdAgentV3Rejection::MalformedEnvelope:
    case WpdAgentV3Rejection::UnexpectedField:
    case WpdAgentV3Rejection::InvalidFieldType:
    case WpdAgentV3Rejection::WpdDualProtocolRequired:
    case WpdAgentV3Rejection::InvalidRequestId:
    case WpdAgentV3Rejection::UnsupportedOperation:
    case WpdAgentV3Rejection::AgentFailure:
        return true;
    case WpdAgentV3Rejection::UnknownPress:
    case WpdAgentV3Rejection::InvalidPressId:
    case WpdAgentV3Rejection::PressAlreadySeen:
    case WpdAgentV3Rejection::PressIdTableFull:
    case WpdAgentV3Rejection::PressNotAllowed:
        return is_press;
    default:
        return false;
    }
}

[[nodiscard]] inline const char* ReadCompositeFramePayload(const JsonValue& payload, WpdAgentV2CompositeFramePayload& out) {
    if (!HasExactKeys(payload, {"frameNumber", "placementSerial", "width", "height", "seamColumn", "frameBytes", "frameBase64"}))
        return "the composite frame payload fields are not the documented fields";
    const auto number = ReadCount(payload.object.at("frameNumber"), 1U, kWpdAgentV3MaxCounter);
    const auto serial = ReadCount(payload.object.at("placementSerial"), 0U, kWpdAgentV3MaxCounter);
    const auto seam = ReadCount(payload.object.at("seamColumn"), 0U, kWpdAgentV2MaxCompositeFrameDimension - 1U);
    if (!number || !serial) return "the frame number or placement serial is out of range";
    if (!seam) return "the seam column is out of range";
    if (const char* reason = wpd_agent_v2_detail::ReadPicture(payload, kWpdAgentV2MaxCompositeFrameBytes,
            kWpdAgentV2MaxCompositeFrameDimension, out.width, out.height, out.jpeg)) return reason;
    if (*seam >= out.width) return "the seam column is outside the picture";
    out.frame_number = *number;
    out.placement_serial = *serial;
    out.seam_column = *seam;
    return nullptr;
}

} // namespace wpd_agent_v3_detail

// Reads one response the way the WPF client must. A field the document does not
// name, a field that is missing, a value outside its range, a sentence that
// breaks the text rules or any of the checks 1 to 15 of the document makes the
// whole response a violation. A refusal must carry exactly the fixed sentence
// of its code, and a PressNotAllowed a code of the press it answers.
//
// Two answers are a version mismatch, not a violation: the v2 refusal of the
// protocol identity in the v2 envelope (what a v2 Agent answers to any v3
// request), and a hello in the v3 envelope whose stage is not 3.
[[nodiscard]] inline WpdAgentV3ResponseParse ParseWpdAgentV3Response(
    std::string_view json, const WpdAgentV3ResponseExpectation& expectation) {
    using namespace wpd_agent_v3_detail;
    WpdAgentV3ResponseParse result;
    const auto violation = [&result](const char* reason) -> WpdAgentV3ResponseParse {
        result.ok = false;
        result.verdict = WpdAgentV3ReaderVerdict::Violation;
        result.response = WpdAgentV3Response{};
        result.violation = reason;
        return result;
    };
    const auto mismatch = [&result](const char* reason) -> WpdAgentV3ResponseParse {
        result.ok = false;
        result.verdict = WpdAgentV3ReaderVerdict::VersionMismatch;
        result.response = WpdAgentV3Response{};
        result.violation = reason;
        return result;
    };

    if (!IsWpdAgentRequestId(expectation.request_id)) {
        return violation("the expectation does not hold the id of the request");
    }
    if (json.size() > kWpdAgentMaxResponseBytes) return violation("the response is too large");
    JsonValue root;
    try {
        root = Parser<kWpdAgentMaxResponseBytes>(json).Parse();
    } catch (const JsonReadFailure&) {
        return violation("the response is not strict JSON");
    }
    if (root.kind != JsonKind::object || JsonDepth(root) > kWpdAgentMaxJsonDepth) {
        return violation("the response is not a JSON object of allowed depth");
    }
    if (!HasExactKeys(root, {"schemaVersion", "simulation", "marker", "requestId", "success", "resultCode", "payload"})) {
        return violation("the envelope fields are not the documented fields");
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
        return violation("an envelope field has the wrong type");
    }
    if (schema->string == kWpdAgentV2SchemaVersion) {
        // The v2 refusal of the protocol identity, read by the v2 reader (any
        // other v2 answer is a violation).
        const WpdAgentV2ResponseParse v2 =
            ParseWpdAgentV2Response(json, WpdAgentV2ResponseExpectation::ForRefusal(expectation.request_id));
        if (v2.ok && !v2.response.success &&
            v2.response.result_code == WpdAgentV2RejectionCode(WpdAgentV2Rejection::WpdDualProtocolRequired)) {
            return mismatch("the answer is the v2 refusal of the protocol identity");
        }
        return violation("the envelope is not the WPD dual v3 envelope");
    }
    if (schema->string != kWpdAgentV3SchemaVersion || simulation->boolean || marker->string != kWpdAgentMarker) {
        return violation("the envelope is not the WPD dual v3 envelope");
    }
    if (!IsWpdAgentRequestId(request_id->string)) return violation("the request id has the wrong shape");
    if (request_id->string != expectation.request_id &&
        (success->boolean || request_id->string != kWpdAgentRejectedRequestId)) {
        return violation("the request id is not the id of the request");
    }

    WpdAgentV3Response response;
    response.success = success->boolean;
    response.request_id = request_id->string;
    response.result_code = result_code->string;

    if (!success->boolean) {
        // Check 1.
        const std::optional<WpdAgentV3Rejection> rejection = WpdAgentV3RejectionFromCode(result_code->string);
        if (!rejection.has_value()) return violation("the refusal code is not a known code");
        const bool preparation_press = expectation.refused_press == WpdAgentV3Press::PrepareRecordingDestination;
        if ((preparation_press || expectation.operation == WpdAgentV3Operation::RecordingDestinationPreparation) &&
            !IsRecordingDestinationPreparationRefusal(*rejection, preparation_press)) {
            return violation("the refusal code is not a code of this preparation operation");
        }
        const bool settings_press = expectation.refused_press == WpdAgentV3Press::CameraSettings;
        if ((settings_press || expectation.operation == WpdAgentV3Operation::CameraSettings) &&
            !IsCameraSettingsRefusal(*rejection, settings_press)) {
            return violation("the refusal code is not a code of the camera settings");
        }
        if (expectation.operation == WpdAgentV3Operation::SeamView && !IsSeamViewRefusal(*rejection)) {
            return violation("the refusal code is not a code of the seam view");
        }
        const bool calibration_press = expectation.refused_press == WpdAgentV3Press::Recalibration;
        if ((calibration_press || expectation.operation == WpdAgentV3Operation::Calibration) &&
            !IsCalibrationRefusal(*rejection, calibration_press)) {
            return violation("the refusal code is not a code of the calibration");
        }
        const bool af_area_press = expectation.refused_press == WpdAgentV3Press::MoveAfArea;
        if ((af_area_press || expectation.operation == WpdAgentV3Operation::AfArea) &&
            !IsAfAreaRefusal(*rejection, af_area_press)) {
            return violation("the refusal code is not a code of the AF area");
        }
        const bool af_area_joined_press = expectation.refused_press == WpdAgentV3Press::MoveAfAreaJoined;
        if ((af_area_joined_press || expectation.operation == WpdAgentV3Operation::AfAreaJoined) &&
            !IsAfAreaJoinedRefusal(*rejection, af_area_joined_press)) {
            return violation("the refusal code is not a code of the joined AF area");
        }
        if (expectation.operation == WpdAgentV3Operation::AfAreaMarks && !IsAfAreaMarksRefusal(*rejection)) {
            return violation("the refusal code is not a code of the AF area marks");
        }
        const bool result_adjust_press = expectation.refused_press == WpdAgentV3Press::AdjustResult;
        if ((result_adjust_press || expectation.operation == WpdAgentV3Operation::ResultAdjust) &&
            !IsResultAdjustRefusal(*rejection, result_adjust_press)) {
            return violation("the refusal code is not a code of the result adjust");
        }
        if (expectation.refused_press == WpdAgentV3Press::DismissResult && !IsResultDismissRefusal(*rejection)) {
            return violation("the refusal code is not a code of the result dismiss");
        }
        if (expectation.operation == WpdAgentV3Operation::ResultPreview && !IsResultPreviewRefusal(*rejection)) {
            return violation("the refusal code is not a code of the result preview");
        }
        if (expectation.operation == WpdAgentV3Operation::ReadSendsEnded && !IsSendsEndedRefusal(*rejection)) {
            return violation("the refusal code is not a code of the sends-ended read");
        }
        if (expectation.operation == WpdAgentV3Operation::CompositeOverlap && !IsCompositeOverlapRefusal(*rejection)) {
            return violation("the refusal code is not a code of the composite overlap");
        }
        if (expectation.operation == WpdAgentV3Operation::ResultOriginals && !IsResultOriginalsRefusal(*rejection)) {
            return violation("the refusal code is not a code of the result originals");
        }
        const bool one_camera_press = expectation.refused_press == WpdAgentV3Press::CaptureOne;
        if ((one_camera_press || expectation.operation == WpdAgentV3Operation::OneCameraCapture) &&
            !IsOneCameraRefusal(*rejection, one_camera_press)) {
            return violation("the refusal code is not a code of the capture of one camera");
        }
        const bool not_allowed = *rejection == WpdAgentV3Rejection::PressNotAllowed;
        const bool fields = not_allowed ? HasExactKeys(*payload, {"detail", "code"}) : HasExactKeys(*payload, {"detail"});
        if (!fields) return violation("the refusal payload fields are not the documented fields");
        const JsonValue* detail = Member(*payload, "detail", JsonKind::string);
        if (detail == nullptr) return violation("the refusal detail has the wrong type");
        if (detail->string.empty() || !IsValidWpdAgentText(detail->string, kWpdAgentMaxDetailBytes)) {
            return violation("the refusal detail is not allowed");
        }
        if (detail->string != WpdAgentV3RejectionDetail(*rejection)) {
            return violation("the refusal detail is not the fixed sentence of the code");
        }
        WpdAgentV3RefusalPayload refusal;
        refusal.detail = detail->string;
        if (not_allowed) {
            const JsonValue* code = Member(*payload, "code", JsonKind::string);
            if (code == nullptr) return violation("the refusal code field has the wrong type");
            const auto known = WpdAgentV3PressCodeFromName(code->string);
            if (!known.has_value()) return violation("the code of PressNotAllowed is not a known code");
            if (!expectation.refused_press.has_value()) {
                return violation("the expectation does not hold the press that was refused");
            }
            if (!IsWpdAgentV3PressCodeOf(*expectation.refused_press, *known)) {
                return violation("the code of PressNotAllowed is not a code of the press");
            }
            refusal.code = *known;
        }
        response.payload = std::move(refusal);
        result.ok = true;
        result.verdict = WpdAgentV3ReaderVerdict::Valid;
        result.response = std::move(response);
        return result;
    }
    if (expectation.refusal_only) return violation("the expectation is for a refusal and this is a success");

    const std::optional<WpdAgentV3Operation> operation = [&]() -> std::optional<WpdAgentV3Operation> {
        for (const WpdAgentV3Operation candidate :
             {WpdAgentV3Operation::Hello, WpdAgentV3Operation::State, WpdAgentV3Operation::Press,
              WpdAgentV3Operation::Frame, WpdAgentV3Operation::CompositeFrame,
              WpdAgentV3Operation::RecordingDestinationPreparation, WpdAgentV3Operation::CameraSettings,
              WpdAgentV3Operation::SeamView, WpdAgentV3Operation::AfArea, WpdAgentV3Operation::Calibration,
              WpdAgentV3Operation::OneCameraCapture, WpdAgentV3Operation::AfAreaJoined, WpdAgentV3Operation::AfAreaMarks,
              WpdAgentV3Operation::ResultAdjust, WpdAgentV3Operation::ResultPreview, WpdAgentV3Operation::ReadSendsEnded,
              WpdAgentV3Operation::CompositeOverlap, WpdAgentV3Operation::ResultOriginals}) {
            if (WpdAgentV3SuccessCode(candidate) == result_code->string) return candidate;
        }
        return std::nullopt;
    }();
    if (!operation.has_value()) return violation("the success code is not a known code");
    if (expectation.operation != *operation) return violation("the success code is not the code of the requested operation");

    switch (*operation) {
    case WpdAgentV3Operation::Hello: {
        // A hello of another stage is another version, whatever else it holds.
        const auto stage = payload->object.find("stage");
        if (stage != payload->object.end()) {
            const auto number = ReadCount(stage->second, 0U, kWpdAgentV3MaxCounter);
            if (number.has_value() && *number != kWpdAgentV3Stage) {
                return mismatch("the hello is of another stage");
            }
        }
        WpdAgentV3HelloPayload hello;
        if (const char* reason = ReadHelloPayload(*payload, hello)) return violation(reason);
        if (!expectation.registered_aliases.empty() && hello.cameras != expectation.registered_aliases) {
            return violation("the camera list is not the expected list");
        }
        response.payload = std::move(hello);
        break;
    }
    case WpdAgentV3Operation::State: {
        WpdAgentV3StatePayload state;
        if (const char* reason = ReadStatePayload(*payload, state)) return violation(reason);
        if (expectation.registered_aliases.empty()) {
            return violation("the expectation does not hold the registered cameras");
        }
        if (const char* reason = CheckWpdAgentV3State(state, &expectation.registered_aliases)) {
            return violation(reason);
        }
        response.payload = std::move(state);
        break;
    }
    case WpdAgentV3Operation::Press: {
        WpdAgentV3PressPayload press;
        if (const char* reason = ReadPressPayload(*payload, press)) return violation(reason);
        if (!expectation.press.has_value()) return violation("the expectation does not hold the press that was sent");
        if (!SamePressPayload(press, *expectation.press)) return violation("the press is not the press that was sent");
        response.payload = std::move(press);
        break;
    }
    case WpdAgentV3Operation::Frame: {
        WpdAgentFramePayload frame;
        if (const char* reason = wpd_agent_v2_detail::ReadFramePayload(*payload, frame)) return violation(reason);
        if (expectation.camera_alias.empty() || expectation.registered_aliases.empty()) {
            return violation("the expectation does not hold the camera that was asked for");
        }
        if (frame.camera_alias != expectation.camera_alias) return violation("the frame is not from the requested camera");
        if (std::find(expectation.registered_aliases.begin(), expectation.registered_aliases.end(),
                      frame.camera_alias) == expectation.registered_aliases.end()) {
            return violation("the frame is from a camera that is not registered");
        }
        response.payload = std::move(frame);
        break;
    }
    case WpdAgentV3Operation::CompositeFrame: {
        WpdAgentV2CompositeFramePayload composite;
        if (const char* reason = wpd_agent_v3_detail::ReadCompositeFramePayload(*payload, composite)) {
            return violation(reason);
        }
        response.payload = std::move(composite);
        break;
    }
    case WpdAgentV3Operation::RecordingDestinationPreparation: {
        WpdAgentV3RecordingDestinationPreparation preparation;
        if (const char* reason = ReadRecordingDestinationPreparation(*payload, preparation)) return violation(reason);
        if (const char* reason = CheckWpdAgentV3RecordingDestinationPreparation(preparation, expectation.registered_aliases)) {
            return violation(reason);
        }
        response.payload = std::move(preparation);
        break;
    }
    case WpdAgentV3Operation::CameraSettings: {
        WpdAgentV3CameraSettings settings;
        if (const char* reason = ReadCameraSettingsState(*payload, settings)) return violation(reason);
        if (expectation.registered_aliases.empty()) return violation("the expectation does not hold the registered cameras");
        if (const char* reason = CheckWpdAgentV3CameraSettings(settings, expectation.registered_aliases)) {
            return violation(reason);
        }
        response.payload = std::move(settings);
        break;
    }
    case WpdAgentV3Operation::SeamView: {
        WpdAgentV3SeamView view;
        if (const char* reason = ReadSeamViewState(*payload, view)) return violation(reason);
        if (const char* reason = CheckWpdAgentV3SeamView(view)) return violation(reason);
        response.payload = std::move(view);
        break;
    }
    case WpdAgentV3Operation::Calibration: {
        WpdAgentV3Calibration calibration;
        if (const char* reason = ReadCalibrationState(*payload, calibration)) return violation(reason);
        if (const char* reason = CheckWpdAgentV3Calibration(calibration)) return violation(reason);
        response.payload = std::move(calibration);
        break;
    }
    case WpdAgentV3Operation::AfArea: {
        WpdAgentV3AfArea af_area;
        if (const char* reason = ReadAfAreaState(*payload, af_area)) return violation(reason);
        if (expectation.registered_aliases.empty()) return violation("the expectation does not hold the registered cameras");
        if (const char* reason = CheckWpdAgentV3AfArea(af_area)) return violation(reason);
        // One entry for each camera of hello, in its order.
        if (af_area.cameras.size() != expectation.registered_aliases.size()) {
            return violation("the AF area does not list the registered cameras");
        }
        for (std::size_t index = 0; index < af_area.cameras.size(); ++index) {
            if (af_area.cameras[index].alias != expectation.registered_aliases[index]) {
                return violation("the AF area does not list the registered cameras");
            }
        }
        response.payload = std::move(af_area);
        break;
    }
    case WpdAgentV3Operation::AfAreaJoined: {
        WpdAgentV3AfAreaJoinedAnswer joined;
        if (const char* reason = ReadAfAreaJoinedState(*payload, joined)) return violation(reason);
        if (expectation.registered_aliases.empty()) return violation("the expectation does not hold the registered cameras");
        if (const char* reason = CheckWpdAgentV3AfAreaJoined(joined)) return violation(reason);
        // One entry for each camera of hello, in its order.
        if (joined.cameras.size() != expectation.registered_aliases.size()) {
            return violation("the joined AF area does not list the registered cameras");
        }
        for (std::size_t index = 0; index < joined.cameras.size(); ++index) {
            if (joined.cameras[index].alias != expectation.registered_aliases[index]) {
                return violation("the joined AF area does not list the registered cameras");
            }
        }
        response.payload = std::move(joined);
        break;
    }
    case WpdAgentV3Operation::AfAreaMarks: {
        WpdAgentV3AfAreaMarks marks;
        if (const char* reason = ReadAfAreaMarksState(*payload, marks)) return violation(reason);
        if (expectation.registered_aliases.empty()) return violation("the expectation does not hold the registered cameras");
        if (const char* reason = CheckWpdAgentV3AfAreaMarks(marks)) return violation(reason);
        // One entry for each camera of hello, in its order.
        if (marks.cameras.size() != expectation.registered_aliases.size()) {
            return violation("the AF area marks do not list the registered cameras");
        }
        for (std::size_t index = 0; index < marks.cameras.size(); ++index) {
            if (marks.cameras[index].alias != expectation.registered_aliases[index]) {
                return violation("the AF area marks do not list the registered cameras");
            }
        }
        response.payload = std::move(marks);
        break;
    }
    case WpdAgentV3Operation::OneCameraCapture: {
        WpdAgentV3OneCameraCapture one_camera;
        if (const char* reason = ReadOneCameraCaptureState(*payload, one_camera)) return violation(reason);
        if (expectation.registered_aliases.empty()) return violation("the expectation does not hold the registered cameras");
        if (const char* reason = CheckWpdAgentV3OneCameraCapture(one_camera)) return violation(reason);
        // The cameras are cameras of hello, once each, in its order: the list is hello's list with cameras left out, never reordered.
        auto from = expectation.registered_aliases.begin();
        for (const WpdAgentV3OneCameraButton& camera : one_camera.cameras) {
            from = std::find(from, expectation.registered_aliases.end(), camera.alias);
            if (from == expectation.registered_aliases.end()) {
                return violation("the one-camera answer does not list registered cameras in the order of hello");
            }
            ++from;
        }
        response.payload = std::move(one_camera);
        break;
    }
    case WpdAgentV3Operation::ResultAdjust: {
        WpdAgentV3ResultAdjust adjust;
        if (const char* reason = ReadResultAdjustState(*payload, adjust)) return violation(reason);
        if (const char* reason = CheckWpdAgentV3ResultAdjust(adjust)) return violation(reason);
        response.payload = std::move(adjust);
        break;
    }
    case WpdAgentV3Operation::ResultPreview: {
        WpdAgentV3ResultPreview preview;
        if (const char* reason = ReadResultPreviewState(*payload, preview)) return violation(reason);
        if (const char* reason = CheckWpdAgentV3ResultPreview(preview)) return violation(reason);
        response.payload = std::move(preview);
        break;
    }
    case WpdAgentV3Operation::ReadSendsEnded: {
        WpdAgentV3SendsEnded sends_ended;
        if (const char* reason = ReadSendsEndedState(*payload, sends_ended)) return violation(reason);
        response.payload = sends_ended;
        break;
    }
    case WpdAgentV3Operation::CompositeOverlap: {
        WpdAgentV3CompositeOverlap overlap;
        if (const char* reason = ReadCompositeOverlapState(*payload, overlap)) return violation(reason);
        if (const char* reason = CheckWpdAgentV3CompositeOverlap(overlap)) return violation(reason);
        response.payload = std::move(overlap);
        break;
    }
    case WpdAgentV3Operation::ResultOriginals: {
        WpdAgentV3ResultOriginals originals;
        if (const char* reason = ReadResultOriginalsState(*payload, originals)) return violation(reason);
        if (expectation.registered_aliases.empty()) return violation("the expectation does not hold the registered cameras");
        if (const char* reason = CheckWpdAgentV3ResultOriginals(originals, expectation.registered_aliases)) return violation(reason);
        response.payload = std::move(originals);
        break;
    }
    // The answer to rigLayout (#463) is read by ParseWpdAgentV3RigLayoutResponse (wpd_camera_agent_v3_rig_layout.hpp), not here: its
    // success code is not in the table above, so this case is not reached.
    case WpdAgentV3Operation::RigLayout:
        return violation("the rigLayout answer is read by its own reader");
    }
    result.ok = true;
    result.verdict = WpdAgentV3ReaderVerdict::Valid;
    result.response = std::move(response);
    return result;
}

} // namespace a0::phase0::experimental
