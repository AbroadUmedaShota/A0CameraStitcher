#pragma once

#include "a0/phase0/experimental/camera_hold.hpp"
#include "a0/phase0/experimental/mat_tilt_board.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"
#include "a0/phase0/experimental/wpd_product_capture_gate.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

using WpdAgentStillClock = std::chrono::steady_clock;
inline constexpr std::chrono::seconds kWpdAgentStillCloseBudget{45};
using WpdAgentCaptureSettingsValues =
    std::array<std::vector<unsigned char>, kProductCaptureProperties.size()>;

// Capture diagnostics consist of fixed state tokens and registered aliases.
// A logger failure may never interrupt the camera transaction or its cleanup.
inline void LogWpdCapture(const std::function<void(std::string_view)>& log,
    std::initializer_list<std::pair<std::string_view, std::string_view>> fields) noexcept {
    if (!log) return;
    try {
        std::string line{"capture_pair"};
        for (const auto& [name, value] : fields) {
            line += ' ';
            line += name;
            line += '=';
            line += value;
        }
        log(line);
    } catch (...) {}
}

[[nodiscard]] inline bool WpdAgentCaptureSettingsPairAllowed(
    const WpdAgentCaptureSettingsValues& left, const WpdAgentCaptureSettingsValues& right) {
    for (std::size_t i = 0; i < kProductCaptureProperties.size(); ++i) {
        const auto code = kProductCaptureProperties[i].code;
        if (!ProductCapturePropertyDataAllowed(code, left[i]) || !ProductCapturePropertyDataAllowed(code, right[i])) return false;
        if (left[i] == right[i]) continue;
        switch (code) {
        case 0x500fu: // ISO
        case 0x500du: // Shutter speed
        case 0x5007u: // Aperture
        case 0x5005u: // White balance
        case 0x500bu: // Metering
            break;
        default:
            return false;
        }
    }
    return true;
}

namespace wpd_agent_capture_approval_detail {

inline void AppendValues(std::string& record, const WpdAgentCaptureSettingsValues& values) {
    record += '[';
    constexpr auto hex = "0123456789abcdef";
    // Both schemas use fixed property order and preserve every field's bytes and length.
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i != 0) record += ',';
        record += '"';
        for (const unsigned char byte : values[i]) {
            record += hex[byte >> 4];
            record += hex[byte & 0xfU];
        }
        record += '"';
    }
    record += ']';
}

} // namespace wpd_agent_capture_approval_detail

inline std::string WpdAgentCaptureApprovalRecord(std::string_view digest, const WpdAgentCaptureSettingsValues& values) {
    std::string record = "{\"schemaVersion\":\"a0.camera-agent.wpd-capture-approved-settings.v1\",\"mapSha256\":\"";
    record += digest;
    record += "\",\"values\":";
    wpd_agent_capture_approval_detail::AppendValues(record, values);
    record += '}';
    return record;
}

inline std::string WpdAgentCaptureApprovalRecord(std::string_view digest,
    const WpdAgentCaptureSettingsValues& left, const WpdAgentCaptureSettingsValues& right) {
    // Equal pairs continue to use their existing v1 approvals. A v2 approval binds each camera's values to its own side.
    if (left == right) return WpdAgentCaptureApprovalRecord(digest, left);
    std::string record = "{\"schemaVersion\":\"a0.camera-agent.wpd-capture-approved-settings.v2\",\"mapSha256\":\"";
    record += digest;
    record += "\",\"cameraAValues\":";
    wpd_agent_capture_approval_detail::AppendValues(record, left);
    record += ",\"cameraBValues\":";
    wpd_agent_capture_approval_detail::AppendValues(record, right);
    record += '}';
    return record;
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
    // The answer to seamView for the composite that this capture saved and verified (#351, #418), made once with the result. Empty for every
    // other end of a capture, and when the composite cannot be shown by the seam window. Memory only: nothing reads it from a file.
    std::optional<WpdAgentV3SeamView> seam_view;
};

// Once a press freezes the displayed position, the worker owns the capture
// and hold session until completion. Only the host calls finish, before Live
// View can start again, so the frozen runtime is released on every outcome.
struct WpdAgentStillCaptureJob {
    std::function<WpdAgentStillCaptureCompletion(CameraHoldSession&, WpdAgentStillCaptureControl&)> run;
    std::function<void(const WpdAgentStillCaptureCompletion&)> finish;
};

} // namespace a0::phase0::experimental
