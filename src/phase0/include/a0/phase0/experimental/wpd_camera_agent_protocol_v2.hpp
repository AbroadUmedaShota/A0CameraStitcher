#pragma once

// Codec for the WPD dual Camera Agent protocol `a0.camera-agent.wpd-dual.v2`
// (Issue #351, stage 2). The wire format, limits, evaluation order and samples
// are specified in docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V2.md and
// tests/fixtures/wpd-camera-agent-v2/.
//
// This header builds on the v1 codec (wpd_camera_agent_protocol.hpp), which is
// not changed: it uses the v1 value shapes, the text rules, the base64 coding
// and the strict JSON helpers, and writes its own envelope, so a v1 reader and
// a v2 reader refuse each other's bytes at the protocol identity check.
//
// Like v1, this header only reads and writes bytes. It does not open a camera,
// a pipe or a process, and it does not know the state of a session: whether a
// press is allowed and whether a frame exists are decided by the caller, which
// then asks this header to word the answer. It is not read by the Agent yet:
// the stage 2 change that turns the Agent's stage and schema on is the one that
// includes it.
//
// This header holds the types, the limits, the request reader and the writers
// of the answers (what the Agent uses). Three more headers hold the rest:
//   - wpd_camera_agent_v2_text.hpp: the rules for the sentences that are shown.
//   - wpd_camera_agent_v2_press_judge.hpp: the press id ledger, the rule for the
//     reference camera and the one function that judges a press (the order of
//     the checks after the form of the request).
//   - wpd_camera_agent_v2_response_reader.hpp: the strict reader of the answers
//     and what it expects, which the client side of the pipe mirrors.
//
// Rules held here (the request side is the Agent's trust boundary):
//   - A request is at most 65,536 bytes, strict JSON, at most 32 levels deep.
//     Unknown operations, unknown fields, missing fields, unknown directions,
//     unknown step sizes and an alias that is not byte-for-byte registered are
//     refused. The fields of a press depend on the press.
//   - A refusal carries a fixed sentence per result code. It never echoes
//     anything taken from the request (not the alias, the direction, the size
//     or the serial).
//   - Text that goes out (reasons, rows, level positions and texts, amount
//     texts, camera position words) follows the v1 text rules and is never empty where the
//     document says so. The sentences of the composite display do not name a
//     camera alias: they use position words that the Agent makes. A value that
//     fails the rules is not sent: the builders throw instead.
//   - The response reader is strict in the same way: any field that the
//     document does not name is a violation, not something to skip.
//   - The press id ledger keeps StepPosition ids in a table of their own, so that
//     a long session of hand steps cannot fill the table of StartLive and
//     StopLive. A full table refuses only what it holds (a StepPosition, or a
//     StartLive), never forgets an id, and a StopLive is still judged when the
//     table of the control presses is full.

#include "a0/phase0/experimental/wpd_camera_agent_protocol.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v2_text.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace a0::phase0::experimental {

inline constexpr std::string_view kWpdAgentV2SchemaVersion = "a0.camera-agent.wpd-dual.v2";

inline constexpr std::uint32_t kWpdAgentV2Stage = 2;
inline constexpr std::size_t kWpdAgentV2MaxCompositeFrameBytes = 262'144;
inline constexpr std::uint32_t kWpdAgentV2MaxCompositeFrameDimension = 1024;
inline constexpr std::size_t kWpdAgentV2MaxCompositeRows = 16;
inline constexpr std::size_t kWpdAgentV2MaxRowKindChars = 32;
// The largest value of a counter on the wire (serials, frame numbers).
inline constexpr std::uint32_t kWpdAgentV2MaxCounter = 2'147'483'647U;
// Provisional values (see the document). The table of StepPosition ids is much
// larger because a long session presses it many times; a full table refuses a
// StepPosition (it does not forget an old id, which would let a replayed press
// take effect once more).
inline constexpr std::size_t kWpdAgentV2ControlLedgerCapacity = 1024;
inline constexpr std::size_t kWpdAgentV2StepLedgerCapacity = 65'536;

enum class WpdAgentV2Operation { Hello, State, Press, Frame, CompositeFrame };
enum class WpdAgentV2Press { StartLive, StopLive, StepPosition };
// The order is the order of the direction table of `hello`.
enum class WpdAgentV2Direction { Left, Right, Up, Down, RotateCcw, RotateCw };
// The order is the order of the size table of `hello`.
enum class WpdAgentV2StepSize { Fine, Coarse, Pixel };
enum class WpdAgentV2CompositeStatus { Unavailable, Drawn, NotBuilt };
enum class WpdAgentV2PlacementSource { None, FixedCondition, Manual };
enum class WpdAgentV2LevelMark { None, Collecting, BodyUnverified };

inline constexpr std::array<WpdAgentV2Direction, 6> kWpdAgentV2Directions{
    WpdAgentV2Direction::Left, WpdAgentV2Direction::Right, WpdAgentV2Direction::Up,
    WpdAgentV2Direction::Down, WpdAgentV2Direction::RotateCcw, WpdAgentV2Direction::RotateCw};
inline constexpr std::array<WpdAgentV2StepSize, 3> kWpdAgentV2StepSizes{
    WpdAgentV2StepSize::Fine, WpdAgentV2StepSize::Coarse, WpdAgentV2StepSize::Pixel};
inline constexpr std::array<WpdAgentV2Press, 3> kWpdAgentV2Presses{
    WpdAgentV2Press::StartLive, WpdAgentV2Press::StopLive, WpdAgentV2Press::StepPosition};

// One value per refusal result code: the 16 of v1, then the 5 of v2.
enum class WpdAgentV2Rejection {
    RequestTooLarge,
    MalformedEnvelope,
    UnexpectedField,
    InvalidFieldType,
    WpdDualProtocolRequired,
    InvalidRequestId,
    UnsupportedOperation,
    UnknownPress,
    InvalidPressId,
    UnknownCameraAlias,
    PressAlreadySeen,
    PressIdTableFull,
    PressNotAllowed,
    LiveViewFrameUnavailable,
    LiveViewFrameTooLarge,
    AgentFailure,
    CompositeFrameUnavailable,
    CompositeFrameTooLarge,
    CameraNotMovable,
    UnknownDirection,
    UnknownStepSize,
};

template<class Value>
using WpdAgentV2Answer = std::variant<Value, WpdAgentV2Rejection>;

