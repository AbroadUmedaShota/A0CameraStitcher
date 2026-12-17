#include "a0/m2/experimental/rig_placement.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include <fstream>
#include <system_error>
#include <vector>

namespace a0::m2::experimental {

RigPlacement PlacementOfCondition(const FixedCompositeConditionV3& condition) {
    if (condition.placement) return *condition.placement;
    return PlacementOfMountOrientation(condition.orientation);
}

std::string ReadFixedCompositeProfileBytesV3(const std::filesystem::path& settings_folder, const FixedCompositeConditionV3& condition,
    const FixedCompositeSha256& hash) {
    if (!hash) throw std::invalid_argument("rig placement: no SHA-256 provider");
    if (!IsFixedCompositeProfileFileName(condition.source.profile_file))
        throw FixedCompositeProfileError(FixedCompositeProfileError::Kind::differs, "the condition's profile is not a plain file name");
    const std::filesystem::path file = settings_folder / condition.source.profile_file;
    // symlink_status does not follow a link: a link, a junction or any other reparse point is not a regular file here.
    std::error_code error;
    const auto status = std::filesystem::symlink_status(file, error);
    if (status.type() == std::filesystem::file_type::not_found)
        throw FixedCompositeProfileError(FixedCompositeProfileError::Kind::missing, "the profile of the condition is missing from the settings folder");
    if (error || status.type() != std::filesystem::file_type::regular)
        throw FixedCompositeProfileError(FixedCompositeProfileError::Kind::differs, "the profile of the condition is not a regular file");
    std::ifstream in(file, std::ios::binary);
    if (!in) throw FixedCompositeProfileError(FixedCompositeProfileError::Kind::differs, "the profile of the condition is unreadable");
    std::string bytes;
    bytes.resize(kMaximumFixedCompositeProfileBytes + 1);
    in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (in.bad()) throw FixedCompositeProfileError(FixedCompositeProfileError::Kind::differs, "the profile of the condition is unreadable");
    bytes.resize(static_cast<std::size_t>(in.gcount()));
    if (bytes.size() > kMaximumFixedCompositeProfileBytes)
        throw FixedCompositeProfileError(FixedCompositeProfileError::Kind::differs, "the profile of the condition is too large");
    if (hash(std::vector<unsigned char>(bytes.begin(), bytes.end())) != condition.source.profile_file_sha256)
        throw FixedCompositeProfileError(FixedCompositeProfileError::Kind::differs, "the profile file differs from the recorded SHA-256");
    return bytes;
}

}
