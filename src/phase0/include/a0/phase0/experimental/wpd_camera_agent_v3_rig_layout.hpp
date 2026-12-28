#pragma once

// The answer to the optional operation `rigLayout` of `a0.camera-agent.wpd-dual.v3` (#463: which body is on the left and which on the right
// of the two cameras on the screen, how many quarter turns each is shown with, whether that placement was calibrated, and whether the
// placement may be changed now), and the reader of the acceptance and of the refusals of the presses SwapSides, TurnCamera and TurnBoth.
//
// The operation takes no field and changes nothing in the Agent. The placement it names is the one the screen draws; the pictures that the
// Agent sends are never turned in the originals. A screen that does not read it is not told of it, and an Agent that does not offer it
// refuses the operation with UnsupportedOperation and the presses with UnknownPress.
//
// The answer, in this order: rigLayoutSerial (1 to 2,147,483,647: the serial that a press names), left and right (each the camera alias of
// the body, quarterTurns 0 to 3, and heading: the words "left: " or "right: " (in Japanese) and the alias), calibrated (whether the
// placement is the one of the calibration in force), line (the sentence under the pictures when it is not, empty when it is), recordNote
// (the sentence about an unreadable record of an earlier placement, empty when there is none), swapSides (allowed and reason) and turn
// (null: the turns are not offered; or allowed and reason, the same as swapSides). The reasons and the sentences are shown as they are:
// they name no camera alias, no path, no time and no count of the Agent's own; the headings alone name an alias.
//
// Like the other headers of the agreement, this one only reads and writes bytes; a value that breaks a rule is not sent (the writer throws
// instead). The reader applies the same rules (CheckWpdAgentV3RigLayout), so that the Agent cannot send what the client refuses.

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_text.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

// The words before the alias of a heading: the left body and the right body.
inline constexpr std::string_view kWpdAgentV3RigLayoutLeftHeadingPrefix = "\xE5\xB7\xA6: ";
inline constexpr std::string_view kWpdAgentV3RigLayoutRightHeadingPrefix = "\xE5\x8F\xB3: ";

// One side of the placement: the body that is shown there, the quarter turns it is shown with (0 to 3) and its heading.
struct WpdAgentV3RigLayoutSide {
    std::string camera;
    std::uint32_t quarter_turns{0};
    std::string heading;
    friend bool operator==(const WpdAgentV3RigLayoutSide&, const WpdAgentV3RigLayoutSide&) = default;
};

// Whether a change of the placement may be made now. `reason` is empty exactly when it may.
struct WpdAgentV3RigLayoutChange {
    bool allowed{false};
    std::string reason;
    friend bool operator==(const WpdAgentV3RigLayoutChange&, const WpdAgentV3RigLayoutChange&) = default;
};

struct WpdAgentV3RigLayout {
    std::uint32_t rig_layout_serial{1};
    WpdAgentV3RigLayoutSide left;
    WpdAgentV3RigLayoutSide right;
    bool calibrated{false};
    // The sentence under the pictures when the placement is not calibrated; empty exactly when it is.
    std::string line;
    // The sentence about an unreadable record of an earlier placement; empty when there is none.
    std::string record_note;
    WpdAgentV3RigLayoutChange swap_sides;
    // Empty when the turns are not offered (an Agent from before stage 2 of #463); otherwise allowed exactly when swap_sides is.
    std::optional<WpdAgentV3RigLayoutChange> turn;
    friend bool operator==(const WpdAgentV3RigLayout&, const WpdAgentV3RigLayout&) = default;
};

