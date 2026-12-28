#pragma once
// The judgement of the presses of the placement (SwapSides, TurnCamera, TurnBoth): whether one is taken now. The three are judged alike. A
// pure function of facts that the session hands in; it reads no camera, no file and no clock, sends nothing and holds no state. What a taken
// press does (the record, the serial, the lanes) is the stage 2 session's ChangeRigLayout; what a refused press says is the code, never an
// exception.
//
// The press changes the picture and the words only. Nothing here decides an order or a check of the cameras: the shutter order, the
// settings writes, the holds, the identity checks, the lease and the approval record are decided by the alias of a body, and a placement is
// not an input of any of them.
#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"

#include <cstdint>

namespace a0::phase0::experimental {

// The presses that change the placement of the two cameras.
[[nodiscard]] constexpr bool IsRigLayoutPress(WpdAgentV3Press press) noexcept {
    return press == WpdAgentV3Press::SwapSides || press == WpdAgentV3Press::TurnCamera || press == WpdAgentV3Press::TurnBoth;
}

// What the session knows when the press comes. Every field is a fact of the session at this moment.
struct WpdAgentRigPressFacts {
    // The build has no maker of the condition of a placement that is not the condition's own (the parts of the calibration, #464 M-5). A
    // press there would draw no joined picture for the new placement and leave the person with the picture of each body alone, so every
    // press of the placement is refused. A fact of the build, not of the moment: false in the build of the product.
    bool parts_missing{false};
    // A recording destination preparation runs or its close is not confirmed.
    bool preparing{false};
    // A capture runs (the shots, the checks and the composition) or its close is not confirmed.
    bool capturing{false};
    // A remake of the result's composite runs.
    bool remake_running{false};
    // A calibration is open in any phase but idle.
    bool calibration_open{false};
    // An estimate is asked for or runs, or a check of a hand step runs. An estimate that is only kept for the next start of Live (asked for
    // and not computed, while Live is stopped and its sessions are closed, so it cannot run until a person starts Live) is not counted: the
    // next session asks for it again.
    bool estimate_busy{false};
    // Only the sentence of a refusal reads this (#304), never the decision: `estimate_busy` holds while Live View is stopped and its sessions
    // are closed, and nothing that ends by itself is left (no check of a hand step runs, no lane of C has still to end): what holds the
    // alignment is a hand step that waits to be drawn, and nothing draws it until Live View starts again.
    bool alignment_waits_for_live{false};
    // The start or the stop of Live View is under way.
    bool live_changing{false};
    // A close of the cameras after a capture, the preparation of the recording destination or the settings screen was not confirmed (Live is
    // not started again in this process). It ends only with the camera agent, so no scene ends it (#304).
    bool close_unconfirmed{false};
    // A focus press owns a camera.
    bool focus_busy{false};
    // A result is on the screen.
    bool result_open{false};
    // The settings screen reads or writes.
    bool settings_busy{false};
    // The serial of the placement that the screen saw (the press carries it), and the serial now.
    std::uint32_t seen_serial{0};
    std::uint64_t serial{0};
};

enum class WpdAgentRigPressDecision { Accept, CaptureRunning, SettingsWriteHold, SeenSerialChanged };

// Whether something that the press must not disturb is under way (the cameras, a capture, a calibration, an estimate, a result), or the build
// has no parts of the calibration. The same answer that the `swapSides` entry of the placement gives for its `allowed`.
[[nodiscard]] constexpr bool RigLayoutPressBlocked(const WpdAgentRigPressFacts& facts) noexcept {
    return facts.parts_missing || facts.preparing || facts.capturing || facts.remake_running || facts.calibration_open ||
        facts.estimate_busy || facts.live_changing || facts.close_unconfirmed || facts.focus_busy || facts.result_open;
}

// The scene that a refused press of the placement is said by (#464 M-7). It chooses the sentence of the reason only: the refusal code stays
// the one DecideRigLayoutPress gives. A build without the parts of the calibration comes first: no scene ends it, so no other sentence would
// be true. Then a close that was not confirmed (#304): it too ends only with the camera agent, so the sentence of a scene that ends would not
// be true either, whatever else is going on. Then the scenes of the approved sentence 4 (a capture or its preparation, a remake, a
// calibration, the settings screen); then the result on the screen, which waits for a person; then the start or the stop of Live, the
// estimate or the check of a hand step, and a focus press, which end by themselves. The alignment that only a start of Live View ends
// (`alignment_until_live`, #304) comes in the place of `alignment` when the facts say so. `none` when the press is allowed.
enum class WpdAgentRigPressScene {
    none, capture_calibration_settings, result, live, alignment, alignment_until_live, focus, build_without_parts, close_unconfirmed
};

[[nodiscard]] constexpr WpdAgentRigPressScene RigLayoutPressScene(const WpdAgentRigPressFacts& facts) noexcept {
    if (facts.parts_missing) return WpdAgentRigPressScene::build_without_parts;
    if (facts.close_unconfirmed) return WpdAgentRigPressScene::close_unconfirmed;
    if (facts.preparing || facts.capturing || facts.remake_running || facts.calibration_open || facts.settings_busy)
        return WpdAgentRigPressScene::capture_calibration_settings;
    if (facts.result_open) return WpdAgentRigPressScene::result;
    if (facts.live_changing) return WpdAgentRigPressScene::live;
    if (facts.estimate_busy)
        return facts.alignment_waits_for_live ? WpdAgentRigPressScene::alignment_until_live : WpdAgentRigPressScene::alignment;
    if (facts.focus_busy) return WpdAgentRigPressScene::focus;
    return WpdAgentRigPressScene::none;
}

// The decision, in this order: a build without the parts of the calibration, a capture, a calibration, an estimate, a start or stop of Live, a
// close that was not confirmed, a focus press or a result on the screen (captureRunning); the settings screen (settingsWriteHold); a press made against another placement than the one now (seenSerialChanged).
[[nodiscard]] constexpr WpdAgentRigPressDecision DecideRigLayoutPress(const WpdAgentRigPressFacts& facts) noexcept {
    if (RigLayoutPressBlocked(facts)) return WpdAgentRigPressDecision::CaptureRunning;
    if (facts.settings_busy) return WpdAgentRigPressDecision::SettingsWriteHold;
    if (static_cast<std::uint64_t>(facts.seen_serial) != facts.serial) return WpdAgentRigPressDecision::SeenSerialChanged;
    return WpdAgentRigPressDecision::Accept;
}

// Whether a press of this kind would be taken now, whatever serial it carries (the `allowed` of the answer to `rigLayout`).
[[nodiscard]] constexpr bool RigLayoutChangeAllowed(const WpdAgentRigPressFacts& facts) noexcept {
    return !RigLayoutPressBlocked(facts) && !facts.settings_busy;
}

}  // namespace a0::phase0::experimental
