// The WPD Camera Agent with the focus press and the move of the AF frame: the product camera with its focus turn and the move of the AF frame,
// and the session's focus entrance over the cameras of the running Live session. `owns` says that this process still holds the camera-control
// lease, which the development window's settings write needs for its whole life. The entrance of the AF frame move is not installed here yet.
// Included inside the anonymous namespace of the Agent's main file, where wpd_product_live_camera.hpp is read in the standard build.
#include "a0/phase0/experimental/wpd_product_live_af_area_camera.hpp"
template<class Boundaries,class Owns>
void InstallAgentLiveFocus(Boundaries& boundaries,Owns&& owns){
    InstallProductLiveFocus(boundaries,std::function<bool()>(std::forward<Owns>(owns)));
}
