// The WPD Camera Agent with the focus press (A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON): the focus turn, its one comparison at the send
// gate and the session's focus entrance, read at file scope before the anonymous namespace of the Agent's main file.
// cmake/a0_wpd_camera_agent_isolation.cmake puts exactly one of src/phase0/agent_live_focus/off and .../on on the Agent's include path.
#include "a0/phase0/experimental/wpd_product_live_focus.hpp"
#include "a0/phase0/experimental/wpd_product_live_focus_session.hpp"
