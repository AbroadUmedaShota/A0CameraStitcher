#pragma once
// The hand steps of the stage 2 Camera Agent: how the Agent hands a press of a hand button to the hand lane (live_hand_lane.hpp), the part the
// development preview hands its own presses to. The lane does the rest the same way for both: waiting, adding up, the check, the sentences.
//
// What differs for the Agent, and is fixed here:
//  - The Agent cannot see the screen. A press always carries the serial of the picture the person saw (`seenSerial` on the pipe), and the
//    lane judges it: a picture older than the last change of P that no hand step made, or a serial that P has not reached, adds nothing. The
//    entrance below has no way to leave the serial out.
//  - A Live session of the Agent has a runtime of its own, made with the machine of the session before, so that P and its serial go on. When
//    the new runtime's serial is not the one before (the first session, or a condition other than the one P belonged to put P back to the
//    condition's), that change was not a hand step, and the lane is told so. Before that (and before the condition is read), whatever waited
//    of the session before is dropped and the sentence of the lane is said again, as in the development preview. An estimate that replaces P
//    and a position corrected from the photographs of a capture are not hand steps either (AgentHandNotePlacement).
//  - The button "自動調整" is the development preview's (LiveHandLane::PressEstimate), behind the same judgement of the seen serial.
//
// What this header does not hold: a window, a pipe, a camera, a file, a thread or an environment variable.
#include "a0/phase0/experimental/live_hand_lane.hpp"
#include "a0/phase0/experimental/live_registration_display.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace a0::phase0::experimental {

// The Agent's one entrance into the hand lane. `seen_serial` is not optional.
inline LiveHandPressResult AgentHandPress(LiveHandLane& lane, LiveHandButton button, LiveHandStepSize size, std::uint64_t seen_serial) {
    return lane.Press(button, std::optional<LiveHandStepSize>(size), std::optional<std::uint64_t>(seen_serial));
}

// The Agent's entrance for the button "back to automatic" (#437). The press carries the serial of the picture the person saw and is judged as a hand step
// is (LiveHandLane::Press): a picture older than the last change of P that no hand step made, or a serial that P has not reached (`serial_now` is P's), is
// taken, logged, and answered with the sentence of a stale picture; nothing is changed. Otherwise the lane takes the press. `estimate_button`: the Agent
// has the button "自動調整" (an entrance of the estimate was given to it); without it the sentences that name that button are not said. What it came to is
// the lane's notice.
inline void AgentHandReturnPress(LiveHandLane& lane, std::uint64_t seen_serial, std::uint64_t serial_now, bool estimate_button) {
    const bool stale = seen_serial < lane.last_non_hand_serial, ahead = seen_serial > serial_now;
    if (stale || ahead) {
        lane.Log(std::string("C ui_live_return_to_automatic refused=") + (stale ? "seen-serial-stale" : "seen-serial-ahead") +
            " seen_serial=" + std::to_string(seen_serial) + " last_non_hand_serial=" + std::to_string(lane.last_non_hand_serial) +
            " serial=" + std::to_string(serial_now) + " quality_accepted=0");
        lane.SetNotice(LiveHandSeenSerialStaleText());
        return;
    }
    (void)lane.PressReturnToAutomatic(estimate_button);
}

// The Agent's entrance for the button "自動調整" (#437). The press carries the serial of the picture the person saw and is judged first, as a hand step's
// is: a picture older than the last change of P that no hand step made, or a serial that P has not reached (`serial_now` is P's), is taken, logged, and
// answered with the sentence of a stale picture; nothing is asked for (empty answer). Otherwise it is the development preview's button as it is
// (LiveHandLane::PressEstimate, with `drawn`, the plan that the picture on the pipe was drawn with): what it came to is the lane's answer, its notice
// and the state row. Nothing here judges the button again.
inline std::optional<LiveEstimatePress> AgentHandEstimatePress(LiveHandLane& lane, std::uint64_t seen_serial, std::uint64_t serial_now,
    const std::shared_ptr<const FixedPreviewPlan>& drawn) {
    const bool stale = seen_serial < lane.last_non_hand_serial, ahead = seen_serial > serial_now;
    if (stale || ahead) {
        lane.Log(std::string("C ui_live_estimate_requested=1 refused=") + (stale ? "seen-serial-stale" : "seen-serial-ahead") +
            " seen_serial=" + std::to_string(seen_serial) + " last_non_hand_serial=" + std::to_string(lane.last_non_hand_serial) +
            " serial=" + std::to_string(serial_now) + " quality_accepted=0");
        lane.SetNotice(LiveHandSeenSerialStaleText());
        return std::nullopt;
    }
    return lane.PressEstimate(drawn);
}

// P as the machine says it now (before every press and on every tick): when an estimate or the correction from the photographs of a capture
// replaced P (its source is an estimate's or after_capture, and the change is not the way back of a press), that change was not a hand step,
// and the lane is told, so that a press made against a picture before it is refused as stale, as after a new condition.
inline void AgentHandNotePlacement(LiveHandLane& lane, const LivePlacementView& view) {
    const bool not_by_hand = view.source == LivePlacementSource::auto_start || view.source == LivePlacementSource::auto_button ||
        view.source == LivePlacementSource::after_capture;
    if (not_by_hand && !view.hand_returned && view.serial > lane.last_non_hand_serial) lane.NoteNonHandPlacementChange(view.serial);
}

// The session before is over and the next one is about to begin (every allowed StartLive, whether or not its condition can be read), as the
// development preview does it when a session begins: the check that runs is waited for and its result taken (a position that it accepted goes
// into the machine that the next session carries over, so the host copies that machine only after this call), what waited is dropped, and the
// sentence is said again: the presses dropped here, or nothing (a sentence of the session before is not about this one). Returns how many
// presses were dropped.
inline unsigned AgentHandSessionEnds(LiveHandLane& lane) {
    const unsigned dropped = lane.Drain();
    lane.SetNotice(dropped ? LiveHandQueueLostText(dropped) : std::string());
    return dropped;
}

// A Live session of the Agent began with a new runtime (after AgentHandSessionEnds). `serial_before` is P's serial in the machine that the
// runtime was made with (none for the first session); `serial_now` is the runtime's.
inline void AgentHandSessionBegins(LiveHandLane& lane, std::optional<std::uint64_t> serial_before, std::uint64_t serial_now) {
    if (!serial_before || *serial_before != serial_now) lane.NoteNonHandPlacementChange(serial_now);
}

} // namespace a0::phase0::experimental
