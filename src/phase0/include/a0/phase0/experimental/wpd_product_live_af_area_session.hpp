#pragma once
// The entrance of the move of the AF frame for the stage 3 session over the cameras of the product Agent: the row of each camera for the
// answer to `afArea`, and the reservation of one move for a MoveAfArea press. Read by the product Agent only in the build with the move of
// the AF frame (src/phase0/agent_live_focus/on_af). It builds no request, opens nothing and sends nothing: a move reaches a camera only as a
// reservation of its turn (ReserveAfArea), and the camera's worker sends it (wpd_product_live_af_area.hpp). It is not installed into the
// session here: the boundaries of the session take these functions in a later change.
//
// The click of the press is a pixel of the JPEG of a frame that the operator saw, named by its number and size. The Agent works out the
// place in the camera's own coordinate space from its record of that frame (the newest eight are kept): the number must be one of them, the
// size must be the size of that frame, the record must be younger than LiveAfBoundsMaxAge and its header must be usable. No number of the
// pipe reaches the camera's space as it is.
//
// Same as the focus entrance (wpd_product_live_focus_session.hpp): the session calls the entrances under its host lock, the same lock that
// admits a capture and a recording destination preparation, and a camera of a running session gives alias, mutex, frames and focus_mode
// (read under mutex) and FocusTurn(), and here also AfAreaView(), AfAreaFrameNumbered() and AfAreaRequested().
//
// Every sentence here is a sentence of the shared AF parts (live_af_area.hpp, live_af_area_operation.hpp) or of the focus entrance. A
// sentence the pipe does not allow is left out.
#include "a0/phase0/experimental/live_af_area.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_af_area.hpp"
#include "a0/phase0/experimental/wpd_product_live_af_area.hpp"
#include "a0/phase0/experimental/wpd_product_live_focus_session.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

