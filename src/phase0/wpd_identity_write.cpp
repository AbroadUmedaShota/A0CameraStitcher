#include "a0/phase0/wpd_identity.hpp"

#include "identity_json_text.hpp"

#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>

// The writing half of IdentityMap (Save and Bind), moved unchanged out of wpd_identity.cpp. The WPD Camera Agent compiles
// wpd_identity.cpp and only reads the map; it does not compile this source, so the code that writes the map is not in its
// binary in any configuration. a0_phase0_core compiles both.

namespace fs = std::filesystem;
using a0::phase0::json_text::JsonEscape;

namespace a0::phase0 {

void IdentityMap::Save() const {
    fs::create_directories(path_.parent_path());
    const fs::path partial = path_.string() + ".partial";
    if (fs::exists(partial)) throw std::runtime_error("camera map partial exists; inspect before retrying");
    std::ofstream output(partial);
    if (!output) throw std::runtime_error("cannot write local camera map");
    output << "{\n  \"CAM-A\": " << (cam_a_ ? "\"" + JsonEscape(*cam_a_) + "\"" : "null")
           << ",\n  \"CAM-B\": " << (cam_b_ ? "\"" + JsonEscape(*cam_b_) + "\"" : "null") << "\n}\n";
    output.flush();
    if (!output) throw std::runtime_error("cannot flush local camera map");
    output.close();
    if (!fs::exists(path_)) { fs::rename(partial, path_); return; }
    const fs::path backup = path_.string() + ".previous";
    if (fs::exists(backup)) throw std::runtime_error("camera map backup exists; inspect before retrying");
    fs::rename(path_, backup);
    try {
        fs::rename(partial, path_);
        fs::remove(backup);
    } catch (...) {
        if (!fs::exists(path_) && fs::exists(backup)) fs::rename(backup, path_);
        throw;
    }
}

void IdentityMap::Bind(std::string_view alias, std::string_view stable_identity) {
    ValidateBinding(alias, stable_identity);
    if (const auto existing_alias = FindAlias(stable_identity); existing_alias && *existing_alias == alias) {
        return;
    }
    auto& target = alias == "CAM-A" ? cam_a_ : cam_b_;
    target = std::string(stable_identity);
    Save();
}

} // namespace a0::phase0
