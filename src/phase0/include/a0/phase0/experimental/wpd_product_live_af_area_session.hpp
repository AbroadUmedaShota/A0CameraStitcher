#pragma once
// The entrance of the move of the AF frame for the stage 3 session over the cameras of the product Agent: the row of each camera for the
// answer to `afArea`, and the reservation of one move for a MoveAfArea press. Read by the product Agent only in the build with the move of
// the AF frame (src/phase0/agent_live_focus/on_af). It builds no request, opens nothing and sends nothing: a move reaches a camera only as a
// reservation of its turn (ReserveAfArea), and the camera's worker sends it (wpd_product_live_af_area.hpp). It is not installed into the
// session here: the boundaries of the session take these functions in a later change.
//
// The click of the press is a pixel of the JPEG of a frame that the operator saw, with the size of that picture. The Agent works out the place
// in the camera's own coordinate space as the development window does: with the newest header of the camera at the moment of the click,
// whatever frame number the press names. The picture must be the size of that newest frame's JPEG and its header must be usable and younger
// than LiveAfBoundsMaxAge; otherwise the click is taken, nothing is sent, and the sentence of the shared flow is on the row of the camera.
// No number of the pipe reaches the camera's space as it is. The reading and the press are in wpd_product_live_af_area.hpp
// (ReserveProductLiveAfAreaOn), so that a camera-free test runs them on a camera.
//
// Same as the focus entrance (wpd_product_live_focus_session.hpp): the session calls the entrances under its host lock, the same lock that
// admits a capture and a recording destination preparation, and a camera of a running session gives alias, mutex, frames and focus_mode
// (read under mutex) and FocusTurn(), and here also AfAreaView(), AfAreaMark(), AfAreaUnmark() and AfAreaNotice().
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
    const bool moving = snapshot && snapshot->running && snapshot->af_area;
    LiveAfState state;
    state.frame = kept.frame;
    state.frame_at = kept.frame_at;
    state.reject = kept.reject;
    // The red mark is the development window's: shown while the move runs and after it was placed, and in no other case.
    if (ProductLiveAfAreaRequestShown(kept, moving)) state.request = kept.request;
    row.status = ProductLiveAfAreaSentence(LiveAfStatusText(state, now));
    const bool header_fresh = kept.frame && now >= kept.frame_at && now - kept.frame_at < LiveAfBoundsMaxAge;
    if (has_frame && kept.frame && header_fresh) {
        row.reported = ProductLiveAfAreaRect(LiveAfFrameInJpeg(*kept.frame, frame.width, frame.height), frame.width, frame.height);
        if (LiveAfRequestVisible(state, now)) {
            auto asked = *kept.frame;
            asked.center_x = static_cast<int>(state.request->x);
            asked.center_y = static_cast<int>(state.request->y);
            row.requested = ProductLiveAfAreaRect(LiveAfFrameInJpeg(asked, frame.width, frame.height), frame.width, frame.height);
        }
    }
    if (moving) {
        row.line = ProductLiveAfAreaSentence(LiveAfRunningText());
    } else if (!kept.notice.empty()) {
        // A click that was taken and sent nothing: the sentence that the development window shows for the same state.
        row.line = ProductLiveAfAreaSentence(kept.notice);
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

// One MoveAfArea press for the camera of `alias`. The session judged the capture before it came here (a running capture refuses every press
// first). Reserved: the move was reserved and the camera's worker runs it between two frames. NotSent: the click was taken, nothing is reserved
// or sent, and the sentence is on the camera's row (`line`). Refused: the click cannot be taken, or there is no such camera. Nothing is sent here.
template<class Stage2>
ProductLiveAfAreaPress ReserveProductLiveAfArea(Stage2& stage2, const std::string& alias, const ProductLiveAfAreaClick& click, bool owns_writer_lease) {
    const auto now = ProductLiveFocusTurn::Clock::now();
    auto press = ProductLiveAfAreaPress::Refused;
    (void)VisitProductLiveAfAreaCamera(stage2, alias, [&](auto& camera, DWORD mode) {
        press = ReserveProductLiveAfAreaOn(camera, mode, click, owns_writer_lease, now);
    });
    return press;
}

// The row of the focus line of one camera while a move of the AF frame runs: the focus row's sentence for a running press would name AF,
// so the sentence of the move takes its place. Any other row is left as it is.
inline void ProductLiveAfAreaFocusRow(WpdAgentV3FocusRow& row, const std::optional<ProductLiveFocusSnapshot>& snapshot) {
    if (!snapshot || !snapshot->running || !snapshot->af_area || row.status != WpdAgentV3FocusStatus::Running) return;
    const auto text = ProductLiveAfAreaSentence(LiveAfRunningText());
    if (!text.empty()) row.text = text;
}
}
