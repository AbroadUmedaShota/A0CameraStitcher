#pragma once

#include "a0/phase0/experimental/wpd_camera_agent_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_calibration.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_composite_overlap.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_result_originals.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_rig_layout.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_result_preview.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_session.hpp"

#include <atomic>
#include <concepts>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace a0::phase0::experimental {

// How many answers to reads (anything but a press) the pipe loop may lose in a row before the Agent ends: the fifth in a row ends it. The
// number is the one at which the screen says that the Agent ended after reading failed that many times in a row (provisional).
inline constexpr unsigned kWpdAgentV3LostReadAnswersTolerated = 4;

// The v3 codec, press ledger, and host lock. The log function (optional) gets the same fixed lines as the stage 2 dispatcher: the count of
// refused peers, a session fault in the tick, the beginning and the end of the shutdown, and a full table of control presses (the optional
// Recalibration press is a control press: its ids go to the control table, WpdAgentV3PressLedger).
template<class Session>
class WpdCameraAgentV3Dispatcher final {
public:
    using LogFunction = std::function<void(std::string_view)>;
    using ParentAliveFunction = std::function<bool()>;

    WpdCameraAgentV3Dispatcher(
        Session& session, std::uint32_t parent_process_id, ParentAliveFunction parent_alive, LogFunction log = {})
        : session_(session), parent_process_id_(parent_process_id), parent_alive_(std::move(parent_alive)),
          log_(std::move(log)) {}

    [[nodiscard]] bool PeerAllowed(std::uint32_t process_id) const noexcept {
        return parent_process_id_ != 0 && process_id == parent_process_id_;
    }

    [[nodiscard]] bool ShouldStop() const noexcept { return stop_.load(); }
    void OnIdle() noexcept { (void)ObserveParent(); }
    // A client that is not the parent is dropped. The count is written at 1, 10, 100 and so on, so a flood cannot fill the log.
    void PeerRefused() noexcept {
        const unsigned count = peer_refused_.fetch_add(1) + 1U;
        unsigned power = 1;
        while (power < count && power <= 1'000'000'000U / 10U) power *= 10U;
        if (count == power) Log("agent_peer_refused=" + std::to_string(count));
    }
    [[nodiscard]] unsigned PeerRefusedCount() const noexcept { return peer_refused_.load(); }

    [[nodiscard]] std::string Handle(std::string_view request) {
        // An answer counts as the answer to a press only when the request was read as a press; a request that cannot be read is answered
        // with a refusal and does nothing. Before the request is read, the safe side holds: it is taken for a press.
        last_answer_was_press_.store(true);
        try {
            std::lock_guard lock(host_mutex_);
            const bool stopping = ObserveParent() || closing_;
            const auto aliases = stopping ? std::vector<std::string>{} : session_.RegisteredAliases();
            // The optional parts beyond the three flags: the AF area, the calibration, the capture of one camera, the AF frame move
            // from the joined picture and the marks of the AF frames when the session has them.
            WpdAgentV3OptionalParts parts;
            parts.af_area = !stopping && AfAreaEnabled();
            parts.calibration = !stopping && CalibrationEnabled();
            parts.one_camera_capture = !stopping && OneCameraCaptureEnabled();
            parts.af_area_joined = !stopping && AfAreaJoinedEnabled();
            parts.af_area_marks = !stopping && AfAreaMarksEnabled();
            parts.result_adjust = !stopping && ResultAdjustEnabled();
            parts.result_preview = !stopping && ResultPreviewEnabled();
            parts.result_dismiss = !stopping && ResultDismissEnabled();
            parts.sends_ended = !stopping && SendsEndedEnabled();
            parts.composite_overlap = !stopping && CompositeOverlapEnabled();
            parts.result_originals = !stopping && ResultOriginalsEnabled();
            parts.rig_layout = !stopping && RigLayoutEnabled();
            parts.rig_layout_turn = !stopping && RigLayoutTurnEnabled();
            const auto parsed =
                ParseWpdAgentV3Request(request, aliases, !stopping && PreparationEnabled(), !stopping && CameraSettingsEnabled(),
                    !stopping && SeamViewEnabled(), parts);
            last_answer_was_press_.store(parsed.ok && parsed.request.operation == WpdAgentV3Operation::Press);
            if (!parsed.ok) return BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id);
            if (stopping) return Failure(parsed.request.request_id);
            try {
                return Answer(parsed.request, aliases);
            } catch (...) {
                return Failure(parsed.request.request_id);
            }
        } catch (...) {
            return Failure(kWpdAgentRejectedRequestId);
        }
    }

