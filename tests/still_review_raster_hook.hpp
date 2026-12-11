#pragma once
// The setter of the still review writer's raster hook (a0_m2_still_review_test_hooks; tests only). The writer calls the hook with the whole
// composite raster just before it encodes the JPEG. nullptr turns it off.

#include "a0/m2/render.hpp"

namespace a0::m2::detail {

void SetBeforeReviewJpegRasterTestHook(void (*hook)(const render::BgrImage&)) noexcept;

} // namespace a0::m2::detail
