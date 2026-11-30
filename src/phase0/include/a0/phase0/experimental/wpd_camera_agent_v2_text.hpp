#pragma once

// The rules for the sentences that the stage 2 Camera Agent sends to be shown
// (`a0.camera-agent.wpd-dual.v2`): the v1 text rules, and no camera alias. They
// are used by the writers and the reader of the answers and by the code that
// makes the sentences. This header reads and writes nothing else.

#include "a0/phase0/experimental/wpd_camera_agent_protocol.hpp"

#include <cstddef>
#include <string_view>

namespace a0::phase0::experimental {

// True when the text has the form of a camera alias ("CAM-" and a letter, in any
// case). The sentences of the composite display say "the video on the right",
// not the alias (the alias is for logs, records and the pipe's own fields).
[[nodiscard]] inline bool WpdAgentV2TextMentionsCameraAlias(std::string_view text) {
    const auto lower = [&text](std::size_t at) {
        const char c = text[at];
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    };
    for (std::size_t index = 0; index + 4U < text.size(); ++index) {
        if (lower(index) == 'c' && lower(index + 1U) == 'a' && lower(index + 2U) == 'm' &&
            text[index + 3U] == '-' && wpd_agent_detail::IsAsciiLetter(text[index + 4U])) {
            return true;
        }
    }
    return false;
}

// A sentence of the composite display, the levels, the amounts and the reasons:
// the v1 text rules, and no camera alias. It is not empty unless `allow_empty`.
[[nodiscard]] inline bool IsWpdAgentV2DisplayText(std::string_view text, bool allow_empty = false) {
    if (text.empty()) return allow_empty;
    return IsValidWpdAgentText(text) && !WpdAgentV2TextMentionsCameraAlias(text);
}

// A sentence that must not be empty.
[[nodiscard]] inline bool IsWpdAgentV2NonEmptyText(std::string_view text) {
    return !text.empty() && IsWpdAgentV2DisplayText(text);
}

} // namespace a0::phase0::experimental