    void Tick() noexcept {
        try {
            if (!ObserveParent()) {
                std::lock_guard lock(host_mutex_);
                if (!closing_) session_.Tick();
                return;
            }
        } catch (...) {
            session_faulted_.store(true);
            Log("agent_session_fault=tick");
        }
        (void)Shutdown();
    }

    [[nodiscard]] bool Shutdown() noexcept {
        std::lock_guard once(shutdown_mutex_);
        if (shutdown_done_) return session_closed_;
        stop_.store(true);
        bool closed = true;
        try {
            std::lock_guard lock(host_mutex_);
            closing_ = true;
            session_.RequestStop();
        } catch (...) {
            closed = false;
        }
        Log("agent_shutdown=begin");
        try {
            session_.StopAndClose();
        } catch (...) {
            closed = false;
        }
        if (!closed) session_faulted_.store(true);
        session_closed_ = closed;
        shutdown_done_ = true;
        Log(closed ? "agent_shutdown=closed" : "agent_shutdown=failed");
        return session_closed_;
    }

    [[nodiscard]] bool ParentEnded() const noexcept { return parent_ended_.load(); }
    [[nodiscard]] bool SessionFaulted() const noexcept { return session_faulted_.load(); }

    // The pipe loop asks this when an answer was written and not taken (the client went away or did not acknowledge it). The answer to a
    // press ends the Agent as before: the client cannot know whether the press was done. Any other answer is a read, which can be asked
    // again: the Agent goes on serving, up to kWpdAgentV3LostReadAnswersTolerated lost answers in a row.
    [[nodiscard]] bool KeepServingAfterLostAnswer(unsigned lost_in_a_row) noexcept {
        const bool keep = !last_answer_was_press_.load() && lost_in_a_row <= kWpdAgentV3LostReadAnswersTolerated;
        try {
            Log("agent_answer_lost=" + std::to_string(lost_in_a_row) + " serving=" + (keep ? "1" : "0"));
        } catch (...) {
        }
        return keep;
    }

private:
    static constexpr bool kSessionSupportsPreparation = requires(Session& session) {
        { session.SupportsRecordingDestinationPreparation() } -> std::same_as<bool>;
        { session.RecordingDestinationPreparation() } -> std::same_as<WpdAgentV3RecordingDestinationPreparation>;
    };

    bool PreparationEnabled() {
        if constexpr (kSessionSupportsPreparation) {
            return session_.SupportsRecordingDestinationPreparation();
        }
        return false;
    }

    // The camera settings (optional, #416): offered only by a session that has them and says so. Otherwise the operation is
    // refused with UnsupportedOperation and the press with UnknownPress, as by an Agent built without them. The press itself goes
    // to the session's Press like every other press.
    static constexpr bool kSessionSupportsCameraSettings = requires(Session& session) {
        { session.SupportsCameraSettings() } -> std::same_as<bool>;
        { session.CameraSettings() } -> std::same_as<WpdAgentV3CameraSettings>;
    };

    bool CameraSettingsEnabled() {
        if constexpr (kSessionSupportsCameraSettings) {
            return session_.SupportsCameraSettings();
        }
        return false;
    }

    // The seam view (optional, #351, #418): offered only by a session that has it and says so. Otherwise the operation is refused
    // with UnsupportedOperation, as by an Agent built without it, and the client keeps its entrance away. The session makes the
    // answer once, from the saved composite; it has no press.
    static constexpr bool kSessionSupportsSeamView = requires(Session& session) {
        { session.SupportsSeamView() } -> std::same_as<bool>;
        { session.SeamView() } -> std::same_as<WpdAgentV3SeamView>;
    };

