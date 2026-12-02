// The WPD Camera Agent with the focus press (A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON): the product camera with its focus turn, and the
// session's focus entrance over the cameras of the running Live session. `owns` says that this process still holds the camera-control
// lease, which the development window's settings write needs for its whole life.
// Included inside the anonymous namespace of the Agent's main file, where wpd_product_live_camera.hpp is read in the standard build.
#include "a0/phase0/experimental/wpd_product_live_focus_camera.hpp"
template<class Boundaries,class Owns>
void InstallAgentLiveFocus(Boundaries& boundaries,Owns&& owns){
    InstallProductLiveFocus(boundaries,std::function<bool()>(std::forward<Owns>(owns)));
}
