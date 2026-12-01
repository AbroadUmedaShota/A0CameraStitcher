#pragma once
// Private to src/m2: the test hooks that only the still review writer reads. The variables live in the writer's translation unit
// (still_review.cpp) and stay empty in a product run; their setters (SetAfterReviewJpegTestHook, SetBeforeReviewReturnTestHook,
// SetReviewDeadlineExpiresAtCheckTestHook) are in the test-only library a0_m2_still_review_test_hooks.

#include "review_io.hpp"

#include <atomic>

namespace a0::m2::still_review_hooks {

// The review writer: after the composite JPEG is saved and verified (before the gate and the report), and after the report is saved
// and read back (before the writer returns). Tests close the deadline there.
extern std::atomic<review_io::TestHook> after_review_jpeg_hook;
extern std::atomic<review_io::TestHook> before_review_return_hook;
// The review writer's deadline checks: the n-th check (counting from 1) and every later one find the deadline passed. 0: off.
extern std::atomic<unsigned> review_deadline_expires_at_check;

} // namespace a0::m2::still_review_hooks
