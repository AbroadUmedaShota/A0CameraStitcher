#pragma once
#include "a0/m2/render.hpp"
#include "a0/m2/experimental/mount_orientation.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace a0::m2::experimental {
// Quarter turns of one placed camera (#463). This header is the only place that acts on a count of quarter turns: no other code turns
// pixels, points, vectors or angles by itself, or keeps its own 180-degree branch (invariant 2 of the design note). Records and the
// protocol print and read the count (Count, Check); they do not branch on it.
//
// The count k (0..3) is the number of clockwise quarter turns, as seen on the screen (x to the right, y down), that bring a camera's
// stored pixel order upright: after U_k the top of the drawing is at the top of the image. The originals are never turned; U_k is
// applied only to in-memory copies (the reduced live frames) and to coordinates.
//
// Coordinates are pixel indices with the pixel centres on whole numbers (x in [0, W-1]), as the live table, the composite click and the
// wide start already use them: U_2 of (x, y) is (W-1-x, H-1-y), written as static_cast<double>(W)-1.0-x so that today's numbers do not
// change in the last bit. This differs from the corner model of render.hpp's header note, which only the renderer uses.
//
// k=2 is today's rotated-180 for one camera: TurnImageInPlace(image, 2) calls Rotate180, so the bytes are the ones of today.

class QuarterTurns {
public:
    constexpr QuarterTurns() noexcept = default;
    // 0..3; anything else throws std::invalid_argument (a record, a request or a press that names another count is refused).
    [[nodiscard]] static constexpr QuarterTurns Check(int count) {
        if (count < 0 || count > 3) throw std::invalid_argument("quarter turns outside 0..3");
        return QuarterTurns(count);
    }
    // Any whole number, reduced modulo 4; a negative count turns counterclockwise.
    [[nodiscard]] static constexpr QuarterTurns Of(int count) noexcept { return QuarterTurns(((count % 4) + 4) % 4); }
    [[nodiscard]] constexpr int Count() const noexcept { return count_; }
    // An odd count swaps the width and the height.
    [[nodiscard]] constexpr bool Odd() const noexcept { return (count_ & 1) != 0; }
    [[nodiscard]] constexpr QuarterTurns Inverse() const noexcept { return Of(-count_); }
    friend constexpr QuarterTurns operator+(QuarterTurns a, QuarterTurns b) noexcept { return Of(a.count_ + b.count_); }
    friend constexpr QuarterTurns operator-(QuarterTurns a, QuarterTurns b) noexcept { return Of(a.count_ - b.count_); }
    friend constexpr bool operator==(QuarterTurns, QuarterTurns) noexcept = default;

private:
    constexpr explicit QuarterTurns(int count) noexcept : count_(count) {}
    int count_{0};
};

// The development mount file and condition v3 describe both cameras with one MountOrientation: normal is 0, rotated-180 is 2.
[[nodiscard]] constexpr QuarterTurns QuarterTurnsOf(MountOrientation orientation) {
    if (orientation == MountOrientation::normal) return QuarterTurns::Check(0);
    if (orientation == MountOrientation::rotated_180) return QuarterTurns::Check(2);
    throw std::invalid_argument("unknown mount orientation");
}
// The MountOrientation that a count can be written as; nullopt for 1 and 3, which only condition v4 and the layout record carry.
[[nodiscard]] constexpr std::optional<MountOrientation> MountOrientationOfTurns(QuarterTurns turns) noexcept {
    if (turns.Count() == 0) return MountOrientation::normal;
    if (turns.Count() == 2) return MountOrientation::rotated_180;
    return std::nullopt;
}

// The counts of the two placed cameras by side. Slot 0 is the left (the reference, the members named camera_a of the geometry),
// slot 1 the right (the target, camera_b).
struct SideTurns {
    QuarterTurns left{};
    QuarterTurns right{};
    friend constexpr bool operator==(const SideTurns&, const SideTurns&) noexcept = default;
};
// 0: left, 1: right, otherwise std::invalid_argument.
[[nodiscard]] constexpr QuarterTurns TurnsOfSlot(const SideTurns& turns, std::size_t slot) {
    if (slot == 0) return turns.left;
    if (slot == 1) return turns.right;
    throw std::invalid_argument("slot outside 0..1");
}
// Both sides QuarterTurnsOf(orientation): what a v3 condition, the development mount file and the older functions that take one
// MountOrientation say.
[[nodiscard]] constexpr SideTurns SideTurnsOfMount(MountOrientation orientation) {
    const QuarterTurns turns = QuarterTurnsOf(orientation);
    return SideTurns{turns, turns};
}
// The one MountOrientation both counts can be written as: equal and 0 or 2; nullopt otherwise.
[[nodiscard]] constexpr std::optional<MountOrientation> UniformMountOrientationOfTurns(const SideTurns& turns) noexcept {
    if (turns.left != turns.right) return std::nullopt;
    return MountOrientationOfTurns(turns.left);
}
// `turns` when it is set, otherwise SideTurnsOfMount(mount): how a structure that keeps an older MountOrientation and a newer optional
// SideTurns says the counts in effect.
[[nodiscard]] constexpr SideTurns SideTurnsOr(const std::optional<SideTurns>& turns, MountOrientation mount) {
    return turns ? *turns : SideTurnsOfMount(mount);
}