inline constexpr std::string_view kWpdAgentV2ResultHello = "AgentHello";
inline constexpr std::string_view kWpdAgentV2ResultState = "AgentState";
inline constexpr std::string_view kWpdAgentV2ResultPress = "PressAccepted";
inline constexpr std::string_view kWpdAgentV2ResultFrame = "LiveFrame";
inline constexpr std::string_view kWpdAgentV2ResultCompositeFrame = "CompositeFrame";

struct WpdAgentV2RejectionInfo {
    WpdAgentV2Rejection rejection;
    std::string_view code;
    std::string_view detail;
};

inline constexpr std::array<WpdAgentV2RejectionInfo, 21> kWpdAgentV2Rejections{{
    {WpdAgentV2Rejection::RequestTooLarge, "RequestTooLarge",
     "the request is larger than the limit"},
    {WpdAgentV2Rejection::MalformedEnvelope, "MalformedEnvelope",
     "the request is not a well-formed protocol JSON object"},
    {WpdAgentV2Rejection::UnexpectedField, "UnexpectedField",
     "the payload has a field that is not part of the operation"},
    {WpdAgentV2Rejection::InvalidFieldType, "InvalidFieldType",
     "a field has a type that is not allowed"},
    {WpdAgentV2Rejection::WpdDualProtocolRequired, "WpdDualProtocolRequired",
     "the request is not the WPD dual v2 protocol for this host"},
    {WpdAgentV2Rejection::InvalidRequestId, "InvalidRequestId",
     "the request id is not a valid request id"},
    {WpdAgentV2Rejection::UnsupportedOperation, "UnsupportedOperation",
     "the operation is not supported"},
    {WpdAgentV2Rejection::UnknownPress, "UnknownPress",
     "the press is not in the press table"},
    {WpdAgentV2Rejection::InvalidPressId, "InvalidPressId",
     "the press id is not a valid press id"},
    {WpdAgentV2Rejection::UnknownCameraAlias, "UnknownCameraAlias",
     "the camera alias is not a registered alias"},
    {WpdAgentV2Rejection::PressAlreadySeen, "PressAlreadySeen",
     "this press id was already used"},
    {WpdAgentV2Rejection::PressIdTableFull, "PressIdTableFull",
     "the press id table is full"},
    {WpdAgentV2Rejection::PressNotAllowed, "PressNotAllowed",
     "the press is not allowed in the current state"},
    {WpdAgentV2Rejection::LiveViewFrameUnavailable, "LiveViewFrameUnavailable",
     "no decoded frame is available for this camera"},
    {WpdAgentV2Rejection::LiveViewFrameTooLarge, "LiveViewFrameTooLarge",
     "the decoded frame is larger than the limit"},
    {WpdAgentV2Rejection::AgentFailure, "AgentFailure",
     "the agent could not handle the request"},
    {WpdAgentV2Rejection::CompositeFrameUnavailable, "CompositeFrameUnavailable",
     "no composite frame is available"},
    {WpdAgentV2Rejection::CompositeFrameTooLarge, "CompositeFrameTooLarge",
     "the composite frame is larger than the limit"},
    {WpdAgentV2Rejection::CameraNotMovable, "CameraNotMovable",
     "the camera is the reference camera and is not moved"},
    {WpdAgentV2Rejection::UnknownDirection, "UnknownDirection",
     "the direction is not in the direction table"},
    {WpdAgentV2Rejection::UnknownStepSize, "UnknownStepSize",
     "the step size is not in the size table"},
}};

[[nodiscard]] inline const WpdAgentV2RejectionInfo& WpdAgentV2RejectionInfoOf(
    WpdAgentV2Rejection rejection) noexcept {
    for (const auto& entry : kWpdAgentV2Rejections) {
        if (entry.rejection == rejection) return entry;
    }
    return kWpdAgentV2Rejections[15];
}

[[nodiscard]] inline std::string_view WpdAgentV2RejectionCode(
    WpdAgentV2Rejection rejection) noexcept {
    return WpdAgentV2RejectionInfoOf(rejection).code;
}

[[nodiscard]] inline std::string_view WpdAgentV2RejectionDetail(
    WpdAgentV2Rejection rejection) noexcept {
    return WpdAgentV2RejectionInfoOf(rejection).detail;
}

[[nodiscard]] inline std::optional<WpdAgentV2Rejection> WpdAgentV2RejectionFromCode(
    std::string_view code) noexcept {
    for (const auto& entry : kWpdAgentV2Rejections) {
        if (entry.code == code) return entry.rejection;
    }
    return std::nullopt;
}

[[nodiscard]] constexpr std::string_view WpdAgentV2OperationName(
    WpdAgentV2Operation operation) noexcept {
    switch (operation) {
    case WpdAgentV2Operation::Hello: return "hello";
    case WpdAgentV2Operation::State: return "state";
    case WpdAgentV2Operation::Press: return "press";
    case WpdAgentV2Operation::Frame: return "frame";
    case WpdAgentV2Operation::CompositeFrame: return "compositeFrame";
    }
    return {};
}

[[nodiscard]] inline std::optional<WpdAgentV2Operation> WpdAgentV2OperationFromName(
    std::string_view name) noexcept {
    if (name == "hello") return WpdAgentV2Operation::Hello;
    if (name == "state") return WpdAgentV2Operation::State;
    if (name == "press") return WpdAgentV2Operation::Press;
    if (name == "frame") return WpdAgentV2Operation::Frame;
    if (name == "compositeFrame") return WpdAgentV2Operation::CompositeFrame;
    return std::nullopt;
}

[[nodiscard]] constexpr std::string_view WpdAgentV2SuccessCode(
    WpdAgentV2Operation operation) noexcept {
    switch (operation) {
    case WpdAgentV2Operation::Hello: return kWpdAgentV2ResultHello;
    case WpdAgentV2Operation::State: return kWpdAgentV2ResultState;
    case WpdAgentV2Operation::Press: return kWpdAgentV2ResultPress;
    case WpdAgentV2Operation::Frame: return kWpdAgentV2ResultFrame;
    case WpdAgentV2Operation::CompositeFrame: return kWpdAgentV2ResultCompositeFrame;
    }
    return {};
}

[[nodiscard]] constexpr std::string_view WpdAgentV2PressName(WpdAgentV2Press press) noexcept {
    switch (press) {
    case WpdAgentV2Press::StartLive: return "StartLive";
    case WpdAgentV2Press::StopLive: return "StopLive";
    case WpdAgentV2Press::StepPosition: return "StepPosition";
    }
    return {};
}

