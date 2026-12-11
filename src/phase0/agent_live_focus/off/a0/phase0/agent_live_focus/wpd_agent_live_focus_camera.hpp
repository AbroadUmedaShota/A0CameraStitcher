// The standard build of the WPD Camera Agent (A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=OFF): the product camera without a focus drive, and
// no focus entrance for the session. Every focus row of the state then says, for each camera, that this version has no focus.
// Included inside the anonymous namespace of the Agent's main file, where wpd_product_live_camera.hpp is read.
#include "a0/phase0/experimental/wpd_product_live_camera.hpp"
template<class Boundaries,class Owns>
void InstallAgentLiveFocus(Boundaries&,Owns&&){}
