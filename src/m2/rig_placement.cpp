#include "a0/m2/experimental/rig_placement.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "fixed_composite_condition_v2_io.hpp"
#include <exception>
#include <vector>

namespace a0::m2::experimental {

RigPlacement PlacementOfCondition(const FixedCompositeConditionV3& condition) {
    if (condition.placement) return *condition.placement;
    return PlacementOfMountOrientation(condition.orientation);
}

SideTurns SideTurnsOfCondition(const FixedCompositeConditionV3& condition) {
    return SideTurnsOf(PlacementOfCondition(condition));
}

std::string ReadFixedCompositeProfileBytesV3(const std::filesystem::path& settings_folder, const FixedCompositeConditionV3& condition,
    const FixedCompositeSha256& hash) {
    if (!hash) throw std::invalid_argument("rig placement: no SHA-256 provider");
    if (!IsFixedCompositeProfileFileName(condition.source.profile_file))
        throw FixedCompositeProfileError(FixedCompositeProfileError::Kind::differs, "the condition's profile is not a plain file name");
    const std::filesystem::path file = settings_folder / condition.source.profile_file;
    // The shared bounded reader: a regular file only (a link, a junction or any other reparse point is refused), at most
    // kMaximumFixedCompositeProfileBytes. This file opens nothing itself.
    bool found = true;
    std::string bytes;
    try {
        bytes = condition_v2_io::ReadRegularFile(file, kMaximumFixedCompositeProfileBytes, "the profile of the condition", found);
    } catch (const std::exception&) {
        throw FixedCompositeProfileError(FixedCompositeProfileError::Kind::differs, "the profile of the condition is not a readable regular file within the size limit");
    }
    if (!found)
        throw FixedCompositeProfileError(FixedCompositeProfileError::Kind::missing, "the profile of the condition is missing from the settings folder");
    if (hash(std::vector<unsigned char>(bytes.begin(), bytes.end())) != condition.source.profile_file_sha256)
        throw FixedCompositeProfileError(FixedCompositeProfileError::Kind::differs, "the profile file differs from the recorded SHA-256");
    return bytes;
}

}
