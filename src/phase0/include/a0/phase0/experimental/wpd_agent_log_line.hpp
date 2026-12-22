#pragma once
// The filter that every line of the WPD Camera Agent's log passes before it is written to standard error.
//
// The Live worker (the common core) writes a line such as "<alias> failure: <text of the exception>". The text of an exception can hold
// a path (the identity map lives under the user's profile) or any other text, so the Agent never writes it. A line that carries an
// exception is cut at the marker and the text is replaced by a failure code: a number for a cause that the worker itself names, or the
// step and the HRESULT of a failed call. Every other line is written as it is, unless it holds a character that a fixed line never holds
// (a character outside printable ASCII, a backslash or a slash): such a line is replaced by one fixed line.
//
// Pure functions of a string: no I/O, no environment, no clock. The development preview does not use this header; its log is unchanged.
#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace a0::phase0::experimental {

// The longest line that is written. Longer lines are replaced like the others that are refused.
inline constexpr std::size_t kAgentLogLineMaxLength = 400;
inline constexpr std::string_view kAgentLogWithheldLine = "log_line_withheld=1";

namespace agent_log_detail {

// The text that the Live worker puts after a marker when it names the cause itself. The code is the position in this list, counted from 1.
inline constexpr std::array<std::string_view, 22> kKnownCauses{
    "stopped before start",
    "camera reports Live View prohibition",
    "camera already in Live View; no session takeover",
    "both camera preflights must pass before either start",
    "frame transfer failed",
    "Live View control rejected",
    "Live View control did not settle before deadline",
    "not ready for Live View start",
    "not ready for Live View stop",
    "not ready after peer-end observation",
    "focus DeviceReady query failed",
    "camera readiness deadline exceeded",
    "diagnostic size mismatch",
    "current camera identity does not match registered alias",
    "invalid identity",
    "not JPEG",
    "preview dimensions exceeded",
    "the product Live path sends from the thread of its own worker only",
    "WPD request not admitted: no open session or not a request of the product Live path",
    "WPD request not admitted: deadline passed",
    "WPD request not admitted: stop requested",
    "WPD request not admitted by the product Live View gate"};
inline constexpr int kCodeUnknown = 0;
inline constexpr int kCodeDiagnosticRead = 100;
inline constexpr int kCodeStepAndResult = 101;

// The steps that the worker names when a call fails ("<step> hr=0x<result>"). A step that is not in this list gets code 0.
inline constexpr std::array<std::string_view, 30> kKnownSteps{
    "values", "device", "client name", "client version", "client access", "client security", "open", "content", "properties", "keys",
    "identity key", "identity read", "identity value", "WIC stream", "WIC memory", "JPEG decode", "image format", "JPEG frame",
    "JPEG dimensions", "WIC converter", "WIC convert", "JPEG pixels", "manager", "refresh", "device count", "devices", "friendly name",
    "discovery close", "worker COM initialize", "WIC factory"};

// What comes before the text of an exception. The word is what is kept; the marker is what is looked for.
struct Marker {
    std::string_view marker;
    std::string_view word;
};
inline constexpr std::array<Marker, 5> kMarkers{{
    {" thread failure: ", "thread_failure"},
    {" stop failure: ", "stop_failure"},
    {" close failure: ", "close_failure"},
    {" failure: ", "failure"},
    {" peer_camera_end_observation_failed: ", "peer_camera_end_observation_failed"}}};

inline constexpr std::string_view kDiagnosticReadPrefix = "Live View diagnostic read failed: ";

inline bool IsPrintableAsciiWithoutSeparator(std::string_view text) noexcept {
    for (const char character : text) {
        const auto byte = static_cast<unsigned char>(character);
        if (byte < 0x20 || byte > 0x7e || character == '\\' || character == '/') return false;
    }
    return true;
}

inline bool IsAliasLike(std::string_view text) noexcept {
    if (text.empty() || text.size() > 16) return false;
    for (const char character : text) {
        const bool allowed = (character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z') ||
                             (character >= '0' && character <= '9') || character == '-';
        if (!allowed) return false;
    }
    return true;
}

// "<step> hr=0x<hex>": a step of the list above and its result. Nothing else is accepted.
inline bool ParseStepAndResult(std::string_view cause, std::string& step, std::string& hex) {
    const std::string_view tail = " hr=0x";
    const std::size_t at = cause.find(tail);
    if (at == std::string_view::npos || at == 0) return false;
    const std::string_view step_text = cause.substr(0, at);
    const std::string_view hex_text = cause.substr(at + tail.size());
    if (hex_text.empty() || hex_text.size() > 8) return false;
    bool known = false;
    for (const auto candidate : kKnownSteps) known = known || candidate == step_text;
    if (!known) return false;
    for (const char character : hex_text)
        if (!((character >= '0' && character <= '9') || (character >= 'a' && character <= 'f'))) return false;
    step.assign(step_text);
    for (char& character : step)
        if (character == ' ') character = '_';
    hex.assign(hex_text);
    return true;
}

// The numbers, digits and lower case words of the worker's own read-failure line, after its fixed prefix.
inline bool IsDiagnosticReadDetail(std::string_view detail) noexcept {
    if (detail.empty() || detail.size() > 120) return false;
    for (const char character : detail) {
        const bool allowed = (character >= '0' && character <= '9') || (character >= 'a' && character <= 'z') || character == '=' ||
                             character == ' ' || character == '_';
        if (!allowed) return false;
    }
    return true;
}

// What replaces the text of an exception: "code=<n>" and, for a failed call, its step and result.
inline std::string DescribeCause(std::string_view cause) {
    for (std::size_t index = 0; index < kKnownCauses.size(); ++index)
        if (cause == kKnownCauses[index]) return "code=" + std::to_string(index + 1);
    if (cause.starts_with(kDiagnosticReadPrefix)) {
        const std::string_view detail = cause.substr(kDiagnosticReadPrefix.size());
        if (IsDiagnosticReadDetail(detail)) return "code=" + std::to_string(kCodeDiagnosticRead) + " detail=" + std::string(detail);
        return "code=" + std::to_string(kCodeDiagnosticRead);
    }
    std::string step;
    std::string hex;
    if (ParseStepAndResult(cause, step, hex))
        return "code=" + std::to_string(kCodeStepAndResult) + " step=" + step + " hr=0x" + hex;
    return "code=" + std::to_string(kCodeUnknown);
}

}  // namespace agent_log_detail

// The line as it may be written. Never returns the text of an exception.
[[nodiscard]] inline std::string AgentLogLine(std::string_view line) {
    namespace detail = agent_log_detail;
    // The marker that comes first in the line decides ("thread failure" holds " failure: " as well).
    std::size_t best_at = std::string_view::npos;
    const detail::Marker* best = nullptr;
    for (const auto& candidate : detail::kMarkers) {
        const std::size_t at = line.find(candidate.marker);
        if (at != std::string_view::npos && (best == nullptr || at < best_at)) {
            best_at = at;
            best = &candidate;
        }
    }
    std::string result;
    if (best != nullptr) {
        const std::string_view alias = line.substr(0, best_at);
        const std::string_view cause = line.substr(best_at + best->marker.size());
        result.assign(detail::IsAliasLike(alias) ? alias : std::string_view("unknown"));
        result.push_back(' ');
        result.append(best->word);
        result.push_back(' ');
        result.append(detail::DescribeCause(cause));
    } else {
        result.assign(line);
    }
    if (result.size() > kAgentLogLineMaxLength || !detail::IsPrintableAsciiWithoutSeparator(result))
        return std::string(kAgentLogWithheldLine);
    return result;
}

// The job line of the live estimate (#467). Once the estimator has measured something its line is longer than a line may be, and it
// writes "value/limit" for a component outside its range, so AgentLogLine withheld it exactly when its numbers were wanted. A line of
// that one kind and of the strict shape below is written as several lines, each within the limit, with '|' for the '/' between two
// numbers.
//
// The shape: the head "C live_registration job=", then only words "key=value" separated by one space; a key of lower case letters,
// digits and '_'; a value of letters, digits and ". , : + - _ = /"; a '/' only between two characters that are digits or '.'. A text
// (an exception's, a path, a sentence) is not of this shape: the result is empty and the caller writes the line as before, through
// AgentLogLine, which withholds it as before. A line that AgentLogLine writes as it is (short, no '/') also gives an empty result, so
// it stays the line it was. A line with the one word whose value is the text of an exception (kAgentEstimateJobTextKey) is never taken
// apart, whatever that text is: a text of one word would otherwise be of the shape.
//
// Every line that is returned passes AgentLogLine unchanged. Each begins with the word "C", which is not a head the diagnostic file
// keeps, so the file keeps none of them (they hold measured values).
inline constexpr std::string_view kAgentEstimateJobHead = "C live_registration job=";
inline constexpr std::string_view kAgentEstimateJobFirstWords = "C live_registration";
inline constexpr std::string_view kAgentEstimateJobMoreWords = "C live_registration_more part=";
// The key whose value is the text of an exception (the position check of the live estimate writes it).
inline constexpr std::string_view kAgentEstimateJobTextKey = "position_check_detail";
// The longest job line that is taken apart, and the most lines it is written as. A longer one is withheld as before.
inline constexpr std::size_t kAgentEstimateJobMaxLength = 2400;
inline constexpr std::size_t kAgentEstimateJobMaxLines = 8;

namespace agent_log_detail {

inline bool IsEstimateJobKey(std::string_view key) noexcept {
    if (key.empty()) return false;
    for (const char character : key) {
        const bool allowed = (character >= 'a' && character <= 'z') || (character >= '0' && character <= '9') || character == '_';
        if (!allowed) return false;
    }
    return true;
}

inline bool IsNumberCharacter(char character) noexcept { return (character >= '0' && character <= '9') || character == '.'; }

// The value with '|' for each '/' between two numbers; false when a character or a '/' is not allowed.
inline bool EstimateJobValue(std::string_view value, std::string& out) {
    out.clear();
    for (std::size_t index = 0; index < value.size(); ++index) {
        const char character = value[index];
        if (character == '/') {
            if (index == 0 || index + 1 >= value.size() || !IsNumberCharacter(value[index - 1]) || !IsNumberCharacter(value[index + 1])) return false;
            out.push_back('|');
            continue;
        }
        const bool allowed = (character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z') ||
                             (character >= '0' && character <= '9') || character == '.' || character == ',' || character == ':' ||
                             character == '+' || character == '-' || character == '_' || character == '=';
        if (!allowed) return false;
        out.push_back(character);
    }
    return true;
}

}  // namespace agent_log_detail

[[nodiscard]] inline std::vector<std::string> AgentEstimateJobLines(std::string_view line) {
    namespace detail = agent_log_detail;
    if (!line.starts_with(kAgentEstimateJobHead) || line.size() > kAgentEstimateJobMaxLength) return {};
    if (line.size() <= kAgentLogLineMaxLength && line.find('/') == std::string_view::npos) return {};
    // The words after "C live_registration ": each is "key=value" of the shape above.
    std::vector<std::string> words;
    std::size_t at = kAgentEstimateJobFirstWords.size() + 1;
    while (at < line.size()) {
        std::size_t end = line.find(' ', at);
        if (end == std::string_view::npos) end = line.size();
        const std::string_view word = line.substr(at, end - at);
        const std::size_t equals = word.find('=');
        if (equals == std::string_view::npos || !detail::IsEstimateJobKey(word.substr(0, equals))) return {};
        if (word.substr(0, equals) == kAgentEstimateJobTextKey) return {};
        std::string value;
        if (!detail::EstimateJobValue(word.substr(equals + 1), value)) return {};
        words.push_back(std::string(word.substr(0, equals + 1)) + value);
        at = end + 1;
        if (end + 1 == line.size()) return {};   // a space at the end
    }
    if (words.empty()) return {};
    std::vector<std::string> lines;
    std::string current(kAgentEstimateJobFirstWords);
    for (const auto& word : words) {
        if (current.size() + 1 + word.size() > kAgentLogLineMaxLength) {
            lines.push_back(std::move(current));
            if (lines.size() >= kAgentEstimateJobMaxLines) return {};
            current.assign(kAgentEstimateJobMoreWords);
            current.append(std::to_string(lines.size() + 1));
            if (current.size() + 1 + word.size() > kAgentLogLineMaxLength) return {};   // one word longer than a line
        }
        current.push_back(' ');
        current.append(word);
    }
    lines.push_back(std::move(current));
    return lines;
}

}  // namespace a0::phase0::experimental
