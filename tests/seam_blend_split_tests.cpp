// The render of a fixed seam after it was split into a measurement and the mixing of a rectangle (the result screen's preview):
//   1. RenderMappedFixedSeam, RenderPairFixedSeam and RenderPairSeamCut give what they gave before the split, byte for byte: the image, the
//      record (the colour match and the feather included), the row ratios, gains and feathers, with the floating-point values compared as bit
//      patterns. "Before" is the code of commit 23b27657 itself, linked into this test (tests/seam_blend_presplit_reference.cpp).
//   2. PlanMappedFixedSeam measures what RenderMappedFixedSeam records (all of it but the image and the count of pixels whose gain was lowered,
//      which counts drawn pixels), and ComposeMappedFixedSeamRegion draws the bytes of the same rectangle of RenderMappedFixedSeam, for the
//      whole raster and for rectangles at the corners, across the seam, of one pixel, one row and one column, with one thread and several.
//   3. The region's inputs are checked: an empty rectangle or one outside the raster, a plan not measured, frames of other sizes and a
//      thread count outside 1..256 throw std::invalid_argument.
// Synthetic frames only; no file is read or written.
#include "a0/m2/experimental/seam_blend.hpp"
#include "a0/m2/render.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace a0::m2::experimental {
// The code before the split (tests/seam_blend_presplit_reference.cpp).
SeamBlendResult PresplitRenderPairSeamCut(const render::BgrImage& a,const render::BgrImage& b,const render::PairRenderParameters& parameters,const SeamBlendSettings& settings);
SeamBlendResult PresplitRenderPairFixedSeam(const render::BgrImage& a,const render::BgrImage& b,const render::PairRenderParameters& parameters,std::uint32_t seam_column,
    const SeamBlendSettings& settings,const ColorMatch& color,unsigned thread_count);
SeamBlendResult PresplitRenderMappedFixedSeam(const render::BgrImage& a,const render::BgrImage& b,const MappedFixedSeamInput& input,std::uint32_t seam_column,
    const SeamBlendSettings& settings,const ColorMatch& color,unsigned thread_count);
}

