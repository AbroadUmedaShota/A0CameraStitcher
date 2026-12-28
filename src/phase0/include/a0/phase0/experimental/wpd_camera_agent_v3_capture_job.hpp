#pragma once

#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/m2/experimental/rig_placement.hpp"
#include "a0/phase0/experimental/camera_hold.hpp"
#include "a0/phase0/experimental/mat_tilt_board.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

using WpdAgentStillClock = std::chrono::steady_clock;
inline constexpr std::chrono::seconds kWpdAgentStillCloseBudget{45};
// The number of capture properties that a pair capture reads from each body: the rows of kProductCaptureProperties
// (wpd_product_capture_gate.hpp), in its order. This header does not read the capture gate: the boundary of the recalibration
// (wpd_agent_recalibration.hpp) reads this header, and no translation unit of the Agent but its main may hold the gate.
// wpd_camera_agent_v3_capture.hpp reads both and holds the two equal.
inline constexpr std::size_t kWpdAgentCaptureSettingsCount = 11;
using WpdAgentCaptureSettingsValues =
    std::array<std::vector<unsigned char>, kWpdAgentCaptureSettingsCount>;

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

// WpdAgentCaptureSettingsPairAllowed, which reads the capture gate's table, is in wpd_camera_agent_v3_capture.hpp.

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

// What `live_seen` holds for a body whose Live View status was not read in this capture. The capture core holds this equal to the
// value its channels answer for "not read" (wpd_camera_agent_v3_capture.hpp).
inline constexpr std::uint8_t kWpdAgentLiveSeenNotRead{0xff};

struct WpdAgentStillCaptureControl {
    std::atomic<bool> stop_requested{false};
    std::atomic<bool> ending{false};
    std::atomic<bool> close_unconfirmed{false};
    std::atomic<WpdAgentV3CaptureStatus> stage{WpdAgentV3CaptureStatus::StoppingLive};
    // #466: for each registered body (the order of the request's aliases), whether anything that can change what the body reports (the
    // read of its notices, the shutter, the read of an image) was handed to its transport during this capture. Set by the channels just
    // before the command and kept here, outside the core, so that a capture that ended by an exception can still tell which bodies were
    // sent nothing. The capture clears both at its start.
    // `mutable`: the capture transaction takes the control by const reference and its channels need the address of these flags.
    mutable std::array<std::atomic<bool>, 2> command_sent{};
    // #426 (ADR-0044), a capture that borrows the open Live View sessions. For each registered body: the Live View status its channel
    // read last in this capture (kWpdAgentLiveSeenNotRead while none was read), and whether an exchange on the borrowed session failed
    // or stalled. The capture clears both at its start; the host reads them when it decides how the capture ended.
    mutable std::array<std::atomic<std::uint8_t>, 2> live_seen{{{kWpdAgentLiveSeenNotRead}, {kWpdAgentLiveSeenNotRead}}};
    mutable std::array<std::atomic<bool>, 2> live_fault{};
    // Set by the worker once the camera transaction of the capture is over and every borrowed session was given back: from here the
    // worker sends nothing more to a body, and the host may end the Live View sessions while the worker still composes.
    mutable std::atomic<bool> transaction_ended{false};
};