namespace wpd_agent_v3_rig_layout_detail {

[[nodiscard]] inline const char* CheckSide(const WpdAgentV3RigLayoutSide& side, std::string_view heading_prefix,
                                           const std::vector<std::string>& registered_aliases) {
    if (!IsWpdAgentCameraAlias(side.camera)) return "a body of the placement is not a camera alias";
    if (std::ranges::find(registered_aliases, side.camera) == registered_aliases.end()) {
        return "a body of the placement is not a camera of hello";
    }
    if (side.quarter_turns > 3U) return "the quarter turns of a body are not 0 to 3";
    if (side.heading != std::string(heading_prefix) + side.camera) return "a heading is not the words of its side and the alias";
    return nullptr;
}

[[nodiscard]] inline const char* CheckChange(const WpdAgentV3RigLayoutChange& change) {
    if (change.allowed != change.reason.empty()) return "a reason and its allowed flag disagree";
    if (!change.reason.empty() && !IsWpdAgentV3DisplayText(change.reason)) return "a reason of the placement is not allowed";
    return nullptr;
}

} // namespace wpd_agent_v3_rig_layout_detail

// nullptr when the answer keeps the rules, else the first rule it breaks: the serial is 1 or more; the two bodies are two different cameras
// of `registered_aliases` (the cameras of `hello`); each side has 0 to 3 quarter turns and its heading is the words of its side and its alias;
// the line is a sentence exactly when the placement is not calibrated; the sentences and the reasons are display texts (they name no camera);
// a change is allowed exactly when its reason is empty.
[[nodiscard]] inline const char* CheckWpdAgentV3RigLayout(
    const WpdAgentV3RigLayout& layout, const std::vector<std::string>& registered_aliases) {
    using namespace wpd_agent_v3_rig_layout_detail;
    if (layout.rig_layout_serial < 1U || layout.rig_layout_serial > kWpdAgentV3MaxCounter) {
        return "the serial of the placement is out of range";
    }
    if (const char* reason = CheckSide(layout.left, kWpdAgentV3RigLayoutLeftHeadingPrefix, registered_aliases)) return reason;
    if (const char* reason = CheckSide(layout.right, kWpdAgentV3RigLayoutRightHeadingPrefix, registered_aliases)) return reason;
    if (layout.left.camera == layout.right.camera) return "the two sides of the placement are the same camera";
    if (layout.calibrated != layout.line.empty()) return "the line and the calibrated flag disagree";
    if (!layout.line.empty() && !IsWpdAgentV3DisplayText(layout.line)) return "the line of the placement is not allowed";
    if (!layout.record_note.empty() && !IsWpdAgentV3DisplayText(layout.record_note)) return "the note of the record is not allowed";
    if (const char* reason = CheckChange(layout.swap_sides)) return reason;
    if (layout.turn.has_value()) {
        if (const char* reason = CheckChange(*layout.turn)) return reason;
    }
    return nullptr;
}

namespace wpd_agent_v3_rig_layout_detail {

inline void AppendSide(std::string& output, const WpdAgentV3RigLayoutSide& side) {
    using namespace wpd_agent_v3_detail;
    output += "{\"camera\":" + Quote(side.camera) + ",\"quarterTurns\":" + Number(side.quarter_turns);
    output += ",\"heading\":" + Quote(side.heading) + "}";
}

inline void AppendChange(std::string& output, const WpdAgentV3RigLayoutChange& change) {
    using namespace wpd_agent_v3_detail;
    output += std::string("{\"allowed\":") + (change.allowed ? "true" : "false") + ",\"reason\":" + Quote(change.reason) + "}";
}

} // namespace wpd_agent_v3_rig_layout_detail

// The answer to rigLayout. Throws (RequireBuild) when CheckWpdAgentV3RigLayout fails against `registered_aliases`.
[[nodiscard]] inline std::string BuildWpdAgentV3RigLayoutResponse(
    std::string_view request_id, const WpdAgentV3RigLayout& layout, const std::vector<std::string>& registered_aliases) {
    using namespace wpd_agent_v3_detail;
    using namespace wpd_agent_v3_rig_layout_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(CheckWpdAgentV3RigLayout(layout, registered_aliases) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV3ResultRigLayout);
    output += "{\"rigLayoutSerial\":" + Number(layout.rig_layout_serial);
    output += ",\"left\":";
    AppendSide(output, layout.left);
    output += ",\"right\":";
    AppendSide(output, layout.right);
    output += std::string(",\"calibrated\":") + (layout.calibrated ? "true" : "false");
    output += ",\"line\":" + Quote(layout.line);
    output += ",\"recordNote\":" + Quote(layout.record_note);
    output += ",\"swapSides\":";
    AppendChange(output, layout.swap_sides);
    output += ",\"turn\":";
    if (layout.turn.has_value()) {
        AppendChange(output, *layout.turn);
    } else {
        output += "null";
    }
    output += "}}";
    RequireBuild(output.size() <= kWpdAgentMaxResponseBytes);
    return output;
}

