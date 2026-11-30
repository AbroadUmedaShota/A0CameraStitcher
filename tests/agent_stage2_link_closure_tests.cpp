// The link closure of the camera program's second stage (#351). One small program uses what the stage needs from the live C and from the hand
// step: the runtime of the live C (given the entrance that is not connected), the checks of a hand step and of an estimate's position, and the
// cover check. It is linked with the libraries of the confirmed position and without a0_m2_content_registration and a0_m2_capture_registration
// (CMakeLists.txt). tests/agent_stage2_link_closure_tests.cmake runs it and reads the map of its link: no object of those two libraries is in it.
// Taking the address of a function uses it for the link, so each one named here has to be found in the libraries that the program links.
#include "a0/m2/experimental/confirmed_position_check.hpp"
#include "a0/m2/experimental/fixed_composite_creation_v3.hpp"
#include "a0/phase0/experimental/live_hand_lane.hpp"
#include "a0/phase0/experimental/live_registration_runtime.hpp"

#include <cstring>
#include <memory>

namespace {
// Reads the bytes of a function's address into a volatile sink so that the address is really used.
template<class F> void Use(F f,volatile unsigned char* sink){
    unsigned char bytes[sizeof(F)];
    std::memcpy(bytes,&f,sizeof(F));
    for(const auto b:bytes)*sink=static_cast<unsigned char>(*sink^b);
}
} // namespace

int main(){
    using namespace a0::phase0::experimental;
    namespace m2x=a0::m2::experimental;
    volatile unsigned char sink=0;

    // The runtime of the live C: every public member, and the estimator made with the entrance that is not connected.
    const LiveEstimatorEntrance entrance=LiveEstimatorNotConnected;
    const LiveEstimator estimator=MakeLiveEstimator([]{return std::shared_ptr<const FixedPreviewPlan>();},kLiveTrackerDesignDraft,entrance);
    Use(&LiveRegistrationRuntime::RunPass,&sink);
    Use(&LiveRegistrationRuntime::RequestEstimate,&sink);
    Use(&LiveRegistrationRuntime::HandStep,&sink);
    Use(&LiveRegistrationRuntime::BeginCapture,&sink);
    Use(&LiveRegistrationRuntime::EndCapture,&sink);
    Use(&LiveRegistrationRuntime::PublishBase,&sink);
    Use(&LiveRegistrationRuntime::ClearBase,&sink);
    Use(&LiveRegistrationRuntime::Status,&sink);
    Use(&LiveAppliedSurfaceOf,&sink);
    Use(&LiveLogSafeText,&sink);
    Use(&LiveRegistrationRangesOf,&sink);

    // The hand step: its check as the runtime is given it, the check of an estimate's position, and the two checks they call.
    Use(&MakeLiveHandChecker,&sink);
    Use(&MakeLiveMappingChecker,&sink);
    Use(&m2x::CheckHandStep,&sink);
    Use(&m2x::CheckRegisteredMappingCover,&sink);
    Use(&m2x::RegistrationComponentsFromBase,&sink);
    Use(&m2x::content_registration::EnvelopeComponentCode,&sink);
    Use(&m2x::content_registration::OrientationOf,&sink);
    Use(&m2x::content_registration::RelativeOrientationOf,&sink);

    return estimator?0:1;
}