// What the host is told while it waits for the cameras before and after a capture.
//   Waiting   - not there yet.
//   Closed    - both Live View sessions are closed: a capture may open its own sessions (the way before #426), or the close that
//               follows a capture is over.
//   Failed    - the close failed.
//   Held      - (#426) both Live View workers are parked at a frame boundary with Live View still on: the sessions may be lent.
//   LiveEnded - (#426) Live View ended by itself while the capture waited for it: there is nothing to capture with and nothing to close.
enum class WpdAgentCaptureCloseProgress { Waiting, Closed, Failed, Held, LiveEnded };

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
    // #445: the base of the hand steps of a manual position (the live placement machine's hand base when the shot froze the view).
    // Empty for every other position. The result screen solves its hand amount on this base, as the live hand does.
    std::optional<a0::m2::experimental::RegisteredMapping> hand_base;
    // The placement of the two cameras that the composite is made with, fixed when the view froze: the placement itself, whether the condition
    // drawn is the provisional one (and N's SHA-256 then), and whether the record of the placement could not be read. Empty only for a setup that was
    // not made from a frozen view. The report of the capture carries it (NeedsPlacementInReport); every later step reads it from here, never from the session.
    std::optional<a0::m2::experimental::CompositePlacement> composite_placement;
    // No condition is loaded because none can be made for the placement of the frozen view (the condition's code layout-uncovered), not
    // because the condition could not be read: the result says so with the sentences of the placement (#464 M-9).
    bool placement_uncovered{false};
    // With placement_uncovered: the SHA-256 of the condition on disk (still the revision in force; it cannot be drawn at this placement). Empty
    // otherwise. Only the shot of a calibration reads it, to name the condition the shot belongs to; nothing is composed with it.
    std::string uncovered_condition_sha256;
};

// What a capture is for. Only `pair` is composed, photo-corrected and measured for the level when it is captured (AGENTS.md,
// ADR-0050 item (d)); the two calibration shots are ordinary pair captures otherwise. `calibration_decided` is never a shot: it labels the
// composite that the stage 4 desk makes after the person decides. `one_camera` shoots and saves with one body only: nothing is composed,
// corrected, measured, calibrated or output from it.
enum class WpdAgentCapturePurpose { pair, calibration_mat, calibration_drawing, calibration_decided, one_camera };
// Each answer below names every purpose in a switch with no default, so that a purpose added later is answered here on purpose and not by
// a fallback.
[[nodiscard]] constexpr bool ShouldComposeAtCapture(WpdAgentCapturePurpose purpose) {
    switch (purpose) {
    case WpdAgentCapturePurpose::pair: return true;
    case WpdAgentCapturePurpose::calibration_mat:
    case WpdAgentCapturePurpose::calibration_drawing:
    case WpdAgentCapturePurpose::calibration_decided:
    case WpdAgentCapturePurpose::one_camera: return false;
    }
    return false;
}
[[nodiscard]] constexpr bool ShouldMeasureTilt(WpdAgentCapturePurpose purpose) {
    switch (purpose) {
    case WpdAgentCapturePurpose::pair: return true;
    case WpdAgentCapturePurpose::calibration_mat:
    case WpdAgentCapturePurpose::calibration_drawing:
    case WpdAgentCapturePurpose::calibration_decided:
    case WpdAgentCapturePurpose::one_camera: return false;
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
    case WpdAgentCapturePurpose::calibration_decided:
    case WpdAgentCapturePurpose::one_camera: return false;
    }
    return false;
}
// Whether a capture of this purpose is a calibration shot (the stage 4 desk's mat or drawing shot, or the composite it decides). One answer
// for every place that must tell a calibration capture from the rest: a pair capture and a one-camera capture are not one. The fallback is
// true: a purpose that is not answered here is treated as a calibration shot, so that the calibration shot's end is still closed.
[[nodiscard]] constexpr bool IsCalibrationCapture(WpdAgentCapturePurpose purpose) {
    switch (purpose) {
    case WpdAgentCapturePurpose::pair:
    case WpdAgentCapturePurpose::one_camera: return false;
    case WpdAgentCapturePurpose::calibration_mat:
    case WpdAgentCapturePurpose::calibration_drawing:
    case WpdAgentCapturePurpose::calibration_decided: return true;
    }
    return true;
}
// Whether a capture of this purpose shoots with one body only.
[[nodiscard]] constexpr bool IsOneCameraCapture(WpdAgentCapturePurpose purpose) {
    switch (purpose) {
    case WpdAgentCapturePurpose::one_camera: return true;
    case WpdAgentCapturePurpose::pair:
    case WpdAgentCapturePurpose::calibration_mat:
    case WpdAgentCapturePurpose::calibration_drawing:
    case WpdAgentCapturePurpose::calibration_decided: return false;
    }
    return false;
}