// ---------------------------------------------------------------------------
// The reader (the rules of the client; the same rules as the C# reader)
// ---------------------------------------------------------------------------

// What the reader found. `ok` with `refusal` empty: a success (a placement for rigLayout, a press that was accepted for a press). `ok` with
// `refusal`: a refusal that keeps the rules (a code of the set of this operation or press, its fixed sentence and, for PressNotAllowed, a
// code of the press). `!ok`: a violation, with the reason.
struct WpdAgentV3RigLayoutParse {
    bool ok{false};
    std::string violation;
    std::string request_id;
    std::optional<WpdAgentV3Rejection> refusal;
    std::optional<WpdAgentV3PressCode> refusal_code;
    // Valid for a success of rigLayout.
    WpdAgentV3RigLayout layout;
    // Valid for an accepted press.
    std::optional<WpdAgentV3PressPayload> press;
};

namespace wpd_agent_v3_rig_layout_detail {

// The refusals that an answer to rigLayout may carry: the common ones (it names no camera, has no press and takes no field).
[[nodiscard]] constexpr bool IsRigLayoutRefusal(WpdAgentV3Rejection refusal, bool is_press, bool names_camera, bool has_direction) noexcept {
    switch (refusal) {
    case WpdAgentV3Rejection::RequestTooLarge:
    case WpdAgentV3Rejection::MalformedEnvelope:
    case WpdAgentV3Rejection::UnexpectedField:
    case WpdAgentV3Rejection::InvalidFieldType:
    case WpdAgentV3Rejection::WpdDualProtocolRequired:
    case WpdAgentV3Rejection::InvalidRequestId:
    case WpdAgentV3Rejection::UnsupportedOperation:
    case WpdAgentV3Rejection::AgentFailure: return true;
    case WpdAgentV3Rejection::UnknownPress:
    case WpdAgentV3Rejection::InvalidPressId:
    case WpdAgentV3Rejection::PressAlreadySeen:
    case WpdAgentV3Rejection::PressIdTableFull:
    case WpdAgentV3Rejection::PressNotAllowed: return is_press;
    case WpdAgentV3Rejection::UnknownCameraAlias: return is_press && names_camera;
    case WpdAgentV3Rejection::UnknownDirection: return is_press && has_direction;
    default: return false;
    }
}

struct Envelope {
    bool ok{false};
    std::string violation;
    wpd_agent_v3_detail::JsonValue root;
    bool success{false};
    std::string request_id;
    std::string result_code;
};

[[nodiscard]] inline Envelope ReadEnvelope(std::string_view json, std::string_view expected_request_id) {
    using namespace wpd_agent_v3_detail;
    Envelope envelope;
    const auto fail = [&envelope](const char* reason) {
        envelope.ok = false;
        envelope.violation = reason;
        return envelope;
    };
    if (!IsWpdAgentRequestId(expected_request_id)) return fail("the expectation does not hold the id of the request");
    if (json.size() > kWpdAgentMaxResponseBytes) return fail("the response is too large");
    try {
        envelope.root = Parser<kWpdAgentMaxResponseBytes>(json).Parse();
    } catch (const JsonReadFailure&) {
        return fail("the response is not strict JSON");
    }
    const JsonValue& root = envelope.root;
    if (root.kind != JsonKind::object || JsonDepth(root) > kWpdAgentMaxJsonDepth) {
        return fail("the response is not a JSON object of allowed depth");
    }
    if (!HasExactKeys(root, {"schemaVersion", "simulation", "marker", "requestId", "success", "resultCode", "payload"})) {
        return fail("the envelope fields are not the documented fields");
    }
    const JsonValue* schema = Member(root, "schemaVersion", JsonKind::string);
    const JsonValue* simulation = Member(root, "simulation", JsonKind::boolean);
    const JsonValue* marker = Member(root, "marker", JsonKind::string);
    const JsonValue* request_id = Member(root, "requestId", JsonKind::string);
    const JsonValue* success = Member(root, "success", JsonKind::boolean);
    const JsonValue* result_code = Member(root, "resultCode", JsonKind::string);
    const JsonValue* payload = Member(root, "payload", JsonKind::object);
    if (schema == nullptr || simulation == nullptr || marker == nullptr || request_id == nullptr || success == nullptr ||
        result_code == nullptr || payload == nullptr) {
        return fail("an envelope field has the wrong type");
    }
    if (schema->string != kWpdAgentV3SchemaVersion || simulation->boolean || marker->string != kWpdAgentMarker) {
        return fail("the envelope is not the WPD dual v3 envelope");
    }
    if (!IsWpdAgentRequestId(request_id->string)) return fail("the request id has the wrong shape");
    if (request_id->string != expected_request_id && (success->boolean || request_id->string != kWpdAgentRejectedRequestId)) {
        return fail("the request id is not the id of the request");
    }
    envelope.ok = true;
    envelope.success = success->boolean;
    envelope.request_id = request_id->string;
    envelope.result_code = result_code->string;
    return envelope;
}

// A refusal: a known code of the set, exactly the fixed sentence of the code, and for PressNotAllowed a code of the press.
[[nodiscard]] inline WpdAgentV3RigLayoutParse ReadRefusal(const Envelope& envelope, std::optional<WpdAgentV3Press> refused_press) {
    using namespace wpd_agent_v3_detail;
    WpdAgentV3RigLayoutParse result;
    const auto violation = [&result](const char* reason) {
        result.ok = false;
        result.violation = reason;
        return result;
    };
    const JsonValue* payload = Member(envelope.root, "payload", JsonKind::object);
    const std::optional<WpdAgentV3Rejection> rejection = WpdAgentV3RejectionFromCode(envelope.result_code);
    if (!rejection.has_value()) return violation("the refusal code is not a known code");
    const bool is_press = refused_press.has_value();
    const bool names_camera = refused_press == WpdAgentV3Press::TurnCamera;
    const bool has_direction = refused_press == WpdAgentV3Press::TurnCamera || refused_press == WpdAgentV3Press::TurnBoth;
    if (!IsRigLayoutRefusal(*rejection, is_press, names_camera, has_direction)) {
        return violation("the refusal code is not a code of the placement");
    }
    const bool not_allowed = *rejection == WpdAgentV3Rejection::PressNotAllowed;
    const bool fields = not_allowed ? HasExactKeys(*payload, {"detail", "code"}) : HasExactKeys(*payload, {"detail"});
    if (!fields) return violation("the refusal payload fields are not the documented fields");
    const JsonValue* detail = Member(*payload, "detail", JsonKind::string);
    if (detail == nullptr) return violation("the refusal detail has the wrong type");
    if (detail->string.empty() || !IsValidWpdAgentText(detail->string, kWpdAgentMaxDetailBytes)) {
        return violation("the refusal detail is not allowed");
    }
    if (detail->string != WpdAgentV3RejectionDetail(*rejection)) return violation("the refusal detail is not the fixed sentence of the code");
    if (not_allowed) {
        const JsonValue* code = Member(*payload, "code", JsonKind::string);
        if (code == nullptr) return violation("the refusal code field has the wrong type");
        const auto known = WpdAgentV3PressCodeFromName(code->string);
        if (!known.has_value()) return violation("the code of PressNotAllowed is not a known code");
        if (!refused_press.has_value() || !IsWpdAgentV3PressCodeOf(*refused_press, *known)) {
            return violation("the code of PressNotAllowed is not a code of the press");
        }
        result.refusal_code = *known;
    }
    result.ok = true;
    result.request_id = envelope.request_id;
    result.refusal = *rejection;
    return result;
}

[[nodiscard]] inline const char* ReadSide(const wpd_agent_v3_detail::JsonValue& value, WpdAgentV3RigLayoutSide& out) {
    using namespace wpd_agent_v3_detail;
    if (!HasExactKeys(value, {"camera", "quarterTurns", "heading"})) return "a side of the placement has not the documented fields";
    const JsonValue* camera = Member(value, "camera", JsonKind::string);
    const JsonValue* heading = Member(value, "heading", JsonKind::string);
    if (camera == nullptr || heading == nullptr) return "a field of a side of the placement has the wrong type";
    const auto turns = ReadCount(value.object.at("quarterTurns"), 0U, 3U);
    if (!turns.has_value()) return "the quarter turns of a side are not a whole number of 0 to 3";
    out.camera = camera->string;
    out.quarter_turns = *turns;
    out.heading = heading->string;
    return nullptr;
}

[[nodiscard]] inline const char* ReadChange(const wpd_agent_v3_detail::JsonValue& value, WpdAgentV3RigLayoutChange& out) {
    using namespace wpd_agent_v3_detail;
    if (!HasExactKeys(value, {"allowed", "reason"})) return "a change of the placement has not the documented fields";
    const JsonValue* allowed = Member(value, "allowed", JsonKind::boolean);
    const JsonValue* reason = Member(value, "reason", JsonKind::string);
    if (allowed == nullptr || reason == nullptr) return "a field of a change of the placement has the wrong type";
    out.allowed = allowed->boolean;
    out.reason = reason->string;
    return nullptr;
}

} // namespace wpd_agent_v3_rig_layout_detail

