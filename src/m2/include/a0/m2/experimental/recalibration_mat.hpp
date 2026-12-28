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
//     one shape of the mat (the two principal stretches of its cell, numbers shared by both cameras)  x  one pose per camera,
//
// not one free homography per camera: a free 8-number fit would bake each camera's lens leftovers into the profile.
//
// Pure computation: no camera, no lens, no image, no file, no clock, no Win32. The grid reading arrives as 3x3 matrices (grid cells to
// the undistorted normalised plane of the camera); this header does not include the grid measurement parts and does not link them.
//
// Steps (the order is part of the contract; each is also callable alone so that tests can pin it):
//   0. the numbers that the grid reading and the current calibration alone decide: the tilt, its direction in the picture, what the current
//                          calibration corrects and what it leaves. The tilt line is judged here, before anything else can refuse.
//   1. NumberFromCurrent   the current calibration F predicts where each camera sees each point of a band of the drawing; over the four
//                          90-degree turns and the integer shifts, the numbering of camera B's grid is found that makes B agree with A.
//                          A turn and an integer taken from elsewhere (the content of the paper) are passed as a NumberChoice instead.
//   2. SharedShape         the 2x2 metric of each camera's first two grid columns (det 1), their mean, its symmetric square root S.
//   3. ApplyShape          each camera's two columns are replaced by s * Y * (Y^T Y)^(-1/2) * S with Y = X S^-1, holding one lattice point
//                          (the centre of the band, in the common grid, as camera 0 predicts it) fixed.
//   4. FrameNearCurrent    the similarity document to common grid that is closest to F over camera 0's samples (complex least squares);
//                          camera 1's samples are not fitted, they say how far camera 1 moved from F.
//   5. the matrices        documentToImage = K * (shaped grid to plane) * (that similarity), normalised to [2][2] = 1.
//
// Lines. The stop lines are one constant (kRecalibrationStopLines); no judgement here reads another number. An over-line or unmeasurable
// state is a refusal code and the result carries no matrix. The tilt is the exception when the caller says so (Inputs::tilt_line_refuses
// false): a tilt over its line is then listed in Result::over_line, the result carries its matrices, and the caller says what was found.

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

// The lines of the numbering, in grid cells. `fraction_cells`: the largest departure of one band point from the median fraction, and also the
// largest component (by absolute value) of the median fraction itself; a best candidate above either is not a decision. `second_ratio` and
// `second_floor_cells`: the second best candidate has to spread at least this many times as much as the best and at least this much.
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
    alignment_fraction_over_line, // the median fraction of the best numbering is more than kAlignmentLines.fraction_cells off an integer
    alignment_second_close,       // the second best numbering is not clearly worse than the best
    shape_degenerate,             // a camera's 2x2 metric or the shape step is not usable, or the step flipped the orientation
    frame_degenerate,             // the similarity to the current calibration could not be fitted (camera 1: it has no sample to be compared with)
    tilt_exceeded,                // a camera's tilt, even by its lower bound, is over the line
    tilt_boundary,                // a camera's tilt with its uncertainty crosses the line: not shown to be inside
    bottom_cut_exceeded,
    right_edge_unmeasurable,      // the measurement error is over the line
    right_edge_exceeded,
    right_edge_too_few_nodes,
    turn_undecided,               // a numbering taken from the paper's content: the current calibration's own search could not tell its best turn from the second best
    turn_differs,                 // a numbering taken from the paper's content: its turn is not the one that the current calibration's own search found
    paper_shift_over_line,        // the paper's shift of camera 1 is more than kAlignmentLines.fraction_cells of a cell
    paper_shift_doubtful,         // the paper's shift could not be measured, and not for want of marks alone
    paper_shift_not_measured,     // the paper's shift could not be measured for want of marks, and the check of the new profile could not be made either: nothing confirms the numbering
};
// The codes of this stage all begin with "mat-", so that none of them can be taken for a code of the recalibration of one camera.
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
    // The search alone, whatever was given: whether its second best candidate is clearly worse than its best (the third of the three
    // judgements), that is, whether the turn that it found means anything. A caller that takes the turn from elsewhere compares it with the
    // found one only when this is true.
    bool current_turn_decided{};
    bool forced_turn_differs_from_current{};    // a choice was given and its turn is not the search's best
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
    // Whether a tilt over its line (or on its boundary) is a refusal (`findings`, no matrices), as it always was. False: such a tilt is listed in
    // Result::over_line and the stage goes on; the caller offers what is made with that warning. A tilt that is not finite is then refused as
    // invalid input (it is neither inside nor over a line).
    bool tilt_line_refuses{true};
};

