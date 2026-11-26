// Feather of the remaining colour difference into B at a fixed seam (#429).
//
// Camera, file and clock free; every image is synthesized here. A page (flat paper, or paper with blocks of ink)
// is seen by two cameras that differ in per-channel gain. A also carries a difference that changes from row to
// row near the seam (a reflection that only A sees), which the colour match of #415 smooths away along the rows
// and the feather has to follow. Known inputs only: no photograph and no value read from a device.
#include "a0/m2/experimental/seam_blend.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using namespace a0::m2::experimental;
using a0::m2::render::BgrImage;
namespace render = a0::m2::render;

namespace {
using Rgb = std::array<double, 3>; // B, G, R

struct Page {
    unsigned density{};
    bool Ink(long gx, long gy) const {
        if (gx < 0 || gy < 0) return false;
        std::uint32_t h = static_cast<std::uint32_t>(gx / 6) * 2654435761u ^ static_cast<std::uint32_t>(gy / 10) * 40503u ^ 0x9e3779b9u;
        h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
        return h % 100 < density && gx % 6 < 4 && gy % 10 < 7;
    }
};
constexpr Rgb kPaper{214, 224, 228};
constexpr double kInk = 40;

// A frame of size w x h whose pixel (x,y) sees the page at (x+ox,y), scaled per channel by `gain`. When
// `amplitude` is not zero, the columns from `reflect_from` on also get, in row y, amplitude[c]*sin(2*pi*y/period)
// added (a reflection that follows the rows).
BgrImage Capture(const Page& page, unsigned w, unsigned h, long ox, const Rgb& gain, const Rgb& amplitude, unsigned reflect_from, double period) {
    BgrImage image{w, h, std::vector<std::uint8_t>(static_cast<size_t>(w) * h * 3)};
    for (unsigned y = 0; y < h; ++y) for (unsigned x = 0; x < w; ++x) {
        const bool ink = page.Ink(x + ox, y);
        const double wave = x >= reflect_from ? std::sin(2 * 3.14159265358979323846 * y / period) : 0;
        for (int c = 0; c < 3; ++c)
            image.bgr[(static_cast<size_t>(y) * w + x) * 3 + c] =
                static_cast<std::uint8_t>(std::clamp(std::lround((ink ? kInk : kPaper[c]) * gain[c] + amplitude[c] * wave), 0L, 255L));
    }
    return image;
}
render::PairRenderParameters Shift(double dx) {
    return {{1, 0, dx, 0, 1, 0, 0, 0, 1}, a0::m2::StitchLayout::camera_a_left_camera_b_right, {}};
}
int Value(const BgrImage& image, unsigned x, unsigned y, int c) { return image.bgr[(static_cast<size_t>(y) * image.width + x) * 3 + c]; }

// First column in [x0,x1) of any row where the two renders differ, or -1.
long FirstDifference(const BgrImage& p, const BgrImage& q, unsigned x0, unsigned x1) {
    for (unsigned y = 0; y < p.height; ++y) for (unsigned x = x0; x < x1; ++x) for (int c = 0; c < 3; ++c)
        if (Value(p, x, y, c) != Value(q, x, y, c)) return x;
    return -1;
}
int LargestDifference(const BgrImage& p, const BgrImage& q) {
    int largest = 0;
    for (size_t i = 0; i < p.bgr.size(); ++i) largest = std::max(largest, std::abs(int(p.bgr[i]) - int(q.bgr[i])));
    return largest;
}
// Mean over rows and channels of |A side - B side| of the columns next to the blend of width 4 (A only up to seam-2,
// B only from seam+2): the step that a person sees across the seam.
double Step(const BgrImage& out, unsigned seam) {
    double sum = 0;
    for (unsigned y = 0; y < out.height; ++y) for (int c = 0; c < 3; ++c) {
        double left = 0, right = 0;
        for (unsigned k = 3; k <= 5; ++k) { left += Value(out, seam - k, y, c); right += Value(out, seam + k, y, c); }
        sum += std::abs(left - right) / 3;
    }
    return sum / (static_cast<double>(out.height) * 3);
}
bool SameFeatherRecord(const SeamFeatherRecord& x, const SeamFeatherRecord& y) {
    return x.requested == y.requested && x.applied == y.applied && x.covered_rows == y.covered_rows && x.limited_rows == y.limited_rows &&
        x.offset_minimum == y.offset_minimum && x.offset_maximum == y.offset_maximum && x.settings.half_window_pixels == y.settings.half_window_pixels &&
        x.settings.median_rows == y.settings.median_rows && x.settings.fade_pixels == y.settings.fade_pixels &&
        x.settings.sigma_rows == y.settings.sigma_rows && x.settings.limit == y.settings.limit;
}
bool Identical(const SeamBlendResult& x, const SeamBlendResult& y) {
    return x.image.width == y.image.width && x.image.height == y.image.height && x.image.bgr == y.image.bgr && x.row_ratio == y.row_ratio &&
        x.row_gain == y.row_gain && x.row_feather == y.row_feather && SameFeatherRecord(x.record.feather, y.record.feather) &&
        x.record.difference_mean == y.record.difference_mean && x.record.saturation_limited_pixels == y.record.saturation_limited_pixels;
}
ColorMatch With(const SeamFeather& feather) {
    ColorMatch color;
    color.feather = feather;
    return color;
}
} // namespace

