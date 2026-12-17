#pragma once
// The entrance of the move of both AF frames from one point of the merged picture (#442), for the stage 3 session over the cameras of the
// product Agent: the reservation of one press on the merged picture, and the answer to `afAreaJoined`. Read by the product Agent only in the
// build with that move (src/phase0/agent_live_focus/on_af_joined). It builds no request, opens nothing and sends nothing: a press reaches a
// camera only as the reservation that the per-camera entrance already makes (ReserveProductLiveAfAreaOn, wpd_product_live_af_area.hpp), once
// for each camera, and the camera's worker sends it. The reading and the sending of the move are those of wpd_product_live_af_area.hpp and
// wpd_product_live_af_area_camera.hpp, which this file does not change.
//
// A press names a pixel of the merged picture, the placement serial of that picture and its size. The Agent compares the serial and the size
// with the picture that is shown now (Stage 2's ShownCompositeGeometry) and takes the pixel only inside its own picture. When they differ the
// press is taken and sends nothing (the picture moved). Otherwise the point of each camera is worked out from the tables of the plan that
// picture was drawn with (live_composite_point.hpp): both points first, then one reservation for each camera in the order of hello. A camera
// that does not show the place is given the nearest place of the same row that it shows, or no move at all. A reservation that one camera
// takes is not undone when the other does not; the press is refused only when no camera took it and none answered it.
//
// The record of the last press (the pixel, the serial, the time, what each camera came to) is kept here. It is what the answer needs for the
// outline of the pressed place and for the sentences; the other outlines are the frames that the cameras report, written back into the merged picture.
//
// The session calls the entrances under its host lock, the same lock that admits a capture and a recording destination preparation. A camera
// of a running session gives alias, mutex, frames and focus_mode and FocusTurn(), AfAreaView(), AfAreaMark(), AfAreaUnmark() and AfAreaNotice().
// No number of the pipe is a place in a camera: the pixel is checked against the picture the Agent holds, and the camera's own reading
// (ProductLiveAfAreaReadClick) checks the size of its own newest frame again.
#include "a0/phase0/experimental/live_af_area.hpp"
#include "a0/phase0/experimental/live_composite_point.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_af_area_joined.hpp"
#include "a0/phase0/experimental/wpd_product_live_af_area_session.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace a0::phase0::experimental {
// What one camera came to for one press on the merged picture.
//   NotTried: not looked at yet. Reserved: its move is reserved. NotSent: the camera took the click and sent nothing (its own sentence).
//   Refused: the camera cannot take a move now (its row says why). NotShown: the camera does not show this place or any place of its row.
//   Changed: the camera's picture is not the size that the merged picture was drawn from.
enum class ProductLiveAfAreaJoinedOutcome { NotTried, Reserved, NotSent, Refused, NotShown, Changed };

struct ProductLiveAfAreaJoinedCameraRecord {
    ProductLiveAfAreaJoinedOutcome outcome{ProductLiveAfAreaJoinedOutcome::NotTried};
    // Whether the camera shows the pixel itself or the nearest one of its row (the sentence says so).
    LiveCompositePointKind point{LiveCompositePointKind::OutsidePicture};
};

// The last press on the merged picture. `moved`: the press named a picture that is not the one shown, so nothing was reserved.
// `at` is the time that every reservation of this press was made with (the turns keep it as the time of their press).
struct ProductLiveAfAreaJoinedRecord {
    bool valid{};
    bool moved{};
    std::uint32_t x{}, y{}, width{}, height{};
    std::uint64_t placement_serial{};
    ProductLiveFocusTurn::Clock::time_point at{};
    std::array<ProductLiveAfAreaJoinedCameraRecord, 2> cameras;
};

// The fields of a press on the merged picture as the pipe carried them.
struct ProductLiveAfAreaJoinedClick {
    std::uint32_t frame{};
    std::uint64_t serial{};
    std::uint32_t width{}, height{}, x{}, y{};
};

