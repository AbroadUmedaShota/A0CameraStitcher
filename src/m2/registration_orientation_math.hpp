#pragma once
#include "a0/m2/experimental/registration_pose.hpp"
#include "a0/m2/render.hpp"

#include <cmath>
#include <numbers>

// The small pieces of arithmetic that OrientationOf (registration_components.cpp) and content_registration.cpp both use. They are defined once,
// here, so that the direction, tilt and turn of a camera are defined in one place. Internal to src/m2: not installed, not part of the include
// directory of the libraries.
namespace a0::m2::experimental::content_registration::detail {
inline constexpr double kDegrees = std::numbers::pi/180.0;

// A centre here is registration_pose's CameraCentre with the table point as a Point.
struct Centre { render::Point xy{}; double height{}; };
inline Centre CentreOf(const CameraCentre& c) { return {{c.x_mm, c.y_mm}, c.height_mm}; }
// The calibrated centre of a camera (the zero pose of its own plane matrix).
inline Centre CalibratedCentreOf(const render::CameraProjection& camera) { return CentreOf(PoseModel(camera).Centre({})); }

inline render::Point Unit(render::Point v) {
    const double n = std::hypot(v.x, v.y);
    return n > 1e-12 ? render::Point{v.x/n, v.y/n} : render::Point{0, 0};
}
inline double Wrap(double degrees) {
    double v = std::fmod(degrees, 360.0);
    if (v <= -180.0) v += 360.0;
    if (v > 180.0) v -= 360.0;
    return v;
}
}  // namespace a0::m2::experimental::content_registration::detail