[[nodiscard]] inline std::optional<WpdAgentV2Press> WpdAgentV2PressFromName(
    std::string_view name) noexcept {
    if (name == "StartLive") return WpdAgentV2Press::StartLive;
    if (name == "StopLive") return WpdAgentV2Press::StopLive;
    if (name == "StepPosition") return WpdAgentV2Press::StepPosition;
    return std::nullopt;
}

[[nodiscard]] constexpr std::string_view WpdAgentV2DirectionName(
    WpdAgentV2Direction direction) noexcept {
    switch (direction) {
    case WpdAgentV2Direction::Left: return "left";
    case WpdAgentV2Direction::Right: return "right";
    case WpdAgentV2Direction::Up: return "up";
    case WpdAgentV2Direction::Down: return "down";
    case WpdAgentV2Direction::RotateCcw: return "rotateCcw";
    case WpdAgentV2Direction::RotateCw: return "rotateCw";
    }
    return {};
}

// Case sensitive: "Left" is not a direction.
[[nodiscard]] inline std::optional<WpdAgentV2Direction> WpdAgentV2DirectionFromName(
    std::string_view name) noexcept {
    for (const WpdAgentV2Direction direction : kWpdAgentV2Directions) {
        if (WpdAgentV2DirectionName(direction) == name) return direction;
    }
    return std::nullopt;
}

[[nodiscard]] constexpr std::string_view WpdAgentV2StepSizeName(
    WpdAgentV2StepSize size) noexcept {
    switch (size) {
    case WpdAgentV2StepSize::Fine: return "fine";
    case WpdAgentV2StepSize::Coarse: return "coarse";
    case WpdAgentV2StepSize::Pixel: return "pixel";
    }
    return {};
}

[[nodiscard]] inline std::optional<WpdAgentV2StepSize> WpdAgentV2StepSizeFromName(
    std::string_view name) noexcept {
    for (const WpdAgentV2StepSize size : kWpdAgentV2StepSizes) {
        if (WpdAgentV2StepSizeName(size) == name) return size;
    }
    return std::nullopt;
}

[[nodiscard]] constexpr std::string_view WpdAgentV2CompositeStatusName(
    WpdAgentV2CompositeStatus status) noexcept {
    switch (status) {
    case WpdAgentV2CompositeStatus::Unavailable: return "unavailable";
    case WpdAgentV2CompositeStatus::Drawn: return "drawn";
    case WpdAgentV2CompositeStatus::NotBuilt: return "notBuilt";
    }
    return {};
}

[[nodiscard]] inline std::optional<WpdAgentV2CompositeStatus> WpdAgentV2CompositeStatusFromName(
    std::string_view name) noexcept {
    if (name == "unavailable") return WpdAgentV2CompositeStatus::Unavailable;
    if (name == "drawn") return WpdAgentV2CompositeStatus::Drawn;
    if (name == "notBuilt") return WpdAgentV2CompositeStatus::NotBuilt;
    return std::nullopt;
}

[[nodiscard]] constexpr std::string_view WpdAgentV2PlacementSourceName(
    WpdAgentV2PlacementSource source) noexcept {
    switch (source) {
    case WpdAgentV2PlacementSource::None: return "none";
    case WpdAgentV2PlacementSource::FixedCondition: return "fixed-condition";
    case WpdAgentV2PlacementSource::Manual: return "manual";
    }
    return {};
}

[[nodiscard]] inline std::optional<WpdAgentV2PlacementSource> WpdAgentV2PlacementSourceFromName(
    std::string_view name) noexcept {
    if (name == "none") return WpdAgentV2PlacementSource::None;
    if (name == "fixed-condition") return WpdAgentV2PlacementSource::FixedCondition;
    if (name == "manual") return WpdAgentV2PlacementSource::Manual;
    return std::nullopt;
}

[[nodiscard]] constexpr std::string_view WpdAgentV2LevelMarkName(
    WpdAgentV2LevelMark mark) noexcept {
    switch (mark) {
    case WpdAgentV2LevelMark::None: return "none";
    case WpdAgentV2LevelMark::Collecting: return "collecting";
    case WpdAgentV2LevelMark::BodyUnverified: return "bodyUnverified";
    }
    return {};
}

