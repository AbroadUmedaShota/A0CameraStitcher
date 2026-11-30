#pragma once

// Test-only answers to the two questions that the capture record root check asks of the system. A test program that links
// a0_phase0_record_store_test_root gets these definitions in place of the real ones (known folder, GetDriveTypeW), so it can make
// a record root inside a temporary folder and try every drive type without touching the real known folder.

#include <filesystem>

namespace a0::phase0::record_store::test_seam {

// The folder that stands for <local application data>\A0CameraStitcher. Must be set before TrustedRecordRoot::ForKnownFolder.
void SetKnownFolderBase(std::filesystem::path base);

// The Win32 drive type that every drive reports. 3 (DRIVE_FIXED) until a test sets another one.
void SetDriveType(unsigned drive_type);

} // namespace a0::phase0::record_store::test_seam