// The picture that is shown now, with what its pixels mean.
struct ProductLiveAfAreaJoinedShown {
    std::uint32_t frame_number{}, placement_serial{}, width{}, height{};
    LiveCompositeGeometry geometry;
};

// What the entrances of one Agent share: the record of the last press.
struct ProductLiveAfAreaJoinedState {
    std::mutex mutex;
    ProductLiveAfAreaJoinedRecord record;
};

// The sentence of the merged picture's hint (the answer to `afArea` and to `afAreaJoined` carry it) as the pipe carries it.
inline std::string ProductLiveAfAreaJoinedMergedHint() {
    return ProductLiveAfAreaSentence(LiveAfJoinedHintText());
}

// The picture that is shown now and its tables, or nothing when none is shown or its plan draws no tables. A Stage 2 session without a
// shown geometry (a camera-free one) gives nothing.
template<class Stage2>
std::optional<ProductLiveAfAreaJoinedShown> ProductLiveAfAreaJoinedShownOf(Stage2& stage2) {
    if constexpr (requires { stage2.ShownCompositeGeometry(); }) {
        const auto shown = stage2.ShownCompositeGeometry();
        if (!shown || !shown->plan) return std::nullopt;
        auto geometry = LiveCompositeGeometryOf(*shown->plan, shown->placement);
        if (!geometry || shown->width != geometry->output_width || shown->height != geometry->output_height) return std::nullopt;
        return ProductLiveAfAreaJoinedShown{shown->frame_number, shown->placement_serial, shown->width, shown->height, std::move(*geometry)};
    } else {
        return std::nullopt;
    }
}

// The camera of the side `index` of the picture (0 the one drawn at the left, 1 the one at the right): visit(index, fn) calls fn(camera, mode) as
// VisitProductLiveAfAreaCamera does, and says whether it found the camera. The alias of a side comes from the placement of the picture
// (AliasAt); it must be one of `aliases` (the order of hello). With the camera A at the left this is aliases[index], as before.
template<class Stage2>
auto ProductLiveAfAreaJoinedVisitor(Stage2& stage2, const std::vector<std::string>& aliases,
    const a0::m2::experimental::RigPlacement& placement = {}) {
    return [&stage2, &aliases, placement](std::size_t index, auto&& fn) -> bool {
        if (index >= aliases.size() || index > 1) return false;
        const std::string alias(a0::m2::experimental::AliasAt(placement, a0::m2::experimental::SideOfSlot(index)));
        if (std::ranges::find(aliases, alias) == aliases.end()) return false;
        return VisitProductLiveAfAreaCamera(stage2, alias, fn);
    };
}

// The side of the picture that the camera `alias` stands on, as an index (0 the left, 1 the right). A name that is not a rig camera keeps the
// index of its row (the order of hello).
[[nodiscard]] inline std::size_t ProductLiveAfAreaJoinedSideIndex(const a0::m2::experimental::RigPlacement& placement,
    std::string_view alias, std::size_t row_index) {
    const auto body = a0::m2::experimental::RigBodyOfAlias(alias);
    if (!body || !a0::m2::experimental::IsValidPlacement(placement)) return row_index;
    return a0::m2::experimental::SlotOf(a0::m2::experimental::SideOf(placement, *body));
}

