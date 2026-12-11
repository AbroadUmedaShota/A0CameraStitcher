#pragma once

#include "a0/phase0/experimental/camera_hold.hpp"
#include "a0/phase0/experimental/still_pair.hpp"

namespace a0::phase0::experimental {

inline const std::vector<std::string> kPreviewCaptureHoldAliases{"CAM-A", "CAM-B"};

[[nodiscard]] inline CameraHolds ReadPreviewCaptureHolds(CameraHoldSession& session,
    const record_store::HoldsLocation& location, std::string_view digest) {
    return ReadCameraHolds(session, location, kPreviewCaptureHoldAliases, digest);
}

[[nodiscard]] inline std::vector<CaptureHoldSignals> PreviewHoldFacts(const VerifiedStillPair& pair) {
    return {pair.holds.begin(), pair.holds.end()};
}

[[nodiscard]] inline std::vector<CaptureHoldSignals> PreviewHoldFacts(const VerifiedStillOriginal& original,
    std::size_t camera) {
    if (camera >= kPreviewCaptureHoldAliases.size()) throw std::invalid_argument("invalid preview capture side");
    std::vector<CaptureHoldSignals> facts;
    for (std::size_t index = 0; index < kPreviewCaptureHoldAliases.size(); ++index) {
        auto body = index == camera ? original.holds : CaptureHoldSignals{};
        body.alias = kPreviewCaptureHoldAliases[index];
        if (index == camera) {
            body.original_published_and_verified = original.published;
            body.authorized_import_incomplete = body.authorized_import_incomplete && !original.published;
        } else {
            body.shutter_not_sent = true;
            body.notification_read_complete = true;
        }
        facts.push_back(std::move(body));
    }
    return facts;
}

// The only camera entry is the callback that runs after both guards are durable. Returning the capture
// independently preserves verified originals when a subsequent hold finalization or notification fails.
template<class Result>
struct PreviewHeldCapture {
    HeldPairCaptureResult status{HeldPairCaptureResult::hold_record_unreadable};
    std::optional<Result> capture;
    CameraHolds holds;
};

template<class Capture, class Facts>
[[nodiscard]] auto RunPreviewHeldCapture(CameraHoldSession& session, const record_store::HoldsLocation& location,
    std::string_view digest, Capture&& capture, Facts&& facts, const HoldClearedCallback& on_cleared = {}) {
    PreviewHeldCapture<std::invoke_result_t<Capture&>> result;
    try {
        result.holds = ReadPreviewCaptureHolds(session, location, digest);
    } catch (...) {
        return result;
    }
    if (!result.holds.holds_readable) return result;
    if (!result.holds.holds.empty()) {
        result.status = HeldPairCaptureResult::camera_hold;
        return result;
    }
    try {
        result.status = RunHeldPairCapture(session, location, kPreviewCaptureHoldAliases, digest, [&] {
            result.capture = capture();
            return facts(*result.capture);
        }, [&](const HoldClearedEvent& event) {
            if (on_cleared) {
                try { on_cleared(event); } catch (...) {}
            }
        });
    } catch (...) {
        result.status = HeldPairCaptureResult::hold_finalization_failed;
    }
    try {
        result.holds = ReadPreviewCaptureHolds(session, location, digest);
    } catch (...) {
        result.holds = {};
        result.status = HeldPairCaptureResult::hold_finalization_failed;
    }
    return result;
}

} // namespace a0::phase0::experimental
