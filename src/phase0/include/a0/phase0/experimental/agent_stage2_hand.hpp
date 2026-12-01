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
//    of the session before is dropped and the sentence of the lane is said again, as in the development preview.
//
// What this header does not hold: a window, a pipe, a camera, a file, a thread or an environment variable.
#include "a0/phase0/experimental/live_hand_lane.hpp"
#include "a0/phase0/experimental/live_registration_display.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace a0::phase0::experimental {

// The Agent's one entrance into the hand lane. `seen_serial` is not optional.
inline LiveHandPressResult AgentHandPress(LiveHandLane& lane, LiveHandButton button, bool fine, std::uint64_t seen_serial) {
    return lane.Press(button, fine, std::optional<std::uint64_t>(seen_serial));
}

// The Agent's entrance for the button "back to automatic" (#437). The press carries the serial of the picture the person saw and is judged as a hand step
// is (LiveHandLane::Press): a picture older than the last change of P that no hand step made, or a serial that P has not reached (`serial_now` is P's), is
// taken, logged, and answered with the sentence of a stale picture; nothing is changed. Otherwise the lane takes the press, without the sentences that name
// the button "自動調整", which the operator app has not. What it came to is the lane's notice.
inline void AgentHandReturnPress(LiveHandLane& lane, std::uint64_t seen_serial, std::uint64_t serial_now) {
    const bool stale = seen_serial < lane.last_non_hand_serial, ahead = seen_serial > serial_now;
    if (stale || ahead) {
        lane.Log(std::string("C ui_live_return_to_automatic refused=") + (stale ? "seen-serial-stale" : "seen-serial-ahead") +
            " seen_serial=" + std::to_string(seen_serial) + " last_non_hand_serial=" + std::to_string(lane.last_non_hand_serial) +
            " serial=" + std::to_string(serial_now) + " quality_accepted=0");
        lane.SetNotice(LiveHandSeenSerialStaleText());
        return;
    }
    (void)lane.PressReturnToAutomatic(false);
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
