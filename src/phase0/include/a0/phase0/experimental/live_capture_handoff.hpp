#pragma once
// What a pair capture and the live view hand each other (#437): the position the capture is given, taken from the grant of the live
// position machine, and the record of a verified report, given back to the live view. The development preview's window and the operator
// app's capture (the Camera Agent) both call these functions, so that the two do not keep copies that could differ.
// No window, camera, file or thread.
#include "a0/m2/experimental/capture_registration.hpp"
#include "a0/m2/experimental/confirmed_position.hpp"
#include "a0/phase0/experimental/fixed_composite_registration_text.hpp"
#include "a0/phase0/experimental/live_registration_runtime.hpp"

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>

namespace a0::phase0::experimental {

// The report's word for where a position came from: the same code as the live log's. A source that the report does not know is a mistake
// of the build (std::logic_error).
[[nodiscard]] inline a0::m2::experimental::ConfirmedPositionSource ConfirmedSourceOf(LivePlacementSource source) {
    const auto parsed = a0::m2::experimental::ParseConfirmedPositionSource(LivePlacementSourceCode(source));
    if (!parsed) throw std::logic_error("a position source that the report does not know");
    return *parsed;
}

// What a pair capture is given: the grant of the live position machine as the report's confirmed position (every field of the grant).
[[nodiscard]] inline a0::m2::experimental::ConfirmedPosition ConfirmedPositionOfGrant(const LivePlacementGrant& grant) {
    a0::m2::experimental::ConfirmedPosition position;
    position.mapping = grant.mapping;
    position.source = ConfirmedSourceOf(grant.source);
    position.serial = grant.serial;
    position.condition_sha256 = grant.condition_sha256;
    if (grant.base_source) position.base_source = ConfirmedSourceOf(*grant.base_source);
    position.manual_entered = grant.hand_entered;
    return position;
}

// What a capture's record gave the live view.
struct LiveCaptureHandoff {
    bool applied{false};                        // LiveRegistrationRuntime::ApplyCapture took it
    std::string level;                          // GeometryLevelCode of the record's level
    std::optional<std::uint64_t> given_serial;  // the serial of the position the capture was given
    std::optional<double> layer_two_max_px;     // LivePlacementLayerTwoMaxPx of the record's mapping
};

// The record of a verified report goes to the live view: ApplyCapture with the record's mapping and level, the given serial, and the
// seam difference of ConfirmedSeamDifferenceOf. `runtime` may be null (no live session): nothing is applied and the fields are still made.
// At the level confirmed the JPEG was made with P, and P, its source and its serial stay. At the level photo-corrected the JPEG was remade
// with a position corrected from the photos: the machine takes it only as LivePlacementMachine::CheckPhotoCorrection says (never over a
// position set by hand), it waits to be drawn, and P becomes it with the source after-capture once it is drawn. The runtime writes the
// lines of the live log; the caller writes its own line from the fields.
[[nodiscard]] inline LiveCaptureHandoff ApplyCaptureRecordToLive(LiveRegistrationRuntime* runtime,
    const a0::m2::experimental::SavedFixedCompositeRegistration& record) {
    namespace m2x = a0::m2::experimental;
    static_assert(m2x::GeometryLevelCode(m2x::GeometryLevel::confirmed) == kLiveCaptureConfirmedLevel);
    static_assert(m2x::GeometryLevelCode(m2x::GeometryLevel::photo_corrected) == kLiveCapturePhotoCorrectedLevel);
    const auto& capture = record.registration;
    LiveCaptureHandoff handoff;
    handoff.level = std::string(m2x::GeometryLevelCode(capture.level.level));
    if (capture.confirmed_position) handoff.given_serial = capture.confirmed_position->serial;
    handoff.layer_two_max_px = LivePlacementLayerTwoMaxPx(capture.level.mapping, capture.parallax.summary.max_shift_px);
    // The difference, the pitch of the JPEG's pixels and the estimate's range flag come from the one function that the record's own
    // sentence uses.
    const auto seam = ConfirmedSeamDifferenceOf(record);
    if (runtime) {
        handoff.applied = runtime->ApplyCapture(capture.level.mapping, handoff.level, record.condition_sha256, handoff.layer_two_max_px,
            handoff.given_serial, seam.px, seam.pitch_mm, seam.beyond_range);
    }
    return handoff;
}

} // namespace a0::phase0::experimental
