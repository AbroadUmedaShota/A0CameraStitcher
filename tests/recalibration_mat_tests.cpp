// The mat stage of the one-button recalibration (a0::m2::experimental::recalibration::mat). The scenes are made here from a true pose and a true
// mat shape of two pinhole cameras (no lens), independently of the library; the fixture's numbers come from a second implementation.
#include "a0/common/protocol_json.hpp"
#include "a0/m2/document_render.hpp"
#include "a0/m2/experimental/content_registration.hpp"
#include "a0/m2/experimental/recalibration_mat.hpp"
#include "a0/m2/render.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <numbers>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace mat = a0::m2::experimental::recalibration::mat;
namespace render = a0::m2::render;
namespace cr = a0::m2::experimental::content_registration;
using mat::Mat2;
using mat::Mat3;
using mat::Point;
namespace pj = a0::common::protocol_json;

namespace {
int checks = 0, failures = 0;
void Check(bool value, const std::string& what) {
    ++checks;
    if (!value) {
        ++failures;
        std::cerr << "FAIL " << what << '\n';
    }
}
void CheckNear(double value, double expected, double tolerance, const std::string& what) {
    ++checks;
    if (!(std::abs(value - expected) <= tolerance)) {
        ++failures;
        std::cerr << "FAIL " << what << ": " << value << " expected " << expected << " +/- " << tolerance << '\n';
    }
}
constexpr double kDeg = std::numbers::pi / 180.0;
// The distance between two directions that are the same when turned by 180 degrees (the direction of a stretch has no sign), in [0, 90].
double DistanceMod180(double a, double b) {
    double d = std::fmod(a - b, 180.0);
    if (d < -90.0) d += 180.0;
    else if (d > 90.0) d -= 180.0;
    return std::abs(d);
}

// ---- plain 3x3 helpers (not the library's) -------------------------------------------------------------------------------------
Mat3 Mul(const Mat3& a, const Mat3& b) {
    Mat3 r{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            for (int k = 0; k < 3; ++k) r[static_cast<std::size_t>(i * 3 + j)] += a[static_cast<std::size_t>(i * 3 + k)] * b[static_cast<std::size_t>(k * 3 + j)];
    return r;
}
Mat3 RotX(double a) { const double c = std::cos(a * kDeg), s = std::sin(a * kDeg); return {1, 0, 0, 0, c, -s, 0, s, c}; }
Mat3 RotY(double a) { const double c = std::cos(a * kDeg), s = std::sin(a * kDeg); return {c, 0, s, 0, 1, 0, -s, 0, c}; }
Mat3 RotZ(double a) { const double c = std::cos(a * kDeg), s = std::sin(a * kDeg); return {c, -s, 0, s, c, 0, 0, 0, 1}; }
Mat3 Transposed(const Mat3& a) { return {a[0], a[3], a[6], a[1], a[4], a[7], a[2], a[5], a[8]}; }
std::array<double, 3> MulVec(const Mat3& a, const std::array<double, 3>& v) {
    return {a[0] * v[0] + a[1] * v[1] + a[2] * v[2], a[3] * v[0] + a[4] * v[1] + a[5] * v[2], a[6] * v[0] + a[7] * v[1] + a[8] * v[2]};
}
Point Apply(const Mat3& h, Point p) {
    const double w = h[6] * p.x + h[7] * p.y + h[8];
    return {(h[0] * p.x + h[1] * p.y + h[2]) / w, (h[3] * p.x + h[4] * p.y + h[5]) / w};
}
Mat3 Normalised(Mat3 m) {
    for (auto& v : m) v /= m[8];
    return m;
}
Mat3 KOf(const mat::Intrinsics& k) { return {k.fx_pixels, 0, k.cx_pixels, 0, k.fy_pixels, k.cy_pixels, 0, 0, 1}; }

// ---- the scene ----------------------------------------------------------------------------------------------------------------------
struct Pose {
    std::array<double, 3> c;
    Mat3 r;
};
// The drawing (mm, z = 0) to the normalised plane: the columns R e1, R e2, -R C.
Mat3 PlaneOfDocument(const Pose& p) {
    const auto rc = MulVec(p.r, p.c);
    return {p.r[0], p.r[1], -rc[0], p.r[3], p.r[4], -rc[1], p.r[6], p.r[7], -rc[2]};
}
struct MatShape {
    double cell{10.2}, aspect{1.0}, skew_deg{0.0}, turn_deg{0.3};
    Point origin{-95.3, 12.7};
};
Mat3 LatticeToDocument(const MatShape& m) {
    const double a = m.turn_deg * kDeg, b = a + (90.0 - m.skew_deg) * kDeg;
    const double l1 = m.cell / m.aspect;
    return {m.cell * std::cos(a), l1 * std::cos(b), m.origin.x, m.cell * std::sin(a), l1 * std::sin(b), m.origin.y, 0, 0, 1};
}
// A camera's own grid to the common one: l_common = Rot(turns) l_own + shift.
Mat3 OwnToCommon(int turns, int sx, int sy) {
    static constexpr int cs[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
    const double c = cs[turns][0], s = cs[turns][1];
    return {c, -s, static_cast<double>(sx), s, c, static_cast<double>(sy), 0, 0, 1};
}
Pose PerturbedPose(const Pose& pose, const Mat3& turn, std::array<double, 3> move) {
    const std::array<double, 3> pivot{650, 280, 0};
    const std::array<double, 3> rel{pose.c[0] - pivot[0], pose.c[1] - pivot[1], pose.c[2] - pivot[2]};
    const auto d = MulVec(turn, rel);
    return {{pivot[0] + d[0] + move[0], pivot[1] + d[1] + move[1], pivot[2] + d[2] + move[2]}, Mul(pose.r, Transposed(turn))};
}

struct Scene {
    std::array<mat::Intrinsics, 2> k{{{7000, 7000, 3680, 2456}, {7012, 7006, 3691, 2441}}};
    std::array<Pose, 2> truth{{{{300, 270, -1200}, Mul(RotZ(0.2), Mul(RotY(-0.7), RotX(1.1)))}, {{905, 276, -1214}, Mul(RotZ(-0.3), Mul(RotY(1.4), RotX(-1.9)))}}};
    std::array<Pose, 2> current{};
    MatShape mat;
    std::array<Mat3, 2> labels{OwnToCommon(0, 3, -2), OwnToCommon(1, 13, -21)};
    std::array<double, 2> spread{0.12, 0.18};
    Scene() { SetCurrentNearTruth(); }
    void SetCurrentNearTruth() {
        current[0] = PerturbedPose(truth[0], Mul(RotX(0.12), RotY(-0.10)), {0.2, -0.15, 0.4});
        current[1] = PerturbedPose(truth[1], Mul(RotX(-0.09), RotY(0.14)), {-0.25, 0.2, -0.3});
    }
    void SetCurrentToTruth() { current = truth; }
};

constexpr double kSeam = 640;
mat::Inputs MakeInputs(const Scene& s) {
    mat::Inputs in;
    const Mat3 lattice_to_doc = LatticeToDocument(s.mat);
    for (std::size_t c = 0; c < 2; ++c) {
        auto& cam = in.camera[c];
        cam.intrinsics = s.k[c];
        cam.image_width = 7360;
        cam.image_height = 4912;
        cam.lattice_to_plane = Mul(PlaneOfDocument(s.truth[c]), Mul(lattice_to_doc, s.labels[c]));
        cam.current_document_to_image = Normalised(Mul(KOf(s.k[c]), PlaneOfDocument(s.current[c])));
        cam.method_spread_deg = s.spread[c];
    }
    for (double x = 470; x <= 820.01; x += 50)
        for (double y = 60; y <= 500.01; y += 50) in.numbering_band.push_back({x, y});
    for (double x = 30; x <= 1170.01; x += 30)
        for (double y = 30; y <= 540.01; y += 30) {
            const int c = x < kSeam ? 0 : 1;
            const Point u = Apply(in.camera[static_cast<std::size_t>(c)].current_document_to_image, {x, y});
            if (u.x > 100 && u.x < 7360 - 1 - 100 && u.y > 100 && u.y < 4912 - 1 - 100) in.frame_samples.push_back({x, y, c});
        }
    in.nominal_cell_mm = s.mat.cell;
    return in;
}

// The largest distance in pixels between what two document-to-image matrices make of the same drawing points.
double MaxPixelDifference(const Mat3& a, const Mat3& b) {
    double worst = 0;
    for (double x = 300; x <= 1000; x += 100)
        for (double y = 0; y <= 540; y += 90) {
            const Point p = Apply(a, {x, y}), q = Apply(b, {x, y});
            worst = std::max(worst, std::hypot(p.x - q.x, p.y - q.y));
        }
    return worst;
}
double MaxDifference(const Mat3& a, const Mat3& b) {
    double worst = 0;
    for (std::size_t i = 0; i < 9; ++i) worst = std::max(worst, std::abs(a[i] - b[i]));
    return worst;
}
bool Has(const std::vector<mat::Finding>& findings, mat::Refusal refusal, int camera = -2) {
    return std::any_of(findings.begin(), findings.end(), [&](const mat::Finding& f) { return f.refusal == refusal && (camera == -2 || f.camera == camera); });
}
double TiltOf(const Pose& p) { return std::acos(p.r[8]) / kDeg; }   // the optical axis against the plane's normal (the third column of R)

// ---- tests ----------------------------------------------------------------------------------------------------------------------------
void TestLines() {
    constexpr auto lines = mat::kRecalibrationStopLines;
    CheckNear(lines.tilt_deg, 3.5, 0, "the tilt line");
    CheckNear(lines.bottom_cut_mm, 35.0, 0, "the bottom-cut line");
    CheckNear(lines.right_edge_mm, 3.0, 0, "the right-edge line");
    CheckNear(lines.right_edge_error_mm, 1.0, 0, "the right-edge error line");
    CheckNear(mat::kAlignmentLines.fraction_cells, 0.25, 0, "the numbering's fraction line");
    // the tilt against its line with its uncertainty
    Check(mat::CompareTilt(3.30, 0.15) == mat::LineState::inside, "3.30 +- 0.15 is inside");
    Check(mat::CompareTilt(3.40, 0.15) == mat::LineState::boundary, "3.40 +- 0.15 is a boundary");
    Check(mat::CompareTilt(3.70, 0.15) == mat::LineState::exceeded, "3.70 +- 0.15 is exceeded");
    Check(mat::CompareTilt(3.50, 0.0) == mat::LineState::inside, "3.50 exactly, without uncertainty, is inside");
    Check(mat::CompareTilt(3.50, 0.01) == mat::LineState::boundary, "3.50 with an uncertainty is a boundary");
    Check(mat::CompareTilt(3.60, 0.10) == mat::LineState::boundary, "3.60 +- 0.10 touches the line: a boundary");
    Check(mat::CompareValue(35.0, 35.0) == mat::LineState::inside && mat::CompareValue(35.01, 35.0) == mat::LineState::exceeded, "a value on the line is inside");
    Check(!mat::JudgeBottomCut(34.9) && mat::JudgeBottomCut(35.1) == mat::Refusal::bottom_cut_exceeded, "the bottom cut against 35 mm");
    Check(mat::JudgeBottomCut(std::numeric_limits<double>::quiet_NaN()) == mat::Refusal::bottom_cut_exceeded, "an unknown bottom cut is refused");
    Check(mat::RefusalCode(mat::Refusal::tilt_boundary) == "mat-tilt-boundary" && mat::RefusalCode(mat::Refusal::tilt_exceeded) == "mat-tilt-exceeded", "the boundary and the exceeded are two codes");
    // The tilt line refuses unless the caller says otherwise, and a result made by default lists nothing apart.
    Check(mat::Inputs{}.tilt_line_refuses && mat::Result{}.over_line.empty(), "the tilt line refuses by default");
    // Every code of this stage begins with "mat-", and no two are the same.
    {
        std::set<std::string> codes;
        for (const auto refusal : {mat::Refusal::invalid_input, mat::Refusal::not_positively_oriented, mat::Refusal::alignment_spread_over_line, mat::Refusal::alignment_fraction_over_line,
                 mat::Refusal::alignment_second_close, mat::Refusal::shape_degenerate, mat::Refusal::frame_degenerate, mat::Refusal::tilt_exceeded, mat::Refusal::tilt_boundary,
                 mat::Refusal::bottom_cut_exceeded, mat::Refusal::right_edge_unmeasurable, mat::Refusal::right_edge_exceeded, mat::Refusal::right_edge_too_few_nodes}) {
            const std::string code(mat::RefusalCode(refusal));
            Check(code.rfind("mat-", 0) == 0, "a refusal code begins with mat-: " + code);
            codes.insert(code);
        }
        Check(codes.size() == 13, "the 13 refusals have 13 different codes");
    }
}

void TestSquareMatGivesTheTrueMatrices() {
    Scene s;
    s.SetCurrentToTruth();
    const auto in = MakeInputs(s);
    const auto r = mat::Build(in);
    Check(r.ok && r.matrices.has_value(), "a square mat with the true calibration is built");
    if (!r.ok) return;
    Check(r.numbering.decided && !r.numbering.forced, "the numbering is found, not given");
    // The grids of the two cameras differ by the labels: l_0 = Rot l_1 + (10, -19) with camera 0's own origin moved by (3, -2).
    const auto& n = r.numbering.candidates[0];
    Check(n.choice.turns == 1 && n.choice.shift_x == 10 && n.choice.shift_y == -19, "the turn and the integer shift of the scene");
    CheckNear(n.spread_cells, 0, 1e-9, "no spread when the calibration is the truth");
    for (std::size_t c = 0; c < 2; ++c) {
        const Mat3 truth = Normalised(Mul(KOf(s.k[c]), PlaneOfDocument(s.truth[c])));
        CheckNear(MaxPixelDifference(r.matrices->document_to_image[c], truth), 0, 1e-6, "the new matrix is the true one (pixels)");
        CheckNear(r.camera[c].tilt_deg, TiltOf(s.truth[c]), 1e-8, "the tilt is the true tilt");
        CheckNear(r.camera[c].remainder_deg, 0, 1e-6, "nothing is left to correct when the calibration is the truth");
        // the same numbers by the estimator's own reading of a calibrated projection
        const render::CameraProjection projection(render::CameraIntrinsics(s.k[c].fx_pixels, s.k[c].fy_pixels, s.k[c].cx_pixels, s.k[c].cy_pixels),
            render::LensDistortion(0, 0, 0, 0, 0), r.matrices->document_to_image[c]);
        const auto orientation = cr::OrientationOf(projection);
        CheckNear(orientation.tilt_deg, r.camera[c].tilt_deg, 1e-6, "the tilt agrees with OrientationOf");
        const double direction = std::atan2(orientation.lens_direction.y, orientation.lens_direction.x) / kDeg;
        CheckNear(std::remainder(direction - r.camera[c].lean_direction_drawing_deg, 360.0), 0, 1e-5, "the direction of the lean agrees with OrientationOf");
    }
}

void TestShapedSceneDrawsTheMatSquare() {
    Scene s;
    s.mat.aspect = 1.003;
    s.mat.skew_deg = 0.15;
    const auto in = MakeInputs(s);
    const auto r = mat::Build(in);
    Check(r.ok && r.matrices.has_value(), "a mat that is not square is built");
    if (!r.ok) return;
    // the shape of the mat, from its own cell
    const Mat3 cell = LatticeToDocument(s.mat);
    const double g00 = cell[0] * cell[0] + cell[3] * cell[3], g01 = cell[0] * cell[1] + cell[3] * cell[4], g11 = cell[1] * cell[1] + cell[4] * cell[4];
    const double det = std::sqrt(g00 * g11 - g01 * g01);
    CheckNear(r.shared_shape.metric[0], g00 / det, 1e-9, "the shared shape is the mat's (00)");
    CheckNear(r.shared_shape.metric[1], g01 / det, 1e-9, "the shared shape is the mat's (01)");
    CheckNear(r.shared_shape.metric[3], g11 / det, 1e-9, "the shared shape is the mat's (11)");
    // The second column over the first, and 90 degrees less the angle between them: the mat's cell was made with the first column 1.003 times the second.
    CheckNear(r.shared_shape.aspect, 1 / 1.003, 1e-9, "the aspect of the shared shape (second column over the first)");
    CheckNear(r.shared_shape.skew_deg, 0.15, 1e-7, "the skew of the shared shape (90 degrees less the angle)");
    // The ratio of the principal stretches, worked out from the cell's own metric (not by the code under test).
    {
        const double h00 = g00 / det, h01 = g01 / det, h11 = g11 / det;
        const double expected_r = (h00 + h11) / 2 + std::hypot((h00 - h11) / 2, h01);
        CheckNear(r.shared_shape.stretch_ratio, expected_r, 1e-9, "the ratio of the principal stretches of the shared shape");
        Check(r.shared_shape.stretch_direction_deg.has_value() && *r.shared_shape.stretch_direction_deg >= 0 && *r.shared_shape.stretch_direction_deg < 180, "the direction of the larger stretch is in [0, 180)");
    }
    for (std::size_t c = 0; c < 2; ++c) CheckNear(std::abs(r.camera[c].own_shape.aspect - r.shared_shape.aspect), 0, 1e-9, "each camera's own shape is the shared one here");
    // The images of the mat's true nodes, taken back to the drawing by the new matrices: the same square grid for both cameras.
    Mat3 frame_inverse = render::Invert(r.frame.document_to_lattice);
    double worst_square = 0, worst_between = 0;
    int nodes = 0;
    for (int i = 36; i <= 80; i += 4)
        for (int j = -30; j <= 30; j += 4) {
            const Point on_doc = Apply(Mul(cell, s.labels[0]), {static_cast<double>(i), static_cast<double>(j)});
            if (on_doc.x < 400 || on_doc.x > 900 || on_doc.y < 40 || on_doc.y > 520) continue;
            const Point expected = Apply(frame_inverse, {static_cast<double>(i), static_cast<double>(j)});
            Point back[2];
            for (std::size_t c = 0; c < 2; ++c) {
                const Point pixel = Apply(Normalised(Mul(KOf(s.k[c]), PlaneOfDocument(s.truth[c]))), on_doc);
                back[c] = Apply(render::Invert(r.matrices->document_to_image[c]), pixel);
                worst_square = std::max(worst_square, std::hypot(back[c].x - expected.x, back[c].y - expected.y));
            }
            worst_between = std::max(worst_between, std::hypot(back[0].x - back[1].x, back[0].y - back[1].y));
            ++nodes;
        }
    Check(nodes > 40, "enough nodes were examined");
    CheckNear(worst_square, 0, 1e-6, "the mat is drawn as an exact square grid (mm)");
    CheckNear(worst_between, 0, 1e-6, "both cameras draw each node at the same place (mm)");
    // the tilt, the remainder and the corner movement
    for (std::size_t c = 0; c < 2; ++c) {
        CheckNear(r.camera[c].tilt_deg, TiltOf(s.truth[c]), 1e-8, "the tilt against the mat");
        CheckNear(r.camera[c].current_tilt_deg, TiltOf(s.current[c]), 1e-8, "what the current calibration corrects");
        const double dot = s.truth[c].r[2] * s.current[c].r[2] + s.truth[c].r[5] * s.current[c].r[5] + s.truth[c].r[8] * s.current[c].r[8];
        const double cross_x = s.truth[c].r[5] * s.current[c].r[8] - s.truth[c].r[8] * s.current[c].r[5];
        const double cross_y = s.truth[c].r[8] * s.current[c].r[2] - s.truth[c].r[2] * s.current[c].r[8];
        const double cross_z = s.truth[c].r[2] * s.current[c].r[5] - s.truth[c].r[5] * s.current[c].r[2];
        CheckNear(r.camera[c].remainder_deg, std::atan2(std::sqrt(cross_x * cross_x + cross_y * cross_y + cross_z * cross_z), dot) / kDeg, 1e-7, "what the current calibration leaves");
        CheckNear(r.camera[c].remainder_after_deg, 0, 1e-8, "nothing is left by the new matrix");
        Check(r.camera[c].remainder_deg > 0.05, "the scene has something left to correct");
        const Mat3 current_inverse = render::Invert(in.camera[c].current_document_to_image), new_inverse = render::Invert(r.matrices->document_to_image[c]);
        double expected_max = 0;
        const double w = 7359, h = 4911;
        const Point corners[4] = {{0, 0}, {w, 0}, {w, h}, {0, h}};
        for (int i = 0; i < 4; ++i) {
            const Point a = Apply(current_inverse, corners[i]), b = Apply(new_inverse, corners[i]);
            const double length = std::hypot(b.x - a.x, b.y - a.y);
            CheckNear(r.camera[c].corners.length_mm[static_cast<std::size_t>(i)], length, 1e-6, "a corner's movement");
            expected_max = std::max(expected_max, length);
        }
        CheckNear(r.camera[c].corners.max_mm, expected_max, 1e-6, "the largest corner movement");
    }
    // the frame is a similarity near the current calibration
    CheckNear(r.frame.cell_mm, s.mat.cell, 0.05, "the fitted cell is near the made one");
    CheckNear(r.frame.cell_ratio_to_nominal, r.frame.cell_mm / s.mat.cell, 1e-12, "the cell against the nominal");
    Check(r.frame.samples[0] > 100 && r.frame.samples[1] > 100, "both cameras gave frame samples");
}

void TestShapeStep() {
    // Both cameras with the one shape: the step changes nothing.
    {
        Scene s;
        s.mat.aspect = 1.003;
        s.mat.skew_deg = 0.15;
        const auto r = mat::Build(MakeInputs(s));
        Check(r.ok && r.matrices.has_value(), "the one-shape scene is built");
        if (r.ok)
            for (std::size_t c = 0; c < 2; ++c) {
                CheckNear(MaxDifference(r.matrices->shaped_grid_to_plane[c], r.matrices->free_grid_to_plane[c]), 0, 1e-12 * std::abs(r.matrices->free_grid_to_plane[c][8]), "the shape step leaves a matrix of the shared shape as it is");
                CheckNear(MaxPixelDifference(Normalised(Mul(KOf(s.k[c]), Mul(r.matrices->free_grid_to_plane[c], r.frame.document_to_lattice))), r.matrices->document_to_image[c]), 0, 1e-6, "the mapping before and after the shape step");
            }
    }
    // Two different shapes: the fixed point does not move, and both end in the shared shape.
    {
        Scene s;
        s.mat.aspect = 1.003;
        s.mat.skew_deg = 0.15;
        auto in = MakeInputs(s);
        // camera 1 reads its grid with a different aspect and a shear (its own grid's axes)
        in.camera[1].lattice_to_plane = Mul(in.camera[1].lattice_to_plane, Mat3{1.0015, 0.001, 0, 0, 0.9995, 0, 0, 0, 1});
        const auto r = mat::Build(in);
        Check(r.ok && r.matrices.has_value(), "the two-shape scene is built");
        if (!r.ok) return;
        Check(std::abs(r.camera[0].own_shape.metric[1] - r.camera[1].own_shape.metric[1]) > 1e-4, "the two cameras' own shapes differ in the scene");
        for (std::size_t c = 0; c < 2; ++c) {
            const auto shape = mat::ShapeOf(r.matrices->shaped_grid_to_plane[c]);
            for (std::size_t i = 0; i < 4; ++i) CheckNear(shape.metric[i], r.shared_shape.metric[i], 1e-12, "a camera ends in the shared shape");
            const Point before = Apply(r.matrices->free_grid_to_plane[c], r.fixed_point_cells), after = Apply(r.matrices->shaped_grid_to_plane[c], r.fixed_point_cells);
            CheckNear(std::hypot(before.x - after.x, before.y - after.y), 0, 1e-12, "the fixed point keeps its place");
            Check(MaxDifference(r.matrices->shaped_grid_to_plane[c], r.matrices->free_grid_to_plane[c]) > 1e-9 * std::abs(r.matrices->free_grid_to_plane[c][8]), "the shape step changed the matrix");
            Check(mat::PositivelyOriented(r.matrices->shaped_grid_to_plane[c]), "the orientation is kept");
        }
        // The fixed point is the centre of the band: the point moves nowhere when the step is taken about another point, so the choice shows.
        Mat3 other = mat::ApplyShape(r.matrices->free_grid_to_plane[1], {0, 0}, r.shared_root);
        Check(MaxDifference(other, r.matrices->shaped_grid_to_plane[1]) > 1e-9 * std::abs(other[8]), "another fixed point gives another matrix");
        const Point moved = Apply(other, r.fixed_point_cells), kept = Apply(r.matrices->free_grid_to_plane[1], r.fixed_point_cells);
        Check(std::hypot(moved.x - kept.x, moved.y - kept.y) > 1e-6, "about the origin the centre of the band moves");
    }
}

void TestNumbering() {
    Scene s;
    s.mat.aspect = 1.003;
    s.mat.skew_deg = 0.15;
    auto in = MakeInputs(s);
    const auto base = mat::Build(in);
    Check(base.ok, "the base scene is built");
    if (!base.ok) return;
    const auto& candidates = base.numbering.candidates;
    Check(candidates[0].choice.turns == 1 && candidates[0].choice.shift_x == 10 && candidates[0].choice.shift_y == -19, "the numbering is found");
    Check(candidates[1].spread_cells > 4 * candidates[0].spread_cells && candidates[1].spread_cells > mat::kAlignmentLines.second_floor_cells, "the others spread far more");
    Check(candidates[0].spread_cells < 0.1, "the best spreads little");
    // the same scene numbered the other ways: the result is the same
    struct Labels { int ta, sxa, sya, tb, sxb, syb; };
    for (const Labels l : {Labels{0, 7, 5, 1, 13, -21}, Labels{0, 3, -2, 3, -4, 30}, Labels{2, 0, 0, 0, 5, 5}, Labels{1, -9, 8, 2, 40, -3}}) {
        Scene t = s;
        t.labels = {OwnToCommon(l.ta, l.sxa, l.sya), OwnToCommon(l.tb, l.sxb, l.syb)};
        const auto r = mat::Build(MakeInputs(t));
        Check(r.ok && r.matrices.has_value(), "a renumbered scene is built");
        if (!r.ok) continue;
        for (std::size_t c = 0; c < 2; ++c) CheckNear(MaxPixelDifference(r.matrices->document_to_image[c], base.matrices->document_to_image[c]), 0, 1e-6, "the matrix does not depend on the origin or the turn of a grid's numbering");
        // The two numbers of the shape that do not depend on the numbering are the same too, whichever way the grids are numbered.
        CheckNear(r.shared_shape.stretch_ratio, base.shared_shape.stretch_ratio, 1e-9, "the ratio of the principal stretches does not depend on the numbering");
        Check(r.shared_shape.stretch_direction_deg.has_value() && base.shared_shape.stretch_direction_deg.has_value(), "the direction of the larger stretch is there");
        if (r.shared_shape.stretch_direction_deg && base.shared_shape.stretch_direction_deg)
            CheckNear(DistanceMod180(*r.shared_shape.stretch_direction_deg, *base.shared_shape.stretch_direction_deg), 0, 1e-7, "the direction of the larger stretch does not depend on the numbering");
        for (std::size_t c = 0; c < 2; ++c) {
            // What the grid measurement saw in its own numbering and what is drawn in the common one: the ratio is the same, and a quarter turn
            // between them swaps the columns (the aspect is turned into its reciprocal and the skew changes its sign).
            const auto& own = r.camera[c].own_shape;
            const auto& evidence = r.camera[c].evidence_shape;
            const int turns = r.camera[c].evidence_turns_to_common;
            Check(c == 0 ? turns == 0 : turns == r.numbering.candidates[0].choice.turns, "the turn from a camera's own numbering to the common one");
            CheckNear(evidence.stretch_ratio, own.stretch_ratio, 1e-12, "the ratio is the same in either numbering");
            if (turns % 2 == 0) {
                CheckNear(evidence.aspect, own.aspect, 1e-12, "the aspect after a half turn or none");
                CheckNear(evidence.skew_deg, own.skew_deg, 1e-9, "the skew after a half turn or none");
            } else {
                CheckNear(evidence.aspect * own.aspect, 1.0, 1e-12, "the aspect after a quarter turn is the reciprocal");
                CheckNear(evidence.skew_deg, -own.skew_deg, 1e-9, "the skew after a quarter turn has the other sign");
            }
        }
    }
    // a given numbering that is the found one gives the same matrices
    {
        auto given = in;
        given.choice = candidates[0].choice;
        const auto r = mat::Build(given);
        Check(r.ok && r.numbering.forced, "a given numbering is used");
        if (r.ok)
            for (std::size_t c = 0; c < 2; ++c) CheckNear(MaxDifference(r.matrices->document_to_image[c], base.matrices->document_to_image[c]), 0, 1e-12 * std::abs(base.matrices->document_to_image[c][2]), "the given numbering equal to the found one");
        auto other = in;
        other.choice = mat::NumberChoice{1, 12, -19};
        const auto o = mat::Build(other);
        Check(o.numbering.forced && o.numbering.candidates[0].choice.shift_x == 12, "the given numbering is the one reported");
        if (o.ok) Check(MaxPixelDifference(o.matrices->document_to_image[1], base.matrices->document_to_image[1]) > 1.0, "a different integer gives different matrices");
        auto bad = in;
        bad.choice = mat::NumberChoice{4, 0, 0};
        Check(Has(mat::Build(bad).findings, mat::Refusal::invalid_input), "a turn outside 0 to 3 is refused");
    }
    // the current calibration of camera 1 scaled about the band: the numbers spread over the line
    {
        auto wide = in;
        const Mat3 scaling = {1.03, 0, -0.03 * 650, 0, 1.03, -0.03 * 280, 0, 0, 1};
        wide.camera[1].current_document_to_image = Normalised(Mul(wide.camera[1].current_document_to_image, scaling));
        const auto r = mat::Build(wide);
        Check(!r.ok && !r.matrices.has_value() && Has(r.findings, mat::Refusal::alignment_spread_over_line), "a spread over the line is not a decision");
        Check(r.numbering.candidates[0].spread_cells > mat::kAlignmentLines.fraction_cells, "the spread is reported");
    }
    // a band with one place only cannot tell the turns apart
    {
        auto narrow = in;
        narrow.numbering_band.assign(4, Point{650, 280});
        const auto r = mat::Build(narrow);
        Check(!r.ok && !r.matrices.has_value() && Has(r.findings, mat::Refusal::alignment_second_close), "a second best that is not worse is not a decision");
    }
}

void TestTiltLine() {
    auto scene_with_tilt = [](double tilt_a, double tilt_b, double spread) {
        Scene s;
        s.truth[0].r = RotX(tilt_a);
        s.truth[1].r = RotX(-tilt_b);
        s.SetCurrentNearTruth();
        s.mat.aspect = 1.002;
        s.spread = {spread, spread};
        return s;
    };
    {
        const auto r = mat::Build(MakeInputs(scene_with_tilt(1.0, 3.3, 0.12)));
        Check(r.ok && r.matrices.has_value(), "a tilt inside the line is built");
        if (r.ok) CheckNear(r.camera[1].tilt_deg, 3.3, 1e-8, "the tilt of the scene");
    }
    {
        const auto r = mat::Build(MakeInputs(scene_with_tilt(1.0, 3.45, 0.12)));
        Check(!r.ok && !r.matrices.has_value() && Has(r.findings, mat::Refusal::tilt_boundary, 1) && !Has(r.findings, mat::Refusal::tilt_exceeded), "a tilt on the boundary is refused as a boundary");
        CheckNear(r.camera[1].tilt_deg, 3.45, 1e-8, "the numbers are kept when it is refused");
        Check(r.reading_filled[0] && r.reading_filled[1], "the readings are worked out before the tilt refuses");
    }
    {
        const auto r = mat::Build(MakeInputs(scene_with_tilt(3.8, 1.0, 0.12)));
        Check(!r.ok && !r.matrices.has_value() && Has(r.findings, mat::Refusal::tilt_exceeded, 0) && !Has(r.findings, mat::Refusal::tilt_boundary), "a tilt over the line is refused as exceeded");
    }
}

void TestInvalidInputs() {
    Scene s;
    s.mat.aspect = 1.002;
    {
        auto in = MakeInputs(s);
        in.camera[0].lattice_to_plane[0] = std::numeric_limits<double>::quiet_NaN();
        const auto r = mat::Build(in);
        Check(Has(r.findings, mat::Refusal::invalid_input), "a matrix that is not finite is refused");
        Check(!r.reading_filled[0] && !r.reading_filled[1], "a matrix that is not finite: no camera's reading was worked out");
    }
    {
        auto in = MakeInputs(s);
        in.camera[1].current_document_to_image = {1, 2, 3, 2, 4, 6, 1, 2, 3};
        Check(Has(mat::Build(in).findings, mat::Refusal::invalid_input), "a singular matrix is refused");
    }
    {
        auto in = MakeInputs(s);
        for (std::size_t r = 0; r < 3; ++r) in.camera[1].lattice_to_plane[r * 3] = -in.camera[1].lattice_to_plane[r * 3];
        const auto r = mat::Build(in);
        Check(Has(r.findings, mat::Refusal::not_positively_oriented, 1) && !r.matrices.has_value(), "a mirrored grid is refused");
        Check(!r.reading_filled[0] && !r.reading_filled[1], "a mirrored grid: no camera's reading was worked out");
    }
    {
        auto in = MakeInputs(s);
        in.numbering_band.clear();
        const auto r = mat::Build(in);
        Check(Has(r.findings, mat::Refusal::invalid_input), "no band is refused");
        Check(!r.reading_filled[0] && !r.reading_filled[1], "no band: no camera's reading was worked out");
    }
    {
        auto in = MakeInputs(s);
        in.frame_samples.clear();
        const auto r = mat::Build(in);
        Check(Has(r.findings, mat::Refusal::frame_degenerate), "no frame samples are refused");
        Check(r.reading_filled[0] && r.reading_filled[1], "no frame samples: the readings of both cameras were worked out before it");
    }
    // The cell of camera 1 alone is a number only when there are samples enough for it (3): with fewer it is absent, not 0.
    {
        const auto in = MakeInputs(s);
        std::vector<mat::DocumentSample> few;
        unsigned of_camera_one = 0;
        for (const auto& sample : in.frame_samples) {
            if (sample.camera == 1 && ++of_camera_one > 2) continue;
            few.push_back(sample);
        }
        auto fewer = in;
        fewer.frame_samples = few;
        const auto r = mat::Build(fewer);
        Check(r.ok && r.frame.samples[1] == 2 && !r.frame.camera_one_cell_mm.has_value(), "two samples of camera 1: no cell of camera 1 alone");
        const auto all = mat::Build(in);
        Check(all.ok && all.frame.samples[1] >= 3 && all.frame.camera_one_cell_mm.has_value() && *all.frame.camera_one_cell_mm > 0, "three or more samples of camera 1: its cell alone is a number");
    }
}

std::vector<mat::GridNode> SquareNodes(double cell, double turn_deg, Point origin, int i0, int i1, int j0, int j1) {
    std::vector<mat::GridNode> out;
    const double c = cell * std::cos(turn_deg * kDeg), s = cell * std::sin(turn_deg * kDeg);
    for (int i = i0; i <= i1; ++i)
        for (int j = j0; j <= j1; ++j) out.push_back({i, j, origin.x + c * i - s * j, origin.y + s * i + c * j});
    return out;
}

void TestRightEdge() {
    const auto reference = SquareNodes(10.2, 0.3, {41.5, 22.25}, 0, 11, 0, 9);
    auto edge_with = [&](double shift, double wobble) {
        auto edge = SquareNodes(10.2, 0.3, {41.5, 22.25}, 103, 103, 0, 14);
        for (std::size_t k = 0; k < edge.size(); ++k) edge[k].x_mm += shift + (k % 2 ? wobble : -wobble);
        return edge;
    };
    {
        const auto r = mat::MeasureRightEdge(reference, edge_with(2.8, 0));
        Check(r.measured && r.findings.empty(), "2.8 mm is inside the right-edge line");
        CheckNear(r.value_mm, 2.8, 1e-9, "the value of the right edge");
        CheckNear(r.cell_mm, 10.2, 1e-9, "the cell of the reference grid");
        Check(r.rows == 15, "a row for each j");
    }
    {
        const auto r = mat::MeasureRightEdge(reference, edge_with(3.2, 0));
        Check(r.measured && Has(r.findings, mat::Refusal::right_edge_exceeded), "3.2 mm is over the line");
        CheckNear(r.value_mm, 3.2, 1e-9, "the value is not pulled by the edge nodes (the fit is the reference's only)");
    }
    {
        const auto r = mat::MeasureRightEdge(reference, edge_with(1.0, 0.6));
        Check(!r.measured && Has(r.findings, mat::Refusal::right_edge_unmeasurable) && !Has(r.findings, mat::Refusal::right_edge_exceeded), "a spread of 1.2 mm over the rows cannot be measured");
        CheckNear(r.row_spread_mm, 1.2, 1e-9, "the row spread");
    }
    {
        auto bent = reference;
        bent[5].x_mm += 1.3;   // one reference node 1.3 mm off its square place
        const auto r = mat::MeasureRightEdge(bent, edge_with(0.5, 0));
        Check(!r.measured && Has(r.findings, mat::Refusal::right_edge_unmeasurable), "a reference side that is not a square grid cannot be measured against");
        Check(r.reference_fit_max_mm > 1.0, "the reference fit's residual is reported");
    }
    {
        const std::vector<mat::GridNode> three(reference.begin(), reference.begin() + 3);
        const auto r = mat::MeasureRightEdge(three, edge_with(0.5, 0));
        Check(!r.measured && Has(r.findings, mat::Refusal::right_edge_too_few_nodes), "three reference nodes are too few");
        const auto one_row = SquareNodes(10.2, 0.3, {41.5, 22.25}, 103, 103, 0, 0);
        Check(Has(mat::MeasureRightEdge(reference, one_row).findings, mat::Refusal::right_edge_too_few_nodes), "one row is too few");
    }
}

// ---- the numbering's judgement, the frame and the shape ------------------------------------------------------------------------------
std::string KindOf(const std::optional<mat::Refusal>& refusal) {
    if (!refusal) return "decided";
    std::string code(mat::RefusalCode(*refusal));
    return code.substr(4);   // without "mat-"
}

void TestJudgeNumbering() {
    // The pure judgement: the spread of the best, then the larger component of its fraction, then the second best.
    struct Row { double best, second, fx, fy; const char* expected; };
    for (const Row& row : {Row{0.05, 31.0, 0, 0, "decided"}, Row{0.10, 0.35, 0, 0, "alignment-second-close"}, Row{0.02, 0.20, 0, 0, "alignment-second-close"},
             Row{0.05, 0.20, 0, 0, "alignment-second-close"}, Row{0.0625, 0.25, 0, 0, "decided"}, Row{0.10, 0.40, 0, 0, "decided"}, Row{0.0, 0.0, 0, 0, "alignment-second-close"},
             Row{0.25, 31.0, 0, 0, "decided"}, Row{0.2500001, 31.0, 0, 0, "alignment-spread-over-line"}, Row{0.05, 31.0, 0.25, 0, "decided"},
             Row{0.05, 31.0, 0.2500001, 0, "alignment-fraction-over-line"}, Row{0.05, 31.0, 0, -0.3, "alignment-fraction-over-line"}, Row{0.3, 31.0, 0.3, 0, "alignment-spread-over-line"},
             Row{0.05, 0.1, 0.3, 0, "alignment-fraction-over-line"}, Row{0.05, 31.0, 0.20, 0.20, "decided"}, Row{0.05, 31.0, 0.26, 0, "alignment-fraction-over-line"},
             Row{0.05, 31.0, -0.10, 0.26, "alignment-fraction-over-line"}, Row{0.3, 0.1, 0, 0, "alignment-spread-over-line"}}) {
        const std::string got = KindOf(mat::JudgeNumbering(row.best, row.second, {row.fx, row.fy}));
        Check(got == row.expected, "the judgement of best " + std::to_string(row.best) + ", second " + std::to_string(row.second) + ", fraction " + std::to_string(row.fx) + ", " + std::to_string(row.fy) + " is " + row.expected + " (got " + got + ")");
    }
    // A number that is not a number is not a decision.
    Check(mat::JudgeNumbering(std::numeric_limits<double>::quiet_NaN(), 31.0, {0, 0}) == mat::Refusal::alignment_spread_over_line, "a spread that is not a number is refused");
    Check(mat::JudgeNumbering(0.05, 31.0, {std::numeric_limits<double>::quiet_NaN(), 0}) == mat::Refusal::alignment_fraction_over_line, "a fraction that is not a number is refused");
}

// The scene with nothing tilted and the current calibration the true one: what a camera is moved by is then the only thing that is not square.
Scene LevelScene() {
    Scene s;
    s.truth[0].r = RotZ(0.2);
    s.truth[1].r = RotZ(-0.3);
    s.SetCurrentToTruth();
    return s;
}
// Camera `c` moved by (dx, dy) mm parallel to the mat: what it sees of the drawing moves by the same amount.
void MoveCamera(Scene& s, std::size_t c, double dx, double dy) {
    s.truth[c].c[0] += dx;
    s.truth[c].c[1] += dy;
}

void TestFractionLine() {
    // B moved by a fraction of a cell (the cell is 10.2 mm), the numbering found, not given.
    const auto built = [](double dx, double dy) {
        Scene s = LevelScene();
        MoveCamera(s, 1, dx, dy);
        return mat::Build(MakeInputs(s));
    };
    {
        const auto r = built(2.04, 0);   // 0.20 cell
        Check(r.ok && r.numbering.decided, "a median fraction of 0.20 cell is decided");
        CheckNear(std::abs(r.numbering.candidates[0].fraction.x), 0.20, 0.01, "the fraction is about 0.20");
    }
    {
        const auto r = built(3.06, 0);   // 0.30 cell
        Check(!r.ok && !r.matrices && r.findings.size() == 1 && Has(r.findings, mat::Refusal::alignment_fraction_over_line), "a median fraction of 0.30 cell is refused, by that line alone");
        Check(r.numbering.candidates[0].spread_cells < 0.05 && r.numbering.candidates[1].spread_cells > 1.0, "the spread and the second best were not what refused it");
        CheckNear(r.camera[1].tilt_deg, TiltOf(LevelScene().truth[1]), 1e-8, "the numbers of the reading are there when the numbering is refused");
    }
    {
        const auto r = built(0, -3.06);   // 0.30 cell on the other axis, with a minus sign
        Check(!r.ok && Has(r.findings, mat::Refusal::alignment_fraction_over_line), "a median fraction of -0.30 cell on the second axis is refused");
    }
    {
        const auto r = built(2.04, 2.04);   // 0.20 on both axes: the larger component is inside the line, the length (0.283) would not be
        Check(r.ok && r.numbering.decided, "a median fraction of (0.20, 0.20) is read by its larger component and is decided");
    }
    {
        // The same input with the numbering given: it is not held to the fraction; what it is off is kept.
        Scene s = LevelScene();
        MoveCamera(s, 1, 3.06, 0);
        auto in = MakeInputs(s);
        in.choice = mat::NumberChoice{1, 10, -19};
        const auto r = mat::Build(in);
        Check(r.ok && r.numbering.forced && r.numbering.decided, "a given numbering is built whatever the fraction");
        CheckNear(std::abs(r.numbering.candidates[0].fraction.x), 0.30, 0.01, "what the given numbering is off the current calibration is kept");
    }
}

void TestTheCurrentTurnIsDecidedOrNot() {
    Scene s = LevelScene();
    auto in = MakeInputs(s);
    {
        const auto r = mat::Build(in);
        Check(r.ok && r.numbering.current_turn_decided && !r.numbering.forced_turn_differs_from_current, "a band that tells the turns apart decides the turn");
    }
    {
        // One place only: nothing tells the turns apart. A given numbering is built, and the turn is said not to be decided.
        auto narrow = in;
        narrow.numbering_band.assign(4, Point{650, 280});
        narrow.choice = mat::NumberChoice{1, 10, -19};
        const auto r = mat::Build(narrow);
        Check(r.ok && r.numbering.forced, "a given numbering is built when the search is not clear");
        Check(!r.numbering.current_turn_decided, "the search says that its turn is not decided");
        // The turn that is given is compared with the search's best, and the search's best of a band of one place is the first of the ties.
        auto other = in;
        other.choice = mat::NumberChoice{2, 0, 0};
        const auto q = mat::Build(other);
        Check(q.numbering.forced && q.numbering.forced_turn_differs_from_current, "a given turn that is not the search's is said to differ");
    }
}

void TestCameraOneMovesCameraZeroStays() {
    // Camera 1 moved by 5 mm (3, 4) on the drawing, the mat square, camera 0 as its current calibration says. The numbering is given: 5 mm is half a cell.
    {
        Scene s = LevelScene();
        MoveCamera(s, 1, 3, 4);
        auto in = MakeInputs(s);
        in.choice = mat::NumberChoice{1, 10, -19};
        const auto r = mat::Build(in);
        Check(r.ok && r.matrices.has_value(), "camera 1 moved by 5 mm: built");
        if (r.ok) {
            CheckNear(MaxDifference(r.matrices->document_to_image[0], in.camera[0].current_document_to_image), 0, 1e-9 * 7000.0, "camera 0's new matrix is its current one");
            CheckNear(r.camera[0].corners.max_mm, 0, 1e-6, "camera 0's corners do not move");
            for (std::size_t i = 0; i < 4; ++i) CheckNear(r.camera[1].corners.length_mm[i], 5.0, 1e-6, "camera 1's corners move by 5 mm");
            CheckNear(r.frame.residual_rms_mm[1], 5.0, 1e-6, "camera 1's move from its current calibration (rms)");
            CheckNear(r.frame.residual_max_mm[1], 5.0, 1e-6, "camera 1's move from its current calibration (largest)");
            CheckNear(r.frame.residual_rms_mm[0], 0.0, 1e-6, "camera 0 does not move from its own");
            Check(r.frame.fit_samples == r.frame.samples[0] && r.frame.samples[1] > 0, "the frame is fitted to camera 0's samples");
        }
    }
    // The same on a mat that is not square: camera 0's matrix, the fixed point and the shared shape are the base scene's, whatever camera 1 does.
    {
        Scene s;
        s.mat.aspect = 1.003;
        s.mat.skew_deg = 0.15;
        const auto base = mat::Build(MakeInputs(s));
        Check(base.ok, "the base scene is built");
        for (const double move : {1.5, 5.0}) {
            Scene t = s;
            MoveCamera(t, 1, 0.8 * move, 0.6 * move);
            auto in = MakeInputs(t);
            if (move > 2) in.choice = mat::NumberChoice{1, 10, -19};
            const auto r = mat::Build(in);
            Check(r.ok && base.ok, "camera 1 moved on the non-square mat: built");
            if (!r.ok || !base.ok) continue;
            CheckNear(MaxPixelDifference(r.matrices->document_to_image[0], base.matrices->document_to_image[0]), 0, 1e-6, "camera 0's new matrix does not follow camera 1 (pixels)");
            CheckNear(r.fixed_point_cells.x, base.fixed_point_cells.x, 1e-9, "the fixed point does not follow camera 1 (x)");
            CheckNear(r.fixed_point_cells.y, base.fixed_point_cells.y, 1e-9, "the fixed point does not follow camera 1 (y)");
            for (std::size_t i = 0; i < 4; ++i) CheckNear(r.shared_shape.metric[i], base.shared_shape.metric[i], 1e-9, "the shared shape does not follow camera 1");
            CheckNear(r.camera[0].corners.max_mm, base.camera[0].corners.max_mm, 1e-6, "camera 0's corner movement does not follow camera 1");
        }
    }
}

void TestFrameSampleCounts() {
    Scene s;
    s.mat.aspect = 1.002;
    {
        auto in = MakeInputs(s);
        std::vector<mat::DocumentSample> kept;
        unsigned zero = 0;
        for (const auto& sample : in.frame_samples)
            if (sample.camera == 1 || zero++ < 2) kept.push_back(sample);
        in.frame_samples = kept;
        const auto r = mat::Build(in);
        Check(!r.ok && !r.matrices && Has(r.findings, mat::Refusal::frame_degenerate), "two samples of camera 0 do not decide a frame");
    }
    {
        auto in = MakeInputs(s);
        std::vector<mat::DocumentSample> kept;
        unsigned zero = 0;
        for (const auto& sample : in.frame_samples)
            if (sample.camera == 1 || zero++ < 3) kept.push_back(sample);
        in.frame_samples = kept;
        const auto r = mat::Build(in);
        Check(r.ok, "three samples of camera 0 decide a frame, whatever camera 1 has");
    }
    {
        auto in = MakeInputs(s);
        std::vector<mat::DocumentSample> kept;
        for (const auto& sample : in.frame_samples)
            if (sample.camera == 0) kept.push_back(sample);
        in.frame_samples = kept;
        const auto r = mat::Build(in);
        Check(!r.ok && !r.matrices && r.findings.size() == 1 && Has(r.findings, mat::Refusal::frame_degenerate, 1), "no sample of camera 1: camera 1's move cannot be given, and the stage stops on camera 1");
        Check(r.numbering.decided && r.camera[0].tilt_deg > 0, "what came before the frame is there");
    }
}

void TestTiltBeforeTheNumbering() {
    // The numbers that the reading and the current calibration alone decide are there, and the tilt line is judged, when the numbering refuses.
    Scene s;
    s.truth[0].r = RotX(3.40);
    s.truth[1].r = RotX(-3.70);
    s.SetCurrentNearTruth();
    s.spread = {0.15, 0.15};
    auto in = MakeInputs(s);
    const Mat3 scaling = {1.03, 0, -0.03 * 650, 0, 1.03, -0.03 * 280, 0, 0, 1};
    in.camera[1].current_document_to_image = Normalised(Mul(in.camera[1].current_document_to_image, scaling));
    const auto r = mat::Build(in);
    Check(!r.ok && !r.matrices.has_value(), "a numbering that refuses leaves no matrix");
    Check(r.findings.size() == 3 && r.findings[0].refusal == mat::Refusal::tilt_boundary && r.findings[0].camera == 0 && r.findings[1].refusal == mat::Refusal::tilt_exceeded && r.findings[1].camera == 1
            && r.findings[2].refusal == mat::Refusal::alignment_spread_over_line,
        "the tilts are named, camera by camera, in front of the numbering's own refusal");
    CheckNear(r.camera[0].tilt_deg, 3.40, 1e-8, "camera 0's tilt is there");
    CheckNear(r.camera[1].tilt_deg, 3.70, 1e-8, "camera 1's tilt is there");
    for (std::size_t c = 0; c < 2; ++c) {
        CheckNear(r.camera[c].current_tilt_deg, TiltOf(s.current[c]), 1e-8, "what the current calibration corrects is there");
        Check(r.camera[c].remainder_deg > 0.01, "what the current calibration leaves is there");
        Check(r.camera[c].lean_image_deg.x != 0 || r.camera[c].lean_image_deg.y != 0, "the lean in the picture is there");
    }
    Check(!r.camera[0].corners.max_mm && !r.camera[0].own_shape.stretch_ratio, "what needs the frame is not made up");
}

void TestStretchNumbers() {
    // the pure pieces
    {
        const Mat3 square = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        Check(mat::ShapeOf(square).stretch_ratio == 1.0, "a square cell has a ratio of 1");
        const Mat3 wide = {1.01, 0, 0, 0, 1 / 1.01, 0, 0, 0, 1};
        const auto shape = mat::ShapeOf(wide);
        CheckNear(shape.stretch_ratio, 1.01 * 1.01, 1e-12, "the ratio of the principal stretches (eigenvalue of the metric)");
        CheckNear(shape.aspect, 1 / (1.01 * 1.01), 1e-12, "the second column over the first");
        CheckNear(shape.skew_deg, 0, 1e-12, "no skew");
        const Mat3 identity_frame = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        const auto along_x = mat::StretchDirectionDeg(shape.metric, identity_frame);
        Check(along_x && DistanceMod180(*along_x, 0) < 1e-9, "the larger stretch along the grid's first column is along the drawing's x");
        const Mat2 tall = {1 / (1.01 * 1.01), 0, 0, 1.01 * 1.01};
        const auto along_y = mat::StretchDirectionDeg(tall, identity_frame);
        Check(along_y && DistanceMod180(*along_y, 90) < 1e-9, "the larger stretch along the second column is along the drawing's y");
        Check(!mat::StretchDirectionDeg(Mat2{1, 0, 0, 1}, identity_frame).has_value(), "a circle has no direction");
        const double a30 = 30 * kDeg;
        const Mat3 turned_frame = {std::cos(a30), -std::sin(a30), 0, std::sin(a30), std::cos(a30), 0, 0, 0, 1};
        const auto turned = mat::StretchDirectionDeg(shape.metric, turned_frame);
        Check(turned && DistanceMod180(*turned, 150) < 1e-9, "a frame that turns the drawing by 30 degrees puts the direction at 150 degrees (-30 modulo 180)");
        const Mat2 slanted = {1.0, 0.1, 0.1, 1.0};
        const auto diagonal = mat::StretchDirectionDeg(slanted, identity_frame);
        Check(diagonal && DistanceMod180(*diagonal, 45) < 1e-9, "a metric whose larger stretch is along the diagonal is at 45 degrees");
        for (const double degrees : {-179.0, -1.0, 0.0, 179.0, 400.0}) {
            const double a = degrees * kDeg;
            const Mat3 frame = {std::cos(a), -std::sin(a), 0, std::sin(a), std::cos(a), 0, 0, 0, 1};
            const auto d = mat::StretchDirectionDeg(shape.metric, frame);
            Check(d && *d >= 0 && *d < 180, "the direction is in [0, 180)");
        }
    }
    // the turns that bring the rows along the drawing's x
    Check(mat::TurnsToDrawing(0) == 0 && mat::TurnsToDrawing(44) == 0 && mat::TurnsToDrawing(46) == 1 && mat::TurnsToDrawing(-44) == 0 && mat::TurnsToDrawing(-46) == 3 && mat::TurnsToDrawing(-53.15) == 3
            && mat::TurnsToDrawing(-90.21) == 3 && mat::TurnsToDrawing(179) == 2 && mat::TurnsToDrawing(-179) == 2 && mat::TurnsToDrawing(180) == 2 && mat::TurnsToDrawing(270) == 3,
        "the quarter turns that bring the rows along the drawing's x");
    // The numbers on whole scenes: the mat turned on the drawing by 44 and by 46 degrees (the frame follows), and by 90 more. Nothing is tilted and the
    // current calibration is the true one, so the shape is the mat's alone and the frame turns with it exactly.
    {
        const auto at = [](double turn_deg) {
            Scene s = LevelScene();
            s.mat.aspect = 1.003;
            s.mat.skew_deg = 0.15;
            s.mat.turn_deg = turn_deg;
            return mat::Build(MakeInputs(s));
        };
        const auto r44 = at(44), r46 = at(46), r134 = at(134);
        Check(r44.ok && r46.ok && r134.ok, "the mat turned on the drawing is built");
        if (!(r44.ok && r46.ok && r134.ok)) return;
        CheckNear(r44.frame.angle_deg, -44.0, 0.2, "the frame follows the mat (44 degrees)");
        CheckNear(r46.frame.angle_deg, -46.0, 0.2, "the frame follows the mat (46 degrees)");
        Check(r44.frame.turns_to_drawing == mat::TurnsToDrawing(r44.frame.angle_deg) && r46.frame.turns_to_drawing != r44.frame.turns_to_drawing, "the rows are brought along the x on either side of 45 degrees");
        CheckNear(r44.shared_shape.stretch_ratio, r46.shared_shape.stretch_ratio, 1e-9, "the ratio is the same across 45 degrees");
        CheckNear(r44.shared_shape.stretch_ratio, r134.shared_shape.stretch_ratio, 1e-9, "the ratio is the same when the mat is turned by 90 degrees");
        Check(r44.shared_shape.stretch_direction_deg && r46.shared_shape.stretch_direction_deg && r134.shared_shape.stretch_direction_deg, "the directions are there");
        if (r44.shared_shape.stretch_direction_deg && r46.shared_shape.stretch_direction_deg && r134.shared_shape.stretch_direction_deg) {
            // Not to the last digit: the frame is the similarity that comes closest to the grid's own map, and a cell that is not square pulls its angle by
            // a few thousandths of a degree when the samples are not round (more when the mat is turned by 90 degrees).
            CheckNear(DistanceMod180(*r46.shared_shape.stretch_direction_deg, *r44.shared_shape.stretch_direction_deg + 2.0), 0, 0.02, "turning the mat by 2 degrees turns the direction by 2 degrees");
            CheckNear(DistanceMod180(*r134.shared_shape.stretch_direction_deg, *r44.shared_shape.stretch_direction_deg + 90.0), 0, 0.3, "turning the mat by 90 degrees turns the direction by 90 degrees");
        }
        // The diagnostics are in the common numbering, which the grid measurement's choice of axes decides, so they are not what is compared here.
        Check(r44.shared_shape.aspect > 0 && r46.shared_shape.aspect > 0, "the aspect is there");
    }
}

// ---- the right edge on a candidate ---------------------------------------------------------------------------------------------------------------
// Two cameras 700 mm from the drawing (10 pixels per mm), their candidates' matrices plain, and the mat's intersections drawn by them: camera 0's on
// the mat's square grid, camera 1's on the same grid shifted by `shift_mm` along the drawing's x. The mat is turned by `psi_deg`. Camera 1's own
// numbering is turned a quarter and moved by (10, -19) against camera 0's. The nodes of camera 1 within two cells of the top or the bottom of the
// range and left of the right edge by more than three cells are moved by `end_wobble_mm` as well.
mat::RightEdgeInputs RightEdgeScene(double psi_deg, double shift_mm, double end_wobble_mm) {
    constexpr double kCell = 10.2, kDistance = 700;
    const Point origin{41.5, 22.25};
    const Point centre[2] = {{300, 270}, {905, 276}};
    mat::RightEdgeInputs in;
    for (std::size_t c = 0; c < 2; ++c) {
        in.intrinsics[c] = {7000, 7000, 3680, 2456};
        const Mat3 plane = {1 / kDistance, 0, -centre[c].x / kDistance, 0, 1 / kDistance, -centre[c].y / kDistance, 0, 0, 1};
        in.document_to_image[c] = Mul(KOf(mat::Intrinsics{7000, 7000, 3680, 2456}), plane);
    }
    in.choice = mat::NumberChoice{1, 10, -19};
    in.turns_to_drawing = mat::TurnsToDrawing(-psi_deg);
    in.right_mm = 1100;
    in.top_mm = 60;
    in.bottom_mm = 480;
    const double c = kCell * std::cos(psi_deg * kDeg), s = kCell * std::sin(psi_deg * kDeg);
    for (int i = -140; i <= 140; ++i)
        for (int j = -140; j <= 140; ++j) {
            const Point on_mat{origin.x + c * i - s * j, origin.y + s * i + c * j};
            if (on_mat.y < 40 || on_mat.y > 520) continue;
            if (on_mat.x >= 450 && on_mat.x <= 640) {
                in.nodes[0].push_back({i, j, Point{(on_mat.x - centre[0].x) / kDistance, (on_mat.y - centre[0].y) / kDistance}});
            }
            if (on_mat.x >= 560 && on_mat.x <= 1160) {
                Point drawn{on_mat.x + shift_mm, on_mat.y};
                if (on_mat.x < in.right_mm - 3 * kCell && (on_mat.y < in.top_mm + 2 * kCell || on_mat.y > in.bottom_mm - 2 * kCell)) drawn.x += end_wobble_mm;
                // camera 1's own numbering: the common one is Rot(1) own + (10, -19), so own = Rot(1)^T (common - (10, -19)) = (j + 19, -(i - 10)).
                in.nodes[1].push_back({j + 19, -(i - 10), Point{(drawn.x - centre[1].x) / kDistance, (drawn.y - centre[1].y) / kDistance}});
            }
        }
    return in;
}

void TestRightEdgeOnCandidate() {
    // The same shift of camera 1 gives the same value however the mat is put on the drawing (either side of 45 degrees, either side of a quarter turn).
    for (const double psi : {0.0, -37.0, -44.0, -46.0, -53.0, 30.0, 100.0}) {
        // Where the right edge falls against the cells of the grid does not change the rows that are taken: the same shift, the right edge moved by 3 mm
        // at a time across a cell.
        for (const double right : {1103.0, 1106.0, 1109.0}) {
            auto scene = RightEdgeScene(psi, 2.0, 0.0);
            scene.right_mm = right;
            const auto moved = mat::RightEdgeOnCandidate(scene);
            Check(moved.measured && moved.findings.empty() && moved.rows >= 4, "a right edge at another place against the cells is measured (" + std::to_string(psi) + ", " + std::to_string(right) + ")");
            CheckNear(moved.value_mm, 2.0, 1e-6, "the value at another place of the right edge (" + std::to_string(psi) + ", " + std::to_string(right) + ")");
        }
        const std::string at = " (the mat turned by " + std::to_string(psi) + ")";
        const auto r = mat::RightEdgeOnCandidate(RightEdgeScene(psi, 2.0, 0.0));
        Check(r.measured && r.findings.empty(), "a shift of 2.0 mm is measured and inside the line" + at);
        CheckNear(r.value_mm, 2.0, 1e-6, "the value of the right edge" + at);
        Check(r.rows >= 15, "enough rows cross the right edge" + at);
        const auto over = mat::RightEdgeOnCandidate(RightEdgeScene(psi, 3.2, 0.0));
        Check(over.measured && Has(over.findings, mat::Refusal::right_edge_exceeded), "a shift of 3.2 mm is over the line" + at);
        CheckNear(over.value_mm, 3.2, 1e-6, "the value of the right edge, over the line" + at);
        // The nodes of rows that the top or the bottom of the range ends are not what the right edge is measured on.
        const auto wobbled = mat::RightEdgeOnCandidate(RightEdgeScene(psi, 2.0, 1.5));
        Check(wobbled.measured && wobbled.findings.empty(), "the rows that the top or the bottom ends do not spoil the measurement" + at);
        CheckNear(wobbled.value_mm, 2.0, 1e-6, "the value is the same when those nodes are off" + at);
    }
    // The measurement says when it cannot be measured.
    {
        auto in = RightEdgeScene(-37.0, 1.0, 0.0);
        in.right_mm = 5000;   // the right edge is beyond what camera 1 sees: no row crosses it
        const auto r = mat::RightEdgeOnCandidate(in);
        Check(!r.measured && Has(r.findings, mat::Refusal::right_edge_too_few_nodes), "no row crossing the right edge is too few");
    }
    {
        auto in = RightEdgeScene(0.0, 1.0, 0.0);
        in.nodes[0].resize(3);
        Check(Has(mat::RightEdgeOnCandidate(in).findings, mat::Refusal::right_edge_too_few_nodes), "three nodes of the reference side are too few");
    }
    {
        auto in = RightEdgeScene(0.0, 1.0, 0.0);
        in.document_to_image[1] = {1, 2, 3, 2, 4, 6, 1, 2, 3};
        Check(Has(mat::RightEdgeOnCandidate(in).findings, mat::Refusal::invalid_input), "a matrix that cannot be inverted is refused");
        auto bad = RightEdgeScene(0.0, 1.0, 0.0);
        bad.choice.turns = 4;
        Check(Has(mat::RightEdgeOnCandidate(bad).findings, mat::Refusal::invalid_input), "a turn outside 0 to 3 is refused");
    }
}

// ---- the second implementation's numbers ---------------------------------------------------------------------------------------------------------
struct FixtureFailure {
    [[noreturn]] static void Fail(std::string_view, std::string_view) { throw std::runtime_error("fixture json"); }
};
const pj::JsonValue& At(const pj::JsonValue& v, const char* key) { return v.object.at(key); }
bool HasKey(const pj::JsonValue& v, const char* key) { return v.object.find(key) != v.object.end(); }
bool IsNull(const pj::JsonValue& v) { return v.kind == pj::JsonKind::null_value; }
double Num(const pj::JsonValue& v) { return std::strtod(v.string.c_str(), nullptr); }
std::vector<double> Nums(const pj::JsonValue& v) {
    std::vector<double> out;
    for (const auto& item : v.array) out.push_back(Num(item));
    return out;
}
Mat3 ToMat3(const pj::JsonValue& v) {
    const auto n = Nums(v);
    Mat3 m{};
    for (std::size_t i = 0; i < 9 && i < n.size(); ++i) m[i] = n[i];
    return m;
}
bool Bound(const pj::JsonValue& expected, const char* group) {
    for (const auto& g : At(expected, "bindingGroups").array)
        if (g.string == group) return true;
    return false;
}
std::string StateName(mat::LineState state) { return state == mat::LineState::inside ? "inside" : state == mat::LineState::boundary ? "boundary" : "exceeded"; }

mat::Inputs InputsOf(const pj::JsonValue& scene) {
    mat::Inputs in;
    for (std::size_t c = 0; c < 2; ++c) {
        const auto& cam = At(scene, "cameras").array[c];
        const auto& k = At(cam, "intrinsics");
        in.camera[c].intrinsics = {Num(At(k, "fx")), Num(At(k, "fy")), Num(At(k, "cx")), Num(At(k, "cy"))};
        in.camera[c].image_width = static_cast<std::uint32_t>(Num(At(cam, "width")));
        in.camera[c].image_height = static_cast<std::uint32_t>(Num(At(cam, "height")));
        in.camera[c].lattice_to_plane = ToMat3(At(cam, "latticeToPlane"));
        in.camera[c].current_document_to_image = ToMat3(At(cam, "currentDocumentToImage"));
        in.camera[c].method_spread_deg = Num(At(cam, "methodSpreadDeg"));
    }
    for (const auto& p : At(scene, "numberingBand").array) in.numbering_band.push_back({Num(p.array[0]), Num(p.array[1])});
    for (const auto& p : At(scene, "frameSamples").array) in.frame_samples.push_back({Num(p.array[0]), Num(p.array[1]), static_cast<int>(Num(p.array[2]))});
    in.nominal_cell_mm = Num(At(scene, "nominalCellMm"));
    if (HasKey(scene, "forcedNumbering")) {
        const auto& f = At(scene, "forcedNumbering");
        in.choice = mat::NumberChoice{static_cast<int>(Num(At(f, "turns"))), static_cast<int>(Num(At(f, "shiftX"))), static_cast<int>(Num(At(f, "shiftY")))};
    }
    return in;
}

void CheckShapeAgainst(const mat::Shape& shape, const pj::JsonValue& e, const std::string& what) {
    CheckNear(shape.aspect, Num(At(e, "aspect")), 1e-12, what + ": the aspect");
    CheckNear(shape.skew_deg, Num(At(e, "skewDeg")), 1e-9, what + ": the skew");
    CheckNear(shape.stretch_ratio, Num(At(e, "stretchRatio")), 1e-9, what + ": the ratio of the principal stretches");
    const auto& direction = At(e, "stretchDirectionDeg");
    if (IsNull(direction)) Check(!shape.stretch_direction_deg.has_value(), what + ": a circle has no direction");
    else {
        Check(shape.stretch_direction_deg.has_value(), what + ": the direction is there");
        if (shape.stretch_direction_deg) CheckNear(DistanceMod180(*shape.stretch_direction_deg, Num(direction)), 0, 1e-7, what + ": the direction of the larger stretch");
    }
}

void CheckScene(const pj::JsonValue& scene, const std::string& name) {
    const auto in = InputsOf(scene);
    const auto& e = At(scene, "expected");
    const auto r = mat::Build(in);
    const std::string at = " (" + name + ")";
    Check(r.ok == (e.object.at("ok").boolean), "the scene is built or refused as expected" + at);
    if (Bound(e, "refusals")) {
        const auto& refusals = At(e, "refusals").array;
        Check(refusals.size() == r.findings.size(), "the number of refusals" + at);
        for (const auto& want : refusals) {
            const std::string code = At(want, "code").string;
            const int camera = static_cast<int>(Num(At(want, "camera")));
            Check(std::any_of(r.findings.begin(), r.findings.end(), [&](const mat::Finding& f) { return mat::RefusalCode(f.refusal) == code && f.camera == camera; }), "the refusal " + code + at);
        }
        Check(r.ok == r.matrices.has_value(), "a matrix only when built" + at);
    }
    if (Bound(e, "numbering")) {
        const auto& n = At(e, "numbering");
        const auto& search = At(n, "search").array;
        const auto& best = At(n, "best");
        Check(r.numbering.decided == At(n, "decided").boolean && r.numbering.forced == At(n, "forced").boolean, "the numbering is decided or not as expected" + at);
        Check(r.numbering.candidates[0].choice.turns == static_cast<int>(Num(At(best, "turns"))) && r.numbering.candidates[0].choice.shift_x == static_cast<int>(Num(At(best, "shiftX")))
                && r.numbering.candidates[0].choice.shift_y == static_cast<int>(Num(At(best, "shiftY"))),
            "the numbering" + at);
        CheckNear(r.numbering.candidates[0].fraction.x, Nums(At(best, "fraction"))[0], 1e-9, "the fraction x" + at);
        CheckNear(r.numbering.candidates[0].fraction.y, Nums(At(best, "fraction"))[1], 1e-9, "the fraction y" + at);
        CheckNear(r.numbering.candidates[0].spread_cells, Num(At(best, "spreadCells")), 1e-9, "the spread" + at);
        for (std::size_t i = 1; i < 4 && i < search.size(); ++i) {
            const auto& row = search[i];
            // two candidates that spread the same to the last digits can come in either order: the turn is compared when the spread tells them apart
            if (std::abs(Num(At(row, "spreadCells")) - Num(At(search[i == 1 ? 2 : 1], "spreadCells"))) > 1e-6)
                Check(r.numbering.candidates[i].choice.turns == static_cast<int>(Num(At(row, "turns"))), "the turn of a candidate of the search" + at);
            CheckNear(r.numbering.candidates[i].spread_cells, Num(At(row, "spreadCells")), 1e-7, "the spread of a candidate of the search" + at);
        }
        CheckNear(r.numbering.candidates[1].spread_cells, Num(At(n, "secondSpreadCells")), 1e-7, "the second best's spread" + at);
        Check(r.numbering.current_turn_decided == At(n, "currentTurnDecided").boolean, "whether the search decides the turn" + at);
        if (HasKey(n, "forcedTurnDiffersFromBestOfCurrent")) Check(r.numbering.forced_turn_differs_from_current == At(n, "forcedTurnDiffersFromBestOfCurrent").boolean, "whether the given turn differs" + at);
    }
    for (std::size_t c = 0; c < 2; ++c) {
        const auto& ex = At(e, "cameras").array[c];
        const auto& n = r.camera[c];
        if (Bound(e, "cameras.pre")) {
            CheckNear(n.tilt_deg, Num(At(ex, "tiltDeg")), 1e-9, "the tilt" + at);
            Check(StateName(mat::CompareTilt(n.tilt_deg, in.camera[c].method_spread_deg)) == At(ex, "tiltState").string, "the tilt against its line" + at);
            CheckNear(n.lean_image_deg.x, Nums(At(ex, "leanImageDeg"))[0], 1e-9, "the lean along the picture's x" + at);
            CheckNear(n.lean_image_deg.y, Nums(At(ex, "leanImageDeg"))[1], 1e-9, "the lean along the picture's y" + at);
            CheckNear(n.current_tilt_deg, Num(At(ex, "currentTiltDeg")), 1e-9, "the current tilt" + at);
            CheckNear(n.remainder_deg, Num(At(ex, "remainderDeg")), 1e-9, "the remainder" + at);
        }
        if (Bound(e, "cameras.post")) {
            CheckNear(std::remainder(n.lean_direction_drawing_deg - Num(At(ex, "leanDirectionDrawingDeg")), 360.0), 0, 1e-7, "the lean's direction" + at);
            CheckNear(n.lean_drawing_deg.x, Nums(At(ex, "leanDrawingDeg"))[0], 1e-9, "the lean vector x" + at);
            CheckNear(n.lean_drawing_deg.y, Nums(At(ex, "leanDrawingDeg"))[1], 1e-9, "the lean vector y" + at);
            CheckNear(n.current_lean_drawing_deg.x, Nums(At(ex, "currentLeanDrawingDeg"))[0], 1e-9, "the current lean x" + at);
            CheckNear(n.current_lean_drawing_deg.y, Nums(At(ex, "currentLeanDrawingDeg"))[1], 1e-9, "the current lean y" + at);
            CheckNear(n.remainder_lean_drawing_deg.x, Nums(At(ex, "remainderLeanDrawingDeg"))[0], 1e-9, "the remainder vector x" + at);
            CheckNear(n.remainder_lean_drawing_deg.y, Nums(At(ex, "remainderLeanDrawingDeg"))[1], 1e-9, "the remainder vector y" + at);
            CheckNear(n.remainder_after_deg, Num(At(ex, "remainderAfterDeg")), 1e-6, "what is left after" + at);
            for (std::size_t i = 0; i < 4; ++i) {
                CheckNear(n.corners.length_mm[i], Nums(At(ex, "cornerMoveMm"))[i], 1e-6, "a corner's movement" + at);
                CheckNear(n.corners.vector_mm[i].x, Nums(At(ex, "cornerMoveVectorMm"))[i * 2], 1e-6, "a corner's movement x" + at);
                CheckNear(n.corners.vector_mm[i].y, Nums(At(ex, "cornerMoveVectorMm"))[i * 2 + 1], 1e-6, "a corner's movement y" + at);
            }
        }
    }
    if (Bound(e, "shapes")) {
        const auto& shared = At(e, "shared");
        for (std::size_t i = 0; i < 4; ++i) {
            CheckNear(r.shared_root[i], Nums(At(shared, "root"))[i], 1e-12, "the shared root" + at);
            CheckNear(r.shared_shape.metric[i], Nums(At(shared, "metric"))[i], 1e-12, "the shared metric" + at);
        }
        CheckShapeAgainst(r.shared_shape, shared, "the shared shape" + at);
        for (std::size_t c = 0; c < 2; ++c) {
            const auto& own = At(e, "ownShapes").array[c];
            for (std::size_t i = 0; i < 4; ++i) CheckNear(r.camera[c].own_shape.metric[i], Nums(At(own, "metric"))[i], 1e-12, "an own metric" + at);
            CheckShapeAgainst(r.camera[c].own_shape, own, "an own shape" + at);
            CheckNear(r.camera[c].evidence_shape.aspect, Num(At(own, "evidenceAspect")), 1e-12, "the evidence's aspect" + at);
            CheckNear(r.camera[c].evidence_shape.skew_deg, Num(At(own, "evidenceSkewDeg")), 1e-9, "the evidence's skew" + at);
            CheckNear(r.camera[c].evidence_shape.stretch_ratio, Num(At(own, "evidenceStretchRatio")), 1e-9, "the evidence's ratio" + at);
            Check(r.camera[c].evidence_turns_to_common == static_cast<int>(Num(At(own, "evidenceTurnsToCommon"))), "the turn from the evidence to the common numbering" + at);
        }
    }
    if (Bound(e, "fixedPoint")) {
        CheckNear(r.fixed_point_cells.x, Nums(At(e, "fixedPoint"))[0], 1e-9, "the fixed point x" + at);
        CheckNear(r.fixed_point_cells.y, Nums(At(e, "fixedPoint"))[1], 1e-9, "the fixed point y" + at);
    }
    if (Bound(e, "frame")) {
        const auto& frame = At(e, "frame");
        CheckNear(r.frame.cell_mm, Num(At(frame, "cellMm")), 1e-9, "the frame's cell" + at);
        CheckNear(r.frame.angle_deg, Num(At(frame, "angleDeg")), 1e-9, "the frame's angle" + at);
        CheckNear(MaxDifference(r.frame.document_to_lattice, ToMat3(At(frame, "documentToLattice"))), 0, 1e-9, "the frame's matrix" + at);
        Check(r.frame.fit_samples == static_cast<unsigned>(Num(At(frame, "fitSamples"))), "the samples that decide the frame" + at);
        Check(r.frame.turns_to_drawing == static_cast<int>(Num(At(frame, "turnsToDrawing"))), "the turns to the drawing" + at);
        CheckNear(r.frame.cell_ratio_to_nominal, Num(At(frame, "cellRatioToNominal")), 1e-12, "the cell against the nominal" + at);
        const auto& one = At(frame, "cameraOneCellMm");
        if (IsNull(one)) Check(!r.frame.camera_one_cell_mm.has_value(), "no cell from camera 1 alone with fewer than 3 samples" + at);
        else {
            Check(r.frame.camera_one_cell_mm.has_value(), "a cell from camera 1 alone" + at);
            if (r.frame.camera_one_cell_mm) CheckNear(*r.frame.camera_one_cell_mm, Num(one), 1e-9 * Num(one), "the cell of a frame fitted to camera 1 alone" + at);
        }
        for (std::size_t c = 0; c < 2; ++c) {
            CheckNear(r.frame.residual_max_mm[c], Nums(At(frame, "residualMaxMm"))[c], 1e-7, "the frame's largest residual" + at);
            CheckNear(r.frame.residual_rms_mm[c], Nums(At(frame, "residualRmsMm"))[c], 1e-7, "the frame's residual rms" + at);
            Check(r.frame.samples[c] == static_cast<unsigned>(Nums(At(frame, "samples"))[c]), "the frame's sample count" + at);
        }
    }
    if (Bound(e, "matrices") && r.matrices) {
        for (std::size_t c = 0; c < 2; ++c) {
            const Mat3 expected = ToMat3(At(e, "documentToImage").array[c]);
            const Mat3 shaped = ToMat3(At(e, "shapedGridToPlane").array[c]);
            // pixels (the entries are large, a relative bound on them would hide a small move)
            CheckNear(MaxPixelDifference(r.matrices->document_to_image[c], expected), 0, 1e-6, "a document-to-image matrix (pixels)" + at);
            CheckNear(MaxDifference(r.matrices->document_to_image[c], expected), 0, 1e-9 * 7000.0, "a document-to-image matrix (entries)" + at);
            CheckNear(MaxDifference(r.matrices->shaped_grid_to_plane[c], shaped), 0, 1e-9 * std::abs(shaped[8]), "a shaped matrix" + at);
        }
    }
}

void TestFixture(const std::string& directory) {
    std::ifstream file(directory + "/scene.json", std::ios::binary);
    Check(static_cast<bool>(file), "the fixture is there");
    if (!file) return;
    const std::string text{std::istreambuf_iterator<char>(file), {}};
    const pj::JsonValue root = pj::BasicJsonParser<FixtureFailure, 1U << 21>(text).Parse();
    Check(Num(At(root, "fixtureVersion")) == 3, "the fixture is the third version");
    // the base scene and the scenes that vary it
    CheckScene(root, "base");
    unsigned bound = 0;
    for (const auto& scene : At(root, "scenes").array) {
        if (!At(scene, "binding").boolean) continue;
        CheckScene(scene, At(scene, "name").string);
        ++bound;
    }
    Check(bound >= 20, "the scenes are all read");
    // The base scene does not name its shape's diagnostics in the shared fields of the scenes that turn the numbering: they are checked above, by their own rows.
    // the pure table of the numbering's judgement
    for (const auto& row : At(root, "numberingJudgement").array) {
        if (At(row, "forced").boolean) continue;   // a given numbering is not judged: the stage's scenes above hold it
        const auto fraction = Nums(At(row, "fractionCells"));
        const std::string got = KindOf(mat::JudgeNumbering(Num(At(row, "bestSpreadCells")), Num(At(row, "secondSpreadCells")), {fraction[0], fraction[1]}));
        Check(got == At(row, "expected").string, "the judgement table: " + At(row, "note").string);
    }
    // the cell against the nominal one: only the ratio changes
    {
        const auto in = InputsOf(root);
        const auto base = mat::Build(in);
        for (const auto& variant : At(root, "nominalVariants").array) {
            auto changed = in;
            changed.nominal_cell_mm = Num(At(variant, "nominalCellMm"));
            const auto r = mat::Build(changed);
            Check(r.ok && base.ok, "a scene with another nominal cell is built");
            if (!r.ok || !base.ok) continue;
            for (std::size_t c = 0; c < 2; ++c)
                for (std::size_t i = 0; i < 9; ++i) Check(r.matrices->document_to_image[c][i] == base.matrices->document_to_image[c][i], "the nominal cell does not touch a matrix");
            CheckNear(r.frame.cell_ratio_to_nominal, Num(At(variant, "cellRatioToNominal")), 1e-12, "the cell against the nominal one");
        }
    }
    // the right edge
    const auto& edge = At(root, "rightEdge");
    std::vector<mat::GridNode> reference, nodes;
    for (const auto& p : At(edge, "reference").array) reference.push_back({static_cast<int>(Num(p.array[0])), static_cast<int>(Num(p.array[1])), Num(p.array[2]), Num(p.array[3])});
    for (const auto& p : At(edge, "edge").array) nodes.push_back({static_cast<int>(Num(p.array[0])), static_cast<int>(Num(p.array[1])), Num(p.array[2]), Num(p.array[3])});
    const auto measured = mat::MeasureRightEdge(reference, nodes);
    const auto& ee = At(edge, "expected");
    Check(measured.measured, "the fixture's right edge is measured");
    CheckNear(measured.value_mm, Num(At(ee, "valueMm")), 1e-9, "the right edge's value (fixture)");
    CheckNear(measured.row_spread_mm, Num(At(ee, "rowSpreadMm")), 1e-9, "the right edge's row spread (fixture)");
    CheckNear(measured.reference_fit_max_mm, Num(At(ee, "referenceFitMaxMm")), 1e-9, "the reference fit's largest residual (fixture)");
    CheckNear(measured.reference_fit_rms_mm, Num(At(ee, "referenceFitRmsMm")), 1e-9, "the reference fit's rms (fixture)");
    CheckNear(measured.cell_mm, Num(At(ee, "cellMm")), 1e-9, "the reference cell (fixture)");
    CheckNear(measured.error_mm, Num(At(ee, "errorMm")), 1e-9, "the right edge's error (fixture)");
}
}  // namespace

int main(int argc, char** argv) {
    try {
        TestLines();
        TestSquareMatGivesTheTrueMatrices();
        TestShapedSceneDrawsTheMatSquare();
        TestShapeStep();
        TestNumbering();
        TestJudgeNumbering();
        TestFractionLine();
        TestTheCurrentTurnIsDecidedOrNot();
        TestCameraOneMovesCameraZeroStays();
        TestFrameSampleCounts();
        TestTiltLine();
        TestTiltBeforeTheNumbering();
        TestInvalidInputs();
        TestStretchNumbers();
        TestRightEdge();
        TestRightEdgeOnCandidate();
        if (argc > 1) TestFixture(argv[1]);
        else Check(false, "the fixture folder is given");
    } catch (const std::exception& e) {
        std::cerr << "FAIL exception: " << e.what() << '\n';
        ++failures;
    }
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
