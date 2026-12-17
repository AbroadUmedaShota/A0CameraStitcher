#pragma once
// The entrance of the move of the AF frame for the stage 3 session over the cameras of the product Agent: the row of each camera for the
// answer to `afArea`, and the reservation of one move for a MoveAfArea press. Read by the product Agent only in the build with the move of
// the AF frame (src/phase0/agent_live_focus/on_af). It builds no request, opens nothing and sends nothing: a move reaches a camera only as a
// reservation of its turn (ReserveAfArea), and the camera's worker sends it (wpd_product_live_af_area.hpp). InstallProductLiveAfArea gives
// the boundaries of the session the two functions of it (the whole answer to afArea, made here with BuildWpdAgentV3AfAreaResponse, and the
// press) and the focus row's sentence while a move runs. The session and the dispatcher read none of this file: they see only the bytes of
// the answer and the three words of WpdAgentAfAreaPress.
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
#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/phase0/experimental/live_af_area.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_af_area.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_af_area_marks.hpp"
#include "a0/phase0/experimental/wpd_product_live_af_area.hpp"
#include "a0/phase0/experimental/wpd_product_live_focus_session.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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

// The camera's own report of the focus mark (byte 48 of the header: "reported" or "not reported"; it is the body's report, not a statement
// that the picture is in focus), from the same header that gives the frame of the row: nothing when there is no header or it is older than
// LiveAfBoundsMaxAge.
inline std::optional<bool> ProductLiveAfAreaFocusMarkOf(const ProductLiveAfAreaKept& kept, ProductLiveFocusTurn::Clock::time_point now) {
    if (!kept.frame || now < kept.frame_at || now - kept.frame_at >= LiveAfBoundsMaxAge) return std::nullopt;
    return kept.frame->FocusReported();
}

