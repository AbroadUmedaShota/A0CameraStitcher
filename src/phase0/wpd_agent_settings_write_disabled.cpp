#include "a0/phase0/experimental/wpd_agent_settings_write.hpp"

namespace a0::phase0::experimental {

WpdAgentSettingsWriteBoundary MakeWpdAgentSettingsWrite(
    const HardwareProcessLease&, std::chrono::steady_clock::time_point, std::function<bool()>,
    std::function<std::string(IPortableDevice*)>, WpdAgentSettingsWriteRegistration, std::function<void(std::string_view)>) {
    return {};
}

} // namespace a0::phase0::experimental