// One press on the merged picture. `visit(index, fn)` gives the camera of that index (0 is the one drawn at the left, 1 the one at the right).
// Reserved: at least one camera's move is reserved. NotSent: nothing is reserved, and the press was taken and answered by a sentence (the
// picture moved, a camera does not show the place, or a camera's own click said so). Refused: no camera took it and none answered it.
// `next` is filled for every result; the caller keeps it unless the press was refused. Nothing is sent here, and each camera is asked once.
template<class Visit>
ProductLiveAfAreaPress ReserveProductLiveAfAreaJoinedCore(Visit&& visit, const ProductLiveAfAreaJoinedShown& shown,
    const ProductLiveAfAreaJoinedClick& click, bool owns_writer_lease, ProductLiveFocusTurn::Clock::time_point now,
    ProductLiveAfAreaJoinedRecord& next) {
    using Outcome = ProductLiveAfAreaJoinedOutcome;
    next = ProductLiveAfAreaJoinedRecord{};
    if (!owns_writer_lease) return ProductLiveAfAreaPress::Refused;
    // A pixel outside the picture that the press itself names cannot be taken.
    if (click.width < 1 || click.height < 1 || click.x >= click.width || click.y >= click.height) return ProductLiveAfAreaPress::Refused;
    next.valid = true;
    next.x = click.x;
    next.y = click.y;
    next.width = click.width;
    next.height = click.height;
    next.placement_serial = click.serial;
    next.at = now;
    // The picture that was pressed is not the one that is shown: taken, and nothing is sent.
    if (click.width != shown.width || click.height != shown.height || click.serial != shown.placement_serial) {
        next.moved = true;
        return ProductLiveAfAreaPress::NotSent;
    }
    struct Look {
        std::optional<ProductLiveAfAreaFrame> newest;
        LiveCompositeJpegPoint point;
    };
    std::array<Look, 2> look;
    // Both points are worked out before any camera is asked.
    for (std::size_t index = 0; index < 2; ++index) {
        const bool found = visit(index, [&](auto& camera, DWORD) { look[index].newest = camera.AfAreaView().newest; });
        const auto& newest = look[index].newest;
        if (!found || !newest || newest->width < 1 || newest->height < 1) {
            next.cameras[index].outcome = Outcome::Refused;
            continue;
        }
        look[index].point = LiveCompositeToJpeg(shown.geometry, index == 0 ? LiveCompositeSide::First : LiveCompositeSide::Second,
            click.x, click.y, newest->width, newest->height);
        next.cameras[index].point = look[index].point.kind;
        switch (look[index].point.kind) {
        case LiveCompositePointKind::Shown:
        case LiveCompositePointKind::Edge: break;
        case LiveCompositePointKind::NotShown: next.cameras[index].outcome = Outcome::NotShown; break;
        case LiveCompositePointKind::SizeDiffers: next.cameras[index].outcome = Outcome::Changed; break;
        case LiveCompositePointKind::OutsidePicture: next.cameras[index].outcome = Outcome::Refused; break;
        }
    }
    // One reservation for each camera that has a point, in the order of hello. One that is taken is not undone when the next is not.
    for (std::size_t index = 0; index < 2; ++index) {
        if (next.cameras[index].outcome != Outcome::NotTried) continue;
        const auto& newest = *look[index].newest;
        const ProductLiveAfAreaClick camera_click{static_cast<std::uint32_t>(newest.number), newest.width, newest.height,
            look[index].point.x, look[index].point.y};
        auto pressed = ProductLiveAfAreaPress::Refused;
        (void)visit(index, [&](auto& camera, DWORD mode) {
            pressed = ReserveProductLiveAfAreaOn(camera, mode, camera_click, owns_writer_lease, now);
        });
        switch (pressed) {
        case ProductLiveAfAreaPress::Reserved: next.cameras[index].outcome = Outcome::Reserved; break;
        case ProductLiveAfAreaPress::NotSent: next.cameras[index].outcome = Outcome::NotSent; break;
        case ProductLiveAfAreaPress::Refused: next.cameras[index].outcome = Outcome::Refused; break;
        }
    }
    bool answered = false;
    for (const auto& camera : next.cameras) {
        if (camera.outcome == Outcome::Reserved) return ProductLiveAfAreaPress::Reserved;
        if (camera.outcome == Outcome::NotSent || camera.outcome == Outcome::NotShown || camera.outcome == Outcome::Changed) answered = true;
    }
    return answered ? ProductLiveAfAreaPress::NotSent : ProductLiveAfAreaPress::Refused;
}