// The entry of one camera in the answer to `afAreaMarks` (#442) from what the camera keeps: the focus mark of the header of its newest
// frame and the number of that frame, the number that the row of `afArea` gives for the same frame. Both are left empty (0 and null) when
// the camera has no usable newest frame or its header is not usable or older than LiveAfBoundsMaxAge, so a screen never colours a frame
// with a mark of another frame. It reads what the camera keeps and sends nothing.
inline WpdAgentV3AfAreaMarksCamera ProductLiveAfAreaMarksOf(const std::string& alias, const ProductLiveAfAreaKept& kept,
    ProductLiveFocusTurn::Clock::time_point now) {
    WpdAgentV3AfAreaMarksCamera entry;
    entry.alias = alias;
    const auto frame = ProductLiveAfAreaUsableFrame(kept.newest);
    const auto mark = ProductLiveAfAreaFocusMarkOf(kept, now);
    if (frame.number == 0 || !mark) return entry;
    entry.frame_number = static_cast<std::uint32_t>(frame.number);
    entry.focus_mark = mark;
    return entry;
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
    // A click that was taken and sent nothing: the sentence that the development window shows for the same state. The window keeps it until
    // another operation replaces it; here it is shown for LiveAfRequestShown from the click (as the red mark is), so that it can be read
    // and does not stay for ever, and the next click replaces it at once. Not tied to the newest header: that would take it away within one
    // frame of a click on a picture of another size.
    const bool notice_shown = !kept.notice.empty() && now >= kept.notice_at && now - kept.notice_at < LiveAfRequestShown;
    // A move that was reserved and dropped before it ran (a failed frame transfer, an expired deadline, no fresh frame): the turn says that it
    // was not sent, and the camera was never asked to keep an end for it. It says what the shared flow says of a position that is too old
    // to send, for as long as the red mark of that click would have been shown.
    const bool dropped = snapshot && snapshot->af_end == ProductLiveAfAreaEnd::NotSent && !kept.end && kept.request &&
        now >= kept.request->at && now - kept.request->at < LiveAfRequestShown;
    if (moving) {
        row.line = ProductLiveAfAreaSentence(LiveAfRunningText());
    } else if (notice_shown) {
        row.line = ProductLiveAfAreaSentence(kept.notice);
    } else if (kept.result && kept.end && snapshot && snapshot->af_end == kept.end) {
        row.line = ProductLiveAfAreaSentence(LiveAfResultText(*kept.result));
    } else if (dropped) {
        row.line = ProductLiveAfAreaSentence(LiveAfResultText(LiveAfResult{LiveAfOutcome::NotSent, LiveAfNotSent::BoundsUnusable}));
    }
    std::string reason;
    if (!has_frame || !snapshot) {
        reason = kProductLiveFocusWaitingForFrame;
    } else if (snapshot->retired) {
        reason = ProductLiveAfAreaSentence(LiveAfResultText(LiveAfResult{LiveAfOutcome::Uncertain}));
        if (reason.empty()) reason = kProductLiveFocusWaitingForFrame;
    } else if (snapshot->running) {
        reason = kProductLiveFocusBusy;
    } else if (snapshot->af_refused) {
        // The camera refused a move of the AF frame: it takes no more until its Live View starts again. The sentence is the one of the refusal.
        reason = ProductLiveAfAreaSentence(LiveAfResultText(kept.result && kept.result->outcome == LiveAfOutcome::RefusedByBody
            ? *kept.result : LiveAfResult{LiveAfOutcome::RefusedByBody}));
        if (reason.empty()) reason = kProductLiveFocusWaitingForFrame;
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
// `focus_mark`, when given, receives the focus mark of the header that gave the row (nothing for a camera that is not running).
template<class Stage2>
WpdAgentV3AfAreaCamera ViewProductLiveAfArea(Stage2& stage2, const std::string& alias, bool owns_writer_lease,
    std::optional<bool>* focus_mark = nullptr) {
    const auto now = ProductLiveFocusTurn::Clock::now();
    if (focus_mark) focus_mark->reset();
    std::optional<ProductLiveFocusSnapshot> snapshot;
    ProductLiveAfAreaKept kept;
    DWORD mode{0xffffffff};
    const bool running = VisitProductLiveAfAreaCamera(stage2, alias, [&](auto& camera, DWORD read_mode) {
        snapshot = camera.FocusTurn().View(now);
        kept = camera.AfAreaView();
        mode = read_mode;
        if (focus_mark) *focus_mark = ProductLiveAfAreaFocusMarkOf(kept, now);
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

// The sentence that the screen shows where the merged picture stands and the frame cannot be moved on it (the answer's `mergedHint`; it is
// not empty and passes the pipe's rules for a displayed text). It is the sentence that the protocol's note proposed; it is made once, here.
inline constexpr std::string_view kProductLiveAfAreaMergedHint = "AF枠はカメラ別の画像の上で動かしてください。合成の画像の上では動かせません。";

// The whole answer to `afArea`: one row for each registered camera, in the order given, from what that camera keeps. `hold_reason` is the
// reason that the session gives every camera when none can be pressed for a reason that is not the camera's own (a capture, a preparation,
// the calibration, the settings screen, Live that does not run, a settings write that is not confirmed, an estimate); empty when there is
// none. It takes the place of the camera's own reason, as the capture's or the stopped Live's reason takes the place of the focus row's.
// `merged_hint` is the sentence for the merged picture: the one above, or (an Agent that takes a press on the merged picture, #442) the one of
// ProductLiveAfAreaJoinedMergedHint.
// A camera that the search at the start of Live did not find (#460; only a stage 2 session that can say which, with AbsentAliases) takes no
// click, and its row says that it was not found, in place of the sentence of the hold and of the camera's own reason. The camera that was
// found is judged as before.
template<class Stage2>
std::string BuildProductLiveAfAreaAnswer(Stage2& stage2, std::string_view request_id, const std::vector<std::string>& aliases,
    const std::string& hold_reason, bool owns_writer_lease, std::string merged_hint = std::string(kProductLiveAfAreaMergedHint)) {
    WpdAgentV3AfArea answer;
    answer.merged_hint = std::move(merged_hint);
    std::vector<std::string> absent;
    if constexpr (requires { stage2.AbsentAliases(); }) absent = stage2.AbsentAliases();
    for (const auto& alias : aliases) {
        auto row = ViewProductLiveAfArea(stage2, alias, owns_writer_lease);
        if (!hold_reason.empty()) {
            row.click_allowed = false;
            row.click_reason = hold_reason;
        }
        if (std::ranges::find(absent, alias) != absent.end()) {
            row.click_allowed = false;
            row.click_reason = std::string(capture_stage_text::kCameraNotFoundText);
        }
        answer.cameras.push_back(std::move(row));
    }
    return BuildWpdAgentV3AfAreaResponse(request_id, answer);
}

// The whole answer to `afAreaMarks` (#442): one entry for each registered camera, in the order given. A camera that is not in a running
// session (or has not decoded a frame yet) has no mark. The header and its age are read once for each camera, after its snapshot is taken.
template<class Stage2>
std::string BuildProductLiveAfAreaMarksAnswer(Stage2& stage2, std::string_view request_id, const std::vector<std::string>& aliases) {
    WpdAgentV3AfAreaMarks answer;
    for (const auto& alias : aliases) {
        WpdAgentV3AfAreaMarksCamera entry;
        entry.alias = alias;
        (void)VisitProductLiveAfAreaCamera(stage2, alias, [&](auto& camera, DWORD) {
            const auto kept = camera.AfAreaView();
            entry = ProductLiveAfAreaMarksOf(alias, kept, ProductLiveFocusTurn::Clock::now());
        });
        answer.cameras.push_back(std::move(entry));
    }
    return BuildWpdAgentV3AfAreaMarksResponse(request_id, answer);
}

// Gives the boundaries of the session the move of the AF frame, after the focus entrance (InstallProductLiveFocus): the AF row of a camera
// is read through its focus turn, so without that entrance nothing is given and the Agent does not offer the move. `owns_writer_lease` is
// the same lease word as the focus entrance's (this process holds the camera-control lease that a settings write needs); when it is false,
// or throws, no click is taken. The focus row of a camera whose move runs says the move's sentence instead of the AF button's.
// `merged_hint` is the sentence of the answer's mergedHint (empty: the one of this header).
template<class Stage2>
void InstallProductLiveAfArea(WpdAgentStage3Boundaries<Stage2>& boundaries, std::function<bool()> owns_writer_lease,
    std::string merged_hint = {}) {
    if (!boundaries.focus_view || !boundaries.reserve_focus || !boundaries.focus_busy) return;
    if (merged_hint.empty()) merged_hint = std::string(kProductLiveAfAreaMergedHint);
    const auto owns = [owns_writer_lease] {
        try {
            return owns_writer_lease && owns_writer_lease();
        } catch (...) {
            return false;
        }
    };
    auto focus_row = std::move(boundaries.focus_view);
    boundaries.focus_view = [focus_row = std::move(focus_row)](Stage2& stage2, const std::string& alias) {
        auto row = focus_row(stage2, alias);
        std::optional<ProductLiveFocusSnapshot> snapshot;
        (void)VisitProductLiveAfAreaCamera(stage2, alias, [&](auto& camera, DWORD) {
            snapshot = camera.FocusTurn().View(ProductLiveFocusTurn::Clock::now());
        });
        ProductLiveAfAreaFocusRow(row, snapshot);
        return row;
    };
    boundaries.af_area_answer = [owns, merged_hint = std::move(merged_hint)](Stage2& stage2, std::string_view request_id,
        const std::vector<std::string>& aliases, const std::string& hold_reason) {
        return BuildProductLiveAfAreaAnswer(stage2, request_id, aliases, hold_reason, owns(), merged_hint);
    };
    boundaries.af_area_press = [owns](Stage2& stage2, const std::string& alias, std::uint32_t seen_frame, std::uint32_t width,
        std::uint32_t height, std::uint32_t x, std::uint32_t y) {
        switch (ReserveProductLiveAfArea(stage2, alias, ProductLiveAfAreaClick{seen_frame, width, height, x, y}, owns())) {
        case ProductLiveAfAreaPress::Reserved: return WpdAgentAfAreaPress::Reserved;
        case ProductLiveAfAreaPress::NotSent: return WpdAgentAfAreaPress::NotSent;
        case ProductLiveAfAreaPress::Refused: break;
        }
        return WpdAgentAfAreaPress::Refused;
    };
    // The marks of the AF frames (#442): the same cameras and the same headers as the answer to afArea reads, and nothing is sent.
    boundaries.af_area_marks_answer = [](Stage2& stage2, std::string_view request_id, const std::vector<std::string>& aliases) {
        return BuildProductLiveAfAreaMarksAnswer(stage2, request_id, aliases);
    };
}
}
