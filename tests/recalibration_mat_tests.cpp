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
#include <stdexcept>
#include <string>
#include <vector>

namespace mat = a0::m2::experimental::recalibration::mat;
namespace render = a0::m2::render;
namespace cr = a0::m2::experimental::content_registration;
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
    Check(mat::RefusalCode(mat::Refusal::tilt_boundary) == "tilt-boundary" && mat::RefusalCode(mat::Refusal::tilt_exceeded) == "tilt-exceeded", "the boundary and the exceeded are two codes");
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
    CheckNear(r.shared_shape.aspect, 1.003, 1e-9, "the aspect of the shared shape");
    CheckNear(r.shared_shape.angle_deg, 89.85, 1e-7, "the angle of the shared shape");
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
        Check(Has(mat::Build(in).findings, mat::Refusal::invalid_input), "a matrix that is not finite is refused");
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
    }
    {
        auto in = MakeInputs(s);
        in.numbering_band.clear();
        Check(Has(mat::Build(in).findings, mat::Refusal::invalid_input), "no band is refused");
    }
    {
        auto in = MakeInputs(s);
        in.frame_samples.clear();
        Check(Has(mat::Build(in).findings, mat::Refusal::frame_degenerate), "no frame samples are refused");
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

// ---- the second implementation's numbers ------------------------------------------------------------------------------------------
struct FixtureFailure {
    [[noreturn]] static void Fail(std::string_view, std::string_view) { throw std::runtime_error("fixture json"); }
};
const pj::JsonValue& At(const pj::JsonValue& v, const char* key) { return v.object.at(key); }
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

void TestFixture(const std::string& directory) {
    std::ifstream file(directory + "/scene.json", std::ios::binary);
    Check(static_cast<bool>(file), "the fixture is there");
    if (!file) return;
    const std::string text{std::istreambuf_iterator<char>(file), {}};
    const pj::JsonValue root = pj::BasicJsonParser<FixtureFailure, 1U << 21>(text).Parse();
    mat::Inputs in;
    for (std::size_t c = 0; c < 2; ++c) {
        const auto& cam = At(root, "cameras").array[c];
        const auto& k = At(cam, "intrinsics");
        in.camera[c].intrinsics = {Num(At(k, "fx")), Num(At(k, "fy")), Num(At(k, "cx")), Num(At(k, "cy"))};
        in.camera[c].image_width = static_cast<std::uint32_t>(Num(At(cam, "width")));
        in.camera[c].image_height = static_cast<std::uint32_t>(Num(At(cam, "height")));
        in.camera[c].lattice_to_plane = ToMat3(At(cam, "latticeToPlane"));
        in.camera[c].current_document_to_image = ToMat3(At(cam, "currentDocumentToImage"));
        in.camera[c].method_spread_deg = Num(At(cam, "methodSpreadDeg"));
    }
    for (const auto& p : At(root, "numberingBand").array) in.numbering_band.push_back({Num(p.array[0]), Num(p.array[1])});
    for (const auto& p : At(root, "frameSamples").array) in.frame_samples.push_back({Num(p.array[0]), Num(p.array[1]), static_cast<int>(Num(p.array[2]))});
    in.nominal_cell_mm = Num(At(root, "nominalCellMm"));
    const auto& e = At(root, "expected");
    const auto r = mat::Build(in);
    Check(r.ok && r.matrices.has_value(), "the fixture's scene is built");
    if (!r.ok) return;
    const auto& best = At(At(e, "numbering"), "best");
    Check(r.numbering.candidates[0].choice.turns == static_cast<int>(Num(At(best, "turns"))) && r.numbering.candidates[0].choice.shift_x == static_cast<int>(Num(At(best, "shiftX")))
        && r.numbering.candidates[0].choice.shift_y == static_cast<int>(Num(At(best, "shiftY"))), "the numbering (fixture)");
    CheckNear(r.numbering.candidates[0].fraction.x, Nums(At(best, "fraction"))[0], 1e-9, "the fraction x (fixture)");
    CheckNear(r.numbering.candidates[0].fraction.y, Nums(At(best, "fraction"))[1], 1e-9, "the fraction y (fixture)");
    CheckNear(r.numbering.candidates[0].spread_cells, Num(At(best, "spreadCells")), 1e-9, "the spread (fixture)");
    CheckNear(r.numbering.candidates[1].spread_cells, Num(At(At(e, "numbering"), "secondSpreadCells")), 1e-7, "the second best's spread (fixture)");
    const auto& shared = At(e, "shared");
    for (std::size_t i = 0; i < 4; ++i) {
        CheckNear(r.shared_root[i], Nums(At(shared, "root"))[i], 1e-12, "the shared root (fixture)");
        CheckNear(r.shared_shape.metric[i], Nums(At(shared, "metric"))[i], 1e-12, "the shared metric (fixture)");
    }
    CheckNear(r.shared_shape.aspect, Num(At(shared, "aspect")), 1e-12, "the shared aspect (fixture)");
    CheckNear(r.shared_shape.angle_deg, Num(At(shared, "angleDeg")), 1e-9, "the shared angle (fixture)");
    for (std::size_t c = 0; c < 2; ++c) {
        const auto& own = At(e, "ownShapes").array[c];
        CheckNear(r.camera[c].own_shape.aspect, Num(At(own, "aspect")), 1e-12, "an own aspect (fixture)");
        CheckNear(r.camera[c].own_shape.angle_deg, Num(At(own, "angleDeg")), 1e-9, "an own angle (fixture)");
    }
    CheckNear(r.fixed_point_cells.x, Nums(At(e, "fixedPoint"))[0], 1e-9, "the fixed point x (fixture)");
    CheckNear(r.fixed_point_cells.y, Nums(At(e, "fixedPoint"))[1], 1e-9, "the fixed point y (fixture)");
    const auto& frame = At(e, "frame");
    CheckNear(r.frame.cell_mm, Num(At(frame, "cellMm")), 1e-9, "the frame's cell (fixture)");
    CheckNear(r.frame.angle_deg, Num(At(frame, "angleDeg")), 1e-9, "the frame's angle (fixture)");
    const Mat3 frame_matrix = ToMat3(At(frame, "documentToLattice"));
    CheckNear(MaxDifference(r.frame.document_to_lattice, frame_matrix), 0, 1e-9, "the frame's matrix (fixture)");
    for (std::size_t c = 0; c < 2; ++c) {
        CheckNear(r.frame.residual_max_mm[c], Nums(At(frame, "residualMaxMm"))[c], 1e-7, "the frame's largest residual (fixture)");
        CheckNear(r.frame.residual_rms_mm[c], Nums(At(frame, "residualRmsMm"))[c], 1e-7, "the frame's residual rms (fixture)");
        Check(r.frame.samples[c] == static_cast<unsigned>(Nums(At(frame, "samples"))[c]), "the frame's sample count (fixture)");
    }
    for (std::size_t c = 0; c < 2; ++c) {
        const Mat3 expected = ToMat3(At(e, "documentToImage").array[c]);
        const Mat3 shaped = ToMat3(At(e, "shapedGridToPlane").array[c]);
        // pixels (the entries are large, a relative bound on them would hide a small move)
        CheckNear(MaxPixelDifference(r.matrices->document_to_image[c], expected), 0, 1e-6, "a document-to-image matrix (fixture, pixels)");
        CheckNear(MaxDifference(r.matrices->document_to_image[c], expected), 0, 1e-9 * 7000.0, "a document-to-image matrix (fixture, entries)");
        CheckNear(MaxDifference(r.matrices->shaped_grid_to_plane[c], shaped), 0, 1e-9 * std::abs(shaped[8]), "a shaped matrix (fixture)");
        const auto& ex = At(e, "cameras").array[c];
        const auto& n = r.camera[c];
        CheckNear(n.tilt_deg, Num(At(ex, "tiltDeg")), 1e-9, "the tilt (fixture)");
        CheckNear(n.lean_image_deg.x, Nums(At(ex, "leanImageDeg"))[0], 1e-9, "the lean along the picture's x (fixture)");
        CheckNear(n.lean_image_deg.y, Nums(At(ex, "leanImageDeg"))[1], 1e-9, "the lean along the picture's y (fixture)");
        CheckNear(n.lean_direction_drawing_deg, Num(At(ex, "leanDirectionDrawingDeg")), 1e-7, "the lean's direction (fixture)");
        CheckNear(n.lean_drawing_deg.x, Nums(At(ex, "leanDrawingDeg"))[0], 1e-9, "the lean vector x (fixture)");
        CheckNear(n.lean_drawing_deg.y, Nums(At(ex, "leanDrawingDeg"))[1], 1e-9, "the lean vector y (fixture)");
        CheckNear(n.current_tilt_deg, Num(At(ex, "currentTiltDeg")), 1e-9, "the current tilt (fixture)");
        CheckNear(n.current_lean_drawing_deg.x, Nums(At(ex, "currentLeanDrawingDeg"))[0], 1e-9, "the current lean x (fixture)");
        CheckNear(n.remainder_deg, Num(At(ex, "remainderDeg")), 1e-9, "the remainder (fixture)");
        CheckNear(n.remainder_lean_drawing_deg.y, Nums(At(ex, "remainderLeanDrawingDeg"))[1], 1e-9, "the remainder vector y (fixture)");
        CheckNear(n.remainder_after_deg, Num(At(ex, "remainderAfterDeg")), 1e-6, "what is left after (fixture)");
        for (std::size_t i = 0; i < 4; ++i) {
            CheckNear(n.corners.length_mm[i], Nums(At(ex, "cornerMoveMm"))[i], 1e-6, "a corner's movement (fixture)");
            CheckNear(n.corners.vector_mm[i].x, Nums(At(ex, "cornerMoveVectorMm"))[i * 2], 1e-6, "a corner's movement x (fixture)");
            CheckNear(n.corners.vector_mm[i].y, Nums(At(ex, "cornerMoveVectorMm"))[i * 2 + 1], 1e-6, "a corner's movement y (fixture)");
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
        TestTiltLine();
        TestInvalidInputs();
        TestRightEdge();
        if (argc > 1) TestFixture(argv[1]);
        else Check(false, "the fixture folder is given");
    } catch (const std::exception& e) {
        std::cerr << "FAIL exception: " << e.what() << '\n';
        ++failures;
    }
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
