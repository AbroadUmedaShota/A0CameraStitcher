#include "a0/m2/experimental/recalibration_mat.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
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
    s.aspect = std::sqrt(s.metric[0] / s.metric[3]);
    const double cosine = s.metric[1] / std::sqrt(s.metric[0] * s.metric[3]);
    s.angle_deg = std::acos(std::clamp(cosine, -1.0, 1.0)) / kDegrees;
    return s;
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
        case Refusal::invalid_input: return "invalid-input";
        case Refusal::not_positively_oriented: return "not-positively-oriented";
        case Refusal::alignment_spread_over_line: return "alignment-spread-over-line";
        case Refusal::alignment_second_close: return "alignment-second-close";
        case Refusal::shape_degenerate: return "shape-degenerate";
        case Refusal::frame_degenerate: return "frame-degenerate";
        case Refusal::tilt_exceeded: return "tilt-exceeded";
        case Refusal::tilt_boundary: return "tilt-boundary";
        case Refusal::bottom_cut_exceeded: return "bottom-cut-exceeded";
        case Refusal::right_edge_unmeasurable: return "right-edge-unmeasurable";
        case Refusal::right_edge_exceeded: return "right-edge-exceeded";
        case Refusal::right_edge_too_few_nodes: return "right-edge-too-few-nodes";
    }
    return "invalid-input";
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
    if (inputs.choice) {
        if (inputs.choice->turns < 0 || inputs.choice->turns > 3) {
            Fail(out.findings, Refusal::invalid_input);
            return out;
        }
        out.forced = true;
        const int shift[2] = {inputs.choice->shift_x, inputs.choice->shift_y};
        const NumberCandidate given = Evaluate(a, b, inputs.choice->turns, shift);
        out.candidates = found;
        out.candidates[0] = given;
        out.decided = true;
        return out;
    }
    out.candidates = found;
    const auto& best = found[0];
    const auto& second = found[1];
    if (best.spread_cells > kAlignmentLines.fraction_cells) {
        Fail(out.findings, Refusal::alignment_spread_over_line);
    } else if (second.spread_cells < kAlignmentLines.second_ratio * best.spread_cells || second.spread_cells < kAlignmentLines.second_floor_cells) {
        Fail(out.findings, Refusal::alignment_second_close);
    } else {
        out.decided = true;
    }
    return out;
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
    std::vector<Complex> z, t;
    std::vector<int> who;
    for (const auto& s : inputs.frame_samples) {
        if (s.camera < 0 || s.camera > 1) return std::nullopt;
        const Point l = Apply(to_lattice[static_cast<std::size_t>(s.camera)], {s.x_mm, s.y_mm});
        if (!std::isfinite(l.x) || !std::isfinite(l.y)) return std::nullopt;
        z.emplace_back(s.x_mm, s.y_mm);
        t.emplace_back(l.x, l.y);
        who.push_back(s.camera);
    }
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
    Frame f;
    f.cell_mm = 1 / std::abs(alpha);
    f.angle_deg = std::arg(alpha) / kDegrees;
    f.translation_cells = {beta.real(), beta.imag()};
    f.document_to_lattice = {alpha.real(), -alpha.imag(), beta.real(), alpha.imag(), alpha.real(), beta.imag(), 0, 0, 1};
    double sum[2] = {0, 0};
    for (std::size_t i = 0; i < z.size(); ++i) {
        const double r = std::abs(t[i] - (alpha * z[i] + beta));
        const std::size_t c = static_cast<std::size_t>(who[i]);
        sum[c] += r * r;
        f.residual_max_mm[c] = std::max(f.residual_max_mm[c], r * f.cell_mm);
        ++f.samples[c];
    }
    for (std::size_t c = 0; c < 2; ++c) f.residual_rms_mm[c] = f.samples[c] ? std::sqrt(sum[c] / f.samples[c]) * f.cell_mm : 0;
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

    // 1. the numbering
    r.numbering = NumberFromCurrent(inputs);
    r.findings.insert(r.findings.end(), r.numbering.findings.begin(), r.numbering.findings.end());
    if (!r.numbering.decided) return r;
    const NumberChoice choice = r.numbering.candidates[0].choice;

    try {
        std::array<Mat3, 2> common{cams[0].lattice_to_plane, Multiply(cams[1].lattice_to_plane, CommonToTarget(choice))};

        // 2. the shared shape
        std::array<Shape, 2> own{ShapeOf(common[0]), ShapeOf(common[1])};
        r.shared_root = SharedRoot(own[0].metric, own[1].metric);
        r.shared_shape = ShapeFromMetric(Mul2(r.shared_root, r.shared_root));

        // The fixed point: the centroid of the band in the common grid, by both cameras.
        {
            const Mat3 m0 = CurrentDocumentToLattice(cams[0]), m1 = CurrentDocumentToLattice(cams[1]);
            const Mat2 rot = Turn(choice.turns);
            double sx = 0, sy = 0;
            for (const Point p : inputs.numbering_band) {
                const Point a = Apply(m0, p);
                const Point b = Apply2(rot, Apply(m1, p));
                sx += a.x + b.x + choice.shift_x;
                sy += a.y + b.y + choice.shift_y;
            }
            const double n = 2.0 * static_cast<double>(inputs.numbering_band.size());
            r.fixed_point_cells = {sx / n, sy / n};
        }

        // 3. the shape step
        std::array<Mat3, 2> shaped;
        for (std::size_t c = 0; c < 2; ++c) {
            shaped[c] = ApplyShape(common[c], r.fixed_point_cells, r.shared_root);
            if (PositivelyOriented(shaped[c]) != PositivelyOriented(common[c])) {
                Fail(r.findings, Refusal::shape_degenerate, static_cast<int>(c));
                return r;
            }
        }

        // 4. the frame
        const auto frame = FrameNearCurrent(inputs, shaped);
        if (!frame) {
            Fail(r.findings, Refusal::frame_degenerate);
            return r;
        }
        r.frame = *frame;

        // 5. the matrices and the numbers of each camera
        Point centroid{0, 0};
        for (const Point p : inputs.numbering_band) {
            centroid.x += p.x / static_cast<double>(inputs.numbering_band.size());
            centroid.y += p.y / static_cast<double>(inputs.numbering_band.size());
        }
        Matrices m;
        for (std::size_t c = 0; c < 2; ++c) {
            m.free_grid_to_plane[c] = common[c];
            m.shaped_grid_to_plane[c] = shaped[c];
            Mat3 h = Multiply(KMatrix(cams[c].intrinsics), Multiply(shaped[c], r.frame.document_to_lattice));
            if (!(std::abs(h[8]) > 0)) {
                Fail(r.findings, Refusal::frame_degenerate);
                return r;
            }
            for (auto& v : h) v /= h[8];
            m.document_to_image[c] = h;

            auto& n = r.camera[c];
            const Mat3 k_inverse = Invert(KMatrix(cams[c].intrinsics));
            const Mat3 current_plane = Multiply(k_inverse, cams[c].current_document_to_image);
            const Mat3 new_plane = Multiply(k_inverse, h);
            const Vec3 normal_mat = PlaneNormal(shaped[c]), normal_current = PlaneNormal(current_plane), normal_new = PlaneNormal(new_plane);
            const Vec3 axis{0, 0, 1};
            n.tilt_deg = AngleDeg(normal_mat, axis);
            n.lean_image_deg = {normal_mat[0] / normal_mat[2] / kDegrees, normal_mat[1] / normal_mat[2] / kDegrees};
            const Lean lean_mat = LeanOfDrawingMatrix(new_plane, centroid), lean_current = LeanOfDrawingMatrix(current_plane, centroid);
            n.lean_direction_drawing_deg = lean_mat.direction_deg;
            n.lean_drawing_deg = lean_mat.vector_deg;
            n.current_tilt_deg = AngleDeg(normal_current, axis);
            n.current_lean_drawing_deg = lean_current.vector_deg;
            n.remainder_deg = AngleDeg(normal_current, normal_mat);
            n.remainder_lean_drawing_deg = Minus(lean_mat.vector_deg, lean_current.vector_deg);
            n.remainder_after_deg = AngleDeg(normal_new, normal_mat);
            n.own_shape = own[c];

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

        // The tilt line.
        for (std::size_t c = 0; c < 2; ++c) {
            const LineState state = CompareTilt(r.camera[c].tilt_deg, cams[c].method_spread_deg);
            if (state == LineState::exceeded) Fail(r.findings, Refusal::tilt_exceeded, static_cast<int>(c));
            else if (state == LineState::boundary) Fail(r.findings, Refusal::tilt_boundary, static_cast<int>(c));
        }
        if (r.findings.empty()) {
            r.ok = true;
            r.matrices = m;
        }
    } catch (const std::invalid_argument&) {
        r.findings.push_back({Refusal::shape_degenerate, -1});
        r.ok = false;
        r.matrices.reset();
    }
    return r;
}

