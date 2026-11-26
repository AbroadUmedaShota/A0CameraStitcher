#pragma once

// Codec for the WPD dual Camera Agent protocol `a0.camera-agent.wpd-dual.v1`
// (Issue #351, stage 1). The wire format, limits, evaluation order and fixtures
// are specified in docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V1.md and
// tests/fixtures/wpd-camera-agent-v1/.
//
// This header only reads and writes bytes. It does not open a camera, a pipe or
// a process, and it does not know the state of a session: whether a press is
// allowed and whether a frame exists are decided by the caller, which then asks
// this header to word the answer.
//
// Rules held here (the request side is the Agent's trust boundary):
//   - A request is at most 65,536 bytes. A larger one is refused without being
//     parsed. Exactly 65,536 bytes is accepted.
//   - The JSON must be strict: no comments, no trailing commas, no duplicate
//     keys, nothing but whitespace after the value, at most 32 levels deep.
//   - Unknown operations, unknown fields and missing fields are refused. An
//     alias is accepted only when it is byte-for-byte one of the registered
//     aliases. A press id is 32 lowercase hex characters and is never reused.
//   - A refusal carries a fixed sentence per result code. It never echoes
//     anything taken from the request.
//   - Text that goes out (failure and reason sentences) must be valid UTF-8, at
//     most 512 bytes, free of control characters, and free of anything that
//     looks like a path or a device identifier. A value that fails these rules
//     is not sent: the builders throw instead.
//   - The response reader is strict in the same way: any field that the
//     document does not name is a violation, not something to skip.

#include "a0/common/protocol_json.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace a0::phase0::experimental {

inline constexpr std::string_view kWpdAgentSchemaVersion = "a0.camera-agent.wpd-dual.v1";
// Provisional name; changing it means changing the fixtures in the same commit.
inline constexpr std::string_view kWpdAgentMarker = "WpdDual";
inline constexpr std::string_view kWpdAgentRejectedRequestId = "rejected";

inline constexpr std::size_t kWpdAgentMaxRequestBytes = 65'536;
inline constexpr std::size_t kWpdAgentMaxResponseBytes = 1'048'576;
inline constexpr std::size_t kWpdAgentMaxFrameBytes = 262'144;
inline constexpr std::uint32_t kWpdAgentMaxFrameDimension = 1024;
inline constexpr int kWpdAgentMaxJsonDepth = 32;
// Provisional values (see the document).
inline constexpr std::size_t kWpdAgentMaxCameras = 8;
inline constexpr std::size_t kWpdAgentMaxTextBytes = 512;
inline constexpr std::size_t kWpdAgentMaxDetailBytes = 256;
inline constexpr std::size_t kWpdAgentPressLedgerCapacity = 1024;
inline constexpr std::uint32_t kWpdAgentStage = 1;

enum class WpdAgentOperation { Hello, State, Press, Frame };
enum class WpdAgentPress { StartLive, StopLive };
enum class WpdAgentCameraState { Stopped, Starting, Live, Stopping, Failed };

// One value per refusal result code. The order of the evaluation is in the
// document; this header only names the codes and their fixed sentences.
enum class WpdAgentRejection {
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
};

inline constexpr std::string_view kWpdAgentResultHello = "AgentHello";
inline constexpr std::string_view kWpdAgentResultState = "AgentState";
inline constexpr std::string_view kWpdAgentResultPress = "PressAccepted";
inline constexpr std::string_view kWpdAgentResultFrame = "LiveFrame";

struct WpdAgentRejectionInfo {
    WpdAgentRejection rejection;
    std::string_view code;
    std::string_view detail;
};

inline constexpr std::array<WpdAgentRejectionInfo, 16> kWpdAgentRejections{{
    {WpdAgentRejection::RequestTooLarge, "RequestTooLarge",
     "the request is larger than the limit"},
    {WpdAgentRejection::MalformedEnvelope, "MalformedEnvelope",
     "the request is not a well-formed protocol JSON object"},
    {WpdAgentRejection::UnexpectedField, "UnexpectedField",
     "the payload has a field that is not part of the operation"},
    {WpdAgentRejection::InvalidFieldType, "InvalidFieldType",
     "a field has a type that is not allowed"},
    {WpdAgentRejection::WpdDualProtocolRequired, "WpdDualProtocolRequired",
     "the request is not the WPD dual v1 protocol for this host"},
    {WpdAgentRejection::InvalidRequestId, "InvalidRequestId",
     "the request id is not a valid request id"},
    {WpdAgentRejection::UnsupportedOperation, "UnsupportedOperation",
     "the operation is not supported"},
    {WpdAgentRejection::UnknownPress, "UnknownPress",
     "the press is not in the press table"},
    {WpdAgentRejection::InvalidPressId, "InvalidPressId",
     "the press id is not a valid press id"},
    {WpdAgentRejection::UnknownCameraAlias, "UnknownCameraAlias",
     "the camera alias is not a registered alias"},
    {WpdAgentRejection::PressAlreadySeen, "PressAlreadySeen",
     "this press id was already used"},
    {WpdAgentRejection::PressIdTableFull, "PressIdTableFull",
     "the press id table is full"},
    {WpdAgentRejection::PressNotAllowed, "PressNotAllowed",
     "the press is not allowed in the current state"},
    {WpdAgentRejection::LiveViewFrameUnavailable, "LiveViewFrameUnavailable",
     "no decoded frame is available for this camera"},
    {WpdAgentRejection::LiveViewFrameTooLarge, "LiveViewFrameTooLarge",
     "the decoded frame is larger than the limit"},
    {WpdAgentRejection::AgentFailure, "AgentFailure",
     "the agent could not handle the request"},
}};

[[nodiscard]] inline const WpdAgentRejectionInfo& WpdAgentRejectionInfoOf(
    WpdAgentRejection rejection) noexcept {
    for (const auto& entry : kWpdAgentRejections) {
        if (entry.rejection == rejection) return entry;
    }
    return kWpdAgentRejections.back();
}

[[nodiscard]] inline std::string_view WpdAgentRejectionCode(
    WpdAgentRejection rejection) noexcept {
    return WpdAgentRejectionInfoOf(rejection).code;
}

[[nodiscard]] inline std::string_view WpdAgentRejectionDetail(
    WpdAgentRejection rejection) noexcept {
    return WpdAgentRejectionInfoOf(rejection).detail;
}

[[nodiscard]] inline std::optional<WpdAgentRejection> WpdAgentRejectionFromCode(
    std::string_view code) noexcept {
    for (const auto& entry : kWpdAgentRejections) {
        if (entry.code == code) return entry.rejection;
    }
    return std::nullopt;
}