// Reads the answer to a rigLayout request that had `request_id`. A field the document does not name, a field that is missing, a value outside
// its range, a sentence that breaks the text rules, a camera that is not one of `registered_aliases` or any rule of CheckWpdAgentV3RigLayout
// that is broken makes the whole answer a violation. A refusal must carry a code of the common set and exactly the fixed sentence of the code.
[[nodiscard]] inline WpdAgentV3RigLayoutParse ParseWpdAgentV3RigLayoutResponse(
    std::string_view json, std::string_view request_id, const std::vector<std::string>& registered_aliases) {
    using namespace wpd_agent_v3_detail;
    using namespace wpd_agent_v3_rig_layout_detail;
    WpdAgentV3RigLayoutParse result;
    const auto violation = [&result](const char* reason) {
        result.ok = false;
        result.violation = reason;
        return result;
    };
    const Envelope envelope = ReadEnvelope(json, request_id);
    if (!envelope.ok) return violation(envelope.violation.c_str());
    if (!envelope.success) return ReadRefusal(envelope, std::nullopt);
    if (envelope.result_code != kWpdAgentV3ResultRigLayout) return violation("the success code is not the code of the requested operation");
    const JsonValue& payload = envelope.root.object.at("payload");
    if (!HasExactKeys(payload, {"rigLayoutSerial", "left", "right", "calibrated", "line", "recordNote", "swapSides", "turn"})) {
        return violation("the placement payload fields are not the documented fields");
    }
    WpdAgentV3RigLayout layout;
    const auto serial = ReadCount(payload.object.at("rigLayoutSerial"), 1U, kWpdAgentV3MaxCounter);
    if (!serial.has_value()) return violation("the serial of the placement is not a whole number in range");
    layout.rig_layout_serial = *serial;
    if (const char* reason = ReadSide(payload.object.at("left"), layout.left)) return violation(reason);
    if (const char* reason = ReadSide(payload.object.at("right"), layout.right)) return violation(reason);
    const JsonValue* calibrated = Member(payload, "calibrated", JsonKind::boolean);
    const JsonValue* line = Member(payload, "line", JsonKind::string);
    const JsonValue* record_note = Member(payload, "recordNote", JsonKind::string);
    if (calibrated == nullptr || line == nullptr || record_note == nullptr) return violation("a field of the placement has the wrong type");
    layout.calibrated = calibrated->boolean;
    layout.line = line->string;
    layout.record_note = record_note->string;
    if (const char* reason = ReadChange(payload.object.at("swapSides"), layout.swap_sides)) return violation(reason);
    const JsonValue& turn = payload.object.at("turn");
    if (turn.kind != JsonKind::null_value) {
        WpdAgentV3RigLayoutChange change;
        if (const char* reason = ReadChange(turn, change)) return violation(reason);
        layout.turn = std::move(change);
    }
    if (const char* reason = CheckWpdAgentV3RigLayout(layout, registered_aliases)) return violation(reason);
    result.ok = true;
    result.request_id = envelope.request_id;
    result.layout = std::move(layout);
    return result;
}

