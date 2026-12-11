// The WPD Camera Agent with the move of both frames from one point of the merged picture and the second press of a double click on it
// (A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED_FOCUS=ON): the focus turn, its comparisons at the send gate, the session's entrances of the
// focus press, of the AF frame move, of the merged picture and of the second press, read at file scope before the anonymous namespace of the
// Agent's main file. The names are those of src/phase0/agent_live_focus/on, so the main file reads the one that the include path of its build
// gives.
#include "a0/phase0/experimental/wpd_product_live_focus.hpp"
#include "a0/phase0/experimental/wpd_product_live_focus_session.hpp"
#include "a0/phase0/experimental/wpd_product_live_af_area.hpp"
#include "a0/phase0/experimental/wpd_product_live_af_area_session.hpp"
#include "a0/phase0/experimental/wpd_product_live_af_area_joined_session.hpp"
#include "a0/phase0/experimental/wpd_product_live_af_area_follow.hpp"