// How a one-camera capture ended: the one image is saved and verified; not captured (no shutter was sent, or the shutter was sent and no
// image came, and the reasons say which); or uncertain (a shutter was sent and the outcome could not be told, so the camera may hold an image
// that the folder does not).
enum class WpdAgentOneCameraEnd { saved, not_captured, uncertain };
// #466: why the sentence of a one-camera capture that sent a shutter and has no original is the one of the hold decision's reason
// `no_original_unexplained` (a mark remains, the notices were read to their end and no fact of the capture names why): `silent` the body gave
// no answer that explains it, `focus_answered` it answered "out of focus" right after the shutter. `none` for every other end.
enum class WpdAgentNoOriginal { none, silent, focus_answered };
struct WpdAgentOneCameraShot {
    int target{-1};                                        // 0 = CAM-A, 1 = CAM-B; -1: none
    WpdAgentOneCameraEnd end{WpdAgentOneCameraEnd::not_captured};
    // #466: set when the shutter was acknowledged and the body is known to have made no photograph (the capture core's statement and the
    // hold records agreed that nothing is left). The result then says why and what to do. none for every other end.
    CaptureNoPhotograph no_photograph{CaptureNoPhotograph::none};
    // #466: set when the shutter was acknowledged, no original is in the folder and the mark of the target was kept because of what the Agent
    // remembers of that body (a silent failure that repeated). The result then says so and gives the steps of the hold. none otherwise.
    QuietHoldKept quiet_hold{QuietHoldKept::none};
    // #466: see WpdAgentNoOriginal. Set only when the shutter was acknowledged, no original is in the folder and a hold remains.
    WpdAgentNoOriginal no_original{WpdAgentNoOriginal::none};
};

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

// Whether the composite of a calibration's drawing pair keeps the condition that the shot was taken with although a condition v3 was read when
// the composing began (`used_condition`): the shot was taken under a provisional condition whose calibration was not used (the condition read is
// still the shot's parent), or the condition read is for another placement than the shot's. The setup is then the shot's own
// (DecidedComposeSetup), and the condition read is not the one the composite is made with. False when nothing was read or the setup has no
// placement.
[[nodiscard]] inline bool DecidedComposeKeepsShotCondition(const WpdAgentStillCaptureSetup& at_shot,
    const std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3>& used_condition) {
    if (!used_condition || !at_shot.composite_placement) return false;
    const auto& shot_placement = *at_shot.composite_placement;
    if (shot_placement.provisional && shot_placement.parent_condition_sha256 &&
        used_condition->file_sha256 == *shot_placement.parent_condition_sha256)
        return true;
    return !(a0::m2::experimental::PlacementOfCondition(used_condition->condition) == shot_placement.placement);
}

// The result of a calibration shot that failed: no composite and no image. The rows of the capture's end stay. It keeps the one choice
// that a v3 result must have (retake), so that the stage 3 state stays a v3 state; the answer to `calibration` shows it with no choice
// (wpd_camera_agent_v3_calibration.hpp: the calibration screen says what failed and the result screen of a pair capture is not offered).
inline void MakeCalibrationShotFailure(WpdAgentV3Result& result) {
    result.kind = WpdAgentV3ResultKind::None;
    result.images.clear();
    result.choices = {WpdAgentV3Choice::Retake};
    result.warnings.clear();
}

