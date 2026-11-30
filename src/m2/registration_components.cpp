#include "a0/m2/experimental/capture_registration.hpp"
#include "a0/m2/experimental/content_registration.hpp"
#include "registration_orientation_math.hpp"

#include <array>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <vector>

// Four small pure functions that the confirmed position's checks, the hand step and the window's live path call, kept apart from the two
// libraries that hold the estimator and the capture's decision so that a program that only needs these four does not take those libraries
// with it. The declarations stay where they were (capture_registration.hpp, content_registration.hpp). No estimator, no seam gate, no file.
namespace a0::m2::experimental {
namespace {
namespace cr=content_registration;
}
std::vector<cr::ComponentCheck> RegistrationComponentsFromBase(const cr::PoseParameters& pose,const cr::PoseParameters& base,const cr::RegistrationEnvelope& envelope){
    const auto check=[](cr::EnvelopeComponent component,double value,double limit){
        if(!std::isfinite(value) || !(limit>0))throw std::invalid_argument("components need a finite pose and a set envelope");
        return cr::ComponentCheck{component,value,limit,value>limit};
    };
    return {
        check(cr::EnvelopeComponent::position,std::hypot(pose.tx_mm-base.tx_mm,pose.ty_mm-base.ty_mm),envelope.position_mm),
        check(cr::EnvelopeComponent::rotation,std::abs(pose.rz_deg-base.rz_deg),envelope.rotation_deg),
        check(cr::EnvelopeComponent::tilt,std::hypot(pose.rx_deg-base.rx_deg,pose.ry_deg-base.ry_deg),envelope.tilt_deg),
        check(cr::EnvelopeComponent::height,std::abs(pose.tz_percent-base.tz_percent),envelope.height_percent),
    };
}
}  // namespace a0::m2::experimental

namespace a0::m2::experimental::content_registration {
namespace {
using render::Matrix3;
using render::Point;
using detail::kDegrees;
using detail::Centre;
using detail::CalibratedCentreOf;
using detail::Unit;
using detail::Wrap;
}

std::string_view EnvelopeComponentCode(EnvelopeComponent component) {
    switch (component) {
    case EnvelopeComponent::position: return "position";
    case EnvelopeComponent::rotation: return "rotation";
    case EnvelopeComponent::tilt: return "tilt";
    case EnvelopeComponent::height: return "height";
    case EnvelopeComponent::surface_height: return "surface-height";
    case EnvelopeComponent::surface_tilt: return "surface-tilt";
    }
    throw std::invalid_argument("unknown envelope component");
}

CameraOrientation OrientationOf(const render::CameraProjection& camera) {
    CameraOrientation o;
    const Centre c = CalibratedCentreOf(camera);
    o.centre_mm = c.xy; o.height_mm = c.height;
    const Matrix3 inverse = render::Invert(camera.document_to_image);
    const auto document_of = [&](double u, double v) {
        const double w = inverse[6]*u+inverse[7]*v+inverse[8];
        return Point{(inverse[0]*u+inverse[1]*v+inverse[2])/w, (inverse[3]*u+inverse[4]*v+inverse[5])/w};
    };
    // The optical axis meets the table where the principal point looks (the lens leaves the principal point in place).
    const auto& i = camera.intrinsics;
    const Point axis = document_of(i.cx_pixels, i.cy_pixels);
    const Point lean{axis.x-c.xy.x, axis.y-c.xy.y};
    o.tilt_deg = std::atan2(std::hypot(lean.x, lean.y), c.height)/kDegrees;
    o.lens_direction = Unit(lean);
    // The image x axis over the drawing, a small step from the principal point.
    const Point step = document_of(i.cx_pixels+0.01*i.fx_pixels, i.cy_pixels);
    o.rotation_clockwise_deg = Wrap(std::atan2(step.y-axis.y, step.x-axis.x)/kDegrees);
    return o;
}

RelativeOrientation RelativeOrientationOf(const CameraOrientation& a, const CameraOrientation& b) {
    RelativeOrientation r;
    r.rotation_clockwise_deg = Wrap(b.rotation_clockwise_deg-a.rotation_clockwise_deg);
    // Unit optical axes toward the table: (tan(tilt) direction, -1), normalized.
    const auto axis = [](const CameraOrientation& o) {
        const double t = std::tan(o.tilt_deg*kDegrees);
        const double n = std::sqrt(1+t*t);
        return std::array<double,3>{t*o.lens_direction.x/n, t*o.lens_direction.y/n, -1/n};
    };
    const auto ua = axis(a), ub = axis(b);
    const double dot = ua[0]*ub[0]+ua[1]*ub[1]+ua[2]*ub[2];
    const double cx = ua[1]*ub[2]-ua[2]*ub[1], cy = ua[2]*ub[0]-ua[0]*ub[2], cz = ua[0]*ub[1]-ua[1]*ub[0];
    r.tilt_deg = std::atan2(std::sqrt(cx*cx+cy*cy+cz*cz), dot)/kDegrees;
    r.tilt_direction = Unit({ub[0]-ua[0], ub[1]-ua[1]});
    return r;
}
}  // namespace a0::m2::experimental::content_registration
