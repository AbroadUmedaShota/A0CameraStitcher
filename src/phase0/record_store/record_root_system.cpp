// The real answers to the two questions of the root check: where the known folder is, and whether a drive is a fixed drive. A
// library that must choose the answers (the tests) links its own definitions in place of this file.

#include "detail/path_ops.hpp"

#include "a0/phase0/experimental/wpd_agent_paths.hpp"

namespace a0::phase0::record_store::detail {

// <local application data>\A0CameraStitcher, two folders above the identity map of the product camera agent.
std::filesystem::path KnownFolderBase() {
    return experimental::AgentIdentityMapPath().parent_path().parent_path();
}

unsigned DriveTypeOf(const std::wstring& drive_root) {
    return GetDriveTypeW(drive_root.c_str());
}

} // namespace a0::phase0::record_store::detail