[[nodiscard]] inline std::optional<WpdAgentV2LevelMark> WpdAgentV2LevelMarkFromName(
    std::string_view name) noexcept {
    if (name == "none") return WpdAgentV2LevelMark::None;
    if (name == "collecting") return WpdAgentV2LevelMark::Collecting;
    if (name == "bodyUnverified") return WpdAgentV2LevelMark::BodyUnverified;
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Value shapes
// ---------------------------------------------------------------------------

// 1 to 32 ASCII letters. The kind of a row of the composite band; an open set.
[[nodiscard]] inline bool IsWpdAgentV2RowKind(std::string_view value) noexcept {
    if (value.empty() || value.size() > kWpdAgentV2MaxRowKindChars) return false;
    return std::all_of(value.begin(), value.end(), [](char c) {
        return wpd_agent_detail::IsAsciiLetter(c);
    });
}

namespace wpd_agent_v2_detail {

using ::a0::common::protocol_json::JsonKind;
using ::a0::common::protocol_json::JsonValue;
using wpd_agent_detail::HasExactKeys;
using wpd_agent_detail::JsonDepth;
using wpd_agent_detail::JsonReadFailure;
using wpd_agent_detail::Member;
using wpd_agent_detail::Parser;
using wpd_agent_detail::Quote;
using wpd_agent_detail::ReadCount;
using wpd_agent_detail::SafeRequestIdOf;

[[nodiscard]] inline std::string ResponsePrefix(
    std::string_view request_id, bool success, std::string_view result_code) {
    std::string output;
    output += "{\"schemaVersion\":";
    output += Quote(kWpdAgentV2SchemaVersion);
    output += ",\"simulation\":false,\"marker\":";
    output += Quote(kWpdAgentMarker);
    output += ",\"requestId\":";
    output += Quote(request_id);
    output += success ? ",\"success\":true" : ",\"success\":false";
    output += ",\"resultCode\":";
    output += Quote(result_code);
    output += ",\"payload\":";
    return output;
}

} // namespace wpd_agent_v2_detail

// ---------------------------------------------------------------------------
// Requests (WPF to Agent)
// ---------------------------------------------------------------------------

struct WpdAgentV2Request {
    std::string request_id;
    WpdAgentV2Operation operation{WpdAgentV2Operation::Hello};
    // press only
    WpdAgentV2Press press{WpdAgentV2Press::StartLive};
    std::string press_id;
    // frame, and StepPosition
    std::string camera_alias;
    // StepPosition only
    WpdAgentV2Direction direction{WpdAgentV2Direction::Left};
    WpdAgentV2StepSize size{WpdAgentV2StepSize::Fine};
    // The serial of the composite that was on the screen when the press was
    // made. The codec reads its form (a whole number from 0 to 2,147,483,647);
    // whether it is stale is for the Agent's hand step to judge.
    std::uint32_t seen_serial{0};
};

struct WpdAgentV2RequestParse {
    bool ok{false};
    // Valid when ok.
    WpdAgentV2Request request;
    // Valid when !ok.
    WpdAgentV2Rejection rejection{WpdAgentV2Rejection::AgentFailure};
    // The request id to answer with when !ok: the request's own id when it was
    // read and has the right shape, otherwise "rejected".
    std::string request_id = std::string(kWpdAgentRejectedRequestId);
};

namespace wpd_agent_v2_detail {

[[nodiscard]] inline WpdAgentV2RequestParse RefuseRequest(
    WpdAgentV2Rejection rejection, std::string request_id) {
    WpdAgentV2RequestParse result;
    result.ok = false;
    result.rejection = rejection;
    result.request_id = std::move(request_id);
    return result;
}

[[nodiscard]] inline WpdAgentV2RequestParse RefuseRequest(WpdAgentV2Rejection rejection) {
    return RefuseRequest(rejection, std::string(kWpdAgentRejectedRequestId));
}

[[nodiscard]] inline bool IsRegisteredAlias(
    std::string_view alias, const std::vector<std::string>& registered_aliases) {
    // Exact comparison only: "cam-a" is not "CAM-A".
    return IsWpdAgentCameraAlias(alias) &&
           std::find(registered_aliases.begin(), registered_aliases.end(), alias) !=
               registered_aliases.end();
}

[[nodiscard]] inline WpdAgentV2RequestParse ParseRequestChecked(
    std::string_view json, const std::vector<std::string>& registered_aliases) {
    // 0. Too large: not parsed at all.
    if (json.size() > kWpdAgentMaxRequestBytes) {
        return RefuseRequest(WpdAgentV2Rejection::RequestTooLarge);
    }

    // 1. Not JSON, not an object, too deep.
    JsonValue root;
    try {
        root = Parser<kWpdAgentMaxRequestBytes>(json).Parse();
    } catch (const JsonReadFailure&) {
        return RefuseRequest(WpdAgentV2Rejection::MalformedEnvelope);
    }
    if (root.kind != JsonKind::object || JsonDepth(root) > kWpdAgentMaxJsonDepth) {
        return RefuseRequest(WpdAgentV2Rejection::MalformedEnvelope);
    }
    const std::string safe_id = SafeRequestIdOf(root);

    // 2. Envelope fields: exactly the six.
    if (!HasExactKeys(root, {"schemaVersion", "simulation", "marker", "requestId",
                             "operation", "payload"})) {
        return RefuseRequest(WpdAgentV2Rejection::UnexpectedField, safe_id);
    }

    // 3. Envelope types.
    const JsonValue* schema = Member(root, "schemaVersion", JsonKind::string);
    const JsonValue* simulation = Member(root, "simulation", JsonKind::boolean);
    const JsonValue* marker = Member(root, "marker", JsonKind::string);
    const JsonValue* request_id = Member(root, "requestId", JsonKind::string);
    const JsonValue* operation = Member(root, "operation", JsonKind::string);
    const JsonValue* payload = Member(root, "payload", JsonKind::object);
    if (schema == nullptr || simulation == nullptr || marker == nullptr ||
        request_id == nullptr || operation == nullptr || payload == nullptr) {
        return RefuseRequest(WpdAgentV2Rejection::InvalidFieldType, safe_id);
    }

    // 4. Protocol identity.
    if (schema->string != kWpdAgentV2SchemaVersion || simulation->boolean ||
        marker->string != kWpdAgentMarker) {
        return RefuseRequest(WpdAgentV2Rejection::WpdDualProtocolRequired, safe_id);
    }

    // 5. Request id shape (the answer then carries "rejected").
    if (!IsWpdAgentRequestId(request_id->string)) {
        return RefuseRequest(WpdAgentV2Rejection::InvalidRequestId);
    }

    // 6. Operation (the payload is not looked at yet).
    const std::optional<WpdAgentV2Operation> known_operation =
        WpdAgentV2OperationFromName(operation->string);
    if (!known_operation.has_value()) {
        return RefuseRequest(WpdAgentV2Rejection::UnsupportedOperation, request_id->string);
    }

    WpdAgentV2Request request;
    request.request_id = request_id->string;
    request.operation = *known_operation;
    const std::string& id = request.request_id;

    // 7 to 10. Payload fields, then payload types, then payload values.
    switch (*known_operation) {
    case WpdAgentV2Operation::Hello:
    case WpdAgentV2Operation::State:
    case WpdAgentV2Operation::CompositeFrame:
        if (!payload->object.empty()) {
            return RefuseRequest(WpdAgentV2Rejection::UnexpectedField, id);
        }
        break;
    case WpdAgentV2Operation::Frame: {
        if (!HasExactKeys(*payload, {"cameraAlias"})) {
            return RefuseRequest(WpdAgentV2Rejection::UnexpectedField, id);
        }
        const JsonValue* alias = Member(*payload, "cameraAlias", JsonKind::string);
        if (alias == nullptr) {
            return RefuseRequest(WpdAgentV2Rejection::InvalidFieldType, id);
        }
        if (!IsRegisteredAlias(alias->string, registered_aliases)) {
            return RefuseRequest(WpdAgentV2Rejection::UnknownCameraAlias, id);
        }
        request.camera_alias = alias->string;
        break;
    }
    case WpdAgentV2Operation::Press: {
        // 7. The press name is the one field every press has.
        if (!payload->object.contains("press")) {
            return RefuseRequest(WpdAgentV2Rejection::UnexpectedField, id);
        }
        const JsonValue* press = Member(*payload, "press", JsonKind::string);
        if (press == nullptr) {
            return RefuseRequest(WpdAgentV2Rejection::InvalidFieldType, id);
        }
        // 8. The press table.
        const std::optional<WpdAgentV2Press> known_press = WpdAgentV2PressFromName(press->string);
        if (!known_press.has_value()) {
            return RefuseRequest(WpdAgentV2Rejection::UnknownPress, id);
        }
        // 9. The fields of this press, then their types.
        const bool step = *known_press == WpdAgentV2Press::StepPosition;
        const bool keys_match = step
            ? HasExactKeys(*payload, {"press", "pressId", "cameraAlias", "direction", "size",
                                      "seenSerial"})
            : HasExactKeys(*payload, {"press", "pressId"});
        if (!keys_match) {
            return RefuseRequest(WpdAgentV2Rejection::UnexpectedField, id);
        }
        const JsonValue* press_id = Member(*payload, "pressId", JsonKind::string);
        if (press_id == nullptr) {
            return RefuseRequest(WpdAgentV2Rejection::InvalidFieldType, id);
        }
        const JsonValue* alias = nullptr;
        const JsonValue* direction = nullptr;
        const JsonValue* size = nullptr;
        std::optional<std::uint32_t> seen_serial;
        if (step) {
            alias = Member(*payload, "cameraAlias", JsonKind::string);
            direction = Member(*payload, "direction", JsonKind::string);
            size = Member(*payload, "size", JsonKind::string);
            seen_serial = ReadCount(payload->object.at("seenSerial"), 0U, kWpdAgentV2MaxCounter);
            if (alias == nullptr || direction == nullptr || size == nullptr ||
                !seen_serial.has_value()) {
                return RefuseRequest(WpdAgentV2Rejection::InvalidFieldType, id);
            }
        }
        // 10. The values, in this order.
        if (!IsWpdAgentPressId(press_id->string)) {
            return RefuseRequest(WpdAgentV2Rejection::InvalidPressId, id);
        }
        request.press = *known_press;
        request.press_id = press_id->string;
        if (step) {
            if (!IsRegisteredAlias(alias->string, registered_aliases)) {
                return RefuseRequest(WpdAgentV2Rejection::UnknownCameraAlias, id);
            }
            const std::optional<WpdAgentV2Direction> known_direction =
                WpdAgentV2DirectionFromName(direction->string);
            if (!known_direction.has_value()) {
                return RefuseRequest(WpdAgentV2Rejection::UnknownDirection, id);
            }
            const std::optional<WpdAgentV2StepSize> known_size =
                WpdAgentV2StepSizeFromName(size->string);
            if (!known_size.has_value()) {
                return RefuseRequest(WpdAgentV2Rejection::UnknownStepSize, id);
            }
            request.camera_alias = alias->string;
            request.direction = *known_direction;
            request.size = *known_size;
            request.seen_serial = *seen_serial;
        }
        break;
    }
    }
    WpdAgentV2RequestParse accepted;
    accepted.ok = true;
    accepted.request = std::move(request);
    return accepted;
}

} // namespace wpd_agent_v2_detail

// Reads one request. `registered_aliases` is what `hello` returned; an alias is
// accepted only when it is exactly one of them. Never throws: anything that was
// not foreseen becomes AgentFailure.
//
// What this does not decide (the caller does, after a true `ok`): for a press,
// PressAlreadySeen, PressIdTableFull, CameraNotMovable and PressNotAllowed, which
// WpdAgentV2JudgePress (wpd_camera_agent_v2_press_judge.hpp) decides in that
// order; and LiveViewFrameUnavailable, LiveViewFrameTooLarge,
// CompositeFrameUnavailable and CompositeFrameTooLarge.
[[nodiscard]] inline WpdAgentV2RequestParse ParseWpdAgentV2Request(
    std::string_view json, const std::vector<std::string>& registered_aliases) noexcept {
    try {
        return wpd_agent_v2_detail::ParseRequestChecked(json, registered_aliases);
    } catch (...) {
        return wpd_agent_v2_detail::RefuseRequest(WpdAgentV2Rejection::AgentFailure);
    }
}

// ---------------------------------------------------------------------------
// Builders (the writing side of both directions)
// ---------------------------------------------------------------------------

namespace wpd_agent_v2_detail {

inline void RequireBuild(bool allowed) {
    if (!allowed) throw WpdAgentBuildError();
}

[[nodiscard]] inline std::string Number(std::uint32_t value) { return std::to_string(value); }

} // namespace wpd_agent_v2_detail

[[nodiscard]] inline std::string BuildWpdAgentV2Request(const WpdAgentV2Request& request) {
    using namespace wpd_agent_v2_detail;
    RequireBuild(IsWpdAgentRequestId(request.request_id));
    std::string payload;
    switch (request.operation) {
    case WpdAgentV2Operation::Hello:
    case WpdAgentV2Operation::State:
    case WpdAgentV2Operation::CompositeFrame:
        payload = "{}";
        break;
    case WpdAgentV2Operation::Press:
        RequireBuild(IsWpdAgentPressId(request.press_id));
        payload = "{\"press\":" + Quote(WpdAgentV2PressName(request.press)) +
                  ",\"pressId\":" + Quote(request.press_id);
        if (request.press == WpdAgentV2Press::StepPosition) {
            RequireBuild(IsWpdAgentCameraAlias(request.camera_alias));
            RequireBuild(request.seen_serial <= kWpdAgentV2MaxCounter);
            payload += ",\"cameraAlias\":" + Quote(request.camera_alias);
            payload += ",\"direction\":" + Quote(WpdAgentV2DirectionName(request.direction));
            payload += ",\"size\":" + Quote(WpdAgentV2StepSizeName(request.size));
            payload += ",\"seenSerial\":" + Number(request.seen_serial);
        }
        payload += "}";
        break;
    case WpdAgentV2Operation::Frame:
        RequireBuild(IsWpdAgentCameraAlias(request.camera_alias));
        payload = "{\"cameraAlias\":" + Quote(request.camera_alias) + "}";
        break;
    }
    RequireBuild(!payload.empty());
    std::string output;
    output += "{\"schemaVersion\":" + Quote(kWpdAgentV2SchemaVersion);
    output += ",\"simulation\":false,\"marker\":" + Quote(kWpdAgentMarker);
    output += ",\"requestId\":" + Quote(request.request_id);
    output += ",\"operation\":" + Quote(WpdAgentV2OperationName(request.operation));
    output += ",\"payload\":" + payload + "}";
    RequireBuild(output.size() <= kWpdAgentMaxRequestBytes);
    return output;
}

// A refusal. Always succeeds: an id that has the wrong shape becomes "rejected",
// and the sentence is the fixed one for the code.
[[nodiscard]] inline std::string BuildWpdAgentV2Rejection(
    WpdAgentV2Rejection rejection, std::string_view request_id) {
    using namespace wpd_agent_v2_detail;
    const std::string_view safe_id =
        IsWpdAgentRequestId(request_id) ? request_id : kWpdAgentRejectedRequestId;
    std::string output = ResponsePrefix(safe_id, false, WpdAgentV2RejectionCode(rejection));
    output += "{\"detail\":" + Quote(WpdAgentV2RejectionDetail(rejection)) + "}}";
    return output;
}

struct WpdAgentV2PressStatus {
    WpdAgentV2Press press{WpdAgentV2Press::StartLive};
    bool allowed{false};
    // Non-empty exactly when allowed is false.
    std::string reason;
};

struct WpdAgentV2CompositeRow {
    std::string kind;
    std::string text;
};

struct WpdAgentV2Composite {
    WpdAgentV2CompositeStatus status{WpdAgentV2CompositeStatus::Unavailable};
    // Always true: there is no way to take the "unconfirmed" mark off in v2.
    bool unconfirmed{true};
    // 0 exactly when status is Unavailable.
    std::uint32_t frame_number{0};
    // 1 to 16 rows. The first is the "unconfirmed" row. No kind twice.
    std::vector<WpdAgentV2CompositeRow> rows;
};

struct WpdAgentV2Placement {
    WpdAgentV2PlacementSource source{WpdAgentV2PlacementSource::None};
    // 0 while the source is None.
    std::uint32_t serial{0};
};

struct WpdAgentV2LevelEntry {
    std::string alias;
    // The Agent's own words for where the camera is ("the camera on the left"),
    // never empty and never naming an alias. Not part of `text`.
    std::string position;
    WpdAgentV2LevelMark mark{WpdAgentV2LevelMark::None};
    std::string text;
};

// A camera that may be moved: its alias (what the client sends) and the position
// word that the screen shows ("the video on the right"), made by the Agent from
// the condition. It is carried by `state`, not by `hello`, because it changes
// with the condition.
struct WpdAgentV2StepCamera {
    std::string alias;
    std::string text;
};

struct WpdAgentV2StatePayload {
    // Reuses the v1 camera entry (alias, state, frame count and age, failure text).
    std::vector<WpdAgentCameraStatus> cameras;
    std::vector<WpdAgentV2PressStatus> presses;
    WpdAgentV2Composite composite;
    WpdAgentV2Placement placement;
    std::vector<WpdAgentV2LevelEntry> level;
    // The cameras that may be moved with the words for them: the cameras of
    // `hello` without the first, in the same order.
    std::vector<WpdAgentV2StepCamera> step_cameras;
};

struct WpdAgentV2StepSizeText {
    WpdAgentV2StepSize size{WpdAgentV2StepSize::Fine};
    // The amount of the step as a sentence, never empty. The client sends no amount.
    std::string text;
};

// `hello` holds only what does not change while the Agent runs.
struct WpdAgentV2HelloPayload {
    std::uint32_t stage{kWpdAgentV2Stage};
    std::vector<std::string> cameras;
    // The aliases of the cameras that may be moved: `cameras` without its first
    // (reference) alias, in the same order.
    std::vector<std::string> movable_cameras;
    std::vector<WpdAgentV2StepSizeText> sizes;
};

// The payload of an accepted press: the request's payload, unchanged. The step
// fields are meaningful when press is StepPosition.
struct WpdAgentV2PressPayload {
    WpdAgentV2Press press{WpdAgentV2Press::StartLive};
    std::string press_id;
    std::string camera_alias;
    WpdAgentV2Direction direction{WpdAgentV2Direction::Left};
    WpdAgentV2StepSize size{WpdAgentV2StepSize::Fine};
    std::uint32_t seen_serial{0};
};

struct WpdAgentV2CompositeFramePayload {
    std::uint32_t frame_number{0};
    // The serial of the placement that this picture was drawn from.
    std::uint32_t placement_serial{0};
    std::uint32_t width{0};
    std::uint32_t height{0};
    std::vector<std::uint8_t> jpeg;
    std::uint32_t seam_column{0}; // Sent with the composite picture in v3 only.
};

// The hello of an Agent, made from what is fixed while the Agent runs: the
// registered aliases (the first is the reference camera) and the sentences for
// the sizes of a step. It takes no condition, so what a later condition says
// cannot change it.
[[nodiscard]] inline WpdAgentV2HelloPayload MakeWpdAgentV2Hello(
    const std::vector<std::string>& registered_aliases,
    const std::vector<WpdAgentV2StepSizeText>& sizes) {
    WpdAgentV2HelloPayload hello;
    hello.cameras = registered_aliases;
    if (!registered_aliases.empty()) {
        hello.movable_cameras.assign(registered_aliases.begin() + 1, registered_aliases.end());
    }
    hello.sizes = sizes;
    return hello;
}

[[nodiscard]] inline const char* CheckWpdAgentV2Hello(const WpdAgentV2HelloPayload& hello) {
    if (hello.stage != kWpdAgentV2Stage) return "the stage is not the supported stage";
    if (!IsValidWpdAgentAliasList(hello.cameras)) return "the camera alias list is not allowed";
    if (hello.movable_cameras.size() + 1U != hello.cameras.size()) {
        return "the movable cameras are not the cameras without the first one";
    }
    for (std::size_t index = 0; index < hello.movable_cameras.size(); ++index) {
        if (hello.movable_cameras[index] != hello.cameras[index + 1U]) {
            return "the movable cameras are not the cameras without the first one";
        }
    }
    if (hello.sizes.size() != kWpdAgentV2StepSizes.size()) {
        return "the size table is not the fixed table";
    }
    for (std::size_t index = 0; index < hello.sizes.size(); ++index) {
        if (hello.sizes[index].size != kWpdAgentV2StepSizes[index]) {
            return "the size table is not the fixed table";
        }
        if (!IsWpdAgentV2NonEmptyText(hello.sizes[index].text)) {
            return "an amount text is not allowed";
        }
    }
    return nullptr;
}

// The internal rules of a state payload. Returns nullptr when it is consistent,
// otherwise a fixed sentence naming the rule. `registered_aliases`, when given,
// is the list `hello` returned: the cameras and the level entries must be
// exactly that list in that order.
[[nodiscard]] inline const char* CheckWpdAgentV2State(
    const WpdAgentV2StatePayload& state, const std::vector<std::string>* registered_aliases) {
    if (state.cameras.empty() || state.cameras.size() > kWpdAgentMaxCameras) {
        return "the camera list size is outside the allowed range";
    }
    std::unordered_set<std::string> seen;
    for (const auto& camera : state.cameras) {
        if (!IsWpdAgentCameraAlias(camera.alias)) return "a camera alias has the wrong shape";
        if (!seen.insert(camera.alias).second) return "a camera alias is listed twice";
        if (camera.frame_count > kWpdAgentV2MaxCounter) return "a frame count is out of range";
        if (camera.frame_age_ms.has_value() != (camera.frame_count > 0)) {
            return "the frame age and the frame count disagree";
        }
        if (camera.frame_age_ms.has_value() && *camera.frame_age_ms > kWpdAgentV2MaxCounter) {
            return "a frame age is out of range";
        }
        const bool failed = camera.state == WpdAgentCameraState::Failed;
        if (failed != !camera.failure_text.empty()) {
            return "the failure text and the camera state disagree";
        }
        if (!camera.failure_text.empty() && !IsValidWpdAgentText(camera.failure_text)) {
            return "a failure text is not allowed";
        }
    }
    if (registered_aliases != nullptr) {
        if (state.cameras.size() != registered_aliases->size()) {
            return "the cameras differ from the registered aliases";
        }
        for (std::size_t index = 0; index < state.cameras.size(); ++index) {
            if (state.cameras[index].alias != (*registered_aliases)[index]) {
                return "the cameras differ from the registered aliases";
            }
        }
    }

    if (state.presses.size() != kWpdAgentV2Presses.size()) {
        return "the press table is not the fixed table";
    }
    for (std::size_t index = 0; index < state.presses.size(); ++index) {
        const auto& press = state.presses[index];
        if (press.press != kWpdAgentV2Presses[index]) return "the press table is not the fixed table";
        if (press.allowed != press.reason.empty()) {
            return "the reason and the allowed flag disagree";
        }
        if (!IsWpdAgentV2DisplayText(press.reason, true)) {
            return "a reason is not allowed";
        }
    }

    const WpdAgentV2Composite& composite = state.composite;
    if (!composite.unconfirmed) return "the composite is not marked unconfirmed";
    if (composite.frame_number > kWpdAgentV2MaxCounter) return "a composite frame number is out of range";
    if ((composite.frame_number == 0U) !=
        (composite.status == WpdAgentV2CompositeStatus::Unavailable)) {
        return "the composite frame number and the composite status disagree";
    }
    if (composite.rows.empty() || composite.rows.size() > kWpdAgentV2MaxCompositeRows) {
        return "the number of composite rows is outside the allowed range";
    }
    if (composite.rows.front().kind != "unconfirmed") {
        return "the first composite row is not the unconfirmed row";
    }
    std::unordered_set<std::string> kinds;
    for (const auto& row : composite.rows) {
        if (!IsWpdAgentV2RowKind(row.kind)) return "a composite row kind has the wrong shape";
        if (!kinds.insert(row.kind).second) return "a composite row kind is listed twice";
        if (!IsWpdAgentV2NonEmptyText(row.text)) return "a composite row text is not allowed";
    }

    if (state.placement.serial > kWpdAgentV2MaxCounter) return "a placement serial is out of range";
    if (state.placement.source == WpdAgentV2PlacementSource::None && state.placement.serial != 0U) {
        return "the placement serial is not 0 while the source is none";
    }

    if (state.level.size() != state.cameras.size()) {
        return "the level entries differ from the cameras";
    }
    for (std::size_t index = 0; index < state.level.size(); ++index) {
        if (state.level[index].alias != state.cameras[index].alias) {
            return "the level entries differ from the cameras";
        }
        if (!IsWpdAgentV2NonEmptyText(state.level[index].position)) {
            return "a level position is not allowed";
        }
        if (!IsWpdAgentV2NonEmptyText(state.level[index].text)) {
            return "a level text is not allowed";
        }
    }

    if (state.step_cameras.size() + 1U != state.cameras.size()) {
        return "the movable cameras are not the cameras without the first one";
    }
    for (std::size_t index = 0; index < state.step_cameras.size(); ++index) {
        if (state.step_cameras[index].alias != state.cameras[index + 1U].alias) {
            return "the movable cameras are not the cameras without the first one";
        }
        if (!IsWpdAgentV2NonEmptyText(state.step_cameras[index].text)) {
            return "a camera position word is not allowed";
        }
    }
    return nullptr;
}

[[nodiscard]] inline std::string BuildWpdAgentV2HelloResponse(
    std::string_view request_id, const WpdAgentV2HelloPayload& hello) {
    using namespace wpd_agent_v2_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(CheckWpdAgentV2Hello(hello) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV2ResultHello);
    output += "{\"stage\":" + Number(hello.stage) + ",\"cameras\":[";
    for (std::size_t index = 0; index < hello.cameras.size(); ++index) {
        if (index != 0) output += ',';
        output += Quote(hello.cameras[index]);
    }
    output += "],\"presses\":[";
    for (std::size_t index = 0; index < kWpdAgentV2Presses.size(); ++index) {
        if (index != 0) output += ',';
        output += Quote(WpdAgentV2PressName(kWpdAgentV2Presses[index]));
    }
    output += "],\"stepPosition\":{\"cameras\":[";
    for (std::size_t index = 0; index < hello.movable_cameras.size(); ++index) {
        if (index != 0) output += ',';
        output += Quote(hello.movable_cameras[index]);
    }
    output += "],\"directions\":[";
    for (std::size_t index = 0; index < kWpdAgentV2Directions.size(); ++index) {
        if (index != 0) output += ',';
        output += Quote(WpdAgentV2DirectionName(kWpdAgentV2Directions[index]));
    }
    output += "],\"sizes\":[";
    for (std::size_t index = 0; index < hello.sizes.size(); ++index) {
        if (index != 0) output += ',';
        output += "{\"size\":" + Quote(WpdAgentV2StepSizeName(hello.sizes[index].size));
        output += ",\"text\":" + Quote(hello.sizes[index].text) + "}";
    }
    output += "]}}}";
    return output;
}

[[nodiscard]] inline std::string BuildWpdAgentV2StateResponse(
    std::string_view request_id, const WpdAgentV2StatePayload& state,
    const std::vector<std::string>& registered_aliases) {
    using namespace wpd_agent_v2_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(IsValidWpdAgentAliasList(registered_aliases));
    RequireBuild(CheckWpdAgentV2State(state, &registered_aliases) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV2ResultState);
    output += "{\"cameras\":[";
    for (std::size_t index = 0; index < state.cameras.size(); ++index) {
        const auto& camera = state.cameras[index];
        if (index != 0) output += ',';
        output += "{\"alias\":" + Quote(camera.alias);
        output += ",\"state\":" + Quote(WpdAgentCameraStateName(camera.state));
        output += ",\"frameCount\":" + Number(camera.frame_count);
        output += ",\"frameAgeMs\":" + (camera.frame_age_ms.has_value()
                                            ? Number(*camera.frame_age_ms)
                                            : std::string("null"));
        output += ",\"failureText\":" + Quote(camera.failure_text) + "}";
    }
    output += "],\"presses\":[";
    for (std::size_t index = 0; index < state.presses.size(); ++index) {
        const auto& press = state.presses[index];
        if (index != 0) output += ',';
        output += "{\"press\":" + Quote(WpdAgentV2PressName(press.press));
        output += press.allowed ? ",\"allowed\":true" : ",\"allowed\":false";
        output += ",\"reason\":" + Quote(press.reason) + "}";
    }
    output += "],\"composite\":{\"status\":" +
              Quote(WpdAgentV2CompositeStatusName(state.composite.status));
    output += ",\"unconfirmed\":true";
    output += ",\"frameNumber\":" + Number(state.composite.frame_number);
    output += ",\"rows\":[";
    for (std::size_t index = 0; index < state.composite.rows.size(); ++index) {
        const auto& row = state.composite.rows[index];
        if (index != 0) output += ',';
        output += "{\"kind\":" + Quote(row.kind) + ",\"text\":" + Quote(row.text) + "}";
    }
    output += "]},\"placement\":{\"source\":" +
              Quote(WpdAgentV2PlacementSourceName(state.placement.source));
    output += ",\"serial\":" + Number(state.placement.serial) + "},\"level\":[";
    for (std::size_t index = 0; index < state.level.size(); ++index) {
        const auto& entry = state.level[index];
        if (index != 0) output += ',';
        output += "{\"alias\":" + Quote(entry.alias);
        output += ",\"position\":" + Quote(entry.position);
        output += ",\"mark\":" + Quote(WpdAgentV2LevelMarkName(entry.mark));
        output += ",\"text\":" + Quote(entry.text) + "}";
    }
    output += "],\"stepPosition\":{\"cameras\":[";
    for (std::size_t index = 0; index < state.step_cameras.size(); ++index) {
        const auto& camera = state.step_cameras[index];
        if (index != 0) output += ',';
        output += "{\"alias\":" + Quote(camera.alias) + ",\"text\":" + Quote(camera.text) + "}";
    }
    output += "]}}}";
    return output;
}

// The answer to an accepted press: the request's fields, unchanged.
[[nodiscard]] inline std::string BuildWpdAgentV2PressResponse(
    std::string_view request_id, const WpdAgentV2PressPayload& press) {
    using namespace wpd_agent_v2_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(IsWpdAgentPressId(press.press_id));
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV2ResultPress);
    output += "{\"press\":" + Quote(WpdAgentV2PressName(press.press)) +
              ",\"pressId\":" + Quote(press.press_id);
    if (press.press == WpdAgentV2Press::StepPosition) {
        RequireBuild(IsWpdAgentCameraAlias(press.camera_alias));
        RequireBuild(press.seen_serial <= kWpdAgentV2MaxCounter);
        output += ",\"cameraAlias\":" + Quote(press.camera_alias);
        output += ",\"direction\":" + Quote(WpdAgentV2DirectionName(press.direction));
        output += ",\"size\":" + Quote(WpdAgentV2StepSizeName(press.size));
        output += ",\"seenSerial\":" + Number(press.seen_serial);
    }
    output += "}}";
    return output;
}

