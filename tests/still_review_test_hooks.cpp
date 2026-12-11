// The setters of the test hooks that only the still review writer reads (a0_m2_still_review_test_hooks; tests and the development
// window only). The hook variables are in the writer's own translation unit and stay empty unless one of these is called; a product
// binary that links the writer without this library has no way to set them. The declarations stay where the callers have always
// found them: pair_review_synthetic.hpp, in a0::m2::detail; the raster hook's, which only tests call, in still_review_raster_hook.hpp.

#include "still_review_hooks.hpp"
#include "still_review_raster_hook.hpp"

namespace a0::m2::detail {

void SetAfterReviewJpegTestHook(void (*hook)()) noexcept {
    still_review_hooks::after_review_jpeg_hook.store(hook, std::memory_order_release);
}

void SetBeforeReviewReturnTestHook(void (*hook)()) noexcept {
    still_review_hooks::before_review_return_hook.store(hook, std::memory_order_release);
}

void SetReviewDeadlineExpiresAtCheckTestHook(const unsigned check_number) noexcept {
    still_review_hooks::review_deadline_expires_at_check.store(check_number, std::memory_order_release);
}

void SetBeforeReviewJpegRasterTestHook(void (*hook)(const render::BgrImage&)) noexcept {
    still_review_hooks::before_review_jpeg_raster_hook.store(hook, std::memory_order_release);
}

} // namespace a0::m2::detail
