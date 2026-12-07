#pragma once

// What the Agent's main gives the product's boundaries of the still capture (wpd_agent_product_still.hpp) and of the one-button recalibration
// (wpd_agent_product_recalibration.hpp). Declarations only: a header that takes the host reads neither the still port nor the camera through it,
// so the translation unit of the recalibration (src/phase0/wpd_agent_recalibration.cpp) holds no send port (tests/wpd_camera_agent_source_tests.cmake).
#include "a0/phase0/experimental/wpd_camera_agent_v3_capture_job.hpp"

#include <functional>
#include <string>
#include <string_view>

struct IPortableDevice;

namespace a0::phase0 {
class HardwareProcessLease;

namespace experimental {

// This is built while the existing host already owns its process-wide lease.
// The host must stay alive through StopAndClose, including any unsafe exit.
struct WpdAgentProductStillHost {
    const HardwareProcessLease& lease;
    WpdAgentStillClock::time_point expires;
    std::function<bool()> parent_alive;
    std::function<std::string(IPortableDevice*)> read_identity;
    std::function<void(std::string_view)> log;
};

} // namespace experimental
} // namespace a0::phase0
