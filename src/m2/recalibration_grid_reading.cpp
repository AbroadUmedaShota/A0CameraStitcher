#include "a0/m2/experimental/recalibration_grid_reading.hpp"

#include <string>

namespace a0::m2::experimental::recalibration {

MatGridReading MatGridReadingOf(const grid_sheet_tilt::GridSheetTiltOutcome& outcome) {
    MatGridReading reading;
    if (outcome.refusal != grid_sheet_tilt::GridSheetRefusal::none || !outcome.tilt) {
        reading.refusal = std::string(grid_sheet_tilt::RefusalCode(outcome.refusal));
        return reading;
    }
    const auto& tilt = *outcome.tilt;
    const auto& evidence = outcome.evidence;
    reading.measured = true;
    reading.lattice_to_plane = tilt.lattice_to_plane;
    reading.tilt_deg_by_method = {evidence.tilt_deg_fit, evidence.tilt_deg_nodes, evidence.tilt_deg_vanishing};
    reading.tilt_deg = tilt.tilt_deg;
    reading.method_spread_deg = evidence.method_spread_deg;
    reading.fit.rms_px = evidence.residual_rms_px;
    reading.fit.max_px = evidence.residual_max_px;
    reading.fit.points = static_cast<unsigned>(evidence.used_points);
    reading.visible_fraction = evidence.visible_fraction;
    reading.lines = {static_cast<unsigned>(evidence.lines[0]), static_cast<unsigned>(evidence.lines[1])};
    reading.settle_step_px = evidence.fit_last_step_px;
    reading.nodes.reserve(tilt.intersections.size());
    for (const auto& node : tilt.intersections)
        reading.nodes.push_back(mat::IntersectionNode{node.i, node.j, mat::Point{node.normalised.x, node.normalised.y}});
    return reading;
}

MatGridReading ReadMatGridWith(const render::BgrImage& picture, std::string_view camera, const render::CameraProjection& projection,
    const grid_sheet_tilt::GridSheetTiltSettings& settings) {
    const grid_sheet_tilt::GridSheetProfile profile{projection, picture.width, picture.height};
    return MatGridReadingOf(grid_sheet_tilt::MeasureGridSheetTilt(camera, grid_sheet_tilt::ViewOf(picture), profile, settings));
}

grid_sheet_tilt::GridSheetTiltSettings MatGridReadingSettings() {
    auto settings = grid_sheet_tilt::WorkingDraftSettings();
    settings.acceptance.max_method_spread_deg = kMatGridMethodSpreadLimitDeg;
    settings.acceptance.max_residual_rms_px = kMatGridFitRmsLimitPx;
    return settings;
}

MatGridReading ReadMatGrid(const render::BgrImage& picture, std::string_view camera, const render::CameraProjection& projection) {
    // The calibration is not stopped for the three ways of getting the tilt differing by more than the tilt display's line: the spread goes on as
    // the tilt's uncertainty (the stop line of the tilt reads it), and the job says so above kMatGridMethodSpreadUsualDeg. Nor is it stopped for
    // points that lie a little further from the fitted lattice than the tilt display takes: the job says so above kMatGridFitRmsUsualPx.
    return ReadMatGridWith(picture, camera, projection, MatGridReadingSettings());
}

}   // namespace a0::m2::experimental::recalibration