// ---- The remake of a saved composite from its two photos (#445) ----
// Where the hand amount of a result starts (the root): the position the capture's composite was made with, split into a base and the hand
// count that the position already had on it. One row of the table of design 3 each:
//   photo_corrected  the capture corrected the position from the photos: the corrected position, count 0, base after-capture
//   hand             the capture was given a position set by hand: that position's hand base and count, and its base source
//   confirmed        the capture was given a position not set by hand and composed with it: that position, count 0, its source
//   condition        the capture composed with the condition's own position (level g4): that position, count 0, base fixed-condition
enum class WpdAgentResultRootKind { photo_corrected, hand, confirmed, condition };
[[nodiscard]] constexpr std::string_view WpdAgentResultRootKindCode(WpdAgentResultRootKind kind) {
    switch (kind) {
    case WpdAgentResultRootKind::photo_corrected: return "photo-corrected";
    case WpdAgentResultRootKind::hand: return "hand";
    case WpdAgentResultRootKind::confirmed: return "confirmed";
    case WpdAgentResultRootKind::condition: return "condition";
    }
    return {};
}
struct WpdAgentResultRoot {
    WpdAgentResultRootKind kind{WpdAgentResultRootKind::confirmed};
    a0::m2::experimental::RegisteredMapping base;      // pose and surface, no layer 2
    a0::m2::experimental::HandCounts counts;           // the hand count of the capture's position on `base` (0 but for `hand`)
    // The source of `base`: never manual.
    a0::m2::experimental::ConfirmedPositionSource base_source{a0::m2::experimental::ConfirmedPositionSource::fixed_condition};
};

// How the remake of one version ended. saved: composed, saved and verified, and its result made. The others name what failed, in the words
// of the result screen (result_adjust_text::RemakeFailure): the saved photos or the capture's report are not what the capture recorded, no
// composite could be made of them, a record could not be written, or anything else.
enum class WpdAgentRemakeEnd { saved, prior_changed, composite_unavailable, write_failed, internal };
struct WpdAgentRemakeOutcome {
    WpdAgentRemakeEnd end{WpdAgentRemakeEnd::internal};
    std::optional<WpdAgentV3Result> result;            // saved only: the result of the version, with its revision
    std::optional<WpdAgentV3SeamView> seam_view;       // saved only, and only when the seam window can show the version
};
// What the making of the folder of a version and of its intent record came to. exists: the folder was there already and nothing was written.
enum class WpdAgentRemakePrepared { created, exists, failed };

// The originals of a shown composite, decoded once for the preview of a remake (#446); released with the last reference.
using WpdAgentPreviewSource = std::shared_ptr<const a0::m2::experimental::RemakePreviewSource>;

// The pixels of one crop of a preview as the session hands them to its JPEG encoder: four bytes per pixel in the order blue, green, red and
// one byte that is not read, rows one after the other (the layout of the live composite picture's frame). A type of its own, so that the
// session does not read the header of the live composite picture and, through it, the map of the live view.
struct WpdAgentPreviewCropPixels {
    std::uint32_t width{}, height{};
    std::vector<std::uint8_t> bytes;
};
// What the preview of one position drew: the rectangles asked for, in their order, before any encoding, and the numbers of the log.
struct WpdAgentPreviewDrawing {
    std::vector<a0::m2::render::BgrImage> regions;
    bool photo_correction_may_differ{false};
    a0::m2::experimental::RemakePreviewTimes times;
    std::uint32_t width{0};                            // the output raster of the source
    std::uint32_t height{0};
    std::uint64_t held_bytes{0};                       // the bytes the source's decoded originals hold
};

