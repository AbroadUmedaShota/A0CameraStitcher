#pragma once

// The judgement of a press, for the stage 4 Camera Agent
// (`a0.camera-agent.wpd-dual.v4`). It holds the press id ledger, the rule for the
// reference camera, the one function that puts the checks after the form of the
// request in their order, and the order of the refusals of a CapturePair. The
// Agent judges a press by this function and by nothing else, so the order is
// written once here.
//
// The ledger and the order of the checks are those of v3 and are not written
// again: the ledger of v4 holds the ledger of v3 (the five presses of the
// calibration are control presses, like every press but StepPosition). What is
// new is the type of the press and of the code, and the order of the refusals of
// a CapturePair, which has `calibrating` after `captureRunning`.
//
// Like the other headers of v4 it does not know a session. Whether a press is
// allowed in the state of the session, and with which code it is refused, is
// asked of the caller, and only after the checks before it have passed. The
// order of the refusals of the five presses of the calibration is the document's
// table, which the session (and the desk of the calibration) follow; the table
// of the codes of each press, in that order, is WpdAgentV4PressCodesOf.

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v4.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_press_judge.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

// The rule that a StepPosition never moves the reference camera, which is the
// first alias of the list `hello` returned (as in v2).
[[nodiscard]] inline std::optional<WpdAgentV4Rejection> WpdAgentV4StepTargetRejection(
    const WpdAgentV4Request& request, const std::vector<std::string>& registered_aliases) {
    if (request.operation != WpdAgentV4Operation::Press || request.press != WpdAgentV4Press::StepPosition) {
        return std::nullopt;
    }
    if (!registered_aliases.empty() && request.camera_alias == registered_aliases.front()) {
        return WpdAgentV4Rejection::CameraNotMovable;
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Press id ledger
// ---------------------------------------------------------------------------

// Remembers the press ids this Agent has accepted the form of, so that a second
// use is refused whatever the request id is. The two tables, their capacities and
// the rule for StopLive (not remembered when the table is full, still judged) are
// those of v3: the ledger of v3 does the work, and every press of v4 that is not
// a StepPosition is a control press there.
class WpdAgentV4PressLedger {
public:
    using Outcome = WpdAgentV3PressLedger::Outcome;

    [[nodiscard]] Outcome Remember(WpdAgentV4Press press, std::string_view press_id) {
        return ledger_.Remember(V3KindOf(press), press_id);
    }

    [[nodiscard]] std::size_t ControlSize() const noexcept { return ledger_.ControlSize(); }
    [[nodiscard]] std::size_t StepSize() const noexcept { return ledger_.StepSize(); }

private:
    // The table that a press is remembered in: the step table for StepPosition, and the control table for every other press.
    // StopLive keeps its own rule (not remembered when the table is full, and still judged).
    [[nodiscard]] static constexpr WpdAgentV3Press V3KindOf(WpdAgentV4Press press) noexcept {
        if (press == WpdAgentV4Press::StepPosition) return WpdAgentV3Press::StepPosition;
        if (press == WpdAgentV4Press::StopLive) return WpdAgentV3Press::StopLive;
        return WpdAgentV3Press::CapturePair;
    }

    WpdAgentV3PressLedger ledger_;
};

// ---------------------------------------------------------------------------
// The judgement of a press
// ---------------------------------------------------------------------------

struct WpdAgentV4PressJudgment {
    // The refusal to answer with, or empty when the press is accepted.
    std::optional<WpdAgentV4Rejection> rejection;
    // The code of a PressNotAllowed (there exactly when the rejection is
    // PressNotAllowed). It is one of the codes of the press.
    std::optional<WpdAgentV4PressCode> code;
    // What the ledger did with the press id.
    WpdAgentV4PressLedger::Outcome ledger_outcome{WpdAgentV4PressLedger::Outcome::Invalid};

    // True when the id is in the ledger now because of this judgement.
    [[nodiscard]] bool IdRemembered() const noexcept {
        return ledger_outcome == WpdAgentV4PressLedger::Outcome::Fresh;
    }
};

// Judges one press whose request has been read without a refusal. The checks are
// made in this order, and the first that fails gives the refusal:
// Before these, a hand step must name a camera of `registered_aliases`
// (UnknownCameraAlias, nothing remembered).
//   1. the press id ledger: PressAlreadySeen, PressIdTableFull, InvalidPressId.
//   2. the reference camera is not moved: CameraNotMovable.
//   3. `refusal_now()`: the session's own rule, asked only when 1 and 2 have
//      passed. It returns the code of the refusal, or nothing when the press is
//      allowed now. PressNotAllowed with that code. A code that is not one of the
//      codes of the press is refused with AgentFailure (a refusal with a code
//      the client must refuse is never sent).
// `refusal_now` is called at most once. If it throws, the press is refused with
// AgentFailure (the id stays remembered). A request that is not a press is
// refused with AgentFailure and nothing is remembered.
// For one of the five presses of the calibration, `refusal_now` returns the first
// code that holds in the order of the table of the press (WpdAgentV4PressCodesOf).
// A refusal that changes the state of the calibration (conditionChanged and
// registrationChanged of RecalibrationShoot) makes that change in the session,
// after this function has answered.
template <typename RefusalNow>
    requires std::is_invocable_r_v<std::optional<WpdAgentV4PressCode>, RefusalNow&>
[[nodiscard]] WpdAgentV4PressJudgment WpdAgentV4JudgePress(
    const WpdAgentV4Request& request, WpdAgentV4PressLedger& ledger,
    const std::vector<std::string>& registered_aliases, RefusalNow&& refusal_now) {
    WpdAgentV4PressJudgment judgment;
    if (request.operation != WpdAgentV4Operation::Press) {
        judgment.rejection = WpdAgentV4Rejection::AgentFailure;
        return judgment;
    }
    if (request.press == WpdAgentV4Press::StepPosition &&
        std::find(registered_aliases.begin(), registered_aliases.end(), request.camera_alias) ==
            registered_aliases.end()) {
        judgment.rejection = WpdAgentV4Rejection::UnknownCameraAlias;
        return judgment;
    }
    judgment.ledger_outcome = ledger.Remember(request.press, request.press_id);
    switch (judgment.ledger_outcome) {
    case WpdAgentV4PressLedger::Outcome::AlreadySeen:
        judgment.rejection = WpdAgentV4Rejection::PressAlreadySeen;
        return judgment;
    case WpdAgentV4PressLedger::Outcome::TableFull:
        judgment.rejection = WpdAgentV4Rejection::PressIdTableFull;
        return judgment;
    case WpdAgentV4PressLedger::Outcome::Invalid:
        judgment.rejection = WpdAgentV4Rejection::InvalidPressId;
        return judgment;
    case WpdAgentV4PressLedger::Outcome::Fresh:
    case WpdAgentV4PressLedger::Outcome::FreshNotRemembered:
        break;
    }
    if (const std::optional<WpdAgentV4Rejection> target = WpdAgentV4StepTargetRejection(request, registered_aliases)) {
        judgment.rejection = *target;
        return judgment;
    }
    std::optional<WpdAgentV4PressCode> code;
    try {
        code = refusal_now();
    } catch (...) {
        judgment.rejection = WpdAgentV4Rejection::AgentFailure;
        return judgment;
    }
    if (!code.has_value()) return judgment;
    if (!IsWpdAgentV4PressCodeOf(request.press, *code)) {
        judgment.rejection = WpdAgentV4Rejection::AgentFailure;
        return judgment;
    }
    judgment.rejection = WpdAgentV4Rejection::PressNotAllowed;
    judgment.code = code;
    return judgment;
}

// The answer to a judged press: the press repeated when it is accepted, the
// refusal (with its code for PressNotAllowed) otherwise.
[[nodiscard]] inline std::string BuildWpdAgentV4PressAnswer(
    const WpdAgentV4Request& request, const WpdAgentV4PressJudgment& judgment) {
    if (!judgment.rejection.has_value()) {
        return BuildWpdAgentV4PressResponse(request.request_id, WpdAgentV4PressPayloadOf(request));
    }
    if (*judgment.rejection == WpdAgentV4Rejection::PressNotAllowed && judgment.code.has_value()) {
        return BuildWpdAgentV4PressNotAllowed(request.request_id, request.press, *judgment.code);
    }
    return BuildWpdAgentV4Rejection(*judgment.rejection, request.request_id);
}

// ---------------------------------------------------------------------------
// The refusal of a CapturePair
// ---------------------------------------------------------------------------

// What the session knows when a CapturePair is pressed. The settings are not
// here: a capture is not refused for them when it is pressed (they are read and
// checked in the capture's own preflight).
struct WpdAgentV4CapturePairFacts {
    bool capture_running{false};
    // The calibration is open (its step is not idle).
    bool calibrating{false};
    // The place of the holds cannot be read (holdsReadable false).
    bool holds_unreadable{false};
    // At least one hold is up.
    bool hold_up{false};
    bool live_running{false};
    // Both cameras have a new frame, and the composite is drawn at the present
    // position when a composite condition is read. Kept true when no condition
    // is read or it cannot be read: that is not a reason to refuse.
    bool composite_ready{false};
    // The hold of the settings write of the development window is in effect.
    bool settings_write_hold{false};
    // The seenSerial of the press equals the serial of the placement now.
    bool seen_serial_matches{false};
};

// The code a CapturePair is refused with, in the order of the document's table (provisional):
// captureRunning, calibrating, holdRecordUnreadable, cameraHold, liveNotRunning,
// compositeNotReady, settingsWriteHold, seenSerialChanged. Nothing when it is
// allowed.
[[nodiscard]] constexpr std::optional<WpdAgentV4PressCode> WpdAgentV4CapturePairRefusal(
    const WpdAgentV4CapturePairFacts& facts) noexcept {
    if (facts.capture_running) return WpdAgentV4PressCode::CaptureRunning;
    if (facts.calibrating) return WpdAgentV4PressCode::Calibrating;
    if (facts.holds_unreadable) return WpdAgentV4PressCode::HoldRecordUnreadable;
    if (facts.hold_up) return WpdAgentV4PressCode::CameraHold;
    if (!facts.live_running) return WpdAgentV4PressCode::LiveNotRunning;
    if (!facts.composite_ready) return WpdAgentV4PressCode::CompositeNotReady;
    if (facts.settings_write_hold) return WpdAgentV4PressCode::SettingsWriteHold;
    if (!facts.seen_serial_matches) return WpdAgentV4PressCode::SeenSerialChanged;
    return std::nullopt;
}

} // namespace a0::phase0::experimental
