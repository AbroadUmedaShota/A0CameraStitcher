#pragma once

// The boundary between the v3 session and the camera settings write of the Agent (#351, #416). Declarations only: this header holds no
// write code and reads none of the shared settings parts. The build selects the translation unit that implements the factory: the
// standard Agent gets an empty boundary (no operation, no press), the dedicated build (A0_BUILD_WPD_CAMERA_AGENT_SETTINGS_WRITE) gets
// the settings screen of the development preview behind these functions.
//
// Every function is called by the session under the host lock, by one thread at a time; the boundary holds no lock of its own. The
// session gives the host's own conditions, the boundary answers in the pipe's own types. The boundary never receives a value to write:
// a press names a camera, an item, the number of an entry in the list it showed, and the serial it saw.
#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"

#include <array>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

struct IPortableDevice;

namespace a0::phase0 {
class HardwareProcessLease;

namespace experimental {

// What the session knows about itself and the settings screen cannot (the development preview fills the same fields from its window).
struct WpdAgentSettingsWriteConditions {
    // Both Live sessions are stopped and closed, no capture and no recording destination preparation runs or failed to close, no focus
    // press owns a camera, and the Agent lives longer than the longest write and its close need.
    bool ready{};
    // Both Live sessions are stopped and closed and the Agent is not stopping.
    bool shown{};
    // Both Live sessions run and answer.
    bool live_stoppable{};
    // Both Live sessions are stopped and closed and nothing is pending.
    bool live_stopped_and_closed{};
    // A capture is under way.
    bool capture_running{};
    // A capture could not be confirmed closed.
    bool capture_failed{};
    // The Agent is stopping.
    bool closing{};
    // The words in the headers of the two columns of the panel (UTF-8), in the order of the cameras (CAM-A, then CAM-B): the place each camera
    // stands in now. Both empty: the words of the header of today (the panel's own). The order of the columns and of the writes does not
    // follow them.
    std::string a_column_word;
    std::string b_column_word;
};

// What the session does for the settings screen with the Live control of stage 2. Sent by the path of the Live buttons.
enum class WpdAgentSettingsWriteLive : unsigned char { None, StopLive, StartLive };

struct WpdAgentSettingsWritePress {
    // Set when the press is refused (a code the press may carry; nothing changed).
    std::optional<WpdAgentV3PressCode> refusal;
    // Taken. The screen asks for Live to be stopped (the panel was opened while Live runs) or started (the panel it stopped Live for
    // was closed).
    WpdAgentSettingsWriteLive live{WpdAgentSettingsWriteLive::None};
};

struct WpdAgentSettingsWriteBoundary {
    using Clock = std::chrono::steady_clock;
    // The pipe's state of the settings screen.
    std::function<WpdAgentV3CameraSettings(const WpdAgentSettingsWriteConditions&)> state;
    // A press of the operator. Called with request.press == CameraSettings and a request that passed the reader's checks.
    std::function<WpdAgentSettingsWritePress(const WpdAgentV3Request&, const WpdAgentSettingsWriteConditions&, Clock::time_point)> press;
    // The Live stop that the screen asked for was taken by the session.
    std::function<void(Clock::time_point)> live_stop_taken;
    // Every tick of the session, after the work of stage 2.
    std::function<void(const WpdAgentSettingsWriteConditions&, Clock::time_point)> advance;
    // The Live of the cameras starts again: the confirmation and the panel go.
    std::function<void()> clear_view;
    // The settings panel stands where the Live area was (the development preview's SettingsPanelOpen). The session does not start Live by
    // hand while it is open; closing the panel is the way out.
    std::function<bool()> panel_open;
    // A read or a write runs (nothing else may touch the cameras).
    std::function<bool()> busy;
    // Capture is held: a read or a write runs, or the record of an earlier write does not allow capture.
    std::function<bool()> holds_capture;
    // A camera could not be closed after a read or a write.
    std::function<bool()> close_failed;
    // The sentence that says why nothing else can be done while a read or a write runs.
    std::function<std::string()> busy_text;
    // The Agent lives longer than the longest write (120 s) and the close of a camera session (`close_budget`) from now.
    std::function<bool(std::chrono::milliseconds close_budget)> lifetime_permits;
    // Asks the worker to stop. Never blocks.
    std::function<void()> stop;
    // Waits up to `budget` for the worker to end and its cameras to close. True when it ended and every camera was closed.
    std::function<bool(std::chrono::milliseconds budget)> wait_closed;

    // An empty boundary has no operation and no press.
    [[nodiscard]] bool supported() const noexcept {
        return static_cast<bool>(state) && static_cast<bool>(press) && static_cast<bool>(live_stop_taken) && static_cast<bool>(advance) &&
            static_cast<bool>(clear_view) && static_cast<bool>(panel_open) && static_cast<bool>(busy) && static_cast<bool>(holds_capture) &&
            static_cast<bool>(close_failed) && static_cast<bool>(busy_text) && static_cast<bool>(lifetime_permits) && static_cast<bool>(stop) && static_cast<bool>(wait_closed);
    }
};

// The registered identities of CAM-A and CAM-B in that order, as the registration of the Agent holds them now. Empty (nullopt) when the
// registration cannot be read.
using WpdAgentSettingsWriteRegistration = std::function<std::optional<std::array<std::string, 2>>()>;

// The build selects the implementation of this factory. The standard Agent receives an empty boundary and never links the settings
// write. A lease taken over from an abandoned owner gives an empty boundary as well. The factory is the only place that opens the record
// in the settings folder of the user and finds the registered cameras; the boundary itself is made by MakeWpdAgentSettingsWriteOver.
WpdAgentSettingsWriteBoundary MakeWpdAgentSettingsWrite(
    const HardwareProcessLease& lease, std::chrono::steady_clock::time_point expires, std::function<bool()> parent_alive,
    std::function<std::string(IPortableDevice*)> read_identity, WpdAgentSettingsWriteRegistration read_registration,
    std::function<void(std::string_view)> log);

// Only the types are named here (the shared settings parts are not read by this header).
class D810SettingsJournal;
class D810SettingsCameraAccess;

// What the factory hands over to the boundary of MakeWpdAgentSettingsWriteOver, beyond the record and the access. A caller that makes
// the record and the access itself (a test) leaves both empty.
struct WpdAgentSettingsWriteExtras {
    // The record, when the factory made it: the boundary keeps it alive until the screen and its controller are gone.
    std::shared_ptr<D810SettingsJournal> journal;
    // True when a camera that the access opened outside the screen's own operation could not be confirmed closed.
    std::function<bool()> camera_close_unconfirmed;
};

// The boundary over a record and a way to open the cameras, both given. This is the one place that builds the boundary: the factory above
// calls it with the record of the settings folder and the access of the registered cameras. `access` makes the access for one operation of
// the screen's worker (on that thread). `journal` must outlive the boundary unless `extras.journal` keeps it. Empty (nothing is
// supported) when `access`, `parent_alive` or `log` is empty. Only the factory calls this in the Agent's program; a test of the Agent's
// boundary calls it with a record and an access of its own.
WpdAgentSettingsWriteBoundary MakeWpdAgentSettingsWriteOver(
    D810SettingsJournal& journal, std::function<std::unique_ptr<D810SettingsCameraAccess>()> access,
    std::chrono::steady_clock::time_point expires, std::function<bool()> parent_alive, std::function<void(std::string_view)> log,
    WpdAgentSettingsWriteExtras extras = {});

} // namespace experimental
} // namespace a0::phase0
