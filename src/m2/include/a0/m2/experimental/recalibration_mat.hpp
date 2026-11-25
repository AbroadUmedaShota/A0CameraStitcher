#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace a0::m2::experimental::recalibration::mat {
// The mat stage of the one-button recalibration (#434): the pure computation that turns the mat grid reading of two cameras into the
// two new document-to-image matrices and the numbers shown for each camera. The shared form is
//
//     one shape of the mat (aspect and angle of its cell, two numbers shared by both cameras)  x  one pose per camera,
//
// not one free homography per camera: a free 8-number fit would bake each camera's lens leftovers into the profile.
//
// Pure computation: no camera, no lens, no image, no file, no clock, no Win32. The grid reading arrives as 3x3 matrices (grid cells to
// the undistorted normalised plane of the camera); this header does not include the grid measurement parts and does not link them.
//
// Steps (the order is part of the contract; each is also callable alone so that tests can pin it):
//   1. NumberFromCurrent   the current calibration F predicts where each camera sees each point of a band of the drawing; over the four
//                          90-degree turns and the integer shifts, the numbering of camera B's grid is found that makes B agree with A.
//                          A turn and an integer taken from elsewhere (the content of the paper) are passed as a NumberChoice instead.
//   2. SharedShape         the 2x2 metric of each camera's first two grid columns (det 1), their mean, its symmetric square root S.
//   3. ApplyShape          each camera's two columns are replaced by s * Y * (Y^T Y)^(-1/2) * S with Y = X S^-1, holding one lattice point
//                          (the centre of the band, in the common grid) fixed.
//   4. FrameNearCurrent    the similarity document to common grid that is closest to F (complex least squares over samples of the drawing).
//   5. the matrices        documentToImage = K * (shaped grid to plane) * (that similarity), normalised to [2][2] = 1.
//
// Lines. The stop lines are one constant (kRecalibrationStopLines); no judgement here reads another number. An over-line or unmeasurable
// state is a refusal code and the result carries no matrix.

using Mat3 = std::array<double, 9>;   // row-major, like render::Matrix3
using Mat2 = std::array<double, 4>;   // row-major

struct Point {
    double x{}, y{};
};

// Where the stop lines are, in one place. Changed only by a reviewed commit; no file, option or screen sets them.
struct StopLines {
    double tilt_deg;              // a camera's tilt against the mat
    double bottom_cut_mm;         // how much of the bottom of the drawing is given up
    double right_edge_mm;         // the right edge's left-right mismatch against the square grid of the reference side
    double right_edge_error_mm;   // above this the right edge could not be measured
};
inline constexpr StopLines kRecalibrationStopLines{3.5, 35.0, 3.0, 1.0};

// The lines of the numbering, in grid cells. `fraction_cells`: the largest departure of one band point from the median fraction. A best
// candidate above it is not a decision. `second_ratio` and `second_floor_cells`: the second best candidate has to spread at least this
// many times as much as the best and at least this much. These two are provisional values, not yet a decision.
struct AlignmentLines {
    double fraction_cells;
    double second_ratio;
    double second_floor_cells;
};
inline constexpr AlignmentLines kAlignmentLines{0.25, 4.0, 0.25};

enum class Refusal {
    invalid_input,                // a matrix or a number is not finite or not invertible, or a sample set is too small
    not_positively_oriented,      // a camera's grid matrix is mirrored or places the grid behind the camera
    alignment_spread_over_line,   // the best numbering spreads more than kAlignmentLines.fraction_cells
    alignment_second_close,       // the second best numbering is not clearly worse than the best
    shape_degenerate,             // a camera's 2x2 metric or the shape step is not usable, or the step flipped the orientation
    frame_degenerate,             // the similarity to the current calibration could not be fitted
    tilt_exceeded,                // a camera's tilt, even by its lower bound, is over the line
    tilt_boundary,                // a camera's tilt with its uncertainty crosses the line: not shown to be inside
    bottom_cut_exceeded,
    right_edge_unmeasurable,      // the measurement error is over the line
    right_edge_exceeded,
    right_edge_too_few_nodes,
};
[[nodiscard]] std::string_view RefusalCode(Refusal refusal);

struct Finding {
    Refusal refusal{};
    int camera{-1};   // 0 or 1, or -1 when it is not one camera's
};

struct Intrinsics {
    double fx_pixels{}, fy_pixels{}, cx_pixels{}, cy_pixels{};
};

