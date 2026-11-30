#include "record_root_test_seam.hpp"

#include "detail/path_ops.hpp"

#include <optional>
#include <stdexcept>
#include <utility>

namespace {

std::optional<std::filesystem::path> g_known_folder_base;
unsigned g_drive_type = 3;

} // namespace

namespace a0::phase0::record_store::test_seam {

void SetKnownFolderBase(std::filesystem::path base) { g_known_folder_base = std::move(base); }

void SetDriveType(unsigned drive_type) { g_drive_type = drive_type; }

} // namespace a0::phase0::record_store::test_seam

namespace a0::phase0::record_store::detail {

std::filesystem::path KnownFolderBase() {
    if (!g_known_folder_base) throw std::logic_error("the test known folder is not set");
    return *g_known_folder_base;
}

unsigned DriveTypeOf(const std::wstring&) { return g_drive_type; }

} // namespace a0::phase0::record_store::detail
