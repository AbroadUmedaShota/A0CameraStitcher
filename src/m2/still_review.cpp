// The still review writer (a0_m2_still_review): the composite of a pair capture, its report, the saved-review reader and the review
// session. It was compiled into the offline stitcher only in the development build; it is its own library now, linked by the
// development window and its tests, and by nothing of the product's offline stitcher (M2Adapter).
//
// It writes files only through the shared tools of review_io.hpp and creates no folder itself: the review folder is reserved by the
// functions of still_review_folder_reserve.hpp, whose bodies are in a separate library. SHA-256 is the condition library's
// (FixedCompositeBytesSha256Digest); no cryptography provider is loaded here.

#include "review_io.hpp"
#include "still_review_folder_reserve.hpp"
#include "still_review_hooks.hpp"

#include "a0/m2/render.hpp"
#include "a0/m2/experimental/still_review.hpp"
#include "a0/m2/experimental/review_session.hpp"
#include "a0/m2/experimental/fixed_scale_correction.hpp"
#include "a0/m2/experimental/fixed_scale_correction_v2.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v2.hpp"
#include "a0/m2/experimental/fixed_composite_creation.hpp"
#include "a0/m2/experimental/fixed_composite_creation_v3.hpp"
#include "a0/m2/optical_planner.hpp"
#include "a0/m2/experimental/seam_blend.hpp"
#include "a0/common/protocol_json.hpp"

#include <Windows.h>
#include <wincodec.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <functional>
#include <iomanip>
#include <limits>
#include <locale>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <tuple>
#include <vector>

namespace a0::m2::still_review_hooks {

std::atomic<review_io::TestHook> after_review_jpeg_hook{};
std::atomic<review_io::TestHook> before_review_return_hook{};
std::atomic<unsigned> review_deadline_expires_at_check{};
std::atomic<RasterTestHook> before_review_jpeg_raster_hook{};

} // namespace a0::m2::still_review_hooks

namespace a0::m2 {
namespace {

using namespace review_io;
using namespace still_review_hooks;
using namespace still_review_folder_reserve;

// The writer's SHA-256: the static one of the condition library (one implementation in m2 for the review).
std::array<std::uint8_t, 32> ReviewSha256(const std::vector<std::uint8_t>& bytes) {
    return experimental::FixedCompositeBytesSha256Digest(bytes);
}

} // namespace

#include "uncalibrated_review_impl.hpp"
#include "review_session_impl.hpp"

namespace experimental {
render::BgrImage LoadVerifiedOriginalAsStored(const std::filesystem::path& file,std::uint64_t bytes,std::string_view sha256,
    const std::function<std::string(const std::vector<std::uint8_t>&)>& hash){
    if(!hash || sha256.size()!=64)throw std::runtime_error("original check is not given");
    V2PathPins pins;pins.Pin(file);
    LockedReadFile locked(file,false,true);ComApartment apartment;auto factory=CreateFactory();
    auto snapshot=ReadJpegSnapshot(factory.get(),locked,"mat tilt original",true,ReviewSha256);
    if(snapshot.compressed.size()!=bytes || hash(snapshot.compressed)!=sha256)throw std::runtime_error("original differs from its record");
    return std::move(snapshot.image);
}
} // namespace experimental
} // namespace a0::m2
