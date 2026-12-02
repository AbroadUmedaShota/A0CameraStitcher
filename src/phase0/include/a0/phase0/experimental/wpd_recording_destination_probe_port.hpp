#pragma once

#if !defined(A0_ENABLE_WPD_RECORDING_DESTINATION_PROBE)
#error "The recording-destination probe is only for its optional development target"
#endif

#include "a0/phase0/experimental/wpd_recording_destination_port.hpp"
#include "a0/phase0/experimental/wpd_settings_read.hpp"

namespace a0::phase0::experimental {

using WpdRecordingDestinationProbePort = WpdRecordingDestinationPort;

} // namespace a0::phase0::experimental
