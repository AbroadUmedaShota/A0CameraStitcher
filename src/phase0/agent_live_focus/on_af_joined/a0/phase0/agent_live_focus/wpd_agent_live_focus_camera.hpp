// The WPD Camera Agent with the focus press, the move of the AF frame and the move of both frames from one point of the merged picture
// (A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED=ON): the product camera with its focus turn and the move of the AF frame, and the session's
// entrances over the cameras of the running Live session. `owns` says that this process still holds the camera-control lease, which the
// development window's settings write needs for its whole life. The entrance of the merged picture is installed after the entrance of the AF
// frame move: it reserves through the same turns, and the answer to the move of one camera says the merged picture's hint.
// Included inside the anonymous namespace of the Agent's main file, where wpd_product_live_camera.hpp is read in the standard build.
#include "a0/phase0/experimental/wpd_product_live_af_area_camera.hpp"
template<class Boundaries,class Owns>
void InstallAgentLiveFocus(Boundaries& boundaries,Owns&& owns){
    const std::function<bool()> lease(std::forward<Owns>(owns));
    InstallProductLiveFocus(boundaries,lease);
    InstallProductLiveAfArea(boundaries,lease,ProductLiveAfAreaJoinedMergedHint(false));
    (void)InstallProductLiveAfAreaJoined(boundaries,lease);
}
