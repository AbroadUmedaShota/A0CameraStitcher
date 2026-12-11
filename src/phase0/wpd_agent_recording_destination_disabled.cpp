#include "a0/phase0/experimental/wpd_agent_recording_destination.hpp"

namespace a0::phase0::experimental {

WpdAgentRecordingDestinationPreparation MakeWpdAgentRecordingDestinationPreparation(
    const HardwareProcessLease&, std::chrono::steady_clock::time_point, std::function<bool()>,
    std::function<std::string(IPortableDevice*)>, WpdAgentRecordingDestinationRegistration) {
    return {};
}

} // namespace a0::phase0::experimental
