#pragma once
// Places that the product camera agent reads. Each one is worked out from a known folder of the current user. None takes a path,
// an environment variable, a command-line value or a pipe field, so nothing the agent is given can move it.
#include <windows.h>
#include <shlobj.h>
#include <filesystem>
#include <stdexcept>

namespace a0::phase0::experimental {
// The registered identity map of the A/B bodies: <local application data>\A0CameraStitcher\phase0\camera-map-wpd.json.
// Only resolves the path. It does not create a folder or a file, and it does not read the environment.
inline std::filesystem::path AgentIdentityMapPath() {
    PWSTR raw{};
    const HRESULT status = SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &raw);
    std::filesystem::path folder;
    if (status == S_OK && raw && *raw) folder = raw;
    CoTaskMemFree(raw);
    if (folder.empty() || !folder.is_absolute()) throw std::runtime_error("local application data folder is unavailable");
    return folder / L"A0CameraStitcher" / L"phase0" / L"camera-map-wpd.json";
}
} // namespace a0::phase0::experimental