// The sentence of one camera's part of the last press, or nothing: the camera that was given the nearest place of its row or none at all.
inline std::wstring ProductLiveAfAreaJoinedNote(const ProductLiveAfAreaJoinedCameraRecord& camera, std::size_t index) {
    using Outcome = ProductLiveAfAreaJoinedOutcome;
    switch (camera.outcome) {
    case Outcome::NotShown: return LiveAfJoinedNotShownText(index != 0);
    case Outcome::Changed: return LiveAfJoinedMovedText();
    case Outcome::Reserved:
    case Outcome::NotSent:
        if (camera.point == LiveCompositePointKind::Edge) return LiveAfJoinedEdgeText(index != 0);
        break;
    case Outcome::NotTried:
    case Outcome::Refused: break;
    }
    return {};
}

// The rectangle of a camera's frame (pixels of its JPEG) as a rectangle of the merged picture, or nothing.
inline std::optional<WpdAgentV3AfRect> ProductLiveAfAreaJoinedRect(const ProductLiveAfAreaJoinedShown& shown, std::size_t index,
    const WpdAgentV3AfAreaCamera& row) {
    if (!row.reported || row.frame_width < 1 || row.frame_height < 1) return std::nullopt;
    // `index` is the row of the camera (the order of hello); its side comes from the placement of the picture.
    const std::size_t side = ProductLiveAfAreaJoinedSideIndex(shown.geometry.placement, row.alias, index);
    const auto rect = LiveCompositeRectOfJpegRect(shown.geometry, side == 0 ? LiveCompositeSide::First : LiveCompositeSide::Second,
        row.reported->x, row.reported->y, row.reported->width, row.reported->height, row.frame_width, row.frame_height);
    if (!rect || rect->x + rect->width > shown.width || rect->y + rect->height > shown.height) return std::nullopt;
    return WpdAgentV3AfRect{rect->x, rect->y, rect->width, rect->height};
}

// The outline of the last press: a box around the pressed pixel, as large as the first reported frame (a small fixed fraction of the picture
// when there is none), cut to the picture. Nothing when the record is not of the picture that is shown or has been shown for long enough.
inline std::optional<WpdAgentV3AfRect> ProductLiveAfAreaJoinedRequested(const ProductLiveAfAreaJoinedShown& shown,
    const ProductLiveAfAreaJoinedRecord& record, const std::vector<std::optional<WpdAgentV3AfRect>>& greens, ProductLiveFocusTurn::Clock::time_point now) {
    if (!record.valid || record.moved || record.placement_serial != shown.placement_serial || record.width != shown.width ||
        record.height != shown.height || now < record.at || now - record.at >= LiveAfRequestShown) return std::nullopt;
    std::uint32_t width = std::max<std::uint32_t>(4, std::min(shown.width, shown.height) / 20);
    std::uint32_t height = width;
    for (const auto& green : greens) {
        if (green) {
            width = green->width;
            height = green->height;
            break;
        }
    }
    const long long left = std::max<long long>(static_cast<long long>(record.x) - static_cast<long long>(width / 2), 0);
    const long long top = std::max<long long>(static_cast<long long>(record.y) - static_cast<long long>(height / 2), 0);
    const long long right = std::min<long long>(left + width, shown.width);
    const long long bottom = std::min<long long>(top + height, shown.height);
    if (right <= left || bottom <= top) return std::nullopt;
    return WpdAgentV3AfRect{static_cast<std::uint32_t>(left), static_cast<std::uint32_t>(top), static_cast<std::uint32_t>(right - left),
        static_cast<std::uint32_t>(bottom - top)};
}

