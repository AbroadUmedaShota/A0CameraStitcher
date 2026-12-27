#pragma once
#include "a0/common/protocol_json.hpp"
#include "a0/m2/experimental/fixed_composite_profile_common.hpp"
#include "a0/m2/experimental/mount_orientation.hpp"
#include "a0/m2/experimental/quarter_turn.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace a0::m2::experimental {
// Where the two bodies sit and how each is turned (#463). Three words are kept apart everywhere:
//   body    CAM-A / CAM-B, the alias the registration gives a camera. Registration, identity, the live view's S, the lens, the hold
//           records, the settings writes, the shutter order (A then B), the original files and their names follow the body and never
//           the side.
//   side    left / right. The left is the reference and the right the target: the composite, the estimate, the seam, the hand arrows
//           and the left/right AF follow the side.
//   turns   QuarterTurns of each placed body (quarter_turn.hpp).
//
// Slots exist only inside the geometry. The members named camera_a / camera_b of the geometry (DocumentRenderParameters and the profile
// binding's parameters, MappedFixedSeamInput, recalibration::Inputs and MatCandidateInputs, the live maps and frames handed to the
// joined picture) are read as the reference (left) and the target (right) slots; their names do not change. Everything that is kept or
// that names a file stays in alias order with camera_a = CAM-A: the originals and their hashes (StillReviewRequest, SavedStillReview,
// RecalibrationJobRequest, the capture's pair), the profile's cameras.<alias>, the reports' inputs. A value of a body goes into its slot
// with ToSides; a value of a slot comes back with ToRegistered, and a writer of a record takes it as (alias, value) pairs from
// AliasValuesOfSlots. RegisteredIndexAt is the one function that ties a side to a body; nothing else decides it.
//
// Records. Every value that belongs to a camera (a matrix, a hash, a path, a residual, a reading) is written under that camera's alias
// in every placement. Which side each body is on is a separate member: v4's referenceCamera / targetCamera and mountQuarterTurns by
// alias, the profile's cameraOrder, the reports' rigLayout. A member that names a role (referenceCamera, targetCamera) takes the alias
// of the body on that side. A reader keeps its alias and folder-name checks and also checks that the placement's two aliases are the
// inputs' two aliases (IsAliasPermutation).
//
// Who may read the placement. The placement moves pictures and words, never a body, a file, a hash, a setting or a record of a body.
// Outside src/m2's geometry and record writers, only five places use it: (1) the live frames put in slots for the joined picture
// (ReadFrames), (2) the capture's frozen setup (CaptureSetupFromFrozenView), (3) the live table of the joined picture
// (live_composite_point.hpp), (4) the AF of the joined picture, (5) the left/right words. The files of the safety side (opening a body,
// the shutter order A then B, the approval record, the settings writes B then A, the capture of one camera, the absent body,
// still_pair, mat_tilt_board) never name this header or its types; a source test holds that.
//
// Today's placement is A left with both bodies turned alike by 0 or 2 (MountOrientation). For it every format, pixel, log line and
// fixture stays the same bytes: the readers and writers below choose the older form whenever it can say the placement.
//
// Definitions: the inline bodies are here. PlacementOfCondition and ReadFixedCompositeProfileBytesV3 are in rig_placement.cpp, and
// MakeProvisionalCondition in rig_placement_provisional.cpp (library a0_m2_fixed_composite_recalibration, beside CurrentMatricesOf and
// ProposeRasterForCameras). The layout record's format and parser are in rig_layout_record.cpp; its reader and its writer are the
// settings store's (record_store/agent_settings.hpp: ReadRigLayout, PublishRigLayoutExclusive), which read without following a
// reparse point and write through the store's exclusive publish.

