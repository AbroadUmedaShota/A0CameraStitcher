// The grid reading of the one-button recalibration (#434): what it copies from the grid sheet tilt measurement into the recalibration's own plain
// values. The pictures are drawn here (no file, no camera) at half size, so the numbers that count pixels are scaled as in the measurement's own tests.

#include "a0/m2/experimental/grid_sheet_tilt.hpp"
#include "a0/m2/experimental/recalibration_grid_reading.hpp"
#include "grid_sheet_scene.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string>

namespace gst = a0::m2::experimental::grid_sheet_tilt;
namespace rc = a0::m2::experimental::recalibration;
namespace render = a0::m2::render;
namespace gs = grid_scene;

namespace {
int checks = 0, failures = 0;
void Check(bool value, const std::string& what) {
    ++checks;
    if (!value) { ++failures; std::cerr << "FAIL " << what << '\n'; }
}

// The measurement's own tests' settings for a picture drawn at a scale (the acceptance values are made up for the tests).
gst::GridSheetTiltSettings TestSettings(double scale) {
    auto s = gst::WorkingDraftSettings();
    auto& d = s.detection;
    const auto at_least = [](double v, double floor) { return static_cast<std::uint32_t>(std::max(v, floor)); };
    d.pitch_min_px = 46 * scale; d.pitch_max_px = 128 * scale;
    d.window_min_points = at_least(3000 * scale, 60);
    d.direction_min_points = at_least(1000 * scale, 30);
    d.fit_min_inliers = at_least(200 * scale, 40);
    d.line_min_points = at_least(200 * scale, 30);
    d.coverage_cell_px = at_least(128 * scale, 8);
    d.flat_cell_min_points = at_least(150 * scale, 40);
    d.node_max_gap_px = std::max(15 * scale, 4.0);
    s.acceptance.min_ridge_points = 500;
    s.acceptance.min_lines_per_family = 12;
    s.acceptance.min_lattice_span = 12;
    s.acceptance.min_visible_fraction = 0.02;
    s.acceptance.max_residual_rms_px = 0.5;
    s.acceptance.max_method_spread_deg = 0.3;
    s.acceptance.max_off_lattice_cell_fraction = 0.1;
    s.acceptance.off_lattice_offset_px = std::max(4 * scale, 1.5);
    return s;
}

// A picture of a mat, and the same numbers as the measurement itself gives for it.
void ReadingEqualsMeasurement() {
    const gs::Rig rig = gs::MakeRig(0.5);
    const render::CameraProjection projection = gs::ProjectionOf(rig, gs::MakePose(0, 0, 1200, 180, 0.4, -0.3));
    gs::Scene scene;
    scene.rig = rig;
    scene.pose = gs::MakePose(0, 0, 1200, 180, 1.0, 1.0);
    scene.mat_deg = 37;
    const render::BgrImage picture = gs::Renderer(scene).Render();
    const auto settings = TestSettings(0.5);

    const auto direct = gst::MeasureGridSheetTilt("CAM-B", gst::ViewOf(picture), gst::GridSheetProfile{projection, rig.width, rig.height}, settings);
    const auto reading = rc::ReadMatGridWith(picture, "CAM-B", projection, settings);

    Check(direct.refusal == gst::GridSheetRefusal::none && direct.tilt.has_value(), "the drawn mat is measured");
    if (!direct.tilt) return;
    const auto& tilt = *direct.tilt;
    const auto& ev = direct.evidence;
    Check(reading.measured && reading.refusal.empty(), "the reading is measured, with no refusal");
    Check(reading.lattice_to_plane == tilt.lattice_to_plane, "the lattice map is the measurement's, bit for bit");
    Check(reading.tilt_deg == tilt.tilt_deg, "the reported tilt is the measurement's");
    Check(reading.tilt_deg_by_method[0] == ev.tilt_deg_fit && reading.tilt_deg_by_method[1] == ev.tilt_deg_nodes && reading.tilt_deg_by_method[2] == ev.tilt_deg_vanishing,
        "the three tilts are the fit's, the intersections' and the vanishing points', in that order");
    Check(reading.method_spread_deg == ev.method_spread_deg, "the spread between the three is the measurement's");
    Check(reading.fit.rms_px == ev.residual_rms_px && reading.fit.max_px == ev.residual_max_px && reading.fit.points == ev.used_points, "the residual is rms, largest and used points");
    Check(reading.visible_fraction == ev.visible_fraction, "the visible share is the measurement's");
    Check(reading.lines[0] == ev.lines[0] && reading.lines[1] == ev.lines[1], "the lines per family are the measurement's");
    Check(reading.settle_step_px == ev.fit_last_step_px, "the settle step is how far the last step of the fit moved the lines");
    Check(reading.nodes.size() == tilt.intersections.size() && reading.nodes.size() > 100, "all intersections are copied");
    bool same = reading.nodes.size() == tilt.intersections.size();
    for (std::size_t k = 0; same && k < reading.nodes.size(); ++k)
        same = reading.nodes[k].i == tilt.intersections[k].i && reading.nodes[k].j == tilt.intersections[k].j &&
               reading.nodes[k].normalised.x == tilt.intersections[k].normalised.x && reading.nodes[k].normalised.y == tilt.intersections[k].normalised.y;
    Check(same, "each intersection keeps its indices (i, j in this order) and its undistorted normalised point");
}

// A picture with no grid: the reading carries the measurement's own refusal code and no number.
void RefusalIsCarried() {
    const gs::Rig rig = gs::MakeRig(0.25);
    const render::CameraProjection projection = gs::ProjectionOf(rig, gs::MakePose(0, 0, 1200, 180, 0.4, -0.3));
    render::BgrImage blank;
    blank.width = rig.width;
    blank.height = rig.height;
    blank.bgr.assign(static_cast<std::size_t>(rig.width) * rig.height * 3, 90);
    const auto settings = TestSettings(0.25);
    const auto direct = gst::MeasureGridSheetTilt("CAM-A", gst::ViewOf(blank), gst::GridSheetProfile{projection, rig.width, rig.height}, settings);
    const auto reading = rc::ReadMatGridWith(blank, "CAM-A", projection, settings);
    Check(direct.refusal != gst::GridSheetRefusal::none, "a picture without lines is refused by the measurement");
    Check(!reading.measured && reading.refusal == gst::RefusalCode(direct.refusal) && !reading.refusal.empty(), "the reading is not measured and names the measurement's code");
    Check(reading.nodes.empty() && reading.tilt_deg == 0.0 && reading.lattice_to_plane == rc::MatGridReading{}.lattice_to_plane, "a refused reading carries no number");
    // The entry with the working settings gives the same refusal on this picture.
    const auto working = rc::ReadMatGrid(blank, "CAM-A", projection);
    Check(!working.measured && !working.refusal.empty(), "the entry with the working settings refuses a picture without lines");
}

// #470: the calibration reads a grid past the two lines of the working settings (the job offers such a reading with a warning instead of stopping);
// the working settings themselves, which the level display measures with, stay as they were.
void CalibrationReadsPastTheUsualLines() {
    const auto working = gst::WorkingDraftSettings();
    const auto reading = rc::MatGridReadingSettings();
    Check(working.acceptance.max_method_spread_deg == 0.3 && working.acceptance.max_residual_rms_px == 0.8, "the working settings keep their two lines (0.3 deg, 0.8 px)");
    Check(rc::kMatGridMethodSpreadUsualDeg == working.acceptance.max_method_spread_deg && rc::kMatGridFitRmsUsualPx == working.acceptance.max_residual_rms_px,
        "the calibration's usual values are the working settings' lines");
    Check(reading.acceptance.max_method_spread_deg == 1.0 && reading.acceptance.max_residual_rms_px == 1.2, "the calibration reads up to 1.0 deg of spread and 1.2 px of residual");
    Check(reading.acceptance.max_method_spread_deg == rc::kMatGridMethodSpreadLimitDeg && reading.acceptance.max_residual_rms_px == rc::kMatGridFitRmsLimitPx,
        "the calibration's settings carry its two limits");
    // Nothing else of the acceptance is changed.
    auto same = reading;
    same.acceptance.max_method_spread_deg = working.acceptance.max_method_spread_deg;
    same.acceptance.max_residual_rms_px = working.acceptance.max_residual_rms_px;
    Check(same.acceptance.min_ridge_points == working.acceptance.min_ridge_points && same.acceptance.min_lines_per_family == working.acceptance.min_lines_per_family &&
        same.acceptance.min_lattice_span == working.acceptance.min_lattice_span && same.detection.pitch_min_px == working.detection.pitch_min_px &&
        same.detection.pitch_max_px == working.detection.pitch_max_px, "the other settings are the working ones");
}
}  // namespace

int main() {
    ReadingEqualsMeasurement();
    RefusalIsCarried();
    CalibrationReadsPastTheUsualLines();
    std::cout << (checks - failures) << "/" << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