[[nodiscard]] constexpr std::string_view WpdAgentOperationName(
    WpdAgentOperation operation) noexcept {
    switch (operation) {
    case WpdAgentOperation::Hello: return "hello";
    case WpdAgentOperation::State: return "state";
    case WpdAgentOperation::Press: return "press";
    case WpdAgentOperation::Frame: return "frame";
    }
    return {};
}

[[nodiscard]] inline std::optional<WpdAgentOperation> WpdAgentOperationFromName(
    std::string_view name) noexcept {
    if (name == "hello") return WpdAgentOperation::Hello;
    if (name == "state") return WpdAgentOperation::State;
    if (name == "press") return WpdAgentOperation::Press;
    if (name == "frame") return WpdAgentOperation::Frame;
    return std::nullopt;
}

[[nodiscard]] constexpr std::string_view WpdAgentPressName(WpdAgentPress press) noexcept {
    switch (press) {
    case WpdAgentPress::StartLive: return "StartLive";
    case WpdAgentPress::StopLive: return "StopLive";
    }
    return {};
}

[[nodiscard]] inline std::optional<WpdAgentPress> WpdAgentPressFromName(
    std::string_view name) noexcept {
    if (name == "StartLive") return WpdAgentPress::StartLive;
    if (name == "StopLive") return WpdAgentPress::StopLive;
    return std::nullopt;
}

[[nodiscard]] constexpr std::string_view WpdAgentCameraStateName(
    WpdAgentCameraState state) noexcept {
    switch (state) {
    case WpdAgentCameraState::Stopped: return "stopped";
    case WpdAgentCameraState::Starting: return "starting";
    case WpdAgentCameraState::Live: return "live";
    case WpdAgentCameraState::Stopping: return "stopping";
    case WpdAgentCameraState::Failed: return "failed";
    }
    return {};
}

[[nodiscard]] inline std::optional<WpdAgentCameraState> WpdAgentCameraStateFromName(
    std::string_view name) noexcept {
    if (name == "stopped") return WpdAgentCameraState::Stopped;
    if (name == "starting") return WpdAgentCameraState::Starting;
    if (name == "live") return WpdAgentCameraState::Live;
    if (name == "stopping") return WpdAgentCameraState::Stopping;
    if (name == "failed") return WpdAgentCameraState::Failed;
    return std::nullopt;
}

[[nodiscard]] constexpr std::string_view WpdAgentSuccessCode(
    WpdAgentOperation operation) noexcept {
    switch (operation) {
    case WpdAgentOperation::Hello: return kWpdAgentResultHello;
    case WpdAgentOperation::State: return kWpdAgentResultState;
    case WpdAgentOperation::Press: return kWpdAgentResultPress;
    case WpdAgentOperation::Frame: return kWpdAgentResultFrame;
    }
    return {};
}

// ---------------------------------------------------------------------------
// Value shapes
// ---------------------------------------------------------------------------

// 1 to 128 characters of [A-Za-z0-9._-].
[[nodiscard]] inline bool IsWpdAgentRequestId(std::string_view value) noexcept {
    if (value.empty() || value.size() > 128) return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
    });
}

// 32 lowercase hex characters, not all zero. Upper case is refused on purpose:
// two spellings of one id would let a second use of an id pass as a new one.
[[nodiscard]] inline bool IsWpdAgentPressId(std::string_view value) noexcept {
    if (value.size() != 32) return false;
    bool any_non_zero = false;
    for (const char c : value) {
        const bool digit = c >= '0' && c <= '9';
        const bool lower = c >= 'a' && c <= 'f';
        if (!digit && !lower) return false;
        if (c != '0') any_non_zero = true;
    }
    return any_non_zero;
}

// "CAM-" and one upper case ASCII letter.
[[nodiscard]] inline bool IsWpdAgentCameraAlias(std::string_view value) noexcept {
    return value.size() == 5 && value.substr(0, 4) == "CAM-" && value[4] >= 'A' &&
           value[4] <= 'Z';
}

// 1 to 8 aliases of the right shape, no duplicates.
[[nodiscard]] inline bool IsValidWpdAgentAliasList(
    const std::vector<std::string>& aliases) {
    if (aliases.empty() || aliases.size() > kWpdAgentMaxCameras) return false;
    std::unordered_set<std::string> seen;
    for (const auto& alias : aliases) {
        if (!IsWpdAgentCameraAlias(alias)) return false;
        if (!seen.insert(alias).second) return false;
    }
    return true;
}

