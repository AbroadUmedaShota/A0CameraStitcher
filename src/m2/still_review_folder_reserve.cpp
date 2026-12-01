// The folder reservation of the still review writer that creates the folders (a0_m2_still_review_folder_reserve). The expressions,
// the order of the creations and pins, and the messages are the ones the writer had inline.

#include "still_review_folder_reserve.hpp"

#include <stdexcept>

namespace a0::m2::still_review_folder_reserve {

void ValidateReviewDirectoryBeforeRead(const std::filesystem::path& job, review_io::V2PathPins& pins){
    (void)pins;
    if(std::filesystem::exists(job))throw std::invalid_argument("review directory already exists; never overwrite");
}

void ReserveNewReviewDirectory(const std::filesystem::path& job, review_io::V2PathPins& pins){
    std::filesystem::create_directories(job.parent_path());pins.Pin(job.parent_path(),true);
    if(!std::filesystem::create_directory(job))throw std::runtime_error("cannot reserve new review directory");pins.Pin(job,true);
}

void ReserveSessionParentDirectories(const std::filesystem::path& job, review_io::V2PathPins& pins){
    std::filesystem::create_directories(job.parent_path());pins.Pin(job.parent_path(),true);
}

void ReserveNewSessionDirectory(const std::filesystem::path& job, review_io::V2PathPins& pins){
    if(!std::filesystem::create_directory(job))throw std::runtime_error("cannot reserve session directory");pins.Pin(job,true);
}

} // namespace a0::m2::still_review_folder_reserve
