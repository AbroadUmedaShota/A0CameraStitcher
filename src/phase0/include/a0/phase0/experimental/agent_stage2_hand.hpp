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
//    condition's), that change was not a hand step, and the lane is told so; whatever waited of the session before is dropped first.
//
// What this header does not hold: a window, a pipe, a camera, a file, a thread or an environment variable.
#include "a0/phase0/experimental/live_hand_lane.hpp"
#include "a0/phase0/experimental/live_registration_display.hpp"

#include <cstdint>
#include <optional>

namespace a0::phase0::experimental {

// The Agent's one entrance into the hand lane. `seen_serial` is not optional.
inline LiveHandPressResult AgentHandPress(LiveHandLane& lane, LiveHandButton button, bool fine, std::uint64_t seen_serial) {
    return lane.Press(button, fine, std::optional<std::uint64_t>(seen_serial));
}

// A Live session of the Agent began with a new runtime. `serial_before` is P's serial in the machine that the runtime was made with (none for
// the first session); `serial_now` is the runtime's. Returns how many presses of the session before were dropped.
inline unsigned AgentHandSessionBegins(LiveHandLane& lane, std::optional<std::uint64_t> serial_before, std::uint64_t serial_now) {
    const unsigned dropped = lane.Drain();
    if (!serial_before || *serial_before != serial_now) lane.NoteNonHandPlacementChange(serial_now);
    return dropped;
}

} // namespace a0::phase0::experimental
