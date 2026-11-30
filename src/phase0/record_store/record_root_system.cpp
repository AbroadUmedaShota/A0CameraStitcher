// The real answers to the two questions of the root check: where the known folder is, and whether a drive is a fixed drive. A
// library that must choose the answers (the tests) links its own definitions in place of this file.

#include "detail/path_ops.hpp"

#include "a0/phase0/experimental/wpd_agent_paths.hpp"

namespace a0::phase0::record_store::detail {

// <local application data>\A0CameraStitcher: the application data folder of the product, from the one function that asks the known
// folder. The store asks nothing itself, so the places of the settings, the records and the holds cannot come apart.
std::filesystem::path KnownFolderBase() {
    return experimental::WpdAppDataFolder();
}

unsigned DriveTypeOf(const std::wstring& drive_root) {
    return GetDriveTypeW(drive_root.c_str());
}

} // namespace a0::phase0::record_store::detail
