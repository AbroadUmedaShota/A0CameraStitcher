#pragma once

#include <functional>
#include <optional>

namespace a0::phase0::experimental {

enum class RecordingDestination { Card, CameraMemory, Unknown };
enum class RecordingDestinationSessionMode { Prepare, ReadOnly };
enum class RecordingDestinationPreparationStage { Preparation, Readback, Reconnect };
enum class RecordingDestinationPreparationStatus {
    InvalidBoundary,
    OpenFailed,
    LiveStateReadFailed,
    LiveActive,
    DestinationReadFailed,
    UnknownDestination,
    AlreadyCameraMemory,
    WriteUnsupported,
    WriteUnconfirmed,
    ReadbackMismatch,
    CloseUnconfirmed,
    Retained,
    ReturnedToCard,
    PreparedCameraMemory,
};

struct RecordingDestinationPreparationResult {
    RecordingDestinationPreparationStatus status{RecordingDestinationPreparationStatus::InvalidBoundary};
    RecordingDestinationPreparationStage stage{RecordingDestinationPreparationStage::Preparation};
    // The setter has been called. A failed reply may leave its effect unknown.
    bool write_attempted{};

    bool Ready() const noexcept {
        return status == RecordingDestinationPreparationStatus::AlreadyCameraMemory ||
            status == RecordingDestinationPreparationStatus::PreparedCameraMemory;
    }
};

struct RecordingDestinationPreparationPairResult {
    // A camera without a result has not been contacted by this operation.
    std::optional<RecordingDestinationPreparationResult> camera_a;
    std::optional<RecordingDestinationPreparationResult> camera_b;

    bool Ready() const noexcept {
        return camera_a && camera_a->Ready() && camera_b && camera_b->Ready();
    }
};

// The boundary owns an exclusive lease and binds both opens to the same registered
// camera. A read-only open must not grant the setter access to that session.
struct RecordingDestinationPreparationBoundary {
    std::function<bool(RecordingDestinationSessionMode)> open_verified;
    std::function<std::optional<bool>()> read_live_active;
    std::function<std::optional<RecordingDestination>()> read_destination;
    // Check that this session reports a writable property that admits camera memory.
    std::function<bool()> supports_camera_memory_write;
    // Send the fixed camera-memory value once and confirm completion of the write.
    std::function<bool()> set_camera_memory_once;
    // Called after every open attempt, even a refused or interrupted open.
    // Return true when the session is confirmed closed or was never opened.
    std::function<bool()> close;
};

namespace recording_destination_detail {

inline bool IsComplete(const RecordingDestinationPreparationBoundary& boundary) noexcept {
    return boundary.open_verified && boundary.read_live_active && boundary.read_destination &&
        boundary.supports_camera_memory_write && boundary.set_camera_memory_once && boundary.close;
}

inline std::optional<RecordingDestination> ReadKnownDestination(
    const RecordingDestinationPreparationBoundary& boundary,
    RecordingDestinationPreparationResult& result) {
    using Status = RecordingDestinationPreparationStatus;
    result.status = Status::DestinationReadFailed;
    const auto destination = boundary.read_destination();
    if (destination && *destination != RecordingDestination::Card && *destination != RecordingDestination::CameraMemory) {
        result.status = Status::UnknownDestination;
        return std::nullopt;
    }
    return destination;
}

inline bool ObserveSession(
    const RecordingDestinationPreparationBoundary& boundary,
    RecordingDestinationSessionMode mode,
    RecordingDestinationPreparationResult& result) {
    using Status = RecordingDestinationPreparationStatus;
    result.status = Status::OpenFailed;
    if (!boundary.open_verified(mode)) return false;

    result.status = Status::LiveStateReadFailed;
    const auto live_active = boundary.read_live_active();
    if (!live_active) return false;
    if (*live_active) {
        result.status = Status::LiveActive;
        return false;
    }

    const auto destination = ReadKnownDestination(boundary, result);
    if (!destination) return false;
    if (mode == RecordingDestinationSessionMode::ReadOnly) {
        result.status = *destination == RecordingDestination::CameraMemory ? Status::Retained : Status::ReturnedToCard;
        return false;
    }
    if (*destination == RecordingDestination::CameraMemory) {
        result.status = Status::AlreadyCameraMemory;
        return false;
    }

    result.status = Status::WriteUnsupported;
    if (!boundary.supports_camera_memory_write()) return false;

    result.status = Status::WriteUnconfirmed;
    result.write_attempted = true;
    if (!boundary.set_camera_memory_once()) return false;

    result.stage = RecordingDestinationPreparationStage::Readback;
    const auto readback = ReadKnownDestination(boundary, result);
    if (!readback) return false;
    if (*readback == RecordingDestination::CameraMemory) return true;
    result.status = Status::ReadbackMismatch;
    return false;
}

inline bool ObserveAndCloseSession(
    const RecordingDestinationPreparationBoundary& boundary,
    RecordingDestinationSessionMode mode,
    RecordingDestinationPreparationResult& result) noexcept {
    bool camera_memory_verified = false;
    try {
        camera_memory_verified = ObserveSession(boundary, mode, result);
    } catch (...) {
        // ObserveSession sets the failed operation's status before it calls the boundary.
    }
    try {
        if (boundary.close()) return camera_memory_verified;
    } catch (...) {
        // A close exception is not confirmation that the session ended.
    }
    result.status = RecordingDestinationPreparationStatus::CloseUnconfirmed;
    return false;
}

} // namespace recording_destination_detail

inline RecordingDestinationPreparationResult PrepareRecordingDestination(
    const RecordingDestinationPreparationBoundary& boundary) noexcept {
    RecordingDestinationPreparationResult result;
    if (recording_destination_detail::IsComplete(boundary) &&
        recording_destination_detail::ObserveAndCloseSession(boundary, RecordingDestinationSessionMode::Prepare, result)) {
        result.status = RecordingDestinationPreparationStatus::PreparedCameraMemory;
    }
    return result;
}

// The caller holds one exclusive lease across both boundaries and binds them to
// distinct registered CAM-A and CAM-B bodies before either open can be attempted.
inline RecordingDestinationPreparationPairResult PrepareRecordingDestinationPair(
    const RecordingDestinationPreparationBoundary& camera_a,
    const RecordingDestinationPreparationBoundary& camera_b) noexcept {
    RecordingDestinationPreparationPairResult result;
    if (!recording_destination_detail::IsComplete(camera_a)) result.camera_a.emplace();
    if (!recording_destination_detail::IsComplete(camera_b)) result.camera_b.emplace();
    if (result.camera_a || result.camera_b) return result;

    result.camera_b = PrepareRecordingDestination(camera_b);
    if (result.camera_b->Ready()) result.camera_a = PrepareRecordingDestination(camera_a);
    return result;
}

inline RecordingDestinationPreparationResult CheckRecordingDestinationRetention(
    const RecordingDestinationPreparationBoundary& boundary) noexcept {
    RecordingDestinationPreparationResult result;
    if (!recording_destination_detail::IsComplete(boundary)) return result;

    using recording_destination_detail::ObserveAndCloseSession;
    if (ObserveAndCloseSession(boundary, RecordingDestinationSessionMode::Prepare, result)) {
        result.stage = RecordingDestinationPreparationStage::Reconnect;
        ObserveAndCloseSession(boundary, RecordingDestinationSessionMode::ReadOnly, result);
    }
    return result;
}

} // namespace a0::phase0::experimental
