#pragma once

// Sha256Hex, declared here instead of in phase0.hpp (moved unchanged). phase0.hpp
// includes this header.

#include <string>
#include <vector>

namespace a0::phase0 {

[[nodiscard]] std::string Sha256Hex(const std::vector<unsigned char>& bytes);

} // namespace a0::phase0