// `jpeg` must already be a decoded-and-accepted frame: SOI first, EOI last, at
// most 262,144 bytes. A larger frame is answered with LiveViewFrameTooLarge by
// the caller; it is never truncated.
[[nodiscard]] inline std::string BuildWpdAgentV2FrameResponse(
    std::string_view request_id, std::string_view camera_alias, std::uint32_t frame_number,
    std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> jpeg) {
    using namespace wpd_agent_v2_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(IsWpdAgentCameraAlias(camera_alias));
    RequireBuild(frame_number >= 1U && frame_number <= kWpdAgentV2MaxCounter);
    RequireBuild(width >= 1U && width <= kWpdAgentMaxFrameDimension);
    RequireBuild(height >= 1U && height <= kWpdAgentMaxFrameDimension);
    RequireBuild(jpeg.size() >= 4U && jpeg.size() <= kWpdAgentMaxFrameBytes);
    RequireBuild(jpeg[0] == 0xFFU && jpeg[1] == 0xD8U);
    RequireBuild(jpeg[jpeg.size() - 2U] == 0xFFU && jpeg[jpeg.size() - 1U] == 0xD9U);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV2ResultFrame);
    output += "{\"cameraAlias\":" + Quote(camera_alias);
    output += ",\"frameNumber\":" + Number(frame_number);
    output += ",\"width\":" + Number(width);
    output += ",\"height\":" + Number(height);
    output += ",\"frameBytes\":" + std::to_string(jpeg.size());
    output += ",\"frameBase64\":" + Quote(EncodeWpdAgentBase64(jpeg)) + "}}";
    return output;
}

