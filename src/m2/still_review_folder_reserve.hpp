#pragma once
// Private to src/m2: how the still review writer reserves the new folder it writes into. The writer calls these and holds no folder
// creation of its own. The bodies that create the folders are in a0_m2_still_review_folder_reserve (still_review_folder_reserve.cpp),
// which the development window, the StillReview program and their tests link. A program that is to write only into folders made by
// the record store links another definition of these three functions instead, one that creates nothing.

#include "review_io.hpp"

#include <filesystem>

namespace a0::m2::still_review_folder_reserve {

// The composite's folder: creates the missing parents of `job` and pins its parent, then creates `job` itself (refused when it
// already exists: "cannot reserve new review directory") and pins it.
void ReserveNewReviewDirectory(const std::filesystem::path& job, review_io::V2PathPins& pins);
// The review session's folder, in two steps because the session checks its deadline between them: the missing parents of `job` and
// the pin of its parent; then `job` itself (refused when it already exists: "cannot reserve session directory") and its pin.
void ReserveSessionParentDirectories(const std::filesystem::path& job, review_io::V2PathPins& pins);
void ReserveNewSessionDirectory(const std::filesystem::path& job, review_io::V2PathPins& pins);

} // namespace a0::m2::still_review_folder_reserve
