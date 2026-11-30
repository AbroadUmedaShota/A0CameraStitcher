#pragma once

// The rules for the sentences that the stage 2 Camera Agent sends to be shown
// (`a0.camera-agent.wpd-dual.v2`): the v1 text rules, and no camera alias. They
// are used by the writers and the reader of the answers and by the code that
// makes the sentences. This header reads and writes nothing else.

#include "a0/phase0/experimental/wpd_camera_agent_protocol.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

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

// ---------------------------------------------------------------------------
// Words for where a camera is
// ---------------------------------------------------------------------------

// What a word names: the camera (a row of the level list) or the video of the
// camera (the hand step of a movable camera).
enum class WpdAgentV2PositionWordKind { Camera, Video };

// The words for where one camera is, in the language of the screen, never naming
// an alias. `condition_order` is the registered aliases in the order the
// condition puts them from left to right, or null while no condition has been
// read. With a condition for two cameras the words say the side. Otherwise they
// say the place in the registered order and nothing about sides.
//
// The words of the level rows and the words of the movable cameras of a `state`
// are both made by this function, so that the two always agree. `hello` has no
// words: they change with the condition. Returns an empty string for an alias
// that is not registered; the builders refuse an empty word.
//
// The wording is provisional.
[[nodiscard]] inline std::string WpdAgentV2PositionWord(
    std::string_view alias, const std::vector<std::string>& registered_aliases,
    const std::vector<std::string>* condition_order, WpdAgentV2PositionWordKind kind) {
    const auto found = std::find(registered_aliases.begin(), registered_aliases.end(), alias);
    if (found == registered_aliases.end()) return {};
    const std::string noun =
        kind == WpdAgentV2PositionWordKind::Camera ? "\xE3\x81\xAE\xE3\x82\xAB\xE3\x83\xA1\xE3\x83\xA9"
                                                   : "\xE3\x81\xAE\xE6\x98\xA0\xE5\x83\x8F";
    const auto names_both = [&registered_aliases](const std::vector<std::string>& order) {
        return registered_aliases.size() == 2U && order.size() == 2U && order[0] != order[1] &&
               std::find(registered_aliases.begin(), registered_aliases.end(), order[0]) !=
                   registered_aliases.end() &&
               std::find(registered_aliases.begin(), registered_aliases.end(), order[1]) !=
                   registered_aliases.end();
    };
    if (condition_order != nullptr && names_both(*condition_order)) {
        // "left side" and "right side".
        return alias == (*condition_order)[0] ? "\xE5\xB7\xA6\xE5\x81\xB4" + noun
                                              : "\xE5\x8F\xB3\xE5\x81\xB4" + noun;
    }
    // "<n>th camera": the place in the registered order, nothing about sides.
    return std::to_string(static_cast<std::size_t>(found - registered_aliases.begin()) + 1U) +
           " \xE5\x8F\xB0\xE7\x9B\xAE" + noun;
}

} // namespace a0::phase0::experimental
