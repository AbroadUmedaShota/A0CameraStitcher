#pragma once

#include "a0/phase0/experimental/recording_destination_preparation.hpp"

#include <array>
#include <chrono>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>

struct IPortableDevice;

namespace a0::phase0 {
class HardwareProcessLease;

namespace experimental {

using WpdAgentRecordingDestinationPreparation = std::function<RecordingDestinationPreparationPairResult(
    std::string_view, std::stop_token, std::chrono::steady_clock::time_point)>;
using WpdAgentRecordingDestinationRegistration =
    std::function<std::optional<std::array<std::string, 2>>(std::string_view)>;

// The build selects the implementation of this factory. The standard Agent
// receives an empty callback and never links the recording destination port.
WpdAgentRecordingDestinationPreparation MakeWpdAgentRecordingDestinationPreparation(
    const HardwareProcessLease& lease, std::chrono::steady_clock::time_point expires,
    std::function<bool()> parent_alive, std::function<std::string(IPortableDevice*)> read_identity,
    WpdAgentRecordingDestinationRegistration read_registration);

} // namespace experimental
} // namespace a0::phase0
