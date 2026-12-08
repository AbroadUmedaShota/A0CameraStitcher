#pragma once

// The compose of the drawing's pair that the Agent's main gives the calibration desk (MakeWpdAgentRecalibration in
// src/phase0/wpd_camera_agent_main.cpp): the same call of the capture's compose, with no verified_review. The tests build the desk without the
// main, so they give it here.
#include "a0/phase0/experimental/wpd_agent_recalibration.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_capture.hpp"

#include <optional>

namespace a0::phase0::experimental {

[[nodiscard]] inline WpdAgentRecalibrationCompose RecalibrationTestCompose() {
    return [](const WpdAgentCalibrationShot& shot, const std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3>& used,
               WpdAgentStillClock::time_point deadline, std::optional<WpdAgentV3SeamView>& seam_view) {
        WpdAgentStillCaptureBoundaries io;
        return ComposeCalibrationPair(shot, DecidedComposeSetup(shot.setup, used), deadline, io, seam_view);
    };
}

} // namespace a0::phase0::experimental