// The shape of a camera's grid columns, in the common grid: the 2x2 metric X^T X normalised to det 1, and two numbers that do not depend on how the
// grid is numbered. `stretch_ratio` r is the ratio of the two principal stretches (the larger eigenvalue of the metric, 1 or more) and
// `stretch_direction_deg` the direction of the larger stretch on the drawing, degrees from the drawing's x toward its y (down), 0 or more and
// under 180; it is absent when the metric is a circle (there is no direction) and until a frame is known. `aspect` and `skew_deg` are
// diagnostics in the numbering of the common grid (they swap with a quarter turn of the numbering): the length of the second column over the
// first, and 90 degrees minus the angle between the columns (signed).
struct Shape {
    Mat2 metric{};
    double stretch_ratio{};
    std::optional<double> stretch_direction_deg;
    double aspect{};
    double skew_deg{};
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
    // The same reading in this camera's own numbering (what the grid measurement saw), and the turn from that numbering to the common one.
    Shape evidence_shape;
    int evidence_turns_to_common{};
    CornerMove corners;
};

struct Frame {
    double cell_mm{};                  // 1 / |alpha|
    double angle_deg{};                // the turn of the drawing against the grid
    Point translation_cells{};
    // The frame is fitted to camera 0's samples only. residual_*_mm[0] is the fit's residual; [1] is how far camera 1's samples are from the
    // frame, that is, how far camera 1 moved from the current calibration.
    double residual_rms_mm[2]{};
    double residual_max_mm[2]{};
    std::array<unsigned, 2> samples{};   // the samples of each camera
    unsigned fit_samples{};              // the samples that decided the frame (camera 0's)
    std::optional<double> camera_one_cell_mm;   // the cell of a frame fitted to camera 1's samples alone (a diagnostic; absent with fewer than 3 samples)
    int turns_to_drawing{};              // see TurnsToDrawing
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
    // The tilts over their line (tilt_exceeded, tilt_boundary, with the camera) when the line does not refuse (Inputs::tilt_line_refuses false).
    // They do not make the result not ok. Empty when the line refuses: the same findings are then in `findings`.
    std::vector<Finding> over_line;
    NumberingResult numbering;
    Shape shared_shape;                      // the metric S^2 of the shared shape
    Mat2 shared_root{};                      // S, the symmetric square root of the shared metric
    Point fixed_point_cells{};               // c0, in the common grid
    Frame frame;
    std::array<CameraNumbers, 2> camera;     // the first four numbers of each (tilt, lean in the picture, what is corrected, what is left) when `reading_filled`
    // Whether `camera[c]`'s first four numbers were worked out. An early return (a matrix that is not finite or not invertible, a grid that is mirrored,
    // a band of fewer than 4 points) leaves them at 0, which is not a measured level mat; a caller that shows them reads this first.
    std::array<bool, 2> reading_filled{};
    std::optional<Matrices> matrices;        // only when ok
};

// ---- the steps ----------------------------------------------------------------------------------------------------------------

// Where camera `c` sees the document point, in the camera's own grid cells, by the current calibration.
[[nodiscard]] Point CurrentLatticeOf(const CameraInput& camera, Point document_mm);

// Step 1. Needs at least 4 band points. `findings` is empty when decided.
[[nodiscard]] NumberingResult NumberFromCurrent(const Inputs& inputs);

// The judgement of a numbering that was found (not given), as a pure function of what the search measured. The order is the spread of the best
// candidate, then its median fraction (the larger component, by absolute value), then the second best candidate; the first one that fails is the
// refusal (nullopt: decided). A given numbering is not judged.
[[nodiscard]] std::optional<Refusal> JudgeNumbering(double best_spread_cells, double second_spread_cells, Point best_fraction);

// The turn of a numbering that was taken from the paper's content (given as `Inputs::choice`), against the search that the current calibration alone makes
// (what NumberFromCurrent keeps of it in `current_turn_decided` and `forced_turn_differs_from_current`). The current calibration's search has to be able to tell
// its best turn from the second best, and the paper's turn has to be that best one. A numbering that was found, not given, is not judged here.
[[nodiscard]] std::optional<Refusal> JudgePaperTurn(const NumberingResult& numbering);
// The shift that the paper's content gives camera 1 (mm along the drawing's x and y) against the line: its length may be kAlignmentLines.fraction_cells of a
// cell (`cell_mm`, the frame's), no more. nullopt: inside the line. A shift or a cell that is not finite, or a cell that is not positive, is over it.
[[nodiscard]] std::optional<Refusal> JudgePaperShift(double tx_mm, double ty_mm, double cell_mm);