namespace a0::phase0::experimental {
// The fields of a MoveAfArea press as the pipe carried them: the frame that was clicked, its size and the clicked pixel of its JPEG.
struct ProductLiveAfAreaClick {
    std::uint32_t frame{}, width{}, height{}, x{}, y{};
};

// The sentence as the pipe carries it, or nothing when the pipe does not allow it.
inline std::string ProductLiveAfAreaSentence(const std::wstring& text) {
    auto utf8 = LiveUtf8FromUtf16(text);
    return IsWpdAgentV3DisplayText(utf8, true) ? utf8 : std::string{};
}

// A rectangle of the picture, cut to the picture and given as pixels of the JPEG; nothing when no pixel of it lies inside.
inline std::optional<WpdAgentV3AfRect> ProductLiveAfAreaRect(const std::optional<LiveAfRect>& rect, unsigned width, unsigned height) {
    const auto cut = ProductLiveAfAreaClip(rect, width, height);
    if (!cut) return std::nullopt;
    return WpdAgentV3AfRect{static_cast<std::uint32_t>(cut->left), static_cast<std::uint32_t>(cut->top),
        static_cast<std::uint32_t>(cut->width), static_cast<std::uint32_t>(cut->height)};
}

// The frame of the newest picture as the answer names it: its number and size, or all three zero when there is none or it is out of range.
inline ProductLiveAfAreaFrame ProductLiveAfAreaUsableFrame(const std::optional<ProductLiveAfAreaFrame>& newest) {
    if (!newest || newest->number < 1 || newest->number > kWpdAgentV3MaxCounter || newest->width < 1 ||
        newest->width > kWpdAgentMaxFrameDimension || newest->height < 1 || newest->height > kWpdAgentMaxFrameDimension) {
        return ProductLiveAfAreaFrame{};
    }
    return *newest;
}

// The row of one camera from one snapshot of its turn and what the camera keeps. Empty snapshot: the camera is not in a running Live
// session. The reasons are the ones of the focus row and of the AF parts; the first that applies is given.
inline WpdAgentV3AfAreaCamera DescribeProductLiveAfArea(const std::string& alias, const std::optional<ProductLiveFocusSnapshot>& snapshot,
    const ProductLiveAfAreaKept& kept, DWORD mode, bool owns_writer_lease, ProductLiveFocusTurn::Clock::time_point now) {
    WpdAgentV3AfAreaCamera row;
    row.alias = alias;
    const auto frame = ProductLiveAfAreaUsableFrame(kept.newest);
    row.frame_number = static_cast<std::uint32_t>(frame.number);
    row.frame_width = frame.width;
    row.frame_height = frame.height;
    const bool has_frame = frame.number != 0;
    LiveAfState state;
    state.frame = kept.frame;
    state.frame_at = kept.frame_at;
    state.reject = kept.reject;
    state.request = kept.request;
    row.status = ProductLiveAfAreaSentence(LiveAfStatusText(state, now));
    const bool header_fresh = kept.frame && now >= kept.frame_at && now - kept.frame_at < LiveAfBoundsMaxAge;
    if (has_frame && kept.frame && header_fresh) {
        row.reported = ProductLiveAfAreaRect(LiveAfFrameInJpeg(*kept.frame, frame.width, frame.height), frame.width, frame.height);
        if (LiveAfRequestVisible(state, now)) {
            auto asked = *kept.frame;
            asked.center_x = static_cast<int>(kept.request->x);
            asked.center_y = static_cast<int>(kept.request->y);
            row.requested = ProductLiveAfAreaRect(LiveAfFrameInJpeg(asked, frame.width, frame.height), frame.width, frame.height);
        }
    }
    const bool moving = snapshot && snapshot->running && snapshot->af_area;
    if (moving) {
        row.line = ProductLiveAfAreaSentence(LiveAfRunningText());
    } else if (kept.result && kept.end && snapshot && snapshot->af_end == kept.end) {
        row.line = ProductLiveAfAreaSentence(LiveAfResultText(*kept.result));
    }
    std::string reason;
    if (!has_frame || !snapshot) {
        reason = kProductLiveFocusWaitingForFrame;
    } else if (snapshot->retired) {
        reason = ProductLiveAfAreaSentence(LiveAfResultText(LiveAfResult{LiveAfOutcome::Uncertain}));
        if (reason.empty()) reason = kProductLiveFocusWaitingForFrame;
    } else if (snapshot->running) {
        reason = kProductLiveFocusBusy;
    } else if (!snapshot->fresh || !header_fresh) {
        reason = kProductLiveFocusWaitingForFrame;
    } else if (!owns_writer_lease) {
        reason = kProductLiveFocusWriterUnknown;
    } else if (!kept.frame) {
        reason = ProductLiveAfAreaSentence(LiveAfHeaderUnknownText());
    } else {
        const auto admission = AdmitLiveFocusMode(LiveFocusAction::AutoFocus, mode);
        if (admission != LiveFocusAdmission::Allow) {
            reason = ProductLiveFocusSentence(LiveFocusText(LiveFocusAction::AutoFocus, {LiveFocusRefusalOf(admission)}));
        }
    }
    row.click_allowed = reason.empty();
    row.click_reason = reason;
    return row;
}

// The camera of `alias` in a running session: fn(camera, mode) with the session's lock held. False when there is none, or when it has not
// decoded a frame yet (as VisitProductLiveFocusCamera: a camera with a frame is an opened camera of the registered identity).
template<class Stage2, class Fn>
bool VisitProductLiveAfAreaCamera(Stage2& stage2, const std::string& alias, Fn&& fn) {
    bool found = false;
    (void)stage2.VisitRunningCameras([&](std::size_t, auto& camera) {
        if (found || camera.alias != alias) return;
        std::uint64_t frames{};
        DWORD mode{};
        {
            std::lock_guard lock(camera.mutex);
            frames = camera.frames;
            mode = camera.focus_mode;
        }
        if (frames == 0) return;
        found = true;
        fn(camera, mode);
    });
    return found;
}

// The row of `alias`: from the running camera, or, after a move whose result was not known stopped both cameras, from the cameras that
// stopped, until the end is acknowledged or a new Live view starts.
template<class Stage2>
WpdAgentV3AfAreaCamera ViewProductLiveAfArea(Stage2& stage2, const std::string& alias, bool owns_writer_lease) {
    const auto now = ProductLiveFocusTurn::Clock::now();
    std::optional<ProductLiveFocusSnapshot> snapshot;
    ProductLiveAfAreaKept kept;
    DWORD mode{0xffffffff};
    const bool running = VisitProductLiveAfAreaCamera(stage2, alias, [&](auto& camera, DWORD read_mode) {
        snapshot = camera.FocusTurn().View(now);
        kept = camera.AfAreaView();
        mode = read_mode;
    });
    if (!running) {
        (void)stage2.VisitPresentCameras([&](std::size_t, auto& camera) {
            if (snapshot || camera.alias != alias) return;
            const auto view = camera.FocusTurn().View(now);
            auto seen = camera.AfAreaView();
            if (view.retired && seen.end == ProductLiveAfAreaEnd::Uncertain) {
                snapshot = view;
                kept = std::move(seen);
            }
        });
    }
    return DescribeProductLiveAfArea(alias, snapshot, kept, mode, owns_writer_lease, now);
}

// One MoveAfArea press for the camera of `alias`: true when the move was reserved. The session judged the capture before it came here (a
// running capture refuses every press first). Nothing is sent here: the camera's worker runs the reservation between two frames.
template<class Stage2>
bool ReserveProductLiveAfArea(Stage2& stage2, const std::string& alias, const ProductLiveAfAreaClick& click, bool owns_writer_lease) {
    const auto now = ProductLiveFocusTurn::Clock::now();
    bool reserved = false;
    (void)VisitProductLiveAfAreaCamera(stage2, alias, [&](auto& camera, DWORD mode) {
        if (AdmitLiveFocusMode(LiveFocusAction::AutoFocus, mode) != LiveFocusAdmission::Allow) return;
        const auto spot = ProductLiveAfAreaSpotFromClick(camera.AfAreaFrameNumbered(click.frame), click.width, click.height, click.x, click.y, now);
        if (!spot) return;
        reserved = camera.FocusTurn().ReserveAfArea(*spot, false, !owns_writer_lease, now);
        if (reserved) {
            camera.AfAreaRequested(LiveAfPoint{static_cast<std::uint16_t>(spot->x), static_cast<std::uint16_t>(spot->y),
                static_cast<std::uint16_t>(spot->width), static_cast<std::uint16_t>(spot->height)}, now);
        }
    });
    return reserved;
}

// The row of the focus line of one camera while a move of the AF frame runs: the focus row's sentence for a running press would name AF,
// so the sentence of the move takes its place. Any other row is left as it is.
inline void ProductLiveAfAreaFocusRow(WpdAgentV3FocusRow& row, const std::optional<ProductLiveFocusSnapshot>& snapshot) {
    if (!snapshot || !snapshot->running || !snapshot->af_area || row.status != WpdAgentV3FocusStatus::Running) return;
    const auto text = ProductLiveAfAreaSentence(LiveAfRunningText());
    if (!text.empty()) row.text = text;
}
}
