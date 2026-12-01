#pragma once

#include "a0/phase0/experimental/camera_hold.hpp"
#include "a0/phase0/experimental/mat_tilt_board.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"
#include "a0/phase0/experimental/wpd_product_capture_gate.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace a0::phase0::experimental {

using WpdAgentStillClock = std::chrono::steady_clock;
inline constexpr std::chrono::seconds kWpdAgentStillCloseBudget{45};
using WpdAgentCaptureSettingsValues =
    std::array<std::vector<unsigned char>, kProductCaptureProperties.size()>;

inline std::string WpdAgentCaptureApprovalRecord(std::string_view digest, const WpdAgentCaptureSettingsValues& values) {
    std::string record = "{\"schemaVersion\":\"a0.camera-agent.wpd-capture-approved-settings.v1\",\"mapSha256\":\"";
    record += digest;
    record += "\",\"values\":[";
    constexpr auto hex = "0123456789abcdef";
    // The v1 schema uses the fixed capture-property order. Exact bytes include each field's length.
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i != 0) record += ',';
        record += '"';
        for (const unsigned char byte : values[i]) {
            record += hex[byte >> 4];
            record += hex[byte & 0xfU];
        }
        record += '"';
    }
    return record + "]}";
}

struct WpdAgentStillCaptureControl {
    std::atomic<bool> stop_requested{false};
    std::atomic<bool> ending{false};
    std::atomic<bool> close_unconfirmed{false};
    std::atomic<WpdAgentV3CaptureStatus> stage{WpdAgentV3CaptureStatus::StoppingLive};
};

enum class WpdAgentCaptureCloseProgress { Waiting, Closed, Failed };

struct WpdAgentStillSettingsObservation {
    std::string digest;
    std::array<WpdAgentCaptureSettingsValues, 2> bodies;
};

struct WpdAgentStillCaptureCompletion {
    WpdAgentV3Result result;
    std::optional<WpdAgentStillSettingsObservation> settings;
    bool may_restart{};
    // The two verified originals of a pair capture that was complete and published, for the tilt against the mat (display only). Empty for
    // every other end of a capture.
    std::vector<MatTiltSource> mat_tilt_sources;
};

// Once a press freezes the displayed position, the worker owns the capture
// and hold session until completion. Only the host calls finish, before Live
// View can start again, so the frozen runtime is released on every outcome.
struct WpdAgentStillCaptureJob {
    std::function<WpdAgentStillCaptureCompletion(CameraHoldSession&, WpdAgentStillCaptureControl&)> run;
    std::function<void(const WpdAgentStillCaptureCompletion&)> finish;
};

} // namespace a0::phase0::experimental