namespace wpd_agent_detail {

using ::a0::common::protocol_json::JsonKind;
using ::a0::common::protocol_json::JsonValue;

[[nodiscard]] inline bool IsHexDigit(char c) noexcept {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

[[nodiscard]] inline bool IsDigit(char c) noexcept { return c >= '0' && c <= '9'; }

[[nodiscard]] inline bool IsAsciiLetter(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

// Strict UTF-8: no overlong forms, no surrogates, nothing above U+10FFFF.
[[nodiscard]] inline bool IsValidUtf8(std::string_view text) noexcept {
    std::size_t index = 0;
    const std::size_t size = text.size();
    while (index < size) {
        const unsigned char lead = static_cast<unsigned char>(text[index]);
        if (lead < 0x80U) {
            ++index;
            continue;
        }
        std::size_t length = 0;
        std::uint32_t code_point = 0;
        std::uint32_t minimum = 0;
        if ((lead & 0xE0U) == 0xC0U) {
            length = 2;
            code_point = lead & 0x1FU;
            minimum = 0x80U;
        } else if ((lead & 0xF0U) == 0xE0U) {
            length = 3;
            code_point = lead & 0x0FU;
            minimum = 0x800U;
        } else if ((lead & 0xF8U) == 0xF0U) {
            length = 4;
            code_point = lead & 0x07U;
            minimum = 0x10000U;
        } else {
            return false;
        }
        if (index + length > size) return false;
        for (std::size_t offset = 1; offset < length; ++offset) {
            const unsigned char next = static_cast<unsigned char>(text[index + offset]);
            if ((next & 0xC0U) != 0x80U) return false;
            code_point = (code_point << 6U) | (next & 0x3FU);
        }
        if (code_point < minimum || code_point > 0x10FFFFU ||
            (code_point >= 0xD800U && code_point <= 0xDFFFU)) {
            return false;
        }
        index += length;
    }
    return true;
}

[[nodiscard]] inline int JsonDepth(const JsonValue& value) {
    int deepest_child = 0;
    for (const auto& entry : value.object) {
        deepest_child = std::max(deepest_child, JsonDepth(entry.second));
    }
    for (const auto& element : value.array) {
        deepest_child = std::max(deepest_child, JsonDepth(element));
    }
    if (value.kind == JsonKind::object || value.kind == JsonKind::array) {
        return 1 + deepest_child;
    }
    return 0;
}

struct JsonReadFailure {};

// The shared parser reports through a policy. Which parser rule failed is not
// told to the caller, because the answer to the sender does not depend on it.
struct ReadPolicy {
    [[noreturn]] static void Fail(std::string, std::string) { throw JsonReadFailure{}; }
};

template <std::size_t MaximumBytes>
using Parser = ::a0::common::protocol_json::BasicJsonParser<ReadPolicy, MaximumBytes>;

[[nodiscard]] inline const JsonValue* Member(
    const JsonValue& object, std::string_view name, JsonKind kind) {
    if (object.kind != JsonKind::object) return nullptr;
    const auto found = object.object.find(std::string(name));
    if (found == object.object.end() || found->second.kind != kind) return nullptr;
    return &found->second;
}

[[nodiscard]] inline bool HasExactKeys(
    const JsonValue& object, std::initializer_list<std::string_view> names) {
    if (object.kind != JsonKind::object || object.object.size() != names.size()) {
        return false;
    }
    for (const std::string_view name : names) {
        if (!object.object.contains(std::string(name))) return false;
    }
    return true;
}

// A whole number lexeme only: digits, no sign, no fraction, no exponent, no
// leading zero, at most 2,147,483,647.
[[nodiscard]] inline std::optional<std::uint32_t> ReadCount(
    const JsonValue& value, std::uint32_t minimum, std::uint32_t maximum) {
    if (value.kind != JsonKind::number) return std::nullopt;
    const std::string& text = value.string;
    if (text.empty() || text.size() > 10) return std::nullopt;
    if (text.size() > 1 && text[0] == '0') return std::nullopt;
    std::uint64_t number = 0;
    for (const char c : text) {
        if (!IsDigit(c)) return std::nullopt;
        number = number * 10U + static_cast<std::uint64_t>(c - '0');
    }
    if (number > 2'147'483'647ULL || number < minimum || number > maximum) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(number);
}

[[nodiscard]] inline std::string Quote(std::string_view value) {
    return "\"" + ::a0::common::protocol_json::JsonEscape(value) + "\"";
}

[[nodiscard]] inline std::string SafeRequestIdOf(const JsonValue& root) {
    const JsonValue* id = Member(root, "requestId", JsonKind::string);
    if (id != nullptr && IsWpdAgentRequestId(id->string)) return id->string;
    return std::string(kWpdAgentRejectedRequestId);
}

[[nodiscard]] inline std::string ResponsePrefix(
    std::string_view request_id, bool success, std::string_view result_code) {
    std::string output;
    output += "{\"schemaVersion\":";
    output += Quote(kWpdAgentSchemaVersion);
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

} // namespace wpd_agent_detail

// ---------------------------------------------------------------------------
// Text that is allowed to leave the Agent
// ---------------------------------------------------------------------------

// True when the text looks like a path, a device identifier, an identifier made
// from a serial number, a PC or user name marker, a date or a time. The check
// is deliberately broad: a sentence for the operator never needs any of these.
[[nodiscard]] inline bool WpdAgentTextDisclosesPathOrIdentifier(std::string_view text) {
    using namespace wpd_agent_detail;
    if (text.find('\\') != std::string_view::npos) return true;
    // Two slashes in a row: a network path written with slashes. A sentence for the operator never needs them.
    if (text.find("//") != std::string_view::npos) return true;

    std::string lower(text);
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    for (const std::string_view needle :
         {std::string_view("usb#"), std::string_view("vid_"), std::string_view("/users/"),
          std::string_view("/home/"), std::string_view("serial"),
          std::string_view("desktop-")}) {
        if (lower.find(needle) != std::string::npos) return true;
    }

    const std::size_t size = lower.size();
    std::size_t hex_run = 0;
    for (std::size_t index = 0; index < size; ++index) {
        hex_run = IsHexDigit(lower[index]) ? hex_run + 1 : 0;
        if (hex_run >= 32) return true;
    }
    for (std::size_t index = 0; index < size; ++index) {
        // Drive letter followed by a slash (a backslash is refused above).
        if (index + 2 < size && IsAsciiLetter(lower[index]) && lower[index + 1] == ':' &&
            lower[index + 2] == '/') {
            return true;
        }
        // yyyy-mm-dd and yyyy/mm/dd
        if (index + 10 <= size) {
            const bool shape =
                IsDigit(lower[index]) && IsDigit(lower[index + 1]) &&
                IsDigit(lower[index + 2]) && IsDigit(lower[index + 3]) &&
                (lower[index + 4] == '-' || lower[index + 4] == '/') &&
                IsDigit(lower[index + 5]) && IsDigit(lower[index + 6]) &&
                lower[index + 7] == lower[index + 4] && IsDigit(lower[index + 8]) &&
                IsDigit(lower[index + 9]);
            if (shape) return true;
        }
        // hh:mm
        if (index + 5 <= size && IsDigit(lower[index]) && IsDigit(lower[index + 1]) &&
            lower[index + 2] == ':' && IsDigit(lower[index + 3]) &&
            IsDigit(lower[index + 4])) {
            return true;
        }
        // Four digits followed by the year character (U+5E74).
        if (index + 7 <= size && IsDigit(lower[index]) && IsDigit(lower[index + 1]) &&
            IsDigit(lower[index + 2]) && IsDigit(lower[index + 3]) &&
            static_cast<unsigned char>(lower[index + 4]) == 0xE5U &&
            static_cast<unsigned char>(lower[index + 5]) == 0xB9U &&
            static_cast<unsigned char>(lower[index + 6]) == 0xB4U) {
            return true;
        }
        // 8-4-4-4-12 hex groups (a GUID with dashes).
        if (index + 36 <= size) {
            bool guid = true;
            for (std::size_t offset = 0; offset < 36 && guid; ++offset) {
                const bool dash = offset == 8 || offset == 13 || offset == 18 || offset == 23;
                guid = dash ? lower[index + offset] == '-' : IsHexDigit(lower[index + offset]);
            }
            if (guid) return true;
        }
    }
    return false;
}

// A sentence for the operator: valid UTF-8, within `max_bytes`, no control
// characters (U+0000 to U+001F, U+007F), and nothing from the check above.
[[nodiscard]] inline bool IsValidWpdAgentText(
    std::string_view text, std::size_t max_bytes = kWpdAgentMaxTextBytes) {
    if (text.size() > max_bytes) return false;
    for (const char c : text) {
        const unsigned char byte = static_cast<unsigned char>(c);
        if (byte < 0x20U || byte == 0x7FU) return false;
    }
    return wpd_agent_detail::IsValidUtf8(text) &&
           !WpdAgentTextDisclosesPathOrIdentifier(text);
}

// ---------------------------------------------------------------------------
// Base64 (standard alphabet, padded, no line breaks)
// ---------------------------------------------------------------------------

[[nodiscard]] inline std::string EncodeWpdAgentBase64(std::span<const std::uint8_t> bytes) {
    static constexpr std::string_view alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string encoded;
    encoded.reserve(((bytes.size() + 2U) / 3U) * 4U);
    std::size_t index = 0;
    while (index + 3U <= bytes.size()) {
        const std::uint32_t triple = (static_cast<std::uint32_t>(bytes[index]) << 16U) |
            (static_cast<std::uint32_t>(bytes[index + 1U]) << 8U) |
            static_cast<std::uint32_t>(bytes[index + 2U]);
        encoded.push_back(alphabet[(triple >> 18U) & 0x3FU]);
        encoded.push_back(alphabet[(triple >> 12U) & 0x3FU]);
        encoded.push_back(alphabet[(triple >> 6U) & 0x3FU]);
        encoded.push_back(alphabet[triple & 0x3FU]);
        index += 3U;
    }
    const std::size_t remaining = bytes.size() - index;
    if (remaining == 1U) {
        const std::uint32_t triple = static_cast<std::uint32_t>(bytes[index]) << 16U;
        encoded.push_back(alphabet[(triple >> 18U) & 0x3FU]);
        encoded.push_back(alphabet[(triple >> 12U) & 0x3FU]);
        encoded.append("==");
    } else if (remaining == 2U) {
        const std::uint32_t triple = (static_cast<std::uint32_t>(bytes[index]) << 16U) |
            (static_cast<std::uint32_t>(bytes[index + 1U]) << 8U);
        encoded.push_back(alphabet[(triple >> 18U) & 0x3FU]);
        encoded.push_back(alphabet[(triple >> 12U) & 0x3FU]);
        encoded.push_back(alphabet[(triple >> 6U) & 0x3FU]);
        encoded.push_back('=');
    }
    return encoded;
}

// Refuses anything that is not the canonical padded form: a length that is not
// a multiple of 4, a character outside the alphabet (white space included),
// padding in the middle, and non-zero bits behind the padding.
[[nodiscard]] inline std::optional<std::vector<std::uint8_t>> DecodeWpdAgentBase64(
    std::string_view text, std::size_t max_decoded_bytes) {
    if (text.empty() || text.size() % 4U != 0U) return std::nullopt;
    std::size_t padding = 0;
    if (text.back() == '=') {
        padding = text[text.size() - 2U] == '=' ? 2U : 1U;
    }
    const std::size_t decoded_size = text.size() / 4U * 3U - padding;
    if (decoded_size == 0U || decoded_size > max_decoded_bytes) return std::nullopt;

    const auto value_of = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };

    std::vector<std::uint8_t> decoded;
    decoded.reserve(decoded_size);
    const std::size_t groups = text.size() / 4U;
    for (std::size_t group = 0; group < groups; ++group) {
        const bool last = group + 1U == groups;
        int values[4] = {0, 0, 0, 0};
        for (std::size_t position = 0; position < 4U; ++position) {
            const char c = text[group * 4U + position];
            if (c == '=') {
                if (!last || position < 4U - padding) return std::nullopt;
                values[position] = 0;
            } else {
                values[position] = value_of(c);
                if (values[position] < 0) return std::nullopt;
            }
        }
        if (last && padding == 2U && (values[1] & 0x0F) != 0) return std::nullopt;
        if (last && padding == 1U && (values[2] & 0x03) != 0) return std::nullopt;
        const std::uint32_t triple = (static_cast<std::uint32_t>(values[0]) << 18U) |
            (static_cast<std::uint32_t>(values[1]) << 12U) |
            (static_cast<std::uint32_t>(values[2]) << 6U) |
            static_cast<std::uint32_t>(values[3]);
        decoded.push_back(static_cast<std::uint8_t>((triple >> 16U) & 0xFFU));
        if (!last || padding < 2U) {
            decoded.push_back(static_cast<std::uint8_t>((triple >> 8U) & 0xFFU));
        }
        if (!last || padding < 1U) {
            decoded.push_back(static_cast<std::uint8_t>(triple & 0xFFU));
        }
    }
    if (decoded.size() != decoded_size) return std::nullopt;
    return decoded;
}

// ---------------------------------------------------------------------------
// Requests (WPF to Agent)
// ---------------------------------------------------------------------------

struct WpdAgentRequest {
    std::string request_id;
    WpdAgentOperation operation{WpdAgentOperation::Hello};
    // press only
    WpdAgentPress press{WpdAgentPress::StartLive};
    std::string press_id;
    // frame only
    std::string camera_alias;
};

struct WpdAgentRequestParse {
    bool ok{false};
    // Valid when ok.
    WpdAgentRequest request;
    // Valid when !ok.
    WpdAgentRejection rejection{WpdAgentRejection::AgentFailure};
    // The request id to answer with when !ok: the request's own id when it was
    // read and has the right shape, otherwise "rejected".
    std::string request_id = std::string(kWpdAgentRejectedRequestId);
};

namespace wpd_agent_detail {

[[nodiscard]] inline WpdAgentRequestParse RefuseRequest(
    WpdAgentRejection rejection, std::string request_id) {
    WpdAgentRequestParse result;
    result.ok = false;
    result.rejection = rejection;
    result.request_id = std::move(request_id);
    return result;
}

[[nodiscard]] inline WpdAgentRequestParse RefuseRequest(WpdAgentRejection rejection) {
    return RefuseRequest(rejection, std::string(kWpdAgentRejectedRequestId));
}

[[nodiscard]] inline WpdAgentRequestParse ParseRequestChecked(
    std::string_view json, const std::vector<std::string>& registered_aliases) {
    // 0. Too large: not parsed at all.
    if (json.size() > kWpdAgentMaxRequestBytes) {
        return RefuseRequest(WpdAgentRejection::RequestTooLarge);
    }

    // 1. Not JSON, not an object, too deep.
    JsonValue root;
    try {
        root = Parser<kWpdAgentMaxRequestBytes>(json).Parse();
    } catch (const JsonReadFailure&) {
        return RefuseRequest(WpdAgentRejection::MalformedEnvelope);
    }
    if (root.kind != JsonKind::object || JsonDepth(root) > kWpdAgentMaxJsonDepth) {
        return RefuseRequest(WpdAgentRejection::MalformedEnvelope);
    }
    const std::string safe_id = SafeRequestIdOf(root);

    // 2. Envelope fields: exactly the six.
    if (!HasExactKeys(root, {"schemaVersion", "simulation", "marker", "requestId",
                             "operation", "payload"})) {
        return RefuseRequest(WpdAgentRejection::UnexpectedField, safe_id);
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
        return RefuseRequest(WpdAgentRejection::InvalidFieldType, safe_id);
    }

    // 4. Protocol identity.
    if (schema->string != kWpdAgentSchemaVersion || simulation->boolean ||
        marker->string != kWpdAgentMarker) {
        return RefuseRequest(WpdAgentRejection::WpdDualProtocolRequired, safe_id);
    }

    // 5. Request id shape (the answer then carries "rejected").
    if (!IsWpdAgentRequestId(request_id->string)) {
        return RefuseRequest(WpdAgentRejection::InvalidRequestId);
    }

    // 6. Operation (the payload is not looked at yet).
    const std::optional<WpdAgentOperation> known_operation =
        WpdAgentOperationFromName(operation->string);
    if (!known_operation.has_value()) {
        return RefuseRequest(WpdAgentRejection::UnsupportedOperation, request_id->string);
    }

    WpdAgentRequest request;
    request.request_id = request_id->string;
    request.operation = *known_operation;
    const std::string& id = request.request_id;

    // 7 and 8. Payload fields, then payload types, then payload values.
    WpdAgentRequestParse accepted;
    switch (*known_operation) {
    case WpdAgentOperation::Hello:
    case WpdAgentOperation::State:
        if (!payload->object.empty()) {
            return RefuseRequest(WpdAgentRejection::UnexpectedField, id);
        }
        break;
    case WpdAgentOperation::Press: {
        if (!HasExactKeys(*payload, {"press", "pressId"})) {
            return RefuseRequest(WpdAgentRejection::UnexpectedField, id);
        }
        const JsonValue* press = Member(*payload, "press", JsonKind::string);
        const JsonValue* press_id = Member(*payload, "pressId", JsonKind::string);
        if (press == nullptr || press_id == nullptr) {
            return RefuseRequest(WpdAgentRejection::InvalidFieldType, id);
        }
        const std::optional<WpdAgentPress> known_press = WpdAgentPressFromName(press->string);
        if (!known_press.has_value()) {
            return RefuseRequest(WpdAgentRejection::UnknownPress, id);
        }
        if (!IsWpdAgentPressId(press_id->string)) {
            return RefuseRequest(WpdAgentRejection::InvalidPressId, id);
        }
        request.press = *known_press;
        request.press_id = press_id->string;
        break;
    }
    case WpdAgentOperation::Frame: {
        if (!HasExactKeys(*payload, {"cameraAlias"})) {
            return RefuseRequest(WpdAgentRejection::UnexpectedField, id);
        }
        const JsonValue* alias = Member(*payload, "cameraAlias", JsonKind::string);
        if (alias == nullptr) {
            return RefuseRequest(WpdAgentRejection::InvalidFieldType, id);
        }
        // Exact comparison only: "cam-a" is not "CAM-A".
        const bool registered =
            IsWpdAgentCameraAlias(alias->string) &&
            std::find(registered_aliases.begin(), registered_aliases.end(), alias->string) !=
                registered_aliases.end();
        if (!registered) {
            return RefuseRequest(WpdAgentRejection::UnknownCameraAlias, id);
        }
        request.camera_alias = alias->string;
        break;
    }
    }
    accepted.ok = true;
    accepted.request = std::move(request);
    return accepted;
}

} // namespace wpd_agent_detail

// Reads one request. `registered_aliases` is what `hello` returned; an alias is
// accepted only when it is exactly one of them. Never throws: anything that was
// not foreseen becomes AgentFailure.
//
// What this does not decide (the caller does, in this order, after a true `ok`):
// PressAlreadySeen and PressIdTableFull (WpdAgentPressLedger), PressNotAllowed
// (the session's own rule), LiveViewFrameUnavailable and LiveViewFrameTooLarge.
[[nodiscard]] inline WpdAgentRequestParse ParseWpdAgentRequest(
    std::string_view json, const std::vector<std::string>& registered_aliases) noexcept {
    try {
        return wpd_agent_detail::ParseRequestChecked(json, registered_aliases);
    } catch (...) {
        return wpd_agent_detail::RefuseRequest(WpdAgentRejection::AgentFailure);
    }
}

// ---------------------------------------------------------------------------
// Builders (the writing side of both directions)
// ---------------------------------------------------------------------------

// Thrown when a builder is given a value the protocol does not allow. The text
// is fixed and does not repeat the value.
class WpdAgentBuildError final : public std::invalid_argument {
public:
    WpdAgentBuildError() : std::invalid_argument("a protocol value is outside the allowed form") {}
};

namespace wpd_agent_detail {

inline void RequireBuild(bool allowed) {
    if (!allowed) throw WpdAgentBuildError();
}

} // namespace wpd_agent_detail

[[nodiscard]] inline std::string BuildWpdAgentRequest(const WpdAgentRequest& request) {
    using namespace wpd_agent_detail;
    RequireBuild(IsWpdAgentRequestId(request.request_id));
    std::string payload;
    switch (request.operation) {
    case WpdAgentOperation::Hello:
    case WpdAgentOperation::State:
        payload = "{}";
        break;
    case WpdAgentOperation::Press:
        RequireBuild(IsWpdAgentPressId(request.press_id));
        payload = "{\"press\":" + Quote(WpdAgentPressName(request.press)) +
                  ",\"pressId\":" + Quote(request.press_id) + "}";
        break;
    case WpdAgentOperation::Frame:
        RequireBuild(IsWpdAgentCameraAlias(request.camera_alias));
        payload = "{\"cameraAlias\":" + Quote(request.camera_alias) + "}";
        break;
    }
    RequireBuild(!payload.empty());
    std::string output;
    output += "{\"schemaVersion\":" + Quote(kWpdAgentSchemaVersion);
    output += ",\"simulation\":false,\"marker\":" + Quote(kWpdAgentMarker);
    output += ",\"requestId\":" + Quote(request.request_id);
    output += ",\"operation\":" + Quote(WpdAgentOperationName(request.operation));
    output += ",\"payload\":" + payload + "}";
    return output;
}

// A refusal. Always succeeds: an id that has the wrong shape becomes "rejected",
// and the sentence is the fixed one for the code.
[[nodiscard]] inline std::string BuildWpdAgentRejection(
    WpdAgentRejection rejection, std::string_view request_id) {
    using namespace wpd_agent_detail;
    const std::string_view safe_id =
        IsWpdAgentRequestId(request_id) ? request_id : kWpdAgentRejectedRequestId;
    std::string output = ResponsePrefix(safe_id, false, WpdAgentRejectionCode(rejection));
    output += "{\"detail\":" + Quote(WpdAgentRejectionDetail(rejection)) + "}}";
    return output;
}

struct WpdAgentCameraStatus {
    std::string alias;
    WpdAgentCameraState state{WpdAgentCameraState::Stopped};
    std::uint32_t frame_count{0};
    // Absent exactly when frame_count is 0.
    std::optional<std::uint32_t> frame_age_ms;
    // Non-empty exactly when state is Failed.
    std::string failure_text;
};

struct WpdAgentPressStatus {
    WpdAgentPress press{WpdAgentPress::StartLive};
    bool allowed{false};
    // Non-empty exactly when allowed is false.
    std::string reason;
};

struct WpdAgentStatePayload {
    std::vector<WpdAgentCameraStatus> cameras;
    std::vector<WpdAgentPressStatus> presses;
};

struct WpdAgentHelloPayload {
    std::uint32_t stage{kWpdAgentStage};
    std::vector<std::string> cameras;
};

struct WpdAgentPressPayload {
    WpdAgentPress press{WpdAgentPress::StartLive};
    std::string press_id;
};

struct WpdAgentFramePayload {
    std::string camera_alias;
    std::uint32_t frame_number{0};
    std::uint32_t width{0};
    std::uint32_t height{0};
    std::vector<std::uint8_t> jpeg;
};

struct WpdAgentRefusalPayload {
    std::string detail;
};

// The internal rules of a state payload. Returns nullptr when it is consistent,
// otherwise a fixed sentence naming the rule. `registered_aliases`, when given,
// is the list `hello` returned: the cameras must be exactly that list in that
// order.
[[nodiscard]] inline const char* CheckWpdAgentState(
    const WpdAgentStatePayload& state, const std::vector<std::string>* registered_aliases) {
    if (state.cameras.empty() || state.cameras.size() > kWpdAgentMaxCameras) {
        return "the camera list size is outside the allowed range";
    }
    std::unordered_set<std::string> seen;
    for (const auto& camera : state.cameras) {
        if (!IsWpdAgentCameraAlias(camera.alias)) return "a camera alias has the wrong shape";
        if (!seen.insert(camera.alias).second) return "a camera alias is listed twice";
        if (camera.frame_count > 2'147'483'647U) return "a frame count is out of range";
        if (camera.frame_age_ms.has_value() != (camera.frame_count > 0)) {
            return "the frame age and the frame count disagree";
        }
        if (camera.frame_age_ms.has_value() && *camera.frame_age_ms > 2'147'483'647U) {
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
    if (state.presses.size() != 2 || state.presses[0].press != WpdAgentPress::StartLive ||
        state.presses[1].press != WpdAgentPress::StopLive) {
        return "the press table is not the fixed table";
    }
    for (const auto& press : state.presses) {
        if (press.allowed != press.reason.empty()) {
            return "the reason and the allowed flag disagree";
        }
        if (!press.reason.empty() && !IsValidWpdAgentText(press.reason)) {
            return "a reason is not allowed";
        }
    }
    return nullptr;
}

[[nodiscard]] inline std::string BuildWpdAgentHelloResponse(
    std::string_view request_id, const std::vector<std::string>& registered_aliases) {
    using namespace wpd_agent_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(IsValidWpdAgentAliasList(registered_aliases));
    std::string output = ResponsePrefix(request_id, true, kWpdAgentResultHello);
    output += "{\"stage\":" + std::to_string(kWpdAgentStage) + ",\"cameras\":[";
    for (std::size_t index = 0; index < registered_aliases.size(); ++index) {
        if (index != 0) output += ',';
        output += Quote(registered_aliases[index]);
    }
    output += "],\"presses\":[\"StartLive\",\"StopLive\"]}}";
    return output;
}

[[nodiscard]] inline std::string BuildWpdAgentStateResponse(
    std::string_view request_id, const WpdAgentStatePayload& state,
    const std::vector<std::string>& registered_aliases) {
    using namespace wpd_agent_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(IsValidWpdAgentAliasList(registered_aliases));
    RequireBuild(CheckWpdAgentState(state, &registered_aliases) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentResultState);
    output += "{\"cameras\":[";
    for (std::size_t index = 0; index < state.cameras.size(); ++index) {
        const auto& camera = state.cameras[index];
        if (index != 0) output += ',';
        output += "{\"alias\":" + Quote(camera.alias);
        output += ",\"state\":" + Quote(WpdAgentCameraStateName(camera.state));
        output += ",\"frameCount\":" + std::to_string(camera.frame_count);
        output += ",\"frameAgeMs\":" + (camera.frame_age_ms.has_value()
                                            ? std::to_string(*camera.frame_age_ms)
                                            : std::string("null"));
        output += ",\"failureText\":" + Quote(camera.failure_text) + "}";
    }
    output += "],\"presses\":[";
    for (std::size_t index = 0; index < state.presses.size(); ++index) {
        const auto& press = state.presses[index];
        if (index != 0) output += ',';
        output += "{\"press\":" + Quote(WpdAgentPressName(press.press));
        output += press.allowed ? ",\"allowed\":true" : ",\"allowed\":false";
        output += ",\"reason\":" + Quote(press.reason) + "}";
    }
    output += "]}}";
    return output;
}

// The answer to an accepted press: the two request fields, unchanged.
[[nodiscard]] inline std::string BuildWpdAgentPressResponse(
    std::string_view request_id, WpdAgentPress press, std::string_view press_id) {
    using namespace wpd_agent_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(IsWpdAgentPressId(press_id));
    std::string output = ResponsePrefix(request_id, true, kWpdAgentResultPress);
    output += "{\"press\":" + Quote(WpdAgentPressName(press)) +
              ",\"pressId\":" + Quote(press_id) + "}}";
    return output;
}

// `jpeg` must already be a decoded-and-accepted frame: SOI first, EOI last, at
// most 262,144 bytes. A larger frame is answered with LiveViewFrameTooLarge by
// the caller; it is never truncated.
[[nodiscard]] inline std::string BuildWpdAgentFrameResponse(
    std::string_view request_id, std::string_view camera_alias, std::uint32_t frame_number,
    std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> jpeg) {
    using namespace wpd_agent_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(IsWpdAgentCameraAlias(camera_alias));
    RequireBuild(frame_number >= 1U && frame_number <= 2'147'483'647U);
    RequireBuild(width >= 1U && width <= kWpdAgentMaxFrameDimension);
    RequireBuild(height >= 1U && height <= kWpdAgentMaxFrameDimension);
    RequireBuild(jpeg.size() >= 4U && jpeg.size() <= kWpdAgentMaxFrameBytes);
    RequireBuild(jpeg[0] == 0xFFU && jpeg[1] == 0xD8U);
    RequireBuild(jpeg[jpeg.size() - 2U] == 0xFFU && jpeg[jpeg.size() - 1U] == 0xD9U);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentResultFrame);
    output += "{\"cameraAlias\":" + Quote(camera_alias);
    output += ",\"frameNumber\":" + std::to_string(frame_number);
    output += ",\"width\":" + std::to_string(width);
    output += ",\"height\":" + std::to_string(height);
    output += ",\"frameBytes\":" + std::to_string(jpeg.size());
    output += ",\"frameBase64\":" + Quote(EncodeWpdAgentBase64(jpeg)) + "}}";
    return output;
}

// ---------------------------------------------------------------------------
// Press id ledger
// ---------------------------------------------------------------------------

// Remembers the press ids this Agent has accepted the form of, so that a second
// use is refused whatever the request id is. The caller asks it after the form
// of the request is known to be right and before it judges whether the press is
// allowed: an id is remembered even when the press that carried it is then
// refused as not allowed, so that sending the same request twice cannot give
// two different answers.
class WpdAgentPressLedger {
public:
    enum class Outcome {
        // New and remembered now.
        Fresh,
        // Already remembered. Nothing changed.
        AlreadySeen,
        // The table is full. Nothing was remembered (fail closed).
        TableFull,
        // Not a press id. Nothing was remembered.
        Invalid,
    };

    [[nodiscard]] Outcome Remember(std::string_view press_id) {
        if (!IsWpdAgentPressId(press_id)) return Outcome::Invalid;
        std::string key(press_id);
        if (seen_.contains(key)) return Outcome::AlreadySeen;
        if (seen_.size() >= kWpdAgentPressLedgerCapacity) return Outcome::TableFull;
        seen_.insert(std::move(key));
        return Outcome::Fresh;
    }

    [[nodiscard]] std::size_t Size() const noexcept { return seen_.size(); }

private:
    std::unordered_set<std::string> seen_;
};

// ---------------------------------------------------------------------------
// Responses (Agent to WPF), read strictly
// ---------------------------------------------------------------------------

struct WpdAgentResponse {
    bool success{false};
    std::string request_id;
    std::string result_code;
    std::variant<std::monostate, WpdAgentHelloPayload, WpdAgentStatePayload,
                 WpdAgentPressPayload, WpdAgentFramePayload, WpdAgentRefusalPayload>
        payload;
};

// What the reader knows about the request it is answering. Every member is
// optional; a member that is empty is not checked.
struct WpdAgentResponseExpectation {
    // A success must carry this operation's success code.
    std::optional<WpdAgentOperation> operation;
    // A success must echo this id. A refusal may echo it or carry "rejected".
    std::string request_id;
    // What `hello` returned. `state` must list exactly these cameras in this
    // order, and `hello` itself must not list anything else.
    std::vector<std::string> registered_aliases;
    // For `frame`.
    std::string camera_alias;
    // For `press`.
    std::optional<WpdAgentPress> press;
    std::string press_id;
};

struct WpdAgentResponseParse {
    bool ok{false};
    WpdAgentResponse response;
    // A fixed sentence naming the rule that was broken. Valid when !ok. It does
    // not repeat anything from the response.
    std::string violation;
};

namespace wpd_agent_detail {

[[nodiscard]] inline const char* ReadHelloPayload(
    const JsonValue& payload, WpdAgentHelloPayload& out) {
    if (!HasExactKeys(payload, {"stage", "cameras", "presses"})) {
        return "the hello payload fields are not the documented fields";
    }
    const std::optional<std::uint32_t> stage =
        ReadCount(payload.object.at("stage"), kWpdAgentStage, kWpdAgentStage);
    if (!stage.has_value()) return "the stage is not the supported stage";
    const JsonValue* cameras = Member(payload, "cameras", JsonKind::array);
    const JsonValue* presses = Member(payload, "presses", JsonKind::array);
    if (cameras == nullptr || presses == nullptr) return "a hello field has the wrong type";
    out.stage = *stage;
    out.cameras.clear();
    for (const auto& element : cameras->array) {
        if (element.kind != JsonKind::string) return "a camera alias is not a string";
        out.cameras.push_back(element.string);
    }
    if (!IsValidWpdAgentAliasList(out.cameras)) return "the camera alias list is not allowed";
    if (presses->array.size() != 2 || presses->array[0].kind != JsonKind::string ||
        presses->array[1].kind != JsonKind::string ||
        presses->array[0].string != "StartLive" || presses->array[1].string != "StopLive") {
        return "the press table is not the fixed table";
    }
    return nullptr;
}

[[nodiscard]] inline const char* ReadStatePayload(
    const JsonValue& payload, WpdAgentStatePayload& out) {
    if (!HasExactKeys(payload, {"cameras", "presses"})) {
        return "the state payload fields are not the documented fields";
    }
    const JsonValue* cameras = Member(payload, "cameras", JsonKind::array);
    const JsonValue* presses = Member(payload, "presses", JsonKind::array);
    if (cameras == nullptr || presses == nullptr) return "a state field has the wrong type";
    out.cameras.clear();
    out.presses.clear();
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
            ReadCount(element.object.at("frameCount"), 0U, 2'147'483'647U);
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
            const std::optional<std::uint32_t> value = ReadCount(age, 0U, 2'147'483'647U);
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
        const std::optional<WpdAgentPress> known_press = WpdAgentPressFromName(press->string);
        if (!known_press.has_value()) return "a press is not in the press table";
        WpdAgentPressStatus status;
        status.press = *known_press;
        status.allowed = allowed->boolean;
        status.reason = reason->string;
        out.presses.push_back(std::move(status));
    }
    return nullptr;
}

[[nodiscard]] inline const char* ReadPressPayload(
    const JsonValue& payload, WpdAgentPressPayload& out) {
    if (!HasExactKeys(payload, {"press", "pressId"})) {
        return "the press payload fields are not the documented fields";
    }
    const JsonValue* press = Member(payload, "press", JsonKind::string);
    const JsonValue* press_id = Member(payload, "pressId", JsonKind::string);
    if (press == nullptr || press_id == nullptr) return "a press field has the wrong type";
    const std::optional<WpdAgentPress> known_press = WpdAgentPressFromName(press->string);
    if (!known_press.has_value()) return "a press is not in the press table";
    if (!IsWpdAgentPressId(press_id->string)) return "the press id is not a valid press id";
    out.press = *known_press;
    out.press_id = press_id->string;
    return nullptr;
}

[[nodiscard]] inline const char* ReadFramePayload(
    const JsonValue& payload, WpdAgentFramePayload& out) {
    if (!HasExactKeys(payload, {"cameraAlias", "frameNumber", "width", "height",
                                "frameBytes", "frameBase64"})) {
        return "the frame payload fields are not the documented fields";
    }
    const JsonValue* alias = Member(payload, "cameraAlias", JsonKind::string);
    const JsonValue* data = Member(payload, "frameBase64", JsonKind::string);
    if (alias == nullptr || data == nullptr) return "a frame field has the wrong type";
    if (!IsWpdAgentCameraAlias(alias->string)) return "the camera alias has the wrong shape";
    const auto number = ReadCount(payload.object.at("frameNumber"), 1U, 2'147'483'647U);
    const auto width = ReadCount(payload.object.at("width"), 1U, kWpdAgentMaxFrameDimension);
    const auto height = ReadCount(payload.object.at("height"), 1U, kWpdAgentMaxFrameDimension);
    const auto bytes = ReadCount(
        payload.object.at("frameBytes"), 1U, static_cast<std::uint32_t>(kWpdAgentMaxFrameBytes));
    if (!number.has_value()) return "the frame number is out of range";
    if (!width.has_value() || !height.has_value()) return "the frame size is out of range";
    if (!bytes.has_value()) return "the frame byte count is out of range";
    std::optional<std::vector<std::uint8_t>> decoded =
        DecodeWpdAgentBase64(data->string, kWpdAgentMaxFrameBytes);
    if (!decoded.has_value()) return "the frame data is not canonical base64";
    if (decoded->size() != *bytes) return "the frame byte count does not match the data";
    if (decoded->size() < 4U || (*decoded)[0] != 0xFFU || (*decoded)[1] != 0xD8U ||
        (*decoded)[decoded->size() - 2U] != 0xFFU || (*decoded)[decoded->size() - 1U] != 0xD9U) {
        return "the frame data does not start with SOI and end with EOI";
    }
    out.camera_alias = alias->string;
    out.frame_number = *number;
    out.width = *width;
    out.height = *height;
    out.jpeg = std::move(*decoded);
    return nullptr;
}

} // namespace wpd_agent_detail

// Reads one response the way the WPF client must: a field the document does not
// name, a field that is missing, a value outside its range or a text that looks
// like a path or an identifier makes the whole response a violation.
[[nodiscard]] inline WpdAgentResponseParse ParseWpdAgentResponse(
    std::string_view json, const WpdAgentResponseExpectation& expectation = {}) {
    using namespace wpd_agent_detail;
    WpdAgentResponseParse result;
    const auto violation = [&result](const char* reason) -> WpdAgentResponseParse {
        result.ok = false;
        result.response = WpdAgentResponse{};
        result.violation = reason;
        return result;
    };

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
    if (schema->string != kWpdAgentSchemaVersion || simulation->boolean ||
        marker->string != kWpdAgentMarker) {
        return violation("the envelope is not the WPD dual v1 envelope");
    }
    if (!IsWpdAgentRequestId(request_id->string)) {
        return violation("the request id has the wrong shape");
    }
    if (!expectation.request_id.empty() && request_id->string != expectation.request_id &&
        (success->boolean || request_id->string != kWpdAgentRejectedRequestId)) {
        return violation("the request id is not the id of the request");
    }

    WpdAgentResponse response;
    response.success = success->boolean;
    response.request_id = request_id->string;
    response.result_code = result_code->string;

    if (!success->boolean) {
        if (!WpdAgentRejectionFromCode(result_code->string).has_value()) {
            return violation("the refusal code is not a known code");
        }
        if (!HasExactKeys(*payload, {"detail"})) {
            return violation("the refusal payload fields are not the documented fields");
        }
        const JsonValue* detail = Member(*payload, "detail", JsonKind::string);
        if (detail == nullptr) return violation("the refusal detail has the wrong type");
        if (detail->string.empty() || !IsValidWpdAgentText(detail->string, kWpdAgentMaxDetailBytes)) {
            return violation("the refusal detail is not allowed");
        }
        response.payload = WpdAgentRefusalPayload{detail->string};
        result.ok = true;
        result.response = std::move(response);
        return result;
    }

    const std::optional<WpdAgentOperation> operation = [&]() -> std::optional<WpdAgentOperation> {
        for (const WpdAgentOperation candidate :
             {WpdAgentOperation::Hello, WpdAgentOperation::State, WpdAgentOperation::Press,
              WpdAgentOperation::Frame}) {
            if (WpdAgentSuccessCode(candidate) == result_code->string) return candidate;
        }
        return std::nullopt;
    }();
    if (!operation.has_value()) return violation("the success code is not a known code");
    if (expectation.operation.has_value() && *expectation.operation != *operation) {
        return violation("the success code is not the code of the requested operation");
    }

    switch (*operation) {
    case WpdAgentOperation::Hello: {
        WpdAgentHelloPayload hello;
        if (const char* reason = ReadHelloPayload(*payload, hello)) return violation(reason);
        if (!expectation.registered_aliases.empty() &&
            hello.cameras != expectation.registered_aliases) {
            return violation("the camera list is not the expected list");
        }
        response.payload = std::move(hello);
        break;
    }
    case WpdAgentOperation::State: {
        WpdAgentStatePayload state;
        if (const char* reason = ReadStatePayload(*payload, state)) return violation(reason);
        const std::vector<std::string>* aliases =
            expectation.registered_aliases.empty() ? nullptr : &expectation.registered_aliases;
        if (const char* reason = CheckWpdAgentState(state, aliases)) return violation(reason);
        response.payload = std::move(state);
        break;
    }
    case WpdAgentOperation::Press: {
        WpdAgentPressPayload press;
        if (const char* reason = ReadPressPayload(*payload, press)) return violation(reason);
        if (expectation.press.has_value() && press.press != *expectation.press) {
            return violation("the press is not the press that was sent");
        }
        if (!expectation.press_id.empty() && press.press_id != expectation.press_id) {
            return violation("the press id is not the id that was sent");
        }
        response.payload = std::move(press);
        break;
    }
    case WpdAgentOperation::Frame: {
        WpdAgentFramePayload frame;
        if (const char* reason = ReadFramePayload(*payload, frame)) return violation(reason);
        if (!expectation.camera_alias.empty() && frame.camera_alias != expectation.camera_alias) {
            return violation("the frame is not from the requested camera");
        }
        if (!expectation.registered_aliases.empty() &&
            std::find(expectation.registered_aliases.begin(),
                      expectation.registered_aliases.end(),
                      frame.camera_alias) == expectation.registered_aliases.end()) {
            return violation("the frame is from a camera that is not registered");
        }
        response.payload = std::move(frame);
        break;
    }
    }
    result.ok = true;
    result.response = std::move(response);
    return result;
}

} // namespace a0::phase0::experimental