// Reads the answer to a SwapSides, TurnCamera or TurnBoth press that was sent as `sent`. An acceptance repeats the press exactly (the press
// name, the pressId, the rigLayoutSerial and, for a turn, the body of a TurnCamera and the direction); anything else is a violation. A
// refusal must carry a code of the set of the placement presses (the common ones, the press ones, UnknownCameraAlias for TurnCamera and
// UnknownDirection for a turn) and exactly the fixed sentence of the code; a PressNotAllowed carries one of kRigLayoutCodes.
[[nodiscard]] inline WpdAgentV3RigLayoutParse ParseWpdAgentV3RigLayoutPressResponse(
    std::string_view json, std::string_view request_id, const WpdAgentV3PressPayload& sent) {
    using namespace wpd_agent_v3_detail;
    using namespace wpd_agent_v3_rig_layout_detail;
    WpdAgentV3RigLayoutParse result;
    const auto violation = [&result](const char* reason) {
        result.ok = false;
        result.violation = reason;
        return result;
    };
    if (!PressHasRigLayoutSerial(sent.press)) return violation("the press is not a press of the placement");
    const Envelope envelope = ReadEnvelope(json, request_id);
    if (!envelope.ok) return violation(envelope.violation.c_str());
    if (!envelope.success) return ReadRefusal(envelope, sent.press);
    if (envelope.result_code != kWpdAgentV2ResultPress) return violation("the success code is not the code of a press");
    const JsonValue& payload = envelope.root.object.at("payload");
    if (!PressFieldsMatch(payload, sent.press)) return violation("the press payload fields are not the documented fields");
    const JsonValue* press = Member(payload, "press", JsonKind::string);
    const JsonValue* press_id = Member(payload, "pressId", JsonKind::string);
    if (press == nullptr || press_id == nullptr) return violation("a press field has the wrong type");
    if (WpdAgentV3PressFromName(press->string) != sent.press) return violation("the press is not the press that was sent");
    if (!IsWpdAgentPressId(press_id->string) || press_id->string != sent.press_id) return violation("the press id is not the id that was sent");
    const auto serial = ReadCount(payload.object.at("rigLayoutSerial"), 1U, kWpdAgentV3MaxCounter);
    if (!serial.has_value() || *serial != sent.seen_rig_layout_serial) return violation("the serial of the press is not the serial that was sent");
    WpdAgentV3PressPayload accepted;
    accepted.press = sent.press;
    accepted.press_id = press_id->string;
    accepted.seen_rig_layout_serial = *serial;
    if (sent.press == WpdAgentV3Press::TurnCamera) {
        const JsonValue* alias = Member(payload, "cameraAlias", JsonKind::string);
        if (alias == nullptr || !IsWpdAgentCameraAlias(alias->string)) return violation("the camera alias has the wrong shape");
        if (alias->string != sent.camera_alias) return violation("the camera is not the camera that was sent");
        accepted.camera_alias = alias->string;
    }
    if (sent.press != WpdAgentV3Press::SwapSides) {
        const JsonValue* direction = Member(payload, "direction", JsonKind::string);
        if (direction == nullptr) return violation("the direction has the wrong type");
        const auto known = WpdAgentV3TurnDirectionFromName(direction->string);
        if (!known.has_value() || *known != sent.turn_direction) return violation("the direction is not the direction that was sent");
        accepted.turn_direction = *known;
    }
    result.ok = true;
    result.request_id = envelope.request_id;
    result.press = std::move(accepted);
    return result;
}

} // namespace a0::phase0::experimental
