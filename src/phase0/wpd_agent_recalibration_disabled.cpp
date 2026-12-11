#include "a0/phase0/experimental/wpd_agent_recalibration.hpp"

namespace a0::phase0::experimental {

WpdAgentRecalibrationBoundary MakeWpdAgentRecalibration(
    const HardwareProcessLease&, const record_store::TrustedRecordRoot&, std::chrono::steady_clock::time_point, std::function<bool()>,
    std::function<void(std::string_view)>, WpdAgentRecalibrationCompose) {
    return {};
}

} // namespace a0::phase0::experimental
