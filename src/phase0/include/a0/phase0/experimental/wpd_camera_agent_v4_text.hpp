#pragma once

// The rules for the sentences that the stage 4 Camera Agent sends to be shown
// (`a0.camera-agent.wpd-dual.v4`). They are the rules of v3 (wpd_camera_agent_v3_text.hpp), which v4 does not change: the v1 text
// rules, a time or a date with one digit, the run id kept for its own field, and the camera alias only where the document lets a
// sentence name one (the sentences of a hold and of a camera failure). Every sentence of the calibration, of the refusal table and
// of the press table is a sentence that does not name a camera alias.
//
// The functions are here by their v4 names so that the codec of v4 does not name v3 for a rule that is its own. The sentences
// themselves are made by the caller (the shared text of the camera program); this header only says whether one may be sent.

#include "a0/phase0/experimental/wpd_camera_agent_v3_text.hpp"

#include <string_view>

namespace a0::phase0::experimental {

// A sentence that may name a camera alias (a hold or a camera failure). It is not empty unless `allow_empty`.
[[nodiscard]] inline bool IsWpdAgentV4Text(std::string_view text, bool allow_empty = false) {
    return IsWpdAgentV3Text(text, allow_empty);
}

// A sentence that does not name a camera alias. It is not empty unless `allow_empty`.
[[nodiscard]] inline bool IsWpdAgentV4DisplayText(std::string_view text, bool allow_empty = false) {
    return IsWpdAgentV3DisplayText(text, allow_empty);
}

} // namespace a0::phase0::experimental
