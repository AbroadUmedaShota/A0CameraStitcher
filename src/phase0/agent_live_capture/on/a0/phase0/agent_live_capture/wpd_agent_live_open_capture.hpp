// The WPD Camera Agent with the capture with Live View open (A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE=ON, #426, ADR-0044): the four
// boundaries of the stage 3 session that ask the stage 2 session for the hold and end it. With them a capture borrows the Live View
// sessions that are open, and its camera transaction adopts them. The option needs the build with the focus press.
// Included inside the anonymous namespace of the Agent's main file, after the stage 2 session is read; wpd_agent_product_still.hpp, which
// has the function called here, is read at the head of that file.
template<class Boundaries>
void InstallAgentLiveOpenCapture(Boundaries& boundaries){
    InstallWpdAgentLiveOpenCapture(boundaries);
}