namespace {
using namespace a0::m2::experimental;
namespace render = a0::m2::render;
using render::BgrImage;

int checks = 0, failures = 0;
void Check(bool value, const std::string& what) {
    ++checks;
    if (!value) { ++failures; std::cerr << "FAIL " << what << '\n'; }
}

// ---- Frames ----
// A page of ruled lines (optional) and blocks of ink covering `density` percent of it.
struct Page {
    unsigned density{};
    bool lines{};
    bool Ink(long gx, long gy) const {
        if (gx < 0 || gy < 0) return false;
        if (lines && (gy % 20 < 3 || gx % 26 < 3)) return true;
        std::uint32_t h = static_cast<std::uint32_t>(gx / 6) * 2654435761u ^ static_cast<std::uint32_t>(gy / 10) * 40503u ^ 0x9e3779b9u;
        h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
        return h % 100 < density && gx % 6 < 4 && gy % 10 < 7;
    }
};
constexpr std::array<double, 3> kPaper{214, 224, 228};
constexpr double kInk = 40;
double Pattern(unsigned x, unsigned y, int channel, unsigned amplitude) {
    if (!amplitude) return 0;
    std::uint32_t h = x * 73856093u ^ y * 19349663u ^ static_cast<std::uint32_t>(channel) * 83492791u ^ 0x85ebca6bu;
    h ^= h >> 16; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16;
    return static_cast<double>(h % (2 * amplitude + 1)) - static_cast<double>(amplitude);
}
struct Camera { std::array<double, 3> gain; double vignette; unsigned noise{}; };
// The page seen from (ox, oy), scaled per channel by the camera's gain and darkened towards the corners.
BgrImage Capture(const Page& page, unsigned w, unsigned h, long ox, long oy, const Camera& camera) {
    BgrImage image{w, h, std::vector<std::uint8_t>(static_cast<size_t>(w) * h * 3)};
    const double cx = w / 2.0, cy = h / 2.0, radius2 = cx * cx + cy * cy;
    for (unsigned y = 0; y < h; ++y) for (unsigned x = 0; x < w; ++x) {
        const bool ink = page.Ink(x + ox, y + oy);
        const double dx = x - cx, dy = y - cy, v = 1 - camera.vignette * (dx * dx + dy * dy) / radius2;
        for (int c = 0; c < 3; ++c)
            image.bgr[(static_cast<size_t>(y) * w + x) * 3 + c] =
                static_cast<std::uint8_t>(std::clamp(std::lround((ink ? kInk : kPaper[c]) * camera.gain[c] * v + Pattern(x, y, c, camera.noise)), 0L, 255L));
    }
    return image;
}
// Bright patches only this camera sees: B's gain above 1 takes them past 255.
void Highlights(BgrImage& image, unsigned x0) {
    for (unsigned y = 0; y < image.height; ++y) for (unsigned x = x0; x < image.width; ++x)
        if (y % 50 < 20 && x % 64 < 24) for (int c = 0; c < 3; ++c) image.bgr[(static_cast<size_t>(y) * image.width + x) * 3 + c] = 252;
}
render::PairRenderParameters Shift(double dx) {
    return {{1, 0, dx, 0, 1, 0, 0, 0, 1}, a0::m2::StitchLayout::camera_a_left_camera_b_right, {}};
}
// The pair mapping with B sampled at fractional heights that follow a sine of its column (not a similarity).
MappedFixedSeamInput Wavy(unsigned w, unsigned h, const render::PairRenderParameters& pair) {
    auto input = PairMappedFixedSeamInput(w, h, w, h, pair);
    const auto inner = input.camera_b;
    input.camera_b = [inner](render::Point output, render::Point& raw) {
        if (!inner(output, raw)) return false;
        raw.y = raw.y * 0.99 + 1.5 + 0.8 * std::sin(raw.x * 0.013);
        return true;
    };
    return input;
}

struct Scene {
    std::string name;
    BgrImage a, b;
    render::PairRenderParameters pair;
    std::uint32_t seam{};
    SeamBlendSettings settings{kSeamBlendDesign};
    bool wavy{};
};

// ---- Comparison, floating-point values as bit patterns ----
bool Bits(double x, double y) { return std::memcmp(&x, &y, sizeof x) == 0; }
bool Bits(const std::array<double, 3>& x, const std::array<double, 3>& y) { return Bits(x[0], y[0]) && Bits(x[1], y[1]) && Bits(x[2], y[2]); }
bool Bits(const std::vector<double>& x, const std::vector<double>& y) {
    if (x.size() != y.size()) return false;
    for (size_t i = 0; i < x.size(); ++i) if (!Bits(x[i], y[i])) return false;
    return true;
}
bool Bits(const std::vector<std::array<double, 3>>& x, const std::vector<std::array<double, 3>>& y) {
    if (x.size() != y.size()) return false;
    for (size_t i = 0; i < x.size(); ++i) if (!Bits(x[i], y[i])) return false;
    return true;
}
// The record, the count of pixels whose gain was lowered aside when `with_count` is false.
bool SameRecord(const SeamBlendRecord& p, const SeamBlendRecord& q, bool with_count) {
    const auto& c = p.color;
    const auto& d = q.color;
    const auto& f = p.feather;
    const auto& g = q.feather;
    return p.seam_x == q.seam_x && p.fixed_seam == q.fixed_seam && p.summary.x_minimum == q.summary.x_minimum && p.summary.x_maximum == q.summary.x_maximum &&
        Bits(p.summary.x_mean, q.summary.x_mean) &&
        p.settings.width_pixels == q.settings.width_pixels && p.settings.edge_margin_pixels == q.settings.edge_margin_pixels &&
        p.settings.brightness_half_width_pixels == q.settings.brightness_half_width_pixels && p.settings.brightness_smoothing_rows == q.settings.brightness_smoothing_rows &&
        Bits(p.difference_mean, q.difference_mean) && Bits(p.difference_maximum, q.difference_maximum) && Bits(p.ratio_minimum, q.ratio_minimum) &&
        Bits(p.ratio_maximum, q.ratio_maximum) && (!with_count || p.saturation_limited_pixels == q.saturation_limited_pixels) &&
        c.mode == d.mode && c.gain_limit_set == d.gain_limit_set && Bits(c.gain_limit, d.gain_limit) && c.global_measured == d.global_measured &&
        c.global_limited == d.global_limited && c.luminance_fallback == d.luminance_fallback && c.paper_cells == d.paper_cells &&
        c.covered_cells == d.covered_cells && c.local_limited_rows == d.local_limited_rows && Bits(c.measured_global, d.measured_global) &&
        Bits(c.global_gain, d.global_gain) && Bits(c.local_minimum, d.local_minimum) && Bits(c.local_maximum, d.local_maximum) &&
        f.requested == g.requested && f.applied == g.applied && f.settings.half_window_pixels == g.settings.half_window_pixels &&
        f.settings.median_rows == g.settings.median_rows && f.settings.fade_pixels == g.settings.fade_pixels && Bits(f.settings.sigma_rows, g.settings.sigma_rows) &&
        Bits(f.settings.limit, g.settings.limit) && f.covered_rows == g.covered_rows && f.limited_rows == g.limited_rows &&
        Bits(f.offset_minimum, g.offset_minimum) && Bits(f.offset_maximum, g.offset_maximum);
}
bool Identical(const SeamBlendResult& x, const SeamBlendResult& y) {
    return x.image.width == y.image.width && x.image.height == y.image.height && x.image.bgr == y.image.bgr && SameRecord(x.record, y.record, true) &&
        Bits(x.row_ratio, y.row_ratio) && Bits(x.row_gain, y.row_gain) && Bits(x.row_feather, y.row_feather);
}
// The rectangle of a whole raster.
BgrImage Crop(const BgrImage& from, const RasterRect& r) {
    BgrImage out{r.width, r.height, std::vector<std::uint8_t>(static_cast<size_t>(r.width) * r.height * 3)};
    for (unsigned y = 0; y < r.height; ++y)
        std::copy_n(from.bgr.data() + (static_cast<size_t>(r.top + y) * from.width + r.left) * 3, static_cast<size_t>(r.width) * 3,
            out.bgr.data() + static_cast<size_t>(y) * r.width * 3);
    return out;
}
template<class F> bool Rejects(F&& call) {
    try { call(); } catch (const std::invalid_argument&) { return true; }
    return false;
}

std::string ColorName(const ColorMatch& color) {
    if (color.mode == ColorMatchMode::luminance_ratio) return "luminance ratio";
    return color.feather ? "colour match with feather" : "colour match";
}
} // namespace

