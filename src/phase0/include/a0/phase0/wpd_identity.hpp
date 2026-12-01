#pragma once

// The local identity map and the WPD stable identity, moved unchanged out of
// phase0.hpp and wpd_transport.hpp. They are small on purpose: this header does not
// declare anything that deletes, captures or reads the environment, and its
// definitions read and write the map file only: wpd_identity.cpp reads it, and
// wpd_identity_write.cpp (Save and Bind) writes it. phase0.hpp and
// wpd_transport.hpp include this header.

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace a0::phase0 {

// Derives a local-only WPD identity from the camera-reported serial property.
// PnP device instance IDs are excluded because they can follow a USB port.
[[nodiscard]] std::string DeriveWpdStableIdentity(std::string_view device_serial_utf8);

class IdentityMap {
public:
    explicit IdentityMap(std::filesystem::path path);
    // Constructs a read-only snapshot from bindings already parsed and
    // validated by a stricter product boundary. It does not read or write the
    // backing file.
    IdentityMap(
        std::filesystem::path path,
        std::optional<std::string> cam_a,
        std::optional<std::string> cam_b);
    [[nodiscard]] std::optional<std::string> FindAlias(std::string_view stable_identity) const;
    [[nodiscard]] std::optional<std::string> FindIdentity(std::string_view alias) const;
    void ValidateBinding(std::string_view alias, std::string_view stable_identity) const;
    void Bind(std::string_view alias, std::string_view stable_identity);
    [[nodiscard]] const std::filesystem::path& Path() const noexcept;

private:
    void Load();
    void Save() const;
    std::filesystem::path path_;
    std::optional<std::string> cam_a_;
    std::optional<std::string> cam_b_;
};

} // namespace a0::phase0
