// What a pair capture and the live view hand each other (live_capture_handoff.hpp, #437): the grant of the live position machine as the
// report's confirmed position, every field, and a verified record given back to a live runtime at the levels confirmed, G4 and
// photo-corrected, a runtime that is absent, and a position set by hand that a record corrected from the photos does not move. The functions
// are the ones that the development preview's window and the operator app's capture call. A synthetic rig; no file, camera, clock or window.
#include "a0/phase0/experimental/live_capture_handoff.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

using namespace a0::phase0::experimental;
namespace ex = a0::m2::experimental;
namespace render = a0::m2::render;
namespace cr = a0::m2::experimental::content_registration;
using Pose = cr::PoseParameters;

namespace {
int checks = 0, failures = 0;
void Check(bool value, const char* what) {
    ++checks;
    if (!value) {
        ++failures;
        std::cerr << "FAILED: " << what << '\n';
    }
}
#define CHECK(expr) Check((expr), #expr)

const std::string kSha(64, 'd');

// A pinhole camera over the table, as the runtime's own tests build it: the runtime reads camera A's direction from the profile.
using Mat = std::array<double, 9>;
Mat Mul(const Mat& a, const Mat& b) {
    Mat r{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            for (int k = 0; k < 3; ++k) r[i * 3 + j] += a[i * 3 + k] * b[k * 3 + j];
    return r;
}
render::CameraProjection Camera(double x0, double y0, double height) {
    constexpr double fx = 6000, fy = 6000, cx = 3680, cy = 2456;
    const Mat r{1, 0, 0, 0, 1, 0, 0, 0, 1};
    const std::array<double, 3> t{-(r[0] * x0 + r[1] * y0 + r[2] * (-height)), -(r[3] * x0 + r[4] * y0 + r[5] * (-height)),
        -(r[6] * x0 + r[7] * y0 + r[8] * (-height))};
    const Mat cam{r[0], r[1], t[0], r[3], r[4], t[1], r[6], r[7], t[2]};
    Mat h = Mul(Mat{fx, 0, cx, 0, fy, cy, 0, 0, 1}, cam);
    for (auto& v : h) v /= h[8];
    return render::CameraProjection(render::CameraIntrinsics(fx, fy, cx, cy), render::LensDistortion(0, 0, 0, 0, 0), h);
}
render::DocumentRenderParameters Profile() {
    const render::OutputRaster raster{render::DocumentRegionUm{450000, 60000, 650000, 160000}, 254, 2000, 1000};
    return {raster, Camera(520, 110, 1100), Camera(580, 110, 1100), a0::m2::StitchLayout::camera_a_left_camera_b_right,
        render::Resampling::bilinear};
}

// A runtime of the condition kSha (base pose 0, no live estimate, as the operator app runs it), from the machine of a session before.
std::unique_ptr<LiveRegistrationRuntime> Runtime(std::optional<LivePlacementMachine> carry, std::vector<std::string>& log) {
    LiveRegistrationRuntime::Config config;
    config.base_pose = Pose{};
    config.live_enabled = false;
    config.condition_sha256 = kSha;
    config.placement = std::move(carry);
    config.log = [&log](const std::string& line) { log.push_back(line); };
    return std::make_unique<LiveRegistrationRuntime>(std::move(config), Profile());
}

ex::RegisteredMapping Moved(double tx_mm, double rz_deg) {
    Pose pose{};
    pose.tx_mm = tx_mm;
    pose.rz_deg = rz_deg;
    return ex::RegisteredMapping{pose, ex::SurfacePlane{}, std::nullopt};
}

// A verified record of the condition kSha at `level` made with `mapping`, given the position of serial `given` (none: no position given).
ex::SavedFixedCompositeRegistration Record(ex::GeometryLevel level, const ex::RegisteredMapping& mapping, std::optional<std::uint64_t> given,
    const std::string& sha = kSha) {
    ex::SavedFixedCompositeRegistration record;
    record.condition_sha256 = sha;
    record.raster = render::OutputRaster{render::DocumentRegionUm{450000, 60000, 650000, 160000}, 254, 2000, 1000};
    record.registration.level.level = level;
    record.registration.level.mapping = mapping;
    if (given) {
        ex::ConfirmedPosition position;
        position.mapping = ex::RegisteredMapping{Pose{}, ex::SurfacePlane{}, std::nullopt};
        position.serial = *given;
        position.condition_sha256 = sha;
        record.registration.confirmed_position = position;
        record.registration.confirmed_check = ex::ConfirmedPositionCheck{level == ex::GeometryLevel::confirmed, 1.5};
    }
    return record;
}

bool SameBits(double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }
bool SameBits(const ex::RegisteredMapping& a, const ex::RegisteredMapping& b) {
    const auto& p = a.pose;
    const auto& q = b.pose;
    return SameBits(p.rx_deg, q.rx_deg) && SameBits(p.ry_deg, q.ry_deg) && SameBits(p.rz_deg, q.rz_deg) && SameBits(p.tx_mm, q.tx_mm) &&
        SameBits(p.ty_mm, q.ty_mm) && SameBits(p.tz_percent, q.tz_percent) && SameBits(a.surface.h0_mm, b.surface.h0_mm) &&
        SameBits(a.surface.slope_x, b.surface.slope_x) && SameBits(a.surface.slope_y, b.surface.slope_y) &&
        a.parallax.has_value() == b.parallax.has_value();
}

// Every field of the grant reaches the confirmed position, bit for bit, and each source has the report's word of the same spelling.
void GrantIsCopied() {
    LivePlacementGrant grant;
    grant.mapping.pose = Pose{-0.0, 0.125, -1.0 / 3.0, 1e-300, -7.5, std::numeric_limits<double>::denorm_min()};
    grant.mapping.surface = ex::SurfacePlane{0.3, -0.0, 2e-5};
    grant.serial = 0xFFFFFFFFFFFFull;
    grant.source = LivePlacementSource::manual;
    grant.base_source = LivePlacementSource::after_capture;
    grant.hand_entered = ex::HandCounts{12, -4, 4};
    grant.condition_sha256 = std::string(64, 'e');
    const auto position = ConfirmedPositionOfGrant(grant);
    CHECK(SameBits(position.mapping, grant.mapping));
    CHECK(position.serial == grant.serial && position.condition_sha256 == grant.condition_sha256);
    CHECK(position.source == ex::ConfirmedPositionSource::manual);
    CHECK(position.base_source == ex::ConfirmedPositionSource::after_capture);
    CHECK(position.manual_entered && *position.manual_entered == *grant.hand_entered);

    LivePlacementGrant plain;
    plain.serial = 2;
    plain.source = LivePlacementSource::fixed_condition;
    const auto own = ConfirmedPositionOfGrant(plain);
    CHECK(own.source == ex::ConfirmedPositionSource::fixed_condition && !own.base_source && !own.manual_entered && own.serial == 2);

    for (const auto source : {LivePlacementSource::fixed_condition, LivePlacementSource::auto_start, LivePlacementSource::auto_button,
             LivePlacementSource::after_capture, LivePlacementSource::manual})
        CHECK(ex::ConfirmedPositionSourceCode(ConfirmedSourceOf(source)) == LivePlacementSourceCode(source));

    bool refused = false;
    try {
        (void)ConfirmedSourceOf(static_cast<LivePlacementSource>(99));
    } catch (const std::logic_error&) {
        refused = true;
    }
    CHECK(refused);
}

// No live session: nothing is applied, and the fields are made from the record as with one.
void NoRuntime() {
    const auto record = Record(ex::GeometryLevel::photo_corrected, Moved(0.75, 0.0), 4);
    const auto handoff = ApplyCaptureRecordToLive(nullptr, record);
    CHECK(!handoff.applied && handoff.level == "photo-corrected" && handoff.given_serial == std::optional<std::uint64_t>(4));
    CHECK(handoff.layer_two_max_px == LivePlacementLayerTwoMaxPx(record.registration.level.mapping,
        record.registration.parallax.summary.max_shift_px));
    const auto none = ApplyCaptureRecordToLive(nullptr, Record(ex::GeometryLevel::g4, Moved(0.0, 0.0), std::nullopt));
    CHECK(!none.applied && none.level == "G4" && !none.given_serial && !none.layer_two_max_px);
}

// The level confirmed (the JPEG was made with P) and G4 (the condition's own) are taken; P, its source and its serial stay.
void ConfirmedAndConditionAreTaken() {
    std::vector<std::string> log;
    const auto runtime = Runtime(std::nullopt, log);
    const auto before = runtime->Status().placement;
    const auto confirmed = ApplyCaptureRecordToLive(runtime.get(), Record(ex::GeometryLevel::confirmed, before.mapping, before.serial));
    auto after = runtime->Status().placement;
    CHECK(confirmed.applied && confirmed.level == "confirmed");
    CHECK(after.serial == before.serial && after.source == before.source && LivePlacementSameMapping(after.mapping, before.mapping));
    CHECK(after.capture && after.capture->level == "confirmed" && after.capture->difference_px == std::optional<double>(1.5));
    CHECK(!after.photo_corrected_wanted);

    const auto own = ApplyCaptureRecordToLive(runtime.get(), Record(ex::GeometryLevel::g4, Moved(0.0, 0.0), before.serial));
    after = runtime->Status().placement;
    CHECK(own.applied && own.level == "G4" && after.serial == before.serial && !after.photo_corrected_wanted);

    // G1 to G3 were made with a position that the live view did not draw: refused, nothing changes.
    const auto g2 = ApplyCaptureRecordToLive(runtime.get(), Record(ex::GeometryLevel::g2, Moved(0.75, 0.0), before.serial));
    CHECK(!g2.applied && runtime->Status().placement.serial == before.serial);
    // Another condition's record: refused.
    const auto other = ApplyCaptureRecordToLive(runtime.get(),
        Record(ex::GeometryLevel::confirmed, before.mapping, before.serial, std::string(64, '9')));
    CHECK(!other.applied);
}

// The level photo-corrected: the corrected position waits to be drawn, P stays until then, and it is carried into the session that starts
// after the capture; once drawn, P is it with the source after-capture and the next serial.
void PhotoCorrectedIsTaken() {
    std::vector<std::string> log;
    const auto runtime = Runtime(std::nullopt, log);
    const auto before = runtime->Status().placement;
    const auto corrected = Moved(0.75, 0.05);
    const auto handoff = ApplyCaptureRecordToLive(runtime.get(), Record(ex::GeometryLevel::photo_corrected, corrected, before.serial));
    const auto taken = runtime->Status().placement;
    CHECK(handoff.applied && handoff.level == "photo-corrected");
    CHECK(taken.photo_corrected_wanted && SameBits(*taken.photo_corrected_wanted, corrected));
    CHECK(taken.serial == before.serial && taken.source == before.source && LivePlacementSameMapping(taken.mapping, before.mapping));

    // The session after the capture (the same condition) carries it once.
    std::vector<std::string> next_log;
    const auto next = Runtime(runtime->PlacementMachine(), next_log);
    const auto carried = next->Status().placement;
    CHECK(carried.photo_corrected_wanted && SameBits(*carried.photo_corrected_wanted, corrected));
    auto machine = next->PlacementMachine();
    machine.Committed();
    CHECK(machine.Source() == LivePlacementSource::after_capture && machine.Serial() == before.serial + 1 &&
        SameBits(machine.Placement(), corrected));

    // The same record again after that: the serial it was given is no longer P's, so it changes nothing.
    std::vector<std::string> again_log;
    const auto again = Runtime(machine, again_log);
    CHECK(!ApplyCaptureRecordToLive(again.get(), Record(ex::GeometryLevel::photo_corrected, Moved(1.5, 0.0), before.serial)).applied);
    CHECK(!again->Status().placement.photo_corrected_wanted && again->Status().placement.serial == before.serial + 1);
}

// A record corrected from the photos that does not name P's serial is refused (P changed since, or no position was given).
void PhotoCorrectedNeedsPsSerial() {
    std::vector<std::string> log;
    const auto runtime = Runtime(std::nullopt, log);
    const auto serial = runtime->Status().placement.serial;
    CHECK(!ApplyCaptureRecordToLive(runtime.get(), Record(ex::GeometryLevel::photo_corrected, Moved(0.75, 0.0), serial + 1)).applied);
    CHECK(!ApplyCaptureRecordToLive(runtime.get(), Record(ex::GeometryLevel::photo_corrected, Moved(0.75, 0.0), std::nullopt)).applied);
    CHECK(!runtime->Status().placement.photo_corrected_wanted);
}

// After a position was set by hand, a record corrected from the photos does not move it: P stays by hand, with its serial, and nothing waits.
void HandPositionIsNotMovedFromThePhotos() {
    LivePlacementMachine machine;
    machine.BeginSession(kSha, Pose{}, false);
    const auto stepped = Moved(1.0, 0.0);
    const LiveHandChecker checker = [&](const ex::RegisteredMapping&, const ex::HandCounts&) {
        LiveHandCheck check;
        check.status = LiveHandCheck::Status::accepted;
        check.mapping = stepped;
        return check;
    };
    const auto step = machine.HandStep(ex::HandCounts{12, 0, 0}, LiveHandContext{true, true}, checker);
    CHECK(step.outcome == LiveHandOutcome::accepted);
    machine.Committed();
    CHECK(machine.Source() == LivePlacementSource::manual);

    std::vector<std::string> log;
    const auto runtime = Runtime(machine, log);
    const auto before = runtime->Status().placement;
    CHECK(before.source == LivePlacementSource::manual);
    const auto handoff = ApplyCaptureRecordToLive(runtime.get(), Record(ex::GeometryLevel::photo_corrected, Moved(0.25, 0.0), before.serial));
    const auto after = runtime->Status().placement;
    CHECK(!handoff.applied);
    CHECK(after.source == LivePlacementSource::manual && after.serial == before.serial && LivePlacementSameMapping(after.mapping, stepped));
    CHECK(!after.photo_corrected_wanted && after.hand_entered && *after.hand_entered == (ex::HandCounts{12, 0, 0}));
}
} // namespace

int main() {
    try {
        GrantIsCopied();
        NoRuntime();
        ConfirmedAndConditionAreTaken();
        PhotoCorrectedIsTaken();
        PhotoCorrectedNeedsPsSerial();
        HandPositionIsNotMovedFromThePhotos();
    } catch (const std::exception& error) {
        std::cerr << "live capture handoff: " << error.what() << '\n';
        return 1;
    }
    std::cout << "live capture handoff: " << checks << " checks, " << failures << " failed\n";
    return failures == 0 ? 0 : 1;
}
