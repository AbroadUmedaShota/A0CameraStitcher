#pragma once
// The focus entrance of the stage 3 session for the cameras of the product Agent: the focus row of each camera in the state, the
// reservation of one press and whether a press still owns a camera. Read by the product Agent only in the build with
// A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON. It builds no request, opens nothing and sends nothing: the press reaches a camera only as
// a reservation of its turn, and the camera's worker sends it (wpd_product_live_focus.hpp). No number of the pipe reaches a turn: the
// press names one of three fixed actions.
//
// The stage 2 session gives VisitRunningCameras(visit), which calls visit(index, camera) for each camera of a running session with the
// session's lock held. A camera gives: alias, mutex, frames and focus_mode (read under mutex) and FocusTurn().
// The session calls the three entrances under its host lock, the same lock that admits a capture and a recording destination
// preparation, so the start of a press and the start of a capture or a preparation are serialized.
//
// The settings write: the development window writes camera settings only while it holds the camera-control lease of this PC
// (HardwareProcessLease, the same name), for its whole life. `owns_writer_lease` says that this process holds that lease, so no write can
// run or be half way. It is an invariant of the Agent (it serves only with a lease it took itself, and holds it until it ends), not a
// lookup made at the time of a press; when it is false, every row waits (fail closed). The session reads the record of an unfinished
// write as well (SettingsWriteBlocked); the record alone is not taken as the answer.
#include "a0/phase0/experimental/wpd_camera_agent_v3_session.hpp"
#include "a0/phase0/experimental/wpd_live_pair.hpp"
#include "a0/phase0/experimental/wpd_product_live_focus.hpp"
#include <functional>
#include <optional>
#include <string>

namespace a0::phase0::experimental {
inline constexpr std::string_view kProductLiveFocusWaitingForFrame = "映像を待っています";
inline constexpr std::string_view kProductLiveFocusBusy = "前の操作が終わるまで待ってください";
inline constexpr std::string_view kProductLiveFocusWriterUnknown = "設定の書き込みの確認を待っています";

inline std::optional<LiveFocusAction> ProductLiveFocusActionOf(WpdAgentV3Press press) {
    switch (press) {
    case WpdAgentV3Press::AutoFocus: return LiveFocusAction::AutoFocus;
    case WpdAgentV3Press::FocusNear: return LiveFocusAction::Near;
    case WpdAgentV3Press::FocusFar: return LiveFocusAction::Far;
    default: return std::nullopt;
    }
}

// The sentence of the worker as the pipe carries it. A sentence the pipe does not allow is replaced by a fixed one.
inline std::string ProductLiveFocusSentence(const std::wstring& text) {
    auto utf8 = LiveUtf8FromUtf16(text);
    if (IsWpdAgentV3DisplayText(utf8)) return utf8;
    return "未対応のフォーカス設定です";
}

// The row of one camera from one snapshot of its turn. Empty snapshot: the camera is not in a running Live session or has no frame.
inline WpdAgentV3FocusRow DescribeProductLiveFocus(const std::string& alias, const std::optional<ProductLiveFocusSnapshot>& snapshot,
    DWORD mode, bool owns_writer_lease) {
    using Press = WpdAgentV3Press;
    WpdAgentV3FocusRow row;
    row.alias = alias;
    std::string common;
    if (!snapshot) {
        common = kProductLiveFocusWaitingForFrame;
    } else if (snapshot->retired) {
        row.status = WpdAgentV3FocusStatus::Uncertain;
        row.text = ProductLiveFocusSentence(LiveFocusText(snapshot->action.value_or(LiveFocusAction::AutoFocus),
            {LiveFocusResult::Uncertain}));
        common = row.text;
    } else if (snapshot->running) {
        row.status = WpdAgentV3FocusStatus::Running;
        row.text = ProductLiveFocusSentence(LiveFocusRunningText(snapshot->action.value_or(LiveFocusAction::AutoFocus)));
        common = kProductLiveFocusBusy;
    } else {
        if (snapshot->outcome && snapshot->action) {
            const auto result = snapshot->outcome->result;
            row.status = result == LiveFocusResult::Completed ? WpdAgentV3FocusStatus::Completed
                : result == LiveFocusResult::Uncertain ? WpdAgentV3FocusStatus::Uncertain : WpdAgentV3FocusStatus::Refused;
            row.text = ProductLiveFocusSentence(LiveFocusText(*snapshot->action, *snapshot->outcome));
        }
        if (!snapshot->fresh) common = kProductLiveFocusWaitingForFrame;
        else if (!owns_writer_lease) common = kProductLiveFocusWriterUnknown;
    }
    const auto status = [&](Press press, LiveFocusAction action) {
        if (!common.empty()) return WpdAgentV3PressStatus{press, false, common};
        // The mode read before the start, read again by the worker right before the drive: MF, AF-F for a fine drive, an unknown
        // or unread mode drive nothing.
        const auto admission = AdmitLiveFocusMode(action, mode);
        if (admission == LiveFocusAdmission::Allow) return WpdAgentV3PressStatus{press, true, {}};
        return WpdAgentV3PressStatus{press, false, ProductLiveFocusSentence(LiveFocusText(action, {LiveFocusRefusalOf(admission)}))};
    };
    row.auto_focus = status(Press::AutoFocus, LiveFocusAction::AutoFocus);
    row.focus_near = status(Press::FocusNear, LiveFocusAction::Near);
    row.focus_far = status(Press::FocusFar, LiveFocusAction::Far);
    return row;
}

// The camera of `alias` in a running session: fn(turn, mode) with the session's lock held. False when there is none, or when it has
// not decoded a frame yet (its identity was checked after it was opened and before the Live View started, so a camera with a frame is
// an opened camera of the registered identity).
template<class Stage2, class Fn>
bool VisitProductLiveFocusCamera(Stage2& stage2, const std::string& alias, Fn&& fn) {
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
        fn(camera.FocusTurn(), mode);
    });
    return found;
}

