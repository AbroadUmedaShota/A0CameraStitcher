#pragma once

// The compose of the drawing's pair that the Agent's main gives the calibration desk (MakeWpdAgentRecalibration in
// src/phase0/wpd_camera_agent_main.cpp): the main passes ComposeDecidedCalibrationPair of the capture header, and so do the tests, which build
// the desk without the main.
#include "a0/phase0/experimental/wpd_agent_recalibration.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_capture.hpp"

namespace a0::phase0::experimental {

[[nodiscard]] inline WpdAgentRecalibrationCompose RecalibrationTestCompose() {
    return WpdAgentRecalibrationCompose{ComposeDecidedCalibrationPair};
}

} // namespace a0::phase0::experimental