struct CameraInput {
    Intrinsics intrinsics;
    // The undistorted picture's size. Its four corners (the lens is not applied) give the corner movement.
    std::uint32_t image_width{}, image_height{};
    // The reading of the mat grid: grid cells (the integer lattice, one cell per step) to the undistorted normalised plane (x/z, y/z, 1).
    // The grid's numbering is the camera's own (its origin, and its axes up to 90-degree turns, are arbitrary).
    Mat3 lattice_to_plane{};
    // The current calibration's document (mm) to undistorted pixel matrix, as the profile holds it.
    Mat3 current_document_to_image{};
    // The tilt's uncertainty (the grid reading's method spread, degrees); the tilt line is compared with tilt +- this.
    double method_spread_deg{};
};

// Which camera sees a sample point of the drawing when the frame is fitted (the caller decides: the seam, the picture's margin).
struct DocumentSample {
    double x_mm{}, y_mm{};
    int camera{};   // 0 or 1
};

// The numbering of camera 1's grid in camera 0's grid: l_0 = Rot(turns) * l_1 + (shift_x, shift_y), Rot a turn by 90 degrees * turns.
struct NumberChoice {
    int turns{};   // 0..3
    int shift_x{}, shift_y{};
};

struct NumberCandidate {
    NumberChoice choice;
    Point fraction;           // the median of what is left of the difference after the integer shift (cells)
    double spread_cells{};    // the largest departure of one point from that median, over both axes
};

struct NumberingResult {
    bool decided{};
    bool forced{};                              // the choice was given, not found
    std::array<NumberCandidate, 4> candidates;  // best first; with a forced choice, [0] is the choice and the others are those of the search
    std::vector<Finding> findings;
};

struct Inputs {
    std::array<CameraInput, 2> camera;    // [0] is the reference camera (CAM-A), [1] the target (CAM-B)
    // The band of the drawing over which both cameras see the mat (document mm). It gives the numbering and the fixed point.
    std::vector<Point> numbering_band;
    // Samples of the whole drawing for the frame (the similarity closest to the current calibration).
    std::vector<DocumentSample> frame_samples;
    // The cell's size on the mat as it was made (mm). Reported against the fitted size; no decision reads it.
    double nominal_cell_mm{};
    // The numbering when it is known from elsewhere (the paper's content); empty: found from the current calibration.
    std::optional<NumberChoice> choice;
};

// The shape of a camera's grid columns: the 2x2 metric X^T X normalised to det 1, the ratio of the first column's length to the second's
// (sqrt(G00/G11)), and the angle between the columns (degrees; 90 for a square cell).
struct Shape {
    Mat2 metric{};
    double aspect{};
    double angle_deg{};
};

struct CornerMove {
    std::array<Point, 4> vector_mm{};   // the movement of each picture corner on the drawing (new minus current); order: (0,0) (w-1,0) (w-1,h-1) (0,h-1)
    std::array<double, 4> length_mm{};
    double max_mm{};
};

struct CameraNumbers {
    // Against the mat (the plane of the new matrix): the tilt of the optical axis from the mat's normal, the same as a small-angle lean of
    // the normal along the picture's right and down, and where the lens leans over the drawing (degrees from +x toward +y; the
    // drawing's frame). 0 and direction 0 for a level mat.
    double tilt_deg{};
    Point lean_image_deg{};
    double lean_direction_drawing_deg{};
    Point lean_drawing_deg{};          // tilt_deg * the unit direction, in the drawing's frame
    // What the current calibration's matrix corrects (its own plane's tilt, in the same words), and what it leaves: the angle between the
    // two planes' normals, and the same as a vector in the drawing's frame (mat minus current).
    double current_tilt_deg{};
    Point current_lean_drawing_deg{};
    double remainder_deg{};
    Point remainder_lean_drawing_deg{};
    // The angle between the new matrix's plane and the mat's: 0 by construction (a check of the construction, not a measurement).
    double remainder_after_deg{};
    Shape own_shape;                   // this camera's own shape, in the common grid, before the shared one replaced it
    CornerMove corners;
};

struct Frame {
    double cell_mm{};                  // 1 / |alpha|
    double angle_deg{};                // the turn of the drawing against the grid
    Point translation_cells{};
    double residual_rms_mm[2]{};       // the fit's residual over the samples of camera 0 and of camera 1
    double residual_max_mm[2]{};
    std::array<unsigned, 2> samples{};
    Mat3 document_to_lattice{};        // the similarity as a 3x3
    double cell_ratio_to_nominal{};    // 0 when no nominal cell was given
};

struct Matrices {
    std::array<Mat3, 2> document_to_image;   // normalised to [2][2] = 1
    std::array<Mat3, 2> shaped_grid_to_plane;// common grid to plane, after the shared shape
    std::array<Mat3, 2> free_grid_to_plane;  // common grid to plane, before it (camera 1's with the numbering in it)
};

