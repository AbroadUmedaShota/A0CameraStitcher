// The WPD Camera Agent with the move of both frames from one point of the merged picture and the second press of a double click on it
// (A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED_FOCUS=ON): everything of src/phase0/agent_live_focus/on_af_joined, and the entrance of the
// second press, which shares the state of the entrance of the merged picture. `owns` says that this process still holds the camera-control
// lease, which the development window's settings write needs for its whole life.
// Included inside the anonymous namespace of the Agent's main file, where wpd_product_live_camera.hpp is read in the standard build.
#include "a0/phase0/experimental/wpd_product_live_af_area_camera.hpp"
template<class Boundaries,class Owns>
void InstallAgentLiveFocus(Boundaries& boundaries,Owns&& owns){
    const std::function<bool()> lease(std::forward<Owns>(owns));
    InstallProductLiveFocus(boundaries,lease);
    InstallProductLiveAfArea(boundaries,lease,ProductLiveAfAreaJoinedMergedHint(true));
    InstallProductLiveAfAreaJoinedFollow(boundaries,lease,InstallProductLiveAfAreaJoined(boundaries,lease));
}