template<class Stage2>
void InstallProductLiveFocus(WpdAgentStage3Boundaries<Stage2>& boundaries, std::function<bool()> owns_writer_lease) {
    const auto owns = [owns_writer_lease] {
        try {
            return owns_writer_lease && owns_writer_lease();
        } catch (...) {
            return false;
        }
    };
    boundaries.focus_view = [owns](Stage2& stage2, const std::string& alias) {
        std::optional<ProductLiveFocusSnapshot> snapshot;
        DWORD mode{0xffffffff};
        const bool running = VisitProductLiveFocusCamera(stage2, alias, [&](ProductLiveFocusTurn& turn, DWORD read_mode) {
            snapshot = turn.View(ProductLiveFocusTurn::Clock::now());
            mode = read_mode;
        });
        // A press whose result is not known stops both cameras at once (their shared stop flag), so the running cameras are gone before
        // the row could say so. The row of that camera keeps saying it (uncertain, "結果が分からないため両方のライブを停止しました") from
        // the cameras that stopped, until the end is acknowledged or a new Live view starts.
        if (!running) {
            (void)stage2.VisitPresentCameras([&](std::size_t, auto& camera) {
                if (!snapshot && camera.alias == alias)
                    snapshot = ProductLiveFocusUncertainView(camera.FocusTurn(), ProductLiveFocusTurn::Clock::now());
            });
        }
        return DescribeProductLiveFocus(alias, snapshot, mode, owns());
    };
    boundaries.reserve_focus = [owns](Stage2& stage2, const std::string& alias, WpdAgentV3Press press) {
        const auto action = ProductLiveFocusActionOf(press);
        if (!action) return false;
        const bool writer_owned = owns();
        bool reserved = false;
        (void)VisitProductLiveFocusCamera(stage2, alias, [&](ProductLiveFocusTurn& turn, DWORD mode) {
            if (AdmitLiveFocusMode(*action, mode) != LiveFocusAdmission::Allow) return;
            // The session judged the capture before it came here (a running capture refuses every press first).
            reserved = turn.Reserve(*action, false, !writer_owned, ProductLiveFocusTurn::Clock::now());
        });
        return reserved;
    };
    boundaries.focus_busy = [](Stage2& stage2) {
        bool busy = false;
        (void)stage2.VisitRunningCameras([&](std::size_t, auto& camera) {
            if (camera.FocusTurn().Busy()) busy = true;
        });
        return busy;
    };
}
}
