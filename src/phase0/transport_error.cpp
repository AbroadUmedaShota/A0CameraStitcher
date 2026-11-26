#include "a0/phase0/transport_error.hpp"

#include <string>
#include <utility>

// Definition of TransportError, kept apart from phase0.cpp so that the WPD
// Camera Agent (which must not link the SDK transport or the rest of phase0.cpp)
// can link exactly this class together with the process lease.

namespace a0::phase0 {

TransportError::TransportError(
    std::string category,
    std::string message,
    SdkLoadStage load_stage)
    : std::runtime_error(std::move(message)),
      category_(std::move(category)),
      load_stage_(load_stage) {}

const std::string& TransportError::Category() const noexcept { return category_; }
SdkLoadStage TransportError::LoadStage() const noexcept { return load_stage_; }

} // namespace a0::phase0