// The matrix that takes the common grid (camera 0's frame) to camera 1's own grid: l_1 = Rot^T (l_0 - shift).
[[nodiscard]] Mat3 CommonToTarget(const NumberChoice& choice);

// Step 2: the metric of a 3x2 block (the first two columns of a grid matrix), without a direction.
[[nodiscard]] Shape ShapeOf(const Mat3& grid_to_plane);
// The direction of the larger stretch of a metric (det 1) on the drawing, for the frame `document_to_lattice` (a similarity: the first row
// begins with a and -b); degrees in [0, 180), or nullopt when the two stretches are the same to within 1e-12 of the larger.
[[nodiscard]] std::optional<double> StretchDirectionDeg(const Mat2& metric, const Mat3& document_to_lattice);
// The quarter turns of the numbering that bring the grid's rows closest to the drawing's x for a frame of this angle (degrees): the angle over 90
// degrees rounded, modulo 4.
[[nodiscard]] int TurnsToDrawing(double frame_angle_deg);
// The symmetric square root of the mean of two metrics, normalised to det 1.
[[nodiscard]] Mat2 SharedRoot(const Mat2& metric_a, const Mat2& metric_b);

// Step 3: the grid matrix with its two columns replaced by the shape (the identity as `shared_root` makes a square sheet), the grid
// point `fixed` holding its place.
// Throws std::invalid_argument when a matrix is not usable; the orientation is the caller's to compare.
[[nodiscard]] Mat3 ApplyShape(const Mat3& grid_to_plane, Point fixed, const Mat2& shared_root);

// Step 4: the similarity closest to the current calibration over camera 0's samples, with the shaped matrices of the two cameras in the common
// grid. Empty with fewer than 3 samples of camera 0 or none of camera 1.
[[nodiscard]] std::optional<Frame> FrameNearCurrent(const Inputs& inputs, const std::array<Mat3, 2>& shaped);

// The whole stage. A refusal leaves `matrices` empty and says why in `findings` (all of them, the tilt's first). An over-line tilt or a
// boundary tilt is such a refusal while Inputs::tilt_line_refuses holds (the default); otherwise it is listed in `over_line` and the stage
// goes on. The numbers of step 0 are filled whatever refuses.
[[nodiscard]] Result Build(const Inputs& inputs);

// ---- the lines -----------------------------------------------------------------------------------------------------------------

enum class LineState { inside, boundary, exceeded };
// A tilt against its line with its uncertainty: inside when value + u is at most the line, exceeded when value - u is over it,
// boundary otherwise. The line is kRecalibrationStopLines.tilt_deg.
[[nodiscard]] LineState CompareTilt(double tilt_deg, double uncertainty_deg);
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

// The right edge on a candidate. The grid intersections that the two photographs show, as the grid measurement reports them: the
// intersection's own indices and its place in the undistorted normalised plane (x/z, y/z). The nodes are taken to the drawing through the
// candidate's new matrices (document = H^-1 K p), the indices to the common numbering (camera 1's through the numbering), and then turned by the
// frame's quarter turns, so that a row of the grid (the nodes with one j) runs along the drawing's x whatever the angle of the mat. The square grid
// is fitted to all of camera 0's nodes. From camera 1's nodes one is taken for each row that the right edge crosses: the node of the row, inside
// the range, that lies furthest right, when one step of the fitted grid along the row, taken from where camera 1 draws that node, is beyond the
// right edge (the step is not added to the position that the fitted grid gives the node, so that a mismatch does not hide the row). A row that
// the top or the bottom of the range ends is not taken. The mismatch is then MeasureRightEdge's.
struct IntersectionNode {
    int i{}, j{};
    Point normalised;
};
struct RightEdgeInputs {
    std::array<Mat3, 2> document_to_image;    // the candidate's, normalised
    std::array<Intrinsics, 2> intrinsics;
    NumberChoice choice;                      // camera 1's grid in camera 0's
    int turns_to_drawing{};                   // Frame::turns_to_drawing
    std::array<std::vector<IntersectionNode>, 2> nodes;
    // The new range on the drawing (mm): the right edge, and the top and the bottom edge of the rows that are kept.
    double right_mm{}, top_mm{}, bottom_mm{};
};
[[nodiscard]] RightEdgeResult RightEdgeOnCandidate(const RightEdgeInputs& inputs);

// ---- exposed for the tests -----------------------------------------------------------------------------------------------------
[[nodiscard]] Mat3 Multiply(const Mat3& a, const Mat3& b);
[[nodiscard]] Mat3 Invert(const Mat3& a);   // throws std::invalid_argument when singular or not finite
[[nodiscard]] bool PositivelyOriented(const Mat3& grid_to_plane);
}
