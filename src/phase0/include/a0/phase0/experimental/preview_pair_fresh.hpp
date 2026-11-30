#pragma once
// The one rule of when a pair of live frames is new enough to draw C from: both have a time, neither is in the future, and both are less than
// two seconds old. The development preview (preview_merge.hpp) and the stage 2 Camera Agent use this function.
#include <chrono>

namespace a0::phase0::experimental {
// Same expiry rule for A, B and C. A rendered C must also match the current
// session and geometry revision; callers discard it on either transition.
inline bool PreviewPairFresh(std::chrono::steady_clock::time_point now,
    std::chrono::steady_clock::time_point a,std::chrono::steady_clock::time_point b){
    return a.time_since_epoch().count()>0 && b.time_since_epoch().count()>0 &&
        now>=a && now>=b && now-a<std::chrono::seconds(2) && now-b<std::chrono::seconds(2);
}
}
