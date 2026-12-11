// The WPD Camera Agent with the focus press and the move of the AF frame (A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON with the AF frame move): the
// focus turn, its comparisons at the send gate, the session's focus entrance and the entrance of the AF frame move, read at file scope before
// the anonymous namespace of the Agent's main file. The names are those of src/phase0/agent_live_focus/on, so the main file reads the one that
// the include path of its build gives. Nothing puts this folder on an include path yet.
#include "a0/phase0/experimental/wpd_product_live_focus.hpp"
#include "a0/phase0/experimental/wpd_product_live_focus_session.hpp"
#include "a0/phase0/experimental/wpd_product_live_af_area.hpp"
#include "a0/phase0/experimental/wpd_product_live_af_area_session.hpp"