// What a pair capture leaves for remaking its composite from the two saved photos (#445). Set by the capture when it saved and verified its
// composite; empty for every other end and every other purpose. The session keeps it while the capture's result is shown. Nothing in it reads
// or sends anything to a camera.
struct WpdAgentRemakeBasis {
    std::string run_id;
    // The root of the hand amount. Empty: the hand adjustment is not offered for this composite (levels g1 to g3, a position set by hand without
    // its hand base, a position corrected from the photos without its record).
    std::optional<WpdAgentResultRoot> root;
    std::string condition_sha256;                      // the condition of the capture's report: a remake needs the same one in force
    // #471: the composite was made with the condition of a placement that has no calibration of its own (CompositePlacement::provisional).
    // No revision of that condition stands in the settings folder, so a position cannot be kept on it.
    bool provisional{false};
    std::string prior_report_sha256;                   // the SHA-256 of the capture's report (review/uncalibrated-review.json)
    std::optional<a0::m2::experimental::ConfirmedPosition> given;   // the position the capture was given (empty: none)
    // The condition the capture composed with: the check of a hand step runs on it.
    std::shared_ptr<const a0::m2::experimental::LoadedFixedCompositeConditionV3> condition;
    // Makes the folder of version `revision` (exclusively, through the record store) and then writes `intent` as state/revision-NNNN.json.
    std::function<WpdAgentRemakePrepared(record_store::ReviewRevisionNumber, const std::vector<unsigned char>& intent)> prepare;
    // Composes version `revision` into its folder from the two saved photos with `position`, by `deadline`, and verifies it. Called by a worker
    // of the session, after `prepare` gave created. Never throws.
    std::function<WpdAgentRemakeOutcome(record_store::ReviewRevisionNumber, const a0::m2::experimental::ConfirmedPosition& position,
        WpdAgentStillClock::time_point deadline)> compose;
    // The preview of a remake (#446): the same request the remake of `position` is composed with, with no output folder. Neither writes a
    // file, a folder or a record, and neither uses a camera. Called by a worker of the session; throw RemakePreviewUnavailable for a failure
    // of the preview and std::bad_alloc when memory ran out.
    // Reads, checks and decodes the two saved photos once.
    std::function<WpdAgentPreviewSource(const a0::m2::experimental::ConfirmedPosition& position)> load_preview;
    // Draws `rects` of the remake of `position` from `source` on `threads` threads (1..256).
    std::function<WpdAgentPreviewDrawing(const WpdAgentPreviewSource& source, const a0::m2::experimental::ConfirmedPosition& position,
        std::span<const a0::m2::experimental::RasterRect> rects, unsigned threads)> draw_preview;
};

// The position version `revision` is composed with (design 3): the total is the root's count and `delta`. A total of 0 is the root's base with
// the base's source (a hand position needs a count that is not 0). Any other total is a hand position: `solved` (the base solved for the total
// by the check of the hand step), the base's source and the total. The serial is the one of the position the capture was given (0: none) and
// the condition the report's. Throws std::out_of_range when the total leaves the range of the counts.
[[nodiscard]] inline a0::m2::experimental::ConfirmedPosition WpdAgentRemakePositionOf(const WpdAgentRemakeBasis& basis,
    const WpdAgentResultRoot& root, const a0::m2::experimental::HandCounts& delta, const a0::m2::experimental::RegisteredMapping& solved) {
    namespace m2 = a0::m2::experimental;
    const auto total = m2::AddHandCounts(root.counts, delta);
    m2::ConfirmedPosition position;
    position.serial = basis.given ? basis.given->serial : 0;
    position.condition_sha256 = basis.condition_sha256;
    if (total.IsZero()) {
        position.mapping = m2::RegisteredMapping{root.base.pose, root.base.surface, std::nullopt};
        position.source = root.base_source;
        return position;
    }
    position.mapping = m2::RegisteredMapping{solved.pose, solved.surface, std::nullopt};
    position.source = m2::ConfirmedPositionSource::manual;
    position.base_source = root.base_source;
    position.manual_entered = total;
    return position;
}

