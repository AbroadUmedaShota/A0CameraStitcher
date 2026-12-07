#pragma once

#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/phase0/experimental/camera_hold.hpp"
#include "a0/phase0/experimental/mat_tilt_board.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"
#include "a0/phase0/experimental/wpd_product_capture_gate.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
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

// The frozen view a capture is made with: the condition, the geometry of the drawn view and the position of that moment.
struct WpdAgentStillCaptureSetup {
    a0::m2::experimental::FixedCompositeSelection selection;
    a0::m2::experimental::PreviewReviewGeometry geometry;
    std::optional<a0::m2::experimental::ConfirmedPosition> position;
    // The Agent has the button "自動調整" (the stage 2 session was given the entrance of the estimate, #437): the registration rows of the
    // result say the development preview's sentences, which name the button. False: the sentences that do not name it.
    bool estimate_button{false};
};

// What a pair capture is for. Only `pair` is composed, photo-corrected and measured for the level when it is captured (AGENTS.md,
// ADR-0050 item (d)); the two calibration shots are ordinary pair captures otherwise. `calibration_decided` is never a shot: it labels the
// composite that the stage 4 desk makes after the person decides.
enum class WpdAgentCapturePurpose { pair, calibration_mat, calibration_drawing, calibration_decided };
// Each answer below names every purpose in a switch with no default, so that a purpose added later (a one-camera capture) is answered
// here on purpose and not by a fallback.
[[nodiscard]] constexpr bool ShouldComposeAtCapture(WpdAgentCapturePurpose purpose) {
    switch (purpose) {
    case WpdAgentCapturePurpose::pair: return true;
    case WpdAgentCapturePurpose::calibration_mat:
    case WpdAgentCapturePurpose::calibration_drawing:
    case WpdAgentCapturePurpose::calibration_decided: return false;
    }
    return false;
}
[[nodiscard]] constexpr bool ShouldMeasureTilt(WpdAgentCapturePurpose purpose) {
    switch (purpose) {
    case WpdAgentCapturePurpose::pair: return true;
    case WpdAgentCapturePurpose::calibration_mat:
    case WpdAgentCapturePurpose::calibration_drawing:
    case WpdAgentCapturePurpose::calibration_decided: return false;
    }
    return false;
}
// The verified report of a capture is given to the live view for a pair capture only, as the development preview does: its recalibration
// never moves the live view with a composite. A calibration shot is not composed when it is captured, and after a decision the position
// comes from the changed condition and the one estimate after it (AGENTS.md (c)), not from the decided composite.
[[nodiscard]] constexpr bool ShouldApplyVerifiedReview(WpdAgentCapturePurpose purpose) {
    switch (purpose) {
    case WpdAgentCapturePurpose::pair: return true;
    case WpdAgentCapturePurpose::calibration_mat:
    case WpdAgentCapturePurpose::calibration_drawing:
    case WpdAgentCapturePurpose::calibration_decided: return false;
    }
    return false;
}

// How a calibration shot ended: the flow's RecalibrationCaptureEnd, in this header's words.
enum class WpdAgentCalibrationShotEnd { complete, stopped_after_originals, failed };
struct WpdAgentVerifiedOriginal {
    std::string alias;
    std::filesystem::path path;
    std::string sha256;
    std::uintmax_t bytes{};
};
// The end of a calibration shot, for the stage 4 desk. `run` and `originals` are set for complete and stopped_after_originals.
struct WpdAgentCalibrationShot {
    WpdAgentCapturePurpose purpose{WpdAgentCapturePurpose::calibration_mat};
    WpdAgentCalibrationShotEnd end{WpdAgentCalibrationShotEnd::failed};
    std::optional<record_store::RecordRun> run;
    std::array<WpdAgentVerifiedOriginal, 2> originals;     // CAM-A, CAM-B
    std::string registration_digest;                       // the map the shot was admitted with
    std::string condition_sha256;                          // the condition of the frozen view (empty: none)
    WpdAgentStillCaptureSetup setup;                       // the frozen view of the shot (the decided composite starts from it)
    // What stood at the end of a shot that is stopped_after_originals: the composite of such a pair says the deadline as a pair capture does,
    // and the hold notice.
    bool past_deadline{};
    bool hold_up{};
};

// The result of a calibration shot that failed: no composite and no image. The rows of the capture's end stay. It keeps the one choice
// that a v3 result must have (retake), so that the stage 3 state stays a v3 state; the answer to `calibration` shows it with no choice
// (wpd_camera_agent_v3_calibration.hpp: the calibration screen says what failed and the result screen of a pair capture is not offered).
inline void MakeCalibrationShotFailure(WpdAgentV3Result& result) {
    result.kind = WpdAgentV3ResultKind::None;
    result.images.clear();
    result.choices = {WpdAgentV3Choice::Retake};
    result.warnings.clear();
}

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
    std::optional<record_store::RecordRun> run;                  // the run folder of the capture, when it was made (the calibration purposes only)
    std::optional<WpdAgentCalibrationShot> calibration;          // set for the two calibration purposes only
};

// Once a press freezes the displayed position, the worker owns the capture
// and hold session until completion. Only the host calls finish, before Live
// View can start again, so the frozen runtime is released on every outcome.
struct WpdAgentStillCaptureJob {
    std::function<WpdAgentStillCaptureCompletion(CameraHoldSession&, WpdAgentStillCaptureControl&)> run;
    std::function<void(const WpdAgentStillCaptureCompletion&)> finish;
};

} // namespace a0::phase0::experimental