int main() {
    int checks = 0, failures = 0;
    const auto check = [&](bool value, const char* what) { ++checks; if (!value) { ++failures; std::cerr << "FAIL " << what << '\n'; } };
    const auto reject = [&](auto call, const char* what) {
        bool threw = false;
        try { call(); } catch (const std::invalid_argument&) { threw = true; }
        check(threw, what);
    };
    // The blend is 4 columns wide, so the columns up to seam-2 are A only and from seam+2 B only.
    const SeamBlendSettings settings{4, 8, 32, 128};
    const unsigned w = 480, h = 320, dx = 240, seam = 360;
    const Rgb gain_a{0.80, 0.98, 1.06}, gain_b{1.10, 1.02, 0.84}, none{0, 0, 0};
    const Rgb reflection{5, -6, 4}, strong{20, -24, 16};
    const SeamFeather small{24, 5, 60, 3.0, 8.0};
    try {
        // ---- (f) A known difference near the seam: the step across it gets smaller ----
        {
            const Page flat{0};
            const auto a = Capture(flat, w, h, 0, gain_a, reflection, seam - 80, 40), b = Capture(flat, w, h, dx, gain_b, none, 0, 40);
            const auto plain = RenderPairFixedSeam(a, b, Shift(dx), seam, settings);
            const auto feathered = RenderPairFixedSeam(a, b, Shift(dx), seam, settings, With(small));
            const double before = Step(plain.image, seam), after = Step(feathered.image, seam);
            std::cout << "step across the seam (mean level difference over rows and channels): colour match " << before << "  with feather " << after << '\n';
            check(before > 2.5, "the colour match alone leaves a step of more than 2.5 levels across the seam on a known row-wise difference");
            check(after < 0.4 * before, "the feather leaves less than 0.4 of the step (f)");
            check(feathered.record.feather.requested && feathered.record.feather.applied && feathered.row_feather.size() == h &&
                feathered.record.feather.covered_rows > h / 2, "the feather is recorded and measured on most rows");
            check(!plain.record.feather.requested && !plain.record.feather.applied && plain.row_feather.empty(), "without a feather nothing is recorded");
            // The weight of the difference is in the record: the channels with a positive reflection get a positive difference.
            check(feathered.record.feather.offset_maximum[0] > 1 && feathered.record.feather.offset_minimum[1] < -1, "the difference added follows the sign of the reflection");
        }

        // ---- A page with ink: the identity of the regions the feather must not touch ----
        const Page inked{6};
        const auto a = Capture(inked, w, h, 0, gain_a, reflection, seam - 80, 40), b = Capture(inked, w, h, dx, gain_b, none, 0, 40);
        const auto plain = RenderPairFixedSeam(a, b, Shift(dx), seam, settings);
        const auto feathered = RenderPairFixedSeam(a, b, Shift(dx), seam, settings, With(small));
        check(feathered.image.width == plain.image.width && feathered.image.height == plain.image.height, "the feather changes no size");
        check(plain.record.color.global_measured && feathered.record.color.global_measured, "the colour plan is measured (the feather needs it)");
        // (c) Left of the blend, only A is used: every pixel is the one of the render without the feather.
        check(FirstDifference(plain.image, feathered.image, 0, seam - 1) < 0, "(c) the columns up to seam-2, A only, are byte for byte those of the render without the feather");
        // (d) Beyond the fade, B is the colour match alone.
        const unsigned beyond = seam + small.fade_pixels;
        check(FirstDifference(plain.image, feathered.image, beyond, plain.image.width) < 0, "(d) the columns from seam+fade_pixels on are byte for byte those of the render without the feather");
        check(FirstDifference(plain.image, feathered.image, seam - 1, beyond) >= 0, "the feather changes pixels between the seam and the end of the fade");
        // The pixels of the fade change by a difference that gets smaller to the right.
        {
            double near_sum = 0, far_sum = 0;
            for (unsigned y = 0; y < h; ++y) for (int c = 0; c < 3; ++c) {
                for (unsigned x = seam + 2; x < seam + 12; ++x) near_sum += std::abs(Value(feathered.image, x, y, c) - Value(plain.image, x, y, c));
                for (unsigned x = seam + 48; x < seam + 58; ++x) far_sum += std::abs(Value(feathered.image, x, y, c) - Value(plain.image, x, y, c));
            }
            check(near_sum > 2 * far_sum && far_sum >= 0, "the difference added fades to the right of the seam");
        }
        // Without the feather given, every field is what it was.
        check(Identical(plain, RenderPairFixedSeam(a, b, Shift(dx), seam, settings, ColorMatch{})), "an absent feather is the render of #415");

        // ---- (e) The limit ----
        {
            const auto sa = Capture(inked, w, h, 0, gain_a, strong, seam - 80, 40);
            for (const double limit : {8.0, 3.0}) {
                SeamFeather f = small;
                f.limit = limit;
                const auto base = RenderPairFixedSeam(sa, b, Shift(dx), seam, settings);
                const auto r = RenderPairFixedSeam(sa, b, Shift(dx), seam, settings, With(f));
                bool inside = true;
                for (const auto& row : r.row_feather) for (const double v : row) if (std::abs(v) > limit) inside = false;
                const auto& fr = r.record.feather;
                for (int c = 0; c < 3; ++c) if (fr.offset_minimum[c] < -limit || fr.offset_maximum[c] > limit) inside = false;
                check(inside, "(e) the difference added to a row stays within the limit");
                check(fr.limited_rows > 0 && fr.offset_maximum[0] > 0.5 * limit, "a difference far beyond the limit reaches it and is recorded as limited");
                check(LargestDifference(base.image, r.image) <= static_cast<int>(limit), "(e) no pixel moves by more than the limit");
            }
        }

        // ---- (a) One function for the pair render, the mapped render, every thread count and a reduced view ----
        {
            const auto input = PairMappedFixedSeamInput(w, h, w, h, Shift(dx));
            check(Identical(RenderMappedFixedSeam(a, b, input, seam, settings, With(small)), feathered), "(a) a mapped pair gives the bytes, the gains and the feather of the pair render");
            for (const unsigned threads : {1u, 2u, 5u}) {
                check(Identical(RenderPairFixedSeam(a, b, Shift(dx), seam, settings, With(small), threads), feathered), "(a) the thread count changes neither the bytes nor the record");
                check(Identical(RenderMappedFixedSeam(a, b, input, seam, settings, With(small), threads), feathered), "(a) a mapped render on several threads gives the same");
            }
            check(Identical(RenderPairFixedSeam(a, b, Shift(dx), seam, settings, With(small)), feathered), "(a) the render is deterministic");

            // A view of a quarter of the size: the design scaled by the one function, then the same renders.
            const auto same = ScaleSeamFeather(kSeamFeatherDesign, 1, 1);
            check(same.half_window_pixels == kSeamFeatherDesign.half_window_pixels && same.median_rows == kSeamFeatherDesign.median_rows &&
                same.fade_pixels == kSeamFeatherDesign.fade_pixels && same.sigma_rows == kSeamFeatherDesign.sigma_rows && same.limit == kSeamFeatherDesign.limit,
                "a full-size render takes the design as it is");
            const auto view = ScaleSeamFeather(kSeamFeatherDesign, 0.25, 0.25);
            check(view.half_window_pixels == 6 && view.median_rows == 1 && view.fade_pixels == 89 && view.sigma_rows == 0.75 && view.limit == kSeamFeatherDesign.limit,
                "a quarter-size view scales the window and the fade by the columns, the median and sigma by the rows, and keeps the limit");
            check(ScaleSeamFeather(kSeamFeatherDesign, 0.01, 0.01).median_rows == 1 && (ScaleSeamFeather(kSeamFeatherDesign, 1.7, 1.7).median_rows & 1) == 1,
                "the median stays odd and at least 1");
            const unsigned vw = 120, vh = 80, vdx = 60, vseam = 90;
            const SeamBlendSettings view_settings{2, 2, 8, 32};
            const Page flat{0};
            const auto va = Capture(flat, vw, vh, 0, gain_a, reflection, vseam - 20, 10), vb = Capture(flat, vw, vh, vdx, gain_b, none, 0, 10);
            const auto vplain = RenderPairFixedSeam(va, vb, Shift(vdx), vseam, view_settings);
            const auto vfeathered = RenderPairFixedSeam(va, vb, Shift(vdx), vseam, view_settings, With(view));
            check(vfeathered.record.feather.applied && FirstDifference(vplain.image, vfeathered.image, 0, vw) >= 0, "the feather acts on a reduced view");
            check(Identical(RenderMappedFixedSeam(va, vb, PairMappedFixedSeamInput(vw, vh, vw, vh, Shift(vdx)), vseam, view_settings, With(view)), vfeathered),
                "(a) a reduced view gives the same bytes and record through the pair and the mapped render");
            check(FirstDifference(vplain.image, vfeathered.image, 0, vseam - 1) < 0 && FirstDifference(vplain.image, vfeathered.image, vseam + view.fade_pixels, vw) < 0,
                "the identity of the regions holds in a reduced view too");
        }

        // ---- Falls back with the colour match; refused without it ----
        {
            // Clipped frames have no paper pixel: the colour match falls back to the luminance ratio, and so does the feather.
            const BgrImage white{200, 80, std::vector<std::uint8_t>(static_cast<size_t>(200) * 80 * 3, 255)};
            const SeamBlendSettings tiny{4, 8, 8, 16};
            const auto base = RenderPairFixedSeam(white, white, Shift(100), 150, tiny);
            const auto r = RenderPairFixedSeam(white, white, Shift(100), 150, tiny, With(small));
            check(base.record.color.luminance_fallback && r.record.color.luminance_fallback && r.record.feather.requested && !r.record.feather.applied && r.row_feather.empty() &&
                r.image.bgr == base.image.bgr, "when the colour match cannot be measured the feather is requested, not applied, and the bytes are unchanged");

            ColorMatch luminance = kColorMatchLuminanceRatio;
            luminance.feather = small;
            reject([&] { (void)RenderPairFixedSeam(a, b, Shift(dx), seam, settings, luminance); }, "a feather with the luminance ratio is refused");
            for (const auto& bad : {SeamFeather{0, 5, 60, 3, 8}, SeamFeather{24, 4, 60, 3, 8}, SeamFeather{24, 5, 0, 3, 8}, SeamFeather{24, 5, 60, -1, 8},
                     SeamFeather{24, 5, 60, 3, 0}, SeamFeather{24, 5, 60, 3, 300}, SeamFeather{24, 5, 60, std::numeric_limits<double>::quiet_NaN(), 8},
                     SeamFeather{24, 5, 60, 3, std::numeric_limits<double>::infinity()}, SeamFeather{5000, 5, 60, 3, 8}}) {
                reject([&] { (void)RenderPairFixedSeam(a, b, Shift(dx), seam, settings, With(bad)); }, "an invalid feather is refused");
                reject([&] { (void)RenderMappedFixedSeam(a, b, PairMappedFixedSeamInput(w, h, w, h, Shift(dx)), seam, settings, With(bad)); }, "a mapped render refuses it too");
            }
            reject([&] { (void)ScaleSeamFeather(kSeamFeatherDesign, 0, 1); }, "a scale of 0 is refused");
            reject([&] { (void)ScaleSeamFeather(kSeamFeatherDesign, 1, std::numeric_limits<double>::quiet_NaN()); }, "a scale that is not a number is refused");
            check(kColorMatchFeathered.mode == ColorMatchMode::rgb_paper && kColorMatchFeathered.feather && !kColorMatchFeathered.gain_limit,
                "the ready-made colour match is rgb-paper with the design feather and no gain limit");
        }
    } catch (const std::exception& e) {
        ++failures;
        std::cerr << e.what() << '\n';
    }
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
