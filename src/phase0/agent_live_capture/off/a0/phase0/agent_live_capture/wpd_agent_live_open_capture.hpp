// The WPD Camera Agent without the capture with Live View open (A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE=OFF): nothing is installed.
// The stage 3 session then has no boundary of the hold, and stops and closes Live View before every capture, as before.
// Included inside the anonymous namespace of the Agent's main file, after the stage 2 session is read.
template<class Boundaries>
void InstallAgentLiveOpenCapture(Boundaries&){}
