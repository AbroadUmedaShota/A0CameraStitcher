#pragma once
// The confirmation of the recalibration of camera B (#434; docs/design/recalibration-from-pair.md 2.8). Header only, no window and no camera.
// The types of a confirmation are here; the confirmation itself follows in the same file.
#include <cstdint>
#include <string>
#include <vector>

namespace a0::phase0::experimental {

struct RecalibrationConfirmOptions {
    // The person saw the warning of an unchecked calibration and decided to use it. Required for `usable_unverified`.
    bool acknowledge_unverified{false};
};
struct RecalibrationConfirmResult {
    bool written{};
    bool unverified{};                 // what was written (or would have been) is an unchecked calibration
    std::string reason;                // ASCII code of what stopped it; empty when written
    std::string message;               // UTF-8 Japanese, for the screen
    std::string revision_sha256;
    std::uint32_t sequence{};
    std::vector<std::string> log_lines;
};
}
