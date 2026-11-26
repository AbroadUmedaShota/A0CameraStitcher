// The product Agent and the development preview must read the same registered identity map. The Agent works its path out from the known
// folder of the user (AgentIdentityMapPath) and may not read the environment; the development preview takes the default location of the
// identity map (DefaultIdentityMapPath, which reads LOCALAPPDATA) and replaces the file name with camera-map-wpd.json. This test calls both
// in the state in which the process was started and checks that they name the same file.
//
// Only paths are worked out. No file or folder is read, created or changed.
#include "a0/phase0/experimental/wpd_agent_paths.hpp"
#include "a0/phase0/phase0.hpp"

#include <algorithm>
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
}  // namespace

int main() {
    std::filesystem::path agent;
    std::filesystem::path preview;
    try {
        agent = a0::phase0::experimental::AgentIdentityMapPath();
        preview = a0::phase0::DefaultIdentityMapPath();
        preview.replace_filename("camera-map-wpd.json");
    } catch (const std::exception&) {
        check(false, "both locations can be worked out (LOCALAPPDATA and the known folder are available)");
    }
    check(!agent.empty() && agent.is_absolute(), "the Agent's map path is absolute");
    check(!preview.empty() && preview.is_absolute(), "the preview's map path is absolute");
    check(agent.filename() == "camera-map-wpd.json", "the Agent reads camera-map-wpd.json");
    check(Canonical(agent) == Canonical(preview), "the Agent and the development preview name the same identity map file");
    check(Canonical(agent.parent_path()) == Canonical(preview.parent_path()), "and the same folder");
    std::cout << (checks - failures) << "/" << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