// The whole answer to `afAreaJoined` from the rows that the per-camera view gives (ViewProductLiveAfArea), in the order of hello. `shown` is
// the picture that is shown now (nothing: the numbers are zero and no click is allowed). `hold_reason` is the session's reason that holds
// every camera back, as for `afArea`. The answer's `focus` is never allowed: the second press of a double click was withdrawn (#444) and the
// field stays so that the answer keeps its shape. `focus_marks`
// are the body's own focus mark of each row's header (ProductLiveAfAreaFocusMarkOf: nothing when the header is not usable or old), in the
// order of the rows; the screen colours the green outline by it. It is the body's report, not a statement about the picture.
inline WpdAgentV3AfAreaJoinedAnswer BuildProductLiveAfAreaJoinedAnswer(const std::vector<WpdAgentV3AfAreaCamera>& rows,
    const std::vector<std::optional<bool>>& focus_marks, const std::optional<ProductLiveAfAreaJoinedShown>& shown,
    const std::string& hold_reason, const ProductLiveAfAreaJoinedRecord& record,
    ProductLiveFocusTurn::Clock::time_point now) {
    WpdAgentV3AfAreaJoinedAnswer answer;
    if (shown) {
        answer.frame_number = shown->frame_number;
        answer.placement_serial = shown->placement_serial;
        answer.frame_width = shown->width;
        answer.frame_height = shown->height;
    }
    const bool note_shown = record.valid && now >= record.at && now - record.at < LiveAfRequestShown;
    std::vector<std::optional<WpdAgentV3AfRect>> greens;
    bool any_allowed = false;
    std::string first_reason;
    for (std::size_t index = 0; index < rows.size(); ++index) {
        const auto& row = rows[index];
        WpdAgentV3AfAreaJoinedCamera camera;
        camera.alias = row.alias;
        if (shown) camera.reported = ProductLiveAfAreaJoinedRect(*shown, index, row);
        // The record of the last press is kept by side (0 the left): the camera's own part of it is the one of the side it stands on.
        const std::size_t side = shown ? ProductLiveAfAreaJoinedSideIndex(shown->geometry.placement, row.alias, index) : index;
        greens.push_back(camera.reported);
        // A mark only goes with an outline that is shown: both come from the same header.
        if (camera.reported && index < focus_marks.size()) camera.focus_mark = focus_marks[index];
        camera.line = row.line;
        // The sentence of the press about this camera (it is not in the camera's own row): shown for as long as the red outline would be.
        if (note_shown && !record.moved && side < record.cameras.size()) {
            const auto note = ProductLiveAfAreaSentence(ProductLiveAfAreaJoinedNote(record.cameras[side], side));
            if (!note.empty()) camera.line = note;
        }
        camera.reason = row.click_allowed ? std::string{} : row.click_reason;
        if (!hold_reason.empty()) camera.reason = hold_reason;
        if (camera.reason.empty()) any_allowed = true;
        else if (first_reason.empty()) first_reason = camera.reason;
        answer.cameras.push_back(std::move(camera));
    }
    if (shown) answer.requested = ProductLiveAfAreaJoinedRequested(*shown, record, greens, now);
    answer.click.allowed = shown && any_allowed;
    if (!answer.click.allowed) {
        answer.click.reason = !hold_reason.empty() ? hold_reason : !shown ? std::string(kProductLiveFocusWaitingForFrame) : first_reason;
        if (answer.click.reason.empty()) answer.click.reason = std::string(kProductLiveFocusWaitingForFrame);
    }
    answer.focus.allowed = false;
    answer.focus.reason = ProductLiveAfAreaSentence(LiveAfJoinedNoFollowText());
    if (note_shown && record.moved) answer.line = ProductLiveAfAreaSentence(LiveAfJoinedMovedText());
    return answer;
}