    bool SeamViewEnabled() {
        if constexpr (kSessionSupportsSeamView) {
            return session_.SupportsSeamView();
        }
        return false;
    }

    // The one-button recalibration (optional, #351, #439): offered only by a session that has it and says so. Otherwise the operation is
    // refused with UnsupportedOperation and the press with UnknownPress, as by an Agent built without it. The press itself goes to the
    // session's Press like every other press.
    static constexpr bool kSessionSupportsCalibration = requires(Session& session) {
        { session.SupportsCalibration() } -> std::same_as<bool>;
        { session.Calibration() } -> std::same_as<WpdAgentV3Calibration>;
    };

    bool CalibrationEnabled() {
        if constexpr (kSessionSupportsCalibration) {
            return session_.SupportsCalibration();
        }
        return false;
    }

    // The capture of one camera (optional, #351): offered only by a session that has it and says so. Otherwise the operation is refused
    // with UnsupportedOperation and the press CaptureOne with UnknownPress, as by an Agent built without it. The press itself goes to the
    // session's Press like every other press; the operation lists the cameras and the sentence of each button.
    static constexpr bool kSessionSupportsOneCameraCapture = requires(Session& session) {
        { session.SupportsOneCameraCapture() } -> std::same_as<bool>;
        { session.OneCameraCapture() } -> std::same_as<WpdAgentV3OneCameraCapture>;
    };

    bool OneCameraCaptureEnabled() {
        if constexpr (kSessionSupportsOneCameraCapture) {
            return session_.SupportsOneCameraCapture();
        }
        return false;
    }

    // The move of the AF frame (optional, #351, #426): offered only by a session that has it and says so. Otherwise the operation is refused
    // with UnsupportedOperation and the press MoveAfArea with UnknownPress, as by an Agent built without it. The press itself goes to the
    // session's Press like every other press. The answer is made by the session's entrance (the bytes of the whole answer); this header
    // reads none of the AF parts.
    static constexpr bool kSessionSupportsAfArea = requires(Session& session) {
        { session.SupportsAfArea() } -> std::same_as<bool>;
        { session.AfAreaResponse(std::string_view{}) } -> std::same_as<std::string>;
    };

    bool AfAreaEnabled() {
        if constexpr (kSessionSupportsAfArea) {
            return session_.SupportsAfArea();
        }
        return false;
    }

    // The move of the AF frames of both cameras from the joined picture (optional, #442): offered only by a session that has it and says
    // so. Otherwise the operation afAreaJoined is refused with UnsupportedOperation and the press MoveAfAreaJoined with UnknownPress, as by
    // an Agent built without it. The answer is made by the session's entrance (the bytes of the whole answer), as the one of afArea is.
    static constexpr bool kSessionSupportsAfAreaJoined = requires(Session& session) {
        { session.SupportsAfAreaJoined() } -> std::same_as<bool>;
        { session.AfAreaJoinedResponse(std::string_view{}) } -> std::same_as<std::string>;
    };

    bool AfAreaJoinedEnabled() {
        if constexpr (kSessionSupportsAfAreaJoined) {
            return session_.SupportsAfAreaJoined();
        }
        return false;
    }

    // The marks of the AF frames of the cameras (optional, #442): offered only by a session that has the move of the AF frame and says so.
    // Otherwise the operation afAreaMarks is refused with UnsupportedOperation, as by an Agent built without it. It has no press. The answer
    // is made by the session's entrance (the bytes of the whole answer), as the one of afArea is.
    static constexpr bool kSessionSupportsAfAreaMarks = requires(Session& session) {
        { session.SupportsAfAreaMarks() } -> std::same_as<bool>;
        { session.AfAreaMarksResponse(std::string_view{}) } -> std::same_as<std::string>;
    };

    bool AfAreaMarksEnabled() {
        if constexpr (kSessionSupportsAfAreaMarks) {
            return session_.SupportsAfAreaMarks();
        }
        return false;
    }

    // The hand adjustment of the result and its remake from the saved photos (optional, #445): offered only by a session that has it and says
    // so. Otherwise the operation resultAdjust is refused with UnsupportedOperation and the press AdjustResult with UnknownPress, as by an
    // Agent built without it. The press itself goes to the session's Press.
    static constexpr bool kSessionSupportsResultAdjust = requires(Session& session) {
        { session.SupportsResultAdjust() } -> std::same_as<bool>;
        { session.ResultAdjust() } -> std::same_as<WpdAgentV3ResultAdjust>;
    };

