#include "a0/phase0/wpd_identity.hpp"

#include "a0/phase0/sha256_hex.hpp"
#include "identity_json_text.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <regex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// Definitions of IdentityMap and DeriveWpdStableIdentity, moved unchanged out of
// phase0.cpp and wpd_transport.cpp so that the WPD Camera Agent can link exactly
// these (and Sha256Hex) without phase0.cpp (environment reads, the default map
// location) or wpd_transport.cpp (the code that deletes objects on the card).

namespace fs = std::filesystem;
using a0::phase0::json_text::JsonEscape;
using a0::phase0::json_text::JsonUnescape;

namespace a0::phase0 {

std::string DeriveWpdStableIdentity(std::string_view device_serial_utf8) {
    constexpr std::size_t kMaximumSerialBytes = 512;
    if (device_serial_utf8.empty() || device_serial_utf8.size() > kMaximumSerialBytes ||
        device_serial_utf8.find('\0') != std::string_view::npos) {
        throw std::invalid_argument("WPD device serial is missing or invalid");
    }
    std::vector<unsigned char> material;
    constexpr std::string_view domain = "a0camera-wpd-device-serial-identity-v2";
    material.insert(material.end(), domain.begin(), domain.end());
    material.push_back(0);
    const auto length = static_cast<std::uint32_t>(device_serial_utf8.size());
    material.push_back(static_cast<unsigned char>((length >> 24U) & 0xFFU));
    material.push_back(static_cast<unsigned char>((length >> 16U) & 0xFFU));
    material.push_back(static_cast<unsigned char>((length >> 8U) & 0xFFU));
    material.push_back(static_cast<unsigned char>(length & 0xFFU));
    material.insert(material.end(), device_serial_utf8.begin(), device_serial_utf8.end());
    return Sha256Hex(material);
}

IdentityMap::IdentityMap(fs::path path) : path_(std::move(path)) { Load(); }

IdentityMap::IdentityMap(
    fs::path path,
    std::optional<std::string> cam_a,
    std::optional<std::string> cam_b)
    : path_(std::move(path)), cam_a_(std::move(cam_a)), cam_b_(std::move(cam_b)) {}

void IdentityMap::Load() {
    if (!fs::exists(path_)) return;
    std::ifstream input(path_);
    if (!input) throw std::runtime_error("cannot read local camera map");
    const std::string body((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    const std::regex a_pattern("\\\"CAM-A\\\"\\s*:\\s*\\\"((?:\\\\.|[^\\\"])*)\\\"");
    const std::regex b_pattern("\\\"CAM-B\\\"\\s*:\\s*\\\"((?:\\\\.|[^\\\"])*)\\\"");
    std::smatch match;
    if (std::regex_search(body, match, a_pattern)) cam_a_ = JsonUnescape(match[1].str());
    if (std::regex_search(body, match, b_pattern)) cam_b_ = JsonUnescape(match[1].str());
}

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

std::optional<std::string> IdentityMap::FindAlias(std::string_view stable_identity) const {
    if (cam_a_ && *cam_a_ == stable_identity) return "CAM-A";
    if (cam_b_ && *cam_b_ == stable_identity) return "CAM-B";
    return std::nullopt;
}

std::optional<std::string> IdentityMap::FindIdentity(std::string_view alias) const {
    if (alias == "CAM-A") return cam_a_;
    if (alias == "CAM-B") return cam_b_;
    return std::nullopt;
}

void IdentityMap::ValidateBinding(std::string_view alias, std::string_view stable_identity) const {
    if (alias != "CAM-A" && alias != "CAM-B") {
        throw std::runtime_error("camera alias must be CAM-A or CAM-B");
    }
    if (stable_identity.empty()) {
        throw std::runtime_error("camera identity must not be empty");
    }

    if (const auto existing_alias = FindAlias(stable_identity)) {
        if (*existing_alias == alias) return;
        throw std::runtime_error("camera identity is already bound to a different alias");
    }

    const auto& target = alias == "CAM-A" ? cam_a_ : cam_b_;
    if (target) {
        throw std::runtime_error("camera alias is already bound; manual review is required");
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

const fs::path& IdentityMap::Path() const noexcept { return path_; }

} // namespace a0::phase0
