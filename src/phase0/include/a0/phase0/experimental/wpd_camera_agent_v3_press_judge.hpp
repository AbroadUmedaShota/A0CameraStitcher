#pragma once

// The judgement of a press, for the stage 3 Camera Agent
// (`a0.camera-agent.wpd-dual.v3`). It holds the press id ledger, the rule for the
// reference camera, the one function that puts the checks after the form of the
// request in their order, and the order of the refusals of a CapturePair. The
// Agent judges a press by this function and by nothing else, so the order is
// written once here and the samples run through this code.
//
// Like the other headers of v3 it does not know a session. Whether a press is
// allowed in the state of the session, and with which code it is refused, is
// asked of the caller, and only after the checks before it have passed.

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

// The rule that a StepPosition never moves the reference camera, which is the
// first alias of the list `hello` returned (as in v2).
[[nodiscard]] inline std::optional<WpdAgentV3Rejection> WpdAgentV3StepTargetRejection(
    const WpdAgentV3Request& request, const std::vector<std::string>& registered_aliases) {
    if (request.operation != WpdAgentV3Operation::Press || request.press != WpdAgentV3Press::StepPosition) {
        return std::nullopt;
    }
    if (!registered_aliases.empty() && request.camera_alias == registered_aliases.front()) {
        return WpdAgentV3Rejection::CameraNotMovable;
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Press id ledger
// ---------------------------------------------------------------------------

// Remembers the press ids this Agent has accepted the form of, so that a second
// use is refused whatever the request id is. An id is remembered even when the
// press that carried it is then refused (a new id of the right form), so that
// sending the same request twice cannot give two different answers.
//
// Three tables, the first two as in v2:
//   - the control presses (StartLive, StopLive, CapturePair, ReturnToAutomatic,
//     ReleaseCameraHold, ApproveCaptureSettings, and the optional Recalibration,
//     whatever its action, and CaptureOne, which is refused with the codes of
//     CapturePair and is counted with it): at most
//     kWpdAgentV3ControlLedgerCapacity. When it is full a new press is refused
//     (fail closed), except a StopLive, which is not remembered but is still to
//     be judged, so that a full table never keeps the live or the shutters that
//     were not sent yet from being stopped.
//   - StepPosition and AutoAdjust: at most kWpdAgentV3StepLedgerCapacity, in a
//     table of their own. When it is full only these two are refused and
//     nothing is forgotten. AutoAdjust is here because a press of it while an
//     estimate runs is taken and does nothing: many of them must not fill the
//     control table that a capture and a start need. The optional AdjustResult (#445) is
//     here too: a step of the result screen is pressed as often as a step of the live.
//   - the focus presses (AutoFocus, FocusNear, FocusFar) and the optional
//     MoveAfArea, MoveAfAreaJoined and FocusAfterJoinedMove, which are refused with
//     the codes of the focus presses: at most
//     kWpdAgentV3FocusLedgerCapacity, in a table of their own, like
//     StepPosition. A focus press can be refused often (a frame in transfer,
//     a press that runs), and its refused ids must not fill the control table
//     and so refuse a capture or a start. When it is full only a focus press is
//     refused.
//   - the camera settings press (CameraSettings, optional): at most
//     kWpdAgentV3SettingsLedgerCapacity, in a table of its own. A pick is pressed
//     many times while the operator chooses values, and those ids must not fill
//     the control table that a capture and a start need. When it is full only a
//     settings press is refused.
// An id is single-use across the tables and across the kinds of press.
class WpdAgentV3PressLedger {
public:
    enum class Outcome {
        // New and remembered now.
        Fresh,
        // New, not remembered (the control table is full), and the press is a
        // StopLive: the caller still judges it.
        FreshNotRemembered,
        // Already remembered. Nothing changed.
        AlreadySeen,
        // The table of the press is full. Nothing was remembered (fail closed).
        TableFull,
        // Not a press id. Nothing was remembered.
        Invalid,
    };

    [[nodiscard]] Outcome Remember(WpdAgentV3Press press, std::string_view press_id) {
        if (!IsWpdAgentPressId(press_id)) return Outcome::Invalid;
        std::string key(press_id);
        if (control_.contains(key) || step_.contains(key) || focus_.contains(key) || settings_.contains(key)) {
            return Outcome::AlreadySeen;
        }
        if (press == WpdAgentV3Press::CameraSettings) {
            if (settings_.size() >= kWpdAgentV3SettingsLedgerCapacity) return Outcome::TableFull;
            settings_.insert(std::move(key));
            return Outcome::Fresh;
        }
        // AdjustResult (#445) is pressed as often as a step is, so its ids go in the table of the steps as well.
        if (press == WpdAgentV3Press::StepPosition || press == WpdAgentV3Press::AutoAdjust || press == WpdAgentV3Press::AdjustResult) {
            if (step_.size() >= kWpdAgentV3StepLedgerCapacity) return Outcome::TableFull;
            step_.insert(std::move(key));
            return Outcome::Fresh;
        }
        if (wpd_agent_v3_detail::IsFocusPress(press) || press == WpdAgentV3Press::MoveAfArea ||
            press == WpdAgentV3Press::MoveAfAreaJoined || press == WpdAgentV3Press::FocusAfterJoinedMove) {
            if (focus_.size() >= kWpdAgentV3FocusLedgerCapacity) return Outcome::TableFull;
            focus_.insert(std::move(key));
            return Outcome::Fresh;
        }
        // Every other press is a control press, the optional Recalibration and CaptureOne among them: its ids are few (one for each
        // button the operator presses) and a refused one must not be pressed again with the same id.
        if (control_.size() >= kWpdAgentV3ControlLedgerCapacity) {
            return press == WpdAgentV3Press::StopLive ? Outcome::FreshNotRemembered : Outcome::TableFull;
        }
        control_.insert(std::move(key));
        return Outcome::Fresh;
    }

    [[nodiscard]] std::size_t ControlSize() const noexcept { return control_.size(); }
    [[nodiscard]] std::size_t StepSize() const noexcept { return step_.size(); }
    [[nodiscard]] std::size_t FocusSize() const noexcept { return focus_.size(); }
    [[nodiscard]] std::size_t SettingsSize() const noexcept { return settings_.size(); }

private:
    std::unordered_set<std::string> control_;
    std::unordered_set<std::string> step_;
    std::unordered_set<std::string> focus_;
    std::unordered_set<std::string> settings_;
};

// ---------------------------------------------------------------------------
// The judgement of a press
// ---------------------------------------------------------------------------

struct WpdAgentV3PressJudgment {
    // The refusal to answer with, or empty when the press is accepted.
    std::optional<WpdAgentV3Rejection> rejection;
    // The code of a PressNotAllowed (there exactly when the rejection is
    // PressNotAllowed). It is one of the codes of the press.
    std::optional<WpdAgentV3PressCode> code;
    // What the ledger did with the press id.
    WpdAgentV3PressLedger::Outcome ledger_outcome{WpdAgentV3PressLedger::Outcome::Invalid};

    // True when the id is in the ledger now because of this judgement.
    [[nodiscard]] bool IdRemembered() const noexcept {
        return ledger_outcome == WpdAgentV3PressLedger::Outcome::Fresh;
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
template <typename RefusalNow>
    requires std::is_invocable_r_v<std::optional<WpdAgentV3PressCode>, RefusalNow&>
[[nodiscard]] WpdAgentV3PressJudgment WpdAgentV3JudgePress(
    const WpdAgentV3Request& request, WpdAgentV3PressLedger& ledger,
    const std::vector<std::string>& registered_aliases, RefusalNow&& refusal_now) {
    WpdAgentV3PressJudgment judgment;
    if (request.operation != WpdAgentV3Operation::Press) {
        judgment.rejection = WpdAgentV3Rejection::AgentFailure;
        return judgment;
    }
    if ((request.press == WpdAgentV3Press::StepPosition || wpd_agent_v3_detail::IsFocusPress(request.press) ||
         request.press == WpdAgentV3Press::MoveAfArea || request.press == WpdAgentV3Press::CaptureOne) &&
        std::find(registered_aliases.begin(), registered_aliases.end(), request.camera_alias) ==
            registered_aliases.end()) {
        judgment.rejection = WpdAgentV3Rejection::UnknownCameraAlias;
        return judgment;
    }
    judgment.ledger_outcome = ledger.Remember(request.press, request.press_id);
    switch (judgment.ledger_outcome) {
    case WpdAgentV3PressLedger::Outcome::AlreadySeen:
        judgment.rejection = WpdAgentV3Rejection::PressAlreadySeen;
        return judgment;
    case WpdAgentV3PressLedger::Outcome::TableFull:
        judgment.rejection = WpdAgentV3Rejection::PressIdTableFull;
        return judgment;
    case WpdAgentV3PressLedger::Outcome::Invalid:
        judgment.rejection = WpdAgentV3Rejection::InvalidPressId;
        return judgment;
    case WpdAgentV3PressLedger::Outcome::Fresh:
    case WpdAgentV3PressLedger::Outcome::FreshNotRemembered:
        break;
    }
    if (const std::optional<WpdAgentV3Rejection> target = WpdAgentV3StepTargetRejection(request, registered_aliases)) {
        judgment.rejection = *target;
        return judgment;
    }
    std::optional<WpdAgentV3PressCode> code;
    try {
        code = refusal_now();
    } catch (...) {
        judgment.rejection = WpdAgentV3Rejection::AgentFailure;
        return judgment;
    }
    if (!code.has_value()) return judgment;
    if (!IsWpdAgentV3PressCodeOf(request.press, *code)) {
        judgment.rejection = WpdAgentV3Rejection::AgentFailure;
        return judgment;
    }
    judgment.rejection = WpdAgentV3Rejection::PressNotAllowed;
    judgment.code = code;
    return judgment;
}

// The answer to a judged press: the press repeated when it is accepted, the
// refusal (with its code for PressNotAllowed) otherwise.
[[nodiscard]] inline std::string BuildWpdAgentV3PressAnswer(
    const WpdAgentV3Request& request, const WpdAgentV3PressJudgment& judgment) {
    if (!judgment.rejection.has_value()) {
        return BuildWpdAgentV3PressResponse(request.request_id, WpdAgentV3PressPayloadOf(request));
    }
    if (*judgment.rejection == WpdAgentV3Rejection::PressNotAllowed && judgment.code.has_value()) {
        return BuildWpdAgentV3PressNotAllowed(request.request_id, request.press, *judgment.code);
    }
    return BuildWpdAgentV3Rejection(*judgment.rejection, request.request_id);
}

// ---------------------------------------------------------------------------
// The refusal of a CapturePair
// ---------------------------------------------------------------------------

// What the session knows when a CapturePair is pressed. The settings are not
// here: a capture is not refused for them when it is pressed (they are read and
// checked in the capture's own preflight).
struct WpdAgentV3CapturePairFacts {
    bool capture_running{false};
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

// The code a CapturePair is refused with, in the document's order (provisional):
// captureRunning, holdRecordUnreadable, cameraHold, liveNotRunning,
// compositeNotReady, settingsWriteHold, seenSerialChanged. Nothing when it is
// allowed.
[[nodiscard]] constexpr std::optional<WpdAgentV3PressCode> WpdAgentV3CapturePairRefusal(
    const WpdAgentV3CapturePairFacts& facts) noexcept {
    if (facts.capture_running) return WpdAgentV3PressCode::CaptureRunning;
    if (facts.holds_unreadable) return WpdAgentV3PressCode::HoldRecordUnreadable;
    if (facts.hold_up) return WpdAgentV3PressCode::CameraHold;
    if (!facts.live_running) return WpdAgentV3PressCode::LiveNotRunning;
    if (!facts.composite_ready) return WpdAgentV3PressCode::CompositeNotReady;
    if (facts.settings_write_hold) return WpdAgentV3PressCode::SettingsWriteHold;
    if (!facts.seen_serial_matches) return WpdAgentV3PressCode::SeenSerialChanged;
    return std::nullopt;
}

} // namespace a0::phase0::experimental
