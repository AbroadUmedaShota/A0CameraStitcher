#include "a0/phase0/experimental/recording_destination_preparation.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <vector>

namespace {

using namespace a0::phase0::experimental;
using Destination = RecordingDestination;
using Mode = RecordingDestinationSessionMode;
using Stage = RecordingDestinationPreparationStage;
using Status = RecordingDestinationPreparationStatus;

enum class Action { OpenPrepare, OpenReadOnly, ReadLive, ReadDestination, CheckWriteSupport, Write, Close };

void Check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Fake {
    bool allow_open{true};
    bool allow_reopen{true};
    std::optional<bool> live_active{false};
    std::optional<bool> live_active_after_reopen{false};
    std::optional<Destination> original{Destination::Card};
    std::optional<Destination> readback{Destination::CameraMemory};
    std::optional<Destination> after_reopen{Destination::CameraMemory};
    bool write_supported{true};
    bool write_confirmed{true};
    bool close_confirmed{true};
    bool reopen_close_confirmed{true};
    std::optional<std::size_t> throw_on_call;
    std::vector<Action> actions;
    Mode mode{Mode::Prepare};
    bool opened{};
    bool write_attempted{};

    void Record(Action action) {
        actions.push_back(action);
        if (throw_on_call == actions.size()) throw std::runtime_error("synthetic connection failure");
    }

    RecordingDestinationPreparationBoundary Boundary() {
        return {
            .open_verified = [this](Mode open_mode) {
                Check(!opened, "a second session was opened before the first was closed");
                mode = open_mode;
                opened = mode == Mode::Prepare ? allow_open : allow_reopen;
                Record(mode == Mode::Prepare ? Action::OpenPrepare : Action::OpenReadOnly);
                return opened;
            },
            .read_live_active = [this] {
                Check(opened, "live state was read without a verified session");
                Record(Action::ReadLive);
                return mode == Mode::Prepare ? live_active : live_active_after_reopen;
            },
            .read_destination = [this] {
                Check(opened, "destination was read without a verified session");
                Record(Action::ReadDestination);
                if (mode == Mode::ReadOnly) return after_reopen;
                return write_attempted ? readback : original;
            },
            .supports_camera_memory_write = [this] {
                Check(opened && mode == Mode::Prepare, "write support was checked outside the preparation session");
                Record(Action::CheckWriteSupport);
                return write_supported;
            },
            .set_camera_memory_once = [this] {
                Check(opened && mode == Mode::Prepare && !write_attempted, "unexpected write or retry");
                write_attempted = true;
                Record(Action::Write);
                return write_confirmed;
            },
            .close = [this] {
                Record(Action::Close);
                const bool confirmed = mode == Mode::Prepare ? close_confirmed : reopen_close_confirmed;
                if (confirmed) opened = false;
                return confirmed;
            },
        };
    }
};

const std::vector<Action> kPrepareThenReconnect{
    Action::OpenPrepare, Action::ReadLive, Action::ReadDestination, Action::CheckWriteSupport,
    Action::Write, Action::ReadDestination, Action::Close,
    Action::OpenReadOnly, Action::ReadLive, Action::ReadDestination, Action::Close,
};

void VerifyWriteAndReconnect() {
    Fake fake;
    const auto result = CheckRecordingDestinationRetention(fake.Boundary());
    Check(result.status == Status::Retained && result.stage == Stage::Reconnect && result.write_attempted,
        "the change is retained only after a verified read-only reconnect");
    Check(fake.actions == kPrepareThenReconnect && !fake.opened,
        "the procedure writes once, reads back, closes, and observes a read-only session");

    fake = Fake{};
    fake.after_reopen = Destination::Card;
    const auto returned = CheckRecordingDestinationRetention(fake.Boundary());
    Check(returned.status == Status::ReturnedToCard && returned.stage == Stage::Reconnect && returned.write_attempted,
        "a return to card on reconnection is reported without another write");
    Check(fake.actions == kPrepareThenReconnect && !fake.opened, "the retention diagnosis is never retried");
}

void StopBeforeWrite(Fake fake, Status expected, const std::vector<Action>& expected_actions) {
    const auto result = CheckRecordingDestinationRetention(fake.Boundary());
    Check(result.status == expected && result.stage == Stage::Preparation && !result.write_attempted,
        "the preparation failure is reported before any write");
    Check(fake.actions == expected_actions && !fake.opened, "preparation stops at the failed check and closes");
}

void RejectUnsafePreparation() {
    const std::vector<Action> read_live{Action::OpenPrepare, Action::ReadLive, Action::Close};
    const std::vector<Action> read_destination{Action::OpenPrepare, Action::ReadLive, Action::ReadDestination, Action::Close};
    Fake fake;
    fake.allow_open = false;
    StopBeforeWrite(fake, Status::OpenFailed, {Action::OpenPrepare, Action::Close});

    fake = Fake{};
    fake.live_active = true;
    StopBeforeWrite(fake, Status::LiveActive, read_live);
    fake.live_active.reset();
    StopBeforeWrite(fake, Status::LiveStateReadFailed, read_live);

    fake = Fake{};
    fake.original.reset();
    StopBeforeWrite(fake, Status::DestinationReadFailed, read_destination);
    fake.original = Destination::Unknown;
    StopBeforeWrite(fake, Status::UnknownDestination, read_destination);
    fake.original = Destination::CameraMemory;
    StopBeforeWrite(fake, Status::AlreadyCameraMemory, read_destination);

    fake = Fake{};
    fake.write_supported = false;
    StopBeforeWrite(fake, Status::WriteUnsupported, {Action::OpenPrepare, Action::ReadLive,
        Action::ReadDestination, Action::CheckWriteSupport, Action::Close});

    auto invalid = fake.Boundary();
    invalid.close = {};
    const auto result = CheckRecordingDestinationRetention(invalid);
    Check(result.status == Status::InvalidBoundary && fake.actions.empty(), "a missing close callback prevents any open");
}

void StopBeforeReconnect(Fake fake, Stage stage, Status status) {
    const auto result = CheckRecordingDestinationRetention(fake.Boundary());
    Check(result.status == status && result.stage == stage && result.write_attempted,
        "failures after a write report the operation and preserve the attempt");
    Check(std::count(fake.actions.begin(), fake.actions.end(), Action::Write) == 1 &&
        std::count(fake.actions.begin(), fake.actions.end(), Action::Close) == 1 &&
        std::count(fake.actions.begin(), fake.actions.end(), Action::OpenReadOnly) == 0,
        "an unverified write, readback, or close cannot retry or reopen");
}

void StopOnUnconfirmedResult() {
    Fake fake;
    fake.write_confirmed = false;
    StopBeforeReconnect(fake, Stage::Preparation, Status::WriteUnconfirmed);

    fake = Fake{};
    fake.readback.reset();
    StopBeforeReconnect(fake, Stage::Readback, Status::DestinationReadFailed);
    fake.readback = Destination::Unknown;
    StopBeforeReconnect(fake, Stage::Readback, Status::UnknownDestination);
    fake.readback = Destination::Card;
    StopBeforeReconnect(fake, Stage::Readback, Status::ReadbackMismatch);

    fake = Fake{};
    fake.close_confirmed = false;
    StopBeforeReconnect(fake, Stage::Readback, Status::CloseUnconfirmed);
}

void VerifyExceptionAndReconnectStops() {
    Fake fake;
    fake.throw_on_call = 1;
    StopBeforeWrite(fake, Status::OpenFailed, {Action::OpenPrepare, Action::Close});
    fake.throw_on_call = 5;
    StopBeforeReconnect(fake, Stage::Preparation, Status::WriteUnconfirmed);
    fake.throw_on_call = 6;
    StopBeforeReconnect(fake, Stage::Readback, Status::DestinationReadFailed);
    fake.throw_on_call = 7;
    StopBeforeReconnect(fake, Stage::Readback, Status::CloseUnconfirmed);

    fake = Fake{};
    fake.allow_reopen = false;
    auto result = CheckRecordingDestinationRetention(fake.Boundary());
    Check(result.status == Status::OpenFailed && result.stage == Stage::Reconnect && !fake.opened,
        "a refused verified reconnect is closed and reported");
    Check(fake.actions.size() == 9 && fake.actions.back() == Action::Close, "reconnect refusal prevents further reads");

    fake = Fake{};
    fake.live_active_after_reopen = true;
    result = CheckRecordingDestinationRetention(fake.Boundary());
    Check(result.status == Status::LiveActive && result.stage == Stage::Reconnect && !fake.opened,
        "a camera that becomes live on reconnect cannot confirm retention");
    Check(fake.actions.size() == 10 && fake.actions.back() == Action::Close, "read-only session stops at live state");

    fake = Fake{};
    fake.reopen_close_confirmed = false;
    result = CheckRecordingDestinationRetention(fake.Boundary());
    Check(result.status == Status::CloseUnconfirmed && result.stage == Stage::Reconnect,
        "a read-only session with an unconfirmed close is not a successful diagnosis");
    Check(fake.actions == kPrepareThenReconnect, "an unconfirmed close is never retried");
}

} // namespace

int main() {
    try {
        VerifyWriteAndReconnect();
        RejectUnsafePreparation();
        StopOnUnconfirmedResult();
        VerifyExceptionAndReconnectStops();
    } catch (const std::exception& error) {
        std::cerr << "Recording destination preparation contracts: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