int main() {
    try {
        std::vector<Scene> scenes;
        const unsigned w = 480, h = 320, dx = 240;
        {   // Paper, a gain above 1 and highlights that pass 255.
            const Page page{6, false};
            Scene s{"paper highlights", Capture(page, w, h, 0, 0, {{1.10, 1.10, 1.10}, 0.05}), Capture(page, w, h, dx, 0, {{0.85, 0.85, 0.85}, 0.08}), Shift(dx), 360, kSeamBlendDesign, false};
            Highlights(s.b, 170);
            scenes.push_back(s);
        }
        {   // Dense ink and lines, B three columns off, channels of different gains.
            const Page page{55, true};
            scenes.push_back({"dense lines", Capture(page, w, h, 0, 0, {{0.80, 0.98, 1.06}, 0.04}), Capture(page, w, h, dx + 3, 0, {{1.10, 1.02, 0.84}, 0.04}), Shift(dx), 360, kSeamBlendDesign, false});
        }
        {   // A mapping that is not a similarity, with noise, so the samples are not integers.
            const Page page{8, true};
            Scene s{"mapped wavy", Capture(page, w, h, 0, 0, {{1.08, 1.08, 1.08}, 0.05, 3}), Capture(page, w, h, dx, 0, {{0.88, 0.9, 0.86}, 0.06, 3}), Shift(dx), 350, kSeamBlendDesign, true};
            Highlights(s.b, 150);
            scenes.push_back(s);
        }
        {   // No channel is positive in both: the colour match falls back to the luminance ratio (a feather asked for is not applied).
            const Page page{30, false};
            Scene s{"luminance fallback", Capture(page, w, h, 0, 0, {{1.0, 1.0, 1.0}, 0.05}), Capture(page, w, h, dx, 0, {{0.9, 0.9, 0.9}, 0.05}), Shift(dx), 360, kSeamBlendDesign, false};
            for (auto* image : {&s.a, &s.b}) for (size_t i = 0; i < image->bgr.size(); i += 3) image->bgr[i] = 0;
            scenes.push_back(s);
        }
        {   // A height that is not a multiple of the colour match's block of 128 rows.
            const Page page{6, true};
            Scene s{"three blocks", Capture(page, 520, 301, 0, 0, {{1.1, 1.05, 1.0}, 0.04}), Capture(page, 520, 301, 260, 0, {{0.9, 0.85, 0.8}, 0.04}), Shift(260), 390, {4, 8, 8, 16}, false};
            Highlights(s.b, 40);
            scenes.push_back(s);
        }
        const std::vector<ColorMatch> colors{ColorMatch{}, kColorMatchFeathered, kColorMatchLuminanceRatio};
        const std::vector<unsigned> thread_counts{1, 4};

        for (const auto& s : scenes) {
            const auto input = s.wavy ? Wavy(s.a.width, s.a.height, s.pair) : PairMappedFixedSeamInput(s.a.width, s.a.height, s.b.width, s.b.height, s.pair);
            for (const auto& color : colors) {
                const std::string label = s.name + ", " + ColorName(color);
                // 1. The renders give what they gave before the split.
                const auto before = PresplitRenderMappedFixedSeam(s.a, s.b, input, s.seam, s.settings, color, 1);
                if (color.feather && s.name == "paper highlights") Check(before.record.feather.applied && !before.row_feather.empty(), label + ": the scene applies the feather");
                if (s.name == "luminance fallback" && color.mode == ColorMatchMode::rgb_paper) Check(before.record.color.luminance_fallback, label + ": the scene falls back");
                for (const auto threads : thread_counts) {
                    const std::string at = label + ", " + std::to_string(threads) + " thread(s)";
                    const auto after = RenderMappedFixedSeam(s.a, s.b, input, s.seam, s.settings, color, threads);
                    Check(Identical(after, before), at + ": the mapped render is the one before the split");
                    if (!s.wavy) {
                        const auto pair_before = PresplitRenderPairFixedSeam(s.a, s.b, s.pair, s.seam, s.settings, color, threads);
                        Check(Identical(RenderPairFixedSeam(s.a, s.b, s.pair, s.seam, s.settings, color, threads), pair_before), at + ": the pair render is the one before the split");
                    }
                    // 2. The plan records what the render records, and its rectangles are the render's.
                    const auto plan = PlanMappedFixedSeam(s.a, s.b, input, s.seam, s.settings, color, threads);
                    Check(plan.result.image.bgr.empty() && plan.measured && plan.width == after.image.width && plan.height == after.image.height,
                        at + ": the plan draws no pixel and names the raster");
                    Check(SameRecord(plan.result.record, after.record, false) && plan.result.record.saturation_limited_pixels == 0 &&
                        Bits(plan.result.row_ratio, after.row_ratio) && Bits(plan.result.row_gain, after.row_gain) && Bits(plan.result.row_feather, after.row_feather),
                        at + ": the plan holds the render's record, ratios, gains and feathers");
                    const unsigned W = plan.width, H = plan.height, seam = s.seam;
                    const std::vector<RasterRect> rects{
                        {0, 0, W, H},                                   // the whole raster
                        {0, 0, 37, 23},                                 // the top left corner
                        {W - 41, H - 19, 41, 19},                       // the bottom right corner
                        {seam - 30, H / 3, 64, 50},                     // across the seam
                        {seam, 0, 1, 1},                                // one pixel at the seam
                        {0, H / 2, W, 1},                               // one row
                        {seam + 3, 0, 1, H},                            // one column right of the seam
                    };
                    for (size_t k = 0; k < rects.size(); ++k) {
                        for (const unsigned region_threads : {1u, 3u}) {
                            const auto region = ComposeMappedFixedSeamRegion(plan, s.a, s.b, input, rects[k], region_threads);
                            Check(region.width == rects[k].width && region.height == rects[k].height && region.bgr == Crop(after.image, rects[k]).bgr,
                                at + ": rectangle " + std::to_string(k) + " drawn on " + std::to_string(region_threads) + " thread(s) is the render's");
                        }
                    }
                }
            }
        }
        // The searched seam cut shares the mixing.
        {
            const auto& s = scenes[0];
            Check(Identical(RenderPairSeamCut(s.a, s.b, s.pair, s.settings), PresplitRenderPairSeamCut(s.a, s.b, s.pair, s.settings)),
                "the searched seam cut is the one before the split");
        }
        // 3. The region's inputs.
        {
            const auto& s = scenes[0];
            const auto input = PairMappedFixedSeamInput(s.a.width, s.a.height, s.b.width, s.b.height, s.pair);
            const auto plan = PlanMappedFixedSeam(s.a, s.b, input, s.seam, s.settings, kColorMatchFeathered, 1);
            const unsigned W = plan.width, H = plan.height;
            Check(Rejects([&] { (void)ComposeMappedFixedSeamRegion(plan, s.a, s.b, input, {0, 0, 0, 1}, 1); }), "an empty rectangle is refused");
            Check(Rejects([&] { (void)ComposeMappedFixedSeamRegion(plan, s.a, s.b, input, {W - 1, 0, 2, 1}, 1); }), "a rectangle past the right edge is refused");
            Check(Rejects([&] { (void)ComposeMappedFixedSeamRegion(plan, s.a, s.b, input, {0, H, 1, 1}, 1); }), "a rectangle below the raster is refused");
            Check(Rejects([&] { (void)ComposeMappedFixedSeamRegion(plan, s.a, s.b, input, {0, 0, 1, 1}, 0); }), "0 threads are refused");
            Check(Rejects([&] { (void)ComposeMappedFixedSeamRegion(plan, s.a, s.b, input, {0, 0, 1, 1}, 257); }), "257 threads are refused");
            Check(Rejects([&] { (void)ComposeMappedFixedSeamRegion(MappedFixedSeamPlan{}, s.a, s.b, input, {0, 0, 1, 1}, 1); }), "a plan not measured is refused");
            const auto small = Capture(Page{6, false}, 400, 320, 0, 0, {{1, 1, 1}, 0});
            Check(Rejects([&] { (void)ComposeMappedFixedSeamRegion(plan, small, s.b, input, {0, 0, 1, 1}, 1); }), "a frame of another size is refused");
            Check(Rejects([&] { (void)PlanMappedFixedSeam(s.a, s.b, input, s.seam, s.settings, kColorMatchFeathered, 0); }), "the plan refuses 0 threads");
            Check(Rejects([&] { (void)PlanMappedFixedSeam(s.a, s.b, input, 2, s.settings, kColorMatchFeathered, 1); }), "the plan refuses a seam outside the overlap");
        }
    } catch (const std::exception& e) {
        ++failures;
        std::cerr << "exception: " << e.what() << '\n';
    }
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