LineState CompareTilt(double tilt_deg, double uncertainty_deg, double line_deg) {
    if (tilt_deg + uncertainty_deg <= line_deg) return LineState::inside;
    if (tilt_deg - uncertainty_deg > line_deg) return LineState::exceeded;
    return LineState::boundary;
}

LineState CompareValue(double value, double line) { return value <= line ? LineState::inside : LineState::exceeded; }

std::optional<Refusal> JudgeBottomCut(double cut_mm) {
    if (!std::isfinite(cut_mm) || CompareValue(cut_mm, kRecalibrationStopLines.bottom_cut_mm) == LineState::exceeded) return Refusal::bottom_cut_exceeded;
    return std::nullopt;
}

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
    if (!(den > 0)) {
        Fail(out.findings, Refusal::right_edge_too_few_nodes);
        return out;
    }
    const Complex alpha = num / den, beta = tm - alpha * zm;
    out.cell_mm = std::abs(alpha);
    double sum = 0;
    for (const auto& n : reference) {
        const double e = std::abs(Complex(n.x_mm, n.y_mm) - (alpha * Complex(n.i, n.j) + beta));
        out.reference_fit_max_mm = std::max(out.reference_fit_max_mm, e);
        sum += e * e;
    }
    out.reference_fit_rms_mm = std::sqrt(sum / static_cast<double>(reference.size()));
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
}