struct Result {
    bool ok{};
    std::vector<Finding> findings;           // why not, when it is not ok (also what is only a number)
    NumberingResult numbering;
    Shape shared_shape;                      // the metric S^2 of the shared shape
    Mat2 shared_root{};                      // S, the symmetric square root of the shared metric
    Point fixed_point_cells{};               // c0, in the common grid
    Frame frame;
    std::array<CameraNumbers, 2> camera;
    std::optional<Matrices> matrices;        // only when ok
};

// ---- the steps ----------------------------------------------------------------------------------------------------------------

// Where camera `c` sees the document point, in the camera's own grid cells, by the current calibration.
[[nodiscard]] Point CurrentLatticeOf(const CameraInput& camera, Point document_mm);

// Step 1. Needs at least 4 band points. `findings` is empty when decided.
[[nodiscard]] NumberingResult NumberFromCurrent(const Inputs& inputs);

// The matrix that takes the common grid (camera 0's frame) to camera 1's own grid: l_1 = Rot^T (l_0 - shift).
[[nodiscard]] Mat3 CommonToTarget(const NumberChoice& choice);

// Step 2: the metric of a 3x2 block (the first two columns of a grid matrix).
[[nodiscard]] Shape ShapeOf(const Mat3& grid_to_plane);
// The symmetric square root of the mean of two metrics, normalised to det 1.
[[nodiscard]] Mat2 SharedRoot(const Mat2& metric_a, const Mat2& metric_b);

// Step 3: the grid matrix with its two columns replaced by the shape (the identity as `shared_root` makes a square sheet), the grid
// point `fixed` holding its place.
// Throws std::invalid_argument when a matrix is not usable; the orientation is the caller's to compare.
[[nodiscard]] Mat3 ApplyShape(const Mat3& grid_to_plane, Point fixed, const Mat2& shared_root);

// Step 4: the similarity closest to the current calibration, with the shaped matrices of the two cameras in the common grid.
[[nodiscard]] std::optional<Frame> FrameNearCurrent(const Inputs& inputs, const std::array<Mat3, 2>& shaped);

// The whole stage. A refusal, an over-line tilt or a boundary tilt leaves `matrices` empty and says why in `findings`.
[[nodiscard]] Result Build(const Inputs& inputs);

// ---- the lines -----------------------------------------------------------------------------------------------------------------

enum class LineState { inside, boundary, exceeded };
// A tilt against its line with its uncertainty: inside when value + u is at most the line, exceeded when value - u is over it,
// boundary otherwise.
[[nodiscard]] LineState CompareTilt(double tilt_deg, double uncertainty_deg, double line_deg = kRecalibrationStopLines.tilt_deg);
// A value without an uncertainty: inside when at most the line, exceeded when over it.
[[nodiscard]] LineState CompareValue(double value, double line);

// A refusal for a value that is over its line, or none: the bottom cut (mm).
[[nodiscard]] std::optional<Refusal> JudgeBottomCut(double cut_mm);

// The right edge's mismatch (D-4). Nodes of the mat grid as measured on the drawing of the new candidate: the integer index in the common
// grid and the position (mm; x right, y down).
struct GridNode {
    int i{}, j{};
    double x_mm{}, y_mm{};
};
struct RightEdgeResult {
    bool measured{};
    std::vector<Finding> findings;
    double value_mm{};                // the largest |left-right difference| over the rows
    double row_spread_mm{};           // largest minus smallest row difference
    double reference_fit_max_mm{}, reference_fit_rms_mm{};
    double error_mm{};                // the larger of the row spread and the reference fit's largest residual
    double cell_mm{};
    unsigned rows{};
};
// `reference` are the nodes of the reference side (camera 0's), from which the square grid (cell, direction, phase) is fitted as a
// similarity; `edge` the nodes of the target side at the right edge. A row is the set of edge nodes with the same j; its difference is the mean
// of (measured x - x of the fitted square grid at the node's index) over its nodes. Needs at least 4 reference nodes (not collinear) and 2 rows.
[[nodiscard]] RightEdgeResult MeasureRightEdge(const std::vector<GridNode>& reference, const std::vector<GridNode>& edge);

// ---- exposed for the tests -----------------------------------------------------------------------------------------------------
[[nodiscard]] Mat3 Multiply(const Mat3& a, const Mat3& b);
[[nodiscard]] Mat3 Invert(const Mat3& a);   // throws std::invalid_argument when singular or not finite
[[nodiscard]] bool PositivelyOriented(const Mat3& grid_to_plane);
}