    bool ResultAdjustEnabled() {
        if constexpr (kSessionSupportsResultAdjust) {
            return session_.SupportsResultAdjust();
        }
        return false;
    }

    // The put-away of the result (optional, #449): offered only by a session that has it and says so. Otherwise the press DismissResult is
    // refused with UnknownPress, as by an Agent built without it. The press itself goes to the session's Press.
    static constexpr bool kSessionSupportsResultDismiss = requires(const Session& session) {
        { session.SupportsResultDismiss() } -> std::same_as<bool>;
    };

    bool ResultDismissEnabled() {
        if constexpr (kSessionSupportsResultDismiss) {
            return session_.SupportsResultDismiss();
        }
        return false;
    }

    // The preview of a remake (optional, #446): offered only by a session that has it and says so; otherwise resultPreview is refused with
    // UnsupportedOperation, as by an Agent built without it. Reading it changes nothing in the session.
    static constexpr bool kSessionSupportsResultPreview = requires(const Session& session, std::optional<WpdAgentV3SeamCropSlot> slot,
        std::uint32_t serial) {
        { session.SupportsResultPreview() } -> std::same_as<bool>;
        { session.ResultPreviewAnswer(slot, serial) } -> std::same_as<WpdAgentV3ResultPreview>;
    };

    bool ResultPreviewEnabled() {
        if constexpr (kSessionSupportsResultPreview) {
            return session_.SupportsResultPreview();
        }
        return false;
    }

    // Whether the Agent sends nothing more to any camera (optional, #451): offered only by a session that has it and says so; otherwise
    // readSendsEnded is refused with UnsupportedOperation, as by an Agent built without it. Reading it sends nothing to a camera.
    static constexpr bool kSessionSupportsSendsEnded = requires(Session& session) {
        { session.SupportsSendsEnded() } -> std::same_as<bool>;
        { session.CameraSendsEnded() } -> std::same_as<bool>;
    };

    bool SendsEndedEnabled() {
        if constexpr (kSessionSupportsSendsEnded) {
            return session_.SupportsSendsEnded();
        }
        return false;
    }

    // The overlap of the joined live picture (optional, #454): offered only by a session that has it and says so; otherwise compositeOverlap
    // is refused with UnsupportedOperation, as by an Agent built without it. Reading it sends nothing to a camera and changes nothing.
    static constexpr bool kSessionSupportsCompositeOverlap = requires(Session& session) {
        { session.SupportsCompositeOverlap() } -> std::same_as<bool>;
        { session.CompositeOverlap() } -> std::same_as<WpdAgentV2Answer<WpdAgentV3CompositeOverlap>>;
    };

    bool CompositeOverlapEnabled() {
        if constexpr (kSessionSupportsCompositeOverlap) {
            return session_.SupportsCompositeOverlap();
        }
        return false;
    }

    // The saved originals of the result on the screen (optional, #458): offered only by a session that has it and says so; otherwise
    // resultOriginals is refused with UnsupportedOperation, as by an Agent built without it. Reading it sends nothing to a camera and
    // changes nothing in the session.
    static constexpr bool kSessionSupportsResultOriginals = requires(const Session& session) {
        { session.SupportsResultOriginals() } -> std::same_as<bool>;
        { session.ResultOriginals() } -> std::same_as<WpdAgentV3ResultOriginals>;
    };

    bool ResultOriginalsEnabled() {
        if constexpr (kSessionSupportsResultOriginals) {
            return session_.SupportsResultOriginals();
        }
        return false;
    }

    // The placement of the two bodies (optional, #463): offered only by a session that has it and says so; otherwise rigLayout is refused
    // with UnsupportedOperation and SwapSides with UnknownPress, as by an Agent built without it. Reading it sends nothing to a camera and
    // changes nothing in the session. The presses go to the session's Press.
    static constexpr bool kSessionSupportsRigLayout = requires(Session& session) {
        { session.SupportsRigLayout() } -> std::same_as<bool>;
        { session.RigLayout() } -> std::same_as<WpdAgentV3RigLayout>;
    };