// The direction of a turn press: clockwise adds one quarter turn, counterclockwise takes one away (the screen's turn-right and
// turn-left buttons). The protocol and the layout record write the names below.
enum class TurnDirection { clockwise, counterclockwise };
[[nodiscard]] constexpr std::string_view TurnDirectionName(TurnDirection direction) {
    if (direction == TurnDirection::clockwise) return "clockwise";
    if (direction == TurnDirection::counterclockwise) return "counterclockwise";
    throw std::invalid_argument("unknown turn direction");
}
[[nodiscard]] constexpr std::optional<TurnDirection> ParseTurnDirection(std::string_view text) noexcept {
    if (text == "clockwise") return TurnDirection::clockwise;
    if (text == "counterclockwise") return TurnDirection::counterclockwise;
    return std::nullopt;
}
[[nodiscard]] constexpr QuarterTurns StepOf(TurnDirection direction) {
    return direction == TurnDirection::clockwise ? QuarterTurns::Of(1)
        : direction == TurnDirection::counterclockwise ? QuarterTurns::Of(-1)
        : throw std::invalid_argument("unknown turn direction");
}

// The size of an image after U_k: the width and the height trade places for an odd count.
struct QuarterTurnSize {
    std::uint32_t width{};
    std::uint32_t height{};
    friend constexpr bool operator==(const QuarterTurnSize&, const QuarterTurnSize&) noexcept = default;
};
[[nodiscard]] constexpr QuarterTurnSize TurnedSize(std::uint32_t width, std::uint32_t height, QuarterTurns turns) noexcept {
    return turns.Odd() ? QuarterTurnSize{height, width} : QuarterTurnSize{width, height};
}

// U_k of a pixel position of a width x height image (the size before the turn). Pixel centres go to pixel centres:
//   k=0 (x, y)   k=1 (H-1-y, x)   k=2 (W-1-x, H-1-y)   k=3 (y, W-1-x)
// A position outside the image is turned by the same formula; nothing is clamped and nothing is refused.
[[nodiscard]] constexpr render::Point TurnPoint(render::Point p, std::uint32_t width, std::uint32_t height, QuarterTurns turns) noexcept {
    const double w = static_cast<double>(width);
    const double h = static_cast<double>(height);
    switch (turns.Count()) {
    case 1: return {h - 1.0 - p.y, p.x};
    case 2: return {w - 1.0 - p.x, h - 1.0 - p.y};
    case 3: return {p.y, w - 1.0 - p.x};
    default: return p;
    }
}
// The inverse: a position of the turned image back to the stored order. `width` and `height` are still the size BEFORE the turn (the
// stored order's), so a caller passes the same three values to both directions.
//   k=0 (x, y)   k=1 (y, H-1-x)   k=2 (W-1-x, H-1-y)   k=3 (W-1-y, x)
[[nodiscard]] constexpr render::Point UnturnPoint(render::Point p, std::uint32_t width, std::uint32_t height, QuarterTurns turns) noexcept {
    const double w = static_cast<double>(width);
    const double h = static_cast<double>(height);
    switch (turns.Count()) {
    case 1: return {p.y, h - 1.0 - p.x};
    case 2: return {w - 1.0 - p.x, h - 1.0 - p.y};
    case 3: return {w - 1.0 - p.y, p.x};
    default: return p;
    }
}
// U_k of a direction or a displacement (no origin): k=1 (-dy, dx), k=2 (-dx, -dy), k=3 (dy, -dx). For the hand arrows and the
// drag of a pane: a step that the person makes on the turned picture is UnturnVector of it in the stored order.
[[nodiscard]] constexpr render::Point TurnVector(render::Point d, QuarterTurns turns) noexcept {
    switch (turns.Count()) {
    case 1: return {-d.y, d.x};
    case 2: return {-d.x, -d.y};
    case 3: return {d.y, -d.x};
    default: return d;
    }
}
[[nodiscard]] constexpr render::Point UnturnVector(render::Point d, QuarterTurns turns) noexcept {
    return TurnVector(d, turns.Inverse());
}

