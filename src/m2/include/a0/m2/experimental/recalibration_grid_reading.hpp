#pragma once

// The grid reading of the one-button recalibration (#434): one photograph of the mat is measured with the grid sheet tilt measurement
// (docs/design/grid-sheet-tilt.md) and the result is copied into the recalibration's own plain values (MatGridReading). The recalibration never
// sees the measurement's result types, and the measurement never sees the recalibration.
//
// Only the targets named in A0_GRID_SHEET_TILT_ALLOWED_USERS in CMakeLists.txt may link this library.
//
// The same working settings as the preview's level display are used (grid_sheet_tilt::WorkingDraftSettings); the recalibration has no values of its own
// for the detection. Two of the acceptance lines are wider for a calibration, so that it is not stopped where a reading can still be made (#470): the
// spread of the three ways of getting the tilt (kMatGridMethodSpreadLimitDeg) and the points' distance to the fitted lattice (kMatGridFitRmsLimitPx).
// Between the level display's line and the wider one the job offers its candidate with a warning. A refusal of the measurement is a reading with `measured` false and the measurement's own refusal code, not an exception. What the
// measurement treats as a programming error (an empty picture, a profile without a valid focal length) still throws std::invalid_argument.

#include "a0/m2/document_render.hpp"
#include "a0/m2/experimental/fixed_composite_recalibration.hpp"
#include "a0/m2/experimental/grid_sheet_tilt.hpp"

#include <string_view>

namespace a0::m2::experimental::recalibration {

// The shape of RecalibrationComputation::measure_grid: the picture (stored pixel order, the size the profile was calibrated for), the camera's alias and
// its projection from the profile in force.
[[nodiscard]] MatGridReading ReadMatGrid(const render::BgrImage& picture, std::string_view camera, const render::CameraProjection& projection);

// The settings that ReadMatGrid measures with: the working settings of the grid sheet tilt measurement, with the two lines that the calibration
// reads past (the spread of the three ways of getting the tilt up to kMatGridMethodSpreadLimitDeg, the points' distance to the fitted lattice
// up to kMatGridFitRmsLimitPx; the job offers such a reading with a warning). The level display keeps the working settings as they are.
[[nodiscard]] grid_sheet_tilt::GridSheetTiltSettings MatGridReadingSettings();

// The same with the settings given (the tests draw small pictures and scale the numbers that count pixels).
[[nodiscard]] MatGridReading ReadMatGridWith(const render::BgrImage& picture, std::string_view camera, const render::CameraProjection& projection,
    const grid_sheet_tilt::GridSheetTiltSettings& settings);

// The copy alone: a refused outcome gives `measured` false and its refusal code, an outcome with a value gives the lattice map, the three tilts, the
// residual, the visible share, the intersections (own indices, undistorted normalised point) and how far the last step of the fit moved the lines.
[[nodiscard]] MatGridReading MatGridReadingOf(const grid_sheet_tilt::GridSheetTiltOutcome& outcome);

}   // namespace a0::m2::experimental::recalibration