// Declared, not included: fixed_composite_condition_v3.hpp includes this header for the condition's `placement` member.
struct FixedCompositeConditionV3;
struct LoadedFixedCompositeConditionV3;
namespace recalibration {
enum class SeamPlacement;
enum class RasterPlacement;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// Bodies and sides

inline constexpr std::string_view kRigCameraA = "CAM-A";
inline constexpr std::string_view kRigCameraB = "CAM-B";

// A body by its alias. The value is the registered index: the order of hello.cameras, of the state's rows and of the safety steps
// (shutter A then B, settings B then A), which never depends on the sides.
enum class RigBody : std::uint8_t { cam_a = 0, cam_b = 1 };

[[nodiscard]] constexpr std::string_view RigBodyAlias(RigBody body) {
    if (body == RigBody::cam_a) return kRigCameraA;
    if (body == RigBody::cam_b) return kRigCameraB;
    throw std::invalid_argument("unknown rig body");
}
[[nodiscard]] constexpr std::optional<RigBody> RigBodyOfAlias(std::string_view alias) noexcept {
    if (alias == kRigCameraA) return RigBody::cam_a;
    if (alias == kRigCameraB) return RigBody::cam_b;
    return std::nullopt;
}
[[nodiscard]] constexpr std::size_t RegisteredIndexOf(RigBody body) {
    if (body != RigBody::cam_a && body != RigBody::cam_b) throw std::invalid_argument("unknown rig body");
    return static_cast<std::size_t>(body);
}
[[nodiscard]] constexpr RigBody RigBodyAtRegisteredIndex(std::size_t index) {
    if (index == 0) return RigBody::cam_a;
    if (index == 1) return RigBody::cam_b;
    throw std::invalid_argument("registered index outside 0..1");
}
[[nodiscard]] constexpr RigBody OtherBody(RigBody body) {
    return RegisteredIndexOf(body) == 0 ? RigBody::cam_b : RigBody::cam_a;
}

// left is the reference (slot 0, m2's camera_a), right the target (slot 1, m2's camera_b).
enum class RigSide : std::uint8_t { left = 0, right = 1 };

[[nodiscard]] constexpr std::string_view RigSideName(RigSide side) {
    if (side == RigSide::left) return "left";
    if (side == RigSide::right) return "right";
    throw std::invalid_argument("unknown rig side");
}
[[nodiscard]] constexpr std::size_t SlotOf(RigSide side) {
    if (side != RigSide::left && side != RigSide::right) throw std::invalid_argument("unknown rig side");
    return static_cast<std::size_t>(side);
}
[[nodiscard]] constexpr RigSide SideOfSlot(std::size_t slot) {
    if (slot == 0) return RigSide::left;
    if (slot == 1) return RigSide::right;
    throw std::invalid_argument("slot outside 0..1");
}
[[nodiscard]] constexpr RigSide OtherSide(RigSide side) {
    return SlotOf(side) == 0 ? RigSide::right : RigSide::left;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The placement

struct PlacedCamera {
    RigBody body{RigBody::cam_a};
    QuarterTurns turns{};
    friend constexpr bool operator==(const PlacedCamera&, const PlacedCamera&) noexcept = default;
};
// The default value is today's placement with no turn: A left, B right, both 0.
struct RigPlacement {
    PlacedCamera left{RigBody::cam_a, QuarterTurns{}};
    PlacedCamera right{RigBody::cam_b, QuarterTurns{}};
    friend constexpr bool operator==(const RigPlacement&, const RigPlacement&) noexcept = default;
};

// Each body on exactly one side.
[[nodiscard]] constexpr bool IsValidPlacement(const RigPlacement& p) noexcept {
    const auto known = [](RigBody body) { return body == RigBody::cam_a || body == RigBody::cam_b; };
    return known(p.left.body) && known(p.right.body) && p.left.body != p.right.body;
}
constexpr void RequireValidPlacement(const RigPlacement& p) {
    if (p.left.body == p.right.body) throw std::invalid_argument("the placement names one camera on both sides");
    (void)RegisteredIndexOf(p.left.body);
    (void)RegisteredIndexOf(p.right.body);
}

// The one MountOrientation that both turns can be written as (both 0: normal, both 2: rotated-180), whatever the sides.
[[nodiscard]] constexpr std::optional<MountOrientation> UniformMountOrientation(const RigPlacement& p) noexcept {
    if (p.left.turns != p.right.turns) return std::nullopt;
    return MountOrientationOfTurns(p.left.turns);
}
// What condition v3, rig profile 2.0.0 and capture report v13 can say: A left and a UniformMountOrientation. Writers write the older
// form exactly for these placements, so today's bytes do not change.
[[nodiscard]] constexpr bool IsMountOrientationPlacement(const RigPlacement& p) noexcept {
    return IsValidPlacement(p) && p.left.body == RigBody::cam_a && UniformMountOrientation(p).has_value();
}
[[nodiscard]] constexpr RigPlacement PlacementOfMountOrientation(MountOrientation orientation) {
    const QuarterTurns turns = QuarterTurnsOf(orientation);
    return RigPlacement{PlacedCamera{RigBody::cam_a, turns}, PlacedCamera{RigBody::cam_b, turns}};
}

// Stage 1 (swap) carried only placements whose two bodies are turned alike by 0 or 2. Stage 2 (quarter turns) carries every valid
// placement: odd counts and counts that differ between the sides are read and written. The check itself is kept as it was, so that the
// readers of the condition, the layout record and the protocol keep one place that says what is carried.
inline constexpr bool kQuarterTurnPlacementsSupported = true;
[[nodiscard]] constexpr bool IsSupportedPlacement(const RigPlacement& p) noexcept {
    return IsValidPlacement(p) && (kQuarterTurnPlacementsSupported || UniformMountOrientation(p).has_value());
}

[[nodiscard]] constexpr const PlacedCamera& PlacedAt(const RigPlacement& p, RigSide side) {
    return SlotOf(side) == 0 ? p.left : p.right;
}
[[nodiscard]] constexpr RigBody BodyAt(const RigPlacement& p, RigSide side) { return PlacedAt(p, side).body; }
[[nodiscard]] constexpr QuarterTurns TurnsAt(const RigPlacement& p, RigSide side) { return PlacedAt(p, side).turns; }

// The one function that ties a side to a body: the registered index (hello order) of the body on `side`. Every re-slotting below and at
// the boundary calls it; no other code writes `index == 0 ? "CAM-A" : "CAM-B"` for a side. Throws for an invalid placement.
[[nodiscard]] constexpr std::size_t RegisteredIndexAt(const RigPlacement& p, RigSide side) {
    if (!IsValidPlacement(p)) throw std::invalid_argument("the placement names one camera on both sides");
    return RegisteredIndexOf(BodyAt(p, side));
}
[[nodiscard]] constexpr RigSide SideOf(const RigPlacement& p, RigBody body) {
    return RegisteredIndexAt(p, RigSide::left) == RegisteredIndexOf(body) ? RigSide::left : RigSide::right;
}
[[nodiscard]] constexpr QuarterTurns TurnsOf(const RigPlacement& p, RigBody body) { return TurnsAt(p, SideOf(p, body)); }
// The counts of the placement by side: {p.left.turns, p.right.turns}.
[[nodiscard]] constexpr SideTurns SideTurnsOf(const RigPlacement& p) noexcept { return SideTurns{p.left.turns, p.right.turns}; }
[[nodiscard]] constexpr std::string_view AliasAt(const RigPlacement& p, RigSide side) {
    return RigBodyAlias(RigBodyAtRegisteredIndex(RegisteredIndexAt(p, side)));
}

// A pair in registered order ([0] CAM-A, [1] CAM-B) into slot order ([0] left, [1] right), and back. T need not be default
// constructible (render::CameraProjection is not). For images pass pointers: `ToSides(p, std::array<const render::BgrImage*,2>{&a, &b})`.
template <class T>
[[nodiscard]] constexpr std::array<T, 2> ToSides(const RigPlacement& p, const std::array<T, 2>& registered) {
    return {registered[RegisteredIndexAt(p, RigSide::left)], registered[RegisteredIndexAt(p, RigSide::right)]};
}
template <class T>
[[nodiscard]] constexpr std::array<T, 2> ToRegistered(const RigPlacement& p, const std::array<T, 2>& sides) {
    return {sides[SlotOf(SideOf(p, RigBody::cam_a))], sides[SlotOf(SideOf(p, RigBody::cam_b))]};
}

// What a writer of a record takes: the value of each camera with its alias, in alias order ([0] CAM-A, [1] CAM-B). A writer writes
// RigBodyAlias(entry.body) as the key and never works out an alias from a position.
template <class T>
struct AliasValue {
    RigBody body{RigBody::cam_a};
    T value;
};
template <class T>
using AliasValues = std::array<AliasValue<T>, 2>;
// The one conversion from the geometry's slots to a record's (alias, value) pairs.
template <class T>
[[nodiscard]] constexpr AliasValues<T> AliasValuesOfSlots(const RigPlacement& p, const std::array<T, 2>& slots) {
    const std::array<T, 2> registered = ToRegistered(p, slots);
    return {AliasValue<T>{RigBody::cam_a, registered[0]}, AliasValue<T>{RigBody::cam_b, registered[1]}};
}
// Values already in alias order (the originals, their hashes) as (alias, value) pairs; no placement is needed.
template <class T>
[[nodiscard]] constexpr AliasValues<T> AliasValuesOfRegistered(const std::array<T, 2>& registered) {
    return {AliasValue<T>{RigBody::cam_a, registered[0]}, AliasValue<T>{RigBody::cam_b, registered[1]}};
}
// A reader's check: the placement's two aliases are the two aliases the inputs carry, in any order.
[[nodiscard]] constexpr bool IsAliasPermutation(const RigPlacement& p, std::string_view first, std::string_view second) noexcept {
    if (!IsValidPlacement(p)) return false;
    const auto a = RigBodyOfAlias(first);
    const auto b = RigBodyOfAlias(second);
    return a && b && *a != *b && (*a == p.left.body || *a == p.right.body) && (*b == p.left.body || *b == p.right.body);
}

// The presses. None of them sends anything to a body; each body keeps its own turns when the sides are swapped.
[[nodiscard]] constexpr RigPlacement SwapSides(const RigPlacement& p) {
    RequireValidPlacement(p);
    return RigPlacement{p.right, p.left};
}
[[nodiscard]] constexpr RigPlacement TurnCamera(const RigPlacement& p, RigBody body, TurnDirection direction) {
    RigPlacement turned = p;
    PlacedCamera& placed = SideOf(p, body) == RigSide::left ? turned.left : turned.right;
    placed.turns = placed.turns + StepOf(direction);
    return turned;
}
[[nodiscard]] constexpr RigPlacement TurnBoth(const RigPlacement& p, TurnDirection direction) {
    RequireValidPlacement(p);
    RigPlacement turned = p;
    turned.left.turns = turned.left.turns + StepOf(direction);
    turned.right.turns = turned.right.turns + StepOf(direction);
    return turned;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The placement as JSON (the value of "rigLayout" in capture report v14; the layout record holds the same two members at its top) and
// in logs. The protocol and the records call it rigLayout / rigLayoutSerial: "placement" is the confirmed position of #437 there.

// {"left":{"camera":"CAM-B","quarterTurns":0},"right":{"camera":"CAM-A","quarterTurns":0}}: no spaces, the members in this order.
[[nodiscard]] inline std::string RigPlacementJson(const RigPlacement& p) {
    RequireValidPlacement(p);
    const auto side = [](const PlacedCamera& c) {
        return "{\"camera\":\"" + std::string(RigBodyAlias(c.body)) + "\",\"quarterTurns\":" + std::to_string(c.turns.Count()) + "}";
    };
    return "{\"left\":" + side(p.left) + ",\"right\":" + side(p.right) + "}";
}

namespace rig_placement_detail {
using a0::common::protocol_json::JsonKind;
using a0::common::protocol_json::JsonValue;
inline const JsonValue& RequireMembers(const JsonValue& v, std::initializer_list<const char*> names, const char* what) {
    if (v.kind != JsonKind::object || v.object.size() != names.size())
        throw std::invalid_argument(std::string(what) + ": not an object with exactly the expected members");
    for (const char* name : names)
        if (v.object.find(name) == v.object.end()) throw std::invalid_argument(std::string(what) + ": missing member " + name);
    return v;
}
inline PlacedCamera PlacedCameraOfJson(const JsonValue& v) {
    RequireMembers(v, {"camera", "quarterTurns"}, "placement side");
    const JsonValue& camera = v.object.find("camera")->second;
    const JsonValue& turns = v.object.find("quarterTurns")->second;
    if (camera.kind != JsonKind::string) throw std::invalid_argument("placement side: camera is not a string");
    const auto body = RigBodyOfAlias(camera.string);
    if (!body) throw std::invalid_argument("placement side: camera is not CAM-A or CAM-B");
    // The lexeme itself: "0".."3" only, so that "2.0", "02" and "2e0" are refused.
    if (turns.kind != JsonKind::number || turns.string.size() != 1 || turns.string[0] < '0' || turns.string[0] > '3')
        throw std::invalid_argument("placement side: quarterTurns is not 0, 1, 2 or 3");
    return PlacedCamera{*body, QuarterTurns::Check(turns.string[0] - '0')};
}
}

// The two sides alone, for a document that holds "left" and "right" among its own members (the layout record). Same checks as below.
[[nodiscard]] inline RigPlacement RigPlacementOfSides(const a0::common::protocol_json::JsonValue& left,
    const a0::common::protocol_json::JsonValue& right) {
    RigPlacement p{rig_placement_detail::PlacedCameraOfJson(left), rig_placement_detail::PlacedCameraOfJson(right)};
    if (!IsValidPlacement(p)) throw std::invalid_argument("placement: one camera on both sides");
    return p;
}
// Strict reader of RigPlacementJson's value (already parsed by the caller's protocol_json parser): exactly the members above, the two
// aliases, each once, counts 0..3. It does not apply IsSupportedPlacement; the caller does. Throws std::invalid_argument.
[[nodiscard]] inline RigPlacement RigPlacementOfJson(const a0::common::protocol_json::JsonValue& value) {
    rig_placement_detail::RequireMembers(value, {"left", "right"}, "placement");
    return RigPlacementOfSides(value.object.find("left")->second, value.object.find("right")->second);
}

// "rig_left=CAM-B rig_left_turns=0 rig_right=CAM-A rig_right_turns=0": aliases and counts only (no device identifier, no path, no S).
// The agent and the calibration job write the placement with this one function.
[[nodiscard]] inline std::string RigLayoutLogFields(const RigPlacement& p) {
    RequireValidPlacement(p);
    return "rig_left=" + std::string(RigBodyAlias(p.left.body)) + " rig_left_turns=" + std::to_string(p.left.turns.Count()) +
           " rig_right=" + std::string(RigBodyAlias(p.right.body)) + " rig_right_turns=" + std::to_string(p.right.turns.Count());
}

// ---------------------------------------------------------------------------------------------------------------------------------
// Rig profile 2.0.0 / 2.1.0. The profile keeps the lens and the document-to-image matrix of each body under cameras.<alias>; only
// documentPlane.cameraOrder says which body is left. 2.1.0 is 2.0.0 with one more order, written only for it; 2.0.0 keeps its two
// orders. A profile whose version and order do not pair like this is refused, so that one placement has one fingerprint.

inline constexpr std::string_view kRigProfileSchemaVersion = "2.0.0";
inline constexpr std::string_view kRigProfileSchemaVersionBLeft = "2.1.0";
inline constexpr std::string_view kRigProfileCameraOrderALeft = "CAM-A-left-CAM-B-right";
inline constexpr std::string_view kRigProfileCameraOrderATop = "CAM-A-top-CAM-B-bottom";
inline constexpr std::string_view kRigProfileCameraOrderBLeft = "CAM-B-left-CAM-A-right";

[[nodiscard]] constexpr std::string_view ProfileCameraOrderFor(const RigPlacement& p) {
    return BodyAt(p, RigSide::left) == RigBody::cam_a ? kRigProfileCameraOrderALeft : kRigProfileCameraOrderBLeft;
}
// The version that a profile with this order is written as; nullopt for an unknown order.
[[nodiscard]] constexpr std::optional<std::string_view> ProfileSchemaVersionFor(std::string_view camera_order) noexcept {
    if (camera_order == kRigProfileCameraOrderALeft || camera_order == kRigProfileCameraOrderATop) return kRigProfileSchemaVersion;
    if (camera_order == kRigProfileCameraOrderBLeft) return kRigProfileSchemaVersionBLeft;
    return std::nullopt;
}
// The body on the left for a left/right order; nullopt for the top/bottom order and for an unknown one.
[[nodiscard]] constexpr std::optional<RigBody> LeftBodyOfProfileCameraOrder(std::string_view camera_order) noexcept {
    if (camera_order == kRigProfileCameraOrderALeft) return RigBody::cam_a;
    if (camera_order == kRigProfileCameraOrderBLeft) return RigBody::cam_b;
    return std::nullopt;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The condition (v3 / v4)
//
// FixedCompositeConditionV3 gets `std::optional<RigPlacement> placement` beside `orientation`, and FixedCompositeV3Request the same.
//   nullopt  the placement is PlacementOfMountOrientation(orientation): the record is written as v3, as today.
//   set      the placement is not IsMountOrientationPlacement: the record is written as a0.fixed-composite-condition.v4
//            (referenceCamera, targetCamera, mountQuarterTurns; no mountOrientation). Validation refuses a set placement that
//            IsMountOrientationPlacement accepts (one form per placement) and one that IsSupportedPlacement refuses. `orientation`
//            must be UniformMountOrientation(*placement) when that is set and normal when it is not (odd counts, or counts that
//            differ), so that one placement has one record and one hash. The counts are read with SideTurnsOfCondition, never from
//            `orientation` of a v4 record.

// The placement a record describes: `placement` when set, otherwise PlacementOfMountOrientation(orientation).
[[nodiscard]] RigPlacement PlacementOfCondition(const FixedCompositeConditionV3& condition);
// The counts the condition was calibrated with, by side: SideTurnsOf(PlacementOfCondition(condition)). Defined in rig_placement.cpp.
[[nodiscard]] SideTurns SideTurnsOfCondition(const FixedCompositeConditionV3& condition);

// The camera after its body is turned about its optical axis by `delta` quarter turns. The lens (intrinsics, distortion) is fixed to the
// body and does not change, and neither does the stored size of its image; only document_to_image becomes K * R(delta) * inverse(K) * H,
// scaled so that h22 = 1. R(delta) acts on the normalized (undistorted) coordinates as UnturnVector does. delta = 0 returns the camera
// bit for bit. The sign: for fx = fy and no distortion, for every document point d,
//   project(result, d) - c == UnturnVector(project(camera, d) - c, delta)      (c: the principal point)
// so that the upright view after the count grows by delta is the upright view before. With fx != fy and a radial distortion the same
// holds for the normalized coordinates ((pixel - c) / f, per axis). QuarterTurnPixelMatrix is not used: it turns pixel indices about
// the image's centre, and it does not commute with the lens.
[[nodiscard]] inline render::CameraProjection TurnCameraAboutPrincipalPoint(const render::CameraProjection& camera, QuarterTurns delta) {
    if (delta.Count() == 0) return camera;
    const double fx = camera.intrinsics.fx_pixels;
    const double fy = camera.intrinsics.fy_pixels;
    const double cx = camera.intrinsics.cx_pixels;
    const double cy = camera.intrinsics.cy_pixels;
    if (!(fx > 0) || !(fy > 0)) throw std::invalid_argument("turn of a camera: the focal lengths are not positive");
    // R(delta) on the normalized coordinates: UnturnVector(n, delta) = TurnVector(n, delta.Inverse()). Written as the 2x2 matrix
    // [r00 r01; r10 r11] of TurnVector for the inverse count, then K_lin * R * inverse(K_lin) with K_lin = diag(fx, fy).
    const render::Point ex = UnturnVector(render::Point{1.0, 0.0}, delta);
    const render::Point ey = UnturnVector(render::Point{0.0, 1.0}, delta);
    const double a00 = ex.x;
    const double a01 = ey.x * fx / fy;
    const double a10 = ex.y * fy / fx;
    const double a11 = ey.y;
    // u' = cx + a00 (u - cx) + a01 (v - cy), v' = cy + a10 (u - cx) + a11 (v - cy), applied to the rows of the homography (the third
    // row, the projective denominator, is kept as it is).
    const auto& h = camera.document_to_image;
    render::Matrix3 turned{};
    for (int j = 0; j < 3; ++j) {
        const double du = h[0 + j] - cx * h[6 + j];
        const double dv = h[3 + j] - cy * h[6 + j];
        turned[0 + j] = cx * h[6 + j] + a00 * du + a01 * dv;
        turned[3 + j] = cy * h[6 + j] + a10 * du + a11 * dv;
        turned[6 + j] = h[6 + j];
    }
    const double scale = turned[8];
    if (!(scale != 0.0) || scale != scale) throw std::invalid_argument("turn of a camera: the homography has h22 = 0");
    if (scale != 1.0) {
        for (double& value : turned) value /= scale;
        turned[8] = 1.0;
    }
    return render::CameraProjection(camera.intrinsics, camera.distortion, turned);
}

// The bytes of the profile a v3/v4 record names: <settings_folder>/<source.profile_file>, at most kMaximumFixedCompositeProfileBytes, with
// the record's SHA-256. Reads only; never follows a reparse point. Throws FixedCompositeProfileError (missing, differs).
[[nodiscard]] std::string ReadFixedCompositeProfileBytesV3(const std::filesystem::path& settings_folder, const FixedCompositeConditionV3& condition,
    const FixedCompositeSha256& hash);

// ---------------------------------------------------------------------------------------------------------------------------------
// The provisional condition: the revision in force N carried over to another placement, in memory only. It is a starting point of
// computation and of drawing, never a revision: it is not written, it is never the parent of a revision and never a candidate. The
// revision that one calibration in the new placement writes is N+1 whose parent is N, the file on disk, checked by its hash.
//
// For each side of `placement`:
//   lens    the intrinsics and distortion of the body now on that side (N's profile, cameras.<alias>);
//   pose    the document-to-image matrix that N had on that side, with N's base pose baked into the target as CurrentMatricesOf does,
//           carried to the new body's intrinsics: H = K_new * inverse(K_old) * H_old, scaled so that h22 = 1;
//   turns   the difference of the side's count from N's, delta = TurnsAt(placement, side) - TurnsAt(PlacementOfCondition(N), side): the
//           carried camera is turned about its principal point by delta (TurnCameraAboutPrincipalPoint), so the whole matrix is
//           H = K_new * R(delta) * inverse(K_old) * H_old, scaled so that h22 = 1. The lens and the stored size of the image do not
//           change. delta = 0 leaves the carried matrix as it is, so a swap alone gives the bytes it gave in stage 1.
// The raster and the seam column are decided again from these two cameras with the calibration's own placement rules
// (ProposeRasterForCameras with `raster`; `seam` band_center: FixedCompositeProvisionalSeamColumn, keep_previous: N's column). The base
// pose is zero. created_utc, the revision block, the policy, registration, seam gate and revision rules are N's, so the result depends
// only on the inputs: the same N, profile bytes and placement give the same bytes.
// The profile is N's profile text with the two matrices (under their own aliases), cameraOrder and schemaVersion set for the placement
// (ProfileCameraOrderFor, ProfileSchemaVersionFor) and nothing else changed; its file name is FixedCompositeProfileFileName of its
// SHA-256. It is never written.

enum class ProvisionalRefusal {
    turn_not_supported,   // stage 1 only (a side's count differed from N's); no longer returned, the code is kept for old logs
    uncovered,            // the raster or the seam cannot be made for the two cameras (RecalibrationRefused, no overlap band)
    invalid,              // the record or the profile made does not pass ValidateFixedCompositeConditionV3 / BindFixedCompositeProfileV3
};
[[nodiscard]] constexpr std::string_view ProvisionalRefusalCode(ProvisionalRefusal refusal) {
    if (refusal == ProvisionalRefusal::turn_not_supported) return "turn-not-supported";
    if (refusal == ProvisionalRefusal::uncovered) return "uncovered";
    if (refusal == ProvisionalRefusal::invalid) return "invalid";
    throw std::invalid_argument("unknown provisional refusal");
}

struct ProvisionalCondition {
    // condition.placement is set unless the placement is IsMountOrientationPlacement; file_sha256 is provisional_sha256; profile is
    // the binding of profile_bytes.
    std::shared_ptr<const LoadedFixedCompositeConditionV3> loaded;
    std::string profile_bytes;
    std::string parent_sha256;        // N's file SHA-256: what a calibration in this placement names as the parent, after reading N again
    std::string provisional_sha256;   // SHA-256 of FormatFixedCompositeConditionV3(condition) + "\n": the identity reports quote
};
struct ProvisionalOutcome {
    std::optional<ProvisionalCondition> condition;   // set exactly when refusal is not
    std::optional<ProvisionalRefusal> refusal;
    std::string detail;                              // ASCII, for one log line: no path, no full hash
};
// Throws std::invalid_argument only for a programming error: no hash provider, an invalid placement, or a placement equal to
// PlacementOfCondition(in_force.condition) (the caller uses N itself). Every other failure is a refusal.
// The range follows N's with the calibration's own rules. When that range leaves the sheet further than N does (a revision whose range was
// decided anew reaches as far as its own cameras saw, and the cameras of another placement see a little further at one edge) and the rules are
// the calibration's own (recalibration::RasterMayBeDecidedAnew), the range is decided anew from the carried cameras instead of refusing with
// "profile-over-raster" (#470). The other refusals are as they were.
[[nodiscard]] ProvisionalOutcome MakeProvisionalCondition(const LoadedFixedCompositeConditionV3& in_force, std::string_view in_force_profile_bytes,
    const RigPlacement& placement, recalibration::RasterPlacement raster, recalibration::SeamPlacement seam, const FixedCompositeSha256& hash);

// The provisional condition that the live view and a capture draw with (#470). When the range is one that is decided anew
// (recalibration::RasterIsDecidedAnew: the calibration's own placement rules and a camera turned by an odd number of quarter turns, in
// `placement` or against N), the raster is the largest range that the two carried cameras cover the way the creation check asks
// (recalibration::ProposeRasterAnewForCameras) and the seam the middle of its band: a camera turned a quarter sees a range of another
// shape, which N's rows cannot follow. When that range cannot be decided, and for every other placement, the result is
// MakeProvisionalCondition's, byte for byte. The calibration's own start stays MakeProvisionalCondition. Throws as it does.
[[nodiscard]] ProvisionalOutcome MakeProvisionalConditionForView(const LoadedFixedCompositeConditionV3& in_force, std::string_view in_force_profile_bytes,
    const RigPlacement& placement, recalibration::RasterPlacement raster, recalibration::SeamPlacement seam, const FixedCompositeSha256& hash);

// A provisional condition made again from the photographs of the drawing, for a placement that MakeProvisionalCondition refused.
struct ProvisionalFromDrawing {
    ProvisionalOutcome outcome;    // the provisional condition, or the refusal (its detail is one ASCII line: no path, no full hash)
    bool wide_ran{};               // the wide search ran on the pictures of the drawing
    bool wide_determined{};        // and it fixed a position
    std::string wide_reason;       // the search's reason when it did not (WideStart::reason); empty when it did
    unsigned wide_tiles{};         // the tiles the search agreed on
    double left_trim_mm{};         // how far the left edge of the raster was pulled in; 0 when it was not
};
// How far inside the left camera's first seen column the left edge of the raster is put when it is pulled in. A provisional value.
inline constexpr double kProvisionalLeftMarginMm = 5.0;
// For a placement that MakeProvisionalCondition refused (the two covers carried from N leave a gap, or the left one does not see the left
// edge of the range), makes the provisional condition again from the two photographs of the drawing laid on the mat (`left_picture` and
// `right_picture` are in slot order, each in the body's own stored order): the wide search measures where the right camera is, the right
// camera is moved by that, the left edge of the raster is pulled in until the left camera sees it, and the seam moves with the edge.
// When N's range cannot be pulled in for the left camera, or the range that follows it leaves the sheet further than N does, and the rules
// are the calibration's own (recalibration::RasterMayBeDecidedAnew), the condition is made over the range decided anew from the left camera
// and the moved right camera (#470), in every placement; when the left edge could not be pulled in, left_trim_mm is how far that range's left
// edge is to the right of N's (0 when it is not).
// Writes nothing; the parent is still the revision on disk. Throws std::invalid_argument as MakeProvisionalCondition does, for a programming
// error only; every other failure is a refusal in `outcome`.
[[nodiscard]] ProvisionalFromDrawing MakeProvisionalConditionFromDrawing(const LoadedFixedCompositeConditionV3& in_force,
    std::string_view in_force_profile_bytes, const RigPlacement& placement, const render::BgrImage& left_picture,
    const render::BgrImage& right_picture, recalibration::RasterPlacement raster, recalibration::SeamPlacement seam, const FixedCompositeSha256& hash);

// Calibrated means the placement in force is exactly the condition's: both sides' bodies and both counts. Anything else draws with a
// provisional condition and shows the warning. The placement never changes a safety decision.
[[nodiscard]] constexpr bool IsCalibratedPlacement(const RigPlacement& in_force, const RigPlacement& of_condition) noexcept {
    return in_force == of_condition;
}

// The code with which the calibration refuses when the placement is not the one it may write for (a job finding and a stop of the
// confirmation alike).
inline constexpr std::string_view kPlacementChangedCode = "placement-changed";
// Only the mat path may write a revision whose placement differs from its parent's: it measures both cameras from the two pairs it
// has just taken. The path of one pair (ProposeRecalibration, which rewrites the target's block alone) runs only when the placement
// in force is the condition's and is one of today's placements; otherwise it refuses with kPlacementChangedCode. Today's placements are
// read as IsMountOrientationPlacement (A left, both 0 or both 2), because the path of one pair already serves both today.
[[nodiscard]] constexpr bool OnePairRecalibrationAllowed(const RigPlacement& in_force, const RigPlacement& of_condition) noexcept {
    return IsCalibratedPlacement(in_force, of_condition) && IsMountOrientationPlacement(in_force);
}

// ---------------------------------------------------------------------------------------------------------------------------------
// What a composite was made with, for the capture report. StillReviewRequest and SavedStillReview get
// `std::optional<CompositePlacement> placement`; absent means PlacementOfCondition of the condition used, not provisional, and the
// layout record read. The capture's setup freezes it when the shutter is asked for; a remake uses the one in the report.

struct CompositePlacement {
    RigPlacement placement;
    bool provisional{false};
    std::optional<std::string> parent_condition_sha256;   // set exactly when provisional
    bool layout_record_unreadable{false};                 // the layout record could not be read when the agent started
    friend bool operator==(const CompositePlacement&, const CompositePlacement&) = default;
};
// The report is v13, as today, when this is false. When true it is v14: v13 with, in the place of "mountOrientation" (after
// "previewGeometry"), "rigLayout" (RigPlacementJson), "provisionalCondition" (bool), "parentConditionSha256" (string or null) and
// "rigLayoutRecordUnreadable" (bool). The inputs stay in alias order.
[[nodiscard]] inline bool NeedsPlacementInReport(const std::optional<CompositePlacement>& composite) {
    return composite &&
           (composite->provisional || composite->layout_record_unreadable || !IsMountOrientationPlacement(composite->placement));
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The layout record: the fourth kind of file the camera agent may write in the settings folder (record_store/agent_settings.hpp,
// PublishRigLayoutExclusive, the only writer). Kept apart from wpd-fixed-composite-revisions, whose reader refuses a chain with any
// other file in it.
//
// Written only when a person's press of SwapSides, TurnCamera or TurnBoth was accepted: one press, one new numbered file, exclusive,
// never replaced, never removed; number 1 or the next after an existing one. Never written while dragging, at a start or by a
// calibration. <settings>/wpd-rig-layouts/l000001.json ... l999999.json, at most kMaximumRigLayoutRecordBytes, the canonical text of
// FormatRigLayoutRecord plus "\n", and nothing else in it (no calibration mark, no revision number or hash, no path, no digest, no time,
// no machine or device name, no S):
//   {"schema":"a0.rig-layout.v1","sequence":2,"left":{"camera":"CAM-B","quarterTurns":0},"right":{"camera":"CAM-A","quarterTurns":0}}
// Reading at start (ReadRigLayout of the store): only the highest number; a partial file left by a failed write is skipped whatever its
// number. When the highest cannot be used, or a number below it is missing, or the folder holds any other name, the state is
// `unreadable`: the agent starts from the condition's placement
// and keeps screen text 5 up until a new record has been written, and the reports say so; capturing never stops for it. With no record
// the condition's placement is used; with no condition, the development mount file's count with A left.

inline constexpr std::string_view kRigLayoutRecordSchema = "a0.rig-layout.v1";
inline constexpr std::string_view kRigLayoutFolderName = "wpd-rig-layouts";
inline constexpr std::size_t kMaximumRigLayoutRecordBytes = 1024;
inline constexpr std::uint32_t kMaximumRigLayoutRecordNumber = 999999;

// "l" + six digits + ".json" for 1..999999; throws outside.
[[nodiscard]] inline std::string RigLayoutRecordFileName(std::uint32_t number) {
    if (number < 1 || number > kMaximumRigLayoutRecordNumber) throw std::invalid_argument("layout record number outside 1..999999");
    const std::string digits = std::to_string(number);
    return "l" + std::string(6 - digits.size(), '0') + digits + ".json";
}
// The number of a final record name (exactly the form above); nullopt for anything else, a partial included.
[[nodiscard]] inline std::optional<std::uint32_t> RigLayoutRecordNumberOf(std::string_view name) noexcept {
    if (name.size() != 12 || name[0] != 'l' || name.substr(7) != ".json") return std::nullopt;
    std::uint32_t number = 0;
    for (std::size_t i = 1; i < 7; ++i) {
        if (name[i] < '0' || name[i] > '9') return std::nullopt;
        number = number * 10 + static_cast<std::uint32_t>(name[i] - '0');
    }
    if (number < 1) return std::nullopt;
    return number;
}

struct RigLayoutRecord {
    std::uint32_t sequence{};   // 1..999999, equal to the number in the file name
    RigPlacement placement;
    friend bool operator==(const RigLayoutRecord&, const RigLayoutRecord&) = default;
};
// Canonical text, no trailing newline; throws std::invalid_argument for a record that ParseRigLayoutRecord would refuse. The writer
// parses its own text again before it publishes.
[[nodiscard]] std::string FormatRigLayoutRecord(const RigLayoutRecord& record);
// Strict, with the protocol_json parser over at most kMaximumRigLayoutRecordBytes: exactly schema, sequence, left and right (an unknown
// or a repeated member is refused), the schema above, sequence a plain whole number 1..999999, RigPlacementOfSides. It does not apply
// IsSupportedPlacement and does not compare the sequence with a file name (the reader does both). Throws std::invalid_argument.
[[nodiscard]] RigLayoutRecord ParseRigLayoutRecord(std::string_view text);

// What the store's reader found (its result carries the bytes of the highest record when `read`).
enum class RigLayoutRecordState { none, read, unreadable };
}
