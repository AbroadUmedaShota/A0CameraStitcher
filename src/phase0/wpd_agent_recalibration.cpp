// The one-button recalibration of the Agent (#351, #439): the desk of the calibration (wpd_agent_recalibration_desk.hpp) over the
// product's boundaries (wpd_agent_product_recalibration.hpp), behind the boundary of wpd_agent_recalibration.hpp. Built only in the
// dedicated build (A0_BUILD_WPD_CAMERA_AGENT_RECALIBRATION); the standard Agent builds wpd_agent_recalibration_disabled.cpp instead and has
// none of this.
//
// This file makes no sentence and decides nothing about the flow: the flow, its texts, the job, the confirmation and the reader of the mark
// are the shared parts the development window calls too. Here is only the choice of the product's boundaries for the desk. The unit reads no
// send port and none of the still capture: the host of the product's boundaries is the declaration of wpd_agent_product_still_host.hpp, and
// the compose of the drawing's pair is given by the Agent's main (WpdAgentRecalibrationCompose).
#include "a0/phase0/experimental/wpd_agent_product_recalibration.hpp"
#include "a0/phase0/experimental/wpd_agent_product_still_host.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration_over.hpp"
#include "a0/phase0/hardware_process_lease.hpp"

#include <utility>

namespace a0::phase0::experimental {

WpdAgentRecalibrationBoundary MakeWpdAgentRecalibration(
    const HardwareProcessLease& lease, const record_store::TrustedRecordRoot& records, std::chrono::steady_clock::time_point expires,
    std::function<bool()> parent_alive, std::function<void(std::string_view)> log, WpdAgentRecalibrationCompose compose_pair) {
    if (!lease.HeldByThisProcess() || !parent_alive || !log || !compose_pair) return {};
    const WpdAgentProductStillHost host{lease, expires, std::move(parent_alive), {}, std::move(log)};
    auto boundaries = MakeWpdAgentProductRecalibrationBoundaries(records, host);
    boundaries.compose_pair = std::move(compose_pair);
    return MakeWpdAgentRecalibrationOver(std::move(boundaries));
}

} // namespace a0::phase0::experimental
