#pragma once
// Places that the product camera agent and the development preview read and write. Each one is worked out from a known folder of the
// current user, by WpdAppDataFolder alone. None takes a path, an environment variable, a command-line value or a pipe field, so nothing
// the agent or the preview is given can move it. There is no fallback: when the known folder cannot be worked out, every function here
// throws std::runtime_error, and no other place is used instead.
#include <windows.h>
#include <shlobj.h>
#include <filesystem>
#include <stdexcept>

namespace a0::phase0::experimental {
// The application data folder of the product: <local application data>\A0CameraStitcher. The only function that asks the known folder.
// Only resolves the path. It does not create a folder or a file, and it does not read the environment.
inline std::filesystem::path WpdAppDataFolder() {
    PWSTR raw{};
    const HRESULT status = SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &raw);
    std::filesystem::path folder;
    if (status == S_OK && raw && *raw) folder = raw;
    CoTaskMemFree(raw);
    if (folder.empty() || !folder.is_absolute()) throw std::runtime_error("local application data folder is unavailable");
    return folder / L"A0CameraStitcher";
}

// The folder of the settings files and the identity map: <WpdAppDataFolder>\phase0.
inline std::filesystem::path WpdPhase0Folder() {
    return WpdAppDataFolder() / L"phase0";
}

// The registered identity map of the A/B bodies: <WpdPhase0Folder>\camera-map-wpd.json.
inline std::filesystem::path AgentIdentityMapPath() {
    return WpdPhase0Folder() / L"camera-map-wpd.json";
}
} // namespace a0::phase0::experimental
