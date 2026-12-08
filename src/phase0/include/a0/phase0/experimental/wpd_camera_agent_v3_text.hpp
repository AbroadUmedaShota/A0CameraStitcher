#pragma once

// The rules for the sentences that the stage 3 Camera Agent sends to be shown
// (`a0.camera-agent.wpd-dual.v3`). They are used by the writers and the reader of
// the answers and by the code that makes the sentences. This header reads and
// writes nothing else.
//
// A v3 sentence follows the v1 text rules (wpd_camera_agent_protocol.hpp) and two
// more forms of the same forbidden words, which the C# check of the samples has
// always refused and the v1 check of this side does not see: a time with one
// digit before the colon, and a date whose month or day is written with one
// digit. The capture run id is also reserved for its structured field.
//
// Where a sentence may name a camera alias is the document's rule, not this
// header's: the sentences of the composite display, the levels, the amounts, the
// reasons and the refusal table do not; the sentences of a hold may (they name
// the button of the camera). The functions below give both forms.
//
// The sentences of the optional one-button recalibration (the answer to
// `calibration`: the rows of the way in and of the step, the label and the reason
// of a choice, the chip and the rows of the condition in force, the rows of a
// suggestion) are sentences that do not name a camera alias: each goes through
// IsWpdAgentV3DisplayText, so it is at most kWpdAgentMaxTextBytes (512) bytes and
// has no path, identifier, time, date or run id. A label is not empty; a reason
// and a chip may be, where the document says so. The sentences themselves are
// made by the caller (the shared text of the camera program); this header only
// says whether one may be sent.

#include "a0/phase0/experimental/wpd_camera_agent_protocol.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v2_text.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace a0::phase0::experimental {

// True when the text holds `\d{1,2}:\d{2}` or `\d{4}[-/]\d{1,2}[-/]\d{1,2}`.
[[nodiscard]] inline bool WpdAgentV3TextHasTimeOrDate(std::string_view text) noexcept {
    using wpd_agent_detail::IsDigit;
    const std::size_t size = text.size();
    for (std::size_t index = 0; index < size; ++index) {
        // A time: a digit, a colon and two digits.
        if (text[index] == ':' && index >= 1U && index + 2U < size && IsDigit(text[index - 1U]) &&
            IsDigit(text[index + 1U]) && IsDigit(text[index + 2U])) {
            return true;
        }
        // A date: four digits, a separator, one or two digits, a separator, a digit.
        if (index + 4U < size && IsDigit(text[index]) && IsDigit(text[index + 1U]) &&
            IsDigit(text[index + 2U]) && IsDigit(text[index + 3U]) &&
            (text[index + 4U] == '-' || text[index + 4U] == '/')) {
            std::size_t at = index + 5U;
            std::size_t digits = 0;
            while (at < size && IsDigit(text[at]) && digits < 2U) {
                ++at;
                ++digits;
            }
            if (digits >= 1U && at + 1U < size && (text[at] == '-' || text[at] == '/') &&
                IsDigit(text[at + 1U])) {
                return true;
            }
        }
    }
    return false;
}

[[nodiscard]] inline bool WpdAgentV3TextHasRunId(std::string_view text) noexcept {
    using wpd_agent_detail::IsDigit;
    constexpr std::string_view prefix = "run-";
    for (std::size_t at = text.find(prefix); at != std::string_view::npos; at = text.find(prefix, at + prefix.size())) {
        const std::size_t first = at + prefix.size();
        std::size_t end = first;
        while (end < text.size() && IsDigit(text[end])) ++end;
        if (end != first && end < text.size() && text[end] == '-' &&
            end + 1U < text.size() && IsDigit(text[end + 1U])) {
            return true;
        }
    }
    return false;
}

// A sentence of v3 that may name a camera alias (a hold or a camera failure).
// It is not empty unless `allow_empty`.
[[nodiscard]] inline bool IsWpdAgentV3Text(std::string_view text, bool allow_empty = false) {
    if (text.empty()) return allow_empty;
    return IsValidWpdAgentText(text) && !WpdAgentV3TextHasTimeOrDate(text) && !WpdAgentV3TextHasRunId(text);
}

// A sentence of v3 that does not name a camera alias (the composite display, the
// levels and the photo tilt, the amounts, the reasons, the refusal table). It is
// not empty unless `allow_empty`.
[[nodiscard]] inline bool IsWpdAgentV3DisplayText(std::string_view text, bool allow_empty = false) {
    if (text.empty()) return allow_empty;
    return IsWpdAgentV3Text(text) && !WpdAgentV2TextMentionsCameraAlias(text);
}

namespace wpd_agent_still_capture_detail {

// A sentence fitted to the pipe's rule for a text (kWpdAgentMaxTextBytes, UTF-8): cut at a character boundary with an ellipsis (U+2026) when longer.
// A sentence that the rules for a displayed text still refuse is empty. Shared by the capture (wpd_camera_agent_v3_capture.hpp) and the
// calibration desk, which must not read the capture's header.
[[nodiscard]] inline std::string FitPipeTextOrEmpty(std::string text) {
    constexpr std::string_view ellipsis = "\xE2\x80\xA6";
    if (text.size() > kWpdAgentMaxTextBytes) {
        auto cut = kWpdAgentMaxTextBytes - ellipsis.size();
        while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0U) == 0x80U) --cut;
        text.resize(cut);
        text += ellipsis;
    }
    return IsWpdAgentV3DisplayText(text) ? text : std::string{};
}

} // namespace wpd_agent_still_capture_detail

} // namespace a0::phase0::experimental
