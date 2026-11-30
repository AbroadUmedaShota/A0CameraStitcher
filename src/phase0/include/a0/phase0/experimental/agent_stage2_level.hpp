#pragma once
// The level rows of the stage 2 Camera Agent: the body's level of each camera, from the header of the frames it received, worded by the part
// the development preview uses (d810_level_text.hpp), renewed at most once a second while it shows the same kind of value (LevelHoldStep, as
// the window does), and written to the pipe with the mark's spelling that the pipe agreement owns.
//
// The spelling of a mark belongs to the pipe agreement (WpdAgentV2LevelMarkName in wpd_camera_agent_protocol_v2.hpp). The part knows the
// meaning of a mark only; this header, read by the Agent alone, is the one place that writes one as the other.
//
// What this header does not hold: a window, a camera, a thread, a clock (the time is given), a file or an environment variable.
#include "a0/phase0/experimental/d810_level_average.hpp"
#include "a0/phase0/experimental/d810_level_text.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_protocol_v2.hpp"

#include <optional>

namespace a0::phase0::experimental {

// The mark of the pipe for a mark of the part.
[[nodiscard]] constexpr WpdAgentV2LevelMark WpdAgentV2LevelMarkOf(LevelTextMark mark) noexcept {
    switch (mark) {
    case LevelTextMark::none: return WpdAgentV2LevelMark::None;
    case LevelTextMark::collecting: return WpdAgentV2LevelMark::Collecting;
    case LevelTextMark::body_unverified: return WpdAgentV2LevelMark::BodyUnverified;
    }
    return WpdAgentV2LevelMark::None;
}

// What a host holds of one camera's level when it is asked: the newest sample (empty: none yet), when its frame arrived, whether the camera's
// Live View runs, and the samples of about the last two seconds.
struct AgentLevelInput {
    std::optional<D810LevelSample> newest;
    LevelClock::time_point received{};
    bool active{false};
    D810LevelHistory history;
};

// The row of one camera at `now`: the part's words, held for a second as the development preview holds them.
class AgentLevelRow {
public:
    [[nodiscard]] const D810LevelText& At(const AgentLevelInput& input, LevelClock::time_point now) {
        const auto fresh = D810LevelTextAt(input.newest, input.active, input.received, now, input.history);
        return LevelHoldStep(held_, fresh.kind, fresh, now);
    }

private:
    LevelHeld<D810LevelText> held_;
};

} // namespace a0::phase0::experimental