    bool RigLayoutEnabled() {
        if constexpr (kSessionSupportsRigLayout) {
            return session_.SupportsRigLayout();
        }
        return false;
    }

    // The turns of the placement (optional, #463): TurnCamera and TurnBoth are refused with UnknownPress unless the session offers them
    // (and the placement itself, which the parser asks for with them). The Agent session offers them with the placement from stage 2.
    static constexpr bool kSessionSupportsRigLayoutTurn = requires(const Session& session) {
        { session.SupportsRigLayoutTurn() } -> std::same_as<bool>;
    };

    bool RigLayoutTurnEnabled() {
        if constexpr (kSessionSupportsRigLayoutTurn) {
            return session_.SupportsRigLayoutTurn();
        }
        return false;
    }

    void Log(const std::string& line) noexcept {
        try {
            if (log_) log_(line);
        } catch (...) {
        }
    }

    bool ObserveParent() noexcept {
        if (parent_ended_.load()) return true;
        try {
            if (parent_alive_ && parent_alive_()) return false;
        } catch (...) {
            // Parent monitoring failure ends the host.
        }
        parent_ended_.store(true);
        stop_.store(true);
        return true;
    }

    static std::string Failure(std::string_view request_id) {
        return BuildWpdAgentV3Rejection(WpdAgentV3Rejection::AgentFailure, request_id);
    }

