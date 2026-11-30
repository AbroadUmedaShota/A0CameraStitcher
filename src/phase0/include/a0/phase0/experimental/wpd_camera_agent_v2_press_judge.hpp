#pragma once

// The judgement of a press, for the stage 2 Camera Agent
// (`a0.camera-agent.wpd-dual.v2`). It holds the press id ledger, the rule for the
// reference camera, and the one function that puts the checks after the form of
// the request in their order. The Agent judges a press by this function and by
// nothing else, so the order is written once here and the samples run through
// this code.
//
// Like the other headers of v2 it does not know a session. Whether a press is
// allowed in the state of the session is asked of the caller, and only after the
// checks before it have passed.

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v2.hpp"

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
// first alias of the list `hello` returned. It belongs to the same step of the
// evaluation order as the press id ledger (the id is remembered either way), so
// the caller asks it after the ledger and before the session's own rule.
[[nodiscard]] inline std::optional<WpdAgentV2Rejection> WpdAgentV2StepTargetRejection(
    const WpdAgentV2Request& request, const std::vector<std::string>& registered_aliases) {
    if (request.operation != WpdAgentV2Operation::Press ||
        request.press != WpdAgentV2Press::StepPosition) {
        return std::nullopt;
    }
    if (!registered_aliases.empty() && request.camera_alias == registered_aliases.front()) {
        return WpdAgentV2Rejection::CameraNotMovable;
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Press id ledger
// ---------------------------------------------------------------------------

// Remembers the press ids this Agent has accepted the form of, so that a second
// use is refused whatever the request id is. The caller asks it after the form
// of the request is known to be right and before it judges whether the press is
// allowed: an id is remembered even when the press that carried it is then
// refused, so that sending the same request twice cannot give two different
// answers.
//
// Two tables, because the two kinds of press have different failure costs:
//   - StartLive and StopLive ids: at most kWpdAgentV2ControlLedgerCapacity. When
//     the table is full a StartLive is refused (fail closed), and a StopLive is
//     not remembered but is still to be judged by the caller, so that a full
//     table never keeps the live from being stopped. Stopping twice does no harm.
//   - StepPosition ids: at most kWpdAgentV2StepLedgerCapacity, in a table that
//     StartLive and StopLive do not use. When it is full a StepPosition is
//     refused (PressIdTableFull) and nothing is forgotten: an id that was
//     dropped could be sent again and take effect once more. A full step table
//     leaves the control presses alone.
// An id is single-use across both tables and across the kinds of press.
class WpdAgentV2PressLedger {
public:
    enum class Outcome {
        // New and remembered now.
        Fresh,
        // New, not remembered (the control table is full), and the press is a
        // StopLive: the caller still judges it.
        FreshNotRemembered,
        // Already remembered. Nothing changed.
        AlreadySeen,
        // The table of the press is full: the control table for a StartLive, the
        // step table for a StepPosition. Nothing was remembered (fail closed).
        TableFull,
        // Not a press id. Nothing was remembered.
        Invalid,
    };

    [[nodiscard]] Outcome Remember(WpdAgentV2Press press, std::string_view press_id) {
        if (!IsWpdAgentPressId(press_id)) return Outcome::Invalid;
        std::string key(press_id);
        if (control_.contains(key) || step_.contains(key)) return Outcome::AlreadySeen;
        if (press == WpdAgentV2Press::StepPosition) {
            if (step_.size() >= kWpdAgentV2StepLedgerCapacity) return Outcome::TableFull;
            step_.insert(std::move(key));
            return Outcome::Fresh;
        }
        if (control_.size() >= kWpdAgentV2ControlLedgerCapacity) {
            return press == WpdAgentV2Press::StopLive ? Outcome::FreshNotRemembered
                                                      : Outcome::TableFull;
        }
        control_.insert(std::move(key));
        return Outcome::Fresh;
    }

    [[nodiscard]] std::size_t ControlSize() const noexcept { return control_.size(); }
    [[nodiscard]] std::size_t StepSize() const noexcept { return step_.size(); }

private:
    std::unordered_set<std::string> control_;
    std::unordered_set<std::string> step_;
};

// ---------------------------------------------------------------------------
// The judgement of a press
// ---------------------------------------------------------------------------

struct WpdAgentV2PressJudgment {
    // The refusal to answer with, or empty when the press is accepted.
    std::optional<WpdAgentV2Rejection> rejection;
    // What the ledger did with the press id. `FreshNotRemembered` is an accepted
    // StopLive whose id was not kept because the control table is full: the
    // caller writes that to its log with a code.
    WpdAgentV2PressLedger::Outcome ledger_outcome{WpdAgentV2PressLedger::Outcome::Invalid};

    // True when the id is in the ledger now because of this judgement.
    [[nodiscard]] bool IdRemembered() const noexcept {
        return ledger_outcome == WpdAgentV2PressLedger::Outcome::Fresh;
    }
};

// Judges one press whose request has been read without a refusal. The checks are
// made in this order, and the first that fails gives the refusal:
// Before these, a hand step must name a camera of `registered_aliases`: when
// the list is empty or does not hold the camera, the press is refused with
// UnknownCameraAlias and nothing is remembered, so that a list that is not the
// one `hello` returned cannot make the reference-camera rule be skipped.
//   1. the press id ledger: PressAlreadySeen, PressIdTableFull, InvalidPressId.
//      The id is remembered here, so it stays remembered when a later check
//      refuses the press.
//   2. the reference camera is not moved: CameraNotMovable.
//   3. `press_allowed_now()`: whether the session allows this press now, asked
//      only when 1 and 2 have passed. PressNotAllowed when it returns false.
// `press_allowed_now` is the session's own rule; it is called at most once and
// its answer is not stored. If it throws, the press is refused with AgentFailure
// (the id stays remembered). A request that is not a press is refused with
// AgentFailure (the other operations are judged by the caller) and nothing is
// remembered.
template <typename PressAllowedNow>
    requires std::is_invocable_r_v<bool, PressAllowedNow&>
[[nodiscard]] WpdAgentV2PressJudgment WpdAgentV2JudgePress(
    const WpdAgentV2Request& request, WpdAgentV2PressLedger& ledger,
    const std::vector<std::string>& registered_aliases, PressAllowedNow&& press_allowed_now) {
    WpdAgentV2PressJudgment judgment;
    if (request.operation != WpdAgentV2Operation::Press) {
        judgment.rejection = WpdAgentV2Rejection::AgentFailure;
        return judgment;
    }
    if (request.press == WpdAgentV2Press::StepPosition &&
        std::find(registered_aliases.begin(), registered_aliases.end(), request.camera_alias) ==
            registered_aliases.end()) {
        judgment.rejection = WpdAgentV2Rejection::UnknownCameraAlias;
        return judgment;
    }
    judgment.ledger_outcome = ledger.Remember(request.press, request.press_id);
    switch (judgment.ledger_outcome) {
    case WpdAgentV2PressLedger::Outcome::AlreadySeen:
        judgment.rejection = WpdAgentV2Rejection::PressAlreadySeen;
        return judgment;
    case WpdAgentV2PressLedger::Outcome::TableFull:
        judgment.rejection = WpdAgentV2Rejection::PressIdTableFull;
        return judgment;
    case WpdAgentV2PressLedger::Outcome::Invalid:
        judgment.rejection = WpdAgentV2Rejection::InvalidPressId;
        return judgment;
    case WpdAgentV2PressLedger::Outcome::Fresh:
    case WpdAgentV2PressLedger::Outcome::FreshNotRemembered:
        break;
    }
    if (const std::optional<WpdAgentV2Rejection> target =
            WpdAgentV2StepTargetRejection(request, registered_aliases)) {
        judgment.rejection = *target;
        return judgment;
    }
    bool allowed = false;
    try {
        allowed = press_allowed_now();
    } catch (...) {
        judgment.rejection = WpdAgentV2Rejection::AgentFailure;
        return judgment;
    }
    if (!allowed) {
        judgment.rejection = WpdAgentV2Rejection::PressNotAllowed;
    }
    return judgment;
}

} // namespace a0::phase0::experimental