// The intent record of version `revision` (state/revision-NNNN.json, design 1.6 of the seams): written before the version is composed, never
// read by the Agent. UTF-8, no line end, the fields in this order; the numbers of the pose and the surface as a record writes them
// (FormatRecordNumber), the counts as integers of the smallest hand step (HandCounts). Schema v2: one count along or across the seam is
// 1 output px; in v1 it was 4. `shown_revision` is the version on the screen when the remake was pressed.
[[nodiscard]] inline std::string WpdAgentRevisionIntentText(const WpdAgentRemakeBasis& basis, const WpdAgentResultRoot& root,
    std::uint32_t revision, std::uint32_t shown_revision, const a0::m2::experimental::HandCounts& delta) {
    namespace m2 = a0::m2::experimental;
    const auto number = [](double value) { return m2::FormatRecordNumber(value); };
    const auto counts = [](const m2::HandCounts& c) {
        return "{\"seamDx\":" + std::to_string(c.seam_dx) + ",\"seamDy\":" + std::to_string(c.seam_dy) + ",\"rotation\":" +
            std::to_string(c.rotation) + "}";
    };
    const auto& pose = root.base.pose;
    const auto& surface = root.base.surface;
    std::string text = "{\"schema\":\"a0.wpd-result-revision.v2\",\"runId\":\"" + basis.run_id + "\",\"revision\":" + std::to_string(revision) +
        ",\"shownRevision\":" + std::to_string(shown_revision) + ",\"prior\":{\"path\":\"review/uncalibrated-review.json\",\"sha256\":\"" +
        basis.prior_report_sha256 + "\"},\"conditionSha256\":\"" + basis.condition_sha256 + "\",\"root\":{\"kind\":\"" +
        std::string(WpdAgentResultRootKindCode(root.kind)) + "\",\"baseSource\":\"" + std::string(m2::ConfirmedPositionSourceCode(root.base_source)) +
        "\",\"pose\":{\"rxDeg\":" + number(pose.rx_deg) + ",\"ryDeg\":" + number(pose.ry_deg) + ",\"rzDeg\":" + number(pose.rz_deg) +
        ",\"txMm\":" + number(pose.tx_mm) + ",\"tyMm\":" + number(pose.ty_mm) + ",\"tzPercent\":" + number(pose.tz_percent) +
        "},\"surface\":{\"h0Mm\":" + number(surface.h0_mm) + ",\"slopeX\":" + number(surface.slope_x) + ",\"slopeY\":" + number(surface.slope_y) +
        "}},\"counts\":{\"root\":" + counts(root.counts) + ",\"delta\":" + counts(delta) + ",\"total\":" +
        counts(m2::AddHandCounts(root.counts, delta)) + "}}";
    return text;
}

struct WpdAgentStillCaptureCompletion {
    WpdAgentV3Result result;
    std::optional<WpdAgentStillSettingsObservation> settings;
    bool may_restart{};
    // #458: a pair capture handed a shutter to the transport while the approval record did not match the settings that its preflight
    // read. The session then adds the settingsUnapproved row to the result. Always false for a one-camera capture.
    bool shot_without_approval{};
    // The two verified originals of a pair capture that was complete and published, for the tilt against the mat (display only). Empty for
    // every other end of a capture.
    std::vector<MatTiltSource> mat_tilt_sources;
    // The answer to seamView for the composite that this capture saved and verified (#351, #418), made once with the result. Empty for every
    // other end of a capture, and when the composite cannot be shown by the seam window. Memory only: nothing reads it from a file.
    std::optional<WpdAgentV3SeamView> seam_view;
    std::optional<record_store::RecordRun> run;                  // the run folder of the capture, when it was made (every purpose; M4's record)
    std::optional<WpdAgentCalibrationShot> calibration;          // set for the two calibration purposes only
    std::optional<WpdAgentOneCameraShot> one_camera;             // set for a one-camera capture only (which body, how it ended)
    // #445: what the remake of the composite needs; set only when a pair capture saved and verified its composite.
    std::optional<WpdAgentRemakeBasis> remake;
};

// Once a press freezes the displayed position, the worker owns the capture
// and hold session until completion. Only the host calls finish, before Live
// View can start again, so the frozen runtime is released on every outcome.
struct WpdAgentStillCaptureJob {
    std::function<WpdAgentStillCaptureCompletion(CameraHoldSession&, WpdAgentStillCaptureControl&)> run;
    std::function<void(const WpdAgentStillCaptureCompletion&)> finish;
    // #426 (ADR-0044). Both are empty when the build cannot lend its Live View sessions.
    // take_loan: called by the host, on its own thread, after the wait answered Held and right before `run` is started. It lends the
    // two parked sessions to this capture. False means that nothing is lent: the host then ends the hold and waits for the closed
    // sessions as before (the capture is never refused for this reason).
    // return_loan: gives back whatever is still lent. `run` does this itself on every way out; the host calls it only when `run` was
    // never started.
    std::function<bool()> take_loan;
    std::function<void()> return_loan;
};

} // namespace a0::phase0::experimental