    std::string Answer(const WpdAgentV3Request& request, const std::vector<std::string>& aliases) {
        const auto reject = [&](WpdAgentV3Rejection refusal) {
            return BuildWpdAgentV3Rejection(refusal, request.request_id);
        };
        switch (request.operation) {
        case WpdAgentV3Operation::Hello:
            return BuildWpdAgentV3HelloResponse(request.request_id, MakeWpdAgentV3Hello(
                aliases, session_.StepSizes(), wpd_agent_v3_session_detail::PressRefusals()));
        case WpdAgentV3Operation::State: {
            auto state = session_.State();
            if (const auto* refusal = std::get_if<WpdAgentV3Rejection>(&state)) return reject(*refusal);
            return BuildWpdAgentV3StateResponse(request.request_id, std::get<WpdAgentV3StatePayload>(state), aliases);
        }
        case WpdAgentV3Operation::Press: {
            const auto judgment = WpdAgentV3JudgePress(request, ledger_, aliases, [&] { return session_.Press(request); });
            if (judgment.ledger_outcome == WpdAgentV3PressLedger::Outcome::FreshNotRemembered) {
                Log("agent_press_ledger=control-full press=StopLive remembered=0");
            } else if (judgment.ledger_outcome == WpdAgentV3PressLedger::Outcome::TableFull &&
                       request.press == WpdAgentV3Press::Recalibration) {
                Log("agent_press_ledger=control-full press=Recalibration remembered=0");
            }
            return BuildWpdAgentV3PressAnswer(request, judgment);
        }
        case WpdAgentV3Operation::Frame: {
            const auto frame = session_.Frame(request.camera_alias);
            if (const auto* refusal = std::get_if<WpdAgentV3Rejection>(&frame)) return reject(*refusal);
            const auto& payload = std::get<WpdAgentFramePayload>(frame);
            if (payload.jpeg.size() > kWpdAgentMaxFrameBytes) return reject(WpdAgentV3Rejection::LiveViewFrameTooLarge);
            return BuildWpdAgentV3FrameResponse(request.request_id, request.camera_alias, payload.frame_number,
                payload.width, payload.height, payload.jpeg);
        }
        case WpdAgentV3Operation::CompositeFrame: {
            const auto frame = session_.CompositeFrame();
            if (const auto* refusal = std::get_if<WpdAgentV3Rejection>(&frame)) return reject(*refusal);
            const auto& payload = std::get<WpdAgentV2CompositeFramePayload>(frame);
            if (payload.jpeg.size() > kWpdAgentV2MaxCompositeFrameBytes ||
                payload.width > kWpdAgentV2MaxCompositeFrameDimension ||
                payload.height > kWpdAgentV2MaxCompositeFrameDimension) {
                return reject(WpdAgentV3Rejection::CompositeFrameTooLarge);
            }
            return BuildWpdAgentV3CompositeFrameResponse(request.request_id, payload.frame_number, payload.placement_serial,
                payload.width, payload.height, payload.seam_column, payload.jpeg);
        }
        case WpdAgentV3Operation::RecordingDestinationPreparation:
            if constexpr (kSessionSupportsPreparation) {
                return BuildWpdAgentV3RecordingDestinationPreparationResponse(
                    request.request_id, session_.RecordingDestinationPreparation(), aliases);
            }
            return reject(WpdAgentV3Rejection::UnsupportedOperation);
        case WpdAgentV3Operation::CameraSettings:
            if constexpr (kSessionSupportsCameraSettings) {
                return BuildWpdAgentV3CameraSettingsResponse(request.request_id, session_.CameraSettings(), aliases);
            }
            return reject(WpdAgentV3Rejection::UnsupportedOperation);
        case WpdAgentV3Operation::SeamView:
            if constexpr (kSessionSupportsSeamView) {
                return BuildWpdAgentV3SeamViewResponse(request.request_id, session_.SeamView());
            }
            return reject(WpdAgentV3Rejection::UnsupportedOperation);
        // An Agent without the AF area: the reader refuses it before it comes here (UnsupportedOperation), and the answer is the same if it did.
        case WpdAgentV3Operation::AfArea:
            if constexpr (kSessionSupportsAfArea) {
                if (AfAreaEnabled()) return session_.AfAreaResponse(request.request_id);
            }
            return reject(WpdAgentV3Rejection::UnsupportedOperation);
        case WpdAgentV3Operation::Calibration:
            if constexpr (kSessionSupportsCalibration) {
                if (CalibrationEnabled()) return BuildWpdAgentV3CalibrationResponse(request.request_id, session_.Calibration());
            }
            return reject(WpdAgentV3Rejection::UnsupportedOperation);
        case WpdAgentV3Operation::OneCameraCapture:
            if constexpr (kSessionSupportsOneCameraCapture) {
                if (OneCameraCaptureEnabled()) {
                    return BuildWpdAgentV3OneCameraCaptureResponse(request.request_id, session_.OneCameraCapture());
                }
            }
            return reject(WpdAgentV3Rejection::UnsupportedOperation);
        case WpdAgentV3Operation::AfAreaJoined:
            if constexpr (kSessionSupportsAfAreaJoined) {
                if (AfAreaJoinedEnabled()) return session_.AfAreaJoinedResponse(request.request_id);
            }
            return reject(WpdAgentV3Rejection::UnsupportedOperation);
        case WpdAgentV3Operation::AfAreaMarks:
            if constexpr (kSessionSupportsAfAreaMarks) {
                if (AfAreaMarksEnabled()) return session_.AfAreaMarksResponse(request.request_id);
            }
            return reject(WpdAgentV3Rejection::UnsupportedOperation);
        case WpdAgentV3Operation::ResultAdjust:
            if constexpr (kSessionSupportsResultAdjust) {
                if (ResultAdjustEnabled()) return BuildWpdAgentV3ResultAdjustResponse(request.request_id, session_.ResultAdjust());
            }
            return reject(WpdAgentV3Rejection::UnsupportedOperation);
        case WpdAgentV3Operation::ResultPreview:
            if constexpr (kSessionSupportsResultPreview) {
                if (ResultPreviewEnabled()) {
                    return BuildWpdAgentV3ResultPreviewResponse(request.request_id,
                        session_.ResultPreviewAnswer(request.preview_slot, request.preview_serial));
                }
            }
            return reject(WpdAgentV3Rejection::UnsupportedOperation);
        case WpdAgentV3Operation::CompositeOverlap:
            if constexpr (kSessionSupportsCompositeOverlap) {
                if (CompositeOverlapEnabled()) {
                    const auto overlap = session_.CompositeOverlap();
                    if (const auto* refusal = std::get_if<WpdAgentV3Rejection>(&overlap)) return reject(*refusal);
                    const auto& payload = std::get<WpdAgentV3CompositeOverlap>(overlap);
                    // The limits and the refusals of compositeFrame: a picture that it would not send gets no band either, and an answer that
                    // breaks a rule of its own is not sent.
                    if (payload.width > kWpdAgentV2MaxCompositeFrameDimension || payload.height > kWpdAgentV2MaxCompositeFrameDimension) {
                        return reject(WpdAgentV3Rejection::CompositeFrameTooLarge);
                    }
                    if (CheckWpdAgentV3CompositeOverlap(payload) != nullptr) return reject(WpdAgentV3Rejection::CompositeFrameUnavailable);
                    return BuildWpdAgentV3CompositeOverlapResponse(request.request_id, payload);
                }
            }
            return reject(WpdAgentV3Rejection::UnsupportedOperation);
        case WpdAgentV3Operation::ResultOriginals:
            if constexpr (kSessionSupportsResultOriginals) {
                if (ResultOriginalsEnabled()) {
                    return BuildWpdAgentV3ResultOriginalsResponse(request.request_id, session_.ResultOriginals(), aliases);
                }
            }
            return reject(WpdAgentV3Rejection::UnsupportedOperation);
        case WpdAgentV3Operation::RigLayout:
            if constexpr (kSessionSupportsRigLayout) {
                if (RigLayoutEnabled()) {
                    return BuildWpdAgentV3RigLayoutResponse(request.request_id, session_.RigLayout(), aliases);
                }
            }
            return reject(WpdAgentV3Rejection::UnsupportedOperation);
        case WpdAgentV3Operation::ReadSendsEnded:
            if constexpr (kSessionSupportsSendsEnded) {
                if (SendsEndedEnabled()) {
                    return BuildWpdAgentV3SendsEndedResponse(request.request_id, WpdAgentV3SendsEnded{session_.CameraSendsEnded()});
                }
            }
            return reject(WpdAgentV3Rejection::UnsupportedOperation);
        }
        return Failure(request.request_id);
    }