// The whole answer from the running cameras: one row for each registered camera (ViewProductLiveAfArea), the picture that is shown now and
// the record of the last press.
template<class Stage2>
std::string BuildProductLiveAfAreaJoinedAnswerOf(Stage2& stage2, std::string_view request_id, const std::vector<std::string>& aliases,
    const std::string& hold_reason, bool owns_writer_lease, ProductLiveAfAreaJoinedState& state) {
    const auto now = ProductLiveFocusTurn::Clock::now();
    std::vector<WpdAgentV3AfAreaCamera> rows;
    std::vector<std::optional<bool>> marks;
    for (const auto& alias : aliases) {
        std::optional<bool> mark;
        rows.push_back(ViewProductLiveAfArea(stage2, alias, owns_writer_lease, &mark));
        marks.push_back(mark);
    }
    ProductLiveAfAreaJoinedRecord record;
    {
        std::lock_guard lock(state.mutex);
        record = state.record;
    }
    return BuildWpdAgentV3AfAreaJoinedResponse(request_id,
        BuildProductLiveAfAreaJoinedAnswer(rows, marks, ProductLiveAfAreaJoinedShownOf(stage2), hold_reason, record, now));
}

// One press on the merged picture for the session. The session judged the capture and the rest before it came here.
template<class Stage2>
ProductLiveAfAreaPress ReserveProductLiveAfAreaJoined(Stage2& stage2, const std::vector<std::string>& aliases,
    const ProductLiveAfAreaJoinedClick& click, bool owns_writer_lease, ProductLiveAfAreaJoinedState& state) {
    if (aliases.size() != 2) return ProductLiveAfAreaPress::Refused;
    const auto shown = ProductLiveAfAreaJoinedShownOf(stage2);
    if (!shown) return ProductLiveAfAreaPress::Refused;
    const auto now = ProductLiveFocusTurn::Clock::now();
    ProductLiveAfAreaJoinedRecord next;
    const auto press = ReserveProductLiveAfAreaJoinedCore(ProductLiveAfAreaJoinedVisitor(stage2, aliases, shown->geometry.placement), *shown,
        click, owns_writer_lease, now, next);
    if (press != ProductLiveAfAreaPress::Refused) {
        std::lock_guard lock(state.mutex);
        state.record = next;
    }
    return press;
}

// Gives the boundaries of the session the press on the merged picture and the answer to `afAreaJoined`, after the move of the AF frame
// (InstallProductLiveAfArea): the reservations are the ones of that entrance, so without it nothing is given. `owns_writer_lease` is the same
// lease word as the others (when it is false, or throws, no press is taken).
template<class Stage2>
void InstallProductLiveAfAreaJoined(WpdAgentStage3Boundaries<Stage2>& boundaries, std::function<bool()> owns_writer_lease) {
    if (!boundaries.af_area_answer || !boundaries.af_area_press) return;
    const auto owns = [owns_writer_lease] {
        try {
            return owns_writer_lease && owns_writer_lease();
        } catch (...) {
            return false;
        }
    };
    auto state = std::make_shared<ProductLiveAfAreaJoinedState>();
    boundaries.af_area_joined_answer = [state, owns](Stage2& stage2, std::string_view request_id, const std::vector<std::string>& aliases,
        const std::string& hold_reason) {
        return BuildProductLiveAfAreaJoinedAnswerOf(stage2, request_id, aliases, hold_reason, owns(), *state);
    };
    boundaries.af_area_joined_press = [state, owns](Stage2& stage2, const std::vector<std::string>& aliases, std::uint32_t seen_frame,
        std::uint64_t seen_serial, std::uint32_t width, std::uint32_t height, std::uint32_t x, std::uint32_t y) {
        const ProductLiveAfAreaJoinedClick click{seen_frame, seen_serial, width, height, x, y};
        switch (ReserveProductLiveAfAreaJoined(stage2, aliases, click, owns(), *state)) {
        case ProductLiveAfAreaPress::Reserved: return WpdAgentAfAreaPress::Reserved;
        case ProductLiveAfAreaPress::NotSent: return WpdAgentAfAreaPress::NotSent;
        case ProductLiveAfAreaPress::Refused: break;
        }
        return WpdAgentAfAreaPress::Refused;
    };
}
}
