// The product Agent and the development preview must read the same registered identity map and the same settings folder. Both work the
// places out from the known folder of the user, through one function (WpdAppDataFolder in wpd_agent_paths.hpp): the folder of the settings
// is WpdPhase0Folder and the identity map is AgentIdentityMapPath. This test checks
//   1. that the three functions agree with each other and with a known folder asked for in this test;
//   2. that the default location of the identity map of the Phase 0 command line (DefaultIdentityMapPath, which is not changed and reads
//      LOCALAPPDATA) names the same file in the state in which the process was started;
//   3. that setting LOCALAPPDATA to another place does not move any of the three.
// The source of the development preview is checked to call these functions and no environment read by wpd_preview_settings_folder_source_tests.cmake.
//
// Only paths are worked out. No file or folder is read, created or changed.
#include "a0/phase0/experimental/wpd_agent_paths.hpp"
#include "a0/phase0/phase0.hpp"

#include <algorithm>
#include <cstdlib>
#include <cwctype>
#include <filesystem>
#include <iostream>
#include <string>

namespace {
int failures = 0, checks = 0;
void check(bool value, const char* what) {
    ++checks;
    if (!value) {
        ++failures;
        std::cerr << "FAILED check " << checks << " " << what << "\n";
    }
}

// The same file for Windows: separators and case do not matter, and neither do "." and ".." parts.
std::wstring Canonical(const std::filesystem::path& path) {
    std::wstring text = path.lexically_normal().wstring();
    std::replace(text.begin(), text.end(), L'/', L'\\');
    std::transform(text.begin(), text.end(), text.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return text;
}

// The known folder, asked for here and not through the functions under test.
std::filesystem::path KnownLocalAppData() {
    PWSTR raw{};
    const HRESULT status = SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &raw);
    std::filesystem::path folder;
    if (status == S_OK && raw && *raw) folder = raw;
    CoTaskMemFree(raw);
    return folder;
}
}  // namespace

int main() {
    using namespace a0::phase0::experimental;
    std::filesystem::path app_data, phase0_folder, agent, legacy;
    try {
        app_data = WpdAppDataFolder();
        phase0_folder = WpdPhase0Folder();
        agent = AgentIdentityMapPath();
    } catch (const std::exception&) {
        check(false, "the three places can be worked out from the known folder");
    }
    const auto known = KnownLocalAppData();
    check(!known.empty() && known.is_absolute(), "the known folder is available to the test");

    // 1. The three functions agree, and agree with a known folder asked for here.
    check(!agent.empty() && agent.is_absolute(), "the Agent's map path is absolute");
    check(app_data.is_absolute() && app_data.filename() == "A0CameraStitcher", "the application data folder ends in A0CameraStitcher");
    check(Canonical(app_data.parent_path()) == Canonical(known), "the application data folder is under the known local application data folder");
    check(Canonical(phase0_folder) == Canonical(app_data / "phase0"), "the settings folder is <application data>\\phase0");
    check(agent.filename() == "camera-map-wpd.json", "the Agent reads camera-map-wpd.json");
    check(Canonical(agent) == Canonical(phase0_folder / "camera-map-wpd.json"), "the identity map is in the settings folder");
    check(Canonical(agent.parent_path()) == Canonical(phase0_folder), "and its folder is the settings folder");
    check(Canonical(agent) == Canonical(known / "A0CameraStitcher" / "phase0" / "camera-map-wpd.json"), "the identity map is where the known folder says");

    // 2. The Phase 0 command line's default location (not changed: it reads the environment) names the same file in the started state.
    try {
        legacy = a0::phase0::DefaultIdentityMapPath();
        legacy.replace_filename("camera-map-wpd.json");
    } catch (const std::exception&) {
        check(false, "the default location of the Phase 0 command line can be worked out (LOCALAPPDATA is available)");
    }
    check(Canonical(agent) == Canonical(legacy), "the Phase 0 default location names the same identity map file");

    // 3. LOCALAPPDATA moved to another place moves none of the three.
    wchar_t* saved = nullptr;
    size_t length = 0;
    _wdupenv_s(&saved, &length, L"LOCALAPPDATA");
    const bool set = _wputenv_s(L"LOCALAPPDATA", L"Z:\\fake-user\\other-place") == 0;
    check(set, "the test could set LOCALAPPDATA to another place");
    std::filesystem::path moved_app_data, moved_phase0, moved_agent, moved_legacy;
    try {
        moved_app_data = WpdAppDataFolder();
        moved_phase0 = WpdPhase0Folder();
        moved_agent = AgentIdentityMapPath();
        moved_legacy = a0::phase0::DefaultIdentityMapPath();
    } catch (const std::exception&) {
        check(false, "the places can still be worked out with another LOCALAPPDATA");
    }
    if (saved) {
        _wputenv_s(L"LOCALAPPDATA", saved);
        std::free(saved);
    }
    check(moved_app_data == app_data, "the environment variable does not move the application data folder");
    check(moved_phase0 == phase0_folder, "the environment variable does not move the settings folder");
    check(moved_agent == agent, "the environment variable does not move the identity map");
    check(Canonical(moved_app_data).find(L"fake-user") == std::wstring::npos, "no part of the other value is in the folder");
    check(Canonical(moved_legacy).find(L"fake-user") != std::wstring::npos,
        "the check is not blind: the Phase 0 default location, which reads the environment, does move");

    std::cout << (checks - failures) << "/" << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
