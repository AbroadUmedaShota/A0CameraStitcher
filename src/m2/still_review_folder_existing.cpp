// The capture writer only uses the empty output reserved by the record store.
#include "still_review_folder_reserve.hpp"

#include <stdexcept>
#include <system_error>

namespace a0::m2::still_review_folder_reserve {
namespace {

void PinEmptyReviewDirectory(const std::filesystem::path& job, review_io::V2PathPins& pins) {
    pins.Pin(job, true, review_io::V2PathPins::MissingPath::Reject);
    std::error_code error;
    if (!std::filesystem::is_empty(job, error) || error)
        throw std::invalid_argument("reserved review directory must be empty");
}

} // namespace

void ValidateReviewDirectoryBeforeRead(const std::filesystem::path& job, review_io::V2PathPins& pins) {
    PinEmptyReviewDirectory(job, pins);
}

void ReserveNewReviewDirectory(const std::filesystem::path& job, review_io::V2PathPins& pins) {
    PinEmptyReviewDirectory(job, pins);
}

void ReserveSessionParentDirectories(const std::filesystem::path&, review_io::V2PathPins&) {
    throw std::invalid_argument("review session reservation is unavailable during capture");
}

void ReserveNewSessionDirectory(const std::filesystem::path&, review_io::V2PathPins&) {
    throw std::invalid_argument("review session reservation is unavailable during capture");
}

} // namespace a0::m2::still_review_folder_reserve