// The picture of the composite. The same JPEG rules as a frame; the limit is the
// composite's own (262,144 bytes, 1,024 pixels on a side). A larger picture is
// answered with CompositeFrameTooLarge by the caller; it is never truncated.
[[nodiscard]] inline std::string BuildWpdAgentV2CompositeFrameResponse(
    std::string_view request_id, std::uint32_t frame_number, std::uint32_t placement_serial,
    std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> jpeg) {
    using namespace wpd_agent_v2_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(frame_number >= 1U && frame_number <= kWpdAgentV2MaxCounter);
    RequireBuild(placement_serial <= kWpdAgentV2MaxCounter);
    RequireBuild(width >= 1U && width <= kWpdAgentV2MaxCompositeFrameDimension);
    RequireBuild(height >= 1U && height <= kWpdAgentV2MaxCompositeFrameDimension);
    RequireBuild(jpeg.size() >= 4U && jpeg.size() <= kWpdAgentV2MaxCompositeFrameBytes);
    RequireBuild(jpeg[0] == 0xFFU && jpeg[1] == 0xD8U);
    RequireBuild(jpeg[jpeg.size() - 2U] == 0xFFU && jpeg[jpeg.size() - 1U] == 0xD9U);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV2ResultCompositeFrame);
    output += "{\"frameNumber\":" + Number(frame_number);
    output += ",\"placementSerial\":" + Number(placement_serial);
    output += ",\"width\":" + Number(width);
    output += ",\"height\":" + Number(height);
    output += ",\"frameBytes\":" + std::to_string(jpeg.size());
    output += ",\"frameBase64\":" + Quote(EncodeWpdAgentBase64(jpeg)) + "}}";
    return output;
}

} // namespace a0::phase0::experimental
