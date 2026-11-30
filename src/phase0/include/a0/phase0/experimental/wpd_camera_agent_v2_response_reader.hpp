#pragma once

// The strict reader of the answers of the stage 2 Camera Agent
// (`a0.camera-agent.wpd-dual.v2`), and what it expects of the request it is
// answering. The Agent does not read answers; this is the model of the client
// side of the pipe, used by the tests of both codecs.

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v2.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace a0::phase0::experimental {

// ---------------------------------------------------------------------------
// Responses (Agent to WPF), read strictly
// ---------------------------------------------------------------------------

struct WpdAgentV2Response {
    bool success{false};
    std::string request_id;
    std::string result_code;
    std::variant<std::monostate, WpdAgentV2HelloPayload, WpdAgentV2StatePayload,
                 WpdAgentV2PressPayload, WpdAgentFramePayload, WpdAgentV2CompositeFramePayload,
                 WpdAgentRefusalPayload>
        payload;
};

// What the reader knows about the request it is answering. An answer is never
// read without knowing what it answers, so there is no default expectation and
// no public constructor: each operation has its own function below, and each
// takes everything the answer to that operation must match. What a function is
// not given (an empty request id, no cameras, no alias, no press) is not left
// unchecked; the reader refuses the expectation.
struct WpdAgentV2ResponseExpectation {
    // The first hello of an Agent: there is no list of registered cameras yet.
    [[nodiscard]] static WpdAgentV2ResponseExpectation ForFirstHello(std::string request_id) {
        return WpdAgentV2ResponseExpectation(WpdAgentV2Operation::Hello, std::move(request_id));
    }

    // A later hello: the cameras it lists are the registered ones.
    [[nodiscard]] static WpdAgentV2ResponseExpectation ForHello(
        std::string request_id, std::vector<std::string> registered_aliases) {
        WpdAgentV2ResponseExpectation expectation(WpdAgentV2Operation::Hello, std::move(request_id));
        expectation.registered_aliases = std::move(registered_aliases);
        return expectation;
    }

    // A state lists exactly the registered cameras, in the order of `hello`.
    [[nodiscard]] static WpdAgentV2ResponseExpectation ForState(
        std::string request_id, std::vector<std::string> registered_aliases) {
        WpdAgentV2ResponseExpectation expectation(WpdAgentV2Operation::State, std::move(request_id));
        expectation.registered_aliases = std::move(registered_aliases);
        return expectation;
    }

    // The answer to a press repeats the press that was sent.
    [[nodiscard]] static WpdAgentV2ResponseExpectation ForPress(
        std::string request_id, WpdAgentV2PressPayload sent) {
        WpdAgentV2ResponseExpectation expectation(WpdAgentV2Operation::Press, std::move(request_id));
        expectation.press = std::move(sent);
        return expectation;
    }

    // The frame is from the camera that was asked for, which is a registered one.
    [[nodiscard]] static WpdAgentV2ResponseExpectation ForFrame(
        std::string request_id, std::string camera_alias, std::vector<std::string> registered_aliases) {
        WpdAgentV2ResponseExpectation expectation(WpdAgentV2Operation::Frame, std::move(request_id));
        expectation.camera_alias = std::move(camera_alias);
        expectation.registered_aliases = std::move(registered_aliases);
        return expectation;
    }

    [[nodiscard]] static WpdAgentV2ResponseExpectation ForCompositeFrame(std::string request_id) {
        return WpdAgentV2ResponseExpectation(WpdAgentV2Operation::CompositeFrame, std::move(request_id));
    }

    // Only a refusal is read: a success is a violation. A refusal says nothing
    // about the operation, so this fits the answer to any request.
    [[nodiscard]] static WpdAgentV2ResponseExpectation ForRefusal(std::string request_id) {
        WpdAgentV2ResponseExpectation expectation(WpdAgentV2Operation::Hello, std::move(request_id));
        expectation.refusal_only = true;
        return expectation;
    }

    // A success must carry this operation's success code.
    WpdAgentV2Operation operation;
    // A success must echo this id. A refusal may echo it or carry "rejected". It
    // has the shape of a request id.
    std::string request_id;
    // The registered cameras. A `state` must list exactly these in this order, and
    // a `frame` must come from one of them; both are refused when this is empty.
    // A `hello` must not list anything else when this is not empty.
    std::vector<std::string> registered_aliases;
    // For `frame`: the camera that was asked for. Must not be empty.
    std::string camera_alias;
    // For `press`: the payload that was sent. The answer must repeat it. It must be
    // there for a press.
    std::optional<WpdAgentV2PressPayload> press;
    // Only a refusal is expected.
    bool refusal_only{false};

private:
    WpdAgentV2ResponseExpectation(WpdAgentV2Operation operation_in, std::string request_id_in)
        : operation(operation_in), request_id(std::move(request_id_in)) {}
};

struct WpdAgentV2ResponseParse {
    bool ok{false};
    WpdAgentV2Response response;
    // A fixed sentence naming the rule that was broken. Valid when !ok. It does
    // not repeat anything from the response.
    std::string violation;
};

namespace wpd_agent_v2_detail {

[[nodiscard]] inline const char* ReadHelloPayload(
    const JsonValue& payload, WpdAgentV2HelloPayload& out) {
    if (!HasExactKeys(payload, {"stage", "cameras", "presses", "stepPosition"})) {
        return "the hello payload fields are not the documented fields";
    }
    const std::optional<std::uint32_t> stage =
        ReadCount(payload.object.at("stage"), kWpdAgentV2Stage, kWpdAgentV2Stage);
    if (!stage.has_value()) return "the stage is not the supported stage";
    const JsonValue* cameras = Member(payload, "cameras", JsonKind::array);
    const JsonValue* presses = Member(payload, "presses", JsonKind::array);
    const JsonValue* step = Member(payload, "stepPosition", JsonKind::object);
    if (cameras == nullptr || presses == nullptr || step == nullptr) {
        return "a hello field has the wrong type";
    }
    out.stage = *stage;
    out.cameras.clear();
    out.movable_cameras.clear();
    out.sizes.clear();
    for (const auto& element : cameras->array) {
        if (element.kind != JsonKind::string) return "a camera alias is not a string";
        out.cameras.push_back(element.string);
    }
    if (!IsValidWpdAgentAliasList(out.cameras)) return "the camera alias list is not allowed";
    if (presses->array.size() != kWpdAgentV2Presses.size()) {
        return "the press table is not the fixed table";
    }
    for (std::size_t index = 0; index < kWpdAgentV2Presses.size(); ++index) {
        if (presses->array[index].kind != JsonKind::string ||
            presses->array[index].string != WpdAgentV2PressName(kWpdAgentV2Presses[index])) {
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
    if (directions->array.size() != kWpdAgentV2Directions.size()) {
        return "the direction table is not the fixed table";
    }
    for (std::size_t index = 0; index < kWpdAgentV2Directions.size(); ++index) {
        if (directions->array[index].kind != JsonKind::string ||
            directions->array[index].string != WpdAgentV2DirectionName(kWpdAgentV2Directions[index])) {
            return "the direction table is not the fixed table";
        }
    }
    for (const auto& element : sizes->array) {
        if (!HasExactKeys(element, {"size", "text"})) {
            return "a size entry has fields that are not the documented fields";
        }
        const JsonValue* size = Member(element, "size", JsonKind::string);
        const JsonValue* text = Member(element, "text", JsonKind::string);
        if (size == nullptr || text == nullptr) return "a size entry field has the wrong type";
        const std::optional<WpdAgentV2StepSize> known = WpdAgentV2StepSizeFromName(size->string);
        if (!known.has_value()) return "a step size is not in the size table";
        out.sizes.push_back(WpdAgentV2StepSizeText{*known, text->string});
    }
    return CheckWpdAgentV2Hello(out);
}

[[nodiscard]] inline const char* ReadStatePayload(
    const JsonValue& payload, WpdAgentV2StatePayload& out) {
    if (!HasExactKeys(payload, {"cameras", "presses", "composite", "placement", "level",
                                "stepPosition"})) {
        return "the state payload fields are not the documented fields";
    }
    const JsonValue* cameras = Member(payload, "cameras", JsonKind::array);
    const JsonValue* presses = Member(payload, "presses", JsonKind::array);
    const JsonValue* composite = Member(payload, "composite", JsonKind::object);
    const JsonValue* placement = Member(payload, "placement", JsonKind::object);
    const JsonValue* level = Member(payload, "level", JsonKind::array);
    const JsonValue* step_position = Member(payload, "stepPosition", JsonKind::object);
    if (cameras == nullptr || presses == nullptr || composite == nullptr || placement == nullptr ||
        level == nullptr || step_position == nullptr) {
        return "a state field has the wrong type";
    }
    out.cameras.clear();
    out.presses.clear();
    out.level.clear();
    out.step_cameras.clear();
    out.composite = WpdAgentV2Composite{};
    out.placement = WpdAgentV2Placement{};
    for (const auto& element : cameras->array) {
        if (!HasExactKeys(element, {"alias", "state", "frameCount", "frameAgeMs",
                                    "failureText"})) {
            return "a camera entry has fields that are not the documented fields";
        }
        const JsonValue* alias = Member(element, "alias", JsonKind::string);
        const JsonValue* state = Member(element, "state", JsonKind::string);
        const JsonValue* failure = Member(element, "failureText", JsonKind::string);
        if (alias == nullptr || state == nullptr || failure == nullptr) {
            return "a camera entry field has the wrong type";
        }
        const std::optional<WpdAgentCameraState> known_state =
            WpdAgentCameraStateFromName(state->string);
        if (!known_state.has_value()) return "a camera state is not a known state";
        const std::optional<std::uint32_t> count =
            ReadCount(element.object.at("frameCount"), 0U, kWpdAgentV2MaxCounter);
        if (!count.has_value()) return "a frame count is not a whole number in range";
        WpdAgentCameraStatus camera;
        camera.alias = alias->string;
        camera.state = *known_state;
        camera.frame_count = *count;
        camera.failure_text = failure->string;
        const JsonValue& age = element.object.at("frameAgeMs");
        if (age.kind == JsonKind::null_value) {
            camera.frame_age_ms = std::nullopt;
        } else {
            const std::optional<std::uint32_t> value = ReadCount(age, 0U, kWpdAgentV2MaxCounter);
            if (!value.has_value()) return "a frame age is not null or a whole number in range";
            camera.frame_age_ms = *value;
        }
        out.cameras.push_back(std::move(camera));
    }
    for (const auto& element : presses->array) {
        if (!HasExactKeys(element, {"press", "allowed", "reason"})) {
            return "a press entry has fields that are not the documented fields";
        }
        const JsonValue* press = Member(element, "press", JsonKind::string);
        const JsonValue* allowed = Member(element, "allowed", JsonKind::boolean);
        const JsonValue* reason = Member(element, "reason", JsonKind::string);
        if (press == nullptr || allowed == nullptr || reason == nullptr) {
            return "a press entry field has the wrong type";
        }
        const std::optional<WpdAgentV2Press> known_press = WpdAgentV2PressFromName(press->string);
        if (!known_press.has_value()) return "a press is not in the press table";
        WpdAgentV2PressStatus status;
        status.press = *known_press;
        status.allowed = allowed->boolean;
        status.reason = reason->string;
        out.presses.push_back(std::move(status));
    }

    // composite
    if (!HasExactKeys(*composite, {"status", "unconfirmed", "frameNumber", "rows"})) {
        return "the composite fields are not the documented fields";
    }
    const JsonValue* status = Member(*composite, "status", JsonKind::string);
    const JsonValue* unconfirmed = Member(*composite, "unconfirmed", JsonKind::boolean);
    const JsonValue* rows = Member(*composite, "rows", JsonKind::array);
    if (status == nullptr || unconfirmed == nullptr || rows == nullptr) {
        return "a composite field has the wrong type";
    }
    const std::optional<WpdAgentV2CompositeStatus> known_status =
        WpdAgentV2CompositeStatusFromName(status->string);
    if (!known_status.has_value()) return "a composite status is not a known status";
    const std::optional<std::uint32_t> frame_number =
        ReadCount(composite->object.at("frameNumber"), 0U, kWpdAgentV2MaxCounter);
    if (!frame_number.has_value()) return "the composite frame number is out of range";
    out.composite.status = *known_status;
    out.composite.unconfirmed = unconfirmed->boolean;
    out.composite.frame_number = *frame_number;
    for (const auto& element : rows->array) {
        if (!HasExactKeys(element, {"kind", "text"})) {
            return "a composite row has fields that are not the documented fields";
        }
        const JsonValue* kind = Member(element, "kind", JsonKind::string);
        const JsonValue* text = Member(element, "text", JsonKind::string);
        if (kind == nullptr || text == nullptr) return "a composite row field has the wrong type";
        out.composite.rows.push_back(WpdAgentV2CompositeRow{kind->string, text->string});
    }

    // placement
    if (!HasExactKeys(*placement, {"source", "serial"})) {
        return "the placement fields are not the documented fields";
    }
    const JsonValue* source = Member(*placement, "source", JsonKind::string);
    if (source == nullptr) return "a placement field has the wrong type";
    const std::optional<WpdAgentV2PlacementSource> known_source =
        WpdAgentV2PlacementSourceFromName(source->string);
    if (!known_source.has_value()) return "a placement source is not a known source";
    const std::optional<std::uint32_t> serial =
        ReadCount(placement->object.at("serial"), 0U, kWpdAgentV2MaxCounter);
    if (!serial.has_value()) return "the placement serial is out of range";
    out.placement.source = *known_source;
    out.placement.serial = *serial;

    // level
    for (const auto& element : level->array) {
        if (!HasExactKeys(element, {"alias", "position", "mark", "text"})) {
            return "a level entry has fields that are not the documented fields";
        }
        const JsonValue* alias = Member(element, "alias", JsonKind::string);
        const JsonValue* position = Member(element, "position", JsonKind::string);
        const JsonValue* mark = Member(element, "mark", JsonKind::string);
        const JsonValue* text = Member(element, "text", JsonKind::string);
        if (alias == nullptr || position == nullptr || mark == nullptr || text == nullptr) {
            return "a level entry field has the wrong type";
        }
        const std::optional<WpdAgentV2LevelMark> known_mark = WpdAgentV2LevelMarkFromName(mark->string);
        if (!known_mark.has_value()) return "a level mark is not a known mark";
        out.level.push_back(
            WpdAgentV2LevelEntry{alias->string, position->string, *known_mark, text->string});
    }

    // stepPosition
    if (!HasExactKeys(*step_position, {"cameras"})) {
        return "the step position fields are not the documented fields";
    }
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
    return nullptr;
}

[[nodiscard]] inline const char* ReadPressPayload(
    const JsonValue& payload, WpdAgentV2PressPayload& out) {
    const JsonValue* press = Member(payload, "press", JsonKind::string);
    if (press == nullptr) {
        return payload.object.contains("press") ? "a press field has the wrong type"
                                                 : "the press payload fields are not the documented fields";
    }
    const std::optional<WpdAgentV2Press> known_press = WpdAgentV2PressFromName(press->string);
    if (!known_press.has_value()) return "a press is not in the press table";
    const bool step = *known_press == WpdAgentV2Press::StepPosition;
    const bool keys_match = step
        ? HasExactKeys(payload, {"press", "pressId", "cameraAlias", "direction", "size",
                                 "seenSerial"})
        : HasExactKeys(payload, {"press", "pressId"});
    if (!keys_match) return "the press payload fields are not the documented fields";
    const JsonValue* press_id = Member(payload, "pressId", JsonKind::string);
    if (press_id == nullptr) return "a press field has the wrong type";
    if (!IsWpdAgentPressId(press_id->string)) return "the press id is not a valid press id";
    out = WpdAgentV2PressPayload{};
    out.press = *known_press;
    out.press_id = press_id->string;
    if (step) {
        const JsonValue* alias = Member(payload, "cameraAlias", JsonKind::string);
        const JsonValue* direction = Member(payload, "direction", JsonKind::string);
        const JsonValue* size = Member(payload, "size", JsonKind::string);
        if (alias == nullptr || direction == nullptr || size == nullptr) {
            return "a press field has the wrong type";
        }
        const auto seen = ReadCount(payload.object.at("seenSerial"), 0U, kWpdAgentV2MaxCounter);
        if (!seen.has_value()) return "the seen serial is out of range";
        if (!IsWpdAgentCameraAlias(alias->string)) return "the camera alias has the wrong shape";
        const auto known_direction = WpdAgentV2DirectionFromName(direction->string);
        if (!known_direction.has_value()) return "a direction is not in the direction table";
        const auto known_size = WpdAgentV2StepSizeFromName(size->string);
        if (!known_size.has_value()) return "a step size is not in the size table";
        out.camera_alias = alias->string;
        out.direction = *known_direction;
        out.size = *known_size;
        out.seen_serial = *seen;
    }
    return nullptr;
}

[[nodiscard]] inline bool SamePressPayload(
    const WpdAgentV2PressPayload& left, const WpdAgentV2PressPayload& right) {
    if (left.press != right.press || left.press_id != right.press_id) return false;
    if (left.press != WpdAgentV2Press::StepPosition) return true;
    return left.camera_alias == right.camera_alias && left.direction == right.direction &&
           left.size == right.size && left.seen_serial == right.seen_serial;
}

// The picture of a frame or of the composite: SOI first, EOI last, the byte count
// declared and the base64 canonical.
[[nodiscard]] inline const char* ReadPicture(
    const JsonValue& payload, std::size_t max_bytes, std::uint32_t max_dimension,
    std::uint32_t& width, std::uint32_t& height, std::vector<std::uint8_t>& jpeg) {
    const JsonValue* data = Member(payload, "frameBase64", JsonKind::string);
    if (data == nullptr) return "a picture field has the wrong type";
    const auto w = ReadCount(payload.object.at("width"), 1U, max_dimension);
    const auto h = ReadCount(payload.object.at("height"), 1U, max_dimension);
    const auto bytes = ReadCount(
        payload.object.at("frameBytes"), 1U, static_cast<std::uint32_t>(max_bytes));
    if (!w.has_value() || !h.has_value()) return "the picture size is out of range";
    if (!bytes.has_value()) return "the picture byte count is out of range";
    std::optional<std::vector<std::uint8_t>> decoded = DecodeWpdAgentBase64(data->string, max_bytes);
    if (!decoded.has_value()) return "the picture data is not canonical base64";
    if (decoded->size() != *bytes) return "the picture byte count does not match the data";
    if (decoded->size() < 4U || (*decoded)[0] != 0xFFU || (*decoded)[1] != 0xD8U ||
        (*decoded)[decoded->size() - 2U] != 0xFFU || (*decoded)[decoded->size() - 1U] != 0xD9U) {
        return "the picture data does not start with SOI and end with EOI";
    }
    width = *w;
    height = *h;
    jpeg = std::move(*decoded);
    return nullptr;
}

[[nodiscard]] inline const char* ReadFramePayload(
    const JsonValue& payload, WpdAgentFramePayload& out) {
    if (!HasExactKeys(payload, {"cameraAlias", "frameNumber", "width", "height",
                                "frameBytes", "frameBase64"})) {
        return "the frame payload fields are not the documented fields";
    }
    const JsonValue* alias = Member(payload, "cameraAlias", JsonKind::string);
    if (alias == nullptr) return "a frame field has the wrong type";
    if (!IsWpdAgentCameraAlias(alias->string)) return "the camera alias has the wrong shape";
    const auto number = ReadCount(payload.object.at("frameNumber"), 1U, kWpdAgentV2MaxCounter);
    if (!number.has_value()) return "the frame number is out of range";
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> jpeg;
    if (const char* reason = ReadPicture(payload, kWpdAgentMaxFrameBytes, kWpdAgentMaxFrameDimension,
                                         width, height, jpeg)) {
        return reason;
    }
    out.camera_alias = alias->string;
    out.frame_number = *number;
    out.width = width;
    out.height = height;
    out.jpeg = std::move(jpeg);
    return nullptr;
}

[[nodiscard]] inline const char* ReadCompositeFramePayload(
    const JsonValue& payload, WpdAgentV2CompositeFramePayload& out) {
    if (!HasExactKeys(payload, {"frameNumber", "placementSerial", "width", "height",
                                "frameBytes", "frameBase64"})) {
        return "the composite frame payload fields are not the documented fields";
    }
    const auto number = ReadCount(payload.object.at("frameNumber"), 1U, kWpdAgentV2MaxCounter);
    const auto serial = ReadCount(payload.object.at("placementSerial"), 0U, kWpdAgentV2MaxCounter);
    if (!number.has_value()) return "the frame number is out of range";
    if (!serial.has_value()) return "the placement serial is out of range";
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> jpeg;
    if (const char* reason = ReadPicture(payload, kWpdAgentV2MaxCompositeFrameBytes,
                                         kWpdAgentV2MaxCompositeFrameDimension, width, height, jpeg)) {
        return reason;
    }
    out.frame_number = *number;
    out.placement_serial = *serial;
    out.width = width;
    out.height = height;
    out.jpeg = std::move(jpeg);
    return nullptr;
}

} // namespace wpd_agent_v2_detail

// Reads one response the way the WPF client must: a field the document does not
// name, a field that is missing, a value outside its range or a text that looks
// like a path or an identifier makes the whole response a violation. A refusal
// must carry exactly the fixed sentence of its code, so a sentence that repeats
// something of the request is a violation too.
[[nodiscard]] inline WpdAgentV2ResponseParse ParseWpdAgentV2Response(
    std::string_view json, const WpdAgentV2ResponseExpectation& expectation) {
    using namespace wpd_agent_v2_detail;
    WpdAgentV2ResponseParse result;
    const auto violation = [&result](const char* reason) -> WpdAgentV2ResponseParse {
        result.ok = false;
        result.response = WpdAgentV2Response{};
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
    if (!HasExactKeys(root, {"schemaVersion", "simulation", "marker", "requestId", "success",
                             "resultCode", "payload"})) {
        return violation("the envelope fields are not the documented fields");
    }
    const JsonValue* schema = Member(root, "schemaVersion", JsonKind::string);
    const JsonValue* simulation = Member(root, "simulation", JsonKind::boolean);
    const JsonValue* marker = Member(root, "marker", JsonKind::string);
    const JsonValue* request_id = Member(root, "requestId", JsonKind::string);
    const JsonValue* success = Member(root, "success", JsonKind::boolean);
    const JsonValue* result_code = Member(root, "resultCode", JsonKind::string);
    const JsonValue* payload = Member(root, "payload", JsonKind::object);
    if (schema == nullptr || simulation == nullptr || marker == nullptr ||
        request_id == nullptr || success == nullptr || result_code == nullptr ||
        payload == nullptr) {
        return violation("an envelope field has the wrong type");
    }
    if (schema->string != kWpdAgentV2SchemaVersion || simulation->boolean ||
        marker->string != kWpdAgentMarker) {
        return violation("the envelope is not the WPD dual v2 envelope");
    }
    if (!IsWpdAgentRequestId(request_id->string)) {
        return violation("the request id has the wrong shape");
    }
    if (request_id->string != expectation.request_id &&
        (success->boolean || request_id->string != kWpdAgentRejectedRequestId)) {
        return violation("the request id is not the id of the request");
    }

    WpdAgentV2Response response;
    response.success = success->boolean;
    response.request_id = request_id->string;
    response.result_code = result_code->string;

    if (!success->boolean) {
        const std::optional<WpdAgentV2Rejection> rejection =
            WpdAgentV2RejectionFromCode(result_code->string);
        if (!rejection.has_value()) return violation("the refusal code is not a known code");
        if (!HasExactKeys(*payload, {"detail"})) {
            return violation("the refusal payload fields are not the documented fields");
        }
        const JsonValue* detail = Member(*payload, "detail", JsonKind::string);
        if (detail == nullptr) return violation("the refusal detail has the wrong type");
        if (detail->string.empty() || !IsValidWpdAgentText(detail->string, kWpdAgentMaxDetailBytes)) {
            return violation("the refusal detail is not allowed");
        }
        if (detail->string != WpdAgentV2RejectionDetail(*rejection)) {
            return violation("the refusal detail is not the fixed sentence of the code");
        }
        response.payload = WpdAgentRefusalPayload{detail->string};
        result.ok = true;
        result.response = std::move(response);
        return result;
    }
    if (expectation.refusal_only) return violation("the expectation is for a refusal and this is a success");

    const std::optional<WpdAgentV2Operation> operation = [&]() -> std::optional<WpdAgentV2Operation> {
        for (const WpdAgentV2Operation candidate :
             {WpdAgentV2Operation::Hello, WpdAgentV2Operation::State, WpdAgentV2Operation::Press,
              WpdAgentV2Operation::Frame, WpdAgentV2Operation::CompositeFrame}) {
            if (WpdAgentV2SuccessCode(candidate) == result_code->string) return candidate;
        }
        return std::nullopt;
    }();
    if (!operation.has_value()) return violation("the success code is not a known code");
    if (expectation.operation != *operation) {
        return violation("the success code is not the code of the requested operation");
    }

    switch (*operation) {
    case WpdAgentV2Operation::Hello: {
        WpdAgentV2HelloPayload hello;
        if (const char* reason = ReadHelloPayload(*payload, hello)) return violation(reason);
        if (!expectation.registered_aliases.empty() &&
            hello.cameras != expectation.registered_aliases) {
            return violation("the camera list is not the expected list");
        }
        response.payload = std::move(hello);
        break;
    }
    case WpdAgentV2Operation::State: {
        WpdAgentV2StatePayload state;
        if (const char* reason = ReadStatePayload(*payload, state)) return violation(reason);
        if (expectation.registered_aliases.empty()) {
            return violation("the expectation does not hold the registered cameras");
        }
        if (const char* reason = CheckWpdAgentV2State(state, &expectation.registered_aliases)) {
            return violation(reason);
        }
        response.payload = std::move(state);
        break;
    }
    case WpdAgentV2Operation::Press: {
        WpdAgentV2PressPayload press;
        if (const char* reason = ReadPressPayload(*payload, press)) return violation(reason);
        if (!expectation.press.has_value()) {
            return violation("the expectation does not hold the press that was sent");
        }
        if (!SamePressPayload(press, *expectation.press)) {
            return violation("the press is not the press that was sent");
        }
        response.payload = std::move(press);
        break;
    }
    case WpdAgentV2Operation::Frame: {
        WpdAgentFramePayload frame;
        if (const char* reason = ReadFramePayload(*payload, frame)) return violation(reason);
        if (expectation.camera_alias.empty() || expectation.registered_aliases.empty()) {
            return violation("the expectation does not hold the camera that was asked for");
        }
        if (frame.camera_alias != expectation.camera_alias) {
            return violation("the frame is not from the requested camera");
        }
        if (std::find(expectation.registered_aliases.begin(), expectation.registered_aliases.end(),
                      frame.camera_alias) == expectation.registered_aliases.end()) {
            return violation("the frame is from a camera that is not registered");
        }
        response.payload = std::move(frame);
        break;
    }
    case WpdAgentV2Operation::CompositeFrame: {
        WpdAgentV2CompositeFramePayload composite;
        if (const char* reason = ReadCompositeFramePayload(*payload, composite)) {
            return violation(reason);
        }
        response.payload = std::move(composite);
        break;
    }
    }
    result.ok = true;
    result.response = std::move(response);
    return result;
}

} // namespace a0::phase0::experimental
