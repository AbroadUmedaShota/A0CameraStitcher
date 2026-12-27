#include "a0/m2/experimental/recalibration_mat.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace a0::m2::experimental::recalibration::mat {
namespace {
constexpr double kDegrees = 3.14159265358979323846 / 180.0;
using Complex = std::complex<double>;

bool Finite(const Mat3& m) {
    return std::all_of(m.begin(), m.end(), [](double v) { return std::isfinite(v); });
}
bool Finite(const Mat2& m) {
    return std::all_of(m.begin(), m.end(), [](double v) { return std::isfinite(v); });
}

// 2x2, row-major.
Mat2 Mul2(const Mat2& a, const Mat2& b) {
    return {a[0] * b[0] + a[1] * b[2], a[0] * b[1] + a[1] * b[3], a[2] * b[0] + a[3] * b[2], a[2] * b[1] + a[3] * b[3]};
}
double Det2(const Mat2& a) { return a[0] * a[3] - a[1] * a[2]; }
Mat2 Inv2(const Mat2& a) {
    const double d = Det2(a);
    if (!(std::abs(d) > 0) || !std::isfinite(d)) throw std::invalid_argument("recalibration mat: a 2x2 matrix is not invertible");
    return {a[3] / d, -a[1] / d, -a[2] / d, a[0] / d};
}
// The symmetric positive square root of a symmetric positive definite 2x2 matrix: (P + sqrt(det) I) / sqrt(trace + 2 sqrt(det)).
Mat2 Sqrt2(const Mat2& p) {
    const double d = Det2(p), t = p[0] + p[3];
    if (!(d > 0) || !(t > 0) || !std::isfinite(d) || !std::isfinite(t)) throw std::invalid_argument("recalibration mat: a 2x2 metric is not positive definite");
    const double r = std::sqrt(d), k = std::sqrt(t + 2 * r);
    return {(p[0] + r) / k, p[1] / k, p[2] / k, (p[3] + r) / k};
}

Mat3 Translation(Point t) { return {1, 0, t.x, 0, 1, t.y, 0, 0, 1}; }

Point Apply(const Mat3& h, Point p) {
    const double w = h[6] * p.x + h[7] * p.y + h[8];
    return {(h[0] * p.x + h[1] * p.y + h[2]) / w, (h[3] * p.x + h[4] * p.y + h[5]) / w};
}

Mat3 KMatrix(const Intrinsics& k) { return {k.fx_pixels, 0, k.cx_pixels, 0, k.fy_pixels, k.cy_pixels, 0, 0, 1}; }

// Document mm to the camera's own grid cells by the current calibration: grid^-1 * K^-1 * F.
Mat3 CurrentDocumentToLattice(const CameraInput& c) {
    return Multiply(Invert(c.lattice_to_plane), Multiply(Invert(KMatrix(c.intrinsics)), c.current_document_to_image));
}

double Median(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    const std::size_t n = v.size();
    return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}

// Rot(turns) as a 2x2: turns 0..3 of 90 degrees.
Mat2 Turn(int turns) {
    static constexpr int cs[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
    const int t = ((turns % 4) + 4) % 4;
    const double c = cs[t][0], s = cs[t][1];
    return {c, -s, s, c};
}
Point Apply2(const Mat2& m, Point p) { return {m[0] * p.x + m[1] * p.y, m[2] * p.x + m[3] * p.y}; }

NumberCandidate Evaluate(const std::vector<Point>& a, const std::vector<Point>& b, int turns, const int* forced_shift) {
    const Mat2 r = Turn(turns);
    std::vector<double> dx(a.size()), dy(a.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        const Point rb = Apply2(r, b[i]);
        dx[i] = a[i].x - rb.x;
        dy[i] = a[i].y - rb.y;
    }
    NumberCandidate out;
    out.choice.turns = turns;
    // numpy's round: halves to even, which std::nearbyint gives under the default rounding mode.
    out.choice.shift_x = forced_shift ? forced_shift[0] : static_cast<int>(std::nearbyint(Median(dx)));
    out.choice.shift_y = forced_shift ? forced_shift[1] : static_cast<int>(std::nearbyint(Median(dy)));
    std::vector<double> ex(a.size()), ey(a.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        ex[i] = dx[i] - out.choice.shift_x;
        ey[i] = dy[i] - out.choice.shift_y;
    }
    out.fraction = {Median(ex), Median(ey)};
    double spread = 0;
    for (std::size_t i = 0; i < a.size(); ++i) spread = std::max({spread, std::abs(ex[i] - out.fraction.x), std::abs(ey[i] - out.fraction.y)});
    out.spread_cells = spread;
    return out;
}

Shape ShapeFromMetric(const Mat2& g) {
    const double d = Det2(g);
    if (!(d > 0) || !std::isfinite(d)) throw std::invalid_argument("recalibration mat: the metric of the grid columns is degenerate");
    const double k = 1 / std::sqrt(d);
    Shape s;
    s.metric = {g[0] * k, g[1] * k, g[2] * k, g[3] * k};
    // The second column's length over the first's, and the right angle less the angle between them (the same words as the grid measurement's).
    s.aspect = std::sqrt(s.metric[3] / s.metric[0]);
    const double cosine = s.metric[1] / std::sqrt(s.metric[0] * s.metric[3]);
    s.skew_deg = 90.0 - std::acos(std::clamp(cosine, -1.0, 1.0)) / kDegrees;
    // The principal stretches: the eigenvalues of the metric (det 1, so l1 * l2 = 1); their ratio of the stretches (the square roots) is l1.
    const double root = std::hypot((s.metric[0] - s.metric[3]) / 2, s.metric[1]);
    s.stretch_ratio = (s.metric[0] + s.metric[3]) / 2 + root;
    return s;
}

// A similarity z -> alpha z + beta that takes the points z to the points t, by complex least squares; empty when the points do not decide one.
struct Similarity {
    Complex alpha, beta;
};
std::optional<Similarity> FitSimilarity(const std::vector<Complex>& z, const std::vector<Complex>& t) {
    if (z.empty() || z.size() != t.size()) return std::nullopt;
    Complex zm = 0, tm = 0;
    for (std::size_t i = 0; i < z.size(); ++i) {
        zm += z[i];
        tm += t[i];
    }
    zm /= static_cast<double>(z.size());
    tm /= static_cast<double>(z.size());
    Complex num = 0;
    double den = 0;
    for (std::size_t i = 0; i < z.size(); ++i) {
        num += std::conj(z[i] - zm) * (t[i] - tm);
        den += std::norm(z[i] - zm);
    }
    if (!(den > 0) || !std::isfinite(den)) return std::nullopt;
    const Complex alpha = num / den, beta = tm - alpha * zm;
    if (!(std::abs(alpha) > 0) || !std::isfinite(std::abs(alpha))) return std::nullopt;
    return Similarity{alpha, beta};
}

// Whether the second best numbering is clearly worse than the best one (false for a number that is not a number).
bool SecondIsClear(double best_spread, double second_spread) {
    return second_spread >= kAlignmentLines.second_ratio * best_spread && second_spread >= kAlignmentLines.second_floor_cells;
}

// The 3x2 block as two columns; its Gram matrix.
Mat2 Gram(const Mat3& h) {
    const double c0[3] = {h[0], h[3], h[6]}, c1[3] = {h[1], h[4], h[7]};
    const double a = c0[0] * c0[0] + c0[1] * c0[1] + c0[2] * c0[2];
    const double b = c0[0] * c1[0] + c0[1] * c1[1] + c0[2] * c1[2];
    const double d = c1[0] * c1[0] + c1[1] * c1[1] + c1[2] * c1[2];
    return {a, b, b, d};
}

using Vec3 = std::array<double, 3>;
Vec3 Cross(const Vec3& a, const Vec3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double Dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
double Norm(const Vec3& a) { return std::sqrt(Dot(a, a)); }

// The unit normal of the plane that the columns 0 and 1 span, pointing toward the camera's positive z.
Vec3 PlaneNormal(const Mat3& h) {
    Vec3 n = Cross({h[0], h[3], h[6]}, {h[1], h[4], h[7]});
    const double len = Norm(n);
    if (!(len > 0) || !std::isfinite(len)) throw std::invalid_argument("recalibration mat: the plane's columns are parallel");
    for (auto& v : n) v /= len;
    if (n[2] < 0)
        for (auto& v : n) v = -v;
    return n;
}
double AngleDeg(const Vec3& a, const Vec3& b) { return std::atan2(Norm(Cross(a, b)), Dot(a, b)) / kDegrees; }

// What the grid reading and the current calibration alone decide about a camera (the plane of the new matrix has the same normal as the grid's:
// the shape step only mixes the two columns).
void FillNumbersOfReading(const CameraInput& camera, CameraNumbers& n) {
    const Mat3 k_inverse = Invert(KMatrix(camera.intrinsics));
    const Vec3 normal_mat = PlaneNormal(camera.lattice_to_plane), normal_current = PlaneNormal(Multiply(k_inverse, camera.current_document_to_image));
    const Vec3 axis{0, 0, 1};
    n.tilt_deg = AngleDeg(normal_mat, axis);
    n.lean_image_deg = {normal_mat[0] / normal_mat[2] / kDegrees, normal_mat[1] / normal_mat[2] / kDegrees};
    n.current_tilt_deg = AngleDeg(normal_current, axis);
    n.remainder_deg = AngleDeg(normal_current, normal_mat);
}

// Where the lens leans over the plane's own coordinates (the first two columns' parameters): the least-squares parameters of the optical
// axis's in-plane part. The matrix has to put the plane in front of the camera at the point `at` (the caller flips its sign otherwise).
Point LeanInPlaneCoordinates(const Mat3& h) {
    const Mat2 g = Gram(h);
    const double zx = h[6], zy = h[7];   // the columns' z components: X^T z
    const Mat2 gi = Inv2(g);
    return {gi[0] * zx + gi[1] * zy, gi[2] * zx + gi[3] * zy};
}

// A matrix that maps the drawing to the normalised plane, made to have a positive depth at `at`.
Mat3 FrontFacing(Mat3 m, Point at) {
    const double w = m[6] * at.x + m[7] * at.y + m[8];
    if (w < 0)
        for (auto& v : m) v = -v;
    return m;
}

struct Lean {
    double tilt_deg{};
    double direction_deg{};
    Point vector_deg{};
};
Lean LeanOfDrawingMatrix(const Mat3& document_to_plane, Point at) {
    Lean out;
    const Mat3 m = FrontFacing(document_to_plane, at);
    out.tilt_deg = AngleDeg(PlaneNormal(m), {0, 0, 1});
    const Point c = LeanInPlaneCoordinates(m);
    const double len = std::hypot(c.x, c.y);
    if (len > 1e-12 && out.tilt_deg > 0) {
        out.direction_deg = std::atan2(c.y, c.x) / kDegrees;
        out.vector_deg = {out.tilt_deg * c.x / len, out.tilt_deg * c.y / len};
    }
    return out;
}

Point Minus(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }

void Fail(std::vector<Finding>& findings, Refusal refusal, int camera = -1) {
    for (const auto& f : findings)
        if (f.refusal == refusal && f.camera == camera) return;
    findings.push_back({refusal, camera});
}
}  // namespace

std::string_view RefusalCode(Refusal refusal) {
    switch (refusal) {
        case Refusal::invalid_input: return "mat-invalid-input";
        case Refusal::not_positively_oriented: return "mat-not-positively-oriented";
        case Refusal::alignment_spread_over_line: return "mat-alignment-spread-over-line";
        case Refusal::alignment_fraction_over_line: return "mat-alignment-fraction-over-line";
        case Refusal::alignment_second_close: return "mat-alignment-second-close";
        case Refusal::shape_degenerate: return "mat-shape-degenerate";
        case Refusal::frame_degenerate: return "mat-frame-degenerate";
        case Refusal::tilt_exceeded: return "mat-tilt-exceeded";
        case Refusal::tilt_boundary: return "mat-tilt-boundary";
        case Refusal::bottom_cut_exceeded: return "mat-bottom-cut-exceeded";
        case Refusal::right_edge_unmeasurable: return "mat-right-edge-unmeasurable";
        case Refusal::right_edge_exceeded: return "mat-right-edge-exceeded";
        case Refusal::right_edge_too_few_nodes: return "mat-right-edge-too-few-nodes";
        case Refusal::turn_undecided: return "mat-turn-undecided";
        case Refusal::turn_differs: return "mat-turn-differs";
        case Refusal::paper_shift_over_line: return "mat-paper-shift-over-line";
        case Refusal::paper_shift_doubtful: return "mat-paper-shift-doubtful";
        case Refusal::paper_shift_not_measured: return "mat-paper-shift-not-measured";
    }
    return "mat-invalid-input";
}

Mat3 Multiply(const Mat3& a, const Mat3& b) {
    Mat3 r{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) r[static_cast<std::size_t>(i * 3 + j)] = a[static_cast<std::size_t>(i * 3)] * b[static_cast<std::size_t>(j)] + a[static_cast<std::size_t>(i * 3 + 1)] * b[static_cast<std::size_t>(3 + j)] + a[static_cast<std::size_t>(i * 3 + 2)] * b[static_cast<std::size_t>(6 + j)];
    return r;
}

Mat3 Invert(const Mat3& m) {
    if (!Finite(m)) throw std::invalid_argument("recalibration mat: a matrix is not finite");
    const double c00 = m[4] * m[8] - m[5] * m[7], c01 = m[5] * m[6] - m[3] * m[8], c02 = m[3] * m[7] - m[4] * m[6];
    const double det = m[0] * c00 + m[1] * c01 + m[2] * c02;
    // Hadamard's bound: |det| is at most the product of the row lengths; far below it the rows are nearly dependent.
    const double rows = std::hypot(m[0], m[1], m[2]) * std::hypot(m[3], m[4], m[5]) * std::hypot(m[6], m[7], m[8]);
    if (!(std::abs(det) > 1e-12 * rows) || !std::isfinite(det)) throw std::invalid_argument("recalibration mat: a matrix is not invertible");
    return {c00 / det, (m[2] * m[7] - m[1] * m[8]) / det, (m[1] * m[5] - m[2] * m[4]) / det,
            c01 / det, (m[0] * m[8] - m[2] * m[6]) / det, (m[2] * m[3] - m[0] * m[5]) / det,
            c02 / det, (m[1] * m[6] - m[0] * m[7]) / det, (m[0] * m[4] - m[1] * m[3]) / det};
}

bool PositivelyOriented(const Mat3& h) {
    if (!(h[8] > 0)) return false;
    return h[0] * h[4] - h[3] * h[1] > 0;
}

Point CurrentLatticeOf(const CameraInput& camera, Point document_mm) { return Apply(CurrentDocumentToLattice(camera), document_mm); }

Mat3 CommonToTarget(const NumberChoice& choice) {
    const Mat2 r = Turn(choice.turns);
    const Mat2 rt = {r[0], r[2], r[1], r[3]};
    const Point t = Apply2(rt, {static_cast<double>(choice.shift_x), static_cast<double>(choice.shift_y)});
    return {rt[0], rt[1], -t.x, rt[2], rt[3], -t.y, 0, 0, 1};
}

NumberingResult NumberFromCurrent(const Inputs& inputs) {
    NumberingResult out;
    const auto& band = inputs.numbering_band;
    if (band.size() < 4) {
        Fail(out.findings, Refusal::invalid_input);
        return out;
    }
    std::vector<Point> a, b;
    try {
        const Mat3 m0 = CurrentDocumentToLattice(inputs.camera[0]), m1 = CurrentDocumentToLattice(inputs.camera[1]);
        for (const Point p : band) {
            a.push_back(Apply(m0, p));
            b.push_back(Apply(m1, p));
        }
    } catch (const std::invalid_argument&) {
        Fail(out.findings, Refusal::invalid_input);
        return out;
    }
    for (std::size_t i = 0; i < a.size(); ++i)
        if (!std::isfinite(a[i].x) || !std::isfinite(a[i].y) || !std::isfinite(b[i].x) || !std::isfinite(b[i].y)) {
            Fail(out.findings, Refusal::invalid_input);
            return out;
        }
    std::array<NumberCandidate, 4> found;
    for (int k = 0; k < 4; ++k) found[static_cast<std::size_t>(k)] = Evaluate(a, b, k, nullptr);
    std::stable_sort(found.begin(), found.end(), [](const NumberCandidate& x, const NumberCandidate& y) { return x.spread_cells < y.spread_cells; });
    const auto& best = found[0];
    const auto& second = found[1];
    out.current_turn_decided = SecondIsClear(best.spread_cells, second.spread_cells);
    if (inputs.choice) {
        if (inputs.choice->turns < 0 || inputs.choice->turns > 3) {
            Fail(out.findings, Refusal::invalid_input);
            return out;
        }
        // A given numbering is not judged: the turn and the integer come from elsewhere. What the search measured of it (spread, fraction, the
        // others) stays in the result.
        out.forced = true;
        out.forced_turn_differs_from_current = inputs.choice->turns != best.choice.turns;
        const int shift[2] = {inputs.choice->shift_x, inputs.choice->shift_y};
        const NumberCandidate given = Evaluate(a, b, inputs.choice->turns, shift);
        out.candidates = found;
        out.candidates[0] = given;
        out.decided = true;
        return out;
    }
    out.candidates = found;
    if (const auto refusal = JudgeNumbering(best.spread_cells, second.spread_cells, best.fraction)) Fail(out.findings, *refusal);
    else out.decided = true;
    return out;
}

std::optional<Refusal> JudgeNumbering(double best_spread_cells, double second_spread_cells, Point best_fraction) {
    if (!(best_spread_cells <= kAlignmentLines.fraction_cells)) return Refusal::alignment_spread_over_line;
    // The integer is taken from the median of the differences, so what is left of the median is how far the integer is from being clear:
    // the larger component (the spread above is measured the same way, over both axes).
    if (!(std::max(std::abs(best_fraction.x), std::abs(best_fraction.y)) <= kAlignmentLines.fraction_cells)) return Refusal::alignment_fraction_over_line;
    if (!SecondIsClear(best_spread_cells, second_spread_cells)) return Refusal::alignment_second_close;
    return std::nullopt;
}

std::optional<Refusal> JudgePaperTurn(const NumberingResult& numbering) {
    if (!numbering.current_turn_decided) return Refusal::turn_undecided;
    if (numbering.forced && numbering.forced_turn_differs_from_current) return Refusal::turn_differs;
    return std::nullopt;
}

std::optional<Refusal> JudgePaperShift(double tx_mm, double ty_mm, double cell_mm) {
    if (!std::isfinite(tx_mm) || !std::isfinite(ty_mm) || !std::isfinite(cell_mm) || !(cell_mm > 0)) return Refusal::paper_shift_over_line;
    if (!(std::hypot(tx_mm, ty_mm) <= kAlignmentLines.fraction_cells * cell_mm)) return Refusal::paper_shift_over_line;
    return std::nullopt;
}

Shape ShapeOf(const Mat3& grid_to_plane) { return ShapeFromMetric(Gram(grid_to_plane)); }

Mat2 SharedRoot(const Mat2& metric_a, const Mat2& metric_b) {
    const Mat2 mean = {(metric_a[0] + metric_b[0]) / 2, (metric_a[1] + metric_b[1]) / 2, (metric_a[2] + metric_b[2]) / 2, (metric_a[3] + metric_b[3]) / 2};
    Mat2 s = Sqrt2(mean);
    const double k = 1 / std::sqrt(Det2(s));
    for (auto& v : s) v *= k;
    return s;
}

Mat3 ApplyShape(const Mat3& grid_to_plane, Point fixed, const Mat2& shared_root) {
    if (!Finite(grid_to_plane) || !Finite(shared_root) || !std::isfinite(fixed.x) || !std::isfinite(fixed.y)) throw std::invalid_argument("recalibration mat: the shape step's input is not finite");
    const Mat3 t = Translation(fixed);
    const Mat3 h0 = Multiply(grid_to_plane, t);
    const Mat2 root_inverse = Inv2(shared_root);
    // Y = X S^-1, X the 3x2 block of h0.
    std::array<std::array<double, 2>, 3> y{};
    for (std::size_t r = 0; r < 3; ++r) {
        const double x0 = h0[r * 3], x1 = h0[r * 3 + 1];
        y[r] = {x0 * root_inverse[0] + x1 * root_inverse[2], x0 * root_inverse[1] + x1 * root_inverse[3]};
    }
    Mat2 p{};
    for (std::size_t r = 0; r < 3; ++r) {
        p[0] += y[r][0] * y[r][0];
        p[1] += y[r][0] * y[r][1];
        p[3] += y[r][1] * y[r][1];
    }
    p[2] = p[1];
    const Mat2 root_p = Sqrt2(p);
    const double s = (root_p[0] + root_p[3]) / 2;   // the mean of the two singular values of Y
    const Mat2 polar = Mul2(Inv2(root_p), shared_root);   // (Y^T Y)^(-1/2) S
    Mat3 h1 = h0;
    for (std::size_t r = 0; r < 3; ++r) {
        h1[r * 3] = s * (y[r][0] * polar[0] + y[r][1] * polar[2]);
        h1[r * 3 + 1] = s * (y[r][0] * polar[1] + y[r][1] * polar[3]);
    }
    return Multiply(h1, Invert(t));
}

std::optional<double> StretchDirectionDeg(const Mat2& metric, const Mat3& document_to_lattice) {
    const double a = metric[0], b = metric[1], d = metric[3];
    const double root = std::hypot((a - d) / 2, b);
    const double larger = (a + d) / 2 + root;
    if (!std::isfinite(larger) || !(2 * root > 1e-12 * larger)) return std::nullopt;
    // The eigenvector of the larger eigenvalue, in the grid; the drawing's direction is the grid's divided by the frame's complex scale.
    const double psi = 0.5 * std::atan2(2 * b, a - d);
    const Complex alpha(document_to_lattice[0], document_to_lattice[3]);
    if (!(std::abs(alpha) > 0)) return std::nullopt;
    double degrees = std::arg(Complex(std::cos(psi), std::sin(psi)) / alpha) / kDegrees;
    degrees = std::fmod(degrees, 180.0);
    if (degrees < 0) degrees += 180.0;
    if (degrees >= 180.0) degrees = 0;
    return degrees;
}

int TurnsToDrawing(double frame_angle_deg) {
    const long long k = std::llround(frame_angle_deg / 90.0);
    return static_cast<int>(((k % 4) + 4) % 4);
}

std::optional<Frame> FrameNearCurrent(const Inputs& inputs, const std::array<Mat3, 2>& shaped) {
    // The shaped matrix of camera 1 is already in the common grid, so the numbering is not needed here.
    if (inputs.frame_samples.size() < 3) return std::nullopt;
    std::array<Mat3, 2> to_lattice;
    try {
        for (std::size_t c = 0; c < 2; ++c)
            to_lattice[c] = Multiply(Invert(shaped[c]), Multiply(Invert(KMatrix(inputs.camera[c].intrinsics)), inputs.camera[c].current_document_to_image));
    } catch (const std::invalid_argument&) {
        return std::nullopt;
    }
    std::array<std::vector<Complex>, 2> z, t;
    for (const auto& s : inputs.frame_samples) {
        if (s.camera < 0 || s.camera > 1) return std::nullopt;
        const Point l = Apply(to_lattice[static_cast<std::size_t>(s.camera)], {s.x_mm, s.y_mm});
        if (!std::isfinite(l.x) || !std::isfinite(l.y)) return std::nullopt;
        z[static_cast<std::size_t>(s.camera)].emplace_back(s.x_mm, s.y_mm);
        t[static_cast<std::size_t>(s.camera)].emplace_back(l.x, l.y);
    }
    // Camera 0 decides the frame, so the drawing keeps camera 0's place; camera 1 has to have something to be compared with.
    if (z[0].size() < 3 || z[1].empty()) return std::nullopt;
    const auto fit = FitSimilarity(z[0], t[0]);
    if (!fit) return std::nullopt;
    const Complex alpha = fit->alpha, beta = fit->beta;
    Frame f;
    f.cell_mm = 1 / std::abs(alpha);
    f.angle_deg = std::arg(alpha) / kDegrees;
    f.translation_cells = {beta.real(), beta.imag()};
    f.document_to_lattice = {alpha.real(), -alpha.imag(), beta.real(), alpha.imag(), alpha.real(), beta.imag(), 0, 0, 1};
    f.turns_to_drawing = TurnsToDrawing(f.angle_deg);
    for (std::size_t c = 0; c < 2; ++c) {
        double sum = 0;
        for (std::size_t i = 0; i < z[c].size(); ++i) {
            const double r = std::abs(t[c][i] - (alpha * z[c][i] + beta));
            sum += r * r;
            f.residual_max_mm[c] = std::max(f.residual_max_mm[c], r * f.cell_mm);
        }
        f.samples[c] = static_cast<unsigned>(z[c].size());
        f.residual_rms_mm[c] = std::sqrt(sum / static_cast<double>(z[c].size())) * f.cell_mm;
    }
    f.fit_samples = f.samples[0];
    if (z[1].size() >= 3)
        if (const auto own = FitSimilarity(z[1], t[1])) f.camera_one_cell_mm = 1 / std::abs(own->alpha);
    if (inputs.nominal_cell_mm > 0) f.cell_ratio_to_nominal = f.cell_mm / inputs.nominal_cell_mm;
    return f;
}

Result Build(const Inputs& inputs) {
    Result r;
    const auto& cams = inputs.camera;
    // The inputs: finite, invertible, and the grids in front of the cameras and not mirrored.
    try {
        for (std::size_t c = 0; c < 2; ++c) {
            const auto& k = cams[c].intrinsics;
            if (!Finite(cams[c].lattice_to_plane) || !Finite(cams[c].current_document_to_image) || !(k.fx_pixels > 0) || !(k.fy_pixels > 0) || !std::isfinite(k.cx_pixels) || !std::isfinite(k.cy_pixels)
                || !std::isfinite(cams[c].method_spread_deg) || cams[c].method_spread_deg < 0)
                throw std::invalid_argument("input");
            (void)Invert(cams[c].lattice_to_plane);
            (void)Invert(cams[c].current_document_to_image);
        }
    } catch (const std::invalid_argument&) {
        Fail(r.findings, Refusal::invalid_input);
        return r;
    }
    for (std::size_t c = 0; c < 2; ++c)
        if (!PositivelyOriented(cams[c].lattice_to_plane)) Fail(r.findings, Refusal::not_positively_oriented, static_cast<int>(c));
    if (!r.findings.empty()) return r;
    if (inputs.numbering_band.size() < 4) {
        Fail(r.findings, Refusal::invalid_input);
        return r;
    }

    // 0. what the grid reading and the current calibration alone decide, and the tilt line: they do not wait for the numbering, so a camera that
    // is tilted too far is reported as that, together with whatever else refuses.
    for (std::size_t c = 0; c < 2; ++c) {
        try {
            FillNumbersOfReading(cams[c], r.camera[c]);
            r.reading_filled[c] = true;
        } catch (const std::invalid_argument&) {
            Fail(r.findings, Refusal::invalid_input, static_cast<int>(c));
            return r;
        }
    }
    for (std::size_t c = 0; c < 2; ++c) {
        // A line that does not refuse still needs a tilt that is a number: one that is not finite compares as "boundary" and would pass as a warning.
        if (!inputs.tilt_line_refuses && !std::isfinite(r.camera[c].tilt_deg)) {
            Fail(r.findings, Refusal::invalid_input, static_cast<int>(c));
            continue;
        }
        auto& listed = inputs.tilt_line_refuses ? r.findings : r.over_line;
        const LineState state = CompareTilt(r.camera[c].tilt_deg, cams[c].method_spread_deg);
        if (state == LineState::exceeded) Fail(listed, Refusal::tilt_exceeded, static_cast<int>(c));
        else if (state == LineState::boundary) Fail(listed, Refusal::tilt_boundary, static_cast<int>(c));
    }

    // 1. the numbering
    r.numbering = NumberFromCurrent(inputs);
    r.findings.insert(r.findings.end(), r.numbering.findings.begin(), r.numbering.findings.end());
    if (!r.numbering.decided) return r;
    const NumberChoice choice = r.numbering.candidates[0].choice;

    std::array<Mat3, 2> common{}, shaped{};
    std::array<Shape, 2> own;
    // 2 and 3. the shared shape and the shape step
    try {
        common = {cams[0].lattice_to_plane, Multiply(cams[1].lattice_to_plane, CommonToTarget(choice))};
        own = {ShapeOf(common[0]), ShapeOf(common[1])};
        r.shared_root = SharedRoot(own[0].metric, own[1].metric);
        r.shared_shape = ShapeFromMetric(Mul2(r.shared_root, r.shared_root));
        for (std::size_t c = 0; c < 2; ++c) {
            r.camera[c].evidence_shape = ShapeOf(cams[c].lattice_to_plane);
            r.camera[c].evidence_turns_to_common = c == 0 ? 0 : choice.turns;
        }

        // The fixed point: the centroid of the band in the common grid, as camera 0 predicts it (camera 0's numbering is the common one, and
        // camera 1's mistake, if it has one, does not enter).
        {
            const Mat3 m0 = CurrentDocumentToLattice(cams[0]);
            double sx = 0, sy = 0;
            for (const Point p : inputs.numbering_band) {
                const Point a = Apply(m0, p);
                sx += a.x;
                sy += a.y;
            }
            const double n = static_cast<double>(inputs.numbering_band.size());
            r.fixed_point_cells = {sx / n, sy / n};
        }
        for (std::size_t c = 0; c < 2; ++c) {
            shaped[c] = ApplyShape(common[c], r.fixed_point_cells, r.shared_root);
            if (PositivelyOriented(shaped[c]) != PositivelyOriented(common[c])) {
                Fail(r.findings, Refusal::shape_degenerate, static_cast<int>(c));
                return r;
            }
        }
    } catch (const std::invalid_argument&) {
        Fail(r.findings, Refusal::shape_degenerate);
        return r;
    }

    // 4. the frame
    {
        unsigned samples_of_camera_0 = 0, samples_of_camera_1 = 0;
        for (const auto& s : inputs.frame_samples) {
            if (s.camera == 0) ++samples_of_camera_0;
            else if (s.camera == 1) ++samples_of_camera_1;
        }
        if (samples_of_camera_0 < 3) {
            Fail(r.findings, Refusal::frame_degenerate);
            return r;
        }
        // Without a sample of camera 1 the move of camera 1 from the current calibration cannot be given, and it is shown on the screen.
        if (samples_of_camera_1 == 0) {
            Fail(r.findings, Refusal::frame_degenerate, 1);
            return r;
        }
    }
    const auto frame = FrameNearCurrent(inputs, shaped);
    if (!frame) {
        Fail(r.findings, Refusal::frame_degenerate);
        return r;
    }
    r.frame = *frame;
    r.shared_shape.stretch_direction_deg = StretchDirectionDeg(r.shared_shape.metric, r.frame.document_to_lattice);
    for (std::size_t c = 0; c < 2; ++c) {
        own[c].stretch_direction_deg = StretchDirectionDeg(own[c].metric, r.frame.document_to_lattice);
        r.camera[c].own_shape = own[c];
    }

    // 5. the matrices and the rest of the numbers of each camera
    std::size_t at = 0;
    try {
        Point centroid{0, 0};
        for (const Point p : inputs.numbering_band) {
            centroid.x += p.x / static_cast<double>(inputs.numbering_band.size());
            centroid.y += p.y / static_cast<double>(inputs.numbering_band.size());
        }
        Matrices m;
        for (at = 0; at < 2; ++at) {
            const std::size_t c = at;
            m.free_grid_to_plane[c] = common[c];
            m.shaped_grid_to_plane[c] = shaped[c];
            Mat3 h = Multiply(KMatrix(cams[c].intrinsics), Multiply(shaped[c], r.frame.document_to_lattice));
            if (!(std::abs(h[8]) > 0)) {
                Fail(r.findings, Refusal::frame_degenerate, static_cast<int>(c));
                return r;
            }
            for (auto& v : h) v /= h[8];
            m.document_to_image[c] = h;

            auto& n = r.camera[c];
            const Mat3 k_inverse = Invert(KMatrix(cams[c].intrinsics));
            const Mat3 current_plane = Multiply(k_inverse, cams[c].current_document_to_image);
            const Mat3 new_plane = Multiply(k_inverse, h);
            const Vec3 normal_mat = PlaneNormal(shaped[c]), normal_new = PlaneNormal(new_plane);
            const Lean lean_mat = LeanOfDrawingMatrix(new_plane, centroid), lean_current = LeanOfDrawingMatrix(current_plane, centroid);
            n.lean_direction_drawing_deg = lean_mat.direction_deg;
            n.lean_drawing_deg = lean_mat.vector_deg;
            n.current_lean_drawing_deg = lean_current.vector_deg;
            n.remainder_lean_drawing_deg = Minus(lean_mat.vector_deg, lean_current.vector_deg);
            n.remainder_after_deg = AngleDeg(normal_new, normal_mat);

            const Mat3 current_inverse = Invert(cams[c].current_document_to_image), new_inverse = Invert(h);
            const double w = static_cast<double>(cams[c].image_width) - 1, hh = static_cast<double>(cams[c].image_height) - 1;
            const std::array<Point, 4> corners{Point{0, 0}, Point{w, 0}, Point{w, hh}, Point{0, hh}};
            for (std::size_t i = 0; i < 4; ++i) {
                const Point before = Apply(current_inverse, corners[i]), after = Apply(new_inverse, corners[i]);
                n.corners.vector_mm[i] = Minus(after, before);
                n.corners.length_mm[i] = std::hypot(n.corners.vector_mm[i].x, n.corners.vector_mm[i].y);
                n.corners.max_mm = std::max(n.corners.max_mm, n.corners.length_mm[i]);
            }
        }
        if (r.findings.empty()) {
            r.ok = true;
            r.matrices = m;
        }
    } catch (const std::invalid_argument&) {
        // Past the shape step nothing is the shape's: the matrix of one camera could not be turned into numbers.
        Fail(r.findings, Refusal::invalid_input, static_cast<int>(at));
        r.ok = false;
        r.matrices.reset();
    }
    return r;
}

LineState CompareTilt(double tilt_deg, double uncertainty_deg) {
    const double line_deg = kRecalibrationStopLines.tilt_deg;
    if (tilt_deg + uncertainty_deg <= line_deg) return LineState::inside;
    if (tilt_deg - uncertainty_deg > line_deg) return LineState::exceeded;
    return LineState::boundary;
}

LineState CompareValue(double value, double line) { return value <= line ? LineState::inside : LineState::exceeded; }

std::optional<Refusal> JudgeBottomCut(double cut_mm) {
    if (!std::isfinite(cut_mm) || CompareValue(cut_mm, kRecalibrationStopLines.bottom_cut_mm) == LineState::exceeded) return Refusal::bottom_cut_exceeded;
    return std::nullopt;
}

namespace {
// The square grid that the reference nodes make: z = i + j sqrt(-1) to the drawing (x, y) as a similarity, and how far the nodes are from it.
struct SquareGridFit {
    Complex alpha, beta;
    double max_mm{}, rms_mm{};
};
std::optional<SquareGridFit> FitSquareGrid(const std::vector<GridNode>& reference) {
    Complex zm = 0, tm = 0;
    for (const auto& n : reference) {
        zm += Complex(n.i, n.j);
        tm += Complex(n.x_mm, n.y_mm);
    }
    zm /= static_cast<double>(reference.size());
    tm /= static_cast<double>(reference.size());
    Complex num = 0;
    double den = 0;
    for (const auto& n : reference) {
        const Complex dz = Complex(n.i, n.j) - zm;
        num += std::conj(dz) * (Complex(n.x_mm, n.y_mm) - tm);
        den += std::norm(dz);
    }
    if (!(den > 0)) return std::nullopt;
    SquareGridFit fit;
    fit.alpha = num / den;
    fit.beta = tm - fit.alpha * zm;
    double sum = 0;
    for (const auto& n : reference) {
        const double e = std::abs(Complex(n.x_mm, n.y_mm) - (fit.alpha * Complex(n.i, n.j) + fit.beta));
        fit.max_mm = std::max(fit.max_mm, e);
        sum += e * e;
    }
    fit.rms_mm = std::sqrt(sum / static_cast<double>(reference.size()));
    return fit;
}
}  // namespace

RightEdgeResult MeasureRightEdge(const std::vector<GridNode>& reference, const std::vector<GridNode>& edge) {
    RightEdgeResult out;
    std::set<int> is, js, rows;
    for (const auto& n : reference) {
        is.insert(n.i);
        js.insert(n.j);
    }
    for (const auto& n : edge) rows.insert(n.j);
    const bool finite = std::all_of(reference.begin(), reference.end(), [](const GridNode& n) { return std::isfinite(n.x_mm) && std::isfinite(n.y_mm); })
        && std::all_of(edge.begin(), edge.end(), [](const GridNode& n) { return std::isfinite(n.x_mm) && std::isfinite(n.y_mm); });
    if (!finite || reference.size() < 4 || is.size() < 2 || js.size() < 2 || rows.size() < 2) {
        Fail(out.findings, finite ? Refusal::right_edge_too_few_nodes : Refusal::invalid_input);
        return out;
    }
    const auto fit = FitSquareGrid(reference);
    if (!fit) {
        Fail(out.findings, Refusal::right_edge_too_few_nodes);
        return out;
    }
    const Complex alpha = fit->alpha, beta = fit->beta;
    out.cell_mm = std::abs(alpha);
    out.reference_fit_max_mm = fit->max_mm;
    out.reference_fit_rms_mm = fit->rms_mm;
    std::vector<double> row_difference;
    for (const int j : rows) {
        double total = 0;
        unsigned count = 0;
        for (const auto& n : edge)
            if (n.j == j) {
                total += n.x_mm - (alpha * Complex(n.i, n.j) + beta).real();
                ++count;
            }
        row_difference.push_back(total / static_cast<double>(count));
    }
    out.rows = static_cast<unsigned>(row_difference.size());
    const auto [low, high] = std::minmax_element(row_difference.begin(), row_difference.end());
    out.row_spread_mm = *high - *low;
    for (double d : row_difference) out.value_mm = std::max(out.value_mm, std::abs(d));
    out.error_mm = std::max(out.row_spread_mm, out.reference_fit_max_mm);
    if (CompareValue(out.error_mm, kRecalibrationStopLines.right_edge_error_mm) == LineState::exceeded) {
        Fail(out.findings, Refusal::right_edge_unmeasurable);
        return out;
    }
    out.measured = true;
    if (CompareValue(out.value_mm, kRecalibrationStopLines.right_edge_mm) == LineState::exceeded) Fail(out.findings, Refusal::right_edge_exceeded);
    return out;
}

RightEdgeResult RightEdgeOnCandidate(const RightEdgeInputs& in) {
    RightEdgeResult out;
    if (in.choice.turns < 0 || in.choice.turns > 3 || in.turns_to_drawing < 0 || in.turns_to_drawing > 3 || !std::isfinite(in.right_mm) || !std::isfinite(in.top_mm)
        || !std::isfinite(in.bottom_mm)) {
        Fail(out.findings, Refusal::invalid_input);
        return out;
    }
    // The grid's rows run along the drawing's x after a turn by -turns_to_drawing quarter turns (Frame::turns_to_drawing is the angle's rounding).
    const Mat2 to_rows = Turn(4 - in.turns_to_drawing);
    const Mat2 to_common = Turn(in.choice.turns);
    std::array<std::vector<GridNode>, 2> placed;
    try {
        for (std::size_t c = 0; c < 2; ++c) {
            const Mat3 inverse = Invert(in.document_to_image[c]);
            const Intrinsics& k = in.intrinsics[c];
            for (const auto& node : in.nodes[c]) {
                const Point pixel{k.fx_pixels * node.normalised.x + k.cx_pixels, k.fy_pixels * node.normalised.y + k.cy_pixels};
                const Point document = Apply(inverse, pixel);
                Point common{static_cast<double>(node.i), static_cast<double>(node.j)};
                if (c == 1) {
                    common = Apply2(to_common, common);
                    common.x += in.choice.shift_x;
                    common.y += in.choice.shift_y;
                }
                const Point rotated = Apply2(to_rows, common);
                placed[c].push_back({static_cast<int>(std::lround(rotated.x)), static_cast<int>(std::lround(rotated.y)), document.x, document.y});
            }
        }
    } catch (const std::invalid_argument&) {
        Fail(out.findings, Refusal::invalid_input);
        return out;
    }
    const bool finite = std::all_of(placed[0].begin(), placed[0].end(), [](const GridNode& n) { return std::isfinite(n.x_mm) && std::isfinite(n.y_mm); })
        && std::all_of(placed[1].begin(), placed[1].end(), [](const GridNode& n) { return std::isfinite(n.x_mm) && std::isfinite(n.y_mm); });
    if (!finite) {
        Fail(out.findings, Refusal::invalid_input);
        return out;
    }
    std::set<int> is, js;
    for (const auto& n : placed[0]) {
        is.insert(n.i);
        js.insert(n.j);
    }
    if (placed[0].size() < 4 || is.size() < 2 || js.size() < 2) {
        Fail(out.findings, Refusal::right_edge_too_few_nodes);
        return out;
    }
    const auto fit = FitSquareGrid(placed[0]);
    if (!fit) {
        Fail(out.findings, Refusal::right_edge_too_few_nodes);
        return out;
    }
    // One node for each row of camera 1 that the right edge crosses: the furthest right inside the range, whose next node, as camera 1 draws the row
    // (this node and one step of the fitted grid along the row), is beyond the edge. Camera 1's own drawing decides it, so that a mismatch of a few mm at
    // the right edge does not change which rows are taken.
    std::map<int, const GridNode*> furthest;
    for (const auto& n : placed[1]) {
        if (!(n.x_mm <= in.right_mm) || !(n.y_mm >= in.top_mm) || !(n.y_mm <= in.bottom_mm)) continue;
        auto& slot = furthest[n.j];
        if (!slot || n.x_mm > slot->x_mm) slot = &n;
    }
    std::vector<GridNode> edge;
    for (const auto& [j, node] : furthest) {
        const double next_x = node->x_mm + fit->alpha.real();   // the step along a row: one index in the fitted grid
        if (next_x > in.right_mm) edge.push_back(*node);
    }
    return MeasureRightEdge(placed[0], edge);
}
}
