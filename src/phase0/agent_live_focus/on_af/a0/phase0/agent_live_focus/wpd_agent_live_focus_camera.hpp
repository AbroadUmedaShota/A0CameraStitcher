// The WPD Camera Agent with the focus press and the move of the AF frame: the product camera with its focus turn and the move of the AF frame,
// and the session's focus entrance over the cameras of the running Live session. `owns` says that this process still holds the camera-control
// lease, which the development window's settings write needs for its whole life. The entrance of the AF frame move is installed after the
// focus entrance: it reads the focus turn of each camera, and takes the focus row's place while a move runs.
// Included inside the anonymous namespace of the Agent's main file, where wpd_product_live_camera.hpp is read in the standard build.
#include "a0/phase0/experimental/wpd_product_live_af_area_camera.hpp"
template<class Boundaries,class Owns>
void InstallAgentLiveFocus(Boundaries& boundaries,Owns&& owns){
    const std::function<bool()> lease(std::forward<Owns>(owns));
    InstallProductLiveFocus(boundaries,lease);
    InstallProductLiveAfArea(boundaries,lease);
}