    Session& session_;
    std::uint32_t parent_process_id_;
    ParentAliveFunction parent_alive_;
    LogFunction log_;
    std::mutex host_mutex_;
    std::mutex shutdown_mutex_;
    std::atomic<unsigned> peer_refused_{0};
    std::atomic_bool stop_{false};
    std::atomic_bool parent_ended_{false};
    std::atomic_bool session_faulted_{false};
    std::atomic_bool last_answer_was_press_{true};
    bool closing_{false};
    bool shutdown_done_{false};
    bool session_closed_{false};
    WpdAgentV3PressLedger ledger_;
};

template<class Session>
[[nodiscard]] WpdAgentServeResult RunWpdCameraAgentNamedPipeServer(
    std::string_view pipe_name, WpdCameraAgentV3Dispatcher<Session>& dispatcher, AgentHostLifetime& lifetime) {
    // The pipe loop asks for the peer check only when the dispatcher has PeerAllowed (an `if constexpr` on its shape), so a dispatcher that
    // lost it or changed its type would silently serve every client. Fixed here: both calls exist and PeerAllowed answers a bool.
    static_assert(requires(WpdCameraAgentV3Dispatcher<Session>& checked) {
        { checked.PeerAllowed(std::uint32_t{}) } -> std::same_as<bool>;
        checked.PeerRefused();
    }, "the pipe loop must be able to ask the dispatcher which peer is allowed and to tell it that a peer was refused");
    // The loop asks for the lost-answer hook the same way: a dispatcher that lost it or changed its type would silently go back to ending
    // the Agent at the first answer that was not taken.
    static_assert(requires(WpdCameraAgentV3Dispatcher<Session>& checked) {
        { checked.KeepServingAfterLostAnswer(0U) } -> std::same_as<bool>;
    }, "the pipe loop must be able to ask the dispatcher whether to go on serving after an answer that was not taken");
    return wpd_agent_serve_detail::ServeWithLifetime(pipe_name, dispatcher,
        std::chrono::duration_cast<std::chrono::milliseconds>(kWpdAgentServeLifetime), &lifetime);
}

} // namespace a0::phase0::experimental