// The clockwise angle of a direction in the image after U_k, from its clockwise angle before: the angle plus k quarter turns, with
// the representatives 0, +90, -180 and -90 degrees and no wrapping (the caller wraps, as it does today). k=2 is exactly `degrees - 180.0`,
// today's expression for rotated-180 (live_registration_display.hpp, CameraOrientationOfCalibratedA). Which angles of the code are
// angles of the image's content and which are the camera's own is the caller's to know; stage 2 fixes the sign for odd counts with a
// test that turns a synthetic projection (not verified for k=1 and k=3 yet).
[[nodiscard]] constexpr double TurnClockwiseDegrees(double degrees, QuarterTurns turns) noexcept {
    switch (turns.Count()) {
    case 1: return degrees + 90.0;
    case 2: return degrees - 180.0;
    case 3: return degrees - 90.0;
    default: return degrees;
    }
}

// U_k as a row-major 3x3 matrix on pixel positions of a width x height image (the size before the turn): TurnPoint as a projective
// map, for composing with a map that ends in image pixels. It does not commute with lens distortion: a camera model is never turned by
// multiplying its document-to-image matrix with this (the provisional condition of rig_placement.hpp turns a camera about its
// principal point instead).
[[nodiscard]] constexpr render::Matrix3 QuarterTurnPixelMatrix(std::uint32_t width, std::uint32_t height, QuarterTurns turns) noexcept {
    const double w = static_cast<double>(width);
    const double h = static_cast<double>(height);
    switch (turns.Count()) {
    case 1: return {0.0, -1.0, h - 1.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0};
    case 2: return {-1.0, 0.0, w - 1.0, 0.0, -1.0, h - 1.0, 0.0, 0.0, 1.0};
    case 3: return {0.0, 1.0, 0.0, -1.0, 0.0, w - 1.0, 0.0, 0.0, 1.0};
    default: return {1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0};
    }
}

namespace quarter_turn_detail {
inline void RequireTurnableImage(const render::BgrImage& image) {
    if (image.bgr.size() != static_cast<std::size_t>(image.width) * image.height * 3) throw std::invalid_argument("invalid image for rotation");
}
// An odd count, into a new buffer: output(U_k(x, y)) = input(x, y), the output being height x width.
inline render::BgrImage TurnOdd(const render::BgrImage& image, QuarterTurns turns) {
    render::BgrImage out;
    out.width = image.height;
    out.height = image.width;
    out.bgr.resize(image.bgr.size());
    const std::size_t w = image.width;
    const std::size_t h = image.height;
    const bool clockwise = turns.Count() == 1;
    for (std::size_t y = 0; y < h; ++y) {
        for (std::size_t x = 0; x < w; ++x) {
            const std::size_t tx = clockwise ? h - 1 - y : y;
            const std::size_t ty = clockwise ? x : w - 1 - x;
            std::copy_n(image.bgr.begin() + static_cast<std::ptrdiff_t>((y * w + x) * 3), 3,
                out.bgr.begin() + static_cast<std::ptrdiff_t>((ty * h + tx) * 3));
        }
    }
    return out;
}
}

// U_k of an in-memory image. k=0 leaves it as it is and looks at nothing (as OrientRenderInput does for normal today), k=2 is
// Rotate180 (the same bytes and the same refusal as today), k=1 and k=3 make a new buffer and trade the width and the height. For
// k=1..3 an image whose buffer is not width x height x 3 throws std::invalid_argument.
inline void TurnImageInPlace(render::BgrImage& image, QuarterTurns turns) {
    if (turns.Count() == 0) return;
    if (turns.Count() == 2) {
        Rotate180(image);
        return;
    }
    quarter_turn_detail::RequireTurnableImage(image);
    image = quarter_turn_detail::TurnOdd(image, turns);
}
[[nodiscard]] inline render::BgrImage TurnImage(const render::BgrImage& image, QuarterTurns turns) {
    if (turns.Odd()) {
        quarter_turn_detail::RequireTurnableImage(image);
        return quarter_turn_detail::TurnOdd(image, turns);
    }
    render::BgrImage copy = image;
    if (turns.Count() == 2) Rotate180(copy);
    return copy;
}
// The same step as OrientRenderInput, with a count: the one call that the live frames take once the reduction knows each side's count.
inline void OrientRenderInput(render::BgrImage& image, QuarterTurns turns) { TurnImageInPlace(image, turns); }
}
